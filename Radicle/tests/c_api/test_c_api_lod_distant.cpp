#include "fo4/c_api_lod.h"

#include "env_node_fixture.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <filesystem>
#include <string>

using namespace fo4::test::envnode;
using namespace fo4::test::envnode::capi_lod;

namespace {

class CApiDistantLand : public ::testing::Test {
protected:
  void SetUp() override {
    const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_distant_land_" + std::to_string(stamp));
    write_bytes(root_ / "World.esm", plugin_bytes());
    const auto path = (root_ / "World.esm").string();
    const char* paths[] = {path.c_str()};
    ASSERT_EQ(radicle_env_load(paths, 1, &env_), RADICLE_STATUS_OK) << radicle_last_error();
  }

  void TearDown() override {
    radicle_env_destroy(env_);
    std::error_code ignored;
    std::filesystem::remove_all(root_, ignored);
  }

  std::filesystem::path root_;
  radicle_env* env_{nullptr};
};

}  // namespace

TEST_F(CApiDistantLand, SamplesTheLandOfATile) {
  radicle_distant_land* tile = nullptr;
  ASSERT_EQ(radicle_env_distant_land(env_, {"World.esm", 0x800}, 4, 0, 0, &tile), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(tile->land_cells, 1u);
  EXPECT_EQ(tile->side, 17);
  EXPECT_EQ(tile->height_count, 17u * 17u);
  EXPECT_EQ(tile->color_count, 17u * 17u * 3u);
  EXPECT_NE(tile->texture, nullptr);
  radicle_distant_land_free(tile);
}

TEST_F(CApiDistantLand, AnEmptyTileHasNoSamples) {
  radicle_distant_land* tile = nullptr;
  ASSERT_EQ(radicle_env_distant_land(env_, {"World.esm", 0x800}, 4, 400, 400, &tile), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(tile->land_cells, 0u);
  EXPECT_EQ(tile->side, 0);
  EXPECT_EQ(tile->heights, nullptr);
  radicle_distant_land_free(tile);
}

TEST_F(CApiDistantLand, RejectsABadLevelAndAnUnknownWorld) {
  radicle_distant_land* tile = nullptr;
  EXPECT_EQ(radicle_env_distant_land(env_, {"World.esm", 0x800}, 5, 0, 0, &tile), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_distant_land(env_, {"World.esm", 0x8EE}, 4, 0, 0, &tile), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(tile, nullptr);
}
