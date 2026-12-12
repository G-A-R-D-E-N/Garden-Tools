#pragma once

#include "fo4/nif/nif.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fo4::nif {

enum class SkinBoneMatch : std::uint8_t { exact, node_chain, skin_parent, unmatched };

const char* skin_bone_match_name(SkinBoneMatch match) noexcept;

struct SkinBoneBinding {
  std::string name;
  SkinBoneMatch match{SkinBoneMatch::unmatched};
  std::int32_t skeleton_bone{-1};
  std::string via;
  std::string source;
  bool ambiguous{false};
  std::size_t weighted_vertices{0};
};

struct SkinBindingReport {
  std::uint32_t block{0};
  std::string name;
  std::vector<SkinBoneBinding> bones;
  std::size_t exact{0};
  std::size_t node_chain{0};
  std::size_t skin_parent{0};
  std::size_t unmatched{0};
  std::size_t ambiguous{0};
  std::size_t vertices{0};
  std::size_t fully_bound_vertices{0};
  std::string warning;
  bool complete() const noexcept { return !bones.empty() && unmatched == 0 && skin_parent == 0; }
};

struct SkinNodeSource {
  const NifFile* nif{nullptr};
  std::string label;
};

SkinBindingReport bind_skin_to_skeleton(const Shape& shape, std::span<const std::string> skeleton_bones,
                                        std::span<const SkinNodeSource> node_sources = {});

enum class SkinShapesStatus : std::uint8_t { ok, invalid_block, not_a_shape, refused, parse_error, no_skinned_shape };

const char* skin_shapes_status_name(SkinShapesStatus status) noexcept;

struct SkinShapeRefusal {
  std::uint32_t block{0};
  std::string name;
  std::string reason;
};

struct SkinShapesBinding {
  SkinShapesStatus status{SkinShapesStatus::ok};
  std::string message;
  std::vector<SkinBindingReport> shapes;
  std::vector<SkinShapeRefusal> refused;
  std::size_t unskinned{0};
};

SkinShapesBinding bind_skin_shapes(const NifFile& nif, std::optional<std::uint32_t> block,
                                   std::span<const std::string> skeleton_bones,
                                   std::span<const SkinNodeSource> node_sources = {});

}
