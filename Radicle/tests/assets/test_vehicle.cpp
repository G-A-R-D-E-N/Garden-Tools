#include "../../src/nif/fbx/fbx_document.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/nif/shape/shape_mesh.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/vehicle/vehicle_catalog.hpp"
#include "fo4/vehicle/vehicle_cut.hpp"
#include "fo4/vehicle/vehicle_export.hpp"
#include "fo4/vehicle/vehicle_plugin.hpp"
#include "fo4/vehicle/vehicle_tank.hpp"
#include "fo4/vehicle_mesh/cut.hpp"
#include "fo4/vehicle_mesh/fit.hpp"
#include "nif_build.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <map>
#include <numbers>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>

namespace test_vehicle_mesh_suite {

using namespace fo4::vehicle_mesh;

using Triangles = std::vector<std::uint32_t>;

Surface surface_of(const std::string& name, const std::vector<Vec3>& points, const Triangles& triangles) {
  Surface surface;
  surface.name = name;
  for (const auto& p : points) surface.positions.insert(surface.positions.end(), p.begin(), p.end());
  surface.triangles = triangles;
  return surface;
}

void add_box(Surface& surface, const Box& box) {
  const auto first = static_cast<std::uint32_t>(surface.positions.size() / 3);
  for (std::uint32_t corner = 0; corner < 8; ++corner) {
    surface.positions.insert(surface.positions.end(),
                             {box[(corner & 1U) != 0 ? 1 : 0], box[(corner & 2U) != 0 ? 3 : 2], box[(corner & 4U) != 0 ? 5 : 4]});
  }
  for (const std::uint32_t corner : {0, 2, 1, 1, 2, 3, 4, 5, 6, 5, 7, 6, 0, 1, 4, 1, 5, 4,
                                     2, 6, 3, 3, 6, 7, 0, 4, 2, 2, 4, 6, 1, 3, 5, 3, 7, 5}) {
    surface.triangles.push_back(first + corner);
  }
}

const Box k_near_box{-2.0f, 2.0f, -3.0f, 3.0f, -3.0f, 3.0f};
const Box k_far_box{-2.0f, 2.0f, 20.0f, 30.0f, -3.0f, 3.0f};

Mesh two_boxes() {
  Surface surface;
  surface.name = "Body";
  add_box(surface, k_near_box);
  add_box(surface, k_far_box);
  return Mesh{{surface}};
}

// A flat panel in x = 0 whose uvs equal its y and z, so blended vertices can be checked.
Mesh panel(float half_length) {
  const std::vector<Vec3> points{{0.0f, -half_length, -1.0f},
                                 {0.0f, half_length, -1.0f},
                                 {0.0f, half_length, 1.0f},
                                 {0.0f, -half_length, 1.0f}};
  Surface surface = surface_of("Panel", points, {0, 1, 2, 0, 2, 3});
  for (const auto& p : points) surface.uvs.insert(surface.uvs.end(), {p[1], p[2]});
  return Mesh{{surface}};
}

double area_of(const Mesh& mesh) {
  double total = 0.0;
  for (const auto& surface : mesh.surfaces) {
    for (std::size_t t = 0; t + 2 < surface.triangles.size(); t += 3) {
      std::array<std::array<double, 3>, 3> c{};
      for (std::size_t i = 0; i < 3; ++i) {
        for (std::size_t axis = 0; axis < 3; ++axis) c[i][axis] = surface.positions[surface.triangles[t + i] * 3 + axis];
      }
      const double ax = c[1][0] - c[0][0], ay = c[1][1] - c[0][1], az = c[1][2] - c[0][2];
      const double bx = c[2][0] - c[0][0], by = c[2][1] - c[0][1], bz = c[2][2] - c[0][2];
      total += std::hypot(ay * bz - az * by, az * bx - ax * bz, ax * by - ay * bx) / 2.0;
    }
  }
  return total;
}

Triangles first_triangles(std::uint32_t count) {
  Triangles out;
  for (std::uint32_t t = 0; t < count; ++t) out.push_back(t);
  return out;
}

void expect_near(const Vec3& actual, const Vec3& expected, float tolerance = 1e-3f) {
  for (std::size_t i = 0; i < 3; ++i) EXPECT_NEAR(actual[i], expected[i], tolerance) << "axis " << i;
}

std::vector<Vec3> ring(const Vec3& centre, const Vec3& u, const Vec3& v, float radius, int count) {
  std::vector<Vec3> out;
  for (int k = 0; k < count; ++k) {
    const float angle = 2.0f * std::numbers::pi_v<float> * static_cast<float>(k) / static_cast<float>(count);
    Vec3 p{};
    for (std::size_t i = 0; i < 3; ++i) p[i] = centre[i] + radius * (std::cos(angle) * u[i] + std::sin(angle) * v[i]);
    out.push_back(p);
  }
  return out;
}

// Regression: a baked mesh that drops the parent node's translation or applies the rotation transposed.
TEST(VehicleMesh, BakesNodeAndShapeTransformsIntoTheVertices) {
  fo4::nif::Transform parent;
  parent.t[0] = 10.0f;
  const fo4::nif::Transform turned{{0.0f, 0.0f, 5.0f}, {0.0f, -1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f}, 1.0f};
  const auto bytes = nif_build::build_nif(
      {"Shape"}, {nif_build::node_block("NiNode", parent, {1}), nif_build::triangle_block("BSTriShape", turned)}, {0});
  std::vector<std::string> warnings;
  const Mesh mesh = bake_mesh(fo4::nif::read_nif(bytes), warnings);
  ASSERT_EQ(mesh.surfaces.size(), 1U);
  nif_build::expect_floats(mesh.surfaces[0].positions, {10, 0, 5, 10, 1, 5, 9, 0, 5});
}

// Regression: a piece split apart along a seam whose two sides have their own vertices.
TEST(VehicleMesh, PiecesWeldVerticesThatShareAPosition) {
  const Mesh mesh{{surface_of("A", {{0, 0, 0}, {1, 0, 0}, {0, 1, 0}, {1, 0, 0}, {1, 1, 0}, {0, 1, 0}, {9, 0, 0}, {10, 0, 0}, {9, 1, 0}},
                              {0, 1, 2, 3, 4, 5, 6, 7, 8})}};
  const Pieces pieces = connected_pieces(mesh);
  EXPECT_EQ(pieces.count, 2U);
  EXPECT_EQ(pieces.of_triangle, (Triangles{0, 0, 1}));
}

// Regression: a delete that removes the wrong piece or leaves its vertices behind.
TEST(VehicleMesh, DeletesOnlyTheSelectedPiece) {
  const Mesh mesh = two_boxes();
  CutPlan plan;
  plan.deleted = piece_boxes(mesh, Triangles{0});
  ASSERT_EQ(plan.deleted.size(), 1U);
  const CutResult result = cut_mesh(mesh, plan);
  ASSERT_EQ(triangle_count(result.mesh), 12U);
  EXPECT_EQ(result.source.front(), 12U);
  EXPECT_EQ(result.mesh.surfaces[0].positions.size(), 24U);
}

// Regression: a fitted wheel that rejects its own tyre, or takes the body with it.
TEST(VehicleMesh, AFittedWheelTakesItsLoosePieceAndNothingElse) {
  const Mesh mesh = two_boxes();
  const WheelFit fit = fit_wheel(selected_points(mesh, first_triangles(12)));
  CutPlan plan;
  plan.parts.push_back({"Wheel", WheelRegion{fit.centre, fit.radius, fit.width, false}, {}, {}});
  const CutResult result = cut_mesh(mesh, plan);
  EXPECT_EQ(result.parts[0].triangles, 12U);
  EXPECT_EQ(std::count(result.owner.begin(), result.owner.end(), k_body), 12);
  ASSERT_TRUE(result.parts[0].pivot.has_value());
  expect_near(*result.parts[0].pivot, {0, 0, 0});
}

// Regression: a fused wheel cut that takes whole triangles, loses area or leaves new vertices without blended uvs.
TEST(VehicleMesh, AFusedWheelIsCutOutOfItsShape) {
  CutPlan plan;
  plan.parts.push_back({"Wheel", WheelRegion{{0, 0, 0}, 2.0f, 2.0f, true}, {}, {}});
  const CutResult result = cut_mesh(panel(10.0f), plan);
  const double taken = area_of(part_mesh(result, 0));
  EXPECT_GT(taken, 7.6);
  EXPECT_LT(taken, 7.75);
  EXPECT_NEAR(taken + area_of(part_mesh(result, k_body)), 40.0, 1e-3);
  const Surface& surface = result.mesh.surfaces[0];
  ASSERT_EQ(surface.uvs.size() / 2, surface.positions.size() / 3);
  for (std::size_t v = 0; v < surface.uvs.size() / 2; ++v) {
    EXPECT_NEAR(surface.uvs[v * 2], surface.positions[v * 3 + 1], 1e-3f);
    EXPECT_NEAR(surface.uvs[v * 2 + 1], surface.positions[v * 3 + 2], 1e-3f);
  }
}

// Regression: a slice that splits outside its limit boxes or takes the wrong side of the plane.
TEST(VehicleMesh, ASliceTakesWhatIsBehindItsPlaneInsideItsLimits) {
  CutPlan plan;
  plan.parts.push_back({"Door", SliceRegion{{{{0, 1, 0}, 0.0f}}, {}}, {}, {}});
  const CutResult sliced = cut_mesh(panel(5.0f), plan);
  EXPECT_NEAR(area_of(part_mesh(sliced, 0)), 10.0, 1e-3);
  ASSERT_TRUE(sliced.parts[0].bounds.has_value());
  EXPECT_LE((*sliced.parts[0].bounds)[3], 0.01f);

  plan.parts[0].region = SliceRegion{{{{0, 1, 0}, 0.0f}}, {{100, 101, 100, 101, 100, 101}}};
  const CutResult limited = cut_mesh(panel(5.0f), plan);
  EXPECT_EQ(triangle_count(limited.mesh), 2U);
  EXPECT_EQ(limited.parts[0].triangles, 0U);
}

// Regression: a triangle painted before a slice keeps only one of its fragments, or the slice takes it first.
TEST(VehicleMesh, PaintClaimsEveryFragmentOfAPaintedTriangle) {
  const Mesh mesh = panel(5.0f);
  CutPlan plan;
  plan.parts.push_back({"Paint", PaintRegion{middles_of(mesh, Triangles{0})}, {}, {}});
  plan.parts.push_back({"Door", SliceRegion{{{{0, 1, 0}, 0.0f}}, {}}, {}, {}});
  const CutResult result = cut_mesh(mesh, plan);
  EXPECT_EQ(result.parts[0].unmatched, 0U);
  EXPECT_NEAR(area_of(part_mesh(result, 0)), 10.0, 1e-3);
  EXPECT_NEAR(area_of(part_mesh(result, 1)), 7.5, 1e-3);
}

// Regression: a loose piece part swallowing triangles another part painted.
TEST(VehicleMesh, PaintedTrianglesAreClaimedBeforeLoosePieces) {
  const Mesh mesh = two_boxes();
  CutPlan plan;
  plan.parts.push_back({"Box", BoxRegion{{{-3, 3, -4, 4, -4, 4}}}, {}, {}});
  plan.parts.push_back({"Paint", PaintRegion{middles_of(mesh, Triangles{0})}, {}, {}});
  const CutResult result = cut_mesh(mesh, plan);
  EXPECT_EQ(result.owner[0], 1);
  EXPECT_EQ(result.parts[0].triangles, 11U);
  EXPECT_EQ(result.parts[1].triangles, 1U);
}

// Regression: paint on a deleted piece jumping to the nearest triangle that is left.
TEST(VehicleMesh, PaintOnADeletedPieceClaimsNothing) {
  const Mesh mesh = two_boxes();
  CutPlan plan;
  plan.deleted = piece_boxes(mesh, Triangles{0});
  plan.parts.push_back({"Paint", PaintRegion{middles_of(mesh, Triangles{0})}, {}, {}});
  const CutResult result = cut_mesh(mesh, plan);
  EXPECT_EQ(result.parts[0].triangles, 0U);
  EXPECT_EQ(result.parts[0].unmatched, 0U);
}

// Regression: a lamp click spreading to another shape behind the glass or past its radius.
TEST(VehicleMesh, ALampTakesTheNearestShapeWithinItsRadius) {
  const Mesh mesh{{surface_of("Glass", {{0, -1, -1}, {0, 1, -1}, {0, 1, 1}, {0, -1, 1}, {0, 50, 0}, {0, 51, 0}, {0, 50, 1}},
                              {0, 1, 2, 0, 2, 3, 4, 5, 6}),
                   surface_of("Frame", {{-0.5f, -1, -1}, {-0.5f, 1, -1}, {-0.5f, 1, 1}}, {0, 1, 2})}};
  CutPlan plan;
  plan.parts.push_back({"Lamp", LampRegion{{{0.1f, 0, 0}}, 5.0f}, {}, {}});
  const CutResult result = cut_mesh(mesh, plan);
  EXPECT_EQ(result.owner, (std::vector<std::int32_t>{0, 0, k_body, k_body}));
}

// Regression: a tail lamp box taking the front-facing side of a panel.
TEST(VehicleMesh, RearGlassTakesOnlyRearFacingTriangles) {
  const Mesh mesh{{surface_of("Tail", {{0, 0, 0}, {1, 0, 0}, {0, 0, 1}, {0, 0.5f, 0}, {0, 0.5f, 1}, {1, 0.5f, 0}},
                              {0, 1, 2, 3, 4, 5})}};
  CutPlan plan;
  plan.parts.push_back({"Tail", RearGlassRegion{{{-1, 2, -1, 1, -1, 2}}}, {}, {}});
  const CutResult result = cut_mesh(mesh, plan);
  EXPECT_EQ(result.owner, (std::vector<std::int32_t>{0, k_body}));
}

// Regression: a zero radius or a slice with no plane quietly taking nothing or everything.
TEST(VehicleMesh, RefusesAPlanThatCannotCut) {
  CutPlan plan;
  plan.parts.push_back({"Wheel", WheelRegion{{0, 0, 0}, 0.0f, 1.0f, false}, {}, {}});
  EXPECT_THROW(cut_mesh(two_boxes(), plan), std::invalid_argument);
  plan.parts[0].region = SliceRegion{};
  EXPECT_THROW(cut_mesh(two_boxes(), plan), std::invalid_argument);
}

// Regression: a visible-only lasso selecting triangles hidden behind the ones in front.
TEST(VehicleMesh, AVisiblePolygonLeavesOutCoveredTriangles) {
  const Mesh mesh{{surface_of("A", {{-5, 0, -5}, {5, 0, -5}, {0, 0, 5}, {-1, 5, -2.5f}, {1, 5, -2.5f}, {0, 5, -0.5f}},
                              {0, 1, 2, 3, 4, 5})}};
  View view;
  view.matrix = {1, 0, 0, 0, 0, 0, 1, 0, 0, 0, 0, 0, 0, 0, 0, 1};
  view.toward_eye = Vec3{0, -1, 0};
  const std::vector<std::array<float, 2>> square{{-10, -10}, {10, -10}, {10, 10}, {-10, 10}};
  EXPECT_EQ(triangles_in_polygon(mesh, view, square, true), (Triangles{0, 1}));
  EXPECT_EQ(triangles_in_polygon(mesh, view, square, false), (Triangles{0}));
  const std::vector<std::array<float, 2>> aside{{20, 20}, {30, 20}, {25, 30}};
  EXPECT_TRUE(triangles_in_polygon(mesh, view, aside, true).empty());
}

// Regression: a stored selection lost after the model moves, a mirror that misses the other side, or a broken toggle.
TEST(VehicleMesh, StoredMiddlesRematchMirrorAndToggle) {
  const Mesh mesh{{surface_of("A", {{4, 0, 0}, {6, 0, 0}, {5, 1, 0}, {-6, 0, 0}, {-4, 0, 0}, {-5, 1, 0}}, {0, 1, 2, 3, 4, 5})}};
  const auto middles = middles_of(mesh, Triangles{0});
  const auto both = mirrored_middles(mesh, middles);
  ASSERT_EQ(both.size(), 2U);
  EXPECT_EQ(match_middles(mesh, both).triangles, (Triangles{0, 1}));

  Vec3 moved = middles[0];
  moved[1] += 0.5f;
  const Match match = match_middles(mesh, std::vector<Vec3>{moved});
  EXPECT_EQ(match.unmatched, 1U);
  EXPECT_EQ(match.triangles, (Triangles{0}));

  EXPECT_EQ(combine_selection(Triangles{1, 2}, Triangles{2}, SelectMode::toggle), (Triangles{1}));
  EXPECT_EQ(combine_selection(Triangles{1}, Triangles{2}, SelectMode::toggle), (Triangles{1, 2}));
}

// Regression: a wheel radius taken from the box diagonal, or width and radius read from the wrong axes.
TEST(VehicleFit, FitsAWheelAndItsSpinAxis) {
  auto points = ring({30, 8, -5}, {0, 1, 0}, {0, 0, 1}, 8.0f, 16);
  const auto other = ring({34, 8, -5}, {0, 1, 0}, {0, 0, 1}, 8.0f, 16);
  points.insert(points.end(), other.begin(), other.end());
  const WheelFit wheel = fit_wheel(points);
  expect_near(wheel.centre, {32, 8, -5});
  EXPECT_NEAR(wheel.radius, 8.0f, 1e-3f);
  EXPECT_NEAR(wheel.width, 4.0f, 1e-3f);

  const float lean = 1.0f / std::sqrt(1.04f);
  const auto disc = ring({1, 2, 3}, {0, 1, 0}, {-0.2f * lean, 0, lean}, 4.0f, 16);
  const SpinFit spin = fit_spin(disc, false);
  expect_near(spin.centre, {1, 2, 3});
  expect_near(spin.axis, {lean, 0, 0.2f * lean});
  expect_near(fit_spin(disc, true).axis, {-lean, 0, -0.2f * lean});
  EXPECT_THROW(fit_spin(std::vector<Vec3>{{0, 0, 0}, {1, 1, 1}, {2, 2, 2}}, false), std::invalid_argument);
}

// Regression: a hinge put on the rear edge, or a door hinge lying along its width instead of standing.
TEST(VehicleFit, PutsAHingeOnTheForwardEdge) {
  const HingeFit door = fit_hinge(std::vector<Vec3>{{40, -5, 0}, {40, 5, 0}, {40, -5, 20}, {40, 5, 20}}, false);
  expect_near(door.pivot, {40, 5, 10});
  expect_near(door.axis, {0, 0, 1});
  const HingeFit hood = fit_hinge(std::vector<Vec3>{{-20, 0, 5}, {20, 0, 5}, {-20, 10, 5}, {20, 10, 5}}, false);
  expect_near(hood.pivot, {0, 10, 5});
  expect_near(hood.axis, {1, 0, 0});
}

// Regression: a turret pivot pulled off centre by its hatch, or a gun whose muzzle points backward.
TEST(VehicleFit, FitsATurretRingAndAGun) {
  auto turret = ring({2, 3, 0}, {1, 0, 0}, {0, 1, 0}, 10.0f, 16);
  turret.push_back({20, 3, 20});
  turret.push_back({20, 4, 20});
  expect_near(fit_turret_ring(turret), {2, 3, 0});

  std::vector<Vec3> barrel;
  for (const float x : {-1.0f, 1.0f}) {
    for (const float y : {5.0f, 45.0f}) {
      for (const float z : {10.0f, 12.0f}) barrel.push_back({x, y, z});
    }
  }
  const GunFit gun = fit_gun(barrel);
  expect_near(gun.trunnion, {0, 5, 11});
  expect_near(gun.muzzle, {0, 45, 11});
  expect_near(gun.axis, {0, 1, 0});
}

// Regression: a steering hub dragged toward the column, or the two hands swapped.
TEST(VehicleFit, FitsASteeringWheelAndItsHandPlaces) {
  const Vec3 x{1, 0, 0};
  const Vec3 z{0, 0, 1};
  auto points = ring({3, -20, 40}, x, z, 11.0f, 32);
  for (const float y : {-21.0f, -19.0f}) {
    const auto side = ring({3, y, 40}, x, z, 10.0f, 32);
    points.insert(points.end(), side.begin(), side.end());
  }
  points.push_back({3, -14, 40});
  points.push_back({3, -12, 40});
  const SteeringFit fit = fit_steering_wheel(points);
  expect_near(fit.hub, {3, -20, 40}, 1e-2f);
  expect_near(fit.axis, {0, 1, 0}, 1e-2f);
  EXPECT_NEAR(fit.rim_radius, 10.0f, 1e-2f);
  EXPECT_NEAR(fit.tube_radius, 1.0f, 1e-2f);
  expect_near(fit.left_hand, {-5.660f, -20, 45}, 1e-2f);
  expect_near(fit.right_hand, {11.660f, -20, 45}, 1e-2f);
}

// Regression: a seat marker invented when the user gave no drop height.
TEST(VehicleFit, LaysOutSeatsWithoutInventingAMarker) {
  const std::vector<Vec3> clicks{{-10, 0, 50}, {10, 0, 50}};
  const SeatLayout without = lay_out_seats(clicks, std::nullopt);
  EXPECT_FALSE(without.marker.has_value());
  EXPECT_EQ(without.passengers.size(), 1U);
  const SeatLayout with = lay_out_seats(clicks, 30.0f);
  ASSERT_TRUE(with.marker.has_value());
  expect_near(*with.marker, {-10, 0, 20});
  EXPECT_THROW(lay_out_seats(clicks, 0.0f), std::invalid_argument);
  EXPECT_THROW(lay_out_seats(std::vector<Vec3>{}, 30.0f), std::invalid_argument);
}

// Regression: a collision hull that still covers a part cut away from the body, or is left in game units.
TEST(VehicleFit, HullsOnlyWhatNoPartTook) {
  Surface body;
  body.name = "Hull";
  add_box(body, {-35, 35, -70, 70, 0, 35});
  Surface wheel;
  wheel.name = "Wheel";
  add_box(wheel, {40, 44, -5, 5, -5, 5});
  CutPlan plan;
  plan.parts.push_back({"Wheel", BoxRegion{{{39, 45, -6, 6, -6, 6}}}, {}, {}});
  const CutResult result = cut_mesh(Mesh{{body, wheel}}, plan);

  const auto hulls = collision_hulls(result, {}, 0U);
  ASSERT_EQ(hulls.size(), 1U);
  EXPECT_EQ(hulls[0].name, "Hull");
  ASSERT_TRUE(hulls[0].shape.has_value()) << hulls[0].refusal;
  ASSERT_EQ(hulls[0].shape->vertices.size(), 8U);
  for (const auto& v : hulls[0].shape->vertices) {
    EXPECT_NEAR(std::abs(v[0]), 35.0f / fo4::nif::k_hknp_game_units_per_metre, 1e-4f);
  }
  EXPECT_TRUE(collision_hulls(result, std::vector<std::string>{"Wheel"}, 0U).empty());
  EXPECT_THROW(collision_hulls(result, std::vector<std::string>{"Nope"}, 0U), std::invalid_argument);
}

}  // namespace test_vehicle_mesh_suite

