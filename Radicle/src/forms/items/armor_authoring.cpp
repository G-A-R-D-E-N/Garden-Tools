#include "fo4/forms/armor_authoring.hpp"

#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/preflight.hpp"
#include "fo4/schema/scalar.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <iterator>
#include <utility>
#include <vector>

namespace fo4::forms {
namespace {

struct ModelPath {
  std::string_view field;
  std::string_view row;
};

constexpr std::array<ModelPath, 10> k_model_paths{{
    {"ARMO\\MaleWorldModel", "ARMO\\MaleWorldModel"},
    {"ARMO\\MaleIcon", "ARMO\\MaleIcon"},
    {"ARMO\\MaleMessageIcon", "ARMO\\MaleMessageIcon"},
    {"ARMO\\FemaleWorldModel", "ARMO\\FemaleWorldModel"},
    {"ARMO\\FemaleIcon", "ARMO\\FemaleIcon"},
    {"ARMO\\FemaleMessageIcon", "ARMO\\FemaleMessageIcon"},
    {"ARMA\\MaleBipedModel", "ARMA\\BipedMaleModel"},
    {"ARMA\\FemaleBipedModel", "ARMA\\BipedFemaleModel"},
    {"ARMA\\MaleFirstPersonModel", "ARMA\\FirstPersonMaleModel"},
    {"ARMA\\FemaleFirstPersonModel", "ARMA\\FirstPersonFemaleModel"},
}};

struct StringRow {
  std::string_view row;
  const std::optional<std::string>* value;
};

struct ScalarRow {
  std::string_view row;
  std::string text;
};

std::string float_text(float value) {
  std::array<char, 32> buffer{};
  const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value,
                                    std::chars_format::general, 9);
  return std::string(buffer.data(), result.ptr);
}

ArmorModelWrite write_string_row(Plugin& plugin,
                                 const FormKey& key,
                                 const schema::ScalarFieldDescriptor& field,
                                 std::string_view stored) {
  auto status = set_record_string(plugin, key, field, 0, stored);
  if (status == ScalarMutationStatus::subrecord_missing) {
    if (add_record_subrecord(plugin, key, field.scalar.subrecord) != SubrecordAddStatus::added) {
      return ArmorModelWrite::refused;
    }
    status = set_record_string(plugin, key, field, 0, stored);
  }
  switch (status) {
    case ScalarMutationStatus::updated:
    case ScalarMutationStatus::unchanged:
      return ArmorModelWrite::written;
    case ScalarMutationStatus::record_missing:
      return ArmorModelWrite::record_missing;
    default:
      return ArmorModelWrite::refused;
  }
}

FormKey create_record_with_rows(Plugin& plugin,
                                std::string_view signature,
                                const std::optional<std::string>& editor_id,
                                const std::vector<StringRow>& strings,
                                const std::vector<ScalarRow>& scalars) {
  const auto has_nul = [](const std::optional<std::string>& text) {
    return text.has_value() && text->find('\0') != std::string::npos;
  };
  bool nul = has_nul(editor_id);
  for (const auto& row : strings) {
    nul = nul || has_nul(*row.value);
  }
  if (nul) {
    throw ArmorAuthoringError("ARMO/ARMA string fields cannot contain embedded NUL bytes");
  }

  const auto stored_id = editor_id ? stored_editor_id(*editor_id) : std::string{};
  std::vector<std::optional<std::string>> stored;
  stored.reserve(strings.size());
  for (const auto& row : strings) {
    stored.push_back(*row.value
                         ? std::optional<std::string>{stored_inline_text(**row.value, "ARMO/ARMA string field")}
                         : std::nullopt);
  }

  const auto name = std::string(signature);
  const auto created = create_record(plugin, Signature::from_string(signature), stored_id);
  switch (created.status) {
    case RecordCreateStatus::created:
      break;
    case RecordCreateStatus::no_default:
      throw ArmorAuthoringError(name + " has a required subrecord with no usable default");
    case RecordCreateStatus::invalid_editor_id:
      throw ArmorAuthoringError("Editor ID is not valid for this record");
    case RecordCreateStatus::not_authorable:
    case RecordCreateStatus::preflight_failed:
      throw ArmorAuthoringError("Generated " + name + " record failed schema validation");
  }
  const auto key = created.key;

  for (std::size_t i = 0; i < strings.size(); ++i) {
    if (!stored[i]) {
      continue;
    }
    const auto field = schema::scalar_field_descriptor(strings[i].row);
    if (!field) {
      throw ArmorAuthoringError(std::string(strings[i].row) + " row is missing from the field schema");
    }
    if (write_string_row(plugin, key, *field, *stored[i]) != ArmorModelWrite::written) {
      throw ArmorAuthoringError(name + " could not accept " + std::string(strings[i].row));
    }
  }
  for (const auto& row : scalars) {
    const auto field = schema::scalar_field_descriptor(row.row);
    if (!field) {
      throw ArmorAuthoringError(std::string(row.row) + " row is missing from the field schema");
    }
    const auto status = set_record_scalar(plugin, key, *field, 0, row.text);
    if (status != ScalarMutationStatus::updated && status != ScalarMutationStatus::unchanged) {
      throw ArmorAuthoringError(name + " is missing the subrecord for " + std::string(row.row));
    }
  }
  for (const auto& issue : schema::preflight_authoring_record(plugin, key)) {
    if (issue.severity != schema::PreflightSeverity::error) {
      continue;
    }
    throw ArmorAuthoringError(name + " authoring preflight failed: " + issue.message);
  }
  return key;
}

}

