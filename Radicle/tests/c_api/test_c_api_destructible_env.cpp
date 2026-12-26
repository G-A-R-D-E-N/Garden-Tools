#include "fo4/c_api.h"
#include "fo4/c_api_authoring.h"
#include "fo4/c_api_destructible.h"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <vector>

namespace {

std::string link_to_master(std::uint32_t local) {
  char text[32]{};
  std::snprintf(text, sizeof text, "%06X:Master.esm", static_cast<unsigned>(local));
  return text;
}

void write_edited_plugin(const std::filesystem::path& path) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Master.esm\0", 11});
  fo4::test::write_subrecord(out, "DATA", std::vector<std::byte>(8));
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "PROJ", 0);
  const auto record = fo4::test::begin_record(out, "PROJ", 0, 0x01000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Edited\0", 7});
  fo4::test::write_subrecord(out, "DEST", std::vector<std::byte>(8));
  fo4::test::ByteWriter damage;
  damage.u32(0x00000A10);
  damage.u32(5);
  fo4::test::write_subrecord(out, "DAMC", damage.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  std::ofstream stream(path, std::ios::binary | std::ios::trunc);
  stream.write(reinterpret_cast<const char*>(out.bytes.data()),
               static_cast<std::streamsize>(out.bytes.size()));
}

}  // namespace

TEST(CApiDestructibleEnv, ForeignDamageTypeLinksMustBeDamageTypesInTheEnvironment) {
  const auto root = std::filesystem::temp_directory_path() /
                    ("radicle_c_destructible_env_" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(root);
  const auto master_path = (root / "Master.esm").string();
  const auto edited_path = root / "Edited.esp";

  radicle_plugin* master = nullptr;
  ASSERT_EQ(radicle_plugin_create("Master.esm", &master), RADICLE_STATUS_OK);
  radicle_form_key type{};
  ASSERT_EQ(radicle_plugin_create_record(master, "DMGT", "Fire", &type), RADICLE_STATUS_OK);
  const auto damage_type = type.local_id;
  radicle_form_key other{};
  ASSERT_EQ(radicle_plugin_create_record(master, "MISC", "Junk", &other), RADICLE_STATUS_OK);
  const auto junk = other.local_id;
  ASSERT_EQ(radicle_plugin_write_file(master, master_path.c_str()), RADICLE_STATUS_OK);
  radicle_plugin_destroy(master);

  const char* paths[] = {master_path.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();

  write_edited_plugin(edited_path);
  radicle_plugin* edited = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(edited_path.string().c_str(), &edited), RADICLE_STATUS_OK)
      << radicle_last_error();
  const radicle_form_key key{"Edited.esp", 0x800};

  const auto set = [&](const radicle_env* in, std::uint32_t local) {
    radicle_destructible_edit_status status = RADICLE_DESTRUCTIBLE_EDIT_MALFORMED;
    EXPECT_EQ(radicle_plugin_destructible_set_resistance_damage_type_in_env(
                  edited, in, key, 0, link_to_master(local).c_str(), &status),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    return status;
  };
  EXPECT_EQ(set(nullptr, damage_type), RADICLE_DESTRUCTIBLE_EDIT_INVALID_LINK);
  EXPECT_EQ(set(env, junk), RADICLE_DESTRUCTIBLE_EDIT_INVALID_LINK);
  EXPECT_EQ(set(env, 0xFFF), RADICLE_DESTRUCTIBLE_EDIT_INVALID_LINK);
  EXPECT_EQ(set(env, damage_type), RADICLE_DESTRUCTIBLE_EDIT_UPDATED);

  radicle_plugin_destroy(edited);
  radicle_env_destroy(env);
  std::error_code error;
  std::filesystem::remove_all(root, error);
}
