#include "esm_test_helpers.hpp"
#include "env_node_fixture.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/settlement_blueprint.hpp"
#include <cmath>
#include <filesystem>
#include <fstream>
#include <nlohmann/json.hpp>
#include <numbers>

namespace sec_test_placed_data_rows {
using fo4::test::esm::ByteWriter;
namespace {
using Bytes = std::vector<std::byte>;
constexpr auto k_refr = fo4::Signature::from_string("REFR");
constexpr auto k_achr = fo4::Signature::from_string("ACHR");
std::uint32_t raw_id(std::uint32_t local_id) { return 0x01000000u | local_id; }
fo4::FormKey patch_key(std::uint32_t local_id) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Patch.esp"), fo4::LocalFormId{local_id}};
}
std::string path_of(std::string_view record, std::string_view member) { return std::string(record) + "\\" + std::string(member); }
Bytes floats(std::initializer_list<float> values) {
  ByteWriter out;
  for (const auto value : values) out.f32(value);
  return out.bytes;
}
Bytes u32s(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}
Bytes f32_bytes(float value) { return floats({value}); }
using fo4::test::u32_bytes;
Bytes owner_bytes(std::uint32_t owner, std::uint8_t no_crime, std::uint8_t tail) {
  ByteWriter out;
  out.u32(owner);
  out.u32(0);
  out.u8(no_crime);
  out.u8(tail);
  out.u8(tail);
  out.u8(tail);
  return out.bytes;
}
Bytes teleport_bytes() {
  ByteWriter out;
  out.u32(0x00000A40u);
  for (const float value : {1.0f, 2.0f, 3.0f}) out.f32(value);
  for (const float value : {0.5f, -0.25f, 1.5f}) out.f32(value);
  out.u32(0x2u);
  out.u32(0x00000A41u);
  return out.bytes;
}
Bytes occlusion_plane_bytes() {
  ByteWriter out;
  for (const float value : {100.0f, 200.0f, 10.0f, 20.0f, 30.0f, 0.5f, 0.0f, 0.25f, 1.0f}) { out.f32(value); }
  return out.bytes;
}
Bytes radio_bytes() {
  ByteWriter out;
  for (const float value : {98.5f, 10.0f, 500.0f}) out.f32(value);
  out.u32(0x1u);
  return out.bytes;
}
void write_record(ByteWriter& out, std::string_view signature, std::uint32_t local_id, std::initializer_list<std::pair<std::string_view, Bytes>> subs) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, raw_id(local_id));
  for (const auto& sub : subs) fo4::test::write_subrecord(out, sub.first, sub.second);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
