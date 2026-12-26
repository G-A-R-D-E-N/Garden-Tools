#include "fo4/c_api_records.h"
#include "fo4/c_api_condition_live.h"
#include "fo4/c_api_components.h"

#include "../../environment/default_water.hpp"
#include "c_api_forms_internal.hpp"

#include "fo4/environment/region.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/environment/gameplay_systems.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/forms/npc_gameplay.hpp"
#include "fo4/forms/components.hpp"
#include "fo4/schema/form_link_mixed.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>

// --- c_api_world.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

radicle_status resolve_one(const radicle_env* env,
                           radicle_form_key key,
                           const radicle_record** out_record,
                           const char* what,
                           const fo4::env::RecordRef* (*query)(const fo4::env::Environment&,
                                                               const fo4::FormKey&)) {
  if (env == nullptr || out_record == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_record are required");
  *out_record = nullptr;
  return guarded(what, [&] {
    const auto form_key = to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    const auto* ref = query(env->value, *form_key);
    if (ref == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "no matching record");
    *out_record = to_handle(ref);
    return RADICLE_STATUS_OK;
  });
}

radicle_status copy_form_keys(const radicle_env& env,
                              const std::vector<fo4::FormKey>& keys,
                              radicle_form_key** out_keys,
                              size_t* out_count) {
  radicle_c_detail::zero_outs(out_keys, out_count);
  if (keys.empty()) return RADICLE_STATUS_OK;
  auto* array = static_cast<radicle_form_key*>(std::malloc(keys.size() * sizeof(radicle_form_key)));
  if (array == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate form key array");
  for (size_t index = 0; index < keys.size(); ++index) {
    array[index] = to_c_key(env, std::optional<fo4::FormKey>{keys[index]});
  }
  *out_keys = array;
  *out_count = keys.size();
  return RADICLE_STATUS_OK;
}

radicle_status cell_link_list(const radicle_env* env,
                              const radicle_record* record,
                              std::vector<fo4::FormKey> fo4::env::CellData::*list,
                              radicle_form_key** out_keys,
                              size_t* out_count,
                              const char* what) {
  clear_error();
  if (env == nullptr || record == nullptr || out_keys == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, record, out_keys and out_count are required");
  }
  radicle_c_detail::zero_outs(out_keys, out_count);
  if (!belongs_to_env(env, to_ref(record))) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record does not belong to this environment");
  return guarded(what, [&] {
    const auto data = fo4::env::decode_cell(env->value, *to_ref(record));
    return copy_form_keys(*env, data.*list, out_keys, out_count);
  });
}

template <typename Fn>
radicle_status worldspace_record_list(const radicle_env* env, radicle_form_key worldspace,
                                      const radicle_record*** out_records, size_t* out_count,
                                      const char* what, Fn&& fn) {
  clear_error();
  if (!all_present(env, out_records, out_count)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_records and out_count are required");
  }
  zero_outs(out_records, out_count);
  return guarded(what, [&] {
    const auto key = to_form_key(worldspace);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    return copy_records(fn(env->value, *key), out_records, out_count);
  });
}

}  // namespace

extern "C" {

radicle_status radicle_water_resolve(const radicle_env* env, const radicle_record* record,
                                     radicle_water_selection* out_selection) {
  return guarded(env, record, out_selection, "unknown exception while resolving water",
                 [&](radicle_water_selection& out) {
                   const auto water = fo4::env::resolve_water(env->value, *to_ref(record));
                   out.water = water.uses_default_water
                                   ? radicle_form_key{fo4::env::k_default_water_plugin, fo4::env::k_default_water_local}
                                   : to_c_key(*env, water.water);
                   out.record = to_handle(water.record);
                   out.uses_default_water = water.uses_default_water ? 1 : 0;
                   set_optional(water.height, out.has_height, out.height);
                 },
                 "env, record and out_selection are required");
}

radicle_status radicle_worldspace_resolve_climate(const radicle_env* env, const radicle_record* record,
                                                  const radicle_record** out_climate) {
  return guarded(env, record, out_climate, "unknown exception while resolving climate",
                 [&](const radicle_record*& out) {
                   out = to_handle(fo4::env::resolve_climate(env->value, *to_ref(record)));
                 },
                 "env, record and out_climate are required");
}

radicle_status radicle_worldspace_get_info(const radicle_env* env, const radicle_record* record,
                                           radicle_worldspace_info* out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding WRLD", [&](radicle_worldspace_info& info) {
    const auto data = fo4::env::decode_worldspace(env->value, *to_ref(record));
    info.parent = to_c_key(*env, data.parent);
    set_optional(data.parent_flags, info.has_parent_flags, info.parent_flags);
    info.climate = to_c_key(*env, data.climate);
    info.water = to_c_key(*env, data.water);
    info.lighting_template = to_c_key(*env, data.lighting_template);
    if (data.default_land_height && data.default_water_height) {
      info.has_land_defaults = 1;
      info.default_land_height = *data.default_land_height;
      info.default_water_height = *data.default_water_height;
    }
    if (data.bounds_min) {
      info.has_bounds_min = 1;
      info.bounds_min[0] = (*data.bounds_min)[0];
      info.bounds_min[1] = (*data.bounds_min)[1];
    }
    if (data.bounds_max) {
      info.has_bounds_max = 1;
      info.bounds_max[0] = (*data.bounds_max)[0];
      info.bounds_max[1] = (*data.bounds_max)[1];
    }
    set_optional(data.flags, info.has_flags, info.flags);
    info.lod_water = to_c_key(*env, data.lod_water);
    set_optional(data.lod_water_height, info.has_lod_water_height, info.lod_water_height);
  }, "env, record and out_info are required");
}

