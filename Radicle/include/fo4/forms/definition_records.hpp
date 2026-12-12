#pragma once

#include "fo4/forms/typed_record_common.hpp"

#include <array>
#include <vector>

namespace fo4::forms {

struct PackIn {
  std::string editor_id;
  std::optional<RecordBounds> bounds;
  std::optional<std::string> filter;
  std::optional<FormKey> cell;
  std::optional<std::uint32_t> version;
};

struct DualCastData {
  std::string editor_id;
  std::optional<RecordBounds> bounds;
  FormKey projectile;
  FormKey explosion;
  FormKey effect_shader;
  FormKey hit_effect_art;
  FormKey impact_data_set;
  std::uint32_t inherit_scale{0};
};

struct SoundKeywordSound {
  std::uint32_t reverb_class{0};
  FormKey descriptor;

  friend bool operator==(const SoundKeywordSound&, const SoundKeywordSound&) = default;
};

struct SoundKeywordMapping {
  std::string editor_id;
  std::optional<FormKey> primary_descriptor;
  std::optional<FormKey> exterior_tail;
  std::optional<FormKey> vats_descriptor;
  std::optional<float> vats_threshold;
  std::vector<FormKey> keywords;
  std::vector<SoundKeywordSound> sounds;
};

struct CollisionLayer {
  std::string editor_id;
  std::optional<schema::LocalizedString> description;
  std::uint32_t index{0};
  std::array<std::uint8_t, 4> debug_color{};
  std::uint32_t flags{0};
  std::string name;
  std::uint32_t interactables_count{0};
  std::optional<std::vector<FormKey>> collides_with;
};

struct AnimChangeThresholds {
  float directional{0.0F};
  float movement_speed{0.0F};
  float rotation_speed{0.0F};

  friend bool operator==(const AnimChangeThresholds&, const AnimChangeThresholds&) = default;
};

enum class MovementLayout : std::uint8_t { legacy_40, legacy_44, legacy_68, current_112 };

struct MovementSpeed {
  float standing{0.0F};
  float walk{0.0F};
  float run{0.0F};
  float sprint{0.0F};

  friend bool operator==(const MovementSpeed&, const MovementSpeed&) = default;
};

struct MovementSpeeds {
  MovementLayout layout{MovementLayout::current_112};
  MovementSpeed left;
  MovementSpeed right;
  MovementSpeed forward;
  MovementSpeed back;
  MovementSpeed pitch;
  MovementSpeed roll;
  MovementSpeed yaw;
  std::array<float, 3> unknown_angles{};

  friend bool operator==(const MovementSpeeds&, const MovementSpeeds&) = default;
};

struct MovementType {
  std::string editor_id;
  std::optional<std::string> name;
  std::optional<MovementSpeeds> speeds;
  std::optional<AnimChangeThresholds> anim_change_thresholds;
  std::optional<float> float_height;
  std::optional<float> flight_angle_gain;
};

struct ClassRecord {
  std::string editor_id;
  std::optional<schema::LocalizedString> full_name;
  std::optional<schema::LocalizedString> description;
  std::optional<std::string> icon;
  std::optional<std::vector<ObjectProperty>> properties;
  std::array<std::uint8_t, 4> unknown{};
  float bleedout_default{0.0F};
};

struct AssociationType {
  std::string editor_id;
  std::optional<std::string> male_parent_title;
  std::optional<std::string> female_parent_title;
  std::optional<std::string> male_child_title;
  std::optional<std::string> female_child_title;
  std::uint32_t flags{0};
};

PackIn decode_pack_in(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_pack_in(const Plugin& plugin, const PackIn& value);

DualCastData decode_dual_cast_data(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_dual_cast_data(const Plugin& plugin, const DualCastData& value);

SoundKeywordMapping decode_sound_keyword_mapping(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_sound_keyword_mapping(const Plugin& plugin, const SoundKeywordMapping& value);

CollisionLayer decode_collision_layer(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_collision_layer(const Plugin& plugin, const CollisionLayer& value);

MovementType decode_movement_type(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_movement_type(const Plugin& plugin, const MovementType& value);

ClassRecord decode_class(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_class(const Plugin& plugin, const ClassRecord& value);

AssociationType decode_association_type(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_association_type(const Plugin& plugin, const AssociationType& value);

}  // namespace fo4::forms
