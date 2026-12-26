#include "fo4/environment/environment.hpp"
#include "fo4/patchers/patcher_ini.hpp"
#include "byte_helpers.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace {

namespace patchers = fo4::patchers;
using patchers::Diagnostic;
using patchers::Document;
using patchers::Format;
using patchers::Severity;

struct Acbs {
  std::uint32_t flags{0};
  std::uint16_t level{0};
};

struct Rec {
  std::string signature;
  std::uint32_t form_id{0};
  std::string editor_id;
  std::vector<std::pair<std::string, std::uint32_t>> links{};
  std::optional<Acbs> acbs{};
};

std::vector<std::byte> make_plugin(std::uint32_t tes4_flags, const std::vector<std::string>& masters,
                                   const std::vector<Rec>& records) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", tes4_flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(records.size()));
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto& master : masters) {
    fo4::test::write_subrecord(out, "MAST", fo4::test::zstr(master));
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);

  std::vector<std::string> order;
  for (const auto& record : records) {
    if (std::find(order.begin(), order.end(), record.signature) == order.end()) order.push_back(record.signature);
  }
  for (const auto& signature : order) {
    const auto group = fo4::test::begin_group(out, signature, 0);
    for (const auto& record : records) {
      if (record.signature != signature) continue;
      const auto header = fo4::test::begin_record(out, record.signature, 0, record.form_id);
      fo4::test::write_subrecord(out, "EDID", fo4::test::zstr(record.editor_id));
      if (record.acbs) {
        fo4::test::ByteWriter data;
        data.u32(record.acbs->flags);
        data.u16(0);
        data.u16(record.acbs->level);
        for (int i = 0; i < 6; ++i) data.u16(0);
        fo4::test::write_subrecord(out, "ACBS", data.bytes);
      }
      for (const auto& [link_signature, id] : record.links) {
        fo4::test::ByteWriter link;
        link.u32(id);
        fo4::test::write_subrecord(out, link_signature, link.bytes);
      }
      fo4::test::end_record(out, header);
    }
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}

std::string describe(const std::vector<Diagnostic>& diagnostics) {
  std::string out;
  for (const auto& diagnostic : diagnostics) {
    out += std::to_string(diagnostic.line) + ":" + diagnostic.code + " ";
  }
  return out;
}

const Diagnostic* find(const std::vector<Diagnostic>& diagnostics, std::size_t line, std::string_view code) {
  for (const auto& diagnostic : diagnostics) {
    if (diagnostic.line == line && diagnostic.code == code) return &diagnostic;
  }
  return nullptr;
}

std::vector<Diagnostic> syntax(Format format, std::string_view text) {
  return Document::parse(format, text).syntax_diagnostics();
}

const std::vector<std::string>& round_trip_samples() {
  static const std::vector<std::string> samples = [] {
    std::vector<std::string> out{"",
                                 "\n",
                                 "\r\n",
                                 "no newline",
                                 "a\nb",
                                 "a\r\nb\r\n",
                                 "a\r\nb\nc\r\n",
                                 "\xEF\xBB\xBF"
                                 "x=y\r\n",
                                 "\xEF\xBB\xBF",
                                 "   \t \n  indented = 1  \n",
                                 "; comment\n// other\n\n\n",
                                 std::string("bin\0ary=\xFF\xFE|\n", 12),
                                 "lone\rcr\n",
                                 "[Forms\n",
                                 "[]\n",
                                 "=\n",
                                 "|||\n",
                                 ":::\n",
                                 "key=:\n",
                                 "filterByRaces=Base.esm|000800:spellsToAdd=Base.esm|000803  \r\n// note\r\n",
                                 "Spell = 0x803~Base.esm|NONE|NONE|25/50|F|2|75\n",
                                 "[Forms|TestLocation]\r\nTestScrap|TestScrapB|pos(1/2,3,4)|chanceR(40)\r\n"};
    std::string all_bytes;
    for (int value = 0; value < 256; ++value) all_bytes += static_cast<char>(value);
    out.push_back(all_bytes);
    return out;
  }();
  return samples;
}

class PatcherIniEnvTest : public ::testing::Test {
protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_patcher_ini_" + std::to_string(id));
    std::filesystem::create_directories(root_);
    const auto base = write(
        "Base.esm", make_plugin(0x1, {},
                                {{"RACE", 0x800, "HumanRace"},
                                 {"KYWD", 0x801, "ActorTypeNPC"},
                                 {"AVIF", 0x802, "StrengthAV"},
                                 {"SPEL", 0x803, "HealSpell"},
                                 {"WEAP", 0x804, "TestRifle"},
                                 {"AMMO", 0x805, "Ammo556"},
                                 {"PERK", 0x806, "TestPerk"},
                                 {"MISC", 0x807, "TestScrap"},
                                 {"STAT", 0x808, "TestStatic"},
                                 {"LCTN", 0x809, "TestLocation"},
                                 {"ARMO", 0x80A, "TestArmor"},
                                 {"MISC", 0x80B, "TestScrapB"},
                                 {"AMMO", 0x80C, "Ammo762"},
                                 {"NPC_", 0x80D, "RaiderNPC", {{"RNAM", 0x800}, {"KWDA", 0x801}}},
                                 {"NPC_", 0x80E, "DogNPC"},
                                 {"REFR", 0x80F, "ScrapRef", {{"NAME", 0x807}}},
                                 {"NPC_", 0x810, "ScavNPC", {{"RNAM", 0x800}}, Acbs{0x1u, 12}},
                                 {"NPC_", 0x811, "VaultNPC", {{"RNAM", 0x800}}, Acbs{0x20u, 30}},
                                 {"NPC_", 0x812, "ScaledNPC", {{"RNAM", 0x800}}, Acbs{0x80u, 1}},
                                 {"FLST", 0x813, "RaceList", {{"LNAM", 0x800}}}}));
    const auto light = write("Light.esl", make_plugin(0x200, {"Base.esm"}, {{"MISC", 0x01000801, "LightScrap"}}));
    const auto mod = write("Mod.esp", make_plugin(0, {"Base.esm"},
                                                  {{"MISC", 0x00000807, "TestScrap"}, {"MISC", 0x01000800, "ModScrap"}}));
    const std::vector<std::filesystem::path> ordered{base, light, mod};
    env_.emplace(fo4::env::Environment::load(ordered));
  }

  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }

  std::filesystem::path write(std::string_view name, const std::vector<std::byte>& bytes) {
    const auto path = root_ / std::string(name);
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return path;
  }

  std::vector<Diagnostic> check(Format format, std::string_view text) const {
    return patchers::validate(Document::parse(format, text), &*env_);
  }

  patchers::PreviewResult preview(Format format, std::string_view text, patchers::PreviewLimits limits = {}) const {
    return patchers::preview(Document::parse(format, text), *env_, limits);
  }

  std::filesystem::path root_;
  std::optional<fo4::env::Environment> env_;
};

}  // namespace

// Detects: a writer that must keep every byte, because a normalising rewrite would silently reformat a modder's whole file on save.
TEST(PatcherIniRoundTrip, EveryFormatReproducesEveryByte) {
  for (const auto format : {Format::robco, Format::spid, Format::bos}) {
    for (const auto& sample : round_trip_samples()) {
      const auto document = Document::parse(format, sample);
      EXPECT_EQ(document.serialize(), sample) << "format " << patchers::format_name(format);
      static_cast<void>(patchers::validate(document, nullptr));
    }
  }
}

// Detects: an edit that must touch only its own line, so CRLF lines, the BOM and the unterminated last line stay as they were.
TEST(PatcherIniRoundTrip, EditsKeepTheOtherLinesAndTheLineEndings) {
  auto document = Document::parse(Format::robco, "a=b\r\nc=d");
  document.append_line("e=f");
  EXPECT_EQ(document.serialize(), "a=b\r\nc=d\r\ne=f\r\n");

  auto mixed = Document::parse(Format::robco, "a\r\nb\nc");
  mixed.replace_line(1, "B");
  EXPECT_EQ(mixed.serialize(), "a\r\nB\nc");
  mixed.remove_line(0);
  EXPECT_EQ(mixed.serialize(), "B\nc");
  mixed.insert_line(1, "X");
  EXPECT_EQ(mixed.serialize(), "B\nX\nc");

  auto bom = Document::parse(Format::bos, "\xEF\xBB\xBF"
                                          "[Forms]\n");
  bom.append_line("A|B");
  EXPECT_EQ(bom.serialize(),
            "\xEF\xBB\xBF"
            "[Forms]\nA|B\n");

  auto empty = Document::parse(Format::spid, "");
  empty.append_line("Spell = X");
  EXPECT_EQ(empty.serialize(), "Spell = X\n");
}

