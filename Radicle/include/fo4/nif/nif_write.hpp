#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "fo4/material/material_file.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/shader.hpp"

namespace fo4::nif {

// Invariant: merge_nif_into appends every donor block, remapping block, string and type references.
// Invariant: donor roots are parented under the base node.
// Constraint: only reader-pinned reference layouts are merged.
// Constraint: Havok collision is refused with the block type.
std::vector<std::byte> merge_nif_into(const NifFile& base, const NifFile& donor, std::uint32_t parent);

// Invariant: group_shapes_under_node adds one NiNode with the given name as the last child of the first root and moves every shape block under it, in block order.
// Constraint: a shape that is not a plain child of one parent is refused by reparent_block.
std::vector<std::byte> group_shapes_under_node(const NifFile& nif, const std::string& name);

// Invariant: bake_shape_transforms applies each shape's accumulated transform into its vertices.
// Invariant: refused shapes (skinned, half precision, mirrored) are reported, never half-baked.
struct BakeReport {
  std::vector<std::uint32_t> baked;
  // Invariant: each entry reads "block N: reason".
  std::vector<std::string> skipped;
};

std::vector<std::byte> bake_shape_transforms(const NifFile& nif, const std::vector<std::uint32_t>& blocks,
                                             BakeReport* report = nullptr);

// Invariant: the pose library stores named bone-local transforms in BoneData space as JSON.
// Invariant: applying writes the rotation, translation and scale of every named bone the skin holds.
// Invariant: unknown pose bones and unposed skin bones are reported, never invented.
struct PoseBone {
  std::array<float, 3> translation{0.0f, 0.0f, 0.0f};
  std::array<float, 4> rotation{0.0f, 0.0f, 0.0f, 1.0f};
  float scale{1.0f};
};

struct Pose {
  std::string name;
  std::map<std::string, PoseBone> bones;
};

struct PoseApplyReport {
  std::uint32_t applied{0};
  std::vector<std::string> unknown_pose_bones;
  std::vector<std::string> unposed_bones;
};

std::string write_pose_library(const std::vector<Pose>& poses);
std::vector<Pose> read_pose_library(std::string_view text);
std::vector<std::byte> apply_pose_to_skin(const NifFile& nif, std::uint32_t instance_block, const Pose& pose,
                                          PoseApplyReport* report = nullptr);

}  // namespace fo4::nif

namespace fo4::nif {

struct ImportOptions {
  std::string material;
  std::string tex_diffuse;
  std::string tex_normal;
  bool box_collision{false};
  bool hull_collision{false};
  bool mesh_collision{false};
  float body_mass{0.0f};
  bool from_blender{false};
  std::vector<std::byte> skeleton;
};

using GltfUriLoader = std::function<std::vector<std::byte>(std::string_view uri)>;

std::vector<std::byte> import_obj(std::string_view obj_text, const ImportOptions& options);
// Requires a binary .glb or a glTF 2.0 JSON document; an external URI is read through load_uri, and a data: URI is decoded.
std::vector<std::byte> import_gltf(std::span<const std::byte> bytes, const ImportOptions& options,
                                   const GltfUriLoader& load_uri = {});

}

namespace fo4::nif {

// Invariant: a shader-flag edit carries flag names, so no caller passes a bit index.
using EditValue =
    std::variant<std::string, float, std::vector<float>, std::vector<std::string>, SegmentTable, std::uint32_t>;

struct Edit {
  std::uint32_t id{0};
  std::string key;
  EditValue value;
};

enum class ColorChannel : std::uint8_t { red, green, blue, alpha };
enum class GradientAxis : std::uint8_t { x, y, z };
enum class VertexColorKind : std::uint8_t { fill, channel, gradient, enable };

struct VertexColorOp {
  VertexColorKind kind{VertexColorKind::fill};
  std::uint32_t block{0};
  std::optional<std::vector<std::uint32_t>> vertices;
  std::array<float, 4> color{};
  std::array<float, 4> end_color{};
  ColorChannel channel{ColorChannel::red};
  GradientAxis axis{GradientAxis::x};
  float value{0.0f};
};

std::vector<std::byte> write_nif(const NifFile& nif);
std::vector<std::byte> apply_edits(const NifFile& nif, std::span<const Edit> edits);
std::vector<std::byte> apply_vertex_color(const NifFile& nif, const VertexColorOp& op);

// Requires a JSON array of {id, key, value} objects; value is text, one number, or a list of numbers or flag names.
std::vector<Edit> read_edits_json(std::string_view text);
std::vector<std::byte> apply_edits_json(const NifFile& nif, std::string_view text);

}  // namespace fo4::nif

