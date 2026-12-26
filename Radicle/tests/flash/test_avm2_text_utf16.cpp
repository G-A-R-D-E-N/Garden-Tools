#include <gtest/gtest.h>
#include <fo4/avm2/value.hpp>
#include <fo4/avm2/events.hpp>
#include <fo4/avm2/runtime.hpp>
#include <fo4/avm2/display.hpp>
#include "avm2_test_support.hpp"
#include <cstdint>
#include <memory>
#include <string>
#include <tuple>

namespace test_avm2_text {
namespace {

namespace abc = fo4::abc;

using fo4::avm2::ExecutionResult;
using fo4::avm2::FontGlyph;
using fo4::avm2::FontRegistry;
using fo4::avm2::FontResource;
using fo4::avm2::Interpreter;
using fo4::avm2::Runtime;
using fo4::avm2::TextFormatData;
using fo4::avm2::TextFieldObject;

FontRegistry test_fonts() {
  FontRegistry registry;
  FontResource font;
  font.character_id = 5;
  font.name = "Test";
  font.has_layout = true;
  font.glyphs.push_back(FontGlyph{0, 'A', 0.5});
  font.glyphs.push_back(FontGlyph{1, 'B', 0.25});
  registry.add(font);
  return registry;
}

ExecutionResult run_script(avm2_test::ScriptBuilder& script, avm2_test::CodeBuilder& code,
                           std::uint32_t local_count = 1) {
  const std::uint32_t method = script.method("init", code.bytes(), local_count);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  if (!runtime.add_file(file).ok() || !runtime.link().ok()) {
    ExecutionResult failure;
    failure.status = fo4::avm2::InterpreterStatus::TypeError;
    failure.message = "runtime did not link";
    return failure;
  }
  Interpreter interpreter(runtime);
  return interpreter.run_script(0);
}

TEST(Avm2Text, LaysOutGlyphsFromAnEmbeddedFont) {
  FontRegistry registry = test_fonts();
  auto field = std::make_shared<TextFieldObject>(nullptr, &registry);
  TextFormatData format;
  format.font_name = "Test";
  format.size = 20.0;
  field->set_format(format);
  field->set_text("AB");
  ASSERT_EQ(field->line_count(), 1u);
  ASSERT_EQ(field->runs().size(), 1u);
  const auto& run = field->runs()[0];
  ASSERT_EQ(run.glyphs.size(), 2u);
  EXPECT_EQ(run.glyphs[0].glyph_id, 0);
  EXPECT_EQ(run.glyphs[1].glyph_id, 1);
  EXPECT_DOUBLE_EQ(run.glyphs[0].advance, 10.0);
  EXPECT_DOUBLE_EQ(run.glyphs[1].advance, 5.0);
  EXPECT_DOUBLE_EQ(run.glyphs[1].x, 10.0);
  EXPECT_DOUBLE_EQ(field->text_width(), 15.0);
  EXPECT_DOUBLE_EQ(field->text_height(), 24.0);
}

TEST(Avm2Text, AlignsEachLineAndItsGlyphsWithinMargins) {
  FontRegistry registry = test_fonts();
  TextFieldObject field(nullptr, &registry);
  field.set_width(100.0);
  TextFormatData format;
  format.font_name = "Test";
  format.size = 20.0;
  format.left_margin = 10.0;
  format.right_margin = 20.0;
  field.set_text("AB\nA");
  for (const auto& [alignment, first, second] :
       {std::tuple{"left", 10.0, 10.0}, std::tuple{"center", 37.5, 40.0},
        std::tuple{"right", 65.0, 70.0}}) {
    format.align = alignment;
    field.set_format(format);
    ASSERT_EQ(field.runs().size(), 2u);
    EXPECT_DOUBLE_EQ(field.runs()[0].x, first);
    EXPECT_DOUBLE_EQ(field.runs()[0].glyphs[0].x, first);
    EXPECT_DOUBLE_EQ(field.runs()[1].x, second);
    EXPECT_DOUBLE_EQ(field.runs()[1].glyphs[0].x, second);
    EXPECT_DOUBLE_EQ(field.text_width(), 15.0);
  }
  field.set_width(20.0);
  field.relayout();
  EXPECT_DOUBLE_EQ(field.runs()[0].x, 10.0);
}

TEST(Avm2Text, LineBreakStartsASecondRun) {
  FontRegistry registry = test_fonts();
  auto field = std::make_shared<TextFieldObject>(nullptr, &registry);
  TextFormatData format;
  format.font_name = "Test";
  format.size = 10.0;
  field->set_format(format);
  field->set_text("A\nB");
  EXPECT_EQ(field->line_count(), 2u);
  ASSERT_EQ(field->runs().size(), 2u);
  EXPECT_DOUBLE_EQ(field->runs()[1].y, 12.0);
  EXPECT_EQ(field->line_text(1), "B");
  EXPECT_DOUBLE_EQ(field->text_height(), 24.0);
}

TEST(Avm2Text, HtmlTextStripsTagsAndDecodesEntities) {
  FontRegistry registry = test_fonts();
  auto field = std::make_shared<TextFieldObject>(nullptr, &registry);
  field->set_html_text("<b>A</b>&amp;B");
  EXPECT_EQ(field->text(), "A&B");
  EXPECT_EQ(field->line_count(), 1u);
}

TEST(Avm2Text, TextFormatInstanceRoundTripsTheData) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  code.returnvoid();
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  const ExecutionResult boot = interpreter.run_script(0);
  ASSERT_TRUE(boot.ok());

