#pragma once

#include "fo4/forms/typed_record_common.hpp"

#include <array>
#include <vector>

namespace fo4::forms {

struct ActionRecord {
  std::string editor_id;
  std::optional<std::array<std::uint8_t, 4>> color;
  std::optional<std::string> notes;
  std::optional<std::uint32_t> type;
  std::optional<FormKey> attraction_rule;
  std::optional<schema::LocalizedString> full_name;
};

struct LocationReferenceType {
  std::string editor_id;
  std::optional<std::array<std::uint8_t, 4>> color;
  std::optional<std::uint32_t> type;
};

struct AimModelData {
  float cone_min_angle{0.0F};
  float cone_max_angle{0.0F};
  float cone_increase_per_shot{0.0F};
  float cone_decrease_per_second{0.0F};
  std::uint32_t cone_decrease_delay_ms{0};
  float cone_sneak_mult{0.0F};
  float recoil_diminish_spring_force{0.0F};
  float recoil_diminish_sights_mult{0.0F};
  float recoil_max_per_shot{0.0F};
  float recoil_min_per_shot{0.0F};
  float recoil_hip_mult{0.0F};
  std::uint32_t runaway_recoil_shots{0};
  float recoil_arc{0.0F};
  float recoil_arc_rotate{0.0F};
  float cone_iron_sights_mult{0.0F};
  float base_stability{0.0F};
};

struct AimModel {
  std::string editor_id;
  std::optional<AimModelData> data;
};

struct AttractionRuleData {
  float radius{0.0F};
  float min_delay{0.0F};
  float max_delay{0.0F};
  std::uint8_t requires_line_of_sight{0};
  std::uint8_t combat_target{0};
  std::array<std::uint8_t, 2> reserved{};
};

struct AttractionRule {
  std::string editor_id;
  std::optional<AttractionRuleData> data;
};

struct DefaultObject {
  std::string editor_id;
  std::optional<LooseLink> object;
};

struct DialogView {
  std::string editor_id;
  std::optional<FormKey> quest;
  std::optional<FormKey> branch;
  std::optional<RawBytes> unused_enam;
  std::optional<RawBytes> unused_dnam;
};

struct DamageTypeEntry {
  FormKey actor_value;
  FormKey spell;

  friend bool operator==(const DamageTypeEntry&, const DamageTypeEntry&) = default;
};

struct DamageType {
  std::string editor_id;
  std::optional<std::vector<std::uint32_t>> actor_value_indices;
  std::optional<std::vector<DamageTypeEntry>> damage_types;
};

struct EquipType {
  std::string editor_id;
  std::optional<std::vector<FormKey>> slot_parents;
  std::optional<std::uint32_t> flags;
  std::optional<LooseLink> condition_actor_value;
};

struct PlayerReference {
  std::string editor_id;
  std::optional<FormKey> player;
};

struct RelationshipData {
  FormKey parent;
  FormKey child;
  std::uint8_t rank{0};
  std::array<std::uint8_t, 2> unknown{};
  std::uint8_t flags{0};
  FormKey association_type;

  friend bool operator==(const RelationshipData&, const RelationshipData&) = default;
};

struct Relationship {
  std::string editor_id;
  std::optional<RelationshipData> data;
};

struct VisualEffectData {
  FormKey effect_art;
  FormKey shader;
  std::uint32_t flags{0};

  friend bool operator==(const VisualEffectData&, const VisualEffectData&) = default;
};

struct VisualEffect {
  std::string editor_id;
  std::optional<VisualEffectData> data;
};

struct ReferenceGroup {
  std::string editor_id;
  std::optional<std::string> name;
  std::optional<FormKey> reference;
  std::optional<FormKey> pack_in;
};

struct VoiceType {
  std::string editor_id;
  std::optional<std::uint8_t> flags;
};

struct ZoomData {
  float fov_mult{1.0F};
  std::uint32_t overlay{0};
  FormKey imagespace_modifier;
  std::array<float, 3> camera_offset{};
};

struct Zoom {
  std::string editor_id;
  std::optional<ZoomData> data;
};

ActionRecord decode_action(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_action(const Plugin& plugin, const ActionRecord& value);

LocationReferenceType decode_location_reference_type(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_location_reference_type(const Plugin& plugin, const LocationReferenceType& value);

AimModel decode_aim_model(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_aim_model(const Plugin& plugin, const AimModel& value);

AttractionRule decode_attraction_rule(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_attraction_rule(const Plugin& plugin, const AttractionRule& value);

DefaultObject decode_default_object(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_default_object(const Plugin& plugin, const DefaultObject& value);

DialogView decode_dialog_view(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_dialog_view(const Plugin& plugin, const DialogView& value);

DamageType decode_damage_type(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_damage_type(const Plugin& plugin, const DamageType& value);

EquipType decode_equip_type(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_equip_type(const Plugin& plugin, const EquipType& value);

PlayerReference decode_player_reference(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_player_reference(const Plugin& plugin, const PlayerReference& value);

Relationship decode_relationship(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_relationship(const Plugin& plugin, const Relationship& value);

VisualEffect decode_visual_effect(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_visual_effect(const Plugin& plugin, const VisualEffect& value);

ReferenceGroup decode_reference_group(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_reference_group(const Plugin& plugin, const ReferenceGroup& value);

VoiceType decode_voice_type(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_voice_type(const Plugin& plugin, const VoiceType& value);

Zoom decode_zoom(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_zoom(const Plugin& plugin, const Zoom& value);

}  // namespace fo4::forms
