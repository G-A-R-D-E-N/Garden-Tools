#include "fo4/save/papyrus_section.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <span>
#include <string>
#include <vector>

namespace {

namespace save = fo4::save;

void put_u8(std::vector<std::byte>& out, std::uint32_t value) { out.push_back(static_cast<std::byte>(value & 0xFFU)); }

void put_u16(std::vector<std::byte>& out, std::uint32_t value) {
  put_u8(out, value & 0xFFU);
  put_u8(out, (value >> 8) & 0xFFU);
}

void put_u32(std::vector<std::byte>& out, std::uint32_t value) {
  put_u16(out, value & 0xFFFFU);
  put_u16(out, value >> 16);
}

void put_u64(std::vector<std::byte>& out, std::uint64_t value) {
  put_u32(out, static_cast<std::uint32_t>(value & 0xFFFFFFFFULL));
  put_u32(out, static_cast<std::uint32_t>(value >> 32));
}

void put_wstring(std::vector<std::byte>& out, const std::string& text) {
  put_u16(out, static_cast<std::uint32_t>(text.size()));
  for (const char ch : text) put_u8(out, static_cast<unsigned char>(ch));
}

std::vector<std::byte> build_section() {
  std::vector<std::byte> out;
  put_u16(out, 3U);

  const std::vector<std::string> strings = {"", "TestScript", "ObjectReference", "Bool", "::Test_var"};
  put_u32(out, static_cast<std::uint32_t>(strings.size()));
  for (const auto& text : strings) put_wstring(out, text);

  const std::uint32_t empty = 0;
  const std::uint32_t test_script = 1;
  const std::uint32_t object_reference = 2;
  const std::uint32_t bool_type = 3;
  const std::uint32_t test_var = 4;
  const std::uint32_t one_script = 1;
  const std::uint32_t one_struct = 1;
  const std::uint32_t one_member = 1;

  put_u32(out, one_script);
  put_u32(out, one_struct);
  put_u32(out, test_script);
  put_u32(out, object_reference);
  put_u32(out, one_member);
  put_u32(out, test_var);
  put_u32(out, bool_type);
  put_u32(out, test_script);
  put_u32(out, one_member);
  put_u32(out, test_var);
  put_u32(out, bool_type);

  put_u32(out, 1U);
  put_u64(out, 0x000000016F8D3A90ULL);
  put_u32(out, test_script);
  put_u16(out, 0x03U);
  put_u16(out, empty);
  put_u8(out, 1U);
  put_u8(out, 2U);
  put_u8(out, 3U);
  put_u8(out, 1U);
  put_u8(out, 0xAAU);

  put_u32(out, 1U);
  put_u64(out, 0x00000001721BBB20ULL);
  put_u32(out, test_script);

  put_u32(out, 1U);
  put_u64(out, 0x0000000133334444ULL);
  put_u32(out, test_script);

  put_u32(out, 1U);
  put_u64(out, 0x0000000155556666ULL);
  put_u8(out, 1U);
  put_u32(out, object_reference);
  put_u32(out, 3U);

  put_u32(out, 77U);
  put_u32(out, 1U);
  put_u32(out, 5U);
  put_u8(out, 2U);

  put_u8(out, 0xDEU);
  put_u8(out, 0xADU);
  put_u8(out, 0xBEU);
  put_u8(out, 0xEFU);
  return out;
}

}

TEST(PapyrusSectionV3, ReadsScriptsInstancesReferencesAndStrings) {
  const auto section = build_section();
  save::PapyrusSection parsed;
  std::string error;
  ASSERT_TRUE(save::parse_papyrus_section(section, parsed, error)) << error;

  EXPECT_EQ(parsed.header_version, 3U);
  ASSERT_EQ(parsed.strings.size(), 5U);
  EXPECT_EQ(parsed.strings[0], "");
  EXPECT_EQ(parsed.strings[1], "TestScript");

  ASSERT_EQ(parsed.scripts.size(), 1U);
  EXPECT_EQ(parsed.scripts[0].name, "TestScript");
  EXPECT_EQ(parsed.scripts[0].type, "ObjectReference");
  ASSERT_EQ(parsed.scripts[0].members.size(), 1U);
  EXPECT_EQ(parsed.scripts[0].members[0].name, "::Test_var");
  EXPECT_EQ(parsed.scripts[0].members[0].type, "Bool");

  ASSERT_EQ(parsed.instances.size(), 1U);
  EXPECT_EQ(parsed.instances[0].id, 0x000000016F8D3A90ULL);
  EXPECT_EQ(parsed.instances[0].script_name, "TestScript");
  EXPECT_EQ(parsed.instances[0].unknown_flags, 0x03U);
  EXPECT_EQ(parsed.instances[0].ref_id[2], 3U);
  EXPECT_EQ(parsed.instances[0].used, 1U);

  ASSERT_EQ(parsed.references.size(), 1U);
  EXPECT_EQ(parsed.references[0].id, 0x00000001721BBB20ULL);
  EXPECT_EQ(parsed.references[0].type_name, "TestScript");

  ASSERT_EQ(parsed.arrays.size(), 1U);
  EXPECT_EQ(parsed.arrays[0].id, 0x0000000155556666ULL);
  EXPECT_EQ(parsed.arrays[0].element_type, 1U);
  EXPECT_EQ(parsed.arrays[0].ref_type_name, "ObjectReference");
  EXPECT_EQ(parsed.arrays[0].length, 3U);

  EXPECT_EQ(parsed.next_runtime_id, 77U);
  ASSERT_EQ(parsed.active_threads.size(), 1U);
  EXPECT_EQ(parsed.active_threads[0].thread_id, 5U);

  ASSERT_EQ(parsed.trailing_data.size(), 4U);
  EXPECT_EQ(parsed.trailing_data[0], std::byte{0xDE});
  EXPECT_EQ(parsed.trailing_data[3], std::byte{0xEF});
}

TEST(PapyrusSectionV3, EveryTruncationFailsCleanly) {
  const auto section = build_section();
  const std::size_t tables_end = section.size() - 4U;
  for (std::size_t length = 0; length < tables_end; ++length) {
    save::PapyrusSection parsed;
    std::string error;
    EXPECT_FALSE(save::parse_papyrus_section(std::span<const std::byte>(section.data(), length), parsed, error))
        << length << " " << error;
  }
}

TEST(PapyrusSectionV3, RejectsStringIndexPastTheTable) {
  auto section = build_section();

  std::size_t offset = 2U;
  std::uint32_t string_count = 0;
  std::memcpy(&string_count, section.data() + offset, 4);
  offset += 4U;
  for (std::uint32_t i = 0; i < string_count; ++i) {
    std::uint16_t length = 0;
    std::memcpy(&length, section.data() + offset, 2);
    offset += 2U + length;
  }
  offset += 8U;
  section[offset] = std::byte{0xFF};
  section[offset + 1] = std::byte{0xFF};

  save::PapyrusSection parsed;
  std::string error;
  EXPECT_FALSE(save::parse_papyrus_section(section, parsed, error));
  EXPECT_NE(error.find("string table index out of range"), std::string::npos) << error;
}
