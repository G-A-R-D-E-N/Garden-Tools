#include "esm_test_helpers.hpp"
#include "esm_record_schema_fixture.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/condition_scopes.hpp"
#include "fo4/schema/ctda.hpp"

namespace sec_test_condition_scopes {
using fo4::test::esm::u32_bytes;
namespace {
fo4::test::ByteWriter make_ctda(std::uint16_t function, std::int32_t param1) {
  fo4::test::ByteWriter ctda;
  ctda.u8(0);
  ctda.u8(0);
  ctda.u8(0);
  ctda.u8(0);
  ctda.u32(0);
  ctda.u16(function);
  ctda.u16(0);
  ctda.i32(param1);
  ctda.i32(0);
  ctda.u32(0);
  ctda.u32(0);
  ctda.i32(-1);
  return ctda;
}
fo4::test::ByteWriter make_efit() {
  fo4::test::ByteWriter efit;
  efit.f32(1.0f);
  efit.u32(0);
  efit.u32(0);
  return efit;
}
struct EffectSpec {
  std::uint32_t effect_form_id;
  std::vector<std::uint16_t> condition_functions;
  bool has_efid = true;
  bool has_efit = true;
};
fo4::Plugin make_spell(const std::vector<EffectSpec>& effects) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x800, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "SPEL", 0);
  const auto record = fo4::test::begin_record(out, "SPEL", 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"CondSpell\0", 10});
  fo4::test::ByteWriter spit;
  for (int i = 0; i < 15; ++i) spit.u32(0);
  fo4::test::write_subrecord(out, "SPIT", spit.bytes);
  for (const auto& effect : effects) {
    if (effect.has_efid) {
      fo4::test::ByteWriter efid;
      efid.u32(effect.effect_form_id);
      fo4::test::write_subrecord(out, "EFID", efid.bytes);
    }
    if (effect.has_efit) { fo4::test::write_subrecord(out, "EFIT", make_efit().bytes); }
    for (const auto function : effect.condition_functions) { fo4::test::write_subrecord(out, "CTDA", make_ctda(function, 0).bytes); }
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Cond.esp");
}
const fo4::Record* spell_record(const fo4::Plugin& plugin) { return fo4::find_record(plugin, fo4::FormKey::parse("000800:Cond.esp")); }
fo4::schema::ConditionScopeDescriptor spel_descriptor() {
  const auto path = fo4::schema::scoped_condition_path( fo4::Signature::from_string("SPEL"), "Effects[0].Conditions");
  return path->descriptor;
}
std::optional<std::vector<fo4::CtdaCondition>> read_opt( const fo4::Record& record,
    const fo4::schema::ConditionScopeDescriptor& descriptor, std::size_t index) {
  const auto result = fo4::schema::read_scoped_conditions(record, descriptor, index);
  if (!result.ok) return std::nullopt;
  return result.conditions;
}
fo4::schema::ConditionScopeDescriptor qust_descriptor() {
  const auto path = fo4::schema::scoped_condition_path( fo4::Signature::from_string("QUST"), "Aliases[0].Conditions");
  return path->descriptor;
}
enum class AliasKind { reference, location, collection };
struct AliasSpec {
  AliasKind kind;
  std::uint32_t id;
  std::vector<std::uint16_t> condition_functions;
  std::vector<std::string> post_condition_fields = {};
};
void write_u32_subrecord(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t value) {
  fo4::test::ByteWriter data;
  data.u32(value);
  fo4::test::write_subrecord(out, signature, data.bytes);
}
fo4::Plugin make_quest(const std::vector<std::uint16_t>& dialog_functions, const std::vector<AliasSpec>& aliases) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x800, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "QUST", 0);
  const auto record = fo4::test::begin_record(out, "QUST", 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"CondQuest\0", 10});
  for (const auto function : dialog_functions) { fo4::test::write_subrecord(out, "CTDA", make_ctda(function, 0).bytes); }
  write_u32_subrecord(out, "ANAM", static_cast<std::uint32_t>(aliases.size()));
  for (const auto& alias : aliases) {
    if (alias.kind == AliasKind::collection) {
      write_u32_subrecord(out, "ALCS", alias.id);
      fo4::test::write_subrecord(out, "ALMI", std::vector<std::byte>{std::byte{1}});
    }
    write_u32_subrecord(out, alias.kind == AliasKind::location ? "ALLS" : "ALST", alias.id);
    fo4::test::write_subrecord(out, "ALID", std::string_view{"A\0", 2});
    for (const auto function : alias.condition_functions) { fo4::test::write_subrecord(out, "CTDA", make_ctda(function, 0).bytes); }
    for (const auto& field : alias.post_condition_fields) { write_u32_subrecord(out, field, 0); }
    fo4::test::write_subrecord(out, "ALED", std::span<const std::byte>{});
  }
  fo4::test::write_subrecord(out, "NNAM", std::string_view{"\0", 1});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Cond.esp");
}
const fo4::Record* quest_record(const fo4::Plugin& plugin) { return fo4::find_record(plugin, fo4::FormKey::parse("000800:Cond.esp")); }
std::optional<std::size_t> first_index_of(const fo4::Record& record, std::string_view signature) {
  const auto sig = fo4::Signature::from_string(signature);
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) { if (record.subrecords[i].signature == sig) return i; }
  return std::nullopt;
}
fo4::Plugin make_quest_raw( const std::vector<std::pair<std::string, std::vector<std::byte>>>& body) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x800, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "QUST", 0);
  const auto record = fo4::test::begin_record(out, "QUST", 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"CondQuest\0", 10});
  for (const auto& [signature, data] : body) {
    fo4::test::write_subrecord(out, signature, std::span<const std::byte>{data});
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Cond.esp");
}
}  // namespace
TEST(ConditionScopes, ResolvesEffectPathForKnownRecords) {
  const auto spel = fo4::schema::scoped_condition_path( fo4::Signature::from_string("SPEL"), "Effects[2].Conditions");
  ASSERT_TRUE(spel.has_value());
  EXPECT_EQ(spel->descriptor.record, fo4::Signature::from_string("SPEL"));
  EXPECT_EQ(spel->container_index, 2u);
  for (const auto* record : {"ALCH", "ENCH", "INGR", "SPEL"}) {
    EXPECT_TRUE(fo4::schema::scoped_condition_path( fo4::Signature::from_string(record), "Effects[0].Conditions") .has_value());
  }
  const auto lower = fo4::schema::scoped_condition_path( fo4::Signature::from_string("SPEL"), "effects[1].conditions");
  ASSERT_TRUE(lower.has_value());
  EXPECT_EQ(lower->container_index, 1u);
  for (const auto path : {" Effects[0].Conditions ", "Effects[ 0 ].Conditions", "Effects[0] . Conditions", "Effects[0]. Conditions "}) {
    const auto spaced = fo4::schema::scoped_condition_path( fo4::Signature::from_string("SPEL"), path);
    ASSERT_TRUE(spaced.has_value()) << path;
    EXPECT_EQ(spaced->container_index, 0u);
  }
}
TEST(ConditionScopes, RejectsUnknownRecordsAndMalformedPaths) {
  EXPECT_FALSE(fo4::schema::scoped_condition_path( fo4::Signature::from_string("WEAP"), "Effects[0].Conditions") .has_value());
  const auto spel = fo4::Signature::from_string("SPEL");
  EXPECT_FALSE(fo4::schema::scoped_condition_path(spel, "Conditions").has_value());
  EXPECT_FALSE(fo4::schema::scoped_condition_path(spel, "Effects[0].Keywords").has_value());
  EXPECT_FALSE(fo4::schema::scoped_condition_path(spel, "Effects[0]").has_value());
  EXPECT_FALSE(fo4::schema::scoped_condition_path(spel, "Effects.Conditions").has_value());
  EXPECT_FALSE(fo4::schema::scoped_condition_path(spel, "Effects[x].Conditions").has_value());
  EXPECT_FALSE(fo4::schema::scoped_condition_path(spel, "Effects [0].Conditions").has_value());
  EXPECT_FALSE(fo4::schema::scoped_condition_path(spel, "Effects[-1].Conditions").has_value());
  EXPECT_FALSE(fo4::schema::scoped_condition_path(spel, "Effects[0.Conditions").has_value());
  EXPECT_FALSE(fo4::schema::scoped_condition_path(spel, "Effects[0]].Conditions").has_value());
  EXPECT_FALSE(fo4::schema::scoped_condition_path(spel, "Effects[0].Conditions.more").has_value());
  EXPECT_FALSE(fo4::schema::scoped_condition_path(spel, "Effects[0]..Conditions").has_value());
}
TEST(ConditionScopes, ReadsScopedConditionsPerEffect) {
  auto plugin = make_spell({{0x00000801, {1, 2}}, {0x00000802, {5}}, {0x00000803, {}}});
  const auto* record = spell_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto descriptor = spel_descriptor();
  const auto first = read_opt(*record, descriptor, 0);
  ASSERT_TRUE(first.has_value());
  ASSERT_EQ(first->size(), 2u);
  EXPECT_EQ((*first)[0].function, 1u);
  EXPECT_EQ((*first)[1].function, 2u);
  const auto second = read_opt(*record, descriptor, 1);
  ASSERT_TRUE(second.has_value());
  ASSERT_EQ(second->size(), 1u);
  EXPECT_EQ((*second)[0].function, 5u);
  const auto third = read_opt(*record, descriptor, 2);
  ASSERT_TRUE(third.has_value());
  EXPECT_TRUE(third->empty());
  EXPECT_FALSE(read_opt(*record, descriptor, 3).has_value());
}
TEST(ConditionScopes, SetReplacesOnlyTargetEffect) {
  auto plugin = make_spell({{0x00000801, {1, 2}}, {0x00000802, {5}}});
  const auto descriptor = spel_descriptor();
  const auto key = fo4::FormKey::parse("000800:Cond.esp");
  fo4::CtdaCondition replacement;
  replacement.function = 42;
  const std::vector<fo4::CtdaCondition> conditions{replacement};
  const auto status = fo4::schema::set_record_scoped_conditions( plugin, key, descriptor, 0, conditions);
  EXPECT_EQ(status, fo4::schema::ScopedConditionStatus::updated);
  const auto bytes = fo4::write_plugin(plugin);
  const auto reread = fo4::read_plugin(bytes, "Cond.esp");
  const auto* record = spell_record(reread);
  ASSERT_NE(record, nullptr);
  const auto first = read_opt(*record, descriptor, 0);
  ASSERT_TRUE(first.has_value());
  ASSERT_EQ(first->size(), 1u);
  EXPECT_EQ((*first)[0].function, 42u);
  const auto second = read_opt(*record, descriptor, 1);
  ASSERT_TRUE(second.has_value());
  ASSERT_EQ(second->size(), 1u);
  EXPECT_EQ((*second)[0].function, 5u);
}
TEST(ConditionScopes, SetIntoEmptyEffectInsertsWithoutDisturbingSiblings) {
  auto plugin = make_spell({{0x00000801, {1}}, {0x00000802, {}}});
  const auto descriptor = spel_descriptor();
  const auto key = fo4::FormKey::parse("000800:Cond.esp");
  fo4::CtdaCondition added;
  added.function = 7;
  const std::vector<fo4::CtdaCondition> conditions{added};
  const auto status = fo4::schema::set_record_scoped_conditions( plugin, key, descriptor, 1, conditions);
  EXPECT_EQ(status, fo4::schema::ScopedConditionStatus::updated);
  const auto bytes = fo4::write_plugin(plugin);
  const auto reread = fo4::read_plugin(bytes, "Cond.esp");
  const auto* record = spell_record(reread);
  ASSERT_NE(record, nullptr);
  const auto first = read_opt(*record, descriptor, 0);
  ASSERT_TRUE(first.has_value());
  ASSERT_EQ(first->size(), 1u);
  EXPECT_EQ((*first)[0].function, 1u);
  const auto second = read_opt(*record, descriptor, 1);
  ASSERT_TRUE(second.has_value());
  ASSERT_EQ(second->size(), 1u);
  EXPECT_EQ((*second)[0].function, 7u);
}
TEST(ConditionScopes, ClearScopedConditionsLeavesSiblingsIntact) {
  auto plugin = make_spell({{0x00000801, {1, 2}}, {0x00000802, {5}}});
  const auto descriptor = spel_descriptor();
  const auto key = fo4::FormKey::parse("000800:Cond.esp");
  const std::vector<fo4::CtdaCondition> empty;
  const auto status = fo4::schema::set_record_scoped_conditions( plugin, key, descriptor, 0, empty);
  EXPECT_EQ(status, fo4::schema::ScopedConditionStatus::updated);
  const auto* record = spell_record(plugin);
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(read_opt(*record, descriptor, 0)->empty());
  EXPECT_EQ(read_opt(*record, descriptor, 1)->size(), 1u);
}
TEST(ConditionScopes, ReportsIndexAndRecordFailures) {
  auto plugin = make_spell({{0x00000801, {1}}});
  const auto descriptor = spel_descriptor();
  const std::vector<fo4::CtdaCondition> empty;
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), descriptor, 4, empty),
            fo4::schema::ScopedConditionStatus::container_index_out_of_range);
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("00099A:Cond.esp"), descriptor, 0, empty),
            fo4::schema::ScopedConditionStatus::record_missing);
}
TEST(ConditionScopes, SegmentsEffectsWithoutLeadingEfid) {
  auto plugin = make_spell({
      {0x00000801, {1}, true, true}, {0x00000000, {2}, false, true}, {0x00000803, {3}, true, true}, });
  const auto descriptor = spel_descriptor();
  const auto* record = spell_record(plugin);
  ASSERT_NE(record, nullptr);
  ASSERT_TRUE(read_opt(*record, descriptor, 2).has_value());
  EXPECT_FALSE(read_opt(*record, descriptor, 3).has_value());
  EXPECT_EQ(read_opt(*record, descriptor, 0)->at(0).function, 1u);
  EXPECT_EQ(read_opt(*record, descriptor, 1)->at(0).function, 2u);
  EXPECT_EQ(read_opt(*record, descriptor, 2)->at(0).function, 3u);
  fo4::CtdaCondition replacement;
  replacement.function = 55;
  const std::vector<fo4::CtdaCondition> conditions{replacement};
  const auto status = fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), descriptor, 1, conditions);
  EXPECT_EQ(status, fo4::schema::ScopedConditionStatus::updated);
  const auto bytes = fo4::write_plugin(plugin);
  const auto reread = fo4::read_plugin(bytes, "Cond.esp");
  const auto* rewritten = spell_record(reread);
  ASSERT_NE(rewritten, nullptr);
  EXPECT_EQ(read_opt(*rewritten, descriptor, 0)->at(0).function, 1u);
  const auto middle = read_opt(*rewritten, descriptor, 1);
  ASSERT_EQ(middle->size(), 1u);
  EXPECT_EQ(middle->at(0).function, 55u);
  EXPECT_EQ(read_opt(*rewritten, descriptor, 2)->at(0).function, 3u);
}
TEST(ConditionScopes, SegmentsCtdaOnlyLeadingEffect) {
  auto plugin = make_spell({
      {0x00000000, {9}, false, false}, {0x00000802, {5}, true, true}, });
  const auto descriptor = spel_descriptor();
  const auto* record = spell_record(plugin);
  ASSERT_NE(record, nullptr);
  ASSERT_TRUE(read_opt(*record, descriptor, 1).has_value());
  EXPECT_FALSE(read_opt(*record, descriptor, 2).has_value());
  EXPECT_EQ(read_opt(*record, descriptor, 0)->at(0).function, 9u);
  EXPECT_EQ(read_opt(*record, descriptor, 1)->at(0).function, 5u);
}
TEST(ConditionScopes, AliasScannerSegmentsInterleavedAliasesWithIndexParity) {
  auto plugin = make_quest( {100}, {
          {AliasKind::reference, 0, {1}}, {AliasKind::location, 1, {2, 3}}, {AliasKind::collection, 2, {}}, {AliasKind::reference, 3, {}}, });
  const auto descriptor = qust_descriptor();
  const auto* record = quest_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto first = read_opt(*record, descriptor, 0);
  ASSERT_TRUE(first.has_value());
  ASSERT_EQ(first->size(), 1u);
  EXPECT_EQ((*first)[0].function, 1u);
  const auto second = read_opt(*record, descriptor, 1);
  ASSERT_TRUE(second.has_value());
  ASSERT_EQ(second->size(), 2u);
  EXPECT_EQ((*second)[0].function, 2u);
  EXPECT_EQ((*second)[1].function, 3u);
  const auto collection = read_opt(*record, descriptor, 2);
  ASSERT_TRUE(collection.has_value());
  EXPECT_TRUE(collection->empty());
  const auto empty_ref = read_opt(*record, descriptor, 3);
  ASSERT_TRUE(empty_ref.has_value());
  EXPECT_TRUE(empty_ref->empty());
  const auto oob = fo4::schema::read_scoped_conditions(*record, descriptor, 4);
  EXPECT_FALSE(oob.ok);
  EXPECT_EQ(oob.error, fo4::schema::ScopedConditionStatus::container_index_out_of_range);
}
TEST(ConditionScopes, EachCollectionUnitIsOneAliasIndex) {
  auto plugin = make_quest( {}, {
          {AliasKind::reference, 0, {1}}, {AliasKind::collection, 10, {2}}, {AliasKind::collection, 11, {3}}, {AliasKind::reference, 4, {5}},
          {AliasKind::location, 5, {6}}, });
  const auto descriptor = qust_descriptor();
  const auto* record = quest_record(plugin);
  ASSERT_NE(record, nullptr);
  const std::uint16_t expected[] = {1, 2, 3, 5, 6};
  for (std::size_t index = 0; index < 5; ++index) {
    EXPECT_EQ(read_opt(*record, descriptor, index)->at(0).function, expected[index]);
  }
  const auto oob = fo4::schema::read_scoped_conditions(*record, descriptor, 5);
  EXPECT_FALSE(oob.ok);
  EXPECT_EQ(oob.error, fo4::schema::ScopedConditionStatus::container_index_out_of_range);
}
TEST(ConditionScopes, SetAliasConditionsLeavesSiblingsAndDialogConditionsIntact) {
  auto plugin = make_quest( {100}, {
          {AliasKind::reference, 0, {1}}, {AliasKind::location, 1, {2, 3}}, {AliasKind::collection, 2, {}}, {AliasKind::reference, 3, {8}}, });
  const auto descriptor = qust_descriptor();
  const auto key = fo4::FormKey::parse("000800:Cond.esp");
  fo4::CtdaCondition replacement;
  replacement.function = 55;
  const std::vector<fo4::CtdaCondition> conditions{replacement};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions(plugin, key, descriptor, 1, conditions), fo4::schema::ScopedConditionStatus::updated);
  const auto bytes = fo4::write_plugin(plugin);
  const auto reread = fo4::read_plugin(bytes, "Cond.esp");
  const auto* record = quest_record(reread);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(read_opt(*record, descriptor, 0)->at(0).function, 1u);
  const auto middle = read_opt(*record, descriptor, 1);
  ASSERT_EQ(middle->size(), 1u);
  EXPECT_EQ(middle->at(0).function, 55u);
  EXPECT_EQ(read_opt(*record, descriptor, 3)->at(0).function, 8u);
  bool dialog_condition_present = false;
  const auto alias_begin = std::find_if(record->subrecords.begin(), record->subrecords.end(), [](const auto& member) {
    return member.signature == fo4::Signature::from_string("ANAM");
  });
  for (const auto& condition : fo4::read_ctda_conditions_in( *record, 0, static_cast<std::size_t>(alias_begin - record->subrecords.begin()))) {
    if (condition.function == 100u) dialog_condition_present = true;
  }
  EXPECT_TRUE(dialog_condition_present);
}
TEST(ConditionScopes, InsertsConditionsAtCanonicalPositionForReferenceAlias) {
  auto plugin = make_quest( {}, {
          {AliasKind::reference, 0, {}, {"KWDA"}}, });
  const auto descriptor = qust_descriptor();
  const auto key = fo4::FormKey::parse("000800:Cond.esp");
  fo4::CtdaCondition added;
  added.function = 7;
  const std::vector<fo4::CtdaCondition> conditions{added};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions(plugin, key, descriptor, 0, conditions), fo4::schema::ScopedConditionStatus::updated);
  const auto* record = quest_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto ctda = first_index_of(*record, "CTDA");
  const auto kwda = first_index_of(*record, "KWDA");
  ASSERT_TRUE(ctda.has_value());
  ASSERT_TRUE(kwda.has_value());
  EXPECT_LT(*ctda, *kwda);
  EXPECT_EQ(read_opt(*record, descriptor, 0)->at(0).function, 7u);
}
TEST(ConditionScopes, InsertsConditionsBeforeAlccForLocationAlias) {
  auto plugin = make_quest( {}, {
          {AliasKind::location, 0, {}, {"ALCC"}}, });
  const auto descriptor = qust_descriptor();
  const auto key = fo4::FormKey::parse("000800:Cond.esp");
  fo4::CtdaCondition added;
  added.function = 7;
  const std::vector<fo4::CtdaCondition> conditions{added};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions(plugin, key, descriptor, 0, conditions), fo4::schema::ScopedConditionStatus::updated);
  const auto* record = quest_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto ctda = first_index_of(*record, "CTDA");
  const auto alcc = first_index_of(*record, "ALCC");
  ASSERT_TRUE(ctda.has_value());
  ASSERT_TRUE(alcc.has_value());
  EXPECT_LT(*ctda, *alcc);
}
TEST(ConditionScopes, CollectionAliasConditionsStayInsideItsBody) {
  auto plugin = make_quest( {}, {
          {AliasKind::reference, 0, {1}}, {AliasKind::collection, 1, {}}, });
  const auto descriptor = qust_descriptor();
  const auto key = fo4::FormKey::parse("000800:Cond.esp");
  fo4::CtdaCondition added;
  added.function = 9;
  const std::vector<fo4::CtdaCondition> conditions{added};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions(plugin, key, descriptor, 1, conditions), fo4::schema::ScopedConditionStatus::updated);
  const auto* record = quest_record(plugin);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(read_opt(*record, descriptor, 1)->at(0).function, 9u);
  const auto alcs = first_index_of(*record, "ALCS");
  ASSERT_TRUE(alcs.has_value());
  EXPECT_EQ(record->subrecords.at(*alcs + 4).signature.to_string(), "CTDA");
}
TEST(ConditionScopes, MalformedAliasStructureFailsClosed) {
  const auto descriptor = qust_descriptor();
  const auto key = fo4::FormKey::parse("000800:Cond.esp");
  const std::vector<fo4::CtdaCondition> empty;
  const std::vector<std::vector<std::pair<std::string, std::vector<std::byte>>>> malformed = {
      {{"ANAM", u32_bytes(1)}, {"ALST", u32_bytes(0)}, {"ALID", {std::byte{'A'}, std::byte{0}}}, {"CTDA", make_ctda(1, 0).bytes}},
      {{"ANAM", u32_bytes(1)}, {"ALCS", u32_bytes(0)}, {"ALMI", {std::byte{0}, std::byte{0}}}}, {{"ANAM", u32_bytes(1)}, {"ALCS", u32_bytes(0)}, {"ALMI", {std::byte{1}}}}, {{"ANAM", u32_bytes(1)}, {"ANAM", u32_bytes(2)}},
      {{"ALST", u32_bytes(0)}, {"ALID", {std::byte{'A'}, std::byte{0}}}, {"ALED", {}}}, {{"ANAM", u32_bytes(1)}, {"ALST", {std::byte{0}, std::byte{0}}},
       {"ALID", {std::byte{'A'}, std::byte{0}}}, {"ALED", {}}}, {{"ANAM", u32_bytes(1)}, {"ALCS", {std::byte{0}, std::byte{0}}}},
      {{"ANAM", u32_bytes(1)}, {"ALST", u32_bytes(0)}, {"ALID", {std::byte{'A'}, std::byte{0}}}, {"ALED", {}}, {"NNAM", {std::byte{0}}}, {"ALST", u32_bytes(0)},
       {"ALID", {std::byte{'A'}, std::byte{0}}}, {"ALED", {}}}, };
  for (const auto& body : malformed) {
    auto plugin = make_quest_raw(body);
    const auto* record = quest_record(plugin);
    ASSERT_NE(record, nullptr);
    const auto read = fo4::schema::read_scoped_conditions(*record, descriptor, 0);
    EXPECT_FALSE(read.ok);
    EXPECT_EQ(read.error, fo4::schema::ScopedConditionStatus::alias_structure_invalid);
    EXPECT_EQ(fo4::schema::set_record_scoped_conditions(plugin, key, descriptor, 0, empty), fo4::schema::ScopedConditionStatus::alias_structure_invalid);
  }
}
TEST(ConditionScopes, RefusesScopeHoldingSeveralConditionLists) {
  auto plugin = make_quest_raw({
      {"ANAM", u32_bytes(1)}, {"ALST", u32_bytes(0)}, {"ALID", {std::byte{'A'}, std::byte{0}}}, {"CTDA", make_ctda(1, 0).bytes}, {"ALFA", u32_bytes(0)},
      {"CTDA", make_ctda(2, 0).bytes}, {"ALED", {}}, {"NNAM", {std::byte{0}}}, });
  const auto before = plugin;
  const auto* record = quest_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto read = fo4::schema::read_scoped_conditions(*record, qust_descriptor(), 0);
  EXPECT_FALSE(read.ok);
  EXPECT_EQ(read.error, fo4::schema::ScopedConditionStatus::multiple_lists);
  EXPECT_TRUE(read.conditions.empty());
  fo4::CtdaCondition replacement;
  replacement.function = 42;
  const std::vector<fo4::CtdaCondition> conditions{replacement};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), qust_descriptor(), 0, conditions),
            fo4::schema::ScopedConditionStatus::multiple_lists);
  EXPECT_EQ(fo4::write_plugin(plugin), fo4::write_plugin(before));
}
}  // namespace sec_test_condition_scopes

