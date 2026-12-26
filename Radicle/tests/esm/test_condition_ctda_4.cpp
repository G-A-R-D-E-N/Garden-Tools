#include "esm_test_helpers.hpp"
#include "../../src/schema/generated/ctda_functions.hpp"
#include "esm_record_schema_fixture.hpp"
#include "fo4/schema/condition_functions.hpp"
#include "fo4/schema/condition_scopes.hpp"
#include "fo4/schema/ctda.hpp"

namespace sec_test_condition_scopes_records_perk {
using fo4::test::esm::u32_bytes; using fo4::test::esm::zstr;
namespace {
using namespace fo4::test::scope;
Body perk_tabs_body() {
  return {
      {"CTDA", ctda_bytes(100)}, {"PRKE", zeros(3)}, {"DATA", zeros(8)}, {"PRKC", zeros(1)}, {"CTDA", ctda_bytes(1)}, {"PRKC", zeros(1)},
      {"CTDA", ctda_bytes(2)}, {"CTDA", ctda_bytes(3)}, {"EPFT", zeros(1)}, {"EPFB", zeros(2)}, {"PRKF", zeros(0)}, {"PRKE", zeros(3)}, {"DATA", zeros(8)},
      {"PRKC", zeros(1)}, {"CTDA", ctda_bytes(4)}, {"PRKF", zeros(0)}, };
}
}  // namespace
TEST(ConditionScopesRecords, ResolvesPerkEffectTabPath) {
  for (const auto path : {"Tabs[0].Conditions", "Tabs[2].Conditions", " Tabs[1] . Conditions "}) {
    const auto descriptor = descriptor_for("PERK", path);
    ASSERT_TRUE(descriptor.has_value()) << path;
    EXPECT_EQ(descriptor->kind, fo4::schema::ConditionScopeKind::perk_effect_tab) << path;
  }
  EXPECT_FALSE(descriptor_for("PERK", "Branches[0].Conditions").has_value());
  EXPECT_FALSE(descriptor_for("PERK", "Tabs[0].Keywords").has_value());
  EXPECT_FALSE(descriptor_for("PACK", "Tabs[0].Conditions").has_value());
}
TEST(ConditionScopesRecords, PerkTabScopesStopAtNextTabEffectAndFunctionParameters) {
  auto plugin = make_plugin("PERK", perk_tabs_body());
  const auto descriptor = descriptor_for("PERK", "Tabs[0].Conditions");
  ASSERT_TRUE(descriptor.has_value());
  EXPECT_EQ(functions_in(*cond_record(plugin), *descriptor, 0), Functions{1});
  EXPECT_EQ(functions_in(*cond_record(plugin), *descriptor, 1), (Functions{2, 3}));
  EXPECT_EQ(functions_in(*cond_record(plugin), *descriptor, 2), Functions{4});
  EXPECT_EQ(fo4::schema::read_scoped_conditions(*cond_record(plugin), *descriptor, 3).error, fo4::schema::ScopedConditionStatus::container_index_out_of_range);
}
TEST(ConditionScopesRecords, PerkTabReplaceLeavesTopLevelListAndOtherEffectMembersIdentical) {
  auto plugin = make_plugin("PERK", perk_tabs_body());
  const auto descriptor = descriptor_for("PERK", "Tabs[1].Conditions");
  ASSERT_TRUE(descriptor.has_value());
  const auto before = cond_record(plugin)->subrecords;
  const auto second_prkc = index_of_nth(*cond_record(plugin), "PRKC", 1);
  const auto epft = index_of_nth(*cond_record(plugin), "EPFT", 0);
  ASSERT_LT(epft, before.size());
  fo4::CtdaCondition replacement;
  replacement.function = 9;
  const std::vector<fo4::CtdaCondition> conditions{replacement};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), *descriptor, 1, conditions),
            fo4::schema::ScopedConditionStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  expect_prefix_unchanged(before, *record, second_prkc + 1);
  expect_suffix_unchanged(before, epft, *record, index_of_nth(*record, "EPFT", 0));
  EXPECT_EQ(fo4::read_ctda_conditions_in(*record, 0, index_of_nth(*record, "PRKC", 0)).at(0).function, 100u);
  EXPECT_EQ(functions_in(*record, *descriptor, 0), Functions{1});
  EXPECT_EQ(functions_in(*record, *descriptor, 1), Functions{9});
  EXPECT_EQ(functions_in(*record, *descriptor, 2), Functions{4});
}
TEST(ConditionScopesRecords, PerkTabInsertsIntoEmptyTabDirectlyAfterPrkc) {
  auto plugin = make_plugin("PERK", {
      {"PRKE", zeros(3)}, {"DATA", zeros(8)}, {"PRKC", zeros(1)}, {"CTDA", ctda_bytes(1)}, {"PRKC", zeros(1)}, {"PRKE", zeros(3)}, {"DATA", zeros(8)},
      {"PRKC", zeros(1)}, {"CTDA", ctda_bytes(2)}, {"PRKF", zeros(0)}, });
  const auto descriptor = descriptor_for("PERK", "Tabs[1].Conditions");
  ASSERT_TRUE(descriptor.has_value());
  const auto before = cond_record(plugin)->subrecords;
  const auto second_prkc = index_of_nth(*cond_record(plugin), "PRKC", 1);
  fo4::CtdaCondition condition;
  condition.function = 7;
  const std::vector<fo4::CtdaCondition> conditions{condition};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), *descriptor, 1, conditions),
            fo4::schema::ScopedConditionStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  expect_prefix_unchanged(before, *record, second_prkc + 1);
  EXPECT_EQ(index_of_nth(*record, "CTDA", 1), second_prkc + 1);
  EXPECT_EQ(functions_in(*record, *descriptor, 0), Functions{1});
  EXPECT_EQ(functions_in(*record, *descriptor, 1), Functions{7});
  EXPECT_EQ(functions_in(*record, *descriptor, 2), Functions{2});
  EXPECT_TRUE(citc_counts(*record).empty());
}
TEST(ConditionScopesRecords, PerkTabReplaceDropsCisWithItsCondition) {
  auto plugin = make_plugin("PERK", {
      {"CTDA", ctda_bytes(100)}, {"PRKE", zeros(3)}, {"DATA", zeros(8)}, {"PRKC", zeros(1)}, {"CTDA", ctda_bytes(1)}, {"CIS1", zstr("A")},
      {"CTDA", ctda_bytes(2)}, {"CIS2", zstr("A")}, {"EPFT", zeros(1)}, {"PRKF", zeros(0)}, });
  const auto descriptor = descriptor_for("PERK", "Tabs[0].Conditions");
  ASSERT_TRUE(descriptor.has_value());
  EXPECT_EQ(functions_in(*cond_record(plugin), *descriptor, 0), (Functions{1, 2}));
  const auto before = cond_record(plugin)->subrecords;
  const auto prkc = index_of_nth(*cond_record(plugin), "PRKC", 0);
  ASSERT_LT(prkc, before.size());
  fo4::CtdaCondition replacement;
  replacement.function = 9;
  const std::vector<fo4::CtdaCondition> conditions{replacement};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), *descriptor, 0, conditions),
            fo4::schema::ScopedConditionStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  expect_prefix_unchanged(before, *record, prkc + 1);
  EXPECT_EQ(functions_in(*record, *descriptor, 0), Functions{9});
  EXPECT_EQ(index_of_nth(*record, "CIS1", 0), record->subrecords.size());
  EXPECT_EQ(index_of_nth(*record, "CIS2", 0), record->subrecords.size());
  EXPECT_EQ(index_of_nth(*record, "CTDA", 1), prkc + 1);
  EXPECT_EQ(index_of_nth(*record, "EPFT", 0), prkc + 2);
}
TEST(ConditionScopesRecords, PerkTabRefusesOutOfRangeIndex) {
  auto plugin = make_plugin("PERK", perk_tabs_body());
  const auto descriptor = descriptor_for("PERK", "Tabs[3].Conditions");
  ASSERT_TRUE(descriptor.has_value());
  const auto before = fo4::write_plugin(plugin);
  const auto read = fo4::schema::read_scoped_conditions(*cond_record(plugin), *descriptor, 3);
  EXPECT_FALSE(read.ok);
  EXPECT_EQ(read.error, fo4::schema::ScopedConditionStatus::container_index_out_of_range);
  const std::vector<fo4::CtdaCondition> conditions{fo4::CtdaCondition{}};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), *descriptor, 3, conditions),
            fo4::schema::ScopedConditionStatus::container_index_out_of_range);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(ConditionScopesRecords, PerkRootListBesideEffectTabsReadsAndWritesRoot) {
  auto plugin = make_plugin("PERK", perk_tabs_body());
  const auto tabs = descriptor_for("PERK", "Tabs[0].Conditions");
  ASSERT_TRUE(tabs.has_value());
  const auto before = cond_record(plugin)->subrecords;
  const auto first_prke = index_of_nth(*cond_record(plugin), "PRKE", 0);
  EXPECT_EQ(root_functions(*cond_record(plugin)), Functions{100});
  const std::vector<fo4::CtdaCondition> conditions{function_condition(9)};
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), conditions), fo4::ConditionMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  expect_suffix_unchanged(before, *record, first_prke);
  EXPECT_EQ(root_functions(*record), Functions{9});
  EXPECT_EQ(functions_in(*record, *tabs, 1), (Functions{2, 3}));
}
TEST(ConditionScopesRecords, EffectOnlyRecordRefusesBareWriteAndKeepsEffectList) {
  auto plugin = make_plugin("SPEL", {
      {"EFID", zeros(4)}, {"EFIT", zeros(12)}, {"CTDA", ctda_bytes(8)}, });
  const auto before = plugin;
  const auto read = fo4::schema::read_root_conditions(*cond_record(plugin));
  EXPECT_TRUE(read.ok);
  EXPECT_TRUE(read.conditions.empty());
  const std::vector<fo4::CtdaCondition> conditions{function_condition(9)};
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), conditions), fo4::ConditionMutationStatus::no_condition_list);
  EXPECT_EQ(fo4::write_plugin(plugin), fo4::write_plugin(before));
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), {}), fo4::ConditionMutationStatus::unchanged);
  EXPECT_EQ(fo4::write_plugin(plugin), fo4::write_plugin(before));
}
TEST(ConditionScopesRecords, ScenePhaseConditionScopesReadInsertAndReplacePerPhase) {
  auto plugin = make_plugin("SCEN", {
      {"HNAM", {}}, {"NAM0", zstr("P1")}, {"CTDA", ctda_bytes(1)}, {"NEXT", {}}, {"CTDA", ctda_bytes(2)}, {"NEXT", {}}, {"WNAM", u32_bytes(350)}, {"HNAM", {}},
      {"HNAM", {}}, {"NAM0", zstr("P2")}, {"NEXT", {}}, {"NEXT", {}}, {"WNAM", u32_bytes(350)}, {"HNAM", {}}, {"PNAM", u32_bytes(0)}, {"INAM", u32_bytes(0)},
  });
  const auto start = descriptor_for("SCEN", "Phases[0].Start Conditions");
  const auto completion = descriptor_for("SCEN", "Phases[0].Completion Conditions");
  const auto second = descriptor_for("SCEN", "Phases[1].Start Conditions");
  ASSERT_TRUE(start.has_value());
  ASSERT_TRUE(completion.has_value());
  ASSERT_TRUE(second.has_value());
  EXPECT_TRUE(descriptor_for("SCEN", "Faces[0].Start Conditions").has_value() == false);
  const auto key = fo4::FormKey::parse("000800:Cond.esp");
  const auto* record = cond_record(plugin);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(functions_in(*record, *start, 0), Functions{1});
  EXPECT_EQ(functions_in(*record, *completion, 0), Functions{2});
  EXPECT_TRUE(functions_in(*record, *second, 1).empty());
  EXPECT_EQ(fo4::schema::read_scoped_conditions(*record, *start, 2).error, fo4::schema::ScopedConditionStatus::container_index_out_of_range);
  const std::vector<fo4::CtdaCondition> inserted{function_condition(7)};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions(plugin, key, *second, 1, inserted), fo4::schema::ScopedConditionStatus::updated);
  const std::vector<fo4::CtdaCondition> replaced{function_condition(9)};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions(plugin, key, *completion, 0, replaced), fo4::schema::ScopedConditionStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* after = cond_record(reread);
  ASSERT_NE(after, nullptr);
  EXPECT_EQ(functions_in(*after, *start, 0), Functions{1});
  EXPECT_EQ(functions_in(*after, *completion, 0), Functions{9});
  EXPECT_EQ(functions_in(*after, *second, 1), Functions{7});
  EXPECT_TRUE(functions_in(*after, *completion, 1).empty());
}
}  // namespace sec_test_condition_scopes_records_perk

