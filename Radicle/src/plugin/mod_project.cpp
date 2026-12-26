#include "mod_project_internal.hpp"

#include "fo4/archive/ba2_mod_export.hpp"
#include "fo4/io/file_io.hpp"
#include "fo4/io/sha256.hpp"
#include "fo4/plugin/record_ids.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/policy/official.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <stdexcept>
#include <system_error>

namespace fo4::mod {
namespace detail {

void require_plugin_name(const std::string& name) {
  const auto extension = lower_extension(name);
  if (!text_export::is_safe_name(name) || (extension != ".esp" && extension != ".esm" && extension != ".esl")) {
    throw std::invalid_argument("not a plugin file name ending in .esp, .esm or .esl: " + name);
  }
  text_export::require_windows1252(name, "plugin filename");
}

std::string lower_extension(const std::string& relative) {
  return text::fold(io::utf8(io::from_utf8(relative).extension()));
}

std::filesystem::path safe_relative(const std::string& relative) {
  std::filesystem::path path;
  for (const auto& part : text_export::split_relative_parts(relative)) {
    if (!text_export::is_safe_name(part)) {
      throw std::invalid_argument("unusable file name in a mod path: " + relative);
    }
    path /= io::from_utf8(part);
  }
  return path;
}

void require_plain_path(const std::filesystem::path& base, const std::filesystem::path& relative) {
  auto current = base;
  for (const auto& part : relative) {
    current /= part;
    if (!std::filesystem::exists(std::filesystem::symlink_status(current))) return;
    if (text_export::is_link_or_reparse_point(current)) {
      throw std::invalid_argument("path crosses a link or reparse point: " + io::utf8(current));
    }
  }
}

Json read_manifest(const std::filesystem::path& path, std::string_view format) {
  auto document = text_export::parse_document(text_export::read_file_text(path), path);
  if (!document.is_object() || text_export::string_field(document, "format") != format) {
    throw std::invalid_argument(io::utf8(path) + " is not a " + std::string(format) + " file");
  }
  return document;
}

void write_manifest(const std::filesystem::path& path, const Json& document) {
  std::filesystem::create_directories(path.parent_path());
  const auto text = document.dump(2) + "\n";
  if (!io::write_file_checked(path, std::as_bytes(std::span(text.data(), text.size())), true)) {
    throw std::runtime_error("cannot write " + io::utf8(path));
  }
}

std::vector<std::string> list_files(const std::filesystem::path& dir) {
  std::vector<std::string> files;
  if (!std::filesystem::exists(dir)) return files;
  if (text_export::is_link_or_reparse_point(dir)) {
    throw std::invalid_argument("folder is a link or reparse point: " + io::utf8(dir));
  }
  for (const auto& entry : std::filesystem::recursive_directory_iterator(dir)) {
    if (text_export::is_link_or_reparse_point(entry.path())) {
      throw std::invalid_argument("folder holds a link or reparse point: " + io::utf8(entry.path()));
    }
    if (entry.is_regular_file()) files.push_back(io::generic_utf8(entry.path().lexically_relative(dir)));
  }
  std::sort(files.begin(), files.end());
  return files;
}

void remove_empty_directories(const std::filesystem::path& dir) {
  std::error_code ec;
  if (!std::filesystem::is_directory(dir, ec) || text_export::is_link_or_reparse_point(dir))
    return;
  std::vector<std::filesystem::path> folders;
  for (auto it = std::filesystem::recursive_directory_iterator(dir, ec);
       !ec && it != std::filesystem::recursive_directory_iterator(); it.increment(ec)) {
    if (text_export::is_link_or_reparse_point(it->path())) {
      it.disable_recursion_pending();
      continue;
    }
    std::error_code entry_ec;
    if (it->is_directory(entry_ec))
      folders.push_back(it->path());
  }
  for (auto folder = folders.rbegin(); folder != folders.rend(); ++folder) {
    if (std::filesystem::is_empty(*folder, ec))
      std::filesystem::remove(*folder, ec);
  }
}

std::string file_sha256(const std::filesystem::path& path) { return io::sha256_hex(io::read_file_bytes(path)); }

Project load_project(const std::filesystem::path& root) {
  if (root.empty()) throw std::invalid_argument("a mod folder is required");
  const auto manifest = root / std::string(k_project_file);
  if (!std::filesystem::is_regular_file(manifest)) {
    throw std::invalid_argument("not a mod folder (no fo4mod.json): " + io::utf8(root));
  }
  const auto document = read_manifest(manifest, k_project_format);
  Project project;
  project.root = std::filesystem::absolute(root).lexically_normal();
  project.name = text_export::string_field(document, "name");
  project.plugin = text_export::string_field(document, "plugin");
  require_plugin_name(project.plugin);
  if (document.contains("loose")) project.loose = text_export::bool_field(document, "loose");
  return project;
}

ModProjectReport report_for(const Project& project, const ModProjectRequest& request) {
  ModProjectReport report;
  report.name = project.name;
  report.plugin = project.plugin;
  report.dry_run = request.dry_run;
  return report;
}

std::vector<std::string> read_package(const Project& project) {
  std::vector<std::string> files;
  if (!std::filesystem::exists(package_manifest(project))) return files;
  const auto document = read_manifest(package_manifest(project), k_package_format);
  for (const auto& entry : text_export::array_field(document, "files")) {
    if (!entry.is_string()) throw std::invalid_argument("package.json holds a file entry that is not a string");
    files.push_back(entry.get<std::string>());
    static_cast<void>(safe_relative(files.back()));
  }
  return files;
}

}  // namespace detail

namespace {

using namespace detail;

struct Source {
  std::string plugin;
  std::filesystem::path dir;
};

std::vector<Source> list_sources(const Project& project) {
  std::vector<Source> sources;
  std::set<std::string> seen;
  const auto folder = project.root / "source";
  if (!std::filesystem::is_directory(folder)) return sources;
  for (const auto& entry : std::filesystem::directory_iterator(folder)) {
    const auto name = io::utf8(entry.path().filename());
    const auto extension = lower_extension(name);
    if (!entry.is_directory() || name.starts_with(".") || extension != ".fo4yaml") continue;
    Source source{name.substr(0, name.size() - extension.size()), entry.path()};
    if (!seen.insert(text::fold(source.plugin)).second) {
      throw std::invalid_argument("two source folders build " + source.plugin);
    }
    sources.push_back(std::move(source));
  }
  const auto main_plugin = text::fold(project.plugin);
  std::sort(sources.begin(), sources.end(), [&](const Source& a, const Source& b) {
    const bool a_main = text::fold(a.plugin) == main_plugin;
    const bool b_main = text::fold(b.plugin) == main_plugin;
    return a_main != b_main ? a_main : text::fold(a.plugin) < text::fold(b.plugin);
  });
  return sources;
}

std::vector<std::string> list_scripts(const Project& project) {
  auto files = list_files(project.root / "scripts");
  std::erase_if(files, [](const std::string& file) { return lower_extension(file) != ".psc"; });
  return files;
}

std::filesystem::path built_plugin(const Project& project, const std::string& plugin) {
  return project.root / "build" / "plugins" / io::from_utf8(plugin);
}

std::filesystem::path compiled_dir(const Project& project) { return project.root / "build" / "compiled" / "Scripts"; }

void add_text_file(ModProjectReport& report, const ModProjectRequest& request, const std::filesystem::path& path,
                   const std::string& text) {
  if (std::filesystem::exists(path)) {
    report.notes.push_back(io::utf8(path.filename()) + " exists and is left as it is");
    return;
  }
  report.actions.push_back({"write", io::utf8(path.filename()), {}});
  if (request.dry_run) return;
  if (!io::write_file_checked(path, std::as_bytes(std::span(text.data(), text.size())), false)) {
    throw std::runtime_error("cannot write " + io::utf8(path));
  }
}

void remove_package(const Project& project) {
  const auto dir = package_dir(project);
  const auto folder = dir.lexically_relative(project.root);
  require_plain_path(project.root, folder);
  for (const auto& relative : read_package(project)) {
    require_plain_path(project.root, folder / safe_relative(relative));
    const auto file = dir / safe_relative(relative);
    if (std::filesystem::is_regular_file(std::filesystem::symlink_status(file))) std::filesystem::remove(file);
  }
  remove_empty_directories(dir);
  std::filesystem::remove(package_manifest(project));
}

}

ModProjectReport create_mod_project(const ModProjectRequest& request) {
  if (request.root.empty()) throw std::invalid_argument("a mod folder is required");
  require_plugin_name(request.plugin);
  if (policy::is_official_plugin_name(request.plugin)) {
    throw std::invalid_argument("an official plugin name cannot be used for a mod: " + request.plugin);
  }
  Project project;
  project.root = std::filesystem::absolute(request.root).lexically_normal();
  project.plugin = request.plugin;
  project.name = request.name.empty() ? io::utf8(io::from_utf8(request.plugin).stem()) : request.name;
  project.loose = request.loose;
  const auto manifest = project.root / std::string(k_project_file);
  const auto source = project.root / "source" / io::from_utf8(project.plugin + ".fo4yaml");
  if (std::filesystem::exists(manifest)) {
    throw std::invalid_argument("this folder is already a mod project: " + io::utf8(project.root));
  }
  if (std::filesystem::exists(source)) throw std::invalid_argument("source folder already exists: " + io::utf8(source));

  auto plugin = make_empty_plugin(project.plugin);
  std::vector<PluginKey> masters;
  for (const auto& master : request.masters) {
    require_plugin_name(master);
    masters.push_back(PluginKey::from_filename(master));
  }
  if (!masters.empty()) plugin = remap_plugin_masters(std::move(plugin), std::move(masters));

  auto report = report_for(project, request);
  report.sources.push_back(project.plugin);
  report.actions.push_back({"write", std::string(k_project_file), {}});
  report.actions.push_back({"write", io::generic_utf8(source.lexically_relative(project.root)), "empty plugin"});
  report.actions.push_back({"mkdir", "data", "loose assets to pack"});
  report.actions.push_back({"mkdir", "scripts", "Papyrus sources"});
  if (!request.dry_run) {
    std::filesystem::create_directories(project.root / "source");
    std::filesystem::create_directories(project.root / "data");
    std::filesystem::create_directories(project.root / "scripts");
    TextExportOptions options;
    options.format = TextFormat::yaml;
    static_cast<void>(export_plugin_text(plugin, project.root / "source", options));
    Json document = Json::object();
    document["format"] = std::string(k_project_format);
    document["name"] = project.name;
    document["plugin"] = project.plugin;
    document["loose"] = project.loose;
    write_manifest(manifest, document);
  }
  add_text_file(report, request, project.root / ".gitignore", "build/\ndeploy.json\ndeploy-backup/\n");
  add_text_file(report, request, project.root / ".gitattributes", "*.yaml text eol=lf\n");
  return report;
}

ModProjectReport describe_mod_project(const ModProjectRequest& request) {
  const auto project = load_project(request.root);
  auto report = report_for(project, request);
  for (const auto& source : list_sources(project)) {
    report.sources.push_back(source.plugin);
    if (std::filesystem::is_regular_file(built_plugin(project, source.plugin))) {
      report.actions.push_back({"built", "build/plugins/" + source.plugin, {}});
    }
  }
  report.scripts = list_scripts(project);
  for (const auto& file : read_package(project))
    report.actions.push_back({"packaged", file, {}});
  try {
    const auto assets = list_files(project.root / "data").size();
    report.notes.push_back(std::to_string(assets) + " asset file(s) in data");
  } catch (const std::exception& error) {
    report.notes.push_back(std::string("cannot count asset files in data: ") + error.what());
  }
  if (std::filesystem::exists(deploy_manifest(project))) {
    const auto deployment = read_manifest(deploy_manifest(project), k_deploy_format);
    report.deployed_to = text_export::string_field(deployment, "target");
    if (deployment.contains("pluginList")) {
      report.plugins_list = text_export::string_field(deployment.at("pluginList"), "path");
    }
  }
  return report;
}

ModProjectReport build_mod_project(const ModProjectRequest& request) {
  const auto project = load_project(request.root);
  auto report = report_for(project, request);
  std::vector<std::pair<std::filesystem::path, Plugin>> built;
  for (const auto& source : list_sources(project)) {
    if (!request.plugin.empty() && text::fold(source.plugin) != text::fold(request.plugin)) continue;
    require_plugin_name(source.plugin);
    if (policy::is_official_plugin_name(source.plugin)) {
      throw std::invalid_argument("an official plugin cannot be built from a mod: " + source.plugin);
    }
    auto plugin = import_plugin_text(source.dir);
    if (text::fold(plugin.key.filename()) != text::fold(source.plugin)) {
      throw std::invalid_argument("source folder for " + source.plugin + " holds " +
                                  std::string(plugin.key.filename()));
    }
    const auto problems = find_record_id_problems(plugin);
    if (!problems.empty()) {
      throw std::invalid_argument(source.plugin + ": " + problems.front().message + " (" +
                                  std::to_string(problems.size()) + " FormID problem(s))");
    }
    report.sources.push_back(source.plugin);
    report.actions.push_back({"build", "build/plugins/" + source.plugin,
                              io::generic_utf8(source.dir.lexically_relative(project.root))});
    built.emplace_back(built_plugin(project, source.plugin), std::move(plugin));
  }
  if (built.empty()) {
    throw std::invalid_argument(request.plugin.empty() ? "the mod has no plugin source folder"
                                                       : "no source folder builds " + request.plugin);
  }
  if (request.dry_run) return report;
  std::filesystem::create_directories(project.root / "build" / "plugins");
  for (const auto& [path, plugin] : built) {
    if (!io::write_file_checked(path, write_plugin(plugin, path), true)) {
      throw std::runtime_error("cannot write " + io::utf8(path));
    }
  }
  return report;
}

ModProjectReport prepare_mod_scripts(const ModProjectRequest& request) {
  const auto project = load_project(request.root);
  auto report = report_for(project, request);
  const auto output = compiled_dir(project);
  report.scripts = list_scripts(project);
  report.script_source_dir = io::utf8(project.root / "scripts");
  report.script_output_dir = io::utf8(output);
  for (const auto& script : report.scripts) {
    auto compiled = io::from_utf8(script);
    compiled.replace_extension(".pex");
    report.actions.push_back({"compile", "scripts/" + script,
                              "build/compiled/Scripts/" + io::generic_utf8(compiled)});
  }
  if (report.scripts.empty()) report.notes.push_back("no .psc files in scripts");
  if (request.dry_run) return report;
  for (const auto& file : list_files(output)) {
    if (lower_extension(file) == ".pex") std::filesystem::remove(output / io::from_utf8(file));
  }
  if (!report.scripts.empty()) std::filesystem::create_directories(output);
  return report;
}

ModProjectReport pack_mod_project(const ModProjectRequest& request) {
  const auto project = load_project(request.root);
  auto report = report_for(project, request);

  archive::ModExportRequest pack;
  pack.mod_name = io::utf8(io::from_utf8(project.plugin).stem());
  pack.loose = request.loose || project.loose;
  pack.overwrite = request.dry_run;
  pack.output_dir = package_dir(project);
  for (const auto& source : list_sources(project)) {
    const auto path = built_plugin(project, source.plugin);
    if (!std::filesystem::is_regular_file(path)) {
      throw std::invalid_argument(source.plugin + " is not built; run build first");
    }
    report.sources.push_back(source.plugin);
    pack.plugins.push_back({source.plugin, path});
  }

  std::map<std::string, archive::ModExportAsset> assets;
  const auto data = project.root / "data";
  for (const auto& file : list_files(data)) {
    const auto extension = lower_extension(file);
    if (extension == ".esp" || extension == ".esm" || extension == ".esl" || extension == ".ba2") {
      report.notes.push_back("data/" + file + " is not packed: plugins and archives are built, not copied");
      continue;
    }
    assets[text::fold(file)] = {data / io::from_utf8(file), file};
  }
  const auto compiled = compiled_dir(project);
  for (const auto& file : list_files(compiled)) {
    if (lower_extension(file) != ".pex") continue;
    assets[text::fold("Scripts/" + file)] = {compiled / io::from_utf8(file), "Scripts/" + file};
  }
  for (const auto& script : list_scripts(project)) {
    auto expected = io::from_utf8(script);
    expected.replace_extension(".pex");
    if (!assets.contains(text::fold("Scripts/" + io::generic_utf8(expected)))) {
      report.notes.push_back("scripts/" + script + " has no compiled .pex");
    }
  }
  for (auto& [key, asset] : assets) pack.assets.push_back(std::move(asset));

  if (request.dry_run) {
    const auto plan = archive::plan_mod_export(pack);
    if (!plan) throw std::invalid_argument(plan.error().code + ": " + plan.error().message);
    for (const auto& copy : plan->copies) {
      report.actions.push_back({"copy", io::generic_utf8(copy.dest.lexically_relative(plan->output_dir)), copy.kind});
    }
    for (const auto& planned : plan->archives) {
      report.actions.push_back({"archive", io::utf8(planned.path.filename()),
                                std::to_string(planned.files.size()) + " file(s)"});
    }
    return report;
  }

  auto check = pack;
  check.overwrite = true;
  if (const auto plan = archive::plan_mod_export(check); !plan) {
    throw std::invalid_argument(plan.error().code + ": " + plan.error().message);
  }
  remove_package(project);
  const auto result = archive::run_mod_export(pack);
  if (!result)
    throw std::runtime_error(result.error().code + ": " + result.error().message);
  Json files = Json::array();
  for (const auto& written : result->written) {
    const auto relative = io::generic_utf8(std::filesystem::relative(written.path, pack.output_dir));
    static_cast<void>(safe_relative(relative));
    files.push_back(relative);
    report.actions.push_back({written.kind, relative, std::to_string(written.bytes) + " bytes"});
  }
  Json document = Json::object();
  document["format"] = std::string(k_package_format);
  document["files"] = std::move(files);
  write_manifest(package_manifest(project), document);
  return report;
}

}  // namespace fo4::mod
