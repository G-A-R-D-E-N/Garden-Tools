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

#include <fo4/hkx/object_view.hpp>
#include <fo4/hkx/pose.hpp>
#include <fo4/hkx/summary.hpp>

#include "service/HkxServiceInternal.hpp"

namespace fo4ide::hkx {

using namespace service_detail;

namespace {

using fo4::hkx::HkxQsTransform;

Result<void> checkAnimationRead(HkxStatus status, const HkxAnimation& animation) {
    auto checked = checkStatus(status, "animation read");
    if (checked || status != HkxStatus::UnsupportedLayout) return checked;
    std::string detail = animation.refusal.class_name;
    if (!animation.refusal.feature.empty()) detail += ": " + animation.refusal.feature;
    if (detail.empty()) return checked;
    return std::unexpected(Error{checked.error().type, checked.error().message + " (" + detail + ")"});
}

}

Result<std::vector<std::byte>> readHkxBytes(const std::filesystem::path& path) {
    std::ifstream stream(path, std::ios::binary | std::ios::ate);
    if (!stream) return std::unexpected(Error{"FileNotFound", "Could not open " + path.string()});
    const auto size = static_cast<std::size_t>(stream.tellg());
    std::vector<std::byte> bytes(size);
    stream.seekg(0);
    stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(size));
    if (!stream) return std::unexpected(Error{"ReadFailed", "Could not read " + path.string()});
    return bytes;
}

namespace {

Result<void> readClip(const std::filesystem::path& path, HkxAnimation& animation, HkxAnimationBinding& binding) {
    HkxPackfile packfile;
    if (auto opened = openPackfile(path, packfile); !opened) return opened;
    if (auto status = checkAnimationRead(fo4::hkx::read_animation(packfile, animation), animation); !status) {
        return status;
    }
    if (!std::isfinite(animation.duration)) return std::unexpected(Error{"NonFiniteValue", "Animation duration is not finite"});
    return checkStatus(fo4::hkx::read_binding(packfile, binding), "binding read");
}

nlohmann::json boneJson(const std::string& name, std::int16_t parent, const HkxQsTransform& transform) {
    return {
        {"name", name},
        {"parent", parent},
        {"translation", transform.translation},
        {"rotation", transform.rotation},
        {"scale", transform.scale},
    };
}

template <typename Components>
bool allFinite(const Components& components) {
    return std::ranges::all_of(components, [](float value) { return std::isfinite(value); });
}

Result<void> requireFiniteBone(const std::string& bone, const HkxQsTransform& transform) {
    if (allFinite(transform.translation) && allFinite(transform.rotation) && allFinite(transform.scale)) return {};
    return std::unexpected(Error{"NonFiniteValue", "Bone '" + bone + "' has a translation, rotation or scale that is not finite"});
}

Result<nlohmann::json> boneArray(const HkxSkeleton& skeletonData, const std::vector<HkxQsTransform>& pose) {
    auto bones = nlohmann::json::array();
    for (std::size_t i = 0; i < pose.size(); ++i) {
        if (auto finite = requireFiniteBone(skeletonData.bone_names[i], pose[i]); !finite) return std::unexpected(finite.error());
        bones.push_back(boneJson(skeletonData.bone_names[i], skeletonData.parent_indices[i], pose[i]));
    }
    return bones;
}

Result<nlohmann::json> skeletonJson(const HkxSkeleton& skeletonData) {
    auto bones = boneArray(skeletonData, skeletonData.reference_pose);
    if (!bones) return std::unexpected(bones.error());
    for (std::size_t i = 0; i < skeletonData.bone_names.size() && i < skeletonData.lock_translation.size(); ++i) {
        (*bones)[i]["lock"] = skeletonData.lock_translation[i];
    }
    auto slots = nlohmann::json::array();
    for (const auto& slot : skeletonData.float_slots) slots.push_back({{"name", slot.name}, {"named", slot.named}});
    auto frames = nlohmann::json::array();
    for (const auto& frame : skeletonData.local_frames) {
        frames.push_back({{"bone", frame.bone_index}, {"has_frame", frame.has_frame}});
    }
    auto partitions = nlohmann::json::array();
    for (const auto& partition : skeletonData.partitions) {
        partitions.push_back({{"name", partition.name},
                              {"named", partition.named},
                              {"start_bone", partition.start_bone},
                              {"num_bones", partition.num_bones}});
    }
    return nlohmann::json{{"name", skeletonData.name},
                          {"bones", *bones},
                          {"reference_floats", skeletonData.reference_floats},
                          {"float_slots", slots},
                          {"local_frames", frames},
                          {"partitions", partitions}};
}

Result<nlohmann::json> poseJson(const HkxSkeleton& skeletonData, const HkxAnimation& animation,
                                const std::vector<HkxQsTransform>& pose) {
    auto bones = boneArray(skeletonData, pose);
    if (!bones) return std::unexpected(bones.error());
    return nlohmann::json{{"duration", animation.duration}, {"frame_count", animation.frame_count}, {"bones", *bones}};
}

}