namespace sec_test_condition_scopes_term {
namespace {
using namespace fo4::test::scope;
std::vector<std::byte> u8_bytes(std::uint8_t value) {
  fo4::test::ByteWriter out;
  out.u8(value);
  return out.bytes;
}
std::vector<std::byte> half(std::uint16_t value) {
  fo4::test::ByteWriter out;
  out.u16(value);
  return out.bytes;
}
std::vector<std::byte> word(std::uint32_t value) {
  fo4::test::ByteWriter out;
  out.u32(value);
  return out.bytes;
}
Body term_body() {
  return {
      {"COCT", word(1)}, {"CNTO", u8_bytes(0)}, {"BSIZ", word(2)}, {"BTXT", zstring("Welcome")}, {"CTDA", ctda_bytes(1)}, {"BTXT", zstring("Goodbye")},
      {"ISIZ", word(2)}, {"ITXT", zstring("Open")},   {"RNAM", zstring("Opened")}, {"ANAM", u8_bytes(8)},
      {"ITID", half(1)},           {"UNAM", zstring("Display")}, {"VNAM", zstring("img.dds")}, {"CTDA", ctda_bytes(5)},     {"CIS1", zstring("Param")},
      {"ITXT", zstring("Back")},   {"ANAM", u8_bytes(5)}, };
}
}
TEST(ConditionScopesTerm, ResolvesBodyTextAndMenuItemPathsOnlyOnTerm) {
  for (const auto path : {"Body Text[0].Conditions", "body text[1].conditions", " Body Text[0] . Conditions "}) {
    const auto descriptor = descriptor_for("TERM", path);
    ASSERT_TRUE(descriptor.has_value()) << path;
    EXPECT_EQ(descriptor->kind, fo4::schema::ConditionScopeKind::terminal_body_text) << path;
  }
  for (const auto path : {"Menu Items[0].Conditions", "menu items[1].conditions"}) {
    const auto descriptor = descriptor_for("TERM", path);
    ASSERT_TRUE(descriptor.has_value()) << path;
    EXPECT_EQ(descriptor->kind, fo4::schema::ConditionScopeKind::terminal_menu_item) << path;
  }
  EXPECT_FALSE(descriptor_for("MESG", "Body Text[0].Conditions").has_value());
  EXPECT_FALSE(descriptor_for("MESG", "Menu Items[0].Conditions").has_value());
  EXPECT_FALSE(descriptor_for("TERM", "Buttons[0].Conditions").has_value());
  EXPECT_FALSE(descriptor_for("TERM", "Body Text[0].Keywords").has_value());
  EXPECT_FALSE(descriptor_for("TERM", "Menu Items[x].Conditions").has_value());
  EXPECT_FALSE(descriptor_for("TERM", "Item Text[0].Conditions").has_value());
}
TEST(ConditionScopesTerm, ReadsOneListPerBodyTextItemAndPerMenuItem) {
  auto plugin = make_plugin("TERM", term_body());
  const auto* record = cond_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto body = descriptor_for("TERM", "Body Text[0].Conditions");
  const auto menu = descriptor_for("TERM", "Menu Items[0].Conditions");
  ASSERT_TRUE(body.has_value());
  ASSERT_TRUE(menu.has_value());
  EXPECT_EQ(functions_in(*record, *body, 0), Functions{1});
  EXPECT_EQ(functions_in(*record, *body, 1), Functions{});
  EXPECT_EQ(fo4::schema::read_scoped_conditions(*record, *body, 2).error, fo4::schema::ScopedConditionStatus::container_index_out_of_range);
  EXPECT_EQ(functions_in(*record, *menu, 0), Functions{5});
  EXPECT_EQ(functions_in(*record, *menu, 1), Functions{});
  EXPECT_EQ(fo4::schema::read_scoped_conditions(*record, *menu, 2).error, fo4::schema::ScopedConditionStatus::container_index_out_of_range);
  const auto read = fo4::schema::read_scoped_conditions(*record, *menu, 0);
  ASSERT_TRUE(read.ok);
  ASSERT_EQ(read.conditions.size(), 1u);
  ASSERT_TRUE(read.conditions[0].parameter1_string.has_value());
  EXPECT_EQ(*read.conditions[0].parameter1_string, "Param");
  EXPECT_FALSE(read.conditions[0].parameter2_string.has_value());
}
TEST(ConditionScopesTerm, BodyTextItemWithoutConditionsReadsNoneBesideTheMenuItems) {
  auto plugin = make_plugin("TERM", term_body());
  const auto* record = cond_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto body = descriptor_for("TERM", "Body Text[0].Conditions");
  ASSERT_TRUE(body.has_value());
  const auto read = fo4::schema::read_scoped_conditions(*record, *body, 1);
  ASSERT_TRUE(read.ok) << static_cast<int>(read.error);
  EXPECT_TRUE(read.conditions.empty());
  EXPECT_EQ(index_of_nth(*record, "BTXT", 1) + 1, index_of_nth(*record, "ISIZ", 0));
}
TEST(ConditionScopesTerm, InsertLandsAfterItsBodyTextAndAtTheEndOfItsMenuItem) {
  auto plugin = make_plugin("TERM", term_body());
  const auto* record = cond_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto before = record->subrecords;
  const auto body = descriptor_for("TERM", "Body Text[0].Conditions");
  const auto menu = descriptor_for("TERM", "Menu Items[0].Conditions");
  ASSERT_TRUE(body.has_value());
  ASSERT_TRUE(menu.has_value());
  const auto body_item = index_of_nth(*record, "BTXT", 1);
  const std::vector<fo4::CtdaCondition> conditions{function_condition(7)};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), *body, 1, conditions),
            fo4::schema::ScopedConditionStatus::updated);
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), *menu, 1, conditions),
            fo4::schema::ScopedConditionStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* edited = cond_record(reread);
  ASSERT_NE(edited, nullptr);
  expect_prefix_unchanged(before, *edited, body_item + 1);
  EXPECT_EQ(index_of_nth(*edited, "CTDA", 1), body_item + 1);
  EXPECT_EQ(signatures_of(*edited), (std::vector<std::string>{"EDID", "COCT", "CNTO", "BSIZ", "BTXT", "CTDA", "BTXT", "CTDA",
                                      "ISIZ", "ITXT", "RNAM", "ANAM", "ITID", "UNAM", "VNAM", "CTDA", "CIS1", "ITXT", "ANAM", "CTDA"}));
  EXPECT_EQ(index_of_nth(*edited, "CTDA", 3), edited->subrecords.size() - 1);
  EXPECT_EQ(edited->subrecords.size(), before.size() + 2);
  EXPECT_EQ(functions_in(*edited, *body, 0), Functions{1});
  EXPECT_EQ(functions_in(*edited, *body, 1), Functions{7});
  EXPECT_EQ(functions_in(*edited, *menu, 0), Functions{5});
  EXPECT_EQ(functions_in(*edited, *menu, 1), Functions{7});
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), *menu, 2, conditions),
            fo4::schema::ScopedConditionStatus::container_index_out_of_range);
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), *body, 2, conditions),
            fo4::schema::ScopedConditionStatus::container_index_out_of_range);
}
TEST(ConditionScopesTerm, ReplacingAMenuItemListDropsItsCisAndKeepsTheOtherItems) {
  auto plugin = make_plugin("TERM", term_body());
  const auto* record = cond_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto menu = descriptor_for("TERM", "Menu Items[0].Conditions");
  const auto body = descriptor_for("TERM", "Body Text[0].Conditions");
  ASSERT_TRUE(menu.has_value());
  ASSERT_TRUE(body.has_value());
  const auto cis1 = index_of_nth(*record, "CIS1", 0);
  ASSERT_LT(cis1, record->subrecords.size());
  const std::vector<fo4::CtdaCondition> conditions{function_condition(9)};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), *menu, 0, conditions),
            fo4::schema::ScopedConditionStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* edited = cond_record(reread);
  ASSERT_NE(edited, nullptr);
  EXPECT_EQ(index_of_nth(*edited, "CIS1", 0), edited->subrecords.size());
  EXPECT_EQ(functions_in(*edited, *body, 0), Functions{1});
  EXPECT_EQ(functions_in(*edited, *body, 1), Functions{});
  EXPECT_EQ(functions_in(*edited, *menu, 0), Functions{9});
  EXPECT_EQ(functions_in(*edited, *menu, 1), Functions{});
}
TEST(ConditionScopesTerm, BareRootWriteIsRefusedBesideItemLists) {
  auto plugin = make_plugin("TERM", term_body());
  const auto before = fo4::write_plugin(plugin);
  const auto* record = cond_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto read = fo4::schema::read_root_conditions(*record);
  EXPECT_TRUE(read.ok);
  EXPECT_TRUE(read.conditions.empty());
  const std::vector<fo4::CtdaCondition> conditions{function_condition(9)};
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), conditions), fo4::ConditionMutationStatus::no_condition_list);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
}  // namespace sec_test_condition_scopes_term

