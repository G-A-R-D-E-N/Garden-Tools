#include "fo4/swf/swf.hpp"
#include "fo4/swf/swf_svg_fit.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <vector>

namespace {

using fo4::swf::SwfShapeRecord;
using fo4::swf::SwfShapeRecordKind;

std::string stroked(const std::string& data) {
  return "<svg viewBox=\"0 0 10 10\" width=\"10\" height=\"10\"><path fill=\"none\" stroke-width=\"1\" d=\"" + data + "\"/></svg>";
}

SwfShapeRecord move_to(std::int32_t x, std::int32_t y) {
  SwfShapeRecord record{SwfShapeRecordKind::move};
  record.x = x;
  record.y = y;
  return record;
}

SwfShapeRecord line_by(std::int32_t dx, std::int32_t dy) {
  SwfShapeRecord record{SwfShapeRecordKind::straight_edge};
  record.x = dx;
  record.y = dy;
  return record;
}

SwfShapeRecord curve_by(std::int32_t control_dx, std::int32_t control_dy, std::int32_t anchor_dx, std::int32_t anchor_dy) {
  SwfShapeRecord record{SwfShapeRecordKind::curved_edge};
  record.control_x = control_dx;
  record.control_y = control_dy;
  record.x = anchor_dx;
  record.y = anchor_dy;
  return record;
}

// Regression: every coordinate scales by its own axis, the viewBox follows the stroke bounds and the numbers print as "0.###".
TEST(SwfSvgFit, RescalesEveryStrokedCoordinateAndRewritesTheViewBox) {
  const auto fit = fo4::swf::svg_rescale_stroked(stroked("M10-10L20 0"), 3.0F, 1.0F);
  ASSERT_TRUE(fit.rescaled);
  EXPECT_EQ(fit.svg,
            "<svg viewBox=\"28.75 -11.25 32.5 12.5\" width=\"32.5\" height=\"12.5\"><path fill=\"none\" stroke-width=\"1\" d=\"M30 -10L60 0\"/></svg>");
}

// Constraint: a tie at the fourth decimal rounds away from zero, as the managed formatter this replaces did.
TEST(SwfSvgFit, RoundsTiesAtTheThirdDecimalUp) {
  const auto fit = fo4::swf::svg_rescale_stroked(stroked("M0.0625 2L4 2"), 3.0F, 1.0F);
  ASSERT_TRUE(fit.rescaled);
  EXPECT_EQ(fit.svg,
            "<svg viewBox=\"-1.063 0.75 14.313 2.5\" width=\"14.313\" height=\"2.5\"><path fill=\"none\" stroke-width=\"1\" d=\"M0.188 2L12 2\"/></svg>");
}

TEST(SwfSvgFit, LeavesADocumentTheBoundsCannotFollowUnscaled) {
  for (const char* data : {"M100 100l10 10", "M0 0H20", "M0 0L1e 10", "M0 0L1e999 10"}) {
    const std::string svg = stroked(data);
    const auto fit = fo4::swf::svg_rescale_stroked(svg, 3.0F, 1.0F);
    EXPECT_FALSE(fit.rescaled) << data;
    EXPECT_EQ(fit.svg, svg) << data;
  }
  const std::string svg = stroked("M0 0L5 5");
  EXPECT_FALSE(fo4::swf::svg_rescale_stroked(svg, 2.0F, 2.0F).rescaled);
  EXPECT_FALSE(fo4::swf::svg_rescale_stroked(svg, 0.001F, 3.0F).rescaled);
  EXPECT_FALSE(fo4::swf::svg_rescale_stroked("<svg viewBox=\"0 0 1 1\"><path d=\"M0 0L1 1\"/></svg>", 3.0F, 1.0F).rescaled);
}

// Regression: fractional viewBoxes grow by the margin and round up to whole pixels without shifting the geometry.
TEST(SwfSvgFit, PadsAFractionalViewBoxToWholePixels) {
  const std::string svg =
      "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"-197.8 -77.85 395.6 155.7\" width=\"395.6\" height=\"155.7\"><path d=\"M0 0\"/></svg>";
  const auto fit = fo4::swf::svg_pad(svg, 2.0F);
  ASSERT_TRUE(fit.padded);
  EXPECT_EQ(fit.svg,
            "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"-199.8 -79.85 400 160\" width=\"400\" height=\"160\"><path d=\"M0 0\"/></svg>");
  EXPECT_NEAR(fit.origin_x, -199.8F, 1e-3F);
  EXPECT_NEAR(fit.origin_y, -79.85F, 1e-3F);
  EXPECT_NEAR(fit.original_width, 395.6F, 1e-3F);
  EXPECT_NEAR(fit.original_height, 155.7F, 1e-3F);
  EXPECT_EQ(fit.pad, 2.0F);
}

TEST(SwfSvgFit, PadsByNothingButStillRoundsTheSizeUp) {
  const auto fit = fo4::swf::svg_pad("<svg viewBox=\"0 0 10.5 3\" width=\"10.5\" height=\"3\"></svg>", 0.0F);
  ASSERT_TRUE(fit.padded);
  EXPECT_EQ(fit.svg, "<svg viewBox=\"0 0 11 3\" width=\"11\" height=\"3\"></svg>");
  EXPECT_EQ(fit.pad, 0.0F);
}

TEST(SwfSvgFit, LeavesADocumentWithoutAUsableViewBoxUnchanged) {
  for (const char* svg : {"<svg xmlns=\"http://www.w3.org/2000/svg\"><rect width=\"10\" height=\"10\"/></svg>",
                          "<svg viewBox=\"0 0 0 5\" width=\"0\" height=\"5\"></svg>", "<svg viewBox=\"0 0 1.2.3 5\"></svg>",
                          "<svg viewBox=\"1e-999.5 0 1 1\"></svg>"}) {
    const auto fit = fo4::swf::svg_pad(svg, 2.0F);
    EXPECT_FALSE(fit.padded) << svg;
    EXPECT_EQ(fit.svg, svg);
    EXPECT_EQ(fit.pad, 0.0F);
  }
}

// Regression: a straight and a curved edge become one path whose bounds are the view box, at size pixels per em.
TEST(SwfSvgFit, OutlinesAGlyphAsAnEvenOddPathWithItsBoundsAsTheViewBox) {
  const std::vector<SwfShapeRecord> records = {move_to(0, 0), line_by(2048, 0), curve_by(1024, 0, 0, 2048), line_by(-2048, 0)};
  const auto art = fo4::swf::glyph_to_svg(records, 20480, 16384, 20, std::nullopt);
  ASSERT_TRUE(art.has_value());
  EXPECT_EQ(art->svg,
            "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 3 2\" width=\"3\" height=\"2\"><path fill=\"#fff\" fill-rule=\"evenodd\" d=\"M0 0L2 0Q3 0 3 2L1 2Z\"/></svg>");
  EXPECT_EQ(art->advance, 3.0);
  EXPECT_EQ(art->ascent, 16.0);
}

TEST(SwfSvgFit, TheGlyphAdvanceIsTheFontAdvanceWhenKnownAndTheOutlineEstimateOtherwise) {
  const std::vector<SwfShapeRecord> records = {move_to(0, 0), line_by(2048, 0), line_by(0, 2048)};
  EXPECT_EQ(fo4::swf::glyph_to_svg(records, 20480, 0, 20, std::nullopt)->advance, 2.0);
  EXPECT_NEAR(fo4::swf::glyph_to_svg(records, 20480, 0, 20, 0.65)->advance, 13.0, 1e-9);
  const std::vector<SwfShapeRecord> inset = {move_to(1024, 0), line_by(2048, 0), line_by(0, 2048)};
  EXPECT_EQ(fo4::swf::glyph_to_svg(inset, 20480, 0, 20, std::nullopt)->advance, 4.0);
}

TEST(SwfSvgFit, AGlyphWithANonFiniteOrNonPositiveSizeHasNoOutline) {
  const std::vector<SwfShapeRecord> records = {move_to(0, 0), line_by(2048, 0), line_by(0, 2048)};
  const double nan = std::numeric_limits<double>::quiet_NaN();
  for (const double size : {0.0, -20.0, nan, std::numeric_limits<double>::infinity()}) {
    EXPECT_FALSE(fo4::swf::glyph_to_svg(records, 20480, 0, size, std::nullopt).has_value()) << size;
  }
  EXPECT_FALSE(fo4::swf::glyph_to_svg(records, 0, 0, 20, std::nullopt).has_value());
}

// Regression: a decimal below the float range without an exponent underflows to zero instead of overflowing to infinity.
TEST(SwfSvgFit, ADecimalBelowTheFloatRangeParsesAsZero) {
  const std::string tiny = "0." + std::string(49, '0') + "1";
  const auto fit = fo4::swf::svg_pad("<svg viewBox=\"" + tiny + " 0 10 10\" width=\"10\" height=\"10\"></svg>", 0.0F);
  ASSERT_TRUE(fit.padded);
  EXPECT_EQ(fit.svg, "<svg viewBox=\"0 0 10 10\" width=\"10\" height=\"10\"></svg>");
}

TEST(SwfSvgFit, AGlyphWithoutAreaHasNoOutline) {
  EXPECT_FALSE(fo4::swf::glyph_to_svg({}, 20480, 0, 20, std::nullopt).has_value());
  EXPECT_FALSE(fo4::swf::glyph_to_svg({move_to(0, 0), line_by(2048, 0)}, 20480, 0, 20, std::nullopt).has_value());
  EXPECT_FALSE(fo4::swf::glyph_to_svg({move_to(0, 0), move_to(2048, 2048)}, 20480, 0, 20, std::nullopt).has_value());
}

// Regression: an outline that draws before any move starts at the origin, so its path still begins with a moveto and the origin is inside the bounds.
TEST(SwfSvgFit, AGlyphThatDrawsBeforeAnyMoveStartsAtTheOrigin) {
  const auto art = fo4::swf::glyph_to_svg({line_by(2048, 0), line_by(0, 2048), line_by(-2048, 0)}, 20480, 0, 20, std::nullopt);
  ASSERT_TRUE(art.has_value());
  EXPECT_EQ(art->svg,
            "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"0 0 2 2\" width=\"2\" height=\"2\"><path fill=\"#fff\" fill-rule=\"evenodd\" d=\"M0 0L2 0L2 2L0 2Z\"/></svg>");
}

// Regression: a float custom format keeps seven significant digits, so a value just under a tie at the third decimal rounds up.
TEST(SwfSvgFit, FloatNumbersKeepSevenSignificantDigits) {
  const float value = 0.05F * 24.689996F;
  const std::string svg = "<svg viewBox=\"0 0 1 1\" width=\"1\" height=\"1\"></svg>";
  EXPECT_EQ(fo4::swf::svg_pad(svg, value).svg, "<svg viewBox=\"-1.235 -1.235 4 4\" width=\"4\" height=\"4\"></svg>");
}

TEST(SwfSvgFit, PaddingThatOverflowsLeavesTheDocumentUnchanged) {
  const std::string svg = "<svg viewBox=\"0 0 1 1\" width=\"1\" height=\"1\"></svg>";
  const auto fit = fo4::swf::svg_pad(svg, std::numeric_limits<float>::infinity());
  EXPECT_FALSE(fit.padded);
  EXPECT_EQ(fit.svg, svg);
}

}  // namespace
