#include "fo4/schema/scalar.hpp"
#include "fo4/binary/checked.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include <array>
#include <charconv>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <iterator>
#include <limits>
#include <string>
#include <system_error>
#include <type_traits>
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/schema/form_links.hpp"
#include <optional>
#include <span>
#include "fo4/schema/localized_fields.hpp"
#include "fo4/core/error.hpp"
#include <stdexcept>
#include "fo4/schema/record_flags.hpp"
#include "scalar_tables.hpp"

namespace fo4::schema {
namespace {

int hex_digit(char ch) {
  if (ch >= '0' && ch <= '9') return ch - '0';
  if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
  if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
  return -1;
}

void append_u16(std::vector<std::byte>& out, std::uint16_t value) {
  out.push_back(std::byte{static_cast<std::uint8_t>(value)});
  out.push_back(std::byte{static_cast<std::uint8_t>(value >> 8)});
}

void append_u32(std::vector<std::byte>& out, std::uint32_t value) {
  append_u16(out, static_cast<std::uint16_t>(value));
  append_u16(out, static_cast<std::uint16_t>(value >> 16));
}

using fo4::binary::checked::read_u16;
using fo4::binary::checked::read_u32;

template <class Integer>
Integer parse_integer(std::string_view text) {
  static_assert(std::is_integral_v<Integer>);
  if (text.empty()) throw ScalarError("scalar value is empty");
  Integer value{};
  const auto* begin = text.data();
  const auto* end = begin + text.size();
  const auto [ptr, error] = std::from_chars(begin, end, value, 10);
  if (error != std::errc{} || ptr != end) {
    throw ScalarError("scalar value must be a base-10 integer");
  }
  return value;
}

double parse_float(std::string_view text) {
  if (text.empty()) throw ScalarError("scalar value is empty");
  double value = 0.0;
  const auto* begin = text.data();
  const auto* end = begin + text.size();
  const auto [ptr, error] = std::from_chars(begin, end, value, std::chars_format::general);
  if (error != std::errc{} || ptr != end || !std::isfinite(value)) {
    throw ScalarError("scalar value must be a finite number");
  }
  return value;
}

void validate_range(double value, const ScalarDescriptor& descriptor) {
  if (value < descriptor.minimum || value > descriptor.maximum) {
    throw ScalarError(
        std::string(descriptor.field_name) + " must be between " +
        std::to_string(descriptor.minimum) + " and " +
        std::to_string(descriptor.maximum));
  }
}

std::string format_float(float value) {
  char buffer[64]{};
  const auto [ptr, error] = std::to_chars(
      buffer, buffer + sizeof(buffer), value, std::chars_format::general,
      std::numeric_limits<float>::max_digits10);
  if (error != std::errc{}) throw ScalarError("could not format scalar float");
  return std::string(buffer, ptr);
}

std::span<const std::byte> fixed_string_bytes(std::span<const std::byte> payload,
                                              const ScalarDescriptor& descriptor) {
  if (payload.size() != descriptor.payload_size) {
    throw ScalarError(std::string(descriptor.field_name) + " has unexpected binary width");
  }
  return payload;
}

std::span<const std::byte> slot_string_bytes(std::span<const std::byte> payload,
                                             std::size_t offset,
                                             const ScalarDescriptor& descriptor) {
  const auto tail = payload.subspan(offset);
  const auto limit = descriptor.minimum_payload_size > offset
                         ? descriptor.minimum_payload_size - offset
                         : tail.size();
  const auto slot = tail.first(std::min(limit, tail.size()));
  const auto terminator = std::find(slot.begin(), slot.end(), std::byte{0});
  if (terminator == slot.end()) {
    throw ScalarError(std::string(descriptor.field_name) + " has no NUL terminator in its slot");
  }
  return slot.first(static_cast<std::size_t>(terminator - slot.begin()) + 1);
}

struct SegmentLayout {
  std::size_t count_word{0};
  std::size_t stride{0};
  std::size_t header_words{0};
  std::size_t count_divisor{1};
  bool operator==(const SegmentLayout&) const = default;
};

using SegmentLayouts = std::array<SegmentLayout, k_max_header_counters>;

bool record_segment_layouts(Signature record, Signature subrecord, std::size_t occurrence,
                            bool has_occurrence, std::size_t segment_count,
                            SegmentLayouts& layouts) {
  if (segment_count == 0 || segment_count > k_max_header_counters) return false;
  std::size_t found = 0;
  std::size_t header_words = 0;
  for (const auto& array : generated_counted_arrays()) {
    if (array.record != record || array.subrecord != subrecord || array.segment_count == 0) continue;
    if (array.has_subrecord_occurrence != has_occurrence) continue;
    if (has_occurrence && array.subrecord_occurrence != occurrence) continue;
    if (array.segment_index >= segment_count || array.stride == 0 ||
        layouts[array.segment_index].stride != 0) {
      return false;
    }
    if (found == 0) {
      header_words = array.header_words;
    } else if (array.header_words != header_words) {
      return false;
    }
    if (array.header_words != 0 && array.count_word >= array.header_words) return false;
    layouts[array.segment_index] =
        SegmentLayout{array.count_word, array.stride, array.header_words,
                      array.count_divisor == 0 ? std::size_t{1} : array.count_divisor};
    ++found;
  }
  return found == segment_count;
}

bool shared_segment_layouts(Signature subrecord, std::size_t occurrence, bool has_occurrence,
                            std::size_t segment_count, SegmentLayouts& layouts) {
  bool found = false;
  Signature source{};
  for (const auto& array : generated_counted_arrays()) {
    if (array.subrecord != subrecord || array.segment_count != segment_count) continue;
    if (array.has_subrecord_occurrence != has_occurrence) continue;
    if (has_occurrence && array.subrecord_occurrence != occurrence) continue;
    if (found && array.record == source) continue;
    SegmentLayouts candidate{};
    if (!record_segment_layouts(array.record, subrecord, occurrence, has_occurrence,
                                segment_count, candidate)) {
      return false;
    }
    if (!found) {
      layouts = candidate;
      source = array.record;
      found = true;
    } else if (candidate != layouts) {
      return false;
    }
  }
  return found;
}

std::optional<SegmentSpan> segment_span(std::span<const std::byte> payload,
                                        const SegmentLayouts& layouts,
                                        const FieldAddress& address) {
  const auto& segment = address.segment;
  if (segment.count == 0 || segment.count > k_max_header_counters || address.stride == 0 ||
      segment.index >= segment.count || payload.size() < 4 ||
      layouts[segment.index].stride != address.stride ||
      layouts[segment.index].count_word != segment.count_word) {
    return std::nullopt;
  }
  const auto declared_header_words = layouts[segment.index].header_words;
  std::size_t header_words = declared_header_words;
  if (header_words == 0) {
    const auto counters = read_u32(payload);
    if (counters == 0 || counters > k_max_header_counters) return std::nullopt;
    header_words = counters;
  }
  const std::size_t header_size = 4 * (declared_header_words == 0 ? 1 + header_words : header_words);
  if (payload.size() < header_size) return std::nullopt;

  std::size_t base = header_size;
  std::optional<SegmentSpan> ours;
  for (std::size_t index = 0; index < segment.count; ++index) {
    const auto& layout = layouts[index];
    if (layout.count_word >= header_words) continue;
    const std::size_t count_offset =
        4 * (layout.count_word + (declared_header_words == 0 ? 1 : 0));
    const auto divisor = layout.count_divisor == 0 ? std::size_t{1} : layout.count_divisor;
    const auto words = static_cast<std::size_t>(read_u32(payload, count_offset));
    if (words % divisor != 0) return std::nullopt;
    const auto count = words / divisor;
    if (count > (payload.size() - base) / layout.stride) return std::nullopt;
    if (index == segment.index) ours = SegmentSpan{base, count};
    base += count * layout.stride;
  }
  if (!ours || base != payload.size()) return std::nullopt;
  return ours;
}

std::optional<SegmentSpan> descriptor_segment(std::span<const std::byte> payload,
                                              const ScalarDescriptor& descriptor) {
  if (descriptor.address.segment.count == 0) return std::nullopt;
  SegmentLayouts layouts{};
  if (!shared_segment_layouts(descriptor.subrecord, descriptor.address.subrecord_occurrence,
                              descriptor.address.has_subrecord_occurrence,
                              descriptor.address.segment.count, layouts)) {
    return std::nullopt;
  }
  return segment_span(payload, layouts, descriptor.address);
}

}

std::optional<ScalarDescriptor> scalar_descriptor(Signature subrecord) noexcept {
  const ScalarDescriptor* only = nullptr;
  for (const auto& field : generated_scalar_fields()) {
    if (field.scalar.subrecord != subrecord) continue;
    if (only) return std::nullopt;
    only = &field.scalar;
  }
  if (!only || only->embedded || only->address.repeated ||
      only->storage == ScalarStorage::zstring ||
      only->storage == ScalarStorage::fixed_string ||
      only->storage == ScalarStorage::bytes) {
    return std::nullopt;
  }
  return *only;
}

std::span<const std::byte> scalar_field_bytes(std::span<const std::byte> payload,
                                              const ScalarDescriptor& descriptor) {
  if (descriptor.storage == ScalarStorage::bytes) return payload;
  if (descriptor.storage == ScalarStorage::fixed_string) {
    return fixed_string_bytes(payload, descriptor);
  }
  if (descriptor.storage == ScalarStorage::zstring) {
    if (!descriptor.embedded) return payload;
    if (descriptor.payload_size != 0 && payload.size() != descriptor.payload_size) return {};
    if (payload.size() < descriptor.minimum_payload_size) return {};
    return slot_string_bytes(payload, descriptor.offset, descriptor);
  }
  const auto width = scalar_storage_size(descriptor.storage);
  if (!descriptor.embedded) {
    if (payload.size() != width) {
      throw ScalarError(std::string(descriptor.field_name) + " has unexpected binary width");
    }
    return payload;
  }
  if (descriptor.payload_size != 0 && payload.size() != descriptor.payload_size) return {};
  if (payload.size() < descriptor.minimum_payload_size) return {};
  std::size_t offset = descriptor.offset;
  if (descriptor.address.segment.count != 0) {
    const auto segment = descriptor_segment(payload, descriptor);
    if (!segment || segment->count == 0) return {};
    offset += segment->base;
  }
  if (descriptor.address.run.count != 0) {
    const auto span = run_span(payload, descriptor.address.run);
    if (!span || span->count == 0) return {};
    offset += span->base;
  }
  if (payload.size() < offset + width) return {};
  return payload.subspan(offset, width);
}

FieldShape scalar_field_shape(const ScalarDescriptor& descriptor) noexcept {
  FieldShape shape;
  shape.subrecord = descriptor.subrecord;
  shape.payload_size = descriptor.payload_size;
  shape.minimum_payload_size = descriptor.minimum_payload_size;
  shape.min_form_version = descriptor.min_form_version;
  shape.max_form_version = descriptor.max_form_version;
  shape.whole_payload = !descriptor.embedded;
  shape.offset = descriptor.embedded ? descriptor.offset : std::size_t{0};
  shape.width = descriptor.storage == ScalarStorage::fixed_string
                    ? descriptor.payload_size
                    : scalar_storage_size(descriptor.storage);
  return shape;
}

std::span<const std::byte> scalar_slot_bytes(std::span<const std::byte> payload,
                                             const FieldSlot& slot,
                                             const ScalarDescriptor& descriptor) {
  if (descriptor.storage == ScalarStorage::bytes) {
    return payload.subspan(slot.offset);
  }
  if (descriptor.storage == ScalarStorage::fixed_string) {
    return fixed_string_bytes(payload, descriptor);
  }
  if (descriptor.storage == ScalarStorage::zstring) {
    if (!descriptor.embedded) return payload;
    return slot_string_bytes(payload, slot.offset, descriptor);
  }
  return payload.subspan(slot.offset, scalar_storage_size(descriptor.storage));
}

void patch_scalar_field(std::span<std::byte> payload,
                        const ScalarDescriptor& descriptor,
                        std::span<const std::byte> encoded) {
  if (descriptor.storage == ScalarStorage::bytes) {
    throw ScalarError(std::string(descriptor.field_name) +
                      " is a variable-length payload and cannot be patched in place");
  }
  const auto width = scalar_storage_size(descriptor.storage);
  if (encoded.size() != width) {
    throw ScalarError(std::string(descriptor.field_name) + " encoded to the wrong width");
  }
  std::size_t offset = descriptor.embedded ? descriptor.offset : std::size_t{0};
  if (descriptor.address.segment.count != 0) {
    const auto segment = descriptor_segment(payload, descriptor);
    if (!segment || segment->count == 0) {
      throw ScalarError(std::string(descriptor.field_name) +
                        " does not fit in the subrecord payload");
    }
    offset += segment->base;
  }
  if (descriptor.address.run.count != 0) {
    const auto span = run_span(payload, descriptor.address.run);
    if (!span || span->count == 0) {
      throw ScalarError(std::string(descriptor.field_name) +
                        " does not fit in the subrecord payload");
    }
    offset += span->base;
  }
  if (payload.size() < descriptor.minimum_payload_size || payload.size() < offset + width) {
    throw ScalarError(std::string(descriptor.field_name) +
                      " does not fit in the subrecord payload");
  }
  std::copy(encoded.begin(), encoded.end(), payload.begin() + static_cast<std::ptrdiff_t>(offset));
}

std::optional<ScalarFieldDescriptor> scalar_field_descriptor(
    std::string_view path) noexcept {
  for (const auto& field : generated_scalar_fields()) {
    if (field.path == path) return field;
  }
  return std::nullopt;
}

std::optional<ScalarFieldDescriptor> scalar_field_descriptor(
    Signature record, std::string_view path) noexcept {
  for (const auto& field : generated_scalar_fields()) {
    if (field.record == record && field.path == path) return field;
  }
  return std::nullopt;
}

std::span<const ScalarFieldDescriptor> scalar_fields(Signature record) noexcept {
  const auto fields = generated_scalar_fields();
  std::size_t first = 0;
  while (first < fields.size() && fields[first].record != record) {
    ++first;
  }
  if (first == fields.size())
    return {};
  std::size_t last = first + 1;
  while (last < fields.size() && fields[last].record == record) {
    ++last;
  }
  return fields.subspan(first, last - first);
}

std::vector<CountedArrayDescriptor> counted_arrays(Signature record) {
  std::vector<CountedArrayDescriptor> rows;
  for (const auto& array : generated_counted_arrays()) {
    if (array.record == record) rows.push_back(array);
  }
  return rows;
}

std::vector<SubrecordGroupDescriptor> subrecord_groups(Signature record) {
  std::vector<SubrecordGroupDescriptor> rows;
  for (const auto& group : generated_subrecord_groups()) {
    if (group.record == record) rows.push_back(group);
  }
  return rows;
}

std::vector<Signature> record_signatures_with_schema() {
  std::vector<Signature> out;
  const auto push = [&](Signature signature) {
    if (signature == Signature{}) return;
    if (std::find(out.begin(), out.end(), signature) != out.end()) return;
    out.push_back(signature);
  };
  for (const auto& field : generated_scalar_fields())
    push(field.record);
  for (const auto& array : generated_counted_arrays())
    push(array.record);
  for (const auto& group : generated_subrecord_groups())
    push(group.record);
  append_schema_record_signatures(out);
  return out;
}

std::optional<CountedArrayDescriptor> counted_array_descriptor(Signature record,
                                                               std::string_view path) noexcept {
  for (const auto& array : generated_counted_arrays()) {
    if (array.record == record && array.path == path) return array;
  }
  return std::nullopt;
}

std::optional<SegmentSpan> header_segment(std::span<const std::byte> payload,
                                          Signature record,
                                          Signature subrecord,
                                          const FieldAddress& address) {
  SegmentLayouts layouts{};
  if (!record_segment_layouts(record, subrecord, address.subrecord_occurrence,
                              address.has_subrecord_occurrence, address.segment.count,
                              layouts)) {
    return std::nullopt;
  }
  return segment_span(payload, layouts, address);
}

bool is_counted_array_count_subrecord(Signature record, Signature subrecord) noexcept {
  for (const auto& array : generated_counted_arrays()) {
    if (array.record == record && array.count_subrecord != Signature{} && array.count_subrecord == subrecord) {
      return true;
    }
  }
  return false;
}

bool is_counted_array_count_field(Signature record, std::string_view path) noexcept {
  for (const auto& array : generated_counted_arrays()) {
    if (array.record == record && !array.count_field.empty() && array.count_field == path) return true;
  }
  return false;
}

std::optional<SubrecordGroupDescriptor> subrecord_group_descriptor(Signature record,
                                                                   std::string_view path) noexcept {
  for (const auto& group : generated_subrecord_groups()) {
    if (group.record == record && group.path == path) return group;
  }
  return std::nullopt;
}

std::optional<SubrecordGroupDescriptor> subrecord_group_for_member(Signature record,
                                                                   Signature subrecord) noexcept {
  for (const auto& group : generated_subrecord_groups()) {
    if (group.record != record) continue;
    for (const auto& member : group.members) {
      if (member.subrecord == subrecord) return group;
    }
    for (const auto& member : group.run.members) {
      if (member.subrecord == subrecord) return group;
    }
  }
  return std::nullopt;
}

bool is_subrecord_group_count_subrecord(Signature record, Signature subrecord) noexcept {
  for (const auto& group : generated_subrecord_groups()) {
    if (group.record != record) continue;
    if (group.count_subrecord != Signature{} && group.count_subrecord == subrecord) return true;
    if (group.run.count_member != Signature{} && group.run.count_member == subrecord) return true;
  }
  return false;
}

bool is_derived_scalar_row(Signature record, Signature subrecord) noexcept {
  if (is_counted_array_count_subrecord(record, subrecord)) return true;
  if (is_subrecord_group_count_subrecord(record, subrecord)) return true;
  if (record == Signature::from_string("FSTS") && subrecord == Signature::from_string("XCNT")) {
    return true;
  }
  return record == Signature::from_string("INNR") &&
         (subrecord == Signature::from_string("VNAM") ||
          subrecord == Signature::from_string("KSIZ"));
}

bool is_object_template_count_row(const ScalarFieldDescriptor& field) noexcept {
  const auto& descriptor = field.scalar;
  const bool counted_subrecord =
      descriptor.subrecord == Signature::from_string("OBTS") ||
      (field.record == Signature::from_string("OMOD") && descriptor.subrecord == Signature::from_string("DATA"));
  return counted_subrecord && descriptor.embedded && descriptor.address.run.count == 0 &&
         descriptor.offset < 8;
}

bool is_linked_room_count_row(const ScalarFieldDescriptor& field) noexcept {
  return field.record == Signature::from_string("REFR") &&
         field.scalar.subrecord == Signature::from_string("XRMR") && field.scalar.offset == 0;
}

std::size_t scalar_storage_size(ScalarStorage storage) noexcept {
  switch (storage) {
    case ScalarStorage::u8:
    case ScalarStorage::i8:
      return 1;
    case ScalarStorage::u16:
    case ScalarStorage::i16:
      return 2;
    case ScalarStorage::u32:
    case ScalarStorage::i32:
    case ScalarStorage::f32:
      return 4;
    case ScalarStorage::zstring:
    case ScalarStorage::fixed_string:
    case ScalarStorage::bytes:
      return 0;
  }
  return 0;
}

std::optional<std::string_view> scalar_value_name(const ScalarDescriptor& descriptor,
                                                  std::int64_t value) noexcept {
  for (const auto& entry : descriptor.names) {
    if (entry.value == value) return entry.name;
  }
  return std::nullopt;
}

std::optional<std::int64_t> scalar_name_value(const ScalarDescriptor& descriptor,
                                              std::string_view name) noexcept {
  for (const auto& entry : descriptor.names) {
    if (entry.name == name) return entry.value;
  }
  return std::nullopt;
}

std::string decode_scalar(std::span<const std::byte> data,
                          const ScalarDescriptor& descriptor) {
  if (descriptor.storage == ScalarStorage::bytes) {
    static constexpr char k_hex[] = "0123456789abcdef";
    std::string out;
    out.reserve(data.size() * 2);
    for (const auto byte : data) {
      const auto value = std::to_integer<unsigned int>(byte);
      out.push_back(k_hex[value >> 4]);
      out.push_back(k_hex[value & 0x0FU]);
    }
    return out;
  }
  if (descriptor.storage == ScalarStorage::fixed_string) {
    const auto slot = fixed_string_bytes(data, descriptor);
    const auto* begin = reinterpret_cast<const char*>(slot.data());
    return std::string(begin, begin + slot.size());
  }
  if (descriptor.storage == ScalarStorage::zstring) {
    const auto terminated = !data.empty() && data.back() == std::byte{0} &&
                            std::find(data.begin(), data.end() - 1, std::byte{0}) == data.end() - 1;
    if (!terminated) {
      throw ScalarError(std::string(descriptor.field_name) + " is not a single NUL-terminated string");
    }
    const auto* begin = reinterpret_cast<const char*>(data.data());
    return std::string(begin, begin + data.size() - 1);
  }
  if (data.size() != scalar_storage_size(descriptor.storage)) {
    throw ScalarError(
        std::string(descriptor.field_name) + " has unexpected binary width");
  }

  switch (descriptor.storage) {
    case ScalarStorage::u8:
      return std::to_string(std::to_integer<std::uint8_t>(data[0]));
    case ScalarStorage::i8:
      return std::to_string(static_cast<std::int8_t>(std::to_integer<std::uint8_t>(data[0])));
    case ScalarStorage::i16:
      return std::to_string(static_cast<std::int16_t>(read_u16(data)));
    case ScalarStorage::zstring:
    case ScalarStorage::fixed_string:
    case ScalarStorage::bytes:
      break;
    case ScalarStorage::u16:
      return std::to_string(read_u16(data));
    case ScalarStorage::u32:
      return std::to_string(read_u32(data));
    case ScalarStorage::i32:
      return std::to_string(static_cast<std::int32_t>(read_u32(data)));
    case ScalarStorage::f32: {
      const auto bits = read_u32(data);
      float value = 0.0F;
      static_assert(sizeof(value) == sizeof(bits));
      std::memcpy(&value, &bits, sizeof(value));
      if (!std::isfinite(value)) throw ScalarError("stored scalar float is not finite");
      return format_float(value);
    }
  }
  throw ScalarError("unsupported scalar storage type");
}

std::vector<std::byte> encode_scalar(std::string_view text,
                                     const ScalarDescriptor& descriptor) {
  std::vector<std::byte> out;
  out.reserve(scalar_storage_size(descriptor.storage));

  switch (descriptor.storage) {
    case ScalarStorage::u8: {
      const auto value = parse_integer<unsigned int>(text);
      if (value > std::numeric_limits<std::uint8_t>::max()) {
        throw ScalarError("scalar value exceeds u8 storage");
      }
      validate_range(value, descriptor);
      out.push_back(std::byte{static_cast<std::uint8_t>(value)});
      break;
    }
    case ScalarStorage::i8: {
      const auto value = parse_integer<int>(text);
      if (value < std::numeric_limits<std::int8_t>::min() ||
          value > std::numeric_limits<std::int8_t>::max()) {
        throw ScalarError("scalar value exceeds i8 storage");
      }
      validate_range(value, descriptor);
      out.push_back(std::byte{static_cast<std::uint8_t>(static_cast<std::int8_t>(value))});
      break;
    }
    case ScalarStorage::i16: {
      const auto value = parse_integer<int>(text);
      if (value < std::numeric_limits<std::int16_t>::min() ||
          value > std::numeric_limits<std::int16_t>::max()) {
        throw ScalarError("scalar value exceeds i16 storage");
      }
      validate_range(value, descriptor);
      append_u16(out, static_cast<std::uint16_t>(static_cast<std::int16_t>(value)));
      break;
    }
    case ScalarStorage::zstring: {
      if (text.find('\0') != std::string_view::npos) {
        throw ScalarError(std::string(descriptor.field_name) + " value contains an embedded NUL");
      }
      for (const char ch : text) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
      out.push_back(std::byte{0});
      break;
    }
    case ScalarStorage::fixed_string: {
      if (text.size() != descriptor.payload_size) {
        throw ScalarError(std::string(descriptor.field_name) + " must be exactly " +
                          std::to_string(descriptor.payload_size) + " characters");
      }
      for (const char ch : text) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
      break;
    }
    case ScalarStorage::bytes: {
      if (text.size() % 2 != 0) {
        throw ScalarError(std::string(descriptor.field_name) + " is not an even-length hex string");
      }
      for (std::size_t index = 0; index < text.size(); index += 2) {
        const auto high = hex_digit(text[index]);
        const auto low = hex_digit(text[index + 1]);
        if (high < 0 || low < 0) {
          throw ScalarError(std::string(descriptor.field_name) + " is not hexadecimal");
        }
        out.push_back(std::byte{static_cast<std::uint8_t>((high << 4) | low)});
      }
      break;
    }
    case ScalarStorage::u16: {
      const auto value = parse_integer<unsigned int>(text);
      if (value > std::numeric_limits<std::uint16_t>::max()) {
        throw ScalarError("scalar value exceeds u16 storage");
      }
      validate_range(value, descriptor);
      append_u16(out, static_cast<std::uint16_t>(value));
      break;
    }
    case ScalarStorage::u32: {
      const auto value = parse_integer<std::uint64_t>(text);
      if (value > std::numeric_limits<std::uint32_t>::max()) {
        throw ScalarError("scalar value exceeds u32 storage");
      }
      validate_range(static_cast<double>(value), descriptor);
      append_u32(out, static_cast<std::uint32_t>(value));
      break;
    }
    case ScalarStorage::i32: {
      const auto value = parse_integer<std::int64_t>(text);
      if (value < std::numeric_limits<std::int32_t>::min() ||
          value > std::numeric_limits<std::int32_t>::max()) {
        throw ScalarError("scalar value exceeds i32 storage");
      }
      validate_range(static_cast<double>(value), descriptor);
      append_u32(out, static_cast<std::uint32_t>(static_cast<std::int32_t>(value)));
      break;
    }
    case ScalarStorage::f32: {
      const auto parsed = parse_float(text);
      validate_range(parsed, descriptor);
      const auto value = static_cast<float>(parsed);
      if (!std::isfinite(value)) throw ScalarError("scalar value exceeds f32 storage");
      std::uint32_t bits = 0;
      static_assert(sizeof(value) == sizeof(bits));
      std::memcpy(&bits, &value, sizeof(bits));
      append_u32(out, bits);
      break;
    }
  }
  return out;
}

}

