#include "fo4/environment/environment.hpp"
#include "fo4/previs/impact.hpp"
#include "env_node_fixture.hpp"
#include "temp_data_dir.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace {

using namespace fo4::test::envnode;
using fo4::FormKey;
using fo4::previs::ImpactCertainty;
using fo4::previs::previs_impact;

const std::vector<std::byte> k_stamp{std::byte{0x34}, std::byte{0x12}};

std::vector<Node> cell_with(std::uint32_t id, std::vector<Sub> subs, std::vector<Node> refs, std::uint32_t flags = 0) {
  subs.insert(subs.begin(), Sub{"DATA", {std::byte{0x01}, std::byte{0}}});
  std::vector<Node> out{rec("CELL", id, std::move(subs), flags)};
  if (!refs.empty()) out.push_back(grp(id, 6, {grp(id, 9, std::move(refs))}));
  return out;
}

Node ref(std::uint32_t id, std::uint16_t timestamp = 0) {
  return rec("REFR", id, {{"NAME", bytes_of({0x900})}}, 0, 131, timestamp);
}

std::vector<Sub> precombined() {
  return {{"PCMB", k_stamp}, {"VISI", k_stamp}, {"XCRI", bytes_of({1, 2, 0x55, 0x810, 0x56})}};
}

Node block(const std::vector<std::vector<Node>>& cells) {
  std::vector<Node> flat;
  for (const auto& cell : cells) flat.insert(flat.end(), cell.begin(), cell.end());
  return top("CELL", {grp(0, 2, {grp(0, 3, std::move(flat))})});
}

fo4::env::Environment load(fo4::test::TempDataDir& dir, const std::vector<std::string>& names) {
  std::vector<std::filesystem::path> paths;
  for (const auto& name : names) paths.push_back(dir.path() / name);
  return fo4::env::Environment::load(paths);
}

void write_base(fo4::test::TempDataDir& dir) {
  auto clustered = std::vector<Sub>{{"VISI", k_stamp}, {"RVIS", bytes_of({0x800})}};
  auto lone = std::vector<Sub>{{"VISI", k_stamp}, {"RVIS", bytes_of({0x804})}};
  dir.write("Base.esm",
            make_plugin({}, {block({cell_with(0x800, precombined(), {ref(0x810), ref(0x811)}),
                                    cell_with(0x803, clustered, {}), cell_with(0x804, lone, {}),
                                    cell_with(0x805, {}, {ref(0x850)})})}),
            0);
}

}  // namespace

// Catches a missing cluster neighbour or an unsaved edit shown as certain: only a cell with previs must warn, and unsaved edits must be may.
TEST(PrevisImpact, UnsavedEditsOfPrecombinedCellsWarnAndNeighboursComeFromTheSharedRoot) {
  fo4::test::TempDataDir dir;
  write_base(dir);
  dir.write("Patch.esp",
            make_plugin({"Base.esm"}, {block({cell_with(0x800, precombined(), {ref(0x810, 0x100), ref(0x811, 0x100)}),
                                              cell_with(0x805, {}, {ref(0x850)})})}),
            1);
  const auto env = load(dir, {"Base.esm", "Patch.esp"});
  const auto impact = previs_impact(env, *env.find_plugin("Patch.esp"));

  ASSERT_EQ(impact.size(), 2u);
  EXPECT_EQ(impact[0].cell, FormKey::parse("000800:Base.esm"));
  EXPECT_EQ(impact[0].certainty, ImpactCertainty::may);
  EXPECT_EQ(impact[0].edited, 2u);
  EXPECT_EQ(impact[0].reasons, (std::vector<std::string>{"precombined_reference_edited", "child_record_changed"}));
  EXPECT_EQ(impact[1].cell, FormKey::parse("000803:Base.esm"));
  EXPECT_EQ(impact[1].edited, 0u);
  EXPECT_EQ(impact[1].reasons, (std::vector<std::string>{"shares_cluster_tome:000800:Base.esm"}));
}

TEST(PrevisImpact, OnlyCellNarrowsTheScan) {
  fo4::test::TempDataDir dir;
  write_base(dir);
  dir.write("Patch.esp",
            make_plugin({"Base.esm"}, {block({cell_with(0x800, precombined(), {ref(0x810, 0x100)}),
                                              cell_with(0x805, {}, {ref(0x850)})})}),
            1);
  const auto env = load(dir, {"Base.esm", "Patch.esp"});
  const auto index = *env.find_plugin("Patch.esp");
  EXPECT_TRUE(previs_impact(env, index, FormKey::parse("000805:Base.esm")).empty());
  EXPECT_EQ(previs_impact(env, index, FormKey::parse("000800:Base.esm")).size(), 2u);
}

