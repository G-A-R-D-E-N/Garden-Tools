#include <gtest/gtest.h>
#include "fo4/abc/abc.hpp"
#include "fo4/swf/swf.hpp"
#include "fo4/swf/swf_text_edit.hpp"
#include <fo4/swf/swf.hpp>
#include "abc_test_support.hpp"
#include "bgs_test_movies.hpp"
#include "swf_movie_builder.hpp"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <span>
#include <string>
#include <vector>

namespace test_swf_edit_text {
namespace {

using swf_character_test::movie_of;
using swf_test::SwfBuilder;

SwfBuilder& rect(SwfBuilder& body, std::int32_t x_min, std::int32_t x_max, std::int32_t y_min,
                 std::int32_t y_max) {
  body.rect(x_min, x_max, y_min, y_max, 12);
  return body;
}

// Constraint: the fixture flags every optional field so one movie pins the whole tag-37 field order.
std::vector<std::byte> edit_text_payload() {
  SwfBuilder body;
  body.u16(11);
  rect(body, 0, 400, 0, 200);
  body.u8(0x87);  // HasFont | HasColor | HasMaxLength | HasText
  body.u8(0xA0);  // HasFontClass | HasLayout
  body.u16(13);
  body.text("Arial");
  body.u16(200);
  body.u8(10);
  body.u8(20);
  body.u8(30);
  body.u8(255);
  body.u16(64);
  body.u8(1);
  body.u16(100);
  body.u16(200);
  body.u16(50);
  body.u16(static_cast<std::uint32_t>(static_cast<std::uint16_t>(-20)));
  body.text("variable");
  body.text("hello");
  return body.body;
}

std::vector<std::byte> edit_text_movie() {
  return movie_of({
      {37, edit_text_payload()},
      {1, {}},
  });
}

std::vector<std::byte> shape_movie() {
  return movie_of({
      {32, swf_art_test::define_shape_3_payload()},
      {1, {}},
  });
}

std::size_t text_offset(const std::vector<std::byte>& payload) {
  const std::string needle = "hello";
  for (std::size_t index = 0; index + needle.size() <= payload.size(); ++index) {
    bool match = true;
    for (std::size_t at = 0; at < needle.size(); ++at) {
      if (payload[index + at] != static_cast<std::byte>(needle[at])) {
        match = false;
        break;
      }
    }
    if (match) {
      return index;
    }
  }
  return payload.size();
}

}  // namespace

TEST(SwfEditText, ReadsEveryDeclaredFieldIncludingTheLayout) {
  const auto result = fo4::swf::read_swf(edit_text_movie());
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  const auto& tag = result.file.tags[0];
  ASSERT_EQ(tag.code, fo4::swf::tag::kDefineEditText);
  ASSERT_TRUE(tag.edit_text.has_value());
  const auto& text = *tag.edit_text;
  EXPECT_EQ(text.character_id, 11);
  EXPECT_EQ(text.bounds.x_min, 0);
  EXPECT_EQ(text.bounds.x_max, 400);
  EXPECT_EQ(text.bounds.y_min, 0);
  EXPECT_EQ(text.bounds.y_max, 200);
  EXPECT_EQ(text.flags1, 0x87);
  EXPECT_EQ(text.flags2, 0xA0);
  ASSERT_TRUE(text.font_id.has_value());
  EXPECT_EQ(*text.font_id, 13);
  EXPECT_EQ(text.font_class, "Arial");
  ASSERT_TRUE(text.font_height_twips.has_value());
  EXPECT_EQ(*text.font_height_twips, 200);
  ASSERT_TRUE(text.color.has_value());
  EXPECT_EQ(*text.color, 0xFF0A141Eu);
  ASSERT_TRUE(text.max_length.has_value());
  EXPECT_EQ(*text.max_length, 64);
  ASSERT_TRUE(text.layout.has_value());
  EXPECT_EQ(text.layout->align, 1);
  EXPECT_EQ(text.layout->left_margin, 100);
  EXPECT_EQ(text.layout->right_margin, 200);
  EXPECT_EQ(text.layout->indent, 50);
  EXPECT_EQ(text.layout->leading, -20);
  EXPECT_EQ(text.variable, "variable");
  EXPECT_EQ(text.text, "hello");
}

TEST(SwfEditText, AnUnsetEditReEncodesThePayloadByteIdentically) {
  const auto result = fo4::swf::read_swf(edit_text_movie());
  ASSERT_TRUE(result.ok());
  const auto& tag = result.file.tags[0];
  std::vector<std::byte> out;
  std::string message;
  ASSERT_TRUE(fo4::swf::replace_edit_text(tag, {}, out, message)) << message;
  EXPECT_EQ(out, tag.payload);
}

TEST(SwfEditText, ReplacingTheTextKeepsEveryEarlierByteAndDecodesBack) {
  auto result = fo4::swf::read_swf(edit_text_movie());
  ASSERT_TRUE(result.ok());
  const auto original = result.file.tags[0].payload;
  const std::size_t offset = text_offset(original);
  ASSERT_LT(offset, original.size());

  fo4::swf::SwfEditTextEdit edit;
  edit.text = "world";
  std::string message;
  ASSERT_TRUE(fo4::swf::apply_edit_text(result.file, 0, edit, message)) << message;

  const auto& edited = result.file.tags[0];
  ASSERT_TRUE(edited.edit_text.has_value());
  EXPECT_EQ(edited.edit_text->text, "world");
  EXPECT_EQ(edited.edit_text->bounds.x_max, 400);
  ASSERT_GE(edited.payload.size(), offset);
  for (std::size_t index = 0; index < offset; ++index) {
    ASSERT_EQ(edited.payload[index], original[index]) << "byte " << index;
  }
  std::vector<std::byte> expected_tail;
  for (const char ch : std::string("world")) {
    expected_tail.push_back(static_cast<std::byte>(ch));
  }
  expected_tail.push_back(std::byte{0});
  ASSERT_EQ(edited.payload.size(), offset + expected_tail.size());
  for (std::size_t index = 0; index < expected_tail.size(); ++index) {
    ASSERT_EQ(edited.payload[offset + index], expected_tail[index]);
  }
}

TEST(SwfEditText, RecolouringChangesOnlyTheFourColourBytes) {
  auto result = fo4::swf::read_swf(edit_text_movie());
  ASSERT_TRUE(result.ok());
  const auto original = result.file.tags[0].payload;

  fo4::swf::SwfEditTextEdit edit;
  edit.color = 0x80112233u;
  std::string message;
  ASSERT_TRUE(fo4::swf::apply_edit_text(result.file, 0, edit, message)) << message;

  const auto& edited = result.file.tags[0];
  ASSERT_TRUE(edited.edit_text.has_value());
  EXPECT_EQ(edited.edit_text->color, 0x80112233u);
  EXPECT_EQ(edited.edit_text->text, "hello");
  ASSERT_EQ(edited.payload.size(), original.size());
  std::size_t differences = 0;
  for (std::size_t index = 0; index < original.size(); ++index) {
    if (edited.payload[index] != original[index]) {
      ++differences;
    }
  }
  EXPECT_EQ(differences, 4u);
}

TEST(SwfEditText, ReplacingTheBoundsReEncodesTheRectAndKeepsEveryOtherField) {
  auto result = fo4::swf::read_swf(edit_text_movie());
  ASSERT_TRUE(result.ok());

  fo4::swf::SwfEditTextEdit edit;
  edit.bounds = fo4::swf::SwfRect{0, 1000, 0, 500};
  std::string message;
  ASSERT_TRUE(fo4::swf::apply_edit_text(result.file, 0, edit, message)) << message;

  const auto& text = *result.file.tags[0].edit_text;
  EXPECT_EQ(text.bounds.x_max, 1000);
  EXPECT_EQ(text.bounds.y_max, 500);
  EXPECT_EQ(text.color, 0xFF0A141Eu);
  EXPECT_EQ(text.font_class, "Arial");
  EXPECT_EQ(text.max_length, 64);
  ASSERT_TRUE(text.layout.has_value());
  EXPECT_EQ(text.layout->leading, -20);
  EXPECT_EQ(text.variable, "variable");
  EXPECT_EQ(text.text, "hello");
}

TEST(SwfEditText, RefusesATagThatIsNotAnEditText) {
  const auto result = fo4::swf::read_swf(shape_movie());
  ASSERT_TRUE(result.ok());
  std::vector<std::byte> out;
  std::string message;
  EXPECT_FALSE(fo4::swf::replace_edit_text(result.file.tags[0], {}, out, message));
  EXPECT_NE(message.find("not a decoded DefineEditText"), std::string::npos) << message;
}

TEST(SwfEditText, RefusesBoundsThatDoNotFitARect) {
  const auto result = fo4::swf::read_swf(edit_text_movie());
  ASSERT_TRUE(result.ok());
  fo4::swf::SwfEditTextEdit edit;
  edit.bounds = fo4::swf::SwfRect{std::numeric_limits<std::int32_t>::min(),
                                  std::numeric_limits<std::int32_t>::max(), 0, 0};
  std::vector<std::byte> out;
  std::string message;
  EXPECT_FALSE(fo4::swf::replace_edit_text(result.file.tags[0], edit, out, message));
  EXPECT_NE(message.find("RECT"), std::string::npos) << message;
}
} // namespace test_swf_edit_text

