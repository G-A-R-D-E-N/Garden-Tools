#pragma once

#include <nlohmann/json.hpp>
#include <string>
#include <string_view>

namespace fo4::yaml {

std::string dump_document(const nlohmann::json& value);

// Constraint: accepts block and single-line flow collections only; anchors, aliases, tags and block scalars throw.
nlohmann::json parse_yaml_document(std::string_view text);

}
