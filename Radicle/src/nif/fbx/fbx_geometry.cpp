#include "fbx_geometry.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <stdexcept>

namespace fo4::nif::fbx_detail {
namespace {

constexpr std::size_t k_max_points = 4u * 1024u * 1024u;
constexpr std::size_t k_max_corners = 8u * 1024u * 1024u;
constexpr std::size_t k_max_ear_clip_corners = 512;
constexpr double k_half_max = 65504.0;
constexpr double k_flat = 1e-12;

double dot(const Point& a, const Point& b) { return a[0] * b[0] + a[1] * b[1] + a[2] * b[2]; }
Point cross(const Point& a, const Point& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

[[noreturn]] void refuse(const std::string& name, const std::string& what) {
  throw std::runtime_error("FBX mesh '" + name + "' " + what);
}

enum class Mapping { corner, vertex, polygon, all };

struct Layer {
  std::vector<double> data;
  std::vector<std::int64_t> index;
  Mapping mapping{Mapping::corner};
  bool indexed{false};
  std::size_t width{0};
  bool present{false};

  const double* at(std::size_t corner, std::size_t vertex, std::size_t polygon, const std::string& name) const {
    std::size_t key = 0;
    if (mapping == Mapping::corner) key = corner;
    if (mapping == Mapping::vertex) key = vertex;
    if (mapping == Mapping::polygon) key = polygon;
    if (indexed) {
      if (key >= index.size()) refuse(name, "has a layer with too few indices");
      if (index[key] < 0) return nullptr;
      key = static_cast<std::size_t>(index[key]);
    }
    if (key >= data.size() / width) refuse(name, "has a layer with too few values");
    return data.data() + key * width;
  }
};

Mapping mapping_of(const Element& layer, const std::string& name) {
  const auto text = text_of(layer.child("MappingInformationType"));
  if (text == "ByPolygonVertex") return Mapping::corner;
  if (text == "ByVertice" || text == "ByVertex" || text == "ByControlPoint") return Mapping::vertex;
  if (text == "ByPolygon") return Mapping::polygon;
  if (text == "AllSame") return Mapping::all;
  refuse(name, "has a layer mapped by '" + text + "', which is not supported");
}

Layer read_layer(const Element& geometry, const char* element, const char* values, const char* indices,
                 std::size_t width, const std::string& name) {
  Layer out;
  out.width = width;
  const auto* layer = geometry.child(element);
  if (layer == nullptr) return out;
  out.data = doubles_of(layer->child(values));
  if (out.data.empty()) return out;
  out.mapping = mapping_of(*layer, name);
  const auto reference = text_of(layer->child("ReferenceInformationType"));
  if (reference == "IndexToDirect" || reference == "Index") {
    out.index = integers_of(layer->child(indices));
    out.indexed = true;
  } else if (reference != "Direct") {
    refuse(name, "has a layer referenced by '" + reference + "', which is not supported");
  }
  out.present = true;
  return out;
}

Point newell(const Polygons& polygons, std::size_t first, std::size_t last) {
  Point sum{};
  for (std::size_t c = first; c < last; ++c) {
    const auto& a = polygons.points[polygons.corners[c]];
    const auto& b = polygons.points[polygons.corners[c + 1 == last ? first : c + 1]];
    sum[0] += (a[1] - b[1]) * (a[2] + b[2]);
    sum[1] += (a[2] - b[2]) * (a[0] + b[0]);
    sum[2] += (a[0] - b[0]) * (a[1] + b[1]);
  }
  return sum;
}

}

Affine operator*(const Affine& outer, const Affine& inner) {
  Affine out;
  for (std::size_t i = 0; i < 3; ++i) {
    for (std::size_t j = 0; j < 3; ++j) {
      out.linear[i][j] = outer.linear[i][0] * inner.linear[0][j] + outer.linear[i][1] * inner.linear[1][j] +
                         outer.linear[i][2] * inner.linear[2][j];
    }
  }
  out.translation = fbx_detail::apply(outer, inner.translation);
  return out;
}

Affine translation_by(const Point& offset) {
  Affine out;
  out.translation = offset;
  return out;
}

Affine scale_by(const Point& factors) {
  Affine out;
  for (std::size_t i = 0; i < 3; ++i) out.linear[i][i] = factors[i];
  return out;
}

Affine rotation_by(const Point& degrees, int order) {
  constexpr std::array<std::array<int, 3>, 6> k_orders{
      {{0, 1, 2}, {0, 2, 1}, {1, 2, 0}, {1, 0, 2}, {2, 0, 1}, {2, 1, 0}}};
  if (order < 0 || order >= static_cast<int>(k_orders.size())) {
    throw std::runtime_error("FBX rotation order " + std::to_string(order) + " is not supported");
  }
  Affine out;
  for (const int axis : k_orders[static_cast<std::size_t>(order)]) {
    const double angle = degrees[static_cast<std::size_t>(axis)] * std::numbers::pi / 180.0;
    const auto u = static_cast<std::size_t>((axis + 1) % 3);
    const auto v = static_cast<std::size_t>((axis + 2) % 3);
    Affine step;
    step.linear[u][u] = std::cos(angle);
    step.linear[u][v] = -std::sin(angle);
    step.linear[v][u] = std::sin(angle);
    step.linear[v][v] = std::cos(angle);
    out = step * out;
  }
  return out;
}

Affine from_column_major(const std::vector<double>& values) {
  if (values.size() != 16) throw std::runtime_error("FBX file is damaged: a matrix does not hold 16 numbers");
  Affine out;
  for (std::size_t i = 0; i < 3; ++i) {
    for (std::size_t j = 0; j < 3; ++j) out.linear[i][j] = values[j * 4 + i];
    out.translation[i] = values[12 + i];
  }
  return out;
}

double determinant(const Affine& m) { return dot(m.linear[0], cross(m.linear[1], m.linear[2])); }

Affine inverse(const Affine& m) {
  const double det = determinant(m);
  if (det == 0.0 || !std::isfinite(det)) throw std::runtime_error("FBX scene has a transform that cannot be inverted");
  const std::array<Point, 3> columns{cross(m.linear[1], m.linear[2]), cross(m.linear[2], m.linear[0]),
                                     cross(m.linear[0], m.linear[1])};
  Affine out;
  for (std::size_t i = 0; i < 3; ++i) {
    for (std::size_t j = 0; j < 3; ++j) out.linear[i][j] = columns[j][i] / det;
  }
  const auto moved = fbx_detail::rotate(out, m.translation);
  out.translation = {-moved[0], -moved[1], -moved[2]};
  return out;
}

Point rotate(const Affine& m, const Point& direction) {
  return {dot(m.linear[0], direction), dot(m.linear[1], direction), dot(m.linear[2], direction)};
}

Point apply(const Affine& m, const Point& p) {
  const auto moved = fbx_detail::rotate(m, p);
  return {moved[0] + m.translation[0], moved[1] + m.translation[1], moved[2] + m.translation[2]};
}

Affine transposed_linear(const Affine& m) {
  Affine out;
  for (std::size_t i = 0; i < 3; ++i) {
    for (std::size_t j = 0; j < 3; ++j) out.linear[i][j] = m.linear[j][i];
  }
  return out;
}

Point normalized(const Point& v, const Point& fallback) {
  const double length = std::sqrt(dot(v, v));
  if (!(length > k_flat) || !std::isfinite(length)) return fallback;
  return {v[0] / length, v[1] / length, v[2] / length};
}

bool rigid_part(const Affine& m, Affine& out) {
  out = translation_by(m.translation);
  const auto columns = transposed_linear(m).linear;
  Point first = normalized(columns[0], {});
  const double along = dot(columns[1], first);
  const Point second = normalized({columns[1][0] - along * first[0], columns[1][1] - along * first[1],
                                   columns[1][2] - along * first[2]},
                                  {});
  Point third = cross(first, second);
  if (dot(third, third) < 0.5 || determinant(m) == 0.0) return false;
  if (dot(third, columns[2]) < 0.0) {
    first = {-first[0], -first[1], -first[2]};
    third = {-third[0], -third[1], -third[2]};
  }
  for (std::size_t i = 0; i < 3; ++i) out.linear[i] = {first[i], second[i], third[i]};
  return true;
}

std::string text_of(const Element* element) {
  if (element == nullptr || element->props.empty()) return {};
  const auto* text = std::get_if<std::string>(&element->props.front());
  return text == nullptr ? std::string{} : *text;
}

std::vector<double> doubles_of(const Element* element) {
  if (element == nullptr || element->props.empty()) return {};
  if (const auto* wide = std::get_if<std::vector<double>>(&element->props.front())) return *wide;
  if (const auto* narrow = std::get_if<std::vector<float>>(&element->props.front())) {
    return {narrow->begin(), narrow->end()};
  }
  return {};
}

std::vector<std::int64_t> integers_of(const Element* element) {
  if (element == nullptr || element->props.empty()) return {};
  if (const auto* narrow = std::get_if<std::vector<std::int32_t>>(&element->props.front())) {
    return {narrow->begin(), narrow->end()};
  }
  if (const auto* wide = std::get_if<std::vector<std::int64_t>>(&element->props.front())) return *wide;
  return {};
}

Polygons read_polygons(const Element& geometry, const std::string& name) {
  Polygons out;
  const auto coordinates = doubles_of(geometry.child("Vertices"));
  const auto raw = integers_of(geometry.child("PolygonVertexIndex"));
  if (coordinates.size() % 3 != 0) refuse(name, "has a vertex list that is not a multiple of three");
  if (coordinates.size() / 3 > k_max_points || raw.size() > k_max_corners) refuse(name, "exceeds the import budget");
  out.points.reserve(coordinates.size() / 3);
  for (std::size_t i = 0; i < coordinates.size(); i += 3) {
    const Point point{coordinates[i], coordinates[i + 1], coordinates[i + 2]};
    if (!std::isfinite(dot(point, point))) refuse(name, "has a vertex that is not a finite number");
    out.points.push_back(point);
  }

  const auto normals =
      read_layer(geometry, "LayerElementNormal", "Normals", "NormalsIndex", 3, name);
  const auto uvs = read_layer(geometry, "LayerElementUV", "UV", "UVIndex", 2, name);
  const auto colours = read_layer(geometry, "LayerElementColor", "Colors", "ColorIndex", 4, name);
  const auto* material_layer = geometry.child("LayerElementMaterial");
  std::vector<std::int64_t> materials;
  Mapping material_mapping = Mapping::all;
  if (material_layer != nullptr) {
    materials = integers_of(material_layer->child("Materials"));
    if (!materials.empty()) material_mapping = mapping_of(*material_layer, name);
  }

  out.starts.push_back(0);
  std::size_t first = 0;
  std::size_t polygon = 0;
  for (std::size_t end = 0; end < raw.size(); ++end) {
    if (raw[end] >= 0) continue;
    const std::size_t count = end - first + 1;
    if (count < 3) {
      ++out.skipped;
    } else {
      const std::size_t start = out.corners.size();
      for (std::size_t c = first; c <= end; ++c) {
        const std::int64_t vertex = raw[c] < 0 ? ~raw[c] : raw[c];
        if (static_cast<std::uint64_t>(vertex) >= out.points.size()) refuse(name, "points at a vertex it does not have");
        out.corners.push_back(static_cast<std::uint32_t>(vertex));
      }
      out.starts.push_back(static_cast<std::uint32_t>(out.corners.size()));
      const Point flat = normalized(newell(out, start, out.corners.size()), {0.0, 0.0, 1.0});
      for (std::size_t c = first; c <= end; ++c) {
        const std::size_t vertex = out.corners[start + c - first];
        const double* normal = normals.present ? normals.at(c, vertex, polygon, name) : nullptr;
        out.normals.push_back(normal == nullptr ? flat : Point{normal[0], normal[1], normal[2]});
        const double* uv = uvs.present ? uvs.at(c, vertex, polygon, name) : nullptr;
        std::array<float, 2> texcoord{0.0f, 0.0f};
        if (uv != nullptr) {
          if (!(std::fabs(uv[0]) <= k_half_max && std::fabs(1.0 - uv[1]) <= k_half_max)) {
            refuse(name, "has a texture coordinate outside the half-float range");
          }
          texcoord = {static_cast<float>(uv[0]), static_cast<float>(1.0 - uv[1])};
        }
        out.uvs.push_back(texcoord);
        if (!colours.present) continue;
        const double* colour = colours.at(c, vertex, polygon, name);
        std::array<float, 4> rgba{1.0f, 1.0f, 1.0f, 1.0f};
        if (colour != nullptr) {
          for (std::size_t k = 0; k < 4; ++k) {
            rgba[k] = std::isfinite(colour[k]) ? static_cast<float>(std::clamp(colour[k], 0.0, 1.0)) : 1.0f;
          }
        }
        out.colours.push_back(rgba);
      }
      std::int64_t material = 0;
      if (!materials.empty()) {
        const std::size_t key = material_mapping == Mapping::polygon ? polygon : 0;
        if (key >= materials.size()) refuse(name, "has too few material assignments");
        material = std::max<std::int64_t>(materials[key], 0);
      }
      out.materials.push_back(static_cast<std::uint32_t>(std::min<std::int64_t>(material, 0xFFFF)));
    }
    ++polygon;
    first = end + 1;
  }
  return out;
}

std::vector<std::array<std::uint32_t, 3>> triangulate(const Polygons& polygons, std::size_t polygon) {
  const std::uint32_t first = polygons.starts[polygon];
  const std::uint32_t last = polygons.starts[polygon + 1];
  std::vector<std::uint32_t> ring;
  ring.reserve(last - first);
  for (std::uint32_t c = first; c < last; ++c) ring.push_back(c);
  std::vector<std::array<std::uint32_t, 3>> out;
  out.reserve(ring.size() - 2);

  if (ring.size() > 3) {
    const Point normal = newell(polygons, first, last);
    std::size_t drop = 0;
    for (std::size_t k = 1; k < 3; ++k) {
      if (std::fabs(normal[k]) > std::fabs(normal[drop])) drop = k;
    }
    const std::size_t u = (drop + 1) % 3;
    const std::size_t v = (drop + 2) % 3;
    const double turn = normal[drop] < 0.0 ? -1.0 : 1.0;
    const auto at = [&](std::uint32_t corner) -> const Point& { return polygons.points[polygons.corners[corner]]; };
    const auto side = [&](const Point& a, const Point& b, const Point& p) {
      return turn * ((b[u] - a[u]) * (p[v] - a[v]) - (b[v] - a[v]) * (p[u] - a[u]));
    };
    if (ring.size() <= k_max_ear_clip_corners) {
      bool clipped = true;
      while (ring.size() > 3 && clipped) {
        clipped = false;
        for (std::size_t i = 0; i < ring.size(); ++i) {
          const std::size_t before = (i + ring.size() - 1) % ring.size();
          const std::size_t after = (i + 1) % ring.size();
          const auto& a = at(ring[before]);
          const auto& b = at(ring[i]);
          const auto& c = at(ring[after]);
          if (!(side(a, b, c) > 0.0))
            continue;
          bool blocked = false;
          for (std::size_t other = 0; other < ring.size() && !blocked; ++other) {
            if (other == before || other == i || other == after)
              continue;
            const auto& p = at(ring[other]);
            if (p == a || p == b || p == c)
              continue;
            blocked = side(a, b, p) >= 0.0 && side(b, c, p) >= 0.0 && side(c, a, p) >= 0.0;
          }
          if (blocked)
            continue;
          out.push_back({ring[before], ring[i], ring[after]});
          ring.erase(ring.begin() + static_cast<std::ptrdiff_t>(i));
          clipped = true;
          break;
        }
      }
    } else {
      for (std::size_t i = 0; i < ring.size(); ++i) {
        const std::size_t before = (i + ring.size() - 1) % ring.size();
        const std::size_t after = (i + 1) % ring.size();
        if (side(at(ring[before]), at(ring[i]), at(ring[after])) < 0.0) {
          throw std::runtime_error("FBX polygon has more than " + std::to_string(k_max_ear_clip_corners) +
                                   " corners and is concave");
        }
      }
      for (std::size_t i = 1; i + 1 < ring.size(); ++i) {
        if (side(at(ring[0]), at(ring[i]), at(ring[i + 1])) < 0.0) {
          throw std::runtime_error("FBX polygon has more than " + std::to_string(k_max_ear_clip_corners) +
                                   " corners and is concave");
        }
      }
    }
  }
  for (std::size_t i = 1; i + 1 < ring.size(); ++i) out.push_back({ring[0], ring[i], ring[i + 1]});
  return out;
}

}
