#include "esm_record_schema_fixture.hpp"
#include "fo4/c_api_lod.h"
#include "fo4/c_api_nif.h"
#include "fo4/environment/environment.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/object_bounds.hpp"
#include "fo4/math/interpolation.hpp"
#include "fo4/navmesh/mesh.hpp"
#include "fo4/nif/structure.hpp"
#include "fo4/plugin/navmesh_structure.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "material_asset_test_support.hpp"
#include "parity/common.hpp"
#include "plugin_bytes.hpp"
#include "temp_data_dir.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <limits>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace test_header_readers_suite {

namespace {

void put_u32(std::vector<std::uint8_t>& bytes, std::uint32_t value) {
  for (int i = 0; i < 4; ++i) bytes.push_back(static_cast<std::uint8_t>((value >> (8 * i)) & 0xFFU));
}

void put_sized(std::vector<std::uint8_t>& bytes, const std::string& text, int prefix) {
  if (prefix == 1) {
    bytes.push_back(static_cast<std::uint8_t>(text.size()));
  } else {
    put_u32(bytes, static_cast<std::uint32_t>(text.size()));
  }
  bytes.insert(bytes.end(), text.begin(), text.end());
}

std::vector<std::uint8_t> fo4_header(const std::vector<std::string>& types) {
  const std::string banner = "Gamebryo File Format, Version 20.2.0.7\n";
  std::vector<std::uint8_t> bytes(banner.begin(), banner.end());
  put_u32(bytes, 0x14020007U);
  bytes.push_back(1);
  put_u32(bytes, 12);
  put_u32(bytes, static_cast<std::uint32_t>(types.size()));
  put_u32(bytes, 130);
  for (const char* text : {"a", "b", "c", "d"}) put_sized(bytes, text, 1);
  bytes.push_back(static_cast<std::uint8_t>(types.size() & 0xFFU));
  bytes.push_back(static_cast<std::uint8_t>((types.size() >> 8) & 0xFFU));
  for (const auto& type : types) put_sized(bytes, type, 4);
  return bytes;
}

std::span<const std::byte> as_bytes(const std::vector<std::uint8_t>& bytes, std::size_t size) {
  return {reinterpret_cast<const std::byte*>(bytes.data()), size};
}

}  // namespace

TEST(NifHeader, ListsTypesAndVersions) {
  const auto bytes = fo4_header({"NiNode", "BSSkin::Instance"});
  const auto info = fo4::nif::read_nif_header(as_bytes(bytes, bytes.size()));
  ASSERT_TRUE(info.readable);
  EXPECT_EQ(info.file_version, 0x14020007U);
  EXPECT_EQ(info.user_version, 12U);
  EXPECT_EQ(info.block_count, 2U);
  ASSERT_EQ(info.block_types.size(), 2U);
  EXPECT_EQ(info.block_types[1], "BSSkin::Instance");
}

TEST(NifHeader, TruncatedTableKeepsEarlierNames) {
  const auto bytes = fo4_header({"NiNode", "NiSkinInstance"});
  const auto info = fo4::nif::read_nif_header(as_bytes(bytes, bytes.size() - 3));
  EXPECT_FALSE(info.readable);
  ASSERT_EQ(info.block_types.size(), 1U);
  EXPECT_EQ(info.block_types[0], "NiNode");
}

TEST(NifHeader, RejectsNonNifAndOldVersions) {
  const std::string text = "not a nif\n";
  const std::vector<std::uint8_t> junk(text.begin(), text.end());
  EXPECT_FALSE(fo4::nif::read_nif_header(as_bytes(junk, junk.size())).readable);
  const std::string old = "Gamebryo File Format, Version 3.0.0.0\n";
  const std::vector<std::uint8_t> old_bytes(old.begin(), old.end());
  EXPECT_FALSE(fo4::nif::read_nif_header(as_bytes(old_bytes, old_bytes.size())).readable);
}

