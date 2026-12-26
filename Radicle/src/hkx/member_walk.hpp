#pragma once

#include "fo4/hkx/layout.hpp"
#include "hkx_read_internal.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace fo4::hkx::detail {

constexpr std::size_t kWalkDepth = 8;
constexpr std::size_t kWalkArrayCap = 4096;
constexpr std::size_t kWalkLeafCap = 20000;

inline std::size_t kind_width(HkxFieldKind kind) {
  switch (kind) {
    case HkxFieldKind::Bool:
    case HkxFieldKind::Int8:
    case HkxFieldKind::Uint8: return 1;
    case HkxFieldKind::Int16:
    case HkxFieldKind::Uint16:
    case HkxFieldKind::Half: return 2;
    case HkxFieldKind::Int32:
    case HkxFieldKind::Uint32:
    case HkxFieldKind::Real: return 4;
    case HkxFieldKind::Int64:
    case HkxFieldKind::Uint64:
    case HkxFieldKind::String: return 8;
    case HkxFieldKind::Vector4:
    case HkxFieldKind::Quaternion: return 16;
    case HkxFieldKind::QsTransform:
    case HkxFieldKind::Matrix3: return 48;
    case HkxFieldKind::Transform: return 64;
    default: return 0;
  }
}

struct WalkSlot {
  const std::string& path;
  std::string_view declaring;
  std::string_view member;
  HkxFieldKind kind;
  std::size_t at;
  bool element;
  const HkxMemberLayout* layout;
};

// Constraint: walks only members the layout types (written scalars, strings, vectors and matrices, inline structs, arrays of them); 8-bit arrays, half, relative arrays, pointers and every Other member are not read, and the walk is bounded by depth, array length and leaves per object.
template <typename Visitor>
class Walker {
 public:
  Walker(const HkxSection& section, Visitor& visitor) : section_(section), visitor_(visitor) {}

  void object(const HkxObjectView& view, const std::string& prefix = {}) {
    leaves_ = 0;
    const HkxClassLayout* layout = find_layout(view.class_name, view.signature);
    if (layout == nullptr || view.data.size() < layout->size) return;
    members(*layout, view.offset, prefix, 0);
  }

 private:
  void members(const HkxClassLayout& top, std::size_t base, const std::string& prefix, std::size_t depth) {
    const HkxClassLayout* layout = &top;
    for (std::size_t hop = 0; layout != nullptr && hop < kWalkDepth; ++hop) {
      for (const HkxMemberLayout& member : layout->members) {
        if (leaves_ >= kWalkLeafCap) return;
        const std::string path = prefix.empty() ? std::string(member.name) : prefix + "." + std::string(member.name);
        const std::size_t at = base + member.offset;
        switch (member.kind) {
          case HkxFieldKind::Other:
          case HkxFieldKind::RelArray: break;
          case HkxFieldKind::Struct: structure(layout->name, member, find_layout(member.type_class), at, path, depth, false); break;
          case HkxFieldKind::Array: array(layout->name, member, at, path, depth); break;
          default: scalar(layout->name, member, member.kind, at, path, false); break;
        }
      }
      layout = layout->parent.empty() ? nullptr : find_layout(layout->parent);
    }
  }

  void scalar(std::string_view declaring, const HkxMemberLayout& member, HkxFieldKind kind, std::size_t at,
              const std::string& path, bool element) {
    if (!in_section(section_, at, kind_width(kind))) return;
    ++leaves_;
    visitor_.leaf(WalkSlot{path, declaring, member.name, kind, at, element, &member});
  }

  void structure(std::string_view declaring, const HkxMemberLayout& member, const HkxClassLayout* layout, std::size_t at,
                 const std::string& path, std::size_t depth, bool element) {
    if (layout == nullptr || depth >= kWalkDepth || !in_section(section_, at, layout->size)) return;
    ++leaves_;
    visitor_.structure(WalkSlot{path, declaring, member.name, HkxFieldKind::Struct, at, element, &member}, member.type_class);
    members(*layout, at, path, depth + 1);
  }

  void array(std::string_view declaring, const HkxMemberLayout& member, std::size_t at, const std::string& path,
             std::size_t depth) {
    std::size_t stride = kind_width(member.element);
    const HkxClassLayout* element_layout = nullptr;
    if (member.element == HkxFieldKind::Struct) {
      element_layout = find_layout(member.type_class);
      stride = element_layout == nullptr ? 0 : element_layout->size;
    }
    if (stride == 0 || member.element == HkxFieldKind::Int8 || member.element == HkxFieldKind::Uint8) return;
    Elements elements;
    if (elements_at(section_, at, 8, stride, elements) != HkxStatus::Ok) return;
    const std::size_t count = std::min(elements.count, kWalkArrayCap);
    for (std::size_t i = 0; i < count && leaves_ < kWalkLeafCap; ++i) {
      const std::string element_path = path + "[" + std::to_string(i) + "]";
      const std::size_t element_at = elements.first + i * stride;
      if (member.element == HkxFieldKind::Struct) {
        structure(declaring, member, element_layout, element_at, element_path, depth, true);
      } else {
        scalar(declaring, member, member.element, element_at, element_path, true);
      }
    }
  }

  const HkxSection& section_;
  Visitor& visitor_;
  std::size_t leaves_{0};
};

struct EventMember {
  std::string_view declaring;
  std::string_view member;
};

// Constraint: each row is a plain int32 event id member that HavokClassTypes.json marks as written; struct slots typed hkbEventProperty or hkbEvent need no row.
constexpr EventMember k_event_id_members[] = {
    {"BSDirectAtCapturePoseModifier", "capturePoseEventId"},
    {"BSDirectAtModifier", "useCurrentSourceBonePoseEventId"},
    {"BSDirectAtModifier", "snapToTargetEventId"},
    {"BSLookAtCapturePoseModifier", "capturePoseEventId"},
    {"BSLookAtModifier", "restoreDefaultRefPosEventId"},
    {"BSLookAtModifier", "snapToTargetEventId"},
    {"hkbEventDrivenModifier", "activateEventId"},
    {"hkbEventDrivenModifier", "deactivateEventId"},
    {"hkbMoveBoneAttachmentModifier", "activateEventId"},
    {"hkbSequence", "enableEventId"},
    {"hkbSequence", "disableEventId"},
    {"hkbLayer", "onEventId"},
    {"hkbLayer", "offEventId"},
    {"hkbPoseMatchingGenerator", "startPlayingEventId"},
    {"hkbPoseMatchingGenerator", "startMatchingEventId"},
    {"hkbExpressionData", "assignmentEventIndex"},
};

}  // namespace fo4::hkx::detail
