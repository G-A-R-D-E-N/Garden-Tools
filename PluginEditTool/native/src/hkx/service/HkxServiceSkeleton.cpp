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

#include <fo4/core/hash.hpp>
#include <fo4/io/atomic_write.hpp>
#include <fo4/hkx/skeleton_write.hpp>
#include <fo4ide/core/ProtectedWriteName.hpp>

#include "HkxServiceInternal.hpp"

namespace fo4ide::hkx {

using namespace service_detail;

namespace {

nlohmann::json documentJson(const fo4::hkx::HkxSkeletonDocument& document) {
    auto bones = nlohmann::json::array();
    for (const auto& bone : document.bones) {
        auto children = nlohmann::json::array();
        for (const std::size_t child : bone.children) children.push_back(child);
        bones.push_back({{"index", bone.index},
                         {"name", bone.name},
                         {"parent", bone.parent},
                         {"depth", bone.depth},
                         {"children", std::move(children)},
                         {"opposite", bone.opposite}});
    }
    auto roots = nlohmann::json::array();
    for (const auto& root : document.roots) roots.push_back(root);
    auto diagnostics = nlohmann::json::array();
    for (const auto& line : document.diagnostics) diagnostics.push_back(line);
    return nlohmann::json{
        {"name", document.name},
        {"bone_count", document.bones.size()},
        {"has_reference_pose", document.has_reference_pose},
        {"roots", std::move(roots)},
        {"bones", std::move(bones)},
        {"diagnostics", std::move(diagnostics)},
    };
}

Result<HkxSkeleton> skeletonFromBytes(const std::vector<std::byte>& bytes) {
    HkxPackfile packfile;
    if (auto status = checkStatus(fo4::hkx::read_packfile(bytes, packfile), "packfile read"); !status) {
        return std::unexpected(status.error());
    }
    HkxSkeleton skeletonData;
    if (auto status = checkStatus(fo4::hkx::read_skeleton(packfile, skeletonData), "skeleton read"); !status) {
        return std::unexpected(status.error());
    }
    return skeletonData;
}

std::string sourceHash(const std::vector<std::byte>& bytes) {
    std::ostringstream text;
    text << std::hex << std::setfill('0') << std::setw(16) << fo4::fnv1a64_bytes(bytes);
    return text.str();
}

void addPoseDetails(nlohmann::json& reply, const HkxSkeleton& skeletonData) {
    auto& bones = reply["bones"];
    const auto count = skeletonData.bone_names.size();
    if (!bones.is_array() || bones.size() != count || skeletonData.reference_pose.size() != count ||
        skeletonData.lock_translation.size() != count) {
        return;
    }
    for (std::size_t i = 0; i < count; ++i) {
        bones[i]["lock"] = static_cast<bool>(skeletonData.lock_translation[i]);
        bones[i]["translation"] = skeletonData.reference_pose[i].translation;
        bones[i]["rotation"] = skeletonData.reference_pose[i].rotation;
        bones[i]["scale"] = skeletonData.reference_pose[i].scale;
    }
}

}

Result<nlohmann::json> HkxService::skeletonDocument(const std::filesystem::path& skeletonPath) const {
    if (auto valid = requireFile(skeletonPath, "Skeleton"); !valid) return std::unexpected(valid.error());
    auto bytes = readBytes(skeletonPath);
    if (!bytes) return std::unexpected(bytes.error());
    auto skeletonData = skeletonFromBytes(*bytes);
    if (!skeletonData) return std::unexpected(skeletonData.error());
    auto reply = documentJson(fo4::hkx::skeleton_document(*skeletonData));
    addPoseDetails(reply, *skeletonData);
    reply["source_hash"] = sourceHash(*bytes);
    return reply;
}

Result<nlohmann::json> HkxService::editSkeleton(const std::filesystem::path& skeletonPath,
                                               std::string_view kind,
                                               std::size_t bone,
                                               std::string_view name,
                                               std::int32_t parent) const {
    if (auto valid = requireFile(skeletonPath, "Skeleton"); !valid) return std::unexpected(valid.error());
    auto skeletonData = loadSkeleton(skeletonPath);
    if (!skeletonData) return std::unexpected(skeletonData.error());

    if (parent < -1 || parent > std::numeric_limits<std::int16_t>::max() ||
        (parent >= 0 && static_cast<std::size_t>(parent) >= skeletonData->bone_names.size())) {
        return std::unexpected(Error{"InvalidParent", "parent must be -1 or a valid bone index"});
    }
    fo4::hkx::HkxSkeletonEdit edit;
    edit.bone = bone;
    edit.name = std::string(name);
    edit.parent = static_cast<std::int16_t>(parent);
    if (kind == "rename") {
        edit.kind = fo4::hkx::HkxSkeletonEditKind::Rename;
    } else if (kind == "reparent") {
        edit.kind = fo4::hkx::HkxSkeletonEditKind::Reparent;
    } else if (kind == "remove") {
        edit.kind = fo4::hkx::HkxSkeletonEditKind::Remove;
    } else {
        return std::unexpected(Error{"InvalidKind", "kind must be rename, reparent or remove"});
    }
    fo4::hkx::HkxSkeleton edited;
    const auto report = fo4::hkx::apply_skeleton_edit(*skeletonData, edit, edited);
    if (!report.changed) return std::unexpected(Error{"Refused", report.refusal});
    auto reply = documentJson(fo4::hkx::skeleton_document(edited));
    reply["changed"] = true;
    return reply;
}

Result<void> checkSaveTarget(const std::filesystem::path& target, std::string_view what) {
    if (lowerText(target.extension().string()) != ".hkx") {
        return std::unexpected(Error{"InvalidPath", std::string(what) + " is saved to a .hkx file"});
    }
    if (const auto why = core::protectedWriteName(target.filename().string())) {
        return std::unexpected(Error{"ProtectedFile", target.filename().string() + " " + *why});
    }
    std::error_code ec;
    const auto folder = target.has_parent_path() ? target.parent_path() : std::filesystem::path(".");
    if (!std::filesystem::is_directory(folder, ec)) {
        return std::unexpected(Error{"OutputFolderMissing", "Not saved: folder does not exist: " + folder.string()});
    }
    if (std::filesystem::exists(target, ec) && !std::filesystem::is_regular_file(target, ec)) {
        return std::unexpected(Error{"InvalidPath", "The destination is not a file: " + target.string()});
    }
    return {};
}

namespace {

Result<void> checkSkeletonDestination(const std::filesystem::path& source, const std::filesystem::path& target,
                                      bool overwrite) {
    if (auto allowed = checkSaveTarget(target, "A skeleton"); !allowed) return allowed;
    std::error_code ec;
    if (!overwrite && std::filesystem::exists(target, ec) && !std::filesystem::equivalent(source, target, ec)) {
        return std::unexpected(Error{"DestinationExists",
                                     "A different file already exists at " + target.string() + "; choose a new file name"});
    }
    return {};
}

}

Result<void> publishHkxBytes(const std::filesystem::path& target, const std::vector<std::byte>& bytes,
                             bool overwrite, std::string_view failure) {
    try {
        auto staged = fo4::io::StagedFile::create(target);
        staged.write(bytes);
        staged.finish();
        staged.verify(bytes.size());
        if (overwrite) {
            std::move(staged).commit();
        } else if (!std::move(staged).commit_if_absent()) {
            return std::unexpected(Error{"OutputExists", "Not saved: " + target.string() + " already exists"});
        }
        return {};
    } catch (const std::exception& error) {
        return std::unexpected(Error{std::string(failure), std::string("Not saved: ") + error.what()});
    }
}

namespace {

std::string writeRefusal(HkxStatus status,const fo4::hkx::HkxSkeletonWrite& written) {
    if (!written.refusal.empty()) return written.refusal;
    return "the skeleton writer failed: " + std::string(kStatusNames[static_cast<std::size_t>(status)]);
}

}

Result<nlohmann::json> HkxService::previewSkeleton(const std::filesystem::path& skeletonPath,
                                                   const nlohmann::json& edits) const {
    if (auto valid = requireFile(skeletonPath, "Skeleton"); !valid) return std::unexpected(valid.error());
    auto parsed = parseSkeletonEdits(edits);
    if (!parsed) return std::unexpected(parsed.error());
    auto bytes = readBytes(skeletonPath);
    if (!bytes) return std::unexpected(bytes.error());
    auto skeletonData = skeletonFromBytes(*bytes);
    if (!skeletonData) return std::unexpected(skeletonData.error());

    fo4::hkx::HkxSkeleton edited;
    const auto report = fo4::hkx::apply_skeleton_edits(*skeletonData, *parsed, edited);
    if (!report.refusal.empty()) return std::unexpected(Error{"Refused", report.refusal});
    auto reply = documentJson(fo4::hkx::skeleton_document(edited));
    addPoseDetails(reply, edited);
    reply["source_hash"] = sourceHash(*bytes);
    reply["edit_count"] = parsed->size();
    reply["changed"] = report.changed;

    fo4::hkx::HkxSkeletonWrite written;
    const auto status = fo4::hkx::write_skeleton(*bytes, *parsed, written);
    const bool saveable = status == HkxStatus::Ok && written.changed;
    reply["saveable"] = saveable;
    if (status != HkxStatus::Ok) {
        reply["save_refusal"] = writeRefusal(status, written);
    } else if (!written.changed) {
        reply["save_refusal"] = "the edits change nothing";
    } else {
        reply["save_refusal"] = nullptr;
    }
    return reply;
}

Result<nlohmann::json> HkxService::saveSkeleton(const std::filesystem::path& skeletonPath,
                                                const nlohmann::json& edits,
                                                const std::filesystem::path& outputPath,
                                                std::string_view expectedHash,
                                                bool overwrite) const {
    if (auto valid = requireFile(skeletonPath, "Skeleton"); !valid) return std::unexpected(valid.error());
    auto parsed = parseSkeletonEdits(edits);
    if (!parsed) return std::unexpected(parsed.error());
    if (parsed->empty()) return std::unexpected(Error{"NothingToSave", "There are no edits to save"});
    const auto& target = outputPath.empty() ? skeletonPath : outputPath;
    if (auto allowed = checkSkeletonDestination(skeletonPath, target, overwrite); !allowed) {
        return std::unexpected(allowed.error());
    }

    auto bytes = readBytes(skeletonPath);
    if (!bytes) return std::unexpected(bytes.error());
    const auto hash = sourceHash(*bytes);
    if (!expectedHash.empty() && expectedHash != hash) {
        return std::unexpected(Error{"SourceChanged", "The skeleton file changed on disk since it was opened; reopen it before saving"});
    }

    fo4::hkx::HkxSkeletonWrite written;
    const auto status = fo4::hkx::write_skeleton(*bytes, *parsed, written);
    if (status != HkxStatus::Ok) return std::unexpected(Error{"Refused", writeRefusal(status, written)});
    if (!written.changed) {
        return nlohmann::json{{"saved", false}, {"changed", false}, {"path", target.string()}, {"source_hash", hash}};
    }

    std::error_code equivalence;
    const bool inPlace = std::filesystem::equivalent(skeletonPath, target, equivalence);
    if (inPlace) {
        auto again = readBytes(skeletonPath);
        if (!again || sourceHash(*again) != hash) {
            return std::unexpected(Error{"SourceChanged", "The skeleton file changed on disk while it was being saved"});
        }
    }
    if (auto published = publishHkxBytes(target, written.bytes, inPlace || overwrite, "WriteFailed"); !published) {
        return std::unexpected(published.error());
    }

    auto reopened = readBytes(target);
    if (!reopened) return std::unexpected(Error{"VerifyFailed", "The saved file could not be read back: " + reopened.error().message});
    if (*reopened != written.bytes) {
        return std::unexpected(Error{"VerifyFailed", "The saved file does not match what was written: " + target.string()});
    }
    auto skeletonData = skeletonFromBytes(*reopened);
    if (!skeletonData) {
        return std::unexpected(Error{"VerifyFailed", "The saved file does not read back: " + skeletonData.error().message});
    }
    auto reply = documentJson(fo4::hkx::skeleton_document(*skeletonData));
    addPoseDetails(reply, *skeletonData);
    reply["saved"] = true;
    reply["changed"] = true;
    reply["path"] = target.string();
    reply["source_hash"] = sourceHash(*reopened);
    return reply;
}

Result<nlohmann::json> HkxService::writeSkeleton(const std::filesystem::path& skeletonPath,
                                                 const nlohmann::json& edits,
                                                 const std::filesystem::path& outPath,
                                                 bool overwrite,
                                                 std::string_view expectedHash) const {
    if (outPath.empty()) {
        auto reply = previewSkeleton(skeletonPath, edits);
        if (!reply) return reply;
        (*reply)["preview"] = true;
        (*reply)["saved"] = false;
        return reply;
    }
    if (auto allowed = checkSaveTarget(outPath, "A skeleton"); !allowed) return std::unexpected(allowed.error());
    std::error_code ec;
    if (std::filesystem::exists(outPath, ec) && !overwrite) {
        return std::unexpected(Error{"OutputExists", "Not saved: " + outPath.string() +
                                                        " already exists; choose another file or allow overwrite"});
    }
    auto saved = saveSkeleton(skeletonPath, edits, outPath, expectedHash, overwrite);
    if (saved) (*saved)["preview"] = false;
    return saved;
}

}
