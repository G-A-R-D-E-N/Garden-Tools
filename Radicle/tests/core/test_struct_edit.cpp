#include "fo4/checks/struct_edit.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/xedit_conflict_priorities.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using Bytes = std::vector<std::byte>;
using Subs = std::vector<std::pair<std::string_view, Bytes>>;

Bytes bytes_of(std::initializer_list<int> values) {
  Bytes out;
  for (const int value : values) out.push_back(std::byte{static_cast<std::uint8_t>(value)});
  return out;
}

Bytes zeros(std::size_t count) { return Bytes(count, std::byte{0}); }

Bytes u32_bytes(std::uint32_t value) {
  Bytes out(4);
  std::memcpy(out.data(), &value, 4);
  return out;
}

fo4::Plugin plugin_with(std::string_view record, const Subs& subs) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, record, 0);
  const auto begin = fo4::test::begin_record(out, record, 0, 0x800);
  for (const auto& [signature, data] : subs) fo4::test::write_subrecord(out, signature, data);
  fo4::test::end_record(out, begin);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Patch.esp");
}

fo4::FormKey key_of(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Patch.esp"), fo4::LocalFormId{local}};
}

fo4::FormKey key() { return key_of(0x800); }

fo4::Signature sig(std::string_view text) { return fo4::Signature::from_string(text); }

std::string layout(const fo4::Plugin& plugin) {
  std::string out;
  for (const auto& sub : fo4::find_record(plugin, key())->subrecords) {
    if (!out.empty()) out += ' ';
    out += sub.signature.to_string();
  }
  return out;
}

const Bytes& data_of(const fo4::Plugin& plugin, std::string_view signature, std::size_t ordinal = 0) {
  std::size_t seen = 0;
  for (const auto& sub : fo4::find_record(plugin, key())->subrecords) {
    if (sub.signature == sig(signature) && seen++ == ordinal) return sub.data;
  }
  ADD_FAILURE() << signature << " not found";
  static const Bytes none;
  return none;
}

fo4::StructEditStatus next(fo4::Plugin& plugin, std::string_view signature, std::size_t ordinal = 0,
                           bool previous = false) {
  return fo4::change_record_union_member(plugin, key(), sig(signature), ordinal, previous);
}

}  // namespace

TEST(StructEdit, ResetGrowsATruncatedStructToXeditDefaults) {
  auto plugin = plugin_with("COBJ", {{"INTV", bytes_of({5, 0})}});
  EXPECT_TRUE(fo4::can_reset_record_struct(plugin, key(), sig("INTV"), 0));
  EXPECT_EQ(fo4::reset_record_struct(plugin, key(), sig("INTV"), 0), fo4::StructEditStatus::updated);
  EXPECT_EQ(data_of(plugin, "INTV"), bytes_of({1, 0, 0, 0}));
  EXPECT_EQ(fo4::reset_record_struct(plugin, key(), sig("INTV"), 0), fo4::StructEditStatus::unchanged);

  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(data_of(reread, "INTV"), bytes_of({1, 0, 0, 0}));
}

TEST(StructEdit, ResetWritesEveryNonZeroMemberDefault) {
  auto camera = plugin_with("CAMS", {{"DATA", Bytes(20, std::byte{0x7F})}});
  ASSERT_EQ(fo4::reset_record_struct(camera, key(), sig("DATA"), 0), fo4::StructEditStatus::updated);
  Bytes expected = zeros(64);
  expected[0] = std::byte{2};
  expected[4] = std::byte{2};
  expected[27] = std::byte{0x3F};
  expected[26] = std::byte{0x80};
  EXPECT_EQ(data_of(camera, "DATA"), expected);

  auto stat = plugin_with("STAT", {{"DNAM", Bytes(16, std::byte{0xFF})}});
  ASSERT_EQ(fo4::reset_record_struct(stat, key(), sig("DNAM"), 0), fo4::StructEditStatus::updated);
  EXPECT_EQ(data_of(stat, "DNAM").size(), 16u);
  EXPECT_EQ(data_of(stat, "DNAM")[3], std::byte{0x42});
  EXPECT_EQ(data_of(stat, "DNAM")[4], std::byte{0});

  auto crime = plugin_with("FACT", {{"CRVA", Bytes(12, std::byte{9})}});
  ASSERT_EQ(fo4::reset_record_struct(crime, key(), sig("CRVA"), 0), fo4::StructEditStatus::updated);
  EXPECT_EQ(data_of(crime, "CRVA").size(), 20u);
  EXPECT_EQ(data_of(crime, "CRVA")[0], std::byte{1});
  EXPECT_EQ(data_of(crime, "CRVA")[1], std::byte{1});
  EXPECT_EQ(data_of(crime, "CRVA")[2], std::byte{0});
}