TEST(NifHeader, CApiReturnsNewlineSeparatedNames) {
  const auto bytes = fo4_header({"NiNode", "NiSkinInstance"});
  std::uint32_t file = 0, user = 0, count = 0;
  std::int32_t readable = 0;
  std::uint8_t* names = nullptr;
  std::size_t names_size = 0;
  ASSERT_EQ(radicle_nif_header_read(bytes.data(), bytes.size(), &file, &user, &count, &readable, &names, &names_size),
            RADICLE_STATUS_OK);
  EXPECT_EQ(readable, 1);
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(names), names_size), std::string("NiNode\0NiSkinInstance", 21));
  radicle_free_bytes(names);
  EXPECT_EQ(radicle_nif_header_read(nullptr, 0, &file, &user, &count, &readable, &names, &names_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(LodSettings, CApiDecodesSixteenBytes) {
  std::vector<std::uint8_t> bytes(16, 0);
  bytes[0] = 0xC0;
  bytes[1] = 0xFF;
  bytes[4] = 4;
  bytes[8] = 4;
  bytes[12] = 32;
  std::int32_t x = 0, y = 0, stride = 0, min = 0, max = 0;
  ASSERT_EQ(radicle_lod_settings_read(bytes.data(), bytes.size(), &x, &y, &stride, &min, &max), RADICLE_STATUS_OK);
  EXPECT_EQ(x, -64);
  EXPECT_EQ(y, 0);
  EXPECT_EQ(stride, 4);
  EXPECT_EQ(min, 4);
  EXPECT_EQ(max, 32);
  EXPECT_EQ(radicle_lod_settings_read(bytes.data(), 15, &x, &y, &stride, &min, &max), RADICLE_STATUS_PARSE_ERROR);
}

namespace {

using Skin = fo4::nif::NifSkinScan;

struct SyntheticOptions {
  std::uint32_t file{0x14020007U};
  std::uint32_t user{12};
  std::uint32_t stream{130};
  std::uint32_t blocks{4};
  std::string line{"Gamebryo File Format, Version 20.2.0.7"};
  std::uint8_t endian{1};
  bool bethesda{true};
  std::vector<std::uint8_t> embed{};
};

std::vector<std::uint8_t> synthetic(const std::vector<std::string>& types, const SyntheticOptions& o = {}) {
  std::vector<std::uint8_t> bytes(o.line.begin(), o.line.end());
  bytes.push_back('\n');
  put_u32(bytes, o.file);
  if (o.file >= 0x14000003U) bytes.push_back(o.endian);
  if (o.file >= 0x0A000108U) put_u32(bytes, o.user);
  put_u32(bytes, o.blocks);
  if (o.bethesda) {
    put_u32(bytes, o.stream);
    put_sized(bytes, "Creator", 1);
    if (o.stream > 130) put_u32(bytes, 0);
    put_sized(bytes, "Export one", 1);
    put_sized(bytes, "Export two", 1);
    if (o.stream == 130) put_sized(bytes, "Export three", 1);
  } else if (o.file >= 0x1E000002U) {
    put_u32(bytes, static_cast<std::uint32_t>(o.embed.size()));
    bytes.insert(bytes.end(), o.embed.begin(), o.embed.end());
  }
  bytes.push_back(static_cast<std::uint8_t>(types.size() & 0xFFU));
  bytes.push_back(static_cast<std::uint8_t>((types.size() >> 8) & 0xFFU));
  for (const auto& type : types) put_sized(bytes, type, 4);
  return bytes;
}

std::vector<std::uint8_t> with_tail(std::vector<std::uint8_t> bytes) {
  bytes.insert(bytes.end(), 64, 0xAB);
  return bytes;
}

Skin scan(const std::vector<std::uint8_t>& bytes) { return fo4::nif::scan_nif_skin(as_bytes(bytes, bytes.size())); }

const std::vector<std::string> k_plain{"BSFadeNode", "BSTriShape", "BSLightingShaderProperty", "BSShaderTextureSet"};
const std::vector<std::string> k_with_skin{"BSFadeNode", "BSTriShape", "BSSkin::Instance", "BSSkin::BoneData"};

}  // namespace

TEST(NifSkinScan, SkinInstanceTypeIsSkinAndPlainIsNoSkin) {
  EXPECT_EQ(scan(synthetic(k_with_skin)), Skin::skin);
  EXPECT_EQ(scan(with_tail(synthetic(k_plain))), Skin::no_skin);
}

TEST(NifSkinScan, BoneDataAloneIsNoSkin) {
  EXPECT_EQ(scan(synthetic({"BSFadeNode", "BSSkin::BoneData", "NiSkinData", "NiSkinPartition"})), Skin::no_skin);
}

TEST(NifSkinScan, EverySkinInstanceTypeIsFoundWhereverItSits) {
  for (const std::string type : {"BSSkin::Instance", "NiSkinInstance", "BSDismemberSkinInstance"}) {
    EXPECT_EQ(scan(with_tail(synthetic({"NiNode", type, "NiTriShape"}))), Skin::skin) << type;
    EXPECT_EQ(scan(with_tail(synthetic({"NiNode", "NiTriShape", type}))), Skin::skin) << type;
    EXPECT_EQ(scan(with_tail(synthetic({type}))), Skin::skin) << type;
  }
}

TEST(NifSkinScan, NameIsCutAtItsFirstNul) {
  EXPECT_EQ(scan(with_tail(synthetic({"NiNode", std::string("BSSkin::Instance\0junk", 21)}))), Skin::skin);
  EXPECT_EQ(scan(with_tail(synthetic({"NiNode", std::string("\0BSSkin::Instance", 17)}))), Skin::no_skin);
}

TEST(NifSkinScan, NamesMatchWholeAndCaseSensitively) {
  EXPECT_EQ(scan(synthetic({"BSSkin::Instance2", "bsskin::instance", "NiSkinInstanceX", "XNiSkinInstance"})),
            Skin::no_skin);
}

TEST(NifSkinScan, OtherStreamVersionsKeepTheFieldsInStep) {
  for (const std::uint32_t stream : {100U, 155U, 83U}) {
    SyntheticOptions o;
    o.stream = stream;
    EXPECT_EQ(scan(synthetic(k_with_skin, o)), Skin::skin) << stream;
    EXPECT_EQ(scan(synthetic(k_plain, o)), Skin::no_skin) << stream;
  }
}

TEST(NifSkinScan, OblivionRangeHeaderReadsTheSameFields) {
  SyntheticOptions o;
  o.file = 0x14000005U;
  o.user = 11;
  o.stream = 11;
  o.line = "Gamebryo File Format, Version 20.0.0.5";
  EXPECT_EQ(scan(synthetic(k_with_skin, o)), Skin::skin);
  EXPECT_EQ(scan(synthetic(k_plain, o)), Skin::no_skin);
}

TEST(NifSkinScan, NonBethesda20205HasNoStreamVersionOrExportStrings) {
  SyntheticOptions o;
  o.file = 0x14020005U;
  o.user = 0;
  o.bethesda = false;
  o.line = "Gamebryo File Format, Version 20.2.0.5";
  EXPECT_EQ(scan(synthetic(k_with_skin, o)), Skin::skin);
  EXPECT_EQ(scan(synthetic(k_plain, o)), Skin::no_skin);
}

TEST(NifSkinScan, Version30002SkipsItsEmbeddedData) {
  SyntheticOptions o;
  o.file = 0x1E000002U;
  o.user = 0;
  o.bethesda = false;
  o.line = "Gamebryo File Format, Version 30.0.0.2";
  o.embed = {1, 2, 3, 4, 5};
  EXPECT_EQ(scan(synthetic(k_with_skin, o)), Skin::skin);
  EXPECT_EQ(scan(synthetic(k_plain, o)), Skin::no_skin);
}

TEST(NifSkinScan, HeaderOlderThan5001HasNoTypeListAndIsUnknown) {
  const std::string line = "NetImmerse File Format, Version 4.0.0.2\n";
  std::vector<std::uint8_t> bytes(line.begin(), line.end());
  put_u32(bytes, 0x04000002U);
  put_u32(bytes, 3);
  bytes.insert(bytes.end(), 64, 0);
  EXPECT_EQ(scan(bytes), Skin::unknown);
}

TEST(NifSkinScan, NintendoDsAndBigEndianAreUnknown) {
  const std::string line = "NDSNIF....@....@...., Version 20.2.0.7\n";
  std::vector<std::uint8_t> nds(line.begin(), line.end());
  nds.insert(nds.end(), 64, 0);
  EXPECT_EQ(scan(nds), Skin::unknown);
  SyntheticOptions o;
  o.endian = 0;
  EXPECT_EQ(scan(synthetic(k_with_skin, o)), Skin::unknown);
}

TEST(NifSkinScan, EveryTruncationWithoutSkinIsUnknown) {
  const auto full = synthetic(k_plain);
  EXPECT_EQ(scan(full), Skin::no_skin);
  for (std::size_t length = 0; length < full.size(); ++length) {
    EXPECT_EQ(fo4::nif::scan_nif_skin(as_bytes(full, length)), Skin::unknown) << length;
  }
}

TEST(NifSkinScan, TruncationAfterTheSkinTypeIsStillSkin) {
  const auto full = synthetic({"BSSkin::Instance", "BSTriShape"});
  EXPECT_EQ(fo4::nif::scan_nif_skin(as_bytes(full, full.size() - 8)), Skin::skin);
}

TEST(NifSkinScan, TextAndBinaryThatAreNotANifAreUnknown) {
  for (const std::string text : {"", "hello", "hello\nworld\n", "Gamebryo File Format"}) {
    const std::vector<std::uint8_t> bytes(text.begin(), text.end());
    EXPECT_EQ(scan(bytes), Skin::unknown) << text;
  }
  const std::vector<std::uint8_t> png{0x89, 0x50, 0x4E, 0x47, 0x0D, 0x0A, 0x1A, 0x0A, 0, 0, 0, 0x0D, 0x49, 0x48, 0x44, 0x52};
  EXPECT_EQ(scan(png), Skin::unknown);
  const std::vector<std::uint8_t> one_zero(1, 0);
  EXPECT_EQ(scan(one_zero), Skin::unknown);
}

TEST(NifSkinScan, VersionLineWithNoNewlineIn128BytesIsUnknown) {
  const std::string line = "Gamebryo File Format, Version 20.2.0.7" + std::string(100, ' ');
  std::vector<std::uint8_t> bytes(line.begin(), line.end());
  bytes.insert(bytes.end(), 400, 'x');
  EXPECT_EQ(scan(bytes), Skin::unknown);
}

TEST(NifSkinScan, AbsurdTypeNameLengthIsUnknown) {
  auto full = synthetic({"BSFadeNode"});
  const auto at = full.size() - std::string("BSFadeNode").size() - 4;
  for (std::size_t i = 0; i < 3; ++i) full[at + i] = 0xFF;
  full[at + 3] = 0x7F;
  EXPECT_EQ(scan(full), Skin::unknown);
}

TEST(NifSkinScan, BlocksWithAnEmptyTypeListAreUnknown) {
  SyntheticOptions five;
  five.blocks = 5;
  SyntheticOptions none;
  none.blocks = 0;
  EXPECT_EQ(scan(synthetic({}, five)), Skin::unknown);
  EXPECT_EQ(scan(synthetic({}, none)), Skin::no_skin);
}

TEST(NifSkinScan, CApiReturnsTheScanAndChecksItsArguments) {
  const auto skin = with_tail(synthetic(k_with_skin));
  const auto plain = with_tail(synthetic(k_plain));
  const std::vector<std::uint8_t> junk{'n', 'o', 'p', 'e'};
  std::int32_t scan_value = -1;
  ASSERT_EQ(radicle_nif_skin_scan(skin.data(), skin.size(), &scan_value), RADICLE_STATUS_OK);
  EXPECT_EQ(scan_value, 1);
  ASSERT_EQ(radicle_nif_skin_scan(plain.data(), plain.size(), &scan_value), RADICLE_STATUS_OK);
  EXPECT_EQ(scan_value, 0);
  ASSERT_EQ(radicle_nif_skin_scan(junk.data(), junk.size(), &scan_value), RADICLE_STATUS_OK);
  EXPECT_EQ(scan_value, 2);
  EXPECT_EQ(radicle_nif_skin_scan(nullptr, 0, &scan_value), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(scan_value, 2);
  EXPECT_EQ(radicle_nif_skin_scan(skin.data(), 0, &scan_value), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_skin_scan(skin.data(), skin.size(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

}  // namespace test_header_readers_suite

namespace test_navmesh_plugin_ops_suite {

namespace {
using namespace fo4;
using namespace fo4::navmesh;
using fo4::test::ByteWriter;

FormKey navmesh_key() { return {PluginKey::from_filename("Nav.esp"), LocalFormId{0x800}}; }

Mesh two_triangles() {
  Mesh mesh;
  mesh.parent = 0x810;
  mesh.vertices = {{0, 0, 0}, {100, 0, 0}, {100, 100, 0}, {0, 100, 0}};
  Triangle a;
  a.v = {0, 1, 2};
  Triangle b;
  b.v = {0, 2, 3};
  mesh.triangles = {a, b};
  relink(mesh);
  return mesh;
}

Plugin plugin_with(const Mesh& mesh, bool triangle_map, const Mesh* second = nullptr) {
  ByteWriter out;
  auto record = fo4::test::begin_record(out, "TES4", 1, 0);
  ByteWriter header;
  header.f32(1);
  header.u32(1);
  header.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", header.bytes);
  fo4::test::end_record(out, record);
  auto group = fo4::test::begin_group(out, "NAVM", 0);
  record = fo4::test::begin_record(out, "NAVM", 0, 0x800, 131);
  fo4::test::write_subrecord(out, "NVNM", serialize(mesh));
  if (triangle_map) {
    ByteWriter mnam;
    mnam.u32(0x810);
    mnam.u16(1);
    mnam.u16(0);
    fo4::test::write_subrecord(out, "MNAM", mnam.bytes);
  }
  fo4::test::end_record(out, record);
  if (second != nullptr) {
    record = fo4::test::begin_record(out, "NAVM", 0, 0x801, 131);
    fo4::test::write_subrecord(out, "NVNM", serialize(*second));
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
  auto plugin = read_plugin(out.bytes, "Nav.esp");
  assign_record_form_keys(plugin);
  return plugin;
}

TEST(NavmeshPluginOps, SetGeometryRelinksAndRoundTrips) {
  auto plugin = plugin_with(two_triangles(), false);
  auto mesh = read_mesh(plugin, navmesh_key());
  mesh.vertices.push_back({200, 0, 0});
  auto triangles = mesh.triangles;
  Triangle c;
  c.v = {1, 4, 2};
  triangles.push_back(c);
  set_geometry(plugin, navmesh_key(), mesh.vertices, triangles);
  const auto after = read_mesh(plugin, navmesh_key());
  ASSERT_EQ(after.triangles.size(), 3u);
  EXPECT_EQ(after.triangles[0].edge[1], 2);
  EXPECT_EQ(after.triangles[2].edge[2], 0);
}

TEST(NavmeshPluginOps, TriangleMapBlocksChangingTheTriangleCount) {
  auto plugin = plugin_with(two_triangles(), true);
  auto mesh = read_mesh(plugin, navmesh_key());
  mesh.triangles.pop_back();
  EXPECT_THROW(set_geometry(plugin, navmesh_key(), mesh.vertices, mesh.triangles), NavmeshError);
  EXPECT_EQ(read_mesh(plugin, navmesh_key()).triangles.size(), 2u);
}

TEST(NavmeshPluginOps, InvalidIndexIsRefusedAndLeavesThePluginUntouched) {
  auto plugin = plugin_with(two_triangles(), false);
  auto mesh = read_mesh(plugin, navmesh_key());
  mesh.triangles[0].v[0] = 9;
  EXPECT_THROW(set_geometry(plugin, navmesh_key(), mesh.vertices, mesh.triangles), NavmeshError);
  EXPECT_EQ(read_mesh(plugin, navmesh_key()).triangles[0].v[0], 0);
}

TEST(NavmeshPluginOps, CheckReportsAnInvertedTriangle) {
  auto mesh = two_triangles();
  std::swap(mesh.triangles[1].v[1], mesh.triangles[1].v[2]);
  auto plugin = plugin_with(mesh, false);
  const auto issues = check_navmesh(plugin, navmesh_key());
  const auto inverted = std::count_if(issues.begin(), issues.end(), [](const Issue& i) { return i.kind == IssueKind::inverted; });
  EXPECT_EQ(inverted, 1);
}

TEST(NavmeshPluginOps, FindCoverWritesCoversForBoundaryEdges) {
  auto plugin = plugin_with(two_triangles(), false);
  const auto count = find_cover_edges(plugin, navmesh_key());
  EXPECT_EQ(count, 4u);
  EXPECT_EQ(read_mesh(plugin, navmesh_key()).covers.size(), 4u);
}

TEST(NavmeshPluginOps, CoverEdgeEditsAreWrittenAndARefusedBatchLeavesThePluginUntouched) {
  auto plugin = plugin_with(two_triangles(), true);
  const std::vector<CoverEdit> add{{0, 0, true, std::nullopt}, {1, 1, true, std::array<std::uint8_t, 4>{30, 2, 0, 0}}};
  const auto stats = edit_cover_edges(plugin, navmesh_key(), add);
  EXPECT_EQ(stats.added, 2u);
  auto mesh = read_mesh(plugin, navmesh_key());
  ASSERT_EQ(mesh.covers.size(), 2u);
  ASSERT_TRUE(cover_at(mesh, 1, 1).has_value());
  EXPECT_EQ(mesh.covers[*cover_at(mesh, 1, 1)].data[0], 30);
  EXPECT_NE(mesh.triangles[1].flags & 0x20000u, 0u);

  const std::vector<CoverEdit> refused{{0, 0, false, std::nullopt}, {0, 2, true, std::nullopt}};
  EXPECT_THROW(edit_cover_edges(plugin, navmesh_key(), refused), NavmeshError);
  EXPECT_EQ(read_mesh(plugin, navmesh_key()).covers.size(), 2u);

  edit_cover_edges(plugin, navmesh_key(), std::vector<CoverEdit>{{0, 0, false, std::nullopt}});
  mesh = read_mesh(plugin, navmesh_key());
  ASSERT_EQ(mesh.covers.size(), 1u);
  EXPECT_FALSE(cover_at(mesh, 0, 0).has_value());
  EXPECT_EQ(mesh.triangles[0].flags & k_flag_cover_mask, 0u);
}

TEST(NavmeshPluginOps, DeleteRefusesAMastersNavmeshAndRemovesOwnOnes) {
  auto plugin = plugin_with(two_triangles(), false);
  const FormKey vanilla{PluginKey::from_filename("Fallout4.esm"), LocalFormId{0x800}};
  const auto env = env::Environment::from_plugins({plugin});
  EXPECT_THROW(delete_navmesh(plugin, env, vanilla), NavmeshError);
  EXPECT_FALSE(owns_navmesh(plugin, vanilla));
  delete_navmesh(plugin, env, navmesh_key());
  EXPECT_THROW(read_mesh(plugin, navmesh_key()), NavmeshError);
}

TEST(NavmeshPluginOps, DeleteDropsThePortalLinksOtherNavmeshesHaveToIt) {
  auto right = two_triangles();
  for (auto& v : right.vertices) v[0] += 100;
  ASSERT_GT(link_borders(right, 0x800, two_triangles(), k_border_tolerance), 0u);
  auto plugin = plugin_with(two_triangles(), false, &right);
  const FormKey other{PluginKey::from_filename("Nav.esp"), LocalFormId{0x801}};
  ASSERT_FALSE(read_mesh(plugin, other).links.empty());
  delete_navmesh(plugin, env::Environment::from_plugins({plugin}), navmesh_key());
  const auto after = read_mesh(plugin, other);
  EXPECT_TRUE(std::none_of(after.links.begin(), after.links.end(), [](const EdgeLink& l) { return l.navmesh == 0x800; }));
}

std::vector<std::byte> world_plugin(bool with_master) {
  ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", with_master ? 0x80 : 0, 0, 131);
  ByteWriter hedr;
  hedr.f32(1);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (with_master) {
    fo4::test::write_subrecord(out, "MAST", std::string_view{"Base.esm\0", 9});
    fo4::test::write_subrecord(out, "DATA", std::string_view{"\0\0\0\0\0\0\0\0", 8});
  }
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "WRLD", 0);
  const auto world = fo4::test::begin_record(out, "WRLD", 0, 0x800, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"TestWorld\0", 10});
  fo4::test::end_record(out, world);
  fo4::test::end_group(out, group);
  return out.bytes;
}

TEST(NavmeshPluginOps, FinalizeOverridesAMasterNeighbourThatNeedsABackLink) {
  const auto world = FormKey::parse("000800:Base.esm");
  auto base = read_plugin(world_plugin(false), "Base.esm");
  const auto home = fo4::forms::create_exterior_cell(
      base, fo4::forms::ExteriorCellCreation{.worldspace = world, .x = 0, .y = 0, .editor_id = std::string_view{"Home"}});
  const auto east = fo4::forms::create_exterior_cell(
      base, fo4::forms::ExteriorCellCreation{.worldspace = world, .x = 1, .y = 0, .editor_id = std::string_view{"East"}});
  const auto east_navmesh = create_navmesh(base, east);
  auto right = two_triangles();
  for (auto& v : right.vertices) v[0] += 100;
  set_geometry(base, east_navmesh, right.vertices, right.triangles);

  fo4::test::TempDataDir dir;
  dir.write("Base.esm", fo4::write_plugin(base), 0);
  const std::vector<std::filesystem::path> paths{dir.path() / "Base.esm"};
  const auto env = env::Environment::load(paths);

  auto patch = read_plugin(world_plugin(true), "Patch.esp");
  const auto ours = create_navmesh_in_cell(patch, env, home);
  const auto left = two_triangles();
  set_geometry(patch, ours, left.vertices, left.triangles);

  const auto stats = finalize_navmesh(patch, env, home, ours);

  EXPECT_GT(stats.border_links, 0u);
  ASSERT_EQ(stats.neighbours.size(), 1u);
  EXPECT_EQ(stats.neighbours[0], east_navmesh);
  const auto overridden = read_mesh(patch, east_navmesh);
  EXPECT_TRUE(std::any_of(overridden.links.begin(), overridden.links.end(),
                          [](const EdgeLink& l) { return l.type == 0 && l.navmesh != 0; }));
  EXPECT_TRUE(read_mesh(base, east_navmesh).links.empty());
}

TEST(NavmeshPluginOps, FinalizeRebuildsPortalLinksToSameCellNavmeshes) {
  const auto world = FormKey::parse("000800:Base.esm");
  auto base = read_plugin(world_plugin(false), "Base.esm");
  const auto home = fo4::forms::create_exterior_cell(
      base, fo4::forms::ExteriorCellCreation{.worldspace = world, .x = 0, .y = 0, .editor_id = std::string_view{"Home"}});
  const auto sibling = create_navmesh(base, home);
  auto right = two_triangles();
  for (auto& v : right.vertices) v[0] += 100;
  set_geometry(base, sibling, right.vertices, right.triangles);

  fo4::test::TempDataDir dir;
  dir.write("Base.esm", fo4::write_plugin(base), 0);
  const std::vector<std::filesystem::path> paths{dir.path() / "Base.esm"};
  const auto env = env::Environment::load(paths);

  auto patch = read_plugin(world_plugin(true), "Patch.esp");
  const auto ours = create_navmesh_in_cell(patch, env, home);
  const auto left = two_triangles();
  set_geometry(patch, ours, left.vertices, left.triangles);

  const auto stats = finalize_navmesh(patch, env, home, ours);

  EXPECT_GT(stats.border_links, 0u);
  const auto mesh = read_mesh(patch, ours);
  EXPECT_TRUE(std::any_of(mesh.links.begin(), mesh.links.end(),
                          [](const EdgeLink& l) { return l.type == 0 && l.navmesh != 0; }));
  const auto again = finalize_navmesh(patch, env, home, ours);
  EXPECT_EQ(again.border_links, stats.border_links);

  const auto portal = [](const EdgeLink& l) { return l.type == 0; };
  const auto linked = read_mesh(patch, sibling);
  ASSERT_TRUE(std::any_of(linked.links.begin(), linked.links.end(), portal));
  auto moved = left;
  for (auto& v : moved.vertices) v[0] -= 300;
  set_geometry(patch, ours, moved.vertices, moved.triangles);
  EXPECT_EQ(finalize_navmesh(patch, env, home, ours).border_links, 0u);
  const auto after = read_mesh(patch, sibling);
  EXPECT_TRUE(std::none_of(after.links.begin(), after.links.end(), portal));
}

std::vector<SoupTriangle> floor_at(float z) {
  return {{{Vertex{0, 0, z}, Vertex{100, 0, z}, Vertex{0, 100, z}}}};
}

TEST(NavmeshCollect, PlaceSoupAppliesScaleAndPosition) {
  const auto placed = place_soup(std::vector<SoupTriangle>{{{Vertex{0, 0, 0}, Vertex{1, 0, 0}, Vertex{0, 1, 0}}}},
                                 {10, 0, 0}, {0, 0, 0}, 2.0f);
  ASSERT_EQ(placed.size(), 1u);
  EXPECT_NEAR(placed[0].p[1][0], 12.0f, 1e-4f);
  EXPECT_NEAR(placed[0].p[2][1], 2.0f, 1e-4f);
  EXPECT_NEAR(placed[0].p[0][0], 10.0f, 1e-4f);
}

TEST(NavmeshCollect, GroundBelowFindsTheHighestSurfaceUnderTheReach) {
  auto soup = floor_at(0.0f);
  const auto upper = floor_at(50.0f);
  soup.insert(soup.end(), upper.begin(), upper.end());
  EXPECT_NEAR(*ground_below(soup, 10, 10, 60, 0), 50.0f, 1e-3f);
  EXPECT_NEAR(*ground_below(soup, 10, 10, 10, 0), 0.0f, 1e-3f);
  EXPECT_NEAR(*ground_below(soup, 10, 10, 10, 45), 50.0f, 1e-3f);
  EXPECT_FALSE(ground_below(soup, 90, 90, 60, 0).has_value());
  EXPECT_FALSE(ground_below(soup, 10, 10, -5, 0).has_value());
}

TEST(NavmeshCollect, CellBoundsUseTheGridForExteriorsAndTheSoupForInteriors) {
  CellSoup exterior;
  exterior.grid = std::make_pair(-3, 5);
  const auto b = cell_bounds(exterior);
  EXPECT_FLOAT_EQ(b.min[0], -12288.0f);
  EXPECT_FLOAT_EQ(b.max[1], 24576.0f);
  CellSoup interior;
  interior.interior = true;
  interior.triangles = floor_at(3.0f);
  const auto i = cell_bounds(interior);
  EXPECT_FLOAT_EQ(i.max[0], 100.0f);
  EXPECT_FLOAT_EQ(i.min[2], 3.0f);
}

}  // namespace

}  // namespace test_navmesh_plugin_ops_suite

namespace test_object_bounds_suite {

namespace {

using Bytes = std::vector<std::byte>;
using fo4::forms::ObjectBounds;
using fo4::forms::ObjectBoundsWrite;
using fo4::test::scope::zstring;

const fo4::FormKey k_key = fo4::FormKey::parse("000800:Cond.esp");

Bytes obnd(std::array<std::int16_t, 6> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.u16(static_cast<std::uint16_t>(value));
  return out.bytes;
}

std::vector<std::string> signatures(const fo4::Plugin& plugin) {
  std::vector<std::string> out;
  for (const auto& subrecord : fo4::find_record(plugin, k_key)->subrecords) out.push_back(subrecord.signature.to_string());
  return out;
}

void expect_bounds(const std::optional<ObjectBounds>& actual, std::array<std::int16_t, 6> expected) {
  ASSERT_TRUE(actual.has_value());
  EXPECT_EQ((std::array<std::int16_t, 6>{actual->min_x, actual->min_y, actual->min_z, actual->max_x, actual->max_y,
                                         actual->max_z}),
            expected);
}

}  // namespace

// Invariant: this test must fail when the plain mesh frame is not turned back into NIF axes or the units are not game units.
TEST(ObjectBounds, ModelBoundsCoverTheTransformedShapeInGameUnitsAndNifAxes) {
  const auto nif = fo4::nif::read_nif(mesh_plain_fixture::rigid_nif(mesh_plain_fixture::rotated_z_xf()));
  expect_bounds(fo4::nif::model_object_bounds(nif), {8, 20, 30, 10, 22, 30});
}

TEST(ObjectBounds, ExtentIsRoundedOutwardClampedAndRejectedWhenInvertedOrNotFinite) {
  expect_bounds(fo4::forms::object_bounds_from_extent({-1.5, 0.0, 2.1}, {3.2, 4.0, 2.9}), {-2, 0, 2, 4, 4, 3});
  expect_bounds(fo4::forms::object_bounds_from_extent({-1e9, 0.0, 0.0}, {1e9, 0.0, 0.0}), {-32768, 0, 0, 32767, 0, 0});
  EXPECT_FALSE(fo4::forms::object_bounds_from_extent({1.0, 0.0, 0.0}, {0.0, 0.0, 0.0}).has_value());
  const double nan = std::numeric_limits<double>::quiet_NaN();
  EXPECT_FALSE(fo4::forms::object_bounds_from_extent({nan, 0.0, 0.0}, {0.0, 0.0, 0.0}).has_value());
}

// Invariant: this test must fail when an existing OBND moves or duplicates, when a missing one lands before EDID, or when a record type without OBND gains one.
TEST(ObjectBounds, WriterReplacesInsertsAndRefusesRecordsWithoutBounds) {
  auto existing = fo4::test::scope::make_plugin("STAT", {{"OBND", obnd({0, 0, 0, 1, 1, 1})}, {"MODL", zstring("a.nif")}});
  const ObjectBounds bounds{-5, -6, -7, 5, 6, 7};
  EXPECT_EQ(fo4::forms::set_object_bounds(existing, k_key, bounds), ObjectBoundsWrite::written);
  auto reread = fo4::read_plugin(fo4::write_plugin(existing), "Cond.esp");
  EXPECT_EQ(signatures(reread), (std::vector<std::string>{"EDID", "OBND", "MODL"}));
  expect_bounds(fo4::forms::read_object_bounds(*fo4::find_record(reread, k_key)), {-5, -6, -7, 5, 6, 7});
  EXPECT_EQ(fo4::forms::set_object_bounds(reread, k_key, bounds), ObjectBoundsWrite::unchanged);

  auto missing = fo4::test::scope::make_plugin("MISC", {{"FULL", zstring("Thing")}, {"MODL", zstring("b.nif")}});
  EXPECT_FALSE(fo4::forms::read_object_bounds(*fo4::find_record(missing, k_key)).has_value());
  EXPECT_EQ(fo4::forms::set_object_bounds(missing, k_key, bounds), ObjectBoundsWrite::written);
  EXPECT_EQ(signatures(fo4::read_plugin(fo4::write_plugin(missing), "Cond.esp")),
            (std::vector<std::string>{"EDID", "OBND", "FULL", "MODL"}));

  auto global = fo4::test::scope::make_plugin("GLOB", {{"FNAM", Bytes{std::byte{'f'}}}});
  EXPECT_FALSE(fo4::forms::takes_object_bounds(fo4::Signature::from_string("GLOB")));
  EXPECT_TRUE(fo4::forms::takes_object_bounds(fo4::Signature::from_string("STAT")));
  EXPECT_EQ(fo4::forms::set_object_bounds(global, k_key, bounds), ObjectBoundsWrite::unsupported_record);
  EXPECT_EQ(fo4::forms::set_object_bounds(global, fo4::FormKey::parse("000900:Cond.esp"), bounds),
            ObjectBoundsWrite::record_missing);
}

TEST(ObjectBounds, ArmorUsesItsWorldModelAndOthersUseModl) {
  const auto armor = fo4::test::scope::make_plugin("ARMO", {{"MOD2", zstring("")}, {"MOD4", zstring("female.nif")}});
  EXPECT_EQ(fo4::forms::object_bounds_model(*fo4::find_record(armor, k_key)), std::optional<std::string>{"female.nif"});
  const auto weapon = fo4::test::scope::make_plugin("WEAP", {{"MODL", zstring("gun.nif")}});
  EXPECT_EQ(fo4::forms::object_bounds_model(*fo4::find_record(weapon, k_key)), std::optional<std::string>{"gun.nif"});
  const auto bare = fo4::test::scope::make_plugin("MISC", {{"FULL", zstring("x")}});
  EXPECT_FALSE(fo4::forms::object_bounds_model(*fo4::find_record(bare, k_key)).has_value());
}

}  // namespace test_object_bounds_suite

namespace test_parity_dds_suite {

TEST(ParityDds, Dx10HeaderLongerThanTheFileIsNotAPayload) {
  std::vector<std::byte> dds(140);
  std::memcpy(dds.data(), "DDS ", 4);
  std::memcpy(dds.data() + 84, "DX10", 4);
  EXPECT_EQ(radicle_parity::dds_payload(dds), "-");
}

}  // namespace test_parity_dds_suite

namespace test_pchip_suite {

using fo4::math::InterpolationError;
using fo4::math::pchip;

namespace {

float at(std::span<const float> xs, std::span<const float> ys, float x) {
  return pchip(xs, ys, x);
}

}  // namespace

// Detects: a pchip that must reproduce a linear table exactly on every interval and endpoint.
TEST(Pchip, InterpolatesALinearTableExactly) {
  const std::array<float, 4> xs{0.0f, 1.0f, 2.0f, 3.0f};
  const std::array<float, 4> ys{0.0f, 2.0f, 4.0f, 6.0f};
  EXPECT_FLOAT_EQ(at(xs, ys, 0.5f), 1.0f);
  EXPECT_FLOAT_EQ(at(xs, ys, 1.5f), 3.0f);
  EXPECT_FLOAT_EQ(at(xs, ys, 2.5f), 5.0f);
  EXPECT_FLOAT_EQ(at(xs, ys, 1.0f), 2.0f);
  EXPECT_FLOAT_EQ(at(xs, ys, 2.0f), 4.0f);
}

// Detects: a monotone table that must stay monotone and must not overshoot between samples.
TEST(Pchip, KeepsAMonotoneTableMonotone) {
  const std::array<float, 6> xs{0.0f, 1.0f, 2.0f, 3.0f, 4.0f, 5.0f};
  const std::array<float, 6> ys{0.0f, 0.1f, 0.15f, 1.2f, 1.25f, 5.0f};
  float previous = ys.front();
  for (int step = 0; step <= 100; ++step) {
    const float x = static_cast<float>(step) / 20.0f;
    const float value = at(xs, ys, x);
    EXPECT_GE(value + 1e-4f, previous) << x;
    EXPECT_LE(value, 5.0f + 1e-4f) << x;
    EXPECT_GE(value, -1e-4f) << x;
    previous = value;
  }
  for (std::size_t interval = 0; interval + 1 < xs.size(); ++interval) {
    const float low = std::min(ys[interval], ys[interval + 1]);
    const float high = std::max(ys[interval], ys[interval + 1]);
    for (int step = 1; step < 20; ++step) {
      const float x = xs[interval] + (xs[interval + 1] - xs[interval]) * static_cast<float>(step) / 20.0f;
      const float value = at(xs, ys, x);
      EXPECT_GE(value + 1e-4f, low) << x;
      EXPECT_LE(value - 1e-4f, high) << x;
    }
  }
}

// Detects: a query outside the table that must clamp to the end values instead of extrapolating.
TEST(Pchip, ClampsOutsideTheSampleRange) {
  const std::array<float, 3> xs{-1.0f, 0.0f, 1.0f};
  const std::array<float, 3> ys{10.0f, 20.0f, 40.0f};
  EXPECT_FLOAT_EQ(at(xs, ys, -5.0f), 10.0f);
  EXPECT_FLOAT_EQ(at(xs, ys, 5.0f), 40.0f);
}

// Detects: a two-sample table that must interpolate linearly.
TEST(Pchip, InterpolatesTwoSamplesLinearly) {
  const std::array<float, 2> xs{1.0f, 3.0f};
  const std::array<float, 2> ys{10.0f, 20.0f};
  EXPECT_FLOAT_EQ(at(xs, ys, 2.0f), 15.0f);
  EXPECT_FLOAT_EQ(at(xs, ys, 2.5f), 17.5f);
}

// Detects: malformed tables and non-finite values that must be refused, not silently extrapolated.
TEST(Pchip, RejectsInvalidTables) {
  const std::array<float, 2> two{0.0f, 1.0f};
  const std::array<float, 3> three{0.0f, 1.0f, 2.0f};
  EXPECT_THROW(at(two, three, 0.5f), InterpolationError);
  EXPECT_THROW(at(std::span<const float>(two).first(1), std::span<const float>(two).first(1), 0.5f),
               InterpolationError);
  const std::array<float, 3> duplicate{0.0f, 0.0f, 1.0f};
  EXPECT_THROW(at(duplicate, three, 0.5f), InterpolationError);
  const std::array<float, 3> decreasing{0.0f, 2.0f, 1.0f};
  EXPECT_THROW(at(decreasing, three, 0.5f), InterpolationError);
  const auto nan = std::numeric_limits<float>::quiet_NaN();
  const std::array<float, 3> bad_x{0.0f, nan, 2.0f};
  EXPECT_THROW(at(bad_x, three, 0.5f), InterpolationError);
  const std::array<float, 3> bad_y{0.0f, std::numeric_limits<float>::infinity(), 2.0f};
  EXPECT_THROW(at(three, bad_y, 0.5f), InterpolationError);
  EXPECT_THROW(at(three, three, nan), InterpolationError);
}

}  // namespace test_pchip_suite
