#include "RadiclePluginCellArgs.hpp"
#include "../common/RadiclePluginSupport.hpp"

#include <fo4/environment/environment.hpp>
#include <fo4/environment/terrain.hpp>
#include <fo4/forms/land_edit.hpp>
#include <fo4/plugin_core/reader.hpp>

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
namespace forms = fo4::forms;

forms::LandPaint paintFromJson(const nlohmann::json& value) {
    if (!value.is_object()) throw std::invalid_argument("paint must be an object");
    forms::LandPaint paint;
    if (const auto colors = value.find("colors"); colors != value.end() && !colors->is_null()) {
        if (!colors->is_array()) throw std::invalid_argument("colors must be an array of bytes");
        std::vector<std::byte> bytes;
        bytes.reserve(colors->size());
        for (const auto& item : *colors) bytes.push_back(static_cast<std::byte>(integerValue(item, "colors", 0, 255)));
        paint.colors = std::move(bytes);
    }
    if (const auto layers = value.find("layers"); layers != value.end() && !layers->is_null()) {
        if (!layers->is_array()) throw std::invalid_argument("layers must be an array");
        std::vector<forms::LandPaintLayer> out;
        for (const auto& item : *layers) {
            if (!item.is_object()) throw std::invalid_argument("a layer must be an object");
            forms::LandPaintLayer layer;
            const auto texture = item.find("texture");
            if (texture == item.end()) throw std::invalid_argument("a layer needs a texture FormKey or null");
            if (const auto link = linkValue(*texture, "texture")) layer.texture = *link;
            layer.quadrant = static_cast<std::uint8_t>(integerValue(item.value("quadrant", nlohmann::json()), "quadrant", 0, 3));
            layer.base = item.value("base", false);
            if (!layer.base) layer.layer = static_cast<std::uint16_t>(integerValue(item.value("layer", nlohmann::json(0)), "layer", 0, 65534));
            if (const auto alpha = item.find("alpha"); alpha != item.end() && !alpha->is_null()) {
                if (!alpha->is_array()) throw std::invalid_argument("alpha must be an array");
                for (const auto& cell : *alpha) layer.alpha.push_back(floatValue(cell, "alpha"));
            }
            out.push_back(std::move(layer));
        }
        paint.layers = std::move(out);
    }
    return paint;
}

std::optional<Error> landPaintError(const forms::LandEditResult& result, std::string_view patchName,
                                    const std::string& cellText) {
    using Status = forms::LandEditStatus;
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
            return Error{"CellLandMalformed", "The LAND of " + cellText + " has a malformed subrecord layout"};
        case Status::invalid_value:
            return Error{"CellLandInvalid", "A vertex colour or texture alpha for " + cellText + " is out of range"};
        case Status::texture_invalid:
            return Error{"CellLandTextureInvalid", "A landscape texture for " + cellText + " is not an LTEX record"};
        case Status::texture_limit:
            return Error{"CellLandTextureLimit",
                         "A quadrant of " + cellText + " would have more than " +
                             std::to_string(forms::k_land_texture_limit) + " textures"};
    }
    return Error{"CellLandWriteFailed", cellText};
}

}  // namespace

Result<nlohmann::json> RadiclePluginBackend::getLandTextureDiffuse(const nlohmann::json& arguments) const {
    const auto textureText = support::stringArgument(arguments, 0);
    const auto parsed = support::formKeyArgument(textureText);
    if (!parsed) return std::unexpected(parsed.error());
    const auto& key = *parsed;

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        const auto diffuse = fo4::env::landscape_texture_diffuse(*env, key);
        return nlohmann::json(nlohmann::json{
            {"texture", key.to_string()},
            {"diffuse", diffuse ? std::string(*diffuse) : std::string()}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellLandReadFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::getCellLandPaint(const nlohmann::json& arguments) const {
    const auto cellText = support::stringArgument(arguments, 0);
    if (cellText.empty()) return std::unexpected(Error{"CellMissing", "Cell FormKey is empty"});
    const auto parsed = support::formKeyArgument(cellText);
    if (!parsed) return std::unexpected(parsed.error());
    const auto& key = *parsed;

    OpLock lock(*this, OpLock::Mode::Read);
    try {
        const auto env = borrowedEnvironment();
        const auto* land = env->cell_landscape(key);
        if (land == nullptr) {
            return std::unexpected(Error{"CellLandMissing", key.to_string() + " has no LAND landscape record"});
        }
        const auto data = fo4::env::decode_landscape(*env, *land);
        nlohmann::json colors = nlohmann::json::array();
        for (const auto byte : data.colors) colors.push_back(std::to_integer<int>(byte));
        nlohmann::json layers = nlohmann::json::array();
        for (const auto& layer : fo4::env::decode_land_layers(data)) {
            nlohmann::json item{{"base", layer.base}, {"quadrant", layer.quadrant}, {"layer", layer.layer},
                                {"texture", nullptr}, {"textureName", ""}, {"alpha", nullptr}};
            if (layer.texture) {
                item["texture"] = layer.texture->to_string();
                if (const auto* texture = env->winner(*layer.texture)) {
                    item["textureName"] = fo4::editor_id_of(*texture->record).value_or(std::string());
                }
            }
            if (layer.alpha) {
                nlohmann::json alpha = nlohmann::json::array();
                for (const auto value : *layer.alpha) alpha.push_back(value);
                item["alpha"] = std::move(alpha);
            }
            layers.push_back(std::move(item));
        }
        return nlohmann::json(nlohmann::json{
            {"cellFormKey", key.to_string()},
            {"landFormKey", land->record->form_key.to_string()},
            {"hasColors", !data.colors.empty()},
            {"colors", std::move(colors)},
            {"layers", std::move(layers)}
        }.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellLandReadFailed", error.what()});
    }
}

Result<nlohmann::json> RadiclePluginBackend::setCellLandPaint(const nlohmann::json& arguments) {
    const auto cellText = support::stringArgument(arguments, 0);
    const auto patchName = support::stringArgument(arguments, 1);
    auto paintValue = arguments.is_array() && arguments.size() > 2 ? arguments[2] : nlohmann::json();
    if (paintValue.is_string()) {
        try {
            paintValue = nlohmann::json::parse(paintValue.get<std::string>());
        } catch (const std::exception& error) {
            return std::unexpected(Error{"CellLandInvalid", std::string("paint_json is not valid JSON: ") + error.what()});
        }
    }
    if (cellText.empty() || patchName.empty() || !paintValue.is_object()) {
        return std::unexpected(Error{
            "CellLandArgumentsMissing", "SetCellLandPaint requires a cell FormKey, patch plugin and a paint object"});
    }
    forms::LandPaint paint;
    fo4::FormKey key;
    try {
        paint = paintFromJson(paintValue);
        key = fo4::FormKey::parse(cellText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellLandInvalid", error.what()});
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
        const auto result = forms::edit_land_paint(mutated, *env, key, paint);
        if (const auto error = landPaintError(result, patch->name, key.to_string())) return std::unexpected(*error);
        stageCellEditLocked(*patch, std::move(mutated));
        return nlohmann::json(nlohmann::json{
            {"plugin", patchName}, {"formKey", key.to_string()}, {"copiedFrom", result.copied_from}}.dump());
    } catch (const std::exception& error) {
        return std::unexpected(Error{"CellLandWriteFailed", error.what()});
    }
}

}  // namespace fo4ide::plugin
