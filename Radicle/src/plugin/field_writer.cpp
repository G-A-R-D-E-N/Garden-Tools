#include "fo4/plugin/mutation.hpp"

#include "field_writer_internal.hpp"
#include "fo4/plugin_core/record_edit.hpp"

#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/localization/strings.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/record_constraints.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4 {
namespace {

using detail::find_mutable_record;
using detail::group_spans;
using detail::mark_record_modified;

bool is_game_text(const schema::ScalarFieldDescriptor& field) noexcept {
  return field.scalar.localized || schema::is_localized_field(field.record, field.scalar.subrecord);
}

void require_scalar_record(const Record& record, const schema::ScalarFieldDescriptor& field) {
  if (record.header.signature != field.record) {
    throw schema::ScalarError(std::string(field.path) + " does not apply to " +
                              record.header.signature.to_string() + " records");
  }
}

const schema::SubrecordGroupMemberDescriptor* group_member(const schema::SubrecordGroupDescriptor& group,
                                                           Signature subrecord) {
  for (const auto& member : group.members) {
    if (member.subrecord == subrecord) return &member;
  }
  for (const auto& member : group.run.members) {
    if (member.subrecord == subrecord) return &member;
  }
  return nullptr;
}

bool response_shape_valid(const Record& record) {
  constexpr Signature members[] = {Signature::from_string("NAM1"), Signature::from_string("NAM2"),
                                    Signature::from_string("NAM3"), Signature::from_string("NAM4")};
  std::size_t responses = 0;
  std::size_t counts[4] = {};
  const auto& subs = record.subrecords;
  for (std::size_t i = 0; i < subs.size(); ++i) {
    for (std::size_t m = 0; m < 4; ++m) {
      if (subs[i].signature == members[m]) { ++counts[m]; }
    }
    if (subs[i].signature != sig_trda) { continue; }
    ++responses;
    if (subs[i].data.size() != 20 || subs.size() - i <= 4) { return false; }
    for (std::size_t m = 0; m < 4; ++m) {
      if (subs[i + 1 + m].signature != members[m]) { return false; }
    }
  }
  return std::all_of(counts, counts + 4,
                     [&](std::size_t count) { return count == responses; });
}

schema::FieldSlots scalar_slots(const Record& record, const schema::ScalarFieldDescriptor& field) {
  if (field.record == Signature::from_string("INFO") && field.scalar.address.repeated &&
      !response_shape_valid(record)) {
    throw schema::ScalarError("INFO response fields require complete TRDA,NAM1..NAM4 groups");
  }
  if (const auto group = schema::subrecord_group_for_member(record.header.signature, field.scalar.subrecord)) {
    try {
      static_cast<void>(group_spans(record, *group));
    } catch (const schema::SubrecordGroupError& error) {
      throw schema::ScalarError(error.what());
    }
  }
  try {
    if (record.header.signature == Signature::from_string("SNDR") &&
        (field.scalar.subrecord == Signature::from_string("INTV") ||
         field.scalar.subrecord == Signature::from_string("FNAM"))) {
      static_cast<void>(parse_sound_rate_files(record));
    } else if (record.header.signature == Signature::from_string("SOUN") &&
               field.scalar.subrecord == Signature::from_string("REPT")) {
      static_cast<void>(parse_sound_repeat(record));
    }
  } catch (const RecordShapeError& error) {
    throw schema::ScalarError(error.what());
  }
  auto resolved = schema::resolve_field_slots(record, schema::scalar_field_shape(field.scalar),
                                              field.scalar.address);
  if (resolved.duplicate) {
    throw schema::ScalarError("record contains duplicate scalar subrecords: " +
                              field.scalar.subrecord.to_string());
  }
  if (resolved.malformed) {
    throw schema::ScalarError(std::string(field.scalar.field_name) + " has unexpected binary width");
  }
  return resolved;
}

schema::FieldSlots formlink_slots(const Record& record, const schema::FormLinkFieldDescriptor& field) {
  if (record.header.signature == Signature::from_string("FSTS") &&
      field.subrecord == Signature::from_string("DATA")) {
    try {
      static_cast<void>(parse_footstep_counts(record));
    } catch (const RecordShapeError& error) {
      throw schema::FormLinkFieldError(error.what());
    }
  }
  if (field.record == Signature::from_string("INFO") && field.address.repeated &&
      !response_shape_valid(record)) {
    throw schema::FormLinkFieldError("INFO response fields require complete TRDA,NAM1..NAM4 groups");
  }
  if (const auto group = schema::subrecord_group_for_member(record.header.signature, field.subrecord)) {
    try {
      static_cast<void>(group_spans(record, *group));
    } catch (const schema::SubrecordGroupError& error) {
      throw schema::FormLinkFieldError(error.what());
    }
  }
  schema::FieldShape shape;
  shape.subrecord = field.subrecord;
  shape.offset = field.offset;
  shape.width = sizeof(std::uint32_t);
  shape.min_form_version = field.min_form_version;
  shape.max_form_version = field.max_form_version;
  auto resolved = schema::resolve_field_slots(record, shape, field.address);
  if (resolved.duplicate) {
    throw schema::FormLinkFieldError("record contains duplicate FormLink subrecords: " +
                                     field.subrecord.to_string());
  }
  const bool version_admits =
      record.header.form_version >= field.min_form_version &&
      (field.max_form_version == 0 || record.header.form_version < field.max_form_version);
  if (field.payload_sizes[0] != 0 && version_admits &&
      (!schema::discriminator_guarded(field.address.when) ||
       std::any_of(resolved.slots.begin(), resolved.slots.end(),
                   [](const auto& slot) { return slot.valid || slot.misfit; }))) {
    for (const auto& subrecord : record.subrecords) {
      if (subrecord.signature == field.subrecord &&
          subrecord.data.size() != field.payload_sizes[0] &&
          (field.payload_sizes[1] == 0 || subrecord.data.size() != field.payload_sizes[1])) {
        throw schema::FormLinkFieldError(std::string(field.path) + " has unexpected payload size");
      }
    }
  }
  return resolved;
}

// Constraint: only an absent optional member is created where the authoring order places it; required, forbidden or unlisted members stay refused.
bool insert_authoring_subrecord(Record& record, Signature subrecord, std::size_t payload) {
  if (!schema::optional_authoring_member(record.header.signature, subrecord) ||
      std::any_of(record.subrecords.begin(), record.subrecords.end(),
                  [&](const Subrecord& sub) { return sub.signature == subrecord; })) {
    return false;
  }
  const auto rules = schema::authoring_subrecords(*schema::record_authoring_constraint(record.header.signature));
  const auto rule_of = [&](Signature signature) {
    for (std::size_t rule = 0; rule < rules.size(); ++rule) {
      if (rules[rule].signature == signature) return rule;
    }
    return rules.size();
  };
  const auto wanted = rule_of(subrecord);
  std::size_t insert_at = 0;
  bool anchored = false;
  for (std::size_t slot = 0; slot < record.subrecords.size(); ++slot) {
    if (rule_of(record.subrecords[slot].signature) < wanted) {
      insert_at = slot + 1;
      anchored = true;
    }
  }
  if (!anchored) {
    for (std::size_t slot = 0; slot < record.subrecords.size(); ++slot) {
      if (rule_of(record.subrecords[slot].signature) > wanted) {
        insert_at = slot;
        break;
      }
    }
  }
  Subrecord member;
  member.signature = subrecord;
  member.data.assign(payload, std::byte{0});
  record.subrecords.insert(record.subrecords.begin() + static_cast<std::ptrdiff_t>(insert_at), std::move(member));
  return true;
}

std::size_t scalar_insert_payload(const schema::ScalarDescriptor& scalar) {
  if (scalar.storage == schema::ScalarStorage::zstring && !scalar.embedded) return 1;
  const auto width = schema::scalar_storage_size(scalar.storage);
  auto payload = scalar.payload_size == 0 ? width : scalar.payload_size;
  if (scalar.embedded && payload < scalar.offset + width) payload = scalar.offset + width;
  return payload;
}

void reject_maintained_scalar_field(const schema::ScalarFieldDescriptor& field) {
  if (schema::is_counted_array_count_subrecord(field.record, field.scalar.subrecord) ||
      schema::is_counted_array_count_field(field.record, field.path)) {
    throw schema::ScalarError(std::string(field.path) + " is maintained by counted array insert and remove");
  }
  if (schema::is_subrecord_group_count_subrecord(field.record, field.scalar.subrecord)) {
    throw schema::ScalarError(std::string(field.path) + " is maintained by subrecord group insert and remove");
  }
  if (schema::is_derived_scalar_row(field.record, field.scalar.subrecord)) {
    if (field.record == Signature::from_string("INNR")) {
      throw schema::ScalarError(std::string(field.path) +
                                " is maintained by the INNR naming-rule and keyword lists");
    }
    throw schema::ScalarError(std::string(field.path) +
                              " is derived from the five footstep category lists in DATA");
  }
  if (schema::is_object_template_count_row(field)) {
    throw schema::ScalarError(std::string(field.path) +
                              " is maintained by the object template include and property entries");
  }
  if (schema::is_linked_room_count_row(field)) {
    throw schema::ScalarError(std::string(field.path) + " is maintained by the linked room entries");
  }
}

struct ScalarStringMode {
  bool is_string = false;
  bool member_string = false;
  std::optional<schema::SubrecordGroupDescriptor> member_group;
};

ScalarStringMode validate_scalar_string_mode(const schema::ScalarFieldDescriptor& field, bool string_setter) {
  ScalarStringMode mode;
  mode.is_string = field.scalar.storage == schema::ScalarStorage::zstring ||
                   field.scalar.storage == schema::ScalarStorage::fixed_string;
  if (mode.is_string != string_setter) {
    throw schema::ScalarError(std::string(field.path) +
                              (mode.is_string ? " is a string field; use the string setter"
                                              : " is not a string field"));
  }
  mode.member_group = schema::subrecord_group_for_member(field.record, field.scalar.subrecord);
  mode.member_string = mode.is_string && field.scalar.embedded && mode.member_group.has_value();
  if (mode.is_string && field.scalar.embedded && !mode.member_string) {
    throw schema::ScalarError(std::string(field.path) +
                              " sits in a fixed-size slot and cannot be written generically");
  }
  return mode;
}

std::optional<schema::FieldSlot> resolve_or_create_scalar_slot(Record& working,
                                                               const schema::ScalarFieldDescriptor& field,
                                                               std::size_t index,
                                                               bool create_missing,
                                                               bool& created) {
  auto resolved = scalar_slots(working, field);
  if (index >= resolved.slots.size() || !resolved.slots[index].valid) {
    if (!create_missing || !insert_authoring_subrecord(working, field.scalar.subrecord, scalar_insert_payload(field.scalar))) {
      return std::nullopt;
    }
    created = true;
    resolved = scalar_slots(working, field);
    if (index >= resolved.slots.size() || !resolved.slots[index].valid) return std::nullopt;
  }
  return resolved.slots[index];
}

void apply_scalar_payload(std::vector<std::byte>& data,
                          const schema::ScalarFieldDescriptor& field,
                          const schema::FieldSlot& slot,
                          std::size_t slot_size,
                          const std::vector<std::byte>& encoded,
                          const ScalarStringMode& mode) {
  if (field.scalar.storage == schema::ScalarStorage::bytes) {
    // Constraint: a bytes row owns the whole payload, so a write replaces it at whatever length the value encodes to.
    data = encoded;
    return;
  }
  if (mode.is_string && mode.member_string) {
    // Constraint: a variable-length member string row that owns the whole payload must resize it to the encoded value; every other member string row requires the encoded value to fit the slot the subrecord already carries.
    const auto* member = group_member(*mode.member_group, field.scalar.subrecord);
    if (member != nullptr && member->payload_size == 0 && slot.offset == 0 && slot_size == data.size()) {
      data = encoded;
      return;
    }
    if (encoded.size() > slot_size) {
      throw schema::ScalarError(std::string(field.path) + " does not fit in its " +
                                std::to_string(slot_size) + "-byte slot");
    }
    std::copy(encoded.begin(), encoded.end(), data.begin() + static_cast<std::ptrdiff_t>(slot.offset));
    if (encoded.size() < slot_size) {
      std::fill(data.begin() + static_cast<std::ptrdiff_t>(slot.offset + encoded.size()),
                data.begin() + static_cast<std::ptrdiff_t>(slot.offset + slot_size), std::byte{0});
    }
    return;
  }
  if (mode.is_string) {
    data = encoded;
    return;
  }
  std::copy(encoded.begin(), encoded.end(), data.begin() + static_cast<std::ptrdiff_t>(slot.offset));
}

// Constraint: a collection alias ALCS and the ALST two after it carry the same id.
void sync_collection_alias_id(Record& record, std::string_view path, std::size_t written,
                              const std::vector<std::byte>& encoded) {
  const bool entry = path == "QUST\\CollectionEntryID";
  if (!entry && (path != "QUST\\ReferenceAliasID" || written < 2)) return;
  const auto twin = entry ? written + 2 : written - 2;
  if (twin < record.subrecords.size() &&
      record.subrecords[twin].signature == Signature::from_string(entry ? "ALST" : "ALCS")) {
    record.subrecords[twin].data = encoded;
  }
}

// Constraint: a new effect type rebuilds DNAM at that arm's size; only the leading Enabled word survives.
void reset_audio_effect_data(Record& record, const schema::ScalarFieldDescriptor& field, std::size_t type_at,
                             const std::vector<std::byte>& encoded) {
  if (field.path != "AECH\\EffectType") return;
  std::int64_t type = 0;
  for (auto i = encoded.size(); i-- > 0;) type = (type << 8) | std::to_integer<std::int64_t>(encoded[i]);
  std::size_t size = 0;
  for (const auto& row : schema::scalar_fields(field.record)) {
    const auto& when = row.scalar.address.when;
    if (when.count != 0 && when.equals[0] == type) size = row.scalar.payload_size;
  }
  for (auto at = type_at + 1; size != 0 && at < record.subrecords.size(); ++at) {
    auto& next = record.subrecords[at];
    if (next.signature == field.scalar.subrecord) return;
    if (next.signature != Signature::from_string("DNAM")) continue;
    next.data.resize(std::min<std::size_t>(next.data.size(), sizeof(std::uint32_t)));
    next.data.resize(size, std::byte{0});
    return;
  }
}

// Constraint: alias ids are unique; a collection takes its id from ALCS, so its inner ALST does not count.
bool holds_alias_id(const Record& record, std::size_t at) {
  const auto is = [&](std::size_t index, const char* signature) {
    return record.subrecords[index].signature == Signature::from_string(signature);
  };
  if (is(at, "ALCS") || is(at, "ALLS")) return true;
  return is(at, "ALST") && !(at >= 2 && is(at - 2, "ALCS"));
}

void require_free_alias_id(const Record& record, std::string_view path, std::size_t written,
                           const std::vector<std::byte>& encoded) {
  if (path != "QUST\\ReferenceAliasID" && path != "QUST\\LocationAliasID" && path != "QUST\\CollectionEntryID") return;
  const auto own = holds_alias_id(record, written) ? written : written - 2;
  for (std::size_t at = 0; at < record.subrecords.size(); ++at) {
    if (at != own && holds_alias_id(record, at) && record.subrecords[at].data == encoded) {
      throw schema::ScalarError("QUST alias ID is already used by another alias");
    }
  }
}

bool quest_next_alias_id_too_low(const Plugin& plugin, const FormKey& record_key,
                                 const schema::ScalarFieldDescriptor& field,
                                 const std::vector<std::byte>& encoded) {
  if (field.path != "QUST\\NextAliasID") return false;
  // Invariant: QUST Next Alias ID must stay above every existing alias ID.
  std::uint32_t next_alias_id = 0;
  std::memcpy(&next_alias_id, encoded.data(), sizeof(next_alias_id));
  const auto highest = detail::highest_quest_alias_id(plugin, record_key);
  return highest.has_value() && next_alias_id <= *highest;
}

ScalarMutationStatus write_scalar(Plugin& plugin,
                                  const FormKey& record_key,
                                  const schema::ScalarFieldDescriptor& field,
                                  std::size_t index,
                                  std::string_view value,
                                  bool string_setter,
                                  bool create_missing,
                                  bool check_alias_id) {
  assign_record_form_keys(plugin);
  auto* target = find_mutable_record(plugin, record_key);
  if (target == nullptr) return ScalarMutationStatus::record_missing;
  require_scalar_record(*target, field);
  reject_maintained_scalar_field(field);
  const auto mode = validate_scalar_string_mode(field, string_setter);

  // Invariant: stage all subrecord creation, encoding and grid resizes on a copy so any refusal or throw leaves *target untouched.
  Record working = *target;
  bool created = false;
  const auto slot = resolve_or_create_scalar_slot(working, field, index, create_missing, created);
  if (!slot) return ScalarMutationStatus::subrecord_missing;
  auto& data = working.subrecords[slot->subrecord].data;

  if (mode.is_string && plugin.header.tes4_flags.is_localized() && is_game_text(field)) {
    throw schema::ScalarError(std::string(field.path) + " is a localized string in a localized plugin");
  }

  const auto encoded = schema::encode_scalar(value, field.scalar);
  // Invariant: the ALED Alias End marker must stay empty.
  if (field.path == "QUST\\AliasEnd" && !encoded.empty()) {
    throw schema::ScalarError("QUST\\AliasEnd is an empty marker and takes no value");
  }
  if (quest_next_alias_id_too_low(plugin, record_key, field, encoded)) {
    return ScalarMutationStatus::next_alias_id_too_low;
  }
  std::vector<detail::WorldGridWrite> grid_writes;
  if (field.record == Signature::from_string("WRLD") && detail::is_world_bounds_path(field.path)) {
    grid_writes = detail::prepare_world_grid_resize(working, field.path, encoded);
  }
  const auto existing = schema::scalar_slot_bytes(data, *slot, field.scalar);
  static_cast<void>(schema::decode_scalar(existing, field.scalar));
  if (!created && std::equal(existing.begin(), existing.end(), encoded.begin(), encoded.end())) {
    return ScalarMutationStatus::unchanged;
  }
  const std::size_t slot_size = existing.size();

  if (check_alias_id) require_free_alias_id(working, field.path, slot->subrecord, encoded);
  apply_scalar_payload(data, field, *slot, slot_size, encoded, mode);
  sync_collection_alias_id(working, field.path, slot->subrecord, encoded);
  reset_audio_effect_data(working, field, slot->subrecord, encoded);
  detail::apply_world_grid_writes(working, grid_writes);
  *target = std::move(working);
  mark_record_modified(plugin, *target);
  return ScalarMutationStatus::updated;
}

}

