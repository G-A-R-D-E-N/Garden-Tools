#include <fo4/papyrus/decompile_service.hpp>
#include <fo4/papyrus/decompiler.hpp>
#include <fo4/papyrus/script_names.hpp>
#include <fo4/io/atomic_write.hpp>
#include <fo4/pex/pex.hpp>

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#else
#include <sys/stat.h>
#endif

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
    if (!stream) throw std::runtime_error("Could not read '" + path.string() + "'.");
    return std::vector<std::uint8_t>((std::istreambuf_iterator<char>(stream)),
                                     std::istreambuf_iterator<char>());
}

#ifdef _WIN32
bool isJunctionOrSymlink(const std::filesystem::path& path) {
    WIN32_FIND_DATAW data{};
    const auto handle = FindFirstFileW(path.c_str(), &data);
    if (handle == INVALID_HANDLE_VALUE) {
        throw std::runtime_error("Cannot inspect '" + path.string() + "': Windows error " +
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
        if (ec) throw std::runtime_error("Cannot enumerate '" + dir.string() + "': " + ec.message());
        for (; it != end; it.increment(ec)) {
            if (ec) throw std::runtime_error("Cannot enumerate '" + dir.string() + "': " + ec.message());
            std::error_code statusEc;
            const auto& entry = *it;
            const auto status = entry.symlink_status(statusEc);
            if (statusEc) throw std::runtime_error("Cannot inspect '" + entry.path().string() + "': " + statusEc.message());
            if (std::filesystem::is_symlink(status)) continue;
            if (std::filesystem::is_directory(status)) {
#ifdef _WIN32
                if (isJunctionOrSymlink(entry.path())) continue;
#endif
                stack.push_back(entry.path());
            } else if (std::filesystem::is_regular_file(status) &&
                       endsWithIgnoreCase(entry.path().extension().string(), ".pex")) {
                files.push_back(entry.path());
            }
        }
        if (ec) throw std::runtime_error("Cannot enumerate '" + dir.string() + "': " + ec.message());
    }
    return files;
}

std::filesystem::path namespacedRelativePath(const std::string& text,
                                             const std::string& fallbackBaseName, const std::string& ext,
                                             bool assembly) {
    std::filesystem::path rel = fallbackBaseName + ext;
    if (!assembly) {
        const auto obj = extractScriptName(text);
        if (!obj.empty()) {
            rel = std::filesystem::path{};
            std::istringstream stream(obj);
            std::string part;
            while (std::getline(stream, part, ':')) {
                if (!part.empty()) rel /= part;
            }
            rel += ext;
        }
    }
#ifdef _WIN32
    for (const auto& component : rel) {
        auto name = component.string();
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
            throw std::runtime_error("invalid Windows output component: " + component.string());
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

    if (std::filesystem::is_regular_file(source)) {
        std::string text;
        try {
            const auto bytes = readFileBytes(source);
            const auto pex = fo4::pex::PexFile::fromBytes(bytes);
            text = assembly ? fo4::papyrus::Decompiler::disassemble(pex)
                            : fo4::papyrus::Decompiler::toSource(pex);
        } catch (const std::exception& ex) {
            return ("Decompile failed for " +
                                  std::filesystem::path(source).filename().string() + ": " +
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
                                ? std::filesystem::absolute(source).parent_path().string()
                                : output;
        const auto stem = std::filesystem::path(source).stem().string();
        std::string outPath;
        try {
            const auto rel = namespacedRelativePath(text, stem, ext, assembly);
            outPath = (std::filesystem::path(outDir) / rel).string();
            fo4::io::write_file_atomic_under_root(
                outDir, rel, std::as_bytes(std::span(text.data(), text.size())));
        } catch (const std::exception& ex) {
            const auto target = outPath.empty()
                                    ? (std::filesystem::path(outDir) / (stem + ext)).string()
                                    : outPath;
            return ("Cannot write '" + target + "': " + ex.what());
        }
        return ("SAVED -> " + outPath + "\n\n--- preview (first 40 lines) ---\n" +
                              firstLines(text, 40));
    }

    if (std::filesystem::is_directory(source)) {
        std::vector<std::filesystem::path> files;
        try {
            files = enumeratePexFiles(source);
        } catch (const std::exception& ex) {
            return ex.what();
        }
        if (files.empty()) {
            return ("RESULT: 0 decompiled. No .pex files found under " + source +
                                  ".");
        }
        const auto outDir = output.empty() ? source : output;
        std::error_code ec;
        std::filesystem::create_directories(outDir, ec);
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
                const auto rel = namespacedRelativePath(text, file.stem().string(), ext, assembly);
                const auto outPath = (std::filesystem::path(outDir) / rel).string();
                const auto dir = fo4::io::VerifiedDirectory::open_or_create(outDir, rel.parent_path());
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
                fails.push_back(file.filename().string() + ": " + ex.what());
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
