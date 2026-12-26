#include "esm_test_helpers.hpp"
#include "fo4/c_api_perk.h"
#include "npc_visual_fixture.hpp"

#include <chrono>
#include <filesystem>
#include <functional>
#include <fstream>

namespace sec_test_perk_env_effects {
using npc_visual_fixture::Bytes;
using npc_visual_fixture::Rec;
using npc_visual_fixture::Subs;
using npc_visual_fixture::build;
using npc_visual_fixture::zstr;

constexpr std::uint32_t k_quest = 0x810;
constexpr std::uint32_t k_perk = 0x830;
constexpr std::uint32_t k_patch_spell = 0x820;
constexpr std::uint32_t k_malformed_perk = 0x832;

Bytes bytes_of(const std::function<void(fo4::test::ByteWriter&)>& fill) {
  fo4::test::ByteWriter out;
  fill(out);
  return out.bytes;
}

Subs perk_header() { return {{"EDID", zstr("EnvPerk")}, {"DATA", bytes_of([](auto& w) { w.u8(0); w.u8(0); w.u8(1); w.u8(1); w.u8(0); })}}; }

class PerkEnvEffects : public ::testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() / ("radicle_perk_env_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);

    auto base_perk = perk_header();
    base_perk.push_back({"PRKE", bytes_of([](auto& w) { w.u8(2); w.u8(1); w.u8(3); })});
    base_perk.push_back({"DATA", bytes_of([](auto& w) { w.u8(0x26); w.u8(1); w.u8(0); })});
    base_perk.push_back({"EPFT", bytes_of([](auto& w) { w.u8(1); })});
    base_perk.push_back({"EPFD", bytes_of([](auto& w) { w.f32(2.5f); })});
    base_perk.push_back({"PRKF", {}});
    const auto base = build({}, 0x1, {Rec{"QUST", k_quest, {{"EDID", zstr("EnvQuest")}}}, Rec{"PERK", k_perk, base_perk}});

    // Constraint: the override stores the master's quest as 0x00xxxxxx and its own spell as 0x01xxxxxx, so both only resolve through the load order.
    auto patch_perk = perk_header();
    patch_perk.push_back({"PRKE", bytes_of([](auto& w) { w.u8(0); w.u8(1); w.u8(0); })});
    patch_perk.push_back({"DATA", bytes_of([](auto& w) { w.u32(k_quest); w.u16(42); })});
    patch_perk.push_back({"PRKF", {}});
    patch_perk.push_back({"PRKE", bytes_of([](auto& w) { w.u8(1); w.u8(1); w.u8(0); })});
    patch_perk.push_back({"DATA", bytes_of([](auto& w) { w.u32(0x01000000u | k_patch_spell); })});
    patch_perk.push_back({"PRKF", {}});
    const auto patch = build({"Base.esm"}, 0, {Rec{"SPEL", 0x01000000u | k_patch_spell, {{"EDID", zstr("EnvSpell")}}}, Rec{"PERK", k_perk, patch_perk}});

    const auto base_path = write("Base.esm", base);
    const auto patch_path = write("Patch.esp", patch);
    const char* paths[] = {base_path.c_str(), patch_path.c_str()};
    ASSERT_EQ(radicle_env_load(paths, 2, &env_), RADICLE_STATUS_OK);
  }
  void TearDown() override {
    radicle_env_destroy(env_);
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }
  std::string write(const char* name, const Bytes& bytes) {
    const auto path = (root_ / name).string();
    std::ofstream stream(path, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    return path;
  }
  std::filesystem::path root_;
  radicle_env* env_ = nullptr;
};

TEST_F(PerkEnvEffects, ReadsTheWinningOverrideAndResolvesKeysThroughTheLoadOrder) {
  radicle_perk_effect* effects = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_env_perk_effects(env_, radicle_form_key{"Base.esm", k_perk}, &effects, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 2u);
  EXPECT_EQ(effects[0].type, 0);
  EXPECT_STREQ(effects[0].quest.plugin, "Base.esm");
  EXPECT_EQ(effects[0].quest.local_id, k_quest);
  EXPECT_EQ(effects[0].quest_stage, 42);
  EXPECT_EQ(effects[1].type, 1);
  EXPECT_STREQ(effects[1].ability.plugin, "Patch.esp");
  EXPECT_EQ(effects[1].ability.local_id, k_patch_spell);
  radicle_perk_effects_free(effects);
}

TEST_F(PerkEnvEffects, RefusesMissingNonPerkAndEmptyArguments) {
  radicle_perk_effect* effects = nullptr;
  std::size_t count = 0;
  EXPECT_EQ(radicle_env_perk_effects(env_, radicle_form_key{"Base.esm", 0xDEAD}, &effects, &count), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_env_perk_effects(env_, radicle_form_key{"Base.esm", k_quest}, &effects, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_env_perk_effects(nullptr, radicle_form_key{"Base.esm", k_perk}, &effects, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(effects, nullptr);
  EXPECT_EQ(count, 0u);
}

TEST_F(PerkEnvEffects, MalformedConditionListIsAParseError) {
  auto malformed = perk_header();
  malformed.push_back({"PRKE", bytes_of([](auto& w) { w.u8(0); w.u8(1); w.u8(0); })});
  malformed.push_back({"DATA", bytes_of([](auto& w) { w.u32(k_quest); w.u16(42); })});
  malformed.push_back({"PRKC", bytes_of([](auto& w) { w.u8(0); })});
  malformed.push_back({"CTDA", bytes_of([](auto& w) { for (int i = 0; i < 31; ++i) w.u8(0); })});
  malformed.push_back({"PRKF", {}});
  const auto bad_path = write("Bad.esm", build({}, 0x1, {Rec{"PERK", k_malformed_perk, malformed}}));
  const char* paths[] = {bad_path.c_str()};
  radicle_env* bad_env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &bad_env), RADICLE_STATUS_OK);
  radicle_perk_effect* effects = nullptr;
  std::size_t count = 0;
  EXPECT_EQ(radicle_env_perk_effects(bad_env, radicle_form_key{"Bad.esm", k_malformed_perk}, &effects, &count), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(effects, nullptr);
  EXPECT_EQ(count, 0u);
  radicle_env_destroy(bad_env);
}
}  // namespace sec_test_perk_env_effects
