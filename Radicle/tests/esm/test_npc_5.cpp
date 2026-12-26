#include "esm_test_helpers.hpp"
#include "fo4/c_api_conditions.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_nif_mesh.h"
#include "fo4/c_api_npc_visual.h"
#include "fo4/environment/environment.hpp"
#include "fo4/forms/npc_visual.hpp"
#include "fo4/nif/structure.hpp"
#include "npc_visual_fixture.hpp"
#include "test_npc_visual_fixture.hpp"
#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <memory>
#include <set>
#include <tuple>

namespace sec_test_npc_link_rows {
using fo4::test::esm::sig; using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes;
namespace {
constexpr auto k_npc = fo4::Signature::from_string("NPC_");
constexpr auto k_pkid = fo4::Signature::from_string("PKID");
constexpr auto k_pnam = fo4::Signature::from_string("PNAM");
constexpr auto k_splo = fo4::Signature::from_string("SPLO");
constexpr auto k_spct = fo4::Signature::from_string("SPCT");
fo4::FormKey key(std::uint32_t local) {
  char text[64];
  std::snprintf(text, sizeof(text), "%06X:Patch.esp", local);
  return fo4::FormKey::parse(text);
}
fo4::FormKey npc_key() { return key(0x000800); }
fo4::schema::FormLinkFieldDescriptor row(std::string_view path) { return fo4::schema::formlink_field_descriptor(path).value(); }
fo4::schema::SubrecordGroupDescriptor spells_group() { return fo4::schema::subrecord_group_descriptor(k_npc, "NPC_\\Spells").value(); }
void add_group(ByteWriter& out, std::string_view signature, const std::vector<std::uint32_t>& locals) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  for (const auto local : locals) {
    const auto record = fo4::test::begin_record(out, signature, 0, local);
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
}
std::vector<std::byte> make_plugin(bool padded_package = false, std::uint32_t stored_spell_count = 2) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x911, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "NPC_", 0);
  const auto record = fo4::test::begin_record(out, "NPC_", 0, 0x000800);
  fo4::test::write_subrecord(out, "PKID", u32_bytes(0x00000900u));
  fo4::test::write_subrecord(out, "PKID", padded_package ? Bytes(8, std::byte{0}) : u32_bytes(0x00000901u));
  fo4::test::write_subrecord(out, "PKID", u32_bytes(0x00000902u));
  fo4::test::write_subrecord(out, "PNAM", u32_bytes(0x00000910u));
  fo4::test::write_subrecord(out, "PNAM", u32_bytes(0x00000911u));
  fo4::test::write_subrecord(out, "SPCT", u32_bytes(stored_spell_count));
  fo4::test::write_subrecord(out, "SPLO", u32_bytes(0x00000920u));
  fo4::test::write_subrecord(out, "SPLO", u32_bytes(0x00000921u));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  add_group(out, "PACK", {0x00000900u, 0x00000901u, 0x00000902u, 0x00000903u, 0x00000904u});
  add_group(out, "HDPT", {0x00000910u, 0x00000911u, 0x00000912u, 0x00000913u});
  add_group(out, "SPEL", {0x00000920u, 0x00000921u, 0x00000922u});
  return out.bytes;
}
std::vector<std::byte> make_ordered_list_plugin(bool with_predecessor) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x911, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "NPC_", 0);
  const auto record = fo4::test::begin_record(out, "NPC_", 0, 0x000800);
  if (with_predecessor) {
    fo4::test::write_subrecord(out, "ACBS", Bytes(20, std::byte{0}));
    fo4::test::write_subrecord(out, "RNAM", u32_bytes(0x00000C00u));
    fo4::test::write_subrecord(out, "AIDT", Bytes(24, std::byte{0}));
    fo4::test::write_subrecord(out, "PNAM", u32_bytes(0x00000C01u));
  } else { fo4::test::write_subrecord(out, "PNAM", u32_bytes(0x00000C01u)); }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  add_group(out, "RACE", {0x00000C00u});
  add_group(out, "HDPT", {0x00000C01u});
  add_group(out, "PACK", {0x00000C02u});
  return out.bytes;
}
std::vector<std::byte> make_anchor_plugin(const std::vector<std::string_view>& subrecords) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x911, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "NPC_", 0);
  const auto record = fo4::test::begin_record(out, "NPC_", 0, 0x000800);
  for (const auto signature : subrecords) { fo4::test::write_subrecord(out, signature, u32_bytes(0)); }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  add_group(out, "PACK", {0x00000D00u});
  add_group(out, "HDPT", {0x00000D01u});
  add_group(out, "KYWD", {0x00000D02u});
  return out.bytes;
}
std::vector<std::uint32_t> raws(const fo4::Plugin& plugin, fo4::Signature signature) {
  std::vector<std::uint32_t> out;
  const auto* record = fo4::find_record(plugin, npc_key());
  if (record == nullptr) return out;
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature != signature) continue;
    std::uint32_t value = 0;
    const std::size_t width = subrecord.data.size() < 4 ? subrecord.data.size() : 4;
    for (std::size_t i = 0; i < width; ++i) { value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(subrecord.data[i])) << (8 * i); }
    out.push_back(value);
  }
  return out;
}
fo4::schema::FormLinkListDescriptor list(std::string_view path) { return fo4::schema::formlink_list_descriptor(k_npc, path).value(); }
std::optional<std::size_t> index_of(const fo4::Plugin& plugin, fo4::Signature signature) {
  const auto* record = fo4::find_record(plugin, npc_key());
  if (record == nullptr) return std::nullopt;
  for (std::size_t index = 0; index < record->subrecords.size(); ++index) { if (record->subrecords[index].signature == signature) return index; }
  return std::nullopt;
}
std::vector<fo4::Signature> signatures(const fo4::Plugin& plugin) {
  std::vector<fo4::Signature> out;
  const auto* record = fo4::find_record(plugin, npc_key());
  if (record == nullptr) return out;
  for (const auto& subrecord : record->subrecords) out.push_back(subrecord.signature);
  return out;
}
std::vector<std::byte> make_single_link_plugin(bool short_transform = false) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x911, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "NPC_", 0);
  const auto record = fo4::test::begin_record(out, "NPC_", 0, 0x000800);
  fo4::test::write_subrecord(out, "PTRN", short_transform ? Bytes(2, std::byte{0}) : u32_bytes(0x00000B00u));
  fo4::test::write_subrecord(out, "STCP", u32_bytes(0x00000B01u));
  fo4::test::write_subrecord(out, "NTRM", u32_bytes(0x00000B02u));
  fo4::test::write_subrecord(out, "FTYP", u32_bytes(0x00000B03u));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  add_group(out, "TRNS", {0x00000B00u, 0x00000B10u});
  add_group(out, "STAG", {0x00000B01u, 0x00000B11u});
  add_group(out, "TERM", {0x00000B02u, 0x00000B12u});
  add_group(out, "LCRT", {0x00000B03u, 0x00000B13u});
  return out.bytes;
}
}  // namespace
TEST(NpcLinkRows, SpellRowDeclaresRepeatedTargets) {
  const auto spell = row("NPC_\\Spell");
  EXPECT_EQ(spell.record, k_npc);
  EXPECT_EQ(spell.subrecord, k_splo);
  EXPECT_EQ(spell.offset, 0u);
  EXPECT_FALSE(spell.nullable);
  EXPECT_TRUE(spell.address.repeated);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(spell, sig("SPEL")));
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(spell, sig("LVSP")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(spell, sig("KYWD")));
  const auto spells = spells_group();
  EXPECT_EQ(spells.record, k_npc);
  EXPECT_EQ(spells.count_subrecord, k_spct);
  ASSERT_EQ(spells.members.size(), 1u);
  EXPECT_EQ(spells.members[0].subrecord, k_splo);
  EXPECT_TRUE(spells.members[0].required);
  EXPECT_FALSE(spells.members[0].repeatable);
  EXPECT_EQ(spells.members[0].payload_size, 4u);
  EXPECT_TRUE(fo4::schema::formlink_field_descriptor(k_npc, "NPC_\\Spell").has_value());
  EXPECT_TRUE(fo4::schema::scalar_field_descriptor("NPC_\\SpellCount").has_value());
}
TEST(NpcLinkRows, PackageAndHeadPartArePerSubrecordListsNotFields) {
  const auto packages = list("NPC_\\Packages");
  EXPECT_EQ(packages.record, k_npc);
  EXPECT_EQ(packages.subrecord, k_pkid);
  EXPECT_EQ(packages.storage, fo4::schema::FormLinkListStorage::per_subrecord);
  EXPECT_FALSE(packages.nullable);
  EXPECT_TRUE(packages.can_insert);
  EXPECT_TRUE(fo4::schema::formlink_list_target_allowed(packages, sig("PACK")));
  EXPECT_FALSE(fo4::schema::formlink_list_target_allowed(packages, sig("HDPT")));
  const auto package_targets = fo4::schema::formlink_list_targets(packages);
  ASSERT_EQ(package_targets.size(), 1u);
  EXPECT_EQ(package_targets[0], sig("PACK"));
  const auto head_parts = list("NPC_\\HeadParts");
  EXPECT_EQ(head_parts.record, k_npc);
  EXPECT_EQ(head_parts.subrecord, k_pnam);
  EXPECT_EQ(head_parts.storage, fo4::schema::FormLinkListStorage::per_subrecord);
  EXPECT_FALSE(head_parts.nullable);
  EXPECT_TRUE(head_parts.can_insert);
  EXPECT_TRUE(fo4::schema::formlink_list_target_allowed(head_parts, sig("HDPT")));
  EXPECT_FALSE(fo4::schema::formlink_list_target_allowed(head_parts, sig("PACK")));
  EXPECT_FALSE(fo4::schema::formlink_field_descriptor(k_npc, "NPC_\\Package").has_value());
  EXPECT_FALSE(fo4::schema::formlink_field_descriptor(k_npc, "NPC_\\HeadPart").has_value());
}
TEST(NpcLinkRows, RepeatedWritesReachOnlyTheirOwnSubrecord) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  EXPECT_EQ(fo4::record_field_count(plugin, npc_key(), "NPC_\\Spell"), 2u);
  EXPECT_EQ(raws(plugin, k_splo), (std::vector<std::uint32_t>{0x00000920u, 0x00000921u}));
  EXPECT_EQ(raws(plugin, k_spct), (std::vector<std::uint32_t>{2u}));
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, npc_key(), row("NPC_\\Spell"), 1, key(0x000922)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::insert_record_subrecord_group(plugin, npc_key(), spells_group(), 1), fo4::SubrecordGroupMutationStatus::updated);
  EXPECT_EQ(raws(plugin, k_spct), (std::vector<std::uint32_t>{3u}));
  EXPECT_EQ(fo4::remove_record_subrecord_group(plugin, npc_key(), spells_group(), 0), fo4::SubrecordGroupMutationStatus::updated);
  EXPECT_EQ(raws(plugin, k_spct), (std::vector<std::uint32_t>{2u}));
  const auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(raws(after, k_splo), (std::vector<std::uint32_t>{0x00000000u, 0x00000922u}));
  EXPECT_EQ(raws(after, k_pkid), (std::vector<std::uint32_t>{0x00000900u, 0x00000901u, 0x00000902u}));
  EXPECT_EQ(raws(after, k_pnam), (std::vector<std::uint32_t>{0x00000910u, 0x00000911u}));
  EXPECT_EQ(signatures(after), (std::vector<fo4::Signature>{k_pkid, k_pkid, k_pkid, k_pnam, k_pnam, k_spct, k_splo, k_splo}));
}
TEST(NpcLinkRows, PackageAndHeadPartListsSetInsertAndRemoveByIndex) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto packages = list("NPC_\\Packages");
  const auto head_parts = list("NPC_\\HeadParts");
  ASSERT_EQ(fo4::schema::record_formlink_list_size(plugin, npc_key(), packages), 3u);
  ASSERT_EQ(fo4::schema::record_formlink_list_size(plugin, npc_key(), head_parts), 2u);
  EXPECT_EQ(fo4::record_field_count(plugin, npc_key(), "NPC_\\Packages"), 3u);
  EXPECT_EQ(fo4::record_field_count(plugin, npc_key(), "NPC_\\HeadParts"), 2u);
  EXPECT_THROW(fo4::record_field_count(plugin, npc_key(), "NPC_\\Package"), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element(plugin, npc_key(), packages, 1, key(0x000904)), fo4::schema::FormLinkListMutationStatus::updated);
