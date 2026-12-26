#include <gtest/gtest.h>
#include "fo4/archive/ba2.hpp"
#include "fo4/swf/swf.hpp"
#include "fo4/swf/swf_census.hpp"
#include "fo4/swf/swf_layout.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"
#include "swf_movie_builder.hpp"
#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace test_swf_layout_real {
namespace {

class Fnv {
 public:
  void bytes(const void* data, std::size_t size) {
    const auto* raw = static_cast<const unsigned char*>(data);
    for (std::size_t index = 0; index < size; ++index) {
      hash_ ^= raw[index];
      hash_ *= 1099511628211ull;
    }
  }

  void number(std::uint64_t value) { bytes(&value, sizeof(value)); }

  void real(double value) { number(std::bit_cast<std::uint64_t>(value)); }

  void text(std::string_view value) {
    number(value.size());
    bytes(value.data(), value.size());
  }

  std::uint64_t value() const { return hash_; }

 private:
  std::uint64_t hash_{1469598103934665603ull};
};

void fold_text(Fnv& hash, const std::optional<fo4::swf::SwfLayoutText>& text) {
  hash.number(text ? 1u : 0u);
  if (!text) {
    return;
  }
  hash.number(text->font_id ? *text->font_id + 1u : 0u);
  hash.number(text->has_font_class ? 1u : 0u);
  hash.text(text->font_class);
  hash.number(text->font_height ? 1u : 0u);
  if (text->font_height) {
    hash.real(*text->font_height);
  }
  hash.number(text->color ? *text->color + 1ull : 0ull);
  hash.number(text->has_layout ? 1u : 0u);
  hash.number(text->align);
  hash.real(text->left_margin);
  hash.real(text->right_margin);
  hash.real(text->indent);
  hash.real(text->leading);
  hash.number((text->multiline ? 1u : 0u) | (text->word_wrap ? 2u : 0u) |
              (text->auto_size ? 4u : 0u) | (text->html ? 8u : 0u) | (text->border ? 16u : 0u));
  hash.text(text->variable);
  hash.text(text->text);
}

void fold_font(Fnv& hash, const fo4::swf::SwfLayoutFont& font) {
  hash.number(font.font_id);
  hash.number(font.version);
  hash.text(font.name);
  hash.number((font.has_style ? 1u : 0u) | (font.bold ? 2u : 0u) | (font.italic ? 4u : 0u) |
              (font.has_language ? 8u : 0u) | (font.has_glyph_count ? 16u : 0u) |
              (font.has_outlines ? 32u : 0u) | (font.has_metrics ? 64u : 0u));
  hash.number(font.language);
  hash.number(font.glyph_count);
  hash.number(font.ascent);
  hash.number(font.descent);
  hash.number(static_cast<std::uint16_t>(font.leading));
  hash.number(font.units_per_em);
  hash.number((font.has_codes ? 1u : 0u) | (font.has_font_name ? 2u : 0u) |
              (font.has_font_class ? 4u : 0u));
  hash.number(font.codes.size());
  for (const std::uint16_t code : font.codes) {
    hash.number(code);
  }
  hash.text(font.font_name);
  hash.text(font.font_copyright);
  hash.text(font.font_class);
}

void fold(Fnv& hash, const fo4::swf::SwfLayout& layout) {
  hash.real(layout.stage.width);
  hash.real(layout.stage.height);
  hash.real(layout.frame_rate);
  hash.number(layout.scripted ? 1u : 0u);
  hash.number(layout.fonts.size());
  for (const auto& font : layout.fonts) {
    fold_font(hash, font);
  }
  for (const auto& state : layout.states) {
    hash.text(state.label);
    hash.number(state.timeline_id);
    hash.number(state.frame);
    hash.number(state.row_count);
    for (std::size_t index = state.first_row; index < state.first_row + state.row_count; ++index) {
      const auto& row = layout.rows[index];
      hash.text(row.path);
      hash.text(row.parent_path);
      hash.number(row.depth);
      hash.number(row.character_id);
      hash.number(static_cast<std::uint64_t>(row.kind));
      hash.number((row.visible ? 1u : 0u) | (row.has_rect ? 2u : 0u));
      hash.real(row.world_transform.scale_x);
      hash.real(row.world_transform.rotate_skew0);
      hash.real(row.world_transform.rotate_skew1);
      hash.real(row.world_transform.scale_y);
      hash.real(row.world_transform.translate_x);
      hash.real(row.world_transform.translate_y);
      if (row.has_rect) {
        hash.real(row.rect.x);
        hash.real(row.rect.y);
        hash.real(row.rect.width);
        hash.real(row.rect.height);
      }
      hash.number(row.clip_depth ? *row.clip_depth + 1u : 0u);
      hash.number(row.clip_frame_count);
      hash.number(row.clip_first_frame);
      hash.number(row.clip_last_frame);
      hash.number(row.flags);
      fold_text(hash, row.text);
    }
  }
}

std::string hex(std::uint64_t value) {
  char buffer[17];
  std::snprintf(buffer, sizeof(buffer), "%016llx", static_cast<unsigned long long>(value));
  return buffer;
}

bool is_lzma(const std::vector<std::byte>& bytes) {
  return bytes.size() >= 3 && bytes[0] == static_cast<std::byte>('Z') &&
         bytes[1] == static_cast<std::byte>('W') && bytes[2] == static_cast<std::byte>('S');
}

}  // namespace

