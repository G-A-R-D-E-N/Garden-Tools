#include "ba2_extract_paths.hpp"

#include "fo4/io/atomic_write.hpp"
#include "fo4/io/file_io.hpp"
#include "fo4/io/path_alias.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/text/encoding.hpp"

#include <cstddef>
#include <filesystem>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace fo4::archive::detail {
namespace {

bool is_link_status(const std::filesystem::file_status& status) {
#ifdef _MSVC_STL_VERSION
  return std::filesystem::is_symlink(status) || status.type() == std::filesystem::file_type::junction;
#else
  return std::filesystem::is_symlink(status);
#endif
}

std::string ascii_lower(std::string_view value) {
  std::string out(value);
  for (auto& ch : out) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  }
  return out;
}

bool is_reserved_windows_device(std::string_view base) {
  if (base == "con" || base == "prn" || base == "aux" || base == "nul" ||
      base == "conin$" || base == "conout$") {
    return true;
  }
  if (base.starts_with("com") || base.starts_with("lpt")) {
    const auto suffix = base.substr(3);
    if (suffix.size() == 1 && suffix[0] >= '1' && suffix[0] <= '9') return true;
    if (suffix == "\xC2\xB9" || suffix == "\xC2\xB2" || suffix == "\xC2\xB3") return true;
  }
  return false;
}

bool invalid_windows_component(std::string_view component) {
  if (component.empty() || component == "." || component == "..") return true;
  if (component.size() > 255) return true;
  if (component.back() == ' ' || component.back() == '.') return true;
  for (const unsigned char ch : component) {
    if (ch < 0x20 || std::string_view{"<>:\"|?*"}.find(static_cast<char>(ch)) != std::string_view::npos) {
      return true;
    }
  }
  auto base = ascii_lower(component);
  if (const auto dot = base.find('.'); dot != std::string::npos) base.resize(dot);
  return is_reserved_windows_device(base);
}

constexpr std::size_t k_staging_suffix_reserve = 35;
constexpr std::size_t k_max_staged_file_name = 255 - k_staging_suffix_reserve;

std::filesystem::path safe_relative_path(std::string_view inner_path) {
  if (inner_path.empty()) throw std::invalid_argument("archive entry path is empty");
  std::string normalized;
  normalized.reserve(inner_path.size());
  for (const char ch : inner_path) normalized.push_back(ch == '\\' ? '/' : ch);
  if (normalized.front() == '/' || normalized.find(':') != std::string::npos) {
    throw std::invalid_argument("unsafe absolute archive entry path: " + std::string(inner_path));
  }

  std::filesystem::path relative;
  std::size_t begin = 0;
  while (begin <= normalized.size()) {
    const auto end = normalized.find('/', begin);
    const auto length = end == std::string::npos ? normalized.size() - begin : end - begin;
    const std::string_view component(normalized.data() + begin, length);
    if (invalid_windows_component(component)) {
      throw std::invalid_argument("unsafe archive entry path component: " + std::string(component));
    }
    if (end == std::string::npos && component.size() > k_max_staged_file_name) {
      throw std::invalid_argument("archive entry file name is too long to stage: " + std::string(component) +
                                  " (limit " + std::to_string(k_max_staged_file_name) +
                                  " bytes, the staging suffix takes up to " +
                                  std::to_string(k_staging_suffix_reserve) + " of the 255 a name may have)");
    }
    relative /= std::filesystem::path(std::u8string(component.begin(), component.end()));
    if (end == std::string::npos) break;
    begin = end + 1;
  }
  return relative;
}

void reject_symlink_path(const std::filesystem::path& path) {
  auto current = path.root_path();
  for (const auto& component : path.relative_path()) {
    current /= component;
    std::error_code ec;
    const auto status = std::filesystem::symlink_status(current, ec);
    if (ec || !std::filesystem::exists(status)) continue;
    if (is_link_status(status)) {
      throw std::invalid_argument("refusing extraction through symbolic link or junction: " +
                                  io::utf8(current) + " (pass the resolved target path)");
    }
  }
}

}  // namespace

std::string extract_path_key(const std::filesystem::path& path) {
  return text::fold(io::utf8(path));
}

