#include "fo4/forms/audio_records.hpp"
#include "typed_record_testing.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/preflight.hpp"
#include "fo4/schema/record_constraints.hpp"
#include "real_data_build.hpp"
#include "real_data.hpp"
#include "official_masters.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdlib>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>

namespace {

class AudioRecordsReal : public testing::TestWithParam<const char*> {};

constexpr std::array<std::string_view, 8> kBatch{"AECH", "ASPC", "REVB", "SNCT", "SOPM", "SCSN", "STAG", "MUST"};

}  // namespace

TEST_P(AudioRecordsReal, EveryRowDecodesAndAuthoringMinimumsHold) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) {
    GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage";
  }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / GetParam();
  if (!std::filesystem::is_regular_file(path)) {
    GTEST_SKIP() << "missing official master: " << path;
  }
  auto plugin = fo4::read_plugin_file(path);
  const bool localized = plugin.header.tes4_flags.is_localized();
  std::map<std::string, std::size_t> counts;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    const auto name = record.header.signature.to_string();
    if (std::find(kBatch.begin(), kBatch.end(), std::string_view{name}) == kBatch.end()) return;
    ++counts[name];
    SCOPED_TRACE(record.form_key.to_string());
    for (const auto& issue : fo4::schema::preflight_record(record, localized)) {
      EXPECT_NE(issue.severity, fo4::schema::PreflightSeverity::error) << issue.path << ' ' << issue.message;
    }
    const auto constraint = fo4::schema::record_authoring_constraint(record.header.signature);
    EXPECT_TRUE(constraint.has_value());
    if (!constraint) return;
    const auto rules = fo4::schema::authoring_subrecords(*constraint);
    std::optional<std::size_t> last_rule;
    for (const auto& subrecord : record.subrecords) {
      const auto found = std::find_if(rules.begin(), rules.end(),
          [&](const fo4::schema::SubrecordAuthoringConstraint& rule) { return rule.signature == subrecord.signature; });
      if (found == rules.end()) continue;
      const auto index = static_cast<std::size_t>(found - rules.begin());
      EXPECT_FALSE(last_rule.has_value() && index < *last_rule) << subrecord.signature.to_string() << " is out of authoring order";
      last_rule = index;
    }
    for (const auto& rule : rules) {
      const auto present = static_cast<std::size_t>(std::count_if(
          record.subrecords.begin(), record.subrecords.end(),
          [&](const fo4::Subrecord& sub) { return sub.signature == rule.signature; }));
      EXPECT_GE(present, static_cast<std::size_t>(rule.minimum)) << rule.signature.to_string();
      EXPECT_LE(present, static_cast<std::size_t>(rule.maximum)) << rule.signature.to_string();
    }
  });
  if (std::string_view(GetParam()) == "Fallout4.esm") {
    EXPECT_GT(counts.size(), 0u);
  }
}

INSTANTIATE_TEST_SUITE_P(OfficialMasters, AudioRecordsReal, testing::ValuesIn(fo4::test::kOfficialMasters));

namespace typed_audio_real {

TEST(AudioRecordsRealData, EffectChainReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "AECH", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_audio_effect_chain(plugin, fo4::forms::decode_audio_effect_chain(plugin, key));
      }));
}

TEST(AudioRecordsRealData, SoundOutputModelReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "SOPM", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_sound_output_model(plugin, fo4::forms::decode_sound_output_model(plugin, key));
      }));
}

TEST(AudioRecordsRealData, CategorySnapshotReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "SCSN", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_audio_category_snapshot(plugin,
                                                          fo4::forms::decode_audio_category_snapshot(plugin, key));
      }));
}

TEST(AudioRecordsRealData, AnimationSoundTagSetReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "STAG", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_animation_sound_tag_set(plugin,
                                                          fo4::forms::decode_animation_sound_tag_set(plugin, key));
      }));
}

}  // namespace typed_audio_real
