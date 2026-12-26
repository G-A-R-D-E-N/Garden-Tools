#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

#include "fo4/archive/assets.hpp"
#include "fo4/papyrus/ast.hpp"
#include "fo4/papyrus/diagnostic.hpp"
#include "fo4/papyrus/parser.hpp"
#include "fo4/pex/pex.hpp"

namespace fo4::papyrus {

class AnalysisService {
public:
    static constexpr int k_maxReportedFiles = 200;
    static constexpr int k_maxCompletions = 200;
    static constexpr int k_defaultWorkspaceLimit = 100;
    static constexpr int k_maxWorkspaceLimit = 500;

    static int lineColumnToOffset(std::string_view text, int line, int column);

    static std::string check(const std::string& source, bool all = true, bool semantic = true,
                             const std::string* imports = nullptr,
                             const std::vector<std::filesystem::path>& baseImports = {});

    static std::string outline(const std::string& source);

    static std::string definition(const std::string& source, int line, int column,
                                  const std::string* imports = nullptr,
                                  const std::vector<std::filesystem::path>& baseImports = {});

    static std::string analyzeJson(const std::string& text,
                                   const std::string* filePath = nullptr);

    static std::string symbolAtJson(const std::string& text, const std::string* filePath,
                                    int offset, const std::string* imports = nullptr,
                                    const std::vector<std::filesystem::path>& baseImports = {},
                                    const std::vector<const Script*>& open = {});

    static std::string completionJson(const std::string& text, const std::string* filePath,
                                      int offset, const std::string* imports = nullptr,
                                      const std::vector<std::filesystem::path>& baseImports = {},
                                      const std::vector<const Script*>& open = {});

    static std::string signatureHelpJson(const std::string& text, const std::string* filePath,
                                         int offset, const std::string* imports = nullptr,
                                         const std::vector<std::filesystem::path>& baseImports = {},
                                         const std::vector<const Script*>& open = {});

    static std::string checkTextJson(const std::string& text, const std::string* filePath,
                                     int revision, const std::string* imports = nullptr,
                                     const std::vector<std::filesystem::path>& baseImports = {},
                                     const std::vector<const Script*>& open = {});

    static std::string referencesJson(const std::string& text, const std::string* filePath,
                                      int offset, const std::string* imports = nullptr,
                                      const std::vector<std::filesystem::path>& baseImports = {});

    static std::string renameJson(const std::string& text, const std::string* filePath, int offset,
                                  const std::string& newName, const std::string* imports = nullptr,
                                  const std::vector<std::filesystem::path>& baseImports = {});

    struct WorkspaceSymbolFilter {
        std::string kind;
        std::string container;
    };

    // Constraint: an empty kind or container matches everything; both compare case-insensitively and apply before the limit.
    static std::string workspaceSymbolsJson(const std::string& query, int limit,
                                            const std::string* imports = nullptr,
                                            const std::vector<std::filesystem::path>& baseImports = {},
                                            const WorkspaceSymbolFilter& filter = {});

    static ScriptIndex buildIndex(const std::string& sourceFile, const std::string* imports,
                                  const std::vector<std::filesystem::path>& baseImports);

    static std::vector<std::filesystem::path> naturalRootsFor(
        const std::filesystem::path& folder);

    static std::string compile(const std::string& source, const std::string* output = nullptr,
                               const std::string* imports = nullptr, bool release = false,
                               bool debugInfo = true, const std::string* flagFile = nullptr,
                               const std::vector<std::filesystem::path>& baseImports = {},
                               int* failedOut = nullptr);
};

}  // namespace fo4::papyrus

namespace fo4::papyrus {

struct CodeGenOptions {
    std::string sourceFileName;
    std::string userName;
    std::string computerName;
    std::int64_t compilationTime{0};
    std::int64_t modificationTime{0};
    bool emitDebugInfo{true};
    bool emitDebugOnlyCode{true};
    bool emitBetaOnlyCode{true};
    const UserFlagTable* userFlags{nullptr};
};

class CodeGenerator {
public:
    explicit CodeGenerator(ScriptIndex& index) : index_(index) {}

    fo4::pex::PexFile* generate(const Script& script, const Resolution& resolution,
                      const CodeGenOptions& options, std::vector<Diagnostic>& diagnostics);

private:
    friend class BodyEmitter;

    fo4::pex::PexObject buildObject();
    fo4::pex::PexProperty buildProperty(const PropertyDecl& p);
    fo4::pex::PexFunction constantGetter(const PropertyDecl& property, const std::string& pexType);
    static std::string backingVarName(const std::string& propertyName);
    std::string parentClassName();
    std::vector<fo4::pex::PexPropertyGroup> buildPropertyGroups() const;
    std::vector<fo4::pex::PexStructOrder> buildStructOrders() const;

    fo4::pex::PexFunction buildFunction(const FunctionDecl& decl, const std::string& stateName,
                              const std::string& debugName, std::uint8_t debugType);
    fo4::pex::PexFunction buildEvent(const EventDecl& decl, const std::string& stateName);
    void emitBody(fo4::pex::PexFunction& fn, const CallableDecl& decl, const Type& returnType,
                  const std::string& stateName, const std::string& debugName,
                  std::uint8_t debugType);

    const Type& typeOf(const Node* node) const;
    const Type& typeOf(const TypeRef& reference) const {
        const Type* type = resolution_->typeOf(&reference);
        return type ? *type : Type::error();
    }
    std::optional<fo4::pex::PexValue> qualifyCustomEvent(const Node& argument,
                                               const std::vector<const Node*>& slots, int index,
                                               const std::string* receiverScript) const;
    const Script* declaringScriptOf(const std::string& scriptName,
                                    const std::string& eventName) const;
    Type foreignType(const TypeRef& reference, const Script* owner) const;

