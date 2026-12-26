#include "esm_test_helpers.hpp"
#include "fo4/forms/quest.hpp"
#include "fo4/plugin/writer.hpp"
#include "test_quest_structure_fixture.hpp"
#include <nlohmann/json.hpp>

namespace sec_test_quest_structure_p1 {
using namespace test_quest_structure_shared;
TEST(QuestStructure, StoredValuesAndScopedConditionsSurvivePluginRelease) {
  auto plugin = quest_structure_plugin();
  const auto native = fo4::quest::read_quest_structure(plugin, structure_quest_key());
  ASSERT_TRUE(native.stages_supported);
  ASSERT_TRUE(native.objectives_supported);
  ASSERT_TRUE(native.aliases_supported);
  ASSERT_TRUE(native.unsupported.empty());
  const Snapshot snapshot(plugin);
  const auto view = snapshot.view();
  EXPECT_STREQ(view.source_plugin, "Quests.esp");
  ASSERT_EQ(view.stage_count, 2u);
  EXPECT_EQ(view.stages[0].index, 10u);
  EXPECT_EQ(view.stages[0].flags, 2u);
  EXPECT_EQ(view.stages[0].opaque_byte, 7u);
  EXPECT_EQ(view.stages[0].is_startup_stage, 1u);
  EXPECT_EQ(view.stages[1].is_startup_stage, 0u);
  EXPECT_EQ(view.stages[0].log_count, 1u);
  EXPECT_EQ(view.stages[1].log_count, 0u);
  ASSERT_EQ(view.log_count, 1u);
  EXPECT_EQ(view.logs[0].flags, 1u);
  EXPECT_EQ(view.logs[0].text.kind, RADICLE_NAME_INLINE);
  EXPECT_EQ(view.logs[0].text.size, 3u);
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(view.logs[0].text.bytes), 3), "Log");
  EXPECT_NE(view.logs[0].note, nullptr);
  EXPECT_EQ(view.logs[0].note_size, 0u);
  ASSERT_EQ(view.objective_count, 1u);
  EXPECT_EQ(view.objectives[0].index, 30u);
  EXPECT_EQ(view.objectives[0].flags, 2u);
  EXPECT_NE(view.objectives[0].text.bytes, nullptr);
  EXPECT_EQ(view.objectives[0].text.size, 0u);
  ASSERT_EQ(view.target_count, 1u);
  EXPECT_EQ(view.targets[0].alias, -1);
  EXPECT_EQ(view.targets[0].flags, 6u);
  EXPECT_STREQ(view.targets[0].keyword.plugin, "Quests.esp");
  EXPECT_EQ(view.targets[0].keyword.local_id, 0x800u);
  ASSERT_EQ(view.alias_count, 4u);
  EXPECT_EQ(view.aliases[0].kind, RADICLE_QUEST_ALIAS_REFERENCE);
  EXPECT_EQ(view.aliases[0].id, 1u);
  EXPECT_EQ(view.aliases[0].flags, 7u);
  EXPECT_EQ(view.aliases[0].force_into_alias, -3);
  EXPECT_EQ(view.aliases[0].fill_type, RADICLE_QUEST_FILL_SPECIFIC_REFERENCE);
  EXPECT_EQ(view.aliases[0].fill_supported, 1u);
  EXPECT_EQ(view.aliases[0].target.local_id, 0x800u);
  EXPECT_EQ(view.aliases[1].kind, RADICLE_QUEST_ALIAS_LOCATION);
  EXPECT_EQ(view.aliases[1].fill_type, RADICLE_QUEST_FILL_REFERENCE_ALIAS_LOCATION);
  EXPECT_EQ(view.aliases[1].fill_alias, 1);
  EXPECT_EQ(view.aliases[1].closest_to_alias, -2);
  EXPECT_EQ(view.aliases[1].secondary_target.local_id, 0x800u);
  EXPECT_EQ(view.aliases[2].kind, RADICLE_QUEST_ALIAS_COLLECTION);
  EXPECT_EQ(view.aliases[3].kind, RADICLE_QUEST_ALIAS_COLLECTION);
  ASSERT_EQ(view.collection_entry_count, 2u);
  EXPECT_EQ(view.aliases[2].first_collection_entry, 0u);
  EXPECT_EQ(view.aliases[2].collection_entry_count, 1u);
  EXPECT_EQ(view.aliases[3].first_collection_entry, 1u);
  EXPECT_EQ(view.aliases[3].collection_entry_count, 1u);
  EXPECT_EQ(view.collection_entries[0].id, 3u);
  EXPECT_EQ(view.collection_entries[0].max_initial_fill_count, 2u);
  EXPECT_EQ(view.collection_entries[1].id, 4u);
  EXPECT_EQ(view.collection_entries[1].max_initial_fill_count, 1u);
  ASSERT_EQ(view.condition_list_count, 8u);
  ASSERT_EQ(view.condition_count, 6u);
  const std::uint16_t functions[] = {70, 277, 72, 73, 74, 75};
  for (std::size_t i = 0; i < 6; ++i) {
    EXPECT_EQ(view.conditions[i].function, functions[i]);
    EXPECT_EQ(view.conditions[i].comparison_raw, 0x3f800000u);
    EXPECT_EQ(view.conditions[i].param1, -3);
    EXPECT_EQ(view.conditions[i].param2, 5);
    EXPECT_EQ(view.conditions[i].reference, 0x800u);
  }
  EXPECT_EQ(view.condition_lists[0].scope, RADICLE_QUEST_SCOPE_DIALOGUE);
  EXPECT_EQ(view.condition_lists[1].scope, RADICLE_QUEST_SCOPE_STORY_MANAGER);
  EXPECT_EQ(view.condition_lists[2].scope, RADICLE_QUEST_SCOPE_LOG_ENTRY);
  EXPECT_NE(view.conditions[2].parameter1_string, nullptr);
  EXPECT_EQ(view.conditions[2].parameter1_size, 0u);
  EXPECT_EQ(view.conditions[2].parameter2_size, 12u);
  const auto again = snapshot.view();
  EXPECT_EQ(again.stages, view.stages);
  EXPECT_EQ(again.conditions, view.conditions);
  EXPECT_EQ(again.source_plugin, view.source_plugin);
  EXPECT_EQ(view.unsupported_count, 0u);
}
TEST(QuestStructure, StartupStageIsExactlyFlagBitTwo) {
  const std::pair<std::uint8_t, std::uint8_t> cases[] = {
      {0x00, 0}, {0x01, 0}, {0x02, 1}, {0x04, 0}, {0x08, 0}, {0x0D, 0}, {0x10, 0}, {0xF0, 0}, {0x0A, 1}, {0xFF, 1}};
  for (const auto& [flags, expected] : cases) {
    auto plugin = quest_structure_plugin();
    change_quest(plugin, [&](fo4::Record& record) {
      for (auto& member : record.subrecords) {
        if (member.signature == fo4::Signature::from_string("INDX")) member.data[2] = std::byte{flags};
      }
    });
    const Snapshot snapshot(plugin);
    const auto view = snapshot.view();
    ASSERT_EQ(view.stage_count, 2u);
    EXPECT_EQ(view.stages[0].flags, flags);
    EXPECT_EQ(view.stages[0].is_startup_stage, expected) << "flags " << static_cast<int>(flags);
    EXPECT_EQ(view.stages[1].flags, flags);
    EXPECT_EQ(view.stages[1].is_startup_stage, expected) << "flags " << static_cast<int>(flags);
  }
}
TEST(QuestStructure, LocalizedReferencesRemainIds) {
  const Snapshot snapshot(quest_structure_plugin(true));
  const auto view = snapshot.view();
  ASSERT_EQ(view.log_count, 1u);
  EXPECT_EQ(view.logs[0].text.kind, RADICLE_NAME_STRING_ID);
  EXPECT_EQ(view.logs[0].text.string_id, 0x1234u);
  EXPECT_EQ(view.logs[0].text.bytes, nullptr);
  ASSERT_EQ(view.objective_count, 1u);
  EXPECT_EQ(view.objectives[0].text.string_id, 0x2345u);
}
TEST(QuestStructure, OpaqueConditionPrefixesRemainSupportedAndByteExact) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [](fo4::Record& record) {
    for (auto& member : record.subrecords) {
      if (member.signature != fo4::Signature::from_string("CTDA")) continue;
      member.data[1] = std::byte{0x12};
      member.data[2] = std::byte{0x34};
      member.data[3] = std::byte{0x56};
    }
  });
  const auto before = fo4::write_plugin(plugin);
  const auto native = fo4::quest::read_quest_structure(plugin, structure_quest_key());
  ASSERT_TRUE(native.unsupported.empty());
  std::size_t count = 0;
  for (const auto& list : native.condition_lists) {
    ASSERT_TRUE(list.supported);
    count += list.conditions.size();
    for (const auto& condition : list.conditions) {
      const auto payload = fo4::serialize_ctda_condition(condition);
      ASSERT_EQ(payload.size(), 32u);
      EXPECT_EQ(payload[1], std::byte{0x12});
      EXPECT_EQ(payload[2], std::byte{0x34});
      EXPECT_EQ(payload[3], std::byte{0x56});
    }
  }
  ASSERT_EQ(count, 6u);
  const Snapshot snapshot(plugin);
  const auto view = snapshot.view();
  ASSERT_EQ(view.unsupported_count, 0u);
  ASSERT_EQ(view.condition_count, 6u);
  const std::uint16_t functions[] = {70, 277, 72, 73, 74, 75};
  for (std::size_t i = 0; i < 6; ++i) {
    EXPECT_EQ(view.conditions[i].function, functions[i]);
    EXPECT_EQ(view.conditions[i].comparison_raw, 0x3f800000u);
    EXPECT_EQ(view.conditions[i].param1, -3);
    EXPECT_EQ(view.conditions[i].param2, 5);
    EXPECT_EQ(view.conditions[i].reference, 0x800u);
  }
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(QuestStructure, FailedConditionRunPublishesNoPartialValues) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [](fo4::Record& record) {
    const auto at = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& member) {
      return member.signature == fo4::Signature::from_string("NAM2");
    });
    record.subrecords.insert(at, quest_member("CTDA", {std::byte{0}}));
  });
  const auto native = fo4::quest::read_quest_structure(plugin, structure_quest_key());
  ASSERT_EQ(native.condition_lists.size(), 8u);
  EXPECT_FALSE(native.condition_lists[2].supported);
  EXPECT_TRUE(native.condition_lists[2].conditions.empty());
  EXPECT_TRUE(native.condition_lists[3].supported);
  EXPECT_FALSE(native.unsupported.empty());
}
TEST(QuestStructure, MissingDuplicateAndNonemptyBoundariesAreUnsupported) {
  for (const int mode : {0, 1, 2}) {
    auto plugin = quest_structure_plugin();
    change_quest(plugin, [&](fo4::Record& record) {
      const auto at = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& member) {
        return member.signature == fo4::Signature::from_string("NEXT");
      });
      if (mode == 0) record.subrecords.erase(at);
      if (mode == 1) record.subrecords.insert(at, quest_member("NEXT"));
      if (mode == 2) at->data.push_back(std::byte{0});
    });
    const auto native = fo4::quest::read_quest_structure(plugin, structure_quest_key());
    EXPECT_FALSE(native.condition_lists[0].supported);
    EXPECT_FALSE(native.condition_lists[1].supported);
    EXPECT_TRUE(native.condition_lists[0].conditions.empty());
    EXPECT_TRUE(native.condition_lists[1].conditions.empty());
  }
}
TEST(QuestStructure, MultipleRunsAndOrphanStringsAreUnsupported) {
  for (const bool orphan : {false, true}) {
    auto plugin = quest_structure_plugin();
    change_quest(plugin, [&](fo4::Record& record) {
      record.subrecords.insert(record.subrecords.begin() + 1, orphan ? quest_string("CIS1", "orphan") : quest_condition(71));
      if (!orphan) record.subrecords.insert(record.subrecords.begin() + 2, quest_member("ZZZZ"));
    });
    const auto native = fo4::quest::read_quest_structure(plugin, structure_quest_key());
    EXPECT_FALSE(native.condition_lists[0].supported);
    EXPECT_TRUE(native.condition_lists[0].conditions.empty());
    EXPECT_TRUE(native.condition_lists[1].supported);
  }
}
TEST(QuestStructure, OneFailedFamilyDoesNotHideOthers) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [](fo4::Record& record) {
    for (auto& member : record.subrecords) {
      if (member.signature == fo4::Signature::from_string("INDX")) {
        member.data.pop_back();
        break;
      }
    }
  });
  const auto native = fo4::quest::read_quest_structure(plugin, structure_quest_key());
  EXPECT_FALSE(native.stages_supported);
  EXPECT_TRUE(native.stages.stages.empty());
  EXPECT_TRUE(native.objectives_supported);
  EXPECT_TRUE(native.aliases_supported);
  ASSERT_FALSE(native.unsupported.empty());
  EXPECT_EQ(native.unsupported[0].scope, QuestScope::stages);
}
TEST(QuestStructure, AliasConditionsAfterExtrasAreUnsupported) {
  for (const bool location : {false, true}) {
    auto plugin = quest_structure_plugin();
    change_quest(plugin, [&](fo4::Record& record) {
      const auto at = std::find_if(record.subrecords.begin(), record.subrecords.end(), [&](const auto& member) {
        return member.signature == fo4::Signature::from_string(location ? "ALCC" : "ALFR");
      });
      ASSERT_NE(at, record.subrecords.end());
      if (location) {
        std::iter_swap(at, at - 1);
      } else { record.subrecords.insert(at + 1, quest_u32("ALSP", 0x800)); }
    });
    const auto native = fo4::quest::read_quest_structure(plugin, structure_quest_key());
    ASSERT_TRUE(native.aliases_supported);
    const auto index = location ? 5u : 4u;
    ASSERT_LT(index, native.condition_lists.size());
    EXPECT_FALSE(native.condition_lists[index].supported);
    EXPECT_TRUE(native.condition_lists[index].conditions.empty());
    EXPECT_FALSE(native.unsupported.empty());
  }
}
TEST(QuestStructure, AliasConditionsBeforeFillAreUnsupported) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [](fo4::Record& record) {
    const auto at = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& member) {
      return member.signature == fo4::Signature::from_string("ALFR");
    });
    ASSERT_NE(at, record.subrecords.end());
    std::iter_swap(at, at + 1);
  });
  const auto native = fo4::quest::read_quest_structure(plugin, structure_quest_key());
  ASSERT_TRUE(native.aliases_supported);
  ASSERT_LT(4u, native.condition_lists.size());
  EXPECT_FALSE(native.condition_lists[4].supported);
  EXPECT_TRUE(native.condition_lists[4].conditions.empty());
  EXPECT_FALSE(native.unsupported.empty());
}
TEST(QuestStructure, LevelIsOnlyProjectedForCreateReference) {
  using namespace fo4::forms;
  auto plugin = quest_structure_plugin();
  QuestAliasCreation creation;
  creation.kind = QuestAliasKind::location;
  creation.id = 6;
  creation.name = "fill";
  creation.flags = 4;
  creation.fill = QuestSpecificLocationFill{structure_quest_key()};
  auto alias = encode_quest_alias(plugin, creation);
  alias.subrecords.push_back(quest_u32("ALCL", 3));
  change_quest(plugin, [&](fo4::Record& record) {
    record.subrecords = {quest_string("EDID", "FillQuest"), quest_member("NEXT"), quest_u32("ANAM", 7)};
    record.subrecords.insert(record.subrecords.end(), alias.subrecords.begin(), alias.subrecords.end());
  });
  const Snapshot snapshot(plugin);
  const auto view = snapshot.view();
  ASSERT_EQ(view.alias_count, 1u);
  EXPECT_EQ(view.aliases[0].has_level, 0u);
  EXPECT_EQ(view.aliases[0].level, 0u);
}
TEST(QuestStructure, AliasPackagesKeepStoredOrderInEachAliasRange) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [&](fo4::Record& record) {
    record.subrecords = {
        quest_string("EDID", "PackageQuest"), quest_member("NEXT"), quest_u32("ANAM", 4),
        quest_u32("ALST", 1), quest_string("ALID", "one"), quest_u32("FNAM", 0), quest_u32("ALFR", 0x800), quest_u32("ALPC", 0x803), quest_member("ALED"),
        quest_u32("ALST", 2), quest_string("ALID", "two"), quest_u32("FNAM", 0), quest_u32("ALFR", 0x800),
        quest_u32("ALPC", 0x802), quest_u32("ALPC", 0x801), quest_member("ALED"),
        quest_u32("ALST", 3), quest_string("ALID", "skip"), quest_u32("FNAM", 0), quest_u32("ALFR", 0x800),
        quest_u32("ALPC", 0), quest_u32("ALPC", 0x07000805), quest_u32("ALPC", 0x804), quest_member("ALED"),
        quest_u32("ALST", 4), quest_string("ALID", "four"), quest_u32("FNAM", 0), quest_u32("ALFR", 0x800), quest_u32("ALPC", 0x805), quest_member("ALED")};
  });
  const Snapshot snapshot(plugin);
  const auto view = snapshot.view();
  ASSERT_EQ(view.alias_count, 4u);
  ASSERT_EQ(view.package_count, 5u);
  EXPECT_EQ(view.aliases[0].first_package, 0u);
  EXPECT_EQ(view.aliases[0].package_count, 1u);
  EXPECT_EQ(view.aliases[1].first_package, 1u);
  EXPECT_EQ(view.aliases[1].package_count, 2u);
  EXPECT_EQ(view.aliases[2].first_package, 3u);
  EXPECT_EQ(view.aliases[2].package_count, 1u);
  EXPECT_EQ(view.aliases[2].fill_supported, 0u);
  EXPECT_EQ(view.aliases[3].first_package, 4u);
  EXPECT_EQ(view.aliases[3].package_count, 1u);
  EXPECT_EQ(view.aliases[3].fill_supported, 1u);
  EXPECT_EQ(view.unsupported_count, 1u);
  EXPECT_STREQ(view.packages[0].plugin, "Quests.esp");
  EXPECT_EQ(view.packages[0].local_id, 0x803u);
  EXPECT_EQ(view.packages[1].local_id, 0x802u);
  EXPECT_EQ(view.packages[2].local_id, 0x801u);
  EXPECT_EQ(view.packages[3].local_id, 0x804u);
  EXPECT_EQ(view.packages[4].local_id, 0x805u);
}
TEST(QuestStructure, AliasDisplayNameProjectsThroughStructureView) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [&](fo4::Record& record) {
    record.subrecords = {
        quest_string("EDID", "DisplayNameQuest"), quest_member("NEXT"), quest_u32("ANAM", 2),
        quest_u32("ALST", 1), quest_string("ALID", "named"), quest_u32("FNAM", 0), quest_u32("ALFR", 0x800), quest_u32("ALDN", 0x807), quest_member("ALED"),
        quest_u32("ALST", 2), quest_string("ALID", "plain"), quest_u32("FNAM", 0), quest_u32("ALFR", 0x800), quest_member("ALED")};
  });
  const Snapshot snapshot(plugin);
  const auto view = snapshot.view();
  ASSERT_EQ(view.alias_count, 2u);
  ASSERT_NE(view.aliases[0].display_name.plugin, nullptr);
  EXPECT_STREQ(view.aliases[0].display_name.plugin, "Quests.esp");
  EXPECT_EQ(view.aliases[0].display_name.local_id, 0x807u);
  EXPECT_EQ(view.aliases[1].display_name.plugin, nullptr);
  EXPECT_EQ(view.aliases[1].display_name.local_id, 0u);
}
TEST(QuestStructure, AliasPackagesSkipNullSilentlyAndDanglingWithFillUnsupported) {
  for (const bool dangling : {false, true}) {
    SCOPED_TRACE(dangling);
    auto plugin = quest_structure_plugin();
    change_quest(plugin, [&](fo4::Record& record) {
      record.subrecords = {
          quest_string("EDID", "PackageQuest"), quest_member("NEXT"), quest_u32("ANAM", 2),
          quest_u32("ALST", 1), quest_string("ALID", "one"), quest_u32("FNAM", 0), quest_u32("ALFR", 0x800),
          quest_u32("ALPC", 0x803), quest_u32("ALPC", 0), quest_u32("ALPC", dangling ? 0x07000801 : 0x801), quest_u32("ALPC", 0x802), quest_member("ALED")};
    });
    const Snapshot snapshot(plugin);
    const auto view = snapshot.view();
    ASSERT_EQ(view.alias_count, 1u);
    EXPECT_EQ(view.aliases[0].package_count, dangling ? 2u : 3u);
    ASSERT_EQ(view.package_count, dangling ? 2u : 3u);
    EXPECT_EQ(view.packages[0].local_id, 0x803u);
    EXPECT_EQ(view.packages[view.package_count - 1].local_id, 0x802u);
    EXPECT_EQ(view.aliases[0].fill_supported, dangling ? 0u : 1u);
    EXPECT_EQ(view.unsupported_count, dangling ? 1u : 0u);
  }
}
TEST(QuestStructure, UnresolvedFillIsDistinctFromNullFill) {
  for (const bool unresolved : {false, true}) {
    auto plugin = quest_structure_plugin();
    change_quest(plugin, [&](fo4::Record& record) {
      for (auto& member : record.subrecords) {
        if (member.signature == fo4::Signature::from_string("ALFR")) { member = quest_u32("ALFR", unresolved ? 0x07000800 : 0); }
      }
    });
    const Snapshot snapshot(plugin);
    const auto view = snapshot.view();
    ASSERT_EQ(view.alias_count, 4u);
    EXPECT_EQ(view.aliases[0].target.plugin, nullptr);
    EXPECT_EQ(view.aliases[0].fill_supported, unresolved ? 0u : 1u);
    EXPECT_EQ(view.unsupported_count, unresolved ? 1u : 0u);
  }
}
TEST(QuestStructure, InvalidArgumentsClearOutputs) {
  auto* handle = reinterpret_cast<radicle_quest_structure*>(1);
  EXPECT_EQ(radicle_quest_structure_read(nullptr, nullptr, &handle), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(handle, nullptr);
  radicle_quest_structure_view view{};
  view.stage_count = 9;
  EXPECT_EQ(radicle_quest_structure_get_view(nullptr, &view), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(view.stage_count, 0u);
  EXPECT_EQ(view.stages, nullptr);
  radicle_quest_structure_destroy(nullptr);
}
TEST(QuestStructure, EveryStoredFillVariantUsesItsOwnFields) {
  using namespace fo4::forms;
  const auto key = structure_quest_key();
  const std::vector<std::pair<QuestAliasKind, QuestAliasFill>> fills = {
      {QuestAliasKind::reference, std::monostate{}}, {QuestAliasKind::reference, QuestSpecificReferenceFill{key}},
      {QuestAliasKind::reference, QuestUniqueActorFill{key}}, {QuestAliasKind::reference, QuestLocationAliasReferenceFill{-7, key}},
      {QuestAliasKind::reference, QuestExternalAliasReferenceFill{key, -7}}, {QuestAliasKind::reference, QuestCreateReferenceFill{key, -7, 0x8000, 3}},
      {QuestAliasKind::reference, QuestFindMatchingReferenceFill{QuestMatchingReferenceNearAlias{-7, 1}}},
      {QuestAliasKind::reference, QuestFindMatchingReferenceFill{QuestMatchingReferenceEvent{0x12345678, 0x87654321}}},
      {QuestAliasKind::reference, QuestFindMatchingReferenceFill{QuestMatchingReferenceClosest{-7}}},
      {QuestAliasKind::location, QuestSpecificLocationFill{key}}, {QuestAliasKind::location, QuestReferenceAliasLocationFill{-7, key}},
      {QuestAliasKind::location, QuestExternalAliasLocationFill{key, -7}}, {QuestAliasKind::location, QuestFindMatchingLocationFill{0x12345678, 0x87654321}}};
  for (std::size_t i = 0; i < fills.size(); ++i) {
    SCOPED_TRACE(i);
    auto plugin = quest_structure_plugin();
    QuestAliasCreation creation;
    creation.kind = fills[i].first;
    creation.id = 6;
    creation.name = "fill";
    creation.flags = 4;
    creation.fill = fills[i].second;
    const auto alias = encode_quest_alias(plugin, creation);
    change_quest(plugin, [&](fo4::Record& record) {
      record.subrecords = {quest_string("EDID", "FillQuest"), quest_member("NEXT"), quest_u32("ANAM", 7)};
      record.subrecords.insert(record.subrecords.end(), alias.subrecords.begin(), alias.subrecords.end());
    });
    const Snapshot snapshot(plugin);
    const auto view = snapshot.view();
    ASSERT_EQ(view.alias_count, 1u);
    ASSERT_EQ(view.unsupported_count, 0u);
    const auto& row = view.aliases[0];
    EXPECT_EQ(static_cast<std::size_t>(row.fill_type), i);
    EXPECT_EQ(row.fill_supported, 1u);
    const bool target = i == 1 || i == 2 || i == 4 || i == 5 || i == 9 || i == 11;
    const bool secondary = i == 3 || i == 10;
    EXPECT_EQ(row.target.local_id, target ? 0x800u : 0u);
    EXPECT_EQ(row.target.plugin != nullptr, target);
    EXPECT_EQ(row.secondary_target.local_id, secondary ? 0x800u : 0u);
    EXPECT_EQ(row.secondary_target.plugin != nullptr, secondary);
    const bool has_alias = i == 3 || i == 4 || i == 5 || i == 6 || i == 8 || i == 10 || i == 11;
    EXPECT_EQ(row.has_fill_alias, has_alias);
    EXPECT_EQ(row.fill_alias, has_alias ? -7 : 0);
    EXPECT_EQ(row.has_level, i == 5);
    EXPECT_EQ(row.level, i == 5 ? 3u : 0u);
    EXPECT_EQ(row.create_mode, i == 5 ? 0x8000u : 0u);
    EXPECT_EQ(row.near_type, i == 6 ? 1u : 0u);
    EXPECT_EQ(row.event, i == 7 || i == 12 ? 0x12345678u : 0u);
    EXPECT_EQ(row.event_data, i == 7 || i == 12 ? 0x87654321u : 0u);
  }
}
TEST(QuestStructure, ObjectiveFlagsAfterTargetsDoNotBecomeDefaultFlags) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [](fo4::Record& record) {
    const auto objective = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& member) {
      return member.signature == fo4::Signature::from_string("QOBJ");
    });
    const auto flags = *(objective + 1);
    record.subrecords.erase(objective + 1);
    const auto target = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& member) {
      return member.signature == fo4::Signature::from_string("QSTA");
    });
    record.subrecords.insert(target + 1, flags);
  });
  const auto native = fo4::quest::read_quest_structure(plugin, structure_quest_key());
  EXPECT_FALSE(native.objectives_supported);
  EXPECT_TRUE(native.objectives.objectives.empty());
}
TEST(QuestStructure, ObjectiveWithoutFlagsReadsAsZeroFlags) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [](fo4::Record& record) {
    const auto flags = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& member) {
      return member.signature == fo4::Signature::from_string("FNAM");
    });
    record.subrecords.erase(flags);
  });
  const auto native = fo4::quest::read_quest_structure(plugin, structure_quest_key());
  EXPECT_TRUE(native.objectives_supported);
  ASSERT_EQ(native.objectives.objectives.size(), 1u);
  EXPECT_EQ(native.objectives.objectives[0].flags, 0u);
  EXPECT_EQ(native.objectives.objectives[0].targets.size(), 1u);
}
TEST(QuestStructure, DuplicateObjectiveFlagsAreUnsupported) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [](fo4::Record& record) {
    const auto flags = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& member) {
      return member.signature == fo4::Signature::from_string("FNAM");
    });
    record.subrecords.insert(flags + 1, quest_u32("FNAM", 4));
  });
  const auto native = fo4::quest::read_quest_structure(plugin, structure_quest_key());
  EXPECT_FALSE(native.objectives_supported);
  EXPECT_TRUE(native.objectives.objectives.empty());
}
TEST(QuestStructure, EightByteTargetReadsBeforeFormVersion82) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [](fo4::Record& record) {
    record.header.form_version = 81;
    for (auto& member : record.subrecords) { if (member.signature == fo4::Signature::from_string("QSTA")) member.data.resize(8); }
  });
  const auto native = fo4::quest::read_quest_structure(plugin, structure_quest_key());
  EXPECT_TRUE(native.objectives_supported);
  ASSERT_EQ(native.objectives.objectives.size(), 1u);
  ASSERT_EQ(native.objectives.objectives[0].targets.size(), 1u);
  const auto& target = native.objectives.objectives[0].targets[0];
  EXPECT_EQ(target.alias, -1);
  EXPECT_EQ(target.flags, 6u);
  EXPECT_FALSE(target.keyword.has_value());
  const Snapshot snapshot(plugin);
  const auto view = snapshot.view();
  EXPECT_EQ(view.objectives_supported, 1u);
  ASSERT_EQ(view.target_count, 1u);
  EXPECT_EQ(view.targets[0].alias, -1);
  EXPECT_EQ(view.targets[0].keyword.plugin, nullptr);
  EXPECT_EQ(view.unsupported_count, 0u);
}
TEST(QuestStructure, ObjectiveTargetWidthMustMatchFormVersion) {
  const std::pair<std::uint16_t, std::size_t> cases[] = {{81, 12}, {131, 8}, {81, 9}};
  for (const auto& test_case : cases) {
    auto plugin = quest_structure_plugin();
    change_quest(plugin, [&](fo4::Record& record) {
      record.header.form_version = test_case.first;
      for (auto& member : record.subrecords) { if (member.signature == fo4::Signature::from_string("QSTA")) member.data.resize(test_case.second); }
    });
    const auto native = fo4::quest::read_quest_structure(plugin, structure_quest_key());
    EXPECT_FALSE(native.objectives_supported) << test_case.first << "/" << test_case.second;
    EXPECT_TRUE(native.objectives.objectives.empty()) << test_case.first << "/" << test_case.second;
  }
}
TEST(QuestStructure, EightByteTargetKeepsItsWidthOnRewrite) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [](fo4::Record& record) {
    record.header.form_version = 81;
    for (auto& member : record.subrecords) { if (member.signature == fo4::Signature::from_string("QSTA")) member.data.resize(8); }
  });
  auto objectives = fo4::forms::decode_quest_objectives(plugin, structure_quest_key());
  fo4::forms::write_quest_objectives(plugin, structure_quest_key(), objectives);
  const auto* record = fo4::find_record(plugin, structure_quest_key());
  ASSERT_NE(record, nullptr);
  std::size_t targets = 0;
  for (const auto& member : record->subrecords) {
    if (member.signature != fo4::Signature::from_string("QSTA")) continue;
    ++targets;
    EXPECT_EQ(member.data.size(), 8u);
  }
  EXPECT_EQ(targets, 1u);
  objectives.objectives[0].targets[0].keyword = structure_quest_key();
  EXPECT_THROW(fo4::forms::write_quest_objectives(plugin, structure_quest_key(), objectives), fo4::forms::QuestError);
}
TEST(QuestStructure, UnresolvedTargetKeywordIsReportedForThatTargetOnly) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [](fo4::Record& record) {
    ByteWriter second;
    second.i32(-2);
    second.u32(1);
    second.u32(0x800);
    const auto target = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& member) {
      return member.signature == fo4::Signature::from_string("QSTA");
    });
    target->data[11] = std::byte{0x07};
    record.subrecords.insert(target + 1, quest_member("QSTA", second.bytes));
  });
  const auto native = fo4::quest::read_quest_structure(plugin, structure_quest_key());
  EXPECT_TRUE(native.objectives_supported);
  EXPECT_TRUE(native.aliases_supported);
  ASSERT_EQ(native.objectives.objectives.size(), 1u);
  const auto& objective = native.objectives.objectives[0];
  EXPECT_EQ(objective.index, 30u);
  EXPECT_EQ(objective.flags, 2u);
  ASSERT_EQ(objective.targets.size(), 2u);
  EXPECT_FALSE(objective.targets[0].keyword.has_value());
  EXPECT_TRUE(objective.targets[0].keyword_unresolved);
  ASSERT_TRUE(objective.targets[1].keyword.has_value());
  EXPECT_EQ(objective.targets[1].keyword->to_string(), "000800:Quests.esp");
  EXPECT_FALSE(objective.targets[1].keyword_unresolved);
  ASSERT_EQ(native.unsupported.size(), 1u);
  EXPECT_EQ(native.unsupported[0].scope, QuestScope::objective_target);
  EXPECT_EQ(native.unsupported[0].primary, 0u);
  EXPECT_EQ(native.unsupported[0].secondary, 0u);
  EXPECT_EQ(native.unsupported[0].signature.to_string(), "QSTA");
  const Snapshot snapshot(plugin);
  const auto view = snapshot.view();
  EXPECT_EQ(view.objectives_supported, 1u);
  ASSERT_EQ(view.target_count, 2u);
  EXPECT_EQ(view.targets[0].keyword.plugin, nullptr);
  EXPECT_EQ(view.targets[1].keyword.local_id, 0x800u);
  ASSERT_EQ(view.unsupported_count, 1u);
  EXPECT_EQ(view.unsupported[0].scope, RADICLE_QUEST_SCOPE_OBJECTIVE_TARGET);
  EXPECT_EQ(view.unsupported[0].primary, 0u);
  EXPECT_EQ(view.unsupported[0].secondary, 0u);
  EXPECT_STREQ(view.unsupported[0].signature, "QSTA");
}
TEST(QuestStructure, UnresolvedTargetKeywordIsNotRewritten) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [](fo4::Record& record) {
    const auto target = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& member) {
      return member.signature == fo4::Signature::from_string("QSTA");
    });
    target->data[11] = std::byte{0x07};
  });
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW(static_cast<void>(fo4::forms::reorder_quest_objective(plugin, structure_quest_key(), 30, 0)), fo4::forms::QuestError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(QuestStructure, RemovingObjectiveWithUnresolvedTargetKeywordSucceeds) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [](fo4::Record& record) {
    const auto target = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& member) {
      return member.signature == fo4::Signature::from_string("QSTA");
    });
    target->data[11] = std::byte{0x07};
  });
  EXPECT_TRUE(fo4::forms::remove_quest_objective(plugin, structure_quest_key(), 30));
  EXPECT_TRUE(fo4::forms::decode_quest_objectives(plugin, structure_quest_key()).objectives.empty());
}
// Regression: undecodable aliases escaped the scalar write as a QuestError, which the C ABI reports as an internal error.
TEST(QuestStructure, NextAliasIdWriteOnUndecodableAliasesIsAScalarRefusal) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [](fo4::Record& record) {
    std::erase_if(static_cast<std::vector<fo4::Subrecord>&>(record.subrecords),
                  [](const auto& member) { return member.signature == fo4::Signature::from_string("ALED"); });
  });
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("QUST"), "QUST\\NextAliasID");
  ASSERT_TRUE(field.has_value());
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW(static_cast<void>(fo4::set_record_scalar(plugin, structure_quest_key(), *field, "9")), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
  const nlohmann::json next{{"path", "QUST\\NextAliasID"}, {"name", "Next alias ID"}, {"value", "9"}};
  const nlohmann::json doc{{"formKey", "000800:Quests.esp"}, {"signature", "QUST"},
                           {"subrecords", nlohmann::json::array({{{"sig", "ANAM"}, {"fields", nlohmann::json::array({next})}}})}};
  const auto imported = fo4::record_apply_json(plugin, structure_quest_key(), doc.dump());
  ASSERT_EQ(imported.entries.size(), 1u);
  EXPECT_EQ(imported.entries[0].status, fo4::RecordJsonEntryStatus::refused);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(QuestStructure, NextAliasIdRowReadsAndWritesTheStoredCounter) {
  auto plugin = quest_structure_plugin();
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("QUST"), "QUST\\NextAliasID");
  ASSERT_TRUE(field.has_value());
  EXPECT_EQ(field->scalar.subrecord, fo4::Signature::from_string("ANAM"));
  EXPECT_EQ(field->scalar.storage, fo4::schema::ScalarStorage::u32);
  EXPECT_EQ(fo4::record_field_count(plugin, structure_quest_key(), *field), 1u);
  const auto expect_stored = [&](const fo4::Plugin& current, std::uint8_t expected) {
    const auto reread = fo4::read_plugin(fo4::write_plugin(current), "Quests.esp");
    const auto* record = fo4::find_record(reread, structure_quest_key());
    ASSERT_NE(record, nullptr);
    const auto& quest = *record;
    const auto bytes = std::find_if(quest.subrecords.begin(), quest.subrecords.end(), [](const auto& member) {
                                      return member.signature == fo4::Signature::from_string("ANAM");
                                    });
    ASSERT_NE(bytes, quest.subrecords.end());
    EXPECT_EQ(fo4::schema::scalar_field_bytes(bytes->data, field->scalar).size(), 4u);
    EXPECT_EQ(std::to_integer<std::uint8_t>(bytes->data[0]), expected);
    EXPECT_EQ(std::to_integer<std::uint8_t>(bytes->data[1]), 0);
    EXPECT_TRUE(fo4::quest::read_quest_structure(reread, structure_quest_key()).aliases_supported);
  };
  expect_stored(plugin, 5);
  EXPECT_EQ(fo4::set_record_scalar(plugin, structure_quest_key(), *field, "1"), fo4::ScalarMutationStatus::next_alias_id_too_low);
  EXPECT_EQ(fo4::set_record_scalar(plugin, structure_quest_key(), *field, "2"), fo4::ScalarMutationStatus::next_alias_id_too_low);
  EXPECT_EQ(fo4::set_record_scalar(plugin, structure_quest_key(), *field, "3"), fo4::ScalarMutationStatus::next_alias_id_too_low);
  EXPECT_EQ(fo4::set_record_scalar(plugin, structure_quest_key(), *field, "4"), fo4::ScalarMutationStatus::next_alias_id_too_low);
  expect_stored(plugin, 5);
  EXPECT_EQ(fo4::set_record_scalar(plugin, structure_quest_key(), *field, "5"), fo4::ScalarMutationStatus::unchanged);
  EXPECT_EQ(fo4::set_record_scalar(plugin, structure_quest_key(), *field, "9"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, structure_quest_key(), *field, "9"), fo4::ScalarMutationStatus::unchanged);
  expect_stored(plugin, 9);
  EXPECT_EQ(fo4::set_record_scalar(plugin, structure_quest_key(), *field, "5"), fo4::ScalarMutationStatus::updated);
  expect_stored(plugin, 5);
}
TEST(QuestStructure, MissingQuestReturnsNotFound) {
  auto plugin = quest_structure_plugin();
  const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto dir = std::filesystem::temp_directory_path() / ("quest_structure_missing_" + std::to_string(id));
  std::filesystem::create_directories(dir);
  const auto path = dir / "Quests.esp";
  fo4::write_plugin_file(plugin, path);
  radicle_plugin* raw = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &raw), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_quest_structure* handle = nullptr;
  EXPECT_EQ(radicle_quest_structure_read(raw, "000801:Quests.esp", &handle), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(handle, nullptr);
  radicle_plugin_destroy(raw);
  std::error_code error;
  std::filesystem::remove_all(dir, error);
}
TEST(QuestStructure, BulkReturnsWinningStages) {
  auto plugin = quest_structure_plugin();
  const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto dir = std::filesystem::temp_directory_path() / ("quest_bulk_" + std::to_string(id));
  std::filesystem::create_directories(dir);
  const auto path = dir / "Quests.esp";
  fo4::write_plugin_file(plugin, path);
  const auto text = path.string();
  const char* paths[] = {text.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_quest_bulk_row* rows = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_env_quest_bulk(env, &rows, &count), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_quest_bulk_row* quest = nullptr;
  for (size_t index = 0; index < count; ++index) { if (rows[index].key.local_id == 0x800u) quest = &rows[index]; }
  ASSERT_NE(quest, nullptr);
  EXPECT_STREQ(quest->key.plugin, "Quests.esp");
  EXPECT_EQ(quest->start_game_enabled, 0);
  radicle_quest_structure_view view{};
  ASSERT_EQ(radicle_quest_structure_get_view(quest->structure, &view), RADICLE_STATUS_OK);
  EXPECT_EQ(view.stage_count, 2u);
  EXPECT_EQ(view.objective_count, 1u);
  EXPECT_EQ(view.alias_count, 4u);
  radicle_env_quest_bulk_free(rows, count);
  radicle_env_destroy(env);
  std::error_code error;
  std::filesystem::remove_all(dir, error);
}
}  // namespace sec_test_quest_structure_p1

