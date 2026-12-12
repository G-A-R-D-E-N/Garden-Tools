#include "fo4/binary/raw.hpp"
#include "formlink_segments.hpp"
#include <algorithm>
#include <cstring>
#include <iterator>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/plugin_core/reader.hpp"
#include <cstdint>
#include "fo4/schema/formlink_slots.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/binary/checked.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include <charconv>
#include <cstddef>
#include <string_view>
#include <system_error>

namespace fo4::schema::detail {
namespace {

using fo4::binary::raw::read_u32;
using fo4::binary::raw::write_u16;
using fo4::binary::raw::write_u32;

std::optional<std::size_t> subrecord_index(const Record& record, Signature signature) {
  for (std::size_t index = 0; index < record.subrecords.size(); ++index) {
    if (record.subrecords[index].signature == signature) return index;
  }
  return std::nullopt;
}

std::span<const std::uint32_t> segment_counters(
    const FormLinkListDescriptor& descriptor) noexcept {
  return {generated_packed_segment_counters().data() + descriptor.first_segment,
          descriptor.segment_count};
}

std::vector<std::uint32_t> segment_counts(const FormLinkListDescriptor& descriptor,
                                          const Subrecord& counter) {
  if (counter.data.size() != descriptor.counter_payload_size) {
    throw FormLinkListError(std::string(descriptor.path) +
                            " counter subrecord has the wrong size");
  }
  const auto offsets = segment_counters(descriptor);
  std::vector<std::uint32_t> counts;
  counts.reserve(offsets.size());
  for (const auto offset : offsets) {
    counts.push_back(read_u32(counter.data, offset));
  }
  return counts;
}

std::size_t element_end(const Record& record,
                        const FormLinkListDescriptor& descriptor,
                        std::size_t position) {
  std::size_t end = position + 1;
  while (descriptor.element_tail != Signature{} && end < record.subrecords.size() &&
         record.subrecords[end].signature == descriptor.element_tail) {
    ++end;
  }
  return end;
}

void insert_counter(Record& record,
                    const FormLinkListDescriptor& descriptor,
                    Subrecord counter) {
  const auto array_index = subrecord_index(record, descriptor.subrecord);
  const std::size_t insertion = array_index.value_or(record.subrecords.size());
  record.subrecords.insert(
      record.subrecords.begin() + static_cast<std::ptrdiff_t>(insertion),
      std::move(counter));
}

}

PackedSegment packed_segment(const Record& record,
                             const FormLinkListDescriptor& descriptor) {
  const auto array_index = subrecord_index(record, descriptor.subrecord);
  std::size_t elements = 0;
  if (array_index.has_value()) {
    const auto& data = record.subrecords[*array_index].data;
    if (data.size() % 4 != 0) {
      throw FormLinkListError(descriptor.record.to_string() + " " +
                              std::string(descriptor.path) +
                              " packed array length must be a multiple of four bytes");
    }
    elements = data.size() / 4;
  }
  if (descriptor.segment_count == 0) {
    return PackedSegment{0, elements};
  }

  const auto counter_index = subrecord_index(record, descriptor.counter);
  if (!counter_index.has_value()) {
    if (elements != 0) {
      throw FormLinkListError(std::string(descriptor.path) +
                              " has links without a counter subrecord");
    }
    return PackedSegment{0, 0};
  }
  const auto counts = segment_counts(descriptor, record.subrecords[*counter_index]);
  if (descriptor.segment_index >= counts.size()) {
    throw FormLinkListError(std::string(descriptor.path) +
                            " segment index is out of range");
  }
  std::size_t base = 0;
  std::size_t total = 0;
  for (std::size_t index = 0; index < counts.size(); ++index) {
    if (index < descriptor.segment_index) base += counts[index];
    total += counts[index];
  }
  if (total != elements) {
    throw FormLinkListError(std::string(descriptor.path) +
                            " counters do not match the link array");
  }
  return PackedSegment{base, counts[descriptor.segment_index]};
}

void reconcile_counter(Record& record,
                       const FormLinkListDescriptor& descriptor,
                       std::uint32_t count) {
  if (descriptor.counter == Signature{}) return;
  const auto counter_index = subrecord_index(record, descriptor.counter);
  if (descriptor.counter_offset != 0) {
    if (count > 0xFFFFu) {
      throw FormLinkListError(std::string(descriptor.path) + " count does not fit the counter field");
    }
    if (!counter_index.has_value()) {
      throw FormLinkListError(std::string(descriptor.path) +
                              " counter subrecord is missing from the record");
    }
    auto& data = record.subrecords[*counter_index].data;
    if (data.size() < descriptor.counter_offset + 2) {
      throw FormLinkListError(std::string(descriptor.path) +
                              " counter subrecord is too short for the count");
    }
    write_u16(data, descriptor.counter_offset, static_cast<std::uint16_t>(count));
    return;
  }
  if (descriptor.segment_count == 0) {
    if (count == 0 && descriptor.storage == FormLinkListStorage::packed_array) {
      if (counter_index.has_value()) {
        record.subrecords.erase(record.subrecords.begin() +
                                static_cast<std::ptrdiff_t>(*counter_index));
      }
      return;
    }
    if (counter_index.has_value()) {
      auto& data = record.subrecords[*counter_index].data;
      data.resize(4);
      write_u32(data, 0, count);
      return;
    }
    if (count == 0) return;
    Subrecord counter;
    counter.signature = descriptor.counter;
    counter.data.resize(4);
    write_u32(counter.data, 0, count);
    insert_counter(record, descriptor, std::move(counter));
    return;
  }

  const auto offsets = segment_counters(descriptor);
  const std::size_t counter_offset = offsets[descriptor.segment_index];
  if (counter_index.has_value()) {
    auto& data = record.subrecords[*counter_index].data;
    if (data.size() != descriptor.counter_payload_size) {
      throw FormLinkListError(std::string(descriptor.path) +
                              " counter subrecord has the wrong size");
    }
    write_u32(data, counter_offset, count);
    return;
  }
  if (count == 0) return;
  Subrecord counter;
  counter.signature = descriptor.counter;
  counter.data.assign(descriptor.counter_payload_size, std::byte{0});
  write_u32(counter.data, counter_offset, count);
  insert_counter(record, descriptor, std::move(counter));
}

void erase_list_element(Record& record,
                        const FormLinkListDescriptor& descriptor,
                        std::size_t position) {
  const auto end = element_end(record, descriptor, position);
  record.subrecords.erase(record.subrecords.begin() + static_cast<std::ptrdiff_t>(position),
                          record.subrecords.begin() + static_cast<std::ptrdiff_t>(end));
}

void move_list_element(Record& record,
                       const FormLinkListDescriptor& descriptor,
                       const std::vector<std::size_t>& positions,
                       std::size_t from,
                       std::size_t to) {
  const auto at = [&record](std::size_t index) {
    return record.subrecords.begin() + static_cast<std::ptrdiff_t>(index);
  };
  std::vector<std::vector<Subrecord>> gaps;
  std::vector<std::vector<Subrecord>> blocks;
  std::size_t cursor = positions.front();
  for (const auto position : positions) {
    const auto end = element_end(record, descriptor, position);
    gaps.emplace_back(at(cursor), at(position));
    blocks.emplace_back(at(position), at(end));
    cursor = end;
  }
  auto moving = std::move(blocks[from]);
  blocks.erase(blocks.begin() + static_cast<std::ptrdiff_t>(from));
  blocks.insert(blocks.begin() + static_cast<std::ptrdiff_t>(to), std::move(moving));

  std::vector<Subrecord> rebuilt;
  for (std::size_t index = 0; index < blocks.size(); ++index) {
    std::move(gaps[index].begin(), gaps[index].end(), std::back_inserter(rebuilt));
    std::move(blocks[index].begin(), blocks[index].end(), std::back_inserter(rebuilt));
  }
  const auto first = positions.front();
  record.subrecords.erase(at(first), at(cursor));
  record.subrecords.insert(at(first), std::make_move_iterator(rebuilt.begin()),
                           std::make_move_iterator(rebuilt.end()));
}

}

