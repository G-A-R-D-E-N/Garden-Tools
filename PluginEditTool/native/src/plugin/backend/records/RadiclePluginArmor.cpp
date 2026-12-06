#include "RadiclePluginArmor.hpp"
#include "../../common/RadiclePluginLifecycleFields.hpp"

#include <cstdint>
#include <exception>
#include <expected>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include <fo4/forms/armor_authoring.hpp>
#include <fo4/schema/scalar.hpp>

namespace fo4ide::plugin {
using namespace lifecycle;
namespace {

struct PayloadString {
    const char* key;
    std::optional<std::string>* target;
};

std::string armorStringArgument(const nlohmann::json& args, std::size_t index) {
    if (!args.is_array() || index >= args.size() || !args[index].is_string()) return {};
    return args[index].get<std::string>();
}

std::optional<Error> readPayloadStrings(const nlohmann::json& payload,
                                        std::string_view signature,
                                        std::initializer_list<PayloadString> keys) {
    for (const auto& item : keys) {
        bool valid = false;
        auto value = optionalStringField(payload, item.key, valid);
        if (!valid) {
            return Error{"InvalidRecordCreationPayload",
                         std::string(signature) + " " + item.key + " must be a string or null"};
        }
        *item.target = std::move(value);
    }
    return std::nullopt;
}

template <typename Create>
Result<fo4::FormKey> createThroughRadicle(Create&& create) {
    try {
        return create();
    } catch (const fo4::forms::ArmorAuthoringError& error) {
        return std::unexpected(Error{"ArmorCreateFailed", error.what()});
    }
}

}

bool isArmorModelField(std::string_view field) {
    return fo4::forms::armor_model_row(field).has_value();
}

Result<fo4::FormKey> createArmorLocked(fo4::Plugin& mutated, const nlohmann::json& payload) {
    bool valid = false;
    fo4::forms::ArmorCreate armor;
    armor.editor_id = optionalEditorIdField(payload, valid);
    if (!valid) {
        return std::unexpected(Error{"InvalidRecordCreationPayload", "ARMO editorId must be a string or null"});
    }
    if (auto error = readPayloadStrings(payload, "ARMO",
            {{"maleWorldModel", &armor.male_world_model},
             {"maleIcon", &armor.male_icon},
             {"maleMessageIcon", &armor.male_message_icon},
             {"femaleWorldModel", &armor.female_world_model},
             {"femaleIcon", &armor.female_icon},
             {"femaleMessageIcon", &armor.female_message_icon}})) {
        return std::unexpected(*error);
    }
    if (!lifecycleSignedField(payload, "value", std::int32_t{0}, armor.value) ||
        !lifecycleFloatField(payload, "weight", 0.0f, armor.weight) ||
        !lifecycleUnsignedField(payload, "health", std::uint32_t{0}, armor.health)) {
        return std::unexpected(Error{
            "InvalidRecordCreationPayload",
            "ARMO value must be int32, weight must be finite f32, and health must be uint32"});
    }
    return createThroughRadicle([&] { return fo4::forms::create_armor(mutated, armor); });
}

Result<fo4::FormKey> createArmorAddonLocked(fo4::Plugin& mutated, const nlohmann::json& payload) {
    bool valid = false;
    fo4::forms::ArmorAddonCreate addon;
    addon.editor_id = optionalEditorIdField(payload, valid);
    if (!valid) {
        return std::unexpected(Error{"InvalidRecordCreationPayload", "ARMA editorId must be a string or null"});
    }
    if (auto error = readPayloadStrings(payload, "ARMA",
            {{"maleBipedModel", &addon.male_biped_model},
             {"femaleBipedModel", &addon.female_biped_model},
             {"maleFirstPersonModel", &addon.male_first_person_model},
             {"femaleFirstPersonModel", &addon.female_first_person_model}})) {
        return std::unexpected(*error);
    }
    if (!lifecycleUnsignedField(payload, "malePriority", std::uint8_t{0}, addon.male_priority) ||
        !lifecycleUnsignedField(payload, "femalePriority", std::uint8_t{0}, addon.female_priority) ||
        !lifecycleUnsignedField(payload, "maleWeightSlider", std::uint8_t{0}, addon.male_weight_slider) ||
        !lifecycleUnsignedField(payload, "femaleWeightSlider", std::uint8_t{0}, addon.female_weight_slider) ||
        !lifecycleUnsignedField(payload, "detectionSoundValue", std::uint8_t{0}, addon.detection_sound_value) ||
        !lifecycleFloatField(payload, "weaponAdjust", 0.0f, addon.weapon_adjust)) {
        return std::unexpected(Error{
            "InvalidRecordCreationPayload",
            "ARMA priority/slider/detection values must be uint8 and weaponAdjust must be finite f32"});
    }
    return createThroughRadicle([&] { return fo4::forms::create_armor_addon(mutated, addon); });
}

Result<nlohmann::json> RadiclePluginBackend::setArmorField(
    const nlohmann::json& arguments) {
    const auto pluginName = armorStringArgument(arguments, 0);
    const auto formKeyText = armorStringArgument(arguments, 1);
    const auto field = armorStringArgument(arguments, 2);
    const auto value = armorStringArgument(arguments, 3);
    if (pluginName.empty()) {
        return std::unexpected(Error{"PluginMissing", "Plugin name is empty"});
    }
    if (formKeyText.empty()) {
        return std::unexpected(Error{"FormKeyMissing", "Record FormKey is empty"});
    }
    if (value.find('\0') != std::string::npos) {
        return std::unexpected(Error{
            "InvalidFieldValue",
            "Armor model and icon fields cannot contain embedded NUL bytes"
        });
    }

    if (!isArmorModelField(field)) {
        return std::unexpected(Error{
            "FieldWriteUnsupported",
            "Field is not a supported ARMO or ARMA model path: " + field
        });
    }

    fo4::FormKey key;
    try {
        key = fo4::FormKey::parse(formKeyText);
    } catch (const std::exception& error) {
        return std::unexpected(Error{"InvalidFormKey", error.what()});
    }

    OpLock lock(*this, OpLock::Mode::Write, {pluginName});
    auto* loaded = findPlugin(pluginName);
    if (loaded == nullptr) {
        return std::unexpected(Error{
            "PluginNotLoaded",
            "Plugin is not loaded: " + pluginName
        });
    }
    if (const auto error = writeGuard(*loaded)) return std::unexpected(*error);

    try {
        auto mutated = loaded->plugin;
        switch (fo4::forms::set_armor_model_path(mutated, key, field, value)) {
            case fo4::forms::ArmorModelWrite::written: break;
            case fo4::forms::ArmorModelWrite::record_missing:
                return std::unexpected(Error{
                    "RecordNotFound",
                    "Record is not present in " + pluginName + ": " + formKeyText
                });
            case fo4::forms::ArmorModelWrite::refused:
                return std::unexpected(Error{
                    "ArmorWriteFailed",
                    "Cannot insert a missing armor field around unmodeled subrecords or into an invalid authoring layout: " + field
                });
        }

        stagePluginMutationLocked(*loaded, std::move(mutated));

        return nlohmann::json(
            "Updated " + field + " for " + formKeyText + " in " + pluginName + ".");
    } catch (const fo4::forms::ArmorAuthoringError& error) {
        return std::unexpected(Error{"FieldWriteFailed", error.what()});
    } catch (const fo4::schema::ScalarError& error) {
        return std::unexpected(Error{"ArmorWriteFailed", error.what()});
    } catch (const fo4::FormIdError& error) {
        return std::unexpected(Error{"ArmorWriteFailed", error.what()});
    } catch (const std::exception& error) {
        return std::unexpected(Error{"FieldWriteFailed", error.what()});
    }
}

}
