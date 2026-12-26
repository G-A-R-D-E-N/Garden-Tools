#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "fo4/archive/assets.hpp"
#include "fo4/environment/material_swap.hpp"
#include "fo4/material/material_file.hpp"
#include "fo4/nif/nif.hpp"

namespace fo4::nif {

enum class HealthSeverity : std::uint8_t { info, warning, error };

std::string_view health_severity_name(HealthSeverity severity) noexcept;

// Invariant: a limit of 0 means no limit is set and raises no row; the defaults are the commonly quoted figures for full and light plugins, and the archive limit has no default because it is disputed.
struct LoadOrderLimits {
  std::size_t full_plugins{254};
  std::size_t light_plugins{4096};
  std::size_t ba2_archives{0};
};

// Requires: plugins are passed in load order; asset_paths are the record asset paths of that plugin.
struct HealthPluginInput {
  std::string name;
  bool light{false};
  std::vector<std::string> masters;
  std::vector<std::string> asset_paths;
};

// Invariant: returns an empty string for a healthy texture and a failure text otherwise; an empty probe selects the built-in header and size check, so a fuller DDS scan plugs in here.
using DdsProbe = std::function<std::string(std::string_view path, std::span<const std::byte> bytes)>;

// Invariant: a per-plugin check limit of 0 checks every model, material and texture; models and materials share the model limit, and textures named inside them count against the texture limit.
struct HealthOptions {
  LoadOrderLimits limits;
  std::size_t max_examples{10};
  std::size_t max_nifs_per_plugin{500};
  std::size_t max_dds_per_plugin{500};
  DdsProbe dds_probe;
  // Constraint: called from the report thread before each plugin and once at the end with (plugins, plugins).
  std::function<void(std::size_t done, std::size_t total)> progress;
};

struct HealthRow {
  HealthSeverity severity{HealthSeverity::info};
  std::string code;
  std::string plugin;
  std::string message;
  std::size_t count{1};
  std::vector<std::string> examples;
};

struct LoadOrderCounts {
  std::size_t full_plugins{0};
  std::size_t light_plugins{0};
  std::size_t ba2_archives{0};
};

// Invariant: rows are sorted errors first, then warnings, then info; within a severity by load position of the plugin (load-order-wide rows first), then by code.
struct LoadOrderHealthReport {
  LoadOrderCounts counts;
  LoadOrderLimits limits;
  std::vector<HealthRow> rows;
  std::size_t errors{0};
  std::size_t warnings{0};
  std::size_t infos{0};
};

LoadOrderHealthReport build_load_order_report(std::span<const HealthPluginInput> plugins,
                                              const archive::AssetResolver& resolver,
                                              const HealthOptions& options = {});

}  // namespace fo4::nif

namespace fo4::nif {

enum class NifAuditSeverity { error, warning };

inline constexpr std::uint32_t k_nif_audit_no_block = 0xFFFFFFFFu;

struct NifAuditFinding {
  NifAuditSeverity severity{NifAuditSeverity::error};
  std::string_view rule;
  std::uint32_t block{k_nif_audit_no_block};
  std::string message;
};

inline constexpr std::string_view k_audit_root_count = "nif_root_count";
inline constexpr std::string_view k_audit_root_not_node = "root_not_node";
inline constexpr std::string_view k_audit_shape_outside_node = "shape_outside_node";
inline constexpr std::string_view k_audit_extra_ref = "extra_ref_out_of_range";
inline constexpr std::string_view k_audit_geometry_not_fo4 = "geometry_not_fo4";
inline constexpr std::string_view k_audit_shader_not_fo4 = "shader_not_fo4";
inline constexpr std::string_view k_audit_texture_slots = "texture_set_slot_count";
inline constexpr std::string_view k_audit_shader_name_space = "shader_name_whitespace";
inline constexpr std::string_view k_audit_texture_path_space = "texture_path_whitespace";
inline constexpr std::string_view k_audit_texture_path_absolute = "texture_path_absolute";
inline constexpr std::string_view k_audit_texture_path_parent = "texture_path_parent";
inline constexpr std::string_view k_audit_child_below_null = "child_reference_below_null";
inline constexpr std::string_view k_audit_child_duplicate = "child_duplicate";
inline constexpr std::string_view k_audit_child_cycle = "child_cycle";
inline constexpr std::string_view k_audit_child_multiple_parents = "child_multiple_parents";
inline constexpr std::string_view k_audit_child_outside = "child_reference_outside_table";
inline constexpr std::string_view k_audit_shape_reference = "shape_reference_out_of_range";
inline constexpr std::string_view k_audit_skin_data = "skin_data_reference";
inline constexpr std::string_view k_audit_skin_bone = "skin_bone_reference";
inline constexpr std::string_view k_audit_skin_reference = "shape_skin_reference_type";
inline constexpr std::string_view k_audit_multi_bound = "multi_bound_reference";
inline constexpr std::string_view k_audit_skin_bone_count = "skin_bone_count";
inline constexpr std::string_view k_audit_block_unreadable = "block_unreadable";

std::vector<NifAuditFinding> audit_nif(const NifFile& nif);

}

