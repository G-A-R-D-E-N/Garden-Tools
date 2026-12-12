#include <fo4ide/fomod/Fomod.hpp>

#include <stdexcept>
#include <string>
#include <utility>

#include <fo4ide/core/JsonInt.hpp>

namespace fo4ide::fomod {
namespace {

using nlohmann::json;

constexpr int kMaxJsonDepth = 64;

template <class T, class F>
json mapArray(const std::vector<T>& items, F&& fn) {
    json out = json::array();
    for (const auto& item : items) out.push_back(fn(item));
    return out;
}

json extrasToJson(const Extras& extras) {
    json out = json::object();
    if (!extras.attributes.empty()) {
        out["extraAttributes"] = mapArray(extras.attributes, [](const auto& entry) {
            return json{{"name", entry.first}, {"value", entry.second}};
        });
    }
    if (!extras.elements.empty()) {
        out["extraXml"] = mapArray(extras.elements, [](const xml::Element& element) { return xml::serialize(element); });
    }
    return out;
}

json withExtras(json target, const Extras& extras) {
    const auto extraObj = extrasToJson(extras);
    for (const auto& [key, value] : extraObj.items()) target[key] = value;
    return target;
}

json fileToJson(const FileItem& item) {
    json out{{"folder", item.folder},
             {"source", item.source},
             {"destination", item.destination},
             {"hasDestination", item.hasDestination},
             {"alwaysInstall", item.alwaysInstall},
             {"installIfUsable", item.installIfUsable},
             {"priority", item.priority}};
    return withExtras(std::move(out), item.extras);
}

json filesToJson(const std::vector<FileItem>& items) { return mapArray(items, fileToJson); }

json descriptorToJson(const TypeDescriptor& descriptor) {
    json out{{"dynamic", descriptor.dynamic},
             {"type", descriptor.type},
             {"defaultType", descriptor.defaultType},
             {"patterns", mapArray(descriptor.patterns, [](const TypePattern& pattern) {
                 return json{{"when", toJson(pattern.when)}, {"type", pattern.type}};
             })}};
    return withExtras(std::move(out), descriptor.extras);
}

json pluginToJson(const Plugin& plugin) {
    json out{{"name", plugin.name},
             {"description", plugin.description},
             {"image", plugin.image},
             {"files", filesToJson(plugin.files)},
             {"flags", mapArray(plugin.flags, [](const Flag& flag) { return json{{"name", flag.name}, {"value", flag.value}}; })},
             {"typeDescriptor", descriptorToJson(plugin.typeDescriptor)}};
    return withExtras(std::move(out), plugin.extras);
}

json groupToJson(const Group& group) {
    json out{{"name", group.name}, {"type", group.type}, {"order", group.order}, {"plugins", mapArray(group.plugins, pluginToJson)}};
    return withExtras(std::move(out), group.extras);
}

json stepToJson(const Step& step) {
    json out{{"name", step.name},
             {"visible", step.visible ? toJson(*step.visible) : json(nullptr)},
             {"order", step.order},
             {"groups", mapArray(step.groups, groupToJson)}};
    return withExtras(std::move(out), step.extras);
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

bool boolMember(const json& object, const char* key) {
    const auto* value = member(object, key);
    return value && value->is_boolean() && value->get<bool>();
}

const json::array_t& list(const json& object, const char* key) {
    static const json::array_t empty;
    const auto* value = member(object, key);
    if (value == nullptr) return empty;
    if (!value->is_array()) throw std::runtime_error(std::string("'") + key + "' must be an array");
    return value->get_ref<const json::array_t&>();
}

Extras extrasFromJson(const json& object) {
    Extras out;
    for (const auto& entry : list(object, "extraAttributes")) {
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

Dependency dependencyFromJson(const json& object, int depth) {
    if (depth > kMaxJsonDepth) throw std::runtime_error("conditions are nested too deeply");
    Dependency out;
    out.kind = text(object, "kind", "group");
    out.name = text(object, "name");
    out.value = text(object, "value");
    out.op = text(object, "op", "And");
    for (const auto& child : list(object, "children")) out.children.push_back(dependencyFromJson(child, depth + 1));
    out.extras = extrasFromJson(object);
    return out;
}

std::vector<FileItem> filesFromJson(const json& object, const char* key) {
    std::vector<FileItem> out;
    for (const auto& entry : list(object, key)) {
        FileItem item;
        item.folder = boolMember(entry, "folder");
        item.source = text(entry, "source");
        item.destination = text(entry, "destination");
        item.hasDestination = boolMember(entry, "hasDestination");
        item.alwaysInstall = boolMember(entry, "alwaysInstall");
        item.installIfUsable = boolMember(entry, "installIfUsable");
        if (const auto* priority = member(entry, "priority")) item.priority = core::jsonInt(*priority).value_or(0);
        item.extras = extrasFromJson(entry);
        out.push_back(std::move(item));
    }
    return out;
}

Plugin pluginFromJson(const json& object) {
    Plugin out;
    out.name = text(object, "name");
    out.description = text(object, "description");
    out.image = text(object, "image");
    out.files = filesFromJson(object, "files");
    for (const auto& entry : list(object, "flags")) out.flags.push_back(Flag{text(entry, "name"), text(entry, "value")});
    if (const auto* descriptor = member(object, "typeDescriptor")) {
        auto& target = out.typeDescriptor;
        target.dynamic = boolMember(*descriptor, "dynamic");
        target.type = text(*descriptor, "type", "Optional");
        target.defaultType = text(*descriptor, "defaultType", "Optional");
        for (const auto& pattern : list(*descriptor, "patterns")) {
            TypePattern entry;
            if (const auto* when = member(pattern, "when")) entry.when = dependencyFromJson(*when, 0);
            entry.type = text(pattern, "type", "Optional");
            target.patterns.push_back(std::move(entry));
        }
        target.extras = extrasFromJson(*descriptor);
    }
    out.extras = extrasFromJson(object);
    return out;
}

ModuleConfig moduleFromJson(const json& object) {
    ModuleConfig out;
    out.moduleName = text(object, "moduleName");
    out.namePosition = text(object, "namePosition");
    out.nameColour = text(object, "nameColour");
    if (const auto* image = member(object, "moduleImage")) {
        ModuleImage entry;
        entry.path = text(*image, "path");
        entry.showImage = text(*image, "showImage");
        entry.showFade = text(*image, "showFade");
        entry.height = text(*image, "height");
        entry.extras = extrasFromJson(*image);
        out.moduleImage = std::move(entry);
    }
    if (const auto* dependencies = member(object, "moduleDependencies")) {
        out.moduleDependencies = dependencyFromJson(*dependencies, 0);
    }
    out.requiredFiles = filesFromJson(object, "requiredFiles");
    out.stepOrder = text(object, "stepOrder", "Explicit");
    for (const auto& stepJson : list(object, "steps")) {
        Step step;
        step.name = text(stepJson, "name");
        if (const auto* visible = member(stepJson, "visible")) step.visible = dependencyFromJson(*visible, 0);
        step.order = text(stepJson, "order", "Explicit");
        for (const auto& groupJson : list(stepJson, "groups")) {
            Group group;
            group.name = text(groupJson, "name");
            group.type = text(groupJson, "type", "SelectAny");
            group.order = text(groupJson, "order", "Explicit");
            for (const auto& pluginJson : list(groupJson, "plugins")) group.plugins.push_back(pluginFromJson(pluginJson));
            group.extras = extrasFromJson(groupJson);
            step.groups.push_back(std::move(group));
        }
        step.extras = extrasFromJson(stepJson);
        out.steps.push_back(std::move(step));
    }
    for (const auto& installJson : list(object, "conditionalInstalls")) {
        ConditionalInstall install;
        if (const auto* when = member(installJson, "when")) install.when = dependencyFromJson(*when, 0);
        install.files = filesFromJson(installJson, "files");
        install.extras = extrasFromJson(installJson);
        out.conditionalInstalls.push_back(std::move(install));
    }
    out.extras = extrasFromJson(object);
    return out;
}

Info infoFromJson(const json& object) {
    Info out;
    out.name = text(object, "name");
    out.author = text(object, "author");
    out.version = text(object, "version");
    out.website = text(object, "website");
    out.description = text(object, "description");
    for (const auto& entry : list(object, "groups")) {
        if (entry.is_string()) out.groups.push_back(entry.get<std::string>());
    }
    out.extras = extrasFromJson(object);
    return out;
}

Encoding encodingFromJson(const json& object, const char* key) {
    return text(object, key) == "utf-16" ? Encoding::Utf16 : Encoding::Utf8;
}

const char* encodingName(Encoding encoding) { return encoding == Encoding::Utf16 ? "utf-16" : "utf-8"; }

}

json toJson(const Dependency& value) {
    json out{{"kind", value.kind}, {"name", value.name}, {"value", value.value}, {"op", value.op},
             {"children", mapArray(value.children, [](const Dependency& child) { return toJson(child); })}};
    return withExtras(std::move(out), value.extras);
}

json toJson(const ModuleConfig& value) {
    const auto installs = mapArray(value.conditionalInstalls, [](const ConditionalInstall& install) {
        return withExtras(json{{"when", toJson(install.when)}, {"files", filesToJson(install.files)}}, install.extras);
    });
    json image = nullptr;
    if (value.moduleImage) {
        image = withExtras(json{{"path", value.moduleImage->path},
                                {"showImage", value.moduleImage->showImage},
                                {"showFade", value.moduleImage->showFade},
                                {"height", value.moduleImage->height}},
                           value.moduleImage->extras);
    }
    json out{{"moduleName", value.moduleName},
             {"namePosition", value.namePosition},
             {"nameColour", value.nameColour},
             {"moduleImage", std::move(image)},
             {"moduleDependencies", value.moduleDependencies ? toJson(*value.moduleDependencies) : json(nullptr)},
             {"requiredFiles", filesToJson(value.requiredFiles)},
             {"stepOrder", value.stepOrder},
             {"steps", mapArray(value.steps, stepToJson)},
             {"conditionalInstalls", installs}};
    return withExtras(std::move(out), value.extras);
}

json toJson(const Info& value) {
    json out{{"name", value.name},
             {"author", value.author},
             {"version", value.version},
             {"website", value.website},
             {"description", value.description},
             {"groups", value.groups}};
    return withExtras(std::move(out), value.extras);
}

json toJson(const Finding& value) {
    return json{{"severity", value.severity}, {"code", value.code}, {"path", value.path}, {"message", value.message}};
}

json toJson(const FomodDocument& value) {
    return json{{"info", value.info ? toJson(*value.info) : json(nullptr)},
                {"module", value.config ? toJson(*value.config) : json(nullptr)},
                {"infoEncoding", encodingName(value.infoEncoding)},
                {"moduleEncoding", encodingName(value.moduleEncoding)}};
}

Result<FomodDocument> documentFromJson(const json& input) {
    try {
        json parsed;
        const json* root = &input;
        if (input.is_string()) {
            parsed = json::parse(input.get<std::string>(), nullptr, false);
            if (parsed.is_discarded()) return std::unexpected(Error{"InvalidDocument", "The document is not valid JSON"});
            root = &parsed;
        }
        if (!root->is_object()) return std::unexpected(Error{"InvalidDocument", "The document must be a JSON object"});
        FomodDocument out;
        if (const auto* info = member(*root, "info")) out.info = infoFromJson(*info);
        if (const auto* config = member(*root, "module")) out.config = moduleFromJson(*config);
        out.infoEncoding = encodingFromJson(*root, "infoEncoding");
        out.moduleEncoding = encodingFromJson(*root, "moduleEncoding");
        return out;
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"InvalidDocument", ex.what()});
    }
}

}
