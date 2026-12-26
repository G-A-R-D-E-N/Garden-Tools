#include "c_api_hkx_edit_internal.hpp"

#include "fo4/hkx/animation_index.hpp"
#include "fo4/hkx/skeleton.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/io/path_text.hpp"

#include <cstdint>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using namespace radicle_c_detail;
using radicle_hkx_edit::Json;
using radicle_hkx_edit::emit;
using radicle_hkx_edit::invalid;
using radicle_hkx_edit::open_pack;
using radicle_hkx_edit::parse;
namespace hkx = fo4::hkx;
using SaveStatus = hkx::HkxGltfSaveStatus;

constexpr std::uintmax_t k_max_file_bytes = 64ull * 1024 * 1024;

std::vector<std::byte> read_capped(const std::filesystem::path& path) {
  if (!std::filesystem::is_regular_file(path)) throw std::runtime_error(fo4::io::utf8(path) + " is not a file");
  if (std::filesystem::file_size(path) > k_max_file_bytes) throw std::runtime_error(fo4::io::utf8(path) + " is larger than 64 MiB");
  return fo4::io::read_binary_file(path);
}

hkx::HkxGltfUriLoader load_beside(const std::filesystem::path& gltf) {
  const auto folder = std::filesystem::weakly_canonical(std::filesystem::absolute(gltf).parent_path());
  return [folder](std::string_view uri) {
    const auto target = std::filesystem::weakly_canonical(folder / fo4::io::from_utf8(uri));
    const auto relative = target.lexically_relative(folder);
    if (relative.empty() || *relative.begin() == "..") {
      throw std::runtime_error("glTF buffer '" + std::string(uri) + "' is outside the folder of the glTF");
    }
    return read_capped(target);
  };
}

const char* save_hint(SaveStatus status) {
  switch (status) {
    case SaveStatus::BadImport: return " Re-export the glTF against this skeleton.";
    case SaveStatus::BadTemplate: return " Pick a template .hkx that holds one animation and its binding.";
    case SaveStatus::TemplateNoClip: return " Pick a template with exactly one animation clip.";
    case SaveStatus::TemplateNoBinding: return " Pick a template with one animation binding that names its clip.";
    case SaveStatus::TemplateFloatTracks: return " Pick a template with transform tracks only.";
    case SaveStatus::TemplateTrackMap: return " Pick a template whose binding maps each track to one bone of the skeleton.";
    case SaveStatus::UnmappedBone: return " Set add_tracks to true to give them tracks, pick a template whose binding drives them, or remove that animation from the glTF.";
    case SaveStatus::AnnotationsReplaced: return " Set replace_annotations to true to replace the template's notes, or pick a template without any.";
    case SaveStatus::MotionReplaced: return " Set replace_motion to true to replace the template's root motion, or pick a template without any.";
    case SaveStatus::UnsupportedMotion: return " Pick a template whose root-motion frame is a Z-up default frame, or keep the glTF's root still.";
    case SaveStatus::SharedData: return " Pick a template whose clip is not shared with another object.";
    case SaveStatus::OverBudget: return " The saved clip would not match the glTF within the limits, so it was not written; check for a very large movement range or a curve the clip format cannot hold, and simplify or split the glTF animation.";
    case SaveStatus::SkeletonMismatch: return " Pick a template made for this skeleton, or load the skeleton the template names.";
    case SaveStatus::Ok:
    case SaveStatus::WriteFailed:
    case SaveStatus::ReadBack: break;
  }
  return "";
}

Json save_report_json(const hkx::HkxGltfSaveReport& report) {
  return {{"tracks", report.tracks},
          {"frames", report.frames},
          {"frame_rate", report.frame_rate},
          {"duration", report.duration},
          {"animated", report.animated},
          {"reference_tracks", report.reference_tracks},
          {"untracked_bones", report.untracked_bones},
          {"added_tracks", report.added_tracks},
          {"unmapped_joints", report.unmapped_joints},
          {"rest_mismatch", report.rest_mismatch},
          {"weight_channels", report.weight_channels},
          {"non_bone_channels", report.non_bone_channels},
          {"annotations_replaced", report.annotations_replaced},
          {"annotations_written", report.annotations_written},
          {"motion_replaced", report.motion_replaced},
          {"motion_samples", report.motion_samples},
          {"binding_linked", report.binding_linked},
          {"binding_skeleton_name", report.binding_skeleton_name},
          {"skeleton_match", report.skeleton_match},
          {"sampling_error",
           {{"position", report.sampling_position}, {"rotation", report.sampling_rotation}, {"scale", report.sampling_scale}}},
          {"readback_error",
           {{"position", report.readback_position}, {"rotation", report.readback_rotation}, {"scale", report.readback_scale}}}};
}

}  // namespace

