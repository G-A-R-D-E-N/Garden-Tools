#include "fo4/c_api_quest.h"
#include "fo4/c_api_spawn.h"

#include "c_api_forms_internal.hpp"

#include "fo4/core/signature.hpp"
#include "fo4/quest/runtime.hpp"
#include "fo4/forms/spawn_rules.hpp"

#include <map>

// --- c_api_quest.cpp ---
namespace {

using namespace radicle_c_detail;

bool parse_form_key(const char* text, fo4::FormKey& key, radicle_status& status) {
  try {
    key = fo4::FormKey::parse(text);
    return true;
  } catch (const std::bad_alloc& error) {
    status = fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const std::exception& error) {
    status = fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (...) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "form_key is not a form key");
  }
  return false;
}

const char* copy_text(const char* text, size_t size) {
  if (!text) return nullptr;
  auto* copy = static_cast<char*>(std::malloc(size + 1));
  if (!copy) return nullptr;
  std::memcpy(copy, text, size);
  copy[size] = '\0';
  return copy;
}

const char* copy_c_string(const char* text) {
  if (!text) return nullptr;
  return copy_text(text, std::strlen(text));
}

struct ElementStore {
  fo4::PluginFormIdContext context;
  std::deque<std::string> plugins;
  std::deque<std::string> names;
  std::vector<std::vector<radicle_script_element>> arrays;
  std::vector<std::vector<radicle_script_struct_member>> members;
  std::vector<std::vector<radicle_script_struct>> structs;
};

const char* utf8_name(std::string_view name, ElementStore& store) {
  store.names.push_back(fo4::text::windows1252_to_utf8(name));
  return store.names.back().c_str();
}

void free_elements(radicle_script_element* elements, size_t count) {
  if (!elements) return;
  for (size_t index = 0; index < count; ++index) {
    std::free(const_cast<char*>(elements[index].object.plugin));
    std::free(const_cast<char*>(elements[index].text));
  }
  std::free(elements);
}

void free_members(radicle_script_struct_member* members, size_t count) {
  if (!members) return;
  for (size_t index = 0; index < count; ++index) {
    std::free(const_cast<char*>(members[index].name));
    std::free(const_cast<char*>(members[index].value.object.plugin));
    std::free(const_cast<char*>(members[index].value.text));
  }
  std::free(members);
}

void free_structs(radicle_script_struct* structs, size_t count) {
  if (!structs) return;
  for (size_t index = 0; index < count; ++index) {
    free_members(const_cast<radicle_script_struct_member*>(structs[index].members),
                 structs[index].member_count);
  }
  std::free(structs);
}

void free_owned(radicle_quest_property& property) {
  std::free(const_cast<char*>(property.script));
  std::free(const_cast<char*>(property.name));
  std::free(const_cast<char*>(property.text));
  free_elements(const_cast<radicle_script_element*>(property.elements), property.element_value_count);
  free_structs(const_cast<radicle_script_struct*>(property.structs), property.struct_count);
  property.script = nullptr;
  property.name = nullptr;
  property.text = nullptr;
  property.text_size = 0;
  property.elements = nullptr;
  property.element_value_count = 0;
  property.structs = nullptr;
  property.struct_count = 0;
}

radicle_form_key element_form_key(fo4::RawFormId raw, ElementStore& store) {
  const auto key = fo4::resolve_plugin_link(raw, store.context);
  if (key.owner().empty()) return {nullptr, 0};
  store.plugins.emplace_back(key.owner().filename());
  return {store.plugins.back().c_str(), key.local().value()};
}

void append_elements(radicle_quest_property& value,
                     const fo4::VmadProperty& property,
                     ElementStore& store) {
  std::vector<radicle_script_element> elements;
  if (property.object_elements) {
    for (const auto& element : *property.object_elements) {
      radicle_script_element out{};
      out.object = element_form_key(element.object, store);
      out.alias = element.alias;
      elements.push_back(out);
    }
  } else if (property.text_elements) {
    for (const auto& text : *property.text_elements) {
      radicle_script_element out{};
      out.text = text.c_str();
      elements.push_back(out);
    }
  } else if (property.integer_elements) {
    for (const auto integer : *property.integer_elements) {
      radicle_script_element out{};
      out.integer = integer;
      elements.push_back(out);
    }
  } else if (property.real_elements) {
    for (const auto real : *property.real_elements) {
      radicle_script_element out{};
      out.real = real;
      elements.push_back(out);
    }
  } else if (property.boolean_elements) {
    for (const auto boolean : *property.boolean_elements) {
      radicle_script_element out{};
      out.boolean = boolean ? 1 : 0;
      elements.push_back(out);
    }
  } else {
    return;
  }
  auto& array = store.arrays.emplace_back(std::move(elements));
  value.has_elements = 1;
  value.elements = array.empty() ? nullptr : array.data();
  value.element_value_count = array.size();
}

