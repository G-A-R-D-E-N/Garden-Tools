#include "fo4/previs/filtered_oc_bake.hpp"

#include "fo4/io/atomic_write.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <exception>
#include <fstream>
#include <system_error>
#include <utility>

namespace fo4::previs {
namespace {

std::string normalize_ascii_lower(std::string_view text) {
  std::string out(text);
  for (char& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return out;
}

std::string normalize_model_key(std::string_view path) {
  auto out = normalize_ascii_lower(path);
  std::ranges::replace(out, '/', '\\');
  return out;
}

std::set<std::string, std::less<>> build_normalized_set(const std::set<std::string, std::less<>>& values,
                                                        bool normalize_slashes) {
  std::set<std::string, std::less<>> out;
  for (const auto& value : values) {
    out.insert(normalize_slashes ? normalize_model_key(value) : normalize_ascii_lower(value));
  }
  return out;
}

bool mesh_has_triangles(const OcObjectMesh& mesh) noexcept {
  for (std::size_t level = 0; level < k_previs_lod_levels; ++level) {
    if (mesh.triangle_count[level] > 0) return true;
  }
  return false;
}

bool mesh_geometry_valid(const OcObjectMesh& mesh) noexcept {
  return mesh.vertex_count > 0 && mesh.vertex_count <= k_shared_geom_max_object_vertices && mesh_has_triangles(mesh);
}

bool excluded_by_identity(const OcFilterCandidate& candidate,
                          const OcBakeFilterRules& rules,
                          const std::set<std::string, std::less<>>& excluded_edids,
                          OcBakeFilterCounts& counts) {
  if (!rules.include_references.empty() && !rules.include_references.contains(candidate.reference)) {
    ++counts.excluded_by_allowlist;
    return true;
  }
  if (rules.exclude_references.contains(candidate.reference)) {
    ++counts.excluded_by_reference;
    return true;
  }
  if (!candidate.editor_id.empty() && excluded_edids.contains(normalize_ascii_lower(candidate.editor_id))) {
    ++counts.excluded_by_editor_id;
    return true;
  }
  return false;
}

bool excluded_by_flags(const OcFilterCandidate& candidate,
                       const OcBakeFilterRules& rules,
                       OcBakeFilterCounts& counts) {
  if (rules.skip_disabled && candidate.initially_disabled) {
    ++counts.excluded_disabled;
    return true;
  }
  if (rules.skip_scripted && candidate.scripted) {
    ++counts.excluded_scripted;
    return true;
  }
  if (rules.skip_enable_parent && candidate.has_enable_parent) {
    ++counts.excluded_enable_parent;
    return true;
  }
  if (rules.skip_linked_ref && candidate.has_linked_ref) {
    ++counts.excluded_linked_ref;
    return true;
  }
  if (rules.skip_workshop_items && candidate.workshop_item) {
    ++counts.excluded_workshop;
    return true;
  }
  if (rules.occluders_only && !candidate.occludes) {
    ++counts.excluded_non_occluder;
    return true;
  }
  return false;
}

bool excluded_by_transform_or_predicate(std::string_view model_path,
                                        const OcFilterCandidate& candidate,
                                        const OcBakeFilterRules& rules,
                                        OcBakeFilterCounts& counts) {
  const float scale = candidate.placement.xform.scale;
  if (!std::isfinite(scale) || scale < rules.min_scale || scale > rules.max_scale) {
    ++counts.excluded_scale;
    return true;
  }
  if (rules.predicate && !rules.predicate(model_path, candidate)) {
    ++counts.excluded_by_predicate;
    return true;
  }
  return false;
}

bool candidate_less(const OcFilterCandidate* left, const OcFilterCandidate* right) {
  if (left->reference != right->reference) return left->reference < right->reference;
  for (std::size_t axis = 0; axis < 3; ++axis) {
    const float a = left->placement.xform.translation[axis];
    const float b = right->placement.xform.translation[axis];
    if (a != b) return a < b;
  }
  return left->placement.xform.scale < right->placement.xform.scale;
}

struct SortedFilteredObject {
  std::string normalized_model;
  std::uint32_t data_offset{0};
  SharedGeomObjectWrite write_object;
  std::vector<FormKey> references;
};

bool sorted_object_less(const SortedFilteredObject& left, const SortedFilteredObject& right) {
  if (left.normalized_model != right.normalized_model) return left.normalized_model < right.normalized_model;
  return left.data_offset < right.data_offset;
}

SharedGeomObjectWrite build_write_object(const OcObjectMesh& mesh,
                                         const std::vector<const OcFilterCandidate*>& kept) {
  SharedGeomObjectWrite out;
  out.data_offset = mesh.data_offset;
  out.vertex_desc = mesh.vertex_desc;
  out.vertex_count = mesh.vertex_count;
  out.triangle_count = mesh.triangle_count;
  out.records.reserve(kept.size());
  for (const auto* candidate : kept) {
    out.records.push_back(record_for_placement(candidate->placement, mesh.local_center, mesh.local_radius));
  }
  return out;
}

std::optional<std::vector<std::byte>> read_binary(const std::filesystem::path& path) {
  std::ifstream in(path, std::ios::binary);
  if (!in) return std::nullopt;
  in.seekg(0, std::ios::end);
  const auto size = in.tellg();
  if (size <= 0) return std::nullopt;
  in.seekg(0, std::ios::beg);
  std::vector<std::byte> bytes(static_cast<std::size_t>(size));
  in.read(reinterpret_cast<char*>(bytes.data()), size);
  if (!in) return std::nullopt;
  return bytes;
}

BakeOcStatus write_atomic_output(const std::filesystem::path& path, std::span<const std::byte> bytes) {
  std::error_code ec;
  if (path.has_parent_path()) std::filesystem::create_directories(path.parent_path(), ec);
  if (ec) return BakeOcStatus::io_error;
  try {
    fo4::io::write_file_atomic(path, bytes);
  } catch (const std::exception&) {
    return BakeOcStatus::io_error;
  }
  return BakeOcStatus::ok;
}

}  // namespace

std::vector<OcFilterObject> oc_filter_objects_from_plan(
    const PrecombinePlan& plan,
    const std::function<std::optional<OcObjectMesh>(std::string_view model_path)>& mesh_for_model) {
  std::vector<OcFilterObject> out;
  if (!mesh_for_model) return out;
  out.reserve(plan.groups.size());
  for (const auto& group : plan.groups) {
    const auto mesh = mesh_for_model(group.model_path);
    if (!mesh.has_value()) continue;
    OcFilterObject object;
    object.model_path = group.model_path;
    object.mesh = *mesh;
    object.candidates.reserve(group.instances.size());
    for (const auto& instance : group.instances) {
      OcFilterCandidate candidate;
      candidate.reference = instance.reference;
      candidate.editor_id = instance.editor_id.value_or(std::string{});
      candidate.occludes = instance.occludes;
      candidate.placement.source_nif = std::filesystem::path(group.model_path);
      candidate.placement.xform = placement_transform_from_euler(
          instance.transform.x, instance.transform.y, instance.transform.z,
          instance.transform.rx, instance.transform.ry, instance.transform.rz, instance.scale);
      object.candidates.push_back(std::move(candidate));
    }
    out.push_back(std::move(object));
  }
  return out;
}

OcFilteredBakeResult filter_oc_objects(std::span<const OcFilterObject> objects, const OcBakeFilterRules& rules) {
  OcFilteredBakeResult result;
  const auto excluded_edids = build_normalized_set(rules.exclude_editor_ids, false);
  const auto excluded_models = build_normalized_set(rules.exclude_model_paths, true);
  const std::size_t min_instances = std::max<std::size_t>(1, rules.min_instances_per_object);

  std::vector<SortedFilteredObject> accepted;
  for (const auto& object : objects) {
    result.counts.candidates_considered += object.candidates.size();
    const auto model_key = normalize_model_key(object.model_path);
    if (excluded_models.contains(model_key)) {
      result.counts.excluded_by_model_path += object.candidates.size();
      continue;
    }
    if (rules.require_positive_bounds && (!std::isfinite(object.mesh.local_radius) || !(object.mesh.local_radius > 0.0f))) {
      result.counts.excluded_invalid_bounds += object.candidates.size();
      continue;
    }
    if (!mesh_geometry_valid(object.mesh)) {
      result.status = BakeOcStatus::invalid_input;
      return result;
    }
    std::vector<const OcFilterCandidate*> kept;
    kept.reserve(object.candidates.size());
    for (const auto& candidate : object.candidates) {
      if (excluded_by_identity(candidate, rules, excluded_edids, result.counts)) continue;
      if (excluded_by_flags(candidate, rules, result.counts)) continue;
      if (excluded_by_transform_or_predicate(object.model_path, candidate, rules, result.counts)) continue;
      kept.push_back(&candidate);
    }
    if (kept.size() < min_instances) {
      result.counts.excluded_below_min_instances += kept.size();
      continue;
    }
    std::ranges::sort(kept, candidate_less);
    SortedFilteredObject entry;
    entry.normalized_model = model_key;
    entry.data_offset = object.mesh.data_offset;
    entry.write_object = build_write_object(object.mesh, kept);
    entry.references.reserve(kept.size());
    for (const auto* candidate : kept) entry.references.push_back(candidate->reference);
    accepted.push_back(std::move(entry));
  }

  std::ranges::sort(accepted, sorted_object_less);
  result.baked_objects.reserve(accepted.size());
  for (auto& entry : accepted) {
    result.baked_objects.push_back(std::move(entry.write_object));
    result.kept_references.insert(result.kept_references.end(), entry.references.begin(), entry.references.end());
  }
  result.counts.candidates_kept = result.kept_references.size();
  result.status = result.baked_objects.empty() ? BakeOcStatus::invalid_input : BakeOcStatus::ok;
  return result;
}

OcFilteredBakeResult bake_oc_filtered_image(std::span<const std::byte> stat_mesh,
                                            std::span<const std::byte> shell_bytes,
                                            std::uint32_t csg_file_hash,
                                            std::span<const OcFilterObject> objects,
                                            const OcBakeFilterRules& rules) {
  auto result = filter_oc_objects(objects, rules);
  if (result.status != BakeOcStatus::ok) return result;
  if (stat_mesh.empty() || shell_bytes.empty()) {
    result.status = BakeOcStatus::invalid_input;
    return result;
  }
  auto image = bake_oc_shared_objects_image(stat_mesh, shell_bytes, csg_file_hash, result.baked_objects);
  if (!image.has_value()) {
    result.status = BakeOcStatus::unsupported;
    return result;
  }
  result.oc_nif_bytes = std::move(*image);
  result.status = BakeOcStatus::ok;
  return result;
}

OcFilteredBakeResult bake_oc_filtered(const std::filesystem::path& stat_mesh,
                                      const std::filesystem::path& oc_shell,
                                      std::uint32_t csg_file_hash,
                                      std::span<const OcFilterObject> objects,
                                      const OcBakeFilterRules& rules,
                                      const std::filesystem::path& output_oc_nif) {
  OcFilteredBakeResult result;
  if (stat_mesh.empty() || oc_shell.empty() || output_oc_nif.empty()) {
    result.status = BakeOcStatus::invalid_input;
    return result;
  }
  const auto stat_bytes = read_binary(stat_mesh);
  const auto shell_bytes = read_binary(oc_shell);
  if (!stat_bytes.has_value() || !shell_bytes.has_value()) {
    result.status = BakeOcStatus::io_error;
    return result;
  }
  result = bake_oc_filtered_image(*stat_bytes, *shell_bytes, csg_file_hash, objects, rules);
  if (result.status != BakeOcStatus::ok) return result;
  result.status = write_atomic_output(output_oc_nif, result.oc_nif_bytes);
  return result;
}

}  // namespace fo4::previs
