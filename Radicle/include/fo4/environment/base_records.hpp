#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

#include "fo4/environment/environment.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/plugin/navmesh_structure.hpp"

namespace fo4::env {

struct LightFlagInfo {
  bool can_be_carried{false};
  bool flicker{false};
  bool off_by_default{false};
  bool pulse{false};
  bool shadow_spotlight{false};
  bool shadow_hemisphere{false};
  bool shadow_omnidirectional{false};
  bool nonshadow_spotlight{false};
  bool non_specular{false};
  bool attenuation_only{false};
  bool nonshadow_box{false};
  bool ignore_roughness{false};
  bool no_rim_lighting{false};
  bool ambient_only{false};
  bool is_spot{false};
  bool casts_shadows{false};
};

LightFlagInfo describe_light_flags(std::uint32_t flags);

struct LightData {
  std::int32_t time{0};
  std::uint32_t radius{0};
  ByteColor color;
  std::uint32_t flags{0};
  float falloff_exponent{0.0f};
  float fov{0.0f};
  float near_clip{0.0f};
  float flicker_period{0.0f};
  float flicker_intensity_amplitude{0.0f};
  float flicker_movement_amplitude{0.0f};
  float constant{0.0f};
  float scalar{0.0f};
  std::optional<float> exponent;
  std::optional<float> god_rays_near_clip;
  std::optional<std::uint32_t> value;
  std::optional<float> weight;
  LightFlagInfo flag_info() const { return describe_light_flags(flags); }
};

struct LightRecordData {
  std::optional<LightData> data;
  std::optional<float> fade;
  std::optional<std::string_view> gobo;
  std::optional<FormKey> lens;
  std::optional<FormKey> god_rays;
};

struct AddOnNodeData {
  std::optional<std::uint32_t> node_index;
  std::optional<FormKey> light;
  std::optional<std::string_view> model;
  std::optional<std::uint16_t> master_particle_cap;
  std::optional<std::uint16_t> flags;
};

struct BendableSplineData {
  std::optional<float> default_tiles;
  std::optional<std::uint16_t> default_slices;
  std::optional<bool> tiles_relative_to_length;
  std::optional<std::array<float, 3>> default_color;
  std::optional<float> wind_sensibility;
  std::optional<float> wind_flexibility;
  std::optional<FormKey> texture;
};

struct ClimateWeather {
  FormKey weather;
  std::int32_t chance{0};
  FormKey global;
};

struct ClimateTiming {
  std::uint8_t sunrise_begin{0};
  std::uint8_t sunrise_end{0};
  std::uint8_t sunset_begin{0};
  std::uint8_t sunset_end{0};
  std::uint8_t volatility{0};
  std::uint8_t moons_phase_length{0};
  float sunrise_begin_hours() const { return sunrise_begin * (1.0f / 6.0f); }
  float sunrise_end_hours() const { return sunrise_end * (1.0f / 6.0f); }
  float sunset_begin_hours() const { return sunset_begin * (1.0f / 6.0f); }
  float sunset_end_hours() const { return sunset_end * (1.0f / 6.0f); }
  std::uint8_t days_per_phase() const { return moons_phase_length & 0x3Fu; }
  bool uses_secunda() const { return (moons_phase_length & 0x40u) != 0; }
  bool uses_masser() const { return (moons_phase_length & 0x80u) != 0; }
  std::optional<std::uint8_t> moon_phase(std::uint32_t days_passed) const {
    const std::uint32_t days = days_per_phase();
    if (days == 0) return std::nullopt;
    return static_cast<std::uint8_t>((days_passed % (days * 8u)) / days);
  }
  float volatility_hold_hours(float multiplier, float duration_min, float duration_max) const {
    const float scaled = std::clamp(volatility * multiplier, 0.0f, 255.0f);
    return std::max(0.1f, (duration_max - duration_min) * (255.0f - scaled) / 255.0f + duration_min);
  }
};

struct ClimateData {
  std::vector<ClimateWeather> weathers;
  std::optional<std::string_view> sun_texture;
  std::optional<std::string_view> sun_glare_texture;
  std::optional<ClimateTiming> timing;
};

enum class WeatherColorGroup : std::uint8_t {
  sky_upper, fog_near, unknown, ambient, sunlight, sun, stars, sky_lower, horizon, effect_lighting,
  cloud_lod_diffuse, cloud_lod_ambient, fog_far, sky_statics, water_multiplier, sun_glare, moon_glare,
  fog_near_high, fog_far_high,
};

inline constexpr std::size_t k_weather_day = 1;

struct WeatherColors {
  std::size_t times{0};
  std::size_t groups{0};
  std::span<const std::byte> raw;