namespace fo4::nif {

std::vector<std::byte> fix_nif(const NifFile& nif);
std::vector<std::byte> fix_nif(const NifFile& nif, std::string_view check);

}

namespace fo4::nif {

// Invariant: word 2 holds bits 32-63, which is where the extract's GetFlagString table stops (below 0x40).
struct ShaderFlags {
  std::uint32_t word1{0};
  std::uint32_t word2{0};

  std::uint64_t value() const noexcept {
    return static_cast<std::uint64_t>(word1) | (static_cast<std::uint64_t>(word2) << 32U);
  }
};

std::size_t shader_flag_count() noexcept;
// Requires bit < shader_flag_count(); the name is the nif.xml bit name.
const char* shader_flag_name(std::size_t bit) noexcept;
std::vector<std::string> shader_flag_names(const ShaderFlags& flags);

struct WetnessParams {
  float spec_scale{0.0f};
  float spec_power{0.0f};
  float min_var{0.0f};
  float env_map_scale{0.0f};
  float fresnel_power{0.0f};
  float metalness{0.0f};
};

// Offset of every editable field in read order; the writer must write the fields it reads.
struct LightingFieldOffsets {
  std::size_t shader_type{0};
  std::size_t name{0};
  std::size_t flags{0};
  std::size_t uv{0};
  std::size_t texture_set{0};
  std::size_t emissive_color{0};
  std::size_t emissive_multiple{0};
  std::size_t root_material{0};
  std::size_t texture_clamp{0};
  std::size_t alpha{0};
  std::size_t refraction_strength{0};
  std::size_t smoothness{0};
  std::size_t specular_color{0};
  std::size_t specular_strength{0};
  std::size_t subsurface_rolloff{0};
  std::size_t rimlight_power{0};
  std::size_t backlight_power{0};
  std::size_t grayscale_to_palette_scale{0};
  std::size_t fresnel_power{0};
  std::size_t wetness{0};
  std::size_t tail{0};
  std::size_t end{0};
};

struct EffectFieldOffsets {
  std::size_t name{0};
  std::size_t flags{0};
  std::size_t uv{0};
  std::size_t source_texture{0};
  std::size_t clamp_bytes{0};
  std::size_t falloff{0};
  std::size_t base_color{0};
  std::size_t base_color_scale{0};
  std::size_t soft_falloff_depth{0};
  std::size_t env_map_scale{0};
  std::size_t end{0};
};

// Invariant: the ids are nif.xml's shader-type conditions and the names are the extract's material classes.
enum class LightingMaterialType : std::uint32_t {
  Default = 0,
  EnvMap = 1,
  SkinTint = 5,
  HairTint = 6,
  ParallaxOcc = 7,
  MultiLayerParallax = 11,
  Snow = 14,
  Eye = 16,
};

struct LightingShader {
  std::uint32_t block{0};
  std::uint32_t shader_type{0};
  std::string name;
  ShaderFlags flags;
  float uv_offset[2]{};
  float uv_scale[2]{};
  std::int32_t texture_set_ref{-1};
  std::vector<std::string> textures;
  float emissive_color[3]{};
  float emissive_multiple{0.0f};
  std::string root_material;
  bool has_root_material{false};
  std::uint32_t texture_clamp{0};
  float alpha{0.0f};
  float refraction_strength{0.0f};
  float smoothness{0.0f};
  float specular_color[3]{};
  float specular_strength{0.0f};
  float subsurface_rolloff{0.0f};
  float rimlight_power{0.0f};
  float backlight_power{0.0f};
  bool has_backlight{false};
  float grayscale_to_palette_scale{0.0f};
  bool has_grayscale_to_palette_scale{false};
  float fresnel_power{0.0f};
  WetnessParams wetness;
  bool has_wetness{false};

