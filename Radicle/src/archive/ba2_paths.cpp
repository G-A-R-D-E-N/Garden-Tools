#include "fo4/archive/ba2_reader.hpp"

#include "fo4/io/path_text.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace fo4::archive {
namespace {

std::string lower_ascii(std::string_view value) {
  std::string out(value);
  std::ranges::transform(out, out.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return out;
}

}  // namespace

std::string sanitize_relative_archive_path(std::string_view raw) {
  std::string out;
  out.reserve(raw.size());
  for (const char ch : raw) {
    out.push_back(ch == '/' ? '\\' : ch);
  }
  while (!out.empty() && out.front() == '\\') out.erase(out.begin());
  while (!out.empty() && out.back() == '\\') out.pop_back();
  bool escapes = false;
  for (std::size_t start = 0; start <= out.size();) {
    const auto end = out.find('\\', start);
    const auto part = std::string_view(out).substr(start, end == std::string::npos ? end : end - start);
    if (part == "..") escapes = true;
    if (end == std::string::npos) break;
    start = end + 1;
  }
  if (out.empty() || escapes || out.find(':') != std::string::npos) {
    throw std::invalid_argument("invalid relative mod asset path: " + std::string(raw));
  }
  return out;
}

bool is_plain_file_name(std::string_view name) {
  if (name.empty() || name.back() == '.' || name.back() == ' ' ||
      name.find_first_of("/\\:*?\"<>|") != std::string_view::npos ||
      std::ranges::any_of(name, [](unsigned char c) { return c < 0x20; })) {
    return false;
  }
  auto stem = lower_ascii(name.substr(0, name.find('.')));
  while (!stem.empty() && stem.back() == ' ') stem.pop_back();
  const bool numbered_device = stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) &&
                               stem[3] >= '1' && stem[3] <= '9';
  return !numbered_device && stem != "con" && stem != "prn" && stem != "aux" && stem != "nul";
}

bool is_dds_archive_path(std::string_view path) {
  return lower_ascii(path).ends_with(".dds");
}

std::vector<std::filesystem::path> plugin_scope_texture_roots(const std::filesystem::path& plugin_path) {
  std::error_code ec;
  if (!std::filesystem::is_regular_file(plugin_path, ec)) {
    throw std::invalid_argument("plugin_path is not an existing file: " + io::utf8(plugin_path));
  }
  const auto folder = plugin_path.parent_path();
  if (!std::filesystem::exists(folder / "Fallout4.esm", ec)) return {folder};
  const auto stem = lower_ascii(io::utf8(plugin_path.stem()));
  std::vector<std::filesystem::path> own;
  for (std::filesystem::directory_iterator it(folder, ec);
       !ec && it != std::filesystem::directory_iterator();
       it.increment(ec)) {
    std::error_code entry_ec;
    if (!it->is_regular_file(entry_ec)) continue;
    const auto& file = it->path();
    const auto name = lower_ascii(io::utf8(file.stem()));
    if (lower_ascii(io::utf8(file.extension())) == ".ba2" &&
        (name == stem || name.starts_with(stem + " - "))) {
      own.push_back(file);
    }
  }
  return own;
}

}  // namespace fo4::archive
