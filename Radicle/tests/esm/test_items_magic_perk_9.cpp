#include "esm_test_helpers.hpp"
#include "fo4/forms/components.hpp"
#include "fo4/forms/leveled_list.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/preflight.hpp"
#include "fo4/schema/record_constraints.hpp"

namespace sec_test_base_items {
using fo4::test::esm::f32_bytes; using fo4::test::esm::zeros; using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter;
using fo4::test::esm::u32_bytes; using fo4::test::esm::zstr;
namespace {
struct Sub {
  std::string_view signature;
  Bytes data;
};
struct Entry {
  std::uint32_t local_id;
  std::vector<Sub> subs;
};
struct Item {
  std::string_view signature;
  std::string_view key;
  std::string_view scalar_path;
  std::string_view scalar_value;
  std::string_view text_path;
  std::string_view link_path;
};
constexpr Item k_items[] = {
    {"ALCH", "000801:Patch.esp", "ALCH\\Value", "7", "ALCH\\Model", "ALCH\\PickUpSound"},
    {"AMMO", "000802:Patch.esp", "AMMO\\Damage", "2.5", "AMMO\\Model", "AMMO\\PickUpSound"},
    {"BOOK", "000803:Patch.esp", "BOOK\\TextOffsetY", "9", "BOOK\\Model", "BOOK\\PickUpSound"},
    {"INGR", "000804:Patch.esp", "INGR\\Weight", "0.5", "INGR\\Model", "INGR\\PickUpSound"},
    {"KEYM", "000805:Patch.esp", "KEYM\\Value", "4","KEYM\\Model", "KEYM\\PickUpSound"}, {"ARTO", "000806:Patch.esp", "ARTO\\ArtType", "1", "ARTO\\Model", ""},
    {"IDLM", "000807:Patch.esp", "IDLM\\IdleTimer", "2.5", "IDLM\\Model", ""}, };
constexpr std::uint32_t raw_id(std::uint32_t local_id) { return 0x02000000u | local_id; }
Bytes alch_enit() {
  ByteWriter out;
  out.i32(5);
  out.u32(0x10001u);
  out.u32(0);
  out.f32(0.5f);
  out.u32(0);
  return out.bytes;
}
Bytes ammo_dnam() {
  ByteWriter out;
  out.u32(0);
  out.u8(2);
  out.u8(0);
  out.u8(0);
  out.u8(0);
  out.f32(4.0f);
  out.u32(0);
  return out.bytes;
}
Bytes book_dnam() {
  ByteWriter out;
  out.u8(0x04);
  out.u32(0);
  out.u32(0);
  out.u32(0);
  return out.bytes;
}
Bytes words(std::uint32_t first, std::uint32_t second) {
  ByteWriter out;
  out.u32(first);
  out.u32(second);
  return out.bytes;
}
void write_group(ByteWriter& out, std::string_view label, const std::vector<Entry>& entries) {
  const auto group = fo4::test::begin_group(out, label, 0);
  for (const auto& entry : entries) {
    const auto record = fo4::test::begin_record(out, label, 0, raw_id(entry.local_id));
    for (const auto& sub : entry.subs) { fo4::test::write_subrecord(out, sub.signature, sub.data); }
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
}
std::vector<std::byte> make_plugin() {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "MagicMaster.esp"}, 2, 0x900, 1.0f, 0);
  write_group(out, "SNDR", {{0x800, {{"EDID", zstr("RadicleSoundA")}}}, {0x808, {{"EDID", zstr("RadicleSoundB")}}}});
  write_group(out, "ALCH", {{0x801, {{"EDID", zstr("RadicleAlch")}, {"OBND", zeros(12)}, {"MODL", zstr("Meat.nif")}, {"YNAM", u32_bytes(raw_id(0x800))},
                                     {"DATA", f32_bytes(1.5f)}, {"ENIT", alch_enit()}}}});
  write_group(out, "AMMO", {{0x802, {{"EDID", zstr("RadicleAmmo")}, {"OBND", zeros(12)}, {"MODL", zstr("Round.nif")}, {"YNAM", u32_bytes(raw_id(0x800))},
                                     {"DATA", words(10, 0x3C23D70Au)}, {"DNAM", ammo_dnam()}}}});
  write_group(out, "BOOK", {{0x803, {{"EDID", zstr("RadicleBook")}, {"OBND", zeros(12)}, {"MODL", zstr("Tome.nif")}, {"DESC", zstr("A tome.")},
                                     {"YNAM", u32_bytes(raw_id(0x800))}, {"DATA", words(25, 0x3F800000u)}, {"DNAM", book_dnam()}}}});
  write_group(out, "INGR", {{0x804, {{"EDID", zstr("RadicleIngr")}, {"OBND", zeros(12)}, {"MODL", zstr("Herb.nif")}, {"YNAM", u32_bytes(raw_id(0x800))},
                                     {"DATA", words(4, 0x3E4CCCCDu)}, {"ENIT", words(4, 0x1u)}}}});
  write_group(out, "KEYM", {{0x805, {{"EDID", zstr("RadicleKey")}, {"OBND", zeros(12)}, {"FULL", zstr("Key")}, {"MODL", zstr("Key.nif")},
                                     {"YNAM", u32_bytes(raw_id(0x800))}, {"DATA", words(3, 0)}}}});
  write_group(out, "ARTO", {{0x806, {{"EDID", zstr("RadicleArto")}, {"OBND", zeros(12)}, {"MODL", zstr("Art.nif")}, {"DNAM", u32_bytes(0)}}}});
  ByteWriter idlf;
  idlf.u8(1);
  ByteWriter idlc;
  idlc.u8(0);
  write_group(out, "IDLM", {{0x807, {{"EDID", zstr("RadicleIdle")}, {"OBND", zeros(12)}, {"IDLF", idlf.bytes}, {"IDLC", idlc.bytes}, {"IDLT", f32_bytes(1.0f)},
                                     {"MODL", zstr("Idle.nif")}}}});
  return out.bytes;
}
}  // namespace
TEST(BaseItemsSynthetic, EveryScalarRowDecodesOnTheFixture) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  for (const auto& item : k_items) {
    const auto signature = fo4::Signature::from_string(item.signature);
    const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(item.key));
    ASSERT_NE(record, nullptr) << item.signature;
    std::size_t decoded = 0;
    for (const auto& field : fo4::schema::scalar_fields(signature)) {
      const auto* sub = find_subrecord(*record, field.scalar.subrecord);
      if (sub == nullptr) continue;
      const auto bytes = fo4::schema::scalar_field_bytes(sub->data, field.scalar);
      if (bytes.empty()) continue;
      EXPECT_NO_THROW(static_cast<void>(fo4::schema::decode_scalar(bytes, field.scalar))) << field.path;
      ++decoded;
    }
    EXPECT_GT(decoded, 0u) << item.signature;
  }
}
TEST(BaseItemsSynthetic, FlagsRowNamesComeFromXEdit) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("ALCH"), "ALCH\\Flags");
  ASSERT_TRUE(field.has_value());
  const auto name = fo4::schema::scalar_value_name(field->scalar, 0x10000);
  ASSERT_TRUE(name.has_value());
  EXPECT_EQ(*name, "Medicine");
}
TEST(BaseItemsSynthetic, EditsOneRowPerRecordAndRereads) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  for (const auto& item : k_items) {
    const auto signature = fo4::Signature::from_string(item.signature);
    const auto record = fo4::FormKey::parse(item.key);
    const auto scalar = fo4::schema::scalar_field_descriptor(signature, item.scalar_path);
    ASSERT_TRUE(scalar.has_value()) << item.scalar_path;
    EXPECT_EQ(fo4::set_record_scalar(plugin, record, *scalar, item.scalar_value), fo4::ScalarMutationStatus::updated) << item.scalar_path;
    EXPECT_EQ(fo4::set_record_string(plugin, record, item.text_path, 0, "Edited.nif"), fo4::ScalarMutationStatus::updated) << item.text_path;
    if (!item.link_path.empty()) {
      const auto link = fo4::schema::formlink_field_descriptor(signature, item.link_path);
      ASSERT_TRUE(link.has_value()) << item.link_path;
      EXPECT_EQ(fo4::set_record_formlink_field(plugin, record, *link, fo4::FormKey::parse("000808:Patch.esp")), fo4::FormLinkFieldMutationStatus::updated)
          << item.link_path;
    }
  }
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto hits = fo4::collect_form_links(reread);
  for (const auto& item : k_items) {
    const auto signature = fo4::Signature::from_string(item.signature);
    const auto record_key = fo4::FormKey::parse(item.key);
    const auto* record = fo4::find_record(reread, record_key);
    ASSERT_NE(record, nullptr) << item.signature;
    const auto scalar = fo4::schema::scalar_field_descriptor(signature, item.scalar_path);
    ASSERT_TRUE(scalar.has_value());
    const auto* scalar_sub = find_subrecord(*record, scalar->scalar.subrecord);
    ASSERT_NE(scalar_sub, nullptr);
    const auto expected = fo4::schema::encode_scalar(item.scalar_value, scalar->scalar);
    const auto actual = fo4::schema::scalar_field_bytes(scalar_sub->data, scalar->scalar);
    EXPECT_EQ(Bytes(actual.begin(), actual.end()), expected) << item.scalar_path;
    const auto text = fo4::schema::scalar_field_descriptor(signature, item.text_path);
    ASSERT_TRUE(text.has_value());
    const auto* text_sub = find_subrecord(*record, text->scalar.subrecord);
    ASSERT_NE(text_sub, nullptr);
    EXPECT_EQ(text_sub->data, zstr("Edited.nif")) << item.text_path;
    if (!item.link_path.empty()) {
      const auto link = fo4::schema::formlink_field_descriptor(signature, item.link_path);
      ASSERT_TRUE(link.has_value());
      const auto target = fo4::FormKey::parse("000808:Patch.esp");
      const bool found = std::any_of(hits.begin(), hits.end(), [&](const fo4::FormLinkHit& hit) {
        return hit.record == record_key && hit.subrecord == link->subrecord && hit.key == target;
      });
      EXPECT_TRUE(found) << item.link_path;
    }
  }
}
TEST(BaseItemsSynthetic, FixtureRecordsMeetTheirAuthoringMinimums) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  for (const auto& item : k_items) {
    const auto signature = fo4::Signature::from_string(item.signature);
    const auto constraint = fo4::schema::record_authoring_constraint(signature);
    ASSERT_TRUE(constraint.has_value()) << item.signature;
    const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(item.key));
    ASSERT_NE(record, nullptr);
    for (const auto& rule : fo4::schema::authoring_subrecords(*constraint)) {
      const auto count = static_cast<std::size_t>(std::count_if( record->subrecords.begin(), record->subrecords.end(),
          [&](const fo4::Subrecord& sub) { return sub.signature == rule.signature; }));
      EXPECT_GE(count, static_cast<std::size_t>(rule.minimum)) << item.signature << ' ' << rule.signature.to_string();
      EXPECT_LE(count, static_cast<std::size_t>(rule.maximum)) << item.signature << ' ' << rule.signature.to_string();
    }
  }
}
TEST(BaseItemsSynthetic, FixtureRecordsPassAuthoringPreflight) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  for (const auto& item : k_items) {
    const auto issues = fo4::schema::preflight_authoring_record(plugin, fo4::FormKey::parse(item.key));
    EXPECT_TRUE(issues.empty()) << item.signature;
  }
}
}  // namespace sec_test_base_items

