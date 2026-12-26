#include "core_test_common.hpp"
#include "fo4/plugin_core/conflict_graph.hpp"
#include "fo4/graph/record_search.hpp"
#include "fo4/localization/strings.hpp"
#include "temp_data_dir.hpp"
namespace sec_test_record_search {
namespace {
struct Sub {
  std::string signature;
  std::string data;
};
struct Rec {
  std::string signature;
  std::uint32_t form_id;
  std::string editor_id;
  std::vector<Sub> subs;
};
std::string zstr(const std::string& text) {
  return text + std::string(1, '\0');
}
constexpr std::uint32_t k_localized_flag = 0x80;
std::string string_id(std::uint32_t id) {
  std::string bytes;
  for (int shift = 0; shift < 32; shift += 8) bytes.push_back(static_cast<char>((id >> shift) & 0xFFu));
  return bytes;
}
std::vector<std::byte> make_plugin(const std::vector<Rec>& records,
                                   const std::vector<std::string>& masters,
                                   std::uint32_t flags = 0) {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(flags, 1.0f, masters);
  for (const auto& spec : records) {
    const auto group = fo4::test::begin_group(out, spec.signature, 0);
    const auto record = fo4::test::begin_record(out, spec.signature, 0, spec.form_id);
    fo4::test::write_subrecord(out, "EDID", zstr(spec.editor_id));
    for (const auto& sub : spec.subs) fo4::test::write_subrecord(out, sub.signature, sub.data);
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
  }
  return out.bytes;
}
fo4::Plugin base_plugin() {
  return fo4::read_plugin(make_plugin({
                              {"KYWD", 0x800, "KwWidget", {{"DNAM", zstr("Hello Widget")}, {"FULL", zstr("Shiny Gadget")}}},
                              {"KYWD", 0x801, "KwPlain", {{"DNAM", zstr("Plain text")}}},
                              {"MISC", 0x802, "MiscBolt", {}},
                          },
                                                    {}),
                          "Base.esm");
}
fo4::Plugin patch_plugin() {
  return fo4::read_plugin(make_plugin({
                              {"KYWD", 0x800, "KwWidget", {{"DNAM", zstr("Hello Widget v2")}}},
                          },
                                                    {"Base.esm"}),
                          "Patch.esp");
}
fo4::Plugin itm_plugin() {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {"Base.esm"});
  const auto kywd_group = fo4::test::begin_group(out, "KYWD", 0);
  const auto kywd = fo4::test::begin_record(out, "KYWD", 0, 0x801);
  fo4::test::write_subrecord(out, "EDID", zstr("KwPlain"));
  fo4::test::write_subrecord(out, "DNAM", zstr("Plain text"));
  fo4::test::end_record(out, kywd);
  fo4::test::end_group(out, kywd_group);
  const auto misc_group = fo4::test::begin_group(out, "MISC", 0);
  const auto misc = fo4::test::begin_record(out, "MISC", 0x20, 0x802);
  fo4::test::write_subrecord(out, "EDID", zstr("MiscBolt"));
  fo4::test::end_record(out, misc);
  fo4::test::end_group(out, misc_group);
  return fo4::read_plugin(out.bytes, "Itm.esp");
}
std::vector<std::string> editors(const fo4::RecordSearchResult& result) {
  std::vector<std::string> out;
  for (const auto& hit : result.hits) out.push_back(hit.editor_id);
  return out;
}
}  // namespace
TEST(RecordSearch, SixDigitFormIdMatchesEveryVersionOfTheLocalId) {
  const auto base = base_plugin();
  const auto patch = patch_plugin();
  const std::vector<const fo4::Plugin*> order{&base, &patch};
  fo4::RecordSearchQuery query;
  query.form_id = "000800";
  const auto result = fo4::search_records(order, query);
  ASSERT_EQ(result.hits.size(), 2u);
  EXPECT_EQ(result.hits[0].plugin_index, 0u);
  EXPECT_EQ(result.hits[1].plugin_index, 1u);
  EXPECT_FALSE(result.truncated);
}
TEST(RecordSearch, EightDigitLoadOrderFormIdSelectsTheOriginPluginByPosition) {
  const auto base = base_plugin();
  const auto patch = patch_plugin();
  const std::vector<const fo4::Plugin*> order{&base, &patch};
  fo4::RecordSearchQuery origin;
  origin.form_id = "00000800";
  EXPECT_EQ(fo4::search_records(order, origin).hits.size(), 2u);
  fo4::RecordSearchQuery other;
  other.form_id = "01000800";
  EXPECT_TRUE(fo4::search_records(order, other).hits.empty());
}
namespace {
struct LightOrder {
  fo4::Plugin base = base_plugin();
  fo4::Plugin light_a = fo4::read_plugin(make_plugin({{"MISC", 0x801, "LightA", {}}}, {}), "LightA.esl");
  fo4::Plugin light_b = fo4::read_plugin(make_plugin({{"MISC", 0x802, "LightB", {}}}, {}), "LightB.esl");
  fo4::Plugin later = fo4::read_plugin(make_plugin({{"MISC", 0x803, "LaterFull", {}}}, {}), "Later.esp");
  std::vector<const fo4::Plugin*> order{&base, &light_a, &light_b, &later};
};
std::vector<std::string> form_id_editors(const LightOrder& fixture, const std::string& form_id) {
  fo4::RecordSearchQuery query;
  query.form_id = form_id;
  return editors(fo4::search_records(fixture.order, query));
}
}  // namespace
TEST(RecordSearch, EightDigitFormIdNumbersFullPluginsWithoutCountingLightOnes) {
  const LightOrder fixture;
  EXPECT_EQ(form_id_editors(fixture, "01000803"), std::vector<std::string>{"LaterFull"});
  EXPECT_TRUE(form_id_editors(fixture, "03000803").empty());
  EXPECT_TRUE(form_id_editors(fixture, "02000803").empty());
}
TEST(RecordSearch, LightRuntimeFormIdSelectsTheLightPluginBySlot) {
  const LightOrder fixture;
  EXPECT_EQ(form_id_editors(fixture, "FE000801"), std::vector<std::string>{"LightA"});
  EXPECT_EQ(form_id_editors(fixture, "FE001802"), std::vector<std::string>{"LightB"});
  EXPECT_TRUE(form_id_editors(fixture, "FE000802").empty());
  EXPECT_TRUE(form_id_editors(fixture, "FE001801").empty());
}
TEST(RecordSearch, LightRuntimeFormIdWithNoSuchSlotMatchesNothing) {
  const LightOrder fixture;
  EXPECT_TRUE(form_id_editors(fixture, "FE002801").empty());
  EXPECT_TRUE(form_id_editors(fixture, "FEFFF801").empty());
  EXPECT_TRUE(form_id_editors(fixture, "FF000801").empty());
}
TEST(RecordSearch, FormKeyTextMatchesTheOwningPluginOnly) {
  const auto base = base_plugin();
  const auto patch = patch_plugin();
  const std::vector<const fo4::Plugin*> order{&base, &patch};
  fo4::RecordSearchQuery exact;
  exact.form_id = "000800:Base.esm";
  EXPECT_EQ(fo4::search_records(order, exact).hits.size(), 2u);
  fo4::RecordSearchQuery wrong;
  wrong.form_id = "000800:Patch.esp";
  EXPECT_TRUE(fo4::search_records(order, wrong).hits.empty());
}
TEST(RecordSearch, MalformedFormIdIsRejected) {
  const auto base = base_plugin();
  const std::vector<const fo4::Plugin*> order{&base};
  fo4::RecordSearchQuery query;
  query.form_id = "ZZ";
  EXPECT_THROW(fo4::search_records(order, query), std::invalid_argument);
  query.form_id = "1234567";
  EXPECT_THROW(fo4::search_records(order, query), std::invalid_argument);
}
TEST(RecordSearch, SignatureSetFiltersByExactType) {
  const auto base = base_plugin();
  const auto patch = patch_plugin();
  const std::vector<const fo4::Plugin*> order{&base, &patch};
  fo4::RecordSearchQuery query;
  query.signatures = {fo4::Signature::from_string("MISC")};
  const auto result = fo4::search_records(order, query);
  EXPECT_EQ(editors(result), std::vector<std::string>{"MiscBolt"});
}
TEST(RecordSearch, EditorIdSubstringAndPatternAreCaseInsensitive) {
  const auto base = base_plugin();
  const auto patch = patch_plugin();
  const std::vector<const fo4::Plugin*> order{&base, &patch};
  fo4::RecordSearchQuery substring;
  substring.editor_id = "WIDGET";
  EXPECT_EQ(fo4::search_records(order, substring).hits.size(), 2u);
  fo4::RecordSearchQuery pattern;
  pattern.editor_id_pattern = "KWPL*N";
  EXPECT_EQ(editors(fo4::search_records(order, pattern)), std::vector<std::string>{"KwPlain"});
  fo4::RecordSearchQuery single;
  single.editor_id_pattern = "KwWid?et";
  EXPECT_EQ(editors(fo4::search_records(order, single)), (std::vector<std::string>{"KwWidget", "KwWidget"}));
  fo4::RecordSearchQuery literal;
  literal.editor_id_pattern = "([";
  EXPECT_TRUE(fo4::search_records(order, literal).hits.empty());
}
TEST(RecordSearch, EditorIdPatternIsWholeIdGlobAndRejectsLongPatterns) {
  const auto base = base_plugin();
  const std::vector<const fo4::Plugin*> order{&base};
  fo4::RecordSearchQuery partial;
  partial.editor_id_pattern = "Widget";
  EXPECT_TRUE(fo4::search_records(order, partial).hits.empty());
  fo4::RecordSearchQuery at_limit;
  at_limit.editor_id_pattern = std::string(128, '*');
  EXPECT_EQ(fo4::search_records(order, at_limit).hits.size(), 3u);
  fo4::RecordSearchQuery too_long;
  too_long.editor_id_pattern = std::string(129, '*');
  EXPECT_THROW(fo4::search_records(order, too_long), std::invalid_argument);
}
TEST(RecordSearch, PathologicalEditorIdPatternReturnsQuickly) {
  const auto plugin = fo4::read_plugin(make_plugin({{"KYWD", 0x900, std::string(120, 'a'), {}}}, {}), "Long.esp");
  const std::vector<const fo4::Plugin*> order{&plugin};
  fo4::RecordSearchQuery query;
  query.editor_id_pattern = "*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*a*b";
  const auto started = std::chrono::steady_clock::now();
  EXPECT_TRUE(fo4::search_records(order, query).hits.empty());
  EXPECT_LT(std::chrono::steady_clock::now() - started, std::chrono::seconds(1));
}
TEST(RecordSearch, DisplayNameMatchesInlineFullText) {
  const auto base = base_plugin();
  const auto patch = patch_plugin();
  const std::vector<const fo4::Plugin*> order{&base, &patch};
  fo4::RecordSearchQuery query;
  query.display_name = "shiny";
  const auto result = fo4::search_records(order, query);
  ASSERT_EQ(result.hits.size(), 1u);
  EXPECT_EQ(result.hits[0].plugin_index, 0u);
  EXPECT_EQ(result.hits[0].editor_id, "KwWidget");
}
TEST(RecordSearch, GeneralTextMatchesInlineDisplayName) {
  const auto base = base_plugin();
  const std::vector<const fo4::Plugin*> order{&base};
  fo4::RecordSearchQuery query;
  query.text = "SHINY";
  EXPECT_EQ(editors(fo4::search_records(order, query)), std::vector<std::string>{"KwWidget"});
}
namespace {
fo4::Plugin localized_plugin() {
  return fo4::read_plugin(make_plugin({
                              {"MISC", 0x800, "LocNamed", {{"FULL", string_id(5)}}},
                              {"MISC", 0x801, "LocMissing", {{"FULL", string_id(6)}}},
                          },
                                      {}, k_localized_flag),
                          "Loc.esp");
}
fo4::LocalizedNameResolver gleaming_table(std::size_t expected_plugin) {
  return [expected_plugin](std::size_t plugin_index, std::uint32_t id) -> std::optional<std::string> {
    if (plugin_index == expected_plugin && id == 5) return "Gleaming Blade";
    return std::nullopt;
  };
}
}  // namespace
TEST(RecordSearch, LocalizedDisplayNameResolvesThroughTheStringTable) {
  const auto base = base_plugin();
  const auto loc = localized_plugin();
  const std::vector<const fo4::Plugin*> order{&base, &loc};
  const auto resolver = gleaming_table(1);
  fo4::RecordSearchQuery by_name;
  by_name.display_name = "gleaming";
  const auto named = fo4::search_records(order, by_name, nullptr, {}, resolver);
  ASSERT_EQ(named.hits.size(), 1u);
  EXPECT_EQ(named.hits[0].editor_id, "LocNamed");
  EXPECT_EQ(named.hits[0].plugin_index, 1u);
  fo4::RecordSearchQuery by_text;
  by_text.text = "BLADE";
  EXPECT_EQ(editors(fo4::search_records(order, by_text, nullptr, {}, resolver)),
            std::vector<std::string>{"LocNamed"});
  fo4::RecordSearchQuery inline_name;
  inline_name.display_name = "shiny";
  EXPECT_EQ(editors(fo4::search_records(order, inline_name, nullptr, {}, resolver)),
            std::vector<std::string>{"KwWidget"});
}
TEST(RecordSearch, LocalizedDisplayNameWithoutATableMatchesNothingAndDoesNotThrow) {
  const auto loc = localized_plugin();
  const std::vector<const fo4::Plugin*> order{&loc};
  fo4::RecordSearchQuery by_name;
  by_name.display_name = "gleaming";
  EXPECT_NO_THROW(EXPECT_TRUE(fo4::search_records(order, by_name).hits.empty()));
  fo4::RecordSearchQuery by_text;
  by_text.text = "gleaming";
  EXPECT_NO_THROW(EXPECT_TRUE(fo4::search_records(order, by_text).hits.empty()));
  fo4::RecordSearchQuery by_editor;
  by_editor.text = "locnamed";
  EXPECT_EQ(editors(fo4::search_records(order, by_editor)), std::vector<std::string>{"LocNamed"});
}
TEST(RecordSearch, FieldValueMatchesDecodedScalarText) {
  const auto base = base_plugin();
  const auto patch = patch_plugin();
  const std::vector<const fo4::Plugin*> order{&base, &patch};
  fo4::RecordSearchQuery hello;
  hello.field_value = "hello";
  EXPECT_EQ(fo4::search_records(order, hello).hits.size(), 2u);
  fo4::RecordSearchQuery plain;
  plain.field_value = "plain text";
  const auto plain_result = fo4::search_records(order, plain);
  ASSERT_EQ(plain_result.hits.size(), 1u);
  EXPECT_EQ(plain_result.hits[0].editor_id, "KwPlain");
  fo4::RecordSearchQuery missing;
  missing.field_value = "absent";
  EXPECT_TRUE(fo4::search_records(order, missing).hits.empty());
}
TEST(RecordSearch, TextMatchesFormKeyEditorIdOrSignatureAsBefore) {
  const auto base = base_plugin();
  const auto patch = patch_plugin();
  const std::vector<const fo4::Plugin*> order{&base, &patch};
  fo4::RecordSearchQuery by_editor;
  by_editor.text = "miscbolt";
  EXPECT_EQ(editors(fo4::search_records(order, by_editor)), std::vector<std::string>{"MiscBolt"});
  fo4::RecordSearchQuery by_type;
  by_type.text = "misc";
  EXPECT_EQ(editors(fo4::search_records(order, by_type)), std::vector<std::string>{"MiscBolt"});
  fo4::RecordSearchQuery by_key;
  by_key.text = "000800:base";
  const auto key_result = fo4::search_records(order, by_key);
  ASSERT_EQ(key_result.hits.size(), 2u);
  EXPECT_EQ(key_result.hits[0].plugin_index, 0u);
  EXPECT_EQ(key_result.hits[1].plugin_index, 1u);
}
TEST(RecordSearch, LimitBoundsResultsAndReportsTruncation) {
  const auto base = base_plugin();
  const auto patch = patch_plugin();
  const std::vector<const fo4::Plugin*> order{&base, &patch};
  fo4::RecordSearchQuery two;
  two.limit = 2;
  const auto bounded = fo4::search_records(order, two);
  EXPECT_EQ(bounded.hits.size(), 2u);
  EXPECT_TRUE(bounded.truncated);
  fo4::RecordSearchQuery all;
  all.limit = 4;
  const auto full = fo4::search_records(order, all);
  EXPECT_EQ(full.hits.size(), 4u);
  EXPECT_FALSE(full.truncated);
  fo4::RecordSearchQuery zero;
  zero.limit = 0;
  EXPECT_THROW(fo4::search_records(order, zero), std::invalid_argument);
}
TEST(RecordSearch, ConflictFilterNeedsAGraph) {
  const auto base = base_plugin();
  const std::vector<const fo4::Plugin*> order{&base};
  fo4::RecordSearchQuery query;
  query.conflict_categories = {fo4::ConflictCategory::only_one};
  EXPECT_THROW(fo4::search_records(order, query), std::invalid_argument);
}
TEST(RecordSearch, ConflictFilterSeparatesSingleVersionRecordsFromOverrides) {
  const auto base = base_plugin();
  const auto patch = patch_plugin();
  const std::vector<const fo4::Plugin*> order{&base, &patch};
  const auto graph = fo4::ConflictGraph::build(order);
  fo4::RecordSearchQuery only;
  only.conflict_categories = {fo4::ConflictCategory::only_one};
  EXPECT_EQ(editors(fo4::search_records(order, only, &graph)),
            (std::vector<std::string>{"KwPlain", "MiscBolt"}));
  fo4::RecordSearchQuery contested;
  contested.conflict_categories = {fo4::ConflictCategory::no_conflict, fo4::ConflictCategory::benign,
                                   fo4::ConflictCategory::override_, fo4::ConflictCategory::conflict,
                                   fo4::ConflictCategory::critical};
  const auto contested_result = fo4::search_records(order, contested, &graph);
  EXPECT_EQ(editors(contested_result), (std::vector<std::string>{"KwWidget", "KwWidget"}));
}
TEST(RecordSearch, SignatureFilterPrunesNestedGroupsWhileFindingInteriorExteriorCellsAndRefs) {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {});
  const auto top_cell = fo4::test::begin_group(out, "CELL", 0);
  const auto int_cell = fo4::test::begin_record(out, "CELL", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", zstr("InteriorCell"));
  fo4::test::end_record(out, int_cell);
  const auto int_children = fo4::test::begin_group(out, std::string_view{"\0\x08\0\0", 4}, 6);
  const auto int_temp = fo4::test::begin_group(out, std::string_view{"\0\x08\0\0", 4}, 9);
  const auto int_ref = fo4::test::begin_record(out, "REFR", 0, 0x801);
  fo4::test::write_subrecord(out, "EDID", zstr("InteriorRef"));
  fo4::test::end_record(out, int_ref);
  fo4::test::end_group(out, int_temp);
  fo4::test::end_group(out, int_children);
  fo4::test::end_group(out, top_cell);
  const auto top_wrld = fo4::test::begin_group(out, "WRLD", 0);
  const auto world = fo4::test::begin_record(out, "WRLD", 0, 0x810);
  fo4::test::write_subrecord(out, "EDID", zstr("TestWorld"));
  fo4::test::end_record(out, world);
  const auto world_children = fo4::test::begin_group(out, std::string_view{"\x10\x08\0\0", 4}, 1);
  const auto ext_cell = fo4::test::begin_record(out, "CELL", 0, 0x811);
  fo4::test::write_subrecord(out, "EDID", zstr("ExteriorCell"));
  fo4::test::end_record(out, ext_cell);
  const auto ext_children = fo4::test::begin_group(out, std::string_view{"\x11\x08\0\0", 4}, 6);
  const auto ext_pers = fo4::test::begin_group(out, std::string_view{"\x11\x08\0\0", 4}, 8);
  const auto ext_ref = fo4::test::begin_record(out, "REFR", 0, 0x812);
  fo4::test::write_subrecord(out, "EDID", zstr("ExteriorRef"));
  fo4::test::end_record(out, ext_ref);
  fo4::test::end_group(out, ext_pers);
  fo4::test::end_group(out, ext_children);
  fo4::test::end_group(out, world_children);
  fo4::test::end_group(out, top_wrld);
  const auto plugin = fo4::read_plugin(out.bytes, "WorldTest.esp");
  const std::vector<const fo4::Plugin*> order{&plugin};
  fo4::RecordSearchQuery cells;
  cells.signatures = {fo4::Signature::from_string("CELL")};
  EXPECT_EQ(editors(fo4::search_records(order, cells)),
            (std::vector<std::string>{"InteriorCell", "ExteriorCell"}));
  fo4::RecordSearchQuery worlds;
  worlds.signatures = {fo4::Signature::from_string("WRLD")};
  EXPECT_EQ(editors(fo4::search_records(order, worlds)), std::vector<std::string>{"TestWorld"});
  fo4::RecordSearchQuery refs;
  refs.signatures = {fo4::Signature::from_string("REFR")};
  EXPECT_EQ(editors(fo4::search_records(order, refs)),
            (std::vector<std::string>{"InteriorRef", "ExteriorRef"}));
}
TEST(RecordSearch, PluginFilterKeepsOnlyNamedPluginsCaseInsensitively) {
  const auto base = base_plugin();
  const auto patch = patch_plugin();
  const std::vector<const fo4::Plugin*> order{&base, &patch};
  fo4::RecordSearchQuery query;
  query.plugins = {"PATCH.ESP"};
  const auto result = fo4::search_records(order, query);
  ASSERT_EQ(result.hits.size(), 1u);
  EXPECT_EQ(result.hits[0].plugin_index, 1u);
  EXPECT_EQ(result.hits[0].editor_id, "KwWidget");
  query.plugins = {"Nope.esp"};
  EXPECT_TRUE(fo4::search_records(order, query).hits.empty());
}
TEST(RecordSearch, DeletedFilterMatchesTheDeletedFlag) {
  const auto base = base_plugin();
  const auto itm = itm_plugin();
  const std::vector<const fo4::Plugin*> order{&base, &itm};
  fo4::RecordSearchQuery query;
  query.deleted = true;
  const auto result = fo4::search_records(order, query);
  ASSERT_EQ(result.hits.size(), 1u);
  EXPECT_EQ(result.hits[0].plugin_index, 1u);
  EXPECT_EQ(result.hits[0].editor_id, "MiscBolt");
}
TEST(RecordSearch, ItmFilterMatchesOnlyOverridesIdenticalToTheirMaster) {
  const auto base = base_plugin();
  const auto patch = patch_plugin();
  const auto itm = itm_plugin();
  const std::vector<const fo4::Plugin*> order{&base, &patch, &itm};
  const auto graph = fo4::ConflictGraph::build(order);
  fo4::RecordSearchQuery query;
  query.itm = true;
  EXPECT_THROW(fo4::search_records(order, query), std::invalid_argument);
  const auto result = fo4::search_records(order, query, &graph);
  ASSERT_EQ(result.hits.size(), 1u);
  EXPECT_EQ(result.hits[0].plugin_index, 2u);
  EXPECT_EQ(result.hits[0].editor_id, "KwPlain");
}
TEST(RecordSearch, CleaningFilterUnionsDeletedAndItm) {
  const auto base = base_plugin();
  const auto itm = itm_plugin();
  const std::vector<const fo4::Plugin*> order{&base, &itm};
  const auto graph = fo4::ConflictGraph::build(order);
  fo4::RecordSearchQuery query;
  query.deleted = true;
  query.itm = true;
  EXPECT_EQ(editors(fo4::search_records(order, query, &graph)), (std::vector<std::string>{"KwPlain", "MiscBolt"}));
}
TEST(RecordSearch, RoleFilterMatchesTheRoleOfEachHitsOwnVersion) {
  const auto base = base_plugin();
  const auto patch = patch_plugin();
  const std::vector<const fo4::Plugin*> order{&base, &patch};
  const auto graph = fo4::ConflictGraph::build(order);
  fo4::RecordSearchQuery query;
  query.conflict_roles = {fo4::ConflictRole::master};
  auto result = fo4::search_records(order, query, &graph);
  ASSERT_EQ(result.hits.size(), 1u);
  EXPECT_EQ(result.hits[0].plugin_index, 0u);
  query.conflict_roles = {fo4::ConflictRole::wins, fo4::ConflictRole::override_};
  result = fo4::search_records(order, query, &graph);
  ASSERT_EQ(result.hits.size(), 1u);
  EXPECT_EQ(result.hits[0].plugin_index, 1u);
  query.conflict_roles = {fo4::ConflictRole::only_one};
  EXPECT_EQ(editors(fo4::search_records(order, query, &graph)), (std::vector<std::string>{"KwPlain", "MiscBolt"}));
  query.conflict_roles = {fo4::ConflictRole::master};
  EXPECT_THROW(fo4::search_records(order, query), std::invalid_argument);
}
namespace {
void flagged_record(fo4::test::ByteWriter& out, const std::string& signature, std::uint32_t flags, std::uint32_t form_id,
                    const std::string& editor_id, std::optional<std::uint32_t> base) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, flags, form_id);
  fo4::test::write_subrecord(out, "EDID", zstr(editor_id));
  if (base) fo4::test::write_subrecord(out, "NAME", string_id(*base));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
