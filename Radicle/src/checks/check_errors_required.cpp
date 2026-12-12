#include "check_errors_internal.hpp"

#include "fo4/schema/record_constraints.hpp"

#include <algorithm>
#include <cstddef>
#include <string>
#include <utility>
#include <vector>

namespace fo4 {
namespace {

constexpr Signature k_onam = Signature::from_string("ONAM");
constexpr Signature k_data = Signature::from_string("DATA");

// Invariant: Fallout4.esm and four DLCs ship SCOL placeholders with neither ONAM nor DATA.
bool required_exempt(Signature record, Signature subrecord) noexcept {
  return record == sig_scol && (subrecord == k_onam || subrecord == k_data);
}

}  // namespace

void check_required_subrecords(const Plugin& plugin, const Record& record, FindingSink& sink) {
  if (record.undecodable || record.header.flags.is_deleted() || is_partial_form(record)) return;
  const auto constraint = schema::record_authoring_constraint(record.header.signature);
  if (!constraint) return;
  std::vector<Signature> reported;
  for (const auto& rule : schema::authoring_subrecords(*constraint)) {
    if (rule.minimum == 0 || required_exempt(record.header.signature, rule.signature)) continue;
    if (std::find(reported.begin(), reported.end(), rule.signature) != reported.end()) continue;
    std::size_t count = 0;
    for (const auto& sub : record.subrecords) {
      if (sub.signature == rule.signature) ++count;
    }
    if (count >= rule.minimum) continue;
    reported.push_back(rule.signature);
    CheckFinding finding;
    finding.code = CheckCode::required_subrecord_missing;
    finding.severity = CheckSeverity::error;
    finding.plugin = plugin.key;
    finding.record = record.form_key;
    finding.subrecord = rule.signature;
    finding.message = "Missing required members: " + rule.signature.to_string();
    sink.add(std::move(finding));
  }
}

}  // namespace fo4
