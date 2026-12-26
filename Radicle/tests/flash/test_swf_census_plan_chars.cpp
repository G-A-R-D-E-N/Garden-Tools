#include <gtest/gtest.h>
#include "fo4/swf/swf.hpp"
#include "fo4/swf/swf_display.hpp"
#include <fo4/swf/swf.hpp>
#include <fo4/swf/swf_census.hpp>
#include "abc_test_support.hpp"
#include "swf_art_fixtures.hpp"
#include "bgs_test_movies.hpp"
#include "swf_movie_builder.hpp"
#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace test_swf_census {
namespace {

using swf_test::SwfBuilder;

std::vector<std::byte> abc_movie() {
  const auto abc = fo4::test::build_abc();
  SwfBuilder file;
  file.rect(0, 11000, 0, 8000, 15);
  file.u16(0x0C00);
  file.u16(2);

  SwfBuilder abc_tag;
  abc_tag.u32(0);
  abc_tag.text("frame 1");
  abc_tag.bytes(std::span<const std::byte>(reinterpret_cast<const std::byte*>(abc.data()),
                                           abc.size()));
  file.tag(82, abc_tag.body, false);

  file.tag(1);
  file.tag(0);
  return swf_test::wrap_body(file.body, 10, false, false);
}

std::vector<std::byte> empty_movie() {
  SwfBuilder file;
  file.rect(0, 11000, 0, 8000, 15);
  file.u16(0x0C00);
  file.u16(1);
  file.tag(1);
  file.tag(0);
  return swf_test::wrap_body(file.body, 10, false, false);
}

fo4::swf::SwfFile read(const std::vector<std::byte>& bytes) {
  const auto result = fo4::swf::read_swf(bytes);
  EXPECT_TRUE(result.ok()) << fo4::swf::status_name(result.status) << " " << result.message;
  return result.file;
}

std::string header_for(std::size_t movies, std::size_t blocks, std::size_t parsed,
                       std::string_view game_build) {
  return "# Radicle SWF ABC census: the engine-provided surface every Programs movie references.\n"
         "# Generated from Fallout4 - Interface.ba2; names and counts only, no game data.\n"
         "# game_build " +
         std::string{game_build} + "\n# movies " + std::to_string(movies) + "\n# abc_blocks " +
         std::to_string(blocks) + "\n# abc_parsed " + std::to_string(parsed) + "\n";
}

}  // namespace

TEST(SwfCensus, BinsOnlyTheSurfaceTheMovieDoesNotDefine) {
  const auto file = read(abc_movie());
  const fo4::swf::MovieCensus census = fo4::swf::census_movie("test.swf", file);

  EXPECT_EQ(census.movie, "test.swf");
  EXPECT_EQ(census.abc_blocks, 1u);
  EXPECT_EQ(census.parsed_blocks, 1u);

  /* Declared names must never reach a bin; every engine name the synthetic ABC uses must. */
  EXPECT_EQ(census.references.size(), 8u);

  const std::string text = fo4::swf::census_text(std::span<const fo4::swf::MovieCensus>(&census, 1),
                                                 "test");
  const std::string expected = header_for(1, 1, 1, "test") +
                               "movie test.swf\n"
                               "abc 1\n"
                               "parsed 1\n"
                               "builtin Object 1\n"
                               "builtin addEventListener 1\n"
                               "builtin click 1\n"
                               "builtin handler 1\n"
                               "builtin void 6\n"
                               "flash-class flash.external::ExternalInterface 1\n"
                               "flash-member flash.external::call 1\n"
                               "member addEventListener 1\n";
  EXPECT_EQ(text, expected);
}

TEST(SwfCensus, KeepsTheDeclaredNamesOutOfEveryBin) {
  const auto file = read(abc_movie());
  const fo4::swf::MovieCensus census = fo4::swf::census_movie("test.swf", file);
  for (const std::string forbidden : {"Test", "onClick", "counter", "Inner", "helper"}) {
    for (const fo4::swf::CensusReference& reference : census.references) {
      EXPECT_NE(reference.name, forbidden) << "declared name reached the census: " << forbidden;
    }
  }
}

