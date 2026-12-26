#include "esm_test_helpers.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/preflight.hpp"
#include <memory>

namespace sec_test_dobj_formlinks {
namespace {
std::vector<std::byte> words(std::initializer_list<std::uint32_t> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}
fo4::test::ByteWriter plugin_header(std::uint32_t records = 1) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(records);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto master : {"Fallout4.esm", "Unused.esm", "Objects.esp"}) {
    fo4::test::ByteWriter name;
    name.raw(master);
    name.u8(0);
    fo4::test::write_subrecord(out, "MAST", name.bytes);
    fo4::test::write_subrecord(out, "DATA", words({0, 0}));
  }
  fo4::test::end_record(out, tes4);
  return out;
}
void append_record(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t id, const std::vector<std::vector<std::byte>>& dnams) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, id);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Record\0", 7});
  for (const auto& dnam : dnams) fo4::test::write_subrecord(out, "DNAM", dnam);
  if (signature == "DOBJ") {
    fo4::test::write_subrecord(out, "ZZZZ", words({0x02000042, 0xDEADBEEF}));
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
std::vector<fo4::PluginKey> reordered_masters() {
  return {fo4::PluginKey::from_filename("Objects.esp"), fo4::PluginKey::from_filename("Fallout4.esm")};
}
}
TEST(FormLink, DobjDnamPackedRowsRemapOnlyObjectsAndPreserveBytes) {
  auto out = plugin_header();
  const auto original = words({0x50535757, 0x02000042, 0x02000042, 0x00000099, 0, 0x02000043, 0xFFFFFFFF, 0});
  append_record(out, "DOBJ", 0x03000800, {original});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto* before = fo4::find_record(plugin, fo4::FormKey::parse("000800:Patch.esp"));
  ASSERT_NE(before, nullptr);
  const auto original_subs = before->subrecords;
  plugin = fo4::remap_plugin_masters(std::move(plugin), reordered_masters());
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, fo4::FormKey::parse("000800:Patch.esp"));
  ASSERT_NE(record, nullptr);
  ASSERT_EQ(record->subrecords.size(), original_subs.size());
  for (std::size_t i = 0; i < original_subs.size(); ++i) {
    EXPECT_EQ(record->subrecords[i].signature, original_subs[i].signature);
    if (i != 1) { EXPECT_EQ(record->subrecords[i].data, original_subs[i].data); }
  }
  EXPECT_EQ(record->subrecords[1].data, words({0x50535757, 0x00000042, 0x02000042, 0x01000099, 0, 0x00000043, 0xFFFFFFFF, 0}));
  const auto links = fo4::collect_form_links(reread);
  ASSERT_EQ(links.size(), 4);
  const std::uint32_t expected[] = {0x00000042, 0x01000099, 0x00000043, 0};
  for (std::size_t i = 0; i < links.size(); ++i) {
    EXPECT_EQ(links[i].record, record->form_key);
    EXPECT_EQ(links[i].subrecord.to_string(), "DNAM");
    EXPECT_EQ(links[i].subrecord_ordinal, 0);
    EXPECT_EQ(links[i].offset, 4 + 8 * i);
    EXPECT_EQ(links[i].raw.value(), expected[i]);
  }
}
TEST(FormLink, DobjDnamTruncatedPayloadsFailClosedWithoutMutation) {
  for (const std::size_t size : {1, 4, 7, 9, 12, 15, 17}) {
    SCOPED_TRACE(size);
    auto malformed = words({0x02000042, 0x00000099, 0x02000043, 0x0000009A, 0});
    malformed.resize(size);
    auto out = plugin_header(2);
    append_record(out, "IPCT", 0x03000799, {words({0x02000042})});
    append_record(out, "DOBJ", 0x03000800, {malformed});
    auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
    EXPECT_THROW((void)fo4::remap_plugin_masters(plugin, reordered_masters()), fo4::FormIdError);
    EXPECT_EQ(fo4::write_plugin(plugin), out.bytes);
    EXPECT_THROW(fo4::rekey_form_links(plugin, fo4::FormKey::parse("000042:Objects.esp"), fo4::FormKey::parse("000043:Objects.esp")), fo4::FormIdError);
    EXPECT_EQ(fo4::write_plugin(plugin), out.bytes);
    const auto links = fo4::collect_form_links(plugin);
    ASSERT_EQ(links.size(), 1);
    EXPECT_EQ(links[0].record, fo4::FormKey::parse("000799:Patch.esp"));
  }
}
TEST(FormLink, DobjDnamSeparateSubrecordsFailClosed) {
  auto out = plugin_header();
  append_record(out, "DOBJ", 0x03000800, {words({0x02000042, 0x00000099}), words({0x02000043, 0x0000009A})});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  EXPECT_THROW((void)fo4::remap_plugin_masters(plugin, reordered_masters()), fo4::FormIdError);
  EXPECT_EQ(fo4::write_plugin(plugin), out.bytes);
  EXPECT_TRUE(fo4::collect_form_links(plugin).empty());
}
TEST(FormLink, DobjDnamEmptyArrayRemainsEmpty) {
  auto out = plugin_header();
  append_record(out, "DOBJ", 0x03000800, {{}});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  plugin = fo4::remap_plugin_masters(std::move(plugin), reordered_masters());
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, fo4::FormKey::parse("000800:Patch.esp"));
  ASSERT_NE(record, nullptr);
  ASSERT_EQ(record->subrecords.size(), 3);
  EXPECT_EQ(record->subrecords[1].signature.to_string(), "DNAM");
  EXPECT_TRUE(record->subrecords[1].data.empty());
  EXPECT_EQ(record->subrecords[2].data, words({0x02000042, 0xDEADBEEF}));
  EXPECT_TRUE(fo4::collect_form_links(reread).empty());
}
TEST(FormLink, DobjDnamCollisionControlsPreserveQuestAndRemapIpctAndInfo) {
  auto out = plugin_header(5);
  const auto quest_data = words({0x02000042, 0, 0});
  append_record(out, "QUST", 0x03000798, {words({0x02000042})});
  append_record(out, "QUST", 0x03000799, {quest_data});
  append_record(out, "DOBJ", 0x03000800, {words({0x02000042, 0x02000043})});
  append_record(out, "IPCT", 0x03000801, {words({0x02000042})});
  append_record(out, "INFO", 0x03000802, {words({0x02000044})});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  plugin = fo4::remap_plugin_masters(std::move(plugin), reordered_masters());
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* quest = fo4::find_record(reread, fo4::FormKey::parse("000799:Patch.esp"));
  const auto* short_quest = fo4::find_record(reread, fo4::FormKey::parse("000798:Patch.esp"));
  ASSERT_NE(short_quest, nullptr);
  ASSERT_EQ(short_quest->subrecords.size(), 2);
  EXPECT_EQ(short_quest->subrecords[1].data, words({0x02000042}));
  ASSERT_NE(quest, nullptr);
  ASSERT_EQ(quest->subrecords.size(), 2);
  EXPECT_EQ(quest->subrecords[1].data, quest_data);
  const auto links = fo4::collect_form_links(reread);
  ASSERT_EQ(links.size(), 3);
  EXPECT_EQ(links[0].raw.value(), 0x00000043);
  EXPECT_EQ(links[0].offset, 4);
  EXPECT_EQ(links[1].record, fo4::FormKey::parse("000801:Patch.esp"));
  EXPECT_EQ(links[1].raw.value(), 0x00000042);
  EXPECT_EQ(links[1].offset, 0);
  EXPECT_EQ(links[2].record, fo4::FormKey::parse("000802:Patch.esp"));
  EXPECT_EQ(links[2].raw.value(), 0x00000044);
  EXPECT_EQ(links[2].offset, 0);
}
TEST(FormLink, DobjDnamDirectRekeyPersistsAndPreservesAllOtherBytes) {
  auto out = plugin_header();
  append_record(out, "DOBJ", 0x03000800, {words({0x02000042, 0x02000042, 0x50535757, 0x00000099})});
  auto expected = plugin_header();
  append_record(expected, "DOBJ", 0x03000800, {words({0x02000042, 0x02000043, 0x50535757, 0x00000099})});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  ASSERT_FALSE(fo4::plugin_original_bytes(plugin).empty());
  fo4::rekey_form_links(plugin, fo4::FormKey::parse("000042:Objects.esp"), fo4::FormKey::parse("000043:Objects.esp"));
  EXPECT_TRUE(fo4::plugin_original_bytes(plugin).empty());
  EXPECT_EQ(fo4::write_plugin(plugin), expected.bytes);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(fo4::write_plugin(reread), expected.bytes);
  const auto links = fo4::collect_form_links(reread);
  ASSERT_EQ(links.size(), 2);
  EXPECT_EQ(links[0].raw.value(), 0x02000043);
  EXPECT_EQ(links[1].raw.value(), 0x00000099);
}
TEST(FormLink, DobjDnamCollectionPreservesDocumentOrder) {
  auto out = plugin_header(3);
  append_record(out, "IPCT", 0x03000799, {words({0x02000041})});
  append_record(out, "DOBJ", 0x03000800, {words({0x02000042, 0x02000042, 0x50535757, 0x00000099})});
  append_record(out, "INFO", 0x03000801, {words({0x02000043})});
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto links = fo4::collect_form_links(plugin);
  ASSERT_EQ(links.size(), 4);
  const char* records[] = {"000799:Patch.esp", "000800:Patch.esp", "000800:Patch.esp", "000801:Patch.esp"};
  const std::size_t offsets[] = {0, 4, 12, 0};
  const std::uint32_t values[] = {0x02000041, 0x02000042, 0x00000099, 0x02000043};
  for (std::size_t i = 0; i < links.size(); ++i) {
    EXPECT_EQ(links[i].record, fo4::FormKey::parse(records[i]));
    EXPECT_EQ(links[i].subrecord.to_string(), "DNAM");
    EXPECT_EQ(links[i].subrecord_ordinal, 0);
    EXPECT_EQ(links[i].offset, offsets[i]);
    EXPECT_EQ(links[i].raw.value(), values[i]);
  }
}
}  // namespace sec_test_dobj_formlinks