ScalarMutationStatus set_record_scalar(Plugin& plugin,
                                       const FormKey& record_key,
                                       const schema::ScalarFieldDescriptor& field,
                                       std::size_t index,
                                       std::string_view value,
                                       bool create_missing,
                                       bool check_alias_id) {
  return write_scalar(plugin, record_key, field, index, value, false, create_missing, check_alias_id);
}

std::size_t duplicate_quest_alias_ids(const Record& record) {
  if (record.header.signature != Signature::from_string("QUST")) return 0;
  std::vector<std::vector<std::byte>> seen;
  std::size_t duplicates = 0;
  for (std::size_t at = 0; at < record.subrecords.size(); ++at) {
    if (!holds_alias_id(record, at)) continue;
    // std::set<std::vector<std::byte>> trips GCC 13 -Wstringop-overread; compare with == only.
    if (std::find(seen.begin(), seen.end(), record.subrecords[at].data) != seen.end()) ++duplicates;
    else seen.push_back(record.subrecords[at].data);
  }
  return duplicates;
}

ScalarMutationStatus set_record_string(Plugin& plugin,
                                       const FormKey& record_key,
                                       const schema::ScalarFieldDescriptor& field,
                                       std::size_t index,
                                       std::string_view value,
                                       bool create_missing) {
  return write_scalar(plugin, record_key, field, index, value, true, create_missing, true);
}

