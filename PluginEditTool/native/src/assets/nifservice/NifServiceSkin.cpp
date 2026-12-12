#include <fo4ide/assets/NifService.hpp>

#include <fo4/core/error.hpp>
#include <fo4/nif/connect_points.hpp>
#include <fo4/nif/skin/skin_validate.hpp>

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

#include "NifServiceInternal.hpp"

namespace fo4ide::assets {

using namespace nif_service_detail;

namespace {

double displayFloat(float value) {
    char text[32];
    for (int digits = 1; digits <= 9; ++digits) {
        std::snprintf(text, sizeof text, "%.*g", digits, static_cast<double>(value));
        if (std::strtof(text, nullptr) == value) break;
    }
    return std::strtod(text, nullptr);
}

nlohmann::json floats(const float* values, std::size_t count) {
    auto out = nlohmann::json::array();
    for (std::size_t i = 0; i < count; ++i) out.push_back(displayFloat(values[i]));
    return out;
}

const char* resolutionName(fo4::nif::ConnectParentResolution resolution) {
    switch (resolution) {
        case fo4::nif::ConnectParentResolution::local: return "local";
        case fo4::nif::ConnectParentResolution::resolved: return "resolved";
        case fo4::nif::ConnectParentResolution::unresolved: return "unresolved";
        case fo4::nif::ConnectParentResolution::ambiguous: return "ambiguous";
    }
    return "unresolved";
}

nlohmann::json connectPointsJson(const fo4::nif::NifFile& nif) {
    auto blocks = nlohmann::json::array();
    for (const auto block : fo4::nif::connect_point_blocks(nif)) {
        const auto& type = nif.blocks()[block].type;
        if (type == fo4::nif::k_connect_parents_type) {
            const auto value = fo4::nif::read_connect_parents(nif, block);
            auto points = nlohmann::json::array();
            for (const auto& point : value.points) {
                const auto resolution = fo4::nif::connect_parent_resolution(nif, point);
                auto entry = nlohmann::json{{"parent", point.parent}, {"name", point.name},
                                            {"rotation", floats(point.rotation, 4)},
                                            {"translation", floats(point.translation, 3)},
                                            {"scale", displayFloat(point.scale)},
                                            {"resolution", resolutionName(resolution)}};
                if (resolution == fo4::nif::ConnectParentResolution::local ||
                    resolution == fo4::nif::ConnectParentResolution::resolved) {
                    const auto world = fo4::nif::connect_point_world_position(nif, point);
                    entry["world"] = floats(world.data(), world.size());
                }
                points.push_back(std::move(entry));
            }
            blocks.push_back({{"block", block}, {"type", type}, {"name", value.name}, {"points", points}});
        } else {
            const auto value = fo4::nif::read_connect_children(nif, block);
            blocks.push_back({{"block", block}, {"type", type}, {"name", value.name},
                              {"skinned", value.skinned}, {"names", value.names}});
        }
    }
    return blocks;
}

fo4::nif::Shape shapeForBlock(const fo4::nif::NifFile& nif, std::uint32_t block) {
    if (block >= nif.blocks().size() || !fo4::nif::is_shape_block_type(nif.blocks()[block].type)) {
        throw std::invalid_argument("block " + std::to_string(block) + " is not a tri-shape");
    }
    return fo4::nif::read_shape(nif, block);
}

nlohmann::json boneNamesJson(const fo4::nif::Shape& shape) {
    auto names = nlohmann::json::array();
    for (const auto& bone : shape.bones) names.push_back(bone.name);
    return names;
}

nlohmann::json influencesJson(const fo4::nif::NifFile& nif, std::uint32_t block, std::uint32_t vertex) {
    const auto shape = shapeForBlock(nif, block);
    if (vertex >= shape.verts.size() / 3) {
        throw std::invalid_argument("there is no vertex " + std::to_string(vertex));
    }
    auto list = nlohmann::json::array();
    for (const auto& influence : fo4::nif::influences_of(shape, vertex)) {
        const auto bone = static_cast<std::size_t>(influence.bone);
        list.push_back({{"bone", influence.bone},
                        {"name", bone < shape.bones.size() ? shape.bones[bone].name : std::string{}},
                        {"weight", displayFloat(influence.weight)}});
    }
    return nlohmann::json{{"block", block},       {"name", shape.name},   {"vertex", vertex},
                          {"bones", boneNamesJson(shape)}, {"influences", list}};
}

nlohmann::json influencedByJson(const fo4::nif::NifFile& nif, std::uint32_t block, std::int32_t bone,
                                float minimum) {
    const auto shape = shapeForBlock(nif, block);
    const auto found = fo4::nif::influenced_by(shape, bone, minimum);
    auto vertices = nlohmann::json::array();
    for (const auto vertex : found.vertices) vertices.push_back(vertex);
    auto out = nlohmann::json{{"block", block},      {"name", shape.name},          {"bone", found.bone},
                              {"bone_name", found.name}, {"vertices", vertices},     {"weight", displayFloat(found.weight)},
                              {"minimum", displayFloat(minimum)}};
    if (found.any()) {
        out["min"] = floats(found.min.data(), 3);
        out["max"] = floats(found.max.data(), 3);
    }
    return out;
}

nlohmann::json skinReportJson(const fo4::nif::NifFile& nif, std::uint32_t block) {
    const auto shape = shapeForBlock(nif, block);
    const auto report = fo4::nif::validate_skin(nif, shape);
    auto findings = nlohmann::json::array();
    for (const auto& finding : report.findings) {
        findings.push_back({{"level", finding.level == fo4::nif::SkinFindingLevel::error ? "error" : "warning"},
                            {"where", finding.where},
                            {"what", finding.what}});
    }
    return nlohmann::json{{"block", report.block},
                          {"name", shape.name},
                          {"bones", report.bones},
                          {"bind_transforms", report.bind_transforms},
                          {"used_bones", report.used_bones},
                          {"ok", report.ok()},
                          {"errors", report.errors()},
                          {"warnings", report.warnings()},
                          {"findings", findings}};
}

}

Result<std::string> NifService::connectPoints(const std::filesystem::path& nifPath) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    try {
        return connectPointsJson(readNif(nifPath)).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    } catch (const fo4::parse_error& error) {
        return std::unexpected(Error{"NifReadFailed", error.parse_message()});
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifReadFailed", ex.what()});
    }
}

