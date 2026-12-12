#include "fo4/forms/material_swap_edit.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin/writer.hpp"
#include "condition_scope_fixture.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <limits>
#include <string>
#include <string_view>
#include <vector>

namespace {

using Bytes = std::vector<std::byte>;
using fo4::forms::MaterialSwapContents;
using fo4::forms::MaterialSwapEntry;
using fo4::forms::MaterialSwapWrite;
using fo4::test::scope::Body;
using fo4::test::scope::zstring;

fo4::FormKey swap_key() { return fo4::FormKey::parse("000800:Cond.esp"); }

Bytes f32_bytes(float value) {
  fo4::test::ByteWriter out;
  out.f32(value);
  return out.bytes;
}

fo4::Plugin reparse(const fo4::Plugin& plugin) {
  return fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
}

std::vector<std::string> signatures(const fo4::Plugin& plugin) {
  std::vector<std::string> out;
  for (const auto& subrecord : fo4::find_record(plugin, swap_key())->subrecords) out.push_back(subrecord.signature.to_string());
  return out;
}

Body two_substitutions() {
  return {{"FNAM", zstring("Props")},
          {"BNAM", zstring("Props\\Box.BGSM")}, {"SNAM", zstring("Props\\BoxRust.BGSM")}, {"CNAM", f32_bytes(0.5f)},
          {"BNAM", zstring("Props\\Lid.BGSM")}, {"FNAM", zstring("Old")}};
}

}  // namespace

// Detects: the reader must group SNAM, FNAM and CNAM under the BNAM before them and keep the record FNAM apart.
TEST(MaterialSwapEdit, ReadsSubstitutionsWithOptionalMembersAndTheTreeFolder) {
  const auto plugin = fo4::test::scope::make_plugin("MSWP", two_substitutions());
  const auto read = fo4::forms::read_material_swap(*fo4::find_record(plugin, swap_key()));
  ASSERT_TRUE(read.has_value());
  EXPECT_EQ(read->tree_folder, std::optional<std::string>{"Props"});
  ASSERT_EQ(read->substitutions.size(), 2u);
  EXPECT_EQ(read->substitutions[0].original, "Props\\Box.BGSM");
  EXPECT_EQ(read->substitutions[0].replacement, std::optional<std::string>{"Props\\BoxRust.BGSM"});
  EXPECT_EQ(read->substitutions[0].color_remapping_index, std::optional<float>{0.5f});
  EXPECT_FALSE(read->substitutions[0].folder.has_value());
  EXPECT_FALSE(read->substitutions[1].replacement.has_value());
  EXPECT_EQ(read->substitutions[1].folder, std::optional<std::string>{"Old"});
}

// Detects: a repeated member inside one substitution or a stray subrecord after the first BNAM must not read as a valid list.
TEST(MaterialSwapEdit, RefusesToReadAnUnexpectedLayout) {
  const auto repeated = fo4::test::scope::make_plugin(
      "MSWP", {{"BNAM", zstring("a")}, {"SNAM", zstring("b")}, {"SNAM", zstring("c")}});
  EXPECT_FALSE(fo4::forms::read_material_swap(*fo4::find_record(repeated, swap_key())).has_value());
  const auto stray = fo4::test::scope::make_plugin("MSWP", {{"BNAM", zstring("a")}, {"DATA", Bytes(4)}});
  EXPECT_FALSE(fo4::forms::read_material_swap(*fo4::find_record(stray, swap_key())).has_value());
}

