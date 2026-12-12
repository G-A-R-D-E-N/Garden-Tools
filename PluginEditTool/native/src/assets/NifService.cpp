#include <fo4ide/assets/NifService.hpp>

#include <fo4/core/error.hpp>
#include <fo4/nif/lint/nif_fix.hpp>
#include <fo4/nif/sidecar/sidecar_generate.hpp>

#include <algorithm>
#include <bit>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <exception>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "nifservice/NifServiceInternal.hpp"

namespace fo4ide::assets {

using namespace nif_service_detail;

namespace {

Result<std::string> fixInProcess(const std::filesystem::path& nifPath, const std::filesystem::path& outputPath,
                                 std::string_view check, bool overwrite) {
    std::vector<std::byte> bytes;
    try {
        bytes = fo4::nif::fix_nif(readNif(nifPath), check);
    } catch (const fo4::parse_error& error) {
        return std::unexpected(Error{"NifFixFailed", error.parse_message()});
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifFixFailed", ex.what()});
    }
    auto verify = writeVerifiedNif(bytes, outputPath, overwrite, nifPath);
    if (!verify) return std::unexpected(verify.error());
    return "RESULT: fix OK (in-process)\nSaved: " + outputPath.string() + "\n" + *verify;
}

}

Result<void> NifService::requireFile(const std::filesystem::path& path, std::string_view label) const {
    if (path.empty()) return std::unexpected(Error{"InvalidPath", std::string(label) + " path is empty"});
    if (!std::filesystem::is_regular_file(path)) {
        return std::unexpected(Error{"FileNotFound", std::string(label) + " not found: " + path.string()});
    }
    return {};
}

Result<std::string> NifService::inspect(const std::filesystem::path& nifPath) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    return renderInspect(nifPath);
}

Result<std::string> NifService::geometry(const std::filesystem::path& nifPath, bool includeSkin) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    return renderGeometry(nifPath, includeSkin);
}

Result<nlohmann::json> NifService::geometryJsonFromBytes(std::span<const std::byte> bytes,
                                                         bool includeSkin,
                                                         bool includeSourceHash) const {
    return renderGeometryJson(bytes, includeSkin, includeSourceHash);
}

Result<std::string> NifService::verify(const std::filesystem::path& nifPath) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    return renderVerifyJson(nifPath);
}

Result<std::string> NifService::tree(const std::filesystem::path& nifPath) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    return renderTree(nifPath);
}

Result<std::string> NifService::segments(const std::filesystem::path& nifPath, std::uint32_t block) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    return renderSegments(nifPath, block);
}

Result<std::string> NifService::generateSsf(const std::filesystem::path& nifPath, std::uint32_t block,
                                            const std::filesystem::path& outputPath, bool overwrite) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    auto extension = outputPath.extension().string();
    std::transform(extension.begin(), extension.end(), extension.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (extension != ".ssf") {
        return std::unexpected(Error{"SsfGenerateFailed", "out must name the .ssf file to write; nothing was written"});
    }
    if (auto absent = refuseExisting(outputPath, overwrite); !absent) return std::unexpected(absent.error());
    std::string text;
    std::string name;
    fo4::nif::SsfDiagnostics diagnostics;
    try {
        const auto nif = readNif(nifPath);
        if (block >= nif.blocks().size() || nif.blocks()[block].type != "BSSubIndexTriShape") {
            return std::unexpected(Error{"SsfGenerateFailed",
                "block " + std::to_string(block) + " is not a BSSubIndexTriShape; nothing was written"});
        }
        name = fo4::nif::read_shape(nif, block).name;
        text = fo4::nif::generate_ssf(fo4::nif::read_segments(nif, block), name, nif.strings(), &diagnostics);
    } catch (const fo4::parse_error& error) {
        return std::unexpected(Error{"SsfGenerateFailed", error.parse_message()});
    } catch (const std::exception& error) {
        return std::unexpected(Error{"SsfGenerateFailed", error.what()});
    }
    try {
        const auto bytes = std::as_bytes(std::span(text));
        if (!outputPath.parent_path().empty()) std::filesystem::create_directories(outputPath.parent_path());
        auto staged = fo4::io::StagedFile::create(outputPath);
        staged.write(bytes);
        staged.finish();
        staged.verify(bytes.size());
        if (auto published = publishNif(std::move(staged), outputPath, overwrite); !published) {
            return std::unexpected(published.error());
        }
    } catch (const std::exception& error) {
        return std::unexpected(Error{"SsfGenerateFailed", error.what()});
    }
    const auto list = [](const std::vector<std::uint32_t>& ids) {
        std::string joined;
        for (const auto id : ids) joined += (joined.empty() ? "" : ", ") + std::to_string(id);
        return joined;
    };
    const std::size_t droppedCount = diagnostics.unresolved_ids.size() + diagnostics.ambiguous_ids.size();
    const bool dropped = droppedCount != 0;
    std::string report =
        std::string(dropped ? "ssf PARTIAL (" + std::to_string(droppedCount) + " bone ids left out, in-process)"
                            : "ssf OK (in-process)") +
                         "\nSaved: " + outputPath.string() + "\nShape: " + name;
    if (!diagnostics.unresolved_ids.empty()) report += "\nUnresolved bone IDs: " + list(diagnostics.unresolved_ids);
    if (!diagnostics.ambiguous_ids.empty()) report += "\nAmbiguous bone IDs: " + list(diagnostics.ambiguous_ids);
    return report;
}

Result<std::string> NifService::fix(const std::filesystem::path& nifPath,
                                    const std::filesystem::path& outputPath, std::string_view check,
                                    bool overwrite) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    if (outputPath.empty()) return std::unexpected(Error{"InvalidPath", "Output NIF path is empty"});
    if (auto absent = refuseExisting(outputPath, overwrite); !absent) return std::unexpected(absent.error());
    return fixInProcess(nifPath, outputPath, check, overwrite);
}

std::optional<NifCollisionShape> parseCollisionShape(std::string_view text) {
    if (text == "none") return NifCollisionShape::none;
    if (text == "box") return NifCollisionShape::box;
    if (text == "hull") return NifCollisionShape::hull;
    if (text == "mesh") return NifCollisionShape::mesh;
    return std::nullopt;
}

}