radicle_status radicle_cell_get_info(const radicle_env* env, const radicle_record* record, radicle_cell_info* out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding CELL", [&](radicle_cell_info& info) {
    const auto data = fo4::env::decode_cell(env->value, *to_ref(record));
    set_optional(data.flags, info.has_flags, info.flags);
    if (data.grid) {
      info.has_grid = 1;
      info.grid_x = data.grid->x;
      info.grid_y = data.grid->y;
      set_optional(data.grid->land_flags, info.has_land_flags, info.land_flags);
    }
    if (data.lighting) {
      info.has_lighting = 1;
      info.lighting = to_c_lighting(*data.lighting);
      info.lighting_tail = to_c_lighting_tail(*data.lighting);
    }
    info.lighting_template = to_c_key(*env, data.lighting_template);
    set_optional(data.water_height, info.has_water_height, info.water_height);
    info.image_space = to_c_key(*env, data.image_space);
    info.encounter_zone = to_c_key(*env, data.encounter_zone);
    info.location = to_c_key(*env, data.location);
    info.worldspace = to_c_key(*env, data.worldspace);
    info.water = to_c_key(*env, data.water);
    set_optional(data.previs_timestamp, info.has_previs_timestamp, info.previs_timestamp);
    set_optional(data.precombined_timestamp, info.has_precombined_timestamp, info.precombined_timestamp);
    info.acoustic_space = to_c_key(*env, data.acoustic_space);
    info.music_type = to_c_key(*env, data.music_type);
    info.sky_weather_region = to_c_key(*env, data.sky_weather_region);
    info.god_rays = to_c_key(*env, data.god_rays);
    info.lock_list = to_c_key(*env, data.lock_list);
    info.owner = to_c_key(*env, data.owner);
    set_optional(data.owner_rank, info.has_owner_rank, info.owner_rank);
    if (data.exterior_lod) {
      info.has_exterior_lod = 1;
      info.exterior_lod_worldspace = to_c_key(*env, std::optional<fo4::FormKey>{data.exterior_lod->worldspace});
      for (size_t axis = 0; axis < 3; ++axis) info.exterior_lod_offset[axis] = data.exterior_lod->offset[axis];
    }
    set_optional(data.water_current_count, info.has_water_current_count, info.water_current_count);
    info.water_environment_map = stored_text(*env, data.water_environment_map);
  }, "env, record and out_info are required");
}

radicle_status radicle_cell_get_regions(const radicle_env* env,  const radicle_record* record, 
    radicle_form_key** out_keys,  size_t* out_count) {
  return cell_link_list(env, record, &fo4::env::CellData::regions, out_keys, out_count,
                        "unknown exception while decoding CELL regions");
}

