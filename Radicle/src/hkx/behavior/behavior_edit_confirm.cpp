#include "behavior_edit_confirm.hpp"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::hkx::edit_confirm {
namespace {

bool same_interval(const HkxGraphTimeInterval& a, const HkxGraphTimeInterval& b) {
  return a.enter_event_id == b.enter_event_id && a.exit_event_id == b.exit_event_id && a.enter_time == b.enter_time &&
         a.exit_time == b.exit_time;
}

bool same_row(const HkxGraphTransition& a, const HkxGraphTransition& b) {
  return a.event_id == b.event_id && a.to_state_id == b.to_state_id && a.from_nested_state_id == b.from_nested_state_id &&
         a.to_nested_state_id == b.to_nested_state_id && a.priority == b.priority && a.flags == b.flags &&
         a.effect_node == b.effect_node && same_interval(a.trigger_interval, b.trigger_interval) &&
         same_interval(a.initiate_interval, b.initiate_interval);
}

std::optional<std::pair<std::size_t, std::size_t>> run_of(const HkxGraphModel& model, std::size_t machine,
                                                          std::int32_t state) {
  if (machine >= model.state_machines.size()) return std::nullopt;
  if (state < 0) {
    return std::make_pair(model.state_machines[machine].first_wildcard, model.state_machines[machine].wildcard_count);
  }
  if (static_cast<std::size_t>(state) >= model.states.size()) return std::nullopt;
  const HkxGraphState& s = model.states[static_cast<std::size_t>(state)];
  return std::make_pair(s.first_transition, s.transition_count);
}


bool binding_edit(HkxBehaviorEditKind kind) {
  return kind == HkxBehaviorEditKind::SetBinding || kind == HkxBehaviorEditKind::AddBinding ||
         kind == HkxBehaviorEditKind::RemoveBinding;
}

bool graph_edit(HkxBehaviorEditKind kind) {
  return kind == HkxBehaviorEditKind::AddVariable || kind == HkxBehaviorEditKind::RenameVariable ||
         kind == HkxBehaviorEditKind::RemoveVariable ||
         kind == HkxBehaviorEditKind::SetClipAnimation || kind == HkxBehaviorEditKind::SetStartState ||
         kind == HkxBehaviorEditKind::AddState || kind == HkxBehaviorEditKind::RemoveState ||
         kind == HkxBehaviorEditKind::SetGeneratorField || kind == HkxBehaviorEditKind::AddBlendChild ||
         kind == HkxBehaviorEditKind::RemoveBlendChild || kind == HkxBehaviorEditKind::AddSelectorChild ||
         kind == HkxBehaviorEditKind::RemoveSelectorChild || kind == HkxBehaviorEditKind::RemoveSubtree || binding_edit(kind);
}

bool same_variables(const HkxGraphModel& before, const HkxGraphModel& after, std::optional<std::size_t> except) {
  for (std::size_t i = 0; i < before.variables.size(); ++i) {
    if (i == except) continue;
    const HkxGraphVariable& a = before.variables[i];
    const HkxGraphVariable& b = after.variables[i];
    if (a.name != b.name || a.type != b.type || a.word != b.word) return false;
  }
  return true;
}

std::int32_t lowered(std::int32_t id, std::int32_t removed) { return id > removed ? id - 1 : id; }

bool lowered_interval(const HkxGraphTimeInterval& a, const HkxGraphTimeInterval& b, std::int32_t removed) {
  return b.enter_event_id == lowered(a.enter_event_id, removed) && b.exit_event_id == lowered(a.exit_event_id, removed) &&
         a.enter_time == b.enter_time && a.exit_time == b.exit_time;
}

bool confirm_removed_event(const HkxGraphModel& before, const HkxGraphModel& after, const HkxBehaviorEdit& e, std::string& refusal) {
  const char* mismatch = "the written file does not read back as the edit asked";
  if (e.index >= before.events.size() || after.events.size() + 1 != before.events.size() ||
      after.transitions.size() != before.transitions.size() || after.state_machines.size() != before.state_machines.size() ||
      after.clips.size() != before.clips.size()) {
    return refuse(refusal, mismatch);
  }
  const auto removed = static_cast<std::int32_t>(e.index);
  for (std::size_t i = 0; i < after.events.size(); ++i) {
    const HkxGraphEvent& a = before.events[i < e.index ? i : i + 1];
    if (after.events[i].name != a.name || after.events[i].flags != a.flags) return refuse(refusal, mismatch);
  }
  for (std::size_t i = 0; i < before.transitions.size(); ++i) {
    const HkxGraphTransition& a = before.transitions[i];
    const HkxGraphTransition& b = after.transitions[i];
    if (b.event_id != lowered(a.event_id, removed) || !lowered_interval(a.trigger_interval, b.trigger_interval, removed) ||
        !lowered_interval(a.initiate_interval, b.initiate_interval, removed)) {
      return refuse(refusal, mismatch);
    }
  }
  for (std::size_t i = 0; i < before.state_machines.size(); ++i) {
    const HkxGraphStateMachine& a = before.state_machines[i];
    const HkxGraphStateMachine& b = after.state_machines[i];
    if (b.change_event_id != lowered(a.change_event_id, removed) ||
        b.return_to_previous_event_id != lowered(a.return_to_previous_event_id, removed) ||
        b.random_transition_event_id != lowered(a.random_transition_event_id, removed) ||
        b.next_higher_event_id != lowered(a.next_higher_event_id, removed) ||
        b.next_lower_event_id != lowered(a.next_lower_event_id, removed)) {
      return refuse(refusal, mismatch);
    }
  }
  for (std::size_t i = 0; i < before.clips.size(); ++i) {
    const auto& a = before.clips[i].triggers;
    const auto& b = after.clips[i].triggers;
    if (a.size() != b.size()) return refuse(refusal, mismatch);
    for (std::size_t j = 0; j < a.size(); ++j) {
      if (b[j].event_id != lowered(a[j].event_id, removed)) return refuse(refusal, mismatch);
    }
  }
  return true;
}

bool confirm_removed_variable(const HkxGraphModel& before, const HkxGraphModel& after, const HkxBehaviorEdit& e, std::string& refusal) {
  const char* mismatch = "the written file does not read back as the edit asked";
  if (e.index >= before.variables.size() || after.variables.size() + 1 != before.variables.size() ||
      after.bindings.size() != before.bindings.size() || after.state_machines.size() != before.state_machines.size()) {
    return refuse(refusal, mismatch);
  }
  const auto removed = static_cast<std::int32_t>(e.index);
  for (std::size_t i = 0; i < after.variables.size(); ++i) {
    const HkxGraphVariable& a = before.variables[i < e.index ? i : i + 1];
    const HkxGraphVariable& b = after.variables[i];
    if (a.name != b.name || a.type != b.type || a.word != b.word || a.role != b.role || a.role_flags != b.role_flags) {
      return refuse(refusal, mismatch);
    }
  }
  for (std::size_t i = 0; i < before.bindings.size(); ++i) {
    const HkxGraphBinding& a = before.bindings[i];
    const HkxGraphBinding& b = after.bindings[i];
    const std::int32_t want = a.binding_type == 0 ? lowered(a.variable_index, removed) : a.variable_index;
    if (!same_owner(a, b) || a.member_path != b.member_path || a.bit_index != b.bit_index || a.binding_type != b.binding_type ||
        b.variable_index != want) {
      return refuse(refusal, mismatch);
    }
  }
  for (std::size_t i = 0; i < before.state_machines.size(); ++i) {
    if (after.state_machines[i].sync_variable_index != lowered(before.state_machines[i].sync_variable_index, removed)) {
      return refuse(refusal, mismatch);
    }
  }
  return true;
}

}  // namespace