  // Invariant: per-type data is present only for the shader type that stores it.
  float env_map_scale{0.0f};
  std::uint8_t env_map_ssr{0};
  std::uint8_t env_map_wetness_ssr{0};
  bool has_env_map{false};
  float skin_tint[4]{};
  bool has_skin_tint{false};
  float hair_tint[3]{};
  bool has_hair_tint{false};
  float snow[4]{};
  bool has_snow{false};
  float parallax_occ[2]{};
  bool has_parallax_occ{false};
  float multi_layer_parallax[5]{};
  bool has_multi_layer_parallax{false};
  float eye_cubemap_scale{0.0f};
  float eye_left[3]{};
  float eye_right[3]{};
  bool has_eye{false};

  std::size_t tail_bytes{0};
  LightingFieldOffsets offsets;
};

struct EffectShader {
  std::uint32_t block{0};
  std::string name;
  ShaderFlags flags;
  float uv_offset[2]{};
  float uv_scale[2]{};
  std::string source_texture;
  std::uint8_t texture_clamp{0};
  std::uint8_t lighting_influence{0};
  std::uint8_t env_map_min_lod{0};
  std::uint8_t unused{0};
  float falloff_start_angle{0.0f};
  float falloff_stop_angle{0.0f};
  float falloff_start_opacity{0.0f};
  float falloff_stop_opacity{0.0f};
  float base_color[4]{};
  float base_color_scale{0.0f};
  float soft_falloff_depth{0.0f};
  std::vector<std::string> textures;
  float env_map_scale{0.0f};
  // Offset of the u32 length prefix of each texture slot, 0 when the block does not store it.
  std::size_t texture_at[5]{};
  EffectFieldOffsets offsets;
};

// Invariant: the blend values are the NiAlphaProperty enum, 0 one through 10 source alpha saturate.
enum class AlphaBlendMode : std::uint8_t {
  One = 0,
  Zero = 1,
  SourceColor = 2,
  InverseSourceColor = 3,
  DestinationColor = 4,
  InverseDestinationColor = 5,
  SourceAlpha = 6,
  InverseSourceAlpha = 7,
  DestinationAlpha = 8,
  InverseDestinationAlpha = 9,
  SourceAlphaSaturate = 10,
};

// Invariant: the test values are the NiAlphaProperty enum, 0 always through 7 never.
enum class AlphaTestFunction : std::uint8_t {
  Always = 0,
  Less = 1,
  Equal = 2,
  LessEqual = 3,
  Greater = 4,
  NotEqual = 5,
  GreaterEqual = 6,
  Never = 7,
};

// Invariant: 0xEC is the flags word the engine writes for a new alpha property.
constexpr std::uint16_t k_alpha_default_flags = 0xEC;

const char* alpha_blend_name(AlphaBlendMode mode) noexcept;
const char* alpha_test_name(AlphaTestFunction function) noexcept;
// Invariant: parsing accepts only the exact display names, so a typo cannot silently pick a neighbour mode.
std::optional<AlphaBlendMode> parse_alpha_blend(std::string_view name) noexcept;
std::optional<AlphaTestFunction> parse_alpha_test(std::string_view name) noexcept;

struct AlphaProperty {
  std::uint32_t block{0};
  std::string name;
  std::uint16_t flags{0};
  std::uint8_t threshold{0};
  // Invariant: the five decoded fields are flags bits 0, 1-4, 5-8, 9 and 10-12, so no caller shifts the word itself.
  bool blend_enabled{false};
  AlphaBlendMode source_blend{AlphaBlendMode::One};
  AlphaBlendMode destination_blend{AlphaBlendMode::One};
  bool test_enabled{false};
  AlphaTestFunction test_function{AlphaTestFunction::Always};
  std::size_t flags_at{0};
  std::size_t threshold_at{0};
  std::size_t end{0};
};

struct WaterFieldOffsets {
  std::size_t name{0};
  std::size_t flags{0};
  std::size_t uv{0};
  std::size_t water_flags{0};
  std::size_t end{0};
};

struct WaterShader {
  std::uint32_t block{0};
  std::string name;
  ShaderFlags flags;
  float uv_offset[2]{};
  float uv_scale[2]{};
  // Invariant: the water flags word has no published field split, so it is kept raw.
  std::uint32_t water_flags{0};
  WaterFieldOffsets offsets;
};

struct SkyFieldOffsets {
  std::size_t name{0};
  std::size_t flags{0};
  std::size_t uv{0};
  std::size_t filename{0};
  std::size_t sky_object_type{0};
  std::size_t end{0};
};

struct SkyShader {
  std::uint32_t block{0};
  std::string name;
  ShaderFlags flags;
  float uv_offset[2]{};
  float uv_scale[2]{};
  std::string filename;
  // Invariant: the sky object value is stored raw because its enumerants are unpublished.
  std::uint32_t sky_object_type{0};
  SkyFieldOffsets offsets;
};

LightingShader read_lighting_shader(const NifFile& nif, std::uint32_t block);
EffectShader read_effect_shader(const NifFile& nif, std::uint32_t block);
AlphaProperty read_alpha(const NifFile& nif, std::uint32_t block);
WaterShader read_water_shader(const NifFile& nif, std::uint32_t block);
SkyShader read_sky_shader(const NifFile& nif, std::uint32_t block);

}  // namespace fo4::nif

