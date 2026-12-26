#include "env_node_fixture.hpp"
#include "fo4/archive/ba2.hpp"
#include "fo4/c_api_lod.h"
#include "fo4/lod/generate_support.hpp"
#include "fo4/lod/object_atlas.hpp"
#include "lod_object_fixture.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <filesystem>
#include <fstream>
#include <future>
#include <stdexcept>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace {

using namespace fo4::test::envnode::capi_lod;

std::vector<std::byte> bytes_from(std::string_view text) {
  std::vector<std::byte> out;
  out.reserve(text.size());
  for (const char ch : text) {
    out.push_back(static_cast<std::byte>(static_cast<unsigned char>(ch)));
  }
  return out;
}

}  // namespace

// Detects (invariant): overlapping apply locks blocking instead of failing fast or failing to clear stale world ledger rows.
TEST(LodStageGuards, StageLockRefusesConcurrentApplyAndInvalidatesLedger) {
  const Fixture fixture;
  std::promise<void> acquired;
  std::promise<void> release;
  auto acquired_future = acquired.get_future();
  auto release_future = release.get_future();

  std::thread holder([&] {
    fo4::lod::ScopedObjectStageLock held{fixture.root, "TestWorld", true};
    acquired.set_value();
    release_future.wait();
  });

  acquired_future.wait();

  EXPECT_THROW(
      {
        fo4::lod::ScopedObjectStageLock overlapping(fixture.root, "TestWorld", true);
        (void)overlapping;
      },
      std::runtime_error);

  release.set_value();
  holder.join();

  fo4::lod::ScopedObjectStageLock sequential{fixture.root, "TestWorld", true};
  (void)sequential;

  fo4::lod::LodLedger ledger;
  ledger.hashes[fo4::lod::object_atlas_content_ledger_key("TestWorld")] = 1ULL;
  ledger.hashes[fo4::lod::object_atlas_layout_ledger_key("TestWorld")] = 2ULL;
  ledger.hashes[fo4::lod::object_atlas_ledger_key("TestWorld", fo4::lod::ObjectAtlasMap::diffuse)] = 3ULL;
  ledger.hashes["TestWorld|object|4|0|0"] = 4ULL;
  ledger.hashes["empty:TestWorld|object|8|0|0"] = 5ULL;
  ledger.hashes["OtherWorld|object|4|0|0"] = 42ULL;

  fo4::lod::invalidate_world_ledger_entries(ledger, "TestWorld");
  EXPECT_EQ(ledger.hashes.size(), 1u);
  EXPECT_EQ(ledger.hashes["OtherWorld|object|4|0|0"], 42ULL);
  fo4::lod::LodLedger partial_ledger;
  partial_ledger.hashes[fo4::lod::object_atlas_content_ledger_key("TestWorld")] = 1ULL;
  partial_ledger.hashes["TestWorld|terrain|4|0|0"] = 2ULL;
  partial_ledger.hashes["TestWorld|terrain|8|0|0"] = 3ULL;
  partial_ledger.hashes["TestWorld|object|4|0|0"] = 4ULL;
  fo4::lod::invalidate_world_ledger_entries(partial_ledger, "TestWorld", 4, 4, false);
  EXPECT_EQ(partial_ledger.hashes.count("TestWorld|terrain|4|0|0"), 0u);
  EXPECT_EQ(partial_ledger.hashes["TestWorld|terrain|8|0|0"], 3ULL);
  EXPECT_EQ(partial_ledger.hashes["TestWorld|object|4|0|0"], 4ULL);
  EXPECT_EQ(partial_ledger.hashes[fo4::lod::object_atlas_content_ledger_key("TestWorld")], 1ULL);
}

// Detects (invariant): nested apply lock on the same thread not being rejected.
TEST(LodStageGuards, StageLockRefusesNestedAcquireOnSameThread) {
  const Fixture fixture;
  {
    fo4::lod::ScopedObjectStageLock outer{fixture.root, "TestWorld", true};

    EXPECT_THROW(
        {
          fo4::lod::ScopedObjectStageLock nested(fixture.root, "TestWorld", true);
          (void)nested;
        },
        std::runtime_error);

    EXPECT_THROW(
        {
          fo4::lod::ScopedObjectStageLock other_world(fixture.root, "OtherWorld", true);
          (void)other_world;
        },
        std::runtime_error);

    fo4::lod::ScopedObjectStageLock inactive{fixture.root, "TestWorld", false};
    (void)inactive;
  }

  fo4::lod::ScopedObjectStageLock sequential_other{fixture.root, "OtherWorld", true};
  (void)sequential_other;
}

