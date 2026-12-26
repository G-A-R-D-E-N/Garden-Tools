#include "esm_test_helpers.hpp"
#include "fo4/forms/record_flags.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/preflight.hpp"
#include "fo4/schema/record_constraints.hpp"

namespace sec_test_eyes {
namespace {
std::vector<std::byte> make_eyes_plugin(bool with_edid = true, bool opaque_full = false, bool embedded_nul_full = false) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x801, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "EYES", 0);
  constexpr std::uint32_t record_flags = 0x00000004u | 0x00000400u;
  const auto record = fo4::test::begin_record(out, "EYES", record_flags, 0x00000800);
  if (with_edid) {
    fo4::test::write_subrecord(out, "EDID", std::string_view{"BlueEyes\0", 9});
  }
  if (opaque_full) {
    const std::array<std::byte, 4> string_id{
        std::byte{0x34}, std::byte{0x12}, std::byte{0x00}, std::byte{0x00}};
    fo4::test::write_subrecord(out, "FULL", string_id);
  } else if (embedded_nul_full) {
    const std::array<std::byte, 9> ambiguous{
        std::byte{'B'}, std::byte{'l'}, std::byte{'u'}, std::byte{'e'}, std::byte{0}, std::byte{'X'}, std::byte{'Y'}, std::byte{'Z'}, std::byte{0}};
    fo4::test::write_subrecord(out, "FULL", ambiguous);
  } else {
    fo4::test::write_subrecord(out, "FULL", std::string_view{"Blue Eyes\0", 10});
  }
  fo4::test::write_subrecord( out, "ICON", std::string_view{"Textures\\Actors\\Character\\Eyes\\Blue.dds\0", 40});
  const std::array<std::byte, 1> data{std::byte{0x85}};
  fo4::test::write_subrecord(out, "DATA", data);
  const std::array<std::byte, 3> unknown{
      std::byte{0xDE}, std::byte{0xAD}, std::byte{0xBE}};
  fo4::test::write_subrecord(out, "UNAM", unknown);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
const fo4::Subrecord* find_sub(const fo4::Record& record, std::string_view name) {
  const auto signature = fo4::Signature::from_string(name);
  for (const auto& subrecord : record.subrecords) { if (subrecord.signature == signature) return &subrecord; }
  return nullptr;
}
std::vector<std::byte> make_empty_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x800, 1.0f, 0);
  return out.bytes;
}
fo4::schema::ScalarFieldDescriptor eyes_row(std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(path);
  if (!field) throw std::invalid_argument("unknown scalar row " + std::string(path));
  return *field;
}
std::optional<std::string> editor_id_of(const fo4::Plugin& plugin, const fo4::FormKey& key) {
  const auto* record = fo4::find_record(plugin, key);
  const auto* edid = record == nullptr ? nullptr : find_sub(*record, "EDID");
  if (edid == nullptr) return std::nullopt;
  return std::string(reinterpret_cast<const char*>(edid->data.data()), edid->data.size() - 1);
}
std::optional<std::string> full_text_of(const fo4::Plugin& plugin, const fo4::FormKey& key) {
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) return std::nullopt;
  const auto name = fo4::record_full_name(plugin, *record);
  if (name.state != fo4::RecordNameState::present) return std::nullopt;
  return name.value.text;
}
std::string row_text(const fo4::Plugin& plugin, const fo4::FormKey& key, std::string_view path) {
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) return {};
  return fo4::record_scalar_text(plugin, *record, eyes_row(path), 0).value_or("");
}
fo4::schema::LocalizedString inline_name(std::string text) {
  fo4::schema::LocalizedString name;
  name.text = std::move(text);
  return name;
}
}
// Constraint: detects an EYES row reading the wrong subrecord, or an edit through the generic writers changing the record flags or the unknown UNAM subrecord.
TEST(Eyes, GenericRowsReadAndEditWithoutTouchingUnknownSubrecordsOrHeaderFlags) {
  auto plugin = fo4::read_plugin(make_eyes_plugin(), "EyesPatch.esp");
  const auto key = fo4::FormKey::parse("000800:EyesPatch.esp");
  const auto* before_record = fo4::find_record(plugin, key);
  ASSERT_NE(before_record, nullptr);
  const auto* before_unknown = find_sub(*before_record, "UNAM");
  ASSERT_NE(before_unknown, nullptr);
  const auto unknown = before_unknown->data;
  const auto header_flags = before_record->header.flags;
  EXPECT_EQ(header_flags.value(), 0x00000404u);
  EXPECT_EQ(editor_id_of(plugin, key), std::optional<std::string>{"BlueEyes"});
  EXPECT_EQ(full_text_of(plugin, key), std::optional<std::string>{"Blue Eyes"});
  EXPECT_EQ(row_text(plugin, key, "EYES\\Texture"), "Textures\\Actors\\Character\\Eyes\\Blue.dds");
  EXPECT_EQ(row_text(plugin, key, "EYES\\Flags"), "133");
  ASSERT_TRUE(fo4::set_record_editor_id(plugin, key, "GreenEyes"));
  EXPECT_EQ(fo4::set_record_full_name(plugin, key, inline_name("Green Eyes")), fo4::RecordNameStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key, "EYES\\Texture", 0, "Textures\\Eyes\\Green.dds"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, eyes_row("EYES\\Flags"), 0, "7"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "EyesPatch.esp");
  EXPECT_EQ(editor_id_of(reread, key), std::optional<std::string>{"GreenEyes"});
  EXPECT_EQ(full_text_of(reread, key), std::optional<std::string>{"Green Eyes"});
  EXPECT_EQ(row_text(reread, key, "EYES\\Texture"), "Textures\\Eyes\\Green.dds");
  EXPECT_EQ(row_text(reread, key, "EYES\\Flags"), "7");
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(record->header.flags, header_flags);
  const auto* after_unknown = find_sub(*record, "UNAM");
  ASSERT_NE(after_unknown, nullptr);
  EXPECT_EQ(after_unknown->data, unknown);
}
// Constraint: detects an optional EDID inserted after FULL instead of ahead of it when an EYES record had none.
TEST(Eyes, SetEditorIdInsertsAnAbsentEdidBeforeFull) {
  auto plugin = fo4::read_plugin(make_eyes_plugin(false), "EyesPatch.esp");
  const auto key = fo4::FormKey::parse("000800:EyesPatch.esp");
  ASSERT_FALSE(editor_id_of(plugin, key).has_value());
  ASSERT_TRUE(fo4::set_record_editor_id(plugin, key, "InsertedEyes"));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "EyesPatch.esp");
  EXPECT_EQ(editor_id_of(reread, key), std::optional<std::string>{"InsertedEyes"});
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  ASSERT_GE(record->subrecords.size(), 2u);
  EXPECT_EQ(record->subrecords[0].signature.to_string(), "EDID");
  EXPECT_EQ(record->subrecords[1].signature.to_string(), "FULL");
}
// Constraint: detects a four-byte string ID or an embedded-NUL FULL being rewritten as text through the name setter or the Name row, which would erase the bytes after the first NUL.
TEST(Eyes, OpaqueFullIsRefusedByTheNameSetterAndTheNameRowWithoutChangingBytes) {
  const std::array<std::pair<bool, bool>, 2> shapes{std::pair{true, false}, std::pair{false, true}};
  for (const auto& [opaque_full, embedded_nul_full] : shapes) {
    auto plugin = fo4::read_plugin(make_eyes_plugin(true, opaque_full, embedded_nul_full), "EyesPatch.esp");
    const auto key = fo4::FormKey::parse("000800:EyesPatch.esp");
    const auto original = fo4::test::original_bytes(plugin);
    EXPECT_EQ(fo4::set_record_full_name(plugin, key, inline_name("Unsafe Rewrite")), fo4::RecordNameStatus::opaque_existing);
    EXPECT_THROW(static_cast<void>(fo4::set_record_string(plugin, key, "EYES\\Name", 0, "Unsafe Rewrite")), fo4::schema::ScalarError);
    EXPECT_EQ(fo4::test::original_bytes(plugin), original);
  }
}
// Constraint: detects a non-ASCII EDID stored as UTF-8 instead of Windows-1252, and a repeated identical edit of an EYES text row or the flags dirtying the parsed plugin.
TEST(Eyes, NonAsciiEditorIdIsStoredAsWindows1252AndRepeatEditsStayClean) {
  auto plugin = fo4::read_plugin(make_eyes_plugin(), "EyesPatch.esp");
  const auto key = fo4::FormKey::parse("000800:EyesPatch.esp");
  ASSERT_TRUE(fo4::set_record_editor_id(plugin, key, "Caf\xC3\xA9"));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "EyesPatch.esp");
  EXPECT_EQ(editor_id_of(reread, key), std::optional<std::string>{"Caf\xE9"});
  const auto original = fo4::test::original_bytes(plugin);
  ASSERT_TRUE(fo4::set_record_editor_id(plugin, key, "Caf\xC3\xA9"));
  EXPECT_EQ(fo4::set_record_full_name(plugin, key, inline_name("Blue Eyes")), fo4::RecordNameStatus::unchanged);
  EXPECT_EQ(fo4::set_record_string(plugin, key, "EYES\\Texture", 0, "Textures\\Actors\\Character\\Eyes\\Blue.dds"), fo4::ScalarMutationStatus::unchanged);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, eyes_row("EYES\\Flags"), 0, "133"), fo4::ScalarMutationStatus::unchanged);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
