#include "c_api_hkx_edit_internal.hpp"

#include "fo4/hkx/platform_layout.hpp"
#include "fo4/hkx/retarget.hpp"
#include "fo4/hkx/skeleton.hpp"

#include <string>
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

radicle_status open_rig(const uint8_t* bytes, size_t size, hkx::HkxSkeleton& out) {
  std::vector<std::byte> converted;
  if (bytes && hkx::is_ps4_packfile(as_bytes(bytes, size))) {
    hkx::HkxPackfileConversion conversion = hkx::convert_packfile_platform(as_bytes(bytes, size), hkx::HkxPlatform::Pc);
    if (conversion.status != hkx::HkxPackfileConvertStatus::Ok) {
      return fail(RADICLE_STATUS_PARSE_ERROR, ("PS4 skeleton: " + conversion.reason).c_str());
    }
    converted = std::move(conversion.bytes);
    bytes = reinterpret_cast<const uint8_t*>(converted.data());
    size = converted.size();
  }
  hkx::HkxPackfile packfile;
  if (const auto status = open_pack(bytes, size, packfile); status != RADICLE_STATUS_OK) return status;
  if (const auto status = hkx::read_skeleton(packfile, out); status != hkx::HkxStatus::Ok) {
    return fail(RADICLE_STATUS_PARSE_ERROR, ("skeleton read: " + std::string(hkx::status_name(status))).c_str());
  }
  return RADICLE_STATUS_OK;
}

bool read_limb_names(const Json& entry, hkx::HkxLimb& out) {
  for (const auto& [name, into] : {std::pair{"root", &out.root}, std::pair{"middle", &out.middle}, std::pair{"end", &out.end}}) {
    if (!entry.contains(name) || !entry[name].is_string()) return false;
    *into = entry[name].get<std::string>();
  }
  return true;
}

radicle_status read_feet(const Json& value, std::vector<hkx::HkxLimb>& out) {
  for (const Json& entry : value) {
    hkx::HkxLimb limb;
    if (!entry.is_object() || entry.size() != 3 || !read_limb_names(entry, limb)) {
      return invalid("each feet entry needs a root, a middle and an end bone name");
    }
    out.push_back(std::move(limb));
  }
  return RADICLE_STATUS_OK;
}

radicle_status read_grips(const Json& value, std::vector<hkx::HkxHandGrip>& out) {
  for (const Json& entry : value) {
    hkx::HkxHandGrip grip;
    if (!entry.is_object() || !read_limb_names(entry, grip.arm) || !entry.contains("anchor") || !entry["anchor"].is_string()) {
      return invalid("each grips entry needs a root, a middle, an end and an anchor bone name");
    }
    grip.anchor = entry["anchor"].get<std::string>();
    std::size_t known = 4;
    for (const auto& [name, into] : {std::pair{"hold_within", &grip.hold_within}, std::pair{"release_beyond", &grip.release_beyond}}) {
      if (!entry.contains(name)) continue;
      if (!entry[name].is_number()) return invalid("grip distances must be numbers");
      *into = entry[name].get<float>();
      ++known;
    }
    if (entry.size() != known) return invalid("a grips entry has an unknown member");
    out.push_back(std::move(grip));
  }
  return RADICLE_STATUS_OK;
}

radicle_status read_retarget_options(const Json& request, hkx::HkxRetargetOptions& out, bool& preview) {
  if (!request.is_object()) return invalid("options_json must be an object");
  for (const auto& [key, value] : request.items()) {
    if (key == "match_names" && value.is_boolean()) {
      out.match_names = value.get<bool>();
    } else if (key == "preview" && value.is_boolean()) {
      preview = value.get<bool>();
    } else if (key == "bone_map" && value.is_array()) {
      for (const Json& entry : value) {
        if (!entry.is_object() || !entry.contains("source") || !entry.contains("target") || !entry["source"].is_string() ||
            !entry["target"].is_string()) {
          return invalid("each bone_map entry needs a source and a target name");
        }
        out.bone_map.push_back({entry["source"].get<std::string>(), entry["target"].get<std::string>()});
      }
    } else if (key == "feet" && value.is_array()) {
      if (const auto status = read_feet(value, out.feet); status != RADICLE_STATUS_OK) return status;
    } else if (key == "grips" && value.is_array()) {
      if (const auto status = read_grips(value, out.grips); status != RADICLE_STATUS_OK) return status;
    } else {
      return invalid("options_json has an unknown member or a member of the wrong type: " + key);
    }
  }
  return RADICLE_STATUS_OK;
}

