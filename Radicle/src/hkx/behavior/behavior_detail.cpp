#include "fo4/hkx/behavior_detail.hpp"

#include "fo4/hkx/layout.hpp"
#include "../hkx_read_internal.hpp"
#include "../member_walk.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::hkx {
namespace {

using detail::elements_at;
using detail::Elements;
using detail::in_section;
using detail::k_event_id_members;
using detail::kWalkArrayCap;
using detail::local_target;
using detail::value_at;
using detail::Walker;
using detail::WalkSlot;

constexpr std::size_t k_text_limit = 65536;
constexpr std::size_t k_pointer_size = 8;
constexpr std::size_t k_class_depth = 16;

struct PointerMember {
  std::string_view declaring;
  std::string_view member;
  std::string_view target;
  bool list;
};

constexpr PointerMember k_child_modifiers[] = {
    {"hkbModifierGenerator", "modifier", {}, false},
    {"hkbModifierList", "modifiers", {}, true},
    {"hkbModifierWrapper", "modifier", {}, false},
    {"hkbStateDependentModifier", "modifier", {}, false},
    {"BSModifyOnceModifier", "pOnActivateModifier", {}, false},
    {"BSModifyOnceModifier", "pOnDeactivateModifier", {}, false},
};

constexpr PointerMember k_data_objects[] = {
    {"hkbEvaluateExpressionModifier", "expressions", "hkbExpressionDataArray", false},
    {"hkbEventsFromRangeModifier", "eventRanges", "hkbEventRangeDataArray", false},
    {"hkbSequence", "eventSequencedData", "hkbEventSequencedData", true},
    {"hkbSequence", "realVariableSequencedData", "hkbRealVariableSequencedData", true},
    {"hkbSequence", "boolVariableSequencedData", "hkbBoolVariableSequencedData", true},
    {"hkbSequence", "intVariableSequencedData", "hkbIntVariableSequencedData", true},
    {"hkbSequence", "stringData", "hkbSequenceStringData", false},
};

constexpr PointerMember k_state_machine_refs[] = {
    {"hkbStateDependentModifier", "stateMachine", "hkbStateMachine", false},
    {"BSIStateManagerModifierBSiStateData", "pStateMachine", "hkbStateMachine", false},
};

bool derives(std::string_view class_name, std::string_view base) {
  const HkxClassLayout* layout = find_layout(class_name);
  for (std::size_t hop = 0; layout != nullptr && hop < k_class_depth; ++hop) {
    if (layout->name == base) return true;
    layout = layout->parent.empty() ? nullptr : find_layout(layout->parent);
  }
  return false;
}

std::optional<std::size_t> offset_of(std::string_view class_name, std::string_view member) {
  const HkxClassLayout* layout = find_layout(class_name);
  if (layout == nullptr) return std::nullopt;
  const auto offset = find_member_offset(*layout, member);
  if (!offset) return std::nullopt;
  return static_cast<std::size_t>(*offset);
}

struct Offsets {
  bool ok{true};

  std::size_t member(std::string_view class_name, std::string_view name) {
    const auto offset = offset_of(class_name, name);
    ok = ok && offset.has_value();
    return offset.value_or(0);
  }

