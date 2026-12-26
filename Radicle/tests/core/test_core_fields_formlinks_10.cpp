#include "core_test_common.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/record_constraints.hpp"
#include <cstdio>
#include "fo4/c_api.h"
#include "fo4/c_api_schema.h"
#include "fo4/schema/editor_schemas.hpp"
#include <nlohmann/json.hpp>
#include "fo4/schema/form_links.hpp"
#include "fo4/plugin/maintenance.hpp"
namespace sec_test_record_name {
namespace {
using Sub = std::pair<std::string, std::vector<std::byte>>;
using Subs = std::vector<Sub>;
constexpr const char* k_plugin = "Name.esp";
constexpr std::uint32_t k_localized_flag = 0x80;
std::vector<std::byte> bytes_of(std::string_view text) {
  std::vector<std::byte> out;
  for (const char ch : text) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  return out;
}
std::vector<std::byte> zstr(std::string_view text) {
  auto out = bytes_of(text);
  out.push_back(std::byte{0});
  return out;
}
std::vector<std::byte> id_bytes(std::uint32_t id) {
  std::vector<std::byte> out(4);
  std::memcpy(out.data(), &id, 4);
  return out;
}
std::vector<std::byte> filled(std::size_t size, std::uint8_t value) {
  return std::vector<std::byte>(size, std::byte{value});
}
struct Entry {
  std::string signature;
  std::uint32_t form_id;
  Subs subs;
};
std::vector<std::byte> build(const std::vector<Entry>& entries, std::uint32_t tes4_flags = 0) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", tes4_flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  std::vector<std::string> done;
  for (const auto& top : entries) {
    if (std::find(done.begin(), done.end(), top.signature) != done.end()) continue;
    done.push_back(top.signature);
    const auto group = fo4::test::begin_group(out, top.signature, 0);
    for (const auto& entry : entries) {
      if (entry.signature != top.signature) continue;
      const auto record = fo4::test::begin_record(out, entry.signature, 0, entry.form_id);
      for (const auto& [name, data] : entry.subs) fo4::test::write_subrecord(out, name, data);
      fo4::test::end_record(out, record);
    }
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
fo4::FormKey key(std::uint32_t local) {
  char text[64];
  std::snprintf(text, sizeof(text), "%06X:%s", local, k_plugin);
  return fo4::FormKey::parse(text);
}
std::vector<std::string> order(const fo4::Plugin& plugin, std::uint32_t local) {
  std::vector<std::string> out;
  const auto* record = fo4::find_record(plugin, key(local));
  if (record == nullptr) return out;
  for (const auto& sub : record->subrecords) out.push_back(sub.signature.to_string());
  return out;
}
const std::vector<std::byte>* payload(const fo4::Plugin& plugin, std::uint32_t local, std::string_view sig) {
  const auto* record = fo4::find_record(plugin, key(local));
  if (record == nullptr) return nullptr;
  for (const auto& sub : record->subrecords) {
    if (sub.signature == fo4::Signature::from_string(sig)) return &sub.data;
  }
  return nullptr;
}
fo4::schema::LocalizedString text_name(std::string_view text) {
  fo4::schema::LocalizedString name;
  name.text = std::string(text);
  return name;
}
fo4::schema::LocalizedString id_name(std::uint32_t id) {
  fo4::schema::LocalizedString name;
  name.id = id;
  return name;
}
}  // namespace
// Detects: set_record_full_name must insert an absent FULL after the last listed subrecord before it and before the next listed one, so a WEAP without a name keeps the Creation Kit order.
TEST(RecordName, InsertsAnAbsentFullAtItsAuthoringPosition) {
  auto plugin = fo4::read_plugin(build({{"WEAP", 0x800,
                                         {{"EDID", zstr("Rifle")},
                                          {"OBND", filled(12, 0)},
                                          {"STCP", filled(4, 0)},
                                          {"MODL", zstr("a.nif")},
                                          {"DNAM", filled(4, 0)}}}}),
                                 k_plugin);
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), text_name("Plasma Rifle")),
            fo4::RecordNameStatus::updated);
  EXPECT_EQ(order(plugin, 0x800),
            (std::vector<std::string>{"EDID", "OBND", "STCP", "FULL", "MODL", "DNAM"}));
  EXPECT_EQ(*payload(plugin, 0x800, "FULL"), zstr("Plasma Rifle"));
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), text_name("Plasma Rifle")),
            fo4::RecordNameStatus::unchanged);
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(plugin), k_plugin);
  EXPECT_EQ(*payload(reloaded, 0x800, "FULL"), zstr("Plasma Rifle"));
  EXPECT_EQ(order(reloaded, 0x800), order(plugin, 0x800));
}
// Detects: set_record_full_name must refuse a type with no FULL authoring row and an insertion the authoring marks coupled, without touching the record.
TEST(RecordName, RefusesTypesWithoutAFullRowAndCoupledInsertions) {
  auto plugin = fo4::read_plugin(build({{"GLOB", 0x800, {{"EDID", zstr("G")}}},
                                         {"REFR", 0x801, {{"NAME", filled(4, 0)}}}}),
                                 k_plugin);
  const auto before = order(plugin, 0x800);
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), text_name("x")),
            fo4::RecordNameStatus::not_named_type);
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x801), text_name("x")),
            fo4::RecordNameStatus::not_insertable);
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x802), text_name("x")),
            fo4::RecordNameStatus::record_missing);
  EXPECT_EQ(order(plugin, 0x800), before);
  EXPECT_EQ(order(plugin, 0x801), (std::vector<std::string>{"NAME"}));
}
// Detects: set_record_full_name must write the header FULL of a WEAP with object templates and leave the template-run FULL untouched.
TEST(RecordName, WritesTheHeaderFullBeforeAnObjectTemplateRun) {
  auto plugin = fo4::read_plugin(build({{"WEAP", 0x800,
                                         {{"EDID", zstr("Rifle")},
                                          {"OBND", filled(12, 0)},
                                          {"OBTE", filled(4, 1)},
                                          {"OBTF", zstr("Template")},
                                          {"FULL", zstr("Combo")},
                                          {"OBTS", filled(4, 0)},
                                          {"STOP", filled(4, 0)}}}}),
                                 k_plugin);
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), text_name("Header")),
            fo4::RecordNameStatus::updated);
  EXPECT_EQ(order(plugin, 0x800), (std::vector<std::string>{"EDID", "OBND", "FULL", "OBTE", "OBTF",
                                                             "FULL", "OBTS", "STOP"}));
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), text_name("Renamed")),
            fo4::RecordNameStatus::updated);
  const auto* record = fo4::find_record(plugin, key(0x800));
  ASSERT_NE(record, nullptr);
  std::vector<std::vector<std::byte>> fulls;
  for (const auto& sub : record->subrecords) {
    if (sub.signature == fo4::Signature::from_string("FULL")) fulls.push_back(sub.data);
  }
  ASSERT_EQ(fulls.size(), 2u);
  EXPECT_EQ(fulls[0], zstr("Renamed"));
  EXPECT_EQ(fulls[1], zstr("Combo"));
}
// Detects: set_record_full_name must refuse an existing FULL that is not a NUL-terminated string in a plain plugin and leave its bytes unchanged.
TEST(RecordName, RefusesAnUndecodableExistingFull) {
  auto plugin = fo4::read_plugin(build({{"WEAP", 0x800,
                                         {{"EDID", zstr("Rifle")}, {"FULL", filled(4, 0x78)}}}}),
                                 k_plugin);
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), text_name("Named")),
            fo4::RecordNameStatus::opaque_existing);
  EXPECT_EQ(*payload(plugin, 0x800, "FULL"), filled(4, 0x78));
}
// Detects: an override copied from a localized master into a plain plugin carries a four-byte string ID in FULL; set_record_full_name must replace it with inline text when told the ID is carried over, and must still refuse any other unreadable FULL.
TEST(RecordName, ReplacesACarriedStringIdOnlyWhenAsked) {
  auto plugin = fo4::read_plugin(build({{"WEAP", 0x800, {{"EDID", zstr("Rifle")}, {"FULL", id_bytes(0xABCD)}}},
                                         {"WEAP", 0x801, {{"EDID", zstr("Odd")}, {"FULL", filled(3, 0x78)}}}}),
                                 k_plugin);
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), text_name("Named")), fo4::RecordNameStatus::opaque_existing);
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), text_name("Named"), fo4::CarriedStringId::replace),
            fo4::RecordNameStatus::updated);
  EXPECT_EQ(*payload(plugin, 0x800, "FULL"), zstr("Named"));
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x801), text_name("Named"), fo4::CarriedStringId::replace),
            fo4::RecordNameStatus::opaque_existing);
  EXPECT_EQ(*payload(plugin, 0x801, "FULL"), filled(3, 0x78));
}
// Detects: set_record_full_name must store a localized FULL as a string ID in a localized plugin and refuse inline text there.
TEST(RecordName, LocalizedFullStoresTheStringIdAndRefusesText) {
  auto plugin = fo4::read_plugin(build({{"BOOK", 0x800,
                                         {{"EDID", zstr("Tome")},
                                          {"OBND", filled(12, 0)},
                                          {"DESC", id_bytes(9)}}}},
                                       k_localized_flag),
                                 k_plugin);
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), text_name("Tome")),
            fo4::RecordNameStatus::form_mismatch);
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), id_name(4242)),
            fo4::RecordNameStatus::updated);
  EXPECT_EQ(order(plugin, 0x800), (std::vector<std::string>{"EDID", "OBND", "FULL", "DESC"}));
  EXPECT_EQ(*payload(plugin, 0x800, "FULL"), id_bytes(4242));
}
// Detects: create_record must build a required localized row from a supplied string ID in a localized plugin, refuse it without one.
TEST(RecordName, CreatesRequiredLocalizedRowsFromSuppliedIds) {
  auto plugin = fo4::read_plugin(build({}, k_localized_flag), k_plugin);
  const auto refused = fo4::create_record(plugin, fo4::Signature::from_string("BOOK"), "NoDesc");
  EXPECT_EQ(refused.status, fo4::RecordCreateStatus::no_default);
  const std::vector<fo4::LocalizedRowId> ids{{fo4::Signature::from_string("DESC"), 77u}};
  const auto created = fo4::create_record_with_localized_rows(plugin, fo4::Signature::from_string("BOOK"), "WithDesc", ids);
  ASSERT_EQ(created.status, fo4::RecordCreateStatus::created);
  EXPECT_EQ(order(plugin, created.key.local().value()),
            (std::vector<std::string>{"EDID", "OBND", "DESC", "DATA", "DNAM"}));
  EXPECT_EQ(*payload(plugin, created.key.local().value(), "DESC"), id_bytes(77));
}
// Detects: adding the required OBND to a WEAP must write zero bounds in front of the existing DNAM (a WEAP cannot be created from nothing because its required DNAM has no default).
TEST(RecordName, AddsZeroObjectBoundsToAWeapon) {
  auto plugin = fo4::read_plugin(build({{"WEAP", 0x800, {{"EDID", zstr("Gun")}, {"DNAM", filled(4, 0)}}}}),
                                 k_plugin);
  EXPECT_EQ(fo4::add_record_subrecord(plugin, key(0x800), fo4::Signature::from_string("OBND")),
            fo4::SubrecordAddStatus::added);
  EXPECT_EQ(order(plugin, 0x800), (std::vector<std::string>{"EDID", "OBND", "DNAM"}));
  EXPECT_EQ(*payload(plugin, 0x800, "OBND"), filled(12, 0));
}
// Detects: set_record_full_name must refuse inline text with an embedded NUL and a raw-ID value in a plain plugin, which would write a FULL that is not a single NUL-terminated string.
TEST(RecordName, RefusesNamesThatCannotBeWrittenAsASingleString) {
  auto plugin = fo4::read_plugin(build({{"WEAP", 0x800, {{"EDID", zstr("Rifle")}, {"FULL", zstr("Old")}}}}),
                                 k_plugin);
  fo4::schema::LocalizedString embedded;
  embedded.text = std::string("a\0b", 3);
  fo4::schema::LocalizedString raw;
  raw.raw_id = filled(3, 1);
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), embedded), fo4::RecordNameStatus::invalid_name);
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), raw), fo4::RecordNameStatus::invalid_name);
  EXPECT_EQ(*payload(plugin, 0x800, "FULL"), zstr("Old"));
}
// Detects: set_record_full_name must report unchanged for the same string ID in a localized plugin and leave the plugin's bytes untouched.
TEST(RecordName, SameStringIdInALocalizedPluginIsUnchanged) {
  const auto bytes = build({{"BOOK", 0x800,
                             {{"EDID", zstr("Tome")}, {"FULL", id_bytes(4242)}, {"DESC", id_bytes(9)}}}},
                           k_localized_flag);
  auto plugin = fo4::read_plugin(bytes, k_plugin);
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), id_name(4242)), fo4::RecordNameStatus::unchanged);
  EXPECT_EQ(fo4::write_plugin(plugin), bytes);
}
// Detects: a map-marker name is a string ID in a localized plugin, so set_record_full_name must take the ID form for REFR FULL and refuse inline text that the game would read as an ID.
TEST(RecordName, MapMarkerFullTakesAStringIdInALocalizedPlugin) {
  auto plugin = fo4::read_plugin(build({{"REFR", 0x800, {{"NAME", filled(4, 0)}, {"FULL", id_bytes(0x1A2B3)}}}},
                                       k_localized_flag),
                                 k_plugin);
  EXPECT_TRUE(fo4::schema::is_localized_field(fo4::Signature::from_string("REFR"), fo4::Signature::from_string("FULL")));
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), text_name("Renamed")), fo4::RecordNameStatus::form_mismatch);
  EXPECT_EQ(*payload(plugin, 0x800, "FULL"), id_bytes(0x1A2B3));
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), id_name(5)), fo4::RecordNameStatus::updated);
  EXPECT_EQ(*payload(plugin, 0x800, "FULL"), id_bytes(5));
}
// Detects: every record type with a FULL authoring row must store its name as a string ID in a localized plugin; a type missing from the localized set would get inline text the game reads as an ID.
TEST(RecordName, EveryNamedTypeHasALocalizedFull) {
  const auto full = fo4::Signature::from_string("FULL");
  std::size_t named = 0;
  for (const auto& constraint : fo4::schema::generated_record_authoring_constraints()) {
    const auto rules = fo4::schema::authoring_subrecords(constraint);
    const bool has_full = std::any_of(rules.begin(), rules.end(), [&](const auto& rule) { return rule.signature == full; });
    if (!has_full) continue;
    ++named;
    EXPECT_TRUE(fo4::schema::is_localized_field(constraint.record, full)) << constraint.record.to_string();
  }
  EXPECT_GE(named, 50u);
}
// Detects: on NPC_ the object-template run comes before the name, so set_record_full_name must rename the FULL after STOP, leave the combination FULL alone, and insert an absent name after the run rather than a second FULL ahead of OBTE.
TEST(RecordName, NpcNameSitsAfterTheObjectTemplateRun) {
  auto plugin = fo4::read_plugin(build({{"NPC_", 0x800,
                                         {{"EDID", zstr("Raider")},
                                          {"OBND", filled(12, 0)},
                                          {"ACBS", filled(20, 0)},
                                          {"AIDT", filled(24, 0)},
                                          {"OBTE", filled(4, 1)},
                                          {"OBTF", {}},
                                          {"FULL", zstr("Combo")},
                                          {"OBTS", filled(4, 0)},
                                          {"STOP", {}},
                                          {"CNAM", filled(4, 0)},
                                          {"FULL", zstr("Raider")},
                                          {"DATA", {}}}},
                                        {"NPC_", 0x801,
                                         {{"EDID", zstr("Nameless")},
                                          {"OBND", filled(12, 0)},
                                          {"ACBS", filled(20, 0)},
                                          {"OBTE", filled(4, 1)},
                                          {"OBTF", {}},
                                          {"FULL", zstr("Combo")},
                                          {"OBTS", filled(4, 0)},
                                          {"STOP", {}},
                                          {"CNAM", filled(4, 0)},
                                          {"DATA", {}}}},
                                        {"NPC_", 0x802,
                                         {{"EDID", zstr("Broken")},
                                          {"ACBS", filled(20, 0)},
                                          {"OBTE", filled(4, 1)},
                                          {"OBTF", {}},
                                          {"FULL", zstr("Combo")},
                                          {"OBTS", filled(4, 0)}}}}),
                                 k_plugin);
  const auto fulls = [&](std::uint32_t local) {
    std::vector<std::vector<std::byte>> out;
    for (const auto& sub : fo4::find_record(plugin, key(local))->subrecords) {
      if (sub.signature == fo4::Signature::from_string("FULL")) out.push_back(sub.data);
    }
    return out;
  };
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), text_name("Scavenger")), fo4::RecordNameStatus::updated);
  EXPECT_EQ(order(plugin, 0x800), (std::vector<std::string>{"EDID", "OBND", "ACBS", "AIDT", "OBTE", "OBTF", "FULL",
                                                             "OBTS", "STOP", "CNAM", "FULL", "DATA"}));
  EXPECT_EQ(fulls(0x800), (std::vector<std::vector<std::byte>>{zstr("Combo"), zstr("Scavenger")}));
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x801), text_name("Settler")), fo4::RecordNameStatus::updated);
  EXPECT_EQ(order(plugin, 0x801), (std::vector<std::string>{"EDID", "OBND", "ACBS", "OBTE", "OBTF", "FULL", "OBTS",
                                                             "STOP", "CNAM", "FULL", "DATA"}));
  EXPECT_EQ(fulls(0x801), (std::vector<std::vector<std::byte>>{zstr("Combo"), zstr("Settler")}));
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x802), text_name("x")), fo4::RecordNameStatus::not_insertable);
  EXPECT_EQ(fulls(0x802), (std::vector<std::vector<std::byte>>{zstr("Combo")}));
  const auto read = fo4::record_full_name(plugin, *fo4::find_record(plugin, key(0x800)));
  EXPECT_EQ(read.state, fo4::RecordNameState::present);
  EXPECT_EQ(read.value.text, std::optional<std::string>{"Scavenger"});
  EXPECT_EQ(fo4::record_full_name(plugin, *fo4::find_record(plugin, key(0x802))).state,
            fo4::RecordNameState::absent_not_insertable);
}
// Detects: set_record_full_name must refuse an existing localized FULL that is not a four-byte string ID and leave its bytes unchanged.
TEST(RecordName, WrongSizeLocalizedFullIsOpaqueInALocalizedPlugin) {
  auto plugin = fo4::read_plugin(build({{"BOOK", 0x800, {{"EDID", zstr("Tome")}, {"FULL", filled(3, 0x41)}}}},
                                       k_localized_flag),
                                 k_plugin);
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), id_name(7)), fo4::RecordNameStatus::opaque_existing);
  EXPECT_EQ(*payload(plugin, 0x800, "FULL"), filled(3, 0x41));
}
// Detects: set_record_full_name must refuse to insert a FULL into an LCTN that holds unlisted location-reference rows, whose vanilla position the authoring rows cannot place, and still insert into a bare one.
TEST(RecordName, RefusesToPlaceAFullAmongUnlistedLocationRows) {
  auto plugin = fo4::read_plugin(build({{"LCTN", 0x800, {{"EDID", zstr("Loc")}, {"LCSR", filled(16, 0)}}},
                                         {"LCTN", 0x801, {{"EDID", zstr("Bare")}}}}),
                                 k_plugin);
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x800), text_name("Named")),
            fo4::RecordNameStatus::not_insertable);
  EXPECT_EQ(order(plugin, 0x800), (std::vector<std::string>{"EDID", "LCSR"}));
  EXPECT_EQ(fo4::set_record_full_name(plugin, key(0x801), text_name("Named")), fo4::RecordNameStatus::updated);
  EXPECT_EQ(order(plugin, 0x801), (std::vector<std::string>{"EDID", "FULL"}));
}
}  // namespace sec_test_record_name
namespace sec_test_struct_payload_remap {
namespace {
using Sub = std::pair<std::string_view, std::vector<std::byte>>;
std::vector<std::byte> words(std::initializer_list<std::uint32_t> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}
fo4::test::ByteWriter plugin_with_masters() {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {"Fallout4.esm", "DLC01.esm"});
  return out;
}
void append_record(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t id,
                   const std::vector<Sub>& subs, std::uint16_t form_version = 131) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, id, form_version);
  for (const auto& sub : subs) fo4::test::write_subrecord(out, sub.first, sub.second);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
