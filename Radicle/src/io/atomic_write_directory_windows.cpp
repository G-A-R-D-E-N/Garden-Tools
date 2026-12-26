#if defined(_WIN32)

#include "atomic_write_detail.hpp"

#include "fo4/io/atomic_write.hpp"
#include "fo4/io/path_text.hpp"

#include <cstddef>
#include <cstring>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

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
#include <aclapi.h>
#undef WIN32_NO_STATUS
#include <ntstatus.h>
#include <winternl.h>

namespace fo4::io {
namespace {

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

struct NtOpen {
  ACCESS_MASK access;
  ULONG file_attributes;
  ULONG share_access;
  ULONG disposition;
  ULONG create_options;
};

NTSTATUS nt_open_relative(HANDLE parent, const std::wstring& name, const NtOpen& open, HANDLE* out_handle) {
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
  return ::NtCreateFile(out_handle, open.access, &attributes, &status_block, nullptr,
                        open.file_attributes, open.share_access, open.disposition, open.create_options, nullptr, 0);
}

struct ExistingDacl {
  PSECURITY_DESCRIPTOR descriptor{nullptr};
  PACL dacl{nullptr};
  bool exists{false};
  ~ExistingDacl() {
    if (descriptor) ::LocalFree(descriptor);
  }
  ExistingDacl() = default;
  ExistingDacl(const ExistingDacl&) = delete;
  ExistingDacl& operator=(const ExistingDacl&) = delete;
  ExistingDacl(ExistingDacl&& other) noexcept
      : descriptor(std::exchange(other.descriptor, nullptr)),
        dacl(std::exchange(other.dacl, nullptr)),
        exists(other.exists) {}
};

bool dacl_unsupported(const DWORD error) {
  return error == ERROR_INVALID_FUNCTION || error == ERROR_NOT_SUPPORTED;
}

ExistingDacl inspect_existing_output(HANDLE parent, const std::filesystem::path& filename,
                                     const std::filesystem::path& display_target, const bool capture_dacl) {
  ExistingDacl result;
  HANDLE existing_handle = nullptr;
  const ACCESS_MASK access = FILE_READ_ATTRIBUTES | SYNCHRONIZE | (capture_dacl ? READ_CONTROL : 0);
  const NTSTATUS probe_status = nt_open_relative(
      parent, filename.native(),
      {access, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_OPEN,
       FILE_OPEN_REPARSE_POINT | FILE_SYNCHRONOUS_IO_NONALERT},
      &existing_handle);
  if (probe_status >= 0 && existing_handle && existing_handle != INVALID_HANDLE_VALUE) {
    BY_HANDLE_FILE_INFORMATION existing_info{};
    const bool inspected = ::GetFileInformationByHandle(existing_handle, &existing_info) != 0;
    DWORD dacl_error = ERROR_SUCCESS;
    if (inspected && capture_dacl && (existing_info.dwFileAttributes & (FILE_ATTRIBUTE_REPARSE_POINT | FILE_ATTRIBUTE_DIRECTORY)) == 0) {
      dacl_error = ::GetSecurityInfo(existing_handle, SE_FILE_OBJECT, DACL_SECURITY_INFORMATION,
                                     nullptr, nullptr, &result.dacl, nullptr, &result.descriptor);
    }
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
    if (capture_dacl && dacl_error != ERROR_SUCCESS && !dacl_unsupported(dacl_error)) {
      throw std::runtime_error("unable to read destination DACL for " + utf8(display_target) +
                               " (error " + std::to_string(dacl_error) + ")");
    }
    result.exists = true;
    return result;
  }
  if (probe_status != STATUS_OBJECT_NAME_NOT_FOUND) {
    throw std::runtime_error("Cannot inspect output '" + utf8(display_target) +
                             "' (NTSTATUS " + std::to_string(static_cast<unsigned long>(probe_status)) + ")");
  }
  return result;
}

void apply_existing_dacl(HANDLE stage_handle, const ExistingDacl& existing,
                         const std::filesystem::path& display_target) {
  if (!existing.descriptor) return;
  SECURITY_DESCRIPTOR_CONTROL control = 0;
  DWORD revision = 0;
  if (!::GetSecurityDescriptorControl(existing.descriptor, &control, &revision)) {
    throw std::runtime_error("unable to inspect destination DACL for " + utf8(display_target) +
                             " (error " + std::to_string(::GetLastError()) + ")");
  }
  const SECURITY_INFORMATION info =
      DACL_SECURITY_INFORMATION |
      ((control & SE_DACL_PROTECTED) != 0 ? PROTECTED_DACL_SECURITY_INFORMATION
                                          : UNPROTECTED_DACL_SECURITY_INFORMATION);
  const DWORD error = ::SetSecurityInfo(stage_handle, SE_FILE_OBJECT, info, nullptr, nullptr, existing.dacl, nullptr);
  if (error != ERROR_SUCCESS && !dacl_unsupported(error)) {
    throw std::runtime_error("unable to preserve destination DACL for " + utf8(display_target) +
                             " (error " + std::to_string(error) + ")");
  }
}

struct StageFile {
  HANDLE handle{nullptr};
  bool committed{false};
  ~StageFile() {
    if (handle && handle != INVALID_HANDLE_VALUE) {
      if (!committed) {
        FILE_DISPOSITION_INFO disp{};
        disp.DeleteFile = TRUE;
        static_cast<void>(::SetFileInformationByHandle(handle, FileDispositionInfo, &disp, sizeof(disp)));
      }
      ::CloseHandle(handle);
    }
  }
};

HANDLE create_stage(HANDLE parent, const std::filesystem::path& filename, const std::filesystem::path& display_target) {
  for (int attempt = 0; attempt < 8; ++attempt) {
    const auto temp_leaf = detail::make_temp_leaf(filename, attempt);
    HANDLE stage_handle = nullptr;
    const NTSTATUS create_status = nt_open_relative(
        parent, temp_leaf,
        {GENERIC_WRITE | DELETE | FILE_READ_ATTRIBUTES | WRITE_DAC | SYNCHRONIZE, FILE_ATTRIBUTE_NORMAL, 0, FILE_CREATE,
         FILE_NON_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT | FILE_SYNCHRONOUS_IO_NONALERT},
        &stage_handle);
    if (create_status >= 0 && stage_handle && stage_handle != INVALID_HANDLE_VALUE) return stage_handle;
    if (create_status != STATUS_OBJECT_NAME_COLLISION) {
      throw std::runtime_error("unable to create exclusive staging file for " + utf8(display_target) +
                               " (NTSTATUS " + std::to_string(static_cast<unsigned long>(create_status)) + ")");
    }
  }
  throw std::runtime_error("unable to create exclusive staging file for " + utf8(display_target));
}

void fill_stage(HANDLE stage_handle, const std::span<const std::byte> bytes, const std::filesystem::path& display_target) {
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
}

bool rename_stage(HANDLE stage_handle, HANDLE parent, const std::filesystem::path& filename, const bool overwrite,
                  const std::filesystem::path& display_target) {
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
  rename_info->ReplaceIfExists = overwrite ? TRUE : FALSE;
  rename_info->RootDirectory = parent;
  rename_info->FileNameLength = static_cast<DWORD>(name_bytes);
  std::memcpy(rename_info->FileName, leaf_w.data(), name_bytes);

  IO_STATUS_BLOCK rename_iosb{};
  constexpr ULONG k_file_rename_information = 10;
  const NTSTATUS rename_status = nt_set_information_file(
      stage_handle, &rename_iosb, rename_info, static_cast<ULONG>(total_size), k_file_rename_information);
  if (rename_status == STATUS_OBJECT_NAME_COLLISION && !overwrite) return false;
  if (rename_status < 0) {
    throw std::runtime_error("unable to replace " + utf8(display_target) +
                             " atomically (NTSTATUS " + std::to_string(static_cast<unsigned long>(rename_status)) +
                             "); original file left untouched");
  }
  return true;
}

}  // namespace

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

void VerifiedDirectory::close() noexcept {
  if (handle_ != nullptr && handle_ != INVALID_HANDLE_VALUE) {
    ::CloseHandle(static_cast<HANDLE>(handle_));
    handle_ = nullptr;
  }
  volume_ = 0;
}

VerifiedDirectory VerifiedDirectory::open_or_create(const std::filesystem::path& root,
                                                    const std::filesystem::path& relative) {
  const auto clean_root = detail::prepare_output_root(root, relative);
  VerifiedDirectory current;
  current.path_ = clean_root;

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
    detail::validate_single_component(part, "output directory");
    const auto next_path = current.path_ / part;
    HANDLE child_handle = nullptr;
    const NTSTATUS status = nt_open_relative(
        static_cast<HANDLE>(current.handle_),
        part.native(),
        {SYNCHRONIZE | FILE_READ_ATTRIBUTES | FILE_LIST_DIRECTORY | FILE_ADD_FILE | FILE_ADD_SUBDIRECTORY,
         FILE_ATTRIBUTE_DIRECTORY, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, FILE_OPEN_IF,
         FILE_DIRECTORY_FILE | FILE_OPEN_REPARSE_POINT | FILE_SYNCHRONOUS_IO_NONALERT},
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

  return current;
}

std::filesystem::path VerifiedDirectory::canonical_path() const {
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
}

bool VerifiedDirectory::write_file_atomic(const std::filesystem::path& filename,
                                          const std::span<const std::byte> bytes,
                                          const bool overwrite) const {
  const auto display_target = detail::begin_parent_write(path_, filename);
  if (!handle_ || handle_ == INVALID_HANDLE_VALUE) {
    throw std::runtime_error("output directory handle is closed");
  }
  const auto parent_handle = static_cast<HANDLE>(handle_);
  verify_plain_directory_handle(parent_handle, path_, volume_);
  const auto existing = inspect_existing_output(parent_handle, filename, display_target, overwrite);
  if (existing.exists && !overwrite) return false;

  StageFile stage{create_stage(parent_handle, filename, display_target)};
  apply_existing_dacl(stage.handle, existing, display_target);
  fill_stage(stage.handle, bytes, display_target);
  verify_plain_directory_handle(parent_handle, path_, volume_);
  stage.committed = rename_stage(stage.handle, parent_handle, filename, overwrite, display_target);
  return stage.committed;
}

}  // namespace fo4::io

#endif
