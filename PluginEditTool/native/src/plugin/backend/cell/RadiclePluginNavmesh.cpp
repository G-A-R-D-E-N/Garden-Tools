#include "../../common/RadiclePluginSupport.hpp"

#include <fo4/environment/environment.hpp>
#include <fo4/forms/cell_relocate_nav.hpp>
#include <fo4/navmesh/plugin_ops.hpp>
#include <fo4/plugin_core/reader.hpp>

#include <algorithm>
#include <array>
#include <cstdint>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fo4ide::plugin {

namespace {

namespace nav = fo4::navmesh;

constexpr const char* kNavmeshWrite = "NavmeshWriteFailed";

const char* severityOf(nav::IssueKind kind) {
    switch (kind) {
        case nav::IssueKind::degenerate:
        case nav::IssueKind::inverted:
        case nav::IssueKind::bad_index:
        case nav::IssueKind::stale_edge:
            return "critical";
        default:
            return "warning";
    }
}

std::string describe(const nav::Issue& issue) {
    const auto where = issue.triangle >= 0 ? " at triangle " + std::to_string(issue.triangle) : std::string{};
    switch (issue.kind) {
        case nav::IssueKind::degenerate: return "Degenerate triangle (zero area)" + where;
        case nav::IssueKind::inverted: return "Inverted triangle (clockwise seen from above)" + where;
        case nav::IssueKind::bad_index: return "Triangle references a missing vertex or edge" + where;
        case nav::IssueKind::stale_edge: return "Edge adjacency does not match the neighbour" + where;
        case nav::IssueKind::unlinked_edge: return "Edge meets another triangle but is not linked" + where;
        case nav::IssueKind::overlap: return "Overlapping triangles" + where;
        case nav::IssueKind::island: return "Disconnected island of " + std::to_string(issue.count) + " triangles" + where;
    }
    return "Navmesh problem";
}

nlohmann::json issueRow(const nav::Issue& issue) {
    return {
        {"Code", nav::issue_code(issue.kind)},
        {"Detail", issue.triangle >= 0 ? std::to_string(issue.triangle) : std::string{}},
        {"Severity", severityOf(issue.kind)},
        {"Description", describe(issue)},
        {"triangle", issue.triangle},
        {"edge", issue.edge},
        {"count", issue.count},
    };
}

nlohmann::json parseParams(const nlohmann::json& arguments, std::size_t index) {
    if (!arguments.is_array() || index >= arguments.size()) return nlohmann::json::object();
    const auto& raw = arguments[index];
    if (raw.is_string()) return nlohmann::json::parse(raw.get<std::string>());
    return raw.is_object() ? raw : nlohmann::json::object();
}

float numberOr(const nlohmann::json& object, const char* key, float fallback) {
    return object.contains(key) && object.at(key).is_number() ? object.at(key).get<float>() : fallback;
}

std::vector<nav::Vertex> parseVertices(const nlohmann::json& list) {
    std::vector<nav::Vertex> out;
    out.reserve(list.size());
    for (const auto& item : list) {
        if (!item.is_array() || item.size() != 3) throw std::runtime_error("each vertex must be [x, y, z]");
        out.push_back({item[0].get<float>(), item[1].get<float>(), item[2].get<float>()});
    }
    return out;
}

std::int64_t boundedInt(const nlohmann::json& value, std::int64_t high, const char* what) {
    const auto number = value.get<std::int64_t>();
    if (number < 0 || number > high) throw std::runtime_error(std::string(what) + " out of range");
    return number;
}

std::vector<nav::Triangle> parseTriangles(const nlohmann::json& list) {
    std::vector<nav::Triangle> out;
    out.reserve(list.size());
    for (const auto& item : list) {
        const auto& v = item.at("v");
        if (!v.is_array() || v.size() != 3) throw std::runtime_error("each triangle needs three vertex indices");
        nav::Triangle tri;
        for (std::size_t i = 0; i < 3; ++i) tri.v[i] = static_cast<std::uint16_t>(boundedInt(v[i], 0xFFFF, "triangle vertex index"));
        tri.flags = item.contains("flags") ? item.at("flags").get<std::uint32_t>() : nav::k_flag_visited;
        tri.clearance = numberOr(item, "clearance", 0.0f);
        tri.traversal = static_cast<std::uint8_t>(numberOr(item, "traversal", 0.0f));
        out.push_back(tri);
    }
    return out;
}

std::vector<nav::CoverEdit> parseCoverEdits(const nlohmann::json& params) {
    if (!params.contains("edges") || !params.at("edges").is_array() || params.at("edges").empty()) {
        throw std::runtime_error("setCover needs a non-empty edges list");
    }
    std::vector<nav::CoverEdit> out;
    for (const auto& item : params.at("edges")) {
        if (!item.is_object() || !item.contains("triangle") || !item.contains("edge")) {
            throw std::runtime_error("each cover edge needs triangle and edge");
        }
        nav::CoverEdit edit{static_cast<std::uint32_t>(boundedInt(item.at("triangle"), 0xFFFF, "cover edge triangle")),
                            static_cast<std::uint8_t>(boundedInt(item.at("edge"), 2, "cover edge")),
                            !item.contains("cover") || item.at("cover").get<bool>(), std::nullopt};
        if (item.contains("data")) {
            const auto& data = item.at("data");
            if (!data.is_array() || data.size() != 4) throw std::runtime_error("cover data must be four bytes");
            edit.data.emplace();
            for (std::size_t i = 0; i < 4; ++i) (*edit.data)[i] = static_cast<std::uint8_t>(boundedInt(data[i], 255, "cover data byte"));
        }
        out.push_back(edit);
    }
    return out;
}

nlohmann::json keysJson(const std::vector<fo4::FormKey>& keys) {
    auto out = nlohmann::json::array();
    for (const auto& key : keys) out.push_back(key.to_string());
    return out;
}

}  // namespace

