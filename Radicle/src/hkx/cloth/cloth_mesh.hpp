#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <vector>

#include "cloth_graph.hpp"

namespace fo4::cloth::detail {

using Triangle = std::array<std::uint16_t, 3>;

struct Matrix {
  std::array<std::array<double, 4>, 3> m{{{1, 0, 0, 0}, {0, 1, 0, 0}, {0, 0, 1, 0}}};
};

Vec3 plus(const Vec3& a, const Vec3& b);
Vec3 minus(const Vec3& a, const Vec3& b);
Vec3 scaled(const Vec3& a, float s);
Vec3 cross(const Vec3& a, const Vec3& b);
float dot(const Vec3& a, const Vec3& b);
float length(const Vec3& a);
Vec3 normalized(const Vec3& a);

Matrix multiply(const Matrix& a, const Matrix& b);
Matrix inverse(const Matrix& a);
Vec3 transform_point(const Matrix& a, const Vec3& p);
Matrix translation(const Vec3& t);
float largest_difference(const Matrix& a, const Matrix& b);

// Requires a column-major hkTransform of 16 floats at the offset.
Matrix read_matrix4(const HknpPackObject& object, std::size_t at);
void append_matrix4(std::vector<std::byte>& out, const Matrix& value);

struct Rows {
  std::size_t size{0};
  std::vector<std::byte> bytes;
  std::size_t add();
  void u8(std::size_t at, std::uint32_t value);
  void u16(std::size_t at, std::uint32_t value);
  void u32(std::size_t at, std::uint32_t value);
  void f32(std::size_t at, float value);
};

void set_rows(HknpPackObject& object, std::string_view class_name, std::string_view path, const Rows& rows);
void set_u16s(HknpPackObject& object, std::string_view class_name, std::string_view path,
              const std::vector<std::uint16_t>& values);

struct Weight {
  std::uint16_t bone{0};
  float weight{0.0f};
};

struct SkinVertex {
  Vec3 position{};
  Vec3 normal{};
  std::vector<Weight> weights;
};

// Invariant: weight bones are transform set indices, and the result is indexed by reference vertex.
std::vector<SkinVertex> read_skin(const HknpPackfile& pack, std::size_t skin_op);
void write_skin(HknpPackfile& pack, std::size_t skin_op, const std::vector<SkinVertex>& vertices,
                const std::vector<Matrix>& bone_models);

std::vector<Vec3> vertex_normals(const std::vector<Vec3>& positions, const std::vector<Triangle>& triangles);

struct BendGeometry {
  std::array<float, 4> weights{};
  float curvature{0.0f};
};

// Requires c and d to be the shared edge and normal_a the winding normal of the triangle holding a.
std::optional<BendGeometry> bend_geometry(const Vec3& a, const Vec3& b, const Vec3& c, const Vec3& d,
                                          const Vec3& normal_a);

struct MeshData {
  std::vector<Particle> particles;
  std::vector<Vec3> positions;
  std::vector<Triangle> triangles;
  std::vector<std::uint16_t> reference_of;
  std::size_t reference_count{0};
  std::vector<std::uint32_t> collision_masks;
  std::vector<std::uint8_t> pinch_flags;
};

MeshData read_mesh(const HknpPackfile& pack, const SimCloth& cloth);
// Writes every per-particle array, the pins, the pose and the buffer sizes; constraint sets are left alone.
void write_mesh(HknpPackfile& pack, const SimCloth& cloth, const MeshData& mesh);

struct DeformBone {
  std::uint32_t transform{0};
  std::uint32_t triangle{0};
  Matrix model;
};

void write_deform(HknpPackfile& pack, std::size_t deform_op, const std::vector<DeformBone>& bones,
                  const std::vector<Vec3>& positions, const std::vector<Triangle>& triangles);
std::vector<DeformBone> read_deform(const HknpPackfile& pack, std::size_t deform_op,
                                    const std::vector<Vec3>& positions, const std::vector<Triangle>& triangles);

inline constexpr std::size_t k_pose_floats = 12;

struct SkeletonBone {
  std::string name;
  int parent{-1};
  std::array<float, k_pose_floats> pose{};
  std::uint8_t locked{0};
};

Matrix local_matrix(const std::array<float, k_pose_floats>& pose);
// Requires every bone to follow its parent in the list.
std::vector<Matrix> model_pose(const std::vector<SkeletonBone>& bones);

std::size_t only_object(const HknpPackfile& pack, std::string_view class_name);

// Rebuilds the bone bit fields of every cloth state from the operators and collidables as they now stand.
void write_bone_usage(HknpPackfile& pack, const SimCloth& cloth);

}  // namespace fo4::cloth::detail
