#include "fo4/patch/item_sorter.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "plugin_bytes.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdio>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

using fo4::patch::SorterRowStatus;
using fo4::patch::SorterStyle;

constexpr const char* kMaster = "Master.esm";
constexpr const char* kMod = "Mod.esp";
constexpr const char* kLoc = "Loc.esp";

constexpr std::uint32_t kKwChem = 0x800;
constexpr std::uint32_t kKwRifle = 0x801;
constexpr std::uint32_t kKwPower = 0x802;
constexpr std::uint32_t kKwBobble = 0x803;
constexpr std::uint32_t kKwMag = 0x804;

struct Sub {
  std::string sig;
  std::vector<std::byte> data;
};

struct Item {
  std::string type;
  std::uint32_t id;
  std::vector<Sub> subs;
};

std::vector<std::byte> zstr(std::string_view text) {
  std::vector<std::byte> out;
  for (const char c : text) out.push_back(std::byte{static_cast<std::uint8_t>(c)});
  out.push_back(std::byte{0});
  return out;
}

std::vector<std::byte> u32s(std::initializer_list<std::uint32_t> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}

std::vector<std::byte> zeros(std::size_t size) { return std::vector<std::byte>(size, std::byte{0}); }

Sub edid(std::string_view text) { return {"EDID", zstr(text)}; }
Sub full(std::string_view text) { return {"FULL", zstr(text)}; }
Sub kwda(std::initializer_list<std::uint32_t> keys) { return {"KWDA", u32s(keys)}; }

Sub enit(std::uint32_t flags) {
  fo4::test::ByteWriter out;
  out.i32(10);
  out.u32(flags);
  out.u32(0);
  out.f32(0.0f);
  out.u32(0);
  return {"ENIT", out.bytes};
}

Sub weap_dnam(std::uint8_t animation) {
  auto data = zeros(132);
  data[54] = std::byte{animation};
  return {"DNAM", data};
}

Sub book_dnam(std::uint8_t flags) {
  auto data = zeros(13);
  data[0] = std::byte{flags};
  return {"DNAM", data};
}

std::vector<std::byte> plugin_with(std::uint32_t tes4_flags, const std::vector<std::string>& masters,
                                   const std::vector<Item>& items) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::make_tes4_plugin(tes4_flags, 1.0f, masters);
  out.raw(std::span<const std::byte>{tes4});
  std::map<std::string, std::vector<const Item*>> by_type;
  for (const auto& item : items) by_type[item.type].push_back(&item);
  for (const auto& [type, list] : by_type) {
    const auto group = fo4::test::begin_group(out, type, 0);
    for (const auto* item : list) {
      const auto record = fo4::test::begin_record(out, type, 0, item->id);
      for (const auto& sub : item->subs) {
        fo4::test::write_subrecord(out, sub.sig, std::span<const std::byte>{sub.data});
      }
      fo4::test::end_record(out, record);
    }
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}

