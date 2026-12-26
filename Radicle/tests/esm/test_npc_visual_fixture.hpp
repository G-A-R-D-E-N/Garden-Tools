#pragma once
#include "esm_test_helpers.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_npc_visual.h"
#include "npc_visual_fixture.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>

namespace test_npc_visual_shared {

using EnvPtr = std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)>;
using VisualPtr = std::unique_ptr<radicle_npc_visual, decltype(&radicle_npc_visual_free)>;

class NpcVisualCApi : public ::testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() / ("radicle_npc_visual_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    path_ = (root_ / "Base.esm").string();
    const auto bytes = npc_visual_fixture::build({}, 0x1, npc_visual_fixture::base_records());
    std::ofstream stream(path_, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    stream.close();
    const char* paths[] = {path_.c_str()};
    radicle_env* env = nullptr;
    ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);
    env_.reset(env);
  }
  void TearDown() override {
    env_.reset();
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }
  const radicle_record* winner(std::uint32_t local) {
    const radicle_record* record = nullptr;
    EXPECT_EQ(radicle_env_winner(env_.get(), radicle_form_key{"Base.esm", local}, &record), RADICLE_STATUS_OK);
    return record;
  }
  std::filesystem::path root_;
  std::string path_;
  EnvPtr env_{nullptr, radicle_env_destroy};
};

}  // namespace test_npc_visual_shared