namespace fo4::schema {

std::optional<std::vector<FormKey>> record_formlink_list_values(
    const Plugin& plugin,
    const FormKey& record_key,
    const FormLinkListDescriptor& descriptor) {
  const auto count = record_formlink_list_size(plugin, record_key, descriptor);
  if (!count) return std::nullopt;
  const auto* record = find_record(plugin, record_key);
  const std::size_t base =
      descriptor.segment_count == 0
          ? 0
          : detail::packed_segment(*record, descriptor).base;
  FieldShape shape;
  shape.subrecord = descriptor.subrecord;
  shape.width = sizeof(std::uint32_t);
  shape.whole_payload = descriptor.storage == FormLinkListStorage::per_subrecord;
  FieldAddress address;
  address.repeated = shape.whole_payload;
  address.stride = shape.whole_payload ? 0 : sizeof(std::uint32_t);
  const auto resolved = resolve_field_slots(*record, shape, address);
  const bool sized = descriptor.segment_count == 0
                         ? resolved.slots.size() == *count
                         : resolved.slots.size() >= base + *count;
  if (resolved.duplicate || resolved.malformed || resolved.misaligned || !sized) {
    throw FormLinkListError(std::string(descriptor.path) + " has invalid list storage");
  }
  std::vector<FormKey> values;
  values.reserve(*count);
  const auto context = plugin_form_id_context(plugin);
  for (std::size_t index = base; index < base + *count; ++index) {
    const auto& slot = resolved.slots[index];
    if (!slot.valid) throw FormLinkListError(std::string(descriptor.path) + " has invalid list element storage");
    std::uint32_t raw = 0;
    std::memcpy(&raw, record->subrecords[slot.subrecord].data.data() + slot.offset, sizeof(raw));
    values.push_back(resolve_plugin_form_id(RawFormId{raw}, context));
  }
  return values;
}

}

