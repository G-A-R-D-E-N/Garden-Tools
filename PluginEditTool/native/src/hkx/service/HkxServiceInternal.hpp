#pragma once

#include <algorithm>
#include <array>
#include <atomic>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <functional>
#include <iomanip>
#include <iterator>
#include <limits>
#include <memory>
#include <mutex>
#include <optional>
#include <span>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>
#include <utility>
#include <vector>

#include <fo4ide/hkx/HkxService.hpp>
#include <fo4/hkx/animation_sources.hpp>
#include <fo4/hkx/character_save.hpp>
#include <fo4/hkx/track_names.hpp>

namespace fo4ide::hkx::service_detail {

using fo4::hkx::HkxAnimation;
using fo4::hkx::HkxAnimationBinding;
using fo4::hkx::HkxPackfile;
using fo4::hkx::HkxSkeleton;
using fo4::hkx::HkxStatus;

inline constexpr std::array<std::string_view, 10> kStatusNames{
    "Ok", "Truncated", "BadMagic", "UnsupportedLayout", "MissingSection",
    "BadSection", "FixupOutOfRange", "DuplicateFixup", "BadClassName", "MissingObject",
};

inline Result<void> requireFile(const std::filesystem::path& path, std::string_view label) {
    if (path.empty()) return std::unexpected(Error{"InvalidPath", std::string(label) + " path is empty"});
    if (!std::filesystem::is_regular_file(path)) {
        return std::unexpected(Error{"FileNotFound", std::string(label) + " not found: " + path.string()});
    }
    return {};
}

inline Result<void> checkStatus(HkxStatus status, std::string_view step) {
    if (status == HkxStatus::Ok) return {};
    const auto name = kStatusNames[static_cast<std::size_t>(status)];
    return std::unexpected(Error{"HkxRead", std::string(step) + " failed: " + std::string(name)});
}

inline Result<std::vector<std::byte>> readBytes(const std::filesystem::path& path) { return readHkxBytes(path); }

inline Result<void> openPackfile(const std::filesystem::path& path, HkxPackfile& packfile) {
    auto bytes = readBytes(path);
    if (!bytes) return std::unexpected(bytes.error());
    auto status = checkStatus(fo4::hkx::read_packfile(*bytes, packfile), "packfile read");
    if (status) return status;
    if (const auto reason = fo4::hkx::describe_packfile_refusal(*bytes); !reason.empty()) {
        return std::unexpected(Error{status.error().type, status.error().message + " (" + reason + ")"});
    }
    return status;
}

inline Result<HkxSkeleton> loadSkeleton(const std::filesystem::path& path) {
    HkxPackfile packfile;
    if (auto opened = openPackfile(path, packfile); !opened) return std::unexpected(opened.error());
    HkxSkeleton skeletonData;
    if (auto status = checkStatus(fo4::hkx::read_skeleton(packfile, skeletonData), "skeleton read"); !status) {
        return std::unexpected(status.error());
    }
    return skeletonData;
}

struct FileStamp {
    std::filesystem::path path;
    std::uintmax_t size{0};
    std::filesystem::file_time_type written{};

