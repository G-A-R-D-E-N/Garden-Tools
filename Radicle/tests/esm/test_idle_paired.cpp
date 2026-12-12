#include "fo4/c_api_behavior.h"
#include "fo4/c_api_env.h"
#include "fo4/environment/behavior.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <string>
#include <utility>
#include <vector>

namespace {

using Sub = std::pair<std::string, std::vector<std::byte>>;
struct Rec {
  std::string signature;
  std::uint32_t id;
  std::vector<Sub> subs;
};

std::vector<std::byte> words(std::initializer_list<std::uint32_t> values) {
  fo4::test::ByteWriter b;
  for (const auto value : values) b.u32(value);
  return b.bytes;
}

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
    root = std::filesystem::temp_directory_path() /
           ("radicle_idle_paired_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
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
      {"IDLE",
       0x800,
       {{"ANAM", words({0x810, 0x811})},
        {"DATA", {std::byte{1}, std::byte{2}, std::byte{0x0C}, std::byte{3}, std::byte{0x10}, std::byte{0x00}}},
        {"DNAM", text("Actors\\Character\\Behaviors\\0_Master.hkx")},
        {"ENAM", text("pa_KillMove1HMDecap")},
        {"GNAM", text("Actors\\Character\\Animations\\Paired\\KillMove_1HM.hkx")},
        {"CTDA", condition(14, 3)}}},
      {"IDLE",
       0x801,
       {{"ANAM", words({0x810, 0})},
        {"DATA", {std::byte{0}, std::byte{0}, std::byte{0x00}, std::byte{1}, std::byte{0}, std::byte{0}}},
        {"DNAM", text("Actors\\Character\\Behaviors\\0_Master.hkx")},
        {"ENAM", text("IdleSalute")},
        {"CTDA", condition(14, 0)}}},
      {"IDLE",
       0x802,
       {{"ANAM", words({0, 0})},
        {"DATA", {std::byte{0}, std::byte{0}, std::byte{0x03}, std::byte{0}, std::byte{0}, std::byte{0}}}}},
  });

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
  write({{"IDLE",
          0x800,
          {{"ANAM", words({0x820, 0x821})},
           {"DATA", {std::byte{1}, std::byte{1}, std::byte{0x04}, std::byte{2}, std::byte{0x20}, std::byte{0x00}}},
           {"DNAM", text("Actors\\Character\\Behaviors\\0_Master.hkx")},
           {"ENAM", text("pa_PairedHug")},
           {"GNAM", text("Actors\\Character\\Animations\\Paired\\PairedHug.hkx")},
           {"CTDA", condition(14, 1)}}}});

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