FormKey create_armor(Plugin& plugin, const ArmorCreate& armor) {
  return create_record_with_rows(plugin, "ARMO", armor.editor_id,
                                 {{"ARMO\\MaleWorldModel", &armor.male_world_model},
                                  {"ARMO\\MaleIcon", &armor.male_icon},
                                  {"ARMO\\MaleMessageIcon", &armor.male_message_icon},
                                  {"ARMO\\FemaleWorldModel", &armor.female_world_model},
                                  {"ARMO\\FemaleIcon", &armor.female_icon},
                                  {"ARMO\\FemaleMessageIcon", &armor.female_message_icon}},
                                 {{"ARMO\\Value", std::to_string(armor.value)},
                                  {"ARMO\\Weight", float_text(armor.weight)},
                                  {"ARMO\\Health", std::to_string(armor.health)}});
}

FormKey create_armor_addon(Plugin& plugin, const ArmorAddonCreate& addon) {
  if ((addon.male_weight_slider & ~0x03U) != 0 || (addon.female_weight_slider & ~0x03U) != 0) {
    throw ArmorAuthoringError("ARMA weight-slider flags may use only bits 0x01 and 0x02");
  }
  return create_record_with_rows(plugin, "ARMA", addon.editor_id,
                                 {{"ARMA\\BipedMaleModel", &addon.male_biped_model},
                                  {"ARMA\\BipedFemaleModel", &addon.female_biped_model},
                                  {"ARMA\\FirstPersonMaleModel", &addon.male_first_person_model},
                                  {"ARMA\\FirstPersonFemaleModel", &addon.female_first_person_model}},
                                 {{"ARMA\\MalePriority", std::to_string(addon.male_priority)},
                                  {"ARMA\\FemalePriority", std::to_string(addon.female_priority)},
                                  {"ARMA\\WeightSliderMale", std::to_string(addon.male_weight_slider)},
                                  {"ARMA\\WeightSliderFemale", std::to_string(addon.female_weight_slider)},
                                  {"ARMA\\DetectionSoundValue", std::to_string(addon.detection_sound_value)},
                                  {"ARMA\\WeaponAdjust", float_text(addon.weapon_adjust)}});
}

std::optional<std::string_view> armor_model_row(std::string_view field) {
  const auto found = std::find_if(k_model_paths.begin(), k_model_paths.end(),
                                  [&](const ModelPath& candidate) { return candidate.field == field; });
  if (found == k_model_paths.end()) {
    return std::nullopt;
  }
  return found->row;
}

ArmorModelWrite set_armor_model_path(Plugin& plugin,
                                     const FormKey& key,
                                     std::string_view field,
                                     std::string_view value) {
  const auto row = armor_model_row(field);
  if (!row) {
    throw ArmorAuthoringError("Field is not a supported ARMO or ARMA model path: " + std::string(field));
  }
  const auto descriptor = schema::scalar_field_descriptor(*row);
  if (!descriptor) {
    throw ArmorAuthoringError("Armor row is missing from the field schema: " + std::string(field));
  }
  return write_string_row(plugin, key, *descriptor, stored_inline_text(value, field));
}

}
