#pragma once

#include <filesystem>

namespace fo4::io::detail {

std::filesystem::path prepare_output_root(const std::filesystem::path& root, const std::filesystem::path& relative);
void validate_single_component(const std::filesystem::path& component, const char* kind);
std::filesystem::path::string_type make_temp_leaf(const std::filesystem::path& leaf, int attempt);
void require_output_filename(const std::filesystem::path& filename);
// Invariant: runs the parent-relative test hook after the name checks and before the first filesystem access.
std::filesystem::path begin_parent_write(const std::filesystem::path& directory, const std::filesystem::path& filename);

}  // namespace fo4::io::detail
