#pragma once

#include "fbx_document.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fo4::nif::fbx_detail {

using Point = std::array<double, 3>;

// Row-major linear part applied to column vectors, then the translation.
struct Affine {
  std::array<Point, 3> linear{Point{1.0, 0.0, 0.0}, Point{0.0, 1.0, 0.0}, Point{0.0, 0.0, 1.0}};
  Point translation{};
};

Affine operator*(const Affine& outer, const Affine& inner);
Affine translation_by(const Point& offset);
Affine scale_by(const Point& factors);
// order is the FBX RotationOrder value; the first named axis is applied first.
Affine rotation_by(const Point& degrees, int order);
// The file stores columns first, with the translation in elements 12 to 14.
Affine from_column_major(const std::vector<double>& values);
Affine inverse(const Affine& m);
double determinant(const Affine& m);
Point apply(const Affine& m, const Point& p);
Point rotate(const Affine& m, const Point& direction);
Affine transposed_linear(const Affine& m);
Point normalized(const Point& v, const Point& fallback);
// Orthonormal rotation and translation of m; returns false and keeps the identity rotation for a flat matrix.
bool rigid_part(const Affine& m, Affine& out);

std::string text_of(const Element* element);
std::vector<double> doubles_of(const Element* element);
std::vector<std::int64_t> integers_of(const Element* element);

struct Polygons {
  std::vector<Point> points;
  std::vector<std::uint32_t> corners;
  std::vector<std::uint32_t> starts;
  std::vector<Point> normals;
  std::vector<std::array<float, 2>> uvs;
  std::vector<std::array<float, 4>> colours;
  std::vector<std::uint32_t> materials;
  std::size_t skipped{0};

  std::size_t size() const { return starts.empty() ? 0 : starts.size() - 1; }
};

// Normals, UVs (v flipped to the NIF origin) and colours come out one per corner.
Polygons read_polygons(const Element& geometry, const std::string& name);

// Corner indices of the triangles of one polygon, in the polygon's winding.
std::vector<std::array<std::uint32_t, 3>> triangulate(const Polygons& polygons, std::size_t polygon);

}
