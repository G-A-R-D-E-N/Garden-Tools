#include "quest_structure_fixture.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/quest/structure.hpp"

#include <gtest/gtest.h>

#include <cstddef>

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
  for (std::size_t i = 0; i < indexed.aliases.aliases.size(); ++i) {
    EXPECT_EQ(indexed.aliases.aliases[i].name, searched.aliases.aliases[i].name);
  }
  EXPECT_EQ(indexed.condition_lists.size(), searched.condition_lists.size());
  EXPECT_EQ(indexed.unsupported.size(), searched.unsupported.size());
}