namespace fo4::nif {

inline constexpr std::size_t k_max_ssf_sub_segments = 256;

struct SsfBoneDelta {
  std::string bone_name;
  std::vector<std::uint32_t> segment_ids;
  std::string other_fields;
  bool operator==(const SsfBoneDelta&) const = default;
};

struct SsfShape {
  std::string name;
  std::optional<std::string> base_bone;
  std::vector<SsfBoneDelta> deltas;
  std::string other_fields;
  bool operator==(const SsfShape&) const = default;
};

struct SclpBone {
  std::string name;
  float scale[3]{1.0f, 1.0f, 1.0f};
  bool operator==(const SclpBone&) const = default;
};

std::uint32_t bone_id_hash(std::string_view name);
std::vector<SsfShape> read_ssf(std::string_view text);
std::string write_ssf(const std::vector<SsfShape>& shapes);
std::vector<SclpBone> read_sclp(std::string_view text);
std::string write_sclp(const std::vector<SclpBone>& bones);

}

namespace fo4::nif {

struct MaterialMismatch {
  std::string field;
  std::string nif_value;
  std::string material_value;
};

// Requires a shape block whose shader property is BSLightingShaderProperty (BGSM) or BSEffectShaderProperty (BGEM).
std::vector<MaterialMismatch> compare_shape_material(const NifFile& nif, std::uint32_t shape,
                                                     const material::MaterialFile& file);
// Requires the same shape as compare_shape_material; refuses a format mismatch and returns texN edits only for slots that differ.
std::vector<Edit> shape_material_texture_edits(const NifFile& nif, std::uint32_t shape,
                                               const material::MaterialFile& file);
// Requires the same shape as compare_shape_material; returns the create_texture_set slots when a texture set must be created first, else nothing.
std::vector<std::string> missing_texture_set_slots(const NifFile& nif, std::uint32_t shape,
                                                   const material::MaterialFile& file);
std::vector<std::uint32_t> shapes_using_material(const NifFile& nif, std::string_view material_path);
std::string data_relative_material_path(std::string_view material_path);

}  // namespace fo4::nif

namespace fo4::nif {

struct LoadedNifFile {
  std::vector<std::byte> bytes;
  NifFile nif;
  std::string sha256;
};

struct SsfSidecarLookup {
  std::filesystem::path path;
  bool found{false};
  bool listed{false};
  std::optional<SsfShape> entry;
  std::string error;
};

LoadedNifFile read_nif_file(const std::filesystem::path& path);
std::string nif_file_sha256(const std::filesystem::path& path);
VerifyReport verify_nif_file(const std::filesystem::path& nif_path);
VerifyReport verify_nif_bytes(std::span<const std::byte> bytes, const std::filesystem::path& folder);
std::string format_verify_report(const VerifyReport& report);
std::vector<std::string> new_verify_failures(const VerifyReport& candidate, const std::optional<std::filesystem::path>& baseline_path);
std::vector<std::string> new_verify_failures(
    const std::filesystem::path& candidate_path,
    const std::optional<std::filesystem::path>& baseline_path);

bool is_material_path(std::string_view path);
bool is_editor_marker_name(std::string_view name);
std::array<float, 16> transform_column_major(const Transform& xf);
std::size_t key_number_count(std::uint32_t key_type, std::size_t components, bool quaternion);

SsfSidecarLookup read_nif_shape_ssf_sidecar(const std::filesystem::path& nif_path,
                                            std::string_view ssf_file,
                                            std::string_view shape_name);
std::vector<std::byte> import_obj_file(const std::filesystem::path& obj_path,
                                       const ImportOptions& options);
std::vector<Pose> read_pose_library_file(const std::filesystem::path& path);

}

namespace fo4::nif {

struct SsfDiagnostics {
  std::vector<std::uint32_t> unresolved_ids;
  std::vector<std::uint32_t> ambiguous_ids;
};

SsfShape ssf_shape_from_segments(const SegmentTable& table, std::string_view shape_name,
                                 std::span<const std::string> strings, SsfDiagnostics* diagnostics = nullptr);
std::string generate_ssf(const SegmentTable& table, std::string_view shape_name,
                         std::span<const std::string> strings, SsfDiagnostics* diagnostics = nullptr);
bool ssf_lists_segments(const SsfShape& shape, const SegmentTable& table);

}