  TextFormatData format;
  format.font_name = "Test";
  format.size = 18.0;
  format.color = 0xFF112233u;
  format.bold = true;
  format.align = "center";
  const fo4::avm2::Value value = fo4::avm2::make_text_format_instance(interpreter, format);
  ASSERT_TRUE(value.is_object());
  const TextFormatData read = fo4::avm2::read_text_format_instance(value);
  EXPECT_EQ(read.font_name, "Test");
  EXPECT_DOUBLE_EQ(read.size, 18.0);
  EXPECT_EQ(read.color, 0xFF112233u);
  EXPECT_TRUE(read.bold);
  EXPECT_EQ(read.align, "center");
}

TEST(Avm2Text, ScriptCanSetTheTextAndReadMeasuredWidth) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t text_field = script.multiname("TextField", "flash.text");
  const std::uint32_t text_name = script.multiname("text");
  const std::uint32_t width_name = script.multiname("textWidth");
  const std::uint32_t lines_name = script.multiname("numLines");
  code.getlex(text_field);
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.pushstring(script.string_of("AB"));
  code.setproperty(text_name);
  code.getlocal(1);
  code.getproperty(width_name);
  code.getlocal(1);
  code.getproperty(lines_name);
  code.add();
  code.returnvalue();
  const ExecutionResult result = run_script(script, code, 2);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_EQ(result.value.as_number(), 13.0);
}

TEST(Avm2Text, AppendTextAndGetLineTextWorkThroughNatives) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t text_field = script.multiname("TextField", "flash.text");
  const std::uint32_t text_name = script.multiname("text");
  const std::uint32_t append = script.multiname("appendText");
  const std::uint32_t get_line = script.multiname("getLineText");
  code.getlex(text_field);
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.pushstring(script.string_of("AB"));
  code.setproperty(text_name);
  code.getlocal(1);
  code.pushstring(script.string_of("CD"));
  code.callproperty(append, 1);
  code.pop();
  code.getlocal(1);
  code.pushbyte(0);
  code.callproperty(get_line, 1);
  code.returnvalue();
  const ExecutionResult result = run_script(script, code, 2);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "ABCD");
}

FontRegistry wrap_fonts() {
  FontRegistry registry;
  FontResource font;
  font.character_id = 6;
  font.glyphs.push_back(FontGlyph{0, 'A', 0.5});
  font.glyphs.push_back(FontGlyph{1, ' ', 0.25});
  font.glyphs.push_back(FontGlyph{2, 0xE9u, 0.25});
  registry.add(font);
  return registry;
}

TEST(Avm2Text, WordWrapBreaksAfterTheLastSpaceThatFits) {
  FontRegistry registry = wrap_fonts();
  auto field = std::make_shared<TextFieldObject>(nullptr, &registry);
  TextFormatData format;
  format.font_id = 6;
  format.size = 20.0;
  field->set_format(format);
  field->set_width(25.0);
  field->set_word_wrap(true);
  field->set_text("AA AA");
  ASSERT_EQ(field->runs().size(), 2u);
  EXPECT_EQ(field->line_text(0), "AA ");
  EXPECT_EQ(field->line_text(1), "AA");
  EXPECT_EQ(field->line_count(), 2u);
  EXPECT_DOUBLE_EQ(field->runs()[1].glyphs[1].x, 10.0);
  EXPECT_DOUBLE_EQ(field->text_width(), 25.0);
  EXPECT_DOUBLE_EQ(field->text_height(), 48.0);
}

