#include "core_test_common.hpp"
#include "fo4/plugin/placed_decode.hpp"
#include "fo4/plugin/plugin_delta.hpp"
#include "fo4/plugin_core/visit.hpp"

namespace delta_nested_deletions {
namespace {
constexpr std::uint32_t k_own = 0x01000000;

struct Cell {
  std::uint32_t id;
  std::vector<std::uint32_t> references;
  std::uint32_t flags{0};
};
struct Block {
  std::uint32_t label;
  std::vector<Cell> cells;
};

std::size_t open_group(fo4::test::ByteWriter& out, std::string_view label, std::int32_t type, std::uint32_t value) {
  const auto group = fo4::test::begin_group(out, label, type);
  if (type != 0)
    out.patch_u32(group + 8, value);
  return group;
}
void add_record(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t form_id,
                std::uint32_t flags = 0) {
  const auto record = fo4::test::begin_record(out, signature, flags, form_id);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Thing\0", 6});
  fo4::test::end_record(out, record);
}
void add_cell(fo4::test::ByteWriter& out, const Cell& cell, std::int32_t reference_group) {
  add_record(out, "CELL", cell.id, cell.flags);
  if (cell.references.empty())
    return;
  const auto children = open_group(out, "CELL", 6, cell.id);
  const auto references = open_group(out, "CELL", reference_group, cell.id);
  for (const auto reference : cell.references)
    add_record(out, "REFR", reference);
  fo4::test::end_group(out, references);
  fo4::test::end_group(out, children);
}
void add_world(fo4::test::ByteWriter& out, const std::vector<Cell>& persistent, const std::vector<Block>& blocks) {
  const auto top = open_group(out, "WRLD", 0, 0);
  add_record(out, "WRLD", 0x800);
  const auto world = open_group(out, "WRLD", 1, 0x800);
  for (const auto& cell : persistent)
    add_cell(out, cell, 8);
  for (const auto& block : blocks) {
    const auto outer = open_group(out, "CELL", 4, block.label);
    const auto inner = open_group(out, "CELL", 5, block.label);
    for (const auto& cell : block.cells)
      add_cell(out, cell, 9);
    fo4::test::end_group(out, inner);
    fo4::test::end_group(out, outer);
  }
  fo4::test::end_group(out, world);
  fo4::test::end_group(out, top);
}
template <class Body> fo4::Plugin build(bool with_master, Body&& body) {
  fo4::test::ByteWriter out;
  if (with_master) {
    fo4::test::core_common::write_tes4(out, {"Base.esm"});
  } else {
    fo4::test::core_common::write_tes4(out);
  }
  body(out);
  return fo4::read_plugin(out.bytes, "Mod.esp");
}
fo4::Plugin world(bool with_master, const std::vector<Cell>& persistent, const std::vector<Block>& blocks) {
  return build(with_master, [&](fo4::test::ByteWriter& out) { add_world(out, persistent, blocks); });
}
fo4::Plugin exterior(const std::vector<std::uint32_t>& references) {
  return world(false, {}, {{0, {{0x801, references}}}});
}
fo4::Plugin without_records() {
  return build(true, [](fo4::test::ByteWriter&) {});
}
fo4::Plugin reread_patch(const fo4::PluginDeltaResult& result) {
  return fo4::read_plugin(fo4::write_plugin(result.plugin), "Mod.esp");
}
std::vector<std::uint32_t> group_types(const fo4::Plugin& plugin) {
  std::vector<std::uint32_t> types;
  fo4::visit_groups(
      plugin, [&](const fo4::Group& group) { types.push_back(static_cast<std::uint32_t>(group.header.group_type)); });
  return types;
}
void expect_record(const fo4::Plugin& plugin, std::string_view key, bool deleted) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  ASSERT_NE(record, nullptr) << key;
  EXPECT_EQ(record->header.flags.is_deleted(), deleted) << key;
  EXPECT_EQ(record->subrecords.empty(), deleted) << key;
}
void expect_one_deleted_reference(const fo4::PluginDeltaResult& result) {
  EXPECT_EQ(result.deleted_added, 1u);
  EXPECT_EQ(result.skipped_nested_deleted, 0u);
  EXPECT_EQ(result.kept, 3u);
  const auto reread = reread_patch(result);
  const auto* cell = fo4::find_record(reread, fo4::FormKey::parse("000801:Mod.esp"));
  const auto* reference = fo4::find_record(reread, fo4::FormKey::parse("000803:Mod.esp"));
  const auto* parent = fo4::find_record(reread, fo4::FormKey::parse("000800:Mod.esp"));
  ASSERT_NE(parent, nullptr);
  ASSERT_NE(cell, nullptr);
  ASSERT_NE(reference, nullptr);
  EXPECT_FALSE(parent->header.flags.is_deleted());
  EXPECT_FALSE(cell->header.flags.is_deleted());
  EXPECT_TRUE(reference->header.flags.is_deleted());
  fo4::visit_groups(reread, [&](const fo4::Group& group) {
    if (group.header.group_type == 1) {
      EXPECT_EQ(group.header.label_as_u32(), 0x800u);
    }
    if (group.header.group_type == 6 || group.header.group_type == 9) {
      EXPECT_EQ(group.header.label_as_u32(), 0x801u);
    }
  });
  EXPECT_EQ(group_types(reread), (std::vector<std::uint32_t>{0, 1, 4, 5, 6, 9}));
}
}  // namespace