// Constraint: Regression: Head Parts is an xEdit sorted array, so a high FormID inserted at caller index 0 still lands after the existing lower IDs.
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, npc_key(), head_parts, 0, key(0x000913)),
            fo4::schema::FormLinkListMutationStatus::updated);
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, npc_key(), packages, 2), fo4::schema::FormLinkListMutationStatus::updated);
  const auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(raws(after, k_pkid), (std::vector<std::uint32_t>{0x00000900u, 0x00000904u}));
  EXPECT_EQ(raws(after, k_pnam), (std::vector<std::uint32_t>{0x00000910u, 0x00000911u, 0x00000913u}));
  EXPECT_EQ(raws(after, k_splo), (std::vector<std::uint32_t>{0x00000920u, 0x00000921u}));
}
TEST(NpcLinkRows, OutOfRangeIndexNullAndWrongTargetTypeAreRefused) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto packages = list("NPC_\\Packages");
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element(plugin, npc_key(), packages, 3, key(0x000903)),
            fo4::schema::FormLinkListMutationStatus::index_out_of_range);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, npc_key(), packages, 4, key(0x000903)),
            fo4::schema::FormLinkListMutationStatus::index_out_of_range);
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, npc_key(), packages, 3), fo4::schema::FormLinkListMutationStatus::index_out_of_range);
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element(plugin, npc_key(), packages, 0, key(0x000910)),
            fo4::schema::FormLinkListMutationStatus::target_type_mismatch);
  EXPECT_THROW(fo4::schema::set_record_formlink_list_element(plugin, npc_key(), packages, 0, fo4::FormKey{}), fo4::schema::FormLinkListError);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, npc_key(), row("NPC_\\Spell"), 0, npc_key()), fo4::schema::FormLinkFieldError);
  EXPECT_EQ(fo4::remove_record_subrecord_group(plugin, npc_key(), spells_group(), 2), fo4::SubrecordGroupMutationStatus::index_out_of_range);
  EXPECT_EQ(raws(plugin, k_pkid), (std::vector<std::uint32_t>{0x00000900u, 0x00000901u, 0x00000902u}));
  EXPECT_EQ(raws(plugin, k_splo), (std::vector<std::uint32_t>{0x00000920u, 0x00000921u}));
  EXPECT_EQ(raws(plugin, k_spct), (std::vector<std::uint32_t>{2u}));
}
TEST(NpcLinkRows, SpellCountThatDisagreesWithTheRunIsRefusedAtomically) {
  auto plugin = fo4::read_plugin(make_plugin(false, 3), "Patch.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(raws(plugin, k_splo).size(), 2u);
  EXPECT_EQ(raws(plugin, k_spct), (std::vector<std::uint32_t>{3u}));
  EXPECT_THROW(fo4::insert_record_subrecord_group(plugin, npc_key(), spells_group(), 0), fo4::schema::SubrecordGroupError);
  EXPECT_THROW(fo4::remove_record_subrecord_group(plugin, npc_key(), spells_group(), 0), fo4::schema::SubrecordGroupError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(NpcLinkRows, EmptyPackageListAnchorsAfterItsLastXEditOrderPredecessor) {
  auto plugin = fo4::read_plugin(make_ordered_list_plugin(true), "Patch.esp");
  const auto packages = list("NPC_\\Packages");
  ASSERT_EQ(fo4::schema::record_formlink_list_size(plugin, npc_key(), packages), 0u);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, npc_key(), packages, 0, key(0x000C02)), fo4::schema::FormLinkListMutationStatus::updated);
  const auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(raws(after, k_pkid), (std::vector<std::uint32_t>{0x00000C02u}));
  ASSERT_TRUE(index_of(after, k_pkid).has_value());
  ASSERT_TRUE(index_of(after, sig("AIDT")).has_value());
  ASSERT_TRUE(index_of(after, sig("PNAM")).has_value());
  EXPECT_EQ(*index_of(after, k_pkid), *index_of(after, sig("AIDT")) + 1);
  EXPECT_EQ(*index_of(after, sig("PNAM")), *index_of(after, k_pkid) + 1);
}
TEST(NpcLinkRows, EmptyListsAnchorAfterTheWholeAttackRun) {
  struct Row {
    std::string_view path;
    std::string_view subrecord;
    std::uint32_t target;
  };
  const auto bytes = make_anchor_plugin( {"ACBS", "RNAM", "DEST", "DSTD", "DSTF", "ATKD", "ATKE", "ATKW", "ATKS", "ATKT", "HCLF"});
  for (const auto& row : {Row{"NPC_\\Packages", "PKID", 0x00000D00u}, Row{"NPC_\\HeadParts", "PNAM", 0x00000D01u},
                          Row{"NPC_\\AttachParentSlots", "APPR", 0x00000D02u}}) {
    auto plugin = fo4::read_plugin(bytes, "Patch.esp");
    EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, npc_key(), list(row.path), 0, key(row.target)),
              fo4::schema::FormLinkListMutationStatus::updated);
    const auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
    ASSERT_TRUE(index_of(after, sig(row.subrecord)).has_value());
    ASSERT_TRUE(index_of(after, sig("ATKT")).has_value());
    EXPECT_EQ(*index_of(after, sig(row.subrecord)), *index_of(after, sig("ATKT")) + 1);
  }
}
TEST(NpcLinkRows, EmptyAttachParentSlotsAnchorsAfterTheDestructibleRun) {
  auto plugin = fo4::read_plugin(make_anchor_plugin({"ACBS", "RNAM", "DEST", "DSTD", "DSTF", "HCLF"}), "Patch.esp");
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, npc_key(), list("NPC_\\AttachParentSlots"), 0, key(0x00000D02u)),
            fo4::schema::FormLinkListMutationStatus::updated);
  const auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  ASSERT_TRUE(index_of(after, sig("APPR")).has_value());
  ASSERT_TRUE(index_of(after, sig("DSTF")).has_value());
  EXPECT_EQ(*index_of(after, sig("APPR")), *index_of(after, sig("DSTF")) + 1);
}
TEST(NpcLinkRows, EmptyPackageListRefusesAnInsertWithNoAnchor) {
  auto plugin = fo4::read_plugin(make_ordered_list_plugin(false), "Patch.esp");
  const auto packages = list("NPC_\\Packages");
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, npc_key(), packages, 0, key(0x000C02)),
            fo4::schema::FormLinkListMutationStatus::insertion_boundary_unavailable);
  EXPECT_EQ(raws(plugin, k_pkid).size(), 0u);
}
TEST(NpcLinkRows, OddSizedPackagePayloadIsRefused) {
  auto plugin = fo4::read_plugin(make_plugin(true), "Patch.esp");
  const auto packages = list("NPC_\\Packages");
  EXPECT_THROW(fo4::schema::record_formlink_list_size(plugin, npc_key(), packages), fo4::schema::FormLinkListError);
  EXPECT_THROW(fo4::schema::set_record_formlink_list_element(plugin, npc_key(), packages, 0, key(0x000904)), fo4::schema::FormLinkListError);
  EXPECT_EQ(raws(plugin, k_pkid).size(), 3u);
}
TEST(NpcLinkRows, SingleLinkRowsCarryTheirOwnTargetType) {
  const auto transform = row("NPC_\\PreviewTransform");
  EXPECT_EQ(transform.record, k_npc);
  EXPECT_EQ(transform.subrecord, sig("PTRN"));
  EXPECT_EQ(transform.offset, 0u);
  EXPECT_FALSE(transform.nullable);
  EXPECT_FALSE(transform.address.repeated);
  EXPECT_EQ(transform.payload_sizes[0], 4u);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(transform, sig("TRNS")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(transform, sig("LCRT")));
  const auto sound = row("NPC_\\AnimationSound");
  EXPECT_EQ(sound.subrecord, sig("STCP"));
  EXPECT_EQ(sound.offset, 0u);
  EXPECT_FALSE(sound.address.repeated);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(sound, sig("STAG")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(sound, sig("SNDR")));
  const auto terminal = row("NPC_\\NativeTerminal");
  EXPECT_EQ(terminal.subrecord, sig("NTRM"));
  EXPECT_EQ(terminal.offset, 0u);
  EXPECT_FALSE(terminal.address.repeated);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(terminal, sig("TERM")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(terminal, sig("TRNS")));
  const auto locref = row("NPC_\\ForcedLocRefType");
  EXPECT_EQ(locref.subrecord, sig("FTYP"));
  EXPECT_EQ(locref.offset, 0u);
  EXPECT_FALSE(locref.address.repeated);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(locref, sig("LCRT")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(locref, sig("TERM")));
  EXPECT_TRUE(fo4::schema::formlink_field_descriptor(k_npc, "NPC_\\PreviewTransform").has_value());
  EXPECT_TRUE(fo4::schema::formlink_field_descriptor(k_npc, "NPC_\\AnimationSound").has_value());
  EXPECT_TRUE(fo4::schema::formlink_field_descriptor(k_npc, "NPC_\\NativeTerminal").has_value());
  EXPECT_TRUE(fo4::schema::formlink_field_descriptor(k_npc, "NPC_\\ForcedLocRefType").has_value());
}
TEST(NpcLinkRows, SingleLinkRowsReadRetargetAndRefuseForeignTargets) {
  auto plugin = fo4::read_plugin(make_single_link_plugin(), "Patch.esp");
  EXPECT_EQ(raws(plugin, sig("PTRN")), (std::vector<std::uint32_t>{0x00000B00u}));
  EXPECT_EQ(raws(plugin, sig("STCP")), (std::vector<std::uint32_t>{0x00000B01u}));
  EXPECT_EQ(raws(plugin, sig("NTRM")), (std::vector<std::uint32_t>{0x00000B02u}));
  EXPECT_EQ(raws(plugin, sig("FTYP")), (std::vector<std::uint32_t>{0x00000B03u}));
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, npc_key(), row("NPC_\\PreviewTransform"), key(0x000B10)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, npc_key(), row("NPC_\\AnimationSound"), key(0x000B11)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, npc_key(), row("NPC_\\NativeTerminal"), key(0x000B12)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, npc_key(), row("NPC_\\ForcedLocRefType"), key(0x000B13)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, npc_key(), row("NPC_\\PreviewTransform"), key(0x000B12)), fo4::schema::FormLinkFieldError);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, npc_key(), row("NPC_\\NativeTerminal"), key(0x000B10)), fo4::schema::FormLinkFieldError);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, npc_key(), row("NPC_\\AnimationSound"), key(0x000B03)), fo4::schema::FormLinkFieldError);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, npc_key(), row("NPC_\\ForcedLocRefType"), fo4::FormKey{}), fo4::schema::FormLinkFieldError);
  const auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(raws(after, sig("PTRN")), (std::vector<std::uint32_t>{0x00000B10u}));
  EXPECT_EQ(raws(after, sig("STCP")), (std::vector<std::uint32_t>{0x00000B11u}));
  EXPECT_EQ(raws(after, sig("NTRM")), (std::vector<std::uint32_t>{0x00000B12u}));
  EXPECT_EQ(raws(after, sig("FTYP")), (std::vector<std::uint32_t>{0x00000B13u}));
}
TEST(NpcLinkRows, ShortSingleLinkPayloadIsRefused) {
  auto plugin = fo4::read_plugin(make_single_link_plugin(true), "Patch.esp");
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, npc_key(), row("NPC_\\PreviewTransform"), key(0x000B10)), fo4::schema::FormLinkFieldError);
  EXPECT_EQ(raws(plugin, sig("PTRN")), (std::vector<std::uint32_t>{0x00000000u}));
  const auto after = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(raws(after, sig("PTRN")).size(), 1u);
  EXPECT_EQ(raws(after, sig("STCP")), (std::vector<std::uint32_t>{0x00000B01u}));
}
}  // namespace sec_test_npc_link_rows

