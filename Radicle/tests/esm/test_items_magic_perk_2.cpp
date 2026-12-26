#include "esm_test_helpers.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_perk.h"
#include "fo4/forms/perk.hpp"
#include "fo4/plugin/placed_decode.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/preflight.hpp"
#include "fo4/schema/record_constraints.hpp"

#include <filesystem>
#include <fstream>
#include <utility>

namespace sec_test_perk_rows {
using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes; using fo4::test::esm::zstr;
namespace {
using Bytes = std::vector<std::byte>;
constexpr auto k_perk = "PERK";
constexpr auto k_key = "000D01:Patch.esp";
constexpr auto k_sound_key = "000D02:Patch.esp";
constexpr auto k_next_key = "000D03:Patch.esp";
constexpr std::uint32_t raw_id(std::uint32_t local_id) { return 0x01000000u | local_id; }
std::uint32_t raw_at(const Bytes& data, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t index = 0; index < 4; ++index) { value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[offset + index])) << (8 * index); }
  return value;
}
void append_record(ByteWriter& out, std::string_view signature, std::uint32_t form_id, std::string_view editor_id) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, form_id);
  fo4::test::write_subrecord(out, "EDID", zstr(editor_id));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
Bytes perk_data() {
  return Bytes{std::byte{0x01}, std::byte{0x02}, std::byte{0x04}, std::byte{0x01}, std::byte{0x00}};
}
Bytes effect_data() {
  return Bytes{std::byte{0x00}, std::byte{0x00}, std::byte{0x00}};
}
Bytes header_data() {
  return Bytes{std::byte{0x00}, std::byte{0x00}, std::byte{0x01}, std::byte{0x01}, std::byte{0x00}};
}
Bytes make_plugin(Bytes data, bool with_data = true) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm"}, 4, 0x900, 1.0f, 0);
  append_record(out, "SNDR", raw_id(0x0D02), "RadicleSound");
  append_record(out, "PERK", raw_id(0x0D03), "RadicleNextPerk");
  const auto group = fo4::test::begin_group(out, "PERK", 0);
  const auto record = fo4::test::begin_record(out, "PERK", 0, raw_id(0x0D01));
  fo4::test::write_subrecord(out, "EDID", zstr("RadiclePerk"));
  fo4::test::write_subrecord(out, "ICON", zstr("Interface/perk.swf"));
  if (with_data) { fo4::test::write_subrecord(out, "DATA", data); }
  fo4::test::write_subrecord(out, "SNAM", u32_bytes(0x00000A20));
  fo4::test::write_subrecord(out, "NNAM", u32_bytes(0x00000A21));
  fo4::test::write_subrecord(out, "FNAM", zstr("PerkMenu"));
  if (with_data) { fo4::test::write_subrecord(out, "DATA", effect_data()); }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
