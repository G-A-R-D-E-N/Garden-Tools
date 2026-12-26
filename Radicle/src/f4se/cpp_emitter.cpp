#include "fo4/f4se/type_map.hpp"
#include <cctype>
#include <string_view>
#include <algorithm>

namespace fo4::f4se {

std::string CppEmitter::emitHeader(const PluginBinding& plugin,
                                   const ModuleBinding& module) const {
    std::string text;
    text += "#pragma once\n\n";
    text += "class VirtualMachine;\n\n";

    if (!module.structs.empty()) {
        text += "#include \"f4se/PapyrusStruct.h\"\n\n";
        for (const auto& declared : module.structs) {
            text += "DECLARE_EXTERN_STRUCT(" + declared.name + ")\n";
        }
        text += '\n';
    }

    text += "namespace " + namespaceOf(plugin, module) + "\n";
    text += "{\n";
    text += "\tvoid RegisterFuncs(VirtualMachine * vm);\n";
    text += "}\n";
    return text;
}

std::string CppEmitter::emitSource(const PluginBinding& plugin,
                                   const ModuleBinding& module) const {
    const auto ns = namespaceOf(plugin, module);

    std::vector<CppTypeRef> types;
    for (const auto& native : module.natives) {
        for (auto& type : typesOf(native)) types.push_back(std::move(type));
    }
    for (const auto& declared : module.structs) {
        for (const auto& member : declared.members) {
            if (const auto cpp = cppOf(member.type, member.isUnsigned)) {
                types.push_back(*cpp);
            }
        }
    }

    std::string text;
    text += "#include \"" + headerFileName(plugin, module) + "\"\n\n";
    for (const auto& include : map_.requiredIncludesFor(types)) {
        text += "#include \"" + include + "\"\n";
    }
    text += '\n';

    text += "#ifndef " + std::string(kAllowStubsMacro) + "\n";
    text += "#define " + std::string(kUnimplementedMacro) + "(name) \\\n";
    text += "\tstatic_assert(false, \"F4SE binding '\" name \"' has no implementation. \" \\\n";
    text += "\t\t\"Write one, or define " + std::string(kAllowStubsMacro) +
            " to build without it.\")\n";
    text += "#else\n";
    text += "#define " + std::string(kUnimplementedMacro) + "(name) ((void)0)\n";
    text += "#endif\n\n";

    text += "namespace " + ns + "\n{\n";

    for (const auto& declared : module.structs) {
        text += "\tDECLARE_STRUCT(" + declared.name + ", \"" + declared.ownerScript + "\")\n";
    }
    if (!module.structs.empty()) text += '\n';

    for (const auto& native : module.natives) {
        text += stubFor(native);
        text += '\n';
    }

    text += "}\n\n";
    text += registerFuncsFor(ns, module);
    return text;
}

std::string CppEmitter::stubFor(const NativeBinding& native) const {
    std::string text;
    text += '\t';
    text += signatureOf(native);
    text += '\n';
    text += "\t{\n";
    text += "\t\t" + RegionMerge::begin(native.functionName) + "\n";
    text += "\t\t" + std::string(kUnimplementedMacro) + "(\"" + native.papyrusClass + "." +
            native.functionName + "\");\n";

    if (const auto returnStatement = returnStatementFor(native)) {
        text += "\t\t" + *returnStatement + "\n";
    }

    text += "\t\t" + RegionMerge::end(native.functionName) + "\n";
    text += "\t}\n";
    return text;
}

std::string CppEmitter::signatureOf(const NativeBinding& native) const {
    const auto returnType = cppOf(native.returnType, native.returnUnsigned);
    const auto returnText = returnType ? returnType->format() : std::string("void");

    std::vector<std::string> parameters;
    if (native.isGlobal()) {
        parameters.push_back(std::string(F4SETypeMap::kStaticFunctionTag) + " * base");
    } else {
        parameters.push_back(native.cppBaseType + " * " + receiverNameFor(native));
    }
    for (const auto& parameter : native.parameters) {
        const auto type = cppOf(parameter.type, parameter.isUnsigned);
        parameters.push_back((type ? type->format() : std::string("void")) + " " +
                             parameter.name);
    }

    std::string text = returnText + " " + native.functionName + "(";
    for (std::size_t i = 0; i < parameters.size(); i++) {
        if (i != 0) text += ", ";
        text += parameters[i];
    }
    text += ")";
    return text;
}

std::optional<std::string> CppEmitter::returnStatementFor(const NativeBinding& native) const {
    const auto type = cppOf(native.returnType, native.returnUnsigned);
    if (!type || type->name == "void") return std::nullopt;
    return "return " + type->format() + "();";
}

std::string CppEmitter::registerFuncsFor(const std::string& ns,
                                         const ModuleBinding& module) const {
    std::string text;
    text += "void " + ns + "::RegisterFuncs(VirtualMachine * vm)\n";
    text += "{\n";

    for (const auto& native : module.natives) {
        const auto returnType = cppOf(native.returnType, native.returnUnsigned)
                                    ? *cppOf(native.returnType, native.returnUnsigned)
                                    : CppTypeRef("void");
        std::vector<CppTypeRef> parameters;
        for (const auto& parameter : native.parameters) {
            parameters.push_back(cppOf(parameter.type, parameter.isUnsigned)
                                     ? *cppOf(parameter.type, parameter.isUnsigned)
                                     : CppTypeRef("void"));
        }

        const auto instantiation = F4SETypeMap::templateInstantiation(
            native.isLatent, native.arity(), native.cppBaseType, returnType, parameters);

        text += "\tvm->RegisterFunction(\n";
        text += "\t\tnew " + instantiation + "(\"" + native.functionName + "\", \"" +
                native.papyrusClass + "\", " + ns + "::" + native.functionName + ", vm));\n";
    }

    std::vector<const NativeBinding*> flagged;
    for (const auto& native : module.natives) {
        if (native.noWait) flagged.push_back(&native);
    }
    if (!flagged.empty()) {
        text += '\n';
        for (const auto* native : flagged) {
            text += "\tvm->SetFunctionFlags(\"" + native->papyrusClass + "\", \"" +
                    native->functionName + "\", IFunction::kFunctionFlag_NoWait);\n";
        }
    }

    text += "}\n";
    return text;
}

std::string CppEmitter::emitRegistrationsHeader(const PluginBinding& plugin) const {
    (void)plugin;
    return "#pragma once\n\nclass VirtualMachine;\n\nbool RegisterAllFuncs(VirtualMachine * vm);\n";
}

std::string CppEmitter::emitRegistrationsSource(const PluginBinding& plugin) const {
    std::string text;
    text += "#include \"" + plugin.name + "Registrations.h\"\n\n";
    text += "#include \"f4se/PapyrusVM.h\"\n";
    for (const auto& module : plugin.modules) {
        text += "#include \"" + headerFileName(plugin, module) + "\"\n";
    }
    text += '\n';

    text += "bool RegisterAllFuncs(VirtualMachine * vm)\n{\n";
    for (const auto& module : plugin.modules) {
        text += "\t" + namespaceOf(plugin, module) + "::RegisterFuncs(vm);\n";
    }
    text += "\treturn true;\n}\n";
    return text;
}

std::string CppEmitter::namespaceOf(const PluginBinding& plugin, const ModuleBinding& module) {
    (void)plugin;
    return module.cppNamespace.empty()
               ? "papyrus" + plugin.name + module.name
               : module.cppNamespace;
}

std::string CppEmitter::baseFileName(const PluginBinding& plugin, const ModuleBinding& module) {
    (void)module;
    return "Papyrus" + plugin.name + module.name;
}

std::string CppEmitter::headerFileName(const PluginBinding& plugin, const ModuleBinding& module) {
    return baseFileName(plugin, module) + ".h";
}

std::string CppEmitter::sourceFileName(const PluginBinding& plugin, const ModuleBinding& module) {
    return baseFileName(plugin, module) + ".cpp";
}

std::string CppEmitter::receiverNameFor(const NativeBinding& native) {
    auto name = native.cppBaseType;
    const auto colon = name.rfind(':');
    if (colon != std::string::npos) name = name.substr(colon + 1);
    if (name.empty()) return "self";

    name[0] = static_cast<char>(std::tolower(static_cast<unsigned char>(name[0])));
    return name == "base" ? "self" : name;
}

std::optional<CppTypeRef> CppEmitter::cppOf(const PapyrusTypeText& type,
                                            bool isUnsigned) const {
    std::optional<CppTypeRef> cpp;
    if (!map_.tryToCpp(type, isUnsigned, cpp, nullptr)) return std::nullopt;
    return cpp;
}

std::vector<CppTypeRef> CppEmitter::typesOf(const NativeBinding& native) const {
    std::vector<CppTypeRef> out;
    if (const auto returnType = cppOf(native.returnType, native.returnUnsigned)) {
        out.push_back(*returnType);
    }
    for (const auto& parameter : native.parameters) {
        if (const auto type = cppOf(parameter.type, parameter.isUnsigned)) {
            out.push_back(*type);
        }
    }
    return out;
}

}


