#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/core/formid.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

// source:xEdit 93cc0bc5 Core/wbDefinitionsFO4.pas NPC_ :10286; field sources and rules in docs/NPC_VISUAL.md
namespace fo4::forms {

class NpcVisualError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

enum class NpcVisualSource : std::uint8_t {
  facegen = 0,
  skin = 1,
  outfit = 2,
  object_template = 3,
};

struct NpcVisualPart {
  std::string mesh_entry;
  std::uint32_t biped_slots{0};
  NpcVisualSource source{NpcVisualSource::facegen};

  friend bool operator==(const NpcVisualPart&, const NpcVisualPart&) = default;
};

// Leveled lists require a spawn level; the seed must keep one placed reference's pick stable.
struct NpcVisualOptions {
  std::optional<std::uint16_t> level;
  std::uint64_t seed{0};
};

struct NpcVisual {
  FormKey npc{};
  std::optional<FormKey> race;
  std::optional<std::string> race_editor_id;
  bool female{false};
  std::optional<std::array<float, 4>> skin_tint;
  std::optional<std::string> skeleton_hkx_entry;
  std::vector<NpcVisualPart> parts;
  std::optional<std::string> idle_clip_entry;
  std::vector<std::string> stubs;
  // Constraint: only valid for the level in NpcVisualOptions; the rules are in the CodeNotes entry NpcVisual::seed_dependent.
  bool seed_dependent{false};
};

std::string npc_visual_mesh_entry(std::string_view model_path);
std::string npc_visual_hkx_entry(std::string_view model_path);
std::string npc_visual_texture_entry(std::string_view texture_path);
std::optional<std::string> race_skeleton_model(const Record& race, bool female);

struct ColorForm {
  FormKey form_key{};
  std::string editor_id;
  std::uint32_t flags{0};
  std::uint32_t raw_color{0};
  std::array<std::uint8_t, 4> rgba{};
  float remapping_index{0.0f};

  bool is_playable() const noexcept { return (flags & 0x1u) != 0; }
  bool is_remapping_index() const noexcept { return (flags & 0x2u) != 0; }
  bool is_extended_lut() const noexcept { return (flags & 0x4u) != 0; }
};

struct HeadPartTri {
  std::uint32_t part_type{0};
  std::string mesh_entry;

