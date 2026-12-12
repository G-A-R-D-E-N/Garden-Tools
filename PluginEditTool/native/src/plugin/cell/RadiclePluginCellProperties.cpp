#include "RadiclePluginCellArgs.hpp"
#include "../common/RadiclePluginSupport.hpp"

#include <fo4ide/core/Base64.hpp>
#include <fo4ide/core/JsonInt.hpp>

#include <fo4/environment/cell_view.hpp>
#include <fo4/environment/environment.hpp>
#include <fo4/environment/terrain.hpp>
#include <fo4/environment/world.hpp>
#include <fo4/forms/cell.hpp>
#include <fo4/forms/cell_edit.hpp>
#include <fo4/forms/cell_relocate_doors.hpp>
#include <fo4/forms/cell_relocate_nav.hpp>
#include <fo4/forms/land_edit.hpp>
#include <fo4/forms/world_edit.hpp>
#include <fo4/land/heightmap.hpp>
#include <fo4/lod/distant_land.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/core/signature.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <exception>
#include <limits>
#include <optional>
#include <span>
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

std::int32_t int32Value(const nlohmann::json& value, const std::string& name) {
    return static_cast<std::int32_t>(integerValue(value, name,
                                                  std::numeric_limits<std::int32_t>::min(),
                                                  std::numeric_limits<std::int32_t>::max()));
}

std::array<std::uint8_t, 3> colourValue(const nlohmann::json& value, const std::string& name) {
    if (!value.is_array() || value.size() != 3) {
        throw std::invalid_argument(name + " must be an [r, g, b] array");
    }
    std::array<std::uint8_t, 3> colour{};
    for (std::size_t channel = 0; channel < colour.size(); ++channel) {
        colour[channel] = static_cast<std::uint8_t>(integerValue(value[channel], name, 0, 255));
    }
    return colour;
}

std::vector<fo4::FormKey> linkArray(const nlohmann::json& value, const std::string& name) {
    if (!value.is_array()) throw std::invalid_argument(name + " must be an array of FormKeys");
    std::vector<fo4::FormKey> keys;
    for (const auto& item : value) {
        if (!item.is_string()) throw std::invalid_argument(name + " must be an array of FormKeys");
        keys.push_back(fo4::FormKey::parse(item.get<std::string>()));
    }
    return keys;
}

fo4::forms::CellLightingEdit& lightingEdit(fo4::forms::CellEdit& edit) {
    if (!edit.lighting) edit.lighting.emplace();
    return *edit.lighting;
}

