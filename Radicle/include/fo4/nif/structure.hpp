#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/forms/ui_records.hpp"
#include "fo4/nif/nif.hpp"

namespace fo4::nif {

// Invariant: the box covers every vertex of every shape in model space, in game units and NIF axes, including skinned shapes at their bind pose; nullopt when the model has no vertices.
std::optional<forms::ObjectBounds> model_object_bounds(const NifFile& nif);

}  // namespace fo4::nif

namespace fo4::nif {

// Invariant: the output frame is x right, y up, z toward the viewer (NIF x, z, -y), in metres.
struct PlainMeshOptions {
  // Constraint: 0 selects k_hknp_game_units_per_metre; otherwise it must be finite and positive.
  float units_per_metre{0.0f};
  // Invariant: a NIF winding is counter-clockwise, so a clockwise-front consumer sets this.
  bool flip_winding{false};
};

// Invariant: basis is column-major with the uniform scale folded in, so basis[0..2] is the image of the x axis.
struct PlainTransform {
  float basis[9]{1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
  float origin[3]{};
};

// Invariant: bone_indices and bone_weights hold four entries per vertex, and the weights of a vertex sum to 1 unless all are 0.
struct PlainSkin {
  std::vector<std::string> bone_names;
  std::vector<PlainTransform> inverse_binds;
  std::vector<std::uint16_t> bone_indices;
  std::vector<float> bone_weights;
};

// Invariant: an optional attribute is empty when the NIF lacks it; tangents hold four floats per vertex, xyz then the glTF handedness sign.
struct PlainPart {
  std::uint32_t block{0};
  std::string name;
  std::vector<float> positions;
  std::vector<float> normals;
  std::vector<float> tangents;
  std::vector<float> uv0;
  std::vector<float> uv1;
  std::vector<float> colors;
  std::vector<std::uint32_t> indices;
  float bounds_min[3]{};
  float bounds_max[3]{};
  float bounds_center[3]{};
  float bounds_radius{0.0f};
  std::int32_t material{-1};
  std::optional<PlainSkin> skin;
  std::string warning;
};

// Invariant: kind none never appears in PlainMesh::materials.
enum class PlainMaterialKind : std::uint8_t { none = 0, lighting = 1, effect = 2, other = 3 };
enum class PlainAlphaMode : std::uint8_t { opaque = 0, mask = 1, blend = 2 };

struct PlainMaterialFlags {
  bool two_sided{false};
  bool vertex_colors{false};
  bool vertex_alpha{false};
  bool z_write{false};
  bool cast_shadows{false};
  bool model_space_normals{false};
  bool decal{false};
  bool specular{false};
  bool environment_mapping{false};
  bool own_emit{false};
  bool glow_map{false};
  bool palette_color{false};
  bool hair{false};
};

// Invariant: zero for any other kind; has_backlight and has_grayscale_to_palette_scale say whether the block stores that field.
struct PlainLightingValues {
  float glossiness{0.0f};
  float specular_color[3]{};
  float specular_strength{0.0f};
  float alpha{0.0f};
  float fresnel_power{0.0f};
  float subsurface_rolloff{0.0f};
  float rimlight_power{0.0f};
  float backlight_power{0.0f};
  bool has_backlight{false};
  float grayscale_to_palette_scale{0.0f};
  bool has_grayscale_to_palette_scale{false};
};

// Invariant: zero unless the material is an effect shader.
struct PlainEffectValues {
  float base_color[4]{};
  float base_color_scale{0.0f};
  float falloff_start_angle{0.0f};
  float falloff_stop_angle{0.0f};
  float falloff_start_opacity{0.0f};
  float falloff_stop_opacity{0.0f};
  float soft_falloff_depth{0.0f};
};

// Constraint: the blend factors are NiAlphaProperty enum values and mean something only when present is true.
struct PlainAlphaProperty {
  bool present{false};
  std::uint8_t source_blend{0};
  std::uint8_t destination_blend{0};
  std::uint8_t threshold{0};
};

// Invariant: key is the shader's name, which is the .bgsm or .bgem path when the shape names one; texture paths are stored text, unresolved.
struct PlainMaterial {
  std::string key;
  PlainMaterialKind kind{PlainMaterialKind::none};
  std::string shader_kind;
  std::string diffuse;
  std::string normal;
  std::string glow;
  std::string greyscale;
  std::string cubemap;
  std::string env_mask;
  std::string smooth_spec;
  PlainAlphaMode alpha_mode{PlainAlphaMode::opaque};
  float alpha_cutoff{0.0f};
  float uv_offset[2]{};
  float uv_scale[2]{1.0f, 1.0f};
  bool has_skin_tint{false};
  float skin_tint[3]{};
  float skin_tint_alpha{0.0f};
  PlainMaterialFlags flags;
  // Invariant: raw block values, zero for a shader the kind does not read; an effect shader reports its base colour and scale as emissive.
  std::uint32_t shader_type{0};
  std::uint32_t shader_flags1{0};
  std::uint32_t shader_flags2{0};
  std::uint32_t texture_clamp{0};
  float emissive_color[3]{};
  float emissive_multiple{0.0f};
  float env_map_scale{0.0f};
  bool has_env_map{false};
  std::string root_material;
  PlainLightingValues lighting;
  PlainEffectValues effect;
  PlainAlphaProperty alpha_property;
};

struct PlainMesh {
  std::vector<PlainPart> parts;
  std::vector<PlainMaterial> materials;
};

// Requires shapes to be read_shapes(nif); throws std::invalid_argument for bad options and parse_error for a non-finite or singular transform.
PlainMesh read_plain_mesh(const NifFile& nif, const std::vector<Shape>& shapes, const PlainMeshOptions& options = {});
PlainMesh read_plain_mesh(const NifFile& nif, const PlainMeshOptions& options = {});

}  // namespace fo4::nif

namespace fo4::nif {

struct BlockRemoval {
  std::vector<std::byte> bytes;
  std::vector<std::uint32_t> removed;
  std::vector<std::uint32_t> kept;
};

// Constraint: payload is one node or shape block with earlier references; it becomes parent's last child.
std::vector<std::byte> add_block(const NifFile& nif, std::uint32_t parent, std::string_view type,
                                 std::span<const std::byte> payload);
// Constraint: holder is a node and payload is one block without block references; it becomes holder's last extra data.
std::vector<std::byte> add_extra_data(const NifFile& nif, std::uint32_t holder, std::string_view type,
                                      std::span<const std::byte> payload);
// Constraint: the block must be a childless non-root whose only referrers are child lists; blocks only it referenced go with it, a header string only they used is emptied in place, and removed and kept hold original indices.
BlockRemoval remove_block(const NifFile& nif, std::uint32_t block);
// Constraint: the block keeps its index; its one child entry moves to the end of the new parent's list, and a move into the block's own subtree is refused.
std::vector<std::byte> reparent_block(const NifFile& nif, std::uint32_t block, std::uint32_t parent);
// Constraint: the shape's alpha slot must be empty, and only a BSTriShape or BSMeshLODTriShape can take the new NiAlphaProperty.
std::vector<std::byte> attach_alpha_property(const NifFile& nif, std::uint32_t shape, std::uint16_t flags,
                                             std::uint8_t threshold);
// Constraint: the shape's shader must be a BSLightingShaderProperty with no texture set; a shader shared with other shapes is copied first, so only this shape changes.
std::vector<std::byte> create_texture_set(const NifFile& nif, std::uint32_t shape,
                                          const std::vector<std::string>& textures);
// Constraint: each block must be a BSLightingShaderProperty; an environment map shader becomes the default type and loses that type's trailing fields, any other type is left as it is.
std::vector<std::byte> demote_env_map_shaders(const NifFile& nif, std::span<const std::uint32_t> shaders);

}  // namespace fo4::nif

namespace fo4::nif {

struct TriMorph {
  std::string name;
  float scale{0.0f};
  std::vector<std::int16_t> deltas;
};

// Invariant: positions are 3 floats per vertex, each morph 3 int16 per vertex; delta = int16 * scale.
struct TriFile {
  std::uint32_t vertex_count{0};
  std::uint32_t triangle_count{0};
  std::vector<float> positions;
  std::vector<TriMorph> morphs;

