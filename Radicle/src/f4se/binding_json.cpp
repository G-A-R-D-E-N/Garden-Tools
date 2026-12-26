#include "fo4/f4se/type_map.hpp"
#include <cstdint>
#include <limits>
#include <nlohmann/json.hpp>
#include <algorithm>
#include <cctype>
#include <map>
#include <set>

namespace fo4::f4se::bindingJson {

namespace {

using Json = nlohmann::ordered_json;

struct Reader {
    std::string error;

    bool failed() const { return !error.empty(); }

    void fail(const std::string& where, const std::string& what) {
        if (error.empty()) error = where + ": " + what;
    }

    const Json* member(const Json& object, const char* key) {
        const auto found = object.find(key);
        if (found == object.end() || found->is_null()) return nullptr;
        return &*found;
    }

    std::optional<std::string> text(const Json& object, const char* key, const std::string& where,
                                    bool required) {
        const auto* value = member(object, key);
        if (value == nullptr) {
            if (required) fail(where, std::string("\"") + key + "\" is required");
            return std::nullopt;
        }
        if (!value->is_string()) {
            fail(where, std::string("\"") + key + "\" must be a string");
            return std::nullopt;
        }
        return value->get<std::string>();
    }

    bool flag(const Json& object, const char* key, const std::string& where) {
        const auto* value = member(object, key);
        if (value == nullptr) return false;
        if (!value->is_boolean()) {
            fail(where, std::string("\"") + key + "\" must be true or false");
            return false;
        }
        return value->get<bool>();
    }

    int number(const Json& object, const char* key, const std::string& where, int fallback) {
        const auto* value = member(object, key);
        if (value == nullptr) return fallback;
        if (!value->is_number_integer()) {
            fail(where, std::string("\"") + key + "\" must be an integer");
            return fallback;
        }
        const auto wide = value->get<std::int64_t>();
        if (wide < std::numeric_limits<int>::min() || wide > std::numeric_limits<int>::max()) {
            fail(where, std::string("\"") + key + "\" is out of range");
            return fallback;
        }
        return static_cast<int>(wide);
    }

    const Json* list(const Json& object, const char* key, const std::string& where) {
        const auto* value = member(object, key);
        if (value == nullptr) return nullptr;
        if (!value->is_array()) {
            fail(where, std::string("\"") + key + "\" must be an array");
            return nullptr;
        }
        return value;
    }

