#include "esm_test_helpers.hpp"
#include "env_node_fixture.hpp"
#include "esm_exterior_authoring_fixture.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_relocate_doors.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include <cmath>
#include <limits>
#include <variant>

namespace sec_test_copy_cell_children {
using fo4::test::esm::Bytes;
namespace {
enum class Shape { interior, exterior, persistent };
struct Leaf {
  std::int32_t type;
  std::string_view signature;
  std::uint32_t form_id;
};
std::string label_of(std::uint32_t value) {
  std::string out;
  for (std::size_t shift = 0; shift < 32; shift += 8) { out.push_back(static_cast<char>((value >> shift) & 0xFFu)); }
  return out;
}
fo4::FormKey base_key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Base.esm"), fo4::LocalFormId{local}};
}
void write_header(fo4::test::ByteWriter& out, std::uint32_t flags, std::initializer_list<std::string_view> masters) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto master : masters) {
    std::string name{master};
    name.push_back('\0');
    fo4::test::write_subrecord(out, "MAST", name);
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
}
void put_record(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t flags, std::uint32_t form_id, std::string_view edid) {
  const auto record = fo4::test::begin_record(out, signature, flags, form_id);
  std::string data{edid};
  data.push_back('\0');
  fo4::test::write_subrecord(out, "EDID", data);
  fo4::test::end_record(out, record);
}
void put_cell_children(fo4::test::ByteWriter& out, std::uint32_t cell_id, std::initializer_list<Leaf> leaves) {
  const auto children = fo4::test::begin_group(out, label_of(cell_id), 6);
  for (const auto& leaf : leaves) {
    const auto group = fo4::test::begin_group(out, label_of(cell_id), leaf.type);
    put_record(out, leaf.signature, 0, leaf.form_id, "Leaf");
    fo4::test::end_group(out, group);
  }
  fo4::test::end_group(out, children);
}
Bytes nested_source(Shape shape, std::uint32_t cell_id, std::uint32_t cell_flags, std::initializer_list<Leaf> leaves) {
  fo4::test::ByteWriter out;
  write_header(out, 0, {"Base.esm", "Other.esm"});
  if (shape == Shape::interior) {
    const auto top = fo4::test::begin_group(out, "CELL", 0);
    const auto block = fo4::test::begin_group(out, label_of(3), 2);
    const auto sub = fo4::test::begin_group(out, label_of(5), 3);
    put_record(out, "CELL", cell_flags, cell_id, "Cell");
    put_cell_children(out, cell_id, leaves);
    fo4::test::end_group(out, sub);
    fo4::test::end_group(out, block);
    fo4::test::end_group(out, top);
    return out.bytes;
  }
  const auto top = fo4::test::begin_group(out, "WRLD", 0);
  put_record(out, "WRLD", 0, 0xA00, "World");
  const auto world_children = fo4::test::begin_group(out, label_of(0xA00), 1);
  if (shape == Shape::exterior) {
    const auto block = fo4::test::begin_group(out, label_of(0x00010002), 4);
    const auto sub = fo4::test::begin_group(out, label_of(0x00010002), 5);
    put_record(out, "CELL", cell_flags, cell_id, "Cell");
    put_cell_children(out, cell_id, leaves);
    fo4::test::end_group(out, sub);
    fo4::test::end_group(out, block);
  } else {
    put_record(out, "CELL", cell_flags, cell_id, "Cell");
    put_cell_children(out, cell_id, leaves);
  }
  fo4::test::end_group(out, world_children);
  fo4::test::end_group(out, top);
  return out.bytes;
}
Bytes empty_target(std::uint32_t flags = 0) {
  fo4::test::ByteWriter out;
  write_header(out, flags, {});
  return out.bytes;
}
Bytes target_with_cell_in_other_block() {
  fo4::test::ByteWriter out;
  write_header(out, 0, {"Base.esm"});
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto block = fo4::test::begin_group(out, label_of(7), 2);
  const auto sub = fo4::test::begin_group(out, label_of(9), 3);
  put_record(out, "CELL", 0, 0x900, "Cell");
  fo4::test::end_group(out, sub);
  fo4::test::end_group(out, block);
  fo4::test::end_group(out, top);
  return out.bytes;
}
Bytes source_without_parent_cell() {
  fo4::test::ByteWriter out;
  write_header(out, 0, {"Base.esm"});
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto block = fo4::test::begin_group(out, label_of(3), 2);
  const auto sub = fo4::test::begin_group(out, label_of(5), 3);
  put_cell_children(out, 0x900, {{9, "REFR", 0x800}});
  fo4::test::end_group(out, sub);
  fo4::test::end_group(out, block);
  fo4::test::end_group(out, top);
  return out.bytes;
}
Bytes source_with_mismatched_labels() {
  fo4::test::ByteWriter out;
  write_header(out, 0, {"Base.esm"});
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto block = fo4::test::begin_group(out, label_of(3), 2);
  const auto sub = fo4::test::begin_group(out, label_of(5), 3);
  put_record(out, "CELL", 0, 0x900, "Cell");
  const auto children = fo4::test::begin_group(out, label_of(0x900), 6);
  const auto temporary = fo4::test::begin_group(out, label_of(0x901), 9);
  put_record(out, "REFR", 0, 0x800, "Leaf");
  fo4::test::end_group(out, temporary);
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, sub);
  fo4::test::end_group(out, block);
  fo4::test::end_group(out, top);
  return out.bytes;
}
fo4::Plugin reread_plugin(const fo4::Plugin& plugin) { return fo4::read_plugin(fo4::write_plugin(plugin), "Target.esp"); }
bool collect_path(const fo4::Group& group, const fo4::FormKey& key, std::vector<const fo4::Group*>& path) {
  path.push_back(&group);
  for (const auto& child : group.children) {
    if (const auto* sub = std::get_if<fo4::Group>(&child)) {
      if (collect_path(*sub, key, path)) return true;
    } else if (std::get<fo4::Record>(child).form_key == key) { return true; }
  }
  path.pop_back();
  return false;
}
std::vector<const fo4::Group*> containment_path(const fo4::Plugin& plugin, const fo4::FormKey& key) {
  std::vector<const fo4::Group*> path;
  for (const auto& group : plugin.groups) { if (collect_path(group, key, path)) break; }
  return path;
}
std::vector<std::int32_t> group_types(const std::vector<const fo4::Group*>& path) {
  std::vector<std::int32_t> types;
  for (const auto* group : path) types.push_back(group->header.group_type);
  return types;
}
std::size_t count_records(const fo4::Plugin& plugin, const fo4::FormKey& key) {
  const auto records = fo4::collect_records(plugin);
  return static_cast<std::size_t>(std::count_if( records.begin(), records.end(), [&](const fo4::Record* record) { return record->form_key == key; }));
}
std::vector<std::int32_t> child_group_types(const fo4::Group& group) {
  std::vector<std::int32_t> types;
  for (const auto& child : group.children) { if (const auto* sub = std::get_if<fo4::Group>(&child)) types.push_back(sub->header.group_type); }
  return types;
}
std::size_t count_child_records(const fo4::Group& group, std::string_view signature) {
  std::size_t count = 0;
  for (const auto& child : group.children) {
    const auto* record = std::get_if<fo4::Record>(&child);
    if (record != nullptr && record->header.signature.to_string() == signature) ++count;
  }
  return count;
}
Bytes subrecord_data(const fo4::Record& record, std::string_view signature) {
  for (const auto& sub : record.subrecords) { if (sub.signature.to_string() == signature) return sub.data; }
  return {};
}
Bytes target_with_world_group(bool with_block) {
  fo4::test::ByteWriter out;
  write_header(out, 0, {"Base.esm"});
  const auto top = fo4::test::begin_group(out, "WRLD", 0);
  put_record(out, "WRLD", 0, 0xA00, "World");
  const auto world_children = fo4::test::begin_group(out, label_of(0xA00), 1);
  if (with_block) { fo4::test::end_group(out, fo4::test::begin_group(out, label_of(0x00010002), 4)); }
  fo4::test::end_group(out, world_children);
  fo4::test::end_group(out, top);
  return out.bytes;
}
Bytes target_with_world_outside_world_group() {
  fo4::test::ByteWriter out;
  write_header(out, 0, {"Base.esm"});
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  put_record(out, "WRLD", 0, 0xA00, "World");
  fo4::test::end_group(out, top);
  return out.bytes;
}
Bytes source_with_record_before_cell_children() {
  fo4::test::ByteWriter out;
  write_header(out, 0, {"Base.esm"});
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto block = fo4::test::begin_group(out, label_of(3), 2);
  const auto sub = fo4::test::begin_group(out, label_of(5), 3);
  put_record(out, "CELL", 0, 0x900, "Cell");
  put_record(out, "REFR", 0, 0x901, "Between");
  put_cell_children(out, 0x900, {{9, "REFR", 0x800}});
  fo4::test::end_group(out, sub);
  fo4::test::end_group(out, block);
  fo4::test::end_group(out, top);
  return out.bytes;
}
Bytes interior_source_with_image_space() {
  fo4::test::ByteWriter out;
  write_header(out, 0, {"Base.esm", "Other.esm"});
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto block = fo4::test::begin_group(out, label_of(3), 2);
  const auto sub = fo4::test::begin_group(out, label_of(5), 3);
  const auto cell = fo4::test::begin_record(out, "CELL", 0, 0x01000900);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Cell\0", 5});
  fo4::test::ByteWriter image;
  image.u32(0x01000950);
  fo4::test::write_subrecord(out, "XCIM", image.bytes);
  fo4::test::end_record(out, cell);
  put_cell_children(out, 0x01000900, {{9, "REFR", 0x800}});
  fo4::test::end_group(out, sub);
  fo4::test::end_group(out, block);
  fo4::test::end_group(out, top);
  return out.bytes;
}
}  // namespace
TEST(CopyCellChildren, InteriorTemporaryRefrInsertsWithParentChain) {
  const auto source = fo4::read_plugin( nested_source(Shape::interior, 0x900, 0, {{9, "REFR", 0x800}}), "Source.esp");
  auto target = fo4::read_plugin(empty_target(), "Target.esp");
  const auto key = base_key(0x800);
  ASSERT_EQ(fo4::copy_record_as_override(target, source, key, false), fo4::RecordCopyStatus::inserted);
  const auto reread = reread_plugin(target);
  ASSERT_EQ(reread.header.masters.size(), 1u);
  EXPECT_EQ(reread.header.masters[0].key.filename(), "Base.esm");
  const auto path = containment_path(reread, key);
  EXPECT_EQ(group_types(path), (std::vector<std::int32_t>{0, 2, 3, 6, 9}));
  ASSERT_EQ(path.size(), 5u);
  EXPECT_EQ(path[1]->header.label_as_u32(), 3u);
  EXPECT_EQ(path[2]->header.label_as_u32(), 5u);
  EXPECT_EQ(path[3]->header.label_as_u32(), 0x900u);
  EXPECT_EQ(path[4]->header.label_as_u32(), 0x900u);
  EXPECT_EQ(count_records(reread, base_key(0x900)), 1u);
}
TEST(CopyCellChildren, InteriorPersistentAndTemporaryShareOneCellChildrenGroup) {
  const auto persistent = fo4::read_plugin( nested_source(Shape::interior, 0x900, 0, {{8, "REFR", 0x800}}), "Source.esp");
  const auto temporary = fo4::read_plugin( nested_source(Shape::interior, 0x900, 0, {{9, "REFR", 0x801}}), "Source.esp");
  auto target = fo4::read_plugin(empty_target(), "Target.esp");
  ASSERT_EQ(fo4::copy_record_as_override(target, persistent, base_key(0x800), false), fo4::RecordCopyStatus::inserted);
  ASSERT_EQ(fo4::copy_record_as_override(target, temporary, base_key(0x801), false), fo4::RecordCopyStatus::inserted);
  const auto reread = reread_plugin(target);
  EXPECT_EQ(group_types(containment_path(reread, base_key(0x800))), (std::vector<std::int32_t>{0, 2, 3, 6, 8}));
  EXPECT_EQ(group_types(containment_path(reread, base_key(0x801))), (std::vector<std::int32_t>{0, 2, 3, 6, 9}));
  EXPECT_EQ(count_records(reread, base_key(0x900)), 1u);
  const auto path = containment_path(reread, base_key(0x801));
  ASSERT_EQ(path.size(), 5u);
  EXPECT_EQ(path[3]->children.size(), 2u);
}
TEST(CopyCellChildren, ExistingCellAndTemporaryGroupAreReused) {
  const auto first = fo4::read_plugin( nested_source(Shape::interior, 0x900, 0, {{9, "REFR", 0x800}}), "Source.esp");
  const auto second = fo4::read_plugin( nested_source(Shape::interior, 0x900, 0, {{9, "REFR", 0x801}}), "Source.esp");
  auto target = fo4::read_plugin(empty_target(), "Target.esp");
  ASSERT_EQ(fo4::copy_record_as_override(target, first, base_key(0x800), false), fo4::RecordCopyStatus::inserted);
  ASSERT_EQ(fo4::copy_record_as_override(target, second, base_key(0x801), false), fo4::RecordCopyStatus::inserted);
  const auto reread = reread_plugin(target);
  EXPECT_EQ(count_records(reread, base_key(0x900)), 1u);
  const auto path = containment_path(reread, base_key(0x801));
  ASSERT_EQ(path.size(), 5u);
  EXPECT_EQ(path[3]->children.size(), 1u);
  EXPECT_EQ(path[4]->children.size(), 2u);
}
TEST(CopyCellChildren, ExteriorChainRecreatesWorldAndBlockGroups) {
  const auto source = fo4::read_plugin( nested_source(Shape::exterior, 0x900, 0, {{9, "REFR", 0x800}}), "Source.esp");
  auto target = fo4::read_plugin(empty_target(), "Target.esp");
  const auto key = base_key(0x800);
  ASSERT_EQ(fo4::copy_record_as_override(target, source, key, false), fo4::RecordCopyStatus::inserted);
  const auto reread = reread_plugin(target);
  const auto path = containment_path(reread, key);
  EXPECT_EQ(group_types(path), (std::vector<std::int32_t>{0, 1, 4, 5, 6, 9}));
  ASSERT_EQ(path.size(), 6u);
  EXPECT_EQ(path[1]->header.label_as_u32(), 0xA00u);
  EXPECT_EQ(path[2]->header.label_as_u32(), 0x00010002u);
  EXPECT_EQ(path[3]->header.label_as_u32(), 0x00010002u);
  EXPECT_EQ(path[4]->header.label_as_u32(), 0x900u);
  ASSERT_EQ(reread.groups.size(), 1u);
  const auto& world = reread.groups.front();
  ASSERT_EQ(world.children.size(), 2u);
  EXPECT_NE(std::get_if<fo4::Record>(&world.children[0]), nullptr);
  const auto* world_children = std::get_if<fo4::Group>(&world.children[1]);
  ASSERT_NE(world_children, nullptr);
  EXPECT_EQ(world_children->header.group_type, 1);
}
TEST(CopyCellChildren, WorldspacePersistentCellSitsDirectlyInWorldChildren) {
  const auto source = fo4::read_plugin( nested_source(Shape::persistent, 0x900, 0, {{8, "REFR", 0x800}}), "Source.esp");
  auto target = fo4::read_plugin(empty_target(), "Target.esp");
  const auto key = base_key(0x800);
  ASSERT_EQ(fo4::copy_record_as_override(target, source, key, false), fo4::RecordCopyStatus::inserted);
  const auto reread = reread_plugin(target);
  const auto path = containment_path(reread, key);
  EXPECT_EQ(group_types(path), (std::vector<std::int32_t>{0, 1, 6, 8}));
  ASSERT_EQ(path.size(), 4u);
  ASSERT_EQ(path[1]->children.size(), 2u);
  EXPECT_NE(std::get_if<fo4::Record>(&path[1]->children[0]), nullptr);
  EXPECT_EQ(count_records(reread, base_key(0x900)), 1u);
}
TEST(CopyCellChildren, OnlyAcceptedKindsInsertAtTheirGroupTypes) {
  struct Case {
    Leaf leaf;
    fo4::RecordCopyStatus status;
  };
  const Case cases[] = {
      {{9, "NAVM", 0x800}, fo4::RecordCopyStatus::inserted}, {{8, "PGRE", 0x800}, fo4::RecordCopyStatus::inserted},
      {{8, "ACHR", 0x800}, fo4::RecordCopyStatus::inserted}, {{8, "NAVM", 0x800}, fo4::RecordCopyStatus::source_containment_unsupported},
      {{7, "REFR", 0x800}, fo4::RecordCopyStatus::source_containment_unsupported}, {{7, "INFO", 0x800}, fo4::RecordCopyStatus::source_containment_unsupported},
  };
  for (const auto& test_case : cases) {
    const auto source = fo4::read_plugin( nested_source(Shape::interior, 0x900, 0, {test_case.leaf}), "Source.esp");
    auto target = fo4::read_plugin(empty_target(), "Target.esp");
    const auto before = fo4::write_plugin(target);
    EXPECT_EQ(fo4::copy_record_as_override(target, source, base_key(0x800), false), test_case.status) << test_case.leaf.signature;
    if (test_case.status != fo4::RecordCopyStatus::inserted) { EXPECT_EQ(fo4::write_plugin(target), before) << test_case.leaf.signature; }
  }
}
TEST(CopyCellChildren, FailClosedWithoutParentCellOrMatchingLabels) {
  const auto valid = fo4::read_plugin( nested_source(Shape::interior, 0x900, 0, {{9, "REFR", 0x800}}), "Source.esp");
  auto good = fo4::read_plugin(empty_target(), "Target.esp");
  ASSERT_EQ(fo4::copy_record_as_override(good, valid, base_key(0x800), false), fo4::RecordCopyStatus::inserted);
  for (const auto& bytes : {source_without_parent_cell(), source_with_mismatched_labels()}) {
    const auto source = fo4::read_plugin(bytes, "Source.esp");
    auto target = fo4::read_plugin(empty_target(), "Target.esp");
    const auto before = fo4::write_plugin(target);
    EXPECT_EQ(fo4::copy_record_as_override(target, source, base_key(0x800), false), fo4::RecordCopyStatus::source_containment_unsupported);
    EXPECT_EQ(fo4::write_plugin(target), before);
    EXPECT_TRUE(target.groups.empty());
    EXPECT_TRUE(target.header.masters.empty());
  }
}
TEST(CopyCellChildren, FailClosedWhenParentCellLivesInAnotherBlock) {
  const auto valid = fo4::read_plugin( nested_source(Shape::interior, 0x900, 0, {{9, "REFR", 0x800}}), "Source.esp");
  auto fresh = fo4::read_plugin(empty_target(), "Target.esp");
  ASSERT_EQ(fo4::copy_record_as_override(fresh, valid, base_key(0x800), false), fo4::RecordCopyStatus::inserted);
  auto target = fo4::read_plugin(target_with_cell_in_other_block(), "Target.esp");
  const auto before = fo4::write_plugin(target);
  EXPECT_EQ(fo4::copy_record_as_override(target, valid, base_key(0x800), false), fo4::RecordCopyStatus::source_containment_unsupported);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(CopyCellChildren, PartialFormCellFlagIsKeptFromSource) {
  const auto source = fo4::read_plugin( nested_source(Shape::interior, 0x900, fo4::RecordFlags::partial_form, {{9, "REFR", 0x800}}), "Source.esp");
  auto target = fo4::read_plugin(empty_target(), "Target.esp");
  ASSERT_EQ(fo4::copy_record_as_override(target, source, base_key(0x800), false), fo4::RecordCopyStatus::inserted);
  const auto reread = reread_plugin(target);
  const auto* cell = fo4::find_record(reread, base_key(0x900));
  ASSERT_NE(cell, nullptr);
  EXPECT_TRUE(cell->header.flags.test(fo4::RecordFlags::partial_form));
}
TEST(CopyCellChildren, ParentCellOwnedByOtherMasterAddsThatMaster) {
  const auto source = fo4::read_plugin( nested_source(Shape::interior, 0x01000900, 0, {{9, "REFR", 0x800}}), "Source.esp");
  auto target = fo4::read_plugin(empty_target(fo4::RecordFlags::master), "Patch.esm");
  const auto other_cell = fo4::FormKey{fo4::PluginKey::from_filename("Other.esm"), fo4::LocalFormId{0x900}};
  ASSERT_EQ(fo4::copy_record_as_override(target, source, base_key(0x800), false), fo4::RecordCopyStatus::inserted);
  const auto reread = fo4::read_plugin(fo4::write_plugin(target), "Patch.esm");
  ASSERT_EQ(reread.header.masters.size(), 2u);
  const auto has_other = std::any_of( reread.header.masters.begin(), reread.header.masters.end(),
      [](const auto& master) { return master.key.filename() == "Other.esm"; });
  EXPECT_TRUE(has_other);
  EXPECT_NE(fo4::find_record(reread, other_cell), nullptr);
  ASSERT_EQ(reread.header.overrides.size(), 1u);
  EXPECT_EQ(reread.header.overrides[0], fo4::encode_plugin_form_id(base_key(0x800), fo4::plugin_form_id_context(reread)));
}
TEST(CopyCellChildren, RepeatCopyIsAlreadyExistsThenOverwritesInPlace) {
  const auto source = fo4::read_plugin( nested_source(Shape::interior, 0x900, 0, {{9, "REFR", 0x800}}), "Source.esp");
  auto target = fo4::read_plugin(empty_target(), "Target.esp");
  const auto key = base_key(0x800);
  ASSERT_EQ(fo4::copy_record_as_override(target, source, key, false), fo4::RecordCopyStatus::inserted);
  EXPECT_EQ(fo4::copy_record_as_override(target, source, key, false), fo4::RecordCopyStatus::already_exists);
  EXPECT_EQ(fo4::copy_record_as_override(target, source, key, true), fo4::RecordCopyStatus::replaced);
  const auto reread = reread_plugin(target);
  EXPECT_EQ(reread.groups.size(), 1u);
  EXPECT_EQ(group_types(containment_path(reread, key)), (std::vector<std::int32_t>{0, 2, 3, 6, 9}));
  EXPECT_EQ(count_records(reread, key), 1u);
}
TEST(CopyCellChildren, PersistentCellPrecedesBlockGroupsInWorldChildren) {
  const auto source = fo4::read_plugin( nested_source(Shape::persistent, 0x900, 0, {{8, "REFR", 0x800}}), "Source.esp");
  auto target = fo4::read_plugin(target_with_world_group(true), "Target.esp");
  ASSERT_EQ(fo4::copy_record_as_override(target, source, base_key(0x800), false), fo4::RecordCopyStatus::inserted);
  const auto reread = reread_plugin(target);
  ASSERT_EQ(reread.groups.size(), 1u);
  const auto* world_children = std::get_if<fo4::Group>(&reread.groups.front().children[1]);
  ASSERT_NE(world_children, nullptr);
  ASSERT_EQ(world_children->children.size(), 3u);
  const auto* cell = std::get_if<fo4::Record>(&world_children->children[0]);
  ASSERT_NE(cell, nullptr);
  EXPECT_EQ(cell->header.signature.to_string(), "CELL");
  EXPECT_EQ(child_group_types(*world_children), (std::vector<std::int32_t>{6, 4}));
}
TEST(CopyCellChildren, CellChildGroupsStayInAscendingTypeOrder) {
  const auto temporary = fo4::read_plugin( nested_source(Shape::interior, 0x900, 0, {{9, "REFR", 0x800}}), "Source.esp");
  const auto persistent = fo4::read_plugin( nested_source(Shape::interior, 0x900, 0, {{8, "REFR", 0x801}}), "Source.esp");
  auto target = fo4::read_plugin(empty_target(), "Target.esp");
  ASSERT_EQ(fo4::copy_record_as_override(target, temporary, base_key(0x800), false), fo4::RecordCopyStatus::inserted);
  ASSERT_EQ(fo4::copy_record_as_override(target, persistent, base_key(0x801), false), fo4::RecordCopyStatus::inserted);
  const auto reread = reread_plugin(target);
  const auto path = containment_path(reread, base_key(0x801));
  ASSERT_EQ(path.size(), 5u);
  EXPECT_EQ(child_group_types(*path[3]), (std::vector<std::int32_t>{8, 9}));
}
TEST(CopyCellChildren, RefusalAfterMasterAddedLeavesHeaderAndBytesUnchanged) {
  const auto source = fo4::read_plugin( nested_source(Shape::persistent, 0x01000900, 0, {{8, "REFR", 0x800}}), "Source.esp");
  auto target = fo4::read_plugin(target_with_world_outside_world_group(), "Target.esp");
  const auto before = fo4::write_plugin(target);
  const auto masters_before = target.header.masters.size();
  EXPECT_EQ(fo4::copy_record_as_override(target, source, base_key(0x800), false), fo4::RecordCopyStatus::source_containment_unsupported);
  EXPECT_EQ(target.header.masters.size(), masters_before);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(CopyCellChildren, RefusalWhenWorldExistsOutsideWorldGroup) {
  const auto source = fo4::read_plugin( nested_source(Shape::persistent, 0x900, 0, {{8, "REFR", 0x800}}), "Source.esp");
  auto target = fo4::read_plugin(target_with_world_outside_world_group(), "Target.esp");
  const auto before = fo4::write_plugin(target);
  EXPECT_EQ(fo4::copy_record_as_override(target, source, base_key(0x800), false), fo4::RecordCopyStatus::source_containment_unsupported);
  EXPECT_EQ(fo4::write_plugin(target), before);
  EXPECT_EQ(target.groups.size(), 1u);
}
TEST(CopyCellChildren, RefusalWhenChildGroupIsNotAdjacentToCell) {
  const auto source = fo4::read_plugin(source_with_record_before_cell_children(), "Source.esp");
  auto target = fo4::read_plugin(empty_target(), "Target.esp");
  const auto before = fo4::write_plugin(target);
  EXPECT_EQ(fo4::copy_record_as_override(target, source, base_key(0x800), false), fo4::RecordCopyStatus::source_containment_unsupported);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(CopyCellChildren, PersistentCopyReusesExistingWorldAndWorldChildren) {
  const auto source = fo4::read_plugin( nested_source(Shape::persistent, 0x900, 0, {{8, "REFR", 0x800}}), "Source.esp");
  auto target = fo4::read_plugin(target_with_world_group(false), "Target.esp");
  ASSERT_EQ(fo4::copy_record_as_override(target, source, base_key(0x800), false), fo4::RecordCopyStatus::inserted);
  const auto reread = reread_plugin(target);
  ASSERT_EQ(reread.groups.size(), 1u);
  const auto& world = reread.groups.front();
  EXPECT_EQ(count_child_records(world, "WRLD"), 1u);
  EXPECT_EQ(child_group_types(world), (std::vector<std::int32_t>{1}));
  const auto path = containment_path(reread, base_key(0x800));
  EXPECT_EQ(group_types(path), (std::vector<std::int32_t>{0, 1, 6, 8}));
  ASSERT_EQ(path.size(), 4u);
  EXPECT_EQ(path[1]->children.size(), 2u);
  EXPECT_EQ(count_records(reread, base_key(0x900)), 1u);
}
TEST(CopyCellChildren, ParentCellKeepsEdidAndRemapsFormIdSubrecord) {
  const auto source = fo4::read_plugin(interior_source_with_image_space(), "Source.esp");
  fo4::test::ByteWriter header;
  write_header(header, 0, {"Other.esm", "Base.esm"});
  auto target = fo4::read_plugin(header.bytes, "Target.esp");
  const auto other_cell = fo4::FormKey{fo4::PluginKey::from_filename("Other.esm"), fo4::LocalFormId{0x900}};
  ASSERT_EQ(fo4::copy_record_as_override(target, source, base_key(0x800), false), fo4::RecordCopyStatus::inserted);
  const auto reread = reread_plugin(target);
  const auto* cell = fo4::find_record(reread, other_cell);
  const auto* source_cell = fo4::find_record(source, other_cell);
  ASSERT_NE(cell, nullptr);
  ASSERT_NE(source_cell, nullptr);
  EXPECT_EQ(subrecord_data(*cell, "EDID"), subrecord_data(*source_cell, "EDID"));
  fo4::test::ByteWriter expected;
  expected.u32(0x00000950);
  EXPECT_EQ(subrecord_data(*cell, "XCIM"), expected.bytes);
}
TEST(CopyCellChildren, InteriorCellsInsertInFormIdOrderAroundExistingOrder) {
  const auto high = fo4::read_plugin( nested_source(Shape::interior, 0x905, 0, {{9, "REFR", 0x800}}), "Source.esp");
  const auto low = fo4::read_plugin( nested_source(Shape::interior, 0x901, 0, {{9, "REFR", 0x801}}), "Source.esp");
  const auto middle = fo4::read_plugin( nested_source(Shape::interior, 0x903, 0, {{9, "REFR", 0x802}}), "Source.esp");
  auto target = fo4::read_plugin(empty_target(), "Target.esp");
  ASSERT_EQ(fo4::copy_record_as_override(target, high, base_key(0x800), false), fo4::RecordCopyStatus::inserted);
  ASSERT_EQ(fo4::copy_record_as_override(target, low, base_key(0x801), false), fo4::RecordCopyStatus::inserted);
  ASSERT_EQ(fo4::copy_record_as_override(target, middle, base_key(0x802), false), fo4::RecordCopyStatus::inserted);
  const auto reread = reread_plugin(target);
  const auto path = containment_path(reread, base_key(0x801));
  ASSERT_EQ(path.size(), 5u);
  std::vector<std::uint32_t> cells;
  for (const auto& child : path[2]->children) {
    if (const auto* record = std::get_if<fo4::Record>(&child)) { cells.push_back(record->form_key.local().value()); }
  }
  EXPECT_EQ(cells, (std::vector<std::uint32_t>{0x901, 0x903, 0x905}));
}
}  // namespace sec_test_copy_cell_children

namespace sec_test_exterior_cell_creation_relocation {
namespace {
using namespace fo4::test::exterior_cell;
// A relocation must not leave the record in the old groups; the game reads that as a cell in the wrong place.
TEST(ExteriorCellRelocation, MovesTheCellHierarchyToTheRequestedBlockAndSubBlock) {
  auto plugin = fo4::read_plugin(plugin_with_placed_exterior_cell(1, 2, false), "Cells.esp");
  const auto result = fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), -33, 32);
  EXPECT_EQ(result.status, fo4::forms::CellRelocateStatus::relocated);
  const auto* moved = fo4::forms::find_exterior_cell(plugin, placed_world_key(), -33, 32);
  ASSERT_NE(moved, nullptr);
  EXPECT_EQ(moved->form_key, placed_cell_key());
  EXPECT_EQ(fo4::forms::find_exterior_cell(plugin, placed_world_key(), 1, 2), nullptr);
  const auto* xclc = unique_subrecord(*moved, "XCLC");
  ASSERT_NE(xclc, nullptr);
  ASSERT_EQ(xclc->data.size(), 12u);
  EXPECT_EQ(read_i32(xclc->data, 0), -33);
  EXPECT_EQ(read_i32(xclc->data, 4), 32);
  const auto* world_children = world_children_group(plugin);
  ASSERT_NE(world_children, nullptr);
  EXPECT_EQ(count_groups(*world_children, fo4::GroupType::exterior_cell_block), 1u);
  const auto* block = child_group(world_children->children, fo4::GroupType::exterior_cell_block, 0xFFFE0001u);
  ASSERT_NE(block, nullptr);
  EXPECT_EQ(count_groups(*block, fo4::GroupType::exterior_cell_subblock), 1u);
  EXPECT_NE(child_group(block->children, fo4::GroupType::exterior_cell_subblock, 0xFFFB0004u), nullptr);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cells.esp");
  const auto* round_trip = fo4::forms::find_exterior_cell(reread, placed_world_key(), -33, 32);
  ASSERT_NE(round_trip, nullptr);
  EXPECT_EQ(round_trip->form_key, placed_cell_key());
}
// The move must carry the CELL children group, or every reference, LAND and NAVM under it is orphaned.
TEST(ExteriorCellRelocation, CarriesTheCellChildrenGroupBehindTheCell) {
  auto plugin = fo4::read_plugin(plugin_with_placed_exterior_cell(1, 2, true), "Cells.esp");
  const auto result = fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), -33, 32);
  ASSERT_EQ(result.status, fo4::forms::CellRelocateStatus::relocated);
  const auto* world_children = world_children_group(plugin);
  ASSERT_NE(world_children, nullptr);
  const auto* block = child_group(world_children->children, fo4::GroupType::exterior_cell_block, 0xFFFE0001u);
  ASSERT_NE(block, nullptr);
  const auto* subblock = child_group(block->children, fo4::GroupType::exterior_cell_subblock, 0xFFFB0004u);
  ASSERT_NE(subblock, nullptr);
  ASSERT_EQ(subblock->children.size(), 2u);
  const auto* record = std::get_if<fo4::Record>(&subblock->children[0]);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(record->form_key, placed_cell_key());
  const auto* children = std::get_if<fo4::Group>(&subblock->children[1]);
  ASSERT_NE(children, nullptr);
  EXPECT_EQ(children->header.group_type, static_cast<std::int32_t>(fo4::GroupType::cell_children));
  EXPECT_EQ(children->header.label_as_u32(), k_placed_cell_form_id);
  EXPECT_NE(fo4::find_record(plugin, fo4::FormKey::parse("000820:Cells.esp")), nullptr);
}
// A same-block move must reuse the block group and must drop the emptied source sub-block.
TEST(ExteriorCellRelocation, ReusesTheBlockGroupAndDropsTheEmptiedSubBlock) {
  auto plugin = fo4::read_plugin(plugin_with_placed_exterior_cell(1, 2, false), "Cells.esp");
  const auto result = fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), 9, 3);
  ASSERT_EQ(result.status, fo4::forms::CellRelocateStatus::relocated);
  const auto* world_children = world_children_group(plugin);
  ASSERT_NE(world_children, nullptr);
  EXPECT_EQ(count_groups(*world_children, fo4::GroupType::exterior_cell_block), 1u);
  const auto* block = child_group(world_children->children, fo4::GroupType::exterior_cell_block, 0x00000000u);
  ASSERT_NE(block, nullptr);
  EXPECT_EQ(count_groups(*block, fo4::GroupType::exterior_cell_subblock), 1u);
  EXPECT_NE(child_group(block->children, fo4::GroupType::exterior_cell_subblock, 0x00010000u), nullptr);
  EXPECT_EQ(child_group(block->children, fo4::GroupType::exterior_cell_subblock, 0x00000000u), nullptr);
}
// Two cells must never share one coordinate, and the refusal must leave the bytes alone.
TEST(ExteriorCellRelocation, RefusesAnOccupiedDestinationWithoutTouchingBytes) {
  auto plugin = fo4::read_plugin(plugin_with_placed_exterior_cell(1, 2, false), "Cells.esp");
  static_cast<void>(fo4::forms::create_exterior_cell( plugin, cell_creation(placed_world_key(), 3, 4)));
  const auto before = fo4::write_plugin(plugin);
  const auto result = fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), 3, 4);
  EXPECT_EQ(result.status, fo4::forms::CellRelocateStatus::destination_occupied);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
