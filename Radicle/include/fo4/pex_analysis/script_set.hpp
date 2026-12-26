#pragma once

#include "fo4/archive/assets.hpp"
#include "fo4/pex/pex.hpp"
#include "fo4/schema/vmad.hpp"

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

// --- opcodes.hpp ---
namespace fo4::pex_analysis {

inline constexpr std::size_t kNoIndex = static_cast<std::size_t>(-1);

enum class PexOp : std::uint8_t {
  Nop = 0,
  IAdd = 1,
  FAdd = 2,
  ISub = 3,
  FSub = 4,
  IMul = 5,
  FMul = 6,
  IDiv = 7,
  FDiv = 8,
  IMod = 9,
  Not = 10,
  INeg = 11,
  FNeg = 12,
  Assign = 13,
  Cast = 14,
  CmpEq = 15,
  CmpLt = 16,
  CmpLte = 17,
  CmpGt = 18,
  CmpGte = 19,
  Jmp = 20,
  JmpT = 21,
  JmpF = 22,
  CallMethod = 23,
  CallParent = 24,
  CallStatic = 25,
  Return = 26,
  StrCat = 27,
  PropGet = 28,
  PropSet = 29,
  ArrayCreate = 30,
  ArrayLength = 31,
  ArrayGetElement = 32,
  ArraySetElement = 33,
  ArrayFindElement = 34,
  ArrayRFindElement = 35,
  Is = 36,
  StructCreate = 37,
  StructGet = 38,
  StructSet = 39,
  ArrayFindStruct = 40,
  ArrayRFindStruct = 41,
  ArrayAdd = 42,
  ArrayInsert = 43,
  ArrayRemoveLast = 44,
  ArrayRemove = 45,
  ArrayClear = 46,
  ArrayGetAllMatchingStructs = 47,
};

inline bool pex_is_jump(std::uint8_t op) {
  return op >= static_cast<std::uint8_t>(PexOp::Jmp) &&
         op <= static_cast<std::uint8_t>(PexOp::JmpF);
}

inline bool pex_is_call(std::uint8_t op) {
  return op >= static_cast<std::uint8_t>(PexOp::CallMethod) &&
         op <= static_cast<std::uint8_t>(PexOp::CallStatic);
}

enum class PexOperandRole : std::uint8_t {
  None = 0,
  FunctionName = 1,
  Receiver = 2,
  OwningScript = 3,
  Result = 4,
};

// Invariant: only the three call opcodes carry roles, and only for their fixed operands.
// Invariant: an index at or past those fixed operands is None, so a variadic argument never has a role.
PexOperandRole pex_call_operand_role(std::uint8_t op, std::size_t index);

// Invariant: a role the opcode's table does not carry yields kNoIndex, never a guessed position.
std::size_t pex_call_operand_index(std::uint8_t op, PexOperandRole role);

inline bool pex_is_conditional_jump(std::uint8_t op) {
  return op == static_cast<std::uint8_t>(PexOp::JmpT) ||
         op == static_cast<std::uint8_t>(PexOp::JmpF);
}

inline bool pex_jump_offset(const fo4::pex::PexInstruction& instruction,
                            std::int64_t* out_offset) {
  if (!pex_is_jump(instruction.opCode)) return false;
  const std::size_t index =
      instruction.opCode == static_cast<std::uint8_t>(PexOp::Jmp) ? 0 : 1;
  if (instruction.args.size() <= index) return false;
  const auto& argument = instruction.args[index];
  if (argument.type != fo4::pex::PexValueType::Integer) return false;
  if (out_offset != nullptr) *out_offset = argument.int_;
  return true;
}

std::string pex_op_name(std::uint8_t op);
std::string pex_value_text(const fo4::pex::PexValue& value);

}

