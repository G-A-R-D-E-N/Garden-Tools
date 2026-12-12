#pragma once

#include "fo4/archive/ba2_reader.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::archive {

enum class TextureSeverity : std::uint8_t {
  info,
  warning,
  error,
};

std::string_view texture_severity_name(TextureSeverity severity) noexcept;

struct TextureFinding {
  std::string code;
  TextureSeverity severity{TextureSeverity::warning};
  std::string archive;
  std::string path;
  std::string message;
};

struct TextureScanOptions {
  // Must be a pixel size: a texture whose larger side exceeds it is reported; 0 turns the check off.
  std::uint32_t large_dimension{4096};
  // Invariant: counts keep running past this cap; only the kept findings are limited.
  std::size_t max_findings{5000};
  bool loose{true};
  bool archives{true};
};

struct TextureScanResult {
  std::vector<TextureFinding> findings;
  std::size_t textures_scanned{0};
  std::size_t archives_scanned{0};
  std::size_t errors{0};
  std::size_t warnings{0};
  std::size_t infos{0};
  bool truncated{false};
};

// Requires header to hold the first bytes of the file (148 are enough) and file_size to be the whole file length.
// Invariant: reads the header only; every rule that needs pixel data compares file_size with the size the header implies.
std::vector<TextureFinding> scan_dds_header(std::span<const std::uint8_t> header,
                                            std::uint64_t file_size,
                                            std::string_view path,
                                            const TextureScanOptions& options = {});

// Invariant: uses only the indexed entry, so no payload is read or decompressed; archive is copied into each finding.
std::vector<TextureFinding> scan_ba2_texture_entry(const Ba2EntryInfo& entry,
                                                   std::string_view archive,
                                                   const TextureScanOptions& options = {});

// Requires roots to be existing paths: directories (walked recursively), single .dds files or single .ba2 files; findings are ordered by path.
TextureScanResult scan_textures(std::span<const std::filesystem::path> roots,
                                const TextureScanOptions& options = {});

}  // namespace fo4::archive