ScalarMutationStatus set_record_string(Plugin& plugin,
                                       const FormKey& record_key,
                                       std::string_view path,
                                       std::size_t index,
                                       std::string_view value) {
  const auto field = schema::scalar_field_descriptor(path);
  if (!field) throw schema::ScalarError("unknown string field path: " + std::string(path));
  return write_scalar(plugin, record_key, *field, index, value, true, false, true);
}

namespace {

void validate_formlink_target(const Plugin& plugin,
                              const schema::FormLinkFieldDescriptor& field,
                              const FormKey& target) {
  if (target.owner().empty() && target.local().value() != 0) {
    throw schema::FormLinkFieldError("FormLink target has no owner");
  }
  if (target.owner().empty() && target.local().value() == 0 && !field.nullable) {
    throw schema::FormLinkFieldError(std::string(field.path) + " does not allow NULL");
  }
  if (!target.owner().empty() && target.owner() == plugin.key) {
    const auto* local_target = find_record(plugin, target);
    if (local_target == nullptr ||
        !schema::formlink_field_target_allowed(field, local_target->header.signature)) {
      throw schema::FormLinkFieldError(std::string(field.path) + " target type is not allowed");
    }
  }
}

auto resolve_formlink_slot(Record& record,
                           const schema::FormLinkFieldDescriptor& field,
                           std::size_t index,
                           bool create_missing,
                           bool& created) {
  auto resolved = formlink_slots(record, field);
  if (index >= resolved.slots.size() && create_missing &&
      insert_authoring_subrecord(record, field.subrecord,
                                 field.payload_sizes[0] != 0 ? field.payload_sizes[0]
                                                             : field.offset + sizeof(std::uint32_t))) {
    created = true;
    resolved = formlink_slots(record, field);
  }
  return resolved;
}

}  // namespace

