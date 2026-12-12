#include <fo4ide/tools/ToolLocator.hpp>

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <sstream>
#include <string>
#include <tuple>
#include <unordered_set>
#include <utility>

#include <nlohmann/json.hpp>

#if defined(_WIN32)
#define NOMINMAX
#include <windows.h>
#include <winver.h>
#endif

namespace fo4ide::tools {
namespace {

std::string trim(std::string value) {
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) value.erase(value.begin());
    while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) value.pop_back();
    if (value.size() >= 2 && value.front() == '"' && value.back() == '"') {
        value = value.substr(1, value.size() - 2);
    }
    return value;
}

std::string environmentValue(const char* name) {
#if defined(_WIN32)
    char* raw = nullptr;
    std::size_t size = 0;
    if (_dupenv_s(&raw, &size, name) != 0 || raw == nullptr) return {};
    std::string value(raw);
    std::free(raw);
    return value;
#else
    const char* raw = std::getenv(name);
    return raw ? std::string(raw) : std::string{};
#endif
}

std::string lowerAscii(std::string value) {
    std::transform(value.begin(), value.end(), value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

std::string pathKey(const std::filesystem::path& path) {
    auto value = path.lexically_normal().string();
#if defined(_WIN32)
    value = lowerAscii(std::move(value));
#endif
    return value;
}

std::filesystem::path searchPath(const std::vector<std::string>& names) {
    const auto value = environmentValue("PATH");
    if (value.empty()) return {};
#if defined(_WIN32)
    constexpr char separator = ';';
#else
    constexpr char separator = ':';
#endif
    std::size_t begin = 0;
    while (begin <= value.size()) {
        const auto end = value.find(separator, begin);
        const auto entry = trim(value.substr(begin, end == std::string::npos ? std::string::npos : end - begin));
        if (!entry.empty()) {
            for (const auto& name : names) {
                const auto candidate = std::filesystem::path(entry) / name;
                std::error_code ec;
                if (std::filesystem::is_regular_file(candidate, ec)) return candidate;
            }
        }
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    return {};
}

#if defined(_WIN32)
std::filesystem::path registryFallout4Root() {
    constexpr const wchar_t* keys[] = {
        L"SOFTWARE\\WOW6432Node\\Bethesda Softworks\\Fallout4",
        L"SOFTWARE\\Bethesda Softworks\\Fallout4"
    };
    for (const auto* keyName : keys) {
        HKEY key = nullptr;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, keyName, 0, KEY_READ, &key) != ERROR_SUCCESS) continue;
        wchar_t buffer[32768]{};
        DWORD bytes = sizeof(buffer);
        DWORD type = 0;
        const auto result = RegQueryValueExW(key, L"installed path", nullptr, &type,
                                             reinterpret_cast<LPBYTE>(buffer), &bytes);
        RegCloseKey(key);
        if (result == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && buffer[0]) {
            std::filesystem::path path(buffer);
            if (std::filesystem::is_directory(path)) return path;
        }
    }
    return {};
}
#endif

}

