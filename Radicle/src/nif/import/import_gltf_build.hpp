#pragma once

#include "fo4/nif/nif.hpp"
#include "import_gltf_scene.hpp"

#include <cstddef>
#include <vector>

namespace fo4::nif::import_detail {

std::vector<std::byte> build_gltf_nif(const GltfScene& scene, const NifFile* skeleton, bool box_collision);

}
