#include "fo4/environment/environment.hpp"
#include "fo4/forms/cell_audit.hpp"
#include "fo4/plugin/writer.hpp"
#include "env_node_fixture.hpp"
#include "temp_data_dir.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <filesystem>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

using namespace fo4::test::envnode;
using fo4::FormKey;
using fo4::forms::apply_cell_audit;
using fo4::forms::audit_plugin_cells;
using fo4::forms::CleanupApplyStatus;
using fo4::forms::CleanupReason;

constexpr std::uint32_t k_cell = 0x810;

Node statics() {
  return top("STAT", {rec("STAT", 0x900, {{"EDID", zstring("Crate")}}),
                      rec("STAT", 0x902, {{"EDID", zstring("Barrel")}}),
                      rec("STAT", 0x903, {{"EDID", zstring("Lamp")}})});
}

Node placed(std::uint32_t id, std::uint32_t base, float x, float y, float z, float rot_z = 0.0f,
            std::uint32_t flags = 0) {
  return rec("REFR", id, {{"NAME", bytes_of({base})}, {"DATA", floats({x, y, z, 0.0f, 0.0f, rot_z})}}, flags);
}

Node cell_block(std::vector<Node> temporary) {
  return top("CELL", {grp(0, 2, {grp(0, 3, {rec("CELL", k_cell, {{"DATA", {std::byte{0x01}, std::byte{0}}}}),
                                              grp(k_cell, 6, {grp(k_cell, 9, std::move(temporary))})})})});
}

void write_fixture(fo4::test::TempDataDir& dir) {
  dir.write("Base.esm",
            make_plugin({}, {statics(),
                             cell_block({placed(0x811, 0x900, 100, 200, 0), placed(0x812, 0x902, 300, 0, 0),
                                         placed(0x813, 0x902, 300, 0, 0), placed(0x817, 0x903, 900, 0, 0)})}),
            0);
  dir.write("Patch.esp",
            make_plugin({"Base.esm"},
                        {cell_block({placed(0x01000820, 0x900, 500, 0, 0), placed(0x01000821, 0x900, 500, 0, 0),
                                     placed(0x01000822, 0x900, 500, 0, 0, 0.3f),
                                     placed(0x01000823, 0x900, 100, 200, 0), placed(0x812, 0x902, 300, 0, 0),
                                     rec("REFR", 0x817, {}, 0x20)})}),
            1);
}

fo4::env::Environment load(fo4::test::TempDataDir& dir, const std::vector<std::string>& names) {
  std::vector<std::filesystem::path> paths;
  for (const auto& name : names) paths.push_back(dir.path() / name);
  return fo4::env::Environment::load(paths);
}

std::set<FormKey> survivors(const fo4::env::Environment& env, const FormKey& cell) {
  std::set<FormKey> keys;
  for (const auto& child : env.cell_children(cell)) keys.insert(child.ref->record->form_key);
  return keys;
}

}  // namespace

// Catches a report that lists a master's own duplicates: only the plugin's own duplicates must be listed, and 0.3 rad apart must not merge.
TEST(CellAudit, ReportsOnlyThePluginsOwnDuplicatesIdenticalOverridesAndDeletedReferences) {
  fo4::test::TempDataDir dir;
  write_fixture(dir);
  const auto env = load(dir, {"Base.esm", "Patch.esp"});
  const auto audit = audit_plugin_cells(env, *env.find_plugin("Patch.esp"), false);

  ASSERT_EQ(audit.duplicates.size(), 1u);
  const auto& entries = audit.duplicates.front().entries;
  ASSERT_EQ(entries.size(), 2u);
  EXPECT_EQ(entries[0].reference, FormKey::parse("000821:Patch.esp"));
  EXPECT_EQ(entries[0].kept, FormKey::parse("000820:Patch.esp"));
  EXPECT_EQ(entries[0].reason, CleanupReason::duplicate);
  EXPECT_EQ(entries[1].reference, FormKey::parse("000823:Patch.esp"));
  EXPECT_EQ(entries[1].kept, FormKey::parse("000811:Base.esm"));

  ASSERT_EQ(audit.identical.size(), 1u);
  EXPECT_EQ(audit.identical.front().key, FormKey::parse("000812:Base.esm"));
  EXPECT_EQ(audit.deleted_references, 1u);

  const auto base_only = audit_plugin_cells(env, *env.find_plugin("Base.esm"), false);
  EXPECT_TRUE(base_only.identical.empty());
}

// Catches an apply that leaves findings behind: the plugin must hold no listed finding afterwards and no unlisted reference may go.
TEST(CellAudit, ApplyRemovesWhatTheDryRunListedAndNothingElse) {
  fo4::test::TempDataDir dir;
  write_fixture(dir);
  const auto env = load(dir, {"Base.esm", "Patch.esp"});
  const auto index = *env.find_plugin("Patch.esp");
  const auto audit = audit_plugin_cells(env, index, false);

  auto patch = env.plugin(index);
  const auto result = apply_cell_audit(patch, env, audit);
  EXPECT_EQ(result.status, CleanupApplyStatus::applied);
  EXPECT_EQ(result.duplicates, 2u);
  EXPECT_EQ(result.identical, 1u);

  dir.write("Readback.esp", fo4::write_plugin(patch), 2);
  const auto after_env = load(dir, {"Base.esm", "Readback.esp"});
  EXPECT_EQ(survivors(after_env, FormKey::parse("000810:Base.esm")),
            (std::set<FormKey>{FormKey::parse("000811:Base.esm"), FormKey::parse("000812:Base.esm"),
                               FormKey::parse("000813:Base.esm"), FormKey::parse("000820:Readback.esp"),
                               FormKey::parse("000822:Readback.esp")}));
  const auto again = audit_plugin_cells(after_env, *after_env.find_plugin("Readback.esp"), false);
  EXPECT_TRUE(again.duplicates.empty());
  EXPECT_TRUE(again.identical.empty());
}

TEST(CellAudit, OnlyCellNarrowsEveryList) {
  fo4::test::TempDataDir dir;
  write_fixture(dir);
  const auto env = load(dir, {"Base.esm", "Patch.esp"});
  const auto other = audit_plugin_cells(env, *env.find_plugin("Patch.esp"), false, FormKey::parse("000999:Base.esm"));
  EXPECT_TRUE(other.duplicates.empty());
  EXPECT_TRUE(other.identical.empty());
  EXPECT_EQ(other.deleted_references, 0u);
}