    bool isObject(const Json& value, const std::string& where) {
        if (value.is_object()) return true;
        fail(where, "must be an object");
        return false;
    }
};

PapyrusTypeText typeText(const std::string& written) {
    if (written.size() >= 2 && written.compare(written.size() - 2, 2, "[]") == 0) {
        return PapyrusTypeText{written.substr(0, written.size() - 2), true};
    }
    return PapyrusTypeText{written, false};
}

PapyrusTypeText typeMember(Reader& reader, const Json& object, const char* key,
                           const std::string& where, bool required) {
    const auto written = reader.text(object, key, where, required);
    return written ? typeText(*written) : PapyrusTypeText{"None", false};
}

F4SETarget targetOf(Reader& reader, const Json& root) {
    const auto* value = reader.member(root, "target");
    if (value == nullptr) return F4SETarget::Og_1_10_163;
    if (value->is_number_integer()) {
        const auto number = value->get<std::int64_t>();
        if (number == 0) return F4SETarget::Og_1_10_163;
        if (number == 1) return F4SETarget::Ng_0_7_8;
    } else if (value->is_string()) {
        const auto name = value->get<std::string>();
        if (CiEqual{}(name, "Og_1_10_163")) return F4SETarget::Og_1_10_163;
        if (CiEqual{}(name, "Ng_0_7_8")) return F4SETarget::Ng_0_7_8;
    }
    reader.fail("plugin", "\"target\" must be Og_1_10_163, Ng_0_7_8, 0 or 1");
    return F4SETarget::Og_1_10_163;
}

StructBinding structOf(Reader& reader, const Json& json, const std::string& where) {
    StructBinding declared;
    if (!reader.isObject(json, where)) return declared;
    declared.name = reader.text(json, "name", where, true).value_or("");
    if (declared.name.find_first_of("<>") != std::string::npos) {
        reader.fail(where, "\"name\" must not contain '<' or '>'");
    }
    declared.ownerScript = reader.text(json, "ownerScript", where, true).value_or("");
    if (const auto* members = reader.list(json, "members", where)) {
        std::size_t index = 0;
        for (const auto& item : *members) {
            const auto at = where + ".members[" + std::to_string(index++) + "]";
            if (!reader.isObject(item, at)) continue;
            StructMemberBinding member;
            member.name = reader.text(item, "name", at, true).value_or("");
            member.type = typeMember(reader, item, "type", at, true);
            member.isUnsigned = reader.flag(item, "unsigned", at);
            declared.members.push_back(std::move(member));
        }
    }
    return declared;
}

NativeBinding nativeOf(Reader& reader, const Json& json, const std::string& where) {
    NativeBinding native;
    if (!reader.isObject(json, where)) return native;
    native.functionName = reader.text(json, "functionName", where, true).value_or("");
    native.papyrusClass = reader.text(json, "papyrusClass", where, true).value_or("");
    native.cppBaseType = reader.text(json, "cppBaseType", where, true).value_or("");
    native.returnType = typeMember(reader, json, "returnType", where, false);
    native.returnUnsigned = reader.flag(json, "returnUnsigned", where);
    native.isLatent = reader.flag(json, "latent", where);
    native.noWait = reader.flag(json, "noWait", where);
    native.cppFunctionName = reader.text(json, "cppFunctionName", where, false).value_or("");
    native.sourceFile = reader.text(json, "sourceFile", where, false).value_or("");
    native.sourceLine = reader.number(json, "sourceLine", where, 0);
    if (const auto* parameters = reader.list(json, "parameters", where)) {
        std::size_t index = 0;
        for (const auto& item : *parameters) {
            const auto at = where + ".parameters[" + std::to_string(index++) + "]";
            if (!reader.isObject(item, at)) continue;
            NativeParameter parameter;
            parameter.name = reader.text(item, "name", at, true).value_or("");
            parameter.type = typeMember(reader, item, "type", at, true);
            parameter.defaultLiteral = reader.text(item, "default", at, false);
            parameter.isUnsigned = reader.flag(item, "unsigned", at);
            native.parameters.push_back(std::move(parameter));
        }
    }
    return native;
}

ModuleBinding moduleOf(Reader& reader, const Json& json, const std::string& where) {
    ModuleBinding module;
    if (!reader.isObject(json, where)) return module;
    module.name = reader.text(json, "name", where, true).value_or("");
    module.scriptName = reader.text(json, "scriptName", where, true).value_or("");
    module.extends = reader.text(json, "extends", where, false);
    module.cppNamespace = reader.text(json, "cppNamespace", where, false).value_or("");
    if (const auto* structs = reader.list(json, "structs", where)) {
        std::size_t index = 0;
        for (const auto& item : *structs) {
            module.structs.push_back(
                structOf(reader, item, where + ".structs[" + std::to_string(index++) + "]"));
        }
    }
    if (const auto* natives = reader.list(json, "natives", where)) {
        std::size_t index = 0;
        for (const auto& item : *natives) {
            module.natives.push_back(
                nativeOf(reader, item, where + ".natives[" + std::to_string(index++) + "]"));
        }
    }
    return module;
}

Json filesOf(const F4SEEmitResult& result) {
    Json files = Json::array();
    for (const auto& file : result.files) {
        files.push_back(Json{{"path", file.relativePath}, {"text", file.text}});
    }
    return files;
}

Json diagnosticsOf(const F4SEEmitResult& result) {
    Json diagnostics = Json::array();
    for (const auto& diagnostic : result.diagnostics) {
        diagnostics.push_back(
            Json{{"code", diagnostic.code},
                 {"severity", diagnostic.severity == DiagnosticSeverity::Error ? "error" : "warning"},
                 {"message", diagnostic.message}});
    }
    return diagnostics;
}

Json roundTripOf(const CrossCheckResult& check) {
    Json mismatches = Json::array();
    for (const auto& mismatch : check.mismatches) mismatches.push_back(mismatch.toString());
    Json cppOnly = Json::array();
    for (const auto& native : check.cppOnly) cppOnly.push_back(native.toString());
    Json pscOnly = Json::array();
    for (const auto& native : check.pscOnly) pscOnly.push_back(native.toString());
    return Json{{"agrees", check.agrees()},
                {"recovered", check.recovered},
                {"declared", check.declared},
                {"matched", check.matched},
                {"latentOnlyInCpp", check.latentOnlyInCpp},
                {"noWaitOnlyInCpp", check.noWaitOnlyInCpp},
                {"mismatches", std::move(mismatches)},
                {"cppOnly", std::move(cppOnly)},
                {"pscOnly", std::move(pscOnly)}};
}

}

PluginParse parsePlugin(std::string_view json) {
    PluginParse parsed;
    const auto root = Json::parse(json.begin(), json.end(), nullptr, false);
    if (root.is_discarded()) {
        parsed.error = "the plugin binding is not valid JSON";
        return parsed;
    }

    Reader reader;
    if (!reader.isObject(root, "plugin")) {
        parsed.error = reader.error;
        return parsed;
    }

    PluginBinding plugin;
    plugin.name = reader.text(root, "name", "plugin", true).value_or("");
    plugin.author = reader.text(root, "author", "plugin", false).value_or("");
    plugin.versionMajor = reader.number(root, "versionMajor", "plugin", 1);
    plugin.versionMinor = reader.number(root, "versionMinor", "plugin", 0);
    plugin.versionPatch = reader.number(root, "versionPatch", "plugin", 0);
    plugin.target = targetOf(reader, root);

    if (const auto* modules = reader.list(root, "modules", "plugin")) {
        std::size_t index = 0;
        for (const auto& item : *modules) {
            plugin.modules.push_back(
                moduleOf(reader, item, "modules[" + std::to_string(index++) + "]"));
        }
    }

    if (const auto* messages = reader.list(root, "messages", "plugin")) {
        std::size_t index = 0;
        for (const auto& item : *messages) {
            const auto at = "messages[" + std::to_string(index++) + "]";
            if (!reader.isObject(item, at)) continue;
            MessageSubscription message;
            message.messageName = reader.text(item, "messageName", at, true).value_or("");
            message.handlerName = reader.text(item, "handlerName", at, true).value_or("");
            plugin.messages.push_back(std::move(message));
        }
    }

    if (reader.failed()) {
        parsed.error = reader.error;
        return parsed;
    }
    parsed.plugin = std::move(plugin);
    return parsed;
}

ExistingParse parseExisting(std::string_view json) {
    ExistingParse parsed;
    const auto root = Json::parse(json.begin(), json.end(), nullptr, false);
    if (root.is_discarded() || !root.is_object()) {
        parsed.ok = false;
        parsed.error = "the existing files must be a JSON object of relative path to text";
        return parsed;
    }
    for (const auto& [path, text] : root.items()) {
        if (!text.is_string()) {
            parsed.ok = false;
            parsed.error = "existing file '" + path + "' must be a string";
            parsed.files.clear();
            return parsed;
        }
        parsed.files[path] = text.get<std::string>();
    }
    return parsed;
}

std::string serializeEmit(const F4SEEmitResult& result, const CrossCheckResult* roundTrip) {
    Json out = Json::object();
    out["success"] = result.success();
    out["files"] = filesOf(result);
    out["diagnostics"] = diagnosticsOf(result);
    out["orphanedBodies"] = Json(result.orphanedBodies);
    if (roundTrip != nullptr) out["roundTrip"] = roundTripOf(*roundTrip);
    return out.dump();
}

}