FormLinkFieldMutationStatus set_record_formlink_field(
    Plugin& plugin,
    const FormKey& record_key,
    const schema::FormLinkFieldDescriptor& field,
    std::size_t index,
    const FormKey& target,
    bool create_missing) {
  assign_record_form_keys(plugin);
  auto* record = find_mutable_record(plugin, record_key);
  if (record == nullptr) return FormLinkFieldMutationStatus::record_missing;
  if (record->header.signature != field.record) {
    return FormLinkFieldMutationStatus::record_mismatch;
  }

  validate_formlink_target(plugin, field, target);

  Record working = *record;
  bool created = false;
  const auto resolved = resolve_formlink_slot(working, field, index, create_missing, created);
  if (index >= resolved.slots.size()) return FormLinkFieldMutationStatus::subrecord_missing;
  const auto slot = resolved.slots[index];
  if (slot.misfit) {
    throw schema::FormLinkFieldError(std::string(field.path) +
                                     " does not fit in the subrecord payload");
  }
  if (!slot.valid) return FormLinkFieldMutationStatus::subrecord_missing;
  auto& data = working.subrecords[slot.subrecord].data;

  std::uint32_t current_raw = 0;
  std::memcpy(&current_raw, data.data() + slot.offset, sizeof(current_raw));
  const auto context = plugin_form_id_context(plugin);
  const auto encoded = encode_plugin_form_id(target, context);
  if (!encoded.is_null() && resolve_plugin_link(encoded, context) != target) {
    throw schema::FormLinkFieldError(std::string(field.path) + " target would read back as another form");
  }
  const auto encoded_value = encoded.value();
  if (!created && current_raw == encoded_value) return FormLinkFieldMutationStatus::unchanged;

  std::memcpy(data.data() + slot.offset, &encoded_value, sizeof(encoded_value));
  *record = std::move(working);
  mark_record_modified(plugin, *record);
  return FormLinkFieldMutationStatus::updated;
}

