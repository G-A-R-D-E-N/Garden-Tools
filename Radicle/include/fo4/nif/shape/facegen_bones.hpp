#pragma once

#include "fo4/nif/nif.hpp"

#include <array>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::nif {

struct FaceBoneAxes {
  float position[3]{};
  float rotation[3]{};
  float scale[3]{};
};

struct FaceBoneLimit {
  std::string bone;
  FaceBoneAxes minima;
  FaceBoneAxes maxima;
};

struct FaceBoneRegion {
  std::uint32_t id{0};
  std::vector<FaceBoneLimit> bones;
};

struct FaceBoneMorph {
  std::uint32_t region{0};
  std::array<float, 7> values{};
};

// Requires the humanrace facial bone region JSON array (ID, BonesA with Bone, Minima, Maxima); throws std::invalid_argument otherwise.
std::vector<FaceBoneRegion> parse_face_bone_regions(std::string_view json);

// Requires a skinned tri-shape at shape_block in rig (a _facebones.nif) whose vertex count matches positions (3 floats each) and a skeleton NIF naming the face bone parents; throws std::invalid_argument otherwise.
// Invariant: value times intensity per axis is v >= 0 ? v * max : -v * min; the bone local gets translation += R * position, R = R * Rx(-rx) * Ry(-ry) * Rz(-rz) in degrees, then R = R * diag(1 + scale); regions and morphs accumulate in order; regions or bones the tables or rig lack are skipped.
// Invariant: a vertex moves by the sum over its weights of (new minus rest bone world times bone data) applied to the position; nullopt means no bone moved.
std::optional<std::vector<float>> apply_face_bones(const NifFile& rig, std::uint32_t shape_block, const NifFile& skeleton,
                                                   std::span<const FaceBoneRegion> regions,
                                                   std::span<const FaceBoneMorph> morphs, float intensity,
                                                   std::span<const float> positions);

}  // namespace fo4::nif
