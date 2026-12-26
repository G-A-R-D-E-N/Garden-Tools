#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "fo4/nif/nif.hpp"
#include "fo4/nif/skin/skin.hpp"
#include "fo4/nif/structure.hpp"

namespace fo4::nif {

inline constexpr std::string_view k_customization_remap_name = "CustomizationRemapData";
inline constexpr std::string_view k_customization_remap_new_bones_name = "CustomizationRemapNewBonesData";
inline constexpr std::size_t k_remap_record_bytes = 12;
inline constexpr std::size_t k_remap_new_bone_bytes = 208;
inline constexpr std::size_t k_remap_new_bone_name_bytes = 16;
inline constexpr std::size_t k_remap_new_bone_matrix_at = 0x90;

struct RemapRecord {
  std::array<float, 4> weight{};
  std::array<std::uint8_t, 4> bone{};
};

struct RemapNewBone {
  std::array<std::byte, k_remap_new_bone_bytes> raw{};
};

struct CustomizationRemap {
  std::int32_t remap_block{-1};
  std::int32_t new_bones_block{-1};
  std::vector<RemapRecord> records;
  std::vector<RemapNewBone> new_bones;
};

std::string remap_new_bone_name(const RemapNewBone& bone);
std::array<float, 16> remap_new_bone_matrix(const RemapNewBone& bone);
void set_remap_new_bone_matrix(RemapNewBone& bone, const std::array<float, 16>& matrix);

CustomizationRemap read_customization_remap(const NifFile& nif, std::uint32_t shape);

std::vector<std::byte> write_customization_remap(const NifFile& nif, std::uint32_t shape,
                                                 const CustomizationRemap& remap);

std::vector<std::byte> create_customization_remap(const NifFile& nif, std::uint32_t shape,
                                                  const CustomizationRemap& remap);

std::vector<std::string> validate_customization_remap(const CustomizationRemap& remap, std::size_t skin_bone_count,
                                                      std::size_t vertex_count);

std::vector<RemapRecord> reindex_remap_records(std::span<const RemapRecord> records,
                                               std::span<const std::int32_t> source_of_vertex);

}

namespace fo4::nif {

struct FaceBoneAxes {
  float position[3]{};
  float rotation[3]{};
  float scale[3]{};
};

struct FaceBoneLimit {
  std::string bone;
  FaceBoneAxes minima;
  FaceBoneAxes maxima;
};

struct FaceBoneRegion {
  std::uint32_t id{0};
  std::vector<FaceBoneLimit> bones;
};

struct FaceBoneMorph {
  std::uint32_t region{0};
  std::array<float, 7> values{};
};

// Requires the humanrace facial bone region JSON array (ID, BonesA with Bone, Minima, Maxima); throws std::invalid_argument otherwise.
std::vector<FaceBoneRegion> parse_face_bone_regions(std::string_view json);

// Requires a skinned tri-shape at shape_block in rig (a _facebones.nif) whose vertex count matches positions (3 floats each) and a skeleton NIF naming the face bone parents; throws std::invalid_argument otherwise.
// Invariant: value times intensity per axis is v >= 0 ? v * max : -v * min; the bone local gets translation += R * position, R = R * Rx(-rx) * Ry(-ry) * Rz(-rz) in degrees, then R = R * diag(1 + scale); regions and morphs accumulate in order; regions or bones the tables or rig lack are skipped.
// Invariant: a vertex moves by the sum over its weights of (new minus rest bone world times bone data) applied to the position; nullopt means no bone moved.
std::optional<std::vector<float>> apply_face_bones(const NifFile& rig, std::uint32_t shape_block, const NifFile& skeleton,
                                                   std::span<const FaceBoneRegion> regions,
                                                   std::span<const FaceBoneMorph> morphs, float intensity,
                                                   std::span<const float> positions);

}  // namespace fo4::nif

