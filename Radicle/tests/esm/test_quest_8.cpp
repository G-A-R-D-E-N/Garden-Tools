#include "esm_test_helpers.hpp"
#include "fo4/forms/quest.hpp"
#include "quest_structure_fixture.hpp"
#include <variant>

namespace sec_test_quest_alias_remaining_fills {
namespace {
void write_u32_subrecord(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t value) {
  fo4::test::ByteWriter data;
  data.u32(value);
  fo4::test::write_subrecord(out, signature, data.bytes);
}
std::vector<std::byte> empty_quest_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Master.esm"}, 1, 0x900, 1.0f, 0, 131);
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
fo4::forms::QuestAliasCreation location_alias(std::uint32_t id) {
  fo4::forms::QuestAliasCreation creation;
  creation.kind = fo4::forms::QuestAliasKind::location;
  creation.id = id;
  creation.flags = 0u;
  return creation;
}
std::uint32_t raw_u32(const fo4::Subrecord& subrecord) {
  EXPECT_EQ(subrecord.data.size(), 4u);
  if (subrecord.data.size() != 4) return 0;
  std::uint32_t value = 0;
  std::memcpy(&value, subrecord.data.data(), sizeof(value));
  return value;
}
std::int16_t raw_i16(const fo4::Subrecord& subrecord, std::size_t offset) {
  EXPECT_GE(subrecord.data.size(), offset + 2);
  if (subrecord.data.size() < offset + 2) return 0;
  std::int16_t value = 0;
  std::memcpy(&value, subrecord.data.data() + offset, sizeof(value));
  return value;
}
std::uint16_t raw_u16(const fo4::Subrecord& subrecord, std::size_t offset) {
  EXPECT_GE(subrecord.data.size(), offset + 2);
  if (subrecord.data.size() < offset + 2) return 0;
  std::uint16_t value = 0;
  std::memcpy(&value, subrecord.data.data() + offset, sizeof(value));
  return value;
}
fo4::Subrecord u32_subrecord(std::string_view signature, std::uint32_t value) {
  fo4::Subrecord result;
  result.signature = fo4::Signature::from_string(signature);
  result.data.resize(4);
  std::memcpy(result.data.data(), &value, sizeof(value));
  return result;
}
}
TEST(QuestAliasRemainingFills, CreateReferenceRoundTripsMasterObjectAndALCA) {
  auto plugin = fo4::read_plugin(empty_quest_plugin(), "Patch.esp");
  const auto quest = fo4::FormKey::parse("000800:Patch.esp");
  auto creation = reference_alias(1);
  creation.fill = fo4::forms::QuestCreateReferenceFill{
      .object = fo4::FormKey::parse("000123:Master.esm"), .alias = -2, .create_mode = 0x8000u, .level = 2, };
  fo4::forms::add_quest_alias(plugin, quest, creation);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto aliases = fo4::forms::decode_quest_aliases(reread, quest);
  ASSERT_EQ(aliases.aliases.size(), 1u);
  const auto* fill = std::get_if<fo4::forms::QuestCreateReferenceFill>( &aliases.aliases[0].fill);
  ASSERT_NE(fill, nullptr);
  EXPECT_EQ(fill->object, std::optional<fo4::FormKey>{
                              fo4::FormKey::parse("000123:Master.esm")});
  EXPECT_EQ(fill->alias, -2);
  EXPECT_EQ(fill->create_mode, 0x8000u);
  EXPECT_EQ(fill->level, 2u);
  const auto& raw = aliases.aliases[0].subrecords;
  ASSERT_EQ(raw.size(), 7u);
  EXPECT_EQ(raw[3].signature.to_string(), "ALCO");
  EXPECT_EQ(raw_u32(raw[3]), 0x00000123u);
  EXPECT_EQ(raw[4].signature.to_string(), "ALCA");
  EXPECT_EQ(raw_i16(raw[4], 0), -2);
  EXPECT_EQ(raw_u16(raw[4], 2), 0x8000u);
  EXPECT_EQ(raw[5].signature.to_string(), "ALCL");
  EXPECT_EQ(raw_u32(raw[5]), 2u);
  EXPECT_EQ(raw[6].signature.to_string(), "ALED");
}
TEST(QuestAliasRemainingFills, CreateReferenceRoundTripsTheNoneLevel) {
  auto plugin = fo4::read_plugin(empty_quest_plugin(), "Patch.esp");
  const auto quest = fo4::FormKey::parse("000800:Patch.esp");
  auto creation = reference_alias(1);
  creation.fill = fo4::forms::QuestCreateReferenceFill{
      .object = std::nullopt, .alias = 0, .create_mode = 0, .level = 4, };
  fo4::forms::add_quest_alias(plugin, quest, creation);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto aliases = fo4::forms::decode_quest_aliases(reread, quest);
  ASSERT_EQ(aliases.aliases.size(), 1u);
  const auto* fill = std::get_if<fo4::forms::QuestCreateReferenceFill>(&aliases.aliases[0].fill);
  ASSERT_NE(fill, nullptr);
  EXPECT_EQ(fill->level, 4u);
}
TEST(QuestAliasRemainingFills, MatchingReferenceSelectorsRoundTripDistinctly) {
  auto plugin = fo4::read_plugin(empty_quest_plugin(), "Patch.esp");
  const auto quest = fo4::FormKey::parse("000800:Patch.esp");
  auto near = reference_alias(1);
  near.fill = fo4::forms::QuestFindMatchingReferenceFill{
      fo4::forms::QuestMatchingReferenceNearAlias{.alias = -3, .type = 1}};
  fo4::forms::add_quest_alias(plugin, quest, near);
  auto event = reference_alias(2);
  event.fill = fo4::forms::QuestFindMatchingReferenceFill{
      fo4::forms::QuestMatchingReferenceEvent{.event = 17, .data = 4}};
  fo4::forms::add_quest_alias(plugin, quest, event);
  auto closest = reference_alias(3);
  closest.fill = fo4::forms::QuestFindMatchingReferenceFill{
      fo4::forms::QuestMatchingReferenceClosest{.alias = 1}};
  fo4::forms::add_quest_alias(plugin, quest, closest);
  const auto aliases = fo4::forms::decode_quest_aliases(plugin, quest);
  ASSERT_EQ(aliases.aliases.size(), 3u);
  const auto* near_fill = std::get_if<fo4::forms::QuestFindMatchingReferenceFill>( &aliases.aliases[0].fill);
  ASSERT_NE(near_fill, nullptr);
  const auto* near_selector = std::get_if<fo4::forms::QuestMatchingReferenceNearAlias>(&near_fill->selector);
  ASSERT_NE(near_selector, nullptr);
  EXPECT_EQ(near_selector->alias, -3);
  EXPECT_EQ(near_selector->type, 1u);
  const auto* event_fill = std::get_if<fo4::forms::QuestFindMatchingReferenceFill>( &aliases.aliases[1].fill);
  ASSERT_NE(event_fill, nullptr);
  const auto* event_selector = std::get_if<fo4::forms::QuestMatchingReferenceEvent>(&event_fill->selector);
  ASSERT_NE(event_selector, nullptr);
  EXPECT_EQ(event_selector->event, 17u);
  EXPECT_EQ(event_selector->data, 4u);
  const auto* closest_fill = std::get_if<fo4::forms::QuestFindMatchingReferenceFill>( &aliases.aliases[2].fill);
  ASSERT_NE(closest_fill, nullptr);
  const auto* closest_selector = std::get_if<fo4::forms::QuestMatchingReferenceClosest>(&closest_fill->selector);
  ASSERT_NE(closest_selector, nullptr);
  EXPECT_EQ(closest_selector->alias, 1);
}
TEST(QuestAliasRemainingFills, MatchingLocationAndPostClosestAliasRoundTripInOrder) {
  auto plugin = fo4::read_plugin(empty_quest_plugin(), "Patch.esp");
  const auto quest = fo4::FormKey::parse("000800:Patch.esp");
  auto creation = location_alias(1);
  creation.fill = fo4::forms::QuestFindMatchingLocationFill{.event = 9, .data = 2};
  creation.closest_to_alias = -5;
  fo4::forms::add_quest_alias(plugin, quest, creation);
  const auto aliases = fo4::forms::decode_quest_aliases(plugin, quest);
  ASSERT_EQ(aliases.aliases.size(), 1u);
  const auto* fill = std::get_if<fo4::forms::QuestFindMatchingLocationFill>( &aliases.aliases[0].fill);
  ASSERT_NE(fill, nullptr);
  EXPECT_EQ(fill->event, 9u);
  EXPECT_EQ(fill->data, 2u);
  EXPECT_EQ(aliases.aliases[0].closest_to_alias, std::optional<std::int32_t>{-5});
  const auto& raw = aliases.aliases[0].subrecords;
  ASSERT_EQ(raw.size(), 6u);
  EXPECT_EQ(raw[2].signature.to_string(), "ALFE");
  EXPECT_EQ(raw[3].signature.to_string(), "ALFD");
  EXPECT_EQ(raw[4].signature.to_string(), "ALCC");
  EXPECT_EQ(raw[5].signature.to_string(), "ALED");
}
TEST(QuestAliasRemainingFills, RejectsInvalidAuthoredEnumsAndMixedMatchingSelector) {
  auto plugin = fo4::read_plugin(empty_quest_plugin(), "Patch.esp");
  auto create = reference_alias(1);
  create.fill = fo4::forms::QuestCreateReferenceFill{
      .object = std::nullopt, .alias = 0, .create_mode = 7, .level = 0, };
  EXPECT_THROW( static_cast<void>(fo4::forms::encode_quest_alias(plugin, create)), fo4::forms::QuestError);
  create.fill = fo4::forms::QuestCreateReferenceFill{
      .object = std::nullopt, .alias = 0, .create_mode = 0, .level = 5, };
  EXPECT_THROW( static_cast<void>(fo4::forms::encode_quest_alias(plugin, create)), fo4::forms::QuestError);
  auto near = reference_alias(1);
  near.fill = fo4::forms::QuestFindMatchingReferenceFill{
      fo4::forms::QuestMatchingReferenceNearAlias{.alias = 0, .type = 2}};
  EXPECT_THROW( static_cast<void>(fo4::forms::encode_quest_alias(plugin, near)), fo4::forms::QuestError);
  const auto quest = fo4::FormKey::parse("000800:Patch.esp");
  auto valid = reference_alias(1);
  valid.fill = fo4::forms::QuestFindMatchingReferenceFill{
      fo4::forms::QuestMatchingReferenceNearAlias{.alias = 0, .type = 0}};
  fo4::forms::add_quest_alias(plugin, quest, valid);
  auto* record = const_cast<fo4::Record*>(fo4::find_record(plugin, quest));
  ASSERT_NE(record, nullptr);
  const auto aled = std::find_if( record->subrecords.begin(), record->subrecords.end(), [](const auto& subrecord) {
        return subrecord.signature == fo4::Signature::from_string("ALED");
      });
  ASSERT_NE(aled, record->subrecords.end());
  record->subrecords.insert(aled, u32_subrecord("ALFE", 3));
  record->subrecords.insert( std::find_if(record->subrecords.begin(), record->subrecords.end(), [](const auto& subrecord) {
        return subrecord.signature == fo4::Signature::from_string("ALED");
      }), u32_subrecord("ALFD", 4));
  EXPECT_THROW( static_cast<void>(fo4::forms::decode_quest_aliases(plugin, quest)), fo4::forms::QuestError);
}
}  // namespace sec_test_quest_alias_remaining_fills

