#pragma once

#include "c_api_json_reply.hpp"

#include <fo4/environment/environment.hpp>

#include <string>
#include <utility>
#include <vector>

namespace radicle_c_detail {

struct Refusal {
  std::string code;
  std::string message;
};

inline nlohmann::json edit_reply(nlohmann::json reply, bool changed = false) {
  return {{"reply", std::move(reply)}, {"changed", changed}};
}

inline std::string trimmed(std::string_view value) {
  const auto first = value.find_first_not_of(" \t\r\n");
  if (first == std::string_view::npos) return {};
  return std::string(value.substr(first, value.find_last_not_of(" \t\r\n") - first + 1));
}

inline std::vector<std::string> split_csv(const char* csv) {
  std::vector<std::string> out;
  std::string_view rest = csv != nullptr ? csv : "";
  while (!rest.empty()) {
    const auto comma = rest.find(',');
    if (auto part = trimmed(rest.substr(0, comma)); !part.empty()) out.push_back(std::move(part));
    rest = comma == std::string_view::npos ? std::string_view{} : rest.substr(comma + 1);
  }
  return out;
}

// Constraint: a plugin read on its own guesses master kinds by extension; the loaded files are authoritative.
inline void stamp_from_env(fo4::Plugin& plugin, const fo4::env::Environment& env) {
  for (auto& master : plugin.header.masters) {
    if (const auto index = env.find_plugin(master.key.filename())) master.kind = env.plugins()[*index].kind;
  }
}

template <typename Body>
radicle_status reply_json(const char* what, uint8_t** out_bytes, size_t* out_size, Body body) {
  clear_error();
  if (out_bytes == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_bytes and out_size are required");
  }
  *out_bytes = nullptr;
  *out_size = 0;
  return guard_io_exceptions(what, [&]() -> radicle_status {
    try {
      return copy_json(body(), out_bytes, out_size);
    } catch (const Refusal& refusal) {
      return copy_json({{"refused", {{"code", refusal.code}, {"message", refusal.message}}}}, out_bytes, out_size);
    }
  });
}

}  // namespace radicle_c_detail