TEST(SwfLayoutReal, EveryInterfaceMovieExportsALayoutOrItsReason) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const std::filesystem::path data_dir(dir);
  record_game_build(detect_game_build(data_dir));
  const auto archive_path = data_dir / "Fallout4 - Interface.ba2";
  if (!std::filesystem::exists(archive_path)) {
    GTEST_SKIP() << "no Fallout4 - Interface.ba2 in FO4_DATA_DIR";
  }
  const auto archive = fo4::archive::read_ba2_general_file(archive_path);
  std::size_t movies = 0;
  std::size_t exported = 0;
  std::size_t refused = 0;
  std::size_t lzma_movies = 0;
  std::size_t lzma_exported = 0;
  std::size_t fonts = 0;
  std::size_t font_outline_fonts = 0;
  std::size_t font_glyphs = 0;
  std::size_t fonts_with_codes = 0;
  std::size_t font_codes = 0;
  std::size_t fonts_with_name_tag = 0;
  std::size_t fonts_with_class = 0;
  std::size_t info_fonts = 0;
  std::size_t text_rows_with_font_class = 0;
  std::size_t reasonless_refusals = 0;
  std::size_t states = 0;
  std::size_t rows = 0;
  std::size_t rows_with_rect = 0;
  std::size_t scripted_movies = 0;
  std::size_t flagged_rows = 0;
  std::size_t duplicate_rows = 0;
  Fnv corpus;
  for (const auto& entry : archive.entries) {
    if (!is_movie(entry.path)) {
      continue;
    }
    ++movies;
    const auto bytes = fo4::archive::extract_ba2_general_entry(entry);
    const bool lzma = is_lzma(bytes);
    lzma_movies += lzma ? 1u : 0u;
    const auto read = fo4::swf::read_swf(bytes);
    fo4::swf::SwfLayout layout;
    std::string reason;
    if (!read.ok() || !fo4::swf::build_layout(read.file, layout, reason)) {
      ++refused;
      if (!read.ok()) {
        reason = read.message;
      }
      if (reason.empty()) {
        ++reasonless_refusals;
      }
      std::fprintf(stderr, "layout refused %s: %s\n", entry.path.c_str(), reason.c_str());
      continue;
    }
    fo4::swf::SwfLayout again;
    std::string again_reason;
    EXPECT_TRUE(fo4::swf::build_layout(read.file, again, again_reason)) << entry.path;
    Fnv once;
    Fnv twice;
    fold(once, layout);
    fold(twice, again);
    EXPECT_EQ(once.value(), twice.value()) << entry.path;
    corpus.number(once.value());
    ++exported;
    lzma_exported += lzma ? 1u : 0u;
    fonts += layout.fonts.size();
    for (const auto& font : layout.fonts) {
      font_outline_fonts += font.has_outlines ? 1u : 0u;
      font_glyphs += font.has_glyph_count ? font.glyph_count : 0u;
      if (font.has_codes) {
        EXPECT_EQ(font.codes.size(), font.glyph_count) << entry.path << " font " << font.font_id;
      }
      fonts_with_codes += font.has_codes ? 1u : 0u;
      font_codes += font.codes.size();
      fonts_with_name_tag += font.has_font_name ? 1u : 0u;
      fonts_with_class += font.has_font_class ? 1u : 0u;
      info_fonts += font.version == 1 && font.has_style ? 1u : 0u;
    }
    states += layout.states.size();
    rows += layout.rows.size();
    scripted_movies += layout.scripted ? 1u : 0u;
    for (const auto& row : layout.rows) {
      rows_with_rect += row.has_rect ? 1u : 0u;
      flagged_rows += (row.flags & fo4::swf::kLayoutScripted) != 0 ? 1u : 0u;
      duplicate_rows += (row.flags & fo4::swf::kLayoutDuplicatePath) != 0 ? 1u : 0u;
      text_rows_with_font_class += row.text && row.text->has_font_class ? 1u : 0u;
    }
  }
  RecordProperty("movies", std::to_string(movies));
  RecordProperty("exported", std::to_string(exported));
  RecordProperty("refused", std::to_string(refused));
  RecordProperty("lzma_movies", std::to_string(lzma_movies));
  RecordProperty("lzma_exported", std::to_string(lzma_exported));
  RecordProperty("fonts", std::to_string(fonts));
  RecordProperty("font_outline_fonts", std::to_string(font_outline_fonts));
  RecordProperty("font_glyphs", std::to_string(font_glyphs));
  RecordProperty("fonts_with_codes", std::to_string(fonts_with_codes));
  RecordProperty("font_codes", std::to_string(font_codes));
  RecordProperty("fonts_with_name_tag", std::to_string(fonts_with_name_tag));
  RecordProperty("fonts_with_class", std::to_string(fonts_with_class));
  RecordProperty("info_fonts", std::to_string(info_fonts));
  RecordProperty("text_rows_with_font_class", std::to_string(text_rows_with_font_class));
  RecordProperty("reasonless_refusals", std::to_string(reasonless_refusals));
  RecordProperty("states", std::to_string(states));
  RecordProperty("rows", std::to_string(rows));
  RecordProperty("rows_with_rect", std::to_string(rows_with_rect));
  RecordProperty("scripted_movies", std::to_string(scripted_movies));
  RecordProperty("flagged_rows", std::to_string(flagged_rows));
  RecordProperty("duplicate_rows", std::to_string(duplicate_rows));
  RecordProperty("layout_hash", hex(corpus.value()));
  EXPECT_GT(movies, 0u);
  EXPECT_GT(exported, 0u);
  EXPECT_EQ(reasonless_refusals, 0u);
}
} // namespace test_swf_layout_real

