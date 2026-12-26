#pragma once

#include "support_test_common.hpp"
#include <atomic>
#include <cctype>
#include <charconv>
#include <cstdio>
#include <cstdlib>
#include <fo4/papyrus/ast.hpp>
#include <fo4/papyrus/code_generator.hpp>
#include <fo4/papyrus/diagnostic.hpp>
#include <fo4/papyrus/parser.hpp>
#include <fo4/pex/pex.hpp>
#include <random>
#include <sstream>
#include <system_error>

// --- papyrus_scratch_root.hpp ---
namespace fo4::papyrus::test {

class ScratchRoot {
public:
  explicit ScratchRoot(std::string_view tag) {
    static std::atomic<unsigned> counter{0};
    path_ = std::filesystem::temp_directory_path() /
            ("fo4re-" + std::string(tag) + "-" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" +
             std::to_string(counter.fetch_add(1)));
    std::filesystem::create_directories(path_);
  }

  ~ScratchRoot() {
    std::error_code error;
    std::filesystem::remove_all(path_, error);
  }

  ScratchRoot(const ScratchRoot&) = delete;
  ScratchRoot& operator=(const ScratchRoot&) = delete;

  const std::filesystem::path& path() const { return path_; }

  std::filesystem::path write(const std::string& relative, const std::string& content = {}) const {
    const auto file = path_ / relative;
    std::filesystem::create_directories(file.parent_path());
    std::ofstream out(file, std::ios::binary);
    out << content;
    return file;
  }

private:
  std::filesystem::path path_;
};

}

// --- papyrus_corpus_roots.hpp ---
namespace fo4::papyrus::test {

inline char rootListSeparator() {
#ifdef _WIN32
    return ';';
#else
    return ':';
#endif
}

inline std::string trimmed(std::string_view text) {
    std::size_t begin = 0;
    while (begin < text.size() && std::isspace(static_cast<unsigned char>(text[begin]))) ++begin;
    std::size_t end = text.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(text[end - 1]))) --end;
    return std::string(text.substr(begin, end - begin));
}

inline bool endsWithIgnoreCase(std::string_view value, std::string_view suffix) {
    if (value.size() < suffix.size()) return false;
    const auto tail = value.substr(value.size() - suffix.size());
    for (std::size_t i = 0; i < suffix.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(tail[i])) !=
            std::tolower(static_cast<unsigned char>(suffix[i]))) {
            return false;
        }
    }
    return true;
}

// A staged .pex corpus must be present when FO4RE_PEX_REQUIRE=1; a skip would look green.
inline void skipOrFailPexCorpus(const char* message) {
    const char* require = std::getenv("FO4RE_PEX_REQUIRE");
    if (require == nullptr || std::string_view(require) != "1") GTEST_SKIP() << message;
    FAIL() << message;
}

// Only an unset or empty value may fall back; anything else must parse as a positive integer.
inline std::size_t corpusFloor(const char* variable, std::size_t fallback) {
    const char* raw = std::getenv(variable);
    if (raw == nullptr || *raw == '\0') return fallback;
    const std::string_view text(raw);
    long long value = 0;
    const auto parsed = std::from_chars(text.data(), text.data() + text.size(), value);
    if (parsed.ec != std::errc{} || parsed.ptr != text.data() + text.size() || value <= 0) {
        ADD_FAILURE() << variable << " must be a positive integer, not '" << text << "'";
        return fallback;
    }
    return static_cast<std::size_t>(value);
}

inline std::vector<std::filesystem::path> rootsFromEnv(const char* variable) {
    std::vector<std::filesystem::path> roots;
    const char* raw = std::getenv(variable);
    if (!raw || !*raw) return roots;
    std::istringstream stream(raw);
    std::string part;
    while (std::getline(stream, part, rootListSeparator())) {
        const auto cleaned = trimmed(part);
        if (!cleaned.empty() && std::filesystem::is_directory(cleaned)) {
            roots.emplace_back(cleaned);
        }
    }
    return roots;
}