void append_structs(radicle_quest_property& value,
                    const fo4::VmadProperty& property,
                    ElementStore& store) {
  if (!property.struct_elements) return;
  std::vector<radicle_script_struct> structs;
  for (const auto& structure : *property.struct_elements) {
    auto& members = store.members.emplace_back();
    for (const auto& member : structure.members) {
      radicle_script_struct_member out{};
      out.name = utf8_name(member.name, store);
      out.type = member.type;
      out.flags = member.flags;
      if (member.object) {
        out.value.object = element_form_key(member.object->object, store);
        out.value.alias = member.object->alias;
      }
      if (member.text) out.value.text = member.text->c_str();
      if (member.integer) out.value.integer = *member.integer;
      if (member.real) out.value.real = *member.real;
      if (member.boolean) out.value.boolean = *member.boolean ? 1 : 0;
      members.push_back(out);
    }
    structs.push_back({members.data(), members.size()});
  }
  auto& array = store.structs.emplace_back(std::move(structs));
  value.has_structs = 1;
  value.structs = array.empty() ? nullptr : array.data();
  value.struct_count = array.size();
}

void append_properties(std::vector<radicle_quest_property>& out,
                       const std::vector<fo4::VmadProperty>& properties,
                       radicle_quest_property_owner owner,
                       std::int32_t alias,
                       const std::string& script,
                       ElementStore& store) {
  for (const auto& property : properties) {
    radicle_quest_property value{};
    value.owner = owner;
    value.alias = alias;
    value.script = utf8_name(script, store);
    value.name = utf8_name(property.name, store);
    value.type = property.type;
    value.flags = property.flags;
    if (property.integer) {
      value.has_integer = 1;
      value.integer = *property.integer;
    }
    if (property.real) {
      value.has_real = 1;
      value.real = *property.real;
    }
    if (property.boolean) {
      value.has_boolean = 1;
      value.boolean = *property.boolean ? 1 : 0;
    }
    if (property.text) {
      value.text = property.text->c_str();
      value.text_size = property.text->size();
    }
    if (property.object) {
      value.has_object = 1;
      value.object_form_id = property.object->value();
    }
    if (property.alias) {
      value.has_property_alias = 1;
      value.property_alias = *property.alias;
    }
    if (property.element_count) {
      value.has_element_count = 1;
      value.element_count = *property.element_count;
    }
    append_elements(value, property, store);
    append_structs(value, property, store);
    out.push_back(value);
  }
}

radicle_script_element* copy_elements(const radicle_script_element* source, size_t count) {
  if (count == 0) return nullptr;
  auto* copy = static_cast<radicle_script_element*>(
      std::calloc(count, sizeof(radicle_script_element)));
  if (!copy) return nullptr;
  for (size_t index = 0; index < count; ++index) {
    copy[index] = source[index];
    copy[index].object.plugin = copy_c_string(source[index].object.plugin);
    copy[index].text = copy_c_string(source[index].text);
    if ((source[index].object.plugin && !copy[index].object.plugin) ||
        (source[index].text && !copy[index].text)) {
      free_elements(copy, count);
      return nullptr;
    }
  }
  return copy;
}

radicle_script_struct_member* copy_members(const radicle_script_struct_member* source, size_t count) {
  if (count == 0) return nullptr;
  auto* copy = static_cast<radicle_script_struct_member*>(
      std::calloc(count, sizeof(radicle_script_struct_member)));
  if (!copy) return nullptr;
  for (size_t index = 0; index < count; ++index) {
    copy[index] = source[index];
    copy[index].name = copy_c_string(source[index].name);
    copy[index].value.object.plugin = copy_c_string(source[index].value.object.plugin);
    copy[index].value.text = copy_c_string(source[index].value.text);
    if ((source[index].name && !copy[index].name) ||
        (source[index].value.object.plugin && !copy[index].value.object.plugin) ||
        (source[index].value.text && !copy[index].value.text)) {
      free_members(copy, count);
      return nullptr;
    }
  }
  return copy;
}

