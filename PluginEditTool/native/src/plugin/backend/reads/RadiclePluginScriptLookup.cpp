#include "RadiclePluginScriptLookup.hpp"
#include "../../common/RadiclePluginSupport.hpp"

#include <fo4/archive/assets.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

namespace fo4ide::plugin::script_lookup {
namespace {

namespace fs = std::filesystem;

constexpr std::string_view kMiscArchive = "Fallout4 - Misc.ba2";
constexpr std::size_t kMaxNameLength = 64;
constexpr std::size_t kMaxNameSegments = 6;
constexpr std::size_t kMaxQualifiedNameLength = 256;

bool sameName(std::string_view a, std::string_view b) {
  return support::asciiLower(a) == support::asciiLower(b);
}

bool identifierName(std::string_view name) {
  if (name.empty() || name.size() > kMaxNameLength) {
    return false;
  }
  const auto first = static_cast<unsigned char>(name.front());
  if (std::isalpha(first) == 0 && first != '_') {
    return false;
  }
  return std::all_of(name.begin(), name.end(), [](char ch) {
    const auto c = static_cast<unsigned char>(ch);
    return std::isalnum(c) != 0 || c == '_';
  });
}

bool reservedWindowsName(std::string_view part) {
  const auto stem = support::asciiLower(part.substr(0, part.find('.')));
  if (stem == "con" || stem == "prn" || stem == "aux" || stem == "nul") {
    return true;
  }
  return stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) && stem[3] >= '1' && stem[3] <= '9';
}

std::string archiveEntryFor(const std::string& canonical) {
  auto path = "scripts/" + support::asciiLower(canonical) + ".pex";
  std::replace(path.begin(), path.end(), ':', '/');
  return path;
}

bool holdsNoScripts(std::string_view archiveName) {
  const auto lower = support::asciiLower(archiveName);
  constexpr std::array<std::string_view, 8> kNonScriptKinds{" - textures",  " - meshes",    " - sounds",
                                                            " - voices",    " - materials", " - shaders",
                                                            " - interface", " - animations"};
  return std::any_of(kNonScriptKinds.begin(), kNonScriptKinds.end(),
                     [&](std::string_view kind) { return lower.find(kind) != std::string::npos; });
}

std::vector<fs::path> activeScriptArchives(const fs::path& dataDirectory,
                                           const std::vector<std::string>& pluginNames) {
  std::vector<std::string> names{"Fallout4.esm"};
  for (const auto& plugin : pluginNames) {
    if (!sameName(plugin, "Fallout4.esm")) {
      names.push_back(plugin);
    }
  }
  std::vector<fs::path> archives;
  for (const auto& path : fo4::archive::archive_load_order(dataDirectory, {}, names)) {
    if (!holdsNoScripts(path.filename().string())) {
      archives.push_back(path);
    }
  }
  return archives;
}

std::vector<fs::path> inactiveScriptArchives(const fs::path& dataDirectory, const std::vector<fs::path>& active) {
  std::vector<fs::path> archives;
  std::error_code ec;
  for (const auto& entry : fs::directory_iterator(dataDirectory, ec)) {
    if (!entry.is_regular_file(ec)) {
      continue;
    }
    if (support::asciiLower(entry.path().extension().string()) != ".ba2" ||
        holdsNoScripts(entry.path().filename().string())) {
      continue;
    }
    const bool known = std::any_of(active.begin(), active.end(), [&](const fs::path& path) {
      return sameName(path.filename().string(), entry.path().filename().string());
    });
    if (!known) {
      archives.push_back(entry.path());
    }
  }
  std::sort(archives.begin(), archives.end(), [](const fs::path& a, const fs::path& b) {
    return support::asciiLower(a.filename().string()) < support::asciiLower(b.filename().string());
  });
  return archives;
}

std::vector<std::uint8_t> toBytes(std::vector<std::byte> raw) {
  std::vector<std::uint8_t> out(raw.size());
  std::transform(raw.begin(), raw.end(), out.begin(), [](std::byte b) { return static_cast<std::uint8_t>(b); });
  return out;
}

}  // namespace