std::vector<Item> master_items() {
  return {
      {"KYWD", kKwChem, {edid("ObjectTypeChem")}},
      {"KYWD", kKwRifle, {edid("WeaponTypeRifle")}},
      {"KYWD", kKwPower, {edid("ArmorTypePower")}},
      {"KYWD", kKwBobble, {edid("BobbleheadKeyword")}},
      {"KYWD", kKwMag, {edid("PerkMagKeyword")}},
      {"ALCH", 0x900, {edid("Jet"), full("Jet"), kwda({kKwChem}), enit(0x10000)}},
      {"ALCH", 0x901, {edid("Cola"), full("Cola"), enit(0x2)}},
      {"ALCH", 0x902, {edid("Stim"), full("Stimpak"), enit(0x10000)}},
      {"ALCH", 0x903, {edid("Tagged"), full("[Chem] Psycho"), kwda({kKwChem}), enit(0x10000)}},
      {"AMMO", 0x910, {edid("Ammo10mm"), full("10mm Round")}},
      {"ARMO", 0x920, {edid("PAHelmet"), full("T-60 Helmet"), kwda({kKwPower}), {"BOD2", u32s({0x4, 0})}}},
      {"ARMO", 0x921, {edid("VaultSuit"), full("Vault Suit"), {"BOD2", u32s({0x8, 0})}}},
      {"ARMO", 0x922, {edid("Plate"), full("Plate Armor"), {"BOD2", u32s({0x8, 0})}, {"FNAM", u32s({20, 0})}}},
      {"BOOK", 0x930, {edid("Mag1"), full("Grognak"), kwda({kKwMag}), book_dnam(0x10)}},
      {"BOOK", 0x931, {edid("Novel"), full("Novel"), book_dnam(0)}},
      {"KEYM", 0x940, {edid("Key1"), full("Vault Key")}},
      {"MISC", 0x950, {edid("Bobble1"), full("Bobblehead Luck"), kwda({kKwBobble})}},
      {"MISC", 0x951, {edid("Wire"), full("Wire"), {"CVPA", u32s({0x1234, 2})}}},
      {"MISC", 0x952, {edid("Ball"), full("Ball")}},
      {"MISC", 0x953, {edid("Nameless"), {"DATA", zeros(8)}}},
      {"NOTE", 0x960, {edid("Tape"), full("Holotape"), {"DNAM", {std::byte{1}}}}},
      {"WEAP", 0x970, {edid("Rifle1"), full("Hunting Rifle"), kwda({kKwRifle}), weap_dnam(9)}},
      {"WEAP", 0x971, {edid("Fancy"), full("Fancy Rifle"), kwda({kKwRifle}), weap_dnam(9), {"INRD", u32s({0})}}},
      {"WEAP", 0x972, {edid("Grenade1"), full("Frag"), weap_dnam(10)}},
  };
}

struct FakeStrings final : fo4::LocalizedStringLookup {
  std::map<std::uint32_t, std::string> text;

  std::optional<std::string_view> lookup_field(std::size_t, fo4::Signature, fo4::Signature,
                                               std::uint32_t id) const noexcept override {
    const auto found = text.find(id);
    if (found == text.end()) return std::nullopt;
    return std::string_view{found->second};
  }
};

class ItemSorter : public ::testing::Test {
protected:
  void SetUp() override {
    const auto* info = ::testing::UnitTest::GetInstance()->current_test_info();
    root_ = std::filesystem::temp_directory_path() /
            (std::string("radicle_item_sorter_") + info->name() + "_" +
             std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root_);
  }

  void TearDown() override {
    std::error_code error;
    std::filesystem::remove_all(root_, error);
  }

  void write(std::string_view name, const std::vector<std::byte>& bytes) {
    std::ofstream file(root_ / std::string{name}, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }

  fo4::env::Environment load(const std::vector<std::string>& names) {
    std::vector<std::filesystem::path> paths;
    for (const auto& name : names) paths.push_back(root_ / name);
    return fo4::env::Environment::load(paths);
  }

  static std::map<std::string, fo4::patch::SorterRow> by_editor_id(
      const std::vector<fo4::patch::SorterRow>& rows) {
    std::map<std::string, fo4::patch::SorterRow> out;
    for (const auto& row : rows) out.emplace(row.editor_id, row);
    return out;
  }

  static std::string name_of(const fo4::Plugin& plugin, std::uint32_t id) {
    const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(hex(id) + ":" + kMaster));
    if (record == nullptr) return "<missing>";
    const auto* sub = fo4::find_subrecord(*record, fo4::sig_full);
    return sub == nullptr ? "<no FULL>" : fo4::zstring_lossy(sub->data);
  }

  static std::string hex(std::uint32_t id) {
    char buffer[16];
    std::snprintf(buffer, sizeof(buffer), "%06X", id);
    return buffer;
  }

  std::filesystem::path root_;
};