namespace test_swf_census_real {
namespace {

/* Scope must be every Programs movie, assets and tutorials included; paths must use backslashes. */
bool is_programs_movie(const std::string& path) {
  if (lower_extension(path) != ".swf") {
    return false;
  }
  std::string lowered = path;
  for (char& ch : lowered) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return lowered.find("programs\\") != std::string::npos;
}

std::string manifest_game_build(const std::string& manifest) {
  constexpr std::string_view marker = "# game_build ";
  const std::size_t at = manifest.find(marker);
  if (at == std::string::npos) {
    return {};
  }
  const std::size_t begin = at + marker.size();
  const std::size_t end = manifest.find('\n', begin);
  return manifest.substr(begin, end == std::string::npos ? std::string::npos : end - begin);
}

std::string read_text_file(const std::filesystem::path& path) {
  const std::vector<std::byte> bytes = read_file(path);
  std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  /* The manifest must stay LF; a CR must not turn a content check into a line-ending one. */
  text.erase(std::remove(text.begin(), text.end(), '\r'), text.end());
  return text;
}

/* Only the build line may change; every committed row must stay comparable on another build. */
std::string with_game_build(const std::string& manifest, std::string_view game_build) {
  constexpr std::string_view marker = "# game_build ";
  const std::size_t at = manifest.find(marker);
  if (at == std::string::npos) {
    return manifest;
  }
  const std::size_t begin = at + marker.size();
  const std::size_t end = manifest.find('\n', begin);
  return manifest.substr(0, begin) + std::string{game_build} +
         (end == std::string::npos ? std::string{} : manifest.substr(end));
}

/* A mismatch must name the first differing line; both whole manifests must not be dumped. */
std::string first_text_difference(const std::string& actual, const std::string& expected) {
  std::size_t actual_at = 0;
  std::size_t expected_at = 0;
  std::size_t line = 1;
  while (actual_at <= actual.size() || expected_at <= expected.size()) {
    const std::size_t actual_end = actual.find('\n', actual_at);
    const std::size_t expected_end = expected.find('\n', expected_at);
    const std::size_t actual_stop = actual_end == std::string::npos ? actual.size() : actual_end;
    const std::size_t expected_stop =
        expected_end == std::string::npos ? expected.size() : expected_end;
    const std::string_view actual_line(actual.data() + actual_at, actual_stop - actual_at);
    const std::string_view expected_line(expected.data() + expected_at, expected_stop - expected_at);
    if (actual_line != expected_line) {
      return "line " + std::to_string(line) + ": census has \"" +
             std::string{actual_line.substr(0, 160)} + "\" but the manifest has \"" +
             std::string{expected_line.substr(0, 160)} + "\"";
    }
    if (actual_end == std::string::npos && expected_end == std::string::npos) {
      return "no differing line, but the lengths differ (census " + std::to_string(actual.size()) +
             ", manifest " + std::to_string(expected.size()) + ")";
    }
    if (actual_end == std::string::npos || expected_end == std::string::npos) {
      return "line " + std::to_string(line) + ": one text ends where the other continues";
    }
    actual_at = actual_end + 1;
    expected_at = expected_end + 1;
    ++line;
  }
  return "no difference";
}

bool ends_with(const std::string& value, std::string_view suffix) {
  return value.size() >= suffix.size() &&
         value.compare(value.size() - suffix.size(), suffix.size(), suffix) == 0;
}

}  // namespace

TEST(SwfCensusReal, MatchesTheCommittedProgramManifest) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const std::filesystem::path data_dir(dir);
  const GameBuild build = detect_game_build(data_dir);
  record_game_build(build);

