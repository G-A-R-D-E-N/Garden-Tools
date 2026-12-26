#include "fo4/c_api_hkx_behavior.h"
#include "fo4/c_api_materials.h"
#include "fo4/c_api_lod.h"

#include "c_api_hkx_internal.hpp"
#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_json_reply.hpp"
#include "c_api_nif_internal.hpp"

#include "fo4/hkx/behavior_graph.hpp"
#include "fo4/environment/material_swap.hpp"
#include "fo4/nif/shader.hpp"
#include "fo4/lod/lod.hpp"

// --- c_api_hkx_behavior.cpp ---
namespace {

using namespace radicle_c_detail;
using fo4::hkx::HkxBehaviorDetail;
using fo4::hkx::HkxGraphModel;
using radicle_hkx_detail::need;

constexpr CopyMessages k_string{"out_bytes and out_size are required", "failed to allocate a behaviour string"};

const HkxGraphModel* model_of(const radicle_hkx* hkx, radicle_status& status) {
  return need(hkx, &radicle_hkx::graph, "behavior graph", status);
}

template <typename Row>
const Row* row_of(const radicle_hkx* hkx,
                  std::vector<Row> HkxGraphModel::*table,
                  size_t index,
                  const char* what,
                  radicle_status& status) {
  const HkxGraphModel* model = model_of(hkx, status);
  if (!model) return nullptr;
  return checked_at(model->*table, index, what, status);
}

template <typename Row>
radicle_status read_count(const radicle_hkx* hkx, std::vector<Row> HkxGraphModel::*table, size_t* out_count) {
  return guard_exceptions("unknown exception while reading behavior graph", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const HkxGraphModel* model = model_of(hkx, status);
    if (!model) return status;
    if (!out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_count is required");
    *out_count = (model->*table).size();
    return RADICLE_STATUS_OK;
  });
}

template <typename Row, typename Info, typename Fill>
radicle_status read_row(const radicle_hkx* hkx,
                        std::vector<Row> HkxGraphModel::*table,
                        size_t index,
                        const char* what,
                        Info* out_info,
                        Fill fill) {
  return guard_exceptions("unknown exception while reading behavior graph", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const Row* row = row_of(hkx, table, index, what, status);
    if (!row) return status;
    if (!out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
    Info info{};
    fill(*row, info);
    *out_info = info;
    return RADICLE_STATUS_OK;
  });
}

template <typename Row>
radicle_status read_text(const radicle_hkx* hkx,
                         std::vector<Row> HkxGraphModel::*table,
                         size_t index,
                         const char* what,
                         std::string Row::*field,
                         uint8_t** out_bytes,
                         size_t* out_size) {
  return guard_exceptions("unknown exception while reading behavior graph", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const Row* row = row_of(hkx, table, index, what, status);
    if (!row) return status;
    return copy_out_bytes(row->*field, out_bytes, out_size, k_string);
  });
}

const HkxBehaviorDetail* detail_of(const radicle_hkx* hkx, radicle_status& status) {
  return need(hkx, &radicle_hkx::behavior_detail, "behavior graph", status);
}

template <typename Row>
radicle_status detail_count(const radicle_hkx* hkx, std::vector<Row> HkxBehaviorDetail::*table, size_t* out_count) {
  return guard_exceptions("unknown exception while reading behavior graph", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const HkxBehaviorDetail* detail = detail_of(hkx, status);
    if (!detail) return status;
    if (!out_count) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_count is required");
    *out_count = (detail->*table).size();
    return RADICLE_STATUS_OK;
  });
}

template <typename Row, typename Info, typename Fill>
radicle_status detail_row(const radicle_hkx* hkx,
                          std::vector<Row> HkxBehaviorDetail::*table,
                          size_t index,
                          const char* what,
                          Info* out_info,
                          Fill fill) {
  return guard_exceptions("unknown exception while reading behavior graph", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const HkxBehaviorDetail* detail = detail_of(hkx, status);
    if (!detail) return status;
    const Row* row = checked_at(detail->*table, index, what, status);
    if (!row) return status;
    if (!out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
    Info info{};
    fill(*row, info);
    *out_info = info;
    return RADICLE_STATUS_OK;
  });
}

template <typename Row>
radicle_status detail_text(const radicle_hkx* hkx,
                           std::vector<Row> HkxBehaviorDetail::*table,
                           size_t index,
                           const char* what,
                           std::string Row::*field,
                           uint8_t** out_bytes,
                           size_t* out_size) {
  return guard_exceptions("unknown exception while reading behavior graph", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const HkxBehaviorDetail* detail = detail_of(hkx, status);
    if (!detail) return status;
    const Row* row = checked_at(detail->*table, index, what, status);
    if (!row) return status;
    return copy_out_bytes(row->*field, out_bytes, out_size, k_string);
  });
}

}  // namespace