radicle_script_struct* copy_structs(const radicle_script_struct* source, size_t count) {
  if (count == 0) return nullptr;
  auto* copy = static_cast<radicle_script_struct*>(
      std::calloc(count, sizeof(radicle_script_struct)));
  if (!copy) return nullptr;
  for (size_t index = 0; index < count; ++index) {
    copy[index] = source[index];
    copy[index].members = copy_members(source[index].members, source[index].member_count);
    if (source[index].member_count && !copy[index].members) {
      free_structs(copy, count);
      return nullptr;
    }
  }
  return copy;
}

radicle_status copy_properties(const std::vector<radicle_quest_property>& values,
                               radicle_quest_property** out_properties,
                               size_t* out_count) {
  radicle_c_detail::zero_outs(out_properties, out_count);
  if (values.empty()) return RADICLE_STATUS_OK;

  auto* result = static_cast<radicle_quest_property*>(
      std::calloc(values.size(), sizeof(radicle_quest_property)));
  if (!result) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate quest property array");

  for (size_t i = 0; i < values.size(); ++i) {
    result[i] = values[i];
    result[i].script = copy_c_string(values[i].script);
    result[i].name = copy_c_string(values[i].name);
    result[i].text = copy_text(values[i].text, values[i].text_size);
    result[i].elements = copy_elements(values[i].elements, values[i].element_value_count);
    result[i].structs = copy_structs(values[i].structs, values[i].struct_count);
    const bool failed = (values[i].script && !result[i].script) ||
                        (values[i].name && !result[i].name) ||
                        (values[i].text && !result[i].text) ||
                        (values[i].element_value_count && !result[i].elements) ||
                        (values[i].struct_count && !result[i].structs);
    if (failed) {
      free_owned(result[i]);
      radicle_free_quest_properties(result, i);
      return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate quest property string");
    }
  }

  *out_properties = result;
  *out_count = values.size();
  return RADICLE_STATUS_OK;
}

template <typename Fn>
radicle_status guard_quest(const char* what, Fn&& fn) {
  try {
    return fn();
  } catch (const std::invalid_argument& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_INTERNAL_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, what);
  }
}

template <typename Out, typename Fn>
radicle_status quest_plugin_op(const radicle_plugin* plugin, const char* form_key, Out** out,
                               size_t* out_count, const char* req_msg, Fn&& fn) {
  clear_error();
  if (!plugin || !form_key || !out || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, req_msg);
  zero_outs(out, out_count);
  fo4::FormKey key;
  radicle_status status = RADICLE_STATUS_OK;
  if (!parse_form_key(form_key, key, status)) return status;
  return fn(plugin->value, key, out, out_count, nullptr);
}

template <typename Out, typename Fn>
radicle_status quest_env_op(const radicle_env* env, radicle_form_key key, Out** out, size_t* out_count,
                            const char* req_msg, const char* what, Fn&& fn) {
  clear_error();
  zero_outs(out, out_count);
  if (!env || !out || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, req_msg);
  return radicle_c_env_detail::guarded(what, [&] {
    const auto form_key = radicle_c_env_detail::to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    const auto* ref = env->value.winner(*form_key);
    if (!ref) return fail(RADICLE_STATUS_NOT_FOUND, "record is not in the load order");
    if (ref->record->header.signature != fo4::sig_qust) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "winning record is not a QUST");
    }
    return fn(env->value.plugin(ref->plugin), ref->record->form_key, out, out_count,
              &env->record_index(ref->plugin));
  });
}

template <typename Out, typename Fn>
radicle_status quest_record_op(const radicle_env* env, const radicle_record* record, Out** out, size_t* out_count,
                               const char* req_msg, const char* what, Fn&& fn) {
  clear_error();
  zero_outs(out, out_count);
  if (!env || !record || !out || !out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, req_msg);
  return radicle_c_env_detail::guarded(what, [&] {
    const auto* ref = radicle_c_env_detail::to_ref(record);
    if (!radicle_c_env_detail::belongs_to_env(env, ref)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record does not belong to this environment");
    }
    if (ref->record->header.signature != fo4::sig_qust) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not a QUST");
    }
    return fn(env->value.plugin(ref->plugin), ref->record->form_key, out, out_count,
              &env->record_index(ref->plugin));
  });
}

}

