#include "fo4/c_api_nif.h"

#include "nif_build.hpp"
#include "nif_fixture.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace {

class Nif {
public:
  explicit Nif(const std::vector<std::byte>& bytes) {
    const auto status = radicle_nif_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &handle_);
    EXPECT_EQ(status, RADICLE_STATUS_OK) << radicle_last_error();
  }
  ~Nif() { radicle_nif_destroy(handle_); }
  Nif(const Nif&) = delete;
  Nif& operator=(const Nif&) = delete;

  radicle_nif* get() const { return handle_; }

private:
  radicle_nif* handle_{nullptr};
};

nif_build::Block string_extra_node(const char* type, std::int32_t name, std::int32_t extra,
                                   const std::vector<std::int32_t>& children) {
  nif_build::Writer w;
  w.i32(name);
  w.u32(1);
  w.i32(extra);
  w.i32(-1);
  w.u32(0);
  w.transform(fo4::nif::Transform{});
  w.i32(-1);
  w.u32(static_cast<std::uint32_t>(children.size()));
  for (const auto child : children) w.i32(child);
  return nif_build::Block{type, w.bytes()};
}

nif_build::Block string_extra(std::int32_t name, std::int32_t value) {
  nif_build::Writer w;
  w.i32(name);
  w.i32(value);
  return nif_build::Block{"NiStringExtraData", w.bytes()};
}

}  // namespace

TEST(CapiNif, ReadBsxFlagsReturnsTheFlagWordAndRefusesOtherBlocks) {
  nif_build::Writer w;
  w.i32(1);
  w.u32(0x8AU);
  nif_build::Writer short_word;
  short_word.i32(1);
  Nif nif(nif_build::build_nif({"root", "BSX"},
                               {string_extra_node("BSFadeNode", 0, 1, {}), nif_build::Block{"BSXFlags", w.bytes()},
                                nif_build::Block{"BSXFlags", short_word.bytes()}},
                               {0}));
  ASSERT_NE(nif.get(), nullptr);

  uint32_t flags = 99;
  ASSERT_EQ(radicle_nif_read_bsx_flags(nif.get(), 1, &flags), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(flags, 0x8AU);

  EXPECT_EQ(radicle_nif_read_bsx_flags(nif.get(), 0, &flags), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_STREQ(radicle_last_error(), "block is not a BSXFlags");
  EXPECT_EQ(flags, 0U);
  EXPECT_EQ(radicle_nif_read_bsx_flags(nif.get(), 3, &flags), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_STREQ(radicle_last_error(), "block index is out of range");
  EXPECT_EQ(radicle_nif_read_bsx_flags(nullptr, 1, &flags), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_read_bsx_flags(nif.get(), 1, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_read_bsx_flags(nif.get(), 2, &flags), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(flags, 0U);
}

TEST(CapiNif, StringExtraDataReportsNameValueAndOwningNode) {
  const std::vector<std::string> strings{"root", "child", "Prn", "PipboyBone", "UPB"};
  Nif nif(nif_build::build_nif(strings,
                               {string_extra_node("BSFadeNode", 0, 2, {1}), string_extra_node("NiNode", 1, 3, {}),
                                string_extra(2, 3), string_extra(4, -1), string_extra(2, 3)},
                               {0}));
  ASSERT_NE(nif.get(), nullptr);

  const radicle_nif_string_extra_data_list* list = nullptr;
  ASSERT_EQ(radicle_nif_string_extra_data_decode(nif.get(), &list), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(list->entry_count, 3U);
  EXPECT_EQ(list->entries[0].block, 2U);
  EXPECT_EQ(list->entries[0].owner_block, 0);
  EXPECT_STREQ(list->entries[0].name, "Prn");
  EXPECT_STREQ(list->entries[0].value, "PipboyBone");
  EXPECT_EQ(list->entries[1].owner_block, 1);
  EXPECT_STREQ(list->entries[1].name, "UPB");
  EXPECT_STREQ(list->entries[1].value, "");
  EXPECT_EQ(list->entries[2].block, 4U);
  EXPECT_EQ(list->entries[2].owner_block, -1);
  radicle_nif_string_extra_data_free(list);

  Nif broken(nif_build::build_nif(strings, {string_extra_node("BSFadeNode", 0, 1, {}), string_extra(2, 99)}, {0}));
  ASSERT_NE(broken.get(), nullptr);
  EXPECT_EQ(radicle_nif_string_extra_data_decode(broken.get(), &list), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(list, nullptr);
  EXPECT_EQ(radicle_nif_string_extra_data_decode(nullptr, &list), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CapiNif, StringExtraDataRefusesTextOverTheTotalBudget) {
  const std::string megabyte(std::size_t{1} << 20, 'x');
  const auto build = [&](std::size_t references) {
    std::vector<nif_build::Block> blocks{string_extra_node("BSFadeNode", 0, 1, {})};
    for (std::size_t i = 0; i < references; ++i) blocks.push_back(string_extra(-1, 1));
    return nif_build::build_nif({"root", megabyte}, blocks, {0});
  };

  Nif at_budget(build(16));
  ASSERT_NE(at_budget.get(), nullptr);
  const radicle_nif_string_extra_data_list* list = nullptr;
  ASSERT_EQ(radicle_nif_string_extra_data_decode(at_budget.get(), &list), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(list->entry_count, 16U);
  radicle_nif_string_extra_data_free(list);

  Nif over_budget(build(17));
  ASSERT_NE(over_budget.get(), nullptr);
  EXPECT_EQ(radicle_nif_string_extra_data_decode(over_budget.get(), &list), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(list, nullptr);
}

TEST(CapiNif, StringExtraDataRefusesAListCountPastItsBlock) {
  nif_build::Writer w;
  w.i32(0);
  w.u32(1000);
  w.i32(-1);
  const auto bytes = nif_build::build_nif(
      {"root"}, {string_extra_node("BSFadeNode", 0, 1, {}), nif_build::Block{"BSTriShape", w.bytes()}}, {0});
  // The shape reader already refuses the oversized list when the file is read, so the file never reaches the decode.
  radicle_nif* handle = nullptr;
  EXPECT_EQ(radicle_nif_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &handle),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(handle, nullptr);
  radicle_nif_destroy(handle);
}

TEST(CapiNif, StringExtraDataRefusesTextWithAZeroByte) {
  Nif nif(nif_build::build_nif({"root", std::string("A\0B", 3)},
                               {string_extra_node("BSFadeNode", 0, 1, {}), string_extra(-1, 1)}, {0}));
  ASSERT_NE(nif.get(), nullptr);
  const radicle_nif_string_extra_data_list* list = nullptr;
  EXPECT_EQ(radicle_nif_string_extra_data_decode(nif.get(), &list), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(list, nullptr);
}
