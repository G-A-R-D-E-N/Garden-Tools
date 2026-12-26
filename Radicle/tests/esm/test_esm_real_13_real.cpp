#include "esm_test_helpers.hpp"
#include "fo4/forms/faction.hpp"
#include "fo4/forms/npc.hpp"
#include "fo4/forms/perk.hpp"
#include "fo4/forms/quest.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/field_address.hpp"
#include "official_masters.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <map>

namespace sec_test_quest_stages_real {
namespace {
constexpr auto k_qust = fo4::Signature::from_string("QUST");
constexpr auto k_indx = fo4::Signature::from_string("INDX");
constexpr auto k_qobj = fo4::Signature::from_string("QOBJ");
constexpr auto k_anam = fo4::Signature::from_string("ANAM");
std::size_t stage_markers(const fo4::Record& record) {
  std::size_t markers = 0;
  for (const auto& sub : record.subrecords) {
    if (sub.signature == k_qobj || sub.signature == k_anam) break;
    if (sub.signature == k_indx) ++markers;
  }
  return markers;
}
}  // namespace
TEST(QuestStagesRealData, DecodesEveryShippedQuest) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) { GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this"; }
  record_game_build(detect_game_build(dir));
  std::size_t quests = 0;
  std::size_t stages = 0;
  std::size_t entries = 0;
  std::size_t localized_text = 0;
  std::size_t empty_stages = 0;
  std::size_t multi_entry = 0;
  std::vector<std::string> failures;
  int files = 0;
  for (const char* name : {"Fallout4.esm", "DLCCoast.esm", "DLCNukaWorld.esm", "DLCRobot.esm", "DLCworkshop01.esm", "DLCworkshop03.esm"}) {
    const auto path = std::filesystem::path{dir} / name;
    if (!std::filesystem::exists(path)) continue;
    ++files;
    auto plugin = fo4::read_plugin_file(path);
    const fo4::RecordIndex index{plugin};
    for (const auto* record : fo4::collect_records(plugin)) {
      if (record->header.signature != k_qust) continue;
      ++quests;
      const auto expected = stage_markers(*record);
      try {
        const auto decoded = fo4::forms::decode_quest_stages(index, record->form_key);
        if (decoded.stages.size() != expected) {
          failures.push_back(std::string{name} + " " + record->form_key.to_string() + ": decoded " + std::to_string(decoded.stages.size()) +
                             " stages, file has " + std::to_string(expected) + " INDX markers");
          continue;
        }
        for (const auto& stage : decoded.stages) {
          ++stages;
          if (stage.log_entries.empty()) ++empty_stages;
          if (stage.log_entries.size() > 1) ++multi_entry;
          for (const auto& entry : stage.log_entries) {
            ++entries;
            if (entry.log_text.has_value() && entry.log_text->localized()) ++localized_text;
          }
        }
      } catch (const std::exception& error) {
        failures.push_back(std::string{name} + " " + record->form_key.to_string() + ": " + error.what());
      }
    }
  }
  if (files == 0) { GTEST_SKIP() << "no official masters found under " << dir; }
  for (std::size_t i = 0; i < failures.size() && i < 25; ++i) { ADD_FAILURE() << failures[i]; }
  EXPECT_TRUE(failures.empty()) << failures.size() << " quest(s) failed to decode";
  EXPECT_GT(quests, 1000u);
  EXPECT_GT(stages, 8000u);
  EXPECT_GT(entries, 8000u);
  EXPECT_GT(localized_text, 900u);
  EXPECT_GT(empty_stages, 50u);
  EXPECT_GT(multi_entry, 200u);
}
namespace {
class QuestConditionCorpus : public testing::TestWithParam<const char*> {};
TEST_P(QuestConditionCorpus, EveryStoredRunIsLossless) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) { GTEST_SKIP() << "set FO4_DATA_DIR to run this"; }
  record_game_build(detect_game_build(dir));
  const auto path = std::filesystem::path{dir} / GetParam();
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  const auto cis1 = fo4::Signature::from_string("CIS1");
  const auto cis2 = fo4::Signature::from_string("CIS2");
  const auto condition_member = [&](const auto& member) {
    return member.signature == fo4::sig_ctda || member.signature == cis1 || member.signature == cis2;
  };
  std::size_t quests = 0, conditions = 0, padding = 0, runs = 0;
  for (const auto* record : fo4::collect_records(plugin)) {
    if (record->header.signature != k_qust) continue;
    ++quests;
    SCOPED_TRACE(record->form_key.to_string());
    for (std::size_t i = 0; i < record->subrecords.size();) {
      if (!condition_member(record->subrecords[i])) { ++i; continue; }
      const auto begin = i;
      std::size_t raw_count = 0;
      while (i < record->subrecords.size() && condition_member(record->subrecords[i])) {
        const auto& member = record->subrecords[i++];
        if (member.signature != fo4::sig_ctda) continue;
        ++raw_count;
        ASSERT_GE(member.data.size(), 4u);
        padding += member.data[1] != std::byte{0} || member.data[2] != std::byte{0} || member.data[3] != std::byte{0};
      }
      SCOPED_TRACE("condition run at member " + std::to_string(begin));
      const auto run = std::span<const fo4::Subrecord>(record->subrecords).subspan(begin, i - begin);
      std::vector<fo4::CtdaCondition> parsed;
      std::size_t consumed = 0;
      ASSERT_TRUE(fo4::forms::lossless_quest_log_entry_conditions(run, parsed, consumed));
      EXPECT_EQ(consumed, run.size());
      EXPECT_EQ(parsed.size(), raw_count);
      const auto editable = fo4::read_ctda_conditions_in(*record, begin, i);
      EXPECT_EQ(editable.size(), raw_count);
      const auto rewritten = fo4::serialize_ctda_run(editable);
      ASSERT_EQ(rewritten.size(), run.size());
      for (std::size_t member = 0; member < run.size(); ++member) {
        EXPECT_EQ(rewritten[member].signature, run[member].signature);
        EXPECT_EQ(rewritten[member].data, run[member].data);
      }
      conditions += raw_count;
      ++runs;
    }
  }
  if (std::string{GetParam()} == "Fallout4.esm") {
    const auto* mq101 = fo4::find_record(plugin, fo4::FormKey::parse("01ED86:Fallout4.esm"));
    ASSERT_NE(mq101, nullptr);
    std::size_t mq101_conditions = 0;
    std::size_t mq101_padding = 0;
    for (const auto& member : mq101->subrecords) {
      if (member.signature != fo4::sig_ctda) continue;
      ++mq101_conditions;
      ASSERT_GE(member.data.size(), 4u);
      if (member.data[1] != std::byte{0} || member.data[2] != std::byte{0} || member.data[3] != std::byte{0}) ++mq101_padding;
    }
    EXPECT_GT(mq101_conditions, 0u);
    EXPECT_GT(mq101_padding, 0u);
  }
  EXPECT_GT(quests, 0u);
  RecordProperty("QuestCount", quests);
  RecordProperty("ConditionCount", conditions);
  RecordProperty("ConditionRunCount", runs);
  RecordProperty("PaddingCount", padding);
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, QuestConditionCorpus, testing::ValuesIn(fo4::test::kOfficialMasters));
}
}  // namespace sec_test_quest_stages_real

