#include "fo4/hkx/subgraph.hpp"

#include "fo4/archive/assets.hpp"
#include "fo4/hkx/animation_index.hpp"
#include "fo4/hkx/character_workspace.hpp"
#include "fo4/hkx/animation.hpp"
#include "material_asset_test_support.hpp"
#include "hknp_test_support.hpp"
#include "hkx_behavior_graph_fixture.hpp"
#include "hkx_clip_fixture.hpp"
#include "hkx_vanilla.hpp"
#include "temp_data_dir.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <initializer_list>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

namespace {

std::vector<std::byte> ztext(std::string_view text) {
  std::vector<std::byte> out;
  out.reserve(text.size() + 1);
  for (const char ch : text) {
    out.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
  }
  out.push_back(std::byte{0});
  return out;
}

fo4::Record race_record(const std::vector<std::string>& graphs,
                        const std::vector<std::string>& prefixes) {
  fo4::Record record;
  record.header.signature = fo4::Signature::from_string("RACE");
  for (const auto& graph : graphs) {
    record.subrecords.push_back(fo4::Subrecord{fo4::Signature::from_string("SGNM"), ztext(graph)});
  }
  for (const auto& prefix : prefixes) {
    record.subrecords.push_back(fo4::Subrecord{fo4::Signature::from_string("SAPT"), ztext(prefix)});
  }
  record.subrecords.push_back(fo4::Subrecord{fo4::Signature::from_string("SRAF"), std::vector<std::byte>(4)});
  return record;
}

std::string manifest_with_paths(const std::string& id, const std::vector<std::string>& paths) {
  std::string text = "V4\n0\n" + id + "\n0\n";
  for (const auto& path : paths) {
    text += path;
    text += '\n';
  }
  return text;
}

}

// Constraint: each shipped race record must reproduce its own manifest id, so a wrong CRC parameter or a lost case/slash normalisation cannot resolve a crash hash.
TEST(SubgraphHash, RecomputesEveryShippedSubgraphIdFromItsRaceRecord) {
  struct Known {
    std::uint64_t id;
    std::vector<std::string> graphs;
    std::vector<std::string> prefixes;
  };
  const std::vector<Known> known{
      {10063049680076617785ull,
       {"Actors\\Shared\\Behaviors\\BloodbugSharedCoreWrappingBehavior.hkx"},
       {"Actors\\Mosquito\\Animations\\Injured", "Actors\\Mosquito\\Animations"}},
      {10121085405136975821ull,
       {"Actors\\Character\\Behaviors\\MTBehavior.hkx"},
       {"Actors\\Character\\Animations\\MT\\Injured\\Right",
        "Actors\\Character\\Animations\\MT\\Player",
        "Actors\\Character\\Animations\\MT\\Neutral", "Actors\\Character\\Animations",
        "actors\\Character\\Animations\\Furniture\\Water"}},
      {10669390995239814013ull,
       {"Actors\\Vertibird\\Behaviors\\FlightBehavior.hkx"},
       {"Actors\\Vertibird\\Animations\\InjuredLeftWing", "Actors\\Vertibird\\Animations"}},
      {10715738121632629791ull,
       {"Actors\\Shared\\Behaviors\\MirelurkQueenCoreWrappingBehavior.hkx"},
       {"Actors\\MirelurkQueen\\Animations\\Injured\\RightLegs",
        "Actors\\MirelurkQueen\\Animations\\Injured\\Arms\\LeftArm",
        "Actors\\MirelurkQueen\\Animations"}},
      {11081849303742838364ull,
       {"Actors\\Character\\Behaviors\\LeftArmInjuredMeleeWrappingBehavior.hkx"},
       {"Actors\\Character\\Animations\\H2H", "Actors\\Character\\Animations\\1HM",
        "Actors\\Character\\Animations\\Paired", "Actors\\Character\\Animations"}},
  };

  for (const auto& entry : known) {
    const auto set = fo4::hkx::race_animation_set(race_record(entry.graphs, entry.prefixes));
    ASSERT_EQ(set.subgraphs.size(), 1u) << entry.graphs.front();
    EXPECT_EQ(set.subgraphs.front().id, entry.id) << entry.graphs.front();
  }
}

// Constraint: the low half must be the behaviour path's CRC alone, or every per-weapon lookup breaks.
TEST(SubgraphHash, LowHalfIsTheBehaviourPathCrc) {
  EXPECT_EQ(fo4::hkx::subgraph_behavior_half("Actors\\Character\\Behaviors\\WeaponBehavior.hkx"),
            0xa6b50f9eu);
  EXPECT_EQ(fo4::hkx::subgraph_behavior_half(
                "Actors\\Character\\Behaviors\\RightArmInjuredWeaponWrappingBehavior.hkx"),
            0x7eff6266u);
  EXPECT_EQ(fo4::hkx::subgraph_behavior_half(
                "Actors\\Character\\Behaviors\\BothArmInjuredWeaponWrappingBehavior.hkx"),
            0x85c72449u);
  EXPECT_EQ(fo4::hkx::subgraph_behavior_half(
                "Actors\\Character\\Behaviors\\LeftArmInjuredWeaponWrappingBehavior.hkx"),
            0x8b1f2debu);
}

// Constraint: the id must ignore case but keep slash direction, as the game does, or a mod path with forward slashes resolves a manifest the game never reads.
TEST(SubgraphHash, IgnoresCaseButNotSlashDirectionInTheBehaviourPathAndPrefixes) {
  const std::vector<std::string> canonical{"Actors\\Character\\Animations\\Weapon\\44Pistol",
                                           "Actors\\Character\\Animations\\Weapon\\Pistol"};
  const std::vector<std::string> mixed{"Actors\\Character\\Animations\\Weapon\\44Pistol",
                                       "Actors\\Character\\Animations\\Weapon\\PISTOL"};
  const std::vector<std::string> slashes{"Actors/Character/Animations/Weapon/44Pistol",
                                         "Actors/Character/Animations/Weapon/Pistol"};
  const std::vector<std::string> lower{"actors\\character\\animations\\weapon\\44pistol",
                                       "actors\\character\\animations\\weapon\\pistol"};
  const std::uint64_t id = fo4::hkx::subgraph_id("Actors\\Character\\Behaviors\\WeaponBehavior.hkx", canonical);
  EXPECT_EQ(fo4::hkx::subgraph_id("Actors\\Character\\Behaviors\\WeaponBehavior.HKX", mixed), id);
  const std::uint64_t forward_behavior = fo4::hkx::subgraph_id("Actors/Character/Behaviors/WeaponBehavior.hkx", canonical);
  EXPECT_NE(forward_behavior & 0xFFFFFFFFu, id & 0xFFFFFFFFu);
  EXPECT_EQ(forward_behavior >> 32, id >> 32);
  const std::uint64_t forward_prefixes = fo4::hkx::subgraph_id("Actors\\Character\\Behaviors\\WeaponBehavior.hkx", slashes);
  EXPECT_NE(forward_prefixes >> 32, id >> 32);
  EXPECT_EQ(forward_prefixes & 0xFFFFFFFFu, id & 0xFFFFFFFFu);
  EXPECT_EQ(fo4::hkx::subgraph_id("actors\\character\\behaviors\\weaponbehavior.hkx", lower), id);
  const std::vector<std::string> other{"Actors\\Character\\Animations\\Weapon\\44Pistol"};
  EXPECT_NE(fo4::hkx::subgraph_id("Actors\\Character\\Behaviors\\WeaponBehavior.hkx", other), id);
}

// Constraint: detects a record with several SRAF-closed blocks yielding no id, one merged id, or an ignored block left unmarked.
TEST(SubgraphHash, EverySrafClosedBlockGetsItsOwnIdAndIgnoredBlocksSayWhy) {
  fo4::Record record;
  record.header.signature = fo4::Signature::from_string("RACE");
  const auto add = [&](const char* signature, std::vector<std::byte> data) {
    record.subrecords.push_back(fo4::Subrecord{fo4::Signature::from_string(signature), std::move(data)});
  };
  const auto word = [](std::uint32_t value) {
    std::vector<std::byte> out(4);
    for (std::size_t i = 0; i < 4; ++i) out[i] = static_cast<std::byte>(value >> (8 * i));
    return out;
  };
  const auto block = [&](std::uint32_t role, std::uint32_t actor, const char* graph, const char* prefix) {
    add("SAKD", word(actor));
    add("SGNM", ztext(graph));
    if (prefix != nullptr) add("SAPT", ztext(prefix));
    add("SRAF", word(role));
  };
  block(0, 1, "Actors\\A\\Behaviors\\One.hkx", "Actors\\A\\Animations\\One");
  block(0, 2, "Actors\\A\\Behaviors\\Two.hkx", "Actors\\A\\Animations\\Two");
  block(0, 1, "Actors\\A\\Behaviors\\Again.hkx", "Actors\\A\\Animations\\Again");
  block(2, 3, "Actors\\A\\Behaviors\\Chair.hkx", "Actors\\A\\Animations\\Chair");
  block(1, 4, "Actors\\A\\Behaviors\\NoPath.hkx", nullptr);
  block(1, 4, "Actors\\A\\Behaviors\\Shadowed.hkx", "Actors\\A\\Animations\\Late");
  block(0x10000, 1, "Actors\\A\\Behaviors\\First.hkx", "Actors\\A\\Animations\\First");
  add("SGNM", ztext("Actors\\A\\Behaviors\\Unclosed.hkx"));

  const auto set = fo4::hkx::race_animation_set(record);

  EXPECT_EQ(set.behavior_graphs.size(), 8u);
  ASSERT_EQ(set.subgraphs.size(), 7u);
  EXPECT_EQ(set.subgraphs[0].id, fo4::hkx::subgraph_id(set.subgraphs[0].behavior_graph, set.subgraphs[0].path_prefixes));
  EXPECT_NE(set.subgraphs[0].id, set.subgraphs[1].id);
  EXPECT_EQ(set.subgraphs[1].path_prefixes, (std::vector<std::string>{"Actors\\A\\Animations\\Two"}));
  EXPECT_EQ(set.subgraphs[0].ignored, "");
  EXPECT_EQ(set.subgraphs[1].ignored, "");
  EXPECT_EQ(set.subgraphs[2].ignored, "an earlier block has the same keywords, role and perspective");
  EXPECT_EQ(set.subgraphs[3].ignored, "a furniture block needs a target keyword");
  EXPECT_EQ(set.subgraphs[4].ignored, "the block names no animation path");
  EXPECT_EQ(set.subgraphs[5].ignored, "an earlier block has the same keywords, role and perspective");
  EXPECT_EQ(set.subgraphs[6].ignored, "");
}

