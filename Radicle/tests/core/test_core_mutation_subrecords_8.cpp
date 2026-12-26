#include "core_test_common.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/plugin/maintenance.hpp"
#include "fo4/schema/form_links.hpp"
#include <variant>
#include "fo4/checks/plugin_validation.hpp"
#include "fo4/plugin_core/xedit_conflict_priorities.hpp"
#include "fo4/plugin_core/conflict_graph.hpp"
namespace sec_test_pet_write {
namespace {
struct Spec {
  std::uint32_t form_id;
  std::uint32_t flags;
  std::optional<std::uint32_t> name_link;
};
std::vector<std::byte> make_plugin(std::initializer_list<Spec> records, std::uint32_t next_form_id) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(static_cast<std::uint32_t>(records.size()));
  hedr.u32(next_form_id);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "FLST", 0);
  for (const auto& spec : records) {
    const auto record = fo4::test::begin_record(out, "FLST", spec.flags, spec.form_id);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"Item\0", 5});
    if (spec.name_link) {
      fo4::test::ByteWriter link;
      link.u32(*spec.name_link);
      fo4::test::write_subrecord(out, "LNAM", link.bytes);
    }
    fo4::test::end_record(out, record);
  }
  fo4::test::end_group(out, group);
  return out.bytes;
}
fo4::FormKey key(std::uint32_t local) { return fo4::FormKey{fo4::PluginKey::from_filename("Pet.esp"), fo4::LocalFormId{local}}; }
std::optional<fo4::FormKey> link_target(const fo4::Plugin& plugin, const fo4::FormKey& record) {
  for (const auto& hit : fo4::collect_form_links(plugin)) {
    if (hit.record == record && hit.subrecord == fo4::Signature::from_string("LNAM")) return hit.key;
  }
  return std::nullopt;
}
std::vector<std::byte> words(std::initializer_list<std::uint32_t> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}
void add_record(fo4::test::ByteWriter& out,
                std::string_view signature,
                std::uint32_t form_id,
                const std::vector<std::pair<std::string, std::vector<std::byte>>>& subs) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, form_id);
  for (const auto& [name, data] : subs) fo4::test::write_subrecord(out, name, data);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
