#pragma once

#include "c_api_internal.hpp"

#include <nlohmann/json.hpp>

namespace radicle_c_detail {

inline radicle_status copy_json(const nlohmann::json& value, uint8_t** out_text, size_t* out_size) {
  const auto text = value.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
  return copy_out_bytes(std::string_view(text), out_text, out_size);
}

inline std::vector<std::string> string_list(const char* const* items, size_t count) {
  std::vector<std::string> out;
  out.reserve(count);
  for (size_t i = 0; items != nullptr && i < count; ++i) {
    if (items[i] != nullptr) out.emplace_back(items[i]);
  }
  return out;
}

}  // namespace radicle_c_detail
