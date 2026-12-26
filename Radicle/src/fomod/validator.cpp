#include "fo4/fomod/fomod.hpp"

#include <algorithm>
#include <initializer_list>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>

namespace fo4::fomod {
namespace {

namespace fs = std::filesystem;

bool one_of(std::string_view value, std::initializer_list<std::string_view> allowed) {
  return std::ranges::find(allowed, value) != allowed.end();
}

struct FlagUse {
  std::string name;
  std::string value;
  std::string path;
};

class Validator {
 public:
  Validator(const fs::path& folder, std::vector<Finding>& out) : folder_(folder), out_(out) {}

  void run(const FomodDocument& document) {
    if (document.info) check_info(*document.info);
    if (!document.config) {
      add("error", "module.missing", "module", "ModuleConfig.xml is missing, so a mod manager will not show an installer.");
    } else {
      check_module(*document.config);
    }
    flags();
  }

 private:
  const fs::path& folder_;
  std::vector<Finding>& out_;
  std::vector<FlagUse> set_;
  std::vector<FlagUse> tested_;

  void add(std::string severity, std::string code, std::string path, std::string message) {
    out_.push_back(Finding{std::move(severity), std::move(code), std::move(path), std::move(message)});
  }

  void check_info(const Info& value) {
    if (value.name.empty()) add("warning", "info.name.empty", "info.name", "The mod name in info.xml is empty.");
    if (value.version.empty()) add("warning", "info.version.empty", "info.version", "The mod version in info.xml is empty.");
    if (!value.website.empty() && !value.website.starts_with("http://") && !value.website.starts_with("https://")) {
      add("warning", "info.website.scheme", "info.website", "The website does not start with http:// or https://.");
    }
  }

  void check_path(const std::string& path, const std::string& where, bool image) {
    if (const auto problem = unsafe_relative_path(path)) {
      add("error", "path.unsafe", where, "'" + path + "' " + *problem + ".");
      return;
    }
    if (image) {
      const auto dot = path.find_last_of('.');
      const auto extension = dot == std::string::npos ? std::string{} : lower_ascii(path.substr(dot));
      if (!one_of(extension, {".png", ".jpg", ".jpeg", ".gif", ".bmp"})) {
        add("warning", "image.format", where, "'" + path + "' is not a png, jpg, gif or bmp image.");
      }
    }
  }

  void check_exists(const std::string& path, const std::string& where, bool image, bool folder_entry) {
    if (unsafe_relative_path(path)) return;
    const auto resolved = resolve_in_folder(folder_, path);
    if (!resolved) {
      add("error", image ? "image.missing" : (folder_entry ? "folder.missing" : "file.missing"), where,
          "'" + path + "' does not exist in the mod folder.");
      return;
    }
    std::error_code ec;
    if (!image && folder_entry != fs::is_directory(*resolved, ec)) {
      add("warning", "file.kindMismatch", where,
          "'" + path + "' is " + (folder_entry ? "a file but is listed as a folder." : "a folder but is listed as a file."));
    }
  }

  void files(const std::vector<FileItem>& items, const std::string& path) {
    for (std::size_t i = 0; i < items.size(); ++i) {
      const auto& item = items[i];
      const auto where = path + "[" + std::to_string(i) + "]";
      if (item.source.empty() && !item.folder) {
        add("error", "file.source.empty", where, "A file entry has no source path.");
      } else if (!item.source.empty()) {
        check_path(item.source, where + ".source", false);
        check_exists(item.source, where + ".source", false, item.folder);
      }
      if (!item.destination.empty()) check_path(item.destination, where + ".destination", false);
    }
  }

  void dependency(const Dependency& value, const std::string& path, bool nested) {
    if (value.kind == "file") {
      if (value.name.empty()) add("error", "dependency.file.empty", path, "A file dependency has no file name.");
      if (!one_of(value.value, {"Missing", "Inactive", "Active"})) {
        add("error", "dependency.state.invalid", path, "File state '" + value.value + "' must be Missing, Inactive or Active.");
      }
    } else if (value.kind == "flag") {
      if (value.name.empty()) add("error", "flag.name.empty", path, "A flag dependency has no flag name.");
      tested_.push_back(FlagUse{value.name, value.value, path});
    } else if (value.kind == "group") {
      if (!one_of(value.op, {"And", "Or"})) {
        add("error", "dependency.operator.invalid", path, "Operator '" + value.op + "' must be And or Or.");
      }
      if (value.children.empty() && !nested) {
        add("warning", "dependency.empty", path, "This condition has no entries, so it is always true.");
      }
      for (std::size_t i = 0; i < value.children.size(); ++i) {
        dependency(value.children[i], path + ".children[" + std::to_string(i) + "]", true);
      }
    } else if (!one_of(value.kind, {"game", "fomm"})) {
      add("error", "dependency.kind.invalid", path, "Unknown dependency kind '" + value.kind + "'.");
    }
  }