bool confirm_states(const HkxGraphModel& before, const HkxGraphModel& after, const HkxBehaviorEdit& e, std::string& refusal) {
  const char* mismatch = "the written file does not read back as the edit asked";
  const bool adding = e.kind == HkxBehaviorEditKind::AddState;
  if (e.state_machine >= before.state_machines.size() || after.state_machines.size() != before.state_machines.size() ||
      after.nodes.size() != before.nodes.size() || after.variables.size() != before.variables.size() ||
      after.events.size() != before.events.size() || after.clips.size() != before.clips.size()) {
    return refuse(refusal, mismatch);
  }
  const HkxGraphStateMachine& machine = before.state_machines[e.state_machine];
  if (!adding && (e.state < 0 || static_cast<std::size_t>(e.state) >= before.states.size())) return refuse(refusal, mismatch);
  const std::size_t at = adding ? machine.first_state + machine.state_count : static_cast<std::size_t>(e.state);
  const std::size_t expected = adding ? before.states.size() + 1 : before.states.size() - 1;
  const std::size_t expected_run = adding ? machine.state_count + 1 : machine.state_count - 1;
  if (after.states.size() != expected || after.state_machines[e.state_machine].state_count != expected_run) {
    return refuse(refusal, mismatch);
  }
  for (std::size_t i = 0; i < after.states.size(); ++i) {
    if (adding && i == at) {
      const HkxGraphState& added = after.states[i];
      if (added.name != e.name || added.state_id != e.value || added.generator_node != e.node || !added.enable ||
          added.probability != 1.0f || added.transition_count != 0 || added.state_machine != e.state_machine) {
        return refuse(refusal, mismatch);
      }
      continue;
    }
    std::size_t source = i;
    if (adding && i > at) source = i - 1;
    if (!adding && i >= at) source = i + 1;
    if (source >= before.states.size()) return refuse(refusal, mismatch);
    const HkxGraphState& a = before.states[source];
    const HkxGraphState& b = after.states[i];
    if (a.state_id != b.state_id || a.name != b.name || a.generator_node != b.generator_node ||
        a.transition_count != b.transition_count) {
      return refuse(refusal, mismatch);
    }
  }
  const std::size_t dropped = adding ? 0 : before.states[at].transition_count;
  if (after.transitions.size() + dropped != before.transitions.size()) return refuse(refusal, mismatch);
  return true;
}

