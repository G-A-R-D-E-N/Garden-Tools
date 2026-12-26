#pragma once

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/environment/environment.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/vmad.hpp"

namespace fo4::env {

// Invariant: numeric values equal radicle_condition_fact in c_api_condition_live.h and are append-only.
enum class ConditionFact : std::uint8_t {
  current_time = 1,
  is_dead = 2,
  level = 3,
  is_id = 4,
  is_race = 5,
  in_faction = 6,
  faction_rank = 7,
  has_keyword = 8,
  global_value = 9,
  actor_value = 10,
  quest_stage = 11,
  quest_stage_done = 12,
  quest_running = 13,
  quest_completed = 14,
  is_voice_type = 15,
  is_sex = 16,
  item_count = 17,
  is_alias_ref = 18,
  in_cell = 19,
  same_sex_as_pc = 20,
  event_member = 21,
};

// Constraint: the name is the canonical CTDA function name from the schema table, compared exactly.
std::optional<ConditionFact> condition_fact(std::string_view function_name);

bool condition_fact_needs_form(ConditionFact fact);

// Source: xEdit wbDefinitionsFO4.pas gdEventFunctionEnum (TES5Edit dev-4.1.6 at 59ecd096f074eb81d303c7f33569c1ad3c05ae54); GetEventData parameter 1 holds the function in its low 16 bits and the member code in its high 16 bits.
constexpr std::uint32_t k_event_function_get_is_id = 0;
constexpr std::uint32_t k_event_function_is_in_list = 1;
constexpr std::uint32_t k_event_function_get_value = 2;
constexpr std::uint32_t k_event_function_has_keyword = 3;

// Constraint: returns the LNAM links of a FLST in stored order and does not expand nested lists.
std::vector<FormKey> decode_form_list_members(const Environment& env, const RecordRef& ref);

}  // namespace fo4::env

namespace fo4::env {

struct ByteColor {
  std::uint8_t red{0};
  std::uint8_t green{0};
  std::uint8_t blue{0};
};

struct WorldspaceData {
  std::optional<FormKey> parent;
  std::optional<std::uint16_t> parent_flags;
  std::optional<FormKey> climate;
  std::optional<FormKey> water;
  std::optional<FormKey> lighting_template;
  std::optional<float> default_land_height;
  std::optional<float> default_water_height;
  std::optional<std::array<float, 2>> bounds_min;
  std::optional<std::array<float, 2>> bounds_max;
  std::optional<std::uint8_t> flags;
  std::optional<FormKey> lod_water;
  std::optional<float> lod_water_height;
  std::optional<std::array<std::int32_t, 2>> map_usable;
  std::optional<std::array<std::int16_t, 4>> map_cells;
  std::optional<std::array<float, 4>> map_offset;
  std::optional<float> lod_multiplier;
  std::optional<std::array<std::int16_t, 2>> fixed_center;
  std::optional<FormKey> music;
  std::optional<FormKey> encounter_zone;
  std::optional<FormKey> location;
  std::optional<std::string_view> map_image;
};

struct CellGrid {
  std::int32_t x{0};
  std::int32_t y{0};
  std::optional<std::uint8_t> land_flags;
};

struct CellLighting {
  ByteColor ambient;
  ByteColor directional;
  ByteColor fog_near_color;
  float fog_near{0.0f};
  float fog_far{0.0f};
  std::int32_t directional_rotation_xy{0};
  std::int32_t directional_rotation_z{0};
  float directional_fade{0.0f};
  float fog_clip_distance{0.0f};
  float fog_power{0.0f};
  std::optional<ByteColor> fog_far_color;
  std::optional<float> fog_max;
  std::optional<float> light_fade_begin;
  std::optional<float> light_fade_end;
  std::optional<std::uint32_t> inherits;
  std::optional<float> near_height_mid;
  std::optional<float> near_height_range;
  std::optional<ByteColor> fog_color_high_near;
  std::optional<ByteColor> fog_color_high_far;
  std::optional<float> high_density_scale;
  std::optional<float> fog_near_scale;
  std::optional<float> fog_far_scale;
  std::optional<float> fog_high_near_scale;
  std::optional<float> fog_high_far_scale;
  std::optional<float> far_height_mid;
  std::optional<float> far_height_range;
};

struct WaterCurrent {
  std::array<float, 3> velocity{0.0f, 0.0f, 0.0f};
  float unnamed{0.0f};
};

struct ExteriorLod {
  FormKey worldspace;
  std::array<float, 3> offset{0.0f, 0.0f, 0.0f};
};

struct CellData {
  std::optional<std::uint16_t> flags;
  std::optional<CellGrid> grid;
  std::optional<CellLighting> lighting;
  std::optional<FormKey> lighting_template;
  std::optional<float> water_height;
  std::optional<FormKey> image_space;
  std::optional<FormKey> encounter_zone;
  std::optional<FormKey> location;
  std::optional<FormKey> worldspace;
  std::optional<FormKey> water;
  std::optional<std::uint16_t> previs_timestamp;
  std::optional<std::uint16_t> precombined_timestamp;
  std::optional<FormKey> previs_root;
  std::vector<FormKey> regions;
  std::vector<FormKey> previs_references;
  std::optional<FormKey> acoustic_space;
  std::optional<FormKey> music_type;
  std::optional<FormKey> sky_weather_region;
  std::optional<FormKey> god_rays;
  std::optional<FormKey> lock_list;
  std::optional<FormKey> owner;
  std::optional<std::int32_t> owner_rank;
  std::optional<ExteriorLod> exterior_lod;
  std::optional<std::uint32_t> water_current_count;
  std::vector<WaterCurrent> water_currents;
  std::optional<std::string_view> water_environment_map;
};

// Constraint: a duplicate or non-4-byte RVIS sets malformed; decode_cell still reads it as absent.
struct PrevisRoot {
  std::optional<FormKey> root;
  bool malformed{false};
};

struct LightingTemplateData {
  std::optional<CellLighting> lighting;
  std::optional<FormKey> god_rays;
};

struct WaterSelection {
  FormKey water;
  const RecordRef* record{nullptr};
  bool uses_default_water{false};
  std::optional<float> height;
};

class WorldDecodeError : public EnvironmentError {
public:
  using EnvironmentError::EnvironmentError;
};

// Both throw WorldDecodeError on a wrong signature or a malformed present subrecord.
WorldspaceData decode_worldspace(const Environment& env, const RecordRef& ref);
CellData decode_cell(const Environment& env, const RecordRef& ref);
// Requires a CELL record; it throws WorldDecodeError on a wrong signature, like decode_cell.
PrevisRoot decode_previs_root(const Environment& env, const RecordRef& ref);
LightingTemplateData decode_lighting_template(const Environment& env, const RecordRef& ref);
WaterSelection resolve_water(const Environment& env, const RecordRef& ref);
// Requires a WRLD record (WorldDecodeError otherwise); returns the winning CLMT, or null when no CNAM in the parent chain resolves to one.
const RecordRef* resolve_climate(const Environment& env, const RecordRef& ref);
// Constraint: returns the winning REFR copies with an XMRK subrecord in the top cell and every block cell of the world; empty for an unknown world.
std::vector<const RecordRef*> worldspace_map_markers(const Environment& env, const FormKey& world);

}  // namespace fo4::env