void require_writable_destination(const std::filesystem::path& destination,
                                  const std::filesystem::path& archive_path,
                                  bool overwrite) {
  if (io::same_file(destination, archive_path)) {
    throw std::invalid_argument("refusing to extract over the source archive: " + io::utf8(archive_path));
  }
  std::error_code ec;
  if (!overwrite && std::filesystem::exists(std::filesystem::symlink_status(destination, ec))) {
    throw std::invalid_argument("refusing to replace an existing file: " + io::utf8(destination) +
                                " (set overwrite to replace it)");
  }
}

std::filesystem::path extract_destination_for(const std::filesystem::path& root,
                                              std::string_view inner_path) {
  if (root.empty()) throw std::invalid_argument("output directory is empty");
  const auto absolute_root = std::filesystem::absolute(root).lexically_normal();
  reject_symlink_path(absolute_root);
  const auto relative = safe_relative_path(inner_path);
  const auto destination = (absolute_root / relative).lexically_normal();
  reject_symlink_path(destination.parent_path());
  return destination;
}

void reject_file_directory_conflicts(const std::filesystem::path& root,
                                     const std::vector<std::filesystem::path>& destinations) {
  const auto absolute_root = std::filesystem::absolute(root).lexically_normal();
  const auto root_key = extract_path_key(absolute_root);
  std::error_code ec;
  if (const auto status = std::filesystem::symlink_status(absolute_root, ec);
      !ec && std::filesystem::exists(status) && !std::filesystem::is_directory(status)) {
    throw std::invalid_argument("output directory is an existing file: " + io::utf8(absolute_root));
  }
  std::set<std::string> files;
  for (const auto& destination : destinations) files.insert(extract_path_key(destination));
  io::DirectoryNameCache listings;
  for (const auto& destination : destinations) {
    if (const auto alias = io::find_aliased_component(absolute_root, destination, listings)) {
      throw std::invalid_argument("output path '" + io::utf8(*alias) +
                                  "' resolves to an existing filesystem object under another name "
                                  "(for example, a Windows 8.3 short-name alias); extraction was refused instead of replacing it");
    }
    const auto destination_status = std::filesystem::symlink_status(destination, ec);
    if (!ec && std::filesystem::is_directory(destination_status)) {
      throw std::invalid_argument("archive entry needs a file but a directory exists: " + io::utf8(destination));
    }
    if (!ec && is_link_status(destination_status)) {
      throw std::invalid_argument("refusing to replace non-regular output path: " + io::utf8(destination));
    }
    for (auto ancestor = destination.parent_path(); !ancestor.empty(); ancestor = ancestor.parent_path()) {
      const auto key = extract_path_key(ancestor);
      if (key == root_key || key.size() <= root_key.size()) break;
      if (files.contains(key)) {
        throw std::invalid_argument("archive entry is both a file and a parent directory: " + io::utf8(ancestor));
      }
      const auto status = std::filesystem::symlink_status(ancestor, ec);
      if (!ec && std::filesystem::exists(status) && !std::filesystem::is_directory(status)) {
        throw std::invalid_argument("existing file where the archive needs a directory: " + io::utf8(ancestor));
      }
    }
  }
}

void write_extracted_atomically(const std::filesystem::path& destination,
                                std::span<const std::byte> bytes,
                                bool overwrite) {
  if (destination.empty()) throw std::invalid_argument("output path is empty");
  const auto parent = destination.parent_path();
  if (!parent.empty()) {
    reject_symlink_path(std::filesystem::absolute(parent).lexically_normal());
    std::filesystem::create_directories(parent);
    reject_symlink_path(std::filesystem::absolute(parent).lexically_normal());
  }
  {
    std::error_code status_error;
    const auto existing_status = std::filesystem::symlink_status(destination, status_error);
    if (!status_error && std::filesystem::exists(existing_status) &&
        (is_link_status(existing_status) || std::filesystem::is_directory(existing_status))) {
      throw std::invalid_argument("refusing to replace non-regular output path: " + io::utf8(destination));
    }
  }

  auto staged = io::StagedFile::create(destination);
  staged.write(bytes);
  staged.finish();
  try {
    staged.verify(bytes.size());
  } catch (...) {
    std::move(staged).cancel();
    throw;
  }
  if (overwrite) {
    std::move(staged).commit();
  } else if (!std::move(staged).commit_if_absent()) {
    throw std::invalid_argument("output file already exists: " + io::utf8(destination));
  }
}

}  // namespace fo4::archive::detail