// Detects: the writer must replace every substitution and the tree folder, keep EDID first and survive a save round trip.
TEST(MaterialSwapEdit, ReplacesTheWholeListAndTheTreeFolder) {
  auto plugin = fo4::test::scope::make_plugin("MSWP", two_substitutions());
  MaterialSwapContents contents;
  contents.tree_folder = "Props\\New";
  contents.substitutions.push_back(MaterialSwapEntry{"Props\\Crate.BGSM", "Props\\CrateGreen.BGSM", std::nullopt, 1.0f});
  EXPECT_EQ(fo4::forms::set_material_swap(plugin, swap_key(), contents), MaterialSwapWrite::written);
  const auto after = reparse(plugin);
  EXPECT_EQ(signatures(after), (std::vector<std::string>{"EDID", "FNAM", "BNAM", "SNAM", "CNAM"}));
  const auto read = fo4::forms::read_material_swap(*fo4::find_record(after, swap_key()));
  ASSERT_TRUE(read.has_value());
  EXPECT_EQ(read->tree_folder, std::optional<std::string>{"Props\\New"});
  ASSERT_EQ(read->substitutions.size(), 1u);
  EXPECT_EQ(read->substitutions[0].replacement, std::optional<std::string>{"Props\\CrateGreen.BGSM"});
  EXPECT_EQ(read->substitutions[0].color_remapping_index, std::optional<float>{1.0f});
}

// Detects: an absent tree folder must drop the record FNAM, and a new one must go after EDID when there was none.
TEST(MaterialSwapEdit, AddsAndRemovesTheTreeFolder) {
  auto plugin = fo4::test::scope::make_plugin("MSWP", {{"BNAM", zstring("a")}});
  MaterialSwapContents contents;
  contents.tree_folder = "Folder";
  contents.substitutions.push_back(MaterialSwapEntry{"a", std::nullopt, std::nullopt, std::nullopt});
  ASSERT_EQ(fo4::forms::set_material_swap(plugin, swap_key(), contents), MaterialSwapWrite::written);
  EXPECT_EQ(signatures(plugin), (std::vector<std::string>{"EDID", "FNAM", "BNAM"}));
  contents.tree_folder.reset();
  contents.substitutions.clear();
  ASSERT_EQ(fo4::forms::set_material_swap(plugin, swap_key(), contents), MaterialSwapWrite::written);
  EXPECT_EQ(signatures(reparse(plugin)), (std::vector<std::string>{"EDID"}));
}

// Detects: bad input and other record types must be refused without changing the record.
TEST(MaterialSwapEdit, RefusesBadInputWithoutChangingTheRecord) {
  auto plugin = fo4::test::scope::make_plugin("MSWP", two_substitutions());
  const auto before = signatures(plugin);
  MaterialSwapContents duplicate;
  duplicate.substitutions = {MaterialSwapEntry{"Props\\Box.BGSM", std::nullopt, std::nullopt, std::nullopt},
                             MaterialSwapEntry{"props/box.bgsm", std::nullopt, std::nullopt, std::nullopt}};
  EXPECT_EQ(fo4::forms::set_material_swap(plugin, swap_key(), duplicate), MaterialSwapWrite::duplicate_original);
  MaterialSwapContents empty;
  empty.substitutions = {MaterialSwapEntry{"", std::nullopt, std::nullopt, std::nullopt}};
  EXPECT_EQ(fo4::forms::set_material_swap(plugin, swap_key(), empty), MaterialSwapWrite::invalid_path);
  MaterialSwapContents remap;
  remap.substitutions = {MaterialSwapEntry{"a", std::nullopt, std::nullopt, std::numeric_limits<float>::infinity()}};
  EXPECT_EQ(fo4::forms::set_material_swap(plugin, swap_key(), remap), MaterialSwapWrite::invalid_color_remap);
  EXPECT_EQ(signatures(plugin), before);

  auto stray = fo4::test::scope::make_plugin("MSWP", {{"BNAM", zstring("a")}, {"DATA", Bytes(4)}});
  EXPECT_EQ(fo4::forms::set_material_swap(stray, swap_key(), MaterialSwapContents{}), MaterialSwapWrite::unexpected_layout);
  auto other = fo4::test::scope::make_plugin("MESG", {});
  EXPECT_EQ(fo4::forms::set_material_swap(other, swap_key(), MaterialSwapContents{}), MaterialSwapWrite::unsupported_record);
  EXPECT_EQ(fo4::forms::set_material_swap(other, fo4::FormKey::parse("000999:Cond.esp"), MaterialSwapContents{}),
            MaterialSwapWrite::record_missing);
}
