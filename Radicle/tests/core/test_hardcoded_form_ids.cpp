#include "core_test_common.hpp"
#include "fo4/forms/leveled_list.hpp"
#include "fo4/forms/record_flags.hpp"
#include "fo4/plugin/placed_decode.hpp"
#include "record_flags_fixture.hpp"

namespace sec_test_hardcoded_form_ids {
using namespace fo4::test;
namespace {

fo4::PluginKey hc_key(std::string_view name) { return fo4::PluginKey::from_filename(name); }

fo4::FormKey hc_form(std::string_view name, std::uint32_t local) {
  return fo4::FormKey{hc_key(name), fo4::LocalFormId{local}};
}

fo4::PluginFormIdContext hc_context(std::initializer_list<std::string_view> masters,
                                 std::string_view current = "Patch.esp") {
  fo4::PluginFormIdContext out;
  out.current_plugin = hc_key(current);
  for (const auto master : masters) out.masters.push_back({hc_key(master), fo4::PluginKind::full});
  return out;
}

}  // namespace

TEST(HardcodedFormIds, AnOwnLowIdInAMasterlessPluginStaysOwnThroughResolvePluginFormId) {
  EXPECT_EQ(fo4::resolve_plugin_form_id(fo4::RawFormId{0x14}, hc_context({})), hc_form("Patch.esp", 0x14));
  EXPECT_EQ(fo4::resolve_plugin_form_id(fo4::RawFormId{0x7FF}, hc_context({})), hc_form("Patch.esp", 0x7FF));
  EXPECT_EQ(fo4::resolve_plugin_form_id(fo4::RawFormId{0x14}, hc_context({"Base.esm"})), hc_form("Base.esm", 0x14));
}

TEST(HardcodedFormIds, ALinkBelow0x800WithoutAFallout4MasterIsAGameMasterForm) {
  const auto ctx = hc_context({});
  EXPECT_EQ(fo4::resolve_plugin_link(fo4::RawFormId{0x14}, ctx), hc_form("Fallout4.esm", 0x14));
  EXPECT_EQ(fo4::resolve_plugin_link(fo4::RawFormId{0x1}, ctx), hc_form("Fallout4.esm", 0x1));
  EXPECT_EQ(fo4::resolve_plugin_link(fo4::RawFormId{0x7FF}, ctx), hc_form("Fallout4.esm", 0x7FF));
  EXPECT_EQ(fo4::resolve_plugin_link(fo4::RawFormId{0x14}, hc_context({"Base.esm"})), hc_form("Fallout4.esm", 0x14));
}

TEST(HardcodedFormIds, TheFloorTheCeilingAndMasterIndexedValuesAreNotHardcoded) {
  const auto ctx = hc_context({"Base.esm"});
  EXPECT_TRUE(fo4::resolve_plugin_link(fo4::RawFormId{0}, ctx).owner().empty());
  EXPECT_EQ(fo4::resolve_plugin_link(fo4::RawFormId{0x800}, ctx), hc_form("Base.esm", 0x800));
  EXPECT_EQ(fo4::resolve_plugin_link(fo4::RawFormId{0x800}, hc_context({})), hc_form("Patch.esp", 0x800));
  EXPECT_EQ(fo4::resolve_plugin_link(fo4::RawFormId{0x01000014}, ctx), hc_form("Patch.esp", 0x14));
}

TEST(HardcodedFormIds, WithFallout4AsMasterOneRawLowIdStaysMasterZero) {
  const auto ctx = hc_context({"Base.esm", "Fallout4.esm"});
  EXPECT_EQ(fo4::resolve_plugin_link(fo4::RawFormId{0x00000014}, ctx), hc_form("Base.esm", 0x14));
  EXPECT_EQ(fo4::resolve_plugin_link(fo4::RawFormId{0x01000014}, ctx), hc_form("Fallout4.esm", 0x14));
}

TEST(HardcodedFormIds, ALowIdInFallout4ItselfStaysAMasterOrOwnLink) {
  EXPECT_EQ(fo4::resolve_plugin_link(fo4::RawFormId{0x14}, hc_context({}, "Fallout4.esm")), hc_form("Fallout4.esm", 0x14));
  EXPECT_EQ(fo4::resolve_plugin_link(fo4::RawFormId{0x14}, hc_context({"Base.esm"}, "Fallout4.esm")),
            hc_form("Base.esm", 0x14));
}

TEST(HardcodedFormIds, EncodingAGameMasterLowIdWritesItRawAndRoundTrips) {
  for (const auto& ctx : {hc_context({}), hc_context({"Base.esm"})}) {
    for (const std::uint32_t local : {0x1u, 0x14u, 0x7FFu}) {
      const auto raw = fo4::encode_plugin_form_id(hc_form("Fallout4.esm", local), ctx);
      EXPECT_EQ(raw.value(), local);
      EXPECT_EQ(fo4::resolve_plugin_link(raw, ctx), hc_form("Fallout4.esm", local));
    }
  }
}

TEST(HardcodedFormIds, EncodingKeepsEveryOtherCaseUnchanged) {
  EXPECT_EQ(fo4::encode_plugin_form_id(hc_form("Fallout4.esm", 0x14), hc_context({"Base.esm", "Fallout4.esm"})).value(),
            0x01000014u);
  EXPECT_EQ(fo4::encode_plugin_form_id(hc_form("Fallout4.esm", 0x14), hc_context({}, "Fallout4.esm")).value(),
            0x14u);
  EXPECT_EQ(fo4::encode_plugin_form_id(hc_form("Patch.esp", 0x14), hc_context({})).value(), 0x14u);
  EXPECT_EQ(fo4::encode_plugin_form_id(hc_form("Patch.esp", 0x14), hc_context({"Base.esm"})).value(), 0x01000014u);
  EXPECT_THROW(fo4::encode_plugin_form_id(hc_form("Fallout4.esm", 0x800), hc_context({"Base.esm"})), fo4::FormIdError);
  EXPECT_THROW(fo4::encode_plugin_form_id(hc_form("Base.esm", 0x14), hc_context({"Fallout4.esm"})), fo4::FormIdError);
}

TEST(HardcodedFormIds, ARemapThatWouldChangeWhatALinkReadsAsIsRefused) {
  const CellPlugin patch{
      .name = "Patch.esp",
      .masters = {"Other.esm", "Base.esm"},
      .cell_form = 0x02000900,
      .ref_subs = {{"NAME", std::string{'\x14', '\0', '\0', '\x01'}}, {"DATA", position_data(1.0f, 2.0f, 3.0f)}},
  };
  EXPECT_THROW(fo4::remap_plugin_masters(load(patch), std::vector<fo4::PluginKey>{hc_key("Base.esm"), hc_key("Other.esm")}),
               fo4::FormIdError);
}

TEST(HardcodedFormIds, ARecordIdNeverTakesTheRawLinkShortcut) {
  const CellPlugin patch{
      .name = "Patch.esp",
      .masters = {"Fallout4.esm"},
      .cell_form = 0x01000900,
      .ref_form = 0x14,
      .ref_subs = {{"DATA", position_data(1.0f, 2.0f, 3.0f)}},
  };
  EXPECT_THROW(fo4::remap_plugin_masters(load(patch), std::vector<fo4::PluginKey>{}), fo4::FormIdError);
}

TEST(HardcodedFormIds, UndeleteInAMasterlessPluginAddsTheGameMasterForThePlayer) {
  auto plugin = load(CellPlugin{.name = "Patch.esp", .ref_flags = fo4::RecordFlags::deleted});
  const auto ref = hc_form("Patch.esp", 0x800);
  ASSERT_EQ(fo4::undelete_and_disable_reference(plugin, fo4::env::Environment{}, ref),
            fo4::UndeleteStatus::undeleted);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  ASSERT_EQ(reread.header.masters.size(), 1u);
  EXPECT_EQ(reread.header.masters[0].key, hc_key("Fallout4.esm"));
  const auto* record = fo4::find_record(reread, ref);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(record->header.form_id.value(), 0x01000800u);
  const auto* xesp = subrecord_named(*record, "XESP");
  ASSERT_NE(xesp, nullptr);
  EXPECT_EQ(as_text(xesp->data), std::string("\x14\0\0\0\x01\0\0\0", 8));
  EXPECT_EQ(fo4::resolve_plugin_form_id(fo4::RawFormId{0x14}, fo4::plugin_form_id_context(reread)),
            hc_form("Fallout4.esm", 0x14));
}

TEST(HardcodedFormIds, AMasterInsertMovesAnInteriorNavmeshParentWithItsCell) {
  std::string nvnm{'\x0f', '\0', '\0', '\0'};
  nvnm += std::string(8, '\0') + label_of(0x100) + std::string(64, '\0');
  const CellPlugin patch{
      .name = "Patch.esp",
      .masters = {"M.esm"},
      .cell_form = 0x100,
      .ref_signature = "NAVM",
      .ref_form = 0x01000800,
      .ref_subs = {{"NVNM", nvnm}},
  };
  const auto moved = fo4::remap_plugin_masters(load(patch), std::vector<fo4::PluginKey>{hc_key("A.esm"), hc_key("M.esm")});
  const auto* record = fo4::find_record(moved, hc_form("Patch.esp", 0x800));
  ASSERT_NE(record, nullptr);
  const auto* sub = subrecord_named(*record, "NVNM");
  ASSERT_NE(sub, nullptr);
  EXPECT_EQ(as_text(sub->data).substr(12, 4), label_of(0x01000100));
}

TEST(HardcodedFormIds, ALeveledListItemIsReadAndCheckedAsALink) {
  auto plugin = load(CellPlugin{.name = "Patch.esp", .masters = {"Base.esm"}, .cell_form = 0x01000900, .ref_form = 0x01000800});
  const auto key = fo4::forms::create_leveled_list(plugin, fo4::sig_lvli, std::nullopt, 0, 0, 0);
  fo4::forms::LeveledListEntry entry;
  entry.item = hc_form("Fallout4.esm", 0x0F);
  ASSERT_TRUE(fo4::forms::insert_leveled_list_entry(plugin, key, 0, entry));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(fo4::forms::decode_leveled_list(reread, key).entries.at(0).item, entry.item);
  entry.item = hc_form("Base.esm", 0x100);
  EXPECT_THROW(static_cast<void>(fo4::forms::insert_leveled_list_entry(plugin, key, 1, entry)),
               fo4::forms::LeveledListError);
}

TEST(HardcodedFormIds, UndeleteWritesRawPlayerIdAndAddsNoMaster) {
  const CellPlugin master{.name = "Base.esm"};
  const CellPlugin patch{
      .name = "Patch.esp",
      .masters = {"Base.esm"},
      .cell_form = 0x01000900,
      .ref_flags = fo4::RecordFlags::deleted,
      .ref_subs = {{"NAME", std::string{'\x01', '\x08', '\0', '\0'}},
                   {"DATA", position_data(1.0f, 2.0f, 3.0f)}},
  };
  auto plugin = load(patch);
  const auto ref = fo4::FormKey::parse("000800:Base.esm");
  ASSERT_EQ(fo4::undelete_and_disable_reference(plugin, load_order(master, patch), ref),
            fo4::UndeleteStatus::undeleted);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  ASSERT_EQ(reread.header.masters.size(), 1u);
  const auto* xesp = subrecord_named(*fo4::find_record(reread, ref), "XESP");
  ASSERT_NE(xesp, nullptr);
  EXPECT_EQ(as_text(xesp->data), std::string("\x14\0\0\0\x01\0\0\0", 8));
  EXPECT_EQ(resolved_link(reread, *xesp), hc_form("Fallout4.esm", 0x14));
}

TEST(HardcodedFormIds, RecordLinksStayStrictPastTheMasterTableAndReadLowIdsAsGameMasterForms) {
  const auto ctx = hc_context({"Base.esm"});
  EXPECT_EQ(fo4::resolve_record_link(fo4::RawFormId{0x14}, ctx), hc_form("Fallout4.esm", 0x14));
  EXPECT_EQ(fo4::resolve_record_link(fo4::RawFormId{0x800}, ctx), hc_form("Base.esm", 0x800));
  EXPECT_EQ(fo4::resolve_record_link(fo4::RawFormId{0x01000900}, ctx), hc_form("Patch.esp", 0x900));
  EXPECT_THROW(fo4::resolve_record_link(fo4::RawFormId{0x02000014}, ctx), fo4::FormIdError);
}

TEST(HardcodedFormIds, APlacedReferenceBaseBelow0x800ReadsAsAGameMasterForm) {
  const CellPlugin patch{
      .name = "Patch.esp",
      .ref_subs = {{"NAME", std::string{'\x34', '\0', '\0', '\0'}}, {"DATA", position_data(1.0f, 2.0f, 3.0f)}},
  };
  const auto plugin = load(patch);
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000800:Patch.esp"));
  ASSERT_NE(record, nullptr);
  const auto view = fo4::placed_decode::decode_placed_reference(plugin, *record);
  ASSERT_TRUE(view.has_value());
  ASSERT_TRUE(view->base.has_value());
  EXPECT_EQ(*view->base, hc_form("Fallout4.esm", 0x34));
}

TEST(HardcodedFormIds, ATypedLinkWriteRefusesAKeyThatWouldReadBackAsAnotherForm) {
  const auto ctx = hc_context({"Base.esm"});
  EXPECT_THROW(static_cast<void>(fo4::encode_plugin_link(hc_form("Base.esm", 0x14), ctx)), fo4::FormIdError);
  EXPECT_THROW(static_cast<void>(fo4::encode_plugin_link(hc_form("Patch.esp", 0x100), hc_context({}))),
               fo4::FormIdError);
  EXPECT_EQ(fo4::encode_plugin_link(hc_form("Fallout4.esm", 0x14), ctx).value(), 0x14u);
  EXPECT_EQ(fo4::encode_plugin_link(hc_form("Base.esm", 0x800), ctx).value(), 0x800u);
  EXPECT_EQ(fo4::encode_plugin_link(fo4::FormKey{}, ctx).value(), 0u);
}

}  // namespace sec_test_hardcoded_form_ids
