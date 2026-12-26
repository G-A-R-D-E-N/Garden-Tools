#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fo4::io {

bool same_file(const std::filesystem::path& a, const std::filesystem::path& b);

struct FileIdentity {
  std::uint64_t volume{0};
  std::uint64_t index{0};
  bool operator==(const FileIdentity&) const = default;
};

FileIdentity file_identity(const std::filesystem::path& path);

std::vector<std::byte> read_file_bytes(
    const std::filesystem::path& path,
    std::uintmax_t max_bytes = std::numeric_limits<std::uintmax_t>::max());

std::string read_file_text(
    const std::filesystem::path& path,
    std::uintmax_t max_bytes = std::numeric_limits<std::uintmax_t>::max());

bool write_file_checked(const std::filesystem::path& output,
                        std::span<const std::byte> bytes,
                        bool overwrite,
                        const std::function<void(const std::filesystem::path& staged)>& before_publish = {});

std::optional<std::vector<std::byte>> read_file_bytes_within(
    const std::filesystem::path& root,
    const std::filesystem::path& path,
    std::uintmax_t max_bytes = std::numeric_limits<std::uintmax_t>::max());

bool copy_file_atomic(const std::filesystem::path& source,
                      const std::filesystem::path& destination,
                      bool overwrite);

}  // namespace fo4::io