TEST(PluginDeltaNested, RemovedReferenceIsDeletedUnderItsCellAndWorld) {
  const auto result = fo4::create_plugin_delta(exterior({0x802, 0x803}), exterior({0x802}));
  EXPECT_EQ(result.removed_identical, 1u);
  expect_one_deleted_reference(result);
}

TEST(PluginDeltaNested, LastRemovedReferenceRebuildsTheCellChildGroups) {
  const auto result = fo4::create_plugin_delta(exterior({0x803}), exterior({}));
  EXPECT_EQ(result.removed_identical, 0u);
  expect_one_deleted_reference(result);
}

TEST(PluginDeltaNested, MissingMasterOverridesAreNotDeleted) {
  const auto older = build(true, [](fo4::test::ByteWriter& out) {
    add_world(out, {}, {{0, {{0x801, {0x802}}}}});
    const auto top = open_group(out, "WEAP", 0, 0);
    add_record(out, "WEAP", 0x803);
    fo4::test::end_group(out, top);
  });
  const auto result = fo4::create_plugin_delta(older, without_records());
  EXPECT_EQ(result.deleted_added, 0u);
  EXPECT_EQ(result.skipped_nested_deleted, 4u);
  EXPECT_EQ(result.kept, 0u);
  EXPECT_TRUE(result.plugin.groups.empty());
}

TEST(PluginDeltaNested, MasterParentsOfARemovedOwnReferenceAreCopiedNotDeleted) {
  const auto older = world(true, {}, {{0, {{0x801, {k_own | 0x802}}}}});
  const auto result = fo4::create_plugin_delta(older, without_records());
  EXPECT_EQ(result.deleted_added, 1u);
  EXPECT_EQ(result.skipped_nested_deleted, 2u);
  EXPECT_EQ(result.kept, 3u);
  const auto reread = reread_patch(result);
  expect_record(reread, "000800:Base.esm", false);
  expect_record(reread, "000801:Base.esm", false);
  const auto* reference = fo4::find_record(reread, fo4::FormKey::parse("000802:Mod.esp"));
  ASSERT_NE(reference, nullptr);
  EXPECT_TRUE(reference->header.flags.is_deleted());
  EXPECT_EQ(fo4::record_placements(reread).at(fo4::FormKey::parse("000802:Mod.esp")).parent,
            fo4::FormKey::parse("000801:Base.esm"));
}

