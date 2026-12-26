#pragma once

#include <cstddef>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fo4::io {

std::vector<std::byte> read_binary_file(const std::filesystem::path& path);
std::optional<std::vector<std::byte>> try_read_binary_file(const std::filesystem::path& path);
std::string read_text_file(const std::filesystem::path& path);
bool file_is_readable(const std::filesystem::path& path);
bool file_matches_bytes(const std::filesystem::path& path, std::span<const std::byte> expected);
void backup_existing_file(const std::filesystem::path& target, int max_backups = 3);

}
