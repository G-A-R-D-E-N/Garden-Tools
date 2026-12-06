#include "fo4/forms/quest.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace {

fo4::forms::QuestAliasCreation make_alias(
    fo4::forms::QuestAliasKind kind,
    std::uint32_t id,
    std::optional<std::string_view> name = std::nullopt,
    std::optional<std::uint32_t> flags = std::nullopt,
    std::optional<std::int32_t> force_into_alias = std::nullopt,
    std::optional<std::uint8_t> max_initial_fill_count = std::nullopt) {
  fo4::forms::QuestAliasCreation creation;
  creation.kind = kind;
  creation.id = id;
  creation.name = name;
  creation.flags = flags;
  creation.force_into_alias = force_into_alias;
  creation.max_initial_fill_count = max_initial_fill_count;
  return creation;
}

}  // namespace

TEST(QuestAliasEncoding, BuildsReferenceAliasInProvenOrder) {
  const auto alias = fo4::forms::encode_quest_alias(
      make_alias(fo4::forms::QuestAliasKind::reference, 7, "ReferenceSeven", 0x12u, -1));

  EXPECT_EQ(alias.kind, fo4::forms::QuestAliasKind::reference);
  EXPECT_EQ(alias.id, 7u);
  EXPECT_EQ(alias.name, std::optional<std::string>{"ReferenceSeven"});
  EXPECT_EQ(alias.flags, std::optional<std::uint32_t>{0x12u});
  EXPECT_EQ(alias.force_into_alias, std::optional<std::int32_t>{-1});
  ASSERT_EQ(alias.subrecords.size(), 5u);
  EXPECT_EQ(alias.subrecords[0].signature.to_string(), "ALST");
  EXPECT_EQ(alias.subrecords[1].signature.to_string(), "ALID");
  EXPECT_EQ(alias.subrecords[2].signature.to_string(), "FNAM");
  EXPECT_EQ(alias.subrecords[3].signature.to_string(), "ALFI");
  EXPECT_EQ(alias.subrecords[4].signature.to_string(), "ALED");
  EXPECT_TRUE(alias.subrecords.back().data.empty());
}

TEST(QuestAliasEncoding, InsertsConditionsBeforeAled) {
  auto creation = make_alias(fo4::forms::QuestAliasKind::reference, 7, "ReferenceSeven", 0x12u);
  fo4::CtdaCondition condition;
  condition.function = 675;
  condition.parameter1_string = "MyVar";
  creation.conditions.push_back(std::move(condition));

  const auto alias = fo4::forms::encode_quest_alias(creation);
  ASSERT_EQ(alias.subrecords.size(), 6u);
  EXPECT_EQ(alias.subrecords[0].signature.to_string(), "ALST");
  EXPECT_EQ(alias.subrecords[1].signature.to_string(), "ALID");
  EXPECT_EQ(alias.subrecords[2].signature.to_string(), "FNAM");
  EXPECT_EQ(alias.subrecords[3].signature.to_string(), "CTDA");
  EXPECT_EQ(alias.subrecords[4].signature.to_string(), "CIS1");
  EXPECT_EQ(alias.subrecords[5].signature.to_string(), "ALED");
}

TEST(QuestAliasEncoding, BuildsLocationAliasWithoutInventingName) {
  const auto alias = fo4::forms::encode_quest_alias(
      make_alias(fo4::forms::QuestAliasKind::location, 8, std::nullopt, 0x40u));

  EXPECT_EQ(alias.kind, fo4::forms::QuestAliasKind::location);
  EXPECT_FALSE(alias.name.has_value());
  EXPECT_EQ(alias.flags, std::optional<std::uint32_t>{0x40u});
  ASSERT_EQ(alias.subrecords.size(), 3u);
  EXPECT_EQ(alias.subrecords[0].signature.to_string(), "ALLS");
  EXPECT_EQ(alias.subrecords[1].signature.to_string(), "FNAM");
  EXPECT_EQ(alias.subrecords[2].signature.to_string(), "ALED");
}

TEST(QuestAliasEncoding, BuildsCompactCollectionAlias) {
  const auto alias = fo4::forms::encode_quest_alias(make_alias(
      fo4::forms::QuestAliasKind::collection, 9, std::nullopt, std::nullopt, std::nullopt,
      std::uint8_t{6}));

  EXPECT_EQ(alias.kind, fo4::forms::QuestAliasKind::collection);
  ASSERT_EQ(alias.collection_entries.size(), 1u);
  EXPECT_EQ(alias.collection_entries[0].id, 9u);
  EXPECT_EQ(alias.collection_entries[0].max_initial_fill_count,
            std::optional<std::uint8_t>{6});
  ASSERT_EQ(alias.subrecords.size(), 2u);
  EXPECT_EQ(alias.subrecords[0].signature.to_string(), "ALCS");
  EXPECT_EQ(alias.subrecords[1].signature.to_string(), "ALMI");
  ASSERT_EQ(alias.subrecords[1].data.size(), 1u);
  EXPECT_EQ(alias.subrecords[1].data[0], std::byte{6});
}

TEST(QuestAliasEncoding, RejectsImpossibleFieldCombinations) {
  const std::string embedded{"Bad\0Name", 8};
  const std::array invalid{
      make_alias(fo4::forms::QuestAliasKind::reference, 1, std::nullopt, 0u),
      make_alias(fo4::forms::QuestAliasKind::location, 1),
      make_alias(fo4::forms::QuestAliasKind::collection, 1, std::nullopt, 0u),
      make_alias(fo4::forms::QuestAliasKind::reference, 1, std::string_view{embedded}, 0u),
  };
  for (const auto& creation : invalid) {
    EXPECT_THROW(static_cast<void>(fo4::forms::encode_quest_alias(creation)),
                 fo4::forms::QuestError);
  }
}
