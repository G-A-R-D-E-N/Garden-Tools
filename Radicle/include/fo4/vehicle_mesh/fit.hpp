#pragma once

#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/vehicle_mesh/cut.hpp"

#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

// Invariant: every fit takes the welded vertex positions of a selection and throws std::invalid_argument when they cannot carry it.
namespace fo4::vehicle_mesh {

struct WheelFit {
  Vec3 centre{};
  float radius{0.0f};
  float width{0.0f};
};

// Invariant: the middle of the bounds, half the larger of the Y and Z extents, and the X extent.
WheelFit fit_wheel(std::span<const Vec3> points);

struct SpinFit {
  Vec3 centre{};
  Vec3 axis{};
};

// Invariant: the axis of least spread, signed so its largest component is positive before flip.
SpinFit fit_spin(std::span<const Vec3> points, bool flip);

struct HingeFit {
  Vec3 pivot{};
  Vec3 axis{};
};

// Invariant: the longest direction on the edge toward +Y, pointing +X when flat and up when standing before flip.
HingeFit fit_hinge(std::span<const Vec3> points, bool flip);

// Invariant: x and y middle of the lowest tenth of the height, z at the bottom.
Vec3 fit_turret_ring(std::span<const Vec3> points);

struct GunFit {
  Vec3 trunnion{};
  Vec3 muzzle{};
  Vec3 axis{};
};

// Invariant: the longest direction signed toward +Y; the trunnion is its rear end and the muzzle its front end.
GunFit fit_gun(std::span<const Vec3> points);

struct SteeringFit {
  Vec3 hub{};
  Vec3 axis{};
  float rim_radius{0.0f};
  float tube_radius{0.0f};
  Vec3 left_hand{};
  Vec3 right_hand{};
};

// Invariant: the column axis is signed toward +Y; the rim is what lies past three quarters of the largest radius; hands sit at ten and two.
SteeringFit fit_steering_wheel(std::span<const Vec3> points);

struct SeatLayout {
  Vec3 driver{};
  std::vector<Vec3> passengers;
  // Invariant: empty while the user has given no marker drop.
  std::optional<Vec3> marker;
};

// Requires at least one point, the driver's first; marker_drop is the user's height in game units.
SeatLayout lay_out_seats(std::span<const Vec3> points, std::optional<float> marker_drop);

struct CollisionHull {
  std::uint32_t surface{0};
  std::string name;
  std::optional<nif::HknpShape> shape;
  // Invariant: why there is no shape.
  std::string refusal;
};

// Requires chosen to name surfaces of the mesh; none chosen takes all. One hull per chosen surface over what no part took, in metres.
std::vector<CollisionHull> collision_hulls(const CutResult& result, std::span<const std::string> chosen,
                                           std::uint32_t material_crc);

}  // namespace fo4::vehicle_mesh
