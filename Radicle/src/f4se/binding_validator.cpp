#include <fo4/f4se/binding_validator.hpp>

#include <algorithm>
#include <cctype>
#include <functional>
#include <map>
#include <set>

namespace fo4::f4se {

namespace {

std::string toLower(const std::string& text) {
    std::string out;
    out.reserve(text.size());
    for (const auto ch : text) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

bool isIdentifier(const std::string& text) {
    if (text.empty()) return false;
    const auto first = static_cast<unsigned char>(text[0]);
    if (!std::isalpha(first) && text[0] != '_') return false;
    for (const auto ch : text) {
        const auto c = static_cast<unsigned char>(ch);
        if (!std::isalnum(c) && ch != '_') return false;
    }
    return true;
}

using NativeKey = std::pair<std::string, std::string>;

template <typename Key, typename Less>
struct FirstSeenCounts {
    std::map<Key, std::size_t, Less> index;
    std::vector<std::pair<std::string, int>> rows;

    void add(const Key& key, const std::string& display) {
        const auto found = index.find(key);
        if (found == index.end()) {
            index.emplace(key, rows.size());
            rows.emplace_back(display, 1);
        } else {
            rows[found->second].second++;
        }
    }
};

bool isScriptName(const std::string& text) {
    if (text.empty()) return false;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto colon = text.find(':', start);
        const auto part = text.substr(start, colon == std::string::npos ? std::string::npos
                                                                         : colon - start);
        if (!isIdentifier(part)) return false;
        if (colon == std::string::npos) break;
        start = colon + 1;
    }
    return true;
}

bool isQualifiedCppIdentifier(const std::string& text) {
    if (text.empty()) return false;
    std::size_t start = 0;
    while (start <= text.size()) {
        const auto sep = text.find("::", start);
        const auto part =
            text.substr(start, sep == std::string::npos ? std::string::npos : sep - start);
        if (!isIdentifier(part)) return false;
        if (sep == std::string::npos) break;
        start = sep + 2;
    }
    return true;
}

}

std::vector<Diagnostic> BindingValidator::validate(const PluginBinding& plugin) {
    std::vector<Diagnostic> problems;

    if (plugin.name.empty() || !isIdentifier(plugin.name)) {
        problems.push_back(errorDiagnostic(
            std::string(codes::kInvalidBindingName),
            "'" + plugin.name +
                "' is not usable as a plugin name: it becomes a C++ identifier and a file name."));
    }

    if (plugin.modules.empty()) {
        problems.push_back(errorDiagnostic(std::string(codes::kNoModules),
                                           "A plugin has to declare at least one module to emit."));
    }

    FirstSeenCounts<std::string, std::less<std::string>> byMessage;
    for (const auto& subscription : plugin.messages) {
        if (!isIdentifier(subscription.messageName)) {
            problems.push_back(errorDiagnostic(
                std::string(codes::kInvalidBindingName),
                "Message name '" + subscription.messageName + "' is not a usable C++ identifier."));
        }
        if (!isIdentifier(subscription.handlerName)) {
            problems.push_back(errorDiagnostic(
                std::string(codes::kInvalidBindingName),
                "Message handler '" + subscription.handlerName +
                    "' is not a usable C++ identifier."));
        }
        byMessage.add(subscription.messageName, subscription.messageName);
    }
    for (const auto& [messageName, count] : byMessage.rows) {
        if (count > 1) {
            problems.push_back(errorDiagnostic(
                std::string(codes::kDuplicateDeclaration),
                "Message '" + messageName + "' is subscribed " + std::to_string(count) +
                    " times, which would emit duplicate switch cases."));
        }
    }

    std::vector<const StructBinding*> structOwners = plugin.allStructs();
    std::vector<std::string> structNames;
    structNames.reserve(structOwners.size());
    for (const auto* declared : structOwners) structNames.push_back(declared->name);
    F4SETypeMap map(std::move(structNames));

    validateStructs(plugin, structOwners, map, problems);
    validateModules(plugin, problems);
    validateNatives(plugin, map, problems);

    return problems;
}

void BindingValidator::validateModules(const PluginBinding& plugin,
                                       std::vector<Diagnostic>& problems) {
    for (const auto& module : plugin.modules) {
        if (!isIdentifier(module.name)) {
            problems.push_back(errorDiagnostic(
                std::string(codes::kInvalidBindingName),
                "Module name '" + module.name + "' is not a usable C++ identifier."));
        }
        if (!isScriptName(module.scriptName)) {
            problems.push_back(errorDiagnostic(
                std::string(codes::kInvalidBindingName),
                "Script name '" + module.scriptName + "' is not a usable Papyrus script name."));
        }
        if (module.extends && !module.extends->empty() && !isScriptName(*module.extends)) {
            problems.push_back(errorDiagnostic(
                std::string(codes::kInvalidBindingName),
                "Parent script '" + *module.extends + "' is not a usable Papyrus script name."));
        }
        if (!module.cppNamespace.empty() && !isQualifiedCppIdentifier(module.cppNamespace)) {
            problems.push_back(errorDiagnostic(
                std::string(codes::kInvalidBindingName),
                "C++ namespace '" + module.cppNamespace + "' is not a usable C++ namespace."));
        }
    }

    FirstSeenCounts<std::string, CiLess> byName;
    FirstSeenCounts<std::string, std::less<std::string>> byNamespace;
    FirstSeenCounts<std::string, CiLess> byScript;
    for (const auto& module : plugin.modules) {
        byName.add(module.name, module.name);
        const std::string effectiveNamespace = module.cppNamespace.empty()
                                                   ? "papyrus" + plugin.name + module.name
                                                   : module.cppNamespace;
        byNamespace.add(effectiveNamespace, effectiveNamespace);
        byScript.add(module.scriptName, module.scriptName);
    }
    for (const auto& [name, count] : byName.rows) {
        if (count > 1) {
            problems.push_back(errorDiagnostic(
                std::string(codes::kDuplicateDeclaration),
                std::to_string(count) + " modules share the name '" + name +
                    "', which would emit colliding C++ files."));
        }
    }
    for (const auto& [ns, count] : byNamespace.rows) {
        if (count > 1) {
            problems.push_back(errorDiagnostic(
                std::string(codes::kDuplicateDeclaration),
                std::to_string(count) + " modules share the C++ namespace '" + ns + "'."));
        }
    }
    for (const auto& [scriptName, count] : byScript.rows) {
        if (count > 1) {
            problems.push_back(errorDiagnostic(
                std::string(codes::kDuplicateDeclaration),
                std::to_string(count) + " modules write into script '" + scriptName +
                    "', which would emit one file twice."));
        }
    }
}

void BindingValidator::validateStructs(const PluginBinding& plugin,
                                       const std::vector<const StructBinding*>& structs,
                                       const F4SETypeMap& map,
                                       std::vector<Diagnostic>& problems) {
    std::set<std::string, CiLess> scriptNames;
    for (const auto& module : plugin.modules) scriptNames.insert(module.scriptName);

    for (const auto& module : plugin.modules) {
        for (const auto& declared : module.structs) {
            if (!isIdentifier(declared.name)) {
                problems.push_back(errorDiagnostic(
                    std::string(codes::kInvalidBindingName),
                    "Struct name '" + declared.name + "' is not a usable C++ identifier."));
            }
            const bool sameOwner = CiEqual{}(declared.ownerScript, module.scriptName);
            if (!sameOwner && scriptNames.find(declared.ownerScript) == scriptNames.end()) {
                problems.push_back(errorDiagnostic(
                    std::string(codes::kStructOwnerMismatch),
                    "Struct '" + declared.name + "' names owner '" + declared.ownerScript +
                        "', which no module in this plugin emits."));
            }

            for (const auto& member : declared.members) {
                if (!isIdentifier(member.name)) {
                    problems.push_back(errorDiagnostic(
                        std::string(codes::kInvalidBindingName),
                        "Struct '" + declared.name + "' member '" + member.name +
                            "' is not a usable C++ identifier."));
                }
                std::optional<CppTypeRef> cpp;
                std::string refusal;
                if (map.tryToCpp(member.type, member.isUnsigned, cpp, &refusal)) continue;
                problems.push_back(errorDiagnostic(
                    std::string(codes::kUnmappedNativeType),
                    "Struct '" + declared.name + "' member '" + member.name + "' is typed '" +
                        member.type.toString() + "', which cannot cross the boundary: " +
                        refusal));
            }
        }
    }

    FirstSeenCounts<std::string, std::less<std::string>> byName;
    for (const auto* declared : structs) byName.add(declared->name, declared->name);
    for (const auto& [name, count] : byName.rows) {
        if (count > 1) {
            problems.push_back(errorDiagnostic(
                std::string(codes::kDuplicateDeclaration),
                "Struct name '" + name + "' is declared " + std::to_string(count) +
                    " times; the C++ typedef uses the bare name, so they would collide."));
        }
    }
}

void BindingValidator::validateNatives(const PluginBinding& plugin, const F4SETypeMap& map,
                                       std::vector<Diagnostic>& problems) {
    FirstSeenCounts<NativeKey, std::less<NativeKey>> byKey;
    for (const auto* native : plugin.allNatives()) {
        byKey.add(NativeKey(toLower(native->papyrusClass), toLower(native->functionName)),
                  native->papyrusClass + "." + native->functionName);
    }
    for (const auto& [display, count] : byKey.rows) {
        if (count > 1) {
            problems.push_back(errorDiagnostic(
                std::string(codes::kDuplicateNativeBinding),
                display + " is registered " + std::to_string(count) + " times."));
        }
    }

    for (const auto& module : plugin.modules) {
        std::map<std::string, std::string> classByFunction;
        std::set<std::string> reportedFunctions;
        for (const auto& native : module.natives) {
            const auto lowerClass = toLower(native.papyrusClass);
            const auto [it, inserted] = classByFunction.emplace(native.functionName, lowerClass);
            if (!inserted && it->second != lowerClass &&
                reportedFunctions.insert(native.functionName).second) {
                problems.push_back(errorDiagnostic(
                    std::string(codes::kDuplicateDeclaration),
                    "Module '" + module.name + "' declares multiple natives named '" +
                        native.functionName +
                        "', which would collide in C++ and preserved-body regions."));
            }
        }
    }

    for (const auto* native : plugin.allNatives()) {
        if (!isIdentifier(native->functionName)) {
            problems.push_back(errorDiagnostic(
                std::string(codes::kInvalidBindingName),
                "'" + native->functionName + "' is not a usable Papyrus function name."));
        }
        if (!isScriptName(native->papyrusClass)) {
            problems.push_back(errorDiagnostic(
                std::string(codes::kInvalidBindingName),
                "Papyrus class '" + native->papyrusClass + "' is not a usable Papyrus script name."));
        }
        if (!isQualifiedCppIdentifier(native->cppBaseType)) {
            problems.push_back(errorDiagnostic(
                std::string(codes::kInvalidBindingName),
                "C++ base type '" + native->cppBaseType + "' is not a usable C++ identifier."));
        }

        if (native->arity() > kMaximumArity) {
            problems.push_back(errorDiagnostic(
                std::string(codes::kNativeArityUnsupported),
                native->papyrusClass + "." + native->functionName + " takes " +
                    std::to_string(native->arity()) +
                    " parameters, and the NativeFunction template family stops at " +
                    std::to_string(kMaximumArity) + "."));
        }

        std::optional<CppTypeRef> cpp;
        std::string returnRefusal;
        if (!map.tryToCpp(native->returnType, native->returnUnsigned, cpp, &returnRefusal)) {
            problems.push_back(errorDiagnostic(
                std::string(codes::kUnmappedNativeType),
                native->papyrusClass + "." + native->functionName + " returns '" +
                    native->returnType.toString() +
                    "', which cannot cross the boundary: " + returnRefusal));
        }

        std::set<std::string, CiLess> names;
        for (const auto& parameter : native->parameters) {
            if (!isIdentifier(parameter.name)) {
                problems.push_back(errorDiagnostic(
                    std::string(codes::kInvalidBindingName),
                    native->papyrusClass + "." + native->functionName + " parameter '" +
                        parameter.name + "' is not a usable C++ identifier."));
            }
            if (!names.insert(parameter.name).second) {
                problems.push_back(errorDiagnostic(
                    std::string(codes::kDuplicateVariableName),
                    native->papyrusClass + "." + native->functionName +
                        " has two parameters named '" + parameter.name + "'."));
            }

            std::string refusal;
            if (map.tryToCpp(parameter.type, parameter.isUnsigned, cpp, &refusal)) continue;
            problems.push_back(errorDiagnostic(
                std::string(codes::kUnmappedNativeType),
                native->papyrusClass + "." + native->functionName + " parameter '" +
                    parameter.name + "' is typed '" + parameter.type.toString() +
                    "', which cannot cross the boundary: " + refusal));
        }

        int firstOptional = -1;
        for (int i = 0; i < native->arity(); i++) {
            if (native->parameters[static_cast<std::size_t>(i)].isOptional()) {
                if (firstOptional < 0) firstOptional = i;
            } else if (firstOptional >= 0) {
                problems.push_back(errorDiagnostic(
                    std::string(codes::kArgumentCount),
                    native->papyrusClass + "." + native->functionName + " parameter '" +
                        native->parameters[static_cast<std::size_t>(i)].name +
                        "' is required but follows an optional one."));
                break;
            }
        }
    }
}

bool BindingValidator::isIdentifier(const std::string& text) {
    return ::fo4::f4se::isIdentifier(text);
}

bool BindingValidator::isScriptName(const std::string& text) {
    return ::fo4::f4se::isScriptName(text);
}

}
