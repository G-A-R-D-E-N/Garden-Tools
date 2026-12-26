#include "mod_project_internal.hpp"

#include "fo4/io/atomic_write.hpp"
#include "fo4/io/file_io.hpp"
#include "fo4/loadorder/load_order_files.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/policy/official.hpp"

#include <algorithm>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <system_error>

namespace fo4::mod {
namespace {

using namespace detail;
namespace fs = std::filesystem;

constexpr std::string_view k_backup_folder = "deploy-backup";

struct DeployedFile {
  std::string path;
  std::string sha256;
  bool replaced{false};
};

struct Deployment {
  fs::path project_root;
  fs::path target;
  std::string backup;
  bool created_target{false};
  std::vector<DeployedFile> files;
  std::vector<std::string> dirs;
  fs::path plugin_list;
  loadorder::PluginListChange listed;
};

bool is_plugin_list(const fs::path& path) {
  return path.is_absolute() && text::fold(io::utf8(path.filename())) == "plugins.txt";
}

std::string read_list(const fs::path& path) {
  const auto bytes = io::read_file_bytes(path);
  return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

void write_list(const fs::path& path, const std::string& text) {
  io::write_file_atomic(path, std::as_bytes(std::span(text)));
}

std::vector<std::string> packaged_plugins(const Project& project, const std::vector<std::string>& packaged) {
  std::vector<std::pair<std::string, std::vector<PluginKey>>> pending;
  for (const auto& path : packaged) {
    const auto extension = lower_extension(path);
    if (path.find_first_of("/\\") != std::string::npos ||
        (extension != ".esp" && extension != ".esm" && extension != ".esl")) {
      continue;
    }
    std::vector<PluginKey> masters;
    for (const auto& master : read_plugin_file(package_dir(project) / safe_relative(path)).header.masters) {
      masters.push_back(master.key);
    }
    pending.emplace_back(path, std::move(masters));
  }
  std::vector<std::string> ordered;
  while (!pending.empty()) {
    auto next = std::ranges::find_if(pending, [&](const auto& entry) {
      return std::ranges::none_of(entry.second, [&](const PluginKey& master) {
        return std::ranges::any_of(pending, [&](const auto& other) {
          return PluginKey::from_filename(other.first) == master;
        });
      });
    });
    if (next == pending.end()) next = pending.begin();
    ordered.push_back(next->first);
    pending.erase(next);
  }
  return ordered;
}

void revert_plugin_list(const Deployment& deployment, bool dry_run, ModProjectReport& report) {
  const auto& listed = deployment.listed;
  if (listed.added.empty() && listed.activated.empty()) return;
  if (!fs::is_regular_file(deployment.plugin_list)) {
    report.notes.push_back(io::utf8(deployment.plugin_list) + " is gone, so there was nothing to revert in it");
    return;
  }
  for (const auto& name : listed.added) report.actions.push_back({"disable", name, "removed from plugins.txt"});
  for (const auto& name : listed.activated) report.actions.push_back({"disable", name, "unchecked in plugins.txt"});
  if (dry_run) return;
  const auto before = read_list(deployment.plugin_list);
  auto after = before;
  loadorder::revert_plugins(after, listed);
  if (after != before) write_list(deployment.plugin_list, after);
}

bool is_protected_name(const fs::path& path) {
  const auto name = io::utf8(path.filename());
  return policy::is_official_plugin_name(name) || policy::is_official_archive_name(name);
}

Deployment read_deployment(const Project& project) {
  const auto document = read_manifest(deploy_manifest(project), k_deploy_format);
  Deployment deployment;
  deployment.project_root = io::from_utf8(text_export::string_field(document, "projectRoot"));
  deployment.target = io::from_utf8(text_export::string_field(document, "target"));
  deployment.backup = text_export::string_field(document, "backup");
  const auto backup = safe_relative(deployment.backup);
  if (!deployment.target.is_absolute() || *backup.begin() != fs::path(k_backup_folder)) {
    throw std::invalid_argument("deploy.json names an unusable target or backup folder");
  }
  deployment.created_target = text_export::bool_field(document, "createdTarget");
  for (const auto& entry : text_export::array_field(document, "files")) {
    deployment.files.push_back({text_export::string_field(entry, "path"), text_export::string_field(entry, "sha256"),
                                text_export::bool_field(entry, "replaced")});
    static_cast<void>(safe_relative(deployment.files.back().path));
  }
  for (const auto& entry : text_export::array_field(document, "dirs")) {
    if (!entry.is_string()) throw std::invalid_argument("deploy.json holds a folder entry that is not a string");
    deployment.dirs.push_back(entry.get<std::string>());
    static_cast<void>(safe_relative(deployment.dirs.back()));
  }
  if (document.contains("pluginList")) {
    const auto& list = document.at("pluginList");
    deployment.plugin_list = io::from_utf8(text_export::string_field(list, "path"));
    deployment.listed.added = list.at("added").get<std::vector<std::string>>();
    deployment.listed.activated = list.at("activated").get<std::vector<std::string>>();
    if (!is_plugin_list(deployment.plugin_list)) {
      throw std::invalid_argument("deploy.json names a plugin list that is not plugins.txt");
    }
  }
  return deployment;
}

void write_deployment(const Project& project, const Deployment& deployment) {
  Json files = Json::array();
  for (const auto& file : deployment.files) {
    files.push_back({{"path", file.path}, {"sha256", file.sha256}, {"replaced", file.replaced}});
  }
  Json document = Json::object();
  document["format"] = std::string(k_deploy_format);
  document["projectRoot"] = io::utf8(deployment.project_root);
  document["target"] = io::utf8(deployment.target);
  document["backup"] = deployment.backup;
  document["createdTarget"] = deployment.created_target;
  document["files"] = std::move(files);
  document["dirs"] = deployment.dirs;
  if (!deployment.plugin_list.empty()) {
    document["pluginList"] = {{"path", io::utf8(deployment.plugin_list)},
                              {"added", deployment.listed.added},
                              {"activated", deployment.listed.activated}};
  }
  write_manifest(deploy_manifest(project), document);
}

void copy_over(const fs::path& source, const fs::path& dest, bool overwrite) {
  fs::create_directories(dest.parent_path());
  if (!io::copy_file_atomic(source, dest, overwrite)) {
    throw std::runtime_error("cannot copy " + io::utf8(source) + " to " + io::utf8(dest));
  }
}

void remove_deployment(const Project& project, const Deployment& deployment, bool dry_run, ModProjectReport& report) {
  const auto backup_folder = safe_relative(deployment.backup);
  require_plain_path(project.root, backup_folder);
  const auto backups = project.root / backup_folder;
  std::vector<fs::path> restored;
  revert_plugin_list(deployment, dry_run, report);
  for (const auto& file : deployment.files) {
    const auto relative = safe_relative(file.path);
    const auto dest = deployment.target / relative;
    if (is_protected_name(dest)) {
      report.notes.push_back(file.path + " is an official game file and is left alone");
      continue;
    }
    require_plain_path(deployment.target, relative);
    require_plain_path(project.root, backup_folder / relative);
    const auto backup = backups / relative;
    const bool have_backup = file.replaced && fs::is_regular_file(backup);
    const bool present = fs::is_regular_file(dest);
    if (file.replaced && !have_backup) {
      report.notes.push_back("the backup of " + file.path + " is missing, so it cannot be restored");
    }
    if (present && file_sha256(dest) != file.sha256) {
      if (have_backup && file_sha256(backup) == file_sha256(dest)) {
        restored.push_back(backup);
        continue;
      }
      report.actions.push_back({"keep", file.path, "changed since it was deployed"});
      if (have_backup) report.notes.push_back("the file it replaced is kept at " + io::utf8(backup));
      continue;
    }
    if (have_backup) {
      report.actions.push_back({"restore", file.path, "puts back the file it replaced"});
      if (!dry_run) copy_over(backup, dest, true);
      restored.push_back(backup);
    } else if (present) {
      report.actions.push_back({"remove", file.path, {}});
      if (!dry_run) fs::remove(dest);
    }
  }
  if (dry_run) return;
  std::error_code ec;
  for (auto dir = deployment.dirs.rbegin(); dir != deployment.dirs.rend(); ++dir) {
    const auto path = deployment.target / safe_relative(*dir);
    if (fs::is_directory(path, ec) && fs::is_empty(path, ec)) fs::remove(path, ec);
  }
  if (deployment.created_target && fs::is_directory(deployment.target, ec) && fs::is_empty(deployment.target, ec)) {
    fs::remove(deployment.target, ec);
  }
  fs::remove(deploy_manifest(project));
  // Invariant: backups outlive deploy.json, so an interrupted undeploy restores them again when it is rerun.
  for (const auto& backup : restored) fs::remove(backup, ec);
  const auto backup_root = project.root / std::string(k_backup_folder);
  remove_empty_directories(backup_root);
  if (fs::is_directory(backup_root, ec) && fs::is_empty(backup_root, ec)) fs::remove(backup_root, ec);
}

std::string unused_backup_folder(const Project& project) {
  for (std::size_t index = 1; index < 10000; ++index) {
    auto relative = std::string(k_backup_folder) + "/" + std::to_string(index);
    if (!fs::exists(project.root / safe_relative(relative))) return relative;
  }
  throw std::runtime_error("cannot allocate a deploy backup folder");
}

bool lies_inside(const fs::path& path, const fs::path& root) {
  const auto relative = fs::weakly_canonical(path).lexically_relative(fs::weakly_canonical(root));
  return !relative.empty() && *relative.begin() != fs::path("..");
}

std::string deleted_original(const Project& project, const Deployment& deployment) {
  const auto backups = project.root / safe_relative(deployment.backup);
  for (const auto& file : deployment.files) {
    const auto relative = safe_relative(file.path);
    if (file.replaced && !fs::exists(deployment.target / relative) && fs::is_regular_file(backups / relative)) {
      return file.path;
    }
  }
  return {};
}

// Invariant: deploy.json may come from a shared folder, so one written for another mod folder, or one that would
// write where no file exists, needs overwrite.
void require_confirmed_restore(const Project& project, const Deployment& deployment, const ModProjectRequest& request,
                               ModProjectReport& report) {
  if (request.overwrite) return;
  std::error_code ec;
  std::string reason;
  if (!deployment.project_root.is_absolute() || !fs::equivalent(deployment.project_root, project.root, ec)) {
    reason = "deploy.json was written for another mod folder; run with overwrite to act on it";
  } else if (const auto path = deleted_original(project, deployment); !path.empty()) {
    reason = path + " was deleted from the target; run with overwrite to put the replaced original back";
  } else {
    return;
  }
  if (!request.dry_run) throw std::invalid_argument(reason);
  report.notes.push_back(reason);
}

void add_missing_dirs(Deployment& deployment, std::set<std::string>& seen, const fs::path& relative) {
  fs::path current;
  for (const auto& part : relative.parent_path()) {
    current /= part;
    if (fs::exists(deployment.target / current)) continue;
    auto name = io::generic_utf8(current);
    if (seen.insert(text::fold(name)).second) deployment.dirs.push_back(std::move(name));
  }
}

}

ModProjectReport deploy_mod_project(const ModProjectRequest& request) {
  const auto project = load_project(request.root);
  auto report = report_for(project, request);
  const auto packaged = read_package(project);
  if (packaged.empty()) throw std::invalid_argument("nothing is packaged; run pack first");
  if (!request.target.is_absolute()) throw std::invalid_argument("deploy needs an absolute target folder");

  Deployment next;
  next.project_root = project.root;
  next.target = request.target.lexically_normal();
  if (lies_inside(next.target, project.root)) {
    throw std::invalid_argument("the deploy target cannot be inside the mod folder");
  }
  if (fs::exists(next.target) && !fs::is_directory(next.target)) {
    throw std::invalid_argument("the deploy target is not a folder: " + io::utf8(next.target));
  }

  std::optional<Deployment> previous;
  std::map<std::string, bool> managed;
  if (fs::exists(deploy_manifest(project))) {
    previous = read_deployment(project);
    if (!fs::exists(next.target) || !fs::exists(previous->target) ||
        !fs::equivalent(previous->target, next.target)) {
      throw std::invalid_argument("already deployed to " + io::utf8(previous->target) + "; undeploy first");
    }
    require_confirmed_restore(project, *previous, request, report);
    for (const auto& file : previous->files) {
      const auto dest = previous->target / safe_relative(file.path);
      if (!fs::exists(dest) || (fs::is_regular_file(dest) && file_sha256(dest) == file.sha256)) {
        managed[text::fold(file.path)] = file.replaced;
      }
    }
  }

  std::vector<std::string> conflicts;
  for (const auto& path : packaged) {
    const auto relative = safe_relative(path);
    const auto source = package_dir(project) / relative;
    if (!fs::is_regular_file(source)) throw std::invalid_argument("packaged file is missing; run pack again: " + path);
    const auto dest = next.target / relative;
    if (is_protected_name(dest)) throw std::invalid_argument("refusing to deploy over an official file name: " + path);
    require_plain_path(next.target, relative);
    if (fs::is_directory(dest)) throw std::invalid_argument("a folder is in the way of " + path);
    DeployedFile file{path, file_sha256(source), false};
    const auto owned = managed.find(text::fold(path));
    if (owned != managed.end()) {
      file.replaced = owned->second;
    } else if (fs::exists(dest)) {
      file.replaced = true;
      if (!request.overwrite) conflicts.push_back(path);
    }
    report.actions.push_back({file.replaced ? "replace" : "copy", path, file.replaced ? "original is backed up" : ""});
    next.files.push_back(std::move(file));
  }
  if (!conflicts.empty()) {
    throw std::invalid_argument(std::to_string(conflicts.size()) +
                                " file(s) in the target are not part of this mod, first: " + conflicts.front() +
                                "; deploy with overwrite to back them up and replace them");
  }
  report.deployed_to = io::utf8(next.target);
  if (previous) report.notes.push_back("the previous deployment is removed first");
  if (previous && !request.enable) revert_plugin_list(*previous, true, report);
  std::vector<std::string> to_enable;
  if (request.enable) {
    if (!is_plugin_list(request.plugins_list) || !fs::is_regular_file(request.plugins_list)) {
      throw std::invalid_argument("enabling a plugin needs the full path of an existing plugins.txt");
    }
    to_enable = packaged_plugins(project, packaged);
    next.plugin_list = request.plugins_list.lexically_normal();
    report.plugins_list = io::utf8(next.plugin_list);
    auto preview = read_list(next.plugin_list);
    if (previous && previous->plugin_list == next.plugin_list) loadorder::revert_plugins(preview, previous->listed);
    const auto planned = loadorder::enable_plugins(preview, to_enable);
    for (const auto& name : planned.added) report.actions.push_back({"enable", name, "added to plugins.txt"});
    for (const auto& name : planned.activated) report.actions.push_back({"enable", name, "checked in plugins.txt"});
    if (to_enable.empty()) report.notes.push_back("the package holds no plugin to enable");
  }
  if (request.dry_run) return report;

  if (previous) {
    ModProjectReport removed;
    remove_deployment(project, *previous, false, removed);
    report.notes.insert(report.notes.end(), removed.notes.begin(), removed.notes.end());
  }
  try {
    next.created_target = !fs::exists(next.target);
    fs::create_directories(next.target);
    next.backup = unused_backup_folder(project);
    const auto backup_folder = safe_relative(next.backup);
    require_plain_path(project.root, backup_folder);
    std::set<std::string> seen_dirs;
    const auto backups = project.root / backup_folder;
    for (auto& file : next.files) {
      const auto relative = safe_relative(file.path);
      add_missing_dirs(next, seen_dirs, relative);
      const auto dest = next.target / relative;
      const bool may_replace = file.replaced || request.overwrite;
      if (!may_replace && fs::exists(dest)) {
        throw std::runtime_error(file.path + " appeared in the target during deploy; nothing was overwritten");
      }
      file.replaced = fs::is_regular_file(dest);
      if (file.replaced) {
        if (!may_replace) {
          throw std::runtime_error(file.path + " appeared in the target during deploy; nothing was overwritten");
        }
        require_plain_path(project.root, backup_folder / relative);
        copy_over(dest, backups / relative, false);
      }
    }
    write_deployment(project, next);
    try {
      for (const auto& file : next.files) {
        const auto relative = safe_relative(file.path);
        copy_over(package_dir(project) / relative, next.target / relative, file.replaced);
      }
      if (request.enable) {
        auto list = read_list(next.plugin_list);
        next.listed = loadorder::enable_plugins(list, to_enable);
        write_deployment(project, next);
        if (!next.listed.added.empty() || !next.listed.activated.empty()) write_list(next.plugin_list, list);
      }
    } catch (...) {
      ModProjectReport ignored;
      remove_deployment(project, next, false, ignored);
      throw;
    }
  } catch (const std::exception& error) {
    if (!previous) throw;
    throw std::runtime_error(std::string("redeploy failed after the previous deployment was removed, so the mod is "
                                         "not deployed now; deploy again: ") +
                             error.what());
  }
  return report;
}

ModProjectReport undeploy_mod_project(const ModProjectRequest& request) {
  const auto project = load_project(request.root);
  auto report = report_for(project, request);
  if (!fs::exists(deploy_manifest(project))) throw std::invalid_argument("this mod is not deployed");
  const auto deployment = read_deployment(project);
  require_confirmed_restore(project, deployment, request, report);
  report.deployed_to = io::utf8(deployment.target);
  report.plugins_list = io::utf8(deployment.plugin_list);
  remove_deployment(project, deployment, request.dry_run, report);
  return report;
}

}  // namespace fo4::mod
