#include "esm_test_helpers.hpp"
#include "fo4/forms/npc.hpp"
#include <cstdio>

namespace sec_test_npc_lists {
using fo4::test::esm::floats; using fo4::test::esm::Bytes;
namespace {
using Entry = std::pair<std::string, Bytes>;
using fo4::forms::NpcError;
fo4::FormKey key() { return fo4::FormKey::parse("000800:Patch.esp"); }
Bytes text_bytes(std::string_view text) {
  fo4::test::ByteWriter out;
  out.raw(text);
  out.u8(std::uint8_t{0});
  return out.bytes;
}
Bytes acbs() {
  fo4::test::ByteWriter out;
  out.u32(0x00000001);
  out.u16(static_cast<std::uint16_t>(-7));
  out.u16(12);
  out.u16(3);
  out.u16(40);
  out.u16(static_cast<std::uint16_t>(-20));
  out.u16(5);
  out.u16(60);
  out.u16(0);
  return out.bytes;
}
Bytes aidt() {
  fo4::test::ByteWriter out;
  out.u8(1);
  out.u8(2);
  out.u8(3);
  out.u8(4);
  out.u8(5);
  out.u8(6);
  out.u8(1);
  out.u8(0);
  out.u32(0x11223344);
  out.u32(7);
  out.u32(8);
  out.u8(1);
  out.u8(0);
  out.u8(0);
  out.u8(0);
  return out.bytes;
}
Bytes dnam() {
  fo4::test::ByteWriter out;
  out.u16(300);
  out.u16(120);
  out.u16(512);
  out.u8(2);
  out.u8(0);
  return out.bytes;
}
Bytes obnd() {
  fo4::test::ByteWriter out;
  for (const auto value : {-1, -2, -3, 4, 5, 6}) out.u16(static_cast<std::uint16_t>(value));
  return out.bytes;
}
Bytes u32_value(std::uint32_t value) {
  fo4::test::ByteWriter out;
  out.u32(value);
  return out.bytes;
}
Bytes snam(std::uint32_t form_id, std::uint8_t rank) {
  fo4::test::ByteWriter out;
  out.u32(form_id);
  out.u8(rank);
  return out.bytes;
}
Bytes prkr(std::uint32_t form_id, std::uint8_t rank) {
  fo4::test::ByteWriter out;
  out.u32(form_id);
  out.u8(rank);
  return out.bytes;
}
Bytes cnto(std::uint32_t form_id, std::uint32_t count) {
  fo4::test::ByteWriter out;
  out.u32(form_id);
  out.u32(count);
  return out.bytes;
}
Bytes coed(std::uint32_t owner, std::uint32_t global_or_rank, float condition) {
  fo4::test::ByteWriter out;
  out.u32(owner);
  out.u32(global_or_rank);
  out.f32(condition);
  return out.bytes;
}
std::vector<Entry> base() {
  return {
      {"EDID", text_bytes("RadicleNpc")}, {"OBND", obnd()}, {"ACBS", acbs()}, {"SNAM", snam(0x00000123, 2)}, {"SNAM", snam(0x01000810, 0xFF)},
      {"PRKZ", u32_value(2)}, {"PRKR", prkr(0x00000456, 1)}, {"PRKR", prkr(0x01000811, 3)}, {"COCT", u32_value(2)}, {"CNTO", cnto(0x00000ABC, 5)},
      {"COED", coed(0x00000123, 2, 0.5f)}, {"CNTO", cnto(0x01000812, 0xFFFFFFFFu)}, {"AIDT", aidt()}, {"DNAM", dnam()}, {"MWGT", floats({0.5f, 1.0f, 1.5f})},
      {"NAM6", floats({1.25f})}, {"NAM4", floats({1.75f})}, {"NAM7", floats({2.5f})}, {"NAM8", u32_value(2)}, {"FMIN", floats({0.25f})},
      {"QNAM", floats({0.1f, 0.2f, 0.3f, 0.4f})}, {"MRSV", floats({0.5f, 0.6f, 0.7f, 0.8f, 0.9f})}, };
}
Bytes build(const std::vector<Entry>& subrecords) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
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
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "NPC_", 0);
  const auto record = fo4::test::begin_record(out, "NPC_", 0, 0x01000800);
  for (const auto& [signature, data] : subrecords) { fo4::test::write_subrecord(out, signature, data); }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
const fo4::Record& npc(const fo4::Plugin& plugin) {
  const auto* record = fo4::find_record(plugin, key());
  EXPECT_NE(record, nullptr);
  static const fo4::Record empty{};
  return record == nullptr ? empty : *record;
}
std::vector<std::string> signatures(const fo4::Record& record) {
  std::vector<std::string> result;
  for (const auto& subrecord : record.subrecords) result.push_back(subrecord.signature.to_string());
  return result;
}
std::size_t count_of(const fo4::Record& record, std::string_view signature) {
  const auto wanted = fo4::Signature::from_string(signature);
  std::size_t count = 0;
  for (const auto& subrecord : record.subrecords) { if (subrecord.signature == wanted) ++count; }
  return count;
}
std::vector<Entry> subrecords_except(const fo4::Record& record, std::string_view signature) {
  std::vector<Entry> result;
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature.to_string() == signature) continue;
    result.emplace_back(subrecord.signature.to_string(), subrecord.data);
  }
  return result;
}
std::uint32_t u32_of(const fo4::Record& record, std::string_view signature) {
  const auto wanted = fo4::Signature::from_string(signature);
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != wanted || subrecord.data.size() != 4) continue;
    std::uint32_t value = 0;
    std::memcpy(&value, subrecord.data.data(), sizeof(value));
    return value;
  }
  return 0xFFFFFFFFu;
}
std::string scalar_text(const fo4::Record& record, std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(path);
  if (!field.has_value()) return "no descriptor";
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != field->scalar.subrecord) continue;
    const auto bytes = fo4::schema::scalar_field_bytes(subrecord.data, field->scalar);
    return bytes.empty() ? std::string("absent") : fo4::schema::decode_scalar(bytes, field->scalar);
  }
  return "no subrecord";
}
fo4::Plugin reread(const fo4::Plugin& plugin) { return fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp"); }
std::vector<Entry> replaced(std::size_t index, Entry entry) {
  auto entries = base();
  entries[index] = std::move(entry);
  return entries;
}
fo4::Plugin read_npc(const std::vector<Entry>& entries) { return fo4::read_plugin(build(entries), "Patch.esp"); }
}  // namespace
TEST(NpcScalars, DecodesFixedLayoutFieldsFromTheSchema) {
  auto plugin = fo4::read_plugin(build(base()), "Patch.esp");
  const auto& record = npc(plugin);
  EXPECT_EQ(scalar_text(record, "NPC_\\ConfigurationFlags"), "1");
  EXPECT_EQ(scalar_text(record, "NPC_\\XPValueOffset"), "-7");
  EXPECT_EQ(scalar_text(record, "NPC_\\Level"), "12");
  EXPECT_EQ(scalar_text(record, "NPC_\\CalcMinLevel"), "3");
  EXPECT_EQ(scalar_text(record, "NPC_\\CalcMaxLevel"), "40");
  EXPECT_EQ(scalar_text(record, "NPC_\\DispositionBase"), "-20");
  EXPECT_EQ(scalar_text(record, "NPC_\\TemplateFlags"), "5");
  EXPECT_EQ(scalar_text(record, "NPC_\\BleedoutOverride"), "60");
  EXPECT_EQ(scalar_text(record, "NPC_\\CalculatedHealth"), "300");
  EXPECT_EQ(scalar_text(record, "NPC_\\GearedUpWeapons"), "2");
  EXPECT_EQ(scalar_text(record, "NPC_\\AIAggression"), "1");
  EXPECT_EQ(scalar_text(record, "NPC_\\AIMood"), "5");
  EXPECT_EQ(scalar_text(record, "NPC_\\AIWarn"), "287454020");
  EXPECT_EQ(scalar_text(record, "NPC_\\AIAttack"), "8");
  EXPECT_EQ(scalar_text(record, "NPC_\\AINoSlowApproach"), "1");
  EXPECT_EQ(scalar_text(record, "NPC_\\ObjectBoundsMinX"), "-1");
  EXPECT_EQ(scalar_text(record, "NPC_\\ObjectBoundsMaxZ"), "6");
  EXPECT_EQ(scalar_text(record, "NPC_\\SoundLevel"), "2");
  EXPECT_NE(scalar_text(record, "NPC_\\MorphRegionLegs"), "absent");
  EXPECT_NE(scalar_text(record, "NPC_\\WeightThin"), "absent");
}
TEST(NpcScalars, WrongSizedAcbsPayloadHidesEveryAcbsField) {
  auto entries = base();
  entries[2] = {"ACBS", Bytes(19, std::byte{0x07})};
  auto plugin = fo4::read_plugin(build(entries), "Patch.esp");
  const auto& record = npc(plugin);
  EXPECT_EQ(scalar_text(record, "NPC_\\ConfigurationFlags"), "absent");
  EXPECT_EQ(scalar_text(record, "NPC_\\BleedoutOverride"), "absent");
  EXPECT_EQ(scalar_text(record, "NPC_\\Level"), "absent");
  EXPECT_EQ(scalar_text(record, "NPC_\\CalculatedHealth"), "300");
  EXPECT_NO_THROW(fo4::forms::decode_npc_factions(plugin, key()));
}
TEST(NpcLists, DecodesFactionsPerksAndInventoryInSubrecordOrder) {
  auto plugin = fo4::read_plugin(build(base()), "Patch.esp");
  const auto factions = fo4::forms::decode_npc_factions(plugin, key());
  ASSERT_EQ(factions.size(), 2u);
  EXPECT_EQ(factions[0].faction, fo4::FormKey::parse("000123:Fallout4.esm"));
  EXPECT_EQ(factions[0].rank, 2);
  EXPECT_EQ(factions[1].faction, fo4::FormKey::parse("000810:Patch.esp"));
  EXPECT_EQ(factions[1].rank, -1);
  const auto perks = fo4::forms::decode_npc_perks(plugin, key());
  ASSERT_EQ(perks.size(), 2u);
  EXPECT_EQ(perks[0].perk, fo4::FormKey::parse("000456:Fallout4.esm"));
  EXPECT_EQ(perks[0].rank, std::uint8_t{1});
  EXPECT_EQ(perks[1].perk, fo4::FormKey::parse("000811:Patch.esp"));
  EXPECT_EQ(perks[1].rank, std::uint8_t{3});
  const auto items = fo4::forms::decode_npc_inventory(plugin, key());
  ASSERT_EQ(items.size(), 2u);
  EXPECT_EQ(items[0].item, fo4::FormKey::parse("000ABC:Fallout4.esm"));
  EXPECT_EQ(items[0].count, 5);
  ASSERT_TRUE(items[0].extra_data.has_value());
  ASSERT_TRUE(items[0].extra_data->owner.has_value());
  EXPECT_EQ(*items[0].extra_data->owner, fo4::FormKey::parse("000123:Fallout4.esm"));
  EXPECT_EQ(items[0].extra_data->global_or_rank, 2u);
  EXPECT_EQ(items[0].extra_data->condition, 0.5f);
  EXPECT_EQ(items[1].item, fo4::FormKey::parse("000812:Patch.esp"));
  EXPECT_EQ(items[1].count, -1);
  EXPECT_FALSE(items[1].extra_data.has_value());
}
TEST(NpcLists, AddRemoveAndSetFactionsRoundTripInOrder) {
  auto plugin = fo4::read_plugin(build(base()), "Patch.esp");
  const fo4::forms::NpcFaction added{fo4::FormKey::parse("000777:Fallout4.esm"), 4};
  ASSERT_TRUE(fo4::forms::add_npc_faction(plugin, key(), added));
  EXPECT_EQ(fo4::forms::decode_npc_factions(plugin, key()).size(), 3u);
  ASSERT_TRUE(fo4::forms::set_npc_faction(plugin, key(), 0, {fo4::FormKey::parse("000123:Fallout4.esm"), 9}));
  ASSERT_TRUE(fo4::forms::remove_npc_faction(plugin, key(), 1));
  const auto after = fo4::forms::decode_npc_factions(reread(plugin), key());
  ASSERT_EQ(after.size(), 2u);
  EXPECT_EQ(after[0].rank, 9);
  EXPECT_EQ(after[1], added);
  EXPECT_EQ(count_of(npc(reread(plugin)), "SNAM"), 2u);
}
TEST(NpcLists, FactionEditsTouchOnlyTheSnamRun) {
  auto plugin = fo4::read_plugin(build(base()), "Patch.esp");
  const auto before = subrecords_except(npc(plugin), "SNAM");
  ASSERT_TRUE(fo4::forms::add_npc_faction(plugin, key(), {fo4::FormKey::parse("000777:Fallout4.esm"), 4}));
  ASSERT_TRUE(fo4::forms::set_npc_faction(plugin, key(), 0, {fo4::FormKey::parse("000123:Fallout4.esm"), 9}));
  ASSERT_TRUE(fo4::forms::remove_npc_faction(plugin, key(), 1));
  EXPECT_EQ(subrecords_except(npc(reread(plugin)), "SNAM"), before);
  EXPECT_EQ(count_of(npc(reread(plugin)), "SNAM"), 2u);
}
TEST(NpcLists, EightByteFactionSnamIsRefused) {
  const auto legacy = replaced(3, {"SNAM", Bytes(8, std::byte{0x11})});
  auto plugin = read_npc(legacy);
  EXPECT_THROW(fo4::forms::decode_npc_factions(plugin, key()), NpcError);
  EXPECT_THROW(fo4::forms::add_npc_faction(plugin, key(), {fo4::FormKey::parse("000777:Fallout4.esm"), 1}), NpcError);
}
TEST(NpcLists, InsertsMissingFactionRunAfterAcbs) {
  std::vector<Entry> entries;
  for (const auto& entry : base()) { if (entry.first != "SNAM") entries.push_back(entry); }
  auto plugin = fo4::read_plugin(build(entries), "Patch.esp");
  ASSERT_TRUE(fo4::forms::add_npc_faction(plugin, key(), {fo4::FormKey::parse("000777:Fallout4.esm"), 4}));
  const auto names = signatures(npc(plugin));
  const auto acbs = std::find(names.begin(), names.end(), std::string("ACBS"));
  ASSERT_NE(acbs, names.end());
  EXPECT_EQ(*(acbs + 1), std::string("SNAM"));
}
TEST(NpcLists, PerkEditsKeepPrkzEqualToEntries) {
  auto plugin = fo4::read_plugin(build(base()), "Patch.esp");
  ASSERT_TRUE(fo4::forms::add_npc_perk(plugin, key(), {fo4::FormKey::parse("000999:Fallout4.esm"), 2}));
  EXPECT_EQ(u32_of(npc(plugin), "PRKZ"), 3u);
  EXPECT_EQ(count_of(npc(plugin), "PRKR"), 3u);
  ASSERT_TRUE(fo4::forms::set_npc_perk(plugin, key(), 1, {fo4::FormKey::parse("000456:Fallout4.esm"), 7}));
  ASSERT_TRUE(fo4::forms::remove_npc_perk(plugin, key(), 0));
  const auto after = fo4::forms::decode_npc_perks(reread(plugin), key());
  ASSERT_EQ(after.size(), 2u);
  EXPECT_EQ(after[0], (fo4::forms::NpcPerk{fo4::FormKey::parse("000456:Fallout4.esm"), 7}));
  EXPECT_EQ(after[1], (fo4::forms::NpcPerk{fo4::FormKey::parse("000999:Fallout4.esm"), 2}));
  EXPECT_EQ(u32_of(npc(reread(plugin)), "PRKZ"), 2u);
}
TEST(NpcLists, InventoryEditsKeepCoctEqualAndCoedWithItsItem) {
  auto plugin = fo4::read_plugin(build(base()), "Patch.esp");
  fo4::forms::NpcInventoryItem added;
  added.item = fo4::FormKey::parse("000555:Fallout4.esm");
  added.count = 1;
  ASSERT_TRUE(fo4::forms::add_npc_inventory_item(plugin, key(), added));
  EXPECT_EQ(u32_of(npc(plugin), "COCT"), 3u);
  EXPECT_EQ(count_of(npc(plugin), "CNTO"), 3u);
  ASSERT_TRUE(fo4::forms::remove_npc_inventory_item(plugin, key(), 0));
  const auto after = fo4::forms::decode_npc_inventory(reread(plugin), key());
  ASSERT_EQ(after.size(), 2u);
  EXPECT_EQ(u32_of(npc(reread(plugin)), "COCT"), 2u);
  EXPECT_EQ(count_of(npc(reread(plugin)), "COED"), 0u);
  EXPECT_EQ(after[0].item, fo4::FormKey::parse("000812:Patch.esp"));
  EXPECT_EQ(after[1], added);
  fo4::forms::NpcInventoryItem with_extra;
  with_extra.item = fo4::FormKey::parse("000ABC:Fallout4.esm");
  with_extra.count = 2;
  with_extra.extra_data = fo4::forms::NpcItemExtraData{std::nullopt, 0xFFFFFFFFu, 1.5f};
  ASSERT_TRUE(fo4::forms::set_npc_inventory_item(plugin, key(), 1, with_extra));
  const auto final_items = fo4::forms::decode_npc_inventory(reread(plugin), key());
  ASSERT_EQ(final_items.size(), 2u);
  EXPECT_EQ(final_items[1], with_extra);
}
TEST(NpcLists, RemovingTheLastEntryKeepsItsCountSubrecordAtZero) {
  auto plugin = read_npc({
      {"EDID", text_bytes("RadicleNpc")}, {"ACBS", acbs()}, {"PRKZ", u32_value(1)}, {"PRKR", prkr(0x00000456, 1)}, {"COCT", u32_value(1)},
      {"CNTO", cnto(0x00000ABC, 5)}, {"DNAM", dnam()}, });
  ASSERT_TRUE(fo4::forms::remove_npc_perk(plugin, key(), 0));
  ASSERT_TRUE(fo4::forms::remove_npc_inventory_item(plugin, key(), 0));
  const auto after = reread(plugin);
  EXPECT_EQ(signatures(npc(after)), (std::vector<std::string>{"EDID", "ACBS", "PRKZ", "COCT", "DNAM"}));
  EXPECT_EQ(u32_of(npc(after), "PRKZ"), 0u);
  EXPECT_EQ(u32_of(npc(after), "COCT"), 0u);
  EXPECT_TRUE(fo4::forms::decode_npc_perks(after, key()).empty());
  EXPECT_TRUE(fo4::forms::decode_npc_inventory(after, key()).empty());
}
TEST(NpcLists, InsertedRunsStayOutsideTheDestAndAttackGroups) {
  auto plugin = read_npc({
      {"EDID", text_bytes("RadicleNpc")}, {"ACBS", acbs()}, {"DEST", Bytes(8, std::byte{0x01})}, {"DAMC", Bytes(8, std::byte{0x02})},
      {"DSTD", Bytes(20, std::byte{0x03})}, {"DMDL", text_bytes("Destroyed.nif")}, {"DSTF", Bytes{}}, {"ATKD", Bytes(52, std::byte{0x04})},
      {"ATKE", text_bytes("Attack")}, {"DNAM", dnam()}, });
  ASSERT_TRUE(fo4::forms::add_npc_perk(plugin, key(), {fo4::FormKey::parse("000456:Fallout4.esm"), 1}));
  ASSERT_TRUE(fo4::forms::add_npc_inventory_item(plugin, key(), {fo4::FormKey::parse("000ABC:Fallout4.esm"), 2, std::nullopt}));
  const auto names = signatures(npc(reread(plugin)));
  EXPECT_EQ(names, (std::vector<std::string>{"EDID", "ACBS", "DEST", "DAMC", "DSTD", "DMDL", "DSTF", "ATKD", "ATKE", "PRKZ", "PRKR", "COCT", "CNTO", "DNAM"}));
}
TEST(NpcLists, InventoryItemsMustBeBaseObjectsAndCoedOwnersNpcOrFact) {
  fo4::test::ByteWriter out;
  out.bytes = build(base());
  const auto misc_group = fo4::test::begin_group(out, "MISC", 0);
  fo4::test::end_record(out, fo4::test::begin_record(out, "MISC", 0, 0x01000803));
  fo4::test::end_group(out, misc_group);
  const auto perk_group = fo4::test::begin_group(out, "PERK", 0);
  fo4::test::end_record(out, fo4::test::begin_record(out, "PERK", 0, 0x01000801));
  fo4::test::end_group(out, perk_group);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  const auto misc = fo4::FormKey::parse("000803:Patch.esp");
  const auto perk = fo4::FormKey::parse("000801:Patch.esp");
  const auto npc_owner = key();
  const auto to_item = [](const fo4::FormKey& item) {
    return fo4::forms::NpcInventoryItem{item, 1, std::nullopt};
  };
  const auto with_owner = [](const fo4::FormKey& owner) {
    return fo4::forms::NpcInventoryItem{
        fo4::FormKey::parse("000803:Patch.esp"), 1, fo4::forms::NpcItemExtraData{owner, 0, 1.0f}};
  };
  EXPECT_THROW(fo4::forms::add_npc_inventory_item(plugin, key(), to_item(perk)), NpcError);
  EXPECT_THROW(fo4::forms::set_npc_inventory_item(plugin, key(), 0, to_item(perk)), NpcError);
  EXPECT_THROW(fo4::forms::add_npc_inventory_item(plugin, key(), with_owner(misc)), NpcError);
  EXPECT_THROW(fo4::forms::set_npc_inventory_item(plugin, key(), 0, with_owner(perk)), NpcError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
  EXPECT_TRUE(fo4::forms::add_npc_inventory_item(plugin, key(), to_item(misc)));
  EXPECT_TRUE(fo4::forms::add_npc_inventory_item(plugin, key(), with_owner(npc_owner)));
  EXPECT_TRUE(fo4::forms::set_npc_inventory_item(plugin, key(), 0, with_owner(fo4::FormKey::parse("000800:Patch.esp"))));
}
TEST(NpcLists, NoOpSetDoesNotDirtyAParsedPlugin) {
  auto plugin = fo4::read_plugin(build(base()), "Patch.esp");
  const auto current = fo4::forms::decode_npc_factions(plugin, key());
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_FALSE(fo4::forms::set_npc_faction(plugin, key(), 0, current[0]));
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(NpcLists, FailsClosedOnMalformedSizesCountsAndNulls) {
  const auto short_snam = replaced(3, {"SNAM", Bytes(7, std::byte{0x11})});
  const auto short_prkr = replaced(6, {"PRKR", Bytes(4, std::byte{0x22})});
  const auto short_cnto = replaced(9, {"CNTO", Bytes(7, std::byte{0x33})});
  const auto long_coed = replaced(10, {"COED", Bytes(11, std::byte{0x44})});
  const auto wrong_prkz = replaced(5, {"PRKZ", u32_value(1)});
  const auto null_faction = replaced(3, {"SNAM", snam(0, 1)});
  const auto null_perk = replaced(6, {"PRKR", prkr(0, 1)});
  const auto null_item = replaced(9, {"CNTO", cnto(0, 1)});
  EXPECT_THROW(fo4::forms::decode_npc_factions(read_npc(short_snam), key()), NpcError);
  EXPECT_THROW(fo4::forms::decode_npc_perks(read_npc(short_prkr), key()), NpcError);
  EXPECT_THROW(fo4::forms::decode_npc_inventory(read_npc(short_cnto), key()), NpcError);
  EXPECT_THROW(fo4::forms::decode_npc_inventory(read_npc(long_coed), key()), NpcError);
  EXPECT_THROW(fo4::forms::decode_npc_perks(read_npc(wrong_prkz), key()), NpcError);
  EXPECT_THROW(fo4::forms::decode_npc_factions(read_npc(null_faction), key()), NpcError);
  EXPECT_THROW(fo4::forms::decode_npc_perks(read_npc(null_perk), key()), NpcError);
  EXPECT_THROW(fo4::forms::decode_npc_inventory(read_npc(null_item), key()), NpcError);
  auto orphan = base();
  orphan.insert(orphan.begin() + 13, Entry{"COED", coed(0, 0, 0.0f)});
  EXPECT_THROW(fo4::forms::decode_npc_inventory(read_npc(orphan), key()), NpcError);
  auto plugin = read_npc(short_snam);
  EXPECT_THROW(fo4::forms::add_npc_faction(plugin, key(), {fo4::FormKey::parse("000777:Fallout4.esm"), 1}), NpcError);
}
TEST(NpcLists, LocalFactionAndPerkTargetsMustHaveTheirSignature) {
  fo4::test::ByteWriter out;
  out.bytes = build(base());
  const auto perk_group = fo4::test::begin_group(out, "PERK", 0);
  const auto perk = fo4::test::begin_record(out, "PERK", 0, 0x01000801);
  fo4::test::end_record(out, perk);
  fo4::test::end_group(out, perk_group);
  const auto fact_group = fo4::test::begin_group(out, "FACT", 0);
  const auto fact = fo4::test::begin_record(out, "FACT", 0, 0x01000802);
  fo4::test::end_record(out, fact);
  fo4::test::end_group(out, fact_group);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  const auto to_perk = fo4::FormKey::parse("000801:Patch.esp");
  const auto to_fact = fo4::FormKey::parse("000802:Patch.esp");
  EXPECT_THROW(fo4::forms::add_npc_faction(plugin, key(), {to_perk, 1}), NpcError);
  EXPECT_THROW(fo4::forms::set_npc_faction(plugin, key(), 0, {to_perk, 1}), NpcError);
  EXPECT_THROW(fo4::forms::add_npc_perk(plugin, key(), {to_fact, 1}), NpcError);
  EXPECT_THROW(fo4::forms::set_npc_perk(plugin, key(), 0, {to_fact, 1}), NpcError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
  EXPECT_TRUE(fo4::forms::add_npc_faction(plugin, key(), {to_fact, 1}));
  EXPECT_TRUE(fo4::forms::add_npc_perk(plugin, key(), {to_perk, 1}));
}
TEST(NpcLists, CoctMismatchIsTolerantAndEditsRewriteTheCount) {
  const auto wrong_coct = replaced(8, {"COCT", u32_value(3)});
  auto plugin = read_npc(wrong_coct);
  const auto items = fo4::forms::decode_npc_inventory(plugin, key());
  ASSERT_EQ(items.size(), 2u);
  EXPECT_EQ(items[0].count, 5);
  EXPECT_EQ(items[1].count, -1);
  auto item = items[0];
  item.count = 6;
  ASSERT_TRUE(fo4::forms::set_npc_inventory_item(plugin, key(), 0, item));
  EXPECT_EQ(u32_of(npc(reread(plugin)), "COCT"), 2u);
  EXPECT_EQ(fo4::forms::decode_npc_inventory(reread(plugin), key()).at(0).count, 6);
}
TEST(NpcLists, RefusesMissingRecordsOutOfRangeIndexesAndNullEntries) {
  auto plugin = fo4::read_plugin(build(base()), "Patch.esp");
  EXPECT_THROW(fo4::forms::decode_npc_factions(plugin, fo4::FormKey::parse("000999:Patch.esp")), NpcError);
  EXPECT_THROW(fo4::forms::remove_npc_faction(plugin, key(), 2), NpcError);
  EXPECT_THROW(fo4::forms::set_npc_perk(plugin, key(), 2, {fo4::FormKey::parse("000456:Fallout4.esm"), 1}), NpcError);
  EXPECT_THROW(fo4::forms::add_npc_faction(plugin, key(), fo4::forms::NpcFaction{}), NpcError);
  EXPECT_THROW(fo4::forms::add_npc_inventory_item(plugin, key(), fo4::forms::NpcInventoryItem{}), NpcError);
}
TEST(NpcLists, DuplicateCountSubrecordsFailClosed) {
  auto perks = base();
  perks.insert(perks.begin() + 6, Entry{"PRKZ", u32_value(2)});
  EXPECT_THROW(fo4::forms::decode_npc_perks(read_npc(perks), key()), NpcError);
  auto inventory = base();
  inventory.insert(inventory.begin() + 9, Entry{"COCT", u32_value(2)});
  EXPECT_THROW(fo4::forms::decode_npc_inventory(read_npc(inventory), key()), NpcError);
}
TEST(NpcLists, SplitSnamRunRefusesAddAndLeavesBytesUnchanged) {
  auto entries = base();
  entries.insert(entries.begin() + 13, Entry{"SNAM", snam(0x00000123, 2)});
  auto plugin = read_npc(entries);
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_THROW(fo4::forms::add_npc_faction(plugin, key(), {fo4::FormKey::parse("000124:Fallout4.esm"), 1}), NpcError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
}  // namespace sec_test_npc_lists

namespace sec_test_npc_attack_data_rows {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes;
namespace {
constexpr auto k_npc = fo4::Signature::from_string("NPC_");
constexpr auto k_atkd = fo4::Signature::from_string("ATKD");
constexpr auto k_spel = fo4::Signature::from_string("SPEL");
struct RowExpectation {
  std::string path;
  std::size_t offset;
  fo4::schema::ScalarStorage storage;
};
const std::array k_scalar_rows{
    RowExpectation{"NPC_\\AttackDamageMult", 0, fo4::schema::ScalarStorage::f32}, RowExpectation{"NPC_\\AttackChance", 4, fo4::schema::ScalarStorage::f32},
    RowExpectation{"NPC_\\AttackFlags", 12, fo4::schema::ScalarStorage::u32}, RowExpectation{"NPC_\\AttackAngle", 16, fo4::schema::ScalarStorage::f32},
    RowExpectation{"NPC_\\StrikeAngle", 20, fo4::schema::ScalarStorage::f32},
    RowExpectation{"NPC_\\AttackKnockdown", 28, fo4::schema::ScalarStorage::f32},
    RowExpectation{"NPC_\\AttackRecoveryTime", 32, fo4::schema::ScalarStorage::f32},
    RowExpectation{"NPC_\\AttackActionPointsMult", 36, fo4::schema::ScalarStorage::f32},
    RowExpectation{"NPC_\\AttackStaggerOffset", 40, fo4::schema::ScalarStorage::i32}, };
fo4::FormKey key(std::uint32_t local) {
  char text[64];
  std::snprintf(text, sizeof(text), "%06X:Patch.esp", local);
  return fo4::FormKey::parse(text);
}
fo4::FormKey npc_key() { return key(0x000800); }
fo4::FormKey spel_key() { return key(0x000A00); }
fo4::schema::ScalarFieldDescriptor scalar(std::string_view path) { return fo4::schema::scalar_field_descriptor(path).value(); }
fo4::schema::FormLinkFieldDescriptor link(std::string_view path) { return fo4::schema::formlink_field_descriptor(path).value(); }
std::uint32_t read_u32(const Bytes& data, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) { value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset + i])) << (8 * i); }
  return value;
}
Bytes atkd(float damage_mult = 1.5f) {
  ByteWriter out;
  out.f32(damage_mult);
  out.f32(0.5f);
  out.u32(0);
  out.u32(3);
  out.f32(30.0f);
  out.f32(15.0f);
  out.u32(0);
  out.f32(0.25f);
  out.f32(1.25f);
  out.f32(0.5f);
  out.i32(-2);
  return out.bytes;
}
void add_group(ByteWriter& out, std::string_view signature, const std::vector<std::uint32_t>& locals) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  for (const auto local : locals) {
    const auto record = fo4::test::begin_record(out, signature, 0, local);
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
}
std::vector<std::byte> make_plugin(const std::vector<Bytes>& instances) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x911, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "NPC_", 0);
  const auto record = fo4::test::begin_record(out, "NPC_", 0, 0x000800);
  for (const auto& instance : instances) { fo4::test::write_subrecord(out, "ATKD", instance); }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  add_group(out, "SPEL", {0x00000A00u});
  add_group(out, "WEAP", {0x00000A01u});
  return out.bytes;
}
Bytes attack_payload(const fo4::Plugin& plugin, std::size_t index) {
  const auto* record = fo4::find_record(plugin, npc_key());
  if (record == nullptr) return {};
  std::size_t seen = 0;
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature != k_atkd) continue;
    if (seen == index) return subrecord.data;
    ++seen;
  }
  return {};
}
std::string read_member(const fo4::Plugin& plugin, std::string_view path, std::size_t index) {
  const auto field = scalar(path);
  const auto* record = fo4::find_record(plugin, npc_key());
  if (record == nullptr) return "absent";
  const auto resolved = fo4::schema::resolve_field_slots( *record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
  if (index >= resolved.slots.size() || !resolved.slots[index].valid) return "absent";
  const auto slot = resolved.slots[index];
  return fo4::schema::decode_scalar( fo4::schema::scalar_slot_bytes(record->subrecords[slot.subrecord].data, slot, field.scalar), field.scalar);
}
Bytes text_bytes(std::string_view text) {
  Bytes out;
  for (const char ch : text) { out.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch))); }
  out.push_back(std::byte{0});
  return out;
}
std::vector<std::byte> make_attack_extra_plugin(bool short_slot = false) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x911, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "NPC_", 0);
  const auto record = fo4::test::begin_record(out, "NPC_", 0, 0x000800);
  fo4::test::write_subrecord(out, "ATKD", atkd());
  fo4::test::write_subrecord(out, "ATKE", text_bytes("event_a"));
  fo4::test::write_subrecord(out, "ATKW", short_slot ? Bytes(2, std::byte{0}) : u32_bytes(0x00000A01u));
  fo4::test::write_subrecord(out, "ATKS", u32_bytes(0x00000A02u));
  fo4::test::write_subrecord(out, "ATKT", text_bytes("desc"));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  add_group(out, "EQUP", {0x00000A01u, 0x00000A02u, 0x00000A03u});
  add_group(out, "SPEL", {0x00000A00u});
  return out.bytes;
}
std::vector<std::uint32_t> raws(const fo4::Plugin& plugin, fo4::Signature signature) {
  std::vector<std::uint32_t> out;
  const auto* record = fo4::find_record(plugin, npc_key());
  if (record == nullptr) return out;
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature != signature) continue;
    std::uint32_t value = 0;
    const std::size_t width = subrecord.data.size() < 4 ? subrecord.data.size() : 4;
    for (std::size_t i = 0; i < width; ++i) { value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(subrecord.data[i])) << (8 * i); }
    out.push_back(value);
  }
  return out;
}
std::string text_at(const fo4::Plugin& plugin, fo4::Signature signature) {
  const auto* record = fo4::find_record(plugin, npc_key());
  if (record == nullptr) return "absent";
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature != signature) continue;
    std::string out;
    for (const auto byte : subrecord.data) {
      const char ch = std::to_integer<char>(byte);
      if (ch == '\0') break;
      out.push_back(ch);
    }
    return out;
  }
  return "absent";
}
}  // namespace
TEST(NpcAttackDataRows, RowsDeclareEveryAttackDataMember) {
  for (const auto& expected : k_scalar_rows) {
    const auto field = scalar(expected.path);
    EXPECT_EQ(field.record, k_npc) << expected.path;
    EXPECT_EQ(field.scalar.subrecord, k_atkd) << expected.path;
    EXPECT_EQ(field.scalar.offset, expected.offset) << expected.path;
    EXPECT_EQ(field.scalar.storage, expected.storage) << expected.path;
    EXPECT_EQ(field.scalar.payload_size, 44u) << expected.path;
    EXPECT_TRUE(field.scalar.address.repeated) << expected.path;
    EXPECT_TRUE(field.scalar.embedded) << expected.path;
    EXPECT_FALSE(field.can_insert) << expected.path;
    EXPECT_TRUE(fo4::schema::scalar_field_descriptor(k_npc, expected.path).has_value()) << expected.path;
  }
  const auto spell = link("NPC_\\AttackSpell");
  EXPECT_EQ(spell.record, k_npc);
  EXPECT_EQ(spell.subrecord, k_atkd);
  EXPECT_EQ(spell.offset, 8u);
  EXPECT_TRUE(spell.nullable);
  EXPECT_TRUE(spell.address.repeated);
  EXPECT_EQ(spell.payload_sizes[0], 44u);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(spell, k_spel));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(spell, fo4::Signature::from_string("WEAP")));
}
TEST(NpcAttackDataRows, MembersReadAndWriteAtTheirOwnOffsets) {
  auto plugin = fo4::read_plugin(make_plugin({atkd()}), "Patch.esp");
  EXPECT_EQ(read_member(plugin, "NPC_\\AttackDamageMult", 0), "1.5");
  EXPECT_EQ(read_member(plugin, "NPC_\\AttackChance", 0), "0.5");
  EXPECT_EQ(read_member(plugin, "NPC_\\AttackFlags", 0), "3");
  EXPECT_EQ(read_member(plugin, "NPC_\\StrikeAngle", 0), "15");
  EXPECT_EQ(read_member(plugin, "NPC_\\AttackStaggerOffset", 0), "-2");
  EXPECT_EQ(read_u32(attack_payload(plugin, 0), 8), 0u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\AttackDamageMult"), 0, "2.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\AttackFlags"), 0, "5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\AttackStaggerOffset"), 0, "-7"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, npc_key(), link("NPC_\\AttackSpell"), 0, spel_key()), fo4::FormLinkFieldMutationStatus::updated);
  const auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(read_member(after, "NPC_\\AttackDamageMult", 0), "2.5");
  EXPECT_EQ(read_member(after, "NPC_\\AttackFlags", 0), "5");
  EXPECT_EQ(read_member(after, "NPC_\\AttackStaggerOffset", 0), "-7");
  EXPECT_EQ(read_member(after, "NPC_\\AttackChance", 0), "0.5");
  EXPECT_EQ(read_member(after, "NPC_\\AttackAngle", 0), "30");
  const auto payload = attack_payload(after, 0);
  ASSERT_EQ(payload.size(), 44u);
  EXPECT_EQ(read_u32(payload, 8), 0x00000A00u);
  EXPECT_EQ(read_u32(payload, 4), 0x3F000000u);
  EXPECT_EQ(read_u32(payload, 16), 0x41F00000u);
  EXPECT_EQ(read_u32(payload, 12), 5u);
  EXPECT_EQ(read_u32(payload, 40), 0xFFFFFFF9u);
}
TEST(NpcAttackDataRows, SecondAttackInstanceIsAddressedByIndex) {
  auto plugin = fo4::read_plugin(make_plugin({atkd(), atkd(4.5f)}), "Patch.esp");
  EXPECT_EQ(read_member(plugin, "NPC_\\AttackDamageMult", 0), "1.5");
  EXPECT_EQ(read_member(plugin, "NPC_\\AttackDamageMult", 1), "4.5");
  EXPECT_EQ(read_member(plugin, "NPC_\\AttackDamageMult", 2), "absent");
  EXPECT_EQ(read_u32(attack_payload(plugin, 1), 8), 0u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\AttackDamageMult"), 1, "7.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, npc_key(), link("NPC_\\AttackSpell"), 1, spel_key()), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\AttackDamageMult"), 2, "9.5"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(attack_payload(after, 0), atkd());
  const auto second = attack_payload(after, 1);
  ASSERT_EQ(second.size(), 44u);
  EXPECT_EQ(read_u32(second, 0), 0x40F00000u);
  EXPECT_EQ(read_u32(second, 8), 0x00000A00u);
  EXPECT_EQ(read_u32(second, 12), 3u);
  EXPECT_EQ(attack_payload(after, 2), Bytes{});
}
TEST(NpcAttackDataRows, ShortPayloadHidesEveryMember) {
  auto plugin = fo4::read_plugin(make_plugin({Bytes(24, std::byte{0})}), "Patch.esp");
  for (const auto& expected : k_scalar_rows) { EXPECT_EQ(read_member(plugin, expected.path, 0), "absent") << expected.path; }
  EXPECT_EQ(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\AttackFlags"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, npc_key(), link("NPC_\\AttackSpell"), 0, spel_key()), fo4::schema::FormLinkFieldError);
  const auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(attack_payload(after, 0), Bytes(24, std::byte{0}));
}
TEST(NpcAttackDataRows, WrongTargetTypeAndUnsupportedValuesAreRefused) {
  auto plugin = fo4::read_plugin(make_plugin({atkd()}), "Patch.esp");
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, npc_key(), link("NPC_\\AttackSpell"), 0, key(0x000A01)), fo4::schema::FormLinkFieldError);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, npc_key(), link("NPC_\\AttackSpell"), 1, fo4::FormKey{}),
            fo4::FormLinkFieldMutationStatus::subrecord_missing);
  EXPECT_THROW(fo4::set_record_scalar(plugin, npc_key(), scalar("NPC_\\AttackFlags"), 0, "4294967296"), fo4::schema::ScalarError);
  EXPECT_EQ(attack_payload(plugin, 0), atkd());
}
TEST(NpcAttackDataRows, SlotAndTextRowsSitBesideTheAttackStruct) {
  const auto weapon = link("NPC_\\AttackWeaponSlot");
  EXPECT_EQ(weapon.record, k_npc);
  EXPECT_EQ(weapon.subrecord, fo4::Signature::from_string("ATKW"));
  EXPECT_EQ(weapon.offset, 0u);
  EXPECT_FALSE(weapon.nullable);
  EXPECT_TRUE(weapon.address.repeated);
  EXPECT_EQ(weapon.payload_sizes[0], 4u);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(weapon, fo4::Signature::from_string("EQUP")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(weapon, k_spel));
  const auto required = link("NPC_\\AttackRequiredSlot");
  EXPECT_EQ(required.subrecord, fo4::Signature::from_string("ATKS"));
  EXPECT_EQ(required.offset, 0u);
  EXPECT_FALSE(required.nullable);
  EXPECT_TRUE(required.address.repeated);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(required, fo4::Signature::from_string("EQUP")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(required, k_spel));
  const auto event = scalar("NPC_\\AttackEvent");
  EXPECT_EQ(event.record, k_npc);
  EXPECT_EQ(event.scalar.subrecord, fo4::Signature::from_string("ATKE"));
  EXPECT_EQ(event.scalar.storage, fo4::schema::ScalarStorage::zstring);
  EXPECT_TRUE(event.scalar.address.repeated);
  EXPECT_FALSE(event.scalar.embedded);
  EXPECT_FALSE(event.can_insert);
  const auto description = scalar("NPC_\\AttackDescription");
  EXPECT_EQ(description.scalar.subrecord, fo4::Signature::from_string("ATKT"));
  EXPECT_EQ(description.scalar.storage, fo4::schema::ScalarStorage::zstring);
  EXPECT_TRUE(description.scalar.address.repeated);
}
TEST(NpcAttackDataRows, SlotAndTextRowsReadWriteAndRefuseForeignTargets) {
  auto plugin = fo4::read_plugin(make_attack_extra_plugin(), "Patch.esp");
  EXPECT_EQ(raws(plugin, fo4::Signature::from_string("ATKW")), (std::vector<std::uint32_t>{0x00000A01u}));
  EXPECT_EQ(raws(plugin, fo4::Signature::from_string("ATKS")), (std::vector<std::uint32_t>{0x00000A02u}));
  EXPECT_EQ(text_at(plugin, fo4::Signature::from_string("ATKE")), "event_a");
  EXPECT_EQ(text_at(plugin, fo4::Signature::from_string("ATKT")), "desc");
  EXPECT_EQ(fo4::record_field_count(plugin, npc_key(), link("NPC_\\AttackWeaponSlot")), 1u);
  EXPECT_EQ(fo4::record_field_count(plugin, npc_key(), link("NPC_\\AttackRequiredSlot")), 1u);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, npc_key(), link("NPC_\\AttackWeaponSlot"), 0, key(0x000A03)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, npc_key(), link("NPC_\\AttackRequiredSlot"), 0, key(0x000A03)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, npc_key(), scalar("NPC_\\AttackEvent"), 0, "event_b"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, npc_key(), scalar("NPC_\\AttackDescription"), 0, "desc2"), fo4::ScalarMutationStatus::updated);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, npc_key(), link("NPC_\\AttackWeaponSlot"), 0, key(0x000A00)), fo4::schema::FormLinkFieldError);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, npc_key(), link("NPC_\\AttackRequiredSlot"), 1, key(0x000A03)),
            fo4::FormLinkFieldMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_string(plugin, npc_key(), scalar("NPC_\\AttackEvent"), 1, "event_c"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(raws(after, fo4::Signature::from_string("ATKW")), (std::vector<std::uint32_t>{0x00000A03u}));
  EXPECT_EQ(raws(after, fo4::Signature::from_string("ATKS")), (std::vector<std::uint32_t>{0x00000A03u}));
  EXPECT_EQ(text_at(after, fo4::Signature::from_string("ATKE")), "event_b");
  EXPECT_EQ(text_at(after, fo4::Signature::from_string("ATKT")), "desc2");
  EXPECT_EQ(attack_payload(after, 0), atkd());
}
TEST(NpcAttackDataRows, ShortSlotPayloadIsRefused) {
  auto plugin = fo4::read_plugin(make_attack_extra_plugin(true), "Patch.esp");
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, npc_key(), link("NPC_\\AttackWeaponSlot"), 0, key(0x000A03)), fo4::schema::FormLinkFieldError);
  EXPECT_EQ(raws(plugin, fo4::Signature::from_string("ATKW")), (std::vector<std::uint32_t>{0x00000000u}));
  const auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(raws(after, fo4::Signature::from_string("ATKW")).size(), 1u);
  EXPECT_EQ(text_at(after, fo4::Signature::from_string("ATKE")), "event_a");
}
}  // namespace sec_test_npc_attack_data_rows
