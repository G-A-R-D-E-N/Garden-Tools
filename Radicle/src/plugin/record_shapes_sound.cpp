#include "fo4/plugin/field_access.hpp"
#include "fo4/plugin/placed_decode.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/schema/record_constraints.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/formlink_lists.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <charconv>
#include <cstring>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4 {
namespace {

using detail::locate_mutable_record;
using detail::mark_record_modified;

constexpr std::uint32_t k_auto_weapon = 0xED157AE3u;

bool after_file_names(Signature signature) {
  constexpr Signature tags[] = {Signature::from_string("ONAM"), Signature::from_string("CTDA"),
                                Signature::from_string("LNAM"), Signature::from_string("BNAM"),
                                Signature::from_string("DNAM"), Signature::from_string("ITMC"),
                                Signature::from_string("ITMS"), Signature::from_string("INTV"),
                                Signature::from_string("FNAM"), Signature::from_string("ITME")};
  for (const auto tag : tags) {
    if (signature == tag) return true;
  }
  return false;
}

bool after_values(Signature signature) {
  constexpr Signature tags[] = {Signature::from_string("DNAM"), Signature::from_string("ITMC"),
                                Signature::from_string("ITMS"), Signature::from_string("INTV"),
                                Signature::from_string("FNAM"), Signature::from_string("ITME")};
  for (const auto tag : tags) {
    if (signature == tag) return true;
  }
  return false;
}

std::optional<std::size_t> unique_subrecord(const Record& record, Signature signature) {
  std::optional<std::size_t> found;
  for (std::size_t at = 0; at < record.subrecords.size(); ++at) {
    if (record.subrecords[at].signature != signature) continue;
    if (found) return std::nullopt;
    found = at;
  }
  return found;
}

std::optional<std::uint32_t> subrecord_u32(const Record& record, std::size_t at) {
  const auto& data = record.subrecords[at].data;
  if (data.size() != 4) return std::nullopt;
  std::uint32_t value = 0;
  std::memcpy(&value, data.data(), sizeof(value));
  return value;
}

std::size_t file_name_position(const Record& record) {
  std::size_t after_last_file = record.subrecords.size();
  for (std::size_t at = 0; at < record.subrecords.size(); ++at) {
    if (record.subrecords[at].signature == sig_anam) after_last_file = at + 1;
  }
  if (after_last_file != record.subrecords.size()) return after_last_file;
  for (std::size_t at = 0; at < record.subrecords.size(); ++at) {
    if (after_file_names(record.subrecords[at].signature)) return at;
  }
  return record.subrecords.size();
}

std::size_t base_link_position(const Record& record) {
  for (std::size_t at = 0; at < record.subrecords.size(); ++at) {
    if (after_values(record.subrecords[at].signature)) return at;
  }
  return record.subrecords.size();
}

std::vector<std::byte> string_payload(std::string_view text) {
  std::vector<std::byte> out;
  out.reserve(text.size() + 1);
  for (const char ch : text) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  out.push_back(std::byte{0});
  return out;
}

bool discriminator_is_base(const Record& record) {
  const auto cnam = unique_subrecord(record, sig_cnam);
  if (!cnam) return false;
  const auto kind = subrecord_u32(record, *cnam);
  return kind.has_value() && *kind == k_auto_weapon;
}

}

SoundDescriptorMutationStatus add_sound_descriptor_file(Plugin& plugin,
                                                        const FormKey& descriptor,
                                                        std::string_view file,
                                                        std::size_t* out_index) {
  if (out_index != nullptr) *out_index = 0;
  auto* record = locate_mutable_record(plugin, descriptor);
  if (record == nullptr) return SoundDescriptorMutationStatus::record_missing;
  if (record->header.signature != sig_sndr) return SoundDescriptorMutationStatus::record_mismatch;
  if (file.find('\0') != std::string_view::npos) {
    throw schema::ScalarError("SNDR file name cannot contain an embedded NUL");
  }
  const auto position = file_name_position(*record);
  std::size_t added = 0;
  for (std::size_t at = 0; at < position; ++at) {
    if (record->subrecords[at].signature == sig_anam) ++added;
  }
  record->subrecords.insert(record->subrecords.begin() + static_cast<std::ptrdiff_t>(position),
                            Subrecord{sig_anam, string_payload(file), false});
  mark_record_modified(plugin, *record);
  if (out_index != nullptr) *out_index = added;
  return SoundDescriptorMutationStatus::updated;
}

