#include "../core/c_api_env_internal.hpp"
#include "c_api_forms_internal.hpp"
#include "c_api_scene_internal.hpp"
#include "fo4/c_api_dialogue.h"
#include "fo4/environment/gameplay_systems.hpp"
#include "fo4/forms/scene.hpp"
#include "fo4/plugin/vmad_writer.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/text/encoding.hpp"

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using namespace radicle_c_forms_detail;
using namespace radicle_c_scene_detail;
using Conditions = std::vector<radicle_dialogue_condition>;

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

std::optional<fo4::ScenePart> to_scene_part(radicle_scene_part part) {
  switch (part) {
    case RADICLE_SCENE_PART_PHASE: return fo4::ScenePart::phase;
    case RADICLE_SCENE_PART_ACTOR: return fo4::ScenePart::actor;
    case RADICLE_SCENE_PART_ACTION: return fo4::ScenePart::action;
  }
  return std::nullopt;
}

struct InfoHolder {
  radicle_dialogue_info view{};
  std::vector<radicle_dialogue_response> responses;
  Conditions conditions;
  std::deque<std::string> strings;
};

struct ScenePackageHolder {
  radicle_scene_package_list view{};
  std::deque<std::string> names;
  std::vector<radicle_form_key> packages;
};

struct SceneHolder {
  radicle_scene_info view{};
  std::vector<radicle_scene_phase> phases;
  std::vector<radicle_scene_actor> actors;
  std::vector<radicle_scene_action> actions;
  std::vector<Conditions> starts, completions;
  std::vector<std::vector<radicle_scene_payload>> payloads;
  Conditions conditions;
  std::deque<std::string> strings;
};

radicle_dialogue_text text(const radicle_env& env, const fo4::env::RecordName& name) {
  return {static_cast<radicle_name_kind>(name.kind),
          name.kind == fo4::env::NameKind::inline_text ? stored_text(env, name.text) : nullptr, name.string_id};
}

const char* condition_text(std::deque<std::string>& strings, const std::optional<std::string>& value) {
  if (!value) return nullptr;
  strings.push_back(fo4::text::windows1252_to_utf8(*value));
  return strings.back().c_str();
}

Conditions conditions(std::deque<std::string>& strings, const std::vector<fo4::CtdaCondition>& source) {
  Conditions out;
  for (const auto& c : source) out.push_back({c.flags_byte, c.comparison_raw, c.function, c.unknown2,
      c.param1, c.param2, c.run_on, c.reference, c.unknown3,
      condition_text(strings, c.parameter1_string), condition_text(strings, c.parameter2_string)});
  return out;
}

radicle_status scene_scalar_edit(radicle_plugin* plugin, radicle_form_key key, const char* path, size_t group_index,
                                 const char* value, decltype(&fo4::set_scene_scalar) write) {
  clear_error();
  const auto form_key = to_form_key(key);
  if (plugin == nullptr || !form_key || path == nullptr || value == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key, path and value are required");
  }
  return catch_scene_errors("unknown exception while setting scene field", [&] {
    return map_scene_scalar(write(plugin->value, *form_key, path, group_index, value),
                            "scene has no such group or the group has no such subrecord");
  });
}

template <typename Fn>
radicle_status scene_named_edit(radicle_plugin* plugin, radicle_form_key key, const char* name,
                                const char* req_msg, const char* enc_msg, const char* what, Fn&& fn) {
  clear_error();
  if (plugin == nullptr || name == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, req_msg);
  }
  return catch_scene_errors(what, [&] {
    const auto form_key = to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, req_msg);
    const auto stored = fo4::text::utf8_to_windows1252(name);
    if (!stored) return fail(RADICLE_STATUS_INVALID_ARGUMENT, enc_msg);
    return fn(plugin->value, *form_key, *stored);
  });
}

template <typename Fn>
radicle_status scene_link_edit(radicle_plugin* plugin, radicle_form_key key, const char* path,
                               const radicle_form_key* target, const char* what, const char* missing_msg, Fn&& fn) {
  clear_error();
  const auto form_key = to_form_key(key);
  const auto target_key = target == nullptr ? std::optional<fo4::FormKey>{fo4::FormKey{}} : to_form_key(*target);
  if (plugin == nullptr || !form_key || path == nullptr || !target_key) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key, path and a valid target are required");
  }
  return catch_scene_errors(what, [&] {
    return map_scene_link(fn(plugin->value, *form_key, *target_key), missing_msg);
  });
}

}

