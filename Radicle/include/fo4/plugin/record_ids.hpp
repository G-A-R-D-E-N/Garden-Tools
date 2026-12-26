#pragma once

#include <string>
#include <vector>

#include "fo4/plugin_core/container.hpp"

namespace fo4 {

struct RecordIdProblem {
  const Record* record{nullptr};
  bool duplicate{false};
  std::string message;
};

// Requires: record form keys are assigned; each problem borrows its record from plugin.
std::vector<RecordIdProblem> find_record_id_problems(const Plugin& plugin);

}  // namespace fo4