  std::optional<ByteColor> color(WeatherColorGroup group, std::size_t time) const noexcept;
};

struct WeatherParameters {
  std::uint8_t wind_speed{0};
  std::uint8_t transition_delta{0};
  std::uint8_t sun_glare{0};
  std::uint8_t sun_damage{0};
  std::uint8_t precipitation_begin{0};
  std::uint8_t precipitation_end{0};
  std::uint8_t lightning_begin{0};
  std::uint8_t lightning_end{0};
  std::uint8_t lightning_frequency{0};
  std::uint8_t flags{0};
  ByteColor lightning_color;
  std::uint8_t visual_effect_begin{0};
  std::uint8_t visual_effect_end{0};
  std::uint8_t wind_direction{0};
  std::uint8_t wind_direction_range{0};
  std::optional<std::uint8_t> wind_turbulence;
};

inline constexpr std::size_t k_weather_cloud_layers = 32;

struct WeatherAmbient {
  std::array<ByteColor, 6> directional{};
  std::optional<ByteColor> specular;
  std::optional<float> fresnel;
};

struct WeatherSoundRow {
  FormKey sound;
  std::uint32_t type{0};
};

struct WeatherMagicSlot {
  FormKey spell;
  std::optional<float> threshold;
};

struct WeatherMagic {
  WeatherMagicSlot lightning_strike;
  WeatherMagicSlot weather_activate;
};

struct WeatherData {
  std::optional<WeatherColors> colors;
  std::vector<float> fog_distances;
  std::optional<WeatherParameters> parameters;
  std::array<std::optional<std::string_view>, k_weather_cloud_layers> cloud_textures{};
  std::optional<std::array<std::uint8_t, k_weather_cloud_layers>> cloud_speed_x;
  std::optional<std::array<std::uint8_t, k_weather_cloud_layers>> cloud_speed_y;
  std::size_t cloud_color_layers{0};
  std::size_t cloud_color_times{0};
  std::span<const std::byte> cloud_colors;
  std::vector<float> cloud_alphas;
  std::optional<std::uint32_t> disabled_cloud_layers;
  std::optional<FormKey> precipitation;
  std::vector<WeatherAmbient> ambient;
  std::optional<std::uint32_t> max_cloud_layers;
  std::optional<FormKey> visual_effect;
  std::vector<float> nam4;
  std::vector<WeatherSoundRow> sounds;
  std::vector<FormKey> sky_statics;
  std::vector<FormKey> image_spaces;
  std::vector<FormKey> god_rays;
  std::optional<FormKey> sun_glare_lens;
  std::optional<std::string_view> aurora_model;
  std::optional<WeatherMagic> magic;
  std::optional<float> volatility_mult;
  std::optional<float> visibility_mult;
};

struct StaticPlacement {
  std::array<float, 3> position{};
  std::array<float, 3> rotation{};
  float scale{0.0f};
};

struct StaticCollectionPart {
  FormKey static_record;
  std::vector<StaticPlacement> placements;
};

// STAT MNAM: up to four 260-byte slots, each a NUL-terminated mesh path followed by unused bytes (xEdit wbDefinitionsFO4.pas).
inline constexpr std::size_t k_distant_lod_levels = 4;

struct StaticDistantLod {
  std::size_t levels{0};
  std::array<std::optional<std::string_view>, k_distant_lod_levels> meshes{};
};

struct WaterNoiseLayer {
  float wind_direction{0.0f};
  float wind_speed{0.0f};
  float amplitude_scale{0.0f};
  float uv_scale{0.0f};
  float noise_falloff{0.0f};
};

// WATR DNAM through Interior Specular Power and the noise layers; the silt and reflection tail is optional.
struct WaterVisual {
  float fog_depth_amount{0.0f};
  ByteColor fog_shallow_color;
  ByteColor fog_deep_color;
  float fog_color_shallow_range{0.0f};
  float fog_color_deep_range{0.0f};
  float fog_shallow_alpha{0.0f};
  float fog_deep_alpha{0.0f};
  float fog_alpha_shallow_range{0.0f};
  float fog_alpha_deep_range{0.0f};
  ByteColor fog_underwater_color;
  float fog_underwater_amount{0.0f};
  float fog_underwater_near{0.0f};
  float fog_underwater_far{0.0f};
  float normal_magnitude{0.0f};
  float shallow_normal_falloff{0.0f};
  float deep_normal_falloff{0.0f};
  float reflectivity_amount{0.0f};
  float fresnel_amount{0.0f};
  float surface_effect_falloff{0.0f};
  float displacement_force{0.0f};
  float displacement_velocity{0.0f};
  float displacement_falloff{0.0f};
  float displacement_dampener{0.0f};
  float displacement_starting_size{0.0f};
  ByteColor reflection_color;
  float sun_specular_power{0.0f};
  float sun_specular_magnitude{0.0f};
  float sun_sparkle_power{0.0f};
  float sun_sparkle_magnitude{0.0f};
  float interior_specular_radius{0.0f};
  float interior_specular_brightness{0.0f};
  float interior_specular_power{0.0f};
  std::array<WaterNoiseLayer, 3> noise{};
  std::optional<float> silt_amount;
  std::optional<ByteColor> silt_light_color;
  std::optional<ByteColor> silt_dark_color;
  std::optional<bool> screen_space_reflections;
};

struct WaterData {
  std::optional<std::uint8_t> flags;
  std::optional<WaterVisual> visual;
  std::array<std::optional<std::string_view>, 3> noise_textures{};
  std::optional<std::array<float, 3>> linear_velocity;
  std::optional<std::array<float, 3>> angular_velocity;
};

struct MagicEffectRow {
  FormKey effect;
  float magnitude{0.0f};
  std::uint32_t area{0};
  std::uint32_t duration{0};
  bool conditional{false};
};

struct LocationSpecialRef {
  FormKey ref_type;
  FormKey reference;
  std::optional<FormKey> location;
  std::int16_t grid_x{0};
  std::int16_t grid_y{0};
  bool added{false};
  bool removed{false};
};

struct LocationRefTypesData {
  std::vector<LocationSpecialRef> special_refs;
  std::vector<FormKey> removed_refs;
};

enum class ImadScalarCurve : std::uint8_t {
  blur_radius = 0,
  double_vision_strength = 1,
  radial_blur_strength = 2,
  radial_blur_ramp_up = 3,
  radial_blur_start = 4,
  radial_blur_ramp_down = 5,
  radial_blur_down_start = 6,
  dof_strength = 7,
  dof_distance = 8,
  dof_range = 9,
  dof_vignette_radius = 10,
  dof_vignette_strength = 11,
  motion_blur_strength = 12,
  hdr_eye_adapt_speed_mult = 13,
  hdr_eye_adapt_speed_add = 14,
  hdr_bloom_blur_radius_mult = 15,
  hdr_bloom_blur_radius_add = 16,
  hdr_bloom_threshold_mult = 17,
  hdr_bloom_threshold_add = 18,
  hdr_bloom_scale_mult = 19,
  hdr_bloom_scale_add = 20,
  hdr_target_lum_min_mult = 21,
  hdr_target_lum_min_add = 22,
  hdr_target_lum_max_mult = 23,
  hdr_target_lum_max_add = 24,
  hdr_sunlight_scale_mult = 25,
  hdr_sunlight_scale_add = 26,
  hdr_sky_scale_mult = 27,
  hdr_sky_scale_add = 28,
  hdr_unused_8_mult = 29,
  hdr_unused_8_add = 30,
  hdr_unused_9_mult = 31,
  hdr_unused_9_add = 32,
  hdr_unused_10_mult = 33,
  hdr_unused_10_add = 34,
  hdr_unused_11_mult = 35,
  hdr_unused_11_add = 36,
  hdr_unused_12_mult = 37,
  hdr_unused_12_add = 38,
  hdr_unused_13_mult = 39,
  hdr_unused_13_add = 40,
  hdr_unused_14_mult = 41,
  hdr_unused_14_add = 42,
  hdr_unused_15_mult = 43,
  hdr_unused_15_add = 44,
  hdr_unused_16_mult = 45,
  hdr_unused_16_add = 46,
  cinematic_saturation_mult = 47,
  cinematic_saturation_add = 48,
  cinematic_brightness_mult = 49,
  cinematic_brightness_add = 50,
  cinematic_contrast_mult = 51,
  cinematic_contrast_add = 52,
  cinematic_unused_mult = 53,
  cinematic_unused_add = 54,
};

inline constexpr std::size_t k_imad_scalar_curve_count = 55;

struct ImadScalarKey {
  float time{0.0f};
  float value{0.0f};
};

struct ImadColorKey {
  float time{0.0f};
  float r{0.0f};
  float g{0.0f};
  float b{0.0f};
  float a{0.0f};
};

struct ImadColorSample {
  float r{0.0f};
  float g{0.0f};
  float b{0.0f};
  float a{0.0f};
};

struct ImadData {
  std::uint32_t animatable_flags{0};
  float duration{0.0f};
  std::uint32_t radial_blur_use_target{0};
  std::array<float, 2> radial_blur_center{};
  std::uint8_t dof_use_target{0};
  std::uint8_t dof_flags{0};
  bool animatable() const noexcept { return animatable_flags != 0u; }
};

struct ImageSpaceModifierData {
  std::optional<ImadData> data;
  std::vector<ImadColorKey> tint_keys;
  std::vector<ImadColorKey> fade_keys;
  std::array<std::vector<ImadScalarKey>, k_imad_scalar_curve_count> scalar_curves{};

