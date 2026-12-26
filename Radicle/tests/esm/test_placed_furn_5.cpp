#include "esm_test_helpers.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/placed_reference.hpp"
#include <limits>

namespace sec_test_placed_reference_copy {
namespace {
void write_header(fo4::test::ByteWriter& out, std::initializer_list<std::string_view> masters) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto master : masters) {
    std::vector<std::byte> name;
    name.reserve(master.size() + 1);
    for (const char ch : master) {
      name.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    }
    name.push_back(std::byte{0});
    fo4::test::write_subrecord(out, "MAST", name);
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
}
std::size_t begin_group_raw(fo4::test::ByteWriter& out, std::uint32_t label, fo4::GroupType type) {
  const auto offset = out.size();
  out.sig("GRUP");
  out.u32(0);
  out.u32(label);
  out.i32(static_cast<std::int32_t>(type));
  out.u16(0);
  out.u16(0);
  out.u16(0);
  out.u16(0);
  return offset;
}
void end_group_raw(fo4::test::ByteWriter& out, std::size_t offset) { out.patch_u32(offset + 4, static_cast<std::uint32_t>(out.size() - offset)); }
void write_transform(fo4::test::ByteWriter& data, float base) {
  for (int index = 0; index < 6; ++index) { data.f32(base + static_cast<float>(index)); }
}
void write_cell(fo4::test::ByteWriter& out, std::uint32_t raw) {
  const auto cell = fo4::test::begin_record(out, "CELL", 0, raw);
  const std::vector<std::byte> data{std::byte{1}, std::byte{0}};
  fo4::test::write_subrecord(out, "DATA", data);
  fo4::test::end_record(out, cell);
}
void write_reference(fo4::test::ByteWriter& out, std::uint32_t raw, std::uint32_t base_raw, float transform_base, std::string_view signature = "REFR") {
  const auto refr = fo4::test::begin_record(out, signature, 0, raw);
  fo4::test::ByteWriter name;
  name.u32(base_raw);
  fo4::test::write_subrecord(out, "NAME", name.bytes);
  fo4::test::ByteWriter data;
  write_transform(data, transform_base);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::ByteWriter scale;
  scale.f32(1.25f);
  fo4::test::write_subrecord(out, "XSCL", scale.bytes);
  fo4::test::end_record(out, refr);
}
std::vector<std::byte> interior_source(std::string_view signature = "REFR") {
  fo4::test::ByteWriter out;
  write_header(out, {"Base.esm"});
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto block = begin_group_raw(out, 0, fo4::GroupType::interior_cell_block);
  const auto subblock = begin_group_raw(out, 0, fo4::GroupType::interior_cell_subblock);
  write_cell(out, 0x00000800u);
  const auto children = begin_group_raw(out, 0x00000800u, fo4::GroupType::cell_children);
  const auto temporary = begin_group_raw(out, 0x00000800u, fo4::GroupType::cell_temporary_children);
  write_reference(out, 0x00000801u, 0x00000802u, 10.0f, signature);
  end_group_raw(out, temporary);
  end_group_raw(out, children);
  end_group_raw(out, subblock);
  end_group_raw(out, block);
  fo4::test::end_group(out, top);
  return out.bytes;
}
std::vector<std::byte> exterior_source() {
  fo4::test::ByteWriter out;
  write_header(out, {"Base.esm"});
  const auto top = fo4::test::begin_group(out, "WRLD", 0);
  const auto wrld = fo4::test::begin_record(out, "WRLD", 0, 0x00000900u);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"BaseWorld\0", 10});
  fo4::test::end_record(out, wrld);
  const auto world_children = begin_group_raw(out, 0x00000900u, fo4::GroupType::world_children);
  const auto block = begin_group_raw(out, 0, fo4::GroupType::exterior_cell_block);
  const auto subblock = begin_group_raw(out, 0, fo4::GroupType::exterior_cell_subblock);
  write_cell(out, 0x00000800u);
  const auto children = begin_group_raw(out, 0x00000800u, fo4::GroupType::cell_children);
  const auto persistent = begin_group_raw(out, 0x00000800u, fo4::GroupType::cell_persistent_children);
  write_reference(out, 0x00000801u, 0x00000802u, 20.0f);
  end_group_raw(out, persistent);
  end_group_raw(out, children);
  end_group_raw(out, subblock);
  end_group_raw(out, block);
  end_group_raw(out, world_children);
  fo4::test::end_group(out, top);
  return out.bytes;
}
std::vector<std::byte> target_with_other_master() {
  fo4::test::ByteWriter out;
  write_header(out, {"Other.esm"});
  return out.bytes;
}
std::vector<std::byte> target_with_interior_cell() {
  fo4::test::ByteWriter out;
  write_header(out, {"Base.esm"});
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto block = begin_group_raw(out, 0, fo4::GroupType::interior_cell_block);
  const auto subblock = begin_group_raw(out, 0, fo4::GroupType::interior_cell_subblock);
  write_cell(out, 0x00000800u);
  end_group_raw(out, subblock);
  end_group_raw(out, block);
  fo4::test::end_group(out, top);
  return out.bytes;
}
void write_actor(fo4::test::ByteWriter& out, std::uint32_t raw, std::uint32_t base_raw, float transform_base) {
  const auto achr = fo4::test::begin_record(out, "ACHR", 0, raw);
  fo4::test::ByteWriter name;
  name.u32(base_raw);
  fo4::test::write_subrecord(out, "NAME", name.bytes);
  fo4::test::ByteWriter data;
  write_transform(data, transform_base);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::ByteWriter scale;
  scale.f32(1.25f);
  fo4::test::write_subrecord(out, "XSCL", scale.bytes);
  fo4::test::end_record(out, achr);
}
std::vector<std::byte> exterior_actor_source() {
  fo4::test::ByteWriter out;
  write_header(out, {"Base.esm"});
  const auto top = fo4::test::begin_group(out, "WRLD", 0);
  const auto wrld = fo4::test::begin_record(out, "WRLD", 0, 0x00000900u);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"BaseWorld\0", 10});
  fo4::test::end_record(out, wrld);
  const auto world_children = begin_group_raw(out, 0x00000900u, fo4::GroupType::world_children);
  const auto block = begin_group_raw(out, 0, fo4::GroupType::exterior_cell_block);
  const auto subblock = begin_group_raw(out, 0, fo4::GroupType::exterior_cell_subblock);
  write_cell(out, 0x00000800u);
  const auto children = begin_group_raw(out, 0x00000800u, fo4::GroupType::cell_children);
  const auto persistent = begin_group_raw(out, 0x00000800u, fo4::GroupType::cell_persistent_children);
  write_actor(out, 0x00000801u, 0x00000802u, 20.0f);
  end_group_raw(out, persistent);
  end_group_raw(out, children);
  end_group_raw(out, subblock);
  end_group_raw(out, block);
  end_group_raw(out, world_children);
  fo4::test::end_group(out, top);
  return out.bytes;
}
std::vector<std::byte> target_with_exterior_cell() {
  fo4::test::ByteWriter out;
  write_header(out, {"Base.esm"});
  const auto top = fo4::test::begin_group(out, "WRLD", 0);
  const auto wrld = fo4::test::begin_record(out, "WRLD", 0, 0x00000900u);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"BaseWorld\0", 10});
  fo4::test::end_record(out, wrld);
  const auto world_children = begin_group_raw(out, 0x00000900u, fo4::GroupType::world_children);
  const auto block = begin_group_raw(out, 0, fo4::GroupType::exterior_cell_block);
  const auto subblock = begin_group_raw(out, 0, fo4::GroupType::exterior_cell_subblock);
  write_cell(out, 0x00000800u);
  end_group_raw(out, subblock);
  end_group_raw(out, block);
  end_group_raw(out, world_children);
  fo4::test::end_group(out, top);
  return out.bytes;
}
std::size_t count_records(const fo4::Plugin& plugin, const fo4::FormKey& key) {
  std::size_t count = 0;
  for (const auto* record : fo4::collect_records(plugin)) { if (record->form_key == key) ++count; }
  return count;
}
const fo4::Group* find_group(const fo4::Plugin& plugin, fo4::GroupType type, std::uint32_t label) {
  const fo4::Group* found = nullptr;
  const auto visit = [&](const auto& self, const fo4::Group& group) -> void {
    if (group.header.group_type == static_cast<std::int32_t>(type) && group.header.label_as_u32() == label) {
      EXPECT_EQ(found, nullptr);
      found = &group;
    }
    for (const auto& child : group.children) {
      if (const auto* nested = std::get_if<fo4::Group>(&child); nested != nullptr) { self(self, *nested); }
    }
  };
  for (const auto& group : plugin.groups) visit(visit, group);
  return found;
}
void expect_base_master_second(const fo4::Plugin& plugin) {
  ASSERT_EQ(plugin.header.masters.size(), 2u);
  EXPECT_EQ(plugin.header.masters[0].key.filename(), "Other.esm");
  EXPECT_EQ(plugin.header.masters[1].key.filename(), "Base.esm");
}
const fo4::Subrecord* find_subrecord(const fo4::Record& record, std::string_view signature) {
  for (const auto& subrecord : record.subrecords) { if (subrecord.signature.to_string() == signature) return &subrecord; }
  return nullptr;
}
}  // namespace
TEST(PlacedReferenceCopy, CopiesInteriorCellHierarchyAndRemapsCellLabels) {
  const auto source = fo4::read_plugin(interior_source(), "Source.esp");
  auto target = fo4::read_plugin(target_with_other_master(), "Patch.esp");
  const auto cell = fo4::FormKey::parse("000800:Base.esm");
  const auto reference = fo4::FormKey::parse("000801:Base.esm");
  EXPECT_EQ( fo4::forms::copy_placed_reference_as_override(target, source, reference), fo4::forms::PlacedReferenceCopyStatus::inserted);
  expect_base_master_second(target);
  EXPECT_NE(fo4::find_record(target, cell), nullptr);
  EXPECT_NE(fo4::find_record(target, reference), nullptr);
  EXPECT_NE(find_group(target, fo4::GroupType::cell_children, 0x01000800u), nullptr);
  EXPECT_NE(find_group(target, fo4::GroupType::cell_temporary_children, 0x01000800u), nullptr);
  const auto refs = fo4::forms::placed_references_for_cell(target, cell);
  ASSERT_EQ(refs.size(), 1u);
  ASSERT_TRUE(refs[0].base.has_value());
  EXPECT_EQ(refs[0].base->to_string(), "000802:Base.esm");
  EXPECT_FLOAT_EQ(refs[0].transform.x, 10.0f);
  EXPECT_FLOAT_EQ(refs[0].scale, 1.25f);
  auto reread = fo4::read_plugin(fo4::write_plugin(target), "Patch.esp");
  expect_base_master_second(reread);
  const auto reread_refs = fo4::forms::placed_references_for_cell(reread, cell);
  ASSERT_EQ(reread_refs.size(), 1u);
  EXPECT_EQ(reread_refs[0].record->form_key, reference);
  ASSERT_TRUE(reread_refs[0].base.has_value());
  EXPECT_EQ(reread_refs[0].base->to_string(), "000802:Base.esm");
}
TEST(PlacedReferenceCopy, CopiesExteriorWorldspaceAnchorAndRemapsWorldLabel) {
  const auto source = fo4::read_plugin(exterior_source(), "Source.esp");
  auto target = fo4::read_plugin(target_with_other_master(), "Patch.esp");
  const auto world = fo4::FormKey::parse("000900:Base.esm");
  const auto cell = fo4::FormKey::parse("000800:Base.esm");
  const auto reference = fo4::FormKey::parse("000801:Base.esm");
  EXPECT_EQ( fo4::forms::copy_placed_reference_as_override(target, source, reference), fo4::forms::PlacedReferenceCopyStatus::inserted);
  expect_base_master_second(target);
  EXPECT_NE(fo4::find_record(target, world), nullptr);
  EXPECT_NE(fo4::find_record(target, cell), nullptr);
  EXPECT_NE(fo4::find_record(target, reference), nullptr);
  EXPECT_NE(find_group(target, fo4::GroupType::world_children, 0x01000900u), nullptr);
  EXPECT_NE(find_group(target, fo4::GroupType::cell_children, 0x01000800u), nullptr);
  EXPECT_NE(find_group(target, fo4::GroupType::cell_persistent_children, 0x01000800u), nullptr);
  auto reread = fo4::read_plugin(fo4::write_plugin(target), "Patch.esp");
  expect_base_master_second(reread);
  EXPECT_NE(fo4::find_record(reread, world), nullptr);
  const auto refs = fo4::forms::placed_references_for_cell(reread, cell);
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_TRUE(refs[0].persistent);
  EXPECT_EQ(refs[0].record->form_key, reference);
}
TEST(PlacedReferenceCopy, ExistingOverrideIsNoOpUnlessOverwriteIsRequested) {
  const auto source = fo4::read_plugin(interior_source(), "Source.esp");
  auto target = fo4::read_plugin(target_with_other_master(), "Patch.esp");
  const auto reference = fo4::FormKey::parse("000801:Base.esm");
  ASSERT_EQ( fo4::forms::copy_placed_reference_as_override(target, source, reference), fo4::forms::PlacedReferenceCopyStatus::inserted);
  const auto before = fo4::write_plugin(target);
  EXPECT_EQ( fo4::forms::copy_placed_reference_as_override(target, source, reference), fo4::forms::PlacedReferenceCopyStatus::already_exists);
  EXPECT_EQ(fo4::write_plugin(target), before);
  EXPECT_EQ( fo4::forms::copy_placed_reference_as_override(target, source, reference, true), fo4::forms::PlacedReferenceCopyStatus::replaced);
  EXPECT_NE(fo4::find_record(target, reference), nullptr);
}
TEST(PlacedReferenceCopyNew, CreatesBucketAndNewRecordInExistingInteriorCell) {
  const auto source = fo4::read_plugin(interior_source(), "Source.esp");
  auto target = fo4::read_plugin(target_with_interior_cell(), "Patch.esp");
  const auto cell = fo4::FormKey::parse("000800:Base.esm");
  const auto reference = fo4::FormKey::parse("000801:Base.esm");
  const auto result = fo4::forms::copy_placed_reference_as_new(target, source, reference);
  EXPECT_EQ(result.status, fo4::forms::PlacedReferenceCopyNewStatus::created);
  EXPECT_EQ(result.new_reference.owner().filename(), "Patch.esp");
  EXPECT_NE(result.new_reference, reference);
  EXPECT_NE(fo4::find_record(target, result.new_reference), nullptr);
  EXPECT_NE(find_group(target, fo4::GroupType::cell_temporary_children, 0x00000800u), nullptr);
  const auto refs = fo4::forms::placed_references_for_cell(target, cell);
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_EQ(refs[0].record->form_key, result.new_reference);
  ASSERT_TRUE(refs[0].base.has_value());
  EXPECT_EQ(refs[0].base->to_string(), "000802:Base.esm");
  EXPECT_FLOAT_EQ(refs[0].scale, 1.25f);
  auto reread = fo4::read_plugin(fo4::write_plugin(target), "Patch.esp");
  const auto reread_refs = fo4::forms::placed_references_for_cell(reread, cell);
  ASSERT_EQ(reread_refs.size(), 1u);
  EXPECT_EQ(reread_refs[0].record->form_key, result.new_reference);
}
TEST(PlacedReferenceCopyNew, FailsClosedWhenParentCellMissing) {
  const auto source = fo4::read_plugin(interior_source(), "Source.esp");
  auto target = fo4::read_plugin(target_with_other_master(), "Patch.esp");
  const auto reference = fo4::FormKey::parse("000801:Base.esm");
  const auto result = fo4::forms::copy_placed_reference_as_new(target, source, reference);
  EXPECT_EQ(result.status, fo4::forms::PlacedReferenceCopyNewStatus::parent_cell_missing);
  EXPECT_EQ(fo4::find_record(target, fo4::FormKey::parse("000800:Base.esm")), nullptr);
}
TEST(PlacedReferenceCopyNew, PreservesExistingBucketReferences) {
  const auto source = fo4::read_plugin(interior_source(), "Source.esp");
  auto target = fo4::read_plugin(target_with_other_master(), "Patch.esp");
  const auto cell = fo4::FormKey::parse("000800:Base.esm");
  const auto reference = fo4::FormKey::parse("000801:Base.esm");
  ASSERT_EQ(fo4::forms::copy_placed_reference_as_override(target, source, reference), fo4::forms::PlacedReferenceCopyStatus::inserted);
  const auto result = fo4::forms::copy_placed_reference_as_new(target, source, reference);
  EXPECT_EQ(result.status, fo4::forms::PlacedReferenceCopyNewStatus::created);
  EXPECT_NE(result.new_reference, reference);
  const auto refs = fo4::forms::placed_references_for_cell(target, cell);
  ASSERT_EQ(refs.size(), 2u);
  bool has_override = false;
  bool has_new = false;
  for (const auto& r : refs) {
    if (r.record->form_key == reference) has_override = true;
    if (r.record->form_key == result.new_reference) has_new = true;
  }
  EXPECT_TRUE(has_override);
  EXPECT_TRUE(has_new);
}
TEST(PlacedReferenceCopyNew, ReportsMissingSource) {
  const auto source = fo4::read_plugin(interior_source(), "Source.esp");
  auto target = fo4::read_plugin(target_with_interior_cell(), "Patch.esp");
  const auto result = fo4::forms::copy_placed_reference_as_new( target, source, fo4::FormKey::parse("0009AA:Base.esm"));
  EXPECT_EQ(result.status, fo4::forms::PlacedReferenceCopyNewStatus::source_missing);
}
TEST(PlacedReferenceCopyNew, RejectsUnsupportedSignature) {
  const auto source = fo4::read_plugin(interior_source(), "Source.esp");
  auto target = fo4::read_plugin(target_with_interior_cell(), "Patch.esp");
  const auto result = fo4::forms::copy_placed_reference_as_new( target, source, fo4::FormKey::parse("000800:Base.esm"));
  EXPECT_EQ(result.status, fo4::forms::PlacedReferenceCopyNewStatus::unsupported_signature);
}
TEST(PlacedReferenceCopyNew, CreatesExteriorPersistentActorUnderExistingCell) {
  const auto source = fo4::read_plugin(exterior_actor_source(), "Source.esp");
  auto target = fo4::read_plugin(target_with_exterior_cell(), "Patch.esp");
  const auto world = fo4::FormKey::parse("000900:Base.esm");
  const auto cell = fo4::FormKey::parse("000800:Base.esm");
  const auto reference = fo4::FormKey::parse("000801:Base.esm");
  const auto result = fo4::forms::copy_placed_reference_as_new(target, source, reference);
  EXPECT_EQ(result.status, fo4::forms::PlacedReferenceCopyNewStatus::created);
  EXPECT_EQ(result.new_reference.owner().filename(), "Patch.esp");
  EXPECT_NE(result.new_reference, reference);
  EXPECT_EQ(count_records(target, world), 1u);
  EXPECT_EQ(count_records(target, cell), 1u);
  EXPECT_EQ(count_records(target, result.new_reference), 1u);
  EXPECT_NE(find_group(target, fo4::GroupType::cell_persistent_children, 0x00000800u), nullptr);
  const auto refs = fo4::forms::placed_references_for_cell(target, cell);
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_EQ(refs[0].record->form_key, result.new_reference);
  EXPECT_EQ(refs[0].record->header.signature, fo4::Signature::from_string("ACHR"));
  EXPECT_TRUE(refs[0].persistent);
  ASSERT_TRUE(refs[0].base.has_value());
  EXPECT_EQ(refs[0].base->to_string(), "000802:Base.esm");
  auto reread = fo4::read_plugin(fo4::write_plugin(target), "Patch.esp");
  EXPECT_EQ(count_records(reread, world), 1u);
  EXPECT_EQ(count_records(reread, cell), 1u);
  const auto reread_refs = fo4::forms::placed_references_for_cell(reread, cell);
  ASSERT_EQ(reread_refs.size(), 1u);
  EXPECT_EQ(reread_refs[0].record->header.signature, fo4::Signature::from_string("ACHR"));
  EXPECT_EQ(reread_refs[0].record->form_key, result.new_reference);
}
TEST(PlacedReferenceCopyNew, CopiesPlacedVariantRecord) {
  const auto source = fo4::read_plugin(interior_source("PGRE"), "Source.esp");
  auto target = fo4::read_plugin(target_with_interior_cell(), "Patch.esp");
  const auto cell = fo4::FormKey::parse("000800:Base.esm");
  const auto reference = fo4::FormKey::parse("000801:Base.esm");
  const auto result = fo4::forms::copy_placed_reference_as_new(target, source, reference);
  EXPECT_EQ(result.status, fo4::forms::PlacedReferenceCopyNewStatus::created);
  EXPECT_EQ(result.new_reference.owner().filename(), "Patch.esp");
  const auto* copied = fo4::find_record(target, result.new_reference);
  ASSERT_NE(copied, nullptr);
  EXPECT_EQ(copied->header.signature, fo4::Signature::from_string("PGRE"));
  const auto* source_record = fo4::find_record(source, reference);
  ASSERT_NE(source_record, nullptr);
  const auto* copied_name = find_subrecord(*copied, "NAME");
  const auto* source_name = find_subrecord(*source_record, "NAME");
  ASSERT_NE(copied_name, nullptr);
  ASSERT_NE(source_name, nullptr);
  EXPECT_EQ(copied_name->data, source_name->data);
  const auto* copied_data = find_subrecord(*copied, "DATA");
  const auto* source_data = find_subrecord(*source_record, "DATA");
  ASSERT_NE(copied_data, nullptr);
  ASSERT_NE(source_data, nullptr);
  EXPECT_EQ(copied_data->data, source_data->data);
  const auto reread = fo4::read_plugin(fo4::write_plugin(target), "Patch.esp");
  const auto refs = fo4::forms::placed_references_for_cell(reread, cell);
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_EQ(refs[0].record->form_key, result.new_reference);
}
TEST(PlacedReferenceCopy, OverrideCopiesPlacedVariantRecord) {
  const auto source = fo4::read_plugin(interior_source("PGRE"), "Source.esp");
  auto target = fo4::read_plugin(target_with_other_master(), "Patch.esp");
  const auto reference = fo4::FormKey::parse("000801:Base.esm");
  EXPECT_EQ( fo4::forms::copy_placed_reference_as_override(target, source, reference), fo4::forms::PlacedReferenceCopyStatus::inserted);
  const auto* copied = fo4::find_record(target, reference);
  ASSERT_NE(copied, nullptr);
  EXPECT_EQ(copied->header.signature, fo4::Signature::from_string("PGRE"));
}
}  // namespace sec_test_placed_reference_copy