namespace sec_test_quest_aliases {
namespace {
void write_u32_subrecord(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t value) {
  fo4::test::ByteWriter data;
  data.u32(value);
  fo4::test::write_subrecord(out, signature, data.bytes);
}
void write_i32_subrecord(fo4::test::ByteWriter& out, std::string_view signature, std::int32_t value) {
  std::vector<std::byte> data(sizeof(value));
  std::memcpy(data.data(), &value, sizeof(value));
  fo4::test::write_subrecord(out, signature, data);
}
std::vector<std::byte> quest_plugin(bool missing_reference_end = false, bool orphan_end = false, bool malformed_collection_count = false) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 2, 0x900, 1.0f, 0, 131);
  const auto group = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x00000800, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"AliasQuest\0", 11});
  write_u32_subrecord(out, "ANAM", 10);
  write_u32_subrecord(out, "ALST", 1);
  fo4::test::write_subrecord(out, "ALID", std::string_view{"ReferenceOne\0", 13});
  write_u32_subrecord(out, "FNAM", 0x12);
  write_i32_subrecord(out, "ALFI", -1);
  const std::vector<std::byte> unknown{
      std::byte{0x11}, std::byte{0x22}, std::byte{0x33}};
  fo4::test::write_subrecord(out, "ZZZZ", unknown);
  if (!missing_reference_end) {
    fo4::test::write_subrecord(out, "ALED", std::vector<std::byte>{});
  }
  write_u32_subrecord(out, "ALLS", 2);
  fo4::test::write_subrecord(out, "ALID", std::string_view{"LocationTwo\0", 12});
  write_u32_subrecord(out, "FNAM", 0x34);
  fo4::test::write_subrecord(out, "ALED", std::vector<std::byte>{});
  write_u32_subrecord(out, "ALCS", 3);
  if (malformed_collection_count) {
    const std::vector<std::byte> malformed{std::byte{1}, std::byte{2}};
    fo4::test::write_subrecord(out, "ALMI", malformed);
  } else {
    const std::vector<std::byte> max_fill{std::byte{5}};
    fo4::test::write_subrecord(out, "ALMI", max_fill);
  }
  write_u32_subrecord(out, "ALST", 3);
  fo4::test::write_subrecord(out, "ALED", std::vector<std::byte>{});
  if (orphan_end) {
    fo4::test::write_subrecord(out, "ALED", std::vector<std::byte>{});
  }
  fo4::test::end_record(out, quest);
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::uint32_t raw_u32(const fo4::Subrecord& subrecord) {
  EXPECT_EQ(subrecord.data.size(), 4u);
  if (subrecord.data.size() != 4) return 0;
  std::uint32_t value = 0;
  std::memcpy(&value, subrecord.data.data(), sizeof(value));
  return value;
}
}
TEST(QuestAliases, PreservesMixedAliasVariantsAndRepeatedBoundaries) {
  auto plugin = fo4::read_plugin(quest_plugin(), "Quest.esp");
  const auto quest = fo4::FormKey::parse("000800:Quest.esp");
  const auto aliases = fo4::forms::decode_quest_aliases(plugin, quest);
  EXPECT_EQ(aliases.next_alias_id, 10u);
  ASSERT_EQ(aliases.aliases.size(), 3u);
  const auto& reference = aliases.aliases[0];
  EXPECT_EQ(reference.kind, fo4::forms::QuestAliasKind::reference);
  EXPECT_EQ(reference.id, 1u);
  EXPECT_EQ(reference.name, std::optional<std::string>{"ReferenceOne"});
  EXPECT_EQ(reference.flags, std::optional<std::uint32_t>{0x12});
  EXPECT_EQ(reference.force_into_alias, std::optional<std::int32_t>{-1});
  EXPECT_TRUE(reference.collection_entries.empty());
  ASSERT_EQ(reference.subrecords.size(), 6u);
  EXPECT_EQ(reference.subrecords[0].signature.to_string(), "ALST");
  EXPECT_EQ(reference.subrecords[1].signature.to_string(), "ALID");
  EXPECT_EQ(reference.subrecords[2].signature.to_string(), "FNAM");
  EXPECT_EQ(reference.subrecords[3].signature.to_string(), "ALFI");
  EXPECT_EQ(reference.subrecords[4].signature.to_string(), "ZZZZ");
  EXPECT_EQ(reference.subrecords[4].data, (std::vector<std::byte>{std::byte{0x11}, std::byte{0x22}, std::byte{0x33}}));
  EXPECT_EQ(reference.subrecords[5].signature.to_string(), "ALED");
  const auto& location = aliases.aliases[1];
  EXPECT_EQ(location.kind, fo4::forms::QuestAliasKind::location);
  EXPECT_EQ(location.id, 2u);
  EXPECT_EQ(location.name, std::optional<std::string>{"LocationTwo"});
  EXPECT_EQ(location.flags, std::optional<std::uint32_t>{0x34});
  EXPECT_FALSE(location.force_into_alias.has_value());
  ASSERT_EQ(location.subrecords.size(), 4u);
  EXPECT_EQ(location.subrecords.front().signature.to_string(), "ALLS");
  EXPECT_EQ(location.subrecords.back().signature.to_string(), "ALED");
  const auto& collection = aliases.aliases[2];
  EXPECT_EQ(collection.kind, fo4::forms::QuestAliasKind::collection);
  EXPECT_EQ(collection.id, 3u);
  EXPECT_FALSE(collection.name.has_value());
  EXPECT_FALSE(collection.flags.has_value());
  ASSERT_EQ(collection.collection_entries.size(), 1u);
  EXPECT_EQ(collection.collection_entries[0].id, 3u);
  EXPECT_EQ(collection.collection_entries[0].max_initial_fill_count, std::optional<std::uint8_t>{5});
  ASSERT_EQ(collection.subrecords.size(), 4u);
  EXPECT_EQ(collection.subrecords[0].signature.to_string(), "ALCS");
  EXPECT_EQ(raw_u32(collection.subrecords[0]), 3u);
  EXPECT_EQ(collection.subrecords[1].signature.to_string(), "ALMI");
  ASSERT_EQ(collection.subrecords[1].data.size(), 1u);
  EXPECT_EQ(collection.subrecords[1].data[0], std::byte{5});
}
TEST(QuestAliases, MissingEndMarkerFailsClosedBeforeNextAlias) {
  auto plugin = fo4::read_plugin( quest_plugin(true, false, false), "Quest.esp");
  EXPECT_THROW( static_cast<void>(fo4::forms::decode_quest_aliases( plugin, fo4::FormKey::parse("000800:Quest.esp"))), fo4::forms::QuestError);
}
TEST(QuestAliases, OrphanEndMarkerFailsClosed) {
  auto plugin = fo4::read_plugin( quest_plugin(false, true, false), "Quest.esp");
  EXPECT_THROW( static_cast<void>(fo4::forms::decode_quest_aliases( plugin, fo4::FormKey::parse("000800:Quest.esp"))), fo4::forms::QuestError);
}
TEST(QuestAliases, MalformedCollectionALMIFailsClosed) {
  auto plugin = fo4::read_plugin( quest_plugin(false, false, true), "Quest.esp");
  EXPECT_THROW( static_cast<void>(fo4::forms::decode_quest_aliases( plugin, fo4::FormKey::parse("000800:Quest.esp"))), fo4::forms::QuestError);
}
TEST(QuestAliases, RequiresUniqueFourByteNextAliasId) {
  auto bytes = quest_plugin();
  auto plugin = fo4::read_plugin(bytes, "Quest.esp");
  auto* quest = const_cast<fo4::Record*>( fo4::find_record(plugin, fo4::FormKey::parse("000800:Quest.esp")));
  ASSERT_NE(quest, nullptr);
  quest->subrecords.push_back( fo4::Subrecord{fo4::Signature::from_string("ANAM"), std::vector<std::byte>(4, std::byte{0}), false});
  EXPECT_THROW( static_cast<void>(fo4::forms::decode_quest_aliases( plugin, fo4::FormKey::parse("000800:Quest.esp"))), fo4::forms::QuestError);
}
TEST(QuestAliases, RequiresReferenceNameAndReferenceLocationFlags) {
  auto plugin = fo4::read_plugin(quest_plugin(), "Quest.esp");
  auto* quest = const_cast<fo4::Record*>( fo4::find_record(plugin, fo4::FormKey::parse("000800:Quest.esp")));
  ASSERT_NE(quest, nullptr);
  for (auto it = quest->subrecords.begin(); it != quest->subrecords.end(); ++it) {
    if (it->signature == fo4::Signature::from_string("FNAM")) {
      quest->subrecords.erase(it);
      break;
    }
  }
  EXPECT_THROW( static_cast<void>(fo4::forms::decode_quest_aliases( plugin, fo4::FormKey::parse("000800:Quest.esp"))), fo4::forms::QuestError);
}
TEST(QuestAliases, DanglingFormLinkDegradesTheFieldNotTheQuest) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm"}, 2, 0x900, 1.0f, 0);
  const auto grup = fo4::test::begin_group(out, "QUST", 0);
  const auto rec = fo4::test::begin_record(out, "QUST", 0, 0x01000800);
  fo4::test::ByteWriter anam;
  anam.u32(1);
  fo4::test::write_subrecord(out, "ANAM", anam.bytes);
  fo4::test::ByteWriter alst;
  alst.u32(0);
  fo4::test::write_subrecord(out, "ALST", alst.bytes);
  fo4::test::write_subrecord(out, "ALID", std::string_view{"A\0", 2});
  fo4::test::ByteWriter fnam;
  fnam.u32(0);
  fo4::test::write_subrecord(out, "FNAM", fnam.bytes);
  fo4::test::ByteWriter alfr;
  alfr.u32(0x03000123);
  fo4::test::write_subrecord(out, "ALFR", alfr.bytes);
  fo4::test::write_subrecord(out, "ALED", std::string_view{"", 0});
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grup);
  auto plugin = fo4::read_plugin(out.bytes, "Dangling.esp");
  const auto key = fo4::FormKey::parse("000800:Dangling.esp");
  const auto decoded = fo4::forms::decode_quest_aliases(plugin, key);
  ASSERT_EQ(decoded.aliases.size(), 1u);
  const auto& alias = decoded.aliases[0];
  ASSERT_EQ(alias.unresolved_links.size(), 1u);
  EXPECT_EQ(alias.unresolved_links[0].to_string(), "ALFR");
  bool kept = false;
  for (const auto& sub : alias.subrecords) { if (sub.signature.to_string() == "ALFR") kept = true; }
  EXPECT_TRUE(kept);
}
}  // namespace sec_test_quest_aliases