fo4::forms::CellEdit cellEditFromChanges(const nlohmann::json& changes) {
    fo4::forms::CellEdit edit;
    for (const auto& item : changes.items()) {
        const std::string& name = item.key();
        const auto& value = item.value();
        if (name == "Flags") edit.flags = static_cast<std::uint16_t>(integerValue(value, name, 0, 65535));
        else if (name == "LightingAmbient") lightingEdit(edit).ambient = colourValue(value, name);
        else if (name == "LightingDirectional") lightingEdit(edit).directional = colourValue(value, name);
        else if (name == "LightingFogNearColor") lightingEdit(edit).fog_near_color = colourValue(value, name);
        else if (name == "LightingFogNear") lightingEdit(edit).fog_near = floatValue(value, name);
        else if (name == "LightingFogFar") lightingEdit(edit).fog_far = floatValue(value, name);
        else if (name == "LightingDirectionalRotationXY") lightingEdit(edit).directional_rotation_xy = int32Value(value, name);
        else if (name == "LightingDirectionalRotationZ") lightingEdit(edit).directional_rotation_z = int32Value(value, name);
        else if (name == "LightingDirectionalFade") lightingEdit(edit).directional_fade = floatValue(value, name);
        else if (name == "LightingFogClipDistance") lightingEdit(edit).fog_clip_distance = floatValue(value, name);
        else if (name == "LightingFogPower") lightingEdit(edit).fog_power = floatValue(value, name);
        else if (name == "LightingTemplate") edit.lighting_template = linkValue(value, name);
        else if (name == "WaterHeight") edit.water_height = floatValue(value, name);
        else if (name == "Water") edit.water = linkValue(value, name);
        else if (name == "ImageSpace") edit.image_space = linkValue(value, name);
        else if (name == "EncounterZone") edit.encounter_zone = linkValue(value, name);
        else if (name == "Location") edit.location = linkValue(value, name);
        else if (name == "AcousticSpace") edit.acoustic_space = linkValue(value, name);
        else if (name == "MusicType") edit.music_type = linkValue(value, name);
        else if (name == "SkyWeatherRegion") edit.sky_weather_region = linkValue(value, name);
        else if (name == "GodRays") edit.god_rays = linkValue(value, name);
        else if (name == "LockList") edit.lock_list = linkValue(value, name);
        else if (name == "Owner") edit.owner = linkValue(value, name);
        else if (name == "OwnerRank") edit.owner_rank = int32Value(value, name);
        else if (name == "Regions") edit.regions = linkArray(value, name);
        else if (name == "RecordFlags") edit.record_flags = static_cast<std::uint32_t>(integerValue(value, name, 0, 4294967295LL));
        else if (name == "LightingFogFarColor") lightingEdit(edit).fog_far_color = colourValue(value, name);
        else if (name == "LightingFogMax") lightingEdit(edit).fog_max = floatValue(value, name);
        else if (name == "LightingLightFadeBegin") lightingEdit(edit).light_fade_begin = floatValue(value, name);
        else if (name == "LightingLightFadeEnd") lightingEdit(edit).light_fade_end = floatValue(value, name);
        else if (name == "LightingInherits") lightingEdit(edit).inherits = static_cast<std::uint32_t>(integerValue(value, name, 0, 4294967295LL));
        else if (name == "ExteriorLodWorldspace") edit.exterior_lod_worldspace = linkValue(value, name);
        else if (name == "ExteriorLodOffsetX") edit.exterior_lod_x = floatValue(value, name);
        else if (name == "ExteriorLodOffsetY") edit.exterior_lod_y = floatValue(value, name);
        else if (name == "ExteriorLodOffsetZ") edit.exterior_lod_z = floatValue(value, name);
        else if (name == "EditorId") {
            if (!value.is_string()) throw std::invalid_argument("EditorId must be a string");
            edit.editor_id = value.get<std::string>();
        }
        else throw std::invalid_argument("SetCellProperties does not edit " + name);
    }
    return edit;
}

std::optional<Error> cellEditError(const fo4::forms::CellEditResult& result,
                                   std::string_view patchName,
                                   const std::string& cellText) {
    using Status = fo4::forms::CellEditStatus;
    switch (result.status) {
        case Status::edited:
            return std::nullopt;
        case Status::cell_missing:
            return Error{"CellNotFound", "Cell is not present in " + std::string(patchName) + ": " + cellText};
        case Status::cell_deleted:
            return Error{"CellDeleted", "The winning version of " + cellText + " is deleted"};
        case Status::not_a_cell:
            return Error{"CellNotACell", cellText + " is not a CELL record"};
        case Status::target_missing:
            return Error{"CellTargetMissing", "A link target of " + cellText + " is not in the load order"};
        case Status::target_type_not_allowed:
            return Error{"CellTargetTypeNotAllowed", "A link target of " + cellText + " has the wrong record type"};
        case Status::target_not_master:
            return Error{"CellTargetNotMaster",
                         "A link target of " + cellText + " must be in the patch or one of its masters"};
        case Status::interior_flag_locked:
            return Error{"CellInteriorFlagLocked", "The interior flag of " + cellText + " cannot change"};
        case Status::invalid_value:
            return Error{"CellPropertyInvalid", "A value for " + cellText + " is out of range, not finite, or an editor ID that is empty or already used by another cell in the patch"};
        case Status::malformed:
            return Error{"CellMalformed", cellText + " has a malformed subrecord"};
    }
    return Error{"CellPropertyWriteFailed", cellText};
}

nlohmann::json colourJson(const fo4::env::ByteColor& colour) {
    return nlohmann::json::array({colour.red, colour.green, colour.blue});
}

nlohmann::json linkJson(const std::optional<fo4::FormKey>& key) {
    return key ? nlohmann::json(key->to_string()) : nlohmann::json(nullptr);
}

constexpr float k_no_water_height = 2147483648.0f;

nlohmann::json waterHeightJson(const std::optional<float>& height) {
    if (!height || !(*height < k_no_water_height)) return nullptr;
    return nlohmann::json(*height);
}