SoundDescriptorMutationStatus remove_sound_descriptor_file(Plugin& plugin,
                                                           const FormKey& descriptor,
                                                           std::size_t index) {
  auto* record = locate_mutable_record(plugin, descriptor);
  if (record == nullptr) return SoundDescriptorMutationStatus::record_missing;
  if (record->header.signature != sig_sndr) return SoundDescriptorMutationStatus::record_mismatch;
  std::vector<std::size_t> positions;
  for (std::size_t at = 0; at < record->subrecords.size(); ++at) {
    if (record->subrecords[at].signature == sig_anam) positions.push_back(at);
  }
  if (positions.empty()) return SoundDescriptorMutationStatus::subrecord_missing;
  if (index >= positions.size()) return SoundDescriptorMutationStatus::index_out_of_range;
  record->subrecords.erase(record->subrecords.begin() +
                           static_cast<std::ptrdiff_t>(positions[index]));
  mark_record_modified(plugin, *record);
  return SoundDescriptorMutationStatus::updated;
}

SoundDescriptorMutationStatus set_sound_descriptor_file(Plugin& plugin,
                                                        const FormKey& descriptor,
                                                        std::size_t index,
                                                        std::string_view file) {
  auto* record = locate_mutable_record(plugin, descriptor);
  if (record == nullptr) return SoundDescriptorMutationStatus::record_missing;
  if (record->header.signature != sig_sndr) return SoundDescriptorMutationStatus::record_mismatch;
  if (file.find('\0') != std::string_view::npos) {
    throw schema::ScalarError("SNDR file name cannot contain an embedded NUL");
  }
  std::size_t seen = 0;
  for (std::size_t at = 0; at < record->subrecords.size(); ++at) {
    if (record->subrecords[at].signature != sig_anam) continue;
    if (seen != index) {
      ++seen;
      continue;
    }
    auto payload = string_payload(file);
    if (record->subrecords[at].data == payload) {
      return SoundDescriptorMutationStatus::unchanged;
    }
    record->subrecords[at].data = std::move(payload);
    mark_record_modified(plugin, *record);
    return SoundDescriptorMutationStatus::updated;
  }
  return record->subrecords.empty() ? SoundDescriptorMutationStatus::subrecord_missing
                                    : SoundDescriptorMutationStatus::index_out_of_range;
}

SoundDescriptorMutationStatus add_sound_descriptor_base(Plugin& plugin,
                                                        const FormKey& descriptor,
                                                        const FormKey& target) {
  auto* record = locate_mutable_record(plugin, descriptor);
  if (record == nullptr) return SoundDescriptorMutationStatus::record_missing;
  if (record->header.signature != sig_sndr) return SoundDescriptorMutationStatus::record_mismatch;
  if (!discriminator_is_base(*record)) return SoundDescriptorMutationStatus::discriminator_unproven;
  if (target.owner().empty()) {
    throw schema::ScalarError("SNDR Base Descriptor target is required");
  }
  if (target.owner() == plugin.key) {
    const auto* local = find_record(plugin, target);
    if (local == nullptr || local->header.signature != sig_sndr) {
      throw schema::FormLinkFieldError("SNDR Base Descriptor target type is not allowed");
    }
  }
  std::size_t bnam_count = 0;
  for (const auto& sub : record->subrecords) {
    if (sub.signature == sig_bnam) ++bnam_count;
  }
  if (bnam_count != 0) return SoundDescriptorMutationStatus::already_present;
  const auto raw = encode_plugin_form_id(target, plugin_form_id_context(plugin)).value();
  std::vector<std::byte> payload(4, std::byte{0});
  for (std::size_t byte = 0; byte < 4; ++byte) {
    payload[byte] = std::byte{static_cast<std::uint8_t>((raw >> (8 * byte)) & 0xFFu)};
  }
  const auto position = base_link_position(*record);
  record->subrecords.insert(record->subrecords.begin() + static_cast<std::ptrdiff_t>(position),
                            Subrecord{sig_bnam, std::move(payload), false});
  mark_record_modified(plugin, *record);
  return SoundDescriptorMutationStatus::updated;
}