TEST(PluginDeltaNested, MasterParentWithStringIdsIsNotCopiedFromALocalizedPlugin) {
  auto older = world(true, {}, {{0, {{0x801, {k_own | 0x802}}}}});
  older.header.tes4_flags = fo4::RecordFlags(older.header.tes4_flags.value() | fo4::RecordFlags::localized);
  const auto result = fo4::create_plugin_delta(older, without_records());
  EXPECT_EQ(result.deleted_added, 0u);
  EXPECT_EQ(result.skipped_nested_deleted, 3u);
  EXPECT_TRUE(result.plugin.groups.empty());
}

TEST(PluginDeltaNested, DeletedMasterParentIsNotCopiedIntoThePatch) {
  const auto older = world(true, {}, {{0, {{0x801, {k_own | 0x802}, fo4::RecordFlags::deleted}}}});
  const auto result = fo4::create_plugin_delta(older, without_records());
  EXPECT_EQ(result.deleted_added, 0u);
  EXPECT_EQ(result.skipped_nested_deleted, 2u);
  EXPECT_TRUE(result.plugin.groups.empty());
}

TEST(PluginDeltaNested, InteriorCellOfAMasterSurvivesARemovedOwnReference) {
  const auto older = build(true, [](fo4::test::ByteWriter& out) {
    const auto top = open_group(out, "CELL", 0, 0);
    const auto block = open_group(out, "CELL", 2, 9);
    const auto subblock = open_group(out, "CELL", 3, 4);
    add_cell(out, {0x801, {k_own | 0x802, 0x803}}, 9);
    fo4::test::end_group(out, subblock);
    fo4::test::end_group(out, block);
    fo4::test::end_group(out, top);
  });
  const auto result = fo4::create_plugin_delta(older, without_records());
  EXPECT_EQ(result.deleted_added, 1u);
  EXPECT_EQ(result.skipped_nested_deleted, 2u);
  EXPECT_EQ(result.kept, 2u);
  const auto reread = reread_patch(result);
  expect_record(reread, "000801:Base.esm", false);
  const auto* reference = fo4::find_record(reread, fo4::FormKey::parse("000802:Mod.esp"));
  ASSERT_NE(reference, nullptr);
  EXPECT_TRUE(reference->header.flags.is_deleted());
  EXPECT_EQ(fo4::find_record(reread, fo4::FormKey::parse("000803:Base.esm")), nullptr);
  EXPECT_EQ(group_types(reread), (std::vector<std::uint32_t>{0, 2, 3, 6, 9}));
}

TEST(PluginDeltaNested, MasterQuestAndTopicSurviveARemovedOwnResponse) {
  const auto older = build(true, [](fo4::test::ByteWriter& out) {
    const auto top = open_group(out, "QUST", 0, 0);
    add_record(out, "QUST", 0x800);
    const auto quest = open_group(out, "QUST", 10, 0x800);
    add_record(out, "DIAL", 0x801);
    const auto topic = open_group(out, "DIAL", 7, 0x801);
    add_record(out, "INFO", k_own | 0x802);
    add_record(out, "INFO", 0x803);
    fo4::test::end_group(out, topic);
    fo4::test::end_group(out, quest);
    fo4::test::end_group(out, top);
  });
  const auto result = fo4::create_plugin_delta(older, without_records());
  EXPECT_EQ(result.deleted_added, 1u);
  EXPECT_EQ(result.skipped_nested_deleted, 3u);
  EXPECT_EQ(result.kept, 3u);
  const auto reread = reread_patch(result);
  expect_record(reread, "000800:Base.esm", false);
  expect_record(reread, "000801:Base.esm", false);
  const auto* info = fo4::find_record(reread, fo4::FormKey::parse("000802:Mod.esp"));
  ASSERT_NE(info, nullptr);
  EXPECT_TRUE(info->header.flags.is_deleted());
  EXPECT_EQ(fo4::find_record(reread, fo4::FormKey::parse("000803:Base.esm")), nullptr);
  EXPECT_EQ(group_types(reread), (std::vector<std::uint32_t>{0, 10, 7}));
}