nlohmann::json cellPropertyValues(const fo4::env::CellData& data, std::uint32_t recordFlags) {
    const auto* lighting = data.lighting ? &*data.lighting : nullptr;
    const nlohmann::json none = nullptr;
    nlohmann::json regions = nlohmann::json::array();
    for (const auto& region : data.regions) regions.push_back(region.to_string());
    return {
        {"Flags", data.flags ? nlohmann::json(*data.flags) : none},
        {"LightingAmbient", lighting ? colourJson(lighting->ambient) : none},
        {"LightingDirectional", lighting ? colourJson(lighting->directional) : none},
        {"LightingFogNearColor", lighting ? colourJson(lighting->fog_near_color) : none},
        {"LightingFogNear", lighting ? nlohmann::json(lighting->fog_near) : none},
        {"LightingFogFar", lighting ? nlohmann::json(lighting->fog_far) : none},
        {"LightingDirectionalRotationXY", lighting ? nlohmann::json(lighting->directional_rotation_xy) : none},
        {"LightingDirectionalRotationZ", lighting ? nlohmann::json(lighting->directional_rotation_z) : none},
        {"LightingDirectionalFade", lighting ? nlohmann::json(lighting->directional_fade) : none},
        {"LightingFogClipDistance", lighting ? nlohmann::json(lighting->fog_clip_distance) : none},
        {"LightingFogPower", lighting ? nlohmann::json(lighting->fog_power) : none},
        {"LightingFogFarColor", lighting && lighting->fog_far_color ? colourJson(*lighting->fog_far_color) : none},
        {"LightingFogMax", lighting && lighting->fog_max ? nlohmann::json(*lighting->fog_max) : none},
        {"LightingLightFadeBegin", lighting && lighting->light_fade_begin ? nlohmann::json(*lighting->light_fade_begin) : none},
        {"LightingLightFadeEnd", lighting && lighting->light_fade_end ? nlohmann::json(*lighting->light_fade_end) : none},
        {"LightingInherits", lighting && lighting->inherits ? nlohmann::json(*lighting->inherits) : none},
        {"LightingTemplate", linkJson(data.lighting_template)},
        {"WaterHeight", waterHeightJson(data.water_height)},
        {"Water", linkJson(data.water)},
        {"ImageSpace", linkJson(data.image_space)},
        {"EncounterZone", linkJson(data.encounter_zone)},
        {"Location", linkJson(data.location)},
        {"AcousticSpace", linkJson(data.acoustic_space)},
        {"MusicType", linkJson(data.music_type)},
        {"SkyWeatherRegion", linkJson(data.sky_weather_region)},
        {"GodRays", linkJson(data.god_rays)},
        {"LockList", linkJson(data.lock_list)},
        {"Owner", linkJson(data.owner)},
        {"OwnerRank", data.owner_rank ? nlohmann::json(*data.owner_rank) : none},
        {"Regions", std::move(regions)},
        {"RecordFlags", recordFlags},
        {"ExteriorLodWorldspace", data.exterior_lod ? linkJson(data.exterior_lod->worldspace) : none},
        {"ExteriorLodOffsetX", data.exterior_lod ? nlohmann::json(data.exterior_lod->offset[0]) : none},
        {"ExteriorLodOffsetY", data.exterior_lod ? nlohmann::json(data.exterior_lod->offset[1]) : none},
        {"ExteriorLodOffsetZ", data.exterior_lod ? nlohmann::json(data.exterior_lod->offset[2]) : none},
    };
}

std::string kindName(fo4::forms::CellPropertyKind kind) {
    switch (kind) {
        case fo4::forms::CellPropertyKind::scalar:
            return "scalar";
        case fo4::forms::CellPropertyKind::link:
            return "link";
        case fo4::forms::CellPropertyKind::colour:
            return "colour";
        case fo4::forms::CellPropertyKind::flags:
            return "flags";
    }
    return "scalar";
}

std::optional<Error> cellRelocateError(const fo4::forms::CellRelocateResult& result,
                                       std::string_view patchName,
                                       const std::string& cellText) {
    using Status = fo4::forms::CellRelocateStatus;
    switch (result.status) {
        case Status::relocated:
        case Status::unchanged:
            return std::nullopt;
        case Status::cell_missing:
            return Error{"CellNotFound", "Cell is not present in " + std::string(patchName) + ": " + cellText};
        case Status::cell_deleted:
            return Error{"CellDeleted", "The winning version of " + cellText + " is deleted"};
        case Status::not_a_cell:
            return Error{"CellRelocateNotACell", cellText + " is not a CELL"};
        case Status::not_exterior:
            return Error{"CellRelocateNotExterior", "Only an exterior cell has a grid coordinate: " + cellText};
        case Status::persistent_cell:
            return Error{"CellRelocatePersistentCell",
                         "The persistent exterior cell of a worldspace cannot be moved: " + cellText};
        case Status::invalid_coordinate:
            return Error{"CellRelocateInvalidCoordinate", "Grid coordinates run from -110 to 110"};
        case Status::destination_occupied:
            return Error{"CellRelocateDestinationOccupied", "An exterior cell already occupies that grid coordinate"};
        case Status::malformed:
            return Error{"CellRelocateMalformed", "The exterior cell hierarchy of " + cellText + " is malformed"};
    }
    return Error{"CellRelocateFailed", cellText};
}