namespace fo4::schema {
namespace {

std::optional<std::int64_t> read_discriminator(std::span<const std::byte> payload,
                                               std::size_t base,
                                               const FieldDiscriminator& when) {
  const auto width = discriminator_width(when.storage);
  if (base > payload.size() || when.offset > payload.size() - base) return std::nullopt;
  const auto at = base + when.offset;
  if (payload.size() - at < width) return std::nullopt;
  std::uint32_t raw = 0;
  for (std::size_t i = 0; i < width; ++i) {
    raw |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(payload[at + i])) << (8 * i);
  }
  if (when.storage == DiscriminatorStorage::i32) {
    return static_cast<std::int64_t>(static_cast<std::int32_t>(raw));
  }
  return static_cast<std::int64_t>(raw);
}

bool listed(const FieldDiscriminator& when, std::optional<std::int64_t> value) {
  if (!value.has_value()) return when.negated && when.match_absent;
  bool found = false;
  if (when.bits != 0) {
    found = (static_cast<std::uint64_t>(*value) & when.bits) != 0;
  } else {
    const auto count = std::min(when.count, when.equals.size());
    found = std::find(when.equals.begin(), when.equals.begin() + static_cast<std::ptrdiff_t>(count),
                      *value) != when.equals.begin() + static_cast<std::ptrdiff_t>(count);
    for (std::size_t index = 0; !found && index < when.extra_count; ++index) {
      found = when.extra[index] == *value;
    }
  }
  return found != when.negated;
}

bool record_discriminator_matches(const Record& record,
                                  const FieldDiscriminator& when,
                                  std::size_t ordinal) {
  std::size_t seen = 0;
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != when.subrecord) continue;
    if (seen++ != ordinal) continue;
    return listed(when, read_discriminator(subrecord.data, 0, when));
  }
  return when.match_absent;
}