// Detects (invariant): an archive-only BTO left unshadowed when changing the world atlas layout.
TEST(LodStageGuards, RefusesAtlasRelayoutWhenArchiveOnlyBtoExists) {
  const Fixture fixture;
  object_lod_prepare(fixture);

  fo4::archive::Ba2GeneralArchive archive;
  archive.has_string_table = true;
  fo4::archive::Ba2GeneralEntry entry;
  entry.path = "Meshes\\Terrain\\TestWorld\\Objects\\TestWorld.4.99.99.bto";
  fo4::archive::Ba2GeneralChunk chunk;
  chunk.data = bytes_from("archived-bto-placeholder");
  chunk.decompressed_size = static_cast<std::uint32_t>(chunk.data.size());
  entry.chunks.push_back(std::move(chunk));
  archive.entries.push_back(std::move(entry));
  const auto ba2_path = fixture.root / "Test - Main.ba2";
  fo4::archive::write_ba2_general_file(archive, ba2_path);

  radicle_lod* lod = nullptr;
  ASSERT_EQ(
      radicle_lod_open(fixture.plugin_paths.c_str(), fixture.data_dir.c_str(), ba2_path.string().c_str(), &lod),
      RADICLE_STATUS_OK);
  uint8_t* report = nullptr;
  size_t report_size = 0;
  uint8_t* ledger = nullptr;
  size_t ledger_size = 0;
  ASSERT_EQ(radicle_lod_generate_json(lod, "", 1, &report, &report_size, &ledger, &ledger_size), RADICLE_STATUS_OK);
  const auto report_text = text_of(report, report_size);
  release(report);
  release(ledger);
  radicle_lod_destroy(lod);

  EXPECT_NE(report_text.find("\"status\":\"failed\""), std::string::npos) << report_text;
  EXPECT_NE(report_text.find("changing the world atlas layout would leave an archived BTO with an older atlas layout"),
            std::string::npos)
      << report_text;
}

// Detects (invariant): case-variant object LOD directory aliases missed when scanning on-disk BTOs.
TEST(LodStageGuards, ExistingObjectTilesScanMatchesLowercaseDirectoryAliases) {
  const Fixture fixture;
  const auto alias_dir = fixture.root / "meshes" / "terrain" / "testworld" / "objects";
  std::filesystem::create_directories(alias_dir);
  const auto bto_path = alias_dir / "testworld.4.12.-8.bto";
  std::ofstream out(bto_path, std::ios::binary);
  out << "bto-placeholder";
  out.close();

  std::vector<fo4::lod::ExistingObjectTile> found;
  std::string error;
  ASSERT_TRUE(fo4::lod::existing_object_tiles_on_disk(fixture.root, "TestWorld", 4, found, error)) << error;
  ASSERT_EQ(found.size(), 1u);
  EXPECT_EQ(found[0].tile.x, 12);
  EXPECT_EQ(found[0].tile.y, -8);
  EXPECT_EQ(found[0].path, bto_path);
}

// Detects (invariant): nameless BA2 archive making listing incomplete must refuse atlas relayout.
TEST(LodStageGuards, RefusesAtlasRelayoutWhenNamelessArchiveMakesListingIncomplete) {
  const Fixture fixture;
  object_lod_prepare(fixture);

  fo4::archive::Ba2GeneralArchive archive;
  archive.has_string_table = false;
  fo4::archive::Ba2GeneralEntry entry;
  entry.path = "Meshes\\Terrain\\TestWorld\\Objects\\TestWorld.4.99.99.bto";
  fo4::archive::Ba2GeneralChunk chunk;
  chunk.data = bytes_from("nameless-archive-entry");
  chunk.decompressed_size = static_cast<std::uint32_t>(chunk.data.size());
  entry.chunks.push_back(std::move(chunk));
  archive.entries.push_back(std::move(entry));
  const auto ba2_path = fixture.root / "Test - Nameless.ba2";
  fo4::archive::write_ba2_general_file(archive, ba2_path);

  radicle_lod* lod = nullptr;
  ASSERT_EQ(
      radicle_lod_open(fixture.plugin_paths.c_str(), fixture.data_dir.c_str(), ba2_path.string().c_str(), &lod),
      RADICLE_STATUS_OK);
  uint8_t* report = nullptr;
  size_t report_size = 0;
  uint8_t* ledger = nullptr;
  size_t ledger_size = 0;
  ASSERT_EQ(radicle_lod_generate_json(lod, "", 1, &report, &report_size, &ledger, &ledger_size), RADICLE_STATUS_OK);
  const auto report_text = text_of(report, report_size);
  release(report);
  release(ledger);
  radicle_lod_destroy(lod);

  EXPECT_NE(report_text.find("\"status\":\"failed\""), std::string::npos) << report_text;
  EXPECT_NE(report_text.find("changing the world atlas layout would leave an archived BTO with an older atlas layout"),
            std::string::npos)
      << report_text;
}