namespace sec_test_quest_alias_formlinks {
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
fo4::forms::QuestAliasCreation base_reference() {
  return {
      .kind = fo4::forms::QuestAliasKind::reference, .id = 7, .name = std::string_view{"RefSeven"}, .flags = 0x12u, .force_into_alias = std::nullopt,
      .max_initial_fill_count = std::nullopt, .closest_to_alias = std::nullopt, .fill = std::monostate{}, .keywords = {}, .items = {}, .linked_aliases = {},
      .spells = {}, .factions = {}, .packages = {}, .spectator_override = {}, .observe_dead_body_override = {}, .guard_warn_override = {},
      .combat_override = {}, .display_name = {}, .forced_voice = {}, .death_item = {}, .voice_types = {}, .conditions = {}, .collection_entries = {}, };
}
}
TEST(QuestAliasFormLinks, EmitsRemainingMembersInRecordOrder) {
  auto plugin = fo4::read_plugin(plugin_with_master(), "Patch.esp");
  auto creation = base_reference();
  creation.keywords = {fo4::FormKey::parse("000111:Master.esm")};
  creation.spectator_override = fo4::FormKey::parse("000122:Master.esm");
  creation.linked_aliases = {{fo4::FormKey::parse("000111:Master.esm"), 4}};
  creation.display_name = fo4::FormKey::parse("000133:Master.esm");
  creation.spells = {fo4::FormKey::parse("000144:Master.esm")};
  creation.voice_types = fo4::FormKey::parse("000155:Master.esm");
  const auto alias = fo4::forms::encode_quest_alias(plugin, creation);
  std::vector<std::string> names;
  for (const auto& sub : alias.subrecords) names.push_back(sub.signature.to_string());
  const std::vector<std::string> expected{
      "ALST", "ALID", "FNAM", "KSIZ", "KWDA", "SPOR", "ALLA", "ALDN", "ALSP", "VTCK", "ALED"};
  EXPECT_EQ(names, expected);
  ASSERT_EQ(alias.keywords.size(), 1u);
  EXPECT_EQ(alias.keywords[0], fo4::FormKey::parse("000111:Master.esm"));
  ASSERT_TRUE(alias.spectator_override.has_value());
  EXPECT_EQ(*alias.spectator_override, fo4::FormKey::parse("000122:Master.esm"));
  ASSERT_EQ(alias.linked_aliases.size(), 1u);
  EXPECT_EQ(alias.linked_aliases[0].keyword, fo4::FormKey::parse("000111:Master.esm"));
  EXPECT_EQ(alias.linked_aliases[0].alias, 4);
  ASSERT_TRUE(alias.display_name.has_value());
  EXPECT_EQ(*alias.display_name, fo4::FormKey::parse("000133:Master.esm"));
  ASSERT_EQ(alias.spells.size(), 1u);
  EXPECT_EQ(alias.spells[0], fo4::FormKey::parse("000144:Master.esm"));
  ASSERT_TRUE(alias.voice_types.has_value());
  EXPECT_EQ(*alias.voice_types, fo4::FormKey::parse("000155:Master.esm"));
}
TEST(QuestAliasFormLinks, EncodesSpecificMasterReferenceWithPluginMasterIndex) {
  auto plugin = fo4::read_plugin(plugin_with_master(), "Patch.esp");
  auto creation = base_reference();
  creation.fill = fo4::forms::QuestSpecificReferenceFill{
      fo4::FormKey::parse("000123:Master.esm")};
  const auto alias = fo4::forms::encode_quest_alias(plugin, creation);
  const auto* alfr = member(alias, "ALFR");
  ASSERT_NE(alfr, nullptr);
  EXPECT_EQ(raw_u32(*alfr), 0x00000123u);
  const auto* decoded = std::get_if<fo4::forms::QuestSpecificReferenceFill>(&alias.fill);
  ASSERT_NE(decoded, nullptr);
  ASSERT_TRUE(decoded->reference.has_value());
  EXPECT_EQ(*decoded->reference, fo4::FormKey::parse("000123:Master.esm"));
}
TEST(QuestAliasFormLinks, EncodesUniqueActorOwnedByCurrentPlugin) {
  auto plugin = fo4::read_plugin(plugin_with_master(), "Patch.esp");
  auto creation = base_reference();
  creation.fill = fo4::forms::QuestUniqueActorFill{
      fo4::FormKey::parse("000456:Patch.esp")};
  const auto alias = fo4::forms::encode_quest_alias(plugin, creation);
  const auto* alua = member(alias, "ALUA");
  ASSERT_NE(alua, nullptr);
  EXPECT_EQ(raw_u32(*alua), 0x01000456u);
  const auto* decoded = std::get_if<fo4::forms::QuestUniqueActorFill>(&alias.fill);
  ASSERT_NE(decoded, nullptr);
  EXPECT_EQ(decoded->actor, fo4::FormKey::parse("000456:Patch.esp"));
}
TEST(QuestAliasFormLinks, EncodesLocationAliasReferenceAndExternalAlias) {
  auto plugin = fo4::read_plugin(plugin_with_master(), "Patch.esp");
  auto location_creation = base_reference();
  location_creation.fill = fo4::forms::QuestLocationAliasReferenceFill{
      .alias = -2, .reference_type = fo4::FormKey::parse("000555:Master.esm"), };
  const auto location = fo4::forms::encode_quest_alias(plugin, location_creation);
  const auto* alfa = member(location, "ALFA");
  const auto* alrt = member(location, "ALRT");
  ASSERT_NE(alfa, nullptr);
  ASSERT_NE(alrt, nullptr);
  EXPECT_EQ(raw_u32(*alfa), 0xFFFFFFFEu);
  EXPECT_EQ(raw_u32(*alrt), 0x00000555u);
  const auto* decoded_location = std::get_if<fo4::forms::QuestLocationAliasReferenceFill>(&location.fill);
  ASSERT_NE(decoded_location, nullptr);
  EXPECT_EQ(decoded_location->alias, -2);
  EXPECT_EQ(decoded_location->reference_type, fo4::FormKey::parse("000555:Master.esm"));
  auto external_creation = base_reference();
  external_creation.fill = fo4::forms::QuestExternalAliasReferenceFill{
      .quest = fo4::FormKey::parse("000666:Patch.esp"), .alias = 3, };
  const auto external = fo4::forms::encode_quest_alias(plugin, external_creation);
  const auto* aleq = member(external, "ALEQ");
  const auto* alea = member(external, "ALEA");
  ASSERT_NE(aleq, nullptr);
  ASSERT_NE(alea, nullptr);
  EXPECT_EQ(raw_u32(*aleq), 0x01000666u);
  EXPECT_EQ(raw_u32(*alea), 3u);
}
TEST(QuestAliasFormLinks, SupportsNullableSpecificAndExternalQuestFields) {
  auto plugin = fo4::read_plugin(plugin_with_master(), "Patch.esp");
  auto specific_creation = base_reference();
  specific_creation.fill = fo4::forms::QuestSpecificReferenceFill{std::nullopt};
  const auto specific = fo4::forms::encode_quest_alias(plugin, specific_creation);
  const auto* alfr = member(specific, "ALFR");
  ASSERT_NE(alfr, nullptr);
  EXPECT_EQ(raw_u32(*alfr), 0u);
  auto external_creation = base_reference();
  external_creation.fill = fo4::forms::QuestExternalAliasReferenceFill{
      .quest = std::nullopt, .alias = 4, };
  const auto external = fo4::forms::encode_quest_alias(plugin, external_creation);
  EXPECT_EQ(member(external, "ALEQ"), nullptr);
  const auto* alea = member(external, "ALEA");
  ASSERT_NE(alea, nullptr);
  EXPECT_EQ(raw_u32(*alea), 4u);
}
TEST(QuestAliasFormLinks, RefusesFormLinkFillWithoutPluginContextOrMaster) {
  auto creation = base_reference();
  creation.fill = fo4::forms::QuestUniqueActorFill{
      fo4::FormKey::parse("000456:Patch.esp")};
  EXPECT_THROW( static_cast<void>(fo4::forms::encode_quest_alias(creation)), fo4::forms::QuestError);
  auto plugin = fo4::read_plugin(plugin_with_master(), "Patch.esp");
  creation.fill = fo4::forms::QuestUniqueActorFill{
      fo4::FormKey::parse("000456:Missing.esm")};
  EXPECT_THROW( static_cast<void>(fo4::forms::encode_quest_alias(plugin, creation)), fo4::forms::QuestError);
}
}  // namespace sec_test_quest_alias_formlinks