  void plugin(const Plugin& value, const std::string& path, const std::string& group_type) {
    if (value.name.empty()) add("error", "plugin.name.empty", path, "An option has no name.");
    if (!value.image.empty()) {
      check_path(value.image, path + ".image", true);
      check_exists(value.image, path + ".image", true, false);
    }
    files(value.files, path + ".files");
    for (std::size_t i = 0; i < value.flags.size(); ++i) {
      const auto where = path + ".flags[" + std::to_string(i) + "]";
      if (value.flags[i].name.empty()) {
        add("error", "flag.name.empty", where, "A condition flag has no name.");
      }
      set_.push_back(FlagUse{value.flags[i].name, value.flags[i].value, where});
    }
    const auto& descriptor = value.type_descriptor;
    const auto check_type = [&](const std::string& type, const std::string& where) {
      if (!one_of(type, {"Required", "Optional", "Recommended", "NotUsable", "CouldBeUsable"})) {
        add("error", "plugin.type.invalid", where,
            "Option type '" + type + "' must be Required, Optional, Recommended, NotUsable or CouldBeUsable.");
      }
    };
    if (descriptor.dynamic) {
      check_type(descriptor.default_type, path + ".typeDescriptor.defaultType");
      for (std::size_t i = 0; i < descriptor.patterns.size(); ++i) {
        const auto where = path + ".typeDescriptor.patterns[" + std::to_string(i) + "]";
        check_type(descriptor.patterns[i].type, where + ".type");
        dependency(descriptor.patterns[i].when, where + ".when", false);
      }
    } else {
      check_type(descriptor.type, path + ".typeDescriptor.type");
    }
    if (value.files.empty() && value.flags.empty()) {
      add("warning", "plugin.noEffect", path, "This option installs no files and sets no flags.");
    }
    if (group_type == "SelectAll" && !descriptor.dynamic && descriptor.type == "NotUsable") {
      add("warning", "plugin.notUsableInSelectAll", path, "A NotUsable option cannot be installed by a SelectAll group.");
    }
  }

  void group(const Group& value, const std::string& path) {
    if (value.name.empty()) add("error", "group.name.empty", path, "A group has no name.");
    if (!one_of(value.type, {"SelectExactlyOne", "SelectAtMostOne", "SelectAtLeastOne", "SelectAll", "SelectAny"})) {
      add("error", "group.type.invalid", path + ".type",
          "Group type '" + value.type + "' must be SelectExactlyOne, SelectAtMostOne, SelectAtLeastOne, SelectAll or SelectAny.");
    }
    if (!value.order.empty() && !one_of(value.order, {"Ascending", "Descending", "Explicit"})) {
      add("error", "order.invalid", path + ".order", "Order '" + value.order + "' must be Ascending, Descending or Explicit.");
    }
    const bool needs_option = value.type == "SelectExactlyOne" || value.type == "SelectAtLeastOne";
    if (value.plugins.empty()) {
      add(needs_option ? "error" : "warning", needs_option ? "group.noOptions" : "group.empty", path,
          needs_option ? "A " + value.type + " group needs at least one option."
                       : "This group has no options.");
      return;
    }
    group_options(value, path, needs_option);
  }

  void group_options(const Group& value, const std::string& path, bool needs_option) {
    std::set<std::string> names;
    int required = 0;
    int usable = 0;
    for (std::size_t i = 0; i < value.plugins.size(); ++i) {
      const auto& entry = value.plugins[i];
      plugin(entry, path + ".plugins[" + std::to_string(i) + "]", value.type);
      if (!names.insert(lower_ascii(entry.name)).second && !entry.name.empty()) {
        add("warning", "plugin.duplicateName", path + ".plugins[" + std::to_string(i) + "]",
            "Another option in this group is also named '" + entry.name + "'.");
      }
      if (entry.type_descriptor.dynamic || entry.type_descriptor.type != "NotUsable") ++usable;
      if (!entry.type_descriptor.dynamic && entry.type_descriptor.type == "Required") ++required;
    }
    if (value.type == "SelectExactlyOne" && required > 1) {
      add("warning", "group.multipleRequired", path, "A SelectExactlyOne group has more than one Required option.");
    }
    if (needs_option && usable == 0) {
      add("error", "group.noUsableOption", path, "Every option in this " + value.type + " group is NotUsable.");
    }
  }