namespace fo4::nif {

struct TextureSlot {
  std::size_t slot{0};
  std::string path;
};

// Invariant: inspect, geometry and the tree read the same shapes through read_shape, so a shape that parses there parses here.
struct InspectShape {
  std::string name;
  std::size_t verts{0};
  std::size_t tris{0};
  bool skinned{false};
  std::string material;
  std::vector<TextureSlot> textures;
  bool tangents{false};
  std::optional<AlphaProperty> alpha;
  std::optional<EffectShader> effect;
  std::optional<SegmentTable> segments;
};

struct InspectReport {
  bool fo4{false};
  bool has_bsx{false};
  bool has_collision{false};
  std::optional<std::uint32_t> bsx_flags;
  std::vector<ScannedConnectPoint> connect_points;
  std::vector<ScannedConnectChildren> connect_children;
  std::vector<InspectShape> shapes;
};

// Invariant: rigid shapes hold root-space verts and normals; billboards hold local verts plus world; skinned shapes hold bind-space verts.
struct GeometryShape {
  std::uint32_t block{0};
  std::string name;
  Transform world;
  std::vector<float> verts;
  std::vector<std::uint16_t> tris;
  std::vector<float> normals;
  std::vector<float> uvs;
  std::vector<float> uvs2;
  std::vector<TextureSlot> textures;
  bool skinned{false};
  bool billboard{false};
  std::int32_t billboard_mode{0};
  std::string material;
  std::string shader_kind;
  std::int32_t shader_ref{-1};
  bool hidden{false};
  std::vector<float> colors;
  std::optional<AlphaProperty> alpha;
  std::optional<EffectShader> effect;
  // Invariant: the skin is either empty or complete, with four weight and four bone index slots per vertex and one bone entry per skin bone.
  std::vector<float> weights;
  std::vector<std::uint8_t> bone_indices;
  std::vector<Bone> bones;
};

struct GeometryReport {
  bool fo4{false};
  std::vector<GeometryShape> shapes;
};

struct VerifyFaults {
  std::string first;
  std::size_t count{0};

  void add(std::string fault) {
    if (count++ == 0) first = std::move(fault);
  }
};

// Invariant: a check with an empty failure passed; the name is the report key a caller must not rename, fixable means fix_nif repairs its failures, and faults counts every one found, not only the one failure names.
struct VerifyCheck {
  std::string name;
  std::string failure;
  bool fixable{false};
  std::size_t faults{0};
};

inline VerifyCheck verify_check(std::string name, VerifyFaults found, bool fixable = false) {
  return {std::move(name), std::move(found.first), fixable, found.count};
}

struct VerifyReport {
  std::vector<VerifyCheck> checks;

