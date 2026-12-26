#include "core_test_common.hpp"
#include "fo4/plugin/maintenance.hpp"
#include "fo4/plugin/plugin_delta.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/checks/plugin_validation.hpp"
#include "fo4/schema/condition_functions.hpp"
namespace sec_test_maintenance_nested {
namespace {
struct Nested {
  std::string_view parent;
  std::int32_t children_type;
  std::int32_t inner_type;
  std::string_view child;
  std::string_view child_edid;
};
fo4::Plugin make_nested(std::string_view name, bool with_master, const Nested& spec) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (with_master) {
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "MAST", std::string_view{"Base.esm\0", 9});
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  const auto top = fo4::test::begin_group(out, spec.parent, 0);
  const auto parent = fo4::test::begin_record(out, spec.parent, 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Parent\0", 7});
  fo4::test::end_record(out, parent);
  const auto children = fo4::test::begin_group(out, spec.parent, spec.children_type);
  out.patch_u32(children + 8, 0x800);
  const auto inner = spec.inner_type < 0 ? 0 : fo4::test::begin_group(out, spec.parent, spec.inner_type);
  if (spec.inner_type >= 0) out.patch_u32(inner + 8, 0x800);
  const auto child = fo4::test::begin_record(out, spec.child, 0, 0x00000801);
  fo4::test::write_subrecord(out, "EDID", spec.child_edid);
  fo4::test::end_record(out, child);
  if (spec.inner_type >= 0) fo4::test::end_group(out, inner);
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, top);
  return fo4::read_plugin(out.bytes, std::string(name));
}
constexpr Nested k_cell{"CELL", 6, 9, "REFR", std::string_view{"Ref\0", 4}};
constexpr Nested k_topic{"DIAL", 7, -1, "INFO", std::string_view{"Info\0", 5}};
constexpr Nested k_quest{"QUST", 10, -1, "DIAL", std::string_view{"Topic\0", 6}};
std::vector<fo4::FormKey> itm_keys(const fo4::Plugin& base, const fo4::Plugin& patch) {
  const std::vector<const fo4::Plugin*> load_order{&base, &patch};
  std::vector<fo4::FormKey> keys;
  for (const auto& item : fo4::find_identical_to_master(load_order, 1)) keys.push_back(item.key);
  return keys;
}
}  // namespace
TEST(MaintenanceNested, ItmReferenceAndItsCellAreBothFoundChildFirst) {
  const auto base = make_nested("Base.esm", false, k_cell);
  const auto patch = make_nested("Patch.esp", true, k_cell);
  EXPECT_EQ(itm_keys(base, patch), (std::vector<fo4::FormKey>{
                                       fo4::FormKey::parse("000801:Base.esm"),
                                       fo4::FormKey::parse("000800:Base.esm")}));
}
TEST(MaintenanceNested, ItmInfoAndItsTopicAreBothFound) {
  const auto base = make_nested("Base.esm", false, k_topic);
  const auto patch = make_nested("Patch.esp", true, k_topic);
  EXPECT_EQ(itm_keys(base, patch), (std::vector<fo4::FormKey>{
                                       fo4::FormKey::parse("000801:Base.esm"),
                                       fo4::FormKey::parse("000800:Base.esm")}));
}
// Regression: Quest Children groups were not treated as the quest's children, so an unchanged QUST over edited
// dialogue was reported as ITM and removing it dropped the whole dialogue group.
TEST(MaintenanceNested, ChangedQuestDialogueKeepsItsIdenticalQuest) {
  const auto base = make_nested("Base.esm", false, k_quest);
  auto changed = k_quest;
  changed.child_edid = std::string_view{"Edited\0", 7};
  auto patch = make_nested("Patch.esp", true, changed);
  EXPECT_TRUE(itm_keys(base, patch).empty());
  const auto delta = fo4::create_plugin_delta(make_nested("Patch.esp", true, k_quest), patch);
  EXPECT_EQ(delta.removed_identical, 0u);
  EXPECT_NE(fo4::find_record(delta.plugin, fo4::FormKey::parse("000801:Base.esm")), nullptr);
}
TEST(MaintenanceNested, ItmTopicAndItsQuestAreBothFoundChildFirst) {
  const auto base = make_nested("Base.esm", false, k_quest);
  const auto patch = make_nested("Patch.esp", true, k_quest);
  EXPECT_EQ(itm_keys(base, patch), (std::vector<fo4::FormKey>{
                                       fo4::FormKey::parse("000801:Base.esm"),
                                       fo4::FormKey::parse("000800:Base.esm")}));
}
TEST(MaintenanceNested, ChangedReferenceKeepsItsIdenticalCell) {
  const auto base = make_nested("Base.esm", false, k_cell);
  auto changed = k_cell;
  changed.child_edid = std::string_view{"Moved\0", 6};
  const auto patch = make_nested("Patch.esp", true, changed);
  EXPECT_TRUE(itm_keys(base, patch).empty());
}
TEST(MaintenanceNested, RemoveRecordsDropsNestedItmAndTheGroupsItEmptied) {
  const auto base = make_nested("Base.esm", false, k_cell);
  auto patch = make_nested("Patch.esp", true, k_cell);
  const auto keys = itm_keys(base, patch);
  ASSERT_EQ(fo4::remove_records(patch, keys), 2u);
  EXPECT_TRUE(patch.groups.empty());
  const auto reread = fo4::read_plugin(fo4::write_plugin(patch), "Patch.esp");
  EXPECT_TRUE(reread.groups.empty());
}
TEST(MaintenanceNested, RemoveRecordsKeepsParentWhoseChildStays) {
  auto patch = make_nested("Patch.esp", true, k_cell);
  const std::vector<fo4::FormKey> keys{fo4::FormKey::parse("000801:Base.esm")};
  ASSERT_EQ(fo4::remove_records(patch, keys), 1u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(patch), "Patch.esp");
  EXPECT_NE(fo4::find_record(reread, fo4::FormKey::parse("000800:Base.esm")), nullptr);
  EXPECT_EQ(fo4::find_record(reread, fo4::FormKey::parse("000801:Base.esm")), nullptr);
}
TEST(MaintenanceNested, RemoveRecordsDropsEmptyChildGroupOfTheParentItRemoves) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto parent = fo4::test::begin_record(out, "CELL", 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Parent\0", 7});
  fo4::test::end_record(out, parent);
  const auto children = fo4::test::begin_group(out, "CELL", 6);
  out.patch_u32(children + 8, 0x800);
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, top);
  auto base = fo4::read_plugin(out.bytes, "Base.esm");
  const std::vector<fo4::FormKey> keys{fo4::FormKey::parse("000800:Base.esm")};
  ASSERT_EQ(fo4::remove_records(base, keys), 1u);
  EXPECT_TRUE(base.groups.empty());
  const auto reread = fo4::read_plugin(fo4::write_plugin(base), "Base.esm");
  EXPECT_TRUE(reread.groups.empty());
}
TEST(MaintenanceNested, RemoveRecordsDropsChildGroupLeftHoldingOnlyEmptySubgroups) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto parent = fo4::test::begin_record(out, "CELL", 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Parent\0", 7});
  fo4::test::end_record(out, parent);
  const auto children = fo4::test::begin_group(out, "CELL", 6);
  out.patch_u32(children + 8, 0x800);
  const auto child = fo4::test::begin_record(out, "REFR", 0, 0x00000801);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Ref\0", 4});
  fo4::test::end_record(out, child);
  const auto empty_temporary = fo4::test::begin_group(out, "CELL", 9);
  out.patch_u32(empty_temporary + 8, 0x800);
  fo4::test::end_group(out, empty_temporary);
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, top);
  auto base = fo4::read_plugin(out.bytes, "Base.esm");
  const std::vector<fo4::FormKey> keys{fo4::FormKey::parse("000801:Base.esm")};
  ASSERT_EQ(fo4::remove_records(base, keys), 1u);
  ASSERT_EQ(base.groups.size(), 1u);
  ASSERT_EQ(base.groups[0].children.size(), 1u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(base), "Base.esm");
  ASSERT_EQ(reread.groups.size(), 1u);
  EXPECT_EQ(reread.groups[0].children.size(), 1u);
  EXPECT_NE(fo4::find_record(reread, fo4::FormKey::parse("000800:Base.esm")), nullptr);
  EXPECT_EQ(fo4::find_record(reread, fo4::FormKey::parse("000801:Base.esm")), nullptr);
}
namespace {
fo4::Plugin two_parents(std::string_view name, bool with_master, std::string_view parent, std::int32_t children_type,
                        std::string_view child, std::uint32_t child_parent) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(3);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (with_master) {
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "MAST", std::string_view{"Base.esm\0", 9});
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  const auto top = fo4::test::begin_group(out, parent, 0);
  for (const std::uint32_t id : {0x800u, 0x802u}) {
    const auto record = fo4::test::begin_record(out, parent, 0, id);
    fo4::test::end_record(out, record);
    if (id != child_parent) continue;
    const auto children = fo4::test::begin_group(out, parent, children_type);
    out.patch_u32(children + 8, id);
    const auto record_child = fo4::test::begin_record(out, child, 0, 0x801);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"Same\0", 5});
    fo4::test::end_record(out, record_child);
    fo4::test::end_group(out, children);
  }
  fo4::test::end_group(out, top);
  return fo4::read_plugin(out.bytes, std::string(name));
}
}  // namespace
TEST(MaintenanceNested, ReferenceMovedToAnotherCellIsNotItm) {
  const auto base = two_parents("Base.esm", false, "CELL", 6, "REFR", 0x800);
  const auto patch = two_parents("Patch.esp", true, "CELL", 6, "REFR", 0x802);
  for (const auto& key : itm_keys(base, patch)) {
    EXPECT_NE(key, fo4::FormKey::parse("000801:Base.esm"));
  }
}
TEST(MaintenanceNested, InfoMovedToAnotherTopicIsNotItm) {
  const auto base = two_parents("Base.esm", false, "DIAL", 7, "INFO", 0x800);
  const auto patch = two_parents("Patch.esp", true, "DIAL", 7, "INFO", 0x802);
  for (const auto& key : itm_keys(base, patch)) {
    EXPECT_NE(key, fo4::FormKey::parse("000801:Base.esm"));
  }
}
TEST(MaintenanceNested, RemoveRecordsDropsNonEmptyChildGroupWhenParentIsRemoved) {
  auto patch = make_nested("Patch.esp", true, k_cell);
  const std::vector<fo4::FormKey> keys{fo4::FormKey::parse("000800:Base.esm")};
  ASSERT_EQ(fo4::remove_records(patch, keys), 1u);
  EXPECT_TRUE(patch.groups.empty());
  const auto reread = fo4::read_plugin(fo4::write_plugin(patch), "Patch.esp");
  EXPECT_TRUE(reread.groups.empty());
}
}  // namespace sec_test_maintenance_nested
namespace sec_test_esl_compaction {
namespace {
struct RecordSpec {
  std::string_view signature;
  std::uint32_t form_id;
  std::string_view editor_id;
  std::optional<std::uint32_t> name_link;
};
std::vector<std::byte> make_flat_plugin(std::initializer_list<RecordSpec> records,
                                        std::uint32_t next_form_id,
                                        std::string_view master = {}) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(records.size()));
  hedr.u32(next_form_id);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (!master.empty()) {
    std::string terminated{master};
    terminated.push_back('\0');
    fo4::test::write_subrecord(out, "MAST", std::string_view{terminated});
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  std::optional<std::size_t> group;
  std::string_view open;
  for (const auto& spec : records) {
    if (!group.has_value() || open != spec.signature) {
      if (group.has_value()) fo4::test::end_group(out, *group);
      group = fo4::test::begin_group(out, spec.signature, 0);
      open = spec.signature;
    }
    const auto record = fo4::test::begin_record(out, spec.signature, 0, spec.form_id);
    fo4::test::write_subrecord(out, "EDID", spec.editor_id);
    if (spec.name_link.has_value()) {
      fo4::test::ByteWriter link;
      link.u32(*spec.name_link);
      fo4::test::write_subrecord(out, "NAME", link.bytes);
    }
    fo4::test::end_record(out, record);
  }
  if (group.has_value()) fo4::test::end_group(out, *group);
  return out.bytes;
}
std::vector<std::byte> make_cell_plugin(std::uint32_t cell_id,
                                        std::uint32_t reference_id,
                                        std::uint32_t next_form_id) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(next_form_id);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto cell = fo4::test::begin_record(out, "CELL", 0, cell_id);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Cell\0", 5});
  fo4::test::end_record(out, cell);
  const auto children = fo4::test::begin_group(out, std::string_view{"\0\0\0\0", 4}, 6);
  out.patch_u32(children + 8, cell_id);
  const auto reference = fo4::test::begin_record(out, "REFR", 0, reference_id);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Ref\0", 4});
  fo4::test::end_record(out, reference);
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, top);
  return out.bytes;
}
const fo4::Group* group_of_type(const fo4::Plugin& plugin, std::int32_t type) {
  const fo4::Group* found = nullptr;
  fo4::visit_groups(plugin, [&](const fo4::Group& group) {
    if (found == nullptr && group.header.group_type == type) found = &group;
  });
  return found;
}
}  // namespace
TEST(EslCompaction, MovesOutOfRangeRecordsAndKeepsInRangeSlots) {
  const auto in_range = fo4::FormKey::parse("000800:Compact.esp");
  const auto out_of_range = fo4::FormKey::parse("009000:Compact.esp");
  const auto moved = fo4::FormKey::parse("000801:Compact.esp");
  auto plugin = fo4::read_plugin(
      make_flat_plugin({{"MISC", 0x800, std::string_view{"Target\0", 7}, std::nullopt},
                        {"MISC", 0x9000, std::string_view{"Mover\0", 6}, 0x800}},
                       0x9001),
      "Compact.esp");
  const auto result = fo4::compact_to_esl(plugin);
  EXPECT_EQ(result.status, fo4::EslCompactionStatus::compacted);
  EXPECT_EQ(result.remapped, 1u);
  EXPECT_EQ(result.next_form_id, 0x802u);
  EXPECT_TRUE(result.blockers.empty());
  EXPECT_NE(fo4::find_record(plugin, in_range), nullptr);
  EXPECT_EQ(fo4::find_record(plugin, out_of_range), nullptr);
  ASSERT_NE(fo4::find_record(plugin, moved), nullptr);
  EXPECT_EQ(fo4::find_record(plugin, moved)->header.form_id, fo4::RawFormId{0x00000801});
  EXPECT_EQ(plugin.header.next_form_id, 0x802u);
  EXPECT_FALSE(plugin.header.tes4_flags.is_small_file());
  const auto links = fo4::collect_form_links(plugin);
  const auto link = std::find_if(links.begin(), links.end(), [&](const auto& hit) {
    return hit.record == moved && hit.subrecord == fo4::sig_name;
  });
  ASSERT_NE(link, links.end());
  EXPECT_EQ(link->key, in_range);
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(plugin), "Compact.esp");
  EXPECT_NE(fo4::find_record(reloaded, moved), nullptr);
  EXPECT_EQ(reloaded.header.next_form_id, 0x802u);
}
TEST(EslCompaction, RelabelsTheMovedRecordsChildGroup) {
  auto plugin =
      fo4::read_plugin(make_cell_plugin(0x9000, 0x800, 0x9001), "Compact.esp");
  const auto moved = fo4::FormKey::parse("000801:Compact.esp");
  const auto result = fo4::compact_to_esl(plugin);
  EXPECT_EQ(result.status, fo4::EslCompactionStatus::compacted);
  EXPECT_EQ(result.remapped, 1u);
  ASSERT_NE(fo4::find_record(plugin, moved), nullptr);
  EXPECT_EQ(fo4::find_record(plugin, fo4::FormKey::parse("009000:Compact.esp")), nullptr);
  const auto* children = group_of_type(plugin, 6);
  ASSERT_NE(children, nullptr);
  EXPECT_EQ(children->header.label_as_u32(), 0x00000801u);
  EXPECT_NE(fo4::find_record(plugin, fo4::FormKey::parse("000800:Compact.esp")), nullptr);
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(plugin), "Compact.esp");
  const auto* reloaded_children = group_of_type(reloaded, 6);
  ASSERT_NE(reloaded_children, nullptr);
  EXPECT_EQ(reloaded_children->header.label_as_u32(), 0x00000801u);
}
TEST(EslCompaction, CompactsNestedOutOfRangeCellChildrenAndRoundTrips) {
  auto plugin =
      fo4::read_plugin(make_cell_plugin(0x800, 0x9000, 0x9001), "Compact.esp");
  const auto result = fo4::compact_to_esl(plugin);
  EXPECT_EQ(result.status, fo4::EslCompactionStatus::compacted);
  EXPECT_EQ(result.remapped, 1u);
  EXPECT_EQ(result.next_form_id, 0x802u);
  EXPECT_TRUE(result.blockers.empty());
  EXPECT_EQ(fo4::find_record(plugin, fo4::FormKey::parse("009000:Compact.esp")), nullptr);
  ASSERT_NE(fo4::find_record(plugin, fo4::FormKey::parse("000801:Compact.esp")), nullptr);
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(plugin), "Compact.esp");
  EXPECT_NE(fo4::find_record(reloaded, fo4::FormKey::parse("000801:Compact.esp")), nullptr);
  const auto* children = group_of_type(reloaded, 6);
  ASSERT_NE(children, nullptr);
  EXPECT_EQ(children->header.label_as_u32(), 0x00000800u);
}
TEST(EslCompaction, RefusesUnsupportedNestedGroupTypeWithoutMutation) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x9001);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto cell = fo4::test::begin_record(out, "CELL", 0, 0x800);
  fo4::test::end_record(out, cell);
  const auto unknown = fo4::test::begin_group(out, std::string_view{"\0\0\0\0", 4}, 99);
  const auto refr = fo4::test::begin_record(out, "REFR", 0, 0x9000);
  fo4::test::end_record(out, refr);
  fo4::test::end_group(out, unknown);
  fo4::test::end_group(out, top);
  auto plugin = fo4::read_plugin(out.bytes, "Compact.esp");
  const auto original = fo4::test::original_bytes(plugin);
  const auto result = fo4::compact_to_esl(plugin);
  EXPECT_EQ(result.status, fo4::EslCompactionStatus::blocked_nested_records);
  EXPECT_EQ(result.remapped, 0u);
  ASSERT_EQ(result.blockers.size(), 1u);
  EXPECT_EQ(result.blockers[0].key, fo4::FormKey::parse("009000:Compact.esp"));
  EXPECT_TRUE(result.blockers[0].nested);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(EslCompaction, LowersNextFormIdWhenEveryRecordIsAlreadyInRange) {
  auto plugin = fo4::read_plugin(
      make_flat_plugin({{"MISC", 0x800, std::string_view{"Only\0", 5}, std::nullopt}}, 0x9001),
      "Compact.esp");
  const auto result = fo4::compact_to_esl(plugin);
  EXPECT_EQ(result.status, fo4::EslCompactionStatus::already_compatible);
  EXPECT_EQ(result.remapped, 0u);
  EXPECT_EQ(result.next_form_id, 0x801u);
  EXPECT_EQ(plugin.header.next_form_id, 0x801u);
  EXPECT_FALSE(plugin.header.tes4_flags.is_small_file());
  EXPECT_NE(fo4::find_record(plugin, fo4::FormKey::parse("000800:Compact.esp")), nullptr);
}
TEST(EslCompaction, SlotRangeFollowsTheHardcodedRangeRule) {
  const auto without_masters = fo4::read_plugin(
      make_flat_plugin({{"MISC", 0x800, std::string_view{"Only\0", 5}, std::nullopt}}, 0x801),
      "Compact.esp");
  EXPECT_EQ(fo4::esl_slot_range(without_masters).first, 0x800u);
  EXPECT_EQ(fo4::esl_slot_range(without_masters).last, 0xFFFu);
  EXPECT_EQ(fo4::esl_slot_range(without_masters).capacity, 0x800u);
  const auto with_master = fo4::read_plugin(
      make_flat_plugin({{"MISC", 0x800, std::string_view{"Only\0", 5}, std::nullopt}}, 0x801,
                       "Master.esm"),
      "Compact.esp");
  EXPECT_EQ(fo4::esl_slot_range(with_master).first, 0x001u);
  EXPECT_EQ(fo4::esl_slot_range(with_master).last, 0xFFFu);
  EXPECT_EQ(fo4::esl_slot_range(with_master).capacity, 0xFFFu);
}
// Invariant: fails when the load-order health scan's ESL verdict disagrees with compact_to_esl on a plugin with child groups.
TEST(EslCompaction, HealthScanVerdictMatchesCompactionForCellPlugins) {
  const auto movable = fo4::read_plugin(make_cell_plugin(0x9000, 0x800, 0x9001), "Compact.esp");
  const auto nested = fo4::read_plugin(make_cell_plugin(0x800, 0x9000, 0x9001), "Compact.esp");
  const std::vector<const fo4::Plugin*> movable_order{&movable};
  const std::vector<const fo4::Plugin*> nested_order{&nested};
  EXPECT_EQ(fo4::scan_load_order_health(movable_order)[0].esl, fo4::EslVerdict::needs_compaction);
  EXPECT_EQ(fo4::scan_load_order_health(nested_order)[0].esl, fo4::EslVerdict::needs_compaction);
}
}  // namespace sec_test_esl_compaction
namespace sec_test_check_errors_conditions {
namespace {
constexpr std::uint8_t k_use_aliases = 0x02;
constexpr std::uint8_t k_use_global = 0x04;
constexpr std::uint16_t k_get_distance = 1;
constexpr std::uint16_t k_get_seconds_passed = 12;
constexpr std::uint16_t k_get_in_faction = 71;
constexpr std::uint16_t k_get_event_data = 576;
constexpr std::uint32_t k_run_on_reference = 2;
std::uint32_t run_on_max() { return fo4::schema::condition_run_ons().back().value; }
struct Condition {
  std::uint16_t function{0};
  std::uint8_t flags{0};
  std::uint32_t comparison{0};
  std::uint32_t param1{0};
  std::uint32_t run_on{0};
  std::uint32_t reference{0};
};
Condition condition(std::uint16_t function, std::uint32_t param1 = 0) {
  Condition out;
  out.function = function;
  out.param1 = param1;
  return out;
}
void write_header(fo4::test::ByteWriter& out) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
}
void write_empty_record(fo4::test::ByteWriter& out, std::string_view signature,
                        std::uint32_t form_id) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, form_id);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