namespace fo4::schema {
namespace {

std::optional<std::size_t> ordinal_index(const Record& record, Signature subrecord, std::size_t ordinal) {
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
    if (record.subrecords[i].signature != subrecord) continue;
    if (ordinal == 0) return i;
    --ordinal;
  }
  return std::nullopt;
}

}

std::optional<FormLinkFieldDescriptor> formlink_field_at(
    std::span<const FormLinkFieldDescriptor> fields,
    const Record& record,
    Signature subrecord,
    std::size_t ordinal,
    std::size_t offset) {
  for (const auto& field : fields) {
    if (field.subrecord != subrecord) continue;
    if (field.max_form_version != 0 && record.header.form_version >= field.max_form_version) continue;
    if (record.header.form_version < field.min_form_version) continue;
    const auto& address = field.address;
    if (!discriminator_guarded(address.when)) {
      const bool strided = address.stride != 0;
      const bool slot_matches =
          strided ? offset >= address.array_offset &&
                        (offset - address.array_offset) % address.stride == field.offset
                  : field.offset == offset;
      if (slot_matches) return field;
      continue;
    }
    FieldShape shape;
    shape.subrecord = field.subrecord;
    shape.offset = field.offset;
    shape.width = sizeof(std::uint32_t);
    const auto index = ordinal_index(record, subrecord, ordinal);
    if (!index) continue;
    const auto resolved = resolve_field_slots(record, shape, address);
    for (const auto& slot : resolved.slots) {
      if (slot.valid && slot.subrecord == *index && slot.offset == offset) return field;
    }
  }
  return std::nullopt;
}

}

