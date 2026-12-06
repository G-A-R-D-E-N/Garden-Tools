#include <fo4ide/hkx/HkxService.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <fo4/hkx/behavior.hpp>
#include <fo4/hkx/behavior_graph.hpp>

#include "HkxServiceInternal.hpp"

namespace fo4ide::hkx {

using namespace service_detail;

Result<nlohmann::json> HkxService::inspectBehavior(const std::filesystem::path& path, std::size_t limit) const {
    if (auto valid = requireFile(path, "HKX"); !valid) return std::unexpected(valid.error());
    HkxPackfile packfile;
    if (auto opened = openPackfile(path, packfile); !opened) return std::unexpected(opened.error());

    fo4::hkx::HkxBehaviorGraph graph;
    if (auto status = checkStatus(fo4::hkx::inspect_behavior(packfile, limit, graph), "behavior inspection"); !status) {
        return std::unexpected(status.error());
    }

    auto classes = nlohmann::json::array();
    for (const auto& name : graph.classes) classes.push_back(name);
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
    auto diagnostics = nlohmann::json::array();
    for (const auto& line : graph.diagnostics) diagnostics.push_back(line);
    return nlohmann::json{
        {"object_count", graph.object_count},
        {"matched", graph.matched},
        {"classes", std::move(classes)},
        {"nodes", std::move(nodes)},
        {"links", std::move(links)},
        {"diagnostics", std::move(diagnostics)},
    };
}

namespace {

constexpr std::array<std::string_view, 17> kGraphKindNames{
    "other", "state_machine", "blender", "clip", "selector", "layer", "pose_matching", "modifier_generator",
    "state_tagging", "cyclic_blend_transition", "offset_animation", "behavior_graph_swap", "bone_switch",
    "behavior_reference", "gamebryo_sequence", "dynamic_animation_tagging", "reference_pose",
};

constexpr std::array<std::string_view, 7> kGraphEdgeRoles{
    "unknown", "wrapped", "offset_clip", "selected", "layer", "bone_switch_child", "blend_child",
};

}

Result<nlohmann::json> HkxService::behaviorModel(const std::filesystem::path& path, std::size_t limit) const {
    if (auto valid = requireFile(path, "HKX"); !valid) return std::unexpected(valid.error());
    HkxPackfile packfile;
    if (auto opened = openPackfile(path, packfile); !opened) return std::unexpected(opened.error());

    fo4::hkx::HkxGraphModel model;
    if (auto status = checkStatus(fo4::hkx::read_behavior_model(packfile, model), "behavior model read"); !status) {
        return std::unexpected(status.error());
    }

    const auto events = limitedRows(model.events, limit, [](const fo4::hkx::HkxGraphEvent& event) {
        return nlohmann::json{{"name", event.name}, {"flags", event.flags}};
    });
    const auto variables = limitedRows(model.variables, limit, [](const fo4::hkx::HkxGraphVariable& variable) {
        nlohmann::json row{{"name", variable.name},
                           {"type", variable.type},
                           {"role", variable.role},
                           {"word", variable.word},
                           {"int_value", variable.int_value},
                           {"real_value", variable.real_value}};
        if (variable.has_vector) row["vector"] = variable.vector;
        return row;
    });
    const auto nodes = limitedRows(model.nodes, limit, [](const fo4::hkx::HkxGraphNode& node) {
        return nlohmann::json{{"object", node.object},
                              {"class_name", node.class_name},
                              {"name", node.name},
                              {"kind", std::string(kGraphKindNames[std::min(static_cast<std::size_t>(node.kind), kGraphKindNames.size() - 1)])},
                              {"kind_index", node.kind_index}};
    });
    const auto edges = limitedRows(model.edges, limit, [](const fo4::hkx::HkxGraphEdge& edge) {
        const auto role = static_cast<std::size_t>(edge.role);
        return nlohmann::json{{"parent", edge.parent},
                              {"child", edge.child},
                              {"role", std::string(kGraphEdgeRoles[role < kGraphEdgeRoles.size() ? role : 0])},
                              {"slot", edge.slot},
                              {"weight", edge.weight},
                              {"has_bone_weights", edge.has_bone_weights}};
    });
    const auto states = limitedRows(model.states, limit, [](const fo4::hkx::HkxGraphState& state) {
        return nlohmann::json{{"state_machine", state.state_machine},
                              {"name", state.name},
                              {"state_id", state.state_id},
                              {"generator_node", state.generator_node}};
    });
    auto diagnostics = nlohmann::json::array();
    for (const auto& line : model.diagnostics) diagnostics.push_back(line);
    return nlohmann::json{
        {"graph_name", model.graph_name},
        {"root_node", model.root_node},
        {"events", events},
        {"variables", variables},
        {"nodes", nodes},
        {"edges", edges},
        {"states", states},
        {"event_total", model.events.size()},
        {"variable_total", model.variables.size()},
        {"node_total", model.nodes.size()},
        {"edge_total", model.edges.size()},
        {"state_total", model.states.size()},
        {"diagnostics", std::move(diagnostics)},
    };
}

}