// An interior cell and the persistent exterior cell must both be refused; neither has a grid position to re-file.
TEST(ExteriorCellRelocation, RefusesInteriorAndPersistentCells) {
  auto plugin = fo4::read_plugin(plugin_with_placed_exterior_cell(1, 2, false), "Cells.esp");
  const auto interior = fo4::forms::create_interior_cell(plugin, "Basement");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::relocate_exterior_cell(plugin, interior, 5, 5).status, fo4::forms::CellRelocateStatus::not_exterior);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
  auto persistent = fo4::read_plugin(plugin_with_persistent_exterior_cell(), "Cells.esp");
  const auto persistent_before = fo4::write_plugin(persistent);
  EXPECT_EQ(fo4::forms::relocate_exterior_cell(persistent, placed_cell_key(), 5, 5).status, fo4::forms::CellRelocateStatus::persistent_cell);
  EXPECT_EQ(fo4::write_plugin(persistent), persistent_before);
}
// A refusal must name the right reason; an absent key and a non-CELL key are different failures.
TEST(ExteriorCellRelocation, DistinguishesMissingKeysFromNonCellKeys) {
  auto plugin = fo4::read_plugin(plugin_with_placed_exterior_cell(1, 2, false), "Cells.esp");
  EXPECT_EQ(fo4::forms::relocate_exterior_cell( plugin, fo4::FormKey::parse("0008FF:Cells.esp"), 5, 5) .status, fo4::forms::CellRelocateStatus::cell_missing);
  EXPECT_EQ(fo4::forms::relocate_exterior_cell( plugin, fo4::FormKey::parse("002100:Cells.esp"), 5, 5) .status, fo4::forms::CellRelocateStatus::not_a_cell);
}
// A misfiled cell must not be spread to a second coordinate.
TEST(ExteriorCellRelocation, RefusesAnXclcThatDisagreesWithItsGroupLabels) {
  auto plugin = fo4::read_plugin(plugin_with_misfiled_exterior_cell(), "Cells.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), -33, 32).status, fo4::forms::CellRelocateStatus::malformed);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
// A truncated XCLC must be refused rather than rewritten into a broken override.
TEST(ExteriorCellRelocation, RefusesATruncatedXclc) {
  auto plugin = fo4::read_plugin(plugin_with_truncated_xclc(), "Cells.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), -33, 32).status, fo4::forms::CellRelocateStatus::malformed);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
// A duplicated source block label must come back as a refusal, not escape as an exception.
TEST(ExteriorCellRelocation, RefusesADuplicatedSourceBlockLabelWithoutThrowing) {
  auto plugin = fo4::read_plugin(plugin_with_duplicate_source_block(), "Cells.esp");
  const auto before = fo4::write_plugin(plugin);
  fo4::forms::CellRelocateResult result;
  EXPECT_NO_THROW(result = fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), -33, 32));
  EXPECT_EQ(result.status, fo4::forms::CellRelocateStatus::malformed);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
// A coordinate outside the CK range must be refused before it reaches a group label the header cannot represent.
TEST(ExteriorCellRelocation, RefusesCoordinatesOutsideTheCreationKitRange) {
  auto plugin = fo4::read_plugin(plugin_with_placed_exterior_cell(1, 2, false), "Cells.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), 200, 5).status, fo4::forms::CellRelocateStatus::invalid_coordinate);
  EXPECT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), 5, -111).status, fo4::forms::CellRelocateStatus::invalid_coordinate);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
// A no-op move must leave the plugin bytes alone; a dirty plugin creates a spurious override.
TEST(ExteriorCellRelocation, RelocatingToTheSameCoordinateChangesNothing) {
  auto plugin = fo4::read_plugin(plugin_with_placed_exterior_cell(1, 2, false), "Cells.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), 1, 2).status, fo4::forms::CellRelocateStatus::unchanged);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
// References must move with the cell; left at their old absolute positions they sit outside the 4096x4096 square of the new grid.
TEST(ExteriorCellRelocation, TranslatesPlacedReferencesByTheGridDeltaTimes4096) {
  auto plugin = fo4::read_plugin( plugin_with_cell_contents( 1, 2, {placed("REFR", 0x821, {1.0f, 2.0f, 3.0f, 0.5f, 0.25f, 0.125f})},
          {placed("REFR", 0x822, {10.0f, 20.0f, 30.0f, 0.0f, 0.0f, 0.0f}), placed("ACHR", 0x823, {4100.5f, 8200.25f, -5.0f, 1.0f, 2.0f, 3.0f}),
           placed("PGRE", 0x824, {4097.0f, 8193.0f, 9.0f, 0.0f, 0.0f, 0.0f}), placed("PHZD", 0x825, {5000.0f, 9000.0f, 1.0f, 0.0f, 0.0f, 0.0f})}), "Cells.esp");
  ASSERT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), -33, 32).status, fo4::forms::CellRelocateStatus::relocated);
  constexpr float dx = -34.0f * 4096.0f;
  constexpr float dy = 30.0f * 4096.0f;
  const auto first = data_of(plugin, 0x822);
  ASSERT_EQ(first.size(), 24u);
  EXPECT_EQ(float_at(first, 0), 10.0f + dx);
  EXPECT_EQ(float_at(first, 4), 20.0f + dy);
  EXPECT_EQ(float_at(first, 8), 30.0f);
  EXPECT_EQ(float_at(first, 12), 0.0f);
  const auto actor = data_of(plugin, 0x823);
  EXPECT_EQ(float_at(actor, 0), 4100.5f + dx);
  EXPECT_EQ(float_at(actor, 4), 8200.25f + dy);
  EXPECT_EQ(float_at(actor, 8), -5.0f);
  EXPECT_EQ(float_at(actor, 12), 1.0f);
  EXPECT_EQ(float_at(actor, 16), 2.0f);
  EXPECT_EQ(float_at(actor, 20), 3.0f);
  EXPECT_EQ(float_at(data_of(plugin, 0x824), 0), 4097.0f + dx);
  EXPECT_EQ(float_at(data_of(plugin, 0x825), 4), 9000.0f + dy);
  const auto persistent = data_of(plugin, 0x821);
  EXPECT_EQ(float_at(persistent, 0), 1.0f + dx);
  EXPECT_EQ(float_at(persistent, 4), 2.0f + dy);
  EXPECT_EQ(float_at(persistent, 8), 3.0f);
  EXPECT_EQ(float_at(persistent, 12), 0.5f);
  EXPECT_EQ(float_at(persistent, 16), 0.25f);
  EXPECT_EQ(float_at(persistent, 20), 0.125f);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cells.esp");
  EXPECT_EQ(data_of(reread, 0x822), first);
}
// A reference far west of the origin must be translated with exact float arithmetic, not truncated or sign-flipped.
TEST(ExteriorCellRelocation, TranslatesALargeNegativeCoordinateExactly) {
  auto plugin = fo4::read_plugin( plugin_with_cell_contents( -20, -5, {}, {placed("REFR", 0x822, {-80000.25f, -18000.5f, 12.0f, 0.0f, 0.0f, 0.0f})}),
      "Cells.esp");
  ASSERT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), 3, -5).status, fo4::forms::CellRelocateStatus::relocated);
  const auto data = data_of(plugin, 0x822);
  EXPECT_EQ(float_at(data, 0), -80000.25f + 23.0f * 4096.0f);
  EXPECT_EQ(float_at(data, 4), -18000.5f);
  EXPECT_EQ(float_at(data, 8), 12.0f);
}
// An axis that does not change must keep its exact bytes; adding 0.0 would rewrite -0.0 as +0.0.
TEST(ExteriorCellRelocation, LeavesAnUnchangedAxisBitIdentical) {
  auto plugin = fo4::read_plugin( plugin_with_cell_contents( 1, 2, {}, {placed("REFR", 0x822, {10.0f, -0.0f, -0.0f, -0.0f, 0.0f, 0.0f})}), "Cells.esp");
  const auto before = data_of(plugin, 0x822);
  ASSERT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), 5, 2).status, fo4::forms::CellRelocateStatus::relocated);
  const auto after = data_of(plugin, 0x822);
  ASSERT_EQ(after.size(), 24u);
  EXPECT_EQ(float_at(after, 0), 10.0f + 4.0f * 4096.0f);
  EXPECT_TRUE(std::equal(before.begin() + 4, before.end(), after.begin() + 4));
}
// Moving a cell away and back must restore the exact original bytes, or a relocation cannot be undone.
TEST(ExteriorCellRelocation, MovingBackRestoresTheOriginalBytes) {
  auto plugin = fo4::read_plugin( plugin_with_cell_contents( 1, 2, {placed("REFR", 0x821, {1.0f, 2.0f, 3.0f, 0.5f, 0.25f, 0.125f})},
          {placed("REFR", 0x822, {-12345.25f, 8200.5f, 30.0f, 0.0f, 0.0f, 0.0f}), rec("NAVM", k_navmesh_form_id, {{"NVNM", nvnm_for_grid(1, 2)}})}),
      "Cells.esp");
  const auto before = fo4::write_plugin(plugin);
  ASSERT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), -33, 32).status, fo4::forms::CellRelocateStatus::relocated);
  EXPECT_NE(fo4::write_plugin(plugin), before);
  ASSERT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), 1, 2).status, fo4::forms::CellRelocateStatus::relocated);
  EXPECT_EQ(after_tes4(fo4::write_plugin(plugin)), after_tes4(before));
}
TEST(ExteriorCellRelocation, TouchesOnlyTheDataOfReferencesAndNoOtherRecord) {
  auto plugin = fo4::read_plugin( plugin_with_cell_contents( 1, 2, {}, {rec("REFR", 0x822, {{"EDID", zstring("Marker")}, {"NAME", bytes_of({k_stat_form_id})},
                {"XSCL", floats({1.5f})}, {"DATA", floats({10.0f, 20.0f, 30.0f, 0.0f, 0.0f, 0.0f})}}), rec("LAND", 0x824, {{"DATA", bytes_of({0x1Fu})}})}),
      "Cells.esp");
  const auto* ref_before = fo4::find_record(plugin, cells_key(0x822));
  const auto* land_before = fo4::find_record(plugin, cells_key(0x824));
  const auto* stat_before = fo4::find_record(plugin, cells_key(k_stat_form_id));
  ASSERT_NE(ref_before, nullptr);
  ASSERT_NE(land_before, nullptr);
  ASSERT_NE(stat_before, nullptr);
  const auto ref_subrecords = ref_before->subrecords;
  const auto land_subrecords = land_before->subrecords;
  const auto stat_subrecords = stat_before->subrecords;
  ASSERT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), -33, 32).status, fo4::forms::CellRelocateStatus::relocated);
  const auto* ref = fo4::find_record(plugin, cells_key(0x822));
  const auto* land = fo4::find_record(plugin, cells_key(0x824));
  const auto* stat = fo4::find_record(plugin, cells_key(k_stat_form_id));
  ASSERT_NE(ref, nullptr);
  ASSERT_NE(land, nullptr);
  ASSERT_NE(stat, nullptr);
  ASSERT_EQ(ref->subrecords.size(), ref_subrecords.size());
  for (std::size_t i = 0; i < ref_subrecords.size(); ++i) {
    EXPECT_EQ(ref->subrecords[i].signature, ref_subrecords[i].signature);
    if (ref_subrecords[i].signature != fo4::Signature::from_string("DATA")) { EXPECT_EQ(ref->subrecords[i].data, ref_subrecords[i].data); }
  }
  ASSERT_EQ(land->subrecords.size(), land_subrecords.size());
  EXPECT_EQ(land->subrecords[0].data, land_subrecords[0].data);
  ASSERT_EQ(stat->subrecords.size(), stat_subrecords.size());
  for (std::size_t i = 0; i < stat_subrecords.size(); ++i) { EXPECT_EQ(stat->subrecords[i].data, stat_subrecords[i].data); }
}
// NVNM vertices, waypoints and grid bounds are world-absolute and its parent grid names the cell, so all four must follow the cell.
TEST(ExteriorCellRelocation, TranslatesTheNavmeshAndRewritesItsParentGrid) {
  auto plugin = fo4::read_plugin( plugin_with_cell_contents( 1, 2, {}, {rec("NAVM", k_navmesh_form_id, {{"NVNM", nvnm_for_grid(1, 2)}})}), "Cells.esp");
  ASSERT_EQ(nvnm_of(plugin), nvnm_for_grid(1, 2));
  ASSERT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), -33, 32).status, fo4::forms::CellRelocateStatus::relocated);
  EXPECT_EQ(nvnm_of(plugin), nvnm_for_grid(-33, 32));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cells.esp");
  EXPECT_EQ(nvnm_of(reread), nvnm_for_grid(-33, 32));
}
// A navmesh that cannot be translated must refuse the whole move; leaving it behind would strand it outside its cell.
TEST(ExteriorCellRelocation, RefusesAnUntranslatableNavmeshAndRollsBackEverything) {
  const auto good_ref = placed("REFR", 0x822, {10.0f, 20.0f, 30.0f, 0.0f, 0.0f, 0.0f});
  auto stale_parent = nvnm_for_grid(1, 2);
  stale_parent[12] = std::byte{9};
  auto truncated = nvnm_for_grid(1, 2);
  truncated.resize(truncated.size() - 1);
  auto trailing = nvnm_for_grid(1, 2);
  trailing.push_back(std::byte{0});
  auto old_version = nvnm_for_grid(1, 2);
  old_version[0] = std::byte{14};
  for (const auto& nvnm : {stale_parent, truncated, trailing, old_version}) {
    auto plugin = fo4::read_plugin( plugin_with_cell_contents( 1, 2, {}, {good_ref, rec("NAVM", k_navmesh_form_id, {{"NVNM", nvnm}})}), "Cells.esp");
    const auto before = fo4::write_plugin(plugin);
    EXPECT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), -33, 32).status, fo4::forms::CellRelocateStatus::malformed);
    EXPECT_EQ(fo4::write_plugin(plugin), before);
  }
}
// A reference whose DATA cannot be translated must refuse the move and must not leave earlier references shifted.
TEST(ExteriorCellRelocation, RefusesAnUntranslatableReferenceAndRollsBackEverything) {
  const auto good_ref = placed("REFR", 0x822, {10.0f, 20.0f, 30.0f, 0.0f, 0.0f, 0.0f});
  const auto short_data = rec("REFR", 0x823, {{"DATA", floats({1.0f, 2.0f, 3.0f})}});
  const auto no_data = rec("ACHR", 0x823, {{"NAME", bytes_of({k_stat_form_id})}});
  const auto nan_data = placed( "REFR", 0x823, {std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f});
  for (const auto& bad : {short_data, no_data, nan_data}) {
    auto plugin = fo4::read_plugin( plugin_with_cell_contents(1, 2, {}, {good_ref, bad}), "Cells.esp");
    const auto before = fo4::write_plugin(plugin);
    EXPECT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), -33, 32).status, fo4::forms::CellRelocateStatus::malformed);
    EXPECT_EQ(fo4::write_plugin(plugin), before);
  }
}
// A deleted placed reference legitimately carries no DATA and must not block the move.
TEST(ExteriorCellRelocation, SkipsDeletedChildrenWithoutData) {
  auto plugin = fo4::read_plugin( plugin_with_cell_contents( 1, 2, {}, {placed("REFR", 0x822, {10.0f, 20.0f, 30.0f, 0.0f, 0.0f, 0.0f}),
           rec("REFR", 0x823, {}, k_deleted_flag), rec("NAVM", 0x824, {}, k_deleted_flag)}), "Cells.esp");
  ASSERT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), -33, 32).status, fo4::forms::CellRelocateStatus::relocated);
  EXPECT_EQ(float_at(data_of(plugin, 0x822), 0), 10.0f - 34.0f * 4096.0f);
}
// A same-grid request must not translate anything, even with a populated children group.
TEST(ExteriorCellRelocation, SameCoordinateLeavesPopulatedChildrenUntranslated) {
  auto plugin = fo4::read_plugin( plugin_with_cell_contents( 1, 2, {}, {placed("REFR", 0x822, {10.0f, 20.0f, 30.0f, 0.0f, 0.0f, 0.0f}),
           rec("NAVM", k_navmesh_form_id, {{"NVNM", nvnm_for_grid(1, 2)}})}), "Cells.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::relocate_exterior_cell(plugin, placed_cell_key(), 1, 2).status, fo4::forms::CellRelocateStatus::unchanged);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
}  // namespace
}  // namespace sec_test_exterior_cell_creation_relocation