std::vector<std::filesystem::path> parseSteamLibraryFolders(std::string_view vdf) {
    struct Token {
        bool text = false;
        char brace = 0;
        std::string value;
    };
    std::vector<Token> tokens;
    for (std::size_t i = 0; i < vdf.size();) {
        const char c = vdf[i];
        if (c == '{' || c == '}') {
            tokens.push_back({false, c, {}});
            ++i;
        } else if (c == '"') {
            std::string value;
            ++i;
            while (i < vdf.size() && vdf[i] != '"') {
                if (vdf[i] == '\\' && i + 1 < vdf.size()) {
                    ++i;
                    switch (vdf[i]) {
                        case 'n': value.push_back('\n'); break;
                        case 't': value.push_back('\t'); break;
                        default: value.push_back(vdf[i]); break;
                    }
                } else {
                    value.push_back(vdf[i]);
                }
                ++i;
            }
            if (i < vdf.size()) ++i;
            tokens.push_back({true, 0, std::move(value)});
        } else if (c == '/' && i + 1 < vdf.size() && vdf[i + 1] == '/') {
            while (i < vdf.size() && vdf[i] != '\n') ++i;
        } else {
            ++i;
        }
    }

    std::vector<std::filesystem::path> libraries;
    std::size_t depth = 0;
    for (std::size_t i = 0; i < tokens.size(); ++i) {
        const auto& token = tokens[i];
        if (!token.text) {
            if (token.brace == '{') ++depth;
            else if (depth > 0) --depth;
            continue;
        }
        if (i + 1 >= tokens.size() || !tokens[i + 1].text) continue;
        const auto& key = token.value;
        const auto& value = tokens[i + 1].value;
        const bool numeric = !key.empty() && std::all_of(key.begin(), key.end(), [](unsigned char ch) {
            return std::isdigit(ch) != 0;
        });
        if (!value.empty() && ((depth == 2 && key == "path") || (depth == 1 && numeric))) {
            libraries.emplace_back(value);
        }
        ++i;
    }
    return libraries;
}

std::filesystem::path parseEpicManifest(std::string_view json) {
    const auto doc = nlohmann::json::parse(json.begin(), json.end(), nullptr, false);
    if (!doc.is_object()) return {};
    const auto text = [&doc](const char* key) -> std::string {
        const auto it = doc.find(key);
        return it != doc.end() && it->is_string() ? it->get<std::string>() : std::string{};
    };
    const auto name = lowerAscii(text("DisplayName"));
    if (name.rfind("fallout 4", 0) != 0) return {};
    if (name.find(" vr") != std::string::npos) return {};
    if (const auto it = doc.find("bIsIncompleteInstall"); it != doc.end() && it->is_boolean() && it->get<bool>()) {
        return {};
    }
    const auto location = text("InstallLocation");
    if (location.empty()) return {};
    std::error_code ec;
    const std::filesystem::path root(location);
    return std::filesystem::is_regular_file(root / "Fallout4.exe", ec) ? root : std::filesystem::path{};
}

GameEdition classifyGameVersion(const GameVersion& version) {
    const auto key = [](const GameVersion& v) { return std::tuple(v.major, v.minor, v.build); };
    if (version.major == 0) return GameEdition::Unknown;
    const auto value = key(version);
    if (value <= key({1, 10, 163, 0})) return GameEdition::OldGen;
    if (value >= key({1, 10, 980, 0})) return GameEdition::NextGen;
    return GameEdition::Unknown;
}

std::optional<GameVersion> readGameVersion(const std::filesystem::path& executable) {
#if defined(_WIN32)
    DWORD handle = 0;
    const DWORD size = GetFileVersionInfoSizeW(executable.c_str(), &handle);
    if (size == 0) return std::nullopt;
    std::vector<char> data(size);
    if (!GetFileVersionInfoW(executable.c_str(), 0, size, data.data())) return std::nullopt;
    VS_FIXEDFILEINFO* info = nullptr;
    UINT length = 0;
    if (!VerQueryValueW(data.data(), L"\\", reinterpret_cast<LPVOID*>(&info), &length) || !info ||
        length < sizeof(VS_FIXEDFILEINFO)) {
        return std::nullopt;
    }
    return GameVersion{HIWORD(info->dwFileVersionMS), LOWORD(info->dwFileVersionMS),
                       HIWORD(info->dwFileVersionLS), LOWORD(info->dwFileVersionLS)};
#else
    (void)executable;
    return std::nullopt;
#endif
}

