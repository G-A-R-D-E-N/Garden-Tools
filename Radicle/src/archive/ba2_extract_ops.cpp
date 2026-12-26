#include "fo4/archive/ba2_reader.hpp"

#include "ba2_extract_paths.hpp"
#include "fo4/archive/path_filter.hpp"
#include "fo4/io/path_text.hpp"

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <limits>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace fo4::archive {

std::string extract_ba2_file_to_disk(const std::filesystem::path& archive_path,
                                     std::string_view inner_path,
                                     const std::filesystem::path& output_path,
                                     bool overwrite) {
  detail::require_writable_destination(output_path, archive_path, overwrite);
  const auto payload = extract_ba2_entry_bytes(archive_path, inner_path);
  detail::write_extracted_atomically(output_path, payload, overwrite);
  return "Extracted " + std::string(inner_path) + " to " + io::utf8(output_path);
}

Ba2ExtractBatchResult extract_ba2_selected_to_disk(
    const std::filesystem::path& archive_path,
    const std::vector<std::string>& inner_paths,
    const std::filesystem::path& output_directory,
    bool overwrite,
    const std::function<bool(std::string_view)>& is_protected_name) {
  if (inner_paths.empty()) {
    throw std::invalid_argument("innerPaths must contain at least one archive entry path");
  }
  const auto archive = open_ba2(archive_path);

  struct WorkItem {
    std::size_t entry_index;
    std::filesystem::path destination;
  };
  std::vector<WorkItem> work;
  std::set<std::string> destinations;
  std::visit(
      [&](const auto& a) {
        for (const auto& inner_path : inner_paths) {
          const auto* entry = find_entry(a, inner_path);
          if (entry == nullptr) {
            throw std::invalid_argument("archive entry not found: " + inner_path);
          }
          const auto destination = detail::extract_destination_for(output_directory, entry->path);
          detail::require_writable_destination(destination, archive_path, overwrite);
          if (is_protected_name && is_protected_name(entry->path)) {
            throw std::invalid_argument("archive entry has a protected output name: " + entry->path);
          }
          const auto key = detail::extract_path_key(destination);
          if (!destinations.insert(key).second) {
            throw std::invalid_argument("selected entries collide at output path: " + io::utf8(destination));
          }
          work.push_back({static_cast<std::size_t>(entry - a.entries.data()), destination});
        }
      },
      archive);

  std::vector<std::filesystem::path> planned;
  planned.reserve(work.size());
  for (const auto& item : work) planned.push_back(item.destination);
  detail::reject_file_directory_conflicts(output_directory, planned);

  for (const auto& item : work) {
    std::vector<std::byte> payload;
    std::visit([&](const auto& a) { payload = extract_entry(a.entries[item.entry_index]); }, archive);
    detail::write_extracted_atomically(item.destination, payload, overwrite);
  }
  return Ba2ExtractBatchResult{work.size(), work.size(), work.size()};
}

Ba2ExtractBatchResult extract_ba2_all_to_disk(
    const std::filesystem::path& archive_path,
    const std::filesystem::path& output_directory,
    std::string_view filter_text,
    std::string_view filter_mode,
    int limit_value,
    bool overwrite,
    const std::function<bool(std::string_view)>& is_protected_name) {
  const PathFilter filter(std::string(filter_text), filter_mode);
  const std::size_t limit = limit_value <= 0
                                ? std::numeric_limits<std::size_t>::max()
                                : static_cast<std::size_t>(std::clamp(limit_value, 1, 100000));
  const auto archive = open_ba2(archive_path);

  std::vector<std::size_t> entry_indices;
  std::set<std::string> destinations;
  std::vector<std::filesystem::path> output_paths;
  std::size_t matched = 0;
  std::visit(
      [&](const auto& a) {
        for (std::size_t index = 0; index < a.entries.size(); ++index) {
          const auto& entry = a.entries[index];
          if (!filter.matches(entry.path)) continue;
          ++matched;
          if (entry_indices.size() >= limit) continue;
          const auto destination = detail::extract_destination_for(output_directory, entry.path);
          detail::require_writable_destination(destination, archive_path, overwrite);
          if (is_protected_name && is_protected_name(entry.path)) {
            throw std::invalid_argument("archive entry has a protected output name: " + entry.path);
          }
          const auto key = detail::extract_path_key(destination);
          if (!destinations.insert(key).second) {
            throw std::invalid_argument("archive entries collide at output path: " + io::utf8(destination));
          }
          entry_indices.push_back(index);
          output_paths.push_back(destination);
        }
      },
      archive);
  detail::reject_file_directory_conflicts(output_directory, output_paths);

  for (std::size_t index = 0; index < entry_indices.size(); ++index) {
    std::vector<std::byte> payload;
    std::visit([&](const auto& a) { payload = extract_entry(a.entries[entry_indices[index]]); }, archive);
    detail::write_extracted_atomically(output_paths[index], payload, overwrite);
  }
  return Ba2ExtractBatchResult{entry_indices.size(), matched, limit};
}

}  // namespace fo4::archive
