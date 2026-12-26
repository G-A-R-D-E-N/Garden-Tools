#include "fo4/io/file_lock.hpp"

#include "fo4/io/path_text.hpp"

#include <cerrno>
#include <stdexcept>
#include <string>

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
#include <sys/file.h>
#include <unistd.h>
#endif

namespace fo4::io {

#if defined(_WIN32)
namespace {

std::filesystem::path lock_path_for(const std::filesystem::path& destination) {
  auto name = destination.filename().wstring();
  while (!name.empty() && (name.back() == L' ' || name.back() == L'.')) name.pop_back();
  auto lock = name.empty() ? destination : (destination.parent_path() / std::filesystem::path(name));
  lock += L".lock";
  return lock;
}

}  // namespace

FileLock::FileLock(const std::filesystem::path& destination) {
  if (destination.has_parent_path()) std::filesystem::create_directories(destination.parent_path());
  const auto lock = lock_path_for(destination);
  constexpr ULONGLONG k_wait_ms = 10000;
  const auto deadline = ::GetTickCount64() + k_wait_ms;
  for (;;) {
    handle_ = ::CreateFileW(lock.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                            FILE_ATTRIBUTE_HIDDEN | FILE_FLAG_DELETE_ON_CLOSE, nullptr);
    if (handle_ != INVALID_HANDLE_VALUE) return;
    const auto error = ::GetLastError();
    const bool held = error == ERROR_FILE_EXISTS || error == ERROR_SHARING_VIOLATION || error == ERROR_ACCESS_DENIED;
    if (!held || ::GetTickCount64() >= deadline) {
      throw std::runtime_error("cannot lock " + utf8(destination) + " (error " + std::to_string(error) + ")");
    }
    ::Sleep(10);
  }
}

FileLock::~FileLock() { ::CloseHandle(handle_); }
#else
FileLock::FileLock(const std::filesystem::path& destination) {
  const auto folder = destination.has_parent_path() ? destination.parent_path() : std::filesystem::path(".");
  std::filesystem::create_directories(folder);
  fd_ = ::open(folder.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
  if (fd_ < 0) throw std::runtime_error("cannot lock " + utf8(destination));
  while (::flock(fd_, LOCK_EX) != 0) {
    if (errno != EINTR) {
      ::close(fd_);
      throw std::runtime_error("cannot lock " + utf8(destination));
    }
  }
}

FileLock::~FileLock() { ::close(fd_); }
#endif

}  // namespace fo4::io
