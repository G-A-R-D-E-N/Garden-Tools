#include "core_test_common.hpp"
#include "fo4/plugin/maintenance.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/form_links.hpp"

#include <algorithm>
#include <cstdint>
#include <string_view>
#include <vector>

namespace sec_test_child_grup_renumber {
namespace {

void write_tes4(fo4::test::ByteWriter& out, std::uint32_t record_count, std::uint32_t next_form_id) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(record_count);
  hedr.u32(next_form_id);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
}

std::size_t begin_u32_group(fo4::test::ByteWriter& out, std::uint32_t label, std::int32_t type) {
  const auto pos = fo4::test::begin_group(out, std::string_view{"\0\0\0\0", 4}, type);
  out.patch_u32(pos + 8, label);
  return pos;
}

void write_u32_sub(fo4::test::ByteWriter& out, std::string_view sig, std::uint32_t value) {
  fo4::test::ByteWriter data;
  data.u32(value);
  fo4::test::write_subrecord(out, sig, data.bytes);
}

void write_xesp_sub(fo4::test::ByteWriter& out, std::uint32_t parent_ref) {
  fo4::test::ByteWriter data;
  data.u32(parent_ref);
  data.u32(0);
  fo4::test::write_subrecord(out, "XESP", data.bytes);
}

const fo4::Group* find_group(const fo4::Plugin& plugin, std::int32_t type, std::uint32_t label) {
  const fo4::Group* found = nullptr;
  fo4::visit_groups(plugin, [&](const fo4::Group& group) {
    if (found == nullptr && group.header.group_type == type && group.header.label_as_u32() == label) {
      found = &group;
    }
  });
  return found;
}

bool has_link(const fo4::Plugin& plugin, const fo4::FormKey& from, std::string_view sub, const fo4::FormKey& to) {
  const auto links = fo4::collect_form_links(plugin);
  return std::any_of(links.begin(), links.end(), [&](const fo4::FormLinkHit& hit) {
    return hit.record == from && hit.subrecord.to_string() == sub && hit.key == to;
  });
}

fo4::FormKey k(std::uint32_t local) {
  static const auto owner = fo4::FormKey::parse("000001:Child.esp").owner();
  return fo4::FormKey{owner, fo4::LocalFormId{local}};
}

}  // namespace

