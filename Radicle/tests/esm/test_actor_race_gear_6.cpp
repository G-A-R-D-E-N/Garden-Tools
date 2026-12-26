#include "esm_test_helpers.hpp"
#include "fo4/forms/faction.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/schema/preflight.hpp"

namespace sec_test_faction {
using fo4::test::esm::u32_bytes;
namespace {
struct Options {
  bool localized = false;
  bool short_relation = false;
  bool titles_before_rank = false;
  std::uint32_t first_reaction = 1;
};
std::vector<std::byte> relation_bytes(std::uint32_t form_id, std::int32_t modifier, std::uint32_t reaction, std::size_t size = 12) {
  fo4::test::ByteWriter out;
  out.u32(form_id);
  out.i32(modifier);
  out.u32(reaction);
  out.bytes.resize(size);
  return out.bytes;
}
void write_title(fo4::test::ByteWriter& out, std::string_view signature, std::string_view text, std::uint32_t id, bool localized) {
  if (localized) {
    fo4::test::write_subrecord(out, signature, u32_bytes(id));
    return;
  }
  std::string value(text);
  value.push_back('\0');
  fo4::test::write_subrecord(out, signature, std::string_view{value});
}
std::vector<std::byte> make_plugin(const Options& options = {}) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", options.localized ? 0x80u : 0u, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::ByteWriter master_data;
  master_data.u32(0);
  master_data.u32(0);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  fo4::test::write_subrecord(out, "DATA", master_data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"MagicMaster.esp\0", 16});
  fo4::test::write_subrecord(out, "DATA", master_data.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "FACT", 0);
  const auto record = fo4::test::begin_record(out, "FACT", 0, 0x02000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"RadicleFaction\0", 16});
  write_title(out, "FULL", "Garden Faction", 0x42, options.localized);
  fo4::test::write_subrecord(out, "XNAM", relation_bytes(0x01000123, -5, options.first_reaction, options.short_relation ? 8 : 12));
  fo4::test::write_subrecord(out, "XNAM", relation_bytes(0x02000800, 20, 2));
  fo4::test::write_subrecord(out, "DATA", u32_bytes(3));
  fo4::test::ByteWriter crime;
  crime.u8(1);
  crime.u8(0);
  crime.u16(10);
  crime.u16(20);
  crime.u16(30);
  crime.u16(40);
  crime.u16(50);
  crime.f32(1.5f);
  crime.u16(60);
  crime.u16(70);
  fo4::test::write_subrecord(out, "CRVA", crime.bytes);
  if (options.titles_before_rank) write_title(out, "MNAM", "Early", 0x77, options.localized);
  fo4::test::write_subrecord(out, "RNAM", u32_bytes(0));
  write_title(out, "MNAM", "Recruit", 0x101, options.localized);
  write_title(out, "FNAM", "Recruit F", 0x102, options.localized);
  fo4::test::write_subrecord(out, "RNAM", u32_bytes(1));
  write_title(out, "MNAM", "Sergeant", 0x103, options.localized);
  fo4::test::write_subrecord(out, "RNAM", u32_bytes(2));
  write_title(out, "FNAM", "Captain F", 0x104, options.localized);
  const std::array<std::byte, 2> insignia{std::byte{0x41}, std::byte{0x00}};
  fo4::test::write_subrecord(out, "INAM", insignia);
  fo4::test::ByteWriter vendor;
  vendor.u16(8);
  vendor.u16(20);
  vendor.u16(300);
  vendor.u16(0);
  vendor.u8(1);
  vendor.u8(0);
  vendor.u8(1);
  vendor.u8(0);
  fo4::test::write_subrecord(out, "VENV", vendor.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
fo4::FormKey key() { return fo4::FormKey::parse("000800:Patch.esp"); }
void expect_relation_eq(const fo4::forms::FactionRelation& actual, const fo4::forms::FactionRelation& expected) {
  EXPECT_EQ(actual.faction, expected.faction);
  EXPECT_EQ(actual.modifier, expected.modifier);
  EXPECT_EQ(actual.reaction, expected.reaction);
}
fo4::forms::FactionRank make_rank(std::uint32_t number, std::string_view male) {
  fo4::forms::FactionRank rank;
  rank.number = number;
  fo4::schema::LocalizedString title;
  title.text = std::string(male);
  rank.male_title = title;
  return rank;
}
std::vector<std::byte> make_faction_plugin(std::uint32_t tes4_flags) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x800, 1.0f, tes4_flags);
  return out.bytes;
}
std::vector<std::byte> zstring_bytes(std::string_view value) {
  std::vector<std::byte> out;
  for (const char ch : value) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  out.push_back(std::byte{0});
  return out;
}
std::vector<std::string> signature_names(const fo4::Record& record) {
  std::vector<std::string> names;
  for (const auto& subrecord : record.subrecords) names.push_back(subrecord.signature.to_string());
  return names;
}
}  // namespace
TEST(FactionSynthetic, DecodesRelationsInFileOrder) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto relations = fo4::forms::decode_faction_relations(plugin, key());
  ASSERT_EQ(relations.size(), 2u);
  EXPECT_EQ(relations[0].faction, fo4::FormKey::parse("000123:MagicMaster.esp"));
  EXPECT_EQ(relations[0].modifier, -5);
  EXPECT_EQ(relations[0].reaction, fo4::forms::FactionCombatReaction::enemy);
  EXPECT_EQ(relations[1].faction, fo4::FormKey::parse("000800:Patch.esp"));
  EXPECT_EQ(relations[1].modifier, 20);
  EXPECT_EQ(relations[1].reaction, fo4::forms::FactionCombatReaction::ally);
}
TEST(FactionSynthetic, DecodesRanksWithTitlesAndRawInsignia) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto ranks = fo4::forms::decode_faction_ranks(plugin, key());
  ASSERT_EQ(ranks.size(), 3u);
  EXPECT_EQ(ranks[0].number, 0u);
  ASSERT_TRUE(ranks[0].male_title.has_value());
  EXPECT_EQ(ranks[0].male_title->inline_text(), "Recruit");
  ASSERT_TRUE(ranks[0].female_title.has_value());
  EXPECT_EQ(ranks[0].female_title->inline_text(), "Recruit F");
  EXPECT_EQ(ranks[1].number, 1u);
  EXPECT_FALSE(ranks[1].female_title.has_value());
  ASSERT_TRUE(ranks[1].male_title.has_value());
  EXPECT_EQ(ranks[1].male_title->inline_text(), "Sergeant");
  EXPECT_FALSE(ranks[2].male_title.has_value());
  EXPECT_EQ(ranks[2].female_title->inline_text(), "Captain F");
  ASSERT_TRUE(ranks[2].insignia.has_value());
  EXPECT_EQ(*ranks[2].insignia, (std::vector<std::byte>{std::byte{0x41}, std::byte{0x00}}));
}
TEST(FactionSynthetic, AddsSetsAndRemovesRelationsByIndex) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  fo4::forms::FactionRelation added;
  added.faction = fo4::FormKey::parse("000123:MagicMaster.esp");
  added.modifier = 7;
  added.reaction = fo4::forms::FactionCombatReaction::friendly;
  fo4::forms::add_faction_relation(plugin, key(), added);
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  auto relations = fo4::forms::decode_faction_relations(reread, key());
  ASSERT_EQ(relations.size(), 3u);
  EXPECT_EQ(relations[2].modifier, 7);
  EXPECT_EQ(relations[2].reaction, fo4::forms::FactionCombatReaction::friendly);
  fo4::forms::FactionRelation replaced = added;
  replaced.modifier = -1;
  fo4::forms::set_faction_relation(reread, key(), 0, replaced);
  fo4::forms::remove_faction_relation(reread, key(), 1);
  relations = fo4::forms::decode_faction_relations(reread, key());
  ASSERT_EQ(relations.size(), 2u);
  expect_relation_eq(relations[0], replaced);
  expect_relation_eq(relations[1], added);
}
TEST(FactionSynthetic, RelationTargetOfThisPluginMustBeFactOrRace) {
  fo4::test::ByteWriter out;
  out.bytes = make_plugin();
  const auto group = fo4::test::begin_group(out, "NPC_", 0);
  const auto npc = fo4::test::begin_record(out, "NPC_", 0, 0x02000900);
  fo4::test::end_record(out, npc);
  fo4::test::end_group(out, group);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  fo4::forms::FactionRelation to_npc;
  to_npc.faction = fo4::FormKey::parse("000900:Patch.esp");
  to_npc.reaction = fo4::forms::FactionCombatReaction::friendly;
  EXPECT_THROW(fo4::forms::add_faction_relation(plugin, key(), to_npc), fo4::forms::FactionError);
  EXPECT_THROW(fo4::forms::set_faction_relation(plugin, key(), 0, to_npc), fo4::forms::FactionError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
  fo4::forms::FactionRelation to_self = to_npc;
  to_self.faction = key();
  fo4::forms::add_faction_relation(plugin, key(), to_self);
  EXPECT_EQ(fo4::forms::decode_faction_relations(plugin, key()).size(), 3u);
}
TEST(FactionSynthetic, AddsSetsAndRemovesRanksByIndex) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  fo4::forms::add_faction_rank(plugin, key(), make_rank(9, "Captain"));
  fo4::forms::set_faction_rank(plugin, key(), 1, make_rank(4, "Lieutenant"));
  fo4::forms::remove_faction_rank(plugin, key(), 0);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto ranks = fo4::forms::decode_faction_ranks(reread, key());
  ASSERT_EQ(ranks.size(), 3u);
  EXPECT_EQ(ranks[0].number, 4u);
  EXPECT_EQ(ranks[0].male_title->inline_text(), "Lieutenant");
  EXPECT_EQ(ranks[1].number, 2u);
  EXPECT_EQ(ranks[1].female_title->inline_text(), "Captain F");
  EXPECT_EQ(ranks[2].number, 9u);
  EXPECT_EQ(ranks[2].male_title->inline_text(), "Captain");
  ASSERT_TRUE(ranks[1].insignia.has_value());
}
TEST(FactionSynthetic, LocalizedTitlesKeepStringIds) {
  auto plugin = fo4::read_plugin(make_plugin({.localized = true}), "Patch.esp");
  const auto ranks = fo4::forms::decode_faction_ranks(plugin, key());
  ASSERT_EQ(ranks.size(), 3u);
  ASSERT_TRUE(ranks[0].male_title.has_value());
  EXPECT_EQ(ranks[0].male_title->id.value(), 0x101u);
  fo4::forms::FactionRank rank;
  rank.number = 5;
  fo4::schema::LocalizedString title;
  title.id = 0x2222u;
  rank.male_title = title;
  fo4::forms::set_faction_rank(plugin, key(), 0, rank);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto updated = fo4::forms::decode_faction_ranks(reread, key());
  EXPECT_EQ(updated[0].number, 5u);
  EXPECT_EQ(updated[0].male_title->id.value(), 0x2222u);
}
TEST(FactionSynthetic, RejectsInlineTitleInLocalizedPlugin) {
  auto plugin = fo4::read_plugin(make_plugin({.localized = true}), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  fo4::forms::FactionRank rank = make_rank(0, "Recruit");
  EXPECT_THROW(fo4::forms::set_faction_rank(plugin, key(), 0, rank), fo4::forms::FactionError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(FactionSynthetic, RejectsRankTitleWithEmbeddedNul) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  const std::string_view nul_title{"A\0B", 3};
  EXPECT_THROW(fo4::forms::add_faction_rank(plugin, key(), make_rank(9, nul_title)), fo4::forms::FactionError);
  EXPECT_THROW(fo4::forms::set_faction_rank(plugin, key(), 0, make_rank(0, nul_title)), fo4::forms::FactionError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(FactionSynthetic, DecodeRejectsOnDiskReactionAboveThree) {
  auto plugin = fo4::read_plugin(make_plugin({.first_reaction = 4}), "Patch.esp");
  EXPECT_THROW(fo4::forms::decode_faction_relations(plugin, key()), fo4::forms::FactionError);
}
TEST(FactionSynthetic, RejectsMalformedRelationWithoutTouchingPlugin) {
  const auto malformed = fo4::read_plugin(make_plugin({.short_relation = true}), "Patch.esp");
  EXPECT_THROW(fo4::forms::decode_faction_relations(malformed, key()), fo4::forms::FactionError);
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  fo4::forms::FactionRelation bad;
  bad.faction = fo4::FormKey::parse("000123:MagicMaster.esp");
  bad.reaction = static_cast<fo4::forms::FactionCombatReaction>(4);
  EXPECT_THROW(fo4::forms::add_faction_relation(plugin, key(), bad), fo4::forms::FactionError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
  fo4::forms::FactionRelation unknown_master;
  unknown_master.faction = fo4::FormKey::parse("000123:NotAMaster.esp");
  EXPECT_THROW(fo4::forms::set_faction_relation(plugin, key(), 0, unknown_master), fo4::forms::FactionError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(FactionSynthetic, RejectsRankMemberOutsideItsGroup) {
  auto plugin = fo4::read_plugin(make_plugin({.titles_before_rank = true}), "Patch.esp");
  EXPECT_THROW(fo4::forms::decode_faction_ranks(plugin, key()), fo4::forms::FactionError);
}
TEST(FactionSynthetic, RejectsOutOfRangeIndexAndLeavesPluginUntouched) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_THROW(fo4::forms::remove_faction_relation(plugin, key(), 2), fo4::forms::FactionError);
  EXPECT_THROW(fo4::forms::set_faction_rank(plugin, key(), 3, make_rank(0, "x")), fo4::forms::FactionError);
  EXPECT_THROW(fo4::forms::remove_faction_rank(plugin, key(), 3), fo4::forms::FactionError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(FactionSynthetic, CrimeStealMultiplierNeedsFullCrvaPayload) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("FACT"), "FACT\\CrimeStealMultiplier");
  ASSERT_TRUE(field.has_value());
  const std::vector<std::byte> short_payload(12);
  const std::vector<std::byte> full_payload(20);
  EXPECT_TRUE(fo4::schema::scalar_field_bytes(short_payload, field->scalar).empty());
  EXPECT_EQ(fo4::schema::scalar_field_bytes(full_payload, field->scalar).size(), 4u);
}
TEST(FactionSynthetic, GenericRowsReadRelationsAndRanks) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto* record = fo4::find_record(plugin, key());
  ASSERT_NE(record, nullptr);
  const auto text = [&](std::string_view path, std::size_t index) {
    const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("FACT"), path);
    EXPECT_TRUE(field.has_value()) << path;
    return field ? fo4::record_scalar_text(plugin, *record, *field, index) : std::nullopt;
  };
  EXPECT_EQ(text("FACT\\RelationModifier", 0), std::optional<std::string>("-5"));
  EXPECT_EQ(text("FACT\\RelationModifier", 1), std::optional<std::string>("20"));
  EXPECT_EQ(text("FACT\\RelationGroupCombatReaction", 0), std::optional<std::string>("1"));
  EXPECT_EQ(text("FACT\\RelationGroupCombatReaction", 1), std::optional<std::string>("2"));
  EXPECT_EQ(text("FACT\\RankNumber", 2), std::optional<std::string>("2"));
  EXPECT_EQ(text("FACT\\RankMaleTitle", 1), std::optional<std::string>("Sergeant"));
  EXPECT_EQ(text("FACT\\RankFemaleTitle", 1), std::optional<std::string>("Captain F"));
  EXPECT_FALSE(text("FACT\\RankMaleTitle", 2).has_value());
}
TEST(FactionSynthetic, GenericRankGroupScopesTitlesByRankAndEditsInsignia) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto group = fo4::schema::subrecord_group_descriptor(fo4::Signature::from_string("FACT"), "FACT\\Ranks");
  ASSERT_TRUE(group.has_value());
  const auto spans = fo4::subrecord_group_spans(plugin, key(), *group);
  ASSERT_TRUE(spans.has_value());
  ASSERT_EQ(spans->size(), 3u);
  const auto* record = fo4::find_record(plugin, key());
  ASSERT_NE(record, nullptr);
  std::string text;
  EXPECT_EQ(fo4::read_record_field(plugin, *record, "FACT\\Ranks[2]\\RankFemaleTitle", 0, text), fo4::FieldStatus::ok);
  EXPECT_EQ(text, "Captain F");
  EXPECT_EQ(fo4::read_record_field(plugin, *record, "FACT\\Ranks[1]\\RankFemaleTitle", 0, text), fo4::FieldStatus::occurrence_missing);
  EXPECT_EQ(fo4::read_record_field(plugin, *record, "FACT\\Ranks[2]\\RankMaleTitle", 0, text), fo4::FieldStatus::occurrence_missing);
  EXPECT_EQ(fo4::insert_record_subrecord_group(plugin, key(), *group, 3), fo4::SubrecordGroupMutationStatus::updated);
  EXPECT_EQ(fo4::write_record_field(plugin, key(), "FACT\\Ranks[3]\\RankNumber", 0, "9"), fo4::FieldStatus::ok);
  EXPECT_EQ(fo4::write_record_field(plugin, key(), "FACT\\Ranks[3]\\RankMaleTitle", 0, "Captain"), fo4::FieldStatus::ok);
  EXPECT_EQ(fo4::write_record_field(plugin, key(), "FACT\\Ranks[3]\\RankInsignia", 0, "4100"), fo4::FieldStatus::ok);
  EXPECT_EQ(fo4::remove_record_subrecord_group(plugin, key(), *group, 1), fo4::SubrecordGroupMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto ranks = fo4::forms::decode_faction_ranks(reread, key());
  ASSERT_EQ(ranks.size(), 3u);
  EXPECT_EQ(ranks[0].number, 0u);
  EXPECT_EQ(ranks[0].female_title->inline_text(), "Recruit F");
  EXPECT_EQ(ranks[1].number, 2u);
  EXPECT_EQ(ranks[1].female_title->inline_text(), "Captain F");
  EXPECT_EQ(ranks[2].number, 9u);
  ASSERT_TRUE(ranks[2].male_title.has_value());
  EXPECT_EQ(ranks[2].male_title->inline_text(), "Captain");
  ASSERT_TRUE(ranks[2].insignia.has_value());
  EXPECT_EQ(*ranks[2].insignia, (std::vector<std::byte>{std::byte{0x41}, std::byte{0x00}}));
}
TEST(FactionSynthetic, GenericRankGroupInsertsIntoLocalizedPlugin) {
  auto plugin = fo4::read_plugin(make_plugin({.localized = true}), "Patch.esp");
  const auto group = fo4::schema::subrecord_group_descriptor(fo4::Signature::from_string("FACT"), "FACT\\Ranks");
  ASSERT_TRUE(group.has_value());
  EXPECT_EQ(fo4::insert_record_subrecord_group(plugin, key(), *group, 3), fo4::SubrecordGroupMutationStatus::updated);
  const auto spans = fo4::subrecord_group_spans(plugin, key(), *group);
  ASSERT_TRUE(spans.has_value());
  EXPECT_EQ(spans->size(), 4u);
}
TEST(FactionSynthetic, GenericRelationGroupInsertsSetsAndRemovesRelations) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  std::size_t size = 0;
  EXPECT_EQ(fo4::record_list_size(plugin, key(), "FACT\\Relations", size), fo4::FieldStatus::ok);
  EXPECT_EQ(size, 2u);
  EXPECT_EQ(fo4::insert_record_list_element(plugin, key(), "FACT\\Relations", 2, nullptr), fo4::FieldStatus::ok);
  EXPECT_EQ(fo4::write_record_field(plugin, key(), "FACT\\Relations[2]\\RelationFaction", 0, "000123:MagicMaster.esp"), fo4::FieldStatus::ok);
  EXPECT_EQ(fo4::write_record_field(plugin, key(), "FACT\\Relations[2]\\RelationModifier", 0, "7"), fo4::FieldStatus::ok);
  EXPECT_EQ( fo4::write_record_field(plugin, key(), "FACT\\Relations[2]\\RelationGroupCombatReaction", 0, "3"), fo4::FieldStatus::ok);
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  auto relations = fo4::forms::decode_faction_relations(reread, key());
  ASSERT_EQ(relations.size(), 3u);
  EXPECT_EQ(relations[2].faction, fo4::FormKey::parse("000123:MagicMaster.esp"));
  EXPECT_EQ(relations[2].modifier, 7);
  EXPECT_EQ(relations[2].reaction, fo4::forms::FactionCombatReaction::friendly);
  EXPECT_EQ(fo4::remove_record_list_element(reread, key(), "FACT\\Relations", 0), fo4::FieldStatus::ok);
  relations = fo4::forms::decode_faction_relations(reread, key());
  ASSERT_EQ(relations.size(), 2u);
  EXPECT_EQ(relations[0].faction, fo4::FormKey::parse("000800:Patch.esp"));
  EXPECT_EQ(relations[1].modifier, 7);
}
TEST(FactionCreation, CreatesNamedFactionAndReadsItBack) {
  auto plugin = fo4::read_plugin(make_faction_plugin(0), "Patch.esp");
  const auto key = fo4::forms::create_faction(plugin, std::string_view{"CreatedFaction"}, std::string_view{"Created Faction"}, 0x81u);
  EXPECT_EQ(key, fo4::FormKey::parse("000800:Patch.esp"));
  EXPECT_EQ(plugin.header.next_form_id, 0x801u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(record->header.signature.to_string(), "FACT");
  EXPECT_EQ(signature_names(*record), (std::vector<std::string>{"EDID", "FULL", "DATA", "CRVA", "VENV"}));
  EXPECT_EQ(record->subrecords[0].data, zstring_bytes("CreatedFaction"));
  EXPECT_EQ(record->subrecords[1].data, zstring_bytes("Created Faction"));
  EXPECT_EQ(record->subrecords[2].data, (std::vector<std::byte>{std::byte{0x81}, std::byte{0}, std::byte{0}, std::byte{0}}));
  EXPECT_EQ(record->subrecords[3].data.size(), 20u);
  EXPECT_EQ(record->subrecords[4].data.size(), 12u);
  EXPECT_TRUE(fo4::forms::decode_faction_relations(reread, key).empty());
  EXPECT_TRUE(fo4::forms::decode_faction_ranks(reread, key).empty());
}
TEST(FactionCreation, UnnamedFactionHasOnlyRequiredSubrecords) {
  auto plugin = fo4::read_plugin(make_faction_plugin(0), "Patch.esp");
  const auto key = fo4::forms::create_faction(plugin, std::nullopt, std::nullopt, 0u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(signature_names(*record), (std::vector<std::string>{"DATA", "CRVA", "VENV"}));
  EXPECT_TRUE(fo4::forms::decode_faction_relations(reread, key).empty());
  const auto blank = fo4::forms::create_faction(plugin, std::string_view{}, std::nullopt, 0u);
  EXPECT_EQ(signature_names(*fo4::find_record(plugin, blank)), (std::vector<std::string>{"DATA", "CRVA", "VENV"}));
}
TEST(FactionCreation, RefusesUndefinedFlagsAndLocalizedFullName) {
  auto plugin = fo4::read_plugin(make_faction_plugin(0), "Patch.esp");
  EXPECT_THROW(static_cast<void>(fo4::forms::create_faction( plugin, std::nullopt, std::nullopt, 0x00020000u)), fo4::forms::FactionError);
  EXPECT_EQ(plugin.header.next_form_id, 0x800u);
  EXPECT_TRUE(plugin.groups.empty());
  auto localized = fo4::read_plugin(make_faction_plugin(0x80), "Patch.esp");
  EXPECT_THROW(static_cast<void>(fo4::forms::create_faction( localized, std::nullopt, std::string_view{"Named"}, 0u)), fo4::forms::FactionError);
  EXPECT_EQ(localized.header.next_form_id, 0x800u);
  EXPECT_NO_THROW(static_cast<void>( fo4::forms::create_faction(localized, std::nullopt, std::nullopt, 0u)));
}
TEST(FactionCreation, EmptyFullNameWritesNoFullSubrecordAndIsNotLocalizedRefused) {
  auto plugin = fo4::read_plugin(make_faction_plugin(0), "Patch.esp");
  const auto key = fo4::forms::create_faction(plugin, std::string_view{"NoNameFaction"}, std::string_view{}, 0u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(signature_names(*record), (std::vector<std::string>{"EDID", "DATA", "CRVA", "VENV"}));
  auto localized = fo4::read_plugin(make_faction_plugin(0x80), "Patch.esp");
  EXPECT_NO_THROW(static_cast<void>( fo4::forms::create_faction(localized, std::nullopt, std::string_view{}, 0u)));
}
TEST(FactionCreation, RefusesEmbeddedNulInEditorIdOrFullName) {
  auto plugin = fo4::read_plugin(make_faction_plugin(0), "Patch.esp");
  EXPECT_THROW(static_cast<void>(fo4::forms::create_faction( plugin, std::string_view{"A\0B", 3}, std::nullopt, 0u)), fo4::forms::FactionError);
  EXPECT_THROW(static_cast<void>(fo4::forms::create_faction( plugin, std::nullopt, std::string_view{"A\0B", 3}, 0u)), fo4::forms::FactionError);
  EXPECT_EQ(plugin.header.next_form_id, 0x800u);
  EXPECT_TRUE(plugin.groups.empty());
}
}  // namespace sec_test_faction

namespace sec_test_eyes_bptd_rows {
using fo4::test::esm::ByteWriter;
namespace {
using Bytes = std::vector<std::byte>;
constexpr auto f32 = fo4::schema::ScalarStorage::f32;
constexpr auto u8 = fo4::schema::ScalarStorage::u8;
constexpr std::size_t kBodyPartNodeSize = 101;
Bytes u8_bytes(std::uint8_t value) { return Bytes{std::byte{value}}; }
Bytes f32_bytes(float value) {
  ByteWriter out;
  out.f32(value);
  return out.bytes;
}
Bytes text_bytes(std::string_view text) {
  Bytes bytes;
  for (const char ch : text) bytes.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  bytes.push_back(std::byte{0});
  return bytes;
}
Bytes body_part_node(std::uint8_t part_type, float cut_min) {
  Bytes out(kBodyPartNodeSize, std::byte{0});
  out[65] = std::byte{part_type};
  std::memcpy(out.data() + 28, &cut_min, sizeof(cut_min));
  return out;
}
void write_header(ByteWriter& out) {
  fo4::test::esm::write_tes4(out, {"Fallout4.esm"}, 2, 0x900, 1.0f, 0);
}
void write_grouped_record(ByteWriter& out, std::string_view signature, std::uint32_t local_id, std::initializer_list<std::pair<std::string_view, Bytes>> subs) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, 0x01000000u | local_id);
  for (const auto& sub : subs) fo4::test::write_subrecord(out, sub.first, sub.second);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
std::vector<std::byte> make_plugin() {
  ByteWriter out;
  write_header(out);
  write_grouped_record(out, "EYES", 0x0E10, {{"EDID", text_bytes("TestEyes")}, {"ICON", text_bytes("Textures\\Eyes\\Test.dds")}, {"DATA", u8_bytes(0x05)}});
  write_grouped_record(out, "BPTD", 0x0E20, {{"EDID", text_bytes("TestBodyParts")}, {"BPND", body_part_node(1, 1.5f)}, {"BPND", body_part_node(2, 2.5f)}});
  return out.bytes;
}
Bytes sub_bytes(const fo4::Plugin& plugin, std::string_view key, std::string_view subrecord, std::size_t occurrence = 0) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return {};
  }
  std::size_t seen = 0;
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() != subrecord) continue;
    if (seen++ == occurrence) return sub.data;
  }
  return {};
}
std::optional<fo4::schema::ScalarFieldDescriptor> scalar_row(std::string_view record, std::string_view path) {
  const auto found = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string(record), path);
  if (!found.has_value()) ADD_FAILURE() << path;
  return found;
}
Bytes field_bytes(const fo4::Plugin& plugin, std::string_view key, std::string_view record, std::string_view path, std::size_t occurrence = 0) {
  const auto field = scalar_row(record, path);
  if (!field.has_value()) return {};
  const auto data = sub_bytes(plugin, key, field->scalar.subrecord.to_string(), occurrence);
  if (data.empty()) return {};
  const auto bytes = fo4::schema::scalar_field_bytes(data, field->scalar);
  return Bytes(bytes.begin(), bytes.end());
}
std::vector<std::string> duplicate_scalar_paths(const fo4::Plugin& plugin) {
  std::vector<std::string> duplicates;
  for (const auto& issue : fo4::schema::preflight_plugin(plugin)) { if (issue.code == "duplicate_scalar_subrecord") duplicates.push_back(issue.path); }
  return duplicates;
}
TEST(EyesBptdRows, DeclaresEyesFlagsAndBodyPartNodeRows) {
  const auto flags = scalar_row("EYES", "EYES\\Flags");
  ASSERT_TRUE(flags.has_value());
  EXPECT_EQ(flags->scalar.subrecord, fo4::Signature::from_string("DATA"));
  EXPECT_EQ(flags->scalar.storage, u8);
  EXPECT_EQ(flags->scalar.presentation, fo4::schema::ScalarPresentation::flags);
  EXPECT_EQ(flags->scalar.names.size(), 8u);
  EXPECT_EQ(fo4::schema::scalar_value_name(flags->scalar, 2), std::string_view("Not Male"));
  EXPECT_EQ(fo4::schema::scalar_value_name(flags->scalar, 128), std::string_view("Unknown 8"));
  const auto cut_min = scalar_row("BPTD", "BPTD\\CutMin");
  ASSERT_TRUE(cut_min.has_value());
  EXPECT_EQ(cut_min->scalar.subrecord, fo4::Signature::from_string("BPND"));
  EXPECT_EQ(cut_min->scalar.storage, f32);
  EXPECT_EQ(cut_min->scalar.offset, 28u);
  EXPECT_TRUE(cut_min->scalar.address.repeated);
  const auto part_type = scalar_row("BPTD", "BPTD\\PartType");
  ASSERT_TRUE(part_type.has_value());
  EXPECT_EQ(part_type->scalar.storage, u8);
  EXPECT_EQ(part_type->scalar.offset, 65u);
  EXPECT_EQ(part_type->scalar.presentation, fo4::schema::ScalarPresentation::enumeration);
  EXPECT_EQ(fo4::schema::scalar_value_name(part_type->scalar, 25), std::string_view("Face Target Source"));
  EXPECT_FALSE(fo4::schema::scalar_value_name(part_type->scalar, 26).has_value());
  const auto flags_on_node = scalar_row("BPTD", "BPTD\\Flags");
  ASSERT_TRUE(flags_on_node.has_value());
  EXPECT_EQ(flags_on_node->scalar.offset, 64u);
  EXPECT_EQ(flags_on_node->scalar.names.size(), 8u);
  const auto on_cripple = scalar_row("BPTD", "BPTD\\OnCrippleDebrisScale");
  ASSERT_TRUE(on_cripple.has_value());
  EXPECT_EQ(on_cripple->scalar.offset, 95u);
  EXPECT_EQ(on_cripple->scalar.storage, f32);
}
TEST(EyesBptdRows, ReadsFlagsAndBodyPartNodeScalars) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto eyes = "000E10:Patch.esp";
  const auto body = "000E20:Patch.esp";
  EXPECT_EQ(field_bytes(plugin, eyes, "EYES", "EYES\\Flags"), u8_bytes(0x05));
  EXPECT_EQ(field_bytes(plugin, body, "BPTD", "BPTD\\CutMin"), f32_bytes(1.5f));
  EXPECT_EQ(field_bytes(plugin, body, "BPTD", "BPTD\\CutMin", 1), f32_bytes(2.5f));
  EXPECT_EQ(field_bytes(plugin, body, "BPTD", "BPTD\\PartType"), u8_bytes(1));
  EXPECT_EQ(field_bytes(plugin, body, "BPTD", "BPTD\\PartType", 1), u8_bytes(2));
  EXPECT_EQ(field_bytes(plugin, body, "BPTD", "BPTD\\Flags"), u8_bytes(0));
}
TEST(EyesBptdRows, CountsRepeatedBodyPartNodes) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto body = fo4::FormKey::parse("000E20:Patch.esp");
  const auto cut_min = scalar_row("BPTD", "BPTD\\CutMin");
  const auto eyes_flags = scalar_row("EYES", "EYES\\Flags");
  ASSERT_TRUE(cut_min.has_value());
  ASSERT_TRUE(eyes_flags.has_value());
  const auto nodes = fo4::record_field_count(plugin, body, *cut_min);
  ASSERT_TRUE(nodes.has_value());
  EXPECT_EQ(*nodes, 2u);
  const auto flags = fo4::record_field_count(plugin, fo4::FormKey::parse("000E10:Patch.esp"), *eyes_flags);
  ASSERT_TRUE(flags.has_value());
  EXPECT_EQ(*flags, 1u);
  EXPECT_TRUE(duplicate_scalar_paths(plugin).empty());
}
TEST(EyesBptdRows, WritesScalarsThenRereads) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto eyes_key = fo4::FormKey::parse("000E10:Patch.esp");
  const auto body_key = fo4::FormKey::parse("000E20:Patch.esp");
  const auto eyes_flags = scalar_row("EYES", "EYES\\Flags");
  const auto cut_min = scalar_row("BPTD", "BPTD\\CutMin");
  const auto part_type = scalar_row("BPTD", "BPTD\\PartType");
  ASSERT_TRUE(eyes_flags.has_value());
  ASSERT_TRUE(cut_min.has_value());
  ASSERT_TRUE(part_type.has_value());
  EXPECT_EQ(fo4::set_record_scalar(plugin, eyes_key, *eyes_flags, "7"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, body_key, *cut_min, 1, "4.25"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, body_key, *part_type, 0, "25"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, body_key, *cut_min, 2, "1.0"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, body_key, *cut_min, 1, "4.25"), fo4::ScalarMutationStatus::unchanged);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(field_bytes(reread, "000E10:Patch.esp", "EYES", "EYES\\Flags"), u8_bytes(7));
  EXPECT_EQ(sub_bytes(reread, "000E10:Patch.esp", "ICON"), text_bytes("Textures\\Eyes\\Test.dds"));
  EXPECT_EQ(field_bytes(reread, "000E20:Patch.esp", "BPTD", "BPTD\\CutMin"), f32_bytes(1.5f));
  EXPECT_EQ(field_bytes(reread, "000E20:Patch.esp", "BPTD", "BPTD\\CutMin", 1), f32_bytes(4.25f));
  EXPECT_EQ(field_bytes(reread, "000E20:Patch.esp", "BPTD", "BPTD\\PartType"), u8_bytes(25));
  EXPECT_EQ(field_bytes(reread, "000E20:Patch.esp", "BPTD", "BPTD\\PartType", 1), u8_bytes(2));
  EXPECT_EQ(sub_bytes(reread, "000E20:Patch.esp", "BPND", 1).size(), kBodyPartNodeSize);
  EXPECT_TRUE(duplicate_scalar_paths(reread).empty());
}
TEST(EyesBptdRows, RefusesBodyPartNodeOfTheWrongSize) {
  ByteWriter out;
  write_header(out);
  write_grouped_record(out, "BPTD", 0x0E30, {{"EDID", text_bytes("ShortBodyParts")}, {"BPND", Bytes(kBodyPartNodeSize - 1, std::byte{0})}});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto cut_min = scalar_row("BPTD", "BPTD\\CutMin");
  ASSERT_TRUE(cut_min.has_value());
  EXPECT_TRUE(field_bytes(plugin, "000E30:Patch.esp", "BPTD", "BPTD\\CutMin").empty());
  EXPECT_EQ(sub_bytes(plugin, "000E30:Patch.esp", "BPND"), Bytes(kBodyPartNodeSize - 1, std::byte{0}));
}
TEST(EyesBptdRows, StringRowsUseSingleBackslashNames) {
  const auto part_node = scalar_row("BPTD", "BPTD\\PartNode");
  ASSERT_TRUE(part_node.has_value());
  EXPECT_EQ(part_node->scalar.subrecord, fo4::Signature::from_string("BPNN"));
  EXPECT_EQ(part_node->scalar.storage, fo4::schema::ScalarStorage::zstring);
  EXPECT_TRUE(part_node->scalar.address.repeated);
  EXPECT_FALSE(fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("BPTD"), "BPTD\\\\PartNode") .has_value());
  const auto hit_end = scalar_row("BPTD", "BPTD\\HitReactionEnd");
  ASSERT_TRUE(hit_end.has_value());
  EXPECT_EQ(hit_end->scalar.subrecord, fo4::Signature::from_string("FNAM"));
  EXPECT_EQ(hit_end->scalar.storage, fo4::schema::ScalarStorage::zstring);
  ByteWriter out;
  write_header(out);
  write_grouped_record(out, "BPTD", 0x0E40, {{"EDID", text_bytes("StringBodyParts")}, {"BPND", body_part_node(1, 1.0f)}, {"BPNN", text_bytes("OldNode")},
                        {"FNAM", text_bytes("OldEnd")}});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000E40:Patch.esp");
  EXPECT_EQ(fo4::set_record_string(plugin, key, "BPTD\\PartNode", 0, "NPC_Head"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key, "BPTD\\HitReactionEnd", 0, "Recoil_End"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key, "BPTD\\PartNode", 1, "Missing"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(sub_bytes(reread, "000E40:Patch.esp", "BPNN"), text_bytes("NPC_Head"));
  EXPECT_EQ(sub_bytes(reread, "000E40:Patch.esp", "FNAM"), text_bytes("Recoil_End"));
}
}  // namespace
}  // namespace sec_test_eyes_bptd_rows

