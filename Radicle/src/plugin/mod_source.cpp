#include "mod_project_internal.hpp"
#include "yaml_document.hpp"

#include "fo4/io/atomic_write.hpp"
#include "fo4/io/file_io.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/policy/official.hpp"

#include <map>
#include <span>
#include <stdexcept>

namespace fo4::mod {
namespace {

using namespace detail;
namespace fs = std::filesystem;

void require_mod_plugin(const std::string& plugin) {
  require_plugin_name(plugin);
  if (policy::is_official_plugin_name(plugin)) {
    throw std::invalid_argument("an official plugin cannot be changed by a mod: " + plugin);
  }
}

std::map<std::string, std::string> yaml_files(const fs::path& dir) {
  std::map<std::string, std::string> files;
  for (const auto& relative : list_files(dir)) {
    if (lower_extension(relative) != ".yaml") continue;
    const auto bytes = io::read_file_bytes(dir / safe_relative(relative));
    files.emplace(relative, std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
  }
  return files;
}

}  // namespace

Plugin read_mod_source(const ModProjectRequest& request) {
  const auto project = load_project(request.root);
  require_mod_plugin(request.plugin);
  const auto dir = project.root / "source" / io::from_utf8(request.plugin + ".fo4yaml");
  if (!fs::exists(dir)) return make_empty_plugin(request.plugin);
  auto plugin = import_plugin_text(dir);
  if (text::fold(plugin.key.filename()) != text::fold(request.plugin)) {
    throw std::invalid_argument("source folder for " + request.plugin + " holds " + std::string(plugin.key.filename()));
  }
  return plugin;
}

ModProjectReport write_mod_source(const ModProjectRequest& request, const Plugin& plugin) {
  const auto project = load_project(request.root);
  const auto name = std::string(plugin.key.filename());
  require_mod_plugin(name);
  text_export::require_lossless_write(plugin);
  auto report = report_for(project, request);
  report.sources.push_back(name);
  const auto parent = project.root / "source";
  const auto dir = text_export_target(plugin, parent, TextFormat::yaml);
  const auto folder = io::generic_utf8(dir.lexically_relative(project.root));
  if (request.dry_run) {
    report.actions.push_back({"write", folder, {}});
    return report;
  }

  const auto before = yaml_files(dir);
  fs::create_directories(parent);
  TextExportOptions options;
  options.format = TextFormat::yaml;
  static_cast<void>(export_plugin_text(plugin, parent, options));
  const auto after = yaml_files(dir);
  for (const auto& [relative, text] : after) {
    const auto old = before.find(relative);
    if (old == before.end()) {
      report.actions.push_back({"write", folder + "/" + relative, "new"});
    } else if (yaml::parse_yaml_document(old->second) != yaml::parse_yaml_document(text)) {
      report.actions.push_back({"write", folder + "/" + relative, "changed"});
    } else if (old->second != text) {
      // Invariant: a file whose data did not change keeps the user's comments and layout.
      io::write_file_atomic(dir / safe_relative(relative), std::as_bytes(std::span(old->second)));
    }
  }
  for (const auto& entry : before) {
    if (!after.contains(entry.first)) report.actions.push_back({"remove", folder + "/" + entry.first, {}});
  }
  return report;
}

}  // namespace fo4::mod
