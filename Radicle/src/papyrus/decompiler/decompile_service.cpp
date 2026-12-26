#include <fo4/papyrus/code_generator.hpp>
#include <fo4/io/path_text.hpp>
#include <fo4/text/encoding.hpp>
#include <fo4/papyrus/ast.hpp>
#include <fo4/io/atomic_write.hpp>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <fstream>
#include <iterator>
#include <set>
#include <sstream>
#include <stdexcept>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <sys/stat.h>
#endif
#include "decompiler_internal.hpp"

// --- Merged from decompiler/decompile_service.cpp ---
namespace fo4::papyrus {
namespace {

bool endsWithIgnoreCase(std::string_view value, std::string_view suffix) {
    if (value.size() < suffix.size()) return false;
    value.remove_prefix(value.size() - suffix.size());
    return std::equal(value.begin(), value.end(), suffix.begin(), [](unsigned char a, unsigned char b) {
        return std::tolower(a) == std::tolower(b);
    });
}

std::vector<std::uint8_t> readFileBytes(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary);
    if (!stream) throw std::runtime_error("Could not read '" + fo4::io::utf8(path) + "'.");
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(stream)),
                                     std::istreambuf_iterator<char>());
}

#ifdef _WIN32
bool isJunctionOrSymlink(const std::filesystem::path& path) {
    WIN32_FIND_DATAW data{};
    const auto handle = FindFirstFileW(path.c_str(), &data);
    if (handle == INVALID_HANDLE_VALUE) {
        throw std::runtime_error("Cannot inspect '" + fo4::io::utf8(path) + "': Windows error " +
                                 std::to_string(GetLastError()));
    }
    FindClose(handle);
    return (data.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0 &&
           (data.dwReserved0 == IO_REPARSE_TAG_MOUNT_POINT || data.dwReserved0 == IO_REPARSE_TAG_SYMLINK);
}
#endif

std::vector<std::filesystem::path> enumeratePexFiles(const std::filesystem::path& root) {
    std::vector<std::filesystem::path> files;
    std::vector<std::filesystem::path> stack{root};
    while (!stack.empty()) {
        const auto dir = stack.back();
        stack.pop_back();
        std::error_code ec;
        std::filesystem::directory_iterator it(dir, ec), end;
        if (ec) throw std::runtime_error("Cannot enumerate '" + fo4::io::utf8(dir) + "': " + ec.message());
        for (; it != end; it.increment(ec)) {
            if (ec) throw std::runtime_error("Cannot enumerate '" + fo4::io::utf8(dir) + "': " + ec.message());
            std::error_code statusEc;
            const auto& entry = *it;
            const auto status = entry.symlink_status(statusEc);
            if (statusEc) throw std::runtime_error("Cannot inspect '" + fo4::io::utf8(entry.path()) + "': " + statusEc.message());
            if (std::filesystem::is_symlink(status)) continue;
            if (std::filesystem::is_directory(status)) {
#ifdef _WIN32
                if (isJunctionOrSymlink(entry.path())) continue;
#endif
                stack.push_back(entry.path());
            } else if (std::filesystem::is_regular_file(status) &&
                       endsWithIgnoreCase(fo4::io::utf8(entry.path().extension()), ".pex")) {
                files.push_back(entry.path());
            }
        }
        if (ec) throw std::runtime_error("Cannot enumerate '" + fo4::io::utf8(dir) + "': " + ec.message());
    }
    return files;
}

std::filesystem::path namespacedRelativePath(const std::string& text,
                                             const std::filesystem::path& fallbackBaseName, const std::string& ext,
                                             bool assembly) {
    std::filesystem::path rel = fallbackBaseName;
    rel += ext;
    if (!assembly) {
        const auto obj = extractScriptName(text);
        if (!obj.empty()) {
            rel = std::filesystem::path{};
            std::istringstream stream(obj);
            std::string part;
            while (std::getline(stream, part, ':')) {
                if (!part.empty()) rel /= fo4::io::from_utf8(fo4::text::bytes_to_utf8(part));
            }
            rel += ext;
        }
    }
#ifdef _WIN32
    for (const auto& component : rel) {
        auto name = fo4::io::utf8(component);
        if (name.empty() || name.back() == '.' || name.back() == ' ') {
            throw std::runtime_error("invalid Windows output component: " + name);
        }
        const auto dot = name.find('.');
        if (dot != std::string::npos) name.resize(dot);
        std::transform(name.begin(), name.end(), name.begin(), [](unsigned char ch) {
            return static_cast<char>(std::tolower(ch));
        });
        if (name == "con" || name == "prn" || name == "aux" || name == "nul" ||
            name == "conin$" || name == "conout$" ||
            (name.size() == 4 && (name.substr(0, 3) == "com" || name.substr(0, 3) == "lpt") &&
             name[3] >= '1' && name[3] <= '9')) {
            throw std::runtime_error("invalid Windows output component: " + fo4::io::utf8(component));
        }
    }
#endif
    return rel;
}

#ifdef _WIN32
struct OutputKeyLess {
    bool operator()(const std::wstring& left, const std::wstring& right) const {
        return CompareStringOrdinal(left.c_str(), static_cast<int>(left.size()), right.c_str(),
                                    static_cast<int>(right.size()), TRUE) == CSTR_LESS_THAN;
    }
};
using OutputKey = std::wstring;

OutputKey outputKey(const fo4::io::VerifiedDirectory& dir, const std::filesystem::path& filename) {
    auto result = dir.canonical_path().native();
    result += L"\\";
    result += filename.native();
    return result;
}

#else
using OutputKey = std::string;
using OutputKeyLess = std::less<OutputKey>;
using FileIdentity = std::pair<std::uint64_t, std::uint64_t>;

OutputKey outputKey(const fo4::io::VerifiedDirectory& dir, const std::filesystem::path& filename) {
    return (dir.canonical_path() / filename).string();
}
#endif

std::string firstLines(std::string text, std::size_t limit) {
    std::istringstream stream(text);
    std::string line;
    std::vector<std::string> lines;
    while (std::getline(stream, line) && lines.size() < limit) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(std::move(line));
    }
    std::ostringstream joined;
    for (std::size_t i = 0; i < lines.size(); ++i) {
        if (i) joined << '\n';
        joined << lines[i];
    }
    return joined.str();
}

}