std::string describeGameEdition(const std::filesystem::path& fallout4Root) {
    const auto version = fallout4Root.empty() ? std::nullopt : readGameVersion(fallout4Root / "Fallout4.exe");
    if (!version) return "edition unknown (version unreadable)";
    const auto text = std::to_string(version->major) + "." + std::to_string(version->minor) + "." +
                      std::to_string(version->build) + "." + std::to_string(version->revision);
    switch (classifyGameVersion(*version)) {
        case GameEdition::OldGen: return "Old-Gen " + text;
        case GameEdition::NextGen: return "Next-Gen " + text;
        case GameEdition::Unknown: break;
    }
    return "unknown edition, version " + text;
}

namespace {

#if defined(_WIN32)
std::filesystem::path epicFallout4Root() {
    const auto programData = environmentValue("ProgramData");
    if (programData.empty()) return {};
    std::error_code ec;
    std::filesystem::directory_iterator it(
        std::filesystem::path(programData) / "Epic" / "EpicGamesLauncher" / "Data" / "Manifests", ec);
    for (const std::filesystem::directory_iterator end; !ec && it != end; it.increment(ec)) {
        if (it->path().extension() != ".item") continue;
        std::ifstream stream(it->path(), std::ios::binary);
        std::ostringstream text;
        text << stream.rdbuf();
        if (auto root = parseEpicManifest(text.str()); !root.empty()) return root;
    }
    return {};
}
#endif

std::filesystem::path steamFallout4In(const std::filesystem::path& library) {
    std::error_code ec;
    auto candidate = library / "steamapps" / "common" / "Fallout 4";
    return std::filesystem::is_regular_file(candidate / "Fallout4.exe", ec) ? candidate : std::filesystem::path{};
}

std::vector<std::filesystem::path> steamInstallRoots() {
    std::vector<std::filesystem::path> roots;
#if defined(_WIN32)
    struct Source {
        HKEY root;
        const wchar_t* key;
        const wchar_t* value;
    };
    const Source sources[] = {
        {HKEY_CURRENT_USER, L"SOFTWARE\\Valve\\Steam", L"SteamPath"},
        {HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Valve\\Steam", L"InstallPath"},
        {HKEY_LOCAL_MACHINE, L"SOFTWARE\\Valve\\Steam", L"InstallPath"}
    };
    for (const auto& source : sources) {
        HKEY key = nullptr;
        if (RegOpenKeyExW(source.root, source.key, 0, KEY_READ, &key) != ERROR_SUCCESS) continue;
        wchar_t buffer[32768]{};
        DWORD bytes = sizeof(buffer) - sizeof(wchar_t);
        DWORD type = 0;
        const auto result = RegQueryValueExW(key, source.value, nullptr, &type,
                                             reinterpret_cast<LPBYTE>(buffer), &bytes);
        RegCloseKey(key);
        if (result == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ) && buffer[0]) {
            roots.emplace_back(std::filesystem::path(buffer).lexically_normal());
        }
    }
    roots.emplace_back("C:\\Program Files (x86)\\Steam");
    roots.emplace_back("C:\\Program Files\\Steam");
#else
    if (const char* home = std::getenv("HOME"); home && *home) {
        const std::filesystem::path base(home);
        roots.push_back(base / ".local" / "share" / "Steam");
        roots.push_back(base / ".steam" / "steam");
        roots.push_back(base / ".var" / "app" / "com.valvesoftware.Steam" / ".local" / "share" / "Steam");
    }
#endif
    return roots;
}

std::filesystem::path steamLibraryFallout4Root() {
    std::error_code ec;
    for (const auto& steam : steamInstallRoots()) {
        if (auto found = steamFallout4In(steam); !found.empty()) return found;
        for (const auto& vdfPath : {steam / "steamapps" / "libraryfolders.vdf",
                                    steam / "config" / "libraryfolders.vdf"}) {
            if (!std::filesystem::is_regular_file(vdfPath, ec)) continue;
            std::ifstream stream(vdfPath, std::ios::binary);
            std::ostringstream text;
            text << stream.rdbuf();
            for (const auto& library : parseSteamLibraryFolders(text.str())) {
                if (auto found = steamFallout4In(library); !found.empty()) return found;
            }
        }
    }
    return {};
}

#if defined(_WIN32)
std::filesystem::path gogFallout4Root() {
    HKEY games = nullptr;
    if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\GOG.com\\Games", 0,
                      KEY_READ | KEY_ENUMERATE_SUB_KEYS, &games) == ERROR_SUCCESS) {
        for (DWORD index = 0;; ++index) {
            wchar_t name[256]{};
            DWORD nameSize = 256;
            if (RegEnumKeyExW(games, index, name, &nameSize, nullptr, nullptr, nullptr, nullptr) != ERROR_SUCCESS) break;
            HKEY game = nullptr;
            if (RegOpenKeyExW(games, name, 0, KEY_READ, &game) != ERROR_SUCCESS) continue;
            wchar_t title[512]{};
            wchar_t location[32768]{};
            DWORD titleBytes = sizeof(title) - sizeof(wchar_t);
            DWORD locationBytes = sizeof(location) - sizeof(wchar_t);
            DWORD titleType = 0;
            DWORD locationType = 0;
            const bool hasTitle = RegQueryValueExW(game, L"gameName", nullptr, &titleType,
                                                   reinterpret_cast<LPBYTE>(title), &titleBytes) == ERROR_SUCCESS &&
                                  titleType == REG_SZ;
            const bool hasPath = RegQueryValueExW(game, L"path", nullptr, &locationType,
                                                  reinterpret_cast<LPBYTE>(location), &locationBytes) == ERROR_SUCCESS &&
                                 locationType == REG_SZ;
            RegCloseKey(game);
            if (!hasTitle || !hasPath || location[0] == 0) continue;
            if (_wcsnicmp(title, L"fallout 4", 9) != 0) continue;
            std::error_code ec;
            std::filesystem::path path(location);
            if (std::filesystem::is_regular_file(path / "Fallout4.exe", ec)) {
                RegCloseKey(games);
                return path;
            }
        }
        RegCloseKey(games);
    }
    return {};
}
#endif

}

