#include "fo4/pex_analysis/script_set.hpp"
#include <algorithm>
#include <exception>
#include <optional>
#include <unordered_set>
#include <fo4/io/path_text.hpp>
#include <cctype>
#include <filesystem>
#include <map>
#include <stdexcept>
#include <utility>
#include <string_view>
#include <unordered_map>

namespace fo4::pex_analysis {

namespace {

std::string fold(std::string_view text) {
  std::string out(text);
  for (char& ch : out) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch + 32);
  }
  return out;
}

std::string set_name_of(std::string_view object_name) {
  std::string name = fold(object_name);
  std::replace(name.begin(), name.end(), ':', '/');
  return name;
}

bool is_name_operand(const fo4::pex::PexValue& value) {
  return value.type == fo4::pex::PexValueType::Identifier || value.type == fo4::pex::PexValueType::String;
}

bool is_blank(std::string_view text) { return text.find_first_not_of(" \t\r\n") == std::string_view::npos; }

const fo4::pex::PexFunction* find_default_state_function(const fo4::pex::PexObject& object, std::string_view name) {
  for (const auto& state : object.states) {
    if (!state.name.empty()) continue;
    for (const auto& function : state.functions) {
      if (pex_name_equal(function.name, name)) return &function;
    }
  }
  return nullptr;
}

struct FunctionEntry {
  const std::string* state;
  std::string name;
  const fo4::pex::PexFunction* function;
};

std::vector<FunctionEntry> ordered_functions(const fo4::pex::PexObject& object) {
  std::vector<FunctionEntry> entries;
  for (const auto& state : object.states) {
    for (const auto& function : state.functions) entries.push_back({&state.name, function.name, &function});
  }
  for (const auto& property : object.properties) {
    if (property.readHandler) entries.push_back({nullptr, property.name + ".get", &*property.readHandler});
    if (property.writeHandler) entries.push_back({nullptr, property.name + ".set", &*property.writeHandler});
  }
  std::stable_sort(entries.begin(), entries.end(), [](const FunctionEntry& left, const FunctionEntry& right) {
    if ((left.state == nullptr) != (right.state == nullptr)) return left.state == nullptr;
    if (left.state != nullptr && *left.state != *right.state) return *left.state < *right.state;
    return left.name < right.name;
  });
  return entries;
}

std::optional<std::string> receiver_type(const fo4::pex::PexObject& object, const fo4::pex::PexFunction& function,
                                         const fo4::pex::PexValue& receiver) {
  if (receiver.type != fo4::pex::PexValueType::Identifier) return std::nullopt;
  if (pex_name_equal(receiver.str, "self")) return object.name;
  for (const auto& param : function.params) {
    if (pex_name_equal(param.name, receiver.str)) return param.type;
  }
  for (const auto& local : function.locals) {
    if (pex_name_equal(local.name, receiver.str)) return local.type;
  }
  for (const auto& variable : object.variables) {
    if (pex_name_equal(variable.name, receiver.str)) return variable.type;
  }
  return std::nullopt;
}