// Detects: an edit that must re-derive the entries, because stale diagnostics would keep flagging a line the user already fixed.
TEST(PatcherIniRoundTrip, ReplacingALineRefreshesItsDiagnostics) {
  auto document = Document::parse(Format::robco, "bogus\n");
  EXPECT_NE(find(document.syntax_diagnostics(), 1, "malformed_segment"), nullptr);
  document.replace_line(0, "spellsToAdd=Base.esm|000803");
  EXPECT_TRUE(document.syntax_diagnostics().empty()) << describe(document.syntax_diagnostics());
}

TEST(PatcherIniRoundTrip, FormatIsRecognisedFromTheFileName) {
  EXPECT_EQ(patchers::format_from_filename("C:/mods/Foo_DISTR.ini").value(), Format::spid);
  EXPECT_EQ(patchers::format_from_filename("Foo_swap.INI").value(), Format::bos);
  EXPECT_FALSE(patchers::format_from_filename("Foo.ini").has_value());
  EXPECT_EQ(patchers::parse_format_name(" RobCo ").value(), Format::robco);
  EXPECT_FALSE(patchers::parse_format_name("other").has_value());
}

// Detects: a RobCo parser that must treat ':' as the segment separator and ',' as the item separator, or one line would lose its filters.
TEST(PatcherIniRobco, ParsesSegmentsItemsAndAssignedValues) {
  const auto document = Document::parse(
      Format::robco, "filterByRaces=Base.esm|000800:changeAVIFS=Base.esm|000802=10,Base.esm|000802=0x10\n");
  ASSERT_EQ(document.lines().size(), 1u);
  const auto* entry = std::get_if<patchers::RobcoEntry>(&document.lines()[0].parsed);
  ASSERT_NE(entry, nullptr);
  ASSERT_EQ(entry->segments.size(), 2u);
  EXPECT_EQ(entry->segments[0].key, "filterByRaces");
  ASSERT_EQ(entry->segments[0].items.size(), 1u);
  EXPECT_EQ(entry->segments[0].items[0].form.plugin, "Base.esm");
  EXPECT_EQ(entry->segments[0].items[0].form.id, 0x800u);
  ASSERT_EQ(entry->segments[1].items.size(), 2u);
  EXPECT_EQ(entry->segments[1].items[0].assigned.value_or(-1.0), 10.0);
  EXPECT_EQ(entry->segments[1].items[1].assigned.value_or(-1.0), 16.0);
  EXPECT_TRUE(document.syntax_diagnostics().empty()) << describe(document.syntax_diagnostics());
}

// Detects: comments that must pass through, documented keys that must not be flagged, and a misspelt key that must be.
TEST(PatcherIniRobco, CommentsAndUnknownKeysAreNotErrors) {
  const auto diagnostics = syntax(Format::robco, "// note\n; other\n\nfutureKey=abc\nvalue=10:fullName=X:weight=2\n");
  ASSERT_EQ(diagnostics.size(), 1u) << describe(diagnostics);
  EXPECT_EQ(diagnostics[0].line, 4u);
  EXPECT_EQ(diagnostics[0].code, "unknown_key");
  EXPECT_EQ(diagnostics[0].severity, Severity::warning);
  const auto document = Document::parse(Format::robco, "keywordsToAdd=Base.esm|000801,Base.esm|000802:value=5\n");
  const auto* entry = std::get_if<patchers::RobcoEntry>(&document.lines()[0].parsed);
  ASSERT_NE(entry, nullptr);
  EXPECT_EQ(entry->segments[0].items.size(), 2u);
  EXPECT_TRUE(entry->segments[1].items.empty());
}

// Detects: the key=:Plugin|ID continuation that must join the previous key instead of failing as a stray segment.
TEST(PatcherIniRobco, ValueAfterAnEmptyKeyContinuesTheKey) {
  const auto document = Document::parse(Format::robco, "filterByRaces=:Base.esm|000800\n");
  EXPECT_TRUE(document.syntax_diagnostics().empty()) << describe(document.syntax_diagnostics());
  const auto* entry = std::get_if<patchers::RobcoEntry>(&document.lines()[0].parsed);
  ASSERT_NE(entry, nullptr);
  ASSERT_EQ(entry->segments.size(), 1u);
  EXPECT_EQ(entry->segments[0].items.size(), 1u);
}

// Detects: syntax problems that must be reported with the line and the exact column range to underline.
TEST(PatcherIniRobco, SyntaxFindingsCarryLineAndSpan) {
  const auto diagnostics = syntax(Format::robco, "spellsToAdd=Base.esm|000803\nfilterByRaces=Base.esm\n");
  const auto* malformed = find(diagnostics, 2, "malformed_form");
  ASSERT_NE(malformed, nullptr) << describe(diagnostics);
  EXPECT_EQ(malformed->severity, Severity::error);
  EXPECT_EQ(malformed->span.begin, 14u);
  EXPECT_EQ(malformed->span.end, 22u);
  EXPECT_NE(find(syntax(Format::robco, "filterByRaces=\n"), 1, "empty_value"), nullptr);
  EXPECT_NE(find(syntax(Format::robco, "changeAVIFS=Base.esm|000802=abc\n"), 1, "bad_number"), nullptr);
  EXPECT_NE(find(syntax(Format::robco, "justtext\n"), 1, "malformed_segment"), nullptr);
}

// Detects: a validator that must stay silent on a correct line, because false positives teach users to ignore the panel.
TEST_F(PatcherIniEnvTest, RobcoCleanLineHasNoFindings) {
  const auto diagnostics =
      check(Format::robco, "filterByRaces=Base.esm|000800:spellsToAdd=Base.esm|000803\nchangeAVIFS=Base.esm|000802=5\n");
  EXPECT_TRUE(diagnostics.empty()) << describe(diagnostics);
}

// Detects: a plugin missing from the load order that must be an error on the exact item, not silently accepted.
TEST_F(PatcherIniEnvTest, RobcoPluginNotInLoadOrder) {
  const auto diagnostics = check(Format::robco, "filterByRaces=Missing.esp|000800\n");
  const auto* found = find(diagnostics, 1, "plugin_not_loaded");
  ASSERT_NE(found, nullptr) << describe(diagnostics);
  EXPECT_EQ(found->severity, Severity::error);
  EXPECT_EQ(found->span.begin, 14u);
  EXPECT_EQ(found->span.end, 32u);
}

// Detects: a key whose value must be a record of the documented type, such as a keyword filter that names a race.
TEST_F(PatcherIniEnvTest, RobcoWrongRecordTypeNamesTheExpectedType) {
  const auto diagnostics = check(Format::robco, "filterByKeywords=Base.esm|000800\nsetNewAmmo=Light.esl|000801\n");
  const auto* keyword = find(diagnostics, 1, "wrong_record_type");
  ASSERT_NE(keyword, nullptr) << describe(diagnostics);
  EXPECT_EQ(keyword->severity, Severity::error);
  EXPECT_NE(keyword->message.find("KYWD"), std::string::npos);
  EXPECT_NE(keyword->message.find("RACE"), std::string::npos);
  ASSERT_NE(find(diagnostics, 2, "wrong_record_type"), nullptr) << describe(diagnostics);
}

// Detects: an id that must be looked up in the plugin it names, so a typo'd local id reports unresolved instead of passing.
TEST_F(PatcherIniEnvTest, RobcoUnresolvedAndOversizedIds) {
  const auto diagnostics = check(Format::robco, "spellsToAdd=Base.esm|000FFF\nspellsToAdd=Base.esm|1FFFFFFFF\n");
  EXPECT_NE(find(diagnostics, 1, "unresolved_form"), nullptr) << describe(diagnostics);
  EXPECT_NE(find(diagnostics, 2, "bad_hex"), nullptr) << describe(diagnostics);
}

// Detects: a light plugin id above 0xFFF that must be flagged, because the game would read a different record.
TEST_F(PatcherIniEnvTest, RobcoLightPluginIndexOutOfRange) {
  const auto diagnostics = check(Format::robco, "spellsToAdd=Light.esl|001000\n");
  const auto* found = find(diagnostics, 1, "light_index_out_of_range");
  ASSERT_NE(found, nullptr) << describe(diagnostics);
  EXPECT_EQ(found->severity, Severity::error);
}

// Detects: an attribute entry that must carry =value, since the line does nothing without it.
TEST_F(PatcherIniEnvTest, RobcoChangeAvifsNeedsAValue) {
  const auto diagnostics = check(Format::robco, "changeAVIFS=Base.esm|000802\n");
  const auto* found = find(diagnostics, 1, "missing_value");
  ASSERT_NE(found, nullptr) << describe(diagnostics);
  EXPECT_EQ(found->severity, Severity::error);
}