// Constraint: a non-RACE record and an empty SGNM must not count as a graph, or the pairing shifts.
TEST(SubgraphHash, IgnoresRecordsThatAreNotRacesAndEmptyGraphNames) {
  auto not_a_race = race_record({"Actors\\A\\Behaviors\\One.hkx"}, {"Actors\\A\\Animations"});
  not_a_race.header.signature = fo4::Signature::from_string("NPC_");
  const auto skipped = fo4::hkx::race_animation_set(not_a_race);
  EXPECT_TRUE(skipped.behavior_graphs.empty());
  EXPECT_TRUE(skipped.subgraphs.empty());

  const auto empty_name = fo4::hkx::race_animation_set(
      race_record({"", "Actors\\A\\Behaviors\\One.hkx"}, {"Actors\\A\\Animations"}));
  ASSERT_EQ(empty_name.subgraphs.size(), 1u);
  EXPECT_EQ(empty_name.subgraphs.front().behavior_graph, "Actors\\A\\Behaviors\\One.hkx");
}

// Constraint: the id must come from the third line and the paths from the fifth, or the resolved subgraph names the wrong graph.
TEST(AnimationFileData, ReadsTheGamesManifestShape) {
  const std::string text = manifest_with_paths(
      "12345",
      {"Actors\\Character\\Behaviors\\MTBehavior.hkx", "Actors\\Character\\Animations\\MT\\Player",
       "Actors\\Character\\Animations"});

  const auto parsed = fo4::hkx::parse_animation_file_data(text);
  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ(parsed->id, 12345u);
  ASSERT_EQ(parsed->behavior_paths.size(), 1u);
  EXPECT_EQ(parsed->behavior_paths.front(), "Actors\\Character\\Behaviors\\MTBehavior.hkx");
  ASSERT_EQ(parsed->animation_paths.size(), 2u);
  EXPECT_EQ(parsed->animation_paths.front(), "Actors\\Character\\Animations\\MT\\Player");
}

// Constraint: a manifest that names no \Behaviors\ path must still take its first path as the behaviour.
TEST(AnimationFileData, TreatsItsFirstPathAsTheBehaviorWhenNoneIsNamed) {
  const auto parsed =
      fo4::hkx::parse_animation_file_data(manifest_with_paths("7", {"A\\One", "A\\Two"}));

  ASSERT_TRUE(parsed.has_value());
  ASSERT_EQ(parsed->behavior_paths.size(), 1u);
  EXPECT_EQ(parsed->behavior_paths.front(), "A\\One");
  ASSERT_EQ(parsed->animation_paths.size(), 1u);
  EXPECT_EQ(parsed->animation_paths.front(), "A\\Two");
}

// Constraint: a short file, a non-numeric id line or a path list with no behaviour must be refused instead of yielding id 0.
TEST(AnimationFileData, RefusesTextThatIsNotAManifest) {
  EXPECT_FALSE(fo4::hkx::parse_animation_file_data("V4\n0\n").has_value());
  EXPECT_FALSE(fo4::hkx::parse_animation_file_data("V4\n0\nnot-a-number\n0\nA\\One\n").has_value());
  EXPECT_FALSE(fo4::hkx::parse_animation_file_data("V4\n0\n9\n0\n\n").has_value());
}

// Constraint: a manifest that names no path must still yield its id, so a crash lookup reports it as empty rather than missing.
TEST(AnimationFileData, ReadsTheIdOfAManifestThatNamesNoPath) {
  const auto id = fo4::hkx::animation_file_data_id("V4\n0\n4455667788\n0\n");
  ASSERT_TRUE(id.has_value());
  EXPECT_EQ(*id, 4455667788ull);
  EXPECT_FALSE(fo4::hkx::animation_file_data_id("V4\n0\n").has_value());
  EXPECT_FALSE(fo4::hkx::animation_file_data_id("V4\n0\nnot-a-number\n0\n").has_value());
}

// Constraint: the hint must be the first path at the offset a V4 dump declares.
TEST(AnimationOffsets, HintIsTheFirstV4Path) {
  const std::string_view path = "Actors\\Character\\Behaviors\\WeaponBehavior.hkx";
  std::vector<std::byte> dump{std::byte{'V'}, std::byte{'4'}, std::byte{'\n'},
                              static_cast<std::byte>(path.size())};
  for (const char ch : path) dump.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
  dump.push_back(std::byte{0});

  const auto hint = fo4::hkx::parse_animation_offset_hint(dump);
  ASSERT_TRUE(hint.has_value());
  EXPECT_EQ(*hint, path);
}

// Constraint: bytes that are not a V4 dump, or a length that runs past the buffer, must be refused rather than read.
TEST(AnimationOffsets, RefusesBytesThatAreNotAV4Dump) {
  const std::vector<std::byte> other{std::byte{'X'}, std::byte{'4'}, std::byte{'\n'}, std::byte{4},
                                     std::byte{'a'}};
  EXPECT_FALSE(fo4::hkx::parse_animation_offset_hint(other).has_value());
  EXPECT_FALSE(fo4::hkx::parse_animation_offset_hint(std::span<const std::byte>{}).has_value());

  const std::vector<std::byte> short_path{std::byte{'V'}, std::byte{'4'}, std::byte{'\n'},
                                          std::byte{9}, std::byte{'a'}, std::byte{0}, std::byte{0},
                                          std::byte{0}};
  EXPECT_FALSE(fo4::hkx::parse_animation_offset_hint(short_path).has_value());
}

namespace {

constexpr std::uint64_t k_manifest_id = 10067747564108604006ull;

void write_loose(const fo4::test::TempDataDir& dir, const std::string& rel, std::string_view text) {
  const auto file = dir.path() / rel;
  std::filesystem::create_directories(file.parent_path());
  std::ofstream out(file, std::ios::binary);
  out << text;
}

std::filesystem::path write_archive(const fo4::test::TempDataDir& dir, const std::string& name,
                                    std::vector<ba2_fixture::Ba2GeneralEntry> entries, bool with_names = true) {
  fo4::archive::Ba2GeneralArchive archive;
  archive.has_string_table = with_names;
  archive.entries = std::move(entries);
  const auto path = dir.path() / name;
  fo4::archive::write_ba2_general_file(archive, path);
  return path;
}

fo4::archive::AssetResolver open_assets(const fo4::test::TempDataDir& dir,
                                        const std::vector<std::filesystem::path>& archives) {
  const std::vector<std::filesystem::path> roots{dir.path()};
  return fo4::archive::AssetResolver::open_roots(roots, archives);
}

}  // namespace

// Constraint: the tool reports this exact text as the manifest path, so the separators and case must not change.
TEST(SubgraphManifest, PathIsLowercaseBackslashBelowMeshes) {
  EXPECT_EQ(fo4::hkx::subgraph_manifest_path(k_manifest_id),
            "meshes\\animtextdata\\animationfiledata\\10067747564108604006.txt");
}

// Constraint: a loose manifest must beat an archive entry of the same path, or a mod's edit is hidden.
TEST(SubgraphManifest, LooseFileWinsOverAnArchive) {
  fo4::test::TempDataDir dir;
  write_loose(dir, "Meshes/AnimTextData/AnimationFileData/10067747564108604006.txt", "loose text");
  const auto archive = write_archive(
      dir, "Meshes.ba2", {ba2_fixture::general("meshes\\animtextdata\\animationfiledata\\10067747564108604006.txt", "archive text")});
  const auto assets = open_assets(dir, {archive});

  const auto manifest = fo4::hkx::read_subgraph_manifest(assets, k_manifest_id);
  ASSERT_TRUE(manifest.has_value());
  EXPECT_EQ(manifest->text, "loose text");
  EXPECT_EQ(manifest->source, "loose");
}

// Constraint: an archive-only manifest must be read and its source must be the archive file name.
TEST(SubgraphManifest, ReadsFromAnArchiveAndNamesIt) {
  fo4::test::TempDataDir dir;
  const auto archive = write_archive(
      dir, "Fallout4 - Meshes.ba2",
      {ba2_fixture::general("meshes\\animtextdata\\animationfiledata\\10067747564108604006.txt", "archive text", true)});
  const auto assets = open_assets(dir, {archive});

  const auto manifest = fo4::hkx::read_subgraph_manifest(assets, k_manifest_id);
  ASSERT_TRUE(manifest.has_value());
  EXPECT_EQ(manifest->text, "archive text");
  EXPECT_EQ(manifest->source, "Fallout4 - Meshes.ba2");
}

// Constraint: the last archive must win, as the tool passes its .ba2 files sorted by descending path so the first by path wins.
TEST(SubgraphManifest, LaterArchiveOverridesAnEarlierOne) {
  fo4::test::TempDataDir dir;
  const std::string inner = "meshes\\animtextdata\\animationfiledata\\10067747564108604006.txt";
  const auto first = write_archive(dir, "A.ba2", {ba2_fixture::general(inner, "from a")});
  const auto second = write_archive(dir, "B.ba2", {ba2_fixture::general(inner, "from b")});
  const auto assets = open_assets(dir, {first, second});

  const auto manifest = fo4::hkx::read_subgraph_manifest(assets, k_manifest_id);
  ASSERT_TRUE(manifest.has_value());
  EXPECT_EQ(manifest->text, "from b");
  EXPECT_EQ(manifest->source, "B.ba2");
}

TEST(SubgraphManifest, MissingManifestIsNullopt) {
  fo4::test::TempDataDir dir;
  write_loose(dir, "Meshes/AnimTextData/AnimationFileData/1.txt", "other id");
  const auto assets = open_assets(dir, {});
  EXPECT_FALSE(fo4::hkx::read_subgraph_manifest(assets, k_manifest_id).has_value());
}

