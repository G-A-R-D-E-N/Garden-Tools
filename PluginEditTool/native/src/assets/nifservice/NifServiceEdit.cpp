#include <fo4ide/assets/NifService.hpp>

#include <fo4/core/error.hpp>
#include <fo4/nif/block_ops.hpp>
#include <fo4/nif/shape/shape_join.hpp>
#include <fo4/nif/structure.hpp>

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

std::string poseNames(const std::vector<fo4::nif::Pose>& poses) {
    std::string names;
    for (const auto& pose : poses) names += (names.empty() ? "" : ", ") + pose.name;
    return names.empty() ? "none" : names;
}

std::string joinNames(const std::vector<std::string>& names) {
    std::string joined;
    for (const auto& name : names) joined += (joined.empty() ? "" : ", ") + name;
    return joined.empty() ? "none" : joined;
}

std::vector<std::byte> replaceKeyChannel(const fo4::nif::NifFile& nif, std::uint32_t block, std::string_view channel,
                                         std::optional<std::uint32_t> interpolation,
                                         const std::vector<NifKeyArg>& keys) {
    auto current = fo4::nif::read_controller_keys(nif, block);
    const auto type = current.block_type;
    if (type == "NiBoolData" || type == "NiTextKeyExtraData") {
        throw std::invalid_argument(type + " keys are not float values, so set_keys does not write them");
    }
    const bool transform = type == "NiTransformData" || type == "NiKeyframeData";
    fo4::nif::KeyChannel* target = nullptr;
    std::size_t components = 1;
    bool quaternion = false;
    bool xyz = false;
    if (transform) {
        if (channel == "translation") {
            target = &current.translations;
            components = 3;
        } else if (channel == "scale") {
            target = &current.scales;
        } else if (channel == "rotation_quat") {
            target = &current.rotation_quat;
            components = 4;
            quaternion = true;
        } else if (channel == "rotation_x" || channel == "rotation_y" || channel == "rotation_z") {
            target = &current.rotation_xyz[static_cast<std::size_t>(channel.back() - 'x')];
            xyz = true;
        }
    } else if (channel == "data") {
        target = &current.data;
        components = type == "NiPosData" ? 3 : 1;
    }
    if (target == nullptr) {
        throw std::invalid_argument("channel '" + std::string(channel) + "' does not exist on " + type + "; use " +
            (transform ? "translation, scale, rotation_quat, rotation_x, rotation_y or rotation_z" : "data"));
    }
    const bool xyzNow = current.rotation_type == fo4::nif::k_key_xyz;
    if (quaternion && xyzNow) {
        throw std::invalid_argument("block " + std::to_string(block) + " uses XYZ rotations; write rotation_x, rotation_y and rotation_z");
    }
    if (xyz && !xyzNow && !current.rotation_quat.keys.empty()) {
        throw std::invalid_argument("block " + std::to_string(block) + " uses quaternion rotations; write rotation_quat");
    }
    const auto kind = interpolation.value_or(quaternion ? current.rotation_type : target->interpolation);
    if (kind == 0) throw std::invalid_argument("set_keys needs interpolation: the channel has no keys to take it from");
    if (kind < fo4::nif::k_key_linear || kind > fo4::nif::k_key_const || kind == fo4::nif::k_key_xyz) {
        throw std::invalid_argument("interpolation must be 1 (linear), 2 (quadratic), 3 (TBC) or 5 (constant)");
    }
    const auto numbers = keyNumbers(kind, components, quaternion);
    std::vector<fo4::nif::KeyRecord> records;
    for (std::size_t i = 0; i < keys.size(); ++i) {
        if (keys[i].value.size() != numbers) {
            throw std::invalid_argument("key " + std::to_string(i) + " needs " + std::to_string(numbers) +
                                        " numbers for interpolation " + std::to_string(kind) + " on " + std::string(channel));
        }
        fo4::nif::KeyRecord record;
        record.time = keys[i].time;
        for (const float number : keys[i].value) {
            const auto bits = std::bit_cast<std::uint32_t>(number);
            for (std::size_t shift = 0; shift < 4; ++shift) {
                record.value.push_back(std::byte{static_cast<std::uint8_t>(bits >> (8 * shift))});
            }
        }
        records.push_back(std::move(record));
    }
    target->interpolation = kind;
    target->keys = std::move(records);
    if (quaternion) current.rotation_type = kind;
    if (xyz) current.rotation_type = fo4::nif::k_key_xyz;
    return fo4::nif::write_controller_keys(nif, block, current);
}

}

