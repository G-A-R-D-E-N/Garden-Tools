#include "c_api_hkx_edit_internal.hpp"

#include "fo4/hkx/behavior_graph.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace radicle_c_detail;
using radicle_hkx_edit::Json;
using radicle_hkx_edit::invalid;
using radicle_hkx_edit::parse;
namespace hkx = fo4::hkx;
using Kind = hkx::HkxBehaviorEditKind;

constexpr std::size_t k_issue_limit = 2000;
constexpr std::size_t k_edit_limit = 1000;

struct KindName {
  std::string_view name;
  hkx::HkxBehaviorEditKind kind;
};

constexpr std::array<KindName, 27> k_kind_names{{
    {"set_transition", hkx::HkxBehaviorEditKind::SetTransition},
    {"add_transition", hkx::HkxBehaviorEditKind::AddTransition},
    {"remove_transition", hkx::HkxBehaviorEditKind::RemoveTransition},
    {"add_event", hkx::HkxBehaviorEditKind::AddEvent},
    {"rename_event", hkx::HkxBehaviorEditKind::RenameEvent},
    {"set_event_flags", hkx::HkxBehaviorEditKind::SetEventFlags},
    {"remove_event", hkx::HkxBehaviorEditKind::RemoveEvent},
    {"add_variable", hkx::HkxBehaviorEditKind::AddVariable},
    {"remove_variable", hkx::HkxBehaviorEditKind::RemoveVariable},
    {"set_clip_animation", hkx::HkxBehaviorEditKind::SetClipAnimation},
    {"rename_variable", hkx::HkxBehaviorEditKind::RenameVariable},
    {"set_start_state", hkx::HkxBehaviorEditKind::SetStartState},
    {"add_state", hkx::HkxBehaviorEditKind::AddState},
    {"remove_state", hkx::HkxBehaviorEditKind::RemoveState},
    {"set_binding", hkx::HkxBehaviorEditKind::SetBinding},
    {"add_binding", hkx::HkxBehaviorEditKind::AddBinding},
    {"remove_binding", hkx::HkxBehaviorEditKind::RemoveBinding},
    {"set_generator_field", hkx::HkxBehaviorEditKind::SetGeneratorField},
    {"add_blend_child", hkx::HkxBehaviorEditKind::AddBlendChild},
    {"remove_blend_child", hkx::HkxBehaviorEditKind::RemoveBlendChild},
    {"add_selector_child", hkx::HkxBehaviorEditKind::AddSelectorChild},
    {"remove_selector_child", hkx::HkxBehaviorEditKind::RemoveSelectorChild},
    {"remove_subtree", hkx::HkxBehaviorEditKind::RemoveSubtree},
    {"add_clip", hkx::HkxBehaviorEditKind::AddClipNode},
    {"add_blender", hkx::HkxBehaviorEditKind::AddBlenderNode},
    {"add_selector", hkx::HkxBehaviorEditKind::AddSelectorNode},
    {"add_modifier", hkx::HkxBehaviorEditKind::AddModifierNode},
}};

Json validation_json(const hkx::HkxGraphValidation& validation) {
  auto issues = Json::array();
  for (std::size_t i = 0; i < validation.issues.size() && i < k_issue_limit; ++i) {
    const auto& issue = validation.issues[i];
    issues.push_back({{"severity", issue.severity == hkx::HkxGraphIssueSeverity::Error ? "error" : "warning"},
                      {"code", issue.code}, {"table", issue.table}, {"index", issue.index}, {"message", issue.message}});
  }
  return {{"errors", validation.errors}, {"warnings", validation.warnings}, {"issue_total", validation.issues.size()},
          {"issues", std::move(issues)}};
}

bool read_int(const Json& object, const char* key, long long low, long long high, bool required, long long& value,
              std::string& error) {
  const auto found = object.find(key);
  if (found == object.end()) {
    if (!required) return true;
    error = std::string("missing field ") + key;
    return false;
  }
  if (!found->is_number_integer()) {
    error = std::string(key) + " must be an integer";
    return false;
  }
  const bool too_big = found->is_number_unsigned() && found->get<unsigned long long>() > static_cast<unsigned long long>(high);
  if (too_big || (!found->is_number_unsigned() && (found->get<long long>() < low || found->get<long long>() > high))) {
    error = std::string(key) + " is outside " + std::to_string(low) + ".." + std::to_string(high);
    return false;
  }
  value = found->is_number_unsigned() ? static_cast<long long>(found->get<unsigned long long>()) : found->get<long long>();
  return true;
}