// Detects: duplicate and conflicting lines that must be reported on the later line and point back at the earlier one.
TEST_F(PatcherIniEnvTest, RobcoDuplicateAndConflictingLines) {
  const auto duplicate = check(Format::robco, "spellsToAdd=Base.esm|000803\nspellsToAdd=Base.esm|000803\n");
  const auto* repeated = find(duplicate, 2, "duplicate_line");
  ASSERT_NE(repeated, nullptr) << describe(duplicate);
  EXPECT_NE(repeated->message.find("line 1"), std::string::npos);
  EXPECT_EQ(find(duplicate, 1, "duplicate_line"), nullptr);

  const auto ammo = check(Format::robco,
                          "filterByRaces=Base.esm|000800:setNewAmmo=Base.esm|000805\n"
                          "filterByRaces=Base.esm|000800:setNewAmmo=Base.esm|00080C\n");
  EXPECT_NE(find(ammo, 2, "conflicting_line"), nullptr) << describe(ammo);
  EXPECT_EQ(find(ammo, 2, "duplicate_line"), nullptr);

  const auto values = check(Format::robco,
                            "filterByRaces=Base.esm|000800:changeAVIFS=Base.esm|000802=10\n"
                            "filterByRaces=Base.esm|000800:changeAVIFS=Base.esm|000802=20\n");
  EXPECT_NE(find(values, 2, "conflicting_line"), nullptr) << describe(values);

  const auto different_filter = check(Format::robco,
                                      "filterByRaces=Base.esm|000800:setNewAmmo=Base.esm|000805\n"
                                      "filterByKeywords=Base.esm|000801:setNewAmmo=Base.esm|00080C\n");
  EXPECT_EQ(find(different_filter, 2, "conflicting_line"), nullptr) << describe(different_filter);
}

// Detects: NPC, projectile and explosion keys that must be known, with form keys type-checked.
TEST_F(PatcherIniEnvTest, RobcoNpcProjectileAndExplosionKeys) {
  const auto known = check(Format::robco,
                           "filterByNpcs=Base.esm|00080D:perksToAdd=Base.esm|000806:keywordsToAdd=Base.esm|000801\n"
                           "filterByMgefsOr=Base.esm|000803:filterByType=pistol:speedMult=1.5:range=300\n"
                           "filterByProjectiles=Base.esm|000800:targetKeywordsToAdd=Base.esm|000801:filterByBipedSlots=33,34\n");
  EXPECT_NE(find(known, 2, "wrong_record_type"), nullptr) << describe(known);
  EXPECT_NE(find(known, 3, "wrong_record_type"), nullptr) << describe(known);
  EXPECT_EQ(find(known, 1, "wrong_record_type"), nullptr) << describe(known);
  EXPECT_EQ(std::count_if(known.begin(), known.end(), [](const Diagnostic& d) { return d.code == "unknown_key"; }), 0)
      << describe(known);
  const auto wrong = check(Format::robco, "perksToAdd=Base.esm|000803\n");
  const auto* perk = find(wrong, 1, "wrong_record_type");
  ASSERT_NE(perk, nullptr) << describe(wrong);
  EXPECT_NE(perk->message.find("PERK"), std::string::npos);
}

// Detects: a validate call without an environment that must report only syntax findings and never fail.
TEST_F(PatcherIniEnvTest, ValidateWithoutAnEnvironmentReportsSyntaxOnly) {
  const auto document = Document::parse(Format::robco, "spellsToAdd=Missing.esp|000803\nfilterByRaces=Base.esm\n");
  const auto diagnostics = patchers::validate(document, nullptr);
  EXPECT_EQ(diagnostics.size(), document.syntax_diagnostics().size());
  EXPECT_EQ(find(diagnostics, 1, "plugin_not_loaded"), nullptr);
  EXPECT_NE(find(diagnostics, 2, "malformed_form"), nullptr);
}

// Detects: output that must be ordered by line, since the editor lists findings top to bottom.
TEST_F(PatcherIniEnvTest, FindingsAreSortedByLine) {
  const auto diagnostics = check(Format::robco,
                                 "spellsToAdd=Base.esm|000803\nspellsToAdd=Missing.esp|000803\nbogus\n"
                                 "spellsToAdd=Base.esm|000803\n");
  ASSERT_GE(diagnostics.size(), 3u);
  for (std::size_t i = 1; i < diagnostics.size(); ++i) EXPECT_LE(diagnostics[i - 1].line, diagnostics[i].line);
}

// Detects: a SPID parser that must read the pipe layout, the 25/50 level range, traits and the optional fields in order.
TEST(PatcherIniSpid, ParsesTheDocumentedLayout) {
  const auto document = Document::parse(Format::spid, "Spell = HealSpell|Bob,Alice|ActorTypeNPC|25/50|F|2|75\n");
  const auto* entry = std::get_if<patchers::SpidEntry>(&document.lines()[0].parsed);
  ASSERT_NE(entry, nullptr);
  EXPECT_EQ(entry->type, "Spell");
  EXPECT_TRUE(entry->known_type);
  EXPECT_EQ(entry->form.kind, patchers::FormRefKind::editor_id);
  ASSERT_EQ(entry->strings.size(), 2u);
  EXPECT_EQ(entry->strings[1], "Alice");
  ASSERT_EQ(entry->forms.size(), 1u);
  ASSERT_TRUE(entry->level.has_value());
  EXPECT_EQ(entry->level->min, 25);
  EXPECT_EQ(entry->level->max.value_or(-1), 50);
  EXPECT_EQ(entry->traits, "F");
  ASSERT_EQ(entry->trait_list.size(), 1u);
  EXPECT_EQ(entry->trait_list[0].letter, 'F');
  EXPECT_FALSE(entry->trait_list[0].negated);
  EXPECT_EQ(entry->count.value_or(-1), 2);
  EXPECT_DOUBLE_EQ(entry->chance.value_or(-1), 75);
  EXPECT_TRUE(document.syntax_diagnostics().empty()) << describe(document.syntax_diagnostics());
}

// Detects: level, skill, trait, count and chance columns that must parse as SPID-F4 reads them.
TEST(PatcherIniSpid, LevelsSkillsTraitsCountAndChance) {
  const auto document = Document::parse(
      Format::spid, "Spell = HealSpell|NONE|NONE|10/20,StrengthAV(5/15.5),0x802~Base.esm(30)|M/-U/S/-C/L|1-3|12.5\n"
                    "Spell = HealSpell|NONE|NONE|20/\n");
  const auto* entry = std::get_if<patchers::SpidEntry>(&document.lines()[0].parsed);
  ASSERT_NE(entry, nullptr);
  ASSERT_TRUE(entry->level.has_value());
  EXPECT_EQ(entry->level->min, 10);
  EXPECT_EQ(entry->level->max.value_or(-1), 20);
  ASSERT_EQ(entry->skill_levels.size(), 2u);
  EXPECT_EQ(entry->skill_levels[0].actor_value.kind, patchers::FormRefKind::editor_id);
  EXPECT_EQ(entry->skill_levels[0].actor_value.text, "StrengthAV");
  EXPECT_DOUBLE_EQ(entry->skill_levels[0].min, 5);
  EXPECT_DOUBLE_EQ(entry->skill_levels[0].max.value_or(-1), 15.5);
  EXPECT_EQ(entry->skill_levels[1].actor_value.kind, patchers::FormRefKind::form_id);
  EXPECT_DOUBLE_EQ(entry->skill_levels[1].min, 30);
  EXPECT_FALSE(entry->skill_levels[1].max.has_value());
  ASSERT_EQ(entry->trait_list.size(), 5u);
  EXPECT_EQ(entry->trait_list[1].letter, 'U');
  EXPECT_TRUE(entry->trait_list[1].negated);
  EXPECT_EQ(entry->count.value_or(-1), 1);
  EXPECT_EQ(entry->count_max.value_or(-1), 3);
  EXPECT_DOUBLE_EQ(entry->chance.value_or(-1), 12.5);
  const auto* open = std::get_if<patchers::SpidEntry>(&document.lines()[1].parsed);
  ASSERT_NE(open, nullptr);
  ASSERT_TRUE(open->level.has_value());
  EXPECT_EQ(open->level->min, 20);
  EXPECT_FALSE(open->level->max.has_value());
  EXPECT_TRUE(document.syntax_diagnostics().empty()) << describe(document.syntax_diagnostics());
}

// Detects: filter terms that must keep AND, exclusion and plugin names apart.
TEST(PatcherIniSpid, FormFiltersKeepPluginNamesAndNegation) {
  const auto document = Document::parse(Format::spid, "Spell = HealSpell|NONE|HumanRace+Base.esm,-Mod.esp\n");
  const auto* entry = std::get_if<patchers::SpidEntry>(&document.lines()[0].parsed);
  ASSERT_NE(entry, nullptr);
  ASSERT_EQ(entry->forms.size(), 3u);
  EXPECT_EQ(entry->forms[0].kind, patchers::FormRefKind::editor_id);
  EXPECT_EQ(entry->forms[1].kind, patchers::FormRefKind::plugin_name);
  EXPECT_EQ(entry->forms[1].plugin, "Base.esm");
  EXPECT_FALSE(entry->forms[1].negated);
  EXPECT_EQ(entry->forms[2].kind, patchers::FormRefKind::plugin_name);
  EXPECT_TRUE(entry->forms[2].negated);
  EXPECT_TRUE(document.syntax_diagnostics().empty()) << describe(document.syntax_diagnostics());
}