std::size_t count_occurrences(const Record& record, Signature signature) {
  std::size_t count = 0;
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature == signature) ++count;
  }
  return count;
}

std::size_t ordinal_of(const Record& record, Signature signature, std::size_t index) {
  std::size_t ordinal = 0;
  for (std::size_t i = 0; i < index && i < record.subrecords.size(); ++i) {
    if (record.subrecords[i].signature == signature) ++ordinal;
  }
  return ordinal;
}

}

bool record_discriminator_matches(const Record& record, const FieldDiscriminator& when) {
  if (count_occurrences(record, when.subrecord) > 1) return false;
  return record_discriminator_matches(record, when, 0);
}

std::optional<SegmentSpan> run_span(std::span<const std::byte> payload, const RunAddress& run) {
  if (run.count == 0 || run.count > run.sections.size() || run.index >= run.count ||
      run.start > payload.size()) {
    return std::nullopt;
  }
  std::size_t cursor = run.start;
  std::optional<SegmentSpan> ours;
  for (std::size_t i = 0; i < run.count; ++i) {
    const auto& section = run.sections[i];
    if (section.stride == 0) return std::nullopt;
    std::size_t elements = 1;
    const bool inline_count = section.count_width != 0 && section.count_offset == k_run_inline_count;
    if (section.count_width != 0) {
      const std::size_t at = inline_count ? cursor : section.count_offset;
      if (at + section.count_width > payload.size()) return std::nullopt;
      elements = 0;
      for (std::size_t byte = 0; byte < section.count_width; ++byte) {
        elements |= static_cast<std::size_t>(std::to_integer<std::uint8_t>(payload[at + byte])) << (8 * byte);
      }
    }
    if (inline_count) cursor += section.count_width;
    if (elements > (payload.size() - cursor) / section.stride) return std::nullopt;
    if (i == run.index) ours = SegmentSpan{cursor, elements};
    cursor += elements * section.stride;
  }
  if (cursor != payload.size()) return std::nullopt;
  return ours;
}

