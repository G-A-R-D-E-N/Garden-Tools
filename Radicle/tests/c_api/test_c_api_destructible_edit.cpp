#include "fo4/c_api_authoring.h"
#include "fo4/c_api_destructible.h"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"
#include "c_api_destructible_common.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using namespace fo4::capi_test::destructible;

namespace {

struct Edited {
  std::filesystem::path root = scratch_root();
  radicle_plugin* handle{nullptr};
  radicle_form_key key{"Tangled.esp", 0x800};

  explicit Edited(std::int32_t health = 100, std::uint8_t flags = 1) {
    fo4::test::ByteWriter damage;
    damage.u32(0x00000A10);
    damage.u32(5);
    damage.u32(0x00000A11);
    damage.u32(7);
    handle = load_tangled(root, 2,
                          {{"DAMC", damage.bytes},
                           {"DSTD", std::vector<std::byte>(20)},
                           {"DSTF", {}},
                           {"DSTD", std::vector<std::byte>(20)},
                           {"DSTF", {}}},
                          health, flags);
  }
  ~Edited() {
    radicle_plugin_destroy(handle);
    std::error_code error;
    std::filesystem::remove_all(root, error);
  }
  Edited(const Edited&) = delete;
  Edited& operator=(const Edited&) = delete;

  std::vector<std::byte> stage_bytes(size_t stage) const {
    radicle_destructible_group group{};
    radicle_destructible_stage_status status{};
    EXPECT_EQ(radicle_plugin_destructible_group_read(handle, key, &group, &status), RADICLE_STATUS_OK);
    const auto& member = group.stages[stage].members[0];
    std::vector<std::byte> out(reinterpret_cast<const std::byte*>(member.data),
                               reinterpret_cast<const std::byte*>(member.data) + member.size);
    radicle_free_destructible_group(&group);
    return out;
  }
};

std::int32_t read_i32(const std::vector<std::byte>& bytes, size_t offset) {
  std::uint32_t value = 0;
  for (size_t i = 0; i < 4; ++i) value |= static_cast<std::uint32_t>(bytes[offset + i]) << (8 * i);
  return static_cast<std::int32_t>(value);
}

}  // namespace

