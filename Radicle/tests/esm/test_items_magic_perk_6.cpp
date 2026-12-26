#include "esm_test_helpers.hpp"
#include "fo4/forms/leveled_list.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/schema/ctda.hpp"
#include <format>
#include <functional>

namespace sec_test_leveled_list {
namespace {
struct Sub {
  std::string_view signature;
  std::vector<std::byte> data;
};
struct Rec {
  std::string_view signature;
  std::uint32_t form_id;
  std::vector<Sub> subs;
  std::uint16_t form_version{131};
};
constexpr std::uint32_t k_item_list = 0x02000800;
constexpr std::uint32_t k_npc_list = 0x02000801;
constexpr std::uint32_t k_empty_list = 0x02000802;
constexpr std::uint32_t k_plain_record = 0x02000803;
constexpr std::uint32_t k_npc_target = 0x02000810;
constexpr std::uint32_t k_spell_list = 0x02000804;
std::vector<std::byte> text(std::string_view value) {
  std::vector<std::byte> out;
  for (const char ch : value) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  out.push_back(std::byte{0});
  return out;
}
std::vector<std::byte> one(std::uint8_t value) { return {std::byte{value}}; }
std::vector<std::byte> four(std::uint32_t value) {
  fo4::test::ByteWriter out;
  out.u32(value);
  return out.bytes;
}
std::vector<std::byte> lvlo(std::uint16_t level, std::array<std::uint8_t, 2> reserved, std::uint32_t form_id, std::uint16_t count, std::uint8_t chance_none,
                            std::uint8_t tail) {
  fo4::test::ByteWriter out;
  out.u16(level);
  out.u8(reserved[0]);
  out.u8(reserved[1]);
  out.u32(form_id);
  out.u16(count);
  out.u8(chance_none);
  out.u8(tail);
  return out.bytes;
}
std::vector<std::byte> coed(std::uint32_t owner, std::uint32_t global_or_rank, float condition) {
  fo4::test::ByteWriter out;
  out.u32(owner);
  out.u32(global_or_rank);
  out.f32(condition);
  return out.bytes;
}
std::vector<std::byte> make_plugin(const std::vector<Rec>& records) {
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
  fo4::test::write_subrecord(out, "MAST", std::string_view{"MagicMaster.esp\0", 16});
  fo4::test::write_subrecord(out, "DATA", master_data.bytes);
  fo4::test::end_record(out, tes4);
  for (const auto& rec : records) {
    const auto group = fo4::test::begin_group(out, rec.signature, 0);
    const auto record = fo4::test::begin_record(out, rec.signature, 0, rec.form_id, rec.form_version);
    for (const auto& sub : rec.subs) { fo4::test::write_subrecord(out, sub.signature, sub.data); }
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
std::vector<Sub> item_list_subs() {
  auto keyword = four(0x01000123);
  const auto chance = four(50);
  keyword.insert(keyword.end(), chance.begin(), chance.end());
  return {
      {"EDID", text("RadicleItemList")}, {"OBND", std::vector<std::byte>(12, std::byte{0x44})}, {"LVLD", one(25)}, {"LVLM", one(0)}, {"LVLF", one(5)},
      {"LVLG", four(0x01000456)}, {"LLCT", one(2)}, {"LVLO", lvlo(5, {0xAA, 0xBB}, 0x01000123, 2, 7, 0xCC)}, {"COED", coed(0, 0x12345678, 0.5f)},
      {"LVLO", lvlo(10, {0x11, 0x22}, k_empty_list, 1, 0, 0x33)}, {"LLKC", keyword}, {"LVSG", four(0x01000456)}, {"ONAM", text("Override")},
      {"UNAM", {std::byte{0xDE}, std::byte{0xAD}, std::byte{0xBE}}}, };
}
std::vector<Sub> npc_list_subs() {
  return {
      {"EDID", text("RadicleNpcList")}, {"OBND", std::vector<std::byte>(12, std::byte{0x55})}, {"LVLD", one(10)}, {"LVLM", one(0)}, {"LVLF", one(4)},
      {"LLCT", one(1)}, {"LVLO", lvlo(1, {0, 0}, 0x01000123, 1, 10, 0)}, };
}
std::vector<Sub> empty_list_subs() {
  return {
      {"EDID", text("RadicleEmptyList")}, {"LVLD", one(0)}, {"LVLM", one(0)}, {"LVLF", one(0)}, {"LLCT", one(0)}, };
}
std::vector<std::byte> standard_plugin() {
  return make_plugin({
      {"LVLI", k_item_list, item_list_subs()}, {"LVLN", k_npc_list, npc_list_subs()}, {"LVLI", k_empty_list, empty_list_subs()},
      {"NPC_", k_npc_target, {{"EDID", text("RadicleNpcTarget")}}}, });
}
std::vector<std::byte> item_plugin(std::vector<Sub> subs) {
  return make_plugin({{"LVLI", k_item_list, std::move(subs)}});
}
const fo4::Subrecord* find_subrecord(const fo4::Record& record, std::string_view signature) {
  const auto wanted = fo4::Signature::from_string(signature);
  for (const auto& subrecord : record.subrecords) { if (subrecord.signature == wanted) return &subrecord; }
  return nullptr;
}
fo4::FormKey item_key() { return fo4::FormKey::parse("000800:Patch.esp"); }
}  // namespace
TEST(LeveledList, DecodesItemHeaderEntriesAndExtraData) {
  auto plugin = fo4::read_plugin(standard_plugin(), "Patch.esp");
  const auto list = fo4::forms::decode_leveled_list(plugin, item_key());
  EXPECT_EQ(list.chance_none, 25u);
  EXPECT_EQ(list.max_count, 0u);
  EXPECT_EQ(list.flags, 5u);
  ASSERT_TRUE(list.use_global.has_value());
  EXPECT_EQ(*list.use_global, fo4::FormKey::parse("000456:MagicMaster.esp"));
  ASSERT_TRUE(list.epic_loot_chance.has_value());
  EXPECT_EQ(*list.epic_loot_chance, fo4::FormKey::parse("000456:MagicMaster.esp"));
  ASSERT_TRUE(list.override_name.has_value());
  EXPECT_EQ(list.override_name->inline_text(), "Override");
  ASSERT_EQ(list.entries.size(), 2u);
  const auto& first = list.entries[0];
  EXPECT_EQ(first.level, 5u);
  EXPECT_EQ(first.item, fo4::FormKey::parse("000123:MagicMaster.esp"));
  EXPECT_EQ(first.count, 2u);
  EXPECT_EQ(first.chance_none, 7u);
  EXPECT_EQ(first.reserved_before_form_id[0], std::byte{0xAA});
  EXPECT_EQ(first.reserved_before_form_id[1], std::byte{0xBB});
  EXPECT_EQ(first.reserved_tail, std::byte{0xCC});
  ASSERT_TRUE(first.extra.has_value());
  EXPECT_TRUE(first.extra->owner.owner().empty());
  EXPECT_EQ(first.extra->global_or_rank, 0x12345678u);
  EXPECT_FLOAT_EQ(first.extra->item_condition, 0.5f);
  EXPECT_EQ(list.entries[1].item, fo4::FormKey::parse("000802:Patch.esp"));
  EXPECT_FALSE(list.entries[1].extra.has_value());
}
TEST(LeveledList, DecodesLeveledNpcAndEmptyList) {
  auto plugin = fo4::read_plugin(standard_plugin(), "Patch.esp");
  const auto npc = fo4::forms::decode_leveled_list(plugin, fo4::FormKey::parse("000801:Patch.esp"));
  EXPECT_EQ(npc.chance_none, 10u);
  EXPECT_EQ(npc.flags, 4u);
  EXPECT_FALSE(npc.use_global.has_value());
  EXPECT_FALSE(npc.override_name.has_value());
  ASSERT_EQ(npc.entries.size(), 1u);
  EXPECT_EQ(npc.entries[0].item, fo4::FormKey::parse("000123:MagicMaster.esp"));
  EXPECT_FALSE(npc.entries[0].extra.has_value());
  const auto empty = fo4::forms::decode_leveled_list(plugin, fo4::FormKey::parse("000802:Patch.esp"));
  EXPECT_TRUE(empty.entries.empty());
}
TEST(LeveledList, ReplaceKeepsOpaqueSubrecordsAndWritesLlctEqualToEntries) {
  auto plugin = fo4::read_plugin(standard_plugin(), "Patch.esp");
  const auto key = item_key();
  const auto* before = fo4::find_record(plugin, key);
  ASSERT_NE(before, nullptr);
  const auto opaque = find_subrecord(*before, "UNAM")->data;
  const auto keywords = find_subrecord(*before, "LLKC")->data;
  std::vector<fo4::forms::LeveledListEntry> entries(3);
  entries[0].item = fo4::FormKey::parse("000123:MagicMaster.esp");
  entries[0].level = 20;
  entries[0].count = 3;
  entries[0].extra = fo4::forms::LeveledListExtraData{fo4::FormKey::parse("000810:Patch.esp"), 7u, 1.25f};
  entries[1].item = fo4::FormKey::parse("000777:MagicMaster.esp");
  entries[1].level = 30;
  entries[2].item = fo4::FormKey::parse("000810:Patch.esp");
  ASSERT_TRUE(fo4::forms::replace_leveled_list_entries(plugin, key, entries));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto decoded = fo4::forms::decode_leveled_list(reread, key);
  const std::vector<fo4::forms::LeveledListEntry> sorted{entries[2], entries[0], entries[1]};
  EXPECT_EQ(decoded.entries, sorted);
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  const auto* count = find_subrecord(*record, "LLCT");
  ASSERT_NE(count, nullptr);
  EXPECT_EQ(std::to_integer<std::uint8_t>(count->data[0]), 3u);
  EXPECT_EQ(find_subrecord(*record, "UNAM")->data, opaque);
  EXPECT_EQ(find_subrecord(*record, "LLKC")->data, keywords);
  EXPECT_NE(find_subrecord(*record, "ONAM"), nullptr);
}
TEST(LeveledList, InsertRemoveAndSetKeepEntriesOrderedAndLlctCurrent) {
  auto plugin = fo4::read_plugin(standard_plugin(), "Patch.esp");
  const auto key = item_key();
  const auto before = fo4::forms::decode_leveled_list(plugin, key).entries;
  ASSERT_EQ(before.size(), 2u);
  fo4::forms::LeveledListEntry added;
  added.level = 20;
  added.item = fo4::FormKey::parse("000123:MagicMaster.esp");
  added.count = 3;
  added.chance_none = 4;
  ASSERT_TRUE(fo4::forms::insert_leveled_list_entry(plugin, key, 1, added));
  auto decoded = fo4::forms::decode_leveled_list(plugin, key).entries;
  ASSERT_EQ(decoded.size(), 3u);
  EXPECT_EQ(decoded[0], before[0]);
  EXPECT_EQ(decoded[1], before[1]);
  EXPECT_EQ(decoded[2], added);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(fo4::forms::decode_leveled_list(reread, key).entries.size(), 3u);
  ASSERT_TRUE(fo4::forms::remove_leveled_list_entry(plugin, key, 0));
  decoded = fo4::forms::decode_leveled_list(plugin, key).entries;
  ASSERT_EQ(decoded.size(), 2u);
  EXPECT_EQ(decoded[0], before[1]);
  EXPECT_EQ(decoded[1], added);
  ASSERT_TRUE(fo4::forms::set_leveled_list_entry(plugin, key, 0, before[0]));
  decoded = fo4::forms::decode_leveled_list(plugin, key).entries;
  EXPECT_EQ(decoded[0], before[0]);
  EXPECT_EQ(decoded[1], added);
  EXPECT_THROW(fo4::forms::insert_leveled_list_entry(plugin, key, 3, added), fo4::forms::LeveledListError);
  EXPECT_THROW(fo4::forms::remove_leveled_list_entry(plugin, key, 2), fo4::forms::LeveledListError);
  EXPECT_THROW(fo4::forms::set_leveled_list_entry(plugin, key, 2, added), fo4::forms::LeveledListError);
}
TEST(LeveledList, EditsOnLeveledNpcUseTheSameEntryPath) {
  auto plugin = fo4::read_plugin(standard_plugin(), "Patch.esp");
  const auto key = fo4::FormKey::parse("000801:Patch.esp");
  fo4::forms::LeveledListEntry added;
  added.item = fo4::FormKey::parse("000810:Patch.esp");
  ASSERT_TRUE(fo4::forms::insert_leveled_list_entry(plugin, key, 1, added));
  ASSERT_TRUE(fo4::forms::set_leveled_list_settings(plugin, key, 60, 0, 1));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto npc = fo4::forms::decode_leveled_list(reread, key);
  EXPECT_EQ(npc.chance_none, 60u);
  EXPECT_EQ(npc.flags, 1u);
  ASSERT_EQ(npc.entries.size(), 2u);
  EXPECT_EQ(npc.entries[1].item, added.item);
}
TEST(LeveledList, SettingsEditKeepsEntriesAndOpaqueSubrecords) {
  auto plugin = fo4::read_plugin(standard_plugin(), "Patch.esp");
  const auto key = item_key();
  const auto before = fo4::forms::decode_leveled_list(plugin, key);
  ASSERT_TRUE(fo4::forms::set_leveled_list_settings(plugin, key, 50, 0, 3));
  const auto after = fo4::forms::decode_leveled_list( fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp"), key);
  EXPECT_EQ(after.chance_none, 50u);
  EXPECT_EQ(after.flags, 3u);
  EXPECT_EQ(after.entries, before.entries);
  EXPECT_EQ(after.use_global, before.use_global);
}
TEST(LeveledList, SettingsRejectFlagBitsOutsideTheDefinedMask) {
  auto plugin = fo4::read_plugin(standard_plugin(), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_THROW(fo4::forms::set_leveled_list_settings(plugin, item_key(), 50, 0, 0x08), fo4::forms::LeveledListError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(LeveledList, NoOpReplacementDoesNotDirtyAParsedPlugin) {
  auto plugin = fo4::read_plugin(standard_plugin(), "Patch.esp");
  const auto key = item_key();
  const auto decoded = fo4::forms::decode_leveled_list(plugin, key);
  const auto original = fo4::test::original_bytes(plugin);
  ASSERT_TRUE(fo4::forms::replace_leveled_list_entries(plugin, key, decoded.entries));
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(LeveledList, MalformedRecordsFailClosed) {
  const auto with = [](std::initializer_list<Sub> extra) {
    std::vector<Sub> subs = {{"EDID", text("Bad")}, {"LVLD", one(0)}, {"LVLM", one(0)}, {"LVLF", one(0)}};
    subs.insert(subs.end(), extra);
    return subs;
  };
  struct Case {
    const char* name;
    std::vector<Sub> subs;
  };
  const std::vector<Case> cases = {
      {"short LVLO", with({{"LLCT", one(1)}, {"LVLO", std::vector<std::byte>(11)}})},
      {"COED before any LVLO", with({{"LLCT", one(0)}, {"COED", coed(0, 0, 1.0f)}})}, {"two COED for one LVLO",
       with({{"LLCT", one(1)}, {"LVLO", lvlo(1, {0, 0}, 0x01000123, 1, 0, 0)}, {"COED", coed(0, 0, 1.0f)}, {"COED", coed(0, 0, 1.0f)}})}, {"short COED",
       with({{"LLCT", one(1)}, {"LVLO", lvlo(1, {0, 0}, 0x01000123, 1, 0, 0)}, {"COED", std::vector<std::byte>(11)}})}, {"LLCT below entry count",
       with({{"LLCT", one(0)}, {"LVLO", lvlo(1, {0, 0}, 0x01000123, 1, 0, 0)}})}, {"LLCT above entry count",
       with({{"LLCT", one(2)}, {"LVLO", lvlo(1, {0, 0}, 0x01000123, 1, 0, 0)}})},
      {"entries without LLCT", with({{"LVLO", lvlo(1, {0, 0}, 0x01000123, 1, 0, 0)}})}, {"duplicate LLCT", with({{"LLCT", one(0)}, {"LLCT", one(0)}})},
      {"duplicate LVLD", with({{"LVLD", one(0)}, {"LLCT", one(0)}})}, {"short LVLG", with({{"LVLG", std::vector<std::byte>(3)}, {"LLCT", one(0)}})},
      {"null LVLO FormID", with({{"LLCT", one(1)}, {"LVLO", lvlo(1, {0, 0}, 0, 1, 0, 0)}})}, };
  for (const auto& test_case : cases) {
    SCOPED_TRACE(test_case.name);
    auto plugin = fo4::read_plugin(item_plugin(test_case.subs), "Patch.esp");
    EXPECT_THROW(fo4::forms::decode_leveled_list(plugin, item_key()), fo4::forms::LeveledListError);
  }
}
TEST(LeveledList, RejectsNonLeveledAndMissingRecords) {
  auto plugin = fo4::read_plugin( make_plugin({{"MISC", k_plain_record, {{"EDID", text("Plain")}}}}), "Patch.esp");
  EXPECT_THROW(fo4::forms::decode_leveled_list(plugin, fo4::FormKey::parse("000803:Patch.esp")), fo4::forms::LeveledListError);
  EXPECT_THROW(fo4::forms::decode_leveled_list(plugin, fo4::FormKey::parse("000999:Patch.esp")), fo4::forms::LeveledListError);
}
TEST(LeveledList, RejectsOverlongEntryReplacement) {
  auto plugin = fo4::read_plugin(standard_plugin(), "Patch.esp");
  std::vector<fo4::forms::LeveledListEntry> too_many(256);
  for (auto& entry : too_many) { entry.item = fo4::FormKey::parse("000810:Patch.esp"); }
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_THROW(fo4::forms::replace_leveled_list_entries(plugin, item_key(), too_many), fo4::forms::LeveledListError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(LeveledList, ChangingAnExistingEntryDoesNotRecheckItsMissingTarget) {
  auto plugin = fo4::read_plugin( item_plugin({{"EDID", text("RadicleItemList")}, {"LLCT", one(1)}, {"LVLO", lvlo(1, {0, 0}, 0x02000900, 1, 0, 0)}}),
      "Patch.esp");
  auto entry = fo4::forms::decode_leveled_list(plugin, item_key()).entries.front();
  entry.level = 7;
  ASSERT_TRUE(fo4::forms::set_leveled_list_entry(plugin, item_key(), 0, entry));
  EXPECT_EQ(fo4::forms::decode_leveled_list(plugin, item_key()).entries.front().level, 7u);
  fo4::forms::LeveledListEntry added;
  added.item = fo4::FormKey::parse("000901:Patch.esp");
  EXPECT_THROW(fo4::forms::insert_leveled_list_entry(plugin, item_key(), 1, added), fo4::forms::LeveledListError);
}
namespace {
constexpr std::uint32_t k_modern_item_list = 0x02000805;
fo4::forms::LeveledListEntry make_entry(std::uint16_t level, std::string_view form_key, std::uint16_t count = 1, std::uint8_t chance_none = 0) {
  fo4::forms::LeveledListEntry entry;
  entry.level = level;
  entry.item = fo4::FormKey::parse(form_key);
  entry.count = count;
  entry.chance_none = chance_none;
  return entry;
}
std::vector<Sub> legacy_list_subs() {
  return {
      {"EDID", text("Legacy")}, {"LVLD", one(0)}, {"LVLM", one(0)}, {"LVLF", one(0)}, {"LLCT", one(1)}, {"LVLO", lvlo(1, {0, 0}, 0x01000123, 1, 9, 0)}, };
}
}  // namespace
TEST(LeveledList, EntriesSortByLevelThenReferenceAfterTypedEdits) {
  auto plugin = fo4::read_plugin(standard_plugin(), "Patch.esp");
  const auto key = item_key();
  ASSERT_TRUE(fo4::forms::insert_leveled_list_entry(plugin, key, 2, make_entry(10, "000123:MagicMaster.esp")));
  ASSERT_TRUE(fo4::forms::insert_leveled_list_entry(plugin, key, 0, make_entry(1, "000802:Patch.esp")));
  const auto decoded = fo4::forms::decode_leveled_list(plugin, key).entries;
  ASSERT_EQ(decoded.size(), 4u);
  EXPECT_EQ(decoded[0].level, 1u);
  EXPECT_EQ(decoded[1].level, 5u);
  EXPECT_EQ(decoded[2].item, fo4::FormKey::parse("000123:MagicMaster.esp"));
  EXPECT_EQ(decoded[2].level, 10u);
  EXPECT_EQ(decoded[3].item, fo4::FormKey::parse("000802:Patch.esp"));
}
TEST(LeveledList, EqualSortKeysKeepTheirOrderAndSetResortsTheEdit) {
  auto plugin = fo4::read_plugin(standard_plugin(), "Patch.esp");
  const auto key = item_key();
  ASSERT_TRUE(fo4::forms::insert_leveled_list_entry(plugin, key, 1, make_entry(10, "000802:Patch.esp", 1, 9)));
  auto decoded = fo4::forms::decode_leveled_list(plugin, key).entries;
  ASSERT_EQ(decoded.size(), 3u);
  EXPECT_EQ(decoded[1].chance_none, 9u);
  EXPECT_EQ(decoded[2].chance_none, 0u);
  ASSERT_TRUE(fo4::forms::set_leveled_list_entry(plugin, key, 0, make_entry(20, "000123:MagicMaster.esp", 2, 7)));
  decoded = fo4::forms::decode_leveled_list(plugin, key).entries;
  ASSERT_EQ(decoded.size(), 3u);
  EXPECT_EQ(decoded[0].level, 10u);
  EXPECT_EQ(decoded[2].level, 20u);
  EXPECT_EQ(decoded[2].count, 2u);
}
TEST(LeveledList, LegacyFormVersionReportsZeroChanceNoneForLvliAndLvln) {
  auto plugin = fo4::read_plugin( make_plugin({{"LVLI", k_item_list, legacy_list_subs(), 68}, {"LVLN", k_npc_list, legacy_list_subs(), 68},
                   {"LVLI", k_modern_item_list, legacy_list_subs(), 69}, {"LVSP", k_spell_list, legacy_list_subs(), 68}}), "Patch.esp");
  const auto legacy_item = fo4::forms::decode_leveled_list(plugin, item_key());
  EXPECT_EQ(legacy_item.entries.at(0).chance_none, 0u);
  EXPECT_EQ(fo4::forms::decode_leveled_list(plugin, fo4::FormKey::parse("000801:Patch.esp")) .entries.at(0) .chance_none, 0u);
  EXPECT_EQ(fo4::forms::decode_leveled_list(plugin, fo4::FormKey::parse("000805:Patch.esp")) .entries.at(0) .chance_none, 9u);
  EXPECT_EQ(fo4::forms::decode_leveled_list(plugin, fo4::FormKey::parse("000804:Patch.esp")) .entries.at(0) .chance_none, 9u);
}
TEST(LeveledList, LegacyFormVersionEditsWriteZeroChanceNoneAndNoOpStaysIdentical) {
  auto plugin = fo4::read_plugin(make_plugin({{"LVLI", k_item_list, legacy_list_subs(), 68}}), "Patch.esp");
  const auto key = item_key();
  const auto original = fo4::test::original_bytes(plugin);
  ASSERT_TRUE(fo4::forms::replace_leveled_list_entries(plugin, key, fo4::forms::decode_leveled_list(plugin, key).entries));
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
  ASSERT_TRUE(fo4::forms::insert_leveled_list_entry(plugin, key, 1, make_entry(5, "000123:MagicMaster.esp")));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  const auto* lvlo = find_subrecord(*record, "LVLO");
  ASSERT_NE(lvlo, nullptr);
  EXPECT_EQ(lvlo->data[10], std::byte{0});
  EXPECT_EQ(fo4::forms::decode_leveled_list(reread, key).entries.size(), 2u);
}
TEST(LeveledList, SpellListEntriesRefuseExtraData) {
  auto plugin = fo4::read_plugin(make_plugin({{"LVSP", k_spell_list, legacy_list_subs()}}), "Patch.esp");
  const auto key = fo4::FormKey::parse("000804:Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  auto entry = make_entry(2, "000123:MagicMaster.esp");
  entry.extra = fo4::forms::LeveledListExtraData{};
  EXPECT_THROW(fo4::forms::insert_leveled_list_entry(plugin, key, 1, entry), fo4::forms::LeveledListError);
  EXPECT_THROW(fo4::forms::set_leveled_list_entry(plugin, key, 0, entry), fo4::forms::LeveledListError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
  EXPECT_TRUE(fo4::forms::insert_leveled_list_entry(plugin, key, 1, make_entry(2, "000123:MagicMaster.esp")));
}
TEST(LeveledList, SettingsNoOpLeavesTheRecordUnchanged) {
  auto plugin = fo4::read_plugin(standard_plugin(), "Patch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_TRUE(fo4::forms::set_leveled_list_settings(plugin, item_key(), 25, 0, 5));
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(LeveledList, ReplaceAcceptsExactly255EntriesAndRoundTrips) {
  auto plugin = fo4::read_plugin(standard_plugin(), "Patch.esp");
  std::vector<fo4::forms::LeveledListEntry> entries(255);
  for (auto& entry : entries) { entry.item = fo4::FormKey::parse("000810:Patch.esp"); }
  ASSERT_TRUE(fo4::forms::replace_leveled_list_entries(plugin, item_key(), entries));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(fo4::forms::decode_leveled_list(reread, item_key()).entries.size(), 255u);
  const auto* record = fo4::find_record(reread, item_key());
  ASSERT_NE(record, nullptr);
  const auto* count = find_subrecord(*record, "LLCT");
  ASSERT_NE(count, nullptr);
  EXPECT_EQ(std::to_integer<std::uint8_t>(count->data[0]), 0xFFu);
}
TEST(LeveledList, InsertIntoA255EntryListIsRefusedWithoutMutation) {
  auto plugin = fo4::read_plugin(standard_plugin(), "Patch.esp");
  std::vector<fo4::forms::LeveledListEntry> entries(255);
  for (auto& entry : entries) { entry.item = fo4::FormKey::parse("000810:Patch.esp"); }
  ASSERT_TRUE(fo4::forms::replace_leveled_list_entries(plugin, item_key(), entries));
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_THROW(fo4::forms::insert_leveled_list_entry( plugin, item_key(), 255, make_entry(1, "000810:Patch.esp")), fo4::forms::LeveledListError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
  EXPECT_EQ(fo4::forms::decode_leveled_list(plugin, item_key()).entries.size(), 255u);
}
}  // namespace sec_test_leveled_list

namespace sec_test_magic_effects {
namespace {
using Subrecords = std::vector<std::pair<std::string, std::vector<std::byte>>>;
struct Effect {
  std::string effect;
  float magnitude{0.0f};
  std::uint32_t area{0};
  std::uint32_t duration{0};
  bool operator==(const Effect&) const = default;
};
Subrecords subrecords_of(const fo4::Plugin& plugin, std::string_view key) {
  Subrecords out;
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) return out;
  for (const auto& sub : record->subrecords) out.emplace_back(sub.signature.to_string(), sub.data);
  return out;
}
std::vector<std::string> signatures_of(const fo4::Plugin& plugin, std::string_view key) {
  std::vector<std::string> out;
  for (const auto& [signature, data] : subrecords_of(plugin, key)) out.push_back(signature);
  return out;
}
std::string record_signature(const fo4::Plugin& plugin, std::string_view key) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  return record == nullptr ? std::string{} : record->header.signature.to_string();
}
std::string row(const std::string& signature, std::string_view leaf) { return signature + "\\" + std::string(leaf); }
std::size_t list_size(const fo4::Plugin& plugin, std::string_view key, const std::string& path) {
  std::size_t size = 99;
  EXPECT_EQ(fo4::record_list_size(plugin, fo4::FormKey::parse(key), path, size), fo4::FieldStatus::ok);
  return size;
}
std::string field(const fo4::Plugin& plugin, std::string_view key, const std::string& path, std::size_t index) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  EXPECT_NE(record, nullptr);
  std::string text;
  if (record != nullptr) { EXPECT_EQ(fo4::read_record_field(plugin, *record, path, index, text), fo4::FieldStatus::ok); }
  return text;
}
std::vector<Effect> effects_of(const fo4::Plugin& plugin, std::string_view key) {
  const auto signature = record_signature(plugin, key);
  const auto size = list_size(plugin, key, row(signature, "Effects"));
  std::vector<Effect> out;
  for (std::size_t i = 0; i < size; ++i) {
    out.push_back({field(plugin, key, row(signature, "EffectBaseEffect"), i), std::stof(field(plugin, key, row(signature, "EffectMagnitude"), i)),
                   static_cast<std::uint32_t>(std::stoul(field(plugin, key, row(signature, "EffectArea"), i))),
                   static_cast<std::uint32_t>(std::stoul(field(plugin, key, row(signature, "EffectDuration"), i)))});
  }
  return out;
}
void put_effect(fo4::Plugin& plugin, std::string_view key, std::size_t index, const Effect& effect) {
  const auto form_key = fo4::FormKey::parse(key);
  const auto signature = record_signature(plugin, key);
  EXPECT_EQ(fo4::write_record_field(plugin, form_key, row(signature, "EffectBaseEffect"), index, effect.effect), fo4::FieldStatus::ok);
  EXPECT_EQ(fo4::write_record_field(plugin, form_key, row(signature, "EffectMagnitude"), index, std::format("{}", effect.magnitude)), fo4::FieldStatus::ok);
  EXPECT_EQ(fo4::write_record_field(plugin, form_key, row(signature, "EffectArea"), index, std::to_string(effect.area)), fo4::FieldStatus::ok);
  EXPECT_EQ(fo4::write_record_field(plugin, form_key, row(signature, "EffectDuration"), index, std::to_string(effect.duration)), fo4::FieldStatus::ok);
}
void add_effect(fo4::Plugin& plugin, std::string_view key, const Effect& effect) {
  const auto signature = record_signature(plugin, key);
  const auto at = list_size(plugin, key, row(signature, "Effects"));
  ASSERT_EQ(fo4::insert_record_list_element(plugin, fo4::FormKey::parse(key), row(signature, "Effects"), at, nullptr), fo4::FieldStatus::ok);
  put_effect(plugin, key, at, effect);
}
void write_effect(fo4::test::ByteWriter& out, std::uint32_t effect, float magnitude, std::uint32_t area, std::uint32_t duration) {
  fo4::test::ByteWriter efid;
  efid.u32(effect);
  fo4::test::write_subrecord(out, "EFID", efid.bytes);
  fo4::test::ByteWriter efit;
  efit.f32(magnitude);
  efit.u32(area);
  efit.u32(duration);
  fo4::test::write_subrecord(out, "EFIT", efit.bytes);
}
void write_conditions(fo4::test::ByteWriter& out, std::span<const fo4::CtdaCondition> conditions) {
  for (const auto& subrecord : fo4::serialize_ctda_run(conditions)) { fo4::test::write_subrecord(out, subrecord.signature.to_string(), subrecord.data); }
}
void write_sized_subrecord(fo4::test::ByteWriter& out, std::string_view signature, std::size_t size) {
  fo4::test::ByteWriter data;
  for (std::size_t i = 0; i < size; ++i) data.u8(1);
  fo4::test::write_subrecord(out, signature, data.bytes);
}
std::vector<std::byte> effects_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0xB00, 1.0f, 0, 131);
  const auto mgef_group = fo4::test::begin_group(out, "MGEF", 0);
  auto fire = fo4::test::begin_record(out, "MGEF", 0, 0x00000801, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("FireDamage"));
  fo4::test::end_record(out, fire);
  auto frost = fo4::test::begin_record(out, "MGEF", 0, 0x00000802, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("FrostDamage"));
  fo4::test::end_record(out, frost);
  auto shock = fo4::test::begin_record(out, "MGEF", 0, 0x00000803, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("ShockDamage"));
  fo4::test::end_record(out, shock);
  fo4::test::end_group(out, mgef_group);
  const auto spel_group = fo4::test::begin_group(out, "SPEL", 0);
  auto spell = fo4::test::begin_record(out, "SPEL", 0, 0x00000800, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("Spell"));
  write_effect(out, 0x00000801, 1.5f, 2, 3);
  write_effect(out, 0x00000802, 2.5f, 0, 10);
  fo4::CtdaCondition condition;
  condition.function = 72;
  condition.parameter1_string = std::string("Param");
  const std::vector<fo4::CtdaCondition> conditions{condition};
  write_conditions(out, conditions);
  fo4::test::end_record(out, spell);
  auto unexpected = fo4::test::begin_record(out, "SPEL", 0, 0x00000840, 131);
  write_effect(out, 0x00000801, 1.0f, 0, 0);
  fo4::test::write_subrecord(out, "DESC", std::string_view("text"));
  fo4::test::end_record(out, unexpected);
  fo4::test::end_group(out, spel_group);
  const auto alch_group = fo4::test::begin_group(out, "ALCH", 0);
  auto potion = fo4::test::begin_record(out, "ALCH", 0, 0x00000810, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("Potion"));
  write_effect(out, 0x00000801, 1.0f, 0, 0);
  write_effect(out, 0x00000802, 3.0f, 0, 0);
  fo4::test::end_record(out, potion);
  auto empty_potion = fo4::test::begin_record(out, "ALCH", 0, 0x00000811, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("EmptyPotion"));
  fo4::test::end_record(out, empty_potion);
  fo4::test::end_group(out, alch_group);
  const auto ench_group = fo4::test::begin_group(out, "ENCH", 0);
  auto enchantment = fo4::test::begin_record(out, "ENCH", 0, 0x00000820, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("Ench"));
  fo4::test::end_record(out, enchantment);
  fo4::test::end_group(out, ench_group);
  const auto weap_group = fo4::test::begin_group(out, "WEAP", 0);
  auto weapon = fo4::test::begin_record(out, "WEAP", 0, 0x00000830, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("Weapon"));
  fo4::test::end_record(out, weapon);
  fo4::test::end_group(out, weap_group);
  const auto ingr_group = fo4::test::begin_group(out, "INGR", 0);
  auto ingredient = fo4::test::begin_record(out, "INGR", 0, 0x00000850, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("Ingredient"));
  write_effect(out, 0x00000803, 4.0f, 1, 6);
  fo4::test::end_record(out, ingredient);
  fo4::test::end_group(out, ingr_group);
  return out.bytes;
}
std::vector<std::byte> spell_plugin(const std::function<void(fo4::test::ByteWriter&)>& body) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0xB00, 1.0f, 0, 131);
  const auto spel_group = fo4::test::begin_group(out, "SPEL", 0);
  auto spell = fo4::test::begin_record(out, "SPEL", 0, 0x00000800, 131);
  body(out);
  fo4::test::end_record(out, spell);
  fo4::test::end_group(out, spel_group);
  return out.bytes;
}
std::vector<std::byte> master_owned_effect_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm"}, 0, 0xB00, 1.0f, 0, 131);
  const auto spel_group = fo4::test::begin_group(out, "SPEL", 0);
  auto spell = fo4::test::begin_record(out, "SPEL", 0, 0x01000800, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("MasterSpell"));
  fo4::test::end_record(out, spell);
  fo4::test::end_group(out, spel_group);
  return out.bytes;
}
}  // namespace
// Detects: the Effects group and the EffectMagnitude rows must count the same effects, so a mismatch or an EFIT value read from the wrong slot is caught.
TEST(MagicEffects, ReadsSpellEffectsThroughTheGenericRows) {
  auto plugin = fo4::read_plugin(effects_plugin(), "Fx.esp");
  const auto effects = effects_of(plugin, "000800:Fx.esp");
  ASSERT_EQ(effects.size(), 2u);
  EXPECT_EQ(effects[0], (Effect{"000801:Fx.esp", 1.5f, 2u, 3u}));
  EXPECT_EQ(effects[1], (Effect{"000802:Fx.esp", 2.5f, 0u, 10u}));
  EXPECT_EQ(list_size(plugin, "000800:Fx.esp", "SPEL\\EffectMagnitude"), 2u);
  EXPECT_EQ(list_size(plugin, "000811:Fx.esp", "ALCH\\Effects"), 0u);
}
// Detects: ENCH, INGR, SPEL or ALCH losing its Effects group or flat rows, which must stay so an effect can be inserted, edited and removed on every host.
TEST(MagicEffects, EveryEffectHostInsertsEditsAndRemovesAnEffect) {
  for (const auto key : {"000800:Fx.esp", "000810:Fx.esp", "000820:Fx.esp", "000850:Fx.esp"}) {
    SCOPED_TRACE(key);
    auto plugin = fo4::read_plugin(effects_plugin(), "Fx.esp");
    const auto before = effects_of(plugin, key);
    const Effect added{"000803:Fx.esp", 7.5f, 3u, 8u};
    add_effect(plugin, key, added);
    auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Fx.esp");
    const auto after = effects_of(reread, key);
    ASSERT_EQ(after.size(), before.size() + 1);
    EXPECT_EQ(after.back(), added);
    const auto signature = record_signature(reread, key);
    EXPECT_EQ(fo4::remove_record_list_element(reread, fo4::FormKey::parse(key), row(signature, "Effects"), before.size()), fo4::FieldStatus::ok);
    EXPECT_EQ(effects_of(reread, key), before);
  }
}
// Detects: an effect added to a record with no effect block that must land at the end of the record, not ahead of the earlier subrecords.
TEST(MagicEffects, InsertAppendsAtRecordEndWhenRecordHasNoEffects) {
  for (const auto key : {"000820:Fx.esp", "000811:Fx.esp"}) {
    SCOPED_TRACE(key);
    auto plugin = fo4::read_plugin(effects_plugin(), "Fx.esp");
    const auto before = subrecords_of(plugin, key);
    add_effect(plugin, key, {"000801:Fx.esp", 2.0f, 0u, 5u});
    const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Fx.esp");
    const auto after = subrecords_of(reread, key);
    ASSERT_EQ(after.size(), before.size() + 2);
    EXPECT_EQ(Subrecords(after.begin(), after.begin() + static_cast<std::ptrdiff_t>(before.size())), before);
    EXPECT_EQ(after[before.size()].first, "EFID");
    EXPECT_EQ(after.back().first, "EFIT");
    EXPECT_EQ(effects_of(reread, key), (std::vector<Effect>{{"000801:Fx.esp", 2.0f, 0u, 5u}}));
  }
}
// Detects: an effect appended after the last effect that must land past that effect's CTDA run, not between its EFIT and its conditions.
TEST(MagicEffects, InsertAfterTheLastEffectLandsPastItsConditions) {
  auto plugin = fo4::read_plugin(effects_plugin(), "Fx.esp");
  const auto before = subrecords_of(plugin, "000800:Fx.esp");
  add_effect(plugin, "000800:Fx.esp", {"000803:Fx.esp", 7.0f, 3u, 8u});
  const auto after = subrecords_of(plugin, "000800:Fx.esp");
  ASSERT_EQ(after.size(), before.size() + 2);
  EXPECT_EQ(Subrecords(after.begin(), after.begin() + static_cast<std::ptrdiff_t>(before.size())), before);
  EXPECT_EQ(after[before.size()].first, "EFID");
  EXPECT_EQ(after.back().first, "EFIT");
  const auto effects = effects_of(plugin, "000800:Fx.esp");
  ASSERT_EQ(effects.size(), 3u);
  EXPECT_EQ(effects[2], (Effect{"000803:Fx.esp", 7.0f, 3u, 8u}));
}
// Detects: an insert before an existing effect that must land ahead of that effect's EFID, without splitting the earlier effect or reordering the rest.
TEST(MagicEffects, InsertBeforeAnEffectLandsAheadOfItsLeader) {
  auto plugin = fo4::read_plugin(effects_plugin(), "Fx.esp");
  const auto key = "000800:Fx.esp";
  const auto before = subrecords_of(plugin, key);
  ASSERT_EQ(fo4::insert_record_list_element(plugin, fo4::FormKey::parse(key), "SPEL\\Effects", 1, nullptr), fo4::FieldStatus::ok);
  put_effect(plugin, key, 1, {"000803:Fx.esp", 9.0f, 0u, 1u});
  const auto effects = effects_of(plugin, key);
  ASSERT_EQ(effects.size(), 3u);
  EXPECT_EQ(effects[0], (Effect{"000801:Fx.esp", 1.5f, 2u, 3u}));
  EXPECT_EQ(effects[1], (Effect{"000803:Fx.esp", 9.0f, 0u, 1u}));
  EXPECT_EQ(effects[2], (Effect{"000802:Fx.esp", 2.5f, 0u, 10u}));
  const auto after = subrecords_of(plugin, key);
  ASSERT_EQ(after.size(), before.size() + 2);
  EXPECT_EQ(Subrecords(after.begin() + 5, after.end()), Subrecords(before.begin() + 3, before.end()));
}
// Detects: editing an effect through the rows that must keep its CTDA run, which the retired whole-entry set rewrote without conditions.
TEST(MagicEffects, RowWritesKeepTheEffectConditions) {
  auto plugin = fo4::read_plugin(effects_plugin(), "Fx.esp");
  const auto key = "000800:Fx.esp";
  const auto before = signatures_of(plugin, key);
  put_effect(plugin, key, 1, {"000803:Fx.esp", 9.0f, 4u, 1u});
  EXPECT_EQ(signatures_of(plugin, key), before);
  const auto effects = effects_of(plugin, key);
  ASSERT_EQ(effects.size(), 2u);
  EXPECT_EQ(effects[0], (Effect{"000801:Fx.esp", 1.5f, 2u, 3u}));
  EXPECT_EQ(effects[1], (Effect{"000803:Fx.esp", 9.0f, 4u, 1u}));
}
// Detects: a removed effect that must take its CTDA and CIS1 with it, so they do not attach to the previous effect.
TEST(MagicEffects, RemoveTakesTheEffectAndItsConditions) {
  auto plugin = fo4::read_plugin(effects_plugin(), "Fx.esp");
  const auto key = fo4::FormKey::parse("000800:Fx.esp");
  const auto before = subrecords_of(plugin, "000800:Fx.esp");
  ASSERT_GT(before.size(), 5u);
  EXPECT_EQ(fo4::remove_record_list_element(plugin, key, "SPEL\\Effects", 1), fo4::FieldStatus::ok);
  EXPECT_EQ(subrecords_of(plugin, "000800:Fx.esp"), Subrecords(before.begin(), before.begin() + 3));
  auto other = fo4::read_plugin(effects_plugin(), "Fx.esp");
  EXPECT_EQ(fo4::remove_record_list_element(other, key, "SPEL\\Effects", 0), fo4::FieldStatus::ok);
  Subrecords expected{before.front()};
  expected.insert(expected.end(), before.begin() + 3, before.end());
  EXPECT_EQ(subrecords_of(other, "000800:Fx.esp"), expected);
  EXPECT_EQ(effects_of(other, "000800:Fx.esp"), (std::vector<Effect>{{"000802:Fx.esp", 2.5f, 0u, 10u}}));
}
// Detects: removing the last effect that must keep the subrecords ahead of the effect block.
TEST(MagicEffects, RemovingEveryEffectKeepsEarlierSubrecords) {
  auto plugin = fo4::read_plugin(effects_plugin(), "Fx.esp");
  const auto key = fo4::FormKey::parse("000800:Fx.esp");
  const auto edid = subrecords_of(plugin, "000800:Fx.esp").front();
  EXPECT_EQ(fo4::remove_record_list_element(plugin, key, "SPEL\\Effects", 1), fo4::FieldStatus::ok);
  EXPECT_EQ(fo4::remove_record_list_element(plugin, key, "SPEL\\Effects", 0), fo4::FieldStatus::ok);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Fx.esp");
  EXPECT_EQ(subrecords_of(reread, "000800:Fx.esp"), (Subrecords{edid}));
  EXPECT_TRUE(effects_of(reread, "000800:Fx.esp").empty());
}
// Detects: a SPEL whose only subrecord after the effect is a DESC that must leave with the effect, since the greedy group owns every subrecord up to the next leader and a refactor that narrows the span would strand the DESC.
TEST(MagicEffects, RemovingTheLastEffectTakesTheTrailingSubrecordsOfTheGreedyGroup) {
  auto plugin = fo4::read_plugin(effects_plugin(), "Fx.esp");
  const auto key = fo4::FormKey::parse("000840:Fx.esp");
  EXPECT_EQ(signatures_of(plugin, "000840:Fx.esp"), (std::vector<std::string>{"EFID", "EFIT", "DESC"}));
  EXPECT_EQ(fo4::remove_record_list_element(plugin, key, "SPEL\\Effects", 0), fo4::FieldStatus::ok);
  EXPECT_TRUE(signatures_of(plugin, "000840:Fx.esp").empty());
  EXPECT_EQ(list_size(plugin, "000840:Fx.esp", "SPEL\\Effects"), 0u);
}
// Detects: an out-of-range index, a missing record or a record without effects that must be refused without mutating the plugin.
TEST(MagicEffects, RefusesBadIndexMissingAndUnsupportedRecordsWithoutMutation) {
  auto plugin = fo4::read_plugin(effects_plugin(), "Fx.esp");
  const auto before = fo4::write_plugin(plugin);
  const auto spell = fo4::FormKey::parse("000800:Fx.esp");
  EXPECT_EQ(fo4::remove_record_list_element(plugin, spell, "SPEL\\Effects", 2), fo4::FieldStatus::index_out_of_range);
  EXPECT_EQ(fo4::remove_record_list_element(plugin, spell, "SPEL\\Effects", 99), fo4::FieldStatus::index_out_of_range);
  EXPECT_EQ(fo4::insert_record_list_element(plugin, spell, "SPEL\\Effects", 3, nullptr), fo4::FieldStatus::index_out_of_range);
  EXPECT_EQ(fo4::write_record_field(plugin, spell, "SPEL\\EffectMagnitude", 2, "1"), fo4::FieldStatus::occurrence_missing);
  const auto missing = fo4::FormKey::parse("000999:Fx.esp");
  EXPECT_EQ(fo4::insert_record_list_element(plugin, missing, "SPEL\\Effects", 0, nullptr), fo4::FieldStatus::record_missing);
  EXPECT_EQ(fo4::remove_record_list_element(plugin, missing, "SPEL\\Effects", 0), fo4::FieldStatus::record_missing);
  const auto weapon = fo4::FormKey::parse("000830:Fx.esp");
  EXPECT_EQ(fo4::insert_record_list_element(plugin, weapon, "SPEL\\Effects", 0, nullptr), fo4::FieldStatus::record_mismatch);
  EXPECT_EQ(fo4::remove_record_list_element(plugin, weapon, "SPEL\\Effects", 0), fo4::FieldStatus::record_mismatch);
  EXPECT_EQ(fo4::insert_record_list_element(plugin, spell, "SPEL\\EffectMagnitude", 0, nullptr), fo4::FieldStatus::wrong_kind);
  EXPECT_EQ(fo4::remove_record_list_element(plugin, spell, "SPEL\\EffectBaseEffect", 0), fo4::FieldStatus::wrong_kind);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
// Detects: a malformed effect block that must read as a mismatch, since the greedy group counts EFID leaders only and a reader compares it with the EFIT row count.
TEST(MagicEffects, MalformedEffectBlocksDisagreeWithTheEfitRowCount) {
  {
    auto plugin = fo4::read_plugin(spell_plugin([](fo4::test::ByteWriter& out) {
                                     write_sized_subrecord(out, "EFID", 4);
                                   }), "Fx.esp");
    EXPECT_EQ(list_size(plugin, "000800:Fx.esp", "SPEL\\Effects"), 1u);
    EXPECT_EQ(list_size(plugin, "000800:Fx.esp", "SPEL\\EffectMagnitude"), 0u);
  }
  {
    auto plugin = fo4::read_plugin(spell_plugin([](fo4::test::ByteWriter& out) {
                                     write_sized_subrecord(out, "EFID", 5);
                                     write_sized_subrecord(out, "EFIT", 12);
                                   }), "Fx.esp");
    std::size_t size = 0;
    EXPECT_THROW(static_cast<void>(fo4::record_list_size(plugin, fo4::FormKey::parse("000800:Fx.esp"), "SPEL\\Effects", size)),
                 fo4::schema::SubrecordGroupError);
  }
}
// Detects: an edited effect list that must survive a save and reload in the order insert, edit and remove left it.
TEST(MagicEffects, EditedListSurvivesSaveAndReload) {
  auto plugin = fo4::read_plugin(effects_plugin(), "Fx.esp");
  const auto key = fo4::FormKey::parse("000800:Fx.esp");
  add_effect(plugin, "000800:Fx.esp", {"000803:Fx.esp", 4.0f, 1u, 6u});
  put_effect(plugin, "000800:Fx.esp", 0, {"000802:Fx.esp", 5.0f, 2u, 4u});
  EXPECT_EQ(fo4::remove_record_list_element(plugin, key, "SPEL\\Effects", 1), fo4::FieldStatus::ok);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Fx.esp");
  const auto effects = effects_of(reread, "000800:Fx.esp");
  ASSERT_EQ(effects.size(), 2u);
  EXPECT_EQ(effects[0], (Effect{"000802:Fx.esp", 5.0f, 2u, 4u}));
  EXPECT_EQ(effects[1], (Effect{"000803:Fx.esp", 4.0f, 1u, 6u}));
}
// Detects: a master-owned effect that must encode its master index, and an owner that is not a master that must be refused instead of written into the EFID.
TEST(MagicEffects, MasterOwnedEffectEncodesItsMasterIndexAndUndeclaredOwnerIsRefused) {
  auto plugin = fo4::read_plugin(master_owned_effect_plugin(), "Fx.esp");
  add_effect(plugin, "000800:Fx.esp", {"000801:Fallout4.esm", 2.0f, 0u, 3u});
  const auto subrecords = subrecords_of(plugin, "000800:Fx.esp");
  ASSERT_EQ(subrecords.size(), 3u);
  ASSERT_EQ(subrecords[1].first, "EFID");
  EXPECT_EQ(subrecords[1].second, (std::vector<std::byte>{std::byte{0x01}, std::byte{0x08}, std::byte{0x00}, std::byte{0x00}}));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Fx.esp");
  EXPECT_EQ(effects_of(reread, "000800:Fx.esp"), (std::vector<Effect>{{"000801:Fallout4.esm", 2.0f, 0u, 3u}}));
  const auto before = fo4::write_plugin(plugin);
  EXPECT_ANY_THROW(static_cast<void>(fo4::write_record_field(plugin, fo4::FormKey::parse("000800:Fx.esp"), "SPEL\\EffectBaseEffect", 0, "000801:Other.esm")));
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
}  // namespace sec_test_magic_effects