namespace sec_test_npc_visual_p2 {
using namespace npc_visual_fixture;
using test_npc_visual_shared::EnvPtr;
using test_npc_visual_shared::NpcVisualCApi;
using test_npc_visual_shared::VisualPtr;
TEST(NpcFaceGenDecode, DecodesTintLayersRaceMasksMorphsHeadPartsAndHairColor) {
  auto u32 = [](std::uint32_t v) {
    fo4::test::ByteWriter w;
    w.u32(v);
    return w.bytes;
  };
  auto pack_u16 = [](std::uint16_t a, std::uint16_t b) {
    fo4::test::ByteWriter w;
    w.u16(a);
    w.u16(b);
    return w.bytes;
  };
  auto pack_tend = [](std::uint8_t value, std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a, std::int16_t template_idx) {
    fo4::test::ByteWriter w;
    w.u8(value);
    w.u8(r);
    w.u8(g);
    w.u8(b);
    w.u8(a);
    w.u16(static_cast<std::uint16_t>(template_idx));
    return w.bytes;
  };
  auto pack_ttec = [](std::uint32_t clfm_id, float alpha, std::uint16_t template_idx, std::uint32_t blend_op) {
    fo4::test::ByteWriter w;
    w.u32(clfm_id);
    w.f32(alpha);
    w.u16(template_idx);
    w.u32(blend_op);
    return w.bytes;
  };
  auto pack_fmrs = [](float px, float py, float pz, float rx, float ry, float rz, float s) {
    fo4::test::ByteWriter w;
    w.f32(px);
    w.f32(py);
    w.f32(pz);
    w.f32(rx);
    w.f32(ry);
    w.f32(rz);
    w.f32(s);
    return w.bytes;
  };
  auto pack_f32s = [](std::initializer_list<float> values) {
    fo4::test::ByteWriter w;
    for (float v : values) w.f32(v);
    return w.bytes;
  };
  auto pack_u32s = [](std::initializer_list<std::uint32_t> values) {
    fo4::test::ByteWriter w;
    for (std::uint32_t v : values) w.u32(v);
    return w.bytes;
  };
  auto pack_u8 = [](std::uint8_t v) {
    fo4::test::ByteWriter w;
    w.u8(v);
    return w.bytes;
  };
  const std::uint32_t k_clfm_hair = 0xA01;
  const std::uint32_t k_clfm_lips = 0xA02;
  const std::uint32_t k_txst_face = 0xA03;
  const std::uint32_t k_hdpt_hair = 0xA10;
  const std::uint32_t k_hdpt_hairline = 0xA11;
  const std::uint32_t k_hdpt_eyes = 0xA12;
  const std::uint32_t k_race_fg = 0xA20;
  const std::uint32_t k_npc_nora = 0xA30;
  std::vector<Rec> records;
  records.push_back(Rec{"CLFM", k_clfm_hair, {
      {"EDID", zstr("HairColorChestnut")}, {"CNAM", pack_f32s({0.375f})}, {"FNAM", u32(0x7u)}, }});
  records.push_back(Rec{"CLFM", k_clfm_lips, {
      {"EDID", zstr("LipColorRose")}, {"CNAM", {std::byte{200}, std::byte{80}, std::byte{95}, std::byte{255}}}, {"FNAM", u32(0x1u)}, }});
  records.push_back(Rec{"TXST", k_txst_face, {{"EDID", zstr("FaceTxst")}}});
  records.push_back(Rec{"HDPT", k_hdpt_hairline, {
      {"EDID", zstr("HairlineFemale01")}, {"MODL", zstr("Actors\\Character\\CharacterAssets\\Hair\\Female\\Hairline01.nif")}, {"DATA", pack_u8(0x0Cu)},
      {"PNAM", u32(3u)}, }});
  records.push_back(Rec{"HDPT", k_hdpt_hair, {
      {"EDID", zstr("HairFemale01")}, {"MODL", zstr("Actors\\Character\\CharacterAssets\\Hair\\Female\\Hair01.nif")}, {"DATA", pack_u8(0x05u)},
      {"PNAM", u32(3u)}, {"HNAM", u32(k_hdpt_hairline)}, {"TNAM", u32(k_txst_face)}, {"CNAM", u32(k_clfm_hair)}, {"NAM0", u32(1u)},
      {"NAM1", zstr("Actors\\Character\\CharacterAssets\\Hair\\Female\\Hair01.tri")}, }});
  records.push_back(Rec{"HDPT", k_hdpt_eyes, {
      {"EDID", zstr("FemaleEyesHumanBrown")}, {"MODL", zstr("Actors\\Character\\CharacterAssets\\Eyes\\FemaleEyes.nif")}, {"DATA", pack_u8(0x05u)},
      {"PNAM", u32(2u)}, }});
  Bytes race_data(200);
  race_data[32] = std::byte{0x02};
  records.push_back(Rec{"RACE", k_race_fg, {
      {"EDID", zstr("HumanFaceGenRace")}, {"DATA", race_data}, {"HCLF", pack_u32s({k_clfm_lips, k_clfm_hair})}, {"NAM0", {}}, {"FNAM", {}},
      {"HEAD", u32(k_hdpt_eyes)}, {"TTGP", zstr("Makeup")}, {"TETI", pack_u16(7u, 1101u)}, {"TTGP", zstr("Lipstick")}, {"TTEF", pack_u16(2u, 0u)},
      {"CTDA", fo4::serialize_ctda_condition(fo4::CtdaCondition{.function = 72u})},
      {"TTET", zstr("Actors\\Character\\CharacterAssets\\TintMasks\\FemaleHeadLipstick.dds")}, {"TTEB", u32(1u)},
      {"TTEC", pack_ttec(k_clfm_lips, 0.85f, 3u, 2u)}, {"TTED", pack_f32s({0.5f})}, {"TETI", pack_u16(8u, 1102u)}, {"TTGP", zstr("Blush")},
      {"TTET", zstr("Actors\\Character\\CharacterAssets\\TintMasks\\FemaleHeadBlush.dds")}, {"TTGE", u32(2u)}, {"TTGP", zstr("Eyes")},
      {"TETI", pack_u16(9u, 1103u)}, {"TTGP", zstr("Eyeliner")}, {"TTET", zstr("Actors\\Character\\CharacterAssets\\TintMasks\\FemaleHeadEyeliner.dds")},
      {"TTGE", u32(5u)}, {"TINI", pack_u16(1200u, 0u)}, {"TINT", zstr("Actors\\Character\\CharacterAssets\\TintMasks\\LegacyBlush.dds")},
      {"TINC", u32(k_clfm_lips)}, {"TINV", pack_f32s({0.25f})}, {"MPGN", zstr("Nose")}, {"MPPK", pack_u16(1223u, 0u)}, {"MPPI", u32(42u)},
      {"MPPN", zstr("Nose Bridge")}, {"MPPM", zstr("NoseBridgeHigh")}, {"MPPT", u32(k_txst_face)}, {"MPPF", pack_u8(1u)}, {"MPGS", pack_u32s({100u})},
      {"MSID", u32(100u)}, {"MSM0", zstr("NoseNarrow")}, {"MSM1", zstr("NoseWide")}, {"FMRI", u32(7u)}, {"FMRN", zstr("Cheeks")}, }});
  Bytes acbs(20);
  acbs[0] = std::byte{0x01};
  records.push_back(Rec{"NPC_", k_npc_nora, {
      {"EDID", zstr("NoraFaceGen")}, {"ACBS", acbs}, {"RNAM", u32(k_race_fg)}, {"QNAM", pack_f32s({0.8f, 0.65f, 0.55f, 0.9f})}, {"HCLF", u32(k_clfm_hair)},
      {"PNAM", u32(k_hdpt_hair)}, {"FMIN", pack_f32s({0.75f})}, {"MRSV", pack_f32s({0.1f, 0.2f, 0.3f, 0.4f, 0.5f})}, {"TETI", pack_u16(1u, 1101u)},
      {"TEND", pack_tend(80u, 210u, 70u, 90u, 255u, 3)}, {"TETI", pack_u16(2u, 1200u)}, {"TEND", pack_u8(40u)}, {"FMRI", u32(7u)},
      {"FMRS", pack_fmrs(0.1f, -0.2f, 0.3f, 0.01f, 0.02f, 0.03f, 1.05f)}, {"MSDK", pack_u32s({100u, 42u})}, {"MSDV", pack_f32s({-0.6f, 0.4f})}, }});
  const auto env = make_env({{"Base.esm", build({}, 0x1, records)}});
  const auto race_fg = fo4::forms::decode_race_facegen(env, *env.winner(key(k_race_fg)), true);
  EXPECT_TRUE(race_fg.stubs.empty());
  ASSERT_TRUE(race_fg.default_hair_color.has_value());
  EXPECT_EQ(race_fg.default_hair_color->editor_id, "HairColorChestnut");
  EXPECT_TRUE(race_fg.default_hair_color->is_playable());
  EXPECT_TRUE(race_fg.default_hair_color->is_remapping_index());
  EXPECT_TRUE(race_fg.default_hair_color->is_extended_lut());
  EXPECT_FLOAT_EQ(race_fg.default_hair_color->remapping_index, 0.375f);
  ASSERT_EQ(race_fg.tint_layers.size(), 4u);
  EXPECT_EQ(race_fg.tint_layers[0].slot, 7u);
  EXPECT_EQ(race_fg.tint_layers[0].index, 1101u);
  EXPECT_EQ(race_fg.tint_layers[0].group_name, "Lipstick");
  EXPECT_EQ(race_fg.tint_layers[0].category_index, 2u);
  ASSERT_EQ(race_fg.tint_layers[0].mask_textures.size(), 1u);
  EXPECT_EQ(race_fg.tint_layers[0].mask_textures[0], "textures/actors/character/characterassets/tintmasks/femaleheadlipstick.dds");
  ASSERT_EQ(race_fg.tint_layers[0].template_colors.size(), 1u);
  EXPECT_EQ(race_fg.tint_layers[0].template_colors[0].rgba, (std::array<std::uint8_t, 4>{200, 80, 95, 255}));
  EXPECT_EQ(race_fg.tint_layers[1].slot, 8u);
  EXPECT_EQ(race_fg.tint_layers[1].index, 1102u);
  EXPECT_EQ(race_fg.tint_layers[1].group_name, "Blush");
  EXPECT_EQ(race_fg.tint_layers[1].category_index, 2u);
  EXPECT_EQ(race_fg.tint_layers[2].slot, 9u);
  EXPECT_EQ(race_fg.tint_layers[2].index, 1103u);
  EXPECT_EQ(race_fg.tint_layers[2].group_name, "Eyeliner");
  EXPECT_EQ(race_fg.tint_layers[2].category_index, 5u);
  EXPECT_EQ(race_fg.tint_layers[3].index, 1200u);
  EXPECT_EQ(race_fg.tint_layers[3].category_index, 0u);
  ASSERT_EQ(race_fg.tint_layers[3].mask_textures.size(), 1u);
  EXPECT_EQ(race_fg.tint_layers[3].mask_textures[0], "textures/actors/character/characterassets/tintmasks/legacyblush.dds");
  // Regression: a tint entry's conditions are dropped or attached to a neighbouring entry.
  const auto tint_conditions = fo4::forms::decode_race_tint_conditions(env, *env.winner(key(k_race_fg)), true);
  ASSERT_EQ(tint_conditions.size(), race_fg.tint_layers.size());
  ASSERT_EQ(tint_conditions[0].size(), 1u);
  EXPECT_EQ(tint_conditions[0][0].function, 72u);
  EXPECT_TRUE(tint_conditions[1].empty());
  ASSERT_EQ(race_fg.morph_groups.size(), 1u);
  EXPECT_EQ(race_fg.morph_groups[0].name, "Nose");
  ASSERT_EQ(race_fg.morph_groups[0].presets.size(), 1u);
  EXPECT_EQ(race_fg.morph_groups[0].presets[0].morph_name, "NoseBridgeHigh");
  const auto npc_fg = fo4::forms::decode_npc_facegen(env, *env.winner(key(k_npc_nora)));
  EXPECT_TRUE(npc_fg.stubs.empty());
  EXPECT_TRUE(npc_fg.female);
  ASSERT_TRUE(npc_fg.hair_color.has_value());
  EXPECT_FLOAT_EQ(npc_fg.hair_color->remapping_index, 0.375f);
  ASSERT_TRUE(npc_fg.facial_morph_intensity.has_value());
  EXPECT_FLOAT_EQ(*npc_fg.facial_morph_intensity, 0.75f);
  ASSERT_TRUE(npc_fg.body_morph_regions.has_value());
  EXPECT_FLOAT_EQ((*npc_fg.body_morph_regions)[4], 0.5f);
  ASSERT_EQ(npc_fg.head_parts.size(), 3u);
  EXPECT_EQ(npc_fg.head_parts[0].form_key, key(k_hdpt_hair));
  EXPECT_EQ(npc_fg.head_parts[0].model_entry, "meshes/actors/character/characterassets/hair/female/hair01.nif");
  EXPECT_EQ(npc_fg.head_parts[0].part_type, 3u);
  ASSERT_EQ(npc_fg.head_parts[0].extra_parts.size(), 1u);
  EXPECT_EQ(npc_fg.head_parts[0].extra_parts[0], key(k_hdpt_hairline));
  EXPECT_EQ(npc_fg.head_parts[0].texture_set, std::optional<fo4::FormKey>(key(k_txst_face)));
  ASSERT_EQ(npc_fg.head_parts[0].tri_parts.size(), 1u);
  EXPECT_EQ(npc_fg.head_parts[0].tri_parts[0].mesh_entry, "meshes/actors/character/characterassets/hair/female/hair01.tri");
  EXPECT_EQ(npc_fg.head_parts[1].form_key, key(k_hdpt_hairline));
  EXPECT_EQ(npc_fg.head_parts[2].form_key, key(k_hdpt_eyes));
  ASSERT_EQ(npc_fg.tint_layers.size(), 2u);
  EXPECT_TRUE(npc_fg.tint_layers[0].resolved_from_race);
  EXPECT_EQ(npc_fg.tint_layers[0].slot, 7u);
  EXPECT_EQ(npc_fg.tint_layers[0].group_name, "Lipstick");
  EXPECT_EQ(npc_fg.tint_layers[0].blend_op, 2u);
  EXPECT_EQ(npc_fg.tint_layers[0].color, (std::array<std::uint8_t, 4>{210, 70, 90, 255}));
  EXPECT_TRUE(npc_fg.tint_layers[1].resolved_from_race);
  EXPECT_EQ(npc_fg.tint_layers[1].mask_texture, "textures/actors/character/characterassets/tintmasks/legacyblush.dds");
  ASSERT_EQ(npc_fg.face_bone_morphs.size(), 1u);
  EXPECT_EQ(npc_fg.face_bone_morphs[0].region_name, "Cheeks");
  EXPECT_FLOAT_EQ(npc_fg.face_bone_morphs[0].scale, 1.05f);
  ASSERT_EQ(npc_fg.morph_sliders.size(), 2u);
  EXPECT_EQ(npc_fg.morph_sliders[0].tri_morph_name, "NoseNarrow");
  EXPECT_FLOAT_EQ(npc_fg.morph_sliders[0].tri_weight, 0.6f);
  EXPECT_EQ(npc_fg.morph_sliders[1].tri_morph_name, "NoseBridgeHigh");
  EXPECT_FLOAT_EQ(npc_fg.morph_sliders[1].tri_weight, 0.4f);
  fo4::nif::TriFile tri;
  tri.vertex_count = 1;
  tri.positions = {10.0f, 20.0f, 30.0f};
  tri.morphs.push_back(fo4::nif::TriMorph{"NoseNarrow", 0.5f, {2, -4, 6}});
  tri.morphs.push_back(fo4::nif::TriMorph{"NoseBridgeHigh", 1.0f, {0, 5, -10}});
  tri.morphs.push_back(fo4::nif::TriMorph{"BadSize", 1.0f, {1, 2}});
  const std::array<fo4::nif::TriMorphWeight, 2> weights{{
      {npc_fg.morph_sliders[0].tri_morph_name, npc_fg.morph_sliders[0].tri_weight},
      {npc_fg.morph_sliders[1].tri_morph_name, npc_fg.morph_sliders[1].tri_weight}, }};
  const auto morphed = fo4::nif::evaluate_tri_morphs(tri, weights, 10.0f);
  ASSERT_EQ(morphed.size(), 3u);
  EXPECT_NEAR(morphed[0], 1.06f, 1e-5f);
  EXPECT_NEAR(morphed[1], 2.78f, 1e-5f);
  EXPECT_NEAR(morphed[2], -2.08f, 1e-5f);
  const std::array<fo4::nif::TriMorphWeight, 1> unknown_weight{{{"NoSuchMorph", 0.5f}}};
  EXPECT_THROW(fo4::nif::evaluate_tri_morphs(tri, unknown_weight, 10.0f), std::invalid_argument);
  const std::array<fo4::nif::TriMorphWeight, 1> empty_weight{{{"", 0.5f}}};
  EXPECT_THROW(fo4::nif::evaluate_tri_morphs(tri, empty_weight, 10.0f), std::invalid_argument);
  const std::array<fo4::nif::TriMorphWeight, 1> bad_size_weight{{{"BadSize", 0.5f}}};
  EXPECT_THROW(fo4::nif::evaluate_tri_morphs(tri, bad_size_weight, 10.0f), std::invalid_argument);
  const std::array<fo4::nif::TriMorphWeight, 1> nan_weight{{{"NoseNarrow", std::numeric_limits<float>::quiet_NaN()}}};
  EXPECT_THROW(fo4::nif::evaluate_tri_morphs(tri, nan_weight, 10.0f), std::invalid_argument);
  const std::array<fo4::nif::TriMorphWeight, 1> inf_weight{{{"NoseNarrow", std::numeric_limits<float>::infinity()}}};
  EXPECT_THROW(fo4::nif::evaluate_tri_morphs(tri, inf_weight, 10.0f), std::invalid_argument);
}
TEST(NpcFaceGenDecode, WrongSizeQnamAndMrsvAreSkippedWithStubs) {
  auto u32 = [](std::uint32_t v) {
    fo4::test::ByteWriter w;
    w.u32(v);
    return w.bytes;
  };
  Bytes acbs(20);
  Bytes race_data(200);
  std::vector<Rec> records;
  records.push_back(Rec{"RACE", 0xB01, {{"EDID", zstr("TestRace")}, {"DATA", race_data}}});
  records.push_back(Rec{"NPC_", 0xB02, {
      {"EDID", zstr("MalformedTintNpc")}, {"ACBS", acbs}, {"RNAM", u32(0xB01)}, {"QNAM", Bytes(8)}, {"MRSV", Bytes(12)}, }});
  const auto env = make_env({{"Base.esm", build({}, 0x1, records)}});
  const auto fg = fo4::forms::decode_npc_facegen(env, *env.winner(key(0xB02)));
  EXPECT_FALSE(fg.skin_tint.has_value());
  EXPECT_FALSE(fg.body_morph_regions.has_value());
  ASSERT_EQ(fg.stubs.size(), 2u);
  EXPECT_NE(fg.stubs[0].find("QNAM"), std::string::npos);
  EXPECT_NE(fg.stubs[1].find("MRSV"), std::string::npos);
}
TEST_F(NpcVisualCApi, TintConditionsOfAShortCtdaOrADeletedRaceAreAParseError) {
  const auto bytes = build({}, 0x1, {Rec{"RACE", 0x900, {{"EDID", zstr("BadTint")}, {"NAM0", {}}, {"FNAM", {}},
                                                          {"TETI", Bytes(4)}, {"CTDA", Bytes(4)}}},
                                     Rec{"RACE", 0x901, {}, 0x20}});
  env_.reset();
  std::ofstream(path_, std::ios::binary).write(reinterpret_cast<const char*>(bytes.data()),
                                               static_cast<std::streamsize>(bytes.size()));
  const char* paths[] = {path_.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  env_.reset(env);
  const radicle_race_tint_conditions* tints = nullptr;
  EXPECT_EQ(radicle_race_tint_conditions_decode(env_.get(), winner(0x900), 1, &tints), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(tints, nullptr);
  EXPECT_EQ(radicle_race_tint_conditions_decode(env_.get(), winner(0x901), 1, &tints), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(tints, nullptr);
}
TEST_F(NpcVisualCApi, FaceGenAndSkinTintAlphaCApiRefusalAndRoundTripPaths) {
  radicle_race_facegen* race_fg = nullptr;
  ASSERT_EQ(radicle_race_facegen_decode(env_.get(), winner(k_human), 1, &race_fg), RADICLE_STATUS_OK);
  ASSERT_NE(race_fg, nullptr);
  EXPECT_EQ(race_fg->female, 1u);
  EXPECT_STREQ(race_fg->race_editor_id, "HumanRaceT");
  // Regression: the C tint condition lists stop lining up with the facegen tint layers.
  const radicle_race_tint_conditions* tints = nullptr;
  ASSERT_EQ(radicle_race_tint_conditions_decode(env_.get(), winner(k_human), 1, &tints), RADICLE_STATUS_OK);
  EXPECT_EQ(tints->count, race_fg->tint_layer_count);
  radicle_race_tint_conditions_free(tints);
  EXPECT_EQ(radicle_race_tint_conditions_decode(env_.get(), winner(0x850), 1, &tints), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_race_facegen_free(race_fg);
  radicle_race_facegen_free(nullptr);
  radicle_npc_facegen* npc_fg = nullptr;
  ASSERT_EQ(radicle_npc_facegen_decode_ex(env_.get(), winner(0x850), nullptr, &npc_fg), RADICLE_STATUS_OK);
  ASSERT_NE(npc_fg, nullptr);
  EXPECT_EQ(npc_fg->female, 1u);
  EXPECT_EQ(npc_fg->has_skin_tint, 1u);
  EXPECT_FLOAT_EQ(npc_fg->skin_tint[3], 1.0f);
  radicle_npc_facegen_free(npc_fg);
  radicle_npc_facegen_free(nullptr);
  radicle_race_facegen* bad_race = nullptr;
  EXPECT_EQ(radicle_race_facegen_decode(nullptr, winner(k_human), 0, &bad_race), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_race_facegen_decode(env_.get(), nullptr, 0, &bad_race), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_race_facegen_decode(env_.get(), winner(k_human), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_race_facegen_decode(env_.get(), winner(0x850), 0, &bad_race), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_race_facegen_decode(env_.get(), winner(k_human), 2, &bad_race), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bad_race, nullptr);
  radicle_npc_facegen* bad_npc = nullptr;
  EXPECT_EQ(radicle_npc_facegen_decode_ex(nullptr, winner(0x850), nullptr, &bad_npc), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_facegen_decode_ex(env_.get(), nullptr, nullptr, &bad_npc), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_facegen_decode_ex(env_.get(), winner(0x850), nullptr, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_npc_facegen_decode_ex(env_.get(), winner(k_human), nullptr, &bad_npc), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_npc_visual_options bad_opt{};
  bad_opt.has_level = 2;
  EXPECT_EQ(radicle_npc_facegen_decode_ex(env_.get(), winner(0x850), &bad_opt, &bad_npc), RADICLE_STATUS_INVALID_ARGUMENT);
  bad_opt = {};
  bad_opt.reserved[0] = 1;
  EXPECT_EQ(radicle_npc_facegen_decode_ex(env_.get(), winner(0x850), &bad_opt, &bad_npc), RADICLE_STATUS_INVALID_ARGUMENT);
  bad_opt = {};
  bad_opt.has_level = 1;
  bad_opt.level = 0;
  EXPECT_EQ(radicle_npc_facegen_decode_ex(env_.get(), winner(0x850), &bad_opt, &bad_npc), RADICLE_STATUS_INVALID_ARGUMENT);
  bad_opt.level = 70000;
  EXPECT_EQ(radicle_npc_facegen_decode_ex(env_.get(), winner(0x850), &bad_opt, &bad_npc), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bad_npc, nullptr);
  float* tri_out = nullptr;
  size_t tri_count = 0;
  EXPECT_EQ(radicle_tri_apply_morphs(nullptr, nullptr, 0, 10.0f, &tri_out, &tri_count), RADICLE_STATUS_INVALID_ARGUMENT);
  float alpha = 0.0f;
  EXPECT_EQ(radicle_nif_mesh_material_skin_tint_alpha(nullptr, 0, &alpha), RADICLE_STATUS_INVALID_ARGUMENT);
}
}  // namespace sec_test_npc_visual_p2
