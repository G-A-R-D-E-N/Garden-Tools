#include "esm_test_helpers.hpp"
#include "fo4/binary/cursor.hpp"
#include "fo4/c_api_authoring.h"
#include "fo4/c_api_navmesh.h"
#include "fo4/environment/navmesh.hpp"
#include "fo4/plugin/navmesh_structure.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/form_links.hpp"
#include "esm_cell_world_fixture.hpp"
#include <chrono>
#include <fstream>
#include <limits>

namespace sec_test_navmesh_formlinks {
namespace {
std::uint32_t read_u32(const std::vector<std::byte>& data, std::size_t offset) {
  std::uint32_t value = 0;
  std::memcpy(&value, data.data() + offset, 4);
  return value;
}
std::uint16_t read_u16(const std::vector<std::byte>& data, std::size_t offset) {
  std::uint16_t value = 0;
  std::memcpy(&value, data.data() + offset, 2);
  return value;
}
const fo4::Subrecord* find_sub(const fo4::Record& record, std::string_view signature) {
  for (const auto& sub : record.subrecords) { if (sub.signature.to_string() == signature) return &sub; }
  return nullptr;
}
void append_zeros(fo4::test::ByteWriter& out, std::size_t count) {
  out.bytes.insert(out.bytes.end(), count, std::byte{0});
}
void write_common_header(fo4::test::ByteWriter& out) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"DropMe.esm\0", 11});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"KeepMe.esm\0", 11});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, tes4);
}
std::vector<std::byte> make_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"DropMe.esm\0", 11});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"KeepMe.esm\0", 11});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "NAVM", 0);
  const auto record = fo4::test::begin_record(out, "NAVM", 0, 0x03000800);
  fo4::test::ByteWriter onam;
  onam.u32(0x00000007u);
  onam.u32(0x02000812u);
  onam.u32(0x02000813u);
  fo4::test::write_subrecord(out, "ONAM", onam.bytes);
  fo4::test::ByteWriter pnam;
  pnam.u16(0x0002u);
  pnam.u16(0x0200u);
  pnam.u16(0x0812u);
  pnam.u16(0x1234u);
  fo4::test::write_subrecord(out, "PNAM", pnam.bytes);
  fo4::test::ByteWriter nnam;
  nnam.u16(0x0003u);
  nnam.u16(0x0200u);
  nnam.u16(0x0813u);
  nnam.u16(0x5678u);
  fo4::test::write_subrecord(out, "NNAM", nnam.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::vector<std::byte> make_four_byte_vertex_index_plugin() {
  fo4::test::ByteWriter out;
  write_common_header(out);
  const auto group = fo4::test::begin_group(out, "NAVM", 0);
  const auto record = fo4::test::begin_record(out, "NAVM", 0, 0x03000800);
  fo4::test::ByteWriter onam;
  onam.u32(0x02000812u);
  fo4::test::write_subrecord(out, "ONAM", onam.bytes);
  fo4::test::ByteWriter pnam;
  pnam.u32(0x02000813u);
  fo4::test::write_subrecord(out, "PNAM", pnam.bytes);
  fo4::test::ByteWriter nnam;
  nnam.u32(0x02000814u);
  fo4::test::write_subrecord(out, "NNAM", nnam.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::vector<std::byte> make_four_byte_pnam_plugin(std::string_view signature) {
  fo4::test::ByteWriter out;
  write_common_header(out);
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, 0x03000800);
  fo4::test::ByteWriter pnam;
  pnam.u32(0x02000812u);
  fo4::test::write_subrecord(out, "PNAM", pnam.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
fo4::test::ByteWriter make_nvnm(bool malformed = false) {
  fo4::test::ByteWriter nvnm;
  nvnm.u32(15);           // Version
  nvnm.u32(0x11111111u);  // Pathing Cell CRC
  nvnm.u32(0x02000100u);  // Parent World: KeepMe.esm
  nvnm.u16(2);            // exterior Grid Y
  nvnm.u16(3);            // exterior Grid X
  nvnm.u32(malformed ? 0xFFFFFFFFu : 1u);  // vertices
  nvnm.f32(1.0f);
  nvnm.f32(2.0f);
  nvnm.f32(3.0f);
  nvnm.u32(1);  // triangles
  append_zeros(nvnm, 21);
  nvnm.u32(1);           // edge links
  nvnm.u32(0);           // Type
  nvnm.u32(0x02000812);  // Navmesh: KeepMe.esm
  nvnm.u16(7);           // Triangle
  nvnm.u8(1);            // Edge Index
  nvnm.u32(1);           // door links
  nvnm.u16(8);           // Triangle
  nvnm.u32(0x22222222);  // CRC
  nvnm.u32(0x02000813);  // Door Ref: KeepMe.esm
  nvnm.u32(1);  // cover
  append_zeros(nvnm, 8);
  nvnm.u32(1);  // cover triangle mappings
  nvnm.u16(0);
  nvnm.u16(0);
  nvnm.u32(1);  // waypoints
  nvnm.f32(4.0f);
  nvnm.f32(5.0f);
  nvnm.f32(6.0f);
  nvnm.u16(0);
  nvnm.u32(0);
  nvnm.u32(1);  // grid divisor -> one cell
  nvnm.f32(1.0f);
  nvnm.f32(1.0f);
  for (int i = 0; i < 6; ++i) nvnm.f32(static_cast<float>(i));
  nvnm.u32(1);  // cell triangle count
  nvnm.u16(0);
  return nvnm;
}
fo4::test::ByteWriter make_nvmi() {
  fo4::test::ByteWriter nvmi;
  nvmi.u32(0x02000820);  // Navmesh: KeepMe.esm
  nvmi.u32(0);           // Flags
  nvmi.f32(1.0f);
  nvmi.f32(2.0f);
  nvmi.f32(3.0f);
  nvmi.f32(0.5f);        // Preferred %
  nvmi.u32(1);           // Edge Links
  nvmi.u32(0x02000821);
  nvmi.u32(1);           // Preferred Edge Links
  nvmi.u32(0x02000822);
  nvmi.u32(1);           // Door Links
  nvmi.u32(0x33333333);  // CRC
  nvmi.u32(0x02000823);  // Door Ref
  nvmi.u8(1);            // Has Island Data
  for (int i = 0; i < 6; ++i) nvmi.f32(static_cast<float>(i));  // bounds
  nvmi.u32(1);           // island triangles
  nvmi.u16(0);
  nvmi.u16(1);
  nvmi.u16(2);
  nvmi.u32(1);           // island vertices
  nvmi.f32(1.0f);
  nvmi.f32(2.0f);
  nvmi.f32(3.0f);
  nvmi.u32(0x44444444);  // Pathing Cell CRC
  nvmi.u32(0);           // Parent World = NULL => interior union arm
  nvmi.u32(0x02000824);  // Parent Cell: KeepMe.esm
  return nvmi;
}
fo4::test::ByteWriter make_nvpp() {
  fo4::test::ByteWriter nvpp;
  nvpp.u32(1);  // one precomputed path
  nvpp.u32(2);  // two NAVM FormIDs in that path
  nvpp.u32(0x02000830);
  nvpp.u32(0x02000831);
  nvpp.u32(1);  // road-marker count
  nvpp.u32(0x02000832);
  nvpp.u32(7);  // marker index
  return nvpp;
}
fo4::test::ByteWriter make_mnam(bool malformed = false) {
  fo4::test::ByteWriter mnam;
  mnam.u32(0x02000850);  // Reference: KeepMe.esm
  mnam.u16(malformed ? 0xFFFFu : 3u);
  mnam.u16(0x0200u);     // triangle indexes, deliberately FormID-looking
  mnam.u16(0x0850u);
  mnam.u16(0x1234u);
  if (!malformed) {
    mnam.u32(0x02000851);  // second Reference: KeepMe.esm
    mnam.u16(2);
    mnam.u16(0x0200u);
    mnam.u16(0x0851u);
  }
  return mnam;
}
std::vector<std::byte> make_mixed_navmesh_plugin(bool malformed_nvnm = false, bool malformed_mnam = false) {
  fo4::test::ByteWriter out;
  write_common_header(out);
  const auto navm_group = fo4::test::begin_group(out, "NAVM", 0);
  const auto navm = fo4::test::begin_record(out, "NAVM", 0, 0x03000800);
  const auto nvnm = make_nvnm(malformed_nvnm);
  fo4::test::write_subrecord(out, "NVNM", nvnm.bytes);
  const auto mnam = make_mnam(malformed_mnam);
  fo4::test::write_subrecord(out, "MNAM", mnam.bytes);
  fo4::test::end_record(out, navm);
  fo4::test::end_group(out, navm_group);
  const auto navi_group = fo4::test::begin_group(out, "NAVI", 0);
  const auto navi = fo4::test::begin_record(out, "NAVI", 0, 0x03000801);
  const auto nvmi = make_nvmi();
  fo4::test::write_subrecord(out, "NVMI", nvmi.bytes);
  const auto nvpp = make_nvpp();
  fo4::test::write_subrecord(out, "NVPP", nvpp.bytes);
  fo4::test::ByteWriter nvsi;
  nvsi.u32(0x02000840);
  nvsi.u32(0x02000841);
  fo4::test::write_subrecord(out, "NVSI", nvsi.bytes);
  fo4::test::end_record(out, navi);
  fo4::test::end_group(out, navi_group);
  return out.bytes;
}
std::vector<fo4::FormLinkHit> hits_for(const fo4::Plugin& plugin, const fo4::FormKey& key, std::string_view subrecord) {
  std::vector<fo4::FormLinkHit> result;
  for (const auto& hit : fo4::collect_form_links(plugin)) {
    if (hit.record == key && hit.subrecord.to_string() == subrecord) { result.push_back(hit); }
  }
  return result;
}
}
// Detects: editing the second NVMI must encode a master reference and leave the first entry untouched.
TEST(FormLink, NaviLinkReplacementUsesMasterAndSelectedInfo) {
  auto plugin = fo4::read_plugin(make_mixed_navmesh_plugin(), "NavmeshPatch.esp");
  auto& record = std::get<fo4::Record>(plugin.groups[1].children[0]);
  const auto original = *find_sub(record, "NVMI");
  record.subrecords.push_back({fo4::Signature::from_string("NVER"), {std::byte{15}, std::byte{0}, std::byte{0}, std::byte{0}}});
  record.subrecords.push_back(original);
  const auto key = fo4::FormKey::parse("000801:NavmeshPatch.esp");
  const auto target = fo4::FormKey::parse("000899:DropMe.esm");
  ASSERT_EQ(fo4::set_navi_link(plugin, key, 1, fo4::NaviLinkKind::edge, 0, target), fo4::ScalarMutationStatus::updated);
  const auto saved = fo4::read_plugin(fo4::write_plugin(plugin), "NavmeshPatch.esp");
  const auto* after = fo4::find_record(saved, key); ASSERT_NE(after, nullptr);
  std::vector<fo4::Subrecord> infos;
  for (const auto& sub : after->subrecords) if (sub.signature == fo4::Signature::from_string("NVMI")) infos.push_back(sub);
  ASSERT_EQ(infos.size(), 2u);
  EXPECT_EQ(infos[0].data, original.data);
  auto expected = original.data;
  expected[28] = std::byte{0x99}; expected[29] = std::byte{0x08}; expected[30] = std::byte{0}; expected[31] = std::byte{1};
  EXPECT_EQ(infos[1].data, expected);
}
TEST(FormLink, NavmBaseObjectOnamArrayRemapsWithoutTouchingVertexIndexes) {
  auto plugin = fo4::read_plugin(make_plugin(), "NavmeshPatch.esp");
  plugin = fo4::remap_plugin_masters( std::move(plugin), {fo4::PluginKey::from_filename("Fallout4.esm"), fo4::PluginKey::from_filename("KeepMe.esm")});
  const auto reread = fo4::read_plugin( fo4::write_plugin(plugin), "NavmeshPatch.esp");
  const auto* record = fo4::find_record( reread, fo4::FormKey::parse("000800:NavmeshPatch.esp"));
  ASSERT_NE(record, nullptr);
  const auto* onam = find_sub(*record, "ONAM");
  const auto* pnam = find_sub(*record, "PNAM");
  const auto* nnam = find_sub(*record, "NNAM");
  ASSERT_NE(onam, nullptr);
  ASSERT_NE(pnam, nullptr);
  ASSERT_NE(nnam, nullptr);
  ASSERT_EQ(onam->data.size(), 12u);
  EXPECT_EQ(read_u32(onam->data, 0), 0x00000007u);
  EXPECT_EQ(read_u32(onam->data, 4), 0x01000812u);
  EXPECT_EQ(read_u32(onam->data, 8), 0x01000813u);
  ASSERT_EQ(pnam->data.size(), 8u);
  EXPECT_EQ(read_u16(pnam->data, 0), 0x0002u);
  EXPECT_EQ(read_u16(pnam->data, 2), 0x0200u);
  EXPECT_EQ(read_u16(pnam->data, 4), 0x0812u);
  EXPECT_EQ(read_u16(pnam->data, 6), 0x1234u);
  ASSERT_EQ(nnam->data.size(), 8u);
  EXPECT_EQ(read_u16(nnam->data, 0), 0x0003u);
  EXPECT_EQ(read_u16(nnam->data, 2), 0x0200u);
  EXPECT_EQ(read_u16(nnam->data, 4), 0x0813u);
  EXPECT_EQ(read_u16(nnam->data, 6), 0x5678u);
}
TEST(FormLink, NavmCollectionReportsOnlyOnamBaseObjectsFromThisSlice) {
  auto plugin = fo4::read_plugin(make_plugin(), "NavmeshPatch.esp");
  const auto hits = fo4::collect_form_links(plugin);
  std::vector<fo4::RawFormId> onamHits;
  for (const auto& hit : hits) {
    if (hit.record == fo4::FormKey::parse("000800:NavmeshPatch.esp") && hit.subrecord.to_string() == "ONAM") { onamHits.push_back(hit.raw); }
    EXPECT_NE(hit.subrecord.to_string(), "PNAM");
    EXPECT_NE(hit.subrecord.to_string(), "NNAM");
  }
  ASSERT_EQ(onamHits.size(), 3u);
  EXPECT_EQ(onamHits[0], fo4::RawFormId{0x00000007u});
  EXPECT_EQ(onamHits[1], fo4::RawFormId{0x02000812u});
  EXPECT_EQ(onamHits[2], fo4::RawFormId{0x02000813u});
}
TEST(FormLink, NavmNvnmMixedPayloadRemapsOnlyProvenFormIdSlots) {
  auto plugin = fo4::read_plugin(make_mixed_navmesh_plugin(), "NavmeshPatch.esp");
  const auto key = fo4::FormKey::parse("000800:NavmeshPatch.esp");
  const auto before = hits_for(plugin, key, "NVNM");
  ASSERT_EQ(before.size(), 3u);
  EXPECT_EQ(before[0].offset, 8u);
  EXPECT_EQ(before[0].key, fo4::FormKey::parse("000100:KeepMe.esm"));
  EXPECT_EQ(before[1].key, fo4::FormKey::parse("000812:KeepMe.esm"));
  EXPECT_EQ(before[2].key, fo4::FormKey::parse("000813:KeepMe.esm"));
  plugin = fo4::remap_plugin_masters( std::move(plugin), {fo4::PluginKey::from_filename("Fallout4.esm"), fo4::PluginKey::from_filename("KeepMe.esm")});
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "NavmeshPatch.esp");
  const auto after = hits_for(reread, key, "NVNM");
  ASSERT_EQ(after.size(), before.size());
  for (std::size_t index = 0; index < before.size(); ++index) {
    EXPECT_EQ(after[index].key, before[index].key);
    EXPECT_NE(after[index].raw, before[index].raw);
    EXPECT_EQ(after[index].raw.index_byte(), 1u);
  }
}
TEST(FormLink, NavmMnamPrecutMapEntriesRemapReferencesOnly) {
  auto plugin = fo4::read_plugin(make_mixed_navmesh_plugin(), "NavmeshPatch.esp");
  const auto key = fo4::FormKey::parse("000800:NavmeshPatch.esp");
  const auto before = hits_for(plugin, key, "MNAM");
  ASSERT_EQ(before.size(), 2u);
  EXPECT_EQ(before[0].offset, 0u);
  EXPECT_EQ(before[1].offset, 12u);
  EXPECT_EQ(before[0].key, fo4::FormKey::parse("000850:KeepMe.esm"));
  EXPECT_EQ(before[1].key, fo4::FormKey::parse("000851:KeepMe.esm"));
  plugin = fo4::remap_plugin_masters( std::move(plugin), {fo4::PluginKey::from_filename("Fallout4.esm"), fo4::PluginKey::from_filename("KeepMe.esm")});
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "NavmeshPatch.esp");
  const auto after = hits_for(reread, key, "MNAM");
  ASSERT_EQ(after.size(), before.size());
  for (std::size_t index = 0; index < before.size(); ++index) {
    EXPECT_EQ(after[index].key, before[index].key);
    EXPECT_NE(after[index].raw, before[index].raw);
    EXPECT_EQ(after[index].raw.index_byte(), 1u);
  }
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  const auto* mnam = find_sub(*record, "MNAM");
  ASSERT_NE(mnam, nullptr);
  ASSERT_EQ(mnam->data.size(), 22u);
  EXPECT_EQ(read_u16(mnam->data, 4), 3u);
  EXPECT_EQ(read_u16(mnam->data, 6), 0x0200u);
  EXPECT_EQ(read_u16(mnam->data, 8), 0x0850u);
  EXPECT_EQ(read_u16(mnam->data, 10), 0x1234u);
  EXPECT_EQ(read_u16(mnam->data, 16), 2u);
  EXPECT_EQ(read_u16(mnam->data, 18), 0x0200u);
  EXPECT_EQ(read_u16(mnam->data, 20), 0x0851u);
}
TEST(FormLink, NaviNvmiNvppAndNvsiMixedPayloadsRemapStructurally) {
  auto plugin = fo4::read_plugin(make_mixed_navmesh_plugin(), "NavmeshPatch.esp");
  const auto key = fo4::FormKey::parse("000801:NavmeshPatch.esp");
  const auto nvmi_before = hits_for(plugin, key, "NVMI");
  const auto nvpp_before = hits_for(plugin, key, "NVPP");
  const auto nvsi_before = hits_for(plugin, key, "NVSI");
  ASSERT_EQ(nvmi_before.size(), 6u);
  ASSERT_EQ(nvpp_before.size(), 3u);
  ASSERT_EQ(nvsi_before.size(), 2u);
  EXPECT_TRUE(nvmi_before[4].raw.is_null());  // Parent World
  EXPECT_EQ(nvmi_before[5].key, fo4::FormKey::parse("000824:KeepMe.esm"));
  plugin = fo4::remap_plugin_masters( std::move(plugin), {fo4::PluginKey::from_filename("Fallout4.esm"), fo4::PluginKey::from_filename("KeepMe.esm")});
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "NavmeshPatch.esp");
  const auto nvmi_after = hits_for(reread, key, "NVMI");
  const auto nvpp_after = hits_for(reread, key, "NVPP");
  const auto nvsi_after = hits_for(reread, key, "NVSI");
  ASSERT_EQ(nvmi_after.size(), nvmi_before.size());
  ASSERT_EQ(nvpp_after.size(), nvpp_before.size());
  ASSERT_EQ(nvsi_after.size(), nvsi_before.size());
  for (std::size_t index = 0; index < nvmi_before.size(); ++index) {
    EXPECT_EQ(nvmi_after[index].key, nvmi_before[index].key);
    if (!nvmi_before[index].raw.is_null()) {
      EXPECT_NE(nvmi_after[index].raw, nvmi_before[index].raw);
      EXPECT_EQ(nvmi_after[index].raw.index_byte(), 1u);
    }
  }
  for (std::size_t index = 0; index < nvpp_before.size(); ++index) {
    EXPECT_EQ(nvpp_after[index].key, nvpp_before[index].key);
    EXPECT_NE(nvpp_after[index].raw, nvpp_before[index].raw);
    EXPECT_EQ(nvpp_after[index].raw.index_byte(), 1u);
  }
  for (std::size_t index = 0; index < nvsi_before.size(); ++index) {
    EXPECT_EQ(nvsi_after[index].key, nvsi_before[index].key);
    EXPECT_NE(nvsi_after[index].raw, nvsi_before[index].raw);
    EXPECT_EQ(nvsi_after[index].raw.index_byte(), 1u);
  }
}
TEST(FormLink, MalformedNvnmFailsClosedInsteadOfScanningUint32s) {
  auto plugin = fo4::read_plugin( make_mixed_navmesh_plugin(true), "NavmeshPatch.esp");
  const auto key = fo4::FormKey::parse("000800:NavmeshPatch.esp");
  EXPECT_TRUE(hits_for(plugin, key, "NVNM").empty());
  EXPECT_THROW( fo4::remap_plugin_masters( plugin, {fo4::PluginKey::from_filename("Fallout4.esm"), fo4::PluginKey::from_filename("KeepMe.esm")}),
      fo4::FormIdError);
}
TEST(FormLink, UnsupportedNvnmVersionsRefuseRemapWithoutChangingBytes) {
  for (const std::uint32_t version : {12u, 13u, 14u, 16u, 0xFFFFFFFFu}) {
    SCOPED_TRACE(version);
    auto plugin = fo4::read_plugin(make_mixed_navmesh_plugin(), "NavmeshPatch.esp");
    auto& record = std::get<fo4::Record>(plugin.groups[0].children[0]);
    std::memcpy(record.subrecords[0].data.data(), &version, sizeof(version));
    const auto before = fo4::write_plugin(plugin);
    const auto key = fo4::FormKey::parse("000800:NavmeshPatch.esp");
    EXPECT_TRUE(hits_for(plugin, key, "NVNM").empty());
    EXPECT_THROW(fo4::remap_plugin_masters(plugin, {fo4::PluginKey::from_filename("Fallout4.esm"),
         fo4::PluginKey::from_filename("KeepMe.esm")}), fo4::FormIdError);
    EXPECT_EQ(fo4::write_plugin(plugin), before);
  }
}
TEST(FormLink, MalformedMnamFailsClosedInsteadOfScanningTriangleIndexes) {
  auto plugin = fo4::read_plugin( make_mixed_navmesh_plugin(false, true), "NavmeshPatch.esp");
  const auto key = fo4::FormKey::parse("000800:NavmeshPatch.esp");
  EXPECT_TRUE(hits_for(plugin, key, "MNAM").empty());
  EXPECT_THROW( fo4::remap_plugin_masters( plugin, {fo4::PluginKey::from_filename("Fallout4.esm"), fo4::PluginKey::from_filename("KeepMe.esm")}),
      fo4::FormIdError);
}
TEST(FormLink, NavmFourByteVertexIndexArraysSurviveMasterRemapByteForByte) {
  auto plugin = fo4::read_plugin( make_four_byte_vertex_index_plugin(), "NavmeshPatch.esp");
  const auto key = fo4::FormKey::parse("000800:NavmeshPatch.esp");
  const auto* before_record = fo4::find_record(plugin, key);
  ASSERT_NE(before_record, nullptr);
  const auto* before_onam = find_sub(*before_record, "ONAM");
  const auto* before_pnam = find_sub(*before_record, "PNAM");
  const auto* before_nnam = find_sub(*before_record, "NNAM");
  ASSERT_NE(before_onam, nullptr);
  ASSERT_NE(before_pnam, nullptr);
  ASSERT_NE(before_nnam, nullptr);
  ASSERT_EQ(before_onam->data.size(), 4u);
  ASSERT_EQ(before_pnam->data.size(), 4u);
  ASSERT_EQ(before_nnam->data.size(), 4u);
  EXPECT_EQ(read_u32(before_onam->data, 0), 0x02000812u);
  EXPECT_EQ(read_u32(before_pnam->data, 0), 0x02000813u);
  EXPECT_EQ(read_u32(before_nnam->data, 0), 0x02000814u);
  const auto pnam_bytes = before_pnam->data;
  const auto nnam_bytes = before_nnam->data;
  EXPECT_TRUE(hits_for(plugin, key, "PNAM").empty());
  EXPECT_TRUE(hits_for(plugin, key, "NNAM").empty());
  plugin = fo4::remap_plugin_masters( std::move(plugin), {fo4::PluginKey::from_filename("Fallout4.esm"), fo4::PluginKey::from_filename("KeepMe.esm")});
  const auto reread = fo4::read_plugin( fo4::write_plugin(plugin), "NavmeshPatch.esp");
  const auto after_onam = hits_for(reread, key, "ONAM");
  ASSERT_EQ(after_onam.size(), 1u);
  EXPECT_EQ(after_onam[0].raw, fo4::RawFormId{0x01000812u});
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  const auto* pnam = find_sub(*record, "PNAM");
  const auto* nnam = find_sub(*record, "NNAM");
  ASSERT_NE(pnam, nullptr);
  ASSERT_NE(nnam, nullptr);
  ASSERT_EQ(pnam->data.size(), pnam_bytes.size());
  ASSERT_EQ(nnam->data.size(), nnam_bytes.size());
  EXPECT_EQ(std::memcmp(pnam->data.data(), pnam_bytes.data(), pnam_bytes.size()), 0);
  EXPECT_EQ(std::memcmp(nnam->data.data(), nnam_bytes.data(), nnam_bytes.size()), 0);
  EXPECT_EQ(read_u32(pnam->data, 0), 0x02000813u);
  EXPECT_EQ(read_u32(nnam->data, 0), 0x02000814u);
}
TEST(FormLink, NpcFourBytePnamStillRemapsAsAHeadPartFormLink) {
  auto plugin = fo4::read_plugin( make_four_byte_pnam_plugin("NPC_"), "NpcPatch.esp");
  const auto key = fo4::FormKey::parse("000800:NpcPatch.esp");
  const auto before = hits_for(plugin, key, "PNAM");
  ASSERT_EQ(before.size(), 1u);
  EXPECT_EQ(before[0].offset, 0u);
  EXPECT_EQ(before[0].raw, fo4::RawFormId{0x02000812u});
  plugin = fo4::remap_plugin_masters( std::move(plugin), {fo4::PluginKey::from_filename("Fallout4.esm"), fo4::PluginKey::from_filename("KeepMe.esm")});
  const auto reread = fo4::read_plugin( fo4::write_plugin(plugin), "NpcPatch.esp");
  const auto after = hits_for(reread, key, "PNAM");
  ASSERT_EQ(after.size(), 1u);
  EXPECT_EQ(after[0].raw, fo4::RawFormId{0x01000812u});
}
}  // namespace sec_test_navmesh_formlinks