radicle_status radicle_cell_get_previs_references(const radicle_env* env,  const radicle_record* record, 
    radicle_form_key** out_keys,  size_t* out_count) {
  return cell_link_list(env, record, &fo4::env::CellData::previs_references, out_keys, out_count,
                        "unknown exception while decoding CELL previs references");
}

void radicle_free_form_keys(radicle_form_key* keys) {
  clear_error();
  std::free(static_cast<void*>(keys));
}

radicle_status radicle_cell_get_water_currents(const radicle_env* env,  const radicle_record* record, 
    radicle_water_current** out_currents,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, record, out_currents, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, record, out_currents and out_count are required");
  radicle_c_detail::zero_outs(out_currents, out_count);
  if (!belongs_to_env(env, to_ref(record))) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record does not belong to this environment");
  return guarded("unknown exception while decoding CELL water currents", [&] {
    const auto data = fo4::env::decode_cell(env->value, *to_ref(record));
    if (data.water_currents.empty()) return RADICLE_STATUS_OK;
    auto* array = static_cast<radicle_water_current*>(
        std::malloc(data.water_currents.size() * sizeof(radicle_water_current)));
    if (array == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate water current array");
    for (size_t index = 0; index < data.water_currents.size(); ++index) {
      const auto& current = data.water_currents[index];
      array[index].velocity[0] = current.velocity[0];
      array[index].velocity[1] = current.velocity[1];
      array[index].velocity[2] = current.velocity[2];
      array[index].unnamed = current.unnamed;
    }
    *out_currents = array;
    *out_count = data.water_currents.size();
    return RADICLE_STATUS_OK;
  });
}

void radicle_free_water_currents(radicle_water_current* currents) {
  clear_error();
  std::free(static_cast<void*>(currents));
}

radicle_status radicle_region_get_weathers(const radicle_env* env, const radicle_record* record,
                                           radicle_region_weather** out_weathers, size_t* out_count) {
  clear_error();
  if (!all_present(env, record, out_weathers, out_count)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, record, out_weathers and out_count are required");
  }
  zero_outs(out_weathers, out_count);
  if (!belongs_to_env(env, to_ref(record))) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record does not belong to this environment");
  return guarded("unknown exception while decoding REGN weathers", [&] {
    const auto data = fo4::env::decode_region(env->value, *to_ref(record));
    std::vector<radicle_region_weather> rows;
    for (const auto& entry : data.entries) {
      for (const auto& weather : entry.weathers) {
        rows.push_back({to_c_key(*env, std::optional<fo4::FormKey>{weather.weather}), to_c_key(*env, weather.global),
                        weather.chance, entry.override_value, entry.priority});
      }
    }
    constexpr CopyMessages k_msg{"env, record, out_weathers and out_count are required",
                                 "failed to allocate region weather array"};
    return copy_out(rows, out_weathers, out_count, k_msg);
  });
}

void radicle_free_region_weathers(radicle_region_weather* weathers) {
  clear_error();
  std::free(static_cast<void*>(weathers));
}

radicle_status radicle_env_regions_at(const radicle_env* env,  radicle_form_key worldspace,  float x,  float y, 
    radicle_form_key** out_keys,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_keys, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_keys and out_count are required");
  radicle_c_detail::zero_outs(out_keys, out_count);
  return guarded("unknown exception while looking up regions at a position", [&] {
    const auto key = to_form_key(worldspace);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    return copy_form_keys(*env, fo4::env::regions_at(env->value, *key, x, y), out_keys, out_count);
  });
}

radicle_status radicle_record_get_container(const radicle_env* env,  const radicle_record* record, 
    int32_t* out_group_type,  radicle_form_key* out_worldspace,  radicle_form_key* out_cell) {
  clear_error();
  if (!radicle_c_detail::all_present(env, record, out_group_type, out_worldspace, out_cell))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "all arguments are required");
  if (!belongs_to_env(env, to_ref(record))) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record does not belong to this environment");
  return guarded("unknown exception while reading record container", [&] {
    const auto* ref = to_ref(record);
    const auto world = to_c_key(*env, env->value.world_of(*ref));
    const auto cell = to_c_key(*env, env->value.cell_of(*ref));
    *out_group_type = static_cast<int32_t>(ref->group);
    *out_worldspace = world;
    *out_cell = cell;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_env_worldspace_top_cell(const radicle_env* env,  radicle_form_key worldspace, 
    const radicle_record** out_record) {
  clear_error();
  return resolve_one(env, worldspace, out_record, "unknown exception while finding top cell",
                     [](const fo4::env::Environment& value, const fo4::FormKey& key) {
                       return value.worldspace_top_cell(key);
                     });
}

radicle_status radicle_env_cell_landscape(const radicle_env* env,  radicle_form_key cell, 
    const radicle_record** out_record) {
  clear_error();
  return resolve_one(env, cell, out_record, "unknown exception while finding landscape",
                     [](const fo4::env::Environment& value, const fo4::FormKey& key) {
                       return value.cell_landscape(key);
                     });
}

radicle_status radicle_env_worldspace_cells(const radicle_env* env, radicle_form_key worldspace,
                                            const radicle_record*** out_records, size_t* out_count) {
  return worldspace_record_list(env, worldspace, out_records, out_count,
                                "unknown exception while listing worldspace cells",
                                [](const auto& value, const auto& key) {
                                  return value.worldspace_cells(key);
                                });
}

radicle_status radicle_env_worldspace_map_markers(const radicle_env* env, radicle_form_key worldspace,
                                                  const radicle_record*** out_records, size_t* out_count) {
  return worldspace_record_list(env, worldspace, out_records, out_count,
                                "unknown exception while listing worldspace map markers",
                                [](const auto& value, const auto& key) {
                                  return fo4::env::worldspace_map_markers(value, key);
                                });
}

radicle_status radicle_env_interior_cells(const radicle_env* env,  const radicle_record*** out_records, 
    size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_records, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_records and out_count are required");
  radicle_c_detail::zero_outs(out_records, out_count);
  return guarded("unknown exception while listing interior cells", [&] {
    return copy_records(env->value.interior_cells(), out_records, out_count);
  });
}

radicle_status radicle_env_cell_children(const radicle_env* env,  radicle_form_key cell, 
    radicle_cell_child** out_children,  size_t* out_count) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_children, out_count))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_children and out_count are required");
  radicle_c_detail::zero_outs(out_children, out_count);
  return guarded("unknown exception while listing cell children", [&] {
    const auto key = to_form_key(cell);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    const auto children = env->value.cell_children(*key);
    if (children.empty()) return RADICLE_STATUS_OK;
    auto* array = static_cast<radicle_cell_child*>(
        std::malloc(children.size() * sizeof(radicle_cell_child)));
    if (array == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate cell child array");
    for (size_t i = 0; i < children.size(); ++i) {
      array[i] = {to_handle(children[i].ref), children[i].persistent ? 1 : 0};
    }
    *out_children = array;
    *out_count = children.size();
    return RADICLE_STATUS_OK;
  });
}

void radicle_free_cell_children(radicle_cell_child* children) {
  clear_error();
  std::free(children);
}

}  // extern "C"

