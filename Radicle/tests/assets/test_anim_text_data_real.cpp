#include "fo4/anim/anim_text_data.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/archive/ba2.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include "fo4/core/error.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/forms/npc_visual.hpp"
#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/character_workspace.hpp"
#include "fo4/hkx/behavior_graph.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/hkx/skeleton.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <iterator>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace test_anim_text_data_real_suite {

namespace {

constexpr std::string_view k_root = "meshes\\animtextdata\\";

std::string lowered(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(), [](char value) {
    return static_cast<char>(std::tolower(static_cast<unsigned char>(value)));
  });
  return out;
}

std::string to_text(const std::vector<std::byte>& bytes) {
  return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

struct Counts {
  std::size_t file_lists{0};
  std::size_t file_index{0};
  std::size_t idle{0};
  std::size_t events{0};
  std::size_t name_indexes{0};
  std::size_t other_directories{0};
  std::size_t mismatches{0};
  std::size_t failures{0};
};

void check_entry(const fo4::archive::Ba2GeneralEntry& entry, Counts& counts) {
  const std::string path = lowered(entry.path);
  if (path.size() <= k_root.size() || path.compare(0, k_root.size(), k_root) != 0) {
    return;
  }
  const std::string_view rest(path.data() + k_root.size(), path.size() - k_root.size());
  const std::size_t slash = rest.find('\\');
  const std::string dir(rest.substr(0, slash));
  if (dir != "animationfiledata" && dir != "dynamicidledata" && dir != "animeventinfo") {
    ++counts.other_directories;
    return;
  }
  const std::vector<std::byte> bytes = fo4::archive::extract_ba2_general_entry(entry);
  const std::string text = to_text(bytes);
  std::string rebuilt;
  try {
    if (dir == "animationfiledata") {
      if (text.rfind("3\n", 0) == 0 || text.rfind("3\r\n", 0) == 0) {
        rebuilt = fo4::anim::write_anim_file_list(fo4::anim::parse_anim_file_list(text));
        ++counts.file_lists;
      } else {
        rebuilt = fo4::anim::write_anim_file_dirlist(fo4::anim::parse_anim_file_dirlist(text));
        ++counts.file_index;
      }
    } else if (text.rfind("Version 1", 0) == 0) {
      rebuilt = fo4::anim::write_anim_idle_data(fo4::anim::parse_anim_idle_data(text));
      ++counts.idle;
    } else if (text.rfind("V2", 0) == 0) {
      rebuilt = fo4::anim::write_anim_event_info(fo4::anim::parse_anim_event_info(text));
      ++counts.events;
    } else {
      rebuilt = fo4::anim::write_anim_file_dirlist(fo4::anim::parse_anim_file_dirlist(text));
      ++counts.name_indexes;
    }
  } catch (const std::exception& error) {
    ++counts.failures;
    ADD_FAILURE() << entry.path << ": " << error.what();
    return;
  }
  if (rebuilt != text) {
    ++counts.mismatches;
    ADD_FAILURE() << entry.path << ": rebuilt " << rebuilt.size() << " of " << text.size()
                  << " bytes";
  }
}

}  // namespace

TEST(AnimTextDataRealData, ShippedNamedListWithBlankEntryRoundTrips) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const auto path = std::filesystem::path(dir) / "DLCCoast - Main.ba2";
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "DLCCoast - Main.ba2 is not installed";
  const auto archive = fo4::archive::Ba2Reader::open(path);
  const auto index = archive.find("Meshes\\AnimTextData\\AnimationFileData\\ThrowingBottle01.txt");
  ASSERT_TRUE(index.has_value());
  const auto text = to_text(archive.extract(*index));
  ASSERT_NE(text.find("\r\n\r\n"), std::string::npos);
  EXPECT_EQ(fo4::anim::write_anim_file_list(fo4::anim::parse_anim_file_list(text)), text);
}

