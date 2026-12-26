#include "core_test_common.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/record_constraints.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_patch.h"
#include "temp_data_dir.hpp"
namespace sec_test_counted_array {
namespace {
constexpr auto k_refr = fo4::Signature::from_string("REFR");
constexpr auto k_cell = fo4::Signature::from_string("CELL");
constexpr auto k_xcri = fo4::Signature::from_string("XCRI");
constexpr auto k_xwcn = fo4::Signature::from_string("XWCN");
constexpr auto k_xwcu = fo4::Signature::from_string("XWCU");
constexpr auto k_xrmr = fo4::Signature::from_string("XRMR");
constexpr auto k_xlrm = fo4::Signature::from_string("XLRM");
fo4::FormKey record_key() { return fo4::FormKey::parse("000800:Patch.esp"); }
fo4::schema::CountedArrayDescriptor velocities() {
  return fo4::schema::counted_array_descriptor(k_refr, "REFR\\WaterCurrentVelocities").value();
}
std::vector<std::byte> make_plugin(std::uint32_t declared_count, std::size_t payload_size,
                                   bool include_count = true, bool include_array = true,
                                   std::size_t count_size = 4, bool include_scale = false) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x801);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "REFR", 0);
  const auto record = fo4::test::begin_record(out, "REFR", 0, 0x00000800);
  if (include_count) {
    fo4::test::ByteWriter count;
    count.u32(declared_count);
    count.bytes.resize(count_size);
    fo4::test::write_subrecord(out, "XWCN", count.bytes);
  }
  if (include_array) {
    fo4::test::ByteWriter floats;
    for (std::size_t k = 0; k < payload_size / 4; ++k) floats.f32(static_cast<float>(k + 1));
    fo4::test::write_subrecord(out, "XWCU", floats.bytes);
  }
  if (include_scale) {
    fo4::test::ByteWriter scale;
    scale.f32(1.0f);
    fo4::test::write_subrecord(out, "XSCL", scale.bytes);
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
const fo4::Subrecord* find_sub(const fo4::Record& record, fo4::Signature signature) {
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature == signature) return &subrecord;
  }
  return nullptr;
}
std::vector<std::byte> make_linked_room_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x801);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "REFR", 0);
  const auto record = fo4::test::begin_record(out, "REFR", 0, 0x00000800);
  fo4::test::ByteWriter header;
  header.u8(3);
  header.u8(0);
  header.u16(0);
  fo4::test::write_subrecord(out, "XRMR", header.bytes);
  for (const auto room : {0x801u, 0x802u, 0x803u}) {
    fo4::test::ByteWriter link;
    link.u32(room);
    fo4::test::write_subrecord(out, "XLRM", link.bytes);
  }
  fo4::test::ByteWriter scale;
  scale.f32(1.0f);
  fo4::test::write_subrecord(out, "XSCL", scale.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::uint32_t read_u32(const std::vector<std::byte>& data) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[i])) << (8 * i);
  }
  return value;
}
std::uint32_t read_u32_at(const std::vector<std::byte>& data, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset + i])) << (8 * i);
  }
  return value;
}
std::vector<std::byte> make_cell_xcri_plugin(const std::vector<std::uint32_t>& meshes,
                                             const std::vector<std::uint32_t>& references,
                                             std::optional<std::size_t> declared_meshes = {},
                                             std::optional<std::size_t> declared_references = {}) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x801);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "CELL", 0);
  const auto record = fo4::test::begin_record(out, "CELL", 0, 0x00000800);
  fo4::test::ByteWriter payload;
  payload.u32(static_cast<std::uint32_t>(declared_meshes.value_or(meshes.size())));