namespace sec_test_perk_effects_real {
namespace {
using Payload = std::vector<std::pair<std::string, std::vector<std::byte>>>;
Payload subrecord_payload(const fo4::Record& record) {
  Payload payload;
  for (const auto& subrecord : record.subrecords) { payload.emplace_back(subrecord.signature.to_string(), subrecord.data); }
  return payload;
}
std::vector<std::filesystem::path> official_master_paths(const char* directory) {
  const auto& names = fo4::test::kOfficialMasters;
  std::vector<std::filesystem::path> paths;
  for (const auto* name : names) {
    auto path = std::filesystem::path{directory} / name;
    if (std::filesystem::exists(path)) paths.push_back(std::move(path));
  }
  return paths;
}
std::string property_key(const std::filesystem::path& path, const char* what) {
  std::string key = path.filename().string() + "_" + what;
  for (auto& ch : key) { if (ch == '.') ch = '_'; }
  return key;
}
std::vector<fo4::FormKey> perk_keys(const fo4::Plugin& plugin) {
  std::vector<fo4::FormKey> perks;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature.to_string() == "PERK") perks.push_back(record.form_key);
  });
  return perks;
}
}  // namespace
// Detects: set_perk_next with each vanilla NNAM must leave every PERK subrecord byte-identical in every official master.
TEST(PerkEffectsReal, SetPerkNextRewritesEveryVanillaNextLinkByteForByte) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (directory == nullptr) { GTEST_SKIP() << "set FO4_DATA_DIR to run the official-master PERK link round-trip"; }
  record_game_build(detect_game_build(directory));
  std::size_t total = 0;
  std::size_t linked_total = 0;
  for (const auto& path : official_master_paths(directory)) {
    const auto original = fo4::read_plugin_file(path);
    const auto perks = perk_keys(original);
    total += perks.size();
    auto copy = original;
    std::size_t linked = 0;
    for (const auto& key : perks) {
      const auto* source = fo4::find_record(original, key);
      ASSERT_NE(source, nullptr) << key.to_string();
      const auto links = fo4::forms::read_perk_links(original, *source);
      if (links.next_perk == fo4::FormKey{}) continue;
      ++linked;
      ASSERT_EQ(fo4::forms::set_perk_next(copy, key, links.next_perk), fo4::forms::PerkLinkWrite::written) << key.to_string();
      const auto* rewritten = fo4::find_record(copy, key);
      ASSERT_NE(rewritten, nullptr) << key.to_string();
      EXPECT_EQ(subrecord_payload(*rewritten), subrecord_payload(*source)) << key.to_string();
    }
    linked_total += linked;
    RecordProperty(property_key(path, "PerkCount"), static_cast<int>(perks.size()));
    RecordProperty(property_key(path, "PerkNextLinkCount"), static_cast<int>(linked));
  }
  ASSERT_GT(total, 0u);
  EXPECT_GT(linked_total, 0u);
  RecordProperty("OfficialPerkCount", static_cast<int>(total));
  RecordProperty("OfficialPerkNextLinkCount", static_cast<int>(linked_total));
}
// Detects: rewriting each vanilla PERK's existing SNAM and FNAM to the value it already holds must leave every PERK subrecord byte-identical in every official master.
TEST(PerkEffectsReal, SetPerkSoundAndSwfRewriteEveryVanillaSnamAndFnamByteForByte) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (directory == nullptr) { GTEST_SKIP() << "set FO4_DATA_DIR to run the official-master PERK sound and SWF round-trip"; }
  record_game_build(detect_game_build(directory));
  std::size_t total = 0;
  std::size_t sounds_total = 0;
  std::size_t swfs_total = 0;
  for (const auto& path : official_master_paths(directory)) {
    const auto original = fo4::read_plugin_file(path);
    const auto perks = perk_keys(original);
    total += perks.size();
    auto copy = original;
    std::size_t sounds = 0;
    std::size_t swfs = 0;
    for (const auto& key : perks) {
      const auto* source = fo4::find_record(original, key);
      ASSERT_NE(source, nullptr) << key.to_string();
      const auto links = fo4::forms::read_perk_links(original, *source);
      if (links.sound != fo4::FormKey{}) {
        ++sounds;
        ASSERT_EQ(fo4::forms::set_perk_sound(copy, key, links.sound), fo4::forms::PerkLinkWrite::written) << key.to_string();
      }
      if (links.swf.has_value()) {
        ++swfs;
        ASSERT_FALSE(links.swf->empty()) << "empty FNAM " << key.to_string();
        ASSERT_EQ(fo4::forms::set_perk_swf(copy, key, *links.swf), fo4::forms::PerkLinkWrite::written) << key.to_string();
      }
      const auto* rewritten = fo4::find_record(copy, key);
      ASSERT_NE(rewritten, nullptr) << key.to_string();
      EXPECT_EQ(subrecord_payload(*rewritten), subrecord_payload(*source)) << key.to_string();
    }
    sounds_total += sounds;
    swfs_total += swfs;
    RecordProperty(property_key(path, "PerkCount"), static_cast<int>(perks.size()));
    RecordProperty(property_key(path, "PerkSoundCount"), static_cast<int>(sounds));
    RecordProperty(property_key(path, "PerkSwfCount"), static_cast<int>(swfs));
  }
  ASSERT_GT(total, 0u);
  EXPECT_GT(sounds_total, 0u);
  EXPECT_GT(swfs_total, 0u);
  RecordProperty("OfficialPerkCount", static_cast<int>(total));
  RecordProperty("OfficialPerkSoundCount", static_cast<int>(sounds_total));
  RecordProperty("OfficialPerkSwfCount", static_cast<int>(swfs_total));
}
// Detects: set_perk_effects must rewrite every vanilla PERK in every official master byte-for-byte, and the seven masters must hold the 656 PERK records the note records.
TEST(PerkEffectsReal, SetPerkEffectsRewritesEveryOfficialMasterPerkByteForByte) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (directory == nullptr) { GTEST_SKIP() << "set FO4_DATA_DIR to run the official-master PERK effect round-trip"; }
  record_game_build(detect_game_build(directory));
  const auto masters = official_master_paths(directory);
  std::size_t total = 0;
  for (const auto& path : masters) {
    const auto original = fo4::read_plugin_file(path);
    const auto perks = perk_keys(original);
    total += perks.size();
    RecordProperty(property_key(path, "PerkCount"), static_cast<int>(perks.size()));
    auto copy = original;
    for (const auto& key : perks) {
      const auto* source = fo4::find_record(copy, key);
      ASSERT_NE(source, nullptr) << key.to_string();
      const auto effects = fo4::forms::read_perk_effects(copy, *source);
      ASSERT_EQ(fo4::forms::set_perk_effects(copy, key, effects), fo4::forms::PerkEffectWrite::written) << key.to_string();
      const auto* rewritten = fo4::find_record(copy, key);
      const auto* expected = fo4::find_record(original, key);
      ASSERT_NE(rewritten, nullptr) << key.to_string();
      ASSERT_NE(expected, nullptr) << key.to_string();
      EXPECT_EQ(subrecord_payload(*rewritten), subrecord_payload(*expected)) << key.to_string();
    }
  }
  ASSERT_GT(total, 0u);
  RecordProperty("OfficialPerkCount", static_cast<int>(total));
  RecordProperty("OfficialMasterCount", static_cast<int>(masters.size()));
  if (masters.size() == 7) { EXPECT_EQ(total, 656u); }
}
}  // namespace sec_test_perk_effects_real

