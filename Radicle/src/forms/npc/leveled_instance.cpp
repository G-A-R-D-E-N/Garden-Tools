#include "fo4/forms/leveled_instance.hpp"

#include "gameplay_detail.hpp"
#include "npc_visual_detail.hpp"

#include "fo4/core/signature.hpp"
#include "fo4/forms/leveled_list.hpp"
#include "fo4/forms/npc_gameplay.hpp"
#include "fo4/forms/typed_rpg.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <utility>

namespace fo4::forms {
namespace {

using env::Environment;
using env::RecordRef;
using detail::add_stub;
using detail::LeveledInstanceState;
using detail::mix64;

constexpr Signature k_llkc = Signature::from_string("LLKC");
constexpr std::size_t k_llkc_stride = 8;
constexpr std::uint64_t k_salt_epic_chance = 0x8CB92BA72F3D8DD7ull;
constexpr std::uint64_t k_salt_epic_level = 0xA0761D6478BD642Full;
constexpr std::uint64_t k_salt_epic_keyword = 0xE7037ED1A0B428DBull;
constexpr std::string_view k_epic_keyword_object = "EpicLootEpicKeyword";
constexpr std::string_view k_epic_keyword_chance = "iEpicLootEpicKeywordChance";
constexpr std::string_view k_epic_weighting = "fEpicLootWeighting";

struct EpicBound {
  std::string_view player_mult;
  std::string_view player_base;
  std::string_view zone_base;
  std::string_view zone_mult;
};

constexpr EpicBound k_epic_min{"fEpicLootMinPCLevelMult", "fEpicLootMinPCLevelBase", "fEpicLootMinZoneLevelBase",
                               "fEpicLootMinZoneLevelMult"};
constexpr EpicBound k_epic_max{"fEpicLootMaxPCLevelMult", "fEpicLootMaxPCLevelBase", "fEpicLootMaxZoneLevelBase",
                               "fEpicLootMaxZoneLevelMult"};

std::optional<double> setting(LeveledInstanceState& state, const Environment& environment, std::string_view name) {
  try {
    const auto found = lookup_game_setting(environment, name);
    if (found && found->has_data) {
      if (found->kind == GameSettingKind::floating) return found->float_value;
      if (found->kind == GameSettingKind::integer) return found->int_value;
    }
  } catch (const TypedRpgError&) {
    state.missing_setting = name;
    return std::nullopt;
  }
  if (state.options->engine_default) {
    if (const auto value = state.options->engine_default(name)) {
      state.engine_default_used = true;
      return value;
    }
  }
  state.missing_setting = name;
  return std::nullopt;
}

std::optional<double> bound_of(LeveledInstanceState& state,
                               const Environment& environment,
                               const EpicBound& bound,
                               std::uint16_t level) {
  const auto player_mult = setting(state, environment, bound.player_mult);
  const auto player_base = setting(state, environment, bound.player_base);
  const auto zone_base = setting(state, environment, bound.zone_base);
  const auto zone_mult = setting(state, environment, bound.zone_mult);
  if (!player_mult || !player_base || !zone_base || !zone_mult) return std::nullopt;
  return *player_mult * state.options->player_level + *player_base + *zone_base + *zone_mult * level;
}

std::optional<std::uint16_t> epic_level(LeveledInstanceState& state,
                                        const Environment& environment,
                                        std::uint64_t base,
                                        std::uint16_t level) {
  const auto low = bound_of(state, environment, k_epic_min, level);
  const auto high = bound_of(state, environment, k_epic_max, level);
  const auto weighting = setting(state, environment, k_epic_weighting);
  if (!low || !high || !weighting) return std::nullopt;
  const double unit = static_cast<double>(mix64(base ^ k_salt_epic_level) >> 11) * 0x1.0p-53;
  const double value = *low + std::pow(unit, *weighting) * (*high - *low);
  if (!std::isfinite(value)) return std::nullopt;
  return static_cast<std::uint16_t>(std::clamp(value, 1.0, 65535.0));
}

std::optional<FormKey> epic_keyword(const Environment& environment) {
  const auto* found = environment.find_by_editor_id(k_epic_keyword_object, sig_dfob);
  if (found == nullptr) return std::nullopt;
  const auto* winner = environment.winner(found->record->form_key);
  if (winner == nullptr || winner->record->header.flags.is_deleted()) return std::nullopt;
  const auto* data = gameplay_detail::first_subrecord(*winner->record, sig_data);
  if (data == nullptr || data->data.size() != 4) return std::nullopt;
  return gameplay_detail::link_at(environment, *winner, *data, 0);
}

void add_epic_keyword(LeveledInstanceState& state, const Environment& environment, std::uint64_t base,
                      std::ptrdiff_t own_rows, bool use_all) {
  const auto chance = setting(state, environment, k_epic_keyword_chance);
  if (!chance || static_cast<double>(mix64(base ^ k_salt_epic_keyword) % 100u) >= *chance) return;
  const auto keyword = epic_keyword(environment);
  if (!keyword) {
    state.missing_setting = k_epic_keyword_object;
    return;
  }
  auto& keywords = state.path.keywords;
  const auto existing = std::find_if(keywords.begin(), keywords.end(),
                                     [&](const LeveledFilterKeyword& row) { return row.keyword == *keyword; });
  if (existing == keywords.end()) {
    keywords.push_back({*keyword, 100});
  } else if (!use_all && existing - keywords.begin() >= own_rows) {
    existing->chance = 100;
  }
}

std::optional<float> current_global(const LeveledInstanceState& state,
                                    const Environment& environment,
                                    const FormKey& global) {
  const auto given = state.options->global_values.find(global);
  if (given != state.options->global_values.end()) return given->second;
  const auto* winner = environment.winner(global);
  if (winner == nullptr || winner->record->header.flags.is_deleted() || winner->record->undecodable) {
    return std::nullopt;
  }
  try {
    const auto read = read_global_value(*winner, false);
    if (read.reason != GlobalValueReason::ok) return std::nullopt;
    return static_cast<float>(read.value);
  } catch (const GameplayError&) {
    return std::nullopt;
  }
}

void append_filter_keywords(std::vector<LeveledFilterKeyword>& out,
                            const Environment& environment,
                            const RecordRef& list_ref,
                            std::vector<std::string>* stubs) {
  for (const auto& subrecord : list_ref.record->subrecords) {
    if (subrecord.signature != k_llkc) continue;
    if (subrecord.data.size() % k_llkc_stride != 0) {
      add_stub(stubs, "leveled list " + list_ref.record->form_key.to_string() +
                          " has an LLKC that is not a multiple of 8 bytes; skipped");
      continue;
    }
    for (std::size_t offset = 0; offset < subrecord.data.size(); offset += k_llkc_stride) {
      const auto keyword = gameplay_detail::link_at(environment, list_ref, subrecord, offset);
      if (!keyword) continue;
      out.push_back({*keyword, gameplay_detail::read_at<std::uint32_t>(subrecord, offset + 4)});
    }
  }
}

}  // namespace

namespace detail {

std::uint16_t enter_leveled_list(LeveledInstanceState& state,
                                 const Environment& environment,
                                 const RecordRef& list_ref,
                                 const LeveledList& list,
                                 std::uint64_t base,
                                 std::uint16_t level,
                                 bool use_all,
                                 std::vector<std::string>* stubs) {
  const auto own_rows = static_cast<std::ptrdiff_t>(state.path.keywords.size());
  append_filter_keywords(state.path.keywords, environment, list_ref, stubs);
  if (list_ref.record->header.signature == sig_lvli && list.epic_loot_chance && !state.path.epic) {
    const auto chance = current_global(state, environment, *list.epic_loot_chance);
    if (!chance) {
      add_stub(stubs, "leveled list " + list_ref.record->form_key.to_string() + " epic loot global " +
                          list.epic_loot_chance->to_string() + " has no value");
    } else if (static_cast<float>(mix64(base ^ k_salt_epic_chance) % 100u) < *chance) {
      if (const auto raised = epic_level(state, environment, base, level)) {
        level = *raised;
        state.path.epic = true;
        add_epic_keyword(state, environment, base, own_rows, use_all);
      }
    }
  }
  state.path.level = level;
  return level;
}

}  // namespace detail

LeveledInstancePick pick_leveled_instances(const Environment& environment,
                                           const FormKey& list,
                                           std::uint16_t level,
                                           std::uint64_t seed,
                                           std::uint32_t count,
                                           const LeveledInstanceOptions& options,
                                           std::vector<std::string>* stubs,
                                           std::uint8_t flags_override) {
  LeveledInstanceState state;
  state.options = &options;
  detail::LeveledTrace trace;
  trace.instances = &state;
  LeveledInstancePick result;
  result.pick = detail::pick_leveled_counted_traced(environment, list, level, seed, count, stubs, flags_override, trace);
  result.filters = std::move(state.picked);
  result.missing_setting = std::move(state.missing_setting);
  result.engine_default_used = state.engine_default_used;
  return result;
}

}  // namespace fo4::forms
