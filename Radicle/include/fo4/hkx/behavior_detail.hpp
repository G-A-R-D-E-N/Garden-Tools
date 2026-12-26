#pragma once

#include "fo4/hkx/behavior_graph.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fo4::hkx {

enum class HkxModifierOwnerKind : std::uint8_t { Node = 1, Modifier = 2 };

enum class HkxModifierFieldKind : std::uint8_t {
  Bool = 0,
  Int = 1,
  Real = 2,
  Vector = 3,
  Text = 4,
  Event = 5,
  Variable = 6,
  Node = 7,
};

// Invariant: object indexes the packfile's object list; decoded is false when no generated layout matches or holds the object, and then only object and class_name are set.
struct HkxBehaviorModifier {
  std::size_t object{0};
  std::string class_name;
  std::string name;
  bool decoded{false};
  bool enable{false};
};

// Invariant: owner_index indexes the model's nodes table or the modifiers table as owner_kind says; slot is the entry's index in a modifier list and 0 for a single pointer.
struct HkxBehaviorModifierLink {
  HkxModifierOwnerKind owner_kind{HkxModifierOwnerKind::Node};
  std::size_t owner_index{0};
  std::size_t modifier{0};
  std::string member;
  std::int32_t slot{0};
};

// Invariant: path is the member path inside the modifier, through the data objects it points at; integer holds a Bool, Int, event id, variable index or node index (-1 for none), real holds a Real in [0] or a Vector, and text holds a Text value, an event's string payload or an Int's enum name.
struct HkxBehaviorModifierField {
  std::size_t modifier{0};
  std::string path;
  HkxModifierFieldKind kind{HkxModifierFieldKind::Int};
  std::int64_t integer{0};
  std::array<float, 4> real{};
  std::string text;
};

struct HkxBehaviorModifierBinding {
  std::size_t modifier{0};
  std::string member_path;
  std::int32_t variable_index{-1};
  std::int8_t bit_index{-1};
  std::int8_t binding_type{0};
};

// Invariant: node indexes the model's nodes table; the two modes are the file's raw hkbTransitionEffect values.
struct HkxBehaviorEffectMode {
  std::size_t node{0};
  std::int8_t self_transition_mode{0};
  std::int8_t event_mode{0};
};

// Invariant: fields and bindings of one modifier are contiguous and follow modifier order.
struct HkxBehaviorDetail {
  std::vector<HkxBehaviorModifier> modifiers;
  std::vector<HkxBehaviorModifierLink> links;
  std::vector<HkxBehaviorModifierField> fields;
  std::vector<HkxBehaviorModifierBinding> bindings;
  std::vector<HkxBehaviorEffectMode> effect_modes;
};

// Requires the model read_behavior_model made from this packfile. Constraint: fields covers the members the generated layout types; transforms, 8-bit arrays and pointers other than child modifiers, expression, event range, sequence data and state machine references are not listed; an array is read to its first 4096 entries.
HkxStatus read_behavior_detail(const HkxPackfile& packfile, const HkxGraphModel& model, HkxBehaviorDetail& out);

}  // namespace fo4::hkx
