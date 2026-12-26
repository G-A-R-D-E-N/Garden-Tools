#include "esm_test_helpers.hpp"
#include "fo4/checks/plugin_validation.hpp"
#include "fo4/forms/record_flags.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/schema/preflight.hpp"
#include "fo4/schema/record_flags.hpp"

namespace sec_test_wp9_race_weap_rows {
using fo4::test::esm::u16_bytes; using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes;
namespace {
constexpr std::uint32_t k_retarget_raw = 0x01000A20;
Bytes u32_words(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}
Bytes text_bytes(std::string_view text) {
  ByteWriter out;
  out.raw(text);
  return out.bytes;
}
Bytes neck_fat(float x, float y) {
  ByteWriter out;
  out.u32(0);
  out.f32(x);
  out.f32(y);
  return out.bytes;
}
void add_record(ByteWriter& out, std::string_view signature, std::uint32_t local, std::initializer_list<std::pair<std::string_view, Bytes>> subrecords,
                std::uint16_t form_version = 131) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, 0x02000000u | local, form_version);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Radicle\0", 8});
  for (const auto& [subrecord, data] : subrecords) { fo4::test::write_subrecord(out, subrecord, data); }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
ByteWriter make_plugin() {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 4, 0x900, 1.0f, 0);
  add_record(out, "RACE", 0xA01, {{"STCP", u32_bytes(0x00000A10)}, {"SPCT", u32_bytes(2)}, {"SPLO", u32_bytes(0x00000A11)}, {"SPLO", u32_bytes(0x00000A12)},
              {"BOD2", u32_bytes(7)}, {"VNAM", u32_bytes(3)}, {"APPR", u32_words({0x00000A30u, 0x00000A31u})}});
  add_record(out, "RACE", 0xA02, {{"DATA", Bytes(4)}});
  add_record(out, "RACE", 0xA03, {{"TINL", u16_bytes(5)}, {"MPGS", u32_words({7u, 9u, 11u})}, {"NNAM", neck_fat(1.0f, 2.0f)}, {"NNAM", neck_fat(3.0f, 4.0f)}});
  add_record(out, "WEAP", 0xB01, {{"DAMA", u32_words({0x00000C10u, 5u, 0x00000C11u, 9u})}});
  return out;
}
std::vector<Bytes> payloads(const fo4::Plugin& plugin, std::string_view key, std::string_view signature) {
  std::vector<Bytes> out;
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return out;
  }
  for (const auto& sub : record->subrecords) { if (sub.signature.to_string() == signature) out.push_back(sub.data); }
  return out;
}
Bytes payload(const fo4::Plugin& plugin, std::string_view key, std::string_view signature) {
  const auto all = payloads(plugin, key, signature);
  if (all.empty()) {
    ADD_FAILURE() << key << ' ' << signature;
    return {};
  }
  return all.front();
}
std::string signature_list(const fo4::Plugin& plugin, std::string_view key) {
  std::string out;
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return out;
  }
  for (std::size_t index = 0; index < record->subrecords.size(); ++index) {
    if (index != 0) out += ',';
    out += record->subrecords[index].signature.to_string();
  }
  return out;
}
std::string field_text(const fo4::Plugin& plugin, std::string_view key, std::string_view path, std::size_t index) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return {};
  }
  std::string text;
  EXPECT_EQ(fo4::read_record_field(plugin, *record, path, index, text), fo4::FieldStatus::ok) << path << ' ' << index;
  return text;
}
fo4::FieldStatus field_status(const fo4::Plugin& plugin, std::string_view key, std::string_view path, std::size_t index) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return fo4::FieldStatus::record_missing;
  }
  std::string text;
  return fo4::read_record_field(plugin, *record, path, index, text);
}
fo4::schema::FormLinkFieldDescriptor formlink_row(std::string_view record, std::string_view path) {
  const auto field = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string(record), path);
  EXPECT_TRUE(field.has_value()) << path;
  return field.value_or(fo4::schema::FormLinkFieldDescriptor{});
}
fo4::schema::ScalarFieldDescriptor scalar_row(std::string_view record, std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string(record), path);
  EXPECT_TRUE(field.has_value()) << path;
  return field.value_or(fo4::schema::ScalarFieldDescriptor{});
}
fo4::schema::FormLinkListDescriptor list_row(std::string_view record, std::string_view path) {
  const auto descriptor = fo4::schema::formlink_list_descriptor(fo4::Signature::from_string(record), path);
  if (!descriptor) throw std::invalid_argument("unknown FormLink list row " + std::string(path));
  return *descriptor;
}
}  // namespace
TEST(WP9RaceWeapRows, NewRowsMatchXEditShape) {
  const auto animation = formlink_row("RACE", "RACE\\AnimationSound");
  EXPECT_EQ(animation.subrecord, fo4::Signature::from_string("STCP"));
  EXPECT_FALSE(animation.nullable);
  EXPECT_EQ(animation.payload_sizes[0], 4u);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(animation, fo4::Signature::from_string("STAG")));
  const auto effects = formlink_row("RACE", "RACE\\ActorEffects");
  EXPECT_EQ(effects.subrecord, fo4::Signature::from_string("SPLO"));
  EXPECT_TRUE(effects.address.repeated);
  EXPECT_FALSE(effects.nullable);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(effects, fo4::Signature::from_string("SPEL")));
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(effects, fo4::Signature::from_string("LVSP")));
  const auto flags = scalar_row("RACE", "RACE\\FirstPersonFlags");
  EXPECT_EQ(flags.scalar.subrecord, fo4::Signature::from_string("BOD2"));
  EXPECT_EQ(flags.scalar.storage, fo4::schema::ScalarStorage::u32);
  EXPECT_FALSE(flags.scalar.embedded);
  const auto equipment = scalar_row("RACE", "RACE\\EquipmentFlags");
  EXPECT_EQ(equipment.scalar.subrecord, fo4::Signature::from_string("VNAM"));
  EXPECT_EQ(equipment.scalar.storage, fo4::schema::ScalarStorage::u32);
  EXPECT_FALSE(equipment.scalar.embedded);
  const auto appr = list_row("RACE", "RACE\\AttachParentSlots");
  EXPECT_EQ(appr.storage, fo4::schema::FormLinkListStorage::packed_array);
  EXPECT_EQ(appr.subrecord, fo4::Signature::from_string("APPR"));
  EXPECT_FALSE(appr.nullable);
  const auto damage_type = formlink_row("WEAP", "WEAP\\DamageType");
  EXPECT_EQ(damage_type.subrecord, fo4::Signature::from_string("DAMA"));
  EXPECT_EQ(damage_type.offset, 0u);
  EXPECT_EQ(damage_type.address.stride, 8u);
  EXPECT_FALSE(damage_type.nullable);
  EXPECT_EQ(damage_type.max_form_version, 152u);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(damage_type, fo4::Signature::from_string("DMGT")));
  const auto damage_amount = scalar_row("WEAP", "WEAP\\DamageAmount");
  EXPECT_EQ(damage_amount.scalar.subrecord, fo4::Signature::from_string("DAMA"));
  EXPECT_EQ(damage_amount.scalar.storage, fo4::schema::ScalarStorage::u32);
  EXPECT_EQ(damage_amount.scalar.offset, 4u);
  EXPECT_EQ(damage_amount.scalar.address.stride, 8u);
  EXPECT_EQ(damage_amount.scalar.max_form_version, 152u);
  const auto curve_type = formlink_row("WEAP", "WEAP\\DamageTypeWithCurve");
  EXPECT_EQ(curve_type.subrecord, fo4::Signature::from_string("DAMA"));
  EXPECT_EQ(curve_type.offset, 0u);
  EXPECT_EQ(curve_type.address.stride, 12u);
  EXPECT_EQ(curve_type.min_form_version, 152u);
  EXPECT_EQ(curve_type.max_form_version, 0u);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(curve_type, fo4::Signature::from_string("DMGT")));
  const auto curve_table = formlink_row("WEAP", "WEAP\\DamageCurveTable");
  EXPECT_EQ(curve_table.offset, 8u);
  EXPECT_EQ(curve_table.address.stride, 12u);
  EXPECT_EQ(curve_table.min_form_version, 152u);
  EXPECT_TRUE(curve_table.nullable);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(curve_table, fo4::Signature::from_string("CURV")));
  const auto curve_amount = scalar_row("WEAP", "WEAP\\DamageAmountWithCurve");
  EXPECT_EQ(curve_amount.scalar.subrecord, fo4::Signature::from_string("DAMA"));
  EXPECT_EQ(curve_amount.scalar.offset, 4u);
  EXPECT_EQ(curve_amount.scalar.address.stride, 12u);
  EXPECT_EQ(curve_amount.scalar.min_form_version, 152u);
  EXPECT_EQ(curve_amount.scalar.max_form_version, 0u);
}
TEST(WP9RaceWeapRows, RaceRowsReadAndWriteTheirSubrecords) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000A01:Patch.esp");
  const auto target = fo4::FormKey::parse("000A20:Objects.esp");
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, formlink_row("RACE", "RACE\\AnimationSound"), target), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, formlink_row("RACE", "RACE\\ActorEffects"), 1, target), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("RACE", "RACE\\FirstPersonFlags"), 0, "12"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("RACE", "RACE\\EquipmentFlags"), 0, "5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element( plugin, key, list_row("RACE", "RACE\\AttachParentSlots"), 1, target),
            fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const std::vector<Bytes> spells = {u32_bytes(0x00000A11u), u32_bytes(k_retarget_raw)};
  const Bytes appr = u32_words({0x00000A30u, k_retarget_raw});
  EXPECT_EQ(payload(reread, "000A01:Patch.esp", "STCP"), u32_bytes(k_retarget_raw));
  EXPECT_EQ(payloads(reread, "000A01:Patch.esp", "SPLO"), spells);
  EXPECT_EQ(payload(reread, "000A01:Patch.esp", "SPCT"), u32_bytes(2));
  EXPECT_EQ(payload(reread, "000A01:Patch.esp", "BOD2"), u32_bytes(12));
  EXPECT_EQ(payload(reread, "000A01:Patch.esp", "VNAM"), u32_bytes(5));
  EXPECT_EQ(payload(reread, "000A01:Patch.esp", "APPR"), appr);
}
TEST(WP9RaceWeapRows, AttachParentSlotsInsertIntoAbsentListAnchorsAfterEdid) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto descriptor = list_row("RACE", "RACE\\AttachParentSlots");
  const auto key = fo4::FormKey::parse("000A02:Patch.esp");
  const auto target = fo4::FormKey::parse("000A20:Objects.esp");
  const auto updated = fo4::schema::FormLinkListMutationStatus::updated;
  const std::string authored = "EDID,APPR,DATA";
  const std::string emptied = "EDID,DATA";
  const Bytes one = u32_words({k_retarget_raw});
  EXPECT_EQ(fo4::schema::record_formlink_list_size(plugin, key, descriptor), 0u);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, key, descriptor, 0, target), updated);
  EXPECT_EQ(signature_list(plugin, "000A02:Patch.esp"), authored);
  EXPECT_EQ(payload(plugin, "000A02:Patch.esp", "APPR"), one);
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, key, descriptor, 0), updated);
  EXPECT_EQ(signature_list(plugin, "000A02:Patch.esp"), emptied);
}
TEST(WP9RaceWeapRows, DamaEntryOneValueAndLinkReadAndWrite) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000B01:Patch.esp");
  const auto target = fo4::FormKey::parse("000A20:Objects.esp");
  EXPECT_EQ(field_text(plugin, "000B01:Patch.esp", "WEAP\\DamageAmount", 0), "5");
  EXPECT_EQ(field_text(plugin, "000B01:Patch.esp", "WEAP\\DamageAmount", 1), "9");
  EXPECT_EQ(field_text(plugin, "000B01:Patch.esp", "WEAP\\DamageType", 0), "000C10:Fallout4.esm");
  EXPECT_EQ(field_status(plugin, "000B01:Patch.esp", "WEAP\\DamageType", 2), fo4::FieldStatus::occurrence_missing);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, formlink_row("WEAP", "WEAP\\DamageType"), 0, target), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("WEAP", "WEAP\\DamageAmount"), 0, "42"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const Bytes expected = u32_words({k_retarget_raw, 42u, 0x00000C11u, 9u});
  EXPECT_EQ(payload(reread, "000B01:Patch.esp", "DAMA"), expected);
  EXPECT_EQ(field_text(reread, "000B01:Patch.esp", "WEAP\\DamageType", 0), target.to_string());
  EXPECT_EQ(field_text(reread, "000B01:Patch.esp", "WEAP\\DamageAmount", 0), "42");
  EXPECT_EQ(field_text(reread, "000B01:Patch.esp", "WEAP\\DamageType", 1), "000C11:Fallout4.esm");
  EXPECT_EQ(field_text(reread, "000B01:Patch.esp", "WEAP\\DamageAmount", 1), "9");
}
TEST(WP9RaceWeapRows, DamaSecondEntryIsRowedAtFormVersion131) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000B01:Patch.esp");
  const auto target = fo4::FormKey::parse("000A20:Objects.esp");
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("WEAP", "WEAP\\DamageAmount"), 1, "77"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, formlink_row("WEAP", "WEAP\\DamageType"), 1, target), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const Bytes expected = u32_words({0x00000C10u, 5u, k_retarget_raw, 77u});
  EXPECT_EQ(payload(reread, "000B01:Patch.esp", "DAMA"), expected);
  EXPECT_EQ(field_text(reread, "000B01:Patch.esp", "WEAP\\DamageType", 1), target.to_string());
  EXPECT_EQ(field_text(reread, "000B01:Patch.esp", "WEAP\\DamageAmount", 1), "77");
}
TEST(WP9RaceWeapRows, DamaTwelveByteEntriesAreHiddenFromTheEightByteRows) {
  auto out = make_plugin();
  add_record(out, "WEAP", 0xB02, {{"DAMA", u32_words({0x00000C10u, 5u, 0x00000C12u, 0x00000C11u, 9u, 0x00000C12u})}}, 152);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000B02:Patch.esp");
  const auto target = fo4::FormKey::parse("000A20:Objects.esp");
  const Bytes before = payload(plugin, "000B02:Patch.esp", "DAMA");
  ASSERT_EQ(before.size(), 24u);
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  const auto amount = scalar_row("WEAP", "WEAP\\DamageAmount").scalar;
  const auto amount_slots = fo4::schema::resolve_field_slots( *record, fo4::schema::scalar_field_shape(amount), amount.address);
  const auto type = formlink_row("WEAP", "WEAP\\DamageType");
  const fo4::schema::FieldShape type_shape{.subrecord = type.subrecord, .offset = type.offset, .width = sizeof(std::uint32_t),
                                           .max_form_version = type.max_form_version};
  const auto type_slots = fo4::schema::resolve_field_slots(*record, type_shape, type.address);
  ASSERT_EQ(amount_slots.slots.size(), 3u);
  ASSERT_EQ(type_slots.slots.size(), 3u);
  for (const auto& slot : amount_slots.slots) EXPECT_FALSE(slot.valid);
  for (const auto& slot : type_slots.slots) EXPECT_FALSE(slot.valid);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("WEAP", "WEAP\\DamageAmount"), 0, "42"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("WEAP", "WEAP\\DamageAmount"), 1, "42"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, formlink_row("WEAP", "WEAP\\DamageType"), 0, target),
            fo4::FormLinkFieldMutationStatus::subrecord_missing);
  EXPECT_EQ(payload(plugin, "000B02:Patch.esp", "DAMA"), before);
}
TEST(WP9RaceWeapRows, FormVersion152DamaCurvSlotIsTheCurveTableRowNotTheDamageType) {
  auto out = make_plugin();
  add_record(out, "CURV", 0xC12, {});
  add_record(out, "WEAP", 0xB03, {{"DAMA", u32_words({0x00000C10u, 5u, 0x02000C12u, 0x00000C11u, 9u, 0x02000C12u})}}, 152);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000B03:Patch.esp");
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  const auto fields = fo4::schema::formlink_fields(fo4::Signature::from_string("WEAP"));
  const auto dama = fo4::Signature::from_string("DAMA");
  const auto at_dmgt = fo4::schema::formlink_field_at(fields, *record, dama, 0, 0);
  const auto at_curv = fo4::schema::formlink_field_at(fields, *record, dama, 0, 8);
  ASSERT_TRUE(at_dmgt.has_value());
  ASSERT_TRUE(at_curv.has_value());
  EXPECT_EQ(at_dmgt->path, "WEAP\\DamageTypeWithCurve");
  EXPECT_EQ(at_curv->path, "WEAP\\DamageCurveTable");
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(*at_curv, fo4::Signature::from_string("DMGT")));
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(*at_curv, fo4::Signature::from_string("CURV")));
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = fo4::check_load_order(load_order);
  std::size_t wrong_type = 0;
  for (const auto& finding : findings) { if (finding.code == fo4::CheckCode::wrong_target_type && finding.record == key) ++wrong_type; }
  EXPECT_EQ(wrong_type, 0u);
}
TEST(WP9RaceWeapRows, TwelveByteDamaEntriesReadAndWriteThroughTheCurveRows) {
  auto out = make_plugin();
  add_record(out, "CURV", 0xC12, {});
  add_record(out, "WEAP", 0xB04, {{"DAMA", u32_words({0x00000C10u, 5u, 0x02000C12u, 0x00000C11u, 9u, 0u})}}, 152);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000B04:Patch.esp");
  const auto target = fo4::FormKey::parse("000A20:Objects.esp");
  const std::string_view text_key = "000B04:Patch.esp";
  EXPECT_EQ(field_text(plugin, text_key, "WEAP\\DamageTypeWithCurve", 0), "000C10:Fallout4.esm");
  EXPECT_EQ(field_text(plugin, text_key, "WEAP\\DamageAmountWithCurve", 0), "5");
  EXPECT_EQ(field_text(plugin, text_key, "WEAP\\DamageCurveTable", 0), "000C12:Patch.esp");
  EXPECT_EQ(field_text(plugin, text_key, "WEAP\\DamageTypeWithCurve", 1), "000C11:Fallout4.esm");
  EXPECT_EQ(field_text(plugin, text_key, "WEAP\\DamageAmountWithCurve", 1), "9");
  EXPECT_EQ(field_text(plugin, text_key, "WEAP\\DamageCurveTable", 1), "");
  EXPECT_EQ(field_status(plugin, text_key, "WEAP\\DamageTypeWithCurve", 2), fo4::FieldStatus::occurrence_missing);
  EXPECT_EQ(field_status(plugin, text_key, "WEAP\\DamageType", 0), fo4::FieldStatus::occurrence_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("WEAP", "WEAP\\DamageAmountWithCurve"), 1, "77"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, formlink_row("WEAP", "WEAP\\DamageCurveTable"), 1, target), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, formlink_row("WEAP", "WEAP\\DamageTypeWithCurve"), 0, target),
            fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar_row("WEAP", "WEAP\\DamageAmount"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const Bytes expected = u32_words({k_retarget_raw, 5u, 0x02000C12u, 0x00000C11u, 77u, k_retarget_raw});
  EXPECT_EQ(payload(reread, text_key, "DAMA"), expected);
}
TEST(WP9RaceWeapRows, MorphTintAndNeckFatRowsReadAndWrite) {
  const auto tint = scalar_row("RACE", "RACE\\TotalTintCount");
  EXPECT_EQ(tint.scalar.subrecord, fo4::Signature::from_string("TINL"));
  EXPECT_EQ(tint.scalar.storage, fo4::schema::ScalarStorage::u16);
  EXPECT_FALSE(tint.scalar.embedded);
  EXPECT_FALSE(tint.scalar.address.repeated);
  const auto sliders = scalar_row("RACE", "RACE\\MorphGroupSliders");
  EXPECT_EQ(sliders.scalar.subrecord, fo4::Signature::from_string("MPGS"));
  EXPECT_EQ(sliders.scalar.storage, fo4::schema::ScalarStorage::u32);
  EXPECT_EQ(sliders.scalar.address.stride, 4u);
  const auto fat_x = scalar_row("RACE", "RACE\\NeckFatAdjustmentsScaleX");
  const auto fat_y = scalar_row("RACE", "RACE\\NeckFatAdjustmentsScaleY");
  EXPECT_EQ(fat_x.scalar.subrecord, fo4::Signature::from_string("NNAM"));
  EXPECT_EQ(fat_x.scalar.storage, fo4::schema::ScalarStorage::f32);
  EXPECT_EQ(fat_x.scalar.offset, 4u);
  EXPECT_EQ(fat_x.scalar.payload_size, 12u);
  EXPECT_TRUE(fat_x.scalar.address.repeated);
  EXPECT_EQ(fat_y.scalar.offset, 8u);
  EXPECT_EQ(fat_y.scalar.payload_size, 12u);
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000A03:Patch.esp");
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  const auto slots = [record](const fo4::schema::ScalarFieldDescriptor& field) {
    return fo4::schema::resolve_field_slots( *record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
  };
  EXPECT_EQ(slots(sliders).slots.size(), 3u);
  EXPECT_EQ(slots(fat_x).slots.size(), 2u);
  EXPECT_EQ(slots(tint).slots.size(), 1u);
  const auto updated = fo4::ScalarMutationStatus::updated;
  const auto missing = fo4::ScalarMutationStatus::subrecord_missing;
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, tint, 0, "6"), updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, sliders, 1, "13"), updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, fat_x, 1, "4.5"), updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, fat_y, 0, "-2"), updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, "000A03:Patch.esp", "TINL"), u16_bytes(6));
  EXPECT_EQ(payload(reread, "000A03:Patch.esp", "MPGS"), u32_words({7u, 13u, 11u}));
  const std::vector<Bytes> necks = payloads(reread, "000A03:Patch.esp", "NNAM");
  ASSERT_EQ(necks.size(), 2u);
  EXPECT_EQ(necks[0], neck_fat(1.0f, -2.0f));
  EXPECT_EQ(necks[1], neck_fat(4.5f, 4.0f));
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, tint, 1, "1"), missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, sliders, 3, "1"), missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, fat_x, 2, "1"), missing);
  auto wrong = make_plugin();
  add_record(wrong, "RACE", 0xA04, {{"NNAM", Bytes(8)}});
  auto truncated = fo4::read_plugin(wrong.bytes, "Patch.esp");
  EXPECT_EQ( fo4::set_record_scalar(truncated, fo4::FormKey::parse("000A04:Patch.esp"), fat_x, 0, "1"), missing);
}
TEST(WP9RaceWeapRows, MovementTypeNamesAreFourByteNames) {
  const auto names = scalar_row("RACE", "RACE\\MovementTypeNames");
  EXPECT_EQ(names.scalar.subrecord, fo4::Signature::from_string("MTNM"));
  EXPECT_EQ(names.scalar.storage, fo4::schema::ScalarStorage::fixed_string);
  EXPECT_EQ(names.scalar.payload_size, 4u);
  EXPECT_EQ(names.scalar.offset, 0u);
  EXPECT_FALSE(names.scalar.embedded);
  EXPECT_TRUE(names.scalar.address.repeated);
  auto out = make_plugin();
  add_record(out, "RACE", 0xA05, {{"MTNM", text_bytes("WALK")}, {"MTNM", text_bytes("RUN1")}, {"MTNM", text_bytes("SWIM")}});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000A05:Patch.esp");
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  const auto slots = fo4::schema::resolve_field_slots( *record, fo4::schema::scalar_field_shape(names.scalar), names.scalar.address);
  ASSERT_EQ(slots.slots.size(), 3u);
  const std::string expected[] = {"WALK", "RUN1", "SWIM"};
  for (std::size_t index = 0; index < 3; ++index) {
    ASSERT_TRUE(slots.slots[index].valid) << index;
    const auto bytes = fo4::schema::scalar_slot_bytes( record->subrecords[slots.slots[index].subrecord].data, slots.slots[index], names.scalar);
    EXPECT_EQ(fo4::schema::decode_scalar(bytes, names.scalar), expected[index]);
  }
  EXPECT_EQ(fo4::set_record_string(plugin, key, names, 1, "FLY1"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const std::vector<Bytes> written = {text_bytes("WALK"), text_bytes("FLY1"), text_bytes("SWIM")};
  EXPECT_EQ(payloads(reread, "000A05:Patch.esp", "MTNM"), written);
}
TEST(WP9RaceWeapRows, MovementTypeNamesRefuseAnotherWidth) {
  const auto names = scalar_row("RACE", "RACE\\MovementTypeNames");
  auto out = make_plugin();
  add_record(out, "RACE", 0xA06, {{"MTNM", text_bytes("WAL")}});
  add_record(out, "RACE", 0xA07, {{"MTNM", text_bytes("WALKS")}});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto short_key = fo4::FormKey::parse("000A06:Patch.esp");
  const auto long_key = fo4::FormKey::parse("000A07:Patch.esp");
  EXPECT_THROW(fo4::record_field_count(plugin, short_key, "RACE\\MovementTypeNames"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::record_field_count(plugin, long_key, "RACE\\MovementTypeNames"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_string(plugin, short_key, names, 0, "WALK"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_string(plugin, long_key, names, 0, "WALK"), fo4::schema::ScalarError);
  auto writable = make_plugin();
  add_record(writable, "RACE", 0xA08, {{"MTNM", text_bytes("WALK")}});
  auto editable = fo4::read_plugin(writable.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000A08:Patch.esp");
  EXPECT_THROW(fo4::set_record_string(editable, key, names, 0, "WALKS"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_string(editable, key, names, 0, "WAL"), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::set_record_string(editable, key, names, 0, "WALK"), fo4::ScalarMutationStatus::unchanged);
  EXPECT_EQ(payload(editable, "000A08:Patch.esp", "MTNM"), text_bytes("WALK"));
}
TEST(WP9RaceWeapRows, ZstringRowsKeepTheTerminatorRule) {
  const auto lod = scalar_row("STAT", "STAT\\DistantLodLevel0").scalar;
  EXPECT_THROW(fo4::schema::scalar_field_bytes(Bytes(260, std::byte{0x61}), lod), fo4::schema::ScalarError);
}
TEST(WP9RaceWeapRows, OnlyTheFirstMorphGroupSlidersRowIsAddressed) {
  auto out = make_plugin();
  add_record(out, "RACE", 0xA05, {{"MPGN", u32_bytes(1)}, {"MPGS", u32_words({7u, 9u, 11u})}, {"MPGN", u32_bytes(2)}, {"MPGS", u32_words({20u, 21u, 22u})}});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000A05:Patch.esp"));
  ASSERT_NE(record, nullptr);
  for (const auto& issue : fo4::schema::preflight_record(*record)) { EXPECT_NE(issue.code, "duplicate_scalar_subrecord") << issue.path; }
  const auto sliders = scalar_row("RACE", "RACE\\MorphGroupSliders");
  const auto resolved = fo4::schema::resolve_field_slots( *record, fo4::schema::scalar_field_shape(sliders.scalar), sliders.scalar.address);
  ASSERT_EQ(resolved.slots.size(), 3u);
  const auto first = resolved.slots.front();
  EXPECT_EQ(first.subrecord, 2u);
  const auto bytes = fo4::schema::scalar_slot_bytes(record->subrecords[first.subrecord].data, first, sliders.scalar);
  EXPECT_EQ(fo4::schema::decode_scalar(bytes, sliders.scalar), "7");
}
}  // namespace sec_test_wp9_race_weap_rows

namespace sec_test_small_group_gap_rows {
using fo4::test::esm::u32_bytes; using fo4::test::esm::reparse; using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter;
namespace {
using fo4::Signature;
constexpr std::string_view k_key = "000800:Patch.esp";
Bytes zstr(std::string_view text) {
  ByteWriter out;
  out.raw(text);
  out.u8(0);
  return out.bytes;
}
std::uint32_t read_u32(const Bytes& data, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) { value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset + i])) << (8 * i); }
  return value;
}
void write_record(ByteWriter& out, std::string_view signature, std::uint32_t form_id, std::initializer_list<std::pair<std::string_view, Bytes>> subrecords,
                  std::uint32_t flags = 0) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, flags, form_id);
  for (const auto& [name, data] : subrecords) fo4::test::write_subrecord(out, name, data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
fo4::Plugin make_plugin(std::string_view signature, std::initializer_list<std::pair<std::string_view, Bytes>> subrecords, std::uint32_t form_id = 0x000800,
                        std::string_view target_signature = {}, std::uint32_t flags = 0) {
  ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {});
  write_record(out, signature, form_id, subrecords, flags);
  if (!target_signature.empty()) write_record(out, target_signature, 0x000901, {});
  return fo4::read_plugin(out.bytes, "Patch.esp");
}
fo4::schema::ScalarFieldDescriptor scalar(std::string_view path) { return fo4::schema::scalar_field_descriptor(path).value(); }
fo4::schema::FormLinkFieldDescriptor link(std::string_view path) { return fo4::schema::formlink_field_descriptor(path).value(); }
const Bytes* payload_of(const fo4::Plugin& plugin, Signature signature, std::size_t index = 0) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_key));
  if (record == nullptr) return nullptr;
  std::size_t seen = 0;
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature != signature) continue;
    if (seen++ == index) return &subrecord.data;
  }
  return nullptr;
}
std::vector<std::string> signatures_of(const fo4::Plugin& plugin) {
  std::vector<std::string> out;
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_key));
  if (record == nullptr) return out;
  for (const auto& subrecord : record->subrecords) out.push_back(subrecord.signature.to_string());
  return out;
}
std::string read_scalar(const fo4::Plugin& plugin, std::string_view path, std::size_t index = 0) {
  const auto field = scalar(path);
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_key));
  if (record == nullptr) return "absent";
  const auto resolved = fo4::schema::resolve_field_slots( *record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
  if (index >= resolved.slots.size() || !resolved.slots[index].valid) return "absent";
  const auto slot = resolved.slots[index];
  return fo4::schema::decode_scalar( fo4::schema::scalar_slot_bytes(record->subrecords[slot.subrecord].data, slot, field.scalar), field.scalar);
}
}  // namespace
TEST(SmallGroupGapRows, QustNextQuestRowKeepsTheLogEntryLinkAddressable) {
  const auto next = link("QUST\\NextQuest");
  EXPECT_EQ(next.subrecord.to_string(), "NAM0");
  EXPECT_EQ(next.offset, 0u);
  EXPECT_TRUE(next.address.repeated);
  EXPECT_FALSE(next.nullable);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(next, Signature::from_string("QUST")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(next, Signature::from_string("INFO")));
  auto plugin = make_plugin("QUST", {{"EDID", zstr("RadicleQuest")}, {"NAM0", u32_bytes(0x000900)}}, 0x000800, "QUST");
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, fo4::FormKey::parse(k_key), next, 0, fo4::FormKey::parse("000901:Patch.esp")),
            fo4::FormLinkFieldMutationStatus::updated);
  const auto after = reparse(plugin);
  const auto* nam0 = payload_of(after, Signature::from_string("NAM0"));
  ASSERT_NE(nam0, nullptr);
  ASSERT_EQ(nam0->size(), 4u);
  EXPECT_EQ(read_u32(*nam0, 0), 0x000901u);
}
TEST(SmallGroupGapRows, RaceModelInfoRowsSplitModtPerGender) {
  const auto record = Signature::from_string("RACE");
  const auto check = [&](std::string_view prefix, std::size_t occurrence) {
    const auto descriptor = [&](std::string_view name) {
      return fo4::schema::counted_array_descriptor( record, std::string("RACE\\") + std::string(prefix) + std::string(name));
    };
    const auto textures = descriptor("ModelInfoTextures");
    ASSERT_TRUE(textures.has_value()) << prefix;
    EXPECT_EQ(textures->subrecord.to_string(), "MODT");
    EXPECT_EQ(textures->stride, 12u);
    EXPECT_EQ(textures->count_word, 0u);
    EXPECT_EQ(textures->segment_index, 0u);
    EXPECT_EQ(textures->segment_count, 3u);
    EXPECT_TRUE(textures->has_subrecord_occurrence);
    EXPECT_EQ(textures->subrecord_occurrence, occurrence);
    const auto addons = descriptor("ModelInfoAddonNodes");
    ASSERT_TRUE(addons.has_value()) << prefix;
    EXPECT_EQ(addons->stride, 4u);
    EXPECT_EQ(addons->count_word, 1u);
    EXPECT_EQ(addons->subrecord_occurrence, occurrence);
    const auto materials = descriptor("ModelInfoMaterials");
    ASSERT_TRUE(materials.has_value()) << prefix;
    EXPECT_EQ(materials->stride, 12u);
    EXPECT_EQ(materials->count_word, 3u);
    EXPECT_EQ(materials->subrecord_occurrence, occurrence);
    const auto hash = scalar(std::string("RACE\\") + std::string(prefix) + "ModelInfoTextureFileHash");
    EXPECT_EQ(hash.scalar.subrecord.to_string(), "MODT");
    EXPECT_EQ(hash.scalar.offset, 0u);
    EXPECT_TRUE(hash.scalar.address.has_subrecord_occurrence);
    EXPECT_EQ(hash.scalar.address.subrecord_occurrence, occurrence);
  };
  check("Male", 0);
  check("Female", 1);
  // Regression: two MODT payloads with different counts. The female rows must read only the
  // second payload, and writing a female entry must leave the male payload byte-identical.
  const auto modt = [](std::uint32_t textures, std::uint32_t addons, std::uint32_t materials, std::uint32_t seed) {
    ByteWriter out;
    out.u32(4);  // counter words that follow (the legacy MODT header)
    out.u32(textures);
    out.u32(addons);
    out.u32(0);
    out.u32(materials);
    for (std::uint32_t i = 0; i < textures; ++i) {
      out.u32(seed + i);
      out.u32(0x7478742E);  // ".txt"
      out.u32(seed + 100 + i);
    }
    for (std::uint32_t i = 0; i < addons; ++i) out.u32(seed + 200 + i);
    for (std::uint32_t i = 0; i < materials; ++i) {
      out.u32(seed + 300 + i);
      out.u32(0x6C74616D);  // "matl"
      out.u32(seed + 400 + i);
    }
    return out.bytes;
  };
  auto plugin = make_plugin("RACE", {{"EDID", zstr("RadicleRace")}, {"MODT", modt(1, 1, 1, 0x1000)}, {"MODT", modt(2, 0, 0, 0x2000)}});
  EXPECT_EQ(read_scalar(plugin, "RACE\\MaleModelInfoTextureFileHash", 0), "4096");
  EXPECT_EQ(read_scalar(plugin, "RACE\\FemaleModelInfoTextureFileHash", 0), "8192");
  EXPECT_EQ(read_scalar(plugin, "RACE\\FemaleModelInfoTextureFileHash", 1), "8193");
  EXPECT_EQ(read_scalar(plugin, "RACE\\FemaleModelInfoTextureFileHash", 2), "absent");
  EXPECT_EQ(read_scalar(plugin, "RACE\\MaleModelInfoAddonNode", 0), "4296");
  EXPECT_EQ(read_scalar(plugin, "RACE\\FemaleModelInfoAddonNode", 0), "absent");
  EXPECT_EQ(read_scalar(plugin, "RACE\\MaleModelInfoMaterialFileHash", 0), "4396");
  EXPECT_EQ(read_scalar(plugin, "RACE\\FemaleModelInfoMaterialFileHash", 0), "absent");
  const auto female_hash = scalar("RACE\\FemaleModelInfoTextureFileHash");
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse(k_key), female_hash, 0, "99"), fo4::ScalarMutationStatus::updated);
  const auto after = reparse(plugin);
  EXPECT_EQ(read_scalar(after, "RACE\\FemaleModelInfoTextureFileHash", 0), "99");
  EXPECT_EQ(read_scalar(after, "RACE\\MaleModelInfoTextureFileHash", 0), "4096");
  const auto* male = payload_of(after, Signature::from_string("MODT"), 0);
  const auto* female = payload_of(after, Signature::from_string("MODT"), 1);
  ASSERT_NE(male, nullptr);
  ASSERT_NE(female, nullptr);
  ASSERT_EQ(male->size(), 20u + 12u + 4u + 12u);
  ASSERT_EQ(female->size(), 20u + 2u * 12u);
  EXPECT_EQ(read_u32(*male, 20), 0x1000u);
  EXPECT_EQ(read_u32(*female, 20), 99u);
  EXPECT_EQ(read_u32(*female, 32), 0x2001u);  // second female texture, untouched
  EXPECT_EQ(read_u32(*female, 4), 2u);        // textures counter
  EXPECT_EQ(read_u32(*female, 8), 0u);        // addon node counter
}
TEST(SmallGroupGapRows, RaceBoneDataRowsCoverBothMarkerArms) {
  const auto bsmp = scalar("RACE\\BoneScaleMarker");
  EXPECT_EQ(bsmp.scalar.subrecord.to_string(), "BSMP");
  EXPECT_TRUE(bsmp.scalar.address.repeated);
  EXPECT_EQ(bsmp.scalar.storage, fo4::schema::ScalarStorage::u32);
  const auto bmmp = scalar("RACE\\MorphBoneMarker");
  EXPECT_EQ(bmmp.scalar.subrecord.to_string(), "BMMP");
  EXPECT_TRUE(bmmp.scalar.address.repeated);
  EXPECT_EQ(bmmp.scalar.storage, fo4::schema::ScalarStorage::u32);
  const auto bone = scalar("RACE\\BoneName");
  EXPECT_EQ(bone.scalar.storage, fo4::schema::ScalarStorage::zstring);
  EXPECT_EQ(bone.scalar.subrecord.to_string(), "BSMB");
  EXPECT_TRUE(bone.scalar.address.repeated);
  const auto delta = scalar("RACE\\BoneScaleDelta");
  EXPECT_EQ(delta.scalar.subrecord.to_string(), "BSMS");
  EXPECT_EQ(delta.scalar.storage, fo4::schema::ScalarStorage::bytes);
  EXPECT_TRUE(delta.scalar.address.repeated);
  auto plugin = make_plugin("RACE", {{"EDID", zstr("RadicleRace")}, {"BSMP", u32_bytes(6)}, {"BMMP", u32_bytes(4)}});
  EXPECT_EQ(read_scalar(plugin, "RACE\\BoneScaleMarker", 0), "6");
  EXPECT_EQ(read_scalar(plugin, "RACE\\MorphBoneMarker", 0), "4");
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse(k_key), bsmp, 0, "1"), fo4::ScalarMutationStatus::updated);
  const auto after = reparse(plugin);
  const auto* bsmp_payload = payload_of(after, Signature::from_string("BSMP"));
  ASSERT_NE(bsmp_payload, nullptr);
  EXPECT_EQ(read_u32(*bsmp_payload, 0), 1u);
}
TEST(SmallGroupGapRows, RefrEmptyMarkerRowExposesTheZeroByteMarker) {
  const auto marker = scalar("REFR\\EmptyMarker");
  EXPECT_EQ(marker.scalar.subrecord.to_string(), "XMRK");
  EXPECT_EQ(marker.scalar.storage, fo4::schema::ScalarStorage::bytes);
  EXPECT_EQ(marker.scalar.minimum_payload_size, 0u);
  auto plugin = make_plugin("REFR", {{"NAME", u32_bytes(0x000900)}, {"XMRK", Bytes{}}});
  EXPECT_EQ(read_scalar(plugin, "REFR\\EmptyMarker"), "");
  auto nonempty = make_plugin("REFR", {{"XMRK", Bytes{std::byte{0xAB}, std::byte{0xCD}}}});
  EXPECT_EQ(read_scalar(nonempty, "REFR\\EmptyMarker"), "abcd");
  EXPECT_EQ(fo4::set_record_scalar(nonempty, fo4::FormKey::parse(k_key), marker, 0, ""), fo4::ScalarMutationStatus::updated);
  const auto after = reparse(nonempty);
  const auto* xmrk = payload_of(after, Signature::from_string("XMRK"));
  ASSERT_NE(xmrk, nullptr);
  EXPECT_TRUE(xmrk->empty()) << "clearing the marker must leave a zero-byte XMRK";
}
TEST(SmallGroupGapRows, CellOpaqueAndXcriHeaderRowsAreAddressed) {
  const auto max_height = scalar("CELL\\MaxHeightData");
  EXPECT_EQ(max_height.scalar.subrecord.to_string(), "MHDT");
  EXPECT_EQ(max_height.scalar.storage, fo4::schema::ScalarStorage::bytes);
  const auto unknown = scalar("CELL\\UnknownData");
  EXPECT_EQ(unknown.scalar.subrecord.to_string(), "TVDT");
  EXPECT_EQ(unknown.scalar.storage, fo4::schema::ScalarStorage::bytes);
  const auto meshes = scalar("CELL\\CombinedMeshCount");
  EXPECT_EQ(meshes.scalar.subrecord.to_string(), "XCRI");
  EXPECT_EQ(meshes.scalar.offset, 0u);
  EXPECT_EQ(meshes.scalar.storage, fo4::schema::ScalarStorage::u32);
  EXPECT_EQ(meshes.scalar.minimum_payload_size, 8u);
  const auto words = scalar("CELL\\CombinedReferenceWordCount");
  EXPECT_EQ(words.scalar.offset, 4u);
  EXPECT_EQ(words.scalar.minimum_payload_size, 8u);
  ByteWriter xcri;
  xcri.u32(3);
  xcri.u32(9);
  auto plugin = make_plugin("CELL", {{"DATA", Bytes(2, std::byte{0})}, {"XCRI", xcri.bytes}, {"TVDT", Bytes{std::byte{0x11}, std::byte{0x22}}}});
  EXPECT_EQ(read_scalar(plugin, "CELL\\CombinedMeshCount"), "3");
  EXPECT_EQ(read_scalar(plugin, "CELL\\CombinedReferenceWordCount"), "9");
  EXPECT_EQ(read_scalar(plugin, "CELL\\UnknownData"), "1122");
}
TEST(SmallGroupGapRows, CellXcriBodySplitsIntoMeshIdsAndReferencePairs) {
  const auto record = Signature::from_string("CELL");
  const auto meshes = fo4::schema::counted_array_descriptor(record, "CELL\\CombinedMeshIds");
  ASSERT_TRUE(meshes.has_value());
  EXPECT_EQ(meshes->subrecord.to_string(), "XCRI");
  EXPECT_EQ(meshes->stride, 4u);
  EXPECT_EQ(meshes->header_words, 2u);
  EXPECT_EQ(meshes->count_word, 0u);
  EXPECT_EQ(meshes->segment_index, 0u);
  EXPECT_EQ(meshes->segment_count, 2u);
  EXPECT_EQ(meshes->count_divisor, 1u);
  const auto references = fo4::schema::counted_array_descriptor(record, "CELL\\CombinedReferences");
  ASSERT_TRUE(references.has_value());
  EXPECT_EQ(references->subrecord.to_string(), "XCRI");
  EXPECT_EQ(references->stride, 8u);
  EXPECT_EQ(references->header_words, 2u);
  EXPECT_EQ(references->count_word, 1u);
  EXPECT_EQ(references->segment_index, 1u);
  EXPECT_EQ(references->segment_count, 2u);
  EXPECT_EQ(references->count_divisor, 2u);
  ByteWriter xcri;
  xcri.u32(2);         // 2 combined mesh ids
  xcri.u32(4);         // 4 reference words = 2 pairs
  xcri.u32(0x11);      // mesh ids
  xcri.u32(0x22);
  xcri.u32(0x000900);  // pair 0: reference form id, combined mesh id
  xcri.u32(0x11);
  xcri.u32(0x000901);  // pair 1
  xcri.u32(0x22);
  auto plugin = make_plugin("CELL", {{"DATA", Bytes(2, std::byte{0})}, {"XCRI", xcri.bytes}});
  EXPECT_EQ(read_scalar(plugin, "CELL\\CombinedMeshId", 0), "17");
  EXPECT_EQ(read_scalar(plugin, "CELL\\CombinedMeshId", 1), "34");
  EXPECT_EQ(read_scalar(plugin, "CELL\\CombinedReferenceFormId", 0), "2304");
  EXPECT_EQ(read_scalar(plugin, "CELL\\CombinedReferenceMeshId", 0), "17");
  EXPECT_EQ(read_scalar(plugin, "CELL\\CombinedReferenceFormId", 1), "2305");
  EXPECT_EQ(read_scalar(plugin, "CELL\\CombinedReferenceMeshId", 1), "34");
  EXPECT_EQ(read_scalar(plugin, "CELL\\CombinedReferenceMeshId", 2), "absent");
}
TEST(SmallGroupGapRows, EqupUnusedRowAcceptsAvifAndContTargets) {
  const auto row = link("EQUP\\Unused");
  EXPECT_EQ(row.subrecord.to_string(), "ANAM");
  EXPECT_TRUE(row.nullable);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(row, Signature::from_string("AVIF")));
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(row, Signature::from_string("CONT")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(row, Signature::from_string("WEAP")));
  auto plugin = make_plugin("EQUP", {{"DATA", u32_bytes(0)}, {"ANAM", u32_bytes(0x000900)}}, 0x000800, "AVIF");
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, fo4::FormKey::parse(k_key), row, 0, fo4::FormKey::parse("000901:Patch.esp")),
            fo4::FormLinkFieldMutationStatus::updated);
  const auto after = reparse(plugin);
  const auto* anam = payload_of(after, Signature::from_string("ANAM"));
  ASSERT_NE(anam, nullptr);
  EXPECT_EQ(read_u32(*anam, 0), 0x000901u);
}
TEST(SmallGroupGapRows, InfoResponseOptionalMemberMovesSingly) {
  const auto group = fo4::schema::subrecord_group_descriptor(Signature::from_string("INFO"), "INFO\\Response");
  ASSERT_TRUE(group.has_value());
  ByteWriter trada;
  trada.u32(0x810);
  trada.u8(1);
  trada.u32(0x811);
  trada.u8(0xAB);
  trada.u16(90);
  trada.u32(0xFFFFFFFF);
  trada.u32(42);
  auto plugin = make_plugin("INFO", {{"EDID", zstr("RadicleInfo")}, {"TRDA", trada.bytes}, {"NAM1", zstr("Line")}, {"NAM2", zstr("")},
                                     {"NAM3", zstr("")}, {"NAM4", zstr("")}});
  const auto key = fo4::FormKey::parse(k_key);
  EXPECT_EQ(fo4::set_record_subrecord_group_member(plugin, key, *group, 0, Signature::from_string("SNAM"), true), fo4::SubrecordGroupMutationStatus::updated);
  auto after = reparse(plugin);
  EXPECT_EQ(signatures_of(after), (std::vector<std::string>{"EDID", "TRDA", "NAM1", "NAM2", "NAM3", "NAM4", "SNAM"}));
  EXPECT_EQ(fo4::set_record_subrecord_group_member(after, key, *group, 0, Signature::from_string("SNAM"), false), fo4::SubrecordGroupMutationStatus::updated);
  EXPECT_EQ(signatures_of(reparse(after)), (std::vector<std::string>{"EDID", "TRDA", "NAM1", "NAM2", "NAM3", "NAM4"}));
}
TEST(SmallGroupGapRows, VanillaDistantLodTypesCarryTheHasDistantLodFlagRow) {
  constexpr std::string_view types[] = {"ACTI", "CONT", "DOOR", "FURN", "MSTT", "SCOL", "STAT", "TERM", "TREE"};
  for (const auto type : types) {
    const auto signature = Signature::from_string(type);
    const auto rows = fo4::schema::record_flags(signature);
    ASSERT_EQ(rows.size(), 1u) << type;
    EXPECT_EQ(rows[0].signature, signature) << type;
    EXPECT_EQ(rows[0].path, std::string_view(std::string(type) + "\\HasDistantLOD")) << type;
    EXPECT_EQ(rows[0].label, "Has Distant LOD") << type;
    EXPECT_EQ(rows[0].mask, 0x00008000u) << type;
  }
  EXPECT_EQ(fo4::schema::record_flag_descriptor("STAT\\HasTreeLOD"), nullptr);
  EXPECT_TRUE(fo4::schema::record_flags(Signature::from_string("MISC")).empty());
}
TEST(SmallGroupGapRows, DistantLodFilterReadsTheHeaderBitOfStatAndScol) {
  const auto* descriptor = fo4::schema::record_flag_descriptor("STAT\\HasDistantLOD");
  ASSERT_NE(descriptor, nullptr);
  auto flagged = reparse(make_plugin("STAT", {}, 0x000800, {}));
  ASSERT_EQ(fo4::write_record_flag(flagged, fo4::FormKey::parse(k_key), "STAT\\HasDistantLOD", true), fo4::RecordFlagWriteStatus::changed);
  const auto plain = reparse(make_plugin("STAT", {}));
  const auto* flagged_record = fo4::find_record(flagged, fo4::FormKey::parse(k_key));
  const auto* plain_record = fo4::find_record(plain, fo4::FormKey::parse(k_key));
  ASSERT_NE(flagged_record, nullptr);
  ASSERT_NE(plain_record, nullptr);
  EXPECT_TRUE(fo4::schema::record_flag_set(*flagged_record, *descriptor));
  EXPECT_FALSE(fo4::schema::record_flag_set(*plain_record, *descriptor));
  EXPECT_EQ(fo4::schema::record_flag_value(*flagged_record, "STAT\\HasDistantLOD"), true);
  EXPECT_EQ(fo4::schema::record_flag_value(*plain_record, "STAT\\HasDistantLOD"), false);
  EXPECT_EQ(fo4::schema::record_flag_value(*flagged_record, "SCOL\\HasDistantLOD"), std::nullopt);
  auto scol = reparse(make_plugin("SCOL", {}, 0x000800, {}));
  ASSERT_EQ(fo4::write_record_flag(scol, fo4::FormKey::parse(k_key), "SCOL\\HasDistantLOD", true), fo4::RecordFlagWriteStatus::changed);
  const auto* scol_record = fo4::find_record(scol, fo4::FormKey::parse(k_key));
  ASSERT_NE(scol_record, nullptr);
  EXPECT_EQ(fo4::schema::record_flag_value(*scol_record, "SCOL\\HasDistantLOD"), true);
}
}  // namespace sec_test_small_group_gap_rows