std::optional<Error> cellTeleportError(const fo4::forms::TeleportTranslateResult& result,
                                       const std::string& cellText) {
    using Status = fo4::forms::TeleportTranslateStatus;
    switch (result.status) {
        case Status::translated:
            return std::nullopt;
        case Status::cell_missing:
            return Error{"CellNotFound", "Cell is not present after the move: " + cellText};
        case Status::malformed:
            return Error{"CellRelocateTeleportMalformed",
                         "A teleport door that targets " + cellText + " has an XTEL that cannot be translated"};
        case Status::copy_failed:
            return Error{"CellRelocateTeleportCopyFailed",
                         "A teleport door that targets " + cellText + " could not be copied into the patch"};
    }
    return Error{"CellRelocateFailed", cellText};
}

std::optional<Error> cellLandError(const fo4::forms::LandEditResult& result,
                                   std::string_view patchName,
                                   const std::string& cellText) {
    using Status = fo4::forms::LandEditStatus;
    switch (result.status) {
        case Status::edited:
            return std::nullopt;
        case Status::cell_missing:
            return Error{"CellNotFound", "Cell is not present in " + std::string(patchName) + ": " + cellText};
        case Status::cell_deleted:
            return Error{"CellDeleted", "The winning version of " + cellText + " is deleted"};
        case Status::not_a_cell:
            return Error{"CellLandNotACell", cellText + " is not a CELL record"};
        case Status::land_missing:
            return Error{"CellLandMissing", cellText + " has no LAND landscape record"};
        case Status::malformed:
            return Error{"CellLandMalformed", "The LAND of " + cellText + " has a malformed VHGT subrecord"};
        case Status::invalid_value:
            return Error{"CellLandInvalid", "A terrain height for " + cellText + " cannot be encoded"};
        case Status::texture_invalid:
        case Status::texture_limit:
            return Error{"CellLandWriteFailed", "A texture edit is not a height edit: " + cellText};
    }
    return Error{"CellLandWriteFailed", cellText};
}

std::optional<Error> cellLandReadStatus(const fo4::env::Environment& environment,
                                        const fo4::FormKey& key) {
    const auto versions = environment.versions(key);
    const fo4::env::RecordRef* winner = nullptr;
    for (const auto& version : versions) {
        if (version.record->header.signature == fo4::Signature::from_string("CELL")) winner = &version;
    }
    if (winner == nullptr) {
        return versions.empty()
                   ? Error{"CellNotFound", "Cell is not present in the load order: " + key.to_string()}
                   : Error{"CellLandNotACell", key.to_string() + " is not a CELL record"};
    }
    if (winner->record->header.flags.is_deleted()) {
        return Error{"CellDeleted", "The winning version of " + key.to_string() + " is deleted"};
    }
    return std::nullopt;
}

