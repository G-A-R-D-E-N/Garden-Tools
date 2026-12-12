#include "fo4/environment/environment.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/settlement_blueprint.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "env_node_fixture.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <numbers>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using fo4::test::envnode::Node;
using fo4::test::envnode::grp;
using fo4::test::envnode::make_plugin;
using fo4::test::envnode::rec;
using fo4::test::envnode::top;
using fo4::test::envnode::zstring;

constexpr std::uint32_t k_placeable = 0x800;
constexpr std::uint32_t k_component = 0x801;
constexpr std::uint32_t k_deleted = 0x802;
constexpr std::uint32_t k_interior_cell = 0x810;
constexpr std::uint32_t k_world = 0x820;
constexpr std::uint32_t k_cell_west = 0x830;
constexpr std::uint32_t k_cell_east = 0x831;
constexpr const char* k_player = "ZedPlayerName";

std::uint32_t block_label(std::int32_t x, std::int32_t y, bool block) {
  const auto layout = fo4::forms::exterior_cell_grid_layout(x, y);
  return fo4::forms::exterior_grid_group_label_u32(block ? layout.block_x : layout.subblock_x,
                                                   block ? layout.block_y : layout.subblock_y);
}

std::vector<std::byte> xclc(std::int32_t x, std::int32_t y) {
  fo4::test::ByteWriter out;
  out.i32(x);
  out.i32(y);
  out.u32(0);
  return out.bytes;
}

Node exterior_cell(std::uint32_t id, std::int32_t x) {
  return rec("CELL", id, {{"EDID", zstring("Outside")}, {"DATA", {std::byte{0x02}, std::byte{0x00}}}, {"XCLC", xclc(x, 0)}});
}

fo4::env::Environment make_env() {
  const std::vector<Node> groups{
      top("STAT", {rec("STAT", k_placeable, {{"EDID", zstring("Placeable")}}),
                   rec("STAT", k_deleted, {{"EDID", zstring("Gone")}}, 0x20)}),
      top("CMPO", {rec("CMPO", k_component, {{"EDID", zstring("Component")}})}),
      top("CELL", {grp(0, 2, {grp(0, 3, {rec("CELL", k_interior_cell,
                                             {{"EDID", zstring("Inside")}, {"DATA", {std::byte{0x01}, std::byte{0x00}}}})})})}),
      top("WRLD", {rec("WRLD", k_world, {{"EDID", zstring("World")}}),
                   grp(k_world, 1,
                       {grp(block_label(0, 0, true), 4,
                            {grp(block_label(0, 0, false), 5,
                                 {exterior_cell(k_cell_west, 0), exterior_cell(k_cell_east, 1)})})})}),
  };
  return fo4::env::Environment::from_plugins({fo4::read_plugin(make_plugin({}, groups), "Base.esm")});
}

bool is_placeable(std::string_view signature) { return signature == "STAT"; }

nlohmann::json item(const char* plugin, const char* form_id, double x, double rot_z = 0.0) {
  return {{"name", "Thing"}, {"plugin_name", plugin}, {"FormID", form_id}, {"posX", x}, {"posY", 20.0}, {"posZ", 30.0},
          {"rotX", 0.0}, {"rotY", 0.0}, {"rotZ", rot_z}, {"Scale", 1.0}, {"ConnectedObjects", ""}, {"ExtraData", ""}};
}

std::string blueprint_text(nlohmann::json items, bool interior = true) {
  return nlohmann::json{{"header", {{"cell_id", interior ? "000810" : "000830"},
                                    {"cell_plugin", "Base.esm"},
                                    {"isInterior", interior ? 1 : 0},
                                    {"player_name", k_player},
                                    {"settlement_name", "Test Camp"}}},
                        {"items", std::move(items)},
                        {"workshop", {{"id", "000001"}}}}
      .dump();
}

const fo4::forms::BlueprintSkipped* skipped_at(const fo4::forms::BlueprintPlan& plan, std::size_t index) {
  for (const auto& entry : plan.skipped) {
    if (entry.index == index) return &entry;
  }
  return nullptr;
}

}  // namespace

// Must catch: header fields read from the wrong keys, or the player name leaking into any parsed or planned string.
TEST(SettlementBlueprint, ParsesHeaderAndNeverKeepsThePlayerName) {
  const auto blueprint = fo4::forms::parse_settlement_blueprint(blueprint_text({item("Base.esm", "000800", 1.0)}));
  EXPECT_EQ(blueprint.cell_plugin, "Base.esm");
  EXPECT_EQ(blueprint.cell_id, "000810");
  EXPECT_EQ(blueprint.settlement_name, "Test Camp");
  EXPECT_TRUE(blueprint.interior);
  ASSERT_EQ(blueprint.items.size(), 1u);

  const auto env = make_env();
  const auto plan = fo4::forms::plan_settlement_blueprint(env, blueprint, *fo4::forms::blueprint_header_cell(env, blueprint), is_placeable);
  std::string everything = blueprint.cell_plugin + blueprint.cell_id + blueprint.settlement_name;
  for (const auto& entry : blueprint.items) everything += entry.name + entry.plugin_name + entry.form_id;
  for (const auto& entry : plan.placements) everything += entry.name + entry.base.to_string() + entry.cell.to_string();
  for (const auto& entry : plan.skipped) everything += entry.name + entry.plugin_name + entry.form_id;
  EXPECT_EQ(everything.find(k_player), std::string::npos);
}

