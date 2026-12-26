#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/schema/localized_fields.hpp"

#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::forms {
class TypedRpgError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

enum class GameSettingKind {
  integer = 0,
  floating = 1,
  boolean = 2,
  string = 3
};

struct GameSettingInfo {
  FormKey record;
  std::string editor_id;
  GameSettingKind kind{GameSettingKind::integer};
  bool has_data{false};
  std::int32_t int_value{0};
  float float_value{0.0F};
  bool bool_value{false};
  std::optional<schema::LocalizedString> string_value;
};

struct MagicEffectBodyInfo {
  FormKey record;
  std::optional<std::string> editor_id;
  std::optional<schema::LocalizedString> full_name;
  std::optional<schema::LocalizedString> description;
  bool has_data{false};
  std::uint32_t flags{0};
  float base_cost{0.0F};
  std::uint32_t associated_item_raw{0};
  std::optional<FormKey> associated_item;
  std::int32_t magic_skill{0};
  std::optional<FormKey> resist_value;
  std::uint32_t counter_effect_count{0};
  std::optional<FormKey> casting_light;
  float taper_weight{0.0F};
  std::optional<FormKey> hit_shader;
  std::optional<FormKey> enchant_shader;
  std::uint32_t minimum_skill_level{0};
  std::uint32_t spellmaking_area{0};
  float spellmaking_casting_time{0.0F};
  float taper_curve{0.0F};
  float taper_duration{0.0F};
  float second_av_weight{0.0F};
  std::uint32_t archetype{0};
  std::optional<FormKey> actor_value;
  std::optional<FormKey> projectile;
  std::optional<FormKey> explosion;
  std::uint32_t casting_type{0};
  std::uint32_t delivery{0};
  std::optional<FormKey> second_actor_value;
  std::optional<FormKey> casting_art;
  std::optional<FormKey> hit_effect_art;
  std::optional<FormKey> impact_data;
  float skill_usage_multiplier{0.0F};
  std::optional<FormKey> dual_casting_art;
  float dual_casting_scale{0.0F};
  std::optional<FormKey> enchant_art;
  std::optional<FormKey> hit_visuals;
  std::optional<FormKey> enchant_visuals;
  std::optional<FormKey> equip_ability;
  std::optional<FormKey> image_space_modifier;
  std::optional<FormKey> perk_to_apply;
  std::uint32_t casting_sound_level{0};
  float script_effect_ai_score{0.0F};
  float script_effect_ai_delay_time{0.0F};
  std::vector<FormKey> keywords;
};

struct ArmorResistanceEntry {
  FormKey damage_type;
  std::uint32_t amount{0};
};

struct ArmorResistanceInfo {
  FormKey record;
  std::optional<std::string> editor_id;
  bool has_data{false};
  std::int32_t value{0};
  float weight{0.0F};
  std::uint32_t health{0};
  bool has_armor_rating{false};
  std::uint32_t armor_rating{0};
  std::uint16_t base_addon_index{0};
  std::uint8_t stagger_rating{0};
  bool has_biped_flags{false};
  std::uint32_t biped_slot_flags{0};
  std::optional<FormKey> instance_naming;
  std::vector<ArmorResistanceEntry> resistances;
  std::vector<FormKey> keywords;
};

struct InstanceNamingRule {
  schema::LocalizedString text;
  std::vector<FormKey> keywords;
  bool has_property{false};
  float property_value{0.0F};
  std::uint8_t property_target{0};
  std::uint8_t property_operator{0};
  bool has_name_index{false};
  std::uint16_t name_index{0};
};

struct InstanceNamingRuleset {
  std::uint32_t declared_count{0};
  std::vector<InstanceNamingRule> rules;
};

struct InstanceNamingInfo {
  FormKey record;
  std::optional<std::string> editor_id;
  bool has_target{false};
  std::uint32_t target{0};
  std::vector<InstanceNamingRuleset> rulesets;
};

struct LegendaryModInfo {
  FormKey record;
  std::optional<std::string> editor_id;
  std::optional<schema::LocalizedString> full_name;
  std::optional<schema::LocalizedString> description;
  bool has_data{false};
  std::uint32_t include_count{0};
  std::uint32_t property_count{0};
  std::uint32_t form_type{0};
  std::uint8_t max_rank{0};
  std::uint8_t level_tier_scaled_offset{0};
  std::optional<FormKey> attach_point;
  std::optional<FormKey> loose_mod;
  std::vector<FormKey> target_keywords;
  std::vector<FormKey> filter_keywords;
  bool is_legendary{false};
};

GameSettingInfo decode_game_setting(const env::Environment& env, const env::RecordRef& record);
std::optional<GameSettingInfo> lookup_game_setting(const env::Environment& env, std::string_view editor_id);

MagicEffectBodyInfo decode_magic_effect(const env::Environment& env, const env::RecordRef& record);

ArmorResistanceInfo decode_armor_resistance(const env::Environment& env, const env::RecordRef& record);

// Constraint: first DNAM entry only; before form version 78 the stored index maps to the Fallout4.esm AVIF at 0x2BC + index, and nullopt means no such AVIF is loaded.
std::optional<FormKey> resolve_damage_type_actor_value(const env::Environment& env, const env::RecordRef& record);

InstanceNamingInfo decode_instance_naming_rules(const env::Environment& env, const env::RecordRef& record);

LegendaryModInfo decode_legendary_mod_info(const env::Environment& env, const env::RecordRef& record);

class ArmorAuthoringError : public std::runtime_error {
 public:
  using std::runtime_error::runtime_error;
};

struct ArmorCreate {
  std::optional<std::string> editor_id;
  std::optional<std::string> male_world_model;
  std::optional<std::string> male_icon;
  std::optional<std::string> male_message_icon;
  std::optional<std::string> female_world_model;
  std::optional<std::string> female_icon;
  std::optional<std::string> female_message_icon;
  std::int32_t value{0};
  float weight{0.0F};
  std::uint32_t health{0};
};

struct ArmorAddonCreate {
  std::optional<std::string> editor_id;
  std::optional<std::string> male_biped_model;
  std::optional<std::string> female_biped_model;
  std::optional<std::string> male_first_person_model;
  std::optional<std::string> female_first_person_model;
  std::uint8_t male_priority{0};
  std::uint8_t female_priority{0};
  std::uint8_t male_weight_slider{0};
  std::uint8_t female_weight_slider{0};
  std::uint8_t detection_sound_value{0};
  float weapon_adjust{0.0F};
};

enum class ArmorModelWrite { written, record_missing, refused };

FormKey create_armor(Plugin& plugin, const ArmorCreate& armor);

FormKey create_armor_addon(Plugin& plugin, const ArmorAddonCreate& addon);

std::optional<std::string_view> armor_model_row(std::string_view field);

ArmorModelWrite set_armor_model_path(Plugin& plugin,
                                     const FormKey& key,
                                     std::string_view field,
                                     std::string_view value);

struct WeaponDamageType {
  FormKey type{};
  std::uint32_t amount{0};
  FormKey curve_table{};
};

std::vector<WeaponDamageType> read_weapon_damage_types(const Plugin& plugin, const FormKey& key);
}  // namespace fo4::forms
