#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace fo4 {

struct ReferenceRemapEntry {
  std::size_t line{0};
  std::string from;
  std::string to;
  std::string signature;
  std::string old_editor_id;
  std::string new_editor_id;
};

struct ReferenceRemapList {
  std::vector<ReferenceRemapEntry> entries;
  std::vector<std::string> messages;
};

// Invariant: a first line with seven fields marks the xEdit CSV and is skipped as a header; otherwise each line is a from,to pair.
ReferenceRemapList parse_reference_remap_list(std::string_view text);

}  // namespace fo4
