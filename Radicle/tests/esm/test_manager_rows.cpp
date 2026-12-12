#include "object_base_fixture.hpp"

#include "fo4/plugin/field_access.hpp"
#include "fo4/plugin/semantic_fields.hpp"

#include <algorithm>
#include <string>

using namespace object_base_fixture;

namespace {

const fo4::FormKey k_record = fo4::FormKey::parse("000840:Patch.esp");

Bytes words(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}

Bytes sound_tag(std::uint32_t sound, std::string_view action) {
  auto out = words({sound});
  const auto text = zstr(action);
  out.insert(out.end(), text.begin(), text.end());
  return out;
}

Bytes bounds(std::initializer_list<float> values) {
  ByteWriter out;
  for (const auto value : values) out.f32(value);
  return out.bytes;
}

fo4::Plugin plugin_of(std::string_view signature, const std::vector<Sub>& subs,
                      std::uint16_t form_version = 131) {
  return template_record_plugin(signature, 0x840, subs, form_version);
}

std::string field(const fo4::Plugin& plugin, std::string_view path, std::size_t index = 0) {
  const auto* record = fo4::find_record(plugin, k_record);
  if (record == nullptr) return "<no record>";
  std::string text;
  if (fo4::read_record_field(plugin, *record, path, index, text) != fo4::FieldStatus::ok) return "<none>";
  return text;
}

}  // namespace

TEST(ManagerRecordRows, DamageTypeReadsLinksFromFormVersion78) {
  const auto plugin = plugin_of("DMGT", {{"DNAM", words({0xA01u, 0xA02u})}}, 129);
  EXPECT_EQ(field(plugin, "DMGT\\ActorValue"), "000A01:Patch.esp");
  EXPECT_EQ(field(plugin, "DMGT\\Spell"), "000A02:Patch.esp");
  EXPECT_EQ(field(plugin, "DMGT\\ActorValueIndex"), "<none>");
}

TEST(ManagerRecordRows, OldDamageTypeReadsActorValueIndexes) {
  const auto plugin = plugin_of("DMGT", {{"DNAM", words({39u, 41u})}}, 71);
  EXPECT_EQ(field(plugin, "DMGT\\ActorValueIndex", 0), "39");
  EXPECT_EQ(field(plugin, "DMGT\\ActorValueIndex", 1), "41");
  EXPECT_EQ(field(plugin, "DMGT\\ActorValue"), "<none>");
}

TEST(ManagerRecordRows, BatchCellsOfferNoLinkBeforeItsFormVersion) {
  const auto available_links = [](std::uint16_t form_version) -> long {
    const auto plugin = plugin_of("DMGT", {{"DNAM", words({0xA01u, 0xA02u})}}, form_version);
    const auto* record = fo4::find_record(plugin, k_record);
    if (record == nullptr) return -1;
    const auto cells = fo4::semantic_field_cells(plugin, *record);
    if (!cells) return -1;
    return static_cast<long>(std::count_if(cells->begin(), cells->end(), [](const auto& cell) {
      return cell.reference && cell.available;
    }));
  };
  EXPECT_EQ(available_links(71), 0);
  EXPECT_EQ(available_links(129), 2);
}

TEST(ManagerRecordRows, DefaultObjectsReadEveryPair) {
  const auto plugin = plugin_of("DOBJ", {{"DNAM", words({four_cc("GOLD"), 0xA01u, four_cc("LKPK"), 0u})}});
  EXPECT_EQ(field(plugin, "DOBJ\\Use", 0), std::to_string(four_cc("GOLD")));
  EXPECT_EQ(field(plugin, "DOBJ\\Object", 0), "000A01:Patch.esp");
  EXPECT_EQ(field(plugin, "DOBJ\\Use", 1), std::to_string(four_cc("LKPK")));
  EXPECT_EQ(field(plugin, "DOBJ\\Object", 1), "");
  const auto object = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("DOBJ"), "DOBJ\\Object");
  ASSERT_TRUE(object.has_value());
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(*object, fo4::Signature::from_string("WEAP")));
}

TEST(ManagerRecordRows, SoundTagSetReadsSoundAndActionPerEntry) {
  const auto plugin = plugin_of("STAG", {{"TNAM", sound_tag(0xA01u, "WarningBark")},
                                         {"TNAM", sound_tag(0u, "Bark")}});
  EXPECT_EQ(field(plugin, "STAG\\Sound", 0), "000A01:Patch.esp");
  EXPECT_EQ(field(plugin, "STAG\\Action", 0), "WarningBark");
  EXPECT_EQ(field(plugin, "STAG\\Action", 1), "Bark");
}

TEST(ManagerRecordRows, ObjectVisibilityReadsObjectAndBounds) {
  const auto plugin = plugin_of("OVIS", {{"INDX", words({0xA01u})},
                                         {"DATA", bounds({1.5f, 2.5f, 3.5f, 4.5f, 5.5f, 6.5f})},
                                         {"INDX", words({0xA02u})},
                                         {"DATA", bounds({7.5f, 0.0f, 0.0f, 0.0f, 0.0f, 8.5f})}});
  EXPECT_EQ(field(plugin, "OVIS\\Object", 1), "000A02:Patch.esp");
  EXPECT_EQ(field(plugin, "OVIS\\BoundsX1", 0), "1.5");
  EXPECT_EQ(field(plugin, "OVIS\\BoundsZ2", 0), "6.5");
  EXPECT_EQ(field(plugin, "OVIS\\BoundsX1", 1), "7.5");
}

TEST(ManagerRecordRows, PlayerReferenceAndDialogViewRead) {
  EXPECT_EQ(field(plugin_of("PLYR", {{"PLYR", words({0xA01u})}}), "PLYR\\Player"), "000A01:Patch.esp");
  const auto view = plugin_of("DLVW", {{"ENAM", words({3u})}, {"DNAM", u8_bytes(1)}});
  EXPECT_EQ(field(view, "DLVW\\UnusedEnam"), "3");
  EXPECT_EQ(field(view, "DLVW\\UnusedDnam"), "1");
}