namespace sec_test_quest_alias_extras_check {
namespace {
constexpr std::uint32_t k_keyword = 0x800;
constexpr std::uint32_t k_item = 0x801;
constexpr std::uint32_t k_npc = 0x802;
constexpr std::uint32_t k_global = 0x803;
constexpr std::uint32_t k_list = 0x804;
constexpr std::uint32_t k_message = 0x805;
constexpr std::uint32_t k_faction = 0x806;
std::vector<std::byte> base_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 7, 0x900, 1.0f, 0);
  const std::array<std::pair<std::string_view, std::uint32_t>, 7> records{{
      {"KYWD", k_keyword}, {"MISC", k_item}, {"NPC_", k_npc}, {"GLOB", k_global}, {"FLST", k_list}, {"MESG", k_message}, {"FACT", k_faction}, }};
  for (const auto& [signature, form_id] : records) {
    const auto group = fo4::test::begin_group(out, signature, 0);
    const auto record = fo4::test::begin_record(out, signature, 0, form_id);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
std::vector<std::byte> pack(std::initializer_list<std::uint32_t> words) {
  std::vector<std::byte> bytes(words.size() * 4);
  std::size_t offset = 0;
  for (const auto word : words) {
    std::memcpy(bytes.data() + offset, &word, 4);
    offset += 4;
  }
  return bytes;
}
fo4::Subrecord member(std::string_view signature, std::vector<std::byte> data) {
  return fo4::Subrecord{fo4::Signature::from_string(signature), std::move(data)};
}
std::uint32_t bits(float value) {
  std::uint32_t raw = 0;
  std::memcpy(&raw, &value, 4);
  return raw;
}
struct Fixture {
  fo4::Plugin plugin = fo4::read_plugin(base_plugin(), "Base.esp");
  std::array<const fo4::Plugin*, 1> order{&plugin};
  fo4::ConflictGraph graph = fo4::ConflictGraph::build(order);
  std::optional<std::string> check(const std::vector<fo4::Subrecord>& members) const {
    return fo4::forms::quest_alias_extras_unrepresentable(members, plugin, graph);
  }
};
}
TEST(QuestAliasExtrasCheck, AcceptsAFullOrderedExtrasBlock) {
  const Fixture fixture;
  const std::vector<fo4::Subrecord> members{
      member("ALST", pack({1})), member("KSIZ", pack({1})), member("KWDA", pack({k_keyword})), member("COCT", pack({2})), member("CNTO", pack({k_item, 3})),
      member("COED", pack({k_npc, k_global, bits(1.0f)})), member("CNTO", pack({k_item, 1})), member("COED", pack({0, 0, bits(0.5f)})),
      member("SPOR", pack({k_list})), member("ALLA", pack({k_keyword, 4})), member("ALDN", pack({k_message})), member("ALFC", pack({k_faction})),
      member("ALFC", pack({k_faction})), member("VTCK", pack({k_npc})), member("ALED", {}), member("KSIZ", pack({7})), };
  EXPECT_EQ(fixture.check(members), std::nullopt);
}
TEST(QuestAliasExtrasCheck, NamesTheFirstUnrepresentableMember) {
  const Fixture fixture;
  const auto check = [&](std::vector<fo4::Subrecord> members) {
    return fixture.check(members).value_or("");
  };
  EXPECT_EQ(check({member("KSIZ", pack({1}))}), "existing QUST alias KSIZ is missing KWDA");
  EXPECT_EQ(check({member("KSIZ", pack({2})), member("KWDA", pack({k_keyword}))}), "existing QUST alias KSIZ does not match KWDA");
  EXPECT_EQ(check({member("KSIZ", pack({1})), member("KWDA", pack({k_item}))}),
            "existing QUST alias keywords is a MISC, which this adapter cannot reconstruct");
  EXPECT_EQ(check({member("KWDA", pack({k_keyword}))}), "existing QUST alias KWDA is missing KSIZ");
  EXPECT_EQ(check({member("COCT", pack({1})), member("CNTO", pack({k_keyword, 1}))}), "existing QUST alias items is a KYWD, but this slot holds an item");
  EXPECT_EQ(check({member("COCT", pack({1})), member("CNTO", pack({k_item, 0}))}), "existing QUST alias item count must be at least 1");
  EXPECT_EQ(check({member("COCT", pack({1})), member("CNTO", pack({k_item, 1})), member("COED", pack({0, 5, bits(1.0f)}))}),
            "existing QUST alias item extra unused owner data cannot be reconstructed");
  EXPECT_EQ(check({member("COCT", pack({1})), member("CNTO", pack({k_item, 1})), member("COED", pack({k_npc, k_list, bits(1.0f)}))}),
            "existing QUST alias item extra global is a FLST, which this adapter cannot reconstruct");
  EXPECT_EQ(check({member("COED", pack({0, 0, 0}))}), "existing QUST alias COED is missing preceding CNTO");
  EXPECT_EQ(check({member("ALDN", pack({k_message})), member("SPOR", pack({k_list}))}), "existing QUST alias extra members are out of order");
  EXPECT_EQ(check({member("ALDN", pack({0}))}), "existing QUST alias displayName is null");
  EXPECT_EQ(check({member("ALDN", pack({0x9999}))}), "existing QUST alias displayName does not resolve to a loaded record");
  EXPECT_EQ(check({member("ALLA", pack({k_keyword}))}), "existing QUST alias linked aliases cannot be reconstructed");
  EXPECT_EQ(check({member("ALPC", pack({k_list, 0}))}), "existing QUST alias packages cannot be reconstructed");
  EXPECT_EQ(check({member("ALSP", pack({k_keyword})), member("XNAM", pack({1}))}),
            "existing QUST alias spells is a KYWD, which this adapter cannot reconstruct");
  EXPECT_EQ(check({member("ALFC", pack({k_faction})), member("XNAM", pack({1}))}), "existing QUST alias has unsupported member XNAM");
}
}  // namespace sec_test_quest_alias_extras_check