TEST(ChildGrupRenumber, InteriorCellCompactionRelocatesBlockSubblockAndUpdatesPersistentTempChildren) {
  fo4::test::ByteWriter out;
  write_tes4(out, 4, 0x9004);

  const auto stat_top = fo4::test::begin_group(out, "STAT", 0);
  const auto stat = fo4::test::begin_record(out, "STAT", 0, 0x9000);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"BaseStat\0", 9});
  fo4::test::end_record(out, stat);
  fo4::test::end_group(out, stat_top);

  const std::uint32_t cell_id = 0x9001;
  const auto cell_top = fo4::test::begin_group(out, "CELL", 0);
  const auto block = begin_u32_group(out, cell_id % 10u, 2);
  const auto subblock = begin_u32_group(out, (cell_id / 10u) % 10u, 3);
  const auto cell = fo4::test::begin_record(out, "CELL", 0, cell_id);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"IntCell\0", 8});
  fo4::test::end_record(out, cell);

  const auto cell_children = begin_u32_group(out, cell_id, 6);
  const auto persistent = begin_u32_group(out, cell_id, 8);
  const auto p_ref = fo4::test::begin_record(out, "REFR", 0x00000400, 0x9002);
  write_u32_sub(out, "NAME", 0x9000);
  fo4::test::end_record(out, p_ref);
  fo4::test::end_group(out, persistent);

  const auto temporary = begin_u32_group(out, cell_id, 9);
  const auto t_ref = fo4::test::begin_record(out, "REFR", 0, 0x9003);
  write_u32_sub(out, "NAME", 0x9000);
  write_xesp_sub(out, 0x9002);
  fo4::test::end_record(out, t_ref);
  fo4::test::end_group(out, temporary);

  fo4::test::end_group(out, cell_children);
  fo4::test::end_group(out, subblock);
  fo4::test::end_group(out, block);
  fo4::test::end_group(out, cell_top);

  auto plugin = fo4::read_plugin(out.bytes, "Child.esp");
  const auto result = fo4::compact_to_esl(plugin);
  ASSERT_EQ(result.status, fo4::EslCompactionStatus::compacted);
  EXPECT_EQ(result.remapped, 4u);
  EXPECT_EQ(result.next_form_id, 0x804u);

  const auto reloaded = fo4::read_plugin(fo4::write_plugin(plugin), "Child.esp");
  ASSERT_NE(fo4::find_record(reloaded, k(0x800)), nullptr);  // STAT
  ASSERT_NE(fo4::find_record(reloaded, k(0x801)), nullptr);  // CELL
  ASSERT_NE(fo4::find_record(reloaded, k(0x802)), nullptr);  // persistent REFR
  ASSERT_NE(fo4::find_record(reloaded, k(0x803)), nullptr);  // temporary REFR
  EXPECT_EQ(fo4::find_record(reloaded, k(0x9001)), nullptr);

  // Verify interior CELL was relocated to block (0x801 % 10) and subblock ((0x801 / 10) % 10).
  const auto* new_block = find_group(reloaded, 2, 0x801u % 10u);
  ASSERT_NE(new_block, nullptr);
  const auto* new_subblock = find_group(reloaded, 3, (0x801u / 10u) % 10u);
  ASSERT_NE(new_subblock, nullptr);
  EXPECT_EQ(find_group(reloaded, 2, cell_id % 10u), nullptr);

  // Verify all CELL child GRUP labels were rewritten to 0x801.
  EXPECT_NE(find_group(reloaded, 6, 0x801u), nullptr);
  EXPECT_NE(find_group(reloaded, 8, 0x801u), nullptr);
  EXPECT_NE(find_group(reloaded, 9, 0x801u), nullptr);

  // Verify FormID references updated across top-level and nested children.
  EXPECT_TRUE(has_link(reloaded, k(0x802), "NAME", k(0x800)));
  EXPECT_TRUE(has_link(reloaded, k(0x803), "NAME", k(0x800)));
  EXPECT_TRUE(has_link(reloaded, k(0x803), "XESP", k(0x802)));
}

TEST(ChildGrupRenumber, WrldPersistentAndExteriorBlockSubblockChildrenCompactCleanly) {
  fo4::test::ByteWriter out;
  write_tes4(out, 5, 0x9005);

  const auto wrld_top = fo4::test::begin_group(out, "WRLD", 0);
  const auto wrld = fo4::test::begin_record(out, "WRLD", 0, 0x9000);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"MyWorld\0", 8});
  fo4::test::end_record(out, wrld);

  const auto world_children = begin_u32_group(out, 0x9000, 1);
  const auto p_cell = fo4::test::begin_record(out, "CELL", 0, 0x9001);
  fo4::test::end_record(out, p_cell);
  const auto p_cell_children = begin_u32_group(out, 0x9001, 6);
  const auto p_group = begin_u32_group(out, 0x9001, 8);
  const auto p_ref = fo4::test::begin_record(out, "REFR", 0x00000400, 0x9002);
  fo4::test::end_record(out, p_ref);
  fo4::test::end_group(out, p_group);
  fo4::test::end_group(out, p_cell_children);

  const std::uint32_t ext_grid = 0x00010002u;
  const auto ext_block = begin_u32_group(out, ext_grid, 4);
  const auto ext_subblock = begin_u32_group(out, ext_grid, 5);
  const auto e_cell = fo4::test::begin_record(out, "CELL", 0, 0x9003);
  fo4::test::end_record(out, e_cell);
  const auto e_cell_children = begin_u32_group(out, 0x9003, 6);
  const auto e_temp = begin_u32_group(out, 0x9003, 9);
  const auto e_ref = fo4::test::begin_record(out, "REFR", 0, 0x9004);
  write_xesp_sub(out, 0x9002);
  fo4::test::end_record(out, e_ref);
  fo4::test::end_group(out, e_temp);
  fo4::test::end_group(out, e_cell_children);
  fo4::test::end_group(out, ext_subblock);
  fo4::test::end_group(out, ext_block);
  fo4::test::end_group(out, world_children);
  fo4::test::end_group(out, wrld_top);

  auto plugin = fo4::read_plugin(out.bytes, "Child.esp");
  const auto result = fo4::compact_to_esl(plugin);
  ASSERT_EQ(result.status, fo4::EslCompactionStatus::compacted);
  EXPECT_EQ(result.remapped, 5u);

  const auto reloaded = fo4::read_plugin(fo4::write_plugin(plugin), "Child.esp");
  EXPECT_NE(find_group(reloaded, 1, 0x800u), nullptr);
  EXPECT_NE(find_group(reloaded, 6, 0x801u), nullptr);
  EXPECT_NE(find_group(reloaded, 8, 0x801u), nullptr);
  EXPECT_NE(find_group(reloaded, 4, ext_grid), nullptr);
  EXPECT_NE(find_group(reloaded, 5, ext_grid), nullptr);
  EXPECT_NE(find_group(reloaded, 6, 0x803u), nullptr);
  EXPECT_NE(find_group(reloaded, 9, 0x803u), nullptr);
  EXPECT_TRUE(has_link(reloaded, k(0x804), "XESP", k(0x802)));
}