TEST(StructEdit, ResetIsRefusedForStructsXeditDoesNotMarkOptional) {
  auto plugin = plugin_with("AMMO", {{"DNAM", Bytes(16, std::byte{1})}, {"DATA", Bytes(8, std::byte{1})}});
  EXPECT_FALSE(fo4::can_reset_record_struct(plugin, key(), sig("DNAM"), 0));
  EXPECT_EQ(fo4::reset_record_struct(plugin, key(), sig("DNAM"), 0), fo4::StructEditStatus::unsupported);
  EXPECT_TRUE(fo4::can_reset_record_struct(plugin, key(), sig("DATA"), 0));
  EXPECT_FALSE(fo4::can_reset_record_struct(plugin, key(), sig("DATA"), 1));
  EXPECT_EQ(fo4::reset_record_struct(plugin, key(), sig("DATA"), 1), fo4::StructEditStatus::subrecord_missing);
  EXPECT_EQ(fo4::reset_record_struct(plugin, key_of(0x801), sig("DATA"), 0),
            fo4::StructEditStatus::record_missing);
}

TEST(StructEdit, EveryOptionalStructHasAResetDefault) {
  for (const auto& rule : fo4::xedit_optional_structs()) {
    auto plugin = plugin_with(rule.record.view(), {{rule.subrecord.view(), zeros(rule.offset)}});
    EXPECT_TRUE(fo4::can_reset_record_struct(plugin, key(), rule.subrecord, 0))
        << rule.record.view() << " " << rule.subrecord.view();
    EXPECT_EQ(fo4::reset_record_struct(plugin, key(), rule.subrecord, 0), fo4::StructEditStatus::updated)
        << rule.record.view() << " " << rule.subrecord.view();
    EXPECT_GT(data_of(plugin, rule.subrecord.view()).size(), rule.offset)
        << rule.record.view() << " " << rule.subrecord.view();
  }
}

TEST(StructEdit, ReferenceAliasFillTypeCyclesAndWraps) {
  auto plugin = plugin_with("QUST", {{"ALST", u32_bytes(1)}, {"ALID", bytes_of({'A', 0})},
                                      {"ALFR", u32_bytes(0x123)}, {"ALED", {}}});
  EXPECT_TRUE(fo4::can_change_record_union_member(plugin, key(), sig("ALFR"), 0));
  ASSERT_EQ(next(plugin, "ALFR"), fo4::StructEditStatus::updated);
  EXPECT_EQ(layout(plugin), "ALST ALID ALUA ALED");
  EXPECT_EQ(data_of(plugin, "ALUA"), zeros(4));
  ASSERT_EQ(next(plugin, "ALUA"), fo4::StructEditStatus::updated);
  EXPECT_EQ(layout(plugin), "ALST ALID ALFA ALRT ALED");
  ASSERT_EQ(next(plugin, "ALFA", 0, true), fo4::StructEditStatus::updated);
  EXPECT_EQ(layout(plugin), "ALST ALID ALUA ALED");
  ASSERT_EQ(next(plugin, "ALUA", 0, true), fo4::StructEditStatus::updated);
  ASSERT_EQ(next(plugin, "ALFR", 0, true), fo4::StructEditStatus::updated);
  EXPECT_EQ(layout(plugin), "ALST ALID ALFE ALFD ALED");
  ASSERT_EQ(next(plugin, "ALFD"), fo4::StructEditStatus::updated);
  EXPECT_EQ(layout(plugin), "ALST ALID ALFR ALED");
}

TEST(StructEdit, ReferenceAliasFillTypeCycleVisitsEveryMemberAndReturns) {
  auto plugin = plugin_with("QUST", {{"ALST", u32_bytes(1)}, {"ALID", bytes_of({'A', 0})}, {"ALFR", u32_bytes(1)}, {"ALED", {}}});
  const char* expected[] = {"ALST ALID ALUA ALED",           "ALST ALID ALFA ALRT ALED", "ALST ALID ALEQ ALEA ALED",
                            "ALST ALID ALCO ALCA ALCL ALED", "ALST ALID ALNA ALNT ALED", "ALST ALID ALCC ALED",
                            "ALST ALID ALFE ALFD ALED",      "ALST ALID ALFR ALED"};
  const char* head[] = {"ALFR", "ALUA", "ALFA", "ALEQ", "ALCO", "ALNA", "ALCC", "ALFE"};
  for (std::size_t step = 0; step < 8; ++step) {
    ASSERT_EQ(next(plugin, head[step]), fo4::StructEditStatus::updated) << step;
    EXPECT_EQ(layout(plugin), expected[step]) << step;
  }
  for (std::size_t step = 8; step-- > 0;) {
    ASSERT_EQ(next(plugin, head[(step + 1) % 8], 0, true), fo4::StructEditStatus::updated) << step;
  }
  EXPECT_EQ(layout(plugin), "ALST ALID ALFR ALED");
}