std::optional<std::size_t> record_field_count(const Plugin& plugin,
                                              const FormKey& record_key,
                                              const schema::ScalarFieldDescriptor& field) {
  const auto* record = find_record(plugin, record_key);
  if (record == nullptr) return std::nullopt;
  require_scalar_record(*record, field);
  return scalar_slots(*record, field).slots.size();
}

bool record_scalar_is_localized_string(const Plugin& plugin,
                                       const schema::ScalarFieldDescriptor& field) {
  const bool is_string = field.scalar.storage == schema::ScalarStorage::zstring ||
                         field.scalar.storage == schema::ScalarStorage::fixed_string;
  return is_string && plugin.header.tes4_flags.is_localized() && is_game_text(field);
}

std::string scalar_text_to_utf8(const schema::ScalarFieldDescriptor& field, std::string_view stored) {
  return is_game_text(field) ? text::bytes_to_utf8(stored) : text::windows1252_to_utf8(stored);
}

std::optional<std::string> utf8_to_scalar_text(const schema::ScalarFieldDescriptor& field, std::string_view utf8) {
  return is_game_text(field) ? text::utf8_to_record_text(utf8) : text::utf8_to_windows1252(utf8);
}

std::string_view scalar_text_rule(const schema::ScalarFieldDescriptor& field) noexcept {
  return is_game_text(field) ? "valid UTF-8" : "valid UTF-8 representable in Windows-1252";
}

