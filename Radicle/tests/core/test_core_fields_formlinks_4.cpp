#include "core_test_common.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_env.h"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/forms/record_flags.hpp"
#include "record_flags_fixture.hpp"
#include "fo4/schema/scalar.hpp"
namespace sec_test_record_flags {
using namespace fo4::test;
namespace {
constexpr fo4::RecordFlags::value_type k_visible_when_distant = 1u << 15;
struct ExteriorLayout {
  bool persistent_cell{false};
  bool origin_cell{true};
  bool east_cell{false};
  bool reference_in_persistent{false};
  fo4::GroupType bucket{fo4::GroupType::cell_temporary_children};
  fo4::RecordFlags::value_type ref_flags{0};
  float x{10.0f};
  float y{11.0f};
  bool second_reference{false};
  bool origin_data{true};
};
std::string grid_data(std::int32_t x, std::int32_t y) {
  fo4::test::ByteWriter out;
  out.i32(x);
  out.i32(y);
  out.u32(0);
  return std::string(reinterpret_cast<const char*>(out.bytes.data()), out.bytes.size());
}
void put_reference_children(fo4::test::ByteWriter& out, std::uint32_t cell_form, const ExteriorLayout& layout) {
  const auto children = fo4::test::begin_group(out, label_of(cell_form), 6);
  const auto bucket = fo4::test::begin_group(out, label_of(cell_form), static_cast<std::int32_t>(layout.bucket));
  const auto base = std::string{'\x01', '\x08', '\0', '\0'};
  put_record(out, "REFR", layout.ref_flags, 0x910,
             {{"NAME", base}, {"DATA", position_data(layout.x, layout.y, 12.0f)}});
  if (layout.second_reference) {
    put_record(out, "REFR", 0, 0x911,
               {{"NAME", base}, {"DATA", position_data(layout.x + 100.0f, layout.y, 12.0f)}});
  }
  fo4::test::end_group(out, bucket);
  fo4::test::end_group(out, children);
}
Bytes interior_with_two_temporary_buckets() {
  fo4::test::ByteWriter out;
  write_header(out, {});
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto block = fo4::test::begin_group(out, label_of(3), 2);
  const auto sub = fo4::test::begin_group(out, label_of(5), 3);
  put_record(out, "CELL", 0, 0x900, {{"DATA", std::string{'\x01', '\0'}}});
  const auto children = fo4::test::begin_group(out, label_of(0x900), 6);
  const auto persistent = fo4::test::begin_group(out, label_of(0x900), 8);
  put_record(out, "REFR", fo4::RecordFlags::persistent, 0x800,
             {{"NAME", std::string{'\x01', '\x08', '\0', '\0'}}, {"DATA", position_data(1.0f, 2.0f, 3.0f)}});
  fo4::test::end_group(out, persistent);
  for (const std::uint32_t form : {0x801u, 0x802u}) {
    const auto temporary = fo4::test::begin_group(out, label_of(0x900), 9);
    put_record(out, "REFR", 0, form,
               {{"NAME", std::string{'\x01', '\x08', '\0', '\0'}}, {"DATA", position_data(4.0f, 5.0f, 6.0f)}});
    fo4::test::end_group(out, temporary);
  }
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, sub);
  fo4::test::end_group(out, block);
  fo4::test::end_group(out, top);
  return out.bytes;
}
Bytes exterior_world(const ExteriorLayout& layout) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  const auto wrld_group = fo4::test::begin_group(out, "WRLD", 0);
  const auto wrld = fo4::test::begin_record(out, "WRLD", 0, 0x800, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"TestWorld\0", 10});
  fo4::test::end_record(out, wrld);
  const auto world_children = fo4::test::begin_group(out, label_of(0x800), 1);
  if (layout.persistent_cell) {
    put_record(out, "CELL", 0x400, 0x901, {{"DATA", std::string{'\x02', '\0'}}});
    if (layout.reference_in_persistent) put_reference_children(out, 0x901, layout);
  }
  const auto block = fo4::test::begin_group(out, label_of(0), 4);
  const auto subblock = fo4::test::begin_group(out, label_of(0), 5);
  if (layout.origin_cell) {
    Subrecords origin;
    if (layout.origin_data) origin.emplace_back("DATA", std::string{'\x02', '\0'});
    origin.emplace_back("XCLC", grid_data(0, 0));
    put_record(out, "CELL", 0, 0x902, origin);
    if (!layout.reference_in_persistent) put_reference_children(out, 0x902, layout);
  }
  if (layout.east_cell) {
    put_record(out, "CELL", 0, 0x903, {{"DATA", std::string{'\x02', '\0'}}, {"XCLC", grid_data(1, 0)}});
  }
  fo4::test::end_group(out, subblock);
  fo4::test::end_group(out, block);
  fo4::test::end_group(out, world_children);
  fo4::test::end_group(out, wrld_group);
  return out.bytes;
}
fo4::Plugin load_exterior(const ExteriorLayout& layout) {
  return fo4::read_plugin(exterior_world(layout), "Exterior.esp");
}
Bytes distant_lod_stat_plugin(std::uint32_t flags) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  const auto group = fo4::test::begin_group(out, "STAT", 0);
  put_record(out, "STAT", flags, 0x800, {{"EDID", std::string{"LodRock\0", 8}}});
  fo4::test::end_group(out, group);
  return out.bytes;
}
Bytes distant_lod_override_plugin(std::uint32_t flags) {
  fo4::test::ByteWriter out;
  write_header(out, {"Base.esm"});
  const auto group = fo4::test::begin_group(out, "STAT", 0);
  put_record(out, "STAT", flags, 0x800, {{"EDID", std::string{"LodRock\0", 8}}});
  fo4::test::end_group(out, group);
  return out.bytes;
}
}  // namespace
TEST(RecordFlags, InteriorPersistentChangeMovesReferenceBetweenBucketsAndRoundTrips) {
  auto plugin = load({});
  const auto ref = fo4::FormKey::parse("000800:Cells.esp");
  ASSERT_EQ(fo4::set_record_flags(plugin, ref, fo4::RecordFlags::persistent),
            fo4::RecordFlagStatus::changed);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cells.esp");
  const auto* persistent = parent_group(reread, ref);
  ASSERT_NE(persistent, nullptr);
  EXPECT_EQ(persistent->header.group_type,
            static_cast<std::int32_t>(fo4::GroupType::cell_persistent_children));
  const auto* children = find_group(reread, fo4::GroupType::cell_children, 0x900u);
  ASSERT_NE(children, nullptr);
  EXPECT_EQ(children->children.size(), 1u);
  const auto* moved = fo4::find_record(reread, ref);
  ASSERT_NE(moved, nullptr);
  EXPECT_TRUE(moved->header.flags.is_persistent());
  ASSERT_EQ(fo4::set_record_flags(plugin, ref, 0), fo4::RecordFlagStatus::changed);
  const auto back = fo4::read_plugin(fo4::write_plugin(plugin), "Cells.esp");
  const auto* temporary = parent_group(back, ref);
  ASSERT_NE(temporary, nullptr);
  EXPECT_EQ(temporary->header.group_type,
            static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children));
  const auto* back_children = find_group(back, fo4::GroupType::cell_children, 0x900u);
  ASSERT_NE(back_children, nullptr);
  EXPECT_EQ(back_children->children.size(), 1u);
  const auto* restored = fo4::find_record(back, ref);
  ASSERT_NE(restored, nullptr);
  EXPECT_FALSE(restored->header.flags.is_persistent());
}
TEST(RecordFlags, PersistentChangeOnInteriorNavmeshKeepsItsBucket) {
  CellPlugin layout;
  layout.ref_signature = "NAVM";
  layout.ref_subs = {{"NVER", std::string(4, '\0')}};
  auto plugin = load(layout);
  const auto navm = fo4::FormKey::parse("000800:Cells.esp");
  ASSERT_EQ(fo4::set_record_flags(plugin, navm, fo4::RecordFlags::persistent),
            fo4::RecordFlagStatus::changed);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cells.esp");
  const auto* bucket = parent_group(reread, navm);
  ASSERT_NE(bucket, nullptr);
  EXPECT_EQ(bucket->header.group_type,
            static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children));
  EXPECT_EQ(find_group(reread, fo4::GroupType::cell_persistent_children, 0x900u), nullptr);
  const auto* record = fo4::find_record(reread, navm);
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(record->header.flags.is_persistent());
}
TEST(RecordFlags, ChangingDeletedBitThroughSetRecordFlagsIsRefused) {
  auto plugin = load({});
  const auto ref = fo4::FormKey::parse("000800:Cells.esp");
  const auto before = fo4::write_plugin(plugin);
  const auto state = fo4::test::plugin_state(plugin);
  EXPECT_EQ(fo4::set_record_flags(plugin, ref,
                                  fo4::RecordFlags::deleted | fo4::RecordFlags::persistent),
            fo4::RecordFlagStatus::deleted_bit);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
  EXPECT_EQ(fo4::test::plugin_state(plugin), state);
}
TEST(RecordFlags, ExteriorPersistentSetMovesReferenceToWorldPersistentCell) {
  auto plugin = load_exterior({.persistent_cell = true});
  const auto ref = fo4::FormKey::parse("000910:Exterior.esp");
  const auto persistent_cell = fo4::FormKey::parse("000901:Exterior.esp");
  const auto origin = fo4::FormKey::parse("000902:Exterior.esp");
  ASSERT_EQ(fo4::set_record_flags(plugin, ref, fo4::RecordFlags::persistent),
            fo4::RecordFlagStatus::changed);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Exterior.esp");
  const auto refs = fo4::forms::placed_references_for_cell(reread, persistent_cell);
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_TRUE(refs[0].persistent);
  EXPECT_TRUE(fo4::forms::placed_references_for_cell(reread, origin).empty());
  EXPECT_EQ(find_group(reread, fo4::GroupType::cell_children, 0x00000902u), nullptr);
}
TEST(RecordFlags, ExteriorPersistentClearMovesReferenceToGridCellByPosition) {
  auto plugin = load_exterior({.persistent_cell = true,
                               .east_cell = true,
                               .reference_in_persistent = true,
                               .bucket = fo4::GroupType::cell_persistent_children,
                               .ref_flags = fo4::RecordFlags::persistent,
                               .x = 4106.0f,
                               .y = 20.0f});
  const auto ref = fo4::FormKey::parse("000910:Exterior.esp");
  ASSERT_EQ(fo4::set_record_flags(plugin, ref, 0), fo4::RecordFlagStatus::changed);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Exterior.esp");
  EXPECT_TRUE(fo4::forms::placed_references_for_cell(reread, fo4::FormKey::parse("000901:Exterior.esp")).empty());
  EXPECT_EQ(find_group(reread, fo4::GroupType::cell_children, 0x00000901u), nullptr);
  EXPECT_TRUE(fo4::forms::placed_references_for_cell(reread, fo4::FormKey::parse("000902:Exterior.esp")).empty());
  const auto refs = fo4::forms::placed_references_for_cell(reread, fo4::FormKey::parse("000903:Exterior.esp"));
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_FALSE(refs[0].persistent);
  EXPECT_FLOAT_EQ(refs[0].transform.x, 4106.0f);
}
TEST(RecordFlags, ExteriorPersistentClearWithoutGridCellRefusesWithoutChange) {
  auto plugin = load_exterior({.persistent_cell = true,
                               .reference_in_persistent = true,
                               .bucket = fo4::GroupType::cell_persistent_children,
                               .ref_flags = fo4::RecordFlags::persistent,
                               .x = 4106.0f,
                               .y = 20.0f});
  const auto ref = fo4::FormKey::parse("000910:Exterior.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::set_record_flags(plugin, ref, 0), fo4::RecordFlagStatus::target_cell_missing);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(RecordFlags, ExteriorPersistentSetWithoutPersistentCellRefusesWithoutChange) {
  auto plugin = load_exterior({});
  const auto ref = fo4::FormKey::parse("000910:Exterior.esp");
  const auto before = fo4::write_plugin(plugin);
  const auto state = fo4::test::plugin_state(plugin);
  EXPECT_EQ(fo4::set_record_flags(plugin, ref, fo4::RecordFlags::persistent),
            fo4::RecordFlagStatus::target_cell_missing);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
  EXPECT_EQ(fo4::test::plugin_state(plugin), state);
}
TEST(RecordFlags, ExteriorPersistentClearInsideGridCellMovesBucketInPlace) {
  auto plugin = load_exterior({.bucket = fo4::GroupType::cell_persistent_children,
                               .ref_flags = fo4::RecordFlags::persistent});
  const auto ref = fo4::FormKey::parse("000910:Exterior.esp");
  ASSERT_EQ(fo4::set_record_flags(plugin, ref, 0), fo4::RecordFlagStatus::changed);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Exterior.esp");
  const auto refs = fo4::forms::placed_references_for_cell(reread, fo4::FormKey::parse("000902:Exterior.esp"));
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_FALSE(refs[0].persistent);
  const auto* bucket = parent_group(reread, ref);
  ASSERT_NE(bucket, nullptr);
  EXPECT_EQ(bucket->header.group_type, static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children));
  EXPECT_NE(find_group(reread, fo4::GroupType::cell_children, 0x00000902u), nullptr);
}
TEST(RecordFlags, ExteriorVisibleWhenDistantToggleNeverMoves) {
  auto plugin = load_exterior({});
  const auto ref = fo4::FormKey::parse("000910:Exterior.esp");
  ASSERT_EQ(fo4::set_record_flags(plugin, ref, k_visible_when_distant), fo4::RecordFlagStatus::changed);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Exterior.esp");
  const auto refs = fo4::forms::placed_references_for_cell(reread, fo4::FormKey::parse("000902:Exterior.esp"));
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_FALSE(refs[0].persistent);
  EXPECT_NE(refs[0].record->header.flags.value() & k_visible_when_distant, 0u);
  const auto* bucket = parent_group(reread, ref);
  ASSERT_NE(bucket, nullptr);
  EXPECT_EQ(bucket->header.group_type, static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children));
}
TEST(RecordFlags, ExteriorPersistentClearRelocatesFromWrongGridCellTemporaryBucket) {
  auto plugin = load_exterior({.east_cell = true,
                               .ref_flags = fo4::RecordFlags::persistent,
                               .x = 4106.0f,
                               .y = 20.0f});
  const auto ref = fo4::FormKey::parse("000910:Exterior.esp");
  ASSERT_EQ(fo4::set_record_flags(plugin, ref, 0), fo4::RecordFlagStatus::changed);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Exterior.esp");
  EXPECT_TRUE(fo4::forms::placed_references_for_cell(reread, fo4::FormKey::parse("000902:Exterior.esp")).empty());
  EXPECT_EQ(find_group(reread, fo4::GroupType::cell_children, 0x00000902u), nullptr);
  const auto refs = fo4::forms::placed_references_for_cell(reread, fo4::FormKey::parse("000903:Exterior.esp"));
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_FALSE(refs[0].persistent);
  EXPECT_FLOAT_EQ(refs[0].transform.x, 4106.0f);
}
TEST(RecordFlags, ExteriorPersistentClearInTemporaryBucketOfSameCellStaysPut) {
  auto plugin = load_exterior({.ref_flags = fo4::RecordFlags::persistent});
  const auto ref = fo4::FormKey::parse("000910:Exterior.esp");
  ASSERT_EQ(fo4::set_record_flags(plugin, ref, 0), fo4::RecordFlagStatus::changed);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Exterior.esp");
  const auto refs = fo4::forms::placed_references_for_cell(reread, fo4::FormKey::parse("000902:Exterior.esp"));
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_FALSE(refs[0].persistent);
  const auto* bucket = parent_group(reread, ref);
  ASSERT_NE(bucket, nullptr);
  EXPECT_EQ(bucket->header.group_type, static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children));
}
TEST(RecordFlags, ExteriorPersistentSetInsideWorldPersistentCellMovesBucketInPlace) {
  auto plugin = load_exterior({.persistent_cell = true, .reference_in_persistent = true});
  const auto ref = fo4::FormKey::parse("000910:Exterior.esp");
  ASSERT_EQ(fo4::set_record_flags(plugin, ref, fo4::RecordFlags::persistent),
            fo4::RecordFlagStatus::changed);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Exterior.esp");
  const auto refs = fo4::forms::placed_references_for_cell(reread, fo4::FormKey::parse("000901:Exterior.esp"));
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_TRUE(refs[0].persistent);
  const auto* bucket = parent_group(reread, ref);
  ASSERT_NE(bucket, nullptr);
  EXPECT_EQ(bucket->header.group_type, static_cast<std::int32_t>(fo4::GroupType::cell_persistent_children));
  EXPECT_NE(find_group(reread, fo4::GroupType::cell_children, 0x00000901u), nullptr);
}
TEST(RecordFlags, ExteriorPersistentSetMovesOnlyEditedReferenceAndKeepsSourceBucket) {
  auto plugin = load_exterior({.persistent_cell = true, .second_reference = true});
  const auto ref = fo4::FormKey::parse("000910:Exterior.esp");
  const auto second = fo4::FormKey::parse("000911:Exterior.esp");
  ASSERT_EQ(fo4::set_record_flags(plugin, ref, fo4::RecordFlags::persistent),
            fo4::RecordFlagStatus::changed);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Exterior.esp");
  const auto origin_refs = fo4::forms::placed_references_for_cell(reread, fo4::FormKey::parse("000902:Exterior.esp"));
  ASSERT_EQ(origin_refs.size(), 1u);
  EXPECT_EQ(origin_refs[0].record->form_key, second);
  EXPECT_FALSE(origin_refs[0].persistent);
  const auto* bucket = parent_group(reread, second);
  ASSERT_NE(bucket, nullptr);
  EXPECT_EQ(bucket->header.group_type, static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children));
  const auto persistent_refs = fo4::forms::placed_references_for_cell(reread, fo4::FormKey::parse("000901:Exterior.esp"));
  ASSERT_EQ(persistent_refs.size(), 1u);
  EXPECT_EQ(persistent_refs[0].record->form_key, ref);
  EXPECT_TRUE(persistent_refs[0].persistent);
}
TEST(RecordFlags, ExteriorPersistentSetInCellWithoutDataMovesReferenceToPersistentBucket) {
  auto plugin = load_exterior({.persistent_cell = true, .origin_data = false});
  const auto ref = fo4::FormKey::parse("000910:Exterior.esp");
  ASSERT_EQ(fo4::set_record_flags(plugin, ref, fo4::RecordFlags::persistent),
            fo4::RecordFlagStatus::changed);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Exterior.esp");
  const auto* record = fo4::find_record(reread, ref);
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(record->header.flags.is_persistent());
  const auto* bucket = parent_group(reread, ref);
  ASSERT_NE(bucket, nullptr);
  EXPECT_EQ(bucket->header.group_type, static_cast<std::int32_t>(fo4::GroupType::cell_persistent_children));
  EXPECT_NE(find_group(reread, fo4::GroupType::cell_children, 0x00000901u), nullptr);
}
TEST(RecordFlags, ExteriorPersistentSetInCellWithoutDataAndWithoutPersistentCellRefusesWithoutChange) {
  auto plugin = load_exterior({.origin_data = false});
  const auto ref = fo4::FormKey::parse("000910:Exterior.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::set_record_flags(plugin, ref, fo4::RecordFlags::persistent),
            fo4::RecordFlagStatus::target_cell_missing);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(RecordFlags, ExteriorPersistentSetInTypeEightBucketOfGridCellStaysPut) {
  auto plugin = load_exterior({.bucket = fo4::GroupType::cell_persistent_children});
  const auto ref = fo4::FormKey::parse("000910:Exterior.esp");
  ASSERT_EQ(fo4::set_record_flags(plugin, ref, fo4::RecordFlags::persistent),
            fo4::RecordFlagStatus::changed);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Exterior.esp");
  const auto* record = fo4::find_record(reread, ref);
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(record->header.flags.is_persistent());
  const auto* bucket = parent_group(reread, ref);
  ASSERT_NE(bucket, nullptr);
  EXPECT_EQ(bucket->header.group_type, static_cast<std::int32_t>(fo4::GroupType::cell_persistent_children));
  const auto refs = fo4::forms::placed_references_for_cell(reread, fo4::FormKey::parse("000902:Exterior.esp"));
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_TRUE(refs[0].persistent);
  EXPECT_TRUE(fo4::forms::placed_references_for_cell(reread, fo4::FormKey::parse("000901:Exterior.esp")).empty());
}
TEST(RecordFlags, InteriorRelocationThatFailsLeavesPluginUnchanged) {
  auto plugin = fo4::read_plugin(interior_with_two_temporary_buckets(), "Interior.esp");
  const auto ref = fo4::FormKey::parse("000800:Interior.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW(fo4::set_record_flags(plugin, ref, 0), fo4::forms::PlacedReferenceError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
  const auto* record = fo4::find_record(plugin, ref);
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(record->header.flags.is_persistent());
}
TEST(RecordFlags, NonTes4RecordDropsMasterBitAndKeepsCompressed) {
  auto plugin = load(CellPlugin{.ref_flags = fo4::RecordFlags::master | fo4::RecordFlags::compressed});
  const auto ref = fo4::FormKey::parse("000800:Cells.esp");
  ASSERT_EQ(fo4::set_record_flags(plugin, ref,
                                  fo4::RecordFlags::master | fo4::RecordFlags::persistent),
            fo4::RecordFlagStatus::changed);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cells.esp");
  const auto* record = fo4::find_record(reread, ref);
  ASSERT_NE(record, nullptr);
  EXPECT_FALSE(record->header.flags.is_master());
  EXPECT_TRUE(record->header.flags.is_compressed());
  EXPECT_TRUE(record->header.flags.is_persistent());
  const auto* bucket = parent_group(reread, ref);
  ASSERT_NE(bucket, nullptr);
  EXPECT_EQ(bucket->header.group_type,
            static_cast<std::int32_t>(fo4::GroupType::cell_persistent_children));
}
TEST(RecordFlags, PersistentChangeIsIgnoredOnDeletedRecord) {
  auto plugin = load(CellPlugin{.ref_flags = fo4::RecordFlags::deleted});
  const auto ref = fo4::FormKey::parse("000800:Cells.esp");
  EXPECT_EQ(fo4::set_record_flags(plugin, ref,
                                  fo4::RecordFlags::deleted | fo4::RecordFlags::persistent),
            fo4::RecordFlagStatus::unchanged);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cells.esp");
  const auto* record = fo4::find_record(reread, ref);
  ASSERT_NE(record, nullptr);
  EXPECT_FALSE(record->header.flags.is_persistent());
  const auto* bucket = parent_group(reread, ref);
  ASSERT_NE(bucket, nullptr);
  EXPECT_EQ(bucket->header.group_type,
            static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children));
}
TEST(RecordFlags, SchemaFlagWriteSetsDistantLodAndKeepsTheGuardBits) {
  constexpr fo4::RecordFlags::value_type k_has_distant_lod = 0x00008000;
  const fo4::RecordFlags::value_type guard_bits =
      fo4::RecordFlags::compressed | fo4::RecordFlags::partial_form;
  auto plugin = fo4::read_plugin(distant_lod_stat_plugin(guard_bits), "Stat.esp");
  const auto key = fo4::FormKey::parse("000800:Stat.esp");
  ASSERT_EQ(fo4::write_record_flag(plugin, key, "STAT\\HasDistantLOD", true),
            fo4::RecordFlagWriteStatus::changed);
  const auto* stat = fo4::find_record(plugin, key);
  ASSERT_NE(stat, nullptr);
  EXPECT_EQ(fo4::schema::record_flag_value(*stat, "STAT\\HasDistantLOD"), true);
  EXPECT_EQ(stat->header.flags.value() & k_has_distant_lod, k_has_distant_lod);
  EXPECT_EQ(stat->header.flags.value() & guard_bits, guard_bits);
  EXPECT_EQ(fo4::write_record_flag(plugin, key, "STAT\\HasDistantLOD", true),
            fo4::RecordFlagWriteStatus::unchanged);
  const auto before = plugin_state(plugin);
  EXPECT_EQ(fo4::write_record_flag(plugin, key, "SCOL\\HasDistantLOD", true),
            fo4::RecordFlagWriteStatus::signature_mismatch);
  EXPECT_EQ(fo4::write_record_flag(plugin, key, "STAT\\HasTreeLOD", true),
            fo4::RecordFlagWriteStatus::unknown_flag);
  EXPECT_EQ(fo4::write_record_flag(plugin, fo4::FormKey::parse("0008FF:Stat.esp"),
                                   "STAT\\HasDistantLOD", true),
            fo4::RecordFlagWriteStatus::record_missing);
  EXPECT_EQ(plugin_state(plugin), before);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Stat.esp");
  const auto* saved = fo4::find_record(reread, key);
  ASSERT_NE(saved, nullptr);
  EXPECT_TRUE(saved->header.flags.is_compressed());
  EXPECT_EQ(saved->header.flags.value() & guard_bits, guard_bits);
  EXPECT_EQ(fo4::schema::record_flag_value(*saved, "STAT\\HasDistantLOD"), true);
  ASSERT_NE(subrecord_named(*saved, "EDID"), nullptr);
  ASSERT_EQ(fo4::write_record_flag(plugin, key, "STAT\\HasDistantLOD", false),
            fo4::RecordFlagWriteStatus::changed);
  const auto* cleared = fo4::find_record(plugin, key);
  ASSERT_NE(cleared, nullptr);
  EXPECT_EQ(fo4::schema::record_flag_value(*cleared, "STAT\\HasDistantLOD"), false);
  EXPECT_EQ(cleared->header.flags.value() & guard_bits, guard_bits);
}
TEST(RecordFlags, ClearingDistantLodOnMasterIndexedOverrideSurvivesSaveAndReload) {
  constexpr fo4::RecordFlags::value_type k_has_distant_lod = 0x00008000;
  const fo4::RecordFlags::value_type guard_bits =
      fo4::RecordFlags::compressed | fo4::RecordFlags::partial_form;
  auto plugin = fo4::read_plugin(distant_lod_override_plugin(guard_bits | k_has_distant_lod),
                                 "Patch.esp");
  const auto key = fo4::FormKey::parse("000800:Base.esm");
  const auto* override_record = fo4::find_record(plugin, key);
  ASSERT_NE(override_record, nullptr);
  ASSERT_TRUE(override_record->header.flags.is_compressed());
  ASSERT_EQ(fo4::schema::record_flag_value(*override_record, "STAT\\HasDistantLOD"), true);
  ASSERT_EQ(fo4::write_record_flag(plugin, key, "STAT\\HasDistantLOD", false),
            fo4::RecordFlagWriteStatus::changed);
  const auto* cleared = fo4::find_record(plugin, key);
  ASSERT_NE(cleared, nullptr);
  EXPECT_EQ(fo4::schema::record_flag_value(*cleared, "STAT\\HasDistantLOD"), false);
  EXPECT_EQ(cleared->header.flags.value() & k_has_distant_lod, 0u);
  EXPECT_EQ(cleared->header.flags.value() & guard_bits, guard_bits);
  const auto before = plugin_state(plugin);
  EXPECT_EQ(fo4::write_record_flag(plugin, key, "STAT\\HasDistantLOD", false),
            fo4::RecordFlagWriteStatus::unchanged);
  EXPECT_EQ(plugin_state(plugin), before);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* saved = fo4::find_record(reread, key);
  ASSERT_NE(saved, nullptr);
  EXPECT_EQ(fo4::schema::record_flag_value(*saved, "STAT\\HasDistantLOD"), false);
  EXPECT_EQ(saved->header.flags.value() & k_has_distant_lod, 0u);
  EXPECT_EQ(saved->header.flags.value() & guard_bits, guard_bits);
  EXPECT_TRUE(saved->header.flags.is_compressed());
  const auto* edid = subrecord_named(*saved, "EDID");
  ASSERT_NE(edid, nullptr);
  EXPECT_EQ(as_text(edid->data), std::string("LodRock\0", 8));
}
TEST(RecordFlags, CExportsSetAndReadOneSchemaFlagAndRefuseWithoutWriting) {
  constexpr fo4::RecordFlags::value_type k_has_distant_lod = 0x00008000;
  const auto root = std::filesystem::temp_directory_path() /
      ("radicle_record_flag_capi_" +
       std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(root);
  struct Cleanup {
    std::filesystem::path root;
    radicle_plugin* plugin{nullptr};
    ~Cleanup() {
      radicle_plugin_destroy(plugin);
      std::error_code error;
      std::filesystem::remove_all(root, error);
    }
  } owned{root};
  const auto path = root / "Stat.esp";
  {
    const auto bytes = distant_lod_stat_plugin(fo4::RecordFlags::partial_form);
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()),
                 static_cast<std::streamsize>(bytes.size()));
  }
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &owned.plugin), RADICLE_STATUS_OK)
      << radicle_last_error();
  auto* plugin = owned.plugin;
  const radicle_form_key key{"Stat.esp", 0x800};
  const auto saved_bytes = [&] {
    uint8_t* data = nullptr;
    size_t size = 0;
    EXPECT_EQ(radicle_plugin_write_bytes(plugin, &data, &size), RADICLE_STATUS_OK);
    std::vector<uint8_t> copy(data, data + size);
    radicle_free_bytes(data);
    return copy;
  };
  const auto before = saved_bytes();
  int32_t value = 7;
  ASSERT_EQ(radicle_plugin_get_record_flag(plugin, key, "STAT\\HasDistantLOD", &value),
            RADICLE_STATUS_OK);
  EXPECT_EQ(value, 0);
  int32_t changed = 7;
  EXPECT_EQ(radicle_plugin_set_record_flag(nullptr, key, "STAT\\HasDistantLOD", 1, &changed),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(changed, 0);
  EXPECT_EQ(radicle_plugin_set_record_flag(plugin, key, nullptr, 1, &changed),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_flag(plugin, key, "STAT\\HasDistantLOD", 2, &changed),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_flag(plugin, key, "STAT\\HasTreeLOD", 1, &changed),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_flag(plugin, key, "SCOL\\HasDistantLOD", 1, &changed),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_flag(plugin, radicle_form_key{"Stat.esp", 0x8FF},
                                           "STAT\\HasDistantLOD", 1, &changed),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(changed, 0);
  EXPECT_EQ(radicle_plugin_get_record_flag(plugin, key, "SCOL\\HasDistantLOD", &value),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_get_record_flag(plugin, key, "STAT\\HasDistantLOD", nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_get_record_flag(plugin, radicle_form_key{"Stat.esp", 0x8FF},
                                           "STAT\\HasDistantLOD", &value),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(saved_bytes(), before);
  ASSERT_EQ(radicle_plugin_set_record_flag(plugin, key, "STAT\\HasDistantLOD", 1, &changed),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(changed, 1);
  ASSERT_EQ(radicle_plugin_get_record_flag(plugin, key, "STAT\\HasDistantLOD", &value),
            RADICLE_STATUS_OK);
  EXPECT_EQ(value, 1);
  EXPECT_EQ(radicle_plugin_set_record_flag(plugin, key, "STAT\\HasDistantLOD", 1, &changed),
            RADICLE_STATUS_OK);
  EXPECT_EQ(changed, 0);
  EXPECT_EQ(radicle_plugin_set_record_flag(plugin, key, "STAT\\HasDistantLOD", 1, nullptr),
            RADICLE_STATUS_OK);
  const auto output = root / "StatOut.esp";
  ASSERT_EQ(radicle_plugin_write_file(plugin, output.string().c_str()), RADICLE_STATUS_OK);
  const auto reread = fo4::read_plugin_file(output);
  const auto* saved = fo4::find_record(reread, fo4::FormKey::parse("000800:StatOut.esp"));
  ASSERT_NE(saved, nullptr);
  EXPECT_EQ(saved->header.flags.value(), fo4::RecordFlags::partial_form | k_has_distant_lod);
}
}  // namespace sec_test_record_flags
namespace sec_test_scalar {
namespace {
constexpr auto k_refr = fo4::Signature::from_string("REFR");
constexpr auto k_misc = fo4::Signature::from_string("MISC");
constexpr auto k_xhlt = fo4::Signature::from_string("XHLT");
constexpr auto k_xscl = fo4::Signature::from_string("XSCL");
std::optional<fo4::schema::ScalarDescriptor> record_scalar(std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(path);
  if (!field) return std::nullopt;
  return field->scalar;
}
}
TEST(ScalarSchema, GeneratedRefrFieldsAreRecordQualified) {
  const auto health = fo4::schema::scalar_field_descriptor("REFR\\HealthPercent");
  ASSERT_TRUE(health.has_value());
  EXPECT_EQ(health->record, k_refr);
  EXPECT_EQ(health->path, "REFR\\HealthPercent");
  EXPECT_EQ(health->scalar.subrecord, k_xhlt);
  EXPECT_FALSE(health->can_insert);
  const auto scale = fo4::schema::scalar_field_descriptor("REFR\\Scale");
  ASSERT_TRUE(scale.has_value());
  EXPECT_EQ(scale->record, k_refr);
  EXPECT_EQ(scale->path, "REFR\\Scale");
  EXPECT_EQ(scale->scalar.subrecord, k_xscl);
  EXPECT_FALSE(scale->can_insert);
  const auto exact = fo4::schema::scalar_field_descriptor(k_refr, "REFR\\HealthPercent");
  ASSERT_TRUE(exact.has_value());
  EXPECT_EQ(exact->record, k_refr);
  EXPECT_FALSE(fo4::schema::scalar_field_descriptor(k_misc, "REFR\\HealthPercent").has_value());
  EXPECT_FALSE(fo4::schema::scalar_field_descriptor(k_misc, "REFR\\Scale").has_value());
  const auto fields = fo4::schema::scalar_fields(k_refr);
  ASSERT_EQ(fields.size(), 118u);
  const auto has = [&fields](std::string_view path) {
    return std::any_of(fields.begin(), fields.end(), [path](const auto& field) { return field.path == path; });
  };
  EXPECT_TRUE(has("REFR\\HealthPercent"));
  EXPECT_TRUE(has("REFR\\Scale"));
}
TEST(ScalarSchema, XhltIsU32HumanPercent) {
  const auto descriptor = record_scalar("REFR\\HealthPercent");
  ASSERT_TRUE(descriptor.has_value());
  EXPECT_EQ(descriptor->storage, fo4::schema::ScalarStorage::u32);
  EXPECT_EQ(descriptor->presentation, fo4::schema::ScalarPresentation::percent_0_100);
  EXPECT_EQ(descriptor->minimum, 0.0);
  EXPECT_EQ(descriptor->maximum, 100.0);
}
TEST(ScalarSchema, XhltWritesPercentagePointsDirectlyAsLittleEndianU32) {
  const auto descriptor = record_scalar("REFR\\HealthPercent");
  ASSERT_TRUE(descriptor.has_value());
  EXPECT_EQ(fo4::schema::encode_scalar("0", *descriptor),
            (std::vector<std::byte>{std::byte{0}, std::byte{0}, std::byte{0}, std::byte{0}}));
  EXPECT_EQ(fo4::schema::encode_scalar("50", *descriptor),
            (std::vector<std::byte>{std::byte{50}, std::byte{0}, std::byte{0}, std::byte{0}}));
  EXPECT_EQ(fo4::schema::encode_scalar("100", *descriptor),
            (std::vector<std::byte>{std::byte{100}, std::byte{0}, std::byte{0}, std::byte{0}}));
}
TEST(ScalarSchema, XhltRejectsFractionsNegativesAndOverOneHundred) {
  const auto descriptor = record_scalar("REFR\\HealthPercent");
  ASSERT_TRUE(descriptor.has_value());
  EXPECT_THROW(fo4::schema::encode_scalar("50.5", *descriptor), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::schema::encode_scalar("-1", *descriptor), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::schema::encode_scalar("101", *descriptor), fo4::schema::ScalarError);
}
TEST(ScalarSchema, XsclIsF32ScaleLimitedToZeroThroughTenOnWrite) {
  const auto descriptor = record_scalar("REFR\\Scale");
  ASSERT_TRUE(descriptor.has_value());
  EXPECT_EQ(descriptor->storage, fo4::schema::ScalarStorage::f32);
  EXPECT_EQ(descriptor->presentation, fo4::schema::ScalarPresentation::identity);
  EXPECT_EQ(descriptor->minimum, 0.0);
  EXPECT_EQ(descriptor->maximum, 10.0);
  EXPECT_EQ(fo4::schema::encode_scalar("1.25", *descriptor),
            (std::vector<std::byte>{
                std::byte{0x00}, std::byte{0x00}, std::byte{0xA0}, std::byte{0x3F}}));
  EXPECT_THROW(fo4::schema::encode_scalar("-0.01", *descriptor), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::schema::encode_scalar("10.01", *descriptor), fo4::schema::ScalarError);
}
TEST(ScalarSchema, ExistingOutOfRangeValuesRemainReadable) {
  const auto health = record_scalar("REFR\\HealthPercent");
  ASSERT_TRUE(health.has_value());
  const std::array<std::byte, 4> raw_health{
      std::byte{0x96}, std::byte{0}, std::byte{0}, std::byte{0}};
  EXPECT_EQ(fo4::schema::decode_scalar(raw_health, *health), "150");
  const auto scale = record_scalar("REFR\\Scale");
  ASSERT_TRUE(scale.has_value());
  const std::array<std::byte, 4> raw_scale{
      std::byte{0x00}, std::byte{0x00}, std::byte{0x40}, std::byte{0x41}};
  EXPECT_EQ(fo4::schema::decode_scalar(raw_scale, *scale), "12");
}
TEST(ScalarSchema, WeaponDnamFieldsUseTheirPayloadAndEnumBounds) {
  const auto speed = fo4::schema::scalar_field_descriptor("WEAP\\Speed");
  ASSERT_TRUE(speed.has_value());
  EXPECT_EQ(speed->scalar.subrecord, fo4::Signature::from_string("DNAM"));
  EXPECT_EQ(speed->scalar.offset, 4u);
  EXPECT_EQ(speed->scalar.payload_size, 132u);
  EXPECT_EQ(speed->scalar.storage, fo4::schema::ScalarStorage::f32);
  const auto on_hit = fo4::schema::scalar_field_descriptor("WEAP\\OnHit");
  ASSERT_TRUE(on_hit.has_value());
  EXPECT_EQ(on_hit->scalar.offset, 36u);
  EXPECT_EQ(on_hit->scalar.maximum, 3.0);
  const auto stagger = fo4::schema::scalar_field_descriptor("WEAP\\Stagger");
  ASSERT_TRUE(stagger.has_value());
  EXPECT_EQ(stagger->scalar.offset, 124u);
  EXPECT_EQ(stagger->scalar.maximum, 4.0);
  const auto melee = fo4::schema::scalar_field_descriptor("WEAP\\MeleeSpeed");
  ASSERT_TRUE(melee.has_value());
  EXPECT_FALSE(melee->scalar.embedded);
  EXPECT_EQ(melee->scalar.subrecord, fo4::Signature::from_string("MASE"));
  EXPECT_EQ(melee->scalar.maximum, 4.0);
  const auto fields = fo4::schema::scalar_fields(fo4::Signature::from_string("WEAP"));
  EXPECT_EQ(fields.size(), 108u);
}
TEST(ScalarSchema, EnumRowExposesItsXEditNames) {
  const auto stagger = fo4::schema::scalar_field_descriptor("WEAP\\Stagger");
  ASSERT_TRUE(stagger.has_value());
  const auto& scalar = stagger->scalar;
  EXPECT_EQ(scalar.presentation, fo4::schema::ScalarPresentation::enumeration);
  ASSERT_EQ(scalar.names.size(), 5u);
  EXPECT_EQ(scalar.names[0].value, 0);
  EXPECT_EQ(scalar.names[0].name, "None");
  EXPECT_EQ(scalar.names[4].value, 4);
  EXPECT_EQ(scalar.names[4].name, "Extra Large");
  const auto large = fo4::schema::scalar_value_name(scalar, 3);
  ASSERT_TRUE(large.has_value());
  EXPECT_EQ(*large, "Large");
  EXPECT_FALSE(fo4::schema::scalar_value_name(scalar, 5).has_value());
  const auto small_value = fo4::schema::scalar_name_value(scalar, "Small");
  ASSERT_TRUE(small_value.has_value());
  EXPECT_EQ(*small_value, 1);
  EXPECT_FALSE(fo4::schema::scalar_name_value(scalar, "small").has_value());
}
TEST(ScalarSchema, FlagsRowExposesOneMaskPerNamedBit) {
  const auto flags = fo4::schema::scalar_field_descriptor("FACT\\Flags");
  ASSERT_TRUE(flags.has_value());
  const auto& scalar = flags->scalar;
  EXPECT_EQ(scalar.presentation, fo4::schema::ScalarPresentation::flags);
  ASSERT_EQ(scalar.names.size(), 17u);
  EXPECT_EQ(scalar.names[0].value, std::int64_t{1});
  EXPECT_EQ(scalar.names[0].name, "Hidden From NPC");
  EXPECT_EQ(scalar.names[16].value, std::int64_t{1} << 16);
  EXPECT_EQ(scalar.names[16].name, "Ignore Crimes: Werewolf (unused)");
  const auto vendor = fo4::schema::scalar_name_value(scalar, "Vendor");
  ASSERT_TRUE(vendor.has_value());
  EXPECT_EQ(*vendor, std::int64_t{1} << 14);
  const auto track = fo4::schema::scalar_value_name(scalar, std::int64_t{1} << 6);
  ASSERT_TRUE(track.has_value());
  EXPECT_EQ(*track, "Track Crime");
  EXPECT_FALSE(fo4::schema::scalar_value_name(scalar, 3).has_value());
  EXPECT_FALSE(fo4::schema::scalar_value_name(scalar, std::int64_t{1} << 17).has_value());
}
TEST(ScalarSchema, EmbeddedFlagsRowKeepsItsRawU16Encoding) {
  const auto templates = fo4::schema::scalar_field_descriptor("NPC_\\TemplateFlags");
  ASSERT_TRUE(templates.has_value());
  const auto& scalar = templates->scalar;
  EXPECT_EQ(scalar.presentation, fo4::schema::ScalarPresentation::flags);
  EXPECT_EQ(scalar.storage, fo4::schema::ScalarStorage::u16);
  EXPECT_EQ(scalar.offset, 14u);
  ASSERT_EQ(scalar.names.size(), 13u);
  EXPECT_EQ(scalar.names[12].value, std::int64_t{1} << 12);
  EXPECT_EQ(scalar.names[12].name, "Keywords");
  const std::array<std::byte, 2> raw{std::byte{0x01}, std::byte{0x10}};
  EXPECT_EQ(fo4::schema::decode_scalar(raw, scalar), "4097");
  EXPECT_EQ(fo4::schema::encode_scalar("4097", scalar),
            (std::vector<std::byte>{std::byte{0x01}, std::byte{0x10}}));
}
TEST(ScalarSchema, OnlyEnumAndFlagsRowsCarryNames) {
  for (const std::string_view record : {"FACT", "NPC_", "WEAP", "REFR"}) {
    const auto fields = fo4::schema::scalar_fields(fo4::Signature::from_string(record));
    ASSERT_FALSE(fields.empty()) << record;
    for (const auto& field : fields) {
      const auto presentation = field.scalar.presentation;
      const bool named = presentation == fo4::schema::ScalarPresentation::enumeration ||
                         presentation == fo4::schema::ScalarPresentation::flags;
      EXPECT_EQ(!field.scalar.names.empty(), named) << field.path;
    }
  }
}
TEST(ScalarSchema, WrongBinaryWidthFailsClosed) {
  const auto health = record_scalar("REFR\\HealthPercent");
  ASSERT_TRUE(health.has_value());
  const std::array<std::byte, 2> raw{std::byte{50}, std::byte{0}};
  EXPECT_THROW(fo4::schema::decode_scalar(raw, *health), fo4::schema::ScalarError);
  const auto scale = record_scalar("REFR\\Scale");
  ASSERT_TRUE(scale.has_value());
  EXPECT_THROW(fo4::schema::decode_scalar(raw, *scale), fo4::schema::ScalarError);
}
}  // namespace sec_test_scalar
