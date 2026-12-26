#include "c_api_hkx_edit_internal.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

namespace {

using namespace radicle_c_detail;
using radicle_hkx_edit::invalid;
using radicle_hkx_edit::Json;
using radicle_hkx_edit::open_pack;
using radicle_hkx_edit::parse;
using radicle_hkx_edit::read_clip_request;
using radicle_hkx_edit::run_clip_ops;
namespace hkx = fo4::hkx;

const char* motion_name(hkx::HkxMotionKind kind) {
  switch (kind) {
    case hkx::HkxMotionKind::None: return "none";
    case hkx::HkxMotionKind::Default: return "default";
    case hkx::HkxMotionKind::Unsupported: return "unsupported";
  }
  return "unknown";
}

Json clip_summary(const hkx::HkxClipEdit& clip) {
  auto tracks = Json::array();
  for (const auto& track : clip.animation.annotation_tracks) {
    tracks.push_back({{"name", track.name}, {"annotations", track.annotations.size()}});
  }
  return {{"frame_count", clip.animation.frame_count},
          {"duration", clip.animation.duration},
          {"track_count", clip.animation.tracks.size()},
          {"motion", motion_name(clip.motion.kind)},
          {"annotation_tracks", std::move(tracks)}};
}

Json edit_report_json(const hkx::HkxEditReport& value) {
  Json out{{"annotations_dropped", value.annotations_dropped},
           {"resampled", value.resampled},
           {"position_error", value.position_error},
           {"rotation_error", value.rotation_error},
           {"scale_error", value.scale_error}};
  if (value.mirrored_pairs > 0) {
    out["mirrored_pairs"] = value.mirrored_pairs;
    out["mirror_unwritten"] = value.mirror_unwritten;
    out["mirror_ambiguous"] = value.mirror_ambiguous;
  }
  return out;
}

std::string save_refusal(hkx::HkxEditStatus status, const hkx::HkxEditReport& saved, const hkx::HkxSaveOptions& save) {
  std::string message = std::string("save refused: ") + hkx::hkx_edit_status_name(status);
  if (status == hkx::HkxEditStatus::BudgetExceeded) {
    message += " (position error " + std::to_string(saved.position_error) + " of " + std::to_string(save.max_position_error) +
               ", rotation error " + std::to_string(saved.rotation_error) + " of " + std::to_string(save.max_rotation_error) +
               ", scale error " + std::to_string(saved.scale_error) + " of " + std::to_string(save.max_scale_error) + ")";
  }
  return message;
}

radicle_status edit_clip(const uint8_t* bytes, size_t size, const uint8_t* skeleton_bytes, size_t skeleton_size,
                         const char* request_json, uint8_t** out_bytes, size_t* out_size, uint8_t** out_report,
                         size_t* out_report_size) {
  Json request;
  if (const auto status = parse(request_json, "request_json", Json::object(), request); status != RADICLE_STATUS_OK)
    return status;
  Json ops;
  hkx::HkxSaveOptions save;
  std::optional<bool> spline;
  if (const auto status = read_clip_request(request, ops, save, spline); status != RADICLE_STATUS_OK)
    return status;

  const auto source = as_bytes(bytes, size);
  hkx::HkxClipEdit clip;
  if (const auto status = hkx::open_clip_edit(source, clip); status != hkx::HkxEditStatus::Ok) {
    const auto reason = hkx::describe_packfile_refusal(source);
    return invalid(std::string("clip open refused: ") + hkx::hkx_edit_status_name(status) +
                   (reason.empty() ? "" : " (" + reason + ")"));
  }

  hkx::HkxSkeleton skeleton;
  hkx::HkxAnimationBinding binding;
  if (skeleton_bytes) {
    hkx::HkxPackfile skeleton_pack;
    if (const auto status = open_pack(skeleton_bytes, skeleton_size, skeleton_pack); status != RADICLE_STATUS_OK)
      return status;
    if (const auto status = hkx::read_skeleton(skeleton_pack, skeleton); status != hkx::HkxStatus::Ok) {
      return fail(RADICLE_STATUS_PARSE_ERROR, ("skeleton read: " + std::string(hkx::status_name(status))).c_str());
    }
    hkx::HkxPackfile packfile;
    if (const auto status = open_pack(bytes, size, packfile); status != RADICLE_STATUS_OK)
      return status;
    if (const auto status = hkx::read_binding(packfile, binding); status != hkx::HkxStatus::Ok) {
      return fail(RADICLE_STATUS_PARSE_ERROR, ("binding read: " + std::string(hkx::status_name(status))).c_str());
    }
  }
  const radicle_hkx_edit::ClipRig rig{skeleton, binding};

  hkx::HkxEditReport report;
  if (const auto status = run_clip_ops(clip, ops, report, skeleton_bytes ? &rig : nullptr);
      status != RADICLE_STATUS_OK) {
    return status;
  }

  save.spline = spline.value_or(clip.animation.kind == hkx::HkxAnimationKind::Spline);
  std::vector<std::byte> produced;
  hkx::HkxEditReport saved;
  if (const auto status = hkx::save_clip_edit(source, clip, save, produced, &saved); status != hkx::HkxEditStatus::Ok) {
    return invalid(save_refusal(status, saved, save));
  }
  Json reply = clip_summary(clip);
  reply["ops"] = ops.size();
  reply["bytes"] = produced.size();
  reply["spline"] = save.spline;
  reply["report"] = edit_report_json(report);
  reply["save_report"] = edit_report_json(saved);
  if (const auto status = radicle_hkx_edit::emit(reply, out_report, out_report_size); status != RADICLE_STATUS_OK)
    return status;
  return radicle_hkx_edit::copy_out_with_report(produced, out_bytes, out_size, out_report, out_report_size);
}

}  // namespace

extern "C" {

radicle_status radicle_hkx_clip_edit(const uint8_t* bytes, size_t size, const char* request_json, uint8_t** out_bytes,
                                     size_t* out_size, uint8_t** out_report, size_t* out_report_size) {
  clear_error();
  zero_outs(out_bytes, out_size, out_report, out_report_size);
  if (!bytes || size == 0 || !request_json || !out_bytes || !out_size || !out_report || !out_report_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size, request_json, out_bytes, out_size, out_report and out_report_size are required");
  }
  return guard_exceptions("unknown exception while editing an HKX clip", [&] {
    return edit_clip(bytes, size, nullptr, 0, request_json, out_bytes, out_size, out_report, out_report_size);
  });
}

radicle_status radicle_hkx_clip_edit_rigged(const uint8_t* bytes, size_t size, const uint8_t* skeleton_bytes,
                                            size_t skeleton_size, const char* request_json, uint8_t** out_bytes,
                                            size_t* out_size, uint8_t** out_report, size_t* out_report_size) {
  clear_error();
  zero_outs(out_bytes, out_size, out_report, out_report_size);
  if (!bytes || size == 0 || !skeleton_bytes || skeleton_size == 0 || !request_json || !out_bytes || !out_size ||
      !out_report || !out_report_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, skeleton_bytes, request_json and all outputs are required");
  }
  return guard_exceptions("unknown exception while editing an HKX clip", [&] {
    return edit_clip(bytes, size, skeleton_bytes, skeleton_size, request_json, out_bytes, out_size, out_report,
                     out_report_size);
  });
}

}  // extern "C"
