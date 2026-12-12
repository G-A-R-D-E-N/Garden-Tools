#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/schema/localized_fields.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fo4::forms {

class TypedRecordError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

using RawBytes = std::vector<std::byte>;

struct LooseLink {
  FormKey key;
  std::optional<std::uint32_t> unresolved;

  friend bool operator==(const LooseLink&, const LooseLink&) = default;
};

struct RecordBounds {
  std::array<std::int16_t, 6> values{};

  friend bool operator==(const RecordBounds&, const RecordBounds&) = default;
};

struct ModelBlock {
  std::string path;
  std::optional<RawBytes> texture_data;
  std::optional<float> color_remapping;
  std::optional<FormKey> material_swap;
  std::optional<std::uint8_t> flags;

  friend bool operator==(const ModelBlock&, const ModelBlock&) = default;
};

struct DestructionStageData {
  std::uint8_t health_percent{0};
  std::uint8_t index{0};
  std::uint8_t model_damage_stage{0};
  std::uint8_t flags{0};
  std::int32_t self_damage_per_second{0};
  FormKey explosion;
  FormKey debris;
  std::int32_t debris_count{0};

  friend bool operator==(const DestructionStageData&, const DestructionStageData&) = default;
};

struct DestructionStageModel {
  std::string path;
  std::optional<RawBytes> texture_data;
  std::optional<float> color_remapping;
  std::optional<FormKey> material_swap;

  friend bool operator==(const DestructionStageModel&, const DestructionStageModel&) = default;
};

struct DestructionStage {
  DestructionStageData data;
  std::optional<std::string> sequence_name;
  std::optional<DestructionStageModel> model;

  friend bool operator==(const DestructionStage&, const DestructionStage&) = default;
};

struct DestructionResistance {
  FormKey damage_type;
  std::uint32_t value{0};

  friend bool operator==(const DestructionResistance&, const DestructionResistance&) = default;
};

struct Destructible {
  std::int32_t health{0};
  std::uint8_t stage_count{0};
  std::uint8_t flags{0};
  std::array<std::uint8_t, 2> reserved{};
  std::optional<std::vector<DestructionResistance>> resistances;
  std::vector<DestructionStage> stages;

  friend bool operator==(const Destructible&, const Destructible&) = default;
};

struct ObjectProperty {
  FormKey actor_value;
  float value{0.0F};

  friend bool operator==(const ObjectProperty&, const ObjectProperty&) = default;
};

}  // namespace fo4::forms
