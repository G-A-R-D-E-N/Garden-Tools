#include "fo4/c_api_element_ops.h"

#include "../core/c_api_json_reply.hpp"
#include "c_api_element_internal.hpp"
#include "fo4/forms/furniture_markers.hpp"

#include <cmath>
#include <exception>
#include <new>
#include <utility>
#include <vector>

namespace {

using namespace radicle_c_element;
using nlohmann::json;

enum class Op : int32_t { add, remove, move, clear, reset, change_member, furniture_markers };

struct Edit {
  fo4::Plugin plugin;
  fo4::FormKey key;
  std::string name;
  std::string record_text;
  std::string path;
  std::string template_text;
  std::int64_t delta{0};
  bool changed{false};

  const fo4::Record& record() const {
    const auto* found = fo4::find_record(plugin, key);
    if (found == nullptr) refuse("RecordNotFound", "Record is not present: " + record_text);
    return *found;
  }

  std::string done(std::string message) {
    changed = true;
    return message;
  }
};

std::string add_template(Edit& edit, const TemplateTarget& target) {
  if (target.index) refuse("ElementInsertIndexUnsupported", "Object template combinations are appended; omit the index");
  const auto group = template_group(edit.record());
  std::size_t count = 0;
  try {
    auto status = fo4::record_list_size(edit.plugin, edit.key, group, count);
    if (status == fo4::FieldStatus::ok) {
      status = fo4::insert_record_list_element(edit.plugin, edit.key, group, count, nullptr);
    }
    require_template(status);
  } catch (const fo4::schema::SubrecordGroupError& error) {
    refuse_template_block(error);
  }
  return edit.done("Added ObjectTemplate " + std::to_string(count) + " in " + edit.name + ".");
}

std::string add_subrecord(Edit& edit, fo4::Signature signature) {
  const auto status = fo4::add_record_subrecord(edit.plugin, edit.key, signature);
  require_added(status);
  if (status == fo4::SubrecordAddStatus::already_present) return "Subrecord is already present.";
  return edit.done("Added " + signature.to_string() + " in " + edit.name + ".");
}

std::string add_generic(Edit& edit, std::string error) {
  const auto list = resolve_generic_list(edit.plugin, edit.key, edit.record(), edit.path, error);
  if (!list) refuse("ElementPathUnsupported", error);
  const auto at = list->index.value_or(list->count);
  if (at > list->count) refuse("ElementIndexOutOfRange", "List element index is out of range: " + list->path);
  require_field(fo4::insert_record_list_element(edit.plugin, edit.key, list->path, at, nullptr), list->path);
  return edit.done("Added an element at " + list->path + "[" + std::to_string(at) + "] in " + edit.name + ".");
}

std::string add_link(Edit& edit, const LinkList& list) {
  const bool nullable = list.nested ? list.inner.nullable : list.simple.nullable;
  if (!nullable) {
    refuse("ElementTemplateUnsupported",
           "Native generic insertion currently requires a schema-nullable FormLink list: " + list.base);
  }
  const auto count = link_count(edit.plugin, edit.key, list);
  if (!count) refuse("ElementContainerMissing", "List container is not present");
  const auto at = list.index.value_or(*count);
  const auto status = list.nested ? fo4::schema::insert_record_nested_formlink_list_null_element(
                                        edit.plugin, edit.key, list.inner, list.container, at)
                                  : fo4::schema::insert_record_formlink_list_null_element(
                                        edit.plugin, edit.key, list.simple, at);
  require_link(status, list.base);
  if (status == fo4::schema::FormLinkListMutationStatus::unchanged) {
    return "No change for " + list.base + " in " + edit.name + ".";
  }
  return edit.done("Added a FormLink at " + list.base + "[" + std::to_string(at) + "] in " + edit.name + ".");
}

std::string add_element(Edit& edit) {
  const auto& record = edit.record();
  if (const auto target = template_target(record, edit.path)) return add_template(edit, *target);
  if (const auto path = authoring_path(record, edit.path)) return add_subrecord(edit, path->signature);
  if (edit.template_text.size() == 4) return add_subrecord(edit, fo4::Signature::from_string(edit.template_text));
  std::string error;
  if (const auto list = resolve_link_list(record, edit.path, error)) return add_link(edit, *list);
  return add_generic(edit, std::move(error));
}

std::string removed_message(const Edit& edit) {
  return "Removed " + edit.path + " from " + edit.record_text + " in " + edit.name + ".";
}

std::string remove_template(Edit& edit, const TemplateTarget& target) {
  if (!target.index) refuse("ElementIndexRequired", "Removal requires a combination index");
  try {
    require_template(
        fo4::remove_record_list_element(edit.plugin, edit.key, template_group(edit.record()), *target.index));
  } catch (const fo4::schema::SubrecordGroupError& error) {
    refuse_template_block(error);
  }
  return edit.done("Removed ObjectTemplate " + std::to_string(*target.index) + " in " + edit.name + ".");
}

std::string remove_subrecord(Edit& edit, const AuthoringPath& path) {
  if (!path.occurrence) refuse("ElementIndexRequired", "Removal requires a subrecord occurrence");
  require_removed(fo4::remove_record_subrecord(edit.plugin, edit.key, path.signature, *path.occurrence));
  return edit.done("Removed " + path.signature.to_string() + " in " + edit.name + ".");
}

std::string remove_link(Edit& edit, const LinkList& list) {
  if (!list.index) refuse("ElementIndexRequired", "RemoveElement requires a list entry path");
  const auto status = list.nested ? fo4::schema::remove_record_nested_formlink_list_element(
                                        edit.plugin, edit.key, list.inner, list.container, *list.index)
                                  : fo4::schema::remove_record_formlink_list_element(
                                        edit.plugin, edit.key, list.simple, *list.index);
  require_link(status, list.base);
  if (status == fo4::schema::FormLinkListMutationStatus::unchanged) {
    return "No change for " + list.base + " in " + edit.name + ".";
  }
  return edit.done(removed_message(edit));
}

std::string remove_element(Edit& edit) {
  const auto& record = edit.record();
  if (const auto target = template_target(record, edit.path)) return remove_template(edit, *target);
  if (const auto path = authoring_path(record, edit.path)) return remove_subrecord(edit, *path);
  std::string error;
  if (const auto list = resolve_link_list(record, edit.path, error)) return remove_link(edit, *list);
  const auto list = resolve_generic_list(edit.plugin, edit.key, record, edit.path, error);
  if (!list) refuse("ElementPathUnsupported", error);
  if (!list->index) refuse("ElementIndexRequired", "RemoveElement requires a list entry path");
  require_field(fo4::remove_record_list_element(edit.plugin, edit.key, list->path, *list->index), list->path);
  return edit.done(removed_message(edit));
}

std::size_t move_target(std::size_t from, std::size_t count, std::int64_t delta) {
  if (from >= count) refuse("ElementIndexOutOfRange", "List element index is out of range");
  const auto signed_from = static_cast<std::int64_t>(from);
  const auto last = static_cast<std::int64_t>(count) - 1;
  if (delta < -signed_from || delta > last - signed_from) {
    refuse("ElementIndexOutOfRange", "List element is already at the requested boundary");
  }
  return static_cast<std::size_t>(signed_from + delta);
}

std::string moved_message(const Edit& edit, std::size_t to) {
  return "Moved " + edit.path + " to index " + std::to_string(to) + " in " + edit.name + ".";
}

std::string move_element(Edit& edit) {
  if (edit.delta == 0) refuse("ElementDeltaInvalid", "MoveElement requires a non-zero integer delta");
  const auto& record = edit.record();
  std::string error;
  const auto link = resolve_link_list(record, edit.path, error);
  std::optional<GenericList> generic;
  if (!link) {
    generic = resolve_generic_list(edit.plugin, edit.key, record, edit.path, error);
    if (!generic) refuse("ElementPathUnsupported", error);
  }
  const auto from = link ? link->index : generic->index;
  if (!from) refuse("ElementIndexRequired", "MoveElement requires a list entry path");
  const auto count = link ? link_count(edit.plugin, edit.key, *link) : std::optional<std::size_t>(generic->count);
  if (!count) refuse("ElementIndexOutOfRange", "List element index is out of range");
  const auto to = move_target(*from, *count, edit.delta);
  if (generic) {
    require_field(fo4::move_record_list_element(edit.plugin, edit.key, generic->path, *from, to), generic->path);
    return edit.done(moved_message(edit, to));
  }
  const auto status = link->nested ? fo4::schema::move_record_nested_formlink_list_element(
                                         edit.plugin, edit.key, link->inner, link->container, *from, to)
                                   : fo4::schema::move_record_formlink_list_element(
                                         edit.plugin, edit.key, link->simple, *from, to);
  require_link(status, link->base);
  if (status == fo4::schema::FormLinkListMutationStatus::unchanged) {
    return "No change for " + link->base + " in " + edit.name + ".";
  }
  return edit.done(moved_message(edit, to));
}

std::string clear_element(Edit& edit) {
  std::string error;
  const auto list = resolve_link_list(edit.record(), edit.path, error);
  if (!list) refuse("ElementPathUnsupported", error);
  if (list->index) refuse("ElementListRequired", "ClearElement requires a list path, not an entry");
  const auto before = link_count(edit.plugin, edit.key, *list);
  if (!before) refuse("ElementContainerMissing", "List container is not present");
  const auto status = list->nested ? fo4::schema::clear_record_nested_formlink_list(
                                         edit.plugin, edit.key, list->inner, list->container)
                                   : fo4::schema::clear_record_formlink_list(edit.plugin, edit.key, list->simple);
  require_link(status, list->base);
  if (status == fo4::schema::FormLinkListMutationStatus::unchanged) {
    return "No change for " + list->base + " in " + edit.name + ".";
  }
  return edit.done("Cleared " + list->base + " on " + edit.record_text + " in " + edit.name + " (" +
                   std::to_string(*before) + " item(s) removed).");
}

std::string reset_element(Edit& edit) {
  const auto raw = raw_path(edit.path);
  if (!raw) refuse("ElementPathUnsupported", "ResetElement requires a Subrecords\\SIG[n] path");
  const auto status = fo4::reset_record_struct(edit.plugin, edit.key, raw->signature, raw->ordinal);
  require_struct(status, edit.path);
  if (status == fo4::StructEditStatus::unchanged) return "No change for " + edit.path + " in " + edit.name + ".";
  return edit.done("Reset " + edit.path + " on " + edit.record_text + " in " + edit.name + ".");
}

std::string change_member(Edit& edit) {
  if (edit.delta == 0) refuse("ElementDeltaInvalid", "ChangeElementMember requires a non-zero integer delta");
  const auto raw = raw_path(edit.path);
  if (!raw) refuse("ElementPathUnsupported", "ChangeElementMember requires a Subrecords\\SIG[n] path");
  require_struct(
      fo4::change_record_union_member(edit.plugin, edit.key, raw->signature, raw->ordinal, edit.delta < 0),
      edit.path);
  return edit.done(std::string(edit.delta < 0 ? "Switched to the previous member of "
                                              : "Switched to the next member of ") +
                   edit.path + " on " + edit.record_text + " in " + edit.name + ".");
}

float finite_float(const json& item, const char* name) {
  const auto& value = item.at(name);
  const auto out = value.is_number() ? static_cast<float>(value.get<double>()) : std::nanf("");
  if (!std::isfinite(out)) refuse("InvalidFurnitureMarkers", std::string(name) + " must be a finite number");
  return out;
}

std::uint8_t entry_types(const json& value) {
  if (!value.is_number_integer() || value.get<std::int64_t>() < 0 || value.get<std::int64_t>() > 255) {
    refuse("InvalidFurnitureMarkers", "entryTypes must be an integer from 0 to 255");
  }
  return static_cast<std::uint8_t>(value.get<std::int64_t>());
}

fo4::forms::FurnitureMarkerEdit furniture_marker(const json& item) {
  if (!item.is_object()) refuse("InvalidFurnitureMarkers", "every marker must be an object");
  fo4::forms::FurnitureMarkerEdit marker;
  if (item.contains("enabled")) {
    if (!item.at("enabled").is_boolean()) refuse("InvalidFurnitureMarkers", "enabled must be a boolean");
    marker.enabled = item.at("enabled").get<bool>();
  }
  const std::pair<const char*, float*> floats[] = {{"offsetX", &marker.offset_x},
                                                   {"offsetY", &marker.offset_y},
                                                   {"offsetZ", &marker.offset_z},
                                                   {"rotationZ", &marker.rotation_z}};
  for (const auto& [name, target] : floats) {
    if (item.contains(name)) *target = finite_float(item, name);
  }
  if (item.contains("entryTypes")) marker.entry_types = entry_types(item.at("entryTypes"));
  return marker;
}

// Constraint: blank or null input means one default marker.
std::vector<fo4::forms::FurnitureMarkerEdit> furniture_markers(const std::string& text) {
  const bool blank = text.find_first_not_of(" \t\r\n") == std::string::npos;
  auto parsed = json::parse(blank ? std::string("[{}]") : text, nullptr, false);
  if (parsed.is_null()) parsed = json::parse("[{}]");
  if (!parsed.is_array()) refuse("InvalidFurnitureMarkers", "markers must be a JSON array");
  std::vector<fo4::forms::FurnitureMarkerEdit> markers;
  for (const auto& item : parsed) markers.push_back(furniture_marker(item));
  return markers;
}

std::string set_furniture(Edit& edit) {
  using Write = fo4::forms::FurnitureMarkersWrite;
  const auto markers = furniture_markers(edit.template_text);
  const auto key = edit.key.to_string();
  switch (fo4::forms::set_furniture_markers(edit.plugin, edit.key, markers)) {
    case Write::written:
      return edit.done("Set " + std::to_string(markers.size()) + " furniture marker(s) on " + key + " in " +
                       edit.name + ". Call save_plugin to persist.");
    case Write::record_missing: refuse("RecordNotFound", "Record is not present: " + key);
    case Write::unsupported_record:
      refuse("WrongRecordType", "set_furniture_markers requires a FURN record: " + key);
    case Write::too_many_markers: refuse("InvalidFurnitureMarkers", "A FURN record holds at most 22 markers");
    case Write::unexpected_layout:
      refuse("FurnitureMarkersLayout",
             "The marker or interaction subrecords of " + key + " are not in the expected layout");
    case Write::no_insertion_point:
      refuse("ElementUnknownOrder", "A valid insertion order cannot be established for " + key);
  }
  refuse("FurnitureMarkersWriteFailed", "Furniture markers could not be written to " + key);
}

struct Operation {
  std::string (*run)(Edit&);
  const char* failure;
};

constexpr Operation k_operations[] = {{add_element, "ElementAddFailed"},     {remove_element, "ElementRemoveFailed"},
                                      {move_element, "ElementMoveFailed"},   {clear_element, "ElementClearFailed"},
                                      {reset_element, "ElementResetFailed"}, {change_member, "ElementMemberChangeFailed"},
                                      {set_furniture, "FurnitureMarkersWriteFailed"}};

json refusal_reply(const std::string& type, const std::string& message) {
  return {{"error", {{"type", type}, {"message", message}}}};
}

json run_edit(fo4::Plugin& plugin, const Operation& operation, Edit& edit) {
  try {
    edit.key = record_key(edit.record_text.c_str());
    edit.plugin = plugin;
    fo4::assign_record_form_keys(edit.plugin);
    const auto message = operation.run(edit);
    if (edit.changed) plugin = std::move(edit.plugin);
    return {{"changed", edit.changed}, {"message", message}};
  } catch (const Refusal& refusal) {
    return refusal_reply(refusal.type, refusal.message);
  } catch (const std::exception& error) {
    return refusal_reply(operation.failure, error.what());
  }
}

std::string text_or_empty(const char* text) { return text == nullptr ? std::string() : std::string(text); }

}  // namespace

