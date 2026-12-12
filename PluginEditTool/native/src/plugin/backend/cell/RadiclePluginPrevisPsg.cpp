#include <fo4ide/plugin/RadiclePluginBackend.hpp>
#include <fo4ide/tools/GameWriteGuard.hpp>

#include <fo4/previs/psg.hpp>

#include <exception>
#include <filesystem>
#include <string>
#include <system_error>

#include "../../previs/RadiclePluginPrevisIo.hpp"
#include "../../common/RadiclePluginSupport.hpp"

namespace fo4ide::plugin {

namespace {

bool hasExtension(const std::filesystem::path& path, std::string_view wanted) {
    return support::asciiLower(path.extension().string()) == wanted;
}

bool hasParentReference(const std::filesystem::path& path) {
    for (const auto& part : path) {
        if (part == "..") return true;
    }
    return false;
}

}

Result<nlohmann::json> RadiclePluginBackend::compressPrevisPsg(const nlohmann::json& arguments) {
    const auto subject = support::stringArgument(arguments, 0);
    const auto output = support::stringArgument(arguments, 1);
    bool apply = true;
    support::tryBoolArgument(arguments, 2, apply);
    if (subject.empty()) {
        return std::unexpected(Error{"PrevisPsgArgs", "compress PSG requires a plugin name or a .psg path"});
    }

    std::filesystem::path root;
    std::filesystem::path dataDirectory;
    {
        OpLock lock(*this, OpLock::Mode::Read);
        root = previsOutputRoot_.empty() ? dataDirectory_ : previsOutputRoot_;
        dataDirectory = dataDirectory_;
    }

    const std::filesystem::path subjectPath(subject);
    std::filesystem::path source;
    std::error_code existsError;
    if (hasExtension(subjectPath, ".psg")) {
        source = subjectPath;
        if (!source.is_absolute() && !root.empty() && !std::filesystem::exists(source, existsError)) source = root / source;
    } else {
        if (root.empty()) {
            return std::unexpected(Error{"PrevisDataDir", "no Data folder is configured; set one in Settings"});
        }
        source = root / (subjectPath.stem().string() + " - Geometry.psg");
    }

    std::filesystem::path destination;
    if (output.empty()) {
        destination = source.parent_path() / (source.stem().string() + ".csg");
    } else if (hasExtension(std::filesystem::path(output), ".csg")) {
        destination = output;
    } else {
        destination = std::filesystem::path(output) / (source.stem().string() + ".csg");
    }
    if (!output.empty()) {
        if (hasParentReference(std::filesystem::path(output))) {
            return std::unexpected(Error{"PrevisPsgOutput", "output must not contain '..': " + output});
        }
        if (destination.is_relative() && !root.empty()) destination = root / destination;
    }
    if (!fo4ide::tools::isPathInsideDirectory(destination, root) &&
        !fo4ide::tools::isPathInsideDirectory(destination, dataDirectory)) {
        return std::unexpected(Error{"PrevisPsgOutput", "output must be inside the previs output folder or the Data folder: " +
                                                            destination.string()});
    }
    if (!fo4ide::tools::isPathInsideDirectory(source, root) &&
        !fo4ide::tools::isPathInsideDirectory(source, dataDirectory)) {
        return std::unexpected(Error{"PrevisPsgSource", "source .psg must be inside the previs output folder or the Data folder: " +
                                                            source.string()});
    }

    const auto psgBytes = readBinaryFile(source);
    if (psgBytes.empty()) {
        return std::unexpected(Error{"PsgNotFound", "no readable .psg at " + source.string() +
                                                       "; generate the precombined data first"});
    }
    std::vector<std::byte> csgBytes;
    std::size_t rows = 0;
    std::size_t streamBytes = 0;
    std::size_t chunks = 0;
    try {
        const auto psg = fo4::previs::parse_psg(psgBytes);
        rows = psg.rows.size();
        streamBytes = psg.stream.size();
        csgBytes = fo4::previs::compress_psg(psgBytes);
        chunks = fo4::previs::parse_csg(csgBytes).chunks.size();
    } catch (const std::exception& error) {
        return std::unexpected(Error{"PrevisPsgInvalid", source.string() + " cannot be compressed: " + error.what()});
    }

    nlohmann::json result = {{"source", source.string()},
                             {"destination", destination.string()},
                             {"rows", rows},
                             {"streamBytes", streamBytes},
                             {"chunks", chunks},
                             {"csgBytes", csgBytes.size()},
                             {"applied", apply}};
    if (!apply) return result;
    if (!dataDirectory.empty()) {
        const auto guard = fo4ide::tools::evaluateGameDataWriteGuard(
            destination, fo4ide::tools::WriteGuardOptions{dataDirectory, false, {}});
        if (!guard.allowed) return std::unexpected(Error{guard.code, guard.message});
    }
    if (!writeBinaryFile(destination, csgBytes)) {
        return std::unexpected(Error{"PrevisPsgWrite", "could not write " + destination.string()});
    }
    return result;
}

}
