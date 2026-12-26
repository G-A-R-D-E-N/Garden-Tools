#include "esm_test_helpers.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/forms/quest.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/quest/runtime.hpp"
#include "fo4/schema/vmad.hpp"
#include "quest_plugin_fixture.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"
#include <cstdlib>
#include <filesystem>
#include <iostream>
#include <limits>
#include <map>

namespace sec_test_quest_alias_extra_decode {
namespace {
void write_u32_subrecord(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t value) {
  fo4::test::ByteWriter data;
  data.u32(value);
  fo4::test::write_subrecord(out, signature, data.bytes);
}
void write_typed_record(fo4::test::ByteWriter& out, std::string_view type, std::uint32_t form_id, std::string_view edid) {
  const auto group = fo4::test::begin_group(out, type, 0);
  const auto record = fo4::test::begin_record(out, type, 0, form_id, 131);
  fo4::test::write_subrecord(out, "EDID", edid);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
std::vector<std::byte> empty_quest_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Master.esm"}, 4, 0x900, 1.0f, 0, 131);
  write_typed_record(out, "FACT", 0x00000811, std::string_view{"OwnerFact\0", 10});
  write_typed_record(out, "NPC_", 0x00000B11, std::string_view{"OwnerNpc\0", 9});
  write_typed_record(out, "GLOB", 0x00000C11, std::string_view{"OwnerGlob\0", 10});
  const auto group = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x01000800, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"AliasQuest\0", 11});
  write_u32_subrecord(out, "ANAM", 1);
  fo4::test::end_record(out, quest);
  fo4::test::end_group(out, group);
  return out.bytes;
}
fo4::forms::QuestAliasCreation reference_alias(std::uint32_t id) {
  fo4::forms::QuestAliasCreation creation;
  creation.kind = fo4::forms::QuestAliasKind::reference;
  creation.id = id;
  creation.name = std::string_view{"ReferenceAlias"};
  creation.flags = 0u;
  return creation;
}
const fo4::FormKey k_quest = fo4::FormKey::parse("000800:Patch.esp");
const fo4::FormKey k_keyword = fo4::FormKey::parse("000111:Master.esm");
const fo4::FormKey k_item = fo4::FormKey::parse("000211:Master.esm");
const fo4::FormKey k_list = fo4::FormKey::parse("000311:Master.esm");
const fo4::FormKey k_message = fo4::FormKey::parse("000411:Master.esm");
const fo4::FormKey k_voice = fo4::FormKey::parse("000511:Master.esm");
const fo4::FormKey k_leveled = fo4::FormKey::parse("000611:Master.esm");
const fo4::FormKey k_spell = fo4::FormKey::parse("000711:Master.esm");
const fo4::FormKey k_faction = fo4::FormKey::parse("000811:Master.esm");
const fo4::FormKey k_package = fo4::FormKey::parse("000911:Master.esm");
const fo4::FormKey k_voice_types = fo4::FormKey::parse("000A11:Master.esm");
const fo4::FormKey k_npc = fo4::FormKey::parse("000B11:Master.esm");
const fo4::FormKey k_glob = fo4::FormKey::parse("000C11:Master.esm");
}
TEST(QuestAliasExtraDecode, RoundTripsReferenceExtrasThroughWriteAndDecode) {
  auto plugin = fo4::read_plugin(empty_quest_plugin(), "Patch.esp");
  auto creation = reference_alias(1);
  creation.keywords = {k_keyword};
  creation.items = {{.item = k_item, .count = 3, .extra = {}}};
  creation.spectator_override = k_list;
  creation.observe_dead_body_override = k_list;
  creation.guard_warn_override = k_list;
  creation.combat_override = k_list;
  creation.linked_aliases = {{k_keyword, 4}, {k_keyword, -1}, {std::nullopt, 5}};
  creation.display_name = k_message;
  creation.forced_voice = k_voice;
  creation.death_item = k_leveled;
  creation.spells = {k_spell, k_spell};
  creation.factions = {k_faction};
  creation.packages = {k_package};
  creation.voice_types = k_voice_types;
  const std::vector<fo4::forms::QuestAliasCreation> creations{creation};
  fo4::forms::write_quest_aliases(plugin, k_quest, creations);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto decoded = fo4::forms::decode_quest_aliases(reread, k_quest);
  ASSERT_EQ(decoded.aliases.size(), 1u);
  const auto& alias = decoded.aliases[0];
  ASSERT_EQ(alias.keywords.size(), 1u);
  EXPECT_EQ(alias.keywords[0], k_keyword);
  ASSERT_EQ(alias.items.size(), 1u);
  EXPECT_EQ(alias.items[0].item, k_item);
  EXPECT_EQ(alias.items[0].count, 3);
  EXPECT_FALSE(alias.items[0].extra.has_value());
  EXPECT_EQ(alias.spectator_override, std::optional<fo4::FormKey>{k_list});
  EXPECT_EQ(alias.observe_dead_body_override, std::optional<fo4::FormKey>{k_list});
  EXPECT_EQ(alias.guard_warn_override, std::optional<fo4::FormKey>{k_list});
  EXPECT_EQ(alias.combat_override, std::optional<fo4::FormKey>{k_list});
  ASSERT_EQ(alias.linked_aliases.size(), 3u);
  EXPECT_EQ(alias.linked_aliases[0].keyword, k_keyword);
  EXPECT_EQ(alias.linked_aliases[0].alias, 4);
  EXPECT_EQ(alias.linked_aliases[1].keyword, k_keyword);
  EXPECT_EQ(alias.linked_aliases[1].alias, -1);
  EXPECT_FALSE(alias.linked_aliases[2].keyword.has_value());
  EXPECT_EQ(alias.linked_aliases[2].alias, 5);
  EXPECT_EQ(alias.display_name, std::optional<fo4::FormKey>{k_message});
  EXPECT_EQ(alias.forced_voice, std::optional<fo4::FormKey>{k_voice});
  EXPECT_EQ(alias.death_item, std::optional<fo4::FormKey>{k_leveled});
  ASSERT_EQ(alias.spells.size(), 2u);
  EXPECT_EQ(alias.spells[0], k_spell);
  EXPECT_EQ(alias.spells[1], k_spell);
  ASSERT_EQ(alias.factions.size(), 1u);
  EXPECT_EQ(alias.factions[0], k_faction);
  ASSERT_EQ(alias.packages.size(), 1u);
  EXPECT_EQ(alias.packages[0], k_package);
  EXPECT_EQ(alias.voice_types, std::optional<fo4::FormKey>{k_voice_types});
}
TEST(QuestAliasExtraDecode, BindsCoedToPrecedingCntoInMixedList) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Master.esm"}, 2, 0x900, 1.0f, 0, 131);
  write_typed_record(out, "FACT", 0x00000811, std::string_view{"OwnerFact\0", 10});
  const auto group = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x01000800, 131);
  write_u32_subrecord(out, "ANAM", 1);
  write_u32_subrecord(out, "ALST", 0);
  fo4::test::write_subrecord(out, "ALID", std::string_view{"A\0", 2});
  write_u32_subrecord(out, "FNAM", 0);
  write_u32_subrecord(out, "COCT", 2);
  fo4::test::ByteWriter first;
  first.u32(0x00000211);
  first.i32(1);
  fo4::test::write_subrecord(out, "CNTO", first.bytes);
  fo4::test::ByteWriter second;
  second.u32(0x00000211);
  second.i32(2);
  fo4::test::write_subrecord(out, "CNTO", second.bytes);
  fo4::test::ByteWriter coed;
  coed.u32(0x00000811);
  coed.i32(3);
  coed.f32(1.0f);
  fo4::test::write_subrecord(out, "COED", coed.bytes);
  fo4::test::write_subrecord(out, "ALED", std::vector<std::byte>{});
  fo4::test::end_record(out, quest);
  fo4::test::end_group(out, group);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto decoded = fo4::forms::decode_quest_aliases(plugin, k_quest);
  ASSERT_EQ(decoded.aliases.size(), 1u);
  ASSERT_EQ(decoded.aliases[0].items.size(), 2u);
  EXPECT_FALSE(decoded.aliases[0].items[0].extra.has_value());
  ASSERT_TRUE(decoded.aliases[0].items[1].extra.has_value());
  EXPECT_EQ(decoded.aliases[0].items[1].extra->owner, std::optional<fo4::FormKey>{k_faction});
  EXPECT_EQ(decoded.aliases[0].items[1].extra->required_rank, std::optional<std::int32_t>{3});
  EXPECT_FALSE(decoded.aliases[0].items[1].extra->global.has_value());
  EXPECT_FLOAT_EQ(decoded.aliases[0].items[1].extra->item_condition, 1.0f);
}
TEST(QuestAliasExtraDecode, RoundTripsMixedCoedThroughWriteAndDecode) {
  auto plugin = fo4::read_plugin(empty_quest_plugin(), "Patch.esp");
  auto creation = reference_alias(1);
  fo4::forms::QuestAliasItem plain{.item = k_item, .count = 1, .extra = {}};
  fo4::forms::QuestAliasItem owned{.item = k_item, .count = 2, .extra = {}};
  owned.extra = fo4::forms::QuestAliasItemExtra{
      .owner = k_faction, .global = {}, .required_rank = 4, .item_condition = 0.5f, };
  fo4::forms::QuestAliasItem npcOwned{.item = k_item, .count = 3, .extra = {}};
  npcOwned.extra = fo4::forms::QuestAliasItemExtra{
      .owner = k_npc, .global = k_glob, .required_rank = {}, .item_condition = 1.0f, };
  creation.items = {plain, owned, npcOwned};
  const std::vector<fo4::forms::QuestAliasCreation> creations{creation};
  fo4::forms::write_quest_aliases(plugin, k_quest, creations);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto decoded = fo4::forms::decode_quest_aliases(reread, k_quest);
  ASSERT_EQ(decoded.aliases.size(), 1u);
  std::vector<std::string> names;
  for (const auto& member : decoded.aliases[0].subrecords) { names.push_back(member.signature.to_string()); }
  const std::vector<std::string> expected{
      "ALST", "ALID", "FNAM", "COCT", "CNTO", "CNTO", "COED", "CNTO", "COED", "ALED"};
  EXPECT_EQ(names, expected);
  ASSERT_EQ(decoded.aliases[0].items.size(), 3u);
  EXPECT_FALSE(decoded.aliases[0].items[0].extra.has_value());
  ASSERT_TRUE(decoded.aliases[0].items[1].extra.has_value());
  EXPECT_EQ(decoded.aliases[0].items[1].extra->owner, std::optional<fo4::FormKey>{k_faction});
  EXPECT_EQ(decoded.aliases[0].items[1].extra->required_rank, std::optional<std::int32_t>{4});
  EXPECT_FALSE(decoded.aliases[0].items[1].extra->global.has_value());
  EXPECT_FLOAT_EQ(decoded.aliases[0].items[1].extra->item_condition, 0.5f);
  ASSERT_TRUE(decoded.aliases[0].items[2].extra.has_value());
  EXPECT_EQ(decoded.aliases[0].items[2].extra->owner, std::optional<fo4::FormKey>{k_npc});
  EXPECT_EQ(decoded.aliases[0].items[2].extra->global, std::optional<fo4::FormKey>{k_glob});
  EXPECT_FALSE(decoded.aliases[0].items[2].extra->required_rank.has_value());
  EXPECT_FLOAT_EQ(decoded.aliases[0].items[2].extra->item_condition, 1.0f);
}
TEST(QuestAliasExtraDecode, RejectsShortCoedAndStrayCoed) {
  auto shortCoed = [] {
    fo4::test::ByteWriter out;
    fo4::test::esm::write_tes4(out, {"Master.esm"}, 1, 0x900, 1.0f, 0, 131);
    const auto group = fo4::test::begin_group(out, "QUST", 0);
    const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x01000800, 131);
    write_u32_subrecord(out, "ANAM", 1);
    write_u32_subrecord(out, "ALST", 0);
    fo4::test::write_subrecord(out, "ALID", std::string_view{"A\0", 2});
    write_u32_subrecord(out, "FNAM", 0);
    write_u32_subrecord(out, "COCT", 1);
    fo4::test::ByteWriter cnto;
    cnto.u32(0x00000211);
    cnto.i32(2);
    fo4::test::write_subrecord(out, "CNTO", cnto.bytes);
    fo4::test::ByteWriter coed;
    coed.u32(0);
    fo4::test::write_subrecord(out, "COED", coed.bytes);
    fo4::test::write_subrecord(out, "ALED", std::vector<std::byte>{});
    fo4::test::end_record(out, quest);
    fo4::test::end_group(out, group);
    return out.bytes;
  };
  auto strayCoed = [] {
    fo4::test::ByteWriter out;
    fo4::test::esm::write_tes4(out, {"Master.esm"}, 1, 0x900, 1.0f, 0, 131);
    const auto group = fo4::test::begin_group(out, "QUST", 0);
    const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x01000800, 131);
    write_u32_subrecord(out, "ANAM", 1);
    write_u32_subrecord(out, "ALST", 0);
    fo4::test::write_subrecord(out, "ALID", std::string_view{"A\0", 2});
    write_u32_subrecord(out, "FNAM", 0);
    fo4::test::ByteWriter coed;
    coed.u32(0);
    coed.i32(0);
    coed.f32(0.0f);
    fo4::test::write_subrecord(out, "COED", coed.bytes);
    fo4::test::write_subrecord(out, "ALED", std::vector<std::byte>{});
    fo4::test::end_record(out, quest);
    fo4::test::end_group(out, group);
    return out.bytes;
  };
  EXPECT_THROW( (void)fo4::forms::decode_quest_aliases( fo4::read_plugin(shortCoed(), "Patch.esp"), k_quest), fo4::forms::QuestError);
  EXPECT_THROW( (void)fo4::forms::decode_quest_aliases( fo4::read_plugin(strayCoed(), "Patch.esp"), k_quest), fo4::forms::QuestError);
}
TEST(QuestAliasExtraDecode, RejectsNonFiniteCoedItemCondition) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Master.esm"}, 2, 0x900, 1.0f, 0, 131);
  write_typed_record(out, "FACT", 0x00000811, std::string_view{"OwnerFact\0", 10});
  const auto group = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x01000800, 131);
  write_u32_subrecord(out, "ANAM", 1);
  write_u32_subrecord(out, "ALST", 0);
  fo4::test::write_subrecord(out, "ALID", std::string_view{"A\0", 2});
  write_u32_subrecord(out, "FNAM", 0);
  write_u32_subrecord(out, "COCT", 1);
  fo4::test::ByteWriter cnto;
  cnto.u32(0x00000211);
  cnto.i32(1);
  fo4::test::write_subrecord(out, "CNTO", cnto.bytes);
  fo4::test::ByteWriter coed;
  coed.u32(0x00000811);
  coed.i32(3);
  coed.f32(std::numeric_limits<float>::infinity());
  fo4::test::write_subrecord(out, "COED", coed.bytes);
  fo4::test::write_subrecord(out, "ALED", std::vector<std::byte>{});
  fo4::test::end_record(out, quest);
  fo4::test::end_group(out, group);
  EXPECT_THROW( (void)fo4::forms::decode_quest_aliases( fo4::read_plugin(out.bytes, "Patch.esp"), k_quest), fo4::forms::QuestError);
}
TEST(QuestAliasExtraDecode, NullOwnerHasNeitherUnionField) {
  auto plugin = fo4::read_plugin(empty_quest_plugin(), "Patch.esp");
  auto creation = reference_alias(1);
  fo4::forms::QuestAliasItem item{.item = k_item, .count = 1, .extra = {}};
  item.extra = fo4::forms::QuestAliasItemExtra{
      .owner = {}, .global = {}, .required_rank = {}, .item_condition = 1.0f, };
  creation.items = {item};
  const std::vector<fo4::forms::QuestAliasCreation> nullOwner{creation};
  fo4::forms::write_quest_aliases(plugin, k_quest, nullOwner);
  const auto decoded = fo4::forms::decode_quest_aliases( fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp"), k_quest);
  ASSERT_EQ(decoded.aliases.size(), 1u);
  ASSERT_EQ(decoded.aliases[0].items.size(), 1u);
  ASSERT_TRUE(decoded.aliases[0].items[0].extra.has_value());
  EXPECT_FALSE(decoded.aliases[0].items[0].extra->owner.has_value());
  EXPECT_FALSE(decoded.aliases[0].items[0].extra->global.has_value());
  EXPECT_FALSE(decoded.aliases[0].items[0].extra->required_rank.has_value());
  EXPECT_FLOAT_EQ(decoded.aliases[0].items[0].extra->item_condition, 1.0f);
}
TEST(QuestAliasExtraDecode, NpcGlobalSurvivesMasterInsertionAndFactRankDoesNotRemap) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 5, 0x900, 1.0f, 0, 131);
  write_typed_record(out, "MISC", 0x00000800, std::string_view{"Item\0", 5});
  write_typed_record(out, "FACT", 0x00000801, std::string_view{"Fact\0", 5});
  write_typed_record(out, "NPC_", 0x00000802, std::string_view{"Npc\0", 4});
  write_typed_record(out, "GLOB", 0x00000803, std::string_view{"Glob\0", 5});
  const auto group = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x00000804, 131);
  write_u32_subrecord(out, "ANAM", 1);
  write_u32_subrecord(out, "ALST", 0);
  fo4::test::write_subrecord(out, "ALID", std::string_view{"A\0", 2});
  write_u32_subrecord(out, "FNAM", 0);
  write_u32_subrecord(out, "COCT", 2);
  fo4::test::ByteWriter first;
  first.u32(0x00000800);
  first.i32(1);
  fo4::test::write_subrecord(out, "CNTO", first.bytes);
  fo4::test::ByteWriter factCoedBytes;
  factCoedBytes.u32(0x00000801);
  factCoedBytes.u32(0x0000009A);
  factCoedBytes.f32(1.0f);
  fo4::test::write_subrecord(out, "COED", factCoedBytes.bytes);
  fo4::test::ByteWriter second;
  second.u32(0x00000800);
  second.i32(1);
  fo4::test::write_subrecord(out, "CNTO", second.bytes);
  fo4::test::ByteWriter npcCoedBytes;
  npcCoedBytes.u32(0x00000802);
  npcCoedBytes.u32(0x00000803);
  npcCoedBytes.f32(0.25f);
  fo4::test::write_subrecord(out, "COED", npcCoedBytes.bytes);
  fo4::test::write_subrecord(out, "ALED", std::vector<std::byte>{});
  fo4::test::end_record(out, quest);
  fo4::test::end_group(out, group);
  const auto k_local_quest = fo4::FormKey::parse("000804:Patch.esp");
  const auto k_local_fact = fo4::FormKey::parse("000801:Patch.esp");
  const auto k_local_npc = fo4::FormKey::parse("000802:Patch.esp");
  const auto k_local_glob = fo4::FormKey::parse("000803:Patch.esp");
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  auto remapped = fo4::remap_plugin_masters( std::move(plugin), {fo4::PluginKey::from_filename("Dummy.esm")});
  const auto reread = fo4::read_plugin(fo4::write_plugin(remapped), "Patch.esp");
  const auto decoded = fo4::forms::decode_quest_aliases(reread, k_local_quest);
  ASSERT_EQ(decoded.aliases.size(), 1u);
  ASSERT_EQ(decoded.aliases[0].items.size(), 2u);
  ASSERT_TRUE(decoded.aliases[0].items[0].extra.has_value());
  EXPECT_EQ(decoded.aliases[0].items[0].extra->owner, std::optional<fo4::FormKey>{k_local_fact});
  EXPECT_EQ(decoded.aliases[0].items[0].extra->required_rank, std::optional<std::int32_t>{static_cast<std::int32_t>(0x0000009A)});
  EXPECT_FALSE(decoded.aliases[0].items[0].extra->global.has_value());
  ASSERT_TRUE(decoded.aliases[0].items[1].extra.has_value());
  EXPECT_EQ(decoded.aliases[0].items[1].extra->owner, std::optional<fo4::FormKey>{k_local_npc});
  EXPECT_EQ(decoded.aliases[0].items[1].extra->global, std::optional<fo4::FormKey>{k_local_glob});
  EXPECT_FALSE(decoded.aliases[0].items[1].extra->required_rank.has_value());
  const fo4::Subrecord* factCoed = nullptr;
  const fo4::Subrecord* npcCoed = nullptr;
  for (const auto& member : decoded.aliases[0].subrecords) {
    if (member.signature.to_string() != "COED") continue;
    if (factCoed == nullptr) {
      factCoed = &member;
    } else { npcCoed = &member; }
  }
  ASSERT_NE(factCoed, nullptr);
  ASSERT_NE(npcCoed, nullptr);
  std::int32_t rank = 0;
  std::memcpy(&rank, factCoed->data.data() + 4, 4);
  EXPECT_EQ(rank, static_cast<std::int32_t>(0x0000009A));
  std::uint32_t globRaw = 0;
  std::memcpy(&globRaw, npcCoed->data.data() + 4, 4);
  const auto context = fo4::plugin_form_id_context(reread);
  EXPECT_EQ(fo4::resolve_plugin_form_id(fo4::RawFormId{globRaw}, context), k_local_glob);
}
TEST(QuestAliasExtraDecode, OwnerAndGlobalOnSeparateExternalMastersRemap) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0, 131);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(3);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Owner.esm\0", 10});
  fo4::test::ByteWriter master_data;
  master_data.u32(0);
  master_data.u32(0);
  fo4::test::write_subrecord(out, "DATA", master_data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Glob.esm\0", 9});
  fo4::test::write_subrecord(out, "DATA", master_data.bytes);
  fo4::test::end_record(out, tes4);
  write_typed_record(out, "NPC_", 0x00000800, std::string_view{"ExtNpc\0", 7});
  write_typed_record(out, "GLOB", 0x01000800, std::string_view{"ExtGlob\0", 8});
  const auto group = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x02000800, 131);
  write_u32_subrecord(out, "ANAM", 1);
  write_u32_subrecord(out, "ALST", 0);
  fo4::test::write_subrecord(out, "ALID", std::string_view{"A\0", 2});
  write_u32_subrecord(out, "FNAM", 0);
  write_u32_subrecord(out, "COCT", 1);
  fo4::test::ByteWriter cnto;
  cnto.u32(0x00000211);
  cnto.i32(1);
  fo4::test::write_subrecord(out, "CNTO", cnto.bytes);
  fo4::test::ByteWriter coed;
  coed.u32(0x00000800);
  coed.u32(0x01000800);
  coed.f32(1.0f);
  fo4::test::write_subrecord(out, "COED", coed.bytes);
  fo4::test::write_subrecord(out, "ALED", std::vector<std::byte>{});
  fo4::test::end_record(out, quest);
  fo4::test::end_group(out, group);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  plugin = fo4::remap_plugin_masters( std::move(plugin), {fo4::PluginKey::from_filename("Glob.esm"), fo4::PluginKey::from_filename("Owner.esm")});
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, fo4::FormKey::parse("000800:Patch.esp"));
  ASSERT_NE(record, nullptr);
  const fo4::Subrecord* coedSub = nullptr;
  for (const auto& sub : record->subrecords) { if (sub.signature.to_string() == "COED") coedSub = &sub; }
  ASSERT_NE(coedSub, nullptr);
  std::uint32_t ownerRaw = 0;
  std::uint32_t globRaw = 0;
  std::memcpy(&ownerRaw, coedSub->data.data(), 4);
  std::memcpy(&globRaw, coedSub->data.data() + 4, 4);
  EXPECT_EQ(ownerRaw, 0x01000800u);
  EXPECT_EQ(globRaw, 0x00000800u);
  const auto context = fo4::plugin_form_id_context(reread);
  EXPECT_EQ(fo4::resolve_plugin_form_id(fo4::RawFormId{ownerRaw}, context), fo4::FormKey::parse("000800:Owner.esm"));
  EXPECT_EQ(fo4::resolve_plugin_form_id(fo4::RawFormId{globRaw}, context), fo4::FormKey::parse("000800:Glob.esm"));
}
TEST(QuestAliasExtraDecode, UnknownOwnerWithNonzeroUnionFailsClosedOnRemap) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Master.esm"}, 1, 0x900, 1.0f, 0, 131);
  const auto group = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x01000800, 131);
  write_u32_subrecord(out, "ANAM", 1);
  write_u32_subrecord(out, "ALST", 0);
  fo4::test::write_subrecord(out, "ALID", std::string_view{"A\0", 2});
  write_u32_subrecord(out, "FNAM", 0);
  write_u32_subrecord(out, "COCT", 1);
  fo4::test::ByteWriter cnto;
  cnto.u32(0x00000211);
  cnto.i32(1);
  fo4::test::write_subrecord(out, "CNTO", cnto.bytes);
  fo4::test::ByteWriter coed;
  coed.u32(0x00000811);
  coed.u32(0x0000009A);
  coed.f32(1.0f);
  fo4::test::write_subrecord(out, "COED", coed.bytes);
  fo4::test::write_subrecord(out, "ALED", std::vector<std::byte>{});
  fo4::test::end_record(out, quest);
  fo4::test::end_group(out, group);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  EXPECT_THROW( (void)fo4::remap_plugin_masters( std::move(plugin), {fo4::PluginKey::from_filename("Dummy.esm"), fo4::PluginKey::from_filename("Master.esm")}),
      fo4::FormIdError);
}
TEST(QuestAliasExtraDecode, WrongTypeOwnerWithNonzeroUnionFailsClosedOnRemap) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 3, 0x900, 1.0f, 0, 131);
  write_typed_record(out, "MISC", 0x00000800, std::string_view{"Item\0", 5});
  write_typed_record(out, "GLOB", 0x00000801, std::string_view{"Glob\0", 5});
  const auto group = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x00000802, 131);
  write_u32_subrecord(out, "ANAM", 1);
  write_u32_subrecord(out, "ALST", 0);
  fo4::test::write_subrecord(out, "ALID", std::string_view{"A\0", 2});
  write_u32_subrecord(out, "FNAM", 0);
  write_u32_subrecord(out, "COCT", 1);
  fo4::test::ByteWriter cnto;
  cnto.u32(0x00000800);
  cnto.i32(1);
  fo4::test::write_subrecord(out, "CNTO", cnto.bytes);
  fo4::test::ByteWriter coed;
  coed.u32(0x00000800);
  coed.u32(0x00000801);
  coed.f32(1.0f);
  fo4::test::write_subrecord(out, "COED", coed.bytes);
  fo4::test::write_subrecord(out, "ALED", std::vector<std::byte>{});
  fo4::test::end_record(out, quest);
  fo4::test::end_group(out, group);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  EXPECT_THROW( (void)fo4::remap_plugin_masters( std::move(plugin), {fo4::PluginKey::from_filename("Dummy.esm")}), fo4::FormIdError);
}
TEST(QuestAliasExtraDecode, DanglingKeywordDegradesThatEntry) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Master.esm"}, 1, 0x900, 1.0f, 0, 131);
  const auto group = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x01000800, 131);
  write_u32_subrecord(out, "ANAM", 1);
  write_u32_subrecord(out, "ALST", 0);
  fo4::test::write_subrecord(out, "ALID", std::string_view{"A\0", 2});
  write_u32_subrecord(out, "FNAM", 0);
  write_u32_subrecord(out, "KSIZ", 2);
  fo4::test::ByteWriter kwda;
  kwda.u32(0x00000111);
  kwda.u32(0x03000123);
  fo4::test::write_subrecord(out, "KWDA", kwda.bytes);
  fo4::test::write_subrecord(out, "ALED", std::vector<std::byte>{});
  fo4::test::end_record(out, quest);
  fo4::test::end_group(out, group);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto decoded = fo4::forms::decode_quest_aliases(plugin, k_quest);
  ASSERT_EQ(decoded.aliases.size(), 1u);
  const auto& alias = decoded.aliases[0];
  ASSERT_EQ(alias.keywords.size(), 1u);
  EXPECT_EQ(alias.keywords[0], k_keyword);
  ASSERT_EQ(alias.unresolved_links.size(), 1u);
  EXPECT_EQ(alias.unresolved_links[0].to_string(), "KWDA");
}
TEST(QuestAliasExtraDecode, RejectsMismatchedKeywordCount) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Master.esm"}, 1, 0x900, 1.0f, 0, 131);
  const auto group = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x01000800, 131);
  write_u32_subrecord(out, "ANAM", 1);
  write_u32_subrecord(out, "ALST", 0);
  fo4::test::write_subrecord(out, "ALID", std::string_view{"A\0", 2});
  write_u32_subrecord(out, "FNAM", 0);
  write_u32_subrecord(out, "KSIZ", 2);
  fo4::test::ByteWriter kwda;
  kwda.u32(0x00000111);
  fo4::test::write_subrecord(out, "KWDA", kwda.bytes);
  fo4::test::write_subrecord(out, "ALED", std::vector<std::byte>{});
  fo4::test::end_record(out, quest);
  fo4::test::end_group(out, group);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  EXPECT_THROW( (void)fo4::forms::decode_quest_aliases(plugin, k_quest), fo4::forms::QuestError);
}
TEST(QuestAliasExtraDecode, IndexOverloadDecodesCoedOwnersLikePluginOverload) {
  auto plugin = fo4::read_plugin(empty_quest_plugin(), "Patch.esp");
  auto creation = reference_alias(1);
  fo4::forms::QuestAliasItem owned{.item = k_item, .count = 2, .extra = {}};
  owned.extra = fo4::forms::QuestAliasItemExtra{
      .owner = k_faction, .global = {}, .required_rank = 4, .item_condition = 0.5f, };
  fo4::forms::QuestAliasItem npcOwned{.item = k_item, .count = 3, .extra = {}};
  npcOwned.extra = fo4::forms::QuestAliasItemExtra{
      .owner = k_npc, .global = k_glob, .required_rank = {}, .item_condition = 1.0f, };
  creation.items = {owned, npcOwned};
  const std::vector<fo4::forms::QuestAliasCreation> creations{creation};
  fo4::forms::write_quest_aliases(plugin, k_quest, creations);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const fo4::RecordIndex index{reread};
  const auto by_plugin = fo4::forms::decode_quest_aliases(reread, k_quest);
  const auto by_index = fo4::forms::decode_quest_aliases(index, k_quest);
  ASSERT_EQ(by_plugin.aliases.size(), 1u);
  ASSERT_EQ(by_index.aliases.size(), 1u);
  EXPECT_EQ(by_index.next_alias_id, by_plugin.next_alias_id);
  EXPECT_EQ(by_index.aliases[0].subrecords.size(), by_plugin.aliases[0].subrecords.size());
  ASSERT_EQ(by_plugin.aliases[0].items.size(), 2u);
  ASSERT_EQ(by_index.aliases[0].items.size(), 2u);
  for (std::size_t i = 0; i < 2; ++i) {
    const auto& expected = by_plugin.aliases[0].items[i];
    const auto& actual = by_index.aliases[0].items[i];
    EXPECT_EQ(actual.item, expected.item);
    EXPECT_EQ(actual.count, expected.count);
    ASSERT_EQ(actual.extra.has_value(), expected.extra.has_value());
    if (!expected.extra.has_value()) continue;
    EXPECT_EQ(actual.extra->owner, expected.extra->owner);
    EXPECT_EQ(actual.extra->global, expected.extra->global);
    EXPECT_EQ(actual.extra->required_rank, expected.extra->required_rank);
    EXPECT_FLOAT_EQ(actual.extra->item_condition, expected.extra->item_condition);
  }
  ASSERT_TRUE(by_index.aliases[0].items[0].extra.has_value());
  EXPECT_EQ(by_index.aliases[0].items[0].extra->required_rank, std::optional<std::int32_t>{4});
  ASSERT_TRUE(by_index.aliases[0].items[1].extra.has_value());
  EXPECT_EQ(by_index.aliases[0].items[1].extra->global, std::optional<fo4::FormKey>{k_glob});
}
}  // namespace sec_test_quest_alias_extra_decode