TEST(SwfCensus, CountsNoReferencesInAMovieWithoutBytecode) {
  const auto file = read(empty_movie());
  const fo4::swf::MovieCensus census = fo4::swf::census_movie("empty.swf", file);
  EXPECT_EQ(census.abc_blocks, 0u);
  EXPECT_EQ(census.parsed_blocks, 0u);
  EXPECT_TRUE(census.references.empty());
  EXPECT_TRUE(census.loads.empty());
  const std::string text = fo4::swf::census_text(std::span<const fo4::swf::MovieCensus>(&census, 1),
                                                 "test");
  EXPECT_EQ(text, header_for(1, 0, 0, "test") + "movie empty.swf\nabc 0\nparsed 0\n");
}

TEST(SwfCensus, IsDeterministic) {
  const auto file = read(abc_movie());
  const fo4::swf::MovieCensus first = fo4::swf::census_movie("test.swf", file);
  const fo4::swf::MovieCensus second = fo4::swf::census_movie("test.swf", read(abc_movie()));
  EXPECT_EQ(fo4::swf::census_text(std::span<const fo4::swf::MovieCensus>(&first, 1), "test"),
            fo4::swf::census_text(std::span<const fo4::swf::MovieCensus>(&second, 1), "test"));
}

TEST(SwfCensusKind, NamesTheBinsTheManifestCompares) {
  EXPECT_STREQ(fo4::swf::census_kind_name(fo4::swf::CensusKind::flash_class), "flash-class");
  EXPECT_STREQ(fo4::swf::census_kind_name(fo4::swf::CensusKind::flash_member), "flash-member");
  EXPECT_STREQ(fo4::swf::census_kind_name(fo4::swf::CensusKind::scaleform_class),
               "scaleform-class");
  EXPECT_STREQ(fo4::swf::census_kind_name(fo4::swf::CensusKind::scaleform_member),
               "scaleform-member");
  EXPECT_STREQ(fo4::swf::census_kind_name(fo4::swf::CensusKind::builtin), "builtin");
  EXPECT_STREQ(fo4::swf::census_kind_name(fo4::swf::CensusKind::member), "member");
  EXPECT_STREQ(fo4::swf::census_kind_name(fo4::swf::CensusKind::scope), "scope");
}
} // namespace test_swf_census

