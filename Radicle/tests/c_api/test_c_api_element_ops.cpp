#include "fo4/c_api.h"
#include "fo4/c_api_authoring.h"
#include "fo4/c_api_element_ops.h"
#include "fo4/c_api_pet_write.h"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstdint>
#include <cstdio>
#include <string>

namespace {

using nlohmann::json;

enum : std::int32_t { op_add, op_remove, op_move, op_clear, op_reset, op_change_member, op_furniture };

struct ElementOps : ::testing::Test {
  radicle_plugin* plugin{nullptr};
  radicle_form_key list{};
  std::string record;

  void SetUp() override {
    ASSERT_EQ(radicle_plugin_create("Element.esp", &plugin), RADICLE_STATUS_OK);
    ASSERT_EQ(radicle_plugin_create_record(plugin, "FLST", "List", &list), RADICLE_STATUS_OK);
    char text[32];
    std::snprintf(text, sizeof(text), "%06X:Element.esp", list.local_id);
    record = text;
    for (std::size_t at = 0; at < 2; ++at) {
      ASSERT_EQ(radicle_plugin_list_insert(plugin, list, "FLST\\Items", at, &list), RADICLE_STATUS_OK);
    }
  }
  void TearDown() override { radicle_plugin_destroy(plugin); }

  json take(std::uint8_t* bytes, std::size_t size) {
    const auto out = json::parse(std::string(reinterpret_cast<const char*>(bytes), size));
    radicle_free_bytes(bytes);
    return out;
  }
  json edit(std::int32_t op, const char* path, std::int64_t delta = 0) {
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    EXPECT_EQ(radicle_plugin_edit_element(plugin, op, "Element.esp", record.c_str(), path, "", delta, &bytes, &size),
              RADICLE_STATUS_OK);
    return take(bytes, size);
  }
  std::size_t items() {
    std::size_t size = 0;
    EXPECT_EQ(radicle_plugin_list_size(plugin, list, "FLST\\Items", &size), RADICLE_STATUS_OK);
    return size;
  }
};

TEST_F(ElementOps, RemoveNeedsAnEntryPathAndRemovesOnlyThatEntry) {
  EXPECT_EQ(edit(op_remove, "Items").at("error").at("type"), "ElementIndexRequired");
  EXPECT_EQ(edit(op_remove, "Items[5]").at("error").at("type"), "ElementIndexOutOfRange");
  EXPECT_EQ(items(), 2u);
  EXPECT_EQ(edit(op_remove, "Items[0]").at("changed"), true);
  EXPECT_EQ(items(), 1u);
}

TEST_F(ElementOps, MoveAndClearRefuseWhatTheyCannotDo) {
  EXPECT_EQ(edit(op_move, "Items[0]", -1).at("error").at("message"), "List element is already at the requested boundary");
  EXPECT_EQ(edit(op_move, "Items[0]").at("error").at("type"), "ElementDeltaInvalid");
  EXPECT_EQ(edit(op_clear, "Items[0]").at("error").at("type"), "ElementListRequired");
  EXPECT_EQ(items(), 2u);
  EXPECT_EQ(edit(op_clear, "Items").at("changed"), true);
  EXPECT_EQ(items(), 0u);
}

TEST_F(ElementOps, DescribeTurnsEveryWriteOffWhenReadOnly) {
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_plugin_describe_element(plugin, record.c_str(), "Items[1]", 0, &bytes, &size), RADICLE_STATUS_OK);
  const auto read_only = take(bytes, size);
  EXPECT_EQ(read_only.at("canRemove"), false);
  EXPECT_EQ(read_only.at("count"), 2);
  ASSERT_EQ(radicle_plugin_describe_element(plugin, record.c_str(), "Items[1]", 1, &bytes, &size), RADICLE_STATUS_OK);
  const auto writable = take(bytes, size);
  EXPECT_EQ(writable.at("canRemove"), true);
  EXPECT_EQ(writable.at("canMoveUp"), true);
  EXPECT_EQ(writable.at("canMoveDown"), false);
}

TEST_F(ElementOps, FurnitureMarkersRefuseBadInputAndOtherRecordTypes) {
  const auto markers = [&](const char* text) {
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    EXPECT_EQ(radicle_plugin_edit_element(plugin, op_furniture, "Element.esp", record.c_str(), "", text, 0, &bytes,
                                          &size),
              RADICLE_STATUS_OK);
    return take(bytes, size).at("error").at("type");
  };
  EXPECT_EQ(markers("{}"), "InvalidFurnitureMarkers");
  EXPECT_EQ(markers("[{\"entryTypes\":256}]"), "InvalidFurnitureMarkers");
  EXPECT_EQ(markers("[]"), "WrongRecordType");
}

}  // namespace
