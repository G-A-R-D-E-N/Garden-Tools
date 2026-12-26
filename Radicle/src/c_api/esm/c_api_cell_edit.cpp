#include "../core/c_api_env_internal.hpp"
#include "placed_script_json.hpp"
#include "fo4/c_api_cell_edit.h"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/cell_move.hpp"
#include "fo4/plugin/exterior_cell.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/form_links.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <set>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

template <class T>
std::optional<T> optional_of(int32_t has, const T& value) {
  if (has == 0) return std::nullopt;
  return value;
}

std::optional<std::string> optional_text(const char* text) {
  if (text == nullptr) return std::nullopt;
  return std::string(text);
}

bool link_key(radicle_form_key key, std::optional<fo4::FormKey>& out) {
  out.reset();
  if (key.plugin == nullptr) return true;
  out = to_form_key(key);
  return out.has_value();
}

bool optional_link(int32_t has, radicle_form_key key, std::optional<std::optional<fo4::FormKey>>& out) {
  if (has == 0) return true;
  std::optional<fo4::FormKey> link;
  if (!link_key(key, link)) return false;
  out.emplace(link);
  return true;
}

fo4::forms::PositionRotation to_position(const float* position, const float* rotation) {
  return {position[0], position[1], position[2], rotation[0], rotation[1], rotation[2]};
}

std::array<std::uint8_t, 3> to_rgb(radicle_byte_color color) {
  return {color.red, color.green, color.blue};
}

bool to_native_placed(const radicle_placed_edit& in, fo4::forms::PlacedReferenceEdit& out) {
  if (in.has_transform != 0) out.transform = to_position(in.position, in.rotation);
  if (in.has_scale != 0) out.scale.emplace(optional_of(in.has_scale_value, in.scale));
  if (in.has_editor_id != 0) {
    if (in.editor_id == nullptr) return false;
    out.editor_id = std::string(in.editor_id);
  }
  if (in.has_record_flags != 0) out.record_flags = in.record_flags;
  if (in.has_comments != 0) out.comments.emplace(optional_text(in.comments));
  if (!optional_link(in.has_location_reference, in.location_reference, out.location_reference)) return false;
  if (in.has_ownership != 0) {
    fo4::forms::OwnershipEdit ownership;
    if (!link_key(in.owner, ownership.owner)) return false;
    ownership.no_crime = in.no_crime != 0;
    ownership.faction_rank = optional_of(in.has_faction_rank, in.faction_rank);
    out.ownership = ownership;
  }
  if (in.has_enable_parent != 0) {
    fo4::forms::EnableParentEdit enable_parent;
    if (!link_key(in.enable_parent, enable_parent.parent)) return false;
    enable_parent.flags = in.enable_parent_flags;
    out.enable_parent = enable_parent;
  }
  if (in.has_linked_references != 0) {
    if (in.linked_references == nullptr && in.linked_reference_count != 0) return false;
    std::vector<fo4::forms::LinkedReferenceEdit> links;
    for (size_t i = 0; i < in.linked_reference_count; ++i) {
      fo4::forms::LinkedReferenceEdit link;
      if (!link_key(in.linked_references[i].keyword, link.keyword)) return false;
      const auto reference = to_form_key(in.linked_references[i].reference);
      if (!reference) return false;
      link.reference = *reference;
      links.push_back(link);
    }
    out.linked_references = std::move(links);
  }
  if (in.has_teleport != 0) {
    const auto door = to_form_key(in.teleport_door);
    if (!door) return false;
    out.teleport = fo4::forms::TeleportEdit{*door, to_position(in.teleport_position, in.teleport_rotation)};
  }
  if (in.has_primitive != 0) {
    fo4::forms::PrimitiveEdit primitive;
    for (size_t i = 0; i < 3; ++i) primitive.bounds[i] = in.primitive_bounds[i];
    primitive.type = in.primitive_type;
    out.primitive = primitive;
  }
  return true;
}

std::optional<fo4::FormKey> json_link(const nlohmann::json& value) {
  if (value.is_null()) return std::nullopt;
  return fo4::FormKey::parse(value.get<std::string>());
}