// --- c_api_condition_live.cpp ---
namespace {

using namespace radicle_c_forms_detail;
using fo4::env::ConditionFact;

static_assert(static_cast<int>(ConditionFact::current_time) == RADICLE_CONDITION_FACT_CURRENT_TIME);
static_assert(static_cast<int>(ConditionFact::is_voice_type) == RADICLE_CONDITION_FACT_IS_VOICE_TYPE);
static_assert(static_cast<int>(ConditionFact::is_sex) == RADICLE_CONDITION_FACT_IS_SEX);
static_assert(static_cast<int>(ConditionFact::item_count) == RADICLE_CONDITION_FACT_ITEM_COUNT);
static_assert(static_cast<int>(ConditionFact::is_alias_ref) == RADICLE_CONDITION_FACT_IS_ALIAS_REF);
static_assert(static_cast<int>(ConditionFact::in_cell) == RADICLE_CONDITION_FACT_IN_CELL);
static_assert(static_cast<int>(ConditionFact::same_sex_as_pc) == RADICLE_CONDITION_FACT_SAME_SEX_AS_PC);
static_assert(static_cast<int>(ConditionFact::event_member) == RADICLE_CONDITION_FACT_EVENT_MEMBER);

constexpr std::uint8_t k_needs_more_context =
    fo4::k_ctda_flag_aliases | fo4::k_ctda_flag_pack_data | fo4::k_ctda_flag_swap;

radicle_status check_live(const radicle_condition_live_state* live) {
  if (live == nullptr || live->struct_size < sizeof(radicle_condition_live_state) || live->query == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a live state with struct_size and query is required");
  }
  return RADICLE_STATUS_OK;
}

radicle_status check_events(const radicle_condition_event_state* events) {
  if (events == nullptr || events->struct_size < sizeof(radicle_condition_event_state) || events->member == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "an event state with struct_size and member is required");
  }
  return RADICLE_STATUS_OK;
}