// --- script_set.hpp ---
namespace fo4::pex_analysis {

enum class ScriptSourceKind : std::uint8_t { archive = 0, loose = 1 };

struct ScriptCandidate {
  std::string name;  // invariant: lower case, relative to Scripts/, no ".pex"
  ScriptSourceKind kind{ScriptSourceKind::archive};  // invariant: matches location.origin
  std::string container;  // invariant: the loose payload path or the archive file path
  std::int32_t load_index{0};
  std::uint64_t size{0};
  std::string path;  // invariant: normalized data-relative path, ".pex" kept; empty for a caller-built candidate
  fo4::archive::AssetLocation location{};  // invariant: names the payload this candidate stands for; empty for a caller-built candidate
};

struct ScriptWinner {
  ScriptCandidate winner;
  std::size_t index{0};
  std::size_t replaced{0};
};

std::string normalize_script_name(std::string_view data_relative_path);
// Requires a "scripts/" entry whose name before ".pex" is a safe relative path; anything else yields nothing.
std::optional<std::string> script_name_from_entry(std::string_view entry_path);
// Requires one load index per resolver root, or none to take the root order as high to low priority.
// Requires resolver roots that do not overlap.
std::vector<ScriptCandidate> enumerate_script_candidates(const fo4::archive::AssetResolver& resolver,
                                                         std::span<const std::int32_t> root_load_index = {});
// Invariant: loose beats archive, then a higher load index wins, then the ordinally greater container path, and an exact tie keeps the first seen.
std::vector<ScriptWinner> resolve_script_set(std::span<const ScriptCandidate> candidates);
// Requires one load index per resolver root, or none to take the root order as high to low priority.
std::vector<ScriptWinner> resolve_script_set(const fo4::archive::AssetResolver& resolver,
                                             std::span<const std::int32_t> root_load_index = {});

}  // namespace fo4::pex_analysis

// --- callgraph.hpp ---
namespace fo4::pex_analysis {

enum class PexCallKind : std::uint8_t { Method = 0, Parent = 1, Static = 2 };

enum class PexAccessKind : std::uint8_t { Read = 0, Write = 1 };

enum class PexFunctionSlot : std::uint8_t {
  State = 0,
  PropertyRead = 1,
  PropertyWrite = 2,
};

struct PexFunctionRef {
  std::size_t fileIndex{kNoIndex};
  std::size_t objectIndex{kNoIndex};
  std::size_t stateIndex{kNoIndex};
  std::size_t functionIndex{kNoIndex};
  PexFunctionSlot slot{PexFunctionSlot::State};
  std::string objectName;
  std::string stateName;
  std::string functionName;
};

struct PexCallSite {
  PexFunctionRef caller;
  std::size_t instructionIndex{kNoIndex};
  PexCallKind kind{PexCallKind::Method};
  std::string objectName;
  std::string functionName;
  bool selfTarget{false};
  bool resolved{false};
  bool nativeTarget{false};
  PexFunctionRef target;
};

struct PexVariableAccess {
  PexFunctionRef function;
  std::size_t instructionIndex{kNoIndex};
  std::string name;
  std::string type;
  bool isProperty{false};
  PexAccessKind kind{PexAccessKind::Read};
};

struct PexScriptAnalysis {
  std::size_t fileIndex{kNoIndex};
  std::string sourceFileName;
  std::vector<PexFunctionRef> functions;
  std::vector<PexCallSite> calls;
  std::vector<PexVariableAccess> accesses;
};

struct PexCallGraph {
  std::vector<PexScriptAnalysis> scripts;
  std::vector<PexCallSite> calls;
  std::vector<PexFunctionRef> roots;
  std::size_t unresolvedCalls{0};
  std::size_t nativeCalls{0};
};

const fo4::pex::PexFunction* pex_function_at(const fo4::pex::PexFile& file,
                                             const PexFunctionRef& ref);

bool pex_ref_equal(const PexFunctionRef& left, const PexFunctionRef& right);

bool pex_name_equal(std::string_view left, std::string_view right);

bool pex_find_object(const fo4::pex::PexFile& file, const std::string& name,
                     std::size_t* outObjectIndex);

bool pex_find_function(const fo4::pex::PexObject& object, const std::string& name,
                       std::size_t* outStateIndex, std::size_t* outFunctionIndex);

PexCallGraph build_call_graph(std::span<const fo4::pex::PexFile* const> files);

}