bool read_float(const Json& object, const char* key, bool required, float& value, std::string& error) {
  const auto found = object.find(key);
  if (found == object.end()) {
    if (!required) return true;
    error = std::string("missing field ") + key;
    return false;
  }
  if (!found->is_number()) {
    error = std::string(key) + " must be a number";
    return false;
  }
  const double parsed = found->get<double>();
  if (!std::isfinite(parsed) || std::fabs(parsed) > static_cast<double>(std::numeric_limits<float>::max())) {
    error = std::string(key) + " must be a finite single-precision number";
    return false;
  }
  value = static_cast<float>(parsed);
  return true;
}

bool read_interval(const Json& object, const char* key, bool required, hkx::HkxGraphTimeInterval& interval,
                   std::string& error) {
  const auto found = object.find(key);
  if (found == object.end()) {
    if (!required) return true;
    error = std::string("missing field ") + key;
    return false;
  }
  if (!found->is_object()) {
    error = std::string(key) + " must be an object";
    return false;
  }
  long long enter = interval.enter_event_id;
  long long leave = interval.exit_event_id;
  constexpr long long low = std::numeric_limits<std::int32_t>::min();
  constexpr long long high = std::numeric_limits<std::int32_t>::max();
  if (!read_int(*found, "enter_event_id", low, high, required, enter, error) ||
      !read_int(*found, "exit_event_id", low, high, required, leave, error) ||
      !read_float(*found, "enter_time", required, interval.enter_time, error) ||
      !read_float(*found, "exit_time", required, interval.exit_time, error)) {
    error = std::string(key) + ": " + error;
    return false;
  }
  interval.enter_event_id = static_cast<std::int32_t>(enter);
  interval.exit_event_id = static_cast<std::int32_t>(leave);
  return true;
}

bool read_transition(const Json& edit, bool complete, hkx::HkxGraphTransition& out, std::string& error) {
  const auto found = edit.find("transition");
  if (found == edit.end() || !found->is_object()) {
    error = "transition must be an object";
    return false;
  }
  const auto& t = *found;
  constexpr long long low = std::numeric_limits<std::int32_t>::min();
  constexpr long long high = std::numeric_limits<std::int32_t>::max();
  long long event = -1;
  long long to = 0;
  long long from_nested = 0;
  long long to_nested = 0;
  long long priority = 0;
  long long flags = 0;
  long long effect = -1;
  if (!read_int(t, "event_id", low, high, true, event, error) || !read_int(t, "to_state_id", low, high, true, to, error) ||
      !read_int(t, "from_nested_state_id", low, high, complete, from_nested, error) ||
      !read_int(t, "to_nested_state_id", low, high, complete, to_nested, error) ||
      !read_int(t, "priority", std::numeric_limits<std::int16_t>::min(), std::numeric_limits<std::int16_t>::max(), complete,
                priority, error) ||
      !read_int(t, "flags", 0, std::numeric_limits<std::uint16_t>::max(), complete, flags, error) ||
      !read_int(t, "effect_node", -1, high, complete, effect, error) ||
      !read_interval(t, "trigger_interval", complete, out.trigger_interval, error) ||
      !read_interval(t, "initiate_interval", complete, out.initiate_interval, error)) {
    error = "transition: " + error;
    return false;
  }
  out.event_id = static_cast<std::int32_t>(event);
  out.to_state_id = static_cast<std::int32_t>(to);
  out.from_nested_state_id = static_cast<std::int32_t>(from_nested);
  out.to_nested_state_id = static_cast<std::int32_t>(to_nested);
  out.priority = static_cast<std::int16_t>(priority);
  out.flags = static_cast<std::uint16_t>(flags);
  out.effect_node = static_cast<std::int32_t>(effect);
  return true;
}

constexpr long long k_index_max = std::numeric_limits<std::int32_t>::max();
constexpr long long k_value_min = std::numeric_limits<std::int32_t>::min();

bool parse_transition_edit(const Json& item, hkx::HkxBehaviorEdit& edit, std::string& error) {
  long long machine = 0;
  long long state = -1;
  if (!read_int(item, "state_machine", 0, k_index_max, true, machine, error) || !read_int(item, "state", -1, k_index_max, true, state, error)) {
    return false;
  }
  edit.state_machine = static_cast<std::size_t>(machine);
  edit.state = static_cast<std::int32_t>(state);
  return edit.kind == Kind::RemoveTransition || read_transition(item, edit.kind == Kind::SetTransition, edit.transition, error);
}

bool parse_node_create_edit(const Json& item, hkx::HkxBehaviorEdit& edit, std::string& error) {
  const auto anim = item.find("secondary_name");
  if (anim != item.end()) {
    if (!anim->is_string()) {
      error = "secondary_name must be a string";
      return false;
    }
    edit.secondary_name = anim->get<std::string>();
  }
  long long flags = 1;
  if (!read_int(item, "flags", 0, 3, false, flags, error) || !read_float(item, "real", false, edit.real, error)) return false;
  edit.flags = static_cast<std::uint32_t>(flags);
  return true;
}

