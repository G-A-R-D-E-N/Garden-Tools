#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::archive {

enum class OptimizeAction : std::uint8_t {
  unchanged,
  fixed,
  generated_mips,
  converted,
  needs_mips,
  failed,
};

struct OptimizeItem {
  std::string path;
  std::string kind;
  OptimizeAction action{OptimizeAction::unchanged};
  std::string detail;
  std::vector<std::string> checks;
  bool written{false};
};

struct OptimizeOptions {
  bool nif{true};
  bool dds{true};
  // Invariant: when true, an uncompressed 8-bit RGBA or BGRA texture is converted with suggested_compressed_format and gets a full mip chain; every other texture keeps its format.
  bool compress_textures{false};
  // Invariant: nothing is written while this is false; every file is still processed, so the rows match an apply.
  bool apply{false};
};

struct OptimizeReport {
  std::vector<OptimizeItem> items;
  std::size_t nif_files{0};
  std::size_t dds_files{0};
  std::size_t changed{0};
  std::size_t written{0};
  std::size_t failed{0};
  // Invariant: one entry per folder that could not be listed or was only partly listed, so a short report is never silent.
  std::vector<std::string> warnings;
};

// Requires input to be a directory and output to be neither input nor inside it; throws std::invalid_argument otherwise.
// Invariant: files are ordered by relative path, a changed file goes to the same relative path under output, an unchanged one is not copied, and an existing output file is never replaced.
OptimizeReport optimize_folder(const std::filesystem::path& input,
                               const std::filesystem::path& output,
                               const OptimizeOptions& options = {});

std::string_view optimize_action_name(OptimizeAction action) noexcept;

}  // namespace fo4::archive