// Detects: a reader or writer that must reproduce every shipped animation text table byte for byte but drops a line, a count, a header variant or a line ending, which no unit fixture covers for the 4,000-plus real files.
TEST(AnimTextDataRealData, EveryShippedTextTableRebuildsByteForByte) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  const std::filesystem::path data_dir(dir);
  if (!std::filesystem::exists(data_dir)) {
    GTEST_SKIP() << "FO4_DATA_DIR does not exist";
  }
  Counts counts;
  std::size_t archives = 0;
  for (const auto& item : std::filesystem::directory_iterator(data_dir)) {
    if (!item.is_regular_file()) {
      continue;
    }
    const std::string name = lowered(item.path().filename().string());
    if (name.size() < 4 || name.compare(name.size() - 4, 4, ".ba2") != 0) {
      continue;
    }
    fo4::archive::Ba2GeneralArchive archive;
    try {
      archive = fo4::archive::read_ba2_general_file(item.path());
    } catch (const fo4::archive::Ba2Error&) {
      continue;
    }
    ++archives;
    for (const fo4::archive::Ba2GeneralEntry& entry : archive.entries) {
      check_entry(entry, counts);
    }
  }
  RecordProperty("archives", std::to_string(archives));
  RecordProperty("file_lists", std::to_string(counts.file_lists));
  RecordProperty("file_index", std::to_string(counts.file_index));
  RecordProperty("idle_lists", std::to_string(counts.idle));
  RecordProperty("event_infos", std::to_string(counts.events));
  RecordProperty("name_indexes", std::to_string(counts.name_indexes));
  RecordProperty("other_directories", std::to_string(counts.other_directories));
  EXPECT_EQ(counts.failures, 0U);
  EXPECT_EQ(counts.mismatches, 0U);
  EXPECT_GE(counts.file_lists, 3000U);
  EXPECT_GE(counts.idle, 2000U);
  EXPECT_GE(counts.events, 100U);
  EXPECT_GE(counts.name_indexes, 1U);
}

}  // namespace test_anim_text_data_real_suite

namespace test_race_subgraph_real_suite {

TEST(RaceSubgraphRealData, EveryOfficialRaceAndFurnitureDecodesAndAChairKeywordNamesAChairDirectory) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (!dir) GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data";
  record_game_build(detect_game_build(dir));
  const auto path = std::filesystem::path{dir} / "Fallout4.esm";
  if (!std::filesystem::exists(path)) GTEST_SKIP() << "missing official master: " << path;
  const std::filesystem::path paths[] = {path};
  const auto env = fo4::env::Environment::load(paths);
  std::size_t furniture_rows = 0, chair_rows = 0, furniture_with_chair_keyword = 0, races_with_both_graphs = 0, races_with_distinct_graphs = 0;
  std::vector<fo4::FormKey> chair_targets;
  for (const auto* ref : env.plugin_records(0)) {
    const auto type = ref->record->header.signature.view();
    if (type == "RACE") {
      // Regression: the NAM3 section layout differs from the fixture and official races lose or swap root graphs.
      fo4::env::RaceBehaviorGraphs graphs;
      ASSERT_NO_THROW(graphs = fo4::env::decode_race_behavior_graphs(env, *ref)) << ref->record->form_key.to_string();
      for (const auto& graph : {graphs.male, graphs.female}) {
        if (graph) {
          EXPECT_TRUE(graph->ends_with(".hkx") || graph->ends_with(".HKX")) << *graph;
        }
      }
      if (graphs.male && graphs.female) ++races_with_both_graphs;
      if (graphs.male && graphs.female && *graphs.male != *graphs.female) ++races_with_distinct_graphs;
      // Regression: the two sexes' root graphs come back exchanged while both still look like graph paths.
      const auto marked_graph = [&](std::string_view marker) -> std::optional<std::string_view> {
        const auto& subs = ref->record->subrecords;
        auto it = std::find_if(subs.begin(), subs.end(), [](const auto& sub) { return sub.signature.view() == "NAM3"; });
        for (; it != subs.end() && std::next(it) != subs.end(); ++it) {
          const auto next = std::next(it);
          if (it->signature.view() != marker || next->signature.view() != "MODL") continue;
          const std::string_view text{reinterpret_cast<const char*>(next->data.data()), next->data.size()};
          return text.substr(0, text.find('\0'));
        }
        return std::nullopt;
      };
      EXPECT_EQ(graphs.male, marked_graph("MNAM")) << ref->record->form_key.to_string();
      EXPECT_EQ(graphs.female, marked_graph("FNAM")) << ref->record->form_key.to_string();
      // Regression: an official tint condition run fails the strict condition read and hides a race's tints.
      for (const bool female : {false, true}) {
        ASSERT_NO_THROW(static_cast<void>(fo4::forms::decode_race_tint_conditions(env, *ref, female)))
            << ref->record->form_key.to_string();
      }
      std::vector<fo4::env::RaceSubgraphRow> rows;
      ASSERT_NO_THROW(rows = fo4::env::decode_race_subgraphs(env, *ref)) << ref->record->form_key.to_string();
      for (const auto& row : rows) {
        if (row.role != fo4::env::k_subgraph_role_furniture) continue;
        ++furniture_rows;
        const bool chair = std::any_of(row.path_prefixes.begin(), row.path_prefixes.end(), [](std::string_view prefix) {
          std::string normalised(prefix);
          std::replace(normalised.begin(), normalised.end(), '/', '\\');
          return std::string_view{normalised}.ends_with("Furniture\\Chair\\Neutral");
        });
        if (!chair) continue;
        ++chair_rows;
        for (const auto& key : row.target_keywords) chair_targets.push_back(key);
      }
    }
  }
  EXPECT_GT(races_with_both_graphs, 0u);
  EXPECT_GT(races_with_distinct_graphs, 0u);
  for (const auto* ref : env.plugin_records(0)) {
    if (ref->record->header.signature.view() != "FURN") continue;
    std::vector<fo4::FormKey> keywords;
    ASSERT_NO_THROW(keywords = fo4::env::decode_furniture_keywords(env, *ref)) << ref->record->form_key.to_string();
    if (std::any_of(keywords.begin(), keywords.end(), [&](const fo4::FormKey& key) {
          return std::find(chair_targets.begin(), chair_targets.end(), key) != chair_targets.end();
        })) {
      ++furniture_with_chair_keyword;
    }
  }
  EXPECT_GT(furniture_rows, 0u);
  EXPECT_GT(chair_rows, 0u);
  EXPECT_GT(furniture_with_chair_keyword, 0u);
  RecordProperty("furniture_subgraph_rows", static_cast<int>(furniture_rows));
  RecordProperty("furniture_with_chair_directory_keyword", static_cast<int>(furniture_with_chair_keyword));
}

}  // namespace test_race_subgraph_real_suite