// Detects: a form column that must accept 0xID~Plugin.esp and a bare 0xID, and NONE that must leave a column empty.
TEST(PatcherIniSpid, FormStylesAndNone) {
  const auto document = Document::parse(Format::spid, "Item = 0x807~Base.esm|NONE|NONE|NONE|NONE|NONE|50\nItem = 0x807\n");
  const auto* first = std::get_if<patchers::SpidEntry>(&document.lines()[0].parsed);
  const auto* second = std::get_if<patchers::SpidEntry>(&document.lines()[1].parsed);
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);
  EXPECT_EQ(first->form.kind, patchers::FormRefKind::form_id);
  EXPECT_EQ(first->form.plugin, "Base.esm");
  EXPECT_EQ(first->form.id, 0x807u);
  EXPECT_TRUE(first->strings.empty());
  EXPECT_TRUE(first->forms.empty());
  EXPECT_FALSE(first->level.has_value());
  EXPECT_DOUBLE_EQ(first->chance.value_or(-1), 50);
  EXPECT_TRUE(second->form.plugin.empty());
  EXPECT_TRUE(document.syntax_diagnostics().empty()) << describe(document.syntax_diagnostics());
}

// Detects: range, number and shape errors that must be reported, and a type outside the SPID set that must be flagged.
TEST(PatcherIniSpid, SyntaxFindings) {
  EXPECT_NE(find(syntax(Format::spid, "Spell = HealSpell|NONE|NONE|50/25\n"), 1, "level_range"), nullptr);
  EXPECT_NE(find(syntax(Format::spid, "Spell = HealSpell|NONE|NONE|a/b\n"), 1, "bad_level"), nullptr);
  EXPECT_NE(find(syntax(Format::spid, "Spell = HealSpell|NONE|NONE|StrengthAV(a)\n"), 1, "bad_level"), nullptr);
  EXPECT_NE(find(syntax(Format::spid, "Spell = HealSpell|NONE|NONE|StrengthAV(9/3)\n"), 1, "level_range"), nullptr);
  EXPECT_NE(find(syntax(Format::spid, "Spell = HealSpell|NONE|NONE|5,10\n"), 1, "multiple_levels"), nullptr);
  EXPECT_NE(find(syntax(Format::spid, "Spell = HealSpell|NONE|NONE|NONE|T\n"), 1, "bad_trait"), nullptr);
  EXPECT_NE(find(syntax(Format::spid, "Spell = HealSpell|NONE|NONE|NONE|M/F\n"), 1, "conflicting_traits"), nullptr);
  EXPECT_NE(find(syntax(Format::spid, "Spell = HealSpell|NONE|NONE|NONE|U/-U\n"), 1, "conflicting_traits"), nullptr);
  EXPECT_NE(find(syntax(Format::spid, "Spell = HealSpell|NONE|NONE|NONE|M/-M\n"), 1, "conflicting_traits"), nullptr);
  EXPECT_EQ(find(syntax(Format::spid, "Spell = HealSpell|NONE|NONE|NONE|M/-F/U/-S\n"), 1, "conflicting_traits"), nullptr);
  EXPECT_NE(find(syntax(Format::spid, "Spell = HealSpell|NONE|NONE|NONE|NONE|3-1\n"), 1, "count_range"), nullptr);
  EXPECT_NE(find(syntax(Format::spid, "Package = Foo|NONE|NONE|NONE|NONE|1-2\n"), 1, "package_index"), nullptr);
  EXPECT_NE(find(syntax(Format::spid, "Spell = HealSpell|NONE|NONE|NONE|NONE|NONE|50!\n"), 1, "bad_number"), nullptr);
  EXPECT_NE(find(syntax(Format::spid, "Spell = HealSpell|-a+b\n"), 1, "mixed_modifiers"), nullptr);
  EXPECT_NE(find(syntax(Format::spid, "FinalOutfit = Foo\n"), 1, "unknown_type"), nullptr);
  EXPECT_EQ(find(syntax(Format::spid, "LevSpell = Foo\n"), 1, "unknown_type"), nullptr);
  EXPECT_NE(find(syntax(Format::spid, "Spell = HealSpell|NONE|NONE|NONE|NONE|NONE|150\n"), 1, "chance_range"), nullptr);
  EXPECT_NE(find(syntax(Format::spid, "Spell = HealSpell|NONE|NONE|NONE|NONE|x\n"), 1, "bad_number"), nullptr);
  EXPECT_NE(find(syntax(Format::spid, "Spell = 0xZZ\n"), 1, "malformed_form"), nullptr);
  EXPECT_NE(find(syntax(Format::spid, "Spell = NONE\n"), 1, "missing_form"), nullptr);

  const auto unknown = syntax(Format::spid, "Shout = Foo\n");
  ASSERT_EQ(unknown.size(), 1u) << describe(unknown);
  EXPECT_EQ(unknown[0].code, "unknown_type");
  EXPECT_EQ(unknown[0].severity, Severity::warning);
  EXPECT_TRUE(syntax(Format::spid, "Package = Foo\nSleepOutfit = Bar\nForm = Baz\n").empty());

  const auto document = Document::parse(Format::spid, "Spell HealSpell\n");
  EXPECT_EQ(document.lines()[0].kind, patchers::LineKind::unrecognized);
  EXPECT_NE(find(document.syntax_diagnostics(), 1, "malformed_line"), nullptr);
}

// Detects: the distributed form that must be checked by type, with a hard error for spells and perks and a warning for items.
TEST_F(PatcherIniEnvTest, SpidMainFormTypeChecks) {
  const auto clean = check(Format::spid,
                           "Spell = HealSpell\nSpell = 0x803~Base.esm\nSpell = 0x803\nPerk = TestPerk\nItem = TestRifle\n"
                           "Item = 0xFE000801\n");
  EXPECT_TRUE(clean.empty()) << describe(clean);

  const auto wrong = check(Format::spid, "Spell = TestRifle\nPerk = HealSpell\nItem = HealSpell\n");
  const auto* spell = find(wrong, 1, "wrong_record_type");
  const auto* perk = find(wrong, 2, "wrong_record_type");
  const auto* item = find(wrong, 3, "wrong_record_type");
  ASSERT_NE(spell, nullptr) << describe(wrong);
  ASSERT_NE(perk, nullptr) << describe(wrong);
  ASSERT_NE(item, nullptr) << describe(wrong);
  EXPECT_EQ(spell->severity, Severity::error);
  EXPECT_EQ(perk->severity, Severity::error);
  EXPECT_EQ(item->severity, Severity::warning);
}

// Detects: plugin, id and load-index problems on the distributed form that must be errors the user can act on.
TEST_F(PatcherIniEnvTest, SpidMissingPluginUnresolvedAndIndexRange) {
  const auto diagnostics =
      check(Format::spid, "Spell = 0x803~Gone.esp\nSpell = 0x803~Base.esm|NONE\nSpell = 0xFFF~Base.esm\nSpell = 0x7F000803\n"
                          "Spell = NoSuchSpell\nSpell = 0x1000~Light.esl\n");
  const auto* missing = find(diagnostics, 1, "plugin_not_loaded");
  ASSERT_NE(missing, nullptr) << describe(diagnostics);
  EXPECT_EQ(missing->severity, Severity::error);
  EXPECT_NE(find(diagnostics, 3, "unresolved_form"), nullptr) << describe(diagnostics);
  EXPECT_NE(find(diagnostics, 4, "load_index_out_of_range"), nullptr) << describe(diagnostics);
  EXPECT_NE(find(diagnostics, 5, "unresolved_form"), nullptr) << describe(diagnostics);
  EXPECT_NE(find(diagnostics, 6, "light_index_out_of_range"), nullptr) << describe(diagnostics);
}

// Detects: an optional-mod filter that must only warn, because SPID skips filters it cannot find.
TEST_F(PatcherIniEnvTest, SpidUnresolvedFilterIsOnlyAWarning) {
  const auto diagnostics = check(Format::spid, "Spell = HealSpell|NONE|MissingKeyword\n");
  const auto* found = find(diagnostics, 1, "unresolved_form");
  ASSERT_NE(found, nullptr) << describe(diagnostics);
  EXPECT_EQ(found->severity, Severity::warning);
  EXPECT_EQ(std::count_if(diagnostics.begin(), diagnostics.end(),
                          [](const Diagnostic& d) { return d.severity == Severity::error; }),
            0);
}

