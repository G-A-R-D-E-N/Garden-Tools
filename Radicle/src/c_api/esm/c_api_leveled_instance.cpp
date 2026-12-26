#include "fo4/c_api_spawn.h"

#include "c_api_forms_internal.hpp"

#include "fo4/forms/leveled_instance.hpp"

#include <cmath>
#include <map>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using namespace radicle_c_forms_detail;

constexpr std::uint32_t k_instance_flags_allowed = 0x06u;
constexpr std::uint32_t k_max_instance_count = 0x7FFFu;

struct LeveledInstanceHolder {
  radicle_leveled_instance_result view{};
  std::vector<radicle_leveled_instance> entries;
  std::vector<std::vector<radicle_leveled_filter_keyword>> keywords;
  std::string missing_setting;
};

radicle_status to_global_values(const radicle_leveled_global_value* globals,
                                size_t count,
                                std::map<fo4::FormKey, float>& out) {
  if (count == 0) return RADICLE_STATUS_OK;
  if (globals == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "globals are required when global_count is set");
  for (size_t i = 0; i < count; ++i) {
    const auto key = to_form_key(globals[i].global);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid global key is required");
    if (!std::isfinite(globals[i].value)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a global value must be finite");
    if (!out.emplace(*key, globals[i].value).second) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a global appears twice");
    }
  }
  return RADICLE_STATUS_OK;
}

}  // namespace

extern "C" {

radicle_status radicle_leveled_pick_instances(const radicle_env* env, radicle_form_key list, uint32_t level,
                                              uint32_t player_level, uint64_t seed, uint32_t flags_override_mask,
                                              uint32_t count, const radicle_leveled_global_value* globals,
                                              size_t global_count, radicle_leveled_instance_result** out_pick) {
  clear_error();
  if (!all_present(env, out_pick)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_pick are required");
  *out_pick = nullptr;
  if (level == 0 || level > 0xFFFFu) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "level must be between 1 and 65535");
  if (player_level == 0 || player_level > 0xFFFFu) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "player_level must be between 1 and 65535");
  }
  if (count == 0 || count > k_max_instance_count) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "count must be between 1 and 32767");
  }
  if ((flags_override_mask & ~k_instance_flags_allowed) != 0) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "flags_override_mask may set only 0x02 and 0x04");
  }
  return guarded("unknown exception while picking leveled instances", [&] {
    const auto key = to_form_key(list);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid list key is required");
    std::map<fo4::FormKey, float> global_values;
    if (const auto status = to_global_values(globals, global_count, global_values); status != RADICLE_STATUS_OK) {
      return status;
    }
    fo4::forms::LeveledInstanceOptions options;
    options.player_level = static_cast<std::uint16_t>(player_level);
    options.global_values = std::move(global_values);
    options.engine_default = [env](std::string_view name) { return engine_default_number(*env, name); };
    const auto pick = fo4::forms::pick_leveled_instances(env->value, *key, static_cast<std::uint16_t>(level), seed,
                                                         count, options, nullptr,
                                                         static_cast<std::uint8_t>(flags_override_mask));
    auto h = std::make_unique<LeveledInstanceHolder>();
    for (size_t i = 0; i < pick.pick.entries.size(); ++i) {
      const auto& filter = pick.filters.at(i);
      auto& keywords = h->keywords.emplace_back();
      for (const auto& row : filter.keywords) keywords.push_back({to_c_key(*env, row.keyword), row.chance});
      radicle_leveled_instance entry{};
      entry.item = to_c_key(*env, pick.pick.entries[i]);
      entry.count = pick.pick.counts.at(i);
      entry.level = filter.level;
      entry.epic = static_cast<uint8_t>(filter.epic ? 1 : 0);
      entry.keywords = data_or_null(keywords);
      entry.keyword_count = keywords.size();
      h->entries.push_back(entry);
    }
    h->missing_setting = pick.missing_setting;
    h->view.entries = data_or_null(h->entries);
    h->view.entry_count = h->entries.size();
    h->view.reason = static_cast<uint8_t>(pick.pick.reason);
    h->view.depth_used = static_cast<uint32_t>(pick.pick.depth_used);
    h->view.rolls = pick.pick.rolls;
    h->view.multiplier = pick.pick.multiplier;
    h->view.missing_setting = h->missing_setting.empty() ? nullptr : h->missing_setting.c_str();
    h->view.engine_default_used = static_cast<uint8_t>(pick.engine_default_used ? 1 : 0);
    return finish_holder(std::move(h), out_pick);
  });
}

void radicle_leveled_instance_result_free(radicle_leveled_instance_result* pick) {
  free_holder<LeveledInstanceHolder>(pick);
}

}
