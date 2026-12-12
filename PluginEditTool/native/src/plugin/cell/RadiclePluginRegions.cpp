#include "RadiclePluginCellArgs.hpp"
#include "../common/RadiclePluginSupport.hpp"

#include <fo4/environment/environment.hpp>
#include <fo4/environment/region.hpp>
#include <fo4/environment/strings.hpp>
#include <fo4/forms/region_edit.hpp>
#include <fo4/localization/strings.hpp>
#include <fo4/plugin/subrecord_authoring.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/plugin_core/subrecord_ops.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4ide::plugin {

namespace {

using cell_args::floatValue;
using cell_args::integerValue;
using cell_args::linkValue;
namespace env = fo4::env;
namespace forms = fo4::forms;

nlohmann::json linkJson(const std::optional<fo4::FormKey>& key) {
    return key ? nlohmann::json(key->to_string()) : nlohmann::json(nullptr);
}

nlohmann::json optionalFloat(const std::optional<float>& value) {
    return value ? nlohmann::json(*value) : nlohmann::json(nullptr);
}

nlohmann::json areaJson(const env::RegionArea& area) {
    nlohmann::json points = nlohmann::json::array();
    for (const auto& point : area.points) points.push_back(nlohmann::json::array({point.x, point.y}));
    return {{"edgeFalloff", area.edge_falloff}, {"points", std::move(points)}, {"anam", optionalFloat(area.unknown_anam)}};
}

nlohmann::json objectJson(const env::RegionObject& object) {
    return {
        {"object", object.object.to_string()}, {"parentIndex", object.parent_index}, {"density", object.density},
        {"clustering", object.clustering}, {"minSlope", object.min_slope}, {"maxSlope", object.max_slope},
        {"flags", object.flags}, {"radiusWithParent", object.radius_with_parent}, {"radius", object.radius},
        {"minHeight", object.min_height}, {"maxHeight", object.max_height}, {"sink", object.sink},
        {"sinkVariance", object.sink_variance}, {"sizeVariance", object.size_variance},
        {"angleVariance", nlohmann::json::array({object.angle_variance[0], object.angle_variance[1], object.angle_variance[2]})}};
}

nlohmann::json entryJson(const env::RegionDataEntry& entry, std::size_t index) {
    nlohmann::json objects = nlohmann::json::array();
    for (const auto& object : entry.objects) objects.push_back(objectJson(object));
    nlohmann::json grasses = nlohmann::json::array();
    for (const auto& grass : entry.grasses) grasses.push_back(grass.to_string());
    nlohmann::json weathers = nlohmann::json::array();
    for (const auto& weather : entry.weathers) {
        weathers.push_back({{"weather", weather.weather.to_string()}, {"chance", weather.chance}, {"global", linkJson(weather.global)}});
    }
    nlohmann::json sounds = nlohmann::json::array();
    for (const auto& sound : entry.sounds) {
        sounds.push_back({{"sound", sound.sound.to_string()}, {"flags", sound.flags}, {"chance", sound.chance}});
    }
    nlohmann::json mapName = nullptr;
    if (entry.map_name.kind == env::NameKind::inline_text) mapName = {{"text", std::string(entry.map_name.text)}};
    if (entry.map_name.kind == env::NameKind::string_id) mapName = {{"stringId", entry.map_name.string_id}};
    return {
        {"source", index}, {"type", entry.type}, {"override", entry.override_value}, {"priority", entry.priority},
        {"music", linkJson(entry.music)}, {"mapName", std::move(mapName)}, {"objects", std::move(objects)},
        {"grasses", std::move(grasses)}, {"weathers", std::move(weathers)}, {"sounds", std::move(sounds)},
        {"lodMultiplier", optionalFloat(entry.lod_display_distance_multiplier)},
        {"occlusion", optionalFloat(entry.occlusion_accuracy_dist)}};
}

nlohmann::json regionJson(const fo4::FormKey& key, const std::string& editorId, const env::RegionData& data) {
    nlohmann::json areas = nlohmann::json::array();
    for (const auto& area : data.areas) areas.push_back(areaJson(area));
    nlohmann::json entries = nlohmann::json::array();
    for (std::size_t index = 0; index < data.entries.size(); ++index) entries.push_back(entryJson(data.entries[index], index));
    nlohmann::json color = nullptr;
    if (data.map_color) color = nlohmann::json::array({data.map_color->red, data.map_color->green, data.map_color->blue});
    return {{"formKey", key.to_string()}, {"editorId", editorId}, {"mapColor", std::move(color)},
            {"worldspace", linkJson(data.worldspace)}, {"areas", std::move(areas)}, {"entries", std::move(entries)}};
}

fo4::FormKey requiredLink(const nlohmann::json& value, const std::string& name) {
    const auto key = linkValue(value, name);
    if (!key) throw std::invalid_argument(name + " must be a FormKey");
    return *key;
}

const nlohmann::json& member(const nlohmann::json& object, const char* name) {
    if (!object.is_object()) throw std::invalid_argument("expected an object");
    const auto found = object.find(name);
    if (found == object.end()) throw std::invalid_argument(std::string("missing ") + name);
    return *found;
}

std::optional<float> optionalFloatMember(const nlohmann::json& object, const char* name) {
    const auto found = object.find(name);
    if (found == object.end() || found->is_null()) return std::nullopt;
    return floatValue(*found, name);
}

template <typename T>
T unsignedMember(const nlohmann::json& object, const char* name, std::int64_t maximum) {
    return static_cast<T>(integerValue(member(object, name), name, 0, maximum));
}

env::RegionArea areaFromJson(const nlohmann::json& value) {
    env::RegionArea area;
    area.edge_falloff = unsignedMember<std::uint32_t>(value, "edgeFalloff", UINT32_MAX);
    const auto& points = member(value, "points");
    if (!points.is_array()) throw std::invalid_argument("points must be an array");
    for (const auto& point : points) {
        if (!point.is_array() || point.size() != 2) throw std::invalid_argument("a point must be [x, y]");
        area.points.push_back({floatValue(point[0], "x"), floatValue(point[1], "y")});
    }
    area.unknown_anam = optionalFloatMember(value, "anam");
    return area;
}

env::RegionObject objectFromJson(const nlohmann::json& value) {
    env::RegionObject object;
    object.object = requiredLink(member(value, "object"), "object");
    object.parent_index = unsignedMember<std::uint16_t>(value, "parentIndex", UINT16_MAX);
    object.density = floatValue(member(value, "density"), "density");
    object.clustering = unsignedMember<std::uint8_t>(value, "clustering", 255);
    object.min_slope = unsignedMember<std::uint8_t>(value, "minSlope", 255);
    object.max_slope = unsignedMember<std::uint8_t>(value, "maxSlope", 255);
    object.flags = unsignedMember<std::uint8_t>(value, "flags", 255);
    object.radius_with_parent = unsignedMember<std::uint16_t>(value, "radiusWithParent", UINT16_MAX);
    object.radius = unsignedMember<std::uint16_t>(value, "radius", UINT16_MAX);
    object.min_height = floatValue(member(value, "minHeight"), "minHeight");
    object.max_height = floatValue(member(value, "maxHeight"), "maxHeight");
    object.sink = floatValue(member(value, "sink"), "sink");
    object.sink_variance = floatValue(member(value, "sinkVariance"), "sinkVariance");
    object.size_variance = floatValue(member(value, "sizeVariance"), "sizeVariance");
    const auto& angles = member(value, "angleVariance");
    if (!angles.is_array() || angles.size() != 3) throw std::invalid_argument("angleVariance must have three values");
    for (std::size_t index = 0; index < 3; ++index) {
        object.angle_variance[index] = static_cast<std::uint16_t>(integerValue(angles[index], "angleVariance", 0, UINT16_MAX));
    }
    return object;
}

forms::RegionEditEntry entryFromJson(const nlohmann::json& value) {
    forms::RegionEditEntry entry;
    const auto source = value.find("source");
    if (source != value.end() && !source->is_null()) {
        entry.source = static_cast<std::size_t>(integerValue(*source, "source", 0, INT32_MAX));
    }
    entry.type = unsignedMember<std::uint32_t>(value, "type", UINT32_MAX);
    entry.override_value = unsignedMember<std::uint8_t>(value, "override", 255);
    entry.priority = unsignedMember<std::uint8_t>(value, "priority", 255);
    if (const auto music = value.find("music"); music != value.end()) entry.music = linkValue(*music, "music");
    if (const auto name = value.find("mapName"); name != value.end() && !name->is_null()) {
        if (const auto text = name->find("text"); text != name->end()) {
            if (!text->is_string()) throw std::invalid_argument("mapName text must be a string");
            entry.map_name = text->get<std::string>();
        } else {
            entry.map_name_id = unsignedMember<std::uint32_t>(*name, "stringId", UINT32_MAX);
        }
    }
    for (const auto& item : member(value, "objects")) entry.objects.push_back(objectFromJson(item));
    for (const auto& item : member(value, "grasses")) entry.grasses.push_back(requiredLink(item, "grass"));
    for (const auto& item : member(value, "weathers")) {
        env::RegionWeather weather;
        weather.weather = requiredLink(member(item, "weather"), "weather");
        weather.chance = unsignedMember<std::uint32_t>(item, "chance", UINT32_MAX);
        if (const auto global = item.find("global"); global != item.end()) weather.global = linkValue(*global, "global");
        entry.weathers.push_back(weather);
    }
    for (const auto& item : member(value, "sounds")) {
        env::RegionSound sound;
        if (const auto link = linkValue(member(item, "sound"), "sound")) sound.sound = *link;
        sound.flags = unsignedMember<std::uint32_t>(item, "flags", UINT32_MAX);
        sound.chance = floatValue(member(item, "chance"), "chance");
        entry.sounds.push_back(sound);
    }
    entry.lod_multiplier = optionalFloatMember(value, "lodMultiplier");
    entry.occlusion_accuracy_dist = optionalFloatMember(value, "occlusion");
    return entry;
}

forms::RegionEdit regionEditFromChanges(const nlohmann::json& changes) {
    forms::RegionEdit edit;
    for (const auto& item : changes.items()) {
        const std::string& name = item.key();
        const auto& value = item.value();
        if (name == "mapColor") {
            if (!value.is_array() || value.size() != 3) throw std::invalid_argument("mapColor must be [red, green, blue]");
            edit.map_color = env::ByteColor{
                static_cast<std::uint8_t>(integerValue(value[0], name, 0, 255)),
                static_cast<std::uint8_t>(integerValue(value[1], name, 0, 255)),
                static_cast<std::uint8_t>(integerValue(value[2], name, 0, 255))};
        } else if (name == "worldspace") {
            edit.worldspace = requiredLink(value, name);
        } else if (name == "areas") {
            if (!value.is_array()) throw std::invalid_argument("areas must be an array");
            std::vector<env::RegionArea> areas;
            for (const auto& area : value) areas.push_back(areaFromJson(area));
            edit.areas = std::move(areas);
        } else if (name == "entries") {
            if (!value.is_array()) throw std::invalid_argument("entries must be an array");
            std::vector<forms::RegionEditEntry> entries;
            for (const auto& entry : value) entries.push_back(entryFromJson(entry));
            edit.entries = std::move(entries);
        } else {
            throw std::invalid_argument("SetRegion does not edit " + name);
        }
    }
    return edit;
}

std::optional<Error> regionEditError(const forms::RegionEditResult& result, std::string_view patchName,
                                     const std::string& regionText) {
    using Status = forms::RegionEditStatus;
    switch (result.status) {
        case Status::edited:
            return std::nullopt;
        case Status::region_missing:
            return Error{"RegionNotFound", "Region is not present in " + std::string(patchName) + ": " + regionText};
        case Status::region_deleted:
            return Error{"RegionDeleted", "The winning version of " + regionText + " is deleted"};
        case Status::not_a_region:
            return Error{"RegionNotARegion", regionText + " is not a REGN record"};
        case Status::target_missing:
            return Error{"RegionTargetMissing", "A link target of " + regionText + " is not in the load order"};
        case Status::target_type_not_allowed:
            return Error{"RegionTargetTypeNotAllowed", "A link target of " + regionText + " has the wrong record type"};
        case Status::target_not_master:
            return Error{"RegionTargetNotMaster",
                         "A link target of " + regionText + " must be in the patch or one of its masters"};
        case Status::invalid_value:
            return Error{"RegionValueInvalid",
                         "A value for " + regionText + " is out of range, not finite, or does not fit its data type"};
        case Status::malformed:
            return Error{"RegionMalformed", regionText + " has a malformed subrecord layout"};
    }
    return Error{"RegionWriteFailed", regionText};
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::getWorldRegions(const nlohmann::json& arguments) const {
    const auto worldText = support::stringArgument(arguments, 0);
    if (worldText.empty()) return std::unexpected(Error{"WorldMissing", "Worldspace FormKey is empty"});
    const auto parsed = support::formKeyArgument(worldText);
    if (!parsed) return std::unexpected(parsed.error());
    const auto& world = *parsed;

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        nlohmann::json regions = nlohmann::json::array();
        nlohmann::json unreadable = nlohmann::json::array();
        for (const auto* ref : env->winners_of(fo4::Signature::from_string("REGN"))) {
            if (ref->record->header.flags.is_deleted()) continue;
            const auto key = env->metadata(*ref).form_key;
            try {
                const auto data = fo4::env::decode_region(*env, *ref);
                if (data.worldspace != world) continue;
                regions.push_back(regionJson(key, fo4::editor_id_of(*ref->record).value_or(std::string()), data));
            } catch (const std::exception& error) {
                unreadable.push_back({{"formKey", key.to_string()}, {"error", error.what()}});
            }
        }
        return nlohmann::json(nlohmann::json{
            {"worldspace", world.to_string()}, {"regions", std::move(regions)}, {"unreadable", std::move(unreadable)}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"RegionReadFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::setRegion(const nlohmann::json& arguments) {
    const auto regionText = support::stringArgument(arguments, 0);
    const auto patchName = support::stringArgument(arguments, 1);
    const auto changes = arguments.is_array() && arguments.size() > 2 ? arguments[2] : nlohmann::json();
    if (regionText.empty() || patchName.empty() || !changes.is_object() || changes.empty()) {
        return std::unexpected(Error{
            "RegionArgumentsMissing", "SetRegion requires a region FormKey, patch plugin and a nonempty changes object"});
    }
    const auto parsed = support::formKeyArgument(regionText);
    if (!parsed) return std::unexpected(parsed.error());
    const auto& key = *parsed;
    forms::RegionEdit edit;
    try {
        edit = regionEditFromChanges(changes);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"RegionValueInvalid", error.what()});
    }

    OpLock lock(*this, OpLock::Mode::Write, {patchName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{"TargetPluginNotLoaded", "Patch plugin is not loaded yet: " + patchName});
    }
    if (auto guard = writeGuard(*patch); guard.has_value()) return std::unexpected(*guard);
    if (edit.entries && !patch->plugin.header.tes4_flags.is_localized()) {
        const auto winnerEnv = borrowedEnvironment();
        const auto* winner = winnerEnv->winner(key);
        const auto* owner = findPlugin(winner != nullptr ? winnerEnv->plugins().at(winner->plugin).key.filename() : key.owner().filename());
        std::optional<std::vector<fo4::env::PluginStringTable>> tables;
        for (auto& entry : *edit.entries) {
            if (entry.map_name || !entry.map_name_id) continue;
            if (!tables && owner != nullptr) {
                auto read = readStringTables(*owner, "en");
                tables = read ? std::move(*read) : std::vector<fo4::env::PluginStringTable>{};
            }
            const fo4::localization::LocalizedStringEntry* text = nullptr;
            if (tables) {
                for (const auto& table : *tables) {
                    if (table.source != fo4::env::StringSource::normal) continue;
                    text = fo4::localization::find_string(table.table, *entry.map_name_id);
                    if (text != nullptr) break;
                }
            }
            if (text == nullptr) {
                return std::unexpected(Error{"RegionMapNameUnresolved",
                    "Map name string ID " + std::to_string(*entry.map_name_id) +
                    " has no text in the string table of the plugin holding the winning region, so it cannot be written to the non-localized patch " + patchName});
            }
            std::string inlineText(reinterpret_cast<const char*>(text->text.data()), text->text.size());
            if (const auto end = inlineText.find('\0'); end != std::string::npos) inlineText.resize(end);
            entry.map_name = std::move(inlineText);
            entry.map_name_id.reset();
        }
    }

    try {
        CommitScope commit;
        const auto env = borrowedEnvironment();
        auto mutated = patch->plugin;
        const auto result = forms::edit_region(mutated, *env, key, edit);
        if (const auto error = regionEditError(result, patch->name, key.to_string())) return std::unexpected(*error);
        stageCellEditLocked(*patch, std::move(mutated));
        return nlohmann::json(nlohmann::json{
            {"plugin", patchName}, {"formKey", key.to_string()}, {"copiedFrom", result.copied_from}}.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"RegionWriteFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::createRegion(const nlohmann::json& arguments) {
    const auto worldText = support::stringArgument(arguments, 0);
    const auto patchName = support::stringArgument(arguments, 1);
    const auto editorText = support::stringArgument(arguments, 2);
    if (worldText.empty() || patchName.empty() || editorText.empty()) {
        return std::unexpected(Error{
            "RegionArgumentsMissing", "CreateRegion requires a worldspace FormKey, patch plugin and editor ID"});
    }
    const auto parsed = support::formKeyArgument(worldText);
    if (!parsed) return std::unexpected(parsed.error());
    const auto& world = *parsed;
    const auto editorId = support::encodeEditorId(editorText);
    if (!editorId) return std::unexpected(editorId.error());

    OpLock lock(*this, OpLock::Mode::Write, {patchName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{"TargetPluginNotLoaded", "Patch plugin is not loaded yet: " + patchName});
    }
    if (auto guard = writeGuard(*patch); guard.has_value()) return std::unexpected(*guard);

    try {
        CommitScope commit;
        const auto env = borrowedEnvironment();
        auto mutated = patch->plugin;
        const auto created = fo4::create_record(mutated, fo4::Signature::from_string("REGN"), *editorId);
        if (created.status != fo4::RecordCreateStatus::created) {
            return std::unexpected(Error{"RegionCreateFailed", "A region could not be created in " + patchName});
        }
        forms::RegionEdit edit;
        edit.worldspace = world;
        const auto result = forms::edit_region(mutated, *env, created.key, edit);
        if (const auto error = regionEditError(result, patch->name, created.key.to_string())) return std::unexpected(*error);
        stageCellEditLocked(*patch, std::move(mutated));
        return nlohmann::json(nlohmann::json{
            {"plugin", patchName}, {"formKey", created.key.to_string()}, {"worldspace", world.to_string()}}.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"RegionCreateFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