namespace sec_test_navmesh_authoring {
namespace {
using namespace fo4;
// Detects: replacing an external edge target must preserve its type, triangle, edge and the remaining geometry.
TEST(NavmeshAuthoring, EdgeTargetReplacementPreservesGeometry) {
  auto plugin = test::navmesh_writer_fixture(0xffff, 0xffff, true);
  const auto key = test::navmesh_key();
  const auto before = find_record(plugin, key)->subrecords[0].data;
  EXPECT_EQ(set_navmesh_edge_target(plugin, key, 0, test::navmesh_key(0x802)), ScalarMutationStatus::updated);
  EXPECT_EQ(set_navmesh_edge_target(plugin, key, 0, test::navmesh_key(0x802)), ScalarMutationStatus::unchanged);
  auto expected = before; expected[89] = std::byte{0x02};
  const auto read = read_plugin(write_plugin(plugin), "Navigation.esp");
  EXPECT_EQ(find_record(read, key)->subrecords[0].data, expected);
  const auto snapshot = write_plugin(plugin);
  EXPECT_EQ(set_navmesh_edge_target(plugin, key, 1, test::navmesh_key(0x802)), ScalarMutationStatus::subrecord_missing);
  EXPECT_THROW(set_navmesh_edge_target(plugin, key, 0, test::navmesh_key(0x813)), schema::ScalarError);
  EXPECT_THROW(set_navmesh_edge_target(plugin, key, 0, FormKey::parse("000800:Missing.esm")), FormIdError);
  EXPECT_EQ(write_plugin(plugin), snapshot);
}
TEST(NavmeshAuthoring, TypedEditsPatchOnlyTheirBytesAndReparse) {
  auto plugin = test::navmesh_writer_fixture();
  const auto before = *find_record(plugin, test::navmesh_key());
  const auto sibling = record_original_bytes(plugin, *find_record(plugin, test::navmesh_key(0x811)));
  const std::vector<std::byte> original(sibling.begin(), sibling.end());
  EXPECT_EQ(set_navmesh_vertex(plugin, test::navmesh_key(), 2, {9, 10, 11}), ScalarMutationStatus::updated);
  env::NavmeshTriangle triangle{{2, 1, 0}, {-1, -1, -1}, 6.5f, 0xAA, 0xABCD8012};
  EXPECT_EQ(set_navmesh_triangle(plugin, test::navmesh_key(), 0, triangle), ScalarMutationStatus::updated);
  EXPECT_EQ(set_navmesh_door(plugin, test::navmesh_key(), 0, {0, 0x87654321, test::navmesh_key(0x812)}), ScalarMutationStatus::updated);
  const auto bytes = write_plugin(plugin);
  const auto read = read_plugin(bytes, "Navigation.esp");
  const auto* after = find_record(read, test::navmesh_key()); ASSERT_NE(after, nullptr);
  const auto& data = after->subrecords[0].data;
  binary::Cursor cursor(data);
  cursor.read_bytes(44); EXPECT_EQ(cursor.read_f32(), 9); EXPECT_EQ(cursor.read_f32(), 10); EXPECT_EQ(cursor.read_f32(), 11);
  cursor.read_u32(); EXPECT_EQ(cursor.read_u16(), 2); EXPECT_EQ(cursor.read_u16(), 1); EXPECT_EQ(cursor.read_u16(), 0);
  cursor.read_bytes(6); EXPECT_EQ(cursor.read_f32(), 6.5f); EXPECT_EQ(cursor.read_u8(), 0xAA); EXPECT_EQ(cursor.read_u32(), 0xABCD8012u);
  cursor.read_bytes(8); EXPECT_EQ(cursor.read_u16(), 0); EXPECT_EQ(cursor.read_u32(), 0x87654321u); EXPECT_EQ(cursor.read_u32(), 0x812u);
  EXPECT_TRUE(std::equal(data.end() - 48, data.end(), before.subrecords[0].data.end() - 48));
  EXPECT_EQ(after->subrecords[1].data, before.subrecords[1].data);
  const auto untouched = record_original_bytes(read, *find_record(read, test::navmesh_key(0x811)));
  EXPECT_EQ(std::vector<std::byte>(untouched.begin(), untouched.end()), original);
  EXPECT_EQ(set_navmesh_triangle(plugin, test::navmesh_key(), 0, triangle), ScalarMutationStatus::unchanged);
}
// Detects: replacing an NVMI link must preserve the rest of the mixed payload and survive reload.
TEST(NavmeshAuthoring, NaviLinksReplaceOnlySelectedSlots) {
  auto plugin = test::navmesh_writer_fixture();
  auto& record = std::get<Record>(plugin.groups.back().children[0]);
  const auto original_info = record.subrecords.back().data;
  const auto key = test::navmesh_key(0x801);
  for (const auto kind : {NaviLinkKind::edge, NaviLinkKind::preferred_edge, NaviLinkKind::door}) {
    const auto target = kind == NaviLinkKind::door ? test::navmesh_key(0x812) : test::navmesh_key(0x802);
    EXPECT_EQ(set_navi_link(plugin, key, 0, kind, 0, target), ScalarMutationStatus::updated);
    EXPECT_EQ(set_navi_link(plugin, key, 0, kind, 0, target), ScalarMutationStatus::unchanged);
  }
  auto expected = original_info; expected[28] = std::byte{0x02}; expected[36] = std::byte{0x02};
  expected[48] = std::byte{0x12};
  const auto saved = read_plugin(write_plugin(plugin), "Navigation.esp");
  EXPECT_EQ(find_record(saved, key)->subrecords.back().data, expected);
  const auto before = write_plugin(plugin);
  EXPECT_EQ(set_navi_link(plugin, key, 1, NaviLinkKind::edge, 0, test::navmesh_key()), ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(set_navi_link(plugin, key, 0, NaviLinkKind::edge, 1, test::navmesh_key()), ScalarMutationStatus::subrecord_missing);
  EXPECT_THROW(set_navi_link(plugin, key, 0, NaviLinkKind::door, 0, test::navmesh_key(0x813)), schema::ScalarError);
  EXPECT_THROW(set_navi_link(plugin, key, 0, NaviLinkKind::edge, 0, FormKey::parse("000800:Missing.esm")), FormIdError);
  EXPECT_EQ(write_plugin(plugin), before);
  auto& malformed = std::get<Record>(plugin.groups.back().children[0]).subrecords.back().data;
  malformed.pop_back();
  const auto malformed_before = write_plugin(plugin);
  EXPECT_THROW(set_navi_link(plugin, key, 0, NaviLinkKind::edge, 0, test::navmesh_key(0x802)), schema::ScalarError);
  EXPECT_EQ(write_plugin(plugin), malformed_before);
}
// Detects: changing one nested path link must preserve other paths and the road-marker payload.
TEST(NavmeshAuthoring, NaviPathLinkReplacementPreservesOtherBytes) {
  auto plugin = test::navmesh_writer_fixture();
  const auto key = test::navmesh_key(0x801);
  auto before = find_record(plugin, key)->subrecords[2].data;
  EXPECT_EQ(set_navi_path_link(plugin, key, 1, 1, test::navmesh_key(0x802)), ScalarMutationStatus::updated);
  EXPECT_EQ(set_navi_path_link(plugin, key, 1, 1, test::navmesh_key(0x802)), ScalarMutationStatus::unchanged);
  before[20] = std::byte{0x02};
  auto read = read_plugin(write_plugin(plugin), "Navigation.esp");
  EXPECT_EQ(find_record(read, key)->subrecords[2].data, before);
  const auto snapshot = write_plugin(plugin);
  EXPECT_EQ(set_navi_path_link(plugin, key, 2, 0, test::navmesh_key(0x802)), ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(set_navi_path_link(plugin, key, 1, 2, test::navmesh_key(0x802)), ScalarMutationStatus::subrecord_missing);
  EXPECT_THROW(set_navi_path_link(plugin, key, 0, 0, test::navmesh_key(0x813)), schema::ScalarError);
  EXPECT_THROW(set_navi_path_link(plugin, key, 0, 0, FormKey::parse("000800:Missing.esm")), FormIdError);
  EXPECT_EQ(write_plugin(plugin), snapshot);
  auto& record = std::get<Record>(plugin.groups.back().children[0]);
  record.subrecords[2].data.pop_back();
  const auto malformed = write_plugin(plugin);
  EXPECT_THROW(set_navi_path_link(plugin, key, 0, 0, test::navmesh_key(0x802)), schema::ScalarError);
  EXPECT_EQ(write_plugin(plugin), malformed);
}
// Detects: appending a path must raise the count and keep the road-marker tail intact.
TEST(NavmeshAuthoring, NaviPathAppendKeepsEarlierPathsAndAnchors) {
  auto plugin = test::navmesh_writer_fixture();
  const auto key = test::navmesh_key(0x801);
  const auto before = find_record(plugin, key)->subrecords[2].data;
  ASSERT_EQ(add_navi_path(plugin, key, {test::navmesh_key(0x800), test::navmesh_key(0x802)}), ScalarMutationStatus::updated);
  const auto after = find_record(plugin, key)->subrecords[2].data;
  ASSERT_EQ(after.size(), before.size() + 12);
  EXPECT_EQ(after[0], std::byte{3});
  EXPECT_TRUE(std::equal(before.begin() + 4, before.begin() + 24, after.begin() + 4));
  EXPECT_TRUE(std::equal(before.begin() + 24, before.end(), after.begin() + 36));
  const auto saved = read_plugin(write_plugin(plugin), "Navigation.esp");
  EXPECT_EQ(find_record(saved, key)->subrecords[2].data, after);
  EXPECT_EQ(set_navi_path_link(plugin, key, 2, 1, test::navmesh_key(0x800)), ScalarMutationStatus::updated);
  EXPECT_EQ(remove_navi_path(plugin, key, 2), ScalarMutationStatus::updated);
  EXPECT_EQ(find_record(plugin, key)->subrecords[2].data, before);
}
// Detects: removing a path must shift later paths down and leave the road-marker payload intact.
TEST(NavmeshAuthoring, NaviPathRemovalKeepsLaterPathsAndAnchors) {
  auto plugin = test::navmesh_writer_fixture();
  const auto key = test::navmesh_key(0x801);
  const auto before = find_record(plugin, key)->subrecords[2].data;
  EXPECT_EQ(remove_navi_path(plugin, key, 0), ScalarMutationStatus::updated);
  const auto after = find_record(plugin, key)->subrecords[2].data;
  ASSERT_EQ(after.size(), before.size() - 8);
  EXPECT_EQ(after[0], std::byte{1});
  EXPECT_TRUE(std::equal(after.begin() + 4, after.begin() + 16, before.begin() + 12));
  EXPECT_TRUE(std::equal(after.begin() + 16, after.end(), before.begin() + 24));
  const auto saved = read_plugin(write_plugin(plugin), "Navigation.esp");
  EXPECT_EQ(find_record(saved, key)->subrecords[2].data, after);
  EXPECT_EQ(remove_navi_path(plugin, key, 1), ScalarMutationStatus::subrecord_missing);
}
// Detects: refused path edits must not leave a partially rewritten path list behind.
TEST(NavmeshAuthoring, NaviPathAddRejectsInvalidLinksWithoutTouchingBytes) {
  auto plugin = test::navmesh_writer_fixture();
  const auto key = test::navmesh_key(0x801);
  const auto snapshot = write_plugin(plugin);
  EXPECT_THROW(add_navi_path(plugin, key, {}), schema::ScalarError);
  EXPECT_THROW(add_navi_path(plugin, key, {test::navmesh_key(0x813)}), schema::ScalarError);
  EXPECT_EQ(remove_navi_path(plugin, key, 2), ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(write_plugin(plugin), snapshot);
}
TEST(NavmeshAuthoring, UneditedPluginWithNavmeshAndNaviRecordsWritesBackByteIdentical) {
  auto plugin = test::navmesh_writer_fixture();
  ASSERT_NE(find_record(plugin, test::navmesh_key()), nullptr);
  ASSERT_NE(find_record(plugin, test::navmesh_key(0x801)), nullptr);
  const auto original = test::original_bytes(plugin);
  ASSERT_FALSE(original.empty());
  plugin.original_range.clear();
  fo4::visit_records(plugin, [](auto& record) { record.original_range.clear(); });
  EXPECT_EQ(write_plugin(plugin), original);
}
TEST(NavmeshAuthoring, RefusalsKeepSerializedBytesIdentical) {
  auto plugin = test::navmesh_writer_fixture(); const auto before = write_plugin(plugin);
  EXPECT_EQ(set_navmesh_vertex(plugin, test::navmesh_key(), 3, {1, 2, 3}), ScalarMutationStatus::subrecord_missing);
  EXPECT_THROW(set_navmesh_vertex(plugin, test::navmesh_key(), 0, {std::numeric_limits<float>::infinity(), 2, 3}), schema::ScalarError);
  env::NavmeshTriangle triangle{{0, 1, 2}, {-1, -1, -1}, 5, 0xAB, 0};
  EXPECT_THROW(set_navmesh_triangle(plugin, test::navmesh_key(), 0, triangle), schema::ScalarError);
  triangle.traversal = 0xAA; triangle.flags = 0xABCD8092;
  EXPECT_THROW(set_navmesh_triangle(plugin, test::navmesh_key(), 0, triangle), schema::ScalarError);
  triangle.flags = 0xABCD8012; triangle.vertices[0] = 3;
  EXPECT_THROW(set_navmesh_triangle(plugin, test::navmesh_key(), 0, triangle), schema::ScalarError);
  EXPECT_THROW(set_navmesh_door(plugin, test::navmesh_key(), 0, {0, 1, test::navmesh_key(0x813)}), schema::ScalarError);
  EXPECT_THROW(set_navmesh_door(plugin, test::navmesh_key(), 0, {0, 1, {}}), schema::ScalarError);
  EXPECT_THROW(set_navmesh_door(plugin, test::navmesh_key(), 0, {0, 1, FormKey::parse("000800:Missing.esm")}), FormIdError);
  EXPECT_EQ(write_plugin(plugin), before);
}
TEST(NavmeshAuthoring, TriangleFlagChangesRefuseWithoutChangingBytes) {
  for (std::uint32_t bit = 0; bit < 32; ++bit) {
    SCOPED_TRACE(bit);
    auto plugin = test::navmesh_writer_fixture();
    const auto before = write_plugin(plugin);
    env::NavmeshTriangle triangle{{0, 1, 2}, {-1, -1, -1}, 4.5f, 0xAA, 0xABCD8012u ^ (std::uint32_t{1} << bit)};
    EXPECT_THROW(set_navmesh_triangle(plugin, test::navmesh_key(), 0, triangle), schema::ScalarError);
    EXPECT_EQ(write_plugin(plugin), before);
  }
}
TEST(NavmeshAuthoring, EdgeAndDoorIndicesOutsideTheirArraysRefuseWithoutChangingBytes) {
  auto plugin = test::navmesh_writer_fixture(); const auto before = write_plugin(plugin);
  const auto key = test::navmesh_key();
  env::NavmeshTriangle triangle{{2, 1, 0}, {-1, -1, -1}, 6.5f, 0xAA, 0xABCD8012};
  triangle.edges[0] = 1;
  EXPECT_THROW(set_navmesh_triangle(plugin, key, 0, triangle), schema::ScalarError);
  EXPECT_EQ(write_plugin(plugin), before);
  triangle.edges = {-2, -1, -1};
  EXPECT_THROW(set_navmesh_triangle(plugin, key, 0, triangle), schema::ScalarError);
  EXPECT_EQ(write_plugin(plugin), before);
  triangle.edges = {-1, 0, -1};
  EXPECT_THROW(set_navmesh_triangle(plugin, key, 0, triangle), schema::ScalarError);
  EXPECT_EQ(write_plugin(plugin), before);
  EXPECT_THROW(set_navmesh_door(plugin, key, 0, {1, 0x87654321, test::navmesh_key(0x812)}), schema::ScalarError);
  EXPECT_EQ(write_plugin(plugin), before);
  EXPECT_THROW(set_navmesh_door(plugin, key, 0, {-1, 0x87654321, test::navmesh_key(0x812)}), schema::ScalarError);
  EXPECT_EQ(write_plugin(plugin), before);
  triangle.edges = {0, -1, -1};
  EXPECT_EQ(set_navmesh_triangle(plugin, key, 0, triangle), ScalarMutationStatus::updated);
}
TEST(NavmeshAuthoring, FlaggedEdgeSlotRefusesMinusOneWithoutChangingBytes) {
  auto plugin = test::navmesh_writer_fixture(0xFFFF, 0); const auto before = write_plugin(plugin);
  env::NavmeshTriangle triangle{{2, 1, 0}, {-1, -1, -1}, 6.5f, 0xAA, 0xABCD8012};
  EXPECT_THROW(set_navmesh_triangle(plugin, test::navmesh_key(), 0, triangle), schema::ScalarError);
  EXPECT_EQ(write_plugin(plugin), before);
}
TEST(NavmeshAuthoring, UnchangedDanglingTriangleEdgeIsKeptAndChangedOneRefuses) {
  auto plugin = test::navmesh_writer_fixture(1);
  const auto key = test::navmesh_key();
  env::NavmeshTriangle triangle{{2, 1, 0}, {1, -1, -1}, 6.5f, 0xAA, 0xABCD8012};
  EXPECT_EQ(set_navmesh_triangle(plugin, key, 0, triangle), ScalarMutationStatus::updated);
  const auto bytes = write_plugin(plugin);
  const auto read = read_plugin(bytes, "Navigation.esp");
  binary::Cursor cursor(find_record(read, key)->subrecords[0].data);
  cursor.read_bytes(60 + 6); EXPECT_EQ(cursor.read_u16(), 1); EXPECT_EQ(cursor.read_u16(), 0xFFFF);
  triangle.edges[0] = 2;
  EXPECT_THROW(set_navmesh_triangle(plugin, key, 0, triangle), schema::ScalarError);
  EXPECT_EQ(write_plugin(plugin), bytes);
}
TEST(NavmeshAuthoring, MalformedDuplicateAndUnsupportedGeometryFailsClosed) {
  for (const auto mode : {0, 1, 2, 3}) {
    auto plugin = test::navmesh_writer_fixture();
    auto& record = std::get<Record>(plugin.groups[0].children[0]);
    if (mode == 0) record.subrecords.push_back(record.subrecords[0]);
    if (mode == 1) record.subrecords[0].data.pop_back();
    if (mode == 2) record.subrecords[0].data[0] = std::byte{16};
    if (mode == 3) record.header.form_version = 127;
    const auto before = write_plugin(plugin);
    EXPECT_THROW(set_navmesh_vertex(plugin, test::navmesh_key(), 0, {1, 2, 3}), schema::ScalarError);
    EXPECT_EQ(write_plugin(plugin), before);
  }
}
TEST(NavmeshAuthoring, CountedStructuresAndPlacementRefuseGenericAuthoring) {
  auto plugin = test::navmesh_writer_fixture(); const auto before = write_plugin(plugin);
  EXPECT_EQ(add_record_subrecord(plugin, test::navmesh_key(), Signature::from_string("NVNM")), SubrecordAddStatus::not_authorable);
  EXPECT_EQ(remove_record_subrecord(plugin, test::navmesh_key(), Signature::from_string("NVNM"), 0), SubrecordRemoveStatus::not_authorable);
  EXPECT_EQ(create_record(plugin, Signature::from_string("NAVM"), "new").status, RecordCreateStatus::not_authorable);
  EXPECT_EQ(create_record(plugin, Signature::from_string("NAVI"), "new").status, RecordCreateStatus::not_authorable);
  const schema::SubrecordAuthoringConstraint rules[] = {{Signature::from_string("EDID"), 0, 1}};
  EXPECT_EQ(create_record(plugin, Signature::from_string("NAVM"), "new", rules).status, RecordCreateStatus::not_authorable);
  EXPECT_EQ(write_plugin(plugin), before);
}
TEST(NavmeshAuthoring, CAbiExportsValidateInputsAndRoundtrip) {
  const auto source = write_plugin(test::navmesh_writer_fixture(0xffff, 0xffff, true)); radicle_plugin* plugin = nullptr;
  const auto root = std::filesystem::temp_directory_path() /
      ("navmesh_authoring_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(root); const auto path = root / "Navigation.esp";
  { std::ofstream file(path, std::ios::binary); file.write(reinterpret_cast<const char*>(source.data()), static_cast<std::streamsize>(source.size())); }
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK);
  const radicle_form_key key{"Navigation.esp", 0x800};
  const radicle_navmesh_vertex vertex{9, 10, 11};
  EXPECT_EQ(radicle_plugin_set_navmesh_vertex(plugin, key, 2, &vertex), RADICLE_STATUS_OK);
  radicle_navmesh_triangle triangle{{2, 1, 0}, {-1, -1, -1}, 6.5f, 0xAA, 0xABCD8012};
  EXPECT_EQ(radicle_plugin_set_navmesh_triangle(plugin, key, 0, &triangle), RADICLE_STATUS_OK);
  const radicle_navmesh_door_link door{0, 0x87654321, {"Navigation.esp", 0x812}};
  EXPECT_EQ(radicle_plugin_set_navmesh_door(plugin, key, 0, &door), RADICLE_STATUS_OK);
  // Detects: native callers must update the requested NVMI row without changing its siblings.
  // Detects: the C API must reject invalid edge targets and accept an existing NAVM.
  EXPECT_EQ(radicle_plugin_set_navmesh_edge_target(plugin, key, 0, {"Navigation.esp", 0x802}), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_navmesh_edge_target(plugin, key, 0, {"Navigation.esp", 0x813}), RADICLE_STATUS_INVALID_ARGUMENT);
  const radicle_form_key navi{"Navigation.esp", 0x801};
  // Detects: C callers must select the requested nested path and reject invalid targets.
  EXPECT_EQ(radicle_plugin_set_navi_path_link(plugin, navi, 1, 1, {"Navigation.esp", 0x802}), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_navi_path_link(plugin, navi, 1, 2, {"Navigation.esp", 0x802}), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_navi_path_link(plugin, navi, 0, 0, {"Navigation.esp", 0x813}), RADICLE_STATUS_INVALID_ARGUMENT);
  const radicle_form_key target{"Navigation.esp", 0x802};
  EXPECT_EQ(radicle_plugin_set_navi_link(plugin, navi, 0, RADICLE_NAVI_EDGE, 0, target), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_navi_link(plugin, navi, 0, RADICLE_NAVI_PREFERRED_EDGE, 0, target), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_navi_link(plugin, navi, 0, RADICLE_NAVI_DOOR, 0, target), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_navi_link(plugin, navi, 1, RADICLE_NAVI_EDGE, 0, target), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_navi_link(plugin, navi, 0, static_cast<radicle_navi_link_kind>(3), 0, target), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_navi_link(nullptr, navi, 0, RADICLE_NAVI_EDGE, 0, target), RADICLE_STATUS_INVALID_ARGUMENT);
  std::uint8_t* snapshot = nullptr; std::size_t snapshot_size = 0;
  ASSERT_EQ(radicle_plugin_write_bytes(plugin, &snapshot, &snapshot_size), RADICLE_STATUS_OK);
  const std::vector<std::uint8_t> expected(snapshot, snapshot + snapshot_size);
  radicle_free_bytes(snapshot);
  for (std::uint32_t bit = 0; bit < 32; ++bit) {
    SCOPED_TRACE(bit);
    triangle.flags = 0xABCD8012u ^ (std::uint32_t{1} << bit);
    EXPECT_EQ(radicle_plugin_set_navmesh_triangle(plugin, key, 0, &triangle), RADICLE_STATUS_INVALID_ARGUMENT);
  }
  EXPECT_EQ(radicle_plugin_set_navmesh_vertex(plugin, key, 3, &vertex), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_navmesh_vertex(plugin, key, 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  triangle.traversal = 0;
  EXPECT_EQ(radicle_plugin_set_navmesh_triangle(plugin, key, 0, &triangle), RADICLE_STATUS_INVALID_ARGUMENT);
  std::uint8_t* bytes = nullptr; std::size_t size = 0;
  ASSERT_EQ(radicle_plugin_write_bytes(plugin, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(std::vector<std::uint8_t>(bytes, bytes + size), expected);
  const auto parsed = read_plugin(std::as_bytes(std::span{bytes, size}), "Navigation.esp");
  const auto& data = find_record(parsed, test::navmesh_key())->subrecords[0].data;
  binary::Cursor c(data); c.read_bytes(44); EXPECT_EQ(c.read_f32(), 9);
  radicle_free_bytes(bytes); radicle_plugin_destroy(plugin);
  std::filesystem::remove_all(root);
}
}
}  // namespace sec_test_navmesh_authoring
