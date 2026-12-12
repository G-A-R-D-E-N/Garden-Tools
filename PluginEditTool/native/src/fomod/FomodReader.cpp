#include <fo4ide/fomod/Fomod.hpp>

#include <algorithm>
#include <initializer_list>
#include <string>
#include <string_view>

namespace fo4ide::fomod {
namespace {

using xml::Element;

bool contains(std::initializer_list<std::string_view> names, std::string_view name) {
    return std::ranges::find(names, name) != names.end();
}

Extras leftovers(const Element& element, std::initializer_list<std::string_view> attributes,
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

bool parseBool(const Element& element, std::string_view key) {
    const auto* value = element.attribute(key);
    if (value == nullptr) return false;
    const auto text = trimmed(*value);
    return text == "true" || text == "1" || text == "True" || text == "TRUE";
}

int parseInt(const Element& element, std::string_view key) {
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

bool isDependencyName(std::string_view name) {
    return name == "fileDependency" || name == "flagDependency" || name == "gameDependency" ||
           name == "fommDependency" || name == "dependencies";
}

Dependency parseDependency(const Element& element) {
    Dependency out;
    if (element.name == "fileDependency") {
        out.kind = "file";
        out.name = element.attributeOr("file");
        out.value = element.attributeOr("state");
        out.extras = leftovers(element, {"file", "state"}, {});
    } else if (element.name == "flagDependency") {
        out.kind = "flag";
        out.name = element.attributeOr("flag");
        out.value = element.attributeOr("value");
        out.extras = leftovers(element, {"flag", "value"}, {});
    } else if (element.name == "gameDependency" || element.name == "fommDependency") {
        out.kind = element.name == "gameDependency" ? "game" : "fomm";
        out.value = element.attributeOr("version");
        out.extras = leftovers(element, {"version"}, {});
    } else {
        out.kind = "group";
        out.op = element.attributeOr("operator", "And");
        out.extras = leftovers(element, {"operator"},
                               {"fileDependency", "flagDependency", "gameDependency", "fommDependency", "dependencies"});
        for (const auto& child : element.children) {
            if (isDependencyName(child.name)) out.children.push_back(parseDependency(child));
        }
    }
    return out;
}

std::vector<FileItem> parseFiles(const Element* container) {
    std::vector<FileItem> out;
    if (container == nullptr) return out;
    for (const auto& child : container->children) {
        if (child.name != "file" && child.name != "folder") continue;
        FileItem item;
        item.folder = child.name == "folder";
        item.source = child.attributeOr("source");
        item.destination = child.attributeOr("destination");
        item.hasDestination = child.attribute("destination") != nullptr;
        item.alwaysInstall = parseBool(child, "alwaysInstall");
        item.installIfUsable = parseBool(child, "installIfUsable");
        item.priority = parseInt(child, "priority");
        item.extras = leftovers(child, {"source", "destination", "alwaysInstall", "installIfUsable", "priority"}, {});
        out.push_back(std::move(item));
    }
    return out;
}

TypeDescriptor parseTypeDescriptor(const Element* element) {
    TypeDescriptor out;
    if (element == nullptr) return out;
    out.extras = leftovers(*element, {}, {"type", "dependencyType"});
    if (const auto* simple = element->child("type")) {
        out.type = simple->attributeOr("name", "Optional");
        return out;
    }
    const auto* dynamic = element->child("dependencyType");
    if (dynamic == nullptr) return out;
    out.dynamic = true;
    if (const auto* fallback = dynamic->child("defaultType")) out.defaultType = fallback->attributeOr("name", "Optional");
    if (const auto* patterns = dynamic->child("patterns")) {
        for (const auto* pattern : patterns->childrenNamed("pattern")) {
            TypePattern entry;
            if (const auto* when = pattern->child("dependencies")) entry.when = parseDependency(*when);
            if (const auto* type = pattern->child("type")) entry.type = type->attributeOr("name", "Optional");
            out.patterns.push_back(std::move(entry));
        }
    }
    return out;
}

Plugin parsePlugin(const Element& element) {
    Plugin out;
    out.name = element.attributeOr("name");
    out.extras = leftovers(element, {"name"}, {"description", "image", "files", "conditionFlags", "typeDescriptor"});
    if (const auto* description = element.child("description")) out.description = description->text;
    if (const auto* image = element.child("image")) out.image = image->attributeOr("path");
    out.files = parseFiles(element.child("files"));
    if (const auto* flags = element.child("conditionFlags")) {
        for (const auto* flag : flags->childrenNamed("flag")) {
            out.flags.push_back(Flag{flag->attributeOr("name"), trimmed(flag->text)});
        }
    }
    out.typeDescriptor = parseTypeDescriptor(element.child("typeDescriptor"));
    return out;
}

Group parseGroup(const Element& element) {
    Group out;
    out.name = element.attributeOr("name");
    out.type = element.attributeOr("type", "SelectAny");
    out.extras = leftovers(element, {"name", "type"}, {"plugins"});
    if (const auto* plugins = element.child("plugins")) {
        out.order = plugins->attributeOr("order");
        for (const auto* plugin : plugins->childrenNamed("plugin")) out.plugins.push_back(parsePlugin(*plugin));
    } else {
        out.order.clear();
    }
    return out;
}

Step parseStep(const Element& element) {
    Step out;
    out.name = element.attributeOr("name");
    out.extras = leftovers(element, {"name"}, {"visible", "optionalFileGroups"});
    if (const auto* visible = element.child("visible")) out.visible = parseDependency(*visible);
    out.order.clear();
    if (const auto* groups = element.child("optionalFileGroups")) {
        out.order = groups->attributeOr("order");
        for (const auto* group : groups->childrenNamed("group")) out.groups.push_back(parseGroup(*group));
    }
    return out;
}

Result<xml::Document> parseRoot(std::string_view utf8, std::string_view expectedRoot) {
    auto doc = xml::parse(utf8);
    if (!doc) return doc;
    if (doc->root.name != expectedRoot) {
        return std::unexpected(Error{"XmlError", "root element is <" + doc->root.name + ">, expected <" +
                                                     std::string(expectedRoot) + ">"});
    }
    return doc;
}

}

Result<ModuleConfig> parseModuleConfig(std::string_view utf8) {
    auto doc = parseRoot(utf8, "config");
    if (!doc) return std::unexpected(doc.error());
    const auto& root = doc->root;
    ModuleConfig out;
    out.extras = leftovers(root, {}, {"moduleName", "moduleImage", "moduleDependencies", "requiredInstallFiles",
                                      "installSteps", "conditionalFileInstalls"});
    out.stepOrder.clear();
    if (const auto* name = root.child("moduleName")) {
        out.moduleName = trimmed(name->text);
        out.namePosition = name->attributeOr("position");
        out.nameColour = name->attributeOr("colour");
    }
    if (const auto* image = root.child("moduleImage")) {
        ModuleImage entry;
        entry.path = image->attributeOr("path");
        entry.showImage = image->attributeOr("showImage");
        entry.showFade = image->attributeOr("showFade");
        entry.height = image->attributeOr("height");
        entry.extras = leftovers(*image, {"path", "showImage", "showFade", "height"}, {});
        out.moduleImage = std::move(entry);
    }
    if (const auto* dependencies = root.child("moduleDependencies")) out.moduleDependencies = parseDependency(*dependencies);
    out.requiredFiles = parseFiles(root.child("requiredInstallFiles"));
    if (const auto* steps = root.child("installSteps")) {
        out.stepOrder = steps->attributeOr("order");
        for (const auto* step : steps->childrenNamed("installStep")) out.steps.push_back(parseStep(*step));
    }
    if (const auto* conditional = root.child("conditionalFileInstalls")) {
        if (const auto* patterns = conditional->child("patterns")) {
            for (const auto* pattern : patterns->childrenNamed("pattern")) {
                ConditionalInstall entry;
                if (const auto* when = pattern->child("dependencies")) entry.when = parseDependency(*when);
                entry.files = parseFiles(pattern->child("files"));
                entry.extras = leftovers(*pattern, {}, {"dependencies", "files"});
                out.conditionalInstalls.push_back(std::move(entry));
            }
        }
    }
    return out;
}

Result<Info> parseInfo(std::string_view utf8) {
    auto doc = parseRoot(utf8, "fomod");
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

}
