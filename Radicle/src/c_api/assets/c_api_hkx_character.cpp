#include "fo4/c_api_hkx_behavior.h"
#include "fo4/c_api_hkx_edit.h"

#include "c_api_hkx_request.hpp"

#include "fo4/hkx/character_workspace.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/io/sha256.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <filesystem>
#include <iterator>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace {

using namespace radicle_c_detail;
using Json = nlohmann::json;
namespace fs = std::filesystem;
namespace hkx = fo4::hkx;
using Kind = hkx::CharacterDocumentKind;

constexpr Kind k_documents[]{Kind::skeleton, Kind::ragdoll, Kind::mapper, Kind::skin};

std::vector<std::byte> given_bytes(const Json& request, const char* key, const char* label) {
  const auto path = hkx_path(request, key);
  if (path.empty()) return {};
  std::error_code ec;
  if (!fs::is_regular_file(path, ec)) {
    throw HkxRequestError(RADICLE_STATUS_NOT_FOUND, std::string(label) + " not found: " + fo4::io::utf8(path));
  }
  return fo4::io::read_binary_file(path);
}

Json edits_value(const Json& request, const std::string& key, const std::string& label) {
  const auto found = request.find(key);
  if (found == request.end() || found->is_null()) return nullptr;
  if (!found->is_string()) return *found;
  const auto text = found->get<std::string>();
  if (text.empty()) return nullptr;
  auto parsed = Json::parse(text, nullptr, false);
  if (parsed.is_discarded()) hkx_refuse(label + " are not valid JSON");
  return parsed;
}

std::vector<hkx::HkxSkeletonEdit> skeleton_edit_list(const Json& edits) {
  std::vector<hkx::HkxSkeletonEdit> out;
  if (edits.is_null()) return out;
  if (const auto why = hkx::parse_skeleton_edits(edits, out); !why.empty()) hkx_refuse(why);
  return out;
}

Json findings_json(const std::vector<hkx::CharacterFinding>& findings) {
  auto rows = Json::array();
  for (const auto& item : findings) {
    rows.push_back({{"level", hkx::character_level_name(item.level)},
                    {"area", item.area},
                    {"where", item.where},
                    {"message", item.message}});
  }
  return rows;
}

Json shape_json(const hkx::CharacterSkinShape& shape) {
  const auto& binding = shape.binding;
  auto bones = Json::array();
  for (const auto& bone : binding.bones) {
    bones.push_back({{"name", bone.name},
                     {"match", fo4::nif::skin_bone_match_name(bone.match)},
                     {"skeleton_bone", bone.skeleton_bone},
                     {"via", bone.via},
                     {"source", bone.source},
                     {"ambiguous", bone.ambiguous},
                     {"weighted_vertices", bone.weighted_vertices}});
  }
  auto repairs = Json::array();
  for (const auto& repair : shape.repairs) {
    repairs.push_back({{"kind", hkx::character_repair_kind_name(repair.kind)},
                       {"block", repair.block},
                       {"vertices", repair.vertices},
                       {"total", repair.total},
                       {"reason", repair.reason}});
  }
  return Json{{"binding",
               {{"block", binding.block},
                {"name", binding.name},
                {"vertices", binding.vertices},
                {"fully_bound_vertices", binding.fully_bound_vertices},
                {"exact", binding.exact},
                {"node_chain", binding.node_chain},
                {"skin_parent", binding.skin_parent},
                {"unmatched", binding.unmatched},
                {"ambiguous", binding.ambiguous},
                {"complete", binding.complete()},
                {"warning", binding.warning},
                {"bones", std::move(bones)}}},
              {"skin_errors", shape.skin.errors()},
              {"skin_warnings", shape.skin.warnings()},
              {"unbound_vertices", shape.unbound_vertices},
              {"repairs", std::move(repairs)}};
}

Json report_json(const hkx::CharacterReport& report) {
  auto mappers = Json::array();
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
  auto shapes = Json::array();
  for (const auto& shape : report.shapes) shapes.push_back(shape_json(shape));
  auto refused = Json::array();
  for (const auto& item : report.skin_refused) {
    refused.push_back({{"block", item.block}, {"name", item.name}, {"reason", item.reason}});
  }
  const auto& ragdoll = report.ragdoll;
  return Json{{"ok", report.ok()},
              {"errors", report.errors()},
              {"warnings", report.warnings()},
              {"skeleton",
               {{"name", report.skeleton_name},
                {"bones", report.bones},
                {"mirror",
                 {{"pairs", report.mirror.pairs},
                  {"lane", report.mirror.lane},
                  {"typical", report.mirror.typical},
                  {"worst", report.mirror.worst},
                  {"ambiguous", report.mirror.ambiguous},
                  {"unconfirmed", report.mirror.unconfirmed}}}}},
              {"ragdoll",
               {{"present", ragdoll.present},
                {"status", ragdoll.status},
                {"headline", ragdoll.headline},
                {"bodies", ragdoll.bodies},
                {"shapes", ragdoll.shapes},
                {"constraints", ragdoll.constraints},
                {"bone_bindings", ragdoll.bone_bindings},
                {"physics_bones", ragdoll.physics_bones},
                {"animation_bones", ragdoll.animation_bones}}},
              {"mappers", std::move(mappers)},
              {"chain",
               {{"checked", report.chain.checked},
                {"root", report.chain.root},
                {"links", report.chain.links},
                {"animations", report.chain.animations},
                {"missing_animations", report.chain.missing_animations},
                {"problems", report.chain.problems},
                {"warnings", report.chain.warnings}}},
              {"skin",
               {{"status", report.skin_status},
                {"shapes", std::move(shapes)},
                {"refused", std::move(refused)},
                {"unskinned", report.unskinned_shapes}}},
              {"findings", findings_json(report.findings)}};
}

