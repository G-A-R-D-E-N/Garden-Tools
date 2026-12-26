#include <fo4/avm2/display.hpp>
#include <fo4/avm2/events.hpp>
#include <fo4/avm2/hit_test.hpp>
#include <fo4/avm2/runtime.hpp>
#include <fo4/avm2/value.hpp>
#include <fo4/avm2/swf_runtime.hpp>

#include "avm2_test_support.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <vector>

namespace {

using namespace fo4::test::avm2_display;

TEST(Avm2DisplayApi, GraphicsRecordsDrawCommandsWithoutFailing) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t shape = script.multiname("Shape", "flash.display");
  const std::uint32_t graphics = script.multiname("graphics");
  const std::uint32_t begin_fill = script.multiname("beginFill");
  const std::uint32_t line_style = script.multiname("lineStyle");
  const std::uint32_t line_to = script.multiname("lineTo");
  const std::uint32_t move_to = script.multiname("moveTo");
  const std::uint32_t end_fill = script.multiname("endFill");
  code.getlex(shape);
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.getproperty(graphics);
  code.setlocal(2);
  code.getlocal(2);
  code.pushbyte(0);
  code.pushbyte(1);
  code.callproperty(begin_fill, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(1);
  code.pushbyte(0);
  code.pushbyte(1);
  code.callproperty(line_style, 3);
  code.pop();
  code.getlocal(2);
  code.pushbyte(0);
  code.pushbyte(0);
  code.callproperty(move_to, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(10);
  code.pushbyte(10);
  code.callproperty(line_to, 2);
  code.pop();
  code.getlocal(2);
  code.callproperty(end_fill, 0);
  code.pop();
  code.getlocal(1);
  code.pushnull();
  code.callproperty(script.multiname("getBounds"), 1);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 3);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  EXPECT_TRUE(property(result.value, "width").is_number_like());
}

TEST(Avm2DisplayApi, GraphicsDrawRectProducesFillGeometry) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t shape = script.multiname("Shape", "flash.display");
  const std::uint32_t graphics = script.multiname("graphics");
  const std::uint32_t begin_fill = script.multiname("beginFill");
  const std::uint32_t draw_rect = script.multiname("drawRect");
  const std::uint32_t end_fill = script.multiname("endFill");
  code.getlex(shape);
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.getproperty(graphics);
  code.setlocal(2);
  code.getlocal(2);
  code.pushbyte(255);
  code.pushbyte(1);
  code.callproperty(begin_fill, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(0);
  code.pushbyte(0);
  code.pushbyte(10);
  code.pushbyte(10);
  code.callproperty(draw_rect, 4);
  code.pop();
  code.getlocal(2);
  code.callproperty(end_fill, 0);
  code.pop();
  code.getlocal(1);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 3);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  const auto& shape_object =
      static_cast<const fo4::avm2::DisplayObject&>(*result.value.as_object());
  const fo4::avm2::ShapeGeometry drawn = *fo4::avm2::drawn_geometry_of(shape_object);
  EXPECT_TRUE(fo4::avm2::shape_contains(drawn, 5.0, 5.0));
  EXPECT_FALSE(fo4::avm2::shape_contains(drawn, 50.0, 50.0));
  EXPECT_TRUE(fo4::avm2::hit_test_point(shape_object, 5.0, 5.0, true));
  EXPECT_FALSE(fo4::avm2::hit_test_point(shape_object, 50.0, 50.0, true));
  const fo4::avm2::FrameSnapshot snapshot = fo4::avm2::build_frame_snapshot(shape_object);
  ASSERT_EQ(snapshot.entries.size(), 1u);
  EXPECT_TRUE(fo4::avm2::shape_contains(*snapshot.entries[0].geometry, 5.0, 5.0));
  EXPECT_FALSE(fo4::avm2::shape_contains(*snapshot.entries[0].geometry, 50.0, 50.0));
}

fo4::avm2::ShapeGeometry filled_shape_geometry(const char* command, const std::vector<std::int32_t>& args) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.getlex(script.multiname("Shape", "flash.display"));
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.getproperty(script.multiname("graphics"));
  code.setlocal(2);
  call_on(script, code, 2, "beginFill", {255, 1});
  call_on(script, code, 2, command, args);
  call_on(script, code, 2, "endFill", {});
  code.getlocal(1);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 3);
  EXPECT_TRUE(result.ok()) << result.message;
  if (!result.value.is_object()) return {};
  const auto& shape_object = static_cast<const fo4::avm2::DisplayObject&>(*result.value.as_object());
  return *fo4::avm2::drawn_geometry_of(shape_object);
}

