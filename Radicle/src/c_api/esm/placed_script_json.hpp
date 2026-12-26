#pragma once

#include "fo4/forms/cell_edit.hpp"

#include <nlohmann/json.hpp>

#include <string>

namespace fo4::c_api {

// Constraint: throws nlohmann::json::exception or std::exception on a malformed entry, so call it under a guard.
bool json_script_edits(const std::string& key, const nlohmann::json& list, fo4::forms::PlacedReferenceEdit& out);

}  // namespace fo4::c_api