std::string DecompileService::decompile(const std::string& source, const std::string& output, bool assembly, bool write) {
    if (source.empty()) {
        return "Provide 'source' (a .pex file or a folder of .pex).";
    }
    const auto ext = assembly ? ".pas" : ".psc";
    const auto sourcePath = fo4::io::from_utf8(source);

    if (std::filesystem::is_regular_file(sourcePath)) {
        std::string text;
        try {
            const auto bytes = readFileBytes(sourcePath);
            const auto pex = fo4::pex::PexFile::fromBytes(bytes);
            text = assembly ? fo4::papyrus::Decompiler::disassemble(pex)
                            : fo4::papyrus::Decompiler::toSource(pex);
        } catch (const std::exception& ex) {
            return ("Decompile failed for " +
                                  fo4::io::utf8(sourcePath.filename()) + ": " +
                                  ex.what());
        }

        const bool doWrite = write || !output.empty();
        if (!doWrite) {
            return (text +
                                  "\n\n; ---------------------------------------------------------------\n"
                                  "; NOT SAVED - shown in the OUTPUT pane only. Tick 'Write files to disk'\n"
                                  "; (or set an Output folder) to save this as a .psc.");
        }
        const auto outDir = output.empty()
                                ? fo4::io::utf8(std::filesystem::absolute(sourcePath).parent_path())
                                : output;
        const auto outRoot = fo4::io::from_utf8(outDir);
        const auto stem = sourcePath.stem();
        std::string outPath;
        try {
            const auto rel = namespacedRelativePath(text, stem, ext, assembly);
            outPath = fo4::io::utf8(outRoot / rel);
            fo4::io::write_file_atomic_under_root(
                outRoot, rel, std::as_bytes(std::span(text.data(), text.size())));
        } catch (const std::exception& ex) {
            auto fallback = outRoot / stem;
            fallback += ext;
            const auto target = outPath.empty() ? fo4::io::utf8(fallback) : outPath;
            return ("Cannot write '" + target + "': " + ex.what());
        }
        return ("SAVED -> " + outPath + "\n\n--- preview (first 40 lines) ---\n" +
                              firstLines(text, 40));
    }

    if (std::filesystem::is_directory(sourcePath)) {
        std::vector<std::filesystem::path> files;
        try {
            files = enumeratePexFiles(sourcePath);
        } catch (const std::exception& ex) {
            return ex.what();
        }
        if (files.empty()) {
            return ("RESULT: 0 decompiled. No .pex files found under " + source +
                                  ".");
        }
        const auto outDir = output.empty() ? source : output;
        const auto outRoot = fo4::io::from_utf8(outDir);
        std::error_code ec;
        std::filesystem::create_directories(outRoot, ec);
        if (ec) return ("Cannot create output dir '" + outDir + "': " + ec.message());

        int ok = 0;
        std::vector<std::string> fails;
        std::set<OutputKey, OutputKeyLess> destinations;
#ifndef _WIN32
        std::set<FileIdentity> identities;
#endif
        for (const auto& file : files) {
            try {
                const auto bytes = readFileBytes(file);
                const auto pex = fo4::pex::PexFile::fromBytes(bytes);
                const auto text = assembly ? fo4::papyrus::Decompiler::disassemble(pex)
                                           : fo4::papyrus::Decompiler::toSource(pex);
                const auto rel = namespacedRelativePath(text, file.stem(), ext, assembly);
                const auto outPath = fo4::io::utf8(outRoot / rel);
                const auto dir = fo4::io::VerifiedDirectory::open_or_create(outRoot, rel.parent_path());
                const auto key = outputKey(dir, rel.filename());
                bool duplicate = destinations.contains(key);
#ifndef _WIN32
                const auto existingIdentity = dir.file_identity(rel.filename());
                if (existingIdentity && identities.contains(*existingIdentity)) duplicate = true;
#endif
                if (duplicate) {
                    throw std::runtime_error("duplicate output path: " + outPath);
                }
                dir.write_file_atomic(rel.filename(), std::as_bytes(std::span(text.data(), text.size())));
                destinations.insert(key);
#ifndef _WIN32
                const auto writtenIdentity = dir.file_identity(rel.filename());
                if (!writtenIdentity) throw std::runtime_error("Output disappeared: " + outPath);
                identities.insert(*writtenIdentity);
#endif
                ++ok;
            } catch (const std::exception& ex) {
                fails.push_back(fo4::io::utf8(file.filename()) + ": " + ex.what());
            }
        }

        std::ostringstream msg;
        msg << "RESULT: " << ok << "/" << files.size() << " decompiled -> " << ext << "\n"
            << "OUTPUT: " << outDir << "\n"
            << "Namespaced scripts were written into namespace subfolders so they recompile as-is "
               "(point Compile at this folder with 'Compile all').";
        if (!fails.empty()) {
            msg << "\nFailures (" << fails.size() << "):\n  ";
            const auto shown = std::min<std::size_t>(20, fails.size());
            for (std::size_t i = 0; i < shown; ++i) {
                if (i) msg << "\n  ";
                msg << fails[i];
            }
        }
        return msg.str();
    }

    return "Source not found: " + source;
}

}

