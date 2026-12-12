#pragma once

#include "fo4/nif/havok/hknp_decode.hpp"

#include <array>
#include <cstdint>

namespace fo4::nif {

using HknpMat3 = std::array<HknpVec3, 3>;

inline constexpr float k_stored_inertia_factor = 1.5f;

struct HknpSolidMass {
  float volume{0.0f};
  HknpVec3 centre{};
  HknpMat3 inertia{};
};

struct HknpPrincipalAxes {
  HknpVec3 moments{};
  HknpMat3 axes{};
};

HknpSolidMass sphere_solid(const HknpVec3& centre, float radius);

HknpSolidMass capsule_solid(const HknpVec3& point_a, const HknpVec3& point_b, float radius);

HknpPrincipalAxes principal_axes(const HknpMat3& inertia);

HknpMassProperties compose_mass_properties(const HknpSolidMass& solid, float density, std::uint64_t packed_orientation);

HknpDynInertia compose_dyn_inertia(const HknpSolidMass& solid, float density, const HknpVec4& orientation);

}