namespace sec_test_quest_runtime {
TEST(QuestVmadExtras, DecodesFragmentScriptsAndAliasScripts) {
  const auto extras = fo4::read_quest_vmad_extras(fo4::test::vmad_extras(), 2);
  EXPECT_FALSE(extras.unsupported) << extras.unsupported_reason;
  EXPECT_TRUE(extras.fully_consumed);
  EXPECT_EQ(extras.script_name, "QF_TestQuest");
  ASSERT_EQ(extras.properties.size(), 1u);
  EXPECT_EQ(extras.properties[0].name, "Stage");
  ASSERT_TRUE(extras.properties[0].integer.has_value());
  EXPECT_EQ(*extras.properties[0].integer, 10);
  ASSERT_EQ(extras.fragments.size(), 1u);
  EXPECT_EQ(extras.fragments[0].stage, 10u);
  EXPECT_EQ(extras.fragments[0].script, "QF_TestQuest");
  EXPECT_EQ(extras.fragments[0].function, "Fragment_Stage_0010");
  ASSERT_EQ(extras.aliases.size(), 1u);
  EXPECT_EQ(extras.aliases[0].alias_id, 5);
  ASSERT_EQ(extras.aliases[0].scripts.size(), 1u);
  EXPECT_EQ(extras.aliases[0].scripts[0].name, "AliasScript");
  ASSERT_EQ(extras.aliases[0].scripts[0].properties.size(), 1u);
  const auto& property = extras.aliases[0].scripts[0].properties[0];
  EXPECT_EQ(property.name, "Target");
  ASSERT_TRUE(property.alias.has_value());
  EXPECT_EQ(*property.alias, 5);
  ASSERT_TRUE(property.object.has_value());
  EXPECT_EQ(property.object->value(), 0x00012345u);
}
TEST(QuestVmadExtras, TruncatedExtrasReportUnsupportedInsteadOfThrowing) {
  auto truncated = fo4::test::vmad_extras();
  truncated.resize(truncated.size() / 2);
  const auto extras = fo4::read_quest_vmad_extras(truncated, 2);
  EXPECT_TRUE(extras.unsupported);
  EXPECT_FALSE(extras.unsupported_reason.empty());
  EXPECT_FALSE(extras.fully_consumed);
}
TEST(QuestRuntime, AggregatesStartGameFlagScriptsFragmentsAndAliases) {
  auto plugin = fo4::read_plugin(fo4::test::make_quest_plugin(1), "Quests.esp");
  const auto data = fo4::quest::quest_runtime_data(plugin, fo4::test::quest_key());
  EXPECT_TRUE(data.unsupported.empty()) << data.unsupported.front();
  EXPECT_TRUE(data.start_game_enabled);
  ASSERT_EQ(data.scripts.size(), 1u);
  EXPECT_EQ(data.scripts[0].name, "QuestScript");
  ASSERT_EQ(data.scripts[0].properties.size(), 7u);
  EXPECT_EQ(data.scripts[0].properties[0].name, "Count");
  EXPECT_EQ(data.fragment_script, "QF_TestQuest");
  ASSERT_EQ(data.fragment_properties.size(), 1u);
  ASSERT_EQ(data.fragments.size(), 1u);
  EXPECT_EQ(data.fragments[0].stage, 10u);
  EXPECT_EQ(data.fragments[0].function, "Fragment_Stage_0010");
  ASSERT_EQ(data.alias_scripts.size(), 1u);
  EXPECT_EQ(data.alias_scripts[0].alias_id, 5);
  ASSERT_EQ(data.alias_scripts[0].scripts.size(), 1u);
}
TEST(QuestRuntime, StartGameFlagComesFromDnamBitZero) {
  auto plugin = fo4::read_plugin(fo4::test::make_quest_plugin(0), "Quests.esp");
  const auto data = fo4::quest::quest_runtime_data(plugin, fo4::test::quest_key());
  EXPECT_FALSE(data.start_game_enabled);
  EXPECT_TRUE(data.unsupported.empty()) << data.unsupported.front();
  EXPECT_EQ(data.fragments.size(), 1u);
}
TEST(QuestRuntime, UndecodableQuestIsReportedInsteadOfDecodedAsDisabled) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::end_record(out, tes4);
  const auto grup = fo4::test::begin_group(out, "QUST", 0);
  const auto rec = fo4::test::begin_record(out, "QUST", fo4::RecordFlags::compressed, 0x00000800u);
  out.u32(64);
  out.raw(std::string_view{"not-zlib-data-at-all"});
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grup);
  auto plugin = fo4::read_plugin(out.bytes, "Quests.esp");
  const auto key = fo4::FormKey::parse("000800:Quests.esp");
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  ASSERT_TRUE(record->undecodable);
  const auto data = fo4::quest::quest_runtime_data(plugin, key);
  ASSERT_EQ(data.unsupported.size(), 1u);
  EXPECT_NE(data.unsupported[0].find("undecodable"), std::string::npos) << data.unsupported[0];
  EXPECT_FALSE(data.start_game_enabled);
  EXPECT_TRUE(data.scripts.empty());
  EXPECT_TRUE(data.fragments.empty());
}
TEST(QuestRuntime, MissingQuestIsReportedNotGuessed) {
  auto plugin = fo4::read_plugin(fo4::test::make_quest_plugin(1), "Quests.esp");
  const auto data = fo4::quest::quest_runtime_data(plugin, fo4::FormKey::parse("000900:Quests.esp"));
  ASSERT_EQ(data.unsupported.size(), 1u);
  EXPECT_FALSE(data.unsupported[0].empty());
  EXPECT_TRUE(data.scripts.empty());
  EXPECT_TRUE(data.fragments.empty());
  EXPECT_TRUE(data.alias_scripts.empty());
  EXPECT_FALSE(data.start_game_enabled);
}
TEST(QuestRuntime, KeepsThePropertyValuesTheCAbiHasToCarry) {
  const auto seven = fo4::quest::quest_runtime_data( fo4::read_plugin(fo4::test::make_quest_plugin(1, 7), "Quests.esp"), fo4::test::quest_key());
  const auto ninety_nine = fo4::quest::quest_runtime_data( fo4::read_plugin(fo4::test::make_quest_plugin(1, 99), "Quests.esp"), fo4::test::quest_key());
  ASSERT_EQ(seven.scripts.size(), 1u);
  ASSERT_EQ(seven.scripts[0].properties.size(), 7u);
  const auto& count = seven.scripts[0].properties[0];
  ASSERT_TRUE(count.integer.has_value());
  EXPECT_EQ(*count.integer, 7);
  EXPECT_FALSE(count.text.has_value());
  const auto& ratio = seven.scripts[0].properties[1];
  EXPECT_EQ(ratio.flags, 1);
  ASSERT_TRUE(ratio.real.has_value());
  EXPECT_FLOAT_EQ(*ratio.real, 1.5f);
  const auto& enabled = seven.scripts[0].properties[2];
  ASSERT_TRUE(enabled.boolean.has_value());
  EXPECT_TRUE(*enabled.boolean);
  const auto& label = seven.scripts[0].properties[3];
  ASSERT_TRUE(label.text.has_value());
  EXPECT_EQ(*label.text, std::string("Garden\tPatch"));
  const auto& stages = seven.scripts[0].properties[4];
  ASSERT_TRUE(stages.element_count.has_value());
  EXPECT_EQ(*stages.element_count, 3u);
  const auto& embedded = seven.scripts[0].properties[5];
  ASSERT_TRUE(embedded.text.has_value());
  EXPECT_EQ(embedded.text->size(), 12u);
  EXPECT_EQ(std::memcmp(embedded.text->data(), "Garden\0Patch", 12), 0);
  const auto& empty = seven.scripts[0].properties[6];
  ASSERT_TRUE(empty.text.has_value());
  EXPECT_TRUE(empty.text->empty());
  ASSERT_EQ(ninety_nine.scripts.size(), 1u);
  ASSERT_EQ(ninety_nine.scripts[0].properties.size(), 7u);
  ASSERT_TRUE(ninety_nine.scripts[0].properties[0].integer.has_value());
  EXPECT_EQ(*ninety_nine.scripts[0].properties[0].integer, 99);
}
TEST(QuestRuntimeReal, EveryShippedQuestDecodesOrReportsUnsupported) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) { GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this"; }
  record_game_build(detect_game_build(dir));
  const auto path = std::filesystem::path{dir} / "Fallout4.esm";
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "Fallout4.esm not found under " << dir;
  auto plugin = fo4::read_plugin_file(path);
  const fo4::RecordIndex index{plugin};
  std::size_t quests = 0;
  std::size_t clean = 0;
  std::size_t reported = 0;
  std::size_t scripts = 0;
  std::size_t fragments = 0;
  std::size_t alias_scripts = 0;
  std::map<std::string, std::size_t> causes;
  for (const auto* record : fo4::collect_records(plugin)) {
    if (record->header.signature != fo4::sig_qust) continue;
    ++quests;
    const auto data = fo4::quest::quest_runtime_data(index, record->form_key);
    if (data.unsupported.empty()) {
      ++clean;
    } else {
      ++reported;
      causes[data.unsupported.front()]++;
    }
    scripts += data.scripts.size();
    fragments += data.fragments.size();
    alias_scripts += data.alias_scripts.size();
  }
  std::cout << "quest runtime: quests=" << quests << " clean=" << clean << " unsupported=" << reported << " scripts=" << scripts << " fragments=" << fragments
            << " alias_scripts=" << alias_scripts << std::endl;
  for (const auto& cause : causes) { std::cout << "  class(" << cause.second << "): " << cause.first << std::endl; }
  EXPECT_GT(quests, 0u);
  EXPECT_EQ(clean + reported, quests) << "every quest must decode or report unsupported";
}
namespace {
struct FlagCase {
  const char* name;
  std::vector<std::vector<std::byte>> dnams;
  bool present;
  bool duplicate;
  std::size_t size;
  bool enabled;
};
std::vector<std::byte> dnam(std::size_t size, unsigned first_byte) {
  std::vector<std::byte> bytes(size);
  if (size > 0) bytes[0] = static_cast<std::byte>(first_byte);
  return bytes;
}
class QuestStartGameFlag : public testing::TestWithParam<FlagCase> {};
}
TEST_P(QuestStartGameFlag, ReadsTheFirstGeneralDataSubrecord) {
  const auto& c = GetParam();
  fo4::Record record;
  record.header.signature = fo4::sig_qust;
  record.subrecords.push_back(fo4::Subrecord{fo4::Signature::from_string("EDID"), dnam(4, 0x01), false});
  for (const auto& payload : c.dnams) {
    record.subrecords.push_back(fo4::Subrecord{fo4::Signature::from_string("DNAM"), payload, false});
  }
  const auto flag = fo4::quest::read_start_game_flag(record);
  EXPECT_EQ(flag.present, c.present);
  EXPECT_EQ(flag.duplicate, c.duplicate);
  EXPECT_EQ(flag.size, c.size);
  EXPECT_EQ(flag.enabled, c.enabled);
}
INSTANTIATE_TEST_SUITE_P( Cases, QuestStartGameFlag, testing::Values(FlagCase{"NoGeneralData", {}, false, false, 0, false},
                    FlagCase{"Enabled", {dnam(12, 0x01)}, true, false, 12, true}, FlagCase{"Disabled", {dnam(12, 0x02)}, true, false, 12, false},
                    FlagCase{"ShortPayloadStillReadsTheFlagsWord", {dnam(2, 0x01)}, true, false, 2, true},
                    FlagCase{"OneBytePayloadHasNoFlagsWord", {dnam(1, 0x01)}, true, false, 1, false},
                    FlagCase{"DuplicateUsesTheFirst", {dnam(12, 0x01), dnam(8, 0x00)}, true, true, 12, true}),
    [](const testing::TestParamInfo<FlagCase>& info) { return std::string(info.param.name); });