std::optional<std::uint8_t> json_byte(const nlohmann::json& value) {
  if (!value.is_number_unsigned() || value.get<std::uint64_t>() > 255) return std::nullopt;
  return static_cast<std::uint8_t>(value.get<std::uint64_t>());
}

bool json_lock(const nlohmann::json& value, fo4::forms::PlacedReferenceEdit& out) {
  if (value.is_null()) {
    out.lock.emplace(std::nullopt);
    return true;
  }
  const auto level = json_byte(value.at("level"));
  const auto flags = json_byte(value.at("flags"));
  if (!level || !flags) return false;
  out.lock.emplace(fo4::forms::LockDataEdit{*level, json_link(value.at("key")), *flags});
  return true;
}

bool json_field_group(const std::string& name, const nlohmann::json& list, fo4::forms::PlacedReferenceEdit& out) {
  if (!list.is_null() && !list.is_array()) return false;
  fo4::forms::PlacedFieldGroupEdit group;
  group.group = name;
  for (const auto& item : list) {
    if (!item.is_array() || item.empty()) return false;
    fo4::forms::PlacedFieldSub sub;
    sub.signature = item.at(0).get<std::string>();
    for (std::size_t i = 1; i < item.size(); ++i) {
      const auto& token = item.at(i);
      if (token.is_null()) {
        sub.tokens.emplace_back(std::monostate{});
      } else if (token.is_number()) {
        sub.tokens.emplace_back(token.get<double>());
      } else {
        sub.tokens.emplace_back(token.get<std::string>());
      }
    }
    group.subs.push_back(std::move(sub));
  }
  out.fields.push_back(std::move(group));
  return true;
}

bool json_primitive(const nlohmann::json& value, fo4::forms::PlacedReferenceEdit& out) {
  fo4::forms::PrimitiveValuesEdit values;
  if (value.contains("bounds")) {
    const auto& bounds = value.at("bounds");
    values.bounds = std::array<float, 3>{bounds.at("x").get<float>(), bounds.at("y").get<float>(),
                                         bounds.at("z").get<float>()};
  }
  if (value.contains("color")) {
    const auto& color = value.at("color");
    if (!color.is_array() || color.size() != 4) return false;
    values.color = color.get<std::array<float, 4>>();
  }
  if (!values.bounds && !values.color) return false;
  out.primitive_values = values;
  return true;
}

// Only refines a teleport the edit already sets, so it cannot create or keep one on its own.
bool json_teleport(const nlohmann::json& value, fo4::forms::PlacedReferenceEdit& out) {
  if (!out.teleport || !value.is_object() || value.empty()) return false;
  for (const auto& [key, item] : value.items()) {
    if (key == "flags" && item.is_number_unsigned() && item.get<std::uint64_t>() <= 0xFFFFFFFFu) {
      out.teleport->flags = static_cast<std::uint32_t>(item.get<std::uint64_t>());
    } else if (key == "transitionInterior") {
      out.teleport->transition_interior.emplace(json_link(item));
    } else {
      return false;
    }
  }
  return true;
}

bool json_extra(const std::string& key, const nlohmann::json& value, fo4::forms::PlacedReferenceEdit& out) {
  if (key == "lock") return json_lock(value, out);
  if (key == "teleport") return json_teleport(value, out);
  if (key.starts_with("script")) return fo4::c_api::json_script_edits(key, value, out);
  if (key == "primitive") return json_primitive(value, out);
  if (key == "openByDefault") {
    out.open_by_default = value.get<bool>();
  } else if (key == "ignoredBySandbox") {
    out.ignored_by_sandbox = value.get<bool>();
  } else if (key == "removeTeleport") {
    out.remove_teleport = value.get<bool>();
  } else if (key == "layer") {
    out.layer.emplace(json_link(value));
  } else if (key == "shownBase") {
    out.require_winner_base = value.get<bool>();
  } else if (key == "fields") {
    if (!value.is_object() || value.empty()) return false;
    for (const auto& [name, list] : value.items()) {
      if (!json_field_group(name, list, out)) return false;
    }
  } else {
    return false;
  }
  return true;
}

