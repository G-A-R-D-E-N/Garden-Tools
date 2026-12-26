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
namespace authoring_tests {
namespace {
using namespace fo4::test::cell_edit;
float f32_at(const fo4::Subrecord& sub, std::size_t offset) {
  float value = 0.0f;
  std::memcpy(&value, sub.data.data() + offset, 4);
  return value;
}
std::uint32_t u32_at(const fo4::Subrecord& sub, std::size_t offset) {
  std::uint32_t value = 0;
  std::memcpy(&value, sub.data.data() + offset, 4);
  return value;
}
std::size_t count_of(const fo4::Record& record, std::string_view signature) {
  const auto wanted = fo4::Signature::from_string(signature);
  return static_cast<std::size_t>(std::count_if(record.subrecords.begin(), record.subrecords.end(),
                                                [&](const fo4::Subrecord& sub) { return sub.signature == wanted; }));
}
const auto k_cell = fo4::FormKey::parse("000804:Base.esm");
const auto k_marker = fo4::FormKey::parse("000911:Markers.esm");
class AuthoringTest : public CellEditTest {
protected:
  void SetUp() override {
    CellEditTest::SetUp();
    dir_.write("Markers.esm", make_plugin({}, {top("STAT", {rec("STAT", 0x911)})}), 1);
    paths_ = {dir_.path() / "Base.esm", dir_.path() / "Markers.esm"};
  }
  static fo4::Plugin edit_plugin() { return fo4::read_plugin(make_plugin({"Base.esm", "Markers.esm"}, {}), "Edit.esp"); }
  static fo4::forms::AuthoredSpec spec(fo4::forms::AuthoredKind kind) {
    fo4::forms::AuthoredSpec out;
    out.kind = kind;
    out.cell = k_cell;
    out.base = k_marker;
    out.transform = {10.0f, 20.0f, 30.0f, 0.0f, 0.0f, 0.0f};
    return out;
  }
};
}  // namespace
TEST(AxisAngle, MatchesTheSingleAxisRotationsStoredInTheVanillaMaster) {
  const auto z = fo4::forms::axis_angle_from_euler(0.0f, 0.0f, 4.712389f);
  EXPECT_NEAR(z[0], 0.0f, 1e-4f);
  EXPECT_NEAR(z[2], -1.0f, 1e-4f);
  EXPECT_NEAR(z[3], 1.570796f, 1e-4f);
  const auto x = fo4::forms::axis_angle_from_euler(1.570796f, 0.0f, 0.0f);
  EXPECT_NEAR(x[0], 1.0f, 1e-4f);
  EXPECT_NEAR(x[3], 1.570796f, 1e-4f);
  const auto none = fo4::forms::axis_angle_from_euler(0.0f, 0.0f, 0.0f);
  EXPECT_FLOAT_EQ(none[2], 1.0f);
  EXPECT_FLOAT_EQ(none[3], 0.0f);
}
TEST_F(AuthoringTest, ABaseFromANonMasterAddsItsOwnerAsAMaster) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = fo4::read_plugin(make_plugin({"Base.esm"}, {}), "Edit.esp");
  auto room = spec(fo4::forms::AuthoredKind::room);
  room.base = k_marker;
  const auto key = fo4::forms::create_authored_reference(patch, env, room);
  EXPECT_EQ(patch.header.masters.size(), 2u);
  EXPECT_NE(fo4::find_record(patch, key), nullptr);
}
TEST_F(AuthoringTest, PortalLinksTwoRoomsBothWays) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = edit_plugin();
  const auto room_a = fo4::forms::create_authored_reference(patch, env, spec(fo4::forms::AuthoredKind::room));
  const auto room_b = fo4::forms::create_authored_reference(patch, env, spec(fo4::forms::AuthoredKind::room));
  ASSERT_TRUE(has_subrecord(*fo4::find_record(patch, room_a), "XRMR"));
  auto portal_spec = spec(fo4::forms::AuthoredKind::portal);
  portal_spec.width = 100.0f;
  portal_spec.height = 200.0f;
  portal_spec.room_a = room_a;
  portal_spec.room_b = room_b;
  const auto portal = fo4::forms::create_authored_reference(patch, env, portal_spec);
  const auto* record = fo4::find_record(patch, portal);
  ASSERT_NE(record, nullptr);
  const auto* xpod = subrecord_of(*record, "XPOD");
  ASSERT_NE(xpod, nullptr);
  EXPECT_EQ(xpod->data.size(), 8u);
  EXPECT_EQ(u32_at(*xpod, 0), fo4::find_record(patch, room_a)->header.form_id.value());
  EXPECT_EQ(u32_at(*xpod, 4), fo4::find_record(patch, room_b)->header.form_id.value());
  const auto* xptl = subrecord_of(*record, "XPTL");
  ASSERT_NE(xptl, nullptr);
  EXPECT_EQ(xptl->data.size(), 36u);
  EXPECT_FLOAT_EQ(f32_at(*xptl, 0), 100.0f);
  EXPECT_FLOAT_EQ(f32_at(*xptl, 12), 20.0f);
  const auto* a = fo4::find_record(patch, room_a);
  EXPECT_EQ(count_of(*a, "XLRM"), 1u);
  EXPECT_EQ(static_cast<unsigned>(subrecord_of(*a, "XRMR")->data[0]), 1u);
  EXPECT_EQ(u32_at(*subrecord_of(*a, "XLRM"), 0), fo4::find_record(patch, room_b)->header.form_id.value());
  EXPECT_EQ(count_of(*fo4::find_record(patch, room_b), "XLRM"), 1u);
}
TEST_F(AuthoringTest, PortalNeedsTwoDifferentRoomReferences) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = edit_plugin();
  const auto room = fo4::forms::create_authored_reference(patch, env, spec(fo4::forms::AuthoredKind::room));
  const auto plain = fo4::forms::create_authored_reference(patch, env, spec(fo4::forms::AuthoredKind::multibound));
  auto portal_spec = spec(fo4::forms::AuthoredKind::portal);
  portal_spec.width = 100.0f;
  portal_spec.height = 100.0f;
  portal_spec.room_a = room;
  portal_spec.room_b = room;
  EXPECT_THROW(fo4::forms::create_authored_reference(patch, env, portal_spec), fo4::PlacedReferenceError);
  portal_spec.room_b = plain;
  const auto before = patch.groups.size();
  EXPECT_THROW(fo4::forms::create_authored_reference(patch, env, portal_spec), fo4::PlacedReferenceError);
  EXPECT_EQ(patch.groups.size(), before);
  EXPECT_EQ(count_of(*fo4::find_record(patch, room), "XLRM"), 0u);
}
TEST_F(AuthoringTest, OcclusionPlaneWritesAxisAngleAndRefusesAnEmptyPlane) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = edit_plugin();
  auto plane = spec(fo4::forms::AuthoredKind::occlusion_plane);
  plane.width = 300.0f;
  plane.height = 400.0f;
  plane.transform.rx = 1.570796f;
  const auto key = fo4::forms::create_authored_reference(patch, env, plane);
  const auto* xocp = subrecord_of(*fo4::find_record(patch, key), "XOCP");
  ASSERT_NE(xocp, nullptr);
  EXPECT_EQ(xocp->data.size(), 36u);
  EXPECT_FLOAT_EQ(f32_at(*xocp, 4), 400.0f);
  EXPECT_NEAR(f32_at(*xocp, 20), 1.0f, 1e-4f);
  EXPECT_NEAR(f32_at(*xocp, 32), 1.570796f, 1e-4f);
  EXPECT_FALSE(has_subrecord(*fo4::find_record(patch, key), "XORD"));
  plane.width = 0.0f;
  EXPECT_THROW(fo4::forms::create_authored_reference(patch, env, plane), fo4::PlacedReferenceError);
}
TEST_F(AuthoringTest, OcclusionBoxMakesSixLinkedFacePlanes) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = edit_plugin();
  const fo4::forms::OcclusionBoxSpec box{k_cell, k_marker, {10.0f, 20.0f, 30.0f, 0.0f, 0.0f, 0.0f}, {30.0f, 50.0f, 70.0f}};
  const auto keys = fo4::forms::create_occlusion_box(patch, env, box);
  ASSERT_EQ(keys.size(), 6u);
  const auto id_of = [&](std::size_t index) { return fo4::find_record(patch, keys[index])->header.form_id.value(); };
  const auto plane = [&](std::size_t index) { return subrecord_of(*fo4::find_record(patch, keys[index]), "XOCP"); };
  ASSERT_NE(plane(0), nullptr);
  EXPECT_FLOAT_EQ(f32_at(*plane(0), 0), 100.0f);
  EXPECT_FLOAT_EQ(f32_at(*plane(0), 4), 140.0f);
  EXPECT_FLOAT_EQ(f32_at(*plane(0), 8), 40.0f);
  EXPECT_NEAR(f32_at(*plane(0), 28), 1.0f, 1e-4f);
  EXPECT_NEAR(f32_at(*plane(0), 32), 1.570796f, 1e-4f);
  EXPECT_FLOAT_EQ(f32_at(*plane(2), 0), 60.0f);
  EXPECT_FLOAT_EQ(f32_at(*plane(2), 4), 140.0f);
  EXPECT_FLOAT_EQ(f32_at(*plane(2), 12), 70.0f);
  EXPECT_FLOAT_EQ(f32_at(*plane(2), 32), 0.0f);
  EXPECT_FLOAT_EQ(f32_at(*plane(4), 4), 100.0f);
  EXPECT_FLOAT_EQ(f32_at(*plane(4), 16), 100.0f);
  EXPECT_NEAR(f32_at(*plane(4), 20), 1.0f, 1e-4f);
  const auto* xord = subrecord_of(*fo4::find_record(patch, keys[0]), "XORD");
  ASSERT_NE(xord, nullptr);
  EXPECT_EQ(xord->data.size(), 16u);
  EXPECT_EQ(u32_at(*xord, 0), id_of(2));
  EXPECT_EQ(u32_at(*xord, 4), id_of(3));
  EXPECT_EQ(u32_at(*xord, 8), id_of(5));
  EXPECT_EQ(u32_at(*xord, 12), id_of(4));
  for (std::size_t index = 0; index < 6; ++index) {
    const auto* links = subrecord_of(*fo4::find_record(patch, keys[index]), "XORD");
    ASSERT_NE(links, nullptr);
    for (std::size_t slot = 0; slot < 4; ++slot) {
      const auto linked = u32_at(*links, slot * 4);
      EXPECT_NE(linked, id_of(index));
      EXPECT_NE(linked, 0u);
    }
  }
}
TEST_F(AuthoringTest, OcclusionBoxTurnsWithTheBoxAndRefusesAFlatBox) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = edit_plugin();
  fo4::forms::OcclusionBoxSpec box{k_cell, k_marker, {10.0f, 20.0f, 30.0f, 0.0f, 0.0f, 1.570796f}, {30.0f, 50.0f, 70.0f}};
  const auto keys = fo4::forms::create_occlusion_box(patch, env, box);
  const auto* first = subrecord_of(*fo4::find_record(patch, keys[0]), "XOCP");
  ASSERT_NE(first, nullptr);
  EXPECT_NEAR(f32_at(*first, 8), 10.0f, 1e-3f);
  EXPECT_NEAR(f32_at(*first, 12), 50.0f, 1e-3f);
  EXPECT_NEAR(f32_at(*first, 16), 30.0f, 1e-3f);
  const auto before = patch.groups.size();
  box.half_extents[1] = 0.0f;
  EXPECT_THROW(fo4::forms::create_occlusion_box(patch, env, box), fo4::PlacedReferenceError);
  EXPECT_EQ(patch.groups.size(), before);
}
TEST_F(AuthoringTest, MultiboundIsAssignedToReferencesAndRefusesAPlainTarget) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = edit_plugin();
  auto bound = spec(fo4::forms::AuthoredKind::multibound);
  bound.size = {100.0f, 200.0f, 300.0f};
  const auto multibound = fo4::forms::create_authored_reference(patch, env, bound);
  const auto* xmbo = subrecord_of(*fo4::find_record(patch, multibound), "XMBO");
  ASSERT_NE(xmbo, nullptr);
  EXPECT_FLOAT_EQ(f32_at(*xmbo, 8), 300.0f);
  const std::vector<fo4::FormKey> refs{fo4::FormKey::parse("000811:Base.esm"), multibound, fo4::FormKey::parse("000999:Base.esm")};
  const auto result = fo4::forms::assign_multibound(patch, env, multibound, refs);
  EXPECT_EQ(result.changed, 1u);
  EXPECT_EQ(result.skipped.size(), 2u);
  EXPECT_EQ(u32_at(*subrecord_of(*fo4::find_record(patch, refs[0]), "XMBR"), 0), fo4::find_record(patch, multibound)->header.form_id.value());
  const std::vector<fo4::FormKey> cleared{refs[0]};
  EXPECT_EQ(fo4::forms::assign_multibound(patch, env, std::nullopt, cleared).changed, 1u);
  EXPECT_FALSE(has_subrecord(*fo4::find_record(patch, refs[0]), "XMBR"));
  const auto plain = fo4::forms::create_authored_reference(patch, env, spec(fo4::forms::AuthoredKind::room));
  EXPECT_THROW(fo4::forms::assign_multibound(patch, env, plain, cleared), fo4::PlacedReferenceError);
}
TEST_F(AuthoringTest, PrimitiveWritesTypeSizeAndColourAndRejectsABadType) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = edit_plugin();
  auto prim = spec(fo4::forms::AuthoredKind::primitive);
  prim.size = {64.0f, 32.0f, 16.0f};
  prim.primitive_type = 2;
  prim.color = {0.5f, 0.25f, 0.125f, 1.0f};
  const auto key = fo4::forms::create_authored_reference(patch, env, prim);
  const auto* xprm = subrecord_of(*fo4::find_record(patch, key), "XPRM");
  ASSERT_NE(xprm, nullptr);
  EXPECT_EQ(xprm->data.size(), 32u);
  EXPECT_FLOAT_EQ(f32_at(*xprm, 4), 32.0f);
  EXPECT_FLOAT_EQ(f32_at(*xprm, 16), 0.25f);
  EXPECT_EQ(u32_at(*xprm, 28), 2u);
  prim.primitive_type = 4;
  EXPECT_THROW(fo4::forms::create_authored_reference(patch, env, prim), fo4::PlacedReferenceError);
  prim.primitive_type = 1;
  prim.size = {-1.0f, 1.0f, 1.0f};
  EXPECT_THROW(fo4::forms::create_authored_reference(patch, env, prim), fo4::PlacedReferenceError);
}
class WorkshopTest : public ::testing::Test {
protected:
  void SetUp() override {
    const auto pos = floats({100.0f, 200.0f, 0.0f, 0.0f, 0.0f, 0.0f});
    const auto refs = grp(0xA00, 6, {grp(0xA00, 9, {rec("REFR", 0xA10, {{"NAME", bytes_of({0x920})}, {"DATA", pos}}),
                                rec("REFR", 0xA11, {{"NAME", bytes_of({0x923})}, {"DATA", pos}, {"XPRM", xprm_bytes()}}),
                                rec("REFR", 0xA12, {{"NAME", bytes_of({0x920})}, {"DATA", pos}, {"XLCN", bytes_of({0x922})},
                                                    {"XLKR", bytes_of({0x921, 0xA11})}}), rec("REFR", 0xA13, {{"NAME", bytes_of({0x923})}, {"DATA", pos}})})});
    const auto cell = rec("CELL", 0xA00, {{"EDID", zstr("ShopCell")}, {"DATA", {std::byte{1}, std::byte{0}}}});
    dir_.write("Shop.esm", make_plugin({}, {top("CONT", {rec("CONT", 0x920)}), top("KYWD", {rec("KYWD", 0x921)}),
                                top("LCTN", {rec("LCTN", 0x922)}), top("ACTI", {rec("ACTI", 0x923)}), top("CELL", {grp(0, 2, {grp(0, 3, {cell, refs})})})}), 0);
    paths_ = {dir_.path() / "Shop.esm"};
  }
  static fo4::forms::WorkshopSetup setup(const char* workbench) {
    fo4::forms::WorkshopSetup out;
    out.workbench = fo4::FormKey::parse(std::string(workbench) + ":Shop.esm");
    out.primitive_keyword = fo4::FormKey::parse("000921:Shop.esm");
    return out;
  }
  fo4::test::TempDataDir dir_;
  std::vector<std::filesystem::path> paths_;
};
TEST_F(WorkshopTest, ACompleteWorkshopHasNoIssues) {
  const auto env = fo4::env::Environment::load(paths_);
  const auto report = fo4::forms::validate_workshop_setup(env, setup("000A12"));
  EXPECT_TRUE(report.issues.empty());
  EXPECT_EQ(report.linked_primitive, fo4::FormKey::parse("000A11:Shop.esm"));
  EXPECT_EQ(report.location, fo4::FormKey::parse("000922:Shop.esm"));
}
TEST_F(WorkshopTest, MissingPiecesAreReportedAsFixableOnlyWhenTheRequestCarriesTheInput) {
  const auto env = fo4::env::Environment::load(paths_);
  auto request = setup("000A10");
  auto report = fo4::forms::validate_workshop_setup(env, request);
  ASSERT_EQ(report.issues.size(), 2u);
  EXPECT_FALSE(report.issues[0].fixable);
  EXPECT_FALSE(report.issues[1].fixable);
  request.location = fo4::FormKey::parse("000922:Shop.esm");
  request.primitive_base = fo4::FormKey::parse("000923:Shop.esm");
  report = fo4::forms::validate_workshop_setup(env, request);
  ASSERT_EQ(report.issues.size(), 2u);
  EXPECT_TRUE(report.issues[0].fixable);
  EXPECT_TRUE(report.issues[1].fixable);
  EXPECT_EQ(fo4::forms::validate_workshop_setup(env, setup("000A13")).issues.front().code, "workbench_base");
  EXPECT_EQ(fo4::forms::validate_workshop_setup(env, setup("000A99")).issues.front().code, "workbench_missing");
  request.primitive = fo4::FormKey::parse("000A13:Shop.esm");
  const auto bad = fo4::forms::validate_workshop_setup(env, request);
  EXPECT_EQ(bad.issues.back().code, "primitive_invalid");
}
TEST_F(WorkshopTest, ASecondApplyBeforeReloadAddsNothing) {
  const auto env = fo4::env::Environment::load(paths_);
  auto request = setup("000A10");
  request.location = fo4::FormKey::parse("000922:Shop.esm");
  request.primitive_base = fo4::FormKey::parse("000923:Shop.esm");
  auto patch = fo4::read_plugin(make_plugin({"Shop.esm"}, {}), "Fix.esp");
  fo4::forms::apply_workshop_setup(patch, env, request);
  const auto cell = fo4::FormKey::parse("000A00:Shop.esm");
  const auto placed = fo4::forms::placed_references_for_cell(patch, cell).size();
  const auto again = fo4::forms::apply_workshop_setup(patch, env, request);
  EXPECT_TRUE(again.issues.empty());
  EXPECT_TRUE(again.linked_primitive.has_value());
  EXPECT_EQ(fo4::forms::placed_references_for_cell(patch, cell).size(), placed);
  EXPECT_EQ(count_of(*fo4::find_record(patch, request.workbench), "XLKR"), 1u);
}
TEST_F(WorkshopTest, ApplyCreatesThePrimitiveLinksItAndSetsTheLocation) {
  const auto env = fo4::env::Environment::load(paths_);
  auto request = setup("000A10");
  request.location = fo4::FormKey::parse("000922:Shop.esm");
  request.primitive_base = fo4::FormKey::parse("000923:Shop.esm");
  auto patch = fo4::read_plugin(make_plugin({"Shop.esm"}, {}), "Fix.esp");
  const auto report = fo4::forms::apply_workshop_setup(patch, env, request);
  ASSERT_EQ(report.issues.size(), 2u);
  EXPECT_TRUE(report.issues[0].fixed);
  EXPECT_TRUE(report.issues[1].fixed);
  const auto* workbench = fo4::find_record(patch, request.workbench);
  ASSERT_NE(workbench, nullptr);
  EXPECT_EQ(u32_at(*subrecord_of(*workbench, "XLCN"), 0), 0x00000922u);
  const auto* link = subrecord_of(*workbench, "XLKR");
  ASSERT_NE(link, nullptr);
  EXPECT_EQ(u32_at(*link, 0), 0x00000921u);
  const auto primitive = fo4::forms::placed_references_for_cell(patch, fo4::FormKey::parse("000A00:Shop.esm"));
  bool found = false;
  for (const auto& view : primitive) found = found || (view.record != nullptr && has_subrecord(*view.record, "XPRM"));
  EXPECT_TRUE(found);
}
}  // namespace authoring_tests
namespace batch_tests {
namespace {
using namespace fo4::test::cell_edit;
class BatchTest : public CellEditTest {
protected:
  void SetUp() override {
    CellEditTest::SetUp();
    dir_.write("Bases.esm", make_plugin({}, {top("STAT", {rec("STAT", 0x911)}), top("NPC_", {rec("NPC_", 0x910)}),
                                            top("LAYR", {rec("LAYR", 0x912)})}), 1);
    paths_ = {dir_.path() / "Base.esm", dir_.path() / "Bases.esm", dir_.path() / "Patch.esp"};
  }
  static fo4::Plugin edit_plugin() {
    return fo4::read_plugin(make_plugin({"Base.esm", "Bases.esm"}, {}), "Edit.esp");
  }
  static std::uint32_t u32_of(const fo4::Record& record, std::string_view signature) {
    const auto* sub = subrecord_of(record, signature);
    std::uint32_t value = 0;
    if (sub != nullptr && sub->data.size() >= 4) std::memcpy(&value, sub->data.data(), 4);
    return value;
  }
};
const auto k_cell = fo4::FormKey::parse("000802:Base.esm");
const auto k_old_base = fo4::FormKey::parse("000820:Base.esm");
const auto k_stat = fo4::FormKey::parse("000911:Bases.esm");
const auto k_npc = fo4::FormKey::parse("000910:Bases.esm");
const auto k_layer = fo4::FormKey::parse("000912:Bases.esm");
}  // namespace
TEST_F(BatchTest, CellScopeListsLiveReferencesAndHonoursTheBaseFilter) {
  const auto env = fo4::env::Environment::load(paths_);
  fo4::forms::BatchSelection selection;
  selection.scope = fo4::forms::BatchScope::cell;
  selection.cell = k_cell;
  EXPECT_EQ(fo4::forms::collect_batch_targets(env, selection).references.size(), 4u);
  selection.match_base = k_stat;
  EXPECT_TRUE(fo4::forms::collect_batch_targets(env, selection).references.empty());
  selection.match_base = k_old_base;
  const auto hits = fo4::forms::collect_batch_targets(env, selection);
  EXPECT_EQ(hits.references.size(), 4u);
  EXPECT_EQ(hits.cells, 1u);
}
TEST_F(BatchTest, LoadedScopeNeedsABaseAndFindsReferencesAcrossCells) {
  const auto env = fo4::env::Environment::load(paths_);
  fo4::forms::BatchSelection selection;
  selection.scope = fo4::forms::BatchScope::loaded;
  EXPECT_THROW(fo4::forms::collect_batch_targets(env, selection), fo4::PlacedReferenceError);
  selection.match_base = k_old_base;
  EXPECT_EQ(fo4::forms::collect_batch_targets(env, selection).references.size(), 4u);
}
TEST_F(BatchTest, ReferencesScopeDropsDeletedMissingAndDuplicateKeys) {
  const auto env = fo4::env::Environment::load(paths_);
  fo4::forms::BatchSelection selection;
  selection.references = {fo4::FormKey::parse("000811:Base.esm"), fo4::FormKey::parse("000811:Base.esm"),
                          fo4::FormKey::parse("000813:Base.esm"), fo4::FormKey::parse("000999:Base.esm")};
  EXPECT_EQ(fo4::forms::collect_batch_targets(env, selection).references.size(), 1u);
}
TEST_F(BatchTest, ReplaceBaseRewritesNameAndSkipsDeletedReferences) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = edit_plugin();
  const std::vector<fo4::FormKey> refs{fo4::FormKey::parse("000811:Base.esm"), fo4::FormKey::parse("000813:Base.esm")};
  fo4::forms::BatchAction action;
  action.replace_base = k_stat;
  const auto result = fo4::forms::apply_placed_batch(patch, env, refs, action);
  EXPECT_EQ(result.changed, 1u);
  ASSERT_EQ(result.skipped.size(), 1u);
  const auto* record = fo4::find_record(patch, refs[0]);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(u32_of(*record, "NAME"), 0x01000911u);
}
TEST_F(BatchTest, NpcBaseIsRefusedOnAPlainReferenceAndUnknownBaseThrows) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = edit_plugin();
  const std::vector<fo4::FormKey> refs{fo4::FormKey::parse("000811:Base.esm")};
  fo4::forms::BatchAction action;
  action.replace_base = k_npc;
  const auto result = fo4::forms::apply_placed_batch(patch, env, refs, action);
  EXPECT_EQ(result.changed, 0u);
  EXPECT_EQ(result.skipped.size(), 1u);
  EXPECT_EQ(fo4::find_record(patch, refs[0]), nullptr);
  action.replace_base = fo4::FormKey::parse("000999:Bases.esm");
  EXPECT_THROW(fo4::forms::apply_placed_batch(patch, env, refs, action), fo4::PlacedReferenceError);
}
TEST_F(BatchTest, ASkippedReferenceLeavesNoCellOrWorldCopyInThePatch) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = edit_plugin();
  const auto world = fo4::FormKey::parse("000800:Base.esm");
  const std::vector<fo4::FormKey> refs{fo4::FormKey::parse("000811:Base.esm")};
  fo4::forms::BatchAction action;
  action.replace_base = k_npc;
  EXPECT_EQ(fo4::forms::apply_placed_batch(patch, env, refs, action).skipped.size(), 1u);
  EXPECT_EQ(fo4::find_record(patch, refs[0]), nullptr);
  EXPECT_EQ(fo4::find_record(patch, k_cell), nullptr);
  EXPECT_EQ(fo4::find_record(patch, world), nullptr);
  EXPECT_TRUE(patch.groups.empty());
  const std::vector<fo4::FormKey> mixed{refs[0], fo4::FormKey::parse("000812:Base.esm")};
  action.replace_base = k_stat;
  action.enable_parent = std::optional<fo4::forms::EnableParentEdit>{fo4::forms::EnableParentEdit{mixed[0], 0}};
  const auto result = fo4::forms::apply_placed_batch(patch, env, mixed, action);
  EXPECT_EQ(result.changed, 1u);
  EXPECT_EQ(result.skipped.size(), 1u);
  EXPECT_EQ(fo4::find_record(patch, mixed[0]), nullptr);
  EXPECT_NE(fo4::find_record(patch, mixed[1]), nullptr);
}
TEST_F(BatchTest, LayerAndEnableParentAreSetAndCleared) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = edit_plugin();
  const auto ref = fo4::FormKey::parse("000811:Base.esm");
  const auto parent = fo4::FormKey::parse("000812:Base.esm");
  const std::vector<fo4::FormKey> refs{ref};
  fo4::forms::BatchAction action;
  action.layer = std::optional<fo4::FormKey>{k_layer};
  action.enable_parent = std::optional<fo4::forms::EnableParentEdit>{fo4::forms::EnableParentEdit{parent, 1}};
  EXPECT_EQ(fo4::forms::apply_placed_batch(patch, env, refs, action).changed, 1u);
  const auto* record = fo4::find_record(patch, ref);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(u32_of(*record, "XLYR"), 0x01000912u);
  EXPECT_EQ(u32_of(*record, "XESP"), 0x00000812u);
  action.layer = std::optional<fo4::FormKey>{};
  action.enable_parent = std::optional<fo4::forms::EnableParentEdit>{};
  EXPECT_EQ(fo4::forms::apply_placed_batch(patch, env, refs, action).changed, 1u);
  record = fo4::find_record(patch, ref);
  EXPECT_FALSE(has_subrecord(*record, "XLYR"));
  EXPECT_FALSE(has_subrecord(*record, "XESP"));
}
TEST_F(BatchTest, AnUnplaceableBaseOrANonLayerLayerIsRefused) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = edit_plugin();
  const std::vector<fo4::FormKey> refs{fo4::FormKey::parse("000811:Base.esm")};
  fo4::forms::BatchAction action;
  action.replace_base = k_layer;
  EXPECT_THROW(fo4::forms::apply_placed_batch(patch, env, refs, action), fo4::PlacedReferenceError);
  action.replace_base.reset();
  action.layer = std::optional<fo4::FormKey>{k_stat};
  EXPECT_THROW(fo4::forms::apply_placed_batch(patch, env, refs, action), fo4::PlacedReferenceError);
  EXPECT_EQ(fo4::find_record(patch, refs[0]), nullptr);
}
TEST_F(BatchTest, AReferenceCannotBeItsOwnEnableParent) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = edit_plugin();
  const auto ref = fo4::FormKey::parse("000811:Base.esm");
  const std::vector<fo4::FormKey> refs{ref};
  fo4::forms::BatchAction action;
  action.enable_parent = std::optional<fo4::forms::EnableParentEdit>{fo4::forms::EnableParentEdit{ref, 0}};
  const auto result = fo4::forms::apply_placed_batch(patch, env, refs, action);
  EXPECT_EQ(result.changed, 0u);
  EXPECT_EQ(result.skipped.size(), 1u);
}
TEST_F(BatchTest, PersistenceMovesAnExteriorReferenceIntoThePersistentGroup) {
  const auto env = fo4::env::Environment::load(paths_);
  auto patch = edit_plugin();
  const auto ref = fo4::FormKey::parse("000811:Base.esm");
  const std::vector<fo4::FormKey> refs{ref};
  fo4::forms::BatchAction action;
  action.persistent = true;
  const auto result = fo4::forms::apply_placed_batch(patch, env, refs, action);
  EXPECT_EQ(result.changed, 1u);
  EXPECT_TRUE(result.skipped.empty());
  const auto* record = fo4::find_record(patch, ref);
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(record->header.flags.is_persistent());
  EXPECT_EQ(bucket_type_of(patch, ref), 8);
}
}  // namespace batch_tests
}  // namespace sec_test_placed_reference_authoring