Result<std::string> NifService::influences(const std::filesystem::path& nifPath, std::uint32_t block,
                                           std::uint32_t vertex) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    try {
        return influencesJson(readNif(nifPath), block, vertex)
            .dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    } catch (const fo4::parse_error& error) {
        return std::unexpected(Error{"NifReadFailed", error.parse_message()});
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifReadFailed", ex.what()});
    }
}

Result<std::string> NifService::influencedBy(const std::filesystem::path& nifPath, std::uint32_t block,
                                             std::int32_t bone, float minimum) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    try {
        return influencedByJson(readNif(nifPath), block, bone, minimum)
            .dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    } catch (const fo4::parse_error& error) {
        return std::unexpected(Error{"NifReadFailed", error.parse_message()});
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifReadFailed", ex.what()});
    }
}

Result<std::string> NifService::validateSkin(const std::filesystem::path& nifPath, std::uint32_t block) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    try {
        return skinReportJson(readNif(nifPath), block)
            .dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    } catch (const fo4::parse_error& error) {
        return std::unexpected(Error{"NifReadFailed", error.parse_message()});
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifReadFailed", ex.what()});
    }
}

Result<std::string> NifService::applyConnectPoints(const std::filesystem::path& nifPath,
                                                   const std::string& opsText,
                                                   const std::filesystem::path& outputPath,
                                                   bool overwrite,
                                                   std::string_view expectedSource) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    if (outputPath.empty()) return std::unexpected(Error{"InvalidPath", "Output NIF path is empty"});
    const bool replace = overwrite || isInPlaceSave(nifPath, outputPath);
    if (auto absent = refuseExisting(outputPath, replace); !absent) return std::unexpected(absent.error());
    std::vector<std::byte> bytes;
    try {
        const auto raw = readFile(nifPath);
        const auto source = std::as_bytes(std::span(raw));
        if (auto unchanged = requireUnchangedSource(nifPath, source, expectedSource); !unchanged)
            return std::unexpected(unchanged.error());
        bytes = fo4::nif::apply_connect_point_edits_json(fo4::nif::read_nif(source), opsText);
    } catch (const fo4::parse_error& error) {
        return std::unexpected(Error{"NifEditFailed", error.parse_message()});
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifEditFailed", ex.what()});
    }
    if (auto committed = writeVerifiedNif(bytes, outputPath, replace, nifPath); !committed) {
        return std::unexpected(committed.error());
    }
    return "connect points OK (in-process)\nSaved: " + outputPath.string();
}

}