bool json_extras(const char* text, fo4::forms::PlacedReferenceEdit& out) {
  const auto root = nlohmann::json::parse(text, nullptr, false);
  if (!root.is_object()) return false;
  try {
    for (const auto& [key, value] : root.items()) {
      if (!json_extra(key, value, out)) return false;
    }
  } catch (const nlohmann::json::exception&) {
    return false;
  }
  return true;
}

const fo4::Record* current_record(const fo4::Plugin& patch, const fo4::env::Environment& env, const fo4::FormKey& key) {
  if (const auto* record = fo4::find_record(patch, key)) return record;
  const auto* winner = env.winner(key);
  return winner == nullptr ? nullptr : winner->record;
}

const char* refused_placed_edit(const fo4::Plugin& patch, const fo4::env::Environment& env,
                                const fo4::FormKey& reference, const fo4::forms::PlacedReferenceEdit& edit) {
  if (edit.record_flags) {
    constexpr auto locked = fo4::RecordFlags::persistent | fo4::RecordFlags::deleted;
    const auto* record = current_record(patch, env, reference);
    if (record != nullptr && ((*edit.record_flags ^ record->header.flags.value()) & locked) != 0) {
      return "the persistent and deleted flags cannot be changed by a placed reference edit";
    }
  }
  if (!edit.ownership || !edit.ownership->owner) return nullptr;
  const auto& owner = *edit.ownership->owner;
  if (owner.owner().empty() && owner.local().value() == 0) return nullptr;
  const auto* record = current_record(patch, env, owner);
  const bool faction = record != nullptr && record->header.signature == fo4::Signature::from_string("FACT");
  if (!faction && (record == nullptr || record->header.signature != fo4::Signature::from_string("NPC_"))) {
    return "ownership owner must be an existing NPC_ or FACT record";
  }
  if (!faction && edit.ownership->faction_rank) return "ownership rank needs a FACT owner";
  return nullptr;
}

fo4::forms::CellLightingEdit to_native_lighting(const radicle_cell_lighting_edit& in) {
  fo4::forms::CellLightingEdit out;
  out.ambient = optional_of(in.has_ambient, to_rgb(in.ambient));
  out.directional = optional_of(in.has_directional, to_rgb(in.directional));
  out.fog_near_color = optional_of(in.has_fog_near_color, to_rgb(in.fog_near_color));
  out.fog_near = optional_of(in.has_fog_near, in.fog_near);
  out.fog_far = optional_of(in.has_fog_far, in.fog_far);
  out.directional_rotation_xy = optional_of(in.has_directional_rotation_xy, in.directional_rotation_xy);
  out.directional_rotation_z = optional_of(in.has_directional_rotation_z, in.directional_rotation_z);
  out.directional_fade = optional_of(in.has_directional_fade, in.directional_fade);
  out.fog_clip_distance = optional_of(in.has_fog_clip_distance, in.fog_clip_distance);
  out.fog_power = optional_of(in.has_fog_power, in.fog_power);
  return out;
}

bool to_native_cell(const radicle_cell_edit& in, fo4::forms::CellEdit& out) {
  out.flags = optional_of(in.has_flags, in.flags);
  if (in.has_lighting != 0) out.lighting = to_native_lighting(in.lighting);
  if (!optional_link(in.has_lighting_template, in.lighting_template, out.lighting_template)) return false;
  out.water_height = optional_of(in.has_water_height, in.water_height);
  if (!optional_link(in.has_water, in.water, out.water)) return false;
  if (!optional_link(in.has_image_space, in.image_space, out.image_space)) return false;
  if (!optional_link(in.has_encounter_zone, in.encounter_zone, out.encounter_zone)) return false;
  if (!optional_link(in.has_location, in.location, out.location)) return false;
  if (!optional_link(in.has_acoustic_space, in.acoustic_space, out.acoustic_space)) return false;
  if (!optional_link(in.has_music_type, in.music_type, out.music_type)) return false;
  if (!optional_link(in.has_sky_weather_region, in.sky_weather_region, out.sky_weather_region)) return false;
  if (!optional_link(in.has_god_rays, in.god_rays, out.god_rays)) return false;
  if (!optional_link(in.has_lock_list, in.lock_list, out.lock_list)) return false;
  if (!optional_link(in.has_owner, in.owner, out.owner)) return false;
  out.owner_rank = optional_of(in.has_owner_rank, in.owner_rank);
  if (in.has_regions != 0) {
    if (in.regions == nullptr && in.region_count != 0) return false;
    std::vector<fo4::FormKey> regions;
    for (size_t i = 0; i < in.region_count; ++i) {
      const auto key = to_form_key(in.regions[i]);
      if (!key) return false;
      regions.push_back(*key);
    }
    out.regions = std::move(regions);
  }
  return true;
}

