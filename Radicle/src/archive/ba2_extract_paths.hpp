#pragma once

#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::archive::detail {

std::string extract_path_key(const std::filesystem::path& path);

void require_writable_destination(const std::filesystem::path& destination,
                                  const std::filesystem::path& archive_path,
                                  bool overwrite);

std::filesystem::path extract_destination_for(const std::filesystem::path& root,
                                              std::string_view inner_path);

void reject_file_directory_conflicts(const std::filesystem::path& root,
                                     const std::vector<std::filesystem::path>& destinations);

void write_extracted_atomically(const std::filesystem::path& destination,
                                std::span<const std::byte> bytes,
                                bool overwrite);

}  // namespace fo4::archive::detail
