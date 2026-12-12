#include "fo4/nif/shape/facegen_shape.hpp"

#include "shape_ops_internal.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <map>
#include <stdexcept>
#include <string>

namespace fo4::nif {
namespace {

using write_detail::write_int;

constexpr std::size_t k_axes = 3;
constexpr std::size_t k_descriptor_high_back = 14;
constexpr std::uint32_t k_facegen_bit = 1U << 9;
constexpr float k_inside_slack = -1e-5f;

using shape_detail::Vec3;

Vec3 at(std::span<const float> flat, std::size_t v) { return {flat[v * 3], flat[v * 3 + 1], flat[v * 3 + 2]}; }

float corner_angle(const Vec3& a, const Vec3& b) {
  const float length = std::sqrt(shape_detail::dot(a, a) * shape_detail::dot(b, b));
  return length > 0.0f ? std::acos(std::clamp(shape_detail::dot(a, b) / length, -1.0f, 1.0f)) : 0.0f;
}

std::vector<Vec3> welded_normals(std::span<const float> positions, std::span<const std::uint16_t> tris,
                                 const std::vector<std::uint32_t>& point, std::size_t points) {
  using shape_detail::cross;
  using shape_detail::sub;
  std::vector<Vec3> sum(points, Vec3{});
  for (std::size_t f = 0; f + 2 < tris.size(); f += 3) {
    const std::array<Vec3, 3> p{at(positions, tris[f]), at(positions, tris[f + 1]), at(positions, tris[f + 2])};
    const Vec3 face = cross(sub(p[1], p[0]), sub(p[2], p[0]));
    if (shape_detail::dot(face, face) <= 0.0f) continue;
    const Vec3 n = shape_detail::unit(face);
    for (std::size_t k = 0; k < 3; ++k) {
      const float angle = corner_angle(sub(p[(k + 1) % 3], p[k]), sub(p[(k + 2) % 3], p[k]));
      sum[point[tris[f + k]]] = shape_detail::add(sum[point[tris[f + k]]], shape_detail::scale(n, angle));
    }
  }
  std::vector<Vec3> out(positions.size() / 3, Vec3{});
  for (std::size_t v = 0; v < out.size(); ++v) {
    const auto& n = sum[point[v]];
    if (shape_detail::dot(n, n) > 0.0f) out[v] = shape_detail::unit(n);
  }
  return out;
}

}

std::vector<std::byte> write_shape_positions(const NifFile& nif, std::uint32_t block, std::span<const float> positions) {
  if (block >= nif.blocks().size() || !is_shape_block_type(nif.blocks()[block].type)) {
    throw std::invalid_argument("block " + std::to_string(block) + " is not a tri-shape");
  }
  const auto layout = shape_detail::read_layout(nif, block);
  if (positions.size() != layout.vertex_count * k_axes) {
    throw std::invalid_argument("the position count does not match the shape's vertex count");
  }
  auto model = write_detail::load_model(nif);
  auto& bytes = model.blocks[block];
  for (std::size_t v = 0; v < layout.vertex_count; ++v) {
    const auto vertex = layout.vertices_at + v * layout.stride;
    for (std::size_t k = 0; k < k_axes; ++k) {
      const float value = positions[v * k_axes + k];
      if (layout.full) {
        write_int(bytes, vertex + k * 4, std::bit_cast<std::uint32_t>(value));
      } else {
        write_int(bytes, vertex + k * 2, write_detail::half_bits_even(value));
      }
    }
  }
  return write_detail::serialize(model);
}

MorphNormalField rasterize_morph_normals(std::span<const float> base, std::span<const float> morphed, std::span<const float> uvs,
                                         std::span<const std::uint16_t> tris, int size) {
  const auto vertices = base.size() / k_axes;
  if (base.size() % k_axes != 0 || morphed.size() != base.size() || uvs.size() != vertices * 2 || tris.size() % 3 != 0 || size <= 0) {
    throw std::invalid_argument("the morph normal inputs do not describe one triangle mesh");
  }
  if (std::any_of(tris.begin(), tris.end(), [&](std::uint16_t index) { return index >= vertices; })) {
    throw std::invalid_argument("a triangle names a vertex the mesh lacks");
  }
  std::map<Vec3, std::uint32_t> point_of;
  std::vector<std::uint32_t> point(vertices);
  for (std::size_t v = 0; v < vertices; ++v) {
    point[v] = point_of.try_emplace(at(base, v), static_cast<std::uint32_t>(point_of.size())).first->second;
  }
  const auto base_normals = welded_normals(base, tris, point, point_of.size());
  const auto morphed_normals = welded_normals(morphed, tris, point, point_of.size());

  MorphNormalField field;
  field.size = size;
  field.base.assign(static_cast<std::size_t>(size) * size * k_axes, 0.0f);
  field.morphed = field.base;
  for (std::size_t f = 0; f < tris.size(); f += 3) {
    const std::array<std::size_t, 3> v{tris[f], tris[f + 1], tris[f + 2]};
    std::array<float, 3> x{};
    std::array<float, 3> y{};
    for (std::size_t k = 0; k < 3; ++k) {
      x[k] = uvs[v[k] * 2] * static_cast<float>(size) - 0.5f;
      y[k] = uvs[v[k] * 2 + 1] * static_cast<float>(size) - 0.5f;
    }
    const float area = (x[1] - x[0]) * (y[2] - y[0]) - (x[2] - x[0]) * (y[1] - y[0]);
    if (area == 0.0f) continue;
    const int x0 = std::max(0, static_cast<int>(std::floor(*std::min_element(x.begin(), x.end()))));
    const int x1 = std::min(size - 1, static_cast<int>(std::ceil(*std::max_element(x.begin(), x.end()))));
    const int y0 = std::max(0, static_cast<int>(std::floor(*std::min_element(y.begin(), y.end()))));
    const int y1 = std::min(size - 1, static_cast<int>(std::ceil(*std::max_element(y.begin(), y.end()))));
    for (int py = y0; py <= y1; ++py) {
      for (int px = x0; px <= x1; ++px) {
        const auto fx = static_cast<float>(px);
        const auto fy = static_cast<float>(py);
        const std::array<float, 3> w{((x[1] - fx) * (y[2] - fy) - (x[2] - fx) * (y[1] - fy)) / area,
                                     ((x[2] - fx) * (y[0] - fy) - (x[0] - fx) * (y[2] - fy)) / area,
                                     ((x[0] - fx) * (y[1] - fy) - (x[1] - fx) * (y[0] - fy)) / area};
        if (w[0] < k_inside_slack || w[1] < k_inside_slack || w[2] < k_inside_slack) continue;
        Vec3 b{};
        Vec3 m{};
        for (std::size_t k = 0; k < 3; ++k) {
          b = shape_detail::add(b, shape_detail::scale(base_normals[v[k]], w[k]));
          m = shape_detail::add(m, shape_detail::scale(morphed_normals[v[k]], w[k]));
        }
        if (shape_detail::dot(b, b) <= 0.0f || shape_detail::dot(m, m) <= 0.0f) continue;
        b = shape_detail::unit(b);
        m = shape_detail::unit(m);
        const auto texel = (static_cast<std::size_t>(py) * size + px) * k_axes;
        std::copy(b.begin(), b.end(), field.base.begin() + static_cast<std::ptrdiff_t>(texel));
        std::copy(m.begin(), m.end(), field.morphed.begin() + static_cast<std::ptrdiff_t>(texel));
      }
    }
  }
  return field;
}

std::vector<std::byte> mark_facegen_shapes(const NifFile& nif) {
  auto model = write_detail::load_model(nif);
  for (std::uint32_t block = 0; block < nif.blocks().size(); ++block) {
    if (!is_shape_block_type(nif.blocks()[block].type)) continue;
    const auto layout = shape_detail::read_layout(nif, block);
    auto& bytes = model.blocks[block];
    const auto at = layout.vertices_at - k_descriptor_high_back;
    write_int(bytes, at, write_detail::read_int<std::uint32_t>(bytes, at) | k_facegen_bit);
  }
  return write_detail::serialize(model);
}

}  // namespace fo4::nif