namespace test_swf_label_edit {
namespace {

using swf_character_test::movie_of;
using swf_test::SwfBuilder;
using swf_test::wrap_body;

std::vector<std::byte> frame_label(const char* name) {
  std::vector<std::byte> payload;
  for (const char* ch = name; *ch != '\0'; ++ch) {
    payload.push_back(static_cast<std::byte>(static_cast<unsigned char>(*ch)));
  }
  payload.push_back(std::byte{0});
  return payload;
}

// Constraint: the sprite carries one label and two frames so a sprite timeline has a label to edit.
std::vector<std::byte> sprite_with_label() {
  SwfBuilder body;
  body.u16(14);
  body.u16(2);
  body.tag(fo4::swf::tag::kFrameLabel, frame_label("inner"), false);
  body.tag(fo4::swf::tag::kShowFrame);
  body.tag(fo4::swf::tag::kShowFrame);
  body.tag(fo4::swf::tag::kEnd);
  return body.body;
}

// Constraint: root labels sit before the ShowFrame of their frame, so "loop" is frame 2 here.
std::vector<std::byte> label_movie() {
  return movie_of({
      {fo4::swf::tag::kFrameLabel, frame_label("start")},
      {fo4::swf::tag::kShowFrame, {}},
      {fo4::swf::tag::kShowFrame, {}},
      {fo4::swf::tag::kFrameLabel, frame_label("loop")},
      {fo4::swf::tag::kShowFrame, {}},
      {fo4::swf::tag::kDefineSprite, sprite_with_label()},
      {fo4::swf::tag::kShowFrame, {}},
  });
}

std::vector<std::string> label_names(const std::vector<fo4::swf::SwfFrameLabel>& labels) {
  std::vector<std::string> names;
  names.reserve(labels.size());
  for (const auto& label : labels) {
    names.push_back(label.name);
  }
  return names;
}

}  // namespace

TEST(SwfFrameLabels, ReadsRootAndSpriteTimelines) {
  const auto result = fo4::swf::read_swf(label_movie());
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);