// Constraint: detects the generic EYES create dropping a required subrecord or writing the group or next ID wrongly, or the Name, Texture, Flags and record-flag writers failing on the fresh record.
TEST(EyesCreation, GenericCreateBuildsTheRequiredStructureAndTheRowsFillIt) {
  auto plugin = fo4::read_plugin(make_empty_plugin(), "EyesPatch.esp");
  const auto created = fo4::create_record(plugin, fo4::Signature::from_string("EYES"), "CreatedEyes");
  ASSERT_EQ(created.status, fo4::RecordCreateStatus::created);
  const auto key = created.key;
  EXPECT_EQ(key, fo4::FormKey::parse("000800:EyesPatch.esp"));
  ASSERT_EQ(fo4::set_record_string(plugin, key, "EYES\\Name", 0, "Created Eyes"), fo4::ScalarMutationStatus::updated);
  ASSERT_EQ(fo4::set_record_string(plugin, key, "EYES\\Texture", 0, "Textures\\Eyes\\Created.dds"), fo4::ScalarMutationStatus::updated);
  ASSERT_EQ(fo4::set_record_scalar(plugin, key, eyes_row("EYES\\Flags"), 0, "133"), fo4::ScalarMutationStatus::updated);
  ASSERT_EQ(fo4::set_record_flags(plugin, key, 0x00000404u), fo4::RecordFlagStatus::changed);
  EXPECT_EQ(plugin.header.next_form_id, 0x801u);
  ASSERT_EQ(plugin.groups.size(), 1u);
  EXPECT_EQ(plugin.groups[0].header.group_type, 0);
  EXPECT_EQ(plugin.groups[0].header.top_label().to_string(), "EYES");
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "EyesPatch.esp");
  EXPECT_EQ(reread.header.next_form_id, 0x801u);
  EXPECT_EQ(reread.header.record_count, 2u);
  EXPECT_EQ(editor_id_of(reread, key), std::optional<std::string>{"CreatedEyes"});
  EXPECT_EQ(full_text_of(reread, key), std::optional<std::string>{"Created Eyes"});
  EXPECT_EQ(row_text(reread, key, "EYES\\Texture"), "Textures\\Eyes\\Created.dds");
  EXPECT_EQ(row_text(reread, key, "EYES\\Flags"), "133");
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(record->header.flags.value(), 0x00000404u);
  ASSERT_EQ(record->subrecords.size(), 4u);
  EXPECT_EQ(record->subrecords[0].signature.to_string(), "EDID");
  EXPECT_EQ(record->subrecords[1].signature.to_string(), "FULL");
  EXPECT_EQ(record->subrecords[2].signature.to_string(), "ICON");
  EXPECT_EQ(record->subrecords[3].signature.to_string(), "DATA");
}
// Constraint: detects an EDID written for an empty editor ID, and an inline FULL created in a localized plugin where a string ID belongs.
TEST(EyesCreation, GenericCreateWritesNoEdidForAnEmptyIdAndRefusesALocalizedPlugin) {
  auto plugin = fo4::read_plugin(make_empty_plugin(), "EyesPatch.esp");
  const auto created = fo4::create_record(plugin, fo4::Signature::from_string("EYES"), "");
  ASSERT_EQ(created.status, fo4::RecordCreateStatus::created);
  const auto* record = fo4::find_record(plugin, created.key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(find_sub(*record, "EDID"), nullptr);
  auto localized = fo4::read_plugin(make_empty_plugin(), "EyesPatch.esp");
  localized.header.tes4_flags = fo4::RecordFlags{localized.header.tes4_flags.value() | fo4::RecordFlags::localized};
  const auto before = localized.header.next_form_id;
  EXPECT_EQ(fo4::create_record(localized, fo4::Signature::from_string("EYES"), "X").status, fo4::RecordCreateStatus::no_default);
  EXPECT_EQ(localized.header.next_form_id, before);
  EXPECT_TRUE(localized.groups.empty());
}
}  // namespace sec_test_eyes

