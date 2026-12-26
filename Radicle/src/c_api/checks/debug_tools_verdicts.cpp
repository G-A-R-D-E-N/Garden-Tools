#include "debug_tools.hpp"

#include <algorithm>
#include <set>
#include <string_view>

namespace radicle_debug_tools {
namespace {

void from_error(Row& row, const json& error) {
  static const std::set<std::string> skips{"NoEnvironment",     "PrevisNoEnvironment", "PrevisDataDir",
                                           "PrevisEnvironment", "NoDataRoots",         "NoAllowedRoots",
                                           "PluginNotLoaded"};
  const auto type = text_field(error, "type");
  row.set(skips.contains(type) ? "skip" : "error", type + ": " + text_field(error, "message"));
}

void asset_precedence(Row& row, const json& reply, const json&) {
  if (!truthy(field_or(reply, "Found", false))) {
    return row.set("skip", "No asset root or archive provides this path, so there is no precedence to show.");
  }
  const auto winner = field_or(reply, "Winner", json::object());
  const auto path = text_field(reply, "path");
  row.left = side("winner", text_field(winner, "Provider"), text_field(winner, "Container"));
  if (!has_field(reply, "Providers")) {
    return row.set("unverified", "The winner of " + path +
                                     " is shown (FO4IDE ordering, not proven engine order). This host does not list "
                                     "the other providers.");
  }
  std::string others;
  for (const auto& other : field_or(reply, "Others", json::array())) {
    others += (others.empty() ? "" : "; ") + text_field(other, "Provider");
    row.diff("overridden: " + text_field(other, "Provider") + " (" + text_field(other, "Kind") + ") " +
             text_field(other, "Container"));
  }
  row.right = side("other providers", "FO4IDE ordering", others.empty() ? "none" : others);
  const auto providers = count_field(reply, "Providers");
  if (providers <= 1) return row.set("pass", "Exactly one provider supplies " + path + ".");
  row.set("unverified", std::to_string(providers) + " providers supply " + path +
                            ". The winner shown is FO4IDE ordering, not proven engine order.");
}

void check_errors(Row& row, const json& reply, const json& context) {
  if (!reply.is_array()) return row.set("error", "The check reply was not a list of findings.");
  long long errors = 0;
  long long warnings = 0;
  bool truncated = false;
  for (const auto& found : reply) {
    const auto severity = text_field(found, "Severity");
    const auto code = text_field(found, "Code");
    if (code == "results_truncated") truncated = true;
    (severity == "error" || severity == "critical" ? errors : warnings) += 1;
    row.diff(severity + " " + code + " " + text_field(found, "FormKey") + ": " + text_field(found, "Message"));
  }
  const auto plugin = text_field(context, "plugin");
  row.left = side("errors", plugin, std::to_string(errors));
  row.right = side("warnings", plugin, std::to_string(warnings));
  row.set(errors > 0 ? "fail" : truncated ? "unverified" : "pass",
          std::to_string(errors) + " error(s), " + std::to_string(warnings) +
              " warning(s) (list capped at 200 findings by the check)." +
              (truncated ? " The check hit its 200-finding cap, so errors after the cap were not seen." : ""));
}

// The reply is nif.Verify for a loose winner, otherwise the ResolveAsset reply itself.
void nif_verify(Row& row, const json& reply, const json& context) {
  const auto resolved = field_or(context, "resolved", json::object());
  if (!truthy(field_or(resolved, "Found", false))) {
    return row.set("skip", "No asset root or archive provides this path.");
  }
  const auto winner = field_or(resolved, "Winner", json::object());
  if (text_field(winner, "Kind") != "loose") {
    return row.set("unsupported",
                   "The winning copy is inside a BA2. nif.Verify takes a file path and extracting would write the "
                   "asset cache, so only loose files are verified.");
  }
  const auto checks = field_or(reply, "checks", json());
  if (!checks.is_array() || checks.empty()) return row.set("error", "The verify reply had no checks.");
  long long failed = 0;
  for (const auto& check : checks) {
    const auto failure = text_field(check, "failure");
    if (failure.empty()) continue;
    ++failed;
    row.diff(text_field(check, "name") + ": " + failure);
  }
  row.left = side("file", text_field(winner, "Provider"), text_field(winner, "Container"));
  row.right = side("failed checks", "nif.Verify", std::to_string(failed));
  if (!has_field(reply, "failed") || count_field(reply, "failed") != failed) {
    return row.set("error", "The verify reply counts " + std::to_string(count_field(reply, "failed")) +
                                " failure(s) but lists " + std::to_string(failed) + ".");
  }
  row.set(failed > 0 ? "fail" : "pass",
          std::to_string(failed) + " of " + std::to_string(checks.size()) + " check(s) failed.");
}

bool valid_count(const json& value) {
  constexpr std::int64_t k_max_safe = 9007199254740991LL;
  if (value.is_number_unsigned()) return value.get<std::uint64_t>() <= static_cast<std::uint64_t>(k_max_safe);
  return value.is_number_integer() && value.get<std::int64_t>() >= 0 && value.get<std::int64_t>() <= k_max_safe;
}

struct ScanCounts {
  long long broken{0};
  long long outdated{0};
  long long problems{0};
  long long skipped{0};
  bool covered{true};
};

// False when a count is missing or is not a usable number.
bool scan_counts(const json& reply, ScanCounts& counts) {
  const auto summary = field_or(reply, "summary", json::object());
  const std::pair<const char*, long long*> fields[]{{"broken", &counts.broken},
                                                    {"outdated", &counts.outdated},
                                                    {"problems", &counts.problems},
                                                    {"skipped", &counts.skipped}};
  for (const auto& [key, out] : fields) {
    const bool required = std::string_view(key) == "broken" || std::string_view(key) == "outdated";
    const bool present = has_field(summary, key) || has_field(reply, key);
    const auto value = field_or(summary, key, field_or(reply, key, json()));
    if ((present && !valid_count(value)) || (value.is_null() && required)) return false;
    *out = has_field(summary, key) ? count_field(summary, key) : count_field(reply, key);
    if (!present) counts.covered = false;
  }
  return true;
}

void scan_rows(Row& row, const json& reply) {
  for (const char* key : {"broken", "outdated"}) {
    const auto cells = field_or(reply, key, json::array());
    if (!cells.is_array()) continue;
    for (const auto& cell : cells) {
      std::string codes;
      const auto issues = field_or(cell, "issues", json::array());
      if (!issues.is_array()) continue;
      for (const auto& issue : issues) codes += (codes.empty() ? "" : ",") + text_field(issue, "code");
      row.diff(std::string(key) + ": " + text_field(cell, "cell") + " " + text_field(cell, "plugin") + " " + codes);
    }
  }
}

void previs_scan(Row& row, const json& reply, const json& context) {
  ScanCounts counts;
  if (!scan_counts(reply, counts)) return row.set("error", "The scan reply had missing or invalid counts.");
  const auto data_dir = text_field(context, "dataDir");
  row.left = side("broken cells", data_dir, std::to_string(counts.broken));
  row.right = side("outdated cells", data_dir, std::to_string(counts.outdated));
  scan_rows(row, reply);
  const bool truncated = truthy(field_or(reply, "truncated", false));
  const auto pending = field_or(reply, "pendingPlugins", json());
  const bool has_pending = pending.is_array() && !pending.empty();
  const bool covered = counts.covered && field_or(reply, "truncated", json()).is_boolean() && pending.is_array();
  std::string detail = std::to_string(counts.broken) + " broken and " + std::to_string(counts.outdated) +
                       " outdated cell(s) found by the scan. Whether the game accepts previs is a separate, unverified "
                       "question.";
  if (has_pending) {
    detail += " The scan reads on-disk plugins only, so it did not see the unsaved edits in " +
              std::to_string(pending.size()) + " plugin(s).";
  }
  if (counts.broken > 0 || counts.outdated > 0) return row.set("fail", detail);
  if (counts.problems == 0 && !truncated && counts.skipped == 0 && !has_pending && covered) {
    return row.set("pass", detail);
  }
  std::string caveats;
  if (counts.problems > 0) caveats += std::to_string(counts.problems) + " previs data problem(s) were reported. ";
  if (!covered) caveats += "The scan reply omitted coverage information. ";
  if (truncated) caveats += "The cell lists were truncated. ";
  if (counts.skipped > 0) {
    caveats += std::to_string(counts.skipped) + " cell(s) were skipped as unsupported and not diagnosed. ";
  }
  row.set("unverified", caveats + detail);
}

void lod_worlds(Row& row, const json& reply, const json& context) {
  if (!reply.is_array()) return row.set("error", "The worlds reply was not a list.");
  if (reply.empty()) return row.set("skip", "The load order has no worldspace the LOD generator can use.");
  row.left = side("worlds", text_field(context, "dataDir"), std::to_string(reply.size()));
  for (const auto& world : reply) {
    row.diff(text_field(world, "name") + " stride " + std::to_string(count_field(world, "stride")));
  }
  row.set("pass", std::to_string(reply.size()) + " world(s) listed.");
}

void lod_plan(Row& row, const json& reply, const json& context) {
  const auto plan = field_or(reply, "plan", json());
  if (!plan.is_array()) return row.set("error", "The plan reply had no tile list.");
  long long rebuild = 0;
  for (const auto& tile : plan) rebuild += truthy(field_or(tile, "rebuild", false)) ? 1 : 0;
  const bool no_ledger = text_field(context, "ledger").empty();
  row.left = side("tiles", text_field(context, "dataDir"), std::to_string(plan.size()));
  row.right = side("to rebuild", no_ledger ? "no ledger given" : "given ledger", std::to_string(rebuild));
  row.set("pass", no_ledger ? "No ledger was given, so every tile counts as needing a rebuild."
                            : "The plan was computed against the given ledger.");
}

void lod_dry_run(Row& row, const json& reply, const json& context) {
  const auto report = field_or(reply, "report", json::object());
  if (!report.is_object() || report.empty()) return row.set("error", "The generate reply had no report.");
  const auto world = text_field(context, "world");
  const auto failed = count_field(report, "failed");
  row.left = side("would write", world, std::to_string(count_field(report, "wouldWrite")));
  row.right = side("would overwrite", world, std::to_string(count_field(report, "wouldOverwrite")));
  row.diff("would delete: " + std::to_string(count_field(report, "wouldDelete")));
  row.diff("unsupported candidates: " + std::to_string(count_field(report, "unsupportedCandidates")));
  row.diff("objects missing meshes: " + std::to_string(count_field(report, "objectMissingMeshes")));
  if (truthy(field_or(report, "cancelled", false))) {
    return row.set("skip", "The run was cancelled before it finished, so the report is partial.");
  }
  if (truthy(field_or(report, "apply", false)) || count_field(report, "written") > 0) {
    return row.set("fail", "The host reported writes during a dry run.");
  }
  if (failed > 0) return row.set("fail", std::to_string(failed) + " tile(s) failed to plan.");
  row.set("pass", "The dry run planned the tiles of " + world + "; nothing was written.");
}

struct TileCounts {
  long long missing, partial, stale, unverified;
  long long textures_missing, textures_stale, textures_unverified, textures_lost;
};

std::string verify_failure(const TileCounts& t, bool has_ledger) {
  auto text = !has_ledger ? std::to_string(t.missing) + " tile(s) missing and " + std::to_string(t.partial) + " partial."
                          : std::to_string(t.missing) + " tile(s) missing, " + std::to_string(t.partial) +
                                " partial and " + std::to_string(t.stale) + " stale against the ledger.";
  if (has_ledger && t.textures_stale > 0) {
    text += " " + std::to_string(t.textures_stale) + " texture map(s) stale against the ledger.";
  }
  if (t.textures_lost > 0) text += " " + std::to_string(t.textures_lost) + " recorded texture map(s) are missing.";
  return text;
}

void lod_verify(Row& row, const json& reply, const json& context) {
  if (!has_field(reply, "missing") || !has_field(reply, "ok")) {
    return row.set("error", "The verify reply had no counts.");
  }
  const bool has_ledger = !text_field(context, "ledger").empty();
  const auto world = text_field(context, "world");
  TileCounts t{count_field(reply, "missing"),         count_field(reply, "partial"),
               count_field(reply, "stale"),           count_field(reply, "unverified"),
               count_field(reply, "texturesMissing"), count_field(reply, "texturesStale"),
               count_field(reply, "texturesUnverified"), 0};
  if (has_ledger) t.textures_lost = std::min(count_field(reply, "texturesMissingRecorded"), t.textures_missing);
  const auto never_generated = t.textures_missing - t.textures_lost;
  row.left = side("ok", world, std::to_string(count_field(reply, "ok")));
  row.right = side("missing or partial", world, std::to_string(t.missing + t.partial));
  row.diff("stale: " + std::to_string(t.stale));
  row.diff("unverified: " + std::to_string(t.unverified));
  row.diff("texture maps missing: " + std::to_string(t.textures_missing) + " (recorded in ledger: " +
           std::to_string(t.textures_lost) + "), stale: " + std::to_string(t.textures_stale) +
           ", unverified: " + std::to_string(t.textures_unverified));
  if (t.missing > 0 || t.partial > 0 || (has_ledger && (t.stale > 0 || t.textures_stale > 0)) || t.textures_lost > 0) {
    return row.set("fail", verify_failure(t, has_ledger));
  }
  if (t.unverified > 0 || t.textures_unverified > 0 || never_generated > 0 || t.textures_stale > 0 ||
      (!has_ledger && t.stale > 0)) {
    return row.set("unverified",
                   !has_ledger ? "No ledger was given, so every tile reads as stale and nothing can be called verified."
                               : std::to_string(t.unverified) + " tile(s) and " +
                                     std::to_string(t.textures_unverified + never_generated) +
                                     " texture map(s) could not be verified; " + std::to_string(never_generated) +
                                     " map(s) were never generated.");
  }
  row.set("pass", "Every tile of " + world + " is present and matches the ledger.");
}

void plugin_tables(Row& row, const json& reply, const json& context) {
  const auto tables = field_or(reply, "tables", json());
  if (!tables.is_array()) return row.set("error", "The reply had no list of tables.");
  std::set<std::string> kinds;
  long long pending = 0;
  for (const auto& table : tables) {
    auto kind = text_field(table, "kind");
    std::transform(kind.begin(), kind.end(), kind.begin(),
                   [](char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; });
    kinds.insert(kind);
    if (truthy(field_or(table, "pending", false))) ++pending;
    row.diff(text_field(table, "kind") + " " + std::to_string(count_field(table, "count")) + " string(s) from " +
             text_field(table, "source") + ": " + text_field(table, "path"));
  }
  const auto plugin = text_field(context, "plugin");
  const auto skipped = count_field(reply, "skippedArchives");
  row.left = side("tables found", plugin, std::to_string(tables.size()));
  row.right = side("pending staged edits", plugin, std::to_string(pending));
  if (tables.empty()) {
    return row.set("unverified",
                   "No string table was found for the language en. The reply does not say whether the plugin is "
                   "localized, so a plain plugin and a localized plugin with missing tables look the same.");
  }
  if (tables.size() != 3 || kinds.size() != 3) {
    return row.set("unverified", std::to_string(tables.size()) +
                                     " table(s) were found; a localized plugin is expected to have three kinds.");
  }
  if (skipped > 0) {
    return row.set("unverified",
                   std::to_string(skipped) + " archive(s) could not be read, so the list may be incomplete.");
  }
  if (pending > 0) {
    return row.set("unverified", std::to_string(pending) + " table(s) show staged edits that are not saved to disk.");
  }
  row.set("pass", "All three string tables were found for the language en.");
}

struct Verdict {
  std::string_view tool;
  void (*judge)(Row&, const json&, const json&);
};

constexpr Verdict k_verdicts[] = {
    {"env.assetPrecedence", asset_precedence}, {"plugin.checkErrors", check_errors},
    {"nif.verify", nif_verify},                {"previs.scan", previs_scan},
    {"lod.worlds", lod_worlds},                {"lod.plan", lod_plan},
    {"lod.dryRunGenerate", lod_dry_run},       {"lod.verifyWorld", lod_verify},
    {"strings.pluginTables", plugin_tables},
};

}  // namespace

radicle_editor_reports::Reply debug_tool_verdict(const radicle_editor_reports::Call& call) {
  const auto tool = call.text(0);
  const auto& context = call.arg(2);
  for (const auto& verdict : k_verdicts) {
    if (verdict.tool != tool) continue;
    Row row = begin_row(tool, context);
    if (has_field(context, "error")) {
      from_error(row, context["error"]);
    } else {
      verdict.judge(row, call.arg(1), context);
    }
    return row.to_json();
  }
  return radicle_editor_reports::refuse("UnknownTool", "no debug tool verdict is named " + tool);
}

}  // namespace radicle_debug_tools