namespace {

bool same_binding(const HkxGraphBinding& a, const HkxGraphBinding& b) {
  return same_owner(a, b) && a.member_path == b.member_path && a.variable_index == b.variable_index &&
         a.bit_index == b.bit_index && a.binding_type == b.binding_type;
}

bool confirm_bindings(const HkxGraphModel& before, const HkxGraphModel& after, const HkxBehaviorEdit& e, std::string& refusal) {
  const char* mismatch = "the written file does not read back as the edit asked";
  if (after.states.size() != before.states.size() || after.nodes.size() != before.nodes.size() ||
      after.state_machines.size() != before.state_machines.size() || after.transitions.size() != before.transitions.size() ||
      after.events.size() != before.events.size() || after.clips.size() != before.clips.size() ||
      after.blend_children.size() != before.blend_children.size() || after.variables.size() != before.variables.size() ||
      !same_variables(before, after, std::nullopt)) {
    return refuse(refusal, mismatch);
  }
  std::vector<HkxGraphBinding> expected = before.bindings;
  if (e.kind == HkxBehaviorEditKind::AddBinding) {
    HkxGraphBinding added;
    added.owner_kind = static_cast<HkxGraphOwnerKind>(e.flags);
    added.owner_index = e.index;
    added.member_path = e.name;
    added.variable_index = e.value;
    added.bit_index = -1;
    added.binding_type = 0;
    std::size_t at = after.bindings.size();
    for (std::size_t i = 0; i < after.bindings.size(); ++i) {
      if (same_binding(after.bindings[i], added)) {
        at = i;
        break;
      }
    }
    if (at > expected.size()) return refuse(refusal, mismatch);
    expected.insert(expected.begin() + static_cast<std::ptrdiff_t>(at), added);
  } else {
    if (e.index >= expected.size()) return refuse(refusal, mismatch);
    if (e.kind == HkxBehaviorEditKind::SetBinding) {
      expected[e.index].variable_index = e.value;
    } else {
      expected.erase(expected.begin() + static_cast<std::ptrdiff_t>(e.index));
    }
  }
  if (after.bindings.size() != expected.size()) return refuse(refusal, mismatch);
  for (std::size_t i = 0; i < expected.size(); ++i) {
    if (!same_binding(after.bindings[i], expected[i])) return refuse(refusal, mismatch);
  }
  return true;
}

void expect_field(const HkxBehaviorEdit& e, HkxGraphModel& expected) {
  const std::string_view m = e.name;
  if (e.flags == static_cast<std::uint32_t>(HkxGraphOwnerKind::Clip)) {
    HkxGraphClip& c = expected.clips[e.index];
    if (m == "playbackSpeed") c.playback_speed = e.real;
    if (m == "startTime") c.start_time = e.real;
    if (m == "cropStartAmountLocalTime") c.crop_start = e.real;
    if (m == "cropEndAmountLocalTime") c.crop_end = e.real;
    if (m == "enforcedDuration") c.enforced_duration = e.real;
    if (m == "mode") c.mode = static_cast<std::int8_t>(e.value);
    if (m == "flags") c.flags = static_cast<std::uint8_t>(e.value);
  } else if (e.flags == static_cast<std::uint32_t>(HkxGraphOwnerKind::Blender)) {
    HkxGraphBlender& b = expected.blenders[e.index];
    if (m == "blendParameter") b.blend_parameter = e.real;
    if (m == "minCyclicBlendParameter") b.min_cyclic_blend_parameter = e.real;
    if (m == "maxCyclicBlendParameter") b.max_cyclic_blend_parameter = e.real;
  } else {
    HkxGraphBlendChild& c = expected.blend_children[e.index];
    if (m == "weight") c.weight = e.real;
    if (m == "worldFromModelWeight") c.world_from_model_weight = e.real;
  }
}

bool same_real(float a, float b) { return std::bit_cast<std::uint32_t>(a) == std::bit_cast<std::uint32_t>(b); }

bool same_clip(const HkxGraphClip& a, const HkxGraphClip& b) {
  return a.node == b.node && a.animation == b.animation && a.animation_bundle == b.animation_bundle && a.mode == b.mode &&
         a.flags == b.flags && same_real(a.start_time, b.start_time) && same_real(a.playback_speed, b.playback_speed) &&
         same_real(a.crop_start, b.crop_start) && same_real(a.crop_end, b.crop_end) &&
         same_real(a.enforced_duration, b.enforced_duration) && a.triggers.size() == b.triggers.size();
}

bool same_blender(const HkxGraphBlender& a, const HkxGraphBlender& b) {
  return a.node == b.node && same_real(a.blend_parameter, b.blend_parameter) &&
         same_real(a.min_cyclic_blend_parameter, b.min_cyclic_blend_parameter) &&
         same_real(a.max_cyclic_blend_parameter, b.max_cyclic_blend_parameter) &&
         a.index_of_sync_master_child == b.index_of_sync_master_child && a.flags == b.flags &&
         a.first_child == b.first_child && a.child_count == b.child_count;
}

bool same_blend_child(const HkxGraphBlendChild& a, const HkxGraphBlendChild& b) {
  return a.blender == b.blender && a.generator_node == b.generator_node && same_real(a.weight, b.weight) &&
         same_real(a.world_from_model_weight, b.world_from_model_weight) && a.has_bone_weights == b.has_bone_weights &&
         a.weight_variable == b.weight_variable;
}

bool confirm_field(const HkxGraphModel& before, const HkxGraphModel& after, const HkxBehaviorEdit& e, std::string& refusal) {
  const char* mismatch = "the written file does not read back as the edit asked";
  if (after.states.size() != before.states.size() || after.nodes.size() != before.nodes.size() ||
      after.state_machines.size() != before.state_machines.size() || after.transitions.size() != before.transitions.size() ||
      after.events.size() != before.events.size() || after.variables.size() != before.variables.size() ||
      after.bindings.size() != before.bindings.size() || after.clips.size() != before.clips.size() ||
      after.blenders.size() != before.blenders.size() || after.blend_children.size() != before.blend_children.size() ||
      after.edges.size() != before.edges.size()) {
    return refuse(refusal, mismatch);
  }
  HkxGraphModel expected;
  expected.clips = before.clips;
  expected.blenders = before.blenders;
  expected.blend_children = before.blend_children;
  expect_field(e, expected);
  for (std::size_t i = 0; i < expected.clips.size(); ++i) {
    if (!same_clip(expected.clips[i], after.clips[i])) return refuse(refusal, mismatch);
  }
  for (std::size_t i = 0; i < expected.blenders.size(); ++i) {
    if (!same_blender(expected.blenders[i], after.blenders[i])) return refuse(refusal, mismatch);
  }
  for (std::size_t i = 0; i < expected.blend_children.size(); ++i) {
    if (!same_blend_child(expected.blend_children[i], after.blend_children[i])) return refuse(refusal, mismatch);
  }
  return same_variables(before, after, std::nullopt) ? true : refuse(refusal, mismatch);
}

bool same_edge(const HkxGraphEdge& a, const HkxGraphEdge& b) {
  return a.parent == b.parent && a.child == b.child && a.role == b.role && a.slot == b.slot &&
         same_real(a.weight, b.weight) && a.has_bone_weights == b.has_bone_weights;
}

bool same_edges(const std::vector<HkxGraphEdge>& a, const std::vector<HkxGraphEdge>& b) {
  return std::equal(a.begin(), a.end(), b.begin(), b.end(), same_edge);
}

}  // namespace

