#include "esm_test_helpers.hpp"
#include "env_node_fixture.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_authoring.h"
#include "fo4/c_api_behavior.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_sound.h"
#include "fo4/environment/placed.hpp"
#include "fo4/environment/cell_view.hpp"
#include "esm_dialogue_audio_fixture.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>

namespace sec_test_sound_writer_c_api {
namespace {
using namespace fo4::test::sound;
class SoundWriterCApi : public testing::Test {
protected:
  void SetUp() override {
    root = std::filesystem::temp_directory_path() / ("radicle_sound_capi_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root / "out");
    path = root / k_plugin;
    const auto bytes = build(fixture());
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  void TearDown() override { std::error_code error; std::filesystem::remove_all(root, error); }
  std::filesystem::path root;
  std::filesystem::path path;
};
radicle_form_key rkey(std::uint32_t id) { return radicle_form_key{k_plugin, id}; }
}
TEST_F(SoundWriterCApi, FieldLinkAuthoringAndCreateStatusesMapAndSurviveReload) {
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK);
  const radicle_form_key standard = rkey(k_std), weapon = rkey(k_auto), nokind = rkey(k_nokind), bare = rkey(k_bare);
  const radicle_form_key marker = rkey(k_marker), music = rkey(k_music), step = rkey(k_step), set = rkey(k_set);
  const radicle_form_key misc = rkey(k_misc), must = rkey(k_must), step2 = rkey(k_step2), compound = rkey(k_compound);
  const radicle_form_key unknown_master{"Other.esm", 1};
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, standard, "SNDR\\FrequencyShift", 0, "-5"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, standard, "SNDR\\FrequencyShift", 0, "200"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, weapon, "SNDR\\FrequencyShift", 0, "1"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, nokind, "SNDR\\StaticAttenuation", 0, "250"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, marker, "SNDR\\Priority", 0, "1"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, standard, "SNDR\\DescriptorType", 0, "519001098"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, rkey(0x999), "SNDR\\Priority", 0, "1"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, weapon, "SNDR\\RateOfFireRpm", 1, "1000"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, weapon, "SNDR\\RateOfFireRpm", 2, "1000"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin, weapon, "SNDR\\RateOfFireFile", 1, "sound\\b\xC3\xA4.xwm"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin, standard, "SNDR\\Sounds", 0, "sound\\\xE4"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, marker, "SOUN\\RepeatStackable", 0, "2"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, rkey(k_marker_old), "SOUN\\RepeatStackable", 0, "1"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, music, "MUSC\\Priority", 0, "75"), RADICLE_STATUS_OK);
  size_t count = 0;
  EXPECT_EQ(radicle_plugin_record_field_count(plugin, set, "FSTS\\Footsteps", &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 5u);
  EXPECT_EQ(radicle_plugin_record_field_count(plugin, music, "MUSC\\Tracks", &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 2u);
  EXPECT_EQ(radicle_plugin_record_field_count(plugin, standard, "SNDR\\Sounds", &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 2u);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, weapon, "SNDR\\BaseDescriptor", 0, &compound), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, standard, "SNDR\\BaseDescriptor", 0, &compound), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, weapon, "SNDR\\BaseDescriptor", 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, weapon, "SNDR\\BaseDescriptor", 0, &misc), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, standard, "SNDR\\Category", 0, &unknown_master), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, music, "MUSC\\Tracks", 0, nullptr), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, music, "MUSC\\Tracks", 1, &must), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, music, "MUSC\\Tracks", 2, &must), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, set, "FSTS\\Footsteps", 0, &step2), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, set, "FSTS\\Footsteps", 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, step, "FSTP\\ImpactDataSet", 0, nullptr), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, bare, "LNAM"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, bare, "LNAM"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, bare, "CNAM"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, bare, "GNAM"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, weapon, "NNAM"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_subrecord(plugin, rkey(0x999), "NNAM"), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, bare, "SNDR\\Looping", 0, "32"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_remove_subrecord(plugin, standard, "BNAM", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_remove_subrecord(plugin, set, "DATA", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_remove_subrecord(plugin, marker, "SDSC", 0), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_remove_subrecord(plugin, standard, "ANAM", 1), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_remove_subrecord(plugin, standard, "ANAM", 4), RADICLE_STATUS_NOT_FOUND);
  radicle_form_key created{}, marker_key{}, set_key{};
  ASSERT_EQ(radicle_plugin_create_record(plugin, "SOUN", "CMarker", &marker_key), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_create_record(plugin, "FSTS", "CSet", &set_key), RADICLE_STATUS_OK);
  const auto marker_id = marker_key.local_id;
  const auto set_id = set_key.local_id;
  ASSERT_EQ(radicle_plugin_create_record(plugin, "MUSC", "CMusic", &created), RADICLE_STATUS_OK);
  const auto created_id = created.local_id;
  ASSERT_EQ(radicle_plugin_add_subrecord(plugin, created, "TNAM"), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_set_record_formlink(plugin, created, "MUSC\\Tracks", 0, &must), RADICLE_STATUS_OK);
  const auto saved = (root / "out" / k_plugin).string();
  ASSERT_EQ(radicle_plugin_write_file(plugin, saved.c_str()), RADICLE_STATUS_OK);
  radicle_plugin_destroy(plugin);
  const char* paths[] = {saved.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_record* handle = nullptr;
  const radicle_sound_descriptor* descriptor = nullptr;
  ASSERT_EQ(radicle_env_winner(env, radicle_form_key{k_plugin, marker_id}, &handle), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_env_winner(env, radicle_form_key{k_plugin, set_id}, &handle), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_env_winner(env, standard, &handle), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_sound_descriptor_decode(env, handle, &descriptor), RADICLE_STATUS_OK);
  EXPECT_EQ(descriptor->has_kind, 1);
  EXPECT_EQ(descriptor->playback.frequency_shift, -5);
  ASSERT_EQ(descriptor->file_count, 1u);
  EXPECT_STREQ(descriptor->files[0].path, "a.wav");
  radicle_sound_descriptor_free(descriptor);
  ASSERT_EQ(radicle_env_winner(env, weapon, &handle), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_sound_descriptor_decode(env, handle, &descriptor), RADICLE_STATUS_OK);
  EXPECT_EQ(descriptor->base_descriptor.local_id, k_compound);
  ASSERT_EQ(descriptor->rate_file_count, 2u);
  EXPECT_EQ(descriptor->rate_files[1].rpm, 1000u);
  EXPECT_STREQ(descriptor->rate_files[1].path, "sound\\b\xC3\xA4.xwm");
  radicle_sound_descriptor_free(descriptor);
  ASSERT_EQ(radicle_env_winner(env, nokind, &handle), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_sound_descriptor_decode(env, handle, &descriptor), RADICLE_STATUS_OK);
  EXPECT_EQ(descriptor->has_kind, 0);
  EXPECT_EQ(descriptor->playback.attenuation_hundredths, 250);
  radicle_sound_descriptor_free(descriptor);
  ASSERT_EQ(radicle_env_winner(env, bare, &handle), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_sound_descriptor_decode(env, handle, &descriptor), RADICLE_STATUS_OK);
  EXPECT_EQ(descriptor->has_controls, 1);
  EXPECT_EQ(descriptor->controls[1], 32);
  radicle_sound_descriptor_free(descriptor);
  const radicle_music_type* decoded_music = nullptr;
  ASSERT_EQ(radicle_env_winner(env, music, &handle), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_music_type_decode(env, handle, &decoded_music), RADICLE_STATUS_OK);
  EXPECT_EQ(decoded_music->priority, 75);
  ASSERT_EQ(decoded_music->track_count, 2u);
  EXPECT_EQ(decoded_music->tracks[0].plugin, nullptr);
  EXPECT_EQ(decoded_music->tracks[1].local_id, k_must);
  radicle_music_type_free(decoded_music);
  ASSERT_EQ(radicle_env_winner(env, rkey(created_id), &handle), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_music_type_decode(env, handle, &decoded_music), RADICLE_STATUS_OK);
  EXPECT_EQ(decoded_music->priority, 50);
  ASSERT_EQ(decoded_music->track_count, 1u);
  EXPECT_EQ(decoded_music->tracks[0].local_id, k_must);
  radicle_music_type_free(decoded_music);
  const radicle_footstep_set* decoded_set = nullptr;
  ASSERT_EQ(radicle_env_winner(env, set, &handle), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_footstep_set_decode(env, handle, &decoded_set), RADICLE_STATUS_OK);
  ASSERT_EQ(decoded_set->step_count, 5u);
  EXPECT_EQ(decoded_set->counts[0], 1u);
  radicle_footstep_set_free(decoded_set);
  radicle_footstep_info info{};
  ASSERT_EQ(radicle_env_winner(env, step, &handle), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_footstep_get_info(env, handle, &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.impact_set.plugin, nullptr);
  radicle_env_destroy(env);
}
TEST_F(SoundWriterCApi, MalformedRateGroupsAndBaseLinksMapToInvalidArgumentAndPreserveBytes) {
  auto entries = fixture();
  entries[2].subs[2].second.resize(6);
  entries[2].subs.insert(entries[2].subs.begin() + 4, {"FNAM", zstr("stray.wav")});
  const auto bytes = build(entries);
  {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK);
  const auto weapon = rkey(k_auto), standard = rkey(k_std), compound = rkey(k_compound);
  size_t count = 0;
  EXPECT_EQ(radicle_plugin_record_field_count(plugin, weapon, "SNDR\\RateOfFireRpm", &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_record_field_count(plugin, weapon, "SNDR\\RateOfFireFile", &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_scalar_at(plugin, weapon, "SNDR\\RateOfFireRpm", 0, "1200"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_string(plugin, weapon, "SNDR\\RateOfFireFile", 0, "new.wav"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, weapon, "SNDR\\BaseDescriptor", 0, &compound), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, standard, "SNDR\\BaseDescriptor", 0, &compound), RADICLE_STATUS_NOT_FOUND);
  const auto saved = root / "out" / k_plugin;
  ASSERT_EQ(radicle_plugin_write_file(plugin, saved.string().c_str()), RADICLE_STATUS_OK);
  radicle_plugin_destroy(plugin);
  EXPECT_EQ(fo4::write_plugin(fo4::read_plugin_file(saved)), bytes);
}
}  // namespace sec_test_sound_writer_c_api

namespace sec_test_music_track_lists {
namespace {
using namespace fo4::test::sound;
using ListStatus = fo4::schema::FormLinkListMutationStatus;
using ListDescriptor = fo4::schema::FormLinkListDescriptor;
ListDescriptor track_list(const char* record, const char* path) { return *fo4::schema::formlink_list_descriptor(sig(record), path); }
}  // namespace
TEST(MusicTrackLists, TracksArePackedAppendableNullableLists) {
  const auto musc = track_list("MUSC", "MUSC\\Tracks");
  const auto must = track_list("MUST", "MUST\\Tracks");
  EXPECT_EQ(musc.subrecord, sig("TNAM"));
  EXPECT_EQ(must.subrecord, sig("SNAM"));
  for (const auto& list : {musc, must}) {
    EXPECT_EQ(list.storage, fo4::schema::FormLinkListStorage::packed_array);
    EXPECT_TRUE(list.can_insert);
    EXPECT_TRUE(list.nullable);
  }
  EXPECT_FALSE(fo4::schema::formlink_field_descriptor("MUSC\\Tracks").has_value());
  EXPECT_FALSE(fo4::schema::formlink_field_descriptor("MUST\\Tracks").has_value());
}
TEST(MusicTrackLists, InsertIntoExistingTracksAppendsAndNullsInPlace) {
  auto plugin = read(build(fixture()));
  const auto list = track_list("MUSC", "MUSC\\Tracks");
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, key(k_music), list, 2, key(k_must)), ListStatus::updated);
  EXPECT_EQ(count(plugin, k_music, "MUSC\\Tracks"), 3u);
  EXPECT_EQ(payloads(plugin, k_music, "TNAM").at(0), words({k_must, 0, k_must}));
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_null_element(plugin, key(k_music), list, 0), ListStatus::updated);
  EXPECT_EQ(payloads(plugin, k_music, "TNAM").at(0), words({0, k_must, 0, k_must}));
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, key(k_music), list, 5, key(k_must)), ListStatus::index_out_of_range);
  const auto reloaded = reload(plugin);
  EXPECT_EQ(count(reloaded, k_music, "MUSC\\Tracks"), 4u);
  EXPECT_EQ(payloads(reloaded, k_music, "TNAM").at(0), words({0, k_must, 0, k_must}));
}
TEST(MusicTrackLists, AppendWhenTracksAbsentAnchorsAfterWnam) {
  auto plugin = read(build(fixture()));
  const auto list = track_list("MUSC", "MUSC\\Tracks");
  EXPECT_EQ(fo4::remove_record_subrecord(plugin, key(k_music), sig("TNAM"), 0), fo4::SubrecordRemoveStatus::removed);
  EXPECT_EQ(count(plugin, k_music, "MUSC\\Tracks"), 0u);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, key(k_music), list, 0, key(k_must)), ListStatus::updated);
  EXPECT_EQ(order(plugin, k_music), (Order{"EDID", "FNAM", "PNAM", "WNAM", "TNAM"}));
  EXPECT_EQ(payloads(plugin, k_music, "TNAM").at(0), words({k_must}));
  const auto reloaded = reload(plugin);
  EXPECT_EQ(order(reloaded, k_music), (Order{"EDID", "FNAM", "PNAM", "WNAM", "TNAM"}));
}
TEST(MusicTrackLists, RemoveEntriesAndEmptyTracksDropsSubrecord) {
  auto plugin = read(build(fixture()));
  const auto list = track_list("MUSC", "MUSC\\Tracks");
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, key(k_music), list, 0), ListStatus::updated);
  EXPECT_EQ(count(plugin, k_music, "MUSC\\Tracks"), 1u);
  EXPECT_EQ(payloads(plugin, k_music, "TNAM").at(0), words({0}));
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, key(k_music), list, 0), ListStatus::updated);
  EXPECT_EQ(count(plugin, k_music, "MUSC\\Tracks"), 0u);
  EXPECT_TRUE(payloads(plugin, k_music, "TNAM").empty());
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, key(k_music), list, 0), ListStatus::index_out_of_range);
  const auto reloaded = reload(plugin);
  EXPECT_EQ(count(reloaded, k_music, "MUSC\\Tracks"), 0u);
}
TEST(MusicTrackLists, SetByIndexKeepsCountAndRefusesMismatch) {
  auto plugin = read(build(fixture()));
  const auto list = track_list("MUSC", "MUSC\\Tracks");
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element(plugin, key(k_music), list, 1, key(k_must)), ListStatus::updated);
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element(plugin, key(k_music), list, 1, key(k_must)), ListStatus::unchanged);
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element(plugin, key(k_music), list, 2, key(k_must)), ListStatus::index_out_of_range);
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element(plugin, key(k_music), list, 0, key(k_misc)), ListStatus::target_type_mismatch);
  EXPECT_EQ(count(plugin, k_music, "MUSC\\Tracks"), 2u);
  EXPECT_EQ(payloads(plugin, k_music, "TNAM").at(0), words({k_must, k_must}));
}
TEST(MusicTrackLists, MustTracksAppendAndRemoveOnAbsentSubrecord) {
  auto plugin = read(build(fixture()));
  const auto list = track_list("MUST", "MUST\\Tracks");
  EXPECT_EQ(count(plugin, k_must, "MUST\\Tracks"), 0u);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, key(k_must), list, 0, key(k_must)), ListStatus::updated);
  EXPECT_EQ(payloads(plugin, k_must, "SNAM").at(0), words({k_must}));
  EXPECT_EQ(order(plugin, k_must), (Order{"EDID", "SNAM"}));
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, key(k_must), list, 0), ListStatus::updated);
  EXPECT_TRUE(payloads(plugin, k_must, "SNAM").empty());
  const auto reloaded = reload(plugin);
  EXPECT_EQ(count(reloaded, k_must, "MUST\\Tracks"), 0u);
}
TEST(MusicTrackLists, FieldPathCApiCountAndSetStillResolveOnTracks) {
  TempRoot root;
  std::filesystem::create_directories(root.path);
  fo4::write_plugin_file(read(build(fixture())), root.path / k_plugin);
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file((root.path / k_plugin).string().c_str(), &plugin), RADICLE_STATUS_OK);
  const radicle_form_key music{k_plugin, k_music}, must{k_plugin, k_must}, misc{k_plugin, k_misc};
  size_t tracks = 0;
  EXPECT_EQ(radicle_plugin_record_field_count(plugin, music, "MUSC\\Tracks", &tracks), RADICLE_STATUS_OK);
  EXPECT_EQ(tracks, 2u);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, music, "MUSC\\Tracks", 1, &must), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, music, "MUSC\\Tracks", 2, &must), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, music, "MUSC\\Tracks", 0, &misc), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_record_formlink(plugin, music, "MUSC\\Tracks", 0, nullptr), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_record_field_count(plugin, music, "MUSC\\Tracks", &tracks), RADICLE_STATUS_OK);
  EXPECT_EQ(tracks, 2u);
  radicle_plugin_destroy(plugin);
}
TEST(MusicTrackLists, AppendAfterLastConditionSubrecordWhenTracksAbsent) {
  auto entries = fixture();
  for (auto& entry : entries) {
    if (entry.id == k_must) {
      entry.subs = {{"EDID", zstr("Track")}, {"CITC", words({2})}, {"CTDA", filled(32, 0)}, {"CIS2", zstr("p")}, {"CTDA", filled(32, 0)}};
    }
  }
  auto plugin = read(build(entries));
  const auto list = track_list("MUST", "MUST\\Tracks");
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, key(k_must), list, 0, key(k_must)), ListStatus::updated);
  EXPECT_EQ(order(plugin, k_must), (Order{"EDID", "CITC", "CTDA", "CIS2", "CTDA", "SNAM"}));
}
TEST(MusicTrackLists, CuePointRowsDecodeAndWriteOneArrayElement) {
  // Regression: cue-point rows require a four-byte stride, so a wrong stride writes the value into the neighbouring cue point.
  auto entries = fixture();
  for (auto& entry : entries) {
    if (entry.id == k_must) { entry.subs.push_back({"FNAM", f32s({0.5f, 1.25f, -2.0f})}); }
  }
  auto plugin = read(build(entries));
  const auto cue = fo4::schema::scalar_field_descriptor("MUST\\CuePoint");
  ASSERT_TRUE(cue.has_value());
  EXPECT_EQ(fo4::record_field_count(plugin, key(k_must), *cue).value_or(0), 3u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(k_must), *cue, 1, "2.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(k_must), *cue, 3, "4.5"), fo4::ScalarMutationStatus::subrecord_missing);
  const auto reloaded = reload(plugin);
  EXPECT_EQ(payloads(reloaded, k_must, "FNAM"), (std::vector<Bytes>{f32s({0.5f, 2.5f, -2.0f})}));
}
TEST(MusicTrackLists, TruncatedCuePointPayloadRefusesElementWrites) {
  // Regression: a cue-point payload that is not a whole number of elements must not have its trailing bytes overwritten.
  auto entries = fixture();
  for (auto& entry : entries) {
    if (entry.id == k_must) { entry.subs.push_back({"FNAM", raw({0, 0, 0x80, 0x3F, 0x11})}); }
  }
  auto plugin = read(build(entries));
  const auto cue = fo4::schema::scalar_field_descriptor("MUST\\CuePoint");
  ASSERT_TRUE(cue.has_value());
  EXPECT_EQ(fo4::record_field_count(plugin, key(k_must), *cue).value_or(99), 0u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(k_must), *cue, 0, "2.5"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_EQ(payloads(plugin, k_must, "FNAM"), (std::vector<Bytes>{raw({0, 0, 0x80, 0x3F, 0x11})}));
}
TEST(MusicTrackLists, CApiNullInsertWritesZeroIntoPackedTracks) {
  TempRoot root;
  std::filesystem::create_directories(root.path / "out");
  fo4::write_plugin_file(read(build(fixture())), root.path / k_plugin);
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file((root.path / k_plugin).string().c_str(), &plugin), RADICLE_STATUS_OK);
  const radicle_form_key music{k_plugin, k_music}, must{k_plugin, k_must};
  EXPECT_EQ(radicle_plugin_formlink_list_insert(plugin, music, "MUSC\\Tracks", 0, &must), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_formlink_list_insert(plugin, music, "MUSC\\Tracks", 1, nullptr), RADICLE_STATUS_OK);
  size_t tracks = 0;
  EXPECT_EQ(radicle_plugin_formlink_list_size(plugin, music, "MUSC\\Tracks", &tracks), RADICLE_STATUS_OK);
  EXPECT_EQ(tracks, 4u);
  const auto saved = root.path / "out" / k_plugin;
  ASSERT_EQ(radicle_plugin_write_file(plugin, saved.string().c_str()), RADICLE_STATUS_OK);
  radicle_plugin_destroy(plugin);
  const auto reread = fo4::read_plugin_file(saved);
  EXPECT_EQ(payloads(reread, k_music, "TNAM"), (std::vector<Bytes>{words({k_must, 0, k_must, 0})}));
}
}  // namespace sec_test_music_track_lists