  const std::vector<ImadScalarKey>& curve(ImadScalarCurve which) const noexcept {
    return scalar_curves[static_cast<std::size_t>(which)];
  }
};

LightRecordData decode_light(const Environment& env, const RecordRef& ref);
std::vector<MagicEffectRow> decode_magic_effects(const Environment& env, const RecordRef& ref);
AddOnNodeData decode_add_on_node(const Environment& env, const RecordRef& ref);
BendableSplineData decode_bendable_spline(const Environment& env, const RecordRef& ref);
std::optional<FormKey> decode_layer_parent(const Environment& env, const RecordRef& ref);
ClimateData decode_climate(const Environment& env, const RecordRef& ref);
bool set_climate_timing(Plugin& plugin, const FormKey& key, const ClimateTiming& timing);
bool set_climate_weathers(Plugin& plugin, const FormKey& key, std::span<const ClimateWeather> weathers);
WeatherData decode_weather(const Environment& env, const RecordRef& ref);
bool set_weather_colors(Plugin& plugin, const FormKey& key, WeatherColorGroup group, std::span<const ByteColor> times);
bool set_weather_fog(Plugin& plugin, const FormKey& key, std::span<const float> distances);
bool set_weather_transition(Plugin& plugin, const FormKey& key, std::uint8_t transition_delta);
std::vector<StaticCollectionPart> decode_static_collection(const Environment& env, const RecordRef& ref);
StaticDistantLod decode_static_distant_lod(const Environment& env, const RecordRef& ref);
std::optional<FormKey> decode_activator_water_type(const Environment& env, const RecordRef& ref);
WaterData decode_water(const Environment& env, const RecordRef& ref);
LocationRefTypesData decode_location_ref_types(const Environment& env, const RecordRef& ref);
ImageSpaceModifierData decode_image_space_modifier(const Environment& env, const RecordRef& ref);
float evaluate_imad_scalar(std::span<const ImadScalarKey> keys, float time, float default_value = 0.0f) noexcept;
ImadColorSample evaluate_imad_color(std::span<const ImadColorKey> keys, float time,
                                    ImadColorSample default_color = {}) noexcept;
float transition_hours(std::uint8_t transition_delta, float min_hours, float max_hours);

}  // namespace fo4::env

