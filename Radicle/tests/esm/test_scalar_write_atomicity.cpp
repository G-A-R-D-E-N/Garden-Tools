#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/scalar.hpp"
#include "byte_helpers.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace {

using Bytes = std::vector<std::byte>;
using fo4::test::ByteWriter;

std::uint32_t raw_id(std::uint32_t local_id) { return 0x01000000u | local_id; }

fo4::FormKey patch_key(std::uint32_t local_id) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Patch.esp"), fo4::LocalFormId{local_id}};
}

std::vector<std::byte> make_wrld_plugin(bool malformed_grid) {
  ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  ByteWriter master_data;
  master_data.u32(0);
  master_data.u32(0);
  fo4::test::write_subrecord(out, "DATA", master_data.bytes);
  fo4::test::end_record(out, tes4);

  const auto group = fo4::test::begin_group(out, "WRLD", 0);
  const auto wrld = fo4::test::begin_record(out, "WRLD", 0, raw_id(0x801u));
  fo4::test::write_subrecord(out, "EDID", std::string_view{"TestWorld\0", 10});
  ByteWriter nam0;
  nam0.f32(0.0f);
  nam0.f32(0.0f);
  fo4::test::write_subrecord(out, "NAM0", nam0.bytes);
  ByteWriter nam9;
  nam9.f32(4096.0f);
  nam9.f32(4096.0f);
  fo4::test::write_subrecord(out, "NAM9", nam9.bytes);
  // 2x2 grid = 16 bytes; malformed_grid writes only 8 bytes so grid resize validation throws.
  Bytes ofst(malformed_grid ? 8u : 16u, std::byte{0x2Au});
  fo4::test::write_subrecord(out, "OFST", ofst);
  fo4::test::end_record(out, wrld);
  fo4::test::end_group(out, group);
  return out.bytes;
}

std::vector<std::byte> make_misc_plugin() {
  ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  ByteWriter master_data;
  master_data.u32(0);
  master_data.u32(0);
  fo4::test::write_subrecord(out, "DATA", master_data.bytes);
  fo4::test::end_record(out, tes4);

  const auto group = fo4::test::begin_group(out, "MISC", 0);
  const auto misc = fo4::test::begin_record(out, "MISC", 0, raw_id(0x802u));
  fo4::test::write_subrecord(out, "EDID", std::string_view{"TestMisc\0", 9});
  ByteWriter data;
  data.u32(42u);
  data.f32(1.5f);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, misc);
  fo4::test::end_group(out, group);
  return out.bytes;
}

}  // namespace

TEST(ScalarWriteAtomicity, FailedEncodeLeavesRecordAndRangeUnchanged) {
  auto plugin = fo4::read_plugin(make_misc_plugin(), "Patch.esp");
  const auto key = patch_key(0x802u);
  const auto* before_record = fo4::find_record(plugin, key);
  ASSERT_NE(before_record, nullptr);
  const auto before_subrecords = before_record->subrecords;
  const auto before_plugin_range = plugin.original_range;
  const auto before_record_range = before_record->original_range;

  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("MISC"), "MISC\\Value");
  ASSERT_TRUE(field.has_value());

  EXPECT_THROW(
      static_cast<void>(fo4::set_record_scalar(plugin, key, *field, 0, "not-an-integer", true)),
      fo4::schema::ScalarError);

  const auto* after_record = fo4::find_record(plugin, key);
  ASSERT_NE(after_record, nullptr);
  ASSERT_EQ(after_record->subrecords.size(), before_subrecords.size());
  for (std::size_t i = 0; i < before_subrecords.size(); ++i) {
    EXPECT_EQ(after_record->subrecords[i].signature, before_subrecords[i].signature);
    EXPECT_EQ(after_record->subrecords[i].data, before_subrecords[i].data);
  }
  EXPECT_EQ(plugin.original_range.empty(), before_plugin_range.empty());
  EXPECT_EQ(plugin.original_range.offset, before_plugin_range.offset);
  EXPECT_EQ(plugin.original_range.size, before_plugin_range.size);
  EXPECT_EQ(after_record->original_range.empty(), before_record_range.empty());
  EXPECT_EQ(after_record->original_range.offset, before_record_range.offset);
  EXPECT_EQ(after_record->original_range.size, before_record_range.size);
}

