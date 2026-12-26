#include "fo4/c_api.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_localization.h"
#include "fo4/c_api_pet_write.h"
#include "fo4/c_api_records.h"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

constexpr const char* kPlugin = "Markers.esp";

radicle_form_key key_of(std::uint32_t local_id) { return radicle_form_key{kPlugin, local_id}; }

std::vector<std::byte> fixture() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);

  const auto lists = fo4::test::begin_group(out, "FLST", 0);
  const auto list = fo4::test::begin_record(out, "FLST", 0, 0x800);
  for (const std::uint32_t item : {0x810u, 0x800u}) {
    fo4::test::ByteWriter link;
    link.u32(item);
    fo4::test::write_subrecord(out, "LNAM", link.bytes);
  }
  fo4::test::end_record(out, list);
  fo4::test::end_group(out, lists);

  const auto furniture = fo4::test::begin_group(out, "FURN", 0);
  const auto chair = fo4::test::begin_record(out, "FURN", 0, 0x810);
  fo4::test::ByteWriter interaction;
  interaction.u32(0);
  fo4::test::write_subrecord(out, "MNAM", interaction.bytes);
  fo4::test::write_subrecord(out, "SNAM", std::vector<std::byte>(48));
  fo4::test::end_record(out, chair);
  fo4::test::end_group(out, furniture);
  return out.bytes;
}

class FurnitureListsCApi : public ::testing::Test {
protected:
  void SetUp() override {
    root_ = std::filesystem::temp_directory_path() /
            ("radicle_c_furniture_lists_" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
    input_ = (root_ / kPlugin).string();
    const auto bytes = fixture();
    std::ofstream stream(input_, std::ios::binary);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }

  void TearDown() override {
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }

  std::filesystem::path root_;
  std::string input_;
};

TEST_F(FurnitureListsCApi, ReadsAWholeFormIdListAndRefusesOtherPaths) {
  const char* paths[] = {input_.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  const radicle_record* record = nullptr;
  ASSERT_EQ(radicle_env_winner(env, key_of(0x800), &record), RADICLE_STATUS_OK);
  char* text = nullptr;
  ASSERT_EQ(radicle_record_get_field_list(env, record, "FLST\\Items", &text), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(std::string(text), "000810:Markers.esp\n000800:Markers.esp\n");
  radicle_record_scalar_free(text);
  EXPECT_NE(radicle_record_get_field_list(env, record, "FLST\\Nothing", &text), RADICLE_STATUS_OK);
  EXPECT_EQ(text, nullptr);
  EXPECT_EQ(radicle_record_get_field_list(env, nullptr, "FLST\\Items", &text), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(env);
}

TEST_F(FurnitureListsCApi, WritesMarkersAndRefusesBadInput) {
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(input_.c_str(), &plugin), RADICLE_STATUS_OK);
  const float values[] = {4.0f, 0.0f, 0.0f, 0.0f};
  const std::uint8_t enabled[] = {1};
  const std::uint8_t types[] = {3};
  EXPECT_EQ(radicle_plugin_set_furniture_markers(plugin, key_of(0x800), values, enabled, types, 1),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_furniture_markers(plugin, key_of(0x999), values, enabled, types, 1),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_set_furniture_markers(plugin, key_of(0x810), nullptr, enabled, types, 1),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_set_furniture_markers(plugin, key_of(0x810), values, enabled, types, 23),
            RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_plugin_set_furniture_markers(plugin, key_of(0x810), values, enabled, types, 1),
            RADICLE_STATUS_OK) << radicle_last_error();
  int32_t localized = 1;
  EXPECT_EQ(radicle_plugin_is_localized(plugin, &localized), RADICLE_STATUS_OK);
  EXPECT_EQ(localized, 0);
  std::filesystem::create_directories(root_ / "out");
  const auto output = (root_ / "out" / kPlugin).string();
  ASSERT_EQ(radicle_plugin_write_file(plugin, output.c_str()), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_plugin_destroy(plugin);

  const auto written = fo4::read_plugin_file(output);
  const auto* chair = fo4::find_record(written, fo4::FormKey::parse("000810:Markers.esp"));
  ASSERT_NE(chair, nullptr);
  int snam = 0;
  int mnam = 0;
  for (const auto& subrecord : chair->subrecords) {
    if (subrecord.signature.to_string() == "SNAM") {
      ++snam;
      ASSERT_EQ(subrecord.data.size(), 24u);
      EXPECT_EQ(std::to_integer<int>(subrecord.data[20]), 3);
    }
    if (subrecord.signature.to_string() == "MNAM") {
      ++mnam;
      EXPECT_EQ(std::to_integer<int>(subrecord.data[0]), 1);
    }
  }
  EXPECT_EQ(snam, 1);
  EXPECT_EQ(mnam, 1);
}

}  // namespace