TEST(PluginDeltaNested, ReferenceMovedOutOfARemovedCellStaysInThePatch) {
  const auto older = world(false, {}, {{0, {{0x801, {0x803}}, {0x802, {}}}}});
  const auto newer = world(false, {}, {{0, {{0x802, {0x803}}}}});
  const auto result = fo4::create_plugin_delta(older, newer);
  EXPECT_EQ(result.removed_identical, 0u);
  EXPECT_EQ(result.deleted_added, 1u);
  const auto reread = reread_patch(result);
  expect_record(reread, "000801:Mod.esp", true);
  ASSERT_NE(fo4::find_record(reread, fo4::FormKey::parse("000803:Mod.esp")), nullptr);
  EXPECT_EQ(fo4::record_placements(reread).at(fo4::FormKey::parse("000803:Mod.esp")).parent,
            fo4::FormKey::parse("000802:Mod.esp"));
}

TEST(PluginDeltaNested, RenumberedPersistentCellStaysAheadOfTheDeletedOne) {
  const auto older = world(false, {{0x801, {0x803, 0x804}}}, {});
  const auto newer = world(false, {{0x810, {0x803}}}, {});
  const auto result = fo4::create_plugin_delta(older, newer);
  EXPECT_EQ(result.deleted_added, 2u);
  const auto reread = reread_patch(result);
  const fo4::Group* children = nullptr;
  fo4::visit_groups(reread, [&](const fo4::Group& group) {
    if (group.header.group_type == 1)
      children = &group;
  });
  ASSERT_NE(children, nullptr);
  ASSERT_EQ(children->children.size(), 4u);
  const auto* live = std::get_if<fo4::Record>(&children->children[0]);
  const auto* removed = std::get_if<fo4::Record>(&children->children[2]);
  ASSERT_NE(live, nullptr);
  ASSERT_NE(removed, nullptr);
  EXPECT_EQ(live->header.form_id.value(), 0x810u);
  EXPECT_FALSE(live->header.flags.is_deleted());
  EXPECT_EQ(removed->header.form_id.value(), 0x801u);
  EXPECT_TRUE(removed->header.flags.is_deleted());
}

TEST(PluginDeltaNested, RecreatedBlockGroupsKeepLabelOrder) {
  const auto older = world(false, {}, {{1, {{0x801, {0x811}}}}, {2, {{0x802, {0x812}}}}, {3, {{0x803, {0x813}}}}});
  const auto newer = world(false, {}, {{1, {{0x801, {0x811}}, {0x805, {}}}}, {3, {{0x803, {0x813}}, {0x804, {}}}}});
  const auto result = fo4::create_plugin_delta(older, newer);
  EXPECT_EQ(result.deleted_added, 2u);
  const auto reread = reread_patch(result);
  std::vector<std::uint32_t> blocks;
  fo4::visit_groups(reread, [&](const fo4::Group& group) {
    if (group.header.group_type == 4)
      blocks.push_back(group.header.label_as_u32());
  });
  EXPECT_EQ(blocks, (std::vector<std::uint32_t>{1, 2, 3}));
}

