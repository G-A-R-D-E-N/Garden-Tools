#pragma once

#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/nif.hpp"

#include <vector>

struct radicle_nif {
  fo4::nif::NifFile file;
  std::vector<fo4::nif::Shape> shapes;
  std::vector<fo4::nif::CollisionBlob> collisions;
};
