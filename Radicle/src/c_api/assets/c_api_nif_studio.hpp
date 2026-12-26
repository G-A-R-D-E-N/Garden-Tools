#pragma once

#include "../core/c_api_internal.hpp"
#include "c_api_nif_internal.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <cstdint>
#include <filesystem>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace nif_studio {

using nlohmann::json;
using radicle_c_detail::CopyMessages;

inline constexpr CopyMessages k_bytes_messages{"the output buffers are required", "failed to allocate the result"};

inline json parse_request(const char* text) {
  if (text == nullptr || *text == '\0') return json::object();
  json value = json::parse(text, nullptr, false);
  if (value.is_discarded() || !value.is_object()) throw std::invalid_argument("request_json must be a JSON object");
  return value;
}

inline const json* field(const json& request, std::string_view key) {
  const auto found = request.find(key);
  return found == request.end() || found->is_null() ? nullptr : &*found;
}

inline std::string text_field(const json& request, std::string_view key) {
  const auto* value = field(request, key);
  if (value == nullptr) return {};
  if (!value->is_string()) throw std::invalid_argument(std::string(key) + " must be a string");
  return value->get<std::string>();
}

inline bool flag_field(const json& request, std::string_view key, bool fallback = false) {
  const auto* value = field(request, key);
  if (value == nullptr) return fallback;
  if (!value->is_boolean()) throw std::invalid_argument(std::string(key) + " must be true or false");
  return value->get<bool>();
}

inline std::optional<float> number_field(const json& request, std::string_view key) {
  const auto* value = field(request, key);
  if (value == nullptr) return std::nullopt;
  if (!value->is_number()) throw std::invalid_argument(std::string(key) + " must be a number");
  const double number = value->get<double>();
  if (!std::isfinite(number) || std::fabs(number) > std::numeric_limits<float>::max()) {
    throw std::invalid_argument(std::string(key) + " must be a finite number");
  }
  return static_cast<float>(number);
}

inline std::uint32_t whole_value(const json& value, std::string_view label) {
  if (!value.is_number_integer() || (!value.is_number_unsigned() && value.get<std::int64_t>() < 0) ||
      value.get<std::uint64_t>() > std::numeric_limits<std::uint32_t>::max()) {
    throw std::invalid_argument(std::string(label) + " must be a whole number from 0 to 4294967295");
  }
  return value.get<std::uint32_t>();
}

inline std::optional<std::uint32_t> whole_field(const json& request, std::string_view key) {
  const auto* value = field(request, key);
  if (value == nullptr) return std::nullopt;
  return whole_value(*value, key);
}

inline std::uint32_t required_whole(const json& request, std::string_view key) {
  const auto value = whole_field(request, key);
  if (!value) throw std::invalid_argument(std::string(key) + " is required");
  return *value;
}

inline std::vector<std::uint32_t> whole_list(const json& request, std::string_view key) {
  std::vector<std::uint32_t> out;
  const auto* value = field(request, key);
  if (value == nullptr) return out;
  if (!value->is_array()) throw std::invalid_argument(std::string(key) + " must be a list of whole numbers");
  for (const auto& entry : *value) out.push_back(whole_value(entry, key));
  return out;
}

inline std::vector<std::string> text_list(const json& request, std::string_view key) {
  std::vector<std::string> out;
  const auto* value = field(request, key);
  if (value == nullptr) return out;
  if (!value->is_array()) throw std::invalid_argument(std::string(key) + " must be a list of strings");
  for (const auto& entry : *value) {
    if (!entry.is_string()) throw std::invalid_argument(std::string(key) + " must be a list of strings");
    out.push_back(entry.get<std::string>());
  }
  return out;
}

inline std::filesystem::path path_field(const json& request, std::string_view key) {
  const auto text = text_field(request, key);
  return text.empty() ? std::filesystem::path{} : radicle_c_detail::utf8_path(text);
}

inline radicle_status put_report(const json& report, std::uint8_t** out, std::size_t* out_size) {
  const std::string text = report.dump(-1, ' ', false, json::error_handler_t::replace);
  return radicle_c_detail::copy_out_bytes(std::string_view(text), out, out_size, k_bytes_messages);
}

template <typename Body>
radicle_status guarded(const char* what, Body body) {
  return radicle_c_detail::guard_io_exceptions(what, [&]() -> radicle_status {
    try {
      return body();
    } catch (const json::exception& error) {
      return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, error.what());
    }
  });
}

inline std::string message_of(const std::exception& error) {
  if (const auto* parse = dynamic_cast<const fo4::parse_error*>(&error)) return parse->parse_message();
  return error.what();
}

inline void zero(std::uint8_t** bytes, std::size_t* size) {
  if (bytes) *bytes = nullptr;
  if (size) *size = 0;
}

// Returns false when op is not a skin tool op.
bool run_skin_tool_op(std::string_view op, const fo4::nif::NifFile& file, const json& request, std::vector<std::byte>& bytes,
                      json& out);

}  // namespace nif_studio
