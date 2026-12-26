#include "esm_test_helpers.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/preflight.hpp"
#include <cstdio>

namespace sec_test_wp9_misc_rows_b {
using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes; using fo4::test::esm::zstr;
namespace {
using Bytes = std::vector<std::byte>;
struct Sub {
  std::string_view signature;
  Bytes data;
};
struct Entry {
  std::uint32_t local_id;
  std::vector<Sub> subs;
};
struct ScalarRow {
  std::string_view record;
  std::string_view path;
  std::string_view subrecord;
  std::size_t offset;
  fo4::schema::ScalarStorage storage;
  std::size_t minimum_payload_size;
};
struct NoteRow {
  std::string_view path;
  std::string_view target;
  std::int64_t note_type;
};
constexpr ScalarRow k_scalar_rows[] = {
    {"IPCT", "IPCT\\DecalFlags", "DODT", 29, fo4::schema::ScalarStorage::u8, 0},
    {"IPCT", "IPCT\\DecalColorBlue", "DODT", 34, fo4::schema::ScalarStorage::u8, 0},
    {"IPCT", "IPCT\\DecalAlphaThreshold", "DODT", 30, fo4::schema::ScalarStorage::u16, 0},
    {"TXST", "TXST\\DecalAlphaThreshold", "DODT", 30, fo4::schema::ScalarStorage::u16, 0},
    {"KYWD", "KYWD\\ColorAlpha", "CNAM", 3, fo4::schema::ScalarStorage::u8, 0}, {"LCRT", "LCRT\\ColorRed", "CNAM", 0, fo4::schema::ScalarStorage::u8, 0},
    {"LCTN", "LCTN\\ColorGreen", "CNAM", 1, fo4::schema::ScalarStorage::u8, 0},
    {"MATO", "MATO\\NormalDampener", "DATA", 28, fo4::schema::ScalarStorage::f32, 32},
    {"MATO", "MATO\\SinglePassColorRed", "DATA", 32, fo4::schema::ScalarStorage::f32, 36},
    {"MATO", "MATO\\SinglePassColorBlue", "DATA", 40, fo4::schema::ScalarStorage::f32, 44},
    {"MATO", "MATO\\SinglePass", "DATA", 44, fo4::schema::ScalarStorage::u32, 48}, };
constexpr NoteRow k_note_rows[] = {
    {"NOTE\\SoundTarget", "SNDR", 0}, {"NOTE\\VoiceTarget", "SCEN", 1}, {"NOTE\\TerminalTarget", "TERM", 3}, };
constexpr std::uint32_t raw_id(std::uint32_t local_id) { return 0x02000000u | local_id; }
Bytes payload(std::size_t size, std::initializer_list<std::pair<std::size_t, std::uint8_t>> set) {
  Bytes out(size);
  for (const auto& [offset, value] : set) out[offset] = std::byte{value};
  return out;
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
void write_header(ByteWriter& out) {
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 2, 0x900, 1.0f, 0);
}
Bytes make_note_plugin(std::uint8_t note_type, const Bytes& snam) {
  ByteWriter out;
  write_header(out);
  write_group(out, "SCEN", {{0x0B01, {{"EDID", zstr("RadicleScene")}}}});
  std::vector<Sub> subs{{"EDID", zstr("RadicleNote")}, {"DNAM", Bytes{std::byte{note_type}}}};
  if (!snam.empty()) subs.push_back({"SNAM", snam});
  write_group(out, "NOTE", {{0x0B02, subs}});
  return out.bytes;
}
std::vector<std::byte> make_plugin() {
  ByteWriter out;
  write_header(out);
  write_group(out, "IPCT", {{0x0A01, {{"EDID", zstr("RadicleImpact")}, {"DODT", payload(36, {{28, 0x05}, {29, 0x03}, {30, 0x7F}, {32, 0x11},
                                                             {33, 0x22}, {34, 0x33}})}}}});
  write_group(out, "MATO", {{0x0A02, {{"EDID", zstr("RadicleMaterialA")}, {"DATA", payload(32, {{30, 0x80}, {31, 0x3F}})}}},
                            {0x0A03, {{"EDID", zstr("RadicleMaterialB")}, {"DATA", payload(48, {{44, 0x01}})}}}});
  write_group(out, "LIGH", {{0x0A04, {{"EDID", zstr("RadicleLight")}, {"PTRN", u32_bytes(0x00000B10)}}}});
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
fo4::FormLinkFieldMutationStatus note_link(fo4::Plugin& plugin, std::string_view path, const fo4::FormKey& target) {
  const auto field = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("NOTE"), path);
  return fo4::set_record_formlink_field(plugin, fo4::FormKey::parse("000B02:Patch.esp"), field.value(), 0, target);
}
std::size_t note_snam_hits(const fo4::Plugin& plugin) {
  const auto note = fo4::FormKey::parse("000B02:Patch.esp");
  std::size_t count = 0;
  for (const auto& hit : fo4::collect_form_links(plugin)) { if (hit.record == note && hit.subrecord == fo4::Signature::from_string("SNAM")) ++count; }
  return count;
}
}  // namespace
TEST(WP9MiscRowsB, NewScalarRowsHaveXEditOffsetsStorageAndPayloadFloor) {
  for (const auto& row : k_scalar_rows) {
    SCOPED_TRACE(row.path);
    const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string(row.record), row.path);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->scalar.subrecord, fo4::Signature::from_string(row.subrecord));
    EXPECT_EQ(field->scalar.offset, row.offset);
    EXPECT_EQ(field->scalar.storage, row.storage);
    EXPECT_EQ(field->scalar.minimum_payload_size, row.minimum_payload_size);
    EXPECT_TRUE(field->scalar.embedded);
  }
}
TEST(WP9MiscRowsB, DecalAndMaterialRowsReadTheirPayloadBytes) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const Bytes red{std::byte{0x11}};
  const Bytes green{std::byte{0x22}};
  const Bytes blue{std::byte{0x33}};
  const Bytes flags{std::byte{0x03}};
  EXPECT_EQ(scalar_bytes(plugin, "IPCT", "000A01:Patch.esp", "IPCT\\DecalColorRed"), red);
  EXPECT_EQ(scalar_bytes(plugin, "IPCT", "000A01:Patch.esp", "IPCT\\DecalColorGreen"), green);
  EXPECT_EQ(scalar_bytes(plugin, "IPCT", "000A01:Patch.esp", "IPCT\\DecalColorBlue"), blue);
  EXPECT_EQ(scalar_bytes(plugin, "IPCT", "000A01:Patch.esp", "IPCT\\DecalFlags"), flags);
  const Bytes threshold{std::byte{0x7F}, std::byte{0x00}};
  EXPECT_EQ(scalar_bytes(plugin, "IPCT", "000A01:Patch.esp", "IPCT\\DecalAlphaThreshold"), threshold);
  const Bytes normal_dampener{std::byte{0x00}, std::byte{0x00}, std::byte{0x80}, std::byte{0x3F}};
  EXPECT_EQ(scalar_bytes(plugin, "MATO", "000A02:Patch.esp", "MATO\\NormalDampener"), normal_dampener);
  EXPECT_TRUE(scalar_bytes(plugin, "MATO", "000A02:Patch.esp", "MATO\\SinglePassColorRed").empty());
  EXPECT_TRUE(scalar_bytes(plugin, "MATO", "000A02:Patch.esp", "MATO\\SinglePass").empty());
  const Bytes single_pass{std::byte{0x01}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00}};
  EXPECT_EQ(scalar_bytes(plugin, "MATO", "000A03:Patch.esp", "MATO\\SinglePass"), single_pass);
  EXPECT_EQ(scalar_bytes(plugin, "MATO", "000A03:Patch.esp", "MATO\\SinglePassColorRed").size(), 4u);
}
TEST(WP9MiscRowsB, NoteTargetRowsAreGuardedByDnamType) {
  for (const auto& row : k_note_rows) {
    SCOPED_TRACE(row.path);
    const auto field = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("NOTE"), row.path);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->subrecord, fo4::Signature::from_string("SNAM"));
    EXPECT_EQ(field->offset, 0u);
    EXPECT_FALSE(field->nullable);
    EXPECT_EQ(field->address.when.subrecord, fo4::Signature::from_string("DNAM"));
    EXPECT_EQ(field->address.when.count, 1u);
    EXPECT_EQ(field->address.when.equals[0], row.note_type);
    EXPECT_FALSE(field->address.when.match_absent);
    const auto targets = fo4::schema::formlink_field_targets(*field);
    ASSERT_EQ(targets.size(), 1u);
    EXPECT_EQ(targets[0], fo4::Signature::from_string(row.target));
  }
}
TEST(WP9MiscRowsB, LightPreviewTransformRetargetsAndRejectsNull) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto field = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("LIGH"), "LIGH\\PreviewTransform");
  ASSERT_TRUE(field.has_value());
  EXPECT_EQ(field->subrecord, fo4::Signature::from_string("PTRN"));
  EXPECT_FALSE(field->nullable);
  EXPECT_EQ(field->payload_sizes[0], 4u);
  const auto targets = fo4::schema::formlink_field_targets(*field);
  ASSERT_EQ(targets.size(), 1u);
  EXPECT_EQ(targets[0], fo4::Signature::from_string("TRNS"));
  const auto key = fo4::FormKey::parse("000A04:Patch.esp");
  EXPECT_EQ(sub_bytes(plugin, "000A04:Patch.esp", "PTRN"), u32_bytes(0x00000B10));
  const auto target = fo4::FormKey::parse("000A20:Objects.esp");
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *field, target), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(sub_bytes(reread, "000A04:Patch.esp", "PTRN"), u32_bytes(0x01000A20));
  const fo4::FormKey none{};
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, key, *field, none), fo4::schema::FormLinkFieldError);
}
TEST(WP9MiscRowsB, NoteSnamIsGuardedByDnamType) {
  auto voice_note = fo4::read_plugin(make_note_plugin(1, u32_bytes(raw_id(0x0B01))), "Patch.esp");
  const auto scene = fo4::FormKey::parse("000B01:Patch.esp");
  const auto other = fo4::FormKey::parse("000A20:Objects.esp");
  EXPECT_EQ(note_link(voice_note, "NOTE\\VoiceTarget", scene), fo4::FormLinkFieldMutationStatus::unchanged);
  EXPECT_EQ(note_link(voice_note, "NOTE\\SoundTarget", other), fo4::FormLinkFieldMutationStatus::subrecord_missing);
  EXPECT_EQ(note_link(voice_note, "NOTE\\TerminalTarget", other), fo4::FormLinkFieldMutationStatus::subrecord_missing);
  EXPECT_EQ(note_snam_hits(voice_note), 1u);
  auto program_note = fo4::read_plugin(make_note_plugin(2, {}), "Patch.esp");
  EXPECT_EQ(note_link(program_note, "NOTE\\SoundTarget", other), fo4::FormLinkFieldMutationStatus::subrecord_missing);
  EXPECT_EQ(note_link(program_note, "NOTE\\VoiceTarget", other), fo4::FormLinkFieldMutationStatus::subrecord_missing);
  EXPECT_EQ(note_link(program_note, "NOTE\\TerminalTarget", other), fo4::FormLinkFieldMutationStatus::subrecord_missing);
  EXPECT_EQ(note_snam_hits(program_note), 0u);
}
}  // namespace sec_test_wp9_misc_rows_b