// --- cfg.hpp ---
namespace fo4::pex_analysis {

enum class PexAnalysisStatus {
  Ok = 0,
  MalformedInstruction,
  JumpTargetOutOfRange,
};

std::string pex_analysis_status_text(PexAnalysisStatus status);

struct PexBasicBlock {
  std::size_t first{0};
  std::size_t count{0};
  std::vector<std::size_t> successors;
  std::vector<std::size_t> predecessors;
  bool reachable{false};
  bool isLoopHeader{false};
};

struct PexLoop {
  std::size_t headerBlock{kNoIndex};
  std::size_t latchBlock{kNoIndex};
  std::size_t backEdgeInstruction{kNoIndex};
  std::size_t headerInstruction{kNoIndex};
};

struct PexFunctionCfg {
  PexAnalysisStatus status{PexAnalysisStatus::Ok};
  std::size_t errorInstruction{kNoIndex};
  std::int64_t errorTarget{0};
  std::size_t exitBlock{kNoIndex};
  std::vector<PexBasicBlock> blocks;
  std::vector<PexLoop> loops;
  std::vector<std::size_t> unreachableBlocks;
};

PexFunctionCfg build_cfg(const fo4::pex::PexFunction& function);

std::size_t cfg_block_of(const PexFunctionCfg& cfg, std::size_t instructionIndex);

}

// --- script_library.hpp ---
namespace fo4::pex_analysis {

// Invariant: an object name is looked up without case, and a ':' in it stands for the '/' of the script's path.
// Invariant: a winner's payload is parsed on first use, and a payload that cannot be parsed holds no object and counts as unreadable.
// Requires the winners, ordered by name, and the resolver to outlive the library; a library is not thread-safe.
class ScriptLibrary {
public:
  ScriptLibrary(const fo4::archive::AssetResolver& resolver, std::span<const ScriptWinner> winners);

  std::size_t size() const noexcept { return winners_.size(); }
  const ScriptWinner& winner(std::size_t index) const { return winners_[index]; }
  // Invariant: null when no winner provides the object or its payload is unreadable.
  const fo4::pex::PexObject* find_object(std::string_view object_name);
  // Invariant: null when the payload is unreadable, or the index is at or past size().
  const fo4::pex::PexFile* file_at(std::size_t winner_index);

private:
  const fo4::archive::AssetResolver* resolver_;
  std::span<const ScriptWinner> winners_;
  std::unordered_map<std::size_t, std::unique_ptr<fo4::pex::PexFile>> files_;
};

// Invariant: a missing parent, an unreadable payload and a cycle are invalid; an object with no parent is valid; the walk has no depth limit.
bool parent_chain_valid(ScriptLibrary& library, std::string_view object_name);

struct CensusSite {
  std::string script;
  std::string function;
  std::size_t instruction{0};
  bool is_static{false};  // invariant: false for a method call and a parent call
  std::string target;
  std::string called_function;
  std::string declaring_class;  // invariant: the most derived class that declares called_function as native
};

struct ScriptCensus {
  std::size_t objects{0};
  std::vector<std::string> unreadable;  // invariant: set names of the unreadable payloads, ordered as the winners
  std::vector<CensusSite> sites;  // invariant: native call sites ordered by winner, object, state, function name, instruction
  std::size_t script_calls{0};
  std::vector<std::string> unresolved;
};

ScriptCensus collect_script_census(ScriptLibrary& library);

}  // namespace fo4::pex_analysis

// --- fragments.hpp ---
namespace fo4::pex_analysis {

struct PexFragmentTarget {
  std::uint16_t stage{0};
  std::int32_t stageIndex{0};
  std::string script;
  std::string function;
  bool scriptFound{false};
  bool functionFound{false};
  bool nativeTarget{false};
  PexFunctionRef target;
};

std::vector<PexFragmentTarget> resolve_fragments(
    const fo4::pex::PexFile& file,
    std::span<const fo4::QuestVmadFragment> fragments);

}

