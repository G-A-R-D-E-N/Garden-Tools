#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "fo4/environment/world.hpp"
#include "fo4/schema/ctda.hpp"
#include "fo4/schema/localized_fields.hpp"

namespace fo4::env {

struct ImageSpaceHdr {
  float eye_adapt_speed{0.0f};
  float tonemap_e{0.0f};
  float bloom_threshold{0.0f};
  float bloom_scale{0.0f};
  float auto_exposure_max{0.0f};
  float auto_exposure_min{0.0f};
  float sunlight_scale{0.0f};
  float sky_scale{0.0f};
  float middle_gray{0.0f};
};

struct ImageSpaceCinematic {
  float saturation{1.0f};
  float brightness{1.0f};
  float contrast{1.0f};
};

struct ImageSpaceTint {
  float amount{0.0f};
  float r{0.0f};
  float g{0.0f};
  float b{0.0f};
};

struct ImageSpaceDof {
  float strength{0.0f};
  float distance{0.0f};
  float range{0.0f};
  std::uint16_t sky_blur_radius{0};
  float vignette_radius{0.0f};
  float vignette_strength{0.0f};
};

struct ImageSpaceData {
  std::optional<ImageSpaceHdr> hdr;
  std::optional<ImageSpaceCinematic> cinematic;
  std::optional<ImageSpaceTint> tint;
  std::optional<ImageSpaceDof> dof;
  std::optional<std::string> lut;
};

struct BookData {
  std::optional<schema::LocalizedString> full_name;
  std::optional<schema::LocalizedString> description;
  std::optional<schema::LocalizedString> short_description;
  std::optional<std::uint32_t> value;
  std::optional<float> weight;
  std::optional<std::uint8_t> flags;
  std::optional<std::uint32_t> teaches_raw;
  std::optional<FormKey> teaches_form;
  std::uint32_t text_offset_x{0};
  std::uint32_t text_offset_y{0};
  std::optional<std::string> model;
  std::optional<FormKey> inventory_art;
  std::optional<FormKey> featured_item_message;
  std::optional<FormKey> pickup_sound;
  std::optional<FormKey> putdown_sound;
  std::optional<std::string> icon;
  std::optional<std::string> message_icon;
};

struct LoadingScreenData {
  std::optional<schema::LocalizedString> description;
  std::optional<FormKey> loading_screen_nif;
  std::optional<FormKey> transform;
  std::optional<std::array<std::int16_t, 2>> rotation_limits;
  std::optional<std::array<float, 2>> zoom_limits;
  std::optional<std::string> camera_path;
  std::optional<std::array<float, 3>> rotation;
  std::optional<std::array<float, 3>> offset;
  std::optional<float> scale;
  std::vector<CtdaCondition> conditions;
};

struct MessageButtonData {
  std::optional<schema::LocalizedString> text;
  std::vector<CtdaCondition> conditions;
};

struct MessageData {
  std::optional<schema::LocalizedString> full_name;
  std::optional<schema::LocalizedString> description;
  std::optional<schema::LocalizedString> short_title;
  std::optional<std::uint32_t> icon_index;
  std::optional<FormKey> owner_quest;
  std::optional<std::uint32_t> flags;
  std::optional<std::uint32_t> display_time;
  std::optional<std::string> swf;
  std::vector<MessageButtonData> buttons;
};

struct SoundCategoryData {
  std::optional<schema::LocalizedString> full_name;
  std::optional<std::uint32_t> flags;
  std::optional<FormKey> parent_category;
  std::optional<FormKey> menu_slider_category;
  std::optional<std::uint16_t> static_volume_raw;
  std::optional<std::uint16_t> default_menu_value_raw;
  std::optional<float> min_frequency_multiplier;
  std::optional<float> sidechain_target_multiplier;
};

struct MusicTrackLoop {
  float begins{0.0f};
  float ends{0.0f};
  std::uint32_t count{0};
};

struct MusicTrackData {
  std::optional<std::uint32_t> track_type;
  std::optional<float> duration;
  std::optional<float> fade_out;
  std::optional<std::string> track_file;
  std::optional<std::string> finale_file;
  std::optional<MusicTrackLoop> loop;
  std::vector<float> cue_points;
  std::vector<FormKey> subtracks;
  std::vector<CtdaCondition> conditions;
};

struct ReverbData {
  bool has_data{false};
  std::uint16_t decay_time{0};
  std::uint16_t hf_reference{0};
  std::int8_t room_filter{0};
  std::int8_t room_hf_filter{0};
  std::int8_t reflections{0};
  std::int8_t reverb_amp{0};
  std::uint8_t decay_hf_ratio{0};
  std::uint8_t reflect_delay{0};
  std::uint8_t reverb_delay{0};
  std::uint8_t diffusion{0};
  std::uint8_t density{0};
  std::uint8_t unknown{0};
  std::optional<std::uint32_t> reverb_class;
};

struct AcousticSpaceData {
  std::optional<FormKey> looping_sound;
  std::optional<FormKey> region_sound;
  std::optional<FormKey> reverb;
  std::optional<std::uint8_t> is_interior;
  std::optional<std::uint16_t> weather_attenuation;
};

struct WeaponSoundsData {
  std::optional<std::uint32_t> sound_level;
  std::optional<FormKey> attack_3d;
  std::optional<FormKey> attack_2d;
  std::optional<FormKey> attack_loop;
  std::optional<FormKey> attack_fail;
  std::optional<FormKey> idle;
  std::optional<FormKey> equip;
  std::optional<FormKey> unequip;
  std::optional<FormKey> fast_equip;
  std::optional<FormKey> pickup;
  std::optional<FormKey> putdown;
  std::optional<FormKey> animation_sound;
};

struct CameraShotData {
  std::optional<std::string> model;
  std::optional<FormKey> image_space_modifier;
  bool has_data{false};
  std::uint32_t action{0};
  std::uint32_t location{0};
  std::uint32_t target{0};
  std::uint32_t flags{0};
  float player_time_multiplier{0.0f};
  float target_time_multiplier{0.0f};
  float global_time_multiplier{0.0f};
  float max_time{0.0f};
  float min_time{0.0f};
  float target_percent_between_actors{0.0f};
  float near_target_distance{0.0f};
  float location_spring{0.0f};
  float target_spring{0.0f};
  std::array<float, 3> rotation_offset{};
  std::vector<CtdaCondition> conditions;
};

struct CameraPathData {
  std::optional<FormKey> parent;
  std::optional<FormKey> previous;
  std::optional<std::uint8_t> flags;
  std::vector<FormKey> camera_shots;
  std::vector<CtdaCondition> conditions;
};

ImageSpaceData decode_image_space(const Environment& env, const RecordRef& ref);
BookData decode_book(const Environment& env, const RecordRef& ref);
LoadingScreenData decode_loading_screen(const Environment& env, const RecordRef& ref);
MessageData decode_message(const Environment& env, const RecordRef& ref);
SoundCategoryData decode_sound_category(const Environment& env, const RecordRef& ref);
MusicTrackData decode_music_track(const Environment& env, const RecordRef& ref);
ReverbData decode_reverb(const Environment& env, const RecordRef& ref);
AcousticSpaceData decode_acoustic_space(const Environment& env, const RecordRef& ref);
WeaponSoundsData decode_weapon_sounds(const Environment& env, const RecordRef& ref);
CameraShotData decode_camera_shot(const Environment& env, const RecordRef& ref);
CameraPathData decode_camera_path(const Environment& env, const RecordRef& ref);

}  // namespace fo4::env

