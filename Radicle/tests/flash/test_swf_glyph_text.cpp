#include <gtest/gtest.h>
#include <fo4/swf/swf.hpp>
#include <fo4/swf/swf_text_edit.hpp>
#include "swf_movie_builder.hpp"
#include "swf_test_helpers.hpp"
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>

namespace test_swf_glyph {
namespace {

using fo4::swf::SwfFont;
using fo4::swf::SwfGlyph;
using fo4::swf::SwfKerning;
using fo4::swf::SwfRect;
using fo4::swf::SwfShapeRecord;
using fo4::swf::SwfShapeRecordKind;

using fo4::swf_test_helpers::bytes_of;

const std::vector<std::byte> kShapeBytes =
    bytes_of({0x10, 0x14, 0x88, 0x9C, 0xC4, 0x66, 0xA3, 0x2C, 0x40, 0x00});

const std::vector<std::byte> kFontPayload =
    bytes_of({0x07, 0x00, 0x02, 0x00, 0x10, 0x14, 0x88, 0x9C, 0xC4, 0x66, 0xA3, 0x2C, 0x40, 0x00});

const std::vector<std::byte> kFont2Payload = bytes_of({
    0x05, 0x00, 0x84, 0x00, 0x00, 0x02, 0x00, 0x06, 0x00, 0x08, 0x00, 0x0A, 0x00, 0x00, 0x00,
    0x00, 0x00, 0x41, 0x00, 0x42, 0x00, 0x20, 0x03, 0xC8, 0x00, 0xCE, 0xFF, 0x00, 0x02, 0x00,
    0x01, 0x00, 0x00, 0x00, 0x00,
});

const std::vector<std::byte> kFont2ReplacedPayload = bytes_of({
    0x05, 0x00, 0x84, 0x00, 0x00, 0x02, 0x00, 0x06, 0x00, 0x0B, 0x00, 0x0D, 0x00, 0x10, 0x13,
    0x98, 0x80, 0x00, 0x00, 0x00, 0x41, 0x00, 0x42, 0x00, 0x20, 0x03, 0xC8, 0x00, 0xCE, 0xFF,
    0x00, 0x02, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00,
});

const std::vector<std::byte> kFont3Payload = bytes_of({
    0x09, 0x00, 0x80, 0x00, 0x00, 0x01, 0x00, 0x04, 0x00, 0x06, 0x00, 0x00, 0x00, 0x41, 0x00,
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x28, 0x00, 0x01, 0x00, 0x41, 0x00, 0x42, 0x00,
    0xFE, 0xFF,
});

std::vector<std::byte> define_font_movie(const std::vector<std::byte>& payload, std::uint16_t code) {
  swf_test::SwfBuilder builder;
  builder.rect(0, 11000, 0, 8000, 15);
  builder.u16(0x0C00);
  builder.u16(1);
  builder.tag(code, payload, false);
  builder.tag(0);
  return swf_test::wrap_body(builder.body, 10, false, false);
}

}  // namespace

TEST(SwfGlyphTest, DecodesGlyphShapeAndRebuildsDefineFontByteExactly) {
  const auto result = fo4::swf::read_swf(
      define_font_movie(kFontPayload, fo4::swf::tag::kDefineFont));
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  ASSERT_TRUE(result.file.tags[0].font.has_value());
  const auto& font = *result.file.tags[0].font;
  ASSERT_EQ(font.glyphs.size(), 1u);
  const SwfGlyph& glyph = font.glyphs[0];
  EXPECT_EQ(glyph.fill_bits, 1u);
  EXPECT_EQ(glyph.line_bits, 0u);
  ASSERT_EQ(glyph.records.size(), 5u);
  EXPECT_EQ(glyph.records[0].kind, SwfShapeRecordKind::move);
  EXPECT_EQ(glyph.records[0].x, 4);
  EXPECT_EQ(glyph.records[0].y, 4);
  EXPECT_EQ(glyph.records[1].kind, SwfShapeRecordKind::style_change);
  EXPECT_EQ(glyph.records[1].fill1, 1u);
  EXPECT_EQ(glyph.records[2].kind, SwfShapeRecordKind::straight_edge);
  EXPECT_EQ(glyph.records[2].x, 8);
  EXPECT_EQ(glyph.records[2].y, 0);
  EXPECT_EQ(glyph.records[3].kind, SwfShapeRecordKind::straight_edge);
  EXPECT_EQ(glyph.records[3].x, 0);
  EXPECT_EQ(glyph.records[3].y, 8);
  EXPECT_EQ(glyph.records[4].kind, SwfShapeRecordKind::straight_edge);
  EXPECT_EQ(glyph.records[4].x, -8);
  EXPECT_EQ(glyph.records[4].y, -8);

  std::vector<std::byte> out;
  std::string message;
  ASSERT_TRUE(fo4::swf::encode_define_font(font, fo4::swf::tag::kDefineFont, out, message))
      << message;
  EXPECT_EQ(out, kFontPayload);
}

TEST(SwfGlyphTest, EncodesGlyphShapeWithMinimalFieldWidths) {
  const auto result = fo4::swf::read_swf(
      define_font_movie(kFontPayload, fo4::swf::tag::kDefineFont));
  ASSERT_TRUE(result.ok());
  std::vector<std::byte> out;
  std::string message;
  ASSERT_TRUE(fo4::swf::encode_glyph_shape(result.file.tags[0].font->glyphs[0], out, message))
      << message;
  EXPECT_EQ(out, kShapeBytes);
}

TEST(SwfGlyphTest, ExplicitZeroStyleIndexIsWrittenAndReadBackAsPresent) {
  // Detects: an explicit fill0 = 0 in a style change must be written with its flag bit and read back as present, while an absent fill0 keeps the original bytes.
  const auto result = fo4::swf::read_swf(
      define_font_movie(kFontPayload, fo4::swf::tag::kDefineFont));
  ASSERT_TRUE(result.ok());
  const SwfShapeRecord& decoded = result.file.tags[0].font->glyphs[0].records[1];
  EXPECT_FALSE(decoded.has_fill0);
  EXPECT_TRUE(decoded.has_fill1);

  SwfFont font = *result.file.tags[0].font;
  font.glyphs[0].records[1].has_fill0 = true;
  std::vector<std::byte> payload;
  std::string message;
  ASSERT_TRUE(fo4::swf::encode_define_font(font, fo4::swf::tag::kDefineFont, payload, message))
      << message;
  EXPECT_NE(payload, kFontPayload);

  const auto reread = fo4::swf::read_swf(define_font_movie(payload, fo4::swf::tag::kDefineFont));
  ASSERT_TRUE(reread.ok()) << fo4::swf::status_name(reread.status);
  const SwfShapeRecord& style = reread.file.tags[0].font->glyphs[0].records[1];
  EXPECT_TRUE(style.has_fill0);
  EXPECT_EQ(style.fill0, 0u);
  EXPECT_TRUE(style.has_fill1);
  EXPECT_EQ(style.fill1, 1u);
  EXPECT_FALSE(style.has_line);

  std::vector<std::byte> again;
  ASSERT_TRUE(fo4::swf::encode_define_font(*reread.file.tags[0].font, fo4::swf::tag::kDefineFont,
                                           again, message))
      << message;
  EXPECT_EQ(again, payload);
}

TEST(SwfGlyphTest, ReplacesOneGlyphShapeAndRefusesAnUnknownGlyph) {
  const auto result = fo4::swf::read_swf(
      define_font_movie(kFontPayload, fo4::swf::tag::kDefineFont));
  ASSERT_TRUE(result.ok());

  SwfShapeRecord style{SwfShapeRecordKind::style_change};
  style.fill1 = 1;
  SwfShapeRecord edge{SwfShapeRecordKind::straight_edge};
  edge.x = 8;
  SwfGlyph shape;
  shape.fill_bits = 1;
  shape.line_bits = 0;
  shape.records = {style, edge};

  std::vector<std::byte> payload;
  std::string message;
  ASSERT_TRUE(fo4::swf::replace_glyph_payload(result.file.tags[0], 0, shape, payload, message))
      << message;
  EXPECT_EQ(payload, bytes_of({0x07, 0x00, 0x02, 0x00, 0x10, 0x13, 0x98, 0x80, 0x00}));

  EXPECT_FALSE(fo4::swf::replace_glyph_payload(result.file.tags[0], 1, shape, payload, message));
  EXPECT_FALSE(message.empty());
}

TEST(SwfGlyphTest, RefusesStyleReferencesOutsideTheImplicitStyleLists) {
  const auto result = fo4::swf::read_swf(
      define_font_movie(kFontPayload, fo4::swf::tag::kDefineFont));
  ASSERT_TRUE(result.ok());

  SwfShapeRecord edge{SwfShapeRecordKind::straight_edge};
  edge.x = 8;
  SwfShapeRecord style{SwfShapeRecordKind::style_change};
  style.fill1 = 2;
  SwfGlyph shape;
  shape.fill_bits = 2;
  shape.records = {style, edge};

  std::vector<std::byte> payload{std::byte{0x55}};
  std::string message;
  EXPECT_FALSE(fo4::swf::replace_glyph_payload(result.file.tags[0], 0, shape, payload, message));
  EXPECT_TRUE(payload.empty());
  EXPECT_NE(message.find("fill style"), std::string::npos) << message;

  style.fill1 = 1;
  style.line = 1;
  shape.fill_bits = 1;
  shape.line_bits = 1;
  shape.records = {style, edge};
  EXPECT_FALSE(fo4::swf::replace_glyph_payload(result.file.tags[0], 0, shape, payload, message));
  EXPECT_TRUE(payload.empty());
  EXPECT_NE(message.find("line style"), std::string::npos) << message;
}

TEST(SwfGlyphTest, EncodesDefineFont2WithLayoutAndWideCodes) {
  SwfFont font;
  font.font_id = 5;
  font.flags = 0x84;
  font.glyph_count = 2;
  font.glyphs = {SwfGlyph{}, SwfGlyph{}};
  font.wide_codes = true;
  font.has_layout = true;
  font.glyph_codes = {65, 66};
  font.ascent = 800;
  font.descent = 200;
  font.leading = -50;
  font.units_per_em = 1024;
  font.advances = {0.5, 0.25};
  font.glyph_bounds = {SwfRect{}, SwfRect{}};

  std::vector<std::byte> out;
  std::string message;
  ASSERT_TRUE(fo4::swf::encode_define_font(font, fo4::swf::tag::kDefineFont2, out, message))
      << message;
  EXPECT_EQ(out, kFont2Payload);

  const auto result =
      fo4::swf::read_swf(define_font_movie(kFont2Payload, fo4::swf::tag::kDefineFont2));
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  ASSERT_TRUE(result.file.tags[0].font.has_value());
  EXPECT_EQ(result.file.tags[0].font->glyph_codes, (std::vector<std::uint16_t>{65, 66}));
  EXPECT_EQ(result.file.tags[0].font->glyphs.size(), 2u);
}

TEST(SwfGlyphTest, EncodesDefineFont2WithoutLayoutAndZeroGlyphs) {
  SwfFont font;
  font.font_id = 3;
  font.flags = 0x08;
  font.wide_offsets = true;

  std::vector<std::byte> out;
  std::string message;
  ASSERT_TRUE(fo4::swf::encode_define_font(font, fo4::swf::tag::kDefineFont2, out, message))
      << message;
  const auto expected = bytes_of({0x03, 0x00, 0x08, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00});
  EXPECT_EQ(out, expected);

  const auto result = fo4::swf::read_swf(define_font_movie(out, fo4::swf::tag::kDefineFont2));
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  ASSERT_TRUE(result.file.tags[0].font.has_value());
  EXPECT_EQ(result.file.tags[0].font->glyph_count, 0u);
  EXPECT_TRUE(result.file.tags[0].font->glyphs.empty());
}

TEST(SwfGlyphTest, EncodesDefineFont3WithKerningAndLayout) {
  SwfFont font;
  font.font_id = 9;
  font.flags = 0x80;
  font.define_font3 = true;
  font.glyph_count = 1;
  font.glyphs = {SwfGlyph{}};
  font.wide_codes = true;
  font.has_layout = true;
  font.glyph_codes = {65};
  font.units_per_em = 20480;
  font.advances = {0.5};
  font.glyph_bounds = {SwfRect{}};
  font.kerning = {SwfKerning{65, 66, -2}};

  std::vector<std::byte> out;
  std::string message;
  ASSERT_TRUE(fo4::swf::encode_define_font(font, fo4::swf::tag::kDefineFont3, out, message))
      << message;
  EXPECT_EQ(out, kFont3Payload);

  const auto result =
      fo4::swf::read_swf(define_font_movie(kFont3Payload, fo4::swf::tag::kDefineFont3));
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  ASSERT_TRUE(result.file.tags[0].font.has_value());
  const auto& decoded = *result.file.tags[0].font;
  EXPECT_EQ(decoded.glyph_codes, (std::vector<std::uint16_t>{65}));
  ASSERT_EQ(decoded.kerning.size(), 1u);
  EXPECT_EQ(decoded.kerning[0].code1, 65u);
  EXPECT_EQ(decoded.kerning[0].code2, 66u);
  EXPECT_EQ(decoded.kerning[0].adjustment, -2);
}

TEST(SwfGlyphTest, UnreadableGlyphKeepsTheFontDecodedWithoutGlyphs) {
  std::vector<std::byte> payload = kFont3Payload;
  payload[7] = std::byte{0x20};
  const auto result = fo4::swf::read_swf(define_font_movie(payload, fo4::swf::tag::kDefineFont3));
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  ASSERT_TRUE(result.file.tags[0].font.has_value());
  const auto& font = *result.file.tags[0].font;
  EXPECT_EQ(font.glyph_count, 1u);
  EXPECT_TRUE(font.glyphs.empty());
  EXPECT_EQ(font.glyph_codes, (std::vector<std::uint16_t>{65}));

  std::vector<std::byte> out;
  std::string message;
  EXPECT_FALSE(fo4::swf::replace_glyph_payload(result.file.tags[0], 0, SwfGlyph{}, out, message));
  EXPECT_FALSE(message.empty());
}

TEST(SwfGlyphTest, ReplacesOneGlyphInsideDefineFont2WithLayout) {
  const auto result =
      fo4::swf::read_swf(define_font_movie(kFont2Payload, fo4::swf::tag::kDefineFont2));
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);

