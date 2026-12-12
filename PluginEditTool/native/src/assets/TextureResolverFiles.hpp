#pragma once

#include <algorithm>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <exception>
#include <filesystem>
#include <fstream>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <vector>

namespace fo4ide::assets::texture_files {

inline std::string lower(std::string_view value) {
    std::string out(value);
    for (auto& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

inline bool iequals(std::string_view a, std::string_view b) {
    return a.size() == b.size() &&
           std::equal(a.begin(), a.end(), b.begin(), [](unsigned char x, unsigned char y) {
               return std::tolower(x) == std::tolower(y);
           });
}

inline bool startsWithInsensitive(std::string_view text, std::string_view prefix) {
    return text.size() >= prefix.size() &&
           std::equal(prefix.begin(), prefix.end(), text.begin(),
                      [](unsigned char x, unsigned char y) {
                          return std::tolower(x) == std::tolower(y);
                      });
}

inline bool endsWithInsensitive(std::string_view text, std::string_view suffix) {
    return text.size() >= suffix.size() &&
           std::equal(suffix.rbegin(), suffix.rend(), text.rbegin(),
                      [](unsigned char x, unsigned char y) {
                          return std::tolower(x) == std::tolower(y);
                      });
}

inline std::string trimmed(std::string_view value) {
    std::size_t begin = 0;
    while (begin < value.size() && std::isspace(static_cast<unsigned char>(value[begin]))) ++begin;
    std::size_t end = value.size();
    while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) --end;
    return std::string(value.substr(begin, end - begin));
}

inline std::string trimmedQuotes(std::string_view value) {
    auto out = trimmed(value);
    while (!out.empty() && out.front() == '"') out.erase(out.begin());
    while (!out.empty() && out.back() == '"') out.pop_back();
    return out;
}

inline std::filesystem::path trimmedRootKey(const std::filesystem::path& root) {
    return std::filesystem::path(trimmed(root.string()));
}

inline bool hasUncRoot(std::string_view view) {
    std::string path(view);
    for (auto& ch : path) {
        if (ch == '/') ch = '\\';
    }
    if (path.starts_with("\\\\?\\")) return true;
    if (!path.starts_with("\\\\")) return false;
    const auto host = path.find('\\', 2);
    if (host == std::string::npos || host == 2) return false;
    const auto share = path.find('\\', host + 1);
    return share != std::string::npos && share + 1 < path.size();
}

inline std::filesystem::path caseInsensitivePath(std::filesystem::path path) {
    auto text = path.generic_string();
    for (auto& ch : text) {
        if (ch == '\\') ch = '/';
    }
    path = std::filesystem::path(text);
    std::error_code ec;
    if (std::filesystem::exists(path, ec)) return path;
#if defined(_WIN32)
    return {};
#else
    const auto absolute = std::filesystem::absolute(path, ec).lexically_normal();
    if (ec) return {};
    auto result = absolute.root_path();
    for (const auto& component : absolute.relative_path()) {
        const auto name = component.string();
        const auto direct = result / name;
        if (std::filesystem::exists(direct, ec)) {
            result = direct;
            continue;
        }
        std::error_code dirEc;
        bool matched = false;
        std::filesystem::directory_iterator it(result, dirEc);
        const std::filesystem::directory_iterator end;
        for (; it != end && !dirEc; it.increment(dirEc)) {
            if (iequals(it->path().filename().string(), name)) {
                result = it->path();
                matched = true;
                break;
            }
        }
        if (!matched) return {};
    }
    return result;
#endif
}

inline std::vector<std::byte> readBytes(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) return {};
    const auto end = stream.tellg();
    if (end < 0) return {};
    std::vector<std::byte> bytes(static_cast<std::size_t>(end));
    stream.seekg(0, std::ios::beg);
    if (!bytes.empty()) {
        stream.read(reinterpret_cast<char*>(bytes.data()),
                    static_cast<std::streamsize>(bytes.size()));
        if (!stream) return {};
    }
    return bytes;
}

inline bool isLooseAssetDirectory(std::string_view name) {
    const auto folded = lower(name);
    return folded == "textures" || folded == "meshes" || folded == "materials" ||
           folded == "sound" || folded == "scripts" || folded == "interface" ||
           folded == "strings" || folded == "vis" || folded == "lodsettings" ||
           folded == "f4se" || folded == "mcm" || folded == "music" ||
           folded == "video" || folded == "shadersfx" || folded == "menus" ||
           folded == "seq";
}

inline std::vector<std::filesystem::path> archivesUnder(const std::filesystem::path& root, bool recursive) {
    std::error_code ec;
    std::vector<std::filesystem::path> archives;
    try {
        if (recursive) {
            std::filesystem::recursive_directory_iterator it(
                root, std::filesystem::directory_options::skip_permission_denied, ec);
            const std::filesystem::recursive_directory_iterator end;
            while (it != end && !ec) {
                if (it->is_directory(ec)) {
                    if (!ec && isLooseAssetDirectory(it->path().filename().string())) {
                        it.disable_recursion_pending();
                    }
                    ec.clear();
                } else if (!ec && it->is_regular_file(ec) &&
                           lower(it->path().extension().string()) == ".ba2") {
                    archives.push_back(it->path());
                } else {
                    ec.clear();
                }
                it.increment(ec);
            }
        } else {
            std::filesystem::directory_iterator it(root, ec);
            const std::filesystem::directory_iterator end;
            while (it != end && !ec) {
                if (it->is_regular_file(ec) && lower(it->path().extension().string()) == ".ba2") {
                    archives.push_back(it->path());
                }
                it.increment(ec);
            }
        }
    } catch (const std::exception&) {
        return {};
    }
    std::sort(archives.begin(), archives.end(), [](const auto& a, const auto& b) {
        return lower(a.generic_string()) < lower(b.generic_string());
    });
    return archives;
}

inline void writeTempThenRename(const std::filesystem::path& destination,
                                std::span<const std::byte> bytes) {
    const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
    auto temp = destination;
    temp += ".tmp";
    temp += std::to_string(ticks);
    {
        std::ofstream stream(temp, std::ios::binary | std::ios::trunc);
        if (!stream) throw std::runtime_error("could not open cache temp file: " + temp.string());
        stream.write(reinterpret_cast<const char*>(bytes.data()),
                     static_cast<std::streamsize>(bytes.size()));
        if (!stream) throw std::runtime_error("could not write cache temp file: " + temp.string());
    }
    std::error_code ec;
    std::filesystem::rename(temp, destination, ec);
    if (ec) {
        std::filesystem::remove(temp, ec);
        throw std::runtime_error("could not move cache file into place: " + destination.string());
    }
}

}  // namespace fo4ide::assets::texture_files
