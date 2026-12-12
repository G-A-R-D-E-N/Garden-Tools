#include "fo4/c_api.h"
#include "fo4/c_api_localization.h"
#include "fo4/localization/strings.hpp"
#include "fo4/plugin/journal.hpp"
#include "fo4/environment/localized_save.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"
#include "temp_data_dir.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <stdexcept>
#include <string>
#include <tuple>
#include <vector>

namespace {

using fo4::localization::StringTableKind;

constexpr const char* kPlugin = "Journal.esp";
constexpr auto k_cnam = fo4::Signature::from_string("CNAM");
constexpr auto k_nnam = fo4::Signature::from_string("NNAM");
const fo4::FormKey k_quest = fo4::FormKey::parse("000800:Journal.esp");

std::vector<std::byte> id_bytes(std::uint32_t id) {
  std::vector<std::byte> out(4);
  std::memcpy(out.data(), &id, 4);
  return out;
}

std::vector<std::byte> quest_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x801);
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0x80, 0);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x800);
  fo4::test::write_subrecord(out, "CNAM", id_bytes(1));
  fo4::test::write_subrecord(out, "NNAM", id_bytes(1));
  fo4::test::end_record(out, quest);
  fo4::test::end_group(out, group);
  return out.bytes;
}

std::vector<std::byte> table_bytes(StringTableKind kind, std::string_view text) {
  fo4::localization::LocalizedStringTable table{kind, {}};
  fo4::localization::insert_string(table, 1, text);
  return fo4::localization::write_string_table(table);
}

std::vector<std::byte> raw(std::string_view text) {
  const auto bytes = std::as_bytes(std::span(text));
  return {bytes.begin(), bytes.end()};
}

struct Language {
  const char* token;
  const char* log;
  const char* objective;
  const char* stored_log;
  const char* stored_objective;
};

const Language k_languages[] = {
    {"en", "Caf\xC3\xA9 is open", "Find the caf\xC3\xA9", "Caf\xE9 is open", "Find the caf\xE9"},
    {"fr", "Journal mis \xC3\xA0 jour", "Trouver l'\xC3\xA9p\xC3\xA9" "e", nullptr, nullptr},
    {"de", "Gr\xC3\xB6\xC3\x9F" "e erreicht", "Finde die T\xC3\xBCr", nullptr, nullptr},
    {"ru", "\xD0\x97\xD0\xB0\xD0\xB4\xD0\xB0\xD0\xBD\xD0\xB8\xD0\xB5", "\xD0\x9D\xD0\xB0\xD0\xB9\xD1\x82\xD0\xB8", nullptr, nullptr},
    {"ja", "\xE3\x82\xAF\xE3\x82\xA8\xE3\x82\xB9\xE3\x83\x88", "\xE6\x8E\xA2\xE3\x81\x99", nullptr, nullptr},
    {"zhhans", "\xE4\xBB\xBB\xE5\x8A\xA1", "\xE5\xAF\xBB\xE6\x89\xBE", nullptr, nullptr},
};

class LocalizedSaveTest : public ::testing::TestWithParam<std::tuple<Language, int>> {
protected:
  void SetUp() override {
    language = std::get<0>(GetParam());
    dir.write(kPlugin, quest_plugin(), 0);
    dir.write(std::string("Strings/Journal_") + language.token + ".DLSTRINGS",
              table_bytes(StringTableKind::dlstrings, "Old log"), 0);
    dir.write(std::string("Strings/Journal_") + language.token + ".STRINGS",
              table_bytes(StringTableKind::strings, "Old objective"), 0);
  }

  std::filesystem::path table(const char* extension) const {
    return dir.path() / "Strings" / (std::string("Journal_") + language.token + extension);
  }

  std::vector<std::byte> text(const std::filesystem::path& path, StringTableKind kind) const {
    const auto table = fo4::localization::read_string_table_file(path, kind);
    const auto* entry = fo4::localization::find_string(table, 1);
    return entry == nullptr ? std::vector<std::byte>{} : entry->text;
  }

  fo4::test::TempDataDir dir;
  Language language{};
};

#ifdef FO4_TEST_HOOKS
int crash_step = -1;
void crash_at(std::size_t step) {
  if (static_cast<int>(step) == crash_step) throw std::runtime_error("simulated crash");
}
#endif