namespace sec_test_race_tint_real {
namespace {
constexpr std::string_view k_group_path = "RACE\\TintLayerOption";
constexpr std::size_t family(std::string_view signature) {
  if (signature == "TETI") return 0;
  if (signature == "TTGP") return 1;
  if (signature == "TTEF") return 2;
  if (signature == "TTET") return 3;
  if (signature == "TTEB") return 4;
  if (signature == "TTEC") return 5;
  if (signature == "TTED") return 6;
  if (signature == "TTGE") return 7;
  return 99;
}
class RaceTintReal : public testing::TestWithParam<const char*> {};
}  // namespace
// Constraint: every RACE tint subrecord is grouped and sized before it decodes.
TEST_P(RaceTintReal, EveryTintSubrecordIsModelledAndSitsInsideItsOption) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  const auto build = detect_game_build(directory);
  record_game_build(build);
  const auto path = std::filesystem::path(directory) / GetParam();
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  const auto race = fo4::Signature::from_string("RACE");
  const auto group = fo4::schema::subrecord_group_descriptor(race, k_group_path);
  ASSERT_TRUE(group.has_value());
  std::map<std::string, std::size_t> counts;
  std::size_t records = 0;
  std::size_t uncovered = 0;
  std::size_t unparsed = 0;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature != race) return;
    const bool tinted = std::any_of(record.subrecords.begin(), record.subrecords.end(), [](const auto& sub) {
                                      return family(sub.signature.to_string()) != 99;
                                    });
    if (!tinted) return;
    ++records;
    const auto spans = fo4::subrecord_group_spans(plugin, record.form_key, *group);
    if (!spans.has_value()) {
      ++unparsed;
      ADD_FAILURE() << GetParam() << ' ' << record.form_key.to_string() << ": the tint option group does not parse";
      return;
    }
    std::size_t options = 0;
    std::size_t names = 0;
    std::size_t category_indexes = 0;
    for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
      const auto& sub = record.subrecords[i];
      const std::string signature = sub.signature.to_string();
      const auto kind = family(signature);
      if (kind == 99) continue;
      ++counts[signature];
      const bool inside = std::any_of( spans->begin(), spans->end(), [i](const auto& span) { return i >= span.first && i < span.end; });
      if (kind == 1) {
        ++names;
      } else if (kind == 7) {
        ++category_indexes;
      } else {
        if (signature == "TETI") ++options;
        if (!inside) {
          ++uncovered;
          ADD_FAILURE() << GetParam() << ' ' << record.form_key.to_string() << ' ' << signature << " at " << i << " is outside every tint option span";
        }
      }
      const auto size = sub.data.size();
      const bool sized = signature == "TETI"   ? size == 4u : signature == "TTEF" ? size == 2u : signature == "TTEB" ? size == 4u
                         : signature == "TTED" ? size == 4u : signature == "TTGE" ? size == 4u : signature == "TTEC" ? size % 14u == 0u : size != 0u;
      EXPECT_TRUE(sized) << GetParam() << ' ' << record.form_key.to_string() << ' ' << signature << " is " << size << " bytes";
    }
    EXPECT_EQ(options, spans->size()) << GetParam() << ' ' << record.form_key.to_string();
    EXPECT_EQ(category_indexes, names - spans->size()) << GetParam() << ' ' << record.form_key.to_string();
    for (const auto& span : *spans) {
      ASSERT_LT(span.first, span.end);
      ASSERT_LE(span.end, record.subrecords.size());
      EXPECT_EQ(record.subrecords[span.first].signature, fo4::Signature::from_string("TETI"));
      EXPECT_EQ(record.subrecords[span.first + 1].signature, fo4::Signature::from_string("TTGP"));
    }
  });
  EXPECT_EQ(unparsed, 0u) << GetParam();
  EXPECT_EQ(uncovered, 0u) << GetParam();
  EXPECT_GT(records, 0u) << GetParam();
  if (std::string_view{GetParam()} == "Fallout4.esm" && exact_counts_known(build)) {
    std::size_t total = 0;
    for (const auto& [_, count] : counts) total += count;
    EXPECT_EQ(total, 2335u) << GetParam();
    EXPECT_EQ(counts["TTGP"], 411u) << GetParam();
    EXPECT_EQ(counts["TETI"], 375u) << GetParam();
    EXPECT_EQ(counts["TTEF"], 286u) << GetParam();
    EXPECT_EQ(counts["TTET"], 873u) << GetParam();
    EXPECT_EQ(counts["TTEB"], 126u) << GetParam();
    EXPECT_EQ(counts["TTEC"], 112u) << GetParam();
    EXPECT_EQ(counts["TTED"], 116u) << GetParam();
    EXPECT_EQ(counts["TTGE"], 36u) << GetParam();
  }
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, RaceTintReal, testing::Values("Fallout4.esm", "DLCCoast.esm", "DLCNukaWorld.esm"));
}  // namespace sec_test_race_tint_real