TEST(CApiDestructibleEdit, SetHeaderWritesBothValuesOrNeither) {
  Edited edited;
  radicle_destructible_edit_status status = RADICLE_DESTRUCTIBLE_EDIT_HEADER_MISSING;
  ASSERT_EQ(radicle_plugin_destructible_set_header(edited.handle, edited.key, -250, 7, &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_DESTRUCTIBLE_EDIT_UPDATED);
  radicle_destructible_group group{};
  radicle_destructible_stage_status read{};
  ASSERT_EQ(radicle_plugin_destructible_group_read(edited.handle, edited.key, &group, &read),
            RADICLE_STATUS_OK);
  EXPECT_EQ(group.header.health, -250);
  EXPECT_EQ(group.header.flags, 7u);
  EXPECT_EQ(group.header.stage_count, 2u);
  radicle_free_destructible_group(&group);

  const auto before = write_bytes(edited.handle);
  for (const auto& [health, flags] : std::vector<std::pair<std::int64_t, std::int64_t>>{
           {1, 256}, {1, -1}, {2147483648LL, 1}, {-2147483649LL, 1}}) {
    ASSERT_EQ(radicle_plugin_destructible_set_header(edited.handle, edited.key, health, flags, &status),
              RADICLE_STATUS_OK);
    EXPECT_EQ(status, RADICLE_DESTRUCTIBLE_EDIT_VALUE_OUT_OF_RANGE) << health << " " << flags;
  }
  EXPECT_EQ(write_bytes(edited.handle), before);

  ASSERT_EQ(radicle_plugin_destructible_set_header(edited.handle, edited.key, 2147483647LL, 255, &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_DESTRUCTIBLE_EDIT_UPDATED);
}

TEST(CApiDestructibleEdit, EditsRefuseMissingRecordsWrongTypesAndMissingHeaders) {
  Plugin plugin;
  const auto armor = make_armor(plugin);
  radicle_form_key list{};
  ASSERT_EQ(radicle_plugin_create_record(plugin.handle, "LVSP", "List", &list), RADICLE_STATUS_OK);
  const radicle_form_key missing{armor.plugin, 0x8FF};
  radicle_destructible_edit_status status = RADICLE_DESTRUCTIBLE_EDIT_UPDATED;

  EXPECT_EQ(radicle_plugin_destructible_set_header(plugin.handle, armor, 1, 1, &status), RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_DESTRUCTIBLE_EDIT_HEADER_MISSING);
  EXPECT_EQ(radicle_plugin_destructible_set_stage_value(plugin.handle, armor, 0,
                                                        RADICLE_DESTRUCTIBLE_STAGE_FIELD_FLAGS, 1, &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_DESTRUCTIBLE_EDIT_HEADER_MISSING);
  EXPECT_EQ(radicle_plugin_destructible_set_resistance_value(plugin.handle, armor, 0, 1, &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_DESTRUCTIBLE_EDIT_HEADER_MISSING);
  EXPECT_EQ(radicle_plugin_destructible_set_resistance_damage_type(plugin.handle, armor, 0, "000A10:A.esm",
                                                                   &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_DESTRUCTIBLE_EDIT_HEADER_MISSING);

  EXPECT_EQ(radicle_plugin_destructible_set_header(plugin.handle, missing, 1, 1, &status),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_plugin_destructible_set_header(plugin.handle, list, 1, 1, &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_destructible_set_header(nullptr, armor, 1, 1, &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_destructible_set_header(plugin.handle, armor, 1, 1, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_destructible_set_stage_value(
                plugin.handle, armor, 0, static_cast<radicle_destructible_stage_field>(99), 1, &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_plugin_destructible_set_resistance_damage_type(plugin.handle, armor, 0, nullptr, &status),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiDestructibleEdit, StageValueTextReadsWhatWasSet) {
  Edited edited;
  radicle_destructible_edit_status status{};
  ASSERT_EQ(radicle_plugin_destructible_set_stage_value(edited.handle, edited.key, 1,
                                                        RADICLE_DESTRUCTIBLE_STAGE_FIELD_HEALTH_PERCENT, 50,
                                                        &status),
            RADICLE_STATUS_OK);
  char* text = nullptr;
  ASSERT_EQ(radicle_plugin_destructible_stage_value_text(edited.handle, edited.key, 1,
                                                         RADICLE_DESTRUCTIBLE_STAGE_FIELD_HEALTH_PERCENT, &text),
            RADICLE_STATUS_OK);
  EXPECT_STREQ(text, "50");
  radicle_free_text(text);
  EXPECT_EQ(radicle_plugin_destructible_stage_value_text(edited.handle, edited.key, 99,
                                                         RADICLE_DESTRUCTIBLE_STAGE_FIELD_HEALTH_PERCENT, &text),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(text, nullptr);
}

TEST(CApiDestructibleEdit, StageValuesLandInTheirSchemaFieldAndAreRangeChecked) {
  Edited edited;
  radicle_destructible_edit_status status{};
  const auto set = [&](size_t stage, radicle_destructible_stage_field field, std::int64_t value) {
    EXPECT_EQ(radicle_plugin_destructible_set_stage_value(edited.handle, edited.key, stage, field, value,
                                                          &status),
              RADICLE_STATUS_OK);
    return status;
  };
  EXPECT_EQ(set(1, RADICLE_DESTRUCTIBLE_STAGE_FIELD_HEALTH_PERCENT, 50), RADICLE_DESTRUCTIBLE_EDIT_UPDATED);
  EXPECT_EQ(set(1, RADICLE_DESTRUCTIBLE_STAGE_FIELD_INDEX, 4), RADICLE_DESTRUCTIBLE_EDIT_UPDATED);
  EXPECT_EQ(set(1, RADICLE_DESTRUCTIBLE_STAGE_FIELD_MODEL_DAMAGE_STAGE, 2), RADICLE_DESTRUCTIBLE_EDIT_UPDATED);
  EXPECT_EQ(set(1, RADICLE_DESTRUCTIBLE_STAGE_FIELD_FLAGS, 0x81), RADICLE_DESTRUCTIBLE_EDIT_UPDATED);
  EXPECT_EQ(set(1, RADICLE_DESTRUCTIBLE_STAGE_FIELD_SELF_DAMAGE, -12), RADICLE_DESTRUCTIBLE_EDIT_UPDATED);
  EXPECT_EQ(set(1, RADICLE_DESTRUCTIBLE_STAGE_FIELD_DEBRIS_COUNT, 9), RADICLE_DESTRUCTIBLE_EDIT_UPDATED);

  const auto stage = edited.stage_bytes(1);
  EXPECT_EQ(static_cast<std::uint8_t>(stage[0]), 50u);
  EXPECT_EQ(static_cast<std::uint8_t>(stage[1]), 4u);
  EXPECT_EQ(static_cast<std::uint8_t>(stage[2]), 2u);
  EXPECT_EQ(static_cast<std::uint8_t>(stage[3]), 0x81u);
  EXPECT_EQ(read_i32(stage, 4), -12);
  EXPECT_EQ(read_i32(stage, 16), 9);
  EXPECT_EQ(edited.stage_bytes(0), std::vector<std::byte>(20));

  const auto before = write_bytes(edited.handle);
  EXPECT_EQ(set(0, RADICLE_DESTRUCTIBLE_STAGE_FIELD_HEALTH_PERCENT, 101), RADICLE_DESTRUCTIBLE_EDIT_VALUE_OUT_OF_RANGE);
  EXPECT_EQ(set(0, RADICLE_DESTRUCTIBLE_STAGE_FIELD_HEALTH_PERCENT, -1), RADICLE_DESTRUCTIBLE_EDIT_VALUE_OUT_OF_RANGE);
  EXPECT_EQ(set(0, RADICLE_DESTRUCTIBLE_STAGE_FIELD_FLAGS, 256), RADICLE_DESTRUCTIBLE_EDIT_VALUE_OUT_OF_RANGE);
  EXPECT_EQ(set(0, RADICLE_DESTRUCTIBLE_STAGE_FIELD_DEBRIS_COUNT, 2147483648LL), RADICLE_DESTRUCTIBLE_EDIT_VALUE_OUT_OF_RANGE);
  EXPECT_EQ(set(2, RADICLE_DESTRUCTIBLE_STAGE_FIELD_FLAGS, 1), RADICLE_DESTRUCTIBLE_EDIT_INDEX_OUT_OF_RANGE);
  EXPECT_EQ(write_bytes(edited.handle), before);
}

TEST(CApiDestructibleEdit, ResistanceEditsStayInsideTheListAndResolveLinks) {
  Edited edited;
  radicle_destructible_edit_status status{};
  const auto value = [&](size_t index, std::int64_t v) {
    EXPECT_EQ(radicle_plugin_destructible_set_resistance_value(edited.handle, edited.key, index, v, &status),
              RADICLE_STATUS_OK);
    return status;
  };
  const auto link = [&](size_t index, const char* text) {
    EXPECT_EQ(radicle_plugin_destructible_set_resistance_damage_type(edited.handle, edited.key, index, text,
                                                                     &status),
              RADICLE_STATUS_OK);
    return status;
  };
  EXPECT_EQ(value(1, 4294967295LL), RADICLE_DESTRUCTIBLE_EDIT_UPDATED);
  EXPECT_EQ(link(0, "0x00000B20"), RADICLE_DESTRUCTIBLE_EDIT_UPDATED);
  EXPECT_EQ(link(1, "0x0B21"), RADICLE_DESTRUCTIBLE_EDIT_UPDATED);

  const auto read = [&] {
    radicle_destructible_group group{};
    radicle_destructible_stage_status read_status{};
    EXPECT_EQ(radicle_plugin_destructible_group_read(edited.handle, edited.key, &group, &read_status),
              RADICLE_STATUS_OK);
    return group;
  };
  auto group = read();
  ASSERT_EQ(group.resistance_count, 2u);
  EXPECT_EQ(group.resistances[0].value, 5u);
  EXPECT_STREQ(group.resistances[0].damage_type.plugin, "Fallout4.esm");
  EXPECT_EQ(group.resistances[0].damage_type.local_id, 0xB20u);
  EXPECT_EQ(group.resistances[1].value, 4294967295u);
  EXPECT_STREQ(group.resistances[1].damage_type.plugin, "Fallout4.esm");
  EXPECT_EQ(group.resistances[1].damage_type.local_id, 0xB21u);
  radicle_free_destructible_group(&group);

  EXPECT_EQ(link(0, "000C30:Fallout4.esm"), RADICLE_DESTRUCTIBLE_EDIT_UPDATED);
  group = read();
  EXPECT_STREQ(group.resistances[0].damage_type.plugin, "Fallout4.esm");
  EXPECT_EQ(group.resistances[0].damage_type.local_id, 0xC30u);
  radicle_free_destructible_group(&group);

  const auto before = write_bytes(edited.handle);
  EXPECT_EQ(value(0, 4294967296LL), RADICLE_DESTRUCTIBLE_EDIT_VALUE_OUT_OF_RANGE);
  EXPECT_EQ(value(0, -1), RADICLE_DESTRUCTIBLE_EDIT_VALUE_OUT_OF_RANGE);
  EXPECT_EQ(value(2, 1), RADICLE_DESTRUCTIBLE_EDIT_INDEX_OUT_OF_RANGE);
  EXPECT_EQ(link(2, "000C30:Fallout4.esm"), RADICLE_DESTRUCTIBLE_EDIT_INDEX_OUT_OF_RANGE);
  for (const char* bad : {"", "  ", "zz", "0x", "00000000", "05000B20", "FF000B20", "01000B21", "1000000:Fallout4.esm", "000C30:", "000C30:Unknown.esm"}) {
    EXPECT_EQ(link(0, bad), RADICLE_DESTRUCTIBLE_EDIT_INVALID_LINK) << bad;
  }
  EXPECT_EQ(write_bytes(edited.handle), before);
}

TEST(CApiDestructibleEdit, StageEditsRefuseATangledLayoutWithoutChangingBytes) {
  const auto root = scratch_root();
  radicle_plugin* handle = load_tangled(root, 0, {{"DSTD", std::vector<std::byte>(20)}, {"DSTF", {}}});
  ASSERT_NE(handle, nullptr);
  const auto before = write_bytes(handle);
  radicle_destructible_edit_status status{};
  EXPECT_EQ(radicle_plugin_destructible_set_stage_value(handle, {"Tangled.esp", 0x800}, 0,
                                                        RADICLE_DESTRUCTIBLE_STAGE_FIELD_FLAGS, 1, &status),
            RADICLE_STATUS_OK);
  EXPECT_EQ(status, RADICLE_DESTRUCTIBLE_EDIT_MALFORMED);
  EXPECT_EQ(write_bytes(handle), before);
  radicle_plugin_destroy(handle);
  std::error_code error;
  std::filesystem::remove_all(root, error);
}

TEST(CApiDestructibleEdit, ParsesARecordFormIdWithItsLimits) {
  std::uint32_t id = 0;
  EXPECT_EQ(radicle_form_local_id_parse("0x00ab12:Foo.esp", &id), RADICLE_STATUS_OK);
  EXPECT_EQ(id, 0xAB12u);
  EXPECT_EQ(radicle_form_local_id_parse(" 800 ", &id), RADICLE_STATUS_OK);
  EXPECT_EQ(id, 0x800u);
  EXPECT_EQ(radicle_form_local_id_parse("FFFFFF", &id), RADICLE_STATUS_OK);
  EXPECT_EQ(id, 0xFFFFFFu);
  id = 7;
  for (const char* bad : {"", ":Foo.esp", "0x", "zz", "0100AB12", "000000001", "-1"}) {
    EXPECT_EQ(radicle_form_local_id_parse(bad, &id), RADICLE_STATUS_INVALID_ARGUMENT) << bad;
  }
  EXPECT_EQ(id, 7u);
  EXPECT_EQ(radicle_form_local_id_parse(nullptr, &id), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_form_local_id_parse("1", nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}