// Catches a NoPreVis override shown as only possible: the existing detect rule must make it loses.
TEST(PrevisImpact, ACellOverrideThatDisablesPrevisLosesItByTheDetectRules) {
  fo4::test::TempDataDir dir;
  write_base(dir);
  dir.write("Patch.esp", make_plugin({"Base.esm"}, {block({cell_with(0x800, {}, {}, 0x80)})}), 1);
  const auto env = load(dir, {"Base.esm", "Patch.esp"});
  const auto impact = previs_impact(env, *env.find_plugin("Patch.esp"));

  ASSERT_EQ(impact.size(), 1u);
  EXPECT_EQ(impact[0].cell, FormKey::parse("000800:Base.esm"));
  EXPECT_EQ(impact[0].certainty, ImpactCertainty::loses);
  EXPECT_EQ(impact[0].reasons,
            (std::vector<std::string>{"previs_disabled_by_override", "pcmb_dropped_by_override"}));
}

// Catches an untimed override of a precombined reference shown as only possible: it must be loses.
TEST(PrevisImpact, AnUntimedOverrideOfAPrecombinedReferenceLosesItByTheDetectRules) {
  fo4::test::TempDataDir dir;
  write_base(dir);
  dir.write("Patch.esp",
            make_plugin({"Base.esm"}, {block({cell_with(0x800, precombined(), {ref(0x810)})})}), 1);
  const auto env = load(dir, {"Base.esm", "Patch.esp"});
  const auto impact = previs_impact(env, *env.find_plugin("Patch.esp"));

  ASSERT_EQ(impact.size(), 2u);
  EXPECT_EQ(impact[0].certainty, ImpactCertainty::loses);
  EXPECT_EQ(impact[0].reasons,
            (std::vector<std::string>{"pcmb_record_untimed", "precombined_reference_edited"}));
  EXPECT_EQ(impact[1].certainty, ImpactCertainty::may);
}

TEST(PrevisImpact, ACellRuleTheOtherWinnerBreaksIsNotBlamedOnThisPlugin) {
  fo4::test::TempDataDir dir;
  write_base(dir);
  dir.write("Edit.esp", make_plugin({"Base.esm"}, {block({cell_with(0x800, precombined(), {})})}), 1);
  dir.write("Later.esp", make_plugin({"Base.esm"}, {block({cell_with(0x800, {}, {}, 0x80)})}), 1);
  const auto env = load(dir, {"Base.esm", "Edit.esp", "Later.esp"});
  EXPECT_TRUE(previs_impact(env, *env.find_plugin("Edit.esp")).empty());
}

// Detects: a reference rule that another plugin's override fires being reported as this plugin's loses.
TEST(PrevisImpact, AReferenceRuleAnotherPluginsOverrideFiresIsNotBlamedOnThisPlugin) {
  fo4::test::TempDataDir dir;
  auto both = std::vector<Sub>{{"PCMB", k_stamp}, {"VISI", k_stamp},
                               {"XCRI", bytes_of({1, 4, 0x55, 0x810, 0x55, 0x811, 0x55})}};
  dir.write("Base.esm", make_plugin({}, {block({cell_with(0x800, both, {ref(0x810), ref(0x811)})})}), 0);
  dir.write("Edit.esp", make_plugin({"Base.esm"}, {block({cell_with(0x800, both, {ref(0x811, 0x100)})})}), 1);
  dir.write("Untimed.esp", make_plugin({"Base.esm"}, {block({cell_with(0x800, both, {ref(0x810)})})}), 1);
  const auto env = load(dir, {"Base.esm", "Edit.esp", "Untimed.esp"});

  const auto edit = previs_impact(env, *env.find_plugin("Edit.esp"));
  ASSERT_EQ(edit.size(), 1u);
  EXPECT_EQ(edit[0].cell, FormKey::parse("000800:Base.esm"));
  EXPECT_EQ(edit[0].certainty, ImpactCertainty::may);
  EXPECT_EQ(edit[0].reasons, (std::vector<std::string>{"precombined_reference_edited"}));

  const auto untimed = previs_impact(env, *env.find_plugin("Untimed.esp"));
  ASSERT_EQ(untimed.size(), 1u);
  EXPECT_EQ(untimed[0].certainty, ImpactCertainty::loses);
  EXPECT_EQ(untimed[0].reasons,
            (std::vector<std::string>{"pcmb_record_untimed", "precombined_reference_edited"}));
}
