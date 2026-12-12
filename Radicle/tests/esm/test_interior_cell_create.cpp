#include "fo4/environment/environment.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/core/signature.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

std::vector<std::byte> empty_plugin(std::uint32_t next_form_id) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0, 131);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(next_form_id);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  return out.bytes;
}

const fo4::Group* top_cell_group(const fo4::Plugin& plugin) {
  for (const auto& group : plugin.groups) {
    if (group.header.group_type == 0 && group.header.top_label() == fo4::Signature::from_string("CELL")) {
      return &group;
    }
  }
  return nullptr;
}

const fo4::Group* nested_group(const fo4::Group& parent, fo4::GroupType type, std::uint32_t label) {
  for (const auto& child : parent.children) {
    const auto* group = std::get_if<fo4::Group>(&child);
    if (group == nullptr) continue;
    if (group->header.group_type == static_cast<std::int32_t>(type) &&
        group->header.label_as_u32() == label) {
      return group;
    }
  }
  return nullptr;
}

std::vector<std::uint32_t> group_labels(const fo4::Group& parent) {
  std::vector<std::uint32_t> labels;
  for (const auto& child : parent.children) {
    if (const auto* group = std::get_if<fo4::Group>(&child)) labels.push_back(group->header.label_as_u32());
  }
  return labels;
}

std::vector<fo4::FormKey> cell_keys(const fo4::Group& subblock) {
  std::vector<fo4::FormKey> keys;
  for (const auto& child : subblock.children) {
    if (const auto* record = std::get_if<fo4::Record>(&child)) keys.push_back(record->form_key);
  }
  return keys;
}

fo4::Record* mutable_record(std::vector<fo4::GroupChild>& children, const fo4::FormKey& key) {
  for (auto& child : children) {
    if (auto* group = std::get_if<fo4::Group>(&child)) {
      if (auto* found = mutable_record(group->children, key)) return found;
      continue;
    }
    auto& record = std::get<fo4::Record>(child);
    if (record.form_key == key) return &record;
  }
  return nullptr;
}

fo4::Record* mutable_record(fo4::Plugin& plugin, const fo4::FormKey& key) {
  for (auto& group : plugin.groups) {
    if (auto* found = mutable_record(group.children, key)) return found;
  }
  return nullptr;
}

std::vector<std::byte> link_payload(std::uint32_t keyword, std::uint32_t reference) {
  std::vector<std::byte> bytes(8);
  std::memcpy(bytes.data(), &keyword, 4);
  std::memcpy(bytes.data() + 4, &reference, 4);
  return bytes;
}

std::uint32_t linked_reference_id(const fo4::Record& record) {
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != fo4::sig_xlkr || subrecord.data.size() != 8) continue;
    std::uint32_t value = 0;
    std::memcpy(&value, subrecord.data.data() + 4, 4);
    return value;
  }
  return 0;
}

std::string cell_editor_id(const fo4::Record& record) {
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != fo4::sig_edid) continue;
    std::string text(reinterpret_cast<const char*>(subrecord.data.data()), subrecord.data.size());
    if (!text.empty() && text.back() == '\0') text.pop_back();
    return text;
  }
  return {};
}

struct KitchenMaster {
  fo4::Plugin plugin;
  fo4::FormKey cell;
  fo4::FormKey base;
  fo4::FormKey anchor;
  fo4::FormKey linked;
};

KitchenMaster kitchen_master() {
  KitchenMaster master{fo4::read_plugin(empty_plugin(0x800), "Base.esm"), {}, {}, {}, {}};
  master.cell = fo4::forms::create_interior_cell(master.plugin, "Kitchen");
  master.base = fo4::create_local_record(master.plugin, fo4::sig_misc);
  master.anchor = fo4::forms::create_placed_reference(
      master.plugin, {.cell = master.cell, .base = master.base, .persistent = true});
  master.linked = fo4::forms::create_placed_reference(
      master.plugin, {.cell = master.cell, .base = master.base, .persistent = false});
  auto* linked = mutable_record(master.plugin, master.linked);
  linked->subrecords.push_back(fo4::Subrecord{fo4::sig_xlkr, link_payload(0, master.anchor.local().value()), false});
  master.plugin = fo4::read_plugin(fo4::write_plugin(master.plugin), "Base.esm");
  return master;
}

}  // namespace

