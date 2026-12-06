#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4ide::plugin::script_lookup {

inline constexpr std::size_t kPexLimit = 64u * 1024u * 1024u;

struct VanillaPex {
  std::string archive;
  std::vector<std::uint8_t> bytes;
  bool archiveActive{true};
};

std::optional<std::string> canonicalScriptName(std::string_view raw);
std::string readBoundedFile(const std::filesystem::path& path, std::size_t limit);
std::vector<std::uint8_t> toBytes(std::string_view raw);
std::optional<VanillaPex> findVanillaPex(const std::filesystem::path& dataDirectory,
                                         const std::vector<std::string>& pluginNames,
                                         const std::string& canonical,
                                         bool allowInactiveArchive,
                                         std::vector<std::string>& notes);
std::optional<std::vector<std::uint8_t>> compiledScriptBytes(const std::filesystem::path& dataDirectory,
                                                             const std::vector<std::string>& pluginNames,
                                                             const std::string& name,
                                                             std::vector<std::string>& notes);

}  // namespace fo4ide::plugin::script_lookup
