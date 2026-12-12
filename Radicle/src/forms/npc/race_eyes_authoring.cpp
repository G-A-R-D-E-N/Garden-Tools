#include "fo4/forms/race_eyes_authoring.hpp"

#include "fo4/core/flags.hpp"
#include "fo4/forms/record_flags.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/preflight.hpp"
#include "fo4/schema/record_constraints.hpp"
#include "fo4/schema/scalar.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <string_view>
#include <utility>

namespace fo4::forms {
namespace {

std::string float_text(float value) {
  std::array<char, 32> buffer{};
  const auto result = std::to_chars(buffer.data(), buffer.data() + buffer.size(), value,
                                    std::chars_format::general, 9);
  return std::string(buffer.data(), result.ptr);
}

bool has_nul(std::string_view text) {
  return text.find('\0') != std::string_view::npos;
}

bool written(ScalarMutationStatus status) {
  return status == ScalarMutationStatus::updated || status == ScalarMutationStatus::unchanged;
}

void set_full_name(Plugin& plugin, const FormKey& key, const std::string& text, std::string_view name) {
  schema::LocalizedString full;
  full.text = text;
  const auto named = set_record_full_name(plugin, key, full);
  if (named != RecordNameStatus::updated && named != RecordNameStatus::unchanged) {
    throw RaceEyesAuthoringError("The " + std::string(name) + " name cannot be stored as a single FULL string");
  }
}

}

FormKey create_race(Plugin& plugin, const RaceCreate& race) {
  if (plugin.header.form_version != 131) {
    throw RaceEyesAuthoringError("RACE creation currently supports Fallout 4 form version 131 only");
  }
  if (has_nul(race.description) || (race.full_name && has_nul(*race.full_name)) ||
      (race.editor_id && has_nul(*race.editor_id))) {
    throw RaceEyesAuthoringError("RACE string fields cannot contain embedded NUL bytes");
  }
  const auto stored_id = race.editor_id ? stored_editor_id(*race.editor_id) : std::string{};
  const auto stored_full =
      race.full_name ? std::optional<std::string>{stored_inline_text(*race.full_name, "RACE FULL")}
                     : std::nullopt;
  const auto stored_description = stored_inline_text(race.description, "RACE DESC");

  const auto signature = Signature::from_string("RACE");
  const auto constraint = schema::record_authoring_constraint(signature);
  if (!constraint) {
    throw RaceEyesAuthoringError("RACE has no authoring rules in the field schema");
  }
  const auto all = schema::authoring_subrecords(*constraint);
  const auto body = std::find_if(all.begin(), all.end(), [](const schema::SubrecordAuthoringConstraint& rule) {
    return rule.signature == Signature::from_string("NAM1");
  });
  if (body == all.end()) {
    throw RaceEyesAuthoringError("RACE authoring rules have no BodyData marker");
  }
  const auto rules = all.first(static_cast<std::size_t>(body - all.begin()));

  const auto created = create_record(plugin, signature, stored_id, rules);
  switch (created.status) {
    case RecordCreateStatus::created:
      break;
    case RecordCreateStatus::no_default:
      throw RaceEyesAuthoringError(
          "RACE creation in localized plugins is disabled until required DESC string-table authoring is implemented");
    case RecordCreateStatus::invalid_editor_id:
      throw RaceEyesAuthoringError("Editor ID is not valid for this record");
    case RecordCreateStatus::not_authorable:
    case RecordCreateStatus::preflight_failed:
      throw RaceEyesAuthoringError("Generated RACE record failed schema validation");
  }
  const auto key = created.key;

  if (stored_full && !stored_full->empty()) {
    set_full_name(plugin, key, *stored_full, "RACE");
  }
  const auto description_field = schema::scalar_field_descriptor("RACE\\Description");
  if (!description_field) {
    throw RaceEyesAuthoringError("RACE Description row is missing from the field schema");
  }
  if (!written(set_record_string(plugin, key, *description_field, 0, stored_description))) {
    throw RaceEyesAuthoringError("RACE is missing required DESC subrecord");
  }
  const std::pair<std::string_view, std::string> rows[] = {
      {"RACE\\MaleHeight", float_text(race.male_height)},
      {"RACE\\FemaleHeight", float_text(race.female_height)},
      {"RACE\\Flags", std::to_string(race.flags)},
      {"RACE\\Flags2", std::to_string(race.flags2)},
      {"RACE\\Size", std::to_string(race.size)},
      {"RACE\\AccelerationRate", float_text(race.acceleration_rate)},
      {"RACE\\DecelerationRate", float_text(race.deceleration_rate)},
      {"RACE\\InjuredHealthPercent", float_text(race.injured_health_percent)},
  };
  for (const auto& [path, text] : rows) {
    const auto field = schema::scalar_field_descriptor(path);
    if (!field) {
      throw RaceEyesAuthoringError("RACE row is missing from the field schema: " + std::string(path));
    }
    if (!written(set_record_scalar(plugin, key, *field, 0, text))) {
      throw RaceEyesAuthoringError("RACE is missing required DATA subrecord for " + std::string(path));
    }
  }

  const std::pair<std::string_view, std::size_t> markers[] = {
      {"NAM1", 0}, {"MNAM", 0}, {"FNAM", 0}, {"NAM3", 0}, {"MNAM", 1}, {"FNAM", 1}};
  for (const auto& [marker, occurrence] : markers) {
    if (set_record_subrecord_bytes(plugin, key, Signature::from_string(marker), occurrence, {}) !=
        SubrecordBytesStatus::appended) {
      throw RaceEyesAuthoringError("RACE could not accept the " + std::string(marker) + " marker");
    }
  }
  for (const auto& issue : schema::preflight_authoring_record(plugin, key)) {
    if (issue.severity != schema::PreflightSeverity::error) {
      continue;
    }
    throw RaceEyesAuthoringError("RACE authoring preflight failed: " + issue.message);
  }
  return key;
}

FormKey create_eyes(Plugin& plugin, const EyesCreate& eyes) {
  const RecordFlags flags{eyes.record_flags};
  if (flags.is_master() || flags.is_deleted() || flags.is_compressed() || flags.is_small_file()) {
    throw RaceEyesAuthoringError(
        "new EYES records cannot be created with master, deleted, compressed, or small-file flags");
  }
  if (has_nul(eyes.full_name) || has_nul(eyes.icon)) {
    throw RaceEyesAuthoringError("EYES string fields cannot contain embedded NUL bytes");
  }
  const auto stored_id = eyes.editor_id ? stored_editor_id(*eyes.editor_id) : std::string{};
  const auto stored_full = stored_inline_text(eyes.full_name, "EYES FULL");
  const auto stored_icon = stored_inline_text(eyes.icon, "EYES ICON");

  const auto created = create_record(plugin, Signature::from_string("EYES"), stored_id);
  switch (created.status) {
    case RecordCreateStatus::created:
      break;
    case RecordCreateStatus::no_default:
      throw RaceEyesAuthoringError(
          "EYES has no default FULL in a localized plugin; the inline FULL cannot be stored there");
    case RecordCreateStatus::invalid_editor_id:
      throw RaceEyesAuthoringError("Editor ID is not valid for this record");
    case RecordCreateStatus::not_authorable:
    case RecordCreateStatus::preflight_failed:
      throw RaceEyesAuthoringError("Generated EYES record failed schema validation");
  }
  const auto key = created.key;
  if (!stored_full.empty()) {
    set_full_name(plugin, key, stored_full, "EYES");
  }
  const auto texture_field = schema::scalar_field_descriptor("EYES\\Texture");
  const auto flags_field = schema::scalar_field_descriptor("EYES\\Flags");
  if (!texture_field || !flags_field) {
    throw RaceEyesAuthoringError("EYES Texture and Flags rows are missing from the field schema");
  }
  if (!stored_icon.empty() &&
      set_record_string(plugin, key, *texture_field, 0, stored_icon) == ScalarMutationStatus::subrecord_missing) {
    throw RaceEyesAuthoringError("EYES is missing required ICON subrecord");
  }
  if (eyes.data_flags != 0 &&
      set_record_scalar(plugin, key, *flags_field, 0, std::to_string(eyes.data_flags)) ==
          ScalarMutationStatus::subrecord_missing) {
    throw RaceEyesAuthoringError("EYES is missing required DATA subrecord");
  }
  if (eyes.record_flags != 0) {
    set_record_flags(plugin, key, flags.value());
  }
  return key;
}

}