namespace sec_test_npc_real {
namespace {
class NpcReal : public testing::TestWithParam<const char*> {};
TEST_P(NpcReal, EveryNpcDecodesScalarsAndLists) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / GetParam();
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  const auto npc_signature = fo4::Signature::from_string("NPC_");
  std::vector<fo4::FormKey> npcs;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature == npc_signature) npcs.push_back(record.form_key);
  });
  if (std::string_view(GetParam()) == "Fallout4.esm") { EXPECT_GT(npcs.size(), 0u); }
  const auto fields = fo4::schema::scalar_fields(npc_signature);
  for (const auto& key : npcs) {
    SCOPED_TRACE(GetParam() + std::string(" ") + key.to_string());
    try {
      const auto* record = fo4::find_record(plugin, key);
      ASSERT_NE(record, nullptr);
      for (const auto& field : fields) {
        for (const auto& subrecord : record->subrecords) {
          if (subrecord.signature != field.scalar.subrecord) continue;
          const auto bytes = fo4::schema::scalar_field_bytes(subrecord.data, field.scalar);
          if (!bytes.empty()) static_cast<void>(fo4::schema::decode_scalar(bytes, field.scalar));
          break;
        }
      }
      static_cast<void>(fo4::forms::decode_npc_factions(plugin, key));
      static_cast<void>(fo4::forms::decode_npc_perks(plugin, key));
      static_cast<void>(fo4::forms::decode_npc_inventory(plugin, key));
    } catch (const std::exception& error) { ADD_FAILURE() << GetParam() << ' ' << key.to_string() << ": " << error.what(); }
  }
}
TEST_P(NpcReal, ActorSoundRunsMatchTheStoredCountAndKeepEachKeywordWithItsSound) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  const auto path = std::filesystem::path(directory) / GetParam();
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  const auto npc_signature = fo4::Signature::from_string("NPC_");
  const auto group = fo4::schema::subrecord_group_descriptor(npc_signature, "NPC_\\ActorSounds");
  ASSERT_TRUE(group.has_value());
  const auto count_signature = fo4::Signature::from_string("CS2H");
  const auto keyword_signature = fo4::Signature::from_string("CS2K");
  const auto sound_signature = fo4::Signature::from_string("CS2D");
  std::vector<fo4::FormKey> npcs;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature == npc_signature) npcs.push_back(record.form_key);
  });
  std::size_t with_sounds = 0;
  for (const auto& key : npcs) {
    SCOPED_TRACE(GetParam() + std::string(" ") + key.to_string());
    const auto* record = fo4::find_record(plugin, key);
    ASSERT_NE(record, nullptr);
    std::size_t counts = 0;
    std::size_t sounds = 0;
    std::uint32_t stored = 0;
    for (const auto& subrecord : record->subrecords) {
      if (subrecord.signature == count_signature && subrecord.data.size() == 4) {
        ++counts;
        stored = static_cast<std::uint32_t>(subrecord.data[0]) | static_cast<std::uint32_t>(subrecord.data[1]) << 8 |
                 static_cast<std::uint32_t>(subrecord.data[2]) << 16 | static_cast<std::uint32_t>(subrecord.data[3]) << 24;
      }
      if (subrecord.signature == sound_signature) ++sounds;
    }
    try {
      const auto spans = fo4::subrecord_group_spans(plugin, key, *group).value();
      EXPECT_EQ(spans.size(), sounds);
      if (counts == 0) {
        EXPECT_EQ(sounds, 0u);
        continue;
      }
      ++with_sounds;
      EXPECT_EQ(counts, 1u);
      EXPECT_EQ(stored, spans.size());
      for (const auto& span : spans) {
        ASSERT_GE(span.end - span.first, 1u);
        ASSERT_LE(span.end - span.first, 2u);
        EXPECT_EQ(record->subrecords[span.end - 1].signature, sound_signature);
        if (span.end - span.first == 2) { EXPECT_EQ(record->subrecords[span.first].signature, keyword_signature); }
      }
    } catch (const std::exception& error) { ADD_FAILURE() << GetParam() << ' ' << key.to_string() << ": " << error.what(); }
  }
  if (std::string_view(GetParam()) == "Fallout4.esm") { EXPECT_GT(with_sounds, 0u); }
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, NpcReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}
}  // namespace sec_test_npc_real