extern "C" {

radicle_status radicle_dialogue_topic_get_info(const radicle_env* env, const radicle_record* record,
                                               radicle_dialogue_topic_info* out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding DIAL", [&](radicle_dialogue_topic_info& v) {
    const auto t = fo4::env::decode_dialogue_topic(env->value, *to_ref(record));
    if (t.data) {
      v.has_data = 1;
      v.flags = t.data->flags;
      v.category = t.data->category;
      v.subtype = t.data->subtype;
    }
    set_optional(t.priority, v.has_priority, v.priority);
    set_optional(t.info_count, v.has_info_count, v.info_count);
    if (t.subtype_name) {
      v.has_subtype_name = 1;
      std::copy(t.subtype_name->begin(), t.subtype_name->end(), v.subtype_name);
    }
    v.branch = to_c_key(*env, t.branch);
    v.quest = to_c_key(*env, t.quest);
    v.keyword = to_c_key(*env, t.keyword);
  }, "env, record and output required");
}

radicle_status radicle_env_dialogue_default_priority(const radicle_env* env, float* out_priority) {
  return guarded(env, out_priority, "unknown exception while reading DIAL priorities", [&](float& priority) {
    const auto found = fo4::env::most_common_dialogue_topic_priority(env->value);
    if (!found) return fail(RADICLE_STATUS_NOT_FOUND, "no winning DIAL record carries a priority");
    priority = *found;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_dialogue_info_decode(const radicle_env* env, const radicle_record* record,
                                            const radicle_dialogue_info** out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding INFO", [&](InfoHolder& h) {
    const auto d = fo4::env::decode_dialogue_info(env->value, *to_ref(record));
    auto& v = h.view;
    if (d.data) {
      v.has_data = 1;
      v.flags = (*d.data)[0];
      v.reset_time_encoded = (*d.data)[1];
    }
    set_optional(d.reset_hours(), v.has_reset_hours, v.reset_hours);
    v.previous_topic = to_c_key(*env, d.previous_topic);
    v.previous_info = to_c_key(*env, d.previous_info);
    v.shared_info = to_c_key(*env, d.shared_info);
    v.info_group = to_c_key(*env, d.info_group);
    v.speaker = to_c_key(*env, d.speaker);
    v.start_scene = to_c_key(*env, d.start_scene);
    v.prompt = text(*env, d.prompt);
    for (const auto& r : d.responses) {
      h.responses.push_back({to_c_key(*env, r.emotion), to_c_key(*env, r.sound), r.number, r.unknown,
                             r.interrupt_percent, r.camera_target_alias, r.camera_location_alias, text(*env, r.text),
                             to_c_key(*env, r.speaker_idle), to_c_key(*env, r.listener_idle)});
    }
    h.conditions = conditions(h.strings, d.conditions);
    v.responses = h.responses.data();
    v.response_count = h.responses.size();
    v.conditions = h.conditions.data();
    v.condition_count = h.conditions.size();
  }, "env, record and output required");
}

void radicle_dialogue_info_free(const radicle_dialogue_info* info) {
  free_holder<InfoHolder>(info);
}

radicle_status radicle_scene_decode(const radicle_env* env, const radicle_record* record,
                                    const radicle_scene_info** out_scene) {
  return guarded(env, record, out_scene, "unknown exception while decoding SCEN", [&](SceneHolder& h) {
    const auto s = fo4::env::decode_scene(env->value, *to_ref(record));
    auto& v = h.view;
    set_optional(s.flags, v.has_flags, v.flags);
    v.parent_quest = to_c_key(*env, s.parent_quest);
    v.template_scene = to_c_key(*env, s.template_scene);
    set_optional(s.last_action_index, v.has_last_action_index, v.last_action_index);
    set_optional(s.fov_override, v.has_fov_override, v.fov_override);
    h.starts.resize(s.phases.size());
    h.completions.resize(s.phases.size());
    for (std::size_t i = 0; i < s.phases.size(); ++i) {
      const auto& p = s.phases[i];
      radicle_scene_phase row{};
      row.name = stored_text(*env, p.name);
      set_optional(p.editor_width, row.has_editor_width, row.editor_width);
      set_optional(p.flags, row.has_flags, row.flags);
      if (p.quest_stages) {
        row.has_quest_stages = 1;
        row.start_quest_stage = (*p.quest_stages)[0];
        row.completion_quest_stage = (*p.quest_stages)[1];
      }
      h.starts[i] = conditions(h.strings, p.start_conditions);
      h.completions[i] = conditions(h.strings, p.completion_conditions);
      row.start_conditions = h.starts[i].data();
      row.start_condition_count = h.starts[i].size();
      row.completion_conditions = h.completions[i].data();
      row.completion_condition_count = h.completions[i].size();
      h.phases.push_back(row);
    }
    for (const auto& a : s.actors) h.actors.push_back({a.alias, a.flags, a.behavior_flags});
    h.payloads.resize(s.actions.size());
    for (std::size_t i = 0; i < s.actions.size(); ++i) {
      const auto& a = s.actions[i];
      radicle_scene_action row{};
      row.type = a.type;
      row.name = stored_text(*env, a.name);
      set_optional(a.actor_alias, row.has_actor_alias, row.actor_alias);
      set_optional(a.index, row.has_index, row.index);
      set_optional(a.flags, row.has_flags, row.flags);
      set_optional(a.start_phase, row.has_start_phase, row.start_phase);
      set_optional(a.end_phase, row.has_end_phase, row.end_phase);
      for (const auto& sub : a.payload) {
        radicle_scene_payload raw{};
        const auto name = sub.signature.to_string();
        std::copy(name.begin(), name.end(), raw.signature);
        raw.bytes = reinterpret_cast<const std::uint8_t*>(sub.data.data());
        raw.size = sub.data.size();
        h.payloads[i].push_back(raw);
      }
      row.payload = h.payloads[i].data();
      row.payload_count = h.payloads[i].size();
      h.actions.push_back(row);
    }
    h.conditions = conditions(h.strings, s.conditions);
    v.phases = h.phases.data();
    v.phase_count = h.phases.size();
    v.actors = h.actors.data();
    v.actor_count = h.actors.size();
    v.actions = h.actions.data();
    v.action_count = h.actions.size();
    v.conditions = h.conditions.data();
    v.condition_count = h.conditions.size();
  }, "env, record and output required");
}

void radicle_scene_free(const radicle_scene_info* scene) {
  free_holder<SceneHolder>(scene);
}

const char* radicle_scene_action_type_name(uint16_t type) {
  return fo4::env::scene_action_type_name(type).data();
}

radicle_status radicle_plugin_set_scene_scalar(radicle_plugin* plugin, radicle_form_key key, const char* path,
                                               size_t group_index, const char* value) {
  return scene_scalar_edit(plugin, key, path, group_index, value, &fo4::set_scene_scalar);
}

radicle_status radicle_plugin_put_scene_scalar(radicle_plugin* plugin, radicle_form_key key, const char* path,
                                               size_t group_index, const char* value) {
  return scene_scalar_edit(plugin, key, path, group_index, value, &fo4::put_scene_scalar);
}

radicle_status radicle_plugin_set_scene_formlink(radicle_plugin* plugin, radicle_form_key key, const char* path,
                                                 const radicle_form_key* target) {
  return scene_link_edit(plugin, key, path, target, "unknown exception while setting scene link",
                         "scene has no such subrecord", [&](auto& p, const auto& fk, const auto& tk) {
                           return fo4::set_scene_formlink(p, fk, path, tk);
                         });
}

radicle_status radicle_plugin_set_scene_action_formlink(radicle_plugin* plugin, radicle_form_key key, size_t index,
                                                        const char* path, const radicle_form_key* target) {
  return scene_link_edit(plugin, key, path, target, "unknown exception while setting action scene link",
                         "scene has no such action or the action has no such subrecord",
                         [&](auto& p, const auto& fk, const auto& tk) {
                           return fo4::set_scene_action_formlink(p, fk, index, path, tk);
                         });
}

radicle_status radicle_plugin_put_scene_formlink(radicle_plugin* plugin, radicle_form_key key, const char* path,
                                                 size_t group_index, const radicle_form_key* target) {
  return scene_link_edit(plugin, key, path, target, "unknown exception while putting scene link",
                         "scene has no such group or the group has no such subrecord",
                         [&](auto& p, const auto& fk, const auto& tk) {
                           return fo4::put_scene_formlink(p, fk, path, group_index, tk);
                         });
}

radicle_status radicle_plugin_read_scene_action_packages(const radicle_plugin* plugin, radicle_form_key key,
    size_t action, const radicle_scene_package_list** out_list) {
  clear_error();
  const auto form_key = to_form_key(key);
  if (!plugin || !form_key || !out_list) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, scene and output are required");
  *out_list = nullptr;
  return guarded("unknown exception while reading scene action packages", [&] {
    try {
      const auto packages = fo4::read_scene_action_packages(plugin->value, *form_key, action);
      if (!packages) return fail(RADICLE_STATUS_NOT_FOUND, "scene or package action not found");
      auto holder = std::make_unique<ScenePackageHolder>();
      holder->packages.reserve(packages->size());
      for (const auto& package : *packages) {
        holder->names.emplace_back(package.owner().filename());
        holder->packages.push_back({holder->names.back().c_str(), package.local().value()});
      }
      holder->view.packages = holder->packages.data(); holder->view.count = holder->packages.size();
      holder->view.internal = holder.get(); *out_list = &holder.release()->view;
      return RADICLE_STATUS_OK;
    } catch (const fo4::schema::FormLinkFieldError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::schema::ScalarError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

void radicle_scene_package_list_free(const radicle_scene_package_list* list) {
  if (list) delete static_cast<ScenePackageHolder*>(list->internal);
}

radicle_status radicle_plugin_set_scene_action_packages(radicle_plugin* plugin, radicle_form_key key,
    size_t action, const radicle_form_key* packages, size_t count) {
  clear_error();
  const auto form_key = to_form_key(key);
  if (!plugin || !form_key || (count && !packages) || count > UINT32_MAX / 4)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, scene and valid package array are required");
  return guarded("unknown exception while setting scene action packages", [&] {
    try {
      std::vector<fo4::FormKey> values; values.reserve(count);
      for (size_t i = 0; i < count; ++i) {
        const auto item = to_form_key(packages[i]);
        if (!item) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid package form key");
        values.push_back(*item);
      }
      switch (fo4::set_scene_action_packages(plugin->value, *form_key, action, values)) {
        case fo4::FormLinkFieldMutationStatus::record_missing:
        case fo4::FormLinkFieldMutationStatus::subrecord_missing:
          return fail(RADICLE_STATUS_NOT_FOUND, "scene or package action not found");
        case fo4::FormLinkFieldMutationStatus::record_mismatch:
          return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not a scene");
        default: return RADICLE_STATUS_OK;
      }
    } catch (const fo4::schema::FormLinkFieldError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::schema::ScalarError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

radicle_status radicle_plugin_read_scene_action_start_phase(const radicle_plugin* plugin, radicle_form_key key,
    size_t action, size_t index, uint8_t* has_index, uint16_t* phase_index, uint8_t* has_name,
    uint8_t** name, size_t* name_size) {
  clear_error();
  const auto form_key = to_form_key(key);
  if (!plugin || !form_key || !has_index || !phase_index || !has_name || !name || !name_size)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, scene and output pointers are required");
  *has_index = 0; *phase_index = 0; *has_name = 0; *name = nullptr; *name_size = 0;
  return guarded("unknown exception while reading Start Scene phase", [&] {
    try {
      const auto phase = fo4::read_scene_action_start_phase(plugin->value, *form_key, action, index);
      if (!phase) return fail(RADICLE_STATUS_NOT_FOUND, "scene, action or entry not found");
      std::string text;
      if (phase->name) text = fo4::text::windows1252_to_utf8(*phase->name);
      uint8_t* copy = nullptr;
      if (!text.empty()) {
        copy = static_cast<uint8_t*>(std::malloc(text.size()));
        if (!copy) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "cannot allocate phase name");
        std::memcpy(copy, text.data(), text.size());
      }
      *has_index = phase->index.has_value();
      *phase_index = phase->index.value_or(0);
      *has_name = phase->name.has_value();
      *name = copy; *name_size = text.size();
      return RADICLE_STATUS_OK;
    } catch (const fo4::schema::FormLinkFieldError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::schema::ScalarError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

static radicle_status scene_phase_status(fo4::FormLinkFieldMutationStatus status) {
  if (status == fo4::FormLinkFieldMutationStatus::record_missing || status == fo4::FormLinkFieldMutationStatus::subrecord_missing)
    return fail(RADICLE_STATUS_NOT_FOUND, "scene, action or entry not found");
  if (status == fo4::FormLinkFieldMutationStatus::record_mismatch)
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not a scene");
  return RADICLE_STATUS_OK;
}

radicle_status radicle_plugin_set_scene_action_start_phase_index(radicle_plugin* plugin, radicle_form_key key,
                                                                 size_t action, size_t index, uint8_t has_value,
                                                                 uint32_t value) {
  clear_error();
  const auto form_key = to_form_key(key);
  if (!plugin || !form_key || has_value > 1 || (has_value && value > 65535)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid scene or phase index");
  }
  return catch_scene_errors("unknown exception while setting Start Scene phase index", [&] {
    const auto phase = has_value ? std::optional<std::uint16_t>{static_cast<std::uint16_t>(value)} : std::nullopt;
    return scene_phase_status(fo4::set_scene_action_start_phase_index(plugin->value, *form_key, action, index, phase));
  });
}

radicle_status radicle_plugin_set_scene_action_start_phase_name(radicle_plugin* plugin, radicle_form_key key,
                                                                size_t action, size_t index, const char* value) {
  clear_error();
  const auto form_key = to_form_key(key);
  if (!plugin || !form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and scene are required");
  return catch_scene_errors("unknown exception while setting Start Scene phase name", [&] {
    std::optional<std::string> stored;
    if (value) {
      stored = fo4::text::utf8_to_windows1252(value);
      if (!stored) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "phase name is not representable in Windows-1252");
    }
    const std::optional<std::string_view> phase = stored ? std::optional<std::string_view>{*stored} : std::nullopt;
    return scene_phase_status(fo4::set_scene_action_start_phase_name(plugin->value, *form_key, action, index, phase));
  });
}

static radicle_status scene_start_edit(radicle_plugin* plugin, radicle_form_key key, size_t action, size_t index,
                                       const radicle_form_key* target, int operation) {
  clear_error();
  const auto form_key = to_form_key(key);
  const auto target_key = target ? to_form_key(*target) : std::optional<fo4::FormKey>{};
  if (!plugin || !form_key || (operation != 2 && !target_key)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, scene and valid target are required");
  }
  return catch_scene_errors("unknown exception while editing Start Scene action", [&] {
    fo4::FormLinkFieldMutationStatus status;
    if (operation == 0) status = fo4::insert_scene_action_start_scene(plugin->value, *form_key, action, index, *target_key);
    else if (operation == 1) status = fo4::set_scene_action_start_scene(plugin->value, *form_key, action, index, *target_key);
    else status = fo4::remove_scene_action_start_scene(plugin->value, *form_key, action, index);
    return scene_phase_status(status);
  });
}

radicle_status radicle_plugin_insert_scene_action_start_scene(radicle_plugin* plugin, radicle_form_key key,
                                                              size_t action, size_t index, const radicle_form_key* target) {
  return scene_start_edit(plugin, key, action, index, target, 0);
}
radicle_status radicle_plugin_set_scene_action_start_scene(radicle_plugin* plugin, radicle_form_key key,
                                                           size_t action, size_t index, const radicle_form_key* target) {
  return scene_start_edit(plugin, key, action, index, target, 1);
}
radicle_status radicle_plugin_remove_scene_action_start_scene(radicle_plugin* plugin, radicle_form_key key,
                                                              size_t action, size_t index) {
  return scene_start_edit(plugin, key, action, index, nullptr, 2);
}

radicle_status radicle_plugin_set_scene_action_headtracking(radicle_plugin* plugin, radicle_form_key key,
                                                           size_t index, const int32_t* aliases, size_t count) {
  clear_error();
  const auto form_key = to_form_key(key);
  if (plugin == nullptr || !form_key || (count != 0 && aliases == nullptr) || count > UINT32_MAX / 4) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key and alias buffer are required");
  }
  return guarded("unknown exception while setting scene headtracking", [&] {
    try {
      std::vector<std::int32_t> values;
      if (count != 0) values.assign(aliases, aliases + count);
      switch (fo4::set_scene_action_headtracking(plugin->value, *form_key, index, values)) {
        case fo4::FormLinkFieldMutationStatus::record_missing:
        case fo4::FormLinkFieldMutationStatus::subrecord_missing:
          return fail(RADICLE_STATUS_NOT_FOUND, "scene or supported action not found");
        case fo4::FormLinkFieldMutationStatus::record_mismatch:
          return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not a scene");
        default: return RADICLE_STATUS_OK;
      }
    } catch (const fo4::schema::ScalarError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::schema::FormLinkFieldError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

radicle_status radicle_plugin_scene_group_count(const radicle_plugin* plugin,
                                                radicle_form_key key,
                                                radicle_scene_part part,
                                                size_t* out_count) {
  clear_error();
  const auto form_key = to_form_key(key);
  const auto scene_part = to_scene_part(part);
  if (plugin == nullptr || !form_key || out_count == nullptr || !scene_part) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, a valid record key, a scene part and out_count are required");
  }
  *out_count = 0;
  return guarded("unknown exception while counting scene groups", [&] {
    try {
      const auto count = fo4::scene_group_count(plugin->value, *form_key, *scene_part);
      if (!count) return fail(RADICLE_STATUS_NOT_FOUND, "plugin has no such record");
      *out_count = *count;
      return RADICLE_STATUS_OK;
    } catch (const fo4::schema::ScalarError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

radicle_status radicle_plugin_insert_scene_phase(radicle_plugin* plugin, radicle_form_key key, size_t index,
                                                 const char* name) {
  return scene_named_edit(plugin, key, name, "plugin, a valid record key and a phase name are required",
                          "phase name is not representable in Windows-1252",
                          "unknown exception while inserting a scene phase",
                          [&](auto& p, const auto& fk, const auto& s) {
                            return map_scene_group(fo4::insert_scene_phase(p, fk, index, s),
                                                   "scene has fewer phases than the requested index");
                          });
}

radicle_status radicle_plugin_remove_scene_phase(radicle_plugin* plugin, radicle_form_key key, size_t index) {
  return scene_group_edit(plugin, key, "unknown exception while removing a scene phase",
                          "scene has no phase at that index", [&](auto& p, const auto& fk) {
                            return fo4::remove_scene_phase(p, fk, index);
                          });
}

radicle_status radicle_plugin_set_scene_phase_name(radicle_plugin* plugin, radicle_form_key key, size_t index,
                                                   const char* name) {
  return scene_named_edit(plugin, key, name, "plugin, a valid record key and a phase name are required",
                          "phase name is not representable in Windows-1252",
                          "unknown exception while setting a scene phase name",
                          [&](auto& p, const auto& fk, const auto& s) {
                            return map_scene_scalar(fo4::set_scene_phase_name(p, fk, index, s),
                                                    "scene has no phase at that index or the phase has no name");
                          });
}

radicle_status radicle_plugin_insert_scene_actor(radicle_plugin* plugin, radicle_form_key key, size_t index) {
  return scene_group_edit(plugin, key, "unknown exception while inserting a scene actor",
                          "scene has fewer actors than the requested index", [&](auto& p, const auto& fk) {
                            return fo4::insert_scene_actor(p, fk, index);
                          });
}

radicle_status radicle_plugin_remove_scene_actor(radicle_plugin* plugin, radicle_form_key key, size_t index) {
  return scene_group_edit(plugin, key, "unknown exception while removing a scene actor",
                          "scene has no actor at that index", [&](auto& p, const auto& fk) {
                            return fo4::remove_scene_actor(p, fk, index);
                          });
}

radicle_status radicle_plugin_insert_scene_action(radicle_plugin* plugin, radicle_form_key key, size_t index,
                                                  uint16_t type) {
  return scene_group_edit(plugin, key, "unknown exception while inserting a scene action",
                          "scene has fewer actions than the requested index", [&](auto& p, const auto& fk) {
                            return fo4::insert_scene_action(p, fk, index, type);
                          });
}

radicle_status radicle_plugin_remove_scene_action(radicle_plugin* plugin, radicle_form_key key, size_t index) {
  return scene_group_edit(plugin, key, "unknown exception while removing a scene action",
                          "scene has no action at that index", [&](auto& p, const auto& fk) {
                            return fo4::remove_scene_action(p, fk, index);
                          });
}

radicle_status radicle_plugin_set_scene_action_name(radicle_plugin* plugin, radicle_form_key key, size_t index,
                                                    const char* name) {
  return scene_named_edit(plugin, key, name, "plugin, a valid record key and an action name are required",
                          "action name is not representable in Windows-1252",
                          "unknown exception while setting a scene action name",
                          [&](auto& p, const auto& fk, const auto& s) {
                            return map_scene_scalar(fo4::set_scene_action_name(p, fk, index, s),
                                                    "scene has no action at that index");
                          });
}


}
