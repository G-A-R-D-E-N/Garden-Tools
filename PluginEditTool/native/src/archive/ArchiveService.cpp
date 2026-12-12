#include <fo4ide/archive/ArchiveService.hpp>
#include <fo4/archive/ba2.hpp>
#include <fo4/archive/ba2_compat.hpp>
#include <fo4/archive/ba2_hash.hpp>
#include <fo4/archive/ba2_pack.hpp>
#include <fo4/archive/ba2_open.hpp>
#include <fo4/archive/ba2_texture.hpp>
#include <fo4/io/atomic_write.hpp>
#include <fo4ide/core/SameFile.hpp>
#include <fo4ide/tools/GameWriteGuard.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <set>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <variant>

namespace fo4ide::archive {
namespace {

std::string lower(std::string value) {
    std::ranges::transform(value, value.begin(), [](unsigned char c) {
        return static_cast<char>(std::tolower(c));
    });
    return value;
}

Result<std::string> textResult(Result<nlohmann::json> result) {
    if (!result) return std::unexpected(result.error());
    if (result->is_string()) return result->get<std::string>();
    return result->dump();
}

std::string joinSources(const std::vector<std::filesystem::path>& sources) {
    std::ostringstream joined;
    for (std::size_t index = 0; index < sources.size(); ++index) {
        if (index != 0) joined << ',';
        joined << sources[index].string();
    }
    return joined.str();
}

std::filesystem::path stagingPathFor(const std::filesystem::path& destination) {
    const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
    return destination.parent_path() /
        (destination.stem().string() + ".packing-" + std::to_string(ticks) + ".ba2");
}

bool officialArchiveName(const std::filesystem::path& path) {
    const auto name = lower(path.filename().string());
    if (!name.ends_with(".ba2")) return false;
    const auto digit = [](unsigned char c) { return std::isdigit(c) != 0; };
    const auto alpha = [](unsigned char c) { return std::isalpha(c) != 0; };
    if (name.size() >= 11 && name.starts_with("cc") && name.compare(5, 3, "fo4") == 0 &&
        std::all_of(name.begin() + 2, name.begin() + 5, alpha) && std::all_of(name.begin() + 8, name.begin() + 11, digit)) {
        return true;
    }
    for (const std::string_view stem : {"fallout4", "dlcrobot", "dlccoast", "dlcworkshop01", "dlcworkshop02",
                                        "dlcworkshop03", "dlcnukaworld", "dlcultrahighresolution"}) {
        if (name == std::string(stem) + ".ba2" || name.starts_with(std::string(stem) + " - ")) return true;
    }
    return false;
}

Error outputExists(const std::filesystem::path& destination) {
    return Error{"ArchiveOutputExists",
        "Output archive already exists: " + destination.string() + ". Pass overwrite=true to replace it"};
}

Result<void> publishArchive(const std::filesystem::path& staged,
                            const std::filesystem::path& destination,
                            bool overwrite) {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(staged, ec)) {
        return std::unexpected(Error{"Archive2Failed",
            "Archive2.exe reported success but wrote no archive"});
    }
    try {
        std::ifstream input(staged, std::ios::binary);
        if (!input) throw std::runtime_error("could not open staged archive");
        auto output = fo4::io::StagedFile::create(destination);
        std::array<char, 65536> buffer{};
        while (input) {
            input.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
            const auto count = input.gcount();
            output.write(std::span<const std::byte>(reinterpret_cast<const std::byte*>(buffer.data()),
                                                    static_cast<std::size_t>(count)));
        }
        if (!input.eof()) throw std::runtime_error("could not read staged archive");
        output.finish();
        output.verify(static_cast<std::size_t>(std::filesystem::file_size(staged)));
        if (overwrite) {
            std::move(output).commit();
        } else if (!std::move(output).commit_if_absent()) {
            return std::unexpected(outputExists(destination));
        }
    } catch (const std::exception& error) {
        return std::unexpected(Error{"ArchiveOutputFailed",
            "Could not publish the packed archive: " + std::string(error.what())});
    }
    std::filesystem::remove(staged, ec);
    return {};
}

std::optional<Error> guardGameDataWrite(const tools::Locator& tools,
                                        const std::filesystem::path& targetPath,
                                        bool allowOverride,
                                        const std::function<std::vector<std::string>()>& runningProcesses) {
    const auto root = tools.fallout4Root();
    if (root.empty()) return std::nullopt;
    const auto verdict = tools::evaluateGameDataWriteGuard(
        targetPath, tools::WriteGuardOptions{root / "Data", allowOverride, runningProcesses});
    if (!verdict.allowed) return Error{verdict.code, verdict.message};
    return std::nullopt;
}

std::vector<std::byte> readFileBytes(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary | std::ios::ate);
    if (!input) throw std::runtime_error("could not open file: " + path.string());
    const auto size = input.tellg();
    if (size < 0) throw std::runtime_error("could not determine size: " + path.string());
    std::vector<std::byte> bytes(static_cast<std::size_t>(size));
    input.seekg(0);
    if (!bytes.empty()) {
        input.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
        if (!input.good() && !input.eof()) throw std::runtime_error("could not read file: " + path.string());
    }
    return bytes;
}