TEST(Avm2DisplayApi, DrawCircleIsEightQuadraticArcsThatStayOnTheCircle) {
  const fo4::avm2::ShapeGeometry circle = filled_shape_geometry("drawCircle", {50, 50, 50});
  ASSERT_EQ(circle.edges.size(), 8u);
  for (const fo4::avm2::ShapeEdge& edge : circle.edges) {
    ASSERT_EQ(edge.points.size(), 9u);
    for (const fo4::avm2::ShapePoint& point : edge.points) {
      EXPECT_NEAR(std::hypot(point.x - 50.0, point.y - 50.0), 50.0, 0.25);
    }
  }
  EXPECT_NEAR(circle.edges[0].points[4].x, 96.34, 0.05);
  EXPECT_NEAR(circle.edges[0].points[4].y, 69.19, 0.05);
  EXPECT_TRUE(fo4::avm2::shape_contains(circle, 94.35, 68.37));
}

TEST(Avm2DisplayApi, DrawRoundRectRoundsEachCornerWithAQuadraticCurve) {
  const fo4::avm2::ShapeGeometry rect = filled_shape_geometry("drawRoundRect", {0, 0, 100, 100, 40, 40});
  ASSERT_EQ(rect.edges.size(), 8u);
  std::size_t curved = 0;
  for (const fo4::avm2::ShapeEdge& edge : rect.edges) {
    if (edge.points.size() == 9u) ++curved;
  }
  EXPECT_EQ(curved, 4u);
  ASSERT_EQ(rect.edges[1].points.size(), 9u);
  EXPECT_NEAR(rect.edges[1].points[4].x, 95.0, 1e-9);
  EXPECT_NEAR(rect.edges[1].points[4].y, 5.0, 1e-9);
  EXPECT_TRUE(fo4::avm2::shape_contains(rect, 95.0, 6.5));
}

TEST(Avm2DisplayApi, ExtremeDrawingCoordinatesClampDeterministically) {
  // NaN must draw at zero on every platform, so it matches a literal zero start.
  EXPECT_EQ(draw_open_path(std::numeric_limits<double>::quiet_NaN()), draw_open_path(0.0));
  // Huge and infinite starts must clamp to the same records, keeping every point finite.
  const fo4::avm2::ShapeGeometry infinite =
      draw_open_path(std::numeric_limits<double>::infinity());
  EXPECT_EQ(infinite, draw_open_path(1e30));
  for (const fo4::avm2::ShapeEdge& edge : infinite.edges) {
    for (const fo4::avm2::ShapePoint& point : edge.points) {
      EXPECT_TRUE(std::isfinite(point.x));
      EXPECT_TRUE(std::isfinite(point.y));
    }
  }
}

TEST(Avm2DisplayApi, SubPixelDrawingCoordinatesSurviveInTwips) {
  const fo4::avm2::ShapeGeometry geometry = draw_open_path(0.05);
  ASSERT_FALSE(geometry.edges.empty());
  ASSERT_FALSE(geometry.edges[0].points.empty());
  // One twip must read above zero pixels, so a pixel-rounding reader fails this upper bound.
  EXPECT_GT(geometry.edges[0].points[0].x, 0.0);
  EXPECT_LT(geometry.edges[0].points[0].x, 0.1);
}

