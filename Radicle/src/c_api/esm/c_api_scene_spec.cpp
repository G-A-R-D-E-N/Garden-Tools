#include "c_api_scene_internal.hpp"
#include "fo4/c_api_dialogue.h"
#include "fo4/c_api_dialogue_ext.h"
#include "fo4/forms/scene.hpp"
#include "fo4/plugin/vmad_writer.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/text/encoding.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cctype>

namespace {

using namespace radicle_c_scene_detail;

template <typename Fn>
radicle_status catch_scene_errors(const char* what, Fn&& fn) {
  return guarded(what, [&] { return catch_scene_domain_errors(std::forward<Fn>(fn)); });
}

template <typename Fn>
radicle_status scene_group_edit(radicle_plugin* plugin, radicle_form_key key, const char* what,
                                const char* range_msg, Fn&& fn) {
  clear_error();
  if (plugin == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and a valid record key are required");
  }
  return catch_scene_errors(what, [&] {
    const auto form_key = to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and a valid record key are required");
    return map_scene_group(fn(plugin->value, *form_key), range_msg);
  });
}

std::string scene_path_for(std::string_view prefix, std::string_view name) {
  std::string path = "SCEN\\";
  path += prefix;
  path += name;
  path[5 + prefix.size()] = static_cast<char>(std::toupper(static_cast<unsigned char>(path[5 + prefix.size()])));
  return path;
}

radicle_status apply_scene_scalar_text(fo4::Plugin& plugin, const fo4::FormKey& scene, const std::string& path,
                                       std::size_t group, const std::string& text) {
  auto status = fo4::set_scene_scalar(plugin, scene, path, group, text);
  if (status == fo4::ScalarMutationStatus::subrecord_missing) {
    const auto ensured = fo4::ensure_scene_member(plugin, scene, path, group);
    if (ensured == fo4::ScalarMutationStatus::record_missing) return map_scene_scalar(ensured, "");
    if (ensured == fo4::ScalarMutationStatus::subrecord_missing) {
      return fail(RADICLE_STATUS_NOT_FOUND, "scene has no such group or the field does not apply to it");
    }
    status = fo4::set_scene_scalar(plugin, scene, path, group, text);
  }
  return map_scene_scalar(status, "scene has no such group or the group has no such subrecord");
}

radicle_status apply_scene_link_text(fo4::Plugin& plugin, const fo4::FormKey& scene, const std::string& path,
                                     std::size_t group, bool in_action, const fo4::FormKey& target) {
  auto write = [&] {
    return in_action ? fo4::set_scene_action_formlink(plugin, scene, group, path, target)
                     : fo4::set_scene_formlink(plugin, scene, path, target);
  };
  auto status = write();
  if (status == fo4::FormLinkFieldMutationStatus::subrecord_missing) {
    if (target.owner().empty() && target.local().value() == 0) return RADICLE_STATUS_OK;
    const auto ensured = fo4::ensure_scene_member(plugin, scene, path, group);
    if (ensured == fo4::ScalarMutationStatus::record_missing) return map_scene_scalar(ensured, "");
    if (ensured == fo4::ScalarMutationStatus::subrecord_missing) {
      return fail(RADICLE_STATUS_NOT_FOUND, "scene has no such group or the link does not apply to it");
    }
    status = write();
  }
  return map_scene_link(status, "scene has no such action or the action has no such subrecord");
}

radicle_status apply_scene_fields(fo4::Plugin& plugin, const fo4::FormKey& scene, std::string_view prefix,
                                  std::size_t group, bool in_action, const nlohmann::json& spec,
                                  std::initializer_list<std::string_view> handled) {
  for (const auto& [name, value] : spec.items()) {
    if (std::find(handled.begin(), handled.end(), std::string_view(name)) != handled.end()) continue;
    std::string lowered = name;
    std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lowered.find("conditions") != std::string::npos) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "scene conditions are not writable through a scene spec");
    }
    if (name.empty()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "scene spec keys must not be empty");
    const auto path = scene_path_for(prefix, name);
    const bool is_link = value.is_null() ||
                         (value.is_string() && (value.get<std::string>().empty() ||
                                                value.get<std::string>().find(':') != std::string::npos));
    radicle_status status = RADICLE_STATUS_OK;
    if (is_link) {
      fo4::FormKey target;
      if (value.is_string() && !value.get<std::string>().empty()) target = fo4::FormKey::parse(value.get<std::string>());
      status = apply_scene_link_text(plugin, scene, path, group, in_action, target);
    } else if (value.is_boolean()) {
      status = apply_scene_scalar_text(plugin, scene, path, group, value.get<bool>() ? "1" : "0");
    } else if (value.is_number()) {
      status = apply_scene_scalar_text(plugin, scene, path, group, value.dump());
    } else if (value.is_string()) {
      status = apply_scene_scalar_text(plugin, scene, path, group, value.get<std::string>());
    } else {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "scene spec values must be null, bool, number or string");
    }
    if (status != RADICLE_STATUS_OK) return status;
  }
  return RADICLE_STATUS_OK;
}