std::size_t discriminator_width(DiscriminatorStorage storage) noexcept {
  switch (storage) {
    case DiscriminatorStorage::u8:
      return 1;
    case DiscriminatorStorage::u16:
      return 2;
    case DiscriminatorStorage::u32:
    case DiscriminatorStorage::i32:
      return 4;
  }
  return 0;
}

FieldSlots resolve_field_slots(const Record& record,
                               const FieldShape& shape,
                               const FieldAddress& address) {
  FieldSlots out;
  std::vector<std::size_t> candidates;
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
    if (record.subrecords[i].signature == shape.subrecord) candidates.push_back(i);
  }
  std::vector<std::vector<std::size_t>> scopes;
  if (auto scoped = behavior_field_candidate_scopes(record, shape.subrecord, address.repeated)) {
    scopes = std::move(*scoped);
  } else {
    scopes.push_back(std::move(candidates));
  }
  if (address.has_subrecord_occurrence) {
    for (auto& scope : scopes) {
      scope.erase(std::remove_if(scope.begin(), scope.end(),
                                 [&](std::size_t index) {
                                   return ordinal_of(record, shape.subrecord, index) !=
                                          address.subrecord_occurrence;
                                 }),
                  scope.end());
    }
  }
  const bool several_in_one_scope =
      std::any_of(scopes.begin(), scopes.end(), [](const auto& scope) { return scope.size() > 1; });
  if (!address.repeated && several_in_one_scope) {
    out.duplicate = true;
    return out;
  }
  candidates.clear();
  for (const auto& scope : scopes) candidates.insert(candidates.end(), scope.begin(), scope.end());

  const auto& when = address.when;
  const bool guarded = discriminator_guarded(when);
  const bool external = guarded && when.subrecord.packed() != 0;
  std::size_t source_count = 0;
  std::size_t own_count = 0;
  if (external) {
    source_count = count_occurrences(record, when.subrecord);
    if (source_count > 1) own_count = count_occurrences(record, shape.subrecord);
  }
  const bool per_ordinal = source_count > 1;
  const bool ordinal_aligned = !per_ordinal || own_count == source_count;
  const bool record_guard = !external || per_ordinal || record_discriminator_matches(record, when, 0);

  const auto guard_passes = [&](std::size_t index, std::span<const std::byte> data, std::size_t base) {
    if (!guarded) return true;
    if (!external) return listed(when, read_discriminator(data, base, when));
    if (!per_ordinal) return record_guard;
    if (!ordinal_aligned) return false;
    return record_discriminator_matches(record, when, ordinal_of(record, shape.subrecord, index));
  };

  for (const auto index : candidates) {
    const auto& data = record.subrecords[index].data;
    const bool version_ok = record.header.form_version >= shape.min_form_version &&
                            (shape.max_form_version == 0 ||
                             record.header.form_version < shape.max_form_version);
    const bool behavior_ok = behavior_field_payload_valid(record, record.subrecords[index]);
    const bool size_ok = data.size() >= shape.minimum_payload_size &&
                         (shape.payload_size == 0 || data.size() == shape.payload_size);
    bool sized = version_ok && size_ok && behavior_ok;
    if (record.header.signature == Signature::from_string("NAVI") &&
        shape.subrecord == Signature::from_string("NVMI")) {
      sized = sized && navmesh_mixed_formid_offsets(record, record.subrecords[index]).has_value();
      const auto version = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& sub) {
        return sub.signature == Signature::from_string("NVER");
      });
      sized = sized && version != record.subrecords.end() && version->data.size() == 4;
    }

    if (shape.whole_payload) {
      FieldSlot slot{index, 0, false, false};
      const bool passes = guard_passes(index, data, 0);
      if (shape.width != 0 && data.size() != shape.width && passes) {
        out.malformed = true;
      } else {
        slot.valid = sized && passes;
      }
      out.slots.push_back(slot);
      continue;
    }

    std::size_t first = 0;
    std::size_t count = 1;
    std::size_t step = 0;
    if (address.segment.count != 0) {
      const auto span = header_segment(data, record.header.signature, shape.subrecord, address);
      if (!span) continue;
      first = span->base;
      step = address.stride;
      count = span->count;
    } else if (address.run.count != 0) {
      const auto span = run_span(data, address.run);
      if (!span) {
        out.malformed = out.malformed || (version_ok && size_ok);
        continue;
      }
      first = span->base;
      step = address.stride;
      count = span->count;
    } else if (address.stride != 0) {
      if (data.size() < address.array_offset ||
          (data.size() - address.array_offset) % address.stride != 0) {
        out.misaligned = out.misaligned || sized;
        continue;
      }
      first = address.array_offset;
      step = address.stride;
      count = (data.size() - address.array_offset) / address.stride;
    }

    for (std::size_t element = 0; element < count; ++element) {
      const auto start = first + element * step;
      const auto offset = start + shape.offset;
      FieldSlot slot{index, offset, false, false};
      if (sized && guard_passes(index, data, start)) {
        if (offset > data.size() || data.size() - offset < shape.width) {
          slot.misfit = true;
          out.wrong_size = true;
        } else {
          slot.valid = true;
        }
      } else if (version_ok && behavior_ok && shape.payload_size != 0 &&
                 data.size() >= shape.minimum_payload_size && data.size() != shape.payload_size &&
                 guard_passes(index, data, start)) {
        out.wrong_size = true;
      }
      out.slots.push_back(slot);
    }
  }
  return out;
}

}

