#pragma once

#include "fo4/material/material_file.hpp"

#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <map>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::material {

struct MaterialOpError {
  std::string code;
  std::string message;
};

struct MaterialFieldRow {
  std::string name;
  std::string section;
  std::string type;
  std::string value;
};

struct MaterialInspection {
  std::string file_name;
  MaterialFormat format{MaterialFormat::bgsm};
  std::uint32_t version{0};
  std::vector<MaterialFieldRow> fields;
  std::size_t trailing_bytes{0};
};

struct MaterialSetResult {
  std::vector<std::string> applied;
  std::filesystem::path destination;
  std::string summary;
};

struct MaterialFolderItem {
  std::string input;
  std::string output;
};

struct MaterialFolderFailure {
  std::string input;
  std::string error;
};

struct MaterialFolderResult {
  bool to_json{true};
  bool dry_run{false};
  std::size_t found{0};
  std::size_t converted{0};
  std::size_t skipped_existing{0};
  std::size_t failed{0};
  std::vector<MaterialFolderItem> items;
  std::vector<MaterialFolderFailure> failures;
};

std::string_view shown_field_name(std::string_view material_name) noexcept;

std::expected<MaterialFile, MaterialOpError> load_material_file(const std::filesystem::path& path);

MaterialInspection inspect_material_file(const MaterialFile& file, std::string file_name = {});

std::expected<MaterialInspection, MaterialOpError> inspect_material_file(const std::filesystem::path& path);

bool apply_shown_field(MaterialFile& file, std::string_view name, const std::string& value);

std::expected<std::vector<std::string>, MaterialOpError> apply_material_fields(
    MaterialFile& file,
    const std::map<std::string, std::string, std::less<>>& fields);

std::expected<MaterialSetResult, MaterialOpError> set_material_fields_file(
    const std::filesystem::path& path,
    const std::map<std::string, std::string, std::less<>>& fields,
    const std::filesystem::path& output = {});

std::expected<std::string, MaterialOpError> material_file_to_json(
    const std::filesystem::path& source,
    const std::filesystem::path& output = {},
    bool overwrite = false);

std::expected<std::string, MaterialOpError> material_file_from_json(
    const std::filesystem::path& source,
    const std::filesystem::path& output,
    bool overwrite = false);

std::expected<MaterialFolderResult, MaterialOpError> convert_material_folder(
    const std::filesystem::path& folder,
    bool to_json_direction,
    bool dry_run,
    bool overwrite = false);

}  // namespace fo4::material
