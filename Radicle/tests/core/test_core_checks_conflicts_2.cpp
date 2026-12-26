#include "core_test_common.hpp"
#include "fo4/forms/leveled_list.hpp"
#include "fo4/patch/list_merge.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/checks/plugin_validation.hpp"
namespace sec_test_list_merge {
namespace {
constexpr const char* kMaster = "Master.esm";
constexpr const char* kFirst = "First.esp";
constexpr const char* kSecond = "Second.esp";
constexpr const char* kThird = "Third.esp";
struct Entry {
  std::uint16_t level;
  std::uint32_t item;
  std::uint16_t count;
  std::uint32_t coed_owner{0};
  std::uint32_t coed_union{0};
};
struct ListRecord {
  std::uint32_t id{0x00000800};
  std::vector<Entry> entries;
};
std::vector<std::byte> leveled_plugin_lists(const std::vector<std::string>& masters,
                                            const std::vector<ListRecord>& lists,
                                            std::uint32_t coed_owner_record = 0,
                                            std::string_view list_signature = "LVLI") {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::make_tes4_plugin(0, 1.0f, masters);
  out.raw(std::span<const std::byte>{tes4});
  const auto group = fo4::test::begin_group(out, list_signature, 0);
  for (const auto& list : lists) {
    const auto record = fo4::test::begin_record(out, list_signature, 0, list.id);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"List\0", 5});
    fo4::test::write_subrecord(out, "LVLD", std::string_view{"\0", 1});
    for (const auto& entry : list.entries) {
      fo4::test::ByteWriter body;
      body.u16(entry.level);
      body.u16(0);
      body.u32(entry.item);
      body.u16(entry.count);
      body.u8(0);
      body.u8(0);
      fo4::test::write_subrecord(out, "LVLO", body.bytes);
      if (entry.coed_owner != 0 || entry.coed_union != 0) {
        fo4::test::ByteWriter coed;
        coed.u32(entry.coed_owner);
        coed.u32(entry.coed_union);
        coed.u32(0);
        fo4::test::write_subrecord(out, "COED", coed.bytes);
      }
    }
    fo4::test::ByteWriter count;
    count.u8(static_cast<std::uint8_t>(list.entries.size()));
    fo4::test::write_subrecord(out, "LLCT", count.bytes);
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
  if (coed_owner_record != 0) {
    const auto owner_group = fo4::test::begin_group(out, "NPC_", 0);
    const auto owner = fo4::test::begin_record(out, "NPC_", 0, coed_owner_record);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"Owner\0", 6});
    fo4::test::end_record(out, owner);
    fo4::test::end_group(out, owner_group);
  }
  return out.bytes;
}
std::vector<std::byte> leveled_plugin(const std::vector<std::string>& masters,
                                      const std::vector<Entry>& entries,
                                      std::uint32_t coed_owner_record = 0) {
  return leveled_plugin_lists(masters, {{0x00000800, entries}}, coed_owner_record);
}
std::vector<std::byte> form_list_plugin(const std::vector<std::string>& masters,
                                        const std::vector<std::uint32_t>& items) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::make_tes4_plugin(0, 1.0f, masters);
  out.raw(std::span<const std::byte>{tes4});
  const auto group = fo4::test::begin_group(out, "FLST", 0);
  const auto record = fo4::test::begin_record(out, "FLST", 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Forms\0", 6});
  for (const auto item : items) {
    fo4::test::ByteWriter link;
    link.u32(item);
    fo4::test::write_subrecord(out, "LNAM", link.bytes);
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::vector<std::pair<std::uint16_t, std::uint32_t>> entry_pairs(
    const std::vector<fo4::forms::LeveledListEntry>& entries) {
  std::vector<std::pair<std::uint16_t, std::uint32_t>> out;
  for (const auto& entry : entries) {
    out.emplace_back(entry.level, entry.item.local().value());
  }
  return out;
}
struct Sub {
  std::string signature;
  std::vector<std::byte> data;
};
std::vector<std::byte> u32s(std::initializer_list<std::uint32_t> values,
                            std::initializer_list<std::uint8_t> tail = {}) {
  fo4::test::ByteWriter body;
  for (const auto value : values) body.u32(value);
  for (const auto value : tail) body.u8(value);
  return body.bytes;
}
struct Placed {
  std::string_view signature;
  std::uint32_t id;
};
std::vector<std::byte> record_plugin(const std::vector<std::string>& masters,
                                     std::string_view signature,
                                     std::string_view editor_id,
                                     const std::vector<Sub>& subs,
                                     const std::vector<Placed>& others = {}) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::make_tes4_plugin(0, 1.0f, masters);
  out.raw(std::span<const std::byte>{tes4});
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, 0x00000800);
  std::string edid(editor_id);
  edid.push_back('\0');
  fo4::test::write_subrecord(out, "EDID", std::string_view{edid});
  for (const auto& sub : subs) fo4::test::write_subrecord(out, sub.signature, sub.data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  for (const auto& other : others) {
    const auto other_group = fo4::test::begin_group(out, other.signature, 0);
    const auto other_record = fo4::test::begin_record(out, other.signature, 0, other.id);
    fo4::test::end_record(out, other_record);
    fo4::test::end_group(out, other_group);
  }
  return out.bytes;
}
Sub item_sub(std::uint32_t item, std::uint32_t count) { return {"CNTO", u32s({item, count})}; }
Sub counted(std::string_view signature, std::uint32_t count) {
  return {std::string(signature), u32s({count})};
}
std::vector<fo4::FormKey> links_of(const fo4::Plugin& plugin,
                                   const fo4::FormKey& key,
                                   std::string_view signature) {
  const auto* record = fo4::find_record(plugin, key);
  EXPECT_NE(record, nullptr);
  std::vector<fo4::FormKey> out;
  if (record == nullptr) return out;
  const auto context = fo4::plugin_form_id_context(plugin);
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() != signature) continue;
    std::uint32_t raw = 0;
    std::memcpy(&raw, sub.data.data(), sizeof(raw));
    out.push_back(fo4::resolve_plugin_form_id(fo4::RawFormId{raw}, context));
  }
  return out;
}
std::optional<std::uint32_t> count_of(const fo4::Plugin& plugin,
                                      const fo4::FormKey& key,
                                      std::string_view signature) {
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) return std::nullopt;
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() != signature) continue;
    std::uint32_t raw = 0;
    std::memcpy(&raw, sub.data.data(), sizeof(raw));
    return raw;
  }
  return std::nullopt;
}
fo4::FormKey fk(std::string_view text) { return fo4::FormKey::parse(text); }
class ListMerge : public ::testing::Test {
protected:
  void SetUp() override {
    const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
    const std::string test_name = info ? info->name() : "unknown";
    root_ = std::filesystem::temp_directory_path() /
            ("radicle_list_merge_" + test_name + "_" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
  }
  void TearDown() override {
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }
  void write(std::string_view name, const std::vector<std::byte>& bytes) {
    std::ofstream file(root_ / std::string{name}, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()),
               static_cast<std::streamsize>(bytes.size()));
  }
  fo4::env::Environment load() {
    const std::filesystem::path paths[] = {root_ / kMaster, root_ / kFirst, root_ / kSecond};
    return fo4::env::Environment::load(paths);
  }
  fo4::env::Environment load_with_third() {
    const std::filesystem::path paths[] = {root_ / kMaster, root_ / kFirst, root_ / kSecond,
                                           root_ / kThird};
    return fo4::env::Environment::load(paths);
  }
  const fo4::FormKey key_{fo4::FormKey::parse("000800:Master.esm")};
  std::filesystem::path root_;
};
TEST_F(ListMerge, LeveledListMergeKeepsAnEntryAnEarlierPluginAdded) {
  write(kMaster, leveled_plugin({}, {{1, 0x000800, 1}, {2, 0x000801, 1}}));
  write(kFirst, leveled_plugin({kMaster}, {{1, 0x000800, 1}, {2, 0x000801, 1}, {3, 0x01000803, 2}}));
  write(kSecond, leveled_plugin({kMaster}, {{1, 0x000800, 1}}));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("LVLI"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 1u);
  EXPECT_EQ(result.counts.unchanged, 0u);
  ASSERT_EQ(result.patch.header.masters.size(), 2u);
  EXPECT_EQ(result.patch.header.masters[0].key, fo4::PluginKey::from_filename(kMaster));
  EXPECT_EQ(result.patch.header.masters[1].key, fo4::PluginKey::from_filename(kFirst));
  const auto merged = fo4::forms::decode_leveled_list(result.patch, key_);
  const std::vector<std::pair<std::uint16_t, std::uint32_t>> expected{{1, 0x000800},
                                                                     {3, 0x000803}};
  EXPECT_EQ(entry_pairs(merged.entries), expected);
  ASSERT_EQ(merged.entries.size(), 2u);
  EXPECT_EQ(merged.entries[1].count, 2);
  EXPECT_EQ(merged.entries[1].item.owner(), fo4::PluginKey::from_filename(kFirst));
  const auto written = fo4::write_plugin(result.patch);
  const auto reloaded = fo4::read_plugin(written, "Merged.esp");
  EXPECT_EQ(entry_pairs(fo4::forms::decode_leveled_list(reloaded, key_).entries), expected);
}
TEST_F(ListMerge, LeveledListMergeSkipsARecordTheWinnerAlreadyHolds) {
  write(kMaster, leveled_plugin({}, {{1, 0x000800, 1}}));
  write(kFirst, leveled_plugin({kMaster}, {{1, 0x000800, 1}, {2, 0x000801, 1}}));
  write(kSecond, leveled_plugin({kMaster}, {{1, 0x000800, 1}, {2, 0x000801, 1}}));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("LVLI"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 0u);
  EXPECT_EQ(result.counts.unchanged, 1u);
  EXPECT_TRUE(result.patch.groups.empty());
}
TEST_F(ListMerge, TheMergedPatchMasterTableIsInLoadOrder) {
  write(kMaster, leveled_plugin({}, {{1, 0x000800, 1}, {2, 0x000801, 1}}));
  write(kFirst, leveled_plugin({kMaster}, {{1, 0x000800, 1}, {2, 0x000801, 1}, {3, 0x01000803, 1}}));
  write(kSecond, leveled_plugin({kMaster}, {{1, 0x000800, 1}, {4, 0x01000804, 1}}));
  write(kThird, leveled_plugin({kMaster, kFirst}, {{1, 0x000800, 1}, {2, 0x01000802, 1}}));
  const auto env = load_with_third();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("LVLI"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 1u);
  ASSERT_EQ(result.patch.header.masters.size(), 3u);
  EXPECT_EQ(result.patch.header.masters[0].key, fo4::PluginKey::from_filename(kMaster));
  EXPECT_EQ(result.patch.header.masters[1].key, fo4::PluginKey::from_filename(kFirst));
  EXPECT_EQ(result.patch.header.masters[2].key, fo4::PluginKey::from_filename(kSecond));
}
TEST_F(ListMerge, AMergedEntryKeepsItsCoedOwnerAsAMaster) {
  write(kMaster, leveled_plugin({}, {{1, 0x000800, 1}}));
  write(kFirst, leveled_plugin({kMaster}, {{1, 0x000800, 1}, {2, 0x000800, 1, 0x01000805}}));
  write(kSecond, leveled_plugin({kMaster}, {{1, 0x000800, 1}}));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("LVLI"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 1u);
  ASSERT_EQ(result.patch.header.masters.size(), 2u);
  EXPECT_EQ(result.patch.header.masters[0].key, fo4::PluginKey::from_filename(kMaster));
  EXPECT_EQ(result.patch.header.masters[1].key, fo4::PluginKey::from_filename(kFirst));
  const auto merged = fo4::forms::decode_leveled_list(result.patch, key_);
  ASSERT_EQ(merged.entries.size(), 2u);
  ASSERT_TRUE(merged.entries[1].extra.has_value());
  EXPECT_EQ(merged.entries[1].extra->owner, fo4::FormKey::parse("000805:First.esp"));
}
TEST_F(ListMerge, ACoedOwnerIsTypedFromTheLoadOrder) {
  write(kMaster, leveled_plugin({}, {{1, 0x000800, 1}}));
  write(kFirst, leveled_plugin({kMaster}, {{1, 0x000800, 1}, {2, 0x01000801, 1}}, 0x01000805));
  write(kSecond, leveled_plugin({kMaster},
                                {{1, 0x000800, 1}, {3, 0x01000801, 1, 0x01000805, 0x00000842}},
                                0x01000805));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("LVLI"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 1u);
  ASSERT_EQ(result.patch.header.masters.size(), 3u);
  EXPECT_EQ(result.patch.header.masters[0].key, fo4::PluginKey::from_filename(kMaster));
  EXPECT_EQ(result.patch.header.masters[1].key, fo4::PluginKey::from_filename(kFirst));
  EXPECT_EQ(result.patch.header.masters[2].key, fo4::PluginKey::from_filename(kSecond));
  const auto merged = fo4::forms::decode_leveled_list(result.patch, key_);
  ASSERT_EQ(merged.entries.size(), 3u);
  ASSERT_TRUE(merged.entries[2].extra.has_value());
  EXPECT_EQ(merged.entries[2].extra->owner, fo4::FormKey::parse("000805:Second.esp"));
  EXPECT_EQ(merged.entries[2].extra->global_or_rank, 0x00000842u);
}
TEST_F(ListMerge, ASecondMergedRecordKeepsTheOwnerTypesOfTheFirst) {
  write(kMaster, leveled_plugin_lists({}, {{0x00000800, {{1, 0x000800, 1}, {2, 0x000801, 1}}},
                                          {0x00000801, {{1, 0x000801, 1}}}},
                                      0x00000805));
  write(kFirst, leveled_plugin_lists({kMaster},
                                     {{0x00000800, {{1, 0x000800, 1}, {2, 0x000801, 1},
                                                     {3, 0x00000803, 2}}}}));
  write(kSecond, leveled_plugin_lists({kMaster},
                                      {{0x00000800, {{1, 0x000800, 1},
                                                     {3, 0x00000801, 1, 0x00000805, 0x00000842}}},
                                       {0x00000801, {{1, 0x000801, 1}, {3, 0x00000803, 1}}}}));
  write(kThird, leveled_plugin_lists({kMaster, kFirst},
                                     {{0x00000801, {{1, 0x000801, 1}, {2, 0x01000802, 1}}}}));
  const auto env = load_with_third();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("LVLI"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 2u);
  EXPECT_EQ(result.counts.unchanged, 0u);
  ASSERT_EQ(result.patch.header.masters.size(), 2u);
  EXPECT_EQ(result.patch.header.masters[0].key, fo4::PluginKey::from_filename(kMaster));
  EXPECT_EQ(result.patch.header.masters[1].key, fo4::PluginKey::from_filename(kFirst));
  const auto merged = fo4::forms::decode_leveled_list(result.patch, key_);
  const auto coed = std::find_if(merged.entries.begin(), merged.entries.end(),
                                 [](const fo4::forms::LeveledListEntry& entry) {
                                   return entry.item == fo4::FormKey::parse("000801:Master.esm");
                                 });
  ASSERT_NE(coed, merged.entries.end());
  ASSERT_TRUE(coed->extra.has_value());
  EXPECT_EQ(coed->extra->owner, fo4::FormKey::parse("000805:Master.esm"));
  EXPECT_EQ(coed->extra->global_or_rank, 0x00000842u);
}
TEST_F(ListMerge, ACoedGlobalOfAnNpcOwnerIsRemappedIntoThePatch) {
  write(kMaster, leveled_plugin({}, {{1, 0x000800, 1}}, 0x00000805));
  write(kFirst, leveled_plugin({kMaster}, {{1, 0x000800, 1}, {2, 0x01000801, 1}}));
  write(kSecond, leveled_plugin({kMaster},
                                {{1, 0x000800, 1}, {3, 0x000800, 1, 0x00000805, 0x01000806}}));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("LVLI"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 1u);
  EXPECT_EQ(result.counts.failed, 0u);
  ASSERT_EQ(result.patch.header.masters.size(), 3u);
  EXPECT_EQ(result.patch.header.masters[2].key, fo4::PluginKey::from_filename(kSecond));
  const auto merged = fo4::forms::decode_leveled_list(result.patch, key_);
  ASSERT_EQ(merged.entries.size(), 3u);
  ASSERT_TRUE(merged.entries[2].extra.has_value());
  EXPECT_EQ(merged.entries[2].extra->owner, fk("000805:Master.esm"));
  EXPECT_EQ(merged.entries[2].extra->global_or_rank, 0x02000806u);
}
TEST_F(ListMerge, AnOwnerOutsideTheLoadOrderIsTypedFromTheVersionThatCarriesIt) {
  write(kMaster, leveled_plugin({}, {{1, 0x000800, 1}}));
  write(kFirst, leveled_plugin({kMaster, "Missing.esm"}, {{1, 0x000800, 1}, {2, 0x01000801, 1}}));
  write(kSecond, leveled_plugin({kMaster}, {{1, 0x000800, 1}}));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("LVLI"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 1u);
  ASSERT_EQ(result.patch.header.masters.size(), 2u);
  EXPECT_EQ(result.patch.header.masters[0].key, fo4::PluginKey::from_filename(kMaster));
  EXPECT_EQ(result.patch.header.masters[1].key, fo4::PluginKey::from_filename("Missing.esm"));
  EXPECT_EQ(result.patch.header.masters[1].kind, fo4::PluginKind::full);
  const auto merged = fo4::forms::decode_leveled_list(result.patch, key_);
  ASSERT_EQ(merged.entries.size(), 2u);
  EXPECT_EQ(merged.entries[1].item, fo4::FormKey::parse("000801:Missing.esm"));
}
TEST_F(ListMerge, AMultisetRemovalDropsOnlyTheCopiesTheOverrideDrops) {
  write(kMaster, leveled_plugin({}, {{1, 0x000800, 1}, {1, 0x000800, 1}, {1, 0x000800, 1},
                                     {2, 0x000801, 1}}));
  write(kFirst, leveled_plugin({kMaster}, {{1, 0x000800, 1}, {2, 0x000801, 1},
                                           {3, 0x01000803, 1}}));
  write(kSecond, leveled_plugin({kMaster}, {{1, 0x000800, 1}, {1, 0x000800, 1},
                                            {1, 0x000800, 1}, {2, 0x000801, 1}}));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("LVLI"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 1u);
  const std::vector<std::pair<std::uint16_t, std::uint32_t>> expected{
      {1, 0x000800}, {2, 0x000801}, {3, 0x000803}};
  EXPECT_EQ(entry_pairs(fo4::forms::decode_leveled_list(result.patch, key_).entries), expected);
}
TEST_F(ListMerge, ALaterOverrideWinsAConflictingCountOfOneItem) {
  write(kMaster, leveled_plugin({}, {{1, 0x000800, 1}}));
  write(kFirst, leveled_plugin({kMaster}, {{1, 0x000800, 2}}));
  write(kSecond, leveled_plugin({kMaster}, {{1, 0x000800, 3}}));
  write(kThird, leveled_plugin({kMaster}, {{1, 0x000800, 1}}));
  const auto env = load_with_third();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("LVLI"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 1u);
  const auto merged = fo4::forms::decode_leveled_list(result.patch, key_);
  ASSERT_EQ(merged.entries.size(), 1u);
  EXPECT_EQ(merged.entries[0].count, 3);
}
TEST_F(ListMerge, FormListMergeIsAUnionOfTheLoadOrder) {
  write(kMaster, form_list_plugin({}, {0x000800, 0x000801}));
  write(kFirst, form_list_plugin({kMaster}, {0x000800, 0x000801, 0x01000803}));
  write(kSecond, form_list_plugin({kMaster}, {0x000801}));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("FLST"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 1u);
  ASSERT_EQ(result.patch.header.masters.size(), 2u);
  EXPECT_EQ(result.patch.header.masters[0].key, fo4::PluginKey::from_filename(kMaster));
  EXPECT_EQ(result.patch.header.masters[1].key, fo4::PluginKey::from_filename(kFirst));
  const auto descriptor =
      fo4::schema::formlink_list_descriptor(fo4::Signature::from_string("FLST"), "FLST\\Items");
  ASSERT_TRUE(descriptor.has_value());
  const std::vector<fo4::FormKey> expected{fo4::FormKey::parse("000801:Master.esm"),
                                           fo4::FormKey::parse("000803:First.esp")};
  const auto values = fo4::schema::record_formlink_list_values(result.patch, key_, *descriptor);
  ASSERT_TRUE(values.has_value());
  EXPECT_EQ(*values, expected);
  const auto written = fo4::write_plugin(result.patch);
  const auto reloaded = fo4::read_plugin(written, "Merged.esp");
  const auto reread_values =
      fo4::schema::record_formlink_list_values(reloaded, key_, *descriptor);
  ASSERT_TRUE(reread_values.has_value());
  EXPECT_EQ(*reread_values, expected);
}
TEST_F(ListMerge, AnUnsupportedSignatureIsRefused) {
  write(kMaster, leveled_plugin({}, {{1, 0x000800, 1}}));
  write(kFirst, leveled_plugin({kMaster}, {{1, 0x000800, 1}}));
  write(kSecond, leveled_plugin({kMaster}, {{1, 0x000800, 1}}));
  const auto env = load();
  EXPECT_THROW(fo4::patch::build_list_merge_patch(env, fo4::Signature::from_string("STAT"),
                                                  "Merged.esp"),
               fo4::patch::ListMergeError);
}
TEST_F(ListMerge, ContainerItemsKeepAnAddAndARemovalFromTwoOverrides) {
  write(kMaster, record_plugin({}, "CONT", "Box",
                               {counted("COCT", 2), item_sub(0x000801, 1), item_sub(0x000802, 1)}));
  write(kFirst, record_plugin({kMaster}, "CONT", "Box",
                              {counted("COCT", 3), item_sub(0x000801, 1), item_sub(0x000802, 1),
                               item_sub(0x01000803, 5)}));
  write(kSecond, record_plugin({kMaster}, "CONT", "Box",
                               {counted("COCT", 1), item_sub(0x000801, 1)}));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("CONT"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 1u);
  EXPECT_EQ(result.counts.failed, 0u);
  const std::vector<fo4::FormKey> expected{fk("000801:Master.esm"), fk("000803:First.esp")};
  EXPECT_EQ(links_of(result.patch, key_, "CNTO"), expected);
  EXPECT_EQ(count_of(result.patch, key_, "COCT"), 2u);
  ASSERT_EQ(result.patch.header.masters.size(), 2u);
  EXPECT_EQ(result.patch.header.masters[1].key, fo4::PluginKey::from_filename(kFirst));
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(result.patch), "Merged.esp");
  EXPECT_EQ(links_of(reloaded, key_, "CNTO"), expected);
}
TEST_F(ListMerge, ContainerItemExtraDataSurvivesWithANullOwner) {
  const Sub extra{"COED", u32s({0, 0, 0})};
  write(kMaster, record_plugin({}, "CONT", "Box",
                               {counted("COCT", 1), item_sub(0x000801, 1), extra}));
  write(kFirst, record_plugin({kMaster}, "CONT", "Box",
                              {counted("COCT", 2), item_sub(0x000801, 1), extra,
                               item_sub(0x01000803, 1)}));
  write(kSecond, record_plugin({kMaster}, "CONT", "Box",
                               {counted("COCT", 1), item_sub(0x000801, 1), extra}));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("CONT"), "Merged.esp");
  EXPECT_EQ(result.counts.failed, 0u);
  EXPECT_EQ(result.counts.merged, 1u);
  const std::vector<fo4::FormKey> expected{fk("000801:Master.esm"), fk("000803:First.esp")};
  EXPECT_EQ(links_of(result.patch, key_, "CNTO"), expected);
  const std::vector<fo4::FormKey> owners{fo4::FormKey{}};
  EXPECT_EQ(links_of(result.patch, key_, "COED"), owners);
  EXPECT_EQ(count_of(result.patch, key_, "COCT"), 2u);
}
TEST_F(ListMerge, ContainerItemExtraDataRemapsAnNpcGlobalAndKeepsAFactionRank) {
  const std::vector<Placed> owners{{"NPC_", 0x00000805}, {"FACT", 0x00000807}};
  write(kMaster, record_plugin({}, "CONT", "Box", {counted("COCT", 1), item_sub(0x000801, 1)},
                               owners));
  write(kFirst, record_plugin({kMaster}, "CONT", "Box",
                              {counted("COCT", 2), item_sub(0x000801, 1), item_sub(0x01000803, 1)}));
  write(kSecond, record_plugin({kMaster}, "CONT", "Box",
                               {counted("COCT", 3), item_sub(0x000801, 1), item_sub(0x000802, 1),
                                {"COED", u32s({0x00000805, 0x01000806, 0})}, item_sub(0x000804, 1),
                                {"COED", u32s({0x00000807, 0xFFFFFFFF, 0})}}));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("CONT"), "Merged.esp");
  EXPECT_EQ(result.counts.failed, 0u);
  EXPECT_EQ(result.counts.merged, 1u);
  ASSERT_EQ(result.patch.header.masters.size(), 3u);
  EXPECT_EQ(result.patch.header.masters[2].key, fo4::PluginKey::from_filename(kSecond));
  const std::vector<fo4::FormKey> owner_keys{fk("000805:Master.esm"), fk("000807:Master.esm")};
  EXPECT_EQ(links_of(result.patch, key_, "COED"), owner_keys);
  std::vector<std::uint32_t> second_fields;
  const auto* record = fo4::find_record(result.patch, key_);
  ASSERT_NE(record, nullptr);
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() != "COED") continue;
    std::uint32_t raw = 0;
    std::memcpy(&raw, sub.data.data() + 4, sizeof(raw));
    second_fields.push_back(raw);
  }
  const std::vector<std::uint32_t> expected{0x02000806u, 0xFFFFFFFFu};
  EXPECT_EQ(second_fields, expected);
}
TEST_F(ListMerge, ContainerItemsRebuildARunTheWinnerEmptied) {
  write(kMaster, record_plugin({}, "CONT", "Box", {counted("COCT", 1), item_sub(0x000801, 1)}));
  write(kFirst, record_plugin({kMaster}, "CONT", "Box",
                              {counted("COCT", 2), item_sub(0x000801, 1), item_sub(0x01000803, 1)}));
  write(kSecond, record_plugin({kMaster}, "CONT", "Box", {}));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("CONT"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 1u);
  const std::vector<fo4::FormKey> expected{fk("000803:First.esp")};
  EXPECT_EQ(links_of(result.patch, key_, "CNTO"), expected);
  EXPECT_EQ(count_of(result.patch, key_, "COCT"), 1u);
}
TEST_F(ListMerge, NpcFactionsEffectsAndPerksMergeAcrossOverrides) {
  const auto npc = [](std::initializer_list<std::pair<std::uint32_t, std::uint8_t>> factions,
                      std::initializer_list<std::uint32_t> spells,
                      std::initializer_list<std::pair<std::uint32_t, std::uint8_t>> perks) {
    std::vector<Sub> subs;
    for (const auto& faction : factions) subs.push_back({"SNAM", u32s({faction.first}, {faction.second})});
    if (spells.size() != 0) subs.push_back(counted("SPCT", static_cast<std::uint32_t>(spells.size())));
    for (const auto spell : spells) subs.push_back({"SPLO", u32s({spell})});
    if (perks.size() != 0) subs.push_back(counted("PRKZ", static_cast<std::uint32_t>(perks.size())));
    for (const auto& perk : perks) subs.push_back({"PRKR", u32s({perk.first}, {perk.second})});
    return subs;
  };
  write(kMaster, record_plugin({}, "NPC_", "Person",
                               npc({{0x000801, 0}}, {0x000802, 0x000803}, {{0x000804, 1}})));
  write(kFirst, record_plugin({kMaster}, "NPC_", "Person",
                              npc({{0x000801, 5}}, {0x000802, 0x000803, 0x01000805},
                                  {{0x000804, 1}, {0x01000806, 1}})));
  write(kSecond, record_plugin({kMaster}, "NPC_", "Person",
                               npc({{0x000801, 0}, {0x000807, 2}}, {0x000803}, {})));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("NPC_"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 1u);
  EXPECT_EQ(result.counts.failed, 0u);
  const std::vector<fo4::FormKey> factions{fk("000801:Master.esm"), fk("000807:Master.esm")};
  EXPECT_EQ(links_of(result.patch, key_, "SNAM"), factions);
  const std::vector<fo4::FormKey> spells{fk("000803:Master.esm"), fk("000805:First.esp")};
  EXPECT_EQ(links_of(result.patch, key_, "SPLO"), spells);
  EXPECT_EQ(count_of(result.patch, key_, "SPCT"), 2u);
  const std::vector<fo4::FormKey> perks{fk("000806:First.esp")};
  EXPECT_EQ(links_of(result.patch, key_, "PRKR"), perks);
  EXPECT_EQ(count_of(result.patch, key_, "PRKZ"), 1u);
}
TEST_F(ListMerge, FactionRelationsKeepAModifierChangeAndAnAddition) {
  const auto relation = [](std::uint32_t faction, std::uint32_t modifier) {
    return Sub{"XNAM", u32s({faction, modifier, 0})};
  };
  write(kMaster, record_plugin({}, "FACT", "Group", {relation(0x000801, 10)}));
  write(kFirst, record_plugin({kMaster}, "FACT", "Group", {relation(0x000801, 20)}));
  write(kSecond, record_plugin({kMaster}, "FACT", "Group",
                               {relation(0x000801, 10), relation(0x01000802, 5)}));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("FACT"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 1u);
  const auto* record = fo4::find_record(result.patch, key_);
  ASSERT_NE(record, nullptr);
  std::vector<std::uint32_t> modifiers;
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() != "XNAM") continue;
    std::uint32_t modifier = 0;
    std::memcpy(&modifier, sub.data.data() + 4, sizeof(modifier));
    modifiers.push_back(modifier);
  }
  EXPECT_EQ(modifiers, (std::vector<std::uint32_t>{20, 5}));
  const std::vector<fo4::FormKey> factions{fk("000801:Master.esm"), fk("000802:Second.esp")};
  EXPECT_EQ(links_of(result.patch, key_, "XNAM"), factions);
}
TEST_F(ListMerge, RaceActorEffectsMergeAcrossOverrides) {
  write(kMaster, record_plugin({}, "RACE", "Folk",
                               {counted("SPCT", 2), {"SPLO", u32s({0x000801})},
                                {"SPLO", u32s({0x000802})}}));
  write(kFirst, record_plugin({kMaster}, "RACE", "Folk",
                              {counted("SPCT", 3), {"SPLO", u32s({0x000801})},
                               {"SPLO", u32s({0x000802})}, {"SPLO", u32s({0x01000803})}}));
  write(kSecond, record_plugin({kMaster}, "RACE", "Folk",
                               {counted("SPCT", 1), {"SPLO", u32s({0x000802})}}));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("RACE"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 1u);
  const std::vector<fo4::FormKey> expected{fk("000802:Master.esm"), fk("000803:First.esp")};
  EXPECT_EQ(links_of(result.patch, key_, "SPLO"), expected);
  EXPECT_EQ(count_of(result.patch, key_, "SPCT"), 2u);
}
TEST_F(ListMerge, KeywordsMergeAcrossOverrides) {
  const auto misc = [](std::initializer_list<std::uint32_t> keywords) {
    std::vector<Sub> subs;
    if (keywords.size() != 0) {
      subs.push_back(counted("KSIZ", static_cast<std::uint32_t>(keywords.size())));
      subs.push_back({"KWDA", u32s(keywords)});
    }
    return subs;
  };
  write(kMaster, record_plugin({}, "MISC", "Thing", misc({0x000801, 0x000802})));
  write(kFirst, record_plugin({kMaster}, "MISC", "Thing", misc({0x000801, 0x000802, 0x01000803})));
  write(kSecond, record_plugin({kMaster}, "MISC", "Thing", misc({0x000802})));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("MISC"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 1u);
  const auto* record = fo4::find_record(result.patch, key_);
  ASSERT_NE(record, nullptr);
  std::vector<fo4::FormKey> keywords;
  const auto context = fo4::plugin_form_id_context(result.patch);
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() != "KWDA") continue;
    for (std::size_t offset = 0; offset + 4 <= sub.data.size(); offset += 4) {
      std::uint32_t raw = 0;
      std::memcpy(&raw, sub.data.data() + offset, sizeof(raw));
      keywords.push_back(fo4::resolve_plugin_form_id(fo4::RawFormId{raw}, context));
    }
  }
  const std::vector<fo4::FormKey> expected{fk("000802:Master.esm"), fk("000803:First.esp")};
  EXPECT_EQ(keywords, expected);
  EXPECT_EQ(count_of(result.patch, key_, "KSIZ"), 2u);
}
TEST_F(ListMerge, AnOrderedFormListAppendsEachOverridesTail) {
  const auto list = [](std::initializer_list<std::uint32_t> items) {
    std::vector<Sub> subs;
    for (const auto item : items) subs.push_back({"LNAM", u32s({item})});
    return subs;
  };
  write(kMaster, record_plugin({}, "FLST", "ThingOrderedList", list({0x000801})));
  write(kFirst, record_plugin({kMaster}, "FLST", "ThingOrderedList", list({0x000801, 0x01000803})));
  write(kSecond, record_plugin({kMaster}, "FLST", "ThingOrderedList", list({0x000801, 0x000802})));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("FLST"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 1u);
  EXPECT_EQ(result.counts.faulty, 0u);
  const std::vector<fo4::FormKey> expected{fk("000801:Master.esm"), fk("000803:First.esp"),
                                           fk("000802:Master.esm")};
  EXPECT_EQ(links_of(result.patch, key_, "LNAM"), expected);
}
TEST_F(ListMerge, AnOrderedFormListThatDropsAnEntryIsLeftAsTheWinner) {
  const auto list = [](std::initializer_list<std::uint32_t> items) {
    std::vector<Sub> subs;
    for (const auto item : items) subs.push_back({"LNAM", u32s({item})});
    return subs;
  };
  write(kMaster, record_plugin({}, "FLST", "ThingOrderedList", list({0x000801, 0x000802})));
  write(kFirst, record_plugin({kMaster}, "FLST", "ThingOrderedList", list({0x000801, 0x000802, 0x01000803})));
  write(kSecond, record_plugin({kMaster}, "FLST", "ThingOrderedList", list({0x000802})));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("FLST"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 0u);
  EXPECT_EQ(result.counts.faulty, 1u);
  EXPECT_EQ(result.problems.size(), 1u);
  EXPECT_TRUE(result.patch.groups.empty());
}
TEST_F(ListMerge, ARecordThatCannotBeWrittenIsReportedAndTheOthersStillMerge) {
  const std::vector<std::string> masters{kMaster};
  write(kMaster, leveled_plugin_lists({}, {{0x800, {{1, 0x000800, 1}}}, {0x801, {{1, 0x000800, 1}}}},
                                      0, "LVSP"));
  write(kFirst, leveled_plugin_lists(masters,
                                     {{0x800, {{1, 0x000800, 1}, {2, 0x000801, 1, 0x01000805}}},
                                      {0x801, {{1, 0x000800, 1}, {2, 0x000801, 1}}}},
                                     0, "LVSP"));
  write(kSecond, leveled_plugin_lists(masters, {{0x800, {{1, 0x000800, 1}}}, {0x801, {{1, 0x000800, 1}}}},
                                      0, "LVSP"));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("LVSP"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 1u);
  EXPECT_EQ(result.counts.failed, 1u);
  EXPECT_EQ(result.counts.faulty, 0u);
  ASSERT_EQ(result.problems.size(), 1u);
  EXPECT_NE(result.problems.front().find("000800:Master.esm"), std::string::npos);
  EXPECT_NE(result.problems.front().find("COED"), std::string::npos);
  EXPECT_EQ(fo4::find_record(result.patch, key_), nullptr);
  ASSERT_EQ(result.patch.header.masters.size(), 1u);
  EXPECT_EQ(result.patch.header.masters[0].key, fo4::PluginKey::from_filename(kMaster));
  const auto merged = fo4::forms::decode_leveled_list(result.patch, fk("000801:Master.esm"));
  EXPECT_EQ(merged.entries.size(), 2u);
}
TEST_F(ListMerge, AFormListThatFailsMidWriteLeavesThePatchUntouched) {
  const auto list = [](std::initializer_list<std::uint32_t> items) {
    std::vector<Sub> subs;
    for (const auto item : items) subs.push_back({"LNAM", u32s({item})});
    return subs;
  };
  write(kMaster, record_plugin({}, "FLST", "Forms", list({0x000801})));
  write(kFirst, record_plugin({kMaster, "Merged.esp"}, "FLST", "Forms", list({0x000801, 0x01000900})));
  write(kSecond, record_plugin({kMaster}, "FLST", "Forms", list({0x000801, 0x000802})));
  const auto env = load();
  const auto result = fo4::patch::build_list_merge_patch(
      env, fo4::Signature::from_string("FLST"), "Merged.esp");
  EXPECT_EQ(result.counts.merged, 0u);
  EXPECT_EQ(result.counts.failed, 1u);
  ASSERT_EQ(result.problems.size(), 1u);
  EXPECT_NE(result.problems.front().find("form list element cannot be inserted"),
            std::string::npos);
  EXPECT_EQ(fo4::find_record(result.patch, key_), nullptr);
  EXPECT_TRUE(result.patch.groups.empty());
  EXPECT_TRUE(result.patch.header.masters.empty());
}
TEST_F(ListMerge, MergingIntoAnExistingPatchKeepsItsOtherRecords) {
  write(kMaster, record_plugin({}, "CONT", "Box", {counted("COCT", 1), item_sub(0x000801, 1)}));
  write(kFirst, record_plugin({kMaster}, "CONT", "Box",
                              {counted("COCT", 2), item_sub(0x000801, 1), item_sub(0x01000803, 1)}));
  write(kSecond, record_plugin({kMaster}, "CONT", "Box", {}));
  const auto env = load();
  auto patch = fo4::make_empty_plugin("Merged.esp");
  const fo4::Signature signatures[] = {fo4::Signature::from_string("CONT"),
                                       fo4::Signature::from_string("MISC")};
  const auto first_run = fo4::patch::merge_lists_into(env, signatures, patch);
  const auto second_run = fo4::patch::merge_lists_into(env, signatures, patch);
  EXPECT_EQ(first_run.counts.merged, 1u);
  EXPECT_EQ(second_run.counts.merged, 1u);
  EXPECT_EQ(second_run.counts.failed, 0u);
  EXPECT_EQ(links_of(patch, key_, "CNTO").size(), 1u);
}
}  // namespace
}  // namespace sec_test_list_merge
namespace sec_test_check_errors_unexpected {
namespace {
void write_header(fo4::test::ByteWriter& out) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
}
fo4::Plugin lvli_plugin(std::initializer_list<std::string_view> subrecords) {
  fo4::test::ByteWriter out;
  write_header(out);
  const auto group = fo4::test::begin_group(out, "LVLI", 0);
  const auto record = fo4::test::begin_record(out, "LVLI", 0, 0x000800);
  for (const auto signature : subrecords) {
    fo4::test::ByteWriter data;
    data.u32(0);
    fo4::test::write_subrecord(out, signature, data.bytes);
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Unex.esp");
}
std::vector<fo4::CheckFinding> unexpected_findings(const fo4::Plugin& plugin, bool enabled) {
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  fo4::CheckOptions options;
  options.unexpected_subrecords = enabled;
  const auto findings = fo4::check_load_order(load_order, options);
  std::vector<fo4::CheckFinding> out;
  std::copy_if(findings.begin(), findings.end(), std::back_inserter(out),
               [](const fo4::CheckFinding& finding) {
                 return finding.code == fo4::CheckCode::unexpected_subrecord;
               });
  return out;
}
}  // namespace
TEST(CheckErrorsUnexpected, OptInFlagIsOffByDefault) {
  const auto plugin = lvli_plugin({"EDID", "ZZZZ"});
  EXPECT_TRUE(unexpected_findings(plugin, false).empty());
}
TEST(CheckErrorsUnexpected, SubrecordOutsideEveryAuthoringListIsAWarning) {
  const auto plugin = lvli_plugin({"EDID", "ZZZZ"});
  const auto findings = unexpected_findings(plugin, true);
  ASSERT_EQ(findings.size(), 1u);
  EXPECT_EQ(findings[0].record, fo4::FormKey::parse("000800:Unex.esp"));
  EXPECT_EQ(findings[0].subrecord, fo4::Signature::from_string("ZZZZ"));
  EXPECT_EQ(findings[0].severity, fo4::CheckSeverity::warning);
  EXPECT_EQ(findings[0].message, "ZZZZ is not in the authoring list for LVLI");
}
TEST(CheckErrorsUnexpected, ListedSubrecordsAreNotReported) {
  const auto plugin = lvli_plugin({"EDID", "OBND", "LVLD", "LVLF", "LVLO"});
  EXPECT_TRUE(unexpected_findings(plugin, true).empty());
}
}  // namespace sec_test_check_errors_unexpected
