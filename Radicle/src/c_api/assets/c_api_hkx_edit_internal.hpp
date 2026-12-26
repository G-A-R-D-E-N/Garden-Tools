#pragma once

#include "../core/c_api_internal.hpp"
#include "fo4/c_api_hkx_edit.h"
#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/character_workspace.hpp"
#include "fo4/hkx/packfile.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <cstdlib>
#include <optional>
#include <string>

namespace radicle_hkx_edit {

using Json = nlohmann::json;

inline const radicle_c_detail::CopyMessages k_bytes{"out_bytes and out_size are required", "failed to allocate HKX bytes"};
inline const radicle_c_detail::CopyMessages k_text{"out_json and out_size are required", "failed to allocate HKX JSON"};

template <class Bytes>
inline radicle_status copy_out_with_report(const Bytes& bytes, uint8_t** out_bytes, size_t* out_size,
                                           uint8_t** out_report, size_t* out_report_size) {
  const auto status = radicle_c_detail::copy_out_bytes(bytes, out_bytes, out_size, k_bytes);
  if (status != RADICLE_STATUS_OK) {
    std::free(*out_report);
    *out_report = nullptr;
    *out_report_size = 0;
  }
  return status;
}

inline radicle_status invalid(const std::string& message) {
  return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, message.c_str());
}

// Invariant: a NULL or empty text reads as `fallback`, so an optional argument needs no caller-side default.
inline radicle_status parse(const char* text, const char* what, const Json& fallback, Json& out) {
  if (!text || !*text) {
    out = fallback;
    return RADICLE_STATUS_OK;
  }
  out = Json::parse(text, nullptr, false);
  if (out.is_discarded()) return invalid(std::string(what) + " is not valid JSON");
  return RADICLE_STATUS_OK;
}

inline radicle_status emit(const Json& value, uint8_t** out, size_t* out_size) {
  return radicle_c_detail::copy_out_bytes(value.dump(-1, ' ', false, Json::error_handler_t::replace), out, out_size, k_text);
}

inline radicle_status open_pack(const uint8_t* bytes, size_t size, fo4::hkx::HkxPackfile& out) {
  if (!bytes || size == 0) return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes and size are required");
  const auto source = radicle_c_detail::as_bytes(bytes, size);
  const auto status = fo4::hkx::read_packfile(source, out);
  if (status == fo4::hkx::HkxStatus::Ok) return RADICLE_STATUS_OK;
  auto why = fo4::hkx::describe_packfile_refusal(source);
  if (why.empty()) why = "packfile read: " + std::string(fo4::hkx::status_name(status));
  return radicle_c_detail::fail(RADICLE_STATUS_PARSE_ERROR, why.c_str());
}

inline Json optional_json(const std::optional<float>& value) { return value ? Json(*value) : Json(nullptr); }

inline constexpr std::array<const char*, 6> k_constraint_kinds{"unknown", "fixed", "hinge", "limited_hinge", "ball_and_socket", "ragdoll"};

radicle_status read_clip_request(const Json& request, Json& ops, fo4::hkx::HkxSaveOptions& save, std::optional<bool>& spline);
struct ClipRig {
  const fo4::hkx::HkxSkeleton& skeleton;
  const fo4::hkx::HkxAnimationBinding& binding;
};

radicle_status run_clip_ops(fo4::hkx::HkxClipEdit& clip, const Json& ops, fo4::hkx::HkxEditReport& report,
                            const ClipRig* rig);

}  // namespace radicle_hkx_edit