namespace sec_test_placed_reference {
using fo4::test::esm::zstr;
namespace {
using fo4::test::u32_bytes;
std::vector<std::byte> f32_bytes(float value) { return u32_bytes(std::bit_cast<std::uint32_t>(value)); }
void append_f32(std::vector<std::byte>& out, float value) {
  const auto bytes = f32_bytes(value);
  out.insert(out.end(), bytes.begin(), bytes.end());
}
std::vector<std::byte> transform_bytes(float base) {
  std::vector<std::byte> out;
  for (int i = 0; i < 6; ++i) append_f32(out, base + static_cast<float>(i));
  return out;
}
std::array<std::byte, 4> group_label(std::uint32_t value) {
  const auto bytes = u32_bytes(value);
  return {bytes[0], bytes[1], bytes[2], bytes[3]};
}
fo4::Group group(fo4::GroupType type, std::uint32_t label = 0) {
  fo4::Group out;
  out.header.group_type = static_cast<std::int32_t>(type);
  out.header.label = group_label(label);
  return out;
}
fo4::Record placed_record(fo4::Signature signature, const fo4::FormKey& key, const fo4::FormKey& base, const fo4::Plugin& plugin, float transformBase,
                          float scale, bool deleted = false) {
  fo4::Record record;
  record.header.signature = signature;
  record.form_key = key;
  record.header.form_id = fo4::encode_plugin_form_id(key, fo4::plugin_form_id_context(plugin));
  if (deleted) record.header.flags = fo4::RecordFlags{fo4::RecordFlags::deleted};
  record.subrecords.push_back({
      fo4::sig_name, u32_bytes(fo4::encode_plugin_form_id(base, fo4::plugin_form_id_context(plugin)).value()), false});
  record.subrecords.push_back({fo4::sig_edid, zstr("Placed"), false});
  record.subrecords.push_back({fo4::sig_data, transform_bytes(transformBase), false});
  record.subrecords.push_back({
      fo4::Signature::from_string("XSCL"), f32_bytes(scale), false});
  return record;
}
fo4::Plugin fixture() {
  fo4::Plugin plugin;
  plugin.key = fo4::PluginKey::from_filename("Patch.esp");
  plugin.header.next_form_id = 0x900;
  const fo4::FormKey cell{plugin.key, fo4::LocalFormId{0x800}};
  const fo4::FormKey base{plugin.key, fo4::LocalFormId{0x801}};
  const fo4::FormKey refr{plugin.key, fo4::LocalFormId{0x802}};
  const fo4::FormKey achr{plugin.key, fo4::LocalFormId{0x803}};
  fo4::Group top = group(fo4::GroupType::top);
  const auto label = fo4::encode_plugin_form_id(cell, fo4::plugin_form_id_context(plugin)).value();
  fo4::Group children = group(fo4::GroupType::cell_children, label);
  fo4::Group persistent = group(fo4::GroupType::cell_persistent_children, label);
  fo4::Group temporary = group(fo4::GroupType::cell_temporary_children, label);
  persistent.children.emplace_back(placed_record( fo4::Signature::from_string("REFR"), refr, base, plugin, 1.0f, 1.25f));
  temporary.children.emplace_back(placed_record( fo4::Signature::from_string("ACHR"), achr, base, plugin, 10.0f, 0.75f, true));
  children.children.emplace_back(std::move(persistent));
  children.children.emplace_back(std::move(temporary));
  top.children.emplace_back(std::move(children));
  plugin.groups.push_back(std::move(top));
  return plugin;
}
const fo4::Subrecord* find_subrecord(const fo4::Record& record, std::string_view signature) {
  const auto wanted = fo4::Signature::from_string(signature);
  const auto found = std::find_if(record.subrecords.begin(), record.subrecords.end(), [&](const fo4::Subrecord& sub) { return sub.signature == wanted; });
  return found == record.subrecords.end() ? nullptr : &*found;
}
}  // namespace
TEST(PlacedReference, EnumeratesPersistentAndTemporaryCellChildren) {
  auto plugin = fixture();
  const fo4::FormKey cell{plugin.key, fo4::LocalFormId{0x800}};
  const auto refs = fo4::forms::placed_references_for_cell(plugin, cell);
  ASSERT_EQ(refs.size(), 2u);
  EXPECT_EQ(refs[0].kind, fo4::forms::PlacedReferenceKind::object);
  EXPECT_TRUE(refs[0].persistent);
  EXPECT_FALSE(refs[0].deleted);
  ASSERT_TRUE(refs[0].base.has_value());
  EXPECT_EQ(refs[0].base->to_string(), "000801:Patch.esp");
  EXPECT_EQ(refs[0].editor_id, "Placed");
  EXPECT_FLOAT_EQ(refs[0].transform.x, 1.0f);
  EXPECT_FLOAT_EQ(refs[0].transform.rz, 6.0f);
  EXPECT_FLOAT_EQ(refs[0].scale, 1.25f);
  EXPECT_EQ(refs[1].kind, fo4::forms::PlacedReferenceKind::npc);
  EXPECT_FALSE(refs[1].persistent);
  EXPECT_TRUE(refs[1].deleted);
  EXPECT_FLOAT_EQ(refs[1].transform.x, 10.0f);
  EXPECT_FLOAT_EQ(refs[1].transform.rz, 15.0f);
  EXPECT_FLOAT_EQ(refs[1].scale, 0.75f);
}
TEST(PlacedReference, TransformMutationChangesOnlyDataAndInvalidatesOriginalBytes) {
  auto plugin = fixture();
  const fo4::FormKey refr{plugin.key, fo4::LocalFormId{0x802}};
  auto* before = const_cast<fo4::Record*>(fo4::find_record(plugin, refr));
  ASSERT_NE(before, nullptr);
  const auto originalName = before->subrecords[0].data;
  const auto originalScale = before->subrecords[3].data;
  before->original_range = {nullptr, 4, 12};
  plugin.original_range = {nullptr, 8, 20};
  ASSERT_TRUE(fo4::forms::set_placed_reference_transform( plugin, refr, {.x = 100.0f, .y = 200.0f, .z = 300.0f, .rx = 1.5f, .ry = 2.5f, .rz = 3.5f}));
  const auto* after = fo4::find_record(plugin, refr);
  ASSERT_NE(after, nullptr);
  const auto decoded = fo4::forms::decode_placed_reference(plugin, *after);
  ASSERT_TRUE(decoded.has_value());
  EXPECT_FLOAT_EQ(decoded->transform.x, 100.0f);
  EXPECT_FLOAT_EQ(decoded->transform.y, 200.0f);
  EXPECT_FLOAT_EQ(decoded->transform.z, 300.0f);
  EXPECT_FLOAT_EQ(decoded->transform.rx, 1.5f);
  EXPECT_FLOAT_EQ(decoded->transform.ry, 2.5f);
  EXPECT_FLOAT_EQ(decoded->transform.rz, 3.5f);
  EXPECT_FLOAT_EQ(decoded->scale, 1.25f);
  EXPECT_EQ(after->subrecords[0].data, originalName);
  EXPECT_EQ(after->subrecords[3].data, originalScale);
  EXPECT_TRUE(after->original_range.empty());
  EXPECT_TRUE(plugin.original_range.empty());
}
TEST(PlacedReference, RejectsMalformedDataTransactionally) {
  auto plugin = fixture();
  const fo4::FormKey refr{plugin.key, fo4::LocalFormId{0x802}};
  auto* record = const_cast<fo4::Record*>(fo4::find_record(plugin, refr));
  ASSERT_NE(record, nullptr);
  record->subrecords[2].data.resize(20);
  const auto before = record->subrecords[2].data;
  EXPECT_THROW( fo4::forms::set_placed_reference_transform( plugin, refr, {.x = 9.0f}), fo4::forms::PlacedReferenceError);
  const auto* after = fo4::find_record(plugin, refr);
  ASSERT_NE(after, nullptr);
  EXPECT_EQ(after->subrecords[2].data, before);
}
TEST(PlacedReference, DeletedReferenceWithoutDataDecodesAsDeleted) {
  auto plugin = fixture();
  const fo4::FormKey base{plugin.key, fo4::LocalFormId{0x801}};
  for (const auto* signature : {"REFR", "PHZD"}) {
    const fo4::FormKey key{plugin.key, fo4::LocalFormId{0x804}};
    auto record = placed_record(fo4::Signature::from_string(signature), key, base, plugin, 1.0f, 1.0f, true);
    std::erase_if(static_cast<std::vector<fo4::Subrecord>&>(record.subrecords), [](const fo4::Subrecord& sub) { return sub.signature == fo4::sig_data; });
    const auto view = fo4::forms::decode_placed_reference(plugin, record);
    ASSERT_TRUE(view.has_value()) << signature;
    EXPECT_TRUE(view->deleted) << signature;
    EXPECT_FLOAT_EQ(view->transform.x, 0.0f) << signature;
    EXPECT_FLOAT_EQ(view->transform.rz, 0.0f) << signature;
  }
}
TEST(PlacedReference, LiveReferenceWithoutDataIsRejected) {
  auto plugin = fixture();
  const fo4::FormKey base{plugin.key, fo4::LocalFormId{0x801}};
  const fo4::FormKey key{plugin.key, fo4::LocalFormId{0x804}};
  auto record = placed_record(fo4::Signature::from_string("PHZD"), key, base, plugin, 1.0f, 1.0f);
  std::erase_if(static_cast<std::vector<fo4::Subrecord>&>(record.subrecords), [](const fo4::Subrecord& sub) { return sub.signature == fo4::sig_data; });
  EXPECT_THROW(fo4::forms::decode_placed_reference(plugin, record), fo4::forms::PlacedReferenceError);
}
TEST(PlacedReference, EditorIdSetThenClearErasesEdidSubrecord) {
  auto plugin = fixture();
  const fo4::FormKey refr{plugin.key, fo4::LocalFormId{0x802}};
  ASSERT_TRUE(fo4::forms::set_placed_reference_editor_id(plugin, refr, "Crate"));
  const auto* renamed = fo4::find_record(plugin, refr);
  ASSERT_NE(renamed, nullptr);
  const auto* renamed_edid = find_subrecord(*renamed, "EDID");
  ASSERT_NE(renamed_edid, nullptr);
  EXPECT_EQ(renamed_edid->data, zstr("Crate"));
  ASSERT_TRUE(fo4::forms::set_placed_reference_editor_id(plugin, refr, ""));
  const auto* cleared = fo4::find_record(plugin, refr);
  ASSERT_NE(cleared, nullptr);
  EXPECT_EQ(find_subrecord(*cleared, "EDID"), nullptr);
}
TEST(PlacedReference, ScaleSetThenClearWritesAndRemovesXscl) {
  auto plugin = fixture();
  const fo4::FormKey refr{plugin.key, fo4::LocalFormId{0x802}};
  ASSERT_TRUE(fo4::forms::set_placed_reference_scale(plugin, refr, 2.0f));
  const auto* scaled = fo4::find_record(plugin, refr);
  ASSERT_NE(scaled, nullptr);
  const auto* scaled_xscl = find_subrecord(*scaled, "XSCL");
  ASSERT_NE(scaled_xscl, nullptr);
  EXPECT_EQ(scaled_xscl->data, f32_bytes(2.0f));
  ASSERT_TRUE(fo4::forms::set_placed_reference_scale(plugin, refr, std::nullopt));
  const auto* unscaled = fo4::find_record(plugin, refr);
  ASSERT_NE(unscaled, nullptr);
  EXPECT_EQ(find_subrecord(*unscaled, "XSCL"), nullptr);
}
TEST(PlacedReference, EnableParentSetWritesXespBytesAndClearRemovesIt) {
  auto plugin = fixture();
  const fo4::FormKey refr{plugin.key, fo4::LocalFormId{0x802}};
  const fo4::FormKey parent{plugin.key, fo4::LocalFormId{0x801}};
  ASSERT_TRUE(fo4::forms::set_placed_reference_enable_parent(plugin, refr, parent, 1));
  const auto* parented = fo4::find_record(plugin, refr);
  ASSERT_NE(parented, nullptr);
  const auto* xesp = find_subrecord(*parented, "XESP");
  ASSERT_NE(xesp, nullptr);
  ASSERT_EQ(xesp->data.size(), 8u);
  std::uint32_t parent_raw = 0;
  std::memcpy(&parent_raw, xesp->data.data(), 4);
  EXPECT_EQ(parent_raw, 0x801u);
  EXPECT_EQ(std::to_integer<int>(xesp->data[4]), 1);
  ASSERT_TRUE(fo4::forms::set_placed_reference_enable_parent(plugin, refr, std::nullopt, 0));
  const auto* unparented = fo4::find_record(plugin, refr);
  ASSERT_NE(unparented, nullptr);
  EXPECT_EQ(find_subrecord(*unparented, "XESP"), nullptr);
}
}  // namespace sec_test_placed_reference