bool confirm_blend_children(const HkxGraphModel& before, const HkxGraphModel& after, const HkxBehaviorEdit& e, std::string& refusal) {
  const char* mismatch = "the written file does not read back as the edit asked";
  const bool adding = e.kind == HkxBehaviorEditKind::AddBlendChild;
  if (after.states.size() != before.states.size() || after.nodes.size() != before.nodes.size() ||
      after.state_machines.size() != before.state_machines.size() || after.transitions.size() != before.transitions.size() ||
      after.events.size() != before.events.size() || after.variables.size() != before.variables.size() ||
      after.clips.size() != before.clips.size() || after.blenders.size() != before.blenders.size() ||
      after.edges.size() != before.edges.size()) {
    return refuse(refusal, mismatch);
  }
  if (!adding && e.index >= before.blend_children.size()) return refuse(refusal, mismatch);
  const std::size_t blender = adding ? e.index : before.blend_children[e.index].blender;
  if (blender >= before.blenders.size()) return refuse(refusal, mismatch);
  const HkxGraphBlender& old = before.blenders[blender];
  const std::size_t at = adding ? old.first_child + old.child_count : e.index;
  std::vector<HkxGraphBlendChild> children = before.blend_children;
  std::vector<HkxGraphBinding> bindings = before.bindings;
  std::vector<HkxGraphBlender> blenders = before.blenders;
  const auto is_child_row = [](const HkxGraphBinding& row) { return row.owner_kind == HkxGraphOwnerKind::BlendChild; };
  if (adding) {
    HkxGraphBlendChild added;
    added.blender = blender;
    added.generator_node = e.node;
    added.weight = e.real;
    added.world_from_model_weight = 0.0f;
    children.insert(children.begin() + static_cast<std::ptrdiff_t>(at), added);
    for (HkxGraphBinding& row : bindings) {
      if (is_child_row(row) && row.owner_index >= at) row.owner_index += 1;
    }
    blenders[blender].child_count += 1;
    for (std::size_t i = blender + 1; i < blenders.size(); ++i) blenders[i].first_child += 1;
  } else {
    const std::size_t position = at - old.first_child;
    children.erase(children.begin() + static_cast<std::ptrdiff_t>(at));
    std::erase_if(bindings, [&](const HkxGraphBinding& row) { return is_child_row(row) && row.owner_index == at; });
    for (HkxGraphBinding& row : bindings) {
      if (is_child_row(row) && row.owner_index > at) row.owner_index -= 1;
    }
    blenders[blender].child_count -= 1;
    for (std::size_t i = blender + 1; i < blenders.size(); ++i) blenders[i].first_child -= 1;
    if (old.index_of_sync_master_child > static_cast<std::int16_t>(position)) {
      blenders[blender].index_of_sync_master_child = static_cast<std::int16_t>(old.index_of_sync_master_child - 1);
    }
  }
  if (after.blend_children.size() != children.size() || after.bindings.size() != bindings.size()) return refuse(refusal, mismatch);
  for (std::size_t i = 0; i < blenders.size(); ++i) {
    if (!same_blender(blenders[i], after.blenders[i])) return refuse(refusal, mismatch);
  }
  for (std::size_t i = 0; i < children.size(); ++i) {
    if (!same_blend_child(children[i], after.blend_children[i])) return refuse(refusal, mismatch);
  }
  for (std::size_t i = 0; i < bindings.size(); ++i) {
    if (!same_binding(bindings[i], after.bindings[i])) return refuse(refusal, mismatch);
  }
  return same_variables(before, after, std::nullopt) ? true : refuse(refusal, mismatch);
}

