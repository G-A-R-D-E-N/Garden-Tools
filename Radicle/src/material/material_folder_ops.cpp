#include "fo4/material/material_ops.hpp"
#include "fo4/io/path_text.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace fo4::material {
namespace {

constexpr std::size_t k_max_folder_files = 50000;
constexpr std::size_t k_max_listed_items = 200;

std::string lower_ascii(std::string_view value) {
  std::string result(value);
  std::ranges::transform(result, result.begin(), [](unsigned char c) {
    return static_cast<char>(std::tolower(c));
  });
  return result;
}

bool has_suffix(const std::string& name, std::string_view suffix) {
  return name.size() >= suffix.size() && lower_ascii(name).ends_with(suffix);
}

std::filesystem::path json_output_for(const std::filesystem::path& material) {
  auto output = material;
  output += ".json";
  return output;
}

std::filesystem::path material_output_for(const std::filesystem::path& json) {
  auto output = json;
  output.replace_extension();
  return output;
}

}  // namespace

std::expected<std::vector<std::pair<std::filesystem::path, std::filesystem::path>>, MaterialOpError>
collect_material_folder_plan(const std::filesystem::path& folder, bool to_json_direction) {
  std::error_code ec;
  if (folder.empty() || !std::filesystem::is_directory(folder, ec)) {
    return std::unexpected(MaterialOpError{"MaterialFolderMissing", "Folder not found: " + fo4::io::utf8(folder)});
  }
  std::vector<std::pair<std::filesystem::path, std::filesystem::path>> plan;
  auto walker = std::filesystem::recursive_directory_iterator(
      folder, std::filesystem::directory_options::skip_permission_denied, ec);
  if (ec) return std::unexpected(MaterialOpError{"MaterialFolderUnreadable", ec.message()});
  for (const auto end = std::filesystem::recursive_directory_iterator(); walker != end; walker.increment(ec)) {
    if (ec) return std::unexpected(MaterialOpError{"MaterialFolderUnreadable", ec.message()});
    if (!walker->is_regular_file(ec)) continue;
    const auto name = fo4::io::utf8(walker->path().filename());
    if (to_json_direction && (has_suffix(name, ".bgsm") || has_suffix(name, ".bgem"))) {
      plan.emplace_back(walker->path(), json_output_for(walker->path()));
    } else if (!to_json_direction && (has_suffix(name, ".bgsm.json") || has_suffix(name, ".bgem.json"))) {
      plan.emplace_back(walker->path(), material_output_for(walker->path()));
    }
    if (plan.size() > k_max_folder_files) {
      return std::unexpected(
          MaterialOpError{"MaterialFolderTooLarge", "More than 50000 materials in the folder; choose a smaller folder"});
    }
  }
  return plan;
}

std::expected<MaterialFolderResult, MaterialOpError> convert_material_folder(
    const std::filesystem::path& folder,
    bool to_json_direction,
    bool dry_run,
    bool overwrite) {
  auto plan = collect_material_folder_plan(folder, to_json_direction);
  if (!plan) return std::unexpected(plan.error());

  MaterialFolderResult result;
  result.to_json = to_json_direction;
  result.dry_run = dry_run;
  result.found = plan->size();
  for (const auto& [from, to] : *plan) {
    std::error_code present;
    const bool exists = std::filesystem::exists(to, present) || present;
    if (exists && !overwrite) {
      ++result.skipped_existing;
      continue;
    }
    if (!dry_run) {
      auto converted = to_json_direction ? material_file_to_json(from, to, overwrite)
                                         : material_file_from_json(from, to, overwrite);
      if (!converted) {
        if (result.failures.size() < k_max_listed_items) {
          result.failures.push_back(MaterialFolderFailure{fo4::io::utf8(from), converted.error().message});
        }
        continue;
      }
    }
    ++result.converted;
    if (result.items.size() < k_max_listed_items) {
      result.items.push_back(MaterialFolderItem{fo4::io::utf8(from), fo4::io::utf8(to)});
    }
  }
  result.failed = plan->size() - result.converted - result.skipped_existing;
  return result;
}

}  // namespace fo4::material
