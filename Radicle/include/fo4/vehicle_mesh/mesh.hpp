#pragma once

#include "fo4/nif/nif.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <vector>

// Invariant: the model frame is game units, Z up, +Y the nose and +X the right side.
namespace fo4::vehicle_mesh {

using Vec3 = std::array<float, 3>;
// Invariant: a box is x0, x1, y0, y1, z0, z1.
using Box = std::array<float, 6>;

inline constexpr float k_weld_units = 0.01f;
inline constexpr std::uint32_t k_no_piece = std::numeric_limits<std::uint32_t>::max();

// Invariant: positions, normals, tangents and bitangents hold 3 floats a vertex, uvs and uvs2 2, colors 4; all but positions may be empty.
struct Surface {
  std::string name;
  std::uint32_t block{0};
  std::vector<float> positions;
  std::vector<float> normals;
  std::vector<float> uvs;
  std::vector<float> uvs2;
  std::vector<float> tangents;
  std::vector<float> bitangents;
  std::vector<float> colors;
  std::vector<std::uint32_t> triangles;
};

// Invariant: a triangle index counts through the surfaces in order.
struct Mesh {
  std::vector<Surface> surfaces;
};

struct Pieces {
  std::vector<std::uint32_t> of_triangle;
  std::uint32_t count{0};
};

// Invariant: node transforms are baked into the vertices, hidden shapes are left out and skin weights are dropped.
Mesh bake_mesh(const nif::NifFile& nif, std::vector<std::string>& warnings);
// Requires whole triangles with indices in range and finite positions; throws std::invalid_argument otherwise.
void require_valid(const Mesh& mesh);
std::size_t triangle_count(const Mesh& mesh);
// Invariant: triangles that share a vertex position, welded on a k_weld_units grid, are one piece; a triangle whose include byte is 0 has k_no_piece.
Pieces connected_pieces(const Mesh& mesh, std::span<const std::uint8_t> include = {});
// Invariant: one welded position per distinct vertex of the triangles.
std::vector<Vec3> selected_points(const Mesh& mesh, std::span<const std::uint32_t> triangles);
// Requires at least one point; the box is exact.
Box bounds_of(std::span<const Vec3> points);
// Invariant: the boxes, one per piece the triangles touch, are the piece bounds grown by k_weld_units.
std::vector<Box> piece_boxes(const Mesh& mesh, std::span<const std::uint32_t> triangles);
// Invariant: the triangles of every loose piece that lies wholly inside one of the boxes.
std::vector<std::uint32_t> pieces_in_boxes(const Mesh& mesh, std::span<const Box> boxes);

struct Match {
  std::vector<std::uint32_t> triangles;
  std::size_t unmatched{0};
};

// Invariant: a middle is the triangle centroid rounded to k_weld_units; the list has no repeats.
std::vector<Vec3> middles_of(const Mesh& mesh, std::span<const std::uint32_t> triangles);
// Invariant: a middle no triangle has takes the nearest triangle and is counted in unmatched.
Match match_middles(const Mesh& mesh, std::span<const Vec3> middles);
// Invariant: keeps every given middle and adds the middle of the triangle nearest each one mirrored across x = 0.
std::vector<Vec3> mirrored_middles(const Mesh& mesh, std::span<const Vec3> middles);

// Invariant: matrix is row-major and multiplies a column vector into clip space; exactly one of eye and toward_eye is set.
struct View {
  std::array<float, 16> matrix{};
  std::optional<Vec3> eye;
  std::optional<Vec3> toward_eye;
};

// Requires at least three corners in x/w, y/w space. Unless through is set, a triangle whose middle another triangle covers is left out.
std::vector<std::uint32_t> triangles_in_polygon(const Mesh& mesh, const View& view,
                                                std::span<const std::array<float, 2>> polygon, bool through);

enum class SelectMode : std::uint8_t { replace, add, remove, toggle };

// Invariant: the result is sorted; toggle removes the picked set when all of it is held and adds it otherwise.
std::vector<std::uint32_t> combine_selection(std::span<const std::uint32_t> held, std::span<const std::uint32_t> picked,
                                             SelectMode mode);

}  // namespace fo4::vehicle_mesh