TEST(Avm2DisplayApi, StrokeEdgesDoNotShiftLaterFillEdges) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t shape = script.multiname("Shape", "flash.display");
  const std::uint32_t graphics = script.multiname("graphics");
  const std::uint32_t line_style = script.multiname("lineStyle");
  const std::uint32_t move_to = script.multiname("moveTo");
  const std::uint32_t line_to = script.multiname("lineTo");
  const std::uint32_t begin_fill = script.multiname("beginFill");
  const std::uint32_t end_fill = script.multiname("endFill");
  code.getlex(shape);
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.getproperty(graphics);
  code.setlocal(2);
  code.getlocal(2);
  code.pushbyte(1);
  code.callproperty(line_style, 1);
  code.pop();
  code.getlocal(2);
  code.pushbyte(0);
  code.pushbyte(0);
  code.callproperty(move_to, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(10);
  code.pushbyte(0);
  code.callproperty(line_to, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(255);
  code.pushbyte(1);
  code.callproperty(begin_fill, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(10);
  code.pushbyte(10);
  code.callproperty(line_to, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(0);
  code.pushbyte(10);
  code.callproperty(line_to, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(0);
  code.pushbyte(0);
  code.callproperty(line_to, 2);
  code.pop();
  code.getlocal(2);
  code.callproperty(end_fill, 0);
  code.pop();
  code.getlocal(1);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 3);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  const auto& shape_object =
      static_cast<const fo4::avm2::DisplayObject&>(*result.value.as_object());
  const fo4::avm2::ShapeGeometry drawn = *fo4::avm2::drawn_geometry_of(shape_object);
  // A stroke-only lineTo moves the pen, so the fill edges after it must still start where it ended.
  EXPECT_TRUE(fo4::avm2::shape_contains(drawn, 5.0, 5.0));
  EXPECT_FALSE(fo4::avm2::shape_contains(drawn, 50.0, 50.0));
}

TEST(Avm2DisplayApi, OpenFilledPathClosesWithALineAtEndFill) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t shape = script.multiname("Shape", "flash.display");
  const std::uint32_t graphics = script.multiname("graphics");
  const std::uint32_t begin_fill = script.multiname("beginFill");
  const std::uint32_t move_to = script.multiname("moveTo");
  const std::uint32_t line_to = script.multiname("lineTo");
  const std::uint32_t end_fill = script.multiname("endFill");
  code.getlex(shape);
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.getproperty(graphics);
  code.setlocal(2);
  code.getlocal(2);
  code.pushbyte(255);
  code.pushbyte(1);
  code.callproperty(begin_fill, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(0);
  code.pushbyte(0);
  code.callproperty(move_to, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(10);
  code.pushbyte(0);
  code.callproperty(line_to, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(10);
  code.pushbyte(10);
  code.callproperty(line_to, 2);
  code.pop();
  code.getlocal(2);
  code.callproperty(end_fill, 0);
  code.pop();
  code.getlocal(1);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 3);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  const auto& shape_object =
      static_cast<const fo4::avm2::DisplayObject&>(*result.value.as_object());
  const fo4::avm2::ShapeGeometry drawn = *fo4::avm2::drawn_geometry_of(shape_object);
  // An open fill must close at endFill, so the missing third side must not leak hits.
  EXPECT_TRUE(fo4::avm2::shape_contains(drawn, 8.0, 2.0));
  EXPECT_FALSE(fo4::avm2::shape_contains(drawn, 2.0, 9.0));
}

TEST(Avm2DisplayApi, OverlappingSeparateFillsUnionInsteadOfCancelling) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t shape = script.multiname("Shape", "flash.display");
  const std::uint32_t graphics = script.multiname("graphics");
  const std::uint32_t begin_fill = script.multiname("beginFill");
  const std::uint32_t draw_rect = script.multiname("drawRect");
  const std::uint32_t end_fill = script.multiname("endFill");
  code.getlex(shape);
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.getproperty(graphics);
  code.setlocal(2);
  for (int rect = 0; rect < 2; ++rect) {
    code.getlocal(2);
    code.pushbyte(255);
    code.pushbyte(1);
    code.callproperty(begin_fill, 2);
    code.pop();
    code.getlocal(2);
    code.pushbyte(rect == 0 ? 0 : 50);
    code.pushbyte(rect == 0 ? 0 : 50);
    code.pushbyte(100);
    code.pushbyte(100);
    code.callproperty(draw_rect, 4);
    code.pop();
    code.getlocal(2);
    code.callproperty(end_fill, 0);
    code.pop();
  }
  code.getlocal(1);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 3);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  const auto& shape_object =
      static_cast<const fo4::avm2::DisplayObject&>(*result.value.as_object());
  const fo4::avm2::ShapeGeometry drawn = *fo4::avm2::drawn_geometry_of(shape_object);
  // Two separate fills overlap at (75,75); the player unions them, so the overlap must hit.
  EXPECT_TRUE(fo4::avm2::shape_contains(drawn, 25.0, 25.0));
  EXPECT_TRUE(fo4::avm2::shape_contains(drawn, 75.0, 75.0));
  EXPECT_TRUE(fo4::avm2::shape_contains(drawn, 125.0, 125.0));
  EXPECT_FALSE(fo4::avm2::shape_contains(drawn, 175.0, 175.0));
}

TEST(Avm2DisplayApi, OpenFillIsClosedAtTheEndOfTheCommandList) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t shape = script.multiname("Shape", "flash.display");
  const std::uint32_t graphics = script.multiname("graphics");
  const std::uint32_t begin_fill = script.multiname("beginFill");
  const std::uint32_t move_to = script.multiname("moveTo");
  const std::uint32_t line_to = script.multiname("lineTo");
  code.getlex(shape);
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.getproperty(graphics);
  code.setlocal(2);
  code.getlocal(2);
  code.pushbyte(255);
  code.pushbyte(1);
  code.callproperty(begin_fill, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(0);
  code.pushbyte(0);
  code.callproperty(move_to, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(100);
  code.pushbyte(0);
  code.callproperty(line_to, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(100);
  code.pushbyte(100);
  code.callproperty(line_to, 2);
  code.pop();
  code.getlocal(1);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 3);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  const auto& shape_object =
      static_cast<const fo4::avm2::DisplayObject&>(*result.value.as_object());
  const fo4::avm2::ShapeGeometry drawn = *fo4::avm2::drawn_geometry_of(shape_object);
  // A fill that never reaches endFill must still close, so the missing side must not leak hits.
  EXPECT_TRUE(fo4::avm2::shape_contains(drawn, 80.0, 20.0));
  EXPECT_FALSE(fo4::avm2::shape_contains(drawn, 20.0, 80.0));
}

TEST(Avm2DisplayApi, FillClosesToThePenWhereItBegan) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t shape = script.multiname("Shape", "flash.display");
  const std::uint32_t graphics = script.multiname("graphics");
  const std::uint32_t begin_fill = script.multiname("beginFill");
  const std::uint32_t move_to = script.multiname("moveTo");
  const std::uint32_t line_to = script.multiname("lineTo");
  const std::uint32_t end_fill = script.multiname("endFill");
  code.getlex(shape);
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.getproperty(graphics);
  code.setlocal(2);
  code.getlocal(2);
  code.pushbyte(0);
  code.pushbyte(0);
  code.callproperty(move_to, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(50);
  code.pushbyte(50);
  code.callproperty(line_to, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(255);
  code.pushbyte(1);
  code.callproperty(begin_fill, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(100);
  code.pushbyte(50);
  code.callproperty(line_to, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(100);
  code.pushbyte(100);
  code.callproperty(line_to, 2);
  code.pop();
  code.getlocal(2);
  code.callproperty(end_fill, 0);
  code.pop();
  code.getlocal(1);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 3);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  const auto& shape_object =
      static_cast<const fo4::avm2::DisplayObject&>(*result.value.as_object());
  const fo4::avm2::ShapeGeometry drawn = *fo4::avm2::drawn_geometry_of(shape_object);
  EXPECT_TRUE(fo4::avm2::shape_contains(drawn, 80.0, 60.0));
  EXPECT_FALSE(fo4::avm2::shape_contains(drawn, 5.0, 10.0));
}

TEST(Avm2DisplayApi, SnapshotHashIsPinnedForAKnownDrawing) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t shape = script.multiname("Shape", "flash.display");
  const std::uint32_t graphics = script.multiname("graphics");
  const std::uint32_t begin_fill = script.multiname("beginFill");
  const std::uint32_t draw_rect = script.multiname("drawRect");
  const std::uint32_t end_fill = script.multiname("endFill");
  code.getlex(shape);
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.getproperty(graphics);
  code.setlocal(2);
  code.getlocal(2);
  code.pushbyte(255);
  code.pushbyte(1);
  code.callproperty(begin_fill, 2);
  code.pop();
  code.getlocal(2);
  code.pushbyte(0);
  code.pushbyte(0);
  code.pushbyte(10);
  code.pushbyte(10);
  code.callproperty(draw_rect, 4);
  code.pop();
  code.getlocal(2);
  code.callproperty(end_fill, 0);
  code.pop();
  code.getlocal(1);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 3);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  const fo4::avm2::FrameSnapshot snapshot = fo4::avm2::build_frame_snapshot(
      static_cast<const fo4::avm2::DisplayObject&>(*result.value.as_object()));
  EXPECT_EQ(fo4::avm2::snapshot_hash(snapshot), 0xc290c7e83afe01ddULL);
}

TEST(Avm2DisplayApi, DrawnGeometryIsRebuiltAfterDrawingAndAfterClear) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.getlex(script.multiname("Shape", "flash.display"));
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.getproperty(script.multiname("graphics"));
  code.setlocal(2);
  call_on(script, code, 2, "beginFill", {255, 1});
  call_on(script, code, 2, "drawRect", {0, 0, 40, 40});
  call_on(script, code, 2, "endFill", {});
  call_on(script, code, 1, "hitTestPoint", {10, 10, 1});
  call_on(script, code, 2, "beginFill", {255, 1});
  call_on(script, code, 2, "drawRect", {60, 60, 40, 40});
  call_on(script, code, 2, "endFill", {});
  call_on(script, code, 1, "hitTestPoint", {70, 70, 1}, true);
  call_on(script, code, 2, "clear", {});
  call_on(script, code, 1, "hitTestPoint", {10, 10, 1}, true);
  code.subtract();
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 3);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_DOUBLE_EQ(result.value.as_number(), 1.0);
}

void build_sprite_with_square(avm2_test::ScriptBuilder& script, avm2_test::CodeBuilder& code) {
  const std::uint32_t graphics = script.multiname("graphics");
  code.getlex(script.multiname("Sprite", "flash.display"));
  code.construct(0);
  code.setlocal(1);
  code.getlex(script.multiname("Shape", "flash.display"));
  code.construct(0);
  code.setlocal(2);
  code.getlocal(2);
  code.getproperty(graphics);
  code.pushbyte(0);
  code.callpropvoid(script.multiname("beginFill"), 1);
  code.getlocal(2);
  code.getproperty(graphics);
  code.pushbyte(0);
  code.pushbyte(0);
  code.pushbyte(64);
  code.pushbyte(64);
  code.callpropvoid(script.multiname("drawRect"), 4);
  code.getlocal(2);
  code.getproperty(graphics);
  code.callpropvoid(script.multiname("endFill"), 0);
  code.getlocal(1);
  code.getlocal(2);
  code.callpropvoid(script.multiname("addChild"), 1);
}

TEST(Avm2DisplayApi, SpriteSizeComesFromItsScaledContentIncludingHiddenChildren) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  build_sprite_with_square(script, code);
  const std::uint32_t width = script.multiname("width");
  const std::uint32_t height = script.multiname("height");
  code.getlocal(1);
  code.pushbyte(2);
  code.setproperty(script.multiname("scaleY"));
  code.getlocal(2);
  code.pushfalse();
  code.setproperty(script.multiname("visible"));
  code.getlocal(1);
  code.getproperty(height);
  code.getlocal(1);
  code.getproperty(width);
  code.getlocal(1);
  code.pushbyte(32);
  code.setproperty(width);
  code.getlocal(1);
  code.getproperty(script.multiname("scaleX"));
  code.getlocal(1);
  code.getlocal(1);
  code.callproperty(script.multiname("getBounds"), 1);
  code.getproperty(script.multiname("bottom"));
  code.newarray(4);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 3);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  const auto& values = static_cast<const fo4::avm2::ArrayObject&>(*result.value.as_object());
  ASSERT_EQ(values.elements().size(), 4u);
  EXPECT_DOUBLE_EQ(values.elements()[0].as_number(), 128.0);
  EXPECT_DOUBLE_EQ(values.elements()[1].as_number(), 64.0);
  EXPECT_DOUBLE_EQ(values.elements()[2].as_number(), 0.5);
  EXPECT_DOUBLE_EQ(values.elements()[3].as_number(), 64.0);
}