TEST(InteriorCellCreate, EmptyPluginCreatesCellBlockAndSubblockWithMatchingLabels) {
  auto plugin = fo4::read_plugin(empty_plugin(0x900), "Cells.esp");
  const auto cell = fo4::forms::create_interior_cell(plugin, "Kitchen");
  EXPECT_EQ(cell, fo4::FormKey::parse("000900:Cells.esp"));

  ASSERT_EQ(plugin.groups.size(), 1u);
  const auto* top = top_cell_group(plugin);
  ASSERT_NE(top, nullptr);
  ASSERT_EQ(top->children.size(), 1u);
  const auto* block = nested_group(*top, fo4::GroupType::interior_cell_block, 4u);
  ASSERT_NE(block, nullptr);
  const auto* subblock = nested_group(*block, fo4::GroupType::interior_cell_subblock, 0u);
  ASSERT_NE(subblock, nullptr);
  ASSERT_EQ(subblock->children.size(), 1u);

  const auto* record = std::get_if<fo4::Record>(&subblock->children[0]);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(record->form_key, cell);
  EXPECT_EQ(record->header.signature.to_string(), "CELL");
}

TEST(InteriorCellCreate, BlocksAreInsertedInAscendingLabelOrder) {
  auto plugin = fo4::read_plugin(empty_plugin(0x905), "Cells.esp");
  static_cast<void>(fo4::forms::create_interior_cell(plugin, "First"));
  fo4::set_hedr_next_form_id(plugin, 0x901);
  const auto second = fo4::forms::create_interior_cell(plugin, "Second");
  EXPECT_EQ(second, fo4::FormKey::parse("000901:Cells.esp"));

  const auto* top = top_cell_group(plugin);
  ASSERT_NE(top, nullptr);
  EXPECT_EQ(group_labels(*top), (std::vector<std::uint32_t>{5u, 9u}));
}

TEST(InteriorCellCreate, CellInsertedBetweenExistingCellsKeepsFormIdOrder) {
  auto plugin = fo4::read_plugin(empty_plugin(0x900), "Cells.esp");
  const auto first = fo4::forms::create_interior_cell(plugin, "First");
  fo4::set_hedr_next_form_id(plugin, 0x9C8);
  const auto last = fo4::forms::create_interior_cell(plugin, "Last");
  fo4::set_hedr_next_form_id(plugin, 0x964);
  const auto middle = fo4::forms::create_interior_cell(plugin, "Middle");
  EXPECT_EQ(middle, fo4::FormKey::parse("000964:Cells.esp"));

  const auto* top = top_cell_group(plugin);
  ASSERT_NE(top, nullptr);
  const auto* block = nested_group(*top, fo4::GroupType::interior_cell_block, 4u);
  ASSERT_NE(block, nullptr);
  const auto* subblock = nested_group(*block, fo4::GroupType::interior_cell_subblock, 0u);
  ASSERT_NE(subblock, nullptr);
  EXPECT_EQ(cell_keys(*subblock), (std::vector<fo4::FormKey>{first, middle, last}));
}