// Constraint: the value is narrowed to float because a stored comparison is a float, so a host double must round the same way; a non-finite or out-of-float-range number is unknown.
bool narrow(double value, double& out) {
  if (!std::isfinite(value) || std::fabs(value) > static_cast<double>(std::numeric_limits<float>::max())) return false;
  out = static_cast<double>(static_cast<float>(value));
  return true;
}

bool ask(const radicle_condition_live_state& live, const radicle_condition_query& query, double& out) {
  double value = 0.0;
  if (live.query(live.user, &query, &value) == 0) return false;
  return narrow(value, out);
}

bool resolved_form(const radicle_condition_param& param) {
  return param.kind == RADICLE_CONDITION_PARAM_KIND_FORM && param.form.plugin != nullptr;
}

struct GlobAnswer {
  radicle_glob_live_reason reason{RADICLE_GLOB_LIVE_NO_VALUE};
  double value{0.0};
};

// Requires: ref is the GLOB winner for key or NULL; throws GameplayError when a Constant GLOB's stored value is malformed.
GlobAnswer glob_answer(const radicle_condition_live_state& live, radicle_form_key key, const fo4::env::RecordRef* ref) {
  radicle_condition_query query{};
  query.fact = RADICLE_CONDITION_FACT_GLOBAL_VALUE;
  query.form = key;
  GlobAnswer answer;
  if (ask(live, query, answer.value)) {
    answer.reason = RADICLE_GLOB_LIVE_HOST;
    return answer;
  }
  answer.value = 0.0;
  if (ref == nullptr) return answer;
  const auto stored = fo4::forms::read_global_value(*ref, true);
  if (stored.reason == fo4::forms::GlobalValueReason::ok) {
    answer.reason = RADICLE_GLOB_LIVE_RECORD_CONSTANT;
    answer.value = stored.value;
  }
  return answer;
}

radicle_form_key dialogue_topic_quest(const radicle_env& env, const fo4::env::RecordRef& dial_ref) {
  try {
    const auto topic = fo4::env::decode_dialogue_topic(env.value, dial_ref);
    if (topic.quest && !topic.quest->owner().empty()) return to_c_key(env, topic.quest);
    if (topic.branch && !topic.branch->owner().empty()) {
      const auto* branch_ref = env.value.winner(*topic.branch);
      if (branch_ref != nullptr && branch_ref->record != nullptr &&
          !branch_ref->record->header.flags.is_deleted() &&
          branch_ref->record->header.signature == fo4::Signature::from_string("DLBR")) {
        return to_c_key(env, fo4::env::decode_dialogue_branch(env.value, *branch_ref).quest);
      }
    }
    return {};
  } catch (const std::exception&) {
    return {};
  }
}

// Constraint: QUST (itself), SCEN (parent quest), DIAL (owning quest or branch quest), INFO (its enclosing DIAL's owning quest), and PACK (owner quest) name their quest; any other record, deleted DIAL/INFO/PACK records, and malformed or unlinked records give a NULL-plugin key.
radicle_form_key owning_quest(const radicle_env& env, const radicle_record& record) {
  const auto& ref = *to_ref(&record);
  const auto sig = ref.record->header.signature;
  if (sig == fo4::Signature::from_string("QUST")) return to_c_key(env, ref.record->form_key);
  if (sig == fo4::Signature::from_string("SCEN")) {
    try {
      return to_c_key(env, fo4::env::decode_scene(env.value, ref).parent_quest);
    } catch (const std::exception&) {
      return {};
    }
  }
  const bool owner_checked = sig == fo4::Signature::from_string("DIAL") ||
                             sig == fo4::Signature::from_string("INFO") ||
                             sig == fo4::Signature::from_string("PACK");
  if (owner_checked && ref.record->header.flags.is_deleted()) return {};
  if (sig == fo4::Signature::from_string("DIAL")) return dialogue_topic_quest(env, ref);
  if (sig == fo4::Signature::from_string("INFO")) {
    const auto topic_key = env.value.topic_of(ref);
    if (!topic_key) return {};
    const auto* dial_ref = env.value.winner(*topic_key);
    if (dial_ref == nullptr || dial_ref->record == nullptr ||
        dial_ref->record->header.flags.is_deleted() ||
        dial_ref->record->header.signature != fo4::Signature::from_string("DIAL")) {
      return {};
    }
    return dialogue_topic_quest(env, *dial_ref);
  }
  if (sig == fo4::Signature::from_string("PACK")) {
    try {
      return to_c_key(env, fo4::env::decode_package(env.value, ref).owner_quest);
    } catch (const std::exception&) {
      return {};
    }
  }
  return {};
}