  std::size_t failed() const noexcept;
};

// Invariant: the probe takes a leaf file name and returns false only for a file that exists beside the NIF but cannot be read; without a probe the sidecar check passes unjudged.
using SidecarProbe = std::function<bool(std::string_view file_name)>;

// Invariant: value's alternative must match the widget tag in type; an int takes a float or a uint32.
struct TreeFlag {
  std::string key;
  std::string label;
  bool on{false};
};

using TreeValue = std::variant<std::string, float, std::vector<float>, std::vector<TreeFlag>, bool, std::uint32_t>;

struct TreeField {
  std::string key;
  std::string label;
  std::string type;
  TreeValue value;
};

struct TreeBlock {
  std::uint32_t id{0};
  std::string type;
  std::string name;
  // Constraint: group must be one of Nodes, Shapes, Collision or Extra; the editor renders no other group.
  std::string group;
  std::string cat;
  std::vector<TreeField> fields;
};

struct NifTree {
  bool fo4{false};
  std::vector<TreeBlock> blocks;
};

InspectReport inspect_nif(const NifFile& nif);
GeometryReport geometry_nif(const NifFile& nif);
VerifyReport verify_nif(const NifFile& nif, const SidecarProbe& sidecar_readable = {});
// Requires every block to appear exactly once, ordered by block index.
NifTree describe_nif(const NifFile& nif);

// Invariant: a material path is a .bgsm reference, compared without regard to case.
bool is_bgsm_path(std::string_view path);
// Invariant: the name is the BSShaderMaterial::Feature label for the id, and "Unknown" past the last named type.
std::string_view lighting_type_name(std::uint32_t shader_type) noexcept;

}  // namespace fo4::nif

namespace fo4::material {

enum class AlphaMode : std::uint8_t { opaque, test, blend };

// Invariant: the slot indexes are the lighting texture-set layout for every shader kind, so a BGEM base texture lands in slot 0.
inline constexpr std::size_t k_resolved_texture_slots = 10;
inline constexpr std::size_t k_slot_diffuse = 0;
inline constexpr std::size_t k_slot_normal = 1;
inline constexpr std::size_t k_slot_glow = 2;
inline constexpr std::size_t k_slot_greyscale = 3;
inline constexpr std::size_t k_slot_envmap = 4;
inline constexpr std::size_t k_slot_envmask = 5;
inline constexpr std::size_t k_slot_smooth_spec = 7;

// Constraint: UNVERIFIED default threshold when nothing names one.
inline constexpr std::uint8_t k_default_alpha_threshold = 128;

struct ResolvedMaterial {
  enum class Source : std::uint8_t { nif_only, bgsm, bgem };

  Source source{Source::nif_only};
  std::string nif_material_path;
  std::string material_path;
  std::array<std::string, k_resolved_texture_slots> textures;
  AlphaMode alpha_mode{AlphaMode::opaque};
  std::uint8_t alpha_threshold{k_default_alpha_threshold};
  nif::AlphaBlendMode blend_src{nif::AlphaBlendMode::SourceAlpha};
  nif::AlphaBlendMode blend_dst{nif::AlphaBlendMode::InverseSourceAlpha};
  float alpha{1.0F};
  bool two_sided{false};
  bool has_glow{false};
  bool has_wet{false};
  std::array<float, 2> uv_offset{0.0F, 0.0F};
  std::array<float, 2> uv_scale{1.0F, 1.0F};
  Color3 emissive;
  float emissive_mult{0.0F};
  bool swapped{false};
  std::optional<float> color_remapping_index;
  std::vector<std::string> warnings;
  // Constraint: alpha_mode names one mode, so a surface that blends and tests keeps the test here.
  bool alpha_test{false};
  bool emits{false};
  float smoothness{0.0F};
  std::optional<std::uint32_t> tile_flags;
};

// Requires shape from read_shapes or read_shape on the same nif; unreadable shaders and materials end up in warnings, not exceptions.
ResolvedMaterial resolve_material(const nif::NifFile& file, const nif::Shape& shape, const archive::AssetResolver& assets);

// Invariant: re-resolves from the NIF with the replacement, returns false when the original does not match rm.nif_material_path.
bool apply_material_swap(ResolvedMaterial& rm, const nif::NifFile& file, const nif::Shape& shape,
                         const archive::AssetResolver& assets, const env::MaterialSubstitution& substitution);
bool apply_material_swap(ResolvedMaterial& rm, const nif::NifFile& file, const nif::Shape& shape,
                         const archive::AssetResolver& assets, std::span<const env::MaterialSubstitution> substitutions);

}  // namespace fo4::material

namespace fo4::nif {

std::vector<VerifyCheck> lint_checks(const NifFile& nif, const std::vector<Shape>& shapes,
                                     const SidecarProbe& sidecar_readable = {});

}