  std::vector<fo4::swf::SwfFrameLabel> root;
  std::string message;
  ASSERT_TRUE(fo4::swf::list_frame_labels(result.file, 0, root, message)) << message;
  ASSERT_EQ(root.size(), 2u);
  EXPECT_EQ(root[0].name, "start");
  EXPECT_EQ(root[0].frame, 0u);
  EXPECT_EQ(root[1].name, "loop");
  EXPECT_EQ(root[1].frame, 2u);

  std::vector<fo4::swf::SwfFrameLabel> sprite;
  ASSERT_TRUE(fo4::swf::list_frame_labels(result.file, 14, sprite, message)) << message;
  ASSERT_EQ(sprite.size(), 1u);
  EXPECT_EQ(sprite[0].name, "inner");
  EXPECT_EQ(sprite[0].timeline_id, 14);
}

TEST(SwfFrameLabels, RenamesOnBothTimelines) {
  auto result = fo4::swf::read_swf(label_movie());
  ASSERT_TRUE(result.ok());
  std::string message;
  ASSERT_TRUE(fo4::swf::rename_frame_label(result.file, 0, 1, "menu", message)) << message;
  ASSERT_TRUE(fo4::swf::rename_frame_label(result.file, 14, 0, "inside", message)) << message;

  std::vector<fo4::swf::SwfFrameLabel> labels;
  ASSERT_TRUE(fo4::swf::list_frame_labels(result.file, 0, labels, message));
  ASSERT_EQ(labels.size(), 2u);
  EXPECT_EQ(labels[1].name, "menu");
  EXPECT_EQ(labels[1].frame, 2u);
  ASSERT_TRUE(fo4::swf::list_frame_labels(result.file, 14, labels, message));
  ASSERT_EQ(labels.size(), 1u);
  EXPECT_EQ(labels[0].name, "inside");
}