namespace sec_test_weapon_real {
namespace {
class WeaponReal : public testing::TestWithParam<const char*> {};
TEST_P(WeaponReal, EveryWeaponDecodesWithoutFailure) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / GetParam();
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  const auto weap = fo4::Signature::from_string("WEAP");
  const auto fields = fo4::schema::scalar_fields(weap);
  const auto curve_row = fo4::schema::formlink_field_descriptor(weap, "WEAP\\DamageCurveTable");
  ASSERT_TRUE(curve_row.has_value());
  std::vector<fo4::FormKey> weapons;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature == weap) weapons.push_back(record.form_key);
  });
  if (std::string_view{GetParam()} == "Fallout4.esm") { EXPECT_GT(weapons.size(), 0u); }
  for (const auto& key : weapons) {
    const auto* record = fo4::find_record(plugin, key);
    ASSERT_NE(record, nullptr);
    try {
      const bool curve = record->header.form_version >= curve_row->min_form_version;
      const std::string type_path = curve ? "WEAP\\DamageTypeWithCurve" : "WEAP\\DamageType";
      const std::string amount_path = curve ? "WEAP\\DamageAmountWithCurve" : "WEAP\\DamageAmount";
      const auto type_row = fo4::schema::formlink_field_descriptor(weap, type_path);
      ASSERT_TRUE(type_row.has_value());
      ASSERT_NE(type_row->address.stride, 0u);
      for (const auto& sub : record->subrecords) {
        if (sub.signature != type_row->subrecord) continue;
        // Constraint: a ragged DAMA must fail here, because the generic read resolves no slot for it and would pass silently.
        EXPECT_EQ(sub.data.size() % type_row->address.stride, 0u) << GetParam() << ' ' << key.to_string() << " DAMA is " << sub.data.size() << " bytes";
      }
      std::string text;
      for (std::size_t index = 0;
           fo4::read_record_field(plugin, *record, type_path, index, text) == fo4::FieldStatus::ok; ++index) {
        EXPECT_EQ(fo4::read_record_field(plugin, *record, amount_path, index, text), fo4::FieldStatus::ok)
            << GetParam() << ' ' << key.to_string() << " DAMA amount " << index;
        if (curve) {
          EXPECT_EQ(fo4::read_record_field(plugin, *record, "WEAP\\DamageCurveTable", index, text), fo4::FieldStatus::ok)
              << GetParam() << ' ' << key.to_string() << " DAMA curve " << index;
        }
      }
    } catch (const std::exception& error) { ADD_FAILURE() << GetParam() << ' ' << key.to_string() << " DAMA: " << error.what(); }
    const auto amount = fo4::schema::scalar_field_descriptor(weap, "WEAP\\DamageAmount");
    ASSERT_TRUE(amount.has_value());
    const auto amount_slots = fo4::schema::resolve_field_slots( *record, fo4::schema::scalar_field_shape(amount->scalar), amount->scalar.address);
    for (const auto& slot : amount_slots.slots) {
      EXPECT_EQ(slot.valid, record->header.form_version < amount->scalar.max_form_version)
          << GetParam() << ' ' << key.to_string() << " DamageAmount slot at " << slot.offset;
    }
    for (const auto& field : fields) {
      const fo4::Subrecord* sub = nullptr;
      for (const auto& candidate : record->subrecords) {
        if (candidate.signature == field.scalar.subrecord) {
          sub = &candidate;
          break;
        }
      }
      if (sub == nullptr) continue;
      if (field.scalar.payload_size != 0 && sub->data.size() != field.scalar.payload_size) {
        ADD_FAILURE() << GetParam() << ' ' << key.to_string() << ' ' << field.path << ": " << field.scalar.subrecord.to_string() << " is " << sub->data.size()
                      << " bytes, expected " << field.scalar.payload_size;
        continue;
      }
      const auto bytes = fo4::schema::scalar_field_bytes(sub->data, field.scalar);
      if (bytes.empty()) {
        if (field.scalar.address.segment.count != 0) {
          EXPECT_TRUE(fo4::schema::header_segment(sub->data, weap, field.scalar.subrecord, field.scalar.address) .has_value())
              << GetParam() << ' ' << key.to_string() << ' ' << field.path;
        }
        continue;
      }
      try {
        static_cast<void>(fo4::schema::decode_scalar(bytes, field.scalar));
      } catch (const std::exception& error) { ADD_FAILURE() << GetParam() << ' ' << key.to_string() << ' ' << field.path << ": " << error.what(); }
    }
  }
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, WeaponReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}
}  // namespace sec_test_weapon_real

