#include "fo4/nif/model_bounds.hpp"

#include "fo4/forms/object_bounds.hpp"
#include "fo4/nif/mesh_plain.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <limits>

namespace fo4::nif {

std::optional<forms::ObjectBounds> model_object_bounds(const NifFile& nif) {
  PlainMeshOptions options;
  options.units_per_metre = 1.0f;
  const auto mesh = read_plain_mesh(nif, options);

  constexpr double inf = std::numeric_limits<double>::infinity();
  std::array<double, 3> low{inf, inf, inf};
  std::array<double, 3> high{-inf, -inf, -inf};
  bool any = false;
  for (const auto& part : mesh.parts) {
    for (std::size_t at = 0; at + 2 < part.positions.size(); at += 3) {
      // Invariant: the plain mesh frame is NIF (x, z, -y), so NIF y is the negated third component.
      const std::array<double, 3> point{part.positions[at], -static_cast<double>(part.positions[at + 2]),
                                        part.positions[at + 1]};
      for (std::size_t axis = 0; axis < 3; ++axis) {
        low[axis] = std::min(low[axis], point[axis]);
        high[axis] = std::max(high[axis], point[axis]);
      }
      any = true;
    }
  }
  if (!any) return std::nullopt;
  return forms::object_bounds_from_extent(low, high);
}

}  // namespace fo4::nif
