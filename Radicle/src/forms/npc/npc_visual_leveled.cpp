#include "npc_visual_detail.hpp"

#include "fo4/forms/leveled_list.hpp"
#include "fo4/forms/typed_rpg.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <iterator>
#include <string>
#include <utility>
#include <vector>
#include "fo4/forms/npc_visual.hpp"
#include <cstring>
#include <initializer_list>

namespace fo4::forms {
namespace detail {

using env::Environment;
using env::RecordRef;

constexpr std::uint8_t k_leveled_all_levels = 0x01;
constexpr std::uint8_t k_leveled_use_all = 0x04;

namespace {

// Constraint: Fallout4.exe 1.11.240 holds 0 for both level difference settings (no lower bound), so a missing GMST means 0.
std::int32_t read_level_difference(const Environment& env, std::string_view setting, std::vector<std::string>* stubs) {
  for (const auto* ref : env.winners_of(sig_gmst)) {
    if (ref->record->header.flags.is_deleted()) continue;
    const auto* edid = find_subrecord(*ref->record, sig_edid);
    if (edid == nullptr) continue;
    const auto name = zstring_view(*edid);
    if (!name || !text::equals_folded(*name, setting)) continue;
    try {
      const auto info = decode_game_setting(env, *ref);
      return info.has_data ? info.int_value : 0;
    } catch (const TypedRpgError& error) {
      add_stub(stubs, std::string(setting) + " did not decode: " + error.what());
      return 0;
    }
  }
  return 0;
}

std::int32_t level_difference(const Environment& env, bool items, LeveledTrace* trace, std::vector<std::string>* stubs) {
  const std::string_view setting = items ? "iLevItemLevelDifferenceMax" : "iLevCharLevelDifferenceMax";
  if (trace == nullptr) return read_level_difference(env, setting, stubs);
  auto& cached = items ? trace->item_level_difference : trace->actor_level_difference;
  if (!cached) cached = read_level_difference(env, setting, stubs);
  return *cached;
}

}  // namespace

std::vector<FormKey> pick_leveled_impls(const Environment& env,
                                       const FormKey& list_key,
                                       std::uint16_t level,
                                       std::uint64_t seed,
                                       std::size_t depth,
                                       std::vector<std::string>* stubs,
                                       std::size_t& budget,
                                       bool* seed_dependent,
                                       LeveledTrace* trace,
                                       std::uint8_t forced_flags,
                                       std::uint8_t* own_flags) {
  if (trace != nullptr) trace->deepest = std::max(trace->deepest, depth);
  if (depth >= k_max_leveled_depth) {
    add_stub(stubs, "leveled list " + list_key.to_string() + " nests deeper than 8; stopped");
    note_reason(trace, LeveledPickReason::depth_exceeded);
    return {};
  }
  if (budget == 0) {
    add_stub(stubs, "leveled list " + list_key.to_string() +
                        " exceeded the 1024-node budget; stopped");
    note_reason(trace, LeveledPickReason::budget_exceeded);
    return {};
  }
  --budget;
  const auto* raw_ref = env.winner(list_key);
  if (raw_ref == nullptr || raw_ref->record->header.flags.is_deleted()) {
    add_stub(stubs, "leveled list " + list_key.to_string() + " not found");
    note_reason(trace, LeveledPickReason::list_missing);
    return {};
  }
  if (raw_ref->record->undecodable) {
    add_stub(stubs, "leveled list " + list_key.to_string() + " is undecodable");
    note_reason(trace, LeveledPickReason::undecodable);
    return {};
  }
  const auto list_signature = raw_ref->record->header.signature;
  if (list_signature != sig_lvln && list_signature != sig_lvli && list_signature != sig_lvlc) {
    add_stub(stubs, "leveled list " + list_key.to_string() + " is a " +
                        list_signature.to_string() + " record");
    note_reason(trace, LeveledPickReason::not_leveled_list);
    return {};
  }

  LeveledList list;
  try {
    list = decode_leveled_list(env.plugin(raw_ref->plugin), list_key);
  } catch (const LeveledListError& error) {
    add_stub(stubs, "leveled list " + list_key.to_string() + " did not decode: " + error.what());
    note_reason(trace, LeveledPickReason::undecodable);
    return {};
  }

  const auto base = seed_of(seed, list_key);
  const auto flags = static_cast<std::uint8_t>(list.flags | forced_flags);
  if (trace != nullptr && depth == 0) trace->top_flags = flags;
  if (own_flags != nullptr) *own_flags = flags;
  if (list.use_global) {
    add_stub(stubs, "leveled list " + list_key.to_string() +
                        " reads its chance none from global " + list.use_global->to_string() +
                        "; the stored value is used");
    if (seed_dependent != nullptr) *seed_dependent = true;
  }
  if (seed_dependent != nullptr) {
    const bool any_chance_none = list.chance_none > 0 ||
        std::any_of(list.entries.begin(), list.entries.end(),
                    [](const LeveledListEntry& entry) { return entry.chance_none > 0; });
    if (any_chance_none) *seed_dependent = true;
  }
  if (list.chance_none > 0 && mix64(base ^ k_salt_chance_none) % 100u < list.chance_none) {
    add_stub(stubs, "note: leveled list " + list_key.to_string() + " rolled its chance none");
    note_reason(trace, LeveledPickReason::chance_none);
    return {};
  }

  auto* instances = trace != nullptr ? trace->instances : nullptr;
  const LeveledPathScope path_scope(instances);
  const auto use_all = list_signature == sig_lvli && (flags & k_leveled_use_all) != 0;
  if (instances != nullptr) level = enter_leveled_list(*instances, env, *raw_ref, list, base, level, use_all && (flags & k_leveled_calc_each) == 0, stubs);

  std::vector<const LeveledListEntry*> candidates;
  for (const auto& entry : list.entries) {
    if (entry.item.owner().empty()) continue;
    if (entry.level > level) continue;
    candidates.push_back(&entry);
  }
  if (candidates.empty()) {
    std::uint16_t lowest = 0xFFFF;
    for (const auto& entry : list.entries) {
      if (entry.item.owner().empty()) continue;
      lowest = std::min(lowest, entry.level);
    }
    auto text = "leveled list " + list_key.to_string() + " has no entry at level " +
                std::to_string(level);
    if (lowest != 0xFFFF) {
      text = "note: " + text + "; the lowest entry is at level " + std::to_string(lowest);
    }
    add_stub(stubs, std::move(text));
    note_reason(trace, LeveledPickReason::no_entry_at_level);
    return {};
  }

  if (!use_all) {
    std::int64_t lower = level;
    if ((flags & k_leveled_all_levels) != 0) {
      const auto difference = level_difference(env, list_signature == sig_lvli, trace, stubs);
      lower = difference == 0 ? 0 : static_cast<std::int64_t>(level) - difference;
    }
    std::uint16_t highest = 0;
    for (const auto* candidate : candidates) {
      highest = std::max(highest, candidate->level);
    }
    const auto floor = std::min<std::int64_t>(lower, highest);
    candidates.erase(std::remove_if(candidates.begin(), candidates.end(),
                                    [floor](const LeveledListEntry* candidate) {
                                      return candidate->level < floor;
                                    }),
                     candidates.end());
  }

  if (seed_dependent != nullptr && candidates.size() > 1) *seed_dependent = true;

  if (!use_all) {
    const auto count = static_cast<std::uint64_t>(candidates.size());
    const auto* chosen = candidates[mix64(base ^ k_salt_pick ^ static_cast<std::uint64_t>(depth)) % count];
    candidates.assign(1, chosen);
  }

  const std::size_t cap = use_all ? list.max_count : 0;
  const auto first_count = trace != nullptr ? trace->counts.size() : 0;
  std::size_t survivors = 0;
  std::vector<FormKey> picked;
  for (const auto* candidate : candidates) {
    if (cap != 0 && picked.size() >= cap) break;
    const auto index = static_cast<std::uint64_t>(candidate - list.entries.data());
    const auto entry_roll = mix64(fnv_mix(base ^ k_salt_entry, index));
    if (candidate->chance_none > 0 && entry_roll % 100u <= candidate->chance_none) continue;
    ++survivors;
    if (candidate->count == 0) continue;
    const auto* item_ref = winner_of(env, candidate->item);
    if (item_ref == nullptr) {
      add_stub(stubs, "leveled list " + list_key.to_string() + " picks " +
                          candidate->item.to_string() + " which is not a live record");
      note_reason(trace, LeveledPickReason::nothing_live);
      continue;
    }
    const auto item_signature = item_ref->record->header.signature;
    if (item_signature == sig_lvln || item_signature == sig_lvli || item_signature == sig_lvlc) {
      const auto nested_seed = seed_of(seed, candidate->item);
      const auto nested_first = trace != nullptr ? trace->counts.size() : 0;
      std::uint8_t nested_flags = 0;
      for (std::uint32_t roll = 0;; ++roll) {
        if (picked.size() >= k_max_leveled_total_entries) {
          add_stub(stubs, "leveled list " + candidate->item.to_string() + " exceeded the " +
                              std::to_string(k_max_leveled_total_entries) + "-entry cap across rolls; stopped");
          note_reason(trace, LeveledPickReason::budget_exceeded);
          break;
        }
        const bool exhausted = budget == 0;
        for (auto& nested : pick_leveled_impls(env, candidate->item, level, roll_seed(nested_seed, roll), depth + 1,
                                               stubs, budget, seed_dependent, trace, 0, &nested_flags)) {
          picked.push_back(std::move(nested));
        }
        if (exhausted || (cap != 0 && picked.size() >= cap) || (nested_flags & k_leveled_calc_each) == 0 || roll + 1 >= static_cast<std::uint32_t>(candidate->count)) break;
      }
      if ((nested_flags & k_leveled_calc_each) == 0 && trace != nullptr) {
        for (auto at = nested_first; at < trace->counts.size(); ++at) {
          const auto scaled = static_cast<std::uint32_t>(trace->counts[at]) * static_cast<std::uint32_t>(candidate->count);
          trace->counts[at] = static_cast<std::uint16_t>(std::min<std::uint32_t>(scaled, 0xFFFFu));
        }
      }
      continue;
    }
    picked.push_back(candidate->item);
    if (trace != nullptr) trace->counts.push_back(candidate->count);
    if (instances != nullptr) instances->picked.push_back(instances->path);
  }
  if (survivors == 0) {
    add_stub(stubs, "note: leveled list " + list_key.to_string() +
                        (use_all ? " rolled out every entry at level " : " rolled the chance none of its picked entry at level ") +
                        std::to_string(level));
    note_reason(trace, LeveledPickReason::entries_rolled_out);
    return {};
  }
  if (cap != 0 && picked.size() > cap) {
    picked.erase(picked.begin() + static_cast<std::ptrdiff_t>(cap), picked.end());
    if (trace != nullptr) trace->counts.resize(first_count + cap);
    if (instances != nullptr) instances->picked.resize(first_count + cap);
  }
  return picked;
}

LeveledCountedPick pick_leveled_counted_traced(const Environment& env,
                                               const FormKey& list,
                                               std::uint16_t level,
                                               std::uint64_t seed,
                                               std::uint32_t count,
                                               std::vector<std::string>* stubs,
                                               std::uint8_t flags_override,
                                               LeveledTrace& trace) {
  LeveledCountedPick result;
  std::size_t budget = k_max_leveled_nodes;
  result.entries = pick_leveled_impls(env, list, level, seed, 0, stubs, budget, nullptr, &trace, flags_override);
  result.rolls = 1;
  const bool each = (flags_override & k_leveled_calc_each) != 0 ||
                    (trace.top_flags && (*trace.top_flags & k_leveled_calc_each) != 0);
  result.multiplier = each ? 1u : count;
  std::size_t spent = k_max_leveled_nodes - budget;
  for (std::uint32_t roll = 1; each && roll < count; ++roll) {
    if (spent >= k_max_leveled_total_nodes) {
      add_stub(stubs, "leveled list " + list.to_string() + " exceeded the " +
                          std::to_string(k_max_leveled_total_nodes) + "-node budget across rolls; stopped");
      trace.reason = LeveledPickReason::budget_exceeded;
      break;
    }
    if (result.entries.size() >= k_max_leveled_total_entries) {
      add_stub(stubs, "leveled list " + list.to_string() + " exceeded the " +
                          std::to_string(k_max_leveled_total_entries) + "-entry cap across rolls; stopped");
      trace.reason = LeveledPickReason::budget_exceeded;
      break;
    }
    const auto allowance = std::min(k_max_leveled_nodes, k_max_leveled_total_nodes - spent);
    budget = allowance;
    auto drawn = pick_leveled_impls(env, list, level, roll_seed(seed, roll), 0, stubs, budget, nullptr, &trace,
                                    flags_override);
    result.entries.insert(result.entries.end(), std::make_move_iterator(drawn.begin()),
                          std::make_move_iterator(drawn.end()));
    spent += allowance - budget;
    ++result.rolls;
  }
  if (result.entries.size() > k_max_leveled_total_entries) {
    result.entries.resize(k_max_leveled_total_entries);
    trace.counts.resize(k_max_leveled_total_entries);
    if (trace.instances != nullptr) trace.instances->picked.resize(k_max_leveled_total_entries);
    add_stub(stubs, "leveled list " + list.to_string() + " picked more than " +
                        std::to_string(k_max_leveled_total_entries) + " entries; the rest were dropped");
    trace.reason = LeveledPickReason::budget_exceeded;
  }
  result.counts = std::move(trace.counts);
  result.reason = trace.reason.value_or(LeveledPickReason::nothing_live);
  if (!result.entries.empty() && !is_limit_reason(result.reason)) {
    result.reason = LeveledPickReason::picked;
  }
  result.depth_used = trace.deepest;
  return result;
}

}
}

