#include "c_api_hkx_edit_internal.hpp"

#include "fo4/hkx/behavior_graph.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>

namespace {

using namespace radicle_c_detail;
using radicle_hkx_edit::Json;
namespace hkx = fo4::hkx;

constexpr std::array<const char*, 4> k_condition_kinds{"none", "expression", "string", "other"};

Json interval_json(const hkx::HkxGraphTimeInterval& interval) {
  return {{"enter_event_id", interval.enter_event_id}, {"exit_event_id", interval.exit_event_id},
          {"enter_time", interval.enter_time}, {"exit_time", interval.exit_time}};
}

Json transition_json(std::size_t index, const hkx::HkxGraphTransition& t) {
  const auto kind = static_cast<std::size_t>(t.condition_kind);
  return {{"index", index}, {"state_machine", t.state_machine}, {"state", t.state}, {"event_id", t.event_id},
          {"to_state_id", t.to_state_id}, {"from_nested_state_id", t.from_nested_state_id},
          {"to_nested_state_id", t.to_nested_state_id}, {"priority", t.priority}, {"flags", t.flags},
          {"trigger_interval", interval_json(t.trigger_interval)}, {"initiate_interval", interval_json(t.initiate_interval)},
          {"effect_node", t.effect_node},
          {"condition_kind", k_condition_kinds[kind < k_condition_kinds.size() ? kind : k_condition_kinds.size() - 1]},
          {"condition", t.condition}, {"condition_class", t.condition_class}};
}

template <class Rows, class Emit>
Json table_json(const Rows& rows, Emit emit) {
  auto out = Json::array();
  for (const auto& row : rows) out.push_back(emit(row));
  return out;
}

Json authoring_json(const hkx::HkxGraphModel& model) {
  auto transitions = Json::array();
  for (std::size_t i = 0; i < model.transitions.size(); ++i) transitions.push_back(transition_json(i, model.transitions[i]));
  return {
      {"graph_name", model.graph_name},
      {"root_node", model.root_node},
      {"events", table_json(model.events, [](const auto& e) { return Json{{"name", e.name}, {"flags", e.flags}}; })},
      {"variables", table_json(model.variables, [](const auto& v) { return Json{{"name", v.name}, {"type", v.type}}; })},
      {"nodes", table_json(model.nodes,
                           [](const auto& n) {
                             return Json{{"name", n.name}, {"class_name", n.class_name}, {"kind", static_cast<int>(n.kind)}};
                           })},
      {"state_machines", table_json(model.state_machines,
                                    [](const auto& m) {
                                      return Json{{"node", m.node},
                                                  {"start_state_id", m.start_state_id},
                                                  {"start_state_mode", m.start_state_mode},
                                                  {"change_event_id", m.change_event_id},
                                                  {"sync_variable_index", m.sync_variable_index},
                                                  {"first_state", m.first_state},
                                                  {"state_count", m.state_count},
                                                  {"first_wildcard", m.first_wildcard},
                                                  {"wildcard_count", m.wildcard_count}};
                                    })},
      {"states", table_json(model.states,
                            [](const auto& s) {
                              return Json{{"state_machine", s.state_machine},   {"name", s.name},
                                          {"state_id", s.state_id},             {"generator_node", s.generator_node},
                                          {"enable", s.enable},                 {"first_transition", s.first_transition},
                                          {"transition_count", s.transition_count}};
                            })},
      {"transitions", std::move(transitions)},
      {"clips", table_json(model.clips,
                           [](const auto& c) {
                             return Json{{"node", c.node},
                                         {"animation", c.animation},
                                         {"mode", c.mode},
                                         {"flags", c.flags},
                                         {"start_time", c.start_time},
                                         {"playback_speed", c.playback_speed},
                                         {"crop_start", c.crop_start},
                                         {"crop_end", c.crop_end},
                                         {"enforced_duration", c.enforced_duration}};
                           })},
      {"blenders", table_json(model.blenders,
                              [](const auto& b) {
                                return Json{{"node", b.node},
                                            {"first_child", b.first_child},
                                            {"child_count", b.child_count},
                                            {"blend_parameter", b.blend_parameter},
                                            {"min_cyclic_blend_parameter", b.min_cyclic_blend_parameter},
                                            {"max_cyclic_blend_parameter", b.max_cyclic_blend_parameter},
                                            {"index_of_sync_master_child", b.index_of_sync_master_child}};
                              })},
      {"blend_children", table_json(model.blend_children,
                                    [](const auto& c) {
                                      return Json{{"blender", c.blender},
                                                  {"generator_node", c.generator_node},
                                                  {"weight", c.weight},
                                                  {"world_from_model_weight", c.world_from_model_weight}};
                                    })},
      {"edges", table_json(model.edges,
                           [](const auto& e) {
                             return Json{{"parent", e.parent},
                                         {"child", e.child},
                                         {"role", static_cast<int>(e.role)},
                                         {"slot", e.slot},
                                         {"weight", e.weight}};
                           })},
      {"bindings", table_json(model.bindings, [](const auto& b) {
         return Json{{"owner_kind", static_cast<int>(b.owner_kind)},
                     {"owner_index", b.owner_index},
                     {"member_path", b.member_path},
                     {"variable_index", b.variable_index},
                     {"binding_type", b.binding_type}};
       })}};
}

}  // namespace

extern "C" {

radicle_status radicle_hkx_behavior_authoring_json(const uint8_t* bytes, size_t size, uint8_t** out_json, size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!out_json || !out_size) return radicle_hkx_edit::invalid("out_json and out_size are required");
  return guard_exceptions("unknown exception while reading an HKX behavior graph for authoring", [&] {
    hkx::HkxPackfile packfile;
    if (const auto status = radicle_hkx_edit::open_pack(bytes, size, packfile); status != RADICLE_STATUS_OK) return status;
    hkx::HkxGraphModel model;
    if (const auto status = hkx::read_behavior_model(packfile, model); status != hkx::HkxStatus::Ok) {
      const auto message = "behavior model read: " + std::string(hkx::status_name(status));
      return fail(RADICLE_STATUS_PARSE_ERROR, message.c_str());
    }
    uint8_t* report = nullptr;
    size_t report_size = 0;
    if (const auto status = radicle_hkx_behavior_validate(bytes, size, &report, &report_size); status != RADICLE_STATUS_OK) {
      return status;
    }
    const std::unique_ptr<uint8_t, decltype(&radicle_free_bytes)> owned(report, &radicle_free_bytes);
    auto reply = authoring_json(model);
    reply["validation"] = Json::parse(report, report + report_size);
    return radicle_hkx_edit::emit(reply, out_json, out_size);
  });
}

}  // extern "C"
