#pragma once

#include "fo4/plugin_core/container.hpp"

#include <optional>
#include <string>
#include <vector>

namespace fo4::forms {

struct MaterialSwapEntry {
  std::string original;
  std::optional<std::string> replacement;
  std::optional<std::string> folder;
  std::optional<float> color_remapping_index;
};

struct MaterialSwapContents {
  std::optional<std::string> tree_folder;
  std::vector<MaterialSwapEntry> substitutions;
};

enum class MaterialSwapWrite {
  written,
  record_missing,
  unsupported_record,
  too_many_substitutions,
  invalid_path,
  duplicate_original,
  invalid_color_remap,
  unexpected_layout,
};

inline constexpr std::size_t k_max_material_substitutions = 4096;

// Requires: an MSWP record. Every BNAM starts a substitution and the SNAM, FNAM and CNAM after it belong to it; an FNAM before the first BNAM is the record's tree folder.
// Constraint: returns nullopt when a subrecord after the first BNAM is not a substitution member, a member repeats inside one substitution, a string is not NUL-terminated or a CNAM is not 4 bytes.
std::optional<MaterialSwapContents> read_material_swap(const Record& record);

// Constraint: replaces the record FNAM and every substitution, writing each as BNAM, SNAM, FNAM, CNAM with the absent ones left out, and keeps every subrecord before the first BNAM; originals must be non-empty, every string NUL-free, originals unique ignoring case and slash direction, remap indexes finite, at most k_max_material_substitutions, and a refusal changes nothing.
MaterialSwapWrite set_material_swap(Plugin& plugin, const FormKey& record_key, const MaterialSwapContents& contents);

}  // namespace fo4::forms