  std::size_t node_name{member("hkbNode", "name")};
  std::size_t bindable_set{member("hkbBindable", "variableBindingSet")};
  std::size_t modifier_enable{member("hkbModifier", "enable")};
  std::size_t event_id{member("hkbEventBase", "id")};
  std::size_t event_payload{member("hkbEventBase", "payload")};
  std::size_t payload_text{member("hkbStringEventPayload", "data")};
  std::size_t binding_array{member("hkbVariableBindingSet", "bindings")};
  std::size_t binding_path{member("hkbVariableBindingSetBinding", "memberPath")};
  std::size_t binding_variable{member("hkbVariableBindingSetBinding", "variableIndex")};
  std::size_t binding_bit{member("hkbVariableBindingSetBinding", "bitIndex")};
  std::size_t binding_type{member("hkbVariableBindingSetBinding", "bindingType")};
  std::size_t self_transition_mode{member("hkbTransitionEffect", "selfTransitionMode")};
  std::size_t event_mode{member("hkbTransitionEffect", "eventMode")};
};

class Reader {
 public:
  Reader(const HkxPackfile& packfile, const HkxGraphModel& model, const Offsets& offsets, HkxBehaviorDetail& out)
      : packfile_(packfile),
        section_(packfile.sections[packfile.data_section]),
        model_(model),
        offsets_(offsets),
        out_(out),
        modifier_of_object_(packfile.objects.size(), -1),
        node_of_object_(packfile.objects.size(), -1) {
    for (const HkxRemoteFixup& fixup : section_.global_fixups) {
      if (fixup.section == packfile.data_section && in_section(section_, fixup.destination, 1)) {
        globals_.emplace_back(fixup.source, fixup.destination);
      }
    }
    std::sort(globals_.begin(), globals_.end());
    for (std::size_t i = 0; i < model.nodes.size(); ++i) {
      if (model.nodes[i].object < node_of_object_.size()) {
        node_of_object_[model.nodes[i].object] = static_cast<std::int32_t>(i);
      }
    }
  }

  HkxStatus run() {
    list_modifiers();
    for (std::size_t i = 0; i < model_.nodes.size(); ++i) {
      if (model_.nodes[i].object < packfile_.objects.size()) {
        link_children(packfile_.objects[model_.nodes[i].object], HkxModifierOwnerKind::Node, i);
      }
    }
    for (std::size_t i = 0; i < out_.modifiers.size(); ++i) {
      link_children(packfile_.objects[out_.modifiers[i].object], HkxModifierOwnerKind::Modifier, i);
    }
    for (std::size_t i = 0; i < out_.modifiers.size() && !over_budget_; ++i) {
      if (!out_.modifiers[i].decoded) continue;
      read_bindings(i);
      read_fields(i);
    }
    read_effect_modes();
    return over_budget_ ? HkxStatus::BadSection : HkxStatus::Ok;
  }

  // Requires a slot the walker checked against the section.
  void leaf(std::size_t modifier, const WalkSlot& slot) {
    const std::string_view declaring = slot.declaring;
    if (declaring == "hkbEventBase" || declaring == "hkbModifier" || declaring == "hkbNode" ||
        declaring == "hkbBindable" || declaring == "hkReferencedObject") {
      return;
    }
    HkxBehaviorModifierField field;
    field.modifier = modifier;
    field.path = slot.path;
    switch (slot.kind) {
      case HkxFieldKind::Bool:
        field.kind = HkxModifierFieldKind::Bool;
        field.integer = value_at<std::uint8_t>(section_.data, slot.at) != 0 ? 1 : 0;
        break;
      case HkxFieldKind::Int8: field.integer = value_at<std::int8_t>(section_.data, slot.at); break;
      case HkxFieldKind::Uint8: field.integer = value_at<std::uint8_t>(section_.data, slot.at); break;
      case HkxFieldKind::Int16: field.integer = value_at<std::int16_t>(section_.data, slot.at); break;
      case HkxFieldKind::Uint16: field.integer = value_at<std::uint16_t>(section_.data, slot.at); break;
      case HkxFieldKind::Int32: field.integer = value_at<std::int32_t>(section_.data, slot.at); break;
      case HkxFieldKind::Uint32: field.integer = value_at<std::uint32_t>(section_.data, slot.at); break;
      case HkxFieldKind::Int64: field.integer = value_at<std::int64_t>(section_.data, slot.at); break;
      case HkxFieldKind::Uint64:
        field.integer = static_cast<std::int64_t>(value_at<std::uint64_t>(section_.data, slot.at));
        break;
      case HkxFieldKind::Real:
        field.kind = HkxModifierFieldKind::Real;
        field.real[0] = value_at<float>(section_.data, slot.at);
        break;
      case HkxFieldKind::Vector4:
      case HkxFieldKind::Quaternion:
        field.kind = HkxModifierFieldKind::Vector;
        for (std::size_t lane = 0; lane < 4; ++lane) field.real[lane] = value_at<float>(section_.data, slot.at + lane * 4);
        break;
      case HkxFieldKind::String:
        field.kind = HkxModifierFieldKind::Text;
        field.text = text_at(slot.at);
        break;
      default: return;
    }
    if (field.kind == HkxModifierFieldKind::Int && !slot.element) classify_integer(slot, field);
    push(std::move(field));
  }