// Detects: unknown types that must not be validated, and every SPID and RobCo form key that must check its record type.
TEST_F(PatcherIniEnvTest, SpidUnknownTypeIsNotValidated) {
  const auto diagnostics = check(Format::spid, "Shout = NoSuchThing\n");
  ASSERT_EQ(diagnostics.size(), 1u) << describe(diagnostics);
  EXPECT_EQ(diagnostics[0].code, "unknown_type");

  const auto typed = check(Format::spid, "Keyword = ActorTypeNPC\nKeyword = HealSpell\nForm = TestScrap\nSkin = TestArmor\n");
  EXPECT_EQ(find(typed, 1, "wrong_record_type"), nullptr) << describe(typed);
  EXPECT_NE(find(typed, 2, "wrong_record_type"), nullptr) << describe(typed);
  EXPECT_EQ(find(typed, 2, "wrong_record_type")->severity, Severity::error);
  EXPECT_EQ(typed.size(), 1u) << describe(typed);

  const auto robco = check(Format::robco, "keywordsToAdd=Base.esm|000803:filterByArmors=Base.esm|00080A:value=3\n");
  ASSERT_EQ(robco.size(), 1u) << describe(robco);
  EXPECT_EQ(robco[0].code, "wrong_record_type");
  EXPECT_NE(robco[0].message.find("KYWD"), std::string::npos);
}

// Detects: the same form given different counts or chances for the same filters that must be reported as a conflict.
TEST_F(PatcherIniEnvTest, SpidDuplicateAndConflict) {
  const auto duplicate = check(Format::spid, "Spell = HealSpell\nSpell = HealSpell\n");
  EXPECT_NE(find(duplicate, 2, "duplicate_line"), nullptr) << describe(duplicate);

  const auto conflict = check(Format::spid,
                              "Spell = HealSpell|NONE|NONE|NONE|NONE|1|100\nSpell = HealSpell|NONE|NONE|NONE|NONE|2|100\n"
                              "Spell = HealSpell|NONE|ActorTypeNPC|NONE|NONE|2|100\n");
  EXPECT_NE(find(conflict, 2, "conflicting_line"), nullptr) << describe(conflict);
  EXPECT_EQ(find(conflict, 3, "conflicting_line"), nullptr) << describe(conflict);
}

// Detects: skill actor values, plugin names, new keywords and LevSpell that must be checked.
TEST_F(PatcherIniEnvTest, SpidSkillPluginKeywordAndLevSpellChecks) {
  const auto clean = check(Format::spid, "Spell = HealSpell|NONE|Base.esm,-Mod.esp|NONE|NONE\n"
                                         "Spell = HealSpell|NONE|NONE|StrengthAV(5/15)\n");
  EXPECT_TRUE(clean.empty()) << describe(clean);

  const auto wrong_skill = check(Format::spid, "Spell = HealSpell|NONE|NONE|TestScrap(5)\n");
  const auto* skill = find(wrong_skill, 1, "wrong_record_type");
  ASSERT_NE(skill, nullptr) << describe(wrong_skill);
  EXPECT_EQ(skill->severity, Severity::warning);
  const auto missing_skill = check(Format::spid, "Spell = HealSpell|NONE|NONE|NoSuchAV(5)\n");
  ASSERT_NE(find(missing_skill, 1, "unresolved_form"), nullptr) << describe(missing_skill);
  EXPECT_EQ(find(missing_skill, 1, "unresolved_form")->severity, Severity::warning);

  const auto gone = check(Format::spid, "Spell = HealSpell|NONE|Gone.esp\n");
  const auto* plugin = find(gone, 1, "plugin_not_loaded");
  ASSERT_NE(plugin, nullptr) << describe(gone);
  EXPECT_EQ(plugin->severity, Severity::warning);

  const auto created = check(Format::spid, "Keyword = BrandNewKeyword\n");
  const auto* keyword = find(created, 1, "creates_keyword");
  ASSERT_NE(keyword, nullptr) << describe(created);
  EXPECT_EQ(keyword->severity, Severity::info);
  EXPECT_EQ(created.size(), 1u) << describe(created);

  const auto lev = check(Format::spid, "LevSpell = HealSpell\n");
  EXPECT_NE(find(lev, 1, "wrong_record_type"), nullptr) << describe(lev);

  const auto id_filter = check(Format::spid, "Spell = HealSpell|NONE|0x80D~Base.esm\n");
  EXPECT_TRUE(id_filter.empty()) << describe(id_filter);

  const auto keyword_filter = check(Format::spid, "Spell = HealSpell|NONE|ActorTypeNPC,RaceList\n");
  EXPECT_TRUE(keyword_filter.empty()) << describe(keyword_filter);
}

// Detects: count ranges and decimal chances that must count in the conflict check.
TEST_F(PatcherIniEnvTest, SpidConflictsSeeCountRangesAndDecimalChances) {
  const auto ranges = check(Format::spid, "Item = TestScrap|NONE|NONE|NONE|NONE|1-3|50\nItem = TestScrap|NONE|NONE|NONE|NONE|1-4|50\n");
  EXPECT_NE(find(ranges, 2, "conflicting_line"), nullptr) << describe(ranges);
  const auto chances = check(Format::spid, "Item = TestScrap|NONE|NONE|NONE|NONE|1|12.5\nItem = TestScrap|NONE|NONE|NONE|NONE|1|12.6\n");
  EXPECT_NE(find(chances, 2, "conflicting_line"), nullptr) << describe(chances);
}

// Detects: a swapper parser that must read sections, filters, transforms with a/b ranges and the chance forms.
TEST(PatcherIniBos, ParsesSectionsTransformsAndChance) {
  const auto document = Document::parse(
      Format::bos, "[Forms|TestLocation,TestCell]\n0x808~Base.esm|0x807~Base.esm,TestScrapB|pos(1/2,3,4),scale(2)|chanceR(40)\n");
  const auto* header = std::get_if<patchers::BosHeader>(&document.lines()[0].parsed);
  ASSERT_NE(header, nullptr);
  EXPECT_EQ(header->section, patchers::BosSection::forms);
  ASSERT_EQ(header->filters.size(), 2u);
  const auto* entry = std::get_if<patchers::BosEntry>(&document.lines()[1].parsed);
  ASSERT_NE(entry, nullptr);
  EXPECT_EQ(entry->section, patchers::BosSection::forms);
  EXPECT_EQ(entry->filters.size(), 2u);
  EXPECT_EQ(entry->original.plugin, "Base.esm");
  ASSERT_EQ(entry->swaps.size(), 2u);
  ASSERT_EQ(entry->transforms.size(), 2u);
  EXPECT_EQ(entry->transforms[0].name, "pos");
  EXPECT_EQ(entry->transforms[0].values.size(), 4u);
  EXPECT_FALSE(entry->transforms_none);
  ASSERT_TRUE(entry->chance.has_value());
  EXPECT_EQ(entry->chance->mode, 'R');
  EXPECT_EQ(entry->chance->percent, 40);
  EXPECT_TRUE(document.syntax_diagnostics().empty()) << describe(document.syntax_diagnostics());
}

// Detects: Properties sections, negated conditions, hex flags and decimal chances that must parse clean.
TEST(PatcherIniBos, PropertiesNegatedConditionsFlagsAndDecimalChances) {
  const auto document = Document::parse(
      Format::bos, "[Properties|-TestLocation,TestCell]\nTestScrap|flags(0x40,8),flagsC(0x1)|chanceL(12.5)\n");
  const auto* header = std::get_if<patchers::BosHeader>(&document.lines()[0].parsed);
  ASSERT_NE(header, nullptr);
  EXPECT_EQ(header->section, patchers::BosSection::transforms);
  ASSERT_EQ(header->filters.size(), 2u);
  EXPECT_TRUE(header->filters[0].negated);
  EXPECT_EQ(header->filters[0].text, "TestLocation");
  EXPECT_FALSE(header->filters[1].negated);
  const auto* entry = std::get_if<patchers::BosEntry>(&document.lines()[1].parsed);
  ASSERT_NE(entry, nullptr);
  ASSERT_EQ(entry->conditions.size(), 2u);
  EXPECT_TRUE(entry->conditions[0].negated);
  ASSERT_EQ(entry->transforms.size(), 2u);
  EXPECT_TRUE(entry->transforms[0].well_formed);
  ASSERT_TRUE(entry->chance.has_value());
  EXPECT_EQ(entry->chance->mode, 'L');
  EXPECT_DOUBLE_EQ(entry->chance->percent, 12.5);
  EXPECT_TRUE(document.syntax_diagnostics().empty()) << describe(document.syntax_diagnostics());

  EXPECT_NE(find(syntax(Format::bos, "[Properties]\nTestScrap|flags(xyz)\n"), 2, "bad_flag"), nullptr);
  EXPECT_NE(find(syntax(Format::bos, "[Properties]\nTestScrap|flags()\n"), 2, "bad_flag"), nullptr);
  EXPECT_NE(find(syntax(Format::bos, "[forms]\nTestScrap|TestScrapB\n"), 1, "section_case"), nullptr);

  const auto commented = Document::parse(Format::bos, "[Forms]\n# note\nTestScrap|TestScrapB\n");
  EXPECT_EQ(commented.lines()[1].kind, patchers::LineKind::comment);
  EXPECT_TRUE(commented.syntax_diagnostics().empty()) << describe(commented.syntax_diagnostics());
}