TEST_F(ItemSorter, EachCategoryGetsItsRuleFromRecordFacts) {
  write(kMaster, plugin_with(0, {}, master_items()));
  const auto env = load({kMaster});

  const auto rows = by_editor_id(
      fo4::patch::plan_sorter_rows(env, fo4::patch::default_sorter_rules(), {}));

  const std::vector<std::pair<std::string, std::pair<std::string, std::string>>> expected{
      {"Jet", {"alch_chem", "[Chem] Jet"}},
      {"Cola", {"alch_food", "[Food] Cola"}},
      {"Stim", {"alch_aid", "[Aid] Stimpak"}},
      {"Ammo10mm", {"ammo_other", "[Ammo] 10mm Round"}},
      {"PAHelmet", {"armo_power_armor", "[Power Armor] T-60 Helmet"}},
      {"VaultSuit", {"armo_clothing", "[Clothing] Vault Suit"}},
      {"Plate", {"armo_other", "[Armor] Plate Armor"}},
      {"Mag1", {"book_magazine", "[Magazine] Grognak"}},
      {"Novel", {"book_other", "[Book] Novel"}},
      {"Key1", {"keym_other", "[Key] Vault Key"}},
      {"Bobble1", {"misc_bobblehead", "[Bobblehead] Bobblehead Luck"}},
      {"Wire", {"misc_junk", "[Junk] Wire"}},
      {"Ball", {"misc_other", "[Misc] Ball"}},
      {"Tape", {"note_holotape", "[Holotape] Holotape"}},
      {"Rifle1", {"weap_rifle", "[Rifle] Hunting Rifle"}},
      {"Grenade1", {"weap_grenade", "[Grenade] Frag"}},
  };
  for (const auto& [editor_id, want] : expected) {
    ASSERT_TRUE(rows.count(editor_id)) << editor_id;
    const auto& row = rows.at(editor_id);
    EXPECT_EQ(row.rule_id, want.first) << editor_id;
    EXPECT_EQ(row.status, SorterRowStatus::planned) << editor_id;
    EXPECT_EQ(row.new_name, want.second) << editor_id;
  }
  EXPECT_EQ(rows.at("Jet").old_name, "Jet");
}

TEST_F(ItemSorter, ItemsWithoutANameAreReportedAndKeywordsAreNotItems) {
  write(kMaster, plugin_with(0, {}, master_items()));
  const auto env = load({kMaster});

  const auto rows = by_editor_id(
      fo4::patch::plan_sorter_rows(env, fo4::patch::default_sorter_rules(), {}));

  EXPECT_EQ(rows.at("Nameless").status, SorterRowStatus::no_name);
  EXPECT_EQ(rows.count("ObjectTypeChem"), 0u);
}

TEST_F(ItemSorter, TheStyleChoosesTheTagShape) {
  write(kMaster, plugin_with(0, {}, master_items()));
  const auto env = load({kMaster});
  const auto& rules = fo4::patch::default_sorter_rules();

  fo4::patch::SorterOptions braces;
  braces.style = SorterStyle::icon_braces;
  fo4::patch::SorterOptions parens;
  parens.style = SorterStyle::icon_parens;

  EXPECT_EQ(by_editor_id(fo4::patch::plan_sorter_rows(env, rules, braces)).at("PAHelmet").new_name,
            "{{{PowerArmor}}} T-60 Helmet");
  EXPECT_EQ(by_editor_id(fo4::patch::plan_sorter_rows(env, rules, parens)).at("Jet").new_name,
            "(Chem) Jet");
}

TEST_F(ItemSorter, AnInstanceNamedItemIsReportedAndNeverOverridden) {
  write(kMaster, plugin_with(0, {}, master_items()));
  const auto env = load({kMaster});

  const auto rows = fo4::patch::plan_sorter_rows(env, fo4::patch::default_sorter_rules(), {});
  const auto built = fo4::patch::build_sorter_patch(env, rows, fo4::make_empty_plugin("Sorted.esp"), nullptr);

  EXPECT_EQ(by_editor_id(rows).at("Fancy").status, SorterRowStatus::innr_instance);
  EXPECT_EQ(name_of(built.patch, 0x971), "<missing>");
  EXPECT_EQ(name_of(built.patch, 0x970), "[Rifle] Hunting Rifle");
}

TEST_F(ItemSorter, AnAlreadyTaggedNameIsLeftAlone) {
  write(kMaster, plugin_with(0, {}, master_items()));
  const auto env = load({kMaster});

  const auto rows = by_editor_id(
      fo4::patch::plan_sorter_rows(env, fo4::patch::default_sorter_rules(), {}));

  EXPECT_EQ(rows.at("Tagged").status, SorterRowStatus::already_tagged);
}

