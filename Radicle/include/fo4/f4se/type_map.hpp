#pragma once

#include <fo4/graph/graph_diagnostic.hpp>

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

// --- cpp_scanner.hpp ---
namespace fo4::f4se {

class CppScanner {
public:
    static std::string blankComments(std::string_view source);

    static int findMatchingAngle(std::string_view text, int openIndex);

    static std::vector<std::string> splitTemplateArguments(std::string_view arguments);

    static int lineAt(std::string_view text, int offset);
};

}

// --- diagnostic.hpp ---
namespace fo4::f4se {

using Diagnostic = graph::GraphDiagnostic;
using DiagnosticSeverity = graph::GraphSeverity;
using graph::errorDiagnostic;
namespace codes = graph::codes;

}

// --- region_merge.hpp ---
namespace fo4::f4se {

class RegionMerge {
public:
    static constexpr const char* kBeginPrefix = "#pragma region FO4IDE_BODY ";
    static constexpr const char* kEndPrefix = "#pragma endregion FO4IDE_BODY ";

    static const std::string& signatureChangedBanner();

    struct Region {
        std::string name;
        std::string body;
        std::string signatureLine;
    };

    static std::string begin(std::string_view name);
    static std::string end(std::string_view name);

    static std::map<std::string, Region> read(std::string_view existing,
                                              std::vector<std::string>* order = nullptr);

    static std::string merge(std::string_view generated, std::string_view existing);

    static std::vector<std::string> orphaned(std::string_view generated,
                                             std::string_view existing);

private:
    static std::string signatureLineBefore(const std::string& text, int markerStart);
};

}

// --- type_map.hpp ---
namespace fo4::f4se {

struct CiLess {
    bool operator()(std::string_view a, std::string_view b) const {
        return icompare(a, b) < 0;
    }
    static int icompare(std::string_view a, std::string_view b);
};
struct CiEqual {
    bool operator()(std::string_view a, std::string_view b) const {
        return CiLess::icompare(a, b) == 0;
    }
};

struct PapyrusTypeText {
    std::string name;
    bool isArray{false};

    std::string toString() const { return isArray ? name + "[]" : name; }
};

struct CppTypeRef {
    std::string name;
    bool isPointer{false};
    std::unique_ptr<CppTypeRef> elementType;

    static constexpr const char* kArrayTemplate = "VMArray";

    CppTypeRef() = default;
    CppTypeRef(std::string name_, bool pointer = false)
        : name(std::move(name_)), isPointer(pointer) {}
    CppTypeRef(std::string name_, bool pointer, std::unique_ptr<CppTypeRef> element)
        : name(std::move(name_)), isPointer(pointer), elementType(std::move(element)) {}

    CppTypeRef(const CppTypeRef& other)
        : name(other.name), isPointer(other.isPointer),
          elementType(other.elementType ? std::make_unique<CppTypeRef>(*other.elementType)
                                        : nullptr) {}
    CppTypeRef& operator=(const CppTypeRef& other) {
        if (this != &other) {
            name = other.name;
            isPointer = other.isPointer;
            elementType = other.elementType ? std::make_unique<CppTypeRef>(*other.elementType)
                                            : nullptr;
        }
        return *this;
    }
    CppTypeRef(CppTypeRef&&) noexcept = default;
    CppTypeRef& operator=(CppTypeRef&&) noexcept = default;

    bool isArray() const { return elementType != nullptr; }

    std::string format() const {
        return isArray() ? std::string(kArrayTemplate) + "<" + elementType->format() + ">"
                         : name + (isPointer ? "*" : "");
    }

    static CppTypeRef arrayOf(CppTypeRef element) {
        return CppTypeRef(kArrayTemplate, false,
                          std::make_unique<CppTypeRef>(std::move(element)));
    }

    static std::optional<CppTypeRef> tryParse(std::string_view text);

    static CppTypeRef parse(std::string_view text);
};

class F4SETypeMap {
public:
    static constexpr const char* kStaticFunctionTag = "StaticFunctionTag";

    explicit F4SETypeMap(std::vector<std::string> structNames);

    const std::vector<std::string>& structNames() const { return structNames_; }

    static std::map<std::string, std::string, CiLess> formTypes();

    static const std::vector<std::string>& coreIncludes();
    static const std::vector<std::string>& gameIncludes();

    bool tryToCpp(const PapyrusTypeText& papyrus, bool isUnsigned,
                  std::optional<CppTypeRef>& outCpp, std::string* refusal) const;

