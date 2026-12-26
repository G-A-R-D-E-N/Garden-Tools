#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <span>

namespace fo4::io {

// Requires: the folder exists. Invariant: on Windows it cannot be renamed or replaced while held.
class HeldDirectory {
public:
  explicit HeldDirectory(std::filesystem::path folder);
  ~HeldDirectory();
  HeldDirectory(const HeldDirectory&) = delete;
  HeldDirectory& operator=(const HeldDirectory&) = delete;

  std::filesystem::path resolved() const;
  // Invariant: on Linux the path goes through the held descriptor, so swapping a parent folder for a link cannot redirect it.
  std::filesystem::path child(const std::filesystem::path& name) const;
  // Stages and publishes a file directly inside this held directory (descriptor-relative openat/linkat/renameat on POSIX).
  bool write_file(const std::filesystem::path& name,
                  std::span<const std::byte> bytes,
                  bool replace_existing,
                  const std::function<void(const std::filesystem::path&)>& before_publish = {}) const;

private:
  std::filesystem::path path_;
#if defined(_WIN32)
  void* handle_{nullptr};  // HANDLE, type-erased to keep windows.h out of headers
#else
  std::filesystem::path by_handle() const;
  int fd_{-1};
#endif
};

}  // namespace fo4::io
