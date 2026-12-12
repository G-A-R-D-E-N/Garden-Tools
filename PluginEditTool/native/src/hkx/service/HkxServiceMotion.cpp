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

#include <fo4/hkx/motion_preview.hpp>
#include <fo4/hkx/root_motion.hpp>

#include "HkxServiceInternal.hpp"

namespace fo4ide::hkx {

using namespace service_detail;

namespace {

nlohmann::json motionPoseJson(const fo4::hkx::HkxMotionPose& pose) {
    return nlohmann::json::array({pose.position[0], pose.position[1], pose.position[2], pose.turn_radians});
}

const char* motionKindName(fo4::hkx::HkxMotionKind kind) {
    switch (kind) {
        case fo4::hkx::HkxMotionKind::Default: return "default";
        case fo4::hkx::HkxMotionKind::Unsupported: return "unsupported";
        case fo4::hkx::HkxMotionKind::None: break;
    }
    return "none";
}

}

struct HkxService::MotionSnapshot {
    std::filesystem::path animationPath;
    FileStamp stamp;
    fo4::hkx::HkxExtractedMotion motion;
};

Result<nlohmann::json> HkxService::extractedMotion(const std::filesystem::path& animationPath, float time, bool loop,
                                                   bool includePath, std::size_t pointLimit) const {
    if (auto valid = requireFile(animationPath, "Animation"); !valid) return std::unexpected(valid.error());
    auto stamp = stampOf(animationPath);
    if (!stamp) return std::unexpected(stamp.error());
    std::shared_ptr<const MotionSnapshot> snapshot;
    {
        std::scoped_lock lock(motionMutex_);
        if (motionCache_ && motionCache_->animationPath == animationPath && motionCache_->stamp == *stamp) {
            snapshot = motionCache_;
        }
    }
    if (!snapshot) {
        HkxPackfile packfile;
        if (auto opened = openPackfile(animationPath, packfile); !opened) return std::unexpected(opened.error());
        auto loaded = std::make_shared<MotionSnapshot>();
        loaded->animationPath = animationPath;
        loaded->stamp = *stamp;
        if (auto checked = checkStatus(fo4::hkx::read_extracted_motion(packfile, loaded->motion), "extracted motion read");
            !checked) {
            return std::unexpected(checked.error());
        }
        std::scoped_lock lock(motionMutex_);
        motionCache_ = loaded;
        snapshot = loaded;
    }
    const auto& motion = snapshot->motion;
    const bool previewable = fo4::hkx::motion_previewable(motion);
    nlohmann::json reply{
        {"class_name", motion.class_name},
        {"kind", motionKindName(motion.kind)},
        {"previewable", previewable},
        {"duration", motion.duration},
        {"up", motion.up},
        {"forward", motion.forward},
        {"sample_count", motion.samples.size()},
    };
    if (!previewable) return reply;

    const auto summary = fo4::hkx::summarize_motion(motion);
    reply["origin"] = motionPoseJson(fo4::hkx::motion_at_fraction(motion, 0.0f));
    reply["at"] = motionPoseJson(fo4::hkx::motion_at_time(motion, time, loop));
    reply["time"] = time;
    reply["loop"] = loop;
    reply["summary"] = {{"net_translation", summary.net_translation},
                        {"net_turn_radians", summary.net_turn_radians},
                        {"mean_planar_speed", summary.mean_planar_speed},
                        {"mean_turn_rate", summary.mean_turn_rate}};
    if (includePath) {
        auto path = nlohmann::json::array();
        for (const auto& point : fo4::hkx::motion_path_points(motion, pointLimit)) path.push_back(motionPoseJson(point));
        auto marks = nlohmann::json::array();
        for (const auto& mark : fo4::hkx::motion_second_marks(motion)) marks.push_back(motionPoseJson(mark));
        reply["path"] = std::move(path);
        reply["path_truncated"] = motion.samples.size() > pointLimit;
        reply["marks"] = std::move(marks);
    }
    return reply;
}

Result<nlohmann::json> HkxService::rootMotion(const std::filesystem::path& skeletonPath,
                                              const std::filesystem::path& animationPath,
                                              std::int32_t bone,
                                              std::size_t sampleLimit) const {
    if (auto valid = requireFile(skeletonPath, "Skeleton"); !valid) return std::unexpected(valid.error());
    if (auto valid = requireFile(animationPath, "Animation"); !valid) return std::unexpected(valid.error());
    auto clip = loadedClip(skeletonPath, animationPath);
    if (!clip) return std::unexpected(clip.error());
    const auto& snapshot = **clip;
    if (bone < 0 || static_cast<std::size_t>(bone) >= snapshot.skeleton.bone_names.size()) {
        return std::unexpected(Error{"InvalidBone", "bone index is out of range for this skeleton"});
    }

    fo4::hkx::HkxRootMotion motion;
    const auto status = fo4::hkx::read_root_motion(snapshot.animation, snapshot.binding, bone, sampleLimit, motion);
    if (status == HkxStatus::MissingObject) {
        return std::unexpected(Error{"NoRootTrack", "the clip animates no translation for bone " +
                                                       snapshot.skeleton.bone_names[static_cast<std::size_t>(bone)]});
    }
    if (auto checked = checkStatus(status, "root motion read"); !checked) return std::unexpected(checked.error());

    auto samples = nlohmann::json::array();
    for (const auto& sample : motion.samples) {
        samples.push_back({{"frame", sample.frame},
                           {"time", sample.time},
                           {"translation", sample.translation},
                           {"delta", sample.delta}});
    }
    return nlohmann::json{
        {"bone", motion.bone},
        {"bone_name", snapshot.skeleton.bone_names[static_cast<std::size_t>(bone)]},
        {"track", motion.track},
        {"frame_count", motion.frame_count},
        {"duration", motion.duration},
        {"frame_duration", motion.frame_duration},
        {"total", motion.total},
        {"distance", motion.distance},
        {"yaw_degrees", motion.yaw_degrees},
        {"velocity", motion.velocity},
        {"loops", motion.loops},
        {"loop_gap", motion.loop_gap},
        {"samples", std::move(samples)},
    };
}

}