void writeFileAtomic(const std::filesystem::path& destination, std::span<const std::byte> bytes) {
    if (!destination.parent_path().empty()) {
        std::filesystem::create_directories(destination.parent_path());
    }
    auto staged = fo4::io::StagedFile::create(destination);
    if (!bytes.empty()) staged.write(bytes);
    staged.finish();
    staged.verify(bytes.size());
    std::move(staged).commit();
}

std::string sanitizeRelativeArchivePath(std::string_view raw) {
    std::string out;
    out.reserve(raw.size());
    for (const char ch : raw) {
        out.push_back(ch == '/' ? '\\' : ch);
    }
    while (!out.empty() && out.front() == '\\') out.erase(out.begin());
    while (!out.empty() && out.back() == '\\') out.pop_back();
    bool escapes = false;
    for (std::size_t start = 0; start <= out.size();) {
        const auto end = out.find('\\', start);
        const auto part = std::string_view(out).substr(start, end == std::string::npos ? end : end - start);
        if (part == "..") escapes = true;
        if (end == std::string::npos) break;
        start = end + 1;
    }
    if (out.empty() || escapes || out.find(':') != std::string::npos) {
        throw std::invalid_argument("invalid relative mod asset path: " + std::string(raw));
    }
    return out;
}

bool isPlainFileName(std::string_view name) {
    if (name.empty() || name.back() == '.' || name.back() == ' ' ||
        name.find_first_of("/\\:*?\"<>|") != std::string_view::npos ||
        std::ranges::any_of(name, [](unsigned char c) { return c < 0x20; })) {
        return false;
    }
    auto stem = lower(std::string(name.substr(0, name.find('.'))));
    while (!stem.empty() && stem.back() == ' ') stem.pop_back();
    const bool numberedDevice = stem.size() == 4 && (stem.starts_with("com") || stem.starts_with("lpt")) &&
                                stem[3] >= '1' && stem[3] <= '9';
    return !numberedDevice && stem != "con" && stem != "prn" && stem != "aux" && stem != "nul";
}

bool isUnderDirectory(const std::filesystem::path& base, const std::filesystem::path& candidate) {
    const auto rel = candidate.lexically_normal().lexically_relative(base.lexically_normal());
    return !rel.empty() && rel != "." && *rel.begin() != "..";
}

std::filesystem::path relativeFsPath(std::string_view normalizedBackslashPath) {
    std::string slash(normalizedBackslashPath);
    for (auto& ch : slash) {
        if (ch == '\\') ch = '/';
    }
    return std::filesystem::path(slash);
}

bool isDdsPath(std::string_view path) {
    return lower(std::string(path)).ends_with(".dds");
}

struct PackedArchive {
    std::filesystem::path path;
    std::size_t files{0};
    std::size_t bytes{0};
    std::size_t sharedChunks{0};
    std::uint64_t sharedBytes{0};
};

fo4::archive::Ba2PackOptions radiclePackOptions(bool textures, const PackOptions& options) {
    fo4::archive::Ba2PackOptions out;
    out.kind = textures ? fo4::archive::Ba2Kind::texture : fo4::archive::Ba2Kind::general;
    out.version = 1;
    out.compress = options.compression != PackCompression::none;
    out.share_data = options.shareData;
    out.split_bytes = std::min<std::uint64_t>(options.splitMb, 1u << 24) << 20;
    return out;
}

fo4::archive::Ba2Compression radiclePackMode(const PackOptions& options) {
    return options.compression == PackCompression::all ? fo4::archive::Ba2Compression::deflate
                                                       : fo4::archive::Ba2Compression::automatic;
}

Result<std::vector<PackedArchive>> writeParts(const std::vector<fo4::archive::Ba2PackPart>& parts,
                                              const std::filesystem::path& outputBa2,
                                              bool overwrite,
                                              bool pruneStale,
                                              std::vector<std::filesystem::path>* created) {
    std::vector<std::filesystem::path> destinations;
    for (std::size_t index = 0; index < parts.size(); ++index) {
        destinations.push_back(fo4::archive::ba2_split_path(outputBa2, index));
    }
    if (!overwrite) {
        for (const auto& destination : destinations) {
            std::error_code ec;
            if (std::filesystem::exists(destination, ec) || ec) return std::unexpected(outputExists(destination));
        }
    }
    std::vector<PackedArchive> written;
    for (std::size_t index = 0; index < parts.size(); ++index) {
        std::error_code ec;
        const bool existed = std::filesystem::exists(destinations[index], ec);
        writeFileAtomic(destinations[index], parts[index].bytes);
        if (!existed && created != nullptr) created->push_back(destinations[index]);
        written.push_back({destinations[index], parts[index].file_count, parts[index].bytes.size(),
                           parts[index].shared_chunks, parts[index].shared_bytes});
    }
    if (overwrite && pruneStale) {
        for (std::size_t index = parts.size();; ++index) {
            const auto stale = fo4::archive::ba2_split_path(outputBa2, index);
            std::error_code ec;
            if (officialArchiveName(stale) || !std::filesystem::is_regular_file(stale, ec)) break;
            std::filesystem::remove(stale, ec);
            if (ec) break;
        }
    }
    return written;
}