struct EventMember {
  radicle_form_key host_key{};
  std::optional<fo4::FormKey> form;
  double number{0.0};
};

// Constraint: a form member is answered through out_form and a value member through the number, so exactly one of them is known.
std::optional<EventMember> ask_event_member(const radicle_condition_event_state& events, radicle_condition_query query,
                                            std::int32_t member) {
  EventMember out;
  query.fact = RADICLE_CONDITION_FACT_EVENT_MEMBER;
  query.integer = member;
  double value = 0.0;
  if (events.member(events.user, &query, &out.host_key, &value) == 0) return std::nullopt;
  if (out.host_key.plugin != nullptr) {
    out.form = to_form_key(out.host_key);
    if (!out.form) return std::nullopt;
    return out;
  }
  if (!narrow(value, out.number)) return std::nullopt;
  return out;
}

// Constraint: a placed reference or a key with no record has no keywords of its own in the records, so only the host can answer for it.
bool host_decides_form(const fo4::env::Environment& env, const fo4::FormKey& form) {
  const auto* ref = env.winner(form);
  return ref == nullptr || ref->record == nullptr || fo4::is_placed_reference_signature(ref->record->header.signature);
}

// Requires: query already carries the row's run-on fields; Unverified: engine semantics of each event function beyond its name, nested lists, and a reference member compared by IsInList.
std::optional<double> event_data_value(const radicle_env& env, const radicle_condition_live_state& live,
                                       const radicle_condition_event_state& events,
                                       const radicle_condition_query& query, const radicle_condition& row,
                                       const radicle_condition_typed& typed) {
  const auto packed = static_cast<std::uint32_t>(row.param1);
  const auto function = packed & 0xFFFFu;
  const bool form_function = function == fo4::env::k_event_function_get_is_id ||
                             function == fo4::env::k_event_function_is_in_list ||
                             function == fo4::env::k_event_function_has_keyword;
  if (!form_function && function != fo4::env::k_event_function_get_value) return std::nullopt;
  std::optional<fo4::FormKey> data;
  if (form_function) {
    if (!resolved_form(typed.param2)) return std::nullopt;
    data = to_form_key(typed.param2.form);
    if (!data) return std::nullopt;
  }
  const auto member = ask_event_member(events, query, static_cast<std::int32_t>(packed >> 16));
  if (!member) return std::nullopt;
  if (function == fo4::env::k_event_function_get_value) return member->form ? std::nullopt : std::optional<double>(member->number);
  if (!member->form) return std::nullopt;
  if (function == fo4::env::k_event_function_get_is_id) return *member->form == *data ? 1.0 : 0.0;
  const bool host_only = host_decides_form(env.value, *member->form);
  try {
    if (function == fo4::env::k_event_function_has_keyword && host_only) {
      radicle_condition_query keyword{};
      keyword.fact = RADICLE_CONDITION_FACT_HAS_KEYWORD;
      keyword.run_on = 2;
      keyword.reference = member->host_key;
      keyword.form = typed.param2.form;
      double answer = 0.0;
      if (!ask(live, keyword, answer)) return std::nullopt;
      return answer;
    }
    bool found = false;
    if (function == fo4::env::k_event_function_is_in_list) {
      const auto* list = env.value.winner(*data);
      if (list == nullptr || list->record == nullptr || list->record->header.signature != fo4::Signature::from_string("FLST")) {
        return std::nullopt;
      }
      const auto members = fo4::env::decode_form_list_members(env.value, *list);
      found = std::find(members.begin(), members.end(), *member->form) != members.end();
    } else if (function == fo4::env::k_event_function_has_keyword) {
      const auto keywords = fo4::env::decode_record_keywords(env.value, *env.value.winner(*member->form));
      found = std::find(keywords.begin(), keywords.end(), *data) != keywords.end();
    }
    if (found) return 1.0;
    return host_only ? std::nullopt : std::optional<double>(0.0);
  } catch (const fo4::env::EnvironmentError&) {
    return std::nullopt;
  } catch (const fo4::FormIdError&) {
    return std::nullopt;
  }
}