const char* borrowed_plugin_name(const radicle_env& env, const std::string& filename) {
  const auto index = env.value.find_plugin(filename);
  if (!index) return nullptr;
  return env.value.plugin(*index).key.filename().data();
}

radicle_status refused(radicle_status code, const std::string& message, const char* fallback) {
  return fail(code, message.empty() ? fallback : message.c_str());
}

radicle_status placed_edit_outcome(fo4::forms::PlacedReferenceEditStatus status, const std::string& message) {
  switch (status) {
    case fo4::forms::PlacedReferenceEditStatus::edited:
      return RADICLE_STATUS_OK;
    case fo4::forms::PlacedReferenceEditStatus::reference_missing:
      return refused(RADICLE_STATUS_NOT_FOUND, message, "no placed reference with that key");
    case fo4::forms::PlacedReferenceEditStatus::reference_deleted:
      return refused(RADICLE_STATUS_NOT_FOUND, message, "the placed reference is deleted");
    case fo4::forms::PlacedReferenceEditStatus::target_cell_missing:
      return refused(RADICLE_STATUS_NOT_FOUND, message, "the target cell is missing from the patch");
    case fo4::forms::PlacedReferenceEditStatus::field_absent:
      return refused(RADICLE_STATUS_INVALID_ARGUMENT, message, "the placed reference has no such field");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown placed reference edit status");
}

radicle_status duplicate_outcome(fo4::forms::DuplicateStatus status) {
  switch (status) {
    case fo4::forms::DuplicateStatus::duplicated:
      return RADICLE_STATUS_OK;
    case fo4::forms::DuplicateStatus::reference_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "no placed reference with that key");
    case fo4::forms::DuplicateStatus::reference_deleted:
      return fail(RADICLE_STATUS_NOT_FOUND, "the placed reference is deleted");
    case fo4::forms::DuplicateStatus::parent_cell_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "the parent CELL is missing or deleted");
    case fo4::forms::DuplicateStatus::unsupported_signature:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the reference signature cannot be duplicated");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown duplicate status");
}

radicle_status delete_outcome(fo4::forms::DeleteStatus status) {
  switch (status) {
    case fo4::forms::DeleteStatus::deleted:
    case fo4::forms::DeleteStatus::marked_deleted:
      return RADICLE_STATUS_OK;
    case fo4::forms::DeleteStatus::referenced:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the record is still referenced by another record");
    case fo4::forms::DeleteStatus::reference_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "no placed reference with that key");
    case fo4::forms::DeleteStatus::already_deleted:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the placed reference is already deleted in the patch");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown delete status");
}

radicle_status persistence_outcome(fo4::forms::PersistenceStatus status, const std::string& message) {
  switch (status) {
    case fo4::forms::PersistenceStatus::changed:
    case fo4::forms::PersistenceStatus::unchanged:
      return RADICLE_STATUS_OK;
    case fo4::forms::PersistenceStatus::reference_missing:
      return refused(RADICLE_STATUS_NOT_FOUND, message, "no placed reference with that key");
    case fo4::forms::PersistenceStatus::reference_deleted:
      return refused(RADICLE_STATUS_NOT_FOUND, message, "the placed reference is deleted");
    case fo4::forms::PersistenceStatus::not_a_placed_reference:
      return refused(RADICLE_STATUS_INVALID_ARGUMENT, message, "the record is not a placed reference");
    case fo4::forms::PersistenceStatus::target_cell_missing:
      return refused(RADICLE_STATUS_NOT_FOUND, message, "no exterior CELL could be found or created for the reference");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown persistence status");
}

radicle_status cell_override_outcome(fo4::forms::CellOverrideStatus status) {
  switch (status) {
    case fo4::forms::CellOverrideStatus::inserted:
    case fo4::forms::CellOverrideStatus::already_exists:
      return RADICLE_STATUS_OK;
    case fo4::forms::CellOverrideStatus::source_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "the source plugin has no record with that key");
    case fo4::forms::CellOverrideStatus::not_a_cell:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the key does not name a CELL");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown cell override status");
}