namespace test_hkx_character_workspace_real_suite {

using namespace fo4::hkx;

TEST(HkxCharacterRealData, TheVanillaCharacterSkeletonReadsAndReportsWithoutRefusal) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  record_game_build(detect_game_build(dir));
  const std::vector<std::string> plugins{"Fallout4.esm"};
  const auto archives = fo4::archive::archive_load_order(dir, {}, plugins);
  ASSERT_FALSE(archives.empty()) << "no Fallout 4 archives found under FO4_DATA_DIR";
  const auto assets_source = fo4::archive::AssetResolver::open(dir, archives);
  const auto location = assets_source.locate("meshes/actors/character/characterassets/skeleton.hkx");
  ASSERT_TRUE(location.has_value());
  const auto bytes = assets_source.read(*location);
  CharacterAssets assets;
  assets.skeleton = bytes;
  const auto report = check_character(assets);
  EXPECT_EQ(report.refusal, "");
  EXPECT_GT(report.bones, 0u);
  std::cout << "character skeleton: " << report.bones << " bones, " << report.errors() << " errors, "
            << report.warnings() << " warnings, " << report.mirror.pairs << " mirror pairs\n";
}

}  // namespace test_hkx_character_workspace_real_suite

namespace test_hkx_plain_real_suite {

namespace {

constexpr const char* kRoot = "meshes/actors/character";

bool finite(const std::vector<std::array<float, 3>>& values) {
  for (const auto& value : values) {
    for (const float component : value) {
      if (!std::isfinite(component)) return false;
    }
  }
  return true;
}

}  // namespace

TEST(HkxPlainRealData, TheCharacterBehaviorNamesWalkAndRunAndThePlainClipSamples) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  record_game_build(detect_game_build(dir));
  const std::vector<std::string> plugins{"Fallout4.esm"};
  const auto archives = fo4::archive::archive_load_order(dir, {}, plugins);
  if (archives.empty()) {
    GTEST_SKIP() << "no Fallout 4 archives found under FO4_DATA_DIR";
  }
  const auto assets = fo4::archive::AssetResolver::open(dir, archives);