TEST_P(LocalizedSaveTest, QuestLogAndObjectiveTextSurviveACrashAtEveryStep) {
  const auto journal = dir.path() / "state" / "journal";
  const auto plugin_path = dir.path() / kPlugin;
  auto plugin = fo4::read_plugin_file(plugin_path);
  auto save = fo4::LocalizedSave::open(plugin, plugin_path, {language.token, nullptr, journal});
  std::uint32_t id = 0;
  ASSERT_EQ(save.set_text(plugin, k_quest, k_cnam, 0, language.log, id), fo4::LocalizedValueStatus::updated);
  EXPECT_EQ(id, 1u);
  ASSERT_EQ(save.set_text(plugin, k_quest, k_nnam, 0, language.objective, id), fo4::LocalizedValueStatus::updated);
  EXPECT_EQ(id, 1u);

  const int step = std::get<1>(GetParam());
  if (step < 0) {
    save.publish(plugin);
  } else {
#ifdef FO4_TEST_HOOKS
    crash_step = step;
    fo4::journal::setJournalCommitHook(crash_at);
    EXPECT_THROW(save.publish(plugin), fo4::journal::JournalRecoveryRequired);
    fo4::journal::setJournalCommitHook(nullptr);
    const std::filesystem::path plugins[] = {plugin_path};
    EXPECT_TRUE(fo4::recover_localized_saves(journal, plugins));
#endif
  }

  EXPECT_FALSE(fo4::journal::journalHasRecoveryFiles(journal));
  const auto stored_log = raw(language.stored_log ? language.stored_log : language.log);
  EXPECT_EQ(text(table(".DLSTRINGS"), StringTableKind::dlstrings), stored_log);
  EXPECT_EQ(text(table(".STRINGS"), StringTableKind::strings),
            raw(language.stored_objective ? language.stored_objective : language.objective));
  EXPECT_NE(fo4::find_record(fo4::read_plugin_file(plugin_path), k_quest), nullptr);
}

std::vector<int> crash_steps() {
#ifdef FO4_TEST_HOOKS
  return {-1, 0, 1, 2};
#else
  return {-1};
#endif
}

INSTANTIATE_TEST_SUITE_P(Languages, LocalizedSaveTest,
                         ::testing::Combine(::testing::ValuesIn(k_languages), ::testing::ValuesIn(crash_steps())),
                         [](const auto& info) {
                           const auto step = std::get<1>(info.param);
                           return std::string(std::get<0>(info.param).token) + (step < 0 ? "_clean" : "_crash" + std::to_string(step));
                         });

TEST(LocalizedSaveCApi, SetsTextPublishesAndRefusesInvalidUtf8) {
  fo4::test::TempDataDir dir;
  dir.write(kPlugin, quest_plugin(), 0);
  const auto plugin_path = (dir.path() / kPlugin).string();
  const auto journal = (dir.path() / "state" / "journal").string();
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(plugin_path.c_str(), &plugin), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_localized_save* save = nullptr;
  ASSERT_EQ(radicle_localized_save_open(plugin, plugin_path.c_str(), "en", nullptr, journal.c_str(), &save),
            RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_form_key key{"Journal.esp", 0x800};
  radicle_localized_value_status status{};
  std::uint32_t id = 0;
  EXPECT_EQ(radicle_localized_save_set_text(save, plugin, key, "NNAM", 0, "\xFF", &status, &id),
            RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_localized_save_set_text(save, plugin, key, "NNAM", 0, "Find the vault", &status, &id),
            RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(status, RADICLE_LOCALIZED_VALUE_UPDATED);
  EXPECT_EQ(id, 1u);
  ASSERT_EQ(radicle_localized_save_publish(save, plugin), RADICLE_STATUS_OK) << radicle_last_error();
  const auto table = fo4::localization::read_string_table_file(dir.path() / "Strings" / "Journal_en.STRINGS",
                                                               StringTableKind::strings);
  EXPECT_EQ(fo4::localization::find_string(table, 1)->text, raw("Find the vault"));
  const char* plugins[] = {plugin_path.c_str()};
  std::int32_t recovered = -1;
  EXPECT_EQ(radicle_localized_saves_recover(journal.c_str(), plugins, 1, &recovered), RADICLE_STATUS_OK);
  EXPECT_EQ(recovered, 0);
  radicle_localized_save_destroy(save);
  radicle_plugin_destroy(plugin);
}

}