// --- merged from plugin_emitter.cpp ---
namespace fo4::f4se {

namespace {

std::string escapeCppString(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const unsigned char ch : text) {
        switch (ch) {
            case '\\': out += "\\\\"; break;
            case '"': out += "\\\""; break;
            case '\n': out += "\\n"; break;
            case '\r': out += "\\r"; break;
            case '\t': out += "\\t"; break;
            default:
                if (ch < 0x20 || ch == 0x7F) {
                    static constexpr char kHex[] = "0123456789ABCDEF";
                    out += "\\x";
                    out.push_back(kHex[(ch >> 4) & 0x0F]);
                    out.push_back(kHex[ch & 0x0F]);
                } else {
                    out.push_back(static_cast<char>(ch));
                }
                break;
        }
    }
    return out;
}

}

std::string PluginEmitter::emitMain(const PluginBinding& plugin) const {
    return plugin.target == F4SETarget::Ng_0_7_8 ? emitNgMain(plugin) : emitOgMain(plugin);
}

std::string PluginEmitter::emitOgMain(const PluginBinding& plugin) const {
    std::string text;
    appendCommonTop(text, plugin);

    text += "extern \"C\"\n{\n";
    text += "\tbool F4SEPlugin_Query(const F4SEInterface * f4se, PluginInfo * info)\n\t{\n";
    text += "\t\tinfo->infoVersion = PluginInfo::kInfoVersion;\n";
    text += "\t\tinfo->name = \"" + escapeCppString(plugin.name) + "\";\n";
    text += "\t\tinfo->version = " + versionLiteral(plugin) + ";\n\n";
    text += "\t\tg_pluginHandle = f4se->GetPluginHandle();\n\n";
    text += "\t\tif (f4se->isEditor)\n\t\t{\n";
    text += "\t\t\t_MESSAGE(\"loaded in editor, marking as incompatible\");\n";
    text += "\t\t\treturn false;\n\t\t}\n\n";
    text += "\t\tif (f4se->runtimeVersion != " + std::string(kOgRuntimeVersion) +
            ")\n\t\t{\n";
    text += "\t\t\t_MESSAGE(\"unsupported runtime version %08X\", f4se->runtimeVersion);\n";
    text += "\t\t\treturn false;\n\t\t}\n\n";
    text += "\t\treturn true;\n\t}\n\n";

    appendLoad(text, plugin);
    text += "}\n";
    return text;
}

