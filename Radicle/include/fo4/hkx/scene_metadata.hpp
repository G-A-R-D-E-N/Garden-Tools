#pragma once

#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/packfile.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::hkx {

enum class HkxUpAxis : std::uint8_t {
  Unknown = 0,
  XUp,
  YUp,
  ZUp,
  Custom,
};

struct HkxSceneUnitInfo {
  std::optional<float> applied_scale;
  std::optional<std::array<float, 3>> up_axis;
  HkxUpAxis inferred_up_axis{HkxUpAxis::Unknown};
  // Invariant: Havok hkMatrix3 stored as 3 padded hkVector4 columns (12 floats: col0=[0..2], pad=[3],
  // col1=[4..6], pad=[7], col2=[8..10], pad=[11]) when decoded from appliedTransform.
  std::optional<std::array<float, 12>> applied_transform;
};

// Invariant: when layout_known is false, only object, signature and diagnostics are populated; no member is guessed.
struct HkxSceneMetadata {
  std::size_t object{0};
  std::uint32_t signature{0};
  bool layout_known{false};
  std::string modeller;
  std::string asset;
  std::optional<float> scene_length;
  std::optional<std::uint32_t> num_frames;
  std::int32_t root_node_object{-1};
  HkxSceneUnitInfo units;
  std::vector<std::string> diagnostics;
};

struct HkxEnvironmentVariable {
  std::string name;
  std::string value;
};

// Invariant: when layout_known is false, variables is empty and diagnostics explains why.
struct HkxEnvironmentMetadata {
  std::size_t object{0};
  std::uint32_t signature{0};
  bool layout_known{false};
  std::vector<HkxEnvironmentVariable> variables;
  std::vector<std::string> diagnostics;
};

// Invariant: when layout_known is false, all optional fields remain empty and diagnostics explains why.
struct HkxAlignSceneToNodeOptionsMetadata {
  std::size_t object{0};
  std::uint32_t signature{0};
  bool layout_known{false};
  std::string node_name;
  std::optional<bool> invert;
  std::optional<bool> transform_position_x;
  std::optional<bool> transform_position_y;
  std::optional<bool> transform_position_z;
  std::optional<bool> transform_rotation;
  std::optional<bool> transform_scale;
  std::optional<bool> transform_skew;
  std::optional<std::int32_t> keyframe;
  std::vector<std::string> diagnostics;
};

struct HkxAssetSceneMetadata {
  HkxSceneStructure structure;
  std::vector<HkxSceneMetadata> scenes;
  std::vector<HkxEnvironmentMetadata> environments;
  std::vector<HkxAlignSceneToNodeOptionsMetadata> align_options;
  std::vector<std::string> unknown_scene_classes;
  std::vector<std::string> diagnostics;

  bool has_decoded_metadata() const noexcept;
  std::optional<std::string_view> find_environment_variable(std::string_view name) const noexcept;
};

HkxUpAxis classify_up_axis(const std::array<float, 3>& axis) noexcept;
std::string_view up_axis_name(HkxUpAxis axis) noexcept;

// Requires a reader-accepted packfile. Uses only verified layouts from the generated class table; unknown scene
// classes are recorded in unknown_scene_classes and diagnostics without failing the open.
HkxStatus read_scene_metadata(const HkxPackfile& packfile, HkxAssetSceneMetadata& out);

// Overload that also checks caller-supplied verified layouts (matched by both class name and signature) before
// falling back to the generated class table.
HkxStatus read_scene_metadata(const HkxPackfile& packfile, std::span<const HkxClassLayout> verified_layouts,
                              HkxAssetSceneMetadata& out);

}  // namespace fo4::hkx