namespace fo4::schema {
namespace {
struct Lookup {
  std::uint16_t index;
  std::string_view name;
};
constexpr Lookup k_known_lookups[] = {
    {1, "GetDistance"}, {14, "GetValue"}, {58, "GetStage"}, {72, "GetIsID"}, {810, "GetVATSTargetLimbVisible"}, {817, "IsInRobotWorkbench"}, };
struct RunOnLookup {
  std::uint32_t value;
  std::string_view name;
};
std::uint8_t expected_flags(const ConditionFunction& function) {
  std::uint8_t flags = 0;
  for (std::size_t slot = 0; slot < 2; ++slot) {
    const ConditionParameterType* parameter = function.parameters[slot];
    if (parameter != nullptr && parameter->kind == ConditionParameterKind::form_link) { flags = static_cast<std::uint8_t>(flags | (1u << slot)); }
  }
  return flags;
}
std::uint8_t ctda_flags(std::uint16_t index) {
  for (const CtdaFunction& row : k_ctda_functions) {
    if (row.index == index) { return row.flags; }
  }
  return 0;
}
TEST(ConditionFunctionsTest, KnownLookupsByIndex) {
  for (const Lookup& expected : k_known_lookups) {
    const ConditionFunction* function = condition_function(expected.index);
    ASSERT_NE(function, nullptr) << expected.index;
    EXPECT_EQ(function->index, expected.index);
    EXPECT_EQ(function->name, expected.name);
  }
}
TEST(ConditionFunctionsTest, NameLookupIgnoresAsciiCase) {
  const ConditionFunction* by_name = condition_function_by_name("getdistance");
  ASSERT_NE(by_name, nullptr);
  EXPECT_EQ(by_name->index, 1);
  EXPECT_EQ(by_name, condition_function(1));
  by_name = condition_function_by_name("GETVALUE");
  ASSERT_NE(by_name, nullptr);
  EXPECT_EQ(by_name->index, 14);
  by_name = condition_function_by_name("GetIsID");
  ASSERT_NE(by_name, nullptr);
  EXPECT_EQ(by_name->index, 72);
}
TEST(ConditionFunctionsTest, UnknownIndexAndNameReturnNull) {
  EXPECT_EQ(condition_function(65535), nullptr);
  EXPECT_EQ(condition_function_by_name("NotAConditionFunction"), nullptr);
  EXPECT_EQ(condition_function_by_name(""), nullptr);
}
TEST(ConditionFunctionsTest, ReferenceParameterTargetsInXEditOrder) {
  const ConditionFunction* function = condition_function_by_name("GetDistance");
  ASSERT_NE(function, nullptr);
  const ConditionParameterType* parameter = function->parameters[0];
  ASSERT_NE(parameter, nullptr);
  EXPECT_EQ(parameter->name, "reference");
  EXPECT_EQ(parameter->kind, ConditionParameterKind::form_link);
  ASSERT_EQ(parameter->targets.size(), 12u);
  EXPECT_EQ(parameter->targets.front(), Signature::from_string("ACHR"));
  EXPECT_EQ(parameter->targets[1], Signature::from_string("PARW"));
  EXPECT_EQ(parameter->targets.back(), Signature::from_string("TRGT"));
  EXPECT_EQ(function->parameters[1], nullptr);
}
TEST(ConditionFunctionsTest, CtdaFlagsAgreeWithTable) {
  for (const CtdaFunction& row : k_ctda_functions) {
    const ConditionFunction* function = condition_function(row.index);
    ASSERT_NE(function, nullptr) << row.index;
    EXPECT_EQ(row.flags, expected_flags(*function)) << function->name;
  }
  for (std::uint32_t index = 0; index <= 0xFFFFu; ++index) {
    const ConditionFunction* function = condition_function(static_cast<std::uint16_t>(index));
    if (function == nullptr) { continue; }
    EXPECT_EQ(ctda_flags(function->index), expected_flags(*function)) << function->name;
  }
}
TEST(ConditionFunctionsTest, RunOnTableMatchesXEditEnum) {
  constexpr RunOnLookup k_expected[] = {
      {0, "Subject"}, {1, "Target"}, {2, "Reference"}, {3, "Combat Target"}, {4, "Linked Reference"}, {5, "Quest Alias"}, {6, "Package Data"},
      {7, "Event Data"}, {8, "Command Target"}, {9, "Event Camera Ref"}, {10, "My Killer"}, };
  for (const RunOnLookup& expected : k_expected) {
    const ConditionRunOn* row = condition_run_on(expected.value);
    ASSERT_NE(row, nullptr) << expected.value;
    EXPECT_EQ(row->value, expected.value);
    EXPECT_EQ(row->name, expected.name);
  }
  EXPECT_EQ(condition_run_on(11), nullptr);
  EXPECT_EQ(condition_run_on(65535), nullptr);
  EXPECT_EQ(condition_run_on(0xFFFFFFFFu), nullptr);
}
TEST(ConditionFunctionsTest, RunOnParameter3AndReferenceFollowXEditRules) {
  for (std::uint32_t value = 0; value <= 10; ++value) {
    const ConditionRunOn* row = condition_run_on(value);
    ASSERT_NE(row, nullptr) << value;
    ASSERT_NE(row->parameter3, nullptr) << value;
    std::string_view expected = "integer";
    if (value == 5) expected = "alias";
    if (value == 7) expected = "event_data_code";
    EXPECT_EQ(row->parameter3->name, expected) << row->name;
    EXPECT_EQ(row->reference_form_id, value == 2) << row->name;
  }
}
TEST(ConditionFunctionsTest, EditorSubsetComesFromTheSchemaFlag) {
// Constraint: Regression: an editor that keeps its own copy of the condition table drifts from the schema (a renamed parameter type, a function that moved, or a
  // missing row). The editor subset must be exactly the flagged rows, ascending,
  // and every flagged index must resolve to the same row its lookup returns.
  const auto indices = condition_editor_function_indices();
  ASSERT_EQ(indices.size(), 220u);
  for (std::size_t slot = 0; slot < indices.size(); ++slot) {
    if (slot > 0) { EXPECT_LT(indices[slot - 1], indices[slot]) << "editor indices must ascend"; }
    const ConditionFunction* function = condition_function(indices[slot]);
    ASSERT_NE(function, nullptr) << indices[slot];
    EXPECT_EQ(function->index, indices[slot]);
  }
  const auto offers = [&indices](std::uint16_t index) {
    return std::find(indices.begin(), indices.end(), index) != indices.end();
  };
  const ConditionFunction* angle = condition_function_by_name("GetAngle");
  ASSERT_NE(angle, nullptr);
  EXPECT_TRUE(offers(angle->index));
  const ConditionFunction* blocking = condition_function_by_name("GetWantBlocking");
  ASSERT_NE(blocking, nullptr);
  EXPECT_FALSE(offers(blocking->index));
}
}  // namespace
}  // namespace fo4::schema