namespace {

bool confirm_selector_children(const HkxGraphModel& before, const HkxGraphModel& after, const HkxBehaviorEdit& e, std::string& refusal) {
  const char* mismatch = "the written file does not read back as the edit asked";
  const bool adding = e.kind == HkxBehaviorEditKind::AddSelectorChild;
  if (after.states.size() != before.states.size() || after.nodes.size() != before.nodes.size() ||
      after.state_machines.size() != before.state_machines.size() || after.transitions.size() != before.transitions.size() ||
      after.events.size() != before.events.size() || after.variables.size() != before.variables.size() ||
      after.clips.size() != before.clips.size() || after.blenders.size() != before.blenders.size() ||
      after.blend_children.size() != before.blend_children.size() || after.bindings.size() != before.bindings.size()) {
    return refuse(refusal, mismatch);
  }
  if (!adding && e.index >= before.edges.size()) return refuse(refusal, mismatch);
  if (adding && e.node < 0) return refuse(refusal, mismatch);
  const std::size_t node = adding ? static_cast<std::size_t>(e.node) : before.edges[e.index].parent;
  std::vector<HkxGraphEdge> own;
  std::vector<HkxGraphEdge> own_after;
  std::vector<HkxGraphEdge> others;
  std::vector<HkxGraphEdge> others_after;
  for (const HkxGraphEdge& edge : before.edges) (edge.parent == node ? own : others).push_back(edge);
  for (const HkxGraphEdge& edge : after.edges) (edge.parent == node ? own_after : others_after).push_back(edge);
  if (adding) {
    own.push_back({node, e.value, HkxGraphEdgeRole::Selected, static_cast<std::int32_t>(own.size()), 0.0f, false});
  } else {
    const std::int32_t removed = before.edges[e.index].slot;
    std::erase_if(own, [&](const HkxGraphEdge& edge) { return edge.slot == removed; });
    for (HkxGraphEdge& edge : own) {
      if (edge.slot > removed) edge.slot -= 1;
    }
  }
  if (!same_edges(own, own_after) || !same_edges(others, others_after)) return refuse(refusal, mismatch);
  if (before.selectors.size() != after.selectors.size()) return refuse(refusal, mismatch);
  const std::int32_t removed_slot = adding ? -1 : before.edges[e.index].slot;
  for (std::size_t i = 0; i < before.selectors.size(); ++i) {
    const HkxGraphSelector& a = before.selectors[i];
    const HkxGraphSelector& b = after.selectors[i];
    std::size_t count = a.generator_count;
    std::int16_t selected = a.selected_generator_index;
    if (a.node == node) {
      count = adding ? count + 1 : count - 1;
      if (!adding && selected > removed_slot) selected = static_cast<std::int16_t>(selected - 1);
    }
    if (a.node != b.node || b.generator_count != count || b.selected_generator_index != selected ||
        b.null_generator_count != a.null_generator_count) {
      return refuse(refusal, mismatch);
    }
  }
  return same_variables(before, after, std::nullopt) ? true : refuse(refusal, mismatch);
}

}  // namespace