static radicle_status runtime_rows(const fo4::Plugin& plugin, const fo4::FormKey& key, char*** out_rows,
                                   size_t* out_count, const fo4::RecordIndex* records = nullptr) {
  return guard_quest("unknown exception while decoding quest runtime data", [&] {
    const auto data =
        records ? fo4::quest::quest_runtime_data(*records, key) : fo4::quest::quest_runtime_data(plugin, key);

    std::vector<std::string> rows;
    rows.push_back("quest\t" + key.to_string() + "\t" + (data.start_game_enabled ? "1" : "0"));
    for (const auto& script : data.scripts) {
      rows.push_back("script\t" + fo4::text::windows1252_to_utf8(script.name));
    }
    if (!data.fragment_script.empty()) {
      rows.push_back("fragment-script\t" + fo4::text::windows1252_to_utf8(data.fragment_script));
    }
    for (const auto& fragment : data.fragments) {
      rows.push_back("fragment\t" + std::to_string(fragment.stage) + "\t" +
                     std::to_string(fragment.stage_index) + "\t" +
                     fo4::text::windows1252_to_utf8(fragment.script) + "\t" +
                     fragment.function);
    }
    for (const auto& alias : data.alias_scripts) {
      rows.push_back("alias\t" + std::to_string(alias.alias_id));
      for (const auto& script : alias.scripts) {
        rows.push_back("alias-script\t" + std::to_string(alias.alias_id) + "\t" +
                       fo4::text::windows1252_to_utf8(script.name));
      }
    }
    for (const auto& reason : data.unsupported) {
      rows.push_back("unsupported\t" + reason);
    }
    return copy_strings(rows, out_rows, out_count);
  });
}

static radicle_status runtime_properties(const fo4::Plugin& plugin, const fo4::FormKey& key,
                                         radicle_quest_property** out_properties, size_t* out_count,
                                         const fo4::RecordIndex* records = nullptr) {
  return guard_quest("unknown exception while decoding quest properties", [&] {
    const auto data =
        records ? fo4::quest::quest_runtime_data(*records, key) : fo4::quest::quest_runtime_data(plugin, key);

    std::vector<radicle_quest_property> properties;
    ElementStore store{fo4::plugin_form_id_context(plugin), {}, {}, {}, {}, {}};
    const std::string no_script;
    for (const auto& script : data.scripts) {
      append_properties(properties, script.properties, RADICLE_QUEST_PROPERTY_SCRIPT, -1,
                        script.name, store);
    }
    append_properties(properties, data.fragment_properties, RADICLE_QUEST_PROPERTY_FRAGMENT, -1,
                      no_script, store);
    for (const auto& alias : data.alias_scripts) {
      for (const auto& script : alias.scripts) {
        append_properties(properties, script.properties, RADICLE_QUEST_PROPERTY_ALIAS_SCRIPT,
                          alias.alias_id, script.name, store);
      }
    }
    return copy_properties(properties, out_properties, out_count);
  });
}

extern "C" {

radicle_status radicle_quest_runtime_rows(const radicle_plugin* plugin, const char* form_key, char*** out_rows,
                                          size_t* out_count) {
  return quest_plugin_op(plugin, form_key, out_rows, out_count,
                         "plugin, form_key, out_rows and out_count are required", runtime_rows);
}

radicle_status radicle_quest_runtime_properties(const radicle_plugin* plugin, const char* form_key,
                                                radicle_quest_property** out_properties, size_t* out_count) {
  return quest_plugin_op(plugin, form_key, out_properties, out_count,
                         "plugin, form_key, out_properties and out_count are required", runtime_properties);
}

radicle_status radicle_quest_runtime_rows_env(const radicle_env* env, radicle_form_key key, char*** out_rows,
                                              size_t* out_count) {
  return quest_env_op(env, key, out_rows, out_count, "env, out_rows and out_count are required",
                      "unknown exception while decoding quest runtime data", runtime_rows);
}

radicle_status radicle_quest_runtime_properties_env(const radicle_env* env, radicle_form_key key,
                                                    radicle_quest_property** out_properties, size_t* out_count) {
  return quest_env_op(env, key, out_properties, out_count, "env, out_properties and out_count are required",
                      "unknown exception while decoding quest properties", runtime_properties);
}

radicle_status radicle_quest_runtime_rows_record(const radicle_env* env, const radicle_record* record,
                                                 char*** out_rows, size_t* out_count) {
  return quest_record_op(env, record, out_rows, out_count, "env, record, out_rows and out_count are required",
                         "unknown exception while decoding quest runtime data", runtime_rows);
}

radicle_status radicle_quest_runtime_properties_record(const radicle_env* env, const radicle_record* record,
                                                       radicle_quest_property** out_properties, size_t* out_count) {
  return quest_record_op(env, record, out_properties, out_count,
                         "env, record, out_properties and out_count are required",
                         "unknown exception while decoding quest properties", runtime_properties);
}

void radicle_free_quest_properties(radicle_quest_property* properties, size_t count) {
  radicle_c_detail::clear_error();
  if (!properties) return;
  for (size_t i = 0; i < count; ++i) {
    free_owned(properties[i]);
  }
  std::free(properties);
}

}