void collect_object(ScriptLibrary& library, const fo4::pex::PexObject& object, ScriptCensus& census) {
  constexpr auto method_op = static_cast<std::uint8_t>(PexOp::CallMethod);
  constexpr auto parent_op = static_cast<std::uint8_t>(PexOp::CallParent);
  constexpr auto static_op = static_cast<std::uint8_t>(PexOp::CallStatic);
  for (const auto& entry : ordered_functions(object)) {
    const auto& instructions = entry.function->instructions;
    for (std::size_t index = 0; index < instructions.size(); ++index) {
      const auto& instruction = instructions[index];
      if (!pex_is_call(instruction.opCode)) continue;
      const auto name_at = pex_call_operand_index(instruction.opCode, PexOperandRole::FunctionName);
      if (instruction.args.size() <= name_at || !is_name_operand(instruction.args[name_at])) continue;
      const std::string& called = instruction.args[name_at].str;
      std::optional<std::string> target;
      if (instruction.opCode == parent_op) {
        if (!object.parentClassName.empty()) target = object.parentClassName;
      } else if (instruction.opCode == static_op) {
        const auto script_at = pex_call_operand_index(instruction.opCode, PexOperandRole::OwningScript);
        if (instruction.args.size() <= script_at || !is_name_operand(instruction.args[script_at])) continue;
        target = instruction.args[script_at].str;
      } else {
        const auto receiver_at = pex_call_operand_index(instruction.opCode, PexOperandRole::Receiver);
        if (instruction.args.size() <= receiver_at) continue;
        target = receiver_type(object, *entry.function, instruction.args[receiver_at]);
      }

      std::unordered_set<std::string> visited;
      const fo4::pex::PexFunction* declared = nullptr;
      const fo4::pex::PexFunction* native_declaration = nullptr;
      std::string declaring;  // Invariant: the first class on the walk that declares called.
      std::string native_owner;
      std::string current = target.value_or(std::string());
      while (!is_blank(current)) {
        const auto* owner = library.find_object(current);
        if (owner == nullptr) break;
        if (!visited.insert(fold(current)).second) {
          declared = native_declaration = nullptr;
          break;
        }
        declared = find_default_state_function(*owner, called);
        if (declared != nullptr && declaring.empty()) declaring = owner->name;
        if (declared != nullptr && (instruction.opCode != method_op || !declared->isNative)) break;
        if (native_declaration == nullptr) {
          native_declaration = declared;
          native_owner = owner->name;
        }
        current = owner->parentClassName;
      }
      if (declared == nullptr) {
        declared = native_declaration;
        declaring = native_owner;
      }
      if (declared == nullptr) {
        census.unresolved.push_back(object.name + "[" + (entry.state != nullptr ? *entry.state : "<property>") + "]." +
                                    entry.name + "+" + std::to_string(index) + ": no resolved declaration for " +
                                    (target ? *target : "<unknown>") + "." + called);
        continue;
      }
      if (!declared->isNative) {
        ++census.script_calls;
        continue;
      }
      census.sites.push_back(
          {object.name, entry.name, index, instruction.opCode == static_op, *target, called, declaring});
    }
  }
}

}  // namespace

ScriptLibrary::ScriptLibrary(const fo4::archive::AssetResolver& resolver, std::span<const ScriptWinner> winners)
    : resolver_(&resolver), winners_(winners) {}

const fo4::pex::PexFile* ScriptLibrary::file_at(std::size_t winner_index) {
  if (winner_index >= winners_.size()) return nullptr;
  const auto cached = files_.find(winner_index);
  if (cached != files_.end()) return cached->second.get();
  std::unique_ptr<fo4::pex::PexFile> parsed;
  try {
    const auto bytes = resolver_->read(winners_[winner_index].winner.location);
    std::vector<std::uint8_t> raw(bytes.size());
    std::transform(bytes.begin(), bytes.end(), raw.begin(),
                   [](std::byte value) { return static_cast<std::uint8_t>(value); });
    parsed = std::make_unique<fo4::pex::PexFile>(fo4::pex::PexFile::fromBytes(raw));
  } catch (const std::exception&) {
    parsed.reset();
  }
  return files_.emplace(winner_index, std::move(parsed)).first->second.get();
}

const fo4::pex::PexObject* ScriptLibrary::find_object(std::string_view object_name) {
  const auto wanted = set_name_of(object_name);
  const auto it = std::lower_bound(winners_.begin(), winners_.end(), wanted,
                                   [](const ScriptWinner& winner, const std::string& name) {
                                     return winner.winner.name < name;
                                   });
  if (it == winners_.end() || it->winner.name != wanted) return nullptr;
  const auto* file = file_at(static_cast<std::size_t>(it - winners_.begin()));
  if (file == nullptr) return nullptr;
  for (const auto& object : file->objects) {
    if (pex_name_equal(object.name, object_name)) return &object;
  }
  return nullptr;
}

bool parent_chain_valid(ScriptLibrary& library, std::string_view object_name) {
  std::unordered_set<std::string> visited;
  std::string name(object_name);
  while (const auto* object = library.find_object(name)) {
    if (!visited.insert(fold(object->name)).second) return false;
    if (object->parentClassName.empty()) return true;
    name = object->parentClassName;
  }
  return false;
}