inline std::vector<std::filesystem::path> enumerateFiles(const std::filesystem::path& root,
                                                         std::string_view extension) {
    std::vector<std::filesystem::path> files;
    std::vector<std::filesystem::path> stack{root};
    std::error_code ec;
    while (!stack.empty()) {
        const auto dir = stack.back();
        stack.pop_back();
        for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end;
             it.increment(ec)) {
            std::error_code statusEc;
            const auto& entry = *it;
            if (entry.is_symlink(statusEc)) continue;
            if (entry.is_directory(statusEc)) {
                stack.push_back(entry.path());
            } else if (entry.is_regular_file(statusEc) &&
                       endsWithIgnoreCase(entry.path().extension().string(), extension)) {
                files.push_back(entry.path());
            }
        }
    }
    std::sort(files.begin(), files.end());
    return files;
}

struct StratifiedSample {
    std::size_t stride{1};
    std::vector<std::filesystem::path> files;
};

inline std::string sampleSortKey(const std::filesystem::path& file,
                                 const std::vector<std::filesystem::path>& roots) {
    const auto normal = file.lexically_normal();
    auto relative = normal;
    for (const auto& root : roots) {
        const auto candidate = normal.lexically_relative(root.lexically_normal());
        if (!candidate.empty() && candidate.begin()->string() != "..") {
            relative = candidate;
            break;
        }
    }
    auto key = relative.generic_string();
    for (auto& ch : key) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return key;
}

inline StratifiedSample stratifiedSample(const std::vector<std::filesystem::path>& files,
                                         const std::vector<std::filesystem::path>& roots,
                                         std::size_t limit) {
    std::vector<std::pair<std::string, std::filesystem::path>> keyed;
    keyed.reserve(files.size());
    for (const auto& file : files) keyed.emplace_back(sampleSortKey(file, roots), file);
    std::sort(keyed.begin(), keyed.end());

    const auto total = keyed.size();
    StratifiedSample sample;
    if (limit != 0 && total > limit) sample.stride = (total + limit - 1) / limit;
    for (std::size_t i = 0; i < total; i += sample.stride) {
        sample.files.push_back(keyed[i].second);
    }
    return sample;
}

}  // namespace fo4::papyrus::test

