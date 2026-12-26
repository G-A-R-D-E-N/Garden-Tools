#include "core_test_common.hpp"
#include "fo4/plugin/merge.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/form_links.hpp"
#include <format>
#include <variant>
#include "fo4/checks/plugin_validation.hpp"
namespace sec_test_plugin_merge {
namespace {
struct RecordSpec {
  std::uint32_t form_id;
  std::string_view editor_id;
  std::optional<std::uint32_t> name_link;
};
std::vector<std::byte> make_misc_plugin(const std::vector<RecordSpec>& records,
                                        std::uint32_t next_form_id,
                                        const std::vector<std::string>& masters = {},
                                        std::uint32_t tes4_flags = 0) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", tes4_flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(records.size()));
  hedr.u32(next_form_id);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto& master : masters) {
    std::string terminated{master};
    terminated.push_back('\0');
    fo4::test::write_subrecord(out, "MAST", std::string_view{terminated});
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  if (!records.empty()) {
    const auto group = fo4::test::begin_group(out, "MISC", 0);
    for (const auto& spec : records) {
      const auto record = fo4::test::begin_record(out, "MISC", 0, spec.form_id);
      std::string editor{spec.editor_id};
      editor.push_back('\0');
      fo4::test::write_subrecord(out, "EDID", std::string_view{editor});
      if (spec.name_link.has_value()) {
        fo4::test::ByteWriter link;
        link.u32(*spec.name_link);
        fo4::test::write_subrecord(out, "NAME", link.bytes);
      }
      fo4::test::end_record(out, record);
    }
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
std::vector<std::byte> make_coed_plugin(std::uint32_t form_id, std::uint32_t owner, std::uint32_t union_link) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x801);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  fo4::test::ByteWriter master_data;
  master_data.u32(0);
  master_data.u32(0);
  fo4::test::write_subrecord(out, "DATA", master_data.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "CONT", 0);
  const auto record = fo4::test::begin_record(out, "CONT", 0, form_id);
  fo4::test::ByteWriter cnto;
  cnto.u32(0x0000000F);
  cnto.u32(1);
  fo4::test::write_subrecord(out, "CNTO", cnto.bytes);
  fo4::test::ByteWriter coed;
  coed.u32(owner);
  coed.u32(union_link);
  coed.f32(1.0f);
  fo4::test::write_subrecord(out, "COED", coed.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::string editor_id_text(const fo4::Record& record) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature != fo4::sig_edid) continue;
    std::string text;
    for (const auto byte : sub.data) {
      if (byte != std::byte{0}) text.push_back(static_cast<char>(byte));
    }
    return text;
  }
  return {};
}
std::string editor_id_at(const fo4::Plugin& plugin, std::string_view key) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  return record == nullptr ? std::string{"<missing>"} : editor_id_text(*record);
}
std::optional<fo4::FormKey> name_link_of(const fo4::Plugin& plugin, std::string_view record_key) {
  const auto record = fo4::FormKey::parse(record_key);
  for (const auto& hit : fo4::collect_form_links(plugin)) {
    if (hit.record == record && hit.subrecord == fo4::sig_name) return hit.key;
  }
  return std::nullopt;
}
std::uint32_t coed_union_of(const fo4::Plugin& plugin, std::string_view record_key) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(record_key));
  if (record == nullptr) return 0;
  for (const auto& sub : record->subrecords) {
    if (sub.signature != fo4::Signature::from_string("COED")) continue;
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i) value |= std::to_integer<std::uint32_t>(sub.data[4 + i]) << (8 * i);
    return value;
  }
  return 0;
}
struct RefSpec {
  std::uint32_t form_id;
  std::optional<std::uint32_t> name_link;
};
struct CellSpec {
  std::uint32_t form_id;
  std::string_view editor_id;
  std::vector<RefSpec> refs;
};
void write_zstring(fo4::test::ByteWriter& out, std::string_view signature, std::string_view text) {
  std::string terminated{text};
  terminated.push_back('\0');
  fo4::test::write_subrecord(out, signature, std::string_view{terminated});
}
void write_edid_record(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t form_id,
                       std::string_view editor_id) {
  const auto record = fo4::test::begin_record(out, signature, 0, form_id);
  write_zstring(out, "EDID", editor_id);
  fo4::test::end_record(out, record);
}
void write_plugin_header(fo4::test::ByteWriter& out, std::uint32_t next_form_id,
                         const std::vector<std::string>& masters) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(next_form_id);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto& master : masters) {
    write_zstring(out, "MAST", master);
    fo4::test::write_subrecord(out, "DATA", std::vector<std::byte>(8));
  }
  fo4::test::end_record(out, tes4);
}
struct Nested {
  fo4::test::ByteWriter& out;
  std::size_t at;
  Nested(fo4::test::ByteWriter& writer, std::string_view top) : out(writer), at(fo4::test::begin_group(writer, top, 0)) {}
  Nested(fo4::test::ByteWriter& writer, std::int32_t type, std::uint32_t label)
      : out(writer), at(fo4::test::begin_group(writer, std::string_view{"\0\0\0\0", 4}, type)) {
    writer.patch_u32(at + 8, label);
  }
  ~Nested() { fo4::test::end_group(out, at); }
};
void write_misc_group(fo4::test::ByteWriter& out, const std::vector<RecordSpec>& records) {
  if (records.empty()) return;
  Nested group{out, "MISC"};
  for (const auto& spec : records) write_edid_record(out, "MISC", spec.form_id, spec.editor_id);
}
void write_refr(fo4::test::ByteWriter& out, const RefSpec& ref) {
  const auto record = fo4::test::begin_record(out, "REFR", 0, ref.form_id);
  write_zstring(out, "EDID", "Ref");
  if (ref.name_link.has_value()) {
    fo4::test::ByteWriter link;
    link.u32(*ref.name_link);
    fo4::test::write_subrecord(out, "NAME", link.bytes);
  }
  fo4::test::end_record(out, record);
}
std::vector<std::byte> make_interior_cells_plugin(const std::vector<CellSpec>& cells,
                                                  const std::vector<RecordSpec>& misc, std::uint32_t next_form_id,
                                                  const std::vector<std::string>& masters = {}) {
  fo4::test::ByteWriter out;
  write_plugin_header(out, next_form_id, masters);
  write_misc_group(out, misc);
  {
    Nested top{out, "CELL"};
    for (const auto& cell : cells) {
      const auto object_id = cell.form_id & 0xFFFFFFu;
      Nested block{out, 2, object_id % 10u};
      Nested subblock{out, 3, (object_id / 10u) % 10u};
      const auto record = fo4::test::begin_record(out, "CELL", 0, cell.form_id);
      write_zstring(out, "EDID", cell.editor_id);
      fo4::test::write_subrecord(out, "DATA", std::vector<std::byte>{std::byte{1}, std::byte{0}});
      fo4::test::end_record(out, record);
      if (cell.refs.empty()) continue;
      Nested children{out, 6, cell.form_id};
      Nested temporary{out, 9, cell.form_id};
      for (const auto& ref : cell.refs) write_refr(out, ref);
    }
  }
  return out.bytes;
}
std::vector<std::byte> make_world_plugin() {
  fo4::test::ByteWriter out;
  write_plugin_header(out, 0x806, {});
  write_misc_group(out, {{0x805, "WMisc", std::nullopt}});
  {
    Nested top{out, "WRLD"};
    write_edid_record(out, "WRLD", 0x800, "World");
    Nested world_children{out, 1, 0x800};
    write_edid_record(out, "CELL", 0x801, "WorldPersistent");
    {
      Nested persistent_children{out, 6, 0x801};
      Nested persistent{out, 8, 0x801};
      write_refr(out, {0x802, std::nullopt});
    }
    Nested block{out, 4, 0};
    Nested subblock{out, 5, 1};
    const auto exterior_cell = fo4::test::begin_record(out, "CELL", 0, 0x803);
    write_zstring(out, "EDID", "WorldExterior");
    fo4::test::ByteWriter grid;
    for (const auto v : {9u, 3u, 0u}) grid.u32(v);
    fo4::test::write_subrecord(out, "XCLC", grid.bytes);
    fo4::test::end_record(out, exterior_cell);
    Nested exterior_children{out, 6, 0x803};
    Nested temporary{out, 9, 0x803};
    write_refr(out, {0x804, 0x805u});
  }
  return out.bytes;
}
std::vector<std::byte> make_quest_plugin() {
  fo4::test::ByteWriter out;
  write_plugin_header(out, 0x805, {});
  {
    Nested top{out, "QUST"};
    write_edid_record(out, "QUST", 0x800, "Quest");
    Nested quest_children{out, 10, 0x800};
    write_edid_record(out, "DIAL", 0x801, "Greeting");
    {
      Nested topic_children{out, 7, 0x801};
      write_edid_record(out, "INFO", 0x802, "Hi");
      write_edid_record(out, "INFO", 0x803, "Bye");
    }
    write_edid_record(out, "DIAL", 0x804, "Second");
  }
  return out.bytes;
}
std::vector<std::byte> make_orphan_child_group_plugin() {
  fo4::test::ByteWriter out;
  write_plugin_header(out, 0x802, {});
  {
    Nested top{out, "CELL"};
    Nested children{out, 6, 0x800};
    Nested temporary{out, 9, 0x800};
    write_refr(out, {0x801, std::nullopt});
  }
  return out.bytes;
}
std::string layout(const fo4::Group& group) {
  std::string text = group.header.group_type == 0
                         ? group.header.top_label().to_string()
                         : "G" + std::to_string(group.header.group_type) + ":" + std::format("{:x}", group.header.label_as_u32());
  text += "{";
  for (const auto& child : group.children) {
    if (const auto* record = std::get_if<fo4::Record>(&child)) {
      text += " " + record->header.signature.to_string() + ":" + std::format("{:x}", record->header.form_id.value());
    } else {
      text += " " + layout(std::get<fo4::Group>(child));
    }
  }
  return text + " }";
}
std::string layout_of(const fo4::Plugin& plugin, std::string_view top_label) {
  for (const auto& group : plugin.groups) {
    if (group.header.group_type == 0 && group.header.top_label().to_string() == top_label) return layout(group);
  }
  return "<missing>";
}
fo4::Plugin reload(const fo4::Plugin& plugin) { return fo4::read_plugin(fo4::write_plugin(plugin), "Merged.esp"); }
fo4::PluginMergeReport merge(fo4::Plugin& target, std::vector<const fo4::Plugin*> sources,
                             fo4::FormLinkTypeLookup type_lookup = {}) {
  return fo4::merge_plugins(target, sources, std::move(type_lookup));
}
}  // namespace
TEST(PluginMerge, RenumbersCollidingFormIdsAndRemapsReferencesInsideSubrecords) {
  const auto a = fo4::read_plugin(make_misc_plugin({{0x800, "AOne", std::nullopt}}, 0x801), "A.esp");
  const auto b = fo4::read_plugin(
      make_misc_plugin({{0x800, "BOne", std::nullopt}, {0x801, "BTwo", 0x800u}}, 0x802), "B.esp");
  const auto a_bytes = fo4::test::original_bytes(a);
  const auto b_bytes = fo4::test::original_bytes(b);
  auto target = fo4::make_empty_plugin("Merged.esp");
  const auto report = merge(target, {&a, &b});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::merged) << report.message;
  EXPECT_EQ(report.native_records_copied, 3u);
  EXPECT_EQ(report.override_records_copied, 0u);
  ASSERT_EQ(report.renumbered.size(), 1u);
  EXPECT_EQ(report.renumbered[0].from, fo4::FormKey::parse("000800:B.esp"));
  EXPECT_EQ(report.renumbered[0].to, fo4::FormKey::parse("000802:Merged.esp"));
  EXPECT_EQ(editor_id_at(target, "000800:Merged.esp"), "AOne");
  EXPECT_EQ(editor_id_at(target, "000801:Merged.esp"), "BTwo");
  EXPECT_EQ(editor_id_at(target, "000802:Merged.esp"), "BOne");
  EXPECT_EQ(name_link_of(target, "000801:Merged.esp"), fo4::FormKey::parse("000802:Merged.esp"));
  EXPECT_EQ(target.header.next_form_id, 0x803u);
  EXPECT_EQ(fo4::test::original_bytes(a), a_bytes);
  EXPECT_EQ(fo4::test::original_bytes(b), b_bytes);
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(target), "Merged.esp");
  EXPECT_EQ(editor_id_at(reloaded, "000801:Merged.esp"), "BTwo");
  EXPECT_EQ(name_link_of(reloaded, "000801:Merged.esp"), fo4::FormKey::parse("000802:Merged.esp"));
}
TEST(PluginMerge, FoldsASourceThatMastersAnotherSourceIntoTheTarget) {
  const auto a = fo4::read_plugin(make_misc_plugin({{0x800, "AOne", std::nullopt}}, 0x801), "A.esp");
  const auto b = fo4::read_plugin(
      make_misc_plugin({{0x00000800, "AOneOverride", std::nullopt}, {0x01000800, "BOne", 0x00000800u}},
                       0x801, {"A.esp"}),
      "B.esp");
  auto target = fo4::make_empty_plugin("Merged.esp");
  const auto report = merge(target, {&b, &a});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::merged) << report.message;
  EXPECT_EQ(report.overrides_replaced, 1u);
  EXPECT_TRUE(report.masters.empty());
  EXPECT_TRUE(target.header.masters.empty());
  EXPECT_EQ(editor_id_at(target, "000800:Merged.esp"), "AOneOverride");
  EXPECT_EQ(editor_id_at(target, "000801:Merged.esp"), "BOne");
  EXPECT_EQ(name_link_of(target, "000801:Merged.esp"), fo4::FormKey::parse("000800:Merged.esp"));
}
TEST(PluginMerge, CombinesMastersAndRewritesLinksToTheMergedMasterOrder) {
  const auto a = fo4::read_plugin(
      make_misc_plugin({{0x01000800, "AOne", 0x00000123u}}, 0x801, {"Fallout4.esm"}), "A.esp");
  const auto b = fo4::read_plugin(
      make_misc_plugin({{0x02000800, "BOne", 0x01000123u}}, 0x801, {"Other.esm", "Fallout4.esm"}),
      "B.esp");
  auto target = fo4::make_empty_plugin("Merged.esp");
  const auto report = merge(target, {&a, &b});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::merged) << report.message;
  ASSERT_EQ(target.header.masters.size(), 2u);
  EXPECT_EQ(target.header.masters[0].key.filename(), "Fallout4.esm");
  EXPECT_EQ(target.header.masters[1].key.filename(), "Other.esm");
  ASSERT_EQ(report.masters_added.size(), 2u);
  EXPECT_EQ(name_link_of(target, "000800:Merged.esp"), fo4::FormKey::parse("000123:Fallout4.esm"));
  EXPECT_EQ(name_link_of(target, "000801:Merged.esp"), fo4::FormKey::parse("000123:Fallout4.esm"));
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(target), "Merged.esp");
  EXPECT_EQ(name_link_of(reloaded, "000801:Merged.esp"), fo4::FormKey::parse("000123:Fallout4.esm"));
}
TEST(PluginMerge, RefusesWhenTheCombinedMastersExceedTheLimit) {
  std::vector<std::string> first_masters;
  std::vector<std::string> second_masters;
  for (int i = 0; i < 130; ++i) {
    first_masters.push_back("First" + std::to_string(i) + ".esm");
    second_masters.push_back("Second" + std::to_string(i) + ".esm");
  }
  const auto a = fo4::read_plugin(
      make_misc_plugin({{0x82000800, "AOne", std::nullopt}}, 0x801, first_masters), "A.esp");
  const auto b = fo4::read_plugin(
      make_misc_plugin({{0x82000800, "BOne", std::nullopt}}, 0x801, second_masters), "B.esp");
  auto target = fo4::make_empty_plugin("Merged.esp");
  const auto before = fo4::write_plugin(target);
  const auto report = merge(target, {&a, &b});
  EXPECT_EQ(report.status, fo4::PluginMergeStatus::master_limit_exceeded);
  EXPECT_TRUE(report.masters_added.empty());
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(PluginMerge, MovesInteriorCellsWithTheirReferencesAndRebucketsThemByTheNewFormId) {
  const auto a = fo4::read_plugin(
      make_interior_cells_plugin({{0x801, "ACell", {{0x802, 0x800u}}}}, {{0x800, "AMisc", std::nullopt}}, 0x803), "A.esp");
  const auto b = fo4::read_plugin(
      make_interior_cells_plugin({{0x801, "BCell", {{0x802, 0x800u}}}}, {{0x800, "BMisc", std::nullopt}}, 0x803), "B.esp");
  auto target = fo4::make_empty_plugin("Merged.esp");
  const auto report = merge(target, {&a, &b});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::merged) << report.message;
  EXPECT_EQ(report.native_records_copied, 6u);
  const std::string expected =
      "CELL{ G2:2{ G3:5{ CELL:804 G6:804{ G9:804{ REFR:805 } } } } G2:9{ G3:4{ CELL:801 G6:801{ G9:801{ REFR:802 } } } } }";
  EXPECT_EQ(layout_of(target, "CELL"), expected);
  const auto reloaded = reload(target);
  EXPECT_EQ(layout_of(reloaded, "CELL"), expected);
  EXPECT_EQ(editor_id_at(reloaded, "000804:Merged.esp"), "BCell");
  EXPECT_EQ(name_link_of(reloaded, "000802:Merged.esp"), fo4::FormKey::parse("000800:Merged.esp"));
  EXPECT_EQ(name_link_of(reloaded, "000805:Merged.esp"), fo4::FormKey::parse("000803:Merged.esp"));
}
TEST(PluginMerge, MovesAWorldspaceWithItsPersistentAndExteriorCellsAndRelabelsTheWorldChildren) {
  const auto other = fo4::read_plugin(
      make_misc_plugin({{0x800, "OtherOne", std::nullopt}, {0x805, "OtherTwo", std::nullopt}}, 0x806), "Other.esp");
  const auto world = fo4::read_plugin(make_world_plugin(), "World.esp");
  auto target = fo4::make_empty_plugin("Merged.esp");
  const auto report = merge(target, {&other, &world});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::merged) << report.message;
  ASSERT_EQ(report.renumbered.size(), 2u);
  EXPECT_EQ(report.renumbered[0].to, fo4::FormKey::parse("000806:Merged.esp"));
  EXPECT_EQ(report.renumbered[1].to, fo4::FormKey::parse("000807:Merged.esp"));
  const std::string expected =
      "WRLD{ WRLD:807 G1:807{ CELL:801 G6:801{ G8:801{ REFR:802 } } G4:0{ G5:1{ CELL:803 G6:803{ G9:803{ REFR:804 } } } } } }";
  EXPECT_EQ(layout_of(target, "WRLD"), expected);
  const auto reloaded = reload(target);
  EXPECT_EQ(layout_of(reloaded, "WRLD"), expected);
  EXPECT_EQ(name_link_of(reloaded, "000804:Merged.esp"), fo4::FormKey::parse("000806:Merged.esp"));
}
TEST(PluginMerge, MovesAQuestWithItsDialogueTopicsAndInfosAndRelabelsEveryChildGroup) {
  const auto other = fo4::read_plugin(make_misc_plugin({{0x800, "OtherOne", std::nullopt}}, 0x801), "Other.esp");
  const auto quest = fo4::read_plugin(make_quest_plugin(), "Quest.esp");
  auto target = fo4::make_empty_plugin("Merged.esp");
  const auto report = merge(target, {&other, &quest});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::merged) << report.message;
  ASSERT_EQ(report.renumbered.size(), 1u);
  EXPECT_EQ(report.renumbered[0].to, fo4::FormKey::parse("000805:Merged.esp"));
  const std::string expected = "QUST{ QUST:805 G10:805{ DIAL:801 G7:801{ INFO:802 INFO:803 } DIAL:804 } }";
  EXPECT_EQ(layout_of(target, "QUST"), expected);
  EXPECT_EQ(layout_of(reload(target), "QUST"), expected);
}
TEST(PluginMerge, FoldsTwoSourcesThatOverrideTheSameMasterCellIntoOneCellAndOneChildGroup) {
  const std::vector<std::string> masters{"Base.esm"};
  auto a = fo4::read_plugin(
      make_interior_cells_plugin({{0x00000100, "ACell", {{0x01000800, std::nullopt}}}}, {}, 0x801, masters), "A.esp");
  const auto b = fo4::read_plugin(
      make_interior_cells_plugin({{0x00000100, "BCell", {{0x01000800, std::nullopt}}}}, {}, 0x801, masters), "B.esp");
  a.header.overrides.push_back(fo4::RawFormId{0x00000100u});
  auto target = fo4::read_plugin(make_interior_cells_plugin({{0x00000100, "TargetCell", {}}}, {}, 0x800, masters), "Merged.esp");
  const auto report = merge(target, {&a, &b});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::merged) << report.message;
  ASSERT_EQ(report.target_replaced.size(), 1u);
  EXPECT_EQ(report.target_replaced[0], fo4::FormKey::parse("000100:Base.esm"));
  EXPECT_EQ(report.override_records_copied, 2u);
  EXPECT_EQ(report.overrides_replaced, 1u);
  EXPECT_EQ(report.native_records_copied, 2u);
  const std::string expected = "CELL{ G2:6{ G3:5{ CELL:100 G6:100{ G9:100{ REFR:1000800 REFR:1000801 } } } } }";
  const auto reloaded = reload(target);
  EXPECT_EQ(layout_of(reloaded, "CELL"), expected);
  EXPECT_EQ(editor_id_at(reloaded, "000100:Base.esm"), "BCell");
}
TEST(PluginMerge, RefusesARecordTheTargetHoldsInADifferentPlaceOfItsRecordTree) {
  const std::vector<std::string> masters{"Base.esm"};
  auto target = fo4::read_plugin(
      make_interior_cells_plugin({{0x00000100, "TargetCell", {{0x00000300, std::nullopt}}}}, {}, 0x800, masters),
      "Merged.esp");
  const auto source = fo4::read_plugin(
      make_interior_cells_plugin({{0x00000200, "SourceCell", {{0x00000300, std::nullopt}}}}, {}, 0x800, masters),
      "Source.esp");
  const auto before = fo4::write_plugin(target);
  const auto report = merge(target, {&source});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::refused) << report.message;
  ASSERT_EQ(report.refused.size(), 1u);
  EXPECT_EQ(report.refused[0].record, fo4::FormKey::parse("000300:Base.esm"));
  EXPECT_NE(report.refused[0].reason.find("different place"), std::string::npos);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(PluginMerge, RefusesAChildGroupThatDoesNotFollowItsOwnerRecordAndLeavesTheTargetUntouched) {
  const auto a = fo4::read_plugin(make_misc_plugin({{0x800, "AOne", std::nullopt}}, 0x801), "A.esp");
  const auto damaged = fo4::read_plugin(make_orphan_child_group_plugin(), "Damaged.esp");
  auto target = fo4::make_empty_plugin("Merged.esp");
  const auto before = fo4::write_plugin(target);
  const auto report = merge(target, {&a, &damaged});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::refused) << report.message;
  ASSERT_EQ(report.refused.size(), 1u);
  EXPECT_EQ(report.refused[0].source.filename(), "Damaged.esp");
  EXPECT_TRUE(report.refused[0].record.owner().empty());
  EXPECT_NE(report.refused[0].reason.find("does not directly follow"), std::string::npos);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(PluginMerge, KeepsTheExistingTargetRecordsAndRenumbersTheSourceAroundThem) {
  auto target = fo4::read_plugin(
      make_misc_plugin({{0x800, "TargetOne", std::nullopt}, {0x801, "TargetTwo", 0x800u}}, 0x802),
      "Target.esp");
  const auto source = fo4::read_plugin(
      make_misc_plugin({{0x801, "SourceOne", std::nullopt}, {0x803, "SourceTwo", 0x801u}}, 0x804),
      "Source.esp");
  const auto report = merge(target, {&source});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::merged) << report.message;
  ASSERT_EQ(report.renumbered.size(), 1u);
  EXPECT_EQ(report.renumbered[0].from, fo4::FormKey::parse("000801:Source.esp"));
  EXPECT_EQ(report.renumbered[0].to, fo4::FormKey::parse("000802:Target.esp"));
  EXPECT_EQ(editor_id_at(target, "000801:Target.esp"), "TargetTwo");
  EXPECT_EQ(editor_id_at(target, "000802:Target.esp"), "SourceOne");
  EXPECT_EQ(editor_id_at(target, "000803:Target.esp"), "SourceTwo");
  EXPECT_EQ(name_link_of(target, "000803:Target.esp"), fo4::FormKey::parse("000802:Target.esp"));
  EXPECT_EQ(name_link_of(target, "000801:Target.esp"), fo4::FormKey::parse("000800:Target.esp"));
  EXPECT_EQ(target.header.next_form_id, 0x804u);
}
TEST(PluginMerge, RefusesASourceThatListsTheTargetAsMaster) {
  const auto source = fo4::read_plugin(
      make_misc_plugin({{0x01000800, "SourceOne", 0x00000800u}}, 0x801, {"Merged.esp"}), "Source.esp");
  auto target = fo4::make_empty_plugin("Merged.esp");
  const auto report = merge(target, {&source});
  EXPECT_EQ(report.status, fo4::PluginMergeStatus::invalid_input);
  EXPECT_TRUE(target.groups.empty());
}
TEST(PluginMerge, RefusesALocalizedSource) {
  const auto source = fo4::read_plugin(
      make_misc_plugin({{0x800, "SourceOne", std::nullopt}}, 0x801, {}, 0x80), "Source.esp");
  auto target = fo4::make_empty_plugin("Merged.esp");
  const auto report = merge(target, {&source});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::refused);
  ASSERT_EQ(report.refused.size(), 1u);
  EXPECT_TRUE(report.refused[0].record.owner().empty());
  EXPECT_TRUE(target.groups.empty());
}
TEST(PluginMerge, RefusesEveryRecordWithADanglingOwnPluginLinkAndKeepsTheTargetBytes) {
  auto target = fo4::read_plugin(make_misc_plugin({{0x800, "TargetOne", std::nullopt}}, 0x801), "Target.esp");
  const auto a = fo4::read_plugin(make_misc_plugin({{0x801, "AOne", 0x00000999u}}, 0x802), "A.esp");
  const auto b = fo4::read_plugin(make_misc_plugin({{0x802, "BOne", 0x00000998u}}, 0x803), "B.esp");
  const auto before = fo4::write_plugin(target);
  const auto report = merge(target, {&a, &b});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::refused) << report.message;
  ASSERT_EQ(report.refused.size(), 2u);
  EXPECT_EQ(report.refused[0].record, fo4::FormKey::parse("000801:A.esp"));
  EXPECT_NE(report.refused[0].reason.find("000999:A.esp"), std::string::npos);
  EXPECT_EQ(report.refused[1].record, fo4::FormKey::parse("000802:B.esp"));
  EXPECT_NE(report.refused[1].reason.find("000998:B.esp"), std::string::npos);
  EXPECT_EQ(report.native_records_copied, 0u);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(PluginMerge, RemapsAMixedTypeLinkWhoseOwnerLivesInAMasterOnlyWithASuppliedLookup) {
  const auto a = fo4::read_plugin(make_misc_plugin({{0x800, "AOne", std::nullopt}}, 0x801), "A.esp");
  const auto b = fo4::read_plugin(make_coed_plugin(0x01000800, 0x00000123, 0x01000800), "B.esp");
  auto unsupplied = fo4::make_empty_plugin("Merged.esp");
  EXPECT_EQ(merge(unsupplied, {&a, &b}).status, fo4::PluginMergeStatus::failed);
  EXPECT_TRUE(unsupplied.groups.empty());
  auto target = fo4::make_empty_plugin("Merged.esp");
  const auto report = merge(target, {&a, &b}, [](const fo4::FormKey& key) -> std::optional<fo4::Signature> {
    if (key == fo4::FormKey::parse("000123:Fallout4.esm")) return fo4::Signature::from_string("NPC_");
    return std::nullopt;
  });
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::merged) << report.message;
  EXPECT_EQ(coed_union_of(target, "000801:Merged.esp"), 0x01000801u);
}
TEST(PluginMerge, CountsOverridesOfRecordsAlreadyInTheTargetSeparatelyFromEarlierCopies) {
  const std::vector<std::string> masters{"Fallout4.esm"};
  auto target = fo4::read_plugin(
      make_misc_plugin({{0x00000123, "TargetOverride", std::nullopt}}, 0x800, masters), "Target.esp");
  const auto first = fo4::read_plugin(
      make_misc_plugin({{0x00000123, "FirstOverride", std::nullopt}}, 0x800, masters), "First.esp");
  const auto second = fo4::read_plugin(
      make_misc_plugin({{0x00000123, "SecondOverride", std::nullopt}}, 0x800, masters), "Second.esp");
  const auto report = merge(target, {&first, &second});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::merged) << report.message;
  ASSERT_EQ(report.target_replaced.size(), 1u);
  EXPECT_EQ(report.target_replaced[0], fo4::FormKey::parse("000123:Fallout4.esm"));
  EXPECT_EQ(report.overrides_replaced, 1u);
  EXPECT_EQ(report.override_records_copied, 2u);
  EXPECT_EQ(editor_id_at(target, "000123:Fallout4.esm"), "SecondOverride");
}
TEST(PluginMerge, SearchesTheLightRangeWhenTheLightTargetNextIdIsAboveIt) {
  auto target = fo4::read_plugin(
      make_misc_plugin({{0x800, "TargetOne", std::nullopt}}, 0x2000, {}, 0x200), "Light.esl");
  const auto source = fo4::read_plugin(make_misc_plugin({{0x800, "SourceOne", std::nullopt}}, 0x801), "Source.esp");
  const auto report = merge(target, {&source});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::merged) << report.message;
  ASSERT_EQ(report.renumbered.size(), 1u);
  EXPECT_EQ(report.renumbered[0].to, fo4::FormKey::parse("000801:Light.esl"));
  EXPECT_EQ(editor_id_at(target, "000801:Light.esl"), "SourceOne");
}
TEST(PluginMerge, RefusesASourceThatDefinesTheSameFormIdTwice) {
  const auto duplicated = fo4::read_plugin(
      make_misc_plugin({{0x800, "One", std::nullopt}, {0x800, "Two", std::nullopt}}, 0x801), "Dup.esp");
  auto target = fo4::make_empty_plugin("Merged.esp");
  const auto before = fo4::write_plugin(target);
  const auto report = merge(target, {&duplicated});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::refused) << report.message;
  ASSERT_EQ(report.refused.size(), 1u);
  EXPECT_EQ(report.refused[0].record, fo4::FormKey::parse("000800:Dup.esp"));
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(PluginMerge, RefusesARawCompressedRecordAndLeavesTheTargetUntouched) {
  auto source = fo4::read_plugin(make_misc_plugin({{0x800, "SourceOne", std::nullopt}}, 0x801), "Source.esp");
  const std::vector<std::byte> payload{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}};
  ASSERT_TRUE(fo4::set_record_raw_compressed_payload(source, fo4::FormKey::parse("000800:Source.esp"), 16, payload));
  auto target = fo4::make_empty_plugin("Merged.esp");
  const auto before = fo4::write_plugin(target);
  const auto report = merge(target, {&source});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::refused) << report.message;
  EXPECT_NE(report.message.find("nothing was changed"), std::string::npos);
  ASSERT_EQ(report.refused.size(), 1u);
  EXPECT_EQ(report.refused[0].record, fo4::FormKey::parse("000800:Source.esp"));
  EXPECT_NE(report.refused[0].reason.find("raw compressed"), std::string::npos);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(PluginMerge, RefusesSourcesThatListEachOtherAsMastersInACycle) {
  const auto a = fo4::read_plugin(
      make_misc_plugin({{0x01000800, "AOne", std::nullopt}}, 0x801, {"B.esp"}), "A.esp");
  const auto b = fo4::read_plugin(
      make_misc_plugin({{0x01000800, "BOne", std::nullopt}}, 0x801, {"A.esp"}), "B.esp");
  auto target = fo4::make_empty_plugin("Merged.esp");
  const auto before = fo4::write_plugin(target);
  const auto report = merge(target, {&a, &b});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::invalid_input) << report.message;
  EXPECT_NE(report.message.find("cycle"), std::string::npos);
  EXPECT_EQ(report.native_records_copied, 0u);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(PluginMerge, RefusesALocalizedTargetAndLeavesItUntouched) {
  const auto source = fo4::read_plugin(make_misc_plugin({{0x800, "SourceOne", std::nullopt}}, 0x801), "Source.esp");
  auto target = fo4::read_plugin(make_misc_plugin({}, 0x800, {}, 0x80), "Merged.esp");
  const auto before = fo4::write_plugin(target);
  const auto report = merge(target, {&source});
  ASSERT_EQ(report.status, fo4::PluginMergeStatus::invalid_input) << report.message;
  EXPECT_NE(report.message.find("target plugin is localized"), std::string::npos);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
}  // namespace sec_test_plugin_merge
namespace sec_test_reachability {
namespace {
void top_record(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t id,
                std::initializer_list<std::pair<std::string_view, std::vector<std::byte>>> subs) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, id);
  for (const auto& [name, data] : subs) fo4::test::write_subrecord(out, name, data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
std::vector<std::byte> u32(std::uint32_t value) {
  fo4::test::ByteWriter w;
  w.u32(value);
  return w.bytes;
}
std::vector<std::byte> u16(std::uint16_t value) {
  fo4::test::ByteWriter w;
  w.u16(value);
  return w.bytes;
}
fo4::Plugin make_game() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(8);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  top_record(out, "KYWD", 0x800, {});
  top_record(out, "KYWD", 0x801, {});
  top_record(out, "NPC_", 0x802, {{"ACBS", u32(0x4)}, {"KSIZ", u32(1)}, {"KWDA", u32(0x800)}});
  top_record(out, "NPC_", 0x803, {{"ACBS", u32(0x0)}});
  const auto cells = fo4::test::begin_group(out, "CELL", 0);
  const auto cell = fo4::test::begin_record(out, "CELL", 0, 0x804);
  fo4::test::end_record(out, cell);
  const auto children = fo4::test::begin_group(out, "CELL", 6);
  const auto temporary = fo4::test::begin_group(out, "CELL", 9);
  const auto refr = fo4::test::begin_record(out, "REFR", 0, 0x805);
  fo4::test::end_record(out, refr);
  fo4::test::end_group(out, temporary);
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, cells);
  top_record(out, "QUST", 0x806, {{"DNAM", u16(0x1)}});
  top_record(out, "GMST", 0x807, {});
  return fo4::read_plugin(out.bytes, "Fallout4.esm");
}
std::vector<std::string> unreachable(const fo4::Plugin& plugin) {
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  std::vector<std::string> out;
  for (const auto& item : fo4::find_unreachable(load_order, 0)) out.push_back(item.key.to_string());
  return out;
}
}  // namespace
TEST(Reachability, ReportsRecordsNoRootReaches) {
  EXPECT_EQ(unreachable(make_game()),
            (std::vector<std::string>{"000801:Fallout4.esm", "000803:Fallout4.esm", "000804:Fallout4.esm",
                                      "000805:Fallout4.esm"}));
}
TEST(Reachability, SharedWorkbenchKeywordKeepsRecipeTargetsReachable) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f); hedr.u32(7); hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  top_record(out, "KYWD", 0x810, {});
  top_record(out, "FURN", 0x811, {{"WBDT", u32(1)}, {"KSIZ", u32(1)}, {"KWDA", u32(0x810)}});
  top_record(out, "FURN", 0x812, {{"WBDT", u32(1)}, {"KSIZ", u32(1)}, {"KWDA", u32(0x810)}});
  top_record(out, "COBJ", 0x813, {{"BNAM", u32(0x810)}, {"CNAM", u32(0x814)}});
  top_record(out, "MISC", 0x814, {});
  top_record(out, "COBJ", 0x815, {{"CNAM", u32(0x811)}});
  top_record(out, "COBJ", 0x816, {{"CNAM", u32(0x812)}});
  const auto plugin = fo4::read_plugin(out.bytes, "Fallout4.esm");
  const auto missing = unreachable(plugin);
  EXPECT_EQ(std::count(missing.begin(), missing.end(), "000814:Fallout4.esm"), 0);
}
TEST(Reachability, LowIdsInACustomFirstMasterAreNotEngineRoots) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  top_record(out, "KYWD", 0x014, {});
  auto plugin = fo4::read_plugin(out.bytes, "CustomMaster.esm");
  EXPECT_EQ(unreachable(plugin), std::vector<std::string>{"000014:CustomMaster.esm"});
}
TEST(Reachability, NoReachLinksDoNotReachTheirTarget) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(4);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto ctda = [](std::uint8_t type, std::uint32_t compare, std::uint32_t param1) {
    fo4::test::ByteWriter w;
    w.u32(type);
    w.u32(compare);
    w.u16(560);
    w.u16(0);
    w.u32(param1);
    w.u32(0);
    w.u32(0);
    w.u32(0);
    w.u32(0xFFFFFFFFu);
    return w.bytes;
  };
  top_record(out, "KYWD", 0x810, {});
  top_record(out, "QUST", 0x811, {{"DNAM", u16(0x0)}});
  top_record(out, "DIAL", 0x812, {{"QNAM", u32(0x811)}});
  top_record(out, "KYWD", 0x814, {});
  top_record(out, "GLOB", 0x815, {});
  top_record(out, "COBJ", 0x813,
             {{"CNAM", u32(0x812)}, {"BNAM", u32(0x810)}, {"CTDA", ctda(0x04, 0x815, 0x814)}});
  auto plugin = fo4::read_plugin(out.bytes, "Fallout4.esm");
  const auto links = fo4::collect_form_links(plugin);
  EXPECT_TRUE(std::ranges::any_of(links, [](const fo4::FormLinkHit& hit) {
    return hit.subrecord.to_string() == "CTDA" && hit.offset == 12 && hit.key.local().value() == 0x814;
  }));
  EXPECT_EQ(unreachable(plugin), (std::vector<std::string>{"000810:Fallout4.esm", "000811:Fallout4.esm",
                                                           "000814:Fallout4.esm"}));
}
TEST(Reachability, AComplexRecordFollowsTheLinksOfEveryVersion) {
  const auto dnam = [](std::uint32_t object) {
    fo4::test::ByteWriter w;
    w.u32(0);
    w.u32(object);
    return w.bytes;
  };
  fo4::test::ByteWriter base;
  const auto base_tes4 = fo4::test::begin_record(base, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(3);
  hedr.u32(0x900);
  fo4::test::write_subrecord(base, "HEDR", hedr.bytes);
  fo4::test::end_record(base, base_tes4);
  top_record(base, "KYWD", 0x821, {});
  top_record(base, "KYWD", 0x822, {});
  top_record(base, "DOBJ", 0x820, {{"DNAM", dnam(0x821)}});
  const auto master = fo4::read_plugin(base.bytes, "Fallout4.esm");
  fo4::test::ByteWriter patch;
  const auto patch_tes4 = fo4::test::begin_record(patch, "TES4", 0, 0);
  fo4::test::write_subrecord(patch, "HEDR", hedr.bytes);
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(patch, "MAST", std::string_view{"Fallout4.esm\0", 13});
  fo4::test::write_subrecord(patch, "DATA", data.bytes);
  fo4::test::end_record(patch, patch_tes4);
  top_record(patch, "DOBJ", 0x820, {{"DNAM", dnam(0x822)}});
  const auto override_plugin = fo4::read_plugin(patch.bytes, "Patch.esp");
  const std::vector<const fo4::Plugin*> load_order{&master, &override_plugin};
  EXPECT_TRUE(fo4::find_unreachable(load_order, 0).empty());
}
}  // namespace sec_test_reachability
