#include "esm_test_helpers.hpp"
#include "fo4/forms/placed_reference_authoring.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/preflight.hpp"
#include <bit>

namespace sec_test_refr_extra_rows {
using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes;
namespace {
using Bytes = std::vector<std::byte>;
struct ScalarRow {
  std::string_view record;
  std::string_view path;
  std::string_view subrecord;
  std::size_t offset;
  fo4::schema::ScalarStorage storage;
  bool embedded;
  std::size_t payload_size;
  std::size_t minimum_payload_size;
  bool repeated = false;
};
struct LinkRow {
  std::string_view record;
  std::string_view path;
  std::string_view subrecord;
  std::size_t offset;
  std::uint32_t payload_size;
  std::string_view target;
  bool nullable = false;
  bool repeated = false;
  std::size_t stride = 0;
};
constexpr auto f32 = fo4::schema::ScalarStorage::f32;
constexpr auto i32 = fo4::schema::ScalarStorage::i32;
constexpr auto u8 = fo4::schema::ScalarStorage::u8;
constexpr auto u32 = fo4::schema::ScalarStorage::u32;
constexpr auto i16 = fo4::schema::ScalarStorage::i16;
constexpr ScalarRow k_scalar_rows[] = {
    {"REFR", "REFR\\Radius", "XRDS", 0, f32, false, 0, 0}, {"REFR", "REFR\\ItemCount", "XCNT", 0, i32, false, 0, 0},
    {"REFR", "REFR\\AmmoCount", "XAMC", 0, u32, false, 0, 0}, {"REFR", "REFR\\CollisionLayer", "XTRI", 0, u32, false, 0, 0},
    {"REFR", "REFR\\HeadTrackingWeight", "XHTW", 0, f32, false, 0, 0}, {"REFR", "REFR\\FavorCost", "XFVC", 0, f32, false, 0, 0},
    {"REFR", "REFR\\AlphaCutoff", "XALP", 0, u8, true, 2, 0}, {"REFR", "REFR\\AlphaBase", "XALP", 1, u8, true, 2, 0},
    {"REFR", "REFR\\LockLevel", "XLOC", 0, u8, true, 16, 0}, {"REFR", "REFR\\LockFlags", "XLOC", 8, u8, true, 16, 0},
    {"REFR", "REFR\\MapFlags", "FNAM", 0, u8, false, 0, 0}, {"REFR", "REFR\\MapMarkerType", "TNAM", 0, u8, true, 2, 0},
    {"REFR", "REFR\\LightFov", "XLIG", 0, f32, true, 0, 0}, {"REFR", "REFR\\LightFade", "XLIG", 4, f32, true, 0, 0},
    {"REFR", "REFR\\LightEndDistanceCap", "XLIG", 8, f32, true, 0, 0}, {"REFR", "REFR\\LightShadowDepthBias", "XLIG", 12, f32, true, 0, 0},
    {"REFR", "REFR\\LightNearClip", "XLIG", 16, f32, true, 0, 20}, {"REFR", "REFR\\LightVolumetricIntensity", "XLIG", 20, f32, true, 0, 24},
    {"PGRE", "PGRE\\AmmoCount", "XAMC", 0, u32, false, 0, 0}, {"PGRE", "PGRE\\HeadTrackingWeight", "XHTW", 0, f32, false, 0, 0},
    {"REFR", "REFR\\ActivateParentOnly", "XAPD", 0, u8, false, 0, 0}, {"REFR", "REFR\\ActivateParentDelay", "XAPR", 4, f32, true, 8, 0, true},
    {"REFR", "REFR\\WaterCurrentLinearVelocityX", "XCVL", 0, f32, true, 12, 0}, {"REFR", "REFR\\WaterCurrentLinearVelocityY", "XCVL", 4, f32, true, 12, 0},
    {"REFR", "REFR\\WaterCurrentLinearVelocityZ", "XCVL", 8, f32, true, 12, 0}, {"REFR", "REFR\\WaterCurrentRotationalVelocityX", "XCVR", 0, f32, true, 12, 0},
    {"REFR", "REFR\\WaterCurrentRotationalVelocityY", "XCVR", 4, f32, true, 12, 0},
    {"REFR", "REFR\\WaterCurrentRotationalVelocityZ", "XCVR", 8, f32, true, 12, 0}, {"REFR", "REFR\\PowerGridCount", "XWPG", 0, u32, false, 0, 0, true},
    {"REFR", "REFR\\SplineSlack", "XBSD", 0, f32, true, 0, 20}, {"REFR", "REFR\\SplineThickness", "XBSD", 4, f32, true, 0, 20},
    {"REFR", "REFR\\SplineHalfExtentX", "XBSD", 8, f32, true, 0, 20}, {"REFR", "REFR\\SplineHalfExtentY", "XBSD", 12, f32, true, 0, 20},
    {"REFR", "REFR\\SplineHalfExtentZ", "XBSD", 16, f32, true, 0, 20}, {"REFR", "REFR\\SplineWindDetachedEnd", "XBSD", 20, u8, true, 0, 21},
    {"REFR", "REFR\\SplineWindDetachedEndBelow131", "XBSD", 28, u8, true, 0, 29},
    {"REFR", "REFR\\DecalWidthScale", "XPDD", 0, f32, true, 8, 0}, {"REFR", "REFR\\DecalHeightScale", "XPDD", 4, f32, true, 8, 0},
    {"REFR", "REFR\\TeleportPositionX", "XTEL", 4, f32, true, 36, 0}, {"REFR", "REFR\\TeleportPositionY", "XTEL", 8, f32, true, 36, 0},
    {"REFR", "REFR\\TeleportPositionZ", "XTEL", 12, f32, true, 36, 0}, {"REFR", "REFR\\TeleportRotationX", "XTEL", 16, f32, true, 36, 0},
    {"REFR", "REFR\\TeleportRotationY", "XTEL", 20, f32, true, 36, 0}, {"REFR", "REFR\\TeleportRotationZ", "XTEL", 24, f32, true, 36, 0},
    {"REFR", "REFR\\TeleportFlags", "XTEL", 28, u32, true, 36, 0}, {"REFR", "REFR\\OcclusionPlaneWidth", "XOCP", 0, f32, true, 36, 0},
    {"REFR", "REFR\\OcclusionPlaneHeight", "XOCP", 4, f32, true, 36, 0}, {"REFR", "REFR\\OcclusionPlanePositionX", "XOCP", 8, f32, true, 36, 0},
    {"REFR", "REFR\\OcclusionPlanePositionY", "XOCP", 12, f32, true, 36, 0}, {"REFR", "REFR\\OcclusionPlanePositionZ", "XOCP", 16, f32, true, 36, 0},
    {"REFR", "REFR\\OcclusionPlaneRotationQ1", "XOCP", 20, f32, true, 36, 0}, {"REFR", "REFR\\OcclusionPlaneRotationQ2", "XOCP", 24, f32, true, 36, 0},
    {"REFR", "REFR\\OcclusionPlaneRotationQ3", "XOCP", 28, f32, true, 36, 0}, {"REFR", "REFR\\OcclusionPlaneRotationQ4", "XOCP", 32, f32, true, 36, 0},
    {"REFR", "REFR\\RadioFrequency", "XRDO", 0, f32, true, 16, 0}, {"REFR", "REFR\\RadioMinWeakDistance", "XRDO", 4, f32, true, 16, 0},
    {"REFR", "REFR\\RadioMaxWeakDistance", "XRDO", 8, f32, true, 16, 0}, {"REFR", "REFR\\RadioFlags", "XRDO", 12, u32, true, 16, 0},
    {"REFR", "REFR\\BoundHalfExtentX", "XMBO", 0, f32, true, 12, 0}, {"REFR", "REFR\\BoundHalfExtentY", "XMBO", 4, f32, true, 12, 0},
    {"REFR", "REFR\\BoundHalfExtentZ", "XMBO", 8, f32, true, 12, 0}, {"REFR", "REFR\\PrimitiveBoundsX", "XPRM", 0, f32, true, 32, 0},
    {"REFR", "REFR\\PrimitiveBoundsY", "XPRM", 4, f32, true, 32, 0}, {"REFR", "REFR\\PrimitiveBoundsZ", "XPRM", 8, f32, true, 32, 0},
    {"REFR", "REFR\\PrimitiveColorR", "XPRM", 12, f32, true, 32, 0}, {"REFR", "REFR\\PrimitiveColorG", "XPRM", 16, f32, true, 32, 0},
    {"REFR", "REFR\\PrimitiveColorB", "XPRM", 20, f32, true, 32, 0}, {"REFR", "REFR\\PrimitiveColorA", "XPRM", 24, f32, true, 32, 0},
    {"REFR", "REFR\\PrimitiveType", "XPRM", 28, u32, true, 32, 0}, {"REFR", "REFR\\RoomPortalWidth", "XPTL", 0, f32, true, 36, 0},
    {"REFR", "REFR\\RoomPortalHeight", "XPTL", 4, f32, true, 36, 0}, {"REFR", "REFR\\RoomPortalPositionX", "XPTL", 8, f32, true, 36, 0},
    {"REFR", "REFR\\RoomPortalPositionY", "XPTL", 12, f32, true, 36, 0}, {"REFR", "REFR\\RoomPortalPositionZ", "XPTL", 16, f32, true, 36, 0},
    {"REFR", "REFR\\RoomPortalRotationQ1", "XPTL", 20, f32, true, 36, 0}, {"REFR", "REFR\\RoomPortalRotationQ2", "XPTL", 24, f32, true, 36, 0},
    {"REFR", "REFR\\RoomPortalRotationQ3", "XPTL", 28, f32, true, 36, 0}, {"REFR", "REFR\\RoomPortalRotationQ4", "XPTL", 32, f32, true, 36, 0},
    {"REFR", "REFR\\LinkedRoomCount", "XRMR", 0, u8, true, 4, 0}, {"REFR", "REFR\\LinkedRoomFlags", "XRMR", 1, u8, true, 4, 0},
    {"REFR", "REFR\\EnableParentFlags", "XESP", 4, u8, true, 8, 0}, {"REFR", "REFR\\NavmeshDoorTriangle", "XNDP", 4, i16, true, 8, 0}, };
constexpr LinkRow k_link_rows[] = {
    {"REFR", "REFR\\EncounterZone", "XEZN", 0, 4, "ECZN"}, {"REFR", "REFR\\Layer", "XLYR", 0, 4, "LAYR"}, {"REFR", "REFR\\MaterialSwap", "XMSP", 0, 4, "MSWP"},
    {"REFR", "REFR\\ReferenceGroup", "XRFG", 0, 4, "RFGP"}, {"REFR", "REFR\\LeveledItemBase", "XLIB", 0, 4, "LVLI"},
    {"REFR", "REFR\\TeleportLocationName", "XTNM", 0, 4, "MESG"}, {"REFR", "REFR\\Emittance", "XEMI", 0, 4, "LIGH"},
    {"REFR", "REFR\\AcousticRestriction", "XASP", 0, 4, "REFR"}, {"REFR", "REFR\\MultiboundReference", "XMBR", 0, 4, "REFR"},
    {"REFR", "REFR\\SpawnContainer", "XSPC", 0, 4, "REFR"}, {"REFR", "REFR\\LockKey", "XLOC", 4, 16, "KEYM", true},
    {"REFR", "REFR\\PersistLocation", "XLCN", 0, 4, "LCTN"}, {"REFR", "REFR\\LocationReference", "XLRL", 0, 4, "LCRT", true},
    {"PGRE", "PGRE\\EncounterZone", "XEZN", 0, 4, "ECZN"}, {"PGRE", "PGRE\\Emittance", "XEMI", 0, 4, "REGN"},
    {"REFR", "REFR\\LinkedKeyword", "XLKR", 0, 4, "KYWD", true, true}, {"REFR", "REFR\\LinkedReference", "XLKR", 4, 8, "REFR", true, true},
    {"REFR", "REFR\\ActivateParentRef", "XAPR", 0, 8, "ACHR", true, true}, {"REFR", "REFR\\SplineConnection", "XPLK", 0, 8, "REFR", false, true},
    {"REFR", "REFR\\PortalOrigin", "XPOD", 0, 0, "REFR", true, false, 8}, {"REFR", "REFR\\PortalDestination", "XPOD", 4, 0, "REFR", true, false, 8},
    {"REFR", "REFR\\PowerGridNode1", "XWPN", 0, 12, "ACHR", true, true}, {"REFR", "REFR\\PowerGridNode2", "XWPN", 4, 12, "REFR", true, true},
    {"REFR", "REFR\\PowerGridLine", "XWPN", 8, 12, "REFR", true, true}, {"REFR", "REFR\\TeleportDoor", "XTEL", 0, 36, "REFR"},
    {"REFR", "REFR\\TeleportTransitionInterior", "XTEL", 32, 36, "CELL", true}, {"REFR", "REFR\\EnableParent", "XESP", 0, 8, "REFR", true},
    {"REFR", "REFR\\AttachRef", "XATR", 0, 4, "REFR"}, {"REFR", "REFR\\NavmeshDoorLink", "XNDP", 0, 8, "NAVM"}, };
constexpr std::uint32_t raw_id(std::uint32_t local_id) { return 0x02000000u | local_id; }
Bytes i32_bytes(std::int32_t value) {
  ByteWriter out;
  out.i32(value);
  return out.bytes;
}
Bytes floats(std::initializer_list<float> values) {
  ByteWriter out;
  for (const auto value : values) out.f32(value);
  return out.bytes;
}
Bytes ragdoll_bytes(std::initializer_list<std::uint8_t> bones) {
  ByteWriter out;
  for (const auto bone : bones) {
    out.u8(bone);
    out.u8(0);
    out.u8(0);
    out.u8(0);
    for (const auto value : {1.0f, 2.0f, 3.0f, 4.0f, 5.0f, 6.0f}) out.f32(value);
  }
  return out.bytes;
}
Bytes lock_bytes(std::uint8_t level, std::uint32_t key, std::uint8_t flags) {
  ByteWriter out;
  out.u8(level);
  out.u8(0);
  out.u8(0);
  out.u8(0);
  out.u32(key);
  out.u8(flags);
  out.u8(0);
  out.u8(0);
  out.u8(0);
  out.u32(0);
  return out.bytes;
}
Bytes u32s(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}
Bytes activate_parent_bytes() {
  ByteWriter out;
  out.u32(0x00000A93u);
  out.f32(1.25f);
  return out.bytes;
}
Bytes spline_bytes() {
  ByteWriter out;
  for (const float value : {0.5f, 0.25f, 1.0f, 2.0f, 3.0f}) out.f32(value);
  out.u8(0x01);
  return out.bytes;
}
void write_header(ByteWriter& out) {
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 2, 0x900, 1.0f, 0);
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
  write_header(out);
  write_record(out, "REFR", 0x0C10, {{"XRDS", floats({4.5f})}, {"XCNT", i32_bytes(-3)}, {"XAMC", u32_bytes(7)}, {"XTRI", u32_bytes(12)},
                {"XHTW", floats({7.5f})}, {"XFVC", floats({0.25f})}, {"XALP", Bytes{std::byte{0x80}, std::byte{0x20}}},
                {"XLOC", lock_bytes(50, 0x00000A30, 0x04)}, {"XEZN", u32_bytes(0x00000A10)}, {"XEMI", u32_bytes(0x00000B20)}, {"FNAM", Bytes{std::byte{0x0B}}},
                {"TNAM", Bytes{std::byte{13}, std::byte{0}}}, {"XLCN", u32_bytes(0x00000A70)}, {"XLRL", u32_bytes(0x00000A80)}, {"XPRD", floats({2.5f})},
                {"INAM", u32_bytes(0x00000A90)}, {"XPRD", floats({9.0f})}, {"INAM", u32_bytes(0x00000A91)}, {"XLCM", i32_bytes(2)},
                {"XLTW", u32_bytes(0x00000AA0)}, {"XRGD", ragdoll_bytes({3, 7})}, {"XLKR", u32_bytes(0x00000A90u)}, {"XLKR", u32s({0x00000A91u, 0x00000A92u})},
                {"XAPD", Bytes{std::byte{0x01}}}, {"XAPR", activate_parent_bytes()}, {"XPLK", u32s({0x00000A94u, 0})}, {"XLRT", u32_bytes(0x00000A95u)},
                {"XCVL", floats({1.0f, 2.0f, 3.0f})}, {"XCVR", floats({4.0f, 5.0f, 6.0f})}, {"XWPG", u32_bytes(1)},
                {"XWPN", u32s({0x00000A96u, 0x00000A97u, 0x00000A98u})}, {"XWPG", u32_bytes(2)}, {"XWPN", u32s({0x00000AC1u, 0x00000AC2u, 0x00000AC3u})},
                {"XWPN", u32s({0x00000AC4u, 0x00000AC5u, 0x00000AC6u})}, {"XPOD", u32s({0x00000A99u, 0x00000A9Au})}, {"XBSD", spline_bytes()},
                {"XPDD", floats({2.0f, 3.0f})}, {"XLIG", floats({90.0f, 1.0f, 2048.0f, 0.5f, 10.0f, 0.75f})}});
  write_record(out, "REFR", 0x0C11, {{"XLIG", floats({90.0f, 1.0f, 2048.0f, 0.5f})}});
  write_record(out, "REFR", 0x0C12, {{"XPOD", u32s({0x00000A99u, 0x00000A9Au, 0x00000AA1u, 0x00000AA2u})}, {"XPLK", u32_bytes(0x00000AA4u)}});
  write_record(out, "PGRE", 0x0C20, {{"XAMC", u32_bytes(30)}, {"XHTW", floats({3.5f})}, {"XEZN", u32_bytes(0x00000A10)}});
  return out.bytes;
}
Bytes sub_bytes(const fo4::Plugin& plugin, std::string_view key, std::string_view subrecord) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return {};
  }
  for (const auto& sub : record->subrecords) { if (sub.signature.to_string() == subrecord) return sub.data; }
  ADD_FAILURE() << subrecord;
  return {};
}
Bytes sub_bytes_at(const fo4::Plugin& plugin, std::string_view key, std::string_view subrecord, std::size_t wanted) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return {};
  }
  std::size_t seen = 0;
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() != subrecord) continue;
    if (seen++ == wanted) return sub.data;
  }
  ADD_FAILURE() << subrecord << " #" << wanted;
  return {};
}
Bytes scalar_bytes(const fo4::Plugin& plugin, std::string_view record, std::string_view key, std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string(record), path);
  if (!field.has_value()) {
    ADD_FAILURE() << path;
    return {};
  }
  const auto data = sub_bytes(plugin, key, field->scalar.subrecord.to_string());
  const auto bytes = fo4::schema::scalar_field_bytes(data, field->scalar);
  return Bytes(bytes.begin(), bytes.end());
}
std::uint32_t link_raw(const fo4::Plugin& plugin, std::string_view record, std::string_view key, std::string_view path) {
  const auto field = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string(record), path);
  if (!field.has_value()) {
    ADD_FAILURE() << path;
    return 0;
  }
  const auto data = sub_bytes(plugin, key, field->subrecord.to_string());
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4 && field->offset + i < data.size(); ++i) {
    value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[field->offset + i])) << (8 * i);
  }
  return value;
}
}  // namespace
TEST(REFRExtraRows, ScalarRowsHaveXEditOffsetsStorageAndGates) {
  for (const auto& row : k_scalar_rows) {
    SCOPED_TRACE(row.path);
    const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string(row.record), row.path);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->scalar.subrecord, fo4::Signature::from_string(row.subrecord));
    EXPECT_EQ(field->scalar.embedded, row.embedded);
    EXPECT_EQ(field->scalar.offset, row.offset);
    EXPECT_EQ(field->scalar.storage, row.storage);
    EXPECT_EQ(field->scalar.payload_size, row.payload_size);
    EXPECT_EQ(field->scalar.minimum_payload_size, row.minimum_payload_size);
    EXPECT_EQ(field->scalar.address.repeated, row.repeated);
  }
}
TEST(REFRExtraRows, LinkedRoomCountIsTheFirstByte) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("REFR"), "REFR\\LinkedRoomCount");
  ASSERT_TRUE(field.has_value());
  const Bytes xrmr{std::byte{3}, std::byte{0x40}, std::byte{0}, std::byte{0}};
  const auto bytes = fo4::schema::scalar_field_bytes(xrmr, field->scalar);
  ASSERT_EQ(bytes.size(), 1u);
  EXPECT_EQ(bytes[0], std::byte{3});
}
TEST(REFRExtraRows, LinkedRoomCountChangesOnlyWithTheLinkedRoomEntries) {
  ByteWriter out;
  write_header(out);
  write_record(out, "REFR", 0x0C30, {{"NAME", u32_bytes(0x00000A10)}, {"XRMR", Bytes{std::byte{1}, std::byte{0x40}, std::byte{0}, std::byte{0}}},
                {"XLRM", u32_bytes(0x00000A50)}});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000C30:Patch.esp");
  const auto refr = fo4::Signature::from_string("REFR");
  const auto count = fo4::schema::scalar_field_descriptor(refr, "REFR\\LinkedRoomCount");
  const auto flags = fo4::schema::scalar_field_descriptor(refr, "REFR\\LinkedRoomFlags");
  ASSERT_TRUE(count.has_value());
  ASSERT_TRUE(flags.has_value());
  EXPECT_THROW(static_cast<void>(fo4::set_record_scalar(plugin, key, *count, "3")), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *flags, "128"), fo4::ScalarMutationStatus::updated);
  EXPECT_TRUE(fo4::forms::add_placed_reference_linked_room( plugin, key, fo4::FormKey::parse("000A51:Objects.esp")));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(sub_bytes(reread, "000C30:Patch.esp", "XRMR"), (Bytes{std::byte{2}, std::byte{0x80}, std::byte{0}, std::byte{0}}));
  EXPECT_EQ(sub_bytes_at(reread, "000C30:Patch.esp", "XLRM", 1).size(), 4u);
}
TEST(REFRExtraRows, LinkRowsNameTheirSubrecordsOffsetsAndTargets) {
  for (const auto& row : k_link_rows) {
    SCOPED_TRACE(row.path);
    const auto field = fo4::schema::formlink_field_descriptor( fo4::Signature::from_string(row.record), row.path);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->subrecord, fo4::Signature::from_string(row.subrecord));
    EXPECT_EQ(field->offset, row.offset);
    EXPECT_EQ(field->nullable, row.nullable);
    EXPECT_EQ(field->payload_sizes[0], row.payload_size);
    EXPECT_EQ(field->address.repeated, row.repeated);
    EXPECT_EQ(field->address.stride, row.stride);
    EXPECT_TRUE(fo4::schema::formlink_field_target_allowed( *field, fo4::Signature::from_string(row.target)));
  }
  const auto key = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("REFR"), "REFR\\LockKey");
  ASSERT_TRUE(key.has_value());
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed( *key, fo4::Signature::from_string("KEYM")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed( *key, fo4::Signature::from_string("STAT")));
  const auto portal = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("REFR"), "REFR\\PortalOrigin");
  ASSERT_TRUE(portal.has_value());
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed( *portal, fo4::Signature::from_string("ACHR")));
}
TEST(REFRExtraRows, ReadsScalarsAndLinksFromThePlugin) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = "000C10:Patch.esp";
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\Radius"), floats({4.5f}));
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\ItemCount"), i32_bytes(-3));
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\AmmoCount"), u32_bytes(7));
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\CollisionLayer"), u32_bytes(12));
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\AlphaBase"), Bytes{std::byte{0x20}});
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\LockLevel"), Bytes{std::byte{50}});
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\LockFlags"), Bytes{std::byte{0x04}});
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\LightEndDistanceCap"), floats({2048.0f}));
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\LightNearClip"), floats({10.0f}));
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\LightVolumetricIntensity"), floats({0.75f}));
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\MapFlags"), Bytes{std::byte{0x0B}});
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\MapMarkerType"), Bytes{std::byte{13}});
  EXPECT_EQ(link_raw(plugin, "REFR", key, "REFR\\LockKey"), 0x00000A30u);
  EXPECT_EQ(link_raw(plugin, "REFR", key, "REFR\\EncounterZone"), 0x00000A10u);
  EXPECT_EQ(link_raw(plugin, "REFR", key, "REFR\\PersistLocation"), 0x00000A70u);
  EXPECT_EQ(link_raw(plugin, "REFR", key, "REFR\\LocationReference"), 0x00000A80u);
  const auto short_key = "000C11:Patch.esp";
  EXPECT_EQ(scalar_bytes(plugin, "REFR", short_key, "REFR\\LightFov"), floats({90.0f}));
  EXPECT_TRUE(scalar_bytes(plugin, "REFR", short_key, "REFR\\LightNearClip").empty());
  EXPECT_EQ(scalar_bytes(plugin, "PGRE", "000C20:Patch.esp", "PGRE\\AmmoCount"), u32_bytes(30));
  EXPECT_EQ(scalar_bytes(plugin, "PGRE", "000C20:Patch.esp", "PGRE\\HeadTrackingWeight"), floats({3.5f}));
  EXPECT_EQ(link_raw(plugin, "PGRE", "000C20:Patch.esp", "PGRE\\EncounterZone"), 0x00000A10u);
}
TEST(REFRExtraRows, RepeatedPatrolRowsAddressEachOccurrence) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = fo4::FormKey::parse("000C10:Patch.esp");
  const auto refr = fo4::Signature::from_string("REFR");
  const auto time = fo4::schema::scalar_field_descriptor(refr, "REFR\\PatrolIdleTime");
  const auto idle = fo4::schema::formlink_field_descriptor(refr, "REFR\\PatrolIdle");
  ASSERT_TRUE(time.has_value());
  ASSERT_TRUE(idle.has_value());
  EXPECT_EQ(time->scalar.subrecord, fo4::Signature::from_string("XPRD"));
  EXPECT_TRUE(time->scalar.address.repeated);
  EXPECT_TRUE(idle->address.repeated);
  EXPECT_TRUE(idle->nullable);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed( *idle, fo4::Signature::from_string("IDLE")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed( *idle, fo4::Signature::from_string("DIAL")));
  ASSERT_EQ(fo4::record_field_count(plugin, key, *time), 2u);
  ASSERT_EQ(fo4::record_field_count(plugin, key, *idle), 2u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *time, 1, "9.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *time, 2, "9.5"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *idle, 1, fo4::FormKey::parse("000A50:Objects.esp")), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto patrol_key = "000C10:Patch.esp";
  EXPECT_EQ(sub_bytes_at(reread, patrol_key, "XPRD", 0), floats({2.5f}));
  EXPECT_EQ(sub_bytes_at(reread, patrol_key, "XPRD", 1), floats({9.5f}));
  EXPECT_EQ(sub_bytes_at(reread, patrol_key, "INAM", 0), u32_bytes(0x00000A90));
  EXPECT_EQ(sub_bytes_at(reread, patrol_key, "INAM", 1), u32_bytes(0x01000A50));
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *idle, 1, fo4::FormKey{}), fo4::FormLinkFieldMutationStatus::updated);
  const auto cleared = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(sub_bytes_at(cleared, patrol_key, "INAM", 1), u32_bytes(0));
}
TEST(REFRExtraRows, PatrolGroupDescriptorCoversThePatrolStructAndFindsEachPatrol) {
  const auto refr = fo4::Signature::from_string("REFR");
  const auto group = fo4::schema::subrecord_group_descriptor(refr, "REFR\\Patrol");
  ASSERT_TRUE(group.has_value());
  ASSERT_EQ(group->members.size(), 4u);
  EXPECT_EQ(group->members[0].subrecord, fo4::Signature::from_string("XPRD"));
  EXPECT_TRUE(group->members[0].required);
  EXPECT_EQ(group->members[1].subrecord, fo4::Signature::from_string("XPPA"));
  EXPECT_EQ(group->members[1].payload_size, 0u);
  EXPECT_FALSE(group->members[1].required);
  EXPECT_EQ(group->members[2].subrecord, fo4::Signature::from_string("INAM"));
  EXPECT_EQ(group->members[3].subrecord, fo4::Signature::from_string("PDTO"));
  EXPECT_TRUE(group->members[3].repeatable);
  EXPECT_EQ(group->members[3].payload_size, 8u);
  for (const auto* successor : {"XACT", "XHTW", "DATA"}) {
    EXPECT_NE(std::find(group->successors.begin(), group->successors.end(), fo4::Signature::from_string(successor)), group->successors.end()) << successor;
  }
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto spans = fo4::subrecord_group_spans(plugin, fo4::FormKey::parse("000C10:Patch.esp"), *group);
  ASSERT_TRUE(spans.has_value());
  ASSERT_EQ(spans->size(), 2u);
  EXPECT_EQ(spans->at(0).end - spans->at(0).first, 2u);
  EXPECT_EQ(spans->at(1).end - spans->at(1).first, 2u);
}
TEST(REFRExtraRows, LevelModifierAndLitWaterRowsReadAndWrite) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = fo4::FormKey::parse("000C10:Patch.esp");
  const auto refr = fo4::Signature::from_string("REFR");
  const auto modifier = fo4::schema::scalar_field_descriptor(refr, "REFR\\LevelModifier");
  const auto lit_water = fo4::schema::formlink_field_descriptor(refr, "REFR\\LitWater");
  ASSERT_TRUE(modifier.has_value());
  ASSERT_TRUE(lit_water.has_value());
  EXPECT_EQ(modifier->scalar.subrecord, fo4::Signature::from_string("XLCM"));
  EXPECT_EQ(modifier->scalar.storage, fo4::schema::ScalarStorage::i32);
  EXPECT_EQ(fo4::schema::scalar_value_name(modifier->scalar, 1), "Medium");
  EXPECT_FALSE(fo4::schema::scalar_value_name(modifier->scalar, 5).has_value());
  EXPECT_TRUE(lit_water->address.repeated);
  EXPECT_EQ(link_raw(plugin, "REFR", "000C10:Patch.esp", "REFR\\LitWater"), 0x00000AA0u);
  EXPECT_EQ(scalar_bytes(plugin, "REFR", "000C10:Patch.esp", "REFR\\LevelModifier"), i32_bytes(2));
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *modifier, 0, "3"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *lit_water, 0, fo4::FormKey::parse("000A60:Objects.esp")), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_THROW(static_cast<void>(fo4::set_record_formlink_field(plugin, key, *lit_water, 0, fo4::FormKey{})), fo4::schema::FormLinkFieldError);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(sub_bytes(reread, "000C10:Patch.esp", "XLCM"), i32_bytes(3));
  EXPECT_EQ(sub_bytes(reread, "000C10:Patch.esp", "XLTW"), u32_bytes(0x01000A60));
}
TEST(REFRExtraRows, StridedRagdollRowsAddressEachBone) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = fo4::FormKey::parse("000C10:Patch.esp");
  const auto refr = fo4::Signature::from_string("REFR");
  const auto bone = fo4::schema::scalar_field_descriptor(refr, "REFR\\RagdollBoneId");
  const auto rotation_z = fo4::schema::scalar_field_descriptor(refr, "REFR\\RagdollRotationZ");
  ASSERT_TRUE(bone.has_value());
  ASSERT_TRUE(rotation_z.has_value());
  EXPECT_EQ(bone->scalar.subrecord, fo4::Signature::from_string("XRGD"));
  EXPECT_TRUE(bone->scalar.embedded);
  EXPECT_EQ(bone->scalar.address.stride, 28u);
  EXPECT_EQ(rotation_z->scalar.offset, 24u);
  ASSERT_EQ(fo4::record_field_count(plugin, key, *bone), 2u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *bone, 1, "9"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *rotation_z, 1, "-2.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_THROW(static_cast<void>(fo4::set_record_scalar(plugin, key, *bone, 0, "256")), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *bone, 2, "9"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto payload = sub_bytes(reread, "000C10:Patch.esp", "XRGD");
  ASSERT_EQ(payload.size(), 56u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(payload[0]), 3u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(payload[28]), 9u);
  float position = 0.0F;
  std::memcpy(&position, payload.data() + 4, sizeof(position));
  EXPECT_EQ(position, 1.0f);
  float rotation = 0.0F;
  std::memcpy(&rotation, payload.data() + 28 + 24, sizeof(rotation));
  EXPECT_EQ(rotation, -2.5f);
}
TEST(REFRExtraRows, WritesScalarsAndLinksThenRereads) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = fo4::FormKey::parse("000C10:Patch.esp");
  const auto lock_key = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("REFR"), "REFR\\LockKey");
  const auto zone = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("REFR"), "REFR\\EncounterZone");
  const auto radius = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("REFR"), "REFR\\Radius");
  const auto lock_level = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("REFR"), "REFR\\LockLevel");
  const auto alpha = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("REFR"), "REFR\\AlphaCutoff");
  ASSERT_TRUE(lock_key.has_value());
  ASSERT_TRUE(zone.has_value());
  ASSERT_TRUE(radius.has_value());
  ASSERT_TRUE(lock_level.has_value());
  ASSERT_TRUE(alpha.has_value());
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *radius, "2048"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *lock_level, "75"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *alpha, "64"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *lock_key, fo4::FormKey::parse("000A20:Objects.esp")), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *zone, fo4::FormKey::parse("000A40:Objects.esp")), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(sub_bytes(reread, "000C10:Patch.esp", "XRDS"), floats({2048.0f}));
  EXPECT_EQ(sub_bytes(reread, "000C10:Patch.esp", "XALP"), (Bytes{std::byte{0x40}, std::byte{0x20}}));
  EXPECT_EQ(sub_bytes(reread, "000C10:Patch.esp", "XLOC"), lock_bytes(75, 0x01000A20, 0x04));
  EXPECT_EQ(sub_bytes(reread, "000C10:Patch.esp", "XEZN"), u32_bytes(0x01000A40));
  EXPECT_EQ(sub_bytes(reread, "000C10:Patch.esp", "XCNT"), i32_bytes(-3));
}
TEST(REFRExtraRows, LinkedActivateParentPortalPowerGridSplineAndWaterRowsReadFromThePlugin) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = "000C10:Patch.esp";
  EXPECT_EQ(link_raw(plugin, "REFR", key, "REFR\\LinkedKeyword"), 0x00000A90u);
  const auto pair = sub_bytes_at(plugin, key, "XLKR", 1);
  ASSERT_EQ(pair.size(), 8u);
  EXPECT_EQ(Bytes(pair.begin() + 4, pair.end()), u32_bytes(0x00000A92u));
  EXPECT_EQ(link_raw(plugin, "REFR", key, "REFR\\ActivateParentRef"), 0x00000A93u);
  EXPECT_EQ(link_raw(plugin, "REFR", key, "REFR\\SplineConnection"), 0x00000A94u);
  EXPECT_EQ(link_raw(plugin, "REFR", key, "REFR\\PortalOrigin"), 0x00000A99u);
  EXPECT_EQ(link_raw(plugin, "REFR", key, "REFR\\PortalDestination"), 0x00000A9Au);
  EXPECT_EQ(link_raw(plugin, "REFR", key, "REFR\\PowerGridNode1"), 0x00000A96u);
  EXPECT_EQ(link_raw(plugin, "REFR", key, "REFR\\PowerGridNode2"), 0x00000A97u);
  EXPECT_EQ(link_raw(plugin, "REFR", key, "REFR\\PowerGridLine"), 0x00000A98u);
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\ActivateParentOnly"), Bytes{std::byte{0x01}});
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\ActivateParentDelay"), floats({1.25f}));
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\PowerGridCount"), u32_bytes(1));
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\WaterCurrentLinearVelocityY"), floats({2.0f}));
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\WaterCurrentRotationalVelocityZ"), floats({6.0f}));
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\SplineSlack"), floats({0.5f}));
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\SplineHalfExtentY"), floats({2.0f}));
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\SplineWindDetachedEnd"), Bytes{std::byte{0x01}});
  EXPECT_EQ(scalar_bytes(plugin, "REFR", key, "REFR\\DecalHeightScale"), floats({3.0f}));
  const auto ref_types = fo4::schema::formlink_list_descriptor(fo4::Signature::from_string("REFR"), "REFR\\LocationRefTypes");
  ASSERT_TRUE(ref_types.has_value());
  EXPECT_EQ(ref_types->subrecord, fo4::Signature::from_string("XLRT"));
  EXPECT_EQ(ref_types->storage, fo4::schema::FormLinkListStorage::packed_array);
  EXPECT_TRUE(ref_types->nullable);
  EXPECT_FALSE(ref_types->can_insert);
  const auto values = fo4::schema::record_formlink_list_values( plugin, fo4::FormKey::parse(key), *ref_types);
  ASSERT_TRUE(values.has_value());
  ASSERT_EQ(values->size(), 1u);
  EXPECT_EQ((*values)[0], fo4::FormKey::parse("00000A95:Fallout4.esm"));
}
TEST(REFRExtraRows, WritesTheNewRowsInPlaceAndRefusesALinkedReferenceBesideAShortXlkr) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = fo4::FormKey::parse("000C10:Patch.esp");
  const auto refr = fo4::Signature::from_string("REFR");
  const auto activate_only = fo4::schema::scalar_field_descriptor(refr, "REFR\\ActivateParentOnly");
  const auto delay = fo4::schema::scalar_field_descriptor(refr, "REFR\\ActivateParentDelay");
  const auto slack = fo4::schema::scalar_field_descriptor(refr, "REFR\\SplineSlack");
  const auto decal = fo4::schema::scalar_field_descriptor(refr, "REFR\\DecalHeightScale");
  const auto count = fo4::schema::scalar_field_descriptor(refr, "REFR\\PowerGridCount");
  const auto keyword = fo4::schema::formlink_field_descriptor(refr, "REFR\\LinkedKeyword");
  const auto reference = fo4::schema::formlink_field_descriptor(refr, "REFR\\LinkedReference");
  ASSERT_TRUE(activate_only.has_value());
  ASSERT_TRUE(delay.has_value());
  ASSERT_TRUE(slack.has_value());
  ASSERT_TRUE(decal.has_value());
  ASSERT_TRUE(count.has_value());
  ASSERT_TRUE(keyword.has_value());
  ASSERT_TRUE(reference.has_value());
  EXPECT_EQ(keyword->payload_sizes[0], 4u);
  EXPECT_EQ(keyword->payload_sizes[1], 8u);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, key, *reference, fo4::FormKey::parse("00000A9B:Fallout4.esm")), fo4::schema::FormLinkFieldError);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *keyword, fo4::FormKey::parse("00000A9B:Fallout4.esm")), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *activate_only, "0"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *delay, "2.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *slack, "1.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *decal, "4.0"), fo4::ScalarMutationStatus::updated);
  EXPECT_FALSE(fo4::schema::is_derived_scalar_row(refr, fo4::Signature::from_string("XWPG")));
  ASSERT_EQ(fo4::record_field_count(plugin, key, *count), 2u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *count, 1, "5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *count, 2, "5"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto linked_keyword = sub_bytes_at(reread, "000C10:Patch.esp", "XLKR", 0);
  ASSERT_EQ(linked_keyword.size(), 4u);
  EXPECT_EQ(Bytes(linked_keyword.begin(), linked_keyword.end()), u32_bytes(0x00000A9Bu));
  const auto linked_pair = sub_bytes_at(reread, "000C10:Patch.esp", "XLKR", 1);
  ASSERT_EQ(linked_pair.size(), 8u);
  EXPECT_EQ(Bytes(linked_pair.begin() + 4, linked_pair.end()), u32_bytes(0x00000A92u));
  const auto activate_parent_only = sub_bytes(reread, "000C10:Patch.esp", "XAPD");
  ASSERT_EQ(activate_parent_only.size(), 1u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(activate_parent_only[0]), 0x00);
  const auto activate_parent = sub_bytes(reread, "000C10:Patch.esp", "XAPR");
  ASSERT_EQ(activate_parent.size(), 8u);
  EXPECT_EQ(Bytes(activate_parent.begin(), activate_parent.begin() + 4), u32_bytes(0x00000A93u));
  EXPECT_EQ(Bytes(activate_parent.begin() + 4, activate_parent.end()), floats({2.5f}));
  const auto spline = sub_bytes(reread, "000C10:Patch.esp", "XBSD");
  ASSERT_EQ(spline.size(), 21u);
  EXPECT_EQ(Bytes(spline.begin(), spline.begin() + 4), floats({1.5f}));
  EXPECT_EQ(Bytes(spline.begin() + 4, spline.begin() + 20), floats({0.25f, 1.0f, 2.0f, 3.0f}));
  EXPECT_EQ(std::to_integer<std::uint8_t>(spline[20]), 0x01);
  EXPECT_EQ(sub_bytes(reread, "000C10:Patch.esp", "XPDD"), floats({2.0f, 4.0f}));
  EXPECT_EQ(sub_bytes_at(reread, "000C10:Patch.esp", "XWPG", 0), u32_bytes(1));
  EXPECT_EQ(sub_bytes_at(reread, "000C10:Patch.esp", "XWPG", 1), u32_bytes(5));
  EXPECT_EQ(sub_bytes(reread, "000C10:Patch.esp", "XCVL"), floats({1.0f, 2.0f, 3.0f}));
  EXPECT_EQ(sub_bytes(reread, "000C10:Patch.esp", "XWPN"), u32s({0x00000A96u, 0x00000A97u, 0x00000A98u}));
  EXPECT_EQ(sub_bytes_at(reread, "000C10:Patch.esp", "XWPN", 1), u32s({0x00000AC1u, 0x00000AC2u, 0x00000AC3u}));
  EXPECT_EQ(sub_bytes_at(reread, "000C10:Patch.esp", "XWPN", 2), u32s({0x00000AC4u, 0x00000AC5u, 0x00000AC6u}));
  EXPECT_EQ(sub_bytes(reread, "000C10:Patch.esp", "XPOD"), u32s({0x00000A99u, 0x00000A9Au}));
  EXPECT_EQ(link_raw(reread, "REFR", "000C10:Patch.esp", "REFR\\LinkedKeyword"), 0x00000A9Bu);
}
TEST(REFRExtraRows, SecondPowerGridRowPassesAuthoringPreflightAndRoundTrips) {
  // Invariant: a REFR carries several XWPG power-grid groups (Fallout4.esm 00066EB6 has two), so the authoring cardinality must not cap XWPG at one.
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = fo4::FormKey::parse("000C11:Patch.esp");
  const auto xwpg = fo4::Signature::from_string("XWPG");
  EXPECT_EQ(fo4::set_record_subrecord_bytes(plugin, key, xwpg, 0, u32_bytes(1)), fo4::SubrecordBytesStatus::appended);
  EXPECT_EQ(fo4::set_record_subrecord_bytes(plugin, key, xwpg, 1, u32_bytes(3)), fo4::SubrecordBytesStatus::appended);
  for (const auto& issue : fo4::schema::preflight_authoring_record(plugin, key)) {
    EXPECT_FALSE(issue.code == "subrecord_cardinality_invalid" && issue.path == "REFR\\XWPG") << issue.message;
  }
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(sub_bytes_at(reread, "000C11:Patch.esp", "XWPG", 0), u32_bytes(1));
  EXPECT_EQ(sub_bytes_at(reread, "000C11:Patch.esp", "XWPG", 1), u32_bytes(3));
}
TEST(REFRExtraRows, PackedPortalPairsAddressEachElement) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = fo4::FormKey::parse("000C12:Patch.esp");
  const auto refr = fo4::Signature::from_string("REFR");
  const auto origin = fo4::schema::formlink_field_descriptor(refr, "REFR\\PortalOrigin");
  const auto destination = fo4::schema::formlink_field_descriptor(refr, "REFR\\PortalDestination");
  ASSERT_TRUE(origin.has_value());
  ASSERT_TRUE(destination.has_value());
  EXPECT_FALSE(origin->address.repeated);
  EXPECT_EQ(origin->address.stride, 8u);
  EXPECT_EQ(fo4::record_field_count(plugin, key, *origin), 2u);
  EXPECT_EQ(fo4::record_field_count(plugin, key, *destination), 2u);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *origin, 1, fo4::FormKey::parse("000AA3:Objects.esp")), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(sub_bytes(reread, "000C12:Patch.esp", "XPOD"), u32s({0x00000A99u, 0x00000A9Au, 0x01000AA3u, 0x00000AA2u}));
  EXPECT_EQ(link_raw(reread, "REFR", "000C12:Patch.esp", "REFR\\PortalOrigin"), 0x00000A99u);
  EXPECT_EQ(link_raw(reread, "REFR", "000C12:Patch.esp", "REFR\\PortalDestination"), 0x00000A9Au);
}
TEST(REFRExtraRows, ShortSplineConnectionPayloadReadsAndWrites) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = fo4::FormKey::parse("000C12:Patch.esp");
  const auto spline = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("REFR"), "REFR\\SplineConnection");
  ASSERT_TRUE(spline.has_value());
  EXPECT_EQ(spline->payload_sizes[0], 8u);
  EXPECT_EQ(spline->payload_sizes[1], 4u);
  EXPECT_EQ(fo4::record_field_count(plugin, key, *spline), 1u);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *spline, 0, fo4::FormKey::parse("000AA5:Objects.esp")), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(sub_bytes(reread, "000C12:Patch.esp", "XPLK"), u32_bytes(0x01000AA5u));
}
}  // namespace sec_test_refr_extra_rows

