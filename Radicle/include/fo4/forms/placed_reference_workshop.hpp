#pragma once

#include "fo4/forms/cell_edit.hpp"

#include <array>
#include <optional>
#include <string>
#include <vector>

namespace fo4::forms {

struct WorkshopSetup {
  FormKey workbench;
  FormKey primitive_keyword;
  std::optional<FormKey> primitive;
  std::optional<FormKey> location;
  std::optional<FormKey> primitive_base;
  std::array<float, 3> primitive_size{2048.0f, 2048.0f, 1024.0f};
};

struct WorkshopIssue {
  std::string code;
  std::string message;
  bool fixable{false};
  bool fixed{false};
};

struct WorkshopReport {
  std::vector<WorkshopIssue> issues;
  std::optional<FormKey> linked_primitive;
  std::optional<FormKey> location;
};

// Requires: workbench is a placed REFR; problems are returned as issues, only a missing environment record throws.
WorkshopReport validate_workshop_setup(const fo4::env::Environment& env, const WorkshopSetup& setup);

// Requires: the keyword, primitive, primitive base and location owners are already masters of the patch; fixes only what validate_workshop_setup marked fixable.
WorkshopReport apply_workshop_setup(Plugin& patch, const fo4::env::Environment& env, const WorkshopSetup& setup);

}  // namespace fo4::forms
