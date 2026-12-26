#pragma once

#include <filesystem>

namespace fo4::io {

// Invariant: exclusive between threads and processes for one destination while the object lives, and the destination's folder is created.
class FileLock {
public:
  explicit FileLock(const std::filesystem::path& destination);
  ~FileLock();
  FileLock(const FileLock&) = delete;
  FileLock& operator=(const FileLock&) = delete;

private:
#if defined(_WIN32)
  void* handle_{nullptr};
#else
  int fd_{-1};
#endif
};

}  // namespace fo4::io
