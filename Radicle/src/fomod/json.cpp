#include "fo4/fomod/fomod.hpp"

#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>

namespace fo4::fomod {
namespace {

using nlohmann::json;

constexpr int k_max_json_depth = 64;

std::optional<int> json_int(const json& value) {
  if (!value.is_number_integer()) return std::nullopt;
  if (value.is_number_unsigned()) {
    const auto number = value.get<std::uint64_t>();
    if (number > static_cast<std::uint64_t>(std::numeric_limits<int>::max())) return std::nullopt;
    return static_cast<int>(number);
  }
  const auto number = value.get<std::int64_t>();
  if (number < std::numeric_limits<int>::min() || number > std::numeric_limits<int>::max()) {
    return std::nullopt;
  }
  return static_cast<int>(number);
}

template <class T, class F>
json map_array(const std::vector<T>& items, F&& fn) {
  json out = json::array();
  for (const auto& item : items) out.push_back(fn(item));
  return out;
}

json extras_to_json(const Extras& extras) {
  json out = json::object();
  if (!extras.attributes.empty()) {
    out["extraAttributes"] = map_array(extras.attributes, [](const auto& entry) {
      return json{{"name", entry.first}, {"value", entry.second}};
    });
  }
  if (!extras.elements.empty()) {
    out["extraXml"] = map_array(extras.elements, [](const xml::Element& element) { return xml::serialize(element); });
  }
  return out;
}

json with_extras(json target, const Extras& extras) {
  const auto extra_obj = extras_to_json(extras);
  for (const auto& [key, value] : extra_obj.items()) target[key] = value;
  return target;
}

json file_to_json(const FileItem& item) {
  json out{{"folder", item.folder},
           {"source", item.source},
           {"destination", item.destination},
           {"hasDestination", item.has_destination},
           {"alwaysInstall", item.always_install},
           {"installIfUsable", item.install_if_usable},
           {"priority", item.priority}};
  return with_extras(std::move(out), item.extras);
}

json files_to_json(const std::vector<FileItem>& items) { return map_array(items, file_to_json); }

json descriptor_to_json(const TypeDescriptor& descriptor) {
  json out{{"dynamic", descriptor.dynamic},
           {"type", descriptor.type},
           {"defaultType", descriptor.default_type},
           {"patterns", map_array(descriptor.patterns, [](const TypePattern& pattern) {
             return json{{"when", to_json(pattern.when)}, {"type", pattern.type}};
           })}};
  return with_extras(std::move(out), descriptor.extras);
}

json plugin_to_json(const Plugin& plugin) {
  json out{{"name", plugin.name},
           {"description", plugin.description},
           {"image", plugin.image},
           {"files", files_to_json(plugin.files)},
           {"flags", map_array(plugin.flags, [](const Flag& flag) { return json{{"name", flag.name}, {"value", flag.value}}; })},
           {"typeDescriptor", descriptor_to_json(plugin.type_descriptor)}};
  return with_extras(std::move(out), plugin.extras);
}

json group_to_json(const Group& group) {
  json out{{"name", group.name}, {"type", group.type}, {"order", group.order}, {"plugins", map_array(group.plugins, plugin_to_json)}};
  return with_extras(std::move(out), group.extras);
}

json step_to_json(const Step& step) {
  json out{{"name", step.name},
           {"visible", step.visible ? to_json(*step.visible) : json(nullptr)},
           {"order", step.order},
           {"groups", map_array(step.groups, group_to_json)}};
  return with_extras(std::move(out), step.extras);
}

const json* member(const json& object, const char* key) {
  if (!object.is_object()) return nullptr;
  const auto it = object.find(key);
  return it == object.end() || it->is_null() ? nullptr : &*it;
}

std::string text(const json& object, const char* key, std::string fallback = {}) {
  const auto* value = member(object, key);
  return value && value->is_string() ? value->get<std::string>() : std::move(fallback);
}

bool bool_member(const json& object, const char* key) {
  const auto* value = member(object, key);
  return value && value->is_boolean() && value->get<bool>();
}

const json& require_object(const json& value, const char* name) {
  if (!value.is_object()) throw std::runtime_error(std::string("'") + name + "' must be a JSON object");
  return value;
}

const json::array_t& list(const json& object, const char* key) {
  static const json::array_t empty;
  const auto* value = member(object, key);
  if (value == nullptr) return empty;
  if (!value->is_array()) throw std::runtime_error(std::string("'") + key + "' must be an array");
  return value->get_ref<const json::array_t&>();
}

Extras extras_from_json(const json& object) {
  Extras out;
  for (const auto& entry : list(object, "extraAttributes")) {
    require_object(entry, "extraAttributes");
    out.attributes.emplace_back(text(entry, "name"), text(entry, "value"));
  }
  for (const auto& entry : list(object, "extraXml")) {
    if (!entry.is_string()) throw std::runtime_error("'extraXml' entries must be strings");
    auto parsed = xml::parse(entry.get<std::string>());
    if (!parsed) throw std::runtime_error("extraXml: " + parsed.error().message);
    out.elements.push_back(std::move(parsed->root));
  }
  return out;
}

Dependency dependency_from_json(const json& object, int depth) {
  if (depth > k_max_json_depth) throw std::runtime_error("conditions are nested too deeply");
  require_object(object, "dependency");
  Dependency out;
  out.kind = text(object, "kind", "group");
  out.name = text(object, "name");
  out.value = text(object, "value");
  out.op = text(object, "op", "And");
  for (const auto& child : list(object, "children")) out.children.push_back(dependency_from_json(child, depth + 1));
  out.extras = extras_from_json(object);
  return out;
}

std::vector<FileItem> files_from_json(const json& object, const char* key) {
  std::vector<FileItem> out;
  for (const auto& entry : list(object, key)) {
    require_object(entry, key);
    FileItem item;
    item.folder = bool_member(entry, "folder");
    item.source = text(entry, "source");
    item.destination = text(entry, "destination");
    item.has_destination = bool_member(entry, "hasDestination");
    item.always_install = bool_member(entry, "alwaysInstall");
    item.install_if_usable = bool_member(entry, "installIfUsable");
    if (const auto* priority = member(entry, "priority")) item.priority = json_int(*priority).value_or(0);
    item.extras = extras_from_json(entry);
    out.push_back(std::move(item));
  }
  return out;
}

Plugin plugin_from_json(const json& object) {
  require_object(object, "plugin");
  Plugin out;
  out.name = text(object, "name");
  out.description = text(object, "description");
  out.image = text(object, "image");
  out.files = files_from_json(object, "files");
  for (const auto& entry : list(object, "flags")) {
    require_object(entry, "flags");
    out.flags.push_back(Flag{text(entry, "name"), text(entry, "value")});
  }
  if (const auto* descriptor = member(object, "typeDescriptor")) {
    require_object(*descriptor, "typeDescriptor");
    auto& target = out.type_descriptor;
    target.dynamic = bool_member(*descriptor, "dynamic");
    target.type = text(*descriptor, "type", "Optional");
    target.default_type = text(*descriptor, "defaultType", "Optional");
    for (const auto& pattern : list(*descriptor, "patterns")) {
      require_object(pattern, "patterns");
      TypePattern entry;
      if (const auto* when = member(pattern, "when")) entry.when = dependency_from_json(*when, 0);
      entry.type = text(pattern, "type", "Optional");
      target.patterns.push_back(std::move(entry));
    }
    target.extras = extras_from_json(*descriptor);
  }
  out.extras = extras_from_json(object);
  return out;
}

ModuleConfig module_from_json(const json& object) {
  ModuleConfig out;
  out.module_name = text(object, "moduleName");
  out.name_position = text(object, "namePosition");
  out.name_colour = text(object, "nameColour");
  if (const auto* image = member(object, "moduleImage")) {
    require_object(*image, "moduleImage");
    ModuleImage entry;
    entry.path = text(*image, "path");
    entry.show_image = text(*image, "showImage");
    entry.show_fade = text(*image, "showFade");
    entry.height = text(*image, "height");
    entry.extras = extras_from_json(*image);
    out.module_image = std::move(entry);
  }
  if (const auto* dependencies = member(object, "moduleDependencies")) {
    out.module_dependencies = dependency_from_json(*dependencies, 0);
  }
  out.required_files = files_from_json(object, "requiredFiles");
  out.step_order = text(object, "stepOrder", "Explicit");
  for (const auto& step_json : list(object, "steps")) {
    require_object(step_json, "steps");
    Step step;
    step.name = text(step_json, "name");
    if (const auto* visible = member(step_json, "visible")) step.visible = dependency_from_json(*visible, 0);
    step.order = text(step_json, "order", "Explicit");
    for (const auto& group_json : list(step_json, "groups")) {
      require_object(group_json, "groups");
      Group group;
      group.name = text(group_json, "name");
      group.type = text(group_json, "type", "SelectAny");
      group.order = text(group_json, "order", "Explicit");
      for (const auto& plugin_json : list(group_json, "plugins")) group.plugins.push_back(plugin_from_json(plugin_json));
      group.extras = extras_from_json(group_json);
      step.groups.push_back(std::move(group));
    }
    step.extras = extras_from_json(step_json);
    out.steps.push_back(std::move(step));
  }
  for (const auto& install_json : list(object, "conditionalInstalls")) {
    require_object(install_json, "conditionalInstalls");
    ConditionalInstall install;
    if (const auto* when = member(install_json, "when")) install.when = dependency_from_json(*when, 0);
    install.files = files_from_json(install_json, "files");
    install.extras = extras_from_json(install_json);
    out.conditional_installs.push_back(std::move(install));
  }
  out.extras = extras_from_json(object);
  return out;
}

Info info_from_json(const json& object) {
  Info out;
  out.name = text(object, "name");
  out.author = text(object, "author");
  out.version = text(object, "version");
  out.website = text(object, "website");
  out.description = text(object, "description");
  for (const auto& entry : list(object, "groups")) {
    if (entry.is_string()) out.groups.push_back(entry.get<std::string>());
  }
  out.extras = extras_from_json(object);
  return out;
}

Encoding encoding_from_json(const json& object, const char* key) {
  return text(object, key) == "utf-16" ? Encoding::utf16 : Encoding::utf8;
}

const char* encoding_name(Encoding encoding) { return encoding == Encoding::utf16 ? "utf-16" : "utf-8"; }

}  // namespace

json to_json(const Dependency& value) {
  json out{{"kind", value.kind}, {"name", value.name}, {"value", value.value}, {"op", value.op},
           {"children", map_array(value.children, [](const Dependency& child) { return to_json(child); })}};
  return with_extras(std::move(out), value.extras);
}

json to_json(const ModuleConfig& value) {
  const auto installs = map_array(value.conditional_installs, [](const ConditionalInstall& install) {
    return with_extras(json{{"when", to_json(install.when)}, {"files", files_to_json(install.files)}}, install.extras);
  });
  json image = nullptr;
  if (value.module_image) {
    image = with_extras(json{{"path", value.module_image->path},
                             {"showImage", value.module_image->show_image},
                             {"showFade", value.module_image->show_fade},
                             {"height", value.module_image->height}},
                        value.module_image->extras);
  }
  json out{{"moduleName", value.module_name},
           {"namePosition", value.name_position},
           {"nameColour", value.name_colour},
           {"moduleImage", std::move(image)},
           {"moduleDependencies", value.module_dependencies ? to_json(*value.module_dependencies) : json(nullptr)},
           {"requiredFiles", files_to_json(value.required_files)},
           {"stepOrder", value.step_order},
           {"steps", map_array(value.steps, step_to_json)},
           {"conditionalInstalls", installs}};
  return with_extras(std::move(out), value.extras);
}

json to_json(const Info& value) {
  json out{{"name", value.name},
           {"author", value.author},
           {"version", value.version},
           {"website", value.website},
           {"description", value.description},
           {"groups", value.groups}};
  return with_extras(std::move(out), value.extras);
}

json to_json(const Finding& value) {
  return json{{"severity", value.severity}, {"code", value.code}, {"path", value.path}, {"message", value.message}};
}

json to_json(const FomodDocument& value) {
  return json{{"info", value.info ? to_json(*value.info) : json(nullptr)},
              {"module", value.config ? to_json(*value.config) : json(nullptr)},
              {"infoEncoding", encoding_name(value.info_encoding)},
              {"moduleEncoding", encoding_name(value.module_encoding)}};
}

Result<FomodDocument> document_from_json(const json& input) {
  try {
    json parsed;
    const json* root = &input;
    if (input.is_string()) {
      parsed = json::parse(input.get<std::string>(), nullptr, false);
      if (parsed.is_discarded()) return std::unexpected(FomodError{"InvalidDocument", "The document is not valid JSON"});
      root = &parsed;
    }
    if (!root->is_object()) return std::unexpected(FomodError{"InvalidDocument", "The document must be a JSON object"});
    FomodDocument out;
    if (const auto* info = member(*root, "info")) out.info = info_from_json(require_object(*info, "info"));
    if (const auto* config = member(*root, "module")) out.config = module_from_json(require_object(*config, "module"));
    out.info_encoding = encoding_from_json(*root, "infoEncoding");
    out.module_encoding = encoding_from_json(*root, "moduleEncoding");
    return out;
  } catch (const std::exception& ex) {
    return std::unexpected(FomodError{"InvalidDocument", ex.what()});
  }
}

}  // namespace fo4::fomod