radicle_condition_value value_of(const radicle_env& env, const radicle_record& record,
                                 const radicle_condition_live_state& live, const radicle_condition_event_state* events,
                                 const radicle_condition& row, const radicle_condition_typed& typed) {
  radicle_condition_value out{};
  if ((row.flags_byte & k_needs_more_context) != 0 || typed.function_name == nullptr) return out;
  const auto fact = fo4::env::condition_fact(typed.function_name);
  if (!fact) return out;
  radicle_condition_query query{};
  query.fact = static_cast<radicle_condition_fact>(*fact);
  query.run_on = row.run_on;
  query.reference_raw = row.reference;
  query.param3 = row.unknown3;
  if (resolved_form(typed.reference)) query.reference = typed.reference.form;
  double value = 0.0;
  if (*fact == ConditionFact::event_member) {
    if (events == nullptr) return out;
    const auto answer = event_data_value(env, live, *events, query, row, typed);
    if (!answer) return out;
    value = *answer;
  } else {
    if (fo4::env::condition_fact_needs_form(*fact)) {
      if (!resolved_form(typed.param1)) return out;
      query.form = typed.param1.form;
    }
    if (*fact == ConditionFact::quest_stage_done) query.integer = row.param2;
    if (*fact == ConditionFact::is_alias_ref) {
      query.integer = typed.param1.raw;
      query.form = owning_quest(env, record);
    }
    if (!ask(live, query, value)) return out;
  }
  if (*fact == ConditionFact::is_sex) value = value == static_cast<double>(typed.param1.raw) ? 1.0 : 0.0;
  out.known = 1;
  out.value = value;
  out.resolved_run_on = row.run_on;
  out.resolved_reference = row.reference;
  if ((row.flags_byte & fo4::k_ctda_flag_use_global) != 0 && resolved_form(typed.comparison)) {
    const auto key = to_form_key(typed.comparison.form);
    const auto* ref = key ? env.value.winner(*key) : nullptr;
    try {
      const auto answer = glob_answer(live, typed.comparison.form, ref);
      if (answer.reason != RADICLE_GLOB_LIVE_NO_VALUE) {
        out.global_known = 1;
        out.global_value = answer.value;
      }
    } catch (const fo4::forms::GameplayError&) {
      out.global_known = 0;
    }
  }
  return out;
}

radicle_status live_values(const radicle_env* env, const radicle_record* record, const radicle_condition* rows,
                           size_t count, const radicle_condition_live_state* live,
                           const radicle_condition_event_state* events, radicle_condition_value* out_values) {
  clear_error();
  if (const auto status = check_live(live); status != RADICLE_STATUS_OK) return status;
  if (env == nullptr || record == nullptr || (count != 0 && (rows == nullptr || out_values == nullptr))) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, record, rows and out_values are required");
  }
  return guarded("unknown exception while reading live condition values", [&] {
    std::vector<radicle_condition_typed> typed(count);
    if (const auto status = radicle_condition_params(env, record, rows, count, typed.data());
        status != RADICLE_STATUS_OK) {
      return status;
    }
    for (size_t i = 0; i < count; ++i) out_values[i] = value_of(*env, *record, *live, events, rows[i], typed[i]);
    return RADICLE_STATUS_OK;
  });
}

