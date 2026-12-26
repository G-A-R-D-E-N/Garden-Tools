#include "fo4/c_api_conditions.h"
#include "fo4/c_api_dialogue.h"
#include "fo4/c_api_quest.h"

#include "../core/c_api_env_internal.hpp"

#include "fo4/environment/gameplay_systems.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/condition_functions.hpp"

#include <array>
#include <cctype>
#include <cstring>
#include <deque>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

constexpr std::array<const char*, 6> k_compare_symbols{"==", "!=", ">", ">=", "<", "<="};
constexpr std::size_t k_ctda_param1_slot = 12;
constexpr std::size_t k_ctda_param2_slot = 16;

bool same_name(std::string_view a, std::string_view b) {
  return a.size() == b.size() &&
         std::equal(a.begin(), a.end(), b.begin(), [](char x, char y) {
           return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
         });
}

bool quest_matches(const radicle_env& env, const fo4::env::RecordRef& ref, const fo4::FormKey& quest) {
  if (ref.record->header.flags.is_deleted()) return false;
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature != fo4::Signature::from_string("QNAM") || sub.data.size() != 4) continue;
    std::uint32_t raw = 0;
    std::memcpy(&raw, sub.data.data(), 4);
    try {
      return env.value.resolve_link(ref, fo4::RawFormId{raw}) == quest;
    } catch (const std::exception&) {
      return false;
    }
  }
  return false;
}

std::vector<const fo4::env::RecordRef*> quest_children(const radicle_env& env, const char* signature,
                                                       const fo4::FormKey& quest) {
  std::vector<const fo4::env::RecordRef*> out;
  for (const auto* ref : env.value.winners_of(fo4::Signature::from_string(signature))) {
    if (quest_matches(env, *ref, quest)) out.push_back(ref);
  }
  return out;
}

const char* param_type_name(const fo4::schema::ConditionParameterType* type) {
  return type != nullptr && type->kind != fo4::schema::ConditionParameterKind::none ? type->name.data() : nullptr;
}

std::uint32_t encode_form(const fo4::PluginFormIdContext& context, const radicle_form_key& key) {
  if (key.plugin == nullptr) return 0;
  const auto form = to_form_key(key);
  if (!form) throw std::invalid_argument("form key is not valid");
  return fo4::encode_plugin_form_id(*form, context).value();
}

const fo4::schema::ConditionRunOn* find_run_on(const char* name) {
  if (name == nullptr) return fo4::schema::condition_run_on(0);
  for (const auto& run_on : fo4::schema::condition_run_ons()) {
    if (same_name(run_on.name, name)) return &run_on;
  }
  return nullptr;
}

std::int32_t encode_param(const fo4::schema::ConditionParameterType* type, bool form_slot,
                          const radicle_condition_arg& arg, const fo4::PluginFormIdContext& context,
                          std::deque<std::string>& texts, const char*& text) {
  text = nullptr;
  if (type == nullptr) return 0;
  switch (type->kind) {
    case fo4::schema::ConditionParameterKind::none:
      return 0;
    case fo4::schema::ConditionParameterKind::form_link:
      return form_slot ? static_cast<std::int32_t>(encode_form(context, arg.form)) : arg.integer;
    case fo4::schema::ConditionParameterKind::float_value: {
      const auto value = static_cast<float>(arg.number);
      std::int32_t bits = 0;
      std::memcpy(&bits, &value, sizeof(bits));
      return bits;
    }
    case fo4::schema::ConditionParameterKind::string:
      if (arg.text != nullptr) {
        texts.emplace_back(arg.text);
        text = texts.back().c_str();
      }
      return 0;
    default:
      if (form_slot && arg.form.plugin != nullptr) return static_cast<std::int32_t>(encode_form(context, arg.form));
      return arg.integer;
  }
}