// --- merged from cross_check.cpp ---
namespace fo4::f4se {

namespace {

using Key = std::pair<std::string, std::string>;

std::string toLowerCopy(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (const auto ch : text) {
        out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
    }
    return out;
}

Key keyOf(std::string_view a, std::string_view b) {
    return {toLowerCopy(a), toLowerCopy(b)};
}

bool sameType(const PapyrusTypeText& a, const PapyrusTypeText& b) {
    if (a.isArray != b.isArray) return false;
    if (CiEqual{}(a.name, b.name)) return true;

    const bool aQualified = a.name.find(':') != std::string::npos;
    const bool bQualified = b.name.find(':') != std::string::npos;
    if (aQualified == bQualified) return false;

    const auto unqualified = [](const std::string& name) {
        const auto colon = name.rfind(':');
        return colon == std::string::npos ? name : name.substr(colon + 1);
    };
    return CiEqual{}(unqualified(a.name), unqualified(b.name));
}

}

CrossCheckResult CrossCheck::compare(const std::vector<NativeBinding>& recovered,
                                     const std::vector<OracleNative>& declarations) {
    std::map<Key, const OracleNative*> byKey;
    for (const auto& native : declarations) {
        byKey[keyOf(native.script, native.name)] = &native;
    }

    std::vector<NativeBinding> cppOnly;
    std::vector<CrossCheckMismatch> mismatches;
    std::set<Key> seen;
    int matched = 0;

    for (const auto& binding : recovered) {
        const auto key = keyOf(binding.papyrusClass, binding.functionName);
        const auto found = byKey.find(key);
        if (found == byKey.end()) {
            cppOnly.push_back(binding);
            continue;
        }

        const auto& native = *found->second;
        seen.insert(key);
        matched++;

        if (binding.arity() != native.arity()) {
            mismatches.push_back(CrossCheckMismatch{
                binding.papyrusClass, binding.functionName, "arity",
                std::to_string(binding.arity()), std::to_string(native.arity())});
            continue;
        }

        if (binding.isGlobal() != native.isGlobal) {
            mismatches.push_back(CrossCheckMismatch{
                binding.papyrusClass, binding.functionName, "global",
                binding.isGlobal() ? "True" : "False",
                native.isGlobal ? "True" : "False"});
        }

        if (!sameType(binding.returnType, native.returnType)) {
            mismatches.push_back(CrossCheckMismatch{
                binding.papyrusClass, binding.functionName, "return",
                binding.returnType.toString(), native.returnType.toString()});
        }

        for (int i = 0; i < binding.arity(); i++) {
            const auto& a = binding.parameters[static_cast<std::size_t>(i)].type;
            const auto& b = native.parameterTypes[static_cast<std::size_t>(i)];
            if (sameType(a, b)) continue;
            mismatches.push_back(CrossCheckMismatch{
                binding.papyrusClass, binding.functionName, "parameter " + std::to_string(i),
                a.toString(), b.toString()});
        }
    }

    std::vector<OracleNative> pscOnly;
    for (const auto& native : declarations) {
        if (seen.find(keyOf(native.script, native.name)) == seen.end()) {
            pscOnly.push_back(native);
        }
    }

    CrossCheckResult result;
    result.recovered = static_cast<int>(recovered.size());
    result.declared = static_cast<int>(declarations.size());
    result.matched = matched;
    result.cppOnly = std::move(cppOnly);
    result.pscOnly = std::move(pscOnly);
    result.mismatches = std::move(mismatches);
    result.latentOnlyInCpp = static_cast<int>(std::count_if(
        recovered.begin(), recovered.end(), [](const NativeBinding& n) { return n.isLatent; }));
    result.noWaitOnlyInCpp = static_cast<int>(std::count_if(
        recovered.begin(), recovered.end(), [](const NativeBinding& n) { return n.noWait; }));
    return result;
}

}


