#pragma once

#include "debug_tools.hpp"

#include "../core/c_api_env_internal.hpp"

#include <filesystem>
#include <system_error>

namespace radicle_debug_tools {

struct Side {
  std::string label;
  std::string source;
  std::string value;
};

inline void to_json(json& out, const Side& value) { out = side(value.label, value.source, value.value); }

// The host resolves the source plugin and checks the scratch folder before a tool gets it.
struct Ctx {
  const json& context;
  std::filesystem::path scratch;

  std::string param(const char* name) const { return text_field(context, name); }
  std::filesystem::path path(const char* name) const {
    const auto text = param(name);
    return text.empty() ? std::filesystem::path{} : radicle_c_detail::utf8_path(text);
  }
};

struct EmptyScratchCleanup {
  std::filesystem::path folder;
  ~EmptyScratchCleanup() {
    std::error_code error;
    if (std::filesystem::is_empty(folder, error) && !error) std::filesystem::remove(folder, error);
  }
};

void plugin_row_roundtrip(Ctx& c, Row& d);
void previs_vanilla_baseline(Ctx& c, Row& d);

}  // namespace radicle_debug_tools