namespace sec_test_quest_alias_location_formlinks {
namespace {
std::vector<std::byte> plugin_with_master() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Master.esm"}, 0, 0x900, 1.0f, 0, 131);
  return out.bytes;
}
std::uint32_t raw_u32(const fo4::Subrecord& subrecord) {
  EXPECT_EQ(subrecord.data.size(), 4u);
  if (subrecord.data.size() != 4) return 0;
  std::uint32_t value = 0;
  std::memcpy(&value, subrecord.data.data(), sizeof(value));
  return value;
}
const fo4::Subrecord* member(const fo4::forms::QuestAlias& alias, std::string_view signature) {
  const auto sig = fo4::Signature::from_string(signature);
  const fo4::Subrecord* found = nullptr;
  for (const auto& subrecord : alias.subrecords) {
    if (subrecord.signature != sig) continue;
    EXPECT_EQ(found, nullptr);
    found = &subrecord;
  }
  return found;
}
fo4::forms::QuestAliasCreation base_location() {
  return {
      .kind = fo4::forms::QuestAliasKind::location, .id = 8, .name = std::string_view{"LocationEight"}, .flags = 0x40u, .force_into_alias = std::nullopt,
      .max_initial_fill_count = std::nullopt, .closest_to_alias = std::nullopt, .fill = std::monostate{}, .keywords = {}, .items = {}, .linked_aliases = {},
      .spells = {}, .factions = {}, .packages = {}, .spectator_override = {}, .observe_dead_body_override = {}, .guard_warn_override = {},
      .combat_override = {}, .display_name = {}, .forced_voice = {}, .death_item = {}, .voice_types = {}, .conditions = {}, .collection_entries = {}, };
}
}
TEST(QuestAliasLocationFormLinks, EncodesSpecificLocationOwnedByCurrentPlugin) {
  auto plugin = fo4::read_plugin(plugin_with_master(), "Patch.esp");
  auto creation = base_location();
  creation.fill = fo4::forms::QuestSpecificLocationFill{
      fo4::FormKey::parse("000500:Patch.esp")};
  const auto alias = fo4::forms::encode_quest_alias(plugin, creation);
  const auto* alfl = member(alias, "ALFL");
  ASSERT_NE(alfl, nullptr);
  EXPECT_EQ(raw_u32(*alfl), 0x01000500u);
  const auto* decoded = std::get_if<fo4::forms::QuestSpecificLocationFill>(&alias.fill);
  ASSERT_NE(decoded, nullptr);
  EXPECT_EQ(decoded->location, fo4::FormKey::parse("000500:Patch.esp"));
}
TEST(QuestAliasLocationFormLinks, EncodesReferenceAliasLocationWithMasterKeyword) {
  auto plugin = fo4::read_plugin(plugin_with_master(), "Patch.esp");
  auto creation = base_location();
  creation.fill = fo4::forms::QuestReferenceAliasLocationFill{
      .alias = -1, .keyword = fo4::FormKey::parse("000222:Master.esm"), };
  const auto alias = fo4::forms::encode_quest_alias(plugin, creation);
  const auto* alfa = member(alias, "ALFA");
  const auto* knam = member(alias, "KNAM");
  ASSERT_NE(alfa, nullptr);
  ASSERT_NE(knam, nullptr);
  EXPECT_EQ(raw_u32(*alfa), 0xFFFFFFFFu);
  EXPECT_EQ(raw_u32(*knam), 0x00000222u);
  const auto* decoded = std::get_if<fo4::forms::QuestReferenceAliasLocationFill>(&alias.fill);
  ASSERT_NE(decoded, nullptr);
  EXPECT_EQ(decoded->alias, -1);
  ASSERT_TRUE(decoded->keyword.has_value());
  EXPECT_EQ(*decoded->keyword, fo4::FormKey::parse("000222:Master.esm"));
}
TEST(QuestAliasLocationFormLinks, EncodesExternalLocationWithOptionalMembers) {
  auto plugin = fo4::read_plugin(plugin_with_master(), "Patch.esp");
  auto creation = base_location();
  creation.fill = fo4::forms::QuestExternalAliasLocationFill{
      .quest = fo4::FormKey::parse("000333:Patch.esp"), .alias = -2, };
  const auto alias = fo4::forms::encode_quest_alias(plugin, creation);
  const auto* aleq = member(alias, "ALEQ");
  const auto* alea = member(alias, "ALEA");
  ASSERT_NE(aleq, nullptr);
  ASSERT_NE(alea, nullptr);
  EXPECT_EQ(raw_u32(*aleq), 0x01000333u);
  EXPECT_EQ(raw_u32(*alea), 0xFFFFFFFEu);
  auto quest_only = base_location();
  quest_only.fill = fo4::forms::QuestExternalAliasLocationFill{
      .quest = fo4::FormKey::parse("000444:Patch.esp"), .alias = std::nullopt, };
  const auto encoded_quest_only = fo4::forms::encode_quest_alias(plugin, quest_only);
  EXPECT_NE(member(encoded_quest_only, "ALEQ"), nullptr);
  EXPECT_EQ(member(encoded_quest_only, "ALEA"), nullptr);
}
TEST(QuestAliasLocationFormLinks, RejectsEmptyExternalAndWrongAliasKind) {
  auto plugin = fo4::read_plugin(plugin_with_master(), "Patch.esp");
  auto empty_external = base_location();
  empty_external.fill = fo4::forms::QuestExternalAliasLocationFill{
      .quest = std::nullopt, .alias = std::nullopt, };
  EXPECT_THROW( static_cast<void>(fo4::forms::encode_quest_alias(plugin, empty_external)), fo4::forms::QuestError);
  fo4::forms::QuestAliasCreation reference{
      .kind = fo4::forms::QuestAliasKind::reference, .id = 1, .name = std::string_view{"Ref"}, .flags = 0u, .force_into_alias = std::nullopt,
      .max_initial_fill_count = std::nullopt, .closest_to_alias = std::nullopt, .fill = fo4::forms::QuestSpecificLocationFill{
          fo4::FormKey::parse("000500:Patch.esp")}, .keywords = {}, .items = {}, .linked_aliases = {}, .spells = {}, .factions = {}, .packages = {},
      .spectator_override = {}, .observe_dead_body_override = {}, .guard_warn_override = {}, .combat_override = {}, .display_name = {}, .forced_voice = {},
      .death_item = {}, .voice_types = {}, .conditions = {}, .collection_entries = {}, };
  EXPECT_THROW( static_cast<void>(fo4::forms::encode_quest_alias(plugin, reference)), fo4::forms::QuestError);
}
}  // namespace sec_test_quest_alias_location_formlinks