    void report(DiagnosticCode code, std::string message, const Span& span);
    void warn(DiagnosticCode code, std::string message, const Span& span);
    std::string pexTypeName(const Type& type, const Span& at = {});
    fo4::pex::PexValue constantOrDefault(const Node* initializer, const Type& declared);
    static fo4::pex::PexValue zeroValue(const Type& type);
    static std::optional<fo4::pex::PexValue> tryConstant(const Node* expression, const Type* want = nullptr);

    const Script* script_{nullptr};
    const Resolution* resolution_{nullptr};
    UserFlagTable ownedUserFlags_;
    const UserFlagTable* userFlags_{nullptr};
    std::vector<Diagnostic>* diagnostics_{nullptr};
    std::vector<fo4::pex::PexDebugFunction> debug_;
    int tempCounter_{0};
    bool emitDebugOnly_{true};
    bool emitBetaOnly_{true};

    std::uint32_t conditionalMask() const { return userFlags_->maskFor("conditional"); }
    std::optional<std::string> excludedBy(const Binding& binding) const;

    ScriptIndex& index_;
};

}  // namespace fo4::papyrus

namespace fo4::papyrus {

struct PapyrusCompileOptions {
    std::vector<std::filesystem::path> importRoots;
    std::optional<std::filesystem::path> flagFile;
    bool emitDebugInfo{true};
    bool emitDebugOnlyCode{true};
    bool emitBetaOnlyCode{true};
    std::string userName;
    std::string computerName;
    std::int64_t compilationTime{0};
};

struct PapyrusCompileResult {
    const Script* script{nullptr};
    std::unique_ptr<fo4::pex::PexFile> pex;
    std::vector<Diagnostic> diagnostics;
    bool sourcesComplete{true};

    bool success() const { return pex != nullptr; }
};

PapyrusCompileResult compileScript(ScriptIndex& index, const Script* script,
                                   const std::string& sourceFileName,
                                   const PapyrusCompileOptions& options);

}  // namespace fo4::papyrus

namespace fo4::papyrus {

class CompileStagingError : public std::runtime_error {
public:
    using std::runtime_error::runtime_error;
};

struct CompilePlan {
    std::string workDir;
    std::string target;
    std::string importArg;
    std::string outDir;
    std::optional<std::filesystem::path> stagingDir;
};

std::optional<std::filesystem::path> stageNamespacedScripts(
    const std::vector<std::filesystem::path>& files, const std::filesystem::path& staging);

CompilePlan planCompile(const std::string& source, const std::string& output,
                        const std::string& importsText,
                        const std::vector<std::filesystem::path>& baseImports);

void removeCompileStaging(const CompilePlan& plan);

}  // namespace fo4::papyrus

namespace fo4::papyrus {

class CreationKitFidelity {
public:
    static void normalize(fo4::pex::PexFile& pex, ScriptIndex& index);
};

}  // namespace fo4::papyrus

namespace fo4::papyrus {

class DecompileService {
public:
    static std::string decompile(const std::string& source, const std::string& output,
                                 bool assembly, bool write);
};

}

namespace fo4::papyrus {

bool isKnownEventName(std::string_view name);

class Decompiler {
public:
    static std::string toSource(const fo4::pex::PexFile& pex);
    static std::string disassemble(const fo4::pex::PexFile& pex);

private:
    static void emitFunction(std::ostringstream& sb, const fo4::pex::PexObject& obj,
                             const fo4::pex::PexFunction& fn,
                             const std::unordered_map<int, std::string>& flagNames,
                             std::string_view indent,
                             std::optional<std::string> nameOverride = std::nullopt);
    static std::string decompileBody(const fo4::pex::PexObject& obj, const fo4::pex::PexFunction& fn,
                                     std::string indent, bool inlineTemps);
    static void dumpFn(std::ostringstream& sb, const fo4::pex::PexFunction& fn, std::string_view indent);
    static std::string asmBody(const fo4::pex::PexFunction& fn, std::string_view indent);
};

}  // namespace fo4::papyrus

namespace fo4::papyrus {

inline constexpr std::uint64_t k_shadow_compare_limit = 8ull * 1024ull * 1024ull;

bool holds_no_script_archive(std::string_view archive_name);

// Invariant: lowest priority first, Fallout4.esm archives always included.
std::vector<std::filesystem::path> loaded_script_archives(const std::filesystem::path& data_dir,
                                                         std::span<const std::string> plugin_names);

archive::AssetOpenResult open_script_assets(const std::filesystem::path& data_dir,
                                            std::span<const std::string> plugin_names);

struct ScriptArchiveCopy {
  std::string archive;
  std::uint64_t size{0};
  std::int64_t archive_modified_unix{0};
};

struct ScriptShadow {
  std::string script;
  std::string loose_file;
  std::uint64_t loose_size{0};
  std::int64_t loose_modified_unix{0};
  std::vector<ScriptArchiveCopy> archive_copies;
  std::optional<bool> identical;
};

struct ScriptShadowReport {
  bool scripts_folder_found{false};
  std::size_t loose_scripts{0};
  std::size_t archives_checked{0};
  std::vector<std::string> unreadable_archives;
  std::string scan_error;
  std::vector<ScriptShadow> shadows;
};

ScriptShadowReport find_loose_script_shadows(const std::filesystem::path& data_dir,
                                             std::span<const std::string> plugin_names);

}  // namespace fo4::papyrus