std::vector<std::byte> make_field_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x802);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  add_record(out, "FLST", 0x800, {{"LNAM", words({0x801})}, {"LNAM", words({0x802})}});
  fo4::test::ByteWriter floats;
  for (int i = 1; i <= 12; ++i) floats.f32(static_cast<float>(i));
  add_record(out, "REFR", 0x801, {{"XHLT", words({50})}, {"XWCN", words({3})}, {"XWCU", floats.bytes}});
  return out.bytes;
}
std::vector<std::byte> make_nested_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x802);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto cells = fo4::test::begin_group(out, "CELL", 0);
  const auto cell = fo4::test::begin_record(out, "CELL", 0, 0x800);
  fo4::test::end_record(out, cell);
  const std::string label{char(0), char(8), char(0), char(0)};
  const auto children = fo4::test::begin_group(out, label, 6);
  const auto refr = fo4::test::begin_record(out, "REFR", 0, 0x801);
  fo4::test::end_record(out, refr);
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, cells);
  return out.bytes;
}
std::optional<std::uint32_t> first_word(const fo4::Plugin& plugin, std::uint32_t local, std::string_view sig) {
  const auto* record = fo4::find_record(plugin, key(local));
  if (record == nullptr) return std::nullopt;
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() != sig || sub.data.size() < 4) continue;
    std::uint32_t value = 0;
    for (std::size_t i = 0; i < 4; ++i) value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(sub.data[i])) << (8 * i);
    return value;
  }
  return std::nullopt;
}
std::optional<std::size_t> sub_size(const fo4::Plugin& plugin, std::uint32_t local, std::string_view sig) {
  const auto* record = fo4::find_record(plugin, key(local));
  if (record == nullptr) return std::nullopt;
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() == sig) return sub.data.size();
  }
  return std::nullopt;
}
std::string read_field(const fo4::Plugin& plugin, std::uint32_t local, std::string_view path, std::size_t index) {
  std::string text;
  EXPECT_EQ(fo4::read_record_field(plugin, *fo4::find_record(plugin, key(local)), path, index, text), fo4::FieldStatus::ok);
  return text;
}
fo4::Plugin round_trip(const fo4::Plugin& plugin) { return fo4::read_plugin(fo4::write_plugin(plugin), "Pet.esp"); }
}  // namespace
TEST(PetWrite, CleanDeletedLeavesDeletedNonReferenceRecordsUntouched) {
  auto plugin = fo4::read_plugin(make_plugin({{0x800, 0x20, std::nullopt}, {0x801, 0, std::nullopt}}, 0x802), "Pet.esp");
  const auto result = fo4::clean_deleted_records(plugin);
  EXPECT_EQ(result.undeleted, 0u);
  EXPECT_EQ(result.not_reference, 1u);
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(plugin), "Pet.esp");
  const auto* deleted = fo4::find_record(reloaded, key(0x800));
  ASSERT_NE(deleted, nullptr);
  EXPECT_EQ(deleted->header.flags.value(), fo4::RecordFlags::deleted);
  EXPECT_EQ(fo4::find_record(reloaded, key(0x801))->header.flags.value(), 0u);
}
TEST(PetWrite, RenumberAllShiftsUpWithoutCollidingAndRepointsLinks) {
  auto plugin = fo4::read_plugin(make_plugin({{0x800, 0, 0x801}, {0x801, 0, std::nullopt}}, 0x802), "Pet.esp");
  const auto result = fo4::renumber_all_local_records(plugin, 0x801);
  EXPECT_EQ(result.status, fo4::RenumberAllStatus::renumbered);
  EXPECT_EQ(result.renumbered, 2u);
  EXPECT_EQ(fo4::find_record(plugin, key(0x800)), nullptr);
  ASSERT_NE(fo4::find_record(plugin, key(0x801)), nullptr);
  ASSERT_NE(fo4::find_record(plugin, key(0x802)), nullptr);
  EXPECT_EQ(link_target(plugin, key(0x801)), key(0x802));
}
TEST(PetWrite, RenumberAllShiftsDownAndLeavesSequentialPluginUnchanged) {
  auto plugin = fo4::read_plugin(make_plugin({{0x900, 0, std::nullopt}, {0x905, 0, 0x900}, {0x910, 0, 0x905}}, 0x911), "Pet.esp");
  EXPECT_EQ(fo4::renumber_all_local_records(plugin, 0x800).renumbered, 3u);
  EXPECT_NE(fo4::find_record(plugin, key(0x802)), nullptr);
  EXPECT_EQ(link_target(plugin, key(0x802)), key(0x801));
  EXPECT_EQ(link_target(plugin, key(0x801)), key(0x800));
  EXPECT_EQ(fo4::renumber_all_local_records(plugin, 0x800).status, fo4::RenumberAllStatus::unchanged);
}
TEST(PetWrite, RenumberAllRefusesARunThatLeavesTheLocalRangeWithoutChanges) {
  auto plugin = fo4::read_plugin(make_plugin({{0x800, 0, std::nullopt}, {0x801, 0, std::nullopt}}, 0x802), "Pet.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::renumber_all_local_records(plugin, 0x7FF).status, fo4::RenumberAllStatus::out_of_range);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(PetWrite, RenumberWithoutRepointKeepsLinksToTheOldKey) {
  auto plugin = fo4::read_plugin(make_plugin({{0x800, 0, std::nullopt}, {0x801, 0, 0x800}}, 0x802), "Pet.esp");
  EXPECT_EQ(fo4::renumber_local_record(plugin, key(0x800), fo4::LocalFormId{0x900}, false), fo4::RecordRenumberStatus::renumbered);
  EXPECT_EQ(link_target(plugin, key(0x801)), key(0x800));
}
TEST(PetWrite, RetargetRewritesOnlyTheNamedRecord) {
  auto plugin = fo4::read_plugin(make_plugin({{0x800, 0, std::nullopt}, {0x801, 0, 0x800}, {0x802, 0, 0x800}}, 0x803), "Pet.esp");
  fo4::assign_record_form_keys(plugin);
  EXPECT_EQ(fo4::rekey_record_form_links(plugin, key(0x801), key(0x800), key(0x802)), 1u);
  EXPECT_EQ(link_target(plugin, key(0x801)), key(0x802));
  EXPECT_EQ(link_target(plugin, key(0x802)), key(0x800));
}
TEST(PetWrite, FieldSchemaIsDerivedFromTheTablesAndAccessorsRefuseWrongKinds) {
  const auto rows = fo4::record_field_schema_rows(fo4::Signature::from_string("REFR"));
  const auto kind_of = [&](std::string_view path) -> std::optional<fo4::FieldKind> {
    for (const auto& row : rows) {
      if (row.path == path) return row.kind;
    }
    return std::nullopt;
  };
  EXPECT_EQ(kind_of("REFR\\HealthPercent"), fo4::FieldKind::scalar);
  EXPECT_EQ(kind_of("REFR\\WaterCurrentVelocities"), fo4::FieldKind::counted_array);
  auto plugin = fo4::read_plugin(make_plugin({{0x800, 0, std::nullopt}}, 0x801), "Pet.esp");
  EXPECT_EQ(fo4::write_record_field(plugin, key(0x800), "MISC\\Nope", 0, "1"), fo4::FieldStatus::unknown_path);
  EXPECT_EQ(fo4::write_record_field(plugin, key(0x999), "REFR\\HealthPercent", 0, "1"), fo4::FieldStatus::record_missing);
  EXPECT_EQ(fo4::write_record_field(plugin, key(0x800), "REFR\\HealthPercent", 0, "1"), fo4::FieldStatus::record_mismatch);
  EXPECT_EQ(fo4::write_record_field(plugin, key(0x800), "REFR\\WaterCurrentVelocities", 0, "1"),
            fo4::FieldStatus::record_mismatch);
  EXPECT_EQ(fo4::remove_record_list_element(plugin, key(0x800), "REFR\\HealthPercent", 0), fo4::FieldStatus::wrong_kind);
}
TEST(PetWrite, FieldWriteAndReadRoundTripThroughSaveAndReload) {
  auto plugin = fo4::read_plugin(make_field_plugin(), "Pet.esp");
  EXPECT_EQ(fo4::write_record_field(plugin, key(0x801), "REFR\\HealthPercent", 0, "75"), fo4::FieldStatus::ok);
  EXPECT_EQ(read_field(plugin, 0x801, "REFR\\HealthPercent", 0), "75");
  EXPECT_EQ(read_field(round_trip(plugin), 0x801, "REFR\\HealthPercent", 0), "75");
  EXPECT_EQ(read_field(plugin, 0x800, "FLST\\Items", 1), key(0x802).to_string());
  EXPECT_EQ(fo4::write_record_field(plugin, key(0x801), "REFR\\HealthPercent", 5, "75"), fo4::FieldStatus::occurrence_missing);
}
TEST(PetWrite, ListEditsOfALinkListAndACountedArrayKeepTheCounter) {
  auto plugin = fo4::read_plugin(make_field_plugin(), "Pet.esp");
  std::size_t size = 0;
  const auto target = key(0x801);
  ASSERT_EQ(fo4::record_list_size(plugin, key(0x800), "FLST\\Items", size), fo4::FieldStatus::ok);
  EXPECT_EQ(size, 2u);
  EXPECT_EQ(fo4::insert_record_list_element(plugin, key(0x800), "FLST\\Items", 1, &target), fo4::FieldStatus::ok);
  EXPECT_EQ(read_field(plugin, 0x800, "FLST\\Items", 1), target.to_string());
  EXPECT_EQ(fo4::remove_record_list_element(plugin, key(0x800), "FLST\\Items", 0), fo4::FieldStatus::ok);
  ASSERT_EQ(fo4::record_list_size(round_trip(plugin), key(0x800), "FLST\\Items", size), fo4::FieldStatus::ok);
  EXPECT_EQ(size, 2u);
  EXPECT_NE(fo4::insert_record_list_element(plugin, key(0x800), "FLST\\Items", 9, &target), fo4::FieldStatus::ok);
  const std::string_view path = "REFR\\WaterCurrentVelocities";
  ASSERT_EQ(fo4::record_list_size(plugin, key(0x801), path, size), fo4::FieldStatus::ok);
  EXPECT_EQ(size, 3u);
  EXPECT_EQ(fo4::insert_record_list_element(plugin, key(0x801), path, 1, nullptr), fo4::FieldStatus::ok);
  auto reread = round_trip(plugin);
  EXPECT_EQ(first_word(reread, 0x801, "XWCN"), 4u);
  EXPECT_EQ(sub_size(reread, 0x801, "XWCU"), 64u);
  ASSERT_EQ(fo4::record_list_size(reread, key(0x801), path, size), fo4::FieldStatus::ok);
  EXPECT_EQ(size, 4u);
  EXPECT_EQ(fo4::remove_record_list_element(plugin, key(0x801), path, 0), fo4::FieldStatus::ok);
  reread = round_trip(plugin);
  EXPECT_EQ(first_word(reread, 0x801, "XWCN"), 3u);
  EXPECT_EQ(sub_size(reread, 0x801, "XWCU"), 48u);
}
TEST(PetWrite, RenumberAllAndSingleRenumberHandleNestedCellChildren) {
  auto plugin = fo4::read_plugin(make_nested_plugin(), "Pet.esp");
  const auto result = fo4::renumber_all_local_records(plugin, 0x900);
  EXPECT_EQ(result.status, fo4::RenumberAllStatus::renumbered);
  EXPECT_EQ(result.renumbered, 2u);
  EXPECT_TRUE(result.blockers.empty());
  const auto reloaded = round_trip(plugin);
  EXPECT_NE(fo4::find_record(reloaded, key(0x900)), nullptr);
  EXPECT_NE(fo4::find_record(reloaded, key(0x901)), nullptr);
  EXPECT_EQ(fo4::find_record(reloaded, key(0x800)), nullptr);
  EXPECT_EQ(fo4::find_record(reloaded, key(0x801)), nullptr);
  EXPECT_EQ(fo4::renumber_local_record(plugin, key(0x901), fo4::LocalFormId{0x950}),
            fo4::RecordRenumberStatus::renumbered);
  EXPECT_NE(fo4::find_record(round_trip(plugin), key(0x950)), nullptr);
}
}  // namespace sec_test_pet_write
namespace sec_test_struct_edit {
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
fo4::Plugin plugin_with(std::string_view record, const Subs& subs, std::uint16_t form_version = 131) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, record, 0);
  const auto begin = fo4::test::begin_record(out, record, 0, 0x800, form_version);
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
TEST(StructEdit, ResetWritesTheSplineLayoutOfTheRecordFormVersion) {
  for (const auto& [version, size] : {std::pair{130, 32}, std::pair{131, 24}}) {
    auto plugin = plugin_with("REFR", {{"XBSD", Bytes(32, std::byte{1})}}, static_cast<std::uint16_t>(version));
    ASSERT_EQ(fo4::reset_record_struct(plugin, key(), sig("XBSD"), 0), fo4::StructEditStatus::updated) << version;
    EXPECT_EQ(data_of(plugin, "XBSD"), zeros(static_cast<std::size_t>(size))) << version;
  }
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
}  // namespace sec_test_struct_edit
namespace sec_test_repoint_references {
namespace {
std::vector<std::byte> make_plugin(std::string_view master,
                                   std::string_view signature,
                                   std::uint32_t form_id,
                                   std::optional<std::uint32_t> name_link = std::nullopt) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  if (!master.empty()) {
    std::vector<std::byte> master_name;
    master_name.reserve(master.size() + 1);
    for (const char ch : master) {
      master_name.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    }
    master_name.push_back(std::byte{0});
    fo4::test::write_subrecord(out, "MAST", master_name);
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, form_id);
  if (name_link.has_value()) {
    fo4::test::ByteWriter link;
    link.u32(*name_link);
    fo4::test::write_subrecord(out, "NAME", link.bytes);
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
const fo4::FormKey k_patch_record = fo4::FormKey::parse("000800:Patch.esp");
const fo4::FormKey k_moved_record = fo4::FormKey::parse("000900:Patch.esp");
fo4::FormKey reference_key() { return fo4::FormKey::parse("000801:Reference.esp"); }
fo4::Plugin make_patch() {
  return fo4::read_plugin(make_plugin({}, "WEAP", 0x000800), "Patch.esp");
}
fo4::Plugin make_reference() {
  return fo4::read_plugin(make_plugin("Patch.esp", "MISC", 0x01000801, 0x00000800),
                          "Reference.esp");
}
std::size_t links_to(const fo4::Plugin& plugin, const fo4::FormKey& key) {
  std::size_t found = 0;
  for (const auto& link : fo4::collect_form_links(plugin)) {
    if (link.key == key) ++found;
  }
  return found;
}
}  // namespace
TEST(ReferenceRepoint, RepointsReferencesToTheRenumberedRecord) {
  auto patch = make_patch();
  auto reference = make_reference();
  ASSERT_EQ(fo4::renumber_local_record(patch, k_patch_record, fo4::LocalFormId{0x900}),
            fo4::RecordRenumberStatus::renumbered);
  const auto before = fo4::write_plugin(reference);
  std::array<fo4::Plugin*, 2> order{&patch, &reference};
  const auto result = fo4::repoint_record_references(order, k_patch_record, k_moved_record);
  EXPECT_EQ(result.status, fo4::ReferenceRepointStatus::repointed);
  EXPECT_EQ(result.references, 1u);
  ASSERT_EQ(result.plugins.size(), 1u);
  EXPECT_EQ(result.plugins[0].filename(), "Reference.esp");
  EXPECT_EQ(links_to(reference, k_patch_record), 0u);
  const auto links = fo4::collect_form_links(reference);
  ASSERT_EQ(links.size(), 1u);
  EXPECT_EQ(links[0].record, reference_key());
  EXPECT_EQ(links[0].key, k_moved_record);
  EXPECT_EQ(links[0].raw.value(), 0x00000900u);
  EXPECT_NE(fo4::write_plugin(reference), before);
  const std::array<const fo4::Plugin*, 2> const_order{&patch, &reference};
  const auto graph = fo4::ConflictGraph::build(const_order);
  ASSERT_EQ(graph.referenced_by(k_moved_record).size(), 1u);
  EXPECT_EQ(graph.referenced_by(k_moved_record)[0].source, reference_key());
  EXPECT_TRUE(graph.referenced_by(k_patch_record).empty());
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(reference), "Reference.esp");
  EXPECT_EQ(links_to(reloaded, k_moved_record), 1u);
  EXPECT_EQ(links_to(reloaded, k_patch_record), 0u);
}
TEST(ReferenceRepoint, LeavesPluginsWithoutReferencesUntouched) {
  auto patch = make_patch();
  auto reference = make_reference();
  ASSERT_EQ(fo4::renumber_local_record(patch, k_patch_record, fo4::LocalFormId{0x900}),
            fo4::RecordRenumberStatus::renumbered);
  const auto before = fo4::write_plugin(reference);
  std::array<fo4::Plugin*, 2> order{&patch, &reference};
  const auto result = fo4::repoint_record_references(
      order, fo4::FormKey::parse("000900:Other.esp"), fo4::FormKey::parse("000901:Other.esp"));
  EXPECT_EQ(result.status, fo4::ReferenceRepointStatus::no_references);
  EXPECT_EQ(result.references, 0u);
  EXPECT_TRUE(result.plugins.empty());
  EXPECT_EQ(fo4::write_plugin(reference), before);
  EXPECT_EQ(links_to(reference, k_patch_record), 1u);
}
TEST(ReferenceRepoint, RefusesKeysOwnedByDifferentPlugins) {
  auto patch = make_patch();
  auto reference = make_reference();
  const auto before = fo4::write_plugin(reference);
  std::array<fo4::Plugin*, 2> order{&patch, &reference};
  const auto result = fo4::repoint_record_references(
      order, k_patch_record, fo4::FormKey::parse("000900:Other.esp"));
  EXPECT_EQ(result.status, fo4::ReferenceRepointStatus::mismatched_owners);
  EXPECT_EQ(result.references, 0u);
  EXPECT_TRUE(result.plugins.empty());
  EXPECT_EQ(fo4::write_plugin(reference), before);
  EXPECT_EQ(links_to(reference, k_patch_record), 1u);
}
TEST(ReferenceRepoint, RepointsEveryReferencingPluginOfTheOrder) {
  auto patch = make_patch();
  auto first = make_reference();
  auto second = fo4::read_plugin(make_plugin("Patch.esp", "MISC", 0x01000802, 0x00000800),
                                 "Second.esp");
  ASSERT_EQ(fo4::renumber_local_record(patch, k_patch_record, fo4::LocalFormId{0x900}),
            fo4::RecordRenumberStatus::renumbered);
  std::array<fo4::Plugin*, 3> order{&patch, &first, &second};
  const auto result = fo4::repoint_record_references(order, k_patch_record, k_moved_record);
  EXPECT_EQ(result.status, fo4::ReferenceRepointStatus::repointed);
  EXPECT_EQ(result.references, 2u);
  ASSERT_EQ(result.plugins.size(), 2u);
  EXPECT_EQ(result.plugins[0].filename(), "Reference.esp");
  EXPECT_EQ(result.plugins[1].filename(), "Second.esp");
  EXPECT_EQ(links_to(first, k_moved_record), 1u);
  EXPECT_EQ(links_to(second, k_moved_record), 1u);
  EXPECT_EQ(links_to(first, k_patch_record), 0u);
  EXPECT_EQ(links_to(second, k_patch_record), 0u);
}
}  // namespace sec_test_repoint_references
