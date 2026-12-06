#include <fo4ide/assets/NifService.hpp>

#include <fo4/core/error.hpp>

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

nlohmann::json keyChannelJson(std::string_view name, const fo4::nif::KeyChannel& channel, std::uint32_t interpolation,
                              std::size_t components, bool quaternion) {
    const auto numbers = keyNumbers(interpolation, components, quaternion);
    auto keys = nlohmann::json::array();
    for (std::size_t i = 0; i < channel.keys.size(); ++i) {
        const auto& bytes = channel.keys[i].value;
        if (bytes.size() != numbers * 4) {
            throw std::invalid_argument("key " + std::to_string(i) + " of " + std::string(name) + " holds " +
                                        std::to_string(bytes.size()) + " bytes, not " + std::to_string(numbers * 4));
        }
        auto value = nlohmann::json::array();
        for (std::size_t at = 0; at < numbers; ++at) {
            std::uint32_t bits = 0;
            for (std::size_t shift = 0; shift < 4; ++shift) {
                bits |= std::uint32_t{std::to_integer<std::uint8_t>(bytes[at * 4 + shift])} << (8 * shift);
            }
            value.push_back(std::bit_cast<float>(bits));
        }
        keys.push_back({{"time", channel.keys[i].time}, {"value", std::move(value)}});
    }
    return {{"channel", std::string(name)}, {"interpolation", interpolation}, {"components", components}, {"keys", std::move(keys)}};
}

nlohmann::json keysJson(const fo4::nif::NifFile& nif, std::uint32_t block) {
    const auto current = fo4::nif::read_controller_keys(nif, block);
    const auto& type = current.block_type;
    if (type == "NiBoolData" || type == "NiTextKeyExtraData") {
        throw std::invalid_argument(type + " keys are not float values, so nif_keys_get does not read them");
    }
    auto channels = nlohmann::json::array();
    const auto list = [&](std::string_view name, const fo4::nif::KeyChannel& channel, std::uint32_t interpolation,
                          std::size_t components, bool quaternion) {
        if (interpolation != 0 && !channel.keys.empty()) {
            channels.push_back(keyChannelJson(name, channel, interpolation, components, quaternion));
        }
    };
    if (type == "NiTransformData" || type == "NiKeyframeData") {
        list("translation", current.translations, current.translations.interpolation, 3, false);
        list("scale", current.scales, current.scales.interpolation, 1, false);
        if (current.rotation_type == fo4::nif::k_key_xyz) {
            constexpr std::string_view names[] = {"rotation_x", "rotation_y", "rotation_z"};
            for (std::size_t axis = 0; axis < 3; ++axis) {
                list(names[axis], current.rotation_xyz[axis], current.rotation_xyz[axis].interpolation, 1, false);
            }
        } else {
            list("rotation_quat", current.rotation_quat, current.rotation_type, 4, true);
        }
    } else {
        list("data", current.data, current.data.interpolation, type == "NiPosData" ? 3 : 1, false);
    }
    return {{"block", block}, {"block_type", type}, {"channels", std::move(channels)}};
}

}

Result<std::string> NifService::keys(const std::filesystem::path& nifPath, std::uint32_t block) const {
    if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
    try {
        return keysJson(readNif(nifPath), block).dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    } catch (const fo4::parse_error& error) {
        return std::unexpected(Error{"NifReadFailed", error.parse_message()});
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifReadFailed", ex.what()});
    }
}

Result<std::string> NifService::listPoses(const std::filesystem::path& posePath, const std::filesystem::path& nifPath,
                                          std::optional<std::uint32_t> block) const {
    if (nifPath.empty() != !block) {
        return std::unexpected(Error{"InvalidArgument", "path and block go together: give both to dry-run the poses against a skin, or neither"});
    }
    if (auto valid = requireFile(posePath, "Pose library"); !valid) return std::unexpected(valid.error());
    try {
        const auto poses = readPoseLibrary(posePath);
        std::optional<fo4::nif::NifFile> nif;
        if (block) {
            if (auto valid = requireFile(nifPath, "NIF"); !valid) return std::unexpected(valid.error());
            nif = readNif(nifPath);
        }
        auto list = nlohmann::json::array();
        for (const auto& pose : poses) {
            nlohmann::json entry{{"name", pose.name}, {"bones", pose.bones.size()}};
            if (nif) {
                try {
                    fo4::nif::PoseApplyReport report;
                    fo4::nif::apply_pose_to_skin(*nif, *block, pose, &report);
                    entry["applied"] = report.applied;
                    entry["unknown_pose_bones"] = report.unknown_pose_bones;
                    entry["unposed_bones"] = report.unposed_bones;
                } catch (const fo4::parse_error& error) {
                    entry["error"] = error.parse_message();
                } catch (const std::exception& ex) {
                    entry["error"] = ex.what();
                }
            }
            list.push_back(std::move(entry));
        }
        return nlohmann::json{{"poses", std::move(list)}}.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
    } catch (const fo4::parse_error& error) {
        return std::unexpected(Error{"NifReadFailed", error.parse_message()});
    } catch (const std::exception& ex) {
        return std::unexpected(Error{"NifReadFailed", ex.what()});
    }
}

}
