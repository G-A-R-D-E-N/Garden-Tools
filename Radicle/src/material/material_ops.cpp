#include "fo4/material/material_ops.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

namespace fo4::material {
namespace {

struct Alias {
  std::string_view material;
  std::string_view shown;
};

constexpr std::array k_aliases{
    Alias{"ScreenSpaceReflections", "Ssr"},
    Alias{"WetnessControlScreenSpaceReflections", "WetSsr"},
    Alias{"EnvironmentMapping", "EnvMapping"},
    Alias{"EnvironmentMappingMaskScale", "EnvMappingMaskScale"},
    Alias{"EffectEnvironmentMapping", "EnvironmentMapping"},
    Alias{"EffectEnvironmentMappingMaskScale", "EnvironmentMappingMaskScale"},
};

std::string lower_ascii(std::string_view value) {
  std::string result(value);
  std::ranges::transform(result, result.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return result;
}

MaterialField* find_shown(MaterialFile& file, std::string_view shown) {
  const auto wanted = lower_ascii(shown);
  for (auto& field : file.fields) {
    if (field.name != "TileFlags" && lower_ascii(shown_field_name(field.name)) == wanted) {
      return &field;
    }
  }
  return nullptr;
}

std::string format_float(float value) {
  std::array<char, 32> buffer{};
  const auto converted = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value);
  if (converted.ec != std::errc{}) {
    throw std::runtime_error("material float value cannot be formatted");
  }
  std::string text_value(buffer.data(), converted.ptr);
  if (text_value == "-0") {
    text_value = "0";
  }
  return text_value;
}

std::string display_value(const FieldValue& value) {
  return std::visit(
      [](const auto& item) -> std::string {
        using T = std::decay_t<decltype(item)>;
        if constexpr (std::is_same_v<T, RawBool>) {
          return item.raw != 0 ? "true" : "false";
        } else if constexpr (std::is_same_v<T, std::uint8_t> || std::is_same_v<T, std::uint32_t>) {
          return std::to_string(item);
        } else if constexpr (std::is_same_v<T, float>) {
          return format_float(item);
        } else if constexpr (std::is_same_v<T, std::string>) {
          return std::string(text(item));
        } else {
          return format_float(item.r) + ", " + format_float(item.g) + ", " + format_float(item.b);
        }
      },
      value);
}

const char* type_name(FieldType type) {
  switch (type) {
    case FieldType::boolean:
      return "bool";
    case FieldType::u8:
    case FieldType::u32:
      return "int";
    case FieldType::f32:
      return "float";
    case FieldType::color3:
      return "color";
    case FieldType::string:
      return "string";
  }
  return "string";
}

std::uint64_t parse_whole(std::string_view value) {
  std::size_t used = 0;
  unsigned long long parsed = 0;
  try {
    parsed = std::stoull(std::string(value), &used);
  } catch (const std::exception&) {
    throw std::runtime_error("expected a whole number");
  }
  if (used != value.size()) {
    throw std::runtime_error("unexpected characters after a whole number");
  }
  return parsed;
}

float parse_finite(std::string_view value) {
  std::size_t used = 0;
  float parsed = 0.0F;
  try {
    parsed = std::stof(std::string(value), &used);
  } catch (const std::exception&) {
    throw std::runtime_error("expected a number");
  }
  if (used != value.size()) {
    throw std::runtime_error("unexpected characters after a number");
  }
  if (!std::isfinite(parsed)) {
    throw std::runtime_error("expected a finite number");
  }
  return parsed;
}

bool parse_bool(std::string value) {
  value = lower_ascii(value);
  if (value == "true" || value == "1" || value == "yes" || value == "on") return true;
  if (value == "false" || value == "0" || value == "no" || value == "off") return false;
  throw std::runtime_error("expected true or false");
}

std::array<float, 3> parse_color(std::string value) {
  std::ranges::replace(value, ',', ' ');
  std::istringstream stream(value);
  std::array<float, 3> color{};
  if (!(stream >> color[0] >> color[1] >> color[2])) {
    throw std::runtime_error("expected 3 comma/space-separated numbers, e.g. '1.0, 0.5, 0.2'");
  }
  std::string extra;
  if (stream >> extra) {
    throw std::runtime_error("expected exactly 3 color components");
  }
  for (const float component : color) {
    if (!std::isfinite(component)) {
      throw std::runtime_error("color components must be finite");
    }
  }
  return color;
}

void assign_field(MaterialFile& file, const MaterialField& field, const std::string& value) {
  switch (field.type()) {
    case FieldType::boolean:
      set_field(file, field.name, parse_bool(value));
      return;
    case FieldType::u8: {
      const auto parsed = parse_whole(value);
      if (parsed > 255U) throw std::runtime_error("value is outside byte range");
      set_field(file, field.name, static_cast<std::uint8_t>(parsed));
      return;
    }
    case FieldType::u32: {
      const auto parsed = parse_whole(value);
      if (parsed > std::numeric_limits<std::uint32_t>::max()) {
        throw std::runtime_error("value is outside uint32 range");
      }
      set_field(file, field.name, static_cast<std::uint32_t>(parsed));
      return;
    }
    case FieldType::f32:
      set_field(file, field.name, parse_finite(value));
      return;
    case FieldType::color3: {
      const auto color = parse_color(value);
      set_field(file, field.name, Color3{color[0], color[1], color[2]});
      return;
    }
    case FieldType::string:
      if (value.find('\0') != std::string::npos) {
        throw std::runtime_error("material string values cannot contain an embedded NUL byte");
      }
      set_text(file, field.name, value);
      return;
  }
}

std::uint32_t tile_mask(std::string_view name) {
  const auto key = lower_ascii(name);
  if (key == "tileu") return 2U;
  if (key == "tilev") return 1U;
  return 0U;
}

}  // namespace

std::string_view shown_field_name(std::string_view material_name) noexcept {
  for (const auto& alias : k_aliases) {
    if (alias.material == material_name) return alias.shown;
  }
  return material_name;
}

bool apply_shown_field(MaterialFile& file, std::string_view name, const std::string& value) {
  if (const auto mask = tile_mask(name); mask != 0) {
    const auto flags = get_field<std::uint32_t>(file, "TileFlags");
    if (!flags) return false;
    const auto on = parse_bool(value);
    return set_field(file, "TileFlags", on ? (*flags | mask) : (*flags & ~mask));
  }
  auto* field = find_shown(file, name);
  if (field == nullptr) return false;
  if (field->name == "Version" || field->name == "Signature") {
    std::size_t used = 0;
    const auto requested = static_cast<std::uint32_t>(std::stoul(value, &used, 0));
    if (used != value.size()) {
      throw std::runtime_error("unexpected characters after the version number");
    }
    const auto current = get_field<std::uint32_t>(file, field->name).value_or(0U);
    if (requested != current) {
      throw std::runtime_error(field->name == "Version"
                                   ? "changing material version is not supported because it changes the binary layout"
                                   : "changing material signature is not supported");
    }
    return true;
  }
  assign_field(file, *field, value);
  return true;
}

MaterialInspection inspect_material_file(const MaterialFile& file, std::string file_name) {
  MaterialInspection result;
  result.file_name = std::move(file_name);
  result.format = file.format;
  result.version = file.version();
  result.trailing_bytes = file.trailing.size();

  const auto body = std::ranges::find_if(file.fields, [](const MaterialField& field) {
    return field.type() == FieldType::string;
  });
  for (auto it = body; it != file.fields.end(); ++it) {
    result.fields.push_back(MaterialFieldRow{std::string(shown_field_name(it->name)), "material",
                                             type_name(it->type()), display_value(it->value)});
  }
  for (auto it = file.fields.begin(); it != body; ++it) {
    if (it->name != "TileFlags") {
      result.fields.push_back(MaterialFieldRow{std::string(shown_field_name(it->name)), "header",
                                               type_name(it->type()), display_value(it->value)});
      continue;
    }
    const auto flags = get_field<std::uint32_t>(file, "TileFlags").value_or(0U);
    result.fields.push_back(MaterialFieldRow{"TileU", "header", "bool", (flags & 2U) != 0 ? "true" : "false"});
    result.fields.push_back(MaterialFieldRow{"TileV", "header", "bool", (flags & 1U) != 0 ? "true" : "false"});
  }
  return result;
}

std::expected<std::vector<std::string>, MaterialOpError> apply_material_fields(
    MaterialFile& file,
    const std::map<std::string, std::string, std::less<>>& fields) {
  if (fields.empty()) {
    return std::unexpected(MaterialOpError{"MaterialNoChanges", "No field changes to apply"});
  }
  std::vector<std::pair<std::string, std::string>> pending(fields.begin(), fields.end());
  std::vector<std::string> applied;
  try {
    while (!pending.empty()) {
      std::vector<std::pair<std::string, std::string>> remaining;
      bool progressed = false;
      for (const auto& [name, value] : pending) {
        if (apply_shown_field(file, name, value)) {
          applied.push_back(name);
          progressed = true;
        } else {
          remaining.emplace_back(name, value);
        }
      }
      if (remaining.empty()) break;
      if (!progressed) {
        return std::unexpected(MaterialOpError{
            "MaterialUnknownField",
            "Unknown material field '" + remaining.front().first +
                "'. Conditional fields require their enabling switch to be enabled in the material or in the same call."});
      }
      const auto round_tripped = write_material_file(file);
      file = read_material_file(round_tripped);
      pending = std::move(remaining);
    }
  } catch (const std::exception& ex) {
    return std::unexpected(MaterialOpError{"MaterialFieldParseFailed", ex.what()});
  }
  return applied;
}

}  // namespace fo4::material