std::optional<std::uint32_t> record_localized_string_id(const Plugin& plugin,
                                                       const Record& record,
                                                       const schema::ScalarFieldDescriptor& field,
                                                       std::size_t index) {
  require_scalar_record(record, field);
  if (!record_scalar_is_localized_string(plugin, field)) {
    throw schema::ScalarError(std::string(field.path) +
                              " is not a localized string in a localized plugin");
  }
  const auto resolved = scalar_slots(record, field);
  if (index >= resolved.slots.size() || !resolved.slots[index].valid) return std::nullopt;
  const auto& slot = resolved.slots[index];
  const auto& data = record.subrecords[slot.subrecord].data;
  const auto offset = field.scalar.embedded ? slot.offset : std::size_t{0};
  if (data.size() < offset + sizeof(std::uint32_t) ||
      (!field.scalar.embedded && data.size() != sizeof(std::uint32_t))) {
    throw schema::ScalarError(std::string(field.path) + " localized string id is not 4 bytes");
  }
  std::uint32_t id = 0;
  std::memcpy(&id, data.data() + offset, sizeof(id));
  return id;
}

static bool localized_id_used_elsewhere(const Plugin& plugin,
                                  const Record& own,
                                  std::size_t own_subrecord,
                                  std::size_t own_offset,
                                  localization::StringTableKind kind,
                                  std::uint32_t id) {
  bool used = false;
  visit_records(plugin, [&](const Record& record) {
    if (used || record.header.signature == sig_tes4) return;
    for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
      const auto& subrecord = record.subrecords[i];
      if (&record == &own && i == own_subrecord) continue;
      if (subrecord.data.size() != sizeof(id) ||
          !schema::is_localized_field(record.header.signature, subrecord.signature) ||
          localization::string_table_kind(record.header.signature, subrecord.signature) != kind) {
        continue;
      }
      std::uint32_t other = 0;
      std::memcpy(&other, subrecord.data.data(), sizeof(other));
      if (other == id) {
        used = true;
        return;
      }
    }
    for (const auto& field : schema::scalar_fields(record.header.signature)) {
      const auto& scalar = field.scalar;
      const bool is_string = scalar.storage == schema::ScalarStorage::zstring ||
                             scalar.storage == schema::ScalarStorage::fixed_string;
      if (!is_string || !(scalar.localized || schema::is_localized_field(field.record, scalar.subrecord)) ||
          localization::string_table_kind(record.header.signature, scalar.subrecord) != kind) {
        continue;
      }
      const auto resolved = schema::resolve_field_slots(record, schema::scalar_field_shape(scalar), scalar.address);
      for (const auto& slot : resolved.slots) {
        const auto offset = scalar.embedded ? slot.offset : std::size_t{0};
        const auto& data = record.subrecords[slot.subrecord].data;
        if (!slot.valid || (&record == &own && slot.subrecord == own_subrecord && offset == own_offset) ||
            data.size() < offset + sizeof(id)) {
          continue;
        }
        std::uint32_t other = 0;
        std::memcpy(&other, data.data() + offset, sizeof(other));
        if (other == id) {
          used = true;
          return;
        }
      }
    }
  });
  return used;
}