radicle_status cell_edit_outcome(fo4::forms::CellEditStatus status) {
  switch (status) {
    case fo4::forms::CellEditStatus::edited:
      return RADICLE_STATUS_OK;
    case fo4::forms::CellEditStatus::cell_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "no CELL with that key");
    case fo4::forms::CellEditStatus::cell_deleted:
      return fail(RADICLE_STATUS_NOT_FOUND, "the winning CELL is deleted");
    case fo4::forms::CellEditStatus::not_a_cell:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the key does not name a CELL");
    case fo4::forms::CellEditStatus::target_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "a link target is not in the environment");
    case fo4::forms::CellEditStatus::target_type_not_allowed:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a link target has a record type this field does not accept");
    case fo4::forms::CellEditStatus::target_not_master:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a link target must come from a master of the patch");
    case fo4::forms::CellEditStatus::interior_flag_locked:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the interior flag of this CELL cannot change");
    case fo4::forms::CellEditStatus::invalid_value:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a CELL edit value is out of range");
    case fo4::forms::CellEditStatus::malformed:
      return fail(RADICLE_STATUS_PARSE_ERROR, "the CELL record is malformed");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown CELL edit status");
}

radicle_status cell_relocate_outcome(fo4::forms::CellRelocateStatus status) {
  switch (status) {
    case fo4::forms::CellRelocateStatus::relocated:
    case fo4::forms::CellRelocateStatus::unchanged:
      return RADICLE_STATUS_OK;
    case fo4::forms::CellRelocateStatus::cell_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "the patch has no CELL with that key");
    case fo4::forms::CellRelocateStatus::cell_deleted:
      return fail(RADICLE_STATUS_NOT_FOUND, "the CELL is deleted in the patch");
    case fo4::forms::CellRelocateStatus::not_a_cell:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the key does not name a CELL");
    case fo4::forms::CellRelocateStatus::not_exterior:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the CELL is not an exterior cell with a grid coordinate");
    case fo4::forms::CellRelocateStatus::persistent_cell:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the persistent exterior CELL of a worldspace cannot be relocated");
    case fo4::forms::CellRelocateStatus::invalid_coordinate:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the grid coordinate is outside the -110..110 cell range");
    case fo4::forms::CellRelocateStatus::destination_occupied:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "an exterior CELL already occupies the destination coordinate");
    case fo4::forms::CellRelocateStatus::malformed:
      return fail(RADICLE_STATUS_PARSE_ERROR, "the exterior CELL hierarchy is malformed");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exterior CELL relocation status");
}

radicle_status cell_move_outcome(const fo4::forms::CellMoveToGridResult& result) {
  switch (result.failure) {
    case fo4::forms::CellMoveFailure::none:
      return cell_relocate_outcome(result.status);
    case fo4::forms::CellMoveFailure::cell_missing:
      return fail(RADICLE_STATUS_NOT_FOUND, "no CELL with that key");
    case fo4::forms::CellMoveFailure::not_overridable:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the key does not name a CELL that can be overridden");
    case fo4::forms::CellMoveFailure::children_not_copied:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the CELL's child references could not be copied; the CELL was not moved");
    case fo4::forms::CellMoveFailure::teleports_not_translated:
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "incoming teleports could not be translated; the CELL was not moved");
  }
  return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown CELL move failure");
}

template <typename Fn>
radicle_status patch_key_op(radicle_plugin* patch, radicle_form_key target, const char* req_msg,
                            const char* key_msg, const char* what, bool args_ok, Fn&& fn) {
  clear_error();
  if (!args_ok || patch == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, req_msg);
  return guarded(what, [&] {
    const auto key = to_form_key(target);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, key_msg);
    return fn(*key);
  });
}