namespace sec_test_condition_scopes_mesg {
namespace {
using namespace fo4::test::scope;
Body mesg_buttons_body() {
  return {
      {"DESC", zstring("Text")}, {"ITXT", zstring("Yes")}, {"CTDA", ctda_bytes(1)}, {"ITXT", zstring("No")}, {"ITXT", zstring("Maybe")},
      {"CTDA", ctda_bytes(3)}, {"CIS1", zstring("Param")}, };
}
}  // namespace
TEST(ConditionScopesMesg, ResolvesMenuButtonPathOnlyOnMesg) {
  for (const auto path : {"Menu Buttons[0].Conditions", "menu buttons[2].conditions", " Menu Buttons[1] . Conditions "}) {
    const auto descriptor = descriptor_for("MESG", path);
    ASSERT_TRUE(descriptor.has_value()) << path;
    EXPECT_EQ(descriptor->kind, fo4::schema::ConditionScopeKind::message_button) << path;
  }
  const auto scoped = fo4::schema::scoped_condition_path(fo4::Signature::from_string("MESG"), "Menu Buttons[1].Conditions");
  ASSERT_TRUE(scoped.has_value());
  EXPECT_EQ(scoped->container_index, 1u);
  EXPECT_FALSE(descriptor_for("MESG", "Buttons[0].Conditions").has_value());
  EXPECT_FALSE(descriptor_for("MESG", "Conditions").has_value());
  EXPECT_FALSE(descriptor_for("MESG", "Menu Buttons[0].Keywords").has_value());
  EXPECT_FALSE(descriptor_for("SPEL", "Menu Buttons[0].Conditions").has_value());
  EXPECT_FALSE(descriptor_for("MESG", "Menu Buttons[x].Conditions").has_value());
}
TEST(ConditionScopesMesg, ReadsOneListPerButtonAndRefusesOutOfRange) {
  auto plugin = make_plugin("MESG", mesg_buttons_body());
  const auto descriptor = descriptor_for("MESG", "Menu Buttons[0].Conditions");
  ASSERT_TRUE(descriptor.has_value());
  const auto* record = cond_record(plugin);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(functions_in(*record, *descriptor, 0), Functions{1});
  EXPECT_EQ(functions_in(*record, *descriptor, 1), Functions{});
  EXPECT_EQ(functions_in(*record, *descriptor, 2), Functions{3});
  EXPECT_EQ(fo4::schema::read_scoped_conditions(*record, *descriptor, 3).error, fo4::schema::ScopedConditionStatus::container_index_out_of_range);
  const auto read = fo4::schema::read_scoped_conditions(*record, *descriptor, 2);
  ASSERT_TRUE(read.ok);
  ASSERT_EQ(read.conditions.size(), 1u);
  ASSERT_TRUE(read.conditions[0].parameter1_string.has_value());
  EXPECT_EQ(*read.conditions[0].parameter1_string, "Param");
  EXPECT_FALSE(read.conditions[0].parameter2_string.has_value());
}
TEST(ConditionScopesMesg, InsertLandsAfterItsButtonTextAndKeepsSiblings) {
  auto plugin = make_plugin("MESG", mesg_buttons_body());
  const auto descriptor = descriptor_for("MESG", "Menu Buttons[0].Conditions");
  ASSERT_TRUE(descriptor.has_value());
  const auto before = cond_record(plugin)->subrecords;
  const auto middle_itxt = index_of_nth(*cond_record(plugin), "ITXT", 1);
  const std::vector<fo4::CtdaCondition> conditions{function_condition(7)};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), *descriptor, 1, conditions),
            fo4::schema::ScopedConditionStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  expect_prefix_unchanged(before, *record, middle_itxt + 1);
  EXPECT_EQ(signatures_of(*record), (std::vector<std::string>{"EDID", "DESC", "ITXT", "CTDA", "ITXT", "CTDA", "ITXT", "CTDA", "CIS1"}));
  EXPECT_EQ(index_of_nth(*record, "CTDA", 1), middle_itxt + 1);
  EXPECT_EQ(functions_in(*record, *descriptor, 0), Functions{1});
  EXPECT_EQ(functions_in(*record, *descriptor, 1), Functions{7});
  EXPECT_EQ(functions_in(*record, *descriptor, 2), Functions{3});
  EXPECT_EQ(index_of_nth(*record, "CITC", 0), record->subrecords.size());
}
TEST(ConditionScopesMesg, ReplaceDropsCisWithItsConditionAndKeepsOtherButtons) {
  auto plugin = make_plugin("MESG", mesg_buttons_body());
  const auto descriptor = descriptor_for("MESG", "Menu Buttons[0].Conditions");
  ASSERT_TRUE(descriptor.has_value());
  const auto before = cond_record(plugin)->subrecords;
  const auto cis1 = index_of_nth(*cond_record(plugin), "CIS1", 0);
  ASSERT_LT(cis1, before.size());
  const std::vector<fo4::CtdaCondition> conditions{function_condition(9)};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), *descriptor, 2, conditions),
            fo4::schema::ScopedConditionStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  expect_prefix_unchanged(before, *record, cis1 - 1);
  EXPECT_EQ(signatures_of(*record), (std::vector<std::string>{"EDID", "DESC", "ITXT", "CTDA", "ITXT", "ITXT", "CTDA"}));
  EXPECT_EQ(functions_in(*record, *descriptor, 0), Functions{1});
  EXPECT_EQ(functions_in(*record, *descriptor, 1), Functions{});
  EXPECT_EQ(functions_in(*record, *descriptor, 2), Functions{9});
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), *descriptor, 3, conditions),
            fo4::schema::ScopedConditionStatus::container_index_out_of_range);
}
TEST(ConditionScopesMesg, RootWriteLandsBeforeTheFirstButton) {
  auto plugin = make_plugin("MESG", mesg_buttons_body());
  const auto* record = cond_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto read = fo4::schema::read_root_conditions(*record);
  EXPECT_TRUE(read.ok);
  EXPECT_TRUE(read.conditions.empty());
  const std::vector<fo4::CtdaCondition> conditions{function_condition(9)};
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), conditions), fo4::ConditionMutationStatus::updated);
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* after = cond_record(reread);
  ASSERT_NE(after, nullptr);
  EXPECT_EQ(index_of_nth(*after, "CTDA", 0) + 1, index_of_nth(*after, "ITXT", 0));
  EXPECT_EQ(functions_in(*after, *descriptor_for("MESG", "Menu Buttons[0].Conditions"), 0), Functions{1});
  EXPECT_EQ(functions_in(*after, *descriptor_for("MESG", "Menu Buttons[0].Conditions"), 2), Functions{3});
  const auto root = fo4::schema::read_root_conditions(*after);
  ASSERT_TRUE(root.ok);
  ASSERT_EQ(root.conditions.size(), 1u);
  const std::vector<fo4::CtdaCondition> replaced{function_condition(11)};
  EXPECT_EQ(fo4::set_record_conditions(reread, fo4::FormKey::parse("000800:Cond.esp"), replaced), fo4::ConditionMutationStatus::updated);
  auto final_plugin = fo4::read_plugin(fo4::write_plugin(reread), "Cond.esp");
  const auto* final_record = cond_record(final_plugin);
  ASSERT_NE(final_record, nullptr);
  EXPECT_EQ(index_of_nth(*final_record, "CTDA", 0) + 1, index_of_nth(*final_record, "ITXT", 0));
  EXPECT_EQ(fo4::schema::read_root_conditions(*final_record).conditions.size(), 1u);
  EXPECT_EQ(functions_in(*final_record, *descriptor_for("MESG", "Menu Buttons[0].Conditions"), 0), Functions{1});
}
}  // namespace sec_test_condition_scopes_mesg