namespace sec_test_arma_sculpt_rows {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes; using fo4::test::esm::zstr;
namespace {
struct Sub {
  std::string_view signature;
  Bytes data;
};
constexpr auto k_arma = "ARMA";
constexpr auto k_sculpt_path = "ARMA\\SculptData";
constexpr auto k_gender_path = "ARMA\\SculptTargetGender";
constexpr auto k_arma_key = "000D01:Patch.esp";
constexpr std::uint32_t raw_id(std::uint32_t local_id) { return 0x02000000u | local_id; }
Bytes floats(std::initializer_list<float> values) {
  ByteWriter out;
  for (const auto value : values) out.f32(value);
  return out.bytes;
}
void write_header(ByteWriter& out) {
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 2, 0x900, 1.0f, 0);
}
std::vector<std::byte> make_plugin(const std::vector<Sub>& sculpt) {
  ByteWriter out;
  write_header(out);
  const auto group = fo4::test::begin_group(out, k_arma, 0);
  const auto record = fo4::test::begin_record(out, k_arma, 0, raw_id(0x0D01));
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleSculptAddon"));
  fo4::test::write_subrecord(out, "DNAM", Bytes(12));
  for (const auto& sub : sculpt) fo4::test::write_subrecord(out, sub.signature, sub.data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::vector<Sub> two_entries() {
  return {
      {"BSMP", u32_bytes(0)}, {"BSMB", zstr("Head")}, {"BSMS", floats({1.0f, 1.0f, 1.0f})}, {"BSMP", u32_bytes(1)}, {"BSMB", zstr("Neck")},
      {"BSMS", floats({2.0f, 2.0f, 2.0f})}, };
}
fo4::Plugin load(const std::vector<Sub>& sculpt) { return fo4::read_plugin(make_plugin(sculpt), "Patch.esp"); }
const fo4::schema::SubrecordGroupDescriptor& sculpt_group() {
  static const auto group = fo4::schema::subrecord_group_descriptor(fo4::Signature::from_string(k_arma), k_sculpt_path);
  EXPECT_TRUE(group.has_value());
  return *group;
}
fo4::schema::ScalarFieldDescriptor gender_row() {
  const auto row = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string(k_arma), k_gender_path);
  EXPECT_TRUE(row.has_value());
  return *row;
}
std::vector<Bytes> all_sub_bytes(const fo4::Plugin& plugin, std::string_view subrecord) {
  std::vector<Bytes> out;
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_arma_key));
  if (record == nullptr) {
    ADD_FAILURE() << k_arma_key;
    return out;
  }
  for (const auto& sub : record->subrecords) { if (sub.signature.to_string() == subrecord) out.push_back(sub.data); }
  return out;
}
std::vector<std::string> subrecord_order(const fo4::Plugin& plugin) {
  std::vector<std::string> out;
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_arma_key));
  if (record == nullptr) {
    ADD_FAILURE() << k_arma_key;
    return out;
  }
  for (const auto& sub : record->subrecords) out.push_back(sub.signature.to_string());
  return out;
}
}  // namespace
TEST(ARMASculptRows, GroupDescribesOneEntryPerBoneScaleSet) {
  const auto& group = sculpt_group();
  EXPECT_EQ(group.record, fo4::Signature::from_string(k_arma));
  EXPECT_EQ(group.count_subrecord, fo4::Signature{});
  ASSERT_EQ(group.members.size(), 3u);
  EXPECT_EQ(group.members[0].subrecord.to_string(), "BSMP");
  EXPECT_TRUE(group.members[0].required);
  EXPECT_FALSE(group.members[0].repeatable);
  EXPECT_EQ(group.members[0].payload_size, 4u);
  EXPECT_EQ(group.members[1].subrecord.to_string(), "BSMB");
  EXPECT_TRUE(group.members[1].required);
  EXPECT_TRUE(group.members[1].repeatable);
  EXPECT_EQ(group.members[1].payload_size, 0u);
  EXPECT_EQ(group.members[2].subrecord.to_string(), "BSMS");
  EXPECT_TRUE(group.members[2].required);
  EXPECT_TRUE(group.members[2].repeatable);
  EXPECT_EQ(group.members[2].payload_size, 12u);
  EXPECT_EQ(fo4::schema::subrecord_group_for_member(fo4::Signature::from_string(k_arma), fo4::Signature::from_string("BSMB")) ->path, k_sculpt_path);
  auto plugin = load(two_entries());
  const auto spans = fo4::subrecord_group_spans(plugin, fo4::FormKey::parse(k_arma_key), group);
  ASSERT_TRUE(spans.has_value());
  ASSERT_EQ(spans->size(), 2u);
  EXPECT_EQ((*spans)[0].first, 2u);
  EXPECT_EQ((*spans)[0].end, 5u);
  EXPECT_EQ((*spans)[1].first, 5u);
  EXPECT_EQ((*spans)[1].end, 8u);
  EXPECT_EQ(fo4::record_field_count(plugin, fo4::FormKey::parse(k_arma_key), k_gender_path), std::optional<std::size_t>{2});
  EXPECT_EQ(all_sub_bytes(plugin, "BSMB"), (std::vector<Bytes>{zstr("Head"), zstr("Neck")}));
  EXPECT_EQ(all_sub_bytes(plugin, "BSMS"), (std::vector<Bytes>{floats({1.0f, 1.0f, 1.0f}), floats({2.0f, 2.0f, 2.0f})}));
}
TEST(ARMASculptRows, TargetGenderRowAddressesOneEntryByIndex) {
  const auto row = gender_row();
  EXPECT_EQ(row.scalar.subrecord.to_string(), "BSMP");
  EXPECT_EQ(row.scalar.storage, fo4::schema::ScalarStorage::u32);
  EXPECT_EQ(row.scalar.presentation, fo4::schema::ScalarPresentation::enumeration);
  EXPECT_EQ(row.scalar.names.size(), 2u);
  EXPECT_EQ(row.scalar.names[0].name, "Male");
  EXPECT_EQ(row.scalar.names[1].name, "Female");
  auto plugin = load(two_entries());
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse(k_arma_key), row, 0, "1"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, fo4::FormKey::parse(k_arma_key), row, 1, "0"), fo4::ScalarMutationStatus::updated);
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(all_sub_bytes(reread, "BSMP"), (std::vector<Bytes>{u32_bytes(1), u32_bytes(0)}));
  EXPECT_EQ(all_sub_bytes(reread, "BSMB"), (std::vector<Bytes>{zstr("Head"), zstr("Neck")}));
  EXPECT_EQ(fo4::set_record_scalar(reread, fo4::FormKey::parse(k_arma_key), row, 1, "1"), fo4::ScalarMutationStatus::updated);
  auto trimmed = fo4::read_plugin(fo4::write_plugin(reread), "Patch.esp");
  EXPECT_EQ(all_sub_bytes(trimmed, "BSMP"), (std::vector<Bytes>{u32_bytes(1), u32_bytes(1)}));
  EXPECT_EQ(fo4::set_record_scalar(trimmed, fo4::FormKey::parse(k_arma_key), row, 2, "0"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_THROW(fo4::set_record_scalar(trimmed, fo4::FormKey::parse(k_arma_key), row, 0, "Both"), fo4::schema::ScalarError);
  EXPECT_THROW(fo4::set_record_scalar(trimmed, fo4::FormKey::parse(k_arma_key), row, 0, "3"), fo4::schema::ScalarError);
  EXPECT_EQ(all_sub_bytes(trimmed, "BSMP"), (std::vector<Bytes>{u32_bytes(1), u32_bytes(1)}));
}
TEST(ARMASculptRows, BoneNameAndScaleDeltaRowsAddressEachBone) {
  const auto key = fo4::FormKey::parse(k_arma_key);
  const auto record = fo4::Signature::from_string(k_arma);
  const auto name = fo4::schema::scalar_field_descriptor(record, "ARMA\\BoneName");
  const auto delta = fo4::schema::scalar_field_descriptor(record, "ARMA\\BoneScaleDeltaY");
  ASSERT_TRUE(name.has_value());
  ASSERT_TRUE(delta.has_value());
  auto plugin = load(two_entries());
  EXPECT_EQ(fo4::set_record_string(plugin, key, *name, 1, "Chest"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *delta, 0, "3"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(all_sub_bytes(reread, "BSMB"), (std::vector<Bytes>{zstr("Head"), zstr("Chest")}));
  EXPECT_EQ(all_sub_bytes(reread, "BSMS"), (std::vector<Bytes>{floats({1.0f, 3.0f, 1.0f}), floats({2.0f, 2.0f, 2.0f})}));
}
TEST(ARMASculptRows, InsertsAndRemovesAWholeSculptEntry) {
  const auto& group = sculpt_group();
  auto plugin = load(two_entries());
  EXPECT_EQ(fo4::insert_record_subrecord_group(plugin, fo4::FormKey::parse(k_arma_key), group, 1), fo4::SubrecordGroupMutationStatus::updated);
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_order(reread), (std::vector<std::string>{"EDID", "DNAM", "BSMP", "BSMB", "BSMS", "BSMP", "BSMB", "BSMS", "BSMP", "BSMB", "BSMS"}));
  EXPECT_EQ(all_sub_bytes(reread, "BSMP"), (std::vector<Bytes>{u32_bytes(0), u32_bytes(0), u32_bytes(1)}));
  EXPECT_EQ(all_sub_bytes(reread, "BSMB"), (std::vector<Bytes>{zstr("Head"), zstr(""), zstr("Neck")}));
  EXPECT_EQ(all_sub_bytes(reread, "BSMS"), (std::vector<Bytes>{floats({1.0f, 1.0f, 1.0f}), Bytes(12), floats({2.0f, 2.0f, 2.0f})}));
  EXPECT_EQ(fo4::record_field_count(reread, fo4::FormKey::parse(k_arma_key), k_gender_path), std::optional<std::size_t>{3});
  EXPECT_EQ(fo4::set_record_scalar(reread, fo4::FormKey::parse(k_arma_key), gender_row(), 1, "1"), fo4::ScalarMutationStatus::updated);
  auto filled = fo4::read_plugin(fo4::write_plugin(reread), "Patch.esp");
  EXPECT_EQ(all_sub_bytes(filled, "BSMP"), (std::vector<Bytes>{u32_bytes(0), u32_bytes(1), u32_bytes(1)}));
  EXPECT_EQ(fo4::remove_record_subrecord_group(filled, fo4::FormKey::parse(k_arma_key), group, 1), fo4::SubrecordGroupMutationStatus::updated);
  EXPECT_EQ(fo4::remove_record_subrecord_group(filled, fo4::FormKey::parse(k_arma_key), group, 2), fo4::SubrecordGroupMutationStatus::index_out_of_range);
  auto trimmed = fo4::read_plugin(fo4::write_plugin(filled), "Patch.esp");
  EXPECT_EQ(all_sub_bytes(trimmed, "BSMP"), (std::vector<Bytes>{u32_bytes(0), u32_bytes(1)}));
  EXPECT_EQ(all_sub_bytes(trimmed, "BSMB"), (std::vector<Bytes>{zstr("Head"), zstr("Neck")}));
  EXPECT_EQ(all_sub_bytes(trimmed, "BSMS"), (std::vector<Bytes>{floats({1.0f, 1.0f, 1.0f}), floats({2.0f, 2.0f, 2.0f})}));
  EXPECT_EQ(subrecord_order(trimmed), (std::vector<std::string>{"EDID", "DNAM", "BSMP", "BSMB", "BSMS", "BSMP", "BSMB", "BSMS"}));
}
TEST(ARMASculptRows, AppendsAfterTheLastEntryNotAtTheRecordEnd) {
  const auto& group = sculpt_group();
  const auto key = fo4::FormKey::parse(k_arma_key);
  auto entries = two_entries();
  entries.push_back({"MODL", zstr("Trailing")});
  auto plugin = load(entries);
  EXPECT_EQ(fo4::insert_record_subrecord_group(plugin, key, group, 2), fo4::SubrecordGroupMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_order(reread), (std::vector<std::string>{"EDID", "DNAM", "BSMP", "BSMB", "BSMS", "BSMP", "BSMB", "BSMS",
                                      "BSMP", "BSMB", "BSMS", "MODL"}));
}
// Regression: a head part with more than one NAM0/NAM1 part was read as out of order, refusing every ordered add.
TEST(HeadPartRows, AddsASubrecordAheadOfRepeatedParts) {
  ByteWriter out;
  write_header(out);
  const auto group = fo4::test::begin_group(out, "HDPT", 0);
  const auto record = fo4::test::begin_record(out, "HDPT", 0, raw_id(0x0D01));
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleHeadPart"));
  fo4::test::write_subrecord(out, "DATA", Bytes(1));
  for (const std::uint32_t type : {0u, 1u}) {
    fo4::test::write_subrecord(out, "NAM0", u32_bytes(type));
    fo4::test::write_subrecord(out, "NAM1", zstr("Head.tri"));
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  EXPECT_EQ(fo4::add_record_subrecord(plugin, fo4::FormKey::parse(k_arma_key), fo4::Signature::from_string("PNAM")),
            fo4::SubrecordAddStatus::added);
  EXPECT_EQ(subrecord_order(plugin), (std::vector<std::string>{"EDID", "DATA", "PNAM", "NAM0", "NAM1", "NAM0", "NAM1"}));
}
TEST(ARMASculptRows, AddsModelsToSculptedAddon) {
  auto plugin = load(two_entries());
  const auto key = fo4::FormKey::parse(k_arma_key);
  EXPECT_EQ(fo4::add_record_subrecord(plugin, key, fo4::Signature::from_string("MOD2")), fo4::SubrecordAddStatus::added);
  EXPECT_EQ(fo4::add_record_subrecord(plugin, key, fo4::Signature::from_string("MOD3")), fo4::SubrecordAddStatus::added);
  EXPECT_TRUE(fo4::schema::preflight_authoring_record(plugin, key).empty());
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_order(reread), (std::vector<std::string>{"EDID", "DNAM", "MOD2", "MOD3", "BSMP", "BSMB", "BSMS", "BSMP", "BSMB", "BSMS"}));
}
TEST(ARMASculptRows, RunsWithoutTheirMembersAreRefused) {
  const auto& group = sculpt_group();
  const auto key = fo4::FormKey::parse(k_arma_key);
  auto missing_name = load({
      {"BSMP", u32_bytes(0)}, {"BSMS", floats({1.0f, 1.0f, 1.0f})}, });
  EXPECT_THROW(fo4::subrecord_group_spans(missing_name, key, group), fo4::schema::SubrecordGroupError);
  EXPECT_THROW(fo4::insert_record_subrecord_group(missing_name, key, group, 1), fo4::schema::SubrecordGroupError);
  auto short_delta = load({
      {"BSMP", u32_bytes(0)}, {"BSMB", zstr("Head")}, {"BSMS", floats({1.0f, 1.0f})}, });
  EXPECT_THROW(fo4::subrecord_group_spans(short_delta, key, group), fo4::schema::SubrecordGroupError);
  auto loose_name = load({
      {"BSMB", zstr("Head")}, {"BSMP", u32_bytes(0)}, {"BSMB", zstr("Neck")}, {"BSMS", floats({1.0f, 1.0f, 1.0f})}, });
  EXPECT_THROW(fo4::subrecord_group_spans(loose_name, key, group), fo4::schema::SubrecordGroupError);
  auto no_entries = load({});
  const auto spans = fo4::subrecord_group_spans(no_entries, key, group);
  ASSERT_TRUE(spans.has_value());
  EXPECT_TRUE(spans->empty());
  EXPECT_EQ(fo4::insert_record_subrecord_group(no_entries, key, group, 1), fo4::SubrecordGroupMutationStatus::index_out_of_range);
}
}  // namespace sec_test_arma_sculpt_rows

namespace sec_test_actor_support_records {
using fo4::test::esm::f32; using fo4::test::esm::u32; using fo4::test::esm::zeros; using fo4::test::esm::u8;
using fo4::test::esm::i8; using fo4::test::esm::Bytes; using fo4::test::esm::zstr;
namespace {
struct Sub {
  std::string_view signature;
  Bytes data;
};
Bytes join(std::initializer_list<Bytes> parts) {
  Bytes out;
  for (const auto& part : parts) out.insert(out.end(), part.begin(), part.end());
  return out;
}
fo4::FormKey key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Patch.esp"), fo4::LocalFormId{local}};
}
void write_body(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t form_id, const std::vector<Sub>& subrecords) {
  const auto record = fo4::test::begin_record(out, signature, 0, form_id);
  for (const auto& subrecord : subrecords) {
    fo4::test::write_subrecord(out, subrecord.signature, std::span<const std::byte>{subrecord.data});
  }
  fo4::test::end_record(out, record);
}
void write_record(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t form_id, const std::vector<Sub>& subrecords) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  write_body(out, signature, form_id, subrecords);
  fo4::test::end_group(out, group);
}
// source:wbDefinitionsFO4.pas @01a11729; fixture payloads must match the R5 rows in fields.json.
std::vector<std::byte> make_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 2304, 1.0f, 0u);
  write_record(out, "NPC_", 3100, {{"EDID", zstr("RadicleActorOne")}});
  write_record(out, "NPC_", 3101, {{"EDID", zstr("RadicleActorTwo")}});
  write_record(out, "FACT", 3102, {{"EDID", zstr("RadicleFactionOne")}});
  write_record(out, "FACT", 3103, {{"EDID", zstr("RadicleFactionTwo")}});
  write_record(out, "LCTN", 3104, {{"EDID", zstr("RadicleLocationOne")}});
  write_record(out, "ASTP", 3107, {{"EDID", zstr("RadicleAssociationOne")}});
  write_record(out, "PROJ", 3108, {{"EDID", zstr("RadicleProjectileOne")}});
  write_record(out, "PROJ", 3109, {{"EDID", zstr("RadicleProjectileTwo")}});
  write_record(out, "EXPL", 3110, {{"EDID", zstr("RadicleExplosion")}});
  write_record(out, "EFSH", 3111, {{"EDID", zstr("RadicleShader")}});
  write_record(out, "ARTO", 3112, {{"EDID", zstr("RadicleArt")}});
  write_record(out, "IPDS", 3113, {{"EDID", zstr("RadicleImpact")}});
  write_record(out, "TXST", 3114, {{"EDID", zstr("RadicleTextureOne")}});
  write_record(out, "TXST", 3115, {{"EDID", zstr("RadicleTextureTwo")}});
  write_record(out, "CLFM", 3116, {{"EDID", zstr("RadicleColorOne")}});
  write_record(out, "FLST", 3117, {{"EDID", zstr("RadicleRacesOne")}});
  write_record(out, "FLST", 3118, {{"EDID", zstr("RadicleRacesTwo")}});
  write_record(out, "HDPT", 3119, {{"EDID", zstr("RadicleHeadOne")}});
  write_record(out, "HDPT", 3120, {{"EDID", zstr("RadicleHeadTwo")}});
  write_record(out, "ASTP", 3131, {{"EDID", zstr("RadicleAssociationTwo")}});
  write_record(out, "LCTN", 3132, {{"EDID", zstr("RadicleLocationTwo")}});
  write_record(out, "CLFM", 3133, {{"EDID", zstr("RadicleColorTwo")}});
  write_record(out, "CLAS", 3121, {{"EDID", zstr("RadicleClass")}, {"DESC", zeros(4)}, {"ICON", zstr("old.dds")}, {"DATA", join({zeros(4), f32(1.0f)})}});
  write_record(out, "AVIF", 3122, {{"EDID", zstr("RadicleValue")}, {"DESC", zeros(4)}, {"NAM0", f32(1.0f)}, {"AVFL", u32(0)}, {"NAM1", u32(8)}});
  write_record(out, "RELA", 3123, {{"EDID", zstr("RadicleRelation")}, {"DATA", join({u32(3100), u32(3100), u8(3), zeros(2), u8(0), u32(3107)})}});
  write_record(out, "HDPT", 3124, {{"EDID", zstr("RadicleHead")}, {"DATA", u8(0)}, {"PNAM", u32(0)},
                                   {"HNAM", u32(3119)}, {"TNAM", u32(3114)}, {"CNAM", u32(3116)}, {"RNAM", u32(3117)}});
  write_record(out, "ECZN", 3125, {{"EDID", zstr("RadicleZone")}, {"DATA", join({u32(3100), u32(3104), i8(4), i8(1), u8(0), i8(5)})}});
  write_record(out, "EQUP", 3126, {{"EDID", zstr("RadicleSlot")}, {"DATA", u32(1)}});
  write_record(out, "MOVT", 3127, {{"EDID", zstr("RadicleMovement")}, {"MNAM", zstr("Walk")},
                                   {"INAM", join({f32(1.0f), f32(2.0f), f32(3.0f)})}, {"JNAM", f32(0.5f)}, {"LNAM", f32(0.1f)}});
  write_record(out, "COLL", 3128, {{"EDID", zstr("RadicleLayer")}, {"DESC", zeros(4)}, {"BNAM", u32(1)},
                                   {"GNAM", u32(0)}, {"MNAM", zstr("Old")}, {"INTV", u32(0)}});
  write_record(out, "DUAL", 3129, {{"EDID", zstr("RadicleDualCast")}, {"DATA", join({u32(3108), u32(3110), u32(3111), u32(3112), u32(3113), u32(0)})}});
  write_record(out, "ANIO", 3130, {{"EDID", zstr("RadicleAnimated")}, {"BNAM", zstr("old")}});
  return out.bytes;
}
fo4::Plugin load() { return fo4::read_plugin(make_plugin(), "Patch.esp"); }
fo4::schema::ScalarFieldDescriptor scalar(std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(path);
  if (!field) throw std::invalid_argument("unknown scalar row " + std::string(path));
  return *field;
}
fo4::schema::FormLinkFieldDescriptor link(std::string_view path) {
  const auto field = fo4::schema::formlink_field_descriptor(path);
  if (!field) throw std::invalid_argument("unknown FormLink row " + std::string(path));
  return *field;
}
fo4::schema::FormLinkListDescriptor list(std::string_view record, std::string_view path) {
  const auto descriptor = fo4::schema::formlink_list_descriptor(fo4::Signature::from_string(record), path);
  if (!descriptor) throw std::invalid_argument("unknown FormLink list row " + std::string(path));
  return *descriptor;
}
Bytes payload(const fo4::Plugin& plugin, std::uint32_t local, std::string_view signature) {
  const auto* record = fo4::find_record(plugin, key(local));
  if (record == nullptr) return {};
  for (const auto& subrecord : record->subrecords) { if (subrecord.signature == fo4::Signature::from_string(signature)) return subrecord.data; }
  return {};
}
}  // namespace
TEST(ActorSupportSynthetic, ClassAndValueRowsWriteOnlyTheirOwnBytes) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3121), scalar("CLAS\\BleedoutDefault"), 0, "0.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key(3121), "CLAS\\InventoryImage", 0, "new.dds"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3122), scalar("AVIF\\DefaultValue"), 0, "2.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3122), scalar("AVIF\\Flags"), 0, "3"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3122), scalar("AVIF\\Type"), 0, "6"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key(3130), "ANIO\\UnloadEvent", 0, "unload"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 3121, "DATA"), join({zeros(4), f32(0.5f)}));
  EXPECT_EQ(payload(reread, 3121, "ICON"), zstr("new.dds"));
  EXPECT_EQ(fo4::record_field_count(reread, key(3121), "CLAS\\BleedoutDefault"), 1u);
  EXPECT_EQ(payload(reread, 3122, "NAM0"), f32(2.5f));
  EXPECT_EQ(payload(reread, 3122, "AVFL"), u32(3));
  EXPECT_EQ(payload(reread, 3122, "NAM1"), u32(6));
  EXPECT_EQ(payload(reread, 3130, "BNAM"), zstr("unload"));
}
TEST(ActorSupportSynthetic, RelationAndZoneLinksRetargetToSecondRecords) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3123), scalar("RELA\\Rank"), 0, "6"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3123), scalar("RELA\\Flags"), 0, "129"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(3123), link("RELA\\Parent"), key(3101)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(3123), link("RELA\\AssociationType"), key(3131)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(3125), link("ECZN\\Owner"), key(3103)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(3125), link("ECZN\\Location"), key(3132)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3125), scalar("ECZN\\Rank"), 0, "-3"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3125), scalar("ECZN\\Flags"), 0, "5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3125), scalar("ECZN\\MaxLevel"), 0, "7"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3126), scalar("EQUP\\Flags"), 0, "5"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 3123, "DATA"), join({u32(3101), u32(3100), u8(6), zeros(2), u8(129), u32(3131)}));
  EXPECT_EQ(fo4::record_field_count(reread, key(3123), link("RELA\\AssociationType")), 1u);
  EXPECT_EQ(payload(reread, 3125, "DATA"), join({u32(3103), u32(3132), i8(-3), i8(1), u8(5), i8(7)}));
  EXPECT_EQ(payload(reread, 3126, "DATA"), u32(5));
}
TEST(ActorSupportSynthetic, HeadPartRowsAndExtraPartsListRetarget) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3124), scalar("HDPT\\Flags"), 0, "3"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3124), scalar("HDPT\\Type"), 0, "4"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(3124), link("HDPT\\TextureSet"), key(3115)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(3124), link("HDPT\\Color"), key(3133)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(3124), link("HDPT\\ValidRaces"), key(3118)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element(plugin, key(3124), list("HDPT", "HDPT\\ExtraParts"), 0, key(3120)),
            fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 3124, "DATA"), u8(3));
  EXPECT_EQ(payload(reread, 3124, "PNAM"), u32(4));
  EXPECT_EQ(payload(reread, 3124, "TNAM"), u32(3115));
  EXPECT_EQ(payload(reread, 3124, "CNAM"), u32(3133));
  EXPECT_EQ(payload(reread, 3124, "RNAM"), u32(3118));
  EXPECT_EQ(payload(reread, 3124, "HNAM"), u32(3120));
}
TEST(ActorSupportSynthetic, MovementCollisionAndDualCastRowsWriteTheirPayloads) {
  auto plugin = load();
  EXPECT_EQ(fo4::set_record_string(plugin, key(3127), "MOVT\\Name", 0, "Sprint"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3127), scalar("MOVT\\MovementSpeedThreshold"), 0, "2.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3127), scalar("MOVT\\FloatHeight"), 0, "1.5"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3128), scalar("COLL\\Index"), 0, "7"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3128), scalar("COLL\\Flags"), 0, "2"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3128), scalar("COLL\\InteractablesCount"), 0, "3"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_string(plugin, key(3128), "COLL\\Name", 0, "Radicle"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key(3129), link("DUAL\\Projectile"), key(3109)), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key(3129), scalar("DUAL\\InheritScale"), 0, "3"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, 3127, "MNAM"), zstr("Sprint"));
  EXPECT_EQ(payload(reread, 3127, "INAM"), join({f32(1.0f), f32(2.5f), f32(3.0f)}));
  EXPECT_EQ(payload(reread, 3127, "JNAM"), f32(1.5f));
  EXPECT_EQ(payload(reread, 3128, "BNAM"), u32(7));
  EXPECT_EQ(payload(reread, 3128, "GNAM"), u32(2));
  EXPECT_EQ(payload(reread, 3128, "INTV"), u32(3));
  EXPECT_EQ(payload(reread, 3128, "MNAM"), zstr("Radicle"));
  EXPECT_EQ(payload(reread, 3129, "DATA"), join({u32(3109), u32(3110), u32(3111), u32(3112), u32(3113), u32(3)}));
}
}  // namespace sec_test_actor_support_records