namespace fo4::nif {

// Requires a tri-shape block and 3 floats per vertex; throws std::invalid_argument otherwise.
// Invariant: only the position bytes change (half precision rounds to even); normals, tangents, bitangent X, UVs, skin and the bounding sphere stay as stored.
std::vector<std::byte> write_shape_positions(const NifFile& nif, std::uint32_t block, std::span<const float> positions);

struct MorphNormalField {
  int size{0};
  std::vector<float> base;
  std::vector<float> morphed;
};

// Requires 3 floats per vertex in base and morphed, 2 per vertex in uvs, and tris indexing them; throws std::invalid_argument otherwise.
// Invariant: texel (x, y) samples UV ((x + 0.5) / size, (y + 0.5) / size) and holds the base and morphed unit surface normals there (angle weighted vertex normals, vertices welded by base position, interpolated across the triangle); a texel no triangle covers holds zeros.
MorphNormalField rasterize_morph_normals(std::span<const float> base, std::span<const float> morphed, std::span<const float> uvs,
                                         std::span<const std::uint16_t> tris, int size);

// Invariant: sets vertex descriptor bit 41 on every tri-shape, the bit every shape of a vanilla FaceGeom NIF carries and base head NIFs lack.
std::vector<std::byte> mark_facegen_shapes(const NifFile& nif);

}  // namespace fo4::nif

namespace fo4::nif {

struct OsdOffset {
  std::uint16_t vertex{0};
  std::array<float, 3> delta{0.0f, 0.0f, 0.0f};
};

struct OsdDataSet {
  std::string name;
  std::vector<OsdOffset> offsets;
};

struct OsdFile {
  std::uint32_t version{0};
  std::vector<OsdDataSet> sets;

  const OsdDataSet* find(std::string_view name) const;
};

OsdFile parse_osd(std::span<const std::byte> bytes);

struct OspData {
  std::string name;
  std::string target;
  bool local{false};
  std::string file;
  std::string name_in_file;
  bool legacy_bsd{false};
};

struct OspSlider {
  std::string name;
  bool invert{false};
  bool hidden{false};
  bool zap{false};
  bool uv{false};
  float small_value{0.0f};
  float big_value{0.0f};
  std::vector<OspData> data;
};

struct OspShape {
  std::string name;
  std::string target;
  std::string data_folder;
};

struct OspSet {
  std::string name;
  std::string data_folder;
  std::string source_file;
  std::string output_path;
  std::string output_file;
  std::vector<OspShape> shapes;
  std::vector<OspSlider> sliders;

  const OspSlider* find_slider(std::string_view name) const;
  const OspShape* find_shape(std::string_view name) const;
};

struct OspFile {
  std::uint32_t version{0};
  std::vector<OspSet> sets;

  const OspSet* find_set(std::string_view name) const;
};

OspFile parse_osp(std::string_view text);

const OsdDataSet* find_osd_diff(const OsdFile& osd, std::string_view osd_file_name, const OspSet& set,
                                std::string_view slider_name, std::string_view shape_name);

std::optional<std::string> apply_osd_diff(std::span<float> positions, const OsdDataSet& diff, float weight);

std::vector<std::byte> apply_osd_to_shape(const NifFile& nif, std::uint32_t block, const OsdDataSet& diff, float weight,
                                          std::size_t* moved = nullptr);

}

namespace fo4::nif {

struct JoinRequest {
  std::vector<std::uint32_t> blocks;
};

struct JoinReport {
  std::uint32_t target{0};
  std::vector<std::uint32_t> removed;
  std::size_t vertices_before{0};
  std::size_t vertices_after{0};
  std::size_t triangles_before{0};
  std::size_t triangles_after{0};
};

std::vector<std::byte> join_shapes(const NifFile& nif, const JoinRequest& request, JoinReport* report = nullptr);

struct SeparateRequest {
  std::uint32_t block{0};
  std::vector<std::vector<std::uint32_t>> groups;
};

struct SeparateReport {
  std::vector<std::uint32_t> blocks;
};

std::vector<std::byte> separate_shape(const NifFile& nif, const SeparateRequest& request,
                                      SeparateReport* report = nullptr);

std::vector<std::byte> separate_by_bone(const NifFile& nif, std::uint32_t block, SeparateReport* report = nullptr);

}