namespace fo4::env {

// Constraint: one row per RACE subgraph block; SRAF closes a block and its role 2 means Furniture (xEdit wbDefinitionsFO4.pas:11313-11326).
struct RaceSubgraphRow {
  std::vector<FormKey> actor_keywords;
  std::vector<FormKey> target_keywords;
  std::optional<std::string_view> behavior_graph;
  std::vector<std::string_view> path_prefixes;
  std::uint16_t role{0};
  std::uint16_t perspective{0};
};

constexpr std::uint16_t k_subgraph_role_furniture = 2;

std::vector<RaceSubgraphRow> decode_race_subgraphs(const Environment& env, const RecordRef& ref);

struct RaceBehaviorGraphs {
  std::optional<std::string_view> male;
  std::optional<std::string_view> female;
};

// Constraint: each sex's graph is the MODL under its MNAM or FNAM marker directly after NAM3.
RaceBehaviorGraphs decode_race_behavior_graphs(const Environment& env, const RecordRef& ref);

// Constraint: returns the KWDA links of a FURN in stored order; a stored KSIZ that disagrees with the KWDA length fails closed.
std::vector<FormKey> decode_furniture_keywords(const Environment& env, const RecordRef& ref);

// Constraint: keeps null links (the C export drops them); QUST alias blocks repeat KSIZ/KWDA, so QUST must not be passed.
std::vector<FormKey> decode_record_keywords(const Environment& env, const RecordRef& ref);

}  // namespace fo4::env

namespace fo4::env {

enum class InfoFragmentState : std::uint8_t { no_vmad = 0, no_section = 1, unreadable = 2, present = 3 };

enum class InfoFragmentKind : std::uint8_t { on_begin = 1, on_end = 2 };

struct InfoFragmentRow {
  InfoFragmentKind kind{InfoFragmentKind::on_begin};
  std::uint8_t unknown{0};
  std::string script, function;
};

struct InfoResult {
  std::optional<std::array<std::uint16_t, 2>> stages;
  std::optional<std::string_view> start_scene_phase;
  InfoFragmentState fragment_state{InfoFragmentState::no_vmad};
  std::string fragment_failure;
  std::int32_t fragment_version{0};
  std::uint8_t fragment_flags{0};
  VmadScript fragment_script;
  std::vector<InfoFragmentRow> rows;
};

InfoResult decode_info_result(const Environment& env, const RecordRef& ref);

}  // namespace fo4::env

