#include "fo4/io/held_directory.hpp"

#include "fo4/io/atomic_write.hpp"
#include "fo4/io/file_io.hpp"
#include "fo4/io/path_text.hpp"

#include <atomic>
#include <cerrno>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

#if defined(_WIN32)
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#else
  #include <fcntl.h>
  #include <sys/stat.h>
  #include <unistd.h>
  #if defined(__linux__)
    #include <linux/fs.h>
    #include <sys/syscall.h>
  #endif
#endif

namespace fo4::io {

namespace fs = std::filesystem;

#if !defined(_WIN32)
namespace {

std::atomic<std::uint64_t> g_staged_seq{1};

std::string stage_in_dir(int dir_fd, const std::string& final_name, std::span<const std::byte> bytes) {
  std::string staged_name;
  int file_fd = -1;
  for (int attempt = 0; attempt < 64; ++attempt) {
    const auto seq = g_staged_seq.fetch_add(1, std::memory_order_relaxed);
    staged_name = "." + final_name + ".tmp." + std::to_string(::getpid()) + "." + std::to_string(seq);
    file_fd = ::openat(dir_fd, staged_name.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0666);
    if (file_fd >= 0) break;
    if (errno != EEXIST) {
      throw std::runtime_error("Cannot create staged file: " + std::error_code(errno, std::generic_category()).message());
    }
  }
  if (file_fd < 0) throw std::runtime_error("Cannot allocate unique staged file name");
  std::size_t written = 0;
  while (written < bytes.size()) {
    const auto n = ::write(file_fd, bytes.data() + written, bytes.size() - written);
    if (n < 0) {
      if (errno == EINTR) continue;
      const int err = errno;
      ::close(file_fd);
      ::unlinkat(dir_fd, staged_name.c_str(), 0);
      throw std::runtime_error("Cannot write staged file: " + std::error_code(err, std::generic_category()).message());
    }
    written += static_cast<std::size_t>(n);
  }
  if (::fsync(file_fd) != 0) {
    const int err = errno;
    ::close(file_fd);
    ::unlinkat(dir_fd, staged_name.c_str(), 0);
    throw std::runtime_error("Cannot sync staged file: " + std::error_code(err, std::generic_category()).message());
  }
  ::close(file_fd);
  return staged_name;
}

bool publish_in_dir(int dir_fd, const std::string& staged_name, const std::string& final_name, bool replace_existing) {
  if (replace_existing) {
    struct stat st {};
    if (::fstatat(dir_fd, final_name.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0 && S_ISREG(st.st_mode)) {
      const int chmod_rc = ::fchmodat(dir_fd, staged_name.c_str(), st.st_mode & 07777, 0);
      static_cast<void>(chmod_rc); // Best-effort mode preservation; silences GCC -Werror=unused-result under -O3.
    }
    if (::renameat(dir_fd, staged_name.c_str(), dir_fd, final_name.c_str()) == 0) return true;
    const int err = errno;
    ::unlinkat(dir_fd, staged_name.c_str(), 0);
    throw std::runtime_error("Cannot publish staged file: " + std::error_code(err, std::generic_category()).message());
  }
  if (::linkat(dir_fd, staged_name.c_str(), dir_fd, final_name.c_str(), 0) == 0) {
    ::unlinkat(dir_fd, staged_name.c_str(), 0);
    return true;
  }
  int err = errno;
#if defined(__linux__) && defined(SYS_renameat2) && defined(RENAME_NOREPLACE)
  if (err == EPERM || err == ENOTSUP || err == EOPNOTSUPP || err == EXDEV || err == ENOSYS) {
    if (::syscall(SYS_renameat2, dir_fd, staged_name.c_str(), dir_fd, final_name.c_str(), RENAME_NOREPLACE) == 0) {
      return true;
    }
    err = errno;
  }
#endif
  ::unlinkat(dir_fd, staged_name.c_str(), 0);
  if (err == EEXIST) return false;
  throw std::runtime_error("Cannot publish staged file: " + std::error_code(err, std::generic_category()).message());
}

}  // namespace
#endif

HeldDirectory::HeldDirectory(fs::path folder) : path_(std::move(folder)) {
#if defined(_WIN32)
  handle_ = ::CreateFileW(path_.c_str(), FILE_LIST_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                          OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS, nullptr);
  if (handle_ == INVALID_HANDLE_VALUE) {
    throw std::runtime_error("Cannot open output folder: " + utf8(path_));
  }
#else
  fd_ = ::open(path_.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (fd_ < 0) throw std::runtime_error("Cannot open output folder: " + utf8(path_));
#endif
}

HeldDirectory::~HeldDirectory() {
#if defined(_WIN32)
  ::CloseHandle(handle_);
#else
  ::close(fd_);
#endif
}

fs::path HeldDirectory::resolved() const {
#if defined(_WIN32)
  const auto length = ::GetFinalPathNameByHandleW(handle_, nullptr, 0, FILE_NAME_NORMALIZED);
  std::wstring text(length, L'\0');
  const auto written = length ? ::GetFinalPathNameByHandleW(handle_, text.data(), length, FILE_NAME_NORMALIZED) : 0;
  if (!written || written >= length) {
    throw std::runtime_error("Cannot resolve output folder: " + utf8(path_));
  }
  text.resize(written);
  if (text.starts_with(L"\\\\?\\UNC\\")) return fs::path(L"\\\\" + text.substr(8));
  if (text.starts_with(L"\\\\?\\")) return fs::path(text.substr(4));
  return fs::path(text);
#elif defined(__linux__)
  return fs::read_symlink(by_handle());
#else
  return fs::canonical(path_);
#endif
}

fs::path HeldDirectory::child(const fs::path& name) const {
#if defined(__linux__)
  return by_handle() / name;
#else
  return resolved() / name;
#endif
}

bool HeldDirectory::write_file(const fs::path& name,
                               std::span<const std::byte> bytes,
                               bool replace_existing,
                               const std::function<void(const fs::path&)>& before_publish) const {
#if defined(_WIN32)
  return write_file_checked(child(name), bytes, replace_existing, before_publish);
#else
  const std::string final_name = name.filename().string();
  if (final_name.empty() || final_name == "." || final_name == ".." || name != fs::path(final_name)) {
    throw std::runtime_error("Invalid file name for held directory write: " + utf8(name));
  }
  const std::string staged_name = stage_in_dir(fd_, final_name, bytes);
  if (before_publish) {
    try {
      before_publish(child(staged_name));
    } catch (...) {
      ::unlinkat(fd_, staged_name.c_str(), 0);
      throw;
    }
  }
  return publish_in_dir(fd_, staged_name, final_name, replace_existing);
#endif
}

#if !defined(_WIN32)
fs::path HeldDirectory::by_handle() const { return fs::path("/proc/self/fd") / std::to_string(fd_); }
#endif

}  // namespace fo4::io