std::string PluginEmitter::emitNgMain(const PluginBinding& plugin) const {
    std::string text;
    appendCommonTop(text, plugin);

    text += "extern \"C\"\n{\n";
    text += "\t__declspec(dllexport) F4SEPluginVersionData F4SEPlugin_Version =\n\t{\n";
    text += "\t\tF4SEPluginVersionData::kVersion,\n";
    text += "\t\t" + versionLiteral(plugin) + ",\n";
    text += "\t\t\"" + escapeCppString(plugin.name) + "\",\n";
    text += "\t\t\"" + escapeCppString(plugin.author) + "\",\n";
    text += "\t\t\"\",\n";
    text += "\t\tF4SEPluginVersionData::kAddressIndependence_Signatures,\n";
    text += "\t\tF4SEPluginVersionData::kStructureIndependence_NoStructs,\n";
    text += "\t\t{ 0 },\n";
    text += "\t\t0,\n";
    text += "\t\t0, 0,\n";
    text += "\t\t{ 0 }\n";
    text += "\t};\n\n";

    appendLoad(text, plugin);
    text += "}\n";
    return text;
}

void PluginEmitter::appendCommonTop(std::string& text, const PluginBinding& plugin) {
    text += "#include \"f4se/PluginAPI.h\"\n";
    text += "#include \"f4se_common/f4se_version.h\"\n";
    text += "#include \"f4se/PapyrusVM.h\"\n\n";
    text += "#include \"" + plugin.name + "Registrations.h\"\n\n";
    text += "static PluginHandle g_pluginHandle = kPluginHandle_Invalid;\n";
    text += "static F4SEPapyrusInterface * g_papyrus = nullptr;\n";
    if (!plugin.messages.empty()) {
        text += "static F4SEMessagingInterface * g_messaging = nullptr;\n";
    }
    text += '\n';

    if (plugin.messages.empty()) return;

    for (const auto& subscription : plugin.messages) {
        text += "void " + subscription.handlerName +
                "(F4SEMessagingInterface::Message * message);\n";
    }
    text += '\n';

    text += "static void OnF4SEMessage(F4SEMessagingInterface::Message * message)\n{\n";
    text += "\tswitch (message->type)\n\t{\n";
    for (const auto& subscription : plugin.messages) {
        text += "\tcase F4SEMessagingInterface::" + subscription.messageName + ":\n";
        text += "\t\t" + subscription.handlerName + "(message);\n";
        text += "\t\tbreak;\n";
    }
    text += "\tdefault:\n\t\tbreak;\n\t}\n}\n\n";
}