    bool tryToPapyrus(const CppTypeRef* cpp, PapyrusTypeText& outPapyrus,
                      std::string* refusal) const;

    std::vector<std::string> requiredIncludesFor(
        const std::vector<CppTypeRef>& types) const;

    static std::string templateInstantiation(bool latent, int arity,
                                             std::string_view cppBaseType,
                                             const CppTypeRef& returnType,
                                             const std::vector<CppTypeRef>& parameters);

private:
    std::vector<std::string> structNames_;
};

}

// --- binding_model.hpp ---
namespace fo4::f4se {

enum class F4SETarget {
    Og_1_10_163 = 0,
    Ng_0_7_8 = 1,
};

struct NativeParameter {
    std::string name;
    PapyrusTypeText type;
    std::optional<std::string> defaultLiteral;
    bool isUnsigned{false};

    bool isOptional() const { return defaultLiteral.has_value(); }
};

struct NativeBinding {
    std::string functionName;
    std::string papyrusClass;
    std::string cppBaseType;
    PapyrusTypeText returnType{std::string("None"), false};
    std::vector<NativeParameter> parameters;
    bool returnUnsigned{false};
    bool isLatent{false};
    bool noWait{false};
    std::string cppFunctionName;
    std::string sourceFile;
    int sourceLine{0};

    bool isGlobal() const { return cppBaseType == F4SETypeMap::kStaticFunctionTag; }
    int arity() const { return static_cast<int>(parameters.size()); }

    std::string toString() const {
        return returnType.toString() + " " + papyrusClass + "." + functionName + "/" +
               std::to_string(arity());
    }
};

struct StructMemberBinding {
    std::string name;
    PapyrusTypeText type;
    bool isUnsigned{false};
};

struct StructBinding {
    std::string name;
    std::string ownerScript;
    std::vector<StructMemberBinding> members;

    std::string vmTypeName() const { return ownerScript + "#" + name; }
};

struct ModuleBinding {
    std::string name;
    std::string scriptName;
    std::optional<std::string> extends;
    std::vector<StructBinding> structs;
    std::vector<NativeBinding> natives;
    std::string cppNamespace;
};

struct MessageSubscription {
    std::string messageName;
    std::string handlerName;
};

struct PluginBinding {
    std::string name;
    std::string author;
    int versionMajor{1};
    int versionMinor{0};
    int versionPatch{0};
    F4SETarget target{F4SETarget::Og_1_10_163};
    std::vector<ModuleBinding> modules;
    std::vector<MessageSubscription> messages;

    std::vector<const NativeBinding*> allNatives() const {
        std::vector<const NativeBinding*> out;
        for (const auto& module : modules) {
            for (const auto& native : module.natives) out.push_back(&native);
        }
        return out;
    }
    std::vector<const StructBinding*> allStructs() const {
        std::vector<const StructBinding*> out;
        for (const auto& module : modules) {
            for (const auto& declared : module.structs) out.push_back(&declared);
        }
        return out;
    }
};

struct EmittedFile {
    std::string relativePath;
    std::string text;
};

}

// --- binding_validator.hpp ---
namespace fo4::f4se {

class BindingValidator {
public:
    static constexpr int kMaximumArity = 10;

    static std::vector<Diagnostic> validate(const PluginBinding& plugin);

private:
    static void validateModules(const PluginBinding& plugin,
                                std::vector<Diagnostic>& problems);
    static void validateStructs(const PluginBinding& plugin,
                                const std::vector<const StructBinding*>& structs,
                                const F4SETypeMap& map,
                                std::vector<Diagnostic>& problems);
    static void validateNatives(const PluginBinding& plugin, const F4SETypeMap& map,
                                std::vector<Diagnostic>& problems);
    static bool isIdentifier(const std::string& text);
    static bool isScriptName(const std::string& text);
};

}

// --- cpp_emitter.hpp ---
namespace fo4::f4se {

class CppEmitter {
public:
    static constexpr const char* kUnimplementedMacro = "F4SE_BINDING_UNIMPLEMENTED";
    static constexpr const char* kAllowStubsMacro = "F4SE_BINDING_ALLOW_STUBS";

    explicit CppEmitter(std::vector<std::string> structNames = {})
        : map_(std::move(structNames)) {}