// Must catch: a JSON error message that quotes the file (and so the player name), and a non-object or item-less file being accepted.
TEST(SettlementBlueprint, RefusesBadFilesWithFixedMessages) {
  const std::string broken = std::string{R"({"header":{"player_name":")"} + k_player + R"(", "items": [)";
  for (const std::string& text : {broken, std::string{"[1,2]"}, std::string{R"({"header":{}})"}, std::string{}}) {
    try {
      static_cast<void>(fo4::forms::parse_settlement_blueprint(text));
      ADD_FAILURE() << "accepted: " << text;
    } catch (const fo4::forms::BlueprintError& error) {
      EXPECT_EQ(std::string{error.what()}.find(k_player), std::string::npos);
    }
  }
  EXPECT_THROW(static_cast<void>(fo4::forms::read_settlement_blueprint("no-such-folder/missing.json")), fo4::forms::BlueprintError);
}

// Must catch: a file path that is not read, and a file read that keeps the player name.
TEST(SettlementBlueprint, ReadsAFileFromDisk) {
  const auto path = std::filesystem::temp_directory_path() / "fo4_settlement_blueprint_read_test.json";
  {
    std::ofstream out{path, std::ios::binary};
    out << blueprint_text({item("Base.esm", "000800", 1.0)});
  }
  const auto blueprint = fo4::forms::read_settlement_blueprint(path);
  std::filesystem::remove(path);
  EXPECT_EQ(blueprint.settlement_name, "Test Camp");
  EXPECT_EQ(blueprint.items.size(), 1u);
}

// Must catch: degrees stored unconverted (placed references store radians), scale dropped, the FormID_dec fallback ignored.
TEST(SettlementBlueprint, MapsItemsAndConvertsDegreesToRadians) {
  auto first = item("Base.esm", "000800", 100.0, 180.0);
  first["rotX"] = 90.0;
  first["Scale"] = 2.0;
  auto second = item("Base.esm", "ignored", 5.0);
  second.erase("FormID");
  second["FormID_dec"] = 2048;
  const auto blueprint = fo4::forms::parse_settlement_blueprint(blueprint_text({first, second}));
  const auto env = make_env();
  const auto cell = fo4::forms::blueprint_header_cell(env, blueprint);
  ASSERT_TRUE(cell.has_value());
  EXPECT_EQ(cell->to_string(), "000810:Base.esm");

  const auto plan = fo4::forms::plan_settlement_blueprint(env, blueprint, *cell, is_placeable);
  EXPECT_TRUE(plan.interior);
  EXPECT_TRUE(plan.skipped.empty());
  ASSERT_EQ(plan.placements.size(), 2u);
  const auto& placed = plan.placements[0];
  EXPECT_EQ(placed.base.to_string(), "000800:Base.esm");
  EXPECT_EQ(placed.cell, *cell);
  EXPECT_FLOAT_EQ(placed.transform.x, 100.0f);
  EXPECT_FLOAT_EQ(placed.transform.y, 20.0f);
  EXPECT_FLOAT_EQ(placed.transform.z, 30.0f);
  EXPECT_NEAR(placed.transform.rx, std::numbers::pi / 2.0, 1e-6);
  EXPECT_NEAR(placed.transform.rz, std::numbers::pi, 1e-6);
  ASSERT_TRUE(placed.scale.has_value());
  EXPECT_FLOAT_EQ(*placed.scale, 2.0f);
  EXPECT_EQ(plan.placements[1].base.to_string(), "000800:Base.esm");
  EXPECT_FALSE(plan.placements[1].scale.has_value());
}

// Must catch: an unmappable item silently dropped or placed, and the wrong reason reported for it.
TEST(SettlementBlueprint, ReportsEveryUnmappedReason) {
  auto no_x = item("Base.esm", "000800", 1.0);
  no_x.erase("posX");
  auto zero_scale = item("Base.esm", "000800", 1.0);
  zero_scale["Scale"] = 0.0;
  const auto blueprint = fo4::forms::parse_settlement_blueprint(blueprint_text({
      item("Missing.esp", "000800", 1.0),
      item("Base.esm", "000899", 1.0),
      item("Base.esm", "000801", 1.0),
      item("Base.esm", "000802", 1.0),
      item("Base.esm", "0100800", 1.0),
      item("Base.esm", "XYZ", 1.0),
      no_x,
      zero_scale,
      item("Base.esm", "000800", 1.0),
  }));
  const auto env = make_env();
  const auto plan = fo4::forms::plan_settlement_blueprint(env, blueprint, *fo4::forms::blueprint_header_cell(env, blueprint), is_placeable);

  using Reason = fo4::forms::BlueprintSkipReason;
  const std::pair<std::size_t, Reason> expected[] = {
      {0, Reason::plugin_missing}, {1, Reason::record_missing}, {2, Reason::not_placeable}, {3, Reason::record_missing},
      {4, Reason::unsupported_id}, {5, Reason::unsupported_id}, {6, Reason::bad_value},     {7, Reason::bad_value},
  };
  EXPECT_EQ(plan.skipped.size(), 8u);
  for (const auto& [index, reason] : expected) {
    const auto* entry = skipped_at(plan, index);
    ASSERT_NE(entry, nullptr) << index;
    EXPECT_EQ(entry->reason, reason) << index;
  }
  EXPECT_EQ(skipped_at(plan, 0)->plugin_name, "Missing.esp");
  EXPECT_EQ(skipped_at(plan, 1)->form_id, "000899");
  ASSERT_EQ(plan.placements.size(), 1u);
  EXPECT_EQ(plan.placements[0].index, 8u);
}

// Must catch: ConnectedObjects/ExtraData making an item vanish, or the skipped data not being counted.
TEST(SettlementBlueprint, CountsSkippedDataButStillPlacesTheItem) {
  auto connected = item("Base.esm", "000800", 1.0);
  connected["ConnectedObjects"] = "abc";
  auto extra = item("Base.esm", "000800", 2.0);
  extra["ExtraData"] = "xyz";
  auto both = item("Base.esm", "000800", 3.0);
  both["ConnectedObjects"] = "abc";
  both["ExtraData"] = "xyz";
  const auto blueprint = fo4::forms::parse_settlement_blueprint(
      blueprint_text({connected, extra, both, item("Base.esm", "000800", 4.0)}));
  const auto env = make_env();
  const auto plan = fo4::forms::plan_settlement_blueprint(env, blueprint, *fo4::forms::blueprint_header_cell(env, blueprint), is_placeable);
  EXPECT_EQ(plan.placements.size(), 4u);
  EXPECT_EQ(plan.connected_objects_skipped, 2u);
  EXPECT_EQ(plan.extra_data_skipped, 2u);
}

// Must catch: an exterior batch sent to one cell, which the placement path refuses as a whole when any item is outside that grid.
TEST(SettlementBlueprint, ExteriorItemsGoToTheCellAtTheirGridPosition) {
  const auto blueprint = fo4::forms::parse_settlement_blueprint(blueprint_text(
      {item("Base.esm", "000800", 100.0), item("Base.esm", "000800", 5000.0), item("Base.esm", "000800", 9000.0)}, false));
  const auto env = make_env();
  const auto cell = fo4::forms::blueprint_header_cell(env, blueprint);
  ASSERT_TRUE(cell.has_value());
  EXPECT_EQ(cell->to_string(), "000830:Base.esm");

  const auto plan = fo4::forms::plan_settlement_blueprint(env, blueprint, *cell, is_placeable);
  EXPECT_FALSE(plan.interior);
  ASSERT_EQ(plan.placements.size(), 2u);
  EXPECT_EQ(plan.placements[0].cell.to_string(), "000830:Base.esm");
  EXPECT_EQ(plan.placements[1].cell.to_string(), "000831:Base.esm");
  ASSERT_EQ(plan.skipped.size(), 1u);
  EXPECT_EQ(plan.skipped[0].reason, fo4::forms::BlueprintSkipReason::no_cell);
  EXPECT_EQ(plan.skipped[0].index, 2u);
}

// Must catch: a header that names a missing plugin, a missing record or a non-cell record being used as the target cell.
TEST(SettlementBlueprint, HeaderCellMustBeALoadedCell) {
  const auto env = make_env();
  fo4::forms::SettlementBlueprint blueprint;
  blueprint.cell_plugin = "Base.esm";
  blueprint.cell_id = "000810";
  EXPECT_TRUE(fo4::forms::blueprint_header_cell(env, blueprint).has_value());
  blueprint.cell_plugin = "Other.esp";
  EXPECT_FALSE(fo4::forms::blueprint_header_cell(env, blueprint).has_value());
  blueprint.cell_plugin = "Base.esm";
  blueprint.cell_id = "000800";
  EXPECT_FALSE(fo4::forms::blueprint_header_cell(env, blueprint).has_value());
  blueprint.cell_id = "000999";
  EXPECT_FALSE(fo4::forms::blueprint_header_cell(env, blueprint).has_value());
  blueprint.cell_id = "zz";
  EXPECT_FALSE(fo4::forms::blueprint_header_cell(env, blueprint).has_value());
}