  void check_module(const ModuleConfig& value) {
    if (value.module_name.empty()) add("error", "module.name.empty", "module.moduleName", "The installer has no module name.");
    if (value.module_image) {
      check_path(value.module_image->path, "module.moduleImage", true);
      check_exists(value.module_image->path, "module.moduleImage", true, false);
    }
    if (value.module_dependencies) dependency(*value.module_dependencies, "module.moduleDependencies", false);
    files(value.required_files, "module.requiredFiles");
    if (!value.step_order.empty() && !one_of(value.step_order, {"Ascending", "Descending", "Explicit"})) {
      add("error", "order.invalid", "module.stepOrder", "Order '" + value.step_order + "' must be Ascending, Descending or Explicit.");
    }
    std::set<std::string> step_names;
    for (std::size_t i = 0; i < value.steps.size(); ++i) {
      const auto& step = value.steps[i];
      const auto path = "module.steps[" + std::to_string(i) + "]";
      if (step.name.empty()) add("error", "step.name.empty", path, "An install step has no name.");
      else if (!step_names.insert(lower_ascii(step.name)).second) {
        add("warning", "step.duplicateName", path, "Another step is also named '" + step.name + "'.");
      }
      if (step.groups.empty()) add("warning", "step.empty", path, "This step has no groups.");
      if (step.visible) dependency(*step.visible, path + ".visible", false);
      for (std::size_t g = 0; g < step.groups.size(); ++g) group(step.groups[g], path + ".groups[" + std::to_string(g) + "]");
    }
    for (std::size_t i = 0; i < value.conditional_installs.size(); ++i) {
      const auto path = "module.conditionalInstalls[" + std::to_string(i) + "]";
      dependency(value.conditional_installs[i].when, path + ".when", false);
      files(value.conditional_installs[i].files, path + ".files");
      if (value.conditional_installs[i].files.empty()) {
        add("warning", "conditional.noFiles", path, "This conditional install has no files.");
      }
    }
    for (const auto& element : value.extras.elements) {
      add("warning", "unknown.element", "module", "Unknown element <" + element.name + "> is kept as written.");
    }
  }

  void flags() {
    std::map<std::string, std::set<std::string>> spellings;
    std::map<std::string, std::set<std::string>> values_by_name;
    for (const auto& use : set_) {
      const auto key = lower_ascii(use.name);
      spellings[key].insert(use.name);
      values_by_name[use.name].insert(use.value);
    }
    std::set<std::string> tested_keys;
    for (const auto& use : tested_) {
      if (use.name.empty()) continue;
      const auto key = lower_ascii(use.name);
      tested_keys.insert(key);
      const auto known = spellings.find(key);
      if (known == spellings.end()) {
        add("error", "flag.neverSet", use.path, "Flag '" + use.name + "' is tested but no option sets it.");
        continue;
      }
      if (!known->second.contains(use.name)) {
        add("warning", "flag.caseMismatch", use.path,
            "Flag '" + use.name + "' is tested but only set as '" + *known->second.begin() + "'; the spelling differs in case.");
        continue;
      }
      if (!values_by_name[use.name].contains(use.value)) {
        add("warning", "flag.valueNeverSet", use.path,
            "Flag '" + use.name + "' is tested for '" + use.value + "' but no option sets that value.");
      }
    }
    for (const auto& [key, names] : spellings) {
      if (names.size() > 1) {
        add("warning", "flag.caseVariants", "module", "Flag '" + *names.begin() + "' is spelled more than one way (" +
            std::to_string(names.size()) + " spellings differing in case).");
      }
      if (!tested_keys.contains(key)) {
        add("warning", "flag.neverTested", "module", "Flag '" + *names.begin() + "' is set but no condition tests it.");
      }
    }
  }
};

}  // namespace

std::vector<Finding> validate_fomod(const FomodDocument& document, const fs::path& mod_folder) {
  std::vector<Finding> findings;
  std::error_code ec;
  if (!fs::is_directory(mod_folder, ec)) {
    findings.push_back(Finding{"error", "folder.missing", "", "Mod folder does not exist: " + utf8_text(mod_folder)});
    return findings;
  }
  Validator(mod_folder, findings).run(document);
  return findings;
}

}  // namespace fo4::fomod