namespace sec_test_weapon {
using fo4::test::esm::words; using fo4::test::esm::Bytes;
// TODO-verify: DAMA entry width (8 bytes, 12 with a Curve Table from form version 152) is xEdit-derived and not checked against official masters.
namespace {
fo4::FormKey plugin_key(std::uint32_t id) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Patch.esp"), fo4::LocalFormId{id}};
}
fo4::Plugin weapon_plugin(std::uint16_t form_version, const std::vector<std::byte>& dama, std::string_view record_signature = "WEAP", int dama_count = 1) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x800, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, record_signature, 0);
  const auto weap = fo4::test::begin_record(out, record_signature, 0, 0x800, form_version);
  for (int index = 0; index < dama_count; ++index) fo4::test::write_subrecord(out, "DAMA", dama);
  fo4::test::end_record(out, weap);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Patch.esp");
}
Bytes pattern(std::size_t size, std::size_t step) {
  Bytes out(size);
  for (std::size_t i = 0; i < size; ++i) out[i] = static_cast<std::byte>((i * step) & 0xFF);
  return out;
}
void patch_u16(Bytes& data, std::size_t offset, std::uint16_t value) {
  data[offset] = static_cast<std::byte>(value & 0xFF);
  data[offset + 1] = static_cast<std::byte>((value >> 8) & 0xFF);
}
void patch_u32(Bytes& data, std::size_t offset, std::uint32_t value) {
  for (std::size_t i = 0; i < 4; ++i) { data[offset + i] = static_cast<std::byte>((value >> (8 * i)) & 0xFF); }
}
void patch_f32(Bytes& data, std::size_t offset, float value) {
  std::uint32_t raw = 0;
  std::memcpy(&raw, &value, sizeof(raw));
  patch_u32(data, offset, raw);
}
fo4::Plugin scalar_weapon_plugin(const Bytes& dnam, const Bytes& fnam) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x800, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "WEAP", 0);
  const auto edited = fo4::test::begin_record(out, "WEAP", 0, 0x800);
  fo4::test::write_subrecord(out, "DNAM", dnam);
  fo4::test::write_subrecord(out, "FNAM", fnam);
  fo4::test::end_record(out, edited);
  const auto other = fo4::test::begin_record(out, "WEAP", 0, 0x801);
  fo4::test::write_subrecord(out, "DNAM", dnam);
  fo4::test::end_record(out, other);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Patch.esp");
}
Bytes payload(const fo4::Plugin& plugin, std::uint32_t local, std::string_view name) {
  const auto* record = fo4::find_record(plugin, plugin_key(local));
  if (record == nullptr) return {};
  for (const auto& subrecord : record->subrecords) { if (subrecord.signature == fo4::Signature::from_string(name)) return subrecord.data; }
  return {};
}
fo4::ScalarMutationStatus scalar(fo4::Plugin& plugin, std::uint32_t local, std::string_view path, std::size_t index, std::string_view value) {
  const auto field = fo4::schema::scalar_field_descriptor(path);
  EXPECT_TRUE(field.has_value()) << path;
  if (!field.has_value()) return fo4::ScalarMutationStatus::record_missing;
  return fo4::set_record_scalar(plugin, plugin_key(local), field.value(), index, value);
}
std::vector<std::string> damage_values(const fo4::Plugin& plugin, const fo4::FormKey& key, std::string_view path) {
  std::vector<std::string> out;
  const auto* record = fo4::find_record(plugin, key);
  EXPECT_NE(record, nullptr);
  if (record == nullptr) return out;
  for (std::size_t index = 0;; ++index) {
    std::string text;
    const auto status = fo4::read_record_field(plugin, *record, path, index, text);
    if (status == fo4::FieldStatus::occurrence_missing) return out;
    EXPECT_EQ(status, fo4::FieldStatus::ok) << path << ' ' << index;
    if (status != fo4::FieldStatus::ok) return out;
    out.push_back(text);
  }
}
}  // namespace
TEST(WeaponDamageTypes, ReadsEightByteEntriesBeforeFormVersion152) {
  for (const std::uint16_t version : {std::uint16_t{131}, std::uint16_t{151}}) {
    auto plugin = weapon_plugin(version, words({0x801, 50, 0x802, 7}));
    const auto key = plugin_key(0x800);
    EXPECT_EQ(damage_values(plugin, key, "WEAP\\DamageType"), (std::vector<std::string>{plugin_key(0x801).to_string(), plugin_key(0x802).to_string()}))
        << version;
    EXPECT_EQ(damage_values(plugin, key, "WEAP\\DamageAmount"), (std::vector<std::string>{"50", "7"})) << version;
    EXPECT_TRUE(damage_values(plugin, key, "WEAP\\DamageTypeWithCurve").empty()) << version;
    EXPECT_TRUE(damage_values(plugin, key, "WEAP\\DamageAmountWithCurve").empty()) << version;
    EXPECT_TRUE(damage_values(plugin, key, "WEAP\\DamageCurveTable").empty()) << version;
  }
}
TEST(WeaponDamageTypes, ReadsTwelveByteEntriesFromFormVersion152) {
  auto plugin = weapon_plugin(152, words({0x801, 50, 0x803, 0x802, 7, 0}));
  const auto key = plugin_key(0x800);
  EXPECT_EQ(damage_values(plugin, key, "WEAP\\DamageTypeWithCurve"), (std::vector<std::string>{plugin_key(0x801).to_string(), plugin_key(0x802).to_string()}));
  EXPECT_EQ(damage_values(plugin, key, "WEAP\\DamageAmountWithCurve"), (std::vector<std::string>{"50", "7"}));
  EXPECT_EQ(damage_values(plugin, key, "WEAP\\DamageCurveTable"), (std::vector<std::string>{plugin_key(0x803).to_string(), std::string{}}));
  EXPECT_TRUE(damage_values(plugin, key, "WEAP\\DamageType").empty());
  EXPECT_TRUE(damage_values(plugin, key, "WEAP\\DamageAmount").empty());
}
TEST(WeaponDamageTypes, AnAbsentDamaSubrecordIsAnEmptyList) {
  auto plugin = weapon_plugin(131, {});
  EXPECT_TRUE(damage_values(plugin, plugin_key(0x800), "WEAP\\DamageType").empty());
  auto curved = weapon_plugin(152, {});
  EXPECT_TRUE(damage_values(curved, plugin_key(0x800), "WEAP\\DamageTypeWithCurve").empty());
}
TEST(WeaponDamageTypes, RejectsTwoDamaSubrecords) {
  auto plugin = weapon_plugin(131, words({0x801, 50}), "WEAP", 2);
  const auto* record = fo4::find_record(plugin, plugin_key(0x800));
  ASSERT_NE(record, nullptr);
  std::string text;
  EXPECT_THROW(static_cast<void>(fo4::read_record_field(plugin, *record, "WEAP\\DamageType", 0, text)), fo4::schema::FormLinkFieldError);
  EXPECT_THROW(static_cast<void>(fo4::read_record_field(plugin, *record, "WEAP\\DamageAmount", 0, text)), fo4::schema::ScalarError);
}
TEST(WeaponDamageTypes, RefusesAKeyThatIsNotAWeapon) {
  auto plugin = weapon_plugin(131, words({0x801, 50}), "MISC");
  const auto* record = fo4::find_record(plugin, plugin_key(0x800));
  ASSERT_NE(record, nullptr);
  std::string text;
  EXPECT_EQ(fo4::read_record_field(plugin, *record, "WEAP\\DamageType", 0, text), fo4::FieldStatus::record_mismatch);
}
TEST(WeaponScalarWrites, SaveAndReparseChangesOnlyTheAddressedWords) {
  const auto dnam = pattern(132, 1);
  const auto fnam = pattern(41, 3);
  auto plugin = scalar_weapon_plugin(dnam, fnam);
  EXPECT_EQ(scalar(plugin, 0x800, "WEAP\\Speed", 0, "42.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(scalar(plugin, 0x800, "WEAP\\UnknownAfterAnimationAttackSeconds", 0, "7"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(scalar(plugin, 0x800, "WEAP\\Stagger", 0, "3"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(scalar(plugin, 0x800, "WEAP\\UnknownEnd", 0, "3"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(scalar(plugin, 0x800, "WEAP\\BoltAnimationSeconds", 0, "4294967295"), fo4::ScalarMutationStatus::updated);
  auto expected_dnam = dnam;
  patch_f32(expected_dnam, 4, 42.5f);
  patch_u16(expected_dnam, 110, 7);
  patch_u32(expected_dnam, 124, 3);
  patch_u32(expected_dnam, 128, 3);
  auto expected_fnam = fnam;
  patch_u32(expected_fnam, 20, 0xFFFFFFFFu);
  const auto reparsed = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reparsed, 0x800, "DNAM"), expected_dnam);
  EXPECT_EQ(payload(reparsed, 0x800, "FNAM"), expected_fnam);
  EXPECT_EQ(payload(reparsed, 0x801, "DNAM"), dnam);
  EXPECT_EQ(payload(reparsed, 0x800, "DNAM").size(), 132u);
  EXPECT_EQ(payload(reparsed, 0x800, "FNAM").size(), 41u);
  auto again = reparsed;
  const auto before = fo4::write_plugin(again);
  EXPECT_EQ(scalar(again, 0x800, "WEAP\\Speed", 0, "42.5"), fo4::ScalarMutationStatus::unchanged);
  EXPECT_EQ(scalar(again, 0x800, "WEAP\\BoltAnimationSeconds", 0, "4294967295"), fo4::ScalarMutationStatus::unchanged);
  EXPECT_EQ(fo4::write_plugin(again), before);
}
TEST(WeaponScalarWrites, RefusesTheFieldsOfAShortDnamOrFnamAndKeepsTheirBytes) {
  auto short_dnam = pattern(132, 1);
  short_dnam.pop_back();
  auto plugin = scalar_weapon_plugin(short_dnam, pattern(41, 3));
  EXPECT_EQ(scalar(plugin, 0x800, "WEAP\\Speed", 0, "42.5"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(scalar(plugin, 0x800, "WEAP\\UnknownEnd", 0, "3"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(scalar(plugin, 0x800, "WEAP\\AnimationFireSeconds", 0, "1.5"), fo4::ScalarMutationStatus::updated);
  auto expected_fnam = pattern(41, 3);
  patch_f32(expected_fnam, 0, 1.5f);
  const auto reparsed = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reparsed, 0x800, "DNAM"), short_dnam);
  EXPECT_EQ(payload(reparsed, 0x800, "FNAM"), expected_fnam);
  auto short_fnam = pattern(41, 3);
  short_fnam.pop_back();
  auto other = scalar_weapon_plugin(pattern(132, 1), short_fnam);
  EXPECT_EQ(scalar(other, 0x800, "WEAP\\AnimationFireSeconds", 0, "1.5"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(scalar(other, 0x800, "WEAP\\Speed", 0, "42.5"), fo4::ScalarMutationStatus::updated);
  auto expected_dnam = pattern(132, 1);
  patch_f32(expected_dnam, 4, 42.5f);
  const auto other_reparsed = fo4::read_plugin(fo4::write_plugin(other), "Patch.esp");
  EXPECT_EQ(payload(other_reparsed, 0x800, "FNAM"), short_fnam);
  EXPECT_EQ(payload(other_reparsed, 0x800, "DNAM"), expected_dnam);
}
}  // namespace sec_test_weapon

namespace sec_test_components {
namespace {
const fo4::Subrecord* find(const fo4::Record& record, std::string_view signature) {
  const auto sig = fo4::Signature::from_string(signature);
  for (const auto& subrecord : record.subrecords) { if (subrecord.signature == sig) return &subrecord; }
  return nullptr;
}
std::size_t index_of(const fo4::Record& record, std::string_view signature) {
  const auto sig = fo4::Signature::from_string(signature);
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) { if (record.subrecords[i].signature == sig) return i; }
  return record.subrecords.size();
}
std::vector<std::byte> plugin_with_components() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 6, 0xB00, 1.0f, 0, 131);
  const auto cmpo_group = fo4::test::begin_group(out, "CMPO", 0);
  for (const std::uint32_t id : {0x00000801u, 0x00000802u}) {
    const auto cmpo = fo4::test::begin_record(out, "CMPO", 0, id, 131);
    fo4::test::end_record(out, cmpo);
  }
  fo4::test::end_group(out, cmpo_group);
  const auto misc_group = fo4::test::begin_group(out, "MISC", 0);
  auto misc = fo4::test::begin_record(out, "MISC", 0, 0x00000900, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("ScrapItem"));
  fo4::test::ByteWriter data;
  data.u32(10);
  data.f32(1.0f);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::ByteWriter cvpa;
  cvpa.u32(0x00000801);
  cvpa.u32(3);
  fo4::test::write_subrecord(out, "CVPA", cvpa.bytes);
  fo4::test::ByteWriter cdix;
  cdix.bytes.push_back(std::byte{0});
  fo4::test::write_subrecord(out, "CDIX", cdix.bytes);
  fo4::test::end_record(out, misc);
  fo4::test::end_group(out, misc_group);
  const auto cobj_group = fo4::test::begin_group(out, "COBJ", 0);
  auto cobj = fo4::test::begin_record(out, "COBJ", 0, 0x00000A00, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("Recipe"));
  fo4::test::ByteWriter znam;
  znam.u32(0);
  fo4::test::write_subrecord(out, "ZNAM", znam.bytes);
  fo4::test::end_record(out, cobj);
  auto sparse = fo4::test::begin_record(out, "COBJ", 0, 0x00000A01, 131);
  fo4::test::ByteWriter cnam;
  cnam.u32(0);
  fo4::test::write_subrecord(out, "CNAM", cnam.bytes);
  fo4::test::end_record(out, sparse);
  auto anchorless = fo4::test::begin_record(out, "COBJ", 0, 0x00000A02, 131);
  fo4::test::ByteWriter obnd;
  obnd.u32(0);
  fo4::test::write_subrecord(out, "OBND", obnd.bytes);
  fo4::test::end_record(out, anchorless);
  fo4::test::end_group(out, cobj_group);
  return out.bytes;
}
}  // namespace
TEST(Components, SupportsMiscAndCobjOnly) {
  EXPECT_TRUE(fo4::forms::record_supports_components(fo4::Signature::from_string("MISC")));
  EXPECT_TRUE(fo4::forms::record_supports_components(fo4::Signature::from_string("COBJ")));
  EXPECT_FALSE(fo4::forms::record_supports_components(fo4::Signature::from_string("WEAP")));
  EXPECT_FALSE(fo4::forms::record_supports_components(fo4::Signature::from_string("CMPO")));
}
TEST(Components, DecodesExistingCvpa) {
  auto plugin = fo4::read_plugin(plugin_with_components(), "Comp.esp");
  const auto entries = fo4::forms::decode_components(plugin, fo4::FormKey::parse("000900:Comp.esp"));
  ASSERT_EQ(entries.size(), 1u);
  EXPECT_EQ(entries[0].component, fo4::FormKey::parse("000801:Comp.esp"));
  EXPECT_EQ(entries[0].count, 3u);
}
TEST(Components, SetReplacesMiscComponentsAndRegeneratesCdix) {
  auto plugin = fo4::read_plugin(plugin_with_components(), "Comp.esp");
  const auto key = fo4::FormKey::parse("000900:Comp.esp");
  const fo4::forms::ComponentEntry desired[] = {
      {fo4::FormKey::parse("000801:Comp.esp"), 5}, {fo4::FormKey::parse("000802:Comp.esp"), 2}, };
  EXPECT_EQ(fo4::forms::set_record_components(plugin, key, desired), 2u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Comp.esp");
  const auto* misc = fo4::find_record(reread, key);
  ASSERT_NE(misc, nullptr);
  const auto* cvpa = find(*misc, "CVPA");
  const auto* cdix = find(*misc, "CDIX");
  ASSERT_NE(cvpa, nullptr);
  ASSERT_NE(cdix, nullptr);
  EXPECT_EQ(cvpa->data.size(), 16u);
  ASSERT_EQ(cdix->data.size(), 2u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(cdix->data[0]), 0u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(cdix->data[1]), 1u);
  const auto entries = fo4::forms::decode_components(reread, key);
  ASSERT_EQ(entries.size(), 2u);
  EXPECT_EQ(entries[0].component, fo4::FormKey::parse("000801:Comp.esp"));
  EXPECT_EQ(entries[0].count, 5u);
  EXPECT_EQ(entries[1].component, fo4::FormKey::parse("000802:Comp.esp"));
  EXPECT_EQ(entries[1].count, 2u);
}
TEST(Components, SetOnCobjWritesFvpaWithoutCdix) {
  auto plugin = fo4::read_plugin(plugin_with_components(), "Comp.esp");
  const auto key = fo4::FormKey::parse("000A00:Comp.esp");
  const fo4::forms::ComponentEntry desired[] = {
      {fo4::FormKey::parse("000801:Comp.esp"), 1}, {fo4::FormKey::parse("000802:Comp.esp"), 4}, };
  EXPECT_EQ(fo4::forms::set_record_components(plugin, key, desired), 2u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Comp.esp");
  const auto* cobj = fo4::find_record(reread, key);
  ASSERT_NE(cobj, nullptr);
  const auto* fvpa = find(*cobj, "FVPA");
  ASSERT_NE(fvpa, nullptr);
  EXPECT_EQ(fvpa->data.size(), 16u);
  EXPECT_EQ(find(*cobj, "CDIX"), nullptr);
  EXPECT_GT(index_of(*cobj, "FVPA"), index_of(*cobj, "ZNAM"));
  const auto entries = fo4::forms::decode_components(reread, key);
  ASSERT_EQ(entries.size(), 2u);
  EXPECT_EQ(entries[1].count, 4u);
}
TEST(Components, EmptyListClearsCvpaAndCdix) {
  auto plugin = fo4::read_plugin(plugin_with_components(), "Comp.esp");
  const auto key = fo4::FormKey::parse("000900:Comp.esp");
  EXPECT_EQ(fo4::forms::set_record_components(plugin, key, {}), 0u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Comp.esp");
  const auto* misc = fo4::find_record(reread, key);
  ASSERT_NE(misc, nullptr);
  EXPECT_EQ(find(*misc, "CVPA"), nullptr);
  EXPECT_EQ(find(*misc, "CDIX"), nullptr);
  EXPECT_TRUE(fo4::forms::decode_components(reread, key).empty());
}
TEST(Components, CreatesCvpaAfterDataWhenAbsent) {
  auto plugin = fo4::read_plugin(plugin_with_components(), "Comp.esp");
  const auto key = fo4::FormKey::parse("000900:Comp.esp");
  EXPECT_EQ(fo4::forms::set_record_components(plugin, key, {}), 0u);
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Comp.esp");
  const fo4::forms::ComponentEntry desired[] = {
      {fo4::FormKey::parse("000802:Comp.esp"), 7}, };
  EXPECT_EQ(fo4::forms::set_record_components(reread, key, desired), 1u);
  const auto again = fo4::read_plugin(fo4::write_plugin(reread), "Comp.esp");
  const auto* misc = fo4::find_record(again, key);
  ASSERT_NE(misc, nullptr);
  const auto data = index_of(*misc, "DATA");
  const auto cvpa = index_of(*misc, "CVPA");
  const auto cdix = index_of(*misc, "CDIX");
  EXPECT_EQ(cvpa, data + 1);
  EXPECT_EQ(cdix, cvpa + 1);
}
TEST(Components, SparseCobjPlacesFvpaBeforeItsSuccessor) {
  auto plugin = fo4::read_plugin(plugin_with_components(), "Comp.esp");
  const auto key = fo4::FormKey::parse("000A01:Comp.esp");
  const fo4::forms::ComponentEntry desired[] = {
      {fo4::FormKey::parse("000801:Comp.esp"), 1}, };
  EXPECT_EQ(fo4::forms::set_record_components(plugin, key, desired), 1u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Comp.esp");
  const auto* cobj = fo4::find_record(reread, key);
  ASSERT_NE(cobj, nullptr);
  const auto fvpa = index_of(*cobj, "FVPA");
  const auto cnam = index_of(*cobj, "CNAM");
  ASSERT_NE(find(*cobj, "FVPA"), nullptr);
  EXPECT_LT(fvpa, cnam);
  EXPECT_EQ(find(*cobj, "CDIX"), nullptr);
}
TEST(Components, AnchorlessCobjFailsClosed) {
  auto plugin = fo4::read_plugin(plugin_with_components(), "Comp.esp");
  const auto key = fo4::FormKey::parse("000A02:Comp.esp");
  const fo4::forms::ComponentEntry desired[] = {
      {fo4::FormKey::parse("000801:Comp.esp"), 1}, };
  EXPECT_THROW(fo4::forms::set_record_components(plugin, key, desired), fo4::forms::ComponentError);
}
}  // namespace sec_test_components

namespace sec_test_leveled_list_creation {
namespace {
struct Rec {
  std::string_view signature;
  std::uint32_t form_id;
};
constexpr std::uint32_t k_weapon = 0x00000800;
constexpr std::uint32_t k_keyword = 0x00000801;
constexpr std::uint32_t k_npc = 0x00000802;
constexpr std::uint32_t k_spell = 0x00000803;
std::vector<std::byte> make_plugin(std::initializer_list<Rec> records) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(records.size()));
  hedr.u32(0x800u + static_cast<std::uint32_t>(records.size()));
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  for (const auto& rec : records) {
    const auto group = fo4::test::begin_group(out, rec.signature, 0);
    const auto record = fo4::test::begin_record(out, rec.signature, 0, rec.form_id);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
std::vector<std::byte> fixture() {
  return make_plugin({{"WEAP", k_weapon}, {"KYWD", k_keyword}, {"NPC_", k_npc}, {"SPEL", k_spell}});
}
fo4::FormKey create_list(fo4::Plugin& plugin, std::string_view signature, std::string_view editor_id) {
  return fo4::forms::create_leveled_list(plugin, fo4::Signature::from_string(signature), editor_id, 5, 2, 1);
}
fo4::forms::LeveledListEntry entry_for(std::string_view form_key) {
  fo4::forms::LeveledListEntry entry;
  entry.item = fo4::FormKey::parse(form_key);
  return entry;
}
std::vector<std::string> signature_names(const fo4::Record& record) {
  std::vector<std::string> names;
  for (const auto& subrecord : record.subrecords) names.push_back(subrecord.signature.to_string());
  return names;
}
}  // namespace
TEST(LeveledListCreation, EmptyEditorIdWritesNoEdid) {
  auto plugin = fo4::read_plugin(fixture(), "Patch.esp");
  const auto key = create_list(plugin, "LVLI", "");
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(signature_names(*record).front(), "OBND");
}
TEST(LeveledListCreation, CreatesEachLeveledTypeAndReadsItBack) {
  auto plugin = fo4::read_plugin(fixture(), "Patch.esp");
  const auto item = create_list(plugin, "LVLI", "CreatedItems");
  const auto npc = create_list(plugin, "LVLN", "CreatedNpcs");
  const auto spell = create_list(plugin, "LVSP", "CreatedSpells");
  EXPECT_EQ(item, fo4::FormKey::parse("000804:Patch.esp"));
  EXPECT_EQ(npc, fo4::FormKey::parse("000805:Patch.esp"));
  EXPECT_EQ(spell, fo4::FormKey::parse("000806:Patch.esp"));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const std::vector<std::pair<std::string_view, fo4::FormKey>> created{
      {"LVLI", item}, {"LVLN", npc}, {"LVSP", spell}};
  for (const auto& [signature, key] : created) {
    SCOPED_TRACE(std::string(signature));
    const auto* record = fo4::find_record(reread, key);
    ASSERT_NE(record, nullptr);
    EXPECT_EQ(record->header.signature.to_string(), std::string(signature));
    EXPECT_EQ(signature_names(*record), (std::vector<std::string>{"EDID", "OBND", "LVLD", "LVLM", "LVLF", "LLCT"}));
    EXPECT_EQ(record->subrecords[1].data, std::vector<std::byte>(12));
    const auto decoded = fo4::forms::decode_leveled_list(reread, key);
    EXPECT_EQ(decoded.chance_none, 5u);
    EXPECT_EQ(decoded.max_count, 2u);
    EXPECT_EQ(decoded.flags, 1u);
    EXPECT_TRUE(decoded.entries.empty());
    EXPECT_FALSE(decoded.use_global.has_value());
  }
}
TEST(LeveledListCreation, ValidTargetIsAcceptedAndInvalidTargetIsRefused) {
  auto plugin = fo4::read_plugin(fixture(), "Patch.esp");
  const auto item = create_list(plugin, "LVLI", "CreatedItems");
  const auto npc = create_list(plugin, "LVLN", "CreatedNpcs");
  const auto spell = create_list(plugin, "LVSP", "CreatedSpells");
  ASSERT_TRUE(fo4::forms::insert_leveled_list_entry(plugin, item, 0, entry_for("000800:Patch.esp")));
  EXPECT_THROW(fo4::forms::insert_leveled_list_entry(plugin, item, 1, entry_for("000801:Patch.esp")), fo4::forms::LeveledListError);
  EXPECT_THROW(fo4::forms::insert_leveled_list_entry(plugin, item, 1, entry_for("000810:Patch.esp")), fo4::forms::LeveledListError);
  EXPECT_EQ(fo4::forms::decode_leveled_list(plugin, item).entries.size(), 1u);
  ASSERT_TRUE(fo4::forms::insert_leveled_list_entry(plugin, npc, 0, entry_for("000802:Patch.esp")));
  EXPECT_THROW(fo4::forms::insert_leveled_list_entry(plugin, npc, 1, entry_for("000800:Patch.esp")), fo4::forms::LeveledListError);
  EXPECT_EQ(fo4::forms::decode_leveled_list(plugin, npc).entries.size(), 1u);
  ASSERT_TRUE(fo4::forms::insert_leveled_list_entry(plugin, spell, 0, entry_for("000803:Patch.esp")));
  EXPECT_THROW(fo4::forms::insert_leveled_list_entry(plugin, spell, 1, entry_for("000800:Patch.esp")), fo4::forms::LeveledListError);
  EXPECT_EQ(fo4::forms::decode_leveled_list(plugin, spell).entries.size(), 1u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(fo4::forms::decode_leveled_list(reread, item).entries[0].item, fo4::FormKey::parse("000800:Patch.esp"));
  EXPECT_EQ(fo4::forms::decode_leveled_list(reread, spell).entries[0].item, fo4::FormKey::parse("000803:Patch.esp"));
}
TEST(LeveledListCreation, RefusesOtherSignaturesAndUndefinedFlags) {
  auto plugin = fo4::read_plugin(fixture(), "Patch.esp");
  EXPECT_THROW(static_cast<void>(fo4::forms::create_leveled_list( plugin, fo4::Signature::from_string("MISC"), std::string_view{"Bad"}, 0, 0, 0)),
               fo4::forms::LeveledListError);
  EXPECT_THROW(static_cast<void>(fo4::forms::create_leveled_list( plugin, fo4::Signature::from_string("LVLI"), std::string_view{"Bad"}, 0, 0, 0x08)),
               fo4::forms::LeveledListError);
  EXPECT_EQ(plugin.header.next_form_id, 0x804u);
  EXPECT_EQ(plugin.groups.size(), 4u);
}
TEST(LeveledListCreation, RefusesEmbeddedNulInEditorId) {
  auto plugin = fo4::read_plugin(fixture(), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_THROW(static_cast<void>(fo4::forms::create_leveled_list( plugin, fo4::Signature::from_string("LVLI"), std::string_view{"A\0B", 3}, 5, 2, 1)),
               fo4::forms::LeveledListError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(LeveledListCreation, ResetDropsEditorIdEntriesAndSettings) {
  auto plugin = fo4::read_plugin(fixture(), "Patch.esp");
  const auto item = create_list(plugin, "LVLI", "CreatedItems");
  ASSERT_TRUE(fo4::forms::insert_leveled_list_entry(plugin, item, 0, entry_for("000800:Patch.esp")));
  ASSERT_TRUE(fo4::forms::reset_leveled_list(plugin, item));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, item);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(signature_names(*record), (std::vector<std::string>{"OBND", "LVLD", "LVLF", "LLCT"}));
  EXPECT_EQ(record->subrecords.front().data, std::vector<std::byte>(12));
  const auto decoded = fo4::forms::decode_leveled_list(reread, item);
  EXPECT_TRUE(decoded.entries.empty());
  EXPECT_EQ(decoded.chance_none, 0u);
  EXPECT_EQ(decoded.max_count, 0u);
  EXPECT_EQ(decoded.flags, 0u);
  EXPECT_THROW(static_cast<void>(fo4::forms::reset_leveled_list( plugin, fo4::FormKey::parse("000800:Patch.esp"))), fo4::forms::LeveledListError);
}
}  // namespace sec_test_leveled_list_creation
