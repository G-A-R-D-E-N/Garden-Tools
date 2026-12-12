#include <fo4ide/plugin/RadiclePluginBackend.hpp>

#include <algorithm>
#include <cstdint>
#include <cstring>
#include <exception>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

#include "../../common/RadiclePluginSupport.hpp"

#include <fo4/environment/environment.hpp>
#include <fo4/plugin_core/container.hpp>
#include <fo4/forms/npc_visual.hpp>

namespace fo4ide::plugin {
namespace {

const fo4::Signature k_armo = fo4::Signature::from_string("ARMO");
const fo4::Signature k_arma = fo4::Signature::from_string("ARMA");
const fo4::Signature k_npc = fo4::Signature::from_string("NPC_");
const fo4::Signature k_race = fo4::Signature::from_string("RACE");
const fo4::Signature k_rnam = fo4::Signature::from_string("RNAM");
const fo4::Signature k_modl = fo4::Signature::from_string("MODL");

std::optional<fo4::FormKey> linkIn(const fo4::env::Environment& env, const fo4::env::RecordRef& ref,
                                   const fo4::Subrecord& subrecord) {
    if (subrecord.data.size() != 4) return std::nullopt;
    std::uint32_t raw = 0;
    std::memcpy(&raw, subrecord.data.data(), sizeof(raw));
    const auto key = env.resolve_link(ref, fo4::RawFormId(raw));
    if (key == fo4::FormKey{}) return std::nullopt;
    return key;
}

std::vector<fo4::FormKey> links(const fo4::env::Environment& env, const fo4::env::RecordRef& ref,
                                std::initializer_list<fo4::Signature> signatures) {
    std::vector<fo4::FormKey> out;
    for (const auto& subrecord : ref.record->subrecords) {
        if (std::find(signatures.begin(), signatures.end(), subrecord.signature) == signatures.end()) continue;
        if (const auto key = linkIn(env, ref, subrecord)) out.push_back(*key);
    }
    return out;
}

std::string modelPath(const std::string& meshEntry) {
    std::string path = meshEntry.starts_with("meshes/") ? meshEntry.substr(7) : meshEntry;
    std::replace(path.begin(), path.end(), '/', '\\');
    return path;
}

nlohmann::json raceJson(const fo4::env::Environment& env, const fo4::FormKey& key) {
    const auto* ref = env.winner(key);
    std::string editorId;
    if (ref != nullptr) {
        const auto metadata = env.metadata(*ref);
        if (metadata.editor_id) editorId.assign(metadata.editor_id->data(), metadata.editor_id->size());
    }
    return {{"formKey", key.to_string()}, {"editorId", editorId}};
}

std::vector<fo4::FormKey> armorRaces(const fo4::env::Environment& env, const fo4::env::RecordRef& armor) {
    std::vector<fo4::FormKey> races;
    for (const auto& addonKey : links(env, armor, {k_modl})) {
        const auto* addon = env.winner(addonKey);
        if (addon == nullptr || addon->record->header.signature != k_arma) continue;
        for (const auto& race : links(env, *addon, {k_rnam, k_modl})) {
            const auto* raceRef = env.winner(race);
            if (raceRef == nullptr || raceRef->record->header.signature != k_race) continue;
            if (std::find(races.begin(), races.end(), race) == races.end()) races.push_back(race);
        }
    }
    return races;
}

nlohmann::json partsJson(const std::vector<fo4::forms::NpcVisualPart>& parts) {
    nlohmann::json out = nlohmann::json::array();
    for (const auto& part : parts) out.push_back(modelPath(part.mesh_entry));
    return out;
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::getFormVisual(const nlohmann::json& arguments) const {
    const auto key = support::formKeyArgument(support::stringArgument(arguments, 0));
    if (!key) return std::unexpected(key.error());
    const auto raceText = support::stringArgument(arguments, 1);
    const auto sex = support::stringArgument(arguments, 2);
    if (!sex.empty() && sex != "male" && sex != "female") {
        return std::unexpected(Error{"InvalidArgument", "sex must be male, female or empty"});
    }

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        const auto* ref = env->winner(*key);
        if (ref == nullptr) return std::unexpected(Error{"RecordNotFound", "No loaded record " + key->to_string()});
        const auto signature = ref->record->header.signature;
        if (signature == k_npc) {
            const auto visual = fo4::forms::decode_npc_visual(*env, *ref);
            return nlohmann::json{
                {"kind", "NPC_"},
                {"race", visual.race ? raceJson(*env, *visual.race) : nlohmann::json(nullptr)},
                {"female", visual.female},
                {"races", nlohmann::json::array()},
                {"models", partsJson(visual.parts)},
                {"stubs", visual.stubs},
            };
        }
        if (signature != k_armo) {
            return std::unexpected(Error{"WrongRecordType", "get_form_visual takes an NPC_ or ARMO record: " + key->to_string()});
        }
        const auto races = armorRaces(*env, *ref);
        std::optional<fo4::FormKey> race;
        if (!raceText.empty()) {
            const auto picked = support::formKeyArgument(raceText);
            if (!picked) return std::unexpected(picked.error());
            race = *picked;
        } else {
            const auto own = links(*env, *ref, {k_rnam});
            if (!own.empty()) race = own.front();
            else if (!races.empty()) race = races.front();
        }
        nlohmann::json raceList = nlohmann::json::array();
        for (const auto& entry : races) raceList.push_back(raceJson(*env, entry));
        const bool female = sex == "female";
        nlohmann::json out{
            {"kind", "ARMO"},
            {"race", race ? raceJson(*env, *race) : nlohmann::json(nullptr)},
            {"female", female},
            {"races", std::move(raceList)},
            {"models", nlohmann::json::array()},
            {"stubs", nlohmann::json::array()},
        };
        if (race) {
            const auto addons = fo4::forms::decode_armor_addons(*env, *ref, *race, female, false);
            out["models"] = partsJson(addons.parts);
            out["stubs"] = addons.stubs;
        }
        return out;
    } catch (const std::exception& error) {
        return std::unexpected(Error{"FormVisualFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