// --- merged from version_diff.cpp ---
namespace fo4::f4se {

namespace {

using Key = std::pair<std::string, std::string>;

Key keyOf(const NativeBinding& binding) {
    return {toLowerCopy(binding.papyrusClass), toLowerCopy(binding.functionName)};
}

std::string signature(const NativeBinding& binding) {
    std::string text = binding.returnType.toString();
    text += binding.isGlobal() ? " global " : " ";
    text += "(";
    for (std::size_t i = 0; i < binding.parameters.size(); i++) {
        if (i != 0) text += ", ";
        text += binding.parameters[i].type.toString();
    }
    text += ")";
    return text;
}

bool classBefore(const NativeBinding& a, const NativeBinding& b) {
    const int byClass = CiLess::icompare(a.papyrusClass, b.papyrusClass);
    if (byClass != 0) return byClass < 0;
    return CiLess::icompare(a.functionName, b.functionName) < 0;
}

}

F4SEVersionDelta VersionDiff::compare(const std::vector<NativeBinding>& older,
                                      const std::vector<NativeBinding>& newer) {
    std::map<Key, const NativeBinding*> before;
    std::map<Key, const NativeBinding*> after;
    for (const auto& binding : older) before[keyOf(binding)] = &binding;
    for (const auto& binding : newer) after[keyOf(binding)] = &binding;

    std::vector<NativeBinding> added;
    std::vector<NativeBinding> removed;
    for (const auto& [key, binding] : after) {
        if (before.find(key) == before.end()) added.push_back(*binding);
    }
    for (const auto& [key, binding] : before) {
        if (after.find(key) == after.end()) removed.push_back(*binding);
    }

    std::vector<SignatureChange> changed;
    for (const auto& [key, first] : before) {
        const auto found = after.find(key);
        if (found == after.end()) continue;
        const auto a = signature(*first);
        const auto b = signature(*found->second);
        if (a != b) {
            changed.push_back(SignatureChange{first->papyrusClass, first->functionName, a, b});
        }
    }

    std::sort(added.begin(), added.end(), classBefore);
    std::sort(removed.begin(), removed.end(), classBefore);
    std::sort(changed.begin(), changed.end(), [](const SignatureChange& a,
                                                 const SignatureChange& b) {
        const int byClass = CiLess::icompare(a.cls, b.cls);
        if (byClass != 0) return byClass < 0;
        return CiLess::icompare(a.function, b.function) < 0;
    });

    F4SEVersionDelta delta;
    delta.added = std::move(added);
    delta.removed = std::move(removed);
    delta.changed = std::move(changed);
    return delta;
}

}