TEST(Avm2Text, WordWrapBreaksInsideAWordWhenNoSpaceFits) {
  FontRegistry registry = wrap_fonts();
  auto field = std::make_shared<TextFieldObject>(nullptr, &registry);
  TextFormatData format;
  format.font_id = 6;
  format.size = 20.0;
  field->set_format(format);
  field->set_width(25.0);
  field->set_text("AAAA");
  EXPECT_EQ(field->runs().size(), 1u);
  field->set_word_wrap(true);
  ASSERT_EQ(field->runs().size(), 2u);
  EXPECT_EQ(field->line_text(0), "AA");
  EXPECT_EQ(field->line_text(1), "AA");
  field->set_word_wrap(false);
  EXPECT_EQ(field->runs().size(), 1u);
  EXPECT_DOUBLE_EQ(field->text_width(), 40.0);
}

TEST(Avm2Text, TextIsLaidOutInUtf16CodeUnits) {
  FontRegistry registry = wrap_fonts();
  auto field = std::make_shared<TextFieldObject>(nullptr, &registry);
  TextFormatData format;
  format.font_id = 6;
  format.size = 20.0;
  field->set_format(format);
  const std::string text = "\xC3\xA9\xF0\x9F\x98\x80";
  field->set_text(text);
  ASSERT_EQ(field->runs().size(), 1u);
  const auto& glyphs = field->runs()[0].glyphs;
  ASSERT_EQ(glyphs.size(), 3u);
  EXPECT_EQ(glyphs[0].code, 0xE9u);
  EXPECT_DOUBLE_EQ(glyphs[0].advance, 5.0);
  EXPECT_EQ(glyphs[1].code, 0xD83Du);
  EXPECT_EQ(glyphs[2].code, 0xDE00u);
  EXPECT_DOUBLE_EQ(field->text_width(), 25.0);
  EXPECT_EQ(field->line_text(0), text);
  EXPECT_EQ(fo4::avm2::utf8_from_utf16(fo4::avm2::utf16_from_utf8(text)), text);
}

TEST(Avm2Text, OwnerZeroReadsTheEarliestRegisteredLayoutFontAcrossOwners) {
  FontRegistry registry;
  FontResource first;
  first.character_id = 1;
  first.owner = 5;
  first.has_layout = true;
  first.glyphs.push_back(FontGlyph{0, 'A', 0.5});
  FontResource second = first;
  second.owner = 6;
  registry.add(first);
  registry.add(second);
  ASSERT_NE(registry.first_with_layout(0), nullptr);
  EXPECT_EQ(registry.first_with_layout(0)->owner, 5u);
  EXPECT_EQ(registry.first_with_layout(6)->owner, 6u);
  registry.remove_owner(5);
  EXPECT_EQ(registry.size(), 1u);
  EXPECT_EQ(registry.find(5, 1), nullptr);
  ASSERT_NE(registry.first_with_layout(0), nullptr);
  EXPECT_EQ(registry.first_with_layout(0)->owner, 6u);
}

TEST(Avm2Text, GetCharBoundariesDoesNotUnderflowOnLineBreakSeparator) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t text_field = script.multiname("TextField", "flash.text");
  const std::uint32_t text_name = script.multiname("text");
  const std::uint32_t get_bounds = script.multiname("getCharBoundaries");
  const std::uint32_t width_name = script.multiname("width");
  code.getlex(text_field);
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.pushstring(script.string_of("AB\nAB"));
  code.setproperty(text_name);
  code.getlocal(1);
  code.pushbyte(2);
  code.callproperty(get_bounds, 1);
  code.getproperty(width_name);
  code.getlocal(1);
  code.pushbyte(3);
  code.callproperty(get_bounds, 1);
  code.getproperty(width_name);
  code.add();
  code.returnvalue();
  const ExecutionResult result = run_script(script, code, 2);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_GT(result.value.as_number(), 0.0);
}

