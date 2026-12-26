#pragma once

#include "fo4/core/hash.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/text/encoding.hpp"
#include "yaml_document.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <limits>
#include <nlohmann/json.hpp>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::text_export {

using Json = nlohmann::json;

struct TextLayout {
  TextFormat format;
  std::string_view name;
  std::string_view marker;
  std::string_view header_file;
  std::string_view group_file;
  std::string_view record_extension;
};

inline constexpr TextLayout k_json_layout{TextFormat::json, "fo4txt",      "fo4txt/1",
                                          "header.json",    "_group.json", ".json"};
inline constexpr TextLayout k_yaml_layout{TextFormat::yaml, "fo4yaml",     "fo4yaml/1",
                                          "header.yaml",    "_group.yaml", ".yaml"};

inline const TextLayout& layout_for(TextFormat format) {
  return format == TextFormat::yaml ? k_yaml_layout : k_json_layout;
}

inline std::string dump_text_document(const Json& document, const TextLayout& layout) {
  return layout.format == TextFormat::yaml ? yaml::dump_document(document) : document.dump(2) + "\n";
}

inline bool is_plain_signature(std::string_view text) {
  if (text.size() != 4 || text.back() == ' ') return false;
  for (const char ch : text) {
    const bool letter = (ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z');
    const bool digit = ch >= '0' && ch <= '9';
    if (!letter && !digit && ch != '_' && ch != ' ') return false;
  }
  return true;
}

inline bool is_group_folder_name(std::string_view name) {
  const auto tilde = name.find('~');
  if (tilde == std::string_view::npos) return is_plain_signature(name);
  const auto suffix = name.substr(tilde + 1);
  return is_plain_signature(name.substr(0, tilde)) && !suffix.empty() &&
         suffix.find_first_not_of("0123456789") == std::string_view::npos;
}

inline bool is_printable_ascii(std::string_view text) {
  for (const char ch : text) {
    const auto code = static_cast<unsigned char>(ch);
    if (code < 0x20 || code > 0x7E) return false;
  }
  return true;
}

inline bool is_safe_name(std::string_view name) {
  if (name.empty() || name.back() == '.' || name.back() == ' ') return false;
  for (const char ch : name) {
    const auto code = static_cast<unsigned char>(ch);
    if (code < 0x20 || code == 0x7F) return false;
    if (std::string_view{"<>:\"/\\|?*"}.find(ch) != std::string_view::npos) return false;
  }
  return true;
}

inline void require_windows1252(std::string_view utf8, std::string_view what) {
  if (!text::utf8_to_windows1252(utf8)) {
    throw std::invalid_argument(std::string(what) + " is not representable in Windows-1252: " +
                                std::string(utf8));
  }
}

inline std::string hex_encode(std::span<const std::byte> data) {
  constexpr char digits[] = "0123456789abcdef";
  std::string out;
  out.reserve(data.size() * 2);
  for (const auto byte : data) {
    const auto value = std::to_integer<unsigned>(byte);
    out += digits[value >> 4];
    out += digits[value & 15u];
  }
  return out;
}

inline int hex_nibble(char ch) {
  if (ch >= '0' && ch <= '9') return ch - '0';
  if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
  if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
  return -1;
}

inline std::vector<std::byte> hex_decode(std::string_view text) {
  if (text.size() % 2 != 0) {
    throw std::invalid_argument("fo4txt: hex string has an odd number of digits");
  }
  std::vector<std::byte> out;
  out.reserve(text.size() / 2);
  for (std::size_t at = 0; at < text.size(); at += 2) {
    const int high = hex_nibble(text[at]);
    const int low = hex_nibble(text[at + 1]);
    if (high < 0 || low < 0) {
      throw std::invalid_argument("fo4txt: hex string holds a non-hex digit");
    }
    out.push_back(std::byte{static_cast<std::uint8_t>(high * 16 + low)});
  }
  return out;
}

inline std::string base64_encode(std::span<const std::byte> data) {
  constexpr char digits[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
  std::string out;
  out.reserve((data.size() + 2) / 3 * 4);
  for (std::size_t at = 0; at < data.size(); at += 3) {
    const bool second = at + 1 < data.size();
    const bool third = at + 2 < data.size();
    const std::uint32_t chunk = (std::to_integer<std::uint32_t>(data[at]) << 16) |
                                (second ? std::to_integer<std::uint32_t>(data[at + 1]) << 8 : 0u) |
                                (third ? std::to_integer<std::uint32_t>(data[at + 2]) : 0u);
    out += digits[(chunk >> 18) & 63u];
    out += digits[(chunk >> 12) & 63u];
    out += second ? digits[(chunk >> 6) & 63u] : '=';
    out += third ? digits[chunk & 63u] : '=';
  }
  return out;
}

inline int base64_value(char ch) {
  if (ch >= 'A' && ch <= 'Z') return ch - 'A';
  if (ch >= 'a' && ch <= 'z') return ch - 'a' + 26;
  if (ch >= '0' && ch <= '9') return ch - '0' + 52;
  if (ch == '+') return 62;
  if (ch == '/') return 63;
  return -1;
}

inline std::vector<std::byte> base64_decode(std::string_view text) {
  if (text.size() % 4 != 0) {
    throw std::invalid_argument("fo4txt: base64 string length is not a multiple of 4");
  }
  std::vector<std::byte> out;
  out.reserve(text.size() / 4 * 3);
  for (std::size_t at = 0; at < text.size(); at += 4) {
    std::uint32_t chunk = 0;
    std::size_t padding = 0;
    for (std::size_t digit = 0; digit < 4; ++digit) {
      const char ch = text[at + digit];
      int value = 0;
      if (ch == '=') {
        if (at + 4 != text.size() || digit < 2) {
          throw std::invalid_argument("fo4txt: base64 string has misplaced padding");
        }
        ++padding;
      } else {
        value = base64_value(ch);
        if (value < 0 || padding != 0) {
          throw std::invalid_argument("fo4txt: base64 string holds a non-base64 character");
        }
      }
      chunk = (chunk << 6) | static_cast<std::uint32_t>(value);
    }
    out.push_back(std::byte{static_cast<std::uint8_t>(chunk >> 16)});
    if (padding < 2) out.push_back(std::byte{static_cast<std::uint8_t>(chunk >> 8)});
    if (padding < 1) out.push_back(std::byte{static_cast<std::uint8_t>(chunk)});
  }
  return out;
}

inline std::string subrecords_digest(const SubrecordList& subrecords) {
  std::uint64_t hash = k_fnv64_offset;
  const auto mix = [&hash](std::uint32_t value) {
    std::array<std::byte, 4> bytes{};
    for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = std::byte{static_cast<std::uint8_t>(value >> (8 * i))};
    hash = fnv1a64_bytes(bytes, hash);
  };
  for (const auto& sub : subrecords) {
    mix(sub.signature.packed());
    mix(static_cast<std::uint32_t>(sub.data.size()));
    mix(sub.extended_size ? 1u : 0u);
    hash = fnv1a64_bytes(sub.data, hash);
  }
  std::array<std::byte, 8> bytes{};
  for (std::size_t i = 0; i < bytes.size(); ++i) bytes[i] = std::byte{static_cast<std::uint8_t>(hash >> (56 - 8 * i))};
  return hex_encode(bytes);
}

inline std::string u32_hex(std::uint32_t value) {
  constexpr char digits[] = "0123456789abcdef";
  std::string out = "0x00000000";
  for (std::size_t digit = 0; digit < 8; ++digit) {
    out[9 - digit] = digits[(value >> (4 * digit)) & 15u];
  }
  return out;
}

inline std::uint32_t parse_u32_hex(std::string_view text) {
  if (text.size() < 3 || text.size() > 10 || text.substr(0, 2) != "0x") {
    throw std::invalid_argument("fo4txt: expected a 0x-prefixed hex value, got " + std::string(text));
  }
  std::uint32_t value = 0;
  for (const char ch : text.substr(2)) {
    const int nibble = hex_nibble(ch);
    if (nibble < 0) {
      throw std::invalid_argument("fo4txt: expected a 0x-prefixed hex value, got " + std::string(text));
    }
    value = value * 16u + static_cast<std::uint32_t>(nibble);
  }
  return value;
}

inline std::string read_file_text(const std::filesystem::path& path) {
  std::ifstream in{path, std::ios::binary};
  if (!in) throw std::runtime_error("fo4txt: cannot open " + io::utf8(path));
  std::ostringstream text;
  text << in.rdbuf();
  return text.str();
}

inline void write_file_text(const std::filesystem::path& path, std::string_view text) {
  std::ofstream out{path, std::ios::binary | std::ios::trunc};
  out.write(text.data(), static_cast<std::streamsize>(text.size()));
  out.close();
  if (!out) throw std::runtime_error("fo4txt: cannot write " + io::utf8(path));
}

inline Json parse_document(const std::string& text, const std::filesystem::path& file) {
  const bool yaml_file = file.extension() == ".yaml";
  try {
    return yaml_file ? yaml::parse_yaml_document(text) : Json::parse(text);
  } catch (const std::exception& error) {
    throw std::invalid_argument("fo4txt: " + io::utf8(file) + " is not valid " +
                                (yaml_file ? "YAML: " : "JSON: ") + error.what());
  }
}

inline const Json& field(const Json& object, const char* key) {
  if (!object.is_object() || !object.contains(key)) {
    throw std::invalid_argument(std::string("fo4txt: missing field ") + key);
  }
  return object.at(key);
}

inline std::string string_field(const Json& object, const char* key) {
  const auto& value = field(object, key);
  if (!value.is_string()) {
    throw std::invalid_argument(std::string("fo4txt: field is not a string: ") + key);
  }
  return value.get<std::string>();
}

inline bool bool_field(const Json& object, const char* key) {
  const auto& value = field(object, key);
  if (!value.is_boolean()) {
    throw std::invalid_argument(std::string("fo4txt: field is not a boolean: ") + key);
  }
  return value.get<bool>();
}

inline std::uint32_t unsigned_field(const Json& object, const char* key, std::uint32_t max) {
  const auto& value = field(object, key);
  if (!value.is_number_unsigned() || value.get<std::uint64_t>() > max) {
    throw std::invalid_argument(std::string("fo4txt: field is not an unsigned integer in range: ") + key);
  }
  return static_cast<std::uint32_t>(value.get<std::uint64_t>());
}

inline std::int32_t int32_field(const Json& object, const char* key) {
  const auto& value = field(object, key);
  if (!value.is_number_integer()) {
    throw std::invalid_argument(std::string("fo4txt: field is not an integer: ") + key);
  }
  const auto number = value.get<std::int64_t>();
  if (number < std::numeric_limits<std::int32_t>::min() ||
      number > std::numeric_limits<std::int32_t>::max()) {
    throw std::invalid_argument(std::string("fo4txt: field is out of int32 range: ") + key);
  }
  return static_cast<std::int32_t>(number);
}

inline const Json& array_field(const Json& object, const char* key) {
  const auto& value = field(object, key);
  if (!value.is_array()) {
    throw std::invalid_argument(std::string("fo4txt: field is not an array: ") + key);
  }
  return value;
}

Json schema_labels_json(const Record& record, bool localized);

// Invariant: throws std::invalid_argument, naming the record, when writing the plugin and reading it back would not give the same records.
void require_lossless_write(const Plugin& plugin);

struct PendingFile {
  std::string relative;
  std::string text;
};

bool is_link_or_reparse_point(const std::filesystem::path& path);

inline std::filesystem::path strip_trailing_separators(const std::filesystem::path& path) {
  auto native = path.native();
  const auto root_len = path.root_path().native().size();
  while (native.size() > root_len &&
         (native.back() == std::filesystem::path::preferred_separator ||
          native.back() == static_cast<std::filesystem::path::value_type>('/'))) {
    native.pop_back();
  }
  return std::filesystem::path(native);
}

inline std::vector<std::string> split_relative_parts(const std::string& relative) {
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (start <= relative.size()) {
    const auto slash = relative.find('/', start);
    const auto part = slash == std::string::npos ? relative.substr(start) : relative.substr(start, slash - start);
    if (part.empty() || part == "." || part == ".." || part.find('\0') != std::string::npos ||
        part.find('\\') != std::string::npos) {
      throw std::invalid_argument("fo4txt: invalid relative path: " + relative);
    }
    parts.push_back(part);
    if (slash == std::string::npos) break;
    start = slash + 1;
  }
  return parts;
}

// Constraint: replaces target only when it is absent, empty or an export of filename; the previous export survives a failure.
void publish_export(const std::filesystem::path& parent_dir,
                    const std::filesystem::path& target,
                    const std::string& filename,
                    const std::vector<PendingFile>& files,
                    const TextLayout& layout);

void set_staging_after_reserve_hook_for_test(void (*hook)(const std::filesystem::path&));

}