bool parse_binding_edit(const Json& item, hkx::HkxBehaviorEdit& edit, std::string& error) {
  long long value = 0;
  long long owner_kind = 0;
  if (!read_int(item, "value", k_value_min, k_index_max, edit.kind != Kind::RemoveBinding, value, error) ||
      !read_int(item, "flags", 0, 255, edit.kind == Kind::AddBinding, owner_kind, error)) {
    return false;
  }
  edit.value = static_cast<std::int32_t>(value);
  edit.flags = static_cast<std::uint32_t>(owner_kind);
  return true;
}

bool parse_generator_field_edit(const Json& item, hkx::HkxBehaviorEdit& edit, std::string& error) {
  long long value = 0;
  long long owner_kind = 0;
  if (!read_int(item, "flags", 0, 255, true, owner_kind, error) || !read_int(item, "value", k_value_min, k_index_max, false, value, error) ||
      !read_float(item, "real", false, edit.real, error)) {
    return false;
  }
  const bool has_value = item.find("value") != item.end();
  const bool has_real = item.find("real") != item.end();
  if (has_value == has_real) {
    error = has_value ? "give value or real, not both" : "missing field value or real";
    return false;
  }
  edit.flags = static_cast<std::uint32_t>(owner_kind);
  edit.value = static_cast<std::int32_t>(value);
  return true;
}

bool parse_child_edit(const Json& item, hkx::HkxBehaviorEdit& edit, std::string& error) {
  long long node = -1;
  long long value = 0;
  if (!read_int(item, "node", -1, k_index_max, true, node, error) ||
      !read_int(item, "value", k_value_min, k_index_max, edit.kind == Kind::AddSelectorChild, value, error) ||
      !read_float(item, "real", edit.kind == Kind::AddBlendChild, edit.real, error)) {
    return false;
  }
  edit.node = static_cast<std::int32_t>(node);
  edit.value = static_cast<std::int32_t>(value);
  return true;
}

bool parse_machine_edit(const Json& item, hkx::HkxBehaviorEdit& edit, std::string& error) {
  long long machine = 0;
  long long state = -1;
  long long value = 0;
  long long node = -1;
  if (!read_int(item, "state_machine", 0, k_index_max, true, machine, error) ||
      !read_int(item, "state", -1, k_index_max, edit.kind == Kind::RemoveState, state, error) ||
      !read_int(item, "value", k_value_min, k_index_max, edit.kind != Kind::RemoveState, value, error) ||
      !read_int(item, "node", -1, k_index_max, edit.kind == Kind::AddState, node, error)) {
    return false;
  }
  edit.state_machine = static_cast<std::size_t>(machine);
  edit.state = static_cast<std::int32_t>(state);
  edit.value = static_cast<std::int32_t>(value);
  edit.node = static_cast<std::int32_t>(node);
  return true;
}

bool parse_kind(const Json& item, hkx::HkxBehaviorEdit& edit, std::string& error) {
  if (!item.is_object()) {
    error = "must be an object";
    return false;
  }
  const auto kind = item.find("kind");
  if (kind == item.end() || !kind->is_string()) {
    error = "kind must be a string";
    return false;
  }
  const auto name = kind->get<std::string>();
  const std::string_view wanted = name;
  const auto known = std::ranges::find(k_kind_names, wanted, &KindName::name);
  if (known == k_kind_names.end()) {
    error = "unknown kind '" + name + "'";
    return false;
  }
  edit.kind = known->kind;
  return true;
}