radicle_status radicle_hkx_scene_json(const uint8_t* bytes, size_t size, uint8_t** out_json, size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!out_json || !out_size) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_json and out_size are required");
  return guard_exceptions("unknown exception while reading an HKX scene", [&] {
    hkx::HkxPackfile packfile;
    if (const auto status = open_pack(bytes, size, packfile); status != RADICLE_STATUS_OK) return status;
    hkx::HkxSceneStructure scene;
    if (const auto status = hkx::read_scene_structure(packfile, scene); status != hkx::HkxStatus::Ok) {
      return fail(RADICLE_STATUS_PARSE_ERROR, ("scene structure read: " + std::string(hkx::status_name(status))).c_str());
    }
    auto variants = Json::array();
    for (const auto& variant : scene.variants) {
      variants.push_back({{"name", variant.name}, {"declared_class", variant.declared_class}, {"class_name", variant.class_name},
                          {"object", variant.object}, {"signature", variant.signature}, {"layout_known", variant.layout_known}});
    }
    auto objects = Json::array();
    for (const auto& object : scene.scene_objects) {
      objects.push_back({{"class_name", object.class_name}, {"object", object.object}, {"signature", object.signature},
                         {"size", object.size}, {"layout_known", object.layout_known}});
    }
    const Json reply{{"object_count", scene.object_count},
                     {"has_root", scene.has_root},
                     {"variants", std::move(variants)},
                     {"scene_objects", std::move(objects)},
                     {"unknown_classes", scene.unknown_classes},
                     {"diagnostics", scene.diagnostics},
                     {"metadata",
                      {{"decoded", false},
                       {"reason", "units, up axis and environment variables have no verified layout, so they are not read"}}}};
    return emit(reply, out_json, out_size);
  });
}

radicle_status radicle_hkx_gltf_save(const uint8_t* template_bytes, size_t template_size, const uint8_t* skeleton_bytes,
                                     size_t skeleton_size, const char* gltf_path, const char* options_json, uint8_t** out_bytes,
                                     size_t* out_size, uint8_t** out_report, size_t* out_report_size) {
  clear_error();
  zero_outs(out_bytes, out_size, out_report, out_report_size);
  if (!template_bytes || template_size == 0 || !gltf_path || !*gltf_path || !out_bytes || !out_size || !out_report ||
      !out_report_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "template_bytes, template_size, gltf_path and all outputs are required");
  }
  return guard_io_exceptions("unknown exception while saving a glTF animation", [&] {
    Json request;
    if (const auto status = parse(options_json, "options_json", Json::object(), request); status != RADICLE_STATUS_OK) return status;
    if (!request.is_object()) return invalid("options_json must be an object");
    hkx::HkxPackfile packfile;
    if (const auto status = open_pack(skeleton_bytes, skeleton_size, packfile); status != RADICLE_STATUS_OK) return status;
    hkx::HkxSkeleton skeleton;
    if (const auto status = hkx::read_skeleton(packfile, skeleton); status != hkx::HkxStatus::Ok) {
      return fail(RADICLE_STATUS_PARSE_ERROR, ("skeleton read: " + std::string(hkx::status_name(status))).c_str());
    }
    const auto refuse = [&](const char* error, const std::string& message) {
      return emit({{"ok", false}, {"error", error}, {"message", message}}, out_report, out_report_size);
    };

    const auto gltf = fo4::io::from_utf8(gltf_path);
    hkx::HkxGltfOptions options;
    if (const auto name = request.value("animation", std::string()); !name.empty()) options.animation = name;
    if (const auto name = request.value("skin", std::string()); !name.empty()) options.skin = name;
    options.load_uri = load_beside(gltf);
    hkx::HkxGltfImport imported;
    if (const auto status = hkx::import_gltf_animation(read_capped(gltf), skeleton, options, imported);
        status != hkx::HkxGltfStatus::Ok) {
      return refuse("HkxGltfImport", std::string(hkx::hkx_gltf_status_name(status)) + ": " + imported.message);
    }

    hkx::HkxGltfSaveOptions save;
    save.replace_annotations = request.value("replace_annotations", false);
    save.replace_motion = request.value("replace_motion", false);
    save.add_tracks = request.value("add_tracks", false);
    hkx::HkxGltfSave saved;
    if (const auto status = hkx::save_gltf_animation(as_bytes(template_bytes, template_size), skeleton, imported, save, saved);
        status != SaveStatus::Ok) {
      const char* hint = status == SaveStatus::UnmappedBone && save.add_tracks
                             ? " Pick a template whose binding drives them, or remove that animation from the glTF."
                             : save_hint(status);
      return refuse("HkxGltfSave", std::string(hkx::hkx_gltf_save_status_name(status)) + ": " + saved.report.message +
                                       hint + " Nothing was written.");
    }
    const Json reply{{"ok", true}, {"report", save_report_json(saved.report)}};
    if (const auto status = emit(reply, out_report, out_report_size); status != RADICLE_STATUS_OK) return status;
    return radicle_hkx_edit::copy_out_with_report(saved.bytes, out_bytes, out_size, out_report, out_report_size);
  });
}