radicle_condition encode_spec(const radicle_condition_spec& spec, const fo4::PluginFormIdContext& context,
                              std::deque<std::string>& texts) {
  if (spec.function == nullptr) throw std::invalid_argument("condition function name is required");
  const auto* function = fo4::schema::condition_function_by_name(spec.function);
  if (function == nullptr) throw std::invalid_argument("unknown condition function");
  std::uint8_t compare = 0;
  if (spec.compare != nullptr) {
    const auto found = std::find_if(k_compare_symbols.begin(), k_compare_symbols.end(),
                                    [&](const char* symbol) { return std::strcmp(symbol, spec.compare) == 0; });
    if (found == k_compare_symbols.end()) throw std::invalid_argument("unknown condition compare operator");
    compare = static_cast<std::uint8_t>(found - k_compare_symbols.begin());
  }
  const auto* run_on = find_run_on(spec.run_on);
  if (run_on == nullptr) throw std::invalid_argument("unknown condition run-on name");

  std::uint8_t flags = 0;
  if (spec.or_next != 0) flags |= fo4::k_ctda_flag_or;
  if (spec.uses_aliases != 0) flags |= fo4::k_ctda_flag_aliases;
  if (spec.use_global != 0) flags |= fo4::k_ctda_flag_use_global;
  if (spec.pack_data != 0) flags |= fo4::k_ctda_flag_pack_data;
  if (spec.swap_subject_target != 0) flags |= fo4::k_ctda_flag_swap;

  radicle_condition row{};
  row.flags_byte = static_cast<std::uint8_t>((compare << 5) | flags);
  row.function = function->index;
  row.unknown3 = -1;
  row.run_on = run_on->value;
  row.reference = run_on->reference_form_id ? encode_form(context, spec.reference) : spec.reference_index;
  if (spec.use_global != 0) {
    if (spec.global.plugin == nullptr) throw std::invalid_argument("use_global needs a global form");
    row.comparison_raw = encode_form(context, spec.global);
  } else {
    const auto value = static_cast<float>(spec.value);
    std::memcpy(&row.comparison_raw, &value, sizeof(value));
  }

  fo4::CtdaCondition shape;
  shape.flags_byte = row.flags_byte;
  shape.function = row.function;
  shape.run_on = row.run_on;
  shape.param1 = spec.param1.integer;
  fo4::Subrecord subrecord;
  subrecord.signature = fo4::sig_ctda;
  subrecord.data = fo4::serialize_ctda_condition(shape);
  const auto offsets = fo4::ctda_formid_offsets(subrecord);
  const auto is_form_slot = [&](std::size_t slot) {
    return std::find(offsets.begin(), offsets.end(), slot) != offsets.end();
  };
  row.param1 = encode_param(function->parameters[0], is_form_slot(k_ctda_param1_slot), spec.param1, context, texts,
                            row.parameter1_string);
  row.param2 = encode_param(function->parameters[1], is_form_slot(k_ctda_param2_slot), spec.param2, context, texts,
                            row.parameter2_string);
  return row;
}

}  // namespace