    std::string emitHeader(const PluginBinding& plugin, const ModuleBinding& module) const;
    std::string emitSource(const PluginBinding& plugin, const ModuleBinding& module) const;
    std::string signatureOf(const NativeBinding& native) const;
    std::string emitRegistrationsHeader(const PluginBinding& plugin) const;
    std::string emitRegistrationsSource(const PluginBinding& plugin) const;

    static std::string namespaceOf(const PluginBinding& plugin, const ModuleBinding& module);
    static std::string baseFileName(const PluginBinding& plugin, const ModuleBinding& module);
    static std::string headerFileName(const PluginBinding& plugin, const ModuleBinding& module);
    static std::string sourceFileName(const PluginBinding& plugin, const ModuleBinding& module);

private:
    std::string stubFor(const NativeBinding& native) const;
    std::optional<std::string> returnStatementFor(const NativeBinding& native) const;
    std::string registerFuncsFor(const std::string& ns, const ModuleBinding& module) const;
    static std::string receiverNameFor(const NativeBinding& native);
    std::optional<CppTypeRef> cppOf(const PapyrusTypeText& type, bool isUnsigned) const;
    std::vector<CppTypeRef> typesOf(const NativeBinding& native) const;

    F4SETypeMap map_;
};

}

// --- native_oracle.hpp ---
namespace fo4::f4se {

struct OracleNative {
    std::string script;
    std::string name;
    PapyrusTypeText returnType;
    std::vector<PapyrusTypeText> parameterTypes;
    bool isGlobal{false};

    int arity() const { return static_cast<int>(parameterTypes.size()); }

    std::string toString() const {
        return returnType.toString() + " " + script + "." + name + "/" +
               std::to_string(arity());
    }
};

class NativeOracle {
public:
    NativeOracle(std::vector<OracleNative> natives, int scriptsRead, int fragmentsRepaired,
                 std::vector<std::string> problems)
        : natives_(std::move(natives)), scriptsRead_(scriptsRead),
          fragmentsRepaired_(fragmentsRepaired), problems_(std::move(problems)) {}

    const std::vector<OracleNative>& natives() const { return natives_; }
    int scriptsRead() const { return scriptsRead_; }
    int fragmentsRepaired() const { return fragmentsRepaired_; }
    const std::vector<std::string>& problems() const { return problems_; }

    const OracleNative* find(const std::string& script, const std::string& name) const;

    static NativeOracle build(const std::filesystem::path& mergedRoot,
                              const std::filesystem::path* vanillaRoot = nullptr);

private:
    std::vector<OracleNative> natives_;
    int scriptsRead_{0};
    int fragmentsRepaired_{0};
    std::vector<std::string> problems_;
};

}

// --- plugin_emitter.hpp ---
namespace fo4::f4se {

class PluginEmitter {
public:
    static constexpr const char* kOgRuntimeVersion = "CURRENT_RELEASE_RUNTIME";

    std::string emitMain(const PluginBinding& plugin) const;
    std::string emitCMakeLists(const PluginBinding& plugin) const;
    std::string emitReadme(const PluginBinding& plugin) const;

private:
    std::string emitOgMain(const PluginBinding& plugin) const;
    std::string emitNgMain(const PluginBinding& plugin) const;
    static void appendCommonTop(std::string& text, const PluginBinding& plugin);
    static void appendLoad(std::string& text, const PluginBinding& plugin);
    static std::string versionLiteral(const PluginBinding& plugin);
};

}

// --- registration_extractor.hpp ---
namespace fo4::f4se {

struct F4SEModuleSchema {
    std::string sourcePath;
    std::vector<NativeBinding> natives;
    std::vector<StructBinding> structs;
    std::vector<std::string> problems;
};

class RegistrationExtractor {
public:
    static constexpr const char* kUnknownTypeName = "<unmapped>";

    F4SEModuleSchema extract(std::string_view source, std::string sourcePath = "",
                             std::vector<std::string> knownStructs = {}) const;

    std::vector<F4SEModuleSchema> extractDirectory(const std::filesystem::path& directory,
                                                   std::string_view pattern =
                                                       "Papyrus*.cpp") const;

private:
    static F4SEModuleSchema extractBlanked(const std::string& text, std::string sourcePath,
                                           const std::vector<std::string>& structNames);
    static std::vector<NativeBinding> readRegistrations(
        const std::string& text, const std::string& sourcePath,
        const std::vector<std::string>& structNames, std::vector<std::string>& problems);
    static void applyFunctionFlags(const std::string& text,
                                   std::vector<NativeBinding>& natives,
                                   const std::string& sourcePath,
                                   std::vector<std::string>& problems);
    static void collectStructNames(const std::string& blankedText,
                                   std::vector<std::string>& into);
};

}

