#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <stdexcept>
#include <string_view>
#include <vector>

#include "fo4/localization/strings.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/schema/record_constraints.hpp"

namespace fo4 {

class RecordShapeError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

struct SoundRateFile {
  std::uint32_t rpm{0};
  std::string_view file;
};

struct SoundRepeat {
  float min_time{0};
  float max_time{0};
  std::optional<std::uint8_t> stackable;
};

std::vector<SoundRateFile> parse_sound_rate_files(const Record& record);
std::optional<SoundRepeat> parse_sound_repeat(const Record& record);
std::array<std::uint32_t, 5> parse_footstep_counts(const Record& record);

}

namespace fo4 {

enum class SoundDescriptorMutationStatus {
  updated,
  unchanged,
  record_missing,
  record_mismatch,
  discriminator_unproven,
  already_present,
  subrecord_missing,
  index_out_of_range,
  payload_unproven,
};

// Constraint: file names are the SNDR ANAM array, inserted after the last ANAM and before the descriptors.
SoundDescriptorMutationStatus add_sound_descriptor_file(Plugin& plugin,
                                                        const FormKey& descriptor,
                                                        std::string_view file,
                                                        std::size_t* out_index = nullptr);

SoundDescriptorMutationStatus remove_sound_descriptor_file(Plugin& plugin,
                                                           const FormKey& descriptor,
                                                           std::size_t index);

SoundDescriptorMutationStatus set_sound_descriptor_file(Plugin& plugin,
                                                        const FormKey& descriptor,
                                                        std::size_t index,
                                                        std::string_view file);

// Constraint: the BNAM base-descriptor arm exists only when CNAM is AutoWeapon; other kinds keep the values struct.
SoundDescriptorMutationStatus add_sound_descriptor_base(Plugin& plugin,
                                                        const FormKey& descriptor,
                                                        const FormKey& target);

SoundDescriptorMutationStatus remove_sound_descriptor_base(Plugin& plugin,
                                                           const FormKey& descriptor);

}  // namespace fo4

namespace fo4 {

enum class SubrecordAddStatus {
  added,
  already_present,
  record_missing,
  not_authorable,
  unknown_order,
  no_default,
};

enum class SubrecordRemoveStatus {
  removed,
  record_missing,
  absent,
  below_minimum,
  not_authorable,
  unknown_order,
};

enum class RecordCreateStatus {
  created,
  not_authorable,
  no_default,
  invalid_editor_id,
  preflight_failed,
};

struct RecordCreateResult {
  RecordCreateStatus status{RecordCreateStatus::not_authorable};
  FormKey key{};
};

enum class SubrecordBytesStatus {
  replaced,
  appended,
  record_missing,
  occurrence_out_of_range,
};

enum class RawRecordStatus {
  created,
  not_creatable,
  nested_placement,
};

struct RawRecordResult {
  RawRecordStatus status{RawRecordStatus::not_creatable};
  FormKey key{};
};

// Requires: payload is stored unvalidated; occurrence equal to the current count appends at the record end.
SubrecordBytesStatus set_record_subrecord_bytes(Plugin& plugin,
                                                const FormKey& record_key,
                                                Signature subrecord,
                                                std::size_t occurrence,
                                                std::span<const std::byte> bytes);

// Requires: the stored bytes are written after the declared size without compression, so a broken zlib stream or a wrong declared size survives; the subrecords are ignored on write and a later subrecord edit does not change the payload.
bool set_record_raw_compressed_payload(Plugin& plugin,
                                       const FormKey& record_key,
                                       std::uint32_t declared_size,
                                       std::span<const std::byte> bytes);

// Requires: a top-level record only; form_version 0 keeps the plugin form version.
RawRecordResult create_raw_record(Plugin& plugin, Signature record, std::uint16_t form_version);

SubrecordAddStatus add_record_subrecord(Plugin& plugin, const FormKey& record_key, Signature subrecord);

SubrecordRemoveStatus remove_record_subrecord(Plugin& plugin,
                                              const FormKey& record_key,
                                              Signature subrecord,
                                              std::size_t occurrence);

RecordCreateResult create_record(Plugin& plugin, Signature record, std::string_view editor_id);

SubrecordAddStatus add_record_subrecord(Plugin& plugin,
                                        const FormKey& record_key,
                                        Signature subrecord,
                                        std::span<const schema::SubrecordAuthoringConstraint> rules);

SubrecordRemoveStatus remove_record_subrecord(Plugin& plugin,
                                              const FormKey& record_key,
                                              Signature subrecord,
                                              std::size_t occurrence,
                                              std::span<const schema::SubrecordAuthoringConstraint> rules);

RecordCreateResult create_record(Plugin& plugin,
                                 Signature record,
                                 std::string_view editor_id,
                                 std::span<const schema::SubrecordAuthoringConstraint> rules);

struct LocalizedRowId {
  Signature subrecord{};
  std::uint32_t id{0};
};

RecordCreateResult create_record_with_localized_rows(Plugin& plugin,
                                                     Signature record,
                                                     std::string_view editor_id,
                                                     std::span<const LocalizedRowId> localized_ids);

RecordCreateResult create_record_with_localized_rows(Plugin& plugin,
                                                     Signature record,
                                                     std::string_view editor_id,
                                                     std::span<const LocalizedRowId> localized_ids,
                                                     std::span<const schema::SubrecordAuthoringConstraint> rules);

// Constraint: every required localized row is reserved in the supplied tables before the record is built, and a
// refusal must leave neither a record nor a dangling row behind.
RecordCreateResult create_record_with_string_rows(Plugin& plugin,
                                                 Signature record,
                                                 std::string_view editor_id,
                                                 localization::LocalizationTables& tables);

}  // namespace fo4
