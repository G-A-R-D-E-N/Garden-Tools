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