Bytes sub_bytes(const fo4::Plugin& plugin, std::string_view subrecord) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_key));
  if (record == nullptr) {
    ADD_FAILURE() << k_key;
    return {};
  }
  for (const auto& sub : record->subrecords) { if (sub.signature.to_string() == subrecord) return sub.data; }
  ADD_FAILURE() << subrecord;
  return {};
}
std::optional<fo4::schema::ScalarFieldDescriptor> scalar_field(std::string_view path) {
  return fo4::schema::scalar_field_descriptor(fo4::Signature::from_string(k_perk), path);
}
std::optional<fo4::schema::FormLinkFieldDescriptor> formlink_field(std::string_view path) {
  return fo4::schema::formlink_field_descriptor(fo4::Signature::from_string(k_perk), path);
}
}  // namespace
TEST(PerkRows, HeaderDataScalarsResolveOnTheHeaderDataOnly) {
  const auto trait = scalar_field("PERK\\Trait");
  const auto level = scalar_field("PERK\\Level");
  const auto ranks = scalar_field("PERK\\NumRanks");
  const auto playable = scalar_field("PERK\\Playable");
  const auto hidden = scalar_field("PERK\\Hidden");
  ASSERT_TRUE(trait.has_value());
  ASSERT_TRUE(level.has_value());
  ASSERT_TRUE(ranks.has_value());
  ASSERT_TRUE(playable.has_value());
  ASSERT_TRUE(hidden.has_value());
  EXPECT_EQ(trait->scalar.subrecord, fo4::Signature::from_string("DATA"));
  EXPECT_EQ(trait->scalar.offset, std::size_t{0});
  EXPECT_EQ(level->scalar.offset, std::size_t{1});
  EXPECT_EQ(ranks->scalar.offset, std::size_t{2});
  EXPECT_EQ(playable->scalar.offset, std::size_t{3});
  EXPECT_EQ(hidden->scalar.offset, std::size_t{4});
  EXPECT_EQ(playable->scalar.minimum_payload_size, std::size_t{4});
  EXPECT_EQ(hidden->scalar.minimum_payload_size, std::size_t{5});
  auto plugin = fo4::read_plugin(make_plugin(perk_data()), "Patch.esp");
  const auto key = fo4::FormKey::parse(k_key);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *trait, "0"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *level, "7"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *ranks, "3"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *playable, "0"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *hidden, "1"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  std::vector<const fo4::Subrecord*> data;
  for (const auto& sub : record->subrecords) { if (sub.signature == fo4::Signature::from_string("DATA")) data.push_back(&sub); }
  ASSERT_EQ(data.size(), std::size_t{2});
  EXPECT_EQ(data[0]->data, (Bytes{std::byte{0x00}, std::byte{0x07}, std::byte{0x03}, std::byte{0x00}, std::byte{0x01}}));
  EXPECT_EQ(data[1]->data, effect_data());
}
TEST(PerkRows, HeaderStringsAndLinksRoundTrip) {
  auto plugin = fo4::read_plugin(make_plugin(perk_data()), "Patch.esp");
  const auto key = fo4::FormKey::parse(k_key);
  const auto image = scalar_field("PERK\\Image");
  const auto swf = scalar_field("PERK\\SWF");
  const auto sound = formlink_field("PERK\\Sound");
  const auto next = formlink_field("PERK\\NextPerk");
  ASSERT_TRUE(image.has_value());
  ASSERT_TRUE(swf.has_value());
  ASSERT_TRUE(sound.has_value());
  ASSERT_TRUE(next.has_value());
  EXPECT_EQ(image->scalar.subrecord, fo4::Signature::from_string("ICON"));
  EXPECT_EQ(swf->scalar.subrecord, fo4::Signature::from_string("FNAM"));
  EXPECT_EQ(image->scalar.storage, fo4::schema::ScalarStorage::zstring);
  EXPECT_EQ(sound->subrecord, fo4::Signature::from_string("SNAM"));
  EXPECT_EQ(next->subrecord, fo4::Signature::from_string("NNAM"));
  EXPECT_FALSE(sound->nullable);
  EXPECT_TRUE(next->nullable);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed( *next, fo4::Signature::from_string("PERK")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed( *sound, fo4::Signature::from_string("PERK")));
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *sound, 0, fo4::FormKey::parse(k_sound_key)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, key, *sound, 0, fo4::FormKey::parse(k_next_key)), fo4::schema::FormLinkFieldError);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *next, 0, fo4::FormKey::parse(k_next_key)), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(raw_at(sub_bytes(reread, "SNAM"), 0), 0x01000D02u);
  EXPECT_EQ(raw_at(sub_bytes(reread, "NNAM"), 0), 0x01000D03u);
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(sub_bytes(reread, "ICON").data())), "Interface/perk.swf");
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(sub_bytes(reread, "FNAM").data())), "PerkMenu");
}
TEST(PerkRows, AuthoringListsTheHeaderRulesAndKeepsTheRequiredData) {
  const auto constraint = fo4::schema::record_authoring_constraint(fo4::Signature::from_string(k_perk));
  ASSERT_TRUE(constraint.has_value());
  EXPECT_EQ(constraint->placement, fo4::schema::RecordPlacement::top_level);
  constexpr std::string_view k_order[] = {"EDID", "VMAD", "FULL", "DESC", "ICON", "DATA"};
  const auto rules = fo4::schema::authoring_subrecords(*constraint);
  ASSERT_EQ(rules.size(), 6u);
  for (std::size_t index = 0; index < rules.size(); ++index) {
    SCOPED_TRACE(index);
    EXPECT_EQ(rules[index].signature, fo4::Signature::from_string(k_order[index]));
  }
  EXPECT_EQ(rules[5].minimum, 1);
  EXPECT_EQ(rules[5].maximum, 65535);
  EXPECT_TRUE(rules[5].uncounted);
  EXPECT_TRUE(rules[5].has_default());
  EXPECT_EQ(rules[5].default_size, 5);
  auto plugin = fo4::read_plugin(make_plugin(perk_data()), "Patch.esp");
  const auto created = fo4::create_record(plugin, fo4::Signature::from_string(k_perk), "RadicleNewPerk");
  EXPECT_EQ(created.status, fo4::RecordCreateStatus::created);
  const auto* record = fo4::find_record(plugin, created.key);
  ASSERT_NE(record, nullptr);
  ASSERT_EQ(record->subrecords.size(), 2u);
  EXPECT_EQ(record->subrecords[0].signature, fo4::Signature::from_string("EDID"));
  EXPECT_EQ(record->subrecords[1].signature, fo4::Signature::from_string("DATA"));
  EXPECT_EQ(record->subrecords[1].data, header_data());
}
TEST(PerkRows, PreflightAcceptsAnEffectDataSubrecordAfterSwf) {
  auto plugin = fo4::read_plugin(make_plugin(perk_data()), "Patch.esp");
  const auto issues = fo4::schema::preflight_authoring_record(plugin, fo4::FormKey::parse(k_key));
  for (const auto& issue : issues) { ADD_FAILURE() << issue.path << ' ' << issue.code; }
}
TEST(PerkRows, PreflightRefusesAPerkWithoutAnyDataSubrecord) {
  auto plugin = fo4::read_plugin(make_plugin(perk_data(), false), "Patch.esp");
  const auto issues = fo4::schema::preflight_authoring_record(plugin, fo4::FormKey::parse(k_key));
  ASSERT_EQ(issues.size(), 1u);
  EXPECT_EQ(issues[0].code, "required_subrecord_missing");
  EXPECT_EQ(issues[0].path, "PERK\\DATA");
}
namespace {
struct RawSubrecord {
  std::string_view signature;
  Bytes data;
};
Bytes plugin_with_perk(std::vector<RawSubrecord> body, std::uint16_t form_version = 131) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm"}, 4, 0x900, 1.0f, 0);
  append_record(out, "QUST", raw_id(0x0D10), "RadicleQuest");
  append_record(out, "AVIF", raw_id(0x0D11), "RadicleActorValue");
  append_record(out, "SPEL", raw_id(0x0D12), "RadicleAbility");
  const auto group = fo4::test::begin_group(out, "PERK", 0);
  const auto record = fo4::test::begin_record(out, "PERK", 0, raw_id(0x0D01), form_version);
  fo4::test::write_subrecord(out, "EDID", zstr("RadiclePerk"));
  for (const auto& sub : body) fo4::test::write_subrecord(out, sub.signature, sub.data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
Bytes prke(std::uint8_t type, std::uint8_t rank, std::uint8_t priority) {
  ByteWriter out;
  out.u8(type);
  out.u8(rank);
  out.u8(priority);
  return out.bytes;
}
Bytes prkc(std::int8_t run_on) {
  ByteWriter out;
  out.u8(static_cast<std::uint8_t>(run_on));
  return out.bytes;
}
Bytes ctda_run_bytes(std::uint16_t function) {
  ByteWriter out;
  out.u32(0);
  out.u32(0);
  out.u16(function);
  out.u16(0);
  out.i32(0);
  out.i32(0);
  out.u32(0);
  out.u32(0);
  out.i32(-1);
  return out.bytes;
}
Bytes quest_effect_data(std::uint32_t raw, std::uint16_t stage) {
  ByteWriter out;
  out.u32(raw);
  out.u16(stage);
  return out.bytes;
}
Bytes ability_effect_data(std::uint32_t raw) {
  ByteWriter out;
  out.u32(raw);
  return out.bytes;
}
Bytes entry_point_effect_data(std::uint8_t point, std::uint8_t function, std::uint8_t tab_count) {
  ByteWriter out;
  out.u8(point);
  out.u8(function);
  out.u8(tab_count);
  return out.bytes;
}
Bytes epfd_float(float value) {
  ByteWriter out;
  out.f32(value);
  return out.bytes;
}
Bytes epfd_float_pair(float first, float second) {
  ByteWriter out;
  out.f32(first);
  out.f32(second);
  return out.bytes;
}
Bytes epfd_actor_value(std::uint32_t raw, float multiplier) {
  ByteWriter out;
  out.u32(raw);
  out.f32(multiplier);
  return out.bytes;
}
Bytes u16_payload(std::uint16_t value) {
  ByteWriter out;
  out.u16(value);
  return out.bytes;
}
Bytes u8_payload(std::uint8_t value) {
  ByteWriter out;
  out.u8(value);
  return out.bytes;
}
std::vector<std::string> signatures_of(const fo4::Record& record, std::size_t from) {
  std::vector<std::string> out;
  for (std::size_t i = from; i < record.subrecords.size(); ++i) { out.push_back(record.subrecords[i].signature.to_string()); }
  return out;
}
const fo4::Record* perk_record(const fo4::Plugin& plugin) { return fo4::find_record(plugin, fo4::FormKey::parse(k_key)); }
}  // namespace
TEST(PerkEffects, DecodesEntryPointEffectSections) {
  auto plugin = fo4::read_plugin( plugin_with_perk({{"DATA", header_data()}, {"PRKE", prke(2, 1, 3)}, {"DATA", entry_point_effect_data(0x26, 1, 1)},
                        {"PRKC", prkc(0)}, {"CTDA", ctda_run_bytes(100)}, {"EPFT", u8_payload(1)}, {"EPFB", u16_payload(0x0102)}, {"EPFD", epfd_float(2.5f)},
                        {"PRKF", Bytes{}}}), "Patch.esp");
  const auto* record = perk_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto effects = fo4::forms::read_perk_effects(plugin, *record);
  ASSERT_EQ(effects.size(), 1u);
  const auto& effect = effects.front();
  EXPECT_EQ(effect.type, fo4::forms::PerkEffectType::entry_point);
  EXPECT_EQ(effect.rank, 1);
  EXPECT_EQ(effect.priority, 3);
  EXPECT_EQ(effect.entry_point, 0x26);
  EXPECT_EQ(effect.function, 1);
  EXPECT_EQ(effect.condition_tab_count, 1);
  ASSERT_EQ(effect.tabs.size(), 1u);
  EXPECT_EQ(effect.tabs[0].run_on, 0);
  ASSERT_EQ(effect.tabs[0].conditions.size(), 1u);
  EXPECT_EQ(effect.tabs[0].conditions[0].function, 100);
  ASSERT_TRUE(effect.parameters.type.has_value());
  EXPECT_EQ(*effect.parameters.type, static_cast<std::uint8_t>(fo4::forms::PerkFunctionType::single_float));
  ASSERT_TRUE(effect.parameters.entry_id.has_value());
  EXPECT_EQ(*effect.parameters.entry_id, 0x0102);
  EXPECT_FALSE(effect.parameters.script_flags.has_value());
  EXPECT_FALSE(effect.parameters.button_label.has_value());
  const auto value = fo4::forms::perk_epfd_float(effect);
  ASSERT_TRUE(value.has_value());
  EXPECT_FLOAT_EQ(*value, 2.5f);
  EXPECT_FALSE(fo4::forms::perk_epfd_float_pair(effect).has_value());
  EXPECT_FALSE(fo4::forms::perk_epfd_form(plugin, effect).has_value());
  EXPECT_FALSE(fo4::forms::perk_epfd_text(effect).has_value());
  EXPECT_FALSE(fo4::forms::perk_epfd_actor_value(plugin, effect).has_value());
}
TEST(PerkEffects, DecodesQuestAbilityAndActorValueData) {
  auto plugin = fo4::read_plugin( plugin_with_perk({{"DATA", header_data()}, {"PRKE", prke(0, 1, 0)}, {"DATA", quest_effect_data(0x01000D10u, 42)},
                        {"PRKF", Bytes{}}, {"PRKE", prke(1, 2, 1)}, {"DATA", ability_effect_data(0x01000D12u)}, {"PRKF", Bytes{}}, {"PRKE", prke(2, 0, 0)},
                        {"DATA", entry_point_effect_data(0x3B, 12, 0)}, {"EPFT", u8_payload(8)}, {"EPFD", epfd_actor_value(0x01000D11u, 1.5f)},
                        {"PRKF", Bytes{}}}), "Patch.esp");
  const auto* record = perk_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto effects = fo4::forms::read_perk_effects(plugin, *record);
  ASSERT_EQ(effects.size(), 3u);
  EXPECT_EQ(effects[0].type, fo4::forms::PerkEffectType::quest_stage);
  EXPECT_EQ(effects[0].quest.to_string(), "000D10:Patch.esp");
  EXPECT_EQ(effects[0].quest_stage, 42);
  EXPECT_TRUE(effects[0].tabs.empty());
  EXPECT_EQ(effects[1].type, fo4::forms::PerkEffectType::ability);
  EXPECT_EQ(effects[1].ability.to_string(), "000D12:Patch.esp");
  EXPECT_EQ(effects[1].rank, 2);
  const auto actor_value = fo4::forms::perk_epfd_actor_value(plugin, effects[2]);
  ASSERT_TRUE(actor_value.has_value());
  EXPECT_EQ(actor_value->first.to_string(), "000D11:Patch.esp");
  EXPECT_FLOAT_EQ(actor_value->second, 1.5f);
  EXPECT_FALSE(fo4::forms::perk_epfd_float(effects[2]).has_value());
}
TEST(PerkEffects, DecodesFloatPairAndTextParameterArms) {
  auto plugin = fo4::read_plugin( plugin_with_perk({{"DATA", header_data()}, {"PRKE", prke(2, 0, 0)}, {"DATA", entry_point_effect_data(0x01, 4, 0)},
                        {"EPFT", u8_payload(2)}, {"EPFD", epfd_float_pair(1.0f, 4.0f)}, {"PRKF", Bytes{}}, {"PRKE", prke(2, 0, 0)},
                        {"DATA", entry_point_effect_data(0x02, 11, 0)}, {"EPFT", u8_payload(6)}, {"EPFD", zstr("Push")}, {"PRKF", Bytes{}}}), "Patch.esp");
  const auto* record = perk_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto effects = fo4::forms::read_perk_effects(plugin, *record);
  ASSERT_EQ(effects.size(), 2u);
  const auto pair = fo4::forms::perk_epfd_float_pair(effects[0]);
  ASSERT_TRUE(pair.has_value());
  EXPECT_FLOAT_EQ(pair->first, 1.0f);
  EXPECT_FLOAT_EQ(pair->second, 4.0f);
  const auto text = fo4::forms::perk_epfd_text(effects[1]);
  ASSERT_TRUE(text.has_value());
  EXPECT_EQ(*text, "Push");
  EXPECT_FALSE(fo4::forms::perk_epfd_actor_value(plugin, effects[1]).has_value());
}
TEST(PerkEffects, RoundTripThroughTheWriterKeepsEveryEffectByte) {
  const auto original = plugin_with_perk({{"DATA", header_data()}, {"PRKE", prke(2, 1, 3)}, {"DATA", entry_point_effect_data(0x26, 1, 1)}, {"PRKC", prkc(0)},
                                          {"CTDA", ctda_run_bytes(100)}, {"EPFT", u8_payload(4)}, {"EPFB", u16_payload(0x0102)}, {"EPF2", zstr("Press")},
                                          {"EPF3", u16_payload(1)}, {"EPFD", ability_effect_data(0x01000D12u)}, {"PRKF", Bytes{}}});
  auto plugin = fo4::read_plugin(original, "Patch.esp");
  const auto* before = perk_record(plugin);
  ASSERT_NE(before, nullptr);
  const auto effects = fo4::forms::read_perk_effects(plugin, *before);
  ASSERT_EQ(effects.size(), 1u);
  ASSERT_TRUE(effects[0].parameters.button_label.has_value());
  EXPECT_EQ(effects[0].parameters.button_label->inline_text(), "Press");
  ASSERT_TRUE(effects[0].parameters.script_flags.has_value());
  EXPECT_EQ(*effects[0].parameters.script_flags, 1);
  const auto spell = fo4::forms::perk_epfd_form(plugin, effects[0]);
  ASSERT_TRUE(spell.has_value());
  EXPECT_EQ(spell->to_string(), "000D12:Patch.esp");
  EXPECT_EQ(fo4::forms::set_perk_effects(plugin, fo4::FormKey::parse(k_key), effects), fo4::forms::PerkEffectWrite::written);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* after = perk_record(reread);
  ASSERT_NE(after, nullptr);
  EXPECT_EQ(signatures_of(*after, 0), (std::vector<std::string>{"EDID", "DATA", "PRKE", "DATA", "PRKC", "CTDA", "EPFT",
                                      "EPFB", "EPF2", "EPF3", "EPFD", "PRKF"}));
  const auto round_tripped = fo4::forms::read_perk_effects(reread, *after);
  ASSERT_EQ(round_tripped.size(), 1u);
  ASSERT_EQ(round_tripped[0].tabs.size(), 1u);
  ASSERT_EQ(round_tripped[0].tabs[0].conditions.size(), 1u);
  EXPECT_EQ(round_tripped[0].tabs[0].conditions[0].function, 100);
  ASSERT_TRUE(round_tripped[0].parameters.button_label.has_value());
  EXPECT_EQ(round_tripped[0].parameters.button_label->inline_text(), "Press");
  EXPECT_EQ(raw_at(after->subrecords[10].data, 0), 0x01000D12u);
}
TEST(PerkEffects, SetReplacesAddsAndRemovesEffectSections) {
  auto plugin = fo4::read_plugin( plugin_with_perk({{"DATA", header_data()}, {"PRKE", prke(2, 1, 3)}, {"DATA", entry_point_effect_data(0x26, 1, 1)},
                        {"PRKC", prkc(0)}, {"CTDA", ctda_run_bytes(100)}, {"EPFT", u8_payload(1)}, {"EPFD", epfd_float(2.5f)}, {"PRKF", Bytes{}}}),
      "Patch.esp");
  const auto key = fo4::FormKey::parse(k_key);
  const auto* record = perk_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto existing = fo4::forms::read_perk_effects(plugin, *record);
  ASSERT_EQ(existing.size(), 1u);
  auto edited = existing;
  edited[0].entry_point = 0x3B;
  edited[0].parameters.data = epfd_float(9.0f);
  fo4::forms::PerkEffectEntry added;
  added.type = fo4::forms::PerkEffectType::ability;
  added.rank = 1;
  added.ability = fo4::FormKey::parse("000D12:Patch.esp");
  edited.push_back(added);
  EXPECT_EQ(fo4::forms::set_perk_effects(plugin, key, edited), fo4::forms::PerkEffectWrite::written);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* written = perk_record(reread);
  ASSERT_NE(written, nullptr);
  EXPECT_EQ(signatures_of(*written, 0), (std::vector<std::string>{"EDID", "DATA", "PRKE", "DATA", "PRKC", "CTDA", "EPFT",
                                      "EPFD", "PRKF", "PRKE", "DATA", "PRKF"}));
  const auto effects = fo4::forms::read_perk_effects(reread, *written);
  ASSERT_EQ(effects.size(), 2u);
  EXPECT_EQ(effects[0].entry_point, 0x3B);
  ASSERT_EQ(effects[0].tabs.size(), 1u);
  const auto value = fo4::forms::perk_epfd_float(effects[0]);
  ASSERT_TRUE(value.has_value());
  EXPECT_FLOAT_EQ(*value, 9.0f);
  EXPECT_EQ(effects[1].type, fo4::forms::PerkEffectType::ability);
  EXPECT_EQ(raw_at(written->subrecords[10].data, 0), 0x01000D12u);
  auto mutable_plugin = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(fo4::forms::set_perk_effects(mutable_plugin, key, {}), fo4::forms::PerkEffectWrite::written);
  const auto* emptied = perk_record(mutable_plugin);
  ASSERT_NE(emptied, nullptr);
  EXPECT_TRUE(fo4::forms::read_perk_effects(mutable_plugin, *emptied).empty());
  EXPECT_EQ(signatures_of(*emptied, 0), (std::vector<std::string>{"EDID", "DATA"}));
  EXPECT_EQ(emptied->subrecords[1].data, header_data());
}
TEST(PerkEffects, SetRefusesForeignRecordsAndMissingKeys) {
  auto plugin = fo4::read_plugin(plugin_with_perk({{"DATA", header_data()}}), "Patch.esp");
  EXPECT_EQ(fo4::forms::set_perk_effects(plugin, fo4::FormKey::parse("000D10:Patch.esp"), {}), fo4::forms::PerkEffectWrite::unsupported_record);
  EXPECT_EQ(fo4::forms::set_perk_effects(plugin, fo4::FormKey::parse("000E01:Patch.esp"), {}), fo4::forms::PerkEffectWrite::record_missing);
  const auto* record = perk_record(plugin);
  ASSERT_NE(record, nullptr);
  EXPECT_TRUE(fo4::forms::read_perk_effects(plugin, *record).empty());
}
TEST(PerkEffects, RefusesMalformedEffectSections) {
  const auto key = fo4::FormKey::parse(k_key);
  auto decode = [key](std::vector<RawSubrecord> body) {
    auto plugin = fo4::read_plugin(plugin_with_perk(std::move(body)), "Patch.esp");
    const auto* found = fo4::find_record(plugin, key);
    EXPECT_NE(found, nullptr);
    if (found == nullptr) return std::vector<fo4::forms::PerkEffectEntry>{};
    return fo4::forms::read_perk_effects(plugin, *found);
  };
  EXPECT_THROW(decode({{"DATA", header_data()}, {"PRKE", Bytes{std::byte{2}, std::byte{1}}}, {"DATA", entry_point_effect_data(0x26, 1, 0)}, {"PRKF", Bytes{}}}),
               fo4::forms::PerkError);
  EXPECT_THROW(decode({{"DATA", header_data()}, {"PRKE", prke(3, 1, 0)}, {"DATA", entry_point_effect_data(0x26, 1, 0)}, {"PRKF", Bytes{}}}),
               fo4::forms::PerkError);
  EXPECT_THROW(decode({{"DATA", header_data()}, {"PRKE", prke(0, 1, 0)}, {"DATA", quest_effect_data(0x01000D10u, 42)}}), fo4::forms::PerkError);
  EXPECT_THROW(decode({{"DATA", header_data()}, {"PRKE", prke(0, 1, 0)}, {"DATA", Bytes{std::byte{0}, std::byte{0}, std::byte{0}}}, {"PRKF", Bytes{}}}),
               fo4::forms::PerkError);
  EXPECT_THROW(decode({{"DATA", header_data()}, {"PRKE", prke(2, 1, 0)}, {"DATA", entry_point_effect_data(0x26, 1, 0)}, {"EPFT", u8_payload(1)},
                       {"EPFD", epfd_float(1.0f)}, {"PRKC", prkc(0)}, {"PRKF", Bytes{}}}), fo4::forms::PerkError);
  EXPECT_THROW(decode({{"DATA", header_data()}, {"PRKE", prke(2, 1, 0)}, {"DATA", entry_point_effect_data(0x26, 1, 0)}, {"FNAM", zstr("PerkMenu")},
                       {"PRKF", Bytes{}}}), fo4::forms::PerkError);
}
TEST(PerkEffects, RefusesRecordsThatDoNotCarryEffects) {
  auto plugin = fo4::read_plugin(make_plugin(perk_data()), "Patch.esp");
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000D02:Patch.esp"));
  ASSERT_NE(record, nullptr);
  EXPECT_THROW(fo4::forms::read_perk_effects(plugin, *record), fo4::forms::PerkError);
}
TEST(PerkRows, HeaderDataScalarsAreMissingWithoutAHeaderData) {
  const auto key = fo4::FormKey::parse(k_key);
  const auto level = scalar_field("PERK\\Level");
  ASSERT_TRUE(level.has_value());
  auto effect_only = fo4::read_plugin( plugin_with_perk({{"PRKE", prke(2, 1, 0)}, {"DATA", entry_point_effect_data(0x26, 1, 0)}, {"PRKF", Bytes{}}}),
      "Patch.esp");
  EXPECT_EQ(fo4::set_record_scalar(effect_only, key, *level, "7"), fo4::ScalarMutationStatus::subrecord_missing);
  auto headerless = fo4::read_plugin(plugin_with_perk({{"SNAM", u32_bytes(0x00000A20)}}), "Patch.esp");
  EXPECT_EQ(fo4::set_record_scalar(headerless, key, *level, "7"), fo4::ScalarMutationStatus::subrecord_missing);
  auto with_header = fo4::read_plugin(make_plugin(perk_data()), "Patch.esp");
  EXPECT_THROW(fo4::set_record_scalar(with_header, key, *level, "300"), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::set_record_scalar(with_header, key, *level, "255"), fo4::ScalarMutationStatus::updated);
}
namespace {
struct PerkTextFixture {
  radicle_plugin* handle{nullptr};
  PerkTextFixture() { EXPECT_EQ(radicle_plugin_create("PerkText.esp", &handle), RADICLE_STATUS_OK); }
  ~PerkTextFixture() { radicle_plugin_destroy(handle); }
  PerkTextFixture(const PerkTextFixture&) = delete;
  PerkTextFixture& operator=(const PerkTextFixture&) = delete;
  fo4::Plugin snapshot() const {
    std::uint8_t* raw = nullptr;
    std::size_t size = 0;
    EXPECT_EQ(radicle_plugin_write_bytes(handle, &raw, &size), RADICLE_STATUS_OK);
    const Bytes copy(reinterpret_cast<const std::byte*>(raw), reinterpret_cast<const std::byte*>(raw) + size);
    radicle_free_bytes(raw);
    return fo4::read_plugin(copy, "PerkText.esp");
  }
};
radicle_perk_effect text_effect(const radicle_perk_condition_tab* tab, const char* label) {
  radicle_perk_effect effect{};
  effect.type = 2;
  effect.entry_point = 1;
  effect.function = 4;
  effect.tab_count = 1;
  effect.condition_tab_count = 1;
  effect.tabs = tab;
  effect.has_button_label = 1;
  effect.button_label = label;
  return effect;
}
Bytes bytes_of_subrecord(const fo4::Plugin& plugin, std::string_view signature) {
  for (const auto* record : fo4::collect_records(plugin)) {
    if (record->header.signature.to_string() != "PERK") continue;
    for (const auto& sub : record->subrecords) { if (sub.signature.to_string() == signature) return sub.data; }
  }
  ADD_FAILURE() << signature;
  return {};
}
Bytes text_bytes(std::string_view text) {
  Bytes out;
  for (const char ch : text) out.push_back(static_cast<std::byte>(static_cast<std::uint8_t>(ch)));
  out.push_back(std::byte{0});
  return out;
}
}  // namespace
// Constraint: detects PERK text that crosses the C surface unconverted, so UTF-8 in must land as Windows-1252 bytes and come back as the same UTF-8.
TEST(PerkCApiText, Utf8ConvertsToWindows1252OnWriteAndBackOnRead) {
  PerkTextFixture fixture;
  radicle_perk_condition condition{};
  condition.parameter1 = "Caf\xC3\xA9";
  radicle_perk_condition_tab tab{};
  tab.conditions = &condition;
  tab.condition_count = 1;
  const auto effect = text_effect(&tab, "\xC3\xB1" "and\xC3\xBA");
  radicle_form_key key{};
  ASSERT_EQ(radicle_plugin_create_perk(fixture.handle, "TextPerk", &effect, 1, &key), RADICLE_STATUS_OK)
      << (radicle_last_error() == nullptr ? "" : radicle_last_error());
  const auto stored = fixture.snapshot();
  EXPECT_EQ(bytes_of_subrecord(stored, "CIS1"), text_bytes("Caf\xE9"));
  EXPECT_EQ(bytes_of_subrecord(stored, "EPF2"), text_bytes("\xF1" "and\xFA"));
  radicle_perk_effect* read = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_plugin_perk_effects(fixture.handle, key, &read, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 1u);
  EXPECT_STREQ(read[0].button_label, "\xC3\xB1" "and\xC3\xBA");
  ASSERT_EQ(read[0].tab_count, 1u);
  ASSERT_EQ(read[0].tabs[0].condition_count, 1u);
  EXPECT_STREQ(read[0].tabs[0].conditions[0].parameter1, "Caf\xC3\xA9");
  radicle_perk_effects_free(read);
}
// Constraint: detects PERK text that is stored without validation, so invalid UTF-8 and text with no Windows-1252 form must be refused and leave the plugin unchanged.
TEST(PerkCApiText, InvalidOrUnrepresentableTextIsRefusedWithoutChangingThePlugin) {
  PerkTextFixture fixture;
  const auto before = fo4::write_plugin(fixture.snapshot());
  radicle_perk_condition_tab empty_tab{};
  const char* bad_texts[] = {"bad\xC3", "bad\xFF", "\xE6\xBC\xA2"};
  for (const char* bad : bad_texts) {
    radicle_form_key key{};
    const auto label_effect = text_effect(&empty_tab, bad);
    EXPECT_EQ(radicle_plugin_create_perk(fixture.handle, "BadLabel", &label_effect, 1, &key), RADICLE_STATUS_INVALID_ARGUMENT) << bad;
    radicle_perk_condition condition{};
    condition.parameter2 = bad;
    radicle_perk_condition_tab tab{};
    tab.conditions = &condition;
    tab.condition_count = 1;
    const auto condition_effect = text_effect(&tab, nullptr);
    EXPECT_EQ(radicle_plugin_create_perk(fixture.handle, "BadCondition", &condition_effect, 1, &key), RADICLE_STATUS_INVALID_ARGUMENT) << bad;
  }
  EXPECT_EQ(fo4::write_plugin(fixture.snapshot()), before);
}
TEST(PerkCApiTabs, KeepsTheDeclaredSlotCountAndRefusesAnIndexOutsideIt) {
  PerkTextFixture fixture;
  radicle_perk_condition_tab tab{};
  tab.run_on = 2;
  auto effect = text_effect(&tab, "Go");
  effect.condition_tab_count = 3;
  radicle_form_key key{};
  ASSERT_EQ(radicle_plugin_create_perk(fixture.handle, "SlotPerk", &effect, 1, &key), RADICLE_STATUS_OK)
      << (radicle_last_error() == nullptr ? "" : radicle_last_error());
  radicle_perk_effect* read = nullptr;
  std::size_t count = 0;
  ASSERT_EQ(radicle_plugin_perk_effects(fixture.handle, key, &read, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 1u);
  EXPECT_EQ(read[0].condition_tab_count, 3);
  EXPECT_EQ(read[0].tab_count, 1u);
  radicle_perk_effects_free(read);
  effect.condition_tab_count = 2;
  EXPECT_EQ(radicle_plugin_set_perk_effects(fixture.handle, key, &effect, 1), RADICLE_STATUS_INVALID_ARGUMENT);
}
TEST(PerkCApiScriptFlags, FragmentIndexIsReadOnlyWhenTheCallerOptsIn) {
  const auto root = std::filesystem::temp_directory_path() / "radicle_perk_script_flags";
  std::filesystem::create_directories(root);
  const auto path = root / "Patch.esp";
  {
    const auto bytes = plugin_with_perk({{"DATA", header_data()}}, 100);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  }
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK);
  std::filesystem::remove_all(root);
  radicle_perk_condition_tab tab{};
  auto effect = text_effect(&tab, nullptr);
  effect.has_button_label = 0;
  effect.has_parameter_type = 1;
  effect.parameter_type = 1;
  effect.has_script_flags = 1;
  effect.script_flags = 1;
  effect.script_fragment_id = 0xBEEF;
  const radicle_form_key key{"Patch.esp", 0x0D01};
  for (const auto& [flag, fragment] : {std::pair{1, 0}, std::pair{3, 0xBEEF}}) {
    effect.has_script_flags = flag;
    ASSERT_EQ(radicle_plugin_set_perk_effects(plugin, key, &effect, 1), RADICLE_STATUS_OK)
        << (radicle_last_error() == nullptr ? "" : radicle_last_error());
    radicle_perk_effect* read = nullptr;
    std::size_t count = 0;
    ASSERT_EQ(radicle_plugin_perk_effects(plugin, key, &read, &count), RADICLE_STATUS_OK);
    ASSERT_EQ(count, 1u);
    EXPECT_EQ(read[0].has_script_flags, flag);
    EXPECT_EQ(read[0].script_fragment_id, fragment);
    radicle_perk_effects_free(read);
  }
  radicle_plugin_destroy(plugin);
}
TEST(PerkEffects, ScriptFlagsCarryAFragmentIndexOnOlderFormVersions) {
  const auto epf3 = u32_bytes(0x00070001u);
  const std::vector<RawSubrecord> body{{"DATA", header_data()}, {"PRKE", prke(2, 1, 0)}, {"DATA", entry_point_effect_data(0x26, 1, 0)},
                                       {"EPFT", u8_payload(1)}, {"EPF3", epf3}, {"PRKF", Bytes{}}};
  auto plugin = fo4::read_plugin(plugin_with_perk(body, 100), "Patch.esp");
  const auto* record = perk_record(plugin);
  ASSERT_NE(record, nullptr);
  const auto effects = fo4::forms::read_perk_effects(plugin, *record);
  ASSERT_EQ(effects.size(), 1u);
  EXPECT_EQ(effects[0].parameters.script_flags, 1);
  EXPECT_EQ(effects[0].parameters.script_fragment_id, 7);
  ASSERT_EQ(fo4::forms::set_perk_effects(plugin, fo4::FormKey::parse(k_key), effects), fo4::forms::PerkEffectWrite::written);
  EXPECT_EQ(sub_bytes(plugin, "EPF3"), epf3);
  const auto current = fo4::read_plugin(plugin_with_perk(body), "Patch.esp");
  EXPECT_THROW(fo4::forms::read_perk_effects(current, *perk_record(current)), fo4::forms::PerkError);

  const auto narrow = u16_payload(0x0001);
  const std::vector<RawSubrecord> short_body{{"DATA", header_data()}, {"PRKE", prke(2, 1, 0)}, {"DATA", entry_point_effect_data(0x26, 1, 0)},
                                             {"EPFT", u8_payload(1)}, {"EPF3", narrow}, {"PRKF", Bytes{}}};
  auto older = fo4::read_plugin(plugin_with_perk(short_body, 100), "Patch.esp");
  const auto kept = fo4::forms::read_perk_effects(older, *perk_record(older));
  ASSERT_EQ(fo4::forms::set_perk_effects(older, fo4::FormKey::parse(k_key), kept), fo4::forms::PerkEffectWrite::written);
  EXPECT_EQ(sub_bytes(older, "EPF3"), narrow);
}
}  // namespace sec_test_perk_rows