bool confirm_subtree(const HkxGraphModel& before, const HkxGraphModel& after, const std::vector<bool>& dead, std::string& refusal) {
  const char* mismatch = "the written file does not read back as the edit asked";
  const std::size_t n = before.nodes.size();
  std::vector<std::int32_t> map(n, -1);
  std::int32_t kept = 0;
  for (std::size_t i = 0; i < n; ++i) {
    if (!dead[i]) map[i] = kept++;
  }
  const auto alive = [&](std::size_t node) { return node < n && !dead[node]; };
  const auto mapped = [&](std::int32_t node) { return node < 0 || static_cast<std::size_t>(node) >= n ? node : map[static_cast<std::size_t>(node)]; };
  if (after.nodes.size() != static_cast<std::size_t>(kept) || mapped(before.root_node) != after.root_node ||
      after.events.size() != before.events.size() || after.variables.size() != before.variables.size() ||
      !same_variables(before, after, std::nullopt)) {
    return refuse(refusal, mismatch);
  }
  for (std::size_t i = 0; i < n; ++i) {
    if (dead[i]) continue;
    const HkxGraphNode& a = before.nodes[i];
    const HkxGraphNode& b = after.nodes[static_cast<std::size_t>(map[i])];
    if (a.class_name != b.class_name || a.name != b.name || a.kind != b.kind) return refuse(refusal, mismatch);
  }
  std::vector<const HkxGraphState*> states;
  for (const HkxGraphState& state : before.states) {
    if (alive(before.state_machines[state.state_machine].node)) states.push_back(&state);
  }
  std::size_t transitions = 0;
  for (const HkxGraphTransition& t : before.transitions) transitions += alive(before.state_machines[t.state_machine].node) ? 1 : 0;
  std::vector<const HkxGraphBlendChild*> children;
  for (const HkxGraphBlendChild& child : before.blend_children) {
    if (alive(before.blenders[child.blender].node)) children.push_back(&child);
  }
  std::vector<const HkxGraphEdge*> edges;
  for (const HkxGraphEdge& edge : before.edges) {
    if (alive(edge.parent)) edges.push_back(&edge);
  }
  const auto count_alive = [&](const auto& rows) {
    return static_cast<std::size_t>(std::count_if(rows.begin(), rows.end(), [&](const auto& row) { return alive(row.node); }));
  };
  const auto owner_alive = [&](const HkxGraphBinding& row) {
    switch (row.owner_kind) {
      case HkxGraphOwnerKind::StateMachine:
        return row.owner_index < before.state_machines.size() && alive(before.state_machines[row.owner_index].node);
      case HkxGraphOwnerKind::State:
        return row.owner_index < before.states.size() && alive(before.state_machines[before.states[row.owner_index].state_machine].node);
      case HkxGraphOwnerKind::Blender:
        return row.owner_index < before.blenders.size() && alive(before.blenders[row.owner_index].node);
      case HkxGraphOwnerKind::BlendChild:
        return row.owner_index < before.blend_children.size() && alive(before.blenders[before.blend_children[row.owner_index].blender].node);
      case HkxGraphOwnerKind::Clip:
        return row.owner_index < before.clips.size() && alive(before.clips[row.owner_index].node);
    }
    return true;
  };
  const std::size_t bindings = static_cast<std::size_t>(std::count_if(before.bindings.begin(), before.bindings.end(), owner_alive));
  if (after.states.size() != states.size() || after.transitions.size() != transitions || after.blend_children.size() != children.size() ||
      after.edges.size() != edges.size() || after.clips.size() != count_alive(before.clips) ||
      after.blenders.size() != count_alive(before.blenders) || after.effects.size() != count_alive(before.effects) ||
      after.bindings.size() != bindings) {
    return refuse(refusal, mismatch);
  }
  for (std::size_t i = 0; i < states.size(); ++i) {
    const HkxGraphState& a = *states[i];
    const HkxGraphState& b = after.states[i];
    if (a.state_id != b.state_id || a.name != b.name || mapped(a.generator_node) != b.generator_node ||
        a.transition_count != b.transition_count) {
      return refuse(refusal, mismatch);
    }
  }
  for (std::size_t i = 0; i < children.size(); ++i) {
    const HkxGraphBlendChild& a = *children[i];
    const HkxGraphBlendChild& b = after.blend_children[i];
    if (mapped(a.generator_node) != b.generator_node || !same_real(a.weight, b.weight) ||
        !same_real(a.world_from_model_weight, b.world_from_model_weight) || a.has_bone_weights != b.has_bone_weights ||
        a.weight_variable != b.weight_variable) {
      return refuse(refusal, mismatch);
    }
  }
  for (std::size_t i = 0; i < edges.size(); ++i) {
    const HkxGraphEdge& a = *edges[i];
    const HkxGraphEdge& b = after.edges[i];
    if (mapped(static_cast<std::int32_t>(a.parent)) != static_cast<std::int32_t>(b.parent) || mapped(a.child) != b.child ||
        a.role != b.role || a.slot != b.slot) {
      return refuse(refusal, mismatch);
    }
  }
  std::size_t clip_at = 0;
  for (const HkxGraphClip& a : before.clips) {
    if (!alive(a.node)) continue;
    const HkxGraphClip& b = after.clips[clip_at++];
    if (mapped(static_cast<std::int32_t>(a.node)) != static_cast<std::int32_t>(b.node) || a.animation != b.animation) {
      return refuse(refusal, mismatch);
    }
  }
  std::size_t blender_at = 0;
  for (const HkxGraphBlender& a : before.blenders) {
    if (!alive(a.node)) continue;
    const HkxGraphBlender& b = after.blenders[blender_at++];
    if (mapped(static_cast<std::int32_t>(a.node)) != static_cast<std::int32_t>(b.node) || a.child_count != b.child_count ||
        a.index_of_sync_master_child != b.index_of_sync_master_child || a.flags != b.flags) {
      return refuse(refusal, mismatch);
    }
  }
  std::size_t binding_at = 0;
  for (const HkxGraphBinding& a : before.bindings) {
    if (!owner_alive(a)) continue;
    const HkxGraphBinding& b = after.bindings[binding_at++];
    if (a.owner_kind != b.owner_kind || a.member_path != b.member_path || a.variable_index != b.variable_index ||
        a.bit_index != b.bit_index) {
      return refuse(refusal, mismatch);
    }
  }
  return true;
}

