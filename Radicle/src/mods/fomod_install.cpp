#include "fo4/mods/fomod_install.hpp"

#include "mods_internal.hpp"

#include "fo4/fomod/fomod.hpp"
#include "fo4/policy/official.hpp"

#include <algorithm>
#include <array>
#include <map>
#include <numeric>
#include <optional>
#include <stdexcept>

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#pragma comment(lib, "version.lib")
#endif

namespace fo4::mods {
namespace {

namespace fs = std::filesystem;
using detail::lower;

using Version = std::array<unsigned long, 4>;

std::optional<Version> game_version(const fs::path& game_path) {
#ifdef _WIN32
  const auto executable = detail::join_existing(game_path, "Fallout4.exe");
  DWORD ignored = 0;
  const DWORD size = GetFileVersionInfoSizeW(executable.c_str(), &ignored);
  if (size == 0)
    return std::nullopt;
  std::vector<unsigned char> block(size);
  if (!GetFileVersionInfoW(executable.c_str(), 0, size, block.data()))
    return std::nullopt;
  VS_FIXEDFILEINFO* info = nullptr;
  UINT length = 0;
  if (!VerQueryValueW(block.data(), L"\\", reinterpret_cast<void**>(&info), &length) || info == nullptr) {
    return std::nullopt;
  }
  return Version{HIWORD(info->dwFileVersionMS), LOWORD(info->dwFileVersionMS), HIWORD(info->dwFileVersionLS),
                 LOWORD(info->dwFileVersionLS)};
#else
  static_cast<void>(game_path);
  return std::nullopt;
#endif
}

Version parse_version(const std::string& text) {
  Version out{};
  std::size_t part = 0;
  for (const char ch : text) {
    if (ch == '.') {
      if (++part == out.size())
        break;
    } else if (ch >= '0' && ch <= '9' && out[part] < 100000000UL) {
      out[part] = out[part] * 10 + static_cast<unsigned long>(ch - '0');
    }
  }
  return out;
}

class Context {
 public:
  explicit Context(InstanceState state) : state_(std::move(state)), version_(game_version(state_.game_path)) {}

  std::string file_state(const std::string& name) const {
    if (fomod::unsafe_relative_path(name))
      return "Missing";
    auto text = name;
    std::replace(text.begin(), text.end(), '\\', '/');
    const auto relative = io::from_utf8(text);
    const auto in = [&](const fs::path& root) { return fs::is_regular_file(detail::join_existing(root, relative)); };
    bool present = in(state_.overwrite_dir) || in(state_.data_dir);
    for (const auto& mod : state_.mods) {
      if (!present && mod.enabled)
        present = in(state_.mods_dir / io::from_utf8(mod.name));
    }
    if (!present)
      return "Missing";
    if (relative.has_parent_path() || !detail::is_plugin_file(relative))
      return "Active";
    if (policy::is_official_plugin_name(text))
      return "Active";
    const auto wanted = lower(text);
    for (const auto& plugin : state_.plugins) {
      if (lower(plugin.name) == wanted)
        return plugin.active ? "Active" : "Inactive";
    }
    return "Inactive";
  }

  const std::optional<Version>& version() const { return version_; }

