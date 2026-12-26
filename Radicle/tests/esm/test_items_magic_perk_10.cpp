#include "esm_test_helpers.hpp"
#include "fo4/forms/magic_effects.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/preflight.hpp"
#include "fo4/schema/record_constraints.hpp"

namespace sec_test_item_extra_rows {
using fo4::test::esm::u32_bytes; using fo4::test::esm::ByteWriter;
namespace {
using Bytes = std::vector<std::byte>;
constexpr auto i32 = fo4::schema::ScalarStorage::i32;
constexpr auto f32 = fo4::schema::ScalarStorage::f32;
const fo4::Signature k_misc = fo4::Signature::from_string("MISC");
bool target_allowed(const fo4::schema::FormLinkFieldDescriptor& field, std::string_view signature) {
  return fo4::schema::formlink_field_target_allowed(field, fo4::Signature::from_string(signature));
}
Bytes text_bytes(std::string_view text) {
  Bytes bytes;
  for (const char ch : text) bytes.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  bytes.push_back(std::byte{0});
  return bytes;
}
Bytes f32_bytes(float value) {
  ByteWriter out;
  out.f32(value);
  return out.bytes;
}
void write_header(ByteWriter& out) {
  fo4::test::esm::write_tes4(out, {"Fallout4.esm"}, 2, 0x900, 1.0f, 0);
}
void write_grouped_record(ByteWriter& out, std::string_view signature, std::uint32_t local_id, std::initializer_list<std::pair<std::string_view, Bytes>> subs) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, 0x01000000u | local_id);
  for (const auto& sub : subs) fo4::test::write_subrecord(out, sub.first, sub.second);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
std::vector<std::byte> make_plugin() {
  ByteWriter out;
  write_header(out);
  ByteWriter data;
  data.i32(25);
  data.f32(0.5f);
  write_grouped_record(out, "MISC", 0x0F10, {{"EDID", text_bytes("TestMisc")}, {"DATA", data.bytes}, {"ICON", text_bytes("Textures\\Misc\\Test.dds")},
                        {"MICO", text_bytes("Textures\\Misc\\TestMessage.dds")}, {"YNAM", u32_bytes(0x01000ABCu)}, {"ZNAM", u32_bytes(0x01000ABDu)},
                        {"FIMD", u32_bytes(0x01000ABEu)}, {"PTRN", u32_bytes(0x01000ABFu)}});
  return out.bytes;
}
Bytes sub_bytes(const fo4::Plugin& plugin, std::string_view key, std::string_view subrecord) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return {};
  }
  for (const auto& sub : record->subrecords) { if (sub.signature.to_string() == subrecord) return sub.data; }
  return {};
}
std::optional<fo4::schema::ScalarFieldDescriptor> scalar_row(std::string_view record, std::string_view path) {
  const auto found = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string(record), path);
  if (!found.has_value()) ADD_FAILURE() << path;
  return found;
}
Bytes field_bytes(const fo4::Plugin& plugin, std::string_view key, std::string_view record, std::string_view path) {
  const auto field = scalar_row(record, path);
  if (!field.has_value()) return {};
  const auto data = sub_bytes(plugin, key, field->scalar.subrecord.to_string());
  if (data.empty()) return {};
  const auto bytes = fo4::schema::scalar_field_bytes(data, field->scalar);
  return Bytes(bytes.begin(), bytes.end());
}
std::vector<std::string> duplicate_scalar_paths(const fo4::Plugin& plugin) {
  std::vector<std::string> duplicates;
  for (const auto& issue : fo4::schema::preflight_plugin(plugin)) { if (issue.code == "duplicate_scalar_subrecord") duplicates.push_back(issue.path); }
  return duplicates;
}
TEST(ItemExtraRows, DeclaresMiscDataRows) {
  const auto value = scalar_row("MISC", "MISC\\Value");
  ASSERT_TRUE(value.has_value());
  EXPECT_EQ(value->scalar.subrecord, fo4::Signature::from_string("DATA"));
  EXPECT_EQ(value->scalar.storage, i32);
  EXPECT_EQ(value->scalar.offset, 0u);
  const auto weight = scalar_row("MISC", "MISC\\Weight");
  ASSERT_TRUE(weight.has_value());
  EXPECT_EQ(weight->scalar.subrecord, fo4::Signature::from_string("DATA"));
  EXPECT_EQ(weight->scalar.storage, f32);
  EXPECT_EQ(weight->scalar.offset, 4u);
}
TEST(ItemExtraRows, DeclaresMiscSoundAndMessageFormLinks) {
  const auto pick_up = fo4::schema::formlink_field_descriptor(k_misc, "MISC\\PickUpSound");
  ASSERT_TRUE(pick_up.has_value());
  EXPECT_EQ(pick_up->subrecord, fo4::Signature::from_string("YNAM"));
  EXPECT_TRUE(target_allowed(*pick_up, "SNDR"));
  EXPECT_FALSE(target_allowed(*pick_up, "TXST"));
  const auto put_down = fo4::schema::formlink_field_descriptor(k_misc, "MISC\\PutDownSound");
  ASSERT_TRUE(put_down.has_value());
  EXPECT_EQ(put_down->subrecord, fo4::Signature::from_string("ZNAM"));
  const auto featured = fo4::schema::formlink_field_descriptor(k_misc, "MISC\\FeaturedItemMessage");
  ASSERT_TRUE(featured.has_value());
  EXPECT_EQ(featured->subrecord, fo4::Signature::from_string("FIMD"));
  EXPECT_TRUE(target_allowed(*featured, "MESG"));
  const auto preview = fo4::schema::formlink_field_descriptor(k_misc, "MISC\\PreviewTransform");
  ASSERT_TRUE(preview.has_value());
  EXPECT_EQ(preview->subrecord, fo4::Signature::from_string("PTRN"));
  EXPECT_TRUE(target_allowed(*preview, "TRNS"));
}
TEST(ItemExtraRows, ReadsMiscDataScalars) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  EXPECT_EQ(field_bytes(plugin, "000F10:Patch.esp", "MISC", "MISC\\Value"), u32_bytes(25));
  EXPECT_EQ(field_bytes(plugin, "000F10:Patch.esp", "MISC", "MISC\\Weight"), f32_bytes(0.5f));
}
TEST(ItemExtraRows, WritesMiscDataScalarsThenRereads) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = fo4::FormKey::parse("000F10:Patch.esp");
  const auto value = scalar_row("MISC", "MISC\\Value");
  const auto weight = scalar_row("MISC", "MISC\\Weight");
  ASSERT_TRUE(value.has_value());
  ASSERT_TRUE(weight.has_value());
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *value, "40"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *weight, "1.25"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(field_bytes(reread, "000F10:Patch.esp", "MISC", "MISC\\Value"), u32_bytes(40));
  EXPECT_EQ(field_bytes(reread, "000F10:Patch.esp", "MISC", "MISC\\Weight"), f32_bytes(1.25f));
  EXPECT_EQ(sub_bytes(reread, "000F10:Patch.esp", "ICON"), text_bytes("Textures\\Misc\\Test.dds"));
  EXPECT_TRUE(duplicate_scalar_paths(reread).empty());
}
}
}  // namespace sec_test_item_extra_rows