extern "C" {

radicle_status radicle_dialogue_branch_decode(const radicle_env* env, const radicle_record* record,
                                              radicle_dialogue_branch_info* out_info) {
  return guarded(env, record, out_info, "unknown exception while decoding DLBR", [&](radicle_dialogue_branch_info& v) {
    const auto branch = fo4::env::decode_dialogue_branch(env->value, *to_ref(record));
    v.quest = to_c_key(*env, branch.quest);
    set_optional(branch.category, v.has_category, v.category);
    set_optional(branch.flags, v.has_flags, v.flags);
    v.start_topic = to_c_key(*env, branch.start_topic);
  }, "env, record and output required");
}

radicle_status radicle_scene_extras_decode(const radicle_env* env, const radicle_record* record,
                                           radicle_scene_extras* out_extras) {
  return guarded(env, record, out_extras, "unknown exception while decoding SCEN extras", [&](radicle_scene_extras& v) {
    const auto scene = fo4::env::decode_scene(env->value, *to_ref(record));
    set_optional(scene.index, v.has_index, v.index);
    v.has_notes = scene.notes ? 1 : 0;
    v.notes = stored_text(*env, scene.notes);
    set_optional(scene.camera_distance_override, v.has_camera_distance_override, v.camera_distance_override);
    set_optional(scene.dialogue_distance_override, v.has_dialogue_distance_override, v.dialogue_distance_override);
  }, "env, record and output required");
}

radicle_status radicle_env_quest_dialogue(const radicle_env* env, radicle_form_key quest,
                                          const radicle_record*** out_branches, size_t* out_branch_count,
                                          const radicle_record*** out_topics, size_t* out_topic_count) {
  clear_error();
  if (!all_present(env, out_branches, out_branch_count, out_topics, out_topic_count)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and all four outputs are required");
  }
  zero_outs(out_branches, out_branch_count, out_topics, out_topic_count);
  return guarded("unknown exception while joining quest dialogue", [&] {
    const auto key = to_form_key(quest);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    auto status = copy_records(quest_children(*env, "DLBR", *key), out_branches, out_branch_count);
    if (status != RADICLE_STATUS_OK) return status;
    status = copy_records(quest_children(*env, "DIAL", *key), out_topics, out_topic_count);
    if (status != RADICLE_STATUS_OK) {
      radicle_free_record_array(*out_branches);
      zero_outs(out_branches, out_branch_count);
    }
    return status;
  });
}

radicle_status radicle_env_version_in_plugin(const radicle_env* env, radicle_form_key key,
                                             const char* plugin_filename, const radicle_record** out_record) {
  clear_error();
  if (!all_present(env, plugin_filename, out_record)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, plugin_filename and out_record are required");
  }
  *out_record = nullptr;
  return guarded("unknown exception while resolving a plugin version", [&] {
    const auto form_key = to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    const auto index = env->value.find_plugin(plugin_filename);
    if (!index) return fail(RADICLE_STATUS_NOT_FOUND, "plugin is not in this environment");
    for (const auto& ref : env->value.versions(*form_key)) {
      if (ref.plugin != *index) continue;
      *out_record = to_handle(&ref);
      return RADICLE_STATUS_OK;
    }
    return fail(RADICLE_STATUS_NOT_FOUND, "plugin holds no version of this record");
  });
}

radicle_status radicle_env_from_plugin(const radicle_plugin* plugin, radicle_env** out_env) {
  clear_error();
  if (out_env != nullptr) *out_env = nullptr;
  if (!all_present(plugin, out_env)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and out_env are required");
  return guarded("unknown exception while building an environment from a plugin", [&] {
    std::vector<fo4::Plugin> plugins;
    plugins.push_back(plugin->value);
    auto env = std::make_unique<radicle_env>();
    env->value = fo4::env::Environment::from_plugins(std::move(plugins));
    env->record_paths();
    env->data_dirs.assign(1, plugin->data_dir);
    *out_env = env.release();
    return RADICLE_STATUS_OK;
  });
}

const char* radicle_fragment_event_name(uint8_t kind) {
  switch (kind) {
    case 1: return "OnBegin";
    case 2: return "OnEnd";
    case 4: return "OnChange";
    default: return nullptr;
  }
}

const char* radicle_scene_phase_fragment_field(uint8_t phase_flag) {
  switch (phase_flag) {
    case 1: return "startFragment";
    case 2: return "completionFragment";
    default: return nullptr;
  }
}

const char* radicle_scene_fragment_field(int32_t is_end) { return is_end != 0 ? "endFragment" : "beginFragment"; }

const char* radicle_scene_action_seconds_field(uint16_t action_type, int32_t want_max) {
  switch (action_type) {
    case 0: return want_max != 0 ? "loopingMax" : "loopingMin";
    case 6: return want_max != 0 ? "loopingMax" : nullptr;
    case 2: return want_max != 0 ? "timerMax" : "timerMin";
    default: return nullptr;
  }
}

const char* radicle_scene_action_head_tracking_field(uint16_t action_type) {
  switch (action_type) {
    case 0: return "headtracking";
    case 3:
    case 5: return "npcHeadtracking";
    default: return nullptr;
  }
}

radicle_status radicle_condition_describe(const radicle_condition* rows, size_t count,
                                          radicle_condition_description* out) {
  clear_error();
  if (count != 0 && (rows == nullptr || out == nullptr)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "rows and out are required");
  }
  return guarded("unknown exception while describing conditions", [&]() -> radicle_status {
  for (size_t i = 0; i < count; ++i) {
    const auto& row = rows[i];
    radicle_condition_description d{};
    if (const auto* function = fo4::schema::condition_function(row.function)) {
      d.function_name = function->name.data();
      d.param1_type = param_type_name(function->parameters[0]);
      d.param2_type = param_type_name(function->parameters[1]);
    }
    d.compare_operator = static_cast<uint8_t>((row.flags_byte >> 5) & 0x7u);
    d.compare_symbol = d.compare_operator < k_compare_symbols.size() ? k_compare_symbols[d.compare_operator] : nullptr;
    d.or_next = (row.flags_byte & fo4::k_ctda_flag_or) != 0;
    d.uses_aliases = (row.flags_byte & fo4::k_ctda_flag_aliases) != 0;
    d.use_global = (row.flags_byte & fo4::k_ctda_flag_use_global) != 0;
    d.pack_data = (row.flags_byte & fo4::k_ctda_flag_pack_data) != 0;
    d.swap_subject_target = (row.flags_byte & fo4::k_ctda_flag_swap) != 0;
    d.event_data = row.function == fo4::k_ctda_event_function_index;
    float comparison = 0.0f;
    std::memcpy(&comparison, &row.comparison_raw, sizeof(comparison));
    d.comparison = comparison;
    if (const auto* run_on = fo4::schema::condition_run_on(row.run_on)) d.run_on_name = run_on->name.data();
    out[i] = d;
  }
  return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_plugin_set_conditions_from_spec(radicle_plugin* plugin, radicle_form_key record,
                                                       const char* scope_path, const radicle_condition_spec* specs,
                                                       size_t count, radicle_condition_write_status* out_status) {
  clear_error();
  if (plugin == nullptr || out_status == nullptr || (specs == nullptr && count != 0)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, out_status and specs are required");
  }
  std::deque<std::string> texts;
  std::vector<radicle_condition> rows;
  const auto encoded = guarded("unknown exception while encoding conditions", [&]() -> radicle_status {
    try {
      const auto context = fo4::plugin_form_id_context(plugin->value);
      rows.reserve(count);
      for (size_t i = 0; i < count; ++i) rows.push_back(encode_spec(specs[i], context, texts));
      return RADICLE_STATUS_OK;
    } catch (const std::invalid_argument& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
  if (encoded != RADICLE_STATUS_OK) return encoded;
  return radicle_plugin_set_conditions(plugin, record, scope_path, rows.data(), rows.size(), out_status);
}

}  // extern "C"