// Constraint: XCRI stores the reference count in 4-byte words, so each 8-byte element contributes two to the second header word (the descriptor's divisor).
  payload.u32(static_cast<std::uint32_t>(declared_references.value_or(references.size())) * 2);
  for (const auto mesh : meshes) payload.u32(mesh);
  for (const auto reference : references) {
    payload.u32(reference);
    payload.u32(0);
  }
  fo4::test::write_subrecord(out, "XCRI", payload.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::vector<std::byte> xcri_payload(const fo4::Plugin& plugin) {
  const auto* subrecord = find_sub(*fo4::find_record(plugin, fo4::FormKey::parse("000800:Patch.esp")), k_xcri);
  return subrecord == nullptr ? std::vector<std::byte>{} : subrecord->data;
}
std::string read_member(const fo4::Plugin& plugin, std::string_view path, std::size_t index) {
  const auto field = fo4::schema::scalar_field_descriptor(path).value();
  const auto& record = *fo4::find_record(plugin, record_key());
  const auto resolved = fo4::schema::resolve_field_slots(
      record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
  const auto slot = resolved.slots.at(index);
  return fo4::schema::decode_scalar(
      fo4::schema::scalar_slot_bytes(record.subrecords[slot.subrecord].data, slot, field.scalar),
      field.scalar);
}
std::optional<std::uint32_t> stored_count(const fo4::Plugin& plugin) {
  const auto* subrecord = find_sub(*fo4::find_record(plugin, record_key()), k_xwcn);
  if (subrecord == nullptr || subrecord->data.size() != 4) return std::nullopt;
  return read_u32(subrecord->data);
}
std::optional<std::size_t> stored_payload_size(const fo4::Plugin& plugin) {
  const auto* subrecord = find_sub(*fo4::find_record(plugin, record_key()), k_xwcu);
  if (subrecord == nullptr) return std::nullopt;
  return subrecord->data.size();
}
}  // namespace
TEST(CountedArray, DescriptorNamesItsRecordPathAndCountSubrecord) {
  const auto array = velocities();
  EXPECT_EQ(array.record, k_refr);
  EXPECT_EQ(array.subrecord, k_xwcu);
  EXPECT_EQ(array.count_subrecord, k_xwcn);
  EXPECT_EQ(array.stride, 16u);
  EXPECT_TRUE(fo4::schema::is_counted_array_count_subrecord(k_refr, k_xwcn));
  EXPECT_FALSE(fo4::schema::is_counted_array_count_subrecord(k_refr, k_xwcu));
  EXPECT_FALSE(fo4::schema::counted_array_descriptor(fo4::Signature::from_string("CELL"),
                                                     "REFR\\WaterCurrentVelocities")
                   .has_value());
  EXPECT_FALSE(fo4::schema::counted_array_descriptor(k_refr, "REFR\\WaterCurrentVelocityX").has_value());
}
TEST(CountedArray, ReadsEveryMemberOfEachElement) {
  auto plugin = fo4::read_plugin(make_plugin(3, 48), "Patch.esp");
  EXPECT_EQ(fo4::record_field_count(plugin, record_key(), "REFR\\WaterCurrentVelocityX"), 3u);
  EXPECT_EQ(read_member(plugin, "REFR\\WaterCurrentVelocityX", 0), "1");
  EXPECT_EQ(read_member(plugin, "REFR\\WaterCurrentVelocityY", 1), "6");
  EXPECT_EQ(read_member(plugin, "REFR\\WaterCurrentVelocityZ", 1), "7");
  EXPECT_EQ(read_member(plugin, "REFR\\WaterCurrentUnnamed", 2), "12");
}
TEST(CountedArray, WritesOneMemberThenSavesAndReparses) {
  auto plugin = fo4::read_plugin(make_plugin(3, 48), "Patch.esp");
  const auto member = fo4::schema::scalar_field_descriptor("REFR\\WaterCurrentVelocityY").value();
  EXPECT_EQ(fo4::set_record_scalar(plugin, record_key(), member, 1, "2.5"),
            fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(read_member(reread, "REFR\\WaterCurrentVelocityY", 1), "2.5");
  EXPECT_EQ(read_member(reread, "REFR\\WaterCurrentVelocityY", 0), "2");
  EXPECT_EQ(read_member(reread, "REFR\\WaterCurrentVelocityX", 1), "5");
  EXPECT_EQ(stored_count(reread), 3u);
  EXPECT_EQ(stored_payload_size(reread), 48u);
}
TEST(CountedArray, GenericScalarEditKeepsTheCounterAndPayload) {
  // Regression: a normalized edit on an unrelated field (REFR Scale) must not
// Constraint: drop the XWCN counter or shrink the XWCU payload. A writer that rebuilt the record from known scalar rows alone would drop both.
  auto plugin = fo4::read_plugin(make_plugin(2, 32, true, true, 4, true), "Patch.esp");
  const auto scale = fo4::schema::scalar_field_descriptor("REFR\\Scale").value();
  EXPECT_EQ(fo4::set_record_scalar(plugin, record_key(), scale, "2.5"),
            fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(stored_count(reread), 2u);
  EXPECT_EQ(stored_payload_size(reread), 32u);
  EXPECT_EQ(read_member(reread, "REFR\\WaterCurrentVelocityX", 1), "5");
}
TEST(CountedArray, InsertZeroFillsTheNewElementAndIncrementsTheCount) {
  auto plugin = fo4::read_plugin(make_plugin(3, 48), "Patch.esp");
  EXPECT_EQ(fo4::insert_record_counted_element(plugin, record_key(), velocities(), 1),
            fo4::CountedArrayMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(stored_count(reread), 4u);
  EXPECT_EQ(stored_payload_size(reread), 64u);
  EXPECT_EQ(read_member(reread, "REFR\\WaterCurrentVelocityX", 0), "1");
  EXPECT_EQ(read_member(reread, "REFR\\WaterCurrentVelocityX", 1), "0");
  EXPECT_EQ(read_member(reread, "REFR\\WaterCurrentVelocityX", 2), "5");
  EXPECT_EQ(read_member(reread, "REFR\\WaterCurrentVelocityX", 3), "9");
}
TEST(CountedArray, RemoveShiftsTheRemainingElementsAndDecrementsTheCount) {
  auto plugin = fo4::read_plugin(make_plugin(3, 48), "Patch.esp");
  EXPECT_EQ(fo4::remove_record_counted_element(plugin, record_key(), velocities(), 0),
            fo4::CountedArrayMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(stored_count(reread), 2u);
  EXPECT_EQ(stored_payload_size(reread), 32u);
  EXPECT_EQ(read_member(reread, "REFR\\WaterCurrentVelocityX", 0), "5");
  EXPECT_EQ(read_member(reread, "REFR\\WaterCurrentVelocityX", 1), "9");
}
TEST(CountedArray, RemovingEveryElementKeepsBothSubrecordsAtZero) {
  auto plugin = fo4::read_plugin(make_plugin(3, 48), "Patch.esp");
  for (int i = 0; i < 3; ++i) {
    EXPECT_EQ(fo4::remove_record_counted_element(plugin, record_key(), velocities(), 0),
              fo4::CountedArrayMutationStatus::updated);
  }
  EXPECT_EQ(fo4::remove_record_counted_element(plugin, record_key(), velocities(), 0),
            fo4::CountedArrayMutationStatus::index_out_of_range);
  const auto emptied = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(stored_count(emptied), 0u);
  EXPECT_EQ(stored_payload_size(emptied), 0u);
  EXPECT_EQ(fo4::insert_record_counted_element(plugin, record_key(), velocities(), 0),
            fo4::CountedArrayMutationStatus::updated);
  const auto refilled = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(stored_count(refilled), 1u);
  EXPECT_EQ(stored_payload_size(refilled), 16u);
}
TEST(CountedArray, RefusesOutOfRangeIndexesWithoutMutation) {
  auto plugin = fo4::read_plugin(make_plugin(3, 48), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  const auto member = fo4::schema::scalar_field_descriptor("REFR\\WaterCurrentVelocityX").value();
  EXPECT_EQ(fo4::set_record_scalar(plugin, record_key(), member, 3, "1"),
            fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::insert_record_counted_element(plugin, record_key(), velocities(), 4),
            fo4::CountedArrayMutationStatus::index_out_of_range);
  EXPECT_EQ(fo4::remove_record_counted_element(plugin, record_key(), velocities(), 3),
            fo4::CountedArrayMutationStatus::index_out_of_range);
  EXPECT_EQ(fo4::insert_record_counted_element(plugin, fo4::FormKey::parse("000999:Patch.esp"),
                                               velocities(), 0),
            fo4::CountedArrayMutationStatus::record_missing);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(CountedArray, CountSubrecordCannotBeWrittenAsAPlainScalar) {
  auto plugin = fo4::read_plugin(make_plugin(3, 48), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  const auto count = fo4::schema::scalar_field_descriptor("REFR\\WaterCurrentVelocityCount").value();
  EXPECT_THROW(fo4::set_record_scalar(plugin, record_key(), count, "5"), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(CountedArray, CountSubrecordCannotBeRemovedAloneFromItsArray) {
  auto plugin = fo4::read_plugin(make_plugin(3, 48), "Patch.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::remove_record_subrecord(plugin, record_key(), k_xwcn, 0),
            fo4::SubrecordRemoveStatus::not_authorable);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(CountedArray, MissingCountOrPayloadSubrecordIsRefusedWithoutMutation) {
  auto no_count = fo4::read_plugin(make_plugin(3, 48, false, true), "Patch.esp");
  auto no_payload = fo4::read_plugin(make_plugin(0, 0, true, false), "Patch.esp");
  const auto original = fo4::test::original_bytes(no_count);
  EXPECT_EQ(fo4::insert_record_counted_element(no_count, record_key(), velocities(), 0),
            fo4::CountedArrayMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::remove_record_counted_element(no_count, record_key(), velocities(), 0),
            fo4::CountedArrayMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::test::original_bytes(no_count), original);
  EXPECT_EQ(fo4::insert_record_counted_element(no_payload, record_key(), velocities(), 0),
            fo4::CountedArrayMutationStatus::subrecord_missing);
}
TEST(CountedArray, CountThatDisagreesWithThePayloadFailsClosed) {
  auto plugin = fo4::read_plugin(make_plugin(2, 48), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_THROW(fo4::insert_record_counted_element(plugin, record_key(), velocities(), 0),
               fo4::schema::CountedArrayError);
  EXPECT_THROW(fo4::remove_record_counted_element(plugin, record_key(), velocities(), 0),
               fo4::schema::CountedArrayError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(CountedArray, CountSubrecordThatIsNotFourBytesFailsClosed) {
  auto plugin = fo4::read_plugin(make_plugin(3, 48, true, true, 2), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_THROW(fo4::insert_record_counted_element(plugin, record_key(), velocities(), 0),
               fo4::schema::CountedArrayError);
  EXPECT_THROW(fo4::remove_record_counted_element(plugin, record_key(), velocities(), 0),
               fo4::schema::CountedArrayError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(CountedArray, PayloadThatIsNotWholeElementsFailsClosed) {
  auto plugin = fo4::read_plugin(make_plugin(1, 20), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_THROW(fo4::insert_record_counted_element(plugin, record_key(), velocities(), 0),
               fo4::schema::CountedArrayError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(CountedArray, HeaderCountedCellSegmentsKeepTheirHeaderCounters) {
// Constraint: Regression: CELL XCRI stores two segments after a two-word header, with the reference segment using an 8-byte element and a double-word divisor. An insert
  // or removal that ignored the header or the segment offset would corrupt every
// Constraint: following combined reference.
  const auto meshes = fo4::schema::counted_array_descriptor(k_cell, "CELL\\CombinedMeshIds").value();
  const auto references =
      fo4::schema::counted_array_descriptor(k_cell, "CELL\\CombinedReferences").value();
  EXPECT_EQ(meshes.segment_count, 2u);
  EXPECT_EQ(meshes.segment_index, 0u);
  EXPECT_EQ(meshes.count_word, 0u);
  EXPECT_EQ(meshes.stride, 4u);
  EXPECT_EQ(references.segment_index, 1u);
  EXPECT_EQ(references.count_word, 1u);
  EXPECT_EQ(references.stride, 8u);
  EXPECT_EQ(references.count_divisor, 2u);
  auto plugin = fo4::read_plugin(
      make_cell_xcri_plugin({0x801, 0x802}, {0x803, 0x804, 0x805}), "Patch.esp");
  const auto cell_key = fo4::FormKey::parse("000800:Patch.esp");
  EXPECT_EQ(fo4::insert_record_counted_element(plugin, cell_key, meshes, 1),
            fo4::CountedArrayMutationStatus::updated);
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  auto bytes = xcri_payload(reread);
  ASSERT_EQ(bytes.size(), 44u);
  EXPECT_EQ(read_u32_at(bytes, 0), 3u);
  EXPECT_EQ(read_u32_at(bytes, 4), 6u);
  EXPECT_EQ(read_u32_at(bytes, 8), 0x801u);
  EXPECT_EQ(read_u32_at(bytes, 12), 0u);
  EXPECT_EQ(read_u32_at(bytes, 16), 0x802u);
  EXPECT_EQ(read_u32_at(bytes, 20), 0x803u);
  EXPECT_EQ(read_u32_at(bytes, 28), 0x804u);
  EXPECT_EQ(read_u32_at(bytes, 36), 0x805u);
  EXPECT_EQ(fo4::remove_record_counted_element(plugin, cell_key, references, 0),
            fo4::CountedArrayMutationStatus::updated);
  reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  bytes = xcri_payload(reread);
  ASSERT_EQ(bytes.size(), 36u);
  EXPECT_EQ(read_u32_at(bytes, 0), 3u);
  EXPECT_EQ(read_u32_at(bytes, 4), 4u);
  EXPECT_EQ(read_u32_at(bytes, 20), 0x804u);
  EXPECT_EQ(read_u32_at(bytes, 28), 0x805u);
  EXPECT_EQ(fo4::remove_record_counted_element(plugin, cell_key, meshes, 0),
            fo4::CountedArrayMutationStatus::updated);
  reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  bytes = xcri_payload(reread);
  ASSERT_EQ(bytes.size(), 32u);
  EXPECT_EQ(read_u32_at(bytes, 0), 2u);
  EXPECT_EQ(read_u32_at(bytes, 4), 4u);
  EXPECT_EQ(read_u32_at(bytes, 8), 0u);
  EXPECT_EQ(read_u32_at(bytes, 12), 0x802u);
  EXPECT_EQ(read_u32_at(bytes, 16), 0x804u);
  EXPECT_EQ(read_u32_at(bytes, 24), 0x805u);
}
TEST(CountedArray, HeaderCountedSegmentThatDisagreesWithItsHeaderFailsClosed) {
// Constraint: Regression: a segment whose stored header count is smaller than its payload
  // must be refused rather than silently dropping the trailing elements.
  auto plugin = fo4::read_plugin(
      make_cell_xcri_plugin({0x801, 0x802}, {0x803}, 1, 1), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  const auto meshes = fo4::schema::counted_array_descriptor(k_cell, "CELL\\CombinedMeshIds").value();
  const auto references =
      fo4::schema::counted_array_descriptor(k_cell, "CELL\\CombinedReferences").value();
  EXPECT_THROW(fo4::insert_record_counted_element(plugin, fo4::FormKey::parse("000800:Patch.esp"),
                                                  meshes, 0),
               fo4::schema::CountedArrayError);
  EXPECT_THROW(fo4::remove_record_counted_element(plugin, fo4::FormKey::parse("000800:Patch.esp"),
                                                  references, 0),
               fo4::schema::CountedArrayError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(CountedArray, CoupledLinkedRoomRunKeepsItsCountThroughAGenericEdit) {
// Constraint: Regression: XRMR stores a one-byte count inside a four-byte header and owns the XLRM run. A generic edit that rebuilt the record from writable rows alone would drop the header or the linked-room list.
  const auto constraint = fo4::schema::record_authoring_constraint(k_refr);
  ASSERT_TRUE(constraint.has_value());
  const auto rules = fo4::schema::authoring_subrecords(*constraint);
  const auto rule = std::find_if(rules.begin(), rules.end(), [](const auto& entry) {
    return entry.signature == k_xrmr;
  });
  ASSERT_NE(rule, rules.end());
  EXPECT_TRUE(rule->coupled);
  EXPECT_FALSE(fo4::schema::scalar_field_descriptor("REFR\\LinkedRoomsCount").has_value());
  auto plugin = fo4::read_plugin(make_linked_room_plugin(), "Patch.esp");
  EXPECT_EQ(fo4::remove_record_subrecord(plugin, record_key(), k_xrmr, 0),
            fo4::SubrecordRemoveStatus::not_authorable);
  EXPECT_EQ(fo4::add_record_subrecord(plugin, record_key(), k_xrmr),
            fo4::SubrecordAddStatus::not_authorable);
  const auto scale = fo4::schema::scalar_field_descriptor("REFR\\Scale").value();
  EXPECT_EQ(fo4::set_record_scalar(plugin, record_key(), scale, "2.5"),
            fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, record_key());
  ASSERT_NE(record, nullptr);
  const auto* header = find_sub(*record, k_xrmr);
  ASSERT_NE(header, nullptr);
  ASSERT_EQ(header->data.size(), 4u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(header->data[0]), 3u);
  std::size_t links = 0;
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature == k_xlrm) ++links;
  }
  EXPECT_EQ(links, 3u);
}
}  // namespace sec_test_counted_array
namespace sec_test_delta_patch {
namespace {
constexpr const char* kOlder = "Older.esp";
constexpr const char* kMiddle = "Middle.esp";
constexpr const char* kNewer = "Newer.esp";
using EnvPtr = std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)>;
void write_bytes(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
  std::ofstream stream(path, std::ios::binary);
  stream.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
}
struct MiscRecord {
  std::uint32_t form_id;
  std::string_view editor_id;
  std::uint32_t flags;
  std::uint32_t data;
};
std::vector<std::byte> misc_plugin(const std::vector<std::string>& masters,
                                   const std::vector<MiscRecord>& records) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::make_tes4_plugin(0, 1.0f, masters);
  out.raw(std::span<const std::byte>{tes4});
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  for (const auto& record : records) {
    const auto header = fo4::test::begin_record(out, "MISC", record.flags, record.form_id);
    fo4::test::write_subrecord(out, "EDID", record.editor_id);
    fo4::test::ByteWriter body;
    body.u32(record.data);
    fo4::test::write_subrecord(out, "DATA", body.bytes);
    fo4::test::end_record(out, header);
  }
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::vector<std::byte> fixture(std::uint32_t differing_data, bool extra_record) {
  std::vector<MiscRecord> records{{0x800, std::string_view{"Same\0", 5}, 0, 2},
                                  {0x801, std::string_view{"Differs\0", 8}, 0, differing_data}};
  if (extra_record) records.push_back({0x802, std::string_view{"Extra\0", 6}, 0, 4});
  return misc_plugin({}, records);
}
struct ListEntry {
  std::uint16_t level;
  std::uint32_t item;
  std::uint16_t count;
};
std::vector<std::byte> leveled_plugin(const std::vector<std::string>& masters,
                                      const std::vector<ListEntry>& entries,
                                      std::uint8_t declared_extra = 0) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::make_tes4_plugin(0, 1.0f, masters);
  out.raw(std::span<const std::byte>{tes4});
  const auto group = fo4::test::begin_group(out, "LVLI", 0);
  const auto record = fo4::test::begin_record(out, "LVLI", 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"List\0", 5});
  fo4::test::write_subrecord(out, "LVLD", std::string_view{"\0", 1});
  for (const auto& entry : entries) {
    fo4::test::ByteWriter body;
    body.u16(entry.level);
    body.u16(0);
    body.u32(entry.item);
    body.u16(entry.count);
    body.u8(0);
    body.u8(0);
    fo4::test::write_subrecord(out, "LVLO", body.bytes);
  }
  fo4::test::ByteWriter count;
  count.u8(static_cast<std::uint8_t>(entries.size() + declared_extra));
  fo4::test::write_subrecord(out, "LLCT", count.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::vector<std::byte> form_list_plugin(std::uint32_t tes4_flags,
                                        const std::vector<std::string>& masters,
                                        const std::vector<std::uint32_t>& links) {
  constexpr std::uint32_t localized = 0x80;
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::make_tes4_plugin(tes4_flags, 1.0f, masters);
  out.raw(std::span<const std::byte>{tes4});
  const auto group = fo4::test::begin_group(out, "FLST", 0);
  const auto record = fo4::test::begin_record(out, "FLST", 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Names\0", 6});
  if ((tes4_flags & localized) != 0) {
    fo4::test::ByteWriter string_id;
    string_id.u32(1);
    fo4::test::write_subrecord(out, "FULL", string_id.bytes);
  }
  for (const auto link : links) {
    fo4::test::ByteWriter body;
    body.u32(link);
    fo4::test::write_subrecord(out, "LNAM", body.bytes);
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
class DeltaPatchCApi : public ::testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() /
            ("radicle_delta_patch_" + std::to_string(fo4::test::process_id()) + "_" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    older_ = root_ / kOlder;
    middle_ = root_ / kMiddle;
    newer_ = root_ / kNewer;
    output_ = root_ / "Patch.esp";
    write_bytes(older_, fixture(2, false));
    write_bytes(newer_, fixture(3, true));
  }
  void TearDown() override {
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }
  EnvPtr open_env() {
    const auto older_text = older_.string();
    const auto newer_text = newer_.string();
    const char* paths[] = {older_text.c_str(), newer_text.c_str()};
    radicle_env* env = nullptr;
    EXPECT_EQ(radicle_env_load(paths, 2, &env), RADICLE_STATUS_OK);
    return EnvPtr(env, radicle_env_destroy);
  }
  EnvPtr open_env_with_middle() {
    const auto older_text = older_.string();
    const auto middle_text = middle_.string();
    const auto newer_text = newer_.string();
    const char* paths[] = {older_text.c_str(), middle_text.c_str(), newer_text.c_str()};
    radicle_env* env = nullptr;
    EXPECT_EQ(radicle_env_load(paths, 3, &env), RADICLE_STATUS_OK);
    return EnvPtr(env, radicle_env_destroy);
  }
  EnvPtr open_output() {
    const auto output_text = output_.string();
    const char* paths[] = {output_text.c_str()};
    radicle_env* env = nullptr;
    EXPECT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);
    return EnvPtr(env, radicle_env_destroy);
  }
  const radicle_record* by_editor_id(const radicle_env* env, const char* editor_id) {
    const radicle_record* record = nullptr;
    EXPECT_EQ(radicle_env_find_editor_id(env, editor_id, "MISC", &record), RADICLE_STATUS_OK);
    return record;
  }
  std::filesystem::path root_;
  std::filesystem::path older_;
  std::filesystem::path middle_;
  std::filesystem::path newer_;
  std::filesystem::path output_;
};
TEST_F(DeltaPatchCApi, BuildDropsRecordsIdenticalToTheOlderModule) {
  const auto env = open_env();
  radicle_delta_patch_counts counts{};
  const auto output_text = output_.string();
  ASSERT_EQ(radicle_env_build_delta_patch(env.get(), kOlder, kNewer, output_text.c_str(), &counts),
            RADICLE_STATUS_OK);
  EXPECT_EQ(counts.removed, 1u);
  EXPECT_EQ(counts.kept, 2u);
  const auto patch = open_output();
  const radicle_record* dropped = nullptr;
  EXPECT_EQ(radicle_env_find_editor_id(patch.get(), "Same", "MISC", &dropped),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_NE(by_editor_id(patch.get(), "Differs"), nullptr);
  EXPECT_NE(by_editor_id(patch.get(), "Extra"), nullptr);
}
TEST_F(DeltaPatchCApi, PatchIsWrittenOnlyByASuccessfulBuild) {
  const auto env = open_env();
  radicle_delta_patch_counts counts{};
  const auto output_text = output_.string();
  EXPECT_EQ(radicle_env_build_delta_patch(env.get(), "Missing.esp", kNewer, output_text.c_str(),
                                          &counts),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_build_delta_patch(env.get(), kOlder, "Missing.esp", output_text.c_str(),
                                          &counts),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_build_delta_patch(env.get(), kNewer, kNewer, output_text.c_str(), &counts),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_build_delta_patch(nullptr, kOlder, kNewer, output_text.c_str(), &counts),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_build_delta_patch(env.get(), kOlder, kNewer, output_text.c_str(), nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(counts.kept, 0u);
  EXPECT_EQ(counts.removed, 0u);
  EXPECT_FALSE(std::filesystem::exists(output_));
}
TEST_F(DeltaPatchCApi, RecordOnlyInTheOlderPluginIsNotCopiedIntoThePatch) {
  write_bytes(older_, misc_plugin({}, {{0x800, std::string_view{"Shared\0", 7}, 0, 2},
                                       {0x803, std::string_view{"OlderOnly\0", 10}, 0, 9}}));
  write_bytes(newer_, misc_plugin({}, {{0x800, std::string_view{"Shared\0", 7}, 0, 2}}));
  const auto env = open_env();
  radicle_delta_patch_counts counts{};
  const auto output_text = output_.string();
  ASSERT_EQ(radicle_env_build_delta_patch(env.get(), kOlder, kNewer, output_text.c_str(), &counts),
            RADICLE_STATUS_OK);
  EXPECT_EQ(counts.removed, 1u);
  EXPECT_EQ(counts.kept, 0u);
  const auto patch = open_output();
  const radicle_record* record = nullptr;
  EXPECT_EQ(radicle_env_find_editor_id(patch.get(), "OlderOnly", "MISC", &record),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_find_editor_id(patch.get(), "Shared", "MISC", &record),
            RADICLE_STATUS_NOT_FOUND);
}
TEST_F(DeltaPatchCApi, SameLocalIdUnderADifferentMasterListIsStillDropped) {
  write_bytes(older_, misc_plugin({}, {{0x800, std::string_view{"Same\0", 5}, 0, 2}}));
  write_bytes(newer_, misc_plugin({"Fallout4.esm"},
                                  {{0x01000800, std::string_view{"Same\0", 5}, 0, 2}}));
  const auto env = open_env();
  radicle_delta_patch_counts counts{};
  const auto output_text = output_.string();
  ASSERT_EQ(radicle_env_build_delta_patch(env.get(), kOlder, kNewer, output_text.c_str(), &counts),
            RADICLE_STATUS_OK);
  EXPECT_EQ(counts.removed, 1u);
  EXPECT_EQ(counts.kept, 0u);
  const auto patch = open_output();
  const radicle_record* record = nullptr;
  EXPECT_EQ(radicle_env_find_editor_id(patch.get(), "Same", "MISC", &record),
            RADICLE_STATUS_NOT_FOUND);
}
TEST_F(DeltaPatchCApi, DeletedFlagDifferenceKeepsTheRecord) {
  write_bytes(older_, misc_plugin({}, {{0x800, std::string_view{"Gone\0", 5}, 0, 2}}));
  write_bytes(newer_, misc_plugin({}, {{0x800, std::string_view{"Gone\0", 5}, 0x20, 2}}));
  const auto env = open_env();
  radicle_delta_patch_counts counts{};
  const auto output_text = output_.string();
  ASSERT_EQ(radicle_env_build_delta_patch(env.get(), kOlder, kNewer, output_text.c_str(), &counts),
            RADICLE_STATUS_OK);
  EXPECT_EQ(counts.removed, 0u);
  EXPECT_EQ(counts.kept, 1u);
  const auto patch = open_output();
  const radicle_record* kept = by_editor_id(patch.get(), "Gone");
  ASSERT_NE(kept, nullptr);
  radicle_record_info info{};
  ASSERT_EQ(radicle_record_get_info(patch.get(), kept, &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.deleted, 1);
  EXPECT_EQ(info.record_flags, 0x20u);
}
TEST_F(DeltaPatchCApi, ListMergeWritesAPatchAndCountsTheMergedLists) {
  write_bytes(older_, leveled_plugin({}, {{1, 0x000800, 1}, {2, 0x000801, 1}}));
  write_bytes(middle_,
              leveled_plugin({"Older.esp"}, {{1, 0x000800, 1}, {2, 0x000801, 1}, {4, 0x01000804, 1}}));
  write_bytes(newer_, leveled_plugin({"Older.esp"}, {{1, 0x000800, 1}, {3, 0x01000803, 2}}));
  const auto env = open_env_with_middle();
  radicle_list_merge_counts counts{};
  const auto output_text = output_.string();
  ASSERT_EQ(radicle_env_build_list_merge_patch(env.get(), "LVLI", "Merged.esp", output_text.c_str(),
                                               &counts),
            RADICLE_STATUS_OK);
  EXPECT_EQ(counts.merged, 1u);
  EXPECT_EQ(counts.unchanged, 0u);
  const auto patch = open_output();
  const radicle_record* record = nullptr;
  EXPECT_EQ(radicle_env_find_editor_id(patch.get(), "List", "LVLI", &record), RADICLE_STATUS_OK);
  EXPECT_NE(record, nullptr);
}
TEST_F(DeltaPatchCApi, ListMergeReportsAFailedRecordAndWritesNothing) {
  write_bytes(older_, leveled_plugin({}, {{1, 0x000800, 1}}));
  write_bytes(newer_, leveled_plugin({"Older.esp"}, {{1, 0x000800, 1}}, 1));
  const auto env = open_env();
  radicle_list_merge_counts counts{};
  const auto output_text = output_.string();
  EXPECT_EQ(radicle_env_build_list_merge_patch(env.get(), "LVLI", "Merged.esp", output_text.c_str(),
                                               &counts),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(counts.merged, 0u);
  EXPECT_NE(std::string(radicle_last_error()).find("1 failed"), std::string::npos);
  EXPECT_FALSE(std::filesystem::exists(output_));
}
TEST_F(DeltaPatchCApi, ListMergeRefusesALocalizedWinnerInsteadOfCopyingItsStringId) {
  write_bytes(older_, form_list_plugin(0, {}, {0x801}));
  write_bytes(middle_, form_list_plugin(0, {"Older.esp"}, {0x801, 0x802}));
  write_bytes(newer_, form_list_plugin(0x80, {"Older.esp"}, {0x801, 0x803}));
  const auto env = open_env_with_middle();
  radicle_list_merge_counts counts{};
  const auto output_text = output_.string();
  EXPECT_EQ(radicle_env_build_list_merge_patch(env.get(), "FLST", "Merged.esp", output_text.c_str(),
                                               &counts),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_NE(std::string(radicle_last_error()).find("string tables"), std::string::npos) << radicle_last_error();
  EXPECT_FALSE(std::filesystem::exists(output_));
}
TEST_F(DeltaPatchCApi, ListMergeWithNothingToMergeWritesNoFile) {
  write_bytes(older_, leveled_plugin({}, {{1, 0x000800, 1}}));
  write_bytes(newer_, leveled_plugin({"Older.esp"}, {{1, 0x000800, 1}}));
  const auto env = open_env();
  radicle_list_merge_counts counts{7, 7};
  const auto output_text = output_.string();
  EXPECT_EQ(radicle_env_build_list_merge_patch(env.get(), "LVLI", "Merged.esp", output_text.c_str(),
                                               &counts),
            RADICLE_STATUS_OK);
  EXPECT_EQ(counts.merged, 0u);
  EXPECT_EQ(counts.unchanged, 1u);
  EXPECT_FALSE(std::filesystem::exists(output_));
}
TEST_F(DeltaPatchCApi, ListMergeRefusesBadArgumentsAndZeroesTheCounts) {
  write_bytes(older_, leveled_plugin({}, {{1, 0x000800, 1}}));
  write_bytes(newer_, leveled_plugin({"Older.esp"}, {{1, 0x000800, 1}}));
  const auto env = open_env();
  radicle_list_merge_counts counts{7, 7};
  const auto output_text = output_.string();
  EXPECT_EQ(radicle_env_build_list_merge_patch(nullptr, "LVLI", "Merged.esp", output_text.c_str(),
                                               &counts),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_build_list_merge_patch(env.get(), "LVLI", nullptr, output_text.c_str(),
                                               &counts),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_build_list_merge_patch(env.get(), "LVLI", "Merged.esp", nullptr, &counts),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_build_list_merge_patch(env.get(), "LVLI", "Merged.esp", output_text.c_str(),
                                               nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_build_list_merge_patch(env.get(), nullptr, "Merged.esp",
                                               output_text.c_str(), &counts),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_build_list_merge_patch(env.get(), "LVL", "Merged.esp", output_text.c_str(),
                                               &counts),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_build_list_merge_patch(env.get(), "STAT", "Merged.esp", output_text.c_str(),
                                               &counts),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(counts.merged, 0u);
  EXPECT_EQ(counts.unchanged, 0u);
  EXPECT_FALSE(std::filesystem::exists(output_));
}
}  // namespace
}  // namespace sec_test_delta_patch
namespace sec_test_editor_id_text {
namespace {
std::vector<std::byte> make_plugin(bool with_edid) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x801);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  const auto record = fo4::test::begin_record(out, "MISC", 0, 0x00000800);
  if (with_edid) {
    fo4::test::write_subrecord(out, "EDID", std::string_view{"OldEditorId\0", 12});
  }
  fo4::test::write_subrecord(out, "FULL", std::string_view{"Preserved\0", 10});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::vector<std::byte> edid_data(const fo4::Plugin& plugin, const fo4::FormKey& key) {
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) return {};
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature == fo4::sig_edid) return subrecord.data;
  }
  return {};
}
}  // namespace
TEST(EditorIdText, RefusesEmbeddedNul) {
  auto plugin = fo4::read_plugin(make_plugin(true), "Patch.esp");
  const auto key = fo4::FormKey::parse("000800:Patch.esp");
  EXPECT_THROW(fo4::set_record_editor_id(plugin, key, std::string_view{"abc\0def", 7}),
               fo4::FormIdError);
}
TEST(EditorIdText, StoresUtf8AsWindows1252WhenReplacing) {
  auto plugin = fo4::read_plugin(make_plugin(true), "Patch.esp");
  const auto key = fo4::FormKey::parse("000800:Patch.esp");
  ASSERT_TRUE(fo4::set_record_editor_id(plugin, key, "Caf\xC3\xA9"));
  const std::vector<std::byte> expected{
      std::byte{0x43}, std::byte{0x61}, std::byte{0x66}, std::byte{0xE9}, std::byte{0}};
  EXPECT_EQ(edid_data(plugin, key), expected);
}
TEST(EditorIdText, StoresUtf8AsWindows1252WhenInserting) {
  auto plugin = fo4::read_plugin(make_plugin(false), "Patch.esp");
  const auto key = fo4::FormKey::parse("000800:Patch.esp");
  ASSERT_TRUE(fo4::set_record_editor_id(plugin, key, "Caf\xC3\xA9"));
  const std::vector<std::byte> expected{
      std::byte{0x43}, std::byte{0x61}, std::byte{0x66}, std::byte{0xE9}, std::byte{0}};
  EXPECT_EQ(edid_data(plugin, key), expected);
}
TEST(EditorIdText, RefusesCharactersOutsideWindows1252) {
  auto plugin = fo4::read_plugin(make_plugin(false), "Patch.esp");
  const auto key = fo4::FormKey::parse("000800:Patch.esp");
  EXPECT_THROW(fo4::set_record_editor_id(plugin, key, "Snow\xE2\x98\x83"), fo4::FormIdError);
  EXPECT_TRUE(edid_data(plugin, key).empty());
}
}  // namespace sec_test_editor_id_text