TEST(InteriorCellCreate, RefusesEmptyAndDuplicateEditorIdsWithoutMutation) {
  auto plugin = fo4::read_plugin(empty_plugin(0x900), "Cells.esp");
  static_cast<void>(fo4::forms::create_interior_cell(plugin, "Kitchen"));
  const auto before = fo4::write_plugin(plugin);

  EXPECT_THROW(static_cast<void>(fo4::forms::create_interior_cell(plugin, "")), fo4::forms::CellError);
  EXPECT_THROW(static_cast<void>(fo4::forms::create_interior_cell(plugin, "kitchen")),
               fo4::forms::CellError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}

TEST(InteriorCellCreate, RoundTripKeepsEditorIdAndInteriorFlag) {
  auto plugin = fo4::read_plugin(empty_plugin(0x900), "Cells.esp");
  const auto cell = fo4::forms::create_interior_cell(plugin, "Round");

  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cells.esp");
  const auto* top = top_cell_group(reread);
  ASSERT_NE(top, nullptr);
  const auto* block = nested_group(*top, fo4::GroupType::interior_cell_block, 4u);
  ASSERT_NE(block, nullptr);
  const auto* subblock = nested_group(*block, fo4::GroupType::interior_cell_subblock, 0u);
  ASSERT_NE(subblock, nullptr);
  ASSERT_EQ(subblock->children.size(), 1u);
  const auto* record = std::get_if<fo4::Record>(&subblock->children[0]);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(record->form_key, cell);
  ASSERT_EQ(record->subrecords.size(), 2u);
  EXPECT_EQ(record->subrecords[0].signature, fo4::Signature::from_string("EDID"));
  EXPECT_EQ(record->subrecords[0].data.size(), std::string_view{"Round"}.size() + 1u);
  EXPECT_EQ(record->subrecords[1].signature, fo4::Signature::from_string("DATA"));
  ASSERT_EQ(record->subrecords[1].data.size(), 2u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(record->subrecords[1].data[0]), 1u);
}

TEST(InteriorCellCreate, NewLocalCellSortsAfterMasterOverrideWithSameLabels) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0, 131);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x83D);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  fo4::test::write_subrecord(out, "DATA", std::string_view{"\0\0\0\0\0\0\0\0", 8});
  fo4::test::end_record(out, tes4);

  const auto top_group = fo4::test::begin_group(out, "CELL", 0);
  const auto block_group = fo4::test::begin_group(out, std::string_view{"\x09\0\0\0", 4}, 2);
  const auto subblock_group = fo4::test::begin_group(out, std::string_view{"\0\0\0\0", 4}, 3);
  const auto override_record = fo4::test::begin_record(out, "CELL", 0, 0x0001F3A5, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Override\0", 9});
  fo4::test::write_subrecord(out, "DATA", std::string_view{"\x01\0", 2});
  fo4::test::end_record(out, override_record);
  fo4::test::end_group(out, subblock_group);
  fo4::test::end_group(out, block_group);
  fo4::test::end_group(out, top_group);

  auto plugin = fo4::read_plugin(out.bytes, "Cells.esp");
  const auto cell = fo4::forms::create_interior_cell(plugin, "Kitchen");
  EXPECT_EQ(cell, fo4::FormKey::parse("00083D:Cells.esp"));

  const auto* top = top_cell_group(plugin);
  ASSERT_NE(top, nullptr);
  const auto* block = nested_group(*top, fo4::GroupType::interior_cell_block, 9u);
  ASSERT_NE(block, nullptr);
  const auto* subblock = nested_group(*block, fo4::GroupType::interior_cell_subblock, 0u);
  ASSERT_NE(subblock, nullptr);
  EXPECT_EQ(cell_keys(*subblock),
            (std::vector<fo4::FormKey>{fo4::FormKey::parse("01F3A5:Fallout4.esm"), cell}));
}

TEST(InteriorCellCreate, CellInsertedBeforeLaterCellKeepsEarlierChildrenGroupAfterItsCell) {
  auto plugin = fo4::read_plugin(empty_plugin(0x900), "Cells.esp");
  const auto first = fo4::forms::create_interior_cell(plugin, "First");
  const auto base = fo4::create_local_record(plugin, fo4::Signature::from_string("MISC"));
  static_cast<void>(fo4::forms::create_placed_reference(plugin, {.cell = first, .base = base}));
  fo4::set_hedr_next_form_id(plugin, 0x9C8);
  const auto last = fo4::forms::create_interior_cell(plugin, "Last");
  fo4::set_hedr_next_form_id(plugin, 0x964);
  const auto middle = fo4::forms::create_interior_cell(plugin, "Middle");

  const auto* top = top_cell_group(plugin);
  ASSERT_NE(top, nullptr);
  const auto* block = nested_group(*top, fo4::GroupType::interior_cell_block, 4u);
  ASSERT_NE(block, nullptr);
  const auto* subblock = nested_group(*block, fo4::GroupType::interior_cell_subblock, 0u);
  ASSERT_NE(subblock, nullptr);
  ASSERT_EQ(subblock->children.size(), 4u);

  const auto* first_record = std::get_if<fo4::Record>(&subblock->children[0]);
  ASSERT_NE(first_record, nullptr);
  EXPECT_EQ(first_record->form_key, first);
  const auto* children = std::get_if<fo4::Group>(&subblock->children[1]);
  ASSERT_NE(children, nullptr);
  EXPECT_EQ(children->header.group_type, static_cast<std::int32_t>(fo4::GroupType::cell_children));
  EXPECT_EQ(children->header.label_as_u32(), 0x900u);
  EXPECT_EQ(cell_keys(*subblock), (std::vector<fo4::FormKey>{first, middle, last}));
}