namespace sec_test_clmt_weather_real {
using fo4::test::esm::Bytes;
namespace {
constexpr auto k_clmt = fo4::Signature::from_string("CLMT");
constexpr auto k_wlst = fo4::Signature::from_string("WLST");
std::optional<Bytes> payload(const fo4::Plugin& plugin, const fo4::FormKey& key) {
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) return std::nullopt;
  for (const auto& subrecord : record->subrecords) { if (subrecord.signature == k_wlst) return subrecord.data; }
  return std::nullopt;
}
std::vector<fo4::FormKey> climates_with_weather(const fo4::Plugin& plugin) {
  std::vector<fo4::FormKey> keys;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature != k_clmt) return;
    for (const auto& subrecord : record.subrecords) {
      if (subrecord.signature == k_wlst && !subrecord.data.empty()) {
        keys.push_back(record.form_key);
        return;
      }
    }
  });
  return keys;
}
}  // namespace
TEST(ClmtWeatherReal, EveryWeatherListIsAWholeNumberOfTwelveByteEntries) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / "Fallout4.esm";
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  std::size_t climates = 0;
  std::size_t lists = 0;
  std::size_t entries = 0;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature != k_clmt) return;
    ++climates;
    for (const auto& subrecord : record.subrecords) {
      if (subrecord.signature != k_wlst) continue;
      ++lists;
      EXPECT_EQ(subrecord.data.size() % 12u, 0u) << record.form_key.to_string();
      entries += subrecord.data.size() / 12u;
    }
  });
  EXPECT_GT(climates, 0u);
  EXPECT_GT(lists, 0u);
  EXPECT_GT(entries, 0u);
}
TEST(ClmtWeatherReal, InsertAndRemoveRoundTripsOneWeatherEntry) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  const auto build = detect_game_build(directory);
  record_game_build(build);
  const auto path = std::filesystem::path(directory) / "Fallout4.esm";
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  const auto keys = climates_with_weather(plugin);
  ASSERT_FALSE(keys.empty());
  const auto key = keys.front();
  const auto original = payload(plugin, key);
  ASSERT_TRUE(original.has_value());
  ASSERT_EQ(original->size() % 12u, 0u);
  auto edited = fo4::read_plugin_file(path);
  const auto array = fo4::schema::counted_array_descriptor(k_clmt, "CLMT\\WeatherTypes");
  ASSERT_TRUE(array.has_value());
  EXPECT_EQ(fo4::insert_record_counted_element(edited, key, *array, 0), fo4::CountedArrayMutationStatus::updated);
  EXPECT_EQ(fo4::remove_record_counted_element(edited, key, *array, 0), fo4::CountedArrayMutationStatus::updated);
  EXPECT_EQ(payload(edited, key), original);
  EXPECT_EQ(fo4::insert_record_counted_element(edited, key, *array, 0), fo4::CountedArrayMutationStatus::updated);
  const auto bytes = fo4::write_plugin(edited);
  const auto reread = fo4::read_plugin(bytes, path);
  const auto grown = payload(reread, key);
  ASSERT_TRUE(grown.has_value());
  ASSERT_EQ(grown->size(), original->size() + 12u);
  EXPECT_EQ(Bytes(grown->begin(), grown->begin() + 12), Bytes(12, std::byte{0}));
  EXPECT_EQ(Bytes(grown->begin() + 12, grown->end()), *original);
  EXPECT_EQ(fo4::remove_record_counted_element(edited, key, *array, 0), fo4::CountedArrayMutationStatus::updated);
  EXPECT_EQ(payload(edited, key), original);
  EXPECT_FALSE(fo4::write_plugin(edited).empty());
}
}  // namespace sec_test_clmt_weather_real