// Detects: syntax rules that must be enforced, such as transform arity, chance range and entries with no swap.
TEST(PatcherIniBos, SyntaxFindings) {
  const auto head = std::string("[Forms]\n");
  EXPECT_NE(find(syntax(Format::bos, head + "0x808~Base.esm|0x807~Base.esm|pos(1,2)\n"), 2, "transform_arity"), nullptr);
  EXPECT_NE(find(syntax(Format::bos, head + "0x808~Base.esm|0x807~Base.esm|foo(1)\n"), 2, "unknown_transform"), nullptr);
  EXPECT_NE(find(syntax(Format::bos, head + "0x808~Base.esm|0x807~Base.esm|pos(a,b,c)\n"), 2, "bad_number"), nullptr);
  EXPECT_NE(find(syntax(Format::bos, head + "0x808~Base.esm|0x807~Base.esm|NONE|chanceX(5)\n"), 2, "bad_chance"), nullptr);
  EXPECT_NE(find(syntax(Format::bos, head + "0x808~Base.esm|0x807~Base.esm|NONE|chance(150)\n"), 2, "chance_range"), nullptr);
  EXPECT_NE(find(syntax(Format::bos, head + "TestScrap\n"), 2, "missing_field"), nullptr);
  EXPECT_NE(find(syntax(Format::bos, "[Forms\n"), 1, "malformed_header"), nullptr);
}

// Detects: unknown sections and lines before any header that must not be validated as swaps.
TEST(PatcherIniBos, UnknownSectionAndEntryOutsideSection) {
  const auto other = syntax(Format::bos, "[Other]\nanything|goes\n");
  ASSERT_EQ(other.size(), 1u) << describe(other);
  EXPECT_EQ(other[0].code, "unknown_section");
  const auto outside = syntax(Format::bos, "A|B\n");
  ASSERT_EQ(outside.size(), 1u) << describe(outside);
  EXPECT_EQ(outside[0].code, "entry_outside_section");
}

// Detects: Properties and negated conditions that must pass, and a conditional References section that must warn.
TEST_F(PatcherIniEnvTest, BosPropertiesNegatedConditionsAndConditionalReferences) {
  const auto clean = check(Format::bos,
                           "[Properties]\nTestScrap|pos(1,2,3)|chance(12.5)\n[Properties|-TestLocation]\nTestScrap|scale(2)\n"
                           "[Forms|-TestLocation]\nTestScrap|TestScrap|pos(1,2,3)\n");
  EXPECT_TRUE(clean.empty()) << describe(clean);

  const auto references = check(Format::bos, "[References|TestLocation]\nTestScrap|TestScrapB\n");
  const auto* found = find(references, 1, "conditional_references");
  ASSERT_NE(found, nullptr) << describe(references);
  EXPECT_EQ(found->severity, Severity::warning);

  const auto bare = check(Format::bos, "[References]\nScrapRef|TestScrapB\n");
  EXPECT_EQ(find(bare, 1, "conditional_references"), nullptr) << describe(bare);

  const auto missing = check(Format::bos, "[Forms|-NoSuchLoc]\nTestScrap|TestScrapB\n");
  const auto* condition = find(missing, 1, "unresolved_form");
  ASSERT_NE(condition, nullptr) << describe(missing);
  EXPECT_EQ(condition->severity, Severity::warning);

  const auto sums = check(Format::bos, "[Forms]\nTestScrap|TestScrapB|NONE|chance(60.5)\nTestScrap|TestArmor|NONE|chance(60.5)\n");
  EXPECT_NE(find(sums, 3, "chance_over_100"), nullptr) << describe(sums);
}

// Detects: a swapper line that must stay silent when both objects exist, including a filtered section and a transform line.
TEST_F(PatcherIniEnvTest, BosCleanLinesHaveNoFindings) {
  const auto diagnostics = check(Format::bos,
                                 "[Forms]\nTestScrap|TestScrapB\n[Forms|TestLocation]\n0x807~Base.esm|0x80B~Base.esm|NONE|chanceS(50)\n"
                                 "[Transforms]\nTestScrap|pos(1,2,3),scale(2)\n");
  EXPECT_TRUE(diagnostics.empty()) << describe(diagnostics);
}

// Detects: an original or swap that must resolve in the load order, with the section filters checked too.
TEST_F(PatcherIniEnvTest, BosUnresolvedAndFilterFindings) {
  const auto diagnostics = check(Format::bos,
                                 "[Forms]\nNoSuchThing|TestScrap\nTestScrap|0x80B~Gone.esp\n"
                                 "[Forms|TestArmor]\nTestScrap|TestScrapB\n[Forms|NoSuchLoc]\nTestScrap|TestScrapB\n");
  const auto* original = find(diagnostics, 2, "unresolved_form");
  ASSERT_NE(original, nullptr) << describe(diagnostics);
  EXPECT_EQ(original->severity, Severity::error);
  EXPECT_NE(find(diagnostics, 3, "plugin_not_loaded"), nullptr) << describe(diagnostics);
  EXPECT_NE(find(diagnostics, 4, "wrong_record_type"), nullptr) << describe(diagnostics);
  EXPECT_NE(find(diagnostics, 6, "unresolved_form"), nullptr) << describe(diagnostics);
}

// Detects: a [References] original that must be a placed reference, and static swaps that must warn.
TEST_F(PatcherIniEnvTest, BosReferenceTypeStaticsAndNoOpSwaps) {
  const auto references = check(Format::bos, "[References]\nTestScrap|TestScrapB\n");
  const auto* wrong = find(references, 2, "wrong_record_type");
  ASSERT_NE(wrong, nullptr) << describe(references);
  EXPECT_EQ(wrong->severity, Severity::error);

  const auto statics = check(Format::bos, "[Forms]\nTestScrap|TestStatic\nTestStatic|TestScrap\nTestScrap|TestScrap\n");
  const auto* to_static = find(statics, 2, "precombine_swap");
  ASSERT_NE(to_static, nullptr) << describe(statics);
  EXPECT_EQ(to_static->severity, Severity::warning);
  EXPECT_NE(find(statics, 3, "precombine_swap"), nullptr) << describe(statics);
  EXPECT_NE(find(statics, 4, "no_op_swap"), nullptr) << describe(statics);
}

// Detects: chances that must add up per original, so two 60 percent swaps for one object are reported.
TEST_F(PatcherIniEnvTest, BosChancesOverOneHundredPercent) {
  const auto diagnostics = check(Format::bos,
                                 "[Forms]\nTestScrap|TestScrapB|NONE|chance(60)\nTestScrap|TestArmor|NONE|chance(60)\n"
                                 "TestScrapB|TestArmor|NONE|chance(60)\n");
  EXPECT_EQ(find(diagnostics, 2, "chance_over_100"), nullptr) << describe(diagnostics);
  EXPECT_NE(find(diagnostics, 3, "chance_over_100"), nullptr) << describe(diagnostics);
  EXPECT_EQ(find(diagnostics, 4, "chance_over_100"), nullptr) << describe(diagnostics);
}

// Detects: byte-equal lines that must be reported as duplicates, only inside the same section.
TEST_F(PatcherIniEnvTest, BosDuplicateLinesStayWithinASection) {
  const auto diagnostics =
      check(Format::bos, "[Forms]\nTestScrap|TestScrapB\nTestScrap|TestScrapB\n[Forms|TestLocation]\nTestScrap|TestScrapB\n");
  EXPECT_NE(find(diagnostics, 3, "duplicate_line"), nullptr) << describe(diagnostics);
  EXPECT_EQ(find(diagnostics, 5, "duplicate_line"), nullptr) << describe(diagnostics);
}

