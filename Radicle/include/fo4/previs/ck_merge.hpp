#pragma once

#include <cstddef>
#include <filesystem>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::previs {

enum class CkMergeKind { precombined, previs };

struct CkMergeResult {
  std::size_t cells = 0;
  std::size_t skipped = 0;
  std::vector<std::string> added_masters;
  std::vector<std::string> warnings;
};

// The file the Creation Kit writes for this kind of data.
std::string_view ck_output_name(CkMergeKind kind);

// Copies the generated precombine or previs data onto the CELL records the plugin already has, then saves the plugin.
CkMergeResult merge_ck_output(const std::filesystem::path& data_dir, const std::string& plugin, CkMergeKind kind);

}  // namespace fo4::previs