Result<std::vector<PackedArchive>> packWithRadicle(const std::vector<ModExportAsset>& assets,
                                                   const std::filesystem::path& outputBa2,
                                                   bool textures,
                                                   const PackOptions& options,
                                                   bool overwrite,
                                                   bool pruneStale,
                                                   std::vector<std::filesystem::path>* created) {
    fo4::archive::Ba2Packer packer(radiclePackOptions(textures, options));
    const auto mode = radiclePackMode(options);
    for (const auto& asset : assets) {
        packer.add(sanitizeRelativeArchivePath(asset.relativePath), readFileBytes(asset.sourcePath), mode);
    }
    return writeParts(packer.finish(), outputBa2, overwrite, pruneStale, created);
}

std::string describePacked(const std::vector<PackedArchive>& archives) {
    std::size_t files = 0;
    std::size_t bytes = 0;
    std::size_t sharedChunks = 0;
    std::uint64_t sharedBytes = 0;
    std::string names;
    for (const auto& archive : archives) {
        files += archive.files;
        bytes += archive.bytes;
        sharedChunks += archive.sharedChunks;
        sharedBytes += archive.sharedBytes;
        if (!names.empty()) names += ", ";
        names += archive.path.string();
    }
    std::string text = archives.size() == 1
        ? "Packed " + std::to_string(files) + " file(s) into " + names + " (" + std::to_string(bytes) +
              " bytes, native Radicle BA2)."
        : "Packed " + std::to_string(files) + " file(s) into " + std::to_string(archives.size()) +
              " archives: " + names + " (" + std::to_string(bytes) + " bytes, native Radicle BA2).";
    if (sharedChunks != 0) {
        text += " Shared data stored " + std::to_string(sharedChunks) + " repeated chunk(s) once, saving " +
                std::to_string(sharedBytes) + " bytes.";
    }
    return text;
}

}

ArchiveService::ArchiveService(process::Runner& runner,
                               const tools::Locator& tools,
                               IArchiveBackend& backend)
    : runner_(runner), tools_(tools), backend_(backend) {}

void ArchiveService::setRunningProcessProbe(std::function<std::vector<std::string>()> probe) {
    runningProcesses_ = std::move(probe);
}

Result<nlohmann::json> ArchiveService::list(const std::filesystem::path& archivePath,
                                             std::string filter,
                                             int limit,
                                             std::string filterMode) {
    return backend_.invoke("list", {
        {"archivePath", archivePath.string()},
        {"filter", std::move(filter)},
        {"limit", limit},
        {"filterMode", std::move(filterMode)}
    });
}

Result<std::string> ArchiveService::extractFile(const std::filesystem::path& archivePath,
                                                 std::string innerPath,
                                                 const std::filesystem::path& outputPath,
                                                 bool overwrite,
                                                 bool forceGameDataOverride) {
    if (auto blocked = guardGameDataWrite(tools_, outputPath, forceGameDataOverride, runningProcesses_)) {
        return std::unexpected(*blocked);
    }
    return textResult(backend_.invoke("extractFile", {
        {"archivePath", archivePath.string()},
        {"innerPath", std::move(innerPath)},
        {"outputPath", outputPath.string()},
        {"overwrite", overwrite}
    }));
}

Result<std::string> ArchiveService::extractSelected(
    const std::filesystem::path& archivePath,
    const std::vector<std::string>& innerPaths,
    const std::filesystem::path& outputDirectory,
    bool overwrite,
    bool protectNames,
    bool forceGameDataOverride) {
    if (auto blocked = guardGameDataWrite(tools_, outputDirectory, forceGameDataOverride, runningProcesses_)) {
        return std::unexpected(*blocked);
    }
    return textResult(backend_.invoke("extractSelected", {
        {"archivePath", archivePath.string()},
        {"innerPaths", innerPaths},
        {"outputDirectory", outputDirectory.string()},
        {"overwrite", overwrite},
        {"protectNames", protectNames}
    }));
}

Result<std::string> ArchiveService::extractAll(const std::filesystem::path& archivePath,
                                                const std::filesystem::path& outputDirectory,
                                                std::string filter,
                                                int limit,
                                                std::string filterMode,
                                                bool overwrite,
                                                bool protectNames,
                                                bool forceGameDataOverride) {
    if (auto blocked = guardGameDataWrite(tools_, outputDirectory, forceGameDataOverride, runningProcesses_)) {
        return std::unexpected(*blocked);
    }
    return textResult(backend_.invoke("extractAll", {
        {"archivePath", archivePath.string()},
        {"outputDirectory", outputDirectory.string()},
        {"filter", std::move(filter)},
        {"limit", limit},
        {"filterMode", std::move(filterMode)},
        {"overwrite", overwrite},
        {"protectNames", protectNames}
    }));
}