Json report_json(hkx::HkxRetargetStatus status, const hkx::HkxRetargetReport& report, const hkx::HkxSkeleton& source,
                 const hkx::HkxSkeleton& target) {
  Json mapped = Json::array();
  for (const hkx::HkxBonePair& pair : report.map.mapped) mapped.push_back({{"source", pair.source}, {"target", pair.target}});
  return {{"ok", status == hkx::HkxRetargetStatus::Ok},
          {"status", hkx::hkx_retarget_status_name(status)},
          {"message", report.message},
          {"source_skeleton", source.name},
          {"target_skeleton", target.name},
          {"source_bones", source.bone_names},
          {"target_bones", target.bone_names},
          {"mapped", std::move(mapped)},
          {"unmatched_source", report.map.unmatched_source},
          {"unmatched_target", report.map.unmatched_target},
          {"clips", report.clips},
          {"frames", report.frames},
          {"tracks", report.tracks},
          {"scale", report.scale},
          {"additive", report.additive},
          {"converted_from_ps4", report.converted_from_ps4},
          {"limbs_skipped", report.limbs_skipped},
          {"unreached", report.unreached},
          {"readback_position", report.readback_position},
          {"readback_rotation", report.readback_rotation}};
}

}  // namespace

radicle_status radicle_hkx_retarget(const uint8_t* clip_bytes, size_t clip_size, const uint8_t* source_skeleton_bytes,
                                    size_t source_skeleton_size, const uint8_t* target_skeleton_bytes,
                                    size_t target_skeleton_size, const uint8_t* source_pose_bytes, size_t source_pose_size,
                                    const uint8_t* target_pose_bytes, size_t target_pose_size, const char* options_json,
                                    uint8_t** out_bytes, size_t* out_size, uint8_t** out_report, size_t* out_report_size) {
  clear_error();
  zero_outs(out_bytes, out_size, out_report, out_report_size);
  if (!out_bytes || !out_size || !out_report || !out_report_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "all outputs are required");
  }
  return guard_exceptions("unknown exception while retargeting an HKX animation", [&] {
    Json request;
    if (const auto status = parse(options_json, "options_json", Json::object(), request); status != RADICLE_STATUS_OK) return status;
    hkx::HkxRetargetOptions options;
    bool preview = false;
    if (const auto status = read_retarget_options(request, options, preview); status != RADICLE_STATUS_OK) return status;
    if (!preview && (!clip_bytes || clip_size == 0)) return invalid("clip_bytes and clip_size are required");
    hkx::HkxSkeleton source;
    if (const auto status = open_rig(source_skeleton_bytes, source_skeleton_size, source); status != RADICLE_STATUS_OK) return status;
    hkx::HkxSkeleton target;
    if (const auto status = open_rig(target_skeleton_bytes, target_skeleton_size, target); status != RADICLE_STATUS_OK) return status;

    const bool source_posed = source_pose_bytes && source_pose_size != 0;
    const bool target_posed = target_pose_bytes && target_pose_size != 0;
    if (source_posed != target_posed) return invalid("calibration needs a pose for both skeletons or for neither");

    hkx::HkxRetarget result;
    auto status = hkx::HkxRetargetStatus::Ok;
    if (source_posed && !preview) {
      status = hkx::read_retarget_pose(as_bytes(source_pose_bytes, source_pose_size), source, options.source_pose,
                                       result.report.message);
      if (status == hkx::HkxRetargetStatus::Ok) {
        status = hkx::read_retarget_pose(as_bytes(target_pose_bytes, target_pose_size), target, options.target_pose,
                                         result.report.message);
      }
    }
    if (status == hkx::HkxRetargetStatus::Ok) {
      status = preview ? hkx::map_retarget_bones(source, target, options, result.report.map, result.report.message)
                       : hkx::retarget_clip(as_bytes(clip_bytes, clip_size), source, target, options, result);
    }
    if (const auto emitted = emit(report_json(status, result.report, source, target), out_report, out_report_size);
        emitted != RADICLE_STATUS_OK) {
      return emitted;
    }
    if (result.bytes.empty()) return RADICLE_STATUS_OK;
    return radicle_hkx_edit::copy_out_with_report(result.bytes, out_bytes, out_size, out_report, out_report_size);
  });
}
