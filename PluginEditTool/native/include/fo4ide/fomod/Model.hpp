#pragma once

#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <fo4ide/fomod/Xml.hpp>

namespace fo4ide::fomod {

struct Extras {
    std::vector<std::pair<std::string, std::string>> attributes;
    std::vector<xml::Element> elements;

    bool empty() const { return attributes.empty() && elements.empty(); }
};

// Invariant: kind must be file, flag, game, fomm or group; only a group uses children and op.
struct Dependency {
    std::string kind{"group"};
    std::string name;
    std::string value;
    std::string op{"And"};
    std::vector<Dependency> children;
    Extras extras;
};

struct FileItem {
    bool folder{false};
    std::string source;
    std::string destination;
    bool hasDestination{false};
    bool alwaysInstall{false};
    bool installIfUsable{false};
    int priority{0};
    Extras extras;
};

struct Flag {
    std::string name;
    std::string value;
};

struct TypePattern {
    Dependency when;
    std::string type{"Optional"};
};

struct TypeDescriptor {
    bool dynamic{false};
    std::string type{"Optional"};
    std::string defaultType{"Optional"};
    std::vector<TypePattern> patterns;
    Extras extras;
};

struct Plugin {
    std::string name;
    std::string description;
    std::string image;
    std::vector<FileItem> files;
    std::vector<Flag> flags;
    TypeDescriptor typeDescriptor;
    Extras extras;
};

struct Group {
    std::string name;
    std::string type{"SelectAny"};
    std::string order{"Explicit"};
    std::vector<Plugin> plugins;
    Extras extras;
};

struct Step {
    std::string name;
    std::optional<Dependency> visible;
    std::string order{"Explicit"};
    std::vector<Group> groups;
    Extras extras;
};

struct ConditionalInstall {
    Dependency when;
    std::vector<FileItem> files;
    Extras extras;
};

struct ModuleImage {
    std::string path;
    std::string showImage;
    std::string showFade;
    std::string height;
    Extras extras;
};

struct ModuleConfig {
    std::string moduleName;
    std::string namePosition;
    std::string nameColour;
    std::optional<ModuleImage> moduleImage;
    std::optional<Dependency> moduleDependencies;
    std::vector<FileItem> requiredFiles;
    std::string stepOrder{"Explicit"};
    std::vector<Step> steps;
    std::vector<ConditionalInstall> conditionalInstalls;
    Extras extras;
};

struct Info {
    std::string name;
    std::string author;
    std::string version;
    std::string website;
    std::string description;
    std::vector<std::string> groups;
    Extras extras;
};

enum class Encoding { Utf8, Utf16 };

struct FomodDocument {
    std::optional<Info> info;
    std::optional<ModuleConfig> config;
    Encoding infoEncoding{Encoding::Utf8};
    Encoding moduleEncoding{Encoding::Utf8};
};

struct Finding {
    std::string severity;
    std::string code;
    std::string path;
    std::string message;
};

}