// --- papyrus_pex_comparer.hpp ---
namespace fo4::papyrus::test {

using namespace fo4::pex;

inline bool cmpIequals(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (std::size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

inline bool cmpStartsWith(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() && text.substr(0, prefix.size()) == prefix;
}

inline std::string cmpLower(std::string_view text) {
    std::string out(text);
    for (auto& ch : out) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    return out;
}

inline std::string normaliseName(const std::string& name) {
    if (cmpStartsWith(name, "::temp")) return "::temp";
    if (cmpStartsWith(name, "::mangled_")) return "::mangled";
    return cmpLower(name);
}

inline std::string operand(const PexValue& value) {
    switch (value.type) {
        case PexValueType::Identifier:
            return normaliseName(value.str);
        case PexValueType::String:
            return "\"" + value.str + "\"";
        case PexValueType::Integer:
            return std::to_string(value.int_);
        case PexValueType::Float: {
            char buffer[32];
            std::snprintf(buffer, sizeof(buffer), "%.6f", static_cast<double>(value.float_));
            return buffer;
        }
        case PexValueType::Bool:
            return value.bool_ ? "true" : "false";
        default:
            return "None";
    }
}

inline std::string normalise(const PexInstruction& instruction) {
    std::string out = instruction.mnemonic;
    for (const auto& arg : instruction.args) out += " " + operand(arg);
    return out;
}

inline std::string functionDifference(const PexFunction& fn, const PexFunction& ourFn) {
    if (fn.isNative != ourFn.isNative) return "native flag";
    if (fn.isGlobal != ourFn.isGlobal) return "global flag";
    if (!cmpIequals(fn.returnType, ourFn.returnType)) {
        return "returns " + fn.returnType + " vs " + ourFn.returnType;
    }
    if (fn.params.size() != ourFn.params.size()) return "parameter count";

    const std::size_t shared = std::min(fn.instructions.size(), ourFn.instructions.size());
    for (std::size_t i = 0; i < shared; ++i) {
        const std::string a = normalise(fn.instructions[i]);
        const std::string b = normalise(ourFn.instructions[i]);
        if (a != b) {
            return "[" + std::to_string(i) + "] original: " + a + " | ours: " + b;
        }
    }
    if (fn.instructions.size() != ourFn.instructions.size()) {
        return std::to_string(fn.instructions.size()) + " instructions vs " +
               std::to_string(ourFn.instructions.size());
    }
    return std::string();
}

inline std::string firstDifference(const PexObject& theirs, const PexObject& ours) {
    if (!cmpIequals(theirs.parentClassName, ours.parentClassName)) {
        return "parent '" + theirs.parentClassName + "' vs '" + ours.parentClassName + "'";
    }

    for (const auto& state : theirs.states) {
        const auto* ourState = [&]() -> const PexState* {
            for (const auto& s : ours.states) {
                if (cmpIequals(s.name, state.name)) return &s;
            }
            return nullptr;
        }();
        if (!ourState) return "missing state '" + state.name + "'";

        for (const auto& fn : state.functions) {
            const PexFunction* ourFn = nullptr;
            for (const auto& f : ourState->functions) {
                if (cmpIequals(f.name, fn.name)) {
                    ourFn = &f;
                    break;
                }
            }
            if (!ourFn) return "missing function " + fn.name;

            const auto difference = functionDifference(fn, *ourFn);
            if (!difference.empty()) return fn.name + ": " + difference;
        }

        for (const auto& fn : ourState->functions) {
            bool found = false;
            for (const auto& f : state.functions) {
                if (cmpIequals(f.name, fn.name)) {
                    found = true;
                    break;
                }
            }
            if (!found) return "extra function " + fn.name;
        }
    }

    for (const auto& property : theirs.properties) {
        const PexProperty* ourProperty = nullptr;
        for (const auto& p : ours.properties) {
            if (cmpIequals(p.name, property.name)) {
                ourProperty = &p;
                break;
            }
        }
        if (!ourProperty) return "missing property " + property.name;
        if (property.flags != ourProperty->flags) {
            return "property " + property.name + " flags";
        }
        if (property.userFlags != ourProperty->userFlags) {
            return "property " + property.name + " user flags";
        }
    }

    return std::string();
}

}  // namespace fo4::papyrus::test

// --- papyrus_codegen_fixture.hpp ---
namespace fo4::papyrus::codegen_test {

inline std::string uniqueRoot() {
    const auto base = std::filesystem::temp_directory_path() / "fo4re-codegen";
    std::filesystem::create_directories(base);
    static const auto processToken = std::random_device{}();
    static std::atomic<unsigned> counter{0};
    return (base / (std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()) + "-" +
                    std::to_string(processToken) + "-" + std::to_string(counter.fetch_add(1))))
        .string();
}

struct CompileResult {
    bool success{false};
    bool sourcesComplete{false};
    std::unique_ptr<fo4::pex::PexFile> pex;
    std::vector<Diagnostic> diagnostics;
};

struct CodegenFixture {
    std::string root = uniqueRoot();
    ScriptIndex index;

    ~CodegenFixture() {
        std::error_code error;
        std::filesystem::remove_all(root, error);
    }

    void write(std::string_view scriptName, std::string_view source) {
        std::string relative(scriptName);
        std::replace(relative.begin(), relative.end(), ':', '/');
        const auto path = std::filesystem::path(root) / (relative + ".psc");
        std::filesystem::create_directories(path.parent_path());
        std::ofstream out(path);
        out << source;
    }

    CompileResult compile(std::string_view scriptName, bool emitDebugOnly = true) {
        index.addRoot(root);
        const Script* script = index.resolve(scriptName);
        if (script == nullptr) throw std::runtime_error("script not resolved: " + std::string(scriptName));

        CompileResult result;
        if (script->hasErrors()) {
            result.diagnostics = script->diagnostics;
            result.sourcesComplete = false;
            return result;
        }

        result.diagnostics = declarationCheck(*script);
        for (const auto& d : result.diagnostics) {
            if (d.severity == Severity::Error) return result;
        }

        const auto resolution = Resolver(index).resolve(script);
        result.diagnostics.insert(result.diagnostics.end(), resolution.diagnostics.begin(),
                                  resolution.diagnostics.end());

        TypeChecker checker(index);
        const auto checked = checker.check(resolution);
        result.diagnostics.insert(result.diagnostics.end(), checked.begin(), checked.end());
        for (const auto& d : result.diagnostics) {
            if (d.severity == Severity::Error) {
                result.sourcesComplete = resolution.baseChainComplete;
                return result;
            }
        }

        CodeGenOptions options;
        options.sourceFileName = std::string(scriptName) + ".psc";
        options.emitDebugInfo = true;
        options.emitDebugOnlyCode = emitDebugOnly;
        CodeGenerator generator(index);
        std::vector<Diagnostic> genDiags;
        auto* pex = generator.generate(*script, resolution, options, genDiags);
        result.diagnostics.insert(result.diagnostics.end(), genDiags.begin(), genDiags.end());
        result.sourcesComplete = resolution.baseChainComplete;
        if (pex) {
            result.success = true;
            result.pex.reset(pex);
        }
        return result;
    }

    fo4::pex::PexObject compileObject(std::string_view scriptName) {
        auto result = compile(scriptName);
        if (!result.success) {
            std::string joined;
            for (const auto& d : result.diagnostics) joined += d.toString() + " | ";
            throw std::runtime_error("compilation should succeed; diagnostics were: " + joined);
        }
        if (result.pex == nullptr || result.pex->objects.size() != 1) {
            throw std::runtime_error("compilation should yield exactly one object");
        }
        return std::move(result.pex->objects[0]);
    }

    void writeWithScriptObject() { write("ScriptObject", "Scriptname ScriptObject Native Hidden\n"); }
};

inline std::string operand(const fo4::pex::PexValue& v) {
    switch (v.type) {
        case fo4::pex::PexValueType::Identifier:
            return v.str.rfind("::temp", 0) == 0 ? "T" : v.str;
        case fo4::pex::PexValueType::String: {
            std::string out = "\"";
            for (const char ch : v.str) {
                if (ch == '"') out += "\\\"";
                else out += ch;
            }
            out += "\"";
            return out;
        }
        case fo4::pex::PexValueType::Integer:
            return std::to_string(v.int_);
        case fo4::pex::PexValueType::Float: {
            char buffer[32];
            std::snprintf(buffer, sizeof(buffer), "%.3g", static_cast<double>(v.float_));
            std::string text = buffer;
            if (text.find('.') == std::string::npos) text += ".0";
            return text;
        }
        case fo4::pex::PexValueType::Bool:
            return v.bool_ ? "true" : "false";
        default:
            return "None";
    }
}

inline const fo4::pex::PexFunction& function(const fo4::pex::PexObject& obj, std::string_view name,
                                             std::string_view state = "") {
    const fo4::pex::PexFunction* found = nullptr;
    for (const auto& s : obj.states) {
        if (s.name != state) continue;
        for (const auto& fn : s.functions) {
            if (found == nullptr && fn.name == name) found = &fn;
        }
    }
    if (found == nullptr) {
        throw std::runtime_error("no function " + std::string(name) + " in state '" +
                                 std::string(state) + "'");
    }
    return *found;
}

inline std::vector<std::string> listing(const fo4::pex::PexFunction& fn) {
    std::vector<std::string> out;
    for (const auto& instruction : fn.instructions) {
        std::string line = instruction.mnemonic;
        for (const auto& arg : instruction.args) line += " " + operand(arg);
        out.push_back(std::move(line));
    }
    return out;
}

}  // namespace fo4::papyrus::codegen_test
