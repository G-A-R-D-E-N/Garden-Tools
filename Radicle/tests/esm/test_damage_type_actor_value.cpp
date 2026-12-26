#include "esm_test_helpers.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_effect_records.h"
#include "fo4/c_api_env.h"
#include "fo4/environment/environment.hpp"
#include "fo4/forms/typed_rpg.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>

namespace sec_test_damage_type_actor_value {
namespace {
constexpr const char* k_base_name = "Fallout4.esm";
constexpr const char* k_mod_name = "DamageTypeMod.esp";

void write_zstring_sub(fo4::test::ByteWriter& out, std::string_view sig, std::string_view text) {
  fo4::test::ByteWriter w;
  w.raw(text);
  w.u8(0u);
  fo4::test::write_subrecord(out, sig, w.bytes);
}

void write_named_avif(fo4::test::ByteWriter& out, std::uint32_t form_id, std::string_view edid) {
  const auto rec = fo4::test::begin_record(out, "AVIF", 0, form_id, 131);
  write_zstring_sub(out, "EDID", edid);
  fo4::test::end_record(out, rec);
}

void write_damage_type(fo4::test::ByteWriter& out, std::uint32_t form_id, std::uint16_t form_version,
                       std::string_view edid, const std::vector<std::uint32_t>& dnam_words) {
  const auto rec = fo4::test::begin_record(out, "DMGT", 0, form_id, form_version);
  write_zstring_sub(out, "EDID", edid);
  fo4::test::ByteWriter w;
  for (const auto word : dnam_words) w.u32(word);
  fo4::test::write_subrecord(out, "DNAM", w.bytes);
  fo4::test::end_record(out, rec);
}

std::vector<std::byte> build_base_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x1000, 1.0F, 0x1u, 131);
  {
    const auto grp = fo4::test::begin_group(out, "AVIF", 0);
    write_named_avif(out, 0x2E3, "DamageResist");
    write_named_avif(out, 0x2E4, "PoisonResist");
    write_named_avif(out, 0x2E9, "RadResistIngestion");
    write_named_avif(out, 0x2EB, "EnergyResist");
    write_named_avif(out, 0x2EC, "FireResist");
    fo4::test::end_group(out, grp);
  }
  {
    const auto grp = fo4::test::begin_group(out, "DMGT", 0);
    write_damage_type(out, 0x60A87, 63, "dtPhysical", {39u, 0u});
    write_damage_type(out, 0x60A81, 63, "dtEnergy", {47u});
    write_damage_type(out, 0x60A86, 129, "dtRadiationIngestion", {0x2E9u, 0x92C2u});
    write_damage_type(out, 0x60A88, 71, "dtNoActorValue", {3u});
    write_damage_type(out, 0x60A8E, 71, "dtDeletedActorValue", {48u});
    write_damage_type(out, 0x60A89, 71, "dtHugeIndex", {0xFFFFFFFFu});
    write_damage_type(out, 0x60A8A, 129, "dtNullLink", {0u, 0u});
    write_damage_type(out, 0x60A8B, 129, "dtShortLink", {0x2E9u});
    write_damage_type(out, 0x60A8F, 129, "dtMissingLink", {0x123u, 0u});
    write_damage_type(out, 0x60A90, 129, "dtDeletedLink", {0x2ECu, 0u});
    write_damage_type(out, 0x60A91, 129, "dtNonAvifLink", {0x60A87u, 0u});
    {
      const auto rec = fo4::test::begin_record(out, "DMGT", 0, 0x60A8C, 129);
      write_zstring_sub(out, "EDID", "dtNoData");
      fo4::test::end_record(out, rec);
    }
    {
      const auto rec = fo4::test::begin_record(out, "DMGT", 0, 0x60A8D, 71);
      write_zstring_sub(out, "EDID", "dtShortIndex");
      fo4::test::ByteWriter w;
      w.u16(7u);
      fo4::test::write_subrecord(out, "DNAM", w.bytes);
      fo4::test::end_record(out, rec);
    }
    fo4::test::end_group(out, grp);
  }
  return out.bytes;
}

std::vector<std::byte> build_mod_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {k_base_name}, 0, 0x1000, 1.0F, 0, 131);
  const auto avifs = fo4::test::begin_group(out, "AVIF", 0);
  fo4::test::end_record(out, fo4::test::begin_record(out, "AVIF", 0x20u, 0x2EC, 131));
  fo4::test::end_group(out, avifs);
  const auto grp = fo4::test::begin_group(out, "DMGT", 0);
  write_damage_type(out, 0x01000800, 71, "dtModPoison", {40u});
  fo4::test::end_group(out, grp);
  return out.bytes;
}