  const TriMorph* find(std::string_view name) const;
};

// Constraint: only the shipped FRTRI003 shape is read; anything else is a parse_error.
TriFile parse_tri(std::span<const std::byte> bytes);

struct TriMorphWeight {
  std::string_view name;
  float weight{0.0f};
};

std::vector<float> tri_morph_deltas(const TriMorph& morph);

/* Invariant: engine frame is (x, z, -y) / units_per_metre; 0 selects k_hknp_game_units_per_metre. */
std::vector<float> tri_to_engine_frame(std::span<const float> xyz, float units_per_metre);

std::vector<float> evaluate_tri_morphs(const TriFile& file,
                                       std::span<const TriMorphWeight> weights,
                                       float units_per_metre = 0.0f);

}  // namespace fo4::nif

namespace fo4::nif::uv {

using Floats = std::span<const float>;
using Indices = std::span<const std::uint32_t>;

struct Point {
  double u{0.0};
  double v{0.0};
};

struct Box {
  double min_u{0.0};
  double min_v{0.0};
  double max_u{0.0};
  double max_v{0.0};
};

// Invariant: scale is applied before rotation, both about pivot, then the translation is added.
struct Xform {
  double tx{0.0};
  double ty{0.0};
  double sx{1.0};
  double sy{1.0};
  double rot_rad{0.0};
  Point pivot{};
};

struct View {
  double scale{1.0};
  double px{0.0};
  double py{0.0};
};

enum class PivotMode { centre, median, tile };

struct Pin {
  std::uint32_t vertex{0};
  double u{0.0};
  double v{0.0};
};

namespace detail {

inline std::size_t tri_count(Indices tris) { return tris.size() / 3; }

inline bool tri_ok(Indices tris, std::size_t t, std::size_t n) {
  return tris[3 * t] < n && tris[3 * t + 1] < n && tris[3 * t + 2] < n;
}

inline void set_comp(std::vector<float>& out, std::size_t k, double x) {
  if (static_cast<double>(out[k]) != x) out[k] = static_cast<float>(x);
}

}  // namespace detail

// Constraint: a vertex that no whole triangle references is its own island; ids are numbered by first vertex appearance.
std::vector<std::uint32_t> islands(std::size_t vertex_count, Indices tris);

// Constraint: selection entries at or past the vertex count are ignored; an empty result is nullopt.
std::optional<Box> bounds(Floats uvs, Indices selection);
std::optional<Point> median(Floats uvs, Indices selection);
Point resolve_pivot(Floats uvs, Indices selection, PivotMode mode);
std::vector<float> transform_sel(Floats uvs, Indices selection, const Xform& xform);
bool point_in_box(double u, double v, const Box& box);
// Invariant: -1 when no vertex lies within max_dist; ties go to the later vertex.
std::int64_t pick_nearest(Floats uvs, double u, double v, double max_dist);
View frame_view(Floats uvs, double width, double height);

// Constraint: islands with a selected vertex move whole; nullopt when they cannot fit the 0-1 tile with the margin (clamped to 0..0.25, NaN is 0).
std::optional<std::vector<float>> pack_islands(Floats uvs, Indices ids, Indices selection, double margin);
std::vector<float> average_island_scale(Floats uvs, Floats verts, Indices tris, Indices ids, Indices selection);
// Invariant: one value per whole triangle in 0..1, 0 for a degenerate or out-of-range triangle.
std::vector<float> tri_stretch(Floats uvs, Floats verts, Indices tris);

struct Plane {
  std::array<double, 3> u{};
  std::array<double, 3> v{};
  double cu{0.0};
  double cv{0.0};
};

std::map<std::uint32_t, Plane> island_planes(Floats verts, Indices tris, Indices ids, Indices selection);

struct ProjectResult {
  std::vector<float> uvs;
  std::uint32_t projected{0};
  std::uint32_t skipped{0};
  bool fits{true};
};

// Invariant: when the projected islands cannot be packed the input UVs come back unchanged with fits false and projected 0.
ProjectResult smart_project(Floats uvs, Floats verts, Indices tris, Indices ids, Indices selection, double margin = 0.01);

struct UnwrapResult {
  std::vector<float> uvs;
  std::uint32_t unwrapped{0};
  std::uint32_t skipped{0};
};

// Constraint: an island needs two pins with distinct UVs and a connected patch with two pins; anything else is skipped and left as it was.
UnwrapResult lscm_unwrap(Floats uvs, Floats verts, Indices tris, Indices ids, Indices selection, std::span<const Pin> pins);

struct IndexPair {
  std::uint32_t first{0};
  std::uint32_t second{0};
  bool operator==(const IndexPair&) const = default;
};

enum class BoxMode { vertex, edge, face };
enum class Axis { u, v };
enum class Align { min, centre, max };

struct SplitPlan {
  std::vector<std::uint32_t> sources;
  std::vector<std::uint32_t> tris;
};

namespace detail {

// Invariant: first appearance order is kept, duplicates and entries at or past vertex_count are dropped.
inline std::vector<std::size_t> unique_selection(std::size_t vertex_count, Indices selection) {
  std::vector<std::size_t> out;
  std::vector<bool> seen(vertex_count, false);
  for (const std::uint32_t i : selection) {
    if (i >= vertex_count || seen[i]) continue;
    seen[i] = true;
    out.push_back(i);
  }
  return out;
}

}  // namespace detail

// Invariant: answers ascend; a triangle with a corner at or past vertex_count adds no boundary edge, and an edge that repeats a vertex is skipped.
std::vector<std::uint32_t> boundary_verts(std::size_t vertex_count, Indices tris);
// Constraint: boundary and unreachable vertices stay put; iterations is floored and clamped to 0..200, NaN is 0.
std::vector<float> relax_uvs(Floats uvs, Indices tris, Indices selection, double iterations);
// Invariant: pairs are (a, b) with a < b, ordered by a then b, and join vertices of different islands within eps; an eps below 1e-9 or NaN answers none.
std::vector<IndexPair> find_stitch_pairs(Floats verts, Indices ids, Indices selection, double eps);
std::vector<float> stitch_selection(Floats uvs, Floats verts, Indices ids, Indices selection, double eps);
// Invariant: answers ascend triangle ids; hidden, degenerate, out-of-range and non-finite triangles are ignored, edge or corner contact is not overlap.
std::vector<std::uint32_t> overlapping_faces(Floats uvs, Indices tris, Indices hidden);

// Invariant: answers ascend; a vertex that no whole triangle references stays visible.
std::vector<std::uint32_t> visible_verts(std::size_t vertex_count, Indices tris, Indices hidden);
// Invariant: the nearest edge within max_dist in the triangle's own corner order, the earlier edge on a tie.
std::optional<IndexPair> pick_edge(Floats uvs, Indices tris, Indices hidden, double u, double v, double max_dist);
// Invariant: the last visible non-degenerate triangle containing the point, a point on an edge counts.
std::optional<std::array<std::uint32_t, 3>> pick_face(Floats uvs, Indices tris, Indices hidden, double u, double v);
// Invariant: answers ascend; vertex mode ignores hidden-only vertices, face mode needs all three corners in the box, edge mode takes the edges with both ends in it.
std::vector<std::uint32_t> box_verts(Floats uvs, Indices tris, Indices hidden, const Box& box, BoxMode mode);
// Invariant: answers the entries of visible that are not selected, in visible order, each once.
std::vector<std::uint32_t> invert(Indices visible, Indices selection);
// Invariant: answers ascend; every vertex of every island that holds a selected vertex.
std::vector<std::uint32_t> linked(Indices ids, Indices selection);
// Invariant: answers ascend triangle ids whose three corners are selected and which are not hidden.
std::vector<std::uint32_t> selected_tris(Indices tris, std::size_t vertex_count, Indices selection, Indices hidden);
std::vector<float> merge_at_centre(Floats uvs, Indices selection);
// Constraint: selected vertices within dist of each other, transitively, move to their mean; a dist below 1e-9 or NaN changes nothing.
std::vector<float> merge_by_distance(Floats uvs, Indices selection, double dist);
std::vector<float> align_sel(Floats uvs, Indices selection, Axis axis, Align to);
std::vector<float> snap_grid(Floats uvs, Indices selection, double step);
// Constraint: centre mode keeps the integer tile of a UV and snaps within it; an integer boundary snaps to the tile nearer zero.
std::vector<float> snap_pixels(Floats uvs, Indices selection, double width, double height, bool centre);
std::vector<float> clamp_tile(Floats uvs, Indices selection);

// Invariant: every edge of a visible triangle with both ends selected, as (lo, hi) with lo < hi, once, in order of first appearance.
std::vector<IndexPair> seams_in_selection(Indices tris, Indices selection, Indices hidden);
// Invariant: sources[k] is the vertex copied to the new vertex vertex_count + k; the first fan group of a seam vertex keeps its index and tris is the input with the new corners.
SplitPlan split_plan(std::size_t vertex_count, Indices tris, std::span<const IndexPair> seams);

}  // namespace fo4::nif::uv