Result<nlohmann::json> ArchiveService::compare(const std::filesystem::path& archiveA,
                                                const std::filesystem::path& archiveB) {
    return backend_.invoke("compare", {
        {"archiveA", archiveA.string()},
        {"archiveB", archiveB.string()}
    });
}

Result<nlohmann::json> ArchiveService::scanTextures(const std::vector<std::filesystem::path>& roots,
                                                    const std::filesystem::path& modFolder,
                                                    const std::filesystem::path& pluginPath,
                                                    int limit,
                                                    int largeDimension) {
    const auto utf8Text = [](const std::filesystem::path& path) {
        const auto text = path.u8string();
        return std::string(text.begin(), text.end());
    };
    nlohmann::json rootTexts = nlohmann::json::array();
    for (const auto& root : roots) rootTexts.push_back(utf8Text(root));
    return backend_.invoke("scanTextures", {
        {"roots", std::move(rootTexts)},
        {"modFolder", utf8Text(modFolder)},
        {"pluginPath", utf8Text(pluginPath)},
        {"limit", limit},
        {"largeDimension", largeDimension}
    });
}

Result<std::string> ArchiveService::pack(const std::vector<std::filesystem::path>& sources,
                                          std::filesystem::path outputBa2,
                                          std::string format,
                                          const std::filesystem::path& rootDirectory,
                                          bool compress,
                                          bool forceGameDataOverride,
                                          bool overwrite,
                                          std::optional<PackOptions> options) const {
    if (options) compress = options->compression != PackCompression::none;
    if (sources.empty()) return std::unexpected(Error{"ArchiveSourcesMissing", "Provide at least one source folder to pack"});
    for (const auto& source : sources) {
        if (!std::filesystem::is_directory(source)) {
            return std::unexpected(Error{"ArchiveSourceMissing", "Source folder not found: " + source.string()});
        }
        if (source.string().find(',') != std::string::npos) {
            return std::unexpected(Error{"ArchiveSourceAmbiguous",
                "Source folder name contains a comma, which Archive2 reads as a separator: " + source.string()});
        }
    }
    if (outputBa2.empty()) return std::unexpected(Error{"ArchiveOutputMissing", "Provide an output .ba2 path"});
    if (lower(outputBa2.extension().string()) != ".ba2") outputBa2 += ".ba2";
    if (officialArchiveName(outputBa2)) {
        return std::unexpected(Error{"ArchiveOutputOfficial",
            "Refusing to write an official Fallout 4 archive name: " + outputBa2.filename().string()});
    }
    if (auto blocked = guardGameDataWrite(tools_, outputBa2, forceGameDataOverride, runningProcesses_)) {
        return std::unexpected(*blocked);
    }
    std::error_code present;
    if (!overwrite && (std::filesystem::exists(outputBa2, present) || present)) return std::unexpected(outputExists(outputBa2));
    if (!std::filesystem::is_directory(rootDirectory)) {
        return std::unexpected(Error{"ArchiveRootMissing", "Root folder not found: " + rootDirectory.string()});
    }

    if (format.empty()) format = "General";
    const auto normalizedFormat = lower(format);
    if (normalizedFormat != "general" && normalizedFormat != "dds") {
        return std::unexpected(Error{"ArchiveFormatInvalid", "format must be 'General' or 'DDS'"});
    }
    format = normalizedFormat == "dds" ? "DDS" : "General";

    const auto archive2 = tools_.resolve(tools::Tool::Archive2);
    const bool uncompressedTextures = format == "DDS" && !compress;
    if (archive2.empty() || uncompressedTextures || (options && options->needsNative())) {
        std::vector<std::filesystem::path> created;
        try {
            std::vector<ModExportAsset> collected;
            std::set<std::string> seen;
            for (const auto& source : sources) {
                for (const auto& entry : std::filesystem::recursive_directory_iterator(source)) {
                    if (!entry.is_regular_file()) continue;
                    std::error_code relEc;
                    const auto rel = std::filesystem::relative(entry.path(), rootDirectory, relEc);
                    if (relEc || rel.empty()) continue;
                    const auto normRel = sanitizeRelativeArchivePath(rel.generic_string());
                    if (!seen.insert(lower(normRel)).second) continue;
                    collected.push_back(ModExportAsset{.sourcePath = entry.path(), .relativePath = normRel});
                }
            }
            if (collected.empty()) {
                return std::unexpected(Error{"ArchiveEmpty", "No files found in the selected source folders"});
            }
            const auto packOptions = options.value_or(PackOptions{
                .shareData = false, .splitMb = 0, .compression = compress ? PackCompression::all : PackCompression::none});
            auto packed = packWithRadicle(collected, outputBa2, format == "DDS", packOptions, overwrite,
                                          packOptions.splitMb != 0, &created);
            if (!packed) return std::unexpected(packed.error());
            return describePacked(*packed);
        } catch (const std::exception& ex) {
            std::error_code cleanupError;
            for (const auto& file : created) std::filesystem::remove(file, cleanupError);
            return std::unexpected(Error{"ArchivePackFailed", ex.what()});
        }
    }

    try {
        if (!outputBa2.parent_path().empty()) std::filesystem::create_directories(outputBa2.parent_path());
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"ArchiveOutputFailed", ex.what()});
    }

    const auto staging = stagingPathFor(outputBa2);
    process::Request request;
    request.executable = archive2;
    request.arguments = {
        joinSources(sources),
        "-f=" + format,
        "-c=" + staging.string(),
        "-r=" + rootDirectory.string()
    };
    if (!compress) request.arguments.emplace_back("-compression=None");
    request.timeout = std::chrono::minutes(10);

    auto run = runner_.run(request);
    const auto fail = [&](Error error) -> Result<std::string> {
        std::error_code cleanupError;
        std::filesystem::remove(staging, cleanupError);
        return std::unexpected(std::move(error));
    };
    if (!run) return fail(run.error());
    if (run->timedOut) return fail(Error{"Archive2Timeout", "Archive2.exe timed out after 10 minutes"});
    if (run->exitCode != 0) {
        return fail(Error{
            "Archive2Failed",
            "Archive2.exe failed (exit " + std::to_string(run->exitCode) + "): " + run->combined()
        });
    }
    if (auto published = publishArchive(staging, outputBa2, overwrite); !published) return fail(published.error());

    return "RESULT: success (output -> " + outputBa2.string() + ")\n\n" + run->combined();
}

