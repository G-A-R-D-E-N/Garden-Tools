#include "esm_test_helpers.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_gameplay.h"
#include "fo4/c_api_quest.h"
#include "temp_dir.hpp"
#include <algorithm>
#include <bit>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>

namespace sec_test_engine_setting_defaults {
namespace {
constexpr std::uint64_t kBase = 0x140000000ULL;
constexpr std::size_t kRaw = 0x200;
constexpr std::uint32_t kRva = 0x1000;

struct FakeExe {
  std::vector<std::byte> bytes = std::vector<std::byte>(kRaw + 0x800);
  std::uint32_t next_text = 0x200;
  std::uint32_t next_object = 0x500;
  std::uint64_t vtable_address = 0;

  template <class T>
  void put(std::size_t offset, T value) { std::memcpy(bytes.data() + offset, &value, sizeof(T)); }
  std::uint64_t text(const std::string& value) {
    const auto rva = next_text;
    std::memcpy(bytes.data() + kRaw + rva, value.c_str(), value.size() + 1);
    next_text += static_cast<std::uint32_t>(value.size() + 1);
    return kBase + kRva + rva;
  }
  void object(std::uint64_t value, const std::string& name) {
    put<std::uint64_t>(kRaw + next_object, vtable_address);
    put<std::uint64_t>(kRaw + next_object + 8, value);
    put<std::uint64_t>(kRaw + next_object + 16, text(name));
    next_object += 24;
  }
  FakeExe() {
    put<std::uint16_t>(0, 0x5a4d); put<std::uint32_t>(0x3c, 0x40); put<std::uint32_t>(0x40, 0x4550);
    put<std::uint16_t>(0x46, 1); put<std::uint16_t>(0x54, 0x70); put<std::uint16_t>(0x58, 0x20b);
    put<std::uint64_t>(0x58 + 24, kBase);
    put<std::uint32_t>(0xC8 + 8, 0x800); put<std::uint32_t>(0xC8 + 12, kRva);
    put<std::uint32_t>(0xC8 + 16, 0x800); put<std::uint32_t>(0xC8 + 20, kRaw);
    put<std::uint32_t>(0xC8 + 36, 0x40000040);
    const std::string type_name = ".?AV?$SettingT@VGameSettingCollection@@@@";
    std::memcpy(bytes.data() + kRaw + 16, type_name.c_str(), type_name.size() + 1);
    put<std::uint32_t>(kRaw + 0x80, 1); put<std::uint32_t>(kRaw + 0x80 + 12, kRva);
    put<std::uint32_t>(kRaw + 0x80 + 20, kRva + 0x80);
    put<std::uint64_t>(kRaw + 0xA0, kBase + kRva + 0x80);
    vtable_address = kBase + kRva + 0xA8;
  }
};

std::vector<std::byte> sample_exe() {
  FakeExe exe;
  exe.object(std::bit_cast<std::uint32_t>(2.5F), "fMadeUpRange");
  exe.object(0xFFFFFFF9ULL, "iMadeUpPenalty");
  exe.object(1, "bMadeUpFlag");
  exe.object(exe.text("made up words"), "sMadeUpLabel");
  exe.object(std::bit_cast<std::uint32_t>(7.0F), "fMadeUpShadowed");
  return exe.bytes;
}

std::vector<std::byte> with_sections(std::uint16_t count) {
  auto bytes = sample_exe();
  const auto table = bytes.size();
  bytes.resize(table + count * 40u);
  std::copy_n(bytes.begin() + 0xC8, 40, bytes.begin() + table);
  const auto optional_size = static_cast<std::uint16_t>(table - 0x58);
  std::memcpy(bytes.data() + 0x46, &count, sizeof(count));
  std::memcpy(bytes.data() + 0x54, &optional_size, sizeof(optional_size));
  return bytes;
}

std::vector<std::byte> shadowing_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x1000, 1.0F, 0, 131);
  const auto group = fo4::test::begin_group(out, "GMST", 0);
  const auto record = fo4::test::begin_record(out, "GMST", 0, 0x800, 131);
  fo4::test::ByteWriter edid, data;
  edid.raw(std::string_view("fMadeUpShadowed"));
  edid.u8(0u);
  fo4::test::write_subrecord(out, "EDID", edid.bytes);
  data.f32(9.0F);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}

