#include "fo4/io/file_io.hpp"

#include "fo4/io/atomic_write.hpp"
#include "fo4/io/path_text.hpp"

#include <array>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#if defined(_WIN32)
  #ifndef WIN32_LEAN_AND_MEAN
    #define WIN32_LEAN_AND_MEAN
  #endif
  #ifndef NOMINMAX
    #define NOMINMAX
  #endif
  #include <windows.h>
#else
  #include <sys/stat.h>
#endif

namespace fo4::io {

bool same_file(const std::filesystem::path& a, const std::filesystem::path& b) {
  std::error_code ec;
  if (std::filesystem::exists(a, ec) && !ec) {
    std::error_code equivalent_error;
    if (std::filesystem::equivalent(a, b, equivalent_error) && !equivalent_error) {
      return true;
    }
  }
  const auto canonical = [](const std::filesystem::path& path, std::error_code& error) {
    const auto absolute = std::filesystem::absolute(path, error);
    return error ? absolute : std::filesystem::weakly_canonical(absolute, error);
  };
  std::error_code error_a;
  std::error_code error_b;
  const auto canonical_a = canonical(a, error_a);
  const auto canonical_b = canonical(b, error_b);
  return !error_a && !error_b && canonical_a == canonical_b;
}

FileIdentity file_identity(const std::filesystem::path& path) {
#if defined(_WIN32)
  const HANDLE handle = ::CreateFileW(path.c_str(), FILE_READ_ATTRIBUTES,
                                      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr,
                                      OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    throw std::runtime_error("could not inspect file: " + utf8(path));
  }
  BY_HANDLE_FILE_INFORMATION info{};
  const bool inspected = ::GetFileInformationByHandle(handle, &info) != 0;
  ::CloseHandle(handle);
  if (!inspected) {
    throw std::runtime_error("could not inspect file: " + utf8(path));
  }
  return FileIdentity{info.dwVolumeSerialNumber,
                      (static_cast<std::uint64_t>(info.nFileIndexHigh) << 32) | info.nFileIndexLow};
#else
  struct stat status {};
  if (::lstat(path.c_str(), &status) != 0) {
    throw std::runtime_error("could not inspect file: " + utf8(path));
  }
  return FileIdentity{static_cast<std::uint64_t>(status.st_dev), static_cast<std::uint64_t>(status.st_ino)};
#endif
}

std::vector<std::byte> read_file_bytes(const std::filesystem::path& path,
                                       std::uintmax_t max_bytes) {
  std::ifstream stream(path, std::ios::binary | std::ios::ate);
  if (!stream) {
    throw std::runtime_error("could not open file: " + utf8(path));
  }
  const auto length = stream.tellg();
  if (length < 0) {
    throw std::runtime_error("could not determine file size: " + utf8(path));
  }
  const auto byte_count = static_cast<std::uintmax_t>(length);
  if (byte_count > max_bytes) {
    throw std::length_error("file exceeds size limit: " + utf8(path));
  }
  stream.seekg(0, std::ios::beg);
  std::vector<std::byte> bytes(static_cast<std::size_t>(byte_count));
  if (!bytes.empty()) {
    stream.read(reinterpret_cast<char*>(bytes.data()),
                static_cast<std::streamsize>(bytes.size()));
    if (!stream) {
      throw std::runtime_error("could not read complete file: " + utf8(path));
    }
  }
  return bytes;
}

std::string read_file_text(const std::filesystem::path& path,
                           std::uintmax_t max_bytes) {
  std::ifstream stream(path, std::ios::binary | std::ios::ate);
  if (!stream) {
    throw std::runtime_error("could not open file: " + utf8(path));
  }
  const auto length = stream.tellg();
  if (length < 0) {
    throw std::runtime_error("could not determine file size: " + utf8(path));
  }
  const auto byte_count = static_cast<std::uintmax_t>(length);
  if (byte_count > max_bytes) {
    throw std::length_error("file exceeds size limit: " + utf8(path));
  }
  stream.seekg(0, std::ios::beg);
  std::string text(static_cast<std::size_t>(byte_count), '\0');
  if (!text.empty()) {
    stream.read(text.data(), static_cast<std::streamsize>(text.size()));
    if (!stream) {
      throw std::runtime_error("could not read complete file: " + utf8(path));
    }
  }
  if (max_bytes != std::numeric_limits<std::uintmax_t>::max() && stream.peek() != std::char_traits<char>::eof()) {
    throw std::runtime_error("file grew while being read: " + utf8(path));
  }
  return text;
}

bool write_file_checked(const std::filesystem::path& output,
                        std::span<const std::byte> bytes,
                        bool overwrite,
                        const std::function<void(const std::filesystem::path& staged)>& before_publish) {
  std::error_code present;
  if (!overwrite && (std::filesystem::exists(output, present) || present)) {
    return false;
  }
  if (!output.parent_path().empty()) {
    std::filesystem::create_directories(output.parent_path());
  }
  auto staged = StagedFile::create(output);
  try {
    if (!bytes.empty()) {
      staged.write(bytes);
    }
    staged.finish();
    staged.verify(bytes.size());
    if (before_publish) before_publish(staged.path());
  } catch (...) {
    std::move(staged).cancel();
    throw;
  }
  if (overwrite) {
    std::move(staged).commit();
    return true;
  }
  return std::move(staged).commit_if_absent();
}

bool copy_file_atomic(const std::filesystem::path& source,
                      const std::filesystem::path& destination,
                      bool overwrite) {
  std::ifstream input(source, std::ios::binary);
  if (!input) {
    throw std::runtime_error("could not open staged file: " + utf8(source));
  }
  if (!destination.parent_path().empty()) {
    std::filesystem::create_directories(destination.parent_path());
  }
  auto output = StagedFile::create(destination);
  try {
    std::array<char, 65536> buffer{};
    while (input) {
      input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
      const auto count = input.gcount();
      if (count > 0) {
        output.write(std::span<const std::byte>(
            reinterpret_cast<const std::byte*>(buffer.data()),
            static_cast<std::size_t>(count)));
      }
    }
    if (!input.eof()) {
      throw std::runtime_error("could not read staged file: " + utf8(source));
    }
    output.finish();
    output.verify(static_cast<std::size_t>(std::filesystem::file_size(source)));
  } catch (...) {
    std::move(output).cancel();
    throw;
  }
  if (overwrite) {
    std::move(output).commit();
    return true;
  }
  return std::move(output).commit_if_absent();
}

}  // namespace fo4::io