// The first use of the CELL, or of anything deleted with it, by a plugin other than the patch.
std::string outside_use_of_cell(const fo4::Plugin& patch, const radicle_env& env, const fo4::FormKey& cell) {
  auto keyed = patch;
  fo4::assign_record_form_keys(keyed);
  const auto keys = fo4::records_removed_by_delete(keyed, cell);
  const std::set<fo4::FormKey> removed(keys.begin(), keys.end());
  for (std::size_t i = 0; i < env.value.plugins().size(); ++i) {
    const auto& other = env.value.plugin(i);
    if (other.key == patch.key || std::ranges::none_of(other.header.masters, [&](const auto& master) { return master.key == patch.key; })) {
      continue;
    }
    try {
      auto probe = other;
      fo4::rekey_form_links_in_place(probe, cell, cell);
    } catch (const std::exception& error) {
      return "cannot prove that nothing in " + std::string(other.key.filename()) + " uses it: " + error.what();
    }
  }
  const auto& graph = reference_graph(env);
  for (const auto& key : keys) {
    for (const auto& version : env.value.versions(key)) {
      const auto& owner = env.value.plugin(version.plugin).key;
      if (owner != patch.key) return std::string(owner.filename()) + " overrides " + key.to_string() + " in it";
    }
    for (const auto& hit : graph.referenced_by(key)) {
      if (hit.plugin == patch.key || removed.contains(hit.source)) continue;
      return hit.source.to_string() + " in " + std::string(hit.plugin.filename()) + " refers to " + key.to_string();
    }
  }
  return {};
}

radicle_status edit_placed(radicle_plugin* patch, const radicle_env* env, radicle_form_key reference,
                           const radicle_placed_edit* edit, const char* extras_json,
                           radicle_placed_edit_result* out_result) {
  return patch_key_op(patch, reference, "patch, env, edit and out_result are required",
                      "a valid reference key is required", "unknown exception while editing a placed reference",
                      all_present(env, edit, out_result), [&](const auto& key) {
                        fo4::forms::PlacedReferenceEdit native;
                        if (!to_native_placed(*edit, native) ||
                            (extras_json != nullptr && !json_extras(extras_json, native))) {
                          return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a placed reference edit field is invalid");
                        }
                        if (const auto* refusal = refused_placed_edit(patch->value, env->value, key, native)) {
                          return fail(RADICLE_STATUS_INVALID_ARGUMENT, refusal);
                        }
                        const auto result = fo4::forms::edit_placed_reference(patch->value, env->value, key, native);
                        out_result->status = static_cast<radicle_placed_edit_status>(result.status);
                        out_result->copied_from = result.status == fo4::forms::PlacedReferenceEditStatus::edited
                                                      ? borrowed_plugin_name(*env, result.copied_from)
                                                      : nullptr;
                        out_result->relocated = result.relocated ? 1 : 0;
                        return placed_edit_outcome(result.status, result.message);
                      });
}

}  // namespace

static_assert(static_cast<int>(fo4::forms::CellRelocateStatus::malformed) == RADICLE_CELL_RELOCATE_MALFORMED);
static_assert(static_cast<int>(fo4::forms::PlacedReferenceEditStatus::field_absent) == RADICLE_PLACED_EDIT_FIELD_ABSENT);
static_assert(static_cast<int>(fo4::forms::DuplicateStatus::unsupported_signature) ==
              RADICLE_DUPLICATE_UNSUPPORTED_SIGNATURE);
static_assert(static_cast<int>(fo4::forms::PersistenceStatus::target_cell_missing) ==
              RADICLE_PERSISTENCE_TARGET_CELL_MISSING);
static_assert(static_cast<int>(fo4::forms::DeleteStatus::already_deleted) == RADICLE_DELETE_ALREADY_DELETED);
static_assert(static_cast<int>(fo4::forms::CellOverrideStatus::not_a_cell) == RADICLE_CELL_OVERRIDE_NOT_A_CELL);
static_assert(static_cast<int>(fo4::forms::CellEditStatus::malformed) == RADICLE_CELL_EDIT_MALFORMED);