ScriptCensus collect_script_census(ScriptLibrary& library) {
  ScriptCensus census;
  for (std::size_t i = 0; i < library.size(); ++i) {
    const auto* file = library.file_at(i);
    if (file == nullptr) {
      census.unreadable.push_back(library.winner(i).winner.name);
      continue;
    }
    for (const auto& object : file->objects) {
      ++census.objects;
      collect_object(library, object, census);
    }
  }
  return census;
}

}  // namespace fo4::pex_analysis


// --- merged from script_set.cpp ---
namespace fo4::pex_analysis {

namespace {

std::string lower(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return out;
}

bool ends_with(const std::string& text, std::string_view suffix) {
  return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

// Requires the name to be usable as a cache file path, as the C# SafeName rule demands.
bool is_safe_script_name(std::string_view name) {
  if (name.empty() || name.front() == '/' || name.find(':') != std::string_view::npos) return false;
  for (const char ch : name) {
    if (ch == '\0' || ch == '<' || ch == '>' || ch == '"' || ch == '|' || ch == '?' || ch == '*') return false;
  }
  std::size_t start = 0;
  while (start <= name.size()) {
    const auto end = std::min(name.find('/', start), name.size());
    const auto part = name.substr(start, end - start);
    if (part.empty() || part == "." || part == ".." || part.back() == '.' || part.back() == ' ') return false;
    start = end + 1;
  }
  return true;
}

bool outranks(const ScriptCandidate& candidate, const ScriptCandidate& other) {
  if (candidate.kind != other.kind) return candidate.kind > other.kind;
  if (candidate.load_index != other.load_index) return candidate.load_index > other.load_index;
  return candidate.container > other.container;
}

std::size_t loose_root_index(const fo4::archive::AssetResolver& resolver, const std::filesystem::path& file) {
  const auto& roots = resolver.roots();
  for (std::size_t i = 0; i < roots.size(); ++i) {
    const auto relative = file.lexically_relative(roots[i]);
    if (!relative.empty() && *relative.begin() != std::filesystem::path("..")) return i;
  }
  throw std::logic_error("loose script is outside every resolver root");
}

}  // namespace

std::string normalize_script_name(std::string_view data_relative_path) {
  constexpr std::string_view scripts_prefix = "scripts/";
  constexpr std::string_view pex_suffix = ".pex";
  auto name = fo4::archive::normalize_asset_path(data_relative_path);
  if (name.starts_with(scripts_prefix)) name.erase(0, scripts_prefix.size());
  if (name.ends_with(pex_suffix)) name.resize(name.size() - pex_suffix.size());
  return name;
}

std::optional<std::string> script_name_from_entry(std::string_view entry_path) {
  constexpr std::string_view scripts_prefix = "scripts/";
  constexpr std::string_view pex_suffix = ".pex";
  std::string normalized = lower(entry_path);
  std::replace(normalized.begin(), normalized.end(), '\\', '/');
  const auto first = normalized.find_first_not_of('/');
  normalized.erase(0, first == std::string::npos ? normalized.size() : first);
  if (!normalized.starts_with(scripts_prefix)) return std::nullopt;
  std::string relative = normalized.substr(scripts_prefix.size());
  if (!ends_with(relative, pex_suffix)) return std::nullopt;
  relative.resize(relative.size() - pex_suffix.size());
  if (!is_safe_script_name(relative)) return std::nullopt;
  return relative;
}

std::vector<ScriptCandidate> enumerate_script_candidates(const fo4::archive::AssetResolver& resolver,
                                                         std::span<const std::int32_t> root_load_index) {
  if (!root_load_index.empty() && root_load_index.size() != resolver.roots().size()) {
    throw std::invalid_argument("a script set requires one load index per resolver root");
  }
  std::vector<ScriptCandidate> candidates;
  for (const auto& listing : resolver.list("Scripts", ".pex", true)) {
    auto name = script_name_from_entry(listing.path);
    if (!name) continue;
    ScriptCandidate candidate;
    candidate.name = std::move(*name);
    candidate.path = listing.path;
    candidate.location = listing.location;
    candidate.kind = listing.location.origin == fo4::archive::AssetOrigin::loose ? ScriptSourceKind::loose
                                                                                : ScriptSourceKind::archive;
    candidate.size = listing.size;
    if (candidate.kind == ScriptSourceKind::loose) {
      const auto root = loose_root_index(resolver, listing.location.loose_path);
      candidate.container = fo4::io::utf8(listing.location.loose_path);
      candidate.load_index = root_load_index.empty()
                                 ? static_cast<std::int32_t>(resolver.roots().size() - 1 - root)
                                 : root_load_index[root];
    } else {
      candidate.container = fo4::io::utf8(resolver.archives()[listing.location.archive].path());
      candidate.load_index = static_cast<std::int32_t>(listing.location.archive);
    }
    candidates.push_back(std::move(candidate));
  }
  return candidates;
}

std::vector<ScriptWinner> resolve_script_set(std::span<const ScriptCandidate> candidates) {
  std::map<std::string, std::vector<std::size_t>> groups;
  for (std::size_t i = 0; i < candidates.size(); ++i) groups[candidates[i].name].push_back(i);
  std::vector<ScriptWinner> winners;
  winners.reserve(groups.size());
  for (const auto& group : groups) {
    std::size_t best = group.second.front();
    for (const auto index : group.second) {
      if (outranks(candidates[index], candidates[best])) best = index;
    }
    winners.push_back({candidates[best], best, group.second.size() - 1});
  }
  return winners;
}

std::vector<ScriptWinner> resolve_script_set(const fo4::archive::AssetResolver& resolver,
                                             std::span<const std::int32_t> root_load_index) {
  const auto candidates = enumerate_script_candidates(resolver, root_load_index);
  return resolve_script_set(std::span<const ScriptCandidate>(candidates));
}

}  // namespace fo4::pex_analysis


// --- merged from parent_chain.cpp ---
namespace fo4::pex_analysis {
namespace {

std::unordered_map<std::string, const fo4::pex::PexObject*> index_objects(
    std::span<const fo4::pex::PexFile* const> files) {
  std::unordered_map<std::string, const fo4::pex::PexObject*> by_name;
  for (const auto* file : files) {
    if (file == nullptr) continue;
    for (const auto& object : file->objects) by_name.try_emplace(fold(object.name), &object);
  }
  return by_name;
}

std::unordered_set<std::string> fold_seeds(std::span<const std::string> seedTypes) {
  std::unordered_set<std::string> seeds;
  seeds.reserve(seedTypes.size());
  for (const auto& seed : seedTypes) seeds.insert(fold(seed));
  return seeds;
}

}  // namespace

PexChainReport validate_parent_chains(std::span<const fo4::pex::PexFile* const> files,
                                      std::span<const std::string> seedTypes,
                                      std::size_t depthLimit) {
  PexChainReport report;
  const auto by_name = index_objects(files);
  const auto seeds = fold_seeds(seedTypes);

  for (std::size_t f = 0; f < files.size(); ++f) {
    const auto* file = files[f];
    if (file == nullptr) continue;
    for (std::size_t o = 0; o < file->objects.size(); ++o) {
      const auto& object = file->objects[o];
      ++report.checkedObjects;
      PexChainFinding finding;
      finding.fileIndex = f;
      finding.objectIndex = o;
      finding.objectName = object.name;
      const auto finish = [&](PexChainProblem problem) {
        finding.problem = problem;
        finding.depth = finding.chain.size();
        report.findings.push_back(finding);
      };
      std::unordered_set<std::string> seen;
      std::string current = object.parentClassName;
      while (!current.empty() && !seeds.contains(fold(current))) {
        if (finding.chain.size() >= depthLimit) {
          finish(PexChainProblem::TooDeep);
          break;
        }
        finding.chain.push_back(current);
        if (!seen.insert(fold(current)).second) {
          finish(PexChainProblem::Cycle);
          break;
        }
        const auto next = by_name.find(fold(current));
        if (next == by_name.end()) {
          finish(PexChainProblem::MissingParent);
          break;
        }
        current = next->second->parentClassName;
      }
    }
  }
  return report;
}

}  // namespace fo4::pex_analysis