#ifdef FO4IDE_TEST_HOOKS
namespace {
std::atomic<HkxService::ClipLoadMissHook> gClipLoadMissHook{nullptr};
}

void HkxService::setClipLoadMissHook(ClipLoadMissHook hook) {
    gClipLoadMissHook.store(hook, std::memory_order_release);
}

std::shared_ptr<const void> HkxService::cachedClipForTest() const {
    std::scoped_lock lock(cacheMutex_);
    return cache_;
}
#endif

Result<std::shared_ptr<const HkxService::ClipSnapshot>> HkxService::loadedClip(
    const std::filesystem::path& skeletonPath, const std::filesystem::path& animationPath) const {
    auto skeletonStamp = stampOf(skeletonPath);
    if (!skeletonStamp) return std::unexpected(skeletonStamp.error());
    auto animationStamp = stampOf(animationPath);
    if (!animationStamp) return std::unexpected(animationStamp.error());

    {
        std::scoped_lock lock(cacheMutex_);
        if (cache_ && cache_->skeletonStamp == *skeletonStamp && cache_->animationStamp == *animationStamp) return cache_;
    }

#ifdef FO4IDE_TEST_HOOKS
    if (const auto hook = gClipLoadMissHook.load(std::memory_order_acquire); hook != nullptr) hook();
#endif

    auto loaded = std::make_shared<ClipSnapshot>();
    loaded->skeletonStamp = *skeletonStamp;
    loaded->animationStamp = *animationStamp;
    auto skeletonData = loadSkeleton(skeletonPath);
    if (!skeletonData) return std::unexpected(skeletonData.error());
    loaded->skeleton = std::move(*skeletonData);
    if (auto status = readClip(animationPath, loaded->animation, loaded->binding); !status) {
        return std::unexpected(status.error());
    }

    {
        std::scoped_lock lock(cacheMutex_);
        if (cache_ && cache_->skeletonStamp == *skeletonStamp && cache_->animationStamp == *animationStamp) return cache_;
        cache_ = loaded;
        return cache_;
    }
}

void HkxService::setImplicitReadFilter(std::function<bool(const std::filesystem::path&)> filter) {
    implicitReadFilter_ = std::move(filter);
}

Result<nlohmann::json> HkxService::skeleton(const std::filesystem::path& skeletonPath) const {
    if (auto valid = requireFile(skeletonPath, "Skeleton"); !valid) return std::unexpected(valid.error());
    auto skeletonData = loadSkeleton(skeletonPath);
    if (!skeletonData) return std::unexpected(skeletonData.error());
    return skeletonJson(*skeletonData);
}