namespace sec_test_quest_alias_encoding {
namespace {
fo4::forms::QuestAliasCreation make_alias( fo4::forms::QuestAliasKind kind, std::uint32_t id, std::optional<std::string_view> name = std::nullopt,
    std::optional<std::uint32_t> flags = std::nullopt, std::optional<std::int32_t> force_into_alias = std::nullopt,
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
  const auto alias = fo4::forms::encode_quest_alias( make_alias(fo4::forms::QuestAliasKind::reference, 7, "ReferenceSeven", 0x12u, -1));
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
  const auto alias = fo4::forms::encode_quest_alias( make_alias(fo4::forms::QuestAliasKind::location, 8, std::nullopt, 0x40u));
  EXPECT_EQ(alias.kind, fo4::forms::QuestAliasKind::location);
  EXPECT_FALSE(alias.name.has_value());
  EXPECT_EQ(alias.flags, std::optional<std::uint32_t>{0x40u});
  ASSERT_EQ(alias.subrecords.size(), 3u);
  EXPECT_EQ(alias.subrecords[0].signature.to_string(), "ALLS");
  EXPECT_EQ(alias.subrecords[1].signature.to_string(), "FNAM");
  EXPECT_EQ(alias.subrecords[2].signature.to_string(), "ALED");
}
TEST(QuestAliasEncoding, BuildsCompactCollectionAlias) {
  const auto alias = fo4::forms::encode_quest_alias(make_alias( fo4::forms::QuestAliasKind::collection, 9, std::nullopt, std::nullopt, std::nullopt,
      std::uint8_t{6}));
  EXPECT_EQ(alias.kind, fo4::forms::QuestAliasKind::collection);
  ASSERT_EQ(alias.collection_entries.size(), 1u);
  EXPECT_EQ(alias.collection_entries[0].id, 9u);
  EXPECT_EQ(alias.collection_entries[0].max_initial_fill_count, std::optional<std::uint8_t>{6});
  ASSERT_EQ(alias.subrecords.size(), 6u);
  EXPECT_EQ(alias.subrecords[0].signature.to_string(), "ALCS");
  EXPECT_EQ(alias.subrecords[1].signature.to_string(), "ALMI");
  ASSERT_EQ(alias.subrecords[1].data.size(), 1u);
  EXPECT_EQ(alias.subrecords[1].data[0], std::byte{6});
}
TEST(QuestAliasEncoding, RejectsImpossibleFieldCombinations) {
  const std::string embedded{"Bad\0Name", 8};
  const std::array invalid{
      make_alias(fo4::forms::QuestAliasKind::reference, 1, std::nullopt, 0u), make_alias(fo4::forms::QuestAliasKind::location, 1),
      make_alias(fo4::forms::QuestAliasKind::reference, 1, std::string_view{embedded}, 0u), };
  for (const auto& creation : invalid) { EXPECT_THROW(static_cast<void>(fo4::forms::encode_quest_alias(creation)), fo4::forms::QuestError); }
}
}  // namespace sec_test_quest_alias_encoding

namespace sec_test_quest_alias_links {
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
        quest_u32("ALST", 2), quest_string("ALID", "bare"), quest_u32("FNAM", 0), quest_u32("ALFR", 0x800), quest_member("ALED")};
  });
  const Snapshot snapshot(plugin);
  const auto view = snapshot.view();
  ASSERT_EQ(view.alias_count, 2u);
  ASSERT_EQ(view.alias_link_count, 5u);
  EXPECT_EQ(view.aliases[0].first_link, 0u);
  EXPECT_EQ(view.aliases[0].link_count, 5u);
  EXPECT_EQ(view.aliases[1].link_count, 0u);
  const radicle_quest_alias_link_kind kinds[] = {
      RADICLE_QUEST_LINK_KEYWORD, RADICLE_QUEST_LINK_ITEM, RADICLE_QUEST_LINK_SPELL, RADICLE_QUEST_LINK_FACTION, RADICLE_QUEST_LINK_VOICE_TYPES};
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
        quest_member("ALLA", linked.bytes), quest_u32("ALFV", 0x81b), quest_u32("ALDI", 0x81c), quest_member("ALED")};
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
}  // namespace sec_test_quest_alias_links
