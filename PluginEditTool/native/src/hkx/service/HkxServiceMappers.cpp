#include <fo4ide/hkx/HkxService.hpp>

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

#include <fo4/io/sha256.hpp>

#include "HkxServiceInternal.hpp"

namespace fo4ide::hkx {

using namespace service_detail;

namespace {

std::string boneNameAt(const HkxSkeleton& skeleton, std::int16_t bone) {
    if (bone < 0 || static_cast<std::size_t>(bone) >= skeleton.bone_names.size()) return {};
    return skeleton.bone_names[static_cast<std::size_t>(bone)];
}

nlohmann::json mapperPoseJson(const fo4::hkx::HkxMapperTransform& transform) {
    return nlohmann::json{{"translation", transform.translation()},
                          {"rotation", transform.rotation()},
                          {"scale", transform.scale()}};
}

nlohmann::json mapperRowJson(const fo4::hkx::HkxSkeletonMapper& mapper, const fo4::hkx::HkxMapperSimpleRow& row,
                             bool recompute) {
    auto out = nlohmann::json{{"bone_a", row.bone_a},
                              {"bone_b", row.bone_b},
                              {"bone_a_name", boneNameAt(mapper.skeleton_a, row.bone_a)},
                              {"bone_b_name", boneNameAt(mapper.skeleton_b, row.bone_b)},
                              {"transform", mapperPoseJson(row.a_from_b)}};
    if (!recompute) return out;
    const auto delta = fo4::hkx::mapper_row_delta(mapper, row);
    if (!delta.error.empty()) {
        out["recompute_error"] = delta.error;
        return out;
    }
    out["recomputed"] = mapperPoseJson(delta.recomputed);
    out["translation_delta"] = delta.translation_delta;
    out["rotation_delta"] = delta.rotation_delta;
    return out;
}

nlohmann::json mapperJson(const fo4::hkx::HkxSkeletonMapper& mapper, bool recompute, std::size_t limit) {
    return nlohmann::json{
        {"object_index", mapper.object_index},
        {"skeleton_a", {{"name", mapper.skeleton_a.name}, {"bone_count", mapper.skeleton_a.bone_names.size()}}},
        {"skeleton_b", {{"name", mapper.skeleton_b.name}, {"bone_count", mapper.skeleton_b.bone_names.size()}}},
        {"mapping_type", mapper.mapping_type},
        {"keep_unmapped_local", mapper.keep_unmapped_local},
        {"unmapped_bones", mapper.unmapped_bones},
        {"extracted_motion", mapperPoseJson(mapper.extracted_motion)},
        {"rows", limitedRows(mapper.rows, limit, [&](const fo4::hkx::HkxMapperSimpleRow& row) {
             return mapperRowJson(mapper, row, recompute);
         })},
        {"chains", limitedRows(mapper.chains, limit, [&](const fo4::hkx::HkxMapperChainRow& chain) {
             return nlohmann::json{{"start_bone_a", chain.start_bone_a},
                                   {"end_bone_a", chain.end_bone_a},
                                   {"start_bone_b", chain.start_bone_b},
                                   {"end_bone_b", chain.end_bone_b},
                                   {"start_a_from_b", mapperPoseJson(chain.start_a_from_b)},
                                   {"end_a_from_b", mapperPoseJson(chain.end_a_from_b)}};
         })},
        {"row_total", mapper.rows.size()},
        {"chain_total", mapper.chains.size()},
    };
}

}

Result<nlohmann::json> HkxService::mappers(const std::filesystem::path& path, bool recompute, std::size_t limit) const {
    if (auto valid = requireFile(path, "HKX"); !valid) return std::unexpected(valid.error());
    auto bytes = readBytes(path);
    if (!bytes) return std::unexpected(bytes.error());
    HkxPackfile packfile;
    if (auto opened = checkStatus(fo4::hkx::read_packfile(*bytes, packfile), "packfile read"); !opened) {
        return std::unexpected(opened.error());
    }

    std::vector<fo4::hkx::HkxSkeletonMapper> found;
    if (auto status = checkStatus(fo4::hkx::read_skeleton_mappers(packfile, found), "skeleton mapper read"); !status) {
        return std::unexpected(status.error());
    }
    auto rows = nlohmann::json::array();
    for (const auto& mapper : found) rows.push_back(mapperJson(mapper, recompute, limit));
    return nlohmann::json{{"mapper_count", found.size()},
                          {"recompute", recompute},
                          {"source_sha256", fo4::io::sha256_hex(*bytes)},
                          {"mappers", std::move(rows)}};
}

Result<nlohmann::json> HkxService::editMapper(const std::filesystem::path& path,
                                              std::size_t mapper,
                                              const nlohmann::json& edits,
                                              const std::filesystem::path& outPath,
                                              bool overwrite,
                                              std::string_view expectedSource,
                                              std::size_t limit) const {
    if (auto valid = requireFile(path, "HKX"); !valid) return std::unexpected(valid.error());
    if (!edits.is_array() || edits.empty()) {
        return std::unexpected(Error{"InvalidMapperEdit", "edits must be a non-empty list"});
    }
    auto bytes = readBytes(path);
    if (!bytes) return std::unexpected(bytes.error());
    const auto sourceDigest = fo4::io::sha256_hex(*bytes);
    if (!expectedSource.empty() && expectedSource != sourceDigest) {
        return std::unexpected(Error{"MapperSourceChanged", "Not edited: " + path.string() +
                                                               " changed on disk after it was read -- read it again"});
    }
    HkxPackfile packfile;
    if (auto opened = checkStatus(fo4::hkx::read_packfile(*bytes, packfile), "packfile read"); !opened) {
        return std::unexpected(opened.error());
    }
    std::vector<fo4::hkx::HkxSkeletonMapper> edited;
    if (auto status = checkStatus(fo4::hkx::read_skeleton_mappers(packfile, edited), "skeleton mapper read"); !status) {
        return std::unexpected(status.error());
    }
    if (mapper >= edited.size()) {
        return std::unexpected(Error{"InvalidMapper", "file holds " + std::to_string(edited.size()) +
                                                         " mapper(s), so there is no mapper " + std::to_string(mapper)});
    }

    auto current = edited[mapper];
    if (auto applied = applyMapperEdits(edits, current); !applied) return std::unexpected(applied.error());
    edited[mapper] = std::move(current);

    std::vector<std::byte> produced;
    std::string refusal;
    if (const auto status = fo4::hkx::write_skeleton_mappers(*bytes, edited, produced, &refusal);
        status != HkxStatus::Ok) {
        if (refusal.empty()) refusal = kStatusNames[static_cast<std::size_t>(status)];
        return std::unexpected(Error{"MapperWriteRefused", "Not writable: " + refusal});
    }
    HkxPackfile reopened;
    std::vector<fo4::hkx::HkxSkeletonMapper> reread;
    if (auto status = checkStatus(fo4::hkx::read_packfile(produced, reopened), "output packfile read"); !status) {
        return std::unexpected(status.error());
    }
    if (auto status = checkStatus(fo4::hkx::read_skeleton_mappers(reopened, reread), "output mapper read"); !status) {
        return std::unexpected(status.error());
    }

    const bool changed = produced != *bytes;
    bool saved = false;
    if (!outPath.empty()) {
        if (auto allowed = checkSaveTarget(outPath, "A mapper"); !allowed) return std::unexpected(allowed.error());
        std::error_code ec;
        const bool exists = std::filesystem::exists(outPath, ec);
        if (exists && !overwrite) {
            return std::unexpected(Error{"OutputExists", "Not saved: " + outPath.string() +
                                                            " already exists; choose another file or allow overwrite"});
        }
        const bool inPlace = exists && std::filesystem::equivalent(outPath, path, ec);
        if (inPlace) {
            auto again = readBytes(path);
            if (!again) return std::unexpected(again.error());
            if (*again != *bytes) {
                return std::unexpected(Error{"MapperSourceChanged", "Not saved: " + path.string() +
                                                                       " changed on disk while it was edited"});
            }
        }
        if (!inPlace || changed) {
            if (auto published = publishHkxBytes(outPath, produced, overwrite, "MapperWriteFailed"); !published) {
                return std::unexpected(published.error());
            }
            saved = true;
        }
    }

    auto rows = nlohmann::json::array();
    for (const auto& entry : reread) rows.push_back(mapperJson(entry, false, limit));
    return nlohmann::json{{"preview", outPath.empty()},
                          {"saved", saved},
                          {"changed", changed},
                          {"out_path", outPath.string()},
                          {"mapper", mapper},
                          {"edits_applied", edits.size()},
                          {"source_sha256", sourceDigest},
                          {"output_sha256", fo4::io::sha256_hex(produced)},
                          {"mapper_count", reread.size()},
                          {"mappers", std::move(rows)}};
}

}