    friend bool operator==(const FileStamp&, const FileStamp&) = default;
};

inline Result<FileStamp> stampOf(const std::filesystem::path& path) {
    std::error_code ec;
    FileStamp stamp{path};
    stamp.size = std::filesystem::file_size(path, ec);
    if (ec) return std::unexpected(Error{"ReadFailed", "Could not stat " + path.string()});
    stamp.written = std::filesystem::last_write_time(path, ec);
    if (ec) return std::unexpected(Error{"ReadFailed", "Could not stat " + path.string()});
    return stamp;
}

inline Result<fo4::hkx::AnimationSources> openAssets(const std::filesystem::path& dataFolder,
                                              const std::filesystem::path& mo2InstanceDir,
                                              std::string_view mo2Profile) {
    if (mo2InstanceDir.empty()) {
        if (!mo2Profile.empty()) {
            return std::unexpected(Error{"InvalidMo2", "mo2_profile needs mo2_instance_dir"});
        }
        if (!std::filesystem::is_directory(dataFolder)) {
            return std::unexpected(Error{"DataFolderNotFound", "data folder not found: " + dataFolder.string()});
        }
    }
    try {
        fo4::hkx::AnimationSourceRequest request;
        request.data_dir = dataFolder;
        request.mo2_instance = mo2InstanceDir;
        request.profile = std::string(mo2Profile);
        return fo4::hkx::open_animation_sources(request);
    } catch (const fo4::hkx::AnimationSourceError& error) {
        return std::unexpected(Error{"InvalidSources", error.what()});
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidSources", error.what()});
    }
}

inline Result<std::vector<fo4::hkx::HkxSkeletonEdit>> parseSkeletonEdits(const nlohmann::json& edits) {
    std::vector<fo4::hkx::HkxSkeletonEdit> parsed;
    if (auto why = fo4::hkx::parse_skeleton_edits(edits, parsed); !why.empty()) return std::unexpected(Error{"InvalidEdits", why});
    return parsed;
}

inline std::string lowerText(std::string text) {
    std::ranges::transform(text, text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return text;
}

template <typename Row, typename Emit>
inline nlohmann::json limitedRows(const std::vector<Row>& rows, std::size_t limit, Emit emit) {
    auto out = nlohmann::json::array();
    for (std::size_t i = 0; i < rows.size() && i < limit; ++i) out.push_back(emit(rows[i]));
    return out;
}

inline Error invalidMapperEdit(std::size_t index, const std::string& why) {
    return Error{"InvalidMapperEdit", "edit " + std::to_string(index) + ": " + why};
}

inline std::string mapperEditKind(const nlohmann::json& item) {
    const auto found = item.find("kind");
    return found != item.end() && found->is_string() ? found->get<std::string>() : std::string{};
}

inline std::optional<std::int16_t> mapperInt16Field(const nlohmann::json& object, const char* key) {
    const auto found = object.find(key);
    if (found == object.end() || !found->is_number_integer()) return std::nullopt;
    if (found->is_number_unsigned()) {
        const auto value = found->get<std::uint64_t>();
        if (value > 32767) return std::nullopt;
        return static_cast<std::int16_t>(value);
    }
    const auto value = found->get<std::int64_t>();
    if (value < -32768 || value > 32767) return std::nullopt;
    return static_cast<std::int16_t>(value);
}

inline std::string overlayLanes(const nlohmann::json& pose, const char* key, std::size_t count, std::size_t first,
                         fo4::hkx::HkxMapperTransform& transform) {
    const auto found = pose.find(key);
    if (found == pose.end()) return {};
    if (!found->is_array() || found->size() != count) {
        return std::string(key) + " must be a list of " + std::to_string(count) + " numbers";
    }
    for (std::size_t i = 0; i < count; ++i) {
        if (!(*found)[i].is_number()) return std::string(key) + " must hold only numbers";
        const auto value = (*found)[i].get<float>();
        if (!std::isfinite(value)) return std::string(key) + " must hold finite numbers";
        transform.lanes[first + i] = value;
    }
    return {};
}

inline std::string overlayPose(const nlohmann::json& edit, const char* key, bool needsTranslationAndRotation,
                        fo4::hkx::HkxMapperTransform& transform) {
    const auto found = edit.find(key);
    if (found == edit.end() || !found->is_object()) return std::string(key) + " must be an object";
    if (needsTranslationAndRotation && (!found->contains("translation") || !found->contains("rotation"))) {
        return std::string(key) + " needs translation and rotation";
    }
    if (auto why = overlayLanes(*found, "translation", 3, 0, transform); !why.empty()) return why;
    if (auto why = overlayLanes(*found, "rotation", 4, 4, transform); !why.empty()) return why;
    return overlayLanes(*found, "scale", 3, 8, transform);
}

inline Result<fo4::hkx::HkxMapperEdit> parseMapperEdit(std::size_t index, const nlohmann::json& item,
                                                const fo4::hkx::HkxSkeletonMapper& current) {
    using Kind = fo4::hkx::HkxMapperEditKind;
    const auto kindIt = item.find("kind");
    if (kindIt == item.end() || !kindIt->is_string()) return std::unexpected(invalidMapperEdit(index, "kind is missing"));
    const auto kind = kindIt->get<std::string>();

    fo4::hkx::HkxMapperEdit edit;
    const auto needRow = [&]() -> std::optional<std::string> {
        const auto row = item.find("row");
        if (row == item.end() || !row->is_number_integer() || row->get<std::int64_t>() < 0) {
            return "row must be a whole number of zero or more";
        }
        edit.row = static_cast<std::size_t>(row->get<std::int64_t>());
        return std::nullopt;
    };
    const auto needBones = [&](const char* a, const char* b, std::int16_t& outA, std::int16_t& outB)
        -> std::optional<std::string> {
        const auto boneA = mapperInt16Field(item, a);
        const auto boneB = mapperInt16Field(item, b);
        if (!boneA || !boneB) return std::string(a) + " and " + b + " must be whole numbers in the 16 bit range";
        outA = *boneA;
        outB = *boneB;
        return std::nullopt;
    };
    const auto fail = [&](const std::string& why) { return std::unexpected(invalidMapperEdit(index, kind + ": " + why)); };

    if (kind == "set_row_bones" || kind == "insert_row" || kind == "insert_row_with_transform") {
        edit.kind = kind == "set_row_bones" ? Kind::SetRowBones
                    : kind == "insert_row"  ? Kind::InsertRow
                                            : Kind::InsertRowWithTransform;
        if (kind == "insert_row" || kind == "insert_row_with_transform") {
            edit.row = current.rows.size();
            if (item.contains("row")) {
                if (auto why = needRow()) return fail(*why);
            }
            const auto duplicate = item.find("allow_duplicate_pair");
            edit.allow_duplicate_pair = duplicate != item.end() && duplicate->is_boolean() && duplicate->get<bool>();
        } else if (auto why = needRow()) {
            return fail(*why);
        }
        if (auto why = needBones("bone_a", "bone_b", edit.bone_a, edit.bone_b)) return fail(*why);
        if (kind == "insert_row_with_transform") {
            if (auto why = overlayPose(item, "transform", true, edit.transform); !why.empty()) return fail(why);
        }
    } else if (kind == "set_row_transform" || kind == "set_row_pose") {
        edit.kind = kind == "set_row_pose" ? Kind::SetRowPose : Kind::SetRowTransform;
        if (auto why = needRow()) return fail(*why);
        if (const auto pose = item.find("transform");
            kind == "set_row_pose" && pose != item.end() && pose->is_object() && pose->contains("scale")) {
            return fail("set_row_pose keeps the stored scale; use set_row_transform to change it");
        }
        if (kind == "set_row_transform" && edit.row < current.rows.size()) edit.transform = current.rows[edit.row].a_from_b;
        if (auto why = overlayPose(item, "transform", kind == "set_row_pose", edit.transform); !why.empty()) {
            return fail(why);
        }
    } else if (kind == "remove_row" || kind == "recompute_row") {
        edit.kind = kind == "remove_row" ? Kind::RemoveRow : Kind::RecomputeRow;
        if (auto why = needRow()) return fail(*why);
    } else if (kind == "set_chain_bones") {
        edit.kind = Kind::SetChainBones;
        if (auto why = needRow()) return fail(*why);
        if (auto why = needBones("start_bone_a", "start_bone_b", edit.bone_a, edit.bone_b)) return fail(*why);
        if (auto why = needBones("end_bone_a", "end_bone_b", edit.end_bone_a, edit.end_bone_b)) return fail(*why);
    } else if (kind == "set_chain_transforms") {
        edit.kind = Kind::SetChainTransforms;
        if (auto why = needRow()) return fail(*why);
        if (edit.row < current.chains.size()) {
            edit.transform = current.chains[edit.row].start_a_from_b;
            edit.end_transform = current.chains[edit.row].end_a_from_b;
        }
        if (auto why = overlayPose(item, "start_transform", false, edit.transform); !why.empty()) return fail(why);
        if (auto why = overlayPose(item, "end_transform", false, edit.end_transform); !why.empty()) return fail(why);
    } else if (kind == "set_mapping_type") {
        const auto type = item.find("mapping_type");
        if (type == item.end() || !type->is_number_integer()) return fail("mapping_type must be a whole number");
        const auto value = type->get<std::int64_t>();
        edit.kind = Kind::SetMappingType;
        edit.mapping_type = static_cast<std::int32_t>(std::clamp<std::int64_t>(value, -1, 1000));
    } else if (kind == "set_keep_unmapped_local") {
        const auto flag = item.find("value");
        if (flag == item.end() || !flag->is_boolean()) return fail("value must be true or false");
        edit.kind = Kind::SetKeepUnmappedLocal;
        edit.flag = flag->get<bool>();
    } else if (kind == "insert_chain" || kind == "remove_chain" || kind == "build_chains") {
        return fail("chain rows are edited in place only; Radicle never resizes chain rows and has no chain builder");
    } else {
        return fail("unknown edit kind");
    }
    return edit;
}

inline std::string buildMapperRows(const nlohmann::json& item, fo4::hkx::HkxSkeletonMapper& mapper) {
    std::vector<fo4::hkx::HkxMappingPair> pairs;
    if (const auto given = item.find("pairs"); given != item.end()) {
        if (!given->is_array()) return "pairs must be a list of {bone_a, bone_b}";
        for (const auto& pair : *given) {
            const auto boneA = pair.is_object() ? mapperInt16Field(pair, "bone_a") : std::nullopt;
            const auto boneB = pair.is_object() ? mapperInt16Field(pair, "bone_b") : std::nullopt;
            if (!boneA || !boneB) return "each pair needs bone_a and bone_b as whole numbers in the 16 bit range";
            pairs.push_back({*boneA, *boneB});
        }
    } else {
        std::vector<bool> used(mapper.skeleton_b.bone_names.size(), false);
        for (std::size_t a = 0; a < mapper.skeleton_a.bone_names.size(); ++a) {
            if (mapper.skeleton_a.bone_names[a].empty()) continue;
            for (std::size_t b = 0; b < used.size(); ++b) {
                if (used[b] || mapper.skeleton_b.bone_names[b] != mapper.skeleton_a.bone_names[a]) continue;
                used[b] = true;
                pairs.push_back({static_cast<std::int16_t>(a), static_cast<std::int16_t>(b)});
                break;
            }
        }
    }
    if (pairs.empty()) return "no bone pairs: give pairs, or the two skeletons share no bone name";
    std::vector<fo4::hkx::HkxMapperSimpleRow> rows;
    if (auto why = fo4::hkx::build_skeleton_mapping(mapper.skeleton_a, mapper.skeleton_b, pairs, rows); !why.empty()) {
        return why;
    }
    mapper.rows = std::move(rows);
    return {};
}

inline Result<void> applyMapperEdits(const nlohmann::json& edits, fo4::hkx::HkxSkeletonMapper& current) {
    for (std::size_t i = 0; i < edits.size(); ++i) {
        const auto& item = edits[i];
        if (!item.is_object()) return std::unexpected(invalidMapperEdit(i, "an edit must be an object"));
        if (mapperEditKind(item) == "build_rows") {
            if (auto why = buildMapperRows(item, current); !why.empty()) {
                return std::unexpected(Error{"MapperEditRefused", "edit " + std::to_string(i) + " (build_rows): " + why});
            }
            continue;
        }
        auto edit = parseMapperEdit(i, item, current);
        if (!edit) return std::unexpected(edit.error());
        fo4::hkx::HkxSkeletonMapper next;
        const auto report = fo4::hkx::apply_mapper_edit(current, *edit, next);
        if (!report.changed) {
            return std::unexpected(Error{"MapperEditRefused", "edit " + std::to_string(i) + " (" +
                                                                 mapperEditKind(item) + "): " + report.refusal});
        }
        current = std::move(next);
    }
    return {};
}

}

namespace fo4ide::hkx {

using namespace service_detail;

struct HkxService::ClipSnapshot {
    FileStamp skeletonStamp;
    FileStamp animationStamp;
    HkxSkeleton skeleton;
    HkxAnimation animation;
    HkxAnimationBinding binding;
};

}