ScalarMutationStatus set_record_localized_string(Plugin& plugin,
                                                 const FormKey& record_key,
                                                 const schema::ScalarFieldDescriptor& field,
                                                 std::size_t index,
                                                 std::string_view stored_text,
                                                 localization::LocalizationTables& tables) {
  auto* record = find_mutable_record(plugin, record_key);
  if (record == nullptr) return ScalarMutationStatus::record_missing;
  const auto current = record_localized_string_id(plugin, *record, field, index);
  if (!current) return ScalarMutationStatus::subrecord_missing;

  auto& table = localization::table_for(tables, localization::string_table_kind(record->header.signature,
                                                                                field.scalar.subrecord));
  std::uint32_t id = 0;
  if (!stored_text.empty()) {
    // Constraint: an id is rewritten in place only when it is in this plugin's own table and no other localized subrecord of the plugin uses it; any other id, including a master's, gets a fresh entry.
    const bool own_id = *current != 0 && localization::find_string(table, *current) != nullptr;
    bool shared = false;
    if (own_id) {
      // Constraint: the shared-id scan walks the whole plugin, so it must run only for an id found in this plugin's own table.
      const auto own_slot = scalar_slots(*record, field).slots[index];
      shared = localized_id_used_elsewhere(plugin, *record, own_slot.subrecord,
                                           field.scalar.embedded ? own_slot.offset : std::size_t{0}, table.kind,
                                           *current);
    }
    if (own_id && !shared) {
      const auto* existing = localization::find_string(table, *current);
      const auto previous_text = existing != nullptr ? existing->text : std::vector<std::byte>{};
      static_cast<void>(localization::set_string(table, *current, stored_text));
      const auto* updated_entry = localization::find_string(table, *current);
      if (updated_entry != nullptr && updated_entry->text != previous_text) {
        mark_record_modified(plugin, *record);
        return ScalarMutationStatus::updated;
      }
      return ScalarMutationStatus::unchanged;
    } else {
      id = localization::add_string(table, stored_text);
    }
  }
  if (id == *current) return ScalarMutationStatus::unchanged;

  const auto resolved = scalar_slots(*record, field);
  const auto offset = field.scalar.embedded ? resolved.slots[index].offset : std::size_t{0};
  std::memcpy(record->subrecords[resolved.slots[index].subrecord].data.data() + offset, &id, sizeof(id));
  mark_record_modified(plugin, *record);
  return ScalarMutationStatus::updated;
}