namespace fo4::env {

enum class PackFragmentState : std::uint8_t { no_vmad = 0, no_section = 1, unreadable = 2, present = 3 };
enum class PackFragmentKind : std::uint8_t { on_begin = 0x01, on_end = 0x02, on_change = 0x04 };

struct PackFragmentRow {
  PackFragmentKind kind{PackFragmentKind::on_begin};
  std::uint8_t unknown{0};
  std::string script, function;
};

// Invariant: rows follow the flag bits in OnBegin, OnEnd, OnChange order; script keeps the fragment script's properties.
struct PackFragments {
  PackFragmentState state{PackFragmentState::no_vmad};
  std::string failure;
  std::int32_t version{0};
  std::uint8_t flags{0};
  VmadScript script;
  std::vector<PackFragmentRow> rows;
};

PackFragments decode_pack_fragments(const Environment& env, const RecordRef& ref);

}  // namespace fo4::env

namespace fo4::env {

struct SoundPlayback {
  std::int8_t frequency_shift{0};
  std::int8_t frequency_variance{0};
  std::uint8_t priority{0};
  std::uint8_t db_variance{0};
  std::uint16_t attenuation_hundredths{0};
};

using fo4::SoundRateFile;
using fo4::SoundRepeat;

struct SoundDescriptorData {
  std::optional<std::uint32_t> kind;
  std::optional<FormKey> category;
  std::optional<FormKey> alternate;
  std::optional<FormKey> output_model;
  std::optional<FormKey> base_descriptor;
  std::vector<FormKey> descriptors;
  std::vector<std::string_view> files;
  std::optional<std::array<std::uint8_t, 4>> controls;
  std::optional<SoundPlayback> playback;
  std::vector<SoundRateFile> rate_files;
};

struct SoundMarkerData {
  std::optional<FormKey> descriptor;
  std::optional<SoundRepeat> repeat;
};

struct MusicTypeData {
  std::optional<std::uint32_t> flags;
  std::optional<std::uint16_t> priority;
  std::optional<std::uint16_t> ducking_hundredths;
  std::optional<float> fade_duration;
  std::vector<FormKey> tracks;
};

struct FootstepData {
  std::optional<FormKey> impact_set;
  std::optional<std::string_view> tag;
};

struct FootstepSetData {
  std::array<std::vector<FormKey>, 5> categories;
};

SoundDescriptorData decode_sound_descriptor(const Environment& env, const RecordRef& ref);
std::vector<SoundRateFile> decode_sound_rate_files(const Record& record);
SoundMarkerData decode_sound_marker(const Environment& env, const RecordRef& ref);
std::optional<SoundRepeat> decode_sound_repeat(const Record& record);
MusicTypeData decode_music_type(const Environment& env, const RecordRef& ref);
FootstepData decode_footstep(const Environment& env, const RecordRef& ref);
FootstepSetData decode_footstep_set(const Environment& env, const RecordRef& ref);
std::array<std::uint32_t, 5> decode_footstep_counts(const Record& record);
std::vector<std::string_view> resolve_sound_files(const Environment& env, const RecordRef& ref);
std::optional<std::size_t> select_rate_file_index(const std::vector<SoundRateFile>& rate_files, std::uint32_t rpm);
std::size_t select_standard_file_index(std::size_t count, std::size_t draw_index,
                                       std::optional<std::size_t> previous_index);
double sound_frequency_factor(std::int8_t frequency_shift);
bool sound_is_looping(std::uint8_t loop_control);
double sound_sidechain_send(std::uint8_t sidechain_control);
double sound_small_rumble_send(std::uint8_t rumble_control);
double sound_big_rumble_send(std::uint8_t rumble_control);

}

namespace fo4::env {

enum class TermFragmentState : std::uint8_t { no_vmad = 0, no_section = 1, unreadable = 2, present = 3 };

// Invariant: index is the stored 32-bit Fragment Index, returned untouched; rows keep stored order, which is not sorted.
struct TermFragmentRow {
  std::uint32_t index{0};
  std::uint8_t unknown{0};
  std::string script, function;
};

struct TermFragments {
  TermFragmentState state{TermFragmentState::no_vmad};
  std::string failure;
  std::int32_t version{0};
  VmadScript script;
  std::vector<TermFragmentRow> rows;
};

TermFragments decode_term_fragments(const Environment& env, const RecordRef& ref);

}  // namespace fo4::env

namespace fo4::env {

struct GrassData {
  std::uint8_t density{0}, min_slope{0}, max_slope{0};
  std::uint16_t units_from_water{0};
  std::uint32_t water_type{0};
  float position_range{0}, height_range{0}, color_range{0}, wave_period{0};
  std::uint8_t flags{0};

  bool water_filter_active() const { return water_type <= 5; }
};

struct HarvestData {
  std::optional<FormKey> ingredient, sound;
  std::optional<std::array<std::uint8_t, 4>> seasons;
};

struct TreeData {
  HarvestData harvest;
  std::optional<std::array<float, 12>> wind;
};

struct FloraData {
  HarvestData harvest;
  std::optional<std::uint16_t> flags;
};

std::optional<GrassData> decode_grass(const Environment& env, const RecordRef& ref);
TreeData decode_tree(const Environment& env, const RecordRef& ref);
FloraData decode_flora(const Environment& env, const RecordRef& ref);
std::vector<FormKey> decode_landscape_grasses(const Environment& env, const RecordRef& ref);
std::vector<FormKey> landscape_grasses_runtime_view(const Environment& env, const RecordRef& ref);

}