class DamageTypeActorValueTest : public testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() /
            ("radicle_damage_type_av_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    base_path_ = root_ / k_base_name;
    mod_path_ = root_ / k_mod_name;
    write_file(base_path_, build_base_plugin());
    write_file(mod_path_, build_mod_plugin());
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }
  static void write_file(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  static fo4::FormKey key(const char* plugin, std::uint32_t local) {
    return fo4::FormKey{fo4::PluginKey::from_filename(plugin), fo4::LocalFormId{local}};
  }
  std::filesystem::path root_;
  std::filesystem::path base_path_;
  std::filesystem::path mod_path_;
};
}  // namespace

TEST_F(DamageTypeActorValueTest, IndexLayoutMapsToTheHardcodedAvifAndLinkLayoutKeepsItsLink) {
  const std::vector<std::filesystem::path> paths{base_path_, mod_path_};
  const auto env = fo4::env::Environment::load(paths);
  const auto resolve = [&](const char* plugin, std::uint32_t local) {
    const auto* ref = env.winner(key(plugin, local));
    EXPECT_NE(ref, nullptr);
    return fo4::forms::resolve_damage_type_actor_value(env, *ref);
  };
  EXPECT_EQ(resolve(k_base_name, 0x60A87), key(k_base_name, 0x2E3));
  EXPECT_EQ(resolve(k_base_name, 0x60A81), key(k_base_name, 0x2EB));
  EXPECT_EQ(resolve(k_base_name, 0x60A86), key(k_base_name, 0x2E9));
  EXPECT_EQ(resolve(k_mod_name, 0x800), key(k_base_name, 0x2E4));
}

TEST_F(DamageTypeActorValueTest, ReportsNothingWhenNoAvifIsLoadedAndRejectsBrokenRows) {
  const std::vector<std::filesystem::path> paths{base_path_, mod_path_};
  const auto env = fo4::env::Environment::load(paths);
  const auto resolve = [&](std::uint32_t local) {
    const auto* ref = env.winner(key(k_base_name, local));
    EXPECT_NE(ref, nullptr);
    return fo4::forms::resolve_damage_type_actor_value(env, *ref);
  };
  EXPECT_FALSE(resolve(0x60A88).has_value());
  EXPECT_FALSE(resolve(0x60A89).has_value());
  EXPECT_FALSE(resolve(0x60A8A).has_value());
  EXPECT_FALSE(resolve(0x60A8C).has_value());
  EXPECT_FALSE(resolve(0x60A8E).has_value());
  EXPECT_FALSE(resolve(0x60A8F).has_value());
  EXPECT_FALSE(resolve(0x60A90).has_value());
  EXPECT_FALSE(resolve(0x60A91).has_value());
  EXPECT_THROW(resolve(0x60A8B), fo4::forms::TypedRpgError);
  EXPECT_THROW(resolve(0x60A8D), fo4::forms::TypedRpgError);
  const auto* avif = env.winner(key(k_base_name, 0x2E3));
  ASSERT_NE(avif, nullptr);
  EXPECT_THROW(fo4::forms::resolve_damage_type_actor_value(env, *avif), fo4::forms::TypedRpgError);
}

TEST_F(DamageTypeActorValueTest, CApiReturnsTheKeyAndMapsFailuresToStatuses) {
  const std::string base = base_path_.string();
  const std::string mod = mod_path_.string();
  const char* paths[2] = {base.c_str(), mod.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 2, &env), RADICLE_STATUS_OK);
  const auto winner = [&](const char* plugin, std::uint32_t local) {
    const radicle_record* record = nullptr;
    EXPECT_EQ(radicle_env_winner(env, radicle_form_key{plugin, local}, &record), RADICLE_STATUS_OK);
    return record;
  };
  radicle_form_key out{nullptr, 0};
  ASSERT_EQ(radicle_damage_type_actor_value(env, winner(k_base_name, 0x60A87), &out), RADICLE_STATUS_OK);
  EXPECT_STREQ(out.plugin, k_base_name);
  EXPECT_EQ(out.local_id, 0x2E3u);
  ASSERT_EQ(radicle_damage_type_actor_value(env, winner(k_mod_name, 0x800), &out), RADICLE_STATUS_OK);
  EXPECT_STREQ(out.plugin, k_base_name);
  EXPECT_EQ(out.local_id, 0x2E4u);
  ASSERT_EQ(radicle_damage_type_actor_value(env, winner(k_base_name, 0x60A86), &out), RADICLE_STATUS_OK);
  EXPECT_EQ(out.local_id, 0x2E9u);

  out = radicle_form_key{nullptr, 0};
  EXPECT_EQ(radicle_damage_type_actor_value(env, winner(k_base_name, 0x60A88), &out), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(out.plugin, nullptr);
  EXPECT_EQ(radicle_damage_type_actor_value(env, winner(k_base_name, 0x60A8A), &out), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_damage_type_actor_value(env, winner(k_base_name, 0x60A8D), &out), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_damage_type_actor_value(env, winner(k_base_name, 0x2E3), &out), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_damage_type_actor_value(env, winner(k_base_name, 0x60A87), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_damage_type_actor_value(nullptr, winner(k_base_name, 0x60A87), &out), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(env);
}
}  // namespace sec_test_damage_type_actor_value