namespace sec_test_furn_marker_params {
using fo4::test::esm::reparse; using fo4::test::esm::ByteWriter;
namespace {
using Bytes = std::vector<std::byte>;
constexpr auto k_snam = fo4::Signature::from_string("SNAM");
constexpr auto k_kywd = fo4::Signature::from_string("KYWD");
fo4::FormKey furn_key() { return fo4::FormKey::parse("000800:Patch.esp"); }
fo4::FormKey kywd_key() { return fo4::FormKey::parse("000900:Patch.esp"); }
fo4::schema::ScalarFieldDescriptor scalar(std::string_view path) { return fo4::schema::scalar_field_descriptor(path).value(); }
fo4::schema::FormLinkFieldDescriptor link(std::string_view path) { return fo4::schema::formlink_field_descriptor(path).value(); }
std::uint32_t read_u32(const Bytes& data, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) { value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset + i])) << (8 * i); }
  return value;
}
Bytes snam(std::size_t elements) {
  return Bytes(elements * 24, std::byte{0});
}
Bytes snam_legacy(std::size_t elements) {
  return Bytes(elements * 20, std::byte{0});
}
std::vector<std::byte> make_plugin(const Bytes& marker_params, std::uint16_t form_version = 131) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x911, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "FURN", 0);
  const auto record = fo4::test::begin_record(out, "FURN", 0, 0x000800, form_version);
  fo4::test::write_subrecord(out, "SNAM", marker_params);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  const auto keyword_group = fo4::test::begin_group(out, "KYWD", 0);
  const auto keyword = fo4::test::begin_record(out, "KYWD", 0, 0x000900, form_version);
  fo4::test::end_record(out, keyword);
  fo4::test::end_group(out, keyword_group);
  return out.bytes;
}
const Bytes* payload_of(const fo4::Plugin& plugin, fo4::Signature signature) {
  const auto* record = fo4::find_record(plugin, furn_key());
  if (record == nullptr) return nullptr;
  for (const auto& subrecord : record->subrecords) { if (subrecord.signature == signature) return &subrecord.data; }
  return nullptr;
}
std::string read_member(const fo4::Plugin& plugin, std::string_view path, std::size_t index) {
  const auto field = scalar(path);
  const auto* record = fo4::find_record(plugin, furn_key());
  if (record == nullptr) return "absent";
  const auto resolved = fo4::schema::resolve_field_slots( *record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
  if (index >= resolved.slots.size() || !resolved.slots[index].valid) return "absent";
  const auto slot = resolved.slots[index];
  return fo4::schema::decode_scalar( fo4::schema::scalar_slot_bytes(record->subrecords[slot.subrecord].data, slot, field.scalar), field.scalar);
}
}  // namespace
TEST(FurnMarkerParams, RowsDeclareStridedElements) {
  const auto offset_x = scalar("FURN\\MarkerOffsetX");
  EXPECT_EQ(offset_x.scalar.subrecord, k_snam);
  EXPECT_EQ(offset_x.scalar.offset, 0u);
  EXPECT_EQ(offset_x.scalar.address.stride, 24u);
  EXPECT_FALSE(offset_x.scalar.address.repeated);
  EXPECT_EQ(offset_x.scalar.min_form_version, 125u);
  EXPECT_EQ(offset_x.scalar.storage, fo4::schema::ScalarStorage::f32);
  EXPECT_EQ(scalar("FURN\\MarkerOffsetY").scalar.offset, 4u);
  EXPECT_EQ(scalar("FURN\\MarkerOffsetZ").scalar.offset, 8u);
  EXPECT_EQ(scalar("FURN\\MarkerRotationZ").scalar.offset, 12u);
  EXPECT_EQ(scalar("FURN\\MarkerRotationZ").scalar.address.stride, 24u);
  const auto entry_types = scalar("FURN\\MarkerEntryTypes");
  EXPECT_EQ(entry_types.scalar.offset, 20u);
  EXPECT_EQ(entry_types.scalar.storage, fo4::schema::ScalarStorage::u8);
  EXPECT_EQ(entry_types.scalar.presentation, fo4::schema::ScalarPresentation::flags);
  EXPECT_EQ(entry_types.scalar.address.stride, 24u);
  EXPECT_EQ(entry_types.scalar.min_form_version, 125u);
  const auto rear = fo4::schema::scalar_value_name(entry_types.scalar, 1 << 1);
  ASSERT_TRUE(rear.has_value());
  EXPECT_EQ(*rear, "Rear");
  EXPECT_FALSE(fo4::schema::scalar_value_name(entry_types.scalar, 1 << 8).has_value());
  const auto keyword = link("FURN\\MarkerKeyword");
  EXPECT_EQ(keyword.subrecord, k_snam);
  EXPECT_EQ(keyword.offset, 16u);
  EXPECT_EQ(keyword.address.stride, 24u);
  EXPECT_FALSE(keyword.address.repeated);
  EXPECT_TRUE(keyword.nullable);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(keyword, k_kywd));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(keyword, k_snam));
}
TEST(FurnMarkerParams, LegacyRowsDeclareATwentyByteStrideBelowFormVersion125) {
  constexpr std::string_view paths[] = {"FURN\\MarkerOffsetXBelow125", "FURN\\MarkerOffsetYBelow125", "FURN\\MarkerOffsetZBelow125",
                                       "FURN\\MarkerRotationZBelow125"};
  constexpr std::size_t offsets[] = {0, 4, 8, 12};
  for (std::size_t i = 0; i < 4; ++i) {
    SCOPED_TRACE(paths[i]);
    const auto field = scalar(paths[i]);
    EXPECT_EQ(field.scalar.subrecord, k_snam);
    EXPECT_EQ(field.scalar.offset, offsets[i]);
    EXPECT_EQ(field.scalar.address.stride, 20u);
    EXPECT_FALSE(field.scalar.address.repeated);
    EXPECT_EQ(field.scalar.min_form_version, 0u);
    EXPECT_EQ(field.scalar.max_form_version, 125u);
    EXPECT_EQ(field.scalar.storage, fo4::schema::ScalarStorage::f32);
  }
  const auto legacy_keyword = link("FURN\\MarkerKeywordBelow125");
  EXPECT_EQ(legacy_keyword.subrecord, k_snam);
  EXPECT_EQ(legacy_keyword.offset, 16u);
  EXPECT_EQ(legacy_keyword.address.stride, 20u);
  EXPECT_FALSE(legacy_keyword.address.repeated);
  EXPECT_TRUE(legacy_keyword.nullable);
  EXPECT_EQ(legacy_keyword.min_form_version, 0u);
  EXPECT_EQ(legacy_keyword.max_form_version, 125u);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(legacy_keyword, k_kywd));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(legacy_keyword, k_snam));
}
TEST(FurnMarkerParams, ElementsReadAndWriteAtTheirOwnOffsets) {
  auto plugin = fo4::read_plugin(make_plugin(snam(2)), "Patch.esp");
  EXPECT_EQ(read_member(plugin, "FURN\\MarkerOffsetX", 0), "0");
  EXPECT_EQ(read_member(plugin, "FURN\\MarkerOffsetX", 1), "0");
  EXPECT_EQ(read_member(plugin, "FURN\\MarkerEntryTypes", 1), "0");
  EXPECT_EQ(read_member(plugin, "FURN\\MarkerEntryTypes", 2), "absent");
  EXPECT_EQ(fo4::set_record_scalar(plugin, furn_key(), scalar("FURN\\MarkerOffsetX"), 1, "2.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, furn_key(), scalar("FURN\\MarkerRotationZ"), 0, "-90"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, furn_key(), scalar("FURN\\MarkerEntryTypes"), 1, "11"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, furn_key(), link("FURN\\MarkerKeyword"), 1, kywd_key()), fo4::FormLinkFieldMutationStatus::updated);
  const auto after = reparse(plugin);
  const auto* params = payload_of(after, k_snam);
  ASSERT_NE(params, nullptr);
  ASSERT_EQ(params->size(), 48u);
  EXPECT_EQ(read_u32(*params, 24), 0x40200000u);
  EXPECT_EQ(read_u32(*params, 12), 0xC2B40000u);
  EXPECT_EQ(std::to_integer<std::uint8_t>((*params)[44]), 11);
  EXPECT_EQ(read_u32(*params, 40), 0x00000900u);
  EXPECT_EQ(read_u32(*params, 0), 0x00000000u);
  EXPECT_EQ(read_u32(*params, 32), 0x00000000u);
  EXPECT_EQ(read_member(after, "FURN\\MarkerOffsetX", 1), "2.5");
  EXPECT_EQ(read_member(after, "FURN\\MarkerRotationZ", 0), "-90");
  EXPECT_EQ(read_member(after, "FURN\\MarkerEntryTypes", 1), "11");
}
TEST(FurnMarkerParams, RaggedAndMismatchedPayloadsHideEveryMarkerParam) {
  auto mismatched = fo4::read_plugin(make_plugin(snam(2), 124), "Patch.esp");
  EXPECT_EQ(read_member(mismatched, "FURN\\MarkerOffsetX", 0), "absent");
  EXPECT_EQ(fo4::set_record_scalar(mismatched, furn_key(), scalar("FURN\\MarkerOffsetX"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(read_member(mismatched, "FURN\\MarkerOffsetXBelow125", 0), "absent");
  EXPECT_EQ(fo4::set_record_scalar(mismatched, furn_key(), scalar("FURN\\MarkerOffsetXBelow125"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  auto short_element = fo4::read_plugin(make_plugin(snam(1), 125), "Patch.esp");
  EXPECT_EQ(read_member(short_element, "FURN\\MarkerOffsetX", 0), "0");
  EXPECT_EQ(read_member(short_element, "FURN\\MarkerEntryTypes", 0), "0");
  EXPECT_EQ(fo4::set_record_scalar(short_element, furn_key(), scalar("FURN\\MarkerEntryTypes"), 1, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  auto ragged = fo4::read_plugin(make_plugin(Bytes(32, std::byte{0})), "Patch.esp");
  EXPECT_EQ(read_member(ragged, "FURN\\MarkerOffsetX", 0), "absent");
  EXPECT_EQ(fo4::set_record_scalar(ragged, furn_key(), scalar("FURN\\MarkerOffsetX"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_formlink_field(ragged, furn_key(), link("FURN\\MarkerKeyword"), 0, kywd_key()),
            fo4::FormLinkFieldMutationStatus::subrecord_missing);
}
TEST(FurnMarkerParams, LegacyTwentyByteElementsReadAndWriteBelowFormVersion125) {
  auto plugin = fo4::read_plugin(make_plugin(snam_legacy(2), 124), "Patch.esp");
  EXPECT_EQ(read_member(plugin, "FURN\\MarkerOffsetXBelow125", 0), "0");
  EXPECT_EQ(read_member(plugin, "FURN\\MarkerOffsetXBelow125", 1), "0");
  EXPECT_EQ(read_member(plugin, "FURN\\MarkerRotationZBelow125", 1), "0");
  EXPECT_EQ(read_member(plugin, "FURN\\MarkerOffsetXBelow125", 2), "absent");
  EXPECT_EQ(read_member(plugin, "FURN\\MarkerOffsetX", 0), "absent");
  EXPECT_EQ(read_member(plugin, "FURN\\MarkerEntryTypes", 0), "absent");
  EXPECT_EQ(fo4::set_record_scalar(plugin, furn_key(), scalar("FURN\\MarkerEntryTypes"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, furn_key(), scalar("FURN\\MarkerOffsetXBelow125"), 1, "2.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, furn_key(), scalar("FURN\\MarkerRotationZBelow125"), 0, "-90"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, furn_key(), link("FURN\\MarkerKeywordBelow125"), 1, kywd_key()), fo4::FormLinkFieldMutationStatus::updated);
  const auto after = reparse(plugin);
  const auto* params = payload_of(after, k_snam);
  ASSERT_NE(params, nullptr);
  ASSERT_EQ(params->size(), 40u);
  EXPECT_EQ(read_u32(*params, 20), 0x40200000u);
  EXPECT_EQ(read_u32(*params, 12), 0xC2B40000u);
  EXPECT_EQ(read_u32(*params, 36), 0x00000900u);
  EXPECT_EQ(read_u32(*params, 16), 0x00000000u);
  EXPECT_EQ(read_u32(*params, 0), 0x00000000u);
  EXPECT_EQ(read_member(after, "FURN\\MarkerOffsetXBelow125", 1), "2.5");
  EXPECT_EQ(read_member(after, "FURN\\MarkerRotationZBelow125", 0), "-90");
}
TEST(FurnMarkerParams, EachMarkerLayoutHidesOutsideItsFormVersionWindow) {
  auto modern = fo4::read_plugin(make_plugin(snam(1), 125), "Patch.esp");
  EXPECT_EQ(read_member(modern, "FURN\\MarkerOffsetX", 0), "0");
  EXPECT_EQ(read_member(modern, "FURN\\MarkerOffsetXBelow125", 0), "absent");
  EXPECT_EQ(fo4::set_record_scalar(modern, furn_key(), scalar("FURN\\MarkerOffsetXBelow125"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  auto legacy = fo4::read_plugin(make_plugin(snam_legacy(1), 124), "Patch.esp");
  EXPECT_EQ(read_member(legacy, "FURN\\MarkerOffsetXBelow125", 0), "0");
  EXPECT_EQ(read_member(legacy, "FURN\\MarkerOffsetX", 0), "absent");
  EXPECT_EQ(fo4::set_record_scalar(legacy, furn_key(), scalar("FURN\\MarkerOffsetX"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_formlink_field(legacy, furn_key(), link("FURN\\MarkerKeyword"), 0, kywd_key()),
            fo4::FormLinkFieldMutationStatus::subrecord_missing);
}
TEST(FurnMarkerParams, WrongKeywordTargetAndOutOfRangeIndexAreRefused) {
  auto plugin = fo4::read_plugin(make_plugin(snam(1)), "Patch.esp");
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, furn_key(), link("FURN\\MarkerKeyword"), 0, furn_key()), fo4::schema::FormLinkFieldError);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, furn_key(), link("FURN\\MarkerKeyword"), 1, kywd_key()),
            fo4::FormLinkFieldMutationStatus::subrecord_missing);
  EXPECT_THROW(fo4::set_record_scalar(plugin, furn_key(), scalar("FURN\\MarkerEntryTypes"), 0, "256"), fo4::schema::ScalarError);
}
}  // namespace sec_test_furn_marker_params