TEST(Avm2Text, AutoSizeFitsTheBoxToTheTextAndAnchorsTheNamedEdge) {
  FontRegistry registry = test_fonts();
  TextFormatData format;
  format.font_name = "Test";
  format.size = 20.0;
  for (const auto& [mode, expected_x] :
       {std::tuple{fo4::avm2::TextFieldAutoSize::left, 50.0},
        std::tuple{fo4::avm2::TextFieldAutoSize::center, 140.5},
        std::tuple{fo4::avm2::TextFieldAutoSize::right, 231.0}}) {
    TextFieldObject field(nullptr, &registry);
    field.set_x(50.0);
    field.set_width(200.0);
    field.set_height(100.0);
    field.set_format(format);
    field.set_text("AB");
    field.set_auto_size(mode);
    EXPECT_DOUBLE_EQ(field.width(), 19.0);
    EXPECT_DOUBLE_EQ(field.height(), 28.0);
    EXPECT_DOUBLE_EQ(field.x(), expected_x);
  }
}

TEST(Avm2Text, AutoSizeWithWordWrapKeepsTheWidth) {
  FontRegistry registry = test_fonts();
  TextFieldObject field(nullptr, &registry);
  field.set_width(200.0);
  field.set_word_wrap(true);
  field.set_text("AB");
  field.set_auto_size(fo4::avm2::TextFieldAutoSize::left);
  EXPECT_DOUBLE_EQ(field.width(), 200.0);
  EXPECT_DOUBLE_EQ(field.height(), field.text_height() + 4.0);
}

TEST(Avm2Text, SetTextFormatOnlyChangesTheFieldsTheFormatSets) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t text_field = script.multiname("TextField", "flash.text");
  const std::uint32_t text_format = script.multiname("TextFormat", "flash.text");
  const std::uint32_t set_format = script.multiname("setTextFormat");
  code.getlex(text_field);
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.getlex(text_format);
  code.pushnull();
  code.pushbyte(30);
  code.construct(2);
  code.callpropvoid(set_format, 1);
  code.getlocal(1);
  code.getlex(text_format);
  code.pushstring(script.string_of("Other"));
  code.construct(1);
  code.callpropvoid(set_format, 1);
  code.getlocal(1);
  code.callproperty(script.multiname("getTextFormat"), 0);
  code.getproperty(script.multiname("size"));
  code.returnvalue();
  const ExecutionResult result = run_script(script, code, 2);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_EQ(result.value.as_number(), 30.0);
}

TEST(Avm2Text, ImportedFontLendsAdvancesByExportNameButKeepsCodesAndFontZero) {
  // Detects: a $ library font laid out at the half-em fallback, or reported by glyph index and id so the host cannot read the codes back; ids and codes must stay as before.
  FontRegistry registry;
  FontResource font;
  font.character_id = 4;
  font.name = "Controller  Buttons inverted";
  font.has_layout = true;
  font.imported = true;
  font.export_name = "$Controller_Buttons_inverted";
  font.glyphs.push_back(FontGlyph{0, 'A', 1.25});
  registry.add(font);
  auto field = std::make_shared<TextFieldObject>(nullptr, &registry);
  TextFormatData format;
  format.font_name = "$Controller_buttons_inverted";
  format.size = 20.0;
  field->set_format(format);
  field->set_text("A");
  ASSERT_EQ(field->runs().size(), 1u);
  const auto& run = field->runs()[0];
  ASSERT_EQ(run.glyphs.size(), 1u);
  EXPECT_EQ(run.font_id, 0);
  EXPECT_EQ(run.glyphs[0].glyph_id, std::uint16_t{'A'});
  EXPECT_DOUBLE_EQ(field->text_width(), 25.0);
  format.font_name = "Unknown";
  field->set_format(format);
  EXPECT_DOUBLE_EQ(field->text_width(), 10.0);
}

}  // namespace
} // namespace test_avm2_text