namespace sec_test_config_records {
using fo4::test::esm::f32; using fo4::test::esm::u32; using fo4::test::esm::zeros; using fo4::test::esm::u8;
using fo4::test::esm::Bytes; using fo4::test::esm::zstr;
namespace {
struct Sub {
  std::string_view signature;
  Bytes data;
};
Bytes i32(std::int32_t value) {
  fo4::test::ByteWriter out;
  out.i32(value);
  return out.bytes;
}
fo4::FormKey key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Patch.esp"), fo4::LocalFormId{local}};
}
void write_body(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t form_id, const std::vector<Sub>& subrecords) {
  const auto record = fo4::test::begin_record(out, signature, 0, form_id);
  for (const auto& subrecord : subrecords) {
    fo4::test::write_subrecord(out, subrecord.signature, std::span<const std::byte>{subrecord.data});
  }
  fo4::test::end_record(out, record);
}
void write_record(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t form_id, const std::vector<Sub>& subrecords) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  write_body(out, signature, form_id, subrecords);
  fo4::test::end_group(out, group);
}
// source:wbDefinitionsFO4.pas @01a11729; fixture payloads must match the R1 rows in fields.json.
std::vector<std::byte> make_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 2304, 1.0f, 0u);
  write_record(out, "GLOB", 2049, {{"EDID", zstr("RadicleGlobal")}, {"FNAM", u8(102)}, {"FLTV", f32(1.5f)}});
  write_record(out, "GMST", 2050, {{"EDID", zstr("fRadicleSetting")}, {"DATA", f32(0.5f)}});
  write_record(out, "GMST", 2051, {{"EDID", zstr("iRadicleCount")}, {"DATA", i32(7)}});
  write_record(out, "GMST", 2052, {{"EDID", zstr("bRadicleFlag")}, {"DATA", u32(1)}});
  write_record(out, "KYWD", 2053, {{"EDID", zstr("RadicleKeyword")}, {"CNAM", zeros(4)}, {"DNAM", zstr("notes")}, {"TNAM", u32(2)}, {"DATA", u32(2054)}, {"NNAM", zstr("legacy")}});
  write_record(out, "AORU", 2054, {{"EDID", zstr("RadicleAttraction")}});
  write_record(out, "AORU", 2070, {{"EDID", zstr("RadicleAttractionTwo")}});
  write_record(out, "KSSM", 2055, {{"EDID", zstr("RadicleSound")}, {"DNAM", u32(2056)}, {"ENAM", u32(2056)}, {"VNAM", u32(2056)}, {"TNAM", f32(1.25f)}, {"KNAM", u32(2053)}});
  write_record(out, "SNDR", 2056, {{"EDID", zstr("RadicleSoundDescriptor")}});
  write_record(out, "SNDR", 2071, {{"EDID", zstr("RadicleSoundDescriptorTwo")}});
  write_record(out, "KYWD", 2072, {{"EDID", zstr("RadicleKeywordTwo")}});
  write_record(out, "CLFM", 2057, {{"EDID", zstr("RadicleColor")}, {"CNAM", u32(16711935)}, {"FNAM", u32(3)}});
  write_record(out, "LCRT", 2058, {{"EDID", zstr("RadicleLocation")}, {"CNAM", zeros(4)}, {"TNAM", u32(1)}});
  write_record(out, "VTYP", 2059, {{"EDID", zstr("RadicleVoice")}, {"DNAM", u8(3)}});
  write_record(out, "AACT", 2060, {{"EDID", zstr("RadicleAction")}, {"CNAM", zeros(4)}, {"DNAM", zstr("notes")}, {"TNAM", u32(0)}, {"DATA", u32(2054)}});
  write_record(out, "DFOB", 2061, {{"EDID", zstr("RadicleDefault")}, {"DATA", u32(2054)}});
  write_record(out, "MISC", 2076, {{"EDID", zstr("RadicleDefaultObject")}});
  write_record(out, "OTFT", 2062, {{"EDID", zstr("RadicleOutfit")}, {"INAM", u32(2063)}});
  write_record(out, "CMPO", 2063, {{"EDID", zstr("RadicleComponent")}, {"OBND", zeros(12)}, {"CUSD", u32(2056)}, {"DATA", u32(10)}, {"MNAM", u32(2064)}, {"GNAM", u32(2049)}});
  write_record(out, "MISC", 2064, {{"EDID", zstr("RadicleScrap")}});
  write_record(out, "MISC", 2073, {{"EDID", zstr("RadicleScrapTwo")}});
  const auto quests = fo4::test::begin_group(out, "QUST", 0);
  write_body(out, "QUST", 2066, {{"EDID", zstr("RadicleQuest")}});
  const auto children = fo4::test::begin_group(out, "QUST", 10);
  out.patch_u32(children + 8, 2066);
  write_body(out, "DLBR", 2065, {{"EDID", zstr("RadicleBranch")}, {"QNAM", u32(2066)}, {"TNAM", u32(0)}, {"DNAM", u32(1)}, {"SNAM", u32(2067)}});
  write_body(out, "DLBR", 2075, {{"EDID", zstr("RadicleBranchTwo")}, {"QNAM", u32(2066)}, {"SNAM", u32(2074)}});
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, quests);
  write_record(out, "DIAL", 2067, {{"EDID", zstr("RadicleTopic")}});
  write_record(out, "DIAL", 2074, {{"EDID", zstr("RadicleTopicTwo")}});
  write_record(out, "DLVW", 2068, {{"EDID", zstr("RadicleView")}, {"QNAM", u32(2066)}, {"BNAM", u32(2065)}});
  write_record(out, "DMGT", 2069, {{"EDID", zstr("RadicleDamage")}, {"DNAM", zeros(8)}});
  return out.bytes;
}
fo4::Plugin load() { return fo4::read_plugin(make_plugin(), "Patch.esp"); }
fo4::schema::ScalarFieldDescriptor scalar(std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(path);
  if (!field) throw std::invalid_argument("unknown scalar row " + std::string(path));
  return *field;
}
fo4::schema::FormLinkFieldDescriptor link(std::string_view path) {
  const auto field = fo4::schema::formlink_field_descriptor(path);
  if (!field) throw std::invalid_argument("unknown FormLink row " + std::string(path));
  return *field;
}
fo4::schema::FormLinkListDescriptor list(std::string_view record, std::string_view path) {
  const auto descriptor = fo4::schema::formlink_list_descriptor(fo4::Signature::from_string(record), path);
  if (!descriptor) throw std::invalid_argument("unknown FormLink list row " + std::string(path));
  return *descriptor;
}
Bytes payload(const fo4::Plugin& plugin, std::uint32_t local, std::string_view signature) {
  const auto* record = fo4::find_record(plugin, key(local));
  if (record == nullptr) return {};
  for (const auto& subrecord : record->subrecords) { if (subrecord.signature == fo4::Signature::from_string(signature)) return subrecord.data; }
  return {};
}
bool slot_valid(const fo4::Plugin& plugin, std::uint32_t local, std::string_view path) {
  const auto field = scalar(path);
  const auto* record = fo4::find_record(plugin, key(local));
  return fo4::schema::resolve_field_slots(*record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address) .slots.at(0) .valid;
}
}  // namespace
TEST(ConfigRecordsSynthetic, GlobalAndGameSettingRowsWriteOnlyTheirOwnPayload) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2049), scalar("GLOB\\Type"), 0, "98"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2049), scalar("GLOB\\Value"), 0, "2.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2050), scalar("GMST\\FloatValue"), 0, "2"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2050), scalar("GMST\\IntegerValue"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2050), scalar("GMST\\BooleanValue"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2051), scalar("GMST\\IntegerValue"), 0, "-3"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2052), scalar("GMST\\BooleanValue"), 0, "0"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 2049, "FNAM"), u8(98));
  EXPECT_EQ(payload(reread, 2049, "FLTV"), f32(2.5f));
  EXPECT_EQ(fo4::record_field_count(reread, key(2049), "GLOB\\Type"), 1u);
  EXPECT_EQ(fo4::record_field_count(reread, key(2049), "GLOB\\Value"), 1u);
  EXPECT_EQ(payload(reread, 2050, "DATA"), f32(2.0f));
  EXPECT_EQ(payload(reread, 2051, "DATA"), i32(-3));
  EXPECT_EQ(payload(reread, 2052, "DATA"), u32(0));
  EXPECT_EQ(fo4::record_field_count(reread, key(2050), "GMST\\FloatValue"), 1u);
  EXPECT_TRUE(slot_valid(reread, 2050, "GMST\\FloatValue"));
  EXPECT_EQ(fo4::record_field_count(reread, key(2050), "GMST\\IntegerValue"), 1u);
  EXPECT_FALSE(slot_valid(reread, 2050, "GMST\\IntegerValue"));
  EXPECT_EQ(fo4::record_field_count(reread, key(2051), "GMST\\IntegerValue"), 1u);
  EXPECT_TRUE(slot_valid(reread, 2051, "GMST\\IntegerValue"));
  EXPECT_EQ(fo4::record_field_count(reread, key(2052), "GMST\\BooleanValue"), 1u);
  EXPECT_TRUE(slot_valid(reread, 2052, "GMST\\BooleanValue"));
}
TEST(ConfigRecordsSynthetic, KeywordAndActionRowsWriteStringsEnumsAndLinks) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_string(plugin, key(2053), "KYWD\\Notes", 0, "edited"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2053), scalar("KYWD\\Type"), 0, "6"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(2053), link("KYWD\\AttractionRule"), key(2070)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key(2060), "AACT\\Notes", 0, "edited"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2060), scalar("AACT\\Type"), 0, "6"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(2060), link("AACT\\AttractionRule"), key(2070)), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 2053, "DNAM"), zstr("edited"));
  EXPECT_EQ(payload(reread, 2053, "TNAM"), u32(6));
  EXPECT_EQ(payload(reread, 2053, "DATA"), u32(2070));
  EXPECT_EQ(fo4::record_field_count(reread, key(2053), "KYWD\\LegacyDisplayName"), 1u);
  EXPECT_EQ(payload(reread, 2060, "DNAM"), zstr("edited"));
  EXPECT_EQ(payload(reread, 2060, "TNAM"), u32(6));
  EXPECT_EQ(payload(reread, 2060, "DATA"), u32(2070));
}
TEST(ConfigRecordsSynthetic, SoundCountAndSmallScalarRowsWriteTheirBytes) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2055), scalar("KSSM\\VATSThreshold"), 0, "2.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(2055), link("KSSM\\PrimaryDescriptor"), key(2071)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element(plugin, key(2055), list("KSSM", "KSSM\\Keywords"), 0, key(2072)),
            fo4::schema::FormLinkListMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2057), scalar("CLFM\\ColorIndex"), 0, "255"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2057), scalar("CLFM\\Flags"), 0, "5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2058), scalar("LCRT\\Type"), 0, "16"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2059), scalar("VTYP\\Flags"), 0, "1"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 2055, "TNAM"), f32(2.5f));
  EXPECT_EQ(payload(reread, 2055, "DNAM"), u32(2071));
  EXPECT_EQ(payload(reread, 2055, "KNAM"), u32(2072));
  EXPECT_EQ(fo4::record_field_count(reread, key(2055), "KSSM\\ExteriorTail"), 1u);
  EXPECT_EQ(fo4::record_field_count(reread, key(2055), "KSSM\\VATSDescriptor"), 1u);
  EXPECT_EQ(payload(reread, 2057, "CNAM"), u32(255));
  EXPECT_EQ(payload(reread, 2057, "FNAM"), u32(5));
  EXPECT_EQ(payload(reread, 2058, "TNAM"), u32(16));
  EXPECT_EQ(payload(reread, 2059, "DNAM"), u8(1));
}
TEST(ConfigRecordsSynthetic, CompositeAndDialogueLinkRowsWriteTheirPayloads) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2063), scalar("CMPO\\AutoCalcValue"), 0, "20"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(2063), link("CMPO\\ScrapItem"), key(2073)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2065), scalar("DLBR\\Category"), 0, "1"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2065), scalar("DLBR\\Flags"), 0, "6"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(2065), link("DLBR\\StartingTopic"), key(2074)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(2068), link("DLVW\\Branch"), key(2075)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element(plugin, key(2061), list("DFOB", "DFOB\\Object"), 0, key(2076)),
            fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 2063, "DATA"), u32(20));
  EXPECT_EQ(payload(reread, 2063, "MNAM"), u32(2073));
  EXPECT_EQ(fo4::record_field_count(reread, key(2063), "CMPO\\ModScrapScalar"), 1u);
  EXPECT_EQ(fo4::record_field_count(reread, key(2063), "CMPO\\CraftingSound"), 1u);
  EXPECT_EQ(payload(reread, 2065, "TNAM"), u32(1));
  EXPECT_EQ(payload(reread, 2065, "DNAM"), u32(6));
  EXPECT_EQ(payload(reread, 2065, "SNAM"), u32(2074));
  EXPECT_EQ(fo4::record_field_count(reread, key(2065), "DLBR\\Quest"), 1u);
  EXPECT_EQ(payload(reread, 2068, "BNAM"), u32(2075));
  EXPECT_EQ(fo4::record_field_count(reread, key(2068), "DLVW\\Quest"), 1u);
  EXPECT_EQ(payload(reread, 2061, "DATA"), u32(2076));
}
TEST(ConfigRecordsSynthetic, RecordsWithoutFlatRowsExposeNone) {
  EXPECT_TRUE(fo4::schema::scalar_fields(fo4::Signature::from_string("OTFT")).empty());
  EXPECT_TRUE(fo4::schema::formlink_fields(fo4::Signature::from_string("OTFT")).empty());
}
}  // namespace sec_test_config_records