TEST(StructEdit, SharedSignaturesFollowTheAliasKind) {
  auto reference = plugin_with("QUST", {{"ALST", u32_bytes(1)}, {"ALFA", u32_bytes(2)}, {"ALRT", u32_bytes(3)}, {"ALED", {}}});
  ASSERT_EQ(next(reference, "ALFA", 0, true), fo4::StructEditStatus::updated);
  EXPECT_EQ(layout(reference), "ALST ALUA ALED");

  auto location = plugin_with("QUST", {{"ALLS", u32_bytes(1)}, {"ALFA", u32_bytes(2)}, {"KNAM", u32_bytes(3)}, {"ALED", {}}});
  ASSERT_EQ(next(location, "ALFA", 0, true), fo4::StructEditStatus::updated);
  EXPECT_EQ(layout(location), "ALLS ALFL ALED");
  ASSERT_EQ(next(location, "ALFL", 0, true), fo4::StructEditStatus::updated);
  EXPECT_EQ(layout(location), "ALLS ALFE ALFD ALED");
}

TEST(StructEdit, NearAliasAndClosestToKeepTheAlias) {
  auto plugin = plugin_with("QUST", {{"ALST", u32_bytes(1)}, {"ALNA", u32_bytes(7)}, {"ALNT", u32_bytes(1)}, {"ALED", {}}});
  ASSERT_EQ(next(plugin, "ALNA"), fo4::StructEditStatus::updated);
  EXPECT_EQ(layout(plugin), "ALST ALCC ALED");
  EXPECT_EQ(data_of(plugin, "ALCC"), u32_bytes(7));
  ASSERT_EQ(next(plugin, "ALCC", 0, true), fo4::StructEditStatus::updated);
  EXPECT_EQ(layout(plugin), "ALST ALNA ALNT ALED");
  EXPECT_EQ(data_of(plugin, "ALNA"), u32_bytes(7));
  EXPECT_EQ(data_of(plugin, "ALNT"), zeros(4));
}

TEST(StructEdit, AliasSubrecordsOutsideAnAliasOrInOtherUnionsAreRefused) {
  auto plugin = plugin_with("QUST", {{"ALST", u32_bytes(1)}, {"ALED", {}}, {"ALFR", u32_bytes(1)}});
  EXPECT_FALSE(fo4::can_change_record_union_member(plugin, key(), sig("ALFR"), 0));
  EXPECT_EQ(next(plugin, "ALFR"), fo4::StructEditStatus::unsupported);

  auto location = plugin_with("QUST", {{"ALLS", u32_bytes(1)}, {"ALCC", u32_bytes(1)}});
  EXPECT_FALSE(fo4::can_change_record_union_member(location, key(), sig("ALCC"), 0));

  auto collection = plugin_with("QUST", {{"ALCS", u32_bytes(1)}, {"ALMI", bytes_of({1})}});
  EXPECT_FALSE(fo4::can_change_record_union_member(collection, key(), sig("ALMI"), 0));
  EXPECT_EQ(next(plugin, "ALFR", 3), fo4::StructEditStatus::subrecord_missing);
}

TEST(StructEdit, PlacedReferenceCurrentSwitchesBetweenReferenceAndCell) {
  auto plugin = plugin_with("REFR", {{"XCZR", u32_bytes(5)}, {"XCZA", bytes_of({1, 2})}, {"DATA", zeros(24)}});
  ASSERT_EQ(next(plugin, "XCZR"), fo4::StructEditStatus::updated);
  EXPECT_EQ(layout(plugin), "XCZC XCZA DATA");
  EXPECT_EQ(data_of(plugin, "XCZC"), zeros(4));
  ASSERT_EQ(next(plugin, "XCZC", 0, true), fo4::StructEditStatus::updated);
  EXPECT_EQ(layout(plugin), "XCZR XCZA DATA");
  EXPECT_EQ(data_of(plugin, "XCZA"), bytes_of({1, 2}));
}

TEST(StructEdit, LandLayerKeepsTheHeaderAndDropsOrOmitsTheAlphaData) {
  const auto header = bytes_of({1, 2, 3, 4, 5, 6, 7, 8});
  auto plugin = plugin_with("LAND", {{"BTXT", header}, {"ATXT", header}, {"VTXT", bytes_of({9, 9, 9, 9, 9, 9, 9, 9})}});
  ASSERT_EQ(next(plugin, "BTXT"), fo4::StructEditStatus::updated);
  EXPECT_EQ(layout(plugin), "ATXT ATXT VTXT");
  EXPECT_EQ(data_of(plugin, "ATXT", 0), header);
  ASSERT_EQ(next(plugin, "VTXT"), fo4::StructEditStatus::updated);
  EXPECT_EQ(layout(plugin), "ATXT BTXT");
  EXPECT_EQ(data_of(plugin, "BTXT"), header);
}

TEST(StructEdit, ChangedRecordsSurviveAWriteAndReread) {
  auto plugin = plugin_with("REFR", {{"XCZR", u32_bytes(5)}});
  ASSERT_EQ(next(plugin, "XCZR"), fo4::StructEditStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(layout(reread), "XCZC");
}