struct RuntimeFlagCase {
  const char* name;
  std::vector<std::size_t> dnam_sizes;
  bool enabled;
  std::vector<std::string> unsupported;
};
class QuestRuntimeStartGameFlag : public testing::TestWithParam<RuntimeFlagCase> {};
TEST_P(QuestRuntimeStartGameFlag, ReportsWhatTheGeneralDataLeavesUnknown) {
  const auto& c = GetParam();
  auto plugin = fo4::read_plugin(fo4::test::make_quest_plugin(1), "Quests.esp");
  auto* record = fo4::detail::find_mutable_record(plugin, fo4::test::quest_key());
  ASSERT_NE(record, nullptr);
  std::vector<fo4::Subrecord> kept;
  for (const auto& sub : record->subrecords) { if (sub.signature != fo4::sig_dnam) kept.push_back(sub); }
  for (const auto size : c.dnam_sizes) {
    kept.push_back(fo4::Subrecord{fo4::sig_dnam, dnam(size, 0x01), false});
  }
  record->subrecords = fo4::SubrecordList(std::move(kept));
  const auto data = fo4::quest::quest_runtime_data(plugin, fo4::test::quest_key());
  EXPECT_EQ(data.start_game_enabled, c.enabled);
  EXPECT_EQ(data.unsupported, c.unsupported);
}
INSTANTIATE_TEST_SUITE_P( Cases, QuestRuntimeStartGameFlag, testing::Values( RuntimeFlagCase{"MissingGeneralData", {}, false, {}},
        RuntimeFlagCase{"ShortGeneralData", {8}, false, {"QUST DNAM is not the measured 12 bytes, so the start-game flag is unknown"}},
        RuntimeFlagCase{"DuplicateGeneralData", {12, 8}, true, {"QUST has more than one DNAM subrecord; the first one was used"}}),
    [](const testing::TestParamInfo<RuntimeFlagCase>& info) { return std::string(info.param.name); });
}  // namespace sec_test_quest_runtime
