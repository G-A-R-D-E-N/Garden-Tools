#pragma once

#include "fo4/c_api_conditions.h"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/ctda.hpp"

#include <nlohmann/json.hpp>

#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace radicle_c_condition {

struct EditorKind {
  std::string_view kind;
  std::string_view types;
};

std::string lower(std::string_view text);
std::vector<std::string> editor_param_types(std::string_view function);
EditorKind editor_for(std::string_view param_type);
std::string run_on_name(std::uint32_t value);
std::optional<std::uint32_t> run_on_value(std::string_view name);
nlohmann::json describe_condition(const fo4::CtdaCondition& condition, const fo4::Plugin& plugin);

// Constraint: throws std::invalid_argument when a row cannot be built.
std::vector<fo4::CtdaCondition> build_rows(const nlohmann::json& document, const fo4::Plugin& plugin);

// Constraint: scope_path NULL or empty names the record's own list, exactly as radicle_record_conditions reads it.
radicle_status read_conditions(fo4::Plugin& plugin, const fo4::FormKey& key, const char* scope_path,
                               std::vector<fo4::CtdaCondition>& out);
// Constraint: padding_preserved is set only when every padded row of a scene list reappears with its original bytes.
radicle_status write_conditions(fo4::Plugin& plugin, const fo4::FormKey& key, const char* scope_path,
                                std::span<const fo4::CtdaCondition> conditions, bool padding_preserved,
                                radicle_condition_write_status& status);

}  // namespace radicle_c_condition