namespace fo4::env {

struct StaticNavmeshGeometry {
  std::uint32_t version{0};
  std::uint32_t magic{0};
  std::vector<Vec3> vertices;
  std::vector<NavmeshTriangle> triangles;
  std::vector<NavmeshEdgeLink> edges;
  std::size_t door_link_count{0};
  std::size_t cover_count{0};
  std::size_t cover_map_count{0};
  std::size_t waypoint_count{0};
  std::uint32_t grid_divisor{0};
  float grid_max_x_distance{0.0f};
  float grid_max_y_distance{0.0f};
  Vec3 grid_min{};
  Vec3 grid_max{};
};

struct NavcutVolume {
  FormKey reference;
  std::optional<FormKey> base;
  bool has_placement{false};
  Vec3 position{};
  Vec3 rotation{};
  float scale{1.0f};
  bool has_navc{false};
  bool has_xprm{false};
  Vec3 bounds{};
  Vec3 center_offset{};
  std::array<float, 4> color{};
  std::uint32_t primitive_type{0};
  std::optional<FormKey> navc_link;
  std::uint32_t record_flags{0};
  bool is_collision_filter{false};
  bool is_collision_box{false};
  bool initially_disabled{false};
};

struct RoomboundData {
  FormKey reference;
  std::optional<FormKey> base;
  bool has_placement{false};
  Vec3 position{};
  Vec3 rotation{};
  float scale{1.0f};
  std::optional<Primitive> primitive;
  std::optional<RoomBounds> room;
  std::optional<FormKey> room_group;
  bool has_room_group_bounds{false};
  Vec3 room_group_min{};
  Vec3 room_group_max{};
};

struct PortalRefLink {
  FormKey reference;
  std::uint32_t flags{0};
};

struct PortalData {
  FormKey reference;
  std::optional<FormKey> base;
  bool has_placement{false};
  Vec3 position{};
  Vec3 rotation{};
  float scale{1.0f};
  std::optional<SizePositionRotation> portal_rect;
  std::vector<Portal> room_pairs;
  std::vector<PortalRefLink> reflection_refs;
  std::vector<PortalRefLink> portal_links;
};

struct PowerConnectionLink {
  FormKey ref_a;
  FormKey ref_b;
  FormKey ref_c;
};

struct PowerSplineData {
  FormKey reference;
  std::optional<FormKey> base;
  bool has_placement{false};
  Vec3 position{};
  Vec3 rotation{};
  float scale{1.0f};
  std::optional<Spline> spline;
  bool has_endpoints{false};
  Vec3 start_point{};
  Vec3 end_point{};
  std::optional<BendableSplineData> base_spline;
  std::vector<LinkedReference> linked_references;
  std::vector<PowerConnectionLink> power_links;
};

struct WorkshopBoundsData {
  FormKey reference;
  std::optional<FormKey> base;
  std::optional<FormKey> location_reference;
  bool has_placement{false};
  Vec3 position{};
  Vec3 rotation{};
  float scale{1.0f};
  std::optional<Primitive> primitive;
  std::vector<LinkedReference> linked_references;
  std::vector<FormKey> xpri_references;
  std::vector<PowerConnectionLink> power_links;
  bool has_linked_build_bounds{false};
  FormKey linked_build_ref;
  Vec3 linked_build_position{};
  Vec3 linked_build_rotation{};
  Vec3 linked_build_bounds{};
  std::uint32_t linked_build_primitive_type{0};
};

struct ActivatorProperty {
  FormKey actor_value;
  float value{0.0f};
};

struct ActivatorMetadata {
  std::optional<std::uint16_t> flags;
  std::optional<ByteColor> marker_color;
  std::optional<FormKey> water_type;
  std::optional<FormKey> looping_sound;
  std::optional<FormKey> activate_sound;
  std::optional<FormKey> keyword;
  std::optional<std::string_view> activate_text;
  std::optional<std::string_view> model;
  std::vector<FormKey> keywords;
  std::vector<ActivatorProperty> properties;
};

std::optional<StaticNavmeshGeometry> decode_static_navmesh(const Environment& env, const RecordRef& ref);

std::optional<NavcutVolume> decode_navcut_volume(const Environment& env, const RecordRef& ref);
std::vector<NavcutVolume> decode_cell_navcut_volumes(const Environment& env, const FormKey& cell);

std::optional<RoomboundData> decode_roombound(const Environment& env, const RecordRef& ref);
std::vector<RoomboundData> decode_cell_roombounds(const Environment& env, const FormKey& cell);

std::optional<PortalData> decode_portal(const Environment& env, const RecordRef& ref);
std::vector<PortalData> decode_cell_portals(const Environment& env, const FormKey& cell);

std::optional<PowerSplineData> decode_power_spline(const Environment& env, const RecordRef& ref);

WorkshopBoundsData decode_workshop_bounds(const Environment& env, const RecordRef& ref);

ActivatorMetadata decode_activator_metadata(const Environment& env, const RecordRef& ref);

}  // namespace fo4::env