void PluginEmitter::appendLoad(std::string& text, const PluginBinding& plugin) {
    text += "\tbool F4SEPlugin_Load(const F4SEInterface * f4se)\n\t{\n";
    text += "\t\tg_pluginHandle = f4se->GetPluginHandle();\n\n";
    text += "\t\tg_papyrus = (F4SEPapyrusInterface *)f4se->QueryInterface(kInterface_Papyrus);\n";
    text += "\t\tif (!g_papyrus || !g_papyrus->Register(RegisterAllFuncs))\n\t\t{\n";
    text += "\t\t\t_MESSAGE(\"could not register Papyrus functions\");\n";
    text += "\t\t\treturn false;\n\t\t}\n";

    if (!plugin.messages.empty()) {
        text += '\n';
        text += "\t\tg_messaging = (F4SEMessagingInterface *)f4se->QueryInterface(kInterface_Messaging);\n";
        text += "\t\tif (g_messaging)\n";
        text += "\t\t\tg_messaging->RegisterListener(g_pluginHandle, \"F4SE\", OnF4SEMessage);\n";
    }

    text += "\n\t\t";
    text += RegionMerge::begin("F4SEPlugin_Load");
    text += "\n\t\t";
    text += RegionMerge::end("F4SEPlugin_Load");
    text += "\n\n\t\treturn true;\n\t}\n";
}

std::string PluginEmitter::versionLiteral(const PluginBinding& plugin) {
    return "MAKE_EXE_VERSION(" + std::to_string(plugin.versionMajor) + ", " +
           std::to_string(plugin.versionMinor) + ", " + std::to_string(plugin.versionPatch) + ")";
}

std::string PluginEmitter::emitCMakeLists(const PluginBinding& plugin) const {
    std::string text;
    text += "cmake_minimum_required(VERSION 3.21)\n\n";
    text += "project(" + plugin.name + " VERSION " + std::to_string(plugin.versionMajor) + "." +
            std::to_string(plugin.versionMinor) + "." + std::to_string(plugin.versionPatch) +
            " LANGUAGES CXX)\n\n";
    text += "set(CMAKE_CXX_STANDARD 17)\n";
    text += "set(CMAKE_CXX_STANDARD_REQUIRED ON)\n";
    text += "set(CMAKE_MSVC_RUNTIME_LIBRARY \"MultiThreaded$<$<CONFIG:Debug>:Debug>\")\n\n";
    text += "find_package(common REQUIRED CONFIG)\n";
    text += "find_package(f4se REQUIRED CONFIG)\n\n";
    text += "add_library(" + plugin.name + " SHARED\n";
    text += "\tsrc/main.cpp\n";
    for (const auto& module : plugin.modules) {
        text += "\tsrc/" + CppEmitter::sourceFileName(plugin, module) + "\n";
    }
    text += "\tsrc/" + plugin.name + "Registrations.cpp\n";
    text += ")\n\n";
    text += "target_include_directories(" + plugin.name + " PRIVATE src)\n";
    text += "target_link_libraries(" + plugin.name + " PRIVATE common::common f4se::f4se)\n";
    return text;
}