Locator::Locator(const settings::SharedSettings& settings, std::filesystem::path executablePath)
    : settings_(settings), executablePath_(std::move(executablePath)) {
    std::error_code ec;
    auto absolute = std::filesystem::absolute(executablePath_, ec);
    if (!ec) executablePath_ = std::move(absolute);
    appDirectory_ = executablePath_.parent_path();
    if (appDirectory_.empty()) appDirectory_ = std::filesystem::current_path();
}

std::filesystem::path Locator::environmentPath(const char* name) const {
    const auto raw = environmentValue(name);
    if (raw.empty()) return {};
    return std::filesystem::path(trim(raw));
}

std::filesystem::path Locator::appPath(std::initializer_list<std::string_view> parts) const {
    auto path = appDirectory_;
    for (const auto part : parts) path /= std::string(part);
    return path;
}

std::filesystem::path Locator::firstFile(std::initializer_list<std::filesystem::path> candidates) const {
    for (const auto& path : candidates) {
        std::error_code ec;
        if (!path.empty() && std::filesystem::is_regular_file(path, ec)) return path;
    }
    return {};
}

std::filesystem::path Locator::firstDirectory(std::initializer_list<std::filesystem::path> candidates) const {
    for (const auto& path : candidates) {
        std::error_code ec;
        if (!path.empty() && std::filesystem::is_directory(path, ec)) return path;
    }
    return {};
}

std::filesystem::path Locator::onPath(std::initializer_list<std::string_view> names) const {
    return searchPath(std::vector<std::string>(names.begin(), names.end()));
}

