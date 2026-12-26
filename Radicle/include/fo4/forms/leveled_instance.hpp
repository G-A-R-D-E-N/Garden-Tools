#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/forms/npc_visual.hpp"
#include "fo4/core/formid.hpp"

#include <cstdint>
#include <functional>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::forms {

struct LeveledFilterKeyword {
  FormKey keyword{};
  std::uint32_t chance{0};
};

// Constraint: keywords are the LLKC rows of every list on the path to the entry, outer list first, plus the epic keyword; chances are passed on, not rolled.
struct LeveledInstanceFilter {
  std::uint16_t level{1};
  bool epic{false};
  std::vector<LeveledFilterKeyword> keywords;
};

using EngineDefaultNumber = std::function<std::optional<double>(std::string_view)>;

struct LeveledInstanceOptions {
  std::uint16_t player_level{1};
  std::map<FormKey, float> global_values;
  EngineDefaultNumber engine_default;
};

// Constraint: filters[i] belongs to pick.entries[i]; missing_setting names the last game setting or default object an epic roll needed and did not find.
struct LeveledInstancePick {
  LeveledCountedPick pick;
  std::vector<LeveledInstanceFilter> filters;
  std::string missing_setting;
  bool engine_default_used{false};
};

LeveledInstancePick pick_leveled_instances(const env::Environment& environment,
                                           const FormKey& list,
                                           std::uint16_t level,
                                           std::uint64_t seed,
                                           std::uint32_t count,
                                           const LeveledInstanceOptions& options,
                                           std::vector<std::string>* stubs = nullptr,
                                           std::uint8_t flags_override = 0);

}  // namespace fo4::forms