namespace test_vehicle_catalog_suite {

namespace {

using namespace fo4::vehicle;

Part wheel(const std::string& name, float x, float y, float z = 20.0f, float radius = 20.0f) {
  Part part;
  part.name = name;
  part.kind = PartKind::wheel;
  part.pivot = Point{x, y, z};
  part.radius = radius;
  part.width = 14.0f;
  return part;
}

Project car() {
  Project project;
  project.id = "TestCar";
  project.plugin = "TestCar.esl";
  project.parts = {wheel("WheelFL", -40, 70), wheel("WheelFR", 40, 70), wheel("WheelRL", -40, -70),
                   wheel("WheelRR", 40, -70)};
  return project;
}

const Json& row_named(const Json& rows, const std::string& node) {
  for (const auto& row : rows) {
    if (row.at("node") == node) return row;
  }
  throw std::out_of_range(node);
}

// Regression: wheels get wrong axle rows, or tuning numbers the user never set appear.
TEST(VehicleCatalog, FillsAxlesAndLeavesUnsetTuningOut) {
  std::vector<std::string> warnings;
  const Json entry = build_entry(car(), warnings);
  const Json& wheels = entry.at("wheels");
  const Json front = row_named(wheels, "WheelFL");
  const Json rear = row_named(wheels, "WheelRR");
  EXPECT_EQ(front.at("axle"), 0);
  EXPECT_EQ(front.at("steers"), true);
  EXPECT_FALSE(front.contains("handbrake"));
  EXPECT_EQ(rear.at("axle"), 1);
  EXPECT_EQ(rear.at("handbrake"), true);
  EXPECT_TRUE(entry.at("physics").at("wheel").contains("radius"));
  EXPECT_FALSE(entry.at("physics").contains("chassis"));
  EXPECT_FALSE(entry.contains("health"));
}

// Regression: saving drops hand-written keys or another vehicle in the same file.
TEST(VehicleCatalog, KeepsUserKeysAndOtherVehiclesOnSave) {
  Project project = car();
  project.entry = Json::parse(R"({"health":500,"made_up":{"a":1},"wheels":[{"node":"WheelFL","axle":0,"radius":0.5}]})");
  std::vector<std::string> warnings;
  const Json entry = build_entry(project, warnings);
  EXPECT_EQ(entry.at("health"), 500);
  EXPECT_EQ(entry.at("made_up").at("a"), 1);
  EXPECT_EQ(row_named(entry.at("wheels"), "WheelFL").at("radius"), 0.5);
  EXPECT_EQ(entry.at("wheels").size(), 4u);

  const auto saved = write_catalog(R"({"paints":[1],"vehicles":{"Other.esp|000800":{"editor_id":"Other"}}})",
                                   vehicle_key(project.plugin, 0x800), entry);
  const Json document = Json::parse(saved);
  EXPECT_EQ(document.at("paints").size(), 1u);
  EXPECT_EQ(document.at("vehicles").size(), 2u);
  EXPECT_TRUE(document.at("vehicles").contains("TestCar.esl|000800"));
  EXPECT_THROW(write_catalog("not json", "a|000800", entry), std::invalid_argument);
}

// Regression: a two-wheeler exports wheel rows the game cannot drive.
TEST(VehicleCatalog, CentreWheelsBecomeTwoRowsAndOneAxleIsRefused) {
  Project project = car();
  project.type = VehicleType::motorcycle;
  project.parts = {wheel("WheelF", 0, 50), wheel("WheelR", 0, -50)};
  std::vector<std::string> warnings;
  const Json rows = build_entry(project, warnings).at("wheels");
  ASSERT_EQ(rows.size(), 4u);
  EXPECT_EQ(rows[0].at("node"), "WheelF");
  EXPECT_EQ(rows[1].at("node"), "WheelF");
  EXPECT_FLOAT_EQ(rows[0].at("track_offset").get<float>(), -rows[1].at("track_offset").get<float>());

  project.parts = {wheel("A", -40, 0), wheel("B", 40, 0)};
  EXPECT_THROW(build_entry(project, warnings), std::invalid_argument);
}

// Regression: adding a part to an opened vehicle erases the parts it already had.
TEST(VehicleCatalog, OpenedVehicleGainsPartsWithoutLosingItsOwn) {
  const std::string catalog =
      R"({"vehicles":{"Boat.esp|000801":{"editor_id":"Boat","boat":{"draft":30},)"
      R"("wheels":[{"node":"W1","axle":0},{"node":"W2","axle":1}]}}})";
  Project project = open_vehicle(catalog, "Boat.esp|000801", "");
  EXPECT_EQ(project.form_id, 0x801u);
  Part screw;
  screw.kind = PartKind::boat_screw;
  screw.pivot = Point{0, -90, 5};
  screw.axis = Point{0, 1, 0};
  project.parts = {screw};
  std::vector<std::string> warnings;
  const Json entry = build_entry(project, warnings);
  EXPECT_EQ(entry.at("wheels").size(), 2u);
  EXPECT_EQ(entry.at("boat").at("draft"), 30);
  EXPECT_EQ(entry.at("boat").at("propeller_spin").at("nodes").at(0), "B21Veh_Propeller");
  EXPECT_FALSE(entry.at("boat").at("propeller_spin").contains("rpm"));
  EXPECT_EQ(entry.at("boat").at("propeller").at(1), -90.0);
}

// Regression: saving mount points loses other vehicles or fields the maker does not edit.
TEST(VehicleCatalog, MountsReplaceOneVehicleAndKeepUnknownKeys) {
  const std::string existing = R"({"points":{"A.esp|000800":{"RoofGun":{"at":[1,2,3],"pitch_deg":5}}}})";
  auto points = read_mounts(existing, "A.esp|000800");
  ASSERT_EQ(points.size(), 1u);
  const auto saved = write_mounts(existing, "B.esp|000800", points);
  ASSERT_TRUE(saved.has_value());
  const Json document = Json::parse(*saved);
  EXPECT_EQ(document.at("points").size(), 2u);
  const Json& point = document.at("points").at("B.esp|000800").at("RoofGun");
  EXPECT_EQ(point.at("pitch_deg"), 5);
  EXPECT_FALSE(point.contains("scale"));
  EXPECT_FALSE(point.contains("yaw_deg"));
  EXPECT_FALSE(point.contains("node"));
  EXPECT_FALSE(write_mounts("", "A.esp|000800", {}).has_value());
  EXPECT_THROW(write_mounts("{broken", "A.esp|000800", points), std::invalid_argument);
}

// Regression: a tank exports without physics wheels or with a track that does not close.
TEST(VehicleCatalog, TankGetsPhysicsWheelsAndAClosedTrack) {
  Project project;
  project.id = "Tank";
  project.type = VehicleType::tank;
  for (const float x : {-60.0f, 60.0f}) {
    const std::string side = x < 0 ? "L" : "R";
    project.parts.push_back(wheel("Road" + side + "1", x, 80, 20));
    project.parts.push_back(wheel("Road" + side + "2", x, -80, 20));
    project.parts.push_back(wheel("Drive" + side, x, -130, 40, 15));
  }
  Part link;
  link.name = "TrackL";
  link.kind = PartKind::track_link;
  link.pivot = Point{-60, 0, -2};
  link.box_min = Point{-70, -5, -4};
  link.box_max = Point{-50, 5, 0};
  project.parts.push_back(link);

  std::vector<std::string> warnings;
  const auto tank = tank_layout(project, warnings);
  ASSERT_EQ(tank.physics_wheels.size(), 4u);
  ASSERT_EQ(tank.chains.size(), 1u);
  const auto& chain = tank.chains.front();
  ASSERT_EQ(chain.pulleys.size(), 3u);
  EXPECT_GT(chain.pulleys.front().y, chain.pulleys.back().y);
  EXPECT_FLOAT_EQ(chain.pulleys.front().radius, 22.0f);
  EXPECT_EQ(chain.links.size(), static_cast<std::size_t>(chain.count));
  EXPECT_GT(chain.count, 30);
  EXPECT_LT(chain.count, 70);
  const auto lowest = std::min_element(chain.links.begin(), chain.links.end(), [](const LinkPose& a, const LinkPose& b) {
    return a.position[2] < b.position[2];
  });
  EXPECT_NEAR(lowest->position[2], -2.0f, 0.01f);

  const Json entry = build_entry(project, warnings);
  EXPECT_EQ(entry.at("skid_steer"), true);
  EXPECT_EQ(entry.at("wheels").size(), 4u);
  EXPECT_FALSE(row_named(entry.at("wheels"), "TrackRoadL1").contains("steers"));
  EXPECT_EQ(row_named(entry.at("tracks"), "RoadL1").at("wheels").at(0), "TrackRoadL1");
  EXPECT_FALSE(row_named(entry.at("tracks"), "DriveL").contains("wheels"));
  EXPECT_EQ(entry.at("chains").at(0).at("node"), "TrackL");
}

// Regression: a saved project reopens with parts or settings missing.
TEST(VehicleProject, RoundTripsThroughItsFile) {
  Project project = car();
  project.seat_drop = 21.5f;
  project.collision_shapes = {3, 7};
  project.entry = Json::parse(R"({"zeta":1,"alpha":2})");
  project.parts[0].selection = Json::parse(R"({"paint":[[1,2,3]]})");
  const auto text = write_project(project);
  const Project read = read_project(text);
  EXPECT_EQ(write_project(read), text);
  EXPECT_EQ(read.entry.begin().key(), "zeta");
  EXPECT_THROW(read_project(R"({"parts":[{"kind":"spoiler"}]})"), std::invalid_argument);
}

}

}  // namespace test_vehicle_catalog_suite

