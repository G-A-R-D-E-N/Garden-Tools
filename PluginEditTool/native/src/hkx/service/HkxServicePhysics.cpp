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

#include <fo4/hkx/scene.hpp>

#include "HkxServiceInternal.hpp"

namespace fo4ide::hkx {

using namespace service_detail;

namespace {

constexpr std::array<std::string_view, 7> kShapeKindNames{
    "unknown", "sphere", "capsule", "box", "convex_hull", "mesh", "compound",
};

constexpr std::array<std::string_view, 6> kConstraintKindNames{
    "unknown", "fixed", "hinge", "limited_hinge", "ball_and_socket", "ragdoll",
};

constexpr std::array<std::string_view, 3> kLoadSeverityNames{"info", "warning", "error"};

template <typename Value>
nlohmann::json optionalJson(const std::optional<Value>& value) {
    return value ? nlohmann::json(*value) : nlohmann::json(nullptr);
}

nlohmann::json classCountsJson(const fo4::hkx::HkxClassCounts& counts) {
    auto out = nlohmann::json::object();
    for (const auto& [name, count] : counts) out[name] = count;
    return out;
}

nlohmann::json loadReportJson(const fo4::hkx::HkxPhysicsLoadReport& report) {
    auto findings = nlohmann::json::array();
    for (const auto& finding : report.findings) {
        findings.push_back({{"severity", std::string(kLoadSeverityNames[static_cast<std::size_t>(finding.severity)])},
                            {"message", finding.message},
                            {"hint", finding.hint}});
    }
    return nlohmann::json{
        {"status", report.status_slug()},
        {"status_label", report.status_label()},
        {"headline", report.headline()},
        {"hint", report.hint()},
        {"findings", std::move(findings)},
        {"file_version", optionalJson(report.file_version)},
        {"pointer_size", optionalJson(report.pointer_size)},
        {"failing_stage", report.failing_stage},
        {"body_count", report.body_count},
        {"usable_bodies", report.usable_bodies},
        {"skipped_bodies", report.skipped_bodies},
        {"skipped_constraints", report.skipped_constraints},
        {"shape_count", report.shape_count},
        {"constraint_count", report.constraint_count},
        {"mappings", report.mappings},
        {"class_counts", classCountsJson(report.class_counts)},
    };
}

nlohmann::json skeletonBriefJson(const std::optional<HkxSkeleton>& skeleton) {
    if (!skeleton) return nullptr;
    return nlohmann::json{{"name", skeleton->name}, {"bone_count", skeleton->bone_names.size()}};
}

}

Result<nlohmann::json> HkxService::ragdoll(const std::filesystem::path& path, std::size_t limit) const {
    if (auto valid = requireFile(path, "HKX"); !valid) return std::unexpected(valid.error());
    auto bytes = readBytes(path);
    if (!bytes) return std::unexpected(bytes.error());

    fo4::hkx::HkxRagdollModel model;
    fo4::hkx::HkxPhysicsLoadReport report;
    const auto status = fo4::hkx::read_ragdoll(std::span<const std::byte>(*bytes), model, report);
    auto reply = loadReportJson(report);
    reply["loaded"] = status == HkxStatus::Ok;
    reply["read_status"] = std::string(kStatusNames[static_cast<std::size_t>(status)]);
    if (status != HkxStatus::Ok) return reply;

    reply["shapes"] = limitedRows(model.shapes, limit, [](const fo4::hkx::HkxPhysicsShape& shape) {
        return nlohmann::json{{"id", shape.id},
                              {"kind", std::string(kShapeKindNames[static_cast<std::size_t>(shape.kind)])},
                              {"radius", shape.radius},
                              {"half_extents", shape.half_extents},
                              {"children", shape.children},
                              {"vertex_count", shape.vertices.size()},
                              {"face_count", shape.face_rings.size()}};
    });
    reply["bodies"] = limitedRows(model.bodies, limit, [](const fo4::hkx::HkxRigidBody& body) {
        return nlohmann::json{{"id", body.id},
                              {"name", body.name},
                              {"shape_id", body.shape_id},
                              {"bone_index", body.bone_index},
                              {"mass", body.mass},
                              {"center_of_mass", body.center_of_mass},
                              {"position", body.position},
                              {"rotation", body.rotation}};
    });
    reply["constraints"] = limitedRows(model.constraints, limit, [](const fo4::hkx::HkxPhysicsConstraint& constraint) {
        return nlohmann::json{
            {"id", constraint.id},
            {"kind", std::string(kConstraintKindNames[static_cast<std::size_t>(constraint.kind)])},
            {"body_a", constraint.body_a},
            {"body_b", constraint.body_b},
            {"min_angle", constraint.min_angle},
            {"max_angle", constraint.max_angle},
            {"twist_min_angle", optionalJson(constraint.twist_min_angle)},
            {"twist_max_angle", optionalJson(constraint.twist_max_angle)},
            {"cone_max_angle", optionalJson(constraint.cone_max_angle)},
            {"plane_min_angle", optionalJson(constraint.plane_min_angle)},
            {"plane_max_angle", optionalJson(constraint.plane_max_angle)},
            {"friction", optionalJson(constraint.friction)},
            {"cone_angle_mode", optionalJson(constraint.cone_angle_mode)},
            {"plane_angle_mode", optionalJson(constraint.plane_angle_mode)},
            {"has_preview_limits", constraint.has_preview_limits}};
    });
    reply["bone_bindings"] = limitedRows(model.bone_bindings, limit, [](const fo4::hkx::HkxRagdollBoneBinding& binding) {
        return nlohmann::json{{"bone_index", binding.bone_index}, {"body_id", binding.body_id}};
    });
    fo4::hkx::HkxPackfile packfile;
    fo4::hkx::HkxRagdollMeasures measures;
    if (fo4::hkx::read_packfile(std::span<const std::byte>(*bytes), packfile) != HkxStatus::Ok ||
        fo4::hkx::read_ragdoll_measures(packfile, measures) != HkxStatus::Ok) {
        measures = {};
    }
    reply["capsules"] = limitedRows(measures.capsules, limit, [](const fo4::hkx::HkxRagdollCapsuleMeasure& capsule) {
        return nlohmann::json{{"shape", capsule.shape}, {"a", capsule.a}, {"b", capsule.b}, {"radius", capsule.radius},
                              {"editable", capsule.editable}, {"reason", capsule.reason}};
    });
    reply["materials"] = limitedRows(measures.materials, limit, [](const fo4::hkx::HkxRagdollMaterialMeasure& material) {
        return nlohmann::json{{"material", material.material}, {"dynamic_friction", material.dynamic_friction},
                              {"static_friction", material.static_friction}, {"restitution", material.restitution},
                              {"shared", material.shared}};
    });
    reply["capsule_total"] = measures.capsules.size();
    reply["material_total"] = measures.materials.size();
    reply["shape_total"] = model.shapes.size();
    reply["body_total"] = model.bodies.size();
    reply["constraint_total"] = model.constraints.size();
    reply["bone_binding_total"] = model.bone_bindings.size();
    reply["mapping_total"] = model.mappings.size();
    reply["skeleton"] = skeletonBriefJson(model.skeleton);
    reply["animation_skeleton"] = skeletonBriefJson(model.animation_skeleton);

    std::optional<std::int32_t> boneCount;
    if (model.skeleton) boneCount = static_cast<std::int32_t>(model.skeleton->bone_names.size());
    auto validation = nlohmann::json::array();
    for (const auto& finding : fo4::hkx::check_physics_model(model, boneCount)) {
        const bool isError = finding.level == fo4::hkx::HkxPhysicsValidationLevel::Error;
        validation.push_back({{"level", isError ? "error" : "warning"},
                              {"where", finding.where},
                              {"message", finding.message}});
    }
    reply["validation"] = std::move(validation);
    return reply;
}

Result<nlohmann::json> HkxService::readScene(const std::filesystem::path& path) const {
    if (auto valid = requireFile(path, "HKX"); !valid) return std::unexpected(valid.error());
    HkxPackfile packfile;
    if (auto opened = openPackfile(path, packfile); !opened) return std::unexpected(opened.error());

    fo4::hkx::HkxSceneStructure scene;
    if (auto status = checkStatus(fo4::hkx::read_scene_structure(packfile, scene), "scene structure read"); !status) {
        return std::unexpected(status.error());
    }
    auto variants = nlohmann::json::array();
    for (const auto& variant : scene.variants) {
        variants.push_back({{"name", variant.name},
                            {"declared_class", variant.declared_class},
                            {"class_name", variant.class_name},
                            {"object", variant.object},
                            {"signature", variant.signature},
                            {"layout_known", variant.layout_known}});
    }
    auto sceneObjects = nlohmann::json::array();
    for (const auto& object : scene.scene_objects) {
        sceneObjects.push_back({{"class_name", object.class_name},
                                {"object", object.object},
                                {"signature", object.signature},
                                {"size", object.size},
                                {"layout_known", object.layout_known}});
    }
    return nlohmann::json{
        {"object_count", scene.object_count},
        {"has_root", scene.has_root},
        {"variants", std::move(variants)},
        {"scene_objects", std::move(sceneObjects)},
        {"unknown_classes", scene.unknown_classes},
        {"diagnostics", scene.diagnostics},
        {"metadata", {{"decoded", false},
                      {"reason", "units, up axis and environment variables have no verified layout, so they are not read"}}},
    };
}

}