// --- merged from npc/armor_visual_summary.cpp ---
namespace fo4::forms {
namespace {

constexpr Signature k_arma = Signature::from_string("ARMA");
constexpr Signature k_race = Signature::from_string("RACE");
constexpr Signature k_rnam = Signature::from_string("RNAM");
constexpr Signature k_modl = Signature::from_string("MODL");

std::optional<FormKey> resolve_subrecord_link(const env::Environment& environment,
                                              const env::RecordRef& ref,
                                              const Subrecord& subrecord) {
  if (subrecord.data.size() != 4) return std::nullopt;
  std::uint32_t raw = 0;
  std::memcpy(&raw, subrecord.data.data(), sizeof(raw));
  const auto key = environment.resolve_link(ref, RawFormId(raw));
  if (key == FormKey{}) return std::nullopt;
  return key;
}

std::vector<FormKey> collect_subrecord_links(const env::Environment& environment,
                                             const env::RecordRef& ref,
                                             std::initializer_list<Signature> signatures) {
  std::vector<FormKey> out;
  if (ref.record == nullptr) return out;
  for (const auto& subrecord : ref.record->subrecords) {
    if (std::find(signatures.begin(), signatures.end(), subrecord.signature) == signatures.end()) {
      continue;
    }
    if (const auto key = resolve_subrecord_link(environment, ref, subrecord)) {
      out.push_back(*key);
    }
  }
  return out;
}

}  // namespace

std::vector<FormKey> decode_armor_races(const env::Environment& environment,
                                        const env::RecordRef& armor) {
  std::vector<FormKey> races;
  for (const auto& addon_key : collect_subrecord_links(environment, armor, {k_modl})) {
    const auto* addon = environment.winner(addon_key);
    if (addon == nullptr || addon->record == nullptr || addon->record->header.signature != k_arma) {
      continue;
    }
    for (const auto& race : collect_subrecord_links(environment, *addon, {k_rnam, k_modl})) {
      const auto* race_ref = environment.winner(race);
      if (race_ref == nullptr || race_ref->record == nullptr ||
          race_ref->record->header.signature != k_race) {
        continue;
      }
      if (std::find(races.begin(), races.end(), race) == races.end()) {
        races.push_back(race);
      }
    }
  }
  return races;
}

std::optional<FormKey> decode_armor_default_race(const env::Environment& environment,
                                                 const env::RecordRef& armor,
                                                 std::span<const FormKey> available_races) {
  const auto own = collect_subrecord_links(environment, armor, {k_rnam});
  if (!own.empty()) return own.front();
  if (!available_races.empty()) return available_races.front();
  return std::nullopt;
}

ArmorVisualSummary decode_armor_visual_summary(const env::Environment& environment,
                                               const env::RecordRef& armor,
                                               std::optional<FormKey> requested_race,
                                               bool female,
                                               bool first_person) {
  ArmorVisualSummary summary;
  summary.available_races = decode_armor_races(environment, armor);
  summary.selected_race = requested_race.has_value()
                              ? requested_race
                              : decode_armor_default_race(environment, armor, summary.available_races);
  summary.female = female;
  if (summary.selected_race.has_value()) {
    summary.addons = decode_armor_addons(environment, armor, *summary.selected_race, female, first_person);
  }
  return summary;
}

}  // namespace fo4::forms