namespace sec_test_placed_reference_move {
namespace {
constexpr std::int32_t k_persistent_bucket = static_cast<std::int32_t>(fo4::GroupType::cell_persistent_children);
constexpr std::int32_t k_temporary_bucket = static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children);
std::vector<std::byte> plugin_with_worldspace() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 2, 0x900, 1.0f, 0, 131);
  const auto wrld_group = fo4::test::begin_group(out, "WRLD", 0);
  const auto wrld = fo4::test::begin_record(out, "WRLD", 0, 0x00000800, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"TestWorld\0", 10});
  fo4::test::end_record(out, wrld);
  fo4::test::end_group(out, wrld_group);
  return out.bytes;
}
std::size_t begin_group_raw(fo4::test::ByteWriter& out, std::uint32_t label, fo4::GroupType type) {
  const auto offset = out.size();
  out.sig("GRUP");
  out.u32(0);
  out.u32(label);
  out.i32(static_cast<std::int32_t>(type));
  out.u16(0);
  out.u16(0);
  out.u16(0);
  out.u16(0);
  return offset;
}
void end_group_raw(fo4::test::ByteWriter& out, std::size_t offset) { out.patch_u32(offset + 4, static_cast<std::uint32_t>(out.size() - offset)); }
std::vector<std::byte> persistent_cell_plugin(fo4::GroupType bucket_type, std::uint32_t reference_flags) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 2, 0x903, 1.0f, 0, 131);
  const auto wrld_group = fo4::test::begin_group(out, "WRLD", 0);
  const auto wrld = fo4::test::begin_record(out, "WRLD", 0, 0x00000800, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"TestWorld\0", 10});
  fo4::test::end_record(out, wrld);
  const auto world_children = begin_group_raw(out, 0x00000800u, fo4::GroupType::world_children);
  const auto cell = fo4::test::begin_record(out, "CELL", 0x00000400u, 0x00000901u, 131);
  fo4::test::ByteWriter cell_flags;
  cell_flags.u16(0x0002);
  fo4::test::write_subrecord(out, "DATA", cell_flags.bytes);
  fo4::test::end_record(out, cell);
  const auto cell_children = begin_group_raw(out, 0x00000901u, fo4::GroupType::cell_children);
  const auto bucket = begin_group_raw(out, 0x00000901u, bucket_type);
  const auto ref = fo4::test::begin_record(out, "REFR", reference_flags, 0x00000902u, 131);
  fo4::test::ByteWriter name;
  name.u32(0x00000900u);
  fo4::test::write_subrecord(out, "NAME", name.bytes);
  fo4::test::ByteWriter transform;
  for (int i = 0; i < 6; ++i) transform.f32(10.0f + static_cast<float>(i));
  fo4::test::write_subrecord(out, "DATA", transform.bytes);
  fo4::test::end_record(out, ref);
  end_group_raw(out, bucket);
  end_group_raw(out, cell_children);
  end_group_raw(out, world_children);
  fo4::test::end_group(out, wrld_group);
  return out.bytes;
}
std::vector<std::byte> grid_cell_with_persistent_reference_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 2, 0x903, 1.0f, 0, 131);
  const auto wrld_group = fo4::test::begin_group(out, "WRLD", 0);
  const auto wrld = fo4::test::begin_record(out, "WRLD", 0, 0x00000800, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"TestWorld\0", 10});
  fo4::test::end_record(out, wrld);
  const auto world_children = begin_group_raw(out, 0x00000800u, fo4::GroupType::world_children);
  const auto block = begin_group_raw(out, 0u, fo4::GroupType::exterior_cell_block);
  const auto subblock = begin_group_raw(out, 0u, fo4::GroupType::exterior_cell_subblock);
  const auto cell = fo4::test::begin_record(out, "CELL", 0u, 0x00000901u, 131);
  fo4::test::ByteWriter cell_flags;
  cell_flags.u16(0x0002);
  fo4::test::write_subrecord(out, "DATA", cell_flags.bytes);
  fo4::test::ByteWriter grid;
  grid.i32(1);
  grid.i32(0);
  grid.u32(0);
  fo4::test::write_subrecord(out, "XCLC", grid.bytes);
  fo4::test::end_record(out, cell);
  const auto cell_children = begin_group_raw(out, 0x00000901u, fo4::GroupType::cell_children);
  const auto bucket = begin_group_raw(out, 0x00000901u, fo4::GroupType::cell_persistent_children);
  const auto ref = fo4::test::begin_record(out, "REFR", 0x00000400u, 0x00000902u, 131);
  fo4::test::ByteWriter name;
  name.u32(0x00000900u);
  fo4::test::write_subrecord(out, "NAME", name.bytes);
  fo4::test::ByteWriter transform;
  for (int i = 0; i < 6; ++i) transform.f32(10.0f + static_cast<float>(i));
  fo4::test::write_subrecord(out, "DATA", transform.bytes);
  fo4::test::end_record(out, ref);
  end_group_raw(out, bucket);
  end_group_raw(out, cell_children);
  end_group_raw(out, subblock);
  end_group_raw(out, block);
  end_group_raw(out, world_children);
  fo4::test::end_group(out, wrld_group);
  return out.bytes;
}
const fo4::Group* find_group(const fo4::Group& group, fo4::GroupType type, std::uint32_t label) {
  if (group.header.group_type == static_cast<std::int32_t>(type) && group.header.label_as_u32() == label) { return &group; }
  for (const auto& child : group.children) {
    const auto* nested = std::get_if<fo4::Group>(&child);
    if (nested == nullptr) continue;
    if (const auto* found = find_group(*nested, type, label)) return found;
  }
  return nullptr;
}
const fo4::Group* find_group(const fo4::Plugin& plugin, fo4::GroupType type, std::uint32_t label) {
  for (const auto& group : plugin.groups) { if (const auto* found = find_group(group, type, label)) return found; }
  return nullptr;
}
const fo4::Group* cell_children_of(const fo4::Plugin& plugin, const fo4::FormKey& cell) {
  const auto label = fo4::encode_plugin_form_id(cell, fo4::plugin_form_id_context(plugin)).value();
  return find_group(plugin, fo4::GroupType::cell_children, label);
}
std::int32_t bucket_type_of(const fo4::Plugin& plugin, const fo4::FormKey& cell, const fo4::FormKey& reference) {
  const auto* children = cell_children_of(plugin, cell);
  if (children == nullptr) return -1;
  for (const auto& child : children->children) {
    const auto* bucket = std::get_if<fo4::Group>(&child);
    if (bucket == nullptr) continue;
    for (const auto& member : bucket->children) {
      const auto* record = std::get_if<fo4::Record>(&member);
      if (record != nullptr && record->form_key == reference) return bucket->header.group_type;
    }
  }
  return -1;
}
fo4::Group* mutable_group(fo4::Group& group, fo4::GroupType type, std::uint32_t label) {
  if (group.header.group_type == static_cast<std::int32_t>(type) && group.header.label_as_u32() == label) { return &group; }
  for (auto& child : group.children) {
    auto* nested = std::get_if<fo4::Group>(&child);
    if (nested == nullptr) continue;
    if (auto* found = mutable_group(*nested, type, label)) return found;
  }
  return nullptr;
}
fo4::Group* mutable_group(fo4::Plugin& plugin, fo4::GroupType type, std::uint32_t label) {
  for (auto& group : plugin.groups) { if (auto* found = mutable_group(group, type, label)) return found; }
  return nullptr;
}
}  // namespace
TEST(PlacedReferenceMove, SameCellMoveWritesDataAndKeepsCell) {
  auto plugin = fo4::read_plugin(plugin_with_worldspace(), "Moves.esp");
  const auto world = fo4::FormKey::parse("000800:Moves.esp");
  const auto base = fo4::create_local_record(plugin, fo4::Signature::from_string("MISC"));
  const auto cell = fo4::forms::create_exterior_cell( plugin, fo4::forms::ExteriorCellCreation{
          .worldspace = world, .x = 0, .y = 0, .editor_id = std::nullopt, });
  const auto ref = fo4::forms::create_placed_reference( plugin, fo4::forms::PlacedReferenceCreation{
          .cell = cell, .base = base, .transform = {.x = 10.0f, .y = 20.0f, .z = 30.0f}, .persistent = false, });
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, {.x = 4000.0f, .y = 4095.0f, .z = 30.0f}), fo4::forms::PlacedReferenceMoveStatus::moved);
  const auto refs = fo4::forms::placed_references_for_cell(plugin, cell);
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_EQ(refs[0].record->form_key, ref);
  EXPECT_FLOAT_EQ(refs[0].transform.x, 4000.0f);
  EXPECT_FLOAT_EQ(refs[0].transform.y, 4095.0f);
  EXPECT_EQ(bucket_type_of(plugin, cell, ref), k_temporary_bucket);
}
TEST(PlacedReferenceMove, CrossCellMoveRelocatesIntoTemporaryGroupAndRoundTrips) {
  auto plugin = fo4::read_plugin(plugin_with_worldspace(), "Moves.esp");
  const auto world = fo4::FormKey::parse("000800:Moves.esp");
  const auto base = fo4::create_local_record(plugin, fo4::Signature::from_string("MISC"));
  const auto source = fo4::forms::create_exterior_cell( plugin, fo4::forms::ExteriorCellCreation{
          .worldspace = world, .x = 0, .y = 0, .editor_id = std::nullopt, });
  const auto target = fo4::forms::create_exterior_cell( plugin, fo4::forms::ExteriorCellCreation{
          .worldspace = world, .x = 1, .y = 0, .editor_id = std::nullopt, });
  const auto ref = fo4::forms::create_placed_reference( plugin, fo4::forms::PlacedReferenceCreation{
          .cell = source, .base = base, .transform = {.x = 10.0f, .y = 20.0f, .z = 30.0f}, .persistent = false, });
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, {.x = 4106.0f, .y = 20.0f, .z = 30.0f, .rz = 3.0f}),
            fo4::forms::PlacedReferenceMoveStatus::relocated);
  EXPECT_TRUE(fo4::forms::placed_references_for_cell(plugin, source).empty());
  EXPECT_EQ(cell_children_of(plugin, source), nullptr);
  EXPECT_EQ(bucket_type_of(plugin, target, ref), k_temporary_bucket);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Moves.esp");
  EXPECT_TRUE(fo4::forms::placed_references_for_cell(reread, source).empty());
  const auto refs = fo4::forms::placed_references_for_cell(reread, target);
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_EQ(refs[0].record->form_key, ref);
  EXPECT_FALSE(refs[0].persistent);
  EXPECT_FLOAT_EQ(refs[0].transform.x, 4106.0f);
  EXPECT_FLOAT_EQ(refs[0].transform.rz, 3.0f);
  EXPECT_EQ(bucket_type_of(reread, target, ref), k_temporary_bucket);
}
TEST(PlacedReferenceMove, PersistentReferenceOnlyGetsDataWritten) {
  auto plugin = fo4::read_plugin( persistent_cell_plugin(fo4::GroupType::cell_persistent_children, 0x00000400u), "Persist.esp");
  const auto cell = fo4::FormKey::parse("000901:Persist.esp");
  const auto ref = fo4::FormKey::parse("000902:Persist.esp");
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, {.x = 8200.0f, .y = 20.0f, .z = 30.0f}), fo4::forms::PlacedReferenceMoveStatus::moved);
  const auto refs = fo4::forms::placed_references_for_cell(plugin, cell);
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_TRUE(refs[0].persistent);
  EXPECT_FLOAT_EQ(refs[0].transform.x, 8200.0f);
  EXPECT_EQ(bucket_type_of(plugin, cell, ref), k_persistent_bucket);
}
TEST(PlacedReferenceMove, InteriorReferenceOnlyGetsDataWritten) {
  auto plugin = fo4::read_plugin(plugin_with_worldspace(), "Moves.esp");
  const auto base = fo4::create_local_record(plugin, fo4::Signature::from_string("MISC"));
  const auto cell = fo4::forms::create_interior_cell(plugin, "Vault");
  const auto ref = fo4::forms::create_placed_reference( plugin, fo4::forms::PlacedReferenceCreation{
          .cell = cell, .base = base, .transform = {.x = 10.0f, .y = 20.0f, .z = 30.0f}, .persistent = false, });
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, {.x = 8200.0f, .y = 20.0f, .z = 30.0f}), fo4::forms::PlacedReferenceMoveStatus::moved);
  const auto refs = fo4::forms::placed_references_for_cell(plugin, cell);
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_FLOAT_EQ(refs[0].transform.x, 8200.0f);
  EXPECT_EQ(bucket_type_of(plugin, cell, ref), k_temporary_bucket);
}
TEST(PlacedReferenceMove, MissingTargetCellLeavesPluginUnchanged) {
  auto plugin = fo4::read_plugin(plugin_with_worldspace(), "Moves.esp");
  const auto world = fo4::FormKey::parse("000800:Moves.esp");
  const auto base = fo4::create_local_record(plugin, fo4::Signature::from_string("MISC"));
  const auto source = fo4::forms::create_exterior_cell( plugin, fo4::forms::ExteriorCellCreation{
          .worldspace = world, .x = 0, .y = 0, .editor_id = std::nullopt, });
  const auto ref = fo4::forms::create_placed_reference( plugin, fo4::forms::PlacedReferenceCreation{
          .cell = source, .base = base, .transform = {.x = 10.0f, .y = 20.0f, .z = 30.0f}, .persistent = false, });
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, {.x = 12298.0f, .y = 20.0f, .z = 30.0f}),
            fo4::forms::PlacedReferenceMoveStatus::target_cell_missing);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, fo4::FormKey::parse("000999:Moves.esp"), {.x = 10.0f}),
            fo4::forms::PlacedReferenceMoveStatus::reference_missing);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
  const auto refs = fo4::forms::placed_references_for_cell(plugin, source);
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_FLOAT_EQ(refs[0].transform.x, 10.0f);
}
TEST(PlacedReferenceMove, SourceCellKeepsItsOtherReferencesAndBucket) {
  auto plugin = fo4::read_plugin(plugin_with_worldspace(), "Moves.esp");
  const auto world = fo4::FormKey::parse("000800:Moves.esp");
  const auto base = fo4::create_local_record(plugin, fo4::Signature::from_string("MISC"));
  const auto source = fo4::forms::create_exterior_cell( plugin, fo4::forms::ExteriorCellCreation{
          .worldspace = world, .x = 0, .y = 0, .editor_id = std::nullopt, });
  const auto target = fo4::forms::create_exterior_cell( plugin, fo4::forms::ExteriorCellCreation{
          .worldspace = world, .x = 1, .y = 0, .editor_id = std::nullopt, });
  const auto ref = fo4::forms::create_placed_reference( plugin, fo4::forms::PlacedReferenceCreation{
          .cell = source, .base = base, .transform = {.x = 10.0f, .y = 20.0f, .z = 30.0f}, .persistent = false, });
  const auto other = fo4::forms::create_placed_reference( plugin, fo4::forms::PlacedReferenceCreation{
          .cell = source, .base = base, .transform = {.x = 50.0f, .y = 60.0f, .z = 70.0f}, .persistent = false, });
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, {.x = 4106.0f, .y = 20.0f, .z = 30.0f}), fo4::forms::PlacedReferenceMoveStatus::relocated);
  EXPECT_NE(cell_children_of(plugin, source), nullptr);
  EXPECT_EQ(bucket_type_of(plugin, source, other), k_temporary_bucket);
  const auto refs = fo4::forms::placed_references_for_cell(plugin, source);
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_EQ(refs[0].record->form_key, other);
  EXPECT_FLOAT_EQ(refs[0].transform.x, 50.0f);
  EXPECT_EQ(bucket_type_of(plugin, target, ref), k_temporary_bucket);
}
TEST(PlacedReferenceMove, TemporaryBucketIsAddedAfterPersistentBucketInGridCell) {
  auto plugin = fo4::read_plugin(grid_cell_with_persistent_reference_plugin(), "Grid.esp");
  const auto world = fo4::FormKey::parse("000800:Grid.esp");
  const auto target = fo4::FormKey::parse("000901:Grid.esp");
  const auto persistent = fo4::FormKey::parse("000902:Grid.esp");
  const auto base = fo4::create_local_record(plugin, fo4::Signature::from_string("MISC"));
  const auto source = fo4::forms::create_exterior_cell( plugin, fo4::forms::ExteriorCellCreation{
          .worldspace = world, .x = 0, .y = 0, .editor_id = std::nullopt, });
  const auto ref = fo4::forms::create_placed_reference( plugin, fo4::forms::PlacedReferenceCreation{
          .cell = source, .base = base, .transform = {.x = 10.0f, .y = 20.0f, .z = 30.0f}, .persistent = false, });
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, {.x = 4106.0f, .y = 20.0f, .z = 30.0f}), fo4::forms::PlacedReferenceMoveStatus::relocated);
  const auto* children = cell_children_of(plugin, target);
  ASSERT_NE(children, nullptr);
  ASSERT_EQ(children->children.size(), 2u);
  EXPECT_EQ(std::get<fo4::Group>(children->children[0]).header.group_type, k_persistent_bucket);
  EXPECT_EQ(std::get<fo4::Group>(children->children[1]).header.group_type, k_temporary_bucket);
  EXPECT_EQ(bucket_type_of(plugin, target, persistent), k_persistent_bucket);
  EXPECT_EQ(bucket_type_of(plugin, target, ref), k_temporary_bucket);
  const auto refs = fo4::forms::placed_references_for_cell(plugin, target);
  ASSERT_EQ(refs.size(), 2u);
  EXPECT_EQ(refs[0].record->form_key, persistent);
  EXPECT_TRUE(refs[0].persistent);
  EXPECT_FLOAT_EQ(refs[0].transform.x, 10.0f);
  EXPECT_EQ(refs[1].record->form_key, ref);
  EXPECT_FLOAT_EQ(refs[1].transform.x, 4106.0f);
}
TEST(PlacedReferenceMove, TemporaryReferenceInPersistentCellRelocatesToGridCell) {
  auto plugin = fo4::read_plugin( persistent_cell_plugin(fo4::GroupType::cell_temporary_children, 0u), "Persist.esp");
  const auto world = fo4::FormKey::parse("000800:Persist.esp");
  const auto persistent_cell = fo4::FormKey::parse("000901:Persist.esp");
  const auto ref = fo4::FormKey::parse("000902:Persist.esp");
  const auto target = fo4::forms::create_exterior_cell( plugin, fo4::forms::ExteriorCellCreation{
          .worldspace = world, .x = 1, .y = 0, .editor_id = std::nullopt, });
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, {.x = 4106.0f, .y = 20.0f, .z = 30.0f}), fo4::forms::PlacedReferenceMoveStatus::relocated);
  EXPECT_TRUE(fo4::forms::placed_references_for_cell(plugin, persistent_cell).empty());
  EXPECT_EQ(cell_children_of(plugin, persistent_cell), nullptr);
  EXPECT_EQ(bucket_type_of(plugin, target, ref), k_temporary_bucket);
  const auto refs = fo4::forms::placed_references_for_cell(plugin, target);
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_FALSE(refs[0].persistent);
  EXPECT_FLOAT_EQ(refs[0].transform.x, 4106.0f);
}
TEST(PlacedReferenceMove, YAxisOnlyMoveRelocatesIntoNorthCell) {
  auto plugin = fo4::read_plugin(plugin_with_worldspace(), "Moves.esp");
  const auto world = fo4::FormKey::parse("000800:Moves.esp");
  const auto base = fo4::create_local_record(plugin, fo4::Signature::from_string("MISC"));
  const auto source = fo4::forms::create_exterior_cell( plugin, fo4::forms::ExteriorCellCreation{
          .worldspace = world, .x = 0, .y = 0, .editor_id = std::nullopt, });
  const auto target = fo4::forms::create_exterior_cell( plugin, fo4::forms::ExteriorCellCreation{
          .worldspace = world, .x = 0, .y = 1, .editor_id = std::nullopt, });
  const auto ref = fo4::forms::create_placed_reference( plugin, fo4::forms::PlacedReferenceCreation{
          .cell = source, .base = base, .transform = {.x = 10.0f, .y = 20.0f, .z = 30.0f}, .persistent = false, });
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, {.x = 10.0f, .y = 4116.0f, .z = 30.0f}), fo4::forms::PlacedReferenceMoveStatus::relocated);
  EXPECT_TRUE(fo4::forms::placed_references_for_cell(plugin, source).empty());
  const auto refs = fo4::forms::placed_references_for_cell(plugin, target);
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_EQ(refs[0].record->form_key, ref);
  EXPECT_FLOAT_EQ(refs[0].transform.x, 10.0f);
  EXPECT_FLOAT_EQ(refs[0].transform.y, 4116.0f);
  EXPECT_EQ(bucket_type_of(plugin, target, ref), k_temporary_bucket);
}
TEST(PlacedReferenceMove, NegativeCoordinatesUseFloorGrid) {
  auto plugin = fo4::read_plugin(plugin_with_worldspace(), "Moves.esp");
  const auto world = fo4::FormKey::parse("000800:Moves.esp");
  const auto base = fo4::create_local_record(plugin, fo4::Signature::from_string("MISC"));
  const auto source = fo4::forms::create_exterior_cell( plugin, fo4::forms::ExteriorCellCreation{
          .worldspace = world, .x = 0, .y = 0, .editor_id = std::nullopt, });
  const auto target = fo4::forms::create_exterior_cell( plugin, fo4::forms::ExteriorCellCreation{
          .worldspace = world, .x = -1, .y = -1, .editor_id = std::nullopt, });
  const auto ref = fo4::forms::create_placed_reference( plugin, fo4::forms::PlacedReferenceCreation{
          .cell = source, .base = base, .transform = {.x = 10.0f, .y = 20.0f, .z = 30.0f}, .persistent = false, });
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, {.x = -0.5f, .y = -0.5f, .z = 30.0f}), fo4::forms::PlacedReferenceMoveStatus::relocated);
  EXPECT_TRUE(fo4::forms::placed_references_for_cell(plugin, source).empty());
  const auto refs = fo4::forms::placed_references_for_cell(plugin, target);
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_EQ(refs[0].record->form_key, ref);
  EXPECT_FLOAT_EQ(refs[0].transform.x, -0.5f);
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, {.x = -4096.5f, .y = -0.5f, .z = 30.0f}),
            fo4::forms::PlacedReferenceMoveStatus::target_cell_missing);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(PlacedReferenceMove, RefusesAKeyThatIsNotAPlacedReference) {
  auto plugin = fo4::read_plugin(plugin_with_worldspace(), "Moves.esp");
  const auto world = fo4::FormKey::parse("000800:Moves.esp");
  const auto source = fo4::forms::create_exterior_cell( plugin, fo4::forms::ExteriorCellCreation{
                  .worldspace = world, .x = 0, .y = 0, .editor_id = std::nullopt, });
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW(static_cast<void>(fo4::forms::move_placed_reference(plugin, source, {.x = 1.0f})), fo4::forms::PlacedReferenceError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(PlacedReferenceMove, OutOfRangeWorldCoordinatesReportMissingTargetWithoutMutation) {
  auto plugin = fo4::read_plugin(plugin_with_worldspace(), "Moves.esp");
  const auto world = fo4::FormKey::parse("000800:Moves.esp");
  const auto base = fo4::create_local_record(plugin, fo4::Signature::from_string("MISC"));
  const auto source = fo4::forms::create_exterior_cell( plugin, fo4::forms::ExteriorCellCreation{
                  .worldspace = world, .x = 0, .y = 0, .editor_id = std::nullopt, });
  const auto ref = fo4::forms::create_placed_reference( plugin, fo4::forms::PlacedReferenceCreation{
          .cell = source, .base = base, .transform = {.x = 10.0f, .y = 20.0f, .z = 30.0f}, .persistent = false, });
  const auto before = fo4::write_plugin(plugin);
  for (const float value : {1.0e9f, -1.0e9f, 1.0e30f}) {
    EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, {.x = value, .y = 20.0f, .z = 30.0f}), fo4::forms::PlacedReferenceMoveStatus::target_cell_missing);
    EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, {.x = 20.0f, .y = value, .z = 30.0f}), fo4::forms::PlacedReferenceMoveStatus::target_cell_missing);
  }
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(PlacedReferenceMove, VisibleDistantReferenceCannotLeaveItsCell) {
  auto plugin = fo4::read_plugin(plugin_with_worldspace(), "Moves.esp");
  const auto world = fo4::FormKey::parse("000800:Moves.esp");
  const auto base = fo4::create_local_record(plugin, fo4::Signature::from_string("MISC"));
  const auto source = fo4::forms::create_exterior_cell( plugin, fo4::forms::ExteriorCellCreation{
                  .worldspace = world, .x = 0, .y = 0, .editor_id = std::nullopt, });
  static_cast<void>(fo4::forms::create_exterior_cell( plugin, fo4::forms::ExteriorCellCreation{
                  .worldspace = world, .x = 1, .y = 0, .editor_id = std::nullopt, }));
  const auto ref = fo4::forms::create_placed_reference( plugin, fo4::forms::PlacedReferenceCreation{
          .cell = source, .base = base, .transform = {.x = 10.0f, .y = 20.0f, .z = 30.0f}, .persistent = false, });
  const auto cell_label = fo4::encode_plugin_form_id(source, fo4::plugin_form_id_context(plugin)).value();
  auto* bucket = mutable_group(plugin, fo4::GroupType::cell_temporary_children, cell_label);
  ASSERT_NE(bucket, nullptr);
  bucket->header.group_type = static_cast<std::int32_t>(fo4::GroupType::cell_visible_distant_children);
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW( static_cast<void>(fo4::forms::move_placed_reference(plugin, ref, {.x = 4106.0f, .y = 20.0f, .z = 30.0f})), fo4::forms::PlacedReferenceError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, {.x = 20.0f, .y = 20.0f, .z = 30.0f}), fo4::forms::PlacedReferenceMoveStatus::moved);
}
TEST(PlacedReferenceMove, RefusesNonFiniteTransform) {
  auto plugin = fo4::read_plugin(plugin_with_worldspace(), "Moves.esp");
  const auto base = fo4::create_local_record(plugin, fo4::Signature::from_string("MISC"));
  const auto cell = fo4::forms::create_interior_cell(plugin, "Vault");
  const auto ref = fo4::forms::create_placed_reference( plugin, fo4::forms::PlacedReferenceCreation{
          .cell = cell, .base = base, .transform = {.x = 10.0f, .y = 20.0f, .z = 30.0f}, .persistent = true, });
  const auto before = fo4::write_plugin(plugin);
  for (const float value :
       {std::numeric_limits<float>::quiet_NaN(), std::numeric_limits<float>::infinity()}) {
    EXPECT_THROW(static_cast<void>(fo4::forms::move_placed_reference( plugin, ref, {.x = value, .y = 20.0f, .z = 30.0f})), fo4::forms::PlacedReferenceError);
  }
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
}  // namespace sec_test_placed_reference_move