// Constraint: a folder at the manifest path must read as no manifest and must not throw.
TEST(SubgraphManifest, FolderAtTheManifestPathIsNotAManifest) {
  fo4::test::TempDataDir dir;
  std::filesystem::create_directories(dir.path() / "Meshes/AnimTextData/AnimationFileData/10067747564108604006.txt");
  const auto assets = open_assets(dir, {});
  EXPECT_FALSE(fo4::hkx::read_subgraph_manifest(assets, k_manifest_id).has_value());
}

// Constraint: an extension-less manifest line must find "<line>.hkx", loose or archived.
TEST(AnimationExists, FindsAFileWithOrWithoutTheExtensionLooseOrArchived) {
  fo4::test::TempDataDir dir;
  write_loose(dir, "Meshes/Actors/Character/Animations/MT/Neutral.hkx", "x");
  write_loose(dir, "Meshes/Actors/Character/Animations/MT/Exact.hkx", "x");
  const auto archive = write_archive(
      dir, "Anim.ba2", {ba2_fixture::general("meshes\\actors\\character\\animations\\mt\\packed.hkx", "x")});
  const auto assets = open_assets(dir, {archive});

  EXPECT_TRUE(fo4::hkx::animation_exists(assets, "Actors\\Character\\Animations\\MT\\Neutral"));
  EXPECT_TRUE(fo4::hkx::animation_exists(assets, "Actors\\Character\\Animations\\MT\\Exact.hkx"));
  EXPECT_TRUE(fo4::hkx::animation_exists(assets, "Actors/Character/Animations/MT/PACKED"));
  EXPECT_TRUE(fo4::hkx::animation_exists(assets, "Actors\\Character\\Animations\\MT\\Packed.hkx"));
}

// Constraint: a missing animation, a folder of its name and an unsafe path must read as absent without throwing.
TEST(AnimationExists, RefusesMissingFoldersAndUnsafePaths) {
  fo4::test::TempDataDir dir;
  std::filesystem::create_directories(dir.path() / "Meshes/Actors/Character/Animations/MT/Neutral");
  write_loose(dir, "Meshes/Actors/Outside.hkx", "x");
  const auto assets = open_assets(dir, {});

  EXPECT_FALSE(fo4::hkx::animation_exists(assets, "Actors\\Character\\Animations\\MT\\Neutral"));
  EXPECT_FALSE(fo4::hkx::animation_exists(assets, "Actors\\Character\\Animations\\MT\\Missing"));
  EXPECT_FALSE(fo4::hkx::animation_exists(assets, "Actors\\Character\\..\\Outside"));
  EXPECT_FALSE(fo4::hkx::animation_exists(assets, "C:\\Outside"));
  EXPECT_FALSE(fo4::hkx::animation_exists(assets, ""));
}

// Constraint: detects a lookup that throws being reported as an absent clip, so a scan cannot tell an unreadable load order from a missing animation.
TEST(AnimationExists, ReportsAThrowingLookupApartFromAnAbsentClip) {
  fo4::test::TempDataDir dir;
  write_loose(dir, "Meshes/Actors/Outside.hkx", "x");
  const auto assets = open_assets(dir, {});

  std::string error;
  EXPECT_FALSE(fo4::hkx::animation_lookup(assets, "C:/Outside", error));
  EXPECT_FALSE(error.empty());
  EXPECT_FALSE(fo4::hkx::animation_lookup(assets, "Actors/../Outside", error));
  EXPECT_FALSE(error.empty());

  std::string absent;
  EXPECT_FALSE(fo4::hkx::animation_lookup(assets, "Actors/Character/Animations/MT/Missing", absent));
  EXPECT_TRUE(absent.empty());
}

