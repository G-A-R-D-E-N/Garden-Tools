#include "fo4/io/atomic_write.hpp"
#include "fo4/io/path_text.hpp"

#include <algorithm>
#include <atomic>
#include <cerrno>
#include <chrono>
#include <cstddef>
#include <cstring>
#include <fstream>
#include <limits>
#include <optional>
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
  #ifndef WIN32_NO_STATUS
    #define WIN32_NO_STATUS
  #endif
  #include <windows.h>
  #undef WIN32_NO_STATUS
  #include <ntstatus.h>
  #include <aclapi.h>
  #include <winternl.h>
#else
  #include <climits>
  #include <fcntl.h>
  #include <sys/stat.h>
  #include <unistd.h>
  #if defined(__linux__)
    #include <linux/fs.h>
    #include <sys/syscall.h>
  #endif
#endif

namespace fo4::io {
namespace {

std::filesystem::path temp_sibling(const std::filesystem::path& path) {
  static std::atomic<std::uint64_t> counter{0};
  const auto unique = static_cast<std::uint64_t>(
                          std::chrono::steady_clock::now().time_since_epoch().count()) ^
                      (counter.fetch_add(1, std::memory_order_relaxed) << 32u);
  for (int attempt = 0; attempt < 8; ++attempt) {
    auto candidate = path;
    candidate += ".radicle-tmp-" + std::to_string(unique) + "-" + std::to_string(attempt);
    std::error_code ec;
    if (!std::filesystem::exists(candidate, ec)) {
      return candidate;
    }
  }
  auto fallback = path;
  return fallback += ".radicle-tmp";
}

[[noreturn]] void discard_and_throw(const std::filesystem::path& temp,
                                    const std::string& message) {
  std::error_code remove_ec;
  std::filesystem::remove(temp, remove_ec);
  throw std::runtime_error(message);
}

std::vector<std::byte> read_existing_regular_file(
    const std::filesystem::path& path) {
#if defined(_WIN32)
  const auto handle = ::CreateFileW(
      path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
      FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    throw std::runtime_error(
        "unable to open dependency for rollback without following reparse points: " +
        utf8(path) + " (error " + std::to_string(::GetLastError()) + ")");
  }

  try {
    BY_HANDLE_FILE_INFORMATION info{};
    if (!::GetFileInformationByHandle(handle, &info)) {
      throw std::runtime_error(
          "unable to inspect dependency for rollback: " + utf8(path) +
          " (error " + std::to_string(::GetLastError()) + ")");
    }
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 ||
        (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
      throw std::runtime_error(
          "dependency must exist as a regular, non-reparse-point file: " +
          utf8(path));
    }

    LARGE_INTEGER size{};
    if (!::GetFileSizeEx(handle, &size) || size.QuadPart < 0 ||
        static_cast<std::uint64_t>(size.QuadPart) >
            static_cast<std::uint64_t>(std::numeric_limits<std::size_t>::max())) {
      throw std::runtime_error("unable to determine dependency size: " + utf8(path));
    }

    std::vector<std::byte> bytes(static_cast<std::size_t>(size.QuadPart));
    auto* data = reinterpret_cast<char*>(bytes.data());
    std::size_t remaining = bytes.size();
    constexpr auto k_max_chunk = static_cast<std::size_t>(0xFFFFFFFFu);
    while (remaining > 0) {
      const auto chunk = static_cast<DWORD>(remaining < k_max_chunk ? remaining : k_max_chunk);
      DWORD read = 0;
      if (!::ReadFile(handle, data, chunk, &read, nullptr) || read == 0) {
        throw std::runtime_error(
            "unable to read dependency for rollback: " + utf8(path) +
            " (error " + std::to_string(::GetLastError()) + ")");
      }
      data += read;
      remaining -= read;
    }

    ::CloseHandle(handle);
    return bytes;
  } catch (...) {
    ::CloseHandle(handle);
    throw;
  }
#else
  const auto fd = ::open(path.c_str(), O_RDONLY | O_NOFOLLOW);
  if (fd < 0) {
    throw std::runtime_error(
        "unable to open dependency for rollback without following symlinks: " +
        utf8(path) + ": " + std::strerror(errno));
  }

  try {
    struct stat status {};
    if (::fstat(fd, &status) != 0 || !S_ISREG(status.st_mode) || status.st_size < 0 ||
        static_cast<std::uintmax_t>(status.st_size) >
            static_cast<std::uintmax_t>(std::numeric_limits<std::size_t>::max())) {
      throw std::runtime_error(
          "dependency must exist as a readable regular, non-symlink file: " +
          utf8(path));
    }

    std::vector<std::byte> bytes(static_cast<std::size_t>(status.st_size));
    auto* data = reinterpret_cast<char*>(bytes.data());
    std::size_t remaining = bytes.size();
    while (remaining > 0) {
      const auto read = ::read(fd, data, remaining);
      if (read < 0 && errno == EINTR) continue;
      if (read <= 0) {
        throw std::runtime_error(
            "unable to read dependency for rollback: " + utf8(path) +
            (read < 0 ? ": " + std::string(std::strerror(errno)) : ": unexpected EOF"));
      }
      data += read;
      remaining -= static_cast<std::size_t>(read);
    }

    ::close(fd);
    return bytes;
  } catch (...) {
    ::close(fd);
    throw;
  }
#endif
}

#if defined(_WIN32)
// Best effort by design: a failure here must never fail the publish.
void copy_dacl_to_staged(const std::filesystem::path& from, const std::filesystem::path& to) {
  PACL dacl = nullptr;
  PSECURITY_DESCRIPTOR descriptor = nullptr;
  if (::GetNamedSecurityInfoW(from.c_str(), SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                              nullptr, nullptr, &dacl, nullptr, &descriptor) != ERROR_SUCCESS) {
    return;
  }
  SECURITY_DESCRIPTOR_CONTROL control = 0;
  DWORD revision = 0;
  if (::GetSecurityDescriptorControl(descriptor, &control, &revision)) {
    const SECURITY_INFORMATION info =
        DACL_SECURITY_INFORMATION |
        ((control & SE_DACL_PROTECTED) != 0 ? PROTECTED_DACL_SECURITY_INFORMATION
                                            : UNPROTECTED_DACL_SECURITY_INFORMATION);
    static_cast<void>(::SetNamedSecurityInfoW(const_cast<wchar_t*>(to.c_str()), SE_FILE_OBJECT,
                                              info, nullptr, nullptr, dacl, nullptr));
  }
  ::LocalFree(descriptor);
}
#endif

StagedFile stage_bytes(const std::filesystem::path& path,
                       const std::span<const std::byte> bytes) {
  auto staged = StagedFile::create(path);
  staged.write(bytes);
  staged.finish();
  try {
    staged.verify(bytes.size());
  } catch (...) {
    std::move(staged).cancel();
    throw;
  }
  return staged;
}

}  // namespace

#if defined(_WIN32)
StagedFile::StagedFile(StagedFile&& other) noexcept
    : path_(std::move(other.path_)),
      destination_(std::move(other.destination_)),
      handle_(std::exchange(other.handle_, nullptr)) {
  other.path_.clear();
  other.destination_.clear();
}
#else
StagedFile::StagedFile(StagedFile&& other) noexcept
    : path_(std::move(other.path_)),
      destination_(std::move(other.destination_)),
      fd_(std::exchange(other.fd_, -1)) {
  other.path_.clear();
  other.destination_.clear();
}
#endif

StagedFile& StagedFile::operator=(StagedFile&& other) {
  if (this != &other) {
    if (!discard()) {
      throw std::runtime_error("unable to discard staged file " + utf8(path_));
    }
    path_ = std::move(other.path_);
    destination_ = std::move(other.destination_);
#if defined(_WIN32)
    handle_ = std::exchange(other.handle_, nullptr);
#else
    fd_ = std::exchange(other.fd_, -1);
#endif
    other.path_.clear();
    other.destination_.clear();
  }
  return *this;
}

StagedFile::~StagedFile() { discard(); }

StagedFile StagedFile::create(const std::filesystem::path& destination) {
  if (destination.empty()) {
    throw std::runtime_error("destination path is empty");
  }

  const auto candidate = temp_sibling(destination);
  StagedFile staged;

#if defined(_WIN32)
  const auto handle = ::CreateFileW(candidate.c_str(), GENERIC_WRITE,
                                    FILE_SHARE_READ, nullptr, CREATE_NEW,
                                    FILE_ATTRIBUTE_NORMAL, nullptr);
  if (handle == INVALID_HANDLE_VALUE) {
    // The candidate is not ours unless CREATE_NEW succeeds. In particular,
    // losing a collision race must never make RAII cleanup delete the file
    // that another process created at this path.
    throw std::runtime_error("unable to create exclusive staging file " +
                             utf8(candidate));
  }
  try {
    staged.path_ = candidate;
    staged.destination_ = destination;
    staged.handle_ = handle;
  } catch (...) {
    ::CloseHandle(handle);
    std::error_code remove_ec;
    std::filesystem::remove(candidate, remove_ec);
    throw;
  }
#else
  const auto fd = ::open(candidate.c_str(),
                         O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, 0644);
  if (fd < 0) {
    // The candidate is not ours unless O_EXCL succeeds. In particular,
    // losing a collision race must never make RAII cleanup delete the file
    // that another process created at this path.
    throw std::runtime_error("unable to create exclusive staging file " +
                             utf8(candidate));
  }
  try {
    staged.path_ = candidate;
    staged.destination_ = destination;
    staged.fd_ = fd;
  } catch (...) {
    ::close(fd);
    std::error_code remove_ec;
    std::filesystem::remove(candidate, remove_ec);
    throw;
  }
#endif
  return staged;
}

void StagedFile::write(const std::span<const std::byte> bytes) {
#if defined(_WIN32)
  const auto* data = reinterpret_cast<const char*>(bytes.data());
  std::size_t remaining = bytes.size();
  // WriteFile accepts at most DWORD bytes per call; a size_t cast would
  // truncate at exactly 4 GiB and loop forever above it. Chunk explicitly.
  constexpr std::size_t k_max_chunk = static_cast<std::size_t>(0xFFFFFFFFu);
  while (remaining > 0) {
    const auto chunk = static_cast<DWORD>(remaining < k_max_chunk ? remaining : k_max_chunk);
    DWORD written = 0;
    if (!::WriteFile(static_cast<HANDLE>(handle_), data, chunk, &written, nullptr) ||
        written == 0) {
      const auto error = ::GetLastError();
      close();
      discard_and_throw(path_,
                        "unable to write staged file " + utf8(path_) +
                            " (error " + std::to_string(error) + ")");
    }
    data += written;
    remaining -= written;
  }
#else
  const auto* data = reinterpret_cast<const char*>(bytes.data());
  std::size_t remaining = bytes.size();
  while (remaining > 0) {
    const auto written = ::write(fd_, data, remaining);
    if (written <= 0) {
      if (written < 0) {
        const int saved = errno;
        close();
        discard_and_throw(path_,
                          "unable to write staged file " + utf8(path_) +
                              ": " + std::strerror(saved));
      }
      close();
      discard_and_throw(path_, "short write to staged file " + utf8(path_));
    }
    data += written;
    remaining -= static_cast<std::size_t>(written);
  }
#endif
}

void StagedFile::finish() {
#if defined(_WIN32)
  if (handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE) {
    const auto handle = static_cast<HANDLE>(handle_);
    handle_ = nullptr;
    if (!::FlushFileBuffers(handle)) {
      const auto error = ::GetLastError();
      ::CloseHandle(handle);
      discard_and_throw(path_, "unable to flush staged file " + utf8(path_) +
                                  " (error " + std::to_string(error) + ")");
    }
    if (!::CloseHandle(handle)) {
      const auto error = ::GetLastError();
      discard_and_throw(path_, "unable to close staged file " + utf8(path_) +
                                  " (error " + std::to_string(error) + ")");
    }
  }
#else
  if (fd_ >= 0) {
    const auto fd = std::exchange(fd_, -1);
    if (::fsync(fd) != 0) {
      const int saved = errno;
      ::close(fd);
      discard_and_throw(path_, "unable to flush staged file " + utf8(path_) +
                                  ": " + std::strerror(saved));
    }
    if (::close(fd) != 0) {
      const int saved = errno;
      discard_and_throw(path_, "unable to close staged file " + utf8(path_) +
                                  ": " + std::strerror(saved));
    }
  }
#endif
}

void StagedFile::verify(const std::size_t expectedSize) const {
  std::error_code ec;
  const auto status = std::filesystem::symlink_status(path_, ec);
  if (ec || !std::filesystem::is_regular_file(status)) {
    throw std::runtime_error("staged output is not a regular file: " + utf8(path_));
  }
  const auto size = std::filesystem::file_size(path_, ec);
  if (ec || size != expectedSize) {
    throw std::runtime_error("staged output size mismatch: " + utf8(path_));
  }
}

void StagedFile::commit() && {
  static_cast<void>(publish(true));
}

bool StagedFile::commit_if_absent() && {
  return publish(false);
}

bool StagedFile::publish(const bool replace_existing) {
  std::error_code status_ec;
  const auto existing = std::filesystem::symlink_status(destination_, status_ec);
  if (!status_ec && std::filesystem::is_regular_file(existing)) {
    std::error_code perm_ec;
    std::filesystem::permissions(path_, existing.permissions(), perm_ec);
#if defined(_WIN32)
    if (replace_existing) copy_dacl_to_staged(destination_, path_);
#endif
  }

#if defined(_WIN32)
  const DWORD flags = replace_existing ? (MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)
                                       : MOVEFILE_WRITE_THROUGH;
  const auto replaced = ::MoveFileExW(path_.c_str(), destination_.c_str(), flags) != 0;
  const auto error = replaced ? DWORD{0} : ::GetLastError();
  const auto exists = !replace_existing && (error == ERROR_ALREADY_EXISTS || error == ERROR_FILE_EXISTS);
#else
  std::error_code ec;
  if (replace_existing) {
    std::filesystem::rename(path_, destination_, ec);
  } else if (::link(path_.c_str(), destination_.c_str()) == 0) {
    std::error_code remove_ec;
    std::filesystem::remove(path_, remove_ec);
  } else {
    const int link_error = errno;
#if defined(__linux__) && defined(SYS_renameat2)
    if (link_error == EPERM || link_error == ENOTSUP || link_error == EOPNOTSUPP ||
        link_error == EXDEV || link_error == ENOSYS) {
      if (::syscall(SYS_renameat2, AT_FDCWD, path_.c_str(), AT_FDCWD, destination_.c_str(), RENAME_NOREPLACE) != 0) {
        ec = std::error_code(errno, std::generic_category());
      }
    } else
#endif
    {
      ec = std::error_code(link_error, std::generic_category());
    }
  }
  const auto replaced = !ec;
  const auto exists = !replace_existing && ec == std::errc::file_exists;
#endif

  if (exists) {
    static_cast<void>(discard());
    return false;
  }

  if (!replaced) {
    const auto destination = utf8(destination_);
    std::error_code remove_ec;
    std::filesystem::remove(path_, remove_ec);
    if (!remove_ec) {
      path_.clear();
      destination_.clear();
    }
#if defined(_WIN32)
    throw std::runtime_error("unable to replace " + destination +
                             " atomically (error " + std::to_string(error) +
                             "); original file left untouched");
#else
    throw std::runtime_error("unable to replace " + destination +
                             " atomically: " + ec.message() +
                             "; original file left untouched");
#endif
  }

  path_.clear();
  destination_.clear();
  return true;
}

void StagedFile::cancel() && {
  static_cast<void>(discard());
}

bool StagedFile::discard() noexcept {
  close();
  if (!path_.empty()) {
    std::error_code remove_ec;
    std::filesystem::remove(path_, remove_ec);
    if (remove_ec) return false;
    path_.clear();
  }
  destination_.clear();
  return true;
}

void StagedFile::close() noexcept {
#if !defined(_WIN32)
  if (fd_ >= 0) {
    ::close(fd_);
    fd_ = -1;
  }
#else
  if (handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE) {
    ::CloseHandle(static_cast<HANDLE>(handle_));
    handle_ = nullptr;
  }
#endif
}

void write_file_atomic(const std::filesystem::path& path,
                       const std::span<const std::byte> bytes) {
  if (!path.parent_path().empty()) {
    std::error_code ec;
    std::filesystem::create_directories(path.parent_path(), ec);
    if (ec) {
      throw std::runtime_error("unable to create output directory " +
                               utf8(path.parent_path()) + ": " + ec.message());
    }
  }

  auto staged = StagedFile::create(path);
  staged.write(bytes);
  staged.finish();
  try {
    if (!bytes.empty()) {
      staged.verify(bytes.size());
    }
  } catch (...) {
    // Abandoning the attempt must not leave .radicle-tmp litter.
    std::move(staged).cancel();
    throw;
  }
  std::move(staged).commit();
}

void write_rotating_backup(const std::filesystem::path& target,
                           const std::span<const std::byte> original,
                           const int keep) {
  if (keep < 1) throw std::runtime_error("backup count must be at least one");
  const auto slot = [&target](int index) {
    auto name = target;
    name += index == 0 ? std::string(".bak") : ".bak." + std::to_string(index);
    return name;
  };
  const auto fail = [](const char* what, const std::filesystem::path& at, const std::error_code& ec) {
    throw std::runtime_error(std::string(what) + " " + utf8(at) + ": " + ec.message());
  };
  const auto holds_original = [&original](const std::filesystem::path& file) {
    std::error_code check_ec;
    if (!std::filesystem::is_regular_file(file, check_ec) || check_ec) return false;
    if (std::filesystem::file_size(file, check_ec) != original.size() || check_ec) return false;
    std::ifstream in(file, std::ios::binary);
    if (!in) return false;
    std::vector<char> held(original.size());
    in.read(held.data(), static_cast<std::streamsize>(held.size()));
    if (static_cast<std::size_t>(in.gcount()) != held.size()) return false;
    return std::equal(held.begin(), held.end(), reinterpret_cast<const char*>(original.data()));
  };
  if (holds_original(slot(0))) return;
  auto staged = stage_bytes(slot(0), original);
  auto dropped = slot(keep - 1);
  dropped += ".dropped";
  std::vector<std::pair<std::filesystem::path, std::filesystem::path>> moved;
  const auto move_slot = [&](const std::filesystem::path& from, const std::filesystem::path& to) {
    std::error_code move_ec;
    std::filesystem::rename(from, to, move_ec);
    if (move_ec) fail("unable to rotate the backup", from, move_ec);
    moved.emplace_back(from, to);
  };
  try {
    std::error_code ec;
    for (int index = keep - 1; index >= 1; --index) {
      const auto from = slot(index - 1);
      const auto to = slot(index);
      const bool present = std::filesystem::exists(from, ec);
      if (ec) fail("unable to inspect the backup", from, ec);
      if (!present) continue;
      if (index == keep - 1) {
        const bool oldest = std::filesystem::exists(to, ec);
        if (ec) fail("unable to inspect the oldest backup", to, ec);
        if (oldest) {
          if (!std::filesystem::is_regular_file(to, ec) || ec) {
            throw std::runtime_error("unable to drop the oldest backup " + utf8(to));
          }
          move_slot(to, dropped);
        }
      }
      move_slot(from, to);
    }
    std::move(staged).commit();
  } catch (...) {
    std::move(staged).cancel();
    std::error_code undo_ec;
    for (auto it = moved.rbegin(); it != moved.rend(); ++it) std::filesystem::rename(it->second, it->first, undo_ec);
    throw;
  }
  std::error_code drop_ec;
  std::filesystem::remove(dropped, drop_ec);
}

void write_file_pair_dependency_first(
    const std::filesystem::path& dependency,
    const std::span<const std::byte> dependencyBytes,
    const std::filesystem::path& primary,
    const std::span<const std::byte> primaryBytes) {
  if (dependency.empty() || primary.empty()) {
    throw std::runtime_error("coordinated file destinations must not be empty");
  }

  std::error_code equivalent_ec;
  if (std::filesystem::equivalent(dependency, primary, equivalent_ec) &&
      !equivalent_ec) {
    throw std::runtime_error("dependency and primary destinations must be distinct");
  }

  // Take the rollback snapshot before creating any staged output. Requiring a
  // regular non-symlink dependency is intentional: the localization contract
  // only authorizes an already-resolved editable loose sidecar.
  const auto original_dependency = read_existing_regular_file(dependency);

  // Nothing has changed on disk until all three stages exist, are closed, and
  // match their expected sizes. Any staging/verification error therefore
  // leaves both destinations untouched and RAII removes every completed stage.
  auto dependency_stage = stage_bytes(dependency, dependencyBytes);
  auto primary_stage = stage_bytes(primary, primaryBytes);
  auto rollback_stage = stage_bytes(dependency, original_dependency);

  // Commit the dependency first. For the localized-CNAM use case the new
  // sidecar is a backward-compatible superset of what the old plugin can
  // reference, so a process crash here leaves a usable old-plugin/new-sidecar
  // pair rather than a plugin that points at a missing string ID.
  std::move(dependency_stage).commit();

  try {
    std::move(primary_stage).commit();
  } catch (const std::exception& primary_error) {
    try {
      std::move(rollback_stage).commit();
    } catch (const std::exception& rollback_error) {
      throw std::runtime_error(
          "primary commit failed after dependency commit, and dependency rollback also failed: " +
          std::string(primary_error.what()) + "; rollback: " + rollback_error.what());
    }
    throw std::runtime_error(
        "primary commit failed after dependency commit; dependency restored: " +
        std::string(primary_error.what()));
  }

  // Both destinations are now committed. The rollback copy is no longer
  // needed; cancel explicitly so successful transactions leave no temp file.
  std::move(rollback_stage).cancel();
}

namespace {

#ifdef FO4_TEST_HOOKS
ParentRelativeWriteHook parent_relative_write_hook = nullptr;
#endif

std::filesystem::path strip_trailing_separators(std::filesystem::path path) {
  while (!path.has_filename() && path.has_relative_path()) {
    auto parent = path.parent_path();
    if (parent == path) break;
    path = std::move(parent);
  }
  return path;
}

void validate_single_component(const std::filesystem::path& component, const char* kind) {
  const auto& native = component.native();
  if (native.empty()) {
    throw std::runtime_error(std::string("empty ") + kind + " component");
  }
#if defined(_WIN32)
  if (native == L"." || native == L".." ||
      native.find_first_of(L"\\/:") != std::wstring::npos ||
      native.size() > std::numeric_limits<USHORT>::max() / sizeof(wchar_t)) {
    throw std::runtime_error(std::string("invalid ") + kind + " component: " + utf8(component));
  }
#else
  if (native == "." || native == ".." ||
      native.find('/') != std::string::npos) {
    throw std::runtime_error(std::string("invalid ") + kind + " component: " + utf8(component));
  }
#endif
}

std::filesystem::path::string_type make_temp_leaf(const std::filesystem::path& leaf, int attempt) {
  static std::atomic<std::uint64_t> counter{0};
  const auto unique = static_cast<std::uint64_t>(
                          std::chrono::steady_clock::now().time_since_epoch().count()) ^
                      (counter.fetch_add(1, std::memory_order_relaxed) << 32u);
#if defined(_WIN32)
  return leaf.native() + L".radicle-tmp-" + std::to_wstring(unique) + L"-" + std::to_wstring(attempt);
#else
  return leaf.native() + ".radicle-tmp-" + std::to_string(unique) + "-" + std::to_string(attempt);
#endif
}

#if defined(_WIN32)
BY_HANDLE_FILE_INFORMATION verify_plain_directory_handle(HANDLE handle,
                                                         const std::filesystem::path& display,
                                                         std::optional<DWORD> expected_volume) {
  BY_HANDLE_FILE_INFORMATION info{};
  if (!::GetFileInformationByHandle(handle, &info) || ::GetFileType(handle) != FILE_TYPE_DISK) {
    throw std::runtime_error("Cannot inspect output directory: " + utf8(display));
  }
  if ((info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
    throw std::runtime_error("Output directory is a reparse point: " + utf8(display));
  }
  if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
    throw std::runtime_error("Output directory is not a real directory: " + utf8(display));
  }
  if (expected_volume && info.dwVolumeSerialNumber != *expected_volume) {
    throw std::runtime_error("Output directory crossed volume boundary: " + utf8(display));
  }
  return info;
}

NTSTATUS nt_open_relative(HANDLE parent,
                          const std::wstring& name,
                          ACCESS_MASK access,
                          ULONG file_attributes,
                          ULONG share_access,
                          ULONG disposition,
                          ULONG create_options,
                          HANDLE* out_handle) {
  UNICODE_STRING text{};
  text.Length = static_cast<USHORT>(name.size() * sizeof(wchar_t));
  text.MaximumLength = text.Length;
  text.Buffer = const_cast<wchar_t*>(name.data());
  OBJECT_ATTRIBUTES attributes{};
  attributes.Length = static_cast<ULONG>(sizeof(attributes));
  attributes.RootDirectory = parent;
  attributes.ObjectName = &text;
  attributes.Attributes = OBJ_CASE_INSENSITIVE;
  IO_STATUS_BLOCK status_block{};
  *out_handle = nullptr;
  return ::NtCreateFile(out_handle, access, &attributes, &status_block, nullptr,
                        file_attributes, share_access, disposition, create_options, nullptr, 0);
}
#endif

}

#ifdef FO4_TEST_HOOKS
void set_parent_relative_write_hook(ParentRelativeWriteHook hook) {
  parent_relative_write_hook = hook;
}
#endif

#if defined(_WIN32)
VerifiedDirectory::VerifiedDirectory(VerifiedDirectory&& other) noexcept
    : path_(std::move(other.path_)),
      handle_(std::exchange(other.handle_, nullptr)),
      volume_(std::exchange(other.volume_, 0)) {
  other.path_.clear();
}

VerifiedDirectory& VerifiedDirectory::operator=(VerifiedDirectory&& other) noexcept {
  if (this != &other) {
    close();
    path_ = std::move(other.path_);
    handle_ = std::exchange(other.handle_, nullptr);
    volume_ = std::exchange(other.volume_, 0);
    other.path_.clear();
  }
  return *this;
}
#else
VerifiedDirectory::VerifiedDirectory(VerifiedDirectory&& other) noexcept
    : path_(std::move(other.path_)),
      fd_(std::exchange(other.fd_, -1)) {
  other.path_.clear();
}

VerifiedDirectory& VerifiedDirectory::operator=(VerifiedDirectory&& other) noexcept {
  if (this != &other) {
    close();
    path_ = std::move(other.path_);
    fd_ = std::exchange(other.fd_, -1);
    other.path_.clear();
  }
  return *this;
}
#endif

VerifiedDirectory::~VerifiedDirectory() { close(); }

void VerifiedDirectory::close() noexcept {
#if defined(_WIN32)
  if (handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE) {
    ::CloseHandle(static_cast<HANDLE>(handle_));
    handle_ = nullptr;
  }
  volume_ = 0;
#else
  if (fd_ >= 0) {
    ::close(fd_);
    fd_ = -1;
  }
#endif
}

VerifiedDirectory VerifiedDirectory::open_or_create(const std::filesystem::path& root,
                                                    const std::filesystem::path& relative) {
  if (root.empty()) {
    throw std::runtime_error("output root path is empty");
  }
  if (!relative.empty() &&
      (relative.is_absolute() || relative.has_root_name() || relative.has_root_directory())) {
    throw std::runtime_error("output relative directory must be relative: " + utf8(relative));
  }

  const auto clean_root = strip_trailing_separators(root);
  std::error_code root_ec;
  const auto root_status = std::filesystem::symlink_status(clean_root, root_ec);
  if (root_ec == std::errc::no_such_file_or_directory) {
    root_ec.clear();
    std::filesystem::create_directories(clean_root, root_ec);
    if (root_ec) {
      throw std::runtime_error("Cannot create directory '" + utf8(clean_root) + "': " + root_ec.message());
    }
  } else if (root_ec) {
    throw std::runtime_error("Cannot inspect directory '" + utf8(clean_root) + "': " + root_ec.message());
  } else if (std::filesystem::is_symlink(root_status)) {
    throw std::runtime_error("Output directory is not a real directory: " + utf8(clean_root));
  }

  VerifiedDirectory current;
  current.path_ = clean_root;

#if defined(_WIN32)
  const HANDLE root_handle = ::CreateFileW(
      clean_root.c_str(),
      FILE_LIST_DIRECTORY | FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
      nullptr,
      OPEN_EXISTING,
      FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
      nullptr);
  if (root_handle == INVALID_HANDLE_VALUE) {
    throw std::runtime_error("Cannot open output directory '" + utf8(clean_root) +
                             "' (error " + std::to_string(::GetLastError()) + ")");
  }
  current.handle_ = root_handle;
  const auto root_info = verify_plain_directory_handle(root_handle, clean_root, std::nullopt);
  current.volume_ = root_info.dwVolumeSerialNumber;

  for (const auto& part : relative) {
    validate_single_component(part, "output directory");
    const auto next_path = current.path_ / part;
    HANDLE child_handle = nullptr;
    const NTSTATUS status = nt_open_relative(
        static_cast<HANDLE>(current.handle_),
        part.native(),
        SYNCHRONIZE | FILE_READ_ATTRIBUTES | FILE_LIST_DIRECTORY | FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY,
        FILE_ATTRIBUTE_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        FILE_OPEN_IF,
        FILE_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT | FILE_SYNCHRONOUS_IO_NONALERT,
        &child_handle);
    if (status < 0 || !child_handle || child_handle == INVALID_HANDLE_VALUE) {
      throw std::runtime_error("Cannot open output directory '" + utf8(next_path) +
                               "' (NTSTATUS " + std::to_string(static_cast<unsigned long>(status)) + ")");
    }
    VerifiedDirectory next;
    next.path_ = next_path;
    next.handle_ = child_handle;
    const auto child_info = verify_plain_directory_handle(child_handle, next_path, current.volume_);
    next.volume_ = child_info.dwVolumeSerialNumber;
    current = std::move(next);
  }
#else
  const int root_fd = ::open(clean_root.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
  if (root_fd < 0) {
    throw std::runtime_error("Output directory is not a real directory: " + utf8(clean_root) +
                             ": " + std::strerror(errno));
  }
  current.fd_ = root_fd;
  struct stat root_stat {};
  if (::fstat(root_fd, &root_stat) != 0 || !S_ISDIR(root_stat.st_mode)) {
    throw std::runtime_error("Output directory is not a real directory: " + utf8(clean_root));
  }

  for (const auto& part : relative) {
    validate_single_component(part, "output directory");
    const auto next_path = current.path_ / part;
    if (::mkdirat(current.fd_, part.c_str(), 0755) != 0 && errno != EEXIST) {
      throw std::runtime_error("Cannot create directory '" + utf8(next_path) + "': " + std::strerror(errno));
    }
    const int child_fd = ::openat(current.fd_, part.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC | O_NOFOLLOW);
    if (child_fd < 0) {
      throw std::runtime_error("Output directory is not a real directory: " + utf8(next_path) +
                               ": " + std::strerror(errno));
    }
    VerifiedDirectory next;
    next.path_ = next_path;
    next.fd_ = child_fd;
    struct stat child_stat {};
    if (::fstat(child_fd, &child_stat) != 0 || !S_ISDIR(child_stat.st_mode)) {
      throw std::runtime_error("Output directory is not a real directory: " + utf8(next_path));
    }
    current = std::move(next);
  }
#endif

  return current;
}

std::filesystem::path VerifiedDirectory::canonical_path() const {
#if defined(_WIN32)
  if (!handle_ || handle_ == INVALID_HANDLE_VALUE) {
    throw std::runtime_error("output directory handle is closed");
  }
  const auto handle = static_cast<HANDLE>(handle_);
  const auto length = ::GetFinalPathNameByHandleW(handle, nullptr, 0, FILE_NAME_NORMALIZED);
  std::wstring result(length, L'\0');
  const auto written = length ? ::GetFinalPathNameByHandleW(handle, result.data(), length, FILE_NAME_NORMALIZED) : 0;
  if (!written || written >= length) {
    throw std::runtime_error("Cannot resolve output directory: " + utf8(path_));
  }
  result.resize(written);
  return std::filesystem::path(std::move(result));
#else
  if (fd_ < 0) {
    throw std::runtime_error("output directory descriptor is closed");
  }
#if defined(__linux__)
  std::error_code proc_ec;
  const auto proc_path = std::filesystem::path("/proc/self/fd") / std::to_string(fd_);
  const auto proc_resolved = std::filesystem::read_symlink(proc_path, proc_ec);
  if (!proc_ec && !proc_resolved.empty()) {
    return proc_resolved;
  }
#elif defined(__APPLE__)
  char resolved_buf[PATH_MAX];
  if (::fcntl(fd_, F_GETPATH, resolved_buf) == 0 && resolved_buf[0] != '\0') {
    return std::filesystem::path(resolved_buf);
  }
#endif
  std::error_code ec;
  const auto resolved = std::filesystem::canonical(path_, ec);
  if (ec) {
    throw std::runtime_error("Cannot resolve output directory: " + utf8(path_) + ": " + ec.message());
  }
  return resolved;
#endif
}

#if !defined(_WIN32)
std::optional<std::pair<std::uint64_t, std::uint64_t>> VerifiedDirectory::file_identity(
    const std::filesystem::path& filename) const {
  if (fd_ < 0) {
    throw std::runtime_error("output directory descriptor is closed");
  }
  if (filename.empty() || filename.has_root_name() || filename.has_root_directory() ||
      !filename.parent_path().empty()) {
    throw std::runtime_error("invalid output filename: " + utf8(filename));
  }
  validate_single_component(filename, "output filename");
  struct stat status {};
  if (::fstatat(fd_, filename.c_str(), &status, AT_SYMLINK_NOFOLLOW) == 0) {
    return std::pair<std::uint64_t, std::uint64_t>{
        static_cast<std::uint64_t>(status.st_dev),
        static_cast<std::uint64_t>(status.st_ino)};
  }
  const int error = errno;
  if (error == ENOENT) return std::nullopt;
  throw std::runtime_error("Cannot inspect output '" + utf8(path_ / filename) + "': " +
                           std::error_code(error, std::generic_category()).message());
}
#endif

void VerifiedDirectory::write_file_atomic(const std::filesystem::path& filename,
                                          const std::span<const std::byte> bytes) const {
  if (filename.empty() || filename.has_root_name() || filename.has_root_directory() ||
      !filename.parent_path().empty()) {
    throw std::runtime_error("invalid output filename: " + utf8(filename));
  }
  validate_single_component(filename, "output filename");
  const auto display_target = path_ / filename;
#ifdef FO4_TEST_HOOKS
  if (parent_relative_write_hook) parent_relative_write_hook();
#endif

#if defined(_WIN32)
  if (!handle_ || handle_ == INVALID_HANDLE_VALUE) {
    throw std::runtime_error("output directory handle is closed");
  }
  const auto parent_handle = static_cast<HANDLE>(handle_);
  verify_plain_directory_handle(parent_handle, path_, volume_);

  HANDLE existing_handle = nullptr;
  const NTSTATUS probe_status = nt_open_relative(
      parent_handle,
      filename.native(),
      FILE_READ_ATTRIBUTES | SYNCHRONIZE,
      0,
      FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
      FILE_OPEN,
      FILE_OPEN_REPARSE_POINT | FILE_SYNCHRONOUS_IO_NONALERT,
      &existing_handle);
  if (probe_status >= 0 && existing_handle && existing_handle != INVALID_HANDLE_VALUE) {
    BY_HANDLE_FILE_INFORMATION existing_info{};
    const bool inspected = ::GetFileInformationByHandle(existing_handle, &existing_info) != 0;
    ::CloseHandle(existing_handle);
    if (!inspected) {
      throw std::runtime_error("Cannot inspect output '" + utf8(display_target) + "'");
    }
    if ((existing_info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
      throw std::runtime_error("Output is a reparse point: " + utf8(display_target));
    }
    if ((existing_info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) {
      throw std::runtime_error("Output is a directory: " + utf8(display_target));
    }
  } else if (probe_status != STATUS_OBJECT_NAME_NOT_FOUND) {
    throw std::runtime_error("Cannot inspect output '" + utf8(display_target) +
                             "' (NTSTATUS " + std::to_string(static_cast<unsigned long>(probe_status)) + ")");
  }

  HANDLE stage_handle = nullptr;
  for (int attempt = 0; attempt < 8; ++attempt) {
    const auto temp_leaf = make_temp_leaf(filename, attempt);
    const NTSTATUS create_status = nt_open_relative(
        parent_handle,
        temp_leaf,
        GENERIC_WRITE | DELETE | FILE_READ_ATTRIBUTES | SYNCHRONIZE,
        FILE_ATTRIBUTE_NORMAL,
        FILE_SHARE_READ,
        FILE_CREATE,
        FILE_NON_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT | FILE_SYNCHRONOUS_IO_NONALERT,
        &stage_handle);
    if (create_status >= 0 && stage_handle && stage_handle != INVALID_HANDLE_VALUE) {
      break;
    }
    stage_handle = nullptr;
    if (create_status != STATUS_OBJECT_NAME_COLLISION) {
      throw std::runtime_error("unable to create exclusive staging file for " + utf8(display_target) +
                               " (NTSTATUS " + std::to_string(static_cast<unsigned long>(create_status)) + ")");
    }
  }
  if (!stage_handle || stage_handle == INVALID_HANDLE_VALUE) {
    throw std::runtime_error("unable to create exclusive staging file for " + utf8(display_target));
  }

  struct StageGuard {
    HANDLE handle;
    bool committed{false};
    ~StageGuard() {
      if (handle && handle != INVALID_HANDLE_VALUE) {
        if (!committed) {
          FILE_DISPOSITION_INFO disp{};
          disp.DeleteFile = TRUE;
          static_cast<void>(::SetFileInformationByHandle(handle, FileDispositionInfo, &disp, sizeof(disp)));
        }
        ::CloseHandle(handle);
      }
    }
  } guard{stage_handle};

  const auto* data = reinterpret_cast<const char*>(bytes.data());
  std::size_t remaining = bytes.size();
  constexpr auto k_max_chunk = static_cast<std::size_t>(std::numeric_limits<DWORD>::max());
  while (remaining > 0) {
    const auto chunk = static_cast<DWORD>(remaining < k_max_chunk ? remaining : k_max_chunk);
    DWORD written = 0;
    if (!::WriteFile(stage_handle, data, chunk, &written, nullptr) || written == 0) {
      throw std::runtime_error("unable to write staged file for " + utf8(display_target) +
                               " (error " + std::to_string(::GetLastError()) + ")");
    }
    data += written;
    remaining -= written;
  }

  if (!::FlushFileBuffers(stage_handle)) {
    throw std::runtime_error("unable to flush staged file for " + utf8(display_target) +
                             " (error " + std::to_string(::GetLastError()) + ")");
  }

  LARGE_INTEGER staged_size{};
  if (!::GetFileSizeEx(stage_handle, &staged_size) || staged_size.QuadPart < 0 ||
      static_cast<std::uint64_t>(staged_size.QuadPart) != bytes.size()) {
    throw std::runtime_error("staged output size mismatch for " + utf8(display_target));
  }

  verify_plain_directory_handle(parent_handle, path_, volume_);

  const auto& leaf_w = filename.native();
  const std::size_t name_bytes = leaf_w.size() * sizeof(wchar_t);
  using NtSetInformationFileFn = NTSTATUS(NTAPI*)(HANDLE, PIO_STATUS_BLOCK, PVOID, ULONG, ULONG);
  const auto nt_set_information_file = reinterpret_cast<NtSetInformationFileFn>(reinterpret_cast<void*>(
      ::GetProcAddress(::GetModuleHandleW(L"ntdll.dll"), "NtSetInformationFile")));
  if (!nt_set_information_file) {
    throw std::runtime_error("NtSetInformationFile is unavailable for " + utf8(display_target));
  }
  const std::size_t total_size = sizeof(FILE_RENAME_INFO) + name_bytes;
  std::vector<std::uint64_t> rename_storage((total_size + sizeof(std::uint64_t) - 1) / sizeof(std::uint64_t), 0);
  auto* rename_info = reinterpret_cast<FILE_RENAME_INFO*>(rename_storage.data());
  rename_info->ReplaceIfExists = TRUE;
  rename_info->RootDirectory = parent_handle;
  rename_info->FileNameLength = static_cast<DWORD>(name_bytes);
  std::memcpy(rename_info->FileName, leaf_w.data(), name_bytes);

  IO_STATUS_BLOCK rename_iosb{};
  constexpr ULONG k_file_rename_information = 10;
  const NTSTATUS rename_status = nt_set_information_file(
      stage_handle, &rename_iosb, rename_info, static_cast<ULONG>(total_size), k_file_rename_information);
  if (rename_status < 0) {
    throw std::runtime_error("unable to replace " + utf8(display_target) +
                             " atomically (NTSTATUS " + std::to_string(static_cast<unsigned long>(rename_status)) +
                             "); original file left untouched");
  }
  guard.committed = true;
#else
  if (fd_ < 0) {
    throw std::runtime_error("output directory descriptor is closed");
  }
  std::optional<mode_t> existing_mode;
  struct stat existing_stat {};
  if (::fstatat(fd_, filename.c_str(), &existing_stat, AT_SYMLINK_NOFOLLOW) == 0) {
    if (S_ISLNK(existing_stat.st_mode)) {
      throw std::runtime_error("Output is a symlink: " + utf8(display_target));
    }
    if (S_ISDIR(existing_stat.st_mode)) {
      throw std::runtime_error("Output is a directory: " + utf8(display_target));
    }
    if (S_ISREG(existing_stat.st_mode)) {
      existing_mode = existing_stat.st_mode & 07777;
    }
  } else if (errno != ENOENT) {
    throw std::runtime_error("Cannot inspect output '" + utf8(display_target) + "': " + std::strerror(errno));
  }

  int stage_fd = -1;
  std::string temp_leaf;
  for (int attempt = 0; attempt < 8; ++attempt) {
    temp_leaf = make_temp_leaf(filename, attempt);
    stage_fd = ::openat(fd_, temp_leaf.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644);
    if (stage_fd >= 0) break;
    if (errno != EEXIST) {
      throw std::runtime_error("unable to create exclusive staging file for " + utf8(display_target) +
                               ": " + std::strerror(errno));
    }
  }
  if (stage_fd < 0) {
    throw std::runtime_error("unable to create exclusive staging file for " + utf8(display_target));
  }

  struct StageGuard {
    int dir_fd;
    int file_fd;
    const std::string& leaf;
    bool committed{false};
    ~StageGuard() {
      if (file_fd >= 0) ::close(file_fd);
      if (!committed) ::unlinkat(dir_fd, leaf.c_str(), 0);
    }
  } guard{fd_, stage_fd, temp_leaf};

  const auto* data = reinterpret_cast<const char*>(bytes.data());
  std::size_t remaining = bytes.size();
  while (remaining > 0) {
    const auto written = ::write(guard.file_fd, data, remaining);
    if (written < 0 && errno == EINTR) continue;
    if (written <= 0) {
      const int saved = written < 0 ? errno : EIO;
      throw std::runtime_error("unable to write staged file for " + utf8(display_target) +
                               ": " + std::strerror(saved));
    }
    data += written;
    remaining -= static_cast<std::size_t>(written);
  }

  if (::fsync(guard.file_fd) != 0) {
    throw std::runtime_error("unable to flush staged file for " + utf8(display_target) +
                             ": " + std::strerror(errno));
  }

  struct stat staged_stat {};
  if (::fstat(guard.file_fd, &staged_stat) != 0 || !S_ISREG(staged_stat.st_mode) ||
      staged_stat.st_size < 0 || static_cast<std::uintmax_t>(staged_stat.st_size) != bytes.size()) {
    throw std::runtime_error("staged output size mismatch for " + utf8(display_target));
  }

  if (existing_mode) {
    static_cast<void>(::fchmod(guard.file_fd, *existing_mode));
  }

  const int to_close = std::exchange(guard.file_fd, -1);
  if (::close(to_close) != 0) {
    throw std::runtime_error("unable to close staged file for " + utf8(display_target) +
                             ": " + std::strerror(errno));
  }

  if (::renameat(fd_, temp_leaf.c_str(), fd_, filename.c_str()) != 0) {
    throw std::runtime_error("unable to replace " + utf8(display_target) +
                             " atomically: " + std::strerror(errno) +
                             "; original file left untouched");
  }
  guard.committed = true;
#endif
}

void write_file_atomic_under_root(const std::filesystem::path& root,
                                  const std::filesystem::path& relative,
                                  const std::span<const std::byte> bytes) {
  if (relative.empty() || relative.is_absolute() || relative.has_root_name() || relative.has_root_directory()) {
    throw std::runtime_error("output relative path must be relative: " + utf8(relative));
  }
  const auto leaf = relative.filename();
  if (leaf.empty()) {
    throw std::runtime_error("output relative path has no filename: " + utf8(relative));
  }
  const auto dir = VerifiedDirectory::open_or_create(root, relative.parent_path());
  dir.write_file_atomic(leaf, bytes);
}

}  // namespace fo4::io
