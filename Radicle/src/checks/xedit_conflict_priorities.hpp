#pragma once

#include "fo4/checks/conflict_kind.hpp"

#include <span>
#include <string_view>

namespace fo4 {

struct ConflictFieldPriorityRule {
  Signature record;
  Signature subrecord;
  std::string_view path;
  ConflictPriority priority{ConflictPriority::normal};
};

std::span<const ConflictPriorityRule> xedit_subrecord_priorities();
std::span<const ConflictFieldPriorityRule> xedit_field_priorities();

}  // namespace fo4
