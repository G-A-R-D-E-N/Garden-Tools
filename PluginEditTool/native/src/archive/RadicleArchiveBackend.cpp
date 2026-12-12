#include "Ba2EntryAdapter.hpp"
#include <fo4ide/archive/RadicleArchiveBackend.hpp>
#include <fo4ide/core/JsonInt.hpp>
#include <fo4ide/core/SameFile.hpp>
#include <fo4ide/core/ProtectedWriteName.hpp>

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <limits>
#include <map>
#include <optional>
#include <regex>
#include <set>
#include <string>
#include <string_view>
#include <system_error>
#include <type_traits>
#include <utility>
#include <variant>
#include <vector>

#include <fo4/archive/ba2.hpp>
#include <fo4/archive/ba2_open.hpp>
#include <fo4/archive/ba2_texture.hpp>
#include <fo4/archive/path_filter.hpp>
#include <fo4/archive/texture_scan.hpp>
#include <fo4/io/atomic_write.hpp>
#include <fo4/io/path_alias.hpp>
#include <fo4/io/path_text.hpp>
#include <fo4/text/bounded_regex.hpp>
#include <fo4/text/encoding.hpp>
#include <fo4ide/textures/DdsDecoder.hpp>

namespace fo4ide::archive {
namespace {

using fo4::archive::PathFilter;

std::string pathKey(const std::filesystem::path& path) {
    return fo4::text::fold(fo4::io::utf8(path));
}

bool isLinkStatus(const std::filesystem::file_status& status) {
#ifdef _MSVC_STL_VERSION
    return std::filesystem::is_symlink(status) || status.type() == std::filesystem::file_type::junction;
#else
    return std::filesystem::is_symlink(status);
#endif
}

std::string lower(std::string_view value) {
    std::string out(value);
    std::ranges::transform(out, out.begin(), [](unsigned char ch) {
        return static_cast<char>(std::tolower(ch));
    });
    return out;
}

std::string normalizedArchivePath(std::string_view path) {
    std::string out;
    out.reserve(path.size());
    for (const unsigned char ch : path) {
        if (ch == '/' || ch == '\\') out.push_back('\\');
        else out.push_back(static_cast<char>(std::tolower(ch)));
    }
    return out;
}

std::string stringField(const nlohmann::json& arguments, std::string_view name) {
    if (!arguments.is_object()) return {};
    const auto it = arguments.find(std::string(name));
    if (it == arguments.end() || !it->is_string()) return {};
    return it->get<std::string>();
}

int intField(const nlohmann::json& arguments, std::string_view name, int fallback) {
    if (!arguments.is_object()) return fallback;
    const auto it = arguments.find(std::string(name));
    if (it == arguments.end()) return fallback;
    return core::jsonIntSaturated(*it).value_or(fallback);
}

bool boolField(const nlohmann::json& arguments, std::string_view name, bool fallback) {
    if (!arguments.is_object()) return fallback;
    const auto it = arguments.find(std::string(name));
    if (it == arguments.end() || !it->is_boolean()) return fallback;
    return it->get<bool>();
}

using AnyArchive = fo4::archive::AnyBa2Archive;

template <typename Entry>
std::uint64_t entrySize(const Entry& entry) {
    std::uint64_t total = 0;
    for (const auto& chunk : entry.chunks) total += chunk.decompressed_size;
    return total;
}

using detail::extractEntry;
using detail::findEntry;

std::string asciiLower(std::string_view value) {
    std::string out(value);
    for (auto& ch : out) {
        if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
    }
    return out;
}

bool invalidWindowsComponent(std::string_view component) {
    if (component.empty() || component == "." || component == "..") return true;
    if (component.size() > 255) return true;
    if (component.back() == ' ' || component.back() == '.') return true;
    for (const unsigned char ch : component) {
        if (ch < 0x20 || std::string_view{"<>:\"|?*"}.find(static_cast<char>(ch)) != std::string_view::npos) {
            return true;
        }
    }

    auto base = asciiLower(component);
    if (const auto dot = base.find('.'); dot != std::string::npos) base.resize(dot);
    if (base == "con" || base == "prn" || base == "aux" || base == "nul" ||
        base == "conin$" || base == "conout$") return true;
    if (base.starts_with("com") || base.starts_with("lpt")) {
        const auto suffix = std::string_view(base).substr(3);
        if (suffix.size() == 1 && suffix[0] >= '1' && suffix[0] <= '9') return true;
        if (suffix == "\xC2\xB9" || suffix == "\xC2\xB2" || suffix == "\xC2\xB3") return true;
    }
    return false;
}

// Constraint: StagedFile appends ".radicle-tmp-<u64>-<n>" (13 + 20 + 1 + 1 bytes at most) in Radicle/src/io/atomic_write.cpp.
constexpr std::size_t kStagingSuffixReserve = 35;
constexpr std::size_t kMaxStagedFileName = 255 - kStagingSuffixReserve;

std::filesystem::path safeRelativePath(std::string_view innerPath) {
    if (innerPath.empty()) throw std::invalid_argument("archive entry path is empty");
    std::string normalized;
    normalized.reserve(innerPath.size());
    for (const char ch : innerPath) normalized.push_back(ch == '\\' ? '/' : ch);
    if (normalized.front() == '/' || normalized.find(':') != std::string::npos) {
        throw std::invalid_argument("unsafe absolute archive entry path: " + std::string(innerPath));
    }

    std::filesystem::path relative;
    std::size_t begin = 0;
    while (begin <= normalized.size()) {
        const auto end = normalized.find('/', begin);
        const auto length = end == std::string::npos ? normalized.size() - begin : end - begin;
        const std::string_view component(normalized.data() + begin, length);
        if (invalidWindowsComponent(component)) {
            throw std::invalid_argument("unsafe archive entry path component: " + std::string(component));
        }
        if (end == std::string::npos && component.size() > kMaxStagedFileName) {
            throw std::invalid_argument("archive entry file name is too long to stage: " + std::string(component) +
                                        " (limit " + std::to_string(kMaxStagedFileName) + " bytes, the staging suffix takes up to " +
                                        std::to_string(kStagingSuffixReserve) + " of the 255 a name may have)");
        }
        relative /= std::filesystem::path(std::u8string(component.begin(), component.end()));
        if (end == std::string::npos) break;
        begin = end + 1;
    }
    return relative;
}

void rejectSymlinkPath(const std::filesystem::path& path) {
    auto current = path.root_path();
    for (const auto& component : path.relative_path()) {
        current /= component;
        std::error_code ec;
        const auto status = std::filesystem::symlink_status(current, ec);
        if (ec || !std::filesystem::exists(status)) continue;
        if (isLinkStatus(status)) {
            throw std::invalid_argument("refusing extraction through symbolic link or junction: " + current.string() +
                                        " (pass the resolved target path)");
        }
    }
}

void requireWritableDestination(const std::filesystem::path& destination,
                                const std::filesystem::path& archivePath, bool overwrite) {
    if (core::sameFile(destination, archivePath)) {
        throw std::invalid_argument("refusing to extract over the source archive: " + archivePath.string());
    }
    std::error_code ec;
    if (!overwrite && std::filesystem::exists(std::filesystem::symlink_status(destination, ec))) {
        throw std::invalid_argument("refusing to replace an existing file: " + destination.string() +
                                    " (set overwrite to replace it)");
    }
}

std::filesystem::path destinationFor(const std::filesystem::path& root,
                                     std::string_view innerPath) {
    if (root.empty()) throw std::invalid_argument("output directory is empty");
    const auto absoluteRoot = std::filesystem::absolute(root).lexically_normal();
    rejectSymlinkPath(absoluteRoot);
    const auto relative = safeRelativePath(innerPath);
    const auto destination = (absoluteRoot / relative).lexically_normal();
    rejectSymlinkPath(destination.parent_path());
    return destination;
}

void rejectFileDirectoryConflicts(const std::filesystem::path& root,
                                  const std::vector<std::filesystem::path>& destinations) {
    const auto absoluteRoot = std::filesystem::absolute(root).lexically_normal();
    const auto rootKey = pathKey(absoluteRoot);
    std::error_code ec;
    if (const auto status = std::filesystem::symlink_status(absoluteRoot, ec);
        !ec && std::filesystem::exists(status) && !std::filesystem::is_directory(status)) {
        throw std::invalid_argument("output directory is an existing file: " + absoluteRoot.string());
    }
    std::set<std::string> files;
    for (const auto& destination : destinations) files.insert(pathKey(destination));
    fo4::io::DirectoryNameCache listings;
    for (const auto& destination : destinations) {
        if (const auto alias = fo4::io::find_aliased_component(absoluteRoot, destination, listings)) {
            throw std::invalid_argument("output path '" + alias->string() + "' resolves to an existing filesystem object under another name "
                                        "(for example, a Windows 8.3 short-name alias); extraction was refused instead of replacing it");
        }
        const auto destinationStatus = std::filesystem::symlink_status(destination, ec);
        if (!ec && std::filesystem::is_directory(destinationStatus)) {
            throw std::invalid_argument("archive entry needs a file but a directory exists: " + destination.string());
        }
        if (!ec && isLinkStatus(destinationStatus)) {
            throw std::invalid_argument("refusing to replace non-regular output path: " + destination.string());
        }
        for (auto ancestor = destination.parent_path(); !ancestor.empty(); ancestor = ancestor.parent_path()) {
            const auto key = pathKey(ancestor);
            if (key == rootKey || key.size() <= rootKey.size()) break;
            if (files.contains(key)) {
                throw std::invalid_argument("archive entry is both a file and a parent directory: " + ancestor.string());
            }
            const auto status = std::filesystem::symlink_status(ancestor, ec);
            if (!ec && std::filesystem::exists(status) && !std::filesystem::is_directory(status)) {
                throw std::invalid_argument("existing file where the archive needs a directory: " + ancestor.string());
            }
        }
    }
}

bool protectedArchiveName(std::string_view path) {
    const auto separator = path.find_last_of("/\\");
    return core::protectedWriteName(std::string(path.substr(separator == path.npos ? 0 : separator + 1))).has_value();
}

// Stages and atomically replaces the destination. All staging/replace
// mechanics come from Radicle's fo4::io::StagedFile (exclusive O_NOFOLLOW
// staging, fsync, single replace primitive) so extraction shares exactly
// the same replacement semantics as plugin/BA2/string writes — there is no
// second, weaker implementation, and the destination is never absent or
// truncated at any observation point.
void writeAtomically(const std::filesystem::path& destination,
                     std::span<const std::byte> bytes,
                     bool overwrite) {
    if (destination.empty()) throw std::invalid_argument("output path is empty");
    const auto parent = destination.parent_path();
    if (!parent.empty()) {
        rejectSymlinkPath(std::filesystem::absolute(parent).lexically_normal());
        std::filesystem::create_directories(parent);
        // Re-check immediately after creation: create_directories follows
        // symlinks, so a raced component must abort before anything is
        // staged. This narrows the check-to-use window as far as portable
        // C++ allows; the final replace never follows the destination.
        rejectSymlinkPath(std::filesystem::absolute(parent).lexically_normal());
    }
    {
        std::error_code statusError;
        const auto existingStatus = std::filesystem::symlink_status(destination, statusError);
        if (!statusError && std::filesystem::exists(existingStatus) &&
            (isLinkStatus(existingStatus) || std::filesystem::is_directory(existingStatus))) {
            throw std::invalid_argument("refusing to replace non-regular output path: " + destination.string());
        }
    }

    auto staged = fo4::io::StagedFile::create(destination);
    staged.write(bytes);
    staged.finish();
    try {
        staged.verify(bytes.size());
    } catch (...) {
        // Abandoning the attempt must not leave .radicle-tmp litter.
        std::move(staged).cancel();
        throw;
    }
    if (overwrite) {
        std::move(staged).commit();
    } else if (!std::move(staged).commit_if_absent()) {
        throw std::invalid_argument("output file already exists: " + destination.string());
    }
}

nlohmann::json listArchive(const nlohmann::json& arguments) {
    const auto path = std::filesystem::path(stringField(arguments, "archivePath"));
    const PathFilter filter(stringField(arguments, "filter"), stringField(arguments, "filterMode"));
    const auto limit = std::clamp(intField(arguments, "limit", 2000), 1, 100000);
    const auto archive = fo4::archive::open_ba2(path);

    nlohmann::json rows = nlohmann::json::array();
    std::size_t totalCount = 0;
    std::size_t matches = 0;
    std::visit([&](const auto& a) {
        totalCount = a.entries.size();
        for (const auto& entry : a.entries) {
            if (!filter.matches(entry.path)) continue;
            if (rows.size() < static_cast<std::size_t>(limit)) {
                rows.push_back({{"path", entry.path}, {"size", entrySize(entry)}});
            }
            ++matches;
        }
    }, archive);
    const auto shown = rows.size();
    return {
        {"archiveName", path.filename().string()},
        {"totalCount", totalCount},
        {"shownCount", shown},
        {"truncated", shown < matches},
        {"entries", std::move(rows)}
    };
}

nlohmann::json extractFile(const nlohmann::json& arguments) {
    const auto archivePath = std::filesystem::path(stringField(arguments, "archivePath"));
    const auto innerPath = stringField(arguments, "innerPath");
    const auto outputPath = std::filesystem::path(stringField(arguments, "outputPath"));
    const bool overwrite = boolField(arguments, "overwrite", false);
    requireWritableDestination(outputPath, archivePath, overwrite);
    const auto archive = fo4::archive::open_ba2(archivePath);
    std::vector<std::byte> payload;
    std::visit([&](const auto& a) {
        const auto* entry = findEntry(a, innerPath);
        if (entry == nullptr) {
            throw std::invalid_argument("archive entry not found: " + std::string(innerPath));
        }
        payload = extractEntry(*entry);
    }, archive);
    writeAtomically(outputPath, payload, overwrite);
    return "Extracted " + innerPath + " to " + outputPath.string();
}

nlohmann::json extractSelected(const nlohmann::json& arguments) {
    const auto archivePath = std::filesystem::path(stringField(arguments, "archivePath"));
    const auto outputDirectory = std::filesystem::path(stringField(arguments, "outputDirectory"));
    const bool overwrite = boolField(arguments, "overwrite", false);
    const auto archive = fo4::archive::open_ba2(archivePath);
    const auto pathsIt = arguments.find("innerPaths");
    if (pathsIt == arguments.end() || !pathsIt->is_array() || pathsIt->empty()) {
        throw std::invalid_argument("innerPaths must contain at least one archive entry path");
    }

    struct WorkItem {
        std::size_t entryIndex;
        std::filesystem::path destination;
    };
    std::vector<WorkItem> work;
    std::set<std::string> destinations;
    std::visit([&](const auto& a) {
        for (const auto& value : *pathsIt) {
            if (!value.is_string()) throw std::invalid_argument("innerPaths values must be strings");
            const auto innerPath = value.get<std::string>();
            const auto* entry = findEntry(a, innerPath);
            if (entry == nullptr) {
                throw std::invalid_argument("archive entry not found: " + innerPath);
            }
            const auto destination = destinationFor(outputDirectory, entry->path);
            requireWritableDestination(destination, archivePath, overwrite);
            if (boolField(arguments, "protectNames", false) && protectedArchiveName(entry->path)) {
                throw std::invalid_argument("archive entry has a protected output name: " + entry->path);
            }
            const auto key = pathKey(destination);
            if (!destinations.insert(key).second) {
                throw std::invalid_argument("selected entries collide at output path: " + destination.string());
            }
            work.push_back({static_cast<std::size_t>(entry - a.entries.data()), destination});
        }
    }, archive);
    {
        std::vector<std::filesystem::path> planned;
        for (const auto& item : work) planned.push_back(item.destination);
        rejectFileDirectoryConflicts(outputDirectory, planned);
    }

    for (const auto& item : work) {
        std::vector<std::byte> payload;
        std::visit([&](const auto& a) {
            payload = extractEntry(a.entries[item.entryIndex]);
        }, archive);
        writeAtomically(item.destination, payload, overwrite);
    }
    return "Extracted " + std::to_string(work.size()) + " file(s) to " + outputDirectory.string();
}

nlohmann::json extractAll(const nlohmann::json& arguments) {
    const auto archivePath = std::filesystem::path(stringField(arguments, "archivePath"));
    const auto outputDirectory = std::filesystem::path(stringField(arguments, "outputDirectory"));
    const bool overwrite = boolField(arguments, "overwrite", false);
    const PathFilter filter(stringField(arguments, "filter"), stringField(arguments, "filterMode"));
    const auto limitField = intField(arguments, "limit", 0);
    const std::size_t limit = limitField <= 0 ? std::numeric_limits<std::size_t>::max()
                                              : static_cast<std::size_t>(std::clamp(limitField, 1, 100000));
    const auto archive = fo4::archive::open_ba2(archivePath);

    std::vector<std::size_t> entryIndices;
    std::set<std::string> destinations;
    std::vector<std::filesystem::path> outputPaths;
    std::size_t matched = 0;
    std::visit([&](const auto& a) {
        for (std::size_t index = 0; index < a.entries.size(); ++index) {
            const auto& entry = a.entries[index];
            if (!filter.matches(entry.path)) continue;
            ++matched;
            if (entryIndices.size() >= limit) continue;
            const auto destination = destinationFor(outputDirectory, entry.path);
            requireWritableDestination(destination, archivePath, overwrite);
            if (boolField(arguments, "protectNames", false) && protectedArchiveName(entry.path)) {
                throw std::invalid_argument("archive entry has a protected output name: " + entry.path);
            }
            const auto key = pathKey(destination);
            if (!destinations.insert(key).second) {
                throw std::invalid_argument("archive entries collide at output path: " + destination.string());
            }
            entryIndices.push_back(index);
            outputPaths.push_back(destination);
        }
    }, archive);
    rejectFileDirectoryConflicts(outputDirectory, outputPaths);

    for (std::size_t index = 0; index < entryIndices.size(); ++index) {
        std::vector<std::byte> payload;
        std::visit([&](const auto& a) {
            payload = extractEntry(a.entries[entryIndices[index]]);
        }, archive);
        writeAtomically(outputPaths[index], payload, overwrite);
    }
    std::string message = "Extracted " + std::to_string(entryIndices.size()) + " file(s) to " + outputDirectory.string();
    if (matched > entryIndices.size()) {
        message += "\nWarning: " + std::to_string(matched - entryIndices.size()) +
                   " more matching entr" + (matched - entryIndices.size() == 1 ? "y was" : "ies were") +
                   " not extracted (limit " + std::to_string(limit) + ")";
    }
    return message;
}

nlohmann::json compareArchives(const nlohmann::json& arguments) {
    const auto pathA = std::filesystem::path(stringField(arguments, "archiveA"));
    const auto pathB = std::filesystem::path(stringField(arguments, "archiveB"));
    const auto archiveA = fo4::archive::open_ba2(pathA);
    const auto archiveB = fo4::archive::open_ba2(pathB);

    struct ErasedEntry {
        std::string path;
        std::uint64_t size;
        std::function<std::vector<std::byte>()> extract;
    };
    using EntryMap = std::map<std::string, ErasedEntry>;

    const auto makeMap = [](const AnyArchive& archive) {
        EntryMap map;
        std::visit([&](const auto& a) {
            for (const auto& entry : a.entries) {
                const auto key = normalizedArchivePath(entry.path);
                const auto* entryPtr = &entry;
                if (!map.emplace(key, ErasedEntry{
                                          entry.path,
                                          entrySize(entry),
                                          [entryPtr] { return extractEntry(*entryPtr); }}).second) {
                    throw std::invalid_argument("archive contains case-insensitive duplicate path: " + entry.path);
                }
            }
        }, archive);
        return map;
    };
    const auto a = makeMap(archiveA);
    const auto b = makeMap(archiveB);

    std::vector<std::string> added;
    std::vector<std::string> removed;
    std::vector<std::string> changed;
    std::size_t identical = 0;

    for (const auto& [key, entryA] : a) {
        const auto found = b.find(key);
        if (found == b.end()) {
            removed.push_back(entryA.path);
            continue;
        }
        const auto& entryB = found->second;
        if (entryA.size != entryB.size || entryA.extract() != entryB.extract()) {
            changed.push_back(entryB.path);
        } else {
            ++identical;
        }
    }
    for (const auto& [key, entryB] : b) {
        if (!a.contains(key)) added.push_back(entryB.path);
    }

    const auto sortPaths = [](std::vector<std::string>& paths) {
        std::ranges::sort(paths, {}, [](const std::string& path) { return lower(path); });
    };
    sortPaths(added);
    sortPaths(removed);
    sortPaths(changed);

    return {
        {"archiveA", pathA.filename().string()},
        {"archiveB", pathB.filename().string()},
        {"added", added},
        {"removed", removed},
        {"changed", changed},
        {"identicalCount", identical}
    };
}

std::string encodeBase64(std::span<const std::byte> data) {
    static constexpr char k_alphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((data.size() + 2) / 3) * 4);
    std::size_t index = 0;
    while (index + 3 <= data.size()) {
        const auto a = std::to_integer<std::uint32_t>(data[index]);
        const auto b = std::to_integer<std::uint32_t>(data[index + 1]);
        const auto c = std::to_integer<std::uint32_t>(data[index + 2]);
        const auto value = (a << 16u) | (b << 8u) | c;
        out.push_back(k_alphabet[(value >> 18u) & 0x3Fu]);
        out.push_back(k_alphabet[(value >> 12u) & 0x3Fu]);
        out.push_back(k_alphabet[(value >> 6u) & 0x3Fu]);
        out.push_back(k_alphabet[value & 0x3Fu]);
        index += 3;
    }
    const auto remaining = data.size() - index;
    if (remaining == 1) {
        const auto a = std::to_integer<std::uint32_t>(data[index]);
        out.push_back(k_alphabet[(a >> 2u) & 0x3Fu]);
        out.push_back(k_alphabet[(a << 4u) & 0x3Fu]);
        out.push_back('=');
        out.push_back('=');
    } else if (remaining == 2) {
        const auto a = std::to_integer<std::uint32_t>(data[index]);
        const auto b = std::to_integer<std::uint32_t>(data[index + 1]);
        const auto value = (a << 8u) | b;
        out.push_back(k_alphabet[(value >> 10u) & 0x3Fu]);
        out.push_back(k_alphabet[(value >> 4u) & 0x3Fu]);
        out.push_back(k_alphabet[(value << 2u) & 0x3Fu]);
        out.push_back('=');
    }
    return out;
}

// Preview mirrors the C# TextureService flow (resolve DDS from an archive,
// decode to PNG, hand the UI a data URL) but replaces the external texconv
// dependency with the in-process Radicle/native codecs.
nlohmann::json previewTexture(const nlohmann::json& arguments) {
    const auto archivePath = std::filesystem::path(stringField(arguments, "archivePath"));
    const auto innerPath = stringField(arguments, "innerPath");
    const bool reconstructZ = boolField(arguments, "reconstructZ", false);

    const auto archive = fo4::archive::open_ba2(archivePath);
    std::vector<std::byte> ddsBytes;
    std::visit([&](const auto& a) {
        const auto* entry = findEntry(a, innerPath);
        if (entry == nullptr) {
            throw std::invalid_argument("archive entry not found: " + std::string(innerPath));
        }
        ddsBytes = extractEntry(*entry);
    }, archive);

    const auto* begin = reinterpret_cast<const std::uint8_t*>(ddsBytes.data());
    const std::span<const std::uint8_t> dds(begin, ddsBytes.size());
    auto png = fo4ide::textures::ddsToPng(dds, reconstructZ);
    if (!png) {
        throw std::invalid_argument(png.error().message);
    }
    const auto& pngBytes = png.value();
    const std::span<const std::byte> pngSpan(
        reinterpret_cast<const std::byte*>(pngBytes.data()), pngBytes.size());
    return {
        {"dataUrl", "data:image/png;base64," + encodeBase64(pngSpan)},
        {"bytes", pngBytes.size()}
    };
}

constexpr std::size_t kPreviewTextBytes = 64 * 1024;
constexpr std::uint64_t kPreviewMaxEntryBytes = 16ull * 1024ull * 1024ull;

bool isPreviewText(std::string_view extension) {
    return extension == ".txt" || extension == ".xml" || extension == ".json" ||
           extension == ".psc" || extension == ".ini";
}

nlohmann::json previewEntry(const nlohmann::json& arguments) {
    const auto innerPath = stringField(arguments, "innerPath");
    const auto extension = lower(std::filesystem::path(innerPath).extension().string());
    if (extension == ".dds") {
        auto image = previewTexture(arguments);
        image["kind"] = "image";
        return image;
    }
    if (!isPreviewText(extension)) {
        return {{"kind", "none"},
                {"reason", "No preview for " + (extension.empty() ? std::string("this file type") : extension + " files")}};
    }
    const auto archivePath = std::filesystem::path(stringField(arguments, "archivePath"));
    const auto archive = fo4::archive::open_ba2(archivePath);
    std::vector<std::byte> payload;
    std::visit([&](const auto& a) {
        const auto* entry = findEntry(a, innerPath);
        if (entry == nullptr) {
            throw std::invalid_argument("archive entry not found: " + std::string(innerPath));
        }
        if (entrySize(*entry) > kPreviewMaxEntryBytes) return;
        payload = extractEntry(*entry);
    }, archive);
    if (payload.empty()) {
        return {{"kind", "none"}, {"reason", "The entry is empty or larger than 16 MiB, so it is not previewed"}};
    }
    const auto* begin = reinterpret_cast<const char*>(payload.data());
    std::size_t cut = std::min(payload.size(), kPreviewTextBytes);
    const bool truncated = cut < payload.size();
    while (truncated && cut > 0 && (static_cast<unsigned char>(begin[cut]) & 0xC0u) == 0x80u) --cut;
    return {{"kind", "text"},
            {"text", fo4::text::bytes_to_utf8(std::string_view(begin, cut))},
            {"truncated", truncated},
            {"bytes", payload.size()}};
}

std::vector<std::filesystem::path> pathList(const nlohmann::json& arguments, std::string_view name) {
    std::vector<std::filesystem::path> out;
    if (!arguments.is_object()) return out;
    const auto it = arguments.find(std::string(name));
    if (it == arguments.end() || !it->is_array()) return out;
    for (const auto& value : *it) {
        if (value.is_string() && !value.get<std::string>().empty()) {
            out.push_back(fo4::io::from_utf8(value.get<std::string>()));
        }
    }
    return out;
}

// Requires: pluginPath names a plugin file. A folder holding Fallout4.esm is the game Data folder, so only the plugin's own archives count there; any other folder is a mod folder and is scanned whole.
std::vector<std::filesystem::path> pluginScopeRoots(const std::filesystem::path& pluginPath) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(pluginPath, ec)) {
        throw std::invalid_argument("plugin_path is not an existing file: " + fo4::io::utf8(pluginPath));
    }
    const auto folder = pluginPath.parent_path();
    if (!std::filesystem::exists(folder / "Fallout4.esm", ec)) return {folder};
    const auto stem = lower(fo4::io::utf8(pluginPath.stem()));
    std::vector<std::filesystem::path> own;
    for (std::filesystem::directory_iterator it(folder, ec); !ec && it != std::filesystem::directory_iterator();
         it.increment(ec)) {
        std::error_code entryEc;
        if (!it->is_regular_file(entryEc)) continue;
        const auto& file = it->path();
        const auto name = lower(fo4::io::utf8(file.stem()));
        if (lower(fo4::io::utf8(file.extension())) == ".ba2" && (name == stem || name.starts_with(stem + " - "))) {
            own.push_back(file);
        }
    }
    return own;
}