TEST(SwfFrameLabels, AddsALabelOnARequestedFrame) {
  auto result = fo4::swf::read_swf(label_movie());
  ASSERT_TRUE(result.ok());
  std::string message;
  ASSERT_TRUE(fo4::swf::add_frame_label(result.file, 0, 1, "mid", message)) << message;
  ASSERT_TRUE(fo4::swf::add_frame_label(result.file, 14, 1, "later", message)) << message;

  std::vector<fo4::swf::SwfFrameLabel> labels;
  ASSERT_TRUE(fo4::swf::list_frame_labels(result.file, 0, labels, message));
  EXPECT_EQ(label_names(labels), (std::vector<std::string>{"start", "mid", "loop"}));
  ASSERT_EQ(labels.size(), 3u);
  EXPECT_EQ(labels[1].frame, 1u);
  ASSERT_TRUE(fo4::swf::list_frame_labels(result.file, 14, labels, message));
  EXPECT_EQ(label_names(labels), (std::vector<std::string>{"inner", "later"}));
}

TEST(SwfFrameLabels, RemovesALabelFromTheTimeline) {
  auto result = fo4::swf::read_swf(label_movie());
  ASSERT_TRUE(result.ok());
  std::string message;
  ASSERT_TRUE(fo4::swf::remove_frame_label(result.file, 0, 0, message)) << message;
  ASSERT_TRUE(fo4::swf::remove_frame_label(result.file, 14, 0, message)) << message;

  std::vector<fo4::swf::SwfFrameLabel> labels;
  ASSERT_TRUE(fo4::swf::list_frame_labels(result.file, 0, labels, message));
  ASSERT_EQ(labels.size(), 1u);
  EXPECT_EQ(labels[0].name, "loop");
  EXPECT_EQ(labels[0].frame, 2u);
  ASSERT_TRUE(fo4::swf::list_frame_labels(result.file, 14, labels, message));
  EXPECT_TRUE(labels.empty());

  const auto written = fo4::swf::write_swf(result.file);
  const auto reread = fo4::swf::read_swf(written);
  ASSERT_TRUE(reread.ok()) << fo4::swf::status_name(reread.status);
  ASSERT_TRUE(fo4::swf::list_frame_labels(reread.file, 0, labels, message));
  EXPECT_EQ(label_names(labels), (std::vector<std::string>{"loop"}));
}