extern "C" {

radicle_status radicle_plugin_edit_placed_reference(radicle_plugin* patch, const radicle_env* env,
                                                    radicle_form_key reference, const radicle_placed_edit* edit,
                                                    radicle_placed_edit_result* out_result) {
  return edit_placed(patch, env, reference, edit, nullptr, out_result);
}

radicle_status radicle_plugin_edit_placed_reference_json(radicle_plugin* patch, const radicle_env* env,
                                                         radicle_form_key reference, const radicle_placed_edit* edit,
                                                         const char* extras_json,
                                                         radicle_placed_edit_result* out_result) {
  if (extras_json == nullptr) {
    clear_error();
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "extras_json is required");
  }
  return edit_placed(patch, env, reference, edit, extras_json, out_result);
}

radicle_status radicle_plugin_delete_cell(radicle_plugin* patch, const radicle_env* env, radicle_form_key cell,
                                          size_t* out_references, size_t* out_navmeshes) {
  return patch_key_op(patch, cell, "patch, env, out_references and out_navmeshes are required",
                      "a valid CELL key is required", "unknown exception while deleting a CELL",
                      all_present(env, out_references, out_navmeshes), [&](const auto& key) {
                        // delete_plugin_cell itself refuses a CELL the patch did not create.
                        if (key.owner() == patch->value.key) {
                          const auto use = outside_use_of_cell(patch->value, *env, key);
                          if (!use.empty()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, use.c_str());
                        }
                        try {
                          const auto result = fo4::forms::delete_plugin_cell(patch->value, key);
                          *out_references = result.references;
                          *out_navmeshes = result.navmeshes;
                        } catch (const fo4::CellError& error) {
                          return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
                        }
                        return RADICLE_STATUS_OK;
                      });
}

radicle_status radicle_plugin_set_placed_persistent(radicle_plugin* patch, const radicle_env* env,
                                                    radicle_form_key reference, int32_t persistent,
                                                    radicle_persistence_status* out_status) {
  return patch_key_op(patch, reference, "patch, env and out_status are required",
                      "a valid reference key is required",
                      "unknown exception while changing placed reference persistence", all_present(env, out_status),
                      [&](const auto& key) {
                        try {
                          const auto result =
                              fo4::forms::set_placed_reference_persistent(patch->value, env->value, key, persistent != 0);
                          *out_status = static_cast<radicle_persistence_status>(result.status);
                          return persistence_outcome(result.status, result.message);
                        } catch (const fo4::forms::PlacedReferenceError& error) {
                          return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
                        }
                      });
}

radicle_status radicle_plugin_duplicate_placed_reference(radicle_plugin* patch, const radicle_env* env,
                                                         radicle_form_key reference,
                                                         const radicle_duplicate_options* options,
                                                         radicle_duplicate_status* out_status,
                                                         radicle_form_key* out_new) {
  if (out_new != nullptr) *out_new = {nullptr, 0};
  return patch_key_op(patch, reference, "patch, env, out_status and out_new are required",
                      "a valid reference key is required", "unknown exception while duplicating a placed reference",
                      all_present(env, out_status, out_new), [&](const auto& key) {
                        fo4::forms::DuplicateOptions native;
                        if (options != nullptr) {
                          native.offset = to_position(options->offset_position, options->offset_rotation);
                          native.keep_editor_id = options->keep_editor_id != 0;
                        }
                        const auto result = fo4::forms::duplicate_placed_reference(patch->value, env->value, key, native);
                        *out_status = static_cast<radicle_duplicate_status>(result.status);
                        if (result.status != fo4::forms::DuplicateStatus::duplicated) return duplicate_outcome(result.status);
                        *out_new = {patch->value.key.filename().data(), result.new_reference.local().value()};
                        return RADICLE_STATUS_OK;
                      });
}

radicle_status radicle_plugin_delete_placed_reference(radicle_plugin* patch, const radicle_env* env,
                                                      radicle_form_key reference,
                                                      radicle_delete_status* out_status) {
  return patch_key_op(patch, reference, "patch, env and out_status are required",
                      "a valid reference key is required", "unknown exception while deleting a placed reference",
                      all_present(env, out_status), [&](const auto& key) {
                        const auto result = fo4::forms::delete_placed_reference(patch->value, env->value, key);
                        *out_status = static_cast<radicle_delete_status>(result.status);
                        return delete_outcome(result.status);
                      });
}

