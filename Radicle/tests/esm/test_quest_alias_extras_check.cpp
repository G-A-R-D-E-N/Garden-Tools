#include "fo4/forms/quest_alias_extras_check.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

constexpr std::uint32_t k_keyword = 0x800;
constexpr std::uint32_t k_item = 0x801;
constexpr std::uint32_t k_npc = 0x802;
constexpr std::uint32_t k_global = 0x803;
constexpr std::uint32_t k_list = 0x804;
constexpr std::uint32_t k_message = 0x805;
constexpr std::uint32_t k_faction = 0x806;

std::vector<std::byte> base_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(7);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const std::array<std::pair<std::string_view, std::uint32_t>, 7> records{{
      {"KYWD", k_keyword},
      {"MISC", k_item},
      {"NPC_", k_npc},
      {"GLOB", k_global},
      {"FLST", k_list},
      {"MESG", k_message},
      {"FACT", k_faction},
  }};
  for (const auto& [signature, form_id] : records) {
    const auto group = fo4::test::begin_group(out, signature, 0);
    const auto record = fo4::test::begin_record(out, signature, 0, form_id);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}

std::vector<std::byte> pack(std::initializer_list<std::uint32_t> words) {
  std::vector<std::byte> bytes(words.size() * 4);
  std::size_t offset = 0;
  for (const auto word : words) {
    std::memcpy(bytes.data() + offset, &word, 4);
    offset += 4;
  }
  return bytes;
}

fo4::Subrecord member(std::string_view signature, std::vector<std::byte> data) {
  return fo4::Subrecord{fo4::Signature::from_string(signature), std::move(data)};
}

std::uint32_t bits(float value) {
  std::uint32_t raw = 0;
  std::memcpy(&raw, &value, 4);
  return raw;
}

struct Fixture {
  fo4::Plugin plugin = fo4::read_plugin(base_plugin(), "Base.esp");
  std::array<const fo4::Plugin*, 1> order{&plugin};
  fo4::ConflictGraph graph = fo4::ConflictGraph::build(order);

  std::optional<std::string> check(const std::vector<fo4::Subrecord>& members) const {
    return fo4::forms::quest_alias_extras_unrepresentable(members, plugin, graph);
  }
};

}

TEST(QuestAliasExtrasCheck, AcceptsAFullOrderedExtrasBlock) {
  const Fixture fixture;
  const std::vector<fo4::Subrecord> members{
      member("ALST", pack({1})),
      member("KSIZ", pack({1})),
      member("KWDA", pack({k_keyword})),
      member("COCT", pack({2})),
      member("CNTO", pack({k_item, 3})),
      member("COED", pack({k_npc, k_global, bits(1.0f)})),
      member("CNTO", pack({k_item, 1})),
      member("COED", pack({0, 0, bits(0.5f)})),
      member("SPOR", pack({k_list})),
      member("ALLA", pack({k_keyword, 4})),
      member("ALDN", pack({k_message})),
      member("ALFC", pack({k_faction})),
      member("ALFC", pack({k_faction})),
      member("VTCK", pack({k_npc})),
      member("ALED", {}),
      member("KSIZ", pack({7})),
  };
  EXPECT_EQ(fixture.check(members), std::nullopt);
}

TEST(QuestAliasExtrasCheck, NamesTheFirstUnrepresentableMember) {
  const Fixture fixture;
  const auto check = [&](std::vector<fo4::Subrecord> members) {
    return fixture.check(members).value_or("");
  };
  EXPECT_EQ(check({member("KSIZ", pack({1}))}), "existing QUST alias KSIZ is missing KWDA");
  EXPECT_EQ(check({member("KSIZ", pack({2})), member("KWDA", pack({k_keyword}))}),
            "existing QUST alias KSIZ does not match KWDA");
  EXPECT_EQ(check({member("KSIZ", pack({1})), member("KWDA", pack({k_item}))}),
            "existing QUST alias keywords is a MISC, which this adapter cannot reconstruct");
  EXPECT_EQ(check({member("KWDA", pack({k_keyword}))}), "existing QUST alias KWDA is missing KSIZ");
  EXPECT_EQ(check({member("COCT", pack({1})), member("CNTO", pack({k_keyword, 1}))}),
            "existing QUST alias items is a KYWD, but this slot holds an item");
  EXPECT_EQ(check({member("COCT", pack({1})), member("CNTO", pack({k_item, 0}))}),
            "existing QUST alias item count must be at least 1");
  EXPECT_EQ(check({member("COCT", pack({1})), member("CNTO", pack({k_item, 1})),
                   member("COED", pack({0, 5, bits(1.0f)}))}),
            "existing QUST alias item extra unused owner data cannot be reconstructed");
  EXPECT_EQ(check({member("COCT", pack({1})), member("CNTO", pack({k_item, 1})),
                   member("COED", pack({k_npc, k_list, bits(1.0f)}))}),
            "existing QUST alias item extra global is a FLST, which this adapter cannot reconstruct");
  EXPECT_EQ(check({member("COED", pack({0, 0, 0}))}), "existing QUST alias COED is missing preceding CNTO");
  EXPECT_EQ(check({member("ALDN", pack({k_message})), member("SPOR", pack({k_list}))}),
            "existing QUST alias extra members are out of order");
  EXPECT_EQ(check({member("ALDN", pack({0}))}), "existing QUST alias displayName is null");
  EXPECT_EQ(check({member("ALDN", pack({0x9999}))}),
            "existing QUST alias displayName does not resolve to a loaded record");
  EXPECT_EQ(check({member("ALLA", pack({k_keyword}))}),
            "existing QUST alias linked aliases cannot be reconstructed");
  EXPECT_EQ(check({member("ALPC", pack({k_list, 0}))}), "existing QUST alias packages cannot be reconstructed");
  EXPECT_EQ(check({member("ALSP", pack({k_keyword})), member("XNAM", pack({1}))}),
            "existing QUST alias spells is a KYWD, which this adapter cannot reconstruct");
  EXPECT_EQ(check({member("ALFC", pack({k_faction})), member("XNAM", pack({1}))}),
            "existing QUST alias has unsupported member XNAM");
}
