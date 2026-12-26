#pragma once

#include "fo4/vehicle_mesh/mesh.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <variant>
#include <vector>

namespace fo4::vehicle_mesh {

// Invariant: a point p is behind the plane when dot(normal, p) <= offset.
struct Plane {
  Vec3 normal{};
  float offset{0.0f};
};

// Invariant: the cylinder runs along X; a fused wheel is cut out of its shapes and taken by triangle.
struct WheelRegion {
  Vec3 centre{};
  float radius{0.0f};
  float width{0.0f};
  bool fused{false};
};

struct BoxRegion {
  std::vector<Box> boxes;
};

struct BallRegion {
  Vec3 centre{};
  float radius{0.0f};
};

// Invariant: takes what is behind every plane and, when limits are given, inside one of them.
struct SliceRegion {
  std::vector<Plane> planes;
  std::vector<Box> limits;
};

struct PaintRegion {
  std::vector<Vec3> middles;
};

// Invariant: per point, the triangles of the nearest surface whose middle is within radius of it.
struct LampRegion {
  std::vector<Vec3> at;
  float radius{0.0f};
};

// Invariant: the triangles in a box whose normal points toward -Y.
struct RearGlassRegion {
  std::vector<Box> boxes;
};

using Region = std::variant<std::monostate, WheelRegion, BoxRegion, BallRegion, SliceRegion, PaintRegion, LampRegion,
                            RearGlassRegion>;

struct CutPart {
  std::string node;
  Region region;
  std::optional<Vec3> pivot;
  std::optional<Vec3> fitted;
};

inline constexpr std::uint32_t k_default_wheel_sides = 32;

struct CutPlan {
  std::vector<Box> deleted;
  std::vector<CutPart> parts;
  std::uint32_t wheel_sides{k_default_wheel_sides};
};

struct PartTake {
  std::size_t triangles{0};
  std::size_t unmatched{0};
  std::optional<Box> bounds;
  // Invariant: the set pivot, else the fitted one, else a wheel's centre, else the middle of bounds.
  std::optional<Vec3> pivot;
};

inline constexpr std::int32_t k_body = -1;

// Invariant: owner and source hold one entry per triangle of mesh; owner is a part index or k_body and source the triangle of the input mesh.
struct CutResult {
  Mesh mesh;
  std::vector<std::int32_t> owner;
  std::vector<std::uint32_t> source;
  std::vector<PartTake> parts;
};

// Invariant: deletes, then splits for fused wheels and slices, then claims in the order picked triangles (paint, lamps, rear glass), slices, fused wheels, loose pieces; the first listed part wins within a step.
// Invariant: vertices never move, and a surface keeps its index even when it empties.
CutResult cut_mesh(const Mesh& input, const CutPlan& plan);
// Invariant: the triangles of one owner with unused vertices dropped; positions stay in the model frame.
Mesh part_mesh(const CutResult& result, std::int32_t owner);

}  // namespace fo4::vehicle_mesh