Result<nlohmann::json> ArchiveService::archiveInfo(const std::filesystem::path& archivePath) const {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(archivePath, ec)) {
        return std::unexpected(Error{"ArchiveMissing", "Archive not found: " + archivePath.string()});
    }
    try {
        const auto reader = fo4::archive::Ba2Reader::open(archivePath);
        const auto summary = fo4::archive::summarize_ba2(reader);
        const bool textures = summary.kind == fo4::archive::Ba2Kind::texture;
        return nlohmann::json{
            {"archiveName", archivePath.filename().string()},
            {"type", textures ? "DX10" : "GNRL"},
            {"typeLabel", textures ? "Textures (DX10)" : "General (GNRL)"},
            {"version", summary.version},
            {"hasNameTable", summary.has_name_table},
            {"flags", nlohmann::json::array()},
            {"fileSize", summary.file_size},
            {"entryCount", summary.entry_count},
            {"chunkCount", summary.chunk_count},
            {"compressedChunks", summary.compressed_chunks},
            {"storedChunks", summary.stored_chunks},
            {"sharedChunks", summary.shared_chunks},
            {"sharedBytes", summary.shared_bytes},
            {"packedBytes", summary.packed_bytes},
            {"unpackedBytes", summary.unpacked_bytes}
        };
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"ArchiveInfoFailed", ex.what()});
    }
}

Result<nlohmann::json> ArchiveService::findIdentical(const std::filesystem::path& archivePath) const {
    std::error_code ec;
    if (!std::filesystem::is_regular_file(archivePath, ec)) {
        return std::unexpected(Error{"ArchiveMissing", "Archive not found: " + archivePath.string()});
    }
    try {
        const auto reader = fo4::archive::Ba2Reader::open(archivePath);
        nlohmann::json groups = nlohmann::json::array();
        std::uint64_t wasted = 0;
        std::size_t duplicates = 0;
        for (const auto& group : fo4::archive::find_identical_entries(reader)) {
            nlohmann::json paths = nlohmann::json::array();
            for (const auto index : group.entries) paths.push_back(reader.entries()[index].path);
            wasted += group.size * (group.entries.size() - 1);
            duplicates += group.entries.size();
            groups.push_back({{"size", group.size}, {"count", group.entries.size()}, {"paths", std::move(paths)}});
        }
        return nlohmann::json{
            {"archiveName", archivePath.filename().string()},
            {"groupCount", groups.size()},
            {"duplicateFiles", duplicates},
            {"wastedBytes", wasted},
            {"groups", std::move(groups)}
        };
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"ArchiveIdenticalFailed", ex.what()});
    }
}