  friend bool operator==(const HeadPartTri&, const HeadPartTri&) = default;
};

struct HeadPart {
  FormKey form_key{};
  std::string editor_id;
  std::string model_entry;
  std::uint8_t flags{0};
  std::uint32_t part_type{0};
  std::optional<FormKey> texture_set;
  std::optional<FormKey> material_swap;
  std::optional<FormKey> color;
  std::optional<FormKey> valid_races;
  std::vector<FormKey> extra_parts;
  std::vector<HeadPartTri> tri_parts;
};

struct RaceTintTemplateColor {
  std::optional<FormKey> color_form;
  std::array<std::uint8_t, 4> rgba{};
  std::uint32_t color_flags{0};
  float remapping_index{0.0f};
  float alpha{0.0f};
  std::uint16_t template_index{0};
  std::uint32_t blend_op{0};
};

struct RaceTintLayer {
  std::uint16_t slot{0};
  std::uint16_t index{0};
  std::uint16_t flags{0};
  std::uint32_t blend_op{0};
  float default_value{0.0f};
  std::uint32_t category_index{0};
  bool female{false};
  std::string group_name;
  std::uint32_t group_name_string_id{0};
  std::vector<std::string> mask_textures;
  std::vector<RaceTintTemplateColor> template_colors;
};

struct RaceMorphPreset {
  std::uint32_t index{0};
  std::string name;
  std::uint32_t name_string_id{0};
  std::string morph_name;
  std::optional<FormKey> texture_set;
  bool playable{false};
};

struct RaceMorphGroup {
  std::string name;
  std::uint16_t mask_index{0xFFFFu};
  bool female{false};
  std::vector<RaceMorphPreset> presets;
  std::vector<std::uint32_t> slider_indices;
};

struct RaceMorphSlider {
  std::uint32_t id{0};
  std::string min_morph_name;
  std::string max_morph_name;
  bool female{false};
};

struct RaceFaceMorphRegion {
  std::uint32_t index{0};
  std::string name;
  std::uint32_t name_string_id{0};
  bool female{false};
};

struct RaceFaceGen {
  FormKey race{};
  std::optional<std::string> race_editor_id;
  bool female{false};
  std::optional<ColorForm> default_hair_color;
  std::vector<RaceTintLayer> tint_layers;
  std::vector<RaceMorphGroup> morph_groups;
  std::vector<RaceMorphSlider> morph_sliders;
  std::vector<RaceFaceMorphRegion> face_morph_regions;
  std::vector<HeadPart> default_head_parts;
  std::vector<std::string> stubs;
};

struct NpcTintLayer {
  std::uint16_t data_type{0};
  std::uint16_t index{0};
  std::uint8_t value{0};
  bool has_color{false};
  std::array<std::uint8_t, 4> color{};
  bool has_template_color_index{false};
  std::int16_t template_color_index{-1};
  bool resolved_from_race{false};
  std::uint16_t slot{0};
  std::uint16_t flags{0};
  std::uint32_t blend_op{0};
  std::string group_name;
  std::uint32_t group_name_string_id{0};
  std::string mask_texture;
};

struct NpcFaceBoneMorph {
  std::uint32_t region_index{0};
  std::array<float, 3> position{};
  std::array<float, 3> rotation{};
  float scale{0.0f};
  std::string region_name;
  std::uint32_t region_name_string_id{0};
};

struct NpcMorphSliderWeight {
  std::uint32_t key{0};
  float value{0.0f};
  std::string tri_morph_name;
  float tri_weight{0.0f};
  std::string preset_name;
  std::uint32_t preset_name_string_id{0};
};

struct NpcFaceGen {
  FormKey npc{};
  std::optional<FormKey> race;
  std::optional<std::string> race_editor_id;
  bool female{false};
  std::optional<std::array<float, 4>> skin_tint;
  std::optional<ColorForm> hair_color;
  std::optional<ColorForm> facial_hair_color;
  std::optional<float> facial_morph_intensity;
  std::optional<std::array<float, 5>> body_morph_regions;
  std::vector<HeadPart> head_parts;
  std::vector<NpcTintLayer> tint_layers;
  std::vector<NpcFaceBoneMorph> face_bone_morphs;
  std::vector<NpcMorphSliderWeight> morph_sliders;
  std::vector<std::string> stubs;
  bool seed_dependent{false};
};

RaceFaceGen decode_race_facegen(const env::Environment& environment,
                                const env::RecordRef& race,
                                bool female);
NpcFaceGen decode_npc_facegen(const env::Environment& environment,
                              const env::RecordRef& npc,
                              NpcVisualOptions options = {});

// Constraint: budget_exceeded and depth_exceeded outrank the other reasons.
enum class LeveledPickReason : std::uint8_t {
  picked = 0,
  chance_none = 1,
  no_entry_at_level = 2,
  entries_rolled_out = 3,
  nothing_live = 4,
  budget_exceeded = 5,
  depth_exceeded = 6,
  list_missing = 7,
  not_leveled_list = 8,
  undecodable = 9,
  not_spawnable = 10,
};

struct LeveledPick {
  std::vector<FormKey> entries;
  LeveledPickReason reason{LeveledPickReason::nothing_live};
  std::size_t depth_used{0};
};

// Constraint: flags_override ORs into the top list's LVLF only; the C API passes 0x04 (use all) and 0x02 (calculate for each; only pick_leveled_counted reads it).
LeveledPick pick_leveled(const env::Environment& environment,
                         const FormKey& list,
                         std::uint16_t level,
                         std::uint64_t seed,
                         std::vector<std::string>* stubs = nullptr,
                         std::uint8_t flags_override = 0);

// Constraint: counts[i] must be the LVLO count of the row that produced entries[i].
struct LeveledCountedPick {
  std::vector<FormKey> entries;
  std::vector<std::uint16_t> counts;
  LeveledPickReason reason{LeveledPickReason::nothing_live};
  std::size_t depth_used{0};
  std::uint32_t rolls{0};
  std::uint32_t multiplier{1};
};

// Constraint: LVLF 0x02 on the top list (or in flags_override) makes count independent rolls with multiplier 1; clear is one roll with multiplier count. Roll 0 uses the caller's seed.
LeveledCountedPick pick_leveled_counted(const env::Environment& environment,
                                        const FormKey& list,
                                        std::uint16_t level,
                                        std::uint64_t seed,
                                        std::uint32_t count,
                                        std::vector<std::string>* stubs = nullptr,
                                        std::uint8_t flags_override = 0);

// An LVLI with Use all returns every surviving entry, one of each; every other list returns at most one.
std::vector<FormKey> pick_leveled_entries(const env::Environment& environment,
                                          const FormKey& list,
                                          std::uint16_t level,
                                          std::uint64_t seed,
                                          std::vector<std::string>* stubs = nullptr);

// Must be deterministic: the same seed always picks the same entry; nests cap at depth 8.
std::optional<FormKey> pick_leveled_entry(const env::Environment& environment,
                                          const FormKey& list,
                                          std::uint16_t level,
                                          std::uint64_t seed,
                                          std::vector<std::string>* stubs = nullptr);

NpcVisual decode_npc_visual(const env::Environment& environment,
                            const env::RecordRef& npc,
                            NpcVisualOptions options = {});

// Constraint: parts are tagged outfit; matched_slots includes addons without a model; slot conflicts between two ARMO are the caller's.
struct ArmorAddons {
  std::vector<NpcVisualPart> parts;
  std::uint32_t matched_slots{0};
  std::vector<std::string> stubs;
};

ArmorAddons decode_armor_addons(const env::Environment& environment,
                                const env::RecordRef& armor,
                                const FormKey& race,
                                bool female,
                                bool first_person);

struct ArmorBipedSlots {
  bool has_bod2{false};
  std::uint32_t first_person_flags{0};
  bool has_armor_type{false};
  std::uint32_t armor_type{0};
};

ArmorBipedSlots decode_armor_biped_slots(const env::RecordRef& armor);

}  // namespace fo4::forms
