#include "quest_structure_fixture.hpp"

namespace {

using namespace fo4::test;

}

TEST(QuestAliasLinks, CarryKeywordsItemsSpellsFactionsAndVoiceTypes) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [&](fo4::Record& record) {
    auto item = quest_u32("CNTO", 0x811);
    const auto count = quest_u32("CNTO", 3);
    item.data.insert(item.data.end(), count.data.begin(), count.data.end());
    record.subrecords = {
        quest_string("EDID", "LinkQuest"), quest_member("NEXT"), quest_u32("ANAM", 2),
        quest_u32("ALST", 1), quest_string("ALID", "loaded"), quest_u32("FNAM", 0), quest_u32("ALFR", 0x800),
        quest_u32("KSIZ", 1), quest_u32("KWDA", 0x810), quest_u32("COCT", 1), item,
        quest_u32("ALSP", 0x812), quest_u32("ALFC", 0x813), quest_u32("VTCK", 0x814), quest_member("ALED"),
        quest_u32("ALST", 2), quest_string("ALID", "bare"), quest_u32("FNAM", 0), quest_u32("ALFR", 0x800),
        quest_member("ALED")};
  });
  const Snapshot snapshot(plugin);
  const auto view = snapshot.view();
  ASSERT_EQ(view.alias_count, 2u);
  ASSERT_EQ(view.alias_link_count, 5u);
  EXPECT_EQ(view.aliases[0].first_link, 0u);
  EXPECT_EQ(view.aliases[0].link_count, 5u);
  EXPECT_EQ(view.aliases[1].link_count, 0u);
  const radicle_quest_alias_link_kind kinds[] = {
      RADICLE_QUEST_LINK_KEYWORD, RADICLE_QUEST_LINK_ITEM, RADICLE_QUEST_LINK_SPELL,
      RADICLE_QUEST_LINK_FACTION, RADICLE_QUEST_LINK_VOICE_TYPES};
  for (std::size_t i = 0; i < 5; ++i) {
    SCOPED_TRACE(i);
    EXPECT_EQ(view.alias_links[i].kind, kinds[i]);
    EXPECT_EQ(view.alias_links[i].form.local_id, 0x810u + i);
    EXPECT_EQ(view.alias_links[i].has_extra, 0u);
  }
  EXPECT_EQ(view.alias_links[1].value, 3);
}

TEST(QuestAliasLinks, CarryItemExtrasLinkedAliasesAndOverrides) {
  auto plugin = quest_structure_plugin();
  change_quest(plugin, [&](fo4::Record& record) {
    ByteWriter item, extra, linked;
    item.u32(0x811);
    item.i32(3);
    extra.u32(0x815);
    extra.u32(0);
    extra.u32(0x3f000000);
    linked.u32(0x816);
    linked.i32(2);
    record.subrecords = {
        quest_string("EDID", "LinkQuest"), quest_member("NEXT"), quest_u32("ANAM", 1),
        quest_u32("ALST", 1), quest_string("ALID", "loaded"), quest_u32("FNAM", 0), quest_u32("ALFR", 0x800),
        quest_u32("COCT", 1), quest_member("CNTO", item.bytes), quest_member("COED", extra.bytes),
        quest_u32("SPOR", 0x817), quest_u32("OCOR", 0x818), quest_u32("GWOR", 0x819), quest_u32("ECOR", 0x81a),
        quest_member("ALLA", linked.bytes), quest_u32("ALFV", 0x81b), quest_u32("ALDI", 0x81c),
        quest_member("ALED")};
  });
  const Snapshot snapshot(plugin);
  const auto view = snapshot.view();
  ASSERT_EQ(view.alias_link_count, 8u);
  const std::pair<radicle_quest_alias_link_kind, std::uint32_t> expected[] = {
      {RADICLE_QUEST_LINK_ITEM, 0x811}, {RADICLE_QUEST_LINK_LINKED_ALIAS, 0x816},
      {RADICLE_QUEST_LINK_SPECTATOR_OVERRIDE, 0x817}, {RADICLE_QUEST_LINK_OBSERVE_DEAD_BODY_OVERRIDE, 0x818},
      {RADICLE_QUEST_LINK_GUARD_WARN_OVERRIDE, 0x819}, {RADICLE_QUEST_LINK_COMBAT_OVERRIDE, 0x81a},
      {RADICLE_QUEST_LINK_FORCED_VOICE, 0x81b}, {RADICLE_QUEST_LINK_DEATH_ITEM, 0x81c}};
  for (std::size_t i = 0; i < 8; ++i) {
    SCOPED_TRACE(i);
    EXPECT_EQ(view.alias_links[i].kind, expected[i].first);
    EXPECT_EQ(view.alias_links[i].form.local_id, expected[i].second);
    EXPECT_EQ(view.alias_links[i].has_extra, i == 0 ? 1u : 0u);
  }
  EXPECT_EQ(view.alias_links[0].value, 3);
  EXPECT_EQ(view.alias_links[0].owner.local_id, 0x815u);
  EXPECT_EQ(view.alias_links[0].item_condition, 0.5f);
  EXPECT_EQ(view.alias_links[0].has_required_rank, 0u);
  EXPECT_EQ(view.alias_links[1].value, 2);
}