namespace fo4::schema {
namespace {

const std::string& empty_string() {
  static const std::string value;
  return value;
}

}

const std::string& LocalizedString::inline_text() const noexcept {
  return text.has_value() ? *text : empty_string();
}

bool is_localized_field(Signature record, Signature subrecord) noexcept {
  const auto fields = generated_localized_fields();
  return std::any_of(fields.begin(), fields.end(), [&](const LocalizedFieldEntry& entry) {
    return entry.record == record && entry.subrecord == subrecord;
  });
}

LocalizedString read_localized_string(const Plugin& plugin,
                                      Signature record,
                                      Signature subrecord,
                                      const Subrecord& payload) {
  LocalizedString value;

  if (plugin.header.tes4_flags.is_localized() && is_localized_field(record, subrecord)) {
    if (payload.data.size() != 4) {
      value.raw_id = payload.data;
      return value;
    }
    std::uint32_t id = 0;
    std::memcpy(&id, payload.data.data(), 4);
    value.id = id;
    return value;
  }

  if (payload.data.empty() || payload.data.back() != std::byte{0} ||
      std::find(payload.data.begin(), payload.data.end() - 1, std::byte{0}) !=
          payload.data.end() - 1) {
    throw std::runtime_error(record.to_string() + " " + subrecord.to_string() +
                             " is not a single NUL-terminated string");
  }
  const auto* begin = reinterpret_cast<const char*>(payload.data.data());
  value.text = std::string(begin, begin + payload.data.size() - 1);
  return value;
}

std::vector<std::byte> write_localized_string(const LocalizedString& value) {
  if (value.raw_id.has_value()) return *value.raw_id;
  std::vector<std::byte> bytes;
  if (value.id.has_value()) {
    bytes.resize(4);
    const auto id = *value.id;
    std::memcpy(bytes.data(), &id, 4);
    return bytes;
  }
  const auto& text = value.inline_text();
  bytes.reserve(text.size() + 1);
  for (const char ch : text) {
    bytes.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  }
  bytes.push_back(std::byte{0});
  return bytes;
}

}