Result<nlohmann::json> HkxService::pose(const std::filesystem::path& skeletonPath,
                                        const std::filesystem::path& animationPath,
                                        float time,
                                        PoseSpace space) const {
    if (auto valid = requireFile(skeletonPath, "Skeleton"); !valid) return std::unexpected(valid.error());
    if (auto valid = requireFile(animationPath, "Animation"); !valid) return std::unexpected(valid.error());
    auto clip = loadedClip(skeletonPath, animationPath);
    if (!clip) return std::unexpected(clip.error());
    const auto& snapshot = **clip;

    std::vector<HkxQsTransform> local;
    if (auto sampled = checkStatus(fo4::hkx::sample_pose(snapshot.skeleton, snapshot.animation, snapshot.binding, time, local), "pose sampling");
        !sampled) {
        return std::unexpected(sampled.error());
    }
    if (space == PoseSpace::Local) return poseJson(snapshot.skeleton, snapshot.animation, local);

    std::vector<HkxQsTransform> model;
    if (auto converted = checkStatus(fo4::hkx::model_space_pose(snapshot.skeleton, local, model), "model-space pose"); !converted) {
        return std::unexpected(converted.error());
    }
    return poseJson(snapshot.skeleton, snapshot.animation, model);
}

Result<nlohmann::json> HkxService::poseBoth(const std::filesystem::path& skeletonPath,
                                            const std::filesystem::path& animationPath,
                                            float time) const {
    if (auto valid = requireFile(skeletonPath, "Skeleton"); !valid) return std::unexpected(valid.error());
    if (auto valid = requireFile(animationPath, "Animation"); !valid) return std::unexpected(valid.error());
    auto clip = loadedClip(skeletonPath, animationPath);
    if (!clip) return std::unexpected(clip.error());
    const auto& snapshot = **clip;

    std::vector<HkxQsTransform> local;
    if (auto sampled = checkStatus(fo4::hkx::sample_pose(snapshot.skeleton, snapshot.animation, snapshot.binding, time, local), "pose sampling");
        !sampled) {
        return std::unexpected(sampled.error());
    }
    std::vector<HkxQsTransform> model;
    if (auto converted = checkStatus(fo4::hkx::model_space_pose(snapshot.skeleton, local, model), "model-space pose"); !converted) {
        return std::unexpected(converted.error());
    }
    auto localBones = boneArray(snapshot.skeleton, local);
    if (!localBones) return std::unexpected(localBones.error());
    auto modelBones = boneArray(snapshot.skeleton, model);
    if (!modelBones) return std::unexpected(modelBones.error());
    return nlohmann::json{
        {"duration", snapshot.animation.duration},
        {"frame_count", snapshot.animation.frame_count},
        {"local", *localBones},
        {"model", *modelBones},
    };
}

Result<nlohmann::json> HkxService::loadClip(const std::filesystem::path& skeletonPath,
                                            const std::filesystem::path& animationPath) const {
    if (auto valid = requireFile(skeletonPath, "Skeleton"); !valid) return std::unexpected(valid.error());
    if (auto valid = requireFile(animationPath, "Animation"); !valid) return std::unexpected(valid.error());
    auto clip = loadedClip(skeletonPath, animationPath);
    if (!clip) return std::unexpected(clip.error());
    const auto& snapshot = **clip;
    const auto& skeletonName = snapshot.skeleton.name;
    const auto& originalName = snapshot.binding.original_skeleton_name;

    std::string match{"unverified"};
    if (!skeletonName.empty() && !originalName.empty()) {
        match = skeletonName == originalName ? "match" : "mismatch";
    }
    return nlohmann::json{
        {"duration", snapshot.animation.duration},
        {"frame_count", snapshot.animation.frame_count},
        {"skeleton_name", skeletonName},
        {"original_skeleton_name", originalName},
        {"skeleton_match", match},
    };
}

