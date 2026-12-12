#pragma once

#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/havok/hknp_decode.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <vector>

namespace fo4::nif {

enum class PlainShapeKind : std::uint8_t { box = 1, sphere = 2, capsule = 3, convex_hull = 4, triangle_mesh = 5 };

inline constexpr float k_degenerate_capsule_metres = 1.0e-5f;

struct PlainShape {
  PlainShapeKind kind{PlainShapeKind::box};
  std::uint32_t system{0};
  std::uint32_t body{0};
  std::uint32_t material{0};
  std::array<float, 3> origin{};
  std::array<float, 9> basis{1, 0, 0, 0, 1, 0, 0, 0, 1};
  std::array<float, 3> half_extents{};
  float radius{0.0f};
  std::array<float, 3> point_a{};
  std::array<float, 3> point_b{};
  float margin{0.0f};
  std::vector<float> points;
  std::vector<std::uint32_t> indices;
  std::vector<std::uint32_t> triangle_materials;
};

struct PlainCollisionTransform {
  std::array<float, 3> translation{};
  std::array<float, 9> rotation{1, 0, 0, 0, 1, 0, 0, 0, 1};
  float scale{1.0f};
};

struct PlainBody {
  std::uint32_t system{0};
  std::uint32_t body{0};
  std::uint32_t layer{0};
  bool dynamic{false};
  std::uint8_t trigger_type{0};
  bool has_mass{false};
  float mass{0.0f};
  bool has_center_of_mass{false};
  std::array<float, 3> center_of_mass{};
  std::array<float, 3> origin{};
  std::array<float, 9> basis{1, 0, 0, 0, 1, 0, 0, 0, 1};
  std::size_t first_shape{0};
  std::size_t shape_count{0};
  std::uint32_t skipped_shapes{0};
  bool has_owner{false};
  std::int32_t owner_block{-1};
  std::int32_t owner_target_node{-1};
  PlainCollisionTransform owner_transform;
};

struct PlainCollision {
  std::vector<PlainBody> bodies;
  std::vector<PlainShape> shapes;
  std::uint32_t skipped_shapes{0};
  std::uint32_t undecodable_systems{0};
};

void append_plain_collision(const HknpSystem& system, std::uint32_t system_index, PlainCollision& out);

PlainCollisionTransform plain_node_transform(const NifFile& nif, std::int32_t node);

void attach_collision_owners(PlainCollision& plain, const NifFile& nif, std::span<const CollisionBlob> blobs);

PlainCollision build_plain_collision(std::span<const CollisionBlob> blobs);

}