fo4::Plugin placed_base_plugin() {
  return fo4::read_plugin(make_plugin({{"STAT", 0x810, "Rock", {}}}, {}), "Base.esm");
}
fo4::Plugin placed_patch_plugin() {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {"Base.esm"});
  flagged_record(out, "DOOR", 0, 0x01000902, "Door", std::nullopt);
  flagged_record(out, "REFR", 0x400, 0x01000900, "RefRock", 0x00000810);
  flagged_record(out, "REFR", 0x800 | 0x8000, 0x01000901, "RefDoor", 0x01000902);
  flagged_record(out, "KYWD", 0, 0x00000950, "KwInjected", std::nullopt);
  return fo4::read_plugin(out.bytes, "Patch.esp");
}
}  // namespace
TEST(RecordSearch, FiltersByRecordFlagsBaseTypeAndInjectionAndPagesWithAnOffset) {
  const auto base = placed_base_plugin();
  const auto patch = placed_patch_plugin();
  const std::vector<const fo4::Plugin*> order{&base, &patch};
  const auto run = [&](auto&& set) {
    fo4::RecordSearchQuery query;
    query.plugins = {"Patch.esp"};
    set(query);
    return editors(fo4::search_records(order, query));
  };
  using Names = std::vector<std::string>;
  EXPECT_EQ(run([](auto& q) { q.persistent = true; }), Names{"RefRock"});
  EXPECT_EQ(run([](auto& q) { q.initially_disabled = true; q.visible_when_distant = true; }), Names{"RefDoor"});
  EXPECT_EQ(run([](auto& q) { q.base_signatures = {fo4::Signature::from_string("STAT")}; }), Names{"RefRock"});
  EXPECT_EQ(run([](auto& q) { q.base_signatures = {fo4::Signature::from_string("DOOR")}; }), Names{"RefDoor"});
  EXPECT_EQ(run([](auto& q) { q.injected = true; }), Names{"KwInjected"});
  fo4::RecordSearchQuery page;
  page.plugins = {"Patch.esp"};
  page.signatures = {fo4::Signature::from_string("REFR")};
  page.offset = 1;
  page.limit = 1;
  const auto second = fo4::search_records(order, page);
  EXPECT_EQ(editors(second), Names{"RefDoor"});
  EXPECT_FALSE(second.truncated);
}
}  // namespace sec_test_record_search
namespace sec_test_plugin_localization {
namespace {
using fo4::localization::LocalizationTables;
using fo4::localization::LocalizedStringTable;
using fo4::localization::StringTableKind;
using Status = fo4::PluginLocalizationStatus;
constexpr auto k_edid = fo4::Signature::from_string("EDID");
constexpr auto k_full = fo4::Signature::from_string("FULL");
constexpr auto k_desc = fo4::Signature::from_string("DESC");
constexpr auto k_cnam = fo4::Signature::from_string("CNAM");
constexpr auto k_nam1 = fo4::Signature::from_string("NAM1");
constexpr auto k_rnam = fo4::Signature::from_string("RNAM");
constexpr auto k_race_key = "000800:Patch.esp";
constexpr auto k_quest_key = "000801:Patch.esp";
constexpr auto k_info_key = "000803:Patch.esp";
using fo4::test::zstr;
std::vector<std::byte> words(std::uint32_t value) {
  std::vector<std::byte> out(4);
  std::memcpy(out.data(), &value, 4);
  return out;
}
std::size_t child_group(fo4::test::ByteWriter& out, std::uint32_t parent, std::int32_t type) {
  const auto at = fo4::test::begin_group(out, "QUST", type);
  out.patch_u32(at + 8, parent);
  return at;
}
std::vector<std::byte> build(std::uint32_t tes4_flags,
                             std::vector<std::byte> desc = zstr("Race description")) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", tes4_flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto races = fo4::test::begin_group(out, "RACE", 0);
  const auto race = fo4::test::begin_record(out, "RACE", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleRace"));
  fo4::test::write_subrecord(out, "FULL", zstr("Race name"));
  fo4::test::write_subrecord(out, "DESC", desc);
  fo4::test::write_subrecord(out, "DESC", zstr(""));
  fo4::test::end_record(out, race);
  fo4::test::end_group(out, races);
  const auto quests = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x801);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleQuest"));
  fo4::test::write_subrecord(out, "CNAM", zstr("Quest log entry"));
  fo4::test::end_record(out, quest);
  const auto topics = child_group(out, 0x801, 10);
  const auto topic = fo4::test::begin_record(out, "DIAL", 0, 0x802);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleTopic"));
  fo4::test::end_record(out, topic);
  const auto infos = child_group(out, 0x802, 7);
  const auto info = fo4::test::begin_record(out, "INFO", 0, 0x803);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleInfo"));
  fo4::test::write_subrecord(out, "NAM1", zstr("Response text"));
  fo4::test::write_subrecord(out, "RNAM", zstr("Prompt"));
  fo4::test::end_record(out, info);
  fo4::test::end_group(out, infos);
  fo4::test::end_group(out, topics);
  fo4::test::end_group(out, quests);
  return out.bytes;
}
std::vector<std::byte> build_localized_reference(std::uint32_t full_id = 7) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0x80u, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto races = fo4::test::begin_group(out, "RACE", 0);
  const auto race = fo4::test::begin_record(out, "RACE", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleRace"));
  fo4::test::write_subrecord(out, "FULL", words(full_id));
  fo4::test::write_subrecord(out, "DESC", words(1));
  fo4::test::end_record(out, race);
  fo4::test::end_group(out, races);
  return out.bytes;
}
fo4::Plugin read(std::uint32_t tes4_flags,
                 std::vector<std::byte> desc = zstr("Race description")) {
  return fo4::read_plugin(build(tes4_flags, std::move(desc)), "Patch.esp");
}
std::vector<std::vector<std::byte>> payloads(const fo4::Plugin& plugin,
                                             std::string_view record_key,
                                             fo4::Signature signature) {
  std::vector<std::vector<std::byte>> out;
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(record_key));
  if (record == nullptr) return out;
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature == signature) out.push_back(subrecord.data);
  }
  return out;
}
std::string stored_text(const LocalizedStringTable& table, std::uint32_t id) {
  const auto* entry = fo4::localization::find_string(table, id);
  if (entry == nullptr) return "<missing>";
  std::string out;
  out.reserve(entry->text.size());
  for (const auto byte : entry->text) {
    out.push_back(static_cast<char>(std::to_integer<std::uint8_t>(byte)));
  }
  return out;
}
std::vector<std::pair<std::string, std::vector<std::byte>>> subrecord_map(const fo4::Plugin& plugin) {
  std::vector<std::pair<std::string, std::vector<std::byte>>> out;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    for (const auto& subrecord : record.subrecords) {
      std::string key = record.header.signature.to_string();
      key += '/';
      key += subrecord.signature.to_string();
      out.emplace_back(std::move(key), subrecord.data);
    }
  });
  return out;
}
TEST(PluginLocalization, LocalizeConvertsInlineStringsAndFlipsTheFlag) {
  auto plugin = read(0u);
  LocalizationTables tables;
  const auto result = fo4::localize_plugin(plugin, tables);
  EXPECT_EQ(result.status, Status::converted);
  EXPECT_EQ(result.converted, 6u);
  EXPECT_EQ(result.empty_text, 1u);
  EXPECT_TRUE(plugin.header.tes4_flags.is_localized());
  EXPECT_TRUE(plugin.tes4.header.flags.is_localized());
  EXPECT_EQ(payloads(plugin, k_race_key, k_edid).at(0), zstr("RadicleRace"));
  EXPECT_EQ(payloads(plugin, k_race_key, k_full).at(0), words(1));
  EXPECT_EQ(payloads(plugin, k_race_key, k_desc).at(0), words(1));
  EXPECT_EQ(payloads(plugin, k_race_key, k_desc).at(1), words(0));
  EXPECT_EQ(payloads(plugin, k_quest_key, k_cnam).at(0), words(2));
  EXPECT_EQ(payloads(plugin, k_info_key, k_nam1).at(0), words(1));
  EXPECT_EQ(payloads(plugin, k_info_key, k_rnam).at(0), words(2));
  EXPECT_EQ(tables.strings.entries.size(), 2u);
  EXPECT_EQ(tables.dlstrings.entries.size(), 2u);
  EXPECT_EQ(tables.ilstrings.entries.size(), 1u);
  EXPECT_EQ(stored_text(tables.strings, 1), "Race name");
  EXPECT_EQ(stored_text(tables.strings, 2), "Prompt");
  EXPECT_EQ(stored_text(tables.dlstrings, 1), "Race description");
  EXPECT_EQ(stored_text(tables.dlstrings, 2), "Quest log entry");
  EXPECT_EQ(stored_text(tables.ilstrings, 1), "Response text");
  EXPECT_EQ(stored_text(tables.strings, 3), "<missing>");
}
TEST(PluginLocalization, LocalizeThenDelocalizeRestoresEveryPayload) {
  auto plugin = read(0u);
  const auto before = subrecord_map(plugin);
  LocalizationTables tables;
  ASSERT_EQ(fo4::localize_plugin(plugin, tables).status, Status::converted);
  const auto result = fo4::delocalize_plugin(plugin, tables);
  EXPECT_EQ(result.status, Status::converted);
  EXPECT_EQ(result.converted, 6u);
  EXPECT_EQ(result.empty_text, 1u);
  EXPECT_FALSE(plugin.header.tes4_flags.is_localized());
  EXPECT_FALSE(plugin.tes4.header.flags.is_localized());
  EXPECT_EQ(subrecord_map(plugin), before);
}
TEST(PluginLocalization, LocalizeRefusesAPayloadThatIsNotOneTerminatedString) {
  auto plugin = read(0u, std::vector<std::byte>{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}});
  const auto before = subrecord_map(plugin);
  LocalizationTables tables;
  const auto result = fo4::localize_plugin(plugin, tables);
  EXPECT_EQ(result.status, Status::unconvertible_field);
  EXPECT_EQ(result.converted, 0u);
  EXPECT_EQ(result.empty_text, 0u);
  EXPECT_FALSE(plugin.header.tes4_flags.is_localized());
  EXPECT_EQ(subrecord_map(plugin), before);
  EXPECT_TRUE(tables.strings.entries.empty());
  EXPECT_TRUE(tables.dlstrings.entries.empty());
  EXPECT_TRUE(tables.ilstrings.entries.empty());
}
TEST(PluginLocalization, LocalizeRefusesAnAlreadyLocalizedPlugin) {
  auto plugin = read(0u);
  LocalizationTables tables;
  ASSERT_EQ(fo4::localize_plugin(plugin, tables).status, Status::converted);
  const auto before = subrecord_map(plugin);
  const auto result = fo4::localize_plugin(plugin, tables);
  EXPECT_EQ(result.status, Status::already_localized);
  EXPECT_EQ(result.converted, 0u);
  EXPECT_EQ(subrecord_map(plugin), before);
  EXPECT_EQ(tables.strings.entries.size(), 2u);
  EXPECT_EQ(tables.dlstrings.entries.size(), 2u);
  EXPECT_EQ(tables.ilstrings.entries.size(), 1u);
}
TEST(PluginLocalization, DelocalizeRefusesAPluginThatIsNotLocalized) {
  auto plugin = read(0u);
  const auto before = subrecord_map(plugin);
  LocalizationTables tables;
  ASSERT_EQ(fo4::localize_plugin(plugin, tables).status, Status::converted);
  auto plain = read(0u);
  const auto result = fo4::delocalize_plugin(plain, tables);
  EXPECT_EQ(result.status, Status::not_localized);
  EXPECT_EQ(result.converted, 0u);
  EXPECT_EQ(subrecord_map(plain), before);
}
TEST(PluginLocalization, DelocalizeRefusesAPayloadThatIsNotAStringId) {
  auto plugin = read(0x80u);
  const auto before = subrecord_map(plugin);
  LocalizationTables tables;
  const auto result = fo4::delocalize_plugin(plugin, tables);
  EXPECT_EQ(result.status, Status::unconvertible_field);
  EXPECT_EQ(result.converted, 0u);
  EXPECT_TRUE(plugin.header.tes4_flags.is_localized());
  EXPECT_EQ(subrecord_map(plugin), before);
}
TEST(PluginLocalization, DelocalizeRefusesAStringIdMissingFromTheTable) {
  auto plugin = fo4::read_plugin(build_localized_reference(), "Patch.esp");
  LocalizationTables tables;
  fo4::localization::add_string(tables.dlstrings, "Race description");
  const auto before = subrecord_map(plugin);
  const auto result = fo4::delocalize_plugin(plugin, tables);
  EXPECT_EQ(result.status, Status::unresolved_string_id);
  EXPECT_EQ(result.converted, 0u);
  EXPECT_TRUE(plugin.header.tes4_flags.is_localized());
  EXPECT_EQ(subrecord_map(plugin), before);
}
TEST(PluginLocalization, DelocalizeResolvesAStoredStringId) {
  auto plugin = fo4::read_plugin(build_localized_reference(1), "Patch.esp");
  LocalizationTables tables;
  fo4::localization::add_string(tables.strings, "Race name");
  fo4::localization::add_string(tables.dlstrings, "Race description");
  const auto result = fo4::delocalize_plugin(plugin, tables);
  EXPECT_EQ(result.status, Status::converted);
  EXPECT_EQ(result.converted, 2u);
  EXPECT_EQ(result.empty_text, 0u);
  EXPECT_FALSE(plugin.header.tes4_flags.is_localized());
  EXPECT_EQ(payloads(plugin, k_race_key, k_full).at(0), zstr("Race name"));
  EXPECT_EQ(payloads(plugin, k_race_key, k_desc).at(0), zstr("Race description"));
}
TEST(PluginLocalization, LocalizedTablesWriteTheirThreeFiles) {
  auto plugin = read(0u);
  LocalizationTables tables;
  ASSERT_EQ(fo4::localize_plugin(plugin, tables).status, Status::converted);
  const fo4::test::TempDataDir dir;
  fo4::localization::write_localization_tables(tables, "Patch.esp", "en", dir.path());
  const auto strings_path = dir.path() / "Strings" / "Patch_en.STRINGS";
  const auto dlstrings_path = dir.path() / "Strings" / "Patch_en.DLSTRINGS";
  const auto ilstrings_path = dir.path() / "Strings" / "Patch_en.ILSTRINGS";
  EXPECT_TRUE(std::filesystem::exists(strings_path));
  EXPECT_TRUE(std::filesystem::exists(dlstrings_path));
  EXPECT_TRUE(std::filesystem::exists(ilstrings_path));
  const auto strings = fo4::localization::read_string_table_file(strings_path, StringTableKind::strings);
  const auto dlstrings = fo4::localization::read_string_table_file(dlstrings_path, StringTableKind::dlstrings);
  const auto ilstrings = fo4::localization::read_string_table_file(ilstrings_path, StringTableKind::ilstrings);
  EXPECT_EQ(strings.entries.size(), 2u);
  EXPECT_EQ(dlstrings.entries.size(), 2u);
  EXPECT_EQ(ilstrings.entries.size(), 1u);
  EXPECT_EQ(stored_text(strings, 1), "Race name");
  EXPECT_EQ(stored_text(strings, 2), "Prompt");
  EXPECT_EQ(stored_text(dlstrings, 1), "Race description");
  EXPECT_EQ(stored_text(dlstrings, 2), "Quest log entry");
  EXPECT_EQ(stored_text(ilstrings, 1), "Response text");
}
}  // namespace
}  // namespace sec_test_plugin_localization
