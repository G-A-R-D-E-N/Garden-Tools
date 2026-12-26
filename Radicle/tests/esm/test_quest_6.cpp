#include "esm_test_helpers.hpp"
#include "fo4/c_api_quest.h"
#include "fo4/forms/quest.hpp"
#include "fo4/forms/scene.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/quest/structure.hpp"
#include "fo4/schema/record_constraints.hpp"
#include "fo4/schema/vmad.hpp"
#include "quest_structure_fixture.hpp"
#include <array>
#include <filesystem>
#include <fstream>

namespace sec_test_story_manager_records {
using fo4::test::esm::f32; using fo4::test::esm::u32; using fo4::test::esm::zeros; using fo4::test::esm::u8;
using fo4::test::esm::zstr;
namespace {
using Bytes = std::vector<std::byte>;
struct Sub {
  std::string_view signature;
  Bytes data;
};
struct Row {
  std::string_view signature;
  std::uint32_t local;
};
constexpr Row k_rows[] = {{"SMBN", 2049}, {"SMQN", 2050}, {"SMEN", 2051}, {"SCCO", 2052}, {"TRNS", 2054}, {"CPTH", 2056}};
std::uint32_t four_cc(std::string_view text) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) value |= static_cast<std::uint32_t>(static_cast<std::uint8_t>(text[i])) << (8 * i);
  return value;
}
Bytes coords(std::int32_t x, std::int32_t y) {
  fo4::test::ByteWriter out;
  out.u32(static_cast<std::uint32_t>(x));
  out.u32(static_cast<std::uint32_t>(y));
  return out.bytes;
}
Bytes anam(std::uint32_t parent, std::uint32_t previous) {
  fo4::test::ByteWriter out;
  out.u32(parent);
  out.u32(previous);
  return out.bytes;
}
Bytes transform(bool with_zoom) {
  fo4::test::ByteWriter out;
  for (int i = 0; i < 6; ++i) out.f32(0.0f);
  out.f32(1.0f);
  if (with_zoom) {
    out.f32(-1.0f);
    out.f32(1.0f);
  }
  return out.bytes;
}
Bytes slice(const Bytes& data, std::size_t offset, std::size_t size) {
  return Bytes(data.begin() + static_cast<std::ptrdiff_t>(offset), data.begin() + static_cast<std::ptrdiff_t>(offset + size));
}
fo4::FormKey key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Patch.esp"), fo4::LocalFormId{local}};
}
void write_record(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t form_id, const std::vector<Sub>& subrecords) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, form_id);
  for (const auto& subrecord : subrecords) {
    fo4::test::write_subrecord(out, subrecord.signature, std::span<const std::byte>{subrecord.data});
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
std::vector<std::byte> make_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 2304, 1.0f, 0u);
  write_record(out, "SMBN", 2049, {{"EDID", zstr("RadicleBranch")}, {"PNAM", u32(2050)}, {"SNAM", u32(0)}, {"CITC", u32(0)}, {"DNAM", u32(1)}, {"XNAM", u32(3)}});
  write_record(out, "SMQN", 2050, {{"EDID", zstr("RadicleQuestNode")}, {"PNAM", u32(2049)}, {"SNAM", u32(0)}, {"CITC", u32(0)}, {"DNAM", u32(0)}, {"XNAM", u32(2)}, {"MNAM", u32(1)}, {"HNAM", f32(0.5f)}, {"QNAM", u32(2)}, {"NNAM", u32(2053)}, {"RNAM", f32(1.5f)}, {"NNAM", u32(2058)}, {"RNAM", f32(2.0f)}});
  write_record(out, "SMEN", 2051, {{"EDID", zstr("RadicleEvent")}, {"PNAM", u32(2050)}, {"SNAM", u32(0)}, {"CITC", u32(0)}, {"DNAM", u32(2)}, {"XNAM", u32(0)}, {"ENAM", u32(four_cc("ADCR"))}});
  write_record(out, "QUST", 2053, {{"EDID", zstr("RadicleQuest")}});
  write_record(out, "QUST", 2058, {{"EDID", zstr("RadicleQuestTwo")}});
  write_record(out, "SCCO", 2052, {{"EDID", zstr("RadicleCollection")}, {"QNAM", u32(2053)}, {"SNAM", u32(2060)}, {"XNAM", coords(10, 20)},
                                   {"SNAM", u32(2061)}, {"XNAM", coords(-30, 40)}, {"VNAM", zeros(4)}, {"XNAM", coords(50, 60)}, {"VNAM", zeros(4)}});
  write_record(out, "SCEN", 2060, {{"EDID", zstr("RadicleSceneOne")}});
  write_record(out, "SCEN", 2061, {{"EDID", zstr("RadicleSceneTwo")}});
  write_record(out, "TRNS", 2054, {{"EDID", zstr("RadicleTransform")}, {"DATA", transform(true)}});
  write_record(out, "TRNS", 2055, {{"EDID", zstr("RadicleShortTransform")}, {"DATA", transform(false)}});
  write_record(out, "CPTH", 2056, {{"EDID", zstr("RadicleCameraPath")}, {"ANAM", anam(2057, 0)}, {"DATA", u8(0x40)}});
  write_record(out, "CPTH", 2057, {{"EDID", zstr("RadicleCameraPathTwo")}, {"ANAM", anam(0, 0)}, {"DATA", u8(5)}});
  return out.bytes;
}
fo4::Plugin load() { return fo4::read_plugin(make_plugin(), "Patch.esp"); }
fo4::schema::ScalarFieldDescriptor scalar(std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(path);
  EXPECT_TRUE(field.has_value()) << path;
  return *field;
}
fo4::schema::FormLinkFieldDescriptor link(std::string_view path) {
  const auto field = fo4::schema::formlink_field_descriptor(path);
  EXPECT_TRUE(field.has_value()) << path;
  return *field;
}
Bytes payload(const fo4::Plugin& plugin, std::uint32_t local, std::string_view signature) {
  const auto* record = fo4::find_record(plugin, key(local));
  if (record == nullptr) return {};
  for (const auto& subrecord : record->subrecords) { if (subrecord.signature == fo4::Signature::from_string(signature)) return subrecord.data; }
  return {};
}
std::vector<Bytes> payloads(const fo4::Plugin& plugin, std::uint32_t local, std::string_view signature) {
  std::vector<Bytes> out;
  const auto* record = fo4::find_record(plugin, key(local));
  if (record == nullptr) return out;
  for (const auto& subrecord : record->subrecords) { if (subrecord.signature == fo4::Signature::from_string(signature)) out.push_back(subrecord.data); }
  return out;
}
}  // namespace
TEST(StoryManagerRecordsSynthetic, EveryNewRowReadsItsSubrecordOnFixtureRecords) {
  auto plugin = load();
  for (const auto& row : k_rows) {
    const auto signature = fo4::Signature::from_string(row.signature);
    EXPECT_TRUE(fo4::schema::record_authoring_constraint(signature).has_value()) << row.signature;
    const auto* record = fo4::find_record(plugin, key(row.local));
    ASSERT_NE(record, nullptr) << row.signature;
    for (const auto& field : fo4::schema::scalar_fields(signature)) {
      for (const auto& subrecord : record->subrecords) {
        if (subrecord.signature != field.scalar.subrecord) continue;
        const auto bytes = fo4::schema::scalar_field_bytes(subrecord.data, field.scalar);
        if (!bytes.empty()) static_cast<void>(fo4::schema::decode_scalar(bytes, field.scalar));
      }
    }
    for (const auto& field : fo4::schema::formlink_fields(signature)) {
      EXPECT_TRUE(fo4::record_field_count(plugin, key(row.local), field).has_value()) << field.path;
    }
  }
  EXPECT_EQ(fo4::schema::decode_scalar(payload(plugin, 2050, "HNAM"), scalar("SMQN\\HoursUntilReset").scalar), "0.5");
  EXPECT_EQ(fo4::schema::decode_scalar(payload(plugin, 2049, "XNAM"), scalar("SMBN\\MaxConcurrentQuests").scalar), "3");
  EXPECT_EQ(fo4::schema::decode_scalar(payload(plugin, 2050, "MNAM"), scalar("SMQN\\NumQuestsToRun").scalar), "1");
  EXPECT_EQ(fo4::schema::scalar_fields(fo4::Signature::from_string("SCCO")).size(), 3u);
}
TEST(StoryManagerRecordsSynthetic, QuestListRowsReadAndRetargetEveryQuestNodeEntry) {
  // Regression: the node's quest references require a list row, so without it a retarget writes into the wrong NNAM payload and the QUST target type goes unchecked.
  auto plugin = load();
  const auto quests = fo4::schema::formlink_list_descriptor(fo4::Signature::from_string("SMQN"), "SMQN\\Quests");
  ASSERT_TRUE(quests.has_value());
  EXPECT_EQ(quests->subrecord, fo4::Signature::from_string("NNAM"));
  EXPECT_EQ(quests->storage, fo4::schema::FormLinkListStorage::per_subrecord);
  EXPECT_FALSE(quests->nullable);
  EXPECT_TRUE(quests->can_insert);
  EXPECT_EQ(quests->predecessor_count, 10u);
  EXPECT_EQ(quests->successor_count, 0u);
  EXPECT_EQ(fo4::schema::generated_formlink_list_anchors()[quests->first_anchor], fo4::Signature::from_string("QNAM"));
  const auto targets = fo4::schema::formlink_list_targets(*quests);
  ASSERT_EQ(targets.size(), 1u);
  EXPECT_EQ(targets[0], fo4::Signature::from_string("QUST"));
  const auto values = fo4::schema::record_formlink_list_values(plugin, key(2050), *quests);
  ASSERT_TRUE(values.has_value());
  ASSERT_EQ(values->size(), 2u);
  EXPECT_EQ(values->at(0), key(2053));
  EXPECT_EQ(values->at(1), key(2058));
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element(plugin, key(2050), *quests, 1, key(2053)), fo4::schema::FormLinkListMutationStatus::updated);
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element(plugin, key(2050), *quests, 1, key(2049)),
            fo4::schema::FormLinkListMutationStatus::target_type_mismatch);
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element(plugin, key(2050), *quests, 2, key(2053)),
            fo4::schema::FormLinkListMutationStatus::index_out_of_range);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payloads(reread, 2050, "NNAM"), (std::vector<Bytes>{u32(2053), u32(2053)}));
  EXPECT_EQ(payload(reread, 2050, "QNAM"), u32(2));
}
TEST(StoryManagerRecordsSynthetic, QuestListRemovalAndClearKeepTheDeclaredCount) {
  // Regression: QNAM requires a rewrite and each quest's RNAM travels with its NNAM, or removal leaves a stale count and an orphan RNAM that the next quest inherits.
  const auto quests = fo4::schema::formlink_list_descriptor(fo4::Signature::from_string("SMQN"), "SMQN\\Quests");
  ASSERT_TRUE(quests.has_value());
  auto removed = load();
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(removed, key(2050), *quests, 0), fo4::schema::FormLinkListMutationStatus::updated);
  auto reread = fo4::read_plugin(fo4::write_plugin(removed), "Patch.esp");
  EXPECT_EQ(payloads(reread, 2050, "NNAM"), (std::vector<Bytes>{u32(2058)}));
  EXPECT_EQ(payloads(reread, 2050, "RNAM"), (std::vector<Bytes>{f32(2.0f)}));
  EXPECT_EQ(payload(reread, 2050, "QNAM"), u32(1));
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(removed, key(2050), *quests, 0), fo4::schema::FormLinkListMutationStatus::updated);
  reread = fo4::read_plugin(fo4::write_plugin(removed), "Patch.esp");
  EXPECT_TRUE(payloads(reread, 2050, "NNAM").empty());
  EXPECT_TRUE(payloads(reread, 2050, "RNAM").empty());
  EXPECT_EQ(payload(reread, 2050, "QNAM"), u32(0));
  auto matched = load();
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_elements_matching(matched, key(2050), *quests, key(2053)), 1u);
  reread = fo4::read_plugin(fo4::write_plugin(matched), "Patch.esp");
  EXPECT_EQ(payloads(reread, 2050, "NNAM"), (std::vector<Bytes>{u32(2058)}));
  EXPECT_EQ(payloads(reread, 2050, "RNAM"), (std::vector<Bytes>{f32(2.0f)}));
  EXPECT_EQ(payload(reread, 2050, "QNAM"), u32(1));
  auto moved = load();
  EXPECT_EQ(fo4::schema::move_record_formlink_list_element(moved, key(2050), *quests, 0, 1), fo4::schema::FormLinkListMutationStatus::updated);
  reread = fo4::read_plugin(fo4::write_plugin(moved), "Patch.esp");
  EXPECT_EQ(payloads(reread, 2050, "NNAM"), (std::vector<Bytes>{u32(2058), u32(2053)}));
  EXPECT_EQ(payloads(reread, 2050, "RNAM"), (std::vector<Bytes>{f32(2.0f), f32(1.5f)}));
  EXPECT_EQ(payload(reread, 2050, "QNAM"), u32(2));
  auto cleared = load();
  EXPECT_EQ(fo4::schema::clear_record_formlink_list(cleared, key(2050), *quests), fo4::schema::FormLinkListMutationStatus::updated);
  reread = fo4::read_plugin(fo4::write_plugin(cleared), "Patch.esp");
  EXPECT_TRUE(payloads(reread, 2050, "NNAM").empty());
  EXPECT_TRUE(payloads(reread, 2050, "RNAM").empty());
  EXPECT_EQ(payload(reread, 2050, "QNAM"), u32(0));
}
TEST(StoryManagerRecordsSynthetic, QuestListClearZeroesAStaleCountWithNoEntries) {
  const auto quests = fo4::schema::formlink_list_descriptor(fo4::Signature::from_string("SMQN"), "SMQN\\Quests");
  ASSERT_TRUE(quests.has_value());
  auto plugin = load();
  auto* record = fo4::detail::find_mutable_record(plugin, key(2050));
  ASSERT_NE(record, nullptr);
  for (std::size_t i = record->subrecords.size(); i-- > 0;) {
    const auto signature = record->subrecords[i].signature;
    if (signature != fo4::Signature::from_string("NNAM") && signature != fo4::Signature::from_string("RNAM")) continue;
    record->subrecords.erase(record->subrecords.begin() + static_cast<std::ptrdiff_t>(i));
  }
  fo4::detail::mark_record_modified(plugin, *record);
  EXPECT_EQ(fo4::schema::clear_record_formlink_list(plugin, key(2050), *quests), fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 2050, "QNAM"), u32(0));
  EXPECT_EQ(fo4::schema::clear_record_formlink_list(plugin, key(2050), *quests), fo4::schema::FormLinkListMutationStatus::unchanged);
}
TEST(StoryManagerRecordsSynthetic, SceneCoordinatesUseTheLayoutBeforeTheFirstVnam) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2052), scalar("SCCO\\CoordinateX"), 1, "-31"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2052), scalar("SCCO\\CoordinateY"), 0, "21"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(2052), link("SCCO\\Scene"), 1, key(2060)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2052), scalar("SCCO\\CoordinateX"), 2, "7"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, key(2052));
  ASSERT_NE(record, nullptr);
  std::vector<Bytes> xnam;
  std::vector<Bytes> snam;
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature == fo4::Signature::from_string("XNAM")) xnam.push_back(subrecord.data);
    if (subrecord.signature == fo4::Signature::from_string("SNAM")) snam.push_back(subrecord.data);
  }
  ASSERT_EQ(xnam.size(), 3u);
  EXPECT_EQ(xnam[0], coords(10, 21));
  EXPECT_EQ(xnam[1], coords(-31, 40));
  EXPECT_EQ(xnam[2], coords(50, 60));
  ASSERT_EQ(snam.size(), 2u);
  EXPECT_EQ(snam[0], u32(2060));
  EXPECT_EQ(snam[1], u32(2060));
}
TEST(StoryManagerRecordsSynthetic, SceneCollectionAddAppendsPairBeforeVnam) {
  auto plugin = load();
  EXPECT_TRUE(fo4::forms::add_scco_scene(plugin, key(2052), key(2060), -5, 70));
  EXPECT_FALSE(fo4::forms::add_scco_scene(plugin, key(2099), key(2060), 0, 0));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, key(2052));
  ASSERT_NE(record, nullptr);
  std::vector<std::string> order;
  std::vector<Bytes> snam;
  std::vector<Bytes> xnam;
  for (const auto& subrecord : record->subrecords) {
    order.push_back(subrecord.signature.to_string());
    if (subrecord.signature == fo4::Signature::from_string("SNAM")) snam.push_back(subrecord.data);
    if (subrecord.signature == fo4::Signature::from_string("XNAM")) xnam.push_back(subrecord.data);
  }
  EXPECT_EQ(order, (std::vector<std::string>{"EDID", "QNAM", "SNAM", "XNAM", "SNAM", "XNAM", "SNAM", "XNAM", "VNAM", "XNAM", "VNAM"}));
  ASSERT_EQ(snam.size(), 3u);
  EXPECT_EQ(snam[2], u32(2060));
  ASSERT_EQ(xnam.size(), 4u);
  EXPECT_EQ(xnam[2], coords(-5, 70));
  EXPECT_EQ(xnam[3], coords(50, 60));
}
TEST(StoryManagerRecordsSynthetic, SceneCollectionRemoveKeepsNeighboursAndTail) {
  auto plugin = load();
  EXPECT_TRUE(fo4::forms::remove_scco_scene(plugin, key(2052), 0));
  EXPECT_FALSE(fo4::forms::remove_scco_scene(plugin, key(2052), 5));
  EXPECT_FALSE(fo4::forms::remove_scco_scene(plugin, key(2099), 0));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payloads(reread, 2052, "SNAM"), (std::vector<Bytes>{u32(2061)}));
  EXPECT_EQ(payloads(reread, 2052, "XNAM"), (std::vector<Bytes>{coords(-30, 40), coords(50, 60)}));
}
TEST(StoryManagerRecordsSynthetic, SceneCollectionRefusesAMalformedPairRun) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 2304, 1.0f, 0u);
  write_record(out, "SCCO", 2070, {{"EDID", zstr("Broken")}, {"SNAM", u32(2060)}});
  write_record(out, "SCEN", 2071, {{"EDID", zstr("NotACollection")}});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  EXPECT_THROW(fo4::forms::add_scco_scene(plugin, key(2070), key(2060), 1, 2), fo4::forms::SccoError);
  EXPECT_THROW(fo4::forms::remove_scco_scene(plugin, key(2070), 0), fo4::forms::SccoError);
  EXPECT_THROW(fo4::forms::add_scco_scene(plugin, key(2071), key(2060), 1, 2), fo4::forms::SccoError);
  EXPECT_THROW(fo4::forms::remove_scco_scene(plugin, key(2071), 0), fo4::forms::SccoError);
}
TEST(StoryManagerRecordsSynthetic, NodeLinksFlagsAndEventTypeWriteTheirBytes) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(2049), link("SMBN\\ParentNode"), key(2051)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2049), scalar("SMBN\\Flags"), 0, "3"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2049), scalar("SMBN\\MaxConcurrentQuests"), 0, "7"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(2050), link("SMQN\\PreviousNode"), key(2049)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2050), scalar("SMQN\\Flags"), 0, "65537"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2050), scalar("SMQN\\NumQuestsToRun"), 0, "4"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2050), scalar("SMQN\\HoursUntilReset"), 0, "1.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2051), scalar("SMEN\\Type"), 0, "1279608897"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(2052), link("SCCO\\Quest"), key(2058)), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 2049, "PNAM"), u32(2051));
  EXPECT_EQ(payload(reread, 2049, "DNAM"), u32(3));
  EXPECT_EQ(payload(reread, 2049, "XNAM"), u32(7));
  EXPECT_EQ(payload(reread, 2050, "SNAM"), u32(2049));
  EXPECT_EQ(payload(reread, 2050, "DNAM"), u32(65537));
  EXPECT_EQ(payload(reread, 2050, "MNAM"), u32(4));
  EXPECT_EQ(payload(reread, 2050, "HNAM"), f32(1.5f));
  EXPECT_EQ(payload(reread, 2051, "ENAM"), u32(four_cc("AHEL")));
  EXPECT_EQ(payload(reread, 2052, "QNAM"), u32(2058));
}
TEST(StoryManagerRecordsSynthetic, OtherAbsentLinksStayMissingAndWriteNothing) {
  auto plugin = load();
  for (const auto& [type, row, target_type] :
       {std::array<std::string, 3>{"NPC_", "\\Spell", "SPEL"},
        std::array<std::string, 3>{"ACTI", "\\DestructionStageMaterialSwap", "MSWP"}}) {
    const auto target = fo4::create_record(plugin, fo4::Signature::from_string(target_type), "RadicleTarget" + target_type);
    ASSERT_EQ(target.status, fo4::RecordCreateStatus::created) << target_type;
    const auto created = fo4::create_record(plugin, fo4::Signature::from_string(type), "RadicleBare" + type);
    ASSERT_EQ(created.status, fo4::RecordCreateStatus::created) << type;
    const auto before = fo4::write_plugin(plugin);
    EXPECT_EQ(fo4::write_record_field(plugin, created.key, type + row, 0, target.key.to_string()),
              fo4::FieldStatus::occurrence_missing)
        << type;
    EXPECT_EQ(fo4::write_plugin(plugin), before) << type;
  }
}
TEST(StoryManagerRecordsSynthetic, FreshNodesGetTheirLinkSubrecordsInSchemaOrderOnFirstWrite) {
  auto plugin = load();
  for (const std::string type : {"SMBN", "SMQN", "SMEN"}) {
    const auto created = fo4::create_record(plugin, fo4::Signature::from_string(type), "RadicleFresh" + type);
    ASSERT_EQ(created.status, fo4::RecordCreateStatus::created) << type;
    const auto write = [&](const char* row, std::size_t index, const std::string& text) {
      return fo4::write_record_field(plugin, created.key, type + row, index, text);
    };
    EXPECT_EQ(write("\\ParentNode", 1, key(2050).to_string()), fo4::FieldStatus::occurrence_missing) << type;
    EXPECT_EQ(write("\\ParentNode", 0, ""), fo4::FieldStatus::occurrence_missing) << type;
    EXPECT_EQ(write("\\PreviousNode", 0, key(2049).to_string()), fo4::FieldStatus::ok) << type;
    EXPECT_EQ(write("\\ParentNode", 0, key(2050).to_string()), fo4::FieldStatus::ok) << type;
    const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
    const auto* record = fo4::find_record(reread, created.key);
    ASSERT_NE(record, nullptr) << type;
    std::vector<std::string> order;
    for (const auto& subrecord : record->subrecords) order.push_back(subrecord.signature.to_string());
    ASSERT_GE(order.size(), 4u) << type;
    order.resize(4);
    EXPECT_EQ(order, (std::vector<std::string>{"EDID", "PNAM", "SNAM", "CITC"})) << type;
    EXPECT_EQ(record->subrecords[1].data, u32(2050)) << type;
    EXPECT_EQ(record->subrecords[2].data, u32(2049)) << type;
  }
}
TEST(StoryManagerRecordsSynthetic, TransformRowsRespectTheOptionalZoomTail) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2054), scalar("TRNS\\PositionX"), 0, "2.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2054), scalar("TRNS\\ZoomMax"), 0, "4"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2055), scalar("TRNS\\ZoomMin"), 0, "-2"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2055), scalar("TRNS\\Scale"), 0, "3"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto full = payload(reread, 2054, "DATA");
  EXPECT_EQ(full.size(), 36u);
  EXPECT_EQ(slice(full, 0, 4), f32(2.5f));
  EXPECT_EQ(slice(full, 32, 4), f32(4.0f));
  const auto short_data = payload(reread, 2055, "DATA");
  EXPECT_EQ(short_data.size(), 28u);
  EXPECT_EQ(slice(short_data, 24, 4), f32(3.0f));
}
TEST(StoryManagerRecordsSynthetic, CameraPathLinksAndFlagsWriteTheirPayloads) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(2057), link("CPTH\\Previous"), key(2056)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(2056), scalar("CPTH\\Flags"), 0, "1"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 2057, "ANAM"), anam(0, 2056));
  EXPECT_EQ(payload(reread, 2056, "DATA"), u8(1));
}
namespace {
Bytes ctda_bytes(std::uint16_t function, std::int32_t param1 = 0, std::int32_t param2 = 0) {
  fo4::CtdaCondition cond;
  cond.flags_byte = 0x20u;
  cond.comparison_raw = 0x3f800000u;
  cond.function = function;
  cond.param1 = param1;
  cond.param2 = param2;
  cond.run_on = 0u;
  cond.reference = 0u;
  cond.unknown3 = -1;
  return fo4::serialize_ctda_condition(cond);
}
std::vector<std::byte> make_tree_plugin(const std::vector<std::tuple<std::string_view, std::uint32_t, std::vector<Sub>>>& records) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 2304, 1.0f, 0u);
  for (const auto& [sig, form_id, subs] : records) { write_record(out, sig, form_id, subs); }
  return out.bytes;
}
}
// Regression: a mod's per-quest FNAM row made the whole story manager tree unreadable.
TEST(StoryManagerTypedDecode, DecodesEventBranchQuestTreeWithConditionsAndSiblingOrder) {
  const auto bytes = make_tree_plugin({
      {"SMEN", 0x800, {{"EDID", zstr("EvtChangeLoc")}, {"PNAM", u32(0)}, {"SNAM", u32(0)},
                       {"CITC", u32(1)}, {"CTDA", ctda_bytes(70, 5, 0)}, {"CIS1", zstr("LocTag")},
                       {"DNAM", u32(fo4::quest::k_story_manager_flag_warn_no_child_quest)}, {"XNAM", u32(4)}, {"ENAM", u32(four_cc("CLOC"))}}},
      {"SMBN", 0x801, {{"EDID", zstr("BranchSecond")}, {"PNAM", u32(0x800)}, {"SNAM", u32(0x802)},
                       {"CITC", u32(0)}, {"DNAM", u32(fo4::quest::k_story_manager_flag_random)}, {"XNAM", u32(2)}}},
      {"SMBN", 0x802, {{"EDID", zstr("BranchFirst")}, {"PNAM", u32(0x800)}, {"SNAM", u32(0)}, {"CITC", u32(0)}, {"DNAM", u32(0)}, {"XNAM", u32(1)}}},
      {"SMQN", 0x803, {{"EDID", zstr("QuestLeaf")}, {"PNAM", u32(0x802)}, {"SNAM", u32(0)},
                       {"CITC", u32(1)}, {"CTDA", ctda_bytes(277, 1, 2)}, {"CIS2", zstr("StageArg")},
                       {"DNAM", u32(fo4::quest::k_story_manager_flag_do_all_before_repeating | fo4::quest::k_story_manager_flag_shares_event |
                                    fo4::quest::k_story_manager_flag_num_quests_to_run)}, {"XNAM", u32(3)}, {"MNAM", u32(2)}, {"HNAM", f32(24.5f)},
                       {"QNAM", u32(2)}, {"NNAM", u32(0x900)}, {"FNAM", u32(1)}, {"RNAM", f32(12.0f)}, {"NNAM", u32(0x901)}, {"FNAM", u32(0)}}}, {"QUST", 0x900, {{"EDID", zstr("QuestA")}}},
      {"QUST", 0x901, {{"EDID", zstr("QuestB")}}}, });
  const auto plugin = fo4::read_plugin(bytes, "Patch.esp");
  const auto tree = fo4::quest::read_story_manager_tree(plugin);
  ASSERT_EQ(tree.nodes.size(), 4u);
  ASSERT_EQ(tree.roots.size(), 1u);
  const auto& root = tree.nodes[tree.roots[0]];
  EXPECT_EQ(root.node.key, key(0x800));
  EXPECT_EQ(root.node.kind, fo4::quest::StoryManagerNodeKind::event);
  EXPECT_EQ(root.node.editor_id, "EvtChangeLoc");
  EXPECT_EQ(root.node.event_type, four_cc("CLOC"));
  EXPECT_EQ(root.node.flags, fo4::quest::k_story_manager_flag_warn_no_child_quest);
  EXPECT_EQ(root.node.max_concurrent_quests, 4u);
  ASSERT_EQ(root.node.conditions.size(), 1u);
  EXPECT_EQ(root.node.conditions[0].function, 70u);
  EXPECT_EQ(root.node.conditions[0].parameter1_string, "LocTag");
  EXPECT_FALSE(root.node.conditions[0].parameter2_string.has_value());
  ASSERT_EQ(root.children.size(), 2u);
  const auto& first_branch = tree.nodes[root.children[0]];
  const auto& second_branch = tree.nodes[root.children[1]];
  EXPECT_EQ(first_branch.node.key, key(0x802));
  EXPECT_EQ(second_branch.node.key, key(0x801));
  EXPECT_EQ(first_branch.parent_index, tree.roots[0]);
  EXPECT_EQ(second_branch.parent_index, tree.roots[0]);
  EXPECT_EQ(second_branch.node.previous_node, key(0x802));
  ASSERT_EQ(first_branch.children.size(), 1u);
  const auto& leaf = tree.nodes[first_branch.children[0]];
  EXPECT_EQ(leaf.node.key, key(0x803));
  EXPECT_EQ(leaf.node.kind, fo4::quest::StoryManagerNodeKind::quest);
  EXPECT_EQ(leaf.node.num_quests_to_run, 2u);
  ASSERT_TRUE(leaf.node.hours_until_reset.has_value());
  EXPECT_FLOAT_EQ(*leaf.node.hours_until_reset, 24.5f);
  ASSERT_EQ(leaf.node.conditions.size(), 1u);
  EXPECT_EQ(leaf.node.conditions[0].parameter2_string, "StageArg");
  ASSERT_EQ(leaf.node.quests.size(), 2u);
  EXPECT_EQ(leaf.node.quests[0].quest, key(0x900));
  ASSERT_TRUE(leaf.node.quests[0].hours_until_reset.has_value());
  EXPECT_FLOAT_EQ(*leaf.node.quests[0].hours_until_reset, 12.0f);
  EXPECT_EQ(leaf.node.quests[1].quest, key(0x901));
  EXPECT_FALSE(leaf.node.quests[1].hours_until_reset.has_value());
}
TEST(StoryManagerTypedDecode, RejectsMalformedSubrecordsAndWrongRecordTypes) {
  const auto bad_bytes = make_tree_plugin({
      {"SMBN", 0x810, {{"PNAM", u8(1)}}}, {"SMBN", 0x811, {{"CITC", u32(2)}, {"CTDA", ctda_bytes(70)}}}, {"SMBN", 0x812, {{"CTDA", u32(0)}}},
      {"SMBN", 0x813, {{"CIS1", zstr("Orphan")}}}, {"SMBN", 0x814, {{"ENAM", u32(four_cc("KILL"))}}}, {"SMQN", 0x815, {{"QNAM", u32(2)}, {"NNAM", u32(0x900)}}},
      {"SMQN", 0x816, {{"QNAM", u32(0)}, {"RNAM", f32(1.0f)}}}, {"SMQN", 0x817, {{"QNAM", u32(1)}, {"NNAM", u32(0)}}},
      {"SMQN", 0x818, {{"QNAM", u32(1)}, {"NNAM", u32(0x900)}, {"RNAM", f32(1.0f)}, {"RNAM", f32(2.0f)}}}, {"SMQN", 0x819, {{"QNAM", u32(0)}, {"FNAM", u32(0)}}},
      {"QUST", 0x900, {{"EDID", zstr("NotANode")}}}, });
  const auto plugin = fo4::read_plugin(bad_bytes, "Patch.esp");
  for (const std::uint32_t local : {0x810u, 0x811u, 0x812u, 0x813u, 0x814u, 0x815u, 0x816u, 0x817u, 0x818u, 0x819u}) {
    EXPECT_THROW(static_cast<void>(fo4::quest::read_story_manager_node(plugin, key(local))), std::runtime_error) << std::hex << local;
  }
  EXPECT_THROW(static_cast<void>(fo4::quest::read_story_manager_node(plugin, key(0x900))), std::invalid_argument);
  EXPECT_THROW(static_cast<void>(fo4::quest::read_story_manager_node(plugin, key(0x999))), std::out_of_range);
}
TEST(StoryManagerTypedDecode, SiblingCycleIsDeterministicAndTerminates) {
  const auto bytes = make_tree_plugin({
      {"SMEN", 0x800, {{"EDID", zstr("Root")}, {"ENAM", u32(four_cc("SCPT"))}}},
      {"SMBN", 0x801, {{"EDID", zstr("CycleA")}, {"PNAM", u32(0x800)}, {"SNAM", u32(0x802)}}},
      {"SMBN", 0x802, {{"EDID", zstr("CycleB")}, {"PNAM", u32(0x800)}, {"SNAM", u32(0x801)}}}, });
  const auto plugin = fo4::read_plugin(bytes, "Patch.esp");
  const auto tree = fo4::quest::read_story_manager_tree(plugin);
  ASSERT_EQ(tree.roots.size(), 1u);
  const auto& root = tree.nodes[tree.roots[0]];
  ASSERT_EQ(root.children.size(), 2u);
  EXPECT_EQ(tree.nodes[root.children[0]].node.key, key(0x801));
  EXPECT_EQ(tree.nodes[root.children[1]].node.key, key(0x802));
}
TEST(StoryManagerTypedDecode, CApiReadsTreeAndReportsErrorsCleanly) {
  const auto bytes = make_tree_plugin({
      {"SMEN", 0x800, {{"EDID", zstr("EvtKill")}, {"ENAM", u32(four_cc("KILL"))}}},
      {"SMQN", 0x801, {{"EDID", zstr("KillQuests")}, {"PNAM", u32(0x800)}, {"QNAM", u32(1)}, {"NNAM", u32(0x900)}, {"RNAM", f32(6.0f)}}},
      {"QUST", 0x900, {{"EDID", zstr("KillQuest")}}}, });
  const auto temp_path = std::filesystem::temp_directory_path() / "radicle_story_manager_capi_test.esp";
  {
    std::ofstream file(temp_path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    ASSERT_TRUE(file.good());
  }
  radicle_plugin* raw_plugin = nullptr;
  const auto path_str = temp_path.string();
  ASSERT_EQ(radicle_plugin_read_file(path_str.c_str(), &raw_plugin), RADICLE_STATUS_OK);
  radicle_story_manager_tree* tree = nullptr;
  ASSERT_EQ(radicle_story_manager_tree_read(raw_plugin, &tree), RADICLE_STATUS_OK);
  radicle_story_manager_tree_view view{};
  ASSERT_EQ(radicle_story_manager_tree_get_view(tree, &view), RADICLE_STATUS_OK);
  ASSERT_EQ(view.node_count, 2u);
  ASSERT_EQ(view.root_count, 1u);
  EXPECT_EQ(view.nodes[view.roots[0]].kind, RADICLE_STORY_MANAGER_NODE_EVENT);
  EXPECT_EQ(view.nodes[view.roots[0]].event_type, four_cc("KILL"));
  EXPECT_EQ(view.nodes[view.roots[0]].child_count, 1u);
  const size_t child_index = view.children[view.nodes[view.roots[0]].first_child];
  EXPECT_EQ(view.nodes[child_index].kind, RADICLE_STORY_MANAGER_NODE_QUEST);
  ASSERT_EQ(view.nodes[child_index].quest_count, 1u);
  EXPECT_EQ(view.quests[view.nodes[child_index].first_quest].quest.local_id, 0x900u);
  EXPECT_EQ(view.quests[view.nodes[child_index].first_quest].has_hours_until_reset, 1u);
  EXPECT_FLOAT_EQ(view.quests[view.nodes[child_index].first_quest].hours_until_reset, 6.0f);
  radicle_story_manager_tree_destroy(tree);
  radicle_story_manager_tree* missing = nullptr;
  EXPECT_EQ(radicle_story_manager_node_read(raw_plugin, "000999:radicle_story_manager_capi_test.esp", &missing), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(missing, nullptr);
  EXPECT_EQ(radicle_story_manager_node_read(raw_plugin, "000900:radicle_story_manager_capi_test.esp", &missing), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_plugin_destroy(raw_plugin);
  std::error_code ec;
  std::filesystem::remove(temp_path, ec);
}
}  // namespace sec_test_story_manager_records

namespace sec_test_quest_authoring {
namespace {
std::vector<std::byte> u16_of(std::uint16_t v) {
  fo4::test::ByteWriter o;
  o.u16(v);
  return o.bytes;
}
std::vector<std::byte> u32_of(std::uint32_t v) {
  fo4::test::ByteWriter o;
  o.u32(v);
  return o.bytes;
}
std::vector<std::byte> byte_of(std::uint8_t v) {
  fo4::test::ByteWriter o;
  o.u8(v);
  return o.bytes;
}
std::vector<std::byte> indx(std::uint16_t i, std::uint8_t f, std::uint8_t u) {
  fo4::test::ByteWriter o;
  o.u16(i);
  o.u8(f);
  o.u8(u);
  return o.bytes;
}
std::vector<std::byte> qsta(std::int32_t alias, std::uint32_t flags, std::uint32_t kw) {
  fo4::test::ByteWriter o;
  o.i32(alias);
  o.u32(flags);
  o.u32(kw);
  return o.bytes;
}
std::vector<std::byte> make_quest(std::uint32_t flags = 0) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 2, 0x900, 1.0f, 0x80);
  const auto grup = fo4::test::begin_group(out, "QUST", 0);
  const auto rec = fo4::test::begin_record(out, "QUST", flags, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Q\0", 2});
  fo4::test::write_subrecord(out, "DNAM", u32_of(0));
  fo4::test::write_subrecord(out, "INDX", indx(10, 0, 3));
  fo4::test::write_subrecord(out, "QSDT", byte_of(0));
  fo4::test::write_subrecord(out, "CTDA", std::string_view{"\0\0\0\0", 4});
  fo4::test::write_subrecord(out, "NAM2", std::string_view{"note\0", 5});
  fo4::test::write_subrecord(out, "CNAM", u32_of(0x1234));
  fo4::test::write_subrecord(out, "INDX", indx(20, 0, 0));
  fo4::test::write_subrecord(out, "QSDT", byte_of(1));
  fo4::test::write_subrecord(out, "QOBJ", u16_of(1));
  fo4::test::write_subrecord(out, "FNAM", u32_of(7));
  fo4::test::write_subrecord(out, "NNAM", u32_of(0xAAAA));
  fo4::test::write_subrecord(out, "QSTA", qsta(3, 0, 0));
  fo4::test::write_subrecord(out, "QOBJ", u16_of(2));
  fo4::test::write_subrecord(out, "FNAM", u32_of(0));
  fo4::test::write_subrecord(out, "NNAM", u32_of(0xBBBB));
  fo4::test::write_subrecord(out, "ANAM", u32_of(2));
  fo4::test::write_subrecord(out, "ALST", u32_of(0));
  fo4::test::write_subrecord(out, "ALID", std::string_view{"A0\0", 3});
  fo4::test::write_subrecord(out, "FNAM", u32_of(0));
  fo4::test::write_subrecord(out, "ALED", std::string_view{"", 0});
  fo4::test::write_subrecord(out, "ALST", u32_of(1));
  fo4::test::write_subrecord(out, "ALID", std::string_view{"A1\0", 3});
  fo4::test::write_subrecord(out, "FNAM", u32_of(0));
  fo4::test::write_subrecord(out, "ALED", std::string_view{"", 0});
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grup);
  return out.bytes;
}
fo4::FormKey key() { return fo4::FormKey::parse("000800:Q.esp"); }
fo4::Plugin load(std::uint32_t flags = 0) { return fo4::read_plugin(make_quest(flags), "Q.esp"); }
std::vector<std::string> signatures(const fo4::Plugin& plugin) {
  const auto* record = fo4::find_record(plugin, key());
  std::vector<std::string> out;
  for (const auto& sub : record->subrecords) out.push_back(sub.signature.to_string());
  return out;
}
std::size_t count(const fo4::Plugin& plugin, const char* signature) {
  std::size_t n = 0;
  for (const auto& s : signatures(plugin)) { if (s == signature) ++n; }
  return n;
}
fo4::Subrecord stage_member(std::string_view signature, std::initializer_list<std::byte> data) {
  return fo4::Subrecord{fo4::Signature::from_string(signature), std::vector<std::byte>{data}, false};
}
std::vector<std::byte> vmad_stage_fragment() {
  fo4::test::ByteWriter vmad;
  vmad.u16(6);
  vmad.u16(2);
  vmad.u16(0);
  vmad.u8(3);
  vmad.u16(1);
  vmad.u16(0);
  vmad.u16(10);
  vmad.u16(0);
  vmad.u32(0);
  vmad.u8(0);
  vmad.u16(0);
  vmad.u16(0);
  vmad.u16(0);
  return vmad.bytes;
}
fo4::Plugin load_edid_vmad_quest(std::uint32_t flags) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x900, 1.0f, 0x80);
  const auto grup = fo4::test::begin_group(out, "QUST", 0);
  const auto rec = fo4::test::begin_record(out, "QUST", flags, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Q\0", 2});
  fo4::test::write_subrecord(out, "VMAD", vmad_stage_fragment());
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grup);
  return fo4::read_plugin(out.bytes, "Q.esp");
}
}  // namespace
TEST(QuestAuthoring, PartialFormVmadKeepsMasterStageFragmentsOnUnchangedRewrite) {
  auto plugin = load_edid_vmad_quest(0x4000);
  const auto before = signatures(plugin);
  const auto vmad_before = fo4::find_record(plugin, key())->subrecords[1].data;
  const auto stages = fo4::forms::decode_quest_stages(plugin, key());
  EXPECT_TRUE(stages.stages.empty());
  fo4::forms::write_quest_stages(plugin, key(), stages);
  const auto objectives = fo4::forms::decode_quest_objectives(plugin, key());
  fo4::forms::write_quest_objectives(plugin, key(), objectives);
  EXPECT_EQ(signatures(plugin), before);
  EXPECT_EQ(fo4::find_record(plugin, key())->subrecords[1].data, vmad_before);
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(plugin), "Q.esp");
  EXPECT_EQ(signatures(reloaded), before);
  EXPECT_EQ(fo4::find_record(reloaded, key())->subrecords[1].data, vmad_before);
  EXPECT_TRUE(fo4::forms::decode_quest_stages(reloaded, key()).stages.empty());
}
TEST(QuestAuthoring, PartialFormVmadRefusesStagesItCannotBind) {
  auto partial = load_edid_vmad_quest(0x4000);
  const auto partial_before = fo4::write_plugin(partial);
  fo4::forms::QuestStages added;
  added.stages.emplace_back().index = 20;
  EXPECT_THROW(fo4::forms::write_quest_stages(partial, key(), added), fo4::forms::QuestError);
  EXPECT_EQ(fo4::write_plugin(partial), partial_before);
  auto full = load_edid_vmad_quest(0);
  const auto full_before = fo4::write_plugin(full);
  const auto none = fo4::forms::decode_quest_stages(full, key());
  EXPECT_THROW(fo4::forms::write_quest_stages(full, key(), none), fo4::forms::QuestError);
  EXPECT_EQ(fo4::write_plugin(full), full_before);
}
TEST(QuestAuthoring, PartialFormWithLocalStagesKeepsVmadValidation) {
  auto plugin = load(0x4000);
  auto& record = std::get<fo4::Record>(plugin.groups.front().children.front());
  const auto vmad = vmad_stage_fragment();
  record.subrecords.insert(record.subrecords.begin() + 1, fo4::Subrecord{fo4::sig_vmad, vmad, false});
  auto stages = fo4::forms::decode_quest_stages(plugin, key());
  fo4::forms::write_quest_stages(plugin, key(), stages);
  EXPECT_EQ(fo4::find_record(plugin, key())->subrecords[1].data, vmad);
  const auto before = fo4::write_plugin(plugin);
  stages.stages.clear();
  EXPECT_THROW(fo4::forms::write_quest_stages(plugin, key(), stages), fo4::forms::QuestError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(QuestAuthoring, RewritingUnchangedArraysIsByteExact) {
  auto plugin = load();
  const auto before = signatures(plugin);
  const auto stages = fo4::forms::decode_quest_stages(plugin, key());
  fo4::forms::write_quest_stages(plugin, key(), stages);
  const auto objectives = fo4::forms::decode_quest_objectives(plugin, key());
  fo4::forms::write_quest_objectives(plugin, key(), objectives);
  EXPECT_EQ(signatures(plugin), before);
}
TEST(QuestAuthoring, AddAndRemoveStageLeavesObjectivesAndAliasesIntact) {
  auto plugin = load();
  const auto objectives_before = fo4::forms::decode_quest_objectives(plugin, key());
  const auto aliases_before = count(plugin, "ALST");
  fo4::forms::QuestStage stage;
  stage.index = 30;
  stage.flags = 0;
  fo4::forms::QuestLogEntry entry;
  entry.flags = 2;
  stage.log_entries.push_back(entry);
  fo4::forms::add_quest_stage(plugin, key(), stage);
  auto stages = fo4::forms::decode_quest_stages(plugin, key());
  ASSERT_EQ(stages.stages.size(), 3u);
  EXPECT_EQ(stages.stages[2].index, 30u);
  const auto objectives_after = fo4::forms::decode_quest_objectives(plugin, key());
  EXPECT_EQ(objectives_after.objectives.size(), objectives_before.objectives.size());
  EXPECT_EQ(count(plugin, "ALST"), aliases_before);
  EXPECT_TRUE(fo4::forms::remove_quest_stage(plugin, key(), 30));
  stages = fo4::forms::decode_quest_stages(plugin, key());
  EXPECT_EQ(stages.stages.size(), 2u);
  EXPECT_FALSE(fo4::forms::remove_quest_stage(plugin, key(), 999));
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(plugin), "Q.esp");
  EXPECT_EQ(fo4::forms::decode_quest_stages(reloaded, key()).stages.size(), 2u);
  EXPECT_EQ(fo4::forms::decode_quest_objectives(reloaded, key()).objectives.size(), 2u);
}
TEST(QuestAuthoring, DuplicateStageIndexIsRefused) {
  auto plugin = load();
  fo4::forms::QuestStage stage;
  stage.index = 10;
  EXPECT_THROW(fo4::forms::add_quest_stage(plugin, key(), stage), fo4::forms::QuestError);
  EXPECT_EQ(fo4::forms::decode_quest_stages(plugin, key()).stages.size(), 2u);
}
TEST(QuestAuthoring, StageBodyMatchingDoesNotCrossBinaryMemberBoundaries) {
  fo4::Record record;
  record.subrecords.push_back( fo4::Subrecord{fo4::sig_vmad, vmad_stage_fragment(), false});
  fo4::forms::QuestStages previous;
  fo4::forms::QuestStage old_stage;
  old_stage.index = 10;
  old_stage.leading_members = {
      stage_member("AAAA", {std::byte{0x11}}), stage_member("BCDE", {std::byte{0x00}, std::byte{0x45}, std::byte{0x46}, std::byte{0x47}, std::byte{0x48}}), };
  previous.stages.push_back(old_stage);
  fo4::forms::QuestStages next;
  fo4::forms::QuestStage replacement;
  replacement.index = 30;
  replacement.leading_members = {
      stage_member("AAAA", {std::byte{0x11}, std::byte{0x00}, std::byte{0x42}, std::byte{0x43}, std::byte{0x44}, std::byte{0x45}}), stage_member("EFGH", {}), };
  next.stages.push_back(replacement);
  const auto before = record.subrecords.front().data;
  EXPECT_THROW(fo4::forms::sync_quest_vmad_stages(record, previous, next), fo4::forms::QuestError);
  EXPECT_EQ(record.subrecords.front().data, before);
}
TEST(QuestAuthoring, ReorderStagePreservesLogEntriesAndNeighbours) {
  auto plugin = load();
  const auto aliases_before = count(plugin, "ALST");
  EXPECT_TRUE(fo4::forms::reorder_quest_stage(plugin, key(), 20, 0));
  const auto stages = fo4::forms::decode_quest_stages(plugin, key());
  ASSERT_EQ(stages.stages.size(), 2u);
  EXPECT_EQ(stages.stages[0].index, 20u);
  EXPECT_EQ(stages.stages[1].index, 10u);
  ASSERT_EQ(stages.stages[1].log_entries.size(), 1u);
  EXPECT_EQ(stages.stages[1].log_entries[0].members.size(), 3u);
  EXPECT_EQ(count(plugin, "ALST"), aliases_before);
  EXPECT_FALSE(fo4::forms::reorder_quest_stage(plugin, key(), 999, 0));
}
TEST(QuestAuthoring, AddRemoveAndReorderObjectivesLeaveStagesIntact) {
  auto plugin = load();
  const auto stages_before = fo4::forms::decode_quest_stages(plugin, key());
  fo4::forms::QuestObjective objective;
  objective.index = 3;
  objective.flags = 1;
  fo4::forms::QuestObjectiveTarget target;
  target.alias = 9;
  objective.targets.push_back(target);
  fo4::forms::add_quest_objective(plugin, key(), objective);
  auto objectives = fo4::forms::decode_quest_objectives(plugin, key());
  ASSERT_EQ(objectives.objectives.size(), 3u);
  EXPECT_EQ(objectives.objectives[2].index, 3u);
  EXPECT_EQ(objectives.objectives[2].targets.size(), 1u);
  EXPECT_TRUE(fo4::forms::reorder_quest_objective(plugin, key(), 3, 0));
  objectives = fo4::forms::decode_quest_objectives(plugin, key());
  EXPECT_EQ(objectives.objectives[0].index, 3u);
  EXPECT_TRUE(fo4::forms::remove_quest_objective(plugin, key(), 3));
  objectives = fo4::forms::decode_quest_objectives(plugin, key());
  EXPECT_EQ(objectives.objectives.size(), 2u);
  EXPECT_FALSE(fo4::forms::remove_quest_objective(plugin, key(), 999));
  const auto stages_after = fo4::forms::decode_quest_stages(plugin, key());
  ASSERT_EQ(stages_after.stages.size(), stages_before.stages.size());
  EXPECT_EQ(stages_after.stages[0].unknown, stages_before.stages[0].unknown);
  EXPECT_EQ(stages_after.stages[0].log_entries[0].members.size(), stages_before.stages[0].log_entries[0].members.size());
}
TEST(QuestAuthoring, ReorderAliasMovesItsWholeRun) {
  auto plugin = load();
  const auto stages_before = fo4::forms::decode_quest_stages(plugin, key());
  EXPECT_TRUE(fo4::forms::reorder_quest_alias(plugin, key(), 1, 0));
  const auto aliases = fo4::forms::decode_quest_aliases(plugin, key());
  ASSERT_EQ(aliases.aliases.size(), 2u);
  EXPECT_EQ(aliases.aliases[0].id, 1u);
  EXPECT_EQ(aliases.aliases[1].id, 0u);
  EXPECT_EQ(count(plugin, "ALED"), 2u);
  EXPECT_EQ(fo4::forms::decode_quest_stages(plugin, key()).stages.size(), stages_before.stages.size());
  EXPECT_EQ(fo4::forms::decode_quest_objectives(plugin, key()).objectives.size(), 2u);
  EXPECT_FALSE(fo4::forms::reorder_quest_alias(plugin, key(), 99, 0));
}
}  // namespace sec_test_quest_authoring