namespace fo4::schema {
namespace {

bool parse_index(std::string_view text, std::size_t& value) noexcept {
  if (text.empty()) return false;
  const auto* begin = text.data();
  const auto* end = begin + text.size();
  const auto [ptr, error] = std::from_chars(begin, end, value, 10);
  return error == std::errc{} && ptr == end;
}

std::optional<ScopedNestedFormLinkListPath> parse_scoped_path(
    std::string_view path) noexcept {
  for (const auto& descriptor : generated_nested_formlink_lists()) {
    if (!path.starts_with(descriptor.container_path)) continue;
    auto cursor = descriptor.container_path.size();
    if (cursor >= path.size() || path[cursor] != '[') continue;
    const auto close = path.find(']', cursor + 1);
    if (close == std::string_view::npos) continue;

    std::size_t container_index = 0;
    if (!parse_index(path.substr(cursor + 1, close - cursor - 1), container_index)) {
      continue;
    }
    if (close + 2 > path.size() || path[close + 1] != '\\') continue;
    cursor = close + 2;
    if (path.substr(cursor) != descriptor.member) continue;
    return ScopedNestedFormLinkListPath{descriptor, container_index};
  }
  return std::nullopt;
}

using fo4::detail::find_mutable_record;

using fo4::binary::checked::read_u32;

void write_u32(std::vector<std::byte>& data, std::uint32_t value) {
  std::memcpy(data.data(), &value, sizeof(value));
}

void mark_modified(Plugin& plugin, Record& record) {
  record.original_range.clear();
  record.header.data_size = 0;
  record.uncompressed_size = 0;
  plugin.original_range.clear();
}

struct GroupRange {
  std::size_t begin{0};
  std::size_t terminator{0};
};

std::optional<GroupRange> terminated_group_range(
    const Record& record,
    const NestedFormLinkListDescriptor& descriptor,
    std::size_t container_index) {
  std::size_t begin = 0;
  std::size_t ordinal = 0;
  for (std::size_t index = 0; index < record.subrecords.size(); ++index) {
    const auto& subrecord = record.subrecords[index];
    if (subrecord.signature != descriptor.terminator) continue;
    if (subrecord.data.size() != descriptor.terminator_size) {
      throw FormLinkListError(
          descriptor.record.to_string() + " " +
          std::string(descriptor.container_path) +
          " terminator " + descriptor.terminator.to_string() +
          " has unexpected storage size");
    }
    if (ordinal == container_index) {
      return GroupRange{begin, index};
    }
    ++ordinal;
    begin = index + 1;
  }
  return std::nullopt;
}

std::vector<std::size_t> matching_positions(
    const Record& record,
    const NestedFormLinkListDescriptor& descriptor,
    const GroupRange& range) {
  std::vector<std::size_t> positions;
  for (std::size_t index = range.begin; index < range.terminator; ++index) {
    const auto& subrecord = record.subrecords[index];
    if (subrecord.signature != descriptor.subrecord) continue;
    if (subrecord.data.size() != 4) {
      throw FormLinkListError(
          descriptor.record.to_string() + " " +
          std::string(descriptor.container_path) + "\\" +
          std::string(descriptor.member) +
          " element storage must be exactly four bytes");
    }
    positions.push_back(index);
  }
  return positions;
}

FormLinkListMutationStatus validate_record_and_target(
    Plugin& plugin,
    const FormKey& record_key,
    const NestedFormLinkListDescriptor& descriptor,
    const FormKey* target,
    Record*& record) {
  record = find_mutable_record(plugin, record_key);
  if (record == nullptr) return FormLinkListMutationStatus::record_missing;
  if (record->header.signature != descriptor.record) {
    return FormLinkListMutationStatus::record_mismatch;
  }
  if (target != nullptr && target->owner() == plugin.key) {
    const auto* local_target = find_record(plugin, *target);
    if (local_target == nullptr ||
        !nested_formlink_list_target_allowed(
            descriptor, local_target->header.signature)) {
      return FormLinkListMutationStatus::target_type_mismatch;
    }
  }
  return FormLinkListMutationStatus::unchanged;
}

Subrecord encoded_element(const NestedFormLinkListDescriptor& descriptor,
                          RawFormId encoded) {
  Subrecord subrecord;
  subrecord.signature = descriptor.subrecord;
  subrecord.data.resize(4);
  write_u32(subrecord.data, encoded.value());
  return subrecord;
}

}

std::optional<ScopedNestedFormLinkListPath> scoped_nested_formlink_list_path(
    std::string_view path) noexcept {
  return parse_scoped_path(path);
}

std::optional<IndexedNestedFormLinkListPath> indexed_nested_formlink_list_path(
    std::string_view path) noexcept {
  if (path.empty() || path.back() != ']') return std::nullopt;
  const auto element_open = path.rfind('[');
  if (element_open == std::string_view::npos || element_open == 0) {
    return std::nullopt;
  }
  std::size_t element_index = 0;
  if (!parse_index(
          path.substr(element_open + 1, path.size() - element_open - 2),
          element_index)) {
    return std::nullopt;
  }
  const auto scoped = parse_scoped_path(path.substr(0, element_open));
  if (!scoped.has_value()) return std::nullopt;
  return IndexedNestedFormLinkListPath{
      scoped->descriptor, scoped->container_index, element_index};
}

std::span<const Signature> nested_formlink_list_targets(
    const NestedFormLinkListDescriptor& descriptor) noexcept {
  return {generated_formlink_list_targets().data() + descriptor.first_target,
          descriptor.target_count};
}

bool nested_formlink_list_target_allowed(
    const NestedFormLinkListDescriptor& descriptor,
    Signature signature) noexcept {
  const auto targets = nested_formlink_list_targets(descriptor);
  return std::find(targets.begin(), targets.end(), signature) != targets.end();
}

std::optional<std::size_t> record_nested_formlink_list_size(
    const Plugin& plugin,
    const FormKey& record_key,
    const NestedFormLinkListDescriptor& descriptor,
    std::size_t container_index) {
  const auto* record = find_record(plugin, record_key);
  if (record == nullptr) return std::nullopt;
  if (record->header.signature != descriptor.record) {
    throw FormLinkListError(
        std::string(descriptor.container_path) + " does not apply to " +
        record->header.signature.to_string() + " records");
  }
  const auto range = terminated_group_range(*record, descriptor, container_index);
  if (!range.has_value()) return std::nullopt;
  return matching_positions(*record, descriptor, *range).size();
}

FormLinkListMutationStatus set_record_nested_formlink_list_element(
    Plugin& plugin,
    const FormKey& record_key,
    const NestedFormLinkListDescriptor& descriptor,
    std::size_t container_index,
    std::size_t index,
    const FormKey& target) {
  auto next = plugin;
  Record* record = nullptr;
  const auto validation =
      validate_record_and_target(next, record_key, descriptor, &target, record);
  if (validation != FormLinkListMutationStatus::unchanged) return validation;

  const auto range = terminated_group_range(*record, descriptor, container_index);
  if (!range.has_value()) {
    return FormLinkListMutationStatus::container_index_out_of_range;
  }
  const auto positions = matching_positions(*record, descriptor, *range);
  if (index >= positions.size()) {
    return FormLinkListMutationStatus::index_out_of_range;
  }

  const auto context = plugin_form_id_context(next);
  const auto encoded = encode_plugin_form_id(target, context);
  auto& subrecord = record->subrecords[positions[index]];
  if (read_u32(subrecord.data) == encoded.value()) {
    return FormLinkListMutationStatus::unchanged;
  }
  write_u32(subrecord.data, encoded.value());
  mark_modified(next, *record);
  plugin = std::move(next);
  return FormLinkListMutationStatus::updated;
}

FormLinkListMutationStatus insert_record_nested_formlink_list_element(
    Plugin& plugin,
    const FormKey& record_key,
    const NestedFormLinkListDescriptor& descriptor,
    std::size_t container_index,
    std::size_t index,
    const FormKey& target) {
  if (!descriptor.can_insert) {
    return FormLinkListMutationStatus::insertion_boundary_unavailable;
  }

  auto next = plugin;
  Record* record = nullptr;
  const auto validation =
      validate_record_and_target(next, record_key, descriptor, &target, record);
  if (validation != FormLinkListMutationStatus::unchanged) return validation;

  const auto range = terminated_group_range(*record, descriptor, container_index);
  if (!range.has_value()) {
    return FormLinkListMutationStatus::container_index_out_of_range;
  }
  const auto positions = matching_positions(*record, descriptor, *range);
  if (index > positions.size()) {
    return FormLinkListMutationStatus::index_out_of_range;
  }

  const auto context = plugin_form_id_context(next);
  const auto encoded = encode_plugin_form_id(target, context);
  std::size_t insertion = range->terminator;
  if (index < positions.size()) {
    insertion = positions[index];
  } else if (!positions.empty()) {
    insertion = positions.back() + 1;
  }
  record->subrecords.insert(
      record->subrecords.begin() + static_cast<std::ptrdiff_t>(insertion),
      encoded_element(descriptor, encoded));
  mark_modified(next, *record);
  plugin = std::move(next);
  return FormLinkListMutationStatus::updated;
}

FormLinkListMutationStatus remove_record_nested_formlink_list_element(
    Plugin& plugin,
    const FormKey& record_key,
    const NestedFormLinkListDescriptor& descriptor,
    std::size_t container_index,
    std::size_t index) {
  auto next = plugin;
  Record* record = nullptr;
  const auto validation =
      validate_record_and_target(next, record_key, descriptor, nullptr, record);
  if (validation != FormLinkListMutationStatus::unchanged) return validation;

  const auto range = terminated_group_range(*record, descriptor, container_index);
  if (!range.has_value()) {
    return FormLinkListMutationStatus::container_index_out_of_range;
  }
  const auto positions = matching_positions(*record, descriptor, *range);
  if (index >= positions.size()) {
    return FormLinkListMutationStatus::index_out_of_range;
  }

  record->subrecords.erase(
      record->subrecords.begin() + static_cast<std::ptrdiff_t>(positions[index]));
  mark_modified(next, *record);
  plugin = std::move(next);
  return FormLinkListMutationStatus::updated;
}

FormLinkListMutationStatus move_record_nested_formlink_list_element(
    Plugin& plugin,
    const FormKey& record_key,
    const NestedFormLinkListDescriptor& descriptor,
    std::size_t container_index,
    std::size_t from,
    std::size_t to) {
  auto next = plugin;
  Record* record = nullptr;
  const auto validation =
      validate_record_and_target(next, record_key, descriptor, nullptr, record);
  if (validation != FormLinkListMutationStatus::unchanged) return validation;

  const auto range = terminated_group_range(*record, descriptor, container_index);
  if (!range.has_value()) {
    return FormLinkListMutationStatus::container_index_out_of_range;
  }
  const auto positions = matching_positions(*record, descriptor, *range);
  if (from >= positions.size() || to >= positions.size()) {
    return FormLinkListMutationStatus::index_out_of_range;
  }
  if (from == to) return FormLinkListMutationStatus::unchanged;

  auto moving = record->subrecords[positions[from]].data;
  if (from < to) {
    for (std::size_t index = from; index < to; ++index) {
      record->subrecords[positions[index]].data =
          record->subrecords[positions[index + 1]].data;
    }
  } else {
    for (std::size_t index = from; index > to; --index) {
      record->subrecords[positions[index]].data =
          record->subrecords[positions[index - 1]].data;
    }
  }
  record->subrecords[positions[to]].data = std::move(moving);
  mark_modified(next, *record);
  plugin = std::move(next);
  return FormLinkListMutationStatus::updated;
}

FormLinkListMutationStatus clear_record_nested_formlink_list(
    Plugin& plugin,
    const FormKey& record_key,
    const NestedFormLinkListDescriptor& descriptor,
    std::size_t container_index) {
  auto next = plugin;
  Record* record = nullptr;
  const auto validation =
      validate_record_and_target(next, record_key, descriptor, nullptr, record);
  if (validation != FormLinkListMutationStatus::unchanged) return validation;

  const auto range = terminated_group_range(*record, descriptor, container_index);
  if (!range.has_value()) {
    return FormLinkListMutationStatus::container_index_out_of_range;
  }
  const auto positions = matching_positions(*record, descriptor, *range);
  if (positions.empty()) return FormLinkListMutationStatus::unchanged;
  for (auto it = positions.rbegin(); it != positions.rend(); ++it) {
    record->subrecords.erase(
        record->subrecords.begin() + static_cast<std::ptrdiff_t>(*it));
  }
  mark_modified(next, *record);
  plugin = std::move(next);
  return FormLinkListMutationStatus::updated;
}

}

namespace fo4::schema {

FormLinkListMutationStatus insert_record_nested_formlink_list_null_element(
    Plugin& plugin,
    const FormKey& record_key,
    const NestedFormLinkListDescriptor& descriptor,
    std::size_t container_index,
    std::size_t index) {
  if (!descriptor.nullable) {
    throw FormLinkListError(
        std::string(descriptor.container_path) + "\\" + std::string(descriptor.member) +
        " does not allow null FormLink elements");
  }
  return insert_record_nested_formlink_list_element(
      plugin, record_key, descriptor, container_index, index, FormKey{});
}

}