// Detects: the formatter that must build exactly the documented syntax so the add-entry form never writes a bad line.
TEST(PatcherIniFormat, BuildsTheDocumentedLines) {
  const auto robco = patchers::format_entry(
      Format::robco, {{"filterByRaces", "Base.esm|000800"}, {"spellsToAdd", " Base.esm|000803 "}});
  ASSERT_TRUE(robco.ok()) << robco.error;
  EXPECT_EQ(robco.line, "filterByRaces=Base.esm|000800:spellsToAdd=Base.esm|000803");
  EXPECT_FALSE(patchers::format_entry(Format::robco, {{"spellsToAdd", "a:b"}}).ok());
  EXPECT_FALSE(patchers::format_entry(Format::robco, {}).ok());

  EXPECT_EQ(patchers::format_entry(Format::spid, {{"type", "Spell"}, {"form", "0x803~Base.esm"}, {"chance", "50"}}).line,
            "Spell = 0x803~Base.esm|NONE|NONE|NONE|NONE|NONE|50");
  EXPECT_EQ(patchers::format_entry(Format::spid, {{"type", "Spell"}, {"form", "HealSpell"}}).line, "Spell = HealSpell");
  EXPECT_EQ(patchers::format_entry(Format::spid, {{"type", "Item"}, {"form", "TestRifle"}, {"count", "2"}}).line,
            "Item = TestRifle|NONE|NONE|NONE|NONE|2");
  EXPECT_FALSE(patchers::format_entry(Format::spid, {{"type", "Spell"}}).ok());
  EXPECT_FALSE(patchers::format_entry(Format::spid, {{"type", "Spell"}, {"form", "A|B"}}).ok());

  EXPECT_EQ(patchers::format_entry(Format::bos, {{"section", "Forms"}, {"original", "A"}, {"swaps", "B,C"}}).line, "A|B,C");
  EXPECT_EQ(patchers::format_entry(Format::bos, {{"section", "Forms"},
                                                 {"original", "A"},
                                                 {"swaps", "B"},
                                                 {"chance", "chance(50)"}})
                .line,
            "A|B|NONE|chance(50)");
  EXPECT_EQ(patchers::format_entry(Format::bos, {{"section", "Transforms"}, {"original", "A"}, {"transforms", "pos(1,2,3)"}}).line,
            "A|pos(1,2,3)");
  EXPECT_FALSE(patchers::format_entry(Format::bos, {{"section", "Forms"}, {"original", "A"}}).ok());
  EXPECT_FALSE(patchers::format_entry(Format::bos, {{"section", "Other"}, {"original", "A"}, {"swaps", "B"}}).ok());
}

// Detects: a formatter and parser that must agree, because a generated line the parser rejects would be saved as an error.
TEST(PatcherIniFormat, FormattedLinesParseWithoutFindings) {
  const std::vector<std::pair<Format, patchers::FieldList>> cases{
      {Format::robco, {{"filterByRaces", "Base.esm|000800"}, {"changeAVIFS", "Base.esm|000802=5"}}},
      {Format::spid,
       {{"type", "Spell"}, {"form", "0x803~Base.esm"}, {"forms", "ActorTypeNPC"}, {"level", "10/20"}, {"chance", "50"}}},
      {Format::bos, {{"section", "Forms"}, {"original", "A"}, {"swaps", "B"}, {"transforms", "pos(1,2,3)"}, {"chance", "chanceL(25)"}}},
      {Format::bos, {{"section", "Transforms"}, {"original", "A"}, {"transforms", "scale(2)"}}}};
  for (const auto& [format, fields] : cases) {
    auto document = Document::parse(format, "");
    const auto result = patchers::add_entry(document, fields);
    ASSERT_TRUE(result.ok()) << result.error;
    const auto reparsed = Document::parse(format, document.serialize());
    std::vector<Diagnostic> errors;
    for (const auto& diagnostic : reparsed.syntax_diagnostics()) {
      if (diagnostic.severity != Severity::info) errors.push_back(diagnostic);
    }
    EXPECT_TRUE(errors.empty()) << patchers::format_name(format) << ": " << describe(errors);
  }
}

// Detects: a new swap that must land under its own section header, and a missing header that must be created with a blank line.
TEST(PatcherIniFormat, AddEntryFindsOrCreatesTheBosSection) {
  auto document = Document::parse(Format::bos, "[Forms]\nA|B\n\n[Transforms]\nC|pos(1,2,3)\n");
  ASSERT_TRUE(patchers::add_entry(document, {{"section", "Forms"}, {"original", "X"}, {"swaps", "Y"}}).ok());
  EXPECT_EQ(document.serialize(), "[Forms]\nA|B\nX|Y\n\n[Transforms]\nC|pos(1,2,3)\n");

  ASSERT_TRUE(patchers::add_entry(document, {{"section", "References"}, {"original", "R"}, {"swaps", "S"}}).ok());
  EXPECT_EQ(document.serialize(), "[Forms]\nA|B\nX|Y\n\n[Transforms]\nC|pos(1,2,3)\n\n[References]\nR|S\n");

  ASSERT_TRUE(patchers::add_entry(document,
                                  {{"section", "Forms"}, {"original", "P"}, {"swaps", "Q"}, {"filters", "TestLocation"}})
                  .ok());
  EXPECT_NE(document.serialize().find("[Forms|TestLocation]\nP|Q\n"), std::string::npos);
  EXPECT_NE(document.serialize().find("[Forms]\nA|B\nX|Y\n"), std::string::npos);

  auto robco = Document::parse(Format::robco, "// header\r\n");
  ASSERT_TRUE(patchers::add_entry(robco, {{"spellsToAdd", "Base.esm|000803"}}).ok());
  EXPECT_EQ(robco.serialize(), "// header\r\nspellsToAdd=Base.esm|000803\r\n");
}

// Detects: a preview that must show the winning record of the load order, here the plugin that overrides the object.
TEST_F(PatcherIniEnvTest, PreviewListsTheWinningRecordsOfEachEntry) {
  const auto result = preview(Format::spid, "; comment\nItem = 0x807~Base.esm|NONE|ActorTypeNPC|NONE|NONE|NONE|40\n");
  ASSERT_EQ(result.entries.size(), 1u);
  EXPECT_EQ(result.total_entries, 1u);
  EXPECT_FALSE(result.truncated);
  const auto& entry = result.entries[0];
  EXPECT_EQ(entry.line, 2u);
  EXPECT_NE(entry.summary.find("Item"), std::string::npos);
  EXPECT_NE(entry.summary.find("40%"), std::string::npos);
  ASSERT_EQ(entry.targets.size(), 3u);
  EXPECT_EQ(entry.targets[2].role, "NPC");
  EXPECT_EQ(entry.targets[2].editor_id, "RaiderNPC");
  EXPECT_EQ(entry.targets[0].role, "Item");
  EXPECT_EQ(entry.targets[0].plugin, "Mod.esp");
  EXPECT_EQ(entry.targets[0].editor_id, "TestScrap");
  EXPECT_EQ(entry.targets[0].signature, "MISC");
  EXPECT_EQ(entry.targets[0].form_key, fo4::FormKey::parse("000807:Base.esm").to_string());
  EXPECT_EQ(entry.targets[1].role, "filter");
  EXPECT_EQ(entry.targets[1].signature, "KYWD");
  EXPECT_EQ(entry.targets[1].plugin, "Base.esm");
}

// Detects: references that match nothing, which must appear as a note rather than vanish from the preview.
TEST_F(PatcherIniEnvTest, PreviewNotesWhatItCannotFind) {
  const auto result = preview(Format::spid, "Spell = 0x803~Base.esm|NONE|MissingKw\n");
  ASSERT_EQ(result.entries.size(), 1u);
  EXPECT_EQ(result.entries[0].targets.size(), 1u);
  ASSERT_EQ(result.entries[0].notes.size(), 2u);
  EXPECT_NE(result.entries[0].notes[0].find("MissingKw"), std::string::npos);
  EXPECT_NE(result.entries[0].notes[1].find("not listed"), std::string::npos);
}

// Detects: a swap section whose preview must list the original and every swap, and name the filter that limits it.
TEST_F(PatcherIniEnvTest, PreviewCoversRobcoAndBosEntries) {
  const auto robco = preview(Format::robco, "filterByRaces=Base.esm|000800:spellsToAdd=Base.esm|000803\n");
  ASSERT_EQ(robco.entries.size(), 1u);
  ASSERT_EQ(robco.entries[0].targets.size(), 2u);
  EXPECT_EQ(robco.entries[0].targets[0].role, "filterByRaces");
  EXPECT_EQ(robco.entries[0].targets[0].signature, "RACE");
  EXPECT_EQ(robco.entries[0].targets[1].signature, "SPEL");

  const auto bos = preview(Format::bos, "[Forms|TestLocation]\nTestScrap|TestScrapB\n");
  ASSERT_EQ(bos.entries.size(), 1u);
  EXPECT_EQ(bos.entries[0].line, 2u);
  ASSERT_EQ(bos.entries[0].targets.size(), 3u);
  EXPECT_EQ(bos.entries[0].targets[0].role, "original");
  EXPECT_EQ(bos.entries[0].targets[1].role, "swap");
  ASSERT_EQ(bos.entries[0].notes.size(), 1u);
  EXPECT_NE(bos.entries[0].notes[0].find("TestLocation"), std::string::npos);
}