namespace sec_test_keyword_alchemy_formlist_creation {
using fo4::test::esm::sig;
namespace {
std::vector<std::byte> empty_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x800, 1.0f, 0);
  return out.bytes;
}
const fo4::Subrecord* subrecord(const fo4::Record& record, std::string_view signature) {
  for (const auto& item : record.subrecords) { if (item.signature == sig(signature)) return &item; }
  return nullptr;
}
std::optional<fo4::schema::FormLinkListDescriptor> items_descriptor() { return fo4::schema::formlink_list_descriptor(sig("FLST"), "FLST\\Items"); }
std::vector<fo4::FormKey> list_values(const fo4::Plugin& plugin, const fo4::FormKey& key) {
  const auto descriptor = items_descriptor();
  EXPECT_TRUE(descriptor.has_value());
  if (!descriptor.has_value()) return {};
  const auto values = fo4::schema::record_formlink_list_values(plugin, key, *descriptor);
  EXPECT_TRUE(values.has_value());
  return values.value_or(std::vector<fo4::FormKey>{});
}
}
// Detects: keyword color and type must survive record creation and serialization.
TEST(KeywordCreation, ExplicitRulesWriteColorAndType) {
  auto plugin = fo4::read_plugin(empty_plugin(), "Patch.esp");
  const auto constraint = fo4::schema::record_authoring_constraint(sig("KYWD"));
  ASSERT_TRUE(constraint.has_value());
  const auto generated = fo4::schema::authoring_subrecords(*constraint);
  std::vector<fo4::schema::SubrecordAuthoringConstraint> rules(generated.begin(), generated.end());
  static const std::uint8_t color[4] = {0x33, 0x66, 0xCC, 0xFF};
  static const std::uint8_t type[4] = {6, 0, 0, 0};
  bool saw_color = false;
  bool saw_type = false;
  for (auto& rule : rules) {
    if (rule.signature == sig("CNAM")) {
      rule.minimum = 1;
      rule.maximum = 1;
      rule.default_data = color;
      rule.default_size = 4;
      saw_color = true;
    }
    if (rule.signature == sig("TNAM")) {
      rule.minimum = 1;
      rule.maximum = 1;
      rule.default_data = type;
      rule.default_size = 4;
      saw_type = true;
    }
  }
  ASSERT_TRUE(saw_color);
  ASSERT_TRUE(saw_type);
  const auto created = fo4::create_record(plugin, sig("KYWD"), "RadDiseaseKeyword", rules);
  ASSERT_EQ(created.status, fo4::RecordCreateStatus::created);
  const auto disk = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(disk, created.key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(record->header.signature, sig("KYWD"));
  const auto* editor = subrecord(*record, "EDID");
  ASSERT_NE(editor, nullptr);
  EXPECT_EQ(std::string(reinterpret_cast<const char*>(editor->data.data())), "RadDiseaseKeyword");
  const auto* color_sub = subrecord(*record, "CNAM");
  ASSERT_NE(color_sub, nullptr);
  ASSERT_EQ(color_sub->data.size(), 4u);
  EXPECT_EQ(color_sub->data[0], std::byte{0x33});
  EXPECT_EQ(color_sub->data[1], std::byte{0x66});
  EXPECT_EQ(color_sub->data[2], std::byte{0xCC});
  EXPECT_EQ(color_sub->data[3], std::byte{0xFF});
  const auto* type_sub = subrecord(*record, "TNAM");
  ASSERT_NE(type_sub, nullptr);
  ASSERT_EQ(type_sub->data.size(), 4u);
  EXPECT_EQ(type_sub->data[0], std::byte{6});
}
// Detects: an ALCH record must retain required defaults and its magic effect after serialization.
TEST(AlchemyCreation, SchemaDefaultsPlusAnEffectSurviveARoundTrip) {
  auto plugin = fo4::read_plugin(empty_plugin(), "Patch.esp");
  const auto magic = fo4::create_record(plugin, sig("MGEF"), "RadCureMagic");
  ASSERT_EQ(magic.status, fo4::RecordCreateStatus::created);
  const auto created = fo4::create_record(plugin, sig("ALCH"), "RadCure");
  ASSERT_EQ(created.status, fo4::RecordCreateStatus::created);
  const auto* record = fo4::find_record(plugin, created.key);
  ASSERT_NE(record, nullptr);
  for (const auto* signature : {"OBND", "DATA", "ENIT"}) { EXPECT_NE(subrecord(*record, signature), nullptr) << signature; }
  ASSERT_EQ(fo4::insert_record_list_element(plugin, created.key, "ALCH\\Effects", 0, nullptr), fo4::FieldStatus::ok);
  ASSERT_EQ(fo4::write_record_field(plugin, created.key, "ALCH\\EffectBaseEffect", 0, magic.key.to_string()), fo4::FieldStatus::ok);
  ASSERT_EQ(fo4::write_record_field(plugin, created.key, "ALCH\\EffectMagnitude", 0, "-10"), fo4::FieldStatus::ok);
  const auto disk = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* persisted = fo4::find_record(disk, created.key);
  ASSERT_NE(persisted, nullptr);
  std::size_t count = 99;
  ASSERT_EQ(fo4::record_list_size(disk, created.key, "ALCH\\Effects", count), fo4::FieldStatus::ok);
  ASSERT_EQ(count, 1u);
  std::string text;
  ASSERT_EQ(fo4::read_record_field(disk, *persisted, "ALCH\\EffectBaseEffect", 0, text), fo4::FieldStatus::ok);
  EXPECT_EQ(text, magic.key.to_string());
  ASSERT_EQ(fo4::read_record_field(disk, *persisted, "ALCH\\EffectMagnitude", 0, text), fo4::FieldStatus::ok);
  EXPECT_FLOAT_EQ(std::stof(text), -10.0f);
}
// Detects: a newly created form list must retain its entries after serialization.
TEST(FormListCreation, CreatedListAcceptsEntriesAndPersistsThem) {
  auto plugin = fo4::read_plugin(empty_plugin(), "Patch.esp");
  const auto keyword = fo4::create_record(plugin, sig("KYWD"), "RadDiseaseKeyword");
  ASSERT_EQ(keyword.status, fo4::RecordCreateStatus::created);
  const auto list = fo4::create_record(plugin, sig("FLST"), "RadDiseaseList");
  ASSERT_EQ(list.status, fo4::RecordCreateStatus::created);
  const auto descriptor = items_descriptor();
  ASSERT_TRUE(descriptor.has_value());
  ASSERT_EQ(fo4::schema::record_formlink_list_size(plugin, list.key, *descriptor), 0u);
  ASSERT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, list.key, *descriptor, 0, keyword.key), fo4::schema::FormLinkListMutationStatus::updated);
  ASSERT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, list.key, *descriptor, 1, keyword.key), fo4::schema::FormLinkListMutationStatus::updated);
  ASSERT_EQ(list_values(plugin, list.key).size(), 2u);
  auto disk = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto persisted = list_values(disk, list.key);
  ASSERT_EQ(persisted.size(), 2u);
  EXPECT_EQ(persisted[0], keyword.key);
  EXPECT_EQ(persisted[1], keyword.key);
  ASSERT_EQ(fo4::schema::remove_record_formlink_list_element(disk, list.key, *descriptor, 0), fo4::schema::FormLinkListMutationStatus::updated);
  EXPECT_EQ(list_values(disk, list.key).size(), 1u);
}
}  // namespace sec_test_keyword_alchemy_formlist_creation

