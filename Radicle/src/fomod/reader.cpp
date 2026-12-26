#include "fo4/fomod/fomod.hpp"

#include <algorithm>
#include <initializer_list>
#include <string>
#include <string_view>

namespace fo4::fomod {
namespace {

using xml::Element;

bool contains(std::initializer_list<std::string_view> names, std::string_view name) {
  return std::ranges::find(names, name) != names.end();
}

Extras leftovers(const Element& element,
                 std::initializer_list<std::string_view> attributes,
                 std::initializer_list<std::string_view> children) {
  Extras extras;
  for (const auto& [key, value] : element.attributes) {
    if (!contains(attributes, key)) extras.attributes.emplace_back(key, value);
  }
  for (const auto& child : element.children) {
    if (!contains(children, child.name)) extras.elements.push_back(child);
  }
  return extras;
}

std::string trimmed(std::string_view text) {
  const auto first = text.find_first_not_of(" \t\r\n");
  if (first == std::string_view::npos) return {};
  const auto last = text.find_last_not_of(" \t\r\n");
  return std::string(text.substr(first, last - first + 1));
}

bool parse_bool(const Element& element, std::string_view key) {
  const auto* value = element.attribute(key);
  if (value == nullptr) return false;
  const auto text = trimmed(*value);
  return text == "true" || text == "1" || text == "True" || text == "TRUE";
}

int parse_int(const Element& element, std::string_view key) {
  const auto* value = element.attribute(key);
  if (value == nullptr) return 0;
  const auto text = trimmed(*value);
  if (text.empty() || text.size() > 9) return 0;
  std::size_t at = 0;
  bool negative = false;
  if (text[0] == '-' || text[0] == '+') {
    negative = text[0] == '-';
    at = 1;
  }
  int number = 0;
  for (; at < text.size(); ++at) {
    if (text[at] < '0' || text[at] > '9') return 0;
    number = number * 10 + (text[at] - '0');
  }
  return negative ? -number : number;
}

bool is_dependency_name(std::string_view name) {
  return name == "fileDependency" || name == "flagDependency" || name == "gameDependency" ||
         name == "fommDependency" || name == "dependencies";
}

Dependency parse_dependency(const Element& element) {
  Dependency out;
  if (element.name == "fileDependency") {
    out.kind = "file";
    out.name = element.attribute_or("file");
    out.value = element.attribute_or("state");
    out.extras = leftovers(element, {"file", "state"}, {});
  } else if (element.name == "flagDependency") {
    out.kind = "flag";
    out.name = element.attribute_or("flag");
    out.value = element.attribute_or("value");
    out.extras = leftovers(element, {"flag", "value"}, {});
  } else if (element.name == "gameDependency" || element.name == "fommDependency") {
    out.kind = element.name == "gameDependency" ? "game" : "fomm";
    out.value = element.attribute_or("version");
    out.extras = leftovers(element, {"version"}, {});
  } else {
    out.kind = "group";
    out.op = element.attribute_or("operator", "And");
    out.extras = leftovers(element, {"operator"},
                           {"fileDependency", "flagDependency", "gameDependency", "fommDependency", "dependencies"});
    for (const auto& child : element.children) {
      if (is_dependency_name(child.name)) out.children.push_back(parse_dependency(child));
    }
  }
  return out;
}

std::vector<FileItem> parse_files(const Element* container) {
  std::vector<FileItem> out;
  if (container == nullptr) return out;
  for (const auto& child : container->children) {
    if (child.name != "file" && child.name != "folder") continue;
    FileItem item;
    item.folder = child.name == "folder";
    item.source = child.attribute_or("source");
    item.destination = child.attribute_or("destination");
    item.has_destination = child.attribute("destination") != nullptr;
    item.always_install = parse_bool(child, "alwaysInstall");
    item.install_if_usable = parse_bool(child, "installIfUsable");
    item.priority = parse_int(child, "priority");
    item.extras = leftovers(child, {"source", "destination", "alwaysInstall", "installIfUsable", "priority"}, {});
    out.push_back(std::move(item));
  }
  return out;
}

TypeDescriptor parse_type_descriptor(const Element* element) {
  TypeDescriptor out;
  if (element == nullptr) return out;
  out.extras = leftovers(*element, {}, {"type", "dependencyType"});
  if (const auto* simple = element->child("type")) {
    out.type = simple->attribute_or("name", "Optional");
    return out;
  }
  const auto* dynamic = element->child("dependencyType");
  if (dynamic == nullptr) return out;
  out.dynamic = true;
  if (const auto* fallback = dynamic->child("defaultType")) out.default_type = fallback->attribute_or("name", "Optional");
  if (const auto* patterns = dynamic->child("patterns")) {
    for (const auto* pattern : patterns->children_named("pattern")) {
      TypePattern entry;
      if (const auto* when = pattern->child("dependencies")) entry.when = parse_dependency(*when);
      if (const auto* type = pattern->child("type")) entry.type = type->attribute_or("name", "Optional");
      out.patterns.push_back(std::move(entry));
    }
  }
  return out;
}

Plugin parse_plugin(const Element& element) {
  Plugin out;
  out.name = element.attribute_or("name");
  out.extras = leftovers(element, {"name"}, {"description", "image", "files", "conditionFlags", "typeDescriptor"});
  if (const auto* description = element.child("description")) out.description = description->text;
  if (const auto* image = element.child("image")) out.image = image->attribute_or("path");
  out.files = parse_files(element.child("files"));
  if (const auto* flags = element.child("conditionFlags")) {
    for (const auto* flag : flags->children_named("flag")) {
      out.flags.push_back(Flag{flag->attribute_or("name"), trimmed(flag->text)});
    }
  }
  out.type_descriptor = parse_type_descriptor(element.child("typeDescriptor"));
  return out;
}

Group parse_group(const Element& element) {
  Group out;
  out.name = element.attribute_or("name");
  out.type = element.attribute_or("type", "SelectAny");
  out.extras = leftovers(element, {"name", "type"}, {"plugins"});
  if (const auto* plugins = element.child("plugins")) {
    out.order = plugins->attribute_or("order");
    for (const auto* plugin : plugins->children_named("plugin")) out.plugins.push_back(parse_plugin(*plugin));
  } else {
    out.order.clear();
  }
  return out;
}

Step parse_step(const Element& element) {
  Step out;
  out.name = element.attribute_or("name");
  out.extras = leftovers(element, {"name"}, {"visible", "optionalFileGroups"});
  if (const auto* visible = element.child("visible")) out.visible = parse_dependency(*visible);
  out.order.clear();
  if (const auto* groups = element.child("optionalFileGroups")) {
    out.order = groups->attribute_or("order");
    for (const auto* group : groups->children_named("group")) out.groups.push_back(parse_group(*group));
  }
  return out;
}

Result<xml::Document> parse_root(std::string_view utf8, std::string_view expected_root) {
  auto doc = xml::parse(utf8);
  if (!doc) return doc;
  if (doc->root.name != expected_root) {
    return std::unexpected(FomodError{"XmlError", "root element is <" + doc->root.name + ">, expected <" +
                                                      std::string(expected_root) + ">"});
  }
  return doc;
}

}  // namespace

Result<ModuleConfig> parse_module_config(std::string_view utf8) {
  auto doc = parse_root(utf8, "config");
  if (!doc) return std::unexpected(doc.error());
  const auto& root = doc->root;
  ModuleConfig out;
  out.extras = leftovers(root, {}, {"moduleName", "moduleImage", "moduleDependencies", "requiredInstallFiles",
                                    "installSteps", "conditionalFileInstalls"});
  out.step_order.clear();
  if (const auto* name = root.child("moduleName")) {
    out.module_name = trimmed(name->text);
    out.name_position = name->attribute_or("position");
    out.name_colour = name->attribute_or("colour");
  }
  if (const auto* image = root.child("moduleImage")) {
    ModuleImage entry;
    entry.path = image->attribute_or("path");
    entry.show_image = image->attribute_or("showImage");
    entry.show_fade = image->attribute_or("showFade");
    entry.height = image->attribute_or("height");
    entry.extras = leftovers(*image, {"path", "showImage", "showFade", "height"}, {});
    out.module_image = std::move(entry);
  }
  if (const auto* dependencies = root.child("moduleDependencies")) {
    out.module_dependencies = parse_dependency(*dependencies);
  }
  out.required_files = parse_files(root.child("requiredInstallFiles"));
  if (const auto* steps = root.child("installSteps")) {
    out.step_order = steps->attribute_or("order");
    for (const auto* step : steps->children_named("installStep")) out.steps.push_back(parse_step(*step));
  }
  if (const auto* conditional = root.child("conditionalFileInstalls")) {
    if (const auto* patterns = conditional->child("patterns")) {
      for (const auto* pattern : patterns->children_named("pattern")) {
        ConditionalInstall entry;
        if (const auto* when = pattern->child("dependencies")) entry.when = parse_dependency(*when);
        entry.files = parse_files(pattern->child("files"));
        entry.extras = leftovers(*pattern, {}, {"dependencies", "files"});
        out.conditional_installs.push_back(std::move(entry));
      }
    }
  }
  return out;
}

Result<Info> parse_info(std::string_view utf8) {
  auto doc = parse_root(utf8, "fomod");
  if (!doc) return std::unexpected(doc.error());
  const auto& root = doc->root;
  Info out;
  out.extras = leftovers(root, {}, {"Name", "Author", "Version", "Website", "Description", "Groups"});
  const auto text = [&root](std::string_view name) {
    const auto* child = root.child(name);
    return child ? trimmed(child->text) : std::string{};
  };
  out.name = text("Name");
  out.author = text("Author");
  out.version = text("Version");
  out.website = text("Website");
  out.description = text("Description");
  if (const auto* groups = root.child("Groups")) {
    for (const auto& entry : groups->children) {
      if (const auto name = trimmed(entry.text); !name.empty()) out.groups.push_back(name);
    }
  }
  return out;
}

}  // namespace fo4::fomod
