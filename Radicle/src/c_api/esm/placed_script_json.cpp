#include "placed_script_json.hpp"

#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace {

using Edit = fo4::forms::PlacedReferenceEdit;

std::optional<std::int64_t> integer_in(const nlohmann::json& value, std::int64_t min, std::int64_t max) {
  if (!value.is_number_integer()) return std::nullopt;
  if (value.is_number_unsigned() && value.get<std::uint64_t>() > static_cast<std::uint64_t>(max)) return std::nullopt;
  const auto number = value.get<std::int64_t>();
  if (number < min || number > max) return std::nullopt;
  return number;
}

bool read_index(const nlohmann::json& value, std::size_t& out) {
  const auto number = integer_in(value, 0, std::numeric_limits<std::int32_t>::max());
  if (number) out = static_cast<std::size_t>(*number);
  return number.has_value();
}

bool read_path(const nlohmann::json& entry, std::vector<std::size_t>& path) {
  if (!entry.contains("path")) return true;
  const auto& steps = entry.at("path");
  if (!steps.is_array() || steps.empty()) return false;
  for (const auto& step : steps) {
    std::size_t index = 0;
    if (!read_index(step, index)) return false;
    path.push_back(index);
  }
  return true;
}

bool read_text(const nlohmann::json& value, std::string& out) {
  if (!value.is_string()) return false;
  out = value.get<std::string>();
  return out.find('\0') == std::string::npos;
}

bool read_name(const nlohmann::json& value, std::string& out) {
  return read_text(value, out) && !out.empty();
}

bool read_value(const nlohmann::json& entry, fo4::VmadValue& out) {
  const auto kind = entry.at("kind").get<std::string>();
  const nlohmann::json none;
  const auto& raw = entry.contains("value") ? entry.at("value") : none;
  if (entry.contains("alias") && kind != "object") return false;
  if (kind == "object") {
    if (!raw.is_null() && !raw.is_string()) return false;
    fo4::VmadObjectValue object;
    if (raw.is_string() && !raw.get<std::string>().empty()) object.target = fo4::FormKey::parse(raw.get<std::string>());
    if (entry.contains("alias") && !entry.at("alias").is_null()) {
      const auto alias = integer_in(entry.at("alias"), -32768, 32767);
      if (!alias) return false;
      object.alias = static_cast<std::int16_t>(*alias);
    }
    out = object;
    return true;
  }
  if (kind == "string") {
    std::string text;
    if (!read_text(raw, text)) return false;
    out = std::move(text);
    return true;
  }
  if (kind == "int") {
    const auto number = integer_in(raw, std::numeric_limits<std::int32_t>::min(), std::numeric_limits<std::int32_t>::max());
    if (!number) return false;
    out = static_cast<std::int32_t>(*number);
    return true;
  }
  if (kind == "float") {
    if (!raw.is_number() || !std::isfinite(raw.get<float>())) return false;
    out = raw.get<float>();
    return true;
  }
  if (kind != "bool" || !raw.is_boolean()) return false;
  out = raw.get<bool>();
  return true;
}

bool read_members(const nlohmann::json& entry, std::vector<fo4::VmadMemberDeclaration>& out) {
  if (!entry.contains("members")) return true;
  const auto& members = entry.at("members");
  if (!members.is_array()) return false;
  for (const auto& member : members) {
    fo4::VmadMemberDeclaration declaration;
    if (!read_name(member.at("name"), declaration.name) || !read_name(member.at("type"), declaration.type)) return false;
    out.push_back(std::move(declaration));
  }
  return true;
}

bool script_value(const nlohmann::json& entry, Edit& out) {
  fo4::forms::PlacedScriptValueEdit item;
  if (!read_index(entry.at("script"), item.script) || !read_index(entry.at("property"), item.property)) return false;
  if (entry.contains("element") && (entry.contains("path") || !read_index(entry.at("element"), item.element))) {
    return false;
  }
  if (!read_path(entry, item.path) || !read_value(entry, item.value)) return false;
  out.script_values.push_back(std::move(item));
  return true;
}

bool script_array(const nlohmann::json& entry, Edit& out) {
  fo4::forms::PlacedScriptArrayEdit item;
  if (!read_index(entry.at("script"), item.script) || !read_index(entry.at("property"), item.property)) return false;
  if (!read_path(entry, item.path)) return false;
  const auto op = entry.at("op").get<std::string>();
  if (op == "remove") {
    if (entry.contains("kind") || entry.contains("value")) return false;
    item.edit.remove = true;
    if (!read_index(entry.at("index"), item.edit.index)) return false;
  } else if (op != "append" || entry.contains("index")) {
    return false;
  } else if (entry.contains("members")) {
    std::vector<fo4::VmadMemberDeclaration> members;
    if (entry.contains("kind") || !read_members(entry, members)) return false;
    item.edit.blank = fo4::blank_vmad_struct(members);
  } else if (entry.contains("kind")) {
    fo4::VmadValue element;
    if (!read_value(entry, element)) return false;
    item.edit.value = std::move(element);
  } else if (entry.contains("value") || entry.contains("alias")) {
    return false;
  }
  out.script_arrays.push_back(std::move(item));
  return true;
}

bool script_structure(const nlohmann::json& entry, Edit& out) {
  using Op = fo4::forms::PlacedScriptStructureEdit::Op;
  fo4::forms::PlacedScriptStructureEdit item;
  const auto op = entry.at("op").get<std::string>();
  if (op == "addScript") {
    item.op = Op::add_script;
    if (!read_name(entry.at("name"), item.name)) return false;
    if (entry.contains("flags")) {
      const auto flags = integer_in(entry.at("flags"), 0, 255);
      if (!flags) return false;
      item.flags = static_cast<std::uint8_t>(*flags);
    }
  } else if (op == "removeScript") {
    item.op = Op::remove_script;
    if (!read_index(entry.at("script"), item.script)) return false;
  } else if (op == "addProperty") {
    item.op = Op::add_property;
    std::string type;
    std::vector<fo4::VmadMemberDeclaration> members;
    if (!read_index(entry.at("script"), item.script) || !read_name(entry.at("name"), item.name) ||
        !read_name(entry.at("type"), type) || !read_members(entry, members)) {
      return false;
    }
    item.value = fo4::blank_vmad_property(item.name, type, members);
  } else if (op == "removeProperty") {
    item.op = Op::remove_property;
    if (!read_index(entry.at("script"), item.script) || !read_index(entry.at("property"), item.property)) return false;
  } else {
    return false;
  }
  out.script_structure.push_back(std::move(item));
  return true;
}

}  // namespace

namespace fo4::c_api {

bool json_script_edits(const std::string& key, const nlohmann::json& list, fo4::forms::PlacedReferenceEdit& out) {
  auto* const apply = key == "scriptValues"      ? script_value
                      : key == "scriptArrays"    ? script_array
                      : key == "scriptStructure" ? script_structure
                                                 : nullptr;
  if (apply == nullptr || !list.is_array() || list.empty()) return false;
  for (const auto& entry : list) {
    if (!apply(entry, out)) return false;
  }
  return true;
}

}  // namespace fo4::c_api