bool parse_behavior_edit(const Json& item, hkx::HkxBehaviorEdit& edit, std::string& error) {
  if (!parse_kind(item, edit, error)) return false;
  const auto is = [&](std::initializer_list<Kind> kinds) { return std::ranges::find(kinds, edit.kind) != kinds.end(); };
  const bool transition_edit = is({Kind::SetTransition, Kind::AddTransition, Kind::RemoveTransition});
  const bool machine_edit = is({Kind::AddState, Kind::SetStartState, Kind::RemoveState});
  const bool node_create_edit = is({Kind::AddClipNode, Kind::AddBlenderNode, Kind::AddSelectorNode, Kind::AddModifierNode});
  const bool append_edit = node_create_edit || is({Kind::AddEvent, Kind::AddVariable, Kind::AddSelectorChild, Kind::RemoveSubtree});
  long long index = 0;
  if (!read_int(item, "index", 0, k_index_max, !append_edit && !machine_edit, index, error)) return false;
  edit.index = static_cast<std::size_t>(index);
  if (transition_edit) return parse_transition_edit(item, edit, error);
  const bool needs_name = node_create_edit || is({Kind::AddEvent, Kind::RenameEvent, Kind::AddVariable, Kind::RenameVariable,
                                                  Kind::SetClipAnimation, Kind::AddState, Kind::AddBinding, Kind::SetGeneratorField});
  if (needs_name) {
    const auto text = item.find("name");
    if (text == item.end() || !text->is_string()) {
      error = "name must be a string";
      return false;
    }
    edit.name = text->get<std::string>();
  }
  if (node_create_edit) return parse_node_create_edit(item, edit, error);
  if (is({Kind::SetBinding, Kind::AddBinding, Kind::RemoveBinding})) return parse_binding_edit(item, edit, error);
  if (edit.kind == Kind::SetGeneratorField) return parse_generator_field_edit(item, edit, error);
  if (is({Kind::AddBlendChild, Kind::AddSelectorChild, Kind::RemoveSubtree})) return parse_child_edit(item, edit, error);
  if (is({Kind::RemoveBlendChild, Kind::RemoveSelectorChild})) return true;
  if (machine_edit) return parse_machine_edit(item, edit, error);
  long long flags = 0;
  if (!read_int(item, "flags", 0, std::numeric_limits<std::uint32_t>::max(), is({Kind::SetEventFlags, Kind::AddVariable}), flags, error)) {
    return false;
  }
  edit.flags = static_cast<std::uint32_t>(flags);
  return true;
}

}  // namespace

extern "C" {

radicle_status radicle_hkx_behavior_edit(const uint8_t* bytes, size_t size, const char* edits_json, uint8_t** out_bytes,
                                         size_t* out_size, uint8_t** out_report, size_t* out_report_size) {
  clear_error();
  zero_outs(out_bytes, out_size, out_report, out_report_size);
  if (!bytes || size == 0 || !edits_json || !out_bytes || !out_size || !out_report || !out_report_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size, edits_json, out_bytes, out_size, out_report and out_report_size are required");
  }
  return guard_exceptions("unknown exception while editing an HKX behavior graph", [&] {
    Json edits;
    if (const auto status = parse(edits_json, "edits_json", Json::array(), edits); status != RADICLE_STATUS_OK) return status;
    if (!edits.is_array() || edits.empty()) return invalid("edits must be a non-empty array");
    if (edits.size() > k_edit_limit) return invalid("at most " + std::to_string(k_edit_limit) + " edits per call");
    std::vector<hkx::HkxBehaviorEdit> parsed;
    parsed.reserve(edits.size());
    for (std::size_t i = 0; i < edits.size(); ++i) {
      hkx::HkxBehaviorEdit edit;
      std::string error;
      if (!parse_behavior_edit(edits[i], edit, error)) return invalid("edit " + std::to_string(i) + ": " + error);
      parsed.push_back(std::move(edit));
    }
    std::vector<std::byte> produced;
    const auto report = hkx::apply_behavior_edits(as_bytes(bytes, size), parsed, produced);
    if (!report.ok) return invalid("edit " + std::to_string(report.refused_edit) + ": " + report.refusal);
    const Json reply{{"ok", true}, {"applied", report.applied}, {"size", produced.size()},
                     {"before", validation_json(report.before)}, {"after", validation_json(report.after)}};
    if (const auto status = radicle_hkx_edit::emit(reply, out_report, out_report_size); status != RADICLE_STATUS_OK) return status;
    return radicle_hkx_edit::copy_out_with_report(produced, out_bytes, out_size, out_report, out_report_size);
  });
}

radicle_status radicle_hkx_behavior_validate(const uint8_t* bytes, size_t size, uint8_t** out_report,
                                             size_t* out_report_size) {
  clear_error();
  zero_outs(out_report, out_report_size);
  if (!out_report || !out_report_size) return invalid("out_report and out_report_size are required");
  return guard_exceptions("unknown exception while validating an HKX behavior graph", [&] {
    hkx::HkxPackfile packfile;
    if (const auto status = radicle_hkx_edit::open_pack(bytes, size, packfile); status != RADICLE_STATUS_OK) return status;
    hkx::HkxGraphModel model;
    if (const auto status = hkx::read_behavior_model(packfile, model); status != hkx::HkxStatus::Ok) {
      const auto message = "behavior model read: " + std::string(hkx::status_name(status));
      return fail(RADICLE_STATUS_PARSE_ERROR, message.c_str());
    }
    return radicle_hkx_edit::emit(validation_json(hkx::validate_behavior_model(model)), out_report, out_report_size);
  });
}

}  // extern "C"
