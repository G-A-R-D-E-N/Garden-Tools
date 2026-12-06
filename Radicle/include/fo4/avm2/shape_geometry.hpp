#pragma once

#include <fo4/core/constants.hpp>
#include <fo4/swf/swf.hpp>
#include <fo4/swf/swf_art.hpp>

#include <cstdint>
#include <memory>
#include <vector>

namespace fo4::avm2 {

struct ShapePoint {
  double x{0.0};
  double y{0.0};

  bool operator==(const ShapePoint&) const = default;
};

class DisplayObject;

/* A border fragment must stay open, so even-odd testing counts each raw segment once. */
struct ShapeEdge {
  std::vector<ShapePoint> points;
  std::uint32_t fill0{0};
  std::uint32_t fill1{0};

  bool operator==(const ShapeEdge&) const = default;
};

/* Raw border fragments must stay unlooped, because real edges border fill0 and fill1 without forming loops. */
struct ShapeGeometry {
  std::vector<ShapeEdge> edges;

  bool operator==(const ShapeGeometry&) const = default;
};

/* Requires the divisor that converts edge units to pixels; the returned edges are in pixels. */
ShapeGeometry geometry_from_shape_records(const std::vector<swf::SwfShapeRecord>& records,
                                          double twips_per_pixel = k_twips_per_pixel);

/* Requires open fragments; crossings count over raw segments, and a point with an odd count for any fill style hits. */
bool shape_contains(const ShapeGeometry& geometry, double x, double y);

/* Requires the object's graphics value; a missing Graphics object gives an empty geometry. */
std::shared_ptr<const ShapeGeometry> drawn_geometry_of(const DisplayObject& object);

/* Requires nothing; key must be 0 and shape null when the object has no Graphics object. */
struct DrawnArt {
  std::uint64_t key{0};
  std::uint64_t revision{0};
  std::shared_ptr<const swf::ArtShape> shape;
};

/* Requires nothing; the revision advances on every Graphics command and clear, and the shape is shared, never copied. */
DrawnArt drawn_art_of(const DisplayObject& object);

/* Requires nothing; placed geometry wins over drawn geometry, and both are shared, never copied. */
std::shared_ptr<const ShapeGeometry> effective_shape_geometry(const DisplayObject& object);

}  // namespace fo4::avm2
