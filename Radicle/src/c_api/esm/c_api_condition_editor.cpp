#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_json_reply.hpp"
#include "c_api_condition_json.hpp"

#include "fo4/schema/condition_functions.hpp"

#include <algorithm>
#include <cctype>

namespace {

using nlohmann::json;

// Constraint: the editor contract names parameter types in PascalCase ("ActorValue", "WorldSpace"), not the schema's snake_case.
std::string pascal_type(std::string_view snake) {
  std::string out;
  bool upper = true;
  for (const char ch : snake) {
    if (ch == '_') {
      upper = true;
      continue;
    }
    out.push_back(upper ? static_cast<char>(std::toupper(static_cast<unsigned char>(ch))) : ch);
    upper = false;
  }
  return out == "Worldspace" ? "WorldSpace" : out;
}

std::string spaced(std::string_view pascal) {
  std::string out;
  for (std::size_t i = 0; i < pascal.size(); ++i) {
    if (i > 0 && std::isupper(static_cast<unsigned char>(pascal[i])) &&
        !std::isupper(static_cast<unsigned char>(pascal[i - 1]))) {
      out.push_back(' ');
    }
    out.push_back(pascal[i]);
  }
  return out;
}

std::string without_spaces(std::string_view text) {
  std::string out(text);
  out.erase(std::remove(out.begin(), out.end(), ' '), out.end());
  return out;
}

json function_names() {
  std::vector<std::string> names;
  for (const auto& function : fo4::schema::condition_functions()) names.emplace_back(function.name);
  std::sort(names.begin(), names.end(), [](const std::string& left, const std::string& right) {
    return radicle_c_condition::lower(left) < radicle_c_condition::lower(right);
  });
  return json(names);
}

json function_params() {
  auto out = json::object();
  for (const auto index : fo4::schema::condition_editor_function_indices()) {
    const auto* function = fo4::schema::condition_function(index);
    if (function == nullptr) continue;
    auto& entry = out[std::string(function->name)];
    entry = json::array();
    for (const auto& type : radicle_c_condition::editor_param_types(function->name)) {
      const auto editor = radicle_c_condition::editor_for(type);
      entry.push_back({{"label", spaced(type)}, {"kind", editor.kind}, {"types", editor.types}});
    }
  }
  return out;
}

json editor_document() {
  auto run_ons = json::array();
  for (const auto& row : fo4::schema::condition_run_ons()) run_ons.push_back(without_spaces(row.name));
  return {{"functions", function_names()}, {"runOns", std::move(run_ons)}, {"params", function_params()}};
}

}  // namespace

namespace radicle_c_condition {

std::string lower(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return out;
}

std::vector<std::string> editor_param_types(std::string_view function) {
  const auto* found = fo4::schema::condition_function_by_name(function);
  if (found == nullptr) return {};
  const auto editor = fo4::schema::condition_editor_function_indices();
  if (!std::binary_search(editor.begin(), editor.end(), found->index)) return {};
  std::vector<std::string> out;
  for (const auto* parameter : found->parameters) {
    if (parameter == nullptr) break;
    out.push_back(pascal_type(parameter->name));
  }
  return out;
}

EditorKind editor_for(std::string_view param_type) {
  struct Row {
    std::string_view type;
    std::string_view records;
  };
  static constexpr Row k_records[] = {
      {"actor", "PlacedNpc"},
      {"actorbase", "Npc"},
      {"actorvalue", "ActorValueInformation"},
      {"associationtype", "AssociationType"},
      {"baseeffect", "MagicEffect"},
      {"baseobject", ""},
      {"cell", "Cell"},
      {"class", "Class"},
      {"damagetype", "DamageType"},
      {"effectitem", "Ingestible,ObjectEffect,Ingredient,Spell"},
      {"encounterzone", "EncounterZone"},
      {"equiptype", "EquipType"},
      {"eventdata", "Location,Keyword,FormList"},
      {"faction", "Faction"},
      {"factionnull", "Faction"},
      {"formlist", "FormList"},
      {"furniture", "Furniture"},
      {"global", "Global"},
      {"idleform", "IdleAnimation"},
      {"keyword", "Keyword"},
      {"location", "Location"},
      {"locationreftype", "LocationReferenceType"},
      {"owner", "Faction,Npc"},
      {"package", "Package"},
      {"perk", "Perk"},
      {"quest", "Quest"},
      {"race", "Race"},
      {"reference", "PlacedObject,PlacedNpc"},
      {"region", "Region"},
      {"scene", "Scene"},
      {"voicetype", "VoiceType"},
      {"weather", "Weather"},
      {"worldspace", "Worldspace"},
  };
  const auto wanted = lower(param_type);
  for (const auto& row : k_records) {
    if (row.type == wanted) return {"record", row.records};
  }
  if (wanted == "string" || wanted == "event") return {"text", ""};
  return {"number", ""};
}

std::string run_on_name(std::uint32_t value) {
  const auto* row = fo4::schema::condition_run_on(value);
  return row == nullptr ? std::string{} : without_spaces(row->name);
}

std::optional<std::uint32_t> run_on_value(std::string_view name) {
  const auto wanted = lower(name);
  for (const auto& row : fo4::schema::condition_run_ons()) {
    if (lower(without_spaces(row.name)) == wanted) return row.value;
  }
  return std::nullopt;
}

}  // namespace radicle_c_condition

radicle_status radicle_condition_editor_json(uint8_t** out_text, size_t* out_size) {
  radicle_c_detail::clear_error();
  if (out_text == nullptr || out_size == nullptr) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_text and out_size are required");
  }
  *out_text = nullptr;
  *out_size = 0;
  return radicle_c_env_detail::guarded("unknown exception while listing condition functions", [&] {
    return radicle_c_detail::copy_json(editor_document(), out_text, out_size);
  });
}