namespace test_avm2_string_utf16 {
namespace {

namespace abc = fo4::abc;

using fo4::avm2::ExecutionResult;
using fo4::avm2::Interpreter;
using fo4::avm2::InterpreterStatus;
using fo4::avm2::Runtime;
using fo4::avm2::Value;

const std::string kSmile = "\xF0\x9F\x98\x80";
const std::string kLoneHigh = "\xED\xA0\xBD";
const std::string kLoneLow = "\xED\xB8\x80";

ExecutionResult run_initializer(avm2_test::ScriptBuilder& script, avm2_test::CodeBuilder& code) {
  const std::uint32_t method = script.method("init", code.bytes(), 1);
  abc::AbcFile file = script.finish(method);
  Runtime runtime;
  if (!runtime.add_file(file).ok() || !runtime.link().ok()) {
    ExecutionResult failure;
    failure.status = InterpreterStatus::TypeError;
    failure.message = "runtime did not link";
    return failure;
  }
  Interpreter interpreter(runtime);
  return interpreter.run_script(0);
}

TEST(Avm2StringUtf16, ConvertsNonBmpTextToSurrogatePairsAndBack) {
  EXPECT_EQ(fo4::avm2::utf16_from_utf8(kSmile), u"\xD83D\xDE00");
  EXPECT_EQ(fo4::avm2::utf8_from_utf16(u"\xD83D\xDE00"), kSmile);
  EXPECT_EQ(fo4::avm2::utf8_from_utf16(u"\xD83D"), kLoneHigh);
  EXPECT_EQ(fo4::avm2::utf16_from_utf8(kLoneLow), u"\xDE00");
}

TEST(Avm2StringUtf16, ValueStringMergesAdjacentSurrogateHalves) {
  EXPECT_EQ(Value::string(kLoneHigh + kLoneLow).as_string(), kSmile);
  EXPECT_EQ(Value::string(kLoneHigh).as_string(), kLoneHigh);
  EXPECT_EQ(Value::string(std::string("\xED\x9F\xBF") + "A").as_string(),
            std::string("\xED\x9F\xBF") + "A");
}

TEST(Avm2StringUtf16, LengthCountsCodeUnitsOfNonBmpText) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t length = script.multiname("length");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("a" + kSmile));
  code.getproperty(length);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_DOUBLE_EQ(result.value.as_number(), 3.0);
}

TEST(Avm2StringUtf16, IndexedAccessReadsOneCodeUnit) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t index = script.multiname("2");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("a" + kSmile));
  code.getproperty(index);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), kLoneLow);
}

TEST(Avm2StringUtf16, CharCodeAtReturnsSurrogateCodeUnits) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t char_code_at = script.multiname("charCodeAt");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("a" + kSmile));
  code.pushint(script.add_int(2));
  code.callproperty(char_code_at, 1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_DOUBLE_EQ(result.value.as_number(), 56832.0);
}

TEST(Avm2StringUtf16, CharAtReturnsOneCodeUnit) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t char_at = script.multiname("charAt");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("a" + kSmile));
  code.pushbyte(1);
  code.callproperty(char_at, 1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), kLoneHigh);
}

TEST(Avm2StringUtf16, IndexOfCountsCodeUnits) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t index_of = script.multiname("indexOf");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("a" + kSmile + "b"));
  code.pushstring(script.string_of("b"));
  code.callproperty(index_of, 1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 3);
}

TEST(Avm2StringUtf16, SubstringUsesCodeUnitBounds) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t substring = script.multiname("substring");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("a" + kSmile + "b"));
  code.pushbyte(1);
  code.pushbyte(3);
  code.callproperty(substring, 2);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), kSmile);
}

TEST(Avm2StringUtf16, FromCharCodeCombinesSurrogatePair) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t string_class = script.multiname("String");
  const std::uint32_t from_char_code = script.multiname("fromCharCode");
  avm2_test::CodeBuilder code;
  code.getlex(string_class);
  code.pushint(script.add_int(0xD83D));
  code.pushint(script.add_int(0xDE00));
  code.callproperty(from_char_code, 2);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), kSmile);
}

TEST(Avm2StringUtf16, FromCharCodeKeepsAnUnpairedSurrogate) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t string_class = script.multiname("String");
  const std::uint32_t from_char_code = script.multiname("fromCharCode");
  avm2_test::CodeBuilder code;
  code.getlex(string_class);
  code.pushint(script.add_int(0xD83D));
  code.callproperty(from_char_code, 1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), kLoneHigh);
}

TEST(Avm2StringUtf16, IndexOfClampsANegativeStartToZero) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t index_of = script.multiname("indexOf");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("a" + kSmile + "b"));
  code.pushstring(script.string_of(kSmile));
  code.pushint(script.add_int(-1));
  code.callproperty(index_of, 2);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 1);
}

TEST(Avm2StringUtf16, IndexOfDoesNotMatchAPairStartingInsideIt) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t index_of = script.multiname("indexOf");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("a" + kSmile + "b"));
  code.pushstring(script.string_of(kSmile));
  code.pushbyte(2);
  code.callproperty(index_of, 2);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), -1);
}

TEST(Avm2StringUtf16, LastIndexOfSearchesBackFromTheStartCodeUnit) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t last_index_of = script.multiname("lastIndexOf");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("a" + kSmile + "b" + kSmile + "b"));
  code.pushstring(script.string_of("b"));
  code.pushbyte(5);
  code.callproperty(last_index_of, 2);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 3);
}

