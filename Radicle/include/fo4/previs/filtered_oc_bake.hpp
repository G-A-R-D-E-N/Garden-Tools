#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/previs/csg.hpp"
#include "fo4/previs/precombine_plan.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::previs {

// Candidate placed reference entering CK-free filtered _OC.nif baking.
struct OcFilterCandidate {
  FormKey reference{};
  std::string editor_id;
  OcPlacement placement{};
  bool occludes{true};
  bool initially_disabled{false};
  bool scripted{false};
  bool has_enable_parent{false};
  bool has_linked_ref{false};
  bool workshop_item{false};
};

// One source mesh group (its CSG mesh address/bounds + candidate placements to filter).
struct OcFilterObject {
  std::string model_path;
  OcObjectMesh mesh{};
  std::vector<OcFilterCandidate> candidates;
};

// Eligibility and exclusion rules for filtered _OC.nif mesh baking.
struct OcBakeFilterRules {
  // If non-empty, only references in this set are eligible.
  std::set<FormKey> include_references;
  // References explicitly excluded from the baked _OC.nif.
  std::set<FormKey> exclude_references;
  // Case-insensitive editor IDs to exclude.
  std::set<std::string, std::less<>> exclude_editor_ids;
  // Case- and separator-insensitive model paths to exclude.
  std::set<std::string, std::less<>> exclude_model_paths;
  bool skip_disabled{true};
  bool skip_scripted{true};
  bool skip_enable_parent{true};
  bool skip_linked_ref{false};
  bool skip_workshop_items{false};
  bool occluders_only{false};
  bool require_positive_bounds{true};
  float min_scale{0.001f};
  float max_scale{1000.0f};
  std::size_t min_instances_per_object{1};
  // Optional extra predicate: return true to keep the candidate, false to exclude.
  std::function<bool(std::string_view model_path, const OcFilterCandidate& candidate)> predicate;
};

struct OcBakeFilterCounts {
  std::size_t candidates_considered{0};
  std::size_t candidates_kept{0};
  std::size_t excluded_by_allowlist{0};
  std::size_t excluded_by_reference{0};
  std::size_t excluded_by_editor_id{0};
  std::size_t excluded_by_model_path{0};
  std::size_t excluded_disabled{0};
  std::size_t excluded_scripted{0};
  std::size_t excluded_enable_parent{0};
  std::size_t excluded_linked_ref{0};
  std::size_t excluded_workshop{0};
  std::size_t excluded_non_occluder{0};
  std::size_t excluded_scale{0};
  std::size_t excluded_invalid_bounds{0};
  std::size_t excluded_by_predicate{0};
  std::size_t excluded_below_min_instances{0};
};

struct OcFilteredBakeResult {
  BakeOcStatus status{BakeOcStatus::invalid_input};
  std::vector<std::byte> oc_nif_bytes;
  std::vector<SharedGeomObjectWrite> baked_objects;
  // Deterministic emitted reference order matching baked_objects/records.
  std::vector<FormKey> kept_references;
  OcBakeFilterCounts counts{};
};

// Converts a PrecombinePlan + per-model OcObjectMesh lookup into OcFilterObject entries.
// Models returning std::nullopt from mesh_for_model are skipped.
std::vector<OcFilterObject> oc_filter_objects_from_plan(
    const PrecombinePlan& plan,
    const std::function<std::optional<OcObjectMesh>(std::string_view model_path)>& mesh_for_model);

// Filters and deterministically sorts objects & placements without touching disk or NIF bytes.
// Objects are ordered by (normalized model_path, data_offset); candidates within each object
// are ordered by (reference FormKey, translation, scale).
OcFilteredBakeResult filter_oc_objects(std::span<const OcFilterObject> objects,
                                       const OcBakeFilterRules& rules = {});

// Filters, deterministically orders, and bakes a combined _OC.nif image in memory.
OcFilteredBakeResult bake_oc_filtered_image(std::span<const std::byte> stat_mesh,
                                            std::span<const std::byte> shell_bytes,
                                            std::uint32_t csg_file_hash,
                                            std::span<const OcFilterObject> objects,
                                            const OcBakeFilterRules& rules = {});

// Filters, deterministically orders, and writes a combined _OC.nif file atomically to disk.
OcFilteredBakeResult bake_oc_filtered(const std::filesystem::path& stat_mesh,
                                      const std::filesystem::path& oc_shell,
                                      std::uint32_t csg_file_hash,
                                      std::span<const OcFilterObject> objects,
                                      const OcBakeFilterRules& rules,
                                      const std::filesystem::path& output_oc_nif);

}  // namespace fo4::previs
