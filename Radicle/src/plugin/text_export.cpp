#include "fo4/io/path_text.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/core/hash.hpp"
#include "fo4/core/headers.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/text/encoding.hpp"
#include "fo4/plugin/text_export.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/core/formid.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/scalar.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <filesystem>
#include <fstream>
#include <limits>
#include <nlohmann/json.hpp>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace fo4::text_export {

using Json = nlohmann::json;

inline constexpr std::string_view k_format = "fo4txt/1";
inline constexpr std::string_view k_header_file = "header.json";
inline constexpr std::string_view k_group_file = "_group.json";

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
  try {
    return Json::parse(text);
  } catch (const Json::exception& error) {
    throw std::invalid_argument("fo4txt: " + io::utf8(file) + " is not valid JSON: " + error.what());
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

}

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace fo4 {
namespace {

using text_export::Json;

struct PendingFile {
  std::string relative;
  std::string text;
};

struct ExportState {
  std::vector<PendingFile> files;
  std::set<std::string> taken;
  bool schema_labels{false};
  bool localized{false};
  const Plugin* plugin{nullptr};
};

std::string record_label(const Record& record) {
  return record.header.signature.to_string() + " " + text_export::u32_hex(record.header.form_id.value());
}

std::string signature_text(Signature signature, const char* what) {
  auto text = signature.to_string();
  if (!text_export::is_plain_signature(text)) {
    throw std::invalid_argument(std::string(what) + " signature is not 4 plain characters");
  }
  return text;
}

std::string subrecord_signature_text(Signature signature) {
  const auto text = signature.to_string();
  return text_export::is_printable_ascii(text) ? text : text_export::u32_hex(signature.packed());
}

std::string hex_upper(std::uint32_t value, std::size_t width) {
  constexpr char digits[] = "0123456789ABCDEF";
  std::string out(width, '0');
  for (std::size_t digit = width; digit-- > 0;) {
    out[digit] = digits[value & 15u];
    value >>= 4;
  }
  return out;
}

std::string record_stem(const Record& record) {
  const auto& key = record.form_key;
  if (key.owner().empty()) return "RAW_" + hex_upper(record.header.form_id.value(), 8);
  const auto owner = std::string(key.owner().filename());
  if (!text_export::is_safe_name(owner)) {
    throw std::invalid_argument("record owner cannot be used in a file name: " + owner);
  }
  return hex_upper(key.local().value() & k_full_local_mask, 6) + "@" + owner;
}

std::string reserve_record_path(ExportState& state, const Record& record) {
  const auto folder = signature_text(record.header.signature, "record");
  const auto stem = record_stem(record);
  std::string name = stem;
  for (std::size_t suffix = 2; state.taken.contains(text::fold(folder + "/" + name + ".json")); ++suffix) {
    name = stem + "~" + std::to_string(suffix);
  }
  auto relative = folder + "/" + name + ".json";
  state.taken.insert(text::fold(relative));
  return relative;
}

Json header_json(const RecordHeader& header) {
  Json out = Json::object();
  out["flags"] = text_export::u32_hex(header.flags.value());
  if (header.form_version != 0) out["form_version"] = header.form_version;
  if (header.timestamp != 0) out["timestamp"] = header.timestamp;
  if (header.version_control != 0) out["version_control"] = header.version_control;
  if (header.vc_version != 0) out["vc_version"] = header.vc_version;
  return out;
}

Json record_json(const Record& record, bool schema_labels, bool localized, const Plugin* plugin = nullptr) {
  if (record.undecodable) {
    throw std::invalid_argument("record " + record_label(record) + " is undecodable and cannot be exported");
  }
  if (record.compressed != record.header.flags.is_compressed()) {
    throw std::invalid_argument("record " + record_label(record) +
                                " compressed flag disagrees with its header flags");
  }
  Json out = Json::object();
  out["signature"] = signature_text(record.header.signature, "record");
  out["form_id"] = text_export::u32_hex(record.header.form_id.value());
  out["header"] = header_json(record.header);
  out["compressed"] = record.compressed;
  Json subrecords = Json::array();
  for (const auto& sub : record.subrecords) {
    Json entry = Json::object();
    entry["sig"] = subrecord_signature_text(sub.signature);
    entry["hex"] = text_export::hex_encode(sub.data);
    if (sub.extended_size) entry["extended"] = true;
    subrecords.push_back(std::move(entry));
  }
  out["subrecords"] = std::move(subrecords);
  if (record.compressed && plugin != nullptr) {
    std::span<const std::byte> payload;
    std::uint32_t declared = 0;
    bool found = false;
    if (record.raw_compressed) {
      declared = record.raw_compressed->declared_size;
      payload = record.raw_compressed->bytes;
      found = true;
    } else if (const auto original = record_original_bytes(*plugin, record);
               original.size() >= k_record_header_size + 4) {
      for (std::size_t i = 0; i < 4; ++i) {
        declared |= std::to_integer<std::uint32_t>(original[k_record_header_size + i]) << (8 * i);
      }
      payload = original.subspan(k_record_header_size + 4);
      found = true;
    }
    if (found) {
      Json stored = Json::object();
      stored["declared_size"] = declared;
      stored["base64"] = text_export::base64_encode(payload);
      stored["subrecords_fnv1a64"] = text_export::subrecords_digest(record.subrecords);
      out["compressed_payload"] = std::move(stored);
    }
  }
  if (schema_labels) out["labels"] = text_export::schema_labels_json(record, localized);
  return out;
}

bool label_is_printable(const GroupHeader& header) {
  for (const auto byte : header.label) {
    const auto code = std::to_integer<unsigned>(byte);
    if (code < 0x20 || code > 0x7E) return false;
  }
  return true;
}

Json group_fields_json(const GroupHeader& header) {
  Json out = Json::object();
  if (!group_label_is_form_id(header.group_type) && label_is_printable(header)) {
    std::string text;
    for (const auto byte : header.label) text += static_cast<char>(std::to_integer<std::uint8_t>(byte));
    out["label"] = text;
  } else {
    out["label"] = text_export::u32_hex(header.label_as_u32());
  }
  out["group_type"] = header.group_type;
  out["timestamp"] = header.timestamp;
  out["version_control"] = header.version_control;
  out["form_version"] = header.form_version;
  out["unknown"] = header.unknown;
  return out;
}

std::string top_label(const GroupHeader& header) {
  std::string label;
  for (const auto byte : header.label) label += static_cast<char>(std::to_integer<std::uint8_t>(byte));
  if (group_label_is_form_id(header.group_type) || !text_export::is_plain_signature(label)) {
    throw std::invalid_argument("top-level group label is not a record signature");
  }
  return label;
}

Json children_json(ExportState& state, const Group& group) {
  Json children = Json::array();
  for (const auto& child : group.children) {
    Json entry = Json::object();
    if (const auto* record = std::get_if<Record>(&child)) {
      std::string relative = reserve_record_path(state, *record);
      state.files.push_back(PendingFile{relative, record_json(*record, state.schema_labels, state.localized, state.plugin).dump(2) + "\n"});
      entry["record"] = relative;
    } else {
      const auto& nested = std::get<Group>(child);
      Json fields = group_fields_json(nested.header);
      fields["children"] = children_json(state, nested);
      entry["group"] = std::move(fields);
    }
    children.push_back(std::move(entry));
  }
  return children;
}

void zero_hedr_record_count(Record& tes4) {
  for (auto& sub : tes4.subrecords) {
    if (sub.signature == sig_hedr && sub.data.size() >= 8) {
      std::fill(sub.data.begin() + 4, sub.data.begin() + 8, std::byte{0});
    }
  }
}

bool is_fo4txt_export(const std::filesystem::path& dir) {
  const auto header = dir / std::string(text_export::k_header_file);
  if (!std::filesystem::is_regular_file(header)) return false;
  try {
    const auto document = Json::parse(text_export::read_file_text(header));
    return document.is_object() && document.contains("format") && document.at("format").is_string() &&
           document.at("format").get<std::string>() == text_export::k_format;
  } catch (const std::exception&) {
    return false;
  }
}

bool is_link_or_reparse_point(const std::filesystem::path& path) {
  if (std::filesystem::is_symlink(std::filesystem::symlink_status(path))) return true;
#ifdef _WIN32
  const auto attributes = GetFileAttributesW(path.c_str());
  if (attributes == INVALID_FILE_ATTRIBUTES) throw std::runtime_error("cannot inspect export entry: " + io::utf8(path));
  return (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
  return false;
#endif
}

void validate_replace_target(const std::filesystem::path& target) {
  if (!std::filesystem::exists(target)) return;
  if (is_link_or_reparse_point(target)) {
    throw std::runtime_error("export target is a link or reparse point: " + io::utf8(target));
  }
  if (!std::filesystem::is_directory(target)) {
    throw std::runtime_error("export target exists and is not a folder: " + io::utf8(target));
  }
  if (std::filesystem::is_empty(target)) return;
  if (!is_fo4txt_export(target)) {
    throw std::runtime_error("export target exists, is not empty and is not an fo4txt export: " +
                             io::utf8(target));
  }
  for (const auto& entry : std::filesystem::recursive_directory_iterator(target)) {
    if (is_link_or_reparse_point(entry.path())) {
      throw std::runtime_error("export target contains a link or reparse point: " + io::utf8(entry.path()));
    }
  }
  try {
    static_cast<void>(import_plugin_text(target));
  } catch (const std::exception& error) {
    throw std::runtime_error("export target cannot be safely replaced: " + std::string(error.what()));
  }
  for (const auto& entry : std::filesystem::directory_iterator(target)) {
    const auto name = io::utf8(entry.path().filename());
    if (name == text_export::k_header_file && entry.is_regular_file()) continue;
    if (!entry.is_directory() || !text_export::is_group_folder_name(name)) {
      throw std::runtime_error("export target holds an entry this export does not own: " +
                               io::utf8(entry.path()));
    }
    for (const auto& child : std::filesystem::directory_iterator(entry.path())) {
      if (!child.is_regular_file() || child.path().extension() != ".json") {
        throw std::runtime_error("export target folder holds a file this export does not own: " +
                                 io::utf8(child.path()));
      }
    }
  }
}

std::filesystem::path unique_sibling_dir(const std::filesystem::path& parent_dir,
                                         const std::string& prefix) {
  for (std::size_t attempt = 0; attempt < 10000; ++attempt) {
    const auto candidate = parent_dir / io::from_utf8(prefix + std::to_string(attempt));
    std::error_code ec;
    if (!std::filesystem::exists(candidate, ec) && !ec) return candidate;
  }
  throw std::runtime_error("cannot allocate sibling staging folder for fo4txt export");
}

struct ImportState {
  std::filesystem::path dir;
  std::set<std::string> expected;
};

std::uint16_t optional_u16(const Json& object, const char* key) {
  if (!object.contains(key)) return 0;
  return static_cast<std::uint16_t>(text_export::unsigned_field(object, key, 0xFFFFu));
}

std::uint16_t required_u16(const Json& object, const char* key) {
  return static_cast<std::uint16_t>(text_export::unsigned_field(object, key, 0xFFFFu));
}

Signature signature_from_text(const std::string& text) {
  if (!text_export::is_plain_signature(text)) {
    throw std::invalid_argument("fo4txt: signature is not 4 plain characters: " + text);
  }
  return Signature::from_string(text);
}

Signature subrecord_signature_from_text(const std::string& text) {
  if (text.size() == 4 && text_export::is_printable_ascii(text)) return Signature::from_string(text);
  if (text.size() == 10 && text.starts_with("0x")) {
    return Signature::from_bytes(text_export::parse_u32_hex(text));
  }
  throw std::invalid_argument("fo4txt: subrecord signature is neither 4 printable characters nor 0x hex: " +
                              text);
}

Record record_from_json(const Json& document) {
  Record record;
  record.header.signature = signature_from_text(text_export::string_field(document, "signature"));
  record.header.form_id = RawFormId{text_export::parse_u32_hex(text_export::string_field(document, "form_id"))};
  const auto& header = text_export::field(document, "header");
  record.header.flags =
      RecordFlags{text_export::parse_u32_hex(text_export::string_field(header, "flags"))};
  record.header.form_version = optional_u16(header, "form_version");
  record.header.timestamp = optional_u16(header, "timestamp");
  record.header.version_control = optional_u16(header, "version_control");
  record.header.vc_version = optional_u16(header, "vc_version");
  record.compressed = text_export::bool_field(document, "compressed");
  if (record.compressed != record.header.flags.is_compressed()) {
    throw std::invalid_argument("fo4txt: record " + record.header.signature.to_string() +
                                " compressed flag disagrees with its header flags");
  }
  for (const auto& entry : text_export::array_field(document, "subrecords")) {
    Subrecord sub;
    sub.signature = subrecord_signature_from_text(text_export::string_field(entry, "sig"));
    sub.data = text_export::hex_decode(text_export::string_field(entry, "hex"));
    if (entry.contains("extended")) {
      sub.extended_size = text_export::bool_field(entry, "extended");
    }
    record.subrecords.push_back(std::move(sub));
  }
  if (document.contains("compressed_payload")) {
    if (!record.compressed) {
      throw std::invalid_argument("fo4txt: record " + record.header.signature.to_string() +
                                  " has a compressed payload but is not compressed");
    }
    const auto& stored = text_export::field(document, "compressed_payload");
    RawCompressedPayload raw;
    raw.declared_size = text_export::unsigned_field(stored, "declared_size", std::numeric_limits<std::uint32_t>::max());
    raw.bytes = text_export::base64_decode(text_export::string_field(stored, "base64"));
    if (text_export::string_field(stored, "subrecords_fnv1a64") == text_export::subrecords_digest(record.subrecords)) {
      record.raw_compressed = std::move(raw);
    }
  }
  return record;
}

void require_record_path(const std::string& relative) {
  const auto slash = relative.find('/');
  if (slash != 4 || !text_export::is_plain_signature(relative.substr(0, 4)) ||
      relative.find('/', slash + 1) != std::string::npos || relative.find('\\') != std::string::npos) {
    throw std::invalid_argument("fo4txt: manifest record path must be SIG/name.json: " + relative);
  }
  const auto name = relative.substr(slash + 1);
  if (!name.ends_with(".json") || !text_export::is_safe_name(name)) {
    throw std::invalid_argument("fo4txt: manifest record path has an unusable file name: " + relative);
  }
}

Record read_record_file(ImportState& state, const std::string& relative) {
  require_record_path(relative);
  if (!state.expected.insert(text::fold(relative)).second) {
    throw std::invalid_argument("fo4txt: manifests name record file twice: " + relative);
  }
  const auto path = state.dir / io::from_utf8(relative);
  if (!std::filesystem::is_regular_file(path)) {
    throw std::invalid_argument("fo4txt: manifest names a missing record file: " + relative);
  }
  return record_from_json(text_export::parse_document(text_export::read_file_text(path), path));
}

GroupHeader group_header_from_json(const Json& object) {
  GroupHeader header;
  header.group_type = text_export::int32_field(object, "group_type");
  const auto label = text_export::string_field(object, "label");
  if (label.size() == 4) {
    for (std::size_t index = 0; index < 4; ++index) {
      header.label[index] = std::byte{static_cast<std::uint8_t>(label[index])};
    }
  } else if (label.size() == 10) {
    header.set_label_as_u32(text_export::parse_u32_hex(label));
  } else {
    throw std::invalid_argument("fo4txt: group label is neither 4 characters nor a hex value: " + label);
  }
  header.timestamp = required_u16(object, "timestamp");
  header.version_control = required_u16(object, "version_control");
  header.form_version = required_u16(object, "form_version");
  header.unknown = required_u16(object, "unknown");
  return header;
}

Group read_group(ImportState& state, const Json& object) {
  Group group;
  group.header = group_header_from_json(object);
  for (const auto& child : text_export::array_field(object, "children")) {
    if (!child.is_object() || child.size() != 1) {
      throw std::invalid_argument("fo4txt: group child must hold exactly one record or group entry");
    }
    if (child.contains("record")) {
      group.children.emplace_back(read_record_file(state, text_export::string_field(child, "record")));
    } else if (child.contains("group")) {
      group.children.emplace_back(read_group(state, text_export::field(child, "group")));
    } else {
      throw std::invalid_argument("fo4txt: group child must hold exactly one record or group entry");
    }
  }
  return group;
}

std::string relative_key(const std::filesystem::path& root, const std::filesystem::path& file) {
  std::string key;
  for (const auto& part : std::filesystem::relative(file, root)) {
    if (!key.empty()) key += '/';
    key += io::utf8(part);
  }
  return key;
}

}

std::filesystem::path export_plugin_text(const Plugin& plugin,
                                         const std::filesystem::path& parent_dir,
                                         const TextExportOptions& options) {
  const auto filename = std::string(plugin.key.filename());
  if (!text_export::is_safe_name(filename)) {
    throw std::invalid_argument("plugin filename is empty or cannot be used as a file name: " + filename);
  }
  text_export::require_windows1252(filename, "plugin filename");
  for (const auto& master : plugin.header.masters) {
    text_export::require_windows1252(master.key.filename(), "master name");
  }
  if (plugin.tes4.header.signature != sig_tes4) {
    throw std::invalid_argument("plugin TES4 record is not a TES4 record");
  }

  Record tes4 = plugin.tes4;
  zero_hedr_record_count(tes4);

  ExportState state;
  state.schema_labels = options.schema_labels;
  state.localized = plugin.header.tes4_flags.is_localized();
  state.plugin = &plugin;
  Json groups = Json::array();
  for (const auto& group : plugin.groups) {
    const auto label = top_label(group.header);
    std::string folder = label;
    for (std::size_t suffix = 2;
         state.taken.contains(text::fold(folder + "/" + std::string(text_export::k_group_file))); ++suffix) {
      folder = label + "~" + std::to_string(suffix);
    }
    const auto relative = folder + "/" + std::string(text_export::k_group_file);
    state.taken.insert(text::fold(relative));
    Json fields = group_fields_json(group.header);
    groups.push_back(fields);
    fields["children"] = children_json(state, group);
    state.files.push_back(PendingFile{relative, fields.dump(2) + "\n"});
  }

  Json header = Json::object();
  header["format"] = std::string(text_export::k_format);
  header["filename"] = filename;
  header["tes4"] = record_json(tes4, options.schema_labels, state.localized);
  header["groups"] = std::move(groups);
  if (const auto written = written_hedr_record_count(plugin);
      written && *written != expected_hedr_record_count(plugin)) {
    Json counts = Json::object();
    counts["stored"] = *written;
    counts["counted"] = expected_hedr_record_count(plugin);
    header["record_count"] = std::move(counts);
  }
  state.files.push_back(PendingFile{std::string(text_export::k_header_file), header.dump(2) + "\n"});

  const auto target = parent_dir / io::from_utf8(filename + std::string(".fo4txt"));
  validate_replace_target(target);
  std::filesystem::create_directories(parent_dir);
  const auto staging = unique_sibling_dir(parent_dir, "." + filename + ".fo4txt.tmp.");
  try {
    std::filesystem::create_directories(staging);
    for (const auto& file : state.files) {
      const auto path = staging / io::from_utf8(file.relative);
      std::filesystem::create_directories(path.parent_path());
      text_export::write_file_text(path, file.text);
    }
    if (std::filesystem::exists(target)) {
      const auto backup = unique_sibling_dir(parent_dir, "." + filename + ".fo4txt.old.");
      std::filesystem::rename(target, backup);
      try {
        std::filesystem::rename(staging, target);
      } catch (...) {
        std::error_code restore_ec;
        std::filesystem::rename(backup, target, restore_ec);
        throw;
      }
      std::error_code cleanup_ec;
      std::filesystem::remove_all(backup, cleanup_ec);
    } else {
      std::filesystem::rename(staging, target);
    }
  } catch (...) {
    std::error_code cleanup_ec;
    std::filesystem::remove_all(staging, cleanup_ec);
    throw;
  }
  return target;
}

Plugin import_plugin_text(const std::filesystem::path& fo4txt_dir) {
  if (!std::filesystem::is_directory(fo4txt_dir)) {
    throw std::invalid_argument("fo4txt: not a folder: " + io::utf8(fo4txt_dir));
  }
  const auto header_path = fo4txt_dir / std::string(text_export::k_header_file);
  if (!std::filesystem::is_regular_file(header_path)) {
    throw std::invalid_argument("fo4txt: folder has no header.json: " + io::utf8(fo4txt_dir));
  }
  const auto document = text_export::parse_document(text_export::read_file_text(header_path), header_path);
  if (text_export::string_field(document, "format") != text_export::k_format) {
    throw std::invalid_argument("fo4txt: unknown format marker in " + io::utf8(header_path));
  }
  const auto filename = text_export::string_field(document, "filename");
  if (!text_export::is_safe_name(filename)) {
    throw std::invalid_argument("fo4txt: plugin filename is not a plain file name: " + filename);
  }
  text_export::require_windows1252(filename, "plugin filename");

  Plugin plugin;
  plugin.key = PluginKey::from_filename(filename);
  if (plugin.key.filename() != filename) {
    throw std::invalid_argument("fo4txt: plugin filename is not a bare plugin name: " + filename);
  }
  plugin.tes4 = record_from_json(text_export::field(document, "tes4"));
  if (plugin.tes4.header.signature != sig_tes4) {
    throw std::invalid_argument("fo4txt: tes4 entry is not a TES4 record");
  }
  plugin.header = parse_tes4_header(plugin.tes4);
  for (const auto& master : plugin.header.masters) {
    text_export::require_windows1252(master.key.filename(), "master name");
  }

  ImportState state{fo4txt_dir, {text::fold(std::string(text_export::k_header_file))}};
  for (const auto& entry : text_export::array_field(document, "groups")) {
    const auto label = text_export::string_field(entry, "label");
    if (!text_export::is_plain_signature(label)) {
      throw std::invalid_argument("fo4txt: top-level group label is not a record signature: " + label);
    }
    std::string folder = label;
    for (std::size_t suffix = 2;
         state.expected.contains(text::fold(folder + "/" + std::string(text_export::k_group_file))); ++suffix) {
      folder = label + "~" + std::to_string(suffix);
    }
    const auto relative = folder + "/" + std::string(text_export::k_group_file);
    state.expected.insert(text::fold(relative));
    const auto path = fo4txt_dir / io::from_utf8(relative);
    if (!std::filesystem::is_regular_file(path)) {
      throw std::invalid_argument("fo4txt: missing group manifest: " + relative);
    }
    const auto manifest = text_export::parse_document(text_export::read_file_text(path), path);
    auto group = read_group(state, manifest);
    Json fields = manifest;
    fields.erase("children");
    if (fields != entry) {
      throw std::invalid_argument("fo4txt: group manifest disagrees with header.json: " + relative);
    }
    plugin.groups.push_back(std::move(group));
  }

  for (const auto& entry : std::filesystem::recursive_directory_iterator(fo4txt_dir)) {
    if (!entry.is_regular_file()) continue;
    const auto key = relative_key(fo4txt_dir, entry.path());
    if (!state.expected.contains(text::fold(key))) {
      throw std::invalid_argument("fo4txt: file is not named by any manifest: " + key);
    }
  }

  if (document.contains("record_count")) {
    const auto& counts = text_export::field(document, "record_count");
    constexpr auto max = std::numeric_limits<std::uint32_t>::max();
    const auto stored = text_export::unsigned_field(counts, "stored", max);
    const auto counted = text_export::unsigned_field(counts, "counted", max);
    if (counted == expected_hedr_record_count(plugin)) {
      Subrecord* hedr = nullptr;
      for (auto& sub : plugin.tes4.subrecords) {
        if (sub.signature == sig_hedr) hedr = &sub;
      }
      if (hedr == nullptr || hedr->data.size() < 8) {
        throw std::invalid_argument("fo4txt: record_count needs a TES4 HEDR of at least 8 bytes");
      }
      for (std::size_t i = 0; i < 4; ++i) {
        hedr->data[4 + i] = std::byte{static_cast<std::uint8_t>(stored >> (8 * i))};
      }
      plugin.header.record_count = stored;
      plugin.original_structure_fingerprint =
          (static_cast<std::uint64_t>(collect_groups(plugin).size()) << 32) |
          static_cast<std::uint64_t>(collect_records(plugin).size());
    }
  }

  assign_record_form_keys(plugin);
  return plugin;
}

}

namespace fo4::text_export {
namespace {

bool is_integral(schema::ScalarStorage storage) {
  return storage != schema::ScalarStorage::f32 && storage != schema::ScalarStorage::zstring &&
         storage != schema::ScalarStorage::fixed_string && storage != schema::ScalarStorage::bytes;
}

std::string named_value(const schema::ScalarDescriptor& scalar, std::string text) {
  if (scalar.names.empty() || !is_integral(scalar.storage)) return text;
  const auto value = std::stoll(text);
  if (scalar.presentation == schema::ScalarPresentation::enumeration) {
    const auto name = schema::scalar_value_name(scalar, value);
    return name ? std::string(*name) : text;
  }
  if (scalar.presentation != schema::ScalarPresentation::flags) return text;
  std::string out;
  std::int64_t remaining = value;
  for (const auto& entry : scalar.names) {
    if (entry.value == 0 || (value & entry.value) == 0) continue;
    if (!out.empty()) out += '|';
    out += std::string(entry.name);
    remaining &= ~entry.value;
  }
  if (out.empty()) return text;
  if (remaining != 0) out += '|' + std::to_string(remaining);
  return out;
}

std::string display_text(Signature record, const schema::ScalarDescriptor& scalar, std::string value) {
  if (scalar.storage == schema::ScalarStorage::fixed_string) {
    const auto end = value.find_last_not_of('\0');
    value.erase(end == std::string::npos ? 0 : end + 1);
  }
  if (scalar.storage == schema::ScalarStorage::zstring || scalar.storage == schema::ScalarStorage::fixed_string) {
    return scalar.localized || schema::is_localized_field(record, scalar.subrecord) ? text::bytes_to_utf8(value)
                                                                                   : text::windows1252_to_utf8(value);
  }
  return named_value(scalar, std::move(value));
}

}

Json schema_labels_json(const Record& record, bool localized) {
  Json labels = Json::array();
  for (const auto& field : schema::scalar_fields(record.header.signature)) {
    const auto& scalar = field.scalar;
    const auto resolved =
        schema::resolve_field_slots(record, schema::scalar_field_shape(scalar), scalar.address);
    if (resolved.duplicate || resolved.malformed || resolved.misaligned) continue;
    const auto slot = std::find_if(resolved.slots.begin(), resolved.slots.end(),
                                   [](const auto& candidate) { return candidate.valid; });
    if (slot == resolved.slots.end()) continue;
    const auto& data = record.subrecords[slot->subrecord].data;
    if (localized && scalar.storage == schema::ScalarStorage::zstring && data.size() == 4 &&
        (scalar.localized || schema::is_localized_field(record.header.signature, scalar.subrecord))) {
      continue;
    }
    std::string value;
    try {
      value = display_text(record.header.signature, scalar,
                           schema::decode_scalar(schema::scalar_slot_bytes(data, *slot, scalar), scalar));
    } catch (const schema::ScalarError&) {
      continue;
    }
    if (!text::is_valid_utf8(value)) continue;
    Json entry = Json::object();
    entry["subrecord"] = scalar.subrecord.to_string();
    entry["field"] = std::string(field.path);
    if (scalar.embedded) entry["offset"] = slot->offset;
    entry["value"] = std::move(value);
    labels.push_back(std::move(entry));
  }
  return labels;
}

}
