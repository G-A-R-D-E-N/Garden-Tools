#include "atomic_write_detail.hpp"

#include "fo4/io/atomic_write.hpp"
#include "fo4/io/path_text.hpp"

#include <atomic>
#include <chrono>
#include <cstdint>
#include <limits>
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
#endif

namespace fo4::io {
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

}  // namespace

#ifdef FO4_TEST_HOOKS
void set_parent_relative_write_hook(ParentRelativeWriteHook hook) {
  parent_relative_write_hook = hook;
}
#endif

namespace detail {

void validate_single_component(const std::filesystem::path& component, const char* kind) {
  const auto& native = component.native();
  if (native.empty()) {
    throw std::runtime_error(std::string("empty ") + kind + " component");
  }
#if defined(_WIN32)
  if (native == L"." || native == L".." ||
      native.find_first_of(L"\\/:") != std::wstring::npos ||
      native.find(L'\0') != std::wstring::npos ||
      native.size() > std::numeric_limits<USHORT>::max() / sizeof(wchar_t)) {
    throw std::runtime_error(std::string("invalid ") + kind + " component: " + utf8(component));
  }
#else
  if (native == "." || native == ".." ||
      native.find('/') != std::string::npos ||
      native.find('\0') != std::string::npos) {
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

std::filesystem::path prepare_output_root(const std::filesystem::path& root, const std::filesystem::path& relative) {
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

  return clean_root;
}

void require_output_filename(const std::filesystem::path& filename) {
  if (filename.empty() || filename.has_root_name() || filename.has_root_directory() ||
      !filename.parent_path().empty()) {
    throw std::runtime_error("invalid output filename: " + utf8(filename));
  }
  validate_single_component(filename, "output filename");
}

std::filesystem::path begin_parent_write(const std::filesystem::path& directory, const std::filesystem::path& filename) {
  require_output_filename(filename);
#ifdef FO4_TEST_HOOKS
  if (parent_relative_write_hook) parent_relative_write_hook();
#endif
  return directory / filename;
}

}  // namespace detail

VerifiedDirectory::~VerifiedDirectory() { close(); }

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
