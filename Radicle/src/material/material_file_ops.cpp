#include "fo4/material/material_ops.hpp"

#include "fo4/core/error.hpp"
#include "fo4/io/atomic_write.hpp"
#include "fo4/io/file_io.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/material/material_json.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::material {
namespace {

constexpr std::uintmax_t k_max_material_bytes = 16ULL * 1024ULL * 1024ULL;
constexpr std::uintmax_t k_max_json_bytes = 16ULL * 1024ULL * 1024ULL;

std::string lower_ascii(std::string_view value) {
  std::string result(value);
  std::ranges::transform(result, result.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return result;
}

std::optional<MaterialOpError> write_new_file(const std::filesystem::path& output,
                                              std::span<const std::byte> bytes,
                                              bool overwrite) {
  try {
    if (!io::write_file_checked(output, bytes, overwrite)) {
      return MaterialOpError{"MaterialOutputExists",
                             "Output already exists, choose a new name: " + io::utf8(output)};
    }
  } catch (const std::exception& ex) {
    return MaterialOpError{"MaterialWriteFailed", ex.what()};
  }
  return std::nullopt;
}

bool has_material_magic(std::span<const std::byte> bytes) {
  if (bytes.size() < 4) return false;
  const auto b0 = std::to_integer<unsigned char>(bytes[0]);
  const auto b1 = std::to_integer<unsigned char>(bytes[1]);
  const auto b2 = std::to_integer<unsigned char>(bytes[2]);
  const auto b3 = std::to_integer<unsigned char>(bytes[3]);
  return b0 == 'B' && b1 == 'G' && (b2 == 'S' || b2 == 'E') && b3 == 'M';
}

}  // namespace

std::expected<MaterialFile, MaterialOpError> load_material_file(const std::filesystem::path& path) {
  if (path.empty()) {
    return std::unexpected(MaterialOpError{"MaterialPathMissing", "Provide a .bgsm or .bgem file path"});
  }
  std::vector<std::byte> bytes;
  try {
    bytes = io::read_file_bytes(path, k_max_material_bytes);
  } catch (const std::length_error&) {
    return std::unexpected(
        MaterialOpError{"MaterialFileTooLarge", "Material file is larger than the 16 MiB limit: " + io::utf8(path)});
  } catch (const std::exception&) {
    return std::unexpected(MaterialOpError{"MaterialReadFailed", "Could not open material file: " + io::utf8(path)});
  }
  if (!has_material_magic(bytes)) {
    return std::unexpected(MaterialOpError{"MaterialParseFailed", "Not a BGSM or BGEM material: " + io::utf8(path)});
  }
  try {
    return read_material_file(bytes);
  } catch (const parse_error& ex) {
    return std::unexpected(MaterialOpError{"MaterialParseFailed", ex.what()});
  }
}

std::expected<MaterialInspection, MaterialOpError> inspect_material_file(const std::filesystem::path& path) {
  auto file = load_material_file(path);
  if (!file) return std::unexpected(file.error());
  return inspect_material_file(*file, io::utf8(path.filename()));
}

std::expected<MaterialSetResult, MaterialOpError> set_material_fields_file(
    const std::filesystem::path& path,
    const std::map<std::string, std::string, std::less<>>& fields,
    const std::filesystem::path& output) {
  if (fields.empty()) {
    return std::unexpected(MaterialOpError{"MaterialNoChanges", "No field changes to apply"});
  }
  auto file = load_material_file(path);
  if (!file) return std::unexpected(file.error());
  auto applied = apply_material_fields(*file, fields);
  if (!applied) return std::unexpected(applied.error());

  const auto destination = output.empty() ? path : output;
  try {
    const auto bytes = write_material_file(*file);
    io::write_file_atomic(destination, bytes);
  } catch (const std::exception& ex) {
    return std::unexpected(MaterialOpError{"MaterialWriteFailed", ex.what()});
  }

  std::string message = "Set " + std::to_string(applied->size()) + " field(s) (";
  for (std::size_t i = 0; i < applied->size(); ++i) {
    if (i != 0) message += ", ";
    message += (*applied)[i];
  }
  message += ") in '" + io::utf8(path.filename()) + "', wrote to '" + io::utf8(destination) + "'.";
  return MaterialSetResult{std::move(*applied), destination, std::move(message)};
}

std::expected<std::string, MaterialOpError> material_file_to_json(
    const std::filesystem::path& source,
    const std::filesystem::path& output,
    bool overwrite) {
  auto file = load_material_file(source);
  if (!file) return std::unexpected(file.error());
  std::string text_value;
  try {
    text_value = to_json(*file);
  } catch (const std::exception& ex) {
    return std::unexpected(MaterialOpError{"MaterialJsonFailed", ex.what()});
  }
  if (output.empty()) return text_value;
  if (io::same_file(source, output)) {
    return std::unexpected(
        MaterialOpError{"MaterialOutputIsSource", "Refusing to overwrite the material with its JSON: " + io::utf8(output)});
  }
  const auto bytes = std::as_bytes(std::span<const char>(text_value.data(), text_value.size()));
  if (auto failed = write_new_file(output, bytes, overwrite)) return std::unexpected(*failed);
  return "Wrote '" + io::utf8(output) + "'.";
}

std::expected<std::string, MaterialOpError> material_file_from_json(
    const std::filesystem::path& source,
    const std::filesystem::path& output,
    bool overwrite) {
  if (source.empty()) {
    return std::unexpected(MaterialOpError{"MaterialPathMissing", "Provide a material JSON file path"});
  }
  if (output.empty()) {
    return std::unexpected(MaterialOpError{"MaterialOutputMissing", "Provide an output .bgsm or .bgem path"});
  }
  std::string text_value;
  try {
    text_value = io::read_file_text(source, k_max_json_bytes);
  } catch (const std::length_error&) {
    return std::unexpected(
        MaterialOpError{"MaterialFileTooLarge", "JSON file is larger than the 16 MiB limit: " + io::utf8(source)});
  } catch (const std::exception&) {
    return std::unexpected(MaterialOpError{"MaterialReadFailed", "Could not open JSON file: " + io::utf8(source)});
  }

  std::vector<std::byte> bytes;
  std::string wanted;
  try {
    const auto file = material_from_json(text_value);
    wanted = file.format == MaterialFormat::bgem ? ".bgem" : ".bgsm";
    bytes = write_material_file(file);
  } catch (const std::exception& ex) {
    return std::unexpected(MaterialOpError{"MaterialJsonInvalid", ex.what()});
  }
  if (lower_ascii(io::utf8(output.extension())) != wanted) {
    return std::unexpected(MaterialOpError{
        "MaterialOutputExtension",
        "This JSON describes a " + wanted + " material; name the output with that extension: " + io::utf8(output)});
  }
  if (io::same_file(source, output)) {
    return std::unexpected(MaterialOpError{"MaterialOutputIsSource", "Output must be a different file: " + io::utf8(output)});
  }
  if (auto failed = write_new_file(output, bytes, overwrite)) return std::unexpected(*failed);
  return "Wrote '" + io::utf8(output) + "'.";
}

}  // namespace fo4::material
