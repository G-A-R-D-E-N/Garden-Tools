#pragma once

#include "fo4/core/signature.hpp"

#include <cstdint>
#include <span>
#include <string_view>

namespace fo4 {

enum class ConflictPriority {
  ignore,
  benign_if_added,
  benign,
  override_,
  normal,
  normal_ignore_empty,
  critical,
};

struct ConflictPriorityRule {
  Signature record{};
  Signature subrecord{};
  ConflictPriority priority{ConflictPriority::normal};
};

struct ConflictFieldPriorityRule {
  Signature record;
  Signature subrecord;
  std::string_view path;
  ConflictPriority priority{ConflictPriority::normal};
};

struct ConflictRangePriorityRule {
  Signature record;
  Signature subrecord;
  std::uint32_t offset{0};
  std::uint32_t width{0};
  std::uint32_t stride{0};
  std::uint32_t count{0};
  ConflictPriority priority{ConflictPriority::normal};
};

struct ConflictOptionalStructRule {
  Signature record;
  Signature subrecord;
  std::uint32_t offset{0};
};

std::span<const ConflictPriorityRule> xedit_subrecord_priorities();
std::span<const ConflictFieldPriorityRule> xedit_field_priorities();
std::span<const ConflictPriorityRule> xedit_unmodelled_arm_priorities();
std::span<const ConflictRangePriorityRule> xedit_range_priorities();
std::span<const ConflictOptionalStructRule> xedit_optional_structs();

}  // namespace fo4