TEST(SwfFrameLabels, RefusesADuplicateNameOnTheSameTimeline) {
  auto result = fo4::swf::read_swf(label_movie());
  ASSERT_TRUE(result.ok());
  const auto before = fo4::swf::write_swf(result.file);
  std::string message;
  EXPECT_FALSE(fo4::swf::rename_frame_label(result.file, 0, 1, "start", message));
  EXPECT_NE(message.find("already exists"), std::string::npos) << message;
  EXPECT_FALSE(fo4::swf::add_frame_label(result.file, 0, 1, "loop", message));
  EXPECT_NE(message.find("already exists"), std::string::npos) << message;
  EXPECT_EQ(fo4::swf::write_swf(result.file), before);
}

TEST(SwfFrameLabels, RefusesAnUnknownTimelineAndAnUnreachedFrame) {
  auto result = fo4::swf::read_swf(label_movie());
  ASSERT_TRUE(result.ok());
  std::string message;
  std::vector<fo4::swf::SwfFrameLabel> labels;
  EXPECT_FALSE(fo4::swf::list_frame_labels(result.file, 99, labels, message));
  EXPECT_NE(message.find("not a DefineSprite"), std::string::npos) << message;
  EXPECT_FALSE(fo4::swf::add_frame_label(result.file, 0, 99, "late", message));
  EXPECT_NE(message.find("does not reach"), std::string::npos) << message;
  EXPECT_FALSE(fo4::swf::remove_frame_label(result.file, 0, 5, message));
  EXPECT_NE(message.find("out of range"), std::string::npos) << message;
}
} // namespace test_swf_label_edit

namespace test_swf_doabc_round_trip {
using swf_test::SwfBuilder;
using swf_test::wrap_body;

namespace {

std::vector<std::byte> to_bytes(const std::vector<std::uint8_t>& values) {
  std::vector<std::byte> out;
  out.reserve(values.size());
  for (const std::uint8_t value : values) {
    out.push_back(static_cast<std::byte>(value));
  }
  return out;
}

std::vector<std::byte> movie_with_tag(std::uint16_t code, std::span<const std::byte> payload) {
  SwfBuilder builder;
  builder.rect(0, 11000, 0, 8000, 15);
  builder.u16(0x0C00);
  builder.u16(1);
  builder.tag(code, payload, false);
  builder.tag(0);
  return wrap_body(builder.body, 10, false, false);
}

std::size_t abc_tag_index(const fo4::swf::SwfFile& file) {
  for (std::size_t index = 0; index < file.tags.size(); ++index) {
    if (file.tags[index].abc.has_value()) {
      return index;
    }
  }
  return file.tags.size();
}

std::vector<std::byte> rewrite_abc_tag(fo4::swf::SwfFile& file, std::size_t index,
                                       const std::vector<std::uint8_t>& serialized) {
  const fo4::swf::SwfTag& tag = file.tags[index];
  const auto header_end = static_cast<std::ptrdiff_t>(tag.abc->payload_offset);
  std::vector<std::byte> payload(tag.payload.begin(), tag.payload.begin() + header_end);
  const auto abc_bytes = to_bytes(serialized);
  payload.insert(payload.end(), abc_bytes.begin(), abc_bytes.end());
  EXPECT_TRUE(fo4::swf::replace_tag_payload(file, index, payload));
  return fo4::swf::write_swf(file);
}

}  // namespace

TEST(SwfDoAbcRoundTrip, DoAbc2KeepsItsFlagsAndNameAndRewritesByteExact) {
  const auto abc = fo4::test::build_abc();
  SwfBuilder payload;
  payload.u32(3);
  payload.text("frame 1");
  payload.bytes(to_bytes(abc));
  const auto movie = movie_with_tag(82, payload.body);

  auto result = fo4::swf::read_swf(movie);
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  const std::size_t index = abc_tag_index(result.file);
  ASSERT_LT(index, result.file.tags.size());
  ASSERT_EQ(result.file.tags[index].code, fo4::swf::tag::kDoAbc2);
  const auto& abc_info = *result.file.tags[index].abc;
  EXPECT_EQ(abc_info.flags, 3u);
  EXPECT_EQ(abc_info.name, "frame 1");
  EXPECT_EQ(abc_info.payload_offset, 12u);
  EXPECT_EQ(abc_info.payload_size, abc.size());

  fo4::abc::AbcFile parsed;
  ASSERT_EQ(fo4::abc::AbcFile::parse(abc, parsed), fo4::abc::AbcStatus::Ok);
  std::vector<std::uint8_t> serialized;
  ASSERT_EQ(parsed.serialize(serialized), fo4::abc::AbcStatus::Ok);
  EXPECT_EQ(serialized, abc);
  EXPECT_EQ(rewrite_abc_tag(result.file, index, serialized), movie);
}

TEST(SwfDoAbcRoundTrip, DoAbcCarriesRawAbcWithoutAFlagsOrNameHeader) {
  const auto abc = fo4::test::build_abc();
  const auto movie = movie_with_tag(72, to_bytes(abc));

  auto result = fo4::swf::read_swf(movie);
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  const std::size_t index = abc_tag_index(result.file);
  ASSERT_LT(index, result.file.tags.size());
  ASSERT_EQ(result.file.tags[index].code, fo4::swf::tag::kDoAbc);
  const auto& abc_info = *result.file.tags[index].abc;
  EXPECT_EQ(abc_info.flags, 0u);
  EXPECT_TRUE(abc_info.name.empty());
  EXPECT_EQ(abc_info.payload_offset, 0u);
  EXPECT_EQ(abc_info.payload_size, abc.size());

  fo4::abc::AbcFile parsed;
  ASSERT_EQ(fo4::abc::AbcFile::parse(abc, parsed), fo4::abc::AbcStatus::Ok);
  std::vector<std::uint8_t> serialized;
  ASSERT_EQ(parsed.serialize(serialized), fo4::abc::AbcStatus::Ok);
  EXPECT_EQ(rewrite_abc_tag(result.file, index, serialized), movie);
}
} // namespace test_swf_doabc_round_trip