std::optional<std::string> spec_stored_name(const nlohmann::json& spec, const char* key, bool& bad) {
  const auto found = spec.find(key);
  if (found == spec.end()) return std::nullopt;
  if (!found->is_string()) {
    bad = true;
    return std::nullopt;
  }
  const auto stored = fo4::text::utf8_to_windows1252(found->get<std::string>());
  if (!stored) bad = true;
  return stored;
}

std::optional<fo4::ScenePart> scene_part_named(std::string_view part) {
  if (part == "phase") return fo4::ScenePart::phase;
  if (part == "actor") return fo4::ScenePart::actor;
  if (part == "action") return fo4::ScenePart::action;
  return std::nullopt;
}

radicle_status create_scene_action(fo4::Plugin& plugin, const fo4::FormKey& scene, std::size_t index,
                                   const nlohmann::json& spec) {
  const auto type = spec.find("type");
  if (type == spec.end() || !type->is_number_unsigned() || type->get<std::uint64_t>() > 0xFFFFu) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "spec.type (16-bit) is required to create a missing scene action");
  }
  return map_scene_group(fo4::insert_scene_action(plugin, scene, index, type->get<std::uint16_t>()),
                         "scene has fewer actions than the requested index");
}

radicle_status ensure_scene_index(fo4::Plugin& plugin, const fo4::FormKey& scene, fo4::ScenePart part,
                                  std::size_t index, const nlohmann::json& spec, const std::string& name) {
  const auto count = fo4::scene_group_count(plugin, scene, part);
  if (!count) return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
  if (index > *count) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "scene index is past the end, add members in order");
  }
  if (index < *count) return RADICLE_STATUS_OK;
  if (part == fo4::ScenePart::phase) {
    return map_scene_group(fo4::insert_scene_phase(plugin, scene, index, name),
                           "scene has fewer phases than the requested index");
  }
  if (part == fo4::ScenePart::actor) {
    return map_scene_group(fo4::insert_scene_actor(plugin, scene, index),
                           "scene has fewer actors than the requested index");
  }
  return create_scene_action(plugin, scene, index, spec);
}

radicle_status apply_action_packages(fo4::Plugin& plugin, const fo4::FormKey& scene, std::size_t index,
                                     const nlohmann::json& spec) {
  const auto packages = spec.find("packages");
  if (packages == spec.end()) return RADICLE_STATUS_OK;
  if (!packages->is_array()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "spec.packages must be an array of form keys");
  std::vector<fo4::FormKey> keys;
  for (const auto& row : *packages) {
    if (!row.is_string()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "spec.packages must hold form key text");
    keys.push_back(fo4::FormKey::parse(row.get<std::string>()));
  }
  return map_scene_link(fo4::set_scene_action_packages(plugin, scene, index, keys),
                        "scene or package action not found");
}

radicle_status apply_action_head_tracking(fo4::Plugin& plugin, const fo4::FormKey& scene, std::size_t index,
                                          const nlohmann::json& spec) {
  const auto tracking = spec.find("headTracking");
  if (tracking == spec.end()) return RADICLE_STATUS_OK;
  if (!tracking->is_array()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "spec.headTracking must be an array of integers");
  std::vector<std::int32_t> aliases;
  for (const auto& row : *tracking) {
    if (!row.is_number_integer() || row.get<std::int64_t>() < INT32_MIN || row.get<std::int64_t>() > INT32_MAX) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "spec.headTracking entries must be 32-bit integers");
    }
    aliases.push_back(row.get<std::int32_t>());
  }
  return map_scene_link(fo4::set_scene_action_headtracking(plugin, scene, index, aliases),
                        "scene or head tracking action not found");
}