namespace {

bool confirm_graph(const HkxGraphModel& before, const HkxGraphModel& after, const HkxBehaviorEdit& e, std::string& refusal) {
  const char* mismatch = "the written file does not read back as the edit asked";
  if (e.kind == HkxBehaviorEditKind::SetGeneratorField) return confirm_field(before, after, e, refusal);
  if (e.kind == HkxBehaviorEditKind::AddBlendChild || e.kind == HkxBehaviorEditKind::RemoveBlendChild) {
    return confirm_blend_children(before, after, e, refusal);
  }
  if (e.kind == HkxBehaviorEditKind::AddSelectorChild || e.kind == HkxBehaviorEditKind::RemoveSelectorChild) {
    return confirm_selector_children(before, after, e, refusal);
  }
  if (e.kind == HkxBehaviorEditKind::AddState || e.kind == HkxBehaviorEditKind::RemoveState) {
    return confirm_states(before, after, e, refusal);
  }
  if (binding_edit(e.kind)) return confirm_bindings(before, after, e, refusal);
  const bool same_shape = after.states.size() == before.states.size() && after.nodes.size() == before.nodes.size() &&
                          after.state_machines.size() == before.state_machines.size() &&
                          after.transitions.size() == before.transitions.size() && after.events.size() == before.events.size() &&
                          after.clips.size() == before.clips.size() && after.bindings.size() == before.bindings.size() &&
                          after.blend_children.size() == before.blend_children.size();
  if (!same_shape) return refuse(refusal, mismatch);
  const std::size_t variables = before.variables.size();
  switch (e.kind) {
    case HkxBehaviorEditKind::AddVariable: {
      if (after.variables.size() != variables + 1) return refuse(refusal, mismatch);
      const HkxGraphVariable& added = after.variables.back();
      if (added.name != e.name || added.type != static_cast<std::int8_t>(e.flags) || added.word != 0 || added.role != 0 ||
          added.role_flags != 0 || !same_variables(before, after, std::nullopt)) {
        return refuse(refusal, mismatch);
      }
      return true;
    }
    case HkxBehaviorEditKind::RenameVariable:
      if (after.variables.size() != variables || e.index >= variables || after.variables[e.index].name != e.name ||
          !same_variables(before, after, e.index)) {
        return refuse(refusal, mismatch);
      }
      return true;
    case HkxBehaviorEditKind::RemoveVariable:
      return confirm_removed_variable(before, after, e, refusal);
    case HkxBehaviorEditKind::SetClipAnimation:
      if (after.variables.size() != variables || e.index >= after.clips.size() || after.clips[e.index].animation != e.name) {
        return refuse(refusal, mismatch);
      }
      return true;
    case HkxBehaviorEditKind::SetStartState:
      if (after.variables.size() != variables || e.state_machine >= after.state_machines.size() ||
          after.state_machines[e.state_machine].start_state_id != e.value) {
        return refuse(refusal, mismatch);
      }
      return true;
    default:
      return refuse(refusal, mismatch);
  }
}

}  // namespace