namespace sec_test_magic_effects_api {
namespace {
void write_effect(fo4::test::ByteWriter& out, std::uint32_t effect, float magnitude, std::uint32_t area, std::uint32_t duration) {
  fo4::test::ByteWriter efid;
  efid.u32(effect);
  fo4::test::write_subrecord(out, "EFID", efid.bytes);
  fo4::test::ByteWriter efit;
  efit.f32(magnitude);
  efit.u32(area);
  efit.u32(duration);
  fo4::test::write_subrecord(out, "EFIT", efit.bytes);
}
void write_named(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t form_id, std::string_view editor_id) {
  auto record = fo4::test::begin_record(out, signature, 0, form_id, 131);
  fo4::test::write_subrecord(out, "EDID", editor_id);
  fo4::test::end_record(out, record);
}
std::vector<std::byte> effects_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0xB00, 1.0f, 0, 131);
  const auto mgef = fo4::test::begin_group(out, "MGEF", 0);
  write_named(out, "MGEF", 0x801, "FireDamage");
  write_named(out, "MGEF", 0x802, "FrostDamage");
  fo4::test::end_group(out, mgef);
  const auto kywd = fo4::test::begin_group(out, "KYWD", 0);
  write_named(out, "KYWD", 0x860, "NotAnEffect");
  fo4::test::end_group(out, kywd);
  const auto spel = fo4::test::begin_group(out, "SPEL", 0);
  auto spell = fo4::test::begin_record(out, "SPEL", 0, 0x800, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view("Spell"));
  write_effect(out, 0x801, 1.5f, 2, 3);
  write_effect(out, 0x802, 2.5f, 0, 10);
  fo4::test::end_record(out, spell);
  auto broken = fo4::test::begin_record(out, "SPEL", 0, 0x841, 131);
  fo4::test::ByteWriter efid;
  efid.u32(0x801);
  fo4::test::write_subrecord(out, "EFID", efid.bytes);
  fo4::test::end_record(out, broken);
  fo4::test::end_group(out, spel);
  const auto alch = fo4::test::begin_group(out, "ALCH", 0);
  write_named(out, "ALCH", 0x811, "EmptyPotion");
  fo4::test::end_group(out, alch);
  const auto weap = fo4::test::begin_group(out, "WEAP", 0);
  write_named(out, "WEAP", 0x830, "Weapon");
  fo4::test::end_group(out, weap);
  return out.bytes;
}
fo4::FormKey key(std::string_view text) { return fo4::FormKey::parse(text); }
const fo4::Record& record_of(const fo4::Plugin& plugin, std::string_view text) {
  const auto* record = fo4::find_record(plugin, key(text));
  EXPECT_NE(record, nullptr);
  return *record;
}
struct Refusal {
  const char* name;
  const char* record;
  std::size_t index;
  const char* effect;
  fo4::forms::MagicEffectWrite add;
  fo4::forms::MagicEffectWrite set;
  fo4::forms::MagicEffectWrite remove;
};
class MagicEffectsApiRefusal : public testing::TestWithParam<Refusal> {};
}
TEST(MagicEffectsApi, ReadsEveryEffectInOrder) {
  const auto plugin = fo4::read_plugin(effects_plugin(), "Fx.esp");
  const auto effects = fo4::forms::read_magic_effects(plugin, record_of(plugin, "000800:Fx.esp"));
  ASSERT_EQ(effects.size(), 2u);
  EXPECT_EQ(effects[0].effect, key("000801:Fx.esp"));
  EXPECT_FLOAT_EQ(effects[0].magnitude, 1.5f);
  EXPECT_EQ(effects[0].area, 2u);
  EXPECT_EQ(effects[0].duration, 3u);
  EXPECT_EQ(effects[1].effect, key("000802:Fx.esp"));
  EXPECT_EQ(effects[1].duration, 10u);
  EXPECT_TRUE(fo4::forms::read_magic_effects(plugin, record_of(plugin, "000811:Fx.esp")).empty());
  EXPECT_THROW(static_cast<void>(fo4::forms::read_magic_effects(plugin, record_of(plugin, "000830:Fx.esp"))), std::runtime_error);
  EXPECT_THROW(static_cast<void>(fo4::forms::magic_effect_count(plugin, record_of(plugin, "000841:Fx.esp"))), std::runtime_error);
}
TEST(MagicEffectsApi, AddSetAndRemoveSurviveSaveAndReload) {
  auto plugin = fo4::read_plugin(effects_plugin(), "Fx.esp");
  std::size_t index = 99;
  ASSERT_EQ(fo4::forms::add_magic_effect(plugin, key("000811:Fx.esp"), {key("000802:Fx.esp"), 4.0f, 1u, 6u}, &index), fo4::forms::MagicEffectWrite::written);
  EXPECT_EQ(index, 0u);
  ASSERT_EQ(fo4::forms::set_magic_effect(plugin, key("000800:Fx.esp"), 1, {key("000801:Fx.esp"), 9.0f, 4u, 1u}), fo4::forms::MagicEffectWrite::written);
  ASSERT_EQ(fo4::forms::remove_magic_effect(plugin, key("000800:Fx.esp"), 0), fo4::forms::MagicEffectWrite::written);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Fx.esp");
  const auto spell = fo4::forms::read_magic_effects(reread, record_of(reread, "000800:Fx.esp"));
  ASSERT_EQ(spell.size(), 1u);
  EXPECT_EQ(spell[0].effect, key("000801:Fx.esp"));
  EXPECT_FLOAT_EQ(spell[0].magnitude, 9.0f);
  EXPECT_EQ(spell[0].area, 4u);
  const auto potion = fo4::forms::read_magic_effects(reread, record_of(reread, "000811:Fx.esp"));
  ASSERT_EQ(potion.size(), 1u);
  EXPECT_EQ(potion[0].effect, key("000802:Fx.esp"));
  EXPECT_EQ(potion[0].duration, 6u);
}
TEST_P(MagicEffectsApiRefusal, RefusesWithoutMutation) {
  const auto& refusal = GetParam();
  auto plugin = fo4::read_plugin(effects_plugin(), "Fx.esp");
  const auto before = fo4::write_plugin(plugin);
  const fo4::forms::MagicEffectEntry entry{key(refusal.effect), 1.0f, 0u, 0u};
  EXPECT_EQ(fo4::forms::add_magic_effect(plugin, key(refusal.record), entry), refusal.add);
  EXPECT_EQ(fo4::forms::set_magic_effect(plugin, key(refusal.record), refusal.index, entry), refusal.set);
  EXPECT_EQ(fo4::forms::remove_magic_effect(plugin, key(refusal.record), refusal.index), refusal.remove);
  if (refusal.add != fo4::forms::MagicEffectWrite::written) { EXPECT_EQ(fo4::write_plugin(plugin), before); }
}
INSTANTIATE_TEST_SUITE_P( Statuses, MagicEffectsApiRefusal, testing::Values(
        Refusal{"MissingRecord", "000999:Fx.esp", 0, "000801:Fx.esp", fo4::forms::MagicEffectWrite::record_missing,
                fo4::forms::MagicEffectWrite::record_missing, fo4::forms::MagicEffectWrite::record_missing},
        Refusal{"NoEffectHost", "000830:Fx.esp", 0, "000801:Fx.esp", fo4::forms::MagicEffectWrite::unsupported_record,
                fo4::forms::MagicEffectWrite::unsupported_record, fo4::forms::MagicEffectWrite::unsupported_record},
        Refusal{"BrokenBlock", "000841:Fx.esp", 0, "000801:Fx.esp", fo4::forms::MagicEffectWrite::unexpected_layout,
                fo4::forms::MagicEffectWrite::unexpected_layout, fo4::forms::MagicEffectWrite::unexpected_layout},
        Refusal{"NotAnEffect", "000800:Fx.esp", 2, "000860:Fx.esp",
                fo4::forms::MagicEffectWrite::effect_not_magic_effect, fo4::forms::MagicEffectWrite::index_out_of_range,
                fo4::forms::MagicEffectWrite::index_out_of_range}), [](const testing::TestParamInfo<Refusal>& info) { return std::string(info.param.name); });
}  // namespace sec_test_magic_effects_api