nlohmann::json navmeshProblemRows(const fo4::Record& record) {
    auto rows = nlohmann::json::array();
    const auto unreadable = [&](const std::string& text) {
        rows.push_back({{"Code", "NavmeshUnreadable"}, {"Detail", ""}, {"Severity", "critical"}, {"Description", text}});
    };
    try {
        for (const auto& sub : record.subrecords) {
            if (sub.signature != fo4::Signature::from_string("NVNM")) continue;
            std::string error;
            const auto mesh = nav::parse(sub.data, &error);
            if (!mesh) {
                unreadable("Navmesh geometry cannot be read: " + error);
                break;
            }
            for (const auto& issue : nav::check(*mesh)) rows.push_back(issueRow(issue));
            break;
        }
    } catch (const std::exception& error) {
        unreadable(error.what());
    }
    return rows;
}

Result<nlohmann::json> RadiclePluginBackend::editNavmesh(const nlohmann::json& arguments) {
    const auto op = support::stringArgument(arguments, 0);
    const auto patchName = support::stringArgument(arguments, 1);
    const auto cellText = support::stringArgument(arguments, 2);
    const auto navmeshText = support::stringArgument(arguments, 3);
    static const std::vector<std::string> ops{"setGeometry", "generate", "finalize", "findCover",
                                              "dropToGround", "sink", "delete", "create", "setCover"};
    if (std::find(ops.begin(), ops.end(), op) == ops.end() || patchName.empty() || (navmeshText.empty() && op != "create")) {
        return std::unexpected(Error{"NavmeshArgumentsMissing",
                                     "EditNavmesh requires an operation, a patch plugin and a navmesh FormKey"});
    }
    const bool needsCell = op == "create" || op == "generate" || op == "finalize" || op == "dropToGround";
    if (needsCell && cellText.empty()) {
        return std::unexpected(Error{"NavmeshArgumentsMissing", "This navmesh operation requires the cell FormKey"});
    }
    fo4::FormKey key;
    fo4::FormKey cell;
    nlohmann::json params;
    std::vector<nav::CoverEdit> coverEdits;
    try {
        if (!navmeshText.empty()) key = fo4::FormKey::parse(navmeshText);
        if (!cellText.empty()) cell = fo4::FormKey::parse(cellText);
        params = parseParams(arguments, 4);
        if (op == "setCover") coverEdits = parseCoverEdits(params);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"NavmeshArgumentsInvalid", error.what()});
    }

    OpLock lock(*this, OpLock::Mode::Write, {patchName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{"TargetPluginNotLoaded", "Patch plugin is not loaded yet: " + patchName});
    }
    if (auto guard = writeGuard(*patch); guard.has_value()) return std::unexpected(*guard);

    try {
        CommitScope commit;
        const auto env = borrowedEnvironment();
        auto mutated = patch->plugin;
        fo4::assign_record_form_keys(mutated);
        nlohmann::json result = nlohmann::json::object();
        if (op == "create") {
            result["created"] = nav::create_navmesh_in_cell(mutated, *env, cell).to_string();
        } else if (op == "delete") {
            nav::delete_navmesh(mutated, *env, key);
        } else if (op == "sink") {
            nav::sink_navmesh(mutated, *env, key);
        } else {
            if (!fo4::forms::ensure_navmesh_override(mutated, *env, key)) {
                return std::unexpected(Error{"NavmeshNotFound", "Navmesh not found: " + navmeshText});
            }
            if (op == "setGeometry") {
                nav::set_geometry(mutated, key, parseVertices(params.at("vertices")),
                                  parseTriangles(params.at("triangles")));
            } else if (op == "setCover") {
                const auto stats = nav::edit_cover_edges(mutated, key, coverEdits);
                result = {{"added", stats.added}, {"removed", stats.removed}, {"updated", stats.updated}};
            } else if (op == "findCover") {
                result["covers"] = nav::find_cover_edges(mutated, key);
            } else if (op == "finalize") {
                const auto stats = nav::finalize_navmesh(mutated, *env, cell, key);
                result = {{"doorsLinked", stats.doors_linked}, {"doorsSkipped", stats.doors_skipped},
                          {"borderLinks", stats.border_links}, {"neighbours", keysJson(stats.neighbours)},
                          {"naviEntries", stats.navi_entries}, {"naviFailed", stats.navi_failed}};
            } else {
                const auto assets = stringAssets(*patch, nullptr);
                if (!assets) return std::unexpected(Error{"NavmeshAssetsUnavailable", "No game archives are available"});
                if (op == "generate") {
                    nav::GenerateSettings settings;
                    settings.cell_size = numberOr(params, "cellSize", settings.cell_size);
                    settings.agent_height = numberOr(params, "agentHeight", settings.agent_height);
                    settings.agent_radius = numberOr(params, "agentRadius", settings.agent_radius);
                    settings.max_climb = numberOr(params, "maxClimb", settings.max_climb);
                    settings.max_slope_degrees = numberOr(params, "maxSlope", settings.max_slope_degrees);
                    const auto stats = nav::generate_navmesh(mutated, *env, *assets, cell, key, settings);
                    result = {{"soupTriangles", stats.soup_triangles}, {"landTriangles", stats.land_triangles},
                              {"models", stats.models}, {"modelsWithoutCollision", stats.models_without_collision},
                              {"vertices", stats.vertices}, {"triangles", stats.triangles}, {"cellSize", stats.cell_size}};
                } else {
                    std::vector<std::uint32_t> indices;
                    for (const auto& item : params.at("indices")) indices.push_back(item.get<std::uint32_t>());
                    result["moved"] = nav::drop_to_ground(mutated, *env, *assets, cell, key, indices,
                                                          numberOr(params, "reach", 64.0f));
                }
            }
        }
        result["plugin"] = patchName;
        result["formKey"] = navmeshText;
        stageCellEditLocked(*patch, std::move(mutated));
        return nlohmann::json(result.dump());
    } catch (const nav::NavmeshError& error) {
        return std::unexpected(Error{"NavmeshRefused", error.what()});
    } catch (const std::exception& error) {
        return std::unexpected(Error{kNavmeshWrite, error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::checkNavmesh(const nlohmann::json& arguments) const {
    const auto navmeshText = support::stringArgument(arguments, 0);
    fo4::FormKey key;
    try {
        key = fo4::FormKey::parse(navmeshText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }
    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        const auto* winner = env->winner(key);
        if (winner == nullptr || winner->record->header.signature != fo4::Signature::from_string("NAVM")) {
            return std::unexpected(Error{"NavmeshNotFound", "Navmesh not found: " + navmeshText});
        }
        return nlohmann::json(navmeshProblemRows(*winner->record).dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"NavmeshReadFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
