#include "text_export_format.hpp"

#include "fo4/plugin/writer.hpp"

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <exception>
#include <limits>
#include <system_error>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace fo4::text_export {
bool is_link_or_reparse_point(const std::filesystem::path& path) {
  const auto normalized = strip_trailing_separators(path);
  if (std::filesystem::is_symlink(std::filesystem::symlink_status(normalized))) return true;
#ifdef _WIN32
  const auto attributes = GetFileAttributesW(normalized.c_str());
  if (attributes == INVALID_FILE_ATTRIBUTES) throw std::runtime_error("cannot inspect export entry: " + io::utf8(path));
  return (attributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
#else
  return false;
#endif
}

namespace {

bool is_fo4txt_export(const std::filesystem::path& dir, const TextLayout& layout) {
  const auto header = dir / std::string(layout.header_file);
  if (!std::filesystem::is_regular_file(header)) return false;
  try {
    const auto document = parse_document(read_file_text(header), header);
    return document.is_object() && document.contains("format") && document.at("format").is_string() &&
           document.at("format").get<std::string>() == layout.marker;
  } catch (const std::exception&) {
    return false;
  }
}

void validate_replace_target(const std::filesystem::path& target,
                             const std::string& filename,
                             const TextLayout& layout) {
  if (!std::filesystem::exists(target)) return;
  if (is_link_or_reparse_point(target)) {
    throw std::runtime_error("export target is a link or reparse point: " + io::utf8(target));
  }
  if (!std::filesystem::is_directory(target)) {
    throw std::runtime_error("export target exists and is not a folder: " + io::utf8(target));
  }
  if (std::filesystem::is_empty(target)) return;
  if (!is_fo4txt_export(target, layout)) {
    throw std::runtime_error("export target exists, is not empty and is not an " + std::string(layout.name) +
                             " export: " + io::utf8(target));
  }
  for (const auto& entry : std::filesystem::recursive_directory_iterator(target)) {
    if (is_link_or_reparse_point(entry.path())) {
      throw std::runtime_error("export target contains a link or reparse point: " + io::utf8(entry.path()));
    }
  }
  try {
    if (import_plugin_text(target).key.filename() != filename) {
      throw std::runtime_error("export target is an export of another plugin: " + io::utf8(target));
    }
  } catch (const std::exception& error) {
    throw std::runtime_error("export target cannot be safely replaced: " + std::string(error.what()));
  }
  for (const auto& entry : std::filesystem::directory_iterator(target)) {
    const auto name = io::utf8(entry.path().filename());
    if (name == layout.header_file && entry.is_regular_file()) continue;
    if (!entry.is_directory() || !text_export::is_group_folder_name(name)) {
      throw std::runtime_error("export target holds an entry this export does not own: " +
                               io::utf8(entry.path()));
    }
    for (const auto& child : std::filesystem::directory_iterator(entry.path())) {
      if (!child.is_regular_file() || io::utf8(child.path().extension()) != layout.record_extension) {
        throw std::runtime_error("export target folder holds a file this export does not own: " +
                                 io::utf8(child.path()));
      }
    }
  }
}

std::filesystem::path unique_sibling_dir(const std::filesystem::path& parent_dir,
                                         const std::string& prefix) {
  for (std::size_t attempt = 0; attempt < 10000; ++attempt) {
    const auto candidate = parent_dir / io::from_utf8(prefix + std::to_string(attempt));
    std::error_code ec;
    if (!std::filesystem::exists(candidate, ec) && !ec) return candidate;
  }
  throw std::runtime_error("cannot allocate sibling staging folder for fo4txt export");
}

#ifdef _WIN32

struct UniqueHandle {
  HANDLE value = INVALID_HANDLE_VALUE;
  ~UniqueHandle() { static_cast<void>(close()); }
  UniqueHandle() = default;
  explicit UniqueHandle(HANDLE h) : value(h) {}
  UniqueHandle(const UniqueHandle&) = delete;
  UniqueHandle& operator=(const UniqueHandle&) = delete;
  UniqueHandle(UniqueHandle&& other) noexcept : value(other.value) { other.value = INVALID_HANDLE_VALUE; }
  UniqueHandle& operator=(UniqueHandle&& other) noexcept {
    if (this != &other) {
      static_cast<void>(close());
      value = other.value;
      other.value = INVALID_HANDLE_VALUE;
    }
    return *this;
  }
  bool close() {
    if (value != INVALID_HANDLE_VALUE) {
      const BOOL ok = ::CloseHandle(value);
      value = INVALID_HANDLE_VALUE;
      return ok != FALSE;
    }
    return true;
  }
};

BY_HANDLE_FILE_INFORMATION inspect_real_dir(HANDLE handle, const std::filesystem::path& path) {
  BY_HANDLE_FILE_INFORMATION info{};
  if (!::GetFileInformationByHandle(handle, &info) || (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
      (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
    throw std::runtime_error("fo4txt staging directory is not a real directory: " + io::utf8(path));
  }
  return info;
}

std::filesystem::path final_path_of(HANDLE handle, const std::filesystem::path& fallback) {
  const DWORD needed = ::GetFinalPathNameByHandleW(handle, nullptr, 0, FILE_NAME_NORMALIZED);
  if (needed == 0) return fallback;
  std::wstring buffer(needed, L'\0');
  const DWORD written = ::GetFinalPathNameByHandleW(handle, buffer.data(), needed, FILE_NAME_NORMALIZED);
  if (written == 0 || written >= needed) return fallback;
  buffer.resize(written);
  return std::filesystem::path(buffer);
}

void write_all_windows(HANDLE file, const std::string& text, const std::filesystem::path& path) {
  const char* ptr = text.data();
  std::size_t remaining = text.size();
  while (remaining > 0) {
    const DWORD chunk = static_cast<DWORD>(std::min<std::size_t>(remaining, 1u << 24));
    DWORD written = 0;
    if (!::WriteFile(file, ptr, chunk, &written, nullptr) || written == 0) {
      throw std::runtime_error("cannot write fo4txt staging file: " + io::utf8(path));
    }
    ptr += written;
    remaining -= written;
  }
}

struct WindowsDirEntry {
  std::wstring name;
  bool is_dir = false;
};

void mark_handle_for_delete(HANDLE handle) {
  FILE_DISPOSITION_INFO disp{TRUE};
  static_cast<void>(::SetFileInformationByHandle(handle, FileDispositionInfo, &disp, sizeof(disp)));
}

std::vector<WindowsDirEntry> list_dir_entries_windows(HANDLE dir_handle) {
  std::vector<WindowsDirEntry> entries;
  std::vector<unsigned long long> buffer(1024);
  bool first = true;
  while (true) {
    const auto info_class = first ? FileFullDirectoryRestartInfo : FileFullDirectoryInfo;
    first = false;
    if (!::GetFileInformationByHandleEx(dir_handle, info_class, buffer.data(),
                                        static_cast<DWORD>(buffer.size() * sizeof(unsigned long long)))) {
      break;
    }
    const auto* base = reinterpret_cast<const char*>(buffer.data());
    std::size_t offset = 0;
    while (true) {
      const auto* entry = reinterpret_cast<const FILE_FULL_DIR_INFO*>(base + offset);
      const std::wstring_view name(entry->FileName, entry->FileNameLength / sizeof(wchar_t));
      if (name != L"." && name != L"..") {
        const bool is_dir = (entry->FileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 &&
                            (entry->FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0;
        entries.push_back({std::wstring(name), is_dir});
      }
      if (entry->NextEntryOffset == 0) break;
      offset += entry->NextEntryOffset;
    }
  }
  return entries;
}

void remove_dir_contents_windows(HANDLE dir_handle) {
  const DWORD needed = ::GetFinalPathNameByHandleW(dir_handle, nullptr, 0, FILE_NAME_NORMALIZED);
  if (needed == 0) return;
  std::wstring dir_path_buf(needed, L'\0');
  const DWORD written = ::GetFinalPathNameByHandleW(dir_handle, dir_path_buf.data(), needed, FILE_NAME_NORMALIZED);
  if (written == 0 || written >= needed) return;
  dir_path_buf.resize(written);
  const std::filesystem::path dir_path(dir_path_buf);

  for (const auto& entry : list_dir_entries_windows(dir_handle)) {
    const auto child_path = dir_path / entry.name;
    DWORD access = FILE_READ_ATTRIBUTES | DELETE | SYNCHRONIZE;
    if (entry.is_dir) access |= FILE_LIST_DIRECTORY | FILE_TRAVERSE;
    UniqueHandle child(::CreateFileW(child_path.c_str(), access, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr,
                                     OPEN_EXISTING, FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT,
                                     nullptr));
    if (child.value == INVALID_HANDLE_VALUE) continue;
    BY_HANDLE_FILE_INFORMATION info{};
    if (entry.is_dir && ::GetFileInformationByHandle(child.value, &info) &&
        (info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0 &&
        (info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) == 0) {
      remove_dir_contents_windows(child.value);
    }
    mark_handle_for_delete(child.value);
  }
}

class StagingDir {
public:
  StagingDir(const std::filesystem::path& parent_dir, const std::string& prefix) {
    for (std::size_t attempt = 0; attempt < 10000; ++attempt) {
      const auto candidate = parent_dir / io::from_utf8(prefix + std::to_string(attempt));
      if (!::CreateDirectoryW(candidate.c_str(), nullptr)) {
        const DWORD err = ::GetLastError();
        if (err == ERROR_ALREADY_EXISTS) continue;
        throw std::runtime_error("cannot create sibling staging folder for fo4txt export");
      }
      UniqueHandle h(::CreateFileW(candidate.c_str(), FILE_LIST_DIRECTORY | FILE_TRAVERSE | DELETE | SYNCHRONIZE,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                   FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
      if (h.value == INVALID_HANDLE_VALUE) {
        std::error_code ec;
        std::filesystem::remove(candidate, ec);
        throw std::runtime_error("cannot anchor fo4txt staging folder: " + io::utf8(candidate));
      }
      info_ = inspect_real_dir(h.value, candidate);
      path_ = candidate;
      anchored_path_ = final_path_of(h.value, candidate);
      handle_.value = h.value;
      h.value = INVALID_HANDLE_VALUE;
      return;
    }
    throw std::runtime_error("cannot allocate sibling staging folder for fo4txt export");
  }

  void write_file(const PendingFile& file) const {
    const auto parts = split_relative_parts(file.relative);
    auto current = anchored_path_;
    std::vector<UniqueHandle> held_dirs;
    held_dirs.reserve(parts.size() > 1 ? parts.size() - 1 : 0);
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
      current /= io::from_utf8(parts[i]);
      if (!::CreateDirectoryW(current.c_str(), nullptr) && ::GetLastError() != ERROR_ALREADY_EXISTS) {
        throw std::runtime_error("cannot create fo4txt staging subfolder: " + io::utf8(current));
      }
      UniqueHandle sub(::CreateFileW(current.c_str(), FILE_LIST_DIRECTORY | FILE_TRAVERSE | SYNCHRONIZE,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                     FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
      if (sub.value == INVALID_HANDLE_VALUE) {
        throw std::runtime_error("cannot verify fo4txt staging subfolder: " + io::utf8(current));
      }
      static_cast<void>(inspect_real_dir(sub.value, current));
      current = final_path_of(sub.value, current);
      held_dirs.push_back(std::move(sub));
    }
    const auto leaf = current / io::from_utf8(parts.back());
    UniqueHandle out(::CreateFileW(leaf.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW,
                                   FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (out.value == INVALID_HANDLE_VALUE) {
      throw std::runtime_error("cannot create fo4txt staging file: " + io::utf8(leaf));
    }
    write_all_windows(out.value, file.text, leaf);
    if (!out.close()) {
      throw std::runtime_error("cannot close fo4txt staging file: " + io::utf8(leaf));
    }
  }

  void promote_to(const std::filesystem::path& target) {
    verify_unsubstituted();
    const auto dest = std::filesystem::absolute(target).wstring();
    const std::size_t bytes = sizeof(FILE_RENAME_INFO) + dest.size() * sizeof(wchar_t);
    std::vector<char> storage(bytes, 0);
    auto* rename_info = reinterpret_cast<FILE_RENAME_INFO*>(storage.data());
    rename_info->ReplaceIfExists = FALSE;
    rename_info->RootDirectory = nullptr;
    rename_info->FileNameLength = static_cast<DWORD>(dest.size() * sizeof(wchar_t));
    std::memcpy(rename_info->FileName, dest.data(), dest.size() * sizeof(wchar_t));
    if (!::SetFileInformationByHandle(handle_.value, FileRenameInfo, rename_info, static_cast<DWORD>(bytes))) {
      throw std::runtime_error("cannot promote fo4txt staging folder to " + io::utf8(target));
    }
    handle_.close();
    promoted_ = true;
  }

  const std::filesystem::path& path() const noexcept { return path_; }

  void cleanup() {
    if (promoted_ || handle_.value == INVALID_HANDLE_VALUE) return;
    if (is_same_dir()) {
      remove_dir_contents_windows(handle_.value);
      mark_handle_for_delete(handle_.value);
    }
    static_cast<void>(handle_.close());
  }

  bool sibling_exists(const std::string& name) const {
    std::error_code ec;
    return std::filesystem::exists(path_.parent_path() / io::from_utf8(name), ec);
  }

  void rename_sibling(const std::string& from_name, const std::string& to_name, std::error_code& ec) const {
    std::filesystem::rename(path_.parent_path() / io::from_utf8(from_name),
                            path_.parent_path() / io::from_utf8(to_name), ec);
  }

private:
  bool is_same_dir() const {
    UniqueHandle probe(::CreateFileW(path_.c_str(), FILE_READ_ATTRIBUTES,
                                     FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, nullptr, OPEN_EXISTING,
                                     FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (probe.value == INVALID_HANDLE_VALUE) return false;
    BY_HANDLE_FILE_INFORMATION cur{};
    if (!::GetFileInformationByHandle(probe.value, &cur)) return false;
    if ((cur.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0 ||
        (cur.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
      return false;
    }
    return cur.dwVolumeSerialNumber == info_.dwVolumeSerialNumber && cur.nFileIndexHigh == info_.nFileIndexHigh &&
           cur.nFileIndexLow == info_.nFileIndexLow;
  }

  void verify_unsubstituted() const {
    if (!is_same_dir()) {
      throw std::runtime_error("fo4txt staging directory was replaced before promotion: " + io::utf8(path_));
    }
  }

  UniqueHandle handle_;
  std::filesystem::path path_;
  std::filesystem::path anchored_path_;
  BY_HANDLE_FILE_INFORMATION info_{};
  bool promoted_ = false;
};

#else

struct UniqueFd {
  int fd = -1;
  ~UniqueFd() { static_cast<void>(close()); }
  UniqueFd() = default;
  explicit UniqueFd(int v) : fd(v) {}
  UniqueFd(const UniqueFd&) = delete;
  UniqueFd& operator=(const UniqueFd&) = delete;
  int close() {
    if (fd >= 0) {
      const int rc = ::close(fd);
      fd = -1;
      return rc;
    }
    return 0;
  }
};

void remove_dir_contents_at(int dir_fd) {
  std::vector<std::string> names;
  {
    const int dup_fd = ::dup(dir_fd);
    if (dup_fd < 0) return;
    DIR* dir = ::fdopendir(dup_fd);
    if (dir == nullptr) {
      ::close(dup_fd);
      return;
    }
    ::rewinddir(dir);
    while (const struct dirent* entry = ::readdir(dir)) {
      const std::string_view name(entry->d_name);
      if (name != "." && name != "..") names.emplace_back(name);
    }
    ::closedir(dir);
  }
  for (const auto& name : names) {
    struct stat st{};
    if (::fstatat(dir_fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) continue;
    if (S_ISDIR(st.st_mode)) {
      UniqueFd child(::openat(dir_fd, name.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
      if (child.fd >= 0) {
        remove_dir_contents_at(child.fd);
        static_cast<void>(child.close());
      }
      ::unlinkat(dir_fd, name.c_str(), AT_REMOVEDIR);
    } else {
      ::unlinkat(dir_fd, name.c_str(), 0);
    }
  }
}

void write_all_posix(int fd, const std::string& text, const std::string& relative) {
  const char* ptr = text.data();
  std::size_t remaining = text.size();
  while (remaining > 0) {
    const ssize_t written = ::write(fd, ptr, remaining);
    if (written < 0) {
      if (errno == EINTR) continue;
      throw std::runtime_error("cannot write fo4txt staging file: " + relative);
    }
    ptr += written;
    remaining -= static_cast<std::size_t>(written);
  }
}

class StagingDir {
public:
  StagingDir(const std::filesystem::path& parent_dir, const std::string& prefix) : parent_path_(parent_dir) {
    parent_fd_.fd = ::open(parent_dir.c_str(), O_RDONLY | O_DIRECTORY | O_CLOEXEC);
    if (parent_fd_.fd < 0) {
      throw std::runtime_error("cannot open export parent folder: " + io::utf8(parent_dir));
    }
    for (std::size_t attempt = 0; attempt < 10000; ++attempt) {
      const auto candidate = prefix + std::to_string(attempt);
      if (::mkdirat(parent_fd_.fd, candidate.c_str(), 0700) != 0) {
        if (errno == EEXIST) continue;
        throw std::runtime_error("cannot create sibling staging folder for fo4txt export: " +
                                 std::string(std::strerror(errno)));
      }
      UniqueFd dir(::openat(parent_fd_.fd, candidate.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
      if (dir.fd < 0) {
        throw std::runtime_error("cannot anchor fo4txt staging folder: " + candidate);
      }
      struct stat st{};
      if (::fstat(dir.fd, &st) != 0 || !S_ISDIR(st.st_mode)) {
        throw std::runtime_error("fo4txt staging folder is not a real directory: " + candidate);
      }
      name_ = candidate;
      dev_ = st.st_dev;
      ino_ = st.st_ino;
      dir_fd_.fd = dir.fd;
      dir.fd = -1;
      return;
    }
    throw std::runtime_error("cannot allocate sibling staging folder for fo4txt export");
  }

  void write_file(const PendingFile& file) const {
    const auto parts = split_relative_parts(file.relative);
    UniqueFd owned_cur;
    int cur = dir_fd_.fd;
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
      if (::mkdirat(cur, parts[i].c_str(), 0700) != 0 && errno != EEXIST) {
        throw std::runtime_error("cannot create fo4txt staging subfolder: " + file.relative);
      }
      UniqueFd next(::openat(cur, parts[i].c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
      if (next.fd < 0) {
        throw std::runtime_error("cannot open fo4txt staging subfolder without following links: " + file.relative);
      }
      static_cast<void>(owned_cur.close());
      owned_cur.fd = next.fd;
      next.fd = -1;
      cur = owned_cur.fd;
    }
    UniqueFd out(::openat(cur, parts.back().c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW | O_CLOEXEC, 0644));
    if (out.fd < 0) {
      throw std::runtime_error("cannot create fo4txt staging file: " + file.relative);
    }
    write_all_posix(out.fd, file.text, file.relative);
    if (out.close() != 0) {
      throw std::runtime_error("cannot close fo4txt staging file: " + file.relative + ": " +
                               std::string(std::strerror(errno)));
    }
  }

  void promote_to(const std::filesystem::path& target) {
    verify_unsubstituted();
    const auto target_name = io::utf8(target.filename());
    if (target_name.empty() || target_name == "." || target_name == ".." ||
        target_name.find('/') != std::string::npos || target_name.find('\\') != std::string::npos) {
      throw std::invalid_argument("fo4txt: invalid export target name: " + io::utf8(target));
    }
    if (::renameat(parent_fd_.fd, name_.c_str(), parent_fd_.fd, target_name.c_str()) != 0) {
      throw std::runtime_error("cannot promote fo4txt staging folder to " + io::utf8(target) + ": " +
                               std::string(std::strerror(errno)));
    }
    promoted_ = true;
  }

  std::filesystem::path path() const { return parent_path_ / io::from_utf8(name_); }

  bool sibling_exists(const std::string& name) const {
    struct stat st{};
    return ::fstatat(parent_fd_.fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0;
  }

  void rename_sibling(const std::string& from_name, const std::string& to_name, std::error_code& ec) const {
    if (::renameat(parent_fd_.fd, from_name.c_str(), parent_fd_.fd, to_name.c_str()) != 0) {
      ec.assign(errno, std::generic_category());
    } else {
      ec.clear();
    }
  }

  void cleanup() {
    if (promoted_) return;
    if (dir_fd_.fd >= 0 && is_same_dir()) {
      remove_dir_contents_at(dir_fd_.fd);
      static_cast<void>(dir_fd_.close());
      ::unlinkat(parent_fd_.fd, name_.c_str(), AT_REMOVEDIR);
    }
  }

private:
  bool is_same_dir() const {
    struct stat st{};
    return ::fstatat(parent_fd_.fd, name_.c_str(), &st, AT_SYMLINK_NOFOLLOW) == 0 && S_ISDIR(st.st_mode) &&
           st.st_dev == dev_ && st.st_ino == ino_;
  }

  void verify_unsubstituted() const {
    if (!is_same_dir()) {
      throw std::runtime_error("fo4txt staging directory was replaced before promotion: " + name_);
    }
  }

  std::filesystem::path parent_path_;
  std::string name_;
  UniqueFd parent_fd_;
  UniqueFd dir_fd_;
  dev_t dev_{};
  ino_t ino_{};
  bool promoted_ = false;
};

#endif

void restore_previous_export(const StagingDir& staging,
                             const std::filesystem::path& backup,
                             const std::filesystem::path& target,
                             const std::string& cause) {
  std::error_code ec;
  staging.rename_sibling(io::utf8(backup.filename()), io::utf8(target.filename()), ec);
  if (ec) {
    throw std::runtime_error(cause + "; the export target could not be restored (" + ec.message() +
                             "), the previous export is kept at " + io::utf8(backup));
  }
}

std::string sibling_prefix(const std::string& filename, const TextLayout& layout, const char* kind) {
  return "." + filename + "." + std::string(layout.name) + "." + kind + ".";
}

void recover_stranded_export(const std::filesystem::path& parent_dir,
                             const std::filesystem::path& target,
                             const std::string& filename,
                             const TextLayout& layout) {
  if (std::filesystem::exists(target)) return;
  const auto prefix = sibling_prefix(filename, layout, "old");
  for (const auto& entry : std::filesystem::directory_iterator(parent_dir)) {
    if (!entry.is_directory() || !io::utf8(entry.path().filename()).starts_with(prefix)) continue;
    try {
      validate_replace_target(entry.path(), filename, layout);
    } catch (const std::exception&) {
      continue;
    }
    std::filesystem::rename(entry.path(), target);
    return;
  }
}

void swap_in(const std::filesystem::path& parent_dir,
             StagingDir& staging,
             const std::filesystem::path& target,
             const std::string& filename,
             const TextLayout& layout) {
  const auto target_name = io::utf8(target.filename());
  if (!staging.sibling_exists(target_name)) {
    staging.promote_to(target);
    return;
  }
  const auto backup = unique_sibling_dir(parent_dir, sibling_prefix(filename, layout, "old"));
  std::error_code rename_ec;
  staging.rename_sibling(target_name, io::utf8(backup.filename()), rename_ec);
  if (rename_ec) {
    throw std::runtime_error("cannot move previous fo4txt export aside: " + rename_ec.message());
  }
  try {
    validate_replace_target(backup, filename, layout);
    staging.promote_to(target);
  } catch (const std::exception& error) {
    restore_previous_export(staging, backup, target, error.what());
    throw;
  }
  std::error_code cleanup_ec;
  std::filesystem::remove_all(backup, cleanup_ec);
}

void (*g_staging_after_reserve_hook)(const std::filesystem::path&) = nullptr;

}

void set_staging_after_reserve_hook_for_test(void (*hook)(const std::filesystem::path&)) {
  g_staging_after_reserve_hook = hook;
}

void publish_export(const std::filesystem::path& parent_dir,
                    const std::filesystem::path& target,
                    const std::string& filename,
                    const std::vector<PendingFile>& files,
                    const TextLayout& layout) {
  validate_replace_target(target, filename, layout);
  std::filesystem::create_directories(parent_dir);
  recover_stranded_export(parent_dir, target, filename, layout);
  StagingDir staging(parent_dir, sibling_prefix(filename, layout, "tmp"));
  try {
    if (g_staging_after_reserve_hook != nullptr) g_staging_after_reserve_hook(staging.path());
    for (const auto& file : files) staging.write_file(file);
    swap_in(parent_dir, staging, target, filename, layout);
  } catch (...) {
    staging.cleanup();
    throw;
  }
}

}