  const auto archive_path = data_dir / "Fallout4 - Interface.ba2";
  if (!std::filesystem::exists(archive_path)) {
    GTEST_SKIP() << "no Fallout4 - Interface.ba2 in FO4_DATA_DIR";
  }
  const fo4::archive::Ba2GeneralArchive archive = fo4::archive::read_ba2_general_file(archive_path);

  std::vector<fo4::swf::MovieCensus> movies;
  std::size_t blocks = 0;
  std::size_t parsed = 0;
  for (const fo4::archive::Ba2GeneralEntry& entry : archive.entries) {
    if (!is_programs_movie(entry.path)) {
      continue;
    }
    const std::vector<std::byte> bytes = fo4::archive::extract_ba2_general_entry(entry);
    const fo4::swf::SwfReadResult result = fo4::swf::read_swf(bytes);
    ASSERT_TRUE(result.ok()) << entry.path << ": " << fo4::swf::status_name(result.status) << " "
                             << result.message;
    movies.push_back(fo4::swf::census_movie(entry.path, result.file));
    blocks += movies.back().abc_blocks;
    parsed += movies.back().parsed_blocks;
  }
  ASSERT_FALSE(movies.empty()) << "no Programs movies in " << archive_path.string();
  std::sort(movies.begin(), movies.end(),
            [](const fo4::swf::MovieCensus& left, const fo4::swf::MovieCensus& right) {
              return left.movie < right.movie;
            });

  RecordProperty("program_movies", std::to_string(movies.size()));
  RecordProperty("abc_blocks", std::to_string(blocks));
  RecordProperty("abc_parsed", std::to_string(parsed));

  EXPECT_EQ(blocks, parsed) << "a Programs ABC block failed to parse";
  for (const std::string_view program :
       {"AtomicCommand", "GJ_Defrag", "Grognak", "PipFall", "RedMenace", "TurretHack",
        "ZetaInvaders"}) {
    const std::string suffix = "\\" + std::string{program} + ".swf";
    EXPECT_TRUE(std::any_of(movies.begin(), movies.end(),
                            [&suffix](const fo4::swf::MovieCensus& movie) {
                              return ends_with(movie.movie, suffix);
                            }))
        << "the archive has no Programs movie named " << program;
  }
  for (const fo4::swf::MovieCensus& movie : movies) {
    /* GrognakAssets ships no bytecode at all, so only a movie with blocks must reference names. */
    if (movie.abc_blocks != 0) {
      EXPECT_FALSE(movie.references.empty()) << movie.movie << " referenced no engine names";
    }
  }