namespace fo4::nif {

struct ShapeMeshData {
  std::uint64_t vertex_desc{0};
  std::vector<std::byte> vertices;
  std::vector<std::uint16_t> indices;
};

std::optional<ShapeMeshData> read_shape_mesh(const NifFile& nif, std::uint32_t block);

std::optional<ShapeMeshData> read_first_shape_mesh(const NifFile& nif);

}

namespace fo4::nif {

enum class ModelOp : std::uint8_t {
  extrude_faces,
  bridge_loops,
  knife_plane,
  cut_loop,
  bevel_edges,
};

struct ModelOpRequest {
  ModelOp op{ModelOp::extrude_faces};
  std::uint32_t block{0};
  std::vector<std::uint32_t> tris;
  float distance{0.0f};
  std::vector<std::uint32_t> loop_a;
  std::vector<std::uint32_t> loop_b;
  std::array<float, 3> normal{0.0f, 0.0f, 1.0f};
  float offset{0.0f};
  std::vector<std::pair<std::uint32_t, std::uint32_t>> edges;
  float width{0.0f};
};

struct ModelOpReport {
  std::size_t vertices_before{0};
  std::size_t vertices_after{0};
  std::size_t triangles_before{0};
  std::size_t triangles_after{0};
  std::size_t triangles_added{0};
  std::size_t degenerate_dropped{0};
};

std::optional<ModelOp> parse_model_op(std::string_view name);
const char* model_op_name(ModelOp op) noexcept;

std::vector<std::byte> apply_model_op(const NifFile& nif, const ModelOpRequest& request,
                                      ModelOpReport* report = nullptr);

}

namespace fo4::nif {

enum class ShapeOp : std::uint8_t {
  recalc_normals,
  recalc_tangents,
  flip_normals,
  flip_winding,
  apply_transform,
  refresh_bounds,
  weld_vertices,
  remove_degenerate_triangles,
  remove_unused_vertices,
  simplify,
  sanitize,
  normalize_weights,
  limit_influences,
  prune_weights,
  copy_weights,
};

struct ShapeOpRequest {
  ShapeOp op{ShapeOp::recalc_normals};
  std::vector<std::uint32_t> blocks;
  float crease_degrees{180.0f};
  float ratio{0.5f};
  std::uint32_t max_influences{4};
  float prune_threshold{0.0f};
  std::optional<std::uint32_t> source_block;
};

struct ShapeOpReport {
  std::vector<std::uint32_t> changed;
  std::vector<std::string> skipped;
  std::vector<std::string> warnings;
  std::size_t vertices_before{0};
  std::size_t vertices_after{0};
  std::size_t triangles_before{0};
  std::size_t triangles_after{0};
  float max_error{0.0f};
  std::size_t vertices_changed{0};
  float max_weight_change{0.0f};
};

bool is_mesh_shape_op(ShapeOp op) noexcept;

std::optional<ShapeOp> parse_shape_op(std::string_view name);
const char* shape_op_name(ShapeOp op) noexcept;

std::vector<std::byte> apply_shape_op(const NifFile& nif, const ShapeOpRequest& request,
                                      ShapeOpReport* report = nullptr);

}

