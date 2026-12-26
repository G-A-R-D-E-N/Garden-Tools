#include "esm_test_helpers.hpp"
#include "fo4/c_api_sound.h"
#include "fo4/environment/world.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/form_links.hpp"
#include "esm_dialogue_audio_fixture.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <set>
#include <tuple>

namespace sec_test_sound {
using fo4::test::esm::words;
namespace {
using Sub = std::pair<std::string, std::vector<std::byte>>;
struct Rec { std::string signature; std::uint32_t id; std::vector<Sub> subs; std::uint16_t version{131}; };
std::vector<std::byte> text(const char* value) {
  fo4::test::ByteWriter out;
  out.raw(value);
  out.u8(0);
  return out.bytes;
}
class SoundTest : public testing::Test {
protected:
  void SetUp() override {
    root = std::filesystem::temp_directory_path() / ("radicle_sound_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    path = root / "Sound.esm";
  }
  void TearDown() override { std::error_code error; std::filesystem::remove_all(root, error); }
  void write(const std::vector<Rec>& records) {
    fo4::test::ByteWriter out;
    const auto h = fo4::test::begin_record(out, "TES4", 1, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1); hedr.u32(static_cast<std::uint32_t>(records.size())); hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, h);
    for (const auto& record : records) {
      const auto group = fo4::test::begin_group(out, record.signature, 0);
      const auto rec = fo4::test::begin_record(out, record.signature, 0, record.id, record.version);
      for (const auto& [tag, bytes] : record.subs) fo4::test::write_subrecord(out, tag, bytes);
      fo4::test::end_record(out, rec); fo4::test::end_group(out, group);
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  }
  fo4::env::Environment load() { const std::filesystem::path paths[] = {path}; return fo4::env::Environment::load(paths); }
  const fo4::env::RecordRef& record(const fo4::env::Environment& env, std::uint32_t id) {
    return *env.winner(fo4::FormKey{fo4::PluginKey::from_filename("Sound.esm"), fo4::LocalFormId{id}});
  }
  std::filesystem::path root, path;
};
TEST_F(SoundTest, StandardAndMarkerExposeEncodedParametersAndFiles) {
  const std::vector<std::byte> bnam{std::byte{0xFE}, std::byte{0xFD}, std::byte{7}, std::byte{9}, std::byte{0x34}, std::byte{0x12}};
  write({{"SNDR", 0x800, {{"CNAM", words({0x1EEF540A})}, {"BNAM", bnam}, {"LNAM", words({0x44332211})},
         {"ANAM", text("sound\\one.xwm")}, {"ANAM", text("sound\\two.wav")}, {"GNAM", words({0x810})}, {"SNAM", words({0x811})}, {"ONAM", words({0x812})}}},
         {"SOUN", 0x801, {{"SDSC", words({0x800})}}}});
  const auto env = load();
  const auto d = fo4::env::decode_sound_descriptor(env, record(env, 0x800));
  ASSERT_TRUE(d.playback); EXPECT_EQ(d.playback->frequency_shift, -2); EXPECT_EQ(d.playback->frequency_variance, -3);
  EXPECT_EQ(d.playback->priority, 7); EXPECT_EQ(d.playback->db_variance, 9); EXPECT_EQ(d.playback->attenuation_hundredths, 0x1234);
  ASSERT_TRUE(d.controls); EXPECT_EQ((*d.controls)[1], 0x22); EXPECT_EQ((*d.controls)[3], 0x44);
  ASSERT_EQ(d.files.size(), 2); EXPECT_EQ(d.files[0], "sound\\one.xwm"); EXPECT_EQ(d.files[1], "sound\\two.wav");
  ASSERT_TRUE(d.category); EXPECT_EQ(d.category->local().value(), 0x810u);
  EXPECT_EQ(d.alternate->local().value(), 0x811u); EXPECT_EQ(d.output_model->local().value(), 0x812u);
  const auto m = fo4::env::decode_sound_marker(env, record(env, 0x801));
  EXPECT_EQ(m.descriptor->local().value(), 0x800u); EXPECT_FALSE(m.repeat);
}
TEST_F(SoundTest, CompoundAndAutoWeaponKeepTheirDistinctLinksAndRateFiles) {
  write({{"SNDR", 0x800, {{"CNAM", words({0x54651A43})}, {"DNAM", words({0x810})}, {"DNAM", words({0x811})}}},
         {"SNDR", 0x801, {{"CNAM", words({0xED157AE3})}, {"BNAM", words({0x812})}, {"ITMC", words({1})},
         {"ITMS", {}}, {"INTV", words({750})}, {"FNAM", text("sound\\auto.xwm")}, {"ITME", {}}}}});
  const auto env = load(); const auto compound = fo4::env::decode_sound_descriptor(env, record(env, 0x800));
  ASSERT_EQ(compound.descriptors.size(), 2); EXPECT_EQ(compound.descriptors[1].local().value(), 0x811u); EXPECT_FALSE(compound.playback);
  const auto weapon = fo4::env::decode_sound_descriptor(env, record(env, 0x801));
  EXPECT_EQ(weapon.base_descriptor->local().value(), 0x812u); EXPECT_FALSE(weapon.playback);
  ASSERT_EQ(weapon.rate_files.size(), 1); EXPECT_EQ(weapon.rate_files[0].rpm, 750u); EXPECT_EQ(weapon.rate_files[0].file, "sound\\auto.xwm");
}
TEST_F(SoundTest, LastControlsAndRepeatStackableFollowPayloadSizeNotFormVersion) {
  fo4::test::ByteWriter repeat; repeat.f32(2); repeat.f32(8); repeat.u8(0x80);
  for (const auto version : {112u, 113u}) {
    write({{"SNDR", 0x800, {{"CNAM", words({0x1EEF540A})}, {"LNAM", words({0})}, {"LNAM", words({0x44332211})}}},
           {"SOUN", 0x801, {{"REPT", repeat.bytes}}, static_cast<std::uint16_t>(version)}});
    const auto env = load(); const auto d = fo4::env::decode_sound_descriptor(env, record(env, 0x800));
    ASSERT_TRUE(d.controls); EXPECT_EQ((*d.controls)[3], 0x44);
    const auto m = fo4::env::decode_sound_marker(env, record(env, 0x801)); ASSERT_TRUE(m.repeat);
    ASSERT_TRUE(m.repeat->stackable.has_value()); EXPECT_EQ(*m.repeat->stackable, 0x80);
    EXPECT_EQ(record(env, 0x801).record->subrecords[0].data, repeat.bytes);
  }
}
TEST_F(SoundTest, MissingKindUsesTheValuesLayoutAndExposesNoKind) {
  const std::vector<std::byte> bnam{std::byte{0xF6}, std::byte{0x05}, std::byte{0xC8}, std::byte{3}, std::byte{0x10}, std::byte{0x27}};
  write({{"SNDR", 0x800, {{"EDID", text("NoKind")}, {"BNAM", bnam}}}, {"SNDR", 0x801, {{"EDID", text("Bare")}}}});
  const auto env = load();
  const auto d = fo4::env::decode_sound_descriptor(env, record(env, 0x800));
  EXPECT_FALSE(d.kind.has_value());
  ASSERT_TRUE(d.playback); EXPECT_EQ(d.playback->frequency_shift, -10); EXPECT_EQ(d.playback->frequency_variance, 5);
  EXPECT_EQ(d.playback->priority, 200); EXPECT_EQ(d.playback->attenuation_hundredths, 10000);
  EXPECT_FALSE(d.base_descriptor);
  const auto bare = fo4::env::decode_sound_descriptor(env, record(env, 0x801));
  EXPECT_FALSE(bare.kind.has_value()); EXPECT_FALSE(bare.playback);
  const radicle_sound_descriptor* view = nullptr;
  const auto name = path.string(); const char* names[] = {name.c_str()}; radicle_env* abi = nullptr;
  ASSERT_EQ(radicle_env_load(names, 1, &abi), RADICLE_STATUS_OK);
  const radicle_record* handle = nullptr;
  ASSERT_EQ(radicle_env_winner(abi, radicle_form_key{"Sound.esm", 0x800}, &handle), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_sound_descriptor_decode(abi, handle, &view), RADICLE_STATUS_OK);
  EXPECT_EQ(view->has_kind, 0); EXPECT_EQ(view->has_playback, 1); EXPECT_EQ(view->playback.frequency_shift, -10);
  radicle_sound_descriptor_free(view); radicle_env_destroy(abi);
}
TEST_F(SoundTest, RateGroupFilenameIsNeverReadAsTopLevelFlags) {
  write({{"SNDR", 0x800, {{"CNAM", words({0x1EEF540A})}, {"BNAM", std::vector<std::byte>(6)}, {"ITMC", words({1})},
         {"ITMS", {}}, {"INTV", words({600})}, {"FNAM", text("abcd")}, {"ITME", {}}}},
         {"SNDR", 0x801, {{"CNAM", words({0x1EEF540A})}, {"FNAM", words({0x06000010})}}}});
  const auto env = load();
  const auto d = fo4::env::decode_sound_descriptor(env, record(env, 0x800));
  ASSERT_EQ(d.rate_files.size(), 1u); EXPECT_EQ(d.rate_files[0].rpm, 600u); EXPECT_EQ(d.rate_files[0].file, "abcd");
  EXPECT_THROW(fo4::env::decode_sound_descriptor(env, record(env, 0x801)), fo4::env::WorldDecodeError);
}
TEST_F(SoundTest, UnknownKindsSizesAndIncompleteRateGroupsFailClosed) {
  for (const auto& subs : std::vector<std::vector<Sub>>{
       {{"CNAM", words({0x1234})}}, {{"CNAM", words({0x1EEF540A})}, {"BNAM", words({1})}}, {{"CNAM", words({0x1EEF540A})}, {"CNAM", words({0x1EEF540A})}},
       {{"CNAM", words({0xED157AE3})}, {"ITMC", words({1})}, {"ITMS", {}}},
       {{"CNAM", words({0xED157AE3})}, {"ITMC", words({0})}, {"ITMS", {}}, {"INTV", words({10})}, {"FNAM", text("a.wav")}, {"ITME", {}}}}) {
    write({{"SNDR", 0x800, subs}}); const auto env = load();
    EXPECT_THROW(fo4::env::decode_sound_descriptor(env, record(env, 0x800)), fo4::env::WorldDecodeError);
  }
}
TEST_F(SoundTest, RepeatOptionalTailAndFootstepCategoriesPreservePresenceAndOrder) {
  fo4::test::ByteWriter times; times.f32(2.5f); times.f32(8.0f);
  for (const bool tail : {false, true}) {
    auto bytes = times.bytes; if (tail) bytes.push_back(std::byte{0x80});
    write({{"SOUN", 0x800, {{"REPT", bytes}}}, {"FSTS", 0x801, {{"XCNT", words({1, 2, 0, 1, 1})}, {"DATA", words({0x815, 0x814, 0x812, 0x813, 0x811})}}}});
    const auto env = load(); const auto m = fo4::env::decode_sound_marker(env, record(env, 0x800));
    ASSERT_TRUE(m.repeat); EXPECT_EQ(m.repeat->min_time, 2.5f); EXPECT_EQ(m.repeat->max_time, 8.0f);
    EXPECT_EQ(m.repeat->stackable.has_value(), tail);
    if (tail) { EXPECT_EQ(*m.repeat->stackable, 0x80); }
    const auto f = fo4::env::decode_footstep_set(env, record(env, 0x801));
    EXPECT_EQ(f.categories[0][0].local().value(), 0x811u); ASSERT_EQ(f.categories[1].size(), 2);
    EXPECT_EQ(f.categories[1][1].local().value(), 0x813u); EXPECT_TRUE(f.categories[2].empty());
    EXPECT_EQ(f.categories[3][0].local().value(), 0x814u); EXPECT_EQ(f.categories[4][0].local().value(), 0x815u);
  }
  write({{"FSTS", 0x800, {{"XCNT", words({0xFFFFFFFF, 0, 0, 0, 0})}, {"DATA", {}}}}}); const auto env = load();
  EXPECT_THROW(fo4::env::decode_footstep_set(env, record(env, 0x800)), fo4::env::WorldDecodeError);
}
TEST_F(SoundTest, MarkerToStandardResolvesFilesNativelyAndThroughTheCAbi) {
  write({{"SNDR", 0x800, {{"CNAM", words({0x1EEF540A})}, {"ANAM", text("sound\\one.xwm")}, {"ANAM", text("sound\\two.wav")}}},
         {"SOUN", 0x801, {{"SDSC", words({0x800})}}}});
  const auto env = load();
  const std::vector<std::string_view> want{"sound\\one.xwm", "sound\\two.wav"};
  EXPECT_EQ(fo4::env::resolve_sound_files(env, record(env, 0x800)), want);
  EXPECT_EQ(fo4::env::resolve_sound_files(env, record(env, 0x801)), want);
  const auto name = path.string(); const char* names[] = {name.c_str()}; radicle_env* abi = nullptr;
  ASSERT_EQ(radicle_env_load(names, 1, &abi), RADICLE_STATUS_OK);
  const radicle_record* handle = nullptr;
  ASSERT_EQ(radicle_env_winner(abi, radicle_form_key{"Sound.esm", 0x801}, &handle), RADICLE_STATUS_OK);
  const radicle_sound_file_list* list = nullptr;
  ASSERT_EQ(radicle_sound_resolve_files(abi, handle, &list), RADICLE_STATUS_OK);
  ASSERT_EQ(list->file_count, 2u);
  EXPECT_STREQ(list->files[0].path, "sound\\one.xwm"); EXPECT_STREQ(list->files[1].path, "sound\\two.wav");
  radicle_sound_file_list_free(list); radicle_env_destroy(abi);
}
TEST_F(SoundTest, CompoundConcatenatesChildFilesInDescriptorOrder) {
  write({{"SNDR", 0x800, {{"CNAM", words({0x54651A43})}, {"DNAM", words({0x801})}, {"DNAM", words({0x802})}}},
         {"SNDR", 0x801, {{"CNAM", words({0x1EEF540A})}, {"ANAM", text("a.wav")}}},
         {"SNDR", 0x802, {{"CNAM", words({0x1EEF540A})}, {"ANAM", text("b.wav")}, {"ANAM", text("c.wav")}}}});
  const auto env = load();
  EXPECT_EQ(fo4::env::resolve_sound_files(env, record(env, 0x800)), (std::vector<std::string_view>{"a.wav", "b.wav", "c.wav"}));
}
TEST_F(SoundTest, AutoWeaponResolvesBaseFilesThenRateFiles) {
  write({{"SNDR", 0x800, {{"CNAM", words({0x1EEF540A})}, {"ANAM", text("base.wav")}}},
         {"SNDR", 0x801, {{"CNAM", words({0xED157AE3})}, {"BNAM", words({0x800})}, {"ITMC", words({2})},
          {"ITMS", {}}, {"INTV", words({600})}, {"FNAM", text("r1.wav")}, {"ITME", {}},
          {"ITMS", {}}, {"INTV", words({900})}, {"FNAM", text("r2.wav")}, {"ITME", {}}}}});
  const auto env = load();
  EXPECT_EQ(fo4::env::resolve_sound_files(env, record(env, 0x801)), (std::vector<std::string_view>{"base.wav", "r1.wav", "r2.wav"}));
}
TEST_F(SoundTest, DescriptorCyclesFailClosed) {
  write({{"SNDR", 0x800, {{"CNAM", words({0x54651A43})}, {"DNAM", words({0x801})}}}, {"SNDR", 0x801, {{"CNAM", words({0x54651A43})}, {"DNAM", words({0x800})}}},
         {"SNDR", 0x802, {{"CNAM", words({0xED157AE3})}, {"BNAM", words({0x802})}}}, {"SOUN", 0x803, {{"SDSC", words({0x800})}}}});
  const auto env = load();
  for (const std::uint32_t id : {0x800u, 0x802u, 0x803u}) { EXPECT_THROW(fo4::env::resolve_sound_files(env, record(env, id)), fo4::env::WorldDecodeError); }
}
TEST_F(SoundTest, UnresolvedLinksFailClosed) {
  write({{"SOUN", 0x800, {{"SDSC", words({0x900})}}}, {"SOUN", 0x801, {}}, {"SNDR", 0x802, {{"CNAM", words({0x54651A43})}, {"DNAM", words({0x900})}}},
         {"SNDR", 0x803, {{"CNAM", words({0x54651A43})}, {"DNAM", words({0})}}}, {"SNDR", 0x804, {{"CNAM", words({0xED157AE3})}}}});
  const auto env = load();
  for (const std::uint32_t id : {0x800u, 0x801u, 0x802u, 0x803u, 0x804u}) {
    EXPECT_THROW(fo4::env::resolve_sound_files(env, record(env, id)), fo4::env::WorldDecodeError);
  }
}
TEST_F(SoundTest, UnknownKindAndNonSoundTargetsFailClosed) {
  write({{"SNDR", 0x800, {{"CNAM", words({0x1234})}, {"ANAM", text("x.wav")}}},
         {"SOUN", 0x801, {{"SDSC", words({0x800})}}}, {"FSTP", 0x802, {{"DATA", words({0})}}}, {"SOUN", 0x803, {{"SDSC", words({0x802})}}}});
  const auto env = load();
  for (const std::uint32_t id : {0x800u, 0x801u, 0x802u, 0x803u}) {
    EXPECT_THROW(fo4::env::resolve_sound_files(env, record(env, id)), fo4::env::WorldDecodeError);
  }
}
TEST_F(SoundTest, ChainsStopAtTheDepthLimitOfEightDescriptors) {
  for (const std::uint32_t levels : {7u, 8u}) {
    std::vector<Rec> records;
    for (std::uint32_t i = 0; i < levels; ++i) {
      records.push_back({"SNDR", 0x800 + i, {{"CNAM", words({0x54651A43})}, {"DNAM", words({0x801 + i})}}});
    }
    records.push_back({"SNDR", 0x800 + levels, {{"CNAM", words({0x1EEF540A})}, {"ANAM", text("deep.wav")}}});
    write(records);
    const auto env = load();
    if (levels == 7) {
      EXPECT_EQ(fo4::env::resolve_sound_files(env, record(env, 0x800)), (std::vector<std::string_view>{"deep.wav"}));
    } else { EXPECT_THROW(fo4::env::resolve_sound_files(env, record(env, 0x800)), fo4::env::WorldDecodeError); }
  }
}
TEST_F(SoundTest, WideFanOutChainsStopAtTheVisitLimit) {
  std::vector<Rec> records;
  for (std::uint32_t level = 0; level < 7; ++level) {
    Rec compound{"SNDR", 0x800 + level, {{"CNAM", words({0x54651A43})}}};
    for (std::uint32_t i = 0; i < 20; ++i) compound.subs.push_back({"DNAM", words({0x801 + level})});
    records.push_back(compound);
  }
  records.push_back({"SNDR", 0x807, {{"CNAM", words({0x1EEF540A})}, {"ANAM", text("leaf.wav")}}});
  write(records);
  const auto env = load();
  EXPECT_THROW(fo4::env::resolve_sound_files(env, record(env, 0x800)), fo4::env::WorldDecodeError);
}
TEST_F(SoundTest, FileListLimitIsInclusiveAt4096Files) {
  for (const unsigned count : {4096u, 4097u}) {
    std::vector<Sub> subs{{"CNAM", words({0x1EEF540A})}};
    for (unsigned i = 0; i < count; ++i) subs.push_back({"ANAM", text("a.wav")});
    write({{"SNDR", 0x800, subs}});
    const auto env = load();
    if (count == 4096u) {
      EXPECT_EQ(fo4::env::resolve_sound_files(env, record(env, 0x800)).size(), 4096u);
    } else { EXPECT_THROW(fo4::env::resolve_sound_files(env, record(env, 0x800)), fo4::env::WorldDecodeError); }
  }
}
TEST_F(SoundTest, CAbiRejectsACycleAndNullArgumentsWithoutAList) {
  write({{"SNDR", 0x800, {{"CNAM", words({0x54651A43})}, {"DNAM", words({0x800})}}}});
  const auto name = path.string(); const char* names[] = {name.c_str()}; radicle_env* abi = nullptr;
  ASSERT_EQ(radicle_env_load(names, 1, &abi), RADICLE_STATUS_OK);
  const radicle_record* handle = nullptr;
  ASSERT_EQ(radicle_env_winner(abi, radicle_form_key{"Sound.esm", 0x800}, &handle), RADICLE_STATUS_OK);
  const radicle_sound_file_list* list = nullptr;
  EXPECT_NE(radicle_sound_resolve_files(abi, handle, &list), RADICLE_STATUS_OK);
  EXPECT_EQ(list, nullptr);
  EXPECT_EQ(radicle_sound_resolve_files(nullptr, handle, &list), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_sound_resolve_files(abi, nullptr, &list), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_sound_resolve_files(abi, handle, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(abi);
}
TEST_F(SoundTest, CAbiResolveFilesRefusesARecordFromAnotherEnvironment) {
  write({{"SNDR", 0x800, {{"CNAM", words({0x1EEF540A})}, {"ANAM", text("sound\\one.xwm")}, {"ANAM", text("sound\\two.wav")}}}});
  const auto name = path.string(); const char* names[] = {name.c_str()};
  radicle_env* env_a = nullptr; radicle_env* env_b = nullptr;
  ASSERT_EQ(radicle_env_load(names, 1, &env_a), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_env_load(names, 1, &env_b), RADICLE_STATUS_OK);
  const radicle_record* handle = nullptr;
  ASSERT_EQ(radicle_env_winner(env_a, radicle_form_key{"Sound.esm", 0x800}, &handle), RADICLE_STATUS_OK);
  const radicle_sound_file_list* list = nullptr;
  EXPECT_EQ(radicle_sound_resolve_files(env_b, handle, &list), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("does not belong"), std::string::npos);
  EXPECT_EQ(list, nullptr);
  ASSERT_EQ(radicle_sound_resolve_files(env_a, handle, &list), RADICLE_STATUS_OK);
  ASSERT_EQ(list->file_count, 2u);
  radicle_sound_file_list_free(list); radicle_env_destroy(env_b); radicle_env_destroy(env_a);
}
TEST_F(SoundTest, CAbiResolveFilesOfANonSoundRecordFailsClosedWithoutAList) {
  write({{"STAT", 0x800, {{"DATA", words({0})}}}});
  const auto name = path.string(); const char* names[] = {name.c_str()}; radicle_env* abi = nullptr;
  ASSERT_EQ(radicle_env_load(names, 1, &abi), RADICLE_STATUS_OK);
  const radicle_record* handle = nullptr;
  ASSERT_EQ(radicle_env_winner(abi, radicle_form_key{"Sound.esm", 0x800}, &handle), RADICLE_STATUS_OK);
  const radicle_sound_file_list* list = nullptr;
  EXPECT_NE(radicle_sound_resolve_files(abi, handle, &list), RADICLE_STATUS_OK);
  EXPECT_EQ(list, nullptr);
  EXPECT_FALSE(std::string(radicle_last_error()).empty());
  radicle_env_destroy(abi);
}
std::vector<fo4::env::SoundRateFile> rates(std::initializer_list<std::uint32_t> values) {
  std::vector<fo4::env::SoundRateFile> out;
  for (const auto value : values) out.push_back({value, {}});
  return out;
}
TEST(SoundPlaybackRules, AutoWeaponRateChoosesTheNearestEntryWithTiesToTheHigherEntry) {
  const auto list = rates({420, 540, 660, 780, 900});
  EXPECT_EQ(fo4::env::select_rate_file_index(list, 400), std::optional<std::size_t>{0});
  EXPECT_EQ(fo4::env::select_rate_file_index(list, 479), std::optional<std::size_t>{0});
  EXPECT_EQ(fo4::env::select_rate_file_index(list, 480), std::optional<std::size_t>{1});
  EXPECT_EQ(fo4::env::select_rate_file_index(list, 1000), std::optional<std::size_t>{4});
  EXPECT_EQ(fo4::env::select_rate_file_index(rates({420, 540, 600, 780, 1020}), 690), std::optional<std::size_t>{3});
}
TEST(SoundPlaybackRules, AutoWeaponRateSkipsZeroEntriesAndReturnsTheStoredIndex) {
  const auto list = rates({0, 420, 0, 540});
  EXPECT_EQ(fo4::env::select_rate_file_index(list, 500), std::optional<std::size_t>{3});
  EXPECT_EQ(fo4::env::select_rate_file_index(list, 100), std::optional<std::size_t>{1});
  EXPECT_FALSE(fo4::env::select_rate_file_index(rates({0, 0}), 500));
  EXPECT_FALSE(fo4::env::select_rate_file_index({}, 500));
}
TEST(SoundPlaybackRules, StandardChooserReturnsTheOnlyFileAndNeverRepeatsAConsecutivePick) {
  EXPECT_EQ(fo4::env::select_standard_file_index(1, 0, std::nullopt), 0u);
  EXPECT_EQ(fo4::env::select_standard_file_index(1, 0, 0u), 0u);
  EXPECT_THROW(fo4::env::select_standard_file_index(1, 1, std::nullopt), fo4::env::WorldDecodeError);
  EXPECT_THROW(fo4::env::select_standard_file_index(0, 0, std::nullopt), fo4::env::WorldDecodeError);
  for (std::size_t previous = 0; previous < 3; ++previous) {
    for (std::size_t draw = 0; draw < 3; ++draw) {
      EXPECT_EQ(fo4::env::select_standard_file_index(3, draw, previous), draw == previous ? (draw + 1) % 3 : draw);
    }
  }
  std::optional<std::size_t> previous;
  for (const std::size_t draw : {0u, 0u, 1u, 2u, 2u, 0u, 1u, 1u}) {
    const auto pick = fo4::env::select_standard_file_index(3, draw, previous);
    if (previous) { EXPECT_NE(pick, *previous); }
    previous = pick;
  }
}
TEST(SoundPlaybackRules, DerivedFrequencyFactorClampsAtBothEnds) {
  EXPECT_DOUBLE_EQ(fo4::env::sound_frequency_factor(0), 1.0);
  EXPECT_NEAR(fo4::env::sound_frequency_factor(-30), 0.7, 1e-12);
  EXPECT_DOUBLE_EQ(fo4::env::sound_frequency_factor(100), 2.0);
  EXPECT_DOUBLE_EQ(fo4::env::sound_frequency_factor(127), 2.0);
  EXPECT_DOUBLE_EQ(fo4::env::sound_frequency_factor(-100), 0.1);
  EXPECT_DOUBLE_EQ(fo4::env::sound_frequency_factor(-128), 0.1);
}
TEST(SoundPlaybackRules, DerivedLoopingIsAnyOfTheLoopBitsInByteOne) {
  for (const std::uint8_t control : std::initializer_list<std::uint8_t>{0x08, 0x10, 0x20, 0x38}) EXPECT_TRUE(fo4::env::sound_is_looping(control));
  for (const std::uint8_t control : std::initializer_list<std::uint8_t>{0x00, 0x07, 0x40, 0x80, 0xC7}) EXPECT_FALSE(fo4::env::sound_is_looping(control));
}
TEST(SoundPlaybackRules, DerivedSidechainAndRumbleSendsScaleAndClamp) {
  EXPECT_DOUBLE_EQ(fo4::env::sound_sidechain_send(0), 0.0);
  EXPECT_NEAR(fo4::env::sound_sidechain_send(50), 0.5, 1e-12);
  EXPECT_DOUBLE_EQ(fo4::env::sound_sidechain_send(100), 1.0);
  EXPECT_DOUBLE_EQ(fo4::env::sound_sidechain_send(255), 1.0);
  EXPECT_DOUBLE_EQ(fo4::env::sound_small_rumble_send(0xF0), 0.0);
  EXPECT_DOUBLE_EQ(fo4::env::sound_big_rumble_send(0xF0), 1.0);
  EXPECT_DOUBLE_EQ(fo4::env::sound_small_rumble_send(0x0F), 1.0);
  EXPECT_DOUBLE_EQ(fo4::env::sound_big_rumble_send(0x0F), 0.0);
  EXPECT_DOUBLE_EQ(fo4::env::sound_small_rumble_send(0x21), 1.0 / 15.0);
  EXPECT_DOUBLE_EQ(fo4::env::sound_big_rumble_send(0x21), 2.0 / 15.0);
}
TEST(SoundPlaybackRules, CAbiMatchesTheNativeRulesAndRejectsBadArguments) {
  const radicle_sound_rate_file rate_files[] = {{420, "a.wav"}, {540, "b.wav"}, {780, "c.wav"}};
  int32_t has = 0;
  size_t index = 99;
  EXPECT_EQ(radicle_sound_select_rate_file(rate_files, 3, 480, &has, &index), RADICLE_STATUS_OK);
  EXPECT_EQ(has, 1); EXPECT_EQ(index, 1u);
  EXPECT_EQ(radicle_sound_select_rate_file(rate_files, 3, 1000, &has, &index), RADICLE_STATUS_OK);
  EXPECT_EQ(index, 2u);
  EXPECT_EQ(radicle_sound_select_rate_file(nullptr, 0, 480, &has, &index), RADICLE_STATUS_OK);
  EXPECT_EQ(has, 0);
  EXPECT_EQ(radicle_sound_select_rate_file(nullptr, 3, 480, &has, &index), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_sound_select_rate_file(rate_files, 3, 480, nullptr, &index), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_sound_select_standard_file(3, 1, 1, 1, &index), RADICLE_STATUS_OK);
  EXPECT_EQ(index, 2u);
  EXPECT_EQ(radicle_sound_select_standard_file(3, 1, 0, 0, &index), RADICLE_STATUS_OK);
  EXPECT_EQ(index, 1u);
  EXPECT_EQ(radicle_sound_select_standard_file(3, 3, 0, 0, &index), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_sound_select_standard_file(1, 0, 0, 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  double value = 0;
  int32_t looping = 0;
  EXPECT_EQ(radicle_sound_frequency_factor(127, &value), RADICLE_STATUS_OK);
  EXPECT_DOUBLE_EQ(value, 2.0);
  EXPECT_EQ(radicle_sound_frequency_factor(-100, &value), RADICLE_STATUS_OK);
  EXPECT_DOUBLE_EQ(value, 0.1);
  EXPECT_EQ(radicle_sound_frequency_factor(0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_sound_is_looping(0x10, &looping), RADICLE_STATUS_OK);
  EXPECT_EQ(looping, 1);
  EXPECT_EQ(radicle_sound_is_looping(0x40, &looping), RADICLE_STATUS_OK);
  EXPECT_EQ(looping, 0);
  EXPECT_EQ(radicle_sound_sidechain_send(255, &value), RADICLE_STATUS_OK);
  EXPECT_DOUBLE_EQ(value, 1.0);
  EXPECT_EQ(radicle_sound_small_rumble_send(0x0F, &value), RADICLE_STATUS_OK);
  EXPECT_DOUBLE_EQ(value, 1.0);
  EXPECT_EQ(radicle_sound_big_rumble_send(0xF0, &value), RADICLE_STATUS_OK);
  EXPECT_DOUBLE_EQ(value, 1.0);
  EXPECT_EQ(radicle_sound_big_rumble_send(0xF0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}
}
}  // namespace sec_test_sound

namespace sec_test_sound_authoring {
namespace {
using namespace fo4::test::sound;
constexpr auto k_updated = fo4::ScalarMutationStatus::updated;
constexpr auto k_missing = fo4::ScalarMutationStatus::subrecord_missing;
constexpr auto k_link_updated = fo4::FormLinkFieldMutationStatus::updated;
constexpr auto k_link_missing = fo4::FormLinkFieldMutationStatus::subrecord_missing;
constexpr auto k_list_updated = fo4::schema::FormLinkListMutationStatus::updated;
bool scalar_refused(fo4::Plugin& plugin, std::uint32_t id, const char* path, std::size_t index, const char* value) {
  return refused(plugin, [&] { scalar(plugin, id, path, index, value); });
}
bool link_refused(fo4::Plugin& plugin, std::uint32_t id, const char* path, std::size_t index, const fo4::FormKey& target) {
  return refused(plugin, [&] { link(plugin, id, path, index, target); });
}
}
TEST(SoundAuthoring, ADuplicatedKindRefusesBothDescriptorLayouts) {
  auto entries = fixture();
  for (auto& entry : entries) {
    if (entry.id == k_std || entry.id == k_auto) {
      for (std::size_t i = 0; i < entry.subs.size(); ++i) {
        if (entry.subs[i].first == "CNAM") {
          entry.subs.insert(entry.subs.begin() + static_cast<std::ptrdiff_t>(i) + 1, entry.subs[i]);
          break;
        }
      }
    }
  }
  auto plugin = read(build(entries));
  const auto before = snapshot(plugin);
  EXPECT_EQ(scalar(plugin, k_std, "SNDR\\FrequencyShift", 0, "-10"), k_missing);
  EXPECT_EQ(scalar(plugin, k_std, "SNDR\\StaticAttenuation", 0, "1"), k_missing);
  EXPECT_EQ(link(plugin, k_auto, "SNDR\\BaseDescriptor", 0, key(k_compound)), k_link_missing);
  EXPECT_EQ(snapshot(plugin), before);
}
TEST(SoundAuthoring, DescriptorValuesFollowTheKindDiscriminatorIncludingAMissingKind) {
  auto plugin = read(build(fixture()));
  const auto before = snapshot(plugin);
  EXPECT_EQ(scalar(plugin, k_std, "SNDR\\FrequencyShift", 0, "-10"), k_updated);
  EXPECT_EQ(scalar(plugin, k_std, "SNDR\\FrequencyVariance", 0, "-128"), k_updated);
  EXPECT_EQ(scalar(plugin, k_std, "SNDR\\Priority", 0, "200"), k_updated);
  EXPECT_EQ(scalar(plugin, k_std, "SNDR\\DbVariance", 0, "9"), k_updated);
  EXPECT_EQ(scalar(plugin, k_std, "SNDR\\StaticAttenuation", 0, "65535"), k_updated);
  EXPECT_EQ(payloads(plugin, k_std, "BNAM").at(0), raw({0xF6, 0x80, 200, 9, 0xFF, 0xFF}));
  EXPECT_TRUE(scalar_refused(plugin, k_std, "SNDR\\FrequencyShift", 0, "128"));
  EXPECT_TRUE(scalar_refused(plugin, k_std, "SNDR\\FrequencyShift", 0, "-129"));
  EXPECT_TRUE(scalar_refused(plugin, k_std, "SNDR\\Priority", 0, "-1"));
  EXPECT_TRUE(scalar_refused(plugin, k_std, "SNDR\\StaticAttenuation", 0, "65536"));
  EXPECT_EQ(scalar(plugin, k_nokind, "SNDR\\FrequencyShift", 0, "-1"), k_updated);
  EXPECT_EQ(payloads(plugin, k_nokind, "BNAM").at(0), raw({0xFF, 0, 0, 0, 0, 0}));
  EXPECT_EQ(scalar(plugin, k_auto, "SNDR\\FrequencyShift", 0, "1"), k_missing);
  EXPECT_EQ(scalar(plugin, k_bare, "SNDR\\Priority", 0, "1"), k_missing);
  EXPECT_EQ(scalar(plugin, k_compound, "SNDR\\Priority", 0, "1"), k_missing);
  EXPECT_EQ(link(plugin, k_std, "SNDR\\BaseDescriptor", 0, key(k_auto)), k_link_missing);
  EXPECT_EQ(link(plugin, k_nokind, "SNDR\\BaseDescriptor", 0, key(k_auto)), k_link_missing);
  EXPECT_EQ(link(plugin, k_auto, "SNDR\\BaseDescriptor", 0, key(k_compound)), k_link_updated);
  EXPECT_EQ(payloads(plugin, k_auto, "BNAM").at(0), words({k_compound}));
  EXPECT_TRUE(link_refused(plugin, k_auto, "SNDR\\BaseDescriptor", 0, key(k_misc)));
  EXPECT_TRUE(link_refused(plugin, k_auto, "SNDR\\BaseDescriptor", 0, fo4::FormKey{}));
  EXPECT_EQ(scalar(plugin, k_std, "SNDR\\ValuesUnknown", 0, "4"), k_updated);
  EXPECT_EQ(scalar(plugin, k_std, "SNDR\\Looping", 0, "16"), k_updated);
  EXPECT_EQ(scalar(plugin, k_std, "SNDR\\RumbleSendValue", 0, "255"), k_updated);
  EXPECT_EQ(payloads(plugin, k_std, "LNAM").at(0), raw({4, 16, 2, 255}));
  EXPECT_EQ(scalar(plugin, k_bare, "SNDR\\Sidechain", 0, "1"), k_missing);
  const auto reloaded = reload(plugin);
  const auto after = snapshot(reloaded);
  for (const auto& [record, bytes] : before) {
    if (record != key(k_std) && record != key(k_nokind) && record != key(k_auto)) { EXPECT_EQ(after.at(record), bytes) << record.to_string(); }
  }
  EXPECT_EQ(order(reloaded, k_std), order(read(build(fixture())), k_std));
  const SavedEnvironment saved(reloaded);
  const auto standard = fo4::env::decode_sound_descriptor(saved.env(), saved.record(k_std));
  ASSERT_TRUE(standard.playback);
  EXPECT_EQ(standard.playback->frequency_shift, -10);
  EXPECT_EQ(standard.playback->frequency_variance, -128);
  EXPECT_EQ(standard.playback->priority, 200);
  EXPECT_EQ(standard.playback->attenuation_hundredths, 65535);
  const auto nokind = fo4::env::decode_sound_descriptor(saved.env(), saved.record(k_nokind));
  EXPECT_FALSE(nokind.kind.has_value());
  EXPECT_EQ(nokind.playback->frequency_shift, -1);
  EXPECT_EQ(fo4::env::decode_sound_descriptor(saved.env(), saved.record(k_auto)).base_descriptor, key(k_compound));
}
TEST(SoundAuthoring, DescriptorLinksStringsAndRateGroupsEditInPlace) {
  auto plugin = read(build(fixture()));
  EXPECT_EQ(link(plugin, k_std, "SNDR\\Category", 0, key(k_snct)), fo4::FormLinkFieldMutationStatus::unchanged);
  EXPECT_TRUE(link_refused(plugin, k_std, "SNDR\\Category", 0, key(k_misc)));
  EXPECT_TRUE(link_refused(plugin, k_std, "SNDR\\Category", 0, fo4::FormKey{}));
  EXPECT_EQ(link(plugin, k_std, "SNDR\\AlternateSoundFor", 0, key(k_auto)), k_link_updated);
  EXPECT_TRUE(link_refused(plugin, k_std, "SNDR\\AlternateSoundFor", 0, key(k_snct)));
  EXPECT_TRUE(link_refused(plugin, k_std, "SNDR\\OutputModel", 0, key(k_snct)));
  EXPECT_TRUE(link_refused(plugin, k_std, "SNDR\\OutputModel", 0, fo4::FormKey{fo4::PluginKey::from_filename("Other.esm"), fo4::LocalFormId{0x900}}));
  EXPECT_EQ(link(plugin, k_bare, "SNDR\\OutputModel", 0, key(k_sopm)), k_link_missing);
  EXPECT_EQ(count(plugin, k_compound, "SNDR\\Descriptors"), 2u);
  EXPECT_EQ(list_link(plugin, k_compound, "SNDR\\Descriptors", 1, key(k_auto)), k_list_updated);
  EXPECT_EQ(list_link(plugin, k_compound, "SNDR\\Descriptors", 2, key(k_auto)), fo4::schema::FormLinkListMutationStatus::index_out_of_range);
  EXPECT_EQ(list_link(plugin, k_compound, "SNDR\\Descriptors", 0, key(k_must)), fo4::schema::FormLinkListMutationStatus::target_type_mismatch);
  EXPECT_EQ(payloads(plugin, k_compound, "DNAM"), (std::vector<Bytes>{words({k_std}), words({k_auto})}));
  EXPECT_EQ(count(plugin, k_std, "SNDR\\Sounds"), 2u);
  EXPECT_EQ(text(plugin, k_std, "SNDR\\Sounds", 1, "sound\\c.xwm"), k_updated);
  EXPECT_EQ(text(plugin, k_std, "SNDR\\Sounds", 2, "x.wav"), k_missing);
  EXPECT_EQ(text(plugin, k_std, "SNDR\\Notes", 0, "n"), k_missing);
  EXPECT_EQ(count(plugin, k_auto, "SNDR\\RateOfFireRpm"), 2u);
  EXPECT_EQ(scalar(plugin, k_auto, "SNDR\\RateOfFireRpm", 1, "1200"), k_updated);
  EXPECT_EQ(text(plugin, k_auto, "SNDR\\RateOfFireFile", 0, "sound\\fast.xwm"), k_updated);
  EXPECT_EQ(scalar(plugin, k_auto, "SNDR\\RateOfFireRpm", 2, "1"), k_missing);
  EXPECT_EQ(count(plugin, k_std, "SNDR\\RateOfFireFile"), 0u);
  EXPECT_EQ(order(plugin, k_auto), order(read(build(fixture())), k_auto));
  const SavedEnvironment saved(reload(plugin));
  const auto standard = fo4::env::decode_sound_descriptor(saved.env(), saved.record(k_std));
  EXPECT_EQ(standard.alternate, key(k_auto));
  ASSERT_EQ(standard.files.size(), 2u);
  EXPECT_EQ(standard.files[1], "sound\\c.xwm");
  const auto weapon = fo4::env::decode_sound_descriptor(saved.env(), saved.record(k_auto));
  ASSERT_EQ(weapon.rate_files.size(), 2u);
  EXPECT_EQ(weapon.rate_files[0].file, "sound\\fast.xwm");
  EXPECT_EQ(weapon.rate_files[1].rpm, 1200u);
  EXPECT_EQ(fo4::env::decode_sound_descriptor(saved.env(), saved.record(k_compound)).descriptors.at(1), key(k_auto));
}
TEST(SoundAuthoring, MalformedRateGroupsRefuseCountsAndEditsWithoutChangingBytes) {
  for (int defect = 0; defect < 8; ++defect) {
    SCOPED_TRACE(defect);
    auto entries = fixture();
    auto& subs = entries[2].subs;
    switch (defect) {
      case 0: subs.insert(subs.begin() + 4, {"FNAM", zstr("stray.wav")}); break;
      case 1: subs[3].second = words({3}); break;
      case 2: subs.erase(subs.begin() + 7); break;
      case 3: subs[4].second = raw({1}); break;
      case 4: subs[5].second = raw({1, 2, 3}); break;
      case 5: subs[6].second = raw({1, 2, 3}); break;
      case 6: subs.insert(subs.begin() + 3, subs[3]); break;
      case 7: subs.insert(subs.begin() + 6, subs[5]); break;
    }
    auto plugin = read(build(entries));
    const auto before = fo4::write_plugin(plugin);
    const SavedEnvironment saved(plugin);
    EXPECT_THROW(fo4::env::decode_sound_descriptor(saved.env(), saved.record(k_auto)), fo4::env::WorldDecodeError);
    EXPECT_THROW(count(plugin, k_auto, "SNDR\\RateOfFireRpm"), std::exception);
    EXPECT_THROW(count(plugin, k_auto, "SNDR\\RateOfFireFile"), std::exception);
    EXPECT_TRUE(scalar_refused(plugin, k_auto, "SNDR\\RateOfFireRpm", 0, "1200"));
    EXPECT_TRUE(refused(plugin, [&] { text(plugin, k_auto, "SNDR\\RateOfFireFile", 0, "new.wav"); }));
    EXPECT_EQ(fo4::write_plugin(plugin), before);
  }
}
TEST(SoundAuthoring, DescriptorListAppendsAndRemovesEntries) {
  auto plugin = read(build(fixture()));
  const auto std_key = key(k_std);
  const auto auto_key = key(k_auto);
  EXPECT_EQ(fo4::insert_record_list_element(plugin, key(k_bare), "SNDR\\Descriptors", 0, &std_key), fo4::FieldStatus::ok);
  EXPECT_EQ(fo4::insert_record_list_element(plugin, key(k_bare), "SNDR\\Descriptors", 1, &auto_key), fo4::FieldStatus::ok);
  EXPECT_EQ(payloads(plugin, k_bare, "DNAM"), (std::vector<Bytes>{words({k_std}), words({k_auto})}));
  EXPECT_EQ(fo4::insert_record_list_element(plugin, key(k_compound), "SNDR\\Descriptors", 2, &auto_key), fo4::FieldStatus::ok);
  EXPECT_EQ(payloads(plugin, k_compound, "DNAM"), (std::vector<Bytes>{words({k_std}), words({k_nokind}), words({k_auto})}));
  EXPECT_EQ(fo4::remove_record_list_element(plugin, key(k_compound), "SNDR\\Descriptors", 0), fo4::FieldStatus::ok);
  EXPECT_EQ(payloads(plugin, k_compound, "DNAM"), (std::vector<Bytes>{words({k_nokind}), words({k_auto})}));
  const auto misc_key = key(k_misc);
  EXPECT_EQ(fo4::insert_record_list_element(plugin, key(k_bare), "SNDR\\Descriptors", 2, &misc_key), fo4::FieldStatus::target_type_mismatch);
}
TEST(SoundAuthoring, UnknownFixedLinkWidthsRefuseWithoutChangingBytes) {
  const std::tuple<std::uint32_t, const char*, const char*, std::uint32_t> cases[] = {
      {k_std, "GNAM", "SNDR\\Category", k_snct}, {k_std, "SNAM", "SNDR\\AlternateSoundFor", k_compound}, {k_std, "ONAM", "SNDR\\OutputModel", k_sopm},
      {k_auto, "BNAM", "SNDR\\BaseDescriptor", k_compound}, {k_marker, "SDSC", "SOUN\\SoundDescriptor", k_std}, {k_step, "DATA", "FSTP\\ImpactDataSet", k_ipds},
  };
  for (const auto& [id, tag, path, target] : cases) {
    for (const auto width : {6u, 8u}) {
      SCOPED_TRACE(std::string(path) + " " + std::to_string(width));
      auto entries = fixture();
      for (auto& entry : entries) {
        if (entry.id != id) { continue; }
        for (auto& [name, data] : entry.subs) {
          if (name == tag) { data = filled(width, 0); }
        }
      }
      auto plugin = read(build(entries));
      EXPECT_THROW(count(plugin, id, path), fo4::schema::FormLinkFieldError);
      EXPECT_TRUE(link_refused(plugin, id, path, 0, key(target)));
    }
  }
}
TEST(SoundAuthoring, UnknownRepeatWidthsRefuseWithoutChangingBytes) {
  for (const auto width : {4u, 5u, 6u, 7u, 10u, 12u}) {
    SCOPED_TRACE(width);
    auto entries = fixture();
    entries[5].subs[3].second = filled(width, 0);
    auto plugin = read(build(entries));
    const SavedEnvironment saved(plugin);
    EXPECT_THROW(fo4::env::decode_sound_marker(saved.env(), saved.record(k_marker)), fo4::env::WorldDecodeError);
    EXPECT_THROW(count(plugin, k_marker, "SOUN\\RepeatMinTime"), std::exception);
    EXPECT_TRUE(scalar_refused(plugin, k_marker, "SOUN\\RepeatMinTime", 0, "1"));
    EXPECT_TRUE(scalar_refused(plugin, k_marker, "SOUN\\RepeatMaxTime", 0, "1"));
    EXPECT_TRUE(scalar_refused(plugin, k_marker, "SOUN\\RepeatStackable", 0, "1"));
  }
}
TEST(SoundAuthoring, MalformedFootstepCountsRefuseWithoutChangingBytes) {
  for (int defect = 0; defect < 6; ++defect) {
    SCOPED_TRACE(defect);
    auto entries = fixture();
    auto& subs = entries[9].subs;
    switch (defect) {
      case 0: subs[1].second = words({1, 2, 0, 1, 2}); break;
      case 1: subs.erase(subs.begin() + 1); break;
      case 2: subs[1].second.resize(16); break;
      case 3: subs.insert(subs.begin() + 1, subs[1]); break;
      case 4: subs.insert(subs.begin() + 2, subs[2]); break;
      case 5: subs[1].second = words({0xFFFFFFFFu, 0, 0, 0, 0}); break;
    }
    auto plugin = read(build(entries));
    const SavedEnvironment saved(plugin);
    EXPECT_THROW(fo4::env::decode_footstep_set(saved.env(), saved.record(k_set)), fo4::env::WorldDecodeError);
    EXPECT_THROW(count(plugin, k_set, "FSTS\\Footsteps"), std::exception);
    EXPECT_TRUE(link_refused(plugin, k_set, "FSTS\\Footsteps", 0, key(k_step2)));
  }
}
TEST(SoundAuthoring, MarkerMusicAndFootstepFieldsWriteOnlyTheirBytes) {
  auto plugin = read(build(fixture()));
  const auto before = snapshot(plugin);
  EXPECT_EQ(scalar(plugin, k_marker, "SOUN\\RepeatMinTime", 0, "1.5"), k_updated);
  EXPECT_EQ(scalar(plugin, k_marker, "SOUN\\RepeatStackable", 0, "0"), k_updated);
  EXPECT_TRUE(scalar_refused(plugin, k_marker, "SOUN\\RepeatStackable", 0, "2"));
  EXPECT_EQ(scalar(plugin, k_marker_old, "SOUN\\RepeatStackable", 0, "1"), k_missing);
  EXPECT_EQ(scalar(plugin, k_marker_old, "SOUN\\RepeatMaxTime", 0, "9"), k_updated);
  EXPECT_EQ(link(plugin, k_marker, "SOUN\\SoundDescriptor", 0, key(k_auto)), k_link_updated);
  EXPECT_TRUE(link_refused(plugin, k_marker, "SOUN\\SoundDescriptor", 0, fo4::FormKey{}));
  EXPECT_TRUE(link_refused(plugin, k_marker, "SOUN\\SoundDescriptor", 0, key(k_must)));
  EXPECT_EQ(payloads(plugin, k_marker, "REPT").at(0), raw({0, 0, 0xC0, 0x3F, 0, 0, 0x80, 0x40, 0}));
  EXPECT_EQ(payloads(plugin, k_marker_old, "REPT").at(0), f32s({1.0f, 9.0f}));
  EXPECT_EQ(scalar(plugin, k_music, "MUSC\\Flags", 0, "4294967295"), k_updated);
  EXPECT_EQ(scalar(plugin, k_music, "MUSC\\Priority", 0, "60"), k_updated);
  EXPECT_EQ(scalar(plugin, k_music, "MUSC\\Ducking", 0, "500"), k_updated);
  EXPECT_EQ(scalar(plugin, k_music, "MUSC\\FadeDuration", 0, "0.5"), k_updated);
  EXPECT_TRUE(scalar_refused(plugin, k_music, "MUSC\\Priority", 0, "65536"));
  EXPECT_EQ(payloads(plugin, k_music, "PNAM").at(0), raw({60, 0, 0xF4, 0x01}));
  EXPECT_EQ(count(plugin, k_music, "MUSC\\Tracks"), 2u);
  EXPECT_EQ(list_link(plugin, k_music, "MUSC\\Tracks", 1, key(k_must)), k_list_updated);
  EXPECT_EQ(list_link(plugin, k_music, "MUSC\\Tracks", 0, fo4::FormKey{}), k_list_updated);
  EXPECT_EQ(list_link(plugin, k_music, "MUSC\\Tracks", 2, key(k_must)), fo4::schema::FormLinkListMutationStatus::index_out_of_range);
  EXPECT_EQ(list_link(plugin, k_music, "MUSC\\Tracks", 0, key(k_misc)), fo4::schema::FormLinkListMutationStatus::target_type_mismatch);
  EXPECT_EQ(payloads(plugin, k_music, "TNAM").at(0), words({0, k_must}));
  EXPECT_EQ(link(plugin, k_step, "FSTP\\ImpactDataSet", 0, fo4::FormKey{}), k_link_updated);
  EXPECT_TRUE(link_refused(plugin, k_step, "FSTP\\ImpactDataSet", 0, key(k_misc)));
  EXPECT_EQ(link(plugin, k_step2, "FSTP\\ImpactDataSet", 0, key(k_ipds)), k_link_updated);
  EXPECT_EQ(text(plugin, k_step, "FSTP\\Tag", 0, "FootRight"), k_updated);
  EXPECT_EQ(count(plugin, k_set, "FSTS\\Footsteps"), 5u);
  EXPECT_EQ(link(plugin, k_set, "FSTS\\Footsteps", 4, key(k_step2)), k_link_updated);
  EXPECT_EQ(link(plugin, k_set, "FSTS\\Footsteps", 5, key(k_step2)), k_link_missing);
  EXPECT_TRUE(link_refused(plugin, k_set, "FSTS\\Footsteps", 0, fo4::FormKey{}));
  EXPECT_TRUE(link_refused(plugin, k_set, "FSTS\\Footsteps", 0, key(k_ipds)));
  EXPECT_EQ(payloads(plugin, k_set, "DATA").at(0), words({k_step, k_step, k_step, k_step2, k_step2}));
  EXPECT_EQ(payloads(plugin, k_set, "XCNT").at(0), words({1, 2, 0, 1, 1}));
  const auto reloaded = reload(plugin);
  const auto after = snapshot(reloaded);
  const std::set<fo4::FormKey> touched{key(k_marker), key(k_marker_old), key(k_music), key(k_step), key(k_step2), key(k_set)};
  for (const auto& [record, bytes] : before) {
    if (touched.count(record) == 0) { EXPECT_EQ(after.at(record), bytes) << record.to_string(); }
  }
  const SavedEnvironment saved(reloaded);
  const auto marker = fo4::env::decode_sound_marker(saved.env(), saved.record(k_marker));
  EXPECT_EQ(marker.descriptor, key(k_auto));
  EXPECT_FLOAT_EQ(marker.repeat->min_time, 1.5f);
  EXPECT_EQ(marker.repeat->stackable, std::optional<std::uint8_t>{0});
  const auto music = fo4::env::decode_music_type(saved.env(), saved.record(k_music));
  EXPECT_EQ(music.flags, 0xFFFFFFFFu);
  EXPECT_EQ(music.priority, 60);
  EXPECT_EQ(music.ducking_hundredths, 500);
  ASSERT_EQ(music.tracks.size(), 2u);
  EXPECT_TRUE(music.tracks[0].owner().empty());
  EXPECT_EQ(music.tracks[1], key(k_must));
  const auto step = fo4::env::decode_footstep(saved.env(), saved.record(k_step));
  ASSERT_TRUE(step.impact_set.has_value());
  EXPECT_TRUE(step.impact_set->owner().empty());
  EXPECT_EQ(step.tag, std::optional<std::string_view>{"FootRight"});
  const auto set = fo4::env::decode_footstep_set(saved.env(), saved.record(k_set));
  EXPECT_EQ(set.categories[4].at(0), key(k_step));
  EXPECT_EQ(set.categories[0].at(0), key(k_step2));
}
TEST(SoundAuthoring, AddsAndRemovesSoundFilesAroundRateGroups) {
  auto plugin = read(build(fixture()));
  EXPECT_EQ(fo4::add_sound_descriptor_file(plugin, key(k_std), "c.wav"), fo4::SoundDescriptorMutationStatus::updated);
  EXPECT_EQ(payloads(plugin, k_std, "ANAM"), (std::vector<Bytes>{zstr("a.wav"), zstr("b.wav"), zstr("c.wav")}));
  EXPECT_EQ(order(plugin, k_std), (Order{"EDID", "CNAM", "GNAM", "SNAM", "ANAM", "ANAM", "ANAM", "ONAM", "CTDA", "LNAM", "BNAM"}));
  EXPECT_EQ(fo4::add_sound_descriptor_file(plugin, key(k_auto), "x.wav"), fo4::SoundDescriptorMutationStatus::updated);
  EXPECT_EQ(order(plugin, k_auto), (Order{"EDID", "CNAM", "ANAM", "BNAM", "ITMC", "ITMS", "INTV", "FNAM", "ITME", "ITMS", "INTV", "FNAM", "ITME"}));
  EXPECT_EQ(fo4::remove_sound_descriptor_file(plugin, key(k_std), 1), fo4::SoundDescriptorMutationStatus::updated);
  EXPECT_EQ(payloads(plugin, k_std, "ANAM"), (std::vector<Bytes>{zstr("a.wav"), zstr("c.wav")}));
  EXPECT_EQ(fo4::remove_sound_descriptor_file(plugin, key(k_std), 9), fo4::SoundDescriptorMutationStatus::index_out_of_range);
  EXPECT_EQ(fo4::remove_sound_descriptor_file(plugin, key(k_marker), 0), fo4::SoundDescriptorMutationStatus::record_mismatch);
  EXPECT_EQ(fo4::remove_sound_descriptor_file(plugin, key(k_bare), 0), fo4::SoundDescriptorMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::remove_sound_descriptor_file(plugin, key(0x8FF), 0), fo4::SoundDescriptorMutationStatus::record_missing);
  EXPECT_TRUE(refused(plugin, [&] {
    fo4::add_sound_descriptor_file(plugin, key(k_std), std::string_view{"a\0b", 3});
  }));
  const auto reloaded = reload(plugin);
  EXPECT_EQ(payloads(reloaded, k_std, "ANAM"), (std::vector<Bytes>{zstr("a.wav"), zstr("c.wav")}));
  EXPECT_EQ(payloads(reloaded, k_auto, "ANAM"), (std::vector<Bytes>{zstr("x.wav")}));
  EXPECT_EQ(order(reloaded, k_auto), (Order{"EDID", "CNAM", "ANAM", "BNAM", "ITMC", "ITMS", "INTV", "FNAM", "ITME", "ITMS", "INTV", "FNAM", "ITME"}));
}
TEST(SoundAuthoring, BaseDescriptorLinkFollowsTheAutoWeaponDiscriminator) {
  auto plugin = read(build(fixture()));
  EXPECT_EQ(fo4::remove_sound_descriptor_base(plugin, key(k_auto)), fo4::SoundDescriptorMutationStatus::updated);
  EXPECT_TRUE(payloads(plugin, k_auto, "BNAM").empty());
  EXPECT_EQ(fo4::remove_sound_descriptor_base(plugin, key(k_auto)), fo4::SoundDescriptorMutationStatus::subrecord_missing);
  EXPECT_TRUE(refused(plugin, [&] { fo4::add_sound_descriptor_base(plugin, key(k_auto), fo4::FormKey{}); }));
  EXPECT_EQ(fo4::remove_sound_descriptor_base(plugin, key(k_std)), fo4::SoundDescriptorMutationStatus::discriminator_unproven);
  EXPECT_EQ(fo4::remove_sound_descriptor_base(plugin, key(k_nokind)), fo4::SoundDescriptorMutationStatus::discriminator_unproven);
  EXPECT_EQ(fo4::remove_sound_descriptor_base(plugin, key(k_bare)), fo4::SoundDescriptorMutationStatus::discriminator_unproven);
  EXPECT_EQ(fo4::add_sound_descriptor_base(plugin, key(k_std), key(k_std)), fo4::SoundDescriptorMutationStatus::discriminator_unproven);
  EXPECT_EQ(fo4::add_sound_descriptor_base(plugin, key(k_compound), key(k_std)), fo4::SoundDescriptorMutationStatus::discriminator_unproven);
  EXPECT_EQ(fo4::add_sound_descriptor_base(plugin, key(k_nokind), key(k_std)), fo4::SoundDescriptorMutationStatus::discriminator_unproven);
  EXPECT_EQ(fo4::add_sound_descriptor_base(plugin, key(k_auto), key(k_compound)), fo4::SoundDescriptorMutationStatus::updated);
  EXPECT_EQ(payloads(plugin, k_auto, "BNAM"), (std::vector<Bytes>{words({k_compound})}));
  EXPECT_EQ(fo4::add_sound_descriptor_base(plugin, key(k_auto), key(k_std)), fo4::SoundDescriptorMutationStatus::already_present);
  EXPECT_TRUE(refused(plugin, [&] { fo4::add_sound_descriptor_base(plugin, key(k_auto), key(k_misc)); }));
  const auto reloaded = reload(plugin);
  EXPECT_EQ(payloads(reloaded, k_auto, "BNAM"), (std::vector<Bytes>{words({k_compound})}));
  EXPECT_EQ(order(reloaded, k_auto), (Order{"EDID", "CNAM", "BNAM", "ITMC", "ITMS", "INTV", "FNAM", "ITME", "ITMS", "INTV", "FNAM", "ITME"}));
}
TEST(SoundAuthoring, CreatesSoundMarkerAndFootstepSetFromProvenDefaults) {
  auto plugin = read(build(fixture()));
  const auto marker = fo4::create_record(plugin, sig("SOUN"), "NewMarker");
  ASSERT_EQ(marker.status, fo4::RecordCreateStatus::created);
  const auto marker_id = marker.key.local().value();
  EXPECT_EQ(order(plugin, marker_id), (Order{"EDID", "OBND", "SDSC"}));
  EXPECT_EQ(payloads(plugin, marker_id, "OBND"), (std::vector<Bytes>{filled(12, 0)}));
  EXPECT_EQ(payloads(plugin, marker_id, "SDSC"), (std::vector<Bytes>{words({0})}));
  EXPECT_EQ(payloads(plugin, marker_id, "EDID"), (std::vector<Bytes>{zstr("NewMarker")}));
  EXPECT_TRUE(authoring_clean(plugin, marker_id));
  const auto set = fo4::create_record(plugin, sig("FSTS"), "NewFootstepSet");
  ASSERT_EQ(set.status, fo4::RecordCreateStatus::created);
  const auto set_id = set.key.local().value();
  EXPECT_EQ(order(plugin, set_id), (Order{"EDID", "XCNT", "DATA"}));
  EXPECT_EQ(payloads(plugin, set_id, "XCNT"), (std::vector<Bytes>{filled(20, 0)}));
  EXPECT_EQ(payloads(plugin, set_id, "DATA"), (std::vector<Bytes>{Bytes{}}));
  EXPECT_TRUE(authoring_clean(plugin, set_id));
  const SavedEnvironment saved(reload(plugin));
  const auto decoded_marker = fo4::env::decode_sound_marker(saved.env(), saved.record(marker_id));
  EXPECT_FALSE(decoded_marker.repeat.has_value());
  const auto decoded_set = fo4::env::decode_footstep_set(saved.env(), saved.record(set_id));
  for (const auto& category : decoded_set.categories) EXPECT_TRUE(category.empty());
  for (const auto count : fo4::env::decode_footstep_counts(*saved.record(set_id).record)) { EXPECT_EQ(count, 0u); }
}
}  // namespace sec_test_sound_authoring