radicle_status radicle_hkx_gltf_export(const uint8_t* clip_bytes, size_t clip_size, const uint8_t* skeleton_bytes,
                                       size_t skeleton_size, const char* options_json, uint8_t** out_bytes,
                                       size_t* out_size, uint8_t** out_report, size_t* out_report_size) {
  clear_error();
  zero_outs(out_bytes, out_size, out_report, out_report_size);
  if (!out_bytes || !out_size || !out_report || !out_report_size)
    return invalid("all outputs are required");
  return guard_exceptions("unknown exception while exporting a glTF animation", [&] {
    Json request;
    if (const auto status = parse(options_json, "options_json", Json::object(), request); status != RADICLE_STATUS_OK)
      return status;
    if (!request.is_object())
      return invalid("options_json must be an object");
    hkx::HkxPackfile rig;
    if (const auto status = open_pack(skeleton_bytes, skeleton_size, rig); status != RADICLE_STATUS_OK)
      return status;
    hkx::HkxSkeleton skeleton;
    if (const auto status = hkx::read_skeleton(rig, skeleton); status != hkx::HkxStatus::Ok) {
      return fail(RADICLE_STATUS_PARSE_ERROR, ("skeleton read: " + std::string(hkx::status_name(status))).c_str());
    }
    hkx::HkxPackfile packfile;
    if (const auto status = open_pack(clip_bytes, clip_size, packfile); status != RADICLE_STATUS_OK)
      return status;
    hkx::HkxAnimation animation;
    if (const auto status = hkx::read_animation(packfile, animation); status != hkx::HkxStatus::Ok) {
      return fail(RADICLE_STATUS_PARSE_ERROR, ("animation read: " + std::string(hkx::status_name(status))).c_str());
    }
    hkx::HkxAnimationBinding binding;
    if (const auto status = hkx::read_binding(packfile, binding); status != hkx::HkxStatus::Ok) {
      return fail(RADICLE_STATUS_PARSE_ERROR,
                  ("animation binding read: " + std::string(hkx::status_name(status))).c_str());
    }
    hkx::HkxExtractedMotion motion;
    if (const auto status = hkx::read_extracted_motion(packfile, motion); status != hkx::HkxStatus::Ok) {
      return fail(RADICLE_STATUS_PARSE_ERROR, ("root motion read: " + std::string(hkx::status_name(status))).c_str());
    }

    hkx::HkxGltfExportOptions options;
    options.name = request.value("name", std::string());
    hkx::HkxGltfExport exported;
    if (const auto status = hkx::export_gltf_animation(skeleton, animation, binding, motion, options, exported);
        status != hkx::HkxGltfExportStatus::Ok) {
      return emit({{"ok", false},
                   {"error", "HkxGltfExport"},
                   {"message", std::string(hkx::hkx_gltf_export_status_name(status)) + ": " + exported.message}},
                  out_report, out_report_size);
    }
    const Json reply{{"ok", true},
                     {"report",
                      {{"bones", exported.bones},
                       {"animated", exported.animated},
                       {"frames", exported.frames},
                       {"frame_rate", exported.frame_rate},
                       {"duration", exported.duration},
                       {"annotations_written", exported.annotations_written},
                       {"annotations_skipped", exported.annotations_skipped},
                       {"float_tracks", exported.float_tracks},
                       {"root_motion", exported.root_motion}}}};
    if (const auto status = emit(reply, out_report, out_report_size); status != RADICLE_STATUS_OK)
      return status;
    return radicle_hkx_edit::copy_out_with_report(exported.bytes, out_bytes, out_size, out_report, out_report_size);
  });
}