void write_condition(fo4::test::ByteWriter& out, const Condition& value) {
  fo4::test::ByteWriter data;
  data.u8(value.flags);
  data.u8(0);
  data.u8(0);
  data.u8(0);
  data.u32(value.comparison);
  data.u16(value.function);
  data.u16(0);
  data.u32(value.param1);
  data.u32(0);
  data.u32(value.run_on);
  data.u32(value.reference);
  data.u32(0xFFFFFFFFu);
  fo4::test::write_subrecord(out, "CTDA", data.bytes);
}
fo4::Plugin make_condition_plugin(const std::vector<Condition>& conditions) {
  fo4::test::ByteWriter out;
  write_header(out);
  write_empty_record(out, "FACT", 0x000800);
  write_empty_record(out, "WEAP", 0x000801);
  write_empty_record(out, "GLOB", 0x000802);
  const auto group = fo4::test::begin_group(out, "PERK", 0);
  const auto record = fo4::test::begin_record(out, "PERK", 0, 0x000803);
  for (const auto& value : conditions) write_condition(out, value);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Cond.esp");
}
std::vector<fo4::CheckFinding> findings_for(const std::vector<Condition>& conditions) {
  auto plugin = make_condition_plugin(conditions);
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  return fo4::check_load_order(load_order);
}
std::vector<fo4::CheckFinding> of_code(const std::vector<fo4::CheckFinding>& findings,
                                       fo4::CheckCode code) {
  std::vector<fo4::CheckFinding> out;
  std::copy_if(findings.begin(), findings.end(), std::back_inserter(out),
               [&](const fo4::CheckFinding& finding) { return finding.code == code; });
  return out;
}
}  // namespace
TEST(CheckErrorsConditions, ParameterOfWrongRecordTypeIsReported) {
  const auto wrong_type = of_code(findings_for({condition(k_get_in_faction, 0x000801)}),
                                  fo4::CheckCode::wrong_target_type);
  ASSERT_EQ(wrong_type.size(), 1u);
  EXPECT_EQ(wrong_type[0].target, fo4::FormKey::parse("000801:Cond.esp"));
  EXPECT_EQ(wrong_type[0].record, fo4::FormKey::parse("000803:Cond.esp"));
  EXPECT_EQ(wrong_type[0].subrecord.to_string(), "CTDA");
  EXPECT_EQ(wrong_type[0].offset, 12u);
  EXPECT_EQ(wrong_type[0].severity, fo4::CheckSeverity::error);
}
TEST(CheckErrorsConditions, ParameterOfExpectedRecordTypeIsNotReported) {
  const auto findings = findings_for({condition(k_get_in_faction, 0x000800)});
  EXPECT_TRUE(of_code(findings, fo4::CheckCode::wrong_target_type).empty());
  EXPECT_TRUE(of_code(findings, fo4::CheckCode::unresolved_link).empty());
}
TEST(CheckErrorsConditions, UnresolvedParameterTargetIsAnError) {
  const auto unresolved = of_code(findings_for({condition(k_get_in_faction, 0x000999)}),
                                  fo4::CheckCode::unresolved_link);
  ASSERT_EQ(unresolved.size(), 1u);
  EXPECT_EQ(unresolved[0].target, fo4::FormKey::parse("000999:Cond.esp"));
  EXPECT_EQ(unresolved[0].offset, 12u);
  EXPECT_EQ(unresolved[0].severity, fo4::CheckSeverity::error);
}
TEST(CheckErrorsConditions, AliasFlagSkipsReferenceParameterLink) {
  Condition aliased = condition(k_get_distance, 0x000999);
  aliased.flags = k_use_aliases;
  EXPECT_TRUE(of_code(findings_for({aliased}), fo4::CheckCode::unresolved_link).empty());
  const auto plain = condition(k_get_distance, 0x000999);
  EXPECT_EQ(of_code(findings_for({plain}), fo4::CheckCode::unresolved_link).size(), 1u);
}
TEST(CheckErrorsConditions, ComparisonGlobalMustBeGlob) {
  Condition wrong = condition(k_get_seconds_passed);
  wrong.flags = k_use_global;
  wrong.comparison = 0x000800;
  const auto wrong_type = of_code(findings_for({wrong}), fo4::CheckCode::wrong_target_type);
  ASSERT_EQ(wrong_type.size(), 1u);
  EXPECT_EQ(wrong_type[0].target, fo4::FormKey::parse("000800:Cond.esp"));
  EXPECT_EQ(wrong_type[0].offset, 4u);
  Condition global = wrong;
  global.comparison = 0x000802;
  EXPECT_TRUE(of_code(findings_for({global}), fo4::CheckCode::wrong_target_type).empty());
}
TEST(CheckErrorsConditions, ReferenceRunOnChecksReferenceSignatures) {
  Condition wrong = condition(k_get_seconds_passed);
  wrong.run_on = k_run_on_reference;
  wrong.reference = 0x000800;
  const auto wrong_type = of_code(findings_for({wrong}), fo4::CheckCode::wrong_target_type);
  ASSERT_EQ(wrong_type.size(), 1u);
  EXPECT_EQ(wrong_type[0].offset, 24u);
}
TEST(CheckErrorsConditions, RunOnAboveMyKillerIsInvalid) {
  Condition bad = condition(k_get_seconds_passed);
  bad.run_on = run_on_max() + 1;
  const auto invalid = of_code(findings_for({bad}), fo4::CheckCode::invalid_condition);
  ASSERT_EQ(invalid.size(), 1u);
  EXPECT_EQ(invalid[0].severity, fo4::CheckSeverity::error);
  EXPECT_EQ(invalid[0].offset, 20u);
  EXPECT_EQ(invalid[0].message,
            "CTDA Run On " + std::to_string(run_on_max() + 1) +
                " is not a known Run On value (" +
                std::to_string(fo4::schema::condition_run_ons().front().value) + "-" +
                std::to_string(run_on_max()) + ")");
  Condition last = condition(k_get_seconds_passed);
  last.run_on = run_on_max();
  EXPECT_TRUE(of_code(findings_for({last}), fo4::CheckCode::invalid_condition).empty());
}
TEST(CheckErrorsConditions, UnknownFunctionIndexIsInvalid) {
  const auto invalid = of_code(findings_for({condition(65535)}), fo4::CheckCode::invalid_condition);
  ASSERT_EQ(invalid.size(), 1u);
  EXPECT_EQ(invalid[0].offset, 8u);
  EXPECT_EQ(invalid[0].severity, fo4::CheckSeverity::error);
  const auto event = findings_for({condition(k_get_event_data)});
  EXPECT_TRUE(of_code(event, fo4::CheckCode::invalid_condition).empty());
}
TEST(CheckErrorsConditions, ConditionScanReportsWithoutDecodingTheRecord) {
  auto plugin = make_condition_plugin({condition(65535)});
  const auto* record = fo4::find_record(plugin, fo4::RawFormId{0x000803});
  ASSERT_NE(record, nullptr);
  ASSERT_FALSE(record->subrecords.materialized());
  const std::vector<const fo4::Plugin*> load_order{&plugin};
  const auto findings = fo4::check_load_order(load_order);
  EXPECT_EQ(of_code(findings, fo4::CheckCode::invalid_condition).size(), 1u);
  EXPECT_FALSE(record->subrecords.materialized());
  // Requires: a wrong-type link still leaves the record undecoded after the slot lookup in check_links.
  auto linked = make_condition_plugin({condition(k_get_in_faction, 0x000801)});
  const auto* linked_record = fo4::find_record(linked, fo4::RawFormId{0x000803});
  ASSERT_NE(linked_record, nullptr);
  const std::vector<const fo4::Plugin*> linked_order{&linked};
  const auto linked_findings = fo4::check_load_order(linked_order);
  EXPECT_EQ(of_code(linked_findings, fo4::CheckCode::wrong_target_type).size(), 1u);
  EXPECT_FALSE(linked_record->subrecords.materialized());
}
TEST(CheckErrorsConditions, InvalidConditionCodeNameIsStable) {
  EXPECT_EQ(fo4::check_code_name(fo4::CheckCode::invalid_condition), "invalid_condition");
}
}  // namespace sec_test_check_errors_conditions
namespace sec_test_plugin_diff {
namespace {
struct MiscSpec {
  std::uint32_t form_id;
  std::string_view editor_id;
  std::uint32_t flags{0};
};
fo4::Plugin make_plugin(std::initializer_list<MiscSpec> records) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(records.size()));
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  for (const auto& spec : records) {
    const auto record = fo4::test::begin_record(out, "MISC", spec.flags, spec.form_id);
    fo4::test::write_subrecord(out, "EDID", spec.editor_id);
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Mod.esp");
}
}  // namespace
TEST(PluginDiff, ReportsAddedRemovedAndChangedRecords) {
  const auto before = make_plugin({{0x800, std::string_view{"Same\0", 5}},
                                   {0x801, std::string_view{"Old\0", 4}},
                                   {0x802, std::string_view{"Gone\0", 5}}});
  const auto after = make_plugin({{0x800, std::string_view{"Same\0", 5}},
                                  {0x801, std::string_view{"New\0", 4}},
                                  {0x803, std::string_view{"Added\0", 6}}});
  const auto diff = fo4::diff_plugins(before, after);
  ASSERT_EQ(diff.size(), 3u);
  EXPECT_EQ(diff[0].key, fo4::FormKey::parse("000801:Mod.esp"));
  EXPECT_EQ(diff[0].change, fo4::RecordChange::changed);
  EXPECT_FALSE(diff[0].header_changed);
  ASSERT_EQ(diff[0].changed_subrecords.size(), 1u);
  EXPECT_EQ(diff[0].changed_subrecords[0].to_string(), "EDID");
  EXPECT_EQ(diff[1].key, fo4::FormKey::parse("000803:Mod.esp"));
  EXPECT_EQ(diff[1].change, fo4::RecordChange::added);
  EXPECT_EQ(diff[2].key, fo4::FormKey::parse("000802:Mod.esp"));
  EXPECT_EQ(diff[2].change, fo4::RecordChange::removed);
}
TEST(PluginDiff, FlagChangeIsAHeaderChange) {
  const auto before = make_plugin({{0x800, std::string_view{"Same\0", 5}}});
  const auto after = make_plugin({{0x800, std::string_view{"Same\0", 5}, fo4::RecordFlags::deleted}});
  const auto diff = fo4::diff_plugins(before, after);
  ASSERT_EQ(diff.size(), 1u);
  EXPECT_TRUE(diff[0].header_changed);
  EXPECT_TRUE(diff[0].changed_subrecords.empty());
}
TEST(PluginDiff, IdenticalPluginsHaveNoDiff) {
  auto plugin = make_plugin({{0x800, std::string_view{"Same\0", 5}}});
  EXPECT_TRUE(fo4::diff_plugins(plugin, plugin).empty());
}
namespace {
fo4::Plugin make_ordered(std::initializer_list<std::pair<std::string_view, std::string_view>> subrecords) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "MISC", 0);
  const auto record = fo4::test::begin_record(out, "MISC", 0, 0x800);
  for (const auto& [signature, data] : subrecords) fo4::test::write_subrecord(out, signature, data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Mod.esp");
}
}  // namespace
TEST(PluginDiff, ReportsSubrecordsReorderedAcrossSignatures) {
  const auto before = make_ordered({{"EDID", std::string_view{"A\0", 2}}, {"MODL", std::string_view{"m\0", 2}},
                                    {"OBND", std::string_view{"012345678901", 12}}});
  const auto after = make_ordered({{"EDID", std::string_view{"A\0", 2}}, {"OBND", std::string_view{"012345678901", 12}},
                                   {"MODL", std::string_view{"m\0", 2}}});
  const auto diff = fo4::diff_plugins(before, after);
  std::vector<std::string> changed;
  for (const auto& item : diff) {
    if (item.signature.to_string() != "MISC") continue;
    for (const auto signature : item.changed_subrecords) changed.push_back(signature.to_string());
  }
  EXPECT_EQ(changed, (std::vector<std::string>{"MODL", "OBND"}));
}
TEST(PluginDiff, SingleChangeKeepsPreciseSignature) {
  const auto before = make_ordered({{"EDID", std::string_view{"A\0", 2}}, {"MODL", std::string_view{"m\0", 2}},
                                    {"OBND", std::string_view{"012345678901", 12}}});
  const auto after = make_ordered({{"EDID", std::string_view{"B\0", 2}}, {"MODL", std::string_view{"m\0", 2}},
                                   {"OBND", std::string_view{"012345678901", 12}}});
  const auto diff = fo4::diff_plugins(before, after);
  ASSERT_EQ(diff.size(), 1u);
  ASSERT_EQ(diff[0].changed_subrecords.size(), 1u);
  EXPECT_EQ(diff[0].changed_subrecords[0].to_string(), "EDID");
}
TEST(PluginDiff, ReferenceMovedBetweenCellsIsChanged) {
  const auto cell_plugin = [](std::uint32_t parent) {
    fo4::test::ByteWriter out;
    const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1.0f);
    hedr.u32(3);
    hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, tes4);
    const auto top = fo4::test::begin_group(out, "CELL", 0);
    for (const std::uint32_t id : {0x800u, 0x802u}) {
      const auto cell = fo4::test::begin_record(out, "CELL", 0, id);
      fo4::test::end_record(out, cell);
      if (id != parent) continue;
      const auto children = fo4::test::begin_group(out, "CELL", 6);
      out.patch_u32(children + 8, id);
      const auto refr = fo4::test::begin_record(out, "REFR", 0, 0x801);
      fo4::test::write_subrecord(out, "EDID", std::string_view{"Same\0", 5});
      fo4::test::end_record(out, refr);
      fo4::test::end_group(out, children);
    }
    fo4::test::end_group(out, top);
    return fo4::read_plugin(out.bytes, "Mod.esp");
  };
  const auto diff = fo4::diff_plugins(cell_plugin(0x800), cell_plugin(0x802));
  ASSERT_EQ(diff.size(), 1u);
  EXPECT_EQ(diff[0].key, fo4::FormKey::parse("000801:Mod.esp"));
  EXPECT_EQ(diff[0].change, fo4::RecordChange::changed);
  EXPECT_TRUE(diff[0].placement_changed);
}
TEST(PluginDiff, DuplicateFormKeyInOnePluginKeepsTheFirstRecord) {
  const auto before = make_plugin({{0x800, std::string_view{"Same\0", 5}},
                                   {0x800, std::string_view{"Same\0", 5}}});
  const auto after = make_plugin({{0x800, std::string_view{"Same\0", 5}},
                                  {0x800, std::string_view{"Later\0", 6}}});
  EXPECT_TRUE(fo4::diff_plugins(before, after).empty());
  EXPECT_TRUE(fo4::diff_plugins(after, before).empty());
}
}  // namespace sec_test_plugin_diff