  const auto behavior_location = assets.locate("meshes/actors/character/behaviors/locomotion_8wayblend.hkx");
  ASSERT_TRUE(behavior_location.has_value());
  const auto behavior_bytes = assets.read(*behavior_location);
  fo4::hkx::HkxPackfile behavior_file;
  ASSERT_EQ(fo4::hkx::read_packfile(behavior_bytes, behavior_file), fo4::hkx::HkxStatus::Ok);
  std::vector<fo4::hkx::HkxBehaviorClip> clips;
  ASSERT_EQ(fo4::hkx::read_behavior_clips(behavior_file, clips), fo4::hkx::HkxStatus::Ok);
  ASSERT_FALSE(clips.empty());

  const auto roles = fo4::hkx::resolve_clip_roles(clips, kRoot, "animations/1hm");
  const fo4::hkx::HkxClipRole* walk = nullptr;
  const fo4::hkx::HkxClipRole* run = nullptr;
  for (const auto& role : roles) {
    EXPECT_TRUE(assets.locate(role.entry).has_value()) << role.entry;
    if (role.role == "walk") walk = &role;
    if (role.role == "run") run = &role;
  }
  ASSERT_NE(walk, nullptr);
  ASSERT_NE(run, nullptr);
  EXPECT_EQ(walk->entry, "meshes/actors/character/animations/1hm/walkforward.hkx");
  EXPECT_EQ(run->entry, "meshes/actors/character/animations/1hm/runforward.hkx");
  EXPECT_TRUE(walk->loop);
  EXPECT_TRUE(run->loop);

  const auto skeleton_location = assets.locate("meshes/actors/character/characterassets/skeleton.hkx");
  ASSERT_TRUE(skeleton_location.has_value());
  const auto skeleton_bytes = assets.read(*skeleton_location);
  fo4::hkx::HkxPackfile skeleton_file;
  ASSERT_EQ(fo4::hkx::read_packfile(skeleton_bytes, skeleton_file), fo4::hkx::HkxStatus::Ok);
  fo4::hkx::HkxSkeleton skeleton;
  ASSERT_EQ(fo4::hkx::read_skeleton(skeleton_file, skeleton), fo4::hkx::HkxStatus::Ok);

  const auto walk_location = assets.locate(walk->entry);
  ASSERT_TRUE(walk_location.has_value());
  const auto walk_bytes = assets.read(*walk_location);
  fo4::hkx::HkxPackfile walk_file;
  ASSERT_EQ(fo4::hkx::read_packfile(walk_bytes, walk_file), fo4::hkx::HkxStatus::Ok);
  fo4::hkx::HkxAnimation animation;
  ASSERT_EQ(fo4::hkx::read_animation(walk_file, animation), fo4::hkx::HkxStatus::Ok);
  fo4::hkx::HkxAnimationBinding binding;
  ASSERT_EQ(fo4::hkx::read_binding(walk_file, binding), fo4::hkx::HkxStatus::Ok);
  fo4::hkx::HkxExtractedMotion motion;
  ASSERT_EQ(fo4::hkx::read_extracted_motion(walk_file, motion), fo4::hkx::HkxStatus::Ok);

  fo4::hkx::HkxPlainClip native;
  ASSERT_EQ(fo4::hkx::sample_plain_clip(skeleton, animation, binding, &motion, 0.0f, walk->loop, native),
            fo4::hkx::HkxStatus::Ok);
  EXPECT_EQ(native.key_count, animation.frame_count);
  EXPECT_EQ(native.tracks.size(), binding.transform_track_to_bone_indices.size());
  EXPECT_TRUE(native.loop);
  for (const auto& track : native.tracks) {
    EXPECT_EQ(track.translations.size(), native.key_count);
    EXPECT_TRUE(finite(track.translations));
  }
  ASSERT_EQ(native.root_motion.kind, fo4::hkx::HkxMotionKind::Default);
  EXPECT_EQ(native.root_motion.deltas.size(), native.key_count);
  EXPECT_GT(native.root_motion.mean_planar_speed, 0.0f);