std::optional<std::string> record_scalar_text(const Plugin& plugin,
                                              const Record& record,
                                              const schema::ScalarFieldDescriptor& field,
                                              std::size_t index) {
  require_scalar_record(record, field);
  const bool is_string = field.scalar.storage == schema::ScalarStorage::zstring ||
                         field.scalar.storage == schema::ScalarStorage::fixed_string;
  const auto resolved = scalar_slots(record, field);
  if (index >= resolved.slots.size() || !resolved.slots[index].valid) return std::nullopt;
  if (record_scalar_is_localized_string(plugin, field)) {
    throw schema::ScalarError(std::string(field.path) +
                              " is a localized string in a localized plugin");
  }
  const auto& slot = resolved.slots[index];
  auto decoded = schema::decode_scalar(
      schema::scalar_slot_bytes(record.subrecords[slot.subrecord].data, slot, field.scalar),
      field.scalar);
  return is_string ? scalar_text_to_utf8(field, decoded) : decoded;
}

std::size_t record_field_count(const Record& record, const schema::ScalarFieldDescriptor& field) {
  require_scalar_record(record, field);
  return scalar_slots(record, field).slots.size();
}

std::optional<std::vector<std::byte>> record_scalar_bytes(const Record& record,
                                                         const schema::ScalarFieldDescriptor& field,
                                                         std::size_t index) {
  require_scalar_record(record, field);
  const auto resolved = scalar_slots(record, field);
  if (index >= resolved.slots.size() || !resolved.slots[index].valid) return std::nullopt;
  const auto& slot = resolved.slots[index];
  const auto bytes =
      schema::scalar_slot_bytes(record.subrecords[slot.subrecord].data, slot, field.scalar);
  return std::vector<std::byte>(bytes.begin(), bytes.end());
}

std::optional<std::size_t> record_field_count(const Plugin& plugin,
                                              const FormKey& record_key,
                                              const schema::FormLinkFieldDescriptor& field) {
  const auto* record = find_record(plugin, record_key);
  if (record == nullptr) return std::nullopt;
  if (record->header.signature != field.record) {
    throw schema::FormLinkFieldError(std::string(field.path) + " does not apply to " +
                                     record->header.signature.to_string() + " records");
  }
  return formlink_slots(*record, field).slots.size();
}

std::optional<RawFormId> record_formlink_field_raw(const Record& record,
                                                   const schema::FormLinkFieldDescriptor& field,
                                                   std::size_t index) {
  if (record.header.signature != field.record) {
    throw schema::FormLinkFieldError(std::string(field.path) + " does not apply to " +
                                     record.header.signature.to_string() + " records");
  }
  const auto resolved = formlink_slots(record, field);
  if (index >= resolved.slots.size()) return std::nullopt;
  const auto& slot = resolved.slots[index];
  const auto& data = record.subrecords[slot.subrecord].data;
  // Constraint: the admitted short payload omits the optional trailing slot, so a slot past its end must read as a null link at that index.
  if (slot.misfit && field.payload_sizes[1] != 0 && data.size() == field.payload_sizes[1]) {
    return RawFormId{0};
  }
  if (!slot.valid) return std::nullopt;
  if (slot.offset + sizeof(std::uint32_t) > data.size()) return std::nullopt;
  std::uint32_t raw = 0;
  std::memcpy(&raw, data.data() + slot.offset, sizeof(raw));
  return RawFormId{raw};
}

std::optional<std::size_t> record_field_count(const Plugin& plugin,
                                              const FormKey& record_key,
                                              std::string_view path) {
  if (const auto scalar = schema::scalar_field_descriptor(path)) {
    return record_field_count(plugin, record_key, *scalar);
  }
  if (const auto link = schema::formlink_field_descriptor(path)) {
    return record_field_count(plugin, record_key, *link);
  }
  if (const auto list = schema::formlink_list_descriptor(
          Signature::from_string(path.substr(0, 4)), path)) {
    return schema::record_formlink_list_size(plugin, record_key, *list);
  }
  throw schema::ScalarError("unknown field path: " + std::string(path));
}

}