SoundDescriptorMutationStatus remove_sound_descriptor_base(Plugin& plugin,
                                                           const FormKey& descriptor) {
  auto* record = locate_mutable_record(plugin, descriptor);
  if (record == nullptr) return SoundDescriptorMutationStatus::record_missing;
  if (record->header.signature != sig_sndr) return SoundDescriptorMutationStatus::record_mismatch;
  if (!discriminator_is_base(*record)) return SoundDescriptorMutationStatus::discriminator_unproven;
  std::optional<std::size_t> bnam;
  for (std::size_t at = 0; at < record->subrecords.size(); ++at) {
    if (record->subrecords[at].signature != sig_bnam) continue;
    if (bnam) return SoundDescriptorMutationStatus::payload_unproven;
    bnam = at;
  }
  if (!bnam) return SoundDescriptorMutationStatus::subrecord_missing;
  if (record->subrecords[*bnam].data.size() != 4) {
    return SoundDescriptorMutationStatus::payload_unproven;
  }
  record->subrecords.erase(record->subrecords.begin() + static_cast<std::ptrdiff_t>(*bnam));
  mark_record_modified(plugin, *record);
  return SoundDescriptorMutationStatus::updated;
}

}

namespace fo4 {
namespace {

[[noreturn]] void fail(const Record& record, Signature signature, const std::string& message) {
  throw RecordShapeError(record.header.signature.to_string() + " " + record.form_key.to_string() + " " +
                         signature.to_string() + " " + message);
}

const Subrecord* unique(const Record& record, Signature signature) {
  const Subrecord* found = nullptr;
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != signature) continue;
    if (found != nullptr) fail(record, signature, "appears more than once");
    found = &subrecord;
  }
  return found;
}

const Subrecord* sized(const Record& record, Signature signature, std::size_t size) {
  const auto* subrecord = unique(record, signature);
  if (subrecord != nullptr && subrecord->data.size() != size) {
    fail(record, signature, "must be " + std::to_string(size) + " bytes");
  }
  return subrecord;
}

std::uint32_t u32(const Subrecord& subrecord, std::size_t offset) {
  std::uint32_t value = 0;
  std::memcpy(&value, subrecord.data.data() + offset, 4);
  return value;
}

float f32(const Subrecord& subrecord, std::size_t offset) {
  float value = 0.0f;
  std::memcpy(&value, subrecord.data.data() + offset, 4);
  return value;
}

}

std::vector<SoundRateFile> parse_sound_rate_files(const Record& record) {
  const auto* count = sized(record, sig_itmc, 4);
  std::vector<SoundRateFile> out;
  int state = 0;
  SoundRateFile rate;
  for (const auto& sub : record.subrecords) {
    if (sub.signature == sig_itms) {
      if (state != 0 || !sub.data.empty()) fail(record, sub.signature, "invalid rate start");
      state = 1;
    } else if (sub.signature == sig_intv) {
      if (state != 1 || sub.data.size() != 4) fail(record, sub.signature, "invalid rate RPM");
      rate.rpm = u32(sub, 0);
      state = 2;
    } else if (sub.signature == sig_fnam) {
      if (state != 2) fail(record, sub.signature, "rate filename is out of order");
      const auto file = zstring_view(sub);
      if (!file) fail(record, sub.signature, "must be a single NUL-terminated string");
      rate.file = *file;
      state = 3;
    } else if (sub.signature == sig_itme) {
      if (state != 3 || !sub.data.empty()) fail(record, sub.signature, "invalid rate end");
      out.push_back(rate);
      state = 0;
    }
  }
  if (state != 0 || (count ? u32(*count, 0) != out.size() : !out.empty())) {
    fail(record, sig_itmc, "rate group count does not match complete blocks");
  }
  return out;
}

std::optional<SoundRepeat> parse_sound_repeat(const Record& record) {
  if (const auto* sub = unique(record, sig_rept)) {
    if (sub->data.size() != 8 && sub->data.size() != 9) fail(record, sub->signature, "must be eight or nine bytes");
    SoundRepeat repeat{f32(*sub, 0), f32(*sub, 4), std::nullopt};
    if (sub->data.size() == 9) repeat.stackable = std::to_integer<std::uint8_t>(sub->data[8]);
    return repeat;
  }
  return std::nullopt;
}

std::array<std::uint32_t, 5> parse_footstep_counts(const Record& record) {
  std::array<std::uint32_t, 5> out{};
  const auto* count = sized(record, sig_xcnt, 20);
  const auto* data = unique(record, sig_data);
  if (!count && !data) return out;
  if (!count || !data) fail(record, sig_data, "requires both counts and links");
  std::uint64_t total = 0;
  for (std::size_t i = 0; i < out.size(); ++i) {
    out[i] = u32(*count, i * 4);
    total += out[i];
  }
  if (total * 4 != data->data.size()) fail(record, sig_data, "does not match the five category counts");
  return out;
}

}
