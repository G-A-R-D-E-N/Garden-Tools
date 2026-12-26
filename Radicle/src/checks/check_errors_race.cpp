#include "check_errors_internal.hpp"
#include "fo4/plugin_core/reader.hpp"
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include "fo4/checks/plugin_validation.hpp"
#include "fo4/plugin/placed_decode.hpp"
#include <algorithm>

namespace fo4 {
namespace {

constexpr std::uint32_t k_female_flag = 0x1;

struct RaceIndexes {
  std::set<std::uint32_t> morphs[2];
  std::set<std::uint32_t> faces[2];
  std::set<std::uint32_t> tints[2];
};

std::uint32_t read_u32(const Subrecord& sub) {
  std::uint32_t value = 0;
  std::memcpy(&value, sub.data.data(), sizeof value);
  return value;
}

RaceIndexes race_indexes(const Record& race) {
  RaceIndexes indexes;
  std::set<std::uint32_t> shared_morphs;
  int sex = -1;
  Signature previous{};
  for (const auto& sub : race.subrecords) {
    const bool marker = sub.data.empty() && previous == sig_nam0;
    if (marker && sub.signature == sig_mnam) {
      sex = 0;
    } else if (marker && sub.signature == sig_fnam) {
      sex = 1;
    } else if (sub.signature == sig_msid && sub.data.size() >= 4) {
      shared_morphs.insert(read_u32(sub));
    } else if (sex >= 0 && sub.data.size() >= 4) {
      if (sub.signature == sig_mppi) indexes.morphs[sex].insert(read_u32(sub));
      if (sub.signature == sig_fmri) indexes.faces[sex].insert(read_u32(sub));
      if (sub.signature == sig_teti) {
        std::uint16_t index = 0;
        std::memcpy(&index, sub.data.data() + 2, sizeof index);
        indexes.tints[sex].insert(index);
      }
    }
    previous = sub.signature;
  }
  for (auto& morphs : indexes.morphs) morphs.insert(shared_morphs.begin(), shared_morphs.end());
  return indexes;
}

std::string hex8(std::uint32_t value) {
  char text[9];
  std::snprintf(text, sizeof text, "%08X", value);
  return text;
}

}  // namespace

void check_race_indexes(const Plugin& plugin, std::span<const Record* const> records,
                        const WinnerMap& winners, const std::set<PluginKey>* loaded_plugins,
                        FindingSink& sink) {
  const auto context = plugin_form_id_context(plugin);
  std::map<FormKey, RaceIndexes> cache;
  std::optional<Record> scratch;
  for (const auto* original : records) {
    if (original->header.signature != sig_npc_ || original->header.flags.is_deleted() ||
        original->undecodable) {
      continue;
    }
    scratch.reset();
    const Record& record = transient_view(*original, scratch);
    std::optional<FormKey> race_key;
    bool female = false;
    bool has_race = false;
    for (const auto& sub : record.subrecords) {
      if (sub.signature == sig_rnam && sub.data.size() == 4) {
        has_race = true;
        race_key = stored_form_key(sub, context);
      } else if (sub.signature == sig_acbs && sub.data.size() >= 4) {
        female = (read_u32(sub) & k_female_flag) != 0;
      }
    }
    if (has_race && race_key && loaded_plugins != nullptr &&
        !loaded_plugins->contains(race_key->owner())) {
      continue;
    }
    const RaceIndexes* race = nullptr;
    const auto found = race_key ? winners.find(*race_key) : winners.end();
    if (found != winners.end() && found->second.record != nullptr && !found->second.record->undecodable) {
      auto cached = cache.find(*race_key);
      if (cached == cache.end()) {
        std::optional<Record> race_scratch;
        cached = cache.emplace(*race_key, race_indexes(transient_view(*found->second.record,
                                                                      race_scratch))).first;
      }
      race = &cached->second;
    }
    for (const auto& sub : record.subrecords) {
      const bool morph_keys = sub.signature == sig_msdk;
      const bool face = sub.signature == sig_fmri && sub.data.size() == 4;
      const bool tint = sub.signature == sig_teti && sub.data.size() == 4;
      if (!morph_keys && !face && !tint) continue;
      const std::size_t count = morph_keys ? sub.data.size() / 4 : 1;
      for (std::size_t i = 0; i < count; ++i) {
        std::uint32_t value = 0;
        std::size_t offset = 4 * i;
        if (tint) {
          std::uint16_t index = 0;
          std::memcpy(&index, sub.data.data() + 2, sizeof index);
          value = index;
          offset = 2;
        } else {
          std::memcpy(&value, sub.data.data() + offset, sizeof value);
        }
        if (race != nullptr) {
          const auto& table = morph_keys ? race->morphs[female]
                              : face     ? race->faces[female]
                                         : race->tints[female];
          if (table.contains(value)) continue;
        }
        const char* kind = morph_keys ? "Morph index" : face ? "Face morph index" : "Tint Layer Index";
        const std::string number = tint ? std::to_string(value) : hex8(value);
        CheckFinding finding;
        finding.severity = CheckSeverity::warning;
        finding.plugin = plugin.key;
        finding.record = record.form_key;
        finding.subrecord = sub.signature;
        finding.offset = offset;
        if (race == nullptr) {
          finding.code = CheckCode::race_unresolved_for_index;
          finding.message = std::string("Could not resolve ") +
                            (morph_keys ? "morph" : face ? "face morph" : "tint layer") +
                            " index " + number;
        } else {
          finding.code = morph_keys ? CheckCode::morph_index_not_found
                         : face     ? CheckCode::face_morph_index_not_found
                                    : CheckCode::tint_layer_index_not_found;
          finding.target = *race_key;
          finding.message = std::string(kind) + " [" + number + "] not found in " +
                            race_key->to_string();
        }
        sink.add(std::move(finding));
      }
    }
  }
}

}  // namespace fo4