  void structure(std::size_t modifier, const WalkSlot& slot, std::string_view type_class) {
    if (type_class == "hkbEventProperty" || type_class == "hkbEvent") {
      if (!in_section(section_, slot.at + offsets_.event_id, 4)) return;
      HkxBehaviorModifierField field;
      field.modifier = modifier;
      field.path = slot.path;
      field.kind = HkxModifierFieldKind::Event;
      field.integer = value_at<std::int32_t>(section_.data, slot.at + offsets_.event_id);
      field.text = payload_at(slot.at + offsets_.event_payload);
      push(std::move(field));
      return;
    }
    for (const PointerMember& row : k_state_machine_refs) {
      if (row.declaring != type_class) continue;
      if (const auto offset = offset_of(row.declaring, row.member)) {
        push_node(modifier, slot.at + *offset, slot.path + "." + std::string(row.member));
      }
    }
  }

 private:
  const HkxPackfile& packfile_;
  const HkxSection& section_;
  const HkxGraphModel& model_;
  const Offsets& offsets_;
  HkxBehaviorDetail& out_;
  std::vector<std::int32_t> modifier_of_object_;
  std::vector<std::int32_t> node_of_object_;
  std::vector<std::pair<std::size_t, std::size_t>> globals_;
  std::size_t rows_{0};
  std::size_t list_visits_{0};
  std::size_t text_bytes_{0};
  bool over_budget_{false};

  // Invariant: rows, list visits and text are bounded by the section size, so shared arrays in a hostile file cannot multiply them.
  bool room(std::size_t& used) {
    if (used >= section_.data.size()) over_budget_ = true;
    if (over_budget_) return false;
    ++used;
    return true;
  }

  void push(HkxBehaviorModifierField&& field) {
    if (room(rows_)) out_.fields.push_back(std::move(field));
  }

  std::optional<std::size_t> pointer_to(std::size_t field) const {
    if (const auto local = local_target(section_, field)) return local;
    const auto found = std::lower_bound(globals_.begin(), globals_.end(), field,
                                        [](const auto& entry, std::size_t value) { return entry.first < value; });
    if (found == globals_.end() || found->first != field) return std::nullopt;
    return found->second;
  }

  std::int32_t target_of(std::size_t field) const {
    if (!in_section(section_, field, k_pointer_size)) return -1;
    const auto target = pointer_to(field);
    if (!target) return -1;
    const auto& objects = packfile_.objects;
    const auto after = std::upper_bound(objects.begin(), objects.end(), *target,
                                        [](std::size_t value, const HkxObjectView& object) { return value < object.offset; });
    if (after == objects.begin() || (after - 1)->offset != *target) return -1;
    return static_cast<std::int32_t>(after - 1 - objects.begin());
  }

  bool decodable(const HkxObjectView& object) const {
    const HkxClassLayout* layout = find_layout(object.class_name, object.signature);
    return layout != nullptr && detail::holds_layout(object, *layout);
  }

  std::string text_at(std::size_t field) {
    if (over_budget_ || !in_section(section_, field, k_pointer_size)) return {};
    const auto target = local_target(section_, field);
    if (!target || *target >= section_.data.size()) return {};
    const auto* begin = reinterpret_cast<const char*>(section_.data.data() + *target);
    const auto* end = static_cast<const char*>(std::memchr(begin, 0, std::min(section_.data.size() - *target, k_text_limit)));
    if (end == nullptr) return {};
    text_bytes_ += static_cast<std::size_t>(end - begin) + 1;
    if (text_bytes_ > 16 * section_.data.size()) {
      over_budget_ = true;
      return {};
    }
    return std::string(begin, end);
  }

  std::string payload_at(std::size_t field) {
    const std::int32_t payload = target_of(field);
    if (payload < 0) return {};
    const HkxObjectView& object = packfile_.objects[static_cast<std::size_t>(payload)];
    if (object.class_name != "hkbStringEventPayload" || !decodable(object)) return {};
    return text_at(object.offset + offsets_.payload_text);
  }