namespace test_swf_plan {
namespace {

using fo4::swf::SwfFile;
using fo4::swf::SwfStatus;
using fo4::swf::SwfTag;
using fo4::swf::SwfTagInsertion;
using fo4::swf::SwfTagPlan;
using fo4::swf::SwfTagPlanResult;
using fo4::swf::SwfTagReplacement;
using swf_test::SwfBuilder;
using swf_test::wrap_body;

std::vector<std::byte> color_payload(std::uint8_t blue) {
  return {std::byte{0x10}, std::byte{0x20}, std::byte{0x30}, std::byte{blue}};
}

std::vector<std::byte> plan_movie() {
  SwfBuilder builder;
  builder.rect(0, 11000, 0, 8000, 15);
  builder.u16(0x0C00);
  builder.u16(1);
  builder.tag(9, color_payload(0x01), false);
  builder.tag(9, color_payload(0x02), false);
  builder.tag(1);
  builder.tag(0);
  return wrap_body(builder.body, 10, false, false);
}

SwfFile read(const std::vector<std::byte>& bytes) {
  auto result = fo4::swf::read_swf(bytes);
  EXPECT_EQ(result.status, SwfStatus::ok);
  return std::move(result.file);
}

SwfTag background(std::uint8_t blue) {
  SwfTag tag;
  tag.code = fo4::swf::tag::kSetBackgroundColor;
  tag.payload = color_payload(blue);
  tag.length = static_cast<std::uint32_t>(tag.payload.size());
  return tag;
}

}  // namespace

TEST(SwfTagPlan, InsertsAndReplacesAtOriginalIndices) {
  const auto bytes = plan_movie();
  auto file = read(bytes);
  ASSERT_EQ(file.tags.size(), 4u);

  SwfTagPlan plan;
  plan.replacements.push_back(SwfTagReplacement{0, color_payload(0x42)});
  plan.insertions.push_back(SwfTagInsertion{2, background(0x77)});
  SwfTagPlanResult result;
  ASSERT_TRUE(fo4::swf::apply_tag_plan(file, plan, result));

  ASSERT_EQ(file.tags.size(), 5u);
  EXPECT_EQ(file.tags[0].payload, color_payload(0x42));
  EXPECT_EQ(file.tags[1].payload, color_payload(0x02));
  EXPECT_EQ(file.tags[2].code, fo4::swf::tag::kSetBackgroundColor);
  EXPECT_EQ(file.tags[2].payload, color_payload(0x77));
  ASSERT_TRUE(file.tags[2].background_color.has_value());
  EXPECT_EQ(*file.tags[2].background_color, 0x77102030u);
  EXPECT_EQ(file.tags[3].code, fo4::swf::tag::kShowFrame);
  EXPECT_EQ(file.tags[4].code, fo4::swf::tag::kEnd);
  ASSERT_EQ(result.inserted_tag_indices.size(), 1u);
  EXPECT_EQ(result.inserted_tag_indices[0], 2u);

  const auto reparsed = fo4::swf::read_swf(fo4::swf::write_swf(file));
  ASSERT_EQ(reparsed.status, SwfStatus::ok);
  ASSERT_EQ(reparsed.file.tags.size(), 5u);
  EXPECT_EQ(reparsed.file.tags[2].payload, color_payload(0x77));
}

TEST(SwfTagPlan, KeepsInsertionOrderAcrossOriginalPositions) {
  auto file = read(plan_movie());
  SwfTagPlan plan;
  plan.insertions.push_back(SwfTagInsertion{1, background(0x55)});
  plan.insertions.push_back(SwfTagInsertion{2, background(0x66)});
  SwfTagPlanResult result;
  ASSERT_TRUE(fo4::swf::apply_tag_plan(file, plan, result));

  ASSERT_EQ(file.tags.size(), 6u);
  EXPECT_EQ(file.tags[0].payload, color_payload(0x01));
  EXPECT_EQ(file.tags[1].payload, color_payload(0x55));
  EXPECT_EQ(file.tags[2].payload, color_payload(0x02));
  EXPECT_EQ(file.tags[3].payload, color_payload(0x66));
  EXPECT_EQ(file.tags[4].code, fo4::swf::tag::kShowFrame);
  EXPECT_EQ(file.tags[5].code, fo4::swf::tag::kEnd);
  ASSERT_EQ(result.inserted_tag_indices.size(), 2u);
  EXPECT_EQ(result.inserted_tag_indices[0], 1u);
  EXPECT_EQ(result.inserted_tag_indices[1], 3u);
}

TEST(SwfTagPlan, AnInsertedTagKeepsItsLongHeader) {
  auto file = read(plan_movie());
  auto tag = background(0x55);
  tag.long_header = true;
  SwfTagPlan plan;
  plan.insertions.push_back(SwfTagInsertion{2, tag});
  SwfTagPlanResult result;
  ASSERT_TRUE(fo4::swf::apply_tag_plan(file, plan, result));
  const auto reparsed = read(fo4::swf::write_swf(file));
  ASSERT_EQ(reparsed.tags.size(), 5u);
  EXPECT_TRUE(reparsed.tags[2].long_header);
}

TEST(SwfTagPlan, RejectsAPlanThatBreaksTheTerminalEnd) {
  const auto bytes = plan_movie();
  auto file = read(bytes);
  const auto before = fo4::swf::write_swf(file);

  SwfTagPlan replace_end;
  replace_end.replacements.push_back(SwfTagReplacement{3, color_payload(0x09)});
  SwfTagPlanResult result;
  EXPECT_FALSE(fo4::swf::apply_tag_plan(file, replace_end, result));
  EXPECT_EQ(fo4::swf::write_swf(file), before);

  SwfTagPlan insert_after_end;
  insert_after_end.insertions.push_back(SwfTagInsertion{4, background(0x09)});
  EXPECT_FALSE(fo4::swf::apply_tag_plan(file, insert_after_end, result));

  SwfTagPlan insert_end;
  SwfTag inserted_end;
  inserted_end.code = fo4::swf::tag::kEnd;
  insert_end.insertions.push_back(SwfTagInsertion{1, inserted_end});
  EXPECT_FALSE(fo4::swf::apply_tag_plan(file, insert_end, result));
  EXPECT_EQ(file.tags.size(), 4u);
  EXPECT_EQ(fo4::swf::write_swf(file), before);
}

TEST(SwfTagPlan, RejectsDuplicateTargetsAndWideCodesWithoutChangingBytes) {
  const auto bytes = plan_movie();
  auto file = read(bytes);
  const auto before = fo4::swf::write_swf(file);
  SwfTagPlanResult result;

  SwfTagPlan duplicate;
  duplicate.replacements.push_back(SwfTagReplacement{1, color_payload(0x31)});
  duplicate.replacements.push_back(SwfTagReplacement{1, color_payload(0x32)});
  EXPECT_FALSE(fo4::swf::apply_tag_plan(file, duplicate, result));

  SwfTag wide = background(0x31);
  wide.code = 0x0400;
  SwfTagPlan wide_code;
  wide_code.insertions.push_back(SwfTagInsertion{2, wide});
  EXPECT_FALSE(fo4::swf::apply_tag_plan(file, wide_code, result));

  SwfTagPlan out_of_range;
  out_of_range.replacements.push_back(SwfTagReplacement{4, color_payload(0x31)});
  EXPECT_FALSE(fo4::swf::apply_tag_plan(file, out_of_range, result));

  EXPECT_EQ(file.tags.size(), 4u);
  EXPECT_EQ(fo4::swf::write_swf(file), before);
}

TEST(SwfTagPlan, AcceptsANoOpReplacementByteExactly) {
  const auto bytes = plan_movie();
  auto file = read(bytes);
  SwfTagPlan plan;
  plan.replacements.push_back(SwfTagReplacement{0, color_payload(0x01)});
  SwfTagPlanResult result;
  ASSERT_TRUE(fo4::swf::apply_tag_plan(file, plan, result));
  EXPECT_TRUE(result.inserted_tag_indices.empty());
  EXPECT_EQ(fo4::swf::write_swf(file), bytes);
}

TEST(SwfTagPlan, InsertsAtOnePositionInPlanOrderAndReportsPlanOrder) {
  auto file = read(plan_movie());
  SwfTagPlan plan;
  plan.insertions.push_back(SwfTagInsertion{2, background(0x31)});
  plan.insertions.push_back(SwfTagInsertion{2, background(0x32)});
  SwfTagPlanResult result;
  ASSERT_TRUE(fo4::swf::apply_tag_plan(file, plan, result));
  ASSERT_EQ(file.tags.size(), 6u);
  EXPECT_EQ(file.tags[2].payload, color_payload(0x31));
  EXPECT_EQ(file.tags[3].payload, color_payload(0x32));
  ASSERT_EQ(result.inserted_tag_indices.size(), 2u);
  EXPECT_EQ(result.inserted_tag_indices[0], 2u);
  EXPECT_EQ(result.inserted_tag_indices[1], 3u);

  auto second = read(plan_movie());
  SwfTagPlan reversed;
  reversed.insertions.push_back(SwfTagInsertion{2, background(0x41)});
  reversed.insertions.push_back(SwfTagInsertion{1, background(0x42)});
  SwfTagPlanResult reversed_result;
  ASSERT_TRUE(fo4::swf::apply_tag_plan(second, reversed, reversed_result));
  ASSERT_EQ(second.tags.size(), 6u);
  EXPECT_EQ(second.tags[1].payload, color_payload(0x42));
  EXPECT_EQ(second.tags[3].payload, color_payload(0x41));
  ASSERT_EQ(reversed_result.inserted_tag_indices.size(), 2u);
  EXPECT_EQ(reversed_result.inserted_tag_indices[0], 3u);
  EXPECT_EQ(reversed_result.inserted_tag_indices[1], 1u);
}

TEST(SwfTagPlan, RejectsAPlanWhosePayloadDoesNotDecode) {
  auto file = read(plan_movie());
  const auto before = fo4::swf::write_swf(file);
  SwfTagPlanResult result;

  SwfTag truncated;
  truncated.code = fo4::swf::tag::kPlaceObject2;
  truncated.payload = {std::byte{0x02}};
  SwfTagPlan inserted;
  inserted.insertions.push_back(SwfTagInsertion{2, truncated});
  EXPECT_FALSE(fo4::swf::apply_tag_plan(file, inserted, result));
  EXPECT_EQ(file.tags.size(), 4u);
  EXPECT_EQ(fo4::swf::write_swf(file), before);

  SwfTagPlan replaced;
  replaced.replacements.push_back(SwfTagReplacement{0, {std::byte{0x01}}});
  EXPECT_FALSE(fo4::swf::apply_tag_plan(file, replaced, result));
  EXPECT_EQ(file.tags.size(), 4u);
  EXPECT_EQ(fo4::swf::write_swf(file), before);
}

TEST(SwfTagPlan, ReplacingATagClearsItsDecodedImports) {
  SwfBuilder builder;
  builder.rect(0, 11000, 0, 8000, 15);
  builder.u16(0x0C00);
  builder.u16(1);
  SwfBuilder imports;
  imports.text("SharedFonts.swf");
  imports.u8(0);
  imports.u8(0);
  imports.u16(1);
  imports.u16(7);
  imports.text("Bold");
  builder.tag(71, imports.body, false);
  builder.tag(1);
  builder.tag(0);
  const auto bytes = wrap_body(builder.body, 10, false, false);

  auto result = fo4::swf::read_swf(bytes);
  ASSERT_EQ(result.status, SwfStatus::ok);
  ASSERT_TRUE(result.file.tags[0].imports.has_value());
  EXPECT_NE(fo4::swf::inspect_swf(result.file, "imports.swf").find("Imports: SharedFonts.swf (1 symbols)"),
            std::string::npos);

  const std::vector<std::byte> malformed{std::byte{0x01}};
  ASSERT_TRUE(fo4::swf::replace_tag_payload(result.file, 0, malformed));
  EXPECT_FALSE(result.file.tags[0].imports.has_value());
  EXPECT_EQ(fo4::swf::inspect_swf(result.file, "imports.swf").find("Imports:"), std::string::npos);
}
} // namespace test_swf_plan

