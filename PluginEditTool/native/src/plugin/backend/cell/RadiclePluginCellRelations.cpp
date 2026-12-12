#include "../../common/RadiclePluginSupport.hpp"

#include <exception>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>

#include <fo4/environment/placed.hpp>

namespace fo4ide::plugin {

namespace {

using fo4::env::Environment;
using fo4::env::PlacedReferenceData;
using fo4::env::RecordRef;

nlohmann::json positionJson(const std::optional<fo4::env::Vec3>& position) {
    if (!position) return nullptr;
    return {{"x", (*position)[0]}, {"y", (*position)[1]}, {"z", (*position)[2]}};
}

nlohmann::json keywordJson(const Environment& env, const fo4::FormKey& keyword) {
    if (keyword.owner().empty()) return nullptr;
    nlohmann::json out{{"formKey", keyword.to_string()}, {"editorId", nullptr}};
    if (const auto* winner = env.winner(keyword)) {
        const auto meta = env.metadata(*winner);
        if (meta.editor_id) out["editorId"] = std::string(*meta.editor_id);
    }
    return out;
}

std::optional<PlacedReferenceData> decodeOrNothing(const Environment& env, const RecordRef& ref) {
    try {
        return fo4::env::decode_placed_reference(env, ref);
    } catch (const fo4::env::WorldDecodeError&) {
        return std::nullopt;
    }
}

bool isLivePlaced(const RecordRef* ref) {
    return ref != nullptr && ref->record != nullptr
        && fo4::is_placed_reference_signature(ref->record->header.signature);
}

class RelationList {
public:
    explicit RelationList(const Environment& env) : env_(env) {}

    void add(std::string_view kind, const fo4::FormKey& key, const fo4::FormKey& keyword = fo4::FormKey{}) {
        if (key.owner().empty()) return;
        if (!seen_.emplace(std::string(kind), key.to_string(), keyword.to_string()).second) return;
        nlohmann::json entry{
            {"kind", std::string(kind)},
            {"formKey", key.to_string()},
            {"editorId", nullptr},
            {"signature", nullptr},
            {"keyword", keywordJson(env_, keyword)},
            {"cell", nullptr},
            {"position", nullptr},
            {"missing", true},
        };
        const auto* winner = env_.winner(key);
        if (winner != nullptr && winner->record != nullptr) {
            const auto meta = env_.metadata(*winner);
            if (meta.editor_id) entry["editorId"] = std::string(*meta.editor_id);
            entry["signature"] = meta.signature.to_string();
            entry["missing"] = false;
            if (const auto cell = env_.cell_of(*winner)) entry["cell"] = cell->to_string();
            if (isLivePlaced(winner)) {
                if (const auto data = decodeOrNothing(env_, *winner)) entry["position"] = positionJson(data->position);
            }
        }
        items_.push_back(std::move(entry));
    }

    nlohmann::json take() { return std::move(items_); }

private:
    const Environment& env_;
    std::set<std::tuple<std::string, std::string, std::string>> seen_;
    nlohmann::json items_ = nlohmann::json::array();
};

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::getReferenceRelations(const nlohmann::json& arguments) const {
    const auto formKeyText = support::stringArgument(arguments, 0);
    if (formKeyText.empty()) {
        return std::unexpected(Error{"ReferenceFormKeyMissing", "GetReferenceRelations requires a FormKey"});
    }

    fo4::FormKey key;
    try {
        key = fo4::FormKey::parse(formKeyText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        const auto* winner = env->winner(key);
        if (winner == nullptr || winner->record == nullptr) {
            return std::unexpected(Error{"PlacedReferenceNotFound", "Placed reference is not present: " + formKeyText});
        }
        if (!isLivePlaced(winner)) {
            return std::unexpected(Error{"PlacedReferenceUnsupported", formKeyText + " is not a placed reference"});
        }
        const auto data = decodeOrNothing(*env, *winner);
        if (!data) {
            return std::unexpected(Error{"ReferenceReadFailed", "Reference record is malformed: " + formKeyText});
        }

        RelationList relations(*env);
        if (data->enable_parent) relations.add("enableParent", data->enable_parent->reference);
        for (const auto& linked : data->linked_references) relations.add("linkedRef", linked.reference, linked.keyword);
        for (const auto& parent : data->activate_parents) relations.add("activateParent", parent.reference);
        if (data->teleport) relations.add("teleportDoor", data->teleport->door);

        std::set<std::string> visited;
        for (const auto& hit : (*graph_).referenced_by(key)) {
            if (!visited.insert(hit.source.to_string()).second) continue;
            const auto* source = env->winner(hit.source);
            if (!isLivePlaced(source)) continue;
            const auto other = decodeOrNothing(*env, *source);
            if (!other) continue;
            if (other->enable_parent && other->enable_parent->reference == key) relations.add("enableChild", hit.source);
            for (const auto& linked : other->linked_references) {
                if (linked.reference == key) relations.add("linkedFrom", hit.source, linked.keyword);
            }
            for (const auto& parent : other->activate_parents) {
                if (parent.reference == key) relations.add("activateChild", hit.source);
            }
            if (other->teleport && other->teleport->door == key
                && !(data->teleport && data->teleport->door == hit.source)) {
                relations.add("teleportFrom", hit.source);
            }
        }

        const auto cell = env->cell_of(*winner);
        return nlohmann::json(nlohmann::json{
            {"formKey", key.to_string()},
            {"cell", cell ? nlohmann::json(cell->to_string()) : nlohmann::json(nullptr)},
            {"position", positionJson(data->position)},
            {"relations", relations.take()},
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"ReferenceReadFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