radicle_status radicle_hkx_behavior_read_summary(const radicle_hkx* hkx, radicle_hkx_behavior_summary* out_summary) {
  return guard_exceptions("unknown exception while reading behavior graph", [&]() -> radicle_status {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const HkxGraphModel* model = model_of(hkx, status);
  if (!model) return status;
  if (!out_summary) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_summary is required");
  radicle_hkx_behavior_summary out{};
  out.root_node = model->root_node;
  out.event_count = model->events.size();
  out.variable_count = model->variables.size();
  out.node_count = model->nodes.size();
  out.state_machine_count = model->state_machines.size();
  out.state_count = model->states.size();
  out.transition_count = model->transitions.size();
  out.blender_count = model->blenders.size();
  out.blend_child_count = model->blend_children.size();
  out.clip_count = model->clips.size();
  out.binding_count = model->bindings.size();
  out.diagnostic_count = model->diagnostics.size();
  *out_summary = out;
  return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_hkx_behavior_graph_name(const radicle_hkx* hkx, uint8_t** out_bytes, size_t* out_size) {
  return guard_exceptions("unknown exception while reading behavior graph", [&]() -> radicle_status {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const HkxGraphModel* model = model_of(hkx, status);
  if (!model) return status;
  return radicle_c_detail::copy_out_bytes(model->graph_name, out_bytes, out_size, k_string);
  });
}

radicle_status radicle_hkx_behavior_diagnostic(const radicle_hkx* hkx,  size_t index,  uint8_t** out_bytes, 
    size_t* out_size) {
  return guard_exceptions("unknown exception while reading behavior graph", [&]() -> radicle_status {
  clear_error();
  radicle_status status = RADICLE_STATUS_OK;
  const HkxGraphModel* model = model_of(hkx, status);
  if (!model) return status;
  if (index >= model->diagnostics.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "diagnostic index is out of range");
  return radicle_c_detail::copy_out_bytes(model->diagnostics[index], out_bytes, out_size, k_string);
  });
}

radicle_status radicle_hkx_behavior_event_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_event_info* out_info) {
  return read_row(hkx, &HkxGraphModel::events, index, "event", out_info,
                  [](const fo4::hkx::HkxGraphEvent& row, radicle_hkx_behavior_event_info& info) {
                    info.flags = row.flags;
                  });
}

radicle_status radicle_hkx_behavior_event_name(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_text(hkx, &HkxGraphModel::events, index, "event", &fo4::hkx::HkxGraphEvent::name, out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_variable_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_variable_info* out_info) {
  return read_row(hkx, &HkxGraphModel::variables, index, "variable", out_info,
                  [](const fo4::hkx::HkxGraphVariable& row, radicle_hkx_behavior_variable_info& info) {
                    info.type = row.type;
                    info.role = row.role;
                    info.role_flags = row.role_flags;
                    info.word = row.word;
                    info.int_value = row.int_value;
                    info.real_value = row.real_value;
                    info.has_vector = row.has_vector ? 1 : 0;
                    for (size_t lane = 0; lane < 4; ++lane) info.vector[lane] = row.vector[lane];
                  });
}

radicle_status radicle_hkx_behavior_variable_name(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_text(hkx, &HkxGraphModel::variables, index, "variable", &fo4::hkx::HkxGraphVariable::name, out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_node_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_node_info* out_info) {
  return read_row(hkx, &HkxGraphModel::nodes, index, "node", out_info,
                  [](const fo4::hkx::HkxGraphNode& row, radicle_hkx_behavior_node_info& info) {
                    info.object = row.object;
                    info.kind = static_cast<int32_t>(row.kind);
                    info.kind_index = row.kind_index;
                  });
}

radicle_status radicle_hkx_behavior_node_name(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_text(hkx, &HkxGraphModel::nodes, index, "node", &fo4::hkx::HkxGraphNode::name, out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_node_class(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_text(hkx, &HkxGraphModel::nodes, index, "node", &fo4::hkx::HkxGraphNode::class_name, out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_state_machine_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_state_machine_info* out_info) {
  return read_row(hkx, &HkxGraphModel::state_machines, index, "state machine", out_info,
                  [](const fo4::hkx::HkxGraphStateMachine& row, radicle_hkx_behavior_state_machine_info& info) {
                    info.node = row.node;
                    info.start_state_id = row.start_state_id;
                    info.change_event_id = row.change_event_id;
                    info.return_to_previous_event_id = row.return_to_previous_event_id;
                    info.random_transition_event_id = row.random_transition_event_id;
                    info.next_higher_event_id = row.next_higher_event_id;
                    info.next_lower_event_id = row.next_lower_event_id;
                    info.sync_variable_index = row.sync_variable_index;
                    info.start_state_mode = row.start_state_mode;
                    info.self_transition_mode = row.self_transition_mode;
                    info.first_state = row.first_state;
                    info.state_count = row.state_count;
                    info.first_wildcard = row.first_wildcard;
                    info.wildcard_count = row.wildcard_count;
                  });
}

radicle_status radicle_hkx_behavior_state_machine_has_start_state_selector(const radicle_hkx* hkx,
    size_t index, uint8_t* out_has_selector) {
  return guard_exceptions("unknown exception while reading behavior graph", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = row_of(hkx, &HkxGraphModel::state_machines, index, "state machine", status);
    if (!row) return status;
    if (!out_has_selector) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_has_selector is required");
    *out_has_selector = row->has_start_state_selector ? 1u : 0u;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_hkx_behavior_state_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_state_info* out_info) {
  return read_row(hkx, &HkxGraphModel::states, index, "state", out_info,
                  [](const fo4::hkx::HkxGraphState& row, radicle_hkx_behavior_state_info& info) {
                    info.state_machine = row.state_machine;
                    info.state_id = row.state_id;
                    info.probability = row.probability;
                    info.enable = row.enable ? 1 : 0;
                    info.generator_node = row.generator_node;
                    info.first_transition = row.first_transition;
                    info.transition_count = row.transition_count;
                  });
}

radicle_status radicle_hkx_behavior_state_name(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_text(hkx, &HkxGraphModel::states, index, "state", &fo4::hkx::HkxGraphState::name, out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_notify_count(const radicle_hkx* hkx, size_t* out_count) {
  return read_count(hkx, &HkxGraphModel::notifies, out_count);
}

radicle_status radicle_hkx_behavior_notify_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_notify_info* out_info) {
  return read_row(hkx, &HkxGraphModel::notifies, index, "notify event", out_info,
                  [](const fo4::hkx::HkxGraphNotify& row, radicle_hkx_behavior_notify_info& info) {
                    info.state = row.state;
                    info.exit = row.exit ? 1 : 0;
                    info.event_id = row.event_id;
                  });
}

radicle_status radicle_hkx_behavior_notify_payload(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_text(hkx, &HkxGraphModel::notifies, index, "notify event", &fo4::hkx::HkxGraphNotify::payload, out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_transition_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_transition_info* out_info) {
  return read_row(hkx, &HkxGraphModel::transitions, index, "transition", out_info,
                  [](const fo4::hkx::HkxGraphTransition& row, radicle_hkx_behavior_transition_info& info) {
                    info.state_machine = row.state_machine;
                    info.state = row.state;
                    info.event_id = row.event_id;
                    info.to_state_id = row.to_state_id;
                    info.from_nested_state_id = row.from_nested_state_id;
                    info.to_nested_state_id = row.to_nested_state_id;
                    info.priority = row.priority;
                    info.flags = row.flags;
                    info.trigger_enter_event_id = row.trigger_interval.enter_event_id;
                    info.trigger_exit_event_id = row.trigger_interval.exit_event_id;
                    info.trigger_enter_time = row.trigger_interval.enter_time;
                    info.trigger_exit_time = row.trigger_interval.exit_time;
                    info.initiate_enter_event_id = row.initiate_interval.enter_event_id;
                    info.initiate_exit_event_id = row.initiate_interval.exit_event_id;
                    info.initiate_enter_time = row.initiate_interval.enter_time;
                    info.initiate_exit_time = row.initiate_interval.exit_time;
                    info.effect_node = row.effect_node;
                    info.condition_kind = static_cast<int32_t>(row.condition_kind);
                  });
}

radicle_status radicle_hkx_behavior_transition_condition(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_text(hkx, &HkxGraphModel::transitions, index, "transition", &fo4::hkx::HkxGraphTransition::condition, out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_transition_condition_class(const radicle_hkx* hkx, size_t index,
    uint8_t** out_bytes, size_t* out_size) {
  return read_text(hkx, &HkxGraphModel::transitions, index, "transition", &fo4::hkx::HkxGraphTransition::condition_class, out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_blender_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_blender_info* out_info) {
  return read_row(hkx, &HkxGraphModel::blenders, index, "blender", out_info,
                  [](const fo4::hkx::HkxGraphBlender& row, radicle_hkx_behavior_blender_info& info) {
                    info.node = row.node;
                    info.blend_parameter = row.blend_parameter;
                    info.min_cyclic_blend_parameter = row.min_cyclic_blend_parameter;
                    info.max_cyclic_blend_parameter = row.max_cyclic_blend_parameter;
                    info.index_of_sync_master_child = row.index_of_sync_master_child;
                    info.flags = row.flags;
                    info.parametric = row.parametric ? 1 : 0;
                    info.subtract_last_child = row.subtract_last_child ? 1 : 0;
                    info.blend_parameter_variable = row.blend_parameter_variable;
                    info.resolved = row.resolved ? 1 : 0;
                    info.first_child = row.first_child;
                    info.child_count = row.child_count;
                  });
}

radicle_status radicle_hkx_behavior_blend_child_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_blend_child_info* out_info) {
  return read_row(hkx, &HkxGraphModel::blend_children, index, "blend child", out_info,
                  [](const fo4::hkx::HkxGraphBlendChild& row, radicle_hkx_behavior_blend_child_info& info) {
                    info.blender = row.blender;
                    info.generator_node = row.generator_node;
                    info.weight = row.weight;
                    info.world_from_model_weight = row.world_from_model_weight;
                    info.has_bone_weights = row.has_bone_weights ? 1 : 0;
                    info.weight_variable = row.weight_variable;
                    info.contribution = row.contribution;
                  });
}

radicle_status radicle_hkx_behavior_clip_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_clip_info* out_info) {
  return read_row(hkx, &HkxGraphModel::clips, index, "clip", out_info,
                  [](const fo4::hkx::HkxGraphClip& row, radicle_hkx_behavior_clip_info& info) {
                    info.node = row.node;
                    info.mode = row.mode;
                    info.flags = row.flags;
                    info.start_time = row.start_time;
                    info.playback_speed = row.playback_speed;
                    info.crop_start = row.crop_start;
                    info.crop_end = row.crop_end;
                    info.enforced_duration = row.enforced_duration;
                    info.trigger_count = row.triggers.size();
                  });
}

radicle_status radicle_hkx_behavior_clip_animation_binding_index(const radicle_hkx* hkx,
    size_t index, int32_t* out_index) {
  return guard_exceptions("unknown exception while reading behavior graph", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = row_of(hkx, &HkxGraphModel::clips, index, "clip", status);
    if (!row) return status;
    if (!out_index) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_index is required");
    *out_index = row->animation_binding_index;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_hkx_behavior_clip_animation(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_text(hkx, &HkxGraphModel::clips, index, "clip", &fo4::hkx::HkxGraphClip::animation, out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_clip_bundle(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_text(hkx, &HkxGraphModel::clips, index, "clip", &fo4::hkx::HkxGraphClip::animation_bundle, out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_clip_trigger_read_info(const radicle_hkx* hkx, size_t clip, size_t trigger,
    radicle_hkx_behavior_clip_trigger_info* out_info) {
  return guard_exceptions("unknown exception while reading behavior graph", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = row_of(hkx, &HkxGraphModel::clips, clip, "clip", status);
    if (!row) return status;
    if (trigger >= row->triggers.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "trigger index is out of range");
    if (!out_info) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_info is required");
    const fo4::hkx::HkxGraphClipTrigger& source = row->triggers[trigger];
    radicle_hkx_behavior_clip_trigger_info info{};
    info.local_time = source.local_time;
    info.event_id = source.event_id;
    info.relative_to_end_of_clip = source.relative_to_end_of_clip ? 1 : 0;
    info.acyclic = source.acyclic ? 1 : 0;
    info.is_annotation = source.is_annotation ? 1 : 0;
    *out_info = info;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_hkx_behavior_effect_count(const radicle_hkx* hkx, size_t* out_count) {
  return read_count(hkx, &HkxGraphModel::effects, out_count);
}

radicle_status radicle_hkx_behavior_effect_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_effect_info* out_info) {
  return read_row(hkx, &HkxGraphModel::effects, index, "effect", out_info,
                  [](const fo4::hkx::HkxGraphEffect& row, radicle_hkx_behavior_effect_info& info) {
                    info.node = row.node;
                    info.duration = row.duration;
                    info.start_fraction = row.start_fraction;
                    info.flags = row.flags;
                    info.end_mode = row.end_mode;
                    info.blend_curve = row.blend_curve;
                  });
}

radicle_status radicle_hkx_behavior_binding_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_binding_info* out_info) {
  return read_row(hkx, &HkxGraphModel::bindings, index, "binding", out_info,
                  [](const fo4::hkx::HkxGraphBinding& row, radicle_hkx_behavior_binding_info& info) {
                    info.owner_kind = static_cast<int32_t>(row.owner_kind);
                    info.owner_index = row.owner_index;
                    info.variable_index = row.variable_index;
                    info.bit_index = row.bit_index;
                    info.binding_type = row.binding_type;
                  });
}

radicle_status radicle_hkx_behavior_edge_count(const radicle_hkx* hkx, size_t* out_count) {
  return read_count(hkx, &HkxGraphModel::edges, out_count);
}

radicle_status radicle_hkx_behavior_edge_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_edge_info* out_info) {
  return read_row(hkx, &HkxGraphModel::edges, index, "edge", out_info,
                  [](const fo4::hkx::HkxGraphEdge& row, radicle_hkx_behavior_edge_info& info) {
                    info.parent = row.parent;
                    info.child = row.child;
                    info.role = static_cast<int32_t>(row.role);
                    info.slot = row.slot;
                    info.weight = row.weight;
                    info.has_bone_weights = row.has_bone_weights ? 1 : 0;
                  });
}

radicle_status radicle_hkx_behavior_binding_member_path(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_text(hkx, &HkxGraphModel::bindings, index, "binding", &fo4::hkx::HkxGraphBinding::member_path, out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_sequence_count(const radicle_hkx* hkx, size_t* out_count) {
  return read_count(hkx, &HkxGraphModel::sequences, out_count);
}

radicle_status radicle_hkx_behavior_sequence_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_sequence_info* out_info) {
  return read_row(hkx, &HkxGraphModel::sequences, index, "sequence", out_info,
                  [](const fo4::hkx::HkxGraphSequence& row, radicle_hkx_behavior_sequence_info& info) {
                    info.node = row.node;
                    info.blend_mode_function = row.blend_mode_function;
                    info.percent = row.percent;
                    info.use_time_percentage = row.use_time_percentage;
                    info.time_percent = row.time_percent;
                  });
}

radicle_status radicle_hkx_behavior_sequence_name(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return read_text(hkx, &HkxGraphModel::sequences, index, "sequence", &fo4::hkx::HkxGraphSequence::sequence, out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_reference_count(const radicle_hkx* hkx, size_t* out_count) {
  return read_count(hkx, &HkxGraphModel::behavior_references, out_count);
}

radicle_status radicle_hkx_behavior_reference_name(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return guard_exceptions("unknown exception while reading behavior graph", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const HkxGraphModel* model = model_of(hkx, status);
    if (!model) return status;
    const std::string* row = checked_at(model->behavior_references, index, "behavior reference", status);
    if (!row) return status;
    return copy_out_bytes(*row, out_bytes, out_size, k_string);
  });
}

radicle_status radicle_hkx_behavior_selector_count(const radicle_hkx* hkx, size_t* out_count) {
  return read_count(hkx, &HkxGraphModel::selectors, out_count);
}

radicle_status radicle_hkx_behavior_selector_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_selector_info* out_info) {
  return read_row(hkx, &HkxGraphModel::selectors, index, "selector", out_info,
                  [](const fo4::hkx::HkxGraphSelector& row, radicle_hkx_behavior_selector_info& info) {
                    info.node = row.node;
                    info.selected_generator_index = row.selected_generator_index;
                    info.generator_count = row.generator_count;
                    info.null_generator_count = row.null_generator_count;
                    info.has_index_selector = row.has_index_selector ? 1 : 0;
                    info.selected_index_can_change_after_activate = row.selected_index_can_change_after_activate ? 1 : 0;
                    info.generator_changed_transition_effect = row.generator_changed_transition_effect;
                  });
}

radicle_status radicle_hkx_behavior_clip_trigger_payload(const radicle_hkx* hkx, size_t clip, size_t trigger,
    uint8_t** out_bytes, size_t* out_size) {
  return guard_exceptions("unknown exception while reading behavior graph", [&]() -> radicle_status {
    clear_error();
    radicle_status status = RADICLE_STATUS_OK;
    const auto* row = row_of(hkx, &HkxGraphModel::clips, clip, "clip", status);
    if (!row) return status;
    if (trigger >= row->triggers.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "trigger index is out of range");
    return copy_out_bytes(row->triggers[trigger].payload, out_bytes, out_size, k_string);
  });
}

radicle_status radicle_hkx_behavior_modifier_count(const radicle_hkx* hkx, size_t* out_count) {
  return detail_count(hkx, &HkxBehaviorDetail::modifiers, out_count);
}

radicle_status radicle_hkx_behavior_modifier_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_modifier_info* out_info) {
  return detail_row(hkx, &HkxBehaviorDetail::modifiers, index, "modifier", out_info,
                    [](const fo4::hkx::HkxBehaviorModifier& row, radicle_hkx_behavior_modifier_info& info) {
                      info.object = row.object;
                      info.decoded = row.decoded ? 1 : 0;
                      info.enable = row.enable ? 1 : 0;
                    });
}

radicle_status radicle_hkx_behavior_modifier_name(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return detail_text(hkx, &HkxBehaviorDetail::modifiers, index, "modifier", &fo4::hkx::HkxBehaviorModifier::name,
                     out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_modifier_class(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return detail_text(hkx, &HkxBehaviorDetail::modifiers, index, "modifier", &fo4::hkx::HkxBehaviorModifier::class_name,
                     out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_modifier_link_count(const radicle_hkx* hkx, size_t* out_count) {
  return detail_count(hkx, &HkxBehaviorDetail::links, out_count);
}

radicle_status radicle_hkx_behavior_modifier_link_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_modifier_link_info* out_info) {
  return detail_row(hkx, &HkxBehaviorDetail::links, index, "modifier link", out_info,
                    [](const fo4::hkx::HkxBehaviorModifierLink& row, radicle_hkx_behavior_modifier_link_info& info) {
                      info.owner_kind = static_cast<int32_t>(row.owner_kind);
                      info.owner_index = row.owner_index;
                      info.modifier = row.modifier;
                      info.slot = row.slot;
                    });
}

radicle_status radicle_hkx_behavior_modifier_link_member(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return detail_text(hkx, &HkxBehaviorDetail::links, index, "modifier link", &fo4::hkx::HkxBehaviorModifierLink::member,
                     out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_modifier_field_count(const radicle_hkx* hkx, size_t* out_count) {
  return detail_count(hkx, &HkxBehaviorDetail::fields, out_count);
}

radicle_status radicle_hkx_behavior_modifier_field_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_modifier_field_info* out_info) {
  return detail_row(hkx, &HkxBehaviorDetail::fields, index, "modifier field", out_info,
                    [](const fo4::hkx::HkxBehaviorModifierField& row, radicle_hkx_behavior_modifier_field_info& info) {
                      info.modifier = row.modifier;
                      info.kind = static_cast<int32_t>(row.kind);
                      info.integer = row.integer;
                      for (size_t lane = 0; lane < 4; ++lane) info.real[lane] = row.real[lane];
                    });
}

radicle_status radicle_hkx_behavior_modifier_field_path(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return detail_text(hkx, &HkxBehaviorDetail::fields, index, "modifier field", &fo4::hkx::HkxBehaviorModifierField::path,
                     out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_modifier_field_text(const radicle_hkx* hkx, size_t index, uint8_t** out_bytes,
    size_t* out_size) {
  return detail_text(hkx, &HkxBehaviorDetail::fields, index, "modifier field", &fo4::hkx::HkxBehaviorModifierField::text,
                     out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_modifier_binding_count(const radicle_hkx* hkx, size_t* out_count) {
  return detail_count(hkx, &HkxBehaviorDetail::bindings, out_count);
}

radicle_status radicle_hkx_behavior_modifier_binding_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_modifier_binding_info* out_info) {
  return detail_row(hkx, &HkxBehaviorDetail::bindings, index, "modifier binding", out_info,
                    [](const fo4::hkx::HkxBehaviorModifierBinding& row,
                       radicle_hkx_behavior_modifier_binding_info& info) {
                      info.modifier = row.modifier;
                      info.variable_index = row.variable_index;
                      info.bit_index = row.bit_index;
                      info.binding_type = row.binding_type;
                    });
}

radicle_status radicle_hkx_behavior_modifier_binding_member_path(const radicle_hkx* hkx, size_t index,
    uint8_t** out_bytes, size_t* out_size) {
  return detail_text(hkx, &HkxBehaviorDetail::bindings, index, "modifier binding",
                     &fo4::hkx::HkxBehaviorModifierBinding::member_path, out_bytes, out_size);
}

radicle_status radicle_hkx_behavior_effect_mode_count(const radicle_hkx* hkx, size_t* out_count) {
  return detail_count(hkx, &HkxBehaviorDetail::effect_modes, out_count);
}

radicle_status radicle_hkx_behavior_effect_mode_read_info(const radicle_hkx* hkx, size_t index,
    radicle_hkx_behavior_effect_mode_info* out_info) {
  return detail_row(hkx, &HkxBehaviorDetail::effect_modes, index, "effect mode", out_info,
                    [](const fo4::hkx::HkxBehaviorEffectMode& row, radicle_hkx_behavior_effect_mode_info& info) {
                      info.node = row.node;
                      info.self_transition_mode = row.self_transition_mode;
                      info.event_mode = row.event_mode;
                    });
}

radicle_status radicle_hkx_inspect_behavior(const uint8_t* bytes, size_t size, size_t limit, uint8_t** out_json,
    size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!bytes || size == 0 || !out_json || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and every output are required");
  }
  return guard_exceptions("unknown exception while inspecting a behaviour", [&]() -> radicle_status {
    fo4::hkx::HkxPackfile packfile;
    fo4::hkx::HkxBehaviorGraph graph;
    auto status = fo4::hkx::read_packfile(as_bytes(bytes, size), packfile);
    if (status == fo4::hkx::HkxStatus::Ok) status = fo4::hkx::inspect_behavior(packfile, limit, graph);
    if (status != fo4::hkx::HkxStatus::Ok) {
      const auto message = "behavior inspection failed, HkxStatus " + std::to_string(static_cast<int>(status));
      return fail(RADICLE_STATUS_PARSE_ERROR, message.c_str());
    }
    auto nodes = nlohmann::json::array();
    for (const auto& node : graph.nodes) {
      nodes.push_back({{"object", node.object},
                       {"class_name", node.class_name},
                       {"offset", node.offset},
                       {"size", node.size},
                       {"layout_known", node.layout_known},
                       {"references_out", node.references_out},
                       {"references_in", node.references_in}});
    }
    auto links = nlohmann::json::array();
    for (const auto& link : graph.links) {
      links.push_back({{"from", link.from}, {"to", link.to}, {"member", link.member}});
    }
    return copy_json({{"object_count", graph.object_count},
                      {"matched", graph.matched},
                      {"classes", graph.classes},
                      {"nodes", std::move(nodes)},
                      {"links", std::move(links)},
                      {"diagnostics", graph.diagnostics}},
                     out_json, out_size);
  });
}

// --- c_api_materials.cpp ---
namespace {

using namespace radicle_c_env_detail;

struct SwapHolder {
  radicle_material_swap view{};
  std::vector<fo4::env::MaterialSubstitution> data;
  std::vector<radicle_material_substitution> substitutions;
};

struct ResolvedHolder {
  radicle_resolved_material view{};
  fo4::material::ResolvedMaterial value;
  std::vector<const char*> textures;
  std::vector<const char*> warnings;
};

radicle_resolved_material_source c_source(fo4::material::ResolvedMaterial::Source source) {
  using Source = fo4::material::ResolvedMaterial::Source;
  switch (source) {
    case Source::bgsm:
      return RADICLE_RESOLVED_MATERIAL_SOURCE_BGSM;
    case Source::bgem:
      return RADICLE_RESOLVED_MATERIAL_SOURCE_BGEM;
    case Source::nif_only:
      break;
  }
  return RADICLE_RESOLVED_MATERIAL_SOURCE_NIF_ONLY;
}

radicle_resolved_alpha_mode c_alpha_mode(fo4::material::AlphaMode mode) {
  switch (mode) {
    case fo4::material::AlphaMode::test:
      return RADICLE_RESOLVED_ALPHA_MODE_TEST;
    case fo4::material::AlphaMode::blend:
      return RADICLE_RESOLVED_ALPHA_MODE_BLEND;
    case fo4::material::AlphaMode::opaque:
      break;
  }
  return RADICLE_RESOLVED_ALPHA_MODE_OPAQUE;
}

void fill_view(ResolvedHolder& holder) {
  const auto& v = holder.value;
  auto& c = holder.view;
  holder.textures.clear();
  for (const auto& texture : v.textures) holder.textures.push_back(texture.c_str());
  holder.warnings.clear();
  for (const auto& warning : v.warnings) holder.warnings.push_back(warning.c_str());
  c.source = c_source(v.source);
  c.nif_material_path = v.nif_material_path.c_str();
  c.material_path = v.material_path.c_str();
  c.textures = holder.textures.data();
  c.texture_count = holder.textures.size();
  c.alpha_mode = c_alpha_mode(v.alpha_mode);
  c.alpha_threshold = v.alpha_threshold;
  c.blend_src = static_cast<uint8_t>(v.blend_src);
  c.blend_dst = static_cast<uint8_t>(v.blend_dst);
  c.alpha = v.alpha;
  c.two_sided = v.two_sided ? 1 : 0;
  c.has_glow = v.has_glow ? 1 : 0;
  c.has_wet = v.has_wet ? 1 : 0;
  c.uv_offset[0] = v.uv_offset[0];
  c.uv_offset[1] = v.uv_offset[1];
  c.uv_scale[0] = v.uv_scale[0];
  c.uv_scale[1] = v.uv_scale[1];
  c.emissive = {v.emissive.r, v.emissive.g, v.emissive.b};
  c.emissive_mult = v.emissive_mult;
  c.swapped = v.swapped ? 1 : 0;
  set_optional(v.color_remapping_index, c.has_color_remapping_index, c.color_remapping_index);
  c.warnings = holder.warnings.empty() ? nullptr : holder.warnings.data();
  c.warning_count = holder.warnings.size();
  c.internal = &holder;
}

const fo4::nif::Shape* resolve_target(const radicle_nif* nif, size_t shape_index, const radicle_assets* assets,
                                      radicle_status& status) {
  if (nif == nullptr || assets == nullptr) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and assets are required");
    return nullptr;
  }
  if (shape_index >= nif->shapes.size()) {
    status = fail(RADICLE_STATUS_INVALID_ARGUMENT, "shape index is out of range");
    return nullptr;
  }
  status = RADICLE_STATUS_OK;
  return &nif->shapes[shape_index];
}

}  // namespace

extern "C" {

radicle_status radicle_material_swap_decode(const radicle_env* env, const radicle_record* record,
    radicle_material_swap** out_swap) {
  return guarded(env, record, out_swap, "unknown exception while decoding MSWP", [&](SwapHolder& h) {
    h.data = fo4::env::decode_material_swap(env->value, *to_ref(record));
    for (const auto& s : h.data) {
      radicle_material_substitution c{};
      c.original_material = stored_text(*env, s.original_material);
      c.replacement_material = stored_text(*env, s.replacement_material);
      set_optional(s.color_remapping_index, c.has_color_remapping_index, c.color_remapping_index);
      h.substitutions.push_back(c);
    }
    h.view.substitutions = data_or_null(h.substitutions);
    h.view.substitution_count = h.substitutions.size();
  });
}

void radicle_material_swap_free(radicle_material_swap* swap) {
  clear_error();
  free_holder<SwapHolder>(swap);
}

radicle_status radicle_placed_reference_material_swap(const radicle_env* env, const radicle_record* record,
    radicle_form_key* out_swap) {
  return guarded(env, record, out_swap, "unknown exception while reading XMSP", [&](radicle_form_key& out) {
    out = to_c_key(*env, fo4::env::placed_material_swap(env->value, *to_ref(record)));
  });
}

radicle_status radicle_record_primary_model_material_swap(const radicle_env* env, const radicle_record* record,
    radicle_form_key* out_swap) {
  return guarded(env, record, out_swap, "unknown exception while reading the model material swap",
                 [&](radicle_form_key& out) {
    out = to_c_key(*env, fo4::env::primary_model_material_swap(env->value, *to_ref(record)));
  });
}

radicle_status radicle_record_primary_model_color_remapping_index(const radicle_env* env,
    const radicle_record* record, float* out_index) {
  return guarded(env, record, out_index, "unknown exception while reading the model color remapping index",
                 [&](float& out) -> radicle_status {
    const auto index = fo4::env::primary_model_color_remapping_index(env->value, *to_ref(record));
    if (!index) return fail(RADICLE_STATUS_NOT_FOUND, "the primary model has no color remapping index");
    out = *index;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_material_resolve(const radicle_nif* nif,  size_t shape_index,  const radicle_assets* assets, 
    radicle_resolved_material** out_material) {
  clear_error();
  if (out_material == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_material is required");
  *out_material = nullptr;
  radicle_status status = RADICLE_STATUS_OK;
  const auto* shape = resolve_target(nif, shape_index, assets, status);
  if (shape == nullptr) return status;
  return guarded("unknown exception while resolving a material", [&] {
    auto holder = std::make_unique<ResolvedHolder>();
    holder->value = fo4::material::resolve_material(nif->file, *shape, assets->value);
    fill_view(*holder);
    *out_material = &holder.release()->view;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_resolved_material_apply_swap(radicle_resolved_material* material,  const radicle_nif* nif, 
    size_t shape_index,  const radicle_assets* assets,  const radicle_material_swap* swap,  int32_t* out_applied) {
  clear_error();
  if (!radicle_c_detail::all_present(material, swap, out_applied))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "material, swap and out_applied are required");
  if (swap->substitution_count != 0 && swap->substitutions == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swap has a count but no substitutions");
  }
  radicle_status status = RADICLE_STATUS_OK;
  const auto* shape = resolve_target(nif, shape_index, assets, status);
  if (shape == nullptr) return status;
  *out_applied = 0;
  return guarded("unknown exception while applying a material swap", [&] {
    std::vector<fo4::env::MaterialSubstitution> substitutions;
    for (size_t i = 0; i < swap->substitution_count; ++i) {
      const auto& s = swap->substitutions[i];
      if (s.original_material == nullptr) continue;
      fo4::env::MaterialSubstitution c{s.original_material, std::nullopt, std::nullopt};
      if (s.replacement_material != nullptr) c.replacement_material = std::string_view(s.replacement_material);
      if (s.has_color_remapping_index != 0) c.color_remapping_index = s.color_remapping_index;
      substitutions.push_back(c);
    }
    auto& holder = *static_cast<ResolvedHolder*>(material->internal);
    *out_applied = fo4::material::apply_material_swap(holder.value, nif->file, *shape, assets->value, substitutions) ? 1 : 0;
    fill_view(holder);
    return RADICLE_STATUS_OK;
  });
}

void radicle_resolved_material_free(radicle_resolved_material* material) {
  clear_error();
  free_holder<ResolvedHolder>(material);
}

}  // extern "C"

// --- c_api_lod_settings.cpp ---
extern "C" {

radicle_status radicle_lod_settings_read(const uint8_t* bytes, size_t size, int32_t* out_southwest_x,
    int32_t* out_southwest_y, int32_t* out_stride, int32_t* out_level_min, int32_t* out_level_max) {
  clear_error();
  zero_outs(out_southwest_x, out_southwest_y, out_stride, out_level_min, out_level_max);
  if (!bytes || size == 0 || !out_southwest_x || !out_southwest_y || !out_stride || !out_level_min || !out_level_max) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size and every output are required");
  }
  return guard_exceptions("unknown exception", [&] {
    try {
      const auto settings = fo4::lod::parse_lod_settings(as_bytes(bytes, size));
      *out_southwest_x = settings.southwest_x;
      *out_southwest_y = settings.southwest_y;
      *out_stride = settings.stride;
      *out_level_min = settings.level_min;
      *out_level_max = settings.level_max;
      return RADICLE_STATUS_OK;
    } catch (const fo4::lod::LodError& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

}