std::vector<std::byte> unvalued_scaling_plugin() {
  fo4::test::ByteWriter out, edid;
  fo4::test::esm::write_tes4(out, {}, 0, 0x1000, 1.0F, 0, 131);
  auto group = fo4::test::begin_group(out, "GMST", 0);
  auto record = fo4::test::begin_record(out, "GMST", 0, 0x800, 131);
  edid.raw(std::string_view("fLevelScalingMult"));
  edid.u8(0u);
  fo4::test::write_subrecord(out, "EDID", edid.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  group = fo4::test::begin_group(out, "ECZN", 0);
  record = fo4::test::begin_record(out, "ECZN", 0, 0x801, 131);
  std::vector<std::byte> zone(12);
  zone[9] = std::byte{10};
  fo4::test::write_subrecord(out, "DATA", zone);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}

void write_file(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary)
      .write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

struct Rig {
  fo4::test::TempDir dir{"engine_setting_defaults"};
  radicle_env* env = nullptr;

  explicit Rig(const std::optional<std::vector<std::byte>>& exe,
               const std::vector<std::byte>& records = shadowing_plugin()) {
    const auto plugin = dir.path / "Data" / "Shadow.esm";
    write_file(plugin, records);
    if (exe) write_file(dir.path / "Fallout4.exe", *exe);
    const std::string path = plugin.string();
    const char* paths[1] = {path.c_str()};
    EXPECT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  }
  ~Rig() { radicle_env_destroy(env); }
  Rig(const Rig&) = delete;
  Rig& operator=(const Rig&) = delete;

  radicle_status lookup(const char* name, radicle_game_setting_info** info) const {
    return radicle_game_setting_lookup_or_default(env, name, info);
  }
};
struct InfoGuard {
  radicle_game_setting_info* info = nullptr;
  ~InfoGuard() { radicle_game_setting_free(info); }
};
}  // namespace

