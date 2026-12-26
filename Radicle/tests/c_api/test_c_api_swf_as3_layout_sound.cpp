#include "c_api_test_common.hpp"
#include "abc_test_support.hpp"
#include "fo4/abc/abc.hpp"
#include "fo4/abc/decompile.hpp"
#include "fo4/c_api_swf.h"
#include "fo4/c_api_swf_as3.h"
#include "fo4/swf/swf.hpp"
#include "swf_movie_builder.hpp"
#include <initializer_list>

namespace part_test_c_api_swf_as3 {
namespace {

using fo4::abc::AbcFile;
using fo4::test::CodeBuilder;
using fo4::test::decompile_fixture_file;
using swf_test::SwfBuilder;

const char* const kFullClass =
    "class Test extends Object implements click {\n"
    "  function Test() {\n"
    "  }\n"
    "  function onClick(click:void = 7):void {\n"
    "    addEventListener.addEventListener(\"click\", handler);\n"
    "  }\n"
    "  var counter:void;\n"
    "  const counter:void = 7;\n"
    "  /* class Inner -> Test */\n"
    "  function helper():void {\n"
    "  }\n"
    "}\n"
    "\n";

const char* const kClassCs =
    "public class Test : click {\n"
    "  public Test() {\n"
    "  }\n"
    "  public virtual void onClick(void click = 7) {\n"
    "    AddEventListener.AddEventListener(\"click\", handler);\n"
    "  }\n"
    "  public void counter;\n"
    "  public readonly void counter = 7;\n"
    "  /* class Inner -> Test */\n"
    "  public virtual void helper() {\n"
    "  }\n"
    "}\n";

struct SwfDeleter {
  void operator()(radicle_swf* swf) const { radicle_swf_destroy(swf); }
};

struct As3Deleter {
  void operator()(radicle_swf_as3* as3) const { radicle_swf_as3_destroy(as3); }
};

using SwfHandle = std::unique_ptr<radicle_swf, SwfDeleter>;
using As3Handle = std::unique_ptr<radicle_swf_as3, As3Deleter>;

AbcFile class_file() {
  AbcFile file = decompile_fixture_file(CodeBuilder{}.op(fo4::test::kOpReturnVoid).bytes());
  file.instances[0].flags = 0x01;
  file.bodies[2].exceptions.clear();
  return file;
}

std::vector<std::byte> movie_with_abc(const std::vector<std::uint8_t>& abc) {
  SwfBuilder payload;
  payload.u32(0);
  payload.text("as3");
  payload.bytes(std::span<const std::byte>(reinterpret_cast<const std::byte*>(abc.data()), abc.size()));
  SwfBuilder body;
  body.rect(0, 200, 0, 100, 9);
  body.u16(24u * 256u);
  body.u16(1);
  body.tag(fo4::swf::tag::kDoAbc2, payload.body, true);
  body.tag(fo4::swf::tag::kEnd);
  return swf_test::wrap_body(body.body, 10, false, false);
}

std::vector<std::byte> movie_with(const AbcFile& file) {
  std::vector<std::uint8_t> abc;
  EXPECT_EQ(file.serialize(abc), fo4::abc::AbcStatus::Ok);
  return movie_with_abc(abc);
}

SwfHandle open(const std::vector<std::byte>& bytes) {
  radicle_swf* raw = nullptr;
  EXPECT_EQ(radicle_swf_open_bytes(reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size(), &raw),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  return SwfHandle(raw);
}

As3Handle decompile(const radicle_swf* swf) {
  radicle_swf_as3* raw = nullptr;
  EXPECT_EQ(radicle_swf_abc_decompile_ex(swf, 0, RADICLE_SWF_AS3_LANGUAGE_AS3, RADICLE_SWF_AS3_SCOPE_FILE, 0, &raw), RADICLE_STATUS_OK) << radicle_last_error();
  return As3Handle(raw);
}

As3Handle decompile_ex(const radicle_swf* swf, radicle_swf_as3_language language, radicle_swf_as3_scope scope,
                       std::uint32_t index) {
  radicle_swf_as3* raw = nullptr;
  EXPECT_EQ(radicle_swf_abc_decompile_ex(swf, 0, language, scope, index, &raw), RADICLE_STATUS_OK)
      << radicle_last_error();
  return As3Handle(raw);
}

std::string text_of(const radicle_swf_as3* as3) {
  const char* text = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_swf_as3_text(as3, &text, &size), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_NE(text, nullptr);
  return text == nullptr ? std::string() : std::string(text, size);
}

}  // namespace

TEST(CApiSwfAs3, DecompilesABlockToItsTextHashAndCounts) {
  SwfHandle swf = open(movie_with(class_file()));
  ASSERT_NE(swf, nullptr);
  As3Handle as3 = decompile(swf.get());
  ASSERT_NE(as3, nullptr);

  radicle_swf_as3_info info{};
  ASSERT_EQ(radicle_swf_as3_get_info(as3.get(), &info), RADICLE_STATUS_OK) << radicle_last_error();
  const std::string expected = kFullClass;
  EXPECT_EQ(info.text_size, expected.size());
  EXPECT_EQ(info.hash, fo4::abc::as3_text_hash(expected));
  EXPECT_EQ(info.class_count, 1u);
  EXPECT_EQ(info.function_count, 4u);
  EXPECT_EQ(info.refused_count, 0u);

  const char* text = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_swf_as3_text(as3.get(), &text, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(std::string(text, size), expected);
  EXPECT_EQ(text[size], '\0');
}

TEST(CApiSwfAs3, MatchesTheInMemoryWriterAndIsDeterministic) {
  const AbcFile file = class_file();
  const fo4::abc::AbcAs3Output direct = fo4::abc::write_as3(file);
  SwfHandle swf = open(movie_with(file));
  ASSERT_NE(swf, nullptr);
  As3Handle first = decompile(swf.get());
  As3Handle second = decompile(swf.get());
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);
  EXPECT_EQ(text_of(first.get()), direct.text);
  EXPECT_EQ(text_of(second.get()), direct.text);
  radicle_swf_as3_info one{};
  radicle_swf_as3_info two{};
  ASSERT_EQ(radicle_swf_as3_get_info(first.get(), &one), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_swf_as3_get_info(second.get(), &two), RADICLE_STATUS_OK);
  EXPECT_EQ(one.hash, direct.hash);
  EXPECT_EQ(two.hash, direct.hash);
}

TEST(CApiSwfAs3, ListsARefusedMethodAndKeepsItsSignature) {
  AbcFile file = class_file();
  file.bodies[1].code = CodeBuilder{}
                            .op_u30(0x40, 1)
                            .op(fo4::test::kOpPop)
                            .op(fo4::test::kOpReturnVoid)
                            .bytes();
  SwfHandle swf = open(movie_with(file));
  ASSERT_NE(swf, nullptr);
  As3Handle as3 = decompile(swf.get());
  ASSERT_NE(as3, nullptr);

  radicle_swf_as3_info info{};
  ASSERT_EQ(radicle_swf_as3_get_info(as3.get(), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.refused_count, 1u);
  EXPECT_EQ(info.function_count, 4u);
  EXPECT_NE(text_of(as3.get()).find("  function onClick(click:void = 7):void {\n    /* refused: UnsupportedOpcode at offset 0: "),
            std::string::npos);

  radicle_swf_as3_issue issue{};
  ASSERT_EQ(radicle_swf_as3_issue_at(as3.get(), 0, &issue), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(issue.status, static_cast<std::uint8_t>(fo4::abc::AbcDecompileStatus::UnsupportedOpcode));
  EXPECT_STREQ(issue.status_name, "UnsupportedOpcode");
  EXPECT_EQ(issue.method, 1u);
  EXPECT_EQ(issue.offset, 0u);
  ASSERT_NE(issue.message, nullptr);
  EXPECT_GT(std::strlen(issue.message), 0u);

  radicle_swf_as3_issue past{};
  EXPECT_EQ(radicle_swf_as3_issue_at(as3.get(), 1, &past), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(past.status_name, nullptr);
}

TEST(CApiSwfAs3, OutlivesTheMovieItWasBuiltFrom) {
  SwfHandle swf = open(movie_with(class_file()));
  ASSERT_NE(swf, nullptr);
  As3Handle as3 = decompile(swf.get());
  ASSERT_NE(as3, nullptr);
  swf.reset();
  EXPECT_EQ(text_of(as3.get()), kFullClass);
}

TEST(CApiSwfAs3, RefusesMissingArgumentsAnIndexPastTheBlocksAndAnUnparsedBlock) {
  SwfHandle swf = open(movie_with(class_file()));
  ASSERT_NE(swf, nullptr);
  radicle_swf_as3* out = nullptr;
  EXPECT_EQ(radicle_swf_abc_decompile_ex(nullptr, 0, RADICLE_SWF_AS3_LANGUAGE_AS3, RADICLE_SWF_AS3_SCOPE_FILE, 0, &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_swf_abc_decompile_ex(swf.get(), 0, RADICLE_SWF_AS3_LANGUAGE_AS3, RADICLE_SWF_AS3_SCOPE_FILE, 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_swf_abc_decompile_ex(swf.get(), radicle_swf_abc_count(swf.get()), RADICLE_SWF_AS3_LANGUAGE_AS3, RADICLE_SWF_AS3_SCOPE_FILE, 0, &out),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out, nullptr);

  radicle_swf_as3_info info{};
  EXPECT_EQ(radicle_swf_as3_get_info(nullptr, &info), RADICLE_STATUS_INVALID_ARGUMENT);
  const char* text = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_swf_as3_text(nullptr, &text, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_swf_as3_destroy(nullptr);

  SwfHandle broken = open(movie_with_abc({0x01, 0x02, 0x03}));
  ASSERT_NE(broken, nullptr);
  ASSERT_EQ(radicle_swf_abc_count(broken.get()), 1u);
  EXPECT_EQ(radicle_swf_abc_decompile_ex(broken.get(), 0, RADICLE_SWF_AS3_LANGUAGE_AS3, RADICLE_SWF_AS3_SCOPE_FILE, 0, &out), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(out, nullptr);
}

TEST(CApiSwfAs3, DecompilesToCSharpAndMatchesTheInMemoryWriter) {
  const AbcFile file = class_file();
  SwfHandle swf = open(movie_with(file));
  ASSERT_NE(swf, nullptr);
  As3Handle as3 = decompile_ex(swf.get(), RADICLE_SWF_AS3_LANGUAGE_CSHARP, RADICLE_SWF_AS3_SCOPE_FILE, 0);
  ASSERT_NE(as3, nullptr);
  EXPECT_EQ(text_of(as3.get()), std::string(kClassCs) + "\n");
  const fo4::abc::AbcCsOutput direct = fo4::abc::write_cs(file);
  radicle_swf_as3_info info{};
  ASSERT_EQ(radicle_swf_as3_get_info(as3.get(), &info), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(info.hash, direct.hash);
  EXPECT_EQ(info.function_count, 4u);
  EXPECT_EQ(info.class_count, 1u);
  EXPECT_EQ(info.refused_count, 0u);

  As3Handle as3_ex = decompile_ex(swf.get(), RADICLE_SWF_AS3_LANGUAGE_AS3, RADICLE_SWF_AS3_SCOPE_FILE, 0);
  As3Handle plain = decompile(swf.get());
  ASSERT_NE(as3_ex, nullptr);
  ASSERT_NE(plain, nullptr);
  EXPECT_EQ(text_of(as3_ex.get()), text_of(plain.get()));
}

TEST(CApiSwfAs3, DecompilesOneClassOrOneMethodInEitherLanguage) {
  SwfHandle swf = open(movie_with(class_file()));
  ASSERT_NE(swf, nullptr);
  As3Handle cs_class = decompile_ex(swf.get(), RADICLE_SWF_AS3_LANGUAGE_CSHARP, RADICLE_SWF_AS3_SCOPE_CLASS, 0);
  ASSERT_NE(cs_class, nullptr);
  EXPECT_EQ(text_of(cs_class.get()), kClassCs);

  As3Handle as3_class = decompile_ex(swf.get(), RADICLE_SWF_AS3_LANGUAGE_AS3, RADICLE_SWF_AS3_SCOPE_CLASS, 0);
  ASSERT_NE(as3_class, nullptr);
  const std::string whole = kFullClass;
  EXPECT_EQ(text_of(as3_class.get()), whole.substr(0, whole.size() - 1));

  As3Handle cs_method = decompile_ex(swf.get(), RADICLE_SWF_AS3_LANGUAGE_CSHARP, RADICLE_SWF_AS3_SCOPE_METHOD, 2);
  ASSERT_NE(cs_method, nullptr);
  EXPECT_EQ(text_of(cs_method.get()), "public virtual void helper() {\n}\n");
  radicle_swf_as3_info info{};
  ASSERT_EQ(radicle_swf_as3_get_info(cs_method.get(), &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.function_count, 1u);
  EXPECT_EQ(info.class_count, 1u);

  As3Handle as3_method = decompile_ex(swf.get(), RADICLE_SWF_AS3_LANGUAGE_AS3, RADICLE_SWF_AS3_SCOPE_METHOD, 2);
  ASSERT_NE(as3_method, nullptr);
  EXPECT_EQ(text_of(as3_method.get()), "function helper():void {\n}\n");
}

TEST(CApiSwfAs3, RefusesAnUnknownScopeOrAnIndexPastItsTable) {
  SwfHandle swf = open(movie_with(class_file()));
  ASSERT_NE(swf, nullptr);
  radicle_swf_as3* out = nullptr;
  const auto call = [&](radicle_swf_as3_language language, radicle_swf_as3_scope scope, std::uint32_t index) {
    return radicle_swf_abc_decompile_ex(swf.get(), 0, language, scope, index, &out);
  };
  EXPECT_EQ(call(RADICLE_SWF_AS3_LANGUAGE_AS3, static_cast<radicle_swf_as3_scope>(3), 0),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(call(RADICLE_SWF_AS3_LANGUAGE_CSHARP, RADICLE_SWF_AS3_SCOPE_CLASS, 1), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(call(RADICLE_SWF_AS3_LANGUAGE_CSHARP, RADICLE_SWF_AS3_SCOPE_METHOD, 3), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(call(RADICLE_SWF_AS3_LANGUAGE_AS3, RADICLE_SWF_AS3_SCOPE_METHOD, 0xFFFFFFFFu),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out, nullptr);
  EXPECT_EQ(radicle_swf_abc_decompile_ex(nullptr, 0, RADICLE_SWF_AS3_LANGUAGE_AS3, RADICLE_SWF_AS3_SCOPE_FILE, 0, &out),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_swf_abc_decompile_ex(swf.get(), 1, RADICLE_SWF_AS3_LANGUAGE_AS3, RADICLE_SWF_AS3_SCOPE_FILE, 0, &out),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_swf_abc_decompile_ex(swf.get(), 0, RADICLE_SWF_AS3_LANGUAGE_AS3, RADICLE_SWF_AS3_SCOPE_FILE, 0, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
}
}  // namespace part_test_c_api_swf_as3

namespace part_test_c_api_swf_layout {
namespace {

struct SwfDeleter {
  void operator()(radicle_swf* swf) const { radicle_swf_destroy(swf); }
};

struct LayoutDeleter {
  void operator()(radicle_swf_layout* layout) const { radicle_swf_layout_destroy(layout); }
};

using SwfHandle = std::unique_ptr<radicle_swf, SwfDeleter>;
using LayoutHandle = std::unique_ptr<radicle_swf_layout, LayoutDeleter>;

SwfHandle open(const std::vector<std::byte>& bytes) {
  radicle_swf* raw = nullptr;
  EXPECT_EQ(radicle_swf_open_bytes(reinterpret_cast<const std::uint8_t*>(bytes.data()),
                                   bytes.size(), &raw),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  return SwfHandle(raw);
}

LayoutHandle layout_of(const SwfHandle& swf) {
  radicle_swf_layout* raw = nullptr;
  EXPECT_EQ(radicle_swf_layout_open(swf.get(), &raw), RADICLE_STATUS_OK) << radicle_last_error();
  return LayoutHandle(raw);
}

std::vector<std::byte> identity() { return swf_test::matrix_full(0x10000, 0x10000, 0, 0, 0, 0); }

std::vector<std::byte> place(std::uint16_t depth, std::uint16_t character, const std::string& name) {
  swf_test::SwfBuilder body;
  body.u8(0x26);
  body.u16(depth);
  body.u16(character);
  body.bytes(identity());
  body.text(name);
  return body.body;
}

std::vector<std::byte> class_edit_text() {
  swf_test::SwfBuilder body;
  body.u16(12);
  body.rect(0, 400, 0, 200, 12);
  body.u8(0x80);
  body.u8(0x80);
  body.text("TextFont");
  body.u16(240);
  body.text("v");
  body.text("Hi");
  return body.body;
}

std::vector<std::byte> font_movie() {
  const auto sprite = swf_test::sprite_tag(14, 3, {{1, {}}, {1, {}}, {1, {}}});
  return swf_test::movie_of(
      1, {{91, swf_test::font4_payload(9, 0x05, "Cff")},
          {10, swf_test::one_glyph_font()},
          {48, swf_test::font2_payload(4, "Plain")},
          {75, swf_test::font3_payload(3, "Face")},
          {13, swf_test::font_info_payload(7, "Old", {0x61}, false, 0x04)},
          {88, swf_test::font_name_payload(3, "Display", "(c) Maker")},
          {76, swf_test::symbol_class_payload({{3, "FaceClass"}})},
          {37, class_edit_text()},
          {39, sprite},
          {26, place(2, 14, "Art")},
          {26, place(3, 12, "Field")},
          {1, {}}});
}

}  // namespace

// Constraint: the font table must reach the ABI in id order with each has_ flag matching its tag.
TEST(CApiSwfLayoutFonts, ExposesTheFontTableByIndexInIdOrder) {
  const auto swf = open(font_movie());
  ASSERT_NE(swf, nullptr);
  const auto layout = layout_of(swf);
  ASSERT_NE(layout, nullptr);
  radicle_swf_layout_info info{};
  ASSERT_EQ(radicle_swf_layout_get_info(layout.get(), &info), RADICLE_STATUS_OK);
  ASSERT_EQ(info.font_count, 4u);

  radicle_swf_layout_font face{};
  ASSERT_EQ(radicle_swf_layout_font_at(layout.get(), 0, &face), RADICLE_STATUS_OK);
  EXPECT_EQ(face.font_id, 3);
  EXPECT_EQ(face.version, 3);
  EXPECT_EQ(std::string(face.name), "Face");
  EXPECT_EQ(face.has_style, 1);
  EXPECT_EQ(face.bold, 1);
  EXPECT_EQ(face.italic, 0);
  EXPECT_EQ(face.has_language, 1);
  EXPECT_EQ(face.language, 1);
  EXPECT_EQ(face.has_glyph_count, 1);
  EXPECT_EQ(face.glyph_count, 1u);
  EXPECT_EQ(face.has_outlines, 1);
  EXPECT_EQ(face.has_metrics, 1);
  EXPECT_EQ(face.ascent, 800);
  EXPECT_EQ(face.descent, 200);
  EXPECT_EQ(face.leading, 40);
  EXPECT_EQ(face.units_per_em, 20480u);
  EXPECT_EQ(face.has_codes, 1);
  EXPECT_EQ(face.code_count, 1u);
  EXPECT_EQ(face.has_font_name, 1);
  EXPECT_EQ(std::string(face.font_name), "Display");
  EXPECT_EQ(std::string(face.font_copyright), "(c) Maker");
  EXPECT_EQ(face.has_font_class, 1);
  EXPECT_EQ(std::string(face.font_class), "FaceClass");

  radicle_swf_layout_font plain{};
  ASSERT_EQ(radicle_swf_layout_font_at(layout.get(), 1, &plain), RADICLE_STATUS_OK);
  EXPECT_EQ(plain.font_id, 4);
  EXPECT_EQ(plain.italic, 1);
  EXPECT_EQ(plain.has_outlines, 0);
  EXPECT_EQ(plain.has_metrics, 0);
  EXPECT_EQ(plain.has_codes, 1);
  EXPECT_EQ(plain.code_count, 0u);
  EXPECT_EQ(plain.has_font_name, 0);
  EXPECT_EQ(std::string(plain.font_name), "");
  EXPECT_EQ(std::string(plain.font_copyright), "");
  EXPECT_EQ(plain.has_font_class, 0);
  EXPECT_EQ(std::string(plain.font_class), "");

  radicle_swf_layout_font legacy{};
  ASSERT_EQ(radicle_swf_layout_font_at(layout.get(), 2, &legacy), RADICLE_STATUS_OK);
  EXPECT_EQ(legacy.font_id, 7);
  EXPECT_EQ(legacy.version, 1);
  EXPECT_EQ(legacy.has_style, 1);
  EXPECT_EQ(legacy.bold, 0);
  EXPECT_EQ(legacy.italic, 1);
  EXPECT_EQ(legacy.has_language, 0);
  EXPECT_EQ(std::string(legacy.name), "Old");
  EXPECT_EQ(legacy.has_codes, 1);
  EXPECT_EQ(legacy.code_count, 1u);

  radicle_swf_layout_font cff{};
  ASSERT_EQ(radicle_swf_layout_font_at(layout.get(), 3, &cff), RADICLE_STATUS_OK);
  EXPECT_EQ(cff.font_id, 9);
  EXPECT_EQ(cff.version, 4);
  EXPECT_EQ(std::string(cff.name), "Cff");
  EXPECT_EQ(cff.has_glyph_count, 0);
  EXPECT_EQ(cff.has_outlines, 1);
  EXPECT_EQ(cff.has_codes, 0);
  EXPECT_EQ(cff.code_count, 0u);
}

// Constraint: each code must be readable by font and code index, in glyph order, and every bad index or null argument must refuse with the output cleared.
TEST(CApiSwfLayoutFonts, ReadsTheGlyphCodeTableOneCodeAtATime) {
  const auto swf = open(font_movie());
  const auto layout = layout_of(swf);
  ASSERT_NE(layout, nullptr);
  std::uint16_t code = 0xFFFF;
  ASSERT_EQ(radicle_swf_layout_font_code_at(layout.get(), 0, 0, &code), RADICLE_STATUS_OK);
  EXPECT_EQ(code, 0x41);
  ASSERT_EQ(radicle_swf_layout_font_code_at(layout.get(), 2, 0, &code), RADICLE_STATUS_OK);
  EXPECT_EQ(code, 0x61);
  code = 0xFFFF;
  EXPECT_EQ(radicle_swf_layout_font_code_at(layout.get(), 0, 1, &code), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(code, 0);
  EXPECT_EQ(radicle_swf_layout_font_code_at(layout.get(), 1, 0, &code), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_swf_layout_font_code_at(layout.get(), 3, 0, &code), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_swf_layout_font_code_at(layout.get(), 4, 0, &code), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_swf_layout_font_code_at(nullptr, 0, 0, &code), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_swf_layout_font_code_at(layout.get(), 0, 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

// Constraint: an out-of-range or null font argument must refuse and leave the output cleared.
TEST(CApiSwfLayoutFonts, RefusesBadFontArgumentsWithTheOutputCleared) {
  const auto swf = open(font_movie());
  const auto layout = layout_of(swf);
  ASSERT_NE(layout, nullptr);
  radicle_swf_layout_font font{};
  font.font_id = 77;
  EXPECT_EQ(radicle_swf_layout_font_at(layout.get(), 4, &font), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(font.font_id, 0);
  EXPECT_EQ(radicle_swf_layout_font_at(nullptr, 0, &font), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_swf_layout_font_at(layout.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

// Constraint: a sprite row must carry its frame span through the ABI.
TEST(CApiSwfLayoutFonts, ASpriteRowCarriesItsFrameSpan) {
  const auto swf = open(font_movie());
  const auto layout = layout_of(swf);
  ASSERT_NE(layout, nullptr);
  radicle_swf_layout_row art{};
  ASSERT_EQ(radicle_swf_layout_row_at(layout.get(), 0, &art), RADICLE_STATUS_OK);
  EXPECT_EQ(std::string(art.path), "Art");
  EXPECT_EQ(art.clip_frame_count, 3u);
  EXPECT_EQ(art.clip_first_frame, 0u);
  EXPECT_EQ(art.clip_last_frame, 2u);
}

// Constraint: a text row that names its font by class must carry the class and no font id, and a row with no text must carry none.
TEST(CApiSwfLayoutFonts, ATextRowThatNamesItsFontByClassCarriesTheClassThroughTheAbi) {
  const auto swf = open(font_movie());
  const auto layout = layout_of(swf);
  ASSERT_NE(layout, nullptr);
  radicle_swf_layout_row art{};
  ASSERT_EQ(radicle_swf_layout_row_at(layout.get(), 0, &art), RADICLE_STATUS_OK);
  EXPECT_EQ(art.has_text, 0);
  radicle_swf_layout_row field{};
  ASSERT_EQ(radicle_swf_layout_row_at(layout.get(), 1, &field), RADICLE_STATUS_OK);
  EXPECT_EQ(std::string(field.path), "Field");
  ASSERT_EQ(field.has_text, 1);
  EXPECT_EQ(field.text.has_font_id, 0);
  EXPECT_EQ(field.text.has_font_class, 1);
  EXPECT_EQ(std::string(field.text.font_class), "TextFont");
  EXPECT_EQ(field.text.has_font_height, 1);
  EXPECT_DOUBLE_EQ(field.text.font_height, 12.0);
  EXPECT_EQ(std::string(field.text.text), "Hi");
}

// Constraint: a CWS movie must open a layout of the same size as its FWS twin.
TEST(CApiSwfLayoutFonts, OpensALayoutFromACwsMovie) {
  const auto fws = font_movie();
  const auto parsed = fo4::swf::read_swf(fws);
  ASSERT_TRUE(parsed.ok()) << parsed.message;
  const auto cws = fo4::swf::write_swf(parsed.file, fo4::swf::SwfCompression::zlib);
  ASSERT_GE(cws.size(), 3u);
  ASSERT_EQ(static_cast<char>(cws[0]), 'C');

  const auto plain_swf = open(fws);
  const auto packed_swf = open(cws);
  ASSERT_NE(packed_swf, nullptr);
  const auto plain = layout_of(plain_swf);
  const auto packed = layout_of(packed_swf);
  ASSERT_NE(packed, nullptr);
  radicle_swf_layout_info a{};
  radicle_swf_layout_info b{};
  ASSERT_EQ(radicle_swf_layout_get_info(plain.get(), &a), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_swf_layout_get_info(packed.get(), &b), RADICLE_STATUS_OK);
  EXPECT_EQ(b.font_count, a.font_count);
  EXPECT_EQ(b.row_count, a.row_count);
  EXPECT_EQ(b.state_count, a.state_count);
  EXPECT_EQ(b.font_count, 4u);
}
}  // namespace part_test_c_api_swf_layout

namespace part_test_c_api_swf_sound {
namespace {

struct SwfDeleter {
  void operator()(radicle_swf* swf) const { radicle_swf_destroy(swf); }
};

using SwfHandle = std::unique_ptr<radicle_swf, SwfDeleter>;

std::vector<std::byte> bytes_of(std::initializer_list<unsigned> values) {
  std::vector<std::byte> out;
  for (const unsigned value : values) {
    out.push_back(static_cast<std::byte>(value));
  }
  return out;
}

SwfHandle open(const std::vector<std::byte>& bytes) {
  radicle_swf* raw = nullptr;
  EXPECT_EQ(radicle_swf_open_bytes(reinterpret_cast<const std::uint8_t*>(bytes.data()),
                                   bytes.size(), &raw),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  return SwfHandle(raw);
}

std::vector<std::byte> sound_movie() {
  return swf_test::movie_of(1, {{14, bytes_of({0x07, 0x00, 0x07, 0x01, 0x00, 0x00, 0x00, 0xAA})},
                                 {15, bytes_of({0x07, 0x00, 0x00})}});
}

std::vector<std::byte> written(const radicle_swf* swf) {
  std::uint8_t* raw = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_swf_write_bytes(swf, &raw, &size), RADICLE_STATUS_OK) << radicle_last_error();
  std::vector<std::byte> bytes;
  if (raw != nullptr) {
    bytes.assign(reinterpret_cast<const std::byte*>(raw),
                 reinterpret_cast<const std::byte*>(raw) + size);
    radicle_free_bytes(raw);
  }
  return bytes;
}

}  // namespace

TEST(CApiSwfSound, ReadsDefineSoundAndStartSoundHeaders) {
  const SwfHandle swf = open(sound_movie());
  ASSERT_NE(swf, nullptr);

  radicle_swf_sound sound{};
  EXPECT_EQ(radicle_swf_sound_at(swf.get(), 0, &sound), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(sound.sound_id, 7);
  EXPECT_EQ(sound.format, 0);
  EXPECT_EQ(sound.rate, 1);
  EXPECT_EQ(sound.sample_count, 1u);
  EXPECT_EQ(sound.data_size, 1u);

  radicle_swf_start_sound start{};
  EXPECT_EQ(radicle_swf_start_sound_at(swf.get(), 1, &start), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(start.sound_id, 7);

  EXPECT_EQ(radicle_swf_sound_at(swf.get(), 1, &sound), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_swf_start_sound_at(swf.get(), 0, &start), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_swf_sound_at(swf.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiSwfSound, UnchangedSoundEditsKeepRevisionAndBytes) {
  const SwfHandle swf = open(sound_movie());
  ASSERT_NE(swf, nullptr);
  const auto before = written(swf.get());
  const auto revision = radicle_swf_revision(swf.get());
  radicle_swf_plan_result result{};
  ASSERT_EQ(radicle_swf_retarget_start_sound(swf.get(), 1, 7, &result), RADICLE_STATUS_OK);
  EXPECT_EQ(result.changed, 0);
  EXPECT_EQ(result.revision, revision);
  radicle_swf_sound sound{};
  ASSERT_EQ(radicle_swf_sound_at(swf.get(), 0, &sound), RADICLE_STATUS_OK);
  const std::uint8_t data[] = {0xAA};
  ASSERT_EQ(radicle_swf_replace_sound_data(swf.get(), &sound, data, sizeof(data), &result),
            RADICLE_STATUS_OK);
  EXPECT_EQ(result.changed, 0);
  EXPECT_EQ(result.revision, revision);
  EXPECT_EQ(written(swf.get()), before);
}

// Invariant: replacing the samples rewrites the DefineSound payload and moves the revision, so a later read sees the new header.
TEST(CApiSwfSound, ReplacesSoundDataAndRebuildsTheView) {
  const SwfHandle swf = open(sound_movie());
  ASSERT_NE(swf, nullptr);
  const auto before = written(swf.get());
  const std::uint64_t revision = radicle_swf_revision(swf.get());

  radicle_swf_sound header{};
  header.sound_id = 7;
  header.format = 2;
  header.rate = 3;
  header.sample_16bit = 1;
  header.stereo = 1;
  header.sample_count = 1024;
  const std::uint8_t data[] = {0xDE, 0xAD, 0xBE, 0xEF};
  radicle_swf_plan_result result{};
  EXPECT_EQ(radicle_swf_replace_sound_data(swf.get(), &header, data, sizeof(data), &result),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(result.changed, 1);
  EXPECT_GT(result.revision, revision);

  radicle_swf_sound reread{};
  EXPECT_EQ(radicle_swf_sound_at(swf.get(), 0, &reread), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(reread.format, 2);
  EXPECT_EQ(reread.sample_count, 1024u);
  EXPECT_EQ(reread.data_size, 4u);
  EXPECT_NE(written(swf.get()), before);
}

// Invariant: a refusal must leave the bytes and the revision exactly as they were, so a bad retarget is observable only as a status.
TEST(CApiSwfSound, RefusesABadRetargetAndLeavesTheBytesUntouched) {
  const SwfHandle swf = open(sound_movie());
  ASSERT_NE(swf, nullptr);
  const auto before = written(swf.get());
  const std::uint64_t revision = radicle_swf_revision(swf.get());

  radicle_swf_plan_result result{};
  EXPECT_EQ(radicle_swf_retarget_start_sound(swf.get(), 1, 9, &result),
            RADICLE_STATUS_NOT_FOUND)
      << radicle_last_error();
  EXPECT_EQ(radicle_swf_retarget_start_sound(swf.get(), 0, 7, &result),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_swf_retarget_start_sound(swf.get(), 1, 7, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(written(swf.get()), before);
  EXPECT_EQ(radicle_swf_revision(swf.get()), revision);
}

TEST(CApiSwfSound, RetargetsStartSoundAfterADefineSpriteUsingFlatIndex) {
  swf_test::SwfBuilder sprite;
  sprite.u16(20);
  sprite.u16(1);
  const auto nested_start = bytes_of({0x07, 0x00, 0x00});
  sprite.tag(15, nested_start, false);
  sprite.tag(1);
  sprite.tag(0);
  const SwfHandle swf = open(swf_test::movie_of(
      1, {{14, bytes_of({0x07, 0x00, 0x07, 0x01, 0x00, 0x00, 0x00, 0xAA})},
          {14, bytes_of({0x09, 0x00, 0x07, 0x01, 0x00, 0x00, 0x00, 0xBB})},
          {39, sprite.body},
          {15, bytes_of({0x07, 0x00, 0x00})}}));
  ASSERT_NE(swf, nullptr);

  radicle_swf_info info{};
  ASSERT_EQ(radicle_swf_get_info(swf.get(), &info), RADICLE_STATUS_OK);
  std::size_t start_sound_index = info.tag_count;
  std::size_t sprite_child_index = info.tag_count;
  for (std::size_t i = 0; i < info.tag_count; ++i) {
    radicle_swf_tag tag{};
    ASSERT_EQ(radicle_swf_tag_at(swf.get(), i, &tag), RADICLE_STATUS_OK);
    if (tag.code == 15 && tag.inside_sprite == 0) {
      start_sound_index = i;
    }
    if (tag.inside_sprite != 0 && tag.code == 15) {
      sprite_child_index = i;
    }
  }
  ASSERT_LT(start_sound_index, info.tag_count);
  ASSERT_GT(start_sound_index, 3u);
  ASSERT_LT(sprite_child_index, info.tag_count);

  radicle_swf_plan_result result{};
  const auto before = written(swf.get());
  const auto revision = radicle_swf_revision(swf.get());
  EXPECT_EQ(radicle_swf_retarget_start_sound(swf.get(), sprite_child_index, 9, &result),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(written(swf.get()), before);
  EXPECT_EQ(radicle_swf_revision(swf.get()), revision);
  EXPECT_EQ(radicle_swf_retarget_start_sound(swf.get(), start_sound_index, 9, &result),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(result.changed, 1);

  radicle_swf_start_sound start{};
  ASSERT_EQ(radicle_swf_start_sound_at(swf.get(), start_sound_index, &start), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_EQ(start.sound_id, 9);
}
}  // namespace part_test_c_api_swf_sound