namespace test_swf_fonts {
namespace {

std::vector<std::byte> font_payload(std::uint16_t font_id, std::uint8_t flags,
                                    std::uint16_t glyph_count,
                                    const std::vector<std::uint32_t>& offsets,
                                    const std::vector<std::uint8_t>& codes,
                                    const std::vector<std::int16_t>& advances, bool wide_codes) {
  std::vector<std::byte> payload;
  const auto push_u8 = [&payload](std::uint8_t value) {
    payload.push_back(static_cast<std::byte>(value));
  };
  const auto push_u16 = [&payload](std::uint16_t value) {
    payload.push_back(static_cast<std::byte>(value & 0xFFu));
    payload.push_back(static_cast<std::byte>((value >> 8u) & 0xFFu));
  };
  const auto push_u32 = [&payload](std::uint32_t value) {
    payload.push_back(static_cast<std::byte>(value & 0xFFu));
    payload.push_back(static_cast<std::byte>((value >> 8u) & 0xFFu));
    payload.push_back(static_cast<std::byte>((value >> 16u) & 0xFFu));
    payload.push_back(static_cast<std::byte>((value >> 24u) & 0xFFu));
  };
  const auto push_bits_rect = [&payload]() {
    payload.push_back(std::byte{0});
  };

  push_u16(font_id);
  push_u8(flags);
  push_u8(0);
  push_u8(1);
  payload.push_back(std::byte{'F'});
  push_u16(glyph_count);
  const std::size_t offset_table_start = payload.size();
  for (const std::uint32_t offset : offsets) {
    push_u32(offset);
  }
  const std::size_t code_table_relative = 40;
  push_u32(static_cast<std::uint32_t>(code_table_relative));
  while (payload.size() < offset_table_start + code_table_relative) {
    payload.push_back(std::byte{0});
  }
  for (const std::uint8_t code : codes) {
    if (wide_codes) {
      push_u16(code);
    } else {
      push_u8(code);
    }
  }
  push_u16(800);
  push_u16(200);
  push_u16(static_cast<std::uint16_t>(-50));
  for (const std::int16_t advance : advances) {
    push_u16(static_cast<std::uint16_t>(advance));
  }
  push_bits_rect();
  push_bits_rect();
  push_u16(0);
  return payload;
}

std::vector<std::byte> build_swf(std::uint16_t tag_code,
                                 const std::vector<std::byte>& tag_payload) {
  swf_test::SwfBuilder builder;
  builder.rect(0, 11000, 0, 8000, 15);
  builder.u16(0x0C00);
  builder.u16(1);
  builder.tag(tag_code, tag_payload, false);
  builder.tag(0);
  return swf_test::wrap_body(builder.body, 10, false, false);
}

}  // namespace

TEST(SwfFonts, DecodesDefineFont3LayoutAndCodes) {
  const std::vector<std::byte> payload =
      font_payload(7, 0x88u, 2, {0, 30}, {65, 66}, {10240, 5120}, true);
  const std::vector<std::byte> bytes = build_swf(fo4::swf::tag::kDefineFont3, payload);
  const fo4::swf::SwfReadResult result = fo4::swf::read_swf(bytes);
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  ASSERT_FALSE(result.file.tags.empty());
  const fo4::swf::SwfFont* font = nullptr;
  for (const fo4::swf::SwfTag& tag : result.file.tags) {
    if (tag.font.has_value()) {
      font = &*tag.font;
    }
  }
  ASSERT_NE(font, nullptr);
  EXPECT_EQ(font->font_id, 7u);
  EXPECT_EQ(font->glyph_count, 2u);
  EXPECT_EQ(font->name, "F");
  EXPECT_TRUE(font->define_font3);
  EXPECT_TRUE(font->has_layout);
  ASSERT_EQ(font->glyph_codes.size(), 2u);
  EXPECT_EQ(font->glyph_codes[0], 65u);
  EXPECT_EQ(font->glyph_codes[1], 66u);
  ASSERT_EQ(font->advances.size(), 2u);
  EXPECT_DOUBLE_EQ(font->advances[0], 0.5);
  EXPECT_DOUBLE_EQ(font->advances[1], 0.25);
  EXPECT_EQ(font->units_per_em, 20480u);
  EXPECT_EQ(font->ascent, 800u);
  EXPECT_EQ(font->leading, -50);
  ASSERT_EQ(font->glyph_offsets.size(), 2u);
  EXPECT_EQ(font->glyph_offsets[1], 30u);
}

TEST(SwfFonts, DecodesDefineFont2AdvanceUnits) {
  const std::vector<std::byte> payload =
      font_payload(9, 0x88u, 2, {0, 20}, {65, 66}, {512, 256}, false);
  const std::vector<std::byte> bytes = build_swf(fo4::swf::tag::kDefineFont2, payload);
  const fo4::swf::SwfReadResult result = fo4::swf::read_swf(bytes);
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  const fo4::swf::SwfFont* font = nullptr;
  for (const fo4::swf::SwfTag& tag : result.file.tags) {
    if (tag.font.has_value()) {
      font = &*tag.font;
    }
  }
  ASSERT_NE(font, nullptr);
  EXPECT_FALSE(font->define_font3);
  EXPECT_TRUE(font->has_layout);
  ASSERT_EQ(font->advances.size(), 2u);
  EXPECT_DOUBLE_EQ(font->advances[0], 0.5);
  EXPECT_DOUBLE_EQ(font->advances[1], 0.25);
  EXPECT_EQ(font->units_per_em, 1024u);
}
} // namespace test_swf_fonts