TEST(PluginDeltaNested, RecreatedTemporaryGroupStaysAheadOfVisibleDistant) {
  const auto cell = [](bool temporary, std::uint32_t distant_flags) {
    return build(false, [&](fo4::test::ByteWriter& out) {
      const auto top = open_group(out, "CELL", 0, 0);
      const auto block = open_group(out, "CELL", 2, 9);
      const auto subblock = open_group(out, "CELL", 3, 4);
      add_record(out, "CELL", 0x801);
      const auto children = open_group(out, "CELL", 6, 0x801);
      if (temporary) {
        const auto references = open_group(out, "CELL", 9, 0x801);
        add_record(out, "REFR", 0x802);
        fo4::test::end_group(out, references);
      }
      const auto distant = open_group(out, "CELL", 10, 0x801);
      add_record(out, "REFR", 0x803, distant_flags);
      fo4::test::end_group(out, distant);
      fo4::test::end_group(out, children);
      fo4::test::end_group(out, subblock);
      fo4::test::end_group(out, block);
      fo4::test::end_group(out, top);
    });
  };
  const auto result = fo4::create_plugin_delta(cell(true, 0), cell(false, 0x8000));
  EXPECT_EQ(result.deleted_added, 1u);
  EXPECT_EQ(group_types(reread_patch(result)), (std::vector<std::uint32_t>{0, 2, 3, 6, 9, 10}));
}

TEST(PluginDeltaNested, RemovedVisibleDistantReferenceIsDeletedUnderItsCell) {
  const auto cell = [](bool distant, std::uint32_t label) {
    return build(false, [&](fo4::test::ByteWriter& out) {
      const auto top = open_group(out, "CELL", 0, 0);
      const auto block = open_group(out, "CELL", 2, 9);
      const auto subblock = open_group(out, "CELL", 3, 4);
      add_record(out, "CELL", 0x801);
      if (distant) {
        const auto children = open_group(out, "CELL", 6, 0x801);
        const auto references = open_group(out, "CELL", 10, label);
        add_record(out, "REFR", 0x803);
        fo4::test::end_group(out, references);
        fo4::test::end_group(out, children);
      }
      fo4::test::end_group(out, subblock);
      fo4::test::end_group(out, block);
      fo4::test::end_group(out, top);
    });
  };
  for (const std::uint32_t older_label : {0x801u, 0x7FFu}) {
    SCOPED_TRACE(older_label);
    const auto result = fo4::create_plugin_delta(cell(true, older_label), cell(false, 0));
    EXPECT_EQ(result.deleted_added, 1u);
    EXPECT_EQ(result.skipped_nested_deleted, 0u);
    EXPECT_EQ(result.kept, 2u);
    const auto reread = reread_patch(result);
    expect_record(reread, "000803:Mod.esp", true);
    EXPECT_EQ(group_types(reread), (std::vector<std::uint32_t>{0, 2, 3, 6, 10}));
    fo4::visit_groups(reread, [](const fo4::Group& group) {
      if (group.header.group_type == 6 || group.header.group_type == 10) {
        EXPECT_EQ(group.header.label_as_u32(), 0x801u);
      }
    });
  }
}

TEST(PluginDeltaNested, QuestChildrenWithoutTheirQuestAreNotRecreated) {
  const auto older = build(false, [](fo4::test::ByteWriter& out) {
    const auto top = open_group(out, "QUST", 0, 0);
    add_record(out, "QUST", 0x800);
    const auto quest = open_group(out, "QUST", 10, 0x7FF);
    add_record(out, "DIAL", 0x801);
    fo4::test::end_group(out, quest);
    fo4::test::end_group(out, top);
  });
  const auto result = fo4::create_plugin_delta(older, build(false, [](fo4::test::ByteWriter&) {}));
  EXPECT_EQ(result.deleted_added, 1u);
  EXPECT_EQ(result.skipped_nested_deleted, 1u);
  EXPECT_EQ(group_types(reread_patch(result)), (std::vector<std::uint32_t>{0}));
}

TEST(PluginDeltaNested, DeletedStubsAreRefusedAcrossDifferentMasterLists) {
  const auto older = exterior({0x802});
  const auto newer = without_records();
  EXPECT_THROW(fo4::create_plugin_delta(older, newer, fo4::PluginDeltaOptions{true, false}), std::invalid_argument);
  EXPECT_NO_THROW(fo4::create_plugin_delta(older, newer, fo4::PluginDeltaOptions{false, false}));
}
}  // namespace delta_nested_deletions