namespace sec_test_destructible_stage_members {
using fo4::test::esm::sig; using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter;
namespace {
const std::string k_staged_order = "EDID OBND MODL MODT DEST DSTD DMDL DSTF DSTD DSTF DATA DNAM NAM1 VNAM";
fo4::FormKey staged_key() { return fo4::FormKey::parse("000D01:Patch.esp"); }
Bytes dest_payload(std::int32_t health, std::uint8_t stages) {
  ByteWriter out;
  out.i32(health);
  out.u8(stages);
  out.u8(0);
  out.u16(0);
  return out.bytes;
}
Bytes dstd_payload(std::uint8_t health_percent, std::uint8_t index) {
  ByteWriter out;
  out.u8(health_percent);
  out.u8(index);
  out.u8(0);
  out.u8(0);
  out.i32(0);
  out.u32(0);
  out.u32(0);
  out.i32(0);
  return out.bytes;
}
void write_tes4(ByteWriter& out) {
  fo4::test::esm::write_tes4(out, {"Fallout4.esm"}, 4, 0x900, 1.0f, 0);
}
Bytes make_plugin() {
  ByteWriter out;
  write_tes4(out);
  const auto group = fo4::test::begin_group(out, "PROJ", 0);
  const auto staged = fo4::test::begin_record(out, "PROJ", 0, 0x01000D01);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Staged\0", 7});
  fo4::test::write_subrecord(out, "OBND", Bytes(12));
  fo4::test::write_subrecord(out, "MODL", std::string_view{"p.nif\0", 6});
  fo4::test::write_subrecord(out, "MODT", Bytes(12));
  fo4::test::write_subrecord(out, "DEST", dest_payload(300, 2));
  fo4::test::write_subrecord(out, "DSTD", dstd_payload(20, 0));
  fo4::test::write_subrecord(out, "DMDL", std::string_view{"a.nif\0", 6});
  fo4::test::write_subrecord(out, "DSTF", Bytes{});
  fo4::test::write_subrecord(out, "DSTD", dstd_payload(60, 1));
  fo4::test::write_subrecord(out, "DSTF", Bytes{});
  fo4::test::write_subrecord(out, "DATA", Bytes(92));
  fo4::test::write_subrecord(out, "DNAM", Bytes(4));
  fo4::test::write_subrecord(out, "NAM1", std::string_view{"m.nif\0", 6});
  fo4::test::write_subrecord(out, "VNAM", Bytes(4));
  fo4::test::end_record(out, staged);
  const auto headerless = fo4::test::begin_record(out, "PROJ", 0, 0x01000D02);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"NoHeader\0", 9});
  fo4::test::write_subrecord(out, "OBND", Bytes(12));
  fo4::test::write_subrecord(out, "MODL", std::string_view{"p.nif\0", 6});
  fo4::test::write_subrecord(out, "MODT", Bytes(12));
  fo4::test::write_subrecord(out, "DSTD", dstd_payload(20, 0));
  fo4::test::write_subrecord(out, "DSTF", Bytes{});
  fo4::test::write_subrecord(out, "DATA", Bytes(92));
  fo4::test::write_subrecord(out, "DNAM", Bytes(4));
  fo4::test::write_subrecord(out, "NAM1", std::string_view{"m.nif\0", 6});
  fo4::test::write_subrecord(out, "VNAM", Bytes(4));
  fo4::test::end_record(out, headerless);
  fo4::test::end_group(out, group);
  const auto stat_group = fo4::test::begin_group(out, "STAT", 0);
  const auto stat = fo4::test::begin_record(out, "STAT", 0, 0x01000D03);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Prop\0", 5});
  fo4::test::write_subrecord(out, "DSTD", dstd_payload(20, 0));
  fo4::test::write_subrecord(out, "DSTF", Bytes{});
  fo4::test::end_record(out, stat);
  fo4::test::end_group(out, stat_group);
  return out.bytes;
}
std::string signature_order(const fo4::Plugin& plugin, const fo4::FormKey& key) {
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) return {};
  std::string order;
  for (const auto& subrecord : record->subrecords) {
    if (!order.empty()) order.push_back(' ');
    order += subrecord.signature.to_string();
  }
  return order;
}
const fo4::Subrecord* subrecord_at(const fo4::Plugin& plugin, const fo4::FormKey& key, std::string_view signature, std::size_t ordinal) {
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) return nullptr;
  std::size_t seen = 0;
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature.to_string() != signature) continue;
    if (seen == ordinal) return &subrecord;
    ++seen;
  }
  return nullptr;
}
Bytes payload_at(const fo4::Plugin& plugin, const fo4::FormKey& key, std::string_view signature, std::size_t ordinal) {
  const auto* subrecord = subrecord_at(plugin, key, signature, ordinal);
  if (subrecord == nullptr) {
    ADD_FAILURE() << signature;
    return {};
  }
  return subrecord->data;
}
std::uint8_t byte_at(const Bytes& data, std::size_t offset) { return std::to_integer<std::uint8_t>(data[offset]); }
}  // namespace
TEST(DestructibleStageMembers, InsertPlacesTheMemberInsideTheAddressedStage) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  ASSERT_EQ(signature_order(plugin, staged_key()), k_staged_order);
  EXPECT_EQ(fo4::insert_destructible_stage_member(plugin, staged_key(), 0, sig("DSTA")), fo4::DestructibleStageMemberStatus::updated);
  EXPECT_EQ(signature_order(plugin, staged_key()), "EDID OBND MODL MODT DEST DSTD DSTA DMDL DSTF DSTD DSTF DATA DNAM NAM1 VNAM");
  EXPECT_EQ(fo4::insert_destructible_stage_member(plugin, staged_key(), 0, sig("DMDC")), fo4::DestructibleStageMemberStatus::updated);
  EXPECT_EQ(signature_order(plugin, staged_key()), "EDID OBND MODL MODT DEST DSTD DSTA DMDL DMDC DSTF DSTD DSTF DATA DNAM NAM1 VNAM");
  EXPECT_EQ(fo4::insert_destructible_stage_member(plugin, staged_key(), 0, sig("DMDS")), fo4::DestructibleStageMemberStatus::updated);
  EXPECT_EQ(signature_order(plugin, staged_key()), "EDID OBND MODL MODT DEST DSTD DSTA DMDL DMDC DMDS DSTF DSTD DSTF DATA DNAM NAM1 VNAM");
  const auto swap_row = fo4::schema::formlink_field_descriptor( fo4::Signature::from_string("PROJ"), "PROJ\\DestructionStageMaterialSwap") .value();
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, staged_key(), swap_row, 0, fo4::FormKey::parse("000A30:Fallout4.esm")),
            fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::insert_destructible_stage_member(plugin, staged_key(), 1, sig("DSTA")), fo4::DestructibleStageMemberStatus::updated);
  EXPECT_EQ(signature_order(plugin, staged_key()), "EDID OBND MODL MODT DEST DSTD DSTA DMDL DMDC DMDS DSTF DSTD DSTA DSTF DATA DNAM NAM1 VNAM");
  EXPECT_TRUE(fo4::test::original_bytes(plugin).empty());
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signature_order(reread, staged_key()), "EDID OBND MODL MODT DEST DSTD DSTA DMDL DMDC DMDS DSTF DSTD DSTA DSTF DATA DNAM NAM1 VNAM");
  const auto dest = payload_at(reread, staged_key(), "DEST", 0);
  ASSERT_EQ(dest.size(), 8u);
  EXPECT_EQ(byte_at(dest, 4), 2u);
  const auto first_sequence = payload_at(reread, staged_key(), "DSTA", 0);
  ASSERT_EQ(first_sequence.size(), 1u);
  EXPECT_EQ(byte_at(first_sequence, 0), 0u);
  const auto second_sequence = payload_at(reread, staged_key(), "DSTA", 1);
  ASSERT_EQ(second_sequence.size(), 1u);
  EXPECT_EQ(byte_at(second_sequence, 0), 0u);
  const auto color = payload_at(reread, staged_key(), "DMDC", 0);
  ASSERT_EQ(color.size(), 4u);
  EXPECT_EQ(byte_at(color, 0), 0u);
  EXPECT_EQ(byte_at(color, 3), 0u);
  const auto swap_bytes = payload_at(reread, staged_key(), "DMDS", 0);
  ASSERT_EQ(swap_bytes.size(), 4u);
  EXPECT_EQ(byte_at(swap_bytes, 0), 0x30u);
  EXPECT_EQ(byte_at(swap_bytes, 1), 0x0Au);
  EXPECT_EQ(byte_at(swap_bytes, 2), 0u);
  EXPECT_EQ(byte_at(swap_bytes, 3), 0u);
  const auto model = payload_at(reread, staged_key(), "DMDL", 0);
  ASSERT_EQ(model.size(), 6u);
  EXPECT_EQ(byte_at(model, 0), static_cast<std::uint8_t>('a'));
}
TEST(DestructibleStageMembers, InsertRefusesMembersWithoutADefaultOrASlot) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  EXPECT_EQ(fo4::insert_destructible_stage_member(plugin, staged_key(), 0, sig("DMDT")), fo4::DestructibleStageMemberStatus::no_default);
  for (const char* name : {"DSTD", "DSTF", "DEST", "DAMC", "EDID", "DATA"}) {
    EXPECT_EQ(fo4::insert_destructible_stage_member(plugin, staged_key(), 0, sig(name)), fo4::DestructibleStageMemberStatus::not_optional_member) << name;
  }
  EXPECT_EQ(fo4::insert_destructible_stage_member(plugin, staged_key(), 0, sig("DMDL")), fo4::DestructibleStageMemberStatus::member_present);
  EXPECT_EQ(fo4::insert_destructible_stage_member(plugin, staged_key(), 2, sig("DSTA")), fo4::DestructibleStageMemberStatus::stage_index_out_of_range);
  EXPECT_EQ(fo4::insert_destructible_stage_member( plugin, fo4::FormKey::parse("000D02:Patch.esp"), 0, sig("DSTA")),
            fo4::DestructibleStageMemberStatus::header_missing);
  EXPECT_EQ(fo4::insert_destructible_stage_member( plugin, fo4::FormKey::parse("000D03:Patch.esp"), 0, sig("DSTA")),
            fo4::DestructibleStageMemberStatus::record_mismatch);
  EXPECT_EQ(fo4::insert_destructible_stage_member( plugin, fo4::FormKey::parse("000D09:Patch.esp"), 0, sig("DSTA")),
            fo4::DestructibleStageMemberStatus::record_missing);
  EXPECT_FALSE(fo4::test::original_bytes(plugin).empty());
  EXPECT_EQ(signature_order(plugin, staged_key()), k_staged_order);
}
TEST(DestructibleStageMembers, RemoveDropsOnlyTheAddressedStageMember) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  ASSERT_EQ(fo4::insert_destructible_stage_member(plugin, staged_key(), 1, sig("DSTA")), fo4::DestructibleStageMemberStatus::updated);
  EXPECT_TRUE(fo4::test::original_bytes(plugin).empty());
  ASSERT_EQ(signature_order(plugin, staged_key()), "EDID OBND MODL MODT DEST DSTD DMDL DSTF DSTD DSTA DSTF DATA DNAM NAM1 VNAM");
  EXPECT_EQ(fo4::remove_destructible_stage_member(plugin, staged_key(), 0, sig("DMDL")), fo4::DestructibleStageMemberStatus::updated);
  EXPECT_EQ(signature_order(plugin, staged_key()), "EDID OBND MODL MODT DEST DSTD DSTF DSTD DSTA DSTF DATA DNAM NAM1 VNAM");
  EXPECT_EQ(fo4::remove_destructible_stage_member(plugin, staged_key(), 0, sig("DMDL")), fo4::DestructibleStageMemberStatus::member_absent);
  EXPECT_EQ(fo4::remove_destructible_stage_member(plugin, staged_key(), 0, sig("DMDT")), fo4::DestructibleStageMemberStatus::member_absent);
  for (const char* name : {"DSTD", "DSTF", "DEST", "DAMC"}) {
    EXPECT_EQ(fo4::remove_destructible_stage_member(plugin, staged_key(), 0, sig(name)), fo4::DestructibleStageMemberStatus::not_optional_member) << name;
  }
  EXPECT_EQ(fo4::remove_destructible_stage_member(plugin, staged_key(), 4, sig("DSTA")), fo4::DestructibleStageMemberStatus::stage_index_out_of_range);
  EXPECT_EQ(fo4::remove_destructible_stage_member( plugin, fo4::FormKey::parse("000D02:Patch.esp"), 0, sig("DSTA")),
            fo4::DestructibleStageMemberStatus::header_missing);
  EXPECT_EQ(fo4::remove_destructible_stage_member( plugin, fo4::FormKey::parse("000D03:Patch.esp"), 0, sig("DSTA")),
            fo4::DestructibleStageMemberStatus::record_mismatch);
  EXPECT_EQ(fo4::remove_destructible_stage_member(plugin, staged_key(), 1, sig("DSTA")), fo4::DestructibleStageMemberStatus::updated);
  EXPECT_EQ(signature_order(plugin, staged_key()), "EDID OBND MODL MODT DEST DSTD DSTF DSTD DSTF DATA DNAM NAM1 VNAM");
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signature_order(reread, staged_key()), "EDID OBND MODL MODT DEST DSTD DSTF DSTD DSTF DATA DNAM NAM1 VNAM");
  const auto dest = payload_at(reread, staged_key(), "DEST", 0);
  ASSERT_EQ(dest.size(), 8u);
  EXPECT_EQ(byte_at(dest, 4), 2u);
}
TEST(DestructibleStageMembers, InsertRefusesModelFollowersWithoutDMDL) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::insert_destructible_stage_member(plugin, staged_key(), 1, sig("DMDC")), fo4::DestructibleStageMemberStatus::model_required);
  EXPECT_EQ(fo4::insert_destructible_stage_member(plugin, staged_key(), 1, sig("DMDS")), fo4::DestructibleStageMemberStatus::model_required);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
  EXPECT_EQ(signature_order(plugin, staged_key()), k_staged_order);
  EXPECT_EQ(fo4::insert_destructible_stage_member(plugin, staged_key(), 1, sig("DMDL")), fo4::DestructibleStageMemberStatus::updated);
  EXPECT_EQ(fo4::insert_destructible_stage_member(plugin, staged_key(), 1, sig("DMDC")), fo4::DestructibleStageMemberStatus::updated);
  EXPECT_EQ(signature_order(plugin, staged_key()), "EDID OBND MODL MODT DEST DSTD DMDL DSTF DSTD DMDL DMDC DSTF DATA DNAM NAM1 VNAM");
}
TEST(DestructibleStageMembers, RemoveRefusesDMDLWhileAModelFollowerRemains) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  ASSERT_EQ(fo4::insert_destructible_stage_member(plugin, staged_key(), 0, sig("DMDC")), fo4::DestructibleStageMemberStatus::updated);
  ASSERT_EQ(fo4::insert_destructible_stage_member(plugin, staged_key(), 0, sig("DMDS")), fo4::DestructibleStageMemberStatus::updated);
  ASSERT_EQ(signature_order(plugin, staged_key()), "EDID OBND MODL MODT DEST DSTD DMDL DMDC DMDS DSTF DSTD DSTF DATA DNAM NAM1 VNAM");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::remove_destructible_stage_member(plugin, staged_key(), 0, sig("DMDL")), fo4::DestructibleStageMemberStatus::model_required);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
  EXPECT_EQ(fo4::remove_destructible_stage_member(plugin, staged_key(), 0, sig("DMDC")), fo4::DestructibleStageMemberStatus::updated);
  EXPECT_EQ(fo4::remove_destructible_stage_member(plugin, staged_key(), 0, sig("DMDL")), fo4::DestructibleStageMemberStatus::model_required);
  EXPECT_EQ(fo4::remove_destructible_stage_member(plugin, staged_key(), 0, sig("DMDS")), fo4::DestructibleStageMemberStatus::updated);
  EXPECT_EQ(fo4::remove_destructible_stage_member(plugin, staged_key(), 0, sig("DMDL")), fo4::DestructibleStageMemberStatus::updated);
  EXPECT_EQ(signature_order(plugin, staged_key()), "EDID OBND MODL MODT DEST DSTD DSTF DSTD DSTF DATA DNAM NAM1 VNAM");
}
}  // namespace sec_test_destructible_stage_members