TEST_F(ItemSorter, OnlyFullChangesAndTheMastersAreAdded) {
  write(kMaster, plugin_with(0, {}, master_items()));
  const auto env = load({kMaster});
  const auto rows = fo4::patch::plan_sorter_rows(env, fo4::patch::default_sorter_rules(), {});

  const auto built = fo4::patch::build_sorter_patch(env, rows, fo4::make_empty_plugin("Sorted.esp"), nullptr);

  ASSERT_EQ(built.patch.header.masters.size(), 1u);
  EXPECT_EQ(built.patch.header.masters[0].key, fo4::PluginKey::from_filename(kMaster));
  EXPECT_EQ(name_of(built.patch, 0x900), "[Chem] Jet");
  EXPECT_EQ(name_of(built.patch, 0x903), "<missing>");

  const auto* source = fo4::find_record(env.plugin(0), fo4::FormKey::parse("000920:Master.esm"));
  const auto* copy = fo4::find_record(built.patch, fo4::FormKey::parse("000920:Master.esm"));
  ASSERT_NE(source, nullptr);
  ASSERT_NE(copy, nullptr);
  ASSERT_EQ(source->subrecords.size(), copy->subrecords.size());
  for (std::size_t i = 0; i < source->subrecords.size(); ++i) {
    if (source->subrecords[i].signature == fo4::sig_full) continue;
    EXPECT_EQ(source->subrecords[i].data, copy->subrecords[i].data) << source->subrecords[i].signature.to_string();
  }

  const auto reloaded = fo4::read_plugin(fo4::write_plugin(built.patch), "Sorted.esp");
  EXPECT_EQ(name_of(reloaded, 0x921), "[Clothing] Vault Suit");
}

TEST_F(ItemSorter, ASecondRunOverThePatchDoesNotTagAgain) {
  write(kMaster, plugin_with(0, {}, master_items()));
  const auto first_env = load({kMaster});
  const auto first = fo4::patch::plan_sorter_rows(first_env, fo4::patch::default_sorter_rules(), {});
  const auto built = fo4::patch::build_sorter_patch(first_env, first, fo4::make_empty_plugin("Sorted.esp"), nullptr);
  write("Sorted.esp", fo4::write_plugin(built.patch));
  const auto env = load({kMaster, "Sorted.esp"});

  const auto second = fo4::patch::plan_sorter_rows(env, fo4::patch::default_sorter_rules(), {});

  for (const auto& row : second) {
    EXPECT_NE(row.status, SorterRowStatus::planned) << row.editor_id << " would be tagged twice";
  }
  EXPECT_EQ(by_editor_id(second).at("Jet").status, SorterRowStatus::already_tagged);
}

TEST_F(ItemSorter, TheWinningVersionIsTaggedAndKeepsItsOwnData) {
  write(kMaster, plugin_with(0, {}, master_items()));
  write(kMod, plugin_with(0, {kMaster},
                          {{"ALCH", 0x900, {edid("Jet"), full("Jet Plus"), kwda({kKwChem}), enit(0x10000), {"DATA", u32s({0x40000000})}}}}));
  const auto env = load({kMaster, kMod});
  fo4::patch::SorterOptions options;
  options.plugins = {kMod};

  const auto rows = fo4::patch::plan_sorter_rows(env, fo4::patch::default_sorter_rules(), options);
  const auto built = fo4::patch::build_sorter_patch(env, rows, fo4::make_empty_plugin("Sorted.esp"), nullptr);

  ASSERT_EQ(rows.size(), 1u);
  EXPECT_EQ(rows[0].new_name, "[Chem] Jet Plus");
  const auto* copy = fo4::find_record(built.patch, fo4::FormKey::parse("000900:Master.esm"));
  ASSERT_NE(copy, nullptr);
  EXPECT_NE(fo4::find_subrecord(*copy, fo4::Signature::from_string("DATA")), nullptr);
  EXPECT_EQ(name_of(built.patch, 0x900), "[Chem] Jet Plus");
}