namespace sec_test_quest_record_index {
using namespace fo4::test;
// Constraint: the indexed read the environment APIs use must decode what the by-plugin read decodes.
TEST(QuestStructure, IndexedReadMatchesThePluginRead) {
  const auto plugin = quest_structure_plugin();
  const fo4::RecordIndex index(plugin);
  const auto searched = fo4::quest::read_quest_structure(plugin, structure_quest_key());
  const auto indexed = fo4::quest::read_quest_structure(index, structure_quest_key());
  EXPECT_EQ(indexed.stages_supported, searched.stages_supported);
  EXPECT_EQ(indexed.objectives_supported, searched.objectives_supported);
  EXPECT_EQ(indexed.aliases_supported, searched.aliases_supported);
  EXPECT_EQ(indexed.stages.stages.size(), searched.stages.stages.size());
  EXPECT_EQ(indexed.objectives.objectives.size(), searched.objectives.objectives.size());
  ASSERT_EQ(indexed.aliases.aliases.size(), searched.aliases.aliases.size());
  for (std::size_t i = 0; i < indexed.aliases.aliases.size(); ++i) { EXPECT_EQ(indexed.aliases.aliases[i].name, searched.aliases.aliases[i].name); }
  EXPECT_EQ(indexed.condition_lists.size(), searched.condition_lists.size());
  EXPECT_EQ(indexed.unsupported.size(), searched.unsupported.size());
}
}  // namespace sec_test_quest_record_index