Result<std::string> NifService::applyEdits(const std::filesystem::path& nifPath,
                                           const nlohmann::json& edits,
                                           const std::filesystem::path& outputPath,
                                           std::string_view expectedSource) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    if (edits.empty()) return std::unexpected(Error{"NoEdits", "No NIF edits to apply"});

    const auto target = outputPath.empty() ? nifPath : outputPath;
    std::vector<std::byte> bytes;
    try {
        const auto raw = readFile(nifPath);
        const auto source = std::as_bytes(std::span(raw));
        if (auto unchanged = requireUnchangedSource(nifPath, source, expectedSource); !unchanged) {
            return std::unexpected(unchanged.error());
        }
        bytes = fo4::nif::apply_edits_json(fo4::nif::read_nif(source), edits.dump());
    } catch (const fo4::parse_error& error) {
        return std::unexpected(Error{"NifEditFailed", error.parse_message()});
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifEditFailed", ex.what()});
    }
    if (auto committed = writeVerifiedNif(bytes, target, true, nifPath, expectedSource); !committed) {
        return std::unexpected(committed.error());
    }
    return "set OK (in-process)\nSaved: " + target.string();
}

Result<std::string> NifService::createTextureSet(const std::filesystem::path& nifPath,
                                                 std::uint32_t block,
                                                 const std::vector<std::string>& textures,
                                                 const std::filesystem::path& outputPath,
                                                 std::string_view expectedSource,
                                                 bool overwrite) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());

    const auto target = outputPath.empty() ? nifPath : outputPath;
    const bool replace = overwrite || isInPlaceSave(nifPath, outputPath);
    if (auto absent = refuseExisting(target, replace); !absent) return std::unexpected(absent.error());
    std::vector<std::byte> bytes;
    try {
        const auto raw = readFile(nifPath);
        const auto source = std::as_bytes(std::span(raw));
        if (auto unchanged = requireUnchangedSource(nifPath, source, expectedSource); !unchanged) {
            return std::unexpected(unchanged.error());
        }
        bytes = fo4::nif::create_texture_set(fo4::nif::read_nif(source), block, textures);
    } catch (const fo4::parse_error& error) {
        return std::unexpected(Error{"NifEditFailed", error.parse_message()});
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifEditFailed", ex.what()});
    }
    if (auto committed = writeVerifiedNif(bytes, target, replace, nifPath, expectedSource); !committed) {
        return std::unexpected(committed.error());
    }
    return "texture set OK (in-process)\nSaved: " + target.string();
}

Result<std::string> NifService::attachAlpha(const std::filesystem::path& nifPath,
                                            std::uint32_t block,
                                            std::uint16_t flags,
                                            std::uint8_t threshold,
                                            const std::filesystem::path& outputPath,
                                            std::string_view expectedSource,
                                            bool overwrite) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());

    const auto target = outputPath.empty() ? nifPath : outputPath;
    const bool replace = overwrite || isInPlaceSave(nifPath, outputPath);
    if (auto absent = refuseExisting(target, replace); !absent) return std::unexpected(absent.error());
    std::vector<std::byte> bytes;
    try {
        const auto raw = readFile(nifPath);
        const auto source = std::as_bytes(std::span(raw));
        if (auto unchanged = requireUnchangedSource(nifPath, source, expectedSource); !unchanged) {
            return std::unexpected(unchanged.error());
        }
        bytes = fo4::nif::attach_alpha_property(fo4::nif::read_nif(source), block, flags, threshold);
    } catch (const fo4::parse_error& error) {
        return std::unexpected(Error{"NifEditFailed", error.parse_message()});
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifEditFailed", ex.what()});
    }
    if (auto committed = writeVerifiedNif(bytes, target, replace, nifPath, expectedSource); !committed) {
        return std::unexpected(committed.error());
    }
    return "attach alpha OK (in-process)\nSaved: " + target.string();
}