namespace sec_test_condition_scopes_records {
using fo4::test::esm::u32_bytes; using fo4::test::esm::zstr;
namespace {
using namespace fo4::test::scope;
Body pack_body(const Functions& top_level, const std::vector<Functions>& branches) {
  Body body;
  for (const auto function : top_level) body.push_back({"CTDA", ctda_bytes(function)});
  for (const auto& branch : branches) {
    body.push_back({"ANAM", zstr("Sandbox")});
    body.push_back({"CITC", u32_bytes(static_cast<std::uint32_t>(branch.size()))});
    for (const auto function : branch) body.push_back({"CTDA", ctda_bytes(function)});
    body.push_back({"PRCB", zeros(8)});
  }
  return body;
}
}  // namespace
TEST(ConditionScopesRecords, ResolvesPackBranchAndQuestTargetPaths) {
  for (const auto path : {"Branches[0].Conditions", "branches[2].conditions", " Branches[1] . Conditions "}) {
    EXPECT_TRUE(descriptor_for("PACK", path).has_value()) << path;
  }
  EXPECT_TRUE(descriptor_for("QUST", "Targets[0].Conditions").has_value());
  EXPECT_TRUE(descriptor_for("QUST", "Aliases[0].Conditions").has_value());
  EXPECT_FALSE(descriptor_for("PACK", "Targets[0].Conditions").has_value());
  EXPECT_FALSE(descriptor_for("QUST", "Branches[0].Conditions").has_value());
  EXPECT_FALSE(descriptor_for("PACK", "Conditions").has_value());
  EXPECT_FALSE(descriptor_for("PACK", "Branches[0].Keywords").has_value());
  EXPECT_FALSE(descriptor_for("PACK", "Branches[x].Conditions").has_value());
}
TEST(ConditionScopesRecords, PackBranchInsertsIntoEmptyBranchAndUpdatesCount) {
  auto plugin = make_plugin("PACK", pack_body({100}, {{1}, {}}));
  const auto descriptor = descriptor_for("PACK", "Branches[1].Conditions");
  ASSERT_TRUE(descriptor.has_value());
  const auto key = fo4::FormKey::parse("000800:Cond.esp");
  const std::vector<fo4::CtdaCondition> conditions{[] {
    fo4::CtdaCondition condition;
    condition.function = 7;
    return condition;
  }()};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions(plugin, key, *descriptor, 1, conditions), fo4::schema::ScopedConditionStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(functions_in(*record, *descriptor, 0), Functions{1});
  EXPECT_EQ(functions_in(*record, *descriptor, 1), Functions{7});
  EXPECT_EQ(citc_counts(*record), (std::vector<std::uint32_t>{1, 1}));
  EXPECT_EQ(fo4::schema::read_scoped_conditions(*record, *descriptor, 2).error, fo4::schema::ScopedConditionStatus::container_index_out_of_range);
}
TEST(ConditionScopesRecords, PackBranchReplaceLeavesTopLevelAndEarlierBranchIdentical) {
  auto plugin = make_plugin("PACK", pack_body({100}, {{1}, {2}}));
  const auto descriptor = descriptor_for("PACK", "Branches[1].Conditions");
  ASSERT_TRUE(descriptor.has_value());
  const auto before = cond_record(plugin)->subrecords;
  const auto second_anam = index_of_nth(*cond_record(plugin), "ANAM", 1);
  ASSERT_LT(second_anam, before.size());
  fo4::CtdaCondition replacement;
  replacement.function = 9;
  const std::vector<fo4::CtdaCondition> conditions{replacement};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), *descriptor, 1, conditions),
            fo4::schema::ScopedConditionStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  expect_prefix_unchanged(before, *record, second_anam);
  EXPECT_EQ(functions_in(*record, *descriptor, 0), Functions{1});
  EXPECT_EQ(functions_in(*record, *descriptor, 1), Functions{9});
  EXPECT_EQ(fo4::read_ctda_conditions_in(*record, 0, index_of_nth(*record, "ANAM", 0)).at(0).function, 100u);
}
TEST(ConditionScopesRecords, PackBranchRefusesBranchHoldingSeveralLists) {
  auto plugin = make_plugin("PACK", {
      {"ANAM", zstr("Sandbox")}, {"CITC", u32_bytes(2)}, {"CTDA", ctda_bytes(1)}, {"PRCB", zeros(8)}, {"CTDA", ctda_bytes(2)}, });
  const auto descriptor = descriptor_for("PACK", "Branches[0].Conditions");
  ASSERT_TRUE(descriptor.has_value());
  const auto before = plugin;
  const auto read = fo4::schema::read_scoped_conditions(*cond_record(plugin), *descriptor, 0);
  EXPECT_FALSE(read.ok);
  EXPECT_EQ(read.error, fo4::schema::ScopedConditionStatus::multiple_lists);
  const std::vector<fo4::CtdaCondition> conditions{fo4::CtdaCondition{}};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), *descriptor, 0, conditions),
            fo4::schema::ScopedConditionStatus::multiple_lists);
  EXPECT_EQ(fo4::write_plugin(plugin), fo4::write_plugin(before));
}
TEST(ConditionScopesRecords, QuestTargetInsertsIntoEmptyTargetAfterQsta) {
  auto plugin = make_plugin("QUST", {
      {"QOBJ", zeros(2)}, {"FNAM", zeros(4)}, {"NNAM", zstr("Find")}, {"QSTA", zeros(12)}, {"CTDA", ctda_bytes(1)}, {"QSTA", zeros(12)}, {"QOBJ", zeros(2)},
      {"FNAM", zeros(4)}, {"NNAM", zstr("Kill")}, {"QSTA", zeros(12)}, {"CTDA", ctda_bytes(3)}, {"ANAM", u32_bytes(0)}, });
  const auto descriptor = descriptor_for("QUST", "Targets[1].Conditions");
  ASSERT_TRUE(descriptor.has_value());
  const std::vector<fo4::CtdaCondition> conditions{[] {
    fo4::CtdaCondition condition;
    condition.function = 7;
    return condition;
  }()};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), *descriptor, 1, conditions),
            fo4::schema::ScopedConditionStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(functions_in(*record, *descriptor, 0), Functions{1});
  EXPECT_EQ(functions_in(*record, *descriptor, 1), Functions{7});
  EXPECT_EQ(functions_in(*record, *descriptor, 2), Functions{3});
  EXPECT_LT(index_of_nth(*record, "CTDA", 1), index_of_nth(*record, "QOBJ", 1));
}
TEST(ConditionScopesRecords, QuestTargetReplaceLeavesDialogueAndEarlierTargetIdentical) {
  auto plugin = make_plugin("QUST", {
      {"CTDA", ctda_bytes(100)}, {"QOBJ", zeros(2)}, {"FNAM", zeros(4)}, {"NNAM", zstr("Find")}, {"QSTA", zeros(12)}, {"CITC", u32_bytes(1)},
      {"CTDA", ctda_bytes(1)}, {"QSTA", zeros(12)}, {"CITC", u32_bytes(1)}, {"CTDA", ctda_bytes(2)}, {"ANAM", u32_bytes(0)}, });
  const auto descriptor = descriptor_for("QUST", "Targets[1].Conditions");
  ASSERT_TRUE(descriptor.has_value());
  const auto before = cond_record(plugin)->subrecords;
  const auto second_qsta = index_of_nth(*cond_record(plugin), "QSTA", 1);
  ASSERT_LT(second_qsta, before.size());
  fo4::CtdaCondition replacement;
  replacement.function = 9;
  const std::vector<fo4::CtdaCondition> conditions{replacement};
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions( plugin, fo4::FormKey::parse("000800:Cond.esp"), *descriptor, 1, conditions),
            fo4::schema::ScopedConditionStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  expect_prefix_unchanged(before, *record, second_qsta);
  EXPECT_EQ(functions_in(*record, *descriptor, 0), Functions{1});
  EXPECT_EQ(functions_in(*record, *descriptor, 1), Functions{9});
  EXPECT_EQ(citc_counts(*record), (std::vector<std::uint32_t>{1, 1}));
}
TEST(ConditionScopesRecords, PackRootListReadAndWriteLeavesBranchIdentical) {
  auto plugin = make_plugin("PACK", pack_body({100}, {{1}}));
  const auto descriptor = descriptor_for("PACK", "Branches[0].Conditions");
  ASSERT_TRUE(descriptor.has_value());
  const auto before = cond_record(plugin)->subrecords;
  const auto branch_anam = index_of_nth(*cond_record(plugin), "ANAM", 0);
  ASSERT_LT(branch_anam, before.size());
  EXPECT_EQ(root_functions(*cond_record(plugin)), Functions{100});
  const std::vector<fo4::CtdaCondition> conditions{function_condition(9)};
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), conditions), fo4::ConditionMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  expect_suffix_unchanged(before, *record, branch_anam);
  EXPECT_EQ(root_functions(*record), Functions{9});
  EXPECT_EQ(functions_in(*record, *descriptor, 0), Functions{1});
}
TEST(ConditionScopesRecords, PackRootInsertsBeforeCombatStyleSlotAndKeepsBranch) {
  auto plugin = make_plugin("PACK", {
      {"PKDT", zeros(12)}, {"PKCU", zeros(12)}, {"ANAM", zstr("Sandbox")}, {"CITC", u32_bytes(1)}, {"CTDA", ctda_bytes(1)}, {"PRCB", zeros(8)}, });
  const auto descriptor = descriptor_for("PACK", "Branches[0].Conditions");
  ASSERT_TRUE(descriptor.has_value());
  EXPECT_TRUE(root_functions(*cond_record(plugin)).empty());
  const std::vector<fo4::CtdaCondition> conditions{function_condition(5)};
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), conditions), fo4::ConditionMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(index_of_nth(*record, "CTDA", 0) + 1, index_of_nth(*record, "PKCU", 0));
  EXPECT_EQ(root_functions(*record), Functions{5});
  EXPECT_EQ(functions_in(*record, *descriptor, 0), Functions{1});
}
TEST(ConditionScopesRecords, InfoRootInsertsBeforePrompt) {
  auto plugin = make_plugin("INFO", {
      {"TRDT", zeros(24)}, {"RNAM", zstr("Prompt")}, });
  const std::vector<fo4::CtdaCondition> conditions{function_condition(7)};
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), conditions), fo4::ConditionMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(index_of_nth(*record, "CTDA", 0) + 1, index_of_nth(*record, "RNAM", 0));
  EXPECT_EQ(root_functions(*record), Functions{7});
}
TEST(ConditionScopesRecords, RecordWithoutNestedScopesKeepsWholeRecordRules) {
  auto single = make_plugin("MISC", {{"CTDA", ctda_bytes(1)}, {"ANAM", u32_bytes(0)}});
  EXPECT_EQ(root_functions(*cond_record(single)), Functions{1});
  const std::vector<fo4::CtdaCondition> replacement{function_condition(5)};
  EXPECT_EQ(fo4::set_record_conditions(single, fo4::FormKey::parse("000800:Cond.esp"), replacement), fo4::ConditionMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(single), "Cond.esp");
  ASSERT_NE(cond_record(reread), nullptr);
  EXPECT_EQ(root_functions(*cond_record(reread)), Functions{5});
  auto several = make_plugin("SCEN", {
      {"PNAM", zeros(4)}, {"CTDA", ctda_bytes(1)}, {"ANAM", u32_bytes(0)}, {"CTDA", ctda_bytes(2)}, });
  const auto several_before = several;
  EXPECT_EQ(fo4::schema::read_root_conditions(*cond_record(several)).error, fo4::schema::ScopedConditionStatus::multiple_lists);
  EXPECT_EQ(fo4::set_record_conditions(several, fo4::FormKey::parse("000800:Cond.esp"), replacement), fo4::ConditionMutationStatus::multiple_lists);
  EXPECT_EQ(fo4::write_plugin(several), fo4::write_plugin(several_before));
  auto none = make_plugin("SPEL", {{"ANAM", u32_bytes(0)}});
  const auto none_before = none;
  EXPECT_EQ(fo4::set_record_conditions(none, fo4::FormKey::parse("000800:Cond.esp"), replacement), fo4::ConditionMutationStatus::no_condition_list);
  EXPECT_EQ(fo4::write_plugin(none), fo4::write_plugin(none_before));
}
TEST(ConditionScopesRecords, QuestRootListBesideTargetReadsAndWritesRoot) {
  auto plugin = make_plugin("QUST", {
      {"CTDA", ctda_bytes(100)}, {"QSTA", zeros(12)}, {"CTDA", ctda_bytes(1)}, });
  const auto target = descriptor_for("QUST", "Targets[0].Conditions");
  ASSERT_TRUE(target.has_value());
  const auto before = cond_record(plugin)->subrecords;
  const auto first_qsta = index_of_nth(*cond_record(plugin), "QSTA", 0);
  EXPECT_EQ(root_functions(*cond_record(plugin)), Functions{100});
  const std::vector<fo4::CtdaCondition> conditions{function_condition(9)};
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), conditions), fo4::ConditionMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  expect_suffix_unchanged(before, *record, first_qsta);
  EXPECT_EQ(root_functions(*record), Functions{9});
  EXPECT_EQ(functions_in(*record, *target, 0), Functions{1});
}
TEST(ConditionScopesRecords, QuestStoryManagerOnlyReadsEmptyAndInsertsDialogueBeforeNext) {
  auto plugin = make_plugin("QUST", {
      {"NEXT", zeros(0)}, {"CTDA", ctda_bytes(200)}, });
  const auto before = cond_record(plugin)->subrecords;
  EXPECT_TRUE(root_functions(*cond_record(plugin)).empty());
  const std::vector<fo4::CtdaCondition> conditions{function_condition(9)};
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), conditions), fo4::ConditionMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(index_of_nth(*record, "CTDA", 0) + 1, index_of_nth(*record, "NEXT", 0));
  EXPECT_EQ(root_functions(*record), Functions{9});
  expect_suffix_unchanged(before, 1, *record, 2);
}
TEST(ConditionScopesRecords, QuestDialogueOnlyBeforeNextReadsAndWrites) {
  auto plugin = make_plugin("QUST", {
      {"CTDA", ctda_bytes(100)}, {"NEXT", zeros(0)}, });
  const auto before = cond_record(plugin)->subrecords;
  EXPECT_EQ(root_functions(*cond_record(plugin)), Functions{100});
  const std::vector<fo4::CtdaCondition> conditions{function_condition(9)};
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), conditions), fo4::ConditionMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(root_functions(*record), Functions{9});
  expect_suffix_unchanged(before, 2, *record, 2);
}
TEST(ConditionScopesRecords, QuestDialogueAndStoryManagerListsEditDialogueOnly) {
  auto plugin = make_plugin("QUST", {
      {"CTDA", ctda_bytes(100)}, {"NEXT", zeros(0)}, {"CTDA", ctda_bytes(200)}, });
  const auto before = cond_record(plugin)->subrecords;
  EXPECT_EQ(root_functions(*cond_record(plugin)), Functions{100});
  const std::vector<fo4::CtdaCondition> conditions{function_condition(9)};
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), conditions), fo4::ConditionMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(root_functions(*record), Functions{9});
  expect_suffix_unchanged(before, 2, *record, 2);
}
TEST(ConditionScopesRecords, QuestRootExcludesStageLogEntryLists) {
  auto plugin = make_plugin("QUST", {
      {"CTDA", ctda_bytes(100)}, {"INDX", zeros(4)}, {"QSDT", zeros(1)}, {"CTDA", ctda_bytes(7)}, });
  const auto before = cond_record(plugin)->subrecords;
  const auto first_indx = index_of_nth(*cond_record(plugin), "INDX", 0);
  EXPECT_EQ(root_functions(*cond_record(plugin)), Functions{100});
  const std::vector<fo4::CtdaCondition> conditions{function_condition(9)};
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), conditions), fo4::ConditionMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp");
  const auto* record = cond_record(reread);
  ASSERT_NE(record, nullptr);
  expect_suffix_unchanged(before, *record, first_indx);
  EXPECT_EQ(root_functions(*record), Functions{9});
}
TEST(ConditionScopesRecords, QuestWithOnlyLogEntryListHasNoRootList) {
  auto plugin = make_plugin("QUST", {
      {"INDX", zeros(4)}, {"QSDT", zeros(1)}, {"CTDA", ctda_bytes(7)}, });
  const auto before = plugin;
  const auto read = fo4::schema::read_root_conditions(*cond_record(plugin));
  EXPECT_TRUE(read.ok);
  EXPECT_TRUE(read.conditions.empty());
  const std::vector<fo4::CtdaCondition> conditions{function_condition(9)};
  EXPECT_EQ(fo4::set_record_conditions(plugin, fo4::FormKey::parse("000800:Cond.esp"), conditions), fo4::ConditionMutationStatus::no_condition_list);
  EXPECT_EQ(fo4::write_plugin(plugin), fo4::write_plugin(before));
}
}  // namespace sec_test_condition_scopes_records