std::optional<std::string> canonicalScriptName(std::string_view raw) {
  if (raw.empty() || raw.size() > kMaxQualifiedNameLength) {
    return std::nullopt;
  }
  std::string canonical;
  std::size_t segments = 0;
  std::size_t start = 0;
  for (;;) {
    const auto at = raw.find_first_of(":/\\", start);
    const auto part = raw.substr(start, at == std::string_view::npos ? std::string_view::npos : at - start);
    if (!identifierName(part) || reservedWindowsName(part) || ++segments > kMaxNameSegments) {
      return std::nullopt;
    }
    if (segments > 1) {
      canonical += ':';
    }
    canonical += part;
    if (at == std::string_view::npos) {
      return canonical;
    }
    start = at + 1;
  }
}

std::vector<std::uint8_t> toBytes(std::string_view raw) {
  std::vector<std::uint8_t> out;
  out.reserve(raw.size());
  for (const char ch : raw) {
    out.push_back(static_cast<std::uint8_t>(static_cast<unsigned char>(ch)));
  }
  return out;
}

std::string readBoundedFile(const fs::path& path, std::size_t limit) {
  std::error_code ec;
  const auto size = fs::file_size(path, ec);
  if (ec || size > limit) {
    throw std::runtime_error("file exceeds its read limit: " + path.string());
  }
  std::ifstream in(path, std::ios::binary);
  if (!in) {
    throw std::runtime_error("cannot read " + path.string());
  }
  std::string contents(static_cast<std::size_t>(size), '\0');
  if (size && !in.read(contents.data(), static_cast<std::streamsize>(size))) {
    throw std::runtime_error("cannot read " + path.string());
  }
  return contents;
}

std::optional<VanillaPex> findVanillaPex(const fs::path& dataDirectory,
                                         const std::vector<std::string>& pluginNames,
                                         const std::string& canonical,
                                         bool allowInactiveArchive,
                                         std::vector<std::string>& notes) {
  const auto wanted = archiveEntryFor(canonical);
  const auto active = activeScriptArchives(dataDirectory, pluginNames);
  const auto inactive = inactiveScriptArchives(dataDirectory, active);

  std::vector<fs::path> readable;
  std::size_t inactiveReadable = 0;
  for (const auto* group : {&inactive, &active}) {
    for (const auto& path : *group) {
      try {
        fo4::archive::Ba2Reader::open(path);
        readable.push_back(path);
        if (group == &inactive) {
          ++inactiveReadable;
        }
      } catch (const std::exception& error) {
        if (sameName(path.filename().string(), kMiscArchive)) {
          throw;
        }
        notes.push_back("skipped unreadable archive " + path.filename().string() + ": " + error.what());
      }
    }
  }

  const auto assets = fo4::archive::AssetResolver::open(dataDirectory, readable);
  const auto location = assets.locate(wanted);
  if (!location) {
    return std::nullopt;
  }
  if (location->origin == fo4::archive::AssetOrigin::loose) {
    return VanillaPex{"loose", toBytes(readBoundedFile(location->loose_path, kPexLimit))};
  }
  bool inactiveSource = false;
  if (location->archive < inactiveReadable) {
    std::vector<std::string> holders;
    for (std::size_t i = 0; i < inactiveReadable; ++i) {
      if (assets.archives()[i].find(wanted)) {
        holders.push_back(assets.archives()[i].path().filename().string());
      }
    }
    if (holders.size() > 1) {
      throw std::runtime_error("script " + canonical + " is in several archives whose plugins are not active (" +
                               support::joinNames(holders) + "); load the owning plugin or pass an import directory");
    }
    if (!allowInactiveArchive) {
      throw std::runtime_error("script " + canonical + " is only in " + support::joinNames(holders) +
                               ", whose plugin is not active; load the owning plugin or pass an import directory");
    }
    inactiveSource = true;
  }
  const auto& reader = assets.archives().at(location->archive);
  if (reader.entries().at(location->entry).unpacked_size() > kPexLimit) {
    throw std::runtime_error("archive entry exceeds its read limit: " + wanted);
  }
  return VanillaPex{reader.path().filename().string(), toBytes(assets.read(*location)), !inactiveSource};
}

std::optional<std::vector<std::uint8_t>> compiledScriptBytes(const fs::path& dataDirectory,
                                                             const std::vector<std::string>& pluginNames,
                                                             const std::string& name,
                                                             std::vector<std::string>& notes) {
  const auto canonical = canonicalScriptName(name);
  if (!canonical || dataDirectory.empty()) {
    return std::nullopt;
  }
  auto found = findVanillaPex(dataDirectory, pluginNames, *canonical, true, notes);
  if (!found) {
    return std::nullopt;
  }
  return std::move(found->bytes);
}

}  // namespace fo4ide::plugin::script_lookup
