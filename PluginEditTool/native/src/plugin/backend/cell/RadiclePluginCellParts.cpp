#include "RadiclePluginCellReferenceInternal.hpp"

#include <cstdint>
#include <exception>
#include <limits>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <fo4/environment/cell_view.hpp>
#include <fo4/environment/environment.hpp>
#include <fo4/forms/npc_visual.hpp>
#include <fo4/text/encoding.hpp>

namespace fo4ide::plugin::referenceinternal {

namespace {

constexpr std::uint16_t k_first_level = 1;

std::optional<fo4::FormKey> actorNpcOf(const fo4::env::Environment& env, const fo4::env::CellReferenceListing& ref) {
    if (!ref.base || !ref.base_info) return std::nullopt;
    const auto signature = ref.base_info->signature.to_string();
    if (signature == "NPC_") return *ref.base;
    if (signature != "LVLN") return std::nullopt;
    const auto seed = ref.key.local().value();
    auto picked = fo4::forms::pick_leveled_entry(env, *ref.base, k_first_level, seed);
    if (!picked) picked = fo4::forms::pick_leveled_entry(env, *ref.base, std::numeric_limits<std::uint16_t>::max(), seed);
    if (!picked) return std::nullopt;
    const auto* winner = env.winner(*picked);
    if (winner == nullptr || winner->record->header.signature.to_string() != "NPC_") return std::nullopt;
    return picked;
}

std::string poseReason(const fo4::forms::NpcVisual& visual) {
    if (visual.skeleton_hkx_entry && visual.idle_clip_entry) return {};
    for (const auto& stub : visual.stubs) {
        if (stub.starts_with("no idle mapped") || stub.find("skeleton model") != std::string::npos) return stub;
    }
    return "the NPC has no race skeleton";
}

nlohmann::json poseJson(const fo4::forms::NpcVisual& visual) {
    return {
        {"skeleton", visual.skeleton_hkx_entry ? nlohmann::json(*visual.skeleton_hkx_entry) : nlohmann::json(nullptr)},
        {"idle", visual.idle_clip_entry ? nlohmann::json(*visual.idle_clip_entry) : nlohmann::json(nullptr)},
        {"reason", poseReason(visual)}};
}

nlohmann::json failedPose(const std::string& reason) {
    return {{"skeleton", nullptr}, {"idle", nullptr}, {"reason", reason}};
}

ActorFields npcFields(const fo4::env::Environment& env, const fo4::FormKey& npc) {
    const auto* winner = env.winner(npc);
    if (winner == nullptr) return {nlohmann::json(nullptr), failedPose("the NPC_ record has no winner")};
    try {
        const auto visual = fo4::forms::decode_npc_visual(
            env, *winner, fo4::forms::NpcVisualOptions{k_first_level, npc.local().value()});
        nlohmann::json parts = nlohmann::json::array();
        for (const auto& part : visual.parts) parts.push_back(part.mesh_entry);
        return {parts.empty() ? nlohmann::json(nullptr) : std::move(parts), poseJson(visual)};
    } catch (const std::exception& error) {
        return {nlohmann::json(nullptr), failedPose(std::string("NPC visual decode failed: ") + error.what())};
    }
}

}  // namespace

std::string displayText(std::string_view value) {
    return fo4::text::is_valid_utf8(value) ? std::string(value)
                                           : fo4::text::windows1252_to_utf8(value);
}

nlohmann::json scolPartsJson(const fo4::env::BaseObjectInfo& base) {
    nlohmann::json parts = nlohmann::json::array();
    for (const auto& part : base.scol_parts) {
        nlohmann::json placements = nlohmann::json::array();
        for (const auto& placement : part.placements) {
            placements.push_back({
                {"x", placement.x}, {"y", placement.y}, {"z", placement.z},
                {"rx", placement.rx}, {"ry", placement.ry}, {"rz", placement.rz},
                {"scale", placement.scale}
            });
        }
        parts.push_back({
            {"modelPath", displayText(part.model_path)},
            {"placements", std::move(placements)}
        });
    }
    return parts.empty() ? nlohmann::json(nullptr) : std::move(parts);
}

ActorFields actorFields(const fo4::env::Environment& env,
                        const fo4::env::CellReferenceListing& ref,
                        std::map<fo4::FormKey, ActorFields>& byNpc) {
    const auto npc = actorNpcOf(env, ref);
    if (!npc) return {nlohmann::json(nullptr), nlohmann::json(nullptr)};
    auto cached = byNpc.find(*npc);
    if (cached == byNpc.end()) cached = byNpc.emplace(*npc, npcFields(env, *npc)).first;
    return cached->second;
}

}  // namespace fo4ide::plugin::referenceinternal