 private:
  InstanceState state_;
  std::optional<Version> version_;
};

using Flags = std::map<std::string, std::string>;

bool met(const fomod::Dependency& dependency, const Flags& flags, const Context& context,
         std::vector<std::string>& warnings) {
  if (dependency.kind == "flag") {
    const auto it = flags.find(dependency.name);
    return (it == flags.end() ? std::string{} : it->second) == dependency.value;
  }
  if (dependency.kind == "file")
    return context.file_state(dependency.name) == dependency.value;
  if (dependency.kind == "game") {
    if (!context.version()) {
      warnings.push_back("the game version is unknown, so a version requirement was taken as met");
      return true;
    }
    return !(*context.version() < parse_version(dependency.value));
  }
  if (dependency.kind != "group") {
    warnings.push_back("a " + dependency.kind + " requirement cannot be checked and was taken as met");
    return true;
  }
  const bool any = dependency.op == "Or";
  for (const auto& child : dependency.children) {
    if (met(child, flags, context, warnings) == any)
      return any;
  }
  return !any || dependency.children.empty();
}

std::string option_type(const fomod::Plugin& option, const Flags& flags, const Context& context,
                        std::vector<std::string>& warnings) {
  const auto& descriptor = option.type_descriptor;
  if (!descriptor.dynamic)
    return descriptor.type;
  for (const auto& pattern : descriptor.patterns) {
    if (met(pattern.when, flags, context, warnings))
      return pattern.type;
  }
  return descriptor.default_type;
}

template <class Item> std::vector<std::size_t> shown_order(const std::vector<Item>& items, const std::string& order) {
  std::vector<std::size_t> indices(items.size());
  std::iota(indices.begin(), indices.end(), std::size_t{0});
  if (order == "Ascending" || order == "Descending") {
    const bool down = order == "Descending";
    std::stable_sort(indices.begin(), indices.end(), [&](std::size_t left, std::size_t right) {
      const auto a = lower(items[down ? right : left].name);
      const auto b = lower(items[down ? left : right].name);
      return a < b;
    });
  }
  return indices;
}

FomodGroup choose(const fomod::Group& group, std::size_t group_index, const FomodChoice* choice, const Flags& flags,
                  const Context& context, FomodPlan& plan) {
  FomodGroup out{group_index, group.name, group.type, {}};
  const bool all = group.type == "SelectAll";
  const bool single = group.type == "SelectExactlyOne" || group.type == "SelectAtMostOne";
  for (const auto index : shown_order(group.plugins, group.order)) {
    const auto& source = group.plugins[index];
    FomodOption option{
        index, source.name, source.description, source.image, option_type(source, flags, context, plan.warnings),
        false, false};
    const bool usable = option.type != "NotUsable";
    option.locked = !usable || all || option.type == "Required";
    const bool picked =
        choice != nullptr && std::find(choice->options.begin(), choice->options.end(), index) != choice->options.end();
    option.selected = usable && (all || option.type == "Required" || picked);
    out.options.push_back(std::move(option));
  }
  const auto count = [&] {
    return std::count_if(out.options.begin(), out.options.end(),
                         [](const FomodOption& option) { return option.selected; });
  };
  if (choice == nullptr) {
    for (auto& option : out.options) {
      if (option.type == "Recommended" && (!single || count() == 0))
        option.selected = true;
    }
    if (group.type == "SelectExactlyOne" && count() == 0) {
      for (auto& option : out.options) {
        if (option.type != "NotUsable") {
          option.selected = true;
          break;
        }
      }
    }
  }
  const auto selected = count();
  const bool wrong = (group.type == "SelectExactlyOne" && selected != 1) ||
                     (group.type == "SelectAtMostOne" && selected > 1) ||
                     (group.type == "SelectAtLeastOne" && selected == 0);
  if (wrong)
    plan.errors.push_back(group.name + ": the selection does not satisfy " + group.type);
  return out;
}

fs::path installer_root(fs::path folder) {
  for (;;) {
    if (fs::is_regular_file(detail::join_existing(folder, fs::path("fomod") / "ModuleConfig.xml")))
      return folder;
    std::vector<fs::path> folders;
    bool files = false;
    for (const auto& entry : fs::directory_iterator{folder}) {
      if (entry.is_directory() && !entry.is_symlink()) {
        folders.push_back(entry.path());
      } else {
        files = true;
      }
    }
    if (files || folders.size() != 1)
      throw std::invalid_argument("this mod has no FOMOD installer");
    folder = folders.front();
  }
}

fs::path safe_destination(const std::string& text) {
  if (text.empty())
    return {};
  if (const auto problem = fomod::unsafe_relative_path(text)) {
    throw std::invalid_argument("the installer names a destination that " + *problem + ": " + text);
  }
  auto slashed = text;
  std::replace(slashed.begin(), slashed.end(), '\\', '/');
  auto out = io::from_utf8(slashed).lexically_normal();
  return out == "." ? fs::path{} : out;
}

std::vector<FomodFile> expand(std::vector<const fomod::FileItem*> items, const fs::path& root,
                              std::vector<std::string>& warnings) {
  std::stable_sort(items.begin(), items.end(),
                   [](const auto* left, const auto* right) { return left->priority < right->priority; });
  std::map<std::string, FomodFile> winners;
  const auto add = [&](const fs::path& source, const fs::path& destination) {
    winners.insert_or_assign(lower(io::generic_utf8(destination)), FomodFile{source, destination});
  };
  for (const auto* item : items) {
    const auto found = fomod::resolve_in_folder(root, item->source);
    const bool present =
        found && (item->folder ? fs::is_directory(*found) : !item->source.empty() && fs::is_regular_file(*found));
    if (!present) {
      warnings.push_back("the installer names a source that is not in the mod: " + item->source);
      continue;
    }
    const auto& target = item->has_destination ? item->destination : item->source;
    if (item->folder) {
      const auto base = safe_destination(target);
      for (const auto& file : detail::regular_files(*found))
        add(*found / file, base / file);
    } else {
      auto destination = safe_destination(target);
      if (destination.empty() || target.back() == '/' || target.back() == '\\')
        destination /= found->filename();
      add(*found, destination.lexically_normal());
    }
  }
  std::vector<FomodFile> out;
  for (auto& [key, file] : winners)
    out.push_back(std::move(file));
  return out;
}

}  // namespace

FomodPlan plan_fomod(const fs::path& instance_dir, const std::string& profile, const fs::path& source,
                     const std::vector<FomodChoice>& choices) {
  if (!fs::is_directory(source))
    throw std::invalid_argument("the source is not a folder: " + io::utf8(source));
  const Context context{read_instance(instance_dir, profile)};
  FomodPlan plan;
  plan.root = installer_root(source);
  const auto read = fomod::read_fomod_folder(plan.root);
  if (!read)
    throw std::invalid_argument(read.error().message);
  if (!read->document.config) {
    throw std::invalid_argument(read->errors.empty() ? "the FOMOD installer could not be read" : read->errors.front());
  }
  const auto& config = *read->document.config;
  plan.module_name = config.module_name;
  if (config.module_image)
    plan.module_image = config.module_image->path;

  Flags flags;
  if (config.module_dependencies && !met(*config.module_dependencies, flags, context, plan.warnings)) {
    plan.blocked = "the installer's requirements are not met by this profile";
  }

  std::vector<const fomod::FileItem*> items;
  for (const auto& item : config.required_files)
    items.push_back(&item);
  for (const auto step_index : shown_order(config.steps, config.step_order)) {
    const auto& step = config.steps[step_index];
    if (step.visible && !met(*step.visible, flags, context, plan.warnings))
      continue;
    FomodStep shown{step_index, step.name, {}};
    for (const auto group_index : shown_order(step.groups, step.order)) {
      const auto& group = step.groups[group_index];
      const auto choice = std::find_if(choices.begin(), choices.end(), [&](const FomodChoice& entry) {
        return entry.step == step_index && entry.group == group_index;
      });
      auto view = choose(group, group_index, choice == choices.end() ? nullptr : &*choice, flags, context, plan);
      for (const auto& option : view.options) {
        const auto& chosen = group.plugins[option.index];
        for (const auto& item : chosen.files) {
          if (option.selected || item.always_install || (item.install_if_usable && option.type != "NotUsable")) {
            items.push_back(&item);
          }
        }
        if (!option.selected)
          continue;
        for (const auto& flag : chosen.flags)
          flags[flag.name] = flag.value;
      }
      shown.groups.push_back(std::move(view));
    }
    plan.steps.push_back(std::move(shown));
  }
  for (const auto& conditional : config.conditional_installs) {
    if (!met(conditional.when, flags, context, plan.warnings))
      continue;
    for (const auto& item : conditional.files)
      items.push_back(&item);
  }
  plan.files = expand(std::move(items), plan.root, plan.warnings);
  std::sort(plan.warnings.begin(), plan.warnings.end());
  plan.warnings.erase(std::unique(plan.warnings.begin(), plan.warnings.end()), plan.warnings.end());
  return plan;
}

InstallResult install_fomod(const fs::path& instance_dir, const std::string& profile, const InstallRequest& request,
                            const std::vector<FomodChoice>& choices) {
  const auto plan = plan_fomod(instance_dir, profile, request.source, choices);
  if (!plan.blocked.empty())
    throw std::invalid_argument(plan.blocked);
  if (!plan.errors.empty())
    throw std::invalid_argument(plan.errors.front());
  std::vector<detail::PlacedFile> files;
  for (const auto& file : plan.files)
    files.push_back({file.source, file.destination});
  return detail::place_mod(instance_dir, request, files, plan.root);
}

}  // namespace fo4::mods
