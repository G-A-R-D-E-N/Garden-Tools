#pragma once

#include "fo4/nif/shape/shape_mesh.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fo4::nif::mesh_detail {
struct Delta;
}

namespace fo4::nif::shape_detail {
struct Layout;
}

namespace fo4::nif::skin_detail {

std::optional<std::string> apply_skin_op(const NifFile& nif, const ShapeOpRequest& request, std::uint32_t block,
                                         const Shape& shape, const shape_detail::Layout& layout,
                                         std::vector<std::byte>& bytes, mesh_detail::Delta* delta);

}