radicle_status apply_scene_action(fo4::Plugin& plugin, const fo4::FormKey& scene, std::size_t index,
                                  const nlohmann::json& spec, const std::optional<std::string>& name) {
  if (name) {
    const auto status = map_scene_scalar(fo4::set_scene_action_name(plugin, scene, index, *name),
                                         "scene has no action at that index or the action has no name");
    if (status != RADICLE_STATUS_OK) return status;
  }
  if (const auto status = apply_action_packages(plugin, scene, index, spec); status != RADICLE_STATUS_OK) return status;
  if (const auto status = apply_action_head_tracking(plugin, scene, index, spec); status != RADICLE_STATUS_OK) {
    return status;
  }
  return apply_scene_fields(plugin, scene, "Action\\", index, true, spec, {"name", "packages", "headTracking", "type"});
}

radicle_status apply_scene_phase(fo4::Plugin& plugin, const fo4::FormKey& scene, std::size_t index,
                                 const nlohmann::json& spec, const std::optional<std::string>& name) {
  if (name) {
    const auto status = map_scene_scalar(fo4::set_scene_phase_name(plugin, scene, index, *name),
                                         "scene has no phase at that index or the phase has no name");
    if (status != RADICLE_STATUS_OK) return status;
  }
  return apply_scene_fields(plugin, scene, "Phase\\", index, false, spec, {"name"});
}

radicle_status apply_scene_spec_to(fo4::Plugin& plugin, const fo4::FormKey& scene, std::string_view part,
                                   std::size_t index, const nlohmann::json& spec) {
  if (part == "scene") return apply_scene_fields(plugin, scene, "", 0, false, spec, {});
  const auto scene_part = scene_part_named(part);
  if (!scene_part) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "part must be scene, phase, actor or action");
  bool bad_name = false;
  const auto name = spec_stored_name(spec, "name", bad_name);
  if (bad_name) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "spec.name must be text representable in Windows-1252");
  const auto made = ensure_scene_index(plugin, scene, *scene_part, index, spec, name.value_or(""));
  if (made != RADICLE_STATUS_OK) return made;
  if (*scene_part == fo4::ScenePart::phase) return apply_scene_phase(plugin, scene, index, spec, name);
  if (*scene_part == fo4::ScenePart::actor) return apply_scene_fields(plugin, scene, "Actor\\", index, false, spec, {});
  return apply_scene_action(plugin, scene, index, spec, name);
}

}

radicle_status radicle_plugin_apply_scene_spec(radicle_plugin* plugin, radicle_form_key key, const char* part,
                                               size_t index, const char* spec_json) {
  clear_error();
  const auto form_key = to_form_key(key);
  if (plugin == nullptr || !form_key || part == nullptr || spec_json == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key, part and spec_json are required");
  }
  nlohmann::json spec;
  try {
    spec = nlohmann::json::parse(spec_json);
  } catch (const nlohmann::json::exception& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  }
  if (!spec.is_object()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "spec_json must be a JSON object");
  std::string part_name = part;
  std::transform(part_name.begin(), part_name.end(), part_name.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return catch_scene_errors("unknown exception while applying a scene spec", [&]() -> radicle_status {
    auto* record = fo4::detail::find_mutable_record(plugin->value, *form_key);
    if (record == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
    struct Restore {
      fo4::Record* target;
      fo4::Record saved;
      bool keep{false};
      ~Restore() {
        if (!keep) *target = std::move(saved);
      }
    } restore{record, *record};
    const auto status = apply_scene_spec_to(plugin->value, *form_key, part_name, index, spec);
    restore.keep = status == RADICLE_STATUS_OK;
    return status;
  });
}

radicle_status radicle_plugin_move_scene_phase(radicle_plugin* plugin, radicle_form_key key, size_t from,
                                               size_t to) {
  return scene_group_edit(plugin, key, "unknown exception while moving a scene phase",
                          "scene has no phase at that index", [&](auto& p, const auto& fk) {
                            return fo4::move_scene_phase(p, fk, from, to);
                          });
}

radicle_status radicle_plugin_move_scene_action(radicle_plugin* plugin, radicle_form_key key, size_t from,
                                                size_t to) {
  return scene_group_edit(plugin, key, "unknown exception while moving a scene action",
                          "scene has no action at that index", [&](auto& p, const auto& fk) {
                            return fo4::move_scene_action(p, fk, from, to);
                          });
}