// --- c_api_spawn.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using namespace radicle_c_forms_detail;

// Constraint: only use-all (0x04) and calculate-for-each (0x02) may be overridden.
constexpr std::uint32_t k_flags_override_allowed = 0x06u;
// Constraint: the engine clamps a leveled spawn count at 0x7FFF.
constexpr std::uint32_t k_max_pick_count = 0x7FFFu;

struct LeveledPickHolder {
  radicle_leveled_pick_result view{};
  std::vector<radicle_form_key> entries;
};

struct LeveledCountHolder {
  radicle_leveled_pick_count_result view{};
  std::vector<radicle_form_key> entries;
  std::vector<uint16_t> counts;
};

struct SpawnPlanHolder {
  radicle_spawn_plan view{};
  std::vector<radicle_form_key> entries;
};

// Invariant: callers pass the load-order winner only.
radicle_status require_winner_record(const radicle_env* env, const radicle_record* record, const void* out) {
  if (const auto status = require_env_record(env, record, out); status != RADICLE_STATUS_OK) return status;
  const auto& ref = *to_ref(record);
  if (env->value.winner(ref.record->form_key) != &ref) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not the load-order winner");
  return RADICLE_STATUS_OK;
}

radicle_status to_override_map(const radicle_ref_state_override* overrides,
                               size_t count,
                               std::map<fo4::FormKey, bool>& out) {
  if (count == 0) return RADICLE_STATUS_OK;
  if (overrides == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "overrides are required when override_count is set");
  for (size_t i = 0; i < count; ++i) {
    const auto& item = overrides[i];
    if (item.enabled > 1) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "override enabled must be 0 or 1");
    const auto key = to_form_key(item.ref);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid override ref is required");
    if (!out.emplace(*key, item.enabled != 0).second) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "an override ref appears twice");
  }
  return RADICLE_STATUS_OK;
}

fo4::forms::EnableOverrideLookup override_lookup(const std::map<fo4::FormKey, bool>& overrides) {
  return [&overrides](const fo4::FormKey& key) -> std::optional<bool> {
    const auto found = overrides.find(key);
    if (found == overrides.end()) return std::nullopt;
    return found->second;
  };
}

radicle_enable_verdict to_c_verdict(const radicle_env& env, const fo4::forms::EnableVerdict& verdict) {
  radicle_enable_verdict out{};
  out.enabled = static_cast<uint8_t>(verdict.enabled ? 1 : 0);
  out.stop = static_cast<uint8_t>(verdict.stop);
  out.chain_length = static_cast<uint32_t>(verdict.chain_length);
  out.deciding = to_c_key(env, verdict.deciding);
  return out;
}

}  // namespace