Result<std::string> NifService::removeBlock(const std::filesystem::path& nifPath,
                                            std::uint32_t block,
                                            const std::filesystem::path& outputPath,
                                            std::string_view expectedSource,
                                            bool overwrite) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());

    const auto target = outputPath.empty() ? nifPath : outputPath;
    const bool replace = overwrite || isInPlaceSave(nifPath, outputPath);
    if (auto absent = refuseExisting(target, replace); !absent) return std::unexpected(absent.error());
    std::string removed;
    try {
        const auto raw = readFile(nifPath);
        const auto source = std::as_bytes(std::span(raw));
        if (auto unchanged = requireUnchangedSource(nifPath, source, expectedSource); !unchanged) {
            return std::unexpected(unchanged.error());
        }
        const auto removal = fo4::nif::remove_block(fo4::nif::read_nif(source), block);
        removed = std::to_string(block);
        for (const auto dependent : removal.removed) removed += ", " + std::to_string(dependent);
        if (auto committed = writeVerifiedNif(removal.bytes, target, replace, nifPath, expectedSource); !committed) {
            return std::unexpected(committed.error());
        }
    } catch (const fo4::parse_error& error) {
        return std::unexpected(Error{"NifEditFailed", error.parse_message()});
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifEditFailed", ex.what()});
    }
    return "remove block OK (in-process)\nSaved: " + target.string() + "\nRemoved: " + removed;
}

