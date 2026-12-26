#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/previs/patch_prep.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <nlohmann/json.hpp>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::previs {

// Constraint: the output root is the configured root, then Data, then the patch plugin's folder.
std::filesystem::path resolve_output_root(const std::filesystem::path& data_dir, const std::filesystem::path& configured_root,
                                          const std::filesystem::path& plugin_path);

// Constraint: vanilla STAT meshes live inside the general archives, so models must be read through the Data reader.
ReadModelBytes archive_model_reader(const std::filesystem::path& data_dir);

// Constraint: retail cluster tomes live under Vis in general archives as often as on disk; roots are lowest priority first.
std::optional<std::vector<std::byte>> read_vis_tome(const std::filesystem::path& data_dir, std::string_view plugin_folder,
                                                    std::uint32_t cell_low24, std::span<const std::string> plugin_load_order,
                                                    std::span<const std::filesystem::path> asset_roots_low_to_high,
                                                    const std::filesystem::path& output_root = {});

// Constraint: a shipped _OC lives inside a general archive, so a shell is a Data-relative path and its bytes, never a filename the caller had to type.
struct OcShell {
  std::string path;
  std::vector<std::byte> bytes;
};

// Constraint: an empty request resolves the cell's own templates from the loose tree and the archives; a non-empty owner_folders keeps only shells under those plugin folders, best first, and base_plugin owns the files directly under PreCombined.
std::vector<OcShell> oc_shells(const std::filesystem::path& data_dir, std::string_view requested, std::string_view cell_prefix,
                               const std::vector<std::string>& owner_folders = {}, std::string_view base_plugin = {});

struct MaterialRun {
  std::string material;
  std::vector<std::size_t> group_indices;
};

// Constraint: the CK ships one _OC per shader material, so a material run of the ordered plan must be one file.
std::vector<MaterialRun> material_runs(const PrepResult* prepared, std::size_t group_count);

// Invariant: lists the cell's own _OC files under every root's Meshes/PreCombined, so a caller never types a template path.
nlohmann::json resolve_oc_template(std::span<const std::filesystem::path> roots_low_to_high,
                                   const std::filesystem::path& data_dir, const FormKey& cell,
                                   std::string_view source_plugin, std::string_view patch_plugin);

}  // namespace fo4::previs