// Regression: a setting with no GMST record must still return the built-in value from Fallout4.exe.
TEST(EngineSettingDefaults, LookupFallsBackToTypedDefaultsFromTheExe) {
  const Rig rig(sample_exe());
  InfoGuard f, i, b, s;
  ASSERT_EQ(rig.lookup("fMadeUpRange", &f.info), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(f.info->source, RADICLE_GAME_SETTING_SOURCE_ENGINE_DEFAULT);
  EXPECT_EQ(f.info->kind, RADICLE_GAME_SETTING_FLOAT);
  EXPECT_TRUE(f.info->has_data);
  EXPECT_FLOAT_EQ(f.info->float_value, 2.5F);
  EXPECT_STREQ(f.info->editor_id, "fMadeUpRange");
  EXPECT_EQ(f.info->record.plugin, nullptr);
  ASSERT_EQ(rig.lookup("iMadeUpPenalty", &i.info), RADICLE_STATUS_OK);
  EXPECT_EQ(i.info->kind, RADICLE_GAME_SETTING_INT);
  EXPECT_EQ(i.info->int_value, -7);
  ASSERT_EQ(rig.lookup("bMadeUpFlag", &b.info), RADICLE_STATUS_OK);
  EXPECT_EQ(b.info->kind, RADICLE_GAME_SETTING_BOOL);
  EXPECT_TRUE(b.info->bool_value);
  ASSERT_EQ(rig.lookup("sMadeUpLabel", &s.info), RADICLE_STATUS_OK);
  EXPECT_EQ(s.info->kind, RADICLE_GAME_SETTING_STRING);
  EXPECT_EQ(s.info->string_kind, RADICLE_NAME_INLINE);
  EXPECT_STREQ(s.info->string_value, "made up words");
}

// Regression: the record-only lookup must keep reporting NOT_FOUND for a name only the exe has.
TEST(EngineSettingDefaults, RecordLookupNeverReadsEngineDefaults) {
  const Rig rig(sample_exe());
  radicle_game_setting_info* info = nullptr;
  EXPECT_EQ(radicle_game_setting_lookup(rig.env, "fMadeUpRange", &info), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(info, nullptr);
  InfoGuard g;
  ASSERT_EQ(radicle_game_setting_lookup(rig.env, "fMadeUpShadowed", &g.info), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(g.info->source, RADICLE_GAME_SETTING_SOURCE_RECORD);
}

// Regression: an unknown name must stay NOT_FOUND and leave no handle behind.
TEST(EngineSettingDefaults, UnknownNameIsNotFound) {
  const Rig rig(sample_exe());
  radicle_game_setting_info* info = nullptr;
  EXPECT_EQ(rig.lookup("fMadeUpMissing", &info), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(info, nullptr);
}

// Regression: the mod's GMST record must win over the engine default of the same name.
TEST(EngineSettingDefaults, RecordBeatsEngineDefault) {
  const Rig rig(sample_exe());
  InfoGuard g;
  ASSERT_EQ(rig.lookup("fMadeUpShadowed", &g.info), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(g.info->source, RADICLE_GAME_SETTING_SOURCE_RECORD);
  EXPECT_FLOAT_EQ(g.info->float_value, 9.0F);
  EXPECT_NE(g.info->record.plugin, nullptr);
}

TEST(EngineSettingDefaults, ZoneLevelUsesTheExeWhenTheScalingRecordHasNoValue) {
  FakeExe exe;
  exe.object(std::bit_cast<std::uint32_t>(0.25F), "fLevelScalingMult");
  const Rig rig(exe.bytes, unvalued_scaling_plugin());
  const radicle_form_key zone{"Shadow.esm", 0x801};
  std::uint32_t level = 0;
  std::uint8_t proven = 0;
  ASSERT_EQ(radicle_encounter_zone_level(rig.env, &zone, 30, &level, &proven), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(proven, 1);
  EXPECT_EQ(level, 15u);
}

// Regression: a missing, truncated or garbage exe must report NOT_FOUND, never crash or return values.
TEST(EngineSettingDefaults, BadOrMissingExeIsNotFound) {
  const auto whole = sample_exe();
  auto overlapping = whole;
  overlapping[0x46] = std::byte{2};
  std::copy_n(overlapping.begin() + 0xC8, 40, overlapping.begin() + 0xC8 + 40);
  const std::vector<std::vector<std::byte>> bad{
      overlapping, {}, std::vector<std::byte>(whole.begin(), whole.begin() + 0x50), std::vector<std::byte>(whole.begin(), whole.end() - 1),
      std::vector<std::byte>(4096, std::byte{0x5A})};
  for (const auto& exe : bad) {
    const Rig rig(exe);
    radicle_game_setting_info* info = nullptr;
    EXPECT_EQ(rig.lookup("fMadeUpRange", &info), RADICLE_STATUS_NOT_FOUND);
    EXPECT_EQ(info, nullptr);
  }
  const Rig none(std::nullopt);
  radicle_game_setting_info* info = nullptr;
  EXPECT_EQ(none.lookup("fMadeUpRange", &info), RADICLE_STATUS_NOT_FOUND);
  InfoGuard g;
  EXPECT_EQ(none.lookup("fMadeUpShadowed", &g.info), RADICLE_STATUS_OK);
}

// Regression: section lookup cost grows with the header count, so more than the loader's 96 sections is refused.
TEST(EngineSettingDefaults, SectionCountAboveTheLoaderLimitIsRefused) {
  const Rig allowed(with_sections(96));
  InfoGuard ok;
  ASSERT_EQ(allowed.lookup("fMadeUpRange", &ok.info), RADICLE_STATUS_OK) << radicle_last_error();
  const Rig refused(with_sections(97));
  radicle_game_setting_info* info = nullptr;
  EXPECT_EQ(refused.lookup("fMadeUpRange", &info), RADICLE_STATUS_NOT_FOUND);
}

// Regression: a plugin opened by a relative path must keep its installation when the working directory moves.
TEST(EngineSettingDefaults, EnvFromPluginKeepsTheFolderThePluginWasOpenedFrom) {
  const Rig rig(sample_exe());
  fo4::test::TempDir elsewhere{"engine_setting_defaults_cwd"};
  const auto before = std::filesystem::current_path();
  std::filesystem::current_path(rig.dir.path);
  radicle_plugin* plugin = nullptr;
  const auto opened = radicle_plugin_read_file("Data/Shadow.esm", &plugin);
  std::filesystem::current_path(elsewhere.path);
  radicle_env* env = nullptr;
  const auto built = opened == RADICLE_STATUS_OK ? radicle_env_from_plugin(plugin, &env) : opened;
  radicle_game_setting_info* info = nullptr;
  const auto found = built == RADICLE_STATUS_OK ? radicle_game_setting_lookup_or_default(env, "fMadeUpRange", &info) : built;
  std::filesystem::current_path(before);
  EXPECT_EQ(found, RADICLE_STATUS_OK) << radicle_last_error();
  radicle_game_setting_free(info);
  radicle_env_destroy(env);
  radicle_plugin_destroy(plugin);
}

// Regression: plugins from two installations must not borrow one exe's defaults for the whole environment.
TEST(EngineSettingDefaults, DefaultsAreWithheldWhenPluginsSpanTwoInstallations) {
  const Rig rig(sample_exe());
  fo4::test::TempDir other{"engine_setting_defaults_other"};
  write_file(other.path / "Data" / "Elsewhere.esm", shadowing_plugin());
  write_file(other.path / "Fallout4.exe", sample_exe());
  const std::string first = (rig.dir.path / "Data" / "Shadow.esm").string();
  const std::string second = (other.path / "Data" / "Elsewhere.esm").string();
  const char* paths[2] = {first.c_str(), second.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 2, &env), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_game_setting_info* info = nullptr;
  EXPECT_EQ(radicle_game_setting_lookup_or_default(env, "fMadeUpRange", &info), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(info, nullptr);
  radicle_env_destroy(env);
}
}  // namespace sec_test_engine_setting_defaults