namespace fo4 {
namespace {

std::map<FormKey, const Record*> index_records(const Plugin& plugin) {
  std::map<FormKey, const Record*> out;
  for (const auto* record : collect_records(plugin)) out.try_emplace(record->form_key, record);
  return out;
}

std::map<Signature, std::vector<const std::vector<std::byte>*>> by_signature(const Record& record) {
  std::map<Signature, std::vector<const std::vector<std::byte>*>> out;
  for (const auto& sub : record.subrecords) out[sub.signature].push_back(&sub.data);
  return out;
}

bool same_payloads(const std::vector<const std::vector<std::byte>*>& a,
                   const std::vector<const std::vector<std::byte>*>& b) {
  return std::equal(a.begin(), a.end(), b.begin(), b.end(),
                    [](const auto* x, const auto* y) { return *x == *y; });
}

bool same_subrecord(const Subrecord& a, const Subrecord& b) {
  return a.signature == b.signature && a.data == b.data;
}

void add_reordered(const Record& before, const Record& after, std::vector<Signature>& out) {
  const auto& a = before.subrecords;
  const auto& b = after.subrecords;
  std::size_t head = 0;
  while (head < a.size() && head < b.size() && same_subrecord(a[head], b[head])) ++head;
  std::size_t tail = 0;
  while (tail < a.size() - head && tail < b.size() - head &&
         same_subrecord(a[a.size() - 1 - tail], b[b.size() - 1 - tail])) {
    ++tail;
  }
  for (std::size_t i = head; i < a.size() - tail; ++i) out.push_back(a[i].signature);
  for (std::size_t i = head; i < b.size() - tail; ++i) out.push_back(b[i].signature);
}

RecordDiff make_diff(const Record& record, RecordChange change) {
  return RecordDiff{.key = record.form_key,
                    .signature = record.header.signature,
                    .change = change,
                    .header_changed = false,
                    .placement_changed = false,
                    .changed_subrecords = {}};
}

RecordDiff compare(const Record& before, const Record& after) {
  auto diff = make_diff(after, RecordChange::changed);
  constexpr auto ignored = RecordFlags::compressed;
  diff.header_changed = before.header.signature != after.header.signature ||
                        (before.header.flags.value() & ~ignored) !=
                            (after.header.flags.value() & ~ignored);
  const auto old_subs = by_signature(before);
  const auto new_subs = by_signature(after);
  for (const auto& [signature, payloads] : new_subs) {
    const auto old = old_subs.find(signature);
    if (old == old_subs.end() || !same_payloads(old->second, payloads)) {
      diff.changed_subrecords.push_back(signature);
    }
  }
  for (const auto& [signature, payloads] : old_subs) {
    if (!new_subs.contains(signature)) diff.changed_subrecords.push_back(signature);
  }
  if (diff.changed_subrecords.empty()) add_reordered(before, after, diff.changed_subrecords);
  std::sort(diff.changed_subrecords.begin(), diff.changed_subrecords.end());
  diff.changed_subrecords.erase(
      std::unique(diff.changed_subrecords.begin(), diff.changed_subrecords.end()),
      diff.changed_subrecords.end());
  return diff;
}

}  // namespace

std::vector<RecordDiff> diff_plugins(const Plugin& before, const Plugin& after) {
  const auto old_records = index_records(before);
  const auto new_records = index_records(after);
  const auto old_places = record_placements(before);
  const auto new_places = record_placements(after);
  std::vector<RecordDiff> out;
  for (const auto& [key, record] : new_records) {
    const auto old = old_records.find(key);
    if (old == old_records.end()) {
      out.push_back(make_diff(*record, RecordChange::added));
      continue;
    }
    auto diff = compare(*old->second, *record);
    const auto old_place = old_places.find(key);
    const auto new_place = new_places.find(key);
    diff.placement_changed = (old_place == old_places.end()) != (new_place == new_places.end()) ||
                             (old_place != old_places.end() && new_place != new_places.end() &&
                              old_place->second != new_place->second);
    if (diff.header_changed || diff.placement_changed || !diff.changed_subrecords.empty()) {
      out.push_back(std::move(diff));
    }
  }
  for (const auto& [key, record] : old_records) {
    if (!new_records.contains(key)) {
      out.push_back(make_diff(*record, RecordChange::removed));
    }
  }
  return out;
}

}  // namespace fo4
