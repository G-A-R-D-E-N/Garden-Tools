#pragma once

#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/nif.hpp"

#include <map>
#include <mutex>
#include <vector>

struct radicle_nif {
  fo4::nif::NifFile file;
  std::vector<fo4::nif::Shape> shapes;
  std::vector<fo4::nif::CollisionBlob> collisions;
  mutable std::mutex segment_mutex;
  mutable std::map<std::uint32_t, fo4::nif::SegmentTable> segments;
};