bool confirm(const HkxGraphModel& before, const HkxGraphModel& after, const HkxBehaviorEdit& e, std::string& refusal) {
  if (graph_edit(e.kind)) return confirm_graph(before, after, e, refusal);
  const char* mismatch = "the written file does not read back as the edit asked";
  if (after.states.size() != before.states.size() || after.nodes.size() != before.nodes.size() ||
      after.variables.size() != before.variables.size() || after.state_machines.size() != before.state_machines.size()) {
    return refuse(refusal, mismatch);
  }
  const bool transition_edit = e.kind == HkxBehaviorEditKind::SetTransition || e.kind == HkxBehaviorEditKind::AddTransition ||
                               e.kind == HkxBehaviorEditKind::RemoveTransition;
  if (transition_edit) {
    const auto old_run = run_of(before, e.state_machine, e.state);
    const auto new_run = run_of(after, e.state_machine, e.state);
    if (!old_run || !new_run || after.events.size() != before.events.size()) return refuse(refusal, mismatch);
    const bool added = e.kind == HkxBehaviorEditKind::AddTransition;
    const bool removed = e.kind == HkxBehaviorEditKind::RemoveTransition;
    if (removed ? new_run->second + 1 != old_run->second : new_run->second != old_run->second + (added ? 1U : 0U)) {
      return refuse(refusal, mismatch);
    }
    if (removed ? after.transitions.size() + 1 != before.transitions.size()
                : after.transitions.size() != before.transitions.size() + (added ? 1U : 0U)) {
      return refuse(refusal, mismatch);
    }
    if (!removed && (e.index >= new_run->second || !same_row(after.transitions[new_run->first + e.index], e.transition))) {
      return refuse(refusal, mismatch);
    }
    return true;
  }
  if (after.transitions.size() != before.transitions.size()) return refuse(refusal, mismatch);
  if (e.kind == HkxBehaviorEditKind::AddEvent) {
    if (after.events.size() != before.events.size() + 1 || after.events.back().name != e.name ||
        after.events.back().flags != e.flags) {
      return refuse(refusal, mismatch);
    }
    return true;
  }
  if (e.kind == HkxBehaviorEditKind::RemoveEvent) return confirm_removed_event(before, after, e, refusal);
  if (after.events.size() != before.events.size() || e.index >= after.events.size()) return refuse(refusal, mismatch);
  if (e.kind == HkxBehaviorEditKind::RenameEvent && after.events[e.index].name != e.name) return refuse(refusal, mismatch);
  if (e.kind == HkxBehaviorEditKind::SetEventFlags && after.events[e.index].flags != e.flags) return refuse(refusal, mismatch);
  return true;
}

bool confirm_added_node(const HkxGraphModel& before, const HkxGraphModel& after, const HkxBehaviorEdit& e,
                        std::string_view target_class, std::string& refusal) {
  const char* mismatch = "the written file does not contain the newly added generator node";
  const bool clip = e.kind == HkxBehaviorEditKind::AddClipNode;
  if (after.nodes.size() != before.nodes.size() + 1 || after.variables.size() != before.variables.size() ||
      after.events.size() != before.events.size() || after.states.size() != before.states.size() ||
      after.transitions.size() != before.transitions.size() || after.clips.size() != before.clips.size() + (clip ? 1U : 0U)) {
    return refuse(refusal, mismatch);
  }
  for (std::size_t i = 0; i < before.nodes.size(); ++i) {
    if (before.nodes[i].class_name != after.nodes[i].class_name || before.nodes[i].name != after.nodes[i].name) {
      return refuse(refusal, mismatch);
    }
  }
  const std::size_t added = after.nodes.size() - 1;
  if (std::string_view(after.nodes[added].class_name) != target_class || after.nodes[added].name != e.name) {
    return refuse(refusal, mismatch);
  }
  if (clip) {
    const auto found = std::find_if(after.clips.begin(), after.clips.end(), [&](const HkxGraphClip& c) { return c.node == added; });
    const ExpectedClip want = expected_clip(e);
    if (found == after.clips.end() || found->animation != want.animation || found->playback_speed != want.speed ||
        found->mode != want.mode) {
      return refuse(refusal, mismatch);
    }
  }
  if (e.kind == HkxBehaviorEditKind::AddBlenderNode) {
    const auto found = std::find_if(after.blenders.begin(), after.blenders.end(), [&](const HkxGraphBlender& b) { return b.node == added; });
    if (found == after.blenders.end() || found->index_of_sync_master_child != -1) return refuse(refusal, mismatch);
  }
  return true;
}

}
