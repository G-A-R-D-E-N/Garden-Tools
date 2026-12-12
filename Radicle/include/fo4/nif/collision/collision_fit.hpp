#pragma once

#include "fo4/nif/havok/hknp_decode.hpp"
#include "fo4/nif/havok/hknp_mass.hpp"

#include <optional>
#include <span>

namespace fo4::nif {

struct FittedBox {
  HknpVec3 centre{};
  HknpMat3 axes{};
  HknpVec3 half_extents{};
};

struct FittedSphere {
  HknpVec3 centre{};
  float radius{0.0f};
};

struct FittedCapsule {
  HknpVec3 point_a{};
  HknpVec3 point_b{};
  float radius{0.0f};
};

std::optional<FittedBox> fit_oriented_box(std::span<const HknpVec3> points);

std::optional<FittedSphere> fit_bounding_sphere(std::span<const HknpVec3> points);

std::optional<FittedCapsule> fit_capsule(std::span<const HknpVec3> points);

}