TEST(Avm2StringUtf16, LastIndexOfFindsAPairThatStartsAtOrBeforeTheStart) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t last_index_of = script.multiname("lastIndexOf");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("a" + kSmile + "b" + kSmile + "b"));
  code.pushstring(script.string_of(kSmile));
  code.pushbyte(2);
  code.callproperty(last_index_of, 2);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_int32());
  EXPECT_EQ(result.value.as_int32(), 1);
}

TEST(Avm2StringUtf16, SubstrCountsCodeUnitsFromANegativeStart) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t substr = script.multiname("substr");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("a" + kSmile + "b"));
  code.pushbyte(1);
  code.pushbyte(2);
  code.callproperty(substr, 2);
  code.pushstring(script.string_of("a" + kSmile + "b"));
  code.pushint(script.add_int(-1));
  code.callproperty(substr, 1);
  code.add();
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), kSmile + "b");
}

TEST(Avm2StringUtf16, SliceAcceptsNegativeBoundsInCodeUnits) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t slice = script.multiname("slice");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("a" + kSmile + "b"));
  code.pushbyte(1);
  code.pushint(script.add_int(-1));
  code.callproperty(slice, 2);
  code.pushstring(script.string_of("a" + kSmile + "b"));
  code.pushint(script.add_int(-1));
  code.callproperty(slice, 1);
  code.add();
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), kSmile + "b");
}

TEST(Avm2StringUtf16, SplitByAPairSeparatorKeepsThePairWhole) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t split = script.multiname("split");
  const std::uint32_t join = script.multiname("join");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of("a" + kSmile + "b" + kSmile + "c"));
  code.pushstring(script.string_of(kSmile));
  code.callproperty(split, 1);
  code.pushstring(script.string_of("|"));
  code.callproperty(join, 1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "a|b|c");
}

TEST(Avm2StringUtf16, SplitWithAnEmptySeparatorSplitsAPairIntoItsHalves) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t split = script.multiname("split");
  const std::uint32_t join = script.multiname("join");
  avm2_test::CodeBuilder code;
  code.pushstring(script.string_of(kSmile));
  code.pushstring(script.string_of(""));
  code.callproperty(split, 1);
  code.pushstring(script.string_of("|"));
  code.callproperty(join, 1);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), kLoneHigh + "|" + kLoneLow);
}

TEST(Avm2StringUtf16, FromCharCodeKeepsOnlyTheLowSixteenBits) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t string_class = script.multiname("String");
  const std::uint32_t from_char_code = script.multiname("fromCharCode");
  avm2_test::CodeBuilder code;
  code.getlex(string_class);
  code.pushint(script.add_int(0x1D83D));
  code.pushint(script.add_int(0xDE00));
  code.callproperty(from_char_code, 2);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), kSmile);
}

TEST(Avm2StringUtf16, FromCharCodeWithNoArgumentsIsEmpty) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t string_class = script.multiname("String");
  const std::uint32_t from_char_code = script.multiname("fromCharCode");
  avm2_test::CodeBuilder code;
  code.getlex(string_class);
  code.callproperty(from_char_code, 0);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "");
}

TEST(Avm2StringUtf16, FromCharCodeJoinsAHighHalfWithALaterLowHalf) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t string_class = script.multiname("String");
  const std::uint32_t from_char_code = script.multiname("fromCharCode");
  avm2_test::CodeBuilder code;
  code.getlex(string_class);
  code.pushint(script.add_int(0x61));
  code.pushint(script.add_int(0xD83D));
  code.pushint(script.add_int(0xDE00));
  code.callproperty(from_char_code, 3);
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "a" + kSmile);
}

TEST(Avm2StringUtf16, ConcatenatedSurrogateHalvesEqualTheCharacter) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t char_at = script.multiname("charAt");
  avm2_test::CodeBuilder code;
  const std::uint32_t text = script.string_of(kSmile);
  code.pushstring(text);
  code.pushbyte(0);
  code.callproperty(char_at, 1);
  code.pushstring(text);
  code.pushbyte(1);
  code.callproperty(char_at, 1);
  code.add();
  code.pushstring(text);
  code.strictequals();
  code.returnvalue();
  const ExecutionResult result = run_initializer(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_TRUE(fo4::avm2::to_boolean(result.value));
}

}  // namespace
} // namespace test_avm2_string_utf16