Result<nlohmann::json> HkxService::summary(const std::filesystem::path& path) const {
    if (auto valid = requireFile(path, "HKX"); !valid) return std::unexpected(valid.error());
    HkxPackfile packfile;
    if (auto opened = openPackfile(path, packfile); !opened) return std::unexpected(opened.error());
    const auto read = fo4::hkx::read_summary(packfile);

    auto clips = nlohmann::json::array();
    for (const auto& clip : read.clips) {
        clips.push_back({
            {"class_name", clip.class_name},
            {"kind", fo4::hkx::hkx_animation_kind_name(clip.kind)},
            {"duration", clip.duration},
            {"frame_count", clip.frame_count},
            {"track_count", clip.track_count},
            {"annotation_count", clip.annotation_count},
        });
    }
    auto undecoded = nlohmann::json::array();
    for (const auto& entry : read.undecoded) {
        undecoded.push_back({{"class_name", entry.class_name}, {"reason", entry.reason}, {"detail", entry.detail}});
    }
    auto bindings = nlohmann::json::array();
    for (const auto& name : read.binding_skeletons) bindings.push_back(name);

    nlohmann::json skeleton = nullptr;
    if (read.has_skeleton) {
        skeleton = nlohmann::json{{"name", read.skeleton_name}, {"bone_count", read.bone_names.size()}};
    }
    return nlohmann::json{
        {"object_count", read.object_count},
        {"skeleton", skeleton},
        {"clips", std::move(clips)},
        {"undecoded", std::move(undecoded)},
        {"bindings", std::move(bindings)},
    };
}

Result<nlohmann::json> HkxService::inspectAnimation(const std::filesystem::path& animationPath,
                                                   std::optional<std::size_t> track,
                                                   std::size_t sampleLimit,
                                                   const std::filesystem::path& skeletonPath) const {
    if (auto valid = requireFile(animationPath, "Animation"); !valid) return std::unexpected(valid.error());
    HkxPackfile packfile;
    if (auto opened = openPackfile(animationPath, packfile); !opened) return std::unexpected(opened.error());

    HkxAnimation animation;
    if (auto status = checkAnimationRead(fo4::hkx::read_animation(packfile, animation), animation); !status) {
        return std::unexpected(status.error());
    }
    if (!std::isfinite(animation.duration)) {
        return std::unexpected(Error{"NonFiniteValue", "Animation duration is not finite"});
    }

    fo4::hkx::HkxAnimationBinding binding;
    if (fo4::hkx::read_binding(packfile, binding) != fo4::hkx::HkxStatus::Ok) binding = {};
    const auto named = fo4::hkx::name_tracks(animationPath, packfile, binding, animation.tracks.size(), skeletonPath,
                                           implicitReadFilter_);

    auto tracks = nlohmann::json::array();
    for (std::size_t index = 0; index < animation.tracks.size(); ++index) {
        const auto& found = animation.tracks[index];
        tracks.push_back({
            {"index", index},
            {"name", named.names[index]},
            {"samples", found.rotations.size()},
            {"translation_animated", found.translation_animated},
            {"rotation_animated", found.rotation_animated},
            {"scale_animated", found.scale_animated},
        });
    }

    auto annotations = nlohmann::json::array();
    std::size_t annotationCount = 0;
    for (const auto& annotationTrack : animation.annotation_tracks) {
        auto entries = nlohmann::json::array();
        for (const auto& entry : annotationTrack.annotations) {
            entries.push_back({{"time", entry.time}, {"text", entry.text}});
        }
        annotationCount += entries.size();
        annotations.push_back({{"name", annotationTrack.name}, {"entries", std::move(entries)}});
    }

    nlohmann::json reply{
        {"class_name", animation.class_name},
        {"kind", fo4::hkx::hkx_animation_kind_name(animation.kind)},
        {"type", animation.type},
        {"duration", animation.duration},
        {"frame_count", animation.frame_count},
        {"frame_duration", animation.frame_duration},
        {"float_track_count", animation.float_track_count},
        {"block_count", animation.blocks.count},
        {"block_max_frames_per_block", animation.blocks.max_frames_per_block},
        {"block_duration", animation.blocks.block_duration},
        {"track_count", animation.tracks.size()},
        {"track_name_source", fo4::hkx::hkx_track_name_source_name(named.source)},
        {"track_name_skeleton", named.skeleton.empty() ? std::string{} : named.skeleton.string()},
        {"annotation_track_count", animation.annotation_tracks.size()},
        {"annotation_count", annotationCount},
        {"object_count", packfile.objects.size()},
        {"tracks", std::move(tracks)},
        {"annotations", std::move(annotations)},
    };

    if (track) {
        if (*track >= animation.tracks.size()) {
            return std::unexpected(Error{"InvalidTrack", "track index is out of range"});
        }
        const auto& found = animation.tracks[*track];
        const std::size_t frames =
            std::min({found.translations.size(), found.rotations.size(), found.scales.size()});
        const std::size_t shown = std::min(frames, sampleLimit);
        std::vector<float> translations;
        translations.reserve(shown * 3);
        std::vector<float> rotations;
        rotations.reserve(shown * 4);
        std::vector<float> scales;
        scales.reserve(shown * 3);
        for (std::size_t frame = 0; frame < shown; ++frame) {
            translations.insert(translations.end(), found.translations[frame].begin(), found.translations[frame].end());
            rotations.insert(rotations.end(), found.rotations[frame].begin(), found.rotations[frame].end());
            scales.insert(scales.end(), found.scales[frame].begin(), found.scales[frame].end());
        }
        reply["track"] = {
            {"index", *track},
            {"frames", frames},
            {"shown", shown},
            {"truncated", shown < frames},
            {"translations", std::move(translations)},
            {"rotations", std::move(rotations)},
            {"scales", std::move(scales)},
        };
    }
    return reply;
}

