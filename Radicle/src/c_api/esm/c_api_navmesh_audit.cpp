#include "c_api_forms_internal.hpp"
#include "fo4/c_api_navmesh.h"
#include "fo4/environment/navmesh_rules.hpp"
#include "fo4/navmesh/mesh.hpp"

#include <nlohmann/json.hpp>

#include <string>

namespace {

using namespace radicle_c_forms_detail;
using nlohmann::json;
namespace nav = fo4::navmesh;

const char* severity_of(nav::IssueKind kind) {
  switch (kind) {
    case nav::IssueKind::degenerate:
    case nav::IssueKind::inverted:
    case nav::IssueKind::bad_index:
    case nav::IssueKind::stale_edge:
      return "critical";
    default:
      return "warning";
  }
}

std::string describe(const nav::Issue& issue) {
  const auto where = issue.triangle >= 0 ? " at triangle " + std::to_string(issue.triangle) : std::string{};
  switch (issue.kind) {
    case nav::IssueKind::degenerate: return "Degenerate triangle (zero area)" + where;
    case nav::IssueKind::inverted: return "Inverted triangle (clockwise seen from above)" + where;
    case nav::IssueKind::bad_index: return "Triangle references a missing vertex or edge" + where;
    case nav::IssueKind::stale_edge: return "Edge adjacency does not match the neighbour" + where;
    case nav::IssueKind::unlinked_edge: return "Edge meets another triangle but is not linked" + where;
    case nav::IssueKind::overlap: return "Overlapping triangles" + where;
    case nav::IssueKind::island: return "Disconnected island of " + std::to_string(issue.count) + " triangles" + where;
  }
  return "Navmesh problem";
}

json unreadable(const std::string& text) {
  return {{"Code", "NavmeshUnreadable"}, {"Detail", ""}, {"Severity", "critical"}, {"Description", text},
          {"triangle", -1}, {"edge", -1}, {"count", 1}};
}

json problem_rows(const fo4::Record& record) {
  json rows = json::array();
  for (const auto& sub : record.subrecords) {
    if (sub.signature != fo4::Signature::from_string("NVNM")) continue;
    std::string error;
    const auto mesh = nav::parse(sub.data, &error);
    if (!mesh) {
      rows.push_back(unreadable("Navmesh geometry cannot be read: " + error));
      break;
    }
    std::size_t overlaps = 0;
    for (const auto& issue : nav::check(*mesh)) {
      if (issue.kind == nav::IssueKind::overlap) ++overlaps;
      rows.push_back({{"Code", nav::issue_code(issue.kind)},
                      {"Detail", issue.triangle >= 0 ? std::to_string(issue.triangle) : std::string{}},
                      {"Severity", severity_of(issue.kind)},
                      {"Description", describe(issue)},
                      {"triangle", issue.triangle},
                      {"edge", issue.edge},
                      {"count", issue.count}});
    }
    if (overlaps >= nav::k_max_overlap_issues) {
      rows.push_back({{"Code", "OverlapsTruncated"}, {"Detail", ""}, {"Severity", "warning"},
                      {"Description", "Overlap reporting stopped at " + std::to_string(overlaps) + " triangle pairs"},
                      {"triangle", -1}, {"edge", -1}, {"count", overlaps}});
    }
    break;
  }
  return rows;
}

const char* audit_kind_name(fo4::env::NavmeshAuditKind kind) {
  switch (kind) {
    case fo4::env::NavmeshAuditKind::broken_link: return "brokenLink";
    case fo4::env::NavmeshAuditKind::open_border_edge: return "openBorderEdge";
    case fo4::env::NavmeshAuditKind::island: return "island";
  }
  return "unknown";
}

}  // namespace

extern "C" {

radicle_status radicle_env_check_navmesh(const radicle_env* env, radicle_form_key navmesh, char** out_rows_json) {
  clear_error();
  if (out_rows_json != nullptr) *out_rows_json = nullptr;
  constexpr auto required = "env, a valid navmesh key and out_rows_json are required";
  if (!all_present(env, out_rows_json)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, required);
  return guarded("unknown exception while checking a navmesh", [&] {
    const auto key = to_form_key(navmesh);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, required);
    const auto* winner = env->value.winner(*key);
    if (winner == nullptr || winner->record->header.signature != fo4::Signature::from_string("NAVM")) {
      return fail(RADICLE_STATUS_NOT_FOUND, "no NAVM with that key");
    }
    return copy_out_string(problem_rows(*winner->record).dump(), out_rows_json);
  });
}

radicle_status radicle_env_audit_navmeshes(const radicle_env* env, radicle_form_key scope, int32_t scope_is_world,
                                           char** out_audit_json) {
  clear_error();
  if (out_audit_json != nullptr) *out_audit_json = nullptr;
  constexpr auto required = "env, a valid CELL or WRLD key and out_audit_json are required";
  if (!all_present(env, out_audit_json)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, required);
  return guarded("unknown exception while auditing navmeshes", [&] {
    const auto key = to_form_key(scope);
    if (!key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, required);
    const auto* winner = env->value.winner(*key);
    const auto wanted = fo4::Signature::from_string(scope_is_world != 0 ? "WRLD" : "CELL");
    if (winner == nullptr || winner->record->header.signature != wanted) {
      return fail(RADICLE_STATUS_NOT_FOUND, scope_is_world != 0 ? "no WRLD with that key" : "no CELL with that key");
    }
    const auto result = scope_is_world != 0 ? fo4::env::audit_worldspace_navmeshes(env->value, *key)
                                            : fo4::env::audit_cell_navmeshes(env->value, *key);
    json findings = json::array();
    for (const auto& finding : result.findings) {
      findings.push_back({{"kind", audit_kind_name(finding.kind)},
                          {"navmesh", finding.navmesh.to_string()},
                          {"triangle", finding.triangle},
                          {"edge", finding.edge},
                          {"target", finding.target.to_string()},
                          {"size", finding.size}});
    }
    json unreadable_meshes = json::array();
    for (const auto& mesh : result.unreadable) unreadable_meshes.push_back(mesh.to_string());
    const json out{{"navmeshes", result.navmeshes},
                   {"triangles", result.triangles},
                   {"skippedTriangles", result.skipped_triangles},
                   {"components", result.components},
                   {"outerEdges", result.outer_edges},
                   {"findings", findings},
                   {"unreadable", unreadable_meshes}};
    return copy_out_string(out.dump(), out_audit_json);
  });
}

}  // extern "C"
