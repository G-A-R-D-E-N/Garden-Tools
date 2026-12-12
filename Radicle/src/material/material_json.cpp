#include "fo4/material/material_json.hpp"

#include "fo4/text/encoding.hpp"

#include <nlohmann/json.hpp>

#include <charconv>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <set>
#include <stdexcept>
#include <system_error>

namespace fo4::material {

namespace {

using Json = nlohmann::ordered_json;

constexpr std::uint32_t k_bgsm_magic = 0x4D534742u;
constexpr std::uint32_t k_bgem_magic = 0x4D454742u;

[[noreturn]] void bad(const std::string& message) { throw std::invalid_argument("material json: " + message); }

std::string hex_of(const std::byte* data, std::size_t size) {
  static constexpr char digits[] = "0123456789abcdef";
  std::string out;
  out.reserve(size * 2);
  for (std::size_t i = 0; i < size; ++i) {
    const auto value = static_cast<unsigned>(data[i]);
    out.push_back(digits[value >> 4]);
    out.push_back(digits[value & 0xF]);
  }
  return out;
}

int nibble(char ch) {
  if (ch >= '0' && ch <= '9') return ch - '0';
  if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
  if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
  return -1;
}

std::string bytes_from_hex(const std::string& text, const std::string& what) {
  if (text.size() % 2 != 0) bad(what + " has an odd number of hex digits");
  std::string out;
  out.reserve(text.size() / 2);
  for (std::size_t i = 0; i < text.size(); i += 2) {
    const int high = nibble(text[i]);
    const int low = nibble(text[i + 1]);
    if (high < 0 || low < 0) bad(what + " is not hex");
    out.push_back(static_cast<char>((high << 4) | low));
  }
  return out;
}

std::string bits_text(float value) {
  std::uint32_t bits{};
  std::memcpy(&bits, &value, sizeof(bits));
  char buffer[16];
  std::snprintf(buffer, sizeof(buffer), "0x%08x", static_cast<unsigned>(bits));
  return buffer;
}

Json float_json(float value) {
  if (!std::isfinite(value)) return Json(bits_text(value));
  char buffer[48];
  const auto written = std::to_chars(buffer, buffer + sizeof(buffer), value);
  double shortest = 0.0;
  const auto parsed = std::from_chars(buffer, written.ptr, shortest);
  if (written.ec == std::errc{} && parsed.ec == std::errc{} && static_cast<float>(shortest) == value &&
      std::signbit(shortest) == std::signbit(value)) {
    return Json(shortest);
  }
  return Json(static_cast<double>(value));
}

float float_from(const Json& json, const std::string& name) {
  if (json.is_number()) return json.get<float>();
  if (json.is_string()) {
    const auto text = json.get<std::string>();
    if (text.size() == 10 && text[0] == '0' && text[1] == 'x') {
      std::uint32_t bits = 0;
      for (std::size_t i = 2; i < text.size(); ++i) {
        const int digit = nibble(text[i]);
        if (digit < 0) bad("field " + name + " has a bad float bit pattern");
        bits = (bits << 4) | static_cast<std::uint32_t>(digit);
      }
      float value{};
      std::memcpy(&value, &bits, sizeof(value));
      return value;
    }
  }
  bad("field " + name + " must be a number or a 0x float bit pattern");
}

std::string_view type_name(FieldType type) {
  switch (type) {
    case FieldType::boolean: return "bool";
    case FieldType::u8: return "u8";
    case FieldType::u32: return "u32";
    case FieldType::f32: return "f32";
    case FieldType::color3: return "color3";
    case FieldType::string: return "string";
  }
  return "";
}

Json field_json(const MaterialField& field) {
  Json out = Json::object();
  out["name"] = field.name;
  out["type"] = std::string(type_name(field.type()));
  if (const auto* flag = std::get_if<RawBool>(&field.value)) {
    out["value"] = flag->raw <= 1 ? Json(flag->raw == 1) : Json(static_cast<unsigned>(flag->raw));
  } else if (const auto* small = std::get_if<std::uint8_t>(&field.value)) {
    out["value"] = static_cast<unsigned>(*small);
  } else if (const auto* word = std::get_if<std::uint32_t>(&field.value)) {
    out["value"] = *word;
  } else if (const auto* real = std::get_if<float>(&field.value)) {
    out["value"] = float_json(*real);
  } else if (const auto* color = std::get_if<Color3>(&field.value)) {
    out["value"] = Json::array({float_json(color->r), float_json(color->g), float_json(color->b)});
  } else {
    const auto& raw = std::get<std::string>(field.value);
    if (!fo4::text::is_valid_utf8(raw)) {
      out["hex"] = hex_of(reinterpret_cast<const std::byte*>(raw.data()), raw.size());
    } else if (!raw.empty() && raw.back() == '\0') {
      out["value"] = raw.substr(0, raw.size() - 1);
    } else {
      out["value"] = raw;
      out["noNul"] = true;
    }
  }
  return out;
}

FieldValue value_from(const Json& entry, const std::string& type, const std::string& name) {
  if (type == "string") {
    if (entry.contains("hex")) {
      if (!entry["hex"].is_string()) bad("field " + name + " hex must be a string");
      return bytes_from_hex(entry["hex"].get<std::string>(), "field " + name);
    }
    if (!entry.contains("value") || !entry["value"].is_string()) bad("field " + name + " needs a string value");
    std::string raw = entry["value"].get<std::string>();
    const bool no_nul = entry.contains("noNul") && entry["noNul"].is_boolean() && entry["noNul"].get<bool>();
    if (!no_nul) raw.push_back('\0');
    return raw;
  }
  if (!entry.contains("value")) bad("field " + name + " has no value");
  const auto& value = entry["value"];
  if (type == "bool") {
    if (value.is_boolean()) return RawBool{static_cast<std::uint8_t>(value.get<bool>() ? 1 : 0)};
    if (value.is_number_unsigned() && value.get<std::uint64_t>() <= 255) {
      return RawBool{static_cast<std::uint8_t>(value.get<std::uint64_t>())};
    }
    bad("field " + name + " must be true, false or a byte");
  }
  if (type == "u8") {
    if (!value.is_number_unsigned() || value.get<std::uint64_t>() > 255) bad("field " + name + " must be 0 to 255");
    return static_cast<std::uint8_t>(value.get<std::uint64_t>());
  }
  if (type == "u32") {
    if (!value.is_number_unsigned() || value.get<std::uint64_t>() > 0xFFFFFFFFull) {
      bad("field " + name + " must be 0 to 4294967295");
    }
    return static_cast<std::uint32_t>(value.get<std::uint64_t>());
  }
  if (type == "f32") return float_from(value, name);
  if (type == "color3") {
    if (!value.is_array() || value.size() != 3) bad("field " + name + " must be [r, g, b]");
    return Color3{float_from(value[0], name), float_from(value[1], name), float_from(value[2], name)};
  }
  bad("field " + name + " has an unknown type " + type);
}

MaterialFormat format_from(const Json& root) {
  if (!root.contains("format") || !root["format"].is_string()) bad("format must be \"bgsm\" or \"bgem\"");
  const auto text = root["format"].get<std::string>();
  if (text == "bgsm") return MaterialFormat::bgsm;
  if (text == "bgem") return MaterialFormat::bgem;
  bad("format must be \"bgsm\" or \"bgem\"");
}

}  // namespace

std::string to_json(const MaterialFile& file) {
  Json root = Json::object();
  root["format"] = file.format == MaterialFormat::bgsm ? "bgsm" : "bgem";
  root["version"] = file.version();
  Json fields = Json::array();
  for (const auto& field : file.fields) {
    if (field.name == "Signature" || field.name == "Version") continue;
    fields.push_back(field_json(field));
  }
  root["fields"] = std::move(fields);
  if (!file.trailing.empty()) root["trailing"] = hex_of(file.trailing.data(), file.trailing.size());
  return root.dump(2);
}

MaterialFile material_from_json(std::string_view text) {
  Json root;
  try {
    root = Json::parse(text.begin(), text.end());
  } catch (const Json::exception& error) {
    bad(error.what());
  }
  if (!root.is_object()) bad("the document must be an object");

  MaterialFile file;
  file.format = format_from(root);
  if (!root.contains("version") || !root["version"].is_number_unsigned() ||
      root["version"].get<std::uint64_t>() > 0xFFFFFFFFull) {
    bad("version must be a whole number");
  }
  file.fields.push_back(MaterialField{"Signature", FieldValue{file.format == MaterialFormat::bgsm ? k_bgsm_magic : k_bgem_magic}});
  file.fields.push_back(MaterialField{"Version", FieldValue{static_cast<std::uint32_t>(root["version"].get<std::uint64_t>())}});

  if (!root.contains("fields") || !root["fields"].is_array()) bad("fields must be a list");
  std::set<std::string> seen;
  for (const auto& entry : root["fields"]) {
    if (!entry.is_object() || !entry.contains("name") || !entry["name"].is_string() ||
        !entry.contains("type") || !entry["type"].is_string()) {
      bad("every field needs a name and a type");
    }
    const auto name = entry["name"].get<std::string>();
    if (name == "Signature" || name == "Version") bad("field " + name + " is set by format and version");
    if (!seen.insert(name).second) bad("field " + name + " appears twice");
    file.fields.push_back(MaterialField{name, value_from(entry, entry["type"].get<std::string>(), name)});
  }
  if (root.contains("trailing")) {
    if (!root["trailing"].is_string()) bad("trailing must be a hex string");
    for (const char byte : bytes_from_hex(root["trailing"].get<std::string>(), "trailing")) {
      file.trailing.push_back(static_cast<std::byte>(static_cast<unsigned char>(byte)));
    }
  }

  const auto canonical = read_material_file(write_material_file(file));
  std::set<std::string> known;
  for (const auto& field : canonical.fields) known.insert(field.name);
  for (const auto& name : seen) {
    if (known.find(name) == known.end()) {
      bad("field " + name + " is not part of this format and version (or is switched off by another field)");
    }
  }
  for (const auto& field : canonical.fields) {
    if (field.name == "Signature" || field.name == "Version") continue;
    if (seen.find(field.name) == seen.end()) bad("field " + field.name + " is missing; every field of this format and version must be listed");
  }
  return canonical;
}

}  // namespace fo4::material