nlohmann::json cellPropertyDescriptorsJson() {
    nlohmann::json descriptors = nlohmann::json::array();
    for (const auto& descriptor : fo4::forms::cell_property_descriptors()) {
        descriptors.push_back({
            {"name", descriptor.name},
            {"label", descriptor.label},
            {"kind", kindName(descriptor.kind)},
            {"minimum", descriptor.minimum},
            {"maximum", descriptor.maximum},
            {"multiple", descriptor.multiple},
            {"targets", descriptor.targets}
        });
    }
    return descriptors;
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::getCellProperties(const nlohmann::json& arguments) const {
    const auto cellId = support::stringArgument(arguments, 0);
    if (cellId.empty()) {
        return std::unexpected(Error{"CellMissing", "Cell FormKey or EditorID is empty"});
    }

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        const auto key = fo4::env::resolve_cell_id(*env, cellId);
        const auto summary = key ? fo4::env::describe_cell(*env, *key) : std::nullopt;
        if (!summary) {
            return std::unexpected(Error{"CellNotFound", "Cell not found: " + cellId});
        }
        const auto* winner = env->winner(summary->key);
        if (winner == nullptr) {
            return std::unexpected(Error{"CellNotFound", "Cell has no winning record: " + cellId});
        }
        const auto data = fo4::env::decode_cell(*env, *winner);
        return nlohmann::json(nlohmann::json{
            {"cellFormKey", summary->key.to_string()},
            {"cellEditorId", summary->editor_id},
            {"values", cellPropertyValues(data, winner->record->header.flags.value())},
            {"descriptors", cellPropertyDescriptorsJson()},
            {"gridX", data.grid ? nlohmann::json(data.grid->x) : nlohmann::json(nullptr)},
            {"gridY", data.grid ? nlohmann::json(data.grid->y) : nlohmann::json(nullptr)}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellPropertiesReadFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::setCellProperties(const nlohmann::json& arguments) {
    const auto cellText = support::stringArgument(arguments, 0);
    const auto patchName = support::stringArgument(arguments, 1);
    const auto changes = arguments.is_array() && arguments.size() > 2 ? arguments[2] : nlohmann::json();
    if (cellText.empty() || patchName.empty() || !changes.is_object() || changes.empty()) {
        return std::unexpected(Error{
            "CellPropertiesArgumentsMissing",
            "SetCellProperties requires a cell FormKey, patch plugin and a nonempty changes object"
        });
    }

    fo4::FormKey key;
    try {
        key = fo4::FormKey::parse(cellText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }
    fo4::forms::CellEdit edit;
    try {
        edit = cellEditFromChanges(changes);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellPropertyInvalid", error.what()});
    }

    OpLock lock(*this, OpLock::Mode::Write, {patchName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{
            "TargetPluginNotLoaded",
            "Patch plugin is not loaded yet: " + patchName
        });
    }
    if (auto guard = writeGuard(*patch); guard.has_value()) return std::unexpected(*guard);

    try {
        const auto result = setCellPropertiesLocked(*patch, key, edit);
        if (!result) return std::unexpected(result.error());
        return nlohmann::json(nlohmann::json{
            {"plugin", patchName},
            {"formKey", key.to_string()},
            {"copiedFrom", result->copied_from}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellPropertyWriteFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::moveCellToGrid(const nlohmann::json& arguments) {
    const auto cellText = support::stringArgument(arguments, 0);
    const auto patchName = support::stringArgument(arguments, 1);
    const auto gridX = arguments.is_array() && arguments.size() > 2
                           ? core::jsonInt(arguments[2])
                           : std::nullopt;
    const auto gridY = arguments.is_array() && arguments.size() > 3
                           ? core::jsonInt(arguments[3])
                           : std::nullopt;
    if (cellText.empty() || patchName.empty() || !gridX || !gridY) {
        return std::unexpected(Error{
            "CellRelocateArgumentsMissing",
            "MoveCellToGrid requires a cell FormKey, patch plugin and integer grid X and Y"
        });
    }
    const auto targetGridX = gridX.value_or(0);
    const auto targetGridY = gridY.value_or(0);

    fo4::FormKey key;
    try {
        key = fo4::FormKey::parse(cellText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }

    OpLock lock(*this, OpLock::Mode::Write, {patchName});
    auto* patch = findPlugin(patchName);
    if (patch == nullptr) {
        return std::unexpected(Error{"TargetPluginNotLoaded", "Patch plugin is not loaded yet: " + patchName});
    }
    if (auto guard = writeGuard(*patch); guard.has_value()) return std::unexpected(*guard);

    try {
        CommitScope commit;
        auto mutated = patch->plugin;
        if (fo4::find_record(mutated, key) == nullptr) {
            const auto env = borrowedEnvironment();
            if (env == nullptr) {
                return std::unexpected(Error{"EnvironmentNotLoaded", "No environment is loaded"});
            }
            const auto* winner = env->winner(key);
            if (winner == nullptr) {
                return std::unexpected(Error{"CellNotFound", "Cell not found: " + key.to_string()});
            }
            if (winner->record->header.flags.is_deleted()) {
                return std::unexpected(Error{"CellDeleted",
                                             "The winning version of " + key.to_string() + " is deleted"});
            }
            if (winner->record->header.signature != fo4::Signature::from_string("CELL")) {
                return std::unexpected(Error{"CellRelocateNotACell", key.to_string() + " is not a CELL"});
            }
            const auto copied = fo4::forms::copy_cell_as_override(
                mutated, env->plugin(winner->plugin), key);
            if (copied != fo4::forms::CellOverrideStatus::inserted) {
                return std::unexpected(Error{"CellRelocateCopyFailed",
                                             "Could not copy " + key.to_string() + " into " + patch->name});
            }
        }
        if (const auto env = borrowedEnvironment()) {
            const auto summary = fo4::env::describe_cell(*env, key);
            if (summary && summary->worldspace) {
                const auto occupants = fo4::env::find_cells_at_grid(*env, *summary->worldspace,
                                                                    static_cast<std::int32_t>(targetGridX),
                                                                    static_cast<std::int32_t>(targetGridY));
                if (std::any_of(occupants.begin(), occupants.end(),
                                [&key](const fo4::FormKey& other) { return other != key; })) {
                    return std::unexpected(Error{"CellRelocateDestinationOccupied",
                                                 "An exterior cell already occupies that grid coordinate"});
                }
            }
        }
        std::optional<std::pair<std::int32_t, std::int32_t>> previousGrid;
        try {
            if (const auto* before = fo4::find_record(mutated, key)) previousGrid = fo4::forms::cell_grid(*before);
        } catch (const std::exception&) {
        }
        const auto result = fo4::forms::relocate_exterior_cell(mutated, key,
                                                               static_cast<std::int32_t>(targetGridX),
                                                               static_cast<std::int32_t>(targetGridY));
        if (const auto error = cellRelocateError(result, patch->name, key.to_string())) {
            return std::unexpected(*error);
        }
        std::size_t teleportsUpdated = 0;
        std::size_t navigationLinksRemoved = 0;
        std::size_t stalePreferredPaths = 0;
        if (result.status == fo4::forms::CellRelocateStatus::relocated) {
            if (previousGrid) {
                const auto env = borrowedEnvironment();
                const fo4::env::Environment noEnvironment{};
                const auto teleports = fo4::forms::translate_incoming_teleports(
                    mutated, env != nullptr ? *env : noEnvironment, key,
                    static_cast<std::int32_t>(targetGridX) - previousGrid->first,
                    static_cast<std::int32_t>(targetGridY) - previousGrid->second);
                if (const auto error = cellTeleportError(teleports, key.to_string())) {
                    return std::unexpected(*error);
                }
                teleportsUpdated = teleports.updated;
                const auto navigation = fo4::forms::relocate_cell_navigation(
                    mutated, env != nullptr ? *env : noEnvironment, key, previousGrid->first, previousGrid->second,
                    static_cast<std::int32_t>(targetGridX), static_cast<std::int32_t>(targetGridY));
                if (navigation.status != fo4::forms::CellNavigationStatus::updated &&
                    navigation.status != fo4::forms::CellNavigationStatus::unchanged) {
                    return std::unexpected(Error{"CellRelocateNavigationFailed", navigation.message});
                }
                navigationLinksRemoved = navigation.links_removed + navigation.back_links_removed;
                stalePreferredPaths = navigation.stale_preferred_paths;
            }
            stageCellEditLocked(*patch, std::move(mutated));
        }
        return nlohmann::json(nlohmann::json{
            {"plugin", patchName},
            {"formKey", key.to_string()},
            {"gridX", targetGridX},
            {"gridY", targetGridY},
            {"changed", result.status == fo4::forms::CellRelocateStatus::relocated},
            {"teleportsUpdated", teleportsUpdated},
            {"navigationLinksRemoved", navigationLinksRemoved},
            {"stalePreferredPaths", stalePreferredPaths}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellRelocateFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::getCellLand(const nlohmann::json& arguments) const {
    const auto cellText = support::stringArgument(arguments, 0);
    if (cellText.empty()) return std::unexpected(Error{"CellMissing", "Cell FormKey is empty"});

    fo4::FormKey key;
    try {
        key = fo4::FormKey::parse(cellText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        if (const auto error = cellLandReadStatus(*env, key)) return std::unexpected(*error);
        const auto* land = env->cell_landscape(key);
        if (land == nullptr) {
            return std::unexpected(Error{"CellLandMissing", key.to_string() + " has no LAND landscape record"});
        }
        std::optional<fo4::env::LandHeightGrid> grid;
        try {
            grid = fo4::env::decode_land_heights(fo4::env::decode_landscape(*env, *land));
        } catch (const std::exception&) {
            return std::unexpected(Error{"CellLandMalformed",
                                         "The LAND of " + key.to_string() + " has a malformed VHGT subrecord"});
        }
        if (!grid) {
            return std::unexpected(Error{"CellLandMalformed",
                                         "The LAND of " + key.to_string() + " has a malformed VHGT subrecord"});
        }
        nlohmann::json heights = nlohmann::json::array();
        for (const auto height : grid->heights) heights.push_back(height);
        return nlohmann::json(nlohmann::json{
            {"cellFormKey", key.to_string()},
            {"landFormKey", land->record->form_key.to_string()},
            {"width", fo4::land::k_heightmap_side},
            {"height", fo4::land::k_heightmap_side},
            {"offset", grid->base},
            {"heights", std::move(heights)}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellLandReadFailed", error.what()});
    }
}

namespace {

constexpr int k_world_terrain_max_radius = 4;
constexpr int k_world_terrain_default_layers = 4;

std::optional<int> optionalIntArgument(const nlohmann::json& arguments, std::size_t index) {
    return arguments.is_array() && arguments.size() > index ? core::jsonInt(arguments[index]) : std::nullopt;
}

std::string floatsBase64(std::span<const float> values) {
    std::vector<std::byte> bytes(values.size_bytes());
    std::memcpy(bytes.data(), values.data(), bytes.size());
    return core::encodeBase64(bytes);
}

std::string weightsBase64(std::span<const float> weights) {
    std::vector<std::byte> bytes;
    bytes.reserve(weights.size());
    for (const auto weight : weights) {
        bytes.push_back(static_cast<std::byte>(std::lround(std::clamp(weight, 0.0f, 1.0f) * 255.0f)));
    }
    return core::encodeBase64(bytes);
}

nlohmann::json cellTerrainJson(const fo4::env::CellTerrain& terrain) {
    nlohmann::json layers = nlohmann::json::array();
    for (const auto& layer : terrain.layers) {
        layers.push_back({{"diffuse", layer.diffuse}, {"weights", weightsBase64(layer.weights)}});
    }
    return {
        {"gridX", terrain.grid_x},
        {"gridY", terrain.grid_y},
        {"cellFormKey", terrain.cell.to_string()},
        {"heights", floatsBase64(terrain.heights.heights)},
        {"colors", terrain.colors.empty() ? nlohmann::json(nullptr) : nlohmann::json(core::encodeBase64(terrain.colors))},
        {"layers", std::move(layers)}
    };
}

}

Result<nlohmann::json> RadiclePluginBackend::getWorldTerrain(const nlohmann::json& arguments) const {
    const auto worldId = support::stringArgument(arguments, 0);
    const auto centerX = optionalIntArgument(arguments, 1);
    const auto centerY = optionalIntArgument(arguments, 2);
    const auto radius = optionalIntArgument(arguments, 3);
    if (worldId.empty() || !centerX || !centerY || !radius) {
        return std::unexpected(Error{
            "WorldTerrainArgumentsMissing",
            "GetWorldTerrain requires a worldspace, integer grid X and Y and a radius"
        });
    }
    if (*radius < 0 || *radius > k_world_terrain_max_radius) {
        return std::unexpected(Error{
            "WorldTerrainRadiusInvalid",
            "GetWorldTerrain radius must be 0 to " + std::to_string(k_world_terrain_max_radius)
        });
    }
    const auto maxLayers = std::clamp(optionalIntArgument(arguments, 4).value_or(k_world_terrain_default_layers), 1,
                                      static_cast<int>(fo4::env::k_cell_terrain_max_layers));

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        const auto worldKey = fo4::env::resolve_worldspace_id(*env, worldId);
        if (!worldKey) return std::unexpected(Error{"WorldNotFound", "Worldspace not found: " + worldId});
        nlohmann::json cells = nlohmann::json::array();
        std::size_t malformed = 0;
        for (int y = *centerY - *radius; y <= *centerY + *radius; ++y) {
            for (int x = *centerX - *radius; x <= *centerX + *radius; ++x) {
                try {
                    const auto terrain = fo4::env::describe_cell_terrain(*env, *worldKey, x, y,
                                                                         static_cast<std::size_t>(maxLayers));
                    if (terrain) cells.push_back(cellTerrainJson(*terrain));
                } catch (const fo4::env::WorldDecodeError&) {
                    ++malformed;
                }
            }
        }
        return nlohmann::json(nlohmann::json{
            {"worldspace", worldKey->to_string()},
            {"centerX", *centerX},
            {"centerY", *centerY},
            {"radius", *radius},
            {"malformedCells", malformed},
            {"cells", std::move(cells)}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"WorldTerrainReadFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::getDistantLand(const nlohmann::json& arguments) const {
    const auto worldId = support::stringArgument(arguments, 0);
    const auto level = optionalIntArgument(arguments, 1);
    const auto originX = optionalIntArgument(arguments, 2);
    const auto originY = optionalIntArgument(arguments, 3);
    if (worldId.empty() || !level || !originX || !originY) {
        return std::unexpected(Error{
            "DistantLandArgumentsMissing",
            "GetDistantLand requires a worldspace, a level and the integer grid X and Y of the tile's corner cell"
        });
    }
    if (!fo4::lod::is_distant_land_level(*level)) {
        return std::unexpected(Error{"DistantLandLevelInvalid", "GetDistantLand level must be 4 or 8"});
    }

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        const auto worldKey = fo4::env::resolve_worldspace_id(*env, worldId);
        if (!worldKey) return std::unexpected(Error{"WorldNotFound", "Worldspace not found: " + worldId});
        nlohmann::json out{
            {"worldspace", worldKey->to_string()},
            {"level", *level},
            {"originX", *originX},
            {"originY", *originY},
            {"landCells", 0},
            {"malformedCells", 0}
        };
        const auto tile = fo4::lod::describe_distant_land_tile(*env, *worldKey, *level, *originX, *originY);
        if (tile) {
            out["landCells"] = tile->land_cells;
            out["malformedCells"] = tile->malformed_cells;
        }
        if (tile && tile->land_cells > 0) {
            out["side"] = tile->side;
            out["heights"] = floatsBase64(tile->heights);
            out["colors"] = core::encodeBase64(std::as_bytes(std::span<const std::uint8_t>(tile->colors)));
            out["texture"] = tile->texture;
        }
        return nlohmann::json(out.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"DistantLandReadFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::setCellLand(const nlohmann::json& arguments) {
    const auto cellText = support::stringArgument(arguments, 0);
    const auto patchName = support::stringArgument(arguments, 1);
    auto heights = arguments.is_array() && arguments.size() > 2 ? arguments[2] : nlohmann::json();
    if (heights.is_string()) {
        try {
            heights = nlohmann::json::parse(heights.get<std::string>());
        } catch (const std::exception& error) {
            return std::unexpected(Error{"CellLandInvalid", std::string("heights_json is not valid JSON: ") + error.what()});
        }
    }
    if (cellText.empty() || patchName.empty() || !heights.is_array()) {
        return std::unexpected(Error{
            "CellLandArgumentsMissing",
            "SetCellLand requires a cell FormKey, patch plugin and a heights array"
        });
    }
    if (heights.size() != fo4::land::k_heightmap_vertices) {
        return std::unexpected(Error{
            "CellLandInvalid",
            "SetCellLand needs exactly " + std::to_string(fo4::land::k_heightmap_vertices) + " heights, not " +
                std::to_string(heights.size())
        });
    }

    std::vector<float> values;
    values.reserve(heights.size());
    try {
        for (const auto& height : heights) values.push_back(floatValue(height, "height"));
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellLandInvalid", error.what()});
    }

    fo4::FormKey key;
    try {
        key = fo4::FormKey::parse(cellText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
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
        const auto result = fo4::forms::edit_land_heights(mutated, *env, key, values);
        if (const auto error = cellLandError(result, patch->name, key.to_string())) {
            return std::unexpected(*error);
        }
        stageCellEditLocked(*patch, std::move(mutated));
        return nlohmann::json(nlohmann::json{
            {"plugin", patchName},
            {"formKey", key.to_string()},
            {"copiedFrom", result.copied_from}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellLandWriteFailed", error.what()});
    }
}

Result<fo4::forms::CellEditResult> RadiclePluginBackend::setCellPropertiesLocked(
    LoadedPlugin& patch, const fo4::FormKey& key, const fo4::forms::CellEdit& edit) {
    CommitScope commit;
    const auto env = borrowedEnvironment();
    auto mutated = patch.plugin;
    const auto result = fo4::forms::edit_cell(mutated, *env, key, edit);
    if (const auto error = cellEditError(result, patch.name, key.to_string())) return std::unexpected(*error);
    stageCellEditLocked(patch, std::move(mutated));
    return result;
}

}  // namespace fo4ide::plugin