namespace test_swf_characters {
namespace {

using fo4::swf::SwfCharacter;
using fo4::swf::SwfCharacterKind;
using fo4::swf::SwfCharacterModel;
using swf_test::SwfBuilder;
using swf_character_test::TagPayload;
using swf_character_test::every_kind_movie;
using swf_character_test::movie_of;
using swf_character_test::symbol_payload;
using swf_character_test::symbol_text;

SwfCharacterModel read_model(const std::vector<std::byte>& bytes, fo4::swf::SwfFile& file,
                             std::string& message) {
  const auto result = fo4::swf::read_swf(bytes);
  EXPECT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  file = result.file;
  SwfCharacterModel model;
  EXPECT_TRUE(fo4::swf::build_character_model(file, model, message)) << message;
  return model;
}

const SwfCharacter* find(const SwfCharacterModel& model, std::uint16_t id) {
  return fo4::swf::find_character(model, id);
}

std::vector<std::byte> grid_bytes(std::initializer_list<std::uint8_t> values) {
  std::vector<std::byte> out;
  for (const auto value : values) {
    out.push_back(static_cast<std::byte>(value));
  }
  return out;
}

TEST(SwfCharacters, CollectsEveryCharacterKindFromOneMovie) {
  auto file = fo4::swf::SwfFile{};
  std::string message;
  const auto model = read_model(every_kind_movie(), file, message);
  ASSERT_EQ(model.characters.size(), 13u);
  ASSERT_FALSE(model.refused);

  const auto* shape = find(model, 5);
  ASSERT_NE(shape, nullptr);
  EXPECT_EQ(shape->kind, SwfCharacterKind::shape);
  EXPECT_EQ(shape->tag_index, 0u);
  EXPECT_TRUE(shape->has_bounds);
  EXPECT_EQ(shape->bounds.x_min, 0);
  EXPECT_EQ(shape->bounds.x_max, 2000);
  EXPECT_EQ(shape->bounds.y_min, 0);
  EXPECT_EQ(shape->bounds.y_max, 1000);
  EXPECT_EQ(shape->name, "Game.Shape");

  const auto* morph = find(model, 12);
  ASSERT_NE(morph, nullptr);
  EXPECT_EQ(morph->kind, SwfCharacterKind::morph);
  EXPECT_EQ(morph->tag_index, 1u);
  EXPECT_TRUE(morph->has_bounds);
  EXPECT_EQ(morph->bounds.x_max, 800);
  EXPECT_EQ(morph->name, "Game.Morph");

  const auto* lossless = find(model, 3);
  ASSERT_NE(lossless, nullptr);
  EXPECT_EQ(lossless->kind, SwfCharacterKind::bitmap);
  EXPECT_EQ(lossless->tag_index, 2u);
  EXPECT_TRUE(lossless->has_bitmap_size);
  EXPECT_EQ(lossless->bitmap_width, 4);
  EXPECT_EQ(lossless->bitmap_height, 3);
  EXPECT_FALSE(lossless->has_bounds);

  const auto* jpeg = find(model, 4);
  ASSERT_NE(jpeg, nullptr);
  EXPECT_EQ(jpeg->kind, SwfCharacterKind::bitmap);
  EXPECT_FALSE(jpeg->has_bitmap_size);

  const auto* text = find(model, 9);
  ASSERT_NE(text, nullptr);
  EXPECT_EQ(text->kind, SwfCharacterKind::text);
  EXPECT_TRUE(text->has_bounds);
  EXPECT_EQ(text->bounds.x_max, 600);

  const auto* edit = find(model, 11);
  ASSERT_NE(edit, nullptr);
  EXPECT_EQ(edit->kind, SwfCharacterKind::edit_text);
  EXPECT_TRUE(edit->has_bounds);
  EXPECT_EQ(edit->bounds.y_max, 200);

  const auto* font = find(model, 13);
  ASSERT_NE(font, nullptr);
  EXPECT_EQ(font->kind, SwfCharacterKind::font);
  EXPECT_FALSE(font->has_bounds);

  const auto* sprite = find(model, 14);
  ASSERT_NE(sprite, nullptr);
  EXPECT_EQ(sprite->kind, SwfCharacterKind::sprite);
  EXPECT_EQ(sprite->tag_index, 7u);
  EXPECT_EQ(sprite->name, "ExportSprite");

  const auto* button = find(model, 15);
  ASSERT_NE(button, nullptr);
  EXPECT_EQ(button->kind, SwfCharacterKind::button);

  const auto* sound = find(model, 16);
  ASSERT_NE(sound, nullptr);
  EXPECT_EQ(sound->kind, SwfCharacterKind::sound);

  const auto* video = find(model, 17);
  ASSERT_NE(video, nullptr);
  EXPECT_EQ(video->kind, SwfCharacterKind::video);

  const auto* imported = find(model, 20);
  ASSERT_NE(imported, nullptr);
  EXPECT_EQ(imported->kind, SwfCharacterKind::imported);
  EXPECT_EQ(imported->tag_index, 11u);
  EXPECT_EQ(imported->imported_from, "Shared.swf");
  EXPECT_EQ(imported->imported_name, "FontA");
  EXPECT_TRUE(imported->name.empty());

  const auto* second_import = find(model, 21);
  ASSERT_NE(second_import, nullptr);
  EXPECT_EQ(second_import->imported_name, "IconB");
}

TEST(SwfCharacters, SortsCharactersByCharacterId) {
  auto file = fo4::swf::SwfFile{};
  std::string message;
  const auto model = read_model(every_kind_movie(), file, message);
  ASSERT_FALSE(model.characters.empty());
  for (std::size_t index = 1; index < model.characters.size(); ++index) {
    EXPECT_LT(model.characters[index - 1].character_id, model.characters[index].character_id);
  }
  EXPECT_EQ(model.characters.front().character_id, 3u);
  EXPECT_EQ(model.characters.back().character_id, 21u);
}

TEST(SwfCharacters, FallsBackToTheExportNameWhenNoClassNamesTheId) {
  const auto source = movie_of({
      {46, swf_art_test::morph_payload(false)},
      {56, symbol_payload({{12, symbol_text("ExportMorph")}})},
      {1, {}},
  });
  auto file = fo4::swf::SwfFile{};
  std::string message;
  const auto model = read_model(source, file, message);
  const auto* morph = find(model, 12);
  ASSERT_NE(morph, nullptr);
  EXPECT_EQ(morph->name, "ExportMorph");
}

TEST(SwfCharacters, RefusesADuplicateCharacterId) {
  const auto result = fo4::swf::read_swf(swf_character_test::duplicate_movie());
  ASSERT_TRUE(result.ok());
  SwfCharacterModel model;
  std::string message;
  EXPECT_FALSE(fo4::swf::build_character_model(result.file, model, message));
  EXPECT_NE(message.find("defined twice"), std::string::npos) << message;
  EXPECT_TRUE(model.refused);
  EXPECT_TRUE(model.characters.empty());
}

TEST(SwfCharacters, NamesNothingForAnEntryThatDefinesNoCharacter) {
  const auto result = fo4::swf::read_swf(swf_character_test::unnamed_symbol_movie());
  ASSERT_TRUE(result.ok());
  SwfCharacterModel model;
  std::string message;
  EXPECT_TRUE(fo4::swf::build_character_model(result.file, model, message)) << message;
  EXPECT_FALSE(model.refused);
  ASSERT_EQ(model.characters.size(), 1u);
  EXPECT_EQ(model.characters.front().character_id, 5u);
  EXPECT_TRUE(model.characters.front().name.empty());
  EXPECT_EQ(find(model, 0), nullptr);
  EXPECT_EQ(find(model, 20), nullptr);
  EXPECT_EQ(find(model, 99), nullptr);
}

TEST(SwfCharacters, RefusesACharacterTagWithoutItsLeadingId) {
  const auto result = fo4::swf::read_swf(swf_character_test::truncated_character_movie());
  ASSERT_TRUE(result.ok());
  SwfCharacterModel model;
  std::string message;
  EXPECT_FALSE(fo4::swf::build_character_model(result.file, model, message));
  EXPECT_NE(message.find("character id"), std::string::npos) << message;
}

TEST(SwfCharacters, DecodesTheSplitterRectFromHandPackedBits) {
  const auto bytes =
      movie_of({{78, grid_bytes({0x07, 0x00, 0x58, 0x64, 0x70, 0x83, 0x21, 0x90, 0x00})}});
  const auto result = fo4::swf::read_swf(bytes);
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  ASSERT_TRUE(result.file.tags[0].scaling_grid.has_value());
  EXPECT_EQ(result.file.tags[0].scaling_grid->character_id, 7);
  EXPECT_EQ(result.file.tags[0].scaling_grid->splitter,
            (fo4::swf::SwfRect{100, 900, 200, 800, 11}));
  EXPECT_EQ(fo4::swf::write_swf(result.file), bytes);
}

TEST(SwfCharacters, AcceptsTrailingBytesAfterTheSplitterRect) {
  const auto result = fo4::swf::read_swf(movie_of(
      {{78, grid_bytes({0x07, 0x00, 0x58, 0x64, 0x70, 0x83, 0x21, 0x90, 0x00, 0xAA, 0xBB})}}));
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  ASSERT_TRUE(result.file.tags[0].scaling_grid.has_value());
  EXPECT_EQ(result.file.tags[0].scaling_grid->splitter,
            (fo4::swf::SwfRect{100, 900, 200, 800, 11}));
}

TEST(SwfCharacters, RefusesAScalingGridPayloadCutInsideItsRect) {
  const std::vector<std::vector<std::byte>> cuts{
      grid_bytes({0x07, 0x00}),
      grid_bytes({0x07, 0x00, 0x58, 0x64, 0x70}),
  };
  for (const auto& cut : cuts) {
    const auto result = fo4::swf::read_swf(movie_of({{78, cut}}));
    EXPECT_EQ(result.status, fo4::swf::SwfStatus::malformed_tag);
    ASSERT_EQ(result.file.tags.size(), 2u);
    EXPECT_FALSE(result.file.tags[0].scaling_grid.has_value());
    EXPECT_EQ(result.file.tags[0].payload, cut);
    EXPECT_EQ(fo4::swf::find_scaling_grid(result.file, 7), nullptr);
  }
}

TEST(SwfCharacters, ScalingGridLookupReturnsTheLastGridForAnId) {
  SwfBuilder first;
  first.u16(7);
  first.rect(0, 100, 0, 100, 9);
  SwfBuilder other;
  other.u16(8);
  other.rect(0, 50, 0, 50, 7);
  SwfBuilder second;
  second.u16(7);
  second.rect(10, 200, 20, 300, 11);
  const auto result =
      fo4::swf::read_swf(movie_of({{78, first.body}, {78, other.body}, {78, second.body}}));
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);

