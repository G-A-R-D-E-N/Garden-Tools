#include "fo4/archive/asset_category.hpp"

#include <array>
#include <string>

namespace fo4::archive {
namespace {

struct ExtensionCategory {
  std::string_view extension;
  std::string_view category;
};

constexpr std::array k_extension_categories = {
    ExtensionCategory{"nif", "nif"},      ExtensionCategory{"tri", "nif"},
    ExtensionCategory{"swf", "swf"},      ExtensionCategory{"dds", "textures"},
    ExtensionCategory{"png", "textures"}, ExtensionCategory{"tga", "textures"},
    ExtensionCategory{"bgsm", "materials"}, ExtensionCategory{"bgem", "materials"},
    ExtensionCategory{"wav", "audio"},    ExtensionCategory{"xwm", "audio"},
    ExtensionCategory{"fuz", "audio"},    ExtensionCategory{"lip", "audio"},
    ExtensionCategory{"mp3", "audio"},    ExtensionCategory{"ogg", "audio"},
    ExtensionCategory{"hkx", "hkx"},      ExtensionCategory{"psc", "scripts"},
    ExtensionCategory{"pex", "scripts"},  ExtensionCategory{"ba2", "ba2"},
};

constexpr std::array<std::string_view, 10> k_categories = {"nif", "swf", "textures", "materials", "audio",
                                                           "hkx", "scripts", "ba2", "fomod", "other"};

std::string folded_path(std::string_view value) {
  std::string out(value);
  for (auto& ch : out) {
    if (ch == '\\') ch = '/';
    else if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  }
  return out;
}

}  // namespace

std::string_view classify_asset_path(std::string_view relative_path) {
  const auto path = folded_path(relative_path);
  if (path.starts_with("fomod/") || path.find("/fomod/") != std::string::npos) return "fomod";
  const auto name_start = path.rfind('/') == std::string::npos ? 0 : path.rfind('/') + 1;
  const auto dot = path.rfind('.');
  if (dot == std::string::npos || dot <= name_start) return "other";
  const std::string_view extension(path.data() + dot + 1, path.size() - dot - 1);
  for (const auto& row : k_extension_categories) {
    if (row.extension == extension) return row.category;
  }
  return "other";
}

std::span<const std::string_view> asset_categories() { return k_categories; }

}  // namespace fo4::archive