extern "C" {

radicle_status radicle_leveled_pick(const radicle_env* env, radicle_form_key list, uint32_t level, uint64_t seed,
                                    uint32_t flags_override_mask, radicle_leveled_pick_result** out_pick) {
  clear_error();
  if (!all_present(env, out_pick)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_pick are required");
  *out_pick = nullptr;
  if (level == 0 || level > 0xFFFFu) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "level must be between 1 and 65535");
  if ((flags_override_mask & ~k_flags_override_allowed) != 0) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "flags_override_mask may set only 0x02 and 0x04");
  }
  const auto key = to_form_key(list);
  if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid list key is required");
  return guarded("unknown exception while picking a leveled entry", [&] {
    const auto pick = fo4::forms::pick_leveled(env->value, *key, static_cast<std::uint16_t>(level), seed, nullptr,
                                               static_cast<std::uint8_t>(flags_override_mask));
    auto h = std::make_unique<LeveledPickHolder>();
    for (const auto& entry : pick.entries) h->entries.push_back(to_c_key(*env, entry));
    h->view.entries = data_or_null(h->entries);
    h->view.entry_count = h->entries.size();
    h->view.reason = static_cast<uint8_t>(pick.reason);
    h->view.depth_used = static_cast<uint32_t>(pick.depth_used);
    return finish_holder(std::move(h), out_pick);
  });
}

void radicle_leveled_pick_result_free(radicle_leveled_pick_result* pick) {
  free_holder<LeveledPickHolder>(pick);
}

radicle_status radicle_leveled_pick_count(const radicle_env* env, radicle_form_key list, uint32_t level, uint64_t seed,
                                          uint32_t flags_override_mask, uint32_t count,
                                          radicle_leveled_pick_count_result** out_pick) {
  clear_error();
  if (!all_present(env, out_pick)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_pick are required");
  *out_pick = nullptr;
  if (level == 0 || level > 0xFFFFu) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "level must be between 1 and 65535");
  if (count == 0 || count > k_max_pick_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "count must be between 1 and 32767");
  if ((flags_override_mask & ~k_flags_override_allowed) != 0) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "flags_override_mask may set only 0x02 and 0x04");
  }
  const auto key = to_form_key(list);
  if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid list key is required");
  return guarded("unknown exception while picking leveled entries", [&] {
    const auto pick = fo4::forms::pick_leveled_counted(env->value, *key, static_cast<std::uint16_t>(level), seed, count,
                                                       nullptr, static_cast<std::uint8_t>(flags_override_mask));
    auto h = std::make_unique<LeveledCountHolder>();
    for (const auto& entry : pick.entries) h->entries.push_back(to_c_key(*env, entry));
    h->view.entries = data_or_null(h->entries);
    h->view.entry_count = h->entries.size();
    h->view.reason = static_cast<uint8_t>(pick.reason);
    h->view.depth_used = static_cast<uint32_t>(pick.depth_used);
    h->view.rolls = pick.rolls;
    h->view.multiplier = pick.multiplier;
    h->counts = pick.counts;
    h->view.entry_counts = data_or_null(h->counts);
    return finish_holder(std::move(h), out_pick);
  });
}

void radicle_leveled_pick_count_result_free(radicle_leveled_pick_count_result* pick) {
  free_holder<LeveledCountHolder>(pick);
}

