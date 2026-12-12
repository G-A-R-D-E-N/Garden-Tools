#pragma once

#include "fo4/nif/nif.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fo4::nif {

enum class SkinFindingLevel : std::uint8_t { error, warning };

struct SkinFinding {
  SkinFindingLevel level{SkinFindingLevel::error};
  std::string where;
  std::string what;
};

struct SkinReport {
  std::uint32_t block{0};
  std::size_t bones{0};
  std::size_t bind_transforms{0};
  std::size_t used_bones{0};
  std::vector<SkinFinding> findings;
  bool ok() const noexcept;
  std::size_t errors() const noexcept;
  std::size_t warnings() const noexcept;
};

SkinReport validate_skin(const NifFile& nif, const Shape& shape);

}
