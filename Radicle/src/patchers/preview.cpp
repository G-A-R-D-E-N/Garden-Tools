#include "patcher_internal.hpp"

#include "fo4/binary/raw.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace fo4::patchers {
namespace {

class Collector {
public:
  Collector(const detail::Resolver& resolver, EntryPreview& entry, std::size_t limit)
      : resolver_(resolver), entry_(entry), limit_(limit) {}

  void add(std::string_view role, const FormRef& ref) {
    if (ref.kind == FormRefKind::none || ref.kind == FormRefKind::malformed || ref.kind == FormRefKind::plugin_name) return;
    const auto resolution = resolver_.resolve(ref, {});
    if (resolution.winner == nullptr) {
      entry_.notes.push_back(std::string(role) + " '" + ref.text + "' is not in the load order");
      return;
    }
    ++entry_.total_targets;
    if (entry_.targets.size() < limit_) {
      entry_.targets.push_back(resolver_.describe(role, resolution));
    } else {
      entry_.truncated = true;
    }
  }

  void add_record(std::string_view role, const env::RecordRef* ref) {
    detail::Resolution resolution;
    resolution.winner = ref;
    ++entry_.total_targets;
    if (entry_.targets.size() < limit_) entry_.targets.push_back(resolver_.describe(role, resolution));
    else entry_.truncated = true;
  }

private:
  const detail::Resolver& resolver_;
  EntryPreview& entry_;
  std::size_t limit_;
};

std::string lowered(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return out;
}

constexpr std::uint32_t k_female = 0x1u;
constexpr std::uint32_t k_unique = 0x20u;
constexpr std::uint32_t k_pc_level_mult = 0x80u;
constexpr std::uint32_t k_summonable = 0x4000u;
constexpr std::size_t k_acbs_level = 6;
constexpr std::size_t k_acbs_template_flags = 14;
constexpr std::size_t k_acbs_size = 16;

struct Npc {
  const env::RecordRef* ref{nullptr};
  std::set<FormKey> links;
  std::vector<std::string> names;
  std::string owner;
  std::uint32_t flags{0};
  std::uint16_t level{0};
  bool templated{true};
};

struct Term {
  bool exclude{false};
  bool text{false};
  bool plugin{false};
  std::string value;
  std::vector<FormKey> keys;
};

struct Caveats {
  bool templated{false};
  bool scaled{false};
  bool unapplied_trait{false};
};

using Group = std::vector<Term>;

// Invariant: an NPC passes when it matches no excluded term and, if any group has a kept term, every kept term of one group.
bool passes(const Npc& npc, const std::vector<Group>& groups) {
  const auto matches = [&](const Term& term) {
    if (term.plugin) return npc.owner == term.value;
    if (!term.text) {
      return std::any_of(term.keys.begin(), term.keys.end(), [&](const FormKey& key) { return npc.links.contains(key); });
    }
    const bool partial = term.value.starts_with('*');
    const auto needle = partial ? std::string_view(term.value).substr(1) : std::string_view(term.value);
    return std::any_of(npc.names.begin(), npc.names.end(), [&](const std::string& name) {
      return partial ? name.find(needle) != std::string::npos : name == needle;
    });
  };
  bool any_kept = false;
  bool kept_match = false;
  for (const auto& group : groups) {
    bool all = true;
    bool kept = false;
    for (const auto& term : group) {
      if (term.exclude && matches(term)) return false;
      if (term.exclude) continue;
      kept = true;
      all = all && matches(term);
    }
    any_kept = any_kept || kept;
    kept_match = kept_match || (kept && all);
  }
  return !any_kept || kept_match;
}

class Targets {
public:
  Targets(const env::Environment& env, const detail::Resolver& resolver) : env_(env), resolver_(resolver) {}