radicle_status radicle_plugin_copy_cell_override(radicle_plugin* patch, const radicle_plugin* source,
                                                 radicle_form_key cell, radicle_cell_override_status* out_status) {
  return patch_key_op(patch, cell, "patch, source and out_status are required", "a valid CELL key is required",
                      "unknown exception while copying a CELL override", all_present(source, out_status),
                      [&](const auto& key) {
                        if (patch == source) {
                          return fail(RADICLE_STATUS_INVALID_ARGUMENT, "source must be a different plugin from patch");
                        }
                        const auto status = fo4::forms::copy_cell_as_override(patch->value, source->value, key);
                        *out_status = static_cast<radicle_cell_override_status>(status);
                        return cell_override_outcome(status);
                      });
}

radicle_status radicle_plugin_edit_cell(radicle_plugin* patch, const radicle_env* env, radicle_form_key cell,
                                        const radicle_cell_edit* edit, radicle_cell_edit_status* out_status) {
  return patch_key_op(patch, cell, "patch, env, edit and out_status are required", "a valid CELL key is required",
                      "unknown exception while editing a CELL", all_present(env, edit, out_status),
                      [&](const auto& key) {
                        fo4::forms::CellEdit native;
                        if (!to_native_cell(*edit, native)) {
                          return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a CELL edit field is invalid");
                        }
                        const auto result = fo4::forms::edit_cell(patch->value, env->value, key, native);
                        *out_status = static_cast<radicle_cell_edit_status>(result.status);
                        return cell_edit_outcome(result.status);
                      });
}

radicle_status radicle_plugin_set_cell_editor_id(radicle_plugin* patch, const radicle_env* env, radicle_form_key cell,
                                                 const char* editor_id, radicle_cell_edit_status* out_status) {
  return patch_key_op(patch, cell, "patch, env, editor_id and out_status are required", "a valid CELL key is required",
                      "unknown exception while renaming a CELL", all_present(env, editor_id, out_status),
                      [&](const auto& key) {
                        fo4::forms::CellEdit native;
                        native.editor_id = editor_id;
                        const auto result = fo4::forms::edit_cell(patch->value, env->value, key, native);
                        *out_status = static_cast<radicle_cell_edit_status>(result.status);
                        if (result.status == fo4::forms::CellEditStatus::invalid_value) {
                          return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                                      "the editor ID is empty or already used by another CELL in the patch");
                        }
                        return cell_edit_outcome(result.status);
                      });
}

radicle_status radicle_plugin_relocate_exterior_cell(radicle_plugin* patch, radicle_form_key cell, int32_t x,
                                                     int32_t y, radicle_cell_relocate_status* out_status) {
  return patch_key_op(patch, cell, "patch and out_status are required", "a valid CELL key is required",
                      "unknown exception while relocating an exterior CELL", out_status != nullptr,
                      [&](const auto& key) {
                        const auto result = fo4::forms::relocate_exterior_cell(patch->value, key, x, y);
                        *out_status = static_cast<radicle_cell_relocate_status>(result.status);
                        return cell_relocate_outcome(result.status);
                      });
}

radicle_status radicle_plugin_move_cell_to_grid(radicle_plugin* patch, const radicle_env* env, radicle_form_key cell,
                                                int32_t x, int32_t y, radicle_cell_move_result* out_result) {
  if (out_result != nullptr) *out_result = {RADICLE_CELL_RELOCATE_CELL_MISSING, 0, 0, 0};
  return patch_key_op(patch, cell, "patch, env and out_result are required", "a valid CELL key is required",
                      "unknown exception while moving a CELL to a grid", env != nullptr && out_result != nullptr,
                      [&](const auto& key) {
                        const auto result = fo4::forms::move_cell_to_grid(patch->value, env->value, key, x, y);
                        out_result->status = static_cast<radicle_cell_relocate_status>(result.status);
                        out_result->relocated = result.failure == fo4::forms::CellMoveFailure::none &&
                                                result.status == fo4::forms::CellRelocateStatus::relocated;
                        out_result->incoming_teleports_updated = result.teleports_updated;
                        return cell_move_outcome(result);
                      });
}

}  // extern "C"