namespace fo4::nif {

struct NamedOsd {
  std::string name;
  const OsdFile* file{nullptr};
};

// Requires: osd and osd_name are set together; any pointer left null means that source is not offered.
struct SliderSources {
  const OspSet* osp{nullptr};
  const OsdFile* osd{nullptr};
  std::string osd_name;
  const TriFile* tri{nullptr};
  std::vector<NamedOsd> more_osd;
};

struct SliderWeight {
  std::string name;
  float weight{0.0f};
};

struct SliderInfo {
  std::string name;
  std::string source;
  std::vector<std::string> shapes;
  float small_value{0.0f};
  float big_value{0.0f};
  std::string kind{"morph"};
  bool invert{false};
  bool hidden{false};
  std::string refusal;
};

struct ShapeChange {
  std::uint32_t block{0};
  std::string name;
  std::size_t moved{0};
  float max_move{0.0f};
  std::array<float, 3> before_min{};
  std::array<float, 3> before_max{};
  std::array<float, 3> after_min{};
  std::array<float, 3> after_max{};
  std::size_t uv_moved{0};
  std::size_t zapped_vertices{0};
  std::size_t removed_triangles{0};
  std::size_t vertices_after{0};
};

struct SliderResult {
  std::vector<std::byte> bytes;
  std::vector<ShapeChange> shapes;
};

std::vector<SliderInfo> list_sliders(const NifFile& nif, const SliderSources& sources);

// Requires: each weight in 0 to 1 and a known slider that moves a shape; otherwise std::invalid_argument.
// Invariant: an invert slider applies 1 - weight; morph, then uv, then zap sliders run, so no zap shifts another slider's vertex numbers.
// Constraint: a zap above 0.5 removes faces using a zapped vertex; a plain BSTriShape drops unused vertices, other shapes keep counts with faces collapsed.
SliderResult apply_sliders(const NifFile& nif, const SliderSources& sources, std::span<const SliderWeight> weights);

// Invariant: empty blocks means every tri-shape of the outfit, and the input bytes are never changed.
SliderResult conform_outfit(std::span<const std::byte> reference_nif, std::uint32_t reference_block,
                            std::span<const std::byte> outfit_nif, std::span<const std::uint32_t> blocks,
                            const ConformOptions& options);

struct PresetValue {
  std::string name;
  std::optional<float> small_value;
  std::optional<float> big_value;
};

struct SliderPreset {
  std::string name;
  std::string set;
  std::vector<std::string> groups;
  std::vector<PresetValue> values;
};

enum class PresetSize : std::uint8_t { big, small };

// Requires: a BodySlide SliderPresets document; anything else throws parse_error.
std::vector<SliderPreset> parse_slider_presets(std::string_view xml);
std::string write_slider_presets(std::span<const SliderPreset> presets);
// Invariant: a preset with the same name is replaced in place, so saving twice never repeats it.
void put_slider_preset(std::vector<SliderPreset>& presets, SliderPreset preset);
SliderPreset preset_from_weights(std::string name, std::string set, std::span<const SliderWeight> weights,
                                 PresetSize size);
// Invariant: each slider keeps the size it was given in, so a preset saved with both sizes never loses one of them.
// Requires: weights in 0 to 1 and a name; otherwise std::invalid_argument.
SliderPreset preset_from_sizes(std::string name, std::string set, std::span<const SliderWeight> small,
                               std::span<const SliderWeight> big);

struct PresetWeights {
  std::vector<SliderWeight> weights;
  std::vector<std::string> unknown;
  std::vector<std::string> skipped;
};

// Invariant: each usable slider takes the preset percent of the chosen size, else the other size, else the .osp default.
// Requires: preset values in 0 to 100; otherwise std::invalid_argument.
PresetWeights preset_weights(const NifFile& nif, const SliderSources& sources, const SliderPreset* preset,
                             PresetSize size);

struct CategorySlider {
  std::string name;
  std::string display_name;
};

struct SliderCategory {
  std::string name;
  bool hidden{false};
  std::vector<CategorySlider> sliders;
};

// Requires: a BodySlide SliderCategories document; anything else throws parse_error.
std::vector<SliderCategory> parse_slider_categories(std::string_view xml);
// Invariant: a category already in into gains the sliders it lacks; its hidden flag and first non-empty display names win.
void merge_slider_categories(std::vector<SliderCategory>& into, std::vector<SliderCategory> more);

struct SetBuildPlan {
  std::string set;
  std::string source_nif;
  std::vector<std::string> osd_files;
  std::string output_nif;
};

// Invariant: source_nif and osd_files are relative to ShapeData and output_nif to Data, all with '/' separators.
// Requires: relative paths that stay inside their folder; otherwise std::invalid_argument.
SetBuildPlan plan_set_build(const OspSet& set);

}
