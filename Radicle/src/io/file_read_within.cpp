#include "fo4/io/file_io.hpp"
#include "fo4/io/path_text.hpp"

#include <algorithm>
#include <cerrno>
#include <climits>
#include <stdexcept>
#include <string>
#include <system_error>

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
#endif

namespace fo4::io {
namespace {

#if defined(_WIN32)
struct OwnedHandle {
  HANDLE handle;
  ~OwnedHandle() {
    if (handle != INVALID_HANDLE_VALUE) ::CloseHandle(handle);
  }
};

std::optional<std::wstring> final_path(const HANDLE handle) {
  const auto needed = ::GetFinalPathNameByHandleW(handle, nullptr, 0, FILE_NAME_NORMALIZED);
  if (needed == 0) return std::nullopt;
  std::wstring text(needed, L'\0');
  const auto written = ::GetFinalPathNameByHandleW(handle, text.data(), needed, FILE_NAME_NORMALIZED);
  if (written == 0 || written >= needed) return std::nullopt;
  text.resize(written);
  return text;
}
#else
bool is_within(const std::filesystem::path& root, const std::filesystem::path& actual) {
  const auto relative = actual.lexically_relative(root);
  return !relative.empty() && *relative.begin() != std::filesystem::path("..");
}

std::optional<std::filesystem::path> opened_path(const int fd) {
#if defined(__linux__)
  std::error_code ec;
  auto target = std::filesystem::read_symlink(std::filesystem::path("/proc/self/fd") / std::to_string(fd), ec);
  if (ec) return std::nullopt;
  return target;
#elif defined(__APPLE__)
  char buffer[PATH_MAX];
  if (::fcntl(fd, F_GETPATH, buffer) != 0) return std::nullopt;
  return std::filesystem::path(buffer);
#else
  static_cast<void>(fd);
  return std::nullopt;
#endif
}
#endif

}  // namespace

std::optional<std::vector<std::byte>> read_file_bytes_within(const std::filesystem::path& root,
                                                             const std::filesystem::path& path,
                                                             const std::uintmax_t max_bytes) {
#if defined(_WIN32)
  constexpr DWORD k_share = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
  const OwnedHandle folder{::CreateFileW(root.c_str(), FILE_READ_ATTRIBUTES, k_share, nullptr, OPEN_EXISTING,
                                         FILE_FLAG_BACKUP_SEMANTICS, nullptr)};
  if (folder.handle == INVALID_HANDLE_VALUE) {
    throw std::runtime_error("could not open folder: " + utf8(root));
  }
  const OwnedHandle file{::CreateFileW(path.c_str(), GENERIC_READ, k_share, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr)};
  if (file.handle == INVALID_HANDLE_VALUE) {
    throw std::runtime_error("could not open file: " + utf8(path));
  }
  if (::GetFileType(file.handle) != FILE_TYPE_DISK) {
    throw std::runtime_error("not a regular file: " + utf8(path));
  }
  LARGE_INTEGER length{};
  if (!::GetFileSizeEx(file.handle, &length) || length.QuadPart < 0) {
    throw std::runtime_error("could not determine file size: " + utf8(path));
  }
  auto below = final_path(folder.handle);
  const auto opened = final_path(file.handle);
  if (!below || !opened) return std::nullopt;
  if (!below->ends_with(L'\\')) below->push_back(L'\\');
  if (!opened->starts_with(*below)) return std::nullopt;
  const auto byte_count = static_cast<std::uintmax_t>(length.QuadPart);
#else
  const auto canonical_root = std::filesystem::canonical(root);
  const int fd = ::open(path.c_str(), O_RDONLY | O_CLOEXEC | O_NONBLOCK);
  if (fd < 0) {
    throw std::runtime_error("could not open file: " + utf8(path));
  }
  struct FdGuard {
    int fd;
    ~FdGuard() { ::close(fd); }
  } guard{fd};
  struct stat status {};
  if (::fstat(fd, &status) != 0 || !S_ISREG(status.st_mode)) {
    throw std::runtime_error("not a regular file: " + utf8(path));
  }
  const auto opened = opened_path(fd);
  if (!opened || !is_within(canonical_root, *opened)) return std::nullopt;
  if (status.st_size < 0) {
    throw std::runtime_error("could not determine file size: " + utf8(path));
  }
  const auto byte_count = static_cast<std::uintmax_t>(status.st_size);
#endif
  if (byte_count > max_bytes) {
    throw std::length_error("file exceeds size limit: " + utf8(path));
  }
  std::vector<std::byte> bytes(static_cast<std::size_t>(byte_count));
  std::size_t done = 0;
  while (done < bytes.size()) {
#if defined(_WIN32)
    const auto want = static_cast<DWORD>(std::min(bytes.size() - done, static_cast<std::size_t>(std::numeric_limits<DWORD>::max())));
    DWORD got = 0;
    if (!::ReadFile(file.handle, bytes.data() + done, want, &got, nullptr)) got = 0;
#else
    const auto got = ::read(fd, bytes.data() + done, bytes.size() - done);
    if (got < 0 && errno == EINTR) continue;
#endif
    if (got <= 0) {
      throw std::runtime_error("could not read complete file: " + utf8(path));
    }
    done += static_cast<std::size_t>(got);
  }
  return bytes;
}

}  // namespace fo4::io