namespace sec_test_nested_formlink_lists {
namespace {
std::vector<std::byte> subgraph_plugin(bool malformed_terminator = false, bool malformed_second_actor = false) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 4, 0x804, 1.0f, 0, 131);
  const auto keyword_group = fo4::test::begin_group(out, "KYWD", 0);
  auto keyword = fo4::test::begin_record(out, "KYWD", 0, 0x00000800, 131);
  fo4::test::end_record(out, keyword);
  keyword = fo4::test::begin_record(out, "KYWD", 0, 0x00000801, 131);
  fo4::test::end_record(out, keyword);
  fo4::test::end_group(out, keyword_group);
  const auto color_group = fo4::test::begin_group(out, "CLFM", 0);
  const auto color = fo4::test::begin_record(out, "CLFM", 0, 0x00000802, 131);
  fo4::test::end_record(out, color);
  fo4::test::end_group(out, color_group);
  const auto race_group = fo4::test::begin_group(out, "RACE", 0);
  const auto race = fo4::test::begin_record(out, "RACE", 0, 0x00000803, 131);
  fo4::test::ByteWriter link;
  link.u32(0x00000800);
  fo4::test::write_subrecord(out, "SAKD", link.bytes);
  const std::vector<std::byte> graph0{
      std::byte{static_cast<unsigned char>('g')}, std::byte{static_cast<unsigned char>('0')}, std::byte{0}};
  fo4::test::write_subrecord(out, "SGNM", graph0);
  fo4::test::write_subrecord(out, "STKD", link.bytes);
  const std::vector<std::byte> sraf0 = malformed_terminator ? std::vector<std::byte>{std::byte{0}, std::byte{0}}
      : std::vector<std::byte>(4, std::byte{0});
  fo4::test::write_subrecord(out, "SRAF", sraf0);
  fo4::test::write_subrecord(out, "SAKD", link.bytes);
  if (malformed_second_actor) {
    const std::vector<std::byte> malformed{std::byte{1}, std::byte{2}};
    fo4::test::write_subrecord(out, "SAKD", malformed);
  } else { fo4::test::write_subrecord(out, "SAKD", link.bytes); }
  const std::vector<std::byte> graph1{
      std::byte{static_cast<unsigned char>('g')}, std::byte{static_cast<unsigned char>('1')}, std::byte{0}};
  fo4::test::write_subrecord(out, "SGNM", graph1);
  const std::vector<std::byte> sraf1(4, std::byte{0});
  fo4::test::write_subrecord(out, "SRAF", sraf1);
  fo4::test::end_record(out, race);
  fo4::test::end_group(out, race_group);
  return out.bytes;
}
std::uint32_t nth_raw_in_group(const fo4::Record& record, std::string_view signature, std::size_t group, std::size_t wanted) {
  const auto sig = fo4::Signature::from_string(signature);
  const auto terminator = fo4::Signature::from_string("SRAF");
  std::size_t current_group = 0;
  std::size_t ordinal = 0;
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature == terminator) {
      if (current_group == group) break;
      ++current_group;
      ordinal = 0;
      continue;
    }
    if (current_group != group || subrecord.signature != sig) continue;
    if (ordinal++ != wanted) continue;
    EXPECT_EQ(subrecord.data.size(), 4u);
    if (subrecord.data.size() != 4) return 0;
    std::uint32_t raw = 0;
    std::memcpy(&raw, subrecord.data.data(), sizeof(raw));
    return raw;
  }
  ADD_FAILURE() << "missing requested nested subrecord ordinal";
  return 0;
}
std::size_t count_in_group(const fo4::Record& record, std::string_view signature, std::size_t group) {
  const auto sig = fo4::Signature::from_string(signature);
  const auto terminator = fo4::Signature::from_string("SRAF");
  std::size_t current_group = 0;
  std::size_t count = 0;
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature == terminator) {
      if (current_group == group) break;
      ++current_group;
      continue;
    }
    if (current_group == group && subrecord.signature == sig) ++count;
  }
  return count;
}
bool has_issue(const std::vector<fo4::schema::PreflightIssue>& issues, std::string_view code) {
  return std::any_of(issues.begin(), issues.end(), [&](const auto& issue) {
    return issue.code == code;
  });
}
}
TEST(NestedFormLinkListSchema, ParsesScopedAndIndexedSubgraphPaths) {
  const auto scoped = fo4::schema::scoped_nested_formlink_list_path( "RACE\\Subgraphs[1]\\TargetKeywords");
  ASSERT_TRUE(scoped.has_value());
  EXPECT_EQ(scoped->container_index, 1u);
  EXPECT_EQ(scoped->descriptor.subrecord, fo4::Signature::from_string("STKD"));
  EXPECT_EQ(scoped->descriptor.terminator, fo4::Signature::from_string("SRAF"));
  EXPECT_TRUE(scoped->descriptor.can_insert);
  const auto indexed = fo4::schema::indexed_nested_formlink_list_path( "RACE\\Subgraphs[1]\\ActorKeywords[1]");
  ASSERT_TRUE(indexed.has_value());
  EXPECT_EQ(indexed->container_index, 1u);
  EXPECT_EQ(indexed->index, 1u);
  ASSERT_EQ(fo4::schema::nested_formlink_list_targets(indexed->descriptor).size(), 1u);
  EXPECT_EQ(fo4::schema::nested_formlink_list_targets(indexed->descriptor)[0], fo4::Signature::from_string("KYWD"));
}
TEST(NestedFormLinkListMutation, ReplacesOnlyRequestedElementInRequestedSubgraph) {
  auto plugin = fo4::read_plugin(subgraph_plugin(), "Subgraphs.esp");
  const auto race_key = fo4::FormKey::parse("000803:Subgraphs.esp");
  const auto keyword = fo4::FormKey::parse("000801:Subgraphs.esp");
  const auto parsed = fo4::schema::indexed_nested_formlink_list_path( "RACE\\Subgraphs[1]\\ActorKeywords[1]");
  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ( fo4::schema::set_record_nested_formlink_list_element( plugin, race_key, parsed->descriptor, parsed->container_index, parsed->index, keyword),
      fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Subgraphs.esp");
  const auto* race = fo4::find_record(reread, race_key);
  ASSERT_NE(race, nullptr);
  EXPECT_EQ(nth_raw_in_group(*race, "SAKD", 0, 0), 0x00000800u);
  EXPECT_EQ(nth_raw_in_group(*race, "SAKD", 1, 0), 0x00000800u);
  EXPECT_EQ(nth_raw_in_group(*race, "SAKD", 1, 1), 0x00000801u);
  EXPECT_EQ(nth_raw_in_group(*race, "STKD", 0, 0), 0x00000800u);
}
TEST(NestedFormLinkListMutation, InsertsIntoEmptyListBeforeRequestedGroupTerminator) {
  auto plugin = fo4::read_plugin(subgraph_plugin(), "Subgraphs.esp");
  const auto race_key = fo4::FormKey::parse("000803:Subgraphs.esp");
  const auto keyword = fo4::FormKey::parse("000801:Subgraphs.esp");
  const auto scoped = fo4::schema::scoped_nested_formlink_list_path( "RACE\\Subgraphs[1]\\TargetKeywords");
  ASSERT_TRUE(scoped.has_value());
  EXPECT_EQ( fo4::schema::insert_record_nested_formlink_list_element( plugin, race_key, scoped->descriptor, scoped->container_index, 0, keyword),
      fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Subgraphs.esp");
  const auto* race = fo4::find_record(reread, race_key);
  ASSERT_NE(race, nullptr);
  EXPECT_EQ(count_in_group(*race, "STKD", 0), 1u);
  EXPECT_EQ(count_in_group(*race, "STKD", 1), 1u);
  EXPECT_EQ(nth_raw_in_group(*race, "STKD", 1, 0), 0x00000801u);
}
TEST(NestedFormLinkListMutation, RemovesOnlyRequestedNestedElement) {
  auto plugin = fo4::read_plugin(subgraph_plugin(), "Subgraphs.esp");
  const auto race_key = fo4::FormKey::parse("000803:Subgraphs.esp");
  const auto scoped = fo4::schema::scoped_nested_formlink_list_path( "RACE\\Subgraphs[1]\\ActorKeywords");
  ASSERT_TRUE(scoped.has_value());
  EXPECT_EQ( fo4::schema::remove_record_nested_formlink_list_element( plugin, race_key, scoped->descriptor, scoped->container_index, 0),
      fo4::schema::FormLinkListMutationStatus::updated);
  const auto* race = fo4::find_record(plugin, race_key);
  ASSERT_NE(race, nullptr);
  EXPECT_EQ(count_in_group(*race, "SAKD", 0), 1u);
  EXPECT_EQ(count_in_group(*race, "SAKD", 1), 1u);
}
TEST(NestedFormLinkListMutation, RejectsWrongTargetTypeAndOutOfRangeGroup) {
  auto plugin = fo4::read_plugin(subgraph_plugin(), "Subgraphs.esp");
  const auto race_key = fo4::FormKey::parse("000803:Subgraphs.esp");
  const auto color = fo4::FormKey::parse("000802:Subgraphs.esp");
  const auto keyword = fo4::FormKey::parse("000801:Subgraphs.esp");
  const auto scoped = fo4::schema::scoped_nested_formlink_list_path( "RACE\\Subgraphs[0]\\ActorKeywords");
  ASSERT_TRUE(scoped.has_value());
  EXPECT_EQ( fo4::schema::insert_record_nested_formlink_list_element( plugin, race_key, scoped->descriptor, 0, 0, color),
      fo4::schema::FormLinkListMutationStatus::target_type_mismatch);
  EXPECT_EQ( fo4::schema::insert_record_nested_formlink_list_element( plugin, race_key, scoped->descriptor, 2, 0, keyword),
      fo4::schema::FormLinkListMutationStatus::container_index_out_of_range);
}
TEST(NestedFormLinkListMutation, MalformedTerminatorOrElementFailsClosed) {
  const auto race_key = fo4::FormKey::parse("000803:Subgraphs.esp");
  const auto keyword = fo4::FormKey::parse("000801:Subgraphs.esp");
  const auto scoped = fo4::schema::scoped_nested_formlink_list_path( "RACE\\Subgraphs[0]\\ActorKeywords");
  ASSERT_TRUE(scoped.has_value());
  auto bad_terminator = fo4::read_plugin(subgraph_plugin(true, false), "Subgraphs.esp");
  EXPECT_THROW( static_cast<void>(fo4::schema::set_record_nested_formlink_list_element( bad_terminator, race_key, scoped->descriptor, 0, 0, keyword)),
      fo4::schema::FormLinkListError);
  auto bad_element = fo4::read_plugin(subgraph_plugin(false, true), "Subgraphs.esp");
  EXPECT_THROW( static_cast<void>(fo4::schema::set_record_nested_formlink_list_element( bad_element, race_key, scoped->descriptor, 1, 1, keyword)),
      fo4::schema::FormLinkListError);
}
TEST(NestedFormLinkListPreflight, ReportsMalformedTerminatorAndElementStorage) {
  const auto race_key = fo4::FormKey::parse("000803:Subgraphs.esp");
  auto bad_terminator = fo4::read_plugin(subgraph_plugin(true, false), "Subgraphs.esp");
  const auto* bad_terminator_race = fo4::find_record(bad_terminator, race_key);
  ASSERT_NE(bad_terminator_race, nullptr);
  const auto terminator_issues = fo4::schema::preflight_record(*bad_terminator_race);
  EXPECT_TRUE(has_issue( terminator_issues, "invalid_nested_formlink_terminator_storage"));
  auto bad_element = fo4::read_plugin(subgraph_plugin(false, true), "Subgraphs.esp");
  const auto* bad_element_race = fo4::find_record(bad_element, race_key);
  ASSERT_NE(bad_element_race, nullptr);
  const auto element_issues = fo4::schema::preflight_record(*bad_element_race);
  EXPECT_TRUE(has_issue( element_issues, "invalid_nested_formlink_list_storage"));
}
}  // namespace sec_test_nested_formlink_lists

namespace sec_test_wp9_small_records {
using fo4::test::esm::f32_bytes; using fo4::test::esm::sig; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes;
using fo4::test::esm::zstr;
namespace {
using Bytes = std::vector<std::byte>;
using Subs = std::vector<std::pair<std::string_view, Bytes>>;
constexpr const char* k_plugin = "Patch.esp";
Bytes slice(const Bytes& data, std::size_t offset, std::size_t size) {
  if (data.size() < offset + size) return {};
  return Bytes(data.begin() + static_cast<std::ptrdiff_t>(offset), data.begin() + static_cast<std::ptrdiff_t>(offset + size));
}
fo4::FormKey key(std::uint32_t local) {
  char text[64];
  std::snprintf(text, sizeof(text), "%06X:%s", local, k_plugin);
  return fo4::FormKey::parse(text);
}
void add_record(ByteWriter& out, std::string_view signature, std::uint32_t form_id, std::uint16_t form_version, const Subs& subs) {
  const auto record = fo4::test::begin_record(out, signature, 0, form_id, form_version);
  for (const auto& [name, data] : subs) fo4::test::write_subrecord(out, name, data);
  fo4::test::end_record(out, record);
}
ByteWriter build_plugin() {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x900, 1.0f, 0);
  const auto astp_group = fo4::test::begin_group(out, "ASTP", 0);
  add_record(out, "ASTP", 0x801, 131, {{"EDID", zstr("Assoc")}, {"MPRT", zstr("Father")}, {"DATA", u32_bytes(0)}});
  fo4::test::end_group(out, astp_group);
  const auto lgtm_group = fo4::test::begin_group(out, "LGTM", 0);
  add_record(out, "LGTM", 0x802, 131, {{"EDID", zstr("Full")}, {"DATA", Bytes(136)}, {"DALC", Bytes(32)}});
  add_record(out, "LGTM", 0x803, 131, {{"EDID", zstr("Short")}, {"DATA", Bytes(92)}, {"DALC", Bytes(32)}});
  add_record(out, "LGTM", 0x804, 20, {{"EDID", zstr("Old")}, {"DATA", Bytes(136)}, {"DALC", Bytes(24)}});
  fo4::test::end_group(out, lgtm_group);
  const Subs parts{{"NAM0", u32_bytes(1)}, {"NAM0", u32_bytes(2)}, {"NAM1", zstr("a.nif")}, {"TNAM", u32_bytes(0)}};
  const auto hdpt_group = fo4::test::begin_group(out, "HDPT", 0);
  for (std::uint32_t id = 0x810; id <= 0x814; ++id) add_record(out, "HDPT", id, 131, parts);
  fo4::test::end_group(out, hdpt_group);
  return out;
}
std::vector<std::string> order(const fo4::Plugin& plugin, const fo4::FormKey& record_key) {
  std::vector<std::string> out;
  const auto* record = fo4::find_record(plugin, record_key);
  if (record == nullptr) return out;
  for (const auto& subrecord : record->subrecords) out.push_back(subrecord.signature.to_string());
  return out;
}
Bytes payload(const fo4::Plugin& plugin, const fo4::FormKey& record_key, std::string_view name) {
  const auto* record = fo4::find_record(plugin, record_key);
  if (record == nullptr) return {};
  for (const auto& subrecord : record->subrecords) { if (subrecord.signature == sig(name)) return subrecord.data; }
  ADD_FAILURE() << name;
  return {};
}
bool authoring_clean(const fo4::Plugin& plugin, const fo4::FormKey& record_key) {
  for (const auto& issue : fo4::schema::preflight_authoring_record(plugin, record_key)) {
    if (issue.severity == fo4::schema::PreflightSeverity::error) return false;
  }
  return true;
}
fo4::schema::ScalarFieldDescriptor scalar(std::string_view record, std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(sig(record), path);
  EXPECT_TRUE(field.has_value()) << path;
  return field.value_or(fo4::schema::ScalarFieldDescriptor{});
}
}  // namespace
TEST(WP9SmallRecords, FormListAuthoringCreatesAnEmptyListAndRefusesLinks) {
  const auto out = build_plugin();
  auto plugin = fo4::read_plugin(out.bytes, k_plugin);
  const auto constraint = fo4::schema::record_authoring_constraint(sig("FLST"));
  ASSERT_TRUE(constraint.has_value());
  const auto rules = fo4::schema::authoring_subrecords(*constraint);
  ASSERT_EQ(rules.size(), 3u);
  EXPECT_EQ(rules[0].signature, sig("EDID"));
  EXPECT_EQ(rules[0].minimum, 1);
  EXPECT_EQ(rules[1].signature, sig("FULL"));
  EXPECT_EQ(rules[1].maximum, 1);
  EXPECT_EQ(rules[2].signature, sig("LNAM"));
  EXPECT_EQ(rules[2].maximum, 65535);
  EXPECT_TRUE(fo4::schema::is_localized_field(sig("FLST"), sig("FULL")));
  const auto created = fo4::create_record(plugin, sig("FLST"), "NewList");
  ASSERT_EQ(created.status, fo4::RecordCreateStatus::created);
  EXPECT_EQ(order(plugin, created.key), (std::vector<std::string>{"EDID"}));
  EXPECT_EQ(payload(plugin, created.key, "EDID"), zstr("NewList"));
  EXPECT_EQ(fo4::add_record_subrecord(plugin, created.key, sig("LNAM")), fo4::SubrecordAddStatus::not_authorable);
  EXPECT_EQ(fo4::add_record_subrecord(plugin, created.key, sig("FULL")), fo4::SubrecordAddStatus::no_default);
  EXPECT_TRUE(authoring_clean(plugin, created.key));
}
TEST(WP9SmallRecords, AssociationTypeCreatesFlagsAndRoundTripsItsTitles) {
  const auto out = build_plugin();
  auto plugin = fo4::read_plugin(out.bytes, k_plugin);
  const auto constraint = fo4::schema::record_authoring_constraint(sig("ASTP"));
  ASSERT_TRUE(constraint.has_value());
  const auto rules = fo4::schema::authoring_subrecords(*constraint);
  ASSERT_EQ(rules.size(), 6u);
  EXPECT_EQ(rules.back().signature, sig("DATA"));
  EXPECT_EQ(rules.back().minimum, 1);
  EXPECT_EQ(rules.back().default_bytes().size(), 4u);
  const auto created = fo4::create_record(plugin, sig("ASTP"), "NewAssociation");
  ASSERT_EQ(created.status, fo4::RecordCreateStatus::created);
  EXPECT_EQ(order(plugin, created.key), (std::vector<std::string>{"EDID", "DATA"}));
  EXPECT_EQ(payload(plugin, created.key, "DATA"), Bytes(4));
  EXPECT_EQ(fo4::add_record_subrecord(plugin, created.key, sig("MPRT")), fo4::SubrecordAddStatus::no_default);
  EXPECT_EQ(fo4::set_record_string(plugin, key(0x801), "ASTP\\MaleParentTitle", 0, "Sire"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(0x801), scalar("ASTP", "ASTP\\Flags"), 0, "1"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), k_plugin);
  EXPECT_EQ(payload(reread, key(0x801), "MPRT"), zstr("Sire"));
  EXPECT_EQ(payload(reread, key(0x801), "DATA"), u32_bytes(1));
  EXPECT_TRUE(authoring_clean(reread, key(0x801)));
  const auto flags = scalar("ASTP", "ASTP\\Flags");
  EXPECT_EQ(flags.scalar.presentation, fo4::schema::ScalarPresentation::flags);
  EXPECT_EQ(flags.scalar.names.size(), 1u);
}
TEST(WP9SmallRecords, LightingTailRowsFollowFormVersionAndPayloadLength) {
  const auto out = build_plugin();
  auto plugin = fo4::read_plugin(out.bytes, k_plugin);
  const auto fog_max = scalar("LGTM", "LGTM\\FogMax");
  EXPECT_EQ(fog_max.scalar.offset, 76u);
  EXPECT_EQ(fog_max.scalar.min_form_version, 30);
  EXPECT_EQ(fog_max.scalar.minimum_payload_size, 80u);
  EXPECT_EQ(scalar("LGTM", "LGTM\\UnusedAmbientXPlusRed").scalar.min_form_version, 0);
  const auto fresnel = scalar("LGTM", "LGTM\\AmbientFresnelPower");
  EXPECT_EQ(fresnel.scalar.subrecord, sig("DALC"));
  EXPECT_EQ(fresnel.scalar.minimum_payload_size, 32u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(0x802), fog_max, 0, "2"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(0x802), fresnel, 0, "1"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(0x803), scalar("LGTM", "LGTM\\FarHeightRange"), 0, "3"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(0x803), scalar("LGTM", "LGTM\\NearHeightRange"), 0, "3"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(0x803), scalar("LGTM", "LGTM\\FogFarColorRed"), 0, "5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(0x804), fog_max, 0, "2"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(0x804), scalar("LGTM", "LGTM\\AmbientSpecularRed"), 0, "9"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(0x804), scalar("LGTM", "LGTM\\UnusedAmbientXPlusRed"), 0, "9"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(0x804), scalar("LGTM", "LGTM\\AmbientXPlusRed"), 0, "9"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), k_plugin);
  EXPECT_EQ(slice(payload(reread, key(0x802), "DATA"), 76, 4), f32_bytes(2.0f));
  EXPECT_EQ(slice(payload(reread, key(0x802), "DALC"), 28, 4), f32_bytes(1.0f));
  EXPECT_EQ(slice(payload(reread, key(0x803), "DATA"), 72, 1), (Bytes{std::byte{5}}));
  EXPECT_EQ(payload(reread, key(0x803), "DATA").size(), 92u);
  EXPECT_EQ(slice(payload(reread, key(0x804), "DATA"), 40, 1), (Bytes{std::byte{9}}));
  EXPECT_EQ(slice(payload(reread, key(0x804), "DALC"), 0, 1), (Bytes{std::byte{9}}));
  EXPECT_EQ(payload(reread, key(0x804), "DALC").size(), 24u);
}
TEST(WP9SmallRecords, LightingTemplateCreatesWithAuthoredTailAndDalc) {
  const auto out = build_plugin();
  auto plugin = fo4::read_plugin(out.bytes, k_plugin);
  const auto created = fo4::create_record(plugin, sig("LGTM"), "NewLight");
  ASSERT_EQ(created.status, fo4::RecordCreateStatus::created);
  EXPECT_EQ(order(plugin, created.key), (std::vector<std::string>{"EDID", "DATA", "DALC"}));
  EXPECT_EQ(payload(plugin, created.key, "DATA").size(), 136u);
  EXPECT_EQ(payload(plugin, created.key, "DALC").size(), 32u);
  EXPECT_EQ(slice(payload(plugin, created.key, "DATA"), 28, 4), f32_bytes(1.0f));
  EXPECT_EQ(slice(payload(plugin, created.key, "DATA"), 96, 4), f32_bytes(10000.0f));
  EXPECT_EQ(slice(payload(plugin, created.key, "DALC"), 28, 4), f32_bytes(1.0f));
  EXPECT_TRUE(authoring_clean(plugin, created.key));
  EXPECT_EQ(fo4::set_record_scalar(plugin, created.key, scalar("LGTM", "LGTM\\FarHeightRange"), 0, "7"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), k_plugin);
  EXPECT_EQ(slice(payload(reread, created.key, "DATA"), 76, 4), f32_bytes(1.0f));
  EXPECT_EQ(slice(payload(reread, created.key, "DATA"), 132, 4), f32_bytes(7.0f));
  EXPECT_TRUE(authoring_clean(reread, created.key));
}
TEST(WP9SmallRecords, HeadPartPairEditsFollowTheExplicitEditableRules) {
  const auto out = build_plugin();
  auto plugin = fo4::read_plugin(out.bytes, k_plugin);
  constexpr std::uint8_t k_part_type[] = {0, 0, 0, 0};
  constexpr std::uint8_t k_part_file[] = {0};
  const fo4::schema::SubrecordAuthoringConstraint rules[] = {
      {sig("NAM0"), 0, 65535, k_part_type, 4, true, false}, {sig("NAM1"), 0, 65535, k_part_file, 1, true, false}, {sig("TNAM"), 0, 1, nullptr, 0, false, false},
  };
  const std::vector<std::string> imbalanced{"NAM0", "NAM0", "NAM1", "TNAM"};
  EXPECT_EQ(fo4::add_record_subrecord(plugin, key(0x810), sig("NAM0"), rules), fo4::SubrecordAddStatus::unknown_order);
  EXPECT_EQ(order(plugin, key(0x810)), imbalanced);
  EXPECT_EQ(fo4::add_record_subrecord(plugin, key(0x811), sig("NAM1"), rules), fo4::SubrecordAddStatus::added);
  EXPECT_EQ(order(plugin, key(0x811)), (std::vector<std::string>{"NAM0", "NAM0", "NAM1", "NAM1", "TNAM"}));
  EXPECT_EQ(fo4::remove_record_subrecord(plugin, key(0x812), sig("NAM0"), 0, rules), fo4::SubrecordRemoveStatus::removed);
  EXPECT_EQ(order(plugin, key(0x812)), (std::vector<std::string>{"NAM0", "NAM1", "TNAM"}));
  EXPECT_EQ(fo4::remove_record_subrecord(plugin, key(0x813), sig("NAM1"), 0, rules), fo4::SubrecordRemoveStatus::unknown_order);
  EXPECT_EQ(order(plugin, key(0x813)), imbalanced);
  EXPECT_EQ(fo4::remove_record_subrecord(plugin, key(0x814), sig("TNAM"), 0, rules), fo4::SubrecordRemoveStatus::removed);
  EXPECT_EQ(order(plugin, key(0x814)), (std::vector<std::string>{"NAM0", "NAM0", "NAM1"}));
}
}  // namespace sec_test_wp9_small_records