std::string PluginEmitter::emitReadme(const PluginBinding& plugin) const {
    const auto target = plugin.target == F4SETarget::Ng_0_7_8
                            ? std::string(
                                  "F4SE 0.7.x and later. The plugin exports F4SEPluginVersionData.")
                            : std::string(
                                  "runtime 1.10.163. The plugin exports F4SEPlugin_Query.");

    std::string text;
    text += "# " + plugin.name + "\n\n";
    text += "Generated by FO4IDE from a binding graph. Regenerating overwrites every file\n";
    text += "here except the text between the body markers, which is preserved.\n\n";
    text += "Target: " + target + "\n\n";
    text += "## Building\n\n";
    text += "F4SE builds as two installed packages. From a directory beside this one:\n\n";
    text += "```\n";
    text += "git clone https://github.com/ianpatt/common\n";
    text += "git clone https://github.com/ianpatt/f4se\n";
    text += "cmake -B common/build -S common -DCMAKE_INSTALL_PREFIX=extern\n";
    text += "cmake --build common/build --config Release --target install\n";
    text += "cmake -B f4se/build -S f4se -DCMAKE_INSTALL_PREFIX=extern -DCMAKE_PREFIX_PATH=extern\n";
    text += "cmake --build f4se/build --config Release --target install\n";
    text += "```\n\n";
    text += "Then build this plugin against that prefix:\n\n";
    text += "```\n";
    text += "cmake -B build -S . -DCMAKE_PREFIX_PATH=extern\n";
    text += "cmake --build build --config Release\n";
    text += "```\n\n";
    text += "## Function bodies\n\n";
    text += "Every native is emitted as a stub guarded by `" +
            std::string(CppEmitter::kUnimplementedMacro) +
            "`, which\n";
    text += "fails the build until an implementation is written. Write it between the\n";
    text += "`#pragma region FO4IDE_BODY` and `#pragma endregion FO4IDE_BODY` markers; that text survives regeneration. To build\n";
    text += "with stubs still in place, define `" + std::string(CppEmitter::kAllowStubsMacro) +
            "`.\n";
    return text;
}

}


// --- merged from papyrus_header_emitter.cpp ---
namespace fo4::f4se {

namespace {

bool hasNonSpace(const std::string& text) {
    for (const auto ch : text) {
        if (!std::isspace(static_cast<unsigned char>(ch))) return true;
    }
    return false;
}

bool isNone(const PapyrusTypeText& type) {
    return !type.isArray && CiEqual{}(type.name, "None");
}

}

PapyrusHeaderEmitter::PapyrusHeaderEmitter(const PluginBinding* plugin) {
    if (plugin == nullptr) return;
    for (const auto* declared : plugin->allStructs()) {
        structOwners_[declared->name] = declared->ownerScript;
    }
}

std::string PapyrusHeaderEmitter::emit(const PluginBinding& plugin,
                                       const ModuleBinding& module) const {
    (void)plugin;
    std::string text;
    text += headerLineFor(module);
    text += '\n';

    if (!module.structs.empty()) {
        for (const auto& declared : module.structs) {
            text += '\n';
            text += "struct " + declared.name + "\n";
            for (const auto& member : declared.members) {
                text += "\t" + typeTextFor(member.type, module) + " " + member.name + "\n";
            }
            text += "endstruct\n";
        }
    }

    std::vector<const NativeBinding*> natives;
    for (const auto& native : module.natives) {
        if (CiEqual{}(native.papyrusClass, module.scriptName)) natives.push_back(&native);
    }

    if (!natives.empty()) text += '\n';
    for (const auto* native : natives) {
        text += declarationFor(*native, module);
        text += '\n';
    }

    return text;
}

std::string PapyrusHeaderEmitter::headerLineFor(const ModuleBinding& module) {
    std::string line = "Scriptname " + module.scriptName;
    if (module.extends && hasNonSpace(*module.extends)) {
        line += " extends " + *module.extends;
    }
    line += " Native Hidden";
    return line;
}

std::string PapyrusHeaderEmitter::declarationFor(const NativeBinding& native,
                                                 const ModuleBinding& module) const {
    std::vector<std::string> parameters;
    for (const auto& parameter : native.parameters) {
        auto text = typeTextFor(parameter.type, module) + " " + parameter.name;
        if (parameter.isOptional()) text += " = " + *parameter.defaultLiteral;
        parameters.push_back(std::move(text));
    }

    std::string text;
    if (!isNone(native.returnType)) {
        text += typeTextFor(native.returnType, module) + " ";
    }
    text += "Function " + native.functionName + "(";
    for (std::size_t i = 0; i < parameters.size(); i++) {
        if (i != 0) text += ", ";
        text += parameters[i];
    }
    text += ")";
    text += native.isGlobal() ? " native global" : " native";
    return text;
}

std::string PapyrusHeaderEmitter::typeTextFor(const PapyrusTypeText& type,
                                              const ModuleBinding& module) const {
    if (type.name.find(':') != std::string::npos) return type.toString();

    const auto found = structOwners_.find(type.name);
    const auto* owner = found != structOwners_.end() ? &found->second : nullptr;
    if (owner == nullptr || CiEqual{}(*owner, module.scriptName)) return type.toString();

    return PapyrusTypeText{*owner + ":" + type.name, type.isArray}.toString();
}

std::string PapyrusHeaderEmitter::scriptFileName(const ModuleBinding& module) {
    auto path = module.scriptName;
    for (auto& ch : path) {
        if (ch == ':') ch = '/';
    }
    return "Data/Scripts/Source/User/" + path + ".psc";
}

std::vector<OracleNative> PapyrusHeaderEmitter::declarationsOf(
    const ModuleBinding& module) const {
    std::vector<OracleNative> out;
    for (const auto& native : module.natives) {
        if (!CiEqual{}(native.papyrusClass, module.scriptName)) continue;
        OracleNative declared;
        declared.script = native.papyrusClass;
        declared.name = native.functionName;
        declared.returnType = native.returnType;
        declared.isGlobal = native.isGlobal();
        for (const auto& parameter : native.parameters) {
            declared.parameterTypes.push_back(parameter.type);
        }
        out.push_back(std::move(declared));
    }
    return out;
}

}


