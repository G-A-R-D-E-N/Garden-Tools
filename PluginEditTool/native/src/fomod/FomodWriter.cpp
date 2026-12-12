#include <fo4ide/fomod/Fomod.hpp>

#include <algorithm>
#include <string>
#include <string_view>
#include <utility>

namespace fo4ide::fomod {
namespace {

using xml::Element;

constexpr std::string_view kSchemaLocation = "http://qconsulting.ca/fo3/ModConfig5.0.xsd";

Element make(std::string name, std::vector<std::pair<std::string, std::string>> attributes = {}, std::string text = {}) {
    Element out;
    out.name = std::move(name);
    out.attributes = std::move(attributes);
    out.text = std::move(text);
    return out;
}

void setAttribute(Element& element, std::string key, const std::string& value) {
    element.attributes.emplace_back(std::move(key), value);
}

void appendExtras(Element& element, const Extras& extras) {
    for (const auto& [key, value] : extras.attributes) element.attributes.emplace_back(key, value);
    for (const auto& child : extras.elements) element.children.push_back(child);
}

Element dependencyNode(const Dependency& dependency, std::string name) {
    Element out;
    if (dependency.kind == "file") {
        out = make("fileDependency", {{"file", dependency.name}, {"state", dependency.value}});
    } else if (dependency.kind == "flag") {
        out = make("flagDependency", {{"flag", dependency.name}, {"value", dependency.value}});
    } else if (dependency.kind == "game" || dependency.kind == "fomm") {
        out = make(dependency.kind == "game" ? "gameDependency" : "fommDependency", {{"version", dependency.value}});
    } else {
        out = make(std::move(name), {{"operator", dependency.op.empty() ? std::string("And") : dependency.op}});
        for (const auto& child : dependency.children) out.children.push_back(dependencyNode(child, "dependencies"));
    }
    appendExtras(out, dependency.extras);
    return out;
}

Element dependencyElement(const Dependency& dependency, std::string name) {
    const bool leaf = dependency.kind == "file" || dependency.kind == "flag" || dependency.kind == "game" ||
                      dependency.kind == "fomm";
    if (!leaf) return dependencyNode(dependency, std::move(name));
    Element wrapper = make(std::move(name), {{"operator", "And"}});
    wrapper.children.push_back(dependencyNode(dependency, {}));
    return wrapper;
}

Element filesElement(std::string name, const std::vector<FileItem>& items) {
    Element out = make(std::move(name));
    for (const auto& item : items) {
        Element entry = make(item.folder ? "folder" : "file");
        setAttribute(entry, "source", item.source);
        if (item.hasDestination || !item.destination.empty()) setAttribute(entry, "destination", item.destination);
        if (item.alwaysInstall) setAttribute(entry, "alwaysInstall", "true");
        if (item.installIfUsable) setAttribute(entry, "installIfUsable", "true");
        if (item.priority != 0) setAttribute(entry, "priority", std::to_string(item.priority));
        appendExtras(entry, item.extras);
        out.children.push_back(std::move(entry));
    }
    return out;
}

Element typeDescriptorElement(const TypeDescriptor& descriptor) {
    Element out = make("typeDescriptor");
    if (!descriptor.dynamic) {
        out.children.push_back(make("type", {{"name", descriptor.type}}));
    } else {
        Element dynamic = make("dependencyType");
        dynamic.children.push_back(make("defaultType", {{"name", descriptor.defaultType}}));
        Element patterns = make("patterns");
        for (const auto& pattern : descriptor.patterns) {
            Element entry = make("pattern");
            entry.children.push_back(dependencyElement(pattern.when, "dependencies"));
            entry.children.push_back(make("type", {{"name", pattern.type}}));
            patterns.children.push_back(std::move(entry));
        }
        dynamic.children.push_back(std::move(patterns));
        out.children.push_back(std::move(dynamic));
    }
    appendExtras(out, descriptor.extras);
    return out;
}

Element pluginElement(const Plugin& plugin) {
    Element out = make("plugin", {{"name", plugin.name}});
    out.children.push_back(make("description", {}, plugin.description));
    if (!plugin.image.empty()) out.children.push_back(make("image", {{"path", plugin.image}}));
    if (!plugin.files.empty()) out.children.push_back(filesElement("files", plugin.files));
    if (!plugin.flags.empty()) {
        Element flags = make("conditionFlags");
        for (const auto& flag : plugin.flags) flags.children.push_back(make("flag", {{"name", flag.name}}, flag.value));
        out.children.push_back(std::move(flags));
    }
    out.children.push_back(typeDescriptorElement(plugin.typeDescriptor));
    appendExtras(out, plugin.extras);
    return out;
}

Element groupElement(const Group& group) {
    Element out = make("group", {{"name", group.name}, {"type", group.type}});
    Element plugins = make("plugins");
    if (!group.order.empty()) setAttribute(plugins, "order", group.order);
    for (const auto& plugin : group.plugins) plugins.children.push_back(pluginElement(plugin));
    out.children.push_back(std::move(plugins));
    appendExtras(out, group.extras);
    return out;
}

Element stepElement(const Step& step) {
    Element out = make("installStep", {{"name", step.name}});
    if (step.visible) out.children.push_back(dependencyElement(*step.visible, "visible"));
    Element groups = make("optionalFileGroups");
    if (!step.order.empty()) setAttribute(groups, "order", step.order);
    for (const auto& group : step.groups) groups.children.push_back(groupElement(group));
    out.children.push_back(std::move(groups));
    appendExtras(out, step.extras);
    return out;
}

std::string declaration(Encoding encoding) {
    return std::string("<?xml version=\"1.0\" encoding=\"") + (encoding == Encoding::Utf16 ? "UTF-16" : "UTF-8") +
           "\"?>\n";
}

void addText(Element& root, std::string name, const std::string& text) {
    if (text.empty()) return;
    root.children.push_back(make(std::move(name), {}, text));
}

}

std::string writeModuleConfig(const ModuleConfig& config, Encoding encoding) {
    Element root = make("config");
    const bool schemaNamed = std::ranges::any_of(config.extras.attributes, [](const auto& attribute) {
        return attribute.first == "xmlns:xsi" || attribute.first == "xsi:noNamespaceSchemaLocation";
    });
    if (!schemaNamed) {
        setAttribute(root, "xmlns:xsi", "http://www.w3.org/2001/XMLSchema-instance");
        setAttribute(root, "xsi:noNamespaceSchemaLocation", std::string(kSchemaLocation));
    }
    root.attributes.insert(root.attributes.end(), config.extras.attributes.begin(), config.extras.attributes.end());

    Element name = make("moduleName", {}, config.moduleName);
    if (!config.namePosition.empty()) setAttribute(name, "position", config.namePosition);
    if (!config.nameColour.empty()) setAttribute(name, "colour", config.nameColour);
    root.children.push_back(std::move(name));

    if (config.moduleImage) {
        Element image = make("moduleImage", {{"path", config.moduleImage->path}});
        if (!config.moduleImage->showImage.empty()) setAttribute(image, "showImage", config.moduleImage->showImage);
        if (!config.moduleImage->showFade.empty()) setAttribute(image, "showFade", config.moduleImage->showFade);
        if (!config.moduleImage->height.empty()) setAttribute(image, "height", config.moduleImage->height);
        appendExtras(image, config.moduleImage->extras);
        root.children.push_back(std::move(image));
    }
    if (config.moduleDependencies) {
        root.children.push_back(dependencyElement(*config.moduleDependencies, "moduleDependencies"));
    }
    if (!config.requiredFiles.empty()) root.children.push_back(filesElement("requiredInstallFiles", config.requiredFiles));
    if (!config.steps.empty()) {
        Element steps = make("installSteps");
        if (!config.stepOrder.empty()) setAttribute(steps, "order", config.stepOrder);
        for (const auto& step : config.steps) steps.children.push_back(stepElement(step));
        root.children.push_back(std::move(steps));
    }
    if (!config.conditionalInstalls.empty()) {
        Element conditional = make("conditionalFileInstalls");
        Element patterns = make("patterns");
        for (const auto& install : config.conditionalInstalls) {
            Element pattern = make("pattern");
            pattern.children.push_back(dependencyElement(install.when, "dependencies"));
            pattern.children.push_back(filesElement("files", install.files));
            appendExtras(pattern, install.extras);
            patterns.children.push_back(std::move(pattern));
        }
        conditional.children.push_back(std::move(patterns));
        root.children.push_back(std::move(conditional));
    }
    root.children.insert(root.children.end(), config.extras.elements.begin(), config.extras.elements.end());
    return declaration(encoding) + xml::serialize(root);
}

std::string writeInfo(const Info& info, Encoding encoding) {
    Element root = make("fomod");
    root.attributes = info.extras.attributes;
    addText(root, "Name", info.name);
    addText(root, "Author", info.author);
    addText(root, "Version", info.version);
    addText(root, "Website", info.website);
    addText(root, "Description", info.description);
    if (!info.groups.empty()) {
        Element groups = make("Groups");
        for (const auto& group : info.groups) groups.children.push_back(make("element", {}, group));
        root.children.push_back(std::move(groups));
    }
    root.children.insert(root.children.end(), info.extras.elements.begin(), info.extras.elements.end());
    return declaration(encoding) + xml::serialize(root);
}

}
