#pragma once

#include "../core/c_api_json_reply.hpp"

#include "fo4/hkx/animation_index.hpp"

#include <filesystem>
#include <functional>
#include <stdexcept>
#include <string>

namespace radicle_c_detail {

struct HkxRequestError : std::runtime_error {
  HkxRequestError(radicle_status code, const std::string& message) : std::runtime_error(message), status(code) {}
  radicle_status status;
};

[[noreturn]] inline void hkx_refuse(const std::string& message) {
  throw HkxRequestError(RADICLE_STATUS_INVALID_ARGUMENT, message);
}

std::string hkx_text(const nlohmann::json& request, const char* key);
std::filesystem::path hkx_path(const nlohmann::json& request, const char* key);
fo4::hkx::AnimationSourceRequest hkx_sources(const nlohmann::json& request);
radicle_status hkx_reply(const char* what, const char* request_json, uint8_t** out_json, size_t* out_size,
                         const std::function<nlohmann::json(const nlohmann::json&)>& body);

}  // namespace radicle_c_detail
