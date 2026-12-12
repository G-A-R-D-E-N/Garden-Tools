#pragma once

#include "fo4/forms/typed_record_common.hpp"

#include <array>
#include <vector>

namespace fo4::forms {

struct PlacedWaterEffect {
  FormKey reference;
  std::optional<std::uint32_t> type;
};

struct PlacedLinkedReference {
  FormKey keyword_or_reference;
  std::optional<FormKey> reference;
};

struct PlacedActivateParent {
  FormKey reference;
  float delay{0.0F};
};

struct PlacedEnableParent {
  FormKey reference;
  std::uint8_t flags{0};
  std::array<std::uint8_t, 3> reserved{};
};

struct PlacedOwner {
  FormKey owner;
  std::uint32_t reserved_after_owner{0};
  std::uint8_t no_crime{0};
  std::array<std::uint8_t, 3> reserved_after_no_crime{};
};

struct PlacedPositionRotation {
  std::array<float, 3> position{};
  std::array<float, 3> rotation{};
};

struct PlacedRagdollBone {
  std::uint8_t bone_id{0};
  std::array<std::uint8_t, 3> reserved{};
  std::array<float, 3> position{};
  std::array<float, 3> rotation{};

  friend bool operator==(const PlacedRagdollBone&, const PlacedRagdollBone&) = default;
};

struct PlacedProjectile {
  std::vector<std::string> stored_order;
  std::optional<std::string> editor_id;
  std::optional<RawBytes> script_data;
  std::optional<FormKey> projectile;
  std::optional<FormKey> encounter_zone;
  std::optional<float> head_tracking_weight;
  std::optional<float> favor_cost;
  std::vector<PlacedWaterEffect> water_effects;
  std::vector<PlacedLinkedReference> linked_references;
  std::optional<std::uint8_t> parent_activate_only;
  std::vector<PlacedActivateParent> activate_parents;
  std::optional<FormKey> acoustic_parent;
  bool has_activation_point{false};
  std::optional<std::uint32_t> ammo_count;
  bool has_linked_ref_transient{false};
  std::optional<FormKey> layer;
  std::optional<FormKey> material_swap;
  std::optional<FormKey> reference_group;
  std::optional<std::array<float, 3>> water_current_zone;
  std::optional<PlacedEnableParent> enable_parent;
  std::optional<PlacedOwner> ownership;
  std::optional<std::int32_t> faction_rank;
  std::optional<std::vector<PlacedRagdollBone>> ragdoll_bones;
  std::optional<std::array<float, 3>> biped_rotation;
  std::optional<std::uint32_t> health_percent;
  std::optional<FormKey> emittance;
  std::optional<FormKey> multibound_reference;
  bool ignored_by_sandbox{false};
  std::optional<std::vector<FormKey>> location_ref_types;
  std::optional<FormKey> location_reference;
  std::optional<float> scale;
  std::optional<std::array<float, 3>> distant_lod;
  std::optional<PlacedPositionRotation> placement;
  std::optional<std::string> comments;
};

PlacedProjectile decode_placed_projectile(const Plugin& plugin, const FormKey& key);
std::vector<Subrecord> encode_placed_projectile(const Plugin& plugin, const PlacedProjectile& value);

struct WaterCurrent {
  std::optional<FormKey> reference;
  std::optional<FormKey> cell;
  std::optional<RawBytes> unknown;

  friend bool operator==(const WaterCurrent&, const WaterCurrent&) = default;
};

std::vector<WaterCurrent> decode_water_currents(const Plugin& plugin, const FormKey& refr);
std::vector<Subrecord> encode_water_currents(const Plugin& plugin, const std::vector<WaterCurrent>& currents);

}  // namespace fo4::forms
