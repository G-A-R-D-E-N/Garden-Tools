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

#include <fo4/io/atomic_write.hpp>
#include <fo4/hkx/animation_index.hpp>
#include <fo4/hkx/gltf_animation_save.hpp>
#include <fo4/io/path_text.hpp>
#include <fo4/io/sha256.hpp>

#include "HkxServiceInternal.hpp"

namespace fo4ide::hkx {

using namespace service_detail;

namespace {

constexpr std::size_t kAnimationFacetCap = 400;

nlohmann::json animationProviderJson(const fo4::hkx::AnimationProvider& provider) {
    return nlohmann::json{{"label", provider.label},
                          {"origin", provider.archive ? "archive" : "loose"},
                          {"source", fo4::io::utf8(provider.source)},
                          {"file", provider.archive ? std::string() : fo4::io::utf8(provider.file)}};
}

nlohmann::json optionalProviderJson(const std::optional<fo4::hkx::AnimationProvider>& provider) {
    return provider ? animationProviderJson(*provider) : nlohmann::json(nullptr);
}

nlohmann::json optionalTextJson(const std::optional<std::string>& text) {
    return text ? nlohmann::json(*text) : nlohmann::json(nullptr);
}

nlohmann::json textArrayJson(const std::vector<std::string>& values) {
    auto out = nlohmann::json::array();
    for (const auto& value : values) out.push_back(value);
    return out;
}

nlohmann::json animationEntryJson(const fo4::hkx::AnimationIndexEntry& entry) {
    auto shadowed = nlohmann::json::array();
    for (const auto& provider : entry.shadowed) shadowed.push_back(animationProviderJson(provider));
    return nlohmann::json{{"path", entry.path},
                          {"kind", std::string(fo4::hkx::animation_kind_name(entry.kind))},
                          {"project", entry.project},
                          {"race", entry.race},
                          {"character", entry.character},
                          {"folder", entry.folder},
                          {"size", entry.size},
                          {"provider", animationProviderJson(entry.winner)},
                          {"shadowed", std::move(shadowed)}};
}

nlohmann::json animationFacetJson(const std::vector<std::string>& values) {
    auto shown = nlohmann::json::array();
    for (std::size_t i = 0; i < values.size() && i < kAnimationFacetCap; ++i) shown.push_back(values[i]);
    const std::size_t hidden = values.size() > kAnimationFacetCap ? values.size() - kAnimationFacetCap : 0;
    return nlohmann::json{{"values", std::move(shown)}, {"hidden", hidden}};
}

nlohmann::json animationActorJson(const fo4::hkx::AnimationActorAssets& actor) {
    return nlohmann::json{{"actor_root", actor.actor_root},
                          {"skeleton", optionalTextJson(actor.skeleton)},
                          {"skeleton_provider", optionalProviderJson(actor.skeleton_provider)},
                          {"skeleton_candidates", textArrayJson(actor.skeleton_candidates)},
                          {"skeleton_nif", optionalTextJson(actor.skeleton_nif)},
                          {"skeleton_nif_provider", optionalProviderJson(actor.skeleton_nif_provider)},
                          {"body", optionalTextJson(actor.body)},
                          {"body_provider", optionalProviderJson(actor.body_provider)},
                          {"body_candidates", textArrayJson(actor.body_candidates)},
                          {"body_candidate_total", actor.body_candidate_total},
                          {"notes", textArrayJson(actor.notes)}};
}

using fo4::hkx::HkxGltfSaveStatus;

bool sameFile(const std::filesystem::path& left, const std::filesystem::path& right) {
    std::error_code ec;
    if (std::filesystem::exists(right, ec) && std::filesystem::equivalent(left, right, ec)) return true;
    const auto a = std::filesystem::weakly_canonical(left, ec);
    const auto b = std::filesystem::weakly_canonical(right, ec);
    return !a.empty() && a == b;
}

fo4::hkx::HkxGltfUriLoader loadBesideGltf(const std::filesystem::path& gltfPath) {
    std::error_code ec;
    const auto folder = std::filesystem::weakly_canonical(gltfPath.parent_path(), ec);
    return [folder, ec](std::string_view uri) {
        if (ec || folder.empty()) throw std::runtime_error("the glTF folder could not be resolved");
        std::error_code inner;
        const std::filesystem::path named(std::u8string(reinterpret_cast<const char8_t*>(uri.data()), uri.size()));
        const auto target = std::filesystem::weakly_canonical(folder / named, inner);
        const auto relative = target.lexically_relative(folder);
        if (inner || relative.empty() || *relative.begin() == "..") {
            throw std::runtime_error("glTF buffer '" + std::string(uri) + "' is outside the folder of the glTF");
        }
        auto bytes = readBytes(target);
        if (!bytes) throw std::runtime_error(bytes.error().message);
        return std::move(*bytes);
    };
}

const char* saveHint(HkxGltfSaveStatus status) {
    switch (status) {
        case HkxGltfSaveStatus::BadImport: return " Re-export the glTF against this skeleton.";
        case HkxGltfSaveStatus::BadTemplate: return " Pick a template .hkx that holds one animation and its binding.";
        case HkxGltfSaveStatus::TemplateNoClip: return " Pick a template with exactly one animation clip.";
        case HkxGltfSaveStatus::TemplateNoBinding: return " Pick a template with one animation binding that names its clip.";
        case HkxGltfSaveStatus::TemplateFloatTracks: return " Pick a template with transform tracks only.";
        case HkxGltfSaveStatus::TemplateTrackMap: return " Pick a template whose binding maps each track to one bone of the skeleton.";
        case HkxGltfSaveStatus::UnmappedBone: return " Pick a template whose binding drives every bone the glTF animates, or remove that animation from the glTF.";
        case HkxGltfSaveStatus::AnnotationsReplaced: return " Set replace_annotations to true to replace the template's notes, or pick a template without any.";
        case HkxGltfSaveStatus::MotionReplaced: return " Set replace_motion to true to replace the template's root motion, or pick a template without any.";
        case HkxGltfSaveStatus::UnsupportedMotion: return " Pick a template whose root-motion frame is a Z-up default frame, or keep the glTF's root still.";
        case HkxGltfSaveStatus::SharedData: return " Pick a template whose clip is not shared with another object.";
        case HkxGltfSaveStatus::OverBudget: return " The saved clip would not match the glTF within the limits, so it was not written; check for a very large movement range or a curve the clip format cannot hold, and simplify or split the glTF animation.";
        case HkxGltfSaveStatus::SkeletonMismatch: return " Pick a template made for this skeleton, or load the skeleton the template names.";
        case HkxGltfSaveStatus::Ok:
        case HkxGltfSaveStatus::WriteFailed:
        case HkxGltfSaveStatus::ReadBack: break;
    }
    return "";
}

nlohmann::json gltfSaveReportJson(const fo4::hkx::HkxGltfSaveReport& report) {
    return {
        {"tracks", report.tracks},
        {"frames", report.frames},
        {"frame_rate", report.frame_rate},
        {"duration", report.duration},
        {"animated", report.animated},
        {"reference_tracks", report.reference_tracks},
        {"untracked_bones", report.untracked_bones},
        {"unmapped_joints", report.unmapped_joints},
        {"rest_mismatch", report.rest_mismatch},
        {"weight_channels", report.weight_channels},
        {"non_bone_channels", report.non_bone_channels},
        {"annotations_replaced", report.annotations_replaced},
        {"annotations_written", report.annotations_written},
        {"motion_replaced", report.motion_replaced},
        {"motion_samples", report.motion_samples},
        {"binding_linked", report.binding_linked},
        {"binding_skeleton_name", report.binding_skeleton_name},
        {"skeleton_match", report.skeleton_match},
        {"sampling_error", {{"position", report.sampling_position}, {"rotation", report.sampling_rotation}, {"scale", report.sampling_scale}}},
        {"readback_error", {{"position", report.readback_position}, {"rotation", report.readback_rotation}, {"scale", report.readback_scale}}},
    };
}

bool fileHoldsBytes(const std::filesystem::path& file, const std::vector<std::byte>& expected) {
    std::ifstream stream(file, std::ios::binary | std::ios::ate);
    if (!stream || static_cast<std::uint64_t>(stream.tellg()) != expected.size()) return false;
    stream.seekg(0, std::ios::beg);
    std::vector<std::byte> actual(expected.size());
    if (!actual.empty()) stream.read(reinterpret_cast<char*>(actual.data()), static_cast<std::streamsize>(actual.size()));
    return stream && actual == expected;
}

}

struct HkxService::IndexSnapshot {
    std::string key;
    fo4::hkx::AnimationSources sources;
    fo4::hkx::AnimationIndex index;
};

Result<std::shared_ptr<const HkxService::IndexSnapshot>> HkxService::indexSnapshot(const AnimationIndexQuery& request) const {
    const auto key = fo4::io::utf8(request.dataFolder) + "|" + fo4::io::utf8(request.mo2Folder) + "|" + request.profile;
    {
        std::lock_guard lock(indexMutex_);
        if (!request.refresh && indexCache_ && indexCache_->key == key) return indexCache_;
    }
    auto built = std::make_shared<IndexSnapshot>();
    built->key = key;
    try {
        fo4::hkx::AnimationSourceRequest sourceRequest;
        sourceRequest.data_dir = request.dataFolder;
        sourceRequest.mo2_instance = request.mo2Folder;
        sourceRequest.profile = request.profile;
        built->sources = fo4::hkx::open_animation_sources(sourceRequest);
        built->index = fo4::hkx::build_animation_index(built->sources.resolver);
    } catch (const fo4::hkx::AnimationSourceError& error) {
        return std::unexpected(Error{"InvalidSources", error.what()});
    } catch (const std::exception& error) {
        return std::unexpected(Error{"AnimationIndex", error.what()});
    }
    std::shared_ptr<const IndexSnapshot> snapshot = built;
    std::lock_guard lock(indexMutex_);
    indexCache_ = snapshot;
    return snapshot;
}

Result<nlohmann::json> HkxService::extractAnimationAsset(const AnimationIndexQuery& sources, std::string_view path) const {
    auto shared = indexSnapshot(sources);
    if (!shared) return std::unexpected(shared.error());
    const auto snapshot = std::move(*shared);

    std::optional<fo4::hkx::AnimationAssetBytes> asset;
    try {
        asset = fo4::hkx::read_animation_asset(snapshot->sources.resolver, path);
    } catch (const fo4::archive::AssetPathError& error) {
        return std::unexpected(Error{"InvalidAssetPath", error.what()});
    } catch (const std::exception& error) {
        return std::unexpected(Error{"ExtractFailed", error.what()});
    }
    if (!asset) return std::unexpected(Error{"AssetNotFound", "no source holds " + std::string(path)});

    std::filesystem::path file = asset->loose_path;
    const bool extracted = asset->provider.archive;
    if (extracted) {
        try {
            const auto folder = std::filesystem::temp_directory_path() / "FO4RE_Hkx";
            std::error_code ec;
            if (std::filesystem::is_symlink(std::filesystem::symlink_status(folder, ec))) {
                return std::unexpected(Error{"ExtractFailed", "refusing to write through the symlink " + fo4::io::utf8(folder)});
            }
            std::filesystem::create_directories(folder);
            file = folder / (fo4::io::sha256_hex(asset->bytes).substr(0, 24) +
                             std::filesystem::path(asset->path).extension().string());
            const auto status = std::filesystem::symlink_status(file, ec);
            if (std::filesystem::is_symlink(status)) {
                return std::unexpected(Error{"ExtractFailed", "refusing to write through the symlink " + fo4::io::utf8(file)});
            }
            if (!std::filesystem::is_regular_file(status) || !fileHoldsBytes(file, asset->bytes)) {
                auto staged = fo4::io::StagedFile::create(file);
                staged.write(asset->bytes);
                staged.finish();
                staged.verify(asset->bytes.size());
                std::move(staged).commit();
            }
        } catch (const std::exception& error) {
            return std::unexpected(Error{"ExtractFailed", error.what()});
        }
    }
    return nlohmann::json{{"path", fo4::io::utf8(file)},
                          {"extracted", extracted},
                          {"asset", asset->path},
                          {"provider", animationProviderJson(asset->provider)},
                          {"size", asset->size}};
}

Result<nlohmann::json> HkxService::animationIndex(const AnimationIndexQuery& request) const {
    std::optional<fo4::hkx::AnimationKind> kind;
    if (!request.kind.empty()) {
        kind = fo4::hkx::animation_kind_from_name(request.kind);
        if (!kind) {
            return std::unexpected(Error{"InvalidKind", "kind must be animation, behaviour, project, character, skeleton or other: " + request.kind});
        }
    }

    auto shared = indexSnapshot(request);
    if (!shared) return std::unexpected(shared.error());
    const auto snapshot = std::move(*shared);

    const auto& index = snapshot->index;
    fo4::hkx::AnimationIndexFilter filter;
    filter.kind = kind;
    filter.project = request.project;
    filter.race = request.race;
    filter.character = request.character;
    filter.query = request.query;
    const auto matched = fo4::hkx::filter_animation_index(index, filter);
    const std::size_t offset = std::min(request.offset, matched.size());
    const std::size_t end = request.limit >= matched.size() - offset ? matched.size() : offset + request.limit;

    auto entries = nlohmann::json::array();
    for (std::size_t i = offset; i < end; ++i) entries.push_back(animationEntryJson(index.entries[matched[i]]));

    std::array<std::size_t, 6> kindCounts{};
    for (const auto& entry : index.entries) ++kindCounts[static_cast<std::size_t>(entry.kind)];
    nlohmann::json counts = nlohmann::json::object();
    for (const auto named : {fo4::hkx::AnimationKind::animation, fo4::hkx::AnimationKind::behaviour,
                             fo4::hkx::AnimationKind::project, fo4::hkx::AnimationKind::character,
                             fo4::hkx::AnimationKind::skeleton, fo4::hkx::AnimationKind::other}) {
        counts[std::string(fo4::hkx::animation_kind_name(named))] = kindCounts[static_cast<std::size_t>(named)];
    }

    auto sources = nlohmann::json::array();
    for (const auto& provider : fo4::hkx::animation_index_sources(snapshot->sources.resolver)) {
        sources.push_back(animationProviderJson(provider));
    }
    auto notes = textArrayJson(snapshot->sources.notes);
    for (const auto& note : index.notes) notes.push_back(note);

    const auto facets = fo4::hkx::animation_index_facets(index);
    nlohmann::json out{{"manager", snapshot->sources.manager},
                       {"profile", snapshot->sources.profile},
                       {"data_folder", fo4::io::utf8(snapshot->sources.data_dir)},
                       {"sources", std::move(sources)},
                       {"notes", std::move(notes)},
                       {"total", index.entries.size()},
                       {"counts", std::move(counts)},
                       {"matched", matched.size()},
                       {"offset", offset},
                       {"limit", request.limit},
                       {"truncated", end < matched.size()},
                       {"entries", std::move(entries)},
                       {"facets", {{"projects", animationFacetJson(facets.projects)},
                                   {"races", animationFacetJson(facets.races)},
                                   {"characters", animationFacetJson(facets.characters)}}}};
    if (!request.resolvePath.empty()) {
        out["actor"] = animationActorJson(fo4::hkx::resolve_animation_actor(index, request.resolvePath));
    }
    return out;
}

Result<nlohmann::json> HkxService::saveGltfAnimation(const GltfSaveRequest& request) const {
    if (auto valid = requireFile(request.templatePath, "Template HKX"); !valid) return std::unexpected(valid.error());
    if (auto valid = requireFile(request.skeletonPath, "Skeleton HKX"); !valid) return std::unexpected(valid.error());
    if (auto valid = requireFile(request.gltfPath, "glTF"); !valid) return std::unexpected(valid.error());
    if (request.outputPath.empty()) return std::unexpected(Error{"InvalidPath", "Output HKX path is empty"});
    if (auto allowed = checkSaveTarget(request.outputPath, "A glTF animation"); !allowed) return std::unexpected(allowed.error());
    for (const auto* input : {&request.templatePath, &request.skeletonPath, &request.gltfPath}) {
        if (sameFile(*input, request.outputPath)) {
            return std::unexpected(Error{"HkxGltfRefused", "Refused: the output path is an input file (" + input->string() +
                                                                 "); choose a new path so the template is never overwritten"});
        }
    }
    std::error_code ec;
    const bool exists = std::filesystem::exists(std::filesystem::symlink_status(request.outputPath, ec));
    if (exists && !request.overwrite) {
        return std::unexpected(Error{"OutputExists", "Refusing to replace an existing file without overwrite: " +
                                                         request.outputPath.string()});
    }

    auto templateBytes = readBytes(request.templatePath);
    if (!templateBytes) return std::unexpected(templateBytes.error());
    auto gltfBytes = readBytes(request.gltfPath);
    if (!gltfBytes) return std::unexpected(gltfBytes.error());
    auto skeletonData = loadSkeleton(request.skeletonPath);
    if (!skeletonData) return std::unexpected(skeletonData.error());

    fo4::hkx::HkxGltfOptions options;
    if (!request.animation.empty()) options.animation = request.animation;
    if (!request.skin.empty()) options.skin = request.skin;
    options.load_uri = loadBesideGltf(request.gltfPath);
    fo4::hkx::HkxGltfImport imported;
    if (const auto status = fo4::hkx::import_gltf_animation(*gltfBytes, *skeletonData, options, imported);
        status != fo4::hkx::HkxGltfStatus::Ok) {
        return std::unexpected(Error{"HkxGltfImport", std::string(fo4::hkx::hkx_gltf_status_name(status)) + ": " +
                                                          imported.message});
    }

    fo4::hkx::HkxGltfSaveOptions saveOptions;
    saveOptions.replace_annotations = request.replaceAnnotations;
    saveOptions.replace_motion = request.replaceMotion;
    fo4::hkx::HkxGltfSave saved;
    if (const auto status = fo4::hkx::save_gltf_animation(*templateBytes, *skeletonData, imported, saveOptions, saved);
        status != HkxGltfSaveStatus::Ok) {
        return std::unexpected(Error{"HkxGltfSave", std::string(fo4::hkx::hkx_gltf_save_status_name(status)) + ": " +
                                                        saved.report.message + saveHint(status) +
                                                        " Nothing was written."});
    }

    if (auto published = publishHkxBytes(request.outputPath, saved.bytes, request.overwrite, "HkxGltfWrite"); !published) {
        return std::unexpected(published.error());
    }
    return nlohmann::json{{"saved", true},
                          {"output", request.outputPath.string()},
                          {"overwrote", exists},
                          {"bytes", saved.bytes.size()},
                          {"report", gltfSaveReportJson(saved.report)}};
}

}