radicle_status radicle_plugin_edit_element(radicle_plugin* plugin, int32_t op, const char* plugin_name_utf8,
                                           const char* record_utf8, const char* path_utf8,
                                           const char* template_utf8, int64_t delta, uint8_t** out_json,
                                           size_t* out_size) {
  using namespace radicle_c_detail;
  clear_error();
  if (!all_present(plugin, plugin_name_utf8, record_utf8, path_utf8, out_json, out_size) || op < 0 ||
      op > static_cast<int32_t>(Op::furniture_markers)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a known operation, plugin, names and outputs are required");
  }
  *out_json = nullptr;
  *out_size = 0;
  try {
    Edit edit;
    edit.name = plugin_name_utf8;
    edit.record_text = record_utf8;
    edit.path = path_utf8;
    edit.template_text = text_or_empty(template_utf8);
    edit.delta = delta;
    return copy_json(run_edit(plugin->value, k_operations[op], edit), out_json, out_size);
  } catch (const std::bad_alloc& error) {
    return fail_exception(RADICLE_STATUS_OUT_OF_MEMORY, error);
  } catch (const std::exception& error) {
    return fail_exception(RADICLE_STATUS_INTERNAL_ERROR, error);
  } catch (...) {
    return fail(RADICLE_STATUS_INTERNAL_ERROR, "unknown exception while editing an element");
  }
}
