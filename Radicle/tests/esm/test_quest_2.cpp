#include "esm_test_helpers.hpp"
#include "fo4/c_api_authoring.h"
#include "fo4/plugin/writer.hpp"
#include "fo4/schema/form_links.hpp"
#include "test_quest_structure_fixture.hpp"
#include <cstdio>
#include <nlohmann/json.hpp>

namespace sec_test_quest_structure_p2 {
using namespace test_quest_structure_shared;
TEST(QuestStructure, BulkReadsTheStartGameFlag) {
  using namespace fo4::test;
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x900, 1.0f, 0);
  const auto group = begin_group(out, "QUST", 0);
  const auto record = begin_record(out, "QUST", 0, 0x800);
  write_subrecord(out, "EDID", std::string_view("StartQuest\0", 11));
  ByteWriter dnam;
  dnam.u16(1);
  dnam.u16(0);
  dnam.u32(0);
  dnam.u32(0);
  write_subrecord(out, "DNAM", dnam.bytes);
  end_record(out, record);
  end_group(out, group);
  const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto dir = std::filesystem::temp_directory_path() / ("quest_bulk_flag_" + std::to_string(id));
  std::filesystem::create_directories(dir);
  const auto path = dir / "QuestFlag.esp";
  {
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  }
  const auto text = path.string();
  const char* paths[] = {text.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_quest_bulk_row* rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_quest_bulk(env, &rows, &count), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(count, 1u);
  EXPECT_EQ(rows[0].start_game_enabled, 1);
  EXPECT_EQ(rows[0].key.local_id, 0x800u);
  radicle_env_quest_bulk_free(rows, count);
  radicle_env_destroy(env);
  std::error_code error;
  std::filesystem::remove_all(dir, error);
}
TEST(QuestStructure, StagesObjectivesAndAliasesRoundTripThroughTheGenericPaths) {
  auto plugin = quest_structure_plugin();
  EXPECT_EQ(list_size(plugin, "QUST\\Stages"), 2u);
  EXPECT_EQ(list_size(plugin, "QUST\\LogEntries"), 1u);
  EXPECT_EQ(list_size(plugin, "QUST\\Objectives"), 1u);
  EXPECT_EQ(list_size(plugin, "QUST\\ObjectiveTargets"), 1u);
  EXPECT_EQ(list_size(plugin, "QUST\\Aliases"), 2u);
  EXPECT_EQ(list_size(plugin, "QUST\\CollectionEntries"), 2u);
  insert_element(plugin, "QUST\\Stages", 1);
  write_field(plugin, "QUST\\StageIndex", 1, "15");
  write_field(plugin, "QUST\\StageFlags", 1, "2");
  write_field(plugin, "QUST\\LogEntryFlags", 1, "3");
  write_field(plugin, "QUST\\LogEntryText", 1, "Reach the vault");
  {
    const auto structure = read_structure(plugin);
    ASSERT_EQ(structure.stages.stages.size(), 3u);
    EXPECT_EQ(structure.stages.stages[0].index, 10u);
    EXPECT_EQ(structure.stages.stages[0].log_entries.size(), 1u);
    EXPECT_EQ(structure.stages.stages[1].index, 15u);
    EXPECT_EQ(structure.stages.stages[1].flags, 2u);
    ASSERT_EQ(structure.stages.stages[1].log_entries.size(), 1u);
    EXPECT_EQ(structure.stages.stages[1].log_entries[0].flags, 3u);
    EXPECT_EQ(structure.stages.stages[2].index, 20u);
    EXPECT_TRUE(structure.stages.stages[2].log_entries.empty());
    EXPECT_EQ(structure.objectives.objectives.size(), 1u);
  }
  EXPECT_EQ(list_size(plugin, "QUST\\LogEntries"), 2u);
  ASSERT_EQ(fo4::remove_record_list_element(plugin, structure_quest_key(), "QUST\\Stages", 0), fo4::FieldStatus::ok);
  {
    const auto structure = read_structure(plugin);
    ASSERT_EQ(structure.stages.stages.size(), 2u);
    EXPECT_EQ(structure.stages.stages[0].index, 15u);
    EXPECT_EQ(structure.stages.stages[1].index, 20u);
    EXPECT_EQ(list_size(plugin, "QUST\\LogEntries"), 1u);
  }
  insert_element(plugin, "QUST\\Objectives", 1);
  write_field(plugin, "QUST\\ObjectiveIndex", 1, "31");
  write_field(plugin, "QUST\\ObjectiveFlags", 1, "1");
  insert_element(plugin, "QUST\\ObjectiveTargets", 1);
  write_field(plugin, "QUST\\TargetAlias", 1, "-1");
  write_field(plugin, "QUST\\TargetFlags", 1, "6");
  {
    const auto structure = read_structure(plugin);
    ASSERT_EQ(structure.objectives.objectives.size(), 2u);
    EXPECT_EQ(structure.objectives.objectives[1].index, 31u);
    EXPECT_EQ(structure.objectives.objectives[1].flags, 1u);
    EXPECT_TRUE(structure.objectives.objectives[1].targets.size() == 1u);
    EXPECT_EQ(structure.objectives.objectives[0].index, 30u);
    EXPECT_EQ(structure.objectives.objectives[0].targets.size(), 1u);
  }
  insert_element(plugin, "QUST\\Aliases", 2);
  write_field(plugin, "QUST\\ReferenceAliasID", 1, "9");
  write_field(plugin, "QUST\\AliasName", 2, "spare");
  write_field(plugin, "QUST\\NextAliasID", 0, "10");
  insert_element(plugin, "QUST\\CollectionEntries", 2);
  write_field(plugin, "QUST\\CollectionEntryID", 2, "5");
  {
    const auto structure = read_structure(plugin);
    ASSERT_EQ(structure.aliases.aliases.size(), 6u);
    EXPECT_EQ(structure.aliases.next_alias_id, 10u);
    EXPECT_EQ(structure.aliases.aliases[0].name, "ref");
    EXPECT_EQ(structure.aliases.aliases[1].name, "loc");
    EXPECT_EQ(structure.aliases.aliases[2].id, 9u);
    EXPECT_EQ(structure.aliases.aliases[2].name, "spare");
    EXPECT_EQ(structure.aliases.aliases[2].kind, fo4::forms::QuestAliasKind::reference);
    ASSERT_EQ(structure.aliases.aliases[3].kind, fo4::forms::QuestAliasKind::collection);
    ASSERT_EQ(structure.aliases.aliases[3].collection_entries.size(), 1u);
    EXPECT_EQ(structure.aliases.aliases[3].collection_entries[0].id, 3u);
    EXPECT_EQ(structure.aliases.aliases[3].collection_entries[0].max_initial_fill_count, 2);
    ASSERT_EQ(structure.aliases.aliases[4].collection_entries.size(), 1u);
    EXPECT_EQ(structure.aliases.aliases[4].collection_entries[0].id, 4u);
    ASSERT_EQ(structure.aliases.aliases[5].collection_entries.size(), 1u);
    EXPECT_EQ(structure.aliases.aliases[5].collection_entries[0].id, 5u);
  }
  ASSERT_EQ(fo4::remove_record_list_element(plugin, structure_quest_key(), "QUST\\Aliases", 0), fo4::FieldStatus::ok);
  ASSERT_EQ(fo4::remove_record_list_element(plugin, structure_quest_key(), "QUST\\CollectionEntries", 0), fo4::FieldStatus::ok);
  {
    const auto structure = read_structure(plugin);
    ASSERT_EQ(structure.aliases.aliases.size(), 4u);
    EXPECT_EQ(structure.aliases.aliases[0].name, "loc");
    EXPECT_EQ(structure.aliases.aliases[1].name, "spare");
    ASSERT_EQ(structure.aliases.aliases[2].collection_entries.size(), 1u);
    EXPECT_EQ(structure.aliases.aliases[2].collection_entries[0].id, 4u);
    ASSERT_EQ(structure.aliases.aliases[3].collection_entries.size(), 1u);
    EXPECT_EQ(structure.aliases.aliases[3].collection_entries[0].id, 5u);
    EXPECT_EQ(structure.stages.stages.size(), 2u);
    EXPECT_EQ(structure.objectives.objectives.size(), 2u);
  }
}
TEST(QuestStructure, ObjectiveTargetListsFollowTheFormVersionWidth) {
  auto old_plugin = quest_structure_plugin();
  change_quest(old_plugin, [](fo4::Record& record) {
    record.header.form_version = 81;
    for (auto& member : record.subrecords) { if (member.signature == fo4::Signature::from_string("QSTA")) member.data.resize(8); }
  });
  EXPECT_EQ(list_size(old_plugin, "QUST\\ObjectiveTargets"), 1u);
  EXPECT_EQ(read_field(old_plugin, "QUST\\TargetAlias", 0), "-1");
  EXPECT_EQ(read_field(old_plugin, "QUST\\TargetFlags", 0), "6");
  write_field(old_plugin, "QUST\\TargetFlags", 0, "7");
  EXPECT_EQ(read_field(old_plugin, "QUST\\TargetFlags", 0), "7");
  insert_element(old_plugin, "QUST\\ObjectiveTargets", 1);
  EXPECT_EQ(quest_target_widths(old_plugin), "8 8");
  write_field(old_plugin, "QUST\\TargetAlias", 1, "4");
  {
    const auto structure = fo4::quest::read_quest_structure(old_plugin, structure_quest_key());
    EXPECT_TRUE(structure.objectives_supported);
    ASSERT_EQ(structure.objectives.objectives.size(), 1u);
    ASSERT_EQ(structure.objectives.objectives[0].targets.size(), 2u);
    EXPECT_EQ(structure.objectives.objectives[0].targets[1].alias, 4);
  }
  remove_element(old_plugin, "QUST\\ObjectiveTargets", 0);
  EXPECT_EQ(quest_target_widths(old_plugin), "8");
  auto plugin = quest_structure_plugin();
  insert_element(plugin, "QUST\\ObjectiveTargets", 1);
  EXPECT_EQ(quest_target_widths(plugin), "12 12");
  EXPECT_EQ(read_structure(plugin).objectives.objectives[0].targets.size(), 2u);
}
TEST(QuestStructure, GreedyStopsAndCloserBoundEveryRemoval) {
  {
    auto plugin = quest_structure_plugin();
    remove_element(plugin, "QUST\\Stages", 1);
    EXPECT_EQ(quest_layout(plugin), "EDID CTDA NEXT CTDA INDX QSDT CTDA CIS1 CIS2 NAM2 CNAM QOBJ FNAM NNAM QSTA CTDA ANAM "
              "ALST ALID FNAM ALFI ALFR CTDA ALED ALLS ALID FNAM ALFA KNAM CTDA ALCC ALED ALCS ALMI ALST ALID FNAM ALED ALCS ALMI ALST ALID FNAM ALED NNAM");
  }
  {
    auto plugin = quest_structure_plugin();
    remove_element(plugin, "QUST\\Objectives", 0);
    EXPECT_EQ(quest_layout(plugin), "EDID CTDA NEXT CTDA INDX QSDT CTDA CIS1 CIS2 NAM2 CNAM INDX ANAM "
              "ALST ALID FNAM ALFI ALFR CTDA ALED ALLS ALID FNAM ALFA KNAM CTDA ALCC ALED ALCS ALMI ALST ALID FNAM ALED ALCS ALMI ALST ALID FNAM ALED NNAM");
    remove_element(plugin, "QUST\\Aliases", 1);
    EXPECT_EQ(quest_layout(plugin), "EDID CTDA NEXT CTDA INDX QSDT CTDA CIS1 CIS2 NAM2 CNAM INDX ANAM "
              "ALST ALID FNAM ALFI ALFR CTDA ALED ALCS ALMI ALST ALID FNAM ALED ALCS ALMI ALST ALID FNAM ALED NNAM");
  }
  {
    auto plugin = quest_structure_plugin();
    change_quest(plugin, [](fo4::Record& record) {
      const auto first_end = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const fo4::Subrecord& sub) {
        return sub.signature == fo4::Signature::from_string("ALED");
      });
      record.subrecords.insert(first_end + 1, quest_condition(76));
    });
    ASSERT_EQ(list_size(plugin, "QUST\\Aliases"), 2u);
    remove_element(plugin, "QUST\\Aliases", 0);
    EXPECT_EQ(quest_layout(plugin), "EDID CTDA NEXT CTDA INDX QSDT CTDA CIS1 CIS2 NAM2 CNAM INDX QOBJ FNAM NNAM QSTA CTDA ANAM "
              "CTDA ALLS ALID FNAM ALFA KNAM CTDA ALCC ALED ALCS ALMI ALST ALID FNAM ALED ALCS ALMI ALST ALID FNAM ALED NNAM");
  }
}
TEST(QuestStructure, RemovalsWithoutNextAliasIdLeaveTheAliasesIntact) {
  const auto without_anam = [] {
    auto plugin = quest_structure_plugin();
    change_quest(plugin, [](fo4::Record& record) {
      const auto anam = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const fo4::Subrecord& sub) {
        return sub.signature == fo4::Signature::from_string("ANAM");
      });
      record.subrecords.erase(anam);
    });
    return plugin;
  };
  const std::string aliases = "ALST ALID FNAM ALFI ALFR CTDA ALED ALLS ALID FNAM ALFA KNAM CTDA ALCC ALED ALCS ALMI ALST ALID FNAM ALED ALCS ALMI ALST ALID FNAM ALED NNAM";
  {
    auto plugin = without_anam();
    remove_element(plugin, "QUST\\Objectives", 0);
    EXPECT_EQ(quest_layout(plugin), "EDID CTDA NEXT CTDA INDX QSDT CTDA CIS1 CIS2 NAM2 CNAM INDX " + aliases);
    EXPECT_EQ(list_size(plugin, "QUST\\Aliases"), 2u);
    EXPECT_EQ(list_size(plugin, "QUST\\CollectionEntries"), 2u);
  }
  {
    auto plugin = without_anam();
    remove_element(plugin, "QUST\\Stages", 1);
    EXPECT_EQ(quest_layout(plugin), "EDID CTDA NEXT CTDA INDX QSDT CTDA CIS1 CIS2 NAM2 CNAM QOBJ FNAM NNAM QSTA CTDA " + aliases);
    EXPECT_EQ(list_size(plugin, "QUST\\Aliases"), 2u);
  }
  {
    auto plugin = without_anam();
    remove_element(plugin, "QUST\\ObjectiveTargets", 0);
    EXPECT_EQ(quest_layout(plugin), "EDID CTDA NEXT CTDA INDX QSDT CTDA CIS1 CIS2 NAM2 CNAM INDX QOBJ FNAM NNAM " + aliases);
  }
  {
    auto plugin = without_anam();
    remove_element(plugin, "QUST\\LogEntries", 0);
    EXPECT_EQ(list_size(plugin, "QUST\\Aliases"), 2u);
    EXPECT_EQ(list_size(plugin, "QUST\\CollectionEntries"), 2u);
  }
}
TEST(QuestStructure, AliasRowsAreFlatPerSignatureCountsNotAliasesIndexes) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [](fo4::Record& record) {
    const auto anam = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const fo4::Subrecord& sub) {
      return sub.signature == fo4::Signature::from_string("ANAM");
    });
    record.subrecords.erase(anam + 1, record.subrecords.end());
    const std::vector<fo4::Subrecord> aliases = {
        quest_u32("ALCS", 3), quest_member("ALMI", {std::byte{1}}), quest_u32("ALST", 3), quest_member("ALED"),
        quest_u32("ALST", 1), quest_string("ALID", "ref"), quest_u32("FNAM", 7),
        quest_member("ALED"), quest_u32("ALLS", 2), quest_u32("FNAM", 9), quest_member("ALED"),
        quest_u32("ALST", 5), quest_string("ALID", "ref2"), quest_u32("FNAM", 7), quest_member("ALED"), quest_u32("ALCS", 4),
        quest_member("ALMI", {std::byte{1}}), quest_u32("ALST", 4), quest_member("ALED")};
    for (const auto& subrecord : aliases) record.subrecords.insert(record.subrecords.end(), subrecord);
  });
  EXPECT_EQ(list_size(plugin, "QUST\\Aliases"), 3u);
  EXPECT_EQ(list_size(plugin, "QUST\\CollectionEntries"), 2u);
  EXPECT_EQ(read_field(plugin, "QUST\\ReferenceAliasID", 0), "3");
  EXPECT_EQ(read_field(plugin, "QUST\\ReferenceAliasID", 1), "1");
  EXPECT_EQ(read_field(plugin, "QUST\\ReferenceAliasID", 2), "5");
  EXPECT_EQ(read_field(plugin, "QUST\\LocationAliasID", 0), "2");
  EXPECT_EQ(read_field(plugin, "QUST\\LocationAliasID", 1), "status 5");
  EXPECT_EQ(read_field(plugin, "QUST\\AliasName", 0), "ref");
  EXPECT_EQ(read_field(plugin, "QUST\\AliasName", 1), "ref2");
  EXPECT_EQ(read_field(plugin, "QUST\\AliasName", 2), "status 5");
  EXPECT_EQ(read_field(plugin, "QUST\\CollectionEntryID", 0), "3");
  EXPECT_EQ(read_field(plugin, "QUST\\CollectionEntryID", 1), "4");
  remove_element(plugin, "QUST\\Aliases", 1);
  EXPECT_EQ(read_field(plugin, "QUST\\LocationAliasID", 0), "status 5");
  EXPECT_EQ(read_field(plugin, "QUST\\ReferenceAliasID", 2), "5");
}
TEST(QuestStructure, AliasInsertLeavesTheIdAndNextAliasIdToTheCaller) {
  auto plugin = quest_structure_plugin();
  insert_element(plugin, "QUST\\Aliases", 2);
  EXPECT_EQ(read_field(plugin, "QUST\\ReferenceAliasID", 1), "0");
  EXPECT_EQ(read_field(plugin, "QUST\\NextAliasID", 0), "5");
  write_field(plugin, "QUST\\ReferenceAliasID", 1, "9");
  EXPECT_EQ(fo4::write_record_field(plugin, structure_quest_key(), "QUST\\NextAliasID", 0, "9"), fo4::FieldStatus::next_alias_id_too_low);
  write_field(plugin, "QUST\\NextAliasID", 0, "10");
  EXPECT_EQ(read_structure(plugin).aliases.next_alias_id, 10u);
}
TEST(QuestStructure, RefusesAnAliasIdAnotherAliasAlreadyHas) {
  auto plugin = quest_structure_plugin();
  const auto reference = read_field(plugin, "QUST\\ReferenceAliasID", 0);
  const auto collection = read_field(plugin, "QUST\\CollectionEntryID", 0);
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW(fo4::write_record_field(plugin, structure_quest_key(), "QUST\\CollectionEntryID", 0, reference), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::write_record_field(plugin, structure_quest_key(), "QUST\\ReferenceAliasID", 0, collection), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(QuestStructure, RecordImportJudgesAliasIdsOnTheFinishedRecord) {
  auto plugin = quest_structure_plugin();
  const auto apply = [&](const char* reference, const char* location) {
    const auto sub = [](const char* sig, const char* path, const char* name, const char* value) {
      return nlohmann::json{{"sig", sig}, {"fields", nlohmann::json::array({{{"path", path}, {"name", name}, {"value", value}}})}};
    };
    const nlohmann::json doc{{"formKey", "000800:Quests.esp"}, {"signature", "QUST"},
                             {"subrecords", nlohmann::json::array({sub("ALST", "QUST\\ReferenceAliasID", "Reference alias ID", reference),
                                                                   sub("ALLS", "QUST\\LocationAliasID", "Location alias ID", location)})}};
    return fo4::record_apply_json(plugin, structure_quest_key(), doc.dump()).status;
  };
  EXPECT_EQ(apply("2", "1"), fo4::RecordJsonImportStatus::committed);
  EXPECT_EQ(read_field(plugin, "QUST\\ReferenceAliasID", 0), "2");
  EXPECT_EQ(apply("1", "1"), fo4::RecordJsonImportStatus::refused);
  EXPECT_EQ(read_field(plugin, "QUST\\ReferenceAliasID", 0), "2");
}
TEST(QuestStructure, InsertingIntoAnEmptyCollectionCreatesTheCompleteAlias) {
  auto plugin = quest_structure_plugin();
  remove_element(plugin, "QUST\\CollectionEntries", 1);
  remove_element(plugin, "QUST\\CollectionEntries", 0);
  EXPECT_EQ(list_size(plugin, "QUST\\CollectionEntries"), 0u);
  EXPECT_EQ(read_structure(plugin).aliases.aliases.size(), 2u);
  insert_element(plugin, "QUST\\CollectionEntries", 0);
  write_field(plugin, "QUST\\CollectionEntryID", 0, "6");
  EXPECT_EQ(quest_layout(plugin), "EDID CTDA NEXT CTDA INDX QSDT CTDA CIS1 CIS2 NAM2 CNAM INDX QOBJ FNAM NNAM QSTA CTDA ANAM "
            "ALCS ALMI ALST ALID FNAM ALED ALST ALID FNAM ALFI ALFR CTDA ALED ALLS ALID FNAM ALFA KNAM CTDA ALCC ALED NNAM");
  const auto structure = read_structure(plugin);
  ASSERT_EQ(structure.aliases.aliases.size(), 3u);
  ASSERT_EQ(structure.aliases.aliases[0].kind, fo4::forms::QuestAliasKind::collection);
  ASSERT_EQ(structure.aliases.aliases[0].collection_entries.size(), 1u);
  EXPECT_EQ(structure.aliases.aliases[0].collection_entries[0].id, 6u);
  EXPECT_EQ(structure.aliases.aliases[0].collection_entries[0].max_initial_fill_count, std::optional<std::uint8_t>{1});
  EXPECT_EQ(read_field(plugin, "QUST\\ReferenceAliasID", 0), "6");
  write_field(plugin, "QUST\\ReferenceAliasID", 0, "7");
  EXPECT_EQ(read_field(plugin, "QUST\\CollectionEntryID", 0), "7");
}
TEST(QuestStructure, LogEntryInsertIsPositionalNotAddressedToAStage) {
  auto plugin = quest_structure_plugin();
  insert_element(plugin, "QUST\\LogEntries", 1);
  EXPECT_EQ(quest_layout(plugin), "EDID CTDA NEXT CTDA INDX QSDT CTDA CIS1 CIS2 NAM2 CNAM INDX QSDT CNAM QOBJ FNAM NNAM QSTA CTDA ANAM "
            "ALST ALID FNAM ALFI ALFR CTDA ALED ALLS ALID FNAM ALFA KNAM CTDA ALCC ALED ALCS ALMI ALST ALID FNAM ALED ALCS ALMI ALST ALID FNAM ALED NNAM");
  insert_element(plugin, "QUST\\LogEntries", 0);
  EXPECT_EQ(quest_layout(plugin), "EDID CTDA NEXT CTDA INDX QSDT CNAM QSDT CTDA CIS1 CIS2 NAM2 CNAM INDX QSDT CNAM QOBJ FNAM NNAM QSTA CTDA ANAM "
            "ALST ALID FNAM ALFI ALFR CTDA ALED ALLS ALID FNAM ALFA KNAM CTDA ALCC ALED ALCS ALMI ALST ALID FNAM ALED ALCS ALMI ALST ALID FNAM ALED NNAM");
  EXPECT_EQ(list_size(plugin, "QUST\\Stages"), 2u);
  EXPECT_EQ(list_size(plugin, "QUST\\LogEntries"), 3u);
}
TEST(QuestStructure, NestedLogEntriesAreAddressedByTheirStage) {
  auto plugin = quest_structure_plugin();
  const std::string tail = "QOBJ FNAM NNAM QSTA CTDA ANAM " + k_quest_aliases;
  EXPECT_EQ(list_size(plugin, "QUST\\Stages[0]\\LogEntries"), 1u);
  EXPECT_EQ(list_size(plugin, "QUST\\Stages[1]\\LogEntries"), 0u);
  insert_element(plugin, "QUST\\Stages[0]\\LogEntries", 1);
  EXPECT_EQ(quest_layout(plugin), k_quest_head + k_quest_stage0 + "QSDT CNAM INDX " + tail);
  write_field(plugin, "QUST\\LogEntryFlags", 1, "3");
  insert_element(plugin, "QUST\\Stages[1]\\LogEntries", 0);
  EXPECT_EQ(quest_layout(plugin), k_quest_head + k_quest_stage0 + "QSDT CNAM INDX QSDT CNAM " + tail);
  EXPECT_EQ(list_size(plugin, "QUST\\Stages[0]\\LogEntries"), 2u);
  EXPECT_EQ(list_size(plugin, "QUST\\Stages[1]\\LogEntries"), 1u);
  EXPECT_EQ(list_size(plugin, "QUST\\LogEntries"), 3u);
  EXPECT_EQ(read_field(plugin, "QUST\\Stages[0]\\LogEntries", 1), "0300");
  EXPECT_EQ(read_field(plugin, "QUST\\Stages[1]\\LogEntries", 0), "0000");
  EXPECT_EQ(read_field(plugin, "QUST\\Stages[1]\\LogEntries", 1), "status 6");
  {
    const auto structure = read_structure(plugin);
    ASSERT_EQ(structure.stages.stages.size(), 2u);
    ASSERT_EQ(structure.stages.stages[0].log_entries.size(), 2u);
    EXPECT_EQ(structure.stages.stages[0].log_entries[1].flags, 3u);
    EXPECT_EQ(structure.stages.stages[1].log_entries.size(), 1u);
  }
  remove_element(plugin, "QUST\\Stages[0]\\LogEntries", 0);
  remove_element(plugin, "QUST\\Stages[0]\\LogEntries", 0);
  EXPECT_EQ(quest_layout(plugin), k_quest_head + "INDX INDX QSDT CNAM " + tail);
  EXPECT_EQ(list_size(plugin, "QUST\\Stages[0]\\LogEntries"), 0u);
  insert_element(plugin, "QUST\\Stages[0]\\LogEntries", 0);
  EXPECT_EQ(quest_layout(plugin), k_quest_head + "INDX QSDT CNAM INDX QSDT CNAM " + tail);
  EXPECT_EQ(read_structure(plugin).stages.stages[0].log_entries.size(), 1u);
  EXPECT_EQ(insert_status(plugin, "QUST\\Stages[2]\\LogEntries", 0), fo4::FieldStatus::index_out_of_range);
  EXPECT_EQ(insert_status(plugin, "QUST\\Stages[0]\\LogEntries", 2), fo4::FieldStatus::index_out_of_range);
  EXPECT_EQ(size_status(plugin, "QUST\\Stages[2]\\LogEntries"), fo4::FieldStatus::index_out_of_range);
  EXPECT_EQ(fo4::remove_record_list_element(plugin, structure_quest_key(), "QUST\\Stages[1]\\LogEntries", 1), fo4::FieldStatus::index_out_of_range);
  EXPECT_EQ(read_field(plugin, "QUST\\Stages[2]\\LogEntries", 0), "status 6");
  for (const std::string_view path : {"QUST\\Stages[x]\\LogEntries", "QUST\\Stages[]\\LogEntries", "QUST\\Stages[0]",
                                      "QUST\\Stages[0]\\", "QUST\\Stages[0]\\Aliases", "QUST\\Objectives[0]\\LogEntries", "QUST\\Stages[0]\\LogEntries[0]",
                                      "QUST\\Stages[0]\\LogEntryFlags", "QUST\\Stages[1234567890]\\LogEntries", "QUST\\Stages[0]\\\\LogEntries"}) {
    EXPECT_EQ(insert_status(plugin, path, 0), fo4::FieldStatus::unknown_path) << path;
    EXPECT_EQ(size_status(plugin, path), fo4::FieldStatus::unknown_path) << path;
  }
  EXPECT_EQ(quest_layout(plugin), k_quest_head + "INDX QSDT CNAM INDX QSDT CNAM " + tail);
}
TEST(QuestStructure, NestedLogEntryElementsAreWrittenAndAppendedInTheirStage) {
  auto plugin = quest_structure_plugin();
  const std::string tail = "QOBJ FNAM NNAM QSTA CTDA ANAM " + k_quest_aliases;
  write_field(plugin, "QUST\\Stages[1]\\LogEntries", 0, "0500");
  EXPECT_EQ(quest_layout(plugin), k_quest_head + k_quest_stage0 + "INDX QSDT CNAM " + tail);
  EXPECT_EQ(list_size(plugin, "QUST\\Stages[0]\\LogEntries"), 1u);
  EXPECT_EQ(list_size(plugin, "QUST\\Stages[1]\\LogEntries"), 1u);
  EXPECT_EQ(read_field(plugin, "QUST\\Stages[1]\\LogEntries", 0), "0500");
  write_field(plugin, "QUST\\Stages[1]\\LogEntries", 0, "03686900");
  EXPECT_EQ(read_field(plugin, "QUST\\Stages[1]\\LogEntries", 0), "03686900");
  EXPECT_EQ(list_size(plugin, "QUST\\Stages[1]\\LogEntries"), 1u);
  write_field(plugin, "QUST\\Stages[1]\\LogEntries", 1, "0100");
  EXPECT_EQ(quest_layout(plugin), k_quest_head + k_quest_stage0 + "INDX QSDT CNAM QSDT CNAM " + tail);
  EXPECT_EQ(list_size(plugin, "QUST\\Stages[0]\\LogEntries"), 1u);
  EXPECT_EQ(list_size(plugin, "QUST\\Stages[1]\\LogEntries"), 2u);
  const auto structure = read_structure(plugin);
  ASSERT_EQ(structure.stages.stages.size(), 2u);
  EXPECT_EQ(structure.stages.stages[1].log_entries.size(), 2u);
  EXPECT_EQ(structure.stages.stages[1].log_entries[0].flags, 3u);
  EXPECT_EQ(structure.stages.stages[1].log_entries[1].flags, 1u);
  EXPECT_THROW(fo4::write_record_field(plugin, structure_quest_key(), "QUST\\Stages[1]\\LogEntries", 0, ""), fo4::schema::SubrecordGroupError);
  EXPECT_EQ(fo4::write_record_field(plugin, structure_quest_key(), "QUST\\Stages[5]\\LogEntries", 0, "0500"), fo4::FieldStatus::index_out_of_range);
  EXPECT_EQ(read_field(plugin, "QUST\\Stages[1]\\LogEntries", 0), "03686900");
}
TEST(QuestStructure, ScopedReadsUseTheGivenRecordNotTheOneWithTheSameKey) {
  auto edited = quest_structure_plugin();
  insert_element(edited, "QUST\\Stages", 0);
  const auto& given = *fo4::find_record(edited, structure_quest_key());
  const auto other = quest_structure_plugin();
  for (const std::string_view path : {"QUST\\Stages[0]\\LogEntries", "QUST\\Stages[1]\\LogEntries"}) {
    for (std::size_t index = 0; index < 2; ++index) {
      std::string expected;
      std::string actual;
      const auto want = fo4::read_record_field(edited, given, path, index, expected);
      const auto got = fo4::read_record_field(other, given, path, index, actual);
      EXPECT_EQ(got, want) << path << " " << index;
      EXPECT_EQ(actual, expected) << path << " " << index;
    }
  }
}
TEST(QuestStructure, NestedObjectiveTargetsAreAddressedByTheirObjective) {
  auto plugin = quest_structure_plugin();
  insert_element(plugin, "QUST\\Objectives", 1);
  const std::string first = k_quest_head + k_quest_stage0 + "INDX QOBJ FNAM NNAM QSTA CTDA ";
  const std::string second = "QOBJ FNAM NNAM ";
  EXPECT_EQ(quest_layout(plugin), first + second + "ANAM " + k_quest_aliases);
  {
    auto flat = plugin;
    insert_element(flat, "QUST\\ObjectiveTargets", 1);
    EXPECT_EQ(quest_layout(flat), first + second + "QSTA ANAM " + k_quest_aliases);
  }
  insert_element(plugin, "QUST\\Objectives[0]\\ObjectiveTargets", 1);
  EXPECT_EQ(quest_layout(plugin), first + "QSTA " + second + "ANAM " + k_quest_aliases);
  insert_element(plugin, "QUST\\Objectives[1]\\ObjectiveTargets", 0);
  EXPECT_EQ(quest_layout(plugin), first + "QSTA " + second + "QSTA ANAM " + k_quest_aliases);
  EXPECT_EQ(list_size(plugin, "QUST\\Objectives[0]\\ObjectiveTargets"), 2u);
  EXPECT_EQ(list_size(plugin, "QUST\\Objectives[1]\\ObjectiveTargets"), 1u);
  EXPECT_EQ(list_size(plugin, "QUST\\ObjectiveTargets"), 3u);
  write_field(plugin, "QUST\\TargetAlias", 1, "4");
  write_field(plugin, "QUST\\TargetAlias", 2, "5");
  {
    const auto structure = read_structure(plugin);
    ASSERT_EQ(structure.objectives.objectives.size(), 2u);
    ASSERT_EQ(structure.objectives.objectives[0].targets.size(), 2u);
    EXPECT_EQ(structure.objectives.objectives[0].targets[1].alias, 4);
    ASSERT_EQ(structure.objectives.objectives[1].targets.size(), 1u);
    EXPECT_EQ(structure.objectives.objectives[1].targets[0].alias, 5);
  }
  remove_element(plugin, "QUST\\Objectives[0]\\ObjectiveTargets", 0);
  EXPECT_EQ(quest_layout(plugin), k_quest_head + k_quest_stage0 + "INDX QOBJ FNAM NNAM QSTA " + second + "QSTA ANAM " + k_quest_aliases);
  EXPECT_EQ(read_structure(plugin).objectives.objectives[0].targets[0].alias, 4);
  EXPECT_EQ(insert_status(plugin, "QUST\\Objectives[2]\\ObjectiveTargets", 0), fo4::FieldStatus::index_out_of_range);
  auto old_plugin = quest_structure_plugin();
  change_quest(old_plugin, [](fo4::Record& record) {
    record.header.form_version = 81;
    for (auto& member : record.subrecords) { if (member.signature == fo4::Signature::from_string("QSTA")) member.data.resize(8); }
  });
  insert_element(old_plugin, "QUST\\Objectives[0]\\ObjectiveTargets", 1);
  EXPECT_EQ(quest_target_widths(old_plugin), "8 8");
  EXPECT_EQ(read_structure(old_plugin).objectives.objectives[0].targets.size(), 2u);
}
TEST(QuestStructure, NestedInsertsWithoutNextAliasIdStayInsideTheirParent) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [](fo4::Record& record) {
    const auto anam = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const fo4::Subrecord& sub) {
      return sub.signature == fo4::Signature::from_string("ANAM");
    });
    record.subrecords.erase(anam);
  });
  insert_element(plugin, "QUST\\Objectives[0]\\ObjectiveTargets", 1);
  EXPECT_EQ(quest_layout(plugin), k_quest_head + k_quest_stage0 + "INDX QOBJ FNAM NNAM QSTA CTDA QSTA " + k_quest_aliases);
  remove_element(plugin, "QUST\\Objectives[0]\\ObjectiveTargets", 1);
  remove_element(plugin, "QUST\\Objectives[0]\\ObjectiveTargets", 0);
  EXPECT_EQ(quest_layout(plugin), k_quest_head + k_quest_stage0 + "INDX QOBJ FNAM NNAM " + k_quest_aliases);
  insert_element(plugin, "QUST\\Objectives[0]\\ObjectiveTargets", 0);
  EXPECT_EQ(quest_layout(plugin), k_quest_head + k_quest_stage0 + "INDX QOBJ FNAM NNAM QSTA " + k_quest_aliases);
  insert_element(plugin, "QUST\\Stages[1]\\LogEntries", 0);
  EXPECT_EQ(quest_layout(plugin), k_quest_head + k_quest_stage0 + "INDX QSDT CNAM QOBJ FNAM NNAM QSTA " + k_quest_aliases);
  remove_element(plugin, "QUST\\Stages[1]\\LogEntries", 0);
  EXPECT_EQ(list_size(plugin, "QUST\\Aliases"), 2u);
  EXPECT_EQ(list_size(plugin, "QUST\\CollectionEntries"), 2u);
}
TEST(QuestStructure, NestedGroupMemberClearUsesTheParentRelativeIndex) {
  auto plugin = quest_structure_plugin();
  insert_element(plugin, "QUST\\Stages[1]\\LogEntries", 0);
  fo4::ScopedGroupPath scoped;
  ASSERT_EQ(fo4::resolve_group_path(plugin, structure_quest_key(), "QUST\\Stages[1]\\LogEntries", scoped), fo4::FieldStatus::ok);
  ASSERT_TRUE(scoped.within.has_value());
  EXPECT_EQ(fo4::set_record_subrecord_group_member(plugin, structure_quest_key(), scoped.group, 0, fo4::Signature::from_string("CNAM"), false, &*scoped.within),
            fo4::SubrecordGroupMutationStatus::updated);
  EXPECT_EQ(quest_layout(plugin), k_quest_head + k_quest_stage0 + "INDX QSDT QOBJ FNAM NNAM QSTA CTDA ANAM " + k_quest_aliases);
  fo4::ScopedGroupPath flat;
  EXPECT_EQ(fo4::resolve_group_path(plugin, structure_quest_key(), "QUST\\LogEntries", flat), fo4::FieldStatus::ok);
  EXPECT_FALSE(flat.within.has_value());
  EXPECT_EQ(fo4::resolve_group_path(plugin, structure_quest_key(), "QUST\\Stages[2]\\LogEntries", flat), fo4::FieldStatus::index_out_of_range);
  EXPECT_EQ(fo4::resolve_group_path(plugin, structure_quest_key(), "QUST\\Stages[0]\\Aliases", flat), fo4::FieldStatus::unknown_path);
  const auto aliases = fo4::schema::subrecord_group_descriptor(fo4::Signature::from_string("QUST"), "QUST\\Aliases");
  ASSERT_TRUE(aliases.has_value());
  EXPECT_THROW(fo4::subrecord_group_spans(plugin, structure_quest_key(), *aliases, &*scoped.within), fo4::schema::SubrecordGroupError);
}
TEST(QuestStructure, ParentAddressedMemberSetReportsBadRecordsAsInvalidArgument) {
  const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto dir = std::filesystem::temp_directory_path() / ("quest_nested_bad_" + std::to_string(id));
  std::filesystem::create_directories(dir);
  const radicle_form_key key{"Quests.esp", 0x800};
  const auto set_status = [&](const char* name, const std::function<void(fo4::Record&)>& change, const char* path) {
    auto value = quest_structure_plugin();
    change_quest(value, change);
    std::filesystem::create_directories(dir / name);
    const auto file = dir / name / "Quests.esp";
    fo4::write_plugin_file(value, file);
    radicle_plugin* plugin = nullptr;
    EXPECT_EQ(radicle_plugin_read_file(file.string().c_str(), &plugin), RADICLE_STATUS_OK) << radicle_last_error();
    const auto status = radicle_plugin_subrecord_group_member_set(plugin, key, path, 0, "CNAM", 0);
    radicle_plugin_destroy(plugin);
    return status;
  };
  const char* scoped = "QUST\\Stages[0]\\LogEntries";
  EXPECT_EQ(set_status("intact", [](fo4::Record&) {}, scoped), RADICLE_STATUS_OK) << radicle_last_error();
  const auto wrong_record = [](fo4::Record& record) { record.header.signature = fo4::Signature::from_string("KYWD"); };
  EXPECT_EQ(set_status("wrong", wrong_record, scoped), RADICLE_STATUS_INVALID_ARGUMENT);
  const auto short_index = [](fo4::Record& record) {
    for (auto& member : record.subrecords) { if (member.signature == fo4::Signature::from_string("INDX")) member.data.resize(3); }
  };
  EXPECT_EQ(set_status("short", short_index, scoped), RADICLE_STATUS_INVALID_ARGUMENT);
  std::error_code error;
  std::filesystem::remove_all(dir, error);
}
TEST(QuestStructure, ParentAddressedPathsWorkThroughTheExistingCExports) {
  const auto plugin_value = quest_structure_plugin();
  const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto dir = std::filesystem::temp_directory_path() / ("quest_nested_c_" + std::to_string(id));
  std::filesystem::create_directories(dir);
  const auto path = dir / "Quests.esp";
  fo4::write_plugin_file(plugin_value, path);
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_form_key key{"Quests.esp", 0x800};
  size_t size = 99;
  EXPECT_EQ(radicle_plugin_list_size(plugin, key, "QUST\\Stages[0]\\LogEntries", &size), RADICLE_STATUS_OK);
  EXPECT_EQ(size, 1u);
  EXPECT_EQ(radicle_plugin_list_insert(plugin, key, "QUST\\Stages[1]\\LogEntries", 0, nullptr), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_plugin_list_size(plugin, key, "QUST\\Stages[1]\\LogEntries", &size), RADICLE_STATUS_OK);
  EXPECT_EQ(size, 1u);
  EXPECT_EQ(radicle_plugin_list_size(plugin, key, "QUST\\Stages[0]\\LogEntries", &size), RADICLE_STATUS_OK);
  EXPECT_EQ(size, 1u);
  EXPECT_EQ(radicle_plugin_subrecord_group_member_set(plugin, key, "QUST\\Stages[1]\\LogEntries", 0, "CNAM", 0), RADICLE_STATUS_OK) << radicle_last_error();
  {
    const auto saved_path = dir / "Saved.esp";
    ASSERT_EQ(radicle_plugin_write_file(plugin, saved_path.string().c_str()), RADICLE_STATUS_OK) << radicle_last_error();
    const auto saved = fo4::read_plugin_file(saved_path);
    const auto* record = fo4::find_record(saved, fo4::FormKey::parse("000800:Saved.esp"));
    ASSERT_NE(record, nullptr);
    std::string layout;
    for (const auto& subrecord : record->subrecords) layout += subrecord.signature.to_string() + ' ';
    EXPECT_EQ(layout, k_quest_head + k_quest_stage0 + "INDX QSDT QOBJ FNAM NNAM QSTA CTDA ANAM " + k_quest_aliases + " ");
  }
  EXPECT_EQ(radicle_plugin_list_remove(plugin, key, "QUST\\Stages[1]\\LogEntries", 0), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_plugin_list_size(plugin, key, "QUST\\Stages[1]\\LogEntries", &size), RADICLE_STATUS_OK);
  EXPECT_EQ(size, 0u);
  EXPECT_EQ(radicle_plugin_list_insert(plugin, key, "QUST\\Stages[2]\\LogEntries", 0, nullptr), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_subrecord_group_member_set(plugin, key, "QUST\\Stages[2]\\LogEntries", 0, "CNAM", 0), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_list_insert(plugin, key, "QUST\\Stages[x]\\LogEntries", 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_subrecord_group_member_set(plugin, key, "QUST\\Stages[0]\\Aliases", 0, "CNAM", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_plugin_destroy(plugin);
  std::error_code error;
  std::filesystem::remove_all(dir, error);
}
TEST(QuestStructure, ReadEnvReturnsTheWinningOverride) {
  const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto dir = std::filesystem::temp_directory_path() / ("quest_read_env_" + std::to_string(id));
  std::filesystem::create_directories(dir);
  fo4::write_plugin_file(quest_structure_plugin(), dir / "Quests.esp");
  {
    const auto bytes = override_plugin_bytes();
    std::ofstream stream(dir / "Over.esp", std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  const auto master = (dir / "Quests.esp").string();
  const auto over = (dir / "Over.esp").string();
  const char* paths[] = {master.c_str(), over.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 2, &env), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_quest_structure* winner = nullptr;
  ASSERT_EQ(radicle_quest_structure_read_env(env, quest_form_key(), &winner), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_quest_structure_view view{};
  ASSERT_EQ(radicle_quest_structure_get_view(winner, &view), RADICLE_STATUS_OK);
  EXPECT_STREQ(view.source_plugin, "Over.esp");
  ASSERT_EQ(view.stage_count, 2u);
  EXPECT_EQ(view.stages[0].index, 99u);
  EXPECT_EQ(view.stages[1].index, 98u);
  EXPECT_EQ(view.objective_count, 0u);
  radicle_quest_start_stage start{};
  ASSERT_EQ(radicle_quest_structure_start_stage(winner, &start), RADICLE_STATUS_OK);
  EXPECT_EQ(start.resolved, 1u);
  EXPECT_EQ(start.stage, 99u);
  radicle_quest_structure_destroy(winner);
  radicle_quest_structure* missing = reinterpret_cast<radicle_quest_structure*>(1);
  EXPECT_EQ(radicle_quest_structure_read_env(env, radicle_form_key{"Quests.esp", 0x8ffu}, &missing), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(missing, nullptr);
  radicle_quest_structure* wrong_type = reinterpret_cast<radicle_quest_structure*>(1);
  EXPECT_EQ(radicle_quest_structure_read_env(env, radicle_form_key{"Over.esp", 0x801u}, &wrong_type), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(wrong_type, nullptr);
  EXPECT_EQ(radicle_quest_structure_read_env(nullptr, quest_form_key(), &wrong_type), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(env);
  std::error_code error;
  std::filesystem::remove_all(dir, error);
}
TEST(QuestStructure, StartStageResolvesOnlyForExactlyOneMarkedStage) {
  EditablePlugin plugin(quest_structure_plugin());
  radicle_quest_start_stage start{};
  const auto read = [&] {
    radicle_quest_structure* value = nullptr;
    EXPECT_EQ(radicle_quest_structure_read(plugin.get(), "000800:Quests.esp", &value), RADICLE_STATUS_OK);
    EXPECT_EQ(radicle_quest_structure_start_stage(value, &start), RADICLE_STATUS_OK);
    radicle_quest_structure_destroy(value);
  };
  read();
  EXPECT_EQ(start.stages_supported, 1u);
  EXPECT_EQ(start.resolved, 1u);
  EXPECT_EQ(start.stage, 10u);
  EXPECT_EQ(start.marked_count, 1u);
  ASSERT_EQ(radicle_plugin_set_quest_stage_flags(plugin.get(), quest_form_key(), 20, 0x02), RADICLE_STATUS_OK) << radicle_last_error();
  read();
  EXPECT_EQ(start.resolved, 0u);
  EXPECT_EQ(start.stage, 0u);
  EXPECT_EQ(start.marked_count, 2u);
  ASSERT_EQ(radicle_plugin_set_quest_stage_flags(plugin.get(), quest_form_key(), 20, 0x00), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_quest_stage_flags(plugin.get(), quest_form_key(), 10, 0x04), RADICLE_STATUS_OK);
  read();
  EXPECT_EQ(start.resolved, 0u);
  EXPECT_EQ(start.marked_count, 0u);
  EXPECT_EQ(radicle_quest_structure_start_stage(nullptr, &start), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(start.marked_count, 0u);
}
TEST(QuestStructure, StageWritesTouchOnlyTheStageArray) {
  EditablePlugin plugin(quest_structure_plugin());
  const auto key = quest_form_key();
  size_t conditions_before = 0;
  {
    ReadBack read(plugin);
    conditions_before = read.view.condition_list_count;
  }
  ASSERT_EQ(radicle_plugin_add_quest_stage(plugin.get(), key, 30, 0x0a), RADICLE_STATUS_OK) << radicle_last_error();
  {
    ReadBack read(plugin);
    ASSERT_EQ(read.view.stage_count, 3u);
    EXPECT_EQ(read.view.stages[2].index, 30u);
    EXPECT_EQ(read.view.stages[2].flags, 0x0au);
    EXPECT_EQ(read.view.stages[2].log_count, 0u);
    EXPECT_EQ(read.view.stages[0].log_count, 1u);
    EXPECT_EQ(read.view.objective_count, 1u);
    EXPECT_EQ(read.view.alias_count, 4u);
  }
  EXPECT_EQ(radicle_plugin_add_quest_stage(plugin.get(), key, 30, 0), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_set_quest_stage_flags(plugin.get(), key, 10, 0x08), RADICLE_STATUS_OK) << radicle_last_error();
  {
    ReadBack read(plugin);
    EXPECT_EQ(read.view.stages[0].flags, 0x08u);
    EXPECT_EQ(read.view.stages[0].opaque_byte, 7u);
    EXPECT_EQ(read.view.stages[0].is_startup_stage, 0u);
    EXPECT_EQ(read.view.stages[0].log_count, 1u);
    EXPECT_EQ(read.view.logs[0].flags, 1u);
    EXPECT_EQ(read.view.condition_list_count, conditions_before);
  }
  EXPECT_EQ(radicle_plugin_set_quest_stage_flags(plugin.get(), key, 77, 0), RADICLE_STATUS_NOT_FOUND);
  ASSERT_EQ(radicle_plugin_remove_quest_stage(plugin.get(), key, 20), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(radicle_plugin_remove_quest_stage(plugin.get(), key, 20), RADICLE_STATUS_NOT_FOUND);
  {
    ReadBack read(plugin);
    ASSERT_EQ(read.view.stage_count, 2u);
    EXPECT_EQ(read.view.stages[0].index, 10u);
    EXPECT_EQ(read.view.stages[1].index, 30u);
    EXPECT_EQ(read.view.objective_count, 1u);
    EXPECT_EQ(read.view.alias_count, 4u);
  }
  EXPECT_EQ(radicle_plugin_add_quest_stage(plugin.get(), radicle_form_key{"Quests.esp", 0x8ffu}, 1, 0), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_add_quest_stage(nullptr, key, 1, 0), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST(QuestStructure, StageReorderPreservesLogsAndMapsErrors) {
  EditablePlugin plugin(quest_structure_plugin());
  const auto key = quest_form_key();
  ASSERT_EQ(radicle_plugin_reorder_quest_stage(plugin.get(), key, 20, 0), RADICLE_STATUS_OK) << radicle_last_error();
  {
    ReadBack read(plugin);
    ASSERT_EQ(read.view.stage_count, 2u);
    EXPECT_EQ(read.view.stages[0].index, 20u);
    EXPECT_EQ(read.view.stages[1].index, 10u);
    ASSERT_EQ(read.view.stages[1].log_count, 1u);
    EXPECT_EQ(read.view.logs[0].flags, 1u);
    ASSERT_EQ(read.view.logs[0].text.size, 3u);
    EXPECT_EQ(std::string(reinterpret_cast<const char*>(read.view.logs[0].text.bytes), 3), "Log");
  }
  EXPECT_EQ(radicle_plugin_reorder_quest_stage(plugin.get(), key, 99, 0), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_reorder_quest_stage(plugin.get(), key, 20, 2), RADICLE_STATUS_INVALID_ARGUMENT);
  ReadBack read(plugin);
  EXPECT_EQ(read.view.stages[0].index, 20u);
  EXPECT_EQ(read.view.stages[1].index, 10u);
  EXPECT_EQ(read.view.stages[1].log_count, 1u);
}
TEST(QuestStructure, TheFirstAliasKeepsAStageAddedAfterASoundEntry) {
  EditablePlugin plugin(quest_structure_plugin());
  radicle_form_key created{};
  ASSERT_EQ(radicle_plugin_create_record(plugin.get(), "QUST", "FilteredQuest", &created), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_form_key key{"Quests.esp", created.local_id};
  const std::uint8_t sound[] = {'x', 0};
  ASSERT_EQ(radicle_plugin_set_subrecord_bytes(plugin.get(), key, "SNAM", 0, sound, sizeof(sound)), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(radicle_plugin_add_quest_stage(plugin.get(), key, 10, 0), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_quest_alias_input alias{};
  alias.kind = RADICLE_QUEST_ALIAS_REFERENCE;
  alias.name = "Courier";
  ASSERT_EQ(radicle_plugin_add_quest_alias(plugin.get(), key, &alias), RADICLE_STATUS_OK) << radicle_last_error();
  const auto saved = plugin.readback();
  char text[32];
  std::snprintf(text, sizeof(text), "%06X:Quests.esp", key.local_id);
  const auto* record = fo4::find_record(saved, fo4::FormKey::parse(text));
  ASSERT_NE(record, nullptr);
  const auto at = [record](const char* signature) {
    return std::find_if(record->subrecords.begin(), record->subrecords.end(), [signature](const auto& member) {
      return member.signature == fo4::Signature::from_string(signature);
    });
  };
  EXPECT_LT(at("INDX") - record->subrecords.begin(), at("ANAM") - record->subrecords.begin());
}
}  // namespace sec_test_quest_structure_p2

namespace sec_test_quest_alias_formlink_remap {
namespace {
fo4::Subrecord raw_u32_subrecord(std::string_view signature, std::uint32_t value) {
  fo4::Subrecord subrecord;
  subrecord.signature = fo4::Signature::from_string(signature);
  subrecord.data.resize(4);
  std::memcpy(subrecord.data.data(), &value, sizeof(value));
  return subrecord;
}
std::uint32_t raw_u32(const fo4::Subrecord& subrecord) {
  EXPECT_EQ(subrecord.data.size(), 4u);
  if (subrecord.data.size() != 4) return 0;
  std::uint32_t value = 0;
  std::memcpy(&value, subrecord.data.data(), sizeof(value));
  return value;
}
fo4::PluginKey owner(std::string_view form_key) { return fo4::FormKey::parse(form_key).owner(); }
fo4::PluginFormIdContext context(bool swapped) {
  const auto master_a = owner("000001:MasterA.esm");
  const auto master_b = owner("000001:MasterB.esm");
  std::vector<fo4::MasterDescriptor> masters;
  if (swapped) {
    masters.push_back({master_b, fo4::PluginKind::full});
    masters.push_back({master_a, fo4::PluginKind::full});
  } else {
    masters.push_back({master_a, fo4::PluginKind::full});
    masters.push_back({master_b, fo4::PluginKind::full});
  }
  return {.current_plugin = owner("000001:Patch.esp"), .current_kind = fo4::PluginKind::full, .masters = std::move(masters)};
}
}
TEST(QuestAliasFormLinkRemap, RemapsRealLinksButLeavesQuestScalarsAndStringsUntouched) {
  fo4::Record record;
  record.header.signature = fo4::Signature::from_string("QUST");
  auto alfr = raw_u32_subrecord("ALFR", 0x01000923u);
  auto alco = raw_u32_subrecord("ALCO", 0x01000A34u);
  auto aleq = raw_u32_subrecord("ALEQ", 0x01000C56u);
  record.subrecords.push_back(std::move(alfr));
  record.subrecords.push_back(std::move(alco));
  record.subrecords.push_back(std::move(aleq));
  auto anam = raw_u32_subrecord("ANAM", 0x01000123u);
  auto fnam = raw_u32_subrecord("FNAM", 0x01000123u);
  auto nam2 = raw_u32_subrecord("NAM2", 0x01000123u);
  auto cnam = raw_u32_subrecord("CNAM", 0x01000123u);
  auto nnam = raw_u32_subrecord("NNAM", 0x01000123u);
  auto snam = raw_u32_subrecord("SNAM", 0x01000123u);
  record.subrecords.push_back(std::move(anam));
  record.subrecords.push_back(std::move(fnam));
  record.subrecords.push_back(std::move(nam2));
  record.subrecords.push_back(std::move(cnam));
  record.subrecords.push_back(std::move(nnam));
  record.subrecords.push_back(std::move(snam));
  fo4::remap_record_form_links(record, context(false), context(true));
  ASSERT_EQ(record.subrecords.size(), 9u);
  EXPECT_EQ(raw_u32(record.subrecords[0]), 0x00000923u);  // ALFR
  EXPECT_EQ(raw_u32(record.subrecords[1]), 0x00000A34u);  // ALCO
  EXPECT_EQ(raw_u32(record.subrecords[2]), 0x00000C56u);  // ALEQ
  for (std::size_t index = 3; index < record.subrecords.size(); ++index) {
    EXPECT_EQ(raw_u32(record.subrecords[index]), 0x01000123u) << record.subrecords[index].signature.to_string();
  }
}
fo4::Subrecord packed_alla(std::uint32_t keyword_a, std::int32_t alias_a, std::uint32_t keyword_b, std::int32_t alias_b) {
  fo4::Subrecord subrecord;
  subrecord.signature = fo4::Signature::from_string("ALLA");
  subrecord.data.resize(16);
  std::memcpy(subrecord.data.data(), &keyword_a, 4);
  std::memcpy(subrecord.data.data() + 4, &alias_a, 4);
  std::memcpy(subrecord.data.data() + 8, &keyword_b, 4);
  std::memcpy(subrecord.data.data() + 12, &alias_b, 4);
  return subrecord;
}
TEST(QuestAliasFormLinkRemap, PackedAllaRemapsKeywordsAndLeavesAliasInts) {
  fo4::Record record;
  record.header.signature = fo4::Signature::from_string("QUST");
  record.subrecords.push_back(packed_alla(0x01000801u, 0x7F7F7F7F, 0x01000802u, 0x01020304));
  fo4::remap_record_form_links(record, context(false), context(true));
  ASSERT_EQ(record.subrecords.size(), 1u);
  ASSERT_EQ(record.subrecords[0].data.size(), 16u);
  std::uint32_t keyword_a = 0;
  std::memcpy(&keyword_a, record.subrecords[0].data.data(), 4);
  EXPECT_EQ(keyword_a, 0x00000801u);
  std::int32_t alias_a = 0;
  std::memcpy(&alias_a, record.subrecords[0].data.data() + 4, 4);
  EXPECT_EQ(alias_a, 0x7F7F7F7F);
  std::uint32_t keyword_b = 0;
  std::memcpy(&keyword_b, record.subrecords[0].data.data() + 8, 4);
  EXPECT_EQ(keyword_b, 0x00000802u);
  std::int32_t alias_b = 0;
  std::memcpy(&alias_b, record.subrecords[0].data.data() + 12, 4);
  EXPECT_EQ(alias_b, 0x01020304);
  const auto remapped = context(true);
  EXPECT_EQ(fo4::resolve_plugin_form_id(fo4::RawFormId{0x00000801u}, remapped), fo4::FormKey::parse("000801:MasterB.esm"));
  EXPECT_EQ(fo4::resolve_plugin_form_id(fo4::RawFormId{0x00000802u}, remapped), fo4::FormKey::parse("000802:MasterB.esm"));
}
TEST(QuestAliasFormLinkRemap, MalformedAllaFailsClosed) {
  fo4::Record record;
  record.header.signature = fo4::Signature::from_string("QUST");
  auto alla = raw_u32_subrecord("ALLA", 0x01000001u);
  record.subrecords.push_back(std::move(alla));
  EXPECT_THROW(fo4::remap_record_form_links(record, context(false), context(true)), fo4::FormIdError);
}
}  // namespace sec_test_quest_alias_formlink_remap