  const std::string text = fo4::swf::census_text(movies, build.file_version);
  const std::filesystem::path manifest_path =
      std::filesystem::path{FO4_TESTDATA_DIR} / "swf" / "program_census.txt";
  ASSERT_TRUE(std::filesystem::exists(manifest_path)) << manifest_path.string();
  const std::string manifest = read_text_file(manifest_path);
  const std::string manifest_build = manifest_game_build(manifest);
  RecordProperty("manifest_game_build", manifest_build);

  /* OG 1.10.163.0 and NG 1.10.984.0 must give identical rows; another build must only check invariants. */
  static constexpr std::array<std::string_view, 2> k_verified{"1.10.163.0", "1.10.984.0"};
  const bool verified =
      std::find(k_verified.begin(), k_verified.end(), build.file_version) != k_verified.end();
  if (!verified) {
    RecordProperty("manifest_build_unverified",
                   manifest_build + " manifest vs " + build.file_version + " data folder");
    return;
  }
  const std::string expected = with_game_build(manifest, build.file_version);
  if (text != expected) {
    ADD_FAILURE() << "census differs from " << manifest_path.string() << " at "
                  << first_text_difference(text, expected);
  }
}
} // namespace test_swf_census_real

namespace test_swf_fonts_real {
namespace {

std::size_t count_fonts(const fo4::swf::SwfFile& file, std::size_t& layout_fonts,
                        std::size_t& total_glyphs) {
  std::size_t fonts = 0;
  layout_fonts = 0;
  total_glyphs = 0;
  for (const fo4::swf::SwfTag& tag : file.tags) {
    if (!tag.font.has_value()) {
      continue;
    }
    ++fonts;
    if (tag.font->has_layout) {
      ++layout_fonts;
    }
    total_glyphs += tag.font->glyph_count;
  }
  return fonts;
}

TEST(SwfFontsReal, DecodesEmbeddedFontProgramsAndInterfaceFonts) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const std::filesystem::path data_dir(dir);
  const GameBuild build = detect_game_build(data_dir);
  record_game_build(build);
  const auto archive_path = data_dir / "Fallout4 - Interface.ba2";
  if (!std::filesystem::exists(archive_path)) {
    GTEST_SKIP() << "no Fallout4 - Interface.ba2 in FO4_DATA_DIR";
  }
  const fo4::archive::Ba2GeneralArchive archive = fo4::archive::read_ba2_general_file(archive_path);
  std::size_t movies = 0;
  std::size_t fonts = 0;
  std::size_t layout_fonts = 0;
  std::size_t total_glyphs = 0;
  std::vector<std::string> decoded;
  for (const fo4::archive::Ba2GeneralEntry& entry : archive.entries) {
    if (!entry.path.ends_with("fonts_programs.swf") && !entry.path.ends_with("fonts_en.swf")) {
      continue;
    }
    const fo4::swf::SwfReadResult read =
        fo4::swf::read_swf(fo4::archive::extract_ba2_general_entry(entry));
    if (!read.ok()) {
      continue;
    }
    ++movies;
    std::size_t movie_layout = 0;
    std::size_t movie_glyphs = 0;
    const std::size_t movie_fonts = count_fonts(read.file, movie_layout, movie_glyphs);
    fonts += movie_fonts;
    layout_fonts += movie_layout;
    total_glyphs += movie_glyphs;
    decoded.push_back(entry.path + " fonts=" + std::to_string(movie_fonts) + " glyphs=" +
                      std::to_string(movie_glyphs));
    for (const fo4::swf::SwfTag& tag : read.file.tags) {
      if (tag.font.has_value() && tag.font->has_layout && !tag.font->advances.empty()) {
        EXPECT_EQ(tag.font->advances.size(), tag.font->glyph_count);
        ASSERT_FALSE(tag.font->glyph_codes.empty());
      }
    }
  }
  RecordProperty("font_movies", std::to_string(movies));
  RecordProperty("fonts", std::to_string(fonts));
  RecordProperty("layout_fonts", std::to_string(layout_fonts));
  RecordProperty("total_glyphs", std::to_string(total_glyphs));
  std::string summary;
  for (const std::string& line : decoded) {
    summary += line + "; ";
  }
  RecordProperty("decoded", summary.substr(0, 2000));
  ASSERT_GT(movies, 0u) << "no font movies in " << archive_path.string();
  EXPECT_GT(fonts, 0u) << summary;
  EXPECT_GT(layout_fonts, 0u) << summary;
  EXPECT_GT(total_glyphs, 100u) << summary;
}

}  // namespace
} // namespace test_swf_fonts_real