  const std::vector<Npc>& npcs() {
    if (npcs_) return *npcs_;
    npcs_.emplace();
    for (const auto* ref : env_.winners_of(sig("NPC_"))) {
      if (ref == nullptr || ref->record == nullptr) continue;
      const auto metadata = env_.metadata(*ref);
      Npc npc{ref, {metadata.form_key}, {}, {}};
      npc.owner = lowered(metadata.form_key.owner().filename());
      if (metadata.editor_id) npc.names.push_back(lowered(*metadata.editor_id));
      if (metadata.name.kind == env::NameKind::inline_text) npc.names.push_back(lowered(metadata.name.text));
      for (const auto& sub : ref->record->subrecords) {
        if (sub.signature == sig("ACBS") && sub.data.size() >= k_acbs_size) {
          npc.flags = binary::raw::read_u32(sub.data, 0);
          npc.level = binary::raw::read_u16(sub.data, k_acbs_level);
          npc.templated = binary::raw::read_u16(sub.data, k_acbs_template_flags) != 0;
          continue;
        }
        const bool list = sub.signature == sig("KWDA");
        if (!list && std::find(k_link_subrecords.begin(), k_link_subrecords.end(), sub.signature) == k_link_subrecords.end()) {
          continue;
        }
        for (std::size_t at = 0; at + 4 <= sub.data.size(); at += 4) {
          const auto key = env_.resolve_link(*ref, RawFormId{binary::raw::read_u32(sub.data, at)});
          npc.links.insert(key);
          if (const auto* keyword = list ? env_.winner(key) : nullptr) {
            if (const auto id = env_.metadata(*keyword).editor_id) npc.names.push_back(lowered(*id));
          }
          if (!list) break;
        }
      }
      npcs_->push_back(std::move(npc));
    }
    return *npcs_;
  }

  std::vector<const env::RecordRef*> placed(const FormKey& base) {
    if (!placed_) {
      placed_.emplace();
      for (const auto signature : detail::k_placed) {
        for (const auto* ref : env_.winners_of(signature)) {
          if (ref == nullptr || ref->record == nullptr) continue;
          for (const auto& sub : ref->record->subrecords) {
            if (sub.signature != sig("NAME") || sub.data.size() < 4) continue;
            (*placed_)[env_.resolve_link(*ref, RawFormId{binary::raw::read_u32(sub.data, 0)})].push_back(ref);
            break;
          }
        }
      }
    }
    const auto found = placed_->find(base);
    return found == placed_->end() ? std::vector<const env::RecordRef*>{} : found->second;
  }

  // Requires: `field` is one SPID filter field; a term that cannot be applied fills `problem` and stops.
  std::vector<Group> groups(std::string_view field, bool text, std::string& problem) const {
    std::vector<Group> out;
    if (detail::is_none_token(field)) return out;
    for (const auto piece : detail::split_spans(field, {0, field.size()}, ',', false)) {
      Group group;
      for (const auto part : detail::split_spans(field, piece, '+', false)) {
        auto value = detail::slice(field, part);
        if (value.empty()) continue;
        Term term;
        term.exclude = value.front() == '-';
        if (term.exclude) value.remove_prefix(1);
        value = detail::trim(value);
        term.text = text;
        term.value = lowered(value);
        if (!text) {
          const auto ref = detail::parse_spid_filter_ref(value, {0, value.size()});
          if (ref.kind == FormRefKind::plugin_name) {
            term.plugin = true;
            term.value = lowered(ref.text);
          } else {
            const auto resolution = resolver_.resolve(ref, detail::k_spid_filterable);
            if (resolution.status != detail::Resolution::Status::ok) {
              problem = "filter '" + std::string(value) + "' is not a form this preview can match in the load order";
              return {};
            }
            expand(resolution.key, term.keys);
          }
        }
        group.push_back(std::move(term));
      }
      if (!group.empty()) out.push_back(std::move(group));
    }
    return out;
  }

private:
  static constexpr std::array<Signature, 10> k_link_subrecords{sig("RNAM"), sig("CNAM"), sig("SNAM"), sig("ZNAM"), sig("DOFT"),
                                                               sig("VTCK"), sig("WNAM"), sig("TPLT"), sig("SPLO"), sig("PRKR")};