std::filesystem::path Locator::fallout4Root() const {
    const auto current = settings_.snapshot();
    std::error_code ec;
    if (!current.fallout4Path.empty() && std::filesystem::is_directory(current.fallout4Path, ec)) {
        return current.fallout4Path;
    }
    const auto env = environmentPath("FALLOUT4_PATH");
    if (!env.empty() && std::filesystem::is_directory(env, ec)) return env;
#if defined(_WIN32)
    if (auto registry = registryFallout4Root(); !registry.empty()) return registry;
#endif
    if (auto steam = steamLibraryFallout4Root(); !steam.empty()) return steam;
#if defined(_WIN32)
    if (auto gog = gogFallout4Root(); !gog.empty()) return gog;
    if (auto epic = epicFallout4Root(); !epic.empty()) return epic;
#endif
    std::vector<std::filesystem::path> bases;
#if defined(_WIN32)
    for (char drive = 'C'; drive <= 'Z'; ++drive) {
        const auto root = std::filesystem::path(std::string(1, drive) + ":\\");
        if (std::filesystem::exists(root, ec)) bases.push_back(root);
    }
#else
    if (const char* home = std::getenv("HOME"); home && *home) bases.emplace_back(home);
    bases.emplace_back("/run/media");
    bases.emplace_back("/mnt");
#endif

    for (const auto& base : bases) {
        const std::filesystem::path probes[] = {
            base / "SteamLibrary" / "steamapps" / "common" / "Fallout 4",
            base / "Program Files (x86)" / "Steam" / "steamapps" / "common" / "Fallout 4",
            base / ".steam" / "steam" / "steamapps" / "common" / "Fallout 4",
            base / ".local" / "share" / "Steam" / "steamapps" / "common" / "Fallout 4",
            base / "GOG Games" / "Fallout 4",
            base / "Program Files (x86)" / "GOG Galaxy" / "Games" / "Fallout 4",
            base / "Games" / "Fallout 4"
        };
        for (const auto& probe : probes) {
            if (std::filesystem::is_regular_file(probe / "Fallout4.exe", ec)) return probe;
        }
    }
    return {};
}

std::filesystem::path Locator::resolve(Tool tool) const {
    const auto current = settings_.snapshot();
    const auto root = fallout4Root();
    switch (tool) {
        case Tool::PapyrusCompiler:
            return firstFile({environmentPath("PAPYRUS_COMPILER_PATH"), current.papyrusCompilerPath,
                              root.empty() ? std::filesystem::path{} : root / "Papyrus Compiler" / "PapyrusCompiler.exe",
                              onPath({"PapyrusCompiler.exe"})});
        case Tool::Archive2:
            return firstFile({environmentPath("ARCHIVE2_PATH"), current.archive2Path,
                              root.empty() ? std::filesystem::path{} : root / "Tools" / "Archive2" / "Archive2.exe",
                              onPath({"Archive2.exe"})});
        case Tool::CkWiki:
            return firstDirectory({environmentPath("CK_WIKI_PATH"), current.ckWikiPath,
                                   appPath({"tools", "ckwiki", "fallout4"})});
        case Tool::Ffmpeg:
#if defined(_WIN32)
            return firstFile({environmentPath("FFMPEG_PATH"), current.ffmpegPath,
                              appPath({"tools", "audio", "ffmpeg.exe"}), onPath({"ffmpeg.exe"})});
#else
            return firstFile({environmentPath("FFMPEG_PATH"), current.ffmpegPath,
                              appPath({"tools", "audio", "ffmpeg"}), onPath({"ffmpeg", "ffmpeg.exe"})});
#endif
        case Tool::XwmaEncode:
            return firstFile({environmentPath("XWMAENCODE_PATH"), current.xwmaEncodePath,
                              appPath({"tools", "audio", "xWMAEncode.exe"}), onPath({"xWMAEncode.exe"})});
        case Tool::BmlFuzEncode:
            return firstFile({environmentPath("BMLFUZENCODE_PATH"),
                              appPath({"tools", "audio", "BmlFuzEncode.exe"}), onPath({"BmlFuzEncode.exe"})});
        case Tool::BmlFuzDecode:
            return firstFile({environmentPath("BMLFUZDECODE_PATH"),
                              appPath({"tools", "audio", "BmlFuzDecode.exe"}), onPath({"BmlFuzDecode.exe"})});
        case Tool::ClaudeCode:
#if defined(_WIN32)
            return firstFile({environmentPath("CLAUDE_CODE_PATH"), current.claudeCodePath,
                              onPath({"claude.exe", "claude.cmd"})});
#else
            return firstFile({environmentPath("CLAUDE_CODE_PATH"), current.claudeCodePath,
                              onPath({"claude"})});
#endif
    }
    return {};
}