namespace sec_test_race_data_links {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes;
namespace {
constexpr auto k_race = "RACE";
constexpr auto k_key = "000800:Patch.esp";
struct LinkRow {
  std::string_view path;
  std::size_t offset;
  std::string_view target;
};
constexpr LinkRow k_link_rows[] = {
    {"RACE\\SeverableExplosion", 146, "EXPL"}, {"RACE\\SeverableDebris", 150, "DEBR"}, {"RACE\\SeverableImpactDataSet", 154, "IPDS"},
    {"RACE\\ExplodableExplosion", 158, "EXPL"}, {"RACE\\ExplodableDebris", 162, "DEBR"}, {"RACE\\ExplodableImpactDataSet", 166, "IPDS"},
    {"RACE\\OnCrippleExplosion", 176, "EXPL"}, {"RACE\\OnCrippleDebris", 180, "DEBR"}, {"RACE\\OnCrippleImpactDataSet", 184, "IPDS"},
    {"RACE\\ExplodableSubsegmentExplosion", 188, "EXPL"}, };
constexpr std::uint32_t raw_id(std::uint32_t local_id) { return 0x02000000u | local_id; }
void put(Bytes& data, std::size_t offset, const Bytes& value) { std::copy(value.begin(), value.end(), data.begin() + static_cast<std::ptrdiff_t>(offset)); }
std::uint32_t raw_at(const Bytes& data, std::size_t offset) {
  std::uint32_t value = 0;
  std::memcpy(&value, data.data() + offset, sizeof(value));
  return value;
}
Bytes race_data(std::size_t size) {
  Bytes data(200, std::byte{0});
  put(data, 32, u32_bytes(4));
  for (const auto& row : k_link_rows) { put(data, row.offset, u32_bytes(0x01000A20u + static_cast<std::uint32_t>(row.offset))); }
  data.resize(size);
  return data;
}
Bytes race_plugin(std::uint16_t form_version, const Bytes& data) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 2, 0x900, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, k_race, 0);
  const auto record = fo4::test::begin_record(out, k_race, 0, raw_id(0x0800), form_version);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Legacy\0", 7});
  fo4::test::write_subrecord(out, "DATA", data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
fo4::schema::FormLinkFieldDescriptor row(std::string_view path) {
  const auto descriptor = fo4::schema::formlink_field_descriptor( fo4::Signature::from_string(k_race), path);
  EXPECT_TRUE(descriptor.has_value()) << path;
  return descriptor.value_or(fo4::schema::FormLinkFieldDescriptor{});
}
Bytes data_of(const fo4::Plugin& plugin) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_key));
  if (record == nullptr) return {};
  for (const auto& sub : record->subrecords) { if (sub.signature == fo4::Signature::from_string("DATA")) return sub.data; }
  return {};
}
bool resolvable(const fo4::Plugin& plugin, std::string_view path) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_key));
  if (record == nullptr) return false;
  const auto field = row(path);
  return fo4::schema::formlink_field_at( fo4::schema::formlink_fields(fo4::Signature::from_string(k_race)), *record, field.subrecord, 0, field.offset)
      .has_value();
}
std::vector<std::size_t> race_data_link_offsets(const fo4::Plugin& plugin) {
  std::vector<std::size_t> offsets;
  for (const auto& hit : fo4::collect_form_links(plugin)) {
    if (hit.subrecord != fo4::Signature::from_string("DATA")) continue;
    offsets.push_back(hit.offset);
  }
  std::sort(offsets.begin(), offsets.end());
  return offsets;
}
const auto k_target = fo4::FormKey::parse("000A20:Objects.esp");
}  // namespace
TEST(RaceDataLinks, RowsMatchXEditOffsetsTargetsAndVersionGate) {
  for (const auto& expected : k_link_rows) {
    SCOPED_TRACE(expected.path);
    const auto field = row(expected.path);
    EXPECT_EQ(field.subrecord, fo4::Signature::from_string("DATA"));
    EXPECT_EQ(field.offset, expected.offset);
    EXPECT_TRUE(field.nullable);
    EXPECT_EQ(field.payload_sizes[0], 200u);
    EXPECT_EQ(field.payload_sizes[1], 0u);
    EXPECT_EQ(field.min_form_version, 124);
    EXPECT_EQ(field.max_form_version, 0);
    const auto targets = fo4::schema::formlink_field_targets(field);
    ASSERT_EQ(targets.size(), 1u);
    EXPECT_EQ(targets[0], fo4::Signature::from_string(expected.target));
  }
  const auto severity = row("RACE\\SeverableExplosion");
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(severity, fo4::Signature::from_string("EXPL")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(severity, fo4::Signature::from_string("ARMO")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(severity, fo4::Signature::from_string("DEBR")));
}
TEST(RaceDataLinks, EveryDataLinkOffsetIsClaimedExactlyOnce) {
  auto plugin = fo4::read_plugin(race_plugin(131, race_data(200)), "Patch.esp");
  const auto offsets = race_data_link_offsets(plugin);
  std::vector<std::size_t> expected;
  for (const auto& link : k_link_rows) expected.push_back(link.offset);
  std::sort(expected.begin(), expected.end());
  EXPECT_EQ(offsets, expected);
}
TEST(RaceDataLinks, LinksAreHiddenBelowTheFormVersionGate) {
  for (const auto version : {std::uint16_t{109}, std::uint16_t{123}}) {
    auto plugin = fo4::read_plugin(race_plugin(version, race_data(196)), "Patch.esp");
    const auto before = data_of(plugin);
    for (const auto& expected : k_link_rows) {
      SCOPED_TRACE(expected.path);
      EXPECT_FALSE(resolvable(plugin, expected.path));
      EXPECT_EQ(fo4::set_record_formlink_field(plugin, fo4::FormKey::parse(k_key), row(expected.path), k_target),
                fo4::FormLinkFieldMutationStatus::subrecord_missing);
    }
    EXPECT_EQ(data_of(plugin), before);
  }
  auto plugin = fo4::read_plugin(race_plugin(124, race_data(200)), "Patch.esp");
  for (const auto& expected : k_link_rows) {
    SCOPED_TRACE(expected.path);
    EXPECT_TRUE(resolvable(plugin, expected.path));
  }
}
TEST(RaceDataLinks, WritesEveryDataLinkThenRereads) {
  auto plugin = fo4::read_plugin(race_plugin(131, race_data(200)), "Patch.esp");
  for (const auto& expected : k_link_rows) {
    SCOPED_TRACE(expected.path);
    EXPECT_EQ(fo4::set_record_formlink_field(plugin, fo4::FormKey::parse(k_key), row(expected.path), k_target), fo4::FormLinkFieldMutationStatus::updated);
    EXPECT_EQ(fo4::set_record_formlink_field(plugin, fo4::FormKey::parse(k_key), row(expected.path), k_target), fo4::FormLinkFieldMutationStatus::unchanged);
  }
  auto expected = race_data(200);
  for (const auto& link : k_link_rows) put(expected, link.offset, u32_bytes(0x01000A20u));
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(data_of(reread), expected);
  EXPECT_EQ(raw_at(data_of(reread), 146), 0x01000A20u);
  EXPECT_EQ(raw_at(data_of(reread), 188), 0x01000A20u);
  const auto null_key = fo4::FormKey{};
  EXPECT_EQ(fo4::set_record_formlink_field(reread, fo4::FormKey::parse(k_key), row("RACE\\OnCrippleDebris"), null_key),
            fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(raw_at(data_of(reread), 180), 0u);
  EXPECT_EQ(raw_at(data_of(reread), 184), 0x01000A20u);
}
TEST(RaceDataLinks, OlderLayoutsPlaceTheFormIdsByFormVersion) {
  struct Layout {
    std::uint16_t version;
    std::size_t size;
    std::vector<std::size_t> offsets;
  };
  const Layout layouts[] = {
      {82, 126, {}},
      {83, 162, {138, 142, 146, 150, 154, 158}},
      {89, 150, {126, 130, 134, 138, 142, 146}},
      {108, 176, {126, 130, 134, 138, 142, 146, 156, 160, 164}},
      {109, 192, {142, 146, 150, 154, 158, 162, 172, 176, 180}},
  };
  for (const auto& layout : layouts) {
    SCOPED_TRACE(layout.version);
    Bytes data(layout.size, std::byte{0});
    for (const auto offset : layout.offsets) put(data, offset, u32_bytes(0x01000A20u));
    const auto plugin = fo4::read_plugin(race_plugin(layout.version, data), "Patch.esp");
    EXPECT_EQ(race_data_link_offsets(plugin), layout.offsets);
  }
}
TEST(RaceDataLinks, RefusesAnUnexpectedDataPayloadSize) {
  auto plugin = fo4::read_plugin(race_plugin(131, race_data(196)), "Patch.esp");
  const auto before = data_of(plugin);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, fo4::FormKey::parse(k_key), row("RACE\\SeverableExplosion"), k_target), fo4::schema::FormLinkFieldError);
  EXPECT_EQ(data_of(plugin), before);
}
}  // namespace sec_test_race_data_links