// Detects: a SPID preview that must list the NPCs its string and form filters select, with AND, OR and exclusion.
TEST_F(PatcherIniEnvTest, PreviewResolvesSpidFiltersToNpcs) {
  const auto npcs = [&](std::string_view line) {
    std::vector<std::string> out;
    const auto result = preview(Format::spid, line);
    for (const auto& target : result.entries.at(0).targets) {
      if (target.role == "NPC") out.push_back(target.editor_id);
    }
    return out;
  };
  using Names = std::vector<std::string>;
  EXPECT_EQ(npcs("Spell = HealSpell|NONE|ActorTypeNPC\n"), Names{"RaiderNPC"});
  EXPECT_EQ(npcs("Spell = HealSpell|NONE|-ActorTypeNPC\n"), (Names{"DogNPC", "ScavNPC", "VaultNPC", "ScaledNPC"}));
  EXPECT_EQ(npcs("Spell = HealSpell|NONE|HumanRace+ActorTypeNPC,DogNPC\n"), (Names{"RaiderNPC", "DogNPC"}));
  EXPECT_EQ(npcs("Spell = HealSpell|*dog\n"), Names{"DogNPC"});
  EXPECT_EQ(npcs("Spell = HealSpell|actortypenpc\n"), Names{"RaiderNPC"});
  EXPECT_EQ(npcs("Spell = HealSpell\n").size(), 5u);

  const auto level = preview(Format::spid, "Spell = HealSpell|NONE|HumanRace|5/10\n").entries.at(0);
  EXPECT_EQ(level.total_targets, 4u);
  ASSERT_EQ(level.notes.size(), 2u);
  EXPECT_NE(level.notes[0].find("level"), std::string::npos);
  const auto wrong = preview(Format::spid, "Spell = HealSpell|NONE|TestScrap\n").entries.at(0);
  EXPECT_EQ(wrong.total_targets, 2u);
  ASSERT_EQ(wrong.notes.size(), 1u);
  EXPECT_NE(wrong.notes[0].find("TestScrap"), std::string::npos);
}

// Detects: level and trait filters that must be applied from ACBS data, with caveats noted.
TEST_F(PatcherIniEnvTest, PreviewAppliesLevelAndTraitFilters) {
  const auto run = [&](std::string_view line) {
    std::vector<std::string> out;
    const auto result = preview(Format::spid, line);
    for (const auto& target : result.entries.at(0).targets) {
      if (target.role == "NPC") out.push_back(target.editor_id);
    }
    return out;
  };
  using Names = std::vector<std::string>;
  EXPECT_EQ(run("Spell = HealSpell|NONE|HumanRace|10/20\n"), (Names{"RaiderNPC", "ScavNPC", "ScaledNPC"}));
  EXPECT_EQ(run("Spell = HealSpell|NONE|HumanRace|25/\n"), (Names{"RaiderNPC", "VaultNPC", "ScaledNPC"}));
  EXPECT_EQ(run("Spell = HealSpell|NONE|HumanRace|NONE|F\n"), (Names{"RaiderNPC", "ScavNPC"}));
  EXPECT_EQ(run("Spell = HealSpell|NONE|HumanRace|NONE|-F\n"), (Names{"RaiderNPC", "VaultNPC", "ScaledNPC"}));
  EXPECT_EQ(run("Spell = HealSpell|NONE|HumanRace|NONE|M/U\n"), (Names{"RaiderNPC", "VaultNPC"}));
  EXPECT_EQ(run("Spell = HealSpell|NONE|HumanRace|NONE|-U\n"), (Names{"RaiderNPC", "ScavNPC", "ScaledNPC"}));
  EXPECT_EQ(run("Spell = HealSpell|NONE|HumanRace|NONE|L\n"), (Names{"RaiderNPC", "ScavNPC", "VaultNPC", "ScaledNPC"}));

  const auto notes = preview(Format::spid, "Spell = HealSpell|NONE|HumanRace|5/10|C\n").entries.at(0).notes;
  const auto has = [&](std::string_view needle) {
    return std::any_of(notes.begin(), notes.end(), [&](const std::string& note) { return note.find(needle) != std::string::npos; });
  };
  EXPECT_TRUE(has("templated"));
  EXPECT_TRUE(has("PC Level Mult"));
  EXPECT_TRUE(has("C and L traits"));

  const auto skill = preview(Format::spid, "Spell = HealSpell|NONE|HumanRace|StrengthAV(5/10)\n").entries.at(0);
  ASSERT_FALSE(skill.notes.empty());
  EXPECT_NE(skill.notes.back().find("skill"), std::string::npos);
  EXPECT_EQ(run("Spell = HealSpell|NONE|HumanRace|StrengthAV(5/10)\n").size(), 4u);
}

// Detects: plugin filters, form lists and count or chance ranges that the preview must read.
TEST_F(PatcherIniEnvTest, PreviewReadsPluginFiltersFormListsAndRanges) {
  const auto run = [&](std::string_view line) {
    std::vector<std::string> out;
    const auto result = preview(Format::spid, line);
    for (const auto& target : result.entries.at(0).targets) {
      if (target.role == "NPC") out.push_back(target.editor_id);
    }
    return out;
  };
  using Names = std::vector<std::string>;
  EXPECT_EQ(run("Spell = HealSpell|NONE|Base.esm\n").size(), 5u);
  EXPECT_EQ(run("Spell = HealSpell|NONE|0x80D~Base.esm\n"), Names{"RaiderNPC"});
  EXPECT_EQ(run("Spell = HealSpell|NONE|-0x80D~Base.esm\n").size(), 4u);
  EXPECT_TRUE(run("Spell = HealSpell|NONE|Mod.esp\n").empty());
  EXPECT_TRUE(run("Spell = HealSpell|NONE|-Base.esm\n").empty());
  EXPECT_EQ(run("Spell = HealSpell|NONE|RaceList\n"), (Names{"RaiderNPC", "ScavNPC", "VaultNPC", "ScaledNPC"}));
  EXPECT_EQ(run("Spell = HealSpell|NONE|-RaceList\n"), Names{"DogNPC"});

  const auto plugin_only = preview(Format::spid, "Spell = HealSpell|NONE|Base.esm\n").entries.at(0);
  const auto filters = std::count_if(plugin_only.targets.begin(), plugin_only.targets.end(),
                                     [](const auto& target) { return target.role == "filter"; });
  EXPECT_EQ(filters, 0);
  EXPECT_TRUE(std::none_of(plugin_only.notes.begin(), plugin_only.notes.end(),
                           [](const std::string& note) { return note.find("not in the load order") != std::string::npos; }));

  const auto summary = preview(Format::spid, "Item = TestScrap|NONE|NONE|NONE|NONE|1-3|12.5\n").entries.at(0).summary;
  EXPECT_NE(summary.find("12.5%"), std::string::npos) << summary;
  EXPECT_NE(summary.find("count 1-3"), std::string::npos) << summary;
}

// Detects: a negated non-cell condition that must keep every placed reference and say so.
TEST_F(PatcherIniEnvTest, PreviewNotesNegatedBosConditionsThatAreNotCells) {
  const auto entry = preview(Format::bos, "[Forms|-TestLocation]\nTestScrap|TestScrapB\n").entries.at(0);
  ASSERT_EQ(entry.targets.size(), 3u);
  EXPECT_EQ(entry.targets[2].role, "placed reference");
  ASSERT_EQ(entry.notes.size(), 1u);
  EXPECT_NE(entry.notes[0].find("-TestLocation"), std::string::npos);

  const auto properties = preview(Format::bos, "[Properties]\nTestScrap|pos(1,2,3)|chance(12.5)\n").entries.at(0);
  EXPECT_NE(properties.summary.find("Transform"), std::string::npos);
  EXPECT_NE(properties.summary.find("12.5%"), std::string::npos) << properties.summary;
}

// Detects: a Forms swap whose preview must list every placed reference of the original base object.
TEST_F(PatcherIniEnvTest, PreviewListsPlacedReferencesOfASwappedBase) {
  const auto entry = preview(Format::bos, "[Forms]\nTestScrap|TestScrapB\n").entries.at(0);
  ASSERT_EQ(entry.targets.size(), 3u);
  EXPECT_EQ(entry.targets[2].role, "placed reference");
  EXPECT_EQ(entry.targets[2].editor_id, "ScrapRef");
  EXPECT_EQ(entry.targets[2].signature, "REFR");
  EXPECT_EQ(preview(Format::bos, "[Forms]\nTestScrapB|TestScrap\n").entries.at(0).targets.size(), 2u);
}

// Detects: a preview that must stay bounded, with the real totals and a truncated flag so a huge file cannot flood the panel.
TEST_F(PatcherIniEnvTest, PreviewIsBounded) {
  patchers::PreviewLimits limits;
  limits.targets_per_entry = 2;
  const auto targets = preview(Format::robco, "filterByKeywords=Base.esm|000801,Base.esm|000801,Base.esm|000801\n", limits);
  ASSERT_EQ(targets.entries.size(), 1u);
  EXPECT_EQ(targets.entries[0].targets.size(), 2u);
  EXPECT_EQ(targets.entries[0].total_targets, 3u);
  EXPECT_TRUE(targets.entries[0].truncated);

  patchers::PreviewLimits few;
  few.max_entries = 1;
  const auto entries = preview(Format::robco, "spellsToAdd=Base.esm|000803\nfilterByRaces=Base.esm|000800\n", few);
  EXPECT_EQ(entries.entries.size(), 1u);
  EXPECT_EQ(entries.total_entries, 2u);
  EXPECT_TRUE(entries.truncated);
}