TEST_F(ItemSorter, BuildingIntoAPatchThatHoldsARecordSkipsItInsteadOfDuplicating) {
  write(kMaster, plugin_with(0, {}, master_items()));
  const auto env = load({kMaster});
  const auto rows = fo4::patch::plan_sorter_rows(env, fo4::patch::default_sorter_rules(), {});
  auto first = fo4::patch::build_sorter_patch(env, rows, fo4::make_empty_plugin("Sorted.esp"), nullptr);

  const auto again = fo4::patch::build_sorter_patch(env, rows, std::move(first.patch), nullptr);

  EXPECT_EQ(again.written, 0u);
  EXPECT_EQ(again.skipped, first.written);
  EXPECT_EQ(again.patch.header.masters.size(), 1u);
}

TEST_F(ItemSorter, ExcludedRecordsAreLeftOut) {
  write(kMaster, plugin_with(0, {}, master_items()));
  const auto env = load({kMaster});
  fo4::patch::SorterOptions options;
  options.excluded = {"000900:Master.esm"};

  const auto rows = by_editor_id(fo4::patch::plan_sorter_rows(env, fo4::patch::default_sorter_rules(), options));

  EXPECT_EQ(rows.count("Jet"), 0u);
  EXPECT_EQ(rows.count("Cola"), 1u);
}

TEST_F(ItemSorter, ALocalizedPluginIsInlinedIntoTheNonLocalizedPatch) {
  const std::vector<Item> items{
      {"ALCH", 0x800, {edid("LocStim"), {"FULL", u32s({7})}, {"DESC", u32s({8})}, enit(0x10000)}}};
  write(kLoc, plugin_with(0x80, {}, items));
  const auto env = load({kLoc});
  FakeStrings strings;
  strings.text = {{7, "Stimpak"}, {8, "Heals you."}};
  fo4::patch::SorterOptions options;
  options.strings = &strings;

  const auto rows = fo4::patch::plan_sorter_rows(env, fo4::patch::default_sorter_rules(), options);
  const auto built = fo4::patch::build_sorter_patch(env, rows, fo4::make_empty_plugin("Sorted.esp"), &strings);

  ASSERT_EQ(rows.size(), 1u);
  EXPECT_EQ(rows[0].status, SorterRowStatus::planned);
  EXPECT_EQ(rows[0].old_name, "Stimpak");
  const auto* copy = fo4::find_record(built.patch, fo4::FormKey::parse("000800:Loc.esp"));
  ASSERT_NE(copy, nullptr);
  EXPECT_EQ(fo4::zstring_lossy(fo4::find_subrecord(*copy, fo4::sig_full)->data), "[Aid] Stimpak");
  EXPECT_EQ(fo4::zstring_lossy(fo4::find_subrecord(*copy, fo4::Signature::from_string("DESC"))->data),
            "Heals you.");
  EXPECT_FALSE(built.patch.tes4.header.flags.is_localized());
}

TEST_F(ItemSorter, ALocalizedNameWithoutStringTablesIsSkippedWithAReason) {
  const std::vector<Item> items{{"ALCH", 0x800, {edid("LocStim"), {"FULL", u32s({7})}, enit(0x10000)}}};
  write(kLoc, plugin_with(0x80, {}, items));
  const auto env = load({kLoc});

  const auto rows = fo4::patch::plan_sorter_rows(env, fo4::patch::default_sorter_rules(), {});
  const auto built = fo4::patch::build_sorter_patch(env, rows, fo4::make_empty_plugin("Sorted.esp"), nullptr);

  ASSERT_EQ(rows.size(), 1u);
  EXPECT_EQ(rows[0].status, SorterRowStatus::localized_unresolved);
  EXPECT_FALSE(rows[0].reason.empty());
  EXPECT_EQ(built.written, 0u);
}

TEST_F(ItemSorter, ALocalizedDescriptionThatCannotBeReadSkipsTheRecord) {
  const std::vector<Item> items{
      {"ALCH", 0x800, {edid("LocStim"), {"FULL", u32s({7})}, {"DESC", u32s({99})}, enit(0x10000)}}};
  write(kLoc, plugin_with(0x80, {}, items));
  const auto env = load({kLoc});
  FakeStrings strings;
  strings.text = {{7, "Stimpak"}};
  fo4::patch::SorterOptions options;
  options.strings = &strings;

  const auto rows = fo4::patch::plan_sorter_rows(env, fo4::patch::default_sorter_rules(), options);

  ASSERT_EQ(rows.size(), 1u);
  EXPECT_EQ(rows[0].status, SorterRowStatus::localized_unresolved);
  EXPECT_NE(rows[0].reason.find("DESC"), std::string::npos);
}