radicle_status evaluate_live(const radicle_env* env, const radicle_record* record, const radicle_condition* rows,
                             size_t count, const radicle_condition_live_state* live,
                             const radicle_condition_event_state* events, radicle_condition_result* out) {
  clear_error();
  if (out == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out is required");
  if (const auto status = check_live(live); status != RADICLE_STATUS_OK) return status;
  if (env == nullptr || record == nullptr || (count != 0 && rows == nullptr)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, record and rows are required");
  }
  return guarded("unknown exception while evaluating live conditions", [&] {
    std::vector<radicle_condition_value> values(count);
    if (const auto status = live_values(env, record, rows, count, live, events, values.data());
        status != RADICLE_STATUS_OK) {
      return status;
    }
    return radicle_conditions_evaluate(rows, values.data(), count, out);
  });
}

}  // namespace

extern "C" {

radicle_status radicle_condition_live_values(const radicle_env* env,  const radicle_record* record, 
    const radicle_condition* rows,  size_t count,  const radicle_condition_live_state* live, 
    radicle_condition_value* out_values) {
  return live_values(env, record, rows, count, live, nullptr, out_values);
}

radicle_status radicle_condition_live_values_with_events(const radicle_env* env, const radicle_record* record,
    const radicle_condition* rows, size_t count, const radicle_condition_live_state* live,
    const radicle_condition_event_state* events, radicle_condition_value* out_values) {
  clear_error();
  if (const auto status = check_events(events); status != RADICLE_STATUS_OK) return status;
  return live_values(env, record, rows, count, live, events, out_values);
}

radicle_status radicle_conditions_evaluate_live(const radicle_env* env,  const radicle_record* record, 
    const radicle_condition* rows,  size_t count,  const radicle_condition_live_state* live, 
    radicle_condition_result* out) {
  return evaluate_live(env, record, rows, count, live, nullptr, out);
}

radicle_status radicle_conditions_evaluate_live_with_events(const radicle_env* env, const radicle_record* record,
    const radicle_condition* rows, size_t count, const radicle_condition_live_state* live,
    const radicle_condition_event_state* events, radicle_condition_result* out) {
  clear_error();
  if (const auto status = check_events(events); status != RADICLE_STATUS_OK) return status;
  return evaluate_live(env, record, rows, count, live, events, out);
}

radicle_status radicle_glob_value_live(const radicle_env* env,  const radicle_record* glob, 
    const radicle_condition_live_state* live,  double* out_value,  radicle_glob_live_reason* out_reason) {
  clear_error();
  if (!radicle_c_detail::all_present(out_value, out_reason))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_value and out_reason are required");
  *out_value = 0.0;
  *out_reason = RADICLE_GLOB_LIVE_NO_VALUE;
  if (const auto status = check_live(live); status != RADICLE_STATUS_OK) return status;
  if (const auto status = require_env_record(env, glob, out_value); status != RADICLE_STATUS_OK) return status;
  return guarded("unknown exception while reading a live GLOB value", [&] {
    const auto& ref = *to_ref(glob);
    if (ref.record->header.signature != fo4::Signature::from_string("GLOB")) {
      *out_reason = RADICLE_GLOB_LIVE_NOT_GLOB;
      return RADICLE_STATUS_OK;
    }
    try {
      const auto answer = glob_answer(*live, to_c_key(*env, ref.record->form_key), &ref);
      *out_value = answer.value;
      *out_reason = answer.reason;
    } catch (const fo4::forms::GameplayError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
    return RADICLE_STATUS_OK;
  });
}

}  // extern "C"

// --- c_api_components.cpp ---
extern "C" {

radicle_status radicle_plugin_set_record_components(radicle_plugin* plugin,  radicle_form_key key, 
    const radicle_component_entry* entries,  size_t count) {
  clear_error();
  if (plugin == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin is required");
  if (count != 0 && entries == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "entries are required when count is not zero");
  const auto form_key = to_form_key(key);
  if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid record key is required");
  if (fo4::find_record(plugin->value, *form_key) == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
  return guarded("unknown exception while setting record components", [&] {
    std::vector<fo4::forms::ComponentEntry> converted;
    converted.reserve(count);
    for (size_t index = 0; index < count; ++index) {
      const auto component = to_form_key(entries[index].component);
      if (!component) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "every component entry requires a record key");
      converted.push_back(fo4::forms::ComponentEntry{*component, entries[index].count});
    }
    try {
      fo4::forms::set_record_components(plugin->value, *form_key, converted);
      return RADICLE_STATUS_OK;
    } catch (const fo4::forms::ComponentError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

}  // extern "C"