nlohmann::json scanTextures(const nlohmann::json& arguments) {
    auto roots = pathList(arguments, "roots");
    const auto modFolder = stringField(arguments, "modFolder");
    if (!modFolder.empty()) roots.push_back(fo4::io::from_utf8(modFolder));
    const auto pluginPath = stringField(arguments, "pluginPath");
    if (!pluginPath.empty()) {
        for (auto& root : pluginScopeRoots(fo4::io::from_utf8(pluginPath))) roots.push_back(std::move(root));
    }
    if (roots.empty()) throw std::invalid_argument("provide roots, mod_folder or plugin_path to scan");
    for (const auto& root : roots) {
        std::error_code ec;
        if (!std::filesystem::exists(root, ec)) throw std::invalid_argument("path does not exist: " + fo4::io::utf8(root));
    }

    fo4::archive::TextureScanOptions options;
    options.max_findings = static_cast<std::size_t>(std::clamp(intField(arguments, "limit", 2000), 1, 50000));
    options.large_dimension = static_cast<std::uint32_t>(std::clamp(intField(arguments, "largeDimension", 4096), 0, 65535));
    const auto result = fo4::archive::scan_textures(roots, options);

    nlohmann::json findings = nlohmann::json::array();
    for (const auto& finding : result.findings) {
        findings.push_back({{"code", finding.code},
                            {"severity", std::string(fo4::archive::texture_severity_name(finding.severity))},
                            {"archive", finding.archive},
                            {"path", finding.path},
                            {"message", finding.message}});
    }
    return {{"texturesScanned", result.textures_scanned},
            {"archivesScanned", result.archives_scanned},
            {"errors", result.errors},
            {"warnings", result.warnings},
            {"infos", result.infos},
            {"truncated", result.truncated},
            {"largeDimension", options.large_dimension},
            {"findings", std::move(findings)}};
}

}