// Detects (invariant): a listing error at atlas publish discarding the report and ledger of terrain already written.
TEST(LodStageGuards, UnreadableObjectFolderFailsThePublishButKeepsTheReportAndLedger) {
#ifdef _WIN32
  GTEST_SKIP() << "folder permission bits are POSIX only";
#else
  const Fixture fixture;
  object_lod_prepare(fixture);
  const auto objects = fixture.root / "Meshes" / "Terrain" / "TestWorld" / "Objects";
  const auto locked = objects / "locked";
  std::filesystem::create_directories(locked);

  radicle_lod* lod = nullptr;
  ASSERT_EQ(radicle_lod_open(fixture.plugin_paths.c_str(), fixture.data_dir.c_str(), "", &lod), RADICLE_STATUS_OK);
  std::filesystem::permissions(locked, std::filesystem::perms::none);
  std::error_code probe;
  const std::filesystem::directory_iterator probe_it(locked, probe);
  if (!probe) {
    std::filesystem::permissions(locked, std::filesystem::perms::owner_all);
    radicle_lod_destroy(lod);
    GTEST_SKIP() << "running with rights that ignore folder permissions";
  }
  uint8_t* report = nullptr;
  size_t report_size = 0;
  uint8_t* ledger = nullptr;
  size_t ledger_size = 0;
  const auto status = radicle_lod_generate_json(lod, "", 1, &report, &report_size, &ledger, &ledger_size);
  std::filesystem::permissions(locked, std::filesystem::perms::owner_all);
  const auto report_text = text_of(report, report_size);
  const auto ledger_text = text_of(ledger, ledger_size);
  release(report);
  release(ledger);
  radicle_lod_destroy(lod);

  ASSERT_EQ(status, RADICLE_STATUS_OK);
  EXPECT_NE(report_text.find("asset directory is unreadable"), std::string::npos) << report_text;
  EXPECT_NE(ledger_text.find("testworld|terrain|"), std::string::npos) << ledger_text;
  EXPECT_EQ(ledger_text.find("testworld|object|"), std::string::npos) << ledger_text;
  for (const auto& left : std::filesystem::directory_iterator(objects)) {
    EXPECT_EQ(left.path(), locked);
  }
#endif
}

// Detects (invariant): a busy apply rejected before writing LODSettings or any other output files.
TEST(LodStageGuards, BusyApplyRejectsBeforeWritingAnyOutput) {
  const Fixture fixture;
  object_lod_prepare(fixture);
  const auto lod_settings_dir = std::filesystem::path(fixture.data_dir) / "LODSettings";
  const auto terrain_dir = std::filesystem::path(fixture.data_dir) / "Meshes" / "Terrain";
  std::filesystem::remove_all(lod_settings_dir);
  std::filesystem::remove_all(terrain_dir);
  ASSERT_FALSE(std::filesystem::exists(lod_settings_dir));
  ASSERT_FALSE(std::filesystem::exists(terrain_dir));

  radicle_lod* lod = nullptr;
  ASSERT_EQ(radicle_lod_open(fixture.plugin_paths.c_str(), fixture.data_dir.c_str(), "", &lod), RADICLE_STATUS_OK);

  std::promise<void> acquired;
  std::promise<void> release_lock;
  auto acquired_future = acquired.get_future();
  auto release_future = release_lock.get_future();

  std::thread holder([&] {
    fo4::lod::ScopedObjectStageLock held{fixture.data_dir, "TestWorld", true};
    acquired.set_value();
    release_future.wait();
  });
  acquired_future.wait();

  uint8_t* report = nullptr;
  size_t report_size = 0;
  uint8_t* ledger = nullptr;
  size_t ledger_size = 0;
  const auto status = radicle_lod_generate_json(lod, "", 1, &report, &report_size, &ledger, &ledger_size);
  EXPECT_NE(status, RADICLE_STATUS_OK);
  EXPECT_EQ(report, nullptr);
  EXPECT_EQ(ledger, nullptr);
  EXPECT_FALSE(std::filesystem::exists(lod_settings_dir));
  EXPECT_FALSE(std::filesystem::exists(terrain_dir));

  release_lock.set_value();
  holder.join();
  radicle_lod_destroy(lod);
}
