#include <fo4ide/app/ServiceTargets.hpp>
#include <fo4/archive/assets.hpp>
#include <fo4/archive/ba2_reader.hpp>
#include <fo4/io/path_text.hpp>
#include <fo4/nif/havok/havok_names.hpp>

#include <fo4ide/assets/NifGltfService.hpp>
#include <fo4ide/assets/NifRender.hpp>
#include <fo4ide/assets/NifSkinBinding.hpp>
#include <fo4ide/assets/VertexColorSurface.hpp>

#include <fo4ide/assets/MaterialJson.hpp>
#include <fo4ide/core/StageTimer.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <fo4ide/core/PayloadLimits.hpp>
#include <exception>
#include <filesystem>
#include <fstream>
#include <functional>
#include <span>
#include <fo4ide/core/JsonInt.hpp>
#include <limits>
#include <map>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <thread>
#include <utility>

#include <fo4ide/assets/NifMaterialLink.hpp>

#include "NifUvOps.hpp"
#include "ServiceTargetSupport.hpp"

namespace fo4ide::app {

using namespace support;

namespace {

Result<float> timeArgument(const nlohmann::json& args, std::size_t index) {
    const auto* value = argument(args, index);
    if (value == nullptr || !value->is_number()) {
        return std::unexpected(Error{"InvalidTime", "time must be a number of seconds"});
    }
    const auto seconds = value->get<double>();
    if (!std::isfinite(seconds) || seconds < 0.0) {
        return std::unexpected(Error{"InvalidTime", "time must be a finite number of seconds, zero or more"});
    }
    return static_cast<float>(seconds);
}

Result<hkx::PoseSpace> poseSpaceArgument(const nlohmann::json& args, std::size_t index) {
    const auto space = stringArgument(args, index);
    if (space.empty() || space == "local") return hkx::PoseSpace::Local;
    if (space == "model") return hkx::PoseSpace::Model;
    return std::unexpected(Error{"InvalidSpace", "space must be \"local\" or \"model\""});
}


Result<std::size_t> mapperIndexArgument(const nlohmann::json& args, std::size_t index) {
    const auto* value = argument(args, index);
    if (value == nullptr || value->is_null()) return std::size_t{0};
    const auto number = core::jsonInt(*value);
    if (!number || *number < 0) return std::unexpected(Error{"InvalidMapper", "mapper must be an integer from zero to " + std::to_string(std::numeric_limits<int>::max())});
    return static_cast<std::size_t>(*number);
}

}

HkxTarget::HkxTarget(hkx::HkxService& service) : service_(service) {}

Result<nlohmann::json> HkxTarget::invoke(std::string_view method, const nlohmann::json& args) {
    if (method == "Skeleton") return service_.skeleton(stringArgument(args, 0));
    if (method == "LoadClip") return service_.loadClip(stringArgument(args, 0), stringArgument(args, 1));
    if (method == "Summary") return service_.summary(stringArgument(args, 0));
    if (method == "InspectAnimation") {
        std::optional<std::size_t> track;
        if (const auto* value = argument(args, 1); value != nullptr && !value->is_null()) {
            if (!value->is_number_integer()) {
                return std::unexpected(Error{"InvalidTrack", "track must be an integer index"});
            }
            const auto index = value->get<long long>();
            if (index < 0) return std::unexpected(Error{"InvalidTrack", "track must be zero or more"});
            track = static_cast<std::size_t>(index);
        }
        const auto limit = std::clamp(intNumberArgument(args, 2, static_cast<int>(core::kDefaultPageLimit)),
                                      1, static_cast<int>(core::kMaxPageLimit));
        return service_.inspectAnimation(stringArgument(args, 0), track, static_cast<std::size_t>(limit),
                                         stringArgument(args, 3));
    }
    if (method == "Pose") {
        const auto seconds = timeArgument(args, 2);
        if (!seconds) return std::unexpected(seconds.error());
        const auto space = poseSpaceArgument(args, 3);
        if (!space) return std::unexpected(space.error());
        return service_.pose(stringArgument(args, 0), stringArgument(args, 1), *seconds, *space);
    }
    if (method == "PoseBoth") {
        const auto seconds = timeArgument(args, 2);
        if (!seconds) return std::unexpected(seconds.error());
        return service_.poseBoth(stringArgument(args, 0), stringArgument(args, 1), *seconds);
    }
    if (method == "Subgraph") {
        return service_.subgraph(stringArgument(args, 0), stringArgument(args, 1),
                                 stringArgument(args, 2));
    }
    if (method == "SubgraphManifest") {
        std::vector<std::string> prefixes;
        if (const auto* list = argument(args, 2); list != nullptr && list->is_array()) {
            for (const auto& entry : *list) {
                if (entry.is_string()) prefixes.push_back(entry.get<std::string>());
            }
        }
        return service_.subgraphManifest(stringArgument(args, 0), stringArgument(args, 1), prefixes,
                                         stringArgument(args, 3), stringArgument(args, 4),
                                         stringArgument(args, 5));
    }
    if (method == "ProjectChain") {
        return service_.projectChain(stringArgument(args, 0), stringArgument(args, 1), stringArgument(args, 2),
                                     stringArgument(args, 3));
    }
    if (method == "ProjectCheck") {
        const auto limit = std::clamp(intNumberArgument(args, 4, static_cast<int>(core::kDefaultPageLimit)),
                                      1, static_cast<int>(core::kMaxPageLimit));
        return service_.projectCheck(stringArgument(args, 0), stringArgument(args, 1), stringArgument(args, 2),
                                     stringArgument(args, 3), static_cast<std::size_t>(limit), stringArgument(args, 5));
    }
    if (method == "SubgraphSweep") {
        return service_.subgraphSweep(stringArgument(args, 0), stringArgument(args, 1), stringArgument(args, 2));
    }
    if (method == "SubgraphDiff") {
        return service_.subgraphDiff(stringArgument(args, 0), stringArgument(args, 1), stringArgument(args, 2));
    }
    if (method == "CrashSubgraph") {
        return service_.crashSubgraph(stringArgument(args, 0), stringArgument(args, 1), stringArgument(args, 2),
                                      stringArgument(args, 3), stringArgument(args, 4));
    }
    if (method == "ModlistScan") {
        return service_.modlistScan(stringArgument(args, 0), stringArgument(args, 1), stringArgument(args, 2),
                                    stringArgument(args, 3));
    }
    if (method == "CharacterCheck") {
        return service_.characterCheck({stringArgument(args, 0), stringArgument(args, 1), stringArgument(args, 2),
                                        stringArgument(args, 3), stringArgument(args, 4), stringArgument(args, 5),
                                        stringArgument(args, 6), stringArgument(args, 7), stringArgument(args, 8)});
    }
    if (method == "CharacterSave") {
        const auto stage = [&](std::size_t at) {
            const auto* given = argument(args, at + 2);
            return hkx::CharacterSaveStageArgs{stringArgument(args, at), stringArgument(args, at + 1),
                                               given != nullptr ? *given : nlohmann::json(), stringArgument(args, at + 3)};
        };
        const auto mapperIndex = mapperIndexArgument(args, 12);
        if (!mapperIndex) return std::unexpected(mapperIndex.error());
        hkx::CharacterSaveArgs request;
        request.skeleton = stage(0);
        request.ragdoll = stage(4);
        request.mapper = stage(8);
        request.skin = stage(13);
        request.mapperIndex = *mapperIndex;
        request.overwrite = boolArgument(args, 17);
        return service_.characterSave(request);
    }
    if (method == "CharacterSavePlan") {
        const auto* given = argument(args, 8);
        nlohmann::json edits = given != nullptr ? *given : nlohmann::json();
        if (edits.is_string()) {
            const auto text = edits.get<std::string>();
            edits = text.empty() ? nlohmann::json() : nlohmann::json::parse(text, nullptr, false);
        }
        if (edits.is_discarded()) return std::unexpected(Error{"InvalidEdits", "edits must be a JSON array"});
        return service_.characterSavePlan({stringArgument(args, 0), stringArgument(args, 1), stringArgument(args, 2),
                                           stringArgument(args, 3), stringArgument(args, 4), stringArgument(args, 5),
                                           stringArgument(args, 6), stringArgument(args, 7), std::move(edits),
                                           boolArgument(args, 9)});
    }
    if (method == "InspectObjects") {
        const auto limit = std::clamp(intNumberArgument(args, 3, static_cast<int>(core::kDefaultPageLimit)),
                                      1, static_cast<int>(core::kMaxPageLimit));
        return service_.inspectObjects(stringArgument(args, 0), stringArgument(args, 1),
                                       boolArgument(args, 2), static_cast<std::size_t>(limit));
    }
    if (method == "ExtractedMotion") {
        float seconds = 0.0f;
        if (const auto* value = argument(args, 1); value != nullptr && !value->is_null()) {
            const auto parsed = timeArgument(args, 1);
            if (!parsed) return std::unexpected(parsed.error());
            seconds = *parsed;
        }
        const auto limit = std::clamp(intNumberArgument(args, 4, static_cast<int>(core::kDefaultPageLimit)),
                                      1, static_cast<int>(core::kMaxPageLimit));
        return service_.extractedMotion(stringArgument(args, 0), seconds, boolArgument(args, 2), boolArgument(args, 3),
                                        static_cast<std::size_t>(limit));
    }
    if (method == "RootMotion") {
        const auto bone = intNumberArgument(args, 2, -1);
        if (bone < 0) return std::unexpected(Error{"InvalidBone", "bone must be zero or more"});
        const auto limit = std::clamp(intNumberArgument(args, 3, static_cast<int>(core::kDefaultPageLimit)),
                                      1, static_cast<int>(core::kMaxPageLimit));
        return service_.rootMotion(stringArgument(args, 0), stringArgument(args, 1), bone,
                                   static_cast<std::size_t>(limit));
    }
    if (method == "InspectBehavior") {
        const auto limit = std::clamp(intNumberArgument(args, 1, static_cast<int>(core::kDefaultPageLimit)),
                                      1, static_cast<int>(core::kMaxPageLimit));
        return service_.inspectBehavior(stringArgument(args, 0), static_cast<std::size_t>(limit));
    }
    if (method == "ReadBehaviorModel") {
        const auto limit = std::clamp(intNumberArgument(args, 1, static_cast<int>(core::kDefaultPageLimit)),
                                      1, static_cast<int>(core::kMaxPageLimit));
        return service_.behaviorModel(stringArgument(args, 0), static_cast<std::size_t>(limit));
    }
    if (method == "ReadBehaviorAuthoring") return service_.readBehaviorAuthoring(stringArgument(args, 0));
    if (method == "ValidateBehaviorGraph") return service_.validateBehaviorGraph(stringArgument(args, 0));
    if (method == "EditBehaviorGraph") {
        const auto* edits = argument(args, 1);
        if (edits == nullptr) return std::unexpected(Error{"InvalidEdits", "edits must be a non-empty array"});
        const auto list = edits->is_string() ? nlohmann::json::parse(edits->get<std::string>(), nullptr, false) : *edits;
        if (list.is_discarded()) return std::unexpected(Error{"InvalidEdits", "edits is not valid JSON"});
        return service_.editBehaviorGraph(stringArgument(args, 0), list, stringArgument(args, 2),
                                          boolArgument(args, 3));
    }
    if (method == "ReadRagdoll") {
        const auto limit = std::clamp(intNumberArgument(args, 1, static_cast<int>(core::kDefaultPageLimit)),
                                      1, static_cast<int>(core::kMaxPageLimit));
        return service_.ragdoll(stringArgument(args, 0), static_cast<std::size_t>(limit));
    }
    if (method == "SaveRagdoll") {
        const auto* edits = argument(args, 2);
        if (edits == nullptr) return std::unexpected(Error{"InvalidEdits", "edits is required"});
        return service_.saveRagdoll(stringArgument(args, 0), stringArgument(args, 1), *edits, boolArgument(args, 3),
                                    stringArgument(args, 4));
    }
    if (method == "PreviewRagdoll") {
        const auto* options = argument(args, 1);
        return service_.previewRagdoll(stringArgument(args, 0), options != nullptr ? *options : nlohmann::json::object());
    }
    if (method == "ReadMappers") {
        const auto limit = std::clamp(intNumberArgument(args, 2, static_cast<int>(core::kDefaultPageLimit)),
                                      1, static_cast<int>(core::kMaxPageLimit));
        return service_.mappers(stringArgument(args, 0), boolArgument(args, 1), static_cast<std::size_t>(limit));
    }
    if (method == "EditMapper") {
        const auto mapper = mapperIndexArgument(args, 1);
        if (!mapper) return std::unexpected(mapper.error());
        const auto* given = argument(args, 2);
        auto edits = given ? *given : nlohmann::json::array();
        if (edits.is_string()) edits = nlohmann::json::parse(edits.get<std::string>(), nullptr, false);
        if (edits.is_discarded()) return std::unexpected(Error{"InvalidMapperEdit", "edits is not valid JSON"});
        const auto limit = std::clamp(intNumberArgument(args, 6, static_cast<int>(core::kDefaultPageLimit)),
                                      1, static_cast<int>(core::kMaxPageLimit));
        return service_.editMapper(stringArgument(args, 0), *mapper,
                                   edits, stringArgument(args, 3),
                                   boolArgument(args, 4), stringArgument(args, 5), static_cast<std::size_t>(limit));
    }
    if (method == "ProjectIndex") {
        const auto limit = std::clamp(intNumberArgument(args, 2, static_cast<int>(core::kMaxPageLimit)),
                                      1, static_cast<int>(core::kMaxPageLimit));
        return service_.projectIndex(stringArgument(args, 0), stringArgument(args, 1),
                                     static_cast<std::size_t>(limit));
    }
    if (method == "ReadScene") return service_.readScene(stringArgument(args, 0));
    if (method == "AnimationIndex") {
        const bool named = rpcArgsAreNamed(args);
        hkx::AnimationIndexQuery request;
        request.dataFolder =
            fo4::io::from_utf8(named ? stringField(args, 0, "data_folder") : stringArgument(args, 0));
        request.mo2Folder =
            fo4::io::from_utf8(named ? stringField(args, 1, "mo2_folder") : stringArgument(args, 1));
        request.profile = named ? stringField(args, 2, "profile") : stringArgument(args, 2);
        request.kind = named ? stringField(args, 3, "kind") : stringArgument(args, 3);
        request.project = named ? stringField(args, 4, "project") : stringArgument(args, 4);
        request.race = named ? stringField(args, 5, "race") : stringArgument(args, 5);
        request.character = named ? stringField(args, 6, "character") : stringArgument(args, 6);
        request.query = named ? stringField(args, 7, "query") : stringArgument(args, 7);
        request.resolvePath = named ? stringField(args, 8, "resolve_path") : stringArgument(args, 8);
        request.offset = static_cast<std::size_t>(std::max(
            named ? intField(args, 9, "offset", 0) : intNumberArgument(args, 9, 0), 0));
        request.limit = static_cast<std::size_t>(std::clamp(
            named ? intField(args, 10, "limit", 200) : intNumberArgument(args, 10, 200), 1,
            static_cast<int>(core::kMaxPageLimit)));
        request.refresh = named ? boolField(args, 11, "refresh") : boolArgument(args, 11);
        return service_.animationIndex(request);
    }
    if (method == "InspectObject") {
        const auto object = intNumberArgument(args, 1, -1);
        if (object < 0) return std::unexpected(Error{"InvalidObject", "object must be zero or more"});
        return service_.inspectObject(stringArgument(args, 0), static_cast<std::size_t>(object),
                                      static_cast<std::size_t>(std::max(0, intNumberArgument(args, 2, 0))));
    }
    if (method == "ObjectTree") {
        return service_.objectTree(stringArgument(args, 0), static_cast<std::size_t>(std::max(0, intNumberArgument(args, 1, 0))),
                                   static_cast<std::size_t>(std::max(0, intNumberArgument(args, 2, 0))));
    }
    if (method == "PackfileDiagnostics") return service_.packfileDiagnostics(stringArgument(args, 0));
    if (method == "RepackCheck") return service_.repackCheck(stringArgument(args, 0));
    if (method == "SearchHkx") {
        return service_.searchHkx(stringArgument(args, 0), stringArgument(args, 1),
                                  static_cast<std::size_t>(std::max(0, intNumberArgument(args, 2, 0))));
    }
    if (method == "AuditChannels") {
        return service_.auditChannels(stringArgument(args, 0), stringArgument(args, 1),
                                      static_cast<std::size_t>(std::max(0, intNumberArgument(args, 2, 0))));
    }
    if (method == "SymbolUsage") {
        return service_.symbolUsage(stringArgument(args, 0), static_cast<std::size_t>(std::max(0, intNumberArgument(args, 1, 0))));
    }
    if (method == "SaveGltfAnimation") {
        hkx::GltfSaveRequest request;
        request.templatePath = stringArgument(args, 0);
        request.skeletonPath = stringArgument(args, 1);
        request.gltfPath = stringArgument(args, 2);
        request.outputPath = stringArgument(args, 3);
        request.animation = stringArgument(args, 4);
        request.skin = stringArgument(args, 5);
        request.replaceAnnotations = boolArgument(args, 6);
        request.replaceMotion = boolArgument(args, 7);
        request.overwrite = boolArgument(args, 8);
        return service_.saveGltfAnimation(request);
    }
    if (method == "ExtractAnimationAsset") {
        hkx::AnimationIndexQuery sources;
        sources.dataFolder = fo4::io::from_utf8(stringArgument(args, 0));
        sources.mo2Folder = fo4::io::from_utf8(stringArgument(args, 1));
        sources.profile = stringArgument(args, 2);
        return service_.extractAnimationAsset(sources, stringArgument(args, 3));
    }
    if (method == "SkeletonDocument") return service_.skeletonDocument(stringArgument(args, 0));
    if (method == "SkeletonEdit") {
        const auto bone = intNumberArgument(args, 2, -1);
        if (bone < 0) return std::unexpected(Error{"InvalidBone", "bone must be zero or more"});
        return service_.editSkeleton(stringArgument(args, 0), stringArgument(args, 1),
                                     static_cast<std::size_t>(bone), stringArgument(args, 3),
                                     intNumberArgument(args, 4, -1));
    }
    if (method == "SkeletonPreview" || method == "SkeletonSave") {
        const auto editsText = stringArgument(args, 1);
        const auto edits = nlohmann::json::parse(editsText, nullptr, false);
        if (edits.is_discarded()) return std::unexpected(Error{"InvalidEdits", "edits must be a JSON array"});
        if (method == "SkeletonPreview") return service_.previewSkeleton(stringArgument(args, 0), edits);
        return service_.saveSkeleton(stringArgument(args, 0), edits, stringArgument(args, 2), stringArgument(args, 3));
    }
    if (method == "SkeletonWrite") {
        const auto* given = argument(args, 1);
        auto edits = given ? *given : nlohmann::json::array();
        if (edits.is_string()) edits = nlohmann::json::parse(edits.get<std::string>(), nullptr, false);
        if (edits.is_discarded()) return std::unexpected(Error{"InvalidEdits", "edits must be a JSON array"});
        return service_.writeSkeleton(stringArgument(args, 0), edits, stringArgument(args, 2),
                                      boolArgument(args, 3), stringArgument(args, 4));
    }
    if (method == "ClipEdit") {
        const auto* given = argument(args, 1);
        nlohmann::json ops = given == nullptr ? nlohmann::json() : *given;
        if (ops.is_string()) ops = nlohmann::json::parse(ops.get<std::string>(), nullptr, false);
        if (ops.is_discarded()) return std::unexpected(Error{"InvalidClipEdit", "ops is not valid JSON"});
        hkx::HkxService::ClipSaveOptions save;
        if (const auto* spline = argument(args, 5); spline != nullptr && spline->is_boolean()) save.spline = spline->get<bool>();
        const auto limit = [&](std::size_t index) -> std::optional<float> {
            const auto* value = argument(args, index);
            if (value == nullptr || !value->is_number()) return std::nullopt;
            return value->get<float>();
        };
        save.maxPositionError = limit(6);
        save.maxRotationError = limit(7);
        save.maxScaleError = limit(8);
        return service_.clipEdit(stringArgument(args, 0), ops, save, stringArgument(args, 2),
                                 stringArgument(args, 3), boolArgument(args, 4));
    }
    if (method == "ConvertAsset") {
        const auto* pointerSize = argument(args, 5);
        std::int64_t width = 0;
        if (pointerSize && !pointerSize->is_null()) width = pointerSize->is_number_integer() ? pointerSize->get<std::int64_t>() : -1;
        return service_.convertAsset(stringArgument(args, 0), stringArgument(args, 1), stringArgument(args, 2),
                                     stringArgument(args, 3), boolArgument(args, 4), width == 4 || width == 8 ? static_cast<int>(width) : (width == 0 ? 0 : -1));
    }
    return std::unexpected(Error{"UnknownMethod", "Unknown HKX RPC method: " + std::string(method)});
}

}