namespace sec_test_faction_real {
namespace {
class FactionReal : public testing::TestWithParam<const char*> {};
TEST_P(FactionReal, EveryFactionDecodesWithoutFailure) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / GetParam();
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  const auto faction = fo4::Signature::from_string("FACT");
  const auto fields = fo4::schema::scalar_fields(faction);
  std::vector<fo4::FormKey> factions;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature == faction) factions.push_back(record.form_key);
  });
  for (const auto& key : factions) {
    try {
      const auto* record = fo4::find_record(plugin, key);
      ASSERT_NE(record, nullptr);
      for (const auto& field : fields) {
        for (const auto& subrecord : record->subrecords) {
          if (subrecord.signature != field.scalar.subrecord) continue;
          if (field.scalar.localized && plugin.header.tes4_flags.is_localized()) continue;
          const auto bytes = fo4::schema::scalar_field_bytes(subrecord.data, field.scalar);
          if (!bytes.empty()) static_cast<void>(fo4::schema::decode_scalar(bytes, field.scalar));
        }
      }
      static_cast<void>(fo4::forms::decode_faction_relations(plugin, key));
      static_cast<void>(fo4::forms::decode_faction_ranks(plugin, key));
    } catch (const std::exception& error) { ADD_FAILURE() << GetParam() << ' ' << key.to_string() << ": " << error.what(); }
  }
  if (std::string_view(GetParam()) == "Fallout4.esm") { EXPECT_GT(factions.size(), 0u); }
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, FactionReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}
}  // namespace sec_test_faction_real