  template <typename Visit>
  void pointers(const HkxObjectView& object, const PointerMember& row, Visit visit) {
    if (!derives(object.class_name, row.declaring) || !decodable(object)) return;
    const auto offset = offset_of(row.declaring, row.member);
    if (!offset) return;
    const std::size_t at = object.offset + *offset;
    if (!row.list) {
      visit(at, std::int32_t{0}, std::string(row.member));
      return;
    }
    Elements slots;
    if (elements_at(section_, at, k_pointer_size, k_pointer_size, slots) != HkxStatus::Ok) return;
    for (std::size_t i = 0; i < std::min(slots.count, kWalkArrayCap) && room(list_visits_); ++i) {
      visit(slots.first + i * k_pointer_size, static_cast<std::int32_t>(i),
            std::string(row.member) + "[" + std::to_string(i) + "]");
    }
  }

  void list_modifiers() {
    const auto& objects = packfile_.objects;
    std::vector<bool> listed(objects.size(), false);
    for (std::size_t i = 0; i < objects.size(); ++i) {
      if (derives(objects[i].class_name, "hkbModifier")) listed[i] = true;
      for (const PointerMember& row : k_child_modifiers) {
        pointers(objects[i], row, [&](std::size_t field, std::int32_t, const std::string&) {
          const std::int32_t child = target_of(field);
          if (child >= 0 && find_layout(objects[static_cast<std::size_t>(child)].class_name) == nullptr) {
            listed[static_cast<std::size_t>(child)] = true;
          }
        });
      }
    }
    for (std::size_t i = 0; i < objects.size(); ++i) {
      if (!listed[i]) continue;
      HkxBehaviorModifier modifier;
      modifier.object = i;
      modifier.class_name = std::string(objects[i].class_name);
      modifier.decoded = derives(objects[i].class_name, "hkbModifier") && decodable(objects[i]);
      if (modifier.decoded) {
        modifier.name = text_at(objects[i].offset + offsets_.node_name);
        modifier.enable = value_at<std::uint8_t>(section_.data, objects[i].offset + offsets_.modifier_enable) != 0;
      }
      modifier_of_object_[i] = static_cast<std::int32_t>(out_.modifiers.size());
      out_.modifiers.push_back(std::move(modifier));
    }
  }

  void link_children(const HkxObjectView& owner, HkxModifierOwnerKind kind, std::size_t index) {
    for (const PointerMember& row : k_child_modifiers) {
      pointers(owner, row, [&](std::size_t field, std::int32_t slot, const std::string&) {
        const std::int32_t child = target_of(field);
        if (child < 0 || modifier_of_object_[static_cast<std::size_t>(child)] < 0 || !room(rows_)) return;
        out_.links.push_back({kind, index, static_cast<std::size_t>(modifier_of_object_[static_cast<std::size_t>(child)]),
                              std::string(row.member), slot});
      });
    }
  }

  void read_bindings(std::size_t modifier) {
    const HkxObjectView& owner = packfile_.objects[out_.modifiers[modifier].object];
    const std::int32_t set = target_of(owner.offset + offsets_.bindable_set);
    if (set < 0) return;
    const HkxObjectView& object = packfile_.objects[static_cast<std::size_t>(set)];
    const HkxClassLayout* row_layout = find_layout("hkbVariableBindingSetBinding");
    if (object.class_name != "hkbVariableBindingSet" || !decodable(object) || row_layout == nullptr) return;
    Elements rows;
    if (elements_at(section_, object.offset + offsets_.binding_array, k_pointer_size, row_layout->size, rows) !=
        HkxStatus::Ok) {
      return;
    }
    for (std::size_t i = 0; i < std::min(rows.count, kWalkArrayCap) && room(rows_); ++i) {
      const std::size_t row = rows.first + i * row_layout->size;
      HkxBehaviorModifierBinding binding;
      binding.modifier = modifier;
      binding.member_path = text_at(row + offsets_.binding_path);
      binding.variable_index = value_at<std::int32_t>(section_.data, row + offsets_.binding_variable);
      binding.bit_index = value_at<std::int8_t>(section_.data, row + offsets_.binding_bit);
      binding.binding_type = value_at<std::int8_t>(section_.data, row + offsets_.binding_type);
      out_.bindings.push_back(std::move(binding));
    }
  }