  fo4::hkx::HkxPlainClip resampled;
  ASSERT_EQ(fo4::hkx::sample_plain_clip(skeleton, animation, binding, &motion, 30.0f, walk->loop, resampled),
            fo4::hkx::HkxStatus::Ok);
  EXPECT_FLOAT_EQ(resampled.rate, 30.0f);
  EXPECT_EQ(resampled.key_count, static_cast<std::size_t>(std::llround(animation.duration * 30.0f)) + 1);
  EXPECT_EQ(resampled.root_motion.deltas.size(), resampled.key_count);
}

}  // namespace test_hkx_plain_real_suite

namespace test_hkx_pose_real_suite {

namespace {

bool finite_rotation(const std::array<float, 4>& rotation) {
  const float length = std::sqrt(rotation[0] * rotation[0] + rotation[1] * rotation[1] + rotation[2] * rotation[2] +
                                 rotation[3] * rotation[3]);
  return std::isfinite(length) && std::fabs(length - 1.0f) < 1e-3f;
}

bool finite_transform(const fo4::hkx::HkxQsTransform& transform) {
  for (float value : transform.translation) {
    if (!std::isfinite(value)) return false;
  }
  for (float value : transform.scale) {
    if (!std::isfinite(value)) return false;
  }
  return finite_rotation(transform.rotation);
}

}  // namespace

TEST(HkxPoseRealData, TimeZeroTPosePoseIsFiniteWithUnitRotations) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder");
  record_game_build(detect_game_build(dir));
  const std::vector<std::string> plugins{"Fallout4.esm"};
  const auto archives = fo4::archive::archive_load_order(dir, {}, plugins);
  if (archives.empty()) {
    GTEST_SKIP() << "no Fallout 4 archives found under FO4_DATA_DIR";
  }

  const auto assets = fo4::archive::AssetResolver::open(dir, archives);
  const auto skeleton_location = assets.locate("meshes/actors/character/characterassets/skeleton.hkx");
  ASSERT_TRUE(skeleton_location.has_value());
  const auto skeleton_bytes = assets.read(*skeleton_location);
  fo4::hkx::HkxPackfile skeleton_file;
  ASSERT_EQ(fo4::hkx::read_packfile(skeleton_bytes, skeleton_file), fo4::hkx::HkxStatus::Ok);
  fo4::hkx::HkxSkeleton skeleton;
  ASSERT_EQ(fo4::hkx::read_skeleton(skeleton_file, skeleton), fo4::hkx::HkxStatus::Ok);

  const auto clip_location = assets.locate("meshes/actors/character/animations/furniture/tpose/posea_idle1.hkx");
  ASSERT_TRUE(clip_location.has_value());
  const auto clip_bytes = assets.read(*clip_location);
  fo4::hkx::HkxPackfile clip_file;
  ASSERT_EQ(fo4::hkx::read_packfile(clip_bytes, clip_file), fo4::hkx::HkxStatus::Ok);
  fo4::hkx::HkxAnimation animation;
  ASSERT_EQ(fo4::hkx::read_animation(clip_file, animation), fo4::hkx::HkxStatus::Ok);
  fo4::hkx::HkxAnimationBinding binding;
  ASSERT_EQ(fo4::hkx::read_binding(clip_file, binding), fo4::hkx::HkxStatus::Ok);
  EXPECT_EQ(animation.tracks.size(), 94u);
  EXPECT_EQ(binding.transform_track_to_bone_indices.size(), animation.tracks.size());

  std::vector<fo4::hkx::HkxQsTransform> pose;
  ASSERT_EQ(fo4::hkx::sample_pose(skeleton, animation, binding, 0.0f, pose), fo4::hkx::HkxStatus::Ok);
  ASSERT_EQ(pose.size(), skeleton.bone_names.size());
  for (std::size_t bone = 0; bone < pose.size(); ++bone) {
    EXPECT_TRUE(finite_transform(pose[bone])) << "bone " << bone;
  }

  std::vector<fo4::hkx::HkxQsTransform> model;
  ASSERT_EQ(fo4::hkx::model_space_pose(skeleton, pose, model), fo4::hkx::HkxStatus::Ok);
  ASSERT_EQ(model.size(), skeleton.bone_names.size());
  for (std::size_t bone = 0; bone < model.size(); ++bone) {
    EXPECT_TRUE(finite_transform(model[bone])) << "bone " << bone;
  }
}

}  // namespace test_hkx_pose_real_suite
