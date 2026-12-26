#include "esm_test_helpers.hpp"
#include "env_node_fixture.hpp"
#include "fo4/c_api_cell.h"
#include "fo4/c_api_env.h"
#include "fo4/environment/cell_view.hpp"
#include "fo4/environment/terrain.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/land/height_image.hpp"
#include "temp_data_dir.hpp"
#include <filesystem>
#include <fstream>
#include <memory>
#include <zlib.h>

namespace sec_test_cell_view {
namespace {
void write_tes4(fo4::test::ByteWriter& out, std::uint32_t flags, bool with_master) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0, 131);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (with_master) {
    fo4::test::write_subrecord(out, "MAST", std::string_view{"Base.esm\0", 9});
    fo4::test::write_subrecord(out, "DATA", std::string_view{"\0\0\0\0\0\0\0\0", 8});
  }
  fo4::test::end_record(out, tes4);
}
std::vector<std::byte> worldspace_plugin(std::uint32_t tes4_flags, bool with_master) {
  fo4::test::ByteWriter out;
  write_tes4(out, tes4_flags, with_master);
  const auto wrld_group = fo4::test::begin_group(out, "WRLD", 0);
  const auto wrld = fo4::test::begin_record(out, "WRLD", 0, 0x00000800, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"TestWorld\0", 10});
  fo4::test::end_record(out, wrld);
  fo4::test::end_group(out, wrld_group);
  return out.bytes;
}
std::vector<std::byte> one_byte_data_interior_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x900, 1.0f, 0, 131);
  const auto cell_group = fo4::test::begin_group(out, "CELL", 0);
  const auto block = fo4::test::begin_group(out, std::string_view{"\0\0\0\0", 4}, 2);
  const auto sub_block = fo4::test::begin_group(out, std::string_view{"\0\0\0\0", 4}, 3);
  const auto cell = fo4::test::begin_record(out, "CELL", 0, 0x900, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"OneByteCell\0", 12});
  fo4::test::write_subrecord(out, "DATA", std::string_view{"\x01", 1});
  fo4::test::end_record(out, cell);
  fo4::test::end_group(out, sub_block);
  fo4::test::end_group(out, block);
  fo4::test::end_group(out, cell_group);
  return out.bytes;
}
struct RefSpec {
  std::string_view signature;
  std::uint32_t form_id;
  std::uint32_t base;
  float x;
  std::uint32_t flags;
  std::vector<std::byte> xprm{};
  std::vector<std::byte> xbsd{};
};
struct CellSpec {
  std::uint32_t form_id;
  std::vector<RefSpec> refs;
};
constexpr std::int32_t k_cell_children = static_cast<std::int32_t>(fo4::GroupType::cell_children);
constexpr std::int32_t k_cell_temporary = static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children);
void write_zstring(fo4::test::ByteWriter& out, std::string_view signature, std::string text) {
  text.push_back('\0');
  fo4::test::write_subrecord(out, signature, std::string_view{text});
}
void write_model_record(fo4::test::ByteWriter& out, std::string_view type, std::uint32_t form_id, std::string_view model_signature, const std::string& model) {
  const auto record = fo4::test::begin_record(out, type, 0, form_id);
  if (!model.empty()) write_zstring(out, model_signature, model);
  fo4::test::end_record(out, record);
}
void write_model_base(fo4::test::ByteWriter& out, std::string_view type, std::uint32_t form_id, std::string_view model_signature, const std::string& model) {
  const auto top = fo4::test::begin_group(out, type, 0);
  write_model_record(out, type, form_id, model_signature, model);
  fo4::test::end_group(out, top);
}
std::size_t begin_children(fo4::test::ByteWriter& out, std::int32_t type, std::uint32_t owner) {
  const auto group = fo4::test::begin_group(out, "CELL", type);
  out.patch_u32(group + 8, owner);
  return group;
}
void write_reference(fo4::test::ByteWriter& out, const RefSpec& ref) {
  const auto record = fo4::test::begin_record(out, ref.signature, ref.flags, ref.form_id);
  if (ref.base != 0) {
    fo4::test::ByteWriter name;
    name.u32(ref.base);
    fo4::test::write_subrecord(out, "NAME", name.bytes);
  }
  fo4::test::ByteWriter transform;
  transform.f32(ref.x);
  for (int index = 1; index < 6; ++index) transform.f32(0.0f);
  fo4::test::write_subrecord(out, "DATA", transform.bytes);
  if (!ref.xprm.empty()) fo4::test::write_subrecord(out, "XPRM", ref.xprm);
  if (!ref.xbsd.empty()) fo4::test::write_subrecord(out, "XBSD", ref.xbsd);
  fo4::test::end_record(out, record);
}
void write_cells(fo4::test::ByteWriter& out, const std::vector<CellSpec>& cells) {
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto block = fo4::test::begin_group(out, std::string_view{"\0\0\0\0", 4}, 2);
  const auto sub_block = fo4::test::begin_group(out, std::string_view{"\0\0\0\0", 4}, 3);
  for (const auto& cell : cells) {
    const auto record = fo4::test::begin_record(out, "CELL", 0, cell.form_id);
    fo4::test::write_subrecord(out, "DATA", std::string_view{"\x01\0", 2});
    fo4::test::end_record(out, record);
    const auto children = begin_children(out, k_cell_children, cell.form_id);
    const auto temporary = begin_children(out, k_cell_temporary, cell.form_id);
    for (const auto& ref : cell.refs) write_reference(out, ref);
    fo4::test::end_group(out, temporary);
    fo4::test::end_group(out, children);
  }
  fo4::test::end_group(out, sub_block);
  fo4::test::end_group(out, block);
  fo4::test::end_group(out, top);
}
void write_scol_part(fo4::test::ByteWriter& out, std::uint32_t static_id, std::size_t placements) {
  fo4::test::ByteWriter onam;
  onam.u32(static_id);
  fo4::test::write_subrecord(out, "ONAM", onam.bytes);
  if (placements == 0) return;
  fo4::test::ByteWriter data;
  for (std::size_t index = 0; index < placements; ++index) { for (int field = 0; field < 7; ++field) data.f32(static_cast<float>(index)); }
  fo4::test::write_subrecord(out, "DATA", data.bytes);
}
void write_texture_set(fo4::test::ByteWriter& out, std::uint32_t form_id, const std::array<std::int16_t, 6>& bounds, const std::string& diffuse,
                       float min_width, float min_height) {
  const auto record = fo4::test::begin_record(out, "TXST", 0, form_id);
  fo4::test::ByteWriter obnd;
  for (const auto value : bounds) obnd.u16(static_cast<std::uint16_t>(value));
  fo4::test::write_subrecord(out, "OBND", obnd.bytes);
  if (!diffuse.empty()) write_zstring(out, "TX00", diffuse);
  fo4::test::ByteWriter dodt;
  dodt.f32(min_width);
  dodt.f32(min_width);
  dodt.f32(min_height);
  dodt.f32(min_height);
  for (int index = 0; index < 20; ++index) dodt.u8(0);
  fo4::test::write_subrecord(out, "DODT", dodt.bytes);
  fo4::test::end_record(out, record);
}
struct LoadedCells {
  fo4::env::Environment env;
  fo4::FormKey world;
  fo4::FormKey negative;
  fo4::FormKey low;
  fo4::FormKey high;
  fo4::FormKey vault;
};
LoadedCells load_cells() {
  fo4::test::TempDataDir dir;
  auto base = fo4::read_plugin(worldspace_plugin(0, false), "Base.esm");
  const auto world = fo4::FormKey::parse("000800:Base.esm");
  const auto negative = fo4::forms::create_exterior_cell( base, fo4::forms::ExteriorCellCreation{
          .worldspace = world, .x = -1, .y = -1, .editor_id = std::string_view{"NegativeCell"}, });
  const auto low = fo4::forms::create_exterior_cell( base, fo4::forms::ExteriorCellCreation{
          .worldspace = world, .x = 1, .y = 2, .editor_id = std::string_view{"LowCell"}, });
  const auto vault = fo4::forms::create_interior_cell(base, "VaultCell");
  dir.write("Base.esm", fo4::write_plugin(base), 0);
  auto patch = fo4::read_plugin(worldspace_plugin(0x80, true), "Patch.esp");
  const auto high = fo4::forms::create_exterior_cell( patch, fo4::forms::ExteriorCellCreation{
          .worldspace = world, .x = 1, .y = 2, .editor_id = std::string_view{"HighCell"}, });
  dir.write("Patch.esp", fo4::write_plugin(patch), 1);
  const std::vector<std::filesystem::path> paths{dir.path() / "Base.esm", dir.path() / "Patch.esp"};
  return {fo4::env::Environment::load(paths), world, negative, low, high, vault};
}
fo4::env::Environment load_plugins(const std::vector<std::pair<std::string, const fo4::Plugin*>>& plugins) {
  fo4::test::TempDataDir dir;
  std::vector<std::filesystem::path> paths;
  int rank = 0;
  for (const auto& [name, plugin] : plugins) {
    dir.write(name, fo4::write_plugin(*plugin), rank++);
    paths.push_back(dir.path() / name);
  }
  return fo4::env::Environment::load(paths);
}
fo4::FormKey add_exterior_cell(fo4::Plugin& plugin, const fo4::FormKey& world, std::int32_t x, std::int32_t y, std::string_view editor_id) {
  return fo4::forms::create_exterior_cell( plugin, fo4::forms::ExteriorCellCreation{.worldspace = world, .x = x, .y = y, .editor_id = editor_id});
}
}  // namespace
TEST(CellView, ResolvesFormKeyAndEditorIdCaseInsensitively) {
  const auto cells = load_cells();
  EXPECT_EQ(fo4::env::resolve_cell_id(cells.env, cells.vault.to_string()), cells.vault);
  EXPECT_EQ(fo4::env::resolve_cell_id(cells.env, "vaultcell"), cells.vault);
  EXPECT_EQ(fo4::env::resolve_cell_id(cells.env, "VAULTCELL"), cells.vault);
  EXPECT_EQ(fo4::env::resolve_cell_id(cells.env, cells.high.to_string()), cells.high);
  EXPECT_EQ(fo4::env::resolve_worldspace_id(cells.env, "testworld"), cells.world);
  EXPECT_EQ(fo4::env::resolve_worldspace_id(cells.env, cells.world.to_string()), cells.world);
}
TEST(CellView, MalformedFormKeyReturnsNullopt) {
  const auto cells = load_cells();
  EXPECT_FALSE(fo4::env::resolve_cell_id(cells.env, "").has_value());
  EXPECT_FALSE(fo4::env::resolve_cell_id(cells.env, "000902:").has_value());
  EXPECT_FALSE(fo4::env::resolve_cell_id(cells.env, ":Base.esm").has_value());
  EXPECT_FALSE(fo4::env::resolve_cell_id(cells.env, "ZZZZZZ:Base.esm").has_value());
  EXPECT_FALSE(fo4::env::resolve_cell_id(cells.env, "000902:Missing.esm").has_value());
  EXPECT_FALSE(fo4::env::resolve_cell_id(cells.env, "0FFFFF:Base.esm").has_value());
  EXPECT_FALSE(fo4::env::resolve_worldspace_id(cells.env, "000800:").has_value());
}
TEST(CellView, WrongSignatureIsNotACell) {
  const auto cells = load_cells();
  EXPECT_FALSE(fo4::env::resolve_cell_id(cells.env, "TestWorld").has_value());
  EXPECT_FALSE(fo4::env::resolve_cell_id(cells.env, cells.world.to_string()).has_value());
  EXPECT_FALSE(fo4::env::resolve_worldspace_id(cells.env, "VaultCell").has_value());
  EXPECT_FALSE(fo4::env::resolve_worldspace_id(cells.env, cells.vault.to_string()).has_value());
  EXPECT_FALSE(fo4::env::describe_cell(cells.env, cells.world).has_value());
}
TEST(CellView, FindsExteriorCellAtNegativeGrid) {
  const auto cells = load_cells();
  EXPECT_EQ(fo4::env::find_cell_at_grid(cells.env, cells.world, -1, -1), cells.negative);
  EXPECT_FALSE(fo4::env::find_cell_at_grid(cells.env, cells.world, -2, -2).has_value());
  EXPECT_FALSE(fo4::env::find_cell_at_grid(cells.env, cells.world, 111, 0).has_value());
  EXPECT_FALSE(fo4::env::find_cell_at_grid(cells.env, cells.world, -111, 0).has_value());
}
TEST(CellView, HighestPluginWinsAtGrid) {
  const auto cells = load_cells();
  const auto* low = fo4::forms::find_exterior_cell(cells.env.plugin(0), cells.world, 1, 2);
  ASSERT_NE(low, nullptr);
  EXPECT_EQ(low->form_key, cells.low);
  EXPECT_EQ(fo4::env::find_cell_at_grid(cells.env, cells.world, 1, 2), cells.high);
}
TEST(CellView, CellMovedByPatchIsNotFoundAtItsOldGrid) {
  const auto world = fo4::FormKey::parse("000800:Base.esm");
  auto base = fo4::read_plugin(worldspace_plugin(0, false), "Base.esm");
  const auto moved = add_exterior_cell(base, world, 0, 0, "MovedCell");
  auto patch = fo4::read_plugin(worldspace_plugin(0x80, true), "Patch.esp");
  ASSERT_EQ(fo4::forms::copy_cell_as_override(patch, base, moved), fo4::forms::CellOverrideStatus::inserted);
  ASSERT_EQ(fo4::forms::relocate_exterior_cell(patch, moved, 1, 0).status, fo4::forms::CellRelocateStatus::relocated);
  const auto env = load_plugins({{"Base.esm", &base}, {"Patch.esp", &patch}});
  EXPECT_FALSE(fo4::env::find_cell_at_grid(env, world, 0, 0).has_value());
  EXPECT_TRUE(fo4::env::find_cells_at_grid(env, world, 0, 0).empty());
  EXPECT_EQ(fo4::env::find_cell_at_grid(env, world, 1, 0), moved);
  EXPECT_EQ(fo4::env::find_cells_at_grid(env, world, 1, 0), std::vector<fo4::FormKey>{moved});
}
TEST(CellView, MasterOccupantIsListedBehindPatchCellAtTheSameGrid) {
  const auto world = fo4::FormKey::parse("000800:Base.esm");
  auto base = fo4::read_plugin(worldspace_plugin(0, false), "Base.esm");
  const auto occupant = add_exterior_cell(base, world, 1, 0, "Occupant");
  auto patch = fo4::read_plugin(worldspace_plugin(0x80, true), "Patch.esp");
  const auto newcomer = add_exterior_cell(patch, world, 1, 0, "Newcomer");
  const auto env = load_plugins({{"Base.esm", &base}, {"Patch.esp", &patch}});
  EXPECT_EQ(fo4::env::find_cells_at_grid(env, world, 1, 0), (std::vector<fo4::FormKey>{newcomer, occupant}));
  EXPECT_EQ(fo4::env::find_cell_at_grid(env, world, 1, 0), newcomer);
}
TEST(CellView, HigherPluginCellMovedAwayNoLongerHidesTheMasterOccupant) {
  const auto world = fo4::FormKey::parse("000800:Base.esm");
  auto base = fo4::read_plugin(worldspace_plugin(0, false), "Base.esm");
  const auto occupant = add_exterior_cell(base, world, 1, 0, "Occupant");
  auto middle = fo4::read_plugin(worldspace_plugin(0x80, true), "Middle.esp");
  const auto visitor = add_exterior_cell(middle, world, 1, 0, "Visitor");
  auto top = fo4::read_plugin(worldspace_plugin(0x80, true), "Top.esp");
  ASSERT_EQ(fo4::forms::copy_cell_as_override(top, middle, visitor), fo4::forms::CellOverrideStatus::inserted);
  ASSERT_EQ(fo4::forms::relocate_exterior_cell(top, visitor, 9, 9).status, fo4::forms::CellRelocateStatus::relocated);
  const auto env = load_plugins({{"Base.esm", &base}, {"Middle.esp", &middle}, {"Top.esp", &top}});
  EXPECT_EQ(fo4::env::find_cells_at_grid(env, world, 1, 0), std::vector<fo4::FormKey>{occupant});
  EXPECT_EQ(fo4::env::find_cell_at_grid(env, world, 1, 0), occupant);
  EXPECT_EQ(fo4::env::find_cell_at_grid(env, world, 9, 9), visitor);
}
TEST(CellView, DeletedWinnerIsNotAnOccupant) {
  const auto world = fo4::FormKey::parse("000800:Base.esm");
  auto base = fo4::read_plugin(worldspace_plugin(0, false), "Base.esm");
  const auto doomed = add_exterior_cell(base, world, 1, 0, "Doomed");
  auto patch = fo4::read_plugin(worldspace_plugin(0x80, true), "Patch.esp");
  ASSERT_EQ(fo4::forms::copy_cell_as_override(patch, base, doomed), fo4::forms::CellOverrideStatus::inserted);
  auto* override_record = const_cast<fo4::Record*>(fo4::find_record(patch, doomed));
  ASSERT_NE(override_record, nullptr);
  override_record->header.flags = fo4::RecordFlags(override_record->header.flags.value() | fo4::RecordFlags::deleted);
  const auto env = load_plugins({{"Base.esm", &base}, {"Patch.esp", &patch}});
  EXPECT_TRUE(fo4::env::find_cells_at_grid(env, world, 1, 0).empty());
  EXPECT_FALSE(fo4::env::find_cell_at_grid(env, world, 1, 0).has_value());
}
TEST(CellView, SummaryReportsInteriorFlagGridAndWorldspace) {
  const auto cells = load_cells();
  const auto interior = fo4::env::describe_cell(cells.env, cells.vault);
  ASSERT_TRUE(interior.has_value());
  EXPECT_EQ(interior->key, cells.vault);
  EXPECT_EQ(interior->editor_id, "VaultCell");
  EXPECT_TRUE(interior->interior);
  EXPECT_FALSE(interior->grid.has_value());
  EXPECT_FALSE(interior->worldspace.has_value());
  EXPECT_EQ(interior->winning_plugin, 0u);
  EXPECT_FALSE(interior->localized);
  const auto exterior = fo4::env::describe_cell(cells.env, cells.negative);
  ASSERT_TRUE(exterior.has_value());
  EXPECT_FALSE(exterior->interior);
  ASSERT_TRUE(exterior->grid.has_value());
  EXPECT_EQ(exterior->grid->x, -1);
  EXPECT_EQ(exterior->grid->y, -1);
  EXPECT_EQ(exterior->worldspace, cells.world);
  EXPECT_FALSE(exterior->localized);
  const auto overridden = fo4::env::describe_cell(cells.env, cells.high);
  ASSERT_TRUE(overridden.has_value());
  EXPECT_EQ(overridden->editor_id, "HighCell");
  EXPECT_FALSE(overridden->interior);
  ASSERT_TRUE(overridden->grid.has_value());
  EXPECT_EQ(overridden->grid->x, 1);
  EXPECT_EQ(overridden->grid->y, 2);
  EXPECT_EQ(overridden->worldspace, cells.world);
  EXPECT_EQ(overridden->winning_plugin, 1u);
  EXPECT_TRUE(overridden->localized);
}
TEST(CellView, OneByteDataWithInteriorBitReadsAsInterior) {
  fo4::test::TempDataDir dir;
  dir.write("Interior.esm", one_byte_data_interior_plugin(), 0);
  const std::vector<std::filesystem::path> paths{dir.path() / "Interior.esm"};
  const auto env = fo4::env::Environment::load(paths);
  const auto key = fo4::env::resolve_cell_id(env, "OneByteCell");
  ASSERT_TRUE(key.has_value());
  const auto summary = fo4::env::describe_cell(env, *key);
  ASSERT_TRUE(summary.has_value());
  EXPECT_TRUE(summary->interior);
}
TEST(CellReferences, MergesAcrossPluginsLaterOverrideWins) {
  fo4::test::ByteWriter base;
  write_tes4(base, 0, false);
  write_model_base(base, "STAT", 0x810, "MODL", "Meshes\\Box.nif");
  write_cells(base, {{0x800, {{"REFR", 0x801, 0x810, 1.0f, 0}, {"REFR", 0x802, 0x810, 2.0f, 0}}}});
  fo4::test::ByteWriter patch;
  write_tes4(patch, 0, true);
  write_cells(patch, {{0x800, {{"REFR", 0x801, 0x810, 5.0f, 0}, {"REFR", 0x01000803, 0x810, 3.0f, 0}}}});
  fo4::test::TempDataDir dir;
  dir.write("Base.esm", base.bytes, 0);
  dir.write("Patch.esp", patch.bytes, 1);
  const std::vector<std::filesystem::path> paths{dir.path() / "Base.esm", dir.path() / "Patch.esp"};
  const auto env = fo4::env::Environment::load(paths);
  const auto listing = fo4::env::list_cell_references(env, fo4::FormKey::parse("000800:Base.esm"));
  ASSERT_EQ(listing.references.size(), 3u);
  EXPECT_EQ(listing.references[0].key, fo4::FormKey::parse("000801:Base.esm"));
  EXPECT_EQ(listing.references[0].transform.x, 5.0f);
  EXPECT_EQ(listing.references[0].winning_plugin, 1u);
  EXPECT_EQ(listing.references[1].key, fo4::FormKey::parse("000802:Base.esm"));
  EXPECT_EQ(listing.references[1].transform.x, 2.0f);
  EXPECT_EQ(listing.references[1].winning_plugin, 0u);
  EXPECT_EQ(listing.references[2].key, fo4::FormKey::parse("000803:Patch.esp"));
  EXPECT_EQ(listing.references[2].winning_plugin, 1u);
}
TEST(CellReferences, DeletedInLaterPluginRemovesReference) {
  fo4::test::ByteWriter base;
  write_tes4(base, 0, false);
  write_model_base(base, "STAT", 0x810, "MODL", "Meshes\\Box.nif");
  write_cells(base, {{0x800, {{"REFR", 0x801, 0x810, 1.0f, 0}, {"REFR", 0x802, 0x810, 2.0f, 0}}}});
  fo4::test::ByteWriter patch;
  write_tes4(patch, 0, true);
  write_cells(patch, {{0x800, {{"REFR", 0x801, 0, 0.0f, fo4::RecordFlags::deleted}}}});
  fo4::test::TempDataDir dir;
  dir.write("Base.esm", base.bytes, 0);
  dir.write("Patch.esp", patch.bytes, 1);
  const std::vector<std::filesystem::path> paths{dir.path() / "Base.esm", dir.path() / "Patch.esp"};
  const auto env = fo4::env::Environment::load(paths);
  const auto listing = fo4::env::list_cell_references(env, fo4::FormKey::parse("000800:Base.esm"));
  ASSERT_EQ(listing.references.size(), 1u);
  EXPECT_EQ(listing.references[0].key, fo4::FormKey::parse("000802:Base.esm"));
}
TEST(CellReferences, ReferenceMovedToAnotherCellLeavesTheOldCell) {
  fo4::test::ByteWriter base;
  write_tes4(base, 0, false);
  write_model_base(base, "STAT", 0x810, "MODL", "Meshes\\Box.nif");
  write_cells(base, {{0x800, {{"REFR", 0x801, 0x810, 1.0f, 0}}}, {0x802, {}}});
  fo4::test::ByteWriter patch;
  write_tes4(patch, 0, true);
  write_cells(patch, {{0x802, {{"REFR", 0x801, 0x810, 4.0f, 0}}}});
  fo4::test::TempDataDir dir;
  dir.write("Base.esm", base.bytes, 0);
  dir.write("Patch.esp", patch.bytes, 1);
  const std::vector<std::filesystem::path> paths{dir.path() / "Base.esm", dir.path() / "Patch.esp"};
  const auto env = fo4::env::Environment::load(paths);
  const auto old_cell = fo4::env::list_cell_references(env, fo4::FormKey::parse("000800:Base.esm"));
  EXPECT_TRUE(old_cell.references.empty());
  const auto new_cell = fo4::env::list_cell_references(env, fo4::FormKey::parse("000802:Base.esm"));
  ASSERT_EQ(new_cell.references.size(), 1u);
  EXPECT_EQ(new_cell.references[0].key, fo4::FormKey::parse("000801:Base.esm"));
  EXPECT_EQ(new_cell.references[0].transform.x, 4.0f);
  EXPECT_EQ(new_cell.references[0].winning_plugin, 1u);
}
TEST(CellReferences, ListsPrimitiveBoundsColourAndTypeFromXprm) {
  constexpr std::array<std::uint8_t, 32> real_xprm{
      0x00, 0x00, 0x00, 0x44, 0x00, 0x00, 0x90, 0x43, 0x00, 0x00, 0x40, 0x43, 0x00, 0x00, 0x00, 0x00,
      0x00, 0x00, 0x00, 0x3f, 0x00, 0x00, 0x80, 0x3f, 0xcd, 0xcc, 0xcc, 0x3e, 0x01, 0x00, 0x00, 0x00};
  std::vector<std::byte> xprm;
  for (const auto byte : real_xprm) xprm.push_back(std::byte{byte});
  fo4::test::ByteWriter base;
  write_tes4(base, 0, false);
  write_model_base(base, "STAT", 0x810, "MODL", "Meshes\\Box.nif");
  write_cells(base, {{0x800, {{"REFR", 0x801, 0x810, 1.0f, 0, xprm}, {"REFR", 0x802, 0x810, 2.0f, 0}}}});
  fo4::test::TempDataDir dir;
  dir.write("Base.esm", base.bytes, 0);
  const std::vector<std::filesystem::path> paths{dir.path() / "Base.esm"};
  const auto env = fo4::env::Environment::load(paths);
  const auto listing = fo4::env::list_cell_references(env, fo4::FormKey::parse("000800:Base.esm"));
  ASSERT_EQ(listing.references.size(), 2u);
  ASSERT_TRUE(listing.references[0].primitive.has_value());
  const auto& primitive = *listing.references[0].primitive;
  EXPECT_EQ(primitive.bounds, (fo4::env::Vec3{512.0f, 288.0f, 192.0f}));
  EXPECT_EQ(primitive.color, (std::array<float, 4>{0.0f, 0.5f, 1.0f, 0.4f}));
  EXPECT_EQ(primitive.type, 1u);
  EXPECT_FALSE(listing.references[1].primitive.has_value());
}
TEST(CellReferences, ListsBendableSplineSlackThicknessAndHalfExtentsFromXbsd) {
  fo4::test::ByteWriter xbsd;
  for (const float value : {0.2f, 4.0f, 128.0f, -64.0f, 16.0f}) xbsd.f32(value);
  fo4::test::ByteWriter base;
  write_tes4(base, 0, false);
  write_model_base(base, "STAT", 0x810, "MODL", "Meshes\\Wire.nif");
  write_cells(base, {{0x800, {{"REFR", 0x801, 0x810, 1.0f, 0, {}, xbsd.bytes}, {"REFR", 0x802, 0x810, 2.0f, 0}}}});
  fo4::test::TempDataDir dir;
  dir.write("Base.esm", base.bytes, 0);
  const std::vector<std::filesystem::path> paths{dir.path() / "Base.esm"};
  const auto env = fo4::env::Environment::load(paths);
  const auto listing = fo4::env::list_cell_references(env, fo4::FormKey::parse("000800:Base.esm"));
  ASSERT_EQ(listing.references.size(), 2u);
  ASSERT_TRUE(listing.references[0].spline.has_value());
  const auto& spline = *listing.references[0].spline;
  EXPECT_FLOAT_EQ(spline.slack, 0.2f);
  EXPECT_FLOAT_EQ(spline.thickness, 4.0f);
  EXPECT_EQ(spline.half_extents, (fo4::env::Vec3{128.0f, -64.0f, 16.0f}));
  EXPECT_FALSE(spline.wind_detached_end.has_value());
  EXPECT_FALSE(listing.references[1].spline.has_value());
}
TEST(CellReferences, OrderIsByFormKey) {
  fo4::test::ByteWriter base;
  write_tes4(base, 0, false);
  write_model_base(base, "STAT", 0x810, "MODL", "Meshes\\Box.nif");
  write_cells(base, {{0x800, {{"REFR", 0x805, 0x810, 5.0f, 0}, {"REFR", 0x803, 0x810, 3.0f, 0}, {"REFR", 0x801, 0x810, 1.0f, 0}}}});
  fo4::test::ByteWriter patch;
  write_tes4(patch, 0, true);
  write_cells(patch, {{0x800, {{"REFR", 0x01000802, 0x810, 2.0f, 0}}}});
  fo4::test::TempDataDir dir;
  dir.write("Base.esm", base.bytes, 0);
  dir.write("Patch.esp", patch.bytes, 1);
  const std::vector<std::filesystem::path> paths{dir.path() / "Base.esm", dir.path() / "Patch.esp"};
  const auto env = fo4::env::Environment::load(paths);
  const auto listing = fo4::env::list_cell_references(env, fo4::FormKey::parse("000800:Base.esm"));
  ASSERT_EQ(listing.references.size(), 4u);
  EXPECT_EQ(listing.references[0].key, fo4::FormKey::parse("000801:Base.esm"));
  EXPECT_EQ(listing.references[1].key, fo4::FormKey::parse("000803:Base.esm"));
  EXPECT_EQ(listing.references[2].key, fo4::FormKey::parse("000805:Base.esm"));
  EXPECT_EQ(listing.references[3].key, fo4::FormKey::parse("000802:Patch.esp"));
}
TEST(CellReferences, ModelPathIsTypeAware) {
  fo4::test::ByteWriter base;
  write_tes4(base, 0, false);
  write_model_base(base, "STAT", 0x810, "MODL", "Meshes\\StatFixture.nif");
  write_model_base(base, "MSTT", 0x811, "MODL", "Meshes\\MsttFixture.nif");
  write_model_base(base, "FURN", 0x812, "MODL", "Meshes\\FurnFixture.nif");
  write_model_base(base, "ACTI", 0x813, "MODL", "Meshes\\ActiFixture.nif");
  write_model_base(base, "CONT", 0x814, "MODL", "");
  write_model_base(base, "SCOL", 0x815, "MODL", "Meshes\\ScolFixture.nif");
  write_model_base(base, "ARMO", 0x816, "MOD2", "Armor\\ArmoFixture.nif");
  write_cells(base, {{0x800, {{"REFR", 0x820, 0x810, 0.0f, 0}, {"REFR", 0x821, 0x811, 0.0f, 0}, {"REFR", 0x822, 0x812, 0.0f, 0},
                              {"REFR", 0x823, 0x813, 0.0f, 0}, {"REFR", 0x824, 0x814, 0.0f, 0}, {"REFR", 0x825, 0x815, 0.0f, 0},
                              {"REFR", 0x826, 0x816, 0.0f, 0}, {"PHZD", 0x830, 0, 0.0f, 0}}}});
  fo4::test::TempDataDir dir;
  dir.write("Base.esm", base.bytes, 0);
  const std::vector<std::filesystem::path> paths{dir.path() / "Base.esm"};
  const auto env = fo4::env::Environment::load(paths);
  const auto listing = fo4::env::list_cell_references(env, fo4::FormKey::parse("000800:Base.esm"));
  const auto& refs = listing.references;
  ASSERT_EQ(refs.size(), 8u);
  struct Expected {
    std::string_view type_name;
    std::string_view model_path;
  };
  constexpr std::array<Expected, 7> expected{{
      {"Static", "Meshes\\StatFixture.nif"}, {"MovableStatic", "Meshes\\MsttFixture.nif"}, {"Furniture", "Meshes\\FurnFixture.nif"},
      {"Activator", "Meshes\\ActiFixture.nif"}, {"Container", ""}, {"StaticCollection", ""}, {"ARMO", "Armor\\ArmoFixture.nif"}, }};
  for (std::size_t index = 0; index < expected.size(); ++index) {
    ASSERT_TRUE(refs[index].base_info.has_value()) << index;
    EXPECT_EQ(refs[index].base_info->type_name, expected[index].type_name) << index;
    EXPECT_EQ(refs[index].base_info->model_path, expected[index].model_path) << index;
  }
  EXPECT_EQ(refs[7].record_type, "PlacedTrap");
  EXPECT_FALSE(refs[7].base.has_value());
  EXPECT_FALSE(refs[7].base_info.has_value());
  EXPECT_EQ(listing.with_model_count, 5u);
}
TEST(CellReferences, ScolPartsResolveThroughWinners) {
  fo4::test::ByteWriter base;
  write_tes4(base, 0, false);
  const auto statics = fo4::test::begin_group(base, "STAT", 0);
  write_model_record(base, "STAT", 0x820, "MODL", "Meshes\\PartA.nif");
  write_model_record(base, "STAT", 0x821, "MODL", "Meshes\\PartB.nif");
  write_model_record(base, "STAT", 0x822, "MODL", "Meshes\\PartC.nif");
  write_model_record(base, "STAT", 0x823, "MODL", "");
  fo4::test::end_group(base, statics);
  const auto scols = fo4::test::begin_group(base, "SCOL", 0);
  const auto scol = fo4::test::begin_record(base, "SCOL", 0, 0x830);
  write_scol_part(base, 0x820, 2);
  write_scol_part(base, 0x821, 0);
  write_scol_part(base, 0x822, 1);
  write_scol_part(base, 0x823, 1);
  fo4::test::end_record(base, scol);
  fo4::test::end_group(base, scols);
  fo4::test::ByteWriter patch;
  write_tes4(patch, 0, true);
  write_model_base(patch, "STAT", 0x820, "MODL", "Meshes\\PartAOverride.nif");
  fo4::test::TempDataDir dir;
  dir.write("Base.esm", base.bytes, 0);
  dir.write("Patch.esp", patch.bytes, 1);
  const std::vector<std::filesystem::path> paths{dir.path() / "Base.esm", dir.path() / "Patch.esp"};
  const auto env = fo4::env::Environment::load(paths);
  const auto info = fo4::env::describe_base_object(env, fo4::FormKey::parse("000830:Base.esm"));
  ASSERT_TRUE(info.has_value());
  ASSERT_EQ(info->scol_parts.size(), 2u);
  EXPECT_EQ(info->scol_parts[0].model_path, "Meshes\\PartAOverride.nif");
  EXPECT_EQ(info->scol_parts[0].placements.size(), 2u);
  EXPECT_EQ(info->scol_parts[1].model_path, "Meshes\\PartC.nif");
  EXPECT_EQ(info->scol_parts[1].placements.size(), 1u);
}
TEST(CellReferences, TextureSetBaseReportsDecalSizeFromObndThenDodt) {
  fo4::test::ByteWriter base;
  write_tes4(base, 0, false);
  const auto texture_sets = fo4::test::begin_group(base, "TXST", 0);
  write_texture_set(base, 0x840, {-50, -25, 0, 50, 25, 10}, "Textures\\DecalA.dds", 3.0f, 4.0f);
  write_texture_set(base, 0x841, {0, 0, 0, 50, 0, 0}, "Textures\\DecalB.dds", 7.0f, 9.0f);
  write_texture_set(base, 0x842, {0, 0, 0, 50, 50, 0}, "", 1.0f, 2.0f);
  fo4::test::end_group(base, texture_sets);
  fo4::test::TempDataDir dir;
  dir.write("Base.esm", base.bytes, 0);
  const std::vector<std::filesystem::path> paths{dir.path() / "Base.esm"};
  const auto env = fo4::env::Environment::load(paths);
  const auto obnd = fo4::env::describe_base_object(env, fo4::FormKey::parse("000840:Base.esm"));
  ASSERT_TRUE(obnd.has_value());
  ASSERT_TRUE(obnd->decal.has_value());
  EXPECT_EQ(obnd->decal->diffuse, "Textures\\DecalA.dds");
  EXPECT_EQ(obnd->decal->width, 100.0f);
  EXPECT_EQ(obnd->decal->height, 50.0f);
  const auto dodt = fo4::env::describe_base_object(env, fo4::FormKey::parse("000841:Base.esm"));
  ASSERT_TRUE(dodt.has_value());
  ASSERT_TRUE(dodt->decal.has_value());
  EXPECT_EQ(dodt->decal->diffuse, "Textures\\DecalB.dds");
  EXPECT_EQ(dodt->decal->width, 7.0f);
  EXPECT_EQ(dodt->decal->height, 9.0f);
  const auto no_diffuse = fo4::env::describe_base_object(env, fo4::FormKey::parse("000842:Base.esm"));
  ASSERT_TRUE(no_diffuse.has_value());
  EXPECT_FALSE(no_diffuse->decal.has_value());
}
TEST(CellReferences, MarkerModelsAreFlagged) {
  fo4::test::ByteWriter base;
  write_tes4(base, 0, false);
  write_model_base(base, "STAT", 0x810, "MODL", "Markers\\Arrow.nif");
  write_model_base(base, "MSTT", 0x811, "MODL", "Meshes\\Debug\\SomeMarker.nif");
  write_model_base(base, "FURN", 0x812, "MODL", "Meshes\\Editor\\editor_marker_01.nif");
  write_model_base(base, "ACTI", 0x813, "MODL", "Meshes\\Props\\Box.nif");
  write_model_base(base, "CONT", 0x814, "MODL", "Meshes\\Markers\\Crate.nif");
  write_model_base(base, "NOTE", 0x815, "MODL", "");
  fo4::test::TempDataDir dir;
  dir.write("Base.esm", base.bytes, 0);
  const std::vector<std::filesystem::path> paths{dir.path() / "Base.esm"};
  const auto env = fo4::env::Environment::load(paths);
  const auto is_marker = [&env](std::string_view key) {
    const auto info = fo4::env::describe_base_object(env, fo4::FormKey::parse(key));
    return info.has_value() && info->editor_marker;
  };
  EXPECT_TRUE(is_marker("000810:Base.esm"));
  EXPECT_TRUE(is_marker("000811:Base.esm"));
  EXPECT_TRUE(is_marker("000812:Base.esm"));
  EXPECT_FALSE(is_marker("000813:Base.esm"));
  EXPECT_FALSE(is_marker("000814:Base.esm"));
  EXPECT_FALSE(is_marker("000815:Base.esm"));
}
TEST(CellReferences, UnknownBaseKeepsEmptyInfo) {
  fo4::test::ByteWriter base;
  write_tes4(base, 0, false);
  write_model_base(base, "STAT", 0x810, "MODL", "Meshes\\Box.nif");
  write_cells(base, {{0x800, {{"REFR", 0x801, 0x8F0, 0.0f, 0}, {"PHZD", 0x802, 0, 0.0f, 0}}}});
  fo4::test::TempDataDir dir;
  dir.write("Base.esm", base.bytes, 0);
  const std::vector<std::filesystem::path> paths{dir.path() / "Base.esm"};
  const auto env = fo4::env::Environment::load(paths);
  EXPECT_FALSE(fo4::env::describe_base_object(env, fo4::FormKey::parse("0008F0:Base.esm")).has_value());
  const auto listing = fo4::env::list_cell_references(env, fo4::FormKey::parse("000800:Base.esm"));
  ASSERT_EQ(listing.references.size(), 2u);
  EXPECT_EQ(listing.references[0].base, fo4::FormKey::parse("0008F0:Base.esm"));
  EXPECT_FALSE(listing.references[0].base_info.has_value());
  EXPECT_FALSE(listing.references[1].base.has_value());
  EXPECT_FALSE(listing.references[1].base_info.has_value());
  EXPECT_EQ(listing.references[1].record_type, "PlacedTrap");
  EXPECT_EQ(listing.with_model_count, 0u);
}
TEST(CellResolve, FormKeyIdKeepsUtf8PluginNameInsteadOfWindows1252Converting) {
  for (const auto* stem : {u8"Caf\u00E9", u8"\u041A\u0438\u0440\u0438\u043B\u043B"}) {
    const std::filesystem::path name = std::u8string(stem) + u8".esp";
    fo4::test::ByteWriter plugin;
    write_tes4(plugin, 0, false);
    write_cells(plugin, {{0x800, {}}});
    const auto wrld_group = fo4::test::begin_group(plugin, "WRLD", 0);
    const auto wrld = fo4::test::begin_record(plugin, "WRLD", 0, 0x00000801, 131);
    write_zstring(plugin, "EDID", "Utf8World");
    fo4::test::end_record(plugin, wrld);
    fo4::test::end_group(plugin, wrld_group);
    fo4::test::TempDataDir dir;
    {
      std::ofstream stream(dir.path() / name, std::ios::binary);
      stream.write(reinterpret_cast<const char*>(plugin.bytes.data()), static_cast<std::streamsize>(plugin.bytes.size()));
    }
    const auto name_u8 = name.u8string();
    const std::string utf8_name(name_u8.begin(), name_u8.end());
    const auto path = (dir.path() / name).u8string();
    const std::string path_text(path.begin(), path.end());
    const char* raw[] = {path_text.c_str()};
    radicle_env* env = nullptr;
    ASSERT_EQ(radicle_env_load(raw, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
    std::unique_ptr<radicle_env, void (*)(radicle_env*)> guard(env, radicle_env_destroy);
    radicle_form_key key{};
    ASSERT_EQ(radicle_env_resolve_cell(env, ("000800:" + utf8_name).c_str(), &key), RADICLE_STATUS_OK) << utf8_name << ": " << radicle_last_error();
    EXPECT_EQ(key.local_id, 0x800u);
    EXPECT_STREQ(key.plugin, utf8_name.c_str());
    ASSERT_EQ(radicle_env_resolve_worldspace(env, ("000801:" + utf8_name).c_str(), &key), RADICLE_STATUS_OK) << utf8_name << ": " << radicle_last_error();
    EXPECT_EQ(key.local_id, 0x801u);
    EXPECT_STREQ(key.plugin, utf8_name.c_str());
  }
}
}  // namespace sec_test_cell_view

namespace sec_test_world_heightmap {
namespace {
using namespace fo4::test::envnode;
using capi_lod::vhgt;
using capi_lod::xclc;
const fo4::FormKey k_world = fo4::FormKey::parse("000800:Test.esp");
std::vector<std::byte> world_bounds(float x, float y) {
  fo4::test::ByteWriter out;
  out.f32(x);
  out.f32(y);
  return out.bytes;
}
std::vector<std::byte> default_heights(float land, float water) {
  fo4::test::ByteWriter out;
  out.f32(land);
  out.f32(water);
  return out.bytes;
}
std::vector<std::byte> ramp_vhgt(float offset) {
  fo4::test::ByteWriter out;
  out.f32(offset);
  for (std::size_t row = 0; row < fo4::env::k_land_grid; ++row) {
    for (std::size_t column = 0; column < fo4::env::k_land_grid; ++column) out.u8(column == 0 ? 0 : 1);
  }
  out.u8(0);
  out.u8(0);
  out.u8(0);
  return out.bytes;
}
fo4::env::Environment world_environment() {
  std::vector<Node> cells{rec("CELL", 0x802, {{"XCLC", xclc(0, 0)}}), grp(0x802, 6, {grp(0x802, 9, {rec("LAND", 0x812, {{"VHGT", vhgt(10.0f)}})})}),
                          rec("CELL", 0x803, {{"XCLC", xclc(1, 0)}}), grp(0x803, 6, {grp(0x803, 9, {rec("LAND", 0x813, {{"VHGT", ramp_vhgt(10.0f)}})})}),
                          rec("CELL", 0x804, {{"XCLC", xclc(0, 1)}}), rec("CELL", 0x805, {{"XCLC", xclc(1, 1)}}),
                          grp(0x805, 6, {grp(0x805, 9, {rec("LAND", 0x815, {{"VHGT", std::vector<std::byte>(12)}})})})};
  const auto bytes = make_plugin( {}, {top("WRLD", {rec("WRLD", 0x800, {{"EDID", zstring("TestWorld")}, {"DNAM", default_heights(-200.0f, 0.0f)},
                                            {"NAM0", world_bounds(-100.0f, 10.0f)}, {"NAM9", world_bounds(8000.0f, 4096.0f)}}),
                        grp(0x800, 1, {grp(0, 4, {grp(0, 5, std::move(cells))})})})});
  std::vector<fo4::Plugin> plugins;
  plugins.push_back(fo4::read_plugin(bytes, "Test.esp"));
  return fo4::env::Environment::from_plugins(std::move(plugins));
}
void put_u32(std::vector<std::uint8_t>& out, std::uint32_t value) {
  for (int shift = 24; shift >= 0; shift -= 8) out.push_back(static_cast<std::uint8_t>(value >> shift));
}
void put_chunk(std::vector<std::uint8_t>& out, std::string_view type, const std::vector<std::uint8_t>& payload) {
  put_u32(out, static_cast<std::uint32_t>(payload.size()));
  const auto start = out.size();
  out.insert(out.end(), type.begin(), type.end());
  out.insert(out.end(), payload.begin(), payload.end());
  put_u32(out, static_cast<std::uint32_t>(crc32(0L, out.data() + start, static_cast<uInt>(out.size() - start))));
}
std::vector<std::uint8_t> grey8_png(std::uint32_t width, std::uint32_t height, const std::vector<std::uint8_t>& rows) {
  uLongf packed_size = compressBound(static_cast<uLong>(rows.size()));
  std::vector<std::uint8_t> packed(packed_size);
  compress2(packed.data(), &packed_size, rows.data(), static_cast<uLong>(rows.size()), Z_BEST_SPEED);
  packed.resize(packed_size);
  std::vector<std::uint8_t> header;
  put_u32(header, width);
  put_u32(header, height);
  header.insert(header.end(), {8, 0, 0, 0, 0});
  std::vector<std::uint8_t> png{137, 80, 78, 71, 13, 10, 26, 10};
  put_chunk(png, "IHDR", header);
  put_chunk(png, "IDAT", packed);
  put_chunk(png, "IEND", {});
  return png;
}
std::uint16_t sample_at(const fo4::land::HeightImage& image, std::size_t column, std::size_t row_from_south) {
  return image.samples[(image.height - 1 - row_from_south) * image.width + column];
}
}  // namespace
// Detects (invariant): heightmap files that lose samples, swap byte order, misread PNG filters or accept a RAW size that is not whole rows.
TEST(HeightImage, RoundTripsRawAndPngAndReadsFilteredEightBitPng) {
  fo4::land::HeightImage image{3, 2, {0, 1, 0x1234, 0xFFFF, 0x8000, 7}};
  for (const auto format : {fo4::land::HeightImageFormat::raw16, fo4::land::HeightImageFormat::png16}) {
    const auto bytes = fo4::land::encode_height_image(image, format);
    const auto decoded = fo4::land::decode_height_image(bytes, format, format == fo4::land::HeightImageFormat::raw16 ? 3 : 0);
    ASSERT_TRUE(decoded.image.has_value()) << decoded.error;
    EXPECT_EQ(decoded.image->width, 3u);
    EXPECT_EQ(decoded.image->height, 2u);
    EXPECT_EQ(decoded.image->samples, image.samples);
  }
  const auto raw = fo4::land::encode_height_image(image, fo4::land::HeightImageFormat::raw16);
  EXPECT_EQ(raw[4], std::uint8_t{0x34});
  EXPECT_EQ(raw[5], std::uint8_t{0x12});
  EXPECT_FALSE(fo4::land::decode_height_image(raw, fo4::land::HeightImageFormat::raw16).image.has_value());
  EXPECT_FALSE(fo4::land::decode_height_image(raw, fo4::land::HeightImageFormat::raw16, 4).image.has_value());
  EXPECT_FALSE(fo4::land::decode_height_image(raw, fo4::land::HeightImageFormat::png16).image.has_value());
  const auto filtered = fo4::land::decode_height_image( grey8_png(2, 4, {1, 10, 5, 2, 1, 2, 3, 4, 6, 4, 1, 1}), fo4::land::HeightImageFormat::png16);
  ASSERT_TRUE(filtered.image.has_value()) << filtered.error;
  const std::vector<std::uint16_t> widened{10 * 257, 15 * 257, 11 * 257, 17 * 257, 9 * 257, 19 * 257, 10 * 257, 20 * 257};
  EXPECT_EQ(filtered.image->samples, widened);
  EXPECT_EQ(fo4::land::height_image_format_for("C:/maps/World.PNG"), fo4::land::HeightImageFormat::png16);
  EXPECT_EQ(fo4::land::height_image_format_for("world.r16"), fo4::land::HeightImageFormat::raw16);
  EXPECT_FALSE(fo4::land::height_image_format_for("world.tif").has_value());
}
// Detects (invariant): cell ranges that accept images that are not whole cells, or worldspace bounds read as cells instead of world units.
TEST(WorldHeightmap, MapsImageSizesAndWorldBoundsToCellRanges) {
  EXPECT_EQ(fo4::env::heightmap_range_for_image(65, 33, -3, 4), (fo4::env::HeightmapCellRange{-3, 4, -2, 4}));
  EXPECT_FALSE(fo4::env::heightmap_range_for_image(64, 33, 0, 0).has_value());
  EXPECT_FALSE(fo4::env::heightmap_range_for_image(33 + 32 * 256, 33, 0, 0).has_value());
  EXPECT_FALSE(fo4::env::heightmap_range_valid({0, 0, -1, 0}));
  EXPECT_FALSE(fo4::env::heightmap_range_valid({0, 0, 256, 0}));
  const auto env = world_environment();
  EXPECT_EQ(fo4::env::worldspace_cell_range(env, k_world), (fo4::env::HeightmapCellRange{-1, 0, 1, 1}));
}
// Detects (invariant): exports that put north at the bottom, drop a cell's heights, fill a missing cell with zero instead of the default land height, or plan writes for an unedited file.
TEST(WorldHeightmap, ExportsWithNorthUpAndAnUneditedImportPlansNothing) {
  const auto env = world_environment();
  const fo4::env::HeightmapCellRange range{0, 0, 1, 1};
  const auto exported = fo4::env::export_world_heightmap(env, k_world, range);
  ASSERT_EQ(exported.image.width, 65u);
  ASSERT_EQ(exported.image.height, 65u);
  EXPECT_EQ(exported.cells_with_land, 2u);
  EXPECT_EQ(exported.cells_without_land, 2u);
  EXPECT_EQ(exported.malformed_cells, 1u);
  EXPECT_FLOAT_EQ(exported.lowest, -200.0f);
  EXPECT_FLOAT_EQ(exported.scale.offset, -200.0f);
  EXPECT_FLOAT_EQ(exported.scale.scale, 8.0f);
  EXPECT_EQ(exported.clipped_samples, 0u);
  EXPECT_EQ(sample_at(exported.image, 0, 0), 35u);
  EXPECT_EQ(sample_at(exported.image, 33, 0), 36u);
  EXPECT_EQ(sample_at(exported.image, 64, 32), 67u);
  EXPECT_EQ(sample_at(exported.image, 10, 40), 0u);
  const auto plan = fo4::env::plan_world_heightmap_import(env, k_world, exported.image, 0, 0, exported.scale);
  EXPECT_EQ(plan.range, range);
  EXPECT_TRUE(plan.changed.empty());
  EXPECT_EQ(plan.unchanged, 2u);
  EXPECT_EQ(plan.without_land, 1u);
  EXPECT_EQ(plan.malformed, 1u);
}
// Detects (invariant): imports that write the wrong cell, read heights upside down, or miss a raised vertex.
TEST(WorldHeightmap, ImportPlansOnlyTheCellsAnEditTouches) {
  const auto env = world_environment();
  auto exported = fo4::env::export_world_heightmap(env, k_world, {0, 0, 1, 0});
  ASSERT_EQ(exported.image.height, 33u);
  exported.image.samples[(33 - 1 - 5) * exported.image.width + 40] += 25;
  const auto plan = fo4::env::plan_world_heightmap_import(env, k_world, exported.image, 0, 0, exported.scale);
  ASSERT_EQ(plan.changed.size(), 1u);
  EXPECT_EQ(plan.unchanged, 1u);
  const auto& cell = plan.changed[0];
  EXPECT_EQ(cell.grid_x, 1);
  EXPECT_EQ(cell.grid_y, 0);
  EXPECT_EQ(cell.cell, fo4::FormKey::parse("000803:Test.esp"));
  EXPECT_FLOAT_EQ(cell.largest_change, 200.0f);
  EXPECT_FLOAT_EQ(cell.heights[5 * fo4::env::k_land_grid + 8], 80.0f + 8.0f * 8.0f + 200.0f);
  EXPECT_THROW(fo4::env::plan_world_heightmap_import(env, k_world, fo4::land::HeightImage{2, 1, {0, 0}}, 0, 0, {}), std::invalid_argument);
}
}  // namespace sec_test_world_heightmap
