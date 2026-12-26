#include "fo4/plugin/record_ids.hpp"

#include "fo4/plugin_core/visit.hpp"

#include <cstdint>
#include <set>

namespace fo4 {

std::vector<RecordIdProblem> find_record_id_problems(const Plugin& plugin) {
  std::vector<RecordIdProblem> problems;
  std::set<std::uint32_t> ids;
  visit_records(plugin, [&](const Record& record) {
    if (&record == &plugin.tes4) return;
    const auto label = record.header.signature.to_string() + " " + std::to_string(record.header.form_id.value());
    if (record.form_key.owner().empty()) {
      problems.push_back({&record, false, "record " + label + " has a FormID outside the master table"});
    }
    if (!ids.insert(record.header.form_id.value()).second) {
      problems.push_back({&record, true, "record " + label + " reuses the FormID of another record"});
    }
  });
  return problems;
}

}  // namespace fo4
