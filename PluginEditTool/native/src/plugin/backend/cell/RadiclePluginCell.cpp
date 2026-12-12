#include "../../common/RadiclePluginSupport.hpp"
#include "RadiclePluginCellReferenceInternal.hpp"
#include "../../common/RadiclePluginCellEditArguments.hpp"

#include <fo4ide/core/JsonInt.hpp>
#include <fo4ide/plugin/RadicleLightJson.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <limits>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

#include <fo4/environment/base_records.hpp>
#include <fo4/environment/cell_view.hpp>
#include <fo4/environment/world.hpp>
#include <fo4/environment/environment.hpp>
#include <fo4/environment/navmesh.hpp>
#include <fo4/environment/navmesh_audit.hpp>
#include <fo4/environment/placed.hpp>
#include <fo4/forms/cell.hpp>
#include <fo4/forms/cell_edit.hpp>
#include <fo4/forms/placed_reference.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/plugin/writer.hpp>
#include <fo4/text/encoding.hpp>

namespace fo4ide::plugin {

namespace {

using editargs::numberField;
using editargs::parseFieldsEdit;
using editargs::parseScriptArraysEdit;
using editargs::parseScriptValuesEdit;
using editargs::parseLinkedReferencesEdit;
using editargs::parseOwnershipEdit;
using editargs::parsePrimitiveEdit;
using editargs::parseTeleportEdit;
using editargs::parseScriptStructureEdit;

std::optional<int> intArgument(const nlohmann::json& args, std::size_t index) {
    if (!args.is_array() || index >= args.size()) return std::nullopt;
    return core::jsonInt(args[index]);
}

std::optional<float> floatArgument(const nlohmann::json& args, std::size_t index) {
    if (!args.is_array() || index >= args.size() || !args[index].is_number()) return std::nullopt;
    return args[index].get<float>();
}

std::optional<std::uint32_t> unsignedField(const nlohmann::json& object, const char* key, std::uint64_t max) {
    if (!object.is_object() || !object.contains(key)) return std::nullopt;
    const auto& value = object.at(key);
    if (!value.is_number_integer()) return std::nullopt;
    std::uint64_t parsed = 0;
    if (value.is_number_unsigned()) {
        parsed = value.get<std::uint64_t>();
    } else {
        const auto signedValue = value.get<std::int64_t>();
        if (signedValue < 0) return std::nullopt;
        parsed = static_cast<std::uint64_t>(signedValue);
    }
    if (parsed > max) return std::nullopt;
    return static_cast<std::uint32_t>(parsed);
}

using referenceinternal::displayText;

std::optional<fo4::forms::PositionRotation> transformField(const nlohmann::json& value) {
    const auto x = numberField(value, "x");
    const auto y = numberField(value, "y");
    const auto z = numberField(value, "z");
    const auto rx = numberField(value, "rx");
    const auto ry = numberField(value, "ry");
    const auto rz = numberField(value, "rz");
    if (!x || !y || !z || !rx || !ry || !rz) return std::nullopt;
    return fo4::forms::PositionRotation{.x = *x, .y = *y, .z = *z, .rx = *rx, .ry = *ry, .rz = *rz};
}

std::optional<Error> placedReferenceEditError(const fo4::forms::PlacedReferenceEditResult& result,
                                              std::string_view patchName,
                                              const std::string& formKeyText) {
    using Status = fo4::forms::PlacedReferenceEditStatus;
    switch (result.status) {
        case Status::edited:
            return std::nullopt;
        case Status::reference_missing:
            if (!result.message.empty()) return Error{"PlacedReferenceNotFound", result.message};
            return Error{"PlacedReferenceNotFound",
                         "Placed reference is not present in " + std::string(patchName) + ": " + formKeyText};
        case Status::reference_deleted:
            return Error{"PlacedReferenceDeleted", result.message};
        case Status::target_cell_missing:
            return Error{"PlacedReferenceTargetCellMissing",
                         "No loaded exterior cell covers the new position of " + formKeyText};
        case Status::field_absent:
            return Error{"PlacedReferenceFieldAbsent",
                         "Placed reference " + formKeyText + " has no record for this edit"};
    }
    return Error{"PlacedReferenceEditFailed", result.message};
}

std::optional<Error> duplicateError(const fo4::forms::DuplicateResult& result,
                                    std::string_view patchName,
                                    const std::string& formKeyText) {
    using Status = fo4::forms::DuplicateStatus;
    switch (result.status) {
        case Status::duplicated:
            return std::nullopt;
        case Status::reference_missing:
            return Error{"PlacedReferenceNotFound",
                         "Placed reference is not present in " + std::string(patchName) + ": " + formKeyText};
        case Status::reference_deleted:
            return Error{"PlacedReferenceDeleted", "Placed reference is deleted: " + formKeyText};
        case Status::parent_cell_missing:
            return Error{"PlacedReferenceParentCellMissing", "No loaded cell holds the parent of " + formKeyText};
        case Status::unsupported_signature:
            return Error{"PlacedReferenceUnsupported", "Placed reference " + formKeyText + " cannot be duplicated"};
    }
    return Error{"PlacedReferenceDuplicateFailed", formKeyText};
}

std::optional<Error> deleteError(const fo4::forms::DeleteResult& result,
                                 std::string_view patchName,
                                 const std::string& formKeyText) {
    using Status = fo4::forms::DeleteStatus;
    switch (result.status) {
        case Status::deleted:
        case Status::marked_deleted:
            return std::nullopt;
        case Status::referenced:
            return Error{"PlacedReferenceReferenced",
                         formKeyText + " is referenced by other records and cannot be deleted"};
        case Status::reference_missing:
            return Error{"PlacedReferenceNotFound",
                         "Placed reference is not present in " + std::string(patchName) + ": " + formKeyText};
        case Status::already_deleted:
            return Error{"PlacedReferenceDeleted", "Placed reference is already deleted: " + formKeyText};
    }
    return Error{"PlacedReferenceDeleteFailed", formKeyText};
}

nlohmann::json cellEditHistoryJson(std::string_view pluginName, std::size_t undo, std::size_t redo) {
    return {{"plugin", std::string(pluginName)}, {"undoCount", undo}, {"redoCount", redo}};
}

nlohmann::json lightOfBase(const fo4::env::Environment& env, const fo4::FormKey& baseKey) {
    const auto* record = env.winner(baseKey);
    if (record == nullptr) return nullptr;
    try {
        return lightJson(fo4::env::decode_light(env, *record));
    } catch (const std::exception&) {
        return nullptr;
    }
}

nlohmann::json cellLightingOf(const fo4::env::Environment& env, const fo4::FormKey& cellKey) {
    const auto* cellRecord = env.winner(cellKey);
    if (cellRecord == nullptr) return nullptr;
    try {
        const auto cellData = fo4::env::decode_cell(env, *cellRecord);
        std::optional<fo4::env::CellLighting> templateLighting;
        if (cellData.lighting_template) {
            if (const auto* templateRecord = env.winner(*cellData.lighting_template)) {
                templateLighting = fo4::env::decode_lighting_template(env, *templateRecord).lighting;
            }
        }
        return cellLightingJson(cellData.lighting, templateLighting);
    } catch (const std::exception&) {
        return nullptr;
    }
}

nlohmann::json placedReferencesJson(const fo4::env::Environment& env,
                                    const fo4::env::CellReferences& cells,
                                    std::string resolvedCellName) {
    nlohmann::json references = nlohmann::json::array();
    std::map<fo4::FormKey, nlohmann::json> lightByBase;
    std::map<fo4::FormKey, std::string> layerNames;
    std::map<fo4::FormKey, referenceinternal::ActorFields> actorVisuals;
    for (const auto& ref : cells.references) {
        if (ref.layer && !layerNames.contains(*ref.layer)) {
            std::string name;
            if (const auto* layerRecord = env.winner(*ref.layer)) {
                if (const auto id = env.metadata(*layerRecord).editor_id) name = displayText(*id);
            }
            layerNames.emplace(*ref.layer, std::move(name));
        }
        const auto* base = ref.base_info ? &*ref.base_info : nullptr;
        nlohmann::json light = nullptr;
        if (base != nullptr && ref.base && base->signature.to_string() == "LIGH") {
            auto cached = lightByBase.find(*ref.base);
            if (cached == lightByBase.end()) {
                cached = lightByBase.emplace(*ref.base, lightOfBase(env, *ref.base)).first;
            }
            light = cached->second;
        }
        nlohmann::json decalDiffuse = nullptr;
        nlohmann::json decalWidth = nullptr;
        nlohmann::json decalHeight = nullptr;
        nlohmann::json scolParts = nullptr;
        if (base != nullptr && base->decal) {
            decalDiffuse = displayText(base->decal->diffuse);
            if (base->decal->width) decalWidth = *base->decal->width;
            if (base->decal->height) decalHeight = *base->decal->height;
        }
        if (base != nullptr) scolParts = referenceinternal::scolPartsJson(*base);
        auto actor = referenceinternal::actorFields(env, ref, actorVisuals);

        references.push_back({
            {"formKey", ref.key.to_string()},
            {"editorId", displayText(ref.editor_id)},
            {"recordType", displayText(ref.record_type)},
            {"baseType", base != nullptr ? displayText(base->type_name) : std::string{}},
            {"baseFormKey", ref.base ? ref.base->to_string() : std::string{}},
            {"baseEditorId", base != nullptr ? displayText(base->editor_id) : std::string{}},
            {"modelPath", base != nullptr ? displayText(base->model_path) : std::string{}},
            {"decalDiffuse", std::move(decalDiffuse)},
            {"decalWidth", std::move(decalWidth)},
            {"decalHeight", std::move(decalHeight)},
            {"scolParts", std::move(scolParts)},
            {"actorParts", std::move(actor.parts)},
            {"actorPose", std::move(actor.pose)},
            {"position", {
                {"x", ref.transform.x}, {"y", ref.transform.y}, {"z", ref.transform.z}}},
            {"rotation", {
                {"x", ref.transform.rx}, {"y", ref.transform.ry}, {"z", ref.transform.rz}}},
            {"scale", ref.scale},
            {"persistent", ref.persistent},
            {"initiallyDisabled", ref.initially_disabled},
            {"layer", ref.layer ? nlohmann::json(ref.layer->to_string()) : nlohmann::json(nullptr)},
            {"layerEditorId", ref.layer ? layerNames.at(*ref.layer) : std::string{}},
            {"isMarker", base != nullptr && base->editor_marker},
            {"light", std::move(light)},
            {"primitive", referenceinternal::primitiveJson(ref.primitive)},
            {"spline", referenceinternal::splineJson(ref.spline)}, {"splineConnections", referenceinternal::keyListJson(ref.spline_connections)}
        });
    }

    const auto& cell = cells.cell;
    return {
        {"cellFormKey", cell.key.to_string()},
        {"cellEditorId", displayText(cell.editor_id)},
        {"cellName", std::move(resolvedCellName)},
        {"interior", cell.interior},
        {"referenceCount", references.size()},
        {"withModelCount", cells.with_model_count},
        {"lighting", cellLightingOf(env, cell.key)},
        {"references", std::move(references)}
    };
}

constexpr auto k_cell = fo4::Signature::from_string("CELL");
constexpr auto k_navm = fo4::Signature::from_string("NAVM");
constexpr std::size_t k_navmeshDefaultLimit = 200;
constexpr std::size_t k_navmeshMaxLimit = 2000;

std::string keyText(const fo4::FormKey& key) {
    return key.owner().empty() ? std::string{} : key.to_string();
}

nlohmann::json navmeshParentJson(const fo4::env::NavmeshParent& parent) {
    return {
        {"crc", parent.crc},
        {"world", keyText(parent.world)},
        {"cell", keyText(parent.cell)},
        {"gridX", parent.grid_x},
        {"gridY", parent.grid_y}
    };
}

nlohmann::json navmeshError(std::string message) {
    return {{"error", std::move(message)}};
}

nlohmann::json pageJson(nlohmann::json items, std::size_t total, std::size_t offset) {
    return {
        {"total", total},
        {"offset", offset},
        {"returned", items.size()},
        {"items", std::move(items)}
    };
}

nlohmann::json navmeshInfoJson(const fo4::env::Environment& env, const fo4::FormKey& cellKey) {
    const auto* cell = env.winner(cellKey);
    if (cell == nullptr || cell->record->header.signature != k_cell) {
        return navmeshError("Cell not found: " + cellKey.to_string());
    }
    nlohmann::json meshes = nlohmann::json::array();
    for (const auto& child : env.cell_children(cellKey)) {
        if (child.ref == nullptr || child.ref->record->header.signature != k_navm) continue;
        nlohmann::json entry{
            {"formKey", child.ref->record->form_key.to_string()},
            {"persistent", child.persistent}
        };
        try {
            const auto geometry = fo4::env::decode_navmesh(env, *child.ref);
            if (geometry.has_value()) {
                entry["version"] = geometry->version;
                entry["parent"] = navmeshParentJson(geometry->parent);
                entry["vertexCount"] = geometry->vertices.size();
                entry["triangleCount"] = geometry->triangles.size();
                entry["edgeLinkCount"] = geometry->edges.size();
                entry["doorCount"] = geometry->doors.size();
            } else {
                entry["error"] = "Navmesh has no geometry";
            }
        } catch (const std::exception& error) {
            entry["error"] = error.what();
        }
        meshes.push_back(std::move(entry));
    }
    return {
        {"cellFormKey", cellKey.to_string()},
        {"cellEditorId", support::editorId(*cell->record)},
        {"navmeshCount", meshes.size()},
        {"navmeshes", std::move(meshes)}
    };
}

const char* auditKindName(fo4::env::NavmeshAuditKind kind) {
    switch (kind) {
        case fo4::env::NavmeshAuditKind::broken_link: return "brokenLink";
        case fo4::env::NavmeshAuditKind::open_border_edge: return "openBorderEdge";
        case fo4::env::NavmeshAuditKind::island: return "island";
    }
    return "unknown";
}

nlohmann::json navmeshAuditJson(const fo4::env::Environment& env, const std::string& id,
                                std::size_t offset, std::size_t limit) {
    std::string scope = "worldspace";
    auto key = fo4::env::resolve_worldspace_id(env, id);
    fo4::env::NavmeshAuditResult result;
    if (key.has_value()) {
        result = fo4::env::audit_worldspace_navmeshes(env, *key);
    } else if ((key = fo4::env::resolve_cell_id(env, id)).has_value()) {
        scope = "cell";
        result = fo4::env::audit_cell_navmeshes(env, *key);
    } else {
        return navmeshError("Worldspace or cell not found: " + id);
    }

    std::size_t counts[3]{};
    for (const auto& finding : result.findings) ++counts[static_cast<std::size_t>(finding.kind)];
    nlohmann::json items = nlohmann::json::array();
    const auto end = std::min(result.findings.size(), offset + limit);
    for (std::size_t i = offset; i < end; ++i) {
        const auto& f = result.findings[i];
        items.push_back({
            {"kind", auditKindName(f.kind)}, {"navmesh", keyText(f.navmesh)}, {"triangle", f.triangle},
            {"edge", f.edge}, {"target", keyText(f.target)}, {"size", f.size}
        });
    }
    nlohmann::json unreadable = nlohmann::json::array();
    for (const auto& mesh : result.unreadable) unreadable.push_back(keyText(mesh));

    nlohmann::json out{
        {"scope", scope},
        {"target", key->to_string()},
        {"navmeshes", result.navmeshes},
        {"triangles", result.triangles},
        {"skippedTriangles", result.skipped_triangles},
        {"components", result.components},
        {"outerEdges", result.outer_edges},
        {"brokenLinks", counts[static_cast<std::size_t>(fo4::env::NavmeshAuditKind::broken_link)]},
        {"openBorderEdges", counts[static_cast<std::size_t>(fo4::env::NavmeshAuditKind::open_border_edge)]},
        {"islands", counts[static_cast<std::size_t>(fo4::env::NavmeshAuditKind::island)]},
        {"unreadable", std::move(unreadable)}
    };
    out.update(pageJson(std::move(items), result.findings.size(), offset));
    out["truncated"] = end < result.findings.size();
    return out;
}

nlohmann::json navmeshSectionJson(const fo4::env::Environment& env, const fo4::FormKey& meshKey,
                                  std::string_view section, std::size_t offset, std::size_t limit) {
    const auto* ref = env.winner(meshKey);
    if (ref == nullptr || ref->record->header.signature != k_navm) {
        return navmeshError("Navmesh not found: " + meshKey.to_string());
    }
    const auto geometry = fo4::env::decode_navmesh(env, *ref);
    if (!geometry.has_value()) return navmeshError("Navmesh has no geometry: " + meshKey.to_string());

    nlohmann::json out{{"navmesh", meshKey.to_string()}, {"parent", navmeshParentJson(geometry->parent)}};
    if (section == "vertices") {
        nlohmann::json items = nlohmann::json::array();
        const auto end = std::min(geometry->vertices.size(), offset + limit);
        for (std::size_t i = offset; i < end; ++i) {
            const auto& v = geometry->vertices[i];
            items.push_back({{"index", i}, {"x", v[0]}, {"y", v[1]}, {"z", v[2]}});
        }
        out.update(pageJson(std::move(items), geometry->vertices.size(), offset));
    } else if (section == "triangles") {
        nlohmann::json items = nlohmann::json::array();
        const auto end = std::min(geometry->triangles.size(), offset + limit);
        for (std::size_t i = offset; i < end; ++i) {
            const auto& t = geometry->triangles[i];
            items.push_back({
                {"index", i},
                {"vertices", t.vertices},
                {"edges", t.edges},
                {"extraEdge", {t.edge_is_extra(0), t.edge_is_extra(1), t.edge_is_extra(2)}},
                {"clearance", t.clearance},
                {"traversal", t.traversal},
                {"flags", t.flags}
            });
        }
        out.update(pageJson(std::move(items), geometry->triangles.size(), offset));
    } else {
        nlohmann::json edges = nlohmann::json::array();
        for (std::size_t i = 0; i < geometry->edges.size(); ++i) {
            const auto& e = geometry->edges[i];
            edges.push_back({
                {"index", i}, {"type", e.type}, {"navmesh", keyText(e.navmesh)},
                {"triangle", e.triangle}, {"edge", e.edge}
            });
        }
        nlohmann::json doors = nlohmann::json::array();
        for (const auto& d : geometry->doors) {
            doors.push_back({{"triangle", d.triangle}, {"crc", d.crc}, {"door", keyText(d.door)}});
        }
        out["edgeLinks"] = std::move(edges);
        out["doors"] = std::move(doors);
    }
    return out;
}

}

Result<nlohmann::json> RadiclePluginBackend::getNavmesh(const nlohmann::json& arguments) const {
    const auto section = support::stringArgument(arguments, 0);
    const auto id = support::stringArgument(arguments, 1);
    if ((section != "info" && section != "vertices" && section != "triangles" && section != "links" &&
         section != "audit") ||
        id.empty()) {
        return std::unexpected(Error{
            "NavmeshArgumentsMissing",
            "GetNavmesh requires a section (info, vertices, triangles, links, audit) and a FormKey"
        });
    }
    const auto offsetArg = intArgument(arguments, 2);
    const auto limitArg = intArgument(arguments, 3);
    if ((offsetArg.has_value() && *offsetArg < 0) || (limitArg.has_value() && *limitArg < 1)) {
        return std::unexpected(Error{
            "NavmeshPagingInvalid", "offset must be >= 0 and limit must be >= 1"});
    }
    const auto offset = static_cast<std::size_t>(offsetArg.value_or(0));
    const auto limit = std::min(
        static_cast<std::size_t>(limitArg.value_or(static_cast<int>(k_navmeshDefaultLimit))),
        k_navmeshMaxLimit);

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        if (section == "audit") return nlohmann::json(navmeshAuditJson(*env, id, offset, limit).dump());
        std::optional<fo4::FormKey> key;
        if (section == "info") {
            key = fo4::env::resolve_cell_id(*env, id);
        } else if (id.find(':') != std::string::npos) {
            key = fo4::FormKey::parse(id);
        }
        if (!key.has_value()) {
            return nlohmann::json(navmeshError(section == "info" ? "Cell not found: " + id
                                                                 : "Navmesh FormKey required: " + id).dump());
        }
        const auto result = section == "info" ? navmeshInfoJson(*env, *key)
                                              : navmeshSectionJson(*env, *key, section, offset, limit);
        return nlohmann::json(result.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"NavmeshReadFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::getPlacedReferences(
    const nlohmann::json& arguments) const {
    const auto cellId = support::stringArgument(arguments, 0);
    if (cellId.empty()) {
        return std::unexpected(Error{"CellMissing", "Cell FormKey or EditorID is empty"});
    }

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        const auto key = fo4::env::resolve_cell_id(*env, cellId);
        if (!key.has_value()) {
            return nlohmann::json(nlohmann::json{{"error", "Cell not found: " + cellId}}.dump());
        }
        const auto listed = fo4::env::list_cell_references(*env, *key);
        std::string resolvedName;
        if (listed.cell.name.kind == fo4::env::NameKind::inline_text) {
            resolvedName = displayText(listed.cell.name.text);
        } else if (listed.cell.name.kind == fo4::env::NameKind::string_id &&
                   listed.cell.winning_plugin < plugins_.size()) {
            if (const auto names = searchNameTables(plugins_[listed.cell.winning_plugin])) {
                const auto found = names->find(listed.cell.name.string_id);
                if (found != names->end()) resolvedName = found->second;
            }
        }
        return nlohmann::json(placedReferencesJson(*env, listed, std::move(resolvedName)).dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellReadFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::resolveWorldspace(
    const nlohmann::json& arguments) const {
    const auto cellId = support::stringArgument(arguments, 0);
    if (cellId.empty()) {
        return std::unexpected(Error{"CellMissing", "Cell FormKey or EditorID is empty"});
    }

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        const auto key = fo4::env::resolve_cell_id(*env, cellId);
        if (!key.has_value()) {
            return nlohmann::json(nlohmann::json{{"error", "Cell not found: " + cellId}}.dump());
        }
        const auto summary = fo4::env::describe_cell(*env, *key);
        nlohmann::json worldspace = nullptr;
        if (summary && summary->worldspace) worldspace = summary->worldspace->to_string();
        return nlohmann::json(nlohmann::json{
            {"cellFormKey", key->to_string()},
            {"worldspaceFormKey", worldspace}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellReadFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::resolveWorldspaceId(
    const nlohmann::json& arguments) const {
    const auto worldId = support::stringArgument(arguments, 0);
    if (worldId.empty()) {
        return std::unexpected(Error{"WorldspaceMissing", "Worldspace FormKey or EditorID is empty"});
    }

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        const auto worldKey = fo4::env::resolve_worldspace_id(*env, worldId);
        if (!worldKey.has_value()) {
            return nlohmann::json(nlohmann::json{{"error", "Worldspace not found: " + worldId}}.dump());
        }
        return nlohmann::json(nlohmann::json{{"worldspaceFormKey", worldKey->to_string()}}.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellReadFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::getPlacedReferencesAtGrid(
    const nlohmann::json& arguments) const {
    const auto worldId = support::stringArgument(arguments, 0);
    const auto x = intArgument(arguments, 1);
    const auto y = intArgument(arguments, 2);
    if (worldId.empty() || !x.has_value() || !y.has_value()) {
        return std::unexpected(Error{
            "CellGridArgumentsMissing",
            "GetPlacedReferencesAtGrid requires a worldspace and 32-bit integer grid X and Y"
        });
    }

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        const auto worldKey = fo4::env::resolve_worldspace_id(*env, worldId);
        if (!worldKey.has_value()) {
            return nlohmann::json(nlohmann::json{{"error", "Worldspace not found: " + worldId}}.dump());
        }
        const auto cellKey = fo4::env::find_cell_at_grid(*env, *worldKey, *x, *y);
        if (!cellKey.has_value()) {
            return nlohmann::json(nlohmann::json{
                {"error", "Cell not found at grid " + std::to_string(*x) + "," + std::to_string(*y)}
            }.dump());
        }
        const auto listed = fo4::env::list_cell_references(*env, *cellKey);
        std::string resolvedName;
        if (listed.cell.name.kind == fo4::env::NameKind::inline_text) {
            resolvedName = displayText(listed.cell.name.text);
        } else if (listed.cell.name.kind == fo4::env::NameKind::string_id &&
                   listed.cell.winning_plugin < plugins_.size()) {
            if (const auto names = searchNameTables(plugins_[listed.cell.winning_plugin])) {
                const auto found = names->find(listed.cell.name.string_id);
                if (found != names->end()) resolvedName = found->second;
            }
        }
        return nlohmann::json(placedReferencesJson(*env, listed, std::move(resolvedName)).dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellReadFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::setPlacedReferenceTransform(
    const nlohmann::json& arguments) {
    const auto formKeyText = support::stringArgument(arguments, 0);
    const auto patchName = support::stringArgument(arguments, 1);
    const auto x = floatArgument(arguments, 2);
    const auto y = floatArgument(arguments, 3);
    const auto z = floatArgument(arguments, 4);
    const auto rx = floatArgument(arguments, 5);
    const auto ry = floatArgument(arguments, 6);
    const auto rz = floatArgument(arguments, 7);
    if (formKeyText.empty() || patchName.empty() || !x || !y || !z || !rx || !ry || !rz) {
        return std::unexpected(Error{
            "PlacedTransformArgumentsMissing",
            "SetPlacedReferenceTransform requires FormKey, patch plugin and six numeric transform values"
        });
    }

    fo4::FormKey key;
    try {
        key = fo4::FormKey::parse(formKeyText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }

    OpLock lock(*this, OpLock::Mode::Write, {patchName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{
            "TargetPluginNotLoaded",
            "Patch plugin is not loaded yet: " + patchName
        });
    }
    if (auto guard = writeGuard(*patch); guard.has_value()) return std::unexpected(*guard);

    try {
        fo4::forms::PlacedReferenceEdit edit;
        edit.transform = fo4::forms::PositionRotation{.x = *x, .y = *y, .z = *z, .rx = *rx, .ry = *ry, .rz = *rz};
        const auto result = editPlacedReferenceLocked(*patch, key, edit, {});
        if (!result) return std::unexpected(result.error());

        auto message = "Moved " + formKeyText + " in " + patchName + ".";
        if (!result->copied_from.empty()) {
            message += " Created the nested override from " + result->copied_from + ".";
        }
        return nlohmann::json(std::move(message));
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PlacedTransformWriteFailed", error.what()});
    }
}

namespace {

Result<fo4::forms::PlacedReferenceEdit> placedEditFromJson(const nlohmann::json& changes) {
    fo4::forms::PlacedReferenceEdit edit;
    if (changes.contains("transform")) {
        edit.transform = transformField(changes.at("transform"));
        if (!edit.transform) {
            return std::unexpected(Error{
                "PlacedTransformArgumentsMissing",
                "EditPlacedReference transform requires numeric x, y, z, rx, ry and rz"
            });
        }
    }
    if (changes.contains("scale")) {
        const auto& scale = changes.at("scale");
        if (!scale.is_null() && !scale.is_number()) {
            return std::unexpected(Error{"PlacedEditArgumentsMissing", "EditPlacedReference scale must be a number or null"});
        }
        edit.scale.emplace();
        if (scale.is_number()) edit.scale->emplace(scale.get<float>());
    }
    if (changes.contains("editorId")) {
        const auto& editorId = changes.at("editorId");
        if (!editorId.is_string() && !editorId.is_null()) {
            return std::unexpected(Error{"PlacedEditArgumentsMissing", "EditPlacedReference editorId must be a string or null"});
        }
        edit.editor_id = editorId.is_string() ? editorId.get<std::string>() : std::string{};
    }
    if (changes.contains("enableParent")) {
        const auto& enableParent = changes.at("enableParent");
        edit.enable_parent.emplace();
        if (!enableParent.is_null()) {
            if (!enableParent.is_object() || !enableParent.contains("parent") || !enableParent.at("parent").is_string()) {
                return std::unexpected(Error{
                    "PlacedEditArgumentsMissing",
                    "EditPlacedReference enableParent must be null or {parent: FormKey, flags: 0-255}"
                });
            }
            const auto flags = enableParent.contains("flags") ? core::jsonInt(enableParent.at("flags")) : std::optional<int>{0};
            if (!flags || *flags < 0 || *flags > 255) {
                return std::unexpected(Error{"PlacedEditArgumentsMissing", "EditPlacedReference enableParent flags must be 0-255"});
            }
            try {
                edit.enable_parent->parent = fo4::FormKey::parse(enableParent.at("parent").get<std::string>());
            } catch (const std::exception& error) {
                return std::unexpected(Error{"InvalidFormKey", error.what()});
            }
            edit.enable_parent->flags = static_cast<std::uint8_t>(*flags);
        }
    }
    if (changes.contains("flags")) {
        const auto flags = unsignedField(changes, "flags", std::numeric_limits<std::uint32_t>::max());
        if (!flags) {
            return std::unexpected(Error{"PlacedEditArgumentsMissing", "EditPlacedReference flags must be an unsigned 32-bit integer"});
        }
        edit.record_flags = *flags;
    }
    if (changes.contains("lock")) {
        const auto& lock = changes.at("lock");
        edit.lock.emplace();
        if (!lock.is_null()) {
            const auto invalidLock = Error{
                "PlacedEditArgumentsMissing",
                "EditPlacedReference lock must be null or {level: 0-255, key: FormKey or null, flags: 0-255}"
            };
            if (!lock.is_object()) return std::unexpected(invalidLock);
            const auto level = unsignedField(lock, "level", 255);
            const auto lockFlags = lock.contains("flags") ? unsignedField(lock, "flags", 255) : std::optional<std::uint32_t>{0};
            if (!level || !lockFlags) return std::unexpected(invalidLock);
            fo4::forms::LockDataEdit data;
            data.level = static_cast<std::uint8_t>(*level);
            data.flags = static_cast<std::uint8_t>(*lockFlags);
            if (lock.contains("key") && !lock.at("key").is_null()) {
                if (!lock.at("key").is_string()) return std::unexpected(invalidLock);
                try {
                    data.key = fo4::FormKey::parse(lock.at("key").get<std::string>());
                } catch (const std::exception& error) {
                    return std::unexpected(Error{"InvalidFormKey", error.what()});
                }
            }
            edit.lock->emplace(std::move(data));
        }
    }
    if (changes.contains("ownership")) {
        if (auto error = parseOwnershipEdit(changes.at("ownership"), edit)) return std::unexpected(*error);
    }
    if (changes.contains("primitive")) {
        if (auto error = parsePrimitiveEdit(changes.at("primitive"), edit)) return std::unexpected(*error);
    }
    if (changes.contains("linkedReferences")) {
        if (auto error = parseLinkedReferencesEdit(changes.at("linkedReferences"), edit)) return std::unexpected(*error);
    }
    if (changes.contains("teleport")) {
        if (auto error = parseTeleportEdit(changes.at("teleport"), edit)) return std::unexpected(*error);
    }
    if (changes.contains("scriptStructure")) {
        if (auto error = parseScriptStructureEdit(changes.at("scriptStructure"), edit)) return std::unexpected(*error);
    }
    if (changes.contains("comments")) {
        const auto& comments = changes.at("comments");
        if (!comments.is_string() && !comments.is_null()) {
            return std::unexpected(Error{"PlacedEditArgumentsMissing", "EditPlacedReference comments must be a string or null"});
        }
        std::optional<std::string> text;
        if (comments.is_string()) text = comments.get<std::string>();
        edit.comments = std::move(text);
    }
    if (changes.contains("fields")) {
        if (auto error = parseFieldsEdit(changes.at("fields"), edit)) return std::unexpected(*error);
    }
    if (changes.contains("scriptValues")) {
        if (auto error = parseScriptValuesEdit(changes.at("scriptValues"), edit)) return std::unexpected(*error);
    }
    if (changes.contains("scriptArrays")) {
        if (auto error = parseScriptArraysEdit(changes.at("scriptArrays"), edit)) return std::unexpected(*error);
    }
    if (changes.contains("openByDefault")) {
        if (!changes.at("openByDefault").is_boolean()) {
            return std::unexpected(Error{"PlacedEditArgumentsMissing", "EditPlacedReference openByDefault must be a boolean"});
        }
        edit.open_by_default = changes.at("openByDefault").get<bool>();
    }
    if (changes.contains("ignoredBySandbox")) {
        if (!changes.at("ignoredBySandbox").is_boolean()) {
            return std::unexpected(Error{"PlacedEditArgumentsMissing", "EditPlacedReference ignoredBySandbox must be a boolean"});
        }
        edit.ignored_by_sandbox = changes.at("ignoredBySandbox").get<bool>();
    }
    if (changes.contains("layer")) {
        const auto& layer = changes.at("layer");
        if (!layer.is_null() && !layer.is_string()) {
            return std::unexpected(Error{"PlacedEditArgumentsMissing", "EditPlacedReference layer must be a FormKey or null"});
        }
        edit.layer.emplace();
        if (layer.is_string()) {
            try {
                edit.layer->emplace(fo4::FormKey::parse(layer.get<std::string>()));
            } catch (const std::exception& error) {
                return std::unexpected(Error{"InvalidFormKey", error.what()});
            }
        }
    }
    if (!edit.transform && !edit.scale && !edit.editor_id && !edit.enable_parent && !edit.record_flags && !edit.lock &&
        !edit.ownership && !edit.primitive_values && !edit.open_by_default && !edit.ignored_by_sandbox &&
        !edit.linked_references && !edit.teleport && !edit.remove_teleport && !edit.comments && edit.fields.empty() && edit.script_structure.empty() && edit.script_values.empty() && edit.script_arrays.empty() && !edit.layer) {
        return std::unexpected(Error{
            "PlacedEditArgumentsMissing",
            "EditPlacedReference supports transform, scale, editorId, enableParent, flags, lock, ownership, primitive, openByDefault, ignoredBySandbox, linkedReferences, teleport, fields, scriptStructure, scriptValues, scriptArrays, comments and layer"
        });
    }
    return edit;
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::editPlacedReference(const nlohmann::json& arguments) {
    const auto formKeyText = support::stringArgument(arguments, 0);
    const auto patchName = support::stringArgument(arguments, 1);
    const auto changes = arguments.is_array() && arguments.size() > 2 ? arguments[2] : nlohmann::json();
    if (formKeyText.empty() || patchName.empty() || !changes.is_object()) {
        return std::unexpected(Error{
            "PlacedEditArgumentsMissing",
            "EditPlacedReference requires FormKey, patch plugin and an edit object"
        });
    }

    fo4::FormKey key;
    try {
        key = fo4::FormKey::parse(formKeyText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }

    const auto edit = placedEditFromJson(changes);
    if (!edit) return std::unexpected(edit.error());
    std::vector<std::pair<fo4::FormKey, fo4::forms::PlacedReferenceEdit>> paired;
    if (changes.contains("paired")) {
        const auto& list = changes.at("paired");
        if (!list.is_array()) {
            return std::unexpected(Error{"PlacedEditArgumentsMissing", "EditPlacedReference paired must be an array"});
        }
        for (const auto& item : list) {
            if (!item.is_object() || !item.contains("formKey") || !item.at("formKey").is_string() ||
                !item.contains("changes") || !item.at("changes").is_object() || item.at("changes").contains("paired")) {
                return std::unexpected(Error{"PlacedEditArgumentsMissing", "EditPlacedReference paired entries need formKey and changes"});
            }
            fo4::FormKey otherKey;
            try {
                otherKey = fo4::FormKey::parse(item.at("formKey").get<std::string>());
            } catch (const std::exception& error) {
                return std::unexpected(Error{"InvalidFormKey", error.what()});
            }
            auto otherEdit = placedEditFromJson(item.at("changes"));
            if (!otherEdit) return std::unexpected(otherEdit.error());
            paired.emplace_back(otherKey, std::move(*otherEdit));
        }
    }

    OpLock lock(*this, OpLock::Mode::Write, {patchName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{
            "TargetPluginNotLoaded",
            "Patch plugin is not loaded yet: " + patchName
        });
    }
    if (auto guard = writeGuard(*patch); guard.has_value()) return std::unexpected(*guard);

    try {
        const auto result = editPlacedReferenceLocked(*patch, key, *edit, paired);
        if (!result) return std::unexpected(result.error());
        nlohmann::json body{
            {"plugin", patchName},
            {"formKey", key.to_string()},
            {"copiedFrom", result->copied_from},
            {"relocated", result->relocated}
        };
        if (!result->message.empty()) body["note"] = result->message;
        return nlohmann::json(body.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PlacedTransformWriteFailed", error.what()});
    }
}

Result<fo4::forms::PlacedReferenceEditResult> RadiclePluginBackend::editPlacedReferenceLocked(
    LoadedPlugin& patch, const fo4::FormKey& key, const fo4::forms::PlacedReferenceEdit& edit,
    const std::vector<std::pair<fo4::FormKey, fo4::forms::PlacedReferenceEdit>>& paired) {
    CommitScope commit;
    const auto env = borrowedEnvironment();
    auto mutated = patch.plugin;
    fo4::forms::PlacedReferenceEditResult result;
    const auto apply = [&](const fo4::FormKey& target, const fo4::forms::PlacedReferenceEdit& change)
        -> Result<fo4::forms::PlacedReferenceEditResult> {
        if (const auto refusal = referenceinternal::referenceEditRefusal(*env, target, change)) {
            return std::unexpected(Error{"PlacedEditInvalid", *refusal});
        }
        auto carried = change;
        if (const auto error = carryMapMarkerNameLocked(patch, *env, target, carried)) {
            return std::unexpected(*error);
        }
        fo4::forms::PlacedReferenceEditResult applied;
        try {
            applied = fo4::forms::edit_placed_reference(mutated, *env, target, carried);
        } catch (const fo4::forms::PlacedReferenceError& error) {
            return std::unexpected(Error{"PlacedEditInvalid", error.what()});
        }
        if (const auto error = placedReferenceEditError(applied, patch.name, target.to_string())) {
            return std::unexpected(*error);
        }
        return applied;
    };
    const auto main = apply(key, edit);
    if (!main) return std::unexpected(main.error());
    for (const auto& [otherKey, otherEdit] : paired) {
        if (const auto other = apply(otherKey, otherEdit); !other) return std::unexpected(other.error());
    }
    stageCellEditLocked(patch, std::move(mutated));
    return *main;
}

std::optional<Error> RadiclePluginBackend::carryMapMarkerNameLocked(
    const LoadedPlugin& patch, const fo4::env::Environment& env, const fo4::FormKey& target,
    fo4::forms::PlacedReferenceEdit& change) const {
    if (patch.plugin.header.tes4_flags.is_localized()) return std::nullopt;
    for (auto& group : change.fields) {
        if (group.group != "mapMarker") continue;
        for (auto& sub : group.subs) {
            if (sub.signature != "FULL" || sub.tokens.size() != 1) continue;
            const auto* number = std::get_if<double>(&sub.tokens.front());
            if (number == nullptr) continue;
            const auto id = static_cast<std::uint32_t>(*number);
            const auto* winner = env.winner(target);
            std::shared_ptr<const SearchNameMap> names;
            if (winner != nullptr && winner->plugin < plugins_.size()) names = searchNameTables(plugins_[winner->plugin]);
            const auto found = names ? names->find(id) : SearchNameMap::const_iterator{};
            const auto stored = names && found != names->end() && !found->second.empty()
                ? fo4::text::utf8_to_windows1252(found->second) : std::nullopt;
            if (!stored || stored->empty() || stored->find('\0') != std::string::npos) {
                return Error{"PlacedEditInvalid",
                             "The map marker name is localized string " + std::to_string(id) +
                                 ", and its text was not found in the string files, so it cannot be copied into " +
                                 patch.name + ", which is not localized. Type a name for the marker instead."};
            }
            sub.tokens.front() = *stored;
        }
    }
    return std::nullopt;
}

void RadiclePluginBackend::stageCellEditLocked(LoadedPlugin& patch, fo4::Plugin mutated) {
    CommitScope commit;
    fo4::PluginEditHistory history = std::move(cellEditHistories_[patch.name]);
    history.record(patch.plugin);
    stagePluginMutationLocked(patch, std::move(mutated), MutationScope::cell_only);
    cellEditHistories_[patch.name] = std::move(history);
}

Result<nlohmann::json> RadiclePluginBackend::undoCellEdit(const nlohmann::json& arguments) {
    return stepCellEditHistory(arguments, true);
}

Result<nlohmann::json> RadiclePluginBackend::redoCellEdit(const nlohmann::json& arguments) {
    return stepCellEditHistory(arguments, false);
}

Result<nlohmann::json> RadiclePluginBackend::stepCellEditHistory(const nlohmann::json& arguments, bool undo) {
    const auto pluginName = support::stringArgument(arguments, 0);
    if (pluginName.empty()) {
        return std::unexpected(Error{"CellEditPluginMissing", "Cell edit history requires a patch plugin"});
    }

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* patch = findPlugin(pluginName);
    if (patch == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    }
    if (auto guard = writeGuard(*patch); guard.has_value()) return std::unexpected(*guard);

    try {
        CommitScope commit;
        const auto found = cellEditHistories_.find(patch->name);
        if (found == cellEditHistories_.end()) {
            return std::unexpected(Error{undo ? "NothingToUndo" : "NothingToRedo", "No cell edit to step in " + pluginName});
        }
        auto restored = undo ? found->second.undo(patch->plugin) : found->second.redo(patch->plugin);
        if (!restored.has_value()) {
            return std::unexpected(Error{undo ? "NothingToUndo" : "NothingToRedo", "No cell edit to step in " + pluginName});
        }
        fo4::PluginEditHistory history = std::move(found->second);
        stagePluginMutationLocked(*patch, std::move(*restored), MutationScope::cell_only);
        auto response = nlohmann::json(cellEditHistoryJson(patch->name, history.undo_count(),
                                                           history.redo_count()).dump());
        cellEditHistories_[patch->name] = std::move(history);
        return response;
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellEditHistoryFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::getCellEditHistory(const nlohmann::json& arguments) const {
    const auto pluginName = support::stringArgument(arguments, 0);
    if (pluginName.empty()) {
        return std::unexpected(Error{"CellEditPluginMissing", "Cell edit history requires a patch plugin"});
    }

    OpLock lock(*this, OpLock::Mode::Read);
    const auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    }
    const auto history = cellEditHistories_.find(loaded->name);
    if (history == cellEditHistories_.end()) {
        return nlohmann::json(cellEditHistoryJson(loaded->name, 0, 0).dump());
    }
    return nlohmann::json(cellEditHistoryJson(loaded->name, history->second.undo_count(),
                                              history->second.redo_count()).dump());
}

Result<nlohmann::json> RadiclePluginBackend::duplicatePlacedReference(const nlohmann::json& arguments) {
    const auto formKeyText = support::stringArgument(arguments, 0);
    const auto patchName = support::stringArgument(arguments, 1);
    const auto offset = arguments.is_array() && arguments.size() > 2 ? arguments[2] : nlohmann::json();
    if (formKeyText.empty() || patchName.empty()) {
        return std::unexpected(Error{
            "PlacedDuplicateArgumentsMissing",
            "DuplicatePlacedReference requires FormKey and patch plugin"
        });
    }

    fo4::forms::DuplicateOptions options;
    if (!offset.is_null()) {
        const auto transform = transformField(offset);
        if (!transform) {
            return std::unexpected(Error{
                "PlacedTransformArgumentsMissing",
                "DuplicatePlacedReference offset requires numeric x, y, z, rx, ry and rz"
            });
        }
        options.offset = *transform;
    }

    fo4::FormKey key;
    try {
        key = fo4::FormKey::parse(formKeyText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }

    OpLock lock(*this, OpLock::Mode::Write, {patchName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{
            "TargetPluginNotLoaded",
            "Patch plugin is not loaded yet: " + patchName
        });
    }
    if (auto guard = writeGuard(*patch); guard.has_value()) return std::unexpected(*guard);

    try {
        const auto result = duplicatePlacedReferenceLocked(*patch, key, options);
        if (!result) return std::unexpected(result.error());
        return nlohmann::json(nlohmann::json{
            {"plugin", patchName},
            {"formKey", key.to_string()},
            {"newFormKey", result->new_reference.to_string()}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PlacedReferenceDuplicateFailed", error.what()});
    }
}

Result<fo4::forms::DuplicateResult> RadiclePluginBackend::duplicatePlacedReferenceLocked(
    LoadedPlugin& patch, const fo4::FormKey& key, const fo4::forms::DuplicateOptions& options) {
    CommitScope commit;
    const auto env = borrowedEnvironment();
    auto mutated = patch.plugin;
    const auto result = fo4::forms::duplicate_placed_reference(mutated, *env, key, options);
    if (const auto error = duplicateError(result, patch.name, key.to_string())) return std::unexpected(*error);
    stageCellEditLocked(patch, std::move(mutated));
    return result;
}

Result<nlohmann::json> RadiclePluginBackend::deletePlacedReference(const nlohmann::json& arguments) {
    const auto formKeyText = support::stringArgument(arguments, 0);
    const auto patchName = support::stringArgument(arguments, 1);
    if (formKeyText.empty() || patchName.empty()) {
        return std::unexpected(Error{
            "PlacedDeleteArgumentsMissing",
            "DeletePlacedReference requires FormKey and patch plugin"
        });
    }

    fo4::FormKey key;
    try {
        key = fo4::FormKey::parse(formKeyText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }

    OpLock lock(*this, OpLock::Mode::Write, {patchName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{
            "TargetPluginNotLoaded",
            "Patch plugin is not loaded yet: " + patchName
        });
    }
    if (auto guard = writeGuard(*patch); guard.has_value()) return std::unexpected(*guard);

    try {
        const auto result = deletePlacedReferenceLocked(*patch, key);
        if (!result) return std::unexpected(result.error());
        return nlohmann::json(nlohmann::json{
            {"plugin", patchName},
            {"formKey", key.to_string()},
            {"status", result->status == fo4::forms::DeleteStatus::deleted ? "deleted" : "markedDeleted"}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PlacedReferenceDeleteFailed", error.what()});
    }
}

Result<fo4::forms::DeleteResult> RadiclePluginBackend::deletePlacedReferenceLocked(
    LoadedPlugin& patch, const fo4::FormKey& key) {
    CommitScope commit;
    const auto env = borrowedEnvironment();
    auto mutated = patch.plugin;
    const auto result = fo4::forms::delete_placed_reference(mutated, *env, key);
    if (const auto error = deleteError(result, patch.name, key.to_string())) return std::unexpected(*error);
    stageCellEditLocked(patch, std::move(mutated));
    return result;
}

Result<nlohmann::json> RadiclePluginBackend::createPlacedObject(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    const auto cellText = support::stringArgument(arguments, 1);
    const auto baseText = support::stringArgument(arguments, 2);
    const auto x = floatArgument(arguments, 3);
    const auto y = floatArgument(arguments, 4);
    const auto z = floatArgument(arguments, 5);
    const auto rx = floatArgument(arguments, 6).value_or(0.0f);
    const auto ry = floatArgument(arguments, 7).value_or(0.0f);
    const auto rz = floatArgument(arguments, 8).value_or(0.0f);
    bool persistent = true;
    if (arguments.is_array() && arguments.size() > 9 && arguments[9].is_boolean()) {
        persistent = arguments[9].get<bool>();
    }
    bool initiallyDisabled = false;
    if (arguments.is_array() && arguments.size() > 10 && arguments[10].is_boolean()) {
        initiallyDisabled = arguments[10].get<bool>();
    }
    if (pluginName.empty() || cellText.empty() || baseText.empty() || !x || !y || !z) {
        return std::unexpected(Error{
            "PlacedObjectArgumentsMissing",
            "CreatePlacedObject requires plugin, cell FormKey, base FormKey and numeric x, y and z"
        });
    }

    fo4::FormKey cell;
    fo4::FormKey base;
    try {
        cell = fo4::FormKey::parse(cellText);
        base = fo4::FormKey::parse(baseText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    }
    if (auto guard = writeGuard(*loaded); guard.has_value()) return std::unexpected(*guard);

    try {
        auto mutated = loaded->plugin;
        const auto key = fo4::forms::create_placed_reference(
            mutated,
            {
                .cell = cell,
                .base = base,
                .transform = {.x = *x, .y = *y, .z = *z, .rx = rx, .ry = ry, .rz = rz},
                .persistent = persistent,
                .initially_disabled = initiallyDisabled,
            });
        stagePluginMutationLocked(*loaded, std::move(mutated), MutationScope::cell_only);
        return nlohmann::json(nlohmann::json{
            {"ok", true},
            {"plugin", pluginName},
            {"formKey", key.to_string()}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PlacedReferenceCreateFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::createInteriorCell(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    const auto editorId = support::stringArgument(arguments, 1);
    if (pluginName.empty() || editorId.empty()) {
        return std::unexpected(Error{
            "InteriorCellArgumentsMissing",
            "CreateInteriorCell requires plugin and editor_id"
        });
    }

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    }
    if (auto guard = writeGuard(*loaded); guard.has_value()) return std::unexpected(*guard);

    try {
        auto mutated = loaded->plugin;
        const auto key = fo4::forms::create_interior_cell(mutated, editorId);
        stagePluginMutationLocked(*loaded, std::move(mutated));
        return nlohmann::json(nlohmann::json{
            {"ok", true},
            {"plugin", pluginName},
            {"formKey", key.to_string()}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InteriorCellCreateFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::duplicateInteriorCell(const nlohmann::json& arguments) {
    const auto pluginName = support::stringArgument(arguments, 0);
    const auto cellText = support::stringArgument(arguments, 1);
    const auto editorId = support::stringArgument(arguments, 2);
    if (pluginName.empty() || cellText.empty() || editorId.empty()) {
        return std::unexpected(Error{
            "InteriorCellArgumentsMissing",
            "DuplicateInteriorCell requires plugin, cell and editor_id"
        });
    }
    fo4::FormKey cell;
    try {
        cell = fo4::FormKey::parse(cellText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) {
        return std::unexpected(Error{"PluginNotLoaded", "Plugin is not loaded: " + pluginName});
    }
    if (auto guard = writeGuard(*loaded); guard.has_value()) return std::unexpected(*guard);

    try {
        const auto env = borrowedEnvironment();
        auto mutated = loaded->plugin;
        const auto result = fo4::forms::duplicate_interior_cell(mutated, *env, cell, editorId);
        stagePluginMutationLocked(*loaded, std::move(mutated));
        return nlohmann::json(nlohmann::json{
            {"ok", true},
            {"plugin", pluginName},
            {"formKey", result.cell.to_string()},
            {"references", result.references},
            {"navmeshesSkipped", result.navmeshes_skipped}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InteriorCellDuplicateFailed", error.what()});
    }
}

}