namespace sec_test_onam {
namespace {
std::vector<std::byte> make_header(std::vector<std::string_view> masters, std::vector<std::uint32_t> stored_onam = {0x0000DEADu}) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", fo4::RecordFlags::master, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  for (const auto master : masters) {
    std::vector<std::byte> name;
    for (const char ch : master) name.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    name.push_back(std::byte{0});
    fo4::test::write_subrecord(out, "MAST", name);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::ByteWriter stale;
  for (const auto form_id : stored_onam) stale.u32(form_id);
  fo4::test::write_subrecord(out, "ONAM", stale.bytes);
  fo4::test::end_record(out, tes4);
  return out.bytes;
}
fo4::Group top_group(std::string_view signature) {
  fo4::Group group;
  group.header.group_type = static_cast<std::int32_t>(fo4::GroupType::top);
  const auto sig = fo4::Signature::from_string(signature).bytes();
  for (std::size_t i = 0; i < sig.size(); ++i) {
    group.header.label[i] = std::byte{static_cast<std::uint8_t>(sig[i])};
  }
  return group;
}
fo4::Record record(std::string_view signature, std::uint32_t form_id, std::uint32_t flags = 0) {
  fo4::Record value;
  value.header.signature = fo4::Signature::from_string(signature);
  value.header.form_id = fo4::RawFormId{form_id};
  value.header.flags = fo4::RecordFlags{flags};
  value.header.form_version = 131;
  return value;
}
fo4::Group nested_group(fo4::GroupType type) {
  fo4::Group group;
  group.header.group_type = static_cast<std::int32_t>(type);
  return group;
}
std::size_t onam_subrecord_count(const fo4::Plugin& plugin) {
  std::size_t count = 0;
  for (const auto& sub : plugin.tes4.subrecords) { if (sub.signature == fo4::sig_onam) ++count; }
  return count;
}
}  // namespace
TEST(Onam, RebuildIncludesOnlyNonPersistentMasterOwnedFo4Participants) {
  auto plugin = fo4::read_plugin(make_header({"Base.esm"}), "Patch.esm");
  auto cell = top_group("CELL");
  cell.children.emplace_back(record("CELL", 0x00000010u));  // CELL itself is never emitted.
  auto children = nested_group(fo4::GroupType::cell_children);
  auto persistent = nested_group(fo4::GroupType::cell_persistent_children);
  persistent.children.emplace_back( record("REFR", 0x00000101u, fo4::RecordFlags::persistent));
  auto temporary = nested_group(fo4::GroupType::cell_temporary_children);
  temporary.children.emplace_back(record("REFR", 0x00000100u));
  temporary.children.emplace_back(record("PHZD", 0x00000103u));
  temporary.children.emplace_back( record("REFR", 0x00000104u, fo4::RecordFlags::persistent));
  temporary.children.emplace_back(record("WEAP", 0x00000102u));  // Not an ONAM family.
  temporary.children.emplace_back(record("REFR", 0x01000800u));  // Local record.
  children.children.emplace_back(std::move(persistent));
  children.children.emplace_back(std::move(temporary));
  cell.children.emplace_back(std::move(children));
  plugin.groups.push_back(std::move(cell));
  auto dialogue = top_group("DIAL");
  dialogue.children.emplace_back(record("DIAL", 0x00000200u));
  plugin.groups.push_back(std::move(dialogue));
  plugin.original_range.clear();
  fo4::rebuild_tes4_onam(plugin);
  ASSERT_EQ(plugin.header.overrides.size(), 3u);
  EXPECT_EQ(plugin.header.overrides[0], fo4::RawFormId{0x00000100u});
  EXPECT_EQ(plugin.header.overrides[1], fo4::RawFormId{0x00000103u});
  EXPECT_EQ(plugin.header.overrides[2], fo4::RawFormId{0x00000200u});
  EXPECT_EQ(onam_subrecord_count(plugin), 1u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esm");
  ASSERT_EQ(reread.header.overrides.size(), 3u);
  EXPECT_EQ(reread.header.overrides[0], fo4::RawFormId{0x00000100u});
  EXPECT_EQ(reread.header.overrides[1], fo4::RawFormId{0x00000103u});
  EXPECT_EQ(reread.header.overrides[2], fo4::RawFormId{0x00000200u});
}
TEST(Onam, DirtyMasterWriteRebuildsStaleOnamAutomatically) {
  auto plugin = fo4::read_plugin(make_header({"Base.esm"}), "Patch.esm");
  ASSERT_EQ(plugin.header.overrides.size(), 1u);
  EXPECT_EQ(plugin.header.overrides[0], fo4::RawFormId{0x0000DEADu});
  auto dialogue = top_group("DIAL");
  dialogue.children.emplace_back(record("DIAL", 0x00000222u));
  plugin.groups.push_back(std::move(dialogue));
  plugin.original_range.clear();
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esm");
  ASSERT_EQ(reread.header.overrides.size(), 1u);
  EXPECT_EQ(reread.header.overrides[0], fo4::RawFormId{0x00000222u});
}
TEST(Onam, DirtyMasterWriteDropsOnamAfterOverrideRemoval) {
  auto plugin = fo4::read_plugin(make_header({"Base.esm"}), "Patch.esm");
  auto dialogue = top_group("DIAL");
  dialogue.children.emplace_back(record("DIAL", 0x00000222u));
  plugin.groups.push_back(std::move(dialogue));
  plugin.original_range.clear();
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esm");
  ASSERT_EQ(reread.header.overrides.size(), 1u);
  reread.groups.clear();
  reread.original_range.clear();
  const auto without_override = fo4::read_plugin(fo4::write_plugin(reread), "Patch.esm");
  EXPECT_TRUE(without_override.header.overrides.empty());
  EXPECT_EQ(onam_subrecord_count(without_override), 0u);
}
TEST(Onam, EmptyRebuildRemovesStaleOnam) {
  auto plugin = fo4::read_plugin(make_header({"Base.esm"}), "Patch.esm");
  ASSERT_EQ(onam_subrecord_count(plugin), 1u);
  ASSERT_EQ(plugin.header.overrides.size(), 1u);
  plugin.original_range.clear();
  fo4::rebuild_tes4_onam(plugin);
  EXPECT_TRUE(plugin.header.overrides.empty());
  EXPECT_EQ(onam_subrecord_count(plugin), 0u);
}
TEST(Onam, UnchangedSetKeepsStoredOrderAndChangedSetIsRebuiltSorted) {
  auto plugin = fo4::read_plugin( make_header({"Base.esm"}, {0x00000200u, 0x00000100u}), "Patch.esm");
  auto dialogue = top_group("DIAL");
  dialogue.children.emplace_back(record("DIAL", 0x00000100u));
  dialogue.children.emplace_back(record("DIAL", 0x00000200u));
  plugin.groups.push_back(std::move(dialogue));
  plugin.original_range.clear();
  const auto stored = plugin.header.overrides;
  ASSERT_EQ(stored.size(), 2u);
  fo4::rebuild_tes4_onam(plugin);
  EXPECT_EQ(plugin.header.overrides, stored);
  const auto kept = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esm");
  EXPECT_EQ(kept.header.overrides, stored);
  plugin.groups.back().children.emplace_back(record("DIAL", 0x00000300u));
  plugin.original_range.clear();
  fo4::rebuild_tes4_onam(plugin);
  const std::vector<fo4::RawFormId> sorted{
      fo4::RawFormId{0x00000100u}, fo4::RawFormId{0x00000200u}, fo4::RawFormId{0x00000300u}};
  EXPECT_EQ(plugin.header.overrides, sorted);
}
TEST(Onam, MasterReorderPreservesLogicalOverrideIdentity) {
  auto plugin = fo4::read_plugin( make_header({"Base.esm", "Other.esm"}), "Patch.esm");
  auto dialogue = top_group("DIAL");
  dialogue.children.emplace_back(record("DIAL", 0x01000123u));
  plugin.groups.push_back(std::move(dialogue));
  plugin.original_range.clear();
  fo4::rebuild_tes4_onam(plugin);
  ASSERT_EQ(plugin.header.overrides.size(), 1u);
  auto before = fo4::resolve_plugin_form_id( plugin.header.overrides[0], fo4::plugin_form_id_context(plugin));
  EXPECT_EQ(before, fo4::FormKey::parse("000123:Other.esm"));
  plugin = fo4::remap_plugin_masters( std::move(plugin), {fo4::PluginKey::from_filename("Other.esm"), fo4::PluginKey::from_filename("Base.esm")});
  fo4::rebuild_tes4_onam(plugin);
  ASSERT_EQ(plugin.header.overrides.size(), 1u);
  EXPECT_EQ(plugin.header.overrides[0], fo4::RawFormId{0x00000123u});
  const auto after = fo4::resolve_plugin_form_id( plugin.header.overrides[0], fo4::plugin_form_id_context(plugin));
  EXPECT_EQ(after, before);
}
TEST(Onam, Fo4ParticipantsIncludeParwAndNotAcre) {
  auto plugin = fo4::read_plugin(make_header({"Base.esm"}), "Patch.esm");
  auto cell = top_group("CELL");
  cell.children.emplace_back(record("CELL", 0x00000010u));
  auto children = nested_group(fo4::GroupType::cell_children);
  auto temporary = nested_group(fo4::GroupType::cell_temporary_children);
  temporary.children.emplace_back(record("PARW", 0x00000105u));
  temporary.children.emplace_back(record("ACRE", 0x00000106u));
  children.children.emplace_back(std::move(temporary));
  cell.children.emplace_back(std::move(children));
  plugin.groups.push_back(std::move(cell));
  plugin.original_range.clear();
  fo4::rebuild_tes4_onam(plugin);
  EXPECT_EQ(plugin.header.overrides, std::vector<fo4::RawFormId>{fo4::RawFormId{0x00000105u}});
}
}  // namespace sec_test_onam