namespace sec_test_condition_root_insert {
namespace {
fo4::Plugin make_plugin(std::string_view signature, const std::vector<std::string_view>& subrecords) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x800, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"CondRecord\0", 12});
  for (const auto sig : subrecords) fo4::test::write_subrecord(out, sig, std::string_view{"Data"});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Cond.esp");
}
std::vector<std::string> signatures_of(const fo4::Record& record) {
  std::vector<std::string> sigs;
  for (const auto& sub : record.subrecords) sigs.push_back(sub.signature.to_string());
  return sigs;
}
fo4::CtdaCondition function_condition(std::uint16_t function) {
  fo4::CtdaCondition condition;
  condition.function = function;
  return condition;
}
}  // namespace
TEST(ConditionRootInsert, InfoWithoutSuccessorAppendsListAtEnd) {
  auto plugin = make_plugin("INFO", {"TRDT", "NAM1"});
  const std::vector<fo4::CtdaCondition> conditions{function_condition(7)};
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), conditions), fo4::ConditionMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = fo4::find_record(reread, fo4::FormKey::parse("000800:Cond.esp"));
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(signatures_of(*record), (std::vector<std::string>{"EDID", "TRDT", "NAM1", "CTDA"}));
  const auto read = fo4::schema::read_root_conditions(*record);
  ASSERT_TRUE(read.ok);
  ASSERT_EQ(read.conditions.size(), 1u);
  EXPECT_EQ(read.conditions[0].function, 7);
}
TEST(ConditionRootInsert, PerkWithoutSuccessorAppendsListAtEnd) {
  auto plugin = make_plugin("PERK", {"ICON"});
  const std::vector<fo4::CtdaCondition> conditions{function_condition(7)};
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), conditions), fo4::ConditionMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = fo4::find_record(reread, fo4::FormKey::parse("000800:Cond.esp"));
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(signatures_of(*record), (std::vector<std::string>{"EDID", "ICON", "CTDA"}));
  const auto read = fo4::schema::read_root_conditions(*record);
  ASSERT_TRUE(read.ok);
  ASSERT_EQ(read.conditions.size(), 1u);
  EXPECT_EQ(read.conditions[0].function, 7);
}
}  // namespace sec_test_condition_root_insert