// --- native_catalogue.hpp ---
namespace fo4::pex_analysis {

struct PexNativeEntry {
  std::string script;
  std::string function;
  std::string state;
  std::string returnType;
  bool global{false};
  std::vector<fo4::pex::PexTypedName> params;
  std::size_t fileIndex{kNoIndex};
  std::size_t callSites{0};
};

struct PexNativeCatalogue {
  std::vector<PexNativeEntry> entries;  // invariant: sorted by lower-cased script then function, one entry per pair
  std::size_t calledEntries{0};
};

// Invariant: callSites counts call sites on the declaring script, including calls made through a child script.
PexNativeCatalogue build_native_catalogue(std::span<const fo4::pex::PexFile* const> files,
                                          const PexCallGraph* graph = nullptr);

struct PexNativeBindingReport {
  std::vector<PexNativeEntry> bound;
  std::vector<PexNativeEntry> unbound;
  std::size_t unboundCalled{0};
};

// Requires isBound to answer for the declaring script and function name as the catalogue spells them.
PexNativeBindingReport report_native_binding(
    const PexNativeCatalogue& catalogue,
    const std::function<bool(const std::string& script, const std::string& function)>& isBound);

std::string format_native_binding_report(const PexNativeBindingReport& report);

}  // namespace fo4::pex_analysis

// --- parent_chain.hpp ---
namespace fo4::pex_analysis {

inline constexpr std::size_t k_max_parent_depth = 64;

enum class PexChainProblem : std::uint8_t {
  MissingParent = 0,
  Cycle = 1,
  TooDeep = 2,
};

struct PexChainFinding {
  std::size_t fileIndex{kNoIndex};
  std::size_t objectIndex{kNoIndex};
  std::string objectName;
  PexChainProblem problem{PexChainProblem::MissingParent};
  std::size_t depth{0};
  std::vector<std::string> chain;  // invariant: the parent names walked, seed's parent first
};

struct PexChainReport {
  std::vector<PexChainFinding> findings;
  std::size_t checkedObjects{0};
};

// Invariant: a parent name in seedTypes ends its chain, because the caller knows that class outside the set.
PexChainReport validate_parent_chains(std::span<const fo4::pex::PexFile* const> files,
                                      std::span<const std::string> seedTypes,
                                      std::size_t depthLimit = k_max_parent_depth);

}  // namespace fo4::pex_analysis

// --- summary.hpp ---
namespace fo4::pex_analysis {

struct PexGoToState {
  PexFunctionRef function;
  std::string targetState;
  bool literal{false};
  bool knownState{false};
};

struct PexEventSummary {
  PexFunctionRef function;
  std::vector<std::string> calls;
};

struct PexObjectSummary {
  std::string name;
  std::string parentClassName;
  std::string autoStateName;
  std::vector<PexEventSummary> events;
  std::vector<PexGoToState> transitions;
  std::vector<std::string> referencedProperties;
  std::vector<std::string> writtenVariables;
};

struct PexScriptSummary {
  std::string sourceFileName;
  std::vector<PexObjectSummary> objects;
};

PexScriptSummary summarize_script(const PexCallGraph& graph, std::size_t fileIndex,
                                  const fo4::pex::PexFile& file);

}

// --- disasm.hpp ---
namespace fo4::pex_analysis {

struct PexDisasmOptions {
  bool structured{true};
};

struct PexDisasmResult {
  PexAnalysisStatus status{PexAnalysisStatus::Ok};
  bool structured{false};
  std::size_t errorInstruction{kNoIndex};
  std::int64_t errorTarget{0};
  std::string text;
};

PexDisasmResult disassemble_function(const fo4::pex::PexFunction& function,
                                     const PexDisasmOptions& options = {});

}
