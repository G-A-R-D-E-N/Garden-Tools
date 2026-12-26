#include "fo4/hkx/scene_metadata.hpp"

#include "fo4/binary/raw.hpp"
#include "hkx_read_internal.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::hkx {
namespace {

using fo4::binary::raw::read_f32;
using fo4::binary::raw::read_i32;
using fo4::binary::raw::read_u32;
using fo4::binary::raw::read_u8;

constexpr std::string_view kSceneClass = "hkxScene";
constexpr std::string_view kEnvironmentClass = "hkxEnvironment";
constexpr std::string_view kEnvironmentVarClass = "hkxEnvironmentVariable";
constexpr std::string_view kAlignOptionsClass = "hkAlignSceneToNodeOptions";
constexpr std::size_t kMaxEnvironmentVariables = 4096;
constexpr float kAxisSnapCosine = 0.999f;

const HkxClassLayout* resolve_layout(std::string_view class_name, std::uint32_t signature,
                                     std::span<const HkxClassLayout> verified_layouts) {
  for (const HkxClassLayout& layout : verified_layouts) {
    if (layout.name == class_name && layout.signature == signature) return &layout;
  }
  return find_layout(class_name, signature);
}

const HkxClassLayout* resolve_struct_layout(std::string_view class_name,
                                            std::span<const HkxClassLayout> verified_layouts) {
  for (const HkxClassLayout& layout : verified_layouts) {
    if (layout.name == class_name) return &layout;
  }
  return find_layout(class_name);
}

const HkxMemberLayout* find_member(const HkxClassLayout& layout, std::string_view member_name,
                                   std::span<const HkxClassLayout> verified_layouts) {
  const HkxClassLayout* current = &layout;
  for (int hops = 0; current != nullptr && hops < 16; ++hops) {
    for (const HkxMemberLayout& member : current->members) {
      if (member.name == member_name) return &member;
    }
    if (current->parent.empty()) break;
    current = resolve_struct_layout(current->parent, verified_layouts);
  }
  return nullptr;
}

std::int32_t object_at_offset(const HkxPackfile& packfile, std::uint32_t offset) {
  const auto found = std::lower_bound(
      packfile.objects.begin(), packfile.objects.end(), offset,
      [](const HkxObjectView& object, std::uint32_t value) { return object.offset < value; });
  if (found == packfile.objects.end() || found->offset != offset) return -1;
  return static_cast<std::int32_t>(found - packfile.objects.begin());
}

std::optional<std::string> read_string_ptr(const HkxSection& section, std::size_t field_offset,
                                           std::vector<std::string>& diagnostics, std::string_view label) {
  const auto target = detail::local_target(section, field_offset);
  if (!target) return std::nullopt;
  const auto text = cstring_at(section.data, *target);
  if (!text) {
    diagnostics.push_back(std::string(label) + ": string pointer is not null-terminated");
    return std::nullopt;
  }
  return detail::printable_text(*text);
}

std::optional<bool> read_bool_member(const HkxObjectView& object, const HkxClassLayout& layout,
                                     std::span<const HkxClassLayout> verified_layouts, std::string_view member_name) {
  const HkxMemberLayout* member = find_member(layout, member_name, verified_layouts);
  if (member == nullptr || member->offset >= object.data.size()) return std::nullopt;
  const std::uint8_t raw = read_u8(object.data, member->offset);
  if (raw > 1U) return std::nullopt;
  return raw != 0U;
}

std::optional<float> read_real_member(const HkxObjectView& object, const HkxClassLayout& layout,
                                      std::span<const HkxClassLayout> verified_layouts, std::string_view member_name) {
  const HkxMemberLayout* member = find_member(layout, member_name, verified_layouts);
  if (member == nullptr || member->offset + sizeof(float) > object.data.size()) return std::nullopt;
  const float value = read_f32(object.data, member->offset);
  if (!std::isfinite(value)) return std::nullopt;
  return value;
}

std::optional<std::uint32_t> read_u32_member(const HkxObjectView& object, const HkxClassLayout& layout,
                                             std::span<const HkxClassLayout> verified_layouts,
                                             std::string_view member_name) {
  const HkxMemberLayout* member = find_member(layout, member_name, verified_layouts);
  if (member == nullptr || member->offset + sizeof(std::uint32_t) > object.data.size()) return std::nullopt;
  return read_u32(object.data, member->offset);
}

std::optional<std::int32_t> read_i32_member(const HkxObjectView& object, const HkxClassLayout& layout,
                                            std::span<const HkxClassLayout> verified_layouts,
                                            std::string_view member_name) {
  const HkxMemberLayout* member = find_member(layout, member_name, verified_layouts);
  if (member == nullptr || member->offset + sizeof(std::int32_t) > object.data.size()) return std::nullopt;
  return read_i32(object.data, member->offset);
}

void read_scene_transform_and_units(const HkxObjectView& object, const HkxClassLayout& layout,
                                    std::span<const HkxClassLayout> verified_layouts, HkxSceneUnitInfo& units) {
  if (const auto scale = read_real_member(object, layout, verified_layouts, "unitScale")) {
    if (*scale > 0.0f) units.applied_scale = *scale;
  }

  if (const HkxMemberLayout* up_member = find_member(layout, "upAxis", verified_layouts)) {
    if (up_member->offset + 3U * sizeof(float) <= object.data.size()) {
      const std::array<float, 3> axis{read_f32(object.data, up_member->offset),
                                      read_f32(object.data, up_member->offset + 4U),
                                      read_f32(object.data, up_member->offset + 8U)};
      if (std::isfinite(axis[0]) && std::isfinite(axis[1]) && std::isfinite(axis[2])) {
        units.up_axis = axis;
        units.inferred_up_axis = classify_up_axis(axis);
      }
    }
  }

  const HkxMemberLayout* transform_member = find_member(layout, "appliedTransform", verified_layouts);
  if (transform_member == nullptr) return;
  const std::size_t off = transform_member->offset;
  if (off + 12U * sizeof(float) > object.data.size()) return;

  // Havok hkMatrix3 is 3 padded hkVector4 columns (48 bytes / 12 floats):
  // col0=[0..2], pad=[3], col1=[4..6], pad=[7], col2=[8..10], pad=[11].
  std::array<float, 12> mat{};
  for (std::size_t i = 0; i < 12U; ++i) {
    mat[i] = read_f32(object.data, off + i * sizeof(float));
    if (i % 4U != 3U && !std::isfinite(mat[i])) return;
  }
  units.applied_transform = mat;

  // Compute uniform scale from basis vector lengths when no explicit unitScale was present.
  if (!units.applied_scale) {
    const float sx = std::sqrt(mat[0] * mat[0] + mat[1] * mat[1] + mat[2] * mat[2]);
    if (std::isfinite(sx) && sx > 0.0f) units.applied_scale = sx;
  }
  if (!units.up_axis) {
    const std::array<float, 3> col_z{mat[8], mat[9], mat[10]};
    const HkxUpAxis classified = classify_up_axis(col_z);
    if (classified != HkxUpAxis::Unknown) {
      units.up_axis = col_z;
      units.inferred_up_axis = classified;
    }
  }
}

HkxSceneMetadata decode_scene_object(const HkxPackfile& packfile, const HkxSection& section, std::size_t index,
                                     std::span<const HkxClassLayout> verified_layouts) {
  const HkxObjectView& object = packfile.objects[index];
  HkxSceneMetadata out;
  out.object = index;
  out.signature = object.signature;
  const HkxClassLayout* layout = resolve_layout(object.class_name, object.signature, verified_layouts);
  if (layout == nullptr || !detail::holds_layout(object, *layout)) {
    out.diagnostics.push_back("hkxScene: no verified layout matching signature; metadata left undecoded");
    return out;
  }
  out.layout_known = true;

  if (const HkxMemberLayout* m = find_member(*layout, "modeller", verified_layouts)) {
    if (auto text = read_string_ptr(section, object.offset + m->offset, out.diagnostics, "hkxScene.modeller")) {
      out.modeller = std::move(*text);
    }
  }
  if (const HkxMemberLayout* m = find_member(*layout, "asset", verified_layouts)) {
    if (auto text = read_string_ptr(section, object.offset + m->offset, out.diagnostics, "hkxScene.asset")) {
      out.asset = std::move(*text);
    }
  }
  out.scene_length = read_real_member(object, *layout, verified_layouts, "sceneLength");
  out.num_frames = read_u32_member(object, *layout, verified_layouts, "numFrames");
  read_scene_transform_and_units(object, *layout, verified_layouts, out.units);

  if (const HkxMemberLayout* root_member = find_member(*layout, "rootNode", verified_layouts)) {
    if (const auto target = detail::pointer_target(packfile, section, object.offset + root_member->offset)) {
      out.root_node_object = object_at_offset(packfile, static_cast<std::uint32_t>(*target));
    }
  }
  return out;
}

HkxEnvironmentMetadata decode_environment_object(const HkxPackfile& packfile, const HkxSection& section,
                                                 std::size_t index, std::span<const HkxClassLayout> verified_layouts) {
  const HkxObjectView& object = packfile.objects[index];
  HkxEnvironmentMetadata out;
  out.object = index;
  out.signature = object.signature;
  const HkxClassLayout* layout = resolve_layout(object.class_name, object.signature, verified_layouts);
  if (layout == nullptr || !detail::holds_layout(object, *layout)) {
    out.diagnostics.push_back("hkxEnvironment: no verified layout matching signature; variables left undecoded");
    return out;
  }
  out.layout_known = true;

  const HkxMemberLayout* vars_member = find_member(*layout, "variables", verified_layouts);
  const HkxClassLayout* var_layout = resolve_struct_layout(kEnvironmentVarClass, verified_layouts);
  if (vars_member == nullptr || var_layout == nullptr || var_layout->size == 0U) {
    out.diagnostics.push_back("hkxEnvironment: missing variables or hkxEnvironmentVariable layout");
    return out;
  }
  const HkxMemberLayout* name_member = find_member(*var_layout, "name", verified_layouts);
  const HkxMemberLayout* value_member = find_member(*var_layout, "value", verified_layouts);
  if (name_member == nullptr || value_member == nullptr) {
    out.diagnostics.push_back("hkxEnvironmentVariable: missing name or value member in layout");
    return out;
  }

  detail::Elements elements;
  const HkxStatus status = detail::elements_at(section, object.offset + vars_member->offset, packfile.pointer_size,
                                               var_layout->size, elements);
  if (status != HkxStatus::Ok || elements.count > kMaxEnvironmentVariables) {
    out.diagnostics.push_back("hkxEnvironment.variables: array header or target is out of range");
    return out;
  }

  out.variables.reserve(elements.count);
  for (std::size_t i = 0; i < elements.count; ++i) {
    const std::size_t entry = elements.first + i * var_layout->size;
    HkxEnvironmentVariable row;
    if (auto n = read_string_ptr(section, entry + name_member->offset, out.diagnostics, "hkxEnvironmentVariable.name")) {
      row.name = std::move(*n);
    }
    if (auto v =
            read_string_ptr(section, entry + value_member->offset, out.diagnostics, "hkxEnvironmentVariable.value")) {
      row.value = std::move(*v);
    }
    out.variables.push_back(std::move(row));
  }
  return out;
}

HkxAlignSceneToNodeOptionsMetadata decode_align_options_object(const HkxPackfile& packfile, const HkxSection& section,
                                                               std::size_t index,
                                                               std::span<const HkxClassLayout> verified_layouts) {
  const HkxObjectView& object = packfile.objects[index];
  HkxAlignSceneToNodeOptionsMetadata out;
  out.object = index;
  out.signature = object.signature;
  const HkxClassLayout* layout = resolve_layout(object.class_name, object.signature, verified_layouts);
  if (layout == nullptr || !detail::holds_layout(object, *layout)) {
    out.diagnostics.push_back("hkAlignSceneToNodeOptions: no verified layout matching signature; left undecoded");
    return out;
  }
  out.layout_known = true;

  if (const HkxMemberLayout* m = find_member(*layout, "nodeName", verified_layouts)) {
    if (auto text =
            read_string_ptr(section, object.offset + m->offset, out.diagnostics, "hkAlignSceneToNodeOptions.nodeName")) {
      out.node_name = std::move(*text);
    }
  }
  out.invert = read_bool_member(object, *layout, verified_layouts, "invert");
  out.transform_position_x = read_bool_member(object, *layout, verified_layouts, "transformPositionX");
  out.transform_position_y = read_bool_member(object, *layout, verified_layouts, "transformPositionY");
  out.transform_position_z = read_bool_member(object, *layout, verified_layouts, "transformPositionZ");
  out.transform_rotation = read_bool_member(object, *layout, verified_layouts, "transformRotation");
  out.transform_scale = read_bool_member(object, *layout, verified_layouts, "transformScale");
  out.transform_skew = read_bool_member(object, *layout, verified_layouts, "transformSkew");
  out.keyframe = read_i32_member(object, *layout, verified_layouts, "keyframe");
  return out;
}

void record_unknown_scene_class(std::vector<std::string>& list, std::string_view class_name) {
  const std::string clean_name = detail::printable_text(class_name);
  if (std::find(list.begin(), list.end(), clean_name) == list.end()) list.push_back(clean_name);
}

}  // namespace