radicle_status radicle_ref_enable_state(const radicle_env* env,  const radicle_record* ref, 
    const radicle_ref_state_override* overrides,  size_t override_count,  radicle_enable_verdict* out_verdict) {
  clear_error();
  if (!radicle_c_detail::all_present(env, ref, out_verdict))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, ref and out_verdict are required");
  if (const auto status = require_winner_record(env, ref, out_verdict); status != RADICLE_STATUS_OK) return status;
  const auto& record = *to_ref(ref);
  if (!fo4::env::is_placed_reference_signature(record.record->header.signature)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not a placed reference");
  }
  std::map<fo4::FormKey, bool> state;
  if (const auto status = to_override_map(overrides, override_count, state); status != RADICLE_STATUS_OK) {
    return status;
  }
  return guarded("unknown exception while evaluating the enable state", [&] {
    const auto start = fo4::forms::enable_link_of(env->value, record.record->form_key);
    if (!start) return fail(RADICLE_STATUS_PARSE_ERROR, "placed reference is malformed");
    const auto lookup = [&env](const fo4::FormKey& key) { return fo4::forms::enable_link_of(env->value, key); };
    const auto verdict = fo4::forms::evaluate_enable_state(record.record->form_key, *start, lookup,
                                                           override_lookup(state));
    *out_verdict = to_c_verdict(*env, verdict);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_placed_actor_spawn_decode(const radicle_env* env,  const radicle_record* placed, 
    uint32_t player_level,  uint64_t seed,  const radicle_ref_state_override* overrides,  size_t override_count, 
    radicle_actor_spawn* out_spawn) {
  clear_error();
  if (!radicle_c_detail::all_present(env, placed, out_spawn))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, placed and out_spawn are required");
  if (player_level == 0 || player_level > 0xFFFFu) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "player_level must be between 1 and 65535");
  if (const auto status = require_winner_record(env, placed, out_spawn); status != RADICLE_STATUS_OK) return status;
  const auto& record = *to_ref(placed);
  if (!fo4::env::is_placed_reference_signature(record.record->header.signature)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not a placed reference");
  }
  std::map<fo4::FormKey, bool> state;
  if (const auto status = to_override_map(overrides, override_count, state); status != RADICLE_STATUS_OK) {
    return status;
  }
  *out_spawn = radicle_actor_spawn{};
  return guarded("unknown exception while decoding the placed actor spawn", [&] {
    const auto data = fo4::forms::decode_placed_actor_spawn(env->value, record, static_cast<std::uint16_t>(player_level),
                                                            seed, override_lookup(state));
    out_spawn->has_base = static_cast<uint8_t>(data.base ? 1 : 0);
    out_spawn->base = to_c_key(*env, data.base);
    out_spawn->base_kind = static_cast<uint8_t>(data.base_kind);
    out_spawn->actor_reference = static_cast<uint8_t>(data.actor_reference ? 1 : 0);
    out_spawn->persistent = static_cast<uint8_t>(data.persistent ? 1 : 0);
    out_spawn->initially_disabled = static_cast<uint8_t>(data.initially_disabled ? 1 : 0);
    if (data.count) {
      out_spawn->has_count = 1;
      out_spawn->count = *data.count;
    }
    if (data.level_modifier) {
      out_spawn->has_level_modifier = 1;
      out_spawn->level_modifier = *data.level_modifier;
    }
    out_spawn->has_encounter_zone = static_cast<uint8_t>(data.encounter_zone ? 1 : 0);
    out_spawn->encounter_zone = to_c_key(*env, data.encounter_zone);
    out_spawn->enable = to_c_verdict(*env, data.enable);
    out_spawn->has_resolved_base = static_cast<uint8_t>(data.resolved_base ? 1 : 0);
    out_spawn->resolved_base = to_c_key(*env, data.resolved_base);
    if (data.encounter_zone_min_level) {
      out_spawn->has_zone_min_level = 1;
      out_spawn->zone_min_level = *data.encounter_zone_min_level;
    }
    // Constraint: the XLCM level rule is UNVERIFIED, so these stay zero.
    out_spawn->level_rule_verified = 0;
    out_spawn->resolved_level = 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_script_spawn_plan(const radicle_env* env,  radicle_form_key base,  uint32_t level, 
    uint64_t seed,  int32_t has_level_modifier,  int32_t level_modifier,  radicle_spawn_plan** out_plan) {
  clear_error();
  if (!radicle_c_detail::all_present(env, out_plan)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_plan are required");
  *out_plan = nullptr;
  if (level == 0 || level > 0xFFFFu) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "level must be between 1 and 65535");
  if (has_level_modifier != 0 && has_level_modifier != 1) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "has_level_modifier must be 0 or 1");
  const auto key = to_form_key(base);
  if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid base key is required");
  return guarded("unknown exception while planning a script spawn", [&] {
    std::optional<std::int32_t> modifier;
    if (has_level_modifier == 1) modifier = level_modifier;
    const auto plan = fo4::forms::plan_script_spawn(env->value, *key, static_cast<std::uint16_t>(level), seed,
                                                    modifier);
    auto h = std::make_unique<SpawnPlanHolder>();
    h->view.base = to_c_key(*env, plan.base);
    h->view.base_kind = static_cast<uint8_t>(plan.base_kind);
    h->view.reason = static_cast<uint8_t>(plan.reason);
    h->view.depth_used = static_cast<uint32_t>(plan.depth_used);
    for (const auto& entry : plan.entries) h->entries.push_back(to_c_key(*env, entry));
    h->view.entries = data_or_null(h->entries);
    h->view.entry_count = h->entries.size();
    h->view.has_level_modifier = modifier ? 1 : 0;
    h->view.level_modifier = modifier.value_or(0);
    return finish_holder(std::move(h), out_plan);
  });
}

void radicle_spawn_plan_free(radicle_spawn_plan* plan) {
  free_holder<SpawnPlanHolder>(plan);
}

}  // extern "C"
