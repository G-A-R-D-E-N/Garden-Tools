#include "esm_test_helpers.hpp"
#include "esm_cell_world_fixture.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/forms/placed_reference_authoring.hpp"
#include "fo4/forms/placed_reference_batch.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/settlement_blueprint.hpp"
#include <bit>
#include <cmath>

namespace sec_test_placed_reference_authoring {
namespace collection_tests {
namespace {
using namespace fo4::test::cell_edit;
std::vector<std::byte> obnd(std::initializer_list<std::int16_t> values) {
  std::vector<std::byte> out(values.size() * 2);
  std::size_t at = 0;
  for (const auto value : values) {
    std::memcpy(out.data() + at, &value, 2);
    at += 2;
  }
  return out;
}
Node scene_ref(std::uint32_t id, std::uint32_t base, float x, float y, float z, std::vector<Sub> extra = {}) {
  std::vector<Sub> subs{{"NAME", bytes_of({base})}, {"DATA", floats({x, y, z, 0.0f, 0.0f, 0.5f})}};
  for (auto& sub : extra) subs.push_back(std::move(sub));
  return rec("REFR", id, std::move(subs));
}
class CollectionTest : public ::testing::Test {
protected:
  void SetUp() override {
    dir_.write("Statics.esm", make_plugin({}, {top("STAT", {rec("STAT", 0x911, {{"OBND", obnd({-10, -10, 0, 10, 10, 20})}}),
                                             rec("STAT", 0x912, {{"OBND", obnd({-5, -5, 0, 5, 5, 5})}})}),
                                top("NPC_", {rec("NPC_", 0x910)}), top("ACTI", {rec("ACTI", 0x913)})}), 0);
    const auto refs = grp(0x01000A00, 6, {grp(0x01000A00, 9, {scene_ref(0x01000A10, 0x911, 1000, 2000, 100, {{"XSCL", floats({2.0f})}}),
                                scene_ref(0x01000A11, 0x911, 1100, 2000, 100), scene_ref(0x01000A12, 0x912, 1000, 2100, 150),
                                scene_ref(0x01000A13, 0x910, 0, 0, 0), scene_ref(0x01000A14, 0x913, 0, 0, 0)})});
    const auto cell = rec("CELL", 0x01000A00, {{"EDID", zstr("SceneCell")}, {"DATA", {std::byte{1}, std::byte{0}}}});
    dir_.write("Scene.esm", make_plugin({"Statics.esm"}, {top("CELL", {grp(0, 2, {grp(0, 3, {cell, refs})})})}), 1);
    paths_ = {dir_.path() / "Statics.esm", dir_.path() / "Scene.esm"};
  }
  static fo4::Plugin edit_plugin() { return fo4::read_plugin(make_plugin({"Statics.esm", "Scene.esm"}, {}), "Edit.esp"); }
  static fo4::FormKey ref(const char* id) { return fo4::FormKey::parse(std::string(id) + ":Scene.esm"); }
  fo4::test::TempDataDir dir_;
  std::vector<std::filesystem::path> paths_;
};
const std::array<float, 3> k_pivot{1000.0f, 2000.0f, 100.0f};
}  // namespace
TEST_F(CollectionTest, StaticCollectionPlansDefaultPivotAndRefusesNonStaticMembers) {
  const auto env = fo4::env::Environment::load(paths_);
  const std::vector<fo4::FormKey> good{ref("000A10"), ref("000A11"), ref("000A12")};
  const auto plan = fo4::forms::plan_collection(env, fo4::forms::CollectionKind::static_collection, good, std::nullopt);
  EXPECT_EQ(plan.members.size(), 3u);
  EXPECT_TRUE(plan.refused.empty());
  EXPECT_NEAR(plan.pivot[0], 1033.333f, 0.01f);
  EXPECT_NEAR(plan.pivot[1], 2033.333f, 0.01f);
  EXPECT_FLOAT_EQ(plan.pivot[2], 100.0f);
  const std::vector<fo4::FormKey> mixed{ref("000A10"), ref("000A13"), ref("000A14"), ref("000A99")};
  const auto refused = fo4::forms::plan_collection(env, fo4::forms::CollectionKind::static_collection, mixed, std::nullopt);
  EXPECT_EQ(refused.members.size(), 1u);
  EXPECT_EQ(refused.refused.size(), 2u);
  EXPECT_EQ(refused.skipped.size(), 1u);
  auto patch = edit_plugin();
  EXPECT_THROW(fo4::forms::apply_collection(patch, env, refused, {"Mixed", false}), fo4::PlacedReferenceError);
  EXPECT_EQ(fo4::find_record(patch, fo4::FormKey::parse("000900:Edit.esp")), nullptr);
}
TEST_F(CollectionTest, StaticCollectionStoresPlacementsRelativeToThePivotGroupedByBase) {
  const auto env = fo4::env::Environment::load(paths_);
  const std::vector<fo4::FormKey> refs{ref("000A10"), ref("000A12"), ref("000A11")};
  const auto plan = fo4::forms::plan_collection(env, fo4::forms::CollectionKind::static_collection, refs, k_pivot);
  auto patch = edit_plugin();
  const auto result = fo4::forms::apply_collection(patch, env, plan, {"MyScol", false});
  EXPECT_EQ(result.members, 3u);
  const auto* scol = fo4::find_record(patch, result.record);
  ASSERT_NE(scol, nullptr);
  EXPECT_EQ(scol->header.signature.to_string(), "SCOL");
  EXPECT_TRUE(has_subrecord(*scol, "OBND"));
  const auto parts = fo4::forms::decode_static_collection_parts(patch, *scol);
  ASSERT_EQ(parts.size(), 2u);
  EXPECT_EQ(parts[0].static_record, fo4::FormKey::parse("000911:Statics.esm"));
  ASSERT_EQ(parts[0].placements.size(), 2u);
  EXPECT_FLOAT_EQ(parts[0].placements[0].x, 0.0f);
  EXPECT_FLOAT_EQ(parts[0].placements[0].scale, 2.0f);
  EXPECT_FLOAT_EQ(parts[0].placements[0].rz, 0.5f);
  EXPECT_FLOAT_EQ(parts[0].placements[1].x, 100.0f);
  EXPECT_EQ(parts[1].static_record, fo4::FormKey::parse("000912:Statics.esm"));
  EXPECT_FLOAT_EQ(parts[1].placements[0].y, 100.0f);
  EXPECT_FLOAT_EQ(parts[1].placements[0].z, 50.0f);
}
TEST_F(CollectionTest, PackInBuildsAHiddenCellWithRelativeContent) {
  const auto env = fo4::env::Environment::load(paths_);
  const std::vector<fo4::FormKey> refs{ref("000A10"), ref("000A11"), ref("000A12")};
  const auto plan = fo4::forms::plan_collection(env, fo4::forms::CollectionKind::pack_in, refs, k_pivot);
  auto patch = edit_plugin();
  const auto result = fo4::forms::apply_collection(patch, env, plan, {"MyPack", false});
  const auto* pkin = fo4::find_record(patch, result.record);
  ASSERT_NE(pkin, nullptr);
  EXPECT_EQ(pkin->header.signature.to_string(), "PKIN");
  ASSERT_TRUE(result.pack_in_cell.has_value());
  const auto* cell = fo4::find_record(patch, *result.pack_in_cell);
  ASSERT_NE(cell, nullptr);
  std::uint32_t cnam = 0;
  std::memcpy(&cnam, subrecord_of(*pkin, "CNAM")->data.data(), 4);
  EXPECT_EQ(cnam, cell->header.form_id.value());
  const auto* data = subrecord_of(*cell, "DATA");
  ASSERT_NE(data, nullptr);
  EXPECT_EQ(static_cast<unsigned>(data->data[0]), 0x01u);
  EXPECT_EQ(static_cast<unsigned>(data->data[1]), 0x04u);
  const auto views = fo4::forms::placed_references_for_cell(patch, *result.pack_in_cell);
  ASSERT_EQ(views.size(), 3u);
  float max_x = -1.0f;
  for (const auto& view : views) max_x = std::max(max_x, view.transform.x);
  EXPECT_FLOAT_EQ(max_x, 100.0f);
}
TEST_F(CollectionTest, ReplacingMembersPlacesOneReferenceAndDeletesTheOriginals) {
  const auto env = fo4::env::Environment::load(paths_);
  const std::vector<fo4::FormKey> refs{ref("000A10"), ref("000A11")};
  const auto plan = fo4::forms::plan_collection(env, fo4::forms::CollectionKind::static_collection, refs, k_pivot);
  auto patch = edit_plugin();
  const auto result = fo4::forms::apply_collection(patch, env, plan, {"ReplaceScol", true});
  ASSERT_TRUE(result.replacement.has_value());
  EXPECT_TRUE(result.skipped.empty());
  const auto* placed = fo4::find_record(patch, *result.replacement);
  ASSERT_NE(placed, nullptr);
  std::uint32_t name = 0;
  std::memcpy(&name, subrecord_of(*placed, "NAME")->data.data(), 4);
  EXPECT_EQ(name, fo4::find_record(patch, result.record)->header.form_id.value());
  for (const auto& key : refs) {
    const auto* original = fo4::find_record(patch, key);
    ASSERT_NE(original, nullptr);
    EXPECT_TRUE(original->header.flags.is_deleted());
  }
}
TEST_F(CollectionTest, AnEmptyPlanIsRefused) {
  const auto env = fo4::env::Environment::load(paths_);
  const std::vector<fo4::FormKey> none;
  const auto plan = fo4::forms::plan_collection(env, fo4::forms::CollectionKind::pack_in, none, std::nullopt);
  EXPECT_TRUE(plan.members.empty());
  auto patch = edit_plugin();
  EXPECT_THROW(fo4::forms::apply_collection(patch, env, plan, {"Empty", false}), fo4::PlacedReferenceError);
}
}  // namespace collection_tests
}  // namespace sec_test_placed_reference_authoring