  void read_fields(std::size_t modifier);

  void classify_integer(const WalkSlot& slot, HkxBehaviorModifierField& field) const {
    for (const auto& row : k_event_id_members) {
      if (row.declaring == slot.declaring && row.member == slot.member) {
        field.kind = HkxModifierFieldKind::Event;
        return;
      }
    }
    if ((slot.declaring == "hkbExpressionData" && slot.member == "assignmentVariableIndex") ||
        (slot.declaring.ends_with("VariableSequencedData") && slot.member == "variableIndex")) {
      field.kind = HkxModifierFieldKind::Variable;
      return;
    }
    if (slot.layout->enumeration != nullptr) {
      field.text = enum_value_name(*slot.layout->enumeration, slot.layout->type.starts_with("flags"), field.integer);
    }
  }

  void push_node(std::size_t modifier, std::size_t field_at, std::string path) {
    const std::int32_t target = target_of(field_at);
    HkxBehaviorModifierField field;
    field.modifier = modifier;
    field.path = std::move(path);
    field.kind = HkxModifierFieldKind::Node;
    field.integer = target >= 0 ? node_of_object_[static_cast<std::size_t>(target)] : -1;
    push(std::move(field));
  }

  void read_effect_modes() {
    for (std::size_t i = 0; i < model_.nodes.size(); ++i) {
      if (model_.nodes[i].object >= packfile_.objects.size()) continue;
      const HkxObjectView& object = packfile_.objects[model_.nodes[i].object];
      if (!derives(object.class_name, "hkbTransitionEffect") || !decodable(object)) continue;
      HkxBehaviorEffectMode mode;
      mode.node = i;
      mode.self_transition_mode = value_at<std::int8_t>(section_.data, object.offset + offsets_.self_transition_mode);
      mode.event_mode = value_at<std::int8_t>(section_.data, object.offset + offsets_.event_mode);
      out_.effect_modes.push_back(mode);
    }
  }
};

struct FieldVisitor {
  Reader& reader;
  std::size_t modifier;

  void leaf(const WalkSlot& slot) { reader.leaf(modifier, slot); }
  void structure(const WalkSlot& slot, std::string_view type_class) { reader.structure(modifier, slot, type_class); }
};

void Reader::read_fields(std::size_t modifier) {
  const HkxObjectView& object = packfile_.objects[out_.modifiers[modifier].object];
  FieldVisitor visitor{*this, modifier};
  Walker<FieldVisitor> walker(section_, visitor);
  walker.object(object);
  for (const PointerMember& row : k_data_objects) {
    pointers(object, row, [&](std::size_t field, std::int32_t, const std::string& path) {
      const std::int32_t target = target_of(field);
      if (target < 0) return;
      const HkxObjectView& data = packfile_.objects[static_cast<std::size_t>(target)];
      if (data.class_name == row.target) walker.object(data, path);
    });
  }
  for (const PointerMember& row : k_state_machine_refs) {
    pointers(object, row, [&](std::size_t field, std::int32_t, const std::string& path) {
      push_node(modifier, field, path);
    });
  }
}

}  // namespace

HkxStatus read_behavior_detail(const HkxPackfile& packfile, const HkxGraphModel& model, HkxBehaviorDetail& out) {
  out = HkxBehaviorDetail{};
  if (packfile.pointer_size != k_pointer_size || packfile.data_section >= packfile.sections.size()) {
    return HkxStatus::UnsupportedLayout;
  }
  const Offsets offsets;
  if (!offsets.ok) return HkxStatus::UnsupportedLayout;
  HkxBehaviorDetail built;
  const HkxStatus status = Reader(packfile, model, offsets, built).run();
  if (status == HkxStatus::Ok) out = std::move(built);
  return status;
}

}  // namespace fo4::hkx