bool HkxAssetSceneMetadata::has_decoded_metadata() const noexcept {
  const auto known = [](const auto& item) { return item.layout_known; };
  return std::any_of(scenes.begin(), scenes.end(), known) ||
         std::any_of(environments.begin(), environments.end(), known) ||
         std::any_of(align_options.begin(), align_options.end(), known);
}

std::optional<std::string_view> HkxAssetSceneMetadata::find_environment_variable(
    std::string_view name) const noexcept {
  for (const HkxEnvironmentMetadata& env : environments) {
    for (const HkxEnvironmentVariable& var : env.variables) {
      if (var.name == name) return std::string_view{var.value};
    }
  }
  return std::nullopt;
}

HkxUpAxis classify_up_axis(const std::array<float, 3>& axis) noexcept {
  if (!std::isfinite(axis[0]) || !std::isfinite(axis[1]) || !std::isfinite(axis[2])) return HkxUpAxis::Unknown;
  const float len = std::sqrt(axis[0] * axis[0] + axis[1] * axis[1] + axis[2] * axis[2]);
  if (!(len > 1e-6f)) return HkxUpAxis::Unknown;
  const float nx = std::fabs(axis[0]) / len;
  const float ny = std::fabs(axis[1]) / len;
  const float nz = std::fabs(axis[2]) / len;
  if (nx >= kAxisSnapCosine) return HkxUpAxis::XUp;
  if (ny >= kAxisSnapCosine) return HkxUpAxis::YUp;
  if (nz >= kAxisSnapCosine) return HkxUpAxis::ZUp;
  return HkxUpAxis::Custom;
}