// --- version_diff.hpp ---
namespace fo4::f4se {

struct SignatureChange {
    std::string cls;
    std::string function;
    std::string older;
    std::string newer;

    std::string toString() const {
        return cls + "." + function + ": " + older + " -> " + newer;
    }
};

struct F4SEVersionDelta {
    std::vector<NativeBinding> added;
    std::vector<NativeBinding> removed;
    std::vector<SignatureChange> changed;

    bool identical() const {
        return added.empty() && removed.empty() && changed.empty();
    }
};

class VersionDiff {
public:
    static F4SEVersionDelta compare(const std::vector<NativeBinding>& older,
                                    const std::vector<NativeBinding>& newer);
};

}

// --- cross_check.hpp ---
namespace fo4::f4se {

struct CrossCheckMismatch {
    std::string cls;
    std::string function;
    std::string what;
    std::string cpp;
    std::string psc;

    std::string toString() const {
        return cls + "." + function + " " + what + ": cpp=" + cpp + " psc=" + psc;
    }
};

struct CrossCheckResult {
    int recovered{0};
    int declared{0};
    int matched{0};
    std::vector<NativeBinding> cppOnly;
    std::vector<OracleNative> pscOnly;
    std::vector<CrossCheckMismatch> mismatches;
    int latentOnlyInCpp{0};
    int noWaitOnlyInCpp{0};

    bool agrees() const {
        return cppOnly.empty() && pscOnly.empty() && mismatches.empty();
    }
};

class CrossCheck {
public:
    static CrossCheckResult compare(const std::vector<NativeBinding>& recovered,
                                    const NativeOracle& oracle) {
        return compare(recovered, oracle.natives());
    }

    static CrossCheckResult compare(const std::vector<NativeBinding>& recovered,
                                    const std::vector<OracleNative>& declarations);
};

}

// --- papyrus_header_emitter.hpp ---
namespace fo4::f4se {

class PapyrusHeaderEmitter {
public:
    explicit PapyrusHeaderEmitter(const PluginBinding* plugin = nullptr);

    std::string emit(const PluginBinding& plugin, const ModuleBinding& module) const;

    static std::string headerLineFor(const ModuleBinding& module);

    std::string declarationFor(const NativeBinding& native, const ModuleBinding& module) const;

    std::string typeTextFor(const PapyrusTypeText& type, const ModuleBinding& module) const;

    static std::string scriptFileName(const ModuleBinding& module);

    std::vector<OracleNative> declarationsOf(const ModuleBinding& module) const;

private:
    std::map<std::string, std::string, CiLess> structOwners_;
};

}

// --- emitter.hpp ---
namespace fo4::f4se {

struct F4SEEmitOptions {
    std::map<std::string, std::string, CiLess> existing;
    bool emitDespiteErrors{false};
};

struct F4SEEmitResult {
    std::vector<EmittedFile> files;
    std::vector<Diagnostic> diagnostics;
    std::vector<std::string> orphanedBodies;

    std::vector<Diagnostic> errors() const {
        std::vector<Diagnostic> out;
        for (const auto& diagnostic : diagnostics) {
            if (diagnostic.severity == DiagnosticSeverity::Error) out.push_back(diagnostic);
        }
        return out;
    }

    bool success() const {
        return !files.empty() && errors().empty();
    }

    const EmittedFile* file(std::string_view relativePath) const {
        for (const auto& file : files) {
            if (CiEqual{}(file.relativePath, relativePath)) return &file;
        }
        return nullptr;
    }
};

class F4SEEmitter {
public:
    F4SEEmitResult emit(const PluginBinding& plugin,
                        const F4SEEmitOptions* options = nullptr) const;

    static CrossCheckResult roundTrip(const PluginBinding& plugin,
                                      const F4SEEmitResult& result);
};

}

// --- binding_json.hpp ---
namespace fo4::f4se::bindingJson {

struct PluginParse {
    std::optional<PluginBinding> plugin;
    std::string error;
};

struct ExistingParse {
    bool ok{true};
    std::map<std::string, std::string, CiLess> files;
    std::string error;
};

PluginParse parsePlugin(std::string_view json);

ExistingParse parseExisting(std::string_view json);

std::string serializeEmit(const F4SEEmitResult& result, const CrossCheckResult* roundTrip = nullptr);

}