  SwfShapeRecord style{SwfShapeRecordKind::style_change};
  style.fill1 = 1;
  SwfShapeRecord edge{SwfShapeRecordKind::straight_edge};
  edge.x = 8;
  SwfGlyph shape;
  shape.fill_bits = 1;
  shape.line_bits = 0;
  shape.records = {style, edge};

  std::vector<std::byte> payload;
  std::string message;
  ASSERT_TRUE(fo4::swf::replace_glyph_payload(result.file.tags[0], 0, shape, payload, message))
      << message;
  EXPECT_EQ(payload, kFont2ReplacedPayload);
}
} // namespace test_swf_glyph

namespace test_swf_text_glyph {
namespace {

using fo4::swf::SwfStatus;

using fo4::swf_test_helpers::bytes_of;

const std::vector<std::byte> kDefineTextPayload = bytes_of({
    0x07, 0x00, 0x00, 0x00, 0x04, 0x08,
    0x8D, 0x03, 0x00, 0x11, 0x22, 0x33, 0xF6, 0xFF, 0xF0, 0x00, 0x02, 0x10, 0xA2, 0xFD,
    0x82, 0xFC, 0xFF, 0x00,
    0x00,
});

const std::vector<std::byte> kDefineText2Payload = bytes_of({
    0x08, 0x00, 0x00, 0x00, 0x06, 0x07,
    0x8C, 0x09, 0x00, 0x44, 0x55, 0x66, 0x80, 0xC0, 0x00, 0x01, 0x17, 0x60,
    0x00,
});

const std::vector<std::byte> kDefineTextOffsetsPayload = bytes_of({
    0x0B, 0x00, 0x00, 0x00, 0x04, 0x08,
    0x83, 0x06, 0x00, 0xF8, 0xFF, 0x00,
    0x00,
});

const std::vector<std::byte> kDefineTextEditedPayload = bytes_of({
    0x0B, 0x00, 0x00, 0x00, 0x04, 0x08,
    0x83, 0x0C, 0x00, 0xFE, 0xFF, 0x00,
    0x00,
});

std::vector<std::byte> text_movie(const std::vector<std::byte>& payload, std::uint16_t code) {
  swf_test::SwfBuilder builder;
  builder.rect(0, 11000, 0, 8000, 15);
  builder.u16(0x0C00);
  builder.u16(1);
  builder.tag(code, payload, false);
  builder.tag(1);
  builder.tag(0);
  return swf_test::wrap_body(builder.body, 10, false, false);
}

}  // namespace

TEST(SwfTextGlyphTest, DecodesDefineTextRecordsWithOpaqueRgbColour) {
  const auto result =
      fo4::swf::read_swf(text_movie(kDefineTextPayload, fo4::swf::tag::kDefineText));
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  ASSERT_TRUE(result.file.tags[0].text.has_value());
  const auto& text = *result.file.tags[0].text;
  EXPECT_EQ(text.character_id, 7);
  EXPECT_EQ(text.record_count, 2u);
  EXPECT_EQ(text.glyph_count, 2u);
  ASSERT_EQ(text.records.size(), 2u);

  const auto& first = text.records[0];
  ASSERT_TRUE(first.font_id.has_value());
  EXPECT_EQ(*first.font_id, 3);
  ASSERT_TRUE(first.color.has_value());
  EXPECT_EQ(*first.color, 0xFF112233u);
  ASSERT_TRUE(first.x_offset.has_value());
  EXPECT_EQ(*first.x_offset, -10);
  EXPECT_FALSE(first.y_offset.has_value());
  ASSERT_TRUE(first.height.has_value());
  EXPECT_EQ(*first.height, 240);
  ASSERT_EQ(first.glyphs.size(), 2u);
  EXPECT_EQ(first.glyphs[0].glyph_index, 1u);
  EXPECT_EQ(first.glyphs[0].advance, 10);
  EXPECT_EQ(first.glyphs[1].glyph_index, 2u);
  EXPECT_EQ(first.glyphs[1].advance, -3);

  const auto& second = text.records[1];
  EXPECT_FALSE(second.font_id.has_value());
  EXPECT_FALSE(second.color.has_value());
  EXPECT_FALSE(second.x_offset.has_value());
  ASSERT_TRUE(second.y_offset.has_value());
  EXPECT_EQ(*second.y_offset, -4);
  EXPECT_FALSE(second.height.has_value());
  EXPECT_TRUE(second.glyphs.empty());
}

TEST(SwfTextGlyphTest, DecodesDefineText2RgbaColourAndNegativeAdvance) {
  const auto result =
      fo4::swf::read_swf(text_movie(kDefineText2Payload, fo4::swf::tag::kDefineText2));
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  ASSERT_TRUE(result.file.tags[0].text.has_value());
  const auto& text = *result.file.tags[0].text;
  EXPECT_EQ(text.character_id, 8);
  EXPECT_EQ(text.record_count, 1u);
  EXPECT_EQ(text.glyph_count, 1u);
  ASSERT_EQ(text.records.size(), 1u);

  const auto& record = text.records[0];
  ASSERT_TRUE(record.font_id.has_value());
  EXPECT_EQ(*record.font_id, 9);
  ASSERT_TRUE(record.color.has_value());
  EXPECT_EQ(*record.color, 0x80445566u);
  EXPECT_FALSE(record.x_offset.has_value());
  EXPECT_FALSE(record.y_offset.has_value());
  ASSERT_TRUE(record.height.has_value());
  EXPECT_EQ(*record.height, 192);
  ASSERT_EQ(record.glyphs.size(), 1u);
  EXPECT_EQ(record.glyphs[0].glyph_index, 5u);
  EXPECT_EQ(record.glyphs[0].advance, -20);
}

TEST(SwfTextGlyphTest, DecodesDefineTextRecordWithBothOffsetFlags) {
  const auto result =
      fo4::swf::read_swf(text_movie(kDefineTextOffsetsPayload, fo4::swf::tag::kDefineText));
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  ASSERT_TRUE(result.file.tags[0].text.has_value());
  const auto& text = *result.file.tags[0].text;
  EXPECT_EQ(text.character_id, 11);
  EXPECT_EQ(text.record_count, 1u);
  EXPECT_EQ(text.glyph_count, 0u);
  ASSERT_EQ(text.records.size(), 1u);

  const auto& record = text.records[0];
  EXPECT_FALSE(record.font_id.has_value());
  EXPECT_FALSE(record.color.has_value());
  ASSERT_TRUE(record.x_offset.has_value());
  EXPECT_EQ(*record.x_offset, 6);
  ASSERT_TRUE(record.y_offset.has_value());
  EXPECT_EQ(*record.y_offset, -8);
  EXPECT_FALSE(record.height.has_value());
  EXPECT_TRUE(record.glyphs.empty());
}

TEST(SwfTextGlyphTest, WritesAnEditedDefineTextBackWithItsOffsets) {
  const auto bytes = text_movie(kDefineTextOffsetsPayload, fo4::swf::tag::kDefineText);
  auto result = fo4::swf::read_swf(bytes);
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  EXPECT_EQ(fo4::swf::write_swf(result.file), bytes);

  ASSERT_TRUE(fo4::swf::replace_tag_payload(result.file, 0, kDefineTextEditedPayload));
  const auto reread = fo4::swf::read_swf(fo4::swf::write_swf(result.file));
  ASSERT_TRUE(reread.ok()) << fo4::swf::status_name(reread.status);
  EXPECT_EQ(reread.file.tags[0].payload, kDefineTextEditedPayload);
  ASSERT_TRUE(reread.file.tags[0].text.has_value());
  ASSERT_EQ(reread.file.tags[0].text->records.size(), 1u);
  const auto& record = reread.file.tags[0].text->records[0];
  ASSERT_TRUE(record.x_offset.has_value());
  EXPECT_EQ(*record.x_offset, 12);
  ASSERT_TRUE(record.y_offset.has_value());
  EXPECT_EQ(*record.y_offset, -2);
}

TEST(SwfTextGlyphTest, RejectsMalformedRecordsAndKeepsThePayload) {
  auto missing_terminator = kDefineTextPayload;
  missing_terminator.pop_back();
  auto type_bit_clear = kDefineTextPayload;
  type_bit_clear[6] = std::byte{0x0D};
  auto text2_missing_terminator = kDefineText2Payload;
  text2_missing_terminator.pop_back();
  const auto cut_glyphs =
      bytes_of({0x07, 0x00, 0x00, 0x00, 0x04, 0x08, 0x80, 0x02, 0x10, 0xA2});

  struct Broken {
    const char* name;
    std::uint16_t code;
    std::vector<std::byte> payload;
  };
  const std::vector<Broken> broken = {
      {"DefineText missing terminator", fo4::swf::tag::kDefineText, missing_terminator},
      {"DefineText record type bit clear", fo4::swf::tag::kDefineText, type_bit_clear},
      {"DefineText glyph entries cut", fo4::swf::tag::kDefineText, cut_glyphs},
      {"DefineText2 missing terminator", fo4::swf::tag::kDefineText2, text2_missing_terminator},
  };

  for (const auto& entry : broken) {
    SCOPED_TRACE(entry.name);
    const auto bytes = text_movie(entry.payload, entry.code);

    const auto result = fo4::swf::read_swf(bytes);
    EXPECT_EQ(result.status, SwfStatus::malformed_tag);
    ASSERT_EQ(result.file.tags.size(), 3u);
    EXPECT_EQ(result.file.tags[0].code, entry.code);
    EXPECT_EQ(result.file.tags[0].payload, entry.payload);
    EXPECT_FALSE(result.file.tags[0].text.has_value());
    EXPECT_EQ(fo4::swf::write_swf(result.file), bytes);
  }
}
} // namespace test_swf_text_glyph