TEST(Avm2DisplayApi, UnqualifiedHitAreaWriteResolvesOnTheSprite) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  build_sprite_with_square(script, code);
  const std::uint32_t hit_area = script.multiname("hitArea");
  code.getlocal(1);
  code.pushscope();
  code.findproperty(hit_area);
  code.pushnull();
  code.setproperty(hit_area);
  code.findproperty(hit_area);
  code.getlocal(2);
  code.setproperty(hit_area);
  code.popscope();
  code.getlocal(1);
  code.getproperty(hit_area);
  code.getlocal(2);
  code.strictequals();
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 3);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_TRUE(result.value.as_boolean());
}

TEST(Avm2DisplayApi, BoundsInAnAncestorSkipThatAncestorsOwnMatrix) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  build_sprite_with_square(script, code);
  code.getlocal(2);
  code.pushbyte(10);
  code.setproperty(script.multiname("x"));
  code.getlocal(1);
  code.pushbyte(0);
  code.setproperty(script.multiname("scaleX"));
  code.getlocal(2);
  code.getlocal(1);
  code.callproperty(script.multiname("getBounds"), 1);
  code.setlocal(1);
  code.getlocal(1);
  code.getproperty(script.multiname("x"));
  code.getlocal(1);
  code.getproperty(script.multiname("width"));
  code.newarray(2);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 3);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  const auto& values = static_cast<const fo4::avm2::ArrayObject&>(*result.value.as_object());
  ASSERT_EQ(values.elements().size(), 2u);
  EXPECT_DOUBLE_EQ(values.elements()[0].as_number(), 10.0);
  EXPECT_DOUBLE_EQ(values.elements()[1].as_number(), 64.0);
}

}  // namespace