std::string target_refusal(const std::string& target, Kind kind) {
  const fs::path path = fo4::io::from_utf8(target);
  const std::string name = hkx::character_document_kind_name(kind);
  const std::string wanted = kind == Kind::skin ? ".nif" : ".hkx";
  auto extension = fo4::io::utf8(path.extension());
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  if (extension != wanted) return "a " + name + " is saved to a " + wanted + " file";
  if (fo4::io::utf8(path.filename()).find(':') != std::string::npos) return target + " names an alternate data stream";
  std::error_code ec;
  const auto folder = path.has_parent_path() ? path.parent_path() : fs::path(".");
  if (!fs::is_directory(folder, ec)) return "Not saved: folder does not exist: " + fo4::io::utf8(folder);
  if (fs::exists(path, ec) && !fs::is_regular_file(path, ec)) return "The destination is not a file: " + target;
  return {};
}

hkx::CharacterTransform mapper_edit_transform(std::size_t mapper, std::string edits) {
  return [mapper, edits = std::move(edits)](std::span<const std::byte> in, std::vector<std::byte>& out) -> std::string {
    out.clear();
    uint8_t* data = nullptr;
    size_t size = 0;
    const auto status = radicle_hkx_mapper_edit(reinterpret_cast<const uint8_t*>(in.data()), in.size(), mapper,
                                                edits.c_str(), &data, &size);
    if (status != RADICLE_STATUS_OK) {
      const char* why = radicle_last_error();
      return why && *why ? why : "the mapper edit failed";
    }
    const std::span produced(reinterpret_cast<const std::byte*>(data), size);
    if (!std::equal(produced.begin(), produced.end(), in.begin(), in.end())) out.assign(produced.begin(), produced.end());
    radicle_free_bytes(data);
    return {};
  };
}

std::size_t mapper_index_value(const Json& request) {
  const auto found = request.find("mapper_index");
  if (found == request.end() || found->is_null()) return 0;
  if (!found->is_number_unsigned() || found->get<std::uint64_t>() > std::numeric_limits<std::int32_t>::max()) {
    hkx_refuse("mapper index must be a whole number, zero or more");
  }
  return found->get<std::size_t>();
}

hkx::CharacterTransform stage_transform(Kind kind, const Json& request, const Json& edits,
                                        hkx::CharacterSaveRequest& save) {
  if (kind == Kind::skeleton) {
    save.skeleton_edits = skeleton_edit_list(edits);
    return hkx::skeleton_transform(save.skeleton_edits);
  }
  if (kind == Kind::ragdoll) {
    hkx::HkxRagdollEdits parsed;
    if (const auto why = hkx::parse_ragdoll_edits(edits, parsed); !why.empty()) hkx_refuse(why);
    return hkx::ragdoll_transform(std::move(parsed));
  }
  if (!edits.is_array() || edits.empty()) {
    hkx_refuse(std::string(hkx::character_document_kind_name(kind)) + " edits must be a non-empty list");
  }
  if (kind == Kind::mapper) return mapper_edit_transform(mapper_index_value(request), edits.dump());
  std::vector<fo4::nif::SkinEditRequest> parsed;
  for (std::size_t i = 0; i < edits.size(); ++i) {
    fo4::nif::SkinEditRequest one;
    if (const auto why = hkx::parse_skin_edit(edits[i], one); !why.empty()) {
      hkx_refuse("skin edit " + std::to_string(i + 1) + ": " + why);
    }
    parsed.push_back(std::move(one));
  }
  return hkx::skin_transform(std::move(parsed));
}

}  // namespace