Result<std::string> ArchiveService::edit(const std::filesystem::path& archivePath,
                                          const std::vector<ArchiveEdit>& edits,
                                          std::filesystem::path outputBa2,
                                          const PackOptions& options,
                                          bool forceGameDataOverride,
                                          bool overwrite) const {
    if (edits.empty()) return std::unexpected(Error{"ArchiveEditsMissing", "Provide at least one replace, add or remove"});
    std::error_code ec;
    if (!std::filesystem::is_regular_file(archivePath, ec)) {
        return std::unexpected(Error{"ArchiveMissing", "Archive not found: " + archivePath.string()});
    }
    if (outputBa2.empty()) outputBa2 = archivePath;
    if (lower(outputBa2.extension().string()) != ".ba2") outputBa2 += ".ba2";
    if (officialArchiveName(outputBa2)) {
        return std::unexpected(Error{"ArchiveOutputOfficial",
            "Refusing to write an official Fallout 4 archive name: " + outputBa2.filename().string()});
    }
    if (auto blocked = guardGameDataWrite(tools_, outputBa2, forceGameDataOverride, runningProcesses_)) {
        return std::unexpected(*blocked);
    }
    std::error_code present;
    if (!overwrite && (std::filesystem::exists(outputBa2, present) || present)) return std::unexpected(outputExists(outputBa2));

    std::vector<std::filesystem::path> created;
    try {
        std::vector<fo4::archive::Ba2Edit> converted;
        for (const auto& edit : edits) {
            fo4::archive::Ba2Edit item;
            item.path = sanitizeRelativeArchivePath(edit.relativePath);
            item.compression = radiclePackMode(options);
            if (!edit.remove) item.data = readFileBytes(edit.sourcePath);
            converted.push_back(std::move(item));
        }
        auto written = writeParts(fo4::archive::repack_ba2(archivePath, converted, radiclePackOptions(false, options)),
                                  outputBa2, overwrite, false, &created);
        if (!written) return std::unexpected(written.error());
        return describePacked(*written);
    } catch (const std::exception& ex) {
        std::error_code cleanupError;
        for (const auto& file : created) std::filesystem::remove(file, cleanupError);
        return std::unexpected(Error{"ArchiveEditFailed", ex.what()});
    }
}

Result<nlohmann::json> ArchiveService::previewEntry(const std::filesystem::path& archivePath,
                                                    std::string innerPath) {
    return backend_.invoke("previewEntry", {
        {"archivePath", archivePath.string()},
        {"innerPath", std::move(innerPath)}
    });
}

Result<nlohmann::json> ArchiveService::rewriteVersion(const std::filesystem::path& archivePath,
                                                      std::filesystem::path outputBa2,
                                                      std::uint32_t version,
                                                      bool overwrite,
                                                      bool forceGameDataOverride) const {
    if (version != 1 && version != 8) {
        return std::unexpected(Error{"ArchiveVersionInvalid", "version must be 1 (original game) or 8 (next-gen)"});
    }
    std::error_code sourceError;
    if (archivePath.empty() || !std::filesystem::is_regular_file(archivePath, sourceError)) {
        return std::unexpected(Error{"ArchiveSourceMissing", "Archive not found: " + archivePath.string()});
    }
    if (outputBa2.empty()) return std::unexpected(Error{"ArchiveOutputMissing", "Provide an output .ba2 path"});
    if (lower(outputBa2.extension().string()) != ".ba2") outputBa2 += ".ba2";
    if (core::sameFile(archivePath, outputBa2)) {
        return std::unexpected(Error{"ArchiveOutputIsSource",
            "Refusing to rewrite an archive in place; choose a new file name: " + outputBa2.string()});
    }
    if (officialArchiveName(outputBa2)) {
        return std::unexpected(Error{"ArchiveOutputOfficial",
            "Refusing to write an official Fallout 4 archive name: " + outputBa2.filename().string()});
    }
    if (auto blocked = guardGameDataWrite(tools_, outputBa2, forceGameDataOverride, runningProcesses_)) {
        return std::unexpected(*blocked);
    }
    std::error_code present;
    if (!overwrite && (std::filesystem::exists(outputBa2, present) || present)) {
        return std::unexpected(outputExists(outputBa2));
    }

    try {
        auto opened = fo4::archive::open_ba2(archivePath);
        std::uint32_t fromVersion = 0;
        std::size_t entries = 0;
        std::string kind;
        std::vector<fo4::archive::Ba2PackDiagnostic> diagnostics;
        std::vector<std::byte> serialized;
        if (auto* general = std::get_if<fo4::archive::Ba2GeneralArchive>(&opened)) {
            kind = "General";
            fromVersion = general->version;
            entries = general->entries.size();
            general->version = version;
            diagnostics = fo4::archive::validate_ba2_general_for_target(*general);
            serialized = version == 1 ? fo4::archive::write_ba2_general_v1(*general)
                                      : fo4::archive::write_ba2_general(*general);
        } else {
            auto& texture = std::get<fo4::archive::Ba2TextureArchive>(opened);
            kind = "DX10";
            fromVersion = texture.version;
            entries = texture.entries.size();
            texture.version = version;
            diagnostics = fo4::archive::validate_ba2_texture_for_target(texture);
            serialized = version == 1 ? fo4::archive::write_ba2_texture_v1(texture)
                                      : fo4::archive::write_ba2_texture(texture);
        }
        nlohmann::json rows = nlohmann::json::array();
        bool blockedByError = false;
        for (const auto& diagnostic : diagnostics) {
            blockedByError = blockedByError || diagnostic.is_error;
            rows.push_back({{"code", diagnostic.code}, {"entryPath", diagnostic.entry_path},
                            {"message", diagnostic.message}, {"isError", diagnostic.is_error}});
        }
        if (blockedByError) {
            return std::unexpected(Error{"ArchiveVersionBlocked",
                "The archive failed validation for version " + std::to_string(version) + ": " + rows.dump()});
        }
        auto staged = fo4::io::StagedFile::create(outputBa2);
        try {
            staged.write(serialized);
            staged.finish();
            staged.verify(serialized.size());
        } catch (...) {
            std::move(staged).cancel();
            throw;
        }
        if (overwrite) {
            std::move(staged).commit();
        } else if (!std::move(staged).commit_if_absent()) {
            return std::unexpected(outputExists(outputBa2));
        }
        return nlohmann::json{
            {"output", outputBa2.string()},
            {"type", kind},
            {"fromVersion", fromVersion},
            {"version", version},
            {"entries", entries},
            {"bytes", serialized.size()},
            {"diagnostics", std::move(rows)}};
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"ArchiveRewriteFailed", ex.what()});
    }
}