Result<nlohmann::json> RadicleArchiveBackend::invoke(
    std::string_view operation,
    const nlohmann::json& arguments) {
    try {
        if (operation == "list") return listArchive(arguments);
        if (operation == "extractFile") return extractFile(arguments);
        if (operation == "extractSelected") return extractSelected(arguments);
        if (operation == "extractAll") return extractAll(arguments);
        if (operation == "compare") return compareArchives(arguments);
        if (operation == "previewTexture") return previewTexture(arguments);
        if (operation == "previewEntry") return previewEntry(arguments);
        if (operation == "scanTextures") return scanTextures(arguments);
        return std::unexpected(Error{
            "ArchiveOperationUnsupported",
            "Unsupported Radicle archive operation: " + std::string(operation)
        });
    } catch (const fo4::text::RegexTimeout& error) {
        return std::unexpected(Error{"ArchiveFilterTimeout", error.what()});
    } catch (const std::regex_error& error) {
        return std::unexpected(Error{"ArchiveFilterInvalid", error.what()});
    } catch (const std::invalid_argument& error) {
        return std::unexpected(Error{"ArchiveRequestInvalid", error.what()});
    } catch (const fo4::archive::Ba2Error& error) {
        return std::unexpected(Error{"ArchiveReadFailed", error.what()});
    } catch (const std::exception& error) {
        return std::unexpected(Error{"ArchiveOperationFailed", error.what()});
    }
}

}