TEST(ChildGrupRenumber, DialInfoAndQustQuestChildrenCompactAndUpdateLinks) {
  fo4::test::ByteWriter out;
  write_tes4(out, 4, 0x9004);

  const auto qust_top = fo4::test::begin_group(out, "QUST", 0);
  const auto qust = fo4::test::begin_record(out, "QUST", 0, 0x9000);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"MyQuest\0", 8});
  fo4::test::end_record(out, qust);

  const auto quest_children = begin_u32_group(out, 0x9000, 10);
  const auto dial = fo4::test::begin_record(out, "DIAL", 0, 0x9001);
  write_u32_sub(out, "QNAM", 0x9000);
  fo4::test::end_record(out, dial);

  const auto topic_children = begin_u32_group(out, 0x9001, 7);
  const auto info1 = fo4::test::begin_record(out, "INFO", 0, 0x9002);
  fo4::test::end_record(out, info1);
  const auto info2 = fo4::test::begin_record(out, "INFO", 0, 0x9003);
  write_u32_sub(out, "PNAM", 0x9002);
  fo4::test::end_record(out, info2);
  fo4::test::end_group(out, topic_children);
  fo4::test::end_group(out, quest_children);
  fo4::test::end_group(out, qust_top);

  auto plugin = fo4::read_plugin(out.bytes, "Child.esp");
  const auto result = fo4::compact_to_esl(plugin);
  ASSERT_EQ(result.status, fo4::EslCompactionStatus::compacted);
  EXPECT_EQ(result.remapped, 4u);

  const auto reloaded = fo4::read_plugin(fo4::write_plugin(plugin), "Child.esp");
  EXPECT_NE(find_group(reloaded, 10, 0x800u), nullptr);
  EXPECT_NE(find_group(reloaded, 7, 0x801u), nullptr);
  EXPECT_TRUE(has_link(reloaded, k(0x801), "QNAM", k(0x800)));
  EXPECT_TRUE(has_link(reloaded, k(0x803), "PNAM", k(0x802)));

  // Verify renumber_all_local_records also moves the entire QUST/DIAL/INFO tree.
  const auto renumbered = fo4::renumber_all_local_records(plugin, 0xA00);
  EXPECT_EQ(renumbered.status, fo4::RenumberAllStatus::renumbered);
  EXPECT_EQ(renumbered.renumbered, 4u);
  EXPECT_NE(find_group(plugin, 10, 0xA00u), nullptr);
  EXPECT_NE(find_group(plugin, 7, 0xA01u), nullptr);
  EXPECT_TRUE(has_link(plugin, k(0xA03), "PNAM", k(0xA02)));
}

}  // namespace sec_test_child_grup_renumber
