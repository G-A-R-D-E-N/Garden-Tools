#include "fo4/checks/source_validate.hpp"

#include "fo4/io/path_text.hpp"
#include "fo4/plugin/record_ids.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"

#include <deque>
#include <set>
#include <system_error>

namespace fo4::checks {
namespace {

struct MasterSet {
  std::deque<Plugin> loaded;
  std::vector<const Plugin*> order;
  std::set<PluginKey> seen;
  std::vector<std::string> missing;
};

void load_masters(MasterSet& set, const Plugin& plugin, std::span<const std::filesystem::path> master_dirs) {
  for (const auto& master : plugin.header.masters) {
    if (!set.seen.insert(master.key).second) continue;
    const auto name = io::from_utf8(master.key.filename());
    bool found = false;
    for (const auto& dir : master_dirs) {
      std::error_code ec;
      if (dir.empty() || !std::filesystem::is_regular_file(dir / name, ec)) continue;
      set.loaded.push_back(read_plugin_file(dir / name));
      const Plugin& loaded = set.loaded.back();
      load_masters(set, loaded, master_dirs);
      set.order.push_back(&loaded);
      found = true;
      break;
    }
    if (!found) set.missing.emplace_back(master.key.filename());
  }
}

}

std::vector<CheckFinding> check_record_ids(const Plugin& plugin) {
  std::vector<CheckFinding> findings;
  for (auto& problem : find_record_id_problems(plugin)) {
    CheckFinding finding;
    finding.code = problem.duplicate ? CheckCode::duplicate_form_id : CheckCode::invalid_master_index;
    finding.severity = CheckSeverity::error;
    finding.plugin = plugin.key;
    finding.record = problem.record->form_key;
    finding.message = std::move(problem.message);
    findings.push_back(std::move(finding));
  }
  return findings;
}

SourceValidationReport validate_plugin_source(const Plugin& plugin,
                                              std::span<const std::filesystem::path> master_dirs,
                                              std::size_t limit) {
  SourceValidationReport report;
  report.plugin = std::string(plugin.key.filename());
  visit_records(plugin, [&](const Record& record) {
    if (&record != &plugin.tes4) ++report.records;
  });

  MasterSet masters;
  masters.seen.insert(plugin.key);
  load_masters(masters, plugin, master_dirs);
  masters.order.push_back(&plugin);

  CheckOptions options;
  options.plugins.push_back(plugin.key);
  options.limit = limit;
  options.suppress_unloaded_master_links = true;

  report.findings = check_record_ids(plugin);
  std::set<FormKey> duplicated;
  for (const auto& finding : report.findings) {
    if (finding.code == CheckCode::duplicate_form_id) duplicated.insert(finding.record);
  }
  for (auto& finding : check_load_order(masters.order, options)) {
    if (finding.code == CheckCode::duplicate_form_id && duplicated.contains(finding.record)) continue;
    report.findings.push_back(std::move(finding));
  }
  if (limit != 0 && report.findings.size() > limit) {
    report.findings.erase(report.findings.begin() + static_cast<std::ptrdiff_t>(limit), report.findings.end());
  }
  report.missing_masters = std::move(masters.missing);
  return report;
}

}