namespace fo4::schema {
namespace {

bool same_signature(const RecordFlagDescriptor& row, Signature signature) {
  return row.signature == signature;
}

}

std::span<const RecordFlagDescriptor> record_flags(Signature signature) {
  const auto flags = generated_record_flags();
  const auto first = std::find_if(flags.begin(), flags.end(), [signature](const RecordFlagDescriptor& row) {
    return same_signature(row, signature);
  });
  if (first == flags.end())
    return {};
  const auto last = std::find_if(
      first, flags.end(), [signature](const RecordFlagDescriptor& row) { return !same_signature(row, signature); });
  return flags.subspan(static_cast<std::size_t>(first - flags.begin()), static_cast<std::size_t>(last - first));
}

const RecordFlagDescriptor* record_flag_descriptor(std::string_view path) {
  const auto flags = generated_record_flags();
  const auto it =
      std::find_if(flags.begin(), flags.end(), [path](const RecordFlagDescriptor& row) { return row.path == path; });
  return it == flags.end() ? nullptr : &*it;
}

bool record_flag_set(const Record& record, const RecordFlagDescriptor& descriptor) {
  return (record.header.flags.value() & descriptor.mask) != 0;
}

std::optional<bool> record_flag_value(const Record& record, std::string_view path) {
  const auto* descriptor = record_flag_descriptor(path);
  if (descriptor == nullptr || descriptor->signature != record.header.signature) return std::nullopt;
  return record_flag_set(record, *descriptor);
}

}