namespace fo4::env {

struct HudStealthConfig {
  float compass_max_visible_distance{12000.0f};
  float compass_min_visible_distance{0.0f};
  float compass_icon_max_scale{1.0f};
  float compass_icon_min_scale{0.5f};
  float sneak_max_distance{2500.0f};
  float sneak_running_mult{1.2f};
  float sneak_light_mult{0.5f};
  float sneak_equipped_weight_base{12.0f};
  float sneak_equipped_weight_mult{0.5f};
  float sneak_action_mult{2.0f};
  std::int32_t detection_level_caution{1};
  std::int32_t detection_level_danger{100};
  float activate_pick_length{180.0f};
  float activate_pick_radius{16.0f};
  float power_armor_battery_drain_rate{0.0833f};
  float power_armor_low_battery_threshold{0.2f};
  float power_armor_sprint_drain_mult{6.0f};
  std::uint32_t overridden_count{0};
};

struct CompassMarkerInfo {
  FormKey record{};
  std::optional<FormKey> marker_ref;
  std::optional<FormKey> location;
  std::optional<schema::LocalizedString> full_name;
  bool has_map_marker{false};
  std::uint16_t marker_type{0};
  std::uint8_t marker_flags{0};
  bool has_position{false};
  std::array<float, 3> world_pos{};
  float distance_2d{0.0f};
  float distance_3d{0.0f};
  float delta_z{0.0f};
  float bearing_deg{0.0f};
  bool within_visible_range{false};
};

struct HolotapeInfo {
  FormKey record{};
  std::optional<schema::LocalizedString> full_name;
  std::optional<std::uint8_t> note_type;
  std::optional<std::string> program_swf;
  std::optional<FormKey> target_form;
  std::optional<std::string> model;
  std::optional<FormKey> pickup_sound;
  std::optional<FormKey> putdown_sound;
  std::optional<std::uint32_t> value;
  std::optional<float> weight;
  bool is_minigame{false};
  bool has_terminal{false};
  bool has_voice_or_sound{false};
};

enum class PipboyTab : std::uint8_t {
  unknown = 0,
  stat = 1,
  inv = 2,
  data = 3,
  map = 4,
  radio = 5,
};

enum class PipboySubtab : std::uint8_t {
  none = 0,
  weapons = 1,
  apparel = 2,
  aid = 3,
  misc = 4,
  junk = 5,
  mods = 6,
  ammo = 7,
  quests = 8,
  workshops = 9,
  stats = 10,
  world_map = 11,
  local_map = 12,
  radio = 13,
};

struct PipboyCategoryInfo {
  FormKey record{};
  PipboyTab tab{PipboyTab::unknown};
  PipboySubtab subtab{PipboySubtab::none};
  bool is_junk{false};
  bool is_mod{false};
  bool is_holotape{false};
  bool is_magazine_or_book{false};
  bool is_quest_item{false};
  bool has_value_weight{false};
  std::uint32_t value{0};
  float weight{0.0f};
  std::size_t keyword_count{0};
};

struct SpeechChallengeCurveDefaults {
  static constexpr float easy_chance = 1.0f;
  static constexpr float medium_chance = 0.65f;
  static constexpr float hard_chance = 0.35f;
};

struct SpeechChallengeChances {
  float easy_chance{SpeechChallengeCurveDefaults::easy_chance};
  float medium_chance{SpeechChallengeCurveDefaults::medium_chance};
  float hard_chance{SpeechChallengeCurveDefaults::hard_chance};
  bool has_easy{false};
  bool has_medium{false};
  bool has_hard{false};
};

struct FavoritesVatsDialogueUiConfig {
  std::int32_t favorites_cross_slots{12};
  std::int32_t favorites_arm_depth{3};
  float vats_max_engage_distance{4000.0f};
  float vats_hit_chance_mult{1.0f};
  float vats_action_points_base{65.0f};
  float vats_critical_charge_base{100.0f};
  float vats_player_damage_mult{0.1f};
  float vats_time_scale{0.05f};
  float dialogue_camera_max_distance{600.0f};
  float dialogue_subtitle_max_distance{1000.0f};
  float speech_challenge_easy_chance{SpeechChallengeCurveDefaults::easy_chance};
  float speech_challenge_medium_chance{SpeechChallengeCurveDefaults::medium_chance};
  float speech_challenge_hard_chance{SpeechChallengeCurveDefaults::hard_chance};
  std::uint32_t overridden_count{0};
};

struct UiBindingMetadata {
  FormKey record{};
  bool can_favorite{false};
  std::uint8_t default_slot_group{0};
  bool has_vats_data{false};
  float vats_ap_cost{0.0f};
  std::uint32_t vats_body_part_count{0};
  std::uint8_t dialogue_response_slot{0};
  std::uint8_t speech_challenge_level{0};
  std::optional<FormKey> camera_target_form;
  std::optional<FormKey> equip_type;
};

struct BarterCurveConfig {
  float barter_max{3.3f};
  float barter_min{1.05f};
  float barter_buy_min{1.2f};
  float barter_sell_max{0.8f};
  float charisma_slope{0.15f};
  std::uint32_t overridden_count{0};
};

struct BarterPriceQuote {
  float buy_multiplier{1.0f};
  float sell_multiplier{1.0f};
  std::uint32_t buy_price{0};
  std::uint32_t sell_price{0};
};

struct VendorInfo {
  FormKey source_record{};
  std::optional<FormKey> vendor_faction;
  bool is_vendor{false};
  std::optional<FormKey> buy_sell_list;
  std::optional<FormKey> merchant_container_ref;
  std::optional<FormKey> merchant_container_base;
  bool has_hours{false};
  std::uint16_t start_hour{0};
  std::uint16_t end_hour{0};
  std::uint16_t radius{0};
  bool only_buys_stolen{false};
  bool not_buy_sell{false};
};

struct QuickLootItem {
  FormKey item{};
  std::int32_t count{0};
  bool has_stats{false};
  std::uint32_t unit_value{0};
  float unit_weight{0.0f};
};

struct QuickLootPreview {
  FormKey source_record{};
  std::optional<FormKey> base_record;
  std::optional<schema::LocalizedString> display_name;
  bool is_locked{false};
  std::uint8_t lock_level{0};
  bool is_owned{false};
  std::optional<FormKey> owner;
  bool is_empty{true};
  std::uint32_t total_item_count{0};
  std::uint32_t total_value{0};
  float total_weight{0.0f};
  std::vector<QuickLootItem> items;
};

struct LockpickCurveConfig {
  float sweet_spot_base_deg{24.0f};
  float sweet_spot_level_mult{-0.18f};
  float partial_pick_base_deg{45.0f};
  float partial_pick_level_mult{-0.25f};
  float pick_break_base{1.0f};
  float pick_break_level_mult{0.02f};
  std::int32_t max_level_novice{25};
  std::int32_t max_level_advanced{50};
  std::int32_t max_level_expert{75};
  std::int32_t max_level_master{100};
  std::uint32_t overridden_count{0};
};

struct LockpickDifficultyProfile {
  std::uint8_t tier{0};
  float sweet_spot_angle_deg{24.0f};
  float partial_angle_deg{45.0f};
  float pick_break_rate{1.0f};
  std::uint8_t required_perk_rank{0};
};

struct TerminalHackingInfo {
  FormKey terminal{};
  std::optional<FormKey> source_ref;
  std::optional<schema::LocalizedString> full_name;
  std::optional<schema::LocalizedString> header_text;
  std::optional<schema::LocalizedString> welcome_text;
  bool has_lock_level{false};
  std::uint8_t lock_level{0};
  std::uint8_t hacking_difficulty_tier{0};
  std::uint32_t word_length{4};
  std::uint32_t word_count{12};
  std::uint32_t max_attempts{4};
  float lockout_seconds{10.0f};
  std::uint8_t required_perk_rank{0};
  std::size_t body_text_count{0};
  std::size_t menu_item_count{0};
  std::vector<FormKey> sub_terminals;
  std::vector<FormKey> holotapes;
};

struct CraftingCategoryEntry {
  FormKey keyword{};
  std::optional<std::string> editor_id;
  std::optional<schema::LocalizedString> full_name;
};

struct CraftingIngredient {
  FormKey form{};
  std::uint32_t count{0};
  bool is_component{false};
};

struct CraftingPerkGate {
  FormKey perk{};
  std::uint8_t required_rank{1};
};

struct CraftingRecipeResolved {
  FormKey recipe{};
  std::optional<FormKey> workbench_keyword;
  std::optional<FormKey> created_object;
  std::uint16_t created_count{1};
  std::uint16_t priority{0};
  std::optional<schema::LocalizedString> description;
  std::optional<std::string> preview_model;
  std::optional<FormKey> preview_transform;
  bool has_preview_bounds{false};
  std::array<std::int16_t, 3> preview_bounds_min{};
  std::array<std::int16_t, 3> preview_bounds_max{};
  std::vector<CraftingCategoryEntry> categories;
  std::vector<CraftingIngredient> ingredients;
  std::vector<CraftingPerkGate> perk_gates;
};

struct CraftingCategoryMetadata {
  FormKey record{};
  std::optional<std::string> editor_id;
  std::optional<schema::LocalizedString> full_name;
  bool has_color{false};
  std::array<std::uint8_t, 4> color_rgba{};
  std::optional<std::uint32_t> keyword_type;
  std::optional<std::string> display_model;
  std::optional<std::uint8_t> workbench_type;
  std::optional<FormKey> associated_form;
};

HudStealthConfig decode_hud_stealth_config(const Environment& env);
CompassMarkerInfo resolve_compass_marker(const Environment& env,
                                         const RecordRef& ref,
                                         float viewer_x,
                                         float viewer_y,
                                         float viewer_z,
                                         float viewer_yaw_deg);

HolotapeInfo decode_holotape_info(const Environment& env, const RecordRef& ref);
PipboyCategoryInfo classify_pipboy_record(const Environment& env, const RecordRef& ref);

SpeechChallengeChances decode_speech_challenge_chances(const Environment& env);
FavoritesVatsDialogueUiConfig decode_favorites_vats_dialogue_ui_config(const Environment& env);
UiBindingMetadata decode_ui_binding_metadata(const Environment& env, const RecordRef& ref);

BarterCurveConfig decode_barter_curve_config(const Environment& env);
BarterPriceQuote evaluate_barter_prices(const BarterCurveConfig& cfg,
                                        float base_value,
                                        float charisma,
                                        float buy_perk_mult,
                                        float sell_perk_mult);
VendorInfo decode_vendor_info(const Environment& env, const RecordRef& ref);
QuickLootPreview resolve_quickloot_preview(const Environment& env, const RecordRef& ref);

LockpickCurveConfig decode_lockpick_curve_config(const Environment& env);
LockpickDifficultyProfile evaluate_lockpick_difficulty(const LockpickCurveConfig& cfg,
                                                       std::uint8_t lock_level,
                                                       float perk_sweet_spot_mult);
TerminalHackingInfo decode_terminal_hacking_info(const Environment& env, const RecordRef& ref);

CraftingRecipeResolved resolve_crafting_recipe(const Environment& env, const RecordRef& ref);
CraftingCategoryMetadata decode_crafting_category(const Environment& env, const RecordRef& ref);

}  // namespace fo4::env
