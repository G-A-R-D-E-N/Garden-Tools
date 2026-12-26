#include "esm_test_helpers.hpp"
#include "fo4/seq/seq.hpp"
#include "test_dialogue_fixture.hpp"
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <system_error>

namespace sec_test_dialogue_priority_1 {
using namespace test_dialogue_shared;
namespace {
Rec dial_with_priority(std::uint32_t id, std::optional<float> priority) {
  Rec rec{"DIAL", id, {{"TIFC", words({1})}}};
  if (priority) rec.subs.push_back({"PNAM", floats({*priority})});
  return rec;
}
}  // namespace
TEST_F(DialogueRead, DefaultPriorityIsTheMostCommonWinningTopicPriority) {
  write({dial_with_priority(0x800, 25.0f), dial_with_priority(0x801, 60.0f), dial_with_priority(0x802, 60.0f), dial_with_priority(0x803, std::nullopt), dial_with_priority(0x804, 10.0f)});
  const auto env = load();
  EXPECT_EQ(fo4::env::most_common_dialogue_topic_priority(env), 60.0f);
  const auto file = path.string();
  const char* paths[] = {file.c_str()};
  radicle_env* abi = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &abi), RADICLE_STATUS_OK) << radicle_last_error();
  float priority = 0.0f;
  ASSERT_EQ(radicle_env_dialogue_default_priority(abi, &priority), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(priority, 60.0f);
  EXPECT_EQ(radicle_env_dialogue_default_priority(abi, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_dialogue_default_priority(nullptr, &priority), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(abi);
}
TEST_F(DialogueRead, DefaultPriorityTieGoesToTheLowestValue) {
  write({dial_with_priority(0x800, 75.0f), dial_with_priority(0x801, 25.0f), dial_with_priority(0x802, 75.0f), dial_with_priority(0x803, 25.0f)});
  const auto env = load();
  EXPECT_EQ(fo4::env::most_common_dialogue_topic_priority(env), 25.0f);
}
TEST_F(DialogueRead, DefaultPriorityIsNotFoundWhenNoTopicCarriesOne) {
  write({dial_with_priority(0x800, std::nullopt), dial_with_priority(0x801, std::nullopt)});
  const auto env = load();
  EXPECT_FALSE(fo4::env::most_common_dialogue_topic_priority(env));
  const auto file = path.string();
  const char* paths[] = {file.c_str()};
  radicle_env* abi = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &abi), RADICLE_STATUS_OK) << radicle_last_error();
  float priority = 5.0f;
  EXPECT_EQ(radicle_env_dialogue_default_priority(abi, &priority), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(priority, 0.0f);
  radicle_env_destroy(abi);
  write({{"INFO", 0x800, {}}});
  EXPECT_FALSE(fo4::env::most_common_dialogue_topic_priority(load()));
}
TEST_F(DialogueRead, DefaultPriorityIgnoresMalformedTopicsInsteadOfFailingTheQuery) {
  write({dial_with_priority(0x800, 60.0f), {"DIAL", 0x801, {{"PNAM", floats({60.0f})}, {"TIFC", words({1, 2})}}},
         {"DIAL", 0x802, {{"PNAM", floats({25.0f})}, {"PNAM", floats({25.0f})}}}, {"DIAL", 0x803, {{"PNAM", words({1, 2})}}}});
  const auto env = load();
  EXPECT_EQ(fo4::env::most_common_dialogue_topic_priority(env), 60.0f);
}
}  // namespace sec_test_dialogue_priority_1

