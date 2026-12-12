#pragma once

#include "fo4/forms/ui_records.hpp"
#include "fo4/nif/nif.hpp"

#include <optional>

namespace fo4::nif {

// Invariant: the box covers every vertex of every shape in model space, in game units and NIF axes, including skinned shapes at their bind pose; nullopt when the model has no vertices.
std::optional<forms::ObjectBounds> model_object_bounds(const NifFile& nif);

}  // namespace fo4::nif