namespace test_vehicle_export_suite {

namespace {

using namespace fo4::vehicle;
using fo4::nif::NifFile;
using fo4::nif::read_nif;

struct Block {
  Point centre;
  Point size;
  std::int32_t target;
};

struct Scene {
  std::vector<std::byte> bytes;
  std::vector<ShapeAssignment> assignments;
};

Scene scene_of(const std::vector<Block>& blocks) {
  constexpr std::array<std::array<int, 3>, 12> faces{{{0, 2, 1}, {1, 2, 3}, {4, 5, 6}, {5, 7, 6},
                                                      {0, 1, 4}, {1, 5, 4}, {2, 6, 3}, {3, 6, 7},
                                                      {0, 4, 2}, {2, 4, 6}, {1, 3, 5}, {3, 7, 5}}};
  std::ostringstream obj;
  obj << "o model\n";
  for (const auto& block : blocks) {
    for (int corner = 0; corner < 8; ++corner) {
      obj << "v";
      for (int axis = 0; axis < 3; ++axis) {
        obj << ' ' << block.centre[axis] + (((corner >> axis) & 1) != 0 ? 0.5f : -0.5f) * block.size[axis];
      }
      obj << '\n';
    }
  }
  Scene scene;
  std::vector<std::int32_t> targets;
  for (std::size_t b = 0; b < blocks.size(); ++b) {
    for (const auto& face : faces) {
      obj << 'f';
      for (const int corner : face) obj << ' ' << b * 8 + static_cast<std::size_t>(corner) + 1;
      obj << '\n';
      targets.push_back(blocks[b].target);
    }
  }
  fo4::nif::ImportOptions options;
  options.material = "materials\\test.bgsm";
  scene.bytes = fo4::nif::import_obj(obj.str(), options);
  const NifFile file = read_nif(scene.bytes);
  for (const auto& shape : fo4::nif::read_shapes(file)) scene.assignments.push_back({shape.block, targets});
  return scene;
}

Part part(const std::string& name, PartKind kind) {
  Part out;
  out.name = name;
  out.kind = kind;
  return out;
}

const fo4::nif::Node* node_named(const NifFile& file, const std::string& name) {
  for (const auto& node : file.nodes()) {
    if (node.name == name) return &node;
  }
  return nullptr;
}

std::size_t triangle_count(const NifFile& file) {
  std::size_t total = 0;
  for (const auto& shape : fo4::nif::read_shapes(file)) total += shape.tris.size() / 3;
  return total;
}

std::map<std::string, std::string> fbx_models(const std::vector<std::byte>& bytes) {
  std::map<std::string, std::string> out;
  const auto document = fo4::nif::fbx_detail::parse_document(bytes);
  const auto* objects = document.root.child("Objects");
  if (objects == nullptr) return out;
  for (const auto& object : objects->children) {
    if (object.id != "Model") continue;
    const auto& name = std::get<std::string>(object.props.at(1));
    out[name.substr(0, name.find('\0'))] = std::get<std::string>(object.props.at(2));
  }
  return out;
}

Project car_project() {
  Project project;
  project.id = "Car";
  project.parts = {part("WheelFL", PartKind::wheel), part("WheelFR", PartKind::wheel),
                   part("WheelRL", PartKind::wheel), part("WheelRR", PartKind::wheel)};
  return project;
}

Scene car_scene() {
  return scene_of({{{0, 0, 50}, {60, 160, 30}, -1},
                   {{-40, 70, 20}, {14, 40, 40}, 0},
                   {{40, 70, 20}, {14, 40, 40}, 1},
                   {{-40, -70, 20}, {14, 40, 40}, 2},
                   {{40, -70, 20}, {14, 40, 40}, 3},
                   {{0, 200, 50}, {10, 10, 10}, -2}});
}

// Regression: a part shape shifts in the model when it moves under its pivot node.
TEST(VehicleExport, MovesPartsUnderPivotNodesAndKeepsThemInPlace) {
  const Scene scene = car_scene();
  const auto model = export_vehicle_nif(read_nif(scene.bytes), car_project(), scene.assignments);
  const NifFile file = read_nif(model.bytes);

  EXPECT_EQ(triangle_count(file), 60u);
  const auto* wheel = node_named(file, "WheelFL");
  ASSERT_NE(wheel, nullptr);
  EXPECT_NEAR(wheel->local.t[0], -40.0f, 0.1f);
  EXPECT_NEAR(wheel->local.t[1], 70.0f, 0.1f);
  EXPECT_NEAR(wheel->local.t[2], 20.0f, 0.1f);
  ASSERT_EQ(wheel->children.size(), 1u);
  const auto shape = fo4::nif::read_shape(file, wheel->children.front());
  const auto world = fo4::nif::shape_to_global(file, shape.block);
  for (std::size_t v = 0; v < shape.verts.size(); v += 3) {
    EXPECT_NEAR(std::abs(shape.verts[v] + world.t[0] + 40.0f), 7.0f, 0.1f);
    EXPECT_NEAR(std::abs(shape.verts[v + 1] + world.t[1] - 70.0f), 20.0f, 0.1f);
  }
  EXPECT_NEAR(*model.project.parts[0].radius, 20.0f, 0.1f);
  EXPECT_NEAR(*model.project.parts[0].width, 14.0f, 0.1f);

  bool flags = false;
  for (std::uint32_t block = 0; block < file.blocks().size(); ++block) {
    if (file.blocks()[block].type != "BSXFlags") continue;
    EXPECT_EQ(fo4::nif::read_bsx_flags(file, block), 706u);
    flags = true;
  }
  EXPECT_TRUE(flags);
  EXPECT_FALSE(fo4::nif::read_collision_blobs(file).empty());

  std::vector<std::string> warnings;
  EXPECT_EQ(build_entry(model.project, warnings).at("wheels").size(), 4u);
}

// Regression: splitting a shape under a nested node reads the wrong node and fails or crashes.
TEST(VehicleExport, SplitsAShapeThatHangsUnderALaterNode) {
  const Scene scene = car_scene();
  const auto model = export_vehicle_nif(read_nif(scene.bytes), car_project(), scene.assignments);
  const NifFile file = read_nif(model.bytes);
  const auto* wheel = node_named(file, "WheelRR");
  ASSERT_NE(wheel, nullptr);
  fo4::nif::SeparateRequest request;
  request.block = wheel->children.front();
  request.groups = {{0, 1, 2, 3, 4, 5}, {6, 7, 8, 9, 10, 11}};
  fo4::nif::SeparateReport report;
  const NifFile split = read_nif(fo4::nif::separate_shape(file, request, &report));
  EXPECT_EQ(node_named(split, "WheelRR")->children.size(), 2u);
}

// Regression: the body or a wheel stays outside the lean node and does not lean.
TEST(VehicleExport, LeanNodeCarriesEverythingButTheCollision) {
  const Scene scene = scene_of({{{0, 0, 50}, {20, 100, 30}, -1},
                                {{0, 60, 20}, {8, 40, 40}, 0},
                                {{0, -60, 20}, {8, 40, 40}, 1}});
  Project project;
  project.id = "Bike";
  project.type = VehicleType::motorcycle;
  project.parts = {part("WheelF", PartKind::wheel), part("WheelR", PartKind::wheel), part("", PartKind::lean)};
  const auto model = export_vehicle_nif(read_nif(scene.bytes), project, scene.assignments);
  const NifFile file = read_nif(model.bytes);
  const auto* root = node_named(file, "Scene Root");
  ASSERT_NE(root, nullptr);
  ASSERT_EQ(root->children.size(), 1u);
  const auto* lean = node_named(file, "Lean");
  ASSERT_NE(lean, nullptr);
  EXPECT_EQ(lean->children.size(), 3u);
}

// Regression: an aircraft without modelled wheels exports without the wheels the game needs.
TEST(VehicleExport, HelicopterWithoutWheelsGetsFourSkidNodes) {
  const Scene scene = scene_of({{{0, 0, 50}, {60, 160, 40}, -1}});
  Project project;
  project.id = "Heli";
  project.type = VehicleType::helicopter;
  const auto model = export_vehicle_nif(read_nif(scene.bytes), project, scene.assignments);
  const NifFile file = read_nif(model.bytes);
  const auto* front = node_named(file, "SkidWheelFL");
  ASSERT_NE(front, nullptr);
  EXPECT_NEAR(front->local.t[1], 80.0f, 0.1f);
  EXPECT_NE(node_named(file, "SkidWheelRR"), nullptr);
  std::vector<std::string> warnings;
  EXPECT_EQ(build_entry(model.project, warnings).at("wheels").size(), 4u);
}

// Regression: track links after the first have no shape or no node.
TEST(VehicleExport, CopiesATrackLinkRoundTheLoop) {
  const Scene scene = scene_of({{{0, 0, 60}, {80, 200, 20}, -1},
                                {{-60, 80, 20}, {10, 40, 40}, 0},
                                {{-60, -80, 20}, {10, 40, 40}, 1},
                                {{-60, -130, 40}, {10, 30, 30}, 2},
                                {{-60, 0, -2}, {20, 10, 4}, 3}});
  Project project;
  project.id = "Tank";
  project.type = VehicleType::tank;
  project.parts = {part("Road1", PartKind::wheel), part("Road2", PartKind::wheel), part("Drive", PartKind::wheel),
                   part("TrackL", PartKind::track_link)};
  const auto model = export_vehicle_nif(read_nif(scene.bytes), project, scene.assignments);
  const NifFile file = read_nif(model.bytes);
  std::vector<std::string> warnings;
  const Json entry = build_entry(model.project, warnings);
  const int count = entry.at("chains").at(0).at("count").get<int>();
  ASSERT_GT(count, 1);
  for (int k = 0; k < count; ++k) {
    const std::string name = std::string("TrackL") + (k < 10 ? "0" : "") + std::to_string(k);
    const auto* link = node_named(file, name);
    ASSERT_NE(link, nullptr) << name;
    EXPECT_EQ(link->children.size(), 1u) << name;
  }
  EXPECT_EQ(triangle_count(file), 48u + 12u * static_cast<std::size_t>(count));
  EXPECT_NE(node_named(file, "TrackRoad1"), nullptr);
}

// Regression: a stale selection or an empty part is exported without an error.
TEST(VehicleExport, RefusesAWrongTriangleCountAndAnEmptyPart) {
  Scene scene = car_scene();
  Project project = car_project();
  project.parts.push_back(part("Flap", PartKind::flap));
  EXPECT_THROW(export_vehicle_nif(read_nif(scene.bytes), project, scene.assignments), std::invalid_argument);
  scene.assignments.front().triangles.pop_back();
  EXPECT_THROW(export_vehicle_nif(read_nif(scene.bytes), car_project(), scene.assignments), std::invalid_argument);
}

// Regression: split triangles are lost, or their new vertices are written wrong, when a sliced shape goes back into the NIF.
TEST(VehicleExport, WritesASlicedShapeAndADeletedPieceBackIntoTheNif) {
  const Scene scene = scene_of({{{0, 0, 35}, {70, 140, 70}, -1}, {{0, 300, 35}, {10, 10, 10}, -1}});
  Project project;
  project.id = "Car";
  project.parts = {part("Nose", PartKind::general)};
  project.parts.front().region = Json{{"kind", "slice"}, {"planes", {{0, -1, 0, -30}}}};
  project.deleted = {{-6, 6, 294, 306, 29, 41}};

  const auto model = export_marked_nif(read_nif(scene.bytes), read_project(write_project(project)));
  const NifFile file = read_nif(model.bytes);
  const auto* nose = node_named(file, "Nose");
  ASSERT_NE(nose, nullptr);

  float area = 0.0f;
  std::size_t in_front = 0;
  for (const auto& shape : fo4::nif::read_shapes(file)) {
    const auto world = fo4::nif::shape_to_global(file, shape.block);
    const bool front = file.nodes()[static_cast<std::size_t>(shape.parent_node)].name == "Nose";
    for (std::size_t t = 0; t + 2 < shape.tris.size(); t += 3) {
      std::array<Point, 3> corner{};
      for (std::size_t c = 0; c < 3; ++c) {
        for (std::size_t axis = 0; axis < 3; ++axis) {
          corner[c][axis] = shape.verts[shape.tris[t + c] * 3u + axis] + world.t[axis];
        }
        if (front) EXPECT_GE(corner[c][1], 29.9f);
        else EXPECT_LE(corner[c][1], 30.1f);
      }
      const Point a{corner[1][0] - corner[0][0], corner[1][1] - corner[0][1], corner[1][2] - corner[0][2]};
      const Point b{corner[2][0] - corner[0][0], corner[2][1] - corner[0][1], corner[2][2] - corner[0][2]};
      area += 0.5f * std::hypot(a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]);
      if (front) ++in_front;
    }
  }
  EXPECT_GT(in_front, 0u);
  EXPECT_NEAR(area, 2.0f * (70 * 140 + 70 * 70 + 140 * 70), 20.0f);
}

// Regression: the FBX for modelling loses the bones of the parts or of the mod points.
TEST(VehicleExport, FbxHasABonePerPartAndPerModPoint) {
  const Scene scene = car_scene();
  Project project = car_project();
  ModPoint point;
  point.name = "RoofGun";
  point.at = {0.0f, 0.0f, 90.0f};
  project.mod_points.push_back(point);
  point.name = "Lost";
  point.node = "NoSuchNode";
  project.mod_points.push_back(point);
  const auto result = export_vehicle_fbx(read_nif(scene.bytes), project, scene.assignments);
  const auto models = fbx_models(result.bytes);
  ASSERT_TRUE(models.contains("WheelFL"));
  EXPECT_EQ(models.at("WheelFL"), "LimbNode");
  ASSERT_TRUE(models.contains("RoofGun"));
  EXPECT_EQ(models.at("RoofGun"), "LimbNode");
  EXPECT_FALSE(models.contains("Lost"));
  EXPECT_FALSE(result.warnings.empty());
}

std::vector<std::byte> text_bytes(const std::string& text) {
  std::vector<std::byte> out(text.size() + 1, std::byte{0});
  std::memcpy(out.data(), text.data(), text.size());
  return out;
}

// Regression: the furniture keeps the chair's model or seat, or saving twice adds a second record.
TEST(VehicleExport, WritesOneFurnitureRecordWithTheSeatMarker) {
  auto chairs = fo4::make_empty_plugin("Chairs.esm");
  const auto chair = fo4::create_raw_record(chairs, fo4::sig("FURN"), 131);
  ASSERT_EQ(chair.status, fo4::RawRecordStatus::created);
  const auto set = [&](const char* signature, const std::vector<std::byte>& data) {
    fo4::set_record_subrecord_bytes(chairs, chair.key, fo4::sig(signature), 0, data);
  };
  set("EDID", text_bytes("Chair"));
  set("OBND", std::vector<std::byte>(12));
  set("FULL", text_bytes("Chair"));
  set("MODL", text_bytes("chair.nif"));
  set("FNPR", std::vector<std::byte>(4));
  set("SNAM", std::vector<std::byte>(24));

  Project project = car_project();
  project.driver_seat = Point{-10.0f, 5.0f, 60.0f};
  auto plugin = fo4::make_empty_plugin("Car.esl");
  const Scene scene = car_scene();
  EXPECT_THROW(write_vehicle_furniture(plugin, chairs, "Chair", project, scene.bytes), std::invalid_argument);
  project.seat_drop = 20.0f;
  const auto first = write_vehicle_furniture(plugin, chairs, "Chair", project, scene.bytes);
  const auto second = write_vehicle_furniture(plugin, chairs, "Chair", project, scene.bytes);
  EXPECT_EQ(first, second);
  const auto* record = fo4::find_record(plugin, first);
  ASSERT_NE(record, nullptr);
  bool seated = false;
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature == fo4::sig("MODL")) {
      EXPECT_EQ(subrecord.data, text_bytes("VehicleMaker\\Car.nif"));
    }
    if (subrecord.signature != fo4::sig("SNAM")) continue;
    float z = 0.0f;
    std::memcpy(&z, subrecord.data.data() + 8, sizeof(z));
    EXPECT_FLOAT_EQ(z, 40.0f);
    seated = true;
  }
  EXPECT_TRUE(seated);

  project.id = "Chair";
  EXPECT_THROW(write_vehicle_furniture(chairs, chairs, "Chair", project, scene.bytes), std::invalid_argument);
}

}

}  // namespace test_vehicle_export_suite
