#pragma once

#include "fo4/nif/describe.hpp"
#include "fo4/nif/nif.hpp"

#include <vector>

namespace fo4::nif {

std::vector<VerifyCheck> skin_checks(const NifFile& nif, const std::vector<Shape>& shapes);

}