namespace sec_test_flst_formlink_lists {
namespace {
std::uint32_t nth_raw(const fo4::Record& record, std::string_view signature, std::size_t wanted) {
  const auto sig = fo4::Signature::from_string(signature);
  std::size_t ordinal = 0;
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != sig) continue;
    if (ordinal++ != wanted) continue;
    EXPECT_EQ(subrecord.data.size(), 4u);
    if (subrecord.data.size() != 4) return 0;
    std::uint32_t raw = 0;
    std::memcpy(&raw, subrecord.data.data(), sizeof(raw));
    return raw;
  }
  ADD_FAILURE() << "missing requested subrecord ordinal";
  return 0;
}
std::size_t count_subrecords(const fo4::Record& record, std::string_view signature) {
  const auto sig = fo4::Signature::from_string(signature);
  std::size_t count = 0;
  for (const auto& subrecord : record.subrecords) { if (subrecord.signature == sig) ++count; }
  return count;
}
std::size_t index_of(const fo4::Record& record, std::string_view signature) {
  const auto sig = fo4::Signature::from_string(signature);
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) { if (record.subrecords[i].signature == sig) return i; }
  return record.subrecords.size();
}
std::vector<std::byte> plugin_with_form_lists() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 4, 0x812, 1.0f, 0, 131);
  const auto misc_group = fo4::test::begin_group(out, "MISC", 0);
  const auto misc = fo4::test::begin_record(out, "MISC", 0, 0x00000800, 131);
  fo4::test::end_record(out, misc);
  fo4::test::end_group(out, misc_group);
  const auto kywd_group = fo4::test::begin_group(out, "KYWD", 0);
  const auto kywd = fo4::test::begin_record(out, "KYWD", 0, 0x00000801, 131);
  fo4::test::end_record(out, kywd);
  fo4::test::end_group(out, kywd_group);
  const auto flst_group = fo4::test::begin_group(out, "FLST", 0);
  auto empty = fo4::test::begin_record(out, "FLST", 0, 0x00000810, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("EmptyList"));
  fo4::test::end_record(out, empty);
  auto full = fo4::test::begin_record(out, "FLST", 0, 0x00000811, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("FullList"));
  fo4::test::ByteWriter first;
  first.u32(0x00000800);
  fo4::test::write_subrecord(out, "LNAM", first.bytes);
  fo4::test::ByteWriter second;
  second.u32(0x00000801);
  fo4::test::write_subrecord(out, "LNAM", second.bytes);
  fo4::test::end_record(out, full);
  fo4::test::end_group(out, flst_group);
  return out.bytes;
}
fo4::schema::FormLinkListDescriptor items_descriptor() {
  const auto descriptor = fo4::schema::formlink_list_descriptor_by_field( fo4::Signature::from_string("FLST"), "Items");
  EXPECT_TRUE(descriptor.has_value());
  return descriptor.value_or(fo4::schema::FormLinkListDescriptor{});
}
}  // namespace
TEST(FlstFormLinkList, ResolvesItemsListByFieldAlias) {
  const auto descriptor = fo4::schema::formlink_list_descriptor_by_field( fo4::Signature::from_string("FLST"), "Items");
  ASSERT_TRUE(descriptor.has_value());
  EXPECT_EQ(descriptor->record, fo4::Signature::from_string("FLST"));
  EXPECT_EQ(descriptor->subrecord, fo4::Signature::from_string("LNAM"));
  EXPECT_EQ(descriptor->path, "FLST\\Items");
  EXPECT_TRUE(descriptor->can_insert);
  EXPECT_TRUE(descriptor->wildcard_target);
  EXPECT_TRUE(descriptor->append_when_empty);
  EXPECT_FALSE(descriptor->nullable);
}
TEST(FlstFormLinkList, FieldAliasIsCaseInsensitive) {
  for (const auto* alias : {"items", "ITEMS", "iTeMs", "Items"}) {
    const auto descriptor = fo4::schema::formlink_list_descriptor_by_field( fo4::Signature::from_string("FLST"), alias);
    ASSERT_TRUE(descriptor.has_value()) << alias;
    EXPECT_EQ(descriptor->subrecord, fo4::Signature::from_string("LNAM")) << alias;
  }
}
TEST(FlstFormLinkList, EmptyAliasAndUnknownFieldDoNotResolve) {
  EXPECT_FALSE(fo4::schema::formlink_list_descriptor_by_field( fo4::Signature::from_string("FLST"), "").has_value());
  EXPECT_FALSE(fo4::schema::formlink_list_descriptor_by_field( fo4::Signature::from_string("FLST"), "Nope").has_value());
  EXPECT_FALSE(fo4::schema::formlink_list_descriptor_by_field( fo4::Signature::from_string("RACE"), "Items").has_value());
}
TEST(FlstFormLinkList, WildcardTargetAdmitsAnyRecordType) {
  const auto descriptor = items_descriptor();
  EXPECT_TRUE(fo4::schema::formlink_list_target_allowed( descriptor, fo4::Signature::from_string("MISC")));
  EXPECT_TRUE(fo4::schema::formlink_list_target_allowed( descriptor, fo4::Signature::from_string("KYWD")));
  EXPECT_TRUE(fo4::schema::formlink_list_target_allowed( descriptor, fo4::Signature::from_string("WEAP")));
  EXPECT_TRUE(fo4::schema::formlink_list_targets(descriptor).empty());
}
TEST(FlstFormLinkList, AppendsFirstElementAfterEditorId) {
  auto plugin = fo4::read_plugin(plugin_with_form_lists(), "Lists.esp");
  const auto empty_key = fo4::FormKey::parse("000810:Lists.esp");
  const auto target = fo4::FormKey::parse("000800:Lists.esp");
  const auto descriptor = items_descriptor();
  ASSERT_EQ(fo4::schema::record_formlink_list_size(plugin, empty_key, descriptor), 0u);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, empty_key, descriptor, 0, target), fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Lists.esp");
  const auto* flst = fo4::find_record(reread, empty_key);
  ASSERT_NE(flst, nullptr);
  ASSERT_EQ(count_subrecords(*flst, "LNAM"), 1u);
  EXPECT_EQ(nth_raw(*flst, "LNAM", 0), 0x00000800u);
  EXPECT_GT(index_of(*flst, "LNAM"), index_of(*flst, "EDID"));
}
TEST(FlstFormLinkList, AppendsAtEndOfPopulatedList) {
  auto plugin = fo4::read_plugin(plugin_with_form_lists(), "Lists.esp");
  const auto full_key = fo4::FormKey::parse("000811:Lists.esp");
  const auto target = fo4::FormKey::parse("000801:Lists.esp");
  const auto descriptor = items_descriptor();
  ASSERT_EQ(fo4::schema::record_formlink_list_size(plugin, full_key, descriptor), 2u);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, full_key, descriptor, 2, target), fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Lists.esp");
  const auto* flst = fo4::find_record(reread, full_key);
  ASSERT_NE(flst, nullptr);
  ASSERT_EQ(count_subrecords(*flst, "LNAM"), 3u);
  EXPECT_EQ(nth_raw(*flst, "LNAM", 0), 0x00000800u);
  EXPECT_EQ(nth_raw(*flst, "LNAM", 1), 0x00000801u);
  EXPECT_EQ(nth_raw(*flst, "LNAM", 2), 0x00000801u);
}
TEST(FlstFormLinkList, RemovesRequestedElement) {
  auto plugin = fo4::read_plugin(plugin_with_form_lists(), "Lists.esp");
  const auto full_key = fo4::FormKey::parse("000811:Lists.esp");
  const auto descriptor = items_descriptor();
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element( plugin, full_key, descriptor, 0), fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Lists.esp");
  const auto* flst = fo4::find_record(reread, full_key);
  ASSERT_NE(flst, nullptr);
  ASSERT_EQ(count_subrecords(*flst, "LNAM"), 1u);
  EXPECT_EQ(nth_raw(*flst, "LNAM", 0), 0x00000801u);
}
std::vector<std::byte> plugin_with_duplicate_items() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 4, 0x812, 1.0f, 0, 131);
  const auto misc_group = fo4::test::begin_group(out, "MISC", 0);
  const auto misc = fo4::test::begin_record(out, "MISC", 0, 0x00000800, 131);
  fo4::test::end_record(out, misc);
  fo4::test::end_group(out, misc_group);
  const auto flst_group = fo4::test::begin_group(out, "FLST", 0);
  auto full = fo4::test::begin_record(out, "FLST", 0, 0x00000811, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("Dupes"));
  for (const std::uint32_t value : {0x00000800u, 0x00000801u, 0x00000800u}) {
    fo4::test::ByteWriter link;
    link.u32(value);
    fo4::test::write_subrecord(out, "LNAM", link.bytes);
  }
  fo4::test::end_record(out, full);
  fo4::test::end_group(out, flst_group);
  return out.bytes;
}
TEST(FlstFormLinkList, RemovesEveryElementMatchingValue) {
  auto plugin = fo4::read_plugin(plugin_with_duplicate_items(), "Lists.esp");
  const auto full_key = fo4::FormKey::parse("000811:Lists.esp");
  const auto target = fo4::FormKey::parse("000800:Lists.esp");
  const auto descriptor = items_descriptor();
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_elements_matching( plugin, full_key, descriptor, target), 2u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Lists.esp");
  const auto* flst = fo4::find_record(reread, full_key);
  ASSERT_NE(flst, nullptr);
  ASSERT_EQ(count_subrecords(*flst, "LNAM"), 1u);
  EXPECT_EQ(nth_raw(*flst, "LNAM", 0), 0x00000801u);
}
TEST(FlstFormLinkList, RemoveMatchingLeavesListUnchangedWhenAbsent) {
  auto plugin = fo4::read_plugin(plugin_with_duplicate_items(), "Lists.esp");
  const auto full_key = fo4::FormKey::parse("000811:Lists.esp");
  const auto absent = fo4::FormKey::parse("000809:Lists.esp");
  const auto descriptor = items_descriptor();
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_elements_matching( plugin, full_key, descriptor, absent), 0u);
  EXPECT_EQ(fo4::schema::record_formlink_list_size(plugin, full_key, descriptor), 3u);
}
}  // namespace sec_test_flst_formlink_lists