  const auto* seven = fo4::swf::find_scaling_grid(result.file, 7);
  ASSERT_NE(seven, nullptr);
  EXPECT_EQ(seven->splitter, (fo4::swf::SwfRect{10, 200, 20, 300, 11}));
  const auto* eight = fo4::swf::find_scaling_grid(result.file, 8);
  ASSERT_NE(eight, nullptr);
  EXPECT_EQ(eight->splitter, (fo4::swf::SwfRect{0, 50, 0, 50, 7}));
  EXPECT_EQ(fo4::swf::find_scaling_grid(result.file, 9), nullptr);
}

}  // namespace
} // namespace test_swf_characters

namespace test_swf_morph_tween {
using namespace swf_art_test;

TEST(SwfMorph, InterpolatesTheEdgeStreamsAtARatio) {
  const auto result = read_one(84, morph_payload(true));
  ASSERT_TRUE(result.ok()) << fo4::swf::status_name(result.status);
  const auto& morph = *result.file.tags[0].morph_shape;

  const auto quarter = fo4::swf::interpolate_morph_commands(morph, 0.25);
  ASSERT_EQ(quarter.size(), 2u);
  EXPECT_EQ(quarter[0].kind, fo4::swf::SwfShapeRecordKind::move);
  EXPECT_EQ(quarter[0].x, 1);
  EXPECT_EQ(quarter[0].y, 1);
  EXPECT_EQ(quarter[1].kind, fo4::swf::SwfShapeRecordKind::straight_edge);
  EXPECT_EQ(quarter[1].x, 2);
  EXPECT_EQ(quarter[1].y, 3);

  const auto start = fo4::swf::interpolate_morph_commands(morph, -1.0);
  ASSERT_EQ(start.size(), 2u);
  EXPECT_EQ(start[1].x, 4);
  EXPECT_EQ(start[1].y, 6);
  const auto end = fo4::swf::interpolate_morph_commands(morph, 2.0);
  ASSERT_EQ(end.size(), 2u);
  EXPECT_EQ(end[1].x, -4);
  EXPECT_EQ(end[1].y, -6);
}

TEST(SwfMorph, InterpolationPairsGeometryAcrossTheStartStyles) {
  fo4::swf::SwfMorphShape morph;
  fo4::swf::SwfShapeRecord move{fo4::swf::SwfShapeRecordKind::move};
  move.x = 1;
  move.y = 2;
  fo4::swf::SwfShapeRecord style{fo4::swf::SwfShapeRecordKind::style_change};
  style.fill0 = 2;
  style.fill1 = 3;
  style.line = 1;
  fo4::swf::SwfShapeRecord edge{fo4::swf::SwfShapeRecordKind::straight_edge};
  edge.x = 4;
  edge.y = 6;
  fo4::swf::SwfShapeRecord end_move{fo4::swf::SwfShapeRecordKind::move};
  end_move.x = -1;
  end_move.y = -2;
  fo4::swf::SwfShapeRecord end_edge{fo4::swf::SwfShapeRecordKind::straight_edge};
  end_edge.x = -4;
  end_edge.y = -6;
  morph.start_records = {move, style, edge};
  morph.end_records = {end_move, end_edge};

  const auto blended = fo4::swf::interpolate_morph_commands(morph, 0.5);
  ASSERT_EQ(blended.size(), 3u);
  EXPECT_EQ(blended[0].kind, fo4::swf::SwfShapeRecordKind::move);
  EXPECT_EQ(blended[0].x, 0);
  EXPECT_EQ(blended[0].y, 0);
  EXPECT_EQ(blended[1].kind, fo4::swf::SwfShapeRecordKind::style_change);
  EXPECT_EQ(blended[1].fill0, 2);
  EXPECT_EQ(blended[1].fill1, 3);
  EXPECT_EQ(blended[1].line, 1);
  EXPECT_EQ(blended[2].kind, fo4::swf::SwfShapeRecordKind::straight_edge);
  EXPECT_EQ(blended[2].x, 0);
  EXPECT_EQ(blended[2].y, 0);

  morph.end_records.pop_back();
  EXPECT_EQ(fo4::swf::interpolate_morph_commands(morph, 0.5).size(), 2u);
}

TEST(SwfMorph, InterpolationPromotesAnEdgeThatChangesType) {
  fo4::swf::SwfMorphShape morph;
  fo4::swf::SwfShapeRecord straight{fo4::swf::SwfShapeRecordKind::straight_edge};
  straight.x = 20;
  straight.y = 10;
  fo4::swf::SwfShapeRecord curve{fo4::swf::SwfShapeRecordKind::curved_edge};
  curve.control_x = -20;
  curve.control_y = -10;
  curve.x = 20;
  curve.y = 10;
  morph.start_records = {straight};
  morph.end_records = {curve};

  const auto halfway = fo4::swf::interpolate_morph_commands(morph, 0.5);
  ASSERT_EQ(halfway.size(), 1u);
  EXPECT_EQ(halfway[0].kind, fo4::swf::SwfShapeRecordKind::curved_edge);
  EXPECT_EQ(halfway[0].control_x, -5);
  EXPECT_EQ(halfway[0].control_y, -3);
  EXPECT_EQ(halfway[0].x, 15);
  EXPECT_EQ(halfway[0].y, 8);

  const auto from = fo4::swf::interpolate_morph_commands(morph, 0.0);
  ASSERT_EQ(from.size(), 1u);
  EXPECT_EQ(from[0].control_x, 10);
  EXPECT_EQ(from[0].control_y, 5);
  EXPECT_EQ(from[0].x, 10);
  EXPECT_EQ(from[0].y, 5);
  const auto to = fo4::swf::interpolate_morph_commands(morph, 1.0);
  ASSERT_EQ(to.size(), 1u);
  EXPECT_EQ(to[0].control_x, -20);
  EXPECT_EQ(to[0].control_y, -10);
  EXPECT_EQ(to[0].x, 20);
  EXPECT_EQ(to[0].y, 10);
}
} // namespace test_swf_morph_tween