Result<std::string> NifService::blockOp(const std::filesystem::path& nifPath,
                                        std::string_view op,
                                        std::optional<std::uint32_t> block,
                                        std::optional<std::uint32_t> child,
                                        const std::filesystem::path& donorPath,
                                        const std::vector<std::uint32_t>& blocks,
                                        const std::filesystem::path& outputPath,
                                        std::string_view expectedSource,
                                        bool overwrite,
                                        const std::vector<std::vector<std::uint32_t>>& groups,
                                        const std::filesystem::path& posePath,
                                        std::string_view pose,
                                        std::string_view channel,
                                        std::optional<std::uint32_t> interpolation,
                                        const std::vector<NifKeyArg>& keys) const {
    if (op != "duplicate_block" && op != "append_child" && op != "sort_children_by_name" &&
        op != "merge_nif_into" && op != "bake_shape_transforms" && op != "join_shapes" &&
        op != "separate_shape" && op != "separate_by_bone" && op != "apply_pose" && op != "set_keys" &&
        op != "reparent_block") {
        return std::unexpected(Error{"InvalidBlockOp", "Unknown block op '" + std::string(op) +
            "'. Valid ops: duplicate_block, append_child, sort_children_by_name, merge_nif_into, bake_shape_transforms, "
            "join_shapes, separate_shape, separate_by_bone, apply_pose, set_keys, reparent_block"});
    }
    const bool bake = op == "bake_shape_transforms";
    const bool join = op == "join_shapes";
    if (!bake && !join && !block) return std::unexpected(Error{"InvalidArgument", std::string(op) + " needs block"});
    if ((op == "append_child" || op == "reparent_block") && !child) {
        return std::unexpected(Error{"InvalidArgument", std::string(op) + " needs child"});
    }
    if (op == "merge_nif_into" && donorPath.empty()) {
        return std::unexpected(Error{"InvalidArgument", "merge_nif_into needs donor_path"});
    }
    if ((bake || join) && blocks.empty()) return std::unexpected(Error{"InvalidArgument", std::string(op) + " needs blocks"});
    if (op == "separate_shape" && groups.empty()) return std::unexpected(Error{"InvalidArgument", "separate_shape needs groups"});
    if (op == "apply_pose" && (posePath.empty() || pose.empty())) {
        return std::unexpected(Error{"InvalidArgument", "apply_pose needs pose_path and pose"});
    }
    if (op == "set_keys" && (channel.empty() || keys.empty())) {
        return std::unexpected(Error{"InvalidArgument", "set_keys needs channel and keys"});
    }
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    if (op == "merge_nif_into") {
        if (auto valid = requireFile(donorPath, "Donor NIF"); !valid) return std::unexpected(valid.error());
    }
    if (op == "apply_pose") {
        if (auto valid = requireFile(posePath, "Pose library"); !valid) return std::unexpected(valid.error());
    }

    const auto target = outputPath.empty() ? nifPath : outputPath;
    const bool replace = overwrite || isInPlaceSave(nifPath, outputPath);
    if (auto absent = refuseExisting(target, replace); !absent) return std::unexpected(absent.error());
    std::vector<std::byte> bytes;
    std::string detail;
    try {
        const auto raw = readFile(nifPath);
        const auto source = std::as_bytes(std::span(raw));
        if (auto unchanged = requireUnchangedSource(nifPath, source, expectedSource); !unchanged) {
            return std::unexpected(unchanged.error());
        }
        const auto nif = fo4::nif::read_nif(source);
        if (op == "duplicate_block") {
            bytes = fo4::nif::duplicate_block(nif, *block);
        } else if (op == "append_child") {
            bytes = fo4::nif::append_child(nif, *block, *child);
        } else if (op == "reparent_block") {
            bytes = fo4::nif::reparent_block(nif, *child, *block);
        } else if (op == "sort_children_by_name") {
            bytes = fo4::nif::sort_children_by_name(nif, *block);
        } else if (op == "merge_nif_into") {
            bytes = fo4::nif::merge_nif_into(nif, readNif(donorPath), *block);
        } else if (join) {
            fo4::nif::JoinReport report;
            bytes = fo4::nif::join_shapes(nif, fo4::nif::JoinRequest{blocks}, &report);
            detail = "\nTarget: " + std::to_string(report.target) + "\nRemoved: ";
            for (const auto removed : report.removed) detail += std::to_string(removed) + (removed == report.removed.back() ? "" : ", ");
            detail += "\nVertices: " + std::to_string(report.vertices_before) + " -> " + std::to_string(report.vertices_after) +
                      "\nTriangles: " + std::to_string(report.triangles_before) + " -> " + std::to_string(report.triangles_after);
        } else if (op == "separate_shape" || op == "separate_by_bone") {
            fo4::nif::SeparateReport report;
            bytes = op == "separate_shape" ? fo4::nif::separate_shape(nif, fo4::nif::SeparateRequest{*block, groups}, &report)
                                           : fo4::nif::separate_by_bone(nif, *block, &report);
            for (const auto shape : report.blocks) detail += (detail.empty() ? "\nShapes: " : ", ") + std::to_string(shape);
        } else if (op == "apply_pose") {
            const auto poses = readPoseLibrary(posePath);
            const auto found = std::find_if(poses.begin(), poses.end(), [&](const fo4::nif::Pose& entry) { return entry.name == pose; });
            if (found == poses.end()) {
                return std::unexpected(Error{"NifEditFailed", "Pose '" + std::string(pose) + "' is not in the library. Poses: " + poseNames(poses)});
            }
            fo4::nif::PoseApplyReport report;
            bytes = fo4::nif::apply_pose_to_skin(nif, *block, *found, &report);
            detail = "\nApplied: " + std::to_string(report.applied) + "\nUnknown pose bones: " +
                     joinNames(report.unknown_pose_bones) + "\nUnposed skin bones: " + joinNames(report.unposed_bones);
            if (report.applied == 0) return std::unexpected(Error{"NifEditFailed", "Nothing posed." + detail});
        } else if (op == "set_keys") {
            bytes = replaceKeyChannel(nif, *block, channel, interpolation, keys);
            detail = "\nChannel: " + std::string(channel) + "\nKeys: " + std::to_string(keys.size());
        } else {
            fo4::nif::BakeReport report;
            bytes = fo4::nif::bake_shape_transforms(nif, blocks, &report);
            for (const auto baked : report.baked) detail += (detail.empty() ? "\nBaked: " : ", ") + std::to_string(baked);
            for (const auto& skipped : report.skipped) detail += "\nSkipped: " + skipped;
            if (report.baked.empty()) {
                return std::unexpected(Error{"NifEditFailed", "Nothing baked." + detail});
            }
        }
    } catch (const fo4::parse_error& error) {
        return std::unexpected(Error{"NifEditFailed", error.parse_message()});
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifEditFailed", ex.what()});
    }
    if (auto committed = writeVerifiedNif(bytes, target, replace, nifPath, expectedSource); !committed) {
        return std::unexpected(committed.error());
    }
    return std::string(op) + " OK (in-process)\nSaved: " + target.string() + detail;
}

}