TEST_F(ItemSorter, CustomRulesWinInFileOrderAndMatchEditorIdParts) {
  write(kMaster, plugin_with(0, {}, master_items()));
  const auto env = load({kMaster});
  const auto rules = fo4::patch::parse_sorter_rules(R"({"rules": [
    {"id": "wire", "types": ["MISC"], "when": {"editor_id_contains_any": ["wir"]}, "label": "Wiring"},
    {"id": "all_misc", "types": ["MISC"], "label": "Stuff"}]})");

  const auto rows = by_editor_id(fo4::patch::plan_sorter_rows(env, rules, {}));

  EXPECT_EQ(rows.at("Wire").new_name, "[Wiring] Wire");
  EXPECT_EQ(rows.at("Ball").new_name, "[Stuff] Ball");
  EXPECT_EQ(rows.count("Jet"), 0u);
}

TEST_F(ItemSorter, ANonAsciiLabelIsStoredInTheEncodingOfTheName) {
  write(kMaster, plugin_with(0, {}, {{"MISC", 0x950, {edid("Plain"), full("Ball")}},
                                     {"MISC", 0x951, {edid("Legacy"), full("Caf\xE9")}},
                                     {"MISC", 0x952, {edid("Unicode"), full("Caf\xC3\xA9")}}}));
  const auto env = load({kMaster});
  const auto rules = fo4::patch::parse_sorter_rules(
      "{\"rules\": [{\"id\": \"misc\", \"types\": [\"MISC\"], \"label\": \"W\xC3\xA4" "ffe\"}]}");

  const auto rows = fo4::patch::plan_sorter_rows(env, rules, {});
  const auto built = fo4::patch::build_sorter_patch(env, rows, fo4::make_empty_plugin("Sorted.esp"), nullptr);

  EXPECT_EQ(by_editor_id(rows).at("Legacy").new_name, "[W\xC3\xA4" "ffe] Caf\xC3\xA9");
  EXPECT_EQ(name_of(built.patch, 0x950), "[W\xE4" "ffe] Ball");
  EXPECT_EQ(name_of(built.patch, 0x951), "[W\xE4" "ffe] Caf\xE9");
  EXPECT_EQ(name_of(built.patch, 0x952), "[W\xC3\xA4" "ffe] Caf\xC3\xA9");

  write("Sorted.esp", fo4::write_plugin(built.patch));
  const auto patched = load({kMaster, "Sorted.esp"});
  for (const auto& row : fo4::patch::plan_sorter_rows(patched, rules, {})) {
    EXPECT_EQ(row.status, SorterRowStatus::already_tagged) << row.editor_id;
  }
}

TEST_F(ItemSorter, MalformedRuleFilesAreRefused) {
  using fo4::patch::ItemSorterError;
  EXPECT_THROW(fo4::patch::parse_sorter_rules("not json"), ItemSorterError);
  EXPECT_THROW(fo4::patch::parse_sorter_rules(R"({"rules": [{"id": "a", "label": "A"}]})"), ItemSorterError);
  EXPECT_THROW(fo4::patch::parse_sorter_rules(
                   R"({"rules": [{"id": "a", "types": ["MISC"], "label": "A"},
                                 {"id": "a", "types": ["MISC"], "label": "B"}]})"),
               ItemSorterError);
  EXPECT_THROW(fo4::patch::parse_sorter_rules(R"({"rules": [{"id": "a", "types": ["MISC"], "label": ""}]})"),
               ItemSorterError);
}

TEST_F(ItemSorter, TheEmbeddedDefaultRulesParseAndCoverTheEightItemTypes) {
  const auto& rules = fo4::patch::default_sorter_rules();

  std::set<std::string> covered;
  for (const auto& rule : rules.rules) {
    for (const auto type : rule.types) covered.insert(type.to_string());
  }
  for (const char* type : {"ALCH", "AMMO", "ARMO", "BOOK", "KEYM", "MISC", "NOTE", "WEAP"}) {
    EXPECT_EQ(covered.count(type), 1u) << type;
  }
}

}  // namespace