Result<nlohmann::json> HkxService::inspectObjects(const std::filesystem::path& path,
                                                  std::string_view classPrefix,
                                                  bool knownLayoutOnly,
                                                  std::size_t limit) const {
    if (auto valid = requireFile(path, "HKX"); !valid) return std::unexpected(valid.error());
    HkxPackfile packfile;
    if (auto opened = openPackfile(path, packfile); !opened) return std::unexpected(opened.error());

    fo4::hkx::HkxObjectQuery query;
    query.class_prefix = std::string(classPrefix);
    query.known_layout_only = knownLayoutOnly;
    query.limit = limit;
    query.decode_values = false;
    fo4::hkx::HkxObjectReport view;
    if (auto status = checkStatus(fo4::hkx::inspect_objects(packfile, query, view), "object inspection"); !status) {
        return std::unexpected(status.error());
    }

    auto objects = nlohmann::json::array();
    for (const auto& object : view.objects) {
        auto fields = nlohmann::json::array();
        for (const auto& field : object.fields) {
            fields.push_back({{"name", field.name}, {"offset", field.offset}, {"size", field.size}, {"hex", field.hex}});
        }
        auto references = nlohmann::json::array();
        for (const auto& reference : object.references) {
            references.push_back({{"source", reference.source},
                                  {"member", reference.member},
                                  {"target_section", reference.target_section},
                                  {"target_offset", reference.target_offset},
                                  {"target_object", reference.target_object},
                                  {"target_class", reference.target_class}});
        }
        objects.push_back({{"index", object.index},
                           {"offset", object.offset},
                           {"signature", object.signature},
                           {"class_name", object.class_name},
                           {"layout_size", object.layout_size},
                           {"size", object.size},
                           {"layout_known", object.layout_known},
                           {"fields", std::move(fields)},
                           {"references", std::move(references)}});
    }
    auto classes = nlohmann::json::array();
    for (const auto& name : view.classes) classes.push_back(name);
    auto diagnostics = nlohmann::json::array();
    for (const auto& line : view.diagnostics) diagnostics.push_back(line);
    return nlohmann::json{
        {"object_count", view.object_count},
        {"matched", view.matched},
        {"classes", std::move(classes)},
        {"objects", std::move(objects)},
        {"diagnostics", std::move(diagnostics)},
    };
}

}
