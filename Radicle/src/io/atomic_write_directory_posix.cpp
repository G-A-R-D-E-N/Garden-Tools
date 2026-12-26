#if !defined(_WIN32)

#include "atomic_write_detail.hpp"

#include "fo4/io/atomic_write.hpp"
#include "fo4/io/path_text.hpp"

#include <cerrno>
#include <climits>
#include <cstddef>
#include <cstring>
#include <optional>
#include <stdexcept>
#include <string>
#include <system_error>
#include <utility>

#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#if defined(__linux__)
  #include <linux/fs.h>
  #include <sys/syscall.h>
#endif

namespace fo4::io {
namespace {

std::optional<mode_t> existing_output_mode(const int dir_fd, const std::filesystem::path& filename,
                                           const std::filesystem::path& display_target) {
  struct stat existing_stat {};
  if (::fstatat(dir_fd, filename.c_str(), &existing_stat, AT_SYMLINK_NOFOLLOW) != 0) {
    if (errno == ENOENT) return std::nullopt;
    throw std::runtime_error("Cannot inspect output '" + utf8(display_target) + "': " + std::strerror(errno));
  }
  if (S_ISLNK(existing_stat.st_mode)) {
    throw std::runtime_error("Output is a symlink: " + utf8(display_target));
  }
  if (S_ISDIR(existing_stat.st_mode)) {
    throw std::runtime_error("Output is a directory: " + utf8(display_target));
  }
  if (!S_ISREG(existing_stat.st_mode)) return std::nullopt;
  return existing_stat.st_mode & 07777;
}

struct StageFile {
  int dir_fd;
  int file_fd{-1};
  std::string leaf{};
  bool committed{false};
  ~StageFile() {
    if (file_fd >= 0) ::close(file_fd);
    if (!committed && !leaf.empty()) ::unlinkat(dir_fd, leaf.c_str(), 0);
  }
};

void create_stage(StageFile& stage, const std::filesystem::path& filename, const std::filesystem::path& display_target,
                  const bool restrictive) {
  const mode_t create_mode = restrictive ? mode_t{0600} : mode_t{0644};
  for (int attempt = 0; attempt < 8; ++attempt) {
    auto leaf = detail::make_temp_leaf(filename, attempt);
    stage.file_fd = ::openat(stage.dir_fd, leaf.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, create_mode);
    if (stage.file_fd >= 0) {
      stage.leaf = std::move(leaf);
      return;
    }
    if (errno != EEXIST) {
      throw std::runtime_error("unable to create exclusive staging file for " + utf8(display_target) +
                               ": " + std::strerror(errno));
    }
  }
  throw std::runtime_error("unable to create exclusive staging file for " + utf8(display_target));
}

void fill_stage(StageFile& stage, const std::span<const std::byte> bytes, const std::optional<mode_t> mode,
                const std::filesystem::path& display_target) {
  const auto* data = reinterpret_cast<const char*>(bytes.data());
  std::size_t remaining = bytes.size();
  while (remaining > 0) {
    const auto written = ::write(stage.file_fd, data, remaining);
    if (written < 0 && errno == EINTR) continue;
    if (written <= 0) {
      const int saved = written < 0 ? errno : EIO;
      throw std::runtime_error("unable to write staged file for " + utf8(display_target) +
                               ": " + std::strerror(saved));
    }
    data += written;
    remaining -= static_cast<std::size_t>(written);
  }

  // Invariant: keep overwrite stages at 0600 while writing, then restore the destination mode before fsync and publish.
  if (mode && ::fchmod(stage.file_fd, *mode) != 0) {
    throw std::runtime_error("unable to set mode for staged file for " + utf8(display_target) +
                             ": " + std::strerror(errno));
  }

  if (::fsync(stage.file_fd) != 0) {
    throw std::runtime_error("unable to flush staged file for " + utf8(display_target) +
                             ": " + std::strerror(errno));
  }

  struct stat staged_stat {};
  if (::fstat(stage.file_fd, &staged_stat) != 0 || !S_ISREG(staged_stat.st_mode) ||
      staged_stat.st_size < 0 || static_cast<std::uintmax_t>(staged_stat.st_size) != bytes.size()) {
    throw std::runtime_error("staged output size mismatch for " + utf8(display_target));
  }

  const int to_close = std::exchange(stage.file_fd, -1);
  if (::close(to_close) != 0) {
    throw std::runtime_error("unable to close staged file for " + utf8(display_target) +
                             ": " + std::strerror(errno));
  }
}

// Invariant: without overwrite an existing destination is never replaced, also where the filesystem has no hard links.
bool publish_new(StageFile& stage, const std::filesystem::path& filename, const std::filesystem::path& display_target) {
#if defined(__linux__) && defined(SYS_renameat2) && defined(RENAME_NOREPLACE)
  if (::syscall(SYS_renameat2, stage.dir_fd, stage.leaf.c_str(), stage.dir_fd, filename.c_str(), RENAME_NOREPLACE) == 0) {
    stage.committed = true;
    return true;
  }
  const int rename_error = errno;
  if (rename_error == EEXIST) return false;
  if (rename_error != EINVAL && rename_error != ENOSYS && rename_error != ENOTSUP && rename_error != EOPNOTSUPP) {
    throw std::runtime_error("unable to publish " + utf8(display_target) + ": " + std::strerror(rename_error));
  }
#endif
  if (::linkat(stage.dir_fd, stage.leaf.c_str(), stage.dir_fd, filename.c_str(), 0) == 0) {
    stage.committed = true;
    if (::unlinkat(stage.dir_fd, stage.leaf.c_str(), 0) != 0 && errno != ENOENT) {
      throw std::runtime_error("published " + utf8(display_target) + " but unable to remove staging alias " +
                               stage.leaf + ": " + std::strerror(errno));
    }
    return true;
  }
  const int error = errno;
  if (error == EEXIST) return false;
  throw std::runtime_error("unable to publish " + utf8(display_target) + ": " + std::strerror(error));
}

}  // namespace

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

void VerifiedDirectory::close() noexcept {
  if (fd_ >= 0) {
    ::close(fd_);
    fd_ = -1;
  }
}

VerifiedDirectory VerifiedDirectory::open_or_create(const std::filesystem::path& root,
                                                    const std::filesystem::path& relative) {
  const auto clean_root = detail::prepare_output_root(root, relative);
  VerifiedDirectory current;
  current.path_ = clean_root;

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
    detail::validate_single_component(part, "output directory");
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

  return current;
}

std::filesystem::path VerifiedDirectory::canonical_path() const {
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
}

std::optional<std::pair<std::uint64_t, std::uint64_t>> VerifiedDirectory::file_identity(
    const std::filesystem::path& filename) const {
  if (fd_ < 0) {
    throw std::runtime_error("output directory descriptor is closed");
  }
  detail::require_output_filename(filename);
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

bool VerifiedDirectory::write_file_atomic(const std::filesystem::path& filename,
                                          const std::span<const std::byte> bytes,
                                          const bool overwrite) const {
  const auto display_target = detail::begin_parent_write(path_, filename);
  if (fd_ < 0) {
    throw std::runtime_error("output directory descriptor is closed");
  }
  const auto existing_mode = existing_output_mode(fd_, filename, display_target);
  if (existing_mode && !overwrite) return false;

  StageFile stage{fd_};
  create_stage(stage, filename, display_target, existing_mode.has_value());
  fill_stage(stage, bytes, existing_mode, display_target);
  if (!overwrite) return publish_new(stage, filename, display_target);
  if (::renameat(fd_, stage.leaf.c_str(), fd_, filename.c_str()) != 0) {
    throw std::runtime_error("unable to replace " + utf8(display_target) +
                             " atomically: " + std::strerror(errno) +
                             "; original file left untouched");
  }
  stage.committed = true;
  return true;
}

}  // namespace fo4::io

#endif