radicle_status radicle_hkx_character_check(const char* request_json, uint8_t** out_json, size_t* out_size) {
  return hkx_reply("unknown exception while checking a character", request_json, out_json, out_size,
                   [](const Json& request) {
    if (hkx_text(request, "skeleton").empty()) hkx_refuse("a skeleton path is required");
    const auto skeleton = given_bytes(request, "skeleton", "Skeleton");
    const auto ragdoll = given_bytes(request, "ragdoll", "Ragdoll");
    const auto mapper = given_bytes(request, "mapper", "Mapper");
    const auto body = given_bytes(request, "body_nif", "Body NIF");
    const auto tree = given_bytes(request, "skeleton_nif", "Skeleton NIF");

    hkx::CharacterAssets assets;
    assets.skeleton = skeleton;
    assets.ragdoll = ragdoll;
    assets.mapper = mapper;
    assets.body_nif = body;
    assets.skeleton_nif = tree;
    if (!tree.empty()) assets.skeleton_nif_label = fo4::io::utf8(hkx_path(request, "skeleton_nif").filename());
    std::optional<hkx::AnimationSources> sources;
    assets.project_hkx = hkx_text(request, "project_hkx");
    if (!assets.project_hkx.empty()) {
      sources = hkx::open_animation_sources(hkx_sources(request));
      assets.assets = &sources->resolver;
    }

    const auto report = hkx::check_character(assets);
    if (!report.refusal.empty()) hkx_refuse(report.refusal);
    return report_json(report);
  });
}

radicle_status radicle_hkx_character_save_plan(const char* request_json, uint8_t** out_json, size_t* out_size) {
  return hkx_reply("unknown exception while planning a character save", request_json, out_json, out_size,
                   [](const Json& request) {
    std::vector<std::byte> bytes[std::size(k_documents)];
    hkx::CharacterSaveInput input;
    for (std::size_t i = 0; i < std::size(k_documents); ++i) {
      const std::string name = hkx::character_document_kind_name(k_documents[i]);
      bytes[i] = given_bytes(request, name.c_str(), name.c_str());
      const auto source = hkx_text(request, name.c_str());
      const auto target = hkx_text(request, (name + "_out").c_str());
      if (!source.empty() || !target.empty()) input.documents.push_back({k_documents[i], source, target});
    }
    const auto edits = skeleton_edit_list(edits_value(request, "edits", "edits"));
    if (!edits.empty() && bytes[0].empty()) hkx_refuse("skeleton edits need a skeleton path");
    input.skeleton = bytes[0];
    input.skeleton_edits = edits;
    input.ragdoll = bytes[1];
    input.mapper = bytes[2];
    input.overwrite = request.value("overwrite", false);

    const auto plan = hkx::plan_character_save(input);
    auto steps = Json::array();
    for (const auto& step : plan.steps) {
      Json row{{"document", step.document},
               {"kind", hkx::character_document_kind_name(step.kind)},
               {"reads", step.reads},
               {"writes", step.writes},
               {"reads_previous_output", step.reads_previous_output}};
      const auto& read = bytes[static_cast<std::size_t>(step.kind)];
      if (!step.reads_previous_output && !read.empty()) row["source_sha256"] = fo4::io::sha256_hex(read);
      steps.push_back(std::move(row));
    }
    return Json{{"ok", plan.ok()},
                {"steps", std::move(steps)},
                {"findings", findings_json(plan.findings)},
                {"shifted_references", plan.shifted_references}};
  });
}

radicle_status radicle_hkx_character_save(const char* request_json, uint8_t** out_json, size_t* out_size) {
  return hkx_reply("unknown exception while saving a character", request_json, out_json, out_size,
                   [](const Json& request) {
    hkx::CharacterSaveRequest save;
    save.overwrite = request.value("overwrite", false);
    save.target_policy = target_refusal;
    for (const auto kind : k_documents) {
      const std::string name = hkx::character_document_kind_name(kind);
      hkx::CharacterSaveStage stage;
      stage.kind = kind;
      stage.source = hkx_text(request, name.c_str());
      stage.target = hkx_text(request, (name + "_out").c_str());
      const auto edits = edits_value(request, name + "_edits", name + " edits");
      if (stage.source.empty()) {
        if (!stage.target.empty() || !edits.is_null()) {
          hkx_refuse("a " + name + " target or edits need a " + name + " source");
        }
        continue;
      }
      stage.expected_source_sha256 = hkx_text(request, (name + "_sha").c_str());
      stage.transform = stage_transform(kind, request, edits, save);
      save.stages.push_back(std::move(stage));
    }

    const auto saved = hkx::save_character(save);
    auto steps = Json::array();
    for (const auto& step : saved.steps) {
      steps.push_back({{"stage", step.stage},
                       {"kind", hkx::character_document_kind_name(step.kind)},
                       {"reads", step.reads},
                       {"writes", step.writes},
                       {"changed", step.changed},
                       {"written", step.written},
                       {"bytes", step.bytes},
                       {"source_sha256", step.source_sha256},
                       {"output_sha256", step.output_sha256}});
    }
    return Json{{"saved", saved.saved},
                {"refusal", saved.refusal},
                {"partial", saved.partial},
                {"failed_stage", saved.failed_stage},
                {"written", saved.written},
                {"backups", saved.backups},
                {"steps", std::move(steps)},
                {"findings", findings_json(saved.plan.findings)},
                {"shifted_references", saved.plan.shifted_references}};
  });
}