std::vector<std::filesystem::path> Locator::papyrusBaseImports() const {
    const auto current = settings_.snapshot();
    std::vector<std::filesystem::path> result;
    std::unordered_set<std::string> seen;
    auto add = [&](const std::filesystem::path& path) {
        std::error_code ec;
        if (path.empty() || !std::filesystem::is_directory(path, ec)) return;
        const auto key = pathKey(path);
        if (seen.insert(key).second) result.push_back(path);
    };

    auto addDelimited = [&](std::string value) {
        std::size_t begin = 0;
        while (begin <= value.size()) {
            const auto end = value.find(';', begin);
            add(trim(value.substr(begin, end == std::string::npos ? std::string::npos : end - begin)));
            if (end == std::string::npos) break;
            begin = end + 1;
        }
    };

    if (const auto raw = environmentValue("PAPYRUS_BASE_IMPORTS"); !raw.empty()) addDelimited(raw);
    if (!current.papyrusBaseImports.empty()) addDelimited(current.papyrusBaseImports.string());
    add(appPath({"tools", "papyrus", "F4SE"}));
    add(appPath({"tools", "papyrus", "Base"}));

    if (const auto root = fallout4Root(); !root.empty()) {
        add(root / "Data" / "Scripts" / "Source" / "User");
        add(root / "Data" / "Scripts" / "Source" / "Base");
    }
    return result;
}

std::string_view Locator::describe(Tool tool) const noexcept {
    switch (tool) {
        case Tool::PapyrusCompiler: return "install the Creation Kit or set PAPYRUS_COMPILER_PATH";
        case Tool::Archive2: return "install the Creation Kit or set ARCHIVE2_PATH";
        case Tool::CkWiki: return "set CK_WIKI_PATH or place the mirror in tools/ckwiki/fallout4";
        case Tool::Ffmpeg: return "set FFMPEG_PATH or place ffmpeg in tools/audio";
        case Tool::XwmaEncode: return "set XWMAENCODE_PATH or place xWMAEncode.exe in tools/audio";
        case Tool::BmlFuzEncode: return "set BMLFUZENCODE_PATH or place BmlFuzEncode.exe in tools/audio";
        case Tool::BmlFuzDecode: return "set BMLFUZDECODE_PATH or place BmlFuzDecode.exe in tools/audio";
        case Tool::ClaudeCode: return "set CLAUDE_CODE_PATH or put claude on PATH";
    }
    return {};
}

std::filesystem::path resolveCommand(const std::filesystem::path& command) {
    if (!command.parent_path().empty()) return command;
    std::vector<std::string> names;
#if defined(_WIN32)
    if (command.extension().empty()) {
        auto list = environmentValue("PATHEXT");
        if (list.empty()) list = ".COM;.EXE;.BAT;.CMD";
        std::size_t begin = 0;
        while (begin <= list.size()) {
            const auto end = list.find(';', begin);
            const auto extension = trim(list.substr(begin, end == std::string::npos ? std::string::npos : end - begin));
            if (!extension.empty()) names.push_back(command.string() + extension);
            if (end == std::string::npos) break;
            begin = end + 1;
        }
    } else {
        names.push_back(command.string());
    }
#else
    names.push_back(command.string());
#endif
    auto found = searchPath(names);
    return found.empty() ? command : found;
}

}