namespace {

void write_loose_bytes(const fo4::test::TempDataDir& dir, const std::string& rel, const std::vector<std::byte>& bytes) {
  const auto file = dir.path() / rel;
  std::filesystem::create_directories(file.parent_path());
  std::ofstream out(file, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

fo4::hkx::HkxPackfile parse_packfile(const std::vector<std::byte>& bytes) {
  fo4::hkx::HkxPackfile packfile;
  EXPECT_EQ(fo4::hkx::read_packfile(bytes, packfile), fo4::hkx::HkxStatus::Ok);
  return packfile;
}

const fo4::hkx::HkxChainLink* find_link(const std::vector<fo4::hkx::HkxChainLink>& links, std::string_view role) {
  for (const auto& link : links) {
    if (link.role == role) return &link;
  }
  return nullptr;
}

bool has_problem(const fo4::hkx::HkxProjectChain& chain, std::string_view needle) {
  for (const auto& problem : chain.problems) {
    if (problem.find(needle) != std::string::npos) return true;
  }
  return false;
}

const fo4::hkx::HkxCheckFinding* find_finding(const fo4::hkx::HkxProjectCheck& check, std::string_view code) {
  for (const auto& finding : check.findings) {
    if (finding.code == code) return &finding;
  }
  return nullptr;
}

std::size_t count_errors(const fo4::hkx::HkxProjectCheck& check) {
  std::size_t errors = 0;
  for (const auto& finding : check.findings) errors += finding.level == "error" ? 1 : 0;
  return errors;
}

void write_foo_animations(const fo4::test::TempDataDir& dir, std::initializer_list<const char*> names) {
  for (const char* name : names) write_loose(dir, std::string("Meshes/Actors/Foo/Animations/") + name + ".hkx", "x");
}

// Constraint: skips and leaves `bytes` empty when the archive entry cannot be read; the caller returns when bytes stays empty.
void load_radroach_character(std::vector<std::byte>& bytes) {
  const auto skip = fo4::test::read_vanilla_hkx("Meshes/Actors/RadRoach/Characters/RadRoachCharacter.hkx", bytes);
  if (!skip.empty()) GTEST_SKIP() << skip;
}

void write_foo_project(const fo4::test::TempDataDir& dir, const std::string& character_link,
                       const std::vector<std::vector<std::string>>& bundles,
                       const std::vector<std::byte>& behavior = fo4::test::hkx::behavior_graph_packfile()) {
  write_loose_bytes(dir, "Meshes/Actors/Foo/Foo.hkx", fo4::test::hkx::project_packfile({character_link}));
  write_loose_bytes(dir, "Meshes/Actors/Foo/Characters/Foo.hkx",
                    fo4::test::hkx::character_packfile("CharacterAssets\\skeleton.hkx", "Behaviors\\FooBehavior.hkx", bundles));
  write_loose_bytes(dir, "Meshes/Actors/Foo/Behaviors/FooBehavior.hkx", behavior);
  write_loose_bytes(dir, "Meshes/Actors/Foo/CharacterAssets/skeleton.hkx", fo4::test::hkx::clip_packfile(true));
}

}  // namespace

// Constraint: detects a bundle name read as an animation, a wrong stride for the 24-byte hkbAssetBundleStringData, or a lost de-duplication.
TEST(ProjectChain, ReadsTheProjectAndCharacterStringData) {
  std::vector<std::string> characters;
  const auto project = parse_packfile(fo4::test::hkx::project_packfile({"Characters\\Foo.hkx", "Characters\\Bar.hkx"}));
  ASSERT_EQ(fo4::hkx::read_project_characters(project, characters), fo4::hkx::HkxStatus::Ok);
  EXPECT_EQ(characters, (std::vector<std::string>{"Characters\\Foo.hkx", "Characters\\Bar.hkx"}));

  fo4::hkx::HkxCharacterLinks links;
  const auto character = parse_packfile(fo4::test::hkx::character_packfile(
      "CharacterAssets\\skeleton.hkx", "Behaviors\\FooBehavior.hkx",
      {{"Animations\\a.hkx", "Animations\\b.hkx"}, {"Animations\\b.hkx", "..\\Other\\Animations\\c.hkx"}}));
  ASSERT_EQ(fo4::hkx::read_character_links(character, links), fo4::hkx::HkxStatus::Ok);
  EXPECT_EQ(links.rig, "CharacterAssets\\skeleton.hkx");
  EXPECT_EQ(links.behavior, "Behaviors\\FooBehavior.hkx");
  EXPECT_EQ(links.animations,
            (std::vector<std::string>{"Animations\\a.hkx", "Animations\\b.hkx", "..\\Other\\Animations\\c.hkx"}));
}

// Constraint: detects characterPath or animationPath ignored for the character, rig or animations, or applied to the behaviour file.
TEST(ProjectChain, ResolvesUnderTheProjectCharacterAndAnimationPaths) {
  fo4::test::TempDataDir dir;
  fo4::test::hkx::BehaviorFixtureOptions options;
  options.clip_a = "A.hkt";
  options.clip_b = "A.hkt";
  options.clip_c = "A.hkt";
  write_loose_bytes(dir, "Meshes/Actors/Foo/Foo.hkx", fo4::test::hkx::project_packfile({"Foo.hkx"}, "Chars", "Anims"));
  write_loose_bytes(dir, "Meshes/Actors/Foo/Chars/Foo.hkx",
                    fo4::test::hkx::character_packfile("Skeleton.hkx", "Behaviors\\FooBehavior.hkx", {{"A.hkt"}}));
  write_loose_bytes(dir, "Meshes/Actors/Foo/Chars/Skeleton.hkx", fo4::test::hkx::clip_packfile(true));
  write_loose_bytes(dir, "Meshes/Actors/Foo/Behaviors/FooBehavior.hkx", fo4::test::hkx::behavior_graph_packfile(options));
  write_loose(dir, "Meshes/Actors/Foo/Anims/A.hkx", "x");
  const auto assets = open_assets(dir, {});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/foo.hkx");
  ASSERT_TRUE(chain.problems.empty()) << chain.problems.front();
  EXPECT_EQ(chain.root, "meshes/actors/foo");
  EXPECT_EQ(chain.animation_root, "meshes/actors/foo/anims");
  const auto check = fo4::hkx::check_project_behaviors(assets, chain, 10);
  EXPECT_EQ(check.files, 1u);
  EXPECT_EQ(find_finding(check, "chain.clip_animation_absent"), nullptr);
}

// Constraint: detects a skeleton whose referenceFloats and floatSlots disagree passing the chain, which the game refuses to load.
TEST(ProjectChain, ReportsASkeletonWhoseFloatCountsDisagree) {
  fo4::test::TempDataDir dir;
  write_foo_project(dir, "Characters\\Foo.hkx", {});
  write_loose_bytes(dir, "Meshes/Actors/Foo/CharacterAssets/skeleton.hkx",
                    fo4::test::hkx::clip_packfile(true, {-1, 0, 1}, true, 1));
  const auto assets = open_assets(dir, {});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/foo.hkx");
  ASSERT_EQ(chain.problems.size(), 1u);
  EXPECT_NE(chain.problems.front().find("referenceFloats"), std::string::npos);
}

// Constraint: detects a characterPath or animationPath that leaves the allowed folders being followed, or dropped without a problem.
TEST(ProjectChain, ReportsACharacterOrAnimationPathOutsideTheAllowedFolders) {
  fo4::test::TempDataDir dir;
  write_foo_project(dir, "Characters\\Foo.hkx", {{"Animations\\a.hkx"}});
  write_loose_bytes(dir, "Meshes/Actors/Foo/Foo.hkx",
                    fo4::test::hkx::project_packfile({"Characters\\Foo.hkx"}, "..\\..\\..\\outside", "C:\\outside"));
  write_loose(dir, "Meshes/Actors/Foo/Animations/a.hkx", "x");
  const auto assets = open_assets(dir, {});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/foo.hkx");
  EXPECT_EQ(chain.problems.size(), 2u);
  EXPECT_TRUE(has_problem(chain, "characterPath is outside the allowed folders: ..\\..\\..\\outside"));
  EXPECT_TRUE(has_problem(chain, "animationPath is outside the allowed folders: C:\\outside"));
  EXPECT_EQ(chain.animation_root, "meshes/actors/foo");
}

// Constraint: detects a behaviour reference that leaves the allowed folders being followed, or passing the chain or the check.
TEST(ProjectCheck, ReportsABehaviourReferenceOutsideTheAllowedFolders) {
  fo4::test::TempDataDir dir;
  fo4::test::hkx::BehaviorFixtureOptions options;
  options.reference = "..\\..\\..\\outside.hkx";
  write_foo_project(dir, "Characters\\Foo.hkx", {}, fo4::test::hkx::behavior_graph_packfile(options));
  write_loose(dir, "outside.hkx", "x");
  const auto assets = open_assets(dir, {});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/foo.hkx");
  EXPECT_TRUE(has_problem(chain, "behaviour reference is outside the allowed folders: ..\\..\\..\\outside.hkx"));
  const auto check = fo4::hkx::check_project_behaviors(assets, chain, 10);
  const auto* blocked = find_finding(check, "chain.behavior_reference_blocked");
  ASSERT_NE(blocked, nullptr);
  EXPECT_EQ(blocked->level, "error");
}

// Constraint: detects a file of another class read as string data instead of reporting the object as missing.
TEST(ProjectChain, RefusesAFileWithoutTheStringDataClass) {
  const auto packfile = parse_packfile(fo4::test::hkx::clip_generator_packfile({{"clip", "Animations\\a.hkx"}}, {0}, 1.0f));
  std::vector<std::string> characters;
  fo4::hkx::HkxCharacterLinks links;
  EXPECT_EQ(fo4::hkx::read_project_characters(packfile, characters), fo4::hkx::HkxStatus::MissingObject);
  EXPECT_EQ(fo4::hkx::read_character_links(packfile, links), fo4::hkx::HkxStatus::MissingObject);
}

// Constraint: detects a chain that stops at the first link, a borrowed animation read as missing, a packed animation not named by its archive, or a missing one not reported.
TEST(ProjectChain, ResolvesLoosePackedAndBorrowedLinksAndNamesTheMissingOnes) {
  fo4::test::TempDataDir dir;
  write_foo_project(dir, "Characters\\Foo.hkx",
                    {{"Animations\\a.hkx", "Animations\\packed.hkx", "..\\Other\\Animations\\c.hkx", "Animations\\d.hkx",
                      "..\\..\\..\\..\\outside.hkx"}});
  write_loose(dir, "Meshes/Actors/Foo/Animations/a.hkx", "x");
  write_loose(dir, "Meshes/Actors/Other/Animations/c.hkx", "x");
  const auto archive =
      write_archive(dir, "Anim.ba2", {ba2_fixture::general("meshes\\actors\\foo\\animations\\packed.hkx", "x")});
  const auto assets = open_assets(dir, {archive});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "Meshes\\Actors\\Foo\\Behaviors\\FooBehavior.hkx");
  EXPECT_EQ(chain.root, "meshes/actors/foo");
  ASSERT_NE(find_link(chain.links, "project"), nullptr);
  EXPECT_EQ(find_link(chain.links, "project")->resolved, "meshes/actors/foo/foo.hkx");
  ASSERT_NE(find_link(chain.links, "character"), nullptr);
  EXPECT_TRUE(find_link(chain.links, "character")->exists);
  ASSERT_NE(find_link(chain.links, "behaviour"), nullptr);
  EXPECT_TRUE(find_link(chain.links, "behaviour")->exists);
  ASSERT_NE(find_link(chain.links, "skeleton"), nullptr);
  EXPECT_EQ(find_link(chain.links, "skeleton")->note, "3 bones");

  ASSERT_EQ(chain.animations.size(), 5u);
  EXPECT_EQ(chain.animations[0].source, "loose");
  EXPECT_EQ(chain.animations[1].source, "Anim.ba2");
  EXPECT_EQ(chain.animations[2].source, "loose");
  EXPECT_EQ(chain.animations[2].resolved, "meshes/actors/other/animations/c.hkx");
  EXPECT_FALSE(chain.animations[3].exists);
  EXPECT_TRUE(chain.animations[4].blocked);
  EXPECT_EQ(chain.problems.size(), 2u);
  EXPECT_TRUE(has_problem(chain, "missing animation: Animations\\d.hkx"));
  EXPECT_TRUE(has_problem(chain, "animation path is outside the allowed folders: ..\\..\\..\\..\\outside.hkx"));
}

// Constraint: detects a project file given directly resolving to another root than its siblings, or a missing borrow that does not name its lender.
TEST(ProjectChain, AGivenProjectFileIsItsOwnRootAndAMissingBorrowNamesTheLender) {
  fo4::test::TempDataDir dir;
  write_foo_project(dir, "Characters\\Foo.hkx", {{"..\\Other\\Animations\\c.hkx"}});
  const auto assets = open_assets(dir, {});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/foo.hkx");
  EXPECT_EQ(chain.root, "meshes/actors/foo");
  EXPECT_TRUE(has_problem(chain, "missing animation, borrowed from Other: ..\\Other\\Animations\\c.hkx"));
  EXPECT_EQ(fo4::hkx::borrowed_from("..\\Other\\Animations\\c.hkx"), "Other");
  EXPECT_EQ(fo4::hkx::borrowed_from("Animations\\c.hkx"), "");
}

// Constraint: detects a link read from file content opening a file outside the project tree: a climb above meshes, a drive, or a rooted path.
TEST(ProjectChain, BlocksALinkThatLeavesTheMeshesTree) {
  for (const char* link : {"..\\..\\..\\outside.hkx", "C:\\outside.hkx", "\\outside.hkx", "..\\..\\..\\..\\..\\outside.hkx"}) {
    fo4::test::TempDataDir dir;
    write_loose_bytes(dir, "Meshes/Actors/Foo/Foo.hkx", fo4::test::hkx::project_packfile({link}));
    write_loose(dir, "outside.hkx", "x");
    const auto assets = open_assets(dir, {});

    const auto chain = fo4::hkx::resolve_project_chain(assets, "Meshes/Actors/Foo/Foo.hkx");
    const auto* character = find_link(chain.links, "character");
    ASSERT_NE(character, nullptr) << link;
    EXPECT_TRUE(character->blocked) << link;
    EXPECT_FALSE(character->exists) << link;
    EXPECT_TRUE(character->resolved.empty()) << link;
    EXPECT_TRUE(has_problem(chain, "character path is outside the allowed folders")) << link;
  }
}

// Constraint: detects a guess between two project files, or a chain reported for a root that holds none.
TEST(ProjectChain, ReportsAnAmbiguousAndAnAbsentProject) {
  fo4::test::TempDataDir dir;
  write_loose_bytes(dir, "Meshes/Actors/Foo/One.hkx", fo4::test::hkx::project_packfile({"Characters\\Foo.hkx"}));
  write_loose_bytes(dir, "Meshes/Actors/Foo/Two.hkx", fo4::test::hkx::project_packfile({"Characters\\Foo.hkx"}));
  write_loose_bytes(dir, "Meshes/Actors/Foo/Behaviors/Any.hkx", fo4::test::hkx::behavior_graph_packfile());
  write_loose_bytes(dir, "Meshes/Actors/Bar/Behaviors/Any.hkx", fo4::test::hkx::behavior_graph_packfile());
  const auto assets = open_assets(dir, {});

  const auto ambiguous = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/behaviors/any.hkx");
  EXPECT_TRUE(has_problem(ambiguous, "ambiguous project files"));
  EXPECT_TRUE(ambiguous.links.empty());

  const auto absent = fo4::hkx::resolve_project_chain(assets, "meshes/actors/bar/behaviors/any.hkx");
  EXPECT_TRUE(has_problem(absent, "no project .hkx containing hkbProjectStringData"));

  const auto outside = fo4::hkx::resolve_project_chain(assets, "textures/x.hkx");
  EXPECT_TRUE(has_problem(outside, "below meshes"));
  const auto missing = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/nothing.hkx");
  EXPECT_TRUE(has_problem(missing, "the file is missing"));
}

// Constraint: detects a declared-animation reader that mis-strides the vanilla bundle array, reads the rig as an animation, or loses the borrowed entries of a real character.
TEST(ProjectChainReal, ReadsTheDeclaredAnimationsOfAVanillaCharacter) {
  std::vector<std::byte> bytes;
  load_radroach_character(bytes);
  if (bytes.empty()) return;
  const auto packfile = parse_packfile(bytes);
  fo4::hkx::HkxCharacterLinks links;
  ASSERT_EQ(fo4::hkx::read_character_links(packfile, links), fo4::hkx::HkxStatus::Ok);
  EXPECT_EQ(links.rig, "CharacterAssets\\skeleton.hkt");
  EXPECT_EQ(links.behavior, "Behaviors\\RadRoachRootBehavior.hkx");
  ASSERT_FALSE(links.animations.empty());
  for (const char* known : {R"(Animations\Idle.hkt)", R"(Animations\RunForward.hkt)", R"(Animations\RunBackward.hkt)", R"(Animations\TurnLeft.hkt)",
                            R"(..\MirelurkQueen\Animations\Recoil3.hkt)", R"(..\FeralGhoul\Animations\Attack5.hkt)"}) {
    EXPECT_NE(std::find(links.animations.begin(), links.animations.end(), known), links.animations.end()) << known;
  }
  EXPECT_EQ(links.animations.front(), "Animations\\Idle.hkt");
  bool borrowed = false;
  for (const auto& animation : links.animations) {
    borrowed = borrowed || animation.rfind("..\\", 0) == 0;
    EXPECT_NE(animation, links.rig);
  }
  EXPECT_TRUE(borrowed);
  const std::set<std::string> unique(links.animations.begin(), links.animations.end());
  EXPECT_EQ(unique.size(), links.animations.size());
}

// Constraint: detects a character with no declared animations passing without a word, or that warning turning a usable chain into a failed one.
TEST(ProjectChain, WarnsWhenACharacterDeclaresNoAnimationsWithoutFailingTheChain) {
  fo4::test::TempDataDir dir;
  write_foo_project(dir, "Characters\\Foo.hkx", {});
  const auto assets = open_assets(dir, {});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/foo.hkx");
  EXPECT_TRUE(chain.problems.empty());
  ASSERT_EQ(chain.warnings.size(), 1u);
  EXPECT_NE(chain.warnings[0].find("declares no animations"), std::string::npos);
}

// Constraint: detects a project that names several characters being followed silently as if it named one.
TEST(ProjectChain, WarnsWhenAProjectNamesMoreThanOneCharacter) {
  fo4::test::TempDataDir dir;
  write_foo_project(dir, "Characters\\Foo.hkx", {{"Animations\\a.hkx"}});
  write_loose_bytes(dir, "Meshes/Actors/Foo/Foo.hkx",
                    fo4::test::hkx::project_packfile({"Characters\\Foo.hkx", "Characters\\Bar.hkx"}));
  write_foo_animations(dir, {"a"});
  const auto assets = open_assets(dir, {});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/foo.hkx");
  EXPECT_TRUE(chain.problems.empty());
  ASSERT_EQ(chain.warnings.size(), 1u);
  EXPECT_NE(chain.warnings[0].find("names 2 characters"), std::string::npos);
}

// Constraint: detects an animation list past the cap being resolved in full, which lets a hostile character file cost one lookup per string.
TEST(ProjectChain, CutsAnAnimationListPastTheCapAndSaysSo) {
  fo4::test::TempDataDir dir;
  std::vector<std::string> names;
  for (std::size_t i = 0; i < fo4::hkx::k_max_declared_animations + 5; ++i) {
    names.push_back("Animations\\n" + std::to_string(i) + ".hkx");
  }
  write_foo_project(dir, "Characters\\Foo.hkx", {names});
  const auto assets = open_assets(dir, {});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/foo.hkx");
  EXPECT_EQ(chain.animations.size(), fo4::hkx::k_max_declared_animations);
  EXPECT_TRUE(has_problem(chain, "only the first 10000 are resolved"));
}

// Constraint: detects a sibling that cannot be read as a packfile vanishing from the report, which would turn an unreadable project into no project found.
TEST(ProjectChain, NamesASiblingThatCannotBeReadAsAPackfile) {
  fo4::test::TempDataDir dir;
  write_loose_bytes(dir, "Meshes/Actors/Foo/Broken.hkx", {std::byte{1}, std::byte{2}, std::byte{3}});
  write_loose_bytes(dir, "Meshes/Actors/Foo/Behaviors/Any.hkx", fo4::test::hkx::behavior_graph_packfile());
  const auto assets = open_assets(dir, {});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/behaviors/any.hkx");
  EXPECT_TRUE(has_problem(chain, "no project .hkx containing hkbProjectStringData"));
  bool named = false;
  for (const auto& warning : chain.warnings) {
    named = named || warning.find("could not read meshes/actors/foo/broken.hkx as a packfile") != std::string::npos;
  }
  EXPECT_TRUE(named);
}

// Constraint: detects a listing of a nameless archive passing as complete, which would report no project for a project that is packed.
TEST(ProjectChain, FlagsAListingThatANamelessArchiveMakesIncomplete) {
  fo4::test::TempDataDir dir;
  const auto archive = write_archive(dir, "Nameless.ba2",
                                     {ba2_fixture::general("meshes\\actors\\foo\\behaviors\\any.hkx", "x")}, false);
  const auto assets = open_assets(dir, {archive});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/behaviors/any.hkx");
  EXPECT_TRUE(has_problem(chain, "the listing of meshes/actors/foo is incomplete"));
}

TEST(WeaponProbeFailure, NamelessArchiveCannotMakeWeaponFolderLookupAppearComplete) {
  fo4::test::TempDataDir dir;
  const auto archive = write_archive(dir, "Nameless.ba2",
                                     {ba2_fixture::general("meshes\\actors\\foo\\animations\\weapon\\pistol\\idle.hkx", "x")}, false);
  const auto assets = open_assets(dir, {archive});
  fo4::hkx::WeaponSetCache cache;
  for (int attempt = 0; attempt < 2; ++attempt) {
    bool failed = false;
    EXPECT_FALSE(fo4::hkx::resolve_weapon_clip(assets, cache, "actors\\foo", "idle.hkx", &failed));
    EXPECT_TRUE(failed);
    EXPECT_NE(cache.last_probe_reason.find("incomplete"), std::string::npos);
  }
}

// Constraint: detects a check that drops a refused file, calls a file with no graph clean, or stops short without saying so.
TEST(ProjectCheck, ReportsRefusedAndGraphlessBehaviourFilesAndSaysWhenItStops) {
  fo4::test::TempDataDir dir;
  write_foo_project(dir, "Characters\\Foo.hkx", {});
  write_foo_animations(dir, {"A", "B", "C"});
  write_loose_bytes(dir, "Meshes/Actors/Foo/Behaviors/Junk.hkx", {std::byte{1}, std::byte{2}, std::byte{3}});
  write_loose_bytes(dir, "Meshes/Actors/Foo/Behaviors/Rig.hkx", fo4::test::hkx::clip_packfile(true));
  const auto assets = open_assets(dir, {});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/foo.hkx");
  const auto check = fo4::hkx::check_project_behaviors(assets, chain, 10);
  EXPECT_EQ(check.files, 3u);
  EXPECT_EQ(check.read, 2u);
  EXPECT_FALSE(check.truncated);
  const auto level_of = [&](std::string_view file) {
    for (const auto& finding : check.findings) {
      if (finding.file == file) return finding.level;
    }
    return std::string{};
  };
  EXPECT_EQ(level_of("meshes/actors/foo/behaviors/junk.hkx"), "error");
  EXPECT_EQ(level_of("meshes/actors/foo/behaviors/rig.hkx"), "warning");
  EXPECT_NE(level_of("meshes/actors/foo/behaviors/foobehavior.hkx"), "error");
  EXPECT_EQ(find_finding(check, "chain.clip_animation_absent"), nullptr);
  EXPECT_NE(find_finding(check, "file.not_packfile"), nullptr);
  EXPECT_NE(find_finding(check, "graph.absent"), nullptr);

  const auto limited = fo4::hkx::check_project_behaviors(assets, chain, 1);
  EXPECT_EQ(limited.files, 1u);
  EXPECT_TRUE(limited.truncated);
}

// Constraint: detects the check passing a graph whose clip trigger names an event that does not exist, or a clip naming an animation that is not in the project.
TEST(ProjectCheck, ReportsADanglingEventIdAndAClipAnimationThatIsAbsent) {
  fo4::test::TempDataDir dir;
  fo4::test::hkx::BehaviorFixtureOptions options;
  options.trigger_event = 9;
  write_foo_project(dir, "Characters\\Foo.hkx", {{"Animations\\A.hkt", "Animations\\B.hkt"}},
                    fo4::test::hkx::behavior_graph_packfile(options));
  write_foo_animations(dir, {"A", "B"});
  const auto assets = open_assets(dir, {});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/foo.hkx");
  ASSERT_TRUE(chain.problems.empty());
  const auto check = fo4::hkx::check_project_behaviors(assets, chain, 10);
  const auto* event = find_finding(check, "clip.trigger_event_range");
  ASSERT_NE(event, nullptr);
  EXPECT_EQ(event->level, "error");
  const auto* absent = find_finding(check, "chain.clip_animation_absent");
  ASSERT_NE(absent, nullptr);
  EXPECT_EQ(absent->level, "error");
  EXPECT_NE(absent->message.find("Animations\\C.hkt"), std::string::npos);
  EXPECT_EQ(find_finding(check, "chain.clip_animation_undeclared"), nullptr);
  EXPECT_GE(count_errors(check), 2u);
}

// Constraint: detects a clip animation that exists but is missing from the declared list passing as clean, or that warning being raised as an error.
TEST(ProjectCheck, WarnsOnAClipAnimationTheCharacterDoesNotDeclare) {
  fo4::test::TempDataDir dir;
  write_foo_project(dir, "Characters\\Foo.hkx", {{"Animations\\a.hkt", "animations/B"}});
  write_foo_animations(dir, {"A", "B", "C"});
  const auto assets = open_assets(dir, {});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/foo.hkx");
  const auto check = fo4::hkx::check_project_behaviors(assets, chain, 10);
  const auto* undeclared = find_finding(check, "chain.clip_animation_undeclared");
  ASSERT_NE(undeclared, nullptr);
  EXPECT_EQ(undeclared->level, "warning");
  EXPECT_NE(undeclared->message.find("Animations\\C.hkt"), std::string::npos);
  EXPECT_EQ(count_errors(check), 0u);
}

// Constraint: detects a behaviour reference never read, followed only one level, looping on a cycle, or a missing one passing the chain or the check.
TEST(ProjectCheck, FollowsBehaviourReferencesAndReportsAMissingOne) {
  fo4::test::TempDataDir dir;
  const auto graph = [](const char* reference) {
    fo4::test::hkx::BehaviorFixtureOptions options;
    options.reference = reference;
    return fo4::test::hkx::behavior_graph_packfile(options);
  };
  write_foo_project(dir, "Characters\\Foo.hkx", {}, graph("Shared\\Second.hkx"));
  write_foo_animations(dir, {"A", "B", "C"});
  write_loose_bytes(dir, "Meshes/Actors/Foo/Shared/Second.hkx", graph("Shared\\Third.hkx"));
  write_loose_bytes(dir, "Meshes/Actors/Foo/Shared/Third.hkx", graph("Shared\\Gone.hkx"));
  const auto assets = open_assets(dir, {});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/foo.hkx");
  EXPECT_TRUE(has_problem(chain, "Shared\\Gone.hkx, referenced by meshes/actors/foo/shared/third.hkx"));
  const auto check = fo4::hkx::check_project_behaviors(assets, chain, 10);
  EXPECT_EQ(check.files, 3u);
  const auto* gone = find_finding(check, "chain.behavior_reference_absent");
  ASSERT_NE(gone, nullptr);
  EXPECT_EQ(gone->level, "error");
  EXPECT_EQ(gone->file, "meshes/actors/foo/shared/third.hkx");
  EXPECT_NE(gone->message.find("Shared\\Gone.hkx"), std::string::npos);

  write_loose_bytes(dir, "Meshes/Actors/Foo/Shared/Third.hkx", graph("Shared\\Second.hkx"));
  EXPECT_TRUE(fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/foo.hkx").problems.empty());
  const auto cycle = fo4::hkx::check_project_behaviors(assets, chain, 10);
  EXPECT_EQ(cycle.files, 3u);
  EXPECT_EQ(find_finding(cycle, "chain.behavior_reference_absent"), nullptr);
}

// Constraint: detects a behaviour listing that a nameless archive cut short passing as a complete check.
TEST(ProjectCheck, FlagsABehaviourListingThatANamelessArchiveMakesIncomplete) {
  fo4::test::TempDataDir dir;
  write_foo_project(dir, "Characters\\Foo.hkx", {});
  const auto archive = write_archive(dir, "Nameless.ba2",
                                     {ba2_fixture::general("meshes\\actors\\foo\\behaviors\\packed.hkx", "x")}, false);
  const auto assets = open_assets(dir, {archive});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/foo.hkx");
  const auto check = fo4::hkx::check_project_behaviors(assets, chain, 10);
  const auto* incomplete = find_finding(check, "check.listing_incomplete");
  ASSERT_NE(incomplete, nullptr);
  EXPECT_EQ(incomplete->level, "error");
}

namespace {

const fo4::hkx::HkxFileCheck* find_file(const fo4::hkx::HkxProjectCheck& check, std::string_view path) {
  for (const auto& file : check.per_file) {
    if (file.path == path) return &file;
  }
  return nullptr;
}

// Requires a packfile read_packfile accepts; only the data section's header changes, and the file grows by one exports row.
std::vector<std::byte> with_exports_tail(std::vector<std::byte> bytes) {
  fo4::hkx::HkxPackfile parsed;
  EXPECT_EQ(fo4::hkx::read_packfile(bytes, parsed), fo4::hkx::HkxStatus::Ok);
  const auto word = [&bytes](std::size_t at, std::size_t width) {
    std::size_t value = 0;
    for (std::size_t i = 0; i < width; ++i) value |= static_cast<std::size_t>(std::to_integer<unsigned>(bytes[at + i])) << (8 * i);
    return value;
  };
  const std::size_t header = 0x40 + word(0x3E, 2) + parsed.data_section * 0x40;
  const std::size_t mark3 = word(header + 0x18 + 12, 4);
  bytes.insert(bytes.end(), 8, std::byte{0});
  const auto set32 = [&bytes](std::size_t at, std::size_t value) {
    for (std::size_t i = 0; i < 4; ++i) bytes[at + i] = static_cast<std::byte>((value >> (8 * i)) & 0xFFU);
  };
  set32(header + 0x18 + 16, mark3);
  set32(header + 0x18 + 20, mark3 + 8);
  return bytes;
}

}  // namespace

// Constraint: detects a project check that passes a behaviour file whose class signature disagrees with the class table, counts that loss as a graph error, or reports a clean file as lossy.
TEST(ProjectCheck, AClassTheTableDisagreesWithIsARoundTripLossAndACleanFileHasNone) {
  fo4::test::TempDataDir dir;
  fo4::test::hkx::BehaviorFixtureOptions options;
  options.machine_signature = 1234U;
  write_foo_project(dir, "Characters\\Foo.hkx", {}, fo4::test::hkx::behavior_graph_packfile(options));
  write_loose_bytes(dir, "Meshes/Actors/Foo/Behaviors/Clean.hkx", fo4::test::hkx::behavior_graph_packfile());
  write_foo_animations(dir, {"A", "B", "C"});
  ASSERT_EQ(fo4::hkx::repack_check(fo4::test::hkx::behavior_graph_packfile()).verdict, fo4::hkx::HkxRepackVerdict::Equal);
  const auto assets = open_assets(dir, {});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/foo.hkx");
  const auto check = fo4::hkx::check_project_behaviors(assets, chain, 10);
  ASSERT_EQ(check.per_file.size(), 2u);

  const auto* lossy = find_file(check, "meshes/actors/foo/behaviors/foobehavior.hkx");
  ASSERT_NE(lossy, nullptr);
  ASSERT_EQ(lossy->round_trip.size(), 1u);
  EXPECT_EQ(lossy->round_trip[0].kind, "UnsupportedClass");
  EXPECT_NE(lossy->round_trip[0].message.find("hkbStateMachine is signed 0x000004d2 in the file and 0x"), std::string::npos);
  EXPECT_FALSE(lossy->error.empty());
  EXPECT_EQ(lossy->errors, 0u);

  const auto* clean = find_file(check, "meshes/actors/foo/behaviors/clean.hkx");
  ASSERT_NE(clean, nullptr);
  EXPECT_TRUE(clean->round_trip.empty());
  EXPECT_TRUE(clean->error.empty());
  EXPECT_EQ(clean->errors, 0u);

  EXPECT_EQ(fo4::hkx::round_trip_losses(check), 1u);
  EXPECT_EQ(fo4::hkx::files_with_round_trip_losses(check), 1u);
  EXPECT_EQ(fo4::hkx::unreadable_files(check), 1u);
  const auto text = fo4::hkx::describe_project_check(check);
  EXPECT_EQ(text.rfind("1 of 2 behaviour files read: 0 errors, ", 0), 0u) << text;
  EXPECT_NE(text.find(", 1 round-trip issue in 1 file, 1 could not be unpacked"), std::string::npos) << text;
}

// Constraint: detects a repack refusal (unmeasured on vanilla files) being counted as a round-trip loss that flips the verdict, or being dropped without a trace.
TEST(ProjectCheck, ARepackRefusalIsAWarningFindingNotALossOrAGraphError) {
  fo4::test::TempDataDir dir;
  write_foo_project(dir, "Characters\\Foo.hkx", {}, with_exports_tail(fo4::test::hkx::behavior_graph_packfile()));
  write_foo_animations(dir, {"A", "B", "C"});
  const auto assets = open_assets(dir, {});

  const auto chain = fo4::hkx::resolve_project_chain(assets, "meshes/actors/foo/foo.hkx");
  const auto check = fo4::hkx::check_project_behaviors(assets, chain, 10);
  const auto* file = find_file(check, "meshes/actors/foo/behaviors/foobehavior.hkx");
  ASSERT_NE(file, nullptr);
  EXPECT_TRUE(file->round_trip.empty());
  EXPECT_TRUE(file->error.empty());
  EXPECT_EQ(file->errors, 0u);
  EXPECT_EQ(count_errors(check), 0u);
  const auto* refused = find_finding(check, "repack.refused");
  ASSERT_NE(refused, nullptr);
  EXPECT_EQ(refused->level, "warning");
  EXPECT_GE(file->warnings, 1u);
  EXPECT_EQ(fo4::hkx::round_trip_losses(check), 0u);
  EXPECT_EQ(fo4::hkx::describe_project_check(check).find("round-trip"), std::string::npos);
}

// Constraint: detects a report that drops a loss or an unreadable file, lets a spreadsheet run a finding's text, or writes untrusted text into HTML unencoded.
TEST(ProjectCheck, ReportRowsQuoteFormulasEncodeHtmlAndCarryLossesAndUnreadableFiles) {
  using namespace fo4::hkx;
  HkxProjectChain chain;
  chain.root = "meshes/actors/test & project";
  HkxProjectCheck check;
  check.files = 4;
  check.findings = {
      {"meshes/actors/test & project/behaviors", "error", "check.listing_incomplete", "the listing is incomplete"},
      {"meshes/actors/test & project/behaviors/broken & bad.hkx", "error", "file.not_packfile", "could not <parse>"},
      {"meshes/actors/test & project/behaviors/findings.hkx", "error", "clip.trigger_event_range", "=HYPERLINK(\"bad\"), still bad"},
      {"meshes/actors/test & project/behaviors/findings.hkx", "warning", "graph.absent", " +1"},
  };
  HkxFileCheck clean;
  clean.path = "meshes/actors/test & project/behaviors/clean.hkx";
  clean.name = "clean.hkx";
  clean.first_finding = 1;
  HkxFileCheck broken;
  broken.path = check.findings[1].file;
  broken.name = "broken & bad.hkx";
  broken.error = "could not <parse>";
  broken.first_finding = 1;
  broken.finding_count = 1;
  HkxFileCheck noisy;
  noisy.path = check.findings[2].file;
  noisy.name = "findings.hkx";
  noisy.first_finding = 2;
  noisy.finding_count = 2;
  noisy.errors = 1;
  noisy.warnings = 1;
  HkxFileCheck lossy;
  lossy.path = "meshes/actors/test & project/behaviors/unsafe.hkx";
  lossy.name = "unsafe.hkx";
  lossy.first_finding = 4;
  lossy.round_trip.push_back({"UnsupportedClass", "unsupported <class> & value"});
  check.per_file = {clean, broken, noisy, lossy};

  EXPECT_EQ(describe_project_check(check),
            "3 of 4 behaviour files read: 1 error, 1 warning, 1 round-trip issue in 1 file, 1 could not be unpacked");

  const std::string csv = render_project_report(chain, check, HkxReportFormat::Csv);
  EXPECT_EQ(csv.rfind("project,file,path,status,severity,object_id,where,message,blocks_save\n", 0), 0u);
  EXPECT_EQ(csv.find('\r'), std::string::npos);
  EXPECT_NE(csv.find(",unreadable,error,,,could not <parse>,\n"), std::string::npos);
  EXPECT_NE(csv.find(",round-trip-loss,error,,,unsupported <class> & value,true\n"), std::string::npos);
  EXPECT_NE(csv.find(",clean,,,,,\n"), std::string::npos);
  EXPECT_NE(csv.find(",project-finding,error,,check.listing_incomplete,the listing is incomplete,\n"), std::string::npos);
  EXPECT_NE(csv.find("\"'=HYPERLINK(\"\"bad\"\"), still bad\""), std::string::npos);
  EXPECT_NE(csv.find("\"' +1\""), std::string::npos);

  check.truncated = true;
  const std::string html = render_project_report(chain, check, HkxReportFormat::Html);
  EXPECT_EQ(html.rfind("<!doctype html>", 0), 0u);
  EXPECT_NE(html.find("broken &amp; bad.hkx"), std::string::npos);
  EXPECT_NE(html.find("could not &lt;parse&gt;"), std::string::npos);
  EXPECT_NE(html.find("unsupported &lt;class&gt; &amp; value"), std::string::npos);
  EXPECT_NE(html.find("=HYPERLINK(&quot;bad&quot;)"), std::string::npos);
  EXPECT_EQ(html.find("could not <parse>"), std::string::npos);
  EXPECT_NE(html.find("Round-trip issues"), std::string::npos);
  EXPECT_NE(html.find("Stopped at the file limit"), std::string::npos);
}

// Constraint: detects a project with no behaviour file reading as a clean zero, or a plural slipping in for a single issue.
TEST(ProjectCheck, DescribesAnEmptyProjectAndSingularCounts) {
  fo4::hkx::HkxProjectCheck check;
  EXPECT_EQ(fo4::hkx::describe_project_check(check), "no behaviour files were found in this project");
  fo4::hkx::HkxFileCheck file;
  file.errors = 1;
  file.warnings = 1;
  check.per_file.push_back(file);
  EXPECT_EQ(fo4::hkx::describe_project_check(check), "1 of 1 behaviour files read: 1 error, 1 warning");
}

// Constraint: detects a mod archive losing to a base archive, loose Data losing to an archive, or an unreadable archive being dropped without a note, in the shared source helper the chain, check and manifest tools open.
TEST(AnimationSources, AModArchiveBeatsABaseArchiveLooseBeatsBothAndABadArchiveIsNoted) {
  fo4::test::TempDataDir root;
  const std::string inner = "meshes\\animtextdata\\animationfiledata\\10067747564108604006.txt";
  write_loose(root, "ModOrganizer.ini", "selected_profile=Test\ngamePath=" + (root.path() / "Game").string() + "\n");
  write_loose(root, "profiles/Test/modlist.txt", "+Mod\n");
  write_loose(root, "profiles/Test/plugins.txt", "");
  std::filesystem::create_directories(root.path() / "Game" / "Data");
  std::filesystem::create_directories(root.path() / "mods" / "Mod");
  std::filesystem::create_directories(root.path() / "overwrite");
  fo4::archive::Ba2GeneralArchive base;
  base.has_string_table = true;
  base.entries = {ba2_fixture::general(inner, "from base")};
  fo4::archive::write_ba2_general_file(base, root.path() / "Game" / "Data" / "Base.ba2");
  fo4::archive::Ba2GeneralArchive mod;
  mod.has_string_table = true;
  mod.entries = {ba2_fixture::general(inner, "from mod")};
  fo4::archive::write_ba2_general_file(mod, root.path() / "mods" / "Mod" / "Mod.ba2");
  write_loose_bytes(root, "Game/Data/Bad.ba2", {std::byte{1}, std::byte{2}, std::byte{3}});

  fo4::hkx::AnimationSourceRequest request;
  request.mo2_instance = root.path();
  const auto sources = fo4::hkx::open_animation_sources(request);
  const auto manifest = fo4::hkx::read_subgraph_manifest(sources.resolver, k_manifest_id);
  ASSERT_TRUE(manifest.has_value());
  EXPECT_EQ(manifest->text, "from mod");
  EXPECT_EQ(manifest->source, "Mod.ba2");
  bool noted = false;
  for (const auto& note : sources.notes) noted = noted || note.find("Bad.ba2 was skipped") != std::string::npos;
  EXPECT_TRUE(noted);

  write_loose(root, "Game/Data/Meshes/AnimTextData/AnimationFileData/10067747564108604006.txt", "loose base");
  const auto with_loose = fo4::hkx::open_animation_sources(request);
  const auto loose = fo4::hkx::read_subgraph_manifest(with_loose.resolver, k_manifest_id);
  ASSERT_TRUE(loose.has_value());
  EXPECT_EQ(loose->text, "loose base");
  EXPECT_EQ(loose->source, "loose");
}

namespace behavior_edit_symbols {

using namespace fo4::test::hkx;
using fo4::hkx::HkxGraphBinding;
using fo4::hkx::HkxGraphOwnerKind;

TEST(HkxBehaviorEdit, AddsGeneratorNodesAndRemovesUnusedSymbols) {
  const auto bytes = behavior_graph_packfile();
  HkxGraphModel before;
  ASSERT_EQ(decode(bytes, before), HkxStatus::Ok);

  HkxBehaviorEdit add_clip{};
  add_clip.kind = HkxBehaviorEditKind::AddClipNode;
  add_clip.name = "NewClipNode";
  add_clip.secondary_name = "Animations\\Idle.hkx";

  HkxBehaviorEdit add_blender{};
  add_blender.kind = HkxBehaviorEditKind::AddBlenderNode;
  add_blender.name = "NewBlenderNode";

  const EditRun added = run_edits(bytes, {
      add_clip,
      add_blender,
      event_edit(HkxBehaviorEditKind::AddEvent, 0, "TempUnusedEvent"),
      event_edit(HkxBehaviorEditKind::AddVariable, 0, "fTempUnusedVar", 4),
  });
  ASSERT_TRUE(added.report.ok) << added.report.refusal;
  EXPECT_GE(node_named(added.model, "NewClipNode"), 0);
  EXPECT_GE(node_named(added.model, "NewBlenderNode"), 0);
  EXPECT_EQ(added.model.events.size(), before.events.size() + 1U);
  EXPECT_EQ(added.model.variables.size(), before.variables.size() + 1U);

  const auto last_event = static_cast<std::uint32_t>(added.model.events.size() - 1U);
  const auto last_var = static_cast<std::uint32_t>(added.model.variables.size() - 1U);
  const EditRun removed = run_edits(added.out, {
      event_edit(HkxBehaviorEditKind::RemoveEvent, last_event, ""),
      event_edit(HkxBehaviorEditKind::RemoveVariable, last_var, ""),
  });
  ASSERT_TRUE(removed.report.ok) << removed.report.refusal;
  ASSERT_EQ(removed.model.events.size(), before.events.size());
  ASSERT_EQ(removed.model.variables.size(), before.variables.size());
  for (std::size_t i = 0; i < before.events.size(); ++i) EXPECT_EQ(removed.model.events[i].name, before.events[i].name);
  for (std::size_t i = 0; i < before.variables.size(); ++i) EXPECT_EQ(removed.model.variables[i].name, before.variables[i].name);
  const auto added_clip = static_cast<std::size_t>(node_named(removed.model, "NewClipNode"));
  EXPECT_EQ(removed.model.nodes[added_clip].class_name, "hkbClipGenerator");
  EXPECT_EQ(removed.model.nodes[static_cast<std::size_t>(node_named(removed.model, "NewBlenderNode"))].class_name, "hkbBlenderGenerator");
}

// Constraint, regression caught: an added clip must read back with the animation, speed and mode that were asked for and leave every earlier node as it was, since the read-back used to compare only the node count.
TEST(HkxBehaviorEdit, AnAddedClipNodeKeepsItsAnimationSpeedAndMode) {
  const auto bytes = behavior_graph_packfile();
  HkxGraphModel before;
  ASSERT_EQ(decode(bytes, before), HkxStatus::Ok);
  HkxBehaviorEdit add_clip{};
  add_clip.kind = HkxBehaviorEditKind::AddClipNode;
  add_clip.name = "RunClip";
  add_clip.secondary_name = "Animations\\Run.hkx";
  add_clip.real = 2.5f;
  add_clip.flags = 3;
  const EditRun run = run_edits(bytes, {add_clip});
  ASSERT_TRUE(run.report.ok) << run.report.refusal;
  ASSERT_EQ(run.model.nodes.size(), before.nodes.size() + 1U);
  for (std::size_t i = 0; i < before.nodes.size(); ++i) {
    EXPECT_EQ(run.model.nodes[i].name, before.nodes[i].name);
    EXPECT_EQ(run.model.nodes[i].class_name, before.nodes[i].class_name);
  }
  const auto node = static_cast<std::size_t>(node_named(run.model, "RunClip"));
  EXPECT_EQ(node, before.nodes.size());
  ASSERT_EQ(run.model.clips.size(), before.clips.size() + 1U);
  const auto& clip = run.model.clips.back();
  EXPECT_EQ(clip.node, node);
  EXPECT_EQ(clip.animation, "Animations\\Run.hkx");
  EXPECT_FLOAT_EQ(clip.playback_speed, 2.5f);
  EXPECT_EQ(clip.mode, 3);
}

// Constraint, regression caught: removing an event below others must lower every later id the file holds, or a transition fires the neighbouring event and the event table no longer matches.
TEST(HkxBehaviorEdit, RemovingAMiddleEventLowersTheLaterIdsAndKeepsTheEarlierOnes) {
  const EditRun added = run_edits(behavior_graph_packfile(), {event_edit(HkxBehaviorEditKind::AddEvent, 0, "Jump", 5),
                                                              event_edit(HkxBehaviorEditKind::AddEvent, 0, "Dash", 7),
                                                              transition_edit(HkxBehaviorEditKind::AddTransition, 0, 0, row(4, 7))});
  ASSERT_TRUE(added.report.ok) << added.report.refusal;
  ASSERT_EQ(added.model.events.size(), 5U);

  const EditRun removed = run_edits(added.out, {event_edit(HkxBehaviorEditKind::RemoveEvent, 3, "")});
  ASSERT_TRUE(removed.report.ok) << removed.report.refusal;
  ASSERT_EQ(removed.model.events.size(), 4U);
  EXPECT_EQ(removed.model.events[3].name, "Dash");
  EXPECT_EQ(removed.model.events[3].flags, 7U);
  EXPECT_EQ(removed.model.events[2].name, "Wave");
  EXPECT_EQ(removed.model.events[1].name, "Stop");
  EXPECT_EQ(removed.model.events[0].name, "Go");
  for (std::size_t i = 0; i < added.model.transitions.size(); ++i) {
    const auto lowered = [](std::int32_t id) { return id > 3 ? id - 1 : id; };
    EXPECT_EQ(removed.model.transitions[i].event_id, lowered(added.model.transitions[i].event_id));
    EXPECT_EQ(removed.model.transitions[i].trigger_interval.enter_event_id, lowered(added.model.transitions[i].trigger_interval.enter_event_id));
  }
  const auto it = std::find_if(removed.model.transitions.begin(), removed.model.transitions.end(),
                               [](const HkxGraphTransition& t) { return t.priority == 4 && t.flags == 0x0800U; });
  ASSERT_NE(it, removed.model.transitions.end());
  EXPECT_EQ(it->event_id, 3);
  EXPECT_EQ(removed.model.state_machines[0].change_event_id, 2);
  EXPECT_EQ(removed.model.state_machines[0].return_to_previous_event_id, 1);
}

// Constraint, regression caught: a clip trigger names events by id, so removing the event it names must be refused and one below it must lower the trigger's id.
TEST(HkxBehaviorEdit, ARemovedEventIsCheckedAndShiftedInClipTriggers) {
  BehaviorFixtureOptions options;
  options.trigger_event = 3;
  const EditRun refused = run_edits(behavior_graph_packfile(options), {event_edit(HkxBehaviorEditKind::AddEvent, 0, "Spare"),
                                                                      event_edit(HkxBehaviorEditKind::RemoveEvent, 3, "")});
  EXPECT_FALSE(refused.report.ok);
  EXPECT_EQ(refused.report.refused_edit, 1U);
  EXPECT_NE(refused.report.refusal.find("clip trigger"), std::string::npos) << refused.report.refusal;

  options.trigger_event = 4;
  const EditRun shifted = run_edits(behavior_graph_packfile(options), {event_edit(HkxBehaviorEditKind::AddEvent, 0, "Spare"),
                                                                      event_edit(HkxBehaviorEditKind::AddEvent, 0, "Later"),
                                                                      event_edit(HkxBehaviorEditKind::RemoveEvent, 3, "")});
  ASSERT_TRUE(shifted.report.ok) << shifted.report.refusal;
  ASSERT_EQ(shifted.model.events.size(), 4U);
  ASSERT_FALSE(shifted.model.clips[0].triggers.empty());
  EXPECT_EQ(shifted.model.clips[0].triggers[0].event_id, 3);
}

// Constraint, regression caught: an object the model does not decode can hold an event or variable index the editor cannot see, so removing a symbol while one exists must be refused rather than leave it dangling or shifted.
TEST(HkxBehaviorEdit, RemovingASymbolIsRefusedWhileAnUndecodedClassExists) {
  BehaviorFixtureOptions options;
  options.undecoded_modifier = true;
  const auto bytes = behavior_graph_packfile(options);
  const EditRun added = run_edits(bytes, {event_edit(HkxBehaviorEditKind::AddEvent, 0, "Spare"),
                                          event_edit(HkxBehaviorEditKind::AddVariable, 0, "fSpare", 4)});
  ASSERT_TRUE(added.report.ok) << added.report.refusal;

  const EditRun event = run_edits(added.out, {event_edit(HkxBehaviorEditKind::RemoveEvent, 3, "")});
  EXPECT_FALSE(event.report.ok);
  EXPECT_NE(event.report.refusal.find("hkbEventDrivenModifier"), std::string::npos) << event.report.refusal;
  const EditRun variable = run_edits(added.out, {event_edit(HkxBehaviorEditKind::RemoveVariable, 3, "")});
  EXPECT_FALSE(variable.report.ok);
  EXPECT_NE(variable.report.refusal.find("hkbEventDrivenModifier"), std::string::npos) << variable.report.refusal;
}

// Constraint, regression caught: a variable below the removed one must keep its binding and the ones above must be lowered, or a binding drives the neighbouring variable.
TEST(HkxBehaviorEdit, RemovingAMiddleVariableLowersTheLaterBindingIndexes) {
  const EditRun added = run_edits(behavior_graph_packfile(), {event_edit(HkxBehaviorEditKind::AddVariable, 0, "fSpare", 4),
                                                              event_edit(HkxBehaviorEditKind::AddVariable, 0, "fLast", 4),
                                                              binding_row_edit(HkxBehaviorEditKind::AddBinding, 2, 4, kBlenderOwner, "minCyclicBlendParameter")});
  ASSERT_TRUE(added.report.ok) << added.report.refusal;
  ASSERT_EQ(added.model.variables.size(), 5U);

  const EditRun removed = run_edits(added.out, {event_edit(HkxBehaviorEditKind::RemoveVariable, 3, "")});
  ASSERT_TRUE(removed.report.ok) << removed.report.refusal;
  ASSERT_EQ(removed.model.variables.size(), 4U);
  EXPECT_EQ(removed.model.variables[3].name, "fLast");
  EXPECT_EQ(removed.model.variables[2].name, "vLook");
  EXPECT_EQ(removed.model.variables[1].name, "fSpeed");
  EXPECT_EQ(removed.model.variables[0].name, "bFlag");
  const auto it = std::find_if(removed.model.bindings.begin(), removed.model.bindings.end(), [](const HkxGraphBinding& b) {
    return b.member_path == "minCyclicBlendParameter" && b.owner_index == 2 && b.owner_kind == HkxGraphOwnerKind::Blender;
  });
  ASSERT_NE(it, removed.model.bindings.end());
  EXPECT_EQ(it->variable_index, 3);
}

// Constraint, regression caught: an orphan transition array or binding set is not in the decoded model, but the editor lowers its ids, so it must also be checked, or removing the symbol it names leaves a dangling id.
TEST(HkxBehaviorEdit, ASymbolHeldOnlyByAnOrphanArrayIsRefusedAndOneBelowItIsLowered) {
  BehaviorFixtureOptions options;
  options.orphan_event = 3;
  options.orphan_variable = 3;
  const EditRun added = run_edits(behavior_graph_packfile(options), {event_edit(HkxBehaviorEditKind::AddEvent, 0, "Spare"),
                                                                      event_edit(HkxBehaviorEditKind::AddVariable, 0, "fSpare", 4)});
  ASSERT_TRUE(added.report.ok) << added.report.refusal;
  const EditRun event = run_edits(added.out, {event_edit(HkxBehaviorEditKind::RemoveEvent, 3, "")});
  EXPECT_FALSE(event.report.ok);
  EXPECT_NE(event.report.refusal.find("still referenced by a transition"), std::string::npos) << event.report.refusal;
  const EditRun variable = run_edits(added.out, {event_edit(HkxBehaviorEditKind::RemoveVariable, 3, "")});
  EXPECT_FALSE(variable.report.ok);
  EXPECT_NE(variable.report.refusal.find("still referenced by a binding"), std::string::npos) << variable.report.refusal;

  options.orphan_variable = 4;
  const EditRun two = run_edits(behavior_graph_packfile(options), {event_edit(HkxBehaviorEditKind::AddVariable, 0, "fSpare", 4),
                                                                    event_edit(HkxBehaviorEditKind::AddVariable, 0, "fLast", 4)});
  ASSERT_TRUE(two.report.ok) << two.report.refusal;
  ASSERT_EQ(two.model.object_variable_slots.size(), 1U);
  EXPECT_EQ(two.model.object_variable_slots[0].value, 4);
  const EditRun removed = run_edits(two.out, {event_edit(HkxBehaviorEditKind::RemoveVariable, 3, "")});
  ASSERT_TRUE(removed.report.ok) << removed.report.refusal;
  ASSERT_EQ(removed.model.object_variable_slots.size(), 1U);
  EXPECT_EQ(removed.model.object_variable_slots[0].value, 3);
}

TEST(HkxBehaviorEdit, AddsSelectorAndModifierNodesFromTheirTemplates) {
  const auto bytes = generator_graph_packfile();
  HkxGraphModel before;
  ASSERT_EQ(decode(bytes, before), HkxStatus::Ok);
  HkxBehaviorEdit add_selector{};
  add_selector.kind = HkxBehaviorEditKind::AddSelectorNode;
  add_selector.name = "NewSelector";
  HkxBehaviorEdit add_modifier{};
  add_modifier.kind = HkxBehaviorEditKind::AddModifierNode;
  add_modifier.name = "NewModifier";
  const EditRun run = run_edits(bytes, {add_selector, add_modifier});
  ASSERT_TRUE(run.report.ok) << run.report.refusal;
  EXPECT_EQ(run.model.nodes.size(), before.nodes.size() + 2U);
  const auto selector = node_named(run.model, "NewSelector");
  const auto modifier = node_named(run.model, "NewModifier");
  ASSERT_GE(selector, 0);
  ASSERT_GE(modifier, 0);
  EXPECT_EQ(run.model.nodes[static_cast<std::size_t>(selector)].class_name, "hkbManualSelectorGenerator");
  EXPECT_EQ(run.model.nodes[static_cast<std::size_t>(modifier)].class_name, "hkbModifierGenerator");
}

}