TEST(ScalarWriteAtomicity, FailedWorldGridResizeLeavesBoundsAndGridUnchanged) {
  auto plugin = fo4::read_plugin(make_wrld_plugin(/*malformed_grid=*/true), "Patch.esp");
  const auto key = patch_key(0x801u);
  const auto* before_record = fo4::find_record(plugin, key);
  ASSERT_NE(before_record, nullptr);
  const auto before_subrecords = before_record->subrecords;
  const auto before_plugin_range = plugin.original_range;

  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("WRLD"), "WRLD\\BoundsMaxX");
  ASSERT_TRUE(field.has_value());

  EXPECT_THROW(
      static_cast<void>(fo4::set_record_scalar(plugin, key, *field, 0, "8192", false)),
      fo4::schema::ScalarError);

  const auto* after_record = fo4::find_record(plugin, key);
  ASSERT_NE(after_record, nullptr);
  ASSERT_EQ(after_record->subrecords.size(), before_subrecords.size());
  for (std::size_t i = 0; i < before_subrecords.size(); ++i) {
    EXPECT_EQ(after_record->subrecords[i].signature, before_subrecords[i].signature);
    EXPECT_EQ(after_record->subrecords[i].data, before_subrecords[i].data);
  }
  EXPECT_EQ(plugin.original_range.empty(), before_plugin_range.empty());
  EXPECT_EQ(plugin.original_range.offset, before_plugin_range.offset);
  EXPECT_EQ(plugin.original_range.size, before_plugin_range.size);
}

TEST(ScalarWriteAtomicity, CreateMissingRollbackLeavesNoNewSubrecordOnEncodeFailure) {
  auto plugin = fo4::read_plugin(make_misc_plugin(), "Patch.esp");
  const auto key = patch_key(0x802u);
  const auto* before_record = fo4::find_record(plugin, key);
  ASSERT_NE(before_record, nullptr);
  const auto dest_sig = fo4::Signature::from_string("DEST");
  for (const auto& sub : before_record->subrecords) {
    ASSERT_NE(sub.signature, dest_sig);
  }
  const auto before_subrecords = before_record->subrecords;
  const auto before_plugin_range = plugin.original_range;
  const auto before_record_range = before_record->original_range;

  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("MISC"), "MISC\\DestructionHealth");
  ASSERT_TRUE(field.has_value());

  EXPECT_THROW(
      static_cast<void>(fo4::set_record_scalar(plugin, key, *field, 0, "not-an-integer", true)),
      fo4::schema::ScalarError);

  const auto* after_record = fo4::find_record(plugin, key);
  ASSERT_NE(after_record, nullptr);
  ASSERT_EQ(after_record->subrecords.size(), before_subrecords.size());
  for (std::size_t i = 0; i < before_subrecords.size(); ++i) {
    EXPECT_NE(after_record->subrecords[i].signature, dest_sig);
    EXPECT_EQ(after_record->subrecords[i].signature, before_subrecords[i].signature);
    EXPECT_EQ(after_record->subrecords[i].data, before_subrecords[i].data);
  }
  EXPECT_EQ(plugin.original_range.empty(), before_plugin_range.empty());
  EXPECT_EQ(plugin.original_range.offset, before_plugin_range.offset);
  EXPECT_EQ(plugin.original_range.size, before_plugin_range.size);
  EXPECT_EQ(after_record->original_range.empty(), before_record_range.empty());
  EXPECT_EQ(after_record->original_range.offset, before_record_range.offset);
  EXPECT_EQ(after_record->original_range.size, before_record_range.size);

  // Sanity check: a valid value with create_missing = true does create DEST on this record.
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *field, 0, "100", true), fo4::ScalarMutationStatus::updated);
  const auto* created_record = fo4::find_record(plugin, key);
  ASSERT_NE(created_record, nullptr);
  EXPECT_EQ(created_record->subrecords.size(), before_subrecords.size() + 1);
}