std::vector<std::byte> make_plugin() {
  ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {"Fallout4.esm"});
  write_record(out, "REFR", 0x0C10, {{"NAME", u32_bytes(0x00000A20)}, {"DATA", floats({1.5f, -2.25f, 3.0f, 0.5f, -1.0f, 6.25f})},
                {"XOWN", owner_bytes(0x00000A30, 0x01, 0x7F)}, {"XRNK", u32_bytes(0)}, {"XLRM", u32_bytes(0x00000A50)}, {"XLRM", u32_bytes(0x00000A51)},
                {"XORD", u32s({0x00000A60, 0x00000A61, 0x00000A62, 0x00000A63})}});
  write_record(out, "REFR", 0x0C11, {{"DATA", floats({1.0f, 2.0f, 3.0f, 4.0f})}, {"XORD", u32s({0x00000A70, 0x00000A71, 0x00000A72})}});
  write_record(out, "REFR", 0x0C12, {{"DATA", floats({1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f})}});
  write_record(out, "ACHR", 0x0D10, {{"DATA", floats({10.0f, 20.0f, 30.0f, 0.25f, 0.5f, 0.75f})}, {"XRGB", floats({1.25f, -0.5f, 2.5f})},
                 {"XOWN", owner_bytes(0x00000A31, 0x00, 0x11)}});
  write_record(out, "ACHR", 0x0D11, {{"XRGB", u32_bytes(0x00000007)}});
  write_record(out, "REFR", 0x0C14, {{"XTEL", teleport_bytes()}, {"XOCP", occlusion_plane_bytes()}, {"XRDO", radio_bytes()}});
  write_record(out, "REFR", 0x0C15, {{"XTEL", floats({1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f, 7.0f})}, {"XOCP", floats({1.0f, 2.0f, 3.0f, 4.0f, 5.0f})},
                {"XRDO", floats({1.0f, 2.0f})}});
  return out.bytes;
}
std::optional<Bytes> payload_at(const fo4::Plugin& plugin, std::uint32_t local_id, std::string_view signature, std::size_t wanted = 0) {
  const auto* record = fo4::find_record(plugin, patch_key(local_id));
  if (record == nullptr) return std::nullopt;
  std::size_t seen = 0;
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() != signature) continue;
    if (seen++ == wanted) return Bytes(sub.data.begin(), sub.data.end());
  }
  return std::nullopt;
}
std::optional<Bytes> scalar_value(const fo4::Plugin& plugin, std::uint32_t local_id, std::string_view record, std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string(record), path);
  if (!field.has_value()) return std::nullopt;
  const auto payload = payload_at(plugin, local_id, field->scalar.subrecord.to_string());
  if (!payload.has_value()) return std::nullopt;
  const auto bytes = fo4::schema::scalar_field_bytes(*payload, field->scalar);
  if (bytes.empty()) return std::nullopt;
  return Bytes(bytes.begin(), bytes.end());
}
std::optional<Bytes> link_value(const fo4::Plugin& plugin, std::uint32_t local_id, std::string_view record, std::string_view path, std::size_t index = 0) {
  const auto field = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string(record), path);
  if (!field.has_value()) return std::nullopt;
  const auto payload = payload_at(plugin, local_id, field->subrecord.to_string(), index);
  if (!payload.has_value() || payload->size() < field->offset + 4) return std::nullopt;
  Bytes out(4);
  std::memcpy(out.data(), payload->data() + field->offset, 4);
  return out;
}
template <typename Operation> void expect_formlink_error(Operation operation, std::string_view message) {
  try {
    static_cast<void>(operation());
    ADD_FAILURE() << "expected a refusal containing " << message;
  } catch (const fo4::schema::FormLinkFieldError& error) { EXPECT_NE(std::string(error.what()).find(message), std::string::npos) << error.what(); }
}
}  // namespace
TEST(PlacedDataRows, PositionAndRotationRowsAddressTheSixFloatsOfTheDataStruct) {
  const auto position_x = fo4::schema::scalar_field_descriptor(k_refr, "REFR\\PositionX");
  ASSERT_TRUE(position_x.has_value());
  EXPECT_EQ(position_x->scalar.subrecord, fo4::Signature::from_string("DATA"));
  EXPECT_TRUE(position_x->scalar.embedded);
  EXPECT_FALSE(position_x->scalar.address.repeated);
  EXPECT_EQ(position_x->scalar.payload_size, 24u);
  EXPECT_EQ(position_x->scalar.minimum_payload_size, 0u);
  EXPECT_EQ(position_x->scalar.storage, fo4::schema::ScalarStorage::f32);
  const char* members[] = {"PositionX", "PositionY", "PositionZ", "RotationX", "RotationY", "RotationZ"};
  const float values[] = {1.5f, -2.25f, 3.0f, 0.5f, -1.0f, 6.25f};
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  for (std::size_t index = 0; index < 6; ++index) {
    SCOPED_TRACE(members[index]);
    const auto path = path_of("REFR", members[index]);
    const auto field = fo4::schema::scalar_field_descriptor(k_refr, path);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->scalar.offset, index * 4);
    const auto bytes = scalar_value(plugin, 0x0C10, "REFR", path);
    ASSERT_TRUE(bytes.has_value());
    EXPECT_EQ(*bytes, f32_bytes(values[index]));
  }
}
TEST(PlacedDataRows, ShortOrPaddedDataHidesEveryRowAndRefusesTheWrite) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto rotation_z = fo4::schema::scalar_field_descriptor(k_refr, "REFR\\RotationZ");
  const auto position_x = fo4::schema::scalar_field_descriptor(k_refr, "REFR\\PositionX");
  ASSERT_TRUE(rotation_z.has_value());
  ASSERT_TRUE(position_x.has_value());
  EXPECT_FALSE(scalar_value(plugin, 0x0C11, "REFR", "REFR\\PositionX").has_value());
  EXPECT_FALSE(scalar_value(plugin, 0x0C11, "REFR", "REFR\\RotationZ").has_value());
  EXPECT_FALSE(scalar_value(plugin, 0x0C12, "REFR", "REFR\\RotationZ").has_value());
  const auto short_before = payload_at(plugin, 0x0C11, "DATA");
  const auto padded_before = payload_at(plugin, 0x0C12, "DATA");
  ASSERT_TRUE(short_before.has_value());
  ASSERT_TRUE(padded_before.has_value());
  EXPECT_EQ(short_before->size(), 16u);
  EXPECT_EQ(padded_before->size(), 28u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, patch_key(0x0C11), *rotation_z, "2.0"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, patch_key(0x0C12), *position_x, "2.0"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload_at(reread, 0x0C11, "DATA"), short_before);
  EXPECT_EQ(payload_at(reread, 0x0C12, "DATA"), padded_before);
}
TEST(PlacedDataRows, ActorDataSharesTheReferenceLayout) {
  const char* members[] = {"PositionX", "PositionY", "PositionZ", "RotationX", "RotationY", "RotationZ"};
  for (const auto* member : members) {
    SCOPED_TRACE(member);
    const auto refr = fo4::schema::scalar_field_descriptor(k_refr, path_of("REFR", member));
    const auto achr = fo4::schema::scalar_field_descriptor(k_achr, path_of("ACHR", member));
    ASSERT_TRUE(refr.has_value());
    ASSERT_TRUE(achr.has_value());
    EXPECT_EQ(achr->scalar.subrecord, refr->scalar.subrecord);
    EXPECT_EQ(achr->scalar.offset, refr->scalar.offset);
    EXPECT_EQ(achr->scalar.payload_size, refr->scalar.payload_size);
    EXPECT_EQ(achr->scalar.storage, refr->scalar.storage);
  }
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto position_x = scalar_value(plugin, 0x0D10, "ACHR", "ACHR\\PositionX");
  const auto rotation_z = scalar_value(plugin, 0x0D10, "ACHR", "ACHR\\RotationZ");
  ASSERT_TRUE(position_x.has_value());
  ASSERT_TRUE(rotation_z.has_value());
  EXPECT_EQ(*position_x, f32_bytes(10.0f));
  EXPECT_EQ(*rotation_z, f32_bytes(0.75f));
  EXPECT_FALSE(scalar_value(plugin, 0x0D11, "ACHR", "ACHR\\PositionY").has_value());
}
TEST(PlacedDataRows, BipedRotationRowsReadTheTwelveByteXrgbAndLeaveTheFourByteBandUntyped) {
  const auto biped_y = fo4::schema::scalar_field_descriptor(k_achr, "ACHR\\BipedRotationY");
  ASSERT_TRUE(biped_y.has_value());
  EXPECT_EQ(biped_y->scalar.subrecord, fo4::Signature::from_string("XRGB"));
  EXPECT_EQ(biped_y->scalar.payload_size, 12u);
  EXPECT_EQ(biped_y->scalar.offset, 4u);
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto x = scalar_value(plugin, 0x0D10, "ACHR", "ACHR\\BipedRotationX");
  const auto y = scalar_value(plugin, 0x0D10, "ACHR", "ACHR\\BipedRotationY");
  const auto z = scalar_value(plugin, 0x0D10, "ACHR", "ACHR\\BipedRotationZ");
  ASSERT_TRUE(x.has_value());
  ASSERT_TRUE(y.has_value());
  ASSERT_TRUE(z.has_value());
  EXPECT_EQ(*x, f32_bytes(1.25f));
  EXPECT_EQ(*y, f32_bytes(-0.5f));
  EXPECT_EQ(*z, f32_bytes(2.5f));
  EXPECT_FALSE(scalar_value(plugin, 0x0D11, "ACHR", "ACHR\\BipedRotationX").has_value());
  EXPECT_FALSE(fo4::schema::scalar_field_descriptor(k_refr, "REFR\\BipedRotationX").has_value());
}
TEST(PlacedDataRows, BaseRowAcceptsEveryBaseObjectSignatureAndRejectsOtherRecords) {
  const auto base = fo4::schema::formlink_field_descriptor(k_refr, "REFR\\Base");
  ASSERT_TRUE(base.has_value());
  EXPECT_EQ(base->subrecord, fo4::Signature::from_string("NAME"));
  EXPECT_EQ(base->offset, 0u);
  EXPECT_EQ(base->payload_sizes[0], 4u);
  EXPECT_TRUE(base->nullable);
  EXPECT_FALSE(base->address.repeated);
  const auto targets = fo4::schema::formlink_field_targets(*base);
  EXPECT_EQ(targets.size(), 44u);
  for (const auto target : targets) { EXPECT_TRUE(fo4::schema::is_sig_base_object(target)) << target.to_string(); }
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(*base, fo4::Signature::from_string("STAT")));
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(*base, fo4::Signature::from_string("SCRL")));
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(*base, fo4::Signature::from_string("NPC_")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(*base, fo4::Signature::from_string("REGN")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(*base, fo4::Signature::from_string("KYWD")));
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto original = link_value(plugin, 0x0C10, "REFR", "REFR\\Base");
  ASSERT_TRUE(original.has_value());
  EXPECT_EQ(*original, u32_bytes(0x00000A20));
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, patch_key(0x0C10), *base, fo4::FormKey::parse("00000B00:Fallout4.esm")),
            fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto written = link_value(reread, 0x0C10, "REFR", "REFR\\Base");
  const auto payload = payload_at(reread, 0x0C10, "NAME");
  ASSERT_TRUE(written.has_value());
  ASSERT_TRUE(payload.has_value());
  EXPECT_EQ(*written, u32_bytes(0x00000B00));
  EXPECT_EQ(payload->size(), 4u);
}
TEST(PlacedDataRows, OwnershipRowsKeepTheUnusedTailOfTheTwelveByteOwnerStruct) {
  const auto owner = fo4::schema::formlink_field_descriptor(k_refr, "REFR\\Owner");
  const auto no_crime = fo4::schema::scalar_field_descriptor(k_refr, "REFR\\OwnerNoCrime");
  const auto rank = fo4::schema::scalar_field_descriptor(k_refr, "REFR\\OwnerRank");
  ASSERT_TRUE(owner.has_value());
  ASSERT_TRUE(no_crime.has_value());
  ASSERT_TRUE(rank.has_value());
  EXPECT_EQ(owner->payload_sizes[0], 12u);
  EXPECT_EQ(no_crime->scalar.offset, 8u);
  EXPECT_EQ(no_crime->scalar.payload_size, 12u);
  EXPECT_TRUE( fo4::schema::formlink_field_target_allowed(*owner, fo4::Signature::from_string("FACT")));
  EXPECT_TRUE( fo4::schema::formlink_field_target_allowed(*owner, fo4::Signature::from_string("NPC_")));
  EXPECT_FALSE( fo4::schema::formlink_field_target_allowed(*owner, fo4::Signature::from_string("REFR")));
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto owner_id = link_value(plugin, 0x0C10, "REFR", "REFR\\Owner");
  const auto flag = scalar_value(plugin, 0x0C10, "REFR", "REFR\\OwnerNoCrime");
  ASSERT_TRUE(owner_id.has_value());
  ASSERT_TRUE(flag.has_value());
  EXPECT_EQ(*owner_id, u32_bytes(0x00000A30));
  EXPECT_EQ(*flag, Bytes{std::byte{0x01}});
  EXPECT_EQ(fo4::set_record_scalar(plugin, patch_key(0x0C10), *no_crime, "0"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, patch_key(0x0C10), *rank, "4"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto payload = payload_at(reread, 0x0C10, "XOWN");
  const auto rank_payload = payload_at(reread, 0x0C10, "XRNK");
  ASSERT_TRUE(payload.has_value());
  ASSERT_TRUE(rank_payload.has_value());
  ASSERT_EQ(payload->size(), 12u);
  EXPECT_EQ((*payload)[8], std::byte{0x00});
  EXPECT_EQ((*payload)[9], std::byte{0x7F});
  EXPECT_EQ((*payload)[10], std::byte{0x7F});
  EXPECT_EQ((*payload)[11], std::byte{0x7F});
  EXPECT_EQ(Bytes(payload->begin(), payload->begin() + 4), u32_bytes(0x00000A30));
  EXPECT_EQ(*rank_payload, u32_bytes(4));
  const auto before = payload_at(plugin, 0x0C10, "XOWN");
  ASSERT_TRUE(before.has_value());
  expect_formlink_error( [&] {
        static_cast<void>( fo4::set_record_formlink_field(plugin, patch_key(0x0C10), *owner, 0, patch_key(0x0C11)));
      }, "REFR\\Owner target type is not allowed");
  EXPECT_EQ(payload_at(plugin, 0x0C10, "XOWN"), before);
  const auto achr_owner = fo4::schema::formlink_field_descriptor(k_achr, "ACHR\\Owner");
  ASSERT_TRUE(achr_owner.has_value());
  EXPECT_EQ(link_value(plugin, 0x0D10, "ACHR", "ACHR\\Owner"), u32_bytes(0x00000A31));
  expect_formlink_error( [&] {
        static_cast<void>(fo4::set_record_formlink_field(plugin, patch_key(0x0D10), *achr_owner, 0, patch_key(0x0C11)));
      }, "ACHR\\Owner target type is not allowed");
}
TEST(PlacedDataRows, LinkedRoomRowWritesTheSecondOfTwoRepeatedLinks) {
  const auto room = fo4::schema::formlink_field_descriptor(k_refr, "REFR\\LinkedRoom");
  ASSERT_TRUE(room.has_value());
  EXPECT_EQ(room->subrecord, fo4::Signature::from_string("XLRM"));
  EXPECT_EQ(room->payload_sizes[0], 4u);
  EXPECT_TRUE(room->address.repeated);
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto first = link_value(plugin, 0x0C10, "REFR", "REFR\\LinkedRoom", 0);
  const auto second = link_value(plugin, 0x0C10, "REFR", "REFR\\LinkedRoom", 1);
  ASSERT_TRUE(first.has_value());
  ASSERT_TRUE(second.has_value());
  EXPECT_EQ(*first, u32_bytes(0x00000A50));
  EXPECT_EQ(*second, u32_bytes(0x00000A51));
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, patch_key(0x0C10), *room, 1, fo4::FormKey::parse("00000B10:Fallout4.esm")),
            fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto kept = link_value(reread, 0x0C10, "REFR", "REFR\\LinkedRoom", 0);
  const auto changed = link_value(reread, 0x0C10, "REFR", "REFR\\LinkedRoom", 1);
  ASSERT_TRUE(kept.has_value());
  ASSERT_TRUE(changed.has_value());
  EXPECT_EQ(*kept, u32_bytes(0x00000A50));
  EXPECT_EQ(*changed, u32_bytes(0x00000B10));
}
TEST(PlacedDataRows, OcclusionRowsAddressTheFourSlotsOfOneXordStruct) {
  const auto right = fo4::schema::formlink_field_descriptor(k_refr, "REFR\\LinkedOcclusionRight");
  const auto left = fo4::schema::formlink_field_descriptor(k_refr, "REFR\\LinkedOcclusionLeft");
  const auto bottom = fo4::schema::formlink_field_descriptor(k_refr, "REFR\\LinkedOcclusionBottom");
  const auto top = fo4::schema::formlink_field_descriptor(k_refr, "REFR\\LinkedOcclusionTop");
  ASSERT_TRUE(right.has_value());
  ASSERT_TRUE(left.has_value());
  ASSERT_TRUE(bottom.has_value());
  ASSERT_TRUE(top.has_value());
  EXPECT_EQ(right->offset, 0u);
  EXPECT_EQ(left->offset, 4u);
  EXPECT_EQ(bottom->offset, 8u);
  EXPECT_EQ(top->offset, 12u);
  for (const auto* row : {&*right, &*left, &*bottom, &*top}) {
    EXPECT_EQ(row->payload_sizes[0], 16u);
    EXPECT_TRUE(row->nullable);
  }
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto first_slot = link_value(plugin, 0x0C10, "REFR", "REFR\\LinkedOcclusionRight");
  const auto last_slot = link_value(plugin, 0x0C10, "REFR", "REFR\\LinkedOcclusionTop");
  ASSERT_TRUE(first_slot.has_value());
  ASSERT_TRUE(last_slot.has_value());
  EXPECT_EQ(*first_slot, u32_bytes(0x00000A60));
  EXPECT_EQ(*last_slot, u32_bytes(0x00000A63));
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, patch_key(0x0C10), *top, fo4::FormKey::parse("00000B20:Fallout4.esm")),
            fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto payload = payload_at(reread, 0x0C10, "XORD");
  ASSERT_TRUE(payload.has_value());
  ASSERT_EQ(payload->size(), 16u);
  EXPECT_EQ(Bytes(payload->begin(), payload->begin() + 12), u32s({0x00000A60, 0x00000A61, 0x00000A62}));
  EXPECT_EQ(Bytes(payload->begin() + 12, payload->end()), u32_bytes(0x00000B20));
  const auto short_payload = payload_at(plugin, 0x0C11, "XORD");
  ASSERT_TRUE(short_payload.has_value());
  EXPECT_EQ(short_payload->size(), 12u);
  expect_formlink_error( [&] {
        static_cast<void>(fo4::set_record_formlink_field( plugin, patch_key(0x0C11), *right, fo4::FormKey::parse("00000B30:Fallout4.esm")));
      }, "REFR\\LinkedOcclusionRight has unexpected payload size");
  const auto unchanged = payload_at(plugin, 0x0C11, "XORD");
  ASSERT_TRUE(unchanged.has_value());
  EXPECT_EQ(*unchanged, *short_payload);
}
TEST(PlacedDataRows, TeleportRowsSplitDoorTransformFlagsAndInterior) {
  const auto door = fo4::schema::formlink_field_descriptor(k_refr, "REFR\\TeleportDoor");
  const auto interior = fo4::schema::formlink_field_descriptor(k_refr, "REFR\\TeleportTransitionInterior");
  ASSERT_TRUE(door.has_value());
  ASSERT_TRUE(interior.has_value());
  EXPECT_EQ(door->subrecord, fo4::Signature::from_string("XTEL"));
  EXPECT_EQ(door->offset, 0u);
  EXPECT_EQ(door->payload_sizes[0], 36u);
  EXPECT_FALSE(door->nullable);
  EXPECT_FALSE(door->address.repeated);
  EXPECT_EQ(interior->subrecord, fo4::Signature::from_string("XTEL"));
  EXPECT_EQ(interior->offset, 32u);
  EXPECT_EQ(interior->payload_sizes[0], 36u);
  EXPECT_TRUE(interior->nullable);
  const char* members[] = {"TeleportPositionX", "TeleportPositionY", "TeleportPositionZ", "TeleportRotationX", "TeleportRotationY", "TeleportRotationZ"};
  const float values[] = {1.0f, 2.0f, 3.0f, 0.5f, -0.25f, 1.5f};
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  for (std::size_t index = 0; index < 6; ++index) {
    SCOPED_TRACE(members[index]);
    const auto path = path_of("REFR", members[index]);
    const auto field = fo4::schema::scalar_field_descriptor(k_refr, path);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->scalar.offset, 4 + index * 4);
    EXPECT_EQ(field->scalar.payload_size, 36u);
    EXPECT_EQ(field->scalar.minimum_payload_size, 0u);
    const auto bytes = scalar_value(plugin, 0x0C14, "REFR", path);
    ASSERT_TRUE(bytes.has_value());
    EXPECT_EQ(*bytes, f32_bytes(values[index]));
  }
  const auto flags = fo4::schema::scalar_field_descriptor(k_refr, "REFR\\TeleportFlags");
  ASSERT_TRUE(flags.has_value());
  EXPECT_EQ(flags->scalar.offset, 28u);
  EXPECT_EQ(flags->scalar.storage, fo4::schema::ScalarStorage::u32);
  EXPECT_EQ(flags->scalar.payload_size, 36u);
  EXPECT_EQ(scalar_value(plugin, 0x0C14, "REFR", "REFR\\TeleportFlags"), u32_bytes(0x2u));
  EXPECT_EQ(link_value(plugin, 0x0C14, "REFR", "REFR\\TeleportDoor"), u32_bytes(0x00000A40));
  EXPECT_EQ(link_value(plugin, 0x0C14, "REFR", "REFR\\TeleportTransitionInterior"), u32_bytes(0x00000A41));
  auto writable = fo4::read_plugin(make_plugin(), "Patch.esp");
  EXPECT_EQ(fo4::set_record_scalar(writable, patch_key(0x0C14), *flags, "0"), fo4::ScalarMutationStatus::updated);
  auto reread = fo4::read_plugin(fo4::write_plugin(writable), "Patch.esp");
  const auto payload = payload_at(reread, 0x0C14, "XTEL");
  ASSERT_TRUE(payload.has_value());
  ASSERT_EQ(payload->size(), 36u);
  EXPECT_EQ(Bytes(payload->begin() + 4, payload->begin() + 28), floats({1.0f, 2.0f, 3.0f, 0.5f, -0.25f, 1.5f}));
  EXPECT_EQ(Bytes(payload->begin() + 28, payload->begin() + 32), u32_bytes(0));
  EXPECT_EQ(Bytes(payload->begin() + 32, payload->end()), u32_bytes(0x00000A41));
  const auto rotation_z = fo4::schema::scalar_field_descriptor(k_refr, "REFR\\TeleportRotationZ");
  ASSERT_TRUE(rotation_z.has_value());
  EXPECT_EQ(fo4::set_record_scalar(reread, patch_key(0x0C14), *rotation_z, "0.75"), fo4::ScalarMutationStatus::updated);
  auto rotated = fo4::read_plugin(fo4::write_plugin(reread), "Patch.esp");
  const auto rotated_payload = payload_at(rotated, 0x0C14, "XTEL");
  ASSERT_TRUE(rotated_payload.has_value());
  EXPECT_EQ(Bytes(rotated_payload->begin() + 24, rotated_payload->begin() + 28), f32_bytes(0.75f));
  EXPECT_EQ(Bytes(rotated_payload->begin() + 28, rotated_payload->begin() + 32), u32_bytes(0));
  EXPECT_EQ(Bytes(rotated_payload->begin(), rotated_payload->begin() + 4), u32_bytes(0x00000A40));
  EXPECT_FALSE(scalar_value(rotated, 0x0C15, "REFR", "REFR\\TeleportPositionX").has_value());
  EXPECT_FALSE(scalar_value(rotated, 0x0C15, "REFR", "REFR\\TeleportFlags").has_value());
  EXPECT_FALSE(link_value(rotated, 0x0C15, "REFR", "REFR\\TeleportTransitionInterior").has_value());
  const auto ragged = payload_at(rotated, 0x0C15, "XTEL");
  ASSERT_TRUE(ragged.has_value());
  expect_formlink_error( [&] {
        static_cast<void>(fo4::set_record_formlink_field( rotated, patch_key(0x0C15), *door, fo4::FormKey::parse("00000A42:Fallout4.esm")));
      }, "REFR\\TeleportDoor has unexpected payload size");
  EXPECT_EQ(fo4::set_record_scalar(rotated, patch_key(0x0C15), *flags, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(payload_at(rotated, 0x0C15, "XTEL"), ragged);
}
TEST(PlacedDataRows, OcclusionPlaneRowsAddressSizePositionAndQuaternion) {
  const char* members[] = {"OcclusionPlaneWidth", "OcclusionPlaneHeight", "OcclusionPlanePositionX", "OcclusionPlanePositionY", "OcclusionPlanePositionZ",
                           "OcclusionPlaneRotationQ1", "OcclusionPlaneRotationQ2", "OcclusionPlaneRotationQ3", "OcclusionPlaneRotationQ4"};
  const float values[] = {100.0f, 200.0f, 10.0f, 20.0f, 30.0f, 0.5f, 0.0f, 0.25f, 1.0f};
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  for (std::size_t index = 0; index < 9; ++index) {
    SCOPED_TRACE(members[index]);
    const auto path = path_of("REFR", members[index]);
    const auto field = fo4::schema::scalar_field_descriptor(k_refr, path);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->scalar.subrecord, fo4::Signature::from_string("XOCP"));
    EXPECT_EQ(field->scalar.offset, index * 4);
    EXPECT_EQ(field->scalar.payload_size, 36u);
    const auto bytes = scalar_value(plugin, 0x0C14, "REFR", path);
    ASSERT_TRUE(bytes.has_value());
    EXPECT_EQ(*bytes, f32_bytes(values[index]));
  }
  auto writable = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto height = fo4::schema::scalar_field_descriptor(k_refr, "REFR\\OcclusionPlaneHeight");
  ASSERT_TRUE(height.has_value());
  EXPECT_EQ(fo4::set_record_scalar(writable, patch_key(0x0C14), *height, "250.0"), fo4::ScalarMutationStatus::updated);
  auto reread = fo4::read_plugin(fo4::write_plugin(writable), "Patch.esp");
  const auto payload = payload_at(reread, 0x0C14, "XOCP");
  ASSERT_TRUE(payload.has_value());
  ASSERT_EQ(payload->size(), 36u);
  EXPECT_EQ(Bytes(payload->begin(), payload->begin() + 4), f32_bytes(100.0f));
  EXPECT_EQ(Bytes(payload->begin() + 4, payload->begin() + 8), f32_bytes(250.0f));
  EXPECT_EQ(Bytes(payload->begin() + 8, payload->begin() + 20), floats({10.0f, 20.0f, 30.0f}));
  EXPECT_EQ(Bytes(payload->begin() + 20, payload->end()), floats({0.5f, 0.0f, 0.25f, 1.0f}));
  for (const char* member : members) {
    SCOPED_TRACE(member);
    EXPECT_FALSE(scalar_value(reread, 0x0C15, "REFR", path_of("REFR", member)).has_value());
  }
  const auto ragged = payload_at(reread, 0x0C15, "XOCP");
  ASSERT_TRUE(ragged.has_value());
  EXPECT_EQ(ragged->size(), 20u);
  EXPECT_EQ(fo4::set_record_scalar(reread, patch_key(0x0C15), *height, "1.0"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(payload_at(reread, 0x0C15, "XOCP"), ragged);
}
TEST(PlacedDataRows, RadioRowsAddressThreeDistancesAndOneFlagWord) {
  const char* members[] = {"RadioFrequency", "RadioMinWeakDistance", "RadioMaxWeakDistance"};
  const float values[] = {98.5f, 10.0f, 500.0f};
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  for (std::size_t index = 0; index < 3; ++index) {
    SCOPED_TRACE(members[index]);
    const auto path = path_of("REFR", members[index]);
    const auto field = fo4::schema::scalar_field_descriptor(k_refr, path);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->scalar.subrecord, fo4::Signature::from_string("XRDO"));
    EXPECT_EQ(field->scalar.offset, index * 4);
    EXPECT_EQ(field->scalar.payload_size, 16u);
    const auto bytes = scalar_value(plugin, 0x0C14, "REFR", path);
    ASSERT_TRUE(bytes.has_value());
    EXPECT_EQ(*bytes, f32_bytes(values[index]));
  }
  const auto radio_flags = fo4::schema::scalar_field_descriptor(k_refr, "REFR\\RadioFlags");
  ASSERT_TRUE(radio_flags.has_value());
  EXPECT_EQ(radio_flags->scalar.offset, 12u);
  EXPECT_EQ(radio_flags->scalar.storage, fo4::schema::ScalarStorage::u32);
  EXPECT_EQ(scalar_value(plugin, 0x0C14, "REFR", "REFR\\RadioFlags"), u32_bytes(0x1u));
  auto writable = fo4::read_plugin(make_plugin(), "Patch.esp");
  EXPECT_EQ(fo4::set_record_scalar(writable, patch_key(0x0C14), *radio_flags, "0"), fo4::ScalarMutationStatus::updated);
  auto reread = fo4::read_plugin(fo4::write_plugin(writable), "Patch.esp");
  const auto payload = payload_at(reread, 0x0C14, "XRDO");
  ASSERT_TRUE(payload.has_value());
  ASSERT_EQ(payload->size(), 16u);
  EXPECT_EQ(Bytes(payload->begin(), payload->begin() + 12), floats({98.5f, 10.0f, 500.0f}));
  EXPECT_EQ(Bytes(payload->begin() + 12, payload->end()), u32_bytes(0));
  for (const char* member : members) {
    SCOPED_TRACE(member);
    EXPECT_FALSE(scalar_value(reread, 0x0C15, "REFR", path_of("REFR", member)).has_value());
  }
  EXPECT_FALSE(scalar_value(reread, 0x0C15, "REFR", "REFR\\RadioFlags").has_value());
  const auto ragged = payload_at(reread, 0x0C15, "XRDO");
  ASSERT_TRUE(ragged.has_value());
  EXPECT_EQ(ragged->size(), 8u);
  EXPECT_EQ(fo4::set_record_scalar(reread, patch_key(0x0C15), *radio_flags, "0"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(payload_at(reread, 0x0C15, "XRDO"), ragged);
}
TEST(PlacedDataRows, EveryTeleportOcclusionAndRadioRowWritesWithoutMovingANeighbour) {
  struct Row {
    std::string_view path;
    std::string_view value;
  };
  const Row rows[] = {
      {"REFR\\TeleportPositionX", "11.5"},    {"REFR\\TeleportPositionY", "12.5"}, {"REFR\\TeleportPositionZ", "13.5"},    {"REFR\\TeleportRotationX", "14.5"},
      {"REFR\\TeleportRotationY", "15.5"},    {"REFR\\TeleportRotationZ", "16.5"},
      {"REFR\\TeleportFlags", "3"},           {"REFR\\OcclusionPlaneWidth", "21.5"},
      {"REFR\\OcclusionPlaneHeight", "22.5"}, {"REFR\\OcclusionPlanePositionX", "23.5"},
      {"REFR\\OcclusionPlanePositionY", "24.5"}, {"REFR\\OcclusionPlanePositionZ", "25.5"},
      {"REFR\\OcclusionPlaneRotationQ1", "26.5"}, {"REFR\\OcclusionPlaneRotationQ2", "27.5"},
      {"REFR\\OcclusionPlaneRotationQ3", "28.5"}, {"REFR\\OcclusionPlaneRotationQ4", "29.5"},
      {"REFR\\RadioFrequency", "31.5"},       {"REFR\\RadioMinWeakDistance", "32.5"}, {"REFR\\RadioMaxWeakDistance", "33.5"}, {"REFR\\RadioFlags", "0"}, };
  const auto baseline = fo4::read_plugin(make_plugin(), "Patch.esp");
  for (const auto& row : rows) {
    SCOPED_TRACE(row.path);
    const auto field = fo4::schema::scalar_field_descriptor(k_refr, row.path);
    ASSERT_TRUE(field.has_value());
    auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
    ASSERT_EQ(fo4::set_record_scalar(plugin, patch_key(0x0C14), *field, row.value), fo4::ScalarMutationStatus::updated);
    const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
    const auto encoded = fo4::schema::encode_scalar(row.value, field->scalar);
    for (const auto& other : rows) {
      SCOPED_TRACE(other.path);
      const auto written = scalar_value(reread, 0x0C14, "REFR", other.path);
      ASSERT_TRUE(written.has_value());
      if (other.path == row.path) {
        EXPECT_EQ(*written, Bytes(encoded.begin(), encoded.end()));
      } else {
        const auto original = scalar_value(baseline, 0x0C14, "REFR", other.path);
        ASSERT_TRUE(original.has_value());
        EXPECT_EQ(*written, *original);
      }
    }
  }
}
}  // namespace sec_test_placed_data_rows

namespace sec_test_settlement_blueprint {
namespace {
using fo4::test::envnode::Node;
using fo4::test::envnode::grp;
using fo4::test::envnode::make_plugin;
using fo4::test::envnode::rec;
using fo4::test::envnode::top;
using fo4::test::envnode::zstring;
constexpr std::uint32_t k_placeable = 0x800;
constexpr std::uint32_t k_component = 0x801;
constexpr std::uint32_t k_deleted = 0x802;
constexpr std::uint32_t k_interior_cell = 0x810;
constexpr std::uint32_t k_world = 0x820;
constexpr std::uint32_t k_cell_west = 0x830;
constexpr std::uint32_t k_cell_east = 0x831;
constexpr const char* k_player = "ZedPlayerName";
std::uint32_t block_label(std::int32_t x, std::int32_t y, bool block) {
  const auto layout = fo4::forms::exterior_cell_grid_layout(x, y);
  return fo4::forms::exterior_grid_group_label_u32(block ? layout.block_x : layout.subblock_x, block ? layout.block_y : layout.subblock_y);
}
std::vector<std::byte> xclc(std::int32_t x, std::int32_t y) {
  fo4::test::ByteWriter out;
  out.i32(x);
  out.i32(y);
  out.u32(0);
  return out.bytes;
}
Node exterior_cell(std::uint32_t id, std::int32_t x) {
  return rec("CELL", id, {{"EDID", zstring("Outside")}, {"DATA", {std::byte{0x02}, std::byte{0x00}}}, {"XCLC", xclc(x, 0)}});
}
fo4::env::Environment make_env() {
  const std::vector<Node> groups{
      top("STAT", {rec("STAT", k_placeable, {{"EDID", zstring("Placeable")}}), rec("STAT", k_deleted, {{"EDID", zstring("Gone")}}, 0x20)}),
      top("CMPO", {rec("CMPO", k_component, {{"EDID", zstring("Component")}})}), top("CELL", {grp(0, 2, {grp(0, 3, {rec("CELL", k_interior_cell,
                                             {{"EDID", zstring("Inside")}, {"DATA", {std::byte{0x01}, std::byte{0x00}}}})})})}),
      top("WRLD", {rec("WRLD", k_world, {{"EDID", zstring("World")}}), grp(k_world, 1, {grp(block_label(0, 0, true), 4, {grp(block_label(0, 0, false), 5,
                                 {exterior_cell(k_cell_west, 0), exterior_cell(k_cell_east, 1)})})})}), };
  return fo4::env::Environment::from_plugins({fo4::read_plugin(make_plugin({}, groups), "Base.esm")});
}
bool is_placeable(std::string_view signature) { return signature == "STAT"; }
nlohmann::json item(const char* plugin, const char* form_id, double x, double rot_z = 0.0) {
  return {{"name", "Thing"}, {"plugin_name", plugin}, {"FormID", form_id}, {"posX", x}, {"posY", 20.0}, {"posZ", 30.0},
          {"rotX", 0.0}, {"rotY", 0.0}, {"rotZ", rot_z}, {"Scale", 1.0}, {"ConnectedObjects", ""}, {"ExtraData", ""}};
}
// Constraint: a vector, because MSVC turns a one-element braced json list into the element, not an array.
std::string blueprint_text(const std::vector<nlohmann::json>& items, bool interior = true) {
  return nlohmann::json{{"header", {{"cell_id", interior ? "000810" : "000830"}, {"cell_plugin", "Base.esm"}, {"isInterior", interior ? 1 : 0},
                                    {"player_name", k_player}, {"settlement_name", "Test Camp"}}}, {"items", nlohmann::json::array_t(items.begin(), items.end())},
                        {"workshop", {{"id", "000001"}}}}
      .dump();
}
const fo4::forms::BlueprintSkipped* skipped_at(const fo4::forms::BlueprintPlan& plan, std::size_t index) {
  for (const auto& entry : plan.skipped) { if (entry.index == index) return &entry; }
  return nullptr;
}
}  // namespace
// Must catch: header fields read from the wrong keys, or the player name leaking into any parsed or planned string.
TEST(SettlementBlueprint, ParsesHeaderAndNeverKeepsThePlayerName) {
  const auto blueprint = fo4::forms::parse_settlement_blueprint(blueprint_text({item("Base.esm", "000800", 1.0)}));
  EXPECT_EQ(blueprint.cell_plugin, "Base.esm");
  EXPECT_EQ(blueprint.cell_id, "000810");
  EXPECT_EQ(blueprint.settlement_name, "Test Camp");
  EXPECT_TRUE(blueprint.interior);
  ASSERT_EQ(blueprint.items.size(), 1u);
  const auto env = make_env();
  const auto plan = fo4::forms::plan_settlement_blueprint(env, blueprint, *fo4::forms::blueprint_header_cell(env, blueprint), is_placeable);
  std::string everything = blueprint.cell_plugin + blueprint.cell_id + blueprint.settlement_name;
  for (const auto& entry : blueprint.items) everything += entry.name + entry.plugin_name + entry.form_id;
  for (const auto& entry : plan.placements) everything += entry.name + entry.base.to_string() + entry.cell.to_string();
  for (const auto& entry : plan.skipped) everything += entry.name + entry.plugin_name + entry.form_id;
  EXPECT_EQ(everything.find(k_player), std::string::npos);
}
// Must catch: a JSON error message that quotes the file (and so the player name), and a non-object or item-less file being accepted.
TEST(SettlementBlueprint, RefusesBadFilesWithFixedMessages) {
  const std::string broken = std::string{R"({"header":{"player_name":")"} + k_player + R"(", "items": [)";
  for (const std::string& text : {broken, std::string{"[1,2]"}, std::string{R"({"header":{}})"}, std::string{}}) {
    try {
      static_cast<void>(fo4::forms::parse_settlement_blueprint(text));
      ADD_FAILURE() << "accepted: " << text;
    } catch (const fo4::forms::BlueprintError& error) {
      EXPECT_EQ(std::string{error.what()}.find(k_player), std::string::npos);
    }
  }
  EXPECT_THROW(static_cast<void>(fo4::forms::read_settlement_blueprint("no-such-folder/missing.json")), fo4::forms::BlueprintError);
}
// Must catch: a file path that is not read, and a file read that keeps the player name.
TEST(SettlementBlueprint, ReadsAFileFromDisk) {
  const auto path = std::filesystem::temp_directory_path() / "fo4_settlement_blueprint_read_test.json";
  {
    std::ofstream out{path, std::ios::binary};
    out << blueprint_text({item("Base.esm", "000800", 1.0)});
  }
  const auto blueprint = fo4::forms::read_settlement_blueprint(path);
  std::filesystem::remove(path);
  EXPECT_EQ(blueprint.settlement_name, "Test Camp");
  EXPECT_EQ(blueprint.items.size(), 1u);
}
// Must catch: degrees stored unconverted (placed references store radians), scale dropped, the FormID_dec fallback ignored.
TEST(SettlementBlueprint, MapsItemsAndConvertsDegreesToRadians) {
  auto first = item("Base.esm", "000800", 100.0, 180.0);
  first["rotX"] = 90.0;
  first["Scale"] = 2.0;
  auto second = item("Base.esm", "ignored", 5.0);
  second.erase("FormID");
  second["FormID_dec"] = 2048;
  const auto blueprint = fo4::forms::parse_settlement_blueprint(blueprint_text({first, second}));
  const auto env = make_env();
  const auto cell = fo4::forms::blueprint_header_cell(env, blueprint);
  ASSERT_TRUE(cell.has_value());
  EXPECT_EQ(cell->to_string(), "000810:Base.esm");
  const auto plan = fo4::forms::plan_settlement_blueprint(env, blueprint, *cell, is_placeable);
  EXPECT_TRUE(plan.interior);
  EXPECT_TRUE(plan.skipped.empty());
  ASSERT_EQ(plan.placements.size(), 2u);
  const auto& placed = plan.placements[0];
  EXPECT_EQ(placed.base.to_string(), "000800:Base.esm");
  EXPECT_EQ(placed.cell, *cell);
  EXPECT_FLOAT_EQ(placed.transform.x, 100.0f);
  EXPECT_FLOAT_EQ(placed.transform.y, 20.0f);
  EXPECT_FLOAT_EQ(placed.transform.z, 30.0f);
  EXPECT_NEAR(placed.transform.rx, std::numbers::pi / 2.0, 1e-6);
  EXPECT_NEAR(placed.transform.rz, std::numbers::pi, 1e-6);
  ASSERT_TRUE(placed.scale.has_value());
  EXPECT_FLOAT_EQ(*placed.scale, 2.0f);
  EXPECT_EQ(plan.placements[1].base.to_string(), "000800:Base.esm");
  EXPECT_FALSE(plan.placements[1].scale.has_value());
}
// Must catch: an unmappable item silently dropped or placed, and the wrong reason reported for it.
TEST(SettlementBlueprint, ReportsEveryUnmappedReason) {
  auto no_x = item("Base.esm", "000800", 1.0);
  no_x.erase("posX");
  auto zero_scale = item("Base.esm", "000800", 1.0);
  zero_scale["Scale"] = 0.0;
  const auto blueprint = fo4::forms::parse_settlement_blueprint(blueprint_text({
      item("Missing.esp", "000800", 1.0), item("Base.esm", "000899", 1.0), item("Base.esm", "000801", 1.0), item("Base.esm", "000802", 1.0),
      item("Base.esm", "0100800", 1.0), item("Base.esm", "XYZ", 1.0), no_x, zero_scale, item("Base.esm", "000800", 1.0), }));
  const auto env = make_env();
  const auto plan = fo4::forms::plan_settlement_blueprint(env, blueprint, *fo4::forms::blueprint_header_cell(env, blueprint), is_placeable);
  using Reason = fo4::forms::BlueprintSkipReason;
  const std::pair<std::size_t, Reason> expected[] = {
      {0, Reason::plugin_missing}, {1, Reason::record_missing}, {2, Reason::not_placeable}, {3, Reason::record_missing},
      {4, Reason::unsupported_id}, {5, Reason::unsupported_id}, {6, Reason::bad_value},     {7, Reason::bad_value}, };
  EXPECT_EQ(plan.skipped.size(), 8u);
  for (const auto& [index, reason] : expected) {
    const auto* entry = skipped_at(plan, index);
    ASSERT_NE(entry, nullptr) << index;
    EXPECT_EQ(entry->reason, reason) << index;
  }
  EXPECT_EQ(skipped_at(plan, 0)->plugin_name, "Missing.esp");
  EXPECT_EQ(skipped_at(plan, 1)->form_id, "000899");
  ASSERT_EQ(plan.placements.size(), 1u);
  EXPECT_EQ(plan.placements[0].index, 8u);
}
// Must catch: ConnectedObjects/ExtraData making an item vanish, or the skipped data not being counted.
TEST(SettlementBlueprint, CountsSkippedDataButStillPlacesTheItem) {
  auto connected = item("Base.esm", "000800", 1.0);
  connected["ConnectedObjects"] = "abc";
  auto extra = item("Base.esm", "000800", 2.0);
  extra["ExtraData"] = "xyz";
  auto both = item("Base.esm", "000800", 3.0);
  both["ConnectedObjects"] = "abc";
  both["ExtraData"] = "xyz";
  const auto blueprint = fo4::forms::parse_settlement_blueprint( blueprint_text({connected, extra, both, item("Base.esm", "000800", 4.0)}));
  const auto env = make_env();
  const auto plan = fo4::forms::plan_settlement_blueprint(env, blueprint, *fo4::forms::blueprint_header_cell(env, blueprint), is_placeable);
  EXPECT_EQ(plan.placements.size(), 4u);
  EXPECT_EQ(plan.connected_objects_skipped, 2u);
  EXPECT_EQ(plan.extra_data_skipped, 2u);
}
// Must catch: an exterior batch sent to one cell, which the placement path refuses as a whole when any item is outside that grid.
TEST(SettlementBlueprint, ExteriorItemsGoToTheCellAtTheirGridPosition) {
  const auto blueprint = fo4::forms::parse_settlement_blueprint(blueprint_text(
      {item("Base.esm", "000800", 100.0), item("Base.esm", "000800", 5000.0), item("Base.esm", "000800", 9000.0)}, false));
  const auto env = make_env();
  const auto cell = fo4::forms::blueprint_header_cell(env, blueprint);
  ASSERT_TRUE(cell.has_value());
  EXPECT_EQ(cell->to_string(), "000830:Base.esm");
  const auto plan = fo4::forms::plan_settlement_blueprint(env, blueprint, *cell, is_placeable);
  EXPECT_FALSE(plan.interior);
  ASSERT_EQ(plan.placements.size(), 2u);
  EXPECT_EQ(plan.placements[0].cell.to_string(), "000830:Base.esm");
  EXPECT_EQ(plan.placements[1].cell.to_string(), "000831:Base.esm");
  ASSERT_EQ(plan.skipped.size(), 1u);
  EXPECT_EQ(plan.skipped[0].reason, fo4::forms::BlueprintSkipReason::no_cell);
  EXPECT_EQ(plan.skipped[0].index, 2u);
}
// Must catch: a header that names a missing plugin, a missing record or a non-cell record being used as the target cell.
TEST(SettlementBlueprint, HeaderCellMustBeALoadedCell) {
  const auto env = make_env();
  fo4::forms::SettlementBlueprint blueprint;
  blueprint.cell_plugin = "Base.esm";
  blueprint.cell_id = "000810";
  EXPECT_TRUE(fo4::forms::blueprint_header_cell(env, blueprint).has_value());
  blueprint.cell_plugin = "Other.esp";
  EXPECT_FALSE(fo4::forms::blueprint_header_cell(env, blueprint).has_value());
  blueprint.cell_plugin = "Base.esm";
  blueprint.cell_id = "000800";
  EXPECT_FALSE(fo4::forms::blueprint_header_cell(env, blueprint).has_value());
  blueprint.cell_id = "000999";
  EXPECT_FALSE(fo4::forms::blueprint_header_cell(env, blueprint).has_value());
  blueprint.cell_id = "zz";
  EXPECT_FALSE(fo4::forms::blueprint_header_cell(env, blueprint).has_value());
}
}  // namespace sec_test_settlement_blueprint