namespace sec_test_idle_paired {
using fo4::test::esm::words;
namespace {
using Sub = std::pair<std::string, std::vector<std::byte>>;
struct Rec {
  std::string signature;
  std::uint32_t id;
  std::vector<Sub> subs;
};
std::vector<std::byte> text(const char* value) {
  fo4::test::ByteWriter b;
  b.raw(value);
  b.u8(0);
  return b.bytes;
}
std::vector<std::byte> condition(std::uint16_t function, std::uint32_t run_on) {
  fo4::CtdaCondition c;
  c.function = function;
  c.flags_byte = 0xE1;
  c.run_on = run_on;
  return fo4::serialize_ctda_condition(c);
}
class IdlePairedTest : public testing::Test {
 protected:
  void SetUp() override {
    root = std::filesystem::temp_directory_path() / ("radicle_idle_paired_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    path = root / "IdlePaired.esm";
  }
  void TearDown() override {
    std::error_code error;
    std::filesystem::remove_all(root, error);
  }
  void write(const std::vector<Rec>& records) {
    fo4::test::ByteWriter out;
    const auto h = fo4::test::begin_record(out, "TES4", 1, 0);
    fo4::test::ByteWriter hedr;
    hedr.f32(1);
    hedr.u32(static_cast<std::uint32_t>(records.size()));
    hedr.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
    fo4::test::end_record(out, h);
    for (const auto& rec : records) {
      const auto group = fo4::test::begin_group(out, rec.signature, 0);
      const auto at = fo4::test::begin_record(out, rec.signature, 0, rec.id, 131);
      for (const auto& [tag, bytes] : rec.subs) fo4::test::write_subrecord(out, tag, bytes);
      fo4::test::end_record(out, at);
      fo4::test::end_group(out, group);
    }
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  }
  fo4::env::Environment load() {
    const std::filesystem::path paths[] = {path};
    return fo4::env::Environment::load(paths);
  }
  const fo4::env::RecordRef& record(const fo4::env::Environment& env, std::uint32_t id) {
    return *env.winner(fo4::FormKey{fo4::PluginKey::from_filename("IdlePaired.esm"), fo4::LocalFormId{id}});
  }
  std::filesystem::path root;
  std::filesystem::path path;
};
}  // namespace
TEST_F(IdlePairedTest, ClassifiesKillmoveSingleActorAndContainerIdles) {
  write({
      {"IDLE", 0x800, {{"ANAM", words({0x810, 0x811})}, {"DATA", {std::byte{1}, std::byte{2}, std::byte{0x0C}, std::byte{3}, std::byte{0x10}, std::byte{0x00}}},
        {"DNAM", text("Actors\\Character\\Behaviors\\0_Master.hkx")}, {"ENAM", text("pa_KillMove1HMDecap")},
        {"GNAM", text("Actors\\Character\\Animations\\Paired\\KillMove_1HM.hkx")}, {"CTDA", condition(14, 3)}}}, {"IDLE", 0x801, {{"ANAM", words({0x810, 0})},
        {"DATA", {std::byte{0}, std::byte{0}, std::byte{0x00}, std::byte{1}, std::byte{0}, std::byte{0}}},
        {"DNAM", text("Actors\\Character\\Behaviors\\0_Master.hkx")}, {"ENAM", text("IdleSalute")}, {"CTDA", condition(14, 0)}}}, {"IDLE", 0x802,
       {{"ANAM", words({0, 0})}, {"DATA", {std::byte{0}, std::byte{0}, std::byte{0x03}, std::byte{0}, std::byte{0}, std::byte{0}}}}}, });
  const auto env = load();
  const auto killmove = fo4::env::decode_idle_paired(env, record(env, 0x800));
  EXPECT_TRUE(killmove.is_paired);
  EXPECT_TRUE(killmove.is_killmove);
  EXPECT_TRUE(killmove.has_target_condition);
  EXPECT_TRUE(killmove.no_attacking);
  EXPECT_TRUE(killmove.is_blocking);
  EXPECT_FALSE(killmove.is_parent);
  EXPECT_EQ(killmove.actor_count, 2u);
  EXPECT_EQ(killmove.actor_slot_mask, fo4::env::k_idle_actor_slot_subject | fo4::env::k_idle_actor_slot_target);
  ASSERT_TRUE(killmove.idle.parent);
  EXPECT_EQ(killmove.idle.parent->local().value(), 0x810u);
  ASSERT_TRUE(killmove.idle.previous);
  EXPECT_EQ(killmove.idle.previous->local().value(), 0x811u);
  EXPECT_EQ(killmove.idle.animation_file, "Actors\\Character\\Animations\\Paired\\KillMove_1HM.hkx");
  const auto single = fo4::env::decode_idle_paired(env, record(env, 0x801));
  EXPECT_FALSE(single.is_paired);
  EXPECT_FALSE(single.is_killmove);
  EXPECT_FALSE(single.has_target_condition);
  EXPECT_EQ(single.actor_count, 1u);
  EXPECT_EQ(single.actor_slot_mask, fo4::env::k_idle_actor_slot_subject);
  const auto container = fo4::env::decode_idle_paired(env, record(env, 0x802));
  EXPECT_TRUE(container.is_parent);
  EXPECT_TRUE(container.is_sequence);
  EXPECT_FALSE(container.is_paired);
  EXPECT_EQ(container.actor_count, 0u);
  EXPECT_EQ(container.actor_slot_mask, 0u);
}
TEST_F(IdlePairedTest, ExposesPairedMetadataThroughCAbi) {
  write({{"IDLE", 0x800, {{"ANAM", words({0x820, 0x821})},
           {"DATA", {std::byte{1}, std::byte{1}, std::byte{0x04}, std::byte{2}, std::byte{0x20}, std::byte{0x00}}},
           {"DNAM", text("Actors\\Character\\Behaviors\\0_Master.hkx")}, {"ENAM", text("pa_PairedHug")},
           {"GNAM", text("Actors\\Character\\Animations\\Paired\\PairedHug.hkx")}, {"CTDA", condition(14, 1)}}}});
  const std::string path_str = path.string();
  const char* paths[] = {path_str.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);
  ASSERT_NE(env, nullptr);
  const radicle_form_key key{"IdlePaired.esm", 0x800u};
  const radicle_record* rec = nullptr;
  ASSERT_EQ(radicle_env_winner(env, key, &rec), RADICLE_STATUS_OK);
  ASSERT_NE(rec, nullptr);
  const radicle_idle_paired_info* info = nullptr;
  ASSERT_EQ(radicle_idle_decode_paired(env, rec, &info), RADICLE_STATUS_OK);
  ASSERT_NE(info, nullptr);
  EXPECT_EQ(info->has_data, 1);
  EXPECT_EQ(info->no_attacking, 1);
  EXPECT_EQ(info->is_paired, 1);
  EXPECT_EQ(info->is_killmove, 0);
  EXPECT_EQ(info->has_target_condition, 1);
  EXPECT_EQ(info->actor_count, 2u);
  EXPECT_EQ(info->actor_slot_mask, 3u);
  EXPECT_EQ(info->parent.local_id, 0x820u);
  EXPECT_EQ(info->previous.local_id, 0x821u);
  EXPECT_STREQ(info->animation_event, "pa_PairedHug");
  EXPECT_STREQ(info->paired_clip_path, "Actors\\Character\\Animations\\Paired\\PairedHug.hkx");
  EXPECT_EQ(info->condition_count, 1u);
  radicle_idle_paired_free(info);
  EXPECT_EQ(radicle_idle_decode_paired(nullptr, rec, &info), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(env);
}
}  // namespace sec_test_idle_paired

namespace sec_test_sound_structure_c_api {
using fo4::test::esm::Bytes; using fo4::test::esm::zstr;
namespace {
constexpr std::uint32_t k_auto_weapon = 0xED157AE3u;
constexpr std::uint32_t k_standard = 0x1EEF540Au;
Bytes dword(std::uint32_t value) {
  Bytes out(4, std::byte{0});
  std::memcpy(out.data(), &value, 4);
  return out;
}
std::vector<std::byte> plugin_bytes() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x900, 1.0f, 0);
  const auto sndr = fo4::test::begin_group(out, "SNDR", 0);
  const auto auto_record = fo4::test::begin_record(out, "SNDR", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", zstr("Auto"));
  fo4::test::write_subrecord(out, "CNAM", dword(k_auto_weapon));
  fo4::test::write_subrecord(out, "ANAM", zstr("a.wav"));
  fo4::test::end_record(out, auto_record);
  const auto standard_record = fo4::test::begin_record(out, "SNDR", 0, 0x801);
  fo4::test::write_subrecord(out, "EDID", zstr("Standard"));
  fo4::test::write_subrecord(out, "CNAM", dword(k_standard));
  fo4::test::write_subrecord(out, "ANAM", zstr("b.wav"));
  fo4::test::end_record(out, standard_record);
  fo4::test::end_group(out, sndr);
  const auto misc = fo4::test::begin_group(out, "MISC", 0);
  const auto misc_record = fo4::test::begin_record(out, "MISC", 0, 0x802);
  fo4::test::write_subrecord(out, "EDID", zstr("Other"));
  fo4::test::end_record(out, misc_record);
  fo4::test::end_group(out, misc);
  return out.bytes;
}
struct SoundFile {
  std::filesystem::path root;
  std::filesystem::path path;
  radicle_plugin* plugin{nullptr};
  SoundFile() {
    root = std::filesystem::temp_directory_path() / ("radicle_sound_structure_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root);
    path = root / "Snd.esp";
    const auto bytes = plugin_bytes();
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
  }
  ~SoundFile() {
    radicle_plugin_destroy(plugin);
    std::error_code error;
    std::filesystem::remove_all(root, error);
  }
  bool open() { return radicle_plugin_read_file(path.string().c_str(), &plugin) == RADICLE_STATUS_OK; }
  std::filesystem::path out(const char* name) const { return root / name; }
};
std::vector<std::pair<std::string, Bytes>> subs_of(const fo4::Plugin& plugin, std::uint32_t local) {
  std::vector<std::pair<std::string, Bytes>> out;
  const auto* record = fo4::find_record(plugin, fo4::FormKey{plugin.key, fo4::LocalFormId{local}});
  if (record == nullptr) return out;
  for (const auto& sub : record->subrecords) out.emplace_back(sub.signature.to_string(), sub.data);
  return out;
}
}  // namespace
TEST(CApiSoundStructure, AddsRemovesAndSetsSoundFilesAndBaseLinks) {
  SoundFile file;
  ASSERT_TRUE(file.open());
  const radicle_form_key key{"Snd.esp", 0x800};
  auto* plugin = file.plugin;
  size_t index = 99;
  EXPECT_EQ(radicle_plugin_add_sound_file(plugin, key, "c.wav", &index), RADICLE_STATUS_OK);
  EXPECT_EQ(index, 1u);
  index = 99;
  EXPECT_EQ(radicle_plugin_add_sound_file(plugin, key, nullptr, &index), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(index, 0u);
  EXPECT_EQ(radicle_plugin_remove_sound_file(plugin, key, 5), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_sound_file(plugin, key, 0, "d.wav"), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_set_sound_file(plugin, key, 9, "e.wav"), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_sound_file(plugin, key, 1, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_sound_base_link(plugin, key, radicle_form_key{"Snd.esp", 0x801}), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_add_sound_base_link(plugin, key, radicle_form_key{"Snd.esp", 0x801}), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_sound_base_link(plugin, key, radicle_form_key{nullptr, 0}), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_remove_sound_base_link(plugin, key), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_plugin_remove_sound_base_link(plugin, key), RADICLE_STATUS_INVALID_ARGUMENT);
  const radicle_form_key standard{"Snd.esp", 0x801};
  EXPECT_EQ(radicle_plugin_add_sound_base_link(plugin, standard, radicle_form_key{"Snd.esp", 0x800}), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_remove_sound_base_link(plugin, standard), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_add_sound_file(plugin, radicle_form_key{"Snd.esp", 0x802}, "x.wav", &index), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_write_file(plugin, file.out("Saved.esp").string().c_str()), RADICLE_STATUS_OK);
  const auto saved = fo4::read_plugin_file(file.out("Saved.esp"));
  const auto auto_subs = subs_of(saved, 0x800);
  ASSERT_EQ(auto_subs.size(), 4u);
  EXPECT_EQ(auto_subs[0].first, "EDID");
  EXPECT_EQ(auto_subs[1].first, "CNAM");
  EXPECT_EQ(auto_subs[2].first, "ANAM");
  EXPECT_EQ(auto_subs[2].second, zstr("d.wav"));
  EXPECT_EQ(auto_subs[3].first, "ANAM");
  EXPECT_EQ(auto_subs[3].second, zstr("c.wav"));
}
TEST(CApiSoundStructure, CreatesSoundMarkersAndFootstepSetsFromProvenDefaults) {
  SoundFile file;
  ASSERT_TRUE(file.open());
  auto* plugin = file.plugin;
  radicle_form_key marker{nullptr, 0};
  EXPECT_EQ(radicle_plugin_create_sound_record(plugin, "SOUN", "NewMarker", &marker), RADICLE_STATUS_OK);
  EXPECT_NE(marker.plugin, nullptr);
  EXPECT_NE(marker.local_id, 0u);
  const auto marker_id = marker.local_id;
  radicle_form_key set{nullptr, 0};
  EXPECT_EQ(radicle_plugin_create_sound_record(plugin, "FSTS", "NewFootstepSet", &set), RADICLE_STATUS_OK);
  EXPECT_NE(set.plugin, nullptr);
  const auto set_id = set.local_id;
  marker = {nullptr, 0};
  EXPECT_EQ(radicle_plugin_create_sound_record(plugin, "MISC", "Nope", &marker), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(marker.plugin, nullptr);
  EXPECT_EQ(radicle_plugin_create_sound_record(plugin, "SOUN", "", &marker), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_create_sound_record(nullptr, "SOUN", "X", &marker), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_write_file(plugin, file.out("Created.esp").string().c_str()), RADICLE_STATUS_OK);
  const auto saved = fo4::read_plugin_file(file.out("Created.esp"));
  ASSERT_NE(fo4::find_record(saved, fo4::FormKey{fo4::PluginKey::from_filename("Created.esp"), fo4::LocalFormId{marker_id}}), nullptr);
  const auto* marker_record = fo4::find_record(saved, fo4::FormKey{fo4::PluginKey::from_filename("Created.esp"), fo4::LocalFormId{set_id}});
  ASSERT_NE(marker_record, nullptr);
  bool has_xcnt = false;
  bool has_data = false;
  for (const auto& sub : marker_record->subrecords) {
    if (sub.signature.to_string() == "XCNT") has_xcnt = sub.data.size() == 20;
    if (sub.signature.to_string() == "DATA") has_data = true;
  }
  EXPECT_TRUE(has_xcnt);
  EXPECT_TRUE(has_data);
}
}  // namespace sec_test_sound_structure_c_api

namespace sec_test_idle_tree {
namespace {
using fo4::test::envnode::bytes_of;
using fo4::test::envnode::make_plugin;
using fo4::test::envnode::rec;
using fo4::test::envnode::Sub;
using fo4::test::envnode::top;
using fo4::test::envnode::zstring;
std::vector<std::byte> idle_data(std::uint8_t loop_min, std::uint8_t loop_max, std::uint8_t flags, std::uint16_t delay) {
  return {std::byte{loop_min}, std::byte{loop_max}, std::byte{flags}, std::byte{0},
          std::byte{static_cast<std::uint8_t>(delay & 0xFF)}, std::byte{static_cast<std::uint8_t>(delay >> 8)}};
}
fo4::test::envnode::Node idle(std::uint32_t id, std::string editor_id, std::uint32_t parent, std::uint32_t previous, std::vector<Sub> extra = {}) {
  std::vector<Sub> subs{{"EDID", zstring(editor_id)}};
  for (auto& sub : extra) subs.push_back(std::move(sub));
  subs.push_back({"ANAM", bytes_of({parent, previous})});
  subs.push_back({"DATA", idle_data(1, 2, 0, 0)});
  return rec("IDLE", id, std::move(subs));
}
fo4::env::Environment environment(std::vector<fo4::test::envnode::Node> idles) {
  const auto bytes = make_plugin({}, {top("AACT", {rec("AACT", 0x800, {{"EDID", zstring("ActionIdle")}})}), top("IDLE", std::move(idles))});
  std::vector<fo4::Plugin> plugins;
  plugins.push_back(fo4::read_plugin(bytes, "Test.esm"));
  return fo4::env::Environment::from_plugins(std::move(plugins));
}
std::vector<fo4::test::envnode::Node> tree() {
  return {idle(0x803, "IdleC", 0x800, 0x802), idle(0x801, "IdleA", 0x800, 0, {{"CTDA", std::vector<std::byte>(32)},
                {"DNAM", zstring("Actors\\Character\\Behaviors\\RaiderRootBehavior.hkx")}, {"ENAM", zstring("idleChairSitting")},
                {"GNAM", zstring("Anim\\Sit.hkx")}}), idle(0x802, "IdleB", 0x800, 0x801), idle(0x804, "IdleD", 0x803, 0)};
}
fo4::FormKey key(std::uint32_t id) {
  static const char* hex = "0123456789ABCDEF";
  std::string text;
  for (int shift = 20; shift >= 0; shift -= 4) text.push_back(hex[(id >> shift) & 0xF]);
  return fo4::FormKey::parse(text + ":Test.esm");
}
std::vector<std::string> names(const std::vector<fo4::env::IdleNode>& nodes, const std::vector<std::size_t>& order) {
  std::vector<std::string> out;
  for (const auto index : order) out.push_back(nodes[index].editor_id);
  return out;
}
const fo4::env::IdleNode& by_name(const std::vector<fo4::env::IdleNode>& nodes, const std::string& name) {
  for (const auto& node : nodes) { if (node.editor_id == name) return node; }
  throw std::runtime_error("no node " + name);
}
std::vector<std::string> change_names(const std::vector<fo4::env::IdleNode>& nodes, const fo4::env::IdleMovePlan& plan) {
  std::vector<std::string> out;
  for (const auto& change : plan.changes) {
    for (const auto& node : nodes) { if (node.form_key == change.idle) out.push_back(node.editor_id); }
  }
  return out;
}
}  // namespace
TEST(IdleTree, DecodesIdlesAndOrdersSiblingsByPreviousLinks) {
  // Detects: the tree listing idles in file order instead of the CK's Previous-sibling order, or losing the IDLE fields.
  const auto env = environment(tree());
  const auto nodes = fo4::env::idle_nodes(env);
  ASSERT_EQ(nodes.size(), 5u);
  const auto a = by_name(nodes, "IdleA");
  EXPECT_EQ(a.behavior_graph, "Actors\\Character\\Behaviors\\RaiderRootBehavior.hkx");
  EXPECT_EQ(a.animation_event, "idleChairSitting");
  EXPECT_EQ(a.animation_file, "Anim\\Sit.hkx");
  EXPECT_EQ(a.conditions, 1u);
  EXPECT_EQ(a.loop_min, 1);
  EXPECT_EQ(a.loop_max, 2);
  EXPECT_EQ(a.parent, key(0x800));
  EXPECT_FALSE(a.malformed);
  EXPECT_EQ(nodes.back().editor_id, "ActionIdle");
  EXPECT_EQ(nodes.back().signature, fo4::Signature::from_string("AACT"));
  EXPECT_EQ(names(nodes, fo4::env::idle_children(nodes, key(0x800))), (std::vector<std::string>{"IdleA", "IdleB", "IdleC"}));
  EXPECT_EQ(names(nodes, fo4::env::idle_children(nodes, key(0x803))), (std::vector<std::string>{"IdleD"}));
  EXPECT_TRUE(fo4::env::idle_children(nodes, fo4::FormKey{}).empty());
}
TEST(IdleTree, KeepsCycledSiblingsAndMarksMalformedIdles) {
  // Detects: a Previous cycle dropping idles from the tree, or a short ANAM being read past its end.
  auto idles = std::vector<fo4::test::envnode::Node>{idle(0x801, "IdleA", 0x800, 0x802), idle(0x802, "IdleB", 0x800, 0x801),
                                                     rec("IDLE", 0x805, {{"EDID", zstring("Broken")}, {"ANAM", bytes_of({0x800})}})};
  const auto env = environment(std::move(idles));
  const auto nodes = fo4::env::idle_nodes(env);
  EXPECT_EQ(names(nodes, fo4::env::idle_children(nodes, key(0x800))), (std::vector<std::string>{"IdleA", "IdleB"}));
  EXPECT_TRUE(by_name(nodes, "Broken").malformed);
  EXPECT_TRUE(by_name(nodes, "Broken").parent == fo4::FormKey{});
}
TEST(IdleTree, PlansMovesThatRelinkOnlyTheNeighbours) {
  // Detects: a move that leaves the old or new next sibling pointing at the wrong idle, which reorders the CK tree.
  const auto env = environment(tree());
  const auto nodes = fo4::env::idle_nodes(env);
  const auto first = fo4::env::plan_idle_move(nodes, key(0x803), key(0x800), fo4::FormKey{});
  ASSERT_EQ(first.status, fo4::env::IdleMoveStatus::planned);
  EXPECT_EQ(change_names(nodes, first), (std::vector<std::string>{"IdleC", "IdleA"}));
  EXPECT_TRUE(first.changes[0].previous == fo4::FormKey{});
  EXPECT_EQ(first.changes[1].previous, key(0x803));
  const auto under = fo4::env::plan_idle_move(nodes, key(0x801), key(0x803), key(0x804));
  ASSERT_EQ(under.status, fo4::env::IdleMoveStatus::planned);
  EXPECT_EQ(change_names(nodes, under), (std::vector<std::string>{"IdleA", "IdleB"}));
  EXPECT_EQ(under.changes[0].parent, key(0x803));
  EXPECT_EQ(under.changes[0].previous, key(0x804));
  EXPECT_TRUE(under.changes[1].previous == fo4::FormKey{});
  EXPECT_EQ(under.changes[1].parent, key(0x800));
  const auto down = fo4::env::plan_idle_move(nodes, key(0x801), key(0x800), key(0x802));
  ASSERT_EQ(down.status, fo4::env::IdleMoveStatus::planned);
  EXPECT_EQ(change_names(nodes, down), (std::vector<std::string>{"IdleA", "IdleB", "IdleC"}));
  EXPECT_EQ(down.changes[0].previous, key(0x802));
  EXPECT_EQ(fo4::env::plan_idle_move(nodes, key(0x802), key(0x800), key(0x801)).status, fo4::env::IdleMoveStatus::unchanged);
  EXPECT_EQ(fo4::env::plan_idle_move(nodes, key(0x803), key(0x804), fo4::FormKey{}).status, fo4::env::IdleMoveStatus::would_cycle);
  EXPECT_EQ(fo4::env::plan_idle_move(nodes, key(0x801), key(0x800), key(0x804)).status, fo4::env::IdleMoveStatus::previous_not_sibling);
  EXPECT_EQ(fo4::env::plan_idle_move(nodes, key(0x801), key(0x800), key(0x801)).status, fo4::env::IdleMoveStatus::previous_not_sibling);
  EXPECT_EQ(fo4::env::plan_idle_move(nodes, key(0x801), key(0x899), fo4::FormKey{}).status, fo4::env::IdleMoveStatus::parent_missing);
  EXPECT_EQ(fo4::env::plan_idle_move(nodes, key(0x800), fo4::FormKey{}, fo4::FormKey{}).status, fo4::env::IdleMoveStatus::idle_missing);
}
}  // namespace sec_test_idle_tree