namespace sec_test_wp9_union_rows {
using fo4::test::esm::f32; using fo4::test::esm::u32; using fo4::test::esm::Bytes; using fo4::test::esm::zstr;
namespace {
constexpr std::uint32_t k_localized_flag = 0x80;
constexpr std::string_view k_text = "000801:Patch.esp";
constexpr std::string_view k_count = "000802:Patch.esp";
constexpr std::string_view k_other = "000803:Patch.esp";
constexpr std::string_view k_scale = "000804:Patch.esp";
constexpr std::string_view k_string_id = "000805:Patch.esp";
constexpr std::string_view k_head = "000810:Patch.esp";
constexpr std::string_view k_action = "000820:Patch.esp";
struct Sub {
  std::string_view signature;
  Bytes data;
};
Bytes i32(std::int32_t value) {
  fo4::test::ByteWriter out;
  out.i32(value);
  return out.bytes;
}
void write_record(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t form_id, const std::vector<Sub>& subrecords) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, form_id);
  for (const auto& subrecord : subrecords) {
    fo4::test::write_subrecord(out, subrecord.signature, std::span<const std::byte>{subrecord.data});
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
std::vector<std::byte> make_plugin(std::uint32_t tes4_flags) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 2304, 1.0f, tes4_flags);
  write_record(out, "GMST", 0x801, {{"EDID", zstr("sRadicleText")}, {"DATA", zstr("Hello")}});
  write_record(out, "GMST", 0x802, {{"EDID", zstr("iRadicleCount")}, {"DATA", i32(7)}});
  write_record(out, "GMST", 0x803, {{"EDID", zstr("xRadicleOther")}, {"DATA", i32(9)}});
  write_record(out, "GMST", 0x804, {{"EDID", zstr("fRadicleScale")}, {"DATA", f32(1.5f)}});
  write_record(out, "GMST", 0x805, {{"EDID", zstr("sRadicleStringId")}, {"DATA", u32(0x00000AB1)}});
  write_record(out, "HDPT", 0x810, {{"EDID", zstr("RadicleHead")}, {"NAM0", u32(0)}, {"NAM1", zstr("Head/Race.nif")},
                {"NAM0", u32(1)}, {"NAM1", zstr("Head/Tri.tri")}, {"NAM0", u32(2)}, {"NAM1", zstr("Head/Chargen.nif")}});
  write_record(out, "AACT", 0x820, {{"EDID", zstr("RadicleAction")}, {"CNAM", Bytes{std::byte{10}, std::byte{20}, std::byte{30}, std::byte{255}}}});
  return out.bytes;
}
fo4::Plugin load(std::uint32_t tes4_flags) { return fo4::read_plugin(make_plugin(tes4_flags), "Patch.esp"); }
fo4::schema::ScalarFieldDescriptor scalar(std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(path);
  if (!field) throw std::invalid_argument("unknown scalar row " + std::string(path));
  return *field;
}
std::vector<Bytes> payloads(const fo4::Plugin& plugin, std::string_view record_key, std::string_view signature) {
  std::vector<Bytes> out;
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(record_key));
  if (record == nullptr) return out;
  for (const auto& subrecord : record->subrecords) { if (subrecord.signature.to_string() == signature) out.push_back(subrecord.data); }
  return out;
}
bool slot_valid(const fo4::Plugin& plugin, std::string_view record_key, std::string_view path) {
  const auto field = scalar(path);
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(record_key));
  return fo4::schema::resolve_field_slots(*record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address) .slots.at(0) .valid;
}
std::string text_value(const fo4::Plugin& plugin, std::string_view record_key, std::string_view path) {
  const auto field = scalar(path);
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(record_key));
  const auto resolved = fo4::schema::resolve_field_slots( *record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
  const auto& slot = resolved.slots.at(0);
  return fo4::schema::decode_scalar( fo4::schema::scalar_slot_bytes(record->subrecords[slot.subrecord].data, slot, field.scalar), field.scalar);
}
}  // namespace
TEST(WP9UnionRows, GameSettingDataFollowsTheXEditDecider) {
  auto plugin = load(0);
  EXPECT_EQ(fo4::set_record_string(plugin, fo4::FormKey::parse(k_text), "GMST\\StringValue", 0, "World"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse(k_count), scalar("GMST\\IntegerValue"), 0, "8"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse(k_other), scalar("GMST\\IntegerValue"), 0, "-4"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse(k_text), scalar("GMST\\IntegerValue"), 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse(k_scale), scalar("GMST\\FloatValue"), 0, "2.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, fo4::FormKey::parse(k_count), "GMST\\StringValue", 0, "x"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payloads(reread, k_text, "DATA"), std::vector<Bytes>{zstr("World")});
  EXPECT_EQ(payloads(reread, k_count, "DATA"), std::vector<Bytes>{i32(8)});
  EXPECT_EQ(payloads(reread, k_other, "DATA"), std::vector<Bytes>{i32(-4)});
  EXPECT_EQ(payloads(reread, k_scale, "DATA"), std::vector<Bytes>{f32(2.5f)});
  EXPECT_TRUE(slot_valid(reread, k_text, "GMST\\StringValue"));
  EXPECT_FALSE(slot_valid(reread, k_text, "GMST\\IntegerValue"));
  EXPECT_TRUE(slot_valid(reread, k_count, "GMST\\IntegerValue"));
  EXPECT_TRUE(slot_valid(reread, k_other, "GMST\\IntegerValue"));
  EXPECT_FALSE(slot_valid(reread, k_other, "GMST\\StringValue"));
  EXPECT_FALSE(slot_valid(reread, k_other, "GMST\\FloatValue"));
  EXPECT_TRUE(slot_valid(reread, k_scale, "GMST\\FloatValue"));
  EXPECT_FALSE(slot_valid(reread, k_scale, "GMST\\IntegerValue"));
}
TEST(WP9UnionRows, GuardFailingTextPayloadIsNotAWidthError) {
  auto plugin = load(0);
  const auto text_key = fo4::FormKey::parse(k_text);
  for (const auto path : {"GMST\\IntegerValue", "GMST\\FloatValue", "GMST\\BooleanValue"}) {
    SCOPED_TRACE(path);
    const auto field = scalar(path);
    const auto* record = fo4::find_record(plugin, text_key);
    ASSERT_NE(record, nullptr);
    const auto resolved = fo4::schema::resolve_field_slots( *record, fo4::schema::scalar_field_shape(field.scalar), field.scalar.address);
    EXPECT_FALSE(resolved.malformed);
    EXPECT_FALSE(resolved.misaligned);
    EXPECT_FALSE(slot_valid(plugin, k_text, path));
    EXPECT_EQ(fo4::record_field_count(plugin, text_key, path), 1u);
    EXPECT_EQ(fo4::set_record_scalar(plugin, text_key, field, 0, "1"), fo4::ScalarMutationStatus::subrecord_missing);
  }
  EXPECT_EQ(text_value(plugin, k_text, "GMST\\StringValue"), "Hello");
  EXPECT_EQ(fo4::set_record_string(plugin, text_key, "GMST\\StringValue", 0, "Bye"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(text_value(reread, k_text, "GMST\\StringValue"), "Bye");
  for (const auto& issue : fo4::schema::preflight_plugin(reread)) {
    EXPECT_NE(issue.path, "GMST\\IntegerValue") << issue.code;
    EXPECT_NE(issue.path, "GMST\\FloatValue") << issue.code;
    EXPECT_NE(issue.path, "GMST\\BooleanValue") << issue.code;
  }
}
TEST(WP9UnionRows, LocalizedGameSettingStringIsRefusedAndNotReadAsText) {
  auto plugin = load(k_localized_flag);
  ASSERT_TRUE(plugin.header.tes4_flags.is_localized());
  EXPECT_TRUE(slot_valid(plugin, k_string_id, "GMST\\StringValue"));
  EXPECT_THROW(static_cast<void>(fo4::set_record_string(plugin, fo4::FormKey::parse(k_string_id), "GMST\\StringValue", 0, "World")), fo4::schema::ScalarError);
  EXPECT_EQ(payloads(plugin, k_string_id, "DATA"), std::vector<Bytes>{u32(0x00000AB1)});
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse(k_count), scalar("GMST\\IntegerValue"), 0, "8"), fo4::ScalarMutationStatus::updated);
  for (const auto& issue : fo4::schema::preflight_plugin(plugin)) { EXPECT_NE(issue.path, "GMST\\StringValue") << issue.code; }
}
TEST(WP9UnionRows, HeadPartPairsEditByIndex) {
  auto plugin = load(0);
  EXPECT_EQ(fo4::record_field_count(plugin, fo4::FormKey::parse(k_head), "HDPT\\PartType"), 3u);
  EXPECT_EQ(fo4::record_field_count(plugin, fo4::FormKey::parse(k_head), "HDPT\\PartFilename"), 3u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse(k_head), scalar("HDPT\\PartType"), 1, "2"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, fo4::FormKey::parse(k_head), "HDPT\\PartFilename", 1, "Head/Edited.tri"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payloads(reread, k_head, "NAM0"), (std::vector<Bytes>{u32(0), u32(2), u32(2)}));
  EXPECT_EQ(payloads(reread, k_head, "NAM1"), (std::vector<Bytes>{zstr("Head/Race.nif"), zstr("Head/Edited.tri"), zstr("Head/Chargen.nif")}));
}
TEST(WP9UnionRows, ActionColorChannelsReadAndWriteTheirBytes) {
  auto plugin = load(0);
  EXPECT_TRUE(slot_valid(plugin, k_action, "AACT\\ColorBlue"));
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse(k_action), scalar("AACT\\ColorRed"), 0, "5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse(k_action), scalar("AACT\\ColorAlpha"), 0, "128"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payloads(reread, k_action, "CNAM"), (std::vector<Bytes>{Bytes{std::byte{5}, std::byte{20}, std::byte{30}, std::byte{128}}}));
  EXPECT_TRUE(slot_valid(reread, k_action, "AACT\\ColorGreen"));
}
}  // namespace sec_test_wp9_union_rows

namespace sec_test_original_storage {
namespace {
std::vector<std::byte> copy_bytes(std::span<const std::byte> bytes) {
  return {bytes.begin(), bytes.end()};
}
}  // namespace
TEST(OriginalStorage, CallerInputCanDieAfterReadPluginReturns) {
  std::vector<std::byte> expected;
  fo4::Plugin plugin;
  {
    auto input = fo4::test::make_minimal_plugin();
    expected = input;
    plugin = fo4::read_plugin(input, "Lifetime.esp");
  }
  EXPECT_EQ(copy_bytes(fo4::plugin_original_bytes(plugin)), expected);
  const auto* record = fo4::find_record(plugin, fo4::RawFormId{0x01000800});
  ASSERT_NE(record, nullptr);
  EXPECT_FALSE(fo4::record_original_bytes(plugin, *record).empty());
  EXPECT_EQ(fo4::write_plugin(plugin), expected);
}
TEST(OriginalStorage, CopyAndMoveKeepSharedOriginalStorageAlive) {
  const auto expected = fo4::test::make_minimal_plugin();
  auto source = fo4::read_plugin(expected, "Copy.esp");
  auto copy = source;
  source = fo4::Plugin{};
  auto moved = std::move(copy);
  EXPECT_EQ(fo4::write_plugin(moved), expected);
}
TEST(OriginalStorage, DirtyRecordDoesNotReuseItsOriginalRange) {
  const auto input = fo4::test::make_minimal_plugin();
  auto plugin = fo4::read_plugin(input, "Dirty.esp");
  auto* record = std::get_if<fo4::Record>(&plugin.groups[0].children[0]);
  ASSERT_NE(record, nullptr);
  ASSERT_EQ(record->subrecords.size(), 1u);
  record->subrecords[0].data[0] = std::byte{'X'};
  record->original_range.clear();
  plugin.original_range.clear();
  const auto written = fo4::write_plugin(plugin);
  EXPECT_NE(written, input);
  const auto reread = fo4::read_plugin(written, "Dirty.esp");
  const auto* reread_record = fo4::find_record(reread, fo4::RawFormId{0x01000800});
  ASSERT_NE(reread_record, nullptr);
  ASSERT_EQ(reread_record->subrecords.size(), 1u);
  EXPECT_EQ(reread_record->subrecords[0].data[0], std::byte{'X'});
}
TEST(OriginalStorage, UnmaterializedPluginWritesIdenticalBytesWithoutDecoding) {
  const auto input = fo4::test::make_minimal_plugin();
  auto plugin = fo4::read_plugin(input, "Unchanged.esp");
  const auto* record = fo4::find_record(plugin, fo4::RawFormId{0x01000800});
  ASSERT_NE(record, nullptr);
  ASSERT_FALSE(record->subrecords.materialized());
  EXPECT_EQ(fo4::write_plugin(plugin), input);
  EXPECT_FALSE(record->subrecords.materialized());
}
TEST(OriginalStorage, DirtyTes4SaveLeavesUntouchedRecordLazy) {
  const auto input = fo4::test::make_minimal_plugin();
  auto plugin = fo4::read_plugin(input, "DirtyTes4.esp");
  plugin.tes4.subrecords[1].data[0] = std::byte{'X'};
  plugin.tes4.original_range.clear();
  plugin.original_range.clear();
  const auto* record = fo4::find_record(plugin, fo4::RawFormId{0x01000800});
  ASSERT_NE(record, nullptr);
  ASSERT_FALSE(record->subrecords.materialized());
  const auto written = fo4::write_plugin(plugin);
  EXPECT_NE(written, input);
  EXPECT_FALSE(record->subrecords.materialized());
}
TEST(OriginalStorage, RejectsRecordRangeFromDifferentPlugin) {
  const auto input = fo4::test::make_minimal_plugin();
  auto source = fo4::read_plugin(input, "Source.esp");
  auto target = fo4::read_plugin(input, "Target.esp");
  target.groups[0].children[0] = source.groups[0].children[0];
  target.original_range.clear();
  EXPECT_THROW(fo4::write_plugin(target), std::logic_error);
}
TEST(OriginalStorage, FullyInvalidatedPluginReleasesBackingStorage) {
  const auto input = fo4::test::make_minimal_plugin();
  auto plugin = fo4::read_plugin(input, "Remap.esp");
  ASSERT_NE(plugin.original_data, nullptr);
  const std::weak_ptr<const std::vector<std::byte>> source = plugin.original_data;
  plugin = fo4::remap_plugin_masters(std::move(plugin), std::vector<fo4::PluginKey>{});
  EXPECT_EQ(plugin.original_data, nullptr);
  EXPECT_TRUE(fo4::plugin_original_bytes(plugin).empty());
  EXPECT_TRUE(source.expired());
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000800:Remap.esp"));
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(record->subrecords.materialized());
  ASSERT_EQ(record->subrecords.size(), 1u);
  const auto& edid = record->subrecords[0].data;
  EXPECT_EQ(record->subrecords[0].signature, fo4::sig_edid);
  EXPECT_EQ(std::string_view(reinterpret_cast<const char*>(edid.data()), edid.size()), std::string_view("sTest\0", 6));
}
}  // namespace sec_test_original_storage