namespace sec_test_race_creation {
namespace {
constexpr auto k_race = fo4::Signature::from_string("RACE");
std::vector<std::byte> empty_plugin(std::uint32_t tes4_flags = 0) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 0, 0x800, 1.0f, tes4_flags, 131);
  return out.bytes;
}
const fo4::Subrecord* find_subrecord(const fo4::Record& record, std::string_view signature) {
  const auto wanted = fo4::Signature::from_string(signature);
  for (const auto& subrecord : record.subrecords) { if (subrecord.signature == wanted) return &subrecord; }
  return nullptr;
}
std::vector<std::string> signature_order(const fo4::Record& record) {
  std::vector<std::string> out;
  for (const auto& subrecord : record.subrecords) { out.push_back(subrecord.signature.to_string()); }
  return out;
}
// Constraint: the generated RACE rules up to, not including, NAM1; the marker run after it repeats MNAM and FNAM, which one rule list cannot name.
std::span<const fo4::schema::SubrecordAuthoringConstraint> rules_before_nam1() {
  const auto constraint = fo4::schema::record_authoring_constraint(k_race);
  EXPECT_TRUE(constraint.has_value());
  const auto all = fo4::schema::authoring_subrecords(*constraint);
  const auto nam1 = std::find_if(all.begin(), all.end(), [](const auto& rule) {
    return rule.signature == fo4::Signature::from_string("NAM1");
  });
  EXPECT_NE(nam1, all.end());
  return all.first(static_cast<std::size_t>(nam1 - all.begin()));
}
void append_markers(fo4::Plugin& plugin, const fo4::FormKey& key) {
  const std::pair<const char*, std::size_t> markers[] = {
      {"NAM1", 0}, {"MNAM", 0}, {"FNAM", 0}, {"NAM3", 0}, {"MNAM", 1}, {"FNAM", 1}};
  for (const auto& [signature, occurrence] : markers) {
    EXPECT_EQ(fo4::set_record_subrecord_bytes(plugin, key, fo4::Signature::from_string(signature), occurrence, {}), fo4::SubrecordBytesStatus::appended);
  }
}
fo4::RecordCreateResult create_race_with_markers(fo4::Plugin& plugin, std::string_view editor_id) {
  const auto created = fo4::create_record(plugin, k_race, editor_id, rules_before_nam1());
  if (created.status == fo4::RecordCreateStatus::created) append_markers(plugin, created.key);
  return created;
}
}  // namespace
TEST(RaceCreation, GenericCreateBuildsTheRequiredCurrentFormatSkeleton) {
  auto plugin = fo4::read_plugin(empty_plugin(), "RacePatch.esp");
  const auto created = fo4::create_record(plugin, k_race, "GardenRace", rules_before_nam1());
  ASSERT_EQ(created.status, fo4::RecordCreateStatus::created);
  const auto key = created.key;
  EXPECT_EQ(key, fo4::FormKey::parse("000800:RacePatch.esp"));
  EXPECT_EQ(plugin.header.next_form_id, 0x801u);
  fo4::schema::LocalizedString name;
  name.text = "Garden Race";
  EXPECT_EQ(fo4::set_record_full_name(plugin, key, name), fo4::RecordNameStatus::updated);
  append_markers(plugin, key);
  const auto description = fo4::schema::scalar_field_descriptor("RACE\\Description");
  ASSERT_TRUE(description.has_value());
  EXPECT_EQ(fo4::set_record_string(plugin, key, *description, 0, "Native RACE authoring"), fo4::ScalarMutationStatus::updated);
  const auto set = [&](const char* path, const char* value) {
    const auto field = fo4::schema::scalar_field_descriptor(path);
    ASSERT_TRUE(field.has_value()) << path;
    EXPECT_EQ(fo4::set_record_scalar(plugin, key, *field, 0, value), fo4::ScalarMutationStatus::updated) << path;
  };
  set("RACE\\MaleHeight", "1.05");
  set("RACE\\FemaleHeight", "0.98");
  set("RACE\\Flags", "1");
  set("RACE\\Flags2", "2");
  set("RACE\\Size", "1");
  set("RACE\\AccelerationRate", "2");
  set("RACE\\DecelerationRate", "1.5");
  set("RACE\\InjuredHealthPercent", "0.25");
  for (const auto& issue : fo4::schema::preflight_authoring_record(plugin, key)) {
    EXPECT_NE(issue.severity, fo4::schema::PreflightSeverity::error) << issue.path << ": " << issue.message;
  }
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "RacePatch.esp");
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(record->header.signature.to_string(), "RACE");
  EXPECT_EQ(signature_order(*record), (std::vector<std::string>{"EDID", "FULL", "DESC", "DATA", "VTCK", "PNAM", "UNAM", "NAM1", "MNAM",
                                      "FNAM", "NAM3", "MNAM", "FNAM"}));
  EXPECT_EQ(find_subrecord(*record, "DATA")->data.size(), 200u);
  EXPECT_EQ(find_subrecord(*record, "VTCK")->data.size(), 8u);
  EXPECT_EQ(find_subrecord(*record, "PNAM")->data.size(), 4u);
  EXPECT_EQ(find_subrecord(*record, "UNAM")->data.size(), 4u);
  const auto read = [&](const char* path) {
    const auto field = fo4::schema::scalar_field_descriptor(path);
    EXPECT_TRUE(field.has_value()) << path;
    return fo4::record_scalar_text(reread, *record, *field, 0).value_or("");
  };
  EXPECT_EQ(read("RACE\\Name"), "Garden Race");
  EXPECT_EQ(read("RACE\\Description"), "Native RACE authoring");
  EXPECT_FLOAT_EQ(std::stof(read("RACE\\MaleHeight")), 1.05f);
  EXPECT_FLOAT_EQ(std::stof(read("RACE\\FemaleHeight")), 0.98f);
  EXPECT_EQ(read("RACE\\Flags"), "1");
  EXPECT_EQ(read("RACE\\Flags2"), "2");
  EXPECT_EQ(read("RACE\\Size"), "1");
  EXPECT_FLOAT_EQ(std::stof(read("RACE\\AccelerationRate")), 2.0f);
  EXPECT_FLOAT_EQ(std::stof(read("RACE\\DecelerationRate")), 1.5f);
  EXPECT_FLOAT_EQ(std::stof(read("RACE\\InjuredHealthPercent")), 0.25f);
}
TEST(RaceCreation, PlainCreateRefusesBecauseTheMarkerRunHasNoDefault) {
  auto plugin = fo4::read_plugin(empty_plugin(), "RacePatch.esp");
  const auto original = fo4::test::original_bytes(plugin);
  const auto created = fo4::create_record(plugin, k_race, "PlainRace");
  EXPECT_EQ(created.status, fo4::RecordCreateStatus::no_default);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
  EXPECT_EQ(plugin.header.next_form_id, 0x800u);
}
TEST(RaceCreation, VoiceFormLinksSurviveWriteReloadAndCollection) {
  auto plugin = fo4::read_plugin(empty_plugin(), "RacePatch.esp");
  const auto male_voice = fo4::create_local_record(plugin, fo4::Signature::from_string("VTYP"));
  const auto female_voice = fo4::create_local_record(plugin, fo4::Signature::from_string("VTYP"));
  const auto race_key = create_race_with_markers(plugin, "VoiceRace").key;
  const auto male = fo4::schema::formlink_field_descriptor("RACE\\VoiceTypeMale");
  const auto female = fo4::schema::formlink_field_descriptor("RACE\\VoiceTypeFemale");
  ASSERT_TRUE(male.has_value());
  ASSERT_TRUE(female.has_value());
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, race_key, *male, male_voice), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, race_key, *female, female_voice), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "RacePatch.esp");
  const auto links = fo4::collect_form_links(reread);
  std::size_t voice_links = 0;
  for (const auto& link : links) {
    if (link.record != race_key || link.subrecord.to_string() != "VTCK") continue;
    if (link.key == male_voice || link.key == female_voice) ++voice_links;
  }
  EXPECT_EQ(voice_links, 2u);
}
TEST(RaceCreation, EmptyDescriptionStillHasTheRequiredDescSubrecord) {
  auto plugin = fo4::read_plugin(empty_plugin(), "RacePatch.esp");
  const auto key = create_race_with_markers(plugin, "").key;
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "RacePatch.esp");
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  const auto* desc = find_subrecord(*record, "DESC");
  ASSERT_NE(desc, nullptr);
  ASSERT_EQ(desc->data.size(), 1u);
  EXPECT_EQ(desc->data[0], std::byte{0});
}
TEST(RaceCreation, InlineTextStoresWindows1252AndUnencodableTextIsRefused) {
  auto plugin = fo4::read_plugin(empty_plugin(), "RacePatch.esp");
  const auto key = fo4::create_record(plugin, k_race, "", rules_before_nam1()).key;
  fo4::schema::LocalizedString name;
  name.text = fo4::stored_inline_text("Caf\xC3\xA9", "RACE FULL");
  ASSERT_EQ(fo4::set_record_full_name(plugin, key, name), fo4::RecordNameStatus::updated);
  append_markers(plugin, key);
  const auto description = fo4::schema::scalar_field_descriptor("RACE\\Description");
  ASSERT_TRUE(description.has_value());
  ASSERT_EQ(fo4::set_record_string(plugin, key, *description, 0, fo4::stored_inline_text("Caf\xC3\xA9", "RACE DESC")), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "RacePatch.esp");
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  const std::vector<std::byte> expected{
      std::byte{'C'}, std::byte{'a'}, std::byte{'f'}, std::byte{0xE9}, std::byte{0}};
  EXPECT_EQ(find_subrecord(*record, "FULL")->data, expected);
  EXPECT_EQ(find_subrecord(*record, "DESC")->data, expected);
  EXPECT_THROW(static_cast<void>(fo4::stored_inline_text("Smile \xF0\x9F\x98\x80", "RACE FULL")), fo4::FormIdError);
}
TEST(RaceCreation, LocalizedPluginRefusesBeforeAllocation) {
  auto plugin = fo4::read_plugin(empty_plugin(fo4::RecordFlags::localized), "Localized.esp");
  const auto original = fo4::test::original_bytes(plugin);
  const auto created = fo4::create_record(plugin, k_race, "", rules_before_nam1());
  EXPECT_EQ(created.status, fo4::RecordCreateStatus::no_default);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
  EXPECT_EQ(plugin.header.next_form_id, 0x800u);
}
}  // namespace sec_test_race_creation
