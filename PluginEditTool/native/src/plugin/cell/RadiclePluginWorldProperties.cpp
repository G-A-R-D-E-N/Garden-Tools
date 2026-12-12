#include "RadiclePluginCellArgs.hpp"
#include "../common/RadiclePluginSupport.hpp"

#include <fo4/environment/base_records.hpp>
#include <fo4/environment/cell_view.hpp>
#include <fo4/environment/environment.hpp>
#include <fo4/environment/world.hpp>
#include <fo4/forms/world_edit.hpp>
#include <fo4/plugin_core/reader.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>

namespace fo4ide::plugin {

namespace {

using cell_args::floatValue;
using cell_args::integerValue;
using cell_args::linkValue;

nlohmann::json linkJson(const std::optional<fo4::FormKey>& key) {
    return key ? nlohmann::json(key->to_string()) : nlohmann::json(nullptr);
}

std::optional<Error> worldEditError(const fo4::forms::WorldEditResult& result,
                                    std::string_view patchName,
                                    const std::string& worldText) {
    using Status = fo4::forms::WorldEditStatus;
    switch (result.status) {
        case Status::edited:
            return std::nullopt;
        case Status::world_missing:
            return Error{"WorldNotFound", "Worldspace is not present in " + std::string(patchName) + ": " + worldText};
        case Status::world_deleted:
            return Error{"WorldDeleted", "The winning version of " + worldText + " is deleted"};
        case Status::not_a_world:
            return Error{"WorldNotAWorld", worldText + " is not a WRLD record"};
        case Status::target_missing:
            return Error{"WorldTargetMissing", "A link target of " + worldText + " is not in the load order"};
        case Status::target_type_not_allowed:
            return Error{"WorldTargetTypeNotAllowed", "A link target of " + worldText + " has the wrong record type"};
        case Status::target_not_master:
            return Error{"WorldTargetNotMaster",
                         "A link target of " + worldText + " must be in the patch or one of its masters"};
        case Status::invalid_value:
            return Error{"WorldPropertyInvalid", "A value for " + worldText + " is out of range or not finite"};
        case Status::malformed:
            return Error{"WorldMalformed", worldText + " has a malformed subrecord"};
    }
    return Error{"WorldPropertyWriteFailed", worldText};
}

nlohmann::json pointJson(const std::optional<std::array<float, 2>>& point) {
    if (!point) return nlohmann::json(nullptr);
    return nlohmann::json::array({(*point)[0], (*point)[1]});
}

nlohmann::json worldPropertyValues(const fo4::env::WorldspaceData& data) {
    const nlohmann::json none = nullptr;
    return {
        {"Parent", linkJson(data.parent)},
        {"ParentFlags", data.parent_flags ? nlohmann::json(*data.parent_flags) : none},
        {"Climate", linkJson(data.climate)},
        {"Water", linkJson(data.water)},
        {"LightingTemplate", linkJson(data.lighting_template)},
        {"DefaultLandHeight", data.default_land_height ? nlohmann::json(*data.default_land_height) : none},
        {"DefaultWaterHeight", data.default_water_height ? nlohmann::json(*data.default_water_height) : none},
        {"BoundsMin", pointJson(data.bounds_min)},
        {"BoundsMax", pointJson(data.bounds_max)},
        {"Flags", data.flags ? nlohmann::json(*data.flags) : none},
        {"LodWater", linkJson(data.lod_water)},
        {"LodWaterHeight", data.lod_water_height ? nlohmann::json(*data.lod_water_height) : none},
        {"MapUsable", data.map_usable ? nlohmann::json(*data.map_usable) : none},
        {"MapNW", data.map_cells ? nlohmann::json::array({(*data.map_cells)[0], (*data.map_cells)[1]}) : none},
        {"MapSE", data.map_cells ? nlohmann::json::array({(*data.map_cells)[2], (*data.map_cells)[3]}) : none},
        {"MapOffset", data.map_offset ? nlohmann::json(*data.map_offset) : none},
        {"LodMultiplier", data.lod_multiplier ? nlohmann::json(*data.lod_multiplier) : none},
        {"FixedCenter", data.fixed_center ? nlohmann::json(*data.fixed_center) : none},
        {"Music", linkJson(data.music)},
        {"EncounterZone", linkJson(data.encounter_zone)},
        {"Location", linkJson(data.location)},
        {"MapImage", data.map_image ? nlohmann::json(std::string(*data.map_image)) : none},
    };
}

nlohmann::json worldPropertyDescriptorsJson() {
    nlohmann::json descriptors = nlohmann::json::array();
    for (const auto& descriptor : fo4::forms::world_property_descriptors()) {
        using Kind = fo4::forms::WorldPropertyKind;
        const std::string kind = descriptor.kind == Kind::link    ? "link"
                                 : descriptor.kind == Kind::flags ? "flags"
                                 : descriptor.kind == Kind::text  ? "text"
                                                                  : "scalar";
        descriptors.push_back({
            {"name", descriptor.name},
            {"label", descriptor.label},
            {"kind", kind},
            {"minimum", descriptor.minimum},
            {"maximum", descriptor.maximum},
            {"targets", descriptor.targets}
        });
    }
    return descriptors;
}

std::array<float, 2> pointValue(const nlohmann::json& value, const std::string& name) {
    if (!value.is_array() || value.size() != 2) {
        throw std::invalid_argument(name + " must be an [x, y] array");
    }
    return {floatValue(value[0], name), floatValue(value[1], name)};
}

template <typename T, std::size_t N>
std::array<T, N> integerArray(const nlohmann::json& value, const std::string& name, std::int64_t minimum, std::int64_t maximum) {
    if (!value.is_array() || value.size() != N) {
        throw std::invalid_argument(name + " must be an array of " + std::to_string(N) + " integers");
    }
    std::array<T, N> out{};
    for (std::size_t index = 0; index < N; ++index) out[index] = static_cast<T>(integerValue(value[index], name, minimum, maximum));
    return out;
}

fo4::forms::WorldEdit worldEditFromChanges(const nlohmann::json& changes) {
    fo4::forms::WorldEdit edit;
    for (const auto& item : changes.items()) {
        const std::string& name = item.key();
        const auto& value = item.value();
        if (name == "Flags") edit.flags = static_cast<std::uint8_t>(integerValue(value, name, 0, 255));
        else if (name == "ParentFlags") edit.parent_flags = static_cast<std::uint16_t>(integerValue(value, name, 0, 65535));
        else if (name == "Parent") edit.parent = linkValue(value, name);
        else if (name == "Climate") edit.climate = linkValue(value, name);
        else if (name == "Water") edit.water = linkValue(value, name);
        else if (name == "LightingTemplate") edit.lighting_template = linkValue(value, name);
        else if (name == "DefaultLandHeight") edit.default_land_height = floatValue(value, name);
        else if (name == "DefaultWaterHeight") edit.default_water_height = floatValue(value, name);
        else if (name == "BoundsMin") edit.bounds_min = pointValue(value, name);
        else if (name == "BoundsMax") edit.bounds_max = pointValue(value, name);
        else if (name == "LodWater") edit.lod_water = linkValue(value, name);
        else if (name == "LodWaterHeight") edit.lod_water_height = floatValue(value, name);
        else if (name == "MapUsable") edit.map_usable = integerArray<std::int32_t, 2>(value, name, INT32_MIN, INT32_MAX);
        else if (name == "MapNW") edit.map_nw = integerArray<std::int16_t, 2>(value, name, INT16_MIN, INT16_MAX);
        else if (name == "MapSE") edit.map_se = integerArray<std::int16_t, 2>(value, name, INT16_MIN, INT16_MAX);
        else if (name == "FixedCenter") edit.fixed_center = integerArray<std::int16_t, 2>(value, name, INT16_MIN, INT16_MAX);
        else if (name == "LodMultiplier") edit.lod_multiplier = floatValue(value, name);
        else if (name == "MapOffset") {
            if (!value.is_array() || value.size() != 4) throw std::invalid_argument(name + " must be [scale, x, y, z]");
            edit.map_offset = std::array<float, 4>{floatValue(value[0], name), floatValue(value[1], name),
                                                   floatValue(value[2], name), floatValue(value[3], name)};
        }
        else if (name == "Music") edit.music = linkValue(value, name);
        else if (name == "EncounterZone") edit.encounter_zone = linkValue(value, name);
        else if (name == "Location") edit.location = linkValue(value, name);
        else if (name == "MapImage") {
            if (!value.is_string() && !value.is_null()) throw std::invalid_argument(name + " must be a path or null");
            edit.map_image = value.is_null() ? std::string() : value.get<std::string>();
        }
        else throw std::invalid_argument("SetWorldProperties does not edit " + name);
    }
    return edit;
}

nlohmann::json weatherColorRowJson(const fo4::env::WeatherColors& colors, fo4::env::WeatherColorGroup group) {
    nlohmann::json row = nlohmann::json::array();
    for (std::size_t time = 0; time < colors.times; ++time) {
        const auto color = colors.color(group, time);
        if (!color) return nlohmann::json(nullptr);
        row.push_back(nlohmann::json::array({color->red, color->green, color->blue}));
    }
    return row;
}

nlohmann::json weatherSkyJson(const fo4::env::Environment& env,
                              const fo4::env::RecordRef& ref,
                              const fo4::env::ClimateWeather& entry) {
    using Group = fo4::env::WeatherColorGroup;
    const auto data = fo4::env::decode_weather(env, ref);
    const std::array<std::pair<std::string_view, Group>, 7> groups{{
        {"skyUpper", Group::sky_upper}, {"skyLower", Group::sky_lower}, {"horizon", Group::horizon},
        {"ambient", Group::ambient}, {"sunlight", Group::sunlight}, {"fogNear", Group::fog_near},
        {"fogFar", Group::fog_far},
    }};
    nlohmann::json colors = nlohmann::json::object();
    if (data.colors) {
        for (const auto& [name, group] : groups) colors[std::string(name)] = weatherColorRowJson(*data.colors, group);
    }
    nlohmann::json fog = nullptr;
    if (data.fog_distances.size() >= 4) {
        fog = nlohmann::json::array({data.fog_distances[0], data.fog_distances[1], data.fog_distances[2],
                                     data.fog_distances[3]});
    }
    const auto meta = env.metadata(ref);
    return nlohmann::json{
        {"formKey", meta.form_key.to_string()},
        {"editorId", std::string(meta.editor_id.value_or(std::string_view{}))},
        {"chance", entry.chance},
        {"colors", colors},
        {"fog", fog}
    };
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::getWorldProperties(const nlohmann::json& arguments) const {
    const auto worldText = support::stringArgument(arguments, 0);
    if (worldText.empty()) return std::unexpected(Error{"WorldMissing", "Worldspace FormKey is empty"});

    fo4::FormKey key;
    try {
        key = fo4::FormKey::parse(worldText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        const auto* winner = env->winner(key);
        if (winner == nullptr) {
            return std::unexpected(Error{"WorldNotFound", "Worldspace not found: " + key.to_string()});
        }
        if (winner->record->header.flags.is_deleted()) {
            return std::unexpected(Error{"WorldDeleted",
                                         "The winning version of " + key.to_string() + " is deleted"});
        }
        if (winner->record->header.signature != fo4::Signature::from_string("WRLD")) {
            return std::unexpected(Error{"WorldNotAWorld", key.to_string() + " is not a WRLD record"});
        }
        const auto data = fo4::env::decode_worldspace(*env, *winner);
        return nlohmann::json(nlohmann::json{
            {"formKey", key.to_string()},
            {"values", worldPropertyValues(data)},
            {"descriptors", worldPropertyDescriptorsJson()}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"WorldPropertiesReadFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::setWorldProperties(const nlohmann::json& arguments) {
    const auto worldText = support::stringArgument(arguments, 0);
    const auto patchName = support::stringArgument(arguments, 1);
    const auto changes = arguments.is_array() && arguments.size() > 2 ? arguments[2] : nlohmann::json();
    if (worldText.empty() || patchName.empty() || !changes.is_object() || changes.empty()) {
        return std::unexpected(Error{
            "WorldPropertiesArgumentsMissing",
            "SetWorldProperties requires a worldspace FormKey, patch plugin and a nonempty changes object"
        });
    }

    fo4::FormKey key;
    try {
        key = fo4::FormKey::parse(worldText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }
    fo4::forms::WorldEdit edit;
    try {
        edit = worldEditFromChanges(changes);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"WorldPropertyInvalid", error.what()});
    }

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
        const auto result = fo4::forms::edit_world(mutated, *env, key, edit);
        if (const auto error = worldEditError(result, patch->name, key.to_string())) {
            return std::unexpected(*error);
        }
        stageCellEditLocked(*patch, std::move(mutated));
        return nlohmann::json(nlohmann::json{
            {"plugin", patchName},
            {"formKey", key.to_string()},
            {"copiedFrom", result.copied_from}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"WorldPropertyWriteFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::getCellSky(const nlohmann::json& arguments) const {
    const auto cellId = support::stringArgument(arguments, 0);
    if (cellId.empty()) return std::unexpected(Error{"CellMissing", "Cell FormKey or EditorID is empty"});

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        const auto cellKey = fo4::env::resolve_cell_id(*env, cellId);
        const auto summary = cellKey ? fo4::env::describe_cell(*env, *cellKey) : std::nullopt;
        if (!summary) return std::unexpected(Error{"CellNotFound", "Cell not found: " + cellId});

        nlohmann::json weathers = nlohmann::json::array();
        nlohmann::json failed = nlohmann::json::array();
        nlohmann::json timing = nullptr;
        nlohmann::json climateKey = nullptr;
        const auto* world = summary->interior || !summary->worldspace ? nullptr : env->winner(*summary->worldspace);
        const auto* climate = world != nullptr ? fo4::env::resolve_climate(*env, *world) : nullptr;
        if (climate != nullptr) {
            const auto data = fo4::env::decode_climate(*env, *climate);
            climateKey = env->metadata(*climate).form_key.to_string();
            if (data.timing) {
                timing = nlohmann::json{
                    {"sunriseBegin", data.timing->sunrise_begin_hours()},
                    {"sunriseEnd", data.timing->sunrise_end_hours()},
                    {"sunsetBegin", data.timing->sunset_begin_hours()},
                    {"sunsetEnd", data.timing->sunset_end_hours()}
                };
            }
            for (const auto& entry : data.weathers) {
                const auto* weather = env->winner(entry.weather);
                if (weather == nullptr || weather->record->header.flags.is_deleted() ||
                    weather->record->header.signature != fo4::Signature::from_string("WTHR")) {
                    continue;
                }
                try {
                    weathers.push_back(weatherSkyJson(*env, *weather, entry));
                } catch (const std::exception& error) {
                    failed.push_back(nlohmann::json{
                        {"formKey", env->metadata(*weather).form_key.to_string()}, {"error", error.what()}});
                }
            }
        }
        return nlohmann::json(nlohmann::json{
            {"cellFormKey", summary->key.to_string()},
            {"climateFormKey", climateKey},
            {"timing", timing},
            {"weathers", weathers},
            {"failed", failed}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellSkyReadFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