// --- merged from emitter.cpp ---
namespace fo4::f4se {

namespace {

bool endsWithIgnoreCase(std::string_view text, std::string_view suffix) {
    if (text.size() < suffix.size()) return false;
    return CiEqual{}(text.substr(text.size() - suffix.size()), suffix);
}

}

F4SEEmitResult F4SEEmitter::emit(const PluginBinding& plugin,
                                 const F4SEEmitOptions* options) const {
    F4SEEmitOptions opts;
    if (options != nullptr) opts = *options;

    auto diagnostics = BindingValidator::validate(plugin);
    const bool hasError = std::any_of(
        diagnostics.begin(), diagnostics.end(), [](const Diagnostic& d) {
            return d.severity == DiagnosticSeverity::Error;
        });
    if (hasError && !opts.emitDespiteErrors) {
        F4SEEmitResult result;
        result.diagnostics = std::move(diagnostics);
        return result;
    }

    std::vector<std::string> structNames;
    for (const auto* declared : plugin.allStructs()) structNames.push_back(declared->name);

    CppEmitter cpp(structNames);
    PapyrusHeaderEmitter psc(&plugin);
    PluginEmitter shell;

    F4SEEmitResult result;
    result.diagnostics = std::move(diagnostics);

    const auto add = [&](std::string path, std::string text) {
        const auto found = opts.existing.find(path);
        if (found != opts.existing.end()) {
            for (const auto& name : RegionMerge::orphaned(text, found->second)) {
                result.orphanedBodies.push_back(path + ": " + name);
            }
            text = RegionMerge::merge(text, found->second);
        }
        EmittedFile file;
        file.relativePath = std::move(path);
        file.text = std::move(text);
        result.files.push_back(std::move(file));
    };

    for (const auto& module : plugin.modules) {
        add("src/" + CppEmitter::headerFileName(plugin, module), cpp.emitHeader(plugin, module));
        add("src/" + CppEmitter::sourceFileName(plugin, module), cpp.emitSource(plugin, module));
        add(PapyrusHeaderEmitter::scriptFileName(module), psc.emit(plugin, module));
    }

    add("src/" + plugin.name + "Registrations.h", cpp.emitRegistrationsHeader(plugin));
    add("src/" + plugin.name + "Registrations.cpp", cpp.emitRegistrationsSource(plugin));
    add("src/main.cpp", shell.emitMain(plugin));
    add("CMakeLists.txt", shell.emitCMakeLists(plugin));
    add("README.md", shell.emitReadme(plugin));

    return result;
}

CrossCheckResult F4SEEmitter::roundTrip(const PluginBinding& plugin,
                                        const F4SEEmitResult& result) {
    RegistrationExtractor extractor;

    std::vector<std::string> structNames;
    for (const auto* declared : plugin.allStructs()) structNames.push_back(declared->name);

    std::vector<NativeBinding> recovered;
    for (const auto& file : result.files) {
        if (!endsWithIgnoreCase(file.relativePath, ".cpp")) continue;
        auto schema = extractor.extract(file.text, file.relativePath, structNames);
        for (auto& native : schema.natives) recovered.push_back(std::move(native));
    }

    PapyrusHeaderEmitter psc(&plugin);
    std::vector<OracleNative> declared;
    for (const auto& module : plugin.modules) {
        auto natives = psc.declarationsOf(module);
        for (auto& native : natives) declared.push_back(std::move(native));
    }

    return CrossCheck::compare(recovered, declared);
}

}

