#include "fo4/c_api_nif.h"

#include "../core/c_api_internal.hpp"
#include "c_api_hkx_request.hpp"
#include "fo4/weapon/weapon_clips.hpp"
#include "fo4/weapon/weapon_fit.hpp"

#include <nlohmann/json.hpp>

#include <cstdint>
#include <span>
#include <string>

namespace {

using namespace radicle_c_detail;

fo4::weapon::WeaponFiles weapon_files(const radicle_nif_weapon_files& files) {
  return {as_bytes(files.weapon, files.weapon_size), as_bytes(files.attachment, files.attachment_size),
          as_bytes(files.skeleton, files.skeleton_size), as_bytes(files.clip, files.clip_size),
          as_bytes(files.body, files.body_size), as_bytes(files.base_clip, files.base_clip_size)};
}

}  // namespace

radicle_status radicle_nif_weapon_json(const radicle_nif_weapon_files* files,
                                       const char* request_json,
                                       uint8_t** out_json,
                                       size_t* out_size) {
  clear_error();
  if (out_json) *out_json = nullptr;
  if (out_size) *out_size = 0;
  if (!files || !request_json || !out_json || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "files, request_json, out_json and out_size are required");
  }
  return guard_exceptions("unknown exception while posing the weapon", [&] {
    const auto reply = fo4::weapon::weapon_report_json(weapon_files(*files), request_json);
    return copy_out_bytes(std::string_view(reply), out_json, out_size);
  });
}

radicle_status radicle_nif_weapon_write(const radicle_nif_weapon_files* files,
                                        const char* request_json,
                                        uint8_t** out_bytes,
                                        size_t* out_size,
                                        uint8_t** out_report,
                                        size_t* out_report_size) {
  clear_error();
  if (out_bytes) *out_bytes = nullptr;
  if (out_size) *out_size = 0;
  if (out_report) *out_report = nullptr;
  if (out_report_size) *out_report_size = 0;
  if (!files || !request_json || !out_bytes || !out_size || !out_report || !out_report_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "files, request_json, out_bytes, out_size, out_report and out_report_size are required");
  }
  return guard_exceptions("unknown exception while writing the weapon", [&] {
    const auto result = fo4::weapon::weapon_export(weapon_files(*files), request_json);
    auto status = copy_out_bytes(std::string_view(result.report), out_report, out_report_size);
    if (status != RADICLE_STATUS_OK) return status;
    status = copy_out_bytes(std::span<const std::byte>(result.nif), out_bytes, out_size);
    if (status != RADICLE_STATUS_OK) {
      radicle_free_bytes(*out_report);
      *out_report = nullptr;
      *out_report_size = 0;
    }
    return status;
  });
}

radicle_status radicle_nif_weapon_sheet(const radicle_nif_weapon_files* files,
                                        const char* request_json,
                                        uint8_t** out_png,
                                        size_t* out_size,
                                        uint8_t** out_report,
                                        size_t* out_report_size) {
  clear_error();
  if (out_png) *out_png = nullptr;
  if (out_size) *out_size = 0;
  if (out_report) *out_report = nullptr;
  if (out_report_size) *out_report_size = 0;
  if (!files || !request_json || !out_png || !out_size || !out_report || !out_report_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "files, request_json, out_png, out_size, out_report and out_report_size are required");
  }
  return guard_exceptions("unknown exception while drawing the weapon sheet", [&] {
    const auto result = fo4::weapon::weapon_sheet(weapon_files(*files), request_json);
    auto status = copy_out_bytes(std::string_view(result.report), out_report, out_report_size);
    if (status != RADICLE_STATUS_OK) return status;
    status = copy_out_bytes(std::span<const std::uint8_t>(result.png), out_png, out_size);
    if (status != RADICLE_STATUS_OK) {
      radicle_free_bytes(*out_report);
      *out_report = nullptr;
      *out_report_size = 0;
    }
    return status;
  });
}

radicle_status radicle_nif_weapon_clips_json(const char* request_json, uint8_t** out_json, size_t* out_size) {
  return hkx_reply("unknown exception while finding weapon animations", request_json, out_json, out_size,
                   [](const nlohmann::json& request) {
                     return nlohmann::json::parse(fo4::weapon::weapon_clips_json(
                         hkx_sources(request), hkx_text(request, "plugin"), hkx_text(request, "weapon")));
                   });
}

radicle_status radicle_nif_weapon_clip_read(const char* request_json, uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  if (out_bytes) *out_bytes = nullptr;
  if (out_size) *out_size = 0;
  if (!request_json || !out_bytes || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "request_json, out_bytes and out_size are required");
  }
  return guard_io_exceptions("unknown exception while reading a weapon animation", [&]() -> radicle_status {
    const auto request = nlohmann::json::parse(request_json, nullptr, false);
    if (!request.is_object()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "request_json must be a JSON object");
    try {
      const auto bytes = fo4::weapon::read_weapon_clip(hkx_sources(request), hkx_text(request, "path"));
      return copy_out_bytes(std::span<const std::byte>(bytes), out_bytes, out_size);
    } catch (const HkxRequestError& error) {
      return fail(error.status, error.what());
    } catch (const fo4::hkx::AnimationSourceError& error) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, error.what());
    } catch (const fo4::archive::AssetPathError& error) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, error.what());
    }
  });
}
