#include "core_test_common.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/plugin/maintenance.hpp"
#include "fo4/plugin/mutation.hpp"

namespace sec_test_copy_containment {
namespace {
void write_header(fo4::test::ByteWriter& out,
                  std::uint32_t flags,
                  std::string_view master = {}) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (!master.empty()) {
    std::vector<std::byte> name;
    for (const char ch : master) name.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    name.push_back(std::byte{0});
    fo4::test::write_subrecord(out, "MAST", name);
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
}
std::vector<std::byte> nested_refr_source() {
  fo4::test::ByteWriter out;
  write_header(out, 0, "Base.esm");
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto children = fo4::test::begin_group(out, "CELL", 6);
  const auto temporary = fo4::test::begin_group(out, "CELL", 9);
  const auto refr = fo4::test::begin_record(out, "REFR", 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"NestedRef\0", 10});
  fo4::test::end_record(out, refr);
  fo4::test::end_group(out, temporary);
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, top);
  return out.bytes;
}
std::vector<std::byte> top_level_dial_source() {
  fo4::test::ByteWriter out;
  write_header(out, 0, "Base.esm");
  const auto group = fo4::test::begin_group(out, "DIAL", 0);
  const auto dial = fo4::test::begin_record(out, "DIAL", 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"TopicOverride\0", 14});
  fo4::test::end_record(out, dial);
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::vector<std::byte> empty_target(std::uint32_t flags = 0) {
  fo4::test::ByteWriter out;
  write_header(out, flags);
  return out.bytes;
}
std::size_t begin_group_raw(fo4::test::ByteWriter& out,
                            std::uint32_t label,
                            fo4::GroupType type) {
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
const fo4::Group* child_group(const fo4::Group& parent, fo4::GroupType type) {
  for (const auto& child : parent.children) {
    const auto* group = std::get_if<fo4::Group>(&child);
    if (group != nullptr && group->header.group_type == static_cast<std::int32_t>(type)) {
      return group;
    }
  }
  return nullptr;
}
std::vector<fo4::FormKey> record_keys(const fo4::Group& group) {
  std::vector<fo4::FormKey> keys;
  for (const auto& child : group.children) {
    if (const auto* record = std::get_if<fo4::Record>(&child)) keys.push_back(record->form_key);
  }
  return keys;
}
std::vector<std::byte> exterior_cell_source(bool with_references = false) {
  fo4::test::ByteWriter out;
  write_header(out, 0, "Base.esm");
  const auto top = fo4::test::begin_group(out, "WRLD", 0);
  const auto world = fo4::test::begin_record(out, "WRLD", 0, 0x00000700);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Wilderness\0", 11});
  fo4::test::end_record(out, world);
  const auto children = begin_group_raw(out, 0x00000700u, fo4::GroupType::world_children);
  const auto block = begin_group_raw(out, 0u, fo4::GroupType::exterior_cell_block);
  const auto subblock = begin_group_raw(out, 0u, fo4::GroupType::exterior_cell_subblock);
  const auto cell = fo4::test::begin_record(out, "CELL", 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Wilderness\0", 11});
  fo4::test::end_record(out, cell);
  if (with_references) {
    const auto cell_children = begin_group_raw(out, 0x00000800u, fo4::GroupType::cell_children);
    const auto temporary = begin_group_raw(out, 0x00000800u, fo4::GroupType::cell_temporary_children);
    for (const std::uint32_t form_id : {0x00000801u, 0x00000802u}) {
      const auto refr = fo4::test::begin_record(out, "REFR", 0, form_id);
      fo4::test::write_subrecord(out, "EDID", std::string_view{"Marker\0", 7});
      fo4::test::end_record(out, refr);
    }
    fo4::test::end_group(out, temporary);
    fo4::test::end_group(out, cell_children);
  }
  fo4::test::end_group(out, subblock);
  fo4::test::end_group(out, block);
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, top);
  return out.bytes;
}
std::vector<std::byte> coed_global_source() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const std::string_view master : {std::string_view{"Base.esm\0", 9}, std::string_view{"Globals.esm\0", 12}}) {
    fo4::test::write_subrecord(out, "MAST", master);
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "DIAL", 0);
  const auto dial = fo4::test::begin_record(out, "DIAL", 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"CoedGlobal\0", 11});
  fo4::test::ByteWriter coed;
  coed.u32(0x00000801);
  coed.u32(0x01000802);
  coed.f32(0.0f);
  fo4::test::write_subrecord(out, "COED", coed.bytes);
  fo4::test::end_record(out, dial);
  fo4::test::end_group(out, group);
  return out.bytes;
}
}  // namespace
TEST(CopyOverrideContainment, MissingNestedSourceRecordFailsWithoutMutation) {
  const auto source = fo4::read_plugin(nested_refr_source(), "Source.esp");
  auto target = fo4::read_plugin(empty_target(), "Target.esp");
  const auto original = fo4::test::original_bytes(target);
  EXPECT_EQ(
      fo4::copy_record_as_override(
          target, source, fo4::FormKey::parse("000800:Base.esm"), false),
      fo4::RecordCopyStatus::source_containment_unsupported);
  EXPECT_EQ(fo4::test::original_bytes(target), original);
  EXPECT_TRUE(target.groups.empty());
  EXPECT_TRUE(target.header.masters.empty());
}
std::vector<std::byte> quest_child_dial_source(bool with_scene = false) {
  fo4::test::ByteWriter out;
  write_header(out, 0, "Base.esm");
  const auto top = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Quest\0", 6});
  fo4::test::end_record(out, quest);
  const auto children = fo4::test::begin_group(out, std::string_view{"\0\x08\0\0", 4}, 10);
  const auto dial = fo4::test::begin_record(out, "DIAL", 0, 0x00000801);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Greeting\0", 9});
  fo4::test::end_record(out, dial);
  if (with_scene) {
    const auto scene = fo4::test::begin_record(out, "SCEN", 0, 0x00000802);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"Scene\0", 6});
    fo4::test::end_record(out, scene);
  }
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, top);
  return out.bytes;
}
TEST(CopyOverrideContainment, QuestChildDialOverrideLandsInQuestChildrenGroup) {
  const auto source = fo4::read_plugin(quest_child_dial_source(), "Source.esp");
  auto target = fo4::read_plugin(empty_target(), "Target.esp");
  const auto key = fo4::FormKey::parse("000801:Base.esm");
  ASSERT_EQ(fo4::copy_record_as_override(target, source, key, false),
            fo4::RecordCopyStatus::inserted);
  const auto reread = fo4::read_plugin(fo4::write_plugin(target), "Target.esp");
  const auto* copied = fo4::find_record(reread, key);
  ASSERT_NE(copied, nullptr);
  EXPECT_EQ(copied->header.signature, fo4::Signature::from_string("DIAL"));
  bool in_quest_children = false;
  for (const auto& group : reread.groups) {
    if (group.header.group_type != 0) continue;
    for (const auto& child : group.children) {
      const auto* nested = std::get_if<fo4::Group>(&child);
      if (nested == nullptr || nested->header.group_type != 10) continue;
      for (const auto& grand : nested->children) {
        const auto* record = std::get_if<fo4::Record>(&grand);
        if (record != nullptr && record->form_key == key) in_quest_children = true;
      }
    }
  }
  EXPECT_TRUE(in_quest_children);
}
TEST(CopyOverrideContainment, QuestChildOverridesLandInFormIdOrder) {
  const auto source = fo4::read_plugin(quest_child_dial_source(true), "Source.esp");
  auto target = fo4::read_plugin(empty_target(), "Target.esp");
  const auto dial = fo4::FormKey::parse("000801:Base.esm");
  const auto scene = fo4::FormKey::parse("000802:Base.esm");
  ASSERT_EQ(fo4::copy_record_as_override(target, source, scene, false), fo4::RecordCopyStatus::inserted);
  ASSERT_EQ(fo4::copy_record_as_override(target, source, dial, false), fo4::RecordCopyStatus::inserted);
  const auto reread = fo4::read_plugin(fo4::write_plugin(target), "Target.esp");
  ASSERT_EQ(reread.groups.size(), 1u);
  const auto* children = child_group(reread.groups.front(), fo4::GroupType::quest_children);
  ASSERT_NE(children, nullptr);
  EXPECT_EQ(record_keys(*children), (std::vector<fo4::FormKey>{dial, scene}));
}
TEST(CopyOverrideContainment, CellReferenceOverridesLandInFormIdOrder) {
  const auto source = fo4::read_plugin(exterior_cell_source(true), "Source.esp");
  auto target = fo4::read_plugin(empty_target(), "Target.esp");
  const auto first = fo4::FormKey::parse("000801:Base.esm");
  const auto second = fo4::FormKey::parse("000802:Base.esm");
  ASSERT_EQ(fo4::copy_record_as_override(target, source, second, false), fo4::RecordCopyStatus::inserted);
  ASSERT_EQ(fo4::copy_record_as_override(target, source, first, false), fo4::RecordCopyStatus::inserted);
  const auto reread = fo4::read_plugin(fo4::write_plugin(target), "Target.esp");
  ASSERT_EQ(reread.groups.size(), 1u);
  const auto* group = &reread.groups.front();
  for (const auto type : {fo4::GroupType::world_children, fo4::GroupType::exterior_cell_block,
                          fo4::GroupType::exterior_cell_subblock, fo4::GroupType::cell_children,
                          fo4::GroupType::cell_temporary_children}) {
    group = child_group(*group, type);
    ASSERT_NE(group, nullptr) << static_cast<int>(type);
  }
  EXPECT_EQ(record_keys(*group), (std::vector<fo4::FormKey>{first, second}));
}
TEST(CopyOverrideContainment, TopLevelOverrideIntoMasterWritesOnamExactlyOnce) {
  const auto source = fo4::read_plugin(top_level_dial_source(), "Source.esp");
  auto target = fo4::read_plugin(
      empty_target(fo4::RecordFlags::master), "Patch.esm");
  const auto key = fo4::FormKey::parse("000800:Base.esm");
  ASSERT_EQ(fo4::copy_record_as_override(target, source, key, false),
            fo4::RecordCopyStatus::inserted);
  auto reread = fo4::read_plugin(fo4::write_plugin(target), "Patch.esm");
  ASSERT_EQ(reread.header.masters.size(), 1u);
  EXPECT_EQ(reread.header.masters[0].key.filename(), "Base.esm");
  ASSERT_EQ(reread.header.overrides.size(), 1u);
  EXPECT_EQ(reread.header.overrides[0], fo4::RawFormId{0x00000800u});
  EXPECT_NE(fo4::find_record(reread, key), nullptr);
  ASSERT_EQ(fo4::copy_record_as_override(target, source, key, true),
            fo4::RecordCopyStatus::replaced);
  reread = fo4::read_plugin(fo4::write_plugin(target), "Patch.esm");
  ASSERT_EQ(reread.header.overrides.size(), 1u);
  EXPECT_EQ(reread.header.overrides[0], fo4::RawFormId{0x00000800u});
}
// Regression: an exterior CELL override must keep its worldspace chain; the copy path used to refuse it.
TEST(CopyOverrideContainment, ExteriorCellOverrideKeepsWorldBlockChain) {
  const auto source = fo4::read_plugin(exterior_cell_source(), "Source.esp");
  auto target = fo4::read_plugin(empty_target(), "Target.esp");
  const auto key = fo4::FormKey::parse("000800:Base.esm");
  ASSERT_EQ(fo4::copy_record_as_override(target, source, key, false),
            fo4::RecordCopyStatus::inserted);
  const auto reread = fo4::read_plugin(fo4::write_plugin(target), "Target.esp");
  ASSERT_EQ(reread.header.masters.size(), 1u);
  EXPECT_EQ(reread.header.masters[0].key.filename(), "Base.esm");
  ASSERT_NE(fo4::find_record(reread, fo4::FormKey::parse("000700:Base.esm")), nullptr);
  const fo4::Group* top = nullptr;
  for (const auto& group : reread.groups) {
    if (group.header.group_type == 0 &&
        group.header.top_label() == fo4::Signature::from_string("WRLD")) {
      top = &group;
    }
  }
  ASSERT_NE(top, nullptr);
  const auto* children = child_group(*top, fo4::GroupType::world_children);
  ASSERT_NE(children, nullptr);
  const auto* block = child_group(*children, fo4::GroupType::exterior_cell_block);
  ASSERT_NE(block, nullptr);
  const auto* subblock = child_group(*block, fo4::GroupType::exterior_cell_subblock);
  ASSERT_NE(subblock, nullptr);
  bool carried = false;
  for (const auto& child : subblock->children) {
    const auto* record = std::get_if<fo4::Record>(&child);
    if (record != nullptr && record->form_key == key) carried = true;
  }
  EXPECT_TRUE(carried);
}

TEST(CopyOverrideContainment, CoedGlobalOfMasterOwnedNpcKeepsItsMasterInTheOverride) {
  const auto source = fo4::read_plugin(coed_global_source(), "Source.esp");
  auto target = fo4::read_plugin(empty_target(), "Target.esp");
  const auto key = fo4::FormKey::parse("000800:Base.esm");
  const auto npc_owner = fo4::FormKey::parse("000801:Base.esm");
  const fo4::FormLinkTypeLookup lookup = [&](const fo4::FormKey& candidate) -> std::optional<fo4::Signature> {
    if (candidate == npc_owner) return fo4::Signature::from_string("NPC_");
    return std::nullopt;
  };
  ASSERT_EQ(fo4::copy_record_as_override(target, source, key, false, lookup), fo4::RecordCopyStatus::inserted);
  const auto reread = fo4::read_plugin(fo4::write_plugin(target), "Target.esp");
  EXPECT_TRUE(std::ranges::any_of(reread.header.masters, [](const auto& master) {
    return master.key.filename() == "Globals.esm";
  }));
}
}  // namespace sec_test_copy_containment