std::vector<fo4::PluginKey> swapped_masters() {
  return {fo4::PluginKey::from_filename("DLC01.esm"),
          fo4::PluginKey::from_filename("Fallout4.esm")};
}
fo4::Plugin reread_swapped(const fo4::test::ByteWriter& out) {
  auto plugin = fo4::remap_plugin_masters(fo4::read_plugin(out.bytes, "Patch.esp"),
                                          swapped_masters());
  return fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
}
std::vector<std::uint32_t> remapped_words(const fo4::Plugin& plugin, const char* key,
                                          std::string_view signature) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  std::vector<std::uint32_t> values;
  if (record == nullptr) return values;
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() != signature) continue;
    for (std::size_t offset = 0; offset + 4 <= sub.data.size(); offset += 4) {
      std::uint32_t value = 0;
      std::memcpy(&value, sub.data.data() + offset, 4);
      values.push_back(value);
    }
  }
  return values;
}
}  // namespace
TEST(StructPayloadRemap, PackedArraysRemapAndKeepNeighbors) {
  auto out = plugin_with_masters();
  append_record(out, "OTFT", 0x02000100, {{"INAM", words({0x1234, 0x1235})}});
  append_record(out, "COLL", 0x02000101,
                {{"INTV", words({0x5151})}, {"CNAM", words({0x1236, 0x1237})}});
  append_record(out, "RACE", 0x02000102,
                {{"TINL", words({0x5252})}, {"HCLF", words({0x1250, 0x1251})}});
  append_record(out, "CELL", 0x02000103,
                {{"XCLW", words({0x41200000})}, {"XCLR", words({0x1238, 0x1239})}});
  append_record(out, "COBJ", 0x02000104,
                {{"INTV", words({0x00070001})}, {"FNAM", words({0x1240, 0x1241})}});
  const auto reread = reread_swapped(out);
  EXPECT_EQ(remapped_words(reread, "000100:Patch.esp", "INAM"),
            (std::vector<std::uint32_t>{0x01001234, 0x01001235}));
  EXPECT_EQ(remapped_words(reread, "000101:Patch.esp", "CNAM"),
            (std::vector<std::uint32_t>{0x01001236, 0x01001237}));
  EXPECT_EQ(remapped_words(reread, "000101:Patch.esp", "INTV"),
            (std::vector<std::uint32_t>{0x5151}));
  EXPECT_EQ(remapped_words(reread, "000102:Patch.esp", "HCLF"),
            (std::vector<std::uint32_t>{0x01001250, 0x01001251}));
  EXPECT_EQ(remapped_words(reread, "000102:Patch.esp", "TINL"),
            (std::vector<std::uint32_t>{0x5252}));
  EXPECT_EQ(remapped_words(reread, "000103:Patch.esp", "XCLR"),
            (std::vector<std::uint32_t>{0x01001238, 0x01001239}));
  EXPECT_EQ(remapped_words(reread, "000103:Patch.esp", "XCLW"),
            (std::vector<std::uint32_t>{0x41200000}));
  EXPECT_EQ(remapped_words(reread, "000104:Patch.esp", "FNAM"),
            (std::vector<std::uint32_t>{0x01001240, 0x01001241}));
  EXPECT_EQ(remapped_words(reread, "000104:Patch.esp", "INTV"),
            (std::vector<std::uint32_t>{0x00070001}));
}
TEST(StructPayloadRemap, SoundAndCategoryStructsRemapAndKeepScalars) {
  auto out = plugin_with_masters();
  append_record(out, "KSSM", 0x02000200,
                {{"RNAM", words({0x0A, 0x1300})}, {"RNAM", words({0x0B, 0x1301})}});
  append_record(out, "MGEF", 0x02000201, {{"SNDD", words({0x2, 0x1310, 0x5, 0x1311})}});
  append_record(out, "SCSN", 0x02000202,
                {{"CNAM", words({0x1320, 0x3F000000})}, {"CNAM", words({0x1321, 0x3F800000})}});
  const auto reread = reread_swapped(out);
  EXPECT_EQ(remapped_words(reread, "000200:Patch.esp", "RNAM"),
            (std::vector<std::uint32_t>{0x0A, 0x01001300, 0x0B, 0x01001301}));
  EXPECT_EQ(remapped_words(reread, "000201:Patch.esp", "SNDD"),
            (std::vector<std::uint32_t>{0x2, 0x01001310, 0x5, 0x01001311}));
  EXPECT_EQ(remapped_words(reread, "000202:Patch.esp", "CNAM"),
            (std::vector<std::uint32_t>{0x01001320, 0x3F000000, 0x01001321, 0x3F800000}));
}
TEST(StructPayloadRemap, ComponentPairsRemapAndKeepCounts) {
  auto out = plugin_with_masters();
  append_record(out, "COBJ", 0x02000300,
                {{"FVPA", words({0x1330, 3, 0x1331, 1})}});
  append_record(out, "MISC", 0x02000301, {{"CVPA", words({0x1340, 2})}});
  const auto reread = reread_swapped(out);
  EXPECT_EQ(remapped_words(reread, "000300:Patch.esp", "FVPA"),
            (std::vector<std::uint32_t>{0x01001330, 3, 0x01001331, 1}));
  EXPECT_EQ(remapped_words(reread, "000301:Patch.esp", "CVPA"),
            (std::vector<std::uint32_t>{0x01001340, 2}));
}
TEST(StructPayloadRemap, MarkerParamsKeywordRemapsByFormVersion) {
  auto out = plugin_with_masters();
  append_record(out, "FURN", 0x02000310,
                {{"SNAM", words({0x11111111, 0x22222222, 0x33333333, 0x44444444, 0x1350, 0x55,
                                 0x66666666, 0x77777777, 0x88888888, 0x99999999, 0x1353, 0x0})}},
                131);
  append_record(out, "TERM", 0x02000311,
                {{"SNAM", words({0x11111111, 0x22222222, 0x33333333, 0x44444444, 0x1351,
                                 0x55555555, 0x66666666, 0x77777777, 0x88888888, 0x1352})}},
                124);
  append_record(out, "TERM", 0x02000312,
                {{"SNAM", words({0x11111111, 0x22222222, 0x33333333, 0x44444444, 0x1354,
                                 0x55555555})}},
                125);
  const auto reread = reread_swapped(out);
  EXPECT_EQ(remapped_words(reread, "000310:Patch.esp", "SNAM"),
            (std::vector<std::uint32_t>{0x11111111, 0x22222222, 0x33333333, 0x44444444,
                                        0x01001350, 0x55, 0x66666666, 0x77777777, 0x88888888,
                                        0x99999999, 0x01001353, 0x0}));
  EXPECT_EQ(remapped_words(reread, "000311:Patch.esp", "SNAM"),
            (std::vector<std::uint32_t>{0x11111111, 0x22222222, 0x33333333, 0x44444444,
                                        0x01001351, 0x55555555, 0x66666666, 0x77777777,
                                        0x88888888, 0x01001352}));
  EXPECT_EQ(remapped_words(reread, "000312:Patch.esp", "SNAM"),
            (std::vector<std::uint32_t>{0x11111111, 0x22222222, 0x33333333, 0x44444444,
                                        0x01001354, 0x55555555}));
}
TEST(StructPayloadRemap, SingleSlotsAndAlchEnitRemapAndKeepScalars) {
  auto out = plugin_with_masters();
  append_record(out, "ALCH", 0x02000400,
                {{"ENIT", words({0x19, 0x2, 0x1360, 0x3F000000, 0x1361})}});
  fo4::test::ByteWriter radr;
  radr.u32(0x1370);
  radr.f32(1.0f);
  radr.f32(0.5f);
  radr.u8(1);
  radr.u8(0);
  append_record(out, "ACTI", 0x02000401, {{"RADR", radr.bytes}});
  append_record(out, "CELL", 0x02000402,
                {{"XILW", words({0x1380, 0x3F800000, 0x40000000, 0x40400000})}});
  append_record(out, "REFR", 0x02000403,
                {{"XTEL", words({0x1390, 0x1, 0x2, 0x3, 0x4, 0x5, 0x6, 0x1, 0x1391})}});
  const auto reread = reread_swapped(out);
  EXPECT_EQ(remapped_words(reread, "000400:Patch.esp", "ENIT"),
            (std::vector<std::uint32_t>{0x19, 0x2, 0x01001360, 0x3F000000, 0x01001361}));
  EXPECT_EQ(remapped_words(reread, "000401:Patch.esp", "RADR"),
            (std::vector<std::uint32_t>{0x01001370, 0x3F800000, 0x3F000000}));
  EXPECT_EQ(remapped_words(reread, "000402:Patch.esp", "XILW"),
            (std::vector<std::uint32_t>{0x01001380, 0x3F800000, 0x40000000, 0x40400000}));
  EXPECT_EQ(remapped_words(reread, "000403:Patch.esp", "XTEL"),
            (std::vector<std::uint32_t>{0x01001390, 0x1, 0x2, 0x3, 0x4, 0x5, 0x6, 0x1,
                                        0x01001391}));
}
TEST(StructPayloadRemap, WrongStrideSizeFailsClosedWithoutMutation) {
  auto out = plugin_with_masters();
  append_record(out, "KSSM", 0x02000500,
                {{"RNAM", words({0x0A, 0x1300, 0x0})}});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  EXPECT_THROW((void)fo4::remap_plugin_masters(plugin, swapped_masters()), fo4::FormIdError);
  EXPECT_EQ(fo4::write_plugin(plugin), out.bytes);
}
}  // namespace sec_test_struct_payload_remap
namespace sec_test_editor_schemas {
namespace {
std::filesystem::path find_editor_schemas_json() {
  std::filesystem::path dir = std::filesystem::path(__FILE__).parent_path();
  for (int i = 0; i < 6; ++i) {
    const auto candidate = dir / "schema" / "fallout4" / "editor_schemas.json";
    if (std::filesystem::is_regular_file(candidate)) return candidate;
    dir = dir.parent_path();
  }
  return {};
}
}  // namespace
TEST(EditorSchemasTest, FlagTablesReturnCanonicalRows) {
  const radicle_schema_flag_entry* rows = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_schema_flag_table("dialogueReplyFlags", &rows, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 6u);
  EXPECT_EQ(rows[0].bit, 0x0002u);
  EXPECT_STREQ(rows[0].label, "Random");
  EXPECT_STREQ(rows[0].short_label, "Random");
  EXPECT_STREQ(rows[0].help, "dialogue-flag-random");
  EXPECT_EQ(rows[0].locked, 0);
  ASSERT_EQ(radicle_schema_flag_table("cellFlags", &rows, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 12u);
  EXPECT_EQ(rows[0].bit, 0x0001u);
  EXPECT_STREQ(rows[0].label, "Interior");
  EXPECT_EQ(rows[0].locked, 1);
  ASSERT_EQ(radicle_schema_flag_table("cellRecordFlags", &rows, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 4u);
  EXPECT_EQ(rows[1].bit, 0x00000400u);
  EXPECT_STREQ(rows[1].label, "Persistent");
  EXPECT_EQ(rows[1].locked, 1);
  ASSERT_EQ(radicle_schema_flag_table("worldspaceFlags", &rows, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 7u);
  ASSERT_EQ(radicle_schema_flag_table("worldspaceParentFlags", &rows, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 6u);
  ASSERT_EQ(radicle_schema_flag_table("sceneFlags", &rows, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 10u);
  ASSERT_EQ(radicle_schema_flag_table("regionObjectFlags", &rows, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 8u);
}
TEST(EditorSchemasTest, ExplosionFlagTableNamesKnockdownAndLineOfSightBits) {
  const radicle_schema_flag_entry* rows = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_schema_flag_table("explosionFlags", &rows, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 3u);
  EXPECT_EQ(rows[0].bit, 0x0004u);
  EXPECT_STREQ(rows[0].label, "Knock down always");
  EXPECT_EQ(rows[1].bit, 0x0008u);
  EXPECT_STREQ(rows[1].label, "Knock down by formula");
  EXPECT_EQ(rows[2].bit, 0x0010u);
  EXPECT_STREQ(rows[2].label, "Ignore line of sight");
}
TEST(EditorSchemasTest, EnumAndStringEnumTablesReturnCanonicalRows) {
  const radicle_schema_enum_entry* enums = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_schema_enum_table("sceneActionTypes", &enums, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 7u);
  EXPECT_EQ(enums[0].value, 0u);
  EXPECT_STREQ(enums[0].label, "Dialogue");
  EXPECT_EQ(enums[6].value, 6u);
  EXPECT_STREQ(enums[6].label, "Radio");
  ASSERT_EQ(radicle_schema_enum_table("regionEntryTypes", &enums, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 6u);
  EXPECT_EQ(enums[0].value, 3u);
  EXPECT_STREQ(enums[0].label, "Weather");
  const char* const* kinds = nullptr;
  ASSERT_EQ(radicle_schema_string_enum_table("questAliasKinds", &kinds, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 3u);
  EXPECT_STREQ(kinds[0], "reference");
  EXPECT_STREQ(kinds[1], "location");
  EXPECT_STREQ(kinds[2], "collection");
}
TEST(EditorSchemasTest, InvalidArgumentsAndUnknownTablesReportErrors) {
  const radicle_schema_flag_entry* flags = nullptr;
  const radicle_schema_enum_entry* enums = nullptr;
  const char* const* strings = nullptr;
  std::size_t count = 99;
  EXPECT_EQ(radicle_schema_flag_table(nullptr, &flags, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_schema_enum_table(nullptr, &enums, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_schema_string_enum_table(nullptr, &strings, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_schema_tables_json(nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_schema_flag_table("doesNotExist", &flags, &count), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(flags, nullptr);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_schema_enum_table("doesNotExist", &enums, &count), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_schema_string_enum_table("doesNotExist", &strings, &count), RADICLE_STATUS_NOT_FOUND);
}
TEST(EditorSchemasTest, JsonExportMatchesCanonicalSchemaFile) {
  const char* raw = nullptr;
  ASSERT_EQ(radicle_schema_tables_json(&raw), RADICLE_STATUS_OK);
  ASSERT_NE(raw, nullptr);
  const auto from_api = nlohmann::json::parse(raw);
  ASSERT_TRUE(from_api.is_object());
  EXPECT_EQ(from_api.size(), 20u);
  const auto file_path = find_editor_schemas_json();
  ASSERT_FALSE(file_path.empty());
  std::ifstream input(file_path);
  ASSERT_TRUE(input.is_open());
  const auto from_file = nlohmann::json::parse(input);
  EXPECT_EQ(from_api, from_file);
}
}  // namespace sec_test_editor_schemas
namespace sec_test_formlink_ordinals {
namespace {
std::vector<std::byte> make_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x801);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"MasterA.esm\0", 12});
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"MasterB.esm\0", 12});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "REFR", 0);
  const auto record = fo4::test::begin_record(out, "REFR", 0, 0x02000800);
  fo4::test::ByteWriter first;
  first.u32(0x00000923);
  fo4::test::write_subrecord(out, "NAME", first.bytes);
  const std::array<std::byte, 4> unrelated{
      std::byte{0xDE}, std::byte{0xAD}, std::byte{0xBE}, std::byte{0xEF}};
  fo4::test::write_subrecord(out, "ZZZZ", unrelated);
  fo4::test::ByteWriter second;
  second.u32(0x01000956);
  fo4::test::write_subrecord(out, "NAME", second.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
}
TEST(FormLinkOrdinal, RepeatedSubrecordsHaveStableOccurrenceIdentity) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto before = fo4::collect_form_links(plugin);
  ASSERT_EQ(before.size(), 2u);
  EXPECT_EQ(before[0].subrecord.to_string(), "NAME");
  EXPECT_EQ(before[0].subrecord_ordinal, 0u);
  EXPECT_EQ(before[0].offset, 0u);
  EXPECT_EQ(before[0].key, fo4::FormKey::parse("000923:MasterA.esm"));
  EXPECT_EQ(before[1].subrecord.to_string(), "NAME");
  EXPECT_EQ(before[1].subrecord_ordinal, 1u);
  EXPECT_EQ(before[1].offset, 0u);
  EXPECT_EQ(before[1].key, fo4::FormKey::parse("000956:MasterB.esm"));
  plugin = fo4::remap_plugin_masters(
      std::move(plugin),
      {fo4::PluginKey::from_filename("MasterB.esm"),
       fo4::PluginKey::from_filename("MasterA.esm")});
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto after = fo4::collect_form_links(reread);
  ASSERT_EQ(after.size(), before.size());
  for (std::size_t i = 0; i < before.size(); ++i) {
    EXPECT_EQ(after[i].record, before[i].record);
    EXPECT_EQ(after[i].subrecord, before[i].subrecord);
    EXPECT_EQ(after[i].subrecord_ordinal, before[i].subrecord_ordinal);
    EXPECT_EQ(after[i].offset, before[i].offset);
    EXPECT_EQ(after[i].key, before[i].key);
  }
  EXPECT_NE(after[0].raw, before[0].raw);
  EXPECT_NE(after[1].raw, before[1].raw);
}
}  // namespace sec_test_formlink_ordinals
namespace sec_test_remap_scalar_enum_slots {
namespace {
std::uint32_t sub_u32(const fo4::Record& record, std::string_view signature) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature.to_string() == signature && sub.data.size() == 4) {
      std::uint32_t value = 0;
      std::memcpy(&value, sub.data.data(), 4);
      return value;
    }
  }
  return 0;
}
void add_u32_record(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t form_id,
                    std::string_view subrecord, std::uint32_t value) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, form_id);
  fo4::test::ByteWriter payload;
  payload.u32(value);
  fo4::test::write_subrecord(out, subrecord, payload.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
}  // namespace
TEST(RemapScalarEnumSlots, EnumAndFlagValuesSurviveMasterReorder) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"DLC01.esm\0", 10});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, tes4);
  add_u32_record(out, "CLFM", 0x00012350, "FNAM", 1);
  add_u32_record(out, "NPC_", 0x00012351, "NAM8", 1);
  add_u32_record(out, "MESG", 0x00012352, "DNAM", 1);
  add_u32_record(out, "DLBR", 0x00012353, "DNAM", 2);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  plugin = fo4::remap_plugin_masters(std::move(plugin),
                                     {fo4::PluginKey::from_filename("DLC01.esm"),
                                      fo4::PluginKey::from_filename("Fallout4.esm")});
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* clfm = fo4::find_record(reread, fo4::FormKey::parse("012350:Fallout4.esm"));
  const auto* npc = fo4::find_record(reread, fo4::FormKey::parse("012351:Fallout4.esm"));
  const auto* mesg = fo4::find_record(reread, fo4::FormKey::parse("012352:Fallout4.esm"));
  const auto* dlbr = fo4::find_record(reread, fo4::FormKey::parse("012353:Fallout4.esm"));
  ASSERT_NE(clfm, nullptr);
  ASSERT_NE(npc, nullptr);
  ASSERT_NE(mesg, nullptr);
  ASSERT_NE(dlbr, nullptr);
  EXPECT_EQ(sub_u32(*clfm, "FNAM"), 1u);
  EXPECT_EQ(sub_u32(*npc, "NAM8"), 1u);
  EXPECT_EQ(sub_u32(*mesg, "DNAM"), 1u);
  EXPECT_EQ(sub_u32(*dlbr, "DNAM"), 2u);
}
}  // namespace sec_test_remap_scalar_enum_slots