  // Invariant: a FormList expands to its non-list members and a cycle stops at its first repeat.
  void expand(const FormKey& key, std::vector<FormKey>& out) const {
    std::set<FormKey> seen;
    std::vector<FormKey> pending{key};
    while (!pending.empty()) {
      const auto current = pending.back();
      pending.pop_back();
      if (!seen.insert(current).second) continue;
      const auto* ref = env_.winner(current);
      if (ref == nullptr || ref->record == nullptr || env_.metadata(*ref).signature != sig("FLST")) {
        out.push_back(current);
        continue;
      }
      for (const auto& sub : ref->record->subrecords) {
        if (sub.signature != sig("LNAM") || sub.data.size() < 4) continue;
        pending.push_back(env_.resolve_link(*ref, RawFormId{binary::raw::read_u32(sub.data, 0)}));
      }
    }
  }

  const env::Environment& env_;
  const detail::Resolver& resolver_;
  std::optional<std::vector<Npc>> npcs_;
  std::optional<std::map<FormKey, std::vector<const env::RecordRef*>>> placed_;
};

std::string join(const std::vector<std::string>& parts, std::string_view separator) {
  std::string out;
  for (const auto& part : parts) {
    if (!out.empty()) out += separator;
    out += part;
  }
  return out;
}

void preview_robco(const RobcoEntry& robco, Collector& collector, EntryPreview& entry) {
  std::vector<std::string> keys;
  for (const auto& segment : robco.segments) {
    keys.push_back(segment.key);
    for (const auto& item : segment.items) collector.add(segment.key, item.form);
  }
  entry.summary = "RobCo: " + join(keys, " + ");
}

bool passes_actor(const SpidEntry& spid, const Npc& npc, Caveats& caveats) {
  if (!spid.level && spid.trait_list.empty()) return true;
  if (npc.templated) {
    caveats.templated = true;
    return true;
  }
  if (spid.level) {
    const auto level = static_cast<std::int64_t>(npc.level);
    if ((npc.flags & k_pc_level_mult) != 0) caveats.scaled = true;
    else if (level < spid.level->min || (spid.level->max && level > *spid.level->max)) return false;
  }
  for (const auto& trait : spid.trait_list) {
    bool has = false;
    switch (trait.letter) {
      case 'F': has = (npc.flags & k_female) != 0; break;
      case 'M': has = (npc.flags & k_female) == 0; break;
      case 'U': has = (npc.flags & k_unique) != 0; break;
      case 'S': has = (npc.flags & k_summonable) != 0; break;
      default: caveats.unapplied_trait = true; continue;
    }
    if (has == trait.negated) return false;
  }
  return true;
}

void preview_spid(const SpidEntry& spid, Collector& collector, EntryPreview& entry, Targets& targets) {
  entry.summary = "SPID " + spid.type + ": " + spid.form.text;
  if (spid.chance) {
    entry.summary += " at " + detail::number_text(*spid.chance) + "% chance";
  }
  if (spid.count) {
    entry.summary += ", count " + std::to_string(*spid.count);
    if (spid.count_max) entry.summary += "-" + std::to_string(*spid.count_max);
  }
  collector.add(spid.type, spid.form);
  for (const auto& form : spid.forms) collector.add("filter", form);
  const auto field = [&](std::size_t index) {
    return index < spid.fields.size() ? std::string_view(spid.fields[index]) : std::string_view{};
  };
  std::string problem;
  const auto strings = targets.groups(field(1), true, problem);
  const auto forms = targets.groups(field(2), false, problem);
  if (!problem.empty()) {
    entry.notes.push_back("matching NPCs are not listed: " + problem);
    return;
  }
  std::size_t matched = 0;
  Caveats caveats;
  for (const auto& npc : targets.npcs()) {
    if (!passes(npc, strings) || !passes(npc, forms) || !passes_actor(spid, npc, caveats)) continue;
    ++matched;
    collector.add_record("NPC", npc.ref);
  }
  if (matched == 0) entry.notes.push_back("no NPC in the load order matches the filters");
  if (caveats.templated) {
    entry.notes.push_back("level and trait filters are not applied to templated NPCs; they are listed because they take those values from a template");
  }
  if (caveats.scaled) entry.notes.push_back("NPCs with PC Level Mult follow the player's level, so the level filter is not applied to them");
  if (caveats.unapplied_trait) entry.notes.push_back("the C and L traits depend on race data and leveled-creature templates; they are not applied");
  if (!spid.skill_levels.empty()) entry.notes.push_back("skill filters are not applied, so the NPC list may include actors they exclude");
  if (spid.level_unsupported) entry.notes.push_back("part of the level filter could not be read and is not applied");
}

constexpr std::array<Signature, 1> k_cell{sig("CELL")};

void preview_bos(const BosEntry& bos, Collector& collector, EntryPreview& entry, Targets& targets,
                 const detail::Resolver& resolver, const env::Environment& env) {
  const bool transform = bos.section == BosSection::transforms;
  entry.summary = (transform ? "Transform " : "Swap ") + bos.original.text;
  if (!bos.swaps.empty()) {
    entry.summary += " for ";
    for (std::size_t i = 0; i < bos.swaps.size(); ++i) entry.summary += (i == 0 ? "" : ", ") + bos.swaps[i].text;
  }
  if (bos.chance && bos.chance->valid) entry.summary += " (" + detail::number_text(bos.chance->percent) + "%)";
  collector.add("original", bos.original);
  for (const auto& swap : bos.swaps) collector.add("swap", swap);
  if (bos.section == BosSection::forms && bos.original.kind != FormRefKind::none) {
    const auto base = resolver.resolve(bos.original, {});
    if (base.winner != nullptr) {
      std::set<FormKey> cells;
      std::set<FormKey> excluded;
      bool narrowable = !bos.conditions.empty();
      std::vector<std::string> unapplied;
      for (const auto& condition : bos.conditions) {
        const auto cell = resolver.resolve(condition, k_cell);
        if (cell.status == detail::Resolution::Status::ok) {
          (condition.negated ? excluded : cells).insert(cell.key);
        } else {
          unapplied.push_back((condition.negated ? "-" : "") + condition.text);
          narrowable = narrowable && condition.negated;
        }
      }
      for (const auto* ref : targets.placed(base.key)) {
        if (narrowable) {
          const auto cell = env.cell_of(*ref);
          if (!cells.empty() && (!cell || !cells.contains(*cell))) continue;
          if (cell && excluded.contains(*cell)) continue;
        }
        collector.add_record("placed reference", ref);
      }
      if (!narrowable && !bos.filters.empty()) {
        entry.notes.push_back("all placed references are listed; the section conditions " + join(bos.filters, ", ") +
                              " are only applied when every positive one is a cell");
      } else if (!unapplied.empty()) {
        entry.notes.push_back("negated conditions that are not cells are not applied: " + join(unapplied, ", "));
      }
      return;
    }
  }
  if (!bos.filters.empty()) entry.notes.push_back("only applies in: " + join(bos.filters, ", "));
}

}  // namespace

PreviewResult preview(const Document& document, const env::Environment& env, PreviewLimits limits) {
  const detail::Resolver resolver(env);
  Targets targets(env, resolver);
  PreviewResult result;
  for (std::size_t i = 0; i < document.lines().size(); ++i) {
    const auto& line = document.lines()[i];
    if (line.kind != LineKind::entry) continue;
    EntryPreview entry;
    entry.line = i + 1;
    Collector collector(resolver, entry, limits.targets_per_entry);
    if (const auto* robco = std::get_if<RobcoEntry>(&line.parsed)) preview_robco(*robco, collector, entry);
    else if (const auto* spid = std::get_if<SpidEntry>(&line.parsed)) preview_spid(*spid, collector, entry, targets);
    else if (const auto* bos = std::get_if<BosEntry>(&line.parsed)) {
      if (bos->section == BosSection::unknown) continue;
      preview_bos(*bos, collector, entry, targets, resolver, env);
    } else {
      continue;
    }
    ++result.total_entries;
    if (result.entries.size() < limits.max_entries) result.entries.push_back(std::move(entry));
    else result.truncated = true;
  }
  return result;
}

}  // namespace fo4::patchers