bool ArchiveService::readBackendAvailable() const noexcept {
    return backend_.available();
}

Result<nlohmann::json> ArchiveService::exportMod(const ModExportRequest& request) const {
    namespace fs = std::filesystem;
    if (request.modName.empty()) {
        return std::unexpected(Error{"ModNameMissing", "Provide a mod name before exporting"});
    }
    if (!isPlainFileName(request.modName)) {
        return std::unexpected(Error{"ModNameInvalid", "Mod name must be a single file name without path separators: " + request.modName});
    }
    if (request.outputDir.empty()) {
        return std::unexpected(Error{"ModOutputMissing", "Choose an output folder before exporting"});
    }
    const auto fmt = lower(request.format.empty() ? std::string("ba2") : request.format);
    if (fmt != "ba2" && fmt != "loose") {
        return std::unexpected(Error{"ModFormatInvalid", "Export format must be 'ba2' or 'loose'"});
    }
    if (request.plugins.empty() && request.assets.empty()) {
        return std::unexpected(Error{"ModExportEmpty", "Select at least one plugin or asset file to export"});
    }
    if (auto blocked = guardGameDataWrite(tools_, request.outputDir, request.forceGameDataOverride, runningProcesses_)) {
        return std::unexpected(*blocked);
    }

    std::vector<fs::path> created;
    std::error_code existsEc;
    const bool outputExisted = fs::exists(request.outputDir, existsEc);
    const auto rollback = [&]() {
        std::error_code ec;
        for (const auto& file : created) {
            fs::remove(file, ec);
            for (auto dir = file.parent_path(); isUnderDirectory(request.outputDir, dir); dir = dir.parent_path()) {
                if (!fs::remove(dir, ec)) break;
            }
        }
        if (!outputExisted) fs::remove(request.outputDir, ec);
    };
    const auto checkDest = [&](const fs::path& dest) -> std::optional<Error> {
        if (!isUnderDirectory(request.outputDir, dest)) {
            return Error{"ModPathInvalid", "Output path escapes the output folder: " + dest.string()};
        }
        if (!request.overwrite && fs::exists(dest)) {
            return Error{"ModOutputExists", "Refusing to overwrite existing file: " + dest.string()};
        }
        return std::nullopt;
    };

    try {
        struct PlannedFile {
            fs::path source;
            fs::path dest;
            const char* kind;
        };
        std::vector<PlannedFile> files;
        std::set<std::string> seenDest;

        for (const auto& plugin : request.plugins) {
            if (!fs::is_regular_file(plugin.sourcePath)) {
                return std::unexpected(Error{"ModSourceMissing", "Plugin file not found: " + plugin.sourcePath.string()});
            }
            const std::string fileName = plugin.name.empty() ? plugin.sourcePath.filename().string() : plugin.name;
            if (!isPlainFileName(fileName)) {
                return std::unexpected(Error{"ModNameInvalid", "Plugin name must be a single file name without path separators: " + fileName});
            }
            const auto dest = request.outputDir / fileName;
            if (!seenDest.insert(lower(dest.generic_string())).second) continue;
            if (auto bad = checkDest(dest)) return std::unexpected(*bad);
            files.push_back({plugin.sourcePath, dest, "plugin"});
        }
        const std::size_t pluginCount = files.size();

        std::vector<ModExportAsset> mainAssets;
        std::vector<ModExportAsset> texAssets;
        const auto mainBa2 = request.outputDir / (request.modName + " - Main.ba2");
        const auto texBa2 = request.outputDir / (request.modName + " - Textures.ba2");

        for (const auto& asset : request.assets) {
            if (!fs::is_regular_file(asset.sourcePath)) {
                return std::unexpected(Error{"ModSourceMissing", "Asset file not found: " + asset.sourcePath.string()});
            }
            const auto rel = sanitizeRelativeArchivePath(asset.relativePath);
            if (fmt == "loose") {
                const auto dest = request.outputDir / relativeFsPath(rel);
                if (!seenDest.insert(lower(dest.generic_string())).second) continue;
                if (auto bad = checkDest(dest)) return std::unexpected(*bad);
                files.push_back({asset.sourcePath, dest, "loose"});
            } else if (seenDest.insert((isDdsPath(rel) ? "t:" : "m:") + lower(rel)).second) {
                (isDdsPath(rel) ? texAssets : mainAssets).push_back(
                    ModExportAsset{.sourcePath = asset.sourcePath, .relativePath = rel});
            }
        }
        if (!mainAssets.empty()) {
            if (auto bad = checkDest(mainBa2)) return std::unexpected(*bad);
        }
        if (!texAssets.empty()) {
            if (auto bad = checkDest(texBa2)) return std::unexpected(*bad);
        }

        fs::create_directories(request.outputDir);
        nlohmann::json written = nlohmann::json::array();
        std::uint64_t totalBytes = 0;
        std::size_t looseFileCount = 0;

        for (const auto& file : files) {
            const bool existed = fs::exists(file.dest);
            const auto bytes = readFileBytes(file.source);
            writeFileAtomic(file.dest, bytes);
            if (!existed) created.push_back(file.dest);
            totalBytes += bytes.size();
            if (std::string_view(file.kind) == "loose") ++looseFileCount;
            written.push_back({{"path", file.dest.string()}, {"kind", file.kind}, {"bytes", bytes.size()}});
        }

        const PackOptions packOptions{
            .shareData = request.shareData,
            .splitMb = request.splitMb,
            .compression = request.compressionMode.value_or(request.compress ? PackCompression::perType : PackCompression::none)};
        std::uint64_t sharedBytes = 0;
        const auto packGroup = [&](const std::vector<ModExportAsset>& assets, const fs::path& base, bool textures,
                                   const char* kind) -> std::optional<Error> {
            auto packed = packWithRadicle(assets, base, textures, packOptions, request.overwrite, true, &created);
            if (!packed) {
                auto error = packed.error();
                if (error.type == "ArchiveOutputExists") error.type = "ModOutputExists";
                return error;
            }
            for (const auto& archive : *packed) {
                totalBytes += archive.bytes;
                sharedBytes += archive.sharedBytes;
                written.push_back({{"path", archive.path.string()}, {"kind", kind}, {"entries", archive.files},
                                   {"bytes", archive.bytes}, {"sharedChunks", archive.sharedChunks},
                                   {"sharedBytes", archive.sharedBytes}});
            }
            return std::nullopt;
        };
        if (!mainAssets.empty()) {
            if (auto bad = packGroup(mainAssets, mainBa2, false, "ba2-main")) {
                rollback();
                return std::unexpected(*bad);
            }
        }
        if (!texAssets.empty()) {
            if (auto bad = packGroup(texAssets, texBa2, true, "ba2-textures")) {
                rollback();
                return std::unexpected(*bad);
            }
        }

        return nlohmann::json{
            {"ok", true},
            {"modName", request.modName},
            {"format", fmt},
            {"outputDir", request.outputDir.string()},
            {"pluginCount", pluginCount},
            {"mainArchiveCount", mainAssets.size()},
            {"textureArchiveCount", texAssets.size()},
            {"looseFileCount", looseFileCount},
            {"totalBytes", totalBytes},
            {"sharedBytes", sharedBytes},
            {"writtenFiles", std::move(written)}
        };
    } catch (const std::exception& ex) {
        rollback();
        return std::unexpected(Error{"ModExportFailed", ex.what()});
    }
}

Result<nlohmann::json> ArchiveService::listFolderFiles(const std::filesystem::path& folderPath,
                                                       const std::filesystem::path& rootDirectory) const {
    if (folderPath.empty() || !std::filesystem::is_directory(folderPath)) {
        return std::unexpected(Error{"FolderMissing", "Folder not found: " + folderPath.string()});
    }
    const auto base = (!rootDirectory.empty() && std::filesystem::is_directory(rootDirectory))
        ? rootDirectory
        : folderPath;
    nlohmann::json files = nlohmann::json::array();
    try {
        for (const auto& entry : std::filesystem::recursive_directory_iterator(folderPath)) {
            if (!entry.is_regular_file()) continue;
            std::error_code ec;
            const auto rel = std::filesystem::relative(entry.path(), base, ec);
            if (ec || rel.empty()) continue;
            const auto size = entry.file_size(ec);
            files.push_back({
                {"sourcePath", entry.path().string()},
                {"relativePath", rel.generic_string()},
                {"bytes", ec ? 0 : size}
            });
        }
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"FolderScanFailed", ex.what()});
    }
    return nlohmann::json{{"folder", folderPath.string()}, {"files", std::move(files)}};
}

}