std::string_view up_axis_name(HkxUpAxis axis) noexcept {
  switch (axis) {
    case HkxUpAxis::Unknown: return "unknown";
    case HkxUpAxis::XUp: return "X-up";
    case HkxUpAxis::YUp: return "Y-up";
    case HkxUpAxis::ZUp: return "Z-up";
    case HkxUpAxis::Custom: return "custom";
  }
  return "unknown";
}

HkxStatus read_scene_metadata(const HkxPackfile& packfile, HkxAssetSceneMetadata& out) {
  return read_scene_metadata(packfile, {}, out);
}

HkxStatus read_scene_metadata(const HkxPackfile& packfile, std::span<const HkxClassLayout> verified_layouts,
                              HkxAssetSceneMetadata& out) {
  out = HkxAssetSceneMetadata{};
  const HkxStatus structure_status = read_scene_structure(packfile, out.structure);
  if (structure_status != HkxStatus::Ok) return structure_status;
  if (packfile.sections.empty() || packfile.data_section >= packfile.sections.size()) return HkxStatus::MissingSection;

  const HkxSection& data = packfile.sections[packfile.data_section];
  for (std::size_t index = 0; index < packfile.objects.size(); ++index) {
    const HkxObjectView& object = packfile.objects[index];
    if (object.class_name == kSceneClass) {
      HkxSceneMetadata entry = decode_scene_object(packfile, data, index, verified_layouts);
      if (!entry.layout_known) record_unknown_scene_class(out.unknown_scene_classes, object.class_name);
      out.diagnostics.insert(out.diagnostics.end(), entry.diagnostics.begin(), entry.diagnostics.end());
      out.scenes.push_back(std::move(entry));
    } else if (object.class_name == kEnvironmentClass) {
      HkxEnvironmentMetadata entry = decode_environment_object(packfile, data, index, verified_layouts);
      if (!entry.layout_known) record_unknown_scene_class(out.unknown_scene_classes, object.class_name);
      out.diagnostics.insert(out.diagnostics.end(), entry.diagnostics.begin(), entry.diagnostics.end());
      out.environments.push_back(std::move(entry));
    } else if (object.class_name == kAlignOptionsClass) {
      HkxAlignSceneToNodeOptionsMetadata entry = decode_align_options_object(packfile, data, index, verified_layouts);
      if (!entry.layout_known) record_unknown_scene_class(out.unknown_scene_classes, object.class_name);
      out.diagnostics.insert(out.diagnostics.end(), entry.diagnostics.begin(), entry.diagnostics.end());
      out.align_options.push_back(std::move(entry));
    }
  }
  return HkxStatus::Ok;
}

}  // namespace fo4::hkx