TEST(InteriorCellCreate, RefusesEmbeddedNulInEditorIdWithoutMutation) {
  auto plugin = fo4::read_plugin(empty_plugin(0x900), "Cells.esp");
  const auto before = fo4::write_plugin(plugin);

  EXPECT_THROW(static_cast<void>(fo4::forms::create_interior_cell(plugin, std::string_view{"Ki\0tchen", 8})),
               fo4::forms::CellError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}

TEST(InteriorCellDuplicate, CopiesCellAndChildrenUnderNewKeysWithInternalLinksFollowingTheCopies) {
  const auto master = kitchen_master();
  auto patch = fo4::read_plugin(empty_plugin(0x900), "Patch.esp");
  const auto env = fo4::env::Environment::from_plugins({master.plugin, patch});

  const auto result = fo4::forms::duplicate_interior_cell(patch, env, master.cell, "KitchenCopy");
  EXPECT_EQ(result.cell, fo4::FormKey::parse("000900:Patch.esp"));
  EXPECT_EQ(result.references, 2u);
  EXPECT_EQ(result.navmeshes_skipped, 0u);

  const auto reread = fo4::read_plugin(fo4::write_plugin(patch), "Patch.esp");
  ASSERT_EQ(reread.header.masters.size(), 1u);
  EXPECT_EQ(reread.header.masters[0].key.filename(), "Base.esm");
  const auto* cell = fo4::find_record(reread, result.cell);
  ASSERT_NE(cell, nullptr);
  EXPECT_EQ(cell_editor_id(*cell), "KitchenCopy");
  EXPECT_EQ(fo4::find_record(reread, master.cell), nullptr);

  const auto after = fo4::env::Environment::from_plugins({master.plugin, reread});
  const auto children = after.cell_children(result.cell);
  ASSERT_EQ(children.size(), 2u);
  const fo4::Record* anchor = nullptr;
  const fo4::Record* linked = nullptr;
  for (const auto& child : children) {
    EXPECT_EQ(child.ref->record->form_key.owner().filename(), "Patch.esp");
    (child.persistent ? anchor : linked) = child.ref->record;
  }
  ASSERT_NE(anchor, nullptr);
  ASSERT_NE(linked, nullptr);
  EXPECT_EQ(linked_reference_id(*linked), anchor->header.form_id.value());
  EXPECT_EQ(after.cell_children(master.cell).size(), 2u);
}

TEST(InteriorCellDuplicate, RefusesUnknownCellsTakenNamesAndNonCellsWithoutMutation) {
  const auto master = kitchen_master();
  auto patch = fo4::read_plugin(empty_plugin(0x900), "Patch.esp");
  static_cast<void>(fo4::forms::create_interior_cell(patch, "Taken"));
  const auto env = fo4::env::Environment::from_plugins({master.plugin, patch});
  const auto before = fo4::write_plugin(patch);

  EXPECT_THROW(static_cast<void>(fo4::forms::duplicate_interior_cell(
                   patch, env, fo4::FormKey::parse("000999:Base.esm"), "Copy")),
               fo4::forms::CellError);
  EXPECT_THROW(static_cast<void>(fo4::forms::duplicate_interior_cell(patch, env, master.base, "Copy")),
               fo4::forms::CellError);
  EXPECT_THROW(static_cast<void>(fo4::forms::duplicate_interior_cell(patch, env, master.cell, "taken")),
               fo4::forms::CellError);
  EXPECT_THROW(static_cast<void>(fo4::forms::duplicate_interior_cell(patch, env, master.cell, "")),
               fo4::forms::CellError);
  EXPECT_EQ(fo4::write_plugin(patch), before);
}

TEST(InteriorCellDuplicate, RefusesExteriorAndDeletedCellsAndCountsSkippedNavmeshes) {
  auto master = kitchen_master();
  const auto world = fo4::create_record(master.plugin, fo4::sig_wrld, "Outside");
  ASSERT_EQ(world.status, fo4::RecordCreateStatus::created);
  const auto exterior = fo4::forms::create_exterior_cell(master.plugin, {.worldspace = world.key, .x = 1, .y = 2});
  const auto navmesh = fo4::forms::create_placed_reference(
      master.plugin, {.cell = master.cell, .base = master.base, .persistent = false});
  mutable_record(master.plugin, navmesh)->header.signature = fo4::sig_navm;
  const auto vault = fo4::forms::create_interior_cell(master.plugin, "Vault");
  auto* gone = mutable_record(master.plugin, vault);
  gone->header.flags = fo4::RecordFlags{gone->header.flags.value() | fo4::RecordFlags::deleted};

  auto patch = fo4::read_plugin(empty_plugin(0x900), "Patch.esp");
  const auto env = fo4::env::Environment::from_plugins({master.plugin, patch});
  const auto before = fo4::write_plugin(patch);
  EXPECT_THROW(static_cast<void>(fo4::forms::duplicate_interior_cell(patch, env, exterior, "OutsideCopy")),
               fo4::forms::CellError);
  EXPECT_THROW(static_cast<void>(fo4::forms::duplicate_interior_cell(patch, env, vault, "VaultCopy")),
               fo4::forms::CellError);
  EXPECT_EQ(fo4::write_plugin(patch), before);

  const auto copied = fo4::forms::duplicate_interior_cell(patch, env, master.cell, "KitchenCopy");
  EXPECT_EQ(copied.references, 2u);
  EXPECT_EQ(copied.navmeshes_skipped, 1u);
  const auto after = fo4::env::Environment::from_plugins({master.plugin, patch});
  for (const auto& child : after.cell_children(copied.cell)) {
    EXPECT_NE(child.ref->record->header.signature, fo4::sig_navm);
  }
  EXPECT_EQ(after.cell_children(copied.cell).size(), 2u);
}

TEST(InteriorCellDuplicate, DuplicatingAPatchCellTwiceKeepsBothCopiesAndTheOriginal) {
  auto patch = fo4::read_plugin(empty_plugin(0x900), "Patch.esp");
  const auto cell = fo4::forms::create_interior_cell(patch, "Office");
  const auto base = fo4::create_local_record(patch, fo4::sig_misc);
  static_cast<void>(fo4::forms::create_placed_reference(patch, {.cell = cell, .base = base}));
  patch = fo4::read_plugin(fo4::write_plugin(patch), "Patch.esp");

  const auto first_env = fo4::env::Environment::from_plugins({patch});
  const auto first = fo4::forms::duplicate_interior_cell(patch, first_env, cell, "Office2");
  patch = fo4::read_plugin(fo4::write_plugin(patch), "Patch.esp");
  const auto second_env = fo4::env::Environment::from_plugins({patch});
  const auto second = fo4::forms::duplicate_interior_cell(patch, second_env, cell, "Office3");
  EXPECT_NE(first.cell, second.cell);
  EXPECT_TRUE(patch.header.masters.empty());

  const auto reread = fo4::read_plugin(fo4::write_plugin(patch), "Patch.esp");
  const auto env = fo4::env::Environment::from_plugins({reread});
  EXPECT_EQ(env.interior_cells().size(), 3u);
  for (const auto& key : {cell, first.cell, second.cell}) {
    EXPECT_EQ(env.cell_children(key).size(), 1u) << key.to_string();
  }
}

TEST(WorldspaceCreate, NewWorldspaceGetsItsPersistentCellAndTakesExteriorCells) {
  auto plugin = fo4::read_plugin(empty_plugin(0x900), "Worlds.esp");
  const auto created = fo4::forms::create_worldspace(plugin, "NewLands");
  EXPECT_EQ(created.worldspace.owner(), plugin.key);
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW(static_cast<void>(fo4::forms::create_worldspace(plugin, "newlands")), fo4::forms::CellError);
  EXPECT_THROW(static_cast<void>(fo4::forms::create_worldspace(plugin, "")), fo4::forms::CellError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);

  const auto exterior = fo4::forms::create_exterior_cell(plugin, {.worldspace = created.worldspace, .x = 0, .y = 0});
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Worlds.esp");
  const auto* world = fo4::find_record(reread, created.worldspace);
  ASSERT_NE(world, nullptr);
  EXPECT_EQ(world->header.signature, fo4::sig_wrld);
  EXPECT_EQ(cell_editor_id(*world), "NewLands");
  const auto* persistent = fo4::find_record(reread, created.persistent_cell);
  ASSERT_NE(persistent, nullptr);
  EXPECT_EQ(persistent->header.signature, fo4::sig_cell);
  EXPECT_NE(fo4::find_record(reread, exterior), nullptr);
}

TEST(CellDelete, DeletesOwnCellsWithTheirChildrenAndRefusesOtherCells) {
  auto master = kitchen_master();
  const auto pantry = fo4::forms::create_interior_cell(master.plugin, "Pantry");
  const auto removed = fo4::forms::delete_plugin_cell(master.plugin, master.cell);
  EXPECT_EQ(removed.references, 2u);
  EXPECT_EQ(removed.navmeshes, 0u);
  EXPECT_EQ(fo4::find_record(master.plugin, master.cell), nullptr);
  EXPECT_EQ(fo4::find_record(master.plugin, master.anchor), nullptr);
  EXPECT_EQ(fo4::find_record(master.plugin, master.linked), nullptr);
  EXPECT_NE(fo4::find_record(master.plugin, pantry), nullptr);

  const auto worlds = fo4::forms::create_worldspace(master.plugin, "Outside");
  const auto exterior = fo4::forms::create_exterior_cell(master.plugin, {.worldspace = worlds.worldspace, .x = 3, .y = -2});
  const auto before = fo4::write_plugin(master.plugin);
  EXPECT_THROW(static_cast<void>(fo4::forms::delete_plugin_cell(master.plugin, worlds.persistent_cell)),
               fo4::forms::CellError);
  EXPECT_THROW(static_cast<void>(fo4::forms::delete_plugin_cell(master.plugin, worlds.worldspace)),
               fo4::forms::CellError);
  EXPECT_THROW(static_cast<void>(fo4::forms::delete_plugin_cell(master.plugin, fo4::FormKey::parse("000999:Other.esp"))),
               fo4::forms::CellError);
  EXPECT_THROW(static_cast<void>(fo4::forms::delete_plugin_cell(master.plugin, master.cell)), fo4::forms::CellError);
  EXPECT_EQ(fo4::write_plugin(master.plugin), before);

  static_cast<void>(fo4::forms::delete_plugin_cell(master.plugin, exterior));
  EXPECT_EQ(fo4::find_record(master.plugin, exterior), nullptr);
  const auto reread = fo4::read_plugin(fo4::write_plugin(master.plugin), "Base.esm");
  EXPECT_NE(fo4::find_record(reread, worlds.persistent_cell), nullptr);
  EXPECT_NE(fo4::find_record(reread, pantry), nullptr);
}

TEST(CellDelete, RefusesWhenAnotherCellInThePluginLinksIntoIt) {
  auto master = kitchen_master();
  const auto pantry = fo4::forms::create_interior_cell(master.plugin, "Pantry");
  const auto pointer = fo4::forms::create_placed_reference(
      master.plugin, {.cell = pantry, .base = master.base, .persistent = false});
  auto* record = mutable_record(master.plugin, pointer);
  record->subrecords.push_back(fo4::Subrecord{fo4::sig_xlkr, link_payload(0, master.anchor.local().value()), false});
  master.plugin = fo4::read_plugin(fo4::write_plugin(master.plugin), "Base.esm");

  const auto before = fo4::write_plugin(master.plugin);
  EXPECT_THROW(static_cast<void>(fo4::forms::delete_plugin_cell(master.plugin, master.cell)), fo4::forms::CellError);
  EXPECT_EQ(fo4::write_plugin(master.plugin), before);
  const auto removed = fo4::forms::delete_plugin_cell(master.plugin, pantry);
  EXPECT_EQ(removed.references, 1u);
  static_cast<void>(fo4::forms::delete_plugin_cell(master.plugin, master.cell));
  EXPECT_EQ(fo4::find_record(master.plugin, master.anchor), nullptr);
}
