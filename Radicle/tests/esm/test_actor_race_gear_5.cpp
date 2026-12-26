#include "esm_test_helpers.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/localized_fields.hpp"

namespace sec_test_race_link_rows {
using fo4::test::esm::f32_bytes; using fo4::test::esm::u16_bytes; using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter;
using fo4::test::esm::u32_bytes; using fo4::test::esm::zstr;
namespace {
constexpr auto k_race = "RACE";
constexpr auto k_race_key = "000800:Patch.esp";
constexpr auto k_armo_key = "000D01:Patch.esp";
constexpr std::uint32_t raw_id(std::uint32_t local_id) { return 0x02000000u | local_id; }
Bytes u8_bytes(std::uint8_t value) {
  ByteWriter out;
  out.u8(value);
  return out.bytes;
}
Bytes sraf_bytes(std::uint16_t role, std::uint16_t perspective) {
  ByteWriter out;
  out.u16(role);
  out.u16(perspective);
  return out.bytes;
}
Bytes pair_bytes(std::uint32_t first, std::uint32_t second) {
  ByteWriter out;
  out.u32(first);
  out.u32(second);
  return out.bytes;
}
Bytes sped_bytes(float base) {
  ByteWriter out;
  for (int index = 0; index < 28; ++index) out.f32(base + static_cast<float>(index));
  return out.bytes;
}
float read_f32(const Bytes& data, std::size_t offset) {
  float value = 0.0F;
  if (data.size() < offset + 4) return value;
  std::memcpy(&value, data.data() + offset, sizeof(value));
  return value;
}
const auto k_target = fo4::FormKey::parse("000A20:Objects.esp");
void write_header(ByteWriter& out) {
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 2, 0x900, 1.0f, 0);
}
struct Sub {
  std::string_view signature;
  Bytes data;
};
Bytes plugin_with(const std::vector<Sub>& race_subrecords, bool with_local_records, std::uint16_t form_version = 131) {
  ByteWriter out;
  write_header(out);
  const auto group = fo4::test::begin_group(out, k_race, 0);
  const auto record = fo4::test::begin_record(out, k_race, 0, raw_id(0x0800), form_version);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Legacy\0", 7});
  for (const auto& sub : race_subrecords) { fo4::test::write_subrecord(out, sub.signature, sub.data); }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  if (with_local_records) {
    for (const auto& entry : {std::pair{"ARMO", 0x0D01u}, std::pair{"TXST", 0x0D02u}}) {
      const auto local_group = fo4::test::begin_group(out, entry.first, 0);
      const auto local = fo4::test::begin_record(out, entry.first, 0, raw_id(entry.second));
      fo4::test::write_subrecord(out, "EDID", std::string_view{"RadicleTarget\0", 14});
      fo4::test::end_record(out, local);
      fo4::test::end_group(out, local_group);
    }
  }
  return out.bytes;
}
Bytes live_subrecord(const fo4::Plugin& plugin, std::string_view signature, std::size_t ordinal) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_race_key));
  if (record == nullptr) return {};
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() != signature) continue;
    if (ordinal-- == 0) return sub.data;
  }
  return {};
}
fo4::schema::FormLinkFieldDescriptor row(std::string_view path) {
  const auto descriptor = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string(k_race), path);
  EXPECT_TRUE(descriptor.has_value()) << path;
  return descriptor.value_or(fo4::schema::FormLinkFieldDescriptor{});
}
fo4::schema::ScalarFieldDescriptor scalar_row(std::string_view path) {
  const auto descriptor = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string(k_race), path);
  EXPECT_TRUE(descriptor.has_value()) << path;
  return descriptor.value_or(fo4::schema::ScalarFieldDescriptor{});
}
std::uint32_t raw_at(const Bytes& data, std::size_t offset) {
  std::uint32_t value = 0;
  if (data.size() < offset + 4) return 0;
  std::memcpy(&value, data.data() + offset, sizeof(value));
  return value;
}
std::string read_scalar_member(const fo4::Plugin& plugin, std::string_view path, std::size_t index) {
  const auto field = scalar_row(path);
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_race_key));
  if (record == nullptr) return {};
  const auto resolved = fo4::schema::resolve_field_slots( *record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
  if (index >= resolved.slots.size() || !resolved.slots[index].valid) return {};
  const auto slot = resolved.slots[index];
  return fo4::schema::decode_scalar( fo4::schema::scalar_slot_bytes(record->subrecords[slot.subrecord].data, slot, field.scalar), field.scalar);
}
}  // namespace
TEST(RaceLinkRows, HaveXEditSubrecordsTargetsAndShapes) {
  const auto movement = row("RACE\\MovementType");
  EXPECT_EQ(movement.subrecord, fo4::Signature::from_string("MTYP"));
  EXPECT_TRUE(movement.address.repeated);
  EXPECT_EQ(movement.payload_sizes[0], 4u);
  EXPECT_EQ(fo4::schema::formlink_field_targets(movement)[0], fo4::Signature::from_string("MOVT"));
  const auto slot = row("RACE\\EquipSlot");
  EXPECT_EQ(slot.subrecord, fo4::Signature::from_string("QNAM"));
  EXPECT_TRUE(slot.address.repeated);
  EXPECT_EQ(slot.payload_sizes[0], 4u);
  EXPECT_EQ(fo4::schema::formlink_field_targets(slot)[0], fo4::Signature::from_string("EQUP"));
}
TEST(RaceLinkRows, VoiceAndHairColorSlotsEditTheirOwnHalf) {
  auto plugin = fo4::read_plugin(plugin_with({{"HCLF", pair_bytes(0x01000A21u, 0x01000A22u)}, {"VTCK", pair_bytes(0x01000A23u, 0x01000A24u)}}, true),
                                "Patch.esp");
  const auto key = fo4::FormKey::parse(k_race_key);
  const std::pair<std::string_view, std::string_view> slots[] = {
      {"RACE\\HairColorMale", "HCLF"}, {"RACE\\HairColorFemale", "HCLF"}, {"RACE\\VoiceTypeMale", "VTCK"}, {"RACE\\VoiceTypeFemale", "VTCK"}};
  for (const auto& [path, subrecord] : slots) {
    const auto field = row(path);
    EXPECT_EQ(field.subrecord, fo4::Signature::from_string(subrecord)) << path;
    EXPECT_FALSE(field.address.repeated) << path;
    EXPECT_EQ(field.payload_sizes[0], 0u) << path;
    EXPECT_EQ(fo4::record_field_count(plugin, key, field), 1u) << path;
    EXPECT_EQ(fo4::schema::formlink_field_targets(field).size(), 1u) << path;
  }
  EXPECT_EQ(row("RACE\\HairColorMale").offset, 0u);
  EXPECT_EQ(row("RACE\\HairColorFemale").offset, 4u);
  EXPECT_EQ(row("RACE\\VoiceTypeMale").offset, 0u);
  EXPECT_EQ(row("RACE\\VoiceTypeFemale").offset, 4u);
  EXPECT_FALSE(row("RACE\\VoiceTypeMale").nullable);
  EXPECT_EQ(fo4::schema::formlink_field_targets(row("RACE\\VoiceTypeFemale"))[0], fo4::Signature::from_string("VTYP"));
  EXPECT_TRUE(row("RACE\\HairColorMale").nullable);
  EXPECT_EQ(fo4::schema::formlink_field_targets(row("RACE\\HairColorFemale"))[0], fo4::Signature::from_string("CLFM"));
  EXPECT_EQ(raw_at(live_subrecord(plugin, "VTCK", 0), 0), 0x01000A23u);
  EXPECT_EQ(raw_at(live_subrecord(plugin, "VTCK", 0), 4), 0x01000A24u);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, row("RACE\\VoiceTypeFemale"), k_target), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, row("RACE\\HairColorMale"), k_target), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, key, row("RACE\\VoiceTypeFemale"), fo4::FormKey::parse(k_armo_key)), fo4::schema::FormLinkFieldError);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, key, row("RACE\\HairColorFemale"), fo4::FormKey::parse(k_armo_key)), fo4::schema::FormLinkFieldError);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(raw_at(live_subrecord(reread, "VTCK", 0), 0), 0x01000A23u);
  EXPECT_EQ(raw_at(live_subrecord(reread, "VTCK", 0), 4), 0x01000A20u);
  EXPECT_EQ(raw_at(live_subrecord(reread, "HCLF", 0), 0), 0x01000A20u);
  EXPECT_EQ(raw_at(live_subrecord(reread, "HCLF", 0), 4), 0x01000A22u);
}
TEST(RaceLinkRows, RefuseAVoiceSlotThatDoesNotFitThePayload) {
  auto plugin = fo4::read_plugin(plugin_with({{"VTCK", u32_bytes(0x01000A23u)}}, true), "Patch.esp");
  const auto key = fo4::FormKey::parse(k_race_key);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, row("RACE\\VoiceTypeMale"), k_target), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, key, row("RACE\\VoiceTypeFemale"), k_target), fo4::schema::FormLinkFieldError);
}
TEST(RaceLinkRows, CollectsTheNewSubrecordsAsFormLinks) {
  const auto bytes = plugin_with({{"MTYP", u32_bytes(0x01000A21u)}, {"MTYP", u32_bytes(0x01000A22u)}, {"QNAM", u32_bytes(0x01000A23u)}}, false);
  auto plugin = fo4::read_plugin(bytes, "Patch.esp");
  const auto hits = fo4::collect_form_links(plugin);
  const auto count = [&](std::string_view signature) {
    return static_cast<std::size_t>( std::count_if(hits.begin(), hits.end(), [&](const fo4::FormLinkHit& hit) {
          return hit.subrecord.to_string() == signature && hit.offset == 0;
        }));
  };
  EXPECT_EQ(count("MTYP"), 2u);
  EXPECT_EQ(count("QNAM"), 1u);
}
TEST(RaceLinkRows, WritesAndRereadsEachLink) {
  const auto bytes = plugin_with({{"MTYP", u32_bytes(0x01000A21u)}, {"MTYP", u32_bytes(0x01000A22u)}, {"QNAM", u32_bytes(0x01000A23u)}}, false);
  auto plugin = fo4::read_plugin(bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse(k_race_key);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, row("RACE\\EquipSlot"), 0, k_target), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, row("RACE\\MovementType"), 1, k_target), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::record_field_count(plugin, key, "RACE\\MovementType"), 2u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(raw_at(live_subrecord(reread, "MTYP", 0), 0), 0x01000A21u);
  EXPECT_EQ(raw_at(live_subrecord(reread, "MTYP", 1), 0), 0x01000A20u);
  EXPECT_EQ(raw_at(live_subrecord(reread, "QNAM", 0), 0), 0x01000A20u);
}
TEST(RaceLinkRows, EquipSlotNodesAreEditableStrings) {
  auto plugin = fo4::read_plugin( plugin_with({{"QNAM", u32_bytes(0x01000A23u)}, {"ZNAM", zstr("Weapon")}}, false), "Patch.esp");
  const auto key = fo4::FormKey::parse(k_race_key);
  EXPECT_EQ(fo4::record_field_count(plugin, key, "RACE\\EquipSlotNodes"), 1u);
  EXPECT_EQ(fo4::set_record_string(plugin, key, "RACE\\EquipSlotNodes", 0, "Shield"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key, "RACE\\EquipSlotNodes", 1, "Shield"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(live_subrecord(reread, "ZNAM", 0), zstr("Shield"));
  EXPECT_EQ(raw_at(live_subrecord(reread, "QNAM", 0), 0), 0x01000A23u);
}
TEST(RaceLinkRows, RefuseWrongTargetTypes) {
  const auto key = fo4::FormKey::parse(k_race_key);
  const auto movement = row("RACE\\MovementType");
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(movement, fo4::Signature::from_string("ARMO")));
  auto typed = fo4::read_plugin(plugin_with({{"MTYP", u32_bytes(0x01000A21u)}}, true), "Patch.esp");
  EXPECT_THROW(fo4::set_record_formlink_field(typed, key, movement, fo4::FormKey::parse(k_armo_key)), fo4::schema::FormLinkFieldError);
  EXPECT_EQ(raw_at(live_subrecord(typed, "MTYP", 0), 0), 0x01000A21u);
}
TEST(RaceMorphRows, RowsMatchXEditSubrecordsStorageAndNames) {
  const auto indices = scalar_row("RACE\\FaceMorphIndices");
  EXPECT_EQ(indices.scalar.subrecord, fo4::Signature::from_string("FMRI"));
  EXPECT_EQ(indices.scalar.storage, fo4::schema::ScalarStorage::u32);
  EXPECT_TRUE(indices.scalar.address.repeated);
  const auto mask = scalar_row("RACE\\MorphGroupMask");
  EXPECT_EQ(mask.scalar.subrecord, fo4::Signature::from_string("MPPK"));
  EXPECT_EQ(mask.scalar.storage, fo4::schema::ScalarStorage::u16);
  EXPECT_EQ(mask.scalar.presentation, fo4::schema::ScalarPresentation::enumeration);
  EXPECT_EQ(mask.scalar.names.size(), 15u);
  EXPECT_EQ(fo4::schema::scalar_name_value(mask.scalar, "None").value_or(0), 65535);
  EXPECT_EQ(fo4::schema::scalar_name_value(mask.scalar, "Female Neck Mask").value_or(0), 1227);
  EXPECT_FALSE(fo4::schema::scalar_name_value(mask.scalar, "Not A Mask").has_value());
  const auto groups = scalar_row("RACE\\MorphGroupNames");
  EXPECT_EQ(groups.scalar.subrecord, fo4::Signature::from_string("MPGN"));
  EXPECT_EQ(groups.scalar.storage, fo4::schema::ScalarStorage::zstring);
  EXPECT_TRUE(groups.scalar.address.repeated);
  const auto playable = scalar_row("RACE\\MorphPresetPlayable");
  EXPECT_EQ(playable.scalar.subrecord, fo4::Signature::from_string("MPPF"));
  EXPECT_EQ(playable.scalar.storage, fo4::schema::ScalarStorage::u8);
  EXPECT_EQ(playable.scalar.maximum, 1.0);
  EXPECT_TRUE(playable.scalar.address.repeated);
  const auto last = scalar_row("RACE\\MorphLastIndex");
  EXPECT_EQ(last.scalar.subrecord, fo4::Signature::from_string("MLSI"));
  EXPECT_EQ(last.scalar.storage, fo4::schema::ScalarStorage::u32);
  EXPECT_FALSE(last.scalar.address.repeated);
  const std::pair<std::string_view, std::string_view> integers[] = {
      {"RACE\\MorphPresetIndices", "MPPI"}, {"RACE\\MorphValueIndices", "MSID"}};
  for (const auto& [path, subrecord] : integers) {
    const auto field = scalar_row(path);
    EXPECT_EQ(field.scalar.subrecord, fo4::Signature::from_string(subrecord)) << path;
    EXPECT_EQ(field.scalar.storage, fo4::schema::ScalarStorage::u32) << path;
    EXPECT_TRUE(field.scalar.address.repeated) << path;
  }
  const std::pair<std::string_view, std::string_view> strings[] = {
      {"RACE\\MorphPresetMorphs", "MPPM"}, {"RACE\\MorphValueMinNames", "MSM0"}, {"RACE\\MorphValueMaxNames", "MSM1"}, {"RACE\\SubgraphAnimationPaths", "SAPT"},
      {"RACE\\SubgraphBehaviorGraphs", "SGNM"}};
  for (const auto& [path, subrecord] : strings) {
    const auto field = scalar_row(path);
    EXPECT_EQ(field.scalar.subrecord, fo4::Signature::from_string(subrecord)) << path;
    EXPECT_EQ(field.scalar.storage, fo4::schema::ScalarStorage::zstring) << path;
    EXPECT_TRUE(field.scalar.address.repeated) << path;
  }
  const auto role = scalar_row("RACE\\SubgraphRole");
  EXPECT_EQ(role.scalar.subrecord, fo4::Signature::from_string("SRAF"));
  EXPECT_EQ(role.scalar.storage, fo4::schema::ScalarStorage::u16);
  EXPECT_EQ(role.scalar.presentation, fo4::schema::ScalarPresentation::enumeration);
  EXPECT_TRUE(role.scalar.embedded);
  EXPECT_TRUE(role.scalar.address.repeated);
  EXPECT_EQ(role.scalar.payload_size, 4u);
  EXPECT_EQ(role.scalar.offset, 0u);
  EXPECT_EQ(fo4::schema::scalar_name_value(role.scalar, "Pipboy").value_or(-1), 4);
  EXPECT_FALSE(fo4::schema::scalar_name_value(role.scalar, "Rifle").has_value());
  const auto perspective = scalar_row("RACE\\SubgraphPerspective");
  EXPECT_EQ(perspective.scalar.subrecord, fo4::Signature::from_string("SRAF"));
  EXPECT_EQ(perspective.scalar.storage, fo4::schema::ScalarStorage::u16);
  EXPECT_EQ(perspective.scalar.presentation, fo4::schema::ScalarPresentation::enumeration);
  EXPECT_TRUE(perspective.scalar.embedded);
  EXPECT_TRUE(perspective.scalar.address.repeated);
  EXPECT_EQ(perspective.scalar.payload_size, 4u);
  EXPECT_EQ(perspective.scalar.offset, 2u);
  EXPECT_EQ(fo4::schema::scalar_name_value(perspective.scalar, "1st").value_or(-1), 1);
  EXPECT_FALSE(fo4::schema::scalar_name_value(perspective.scalar, "2nd").has_value());
  const auto texture = row("RACE\\MorphPresetTexture");
  EXPECT_EQ(texture.subrecord, fo4::Signature::from_string("MPPT"));
  EXPECT_TRUE(texture.address.repeated);
  EXPECT_FALSE(texture.nullable);
  EXPECT_EQ(fo4::schema::formlink_field_targets(texture).size(), 1u);
  EXPECT_EQ(fo4::schema::formlink_field_targets(texture)[0], fo4::Signature::from_string("TXST"));
}
TEST(RaceMorphRows, WritesMorphAndSubgraphValuesInPlace) {
  auto plugin = fo4::read_plugin(plugin_with({{"FMRI", u32_bytes(0x12)}, {"MSID", u32_bytes(7)}, {"MPGN", zstr("Brow")}, {"MPPC", u32_bytes(1)},
                                              {"MPPI", u32_bytes(0)}, {"MPPT", u32_bytes(0x01000D02u)}, {"MPPF", u8_bytes(1)}, {"MPPK", u16_bytes(1224)},
                                              {"SAPT", zstr("Anim\\Idle")}, {"SRAF", sraf_bytes(1, 0)}, {"SRAF", sraf_bytes(2, 1)}}, false), "Patch.esp");
  const auto key = fo4::FormKey::parse(k_race_key);
  const auto mask = scalar_row("RACE\\MorphGroupMask");
  EXPECT_EQ(fo4::schema::decode_scalar(live_subrecord(plugin, "MPPK", 0), mask.scalar), "1224");
  EXPECT_EQ(fo4::schema::scalar_value_name(mask.scalar, 1224).value_or(""), "Female Ears Mask");
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("RACE\\FaceMorphIndices"), 0, "9"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, mask, 0, "65535"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("RACE\\MorphValueIndices"), 0, "12"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("RACE\\MorphPresetPlayable"), 0, "0"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key, scalar_row("RACE\\SubgraphAnimationPaths"), 0, "Anim\\Walk"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, row("RACE\\MorphPresetTexture"), k_target), fo4::FormLinkFieldMutationStatus::updated);
  const auto role = scalar_row("RACE\\SubgraphRole");
  const auto perspective = scalar_row("RACE\\SubgraphPerspective");
  EXPECT_EQ(fo4::record_field_count(plugin, key, role), 2u);
  EXPECT_EQ(read_scalar_member(plugin, "RACE\\SubgraphRole", 1), "2");
  EXPECT_EQ(read_scalar_member(plugin, "RACE\\SubgraphPerspective", 1), "1");
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, role, 1, "3"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, perspective, 0, "1"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("RACE\\MorphLastIndex"), 0, "4"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, role, 2, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_THROW(fo4::set_record_scalar(plugin, key, mask, 0, "65536"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_scalar(plugin, key, perspective, 0, "2"), fo4::schema::ScalarError);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(raw_at(live_subrecord(reread, "FMRI", 0), 0), 9u);
  EXPECT_EQ(fo4::schema::decode_scalar(live_subrecord(reread, "MPPK", 0), mask.scalar), "65535");
  EXPECT_EQ(live_subrecord(reread, "MPPF", 0), u8_bytes(0));
  EXPECT_EQ(raw_at(live_subrecord(reread, "MSID", 0), 0), 12u);
  EXPECT_EQ(live_subrecord(reread, "SAPT", 0), zstr("Anim\\Walk"));
  EXPECT_EQ(live_subrecord(reread, "MPGN", 0), zstr("Brow"));
  EXPECT_EQ(live_subrecord(reread, "SRAF", 0), sraf_bytes(1, 1));
  EXPECT_EQ(live_subrecord(reread, "SRAF", 1), sraf_bytes(3, 1));
  EXPECT_EQ(raw_at(live_subrecord(reread, "MPPT", 0), 0), 0x01000A20u);
}
TEST(RaceScalarRows, FaceGenClampsChatterAndWrinkleMapsEditInPlace) {
  auto plugin = fo4::read_plugin( plugin_with({{"PNAM", f32_bytes(1.5f)}, {"UNAM", f32_bytes(0.25f)}, {"PTOP", f32_bytes(3.0f)}, {"NTOP", f32_bytes(9.0f)},
                   {"WMAP", zstr("Actors\\Character\\MaleWrinkle.dds")}, {"WMAP", zstr("Actors\\Character\\FemaleWrinkle.dds")}}, false), "Patch.esp");
  const auto key = fo4::FormKey::parse(k_race_key);
  const std::pair<std::string_view, std::string_view> clamps[] = {
      {"RACE\\FaceGenMainClamp", "PNAM"}, {"RACE\\FaceGenFaceClamp", "UNAM"}, {"RACE\\IdleChatterTimeMin", "PTOP"}, {"RACE\\IdleChatterTimeMax", "NTOP"}};
  for (const auto& [path, subrecord] : clamps) {
    const auto field = scalar_row(path);
    EXPECT_EQ(field.scalar.subrecord, fo4::Signature::from_string(subrecord)) << path;
    EXPECT_EQ(field.scalar.storage, fo4::schema::ScalarStorage::f32) << path;
    EXPECT_FALSE(field.scalar.embedded) << path;
    EXPECT_FALSE(field.scalar.address.repeated) << path;
  }
  EXPECT_EQ(read_scalar_member(plugin, "RACE\\FaceGenMainClamp", 0), "1.5");
  EXPECT_EQ(read_scalar_member(plugin, "RACE\\FaceGenFaceClamp", 0), "0.25");
  EXPECT_EQ(read_scalar_member(plugin, "RACE\\IdleChatterTimeMin", 0), "3");
  EXPECT_EQ(read_scalar_member(plugin, "RACE\\IdleChatterTimeMax", 0), "9");
  EXPECT_EQ(fo4::record_field_count(plugin, key, "RACE\\WrinkleMapPath"), 2u);
  EXPECT_EQ(read_scalar_member(plugin, "RACE\\WrinkleMapPath", 0), "Actors\\Character\\MaleWrinkle.dds");
  EXPECT_EQ(read_scalar_member(plugin, "RACE\\WrinkleMapPath", 1), "Actors\\Character\\FemaleWrinkle.dds");
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("RACE\\FaceGenMainClamp"), 0, "-2.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("RACE\\IdleChatterTimeMax"), 0, "12"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key, scalar_row("RACE\\WrinkleMapPath"), 1, "Actors\\Character\\Other.dds"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("RACE\\FaceGenFaceClamp"), 0, "0.25"), fo4::ScalarMutationStatus::unchanged);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("RACE\\IdleChatterTimeMin"), 1, "0"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(read_scalar_member(plugin, "RACE\\FaceGenMainClamp", 1), "");
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(live_subrecord(reread, "PNAM", 0), f32_bytes(-2.5f));
  EXPECT_EQ(live_subrecord(reread, "UNAM", 0), f32_bytes(0.25f));
  EXPECT_EQ(live_subrecord(reread, "NTOP", 0), f32_bytes(12.0f));
  EXPECT_EQ(live_subrecord(reread, "WMAP", 0), zstr("Actors\\Character\\MaleWrinkle.dds"));
  EXPECT_EQ(live_subrecord(reread, "WMAP", 1), zstr("Actors\\Character\\Other.dds"));
}
TEST(RaceScalarRows, SkeletalModelPathsEditInPlace) {
  auto plugin = fo4::read_plugin( plugin_with({{"ANAM", zstr("Actors\\Character\\MaleSkeleton.nif")}, {"ANAM", zstr("Actors\\Character\\FemaleSkeleton.nif")}},
                  false), "Patch.esp");
  const auto key = fo4::FormKey::parse(k_race_key);
  const auto model = scalar_row("RACE\\SkeletalModelPath");
  EXPECT_EQ(model.scalar.subrecord, fo4::Signature::from_string("ANAM"));
  EXPECT_EQ(model.scalar.storage, fo4::schema::ScalarStorage::zstring);
  EXPECT_TRUE(model.scalar.address.repeated);
  EXPECT_EQ(fo4::record_field_count(plugin, key, "RACE\\SkeletalModelPath"), 2u);
  EXPECT_EQ(read_scalar_member(plugin, "RACE\\SkeletalModelPath", 0), "Actors\\Character\\MaleSkeleton.nif");
  EXPECT_EQ(read_scalar_member(plugin, "RACE\\SkeletalModelPath", 1), "Actors\\Character\\FemaleSkeleton.nif");
  EXPECT_EQ(fo4::set_record_string(plugin, key, model, 2, "Actors\\Character\\Other.nif"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(read_scalar_member(plugin, "RACE\\SkeletalModelPath", 2), "");
  EXPECT_EQ(fo4::set_record_string(plugin, key, model, 1, "Actors\\Character\\Other.nif"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key, model, 2, "Actors\\Character\\Third.nif"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(read_scalar_member(plugin, "RACE\\SkeletalModelPath", 2), "");
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(live_subrecord(reread, "ANAM", 0), zstr("Actors\\Character\\MaleSkeleton.nif"));
  EXPECT_EQ(live_subrecord(reread, "ANAM", 1), zstr("Actors\\Character\\Other.nif"));
}
TEST(RaceScalarRows, RefuseANonFloatPayloadForAWholePayloadRow) {
  auto plugin = fo4::read_plugin(plugin_with({{"PNAM", u16_bytes(1)}}, true), "Patch.esp");
  const auto key = fo4::FormKey::parse(k_race_key);
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW(fo4::record_field_count(plugin, key, "RACE\\FaceGenMainClamp"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_scalar(plugin, key, scalar_row("RACE\\FaceGenMainClamp"), 0, "1"), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
  EXPECT_EQ(live_subrecord(plugin, "PNAM", 0), u16_bytes(1));
}
TEST(RaceMorphRows, RejectASubgraphFlagsPayloadOfTheWrongWidth) {
  auto plugin = fo4::read_plugin(plugin_with({{"SRAF", u16_bytes(1)}}, false), "Patch.esp");
  const auto key = fo4::FormKey::parse(k_race_key);
  EXPECT_EQ(read_scalar_member(plugin, "RACE\\SubgraphRole", 0), "");
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("RACE\\SubgraphRole"), 0, "3"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(live_subrecord(plugin, "SRAF", 0), u16_bytes(1));
}
TEST(RaceLinkRows, CollarTextureSetIsTheNam2AfterTheEmptyMarkers) {
  auto plugin = fo4::read_plugin( plugin_with({{"NAM2", Bytes{}}, {"NAM2", Bytes{}}, {"NAM2", u32_bytes(0x01000A21u)}}, false), "Patch.esp");
  const auto key = fo4::FormKey::parse(k_race_key);
  const auto collar = row("RACE\\CollarTextureSet");
  EXPECT_EQ(collar.subrecord, fo4::Signature::from_string("NAM2"));
  EXPECT_TRUE(collar.address.repeated);
  EXPECT_EQ(collar.payload_sizes[0], 0u);
  EXPECT_EQ(fo4::schema::formlink_field_targets(collar)[0], fo4::Signature::from_string("TXST"));
  EXPECT_EQ(fo4::record_field_count(plugin, key, "RACE\\CollarTextureSet"), 3u);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, key, collar, 0, k_target), fo4::schema::FormLinkFieldError);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, collar, 2, k_target), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_TRUE(live_subrecord(reread, "NAM2", 0).empty());
  EXPECT_TRUE(live_subrecord(reread, "NAM2", 1).empty());
  EXPECT_EQ(raw_at(live_subrecord(reread, "NAM2", 2), 0), 0x01000A20u);
}
TEST(RaceScalarRows, MovementOverrideRowsAddressEachSpedByOverrideIndex) {
  auto plugin = fo4::read_plugin( plugin_with({{"MTYP", u32_bytes(0x01000A21u)}, {"SPED", sped_bytes(1.0F)},
                   {"MTYP", u32_bytes(0x01000A22u)}, {"SPED", sped_bytes(101.0F)}}, false), "Patch.esp");
  const auto key = fo4::FormKey::parse(k_race_key);
  const auto left_standing = scalar_row("RACE\\MovementOverrideLeftStanding");
  EXPECT_EQ(left_standing.scalar.subrecord, fo4::Signature::from_string("SPED"));
  EXPECT_EQ(left_standing.scalar.offset, 0u);
  EXPECT_TRUE(left_standing.scalar.address.repeated);
  EXPECT_EQ(left_standing.scalar.min_form_version, 104);
  EXPECT_EQ(left_standing.scalar.minimum_payload_size, 112u);
  EXPECT_EQ(fo4::record_field_count(plugin, key, "RACE\\MovementOverrideLeftStanding"), 2u);
  EXPECT_EQ(read_scalar_member(plugin, "RACE\\MovementOverrideLeftStanding", 0), "1");
  EXPECT_EQ(read_scalar_member(plugin, "RACE\\MovementOverrideRightSprint", 1), "108");
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("RACE\\MovementOverrideRightSprint"), 1, "7.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("RACE\\MovementOverrideLeftWalk"), 2, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(live_subrecord(reread, "SPED", 1).size(), 112u);
  EXPECT_FLOAT_EQ(read_f32(live_subrecord(reread, "SPED", 1), 28), 7.5F);
  EXPECT_FLOAT_EQ(read_f32(live_subrecord(reread, "SPED", 0), 4), 2.0F);
}
TEST(RaceScalarRows, MovementOverrideRowsHideOutsideTheirLayoutWindow) {
  const auto key = fo4::FormKey::parse(k_race_key);
  auto modern = fo4::read_plugin( plugin_with({{"MTYP", u32_bytes(0x01000A21u)}, {"SPED", Bytes(68)}}, false), "Patch.esp");
  EXPECT_EQ(fo4::record_field_count(modern, key, "RACE\\MovementOverrideLeftStanding"), 1u);
  EXPECT_EQ(read_scalar_member(modern, "RACE\\MovementOverrideLeftStanding", 0), "");
  EXPECT_EQ(fo4::set_record_scalar(modern, key, scalar_row("RACE\\MovementOverrideLeftStanding"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(modern, key, scalar_row("RACE\\MovementOverrideLeftWalkBelow60"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  auto legacy = fo4::read_plugin( plugin_with({{"MTYP", u32_bytes(0x01000A21u)}, {"SPED", sped_bytes(1.0F)}}, false, 40), "Patch.esp");
  EXPECT_EQ(fo4::record_field_count(legacy, key, "RACE\\MovementOverrideLeftWalkBelow60"), 1u);
  EXPECT_EQ(fo4::set_record_scalar(legacy, key, scalar_row("RACE\\MovementOverrideLeftStanding"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(legacy, key, scalar_row("RACE\\MovementOverrideLeftWalkBelow60"), 0, "9"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(legacy), "Patch.esp");
  EXPECT_FLOAT_EQ(read_f32(live_subrecord(reread, "SPED", 0), 0), 9.0F);
}
}  // namespace sec_test_race_link_rows

namespace sec_test_race_tint_rows {
using fo4::test::esm::f32_bytes; using fo4::test::esm::u16_bytes; using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter;
using fo4::test::esm::u32_bytes; using fo4::test::esm::zstr;
namespace {
constexpr std::string_view k_group_path = "RACE\\TintLayerOption";
constexpr std::string_view k_race_key = "000800:Patch.esp";
const fo4::Signature k_race = fo4::Signature::from_string("RACE");
const fo4::Signature k_teti = fo4::Signature::from_string("TETI");
const fo4::Signature k_ttgp = fo4::Signature::from_string("TTGP");
const fo4::Signature k_ttet = fo4::Signature::from_string("TTET");
const fo4::Signature k_ttec = fo4::Signature::from_string("TTEC");
const fo4::Signature k_ttge = fo4::Signature::from_string("TTGE");
const fo4::Signature k_clfm = fo4::Signature::from_string("CLFM");
const fo4::Signature k_spel = fo4::Signature::from_string("SPEL");
Bytes concat(std::initializer_list<Bytes> parts) {
  Bytes out;
  for (const auto& part : parts) out.insert(out.end(), part.begin(), part.end());
  return out;
}
// source:wbDefinitionsFO4.pas @93cc0bc TETI offset map: Slot u16 at 0, Index u16 at 2 in a 4-byte struct.
Bytes teti(std::uint16_t slot, std::uint16_t index) {
  return concat({u16_bytes(slot), u16_bytes(index)});
}
// source:wbDefinitionsFO4.pas @93cc0bc TTEC offset map: Color at 0, Alpha f32 at 4, Template Index u16 at 8, Blend Operation u32 at 10 in a 14-byte element.
Bytes ttec_element(std::uint32_t color, float alpha, std::uint16_t template_index, std::uint32_t blend) {
  ByteWriter out;
  out.u32(color);
  out.f32(alpha);
  out.u16(template_index);
  out.u32(blend);
  return out.bytes;
}
using Subs = std::vector<std::pair<std::string_view, Bytes>>;
std::vector<std::byte> make_plugin(const Subs& subs, std::uint32_t tes4_flags = 0) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 2, 0x0C00, 1.0f, tes4_flags);
  const auto colors = fo4::test::begin_group(out, "CLFM", 0);
  for (const auto local : {0x0B01u, 0x0B02u}) {
    const auto color = fo4::test::begin_record(out, "CLFM", 0, local);
    fo4::test::write_subrecord(out, "EDID", zstr("RadicleColor"));
    fo4::test::end_record(out, color);
  }
  fo4::test::end_group(out, colors);
  const auto group = fo4::test::begin_group(out, "RACE", 0);
  const auto record = fo4::test::begin_record(out, "RACE", 0, 0x0800);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleRace"));
  for (const auto& [signature, payload] : subs) fo4::test::write_subrecord(out, signature, payload);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
fo4::Plugin load(const Subs& subs, std::uint32_t tes4_flags = 0) { return fo4::read_plugin(make_plugin(subs, tes4_flags), "Patch.esp"); }
const fo4::schema::SubrecordGroupDescriptor& tint_group() {
  static const auto group = fo4::schema::subrecord_group_descriptor(k_race, k_group_path);
  EXPECT_TRUE(group.has_value());
  return *group;
}
fo4::schema::ScalarFieldDescriptor row(std::string_view path) {
  const auto descriptor = fo4::schema::scalar_field_descriptor(k_race, path);
  EXPECT_TRUE(descriptor.has_value()) << path;
  return descriptor.value_or(fo4::schema::ScalarFieldDescriptor{});
}
fo4::schema::FormLinkFieldDescriptor link(std::string_view path) {
  const auto descriptor = fo4::schema::formlink_field_descriptor(k_race, path);
  EXPECT_TRUE(descriptor.has_value()) << path;
  return descriptor.value_or(fo4::schema::FormLinkFieldDescriptor{});
}
fo4::FormKey key() { return fo4::FormKey::parse(k_race_key); }
const fo4::Record& race_record(const fo4::Plugin& plugin) {
  const auto* record = fo4::find_record(plugin, key());
  EXPECT_NE(record, nullptr);
  static const fo4::Record empty{};
  return record == nullptr ? empty : *record;
}
std::vector<Bytes> payloads(const fo4::Plugin& plugin, fo4::Signature signature) {
  std::vector<Bytes> out;
  for (const auto& sub : race_record(plugin).subrecords) { if (sub.signature == signature) out.push_back(sub.data); }
  return out;
}
std::vector<std::string> order(const fo4::Plugin& plugin) {
  std::vector<std::string> out;
  for (const auto& sub : race_record(plugin).subrecords) out.push_back(sub.signature.to_string());
  return out;
}
std::string read_index(const fo4::Plugin& plugin, std::string_view path, std::size_t index) {
  const auto field = row(path);
  const auto resolved = fo4::schema::resolve_field_slots( race_record(plugin), fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
  if (index >= resolved.slots.size() || !resolved.slots[index].valid) return "absent";
  const auto slot = resolved.slots[index];
  return fo4::schema::decode_scalar( fo4::schema::scalar_slot_bytes(race_record(plugin).subrecords[slot.subrecord].data, slot, field.scalar), field.scalar);
}
std::int64_t value_of(const fo4::schema::ScalarDescriptor& scalar, std::string_view name) {
  const auto found = std::find_if(scalar.names.begin(), scalar.names.end(), [name](const auto& entry) { return entry.name == name; });
  EXPECT_NE(found, scalar.names.end()) << name;
  return found == scalar.names.end() ? 0 : found->value;
}
Subs two_groups() {
  return {
      {"TTGP", zstr("Body")}, {"TETI", teti(7, 3)}, {"TTGP", zstr("Lip Color")}, {"TTEF", u16_bytes(5)}, {"TTET", zstr("Lip_n.dds")}, {"TTEB", u32_bytes(1)},
      {"TETI", teti(12, 4)}, {"TTGP", zstr("Skin Tone")}, {"TTEF", u16_bytes(4)}, {"CTDA", Bytes(32, std::byte{0})}, {"TTET", zstr("Skin_n.dds")},
      {"TTEC", concat({ttec_element(0x00000B01u, 0.5f, 2, 3)})}, {"TTED", f32_bytes(0.75f)}, {"TTGE", u32_bytes(2)}, {"TTGP", zstr("Face")},
      {"TETI", teti(9, 5)}, {"TTGP", zstr("Eyeliner")}, {"TTET", zstr("Liner_n.dds")}, {"TTGE", u32_bytes(1)}, };
}
}  // namespace
// Constraint: a group-name TTGP opens a span and TTGE closes it, so options cannot fold across groups.
TEST(RaceTintRows, GroupSplitsOptionsAtGroupNamesAndCategoryIndexes) {
  const auto& group = tint_group();
  EXPECT_EQ(group.record, k_race);
  EXPECT_EQ(group.count_subrecord, fo4::Signature{});
  ASSERT_EQ(group.members.size(), 8u);
  EXPECT_EQ(group.members[0].subrecord, k_teti);
  EXPECT_TRUE(group.members[0].required);
  EXPECT_FALSE(group.members[0].repeatable);
  EXPECT_EQ(group.members[0].payload_size, 4u);
  EXPECT_EQ(group.members[1].subrecord, k_ttgp);
  EXPECT_TRUE(group.members[1].required);
  EXPECT_TRUE(group.members[1].localized);
  EXPECT_TRUE(group.members[1].skippable);
  EXPECT_EQ(group.members[1].payload_size, 0u);
  EXPECT_EQ(group.members[2].subrecord, fo4::Signature::from_string("TTEF"));
  EXPECT_EQ(group.members[2].payload_size, 2u);
  EXPECT_EQ(group.members[3].subrecord, fo4::Signature::from_string("CTDA"));
  EXPECT_TRUE(group.members[3].repeatable);
  EXPECT_EQ(group.members[3].payload_size, 32u);
  EXPECT_EQ(group.members[4].subrecord, k_ttet);
  EXPECT_TRUE(group.members[4].repeatable);
  EXPECT_EQ(group.members[5].subrecord, fo4::Signature::from_string("TTEB"));
  EXPECT_EQ(group.members[5].payload_size, 4u);
  EXPECT_EQ(group.members[6].subrecord, k_ttec);
  EXPECT_TRUE(group.members[6].repeatable);
  EXPECT_EQ(group.members[7].subrecord, fo4::Signature::from_string("TTED"));
  EXPECT_EQ(group.members[7].payload_size, 4u);
  ASSERT_EQ(group.successors.size(), 1u);
  EXPECT_EQ(group.successors[0], k_ttge);
  ASSERT_TRUE(fo4::schema::subrecord_group_for_member(k_race, k_ttgp).has_value());
  EXPECT_EQ(fo4::schema::subrecord_group_for_member(k_race, k_ttgp)->path, k_group_path);
  auto plugin = load(two_groups());
  const auto spans = fo4::subrecord_group_spans(plugin, key(), group);
  ASSERT_TRUE(spans.has_value());
  ASSERT_EQ(spans->size(), 3u);
  EXPECT_EQ((*spans)[0].first, 2u);
  EXPECT_EQ((*spans)[0].end, 7u);
  EXPECT_EQ((*spans)[1].first, 7u);
  EXPECT_EQ((*spans)[1].end, 14u);
  EXPECT_EQ((*spans)[2].first, 16u);
  EXPECT_EQ((*spans)[2].end, 19u);
  const auto traced = order(plugin);
  ASSERT_EQ(traced.size(), 20u);
  EXPECT_EQ(traced[1], "TTGP");
  EXPECT_EQ(traced[14], "TTGE");
  EXPECT_EQ(traced[15], "TTGP");
  EXPECT_EQ(traced[19], "TTGE");
}
// Constraint: TETI holds Slot u16 at 0 and Index u16 at 2, and TTEF is the u16 flags word.
TEST(RaceTintRows, OptionRowsCarryXEditOffsetsStorageAndNames) {
  const auto slot = row("RACE\\TintLayerSlot");
  EXPECT_EQ(slot.scalar.subrecord, k_teti);
  EXPECT_EQ(slot.scalar.storage, fo4::schema::ScalarStorage::u16);
  EXPECT_EQ(slot.scalar.presentation, fo4::schema::ScalarPresentation::enumeration);
  EXPECT_TRUE(slot.scalar.embedded);
  EXPECT_EQ(slot.scalar.offset, 0u);
  EXPECT_EQ(slot.scalar.names.size(), 26u);
  EXPECT_EQ(value_of(slot.scalar, "Lip Color"), 7);
  EXPECT_EQ(value_of(slot.scalar, "Beards"), 25);
  EXPECT_EQ(slot.scalar.maximum, 25.0);
  EXPECT_TRUE(slot.scalar.address.repeated);
  const auto index = row("RACE\\TintLayerIndex");
  EXPECT_EQ(index.scalar.subrecord, k_teti);
  EXPECT_EQ(index.scalar.storage, fo4::schema::ScalarStorage::u16);
  EXPECT_EQ(index.scalar.offset, 2u);
  EXPECT_TRUE(index.scalar.address.repeated);
  const auto flags = row("RACE\\TintLayerFlags");
  EXPECT_EQ(flags.scalar.subrecord, fo4::Signature::from_string("TTEF"));
  EXPECT_EQ(flags.scalar.storage, fo4::schema::ScalarStorage::u16);
  EXPECT_EQ(flags.scalar.presentation, fo4::schema::ScalarPresentation::flags);
  EXPECT_EQ(flags.scalar.payload_size, 2u);
  EXPECT_EQ(flags.scalar.names.size(), 3u);
  EXPECT_EQ(value_of(flags.scalar, "On/Off only"), 1);
  EXPECT_EQ(value_of(flags.scalar, "Chargen Detail"), 2);
  EXPECT_EQ(value_of(flags.scalar, "Takes Skin Tone"), 4);
  const auto texture = row("RACE\\TintLayerTexture");
  EXPECT_EQ(texture.scalar.subrecord, k_ttet);
  EXPECT_EQ(texture.scalar.storage, fo4::schema::ScalarStorage::zstring);
  EXPECT_FALSE(texture.scalar.embedded);
  EXPECT_TRUE(texture.scalar.address.repeated);
  const auto blend = row("RACE\\TintLayerBlendOperation");
  EXPECT_EQ(blend.scalar.subrecord, fo4::Signature::from_string("TTEB"));
  EXPECT_EQ(blend.scalar.storage, fo4::schema::ScalarStorage::u32);
  EXPECT_EQ(blend.scalar.presentation, fo4::schema::ScalarPresentation::enumeration);
  EXPECT_EQ(blend.scalar.payload_size, 4u);
  EXPECT_EQ(value_of(blend.scalar, "Hard Light"), 4);
  const auto name = row("RACE\\TintLayerName");
  EXPECT_EQ(name.scalar.subrecord, k_ttgp);
  EXPECT_EQ(name.scalar.storage, fo4::schema::ScalarStorage::zstring);
  EXPECT_TRUE(name.scalar.localized);
  EXPECT_TRUE(name.scalar.address.repeated);
  EXPECT_TRUE(fo4::schema::is_localized_field(k_race, k_ttgp));
  const auto alpha = row("RACE\\TintTemplateColorAlpha");
  EXPECT_EQ(alpha.scalar.subrecord, k_ttec);
  EXPECT_EQ(alpha.scalar.storage, fo4::schema::ScalarStorage::f32);
  EXPECT_EQ(alpha.scalar.offset, 4u);
  EXPECT_EQ(alpha.scalar.address.stride, 14u);
  EXPECT_TRUE(alpha.scalar.address.repeated);
  const auto template_index = row("RACE\\TintTemplateColorTemplateIndex");
  EXPECT_EQ(template_index.scalar.storage, fo4::schema::ScalarStorage::u16);
  EXPECT_EQ(template_index.scalar.offset, 8u);
  EXPECT_EQ(template_index.scalar.address.stride, 14u);
  const auto color_blend = row("RACE\\TintTemplateColorBlendOperation");
  EXPECT_EQ(color_blend.scalar.storage, fo4::schema::ScalarStorage::u32);
  EXPECT_EQ(color_blend.scalar.offset, 10u);
  EXPECT_EQ(color_blend.scalar.address.stride, 14u);
  const auto fallback = row("RACE\\TintLayerDefault");
  EXPECT_EQ(fallback.scalar.subrecord, fo4::Signature::from_string("TTED"));
  EXPECT_EQ(fallback.scalar.storage, fo4::schema::ScalarStorage::f32);
  EXPECT_EQ(fallback.scalar.payload_size, 4u);
  EXPECT_TRUE(fallback.scalar.address.repeated);
  const auto category = row("RACE\\TintLayerCategoryIndex");
  EXPECT_EQ(category.scalar.subrecord, k_ttge);
  EXPECT_EQ(category.scalar.storage, fo4::schema::ScalarStorage::u32);
  EXPECT_FALSE(category.scalar.embedded);
  EXPECT_TRUE(category.scalar.address.repeated);
  const auto color = link("RACE\\TintTemplateColor");
  EXPECT_EQ(color.subrecord, k_ttec);
  EXPECT_EQ(color.offset, 0u);
  EXPECT_EQ(color.address.stride, 14u);
  EXPECT_TRUE(color.address.repeated);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(color, k_clfm));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(color, k_spel));
}
// Constraint: TTEC elements are 14 bytes and a payload that is not a whole number of them is ragged.
TEST(RaceTintRows, TemplateColorsStrideFourteenBytesAndRejectRaggedPayloads) {
  auto plugin = load({{"TTGP", zstr("Skin")}, {"TETI", teti(12, 0)}, {"TTGP", zstr("Skin Tone")}, {"TTEC", concat({ttec_element(0x00000B01u, 0.25f, 3, 1),
                                             ttec_element(0x00000B02u, 0.75f, 4, 2)})}});
  EXPECT_EQ(read_index(plugin, "RACE\\TintTemplateColorAlpha", 0), "0.25");
  EXPECT_EQ(read_index(plugin, "RACE\\TintTemplateColorAlpha", 1), "0.75");
  EXPECT_EQ(read_index(plugin, "RACE\\TintTemplateColorAlpha", 2), "absent");
  EXPECT_EQ(read_index(plugin, "RACE\\TintTemplateColorTemplateIndex", 0), "3");
  EXPECT_EQ(read_index(plugin, "RACE\\TintTemplateColorTemplateIndex", 1), "4");
  EXPECT_EQ(read_index(plugin, "RACE\\TintTemplateColorBlendOperation", 1), "2");
  EXPECT_EQ(fo4::record_field_count(plugin, key(), row("RACE\\TintTemplateColorAlpha")), std::optional<std::size_t>{2});
  auto ragged = load({{"TTGP", zstr("Skin")}, {"TETI", teti(12, 0)}, {"TTGP", zstr("Skin Tone")}, {"TTEC", Bytes(20, std::byte{0})}});
  EXPECT_EQ(fo4::record_field_count(ragged, key(), row("RACE\\TintTemplateColorAlpha")), std::optional<std::size_t>{0});
  EXPECT_EQ(fo4::set_record_scalar(ragged, key(), row("RACE\\TintTemplateColorAlpha"), 0, "0.5"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto kept = fo4::read_plugin(fo4::write_plugin(ragged), "Patch.esp");
  EXPECT_EQ(payloads(kept, k_ttec), (std::vector<Bytes>{Bytes(20, std::byte{0})}));
}
// Constraint: an indexed write touches only the addressed TTEC/TTED/TETI/TTEF element or subrecord.
TEST(RaceTintRows, WritesTouchOnlyTheAddressedOption) {
  auto plugin = load({{"TTGP", zstr("Body")}, {"TETI", teti(7, 3)}, {"TTGP", zstr("Lip Color")}, {"TTEF", u16_bytes(5)}, {"TTET", zstr("Lip_n.dds")},
                      {"TTEC", concat({ttec_element(0x00000B01u, 0.25f, 3, 1), ttec_element(0x00000B02u, 0.75f, 4, 2)})}, {"TTED", f32_bytes(0.5f)},
                      {"TETI", teti(12, 4)}, {"TTGP", zstr("Skin Tone")}, {"TTEF", u16_bytes(4)}, {"TTET", zstr("Skin_n.dds")},
                      {"TTEC", concat({ttec_element(0x00000B01u, 0.125f, 5, 3)})}, {"TTED", f32_bytes(0.75f)}});
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(), row("RACE\\TintLayerSlot"), 1, "9"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(), row("RACE\\TintLayerIndex"), 0, "2"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(), row("RACE\\TintLayerFlags"), 1, "1"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(), row("RACE\\TintTemplateColorAlpha"), 1, "0.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(), row("RACE\\TintLayerDefault"), 1, "0.25"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(), link("RACE\\TintTemplateColor"), 0, fo4::FormKey::parse("000B02:Patch.esp")),
            fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key(), row("RACE\\TintLayerTexture"), 1, "Skin_b.dds"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(read_index(reread, "RACE\\TintLayerSlot", 0), "7");
  EXPECT_EQ(read_index(reread, "RACE\\TintLayerSlot", 1), "9");
  EXPECT_EQ(read_index(reread, "RACE\\TintLayerIndex", 0), "2");
  EXPECT_EQ(read_index(reread, "RACE\\TintLayerIndex", 1), "4");
  EXPECT_EQ(read_index(reread, "RACE\\TintLayerFlags", 0), "5");
  EXPECT_EQ(read_index(reread, "RACE\\TintLayerFlags", 1), "1");
  EXPECT_EQ(read_index(reread, "RACE\\TintTemplateColorAlpha", 0), "0.25");
  EXPECT_EQ(read_index(reread, "RACE\\TintTemplateColorAlpha", 1), "0.5");
  EXPECT_EQ(read_index(reread, "RACE\\TintTemplateColorTemplateIndex", 1), "4");
  EXPECT_EQ(read_index(reread, "RACE\\TintLayerDefault", 0), "0.5");
  EXPECT_EQ(read_index(reread, "RACE\\TintLayerDefault", 1), "0.25");
  const auto colors = payloads(reread, k_ttec);
  ASSERT_EQ(colors.size(), 2u);
  // Constraint: the first TTEC payload holds two elements, so it carries both edits.
  EXPECT_EQ(colors[0], (concat({ttec_element(0x00000B02u, 0.25f, 3, 1), ttec_element(0x00000B02u, 0.5f, 4, 2)})));
  EXPECT_EQ(colors[1], ttec_element(0x00000B01u, 0.125f, 5, 3));
  EXPECT_EQ(payloads(reread, k_ttet), (std::vector<Bytes>{zstr("Lip_n.dds"), zstr("Skin_b.dds")}));
}
// Constraint: a localized TTGP carries a four-byte string id, so inline writes are refused.
TEST(RaceTintRows, LocalizedNamesAreFourByteStringIds) {
  auto plugin = load({{"TTGP", u32_bytes(0x00035763u)}, {"TETI", teti(7, 3)}, {"TTGP", u32_bytes(0x00035764u)}}, 0x80);
  const auto name = row("RACE\\TintLayerName");
  EXPECT_EQ(fo4::record_field_count(plugin, key(), name), std::optional<std::size_t>{2});
  EXPECT_THROW(fo4::set_record_string(plugin, key(), name, 1, "Inline"), fo4::schema::ScalarError);
  const auto spans = fo4::subrecord_group_spans(plugin, key(), tint_group());
  ASSERT_TRUE(spans.has_value());
  EXPECT_EQ(spans->size(), 1u);
  const auto& record = race_record(plugin);
  const auto found = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& sub) { return sub.signature == k_ttgp; });
  ASSERT_NE(found, record.subrecords.end());
  const auto text = fo4::schema::read_localized_string(plugin, k_race, k_ttgp, *found);
  ASSERT_TRUE(text.id.has_value());
  EXPECT_EQ(*text.id, 0x00035763u);
}
// Constraint: TTGE is a successor, so it ends the group and a later TTGP starts a new span.
TEST(RaceTintRows, SecondGroupOptionsStayReachableAfterTheCategoryIndex) {
  auto plugin = load(two_groups());
  const auto spans = fo4::subrecord_group_spans(plugin, key(), tint_group());
  ASSERT_TRUE(spans.has_value());
  ASSERT_EQ(spans->size(), 3u);
  EXPECT_EQ(read_index(plugin, "RACE\\TintLayerSlot", 2), "9");
  EXPECT_EQ(read_index(plugin, "RACE\\TintLayerIndex", 2), "5");
  EXPECT_EQ(read_index(plugin, "RACE\\TintLayerCategoryIndex", 0), "2");
  EXPECT_EQ(read_index(plugin, "RACE\\TintLayerCategoryIndex", 1), "1");
  EXPECT_EQ(read_index(plugin, "RACE\\TintTemplateColorAlpha", 0), "0.5");
  EXPECT_EQ(read_index(plugin, "RACE\\TintLayerDefault", 0), "0.75");
  EXPECT_EQ(fo4::record_field_count(plugin, key(), row("RACE\\TintLayerName")), std::optional<std::size_t>{5});
}
}  // namespace sec_test_race_tint_rows