// --- Merged from decompiler/decompiler_stmt.cpp ---
namespace fo4::papyrus::decompiler_detail {

namespace {

struct LocalDeclarations {
    std::unordered_map<int, std::string> declaredAt;
    std::vector<int> zeroedByDeclaration;
    std::vector<PexTypedName> hoisted;
};

bool isRangeClearOfStmtsAndJumps(const BodyState& s, int firstIdx, int targetIdx) {
    for (int k = firstIdx + 1; k < targetIdx; ++k) {
        if (s.stmt[static_cast<std::size_t>(k)] || s.jumps[static_cast<std::size_t>(k)]) {
            return false;
        }
    }
    return true;
}

void foldChainedConditionJumps(BodyState& s) {
    const auto count = s.fn->instructions.size();
    for (bool folding = true; folding;) {
        folding = false;
        for (std::size_t i = 0; i < count; ++i) {
            const auto& first = s.jumps[i];
            if (!first || first->condVar.empty() || first->target <= static_cast<int>(i)) continue;
            if (first->target >= static_cast<int>(count)) continue;
            auto& second = s.jumps[static_cast<std::size_t>(first->target)];
            if (!second || !iequals(second->condVar, first->condVar)) continue;
            if (!isRangeClearOfStmtsAndJumps(s, static_cast<int>(i), first->target)) continue;

            second->cond = first->kind == JKind::JmpT
                               ? "(" + first->cond + " || " + second->cond + ")"
                               : "(" + first->cond + " && " + second->cond + ")";
            s.jumps[i] = std::nullopt;
            folding = true;
        }
    }
}

void emitUnreadCallTemps(BodyState& s) {
    const auto& instrs = s.fn->instructions;
    for (const auto& [idx, expression] : s.tempExpression) {
        if (std::find(s.tempWasRead.begin(), s.tempWasRead.end(), idx) != s.tempWasRead.end()) {
            continue;
        }
        const auto& mnemonic = instrs[static_cast<std::size_t>(idx)].mnemonic;
        if (mnemonic != "callmethod" && mnemonic != "callstatic" && mnemonic != "callparent") {
            continue;
        }
        s.stmt[static_cast<std::size_t>(idx)] = expression;
    }
}

bool isZeroFor(const std::string& type, const PexValue& value) {
    if (iequals(type, "bool")) return value.type == PexValueType::Bool && !value.bool_;
    if (iequals(type, "int")) return value.type == PexValueType::Integer && value.int_ == 0;
    if (iequals(type, "float")) return value.type == PexValueType::Float && value.float_ == 0.0F;
    if (iequals(type, "string")) return value.type == PexValueType::String && value.str.empty();
    return value.isNone();
}

bool runsUnconditionally(const BodyState& s, int idx) {
    const auto count = s.fn->instructions.size();
    for (std::size_t k = 0; k < count; ++k) {
        const auto& j = s.jumps[k];
        if (!j) continue;
        if (static_cast<int>(k) < idx && j->target > idx) return false;
        if (static_cast<int>(k) > idx && j->target <= idx) return false;
    }
    return true;
}

LocalDeclarations planLocalDeclarations(const BodyState& s) {
    const auto& fn = *s.fn;
    const auto& instrs = fn.instructions;
    LocalDeclarations decls;
    for (const auto& l : fn.locals) {
        if (iequals(l.name, "::NoneVar") || iequals(l.type, "None")) continue;
        if (s.inlineTemps && BodyState::isTemp(l.name)) continue;

        const auto write = s.firstWrite.find(l.name);
        if (write != s.firstWrite.end() && write->second >= 0) {
            const auto at = write->second;
            if (instrs[static_cast<std::size_t>(at)].mnemonic == "assign" &&
                isZeroFor(l.type, instrs[static_cast<std::size_t>(at)].args[1])) {
                decls.zeroedByDeclaration.push_back(at);
                decls.hoisted.push_back(l);
                continue;
            }
            if (s.stmt[static_cast<std::size_t>(at)] &&
                startsWith(*s.stmt[static_cast<std::size_t>(at)], BodyState::san(l.name) + " = ") &&
                runsUnconditionally(s, at)) {
                decls.declaredAt[at] = l.type;
                continue;
            }
        }
        decls.hoisted.push_back(l);
    }
    return decls;
}

void emitPlainStmt(BodyState& s, const LocalDeclarations& decls, int idx, std::string_view ind) {
    const auto& stmt = s.stmt[static_cast<std::size_t>(idx)];
    if (!stmt) return;
    if (std::find(decls.zeroedByDeclaration.begin(), decls.zeroedByDeclaration.end(), idx) !=
        decls.zeroedByDeclaration.end()) {
        return;
    }
    const auto declared = decls.declaredAt.find(idx);
    if (declared != decls.declaredAt.end()) {
        s.out << ind << declared->second << " " << *stmt << "\n";
    } else {
        s.out << ind << *stmt << "\n";
    }
}

void emitStructuredRange(BodyState& s, const LocalDeclarations& decls, int start, int end,
                         std::string_view ind);

int emitJmpFBlock(BodyState& s, const LocalDeclarations& decls, int i, int end,
                  std::string_view ind) {
    const auto& j = *s.jumps[static_cast<std::size_t>(i)];
    const int target = j.target;
    const int lastIdx = target - 1;
    const auto& lastJ = (lastIdx > i) ? s.jumps[static_cast<std::size_t>(lastIdx)] : std::nullopt;
    const std::string inner = std::string(ind) + "\t";
    if (lastJ && lastJ->kind == JKind::Jmp && lastJ->target <= i) {
        s.out << ind << "While (" << j.cond << ")\n";
        emitStructuredRange(s, decls, i + 1, lastIdx, inner);
        s.out << ind << "EndWhile\n";
        return target;
    }
    if (lastJ && lastJ->kind == JKind::Jmp && lastJ->target > lastIdx) {
        const int elseEnd = std::min(lastJ->target, end);
        s.out << ind << "If (" << j.cond << ")\n";
        emitStructuredRange(s, decls, i + 1, lastIdx, inner);
        if (elseEnd > target) {
            s.out << ind << "Else\n";
            emitStructuredRange(s, decls, target, elseEnd, inner);
        }
        s.out << ind << "EndIf\n";
        return elseEnd > target ? elseEnd : target;
    }
    s.out << ind << "If (" << j.cond << ")\n";
    emitStructuredRange(s, decls, i + 1, target, inner);
    s.out << ind << "EndIf\n";
    return target;
}

void emitStructuredRange(BodyState& s, const LocalDeclarations& decls, int start, int end,
                         std::string_view ind) {
    constexpr std::size_t kMaxNesting = 256;
    if (ind.size() > s.indent.size() + kMaxNesting) {
        throw std::runtime_error("control flow nests too deeply");
    }
    int i = start;
    while (i < end) {
        const auto& j = s.jumps[static_cast<std::size_t>(i)];
        if (!j) {
            emitPlainStmt(s, decls, i, ind);
            ++i;
            continue;
        }
        if (j->kind == JKind::JmpF && j->target > i && j->target <= end) {
            i = emitJmpFBlock(s, decls, i, end, ind);
            continue;
        }
        if (j->kind == JKind::JmpT && j->target > i && j->target <= end) {
            s.out << ind << "If (!(" << j->cond << "))\n";
            emitStructuredRange(s, decls, i + 1, j->target, std::string(ind) + "\t");
            s.out << ind << "EndIf\n";
            i = j->target;
            continue;
        }
        ++i;
    }
}

}

std::string reconstructStatements(BodyState& s) {
    foldChainedConditionJumps(s);
    emitUnreadCallTemps(s);
    const auto decls = planLocalDeclarations(s);
    std::ostringstream body;
    for (const auto& l : decls.hoisted) {
        body << s.indent << l.type << " " << BodyState::san(l.name) << "\n";
    }
    emitStructuredRange(s, decls, 0, static_cast<int>(s.fn->instructions.size()), s.indent);
    body << s.out.str();
    return body.str();
}

}
