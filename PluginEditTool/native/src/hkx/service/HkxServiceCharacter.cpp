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

#include <fo4/io/sha256.hpp>
#include <fo4ide/core/ProtectedWriteName.hpp>

#include "HkxServiceInternal.hpp"

namespace fo4ide::hkx {

using namespace service_detail;

namespace {

Result<std::vector<std::byte>> readGivenBytes(const std::filesystem::path& path, std::string_view label) {
    if (path.empty()) return std::vector<std::byte>{};
    if (auto valid = requireFile(path, label); !valid) return std::unexpected(valid.error());
    return readBytes(path);
}

nlohmann::json characterFindingsJson(const std::vector<fo4::hkx::CharacterFinding>& findings) {
    auto rows = nlohmann::json::array();
    for (const auto& item : findings) {
        rows.push_back({{"level", fo4::hkx::character_level_name(item.level)},
                        {"area", item.area},
                        {"where", item.where},
                        {"message", item.message}});
    }
    return rows;
}

nlohmann::json characterBindingJson(const fo4::nif::SkinBindingReport& report) {
    auto bones = nlohmann::json::array();
    for (const auto& bone : report.bones) {
        bones.push_back({{"name", bone.name},
                         {"match", fo4::nif::skin_bone_match_name(bone.match)},
                         {"skeleton_bone", bone.skeleton_bone},
                         {"via", bone.via},
                         {"source", bone.source},
                         {"ambiguous", bone.ambiguous},
                         {"weighted_vertices", bone.weighted_vertices}});
    }
    return {{"block", report.block},
            {"name", report.name},
            {"vertices", report.vertices},
            {"fully_bound_vertices", report.fully_bound_vertices},
            {"exact", report.exact},
            {"node_chain", report.node_chain},
            {"skin_parent", report.skin_parent},
            {"unmatched", report.unmatched},
            {"ambiguous", report.ambiguous},
            {"complete", report.complete()},
            {"warning", report.warning},
            {"bones", std::move(bones)}};
}

nlohmann::json characterShapeJson(const fo4::hkx::CharacterSkinShape& shape) {
    auto repairs = nlohmann::json::array();
    for (const auto& repair : shape.repairs) {
        repairs.push_back({{"kind", fo4::hkx::character_repair_kind_name(repair.kind)},
                           {"block", repair.block},
                           {"vertices", repair.vertices},
                           {"total", repair.total},
                           {"reason", repair.reason}});
    }
    return {{"binding", characterBindingJson(shape.binding)},
            {"skin_errors", shape.skin.errors()},
            {"skin_warnings", shape.skin.warnings()},
            {"unbound_vertices", shape.unbound_vertices},
            {"repairs", std::move(repairs)}};
}

nlohmann::json characterReportJson(const fo4::hkx::CharacterReport& report) {
    auto mappers = nlohmann::json::array();
    for (const auto& mapper : report.mappers) {
        mappers.push_back({{"object_index", mapper.object_index},
                           {"skeleton_a", mapper.skeleton_a},
                           {"skeleton_b", mapper.skeleton_b},
                           {"bones_a", mapper.bones_a},
                           {"bones_b", mapper.bones_b},
                           {"rows", mapper.rows},
                           {"chains", mapper.chains},
                           {"a_has_character_bones", mapper.a_has_character_bones},
                           {"b_has_character_bones", mapper.b_has_character_bones}});
    }
    auto shapes = nlohmann::json::array();
    for (const auto& shape : report.shapes) shapes.push_back(characterShapeJson(shape));
    auto refused = nlohmann::json::array();
    for (const auto& item : report.skin_refused) {
        refused.push_back({{"block", item.block}, {"name", item.name}, {"reason", item.reason}});
    }
    const auto& ragdoll = report.ragdoll;
    return {{"ok", report.ok()},
            {"errors", report.errors()},
            {"warnings", report.warnings()},
            {"skeleton", {{"name", report.skeleton_name},
                          {"bones", report.bones},
                          {"mirror", {{"pairs", report.mirror.pairs},
                                      {"lane", report.mirror.lane},
                                      {"typical", report.mirror.typical},
                                      {"worst", report.mirror.worst},
                                      {"ambiguous", report.mirror.ambiguous},
                                      {"unconfirmed", report.mirror.unconfirmed}}}}},
            {"ragdoll", {{"present", ragdoll.present},
                         {"status", ragdoll.status},
                         {"headline", ragdoll.headline},
                         {"bodies", ragdoll.bodies},
                         {"shapes", ragdoll.shapes},
                         {"constraints", ragdoll.constraints},
                         {"bone_bindings", ragdoll.bone_bindings},
                         {"physics_bones", ragdoll.physics_bones},
                         {"animation_bones", ragdoll.animation_bones}}},
            {"mappers", std::move(mappers)},
            {"chain", {{"checked", report.chain.checked},
                       {"root", report.chain.root},
                       {"links", report.chain.links},
                       {"animations", report.chain.animations},
                       {"missing_animations", report.chain.missing_animations},
                       {"problems", report.chain.problems},
                       {"warnings", report.chain.warnings}}},
            {"skin", {{"status", report.skin_status},
                      {"shapes", std::move(shapes)},
                      {"refused", std::move(refused)},
                      {"unskinned", report.unskinned_shapes}}},
            {"findings", characterFindingsJson(report.findings)}};
}

}

Result<nlohmann::json> HkxService::characterCheck(const CharacterCheckRequest& request) const {
    if (auto valid = requireFile(request.skeletonPath, "Skeleton"); !valid) return std::unexpected(valid.error());
    auto skeleton = readBytes(request.skeletonPath);
    if (!skeleton) return std::unexpected(skeleton.error());
    auto ragdoll = readGivenBytes(request.ragdollPath, "Ragdoll");
    if (!ragdoll) return std::unexpected(ragdoll.error());
    auto mapper = readGivenBytes(request.mapperPath, "Mapper");
    if (!mapper) return std::unexpected(mapper.error());
    auto body = readGivenBytes(request.bodyNifPath, "Body NIF");
    if (!body) return std::unexpected(body.error());
    auto tree = readGivenBytes(request.skeletonNifPath, "Skeleton NIF");
    if (!tree) return std::unexpected(tree.error());

    fo4::hkx::CharacterAssets assets;
    assets.skeleton = *skeleton;
    assets.ragdoll = *ragdoll;
    assets.mapper = *mapper;
    assets.body_nif = *body;
    assets.skeleton_nif = *tree;
    if (!request.skeletonNifPath.empty()) assets.skeleton_nif_label = request.skeletonNifPath.filename().string();
    std::optional<fo4::hkx::AnimationSources> sources;
    if (!request.projectHkx.empty()) {
        auto opened = openAssets(request.dataFolder, request.mo2InstanceDir, request.mo2Profile);
        if (!opened) return std::unexpected(opened.error());
        sources = std::move(*opened);
        assets.assets = &sources->resolver;
        assets.project_hkx = request.projectHkx;
    }

    const auto report = fo4::hkx::check_character(assets);
    if (!report.refusal.empty()) return std::unexpected(Error{"HkxRead", report.refusal});
    return characterReportJson(report);
}

Result<nlohmann::json> HkxService::characterSavePlan(const CharacterSavePlanRequest& request) const {
    auto skeleton = readGivenBytes(request.skeletonPath, "Skeleton");
    if (!skeleton) return std::unexpected(skeleton.error());
    auto ragdoll = readGivenBytes(request.ragdollPath, "Ragdoll");
    if (!ragdoll) return std::unexpected(ragdoll.error());
    auto mapper = readGivenBytes(request.mapperPath, "Mapper");
    if (!mapper) return std::unexpected(mapper.error());
    auto skin = readGivenBytes(request.skinPath, "Skin NIF");
    if (!skin) return std::unexpected(skin.error());

    std::vector<fo4::hkx::HkxSkeletonEdit> edits;
    if (request.skeletonEdits.is_array()) {
        auto parsed = parseSkeletonEdits(request.skeletonEdits);
        if (!parsed) return std::unexpected(parsed.error());
        edits = std::move(*parsed);
    } else if (!request.skeletonEdits.is_null()) {
        return std::unexpected(Error{"InvalidEdits", "edits must be a JSON array"});
    }
    if (!edits.empty() && request.skeletonPath.empty()) {
        return std::unexpected(Error{"InvalidEdits", "skeleton edits need a skeleton path"});
    }

    fo4::hkx::CharacterSaveInput input;
    const auto add = [&](fo4::hkx::CharacterDocumentKind kind, const std::filesystem::path& source,
                         const std::filesystem::path& target) {
        if (source.empty() && target.empty()) return;
        input.documents.push_back({kind, source.string(), target.string()});
    };
    add(fo4::hkx::CharacterDocumentKind::skeleton, request.skeletonPath, request.skeletonOutPath);
    add(fo4::hkx::CharacterDocumentKind::ragdoll, request.ragdollPath, request.ragdollOutPath);
    add(fo4::hkx::CharacterDocumentKind::mapper, request.mapperPath, request.mapperOutPath);
    add(fo4::hkx::CharacterDocumentKind::skin, request.skinPath, request.skinOutPath);
    input.skeleton = *skeleton;
    input.skeleton_edits = edits;
    input.ragdoll = *ragdoll;
    input.mapper = *mapper;
    input.overwrite = request.overwrite;

    const auto plan = fo4::hkx::plan_character_save(input);
    auto steps = nlohmann::json::array();
    for (const auto& step : plan.steps) {
        nlohmann::json row{{"document", step.document},
                           {"kind", fo4::hkx::character_document_kind_name(step.kind)},
                           {"reads", step.reads},
                           {"writes", step.writes},
                           {"reads_previous_output", step.reads_previous_output}};
        using Kind = fo4::hkx::CharacterDocumentKind;
        const std::vector<std::byte>* read = step.kind == Kind::skeleton ? &*skeleton : step.kind == Kind::ragdoll ? &*ragdoll : step.kind == Kind::mapper ? &*mapper : &*skin;
        if (!step.reads_previous_output && !read->empty()) row["source_sha256"] = fo4::io::sha256_hex(*read);
        steps.push_back(std::move(row));
    }
    return nlohmann::json{{"ok", plan.ok()},
                          {"steps", std::move(steps)},
                          {"findings", characterFindingsJson(plan.findings)},
                          {"shifted_references", plan.shifted_references}};
}

namespace {

Result<nlohmann::json> editsJson(const nlohmann::json& edits, std::string_view label) {
    if (!edits.is_string()) return edits;
    if (edits.get<std::string>().empty()) return nlohmann::json();
    try {
        return nlohmann::json::parse(edits.get<std::string>());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidEdits", std::string(label) + " edits are not valid JSON: " + error.what()});
    }
}

std::string skinTargetRefusal(const std::filesystem::path& target) {
    if (lowerText(target.extension().string()) != ".nif") return "A skin is saved to a .nif file";
    if (const auto why = core::protectedWriteName(target.filename().string())) return target.filename().string() + " " + *why;
    std::error_code ec;
    const auto folder = target.has_parent_path() ? target.parent_path() : std::filesystem::path(".");
    if (!std::filesystem::is_directory(folder, ec)) return "Not saved: folder does not exist: " + folder.string();
    if (std::filesystem::exists(target, ec) && !std::filesystem::is_regular_file(target, ec)) {
        return "The destination is not a file: " + target.string();
    }
    return {};
}

std::string hkxTargetRefusal(const std::filesystem::path& target, fo4::hkx::CharacterDocumentKind kind) {
    using Kind = fo4::hkx::CharacterDocumentKind;
    const char* what = kind == Kind::skeleton ? "A skeleton" : kind == Kind::ragdoll ? "A ragdoll" : "A mapper";
    const auto allowed = checkSaveTarget(target, what);
    return allowed ? std::string() : allowed.error().message;
}

}

Result<nlohmann::json> HkxService::characterSave(const CharacterSaveArgs& request) const {
    using Kind = fo4::hkx::CharacterDocumentKind;
    fo4::hkx::CharacterSaveRequest save;
    save.overwrite = request.overwrite;

    const auto add = [&](Kind kind, const CharacterSaveStageArgs& args, fo4::hkx::CharacterTransform transform) {
        fo4::hkx::CharacterSaveStage stage;
        stage.kind = kind;
        stage.source = args.source.string();
        stage.target = args.target.string();
        stage.expected_source_sha256 = args.expectedSourceSha256;
        stage.transform = std::move(transform);
        save.stages.push_back(std::move(stage));
    };

    for (const auto& [name, stage] : {std::pair<const char*, const CharacterSaveStageArgs*>{"skeleton", &request.skeleton},
                                       {"ragdoll", &request.ragdoll}, {"mapper", &request.mapper}, {"skin", &request.skin}}) {
        const bool hasEdits = !stage->edits.is_null() && !(stage->edits.is_string() && stage->edits.get<std::string>().empty());
        if (stage->source.empty() && (!stage->target.empty() || hasEdits)) {
            return std::unexpected(Error{"InvalidEdits", std::string("a ") + name + " target or edits need a " + name + " source"});
        }
    }

    if (!request.skeleton.source.empty()) {
        auto given = editsJson(request.skeleton.edits, "skeleton");
        if (!given) return std::unexpected(given.error());
        std::vector<fo4::hkx::HkxSkeletonEdit> parsed;
        if (given->is_array()) {
            auto list = parseSkeletonEdits(*given);
            if (!list) return std::unexpected(list.error());
            parsed = std::move(*list);
        } else if (!given->is_null()) {
            return std::unexpected(Error{"InvalidEdits", "skeleton edits must be a JSON array"});
        }
        save.skeleton_edits = parsed;
        add(Kind::skeleton, request.skeleton, fo4::hkx::skeleton_transform(std::move(parsed)));
    }

    if (!request.ragdoll.source.empty()) {
        auto given = editsJson(request.ragdoll.edits, "ragdoll");
        if (!given) return std::unexpected(given.error());
        fo4::hkx::HkxRagdollEdits parsed;
        if (auto why = fo4::hkx::parse_ragdoll_edits(*given, parsed); !why.empty()) return std::unexpected(Error{"InvalidEdits", why});
        add(Kind::ragdoll, request.ragdoll, fo4::hkx::ragdoll_transform(std::move(parsed)));
    }

    if (!request.mapper.source.empty()) {
        auto given = editsJson(request.mapper.edits, "mapper");
        if (!given) return std::unexpected(given.error());
        if (!given->is_array() || given->empty()) return std::unexpected(Error{"InvalidMapperEdit", "mapper edits must be a non-empty list"});
        add(Kind::mapper, request.mapper,
            fo4::hkx::mapper_transform(request.mapperIndex, [list = std::move(*given)](fo4::hkx::HkxSkeletonMapper& mapper) {
                const auto applied = applyMapperEdits(list, mapper);
                return applied ? std::string() : applied.error().message;
            }));
    }

    if (!request.skin.source.empty()) {
        auto given = editsJson(request.skin.edits, "skin");
        if (!given) return std::unexpected(given.error());
        if (!given->is_array() || given->empty()) return std::unexpected(Error{"InvalidEdits", "skin edits must be a non-empty list"});
        std::vector<fo4::nif::SkinEditRequest> parsed;
        for (std::size_t i = 0; i < given->size(); ++i) {
            fo4::nif::SkinEditRequest one;
            if (auto why = fo4::hkx::parse_skin_edit((*given)[i], one); !why.empty()) {
                return std::unexpected(Error{"InvalidEdits", "skin edit " + std::to_string(i + 1) + ": " + why});
            }
            parsed.push_back(std::move(one));
        }
        add(Kind::skin, request.skin, fo4::hkx::skin_transform(std::move(parsed)));
    }

    save.target_policy = [](const std::string& target, Kind kind) {
        const std::filesystem::path path(target);
        return kind == Kind::skin ? skinTargetRefusal(path) : hkxTargetRefusal(path, kind);
    };

    const auto saved = fo4::hkx::save_character(save);
    auto steps = nlohmann::json::array();
    for (const auto& step : saved.steps) {
        steps.push_back({{"stage", step.stage},
                         {"kind", fo4::hkx::character_document_kind_name(step.kind)},
                         {"reads", step.reads},
                         {"writes", step.writes},
                         {"changed", step.changed},
                         {"written", step.written},
                         {"bytes", step.bytes},
                         {"source_sha256", step.source_sha256},
                         {"output_sha256", step.output_sha256}});
    }
    return nlohmann::json{{"saved", saved.saved},
                          {"refusal", saved.refusal},
                          {"partial", saved.partial},
                          {"failed_stage", saved.failed_stage},
                          {"written", saved.written},
                          {"backups", saved.backups},
                          {"steps", std::move(steps)},
                          {"findings", characterFindingsJson(saved.plan.findings)},
                          {"shifted_references", saved.plan.shifted_references}};
}

}
