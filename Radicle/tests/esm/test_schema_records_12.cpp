#include "esm_test_helpers.hpp"
#include "esm_record_schema_fixture.hpp"
#include "fo4/core/flags.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/forms/ui_records.hpp"
#include "fo4/schema/form_links.hpp"

namespace sec_test_wp9_prps_rows {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter;
namespace {
constexpr std::uint32_t k_retarget_raw = 0x01000A20;
Bytes prps_payload(std::initializer_list<std::pair<std::uint32_t, float>> entries) {
  ByteWriter out;
  for (const auto& [actor_value, value] : entries) {
    out.u32(actor_value);
    out.f32(value);
  }
  return out.bytes;
}
ByteWriter make_plugin() {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 4, 0x900, 1.0f, 0);
  const auto acti_group = fo4::test::begin_group(out, "ACTI", 0);
  const auto acti = fo4::test::begin_record(out, "ACTI", 0, 0x02000A01);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Radicle\0", 8});
  fo4::test::write_subrecord(out, "PRPS", prps_payload({{0x00000A10u, 1.5f}, {0x00000A11u, 2.5f}}));
  fo4::test::end_record(out, acti);
  fo4::test::end_group(out, acti_group);
  return out;
}
Bytes subrecord_data(const fo4::Plugin& plugin, std::string_view key, std::string_view subrecord) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return {};
  }
  for (const auto& sub : record->subrecords) { if (sub.signature.to_string() == subrecord) return sub.data; }
  ADD_FAILURE() << subrecord;
  return {};
}
std::uint32_t u32_at(const Bytes& data, std::size_t offset) {
  std::uint32_t value{};
  std::memcpy(&value, data.data() + offset, sizeof value);
  return value;
}
float f32_at(const Bytes& data, std::size_t offset) {
  float value{};
  std::memcpy(&value, data.data() + offset, sizeof value);
  return value;
}
fo4::schema::FormLinkFieldDescriptor formlink_row(std::string_view record, std::string_view path) {
  const auto field = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string(record), path);
  EXPECT_TRUE(field.has_value()) << path;
  return field.value_or(fo4::schema::FormLinkFieldDescriptor{});
}
fo4::schema::ScalarFieldDescriptor scalar(std::string_view record, std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string(record), path);
  EXPECT_TRUE(field.has_value()) << path;
  return field.value_or(fo4::schema::ScalarFieldDescriptor{});
}
}  // namespace
TEST(WP9PrpsRows, NewRowsMatchXEditShapeOnEveryPropertyRecord) {
  for (const auto* record : {"ACTI", "CLAS", "CONT", "FLOR", "FURN", "LIGH", "MSTT", "NPC_", "RACE", "STAT", "TERM"}) {
    SCOPED_TRACE(record);
    const std::string prefix = std::string(record) + "\\";
    const auto link = formlink_row(record, prefix + "PropertyActorValue");
    EXPECT_EQ(link.subrecord, fo4::Signature::from_string("PRPS"));
    EXPECT_EQ(link.offset, 0u);
    EXPECT_TRUE(link.nullable);
    EXPECT_EQ(link.address.stride, 8u);
    const auto value = scalar(record, prefix + "PropertyValue");
    EXPECT_EQ(value.scalar.subrecord, fo4::Signature::from_string("PRPS"));
    EXPECT_EQ(value.scalar.storage, fo4::schema::ScalarStorage::f32);
    EXPECT_EQ(value.scalar.offset, 4u);
    EXPECT_EQ(value.scalar.address.stride, 8u);
  }
}
TEST(WP9PrpsRows, ReadsLinkAndValueOfBothEntries) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto payload = subrecord_data(plugin, "000A01:Patch.esp", "PRPS");
  ASSERT_EQ(payload.size(), 16u);
  EXPECT_EQ(u32_at(payload, 0), 0x00000A10u);
  EXPECT_FLOAT_EQ(f32_at(payload, 4), 1.5f);
  EXPECT_EQ(u32_at(payload, 8), 0x00000A11u);
  EXPECT_FLOAT_EQ(f32_at(payload, 12), 2.5f);
  std::vector<std::size_t> offsets;
  std::vector<std::uint32_t> raws;
  for (const auto& hit : fo4::collect_form_links(plugin)) {
    if (hit.subrecord.to_string() != "PRPS") continue;
    offsets.push_back(hit.offset);
    raws.push_back(hit.raw.value());
  }
  const std::vector<std::size_t> expected_offsets{0, 8};
  const std::vector<std::uint32_t> expected_raws{0x00000A10u, 0x00000A11u};
  EXPECT_EQ(offsets, expected_offsets);
  EXPECT_EQ(raws, expected_raws);
}
TEST(WP9PrpsRows, WritesValueByIndexAndKeepsTheOtherEntry) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000A01:Patch.esp");
  const auto value_row = scalar("ACTI", "ACTI\\PropertyValue");
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, value_row, 1, "9"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto payload = subrecord_data(reread, "000A01:Patch.esp", "PRPS");
  ASSERT_EQ(payload.size(), 16u);
  EXPECT_EQ(u32_at(payload, 0), 0x00000A10u);
  EXPECT_FLOAT_EQ(f32_at(payload, 4), 1.5f);
  EXPECT_EQ(u32_at(payload, 8), 0x00000A11u);
  EXPECT_FLOAT_EQ(f32_at(payload, 12), 9.0f);
}
TEST(WP9PrpsRows, RetargetsLinkByIndexAndRefusesAnAppend) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000A01:Patch.esp");
  const auto link_row = formlink_row("ACTI", "ACTI\\PropertyActorValue");
  const auto target = fo4::FormKey::parse("000A20:Objects.esp");
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, link_row, 2, target), fo4::FormLinkFieldMutationStatus::subrecord_missing);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, link_row, 1, target), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto payload = subrecord_data(reread, "000A01:Patch.esp", "PRPS");
  ASSERT_EQ(payload.size(), 16u);
  EXPECT_EQ(u32_at(payload, 0), 0x00000A10u);
  EXPECT_EQ(u32_at(payload, 8), k_retarget_raw);
  EXPECT_FLOAT_EQ(f32_at(payload, 12), 2.5f);
}
TEST(WP9PrpsRows, ActorValueAllowsNullOnAnEntry) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000A01:Patch.esp");
  const auto link_row = formlink_row("ACTI", "ACTI\\PropertyActorValue");
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, link_row, 0, fo4::FormKey{}), fo4::FormLinkFieldMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto payload = subrecord_data(reread, "000A01:Patch.esp", "PRPS");
  ASSERT_EQ(payload.size(), 16u);
  EXPECT_EQ(u32_at(payload, 0), 0u);
  EXPECT_EQ(u32_at(payload, 8), 0x00000A11u);
  EXPECT_FLOAT_EQ(f32_at(payload, 4), 1.5f);
}
}  // namespace sec_test_wp9_prps_rows

namespace sec_test_extension_light_kinds {
namespace {
void write_header(fo4::test::ByteWriter& out, std::initializer_list<std::string_view> masters) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto master : masters) {
    std::vector<std::byte> name;
    name.reserve(master.size() + 1);
    for (const char ch : master) {
      name.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    }
    name.push_back(std::byte{0});
    fo4::test::write_subrecord(out, "MAST", name);
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
}
std::vector<std::byte> header_bytes(std::initializer_list<std::string_view> masters) {
  fo4::test::ByteWriter out;
  write_header(out, masters);
  return out.bytes;
}
std::size_t begin_group_raw(fo4::test::ByteWriter& out, std::uint32_t label, fo4::GroupType type) {
  const auto offset = out.size();
  out.sig("GRUP");
  out.u32(0);
  out.u32(label);
  out.i32(static_cast<std::int32_t>(type));
  out.u16(0);
  out.u16(0);
  out.u16(0);
  out.u16(0);
  return offset;
}
void end_group_raw(fo4::test::ByteWriter& out, std::size_t offset) { out.patch_u32(offset + 4, static_cast<std::uint32_t>(out.size() - offset)); }
void write_cell(fo4::test::ByteWriter& out, std::uint32_t raw) {
  const auto cell = fo4::test::begin_record(out, "CELL", 0, raw);
  const std::vector<std::byte> data{std::byte{1}, std::byte{0}};
  fo4::test::write_subrecord(out, "DATA", data);
  fo4::test::end_record(out, cell);
}
void write_reference(fo4::test::ByteWriter& out, std::uint32_t raw, std::uint32_t base_raw) {
  const auto refr = fo4::test::begin_record(out, "REFR", 0, raw);
  fo4::test::ByteWriter name;
  name.u32(base_raw);
  fo4::test::write_subrecord(out, "NAME", name.bytes);
  fo4::test::ByteWriter data;
  for (int index = 0; index < 6; ++index) { data.f32(10.0f + static_cast<float>(index)); }
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, refr);
}
std::vector<std::byte> source_owning_its_reference() {
  fo4::test::ByteWriter out;
  write_header(out, {"Base.esm"});
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto block = begin_group_raw(out, 0, fo4::GroupType::interior_cell_block);
  const auto subblock = begin_group_raw(out, 0, fo4::GroupType::interior_cell_subblock);
  write_cell(out, 0x00000800u);
  const auto children = begin_group_raw(out, 0x00000800u, fo4::GroupType::cell_children);
  const auto temporary = begin_group_raw(out, 0x00000800u, fo4::GroupType::cell_temporary_children);
  write_reference(out, 0x01000801u, 0x00000802u);
  end_group_raw(out, temporary);
  end_group_raw(out, children);
  end_group_raw(out, subblock);
  end_group_raw(out, block);
  fo4::test::end_group(out, top);
  return out.bytes;
}
fo4::Group top_group(std::string_view signature) {
  fo4::Group group;
  group.header.group_type = static_cast<std::int32_t>(fo4::GroupType::top);
  const auto sig = fo4::Signature::from_string(signature).bytes();
  for (std::size_t i = 0; i < sig.size(); ++i) {
    group.header.label[i] = std::byte{static_cast<std::uint8_t>(sig[i])};
  }
  return group;
}
fo4::Record record(std::string_view signature, std::uint32_t form_id) {
  fo4::Record value;
  value.header.signature = fo4::Signature::from_string(signature);
  value.header.form_id = fo4::RawFormId{form_id};
  value.header.form_version = 131;
  return value;
}
}  // namespace
TEST(ExtensionLightKinds, OwnerEqualToEslSourceIsLightMaster) {
  const auto source = fo4::read_plugin(source_owning_its_reference(), "Source.esl");
  auto target = fo4::read_plugin(header_bytes({"Other.esm"}), "Patch.esp");
  const auto reference = fo4::FormKey::parse("000801:Source.esl");
  EXPECT_EQ(fo4::forms::copy_placed_reference_as_override(target, source, reference), fo4::forms::PlacedReferenceCopyStatus::inserted);
  const auto& masters = target.header.masters;
  const auto source_master = std::find_if(masters.begin(), masters.end(), [](const auto& master) {
    return master.key == fo4::PluginKey::from_filename("Source.esl");
  });
  ASSERT_NE(source_master, masters.end());
  EXPECT_EQ(source_master->kind, fo4::PluginKind::light);
}
TEST(ExtensionLightKinds, DirtyEslAndEsmWithoutMasterFlagRebuildOnam) {
  for (const auto* name : {"Patch.esl", "Patch.esm"}) {
    SCOPED_TRACE(name);
    auto plugin = fo4::read_plugin(header_bytes({"Base.esm"}), name);
    ASSERT_FALSE(plugin.header.tes4_flags.is_master());
    auto dialogue = top_group("DIAL");
    dialogue.children.emplace_back(record("DIAL", 0x00000222u));
    plugin.groups.push_back(std::move(dialogue));
    plugin.original_range.clear();
    const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), name);
    ASSERT_EQ(reread.header.overrides.size(), 1u);
    EXPECT_EQ(reread.header.overrides[0], fo4::RawFormId{0x00000222u});
  }
}
TEST(ExtensionLightKinds, EsmExtensionWithoutMasterFlagIsMaster) {
  EXPECT_TRUE(fo4::is_master_plugin(fo4::RecordFlags{}, fo4::PluginKey::from_filename("Patch.esm")));
  EXPECT_TRUE(fo4::is_master_plugin(fo4::RecordFlags{}, fo4::PluginKey::from_filename("Patch.ESM")));
  EXPECT_EQ(fo4::classify_plugin_kind(fo4::RecordFlags{}, fo4::PluginKey::from_filename("Patch.esm")), fo4::PluginKind::full);
  EXPECT_FALSE(fo4::is_master_plugin(fo4::RecordFlags{}, fo4::PluginKey::from_filename("Patch.esp")));
}
TEST(ExtensionLightKinds, EslExtensionWithoutFlagRejectsRemovingLastMasterWithLowIds) {
  auto plugin = fo4::read_plugin(header_bytes({"Base.esm"}), "Patch.esl");
  ASSERT_FALSE(plugin.header.tes4_flags.is_small_file());
  auto dialogue = top_group("DIAL");
  dialogue.children.emplace_back(record("DIAL", 0x01000222u));
  plugin.groups.push_back(std::move(dialogue));
  EXPECT_THROW(fo4::remap_plugin_masters(std::move(plugin), std::vector<fo4::MasterDescriptor>{}), fo4::FormIdError);
}
}  // namespace sec_test_extension_light_kinds

namespace sec_test_object_base_model_info {
using namespace object_base_fixture;
TEST(ObjectBaseRecordsSynthetic, ModelInfoRowsDecodeEveryTextureAndMaterialEntry) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto door_key = fo4::FormKey::parse("000803:Patch.esp");
  const auto cont_key = fo4::FormKey::parse("000802:Patch.esp");
  const auto* door = fo4::find_record(plugin, door_key);
  const auto* cont = fo4::find_record(plugin, cont_key);
  ASSERT_NE(door, nullptr);
  ASSERT_NE(cont, nullptr);
  EXPECT_EQ(decoded_slots(*door, "DOOR\\ModelInfoTextureFileHash"), model_values({k_door_textures[0].file_hash, k_door_textures[1].file_hash}));
  EXPECT_EQ(decoded_slots(*door, "DOOR\\ModelInfoTextureExtension"),
            model_values({four_cc(k_door_textures[0].extension), four_cc(k_door_textures[1].extension)}));
  EXPECT_EQ(decoded_slots(*door, "DOOR\\ModelInfoTextureFolderHash"), model_values({k_door_textures[0].folder_hash, k_door_textures[1].folder_hash}));
  EXPECT_EQ(decoded_slots(*door, "DOOR\\ModelInfoAddonNode"), model_values({k_door_addon_nodes[0]}));
  EXPECT_TRUE(decoded_slots(*door, "DOOR\\ModelInfoMaterialFileHash").empty());
  EXPECT_EQ(fo4::record_field_count(plugin, door_key, "DOOR\\ModelInfoTextureFileHash"), 2u);
  EXPECT_EQ(fo4::record_field_count(plugin, door_key, "DOOR\\ModelInfoAddonNode"), 1u);
  EXPECT_EQ(fo4::record_field_count(plugin, door_key, "DOOR\\ModelInfoMaterialFileHash"), 0u);
  EXPECT_EQ(decoded_slots(*cont, "CONT\\ModelInfoTextureFileHash"), model_values({k_cont_textures[0].file_hash, k_cont_textures[1].file_hash}));
  EXPECT_EQ(decoded_slots(*cont, "CONT\\ModelInfoTextureExtension"),
            model_values({four_cc(k_cont_textures[0].extension), four_cc(k_cont_textures[1].extension)}));
  EXPECT_EQ(decoded_slots(*cont, "CONT\\ModelInfoTextureFolderHash"), model_values({k_cont_textures[0].folder_hash, k_cont_textures[1].folder_hash}));
  EXPECT_EQ(decoded_slots(*cont, "CONT\\ModelInfoMaterialFileHash"), model_values({k_cont_materials[0].file_hash}));
  EXPECT_EQ(decoded_slots(*cont, "CONT\\ModelInfoMaterialExtension"), model_values({four_cc(k_cont_materials[0].extension)}));
  EXPECT_TRUE(decoded_slots(*cont, "CONT\\ModelInfoAddonNode").empty());
  EXPECT_EQ(fo4::record_field_count(plugin, cont_key, "CONT\\ModelInfoTextureFileHash"), 2u);
  EXPECT_EQ(fo4::record_field_count(plugin, cont_key, "CONT\\ModelInfoMaterialFileHash"), 1u);
  EXPECT_EQ(fo4::record_field_count(plugin, cont_key, "CONT\\ModelInfoAddonNode"), 0u);
  const auto extension = fo4::schema::scalar_field_descriptor( fo4::Signature::from_string("CONT"), "CONT\\ModelInfoMaterialExtension");
  ASSERT_TRUE(extension.has_value());
  const auto* modt = object_base_fixture::find_subrecord(*cont, fo4::Signature::from_string("MODT"));
  ASSERT_NE(modt, nullptr);
  const auto slots = fo4::schema::resolve_field_slots( *cont, fo4::schema::scalar_field_shape(extension->scalar), extension->scalar.address);
  ASSERT_EQ(slots.slots.size(), 1u);
  const auto bytes = fo4::schema::scalar_slot_bytes(modt->data, slots.slots[0], extension->scalar);
  EXPECT_EQ(Bytes(bytes.begin(), bytes.end()), (Bytes{std::byte{'b'}, std::byte{'g'}, std::byte{'s'}, std::byte{'m'}}));
  expect_no_model_info_issue(*door);
  expect_no_model_info_issue(*cont);
  for (const auto& issue : fo4::schema::preflight_authoring_record(plugin, door_key)) { EXPECT_NE(issue.code, "subrecord_order_invalid") << issue.path; }
}
TEST(ObjectBaseRecordsSynthetic, ModelInfoTextureWriteRoundTripsByteExact) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto key = fo4::FormKey::parse("000803:Patch.esp");
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("DOOR"), "DOOR\\ModelInfoTextureFileHash");
  ASSERT_TRUE(field.has_value());
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *field, 1, "3735928559"), fo4::ScalarMutationStatus::updated);
  const auto array = fo4::schema::counted_array_descriptor(fo4::Signature::from_string("DOOR"), "DOOR\\ModelInfoTextures");
  ASSERT_TRUE(array.has_value());
// Constraint: Regression: MODT is a three-segment dynamic-header array. Inserting a blank
  // texture must move the addon-node and material segments and bump the shared
  // header count, and removing it must restore the record byte for byte.
  const auto before_array_edit = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::insert_record_counted_element(plugin, key, *array, 0), fo4::CountedArrayMutationStatus::updated);
  EXPECT_EQ(fo4::remove_record_counted_element(plugin, key, *array, 0), fo4::CountedArrayMutationStatus::updated);
  EXPECT_EQ(fo4::write_plugin(plugin), before_array_edit);
  const auto* door = fo4::find_record(plugin, key);
  ASSERT_NE(door, nullptr);
  expect_no_model_info_issue(*door);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* saved = fo4::find_record(reread, key);
  ASSERT_NE(saved, nullptr);
  const auto* modt = object_base_fixture::find_subrecord(*saved, fo4::Signature::from_string("MODT"));
  ASSERT_NE(modt, nullptr);
  const std::vector<ModelTexture> expected{k_door_textures[0], {3735928559u, k_door_textures[1].extension, k_door_textures[1].folder_hash}};
  EXPECT_EQ(modt->data, modt_data(expected, {k_door_addon_nodes[0]}, {}, 1));
  EXPECT_EQ(decoded_slots(*saved, "DOOR\\ModelInfoTextureFileHash"), (std::vector<std::string>{std::to_string(k_door_textures[0].file_hash), "3735928559"}));
}
TEST(ObjectBaseRecordsSynthetic, ModelInfoPayloadsOutsideTheModelledArmAreAbsent) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("DOOR"), "DOOR\\ModelInfoTextureFileHash");
  ASSERT_TRUE(field.has_value());
  const auto door_record = [](const Bytes& modt) {
    return std::vector<Sub>{{"EDID", zstr("RadicleDoor")}, {"OBND", zeros(12)}, {"MODL", zstr("Door.nif")}, {"MODT", modt}};
  };
  const auto assert_absent = [&](const std::vector<Sub>& subs, std::uint16_t form_version) {
    auto plugin = template_record_plugin("DOOR", 0x813, subs, form_version);
    const auto key = fo4::FormKey::parse("000813:Patch.esp");
    const auto* record = only_record(plugin, "DOOR");
    ASSERT_NE(record, nullptr);
    EXPECT_TRUE(decoded_slots(*record, "DOOR\\ModelInfoTextureFileHash").empty());
    EXPECT_TRUE(decoded_slots(*record, "DOOR\\ModelInfoMaterialFileHash").empty());
    EXPECT_EQ(fo4::record_field_count(plugin, key, "DOOR\\ModelInfoAddonNode"), 0u);
    EXPECT_EQ(fo4::set_record_scalar(plugin, key, *field, 0, "7"), fo4::ScalarMutationStatus::subrecord_missing);
    expect_no_model_info_issue(*record);
  };
  ByteWriter short_header;
  short_header.u32(4);
  short_header.u32(2);
  assert_absent(door_record(short_header.bytes), 131);
  ByteWriter overrun;
  overrun.bytes = modt_data({k_door_textures[0]}, {}, {}, 1);
  overrun.patch_u32(4, 2);
  assert_absent(door_record(overrun.bytes), 131);
  ByteWriter wide_header;
  wide_header.u32(9);
  for (std::size_t index = 0; index < 9u; ++index) { wide_header.u32(0); }
  assert_absent(door_record(wide_header.bytes), 131);
  assert_absent(door_record(modt_data({k_door_textures[0], k_door_textures[1]}, {}, {}, 1)), 39);
}
TEST(ObjectBaseRecordsSynthetic, ArmorAndBodyPartModelInfoReadsEachModelFromItsOwnSubrecord) {
  struct Model {
    std::string_view record;
    std::string_view subrecord;
    std::string_view path;
  };
  const Model models[] = {{"ARMA", "MO2T", "ARMA\\BipedMaleModelInfo"}, {"ARMA", "MO3T", "ARMA\\BipedFemaleModelInfo"},
                          {"ARMA", "MO4T", "ARMA\\FirstPersonMaleModelInfo"}, {"ARMA", "MO5T", "ARMA\\FirstPersonFemaleModelInfo"},
                          {"ARMO", "MO2T", "ARMO\\MaleWorldModelInfo"}, {"ARMO", "MO4T", "ARMO\\FemaleWorldModelInfo"}, {"BPTD", "MODT", "BPTD\\ModelInfo"}};
  for (const std::string_view signature : {"ARMA", "ARMO", "BPTD"}) {
    std::vector<Sub> subs{{"EDID", zstr("RadicleModels")}};
    std::uint32_t seed = 100;
    for (const auto& model : models) {
      if (model.record != signature) continue;
      subs.push_back({model.subrecord, modt_data({{seed, "dds", seed + 1}}, {seed + 2}, {{seed + 3, "bgsm", seed + 4}}, 1)});
      seed += 10;
    }
    const auto plugin = template_record_plugin(signature, 0x814, subs);
    const auto* record = only_record(plugin, signature);
    ASSERT_NE(record, nullptr);
    seed = 100;
    for (const auto& model : models) {
      if (model.record != signature) continue;
      const std::string path(model.path);
      EXPECT_EQ(decoded_slots(*record, path + "TextureFileHash"), model_values({seed}));
      EXPECT_EQ(decoded_slots(*record, path + "TextureFolderHash"), model_values({seed + 1}));
      EXPECT_EQ(decoded_slots(*record, path + "AddonNode"), model_values({seed + 2}));
      EXPECT_EQ(decoded_slots(*record, path + "MaterialFileHash"), model_values({seed + 3}));
      EXPECT_EQ(decoded_slots(*record, path + "MaterialFolderHash"), model_values({seed + 4}));
      seed += 10;
    }
  }
}
}  // namespace sec_test_object_base_model_info

namespace sec_test_terminal_entries {
using fo4::test::esm::u16_bytes; using fo4::test::esm::u32_bytes; using fo4::test::esm::Bytes;
namespace {
using fo4::test::scope::Body;
using fo4::test::scope::ctda_bytes;
using fo4::test::scope::zstring;
fo4::FormKey term_key() { return fo4::FormKey::parse("000800:Cond.esp"); }
fo4::Plugin reparse(const fo4::Plugin& plugin) { return fo4::read_plugin(fo4::write_plugin(plugin), "Cond.esp"); }
std::vector<std::string> signatures(const fo4::Plugin& plugin) {
  std::vector<std::string> out;
  for (const auto& subrecord : fo4::find_record(plugin, term_key())->subrecords) { out.push_back(subrecord.signature.to_string()); }
  return out;
}
std::vector<Bytes> payloads(const fo4::Plugin& plugin, std::string_view signature) {
  std::vector<Bytes> out;
  for (const auto& subrecord : fo4::find_record(plugin, term_key())->subrecords) {
    if (subrecord.signature.to_string() == signature) out.push_back(subrecord.data);
  }
  return out;
}
fo4::schema::LocalizedString text(std::string value) {
  fo4::schema::LocalizedString out;
  out.text = std::move(value);
  return out;
}
Body old_terminal() {
  return {{"OBND", Bytes(12)}, {"NAM0", zstring("Old header")}, {"FULL", zstring("Desk")}, {"FNAM", u16_bytes(0)}, {"BSIZ", u32_bytes(2)},
          {"BTXT", zstring("First")}, {"CTDA", ctda_bytes(1)}, {"BTXT", zstring("Second")}, {"CTDA", ctda_bytes(2)}, {"CIS1", zstring("p")},
          {"ISIZ", u32_bytes(1)}, {"ITXT", zstring("Read log")}, {"RNAM", zstring("Reading")}, {"ANAM", Bytes{std::byte{8}}}, {"ITID", u16_bytes(1)},
          {"UNAM", zstring("Log text")}, {"CTDA", ctda_bytes(3)}};
}
}  // namespace
// Invariant: this test must fail when an entry's conditions do not move with it, when NAM0 or WNAM land out of order, or when a menu item loses a member.
TEST(TerminalEntries, RewritesTextsAndMenuItemsAndMovesConditionsWithTheirEntries) {
  auto plugin = fo4::test::scope::make_plugin("TERM", old_terminal());
  fo4::forms::TerminalEntries entries;
  entries.header = text("New header");
  entries.welcome = text("Welcome");
  entries.body = {{text("Second, now first"), 1}, {text("Brand new"), std::nullopt}};
  fo4::forms::TerminalMenuEntry kept;
  kept.text = text("Read log");
  kept.response = text("Reading");
  kept.display = text("Log text");
  kept.type = 8;
  kept.id = 1;
  kept.from = 0;
  kept.image = "Terminals\\Stale.dds";
  kept.submenu = fo4::FormKey::parse("000801:Cond.esp");
  fo4::forms::TerminalMenuEntry submenu;
  submenu.text = text("More");
  submenu.type = 4;
  submenu.id = 2;
  submenu.image = "Terminals\\Logo.dds";
  submenu.submenu = fo4::FormKey::parse("000801:Cond.esp");
  entries.items = {submenu, kept};
  ASSERT_EQ(fo4::forms::set_terminal_entries(plugin, term_key(), entries), fo4::forms::TerminalEntriesWrite::written);
  const auto after = reparse(plugin);
  EXPECT_EQ(signatures(after), (std::vector<std::string>{
                                   "EDID", "OBND", "NAM0", "WNAM", "FULL", "FNAM", "BSIZ", "BTXT", "CTDA", "CIS1", "BTXT",
                                   "ISIZ", "ITXT", "ANAM", "ITID", "TNAM", "ITXT", "RNAM", "ANAM", "ITID", "UNAM", "CTDA"}));
  EXPECT_EQ(payloads(after, "CTDA"), (std::vector<Bytes>{ctda_bytes(2), ctda_bytes(3)}));
  EXPECT_EQ(payloads(after, "BSIZ").at(0), u32_bytes(2));
  EXPECT_EQ(payloads(after, "ISIZ").at(0), u32_bytes(2));
  EXPECT_EQ(payloads(after, "TNAM").at(0), u32_bytes(0x801));
  EXPECT_EQ(payloads(after, "ITID"), (std::vector<Bytes>{u16_bytes(2), u16_bytes(1)}));
  const auto info = fo4::forms::decode_terminal_info(after, *fo4::find_record(after, term_key()));
  ASSERT_EQ(info.body_texts.size(), 2u);
  EXPECT_EQ(info.body_texts[0].condition_count, 1u);
  EXPECT_EQ(info.body_texts[1].condition_count, 0u);
  ASSERT_EQ(info.menu_items.size(), 2u);
  EXPECT_EQ(info.menu_items[0].submenu, fo4::FormKey::parse("000801:Cond.esp"));
  EXPECT_EQ(info.menu_items[1].condition_count, 1u);
}
TEST(TerminalEntries, AnImageItemWritesItsImageOnly) {
  auto plugin = fo4::test::scope::make_plugin("TERM", old_terminal());
  fo4::forms::TerminalMenuEntry image;
  image.text = text("Picture");
  image.type = 16;
  image.id = 1;
  image.display = text("Stale");
  image.image = "Terminals\\Logo.dds";
  image.submenu = fo4::FormKey::parse("000801:Cond.esp");
  fo4::forms::TerminalEntries entries;
  entries.items = {image};
  ASSERT_EQ(fo4::forms::set_terminal_entries(plugin, term_key(), entries), fo4::forms::TerminalEntriesWrite::written);
  const auto after = reparse(plugin);
  EXPECT_EQ(payloads(after, "VNAM").size(), 1u);
  EXPECT_TRUE(payloads(after, "UNAM").empty());
  EXPECT_TRUE(payloads(after, "TNAM").empty());
}
// Invariant: this test must fail when emptied lists leave rows behind, or drop a count that was there.
TEST(TerminalEntries, EmptyListsClearTheRowsAndKeepAZeroCount) {
  auto plugin = fo4::test::scope::make_plugin("TERM", old_terminal());
  ASSERT_EQ(fo4::forms::set_terminal_entries(plugin, term_key(), {}), fo4::forms::TerminalEntriesWrite::written);
  const auto after = reparse(plugin);
  EXPECT_EQ(signatures(after), (std::vector<std::string>{"EDID", "OBND", "FULL", "FNAM", "BSIZ", "ISIZ"}));
  EXPECT_EQ(payloads(after, "BSIZ").at(0), u32_bytes(0));
  auto bare = fo4::test::scope::make_plugin("TERM", {{"OBND", Bytes(12)}});
  ASSERT_EQ(fo4::forms::set_terminal_entries(bare, term_key(), {}), fo4::forms::TerminalEntriesWrite::written);
  EXPECT_EQ(signatures(reparse(bare)), (std::vector<std::string>{"EDID", "OBND"}));
}
// Invariant: this test must fail when a refused write changes the record.
TEST(TerminalEntries, RefusalsChangeNothing) {
  auto plugin = fo4::test::scope::make_plugin("TERM", old_terminal());
  const auto before = fo4::write_plugin(plugin);
  const auto refuse = [&](const fo4::forms::TerminalEntries& entries, fo4::forms::TerminalEntriesWrite expected) {
    EXPECT_EQ(fo4::forms::set_terminal_entries(plugin, term_key(), entries), expected);
    EXPECT_EQ(fo4::write_plugin(plugin), before);
  };
  fo4::forms::TerminalEntries empty_body;
  empty_body.body = {{text(""), std::nullopt}};
  refuse(empty_body, fo4::forms::TerminalEntriesWrite::invalid_text);
  fo4::forms::TerminalEntries far_source;
  far_source.body = {{text("x"), 2}};
  refuse(far_source, fo4::forms::TerminalEntriesWrite::unknown_source);
  fo4::forms::TerminalEntries id_text;
  fo4::schema::LocalizedString id;
  id.id = 7;
  id_text.header = id;
  refuse(id_text, fo4::forms::TerminalEntriesWrite::localization_mismatch);
  fo4::forms::TerminalEntries bad_submenu;
  fo4::forms::TerminalMenuEntry item;
  item.text = text("Go");
  item.submenu = fo4::FormKey::parse("000801:Missing.esm");
  bad_submenu.items = {item};
  refuse(bad_submenu, fo4::forms::TerminalEntriesWrite::unknown_submenu);
  EXPECT_EQ(fo4::forms::set_terminal_entries(plugin, fo4::FormKey::parse("000999:Cond.esp"), {}), fo4::forms::TerminalEntriesWrite::record_missing);
  auto foreign = fo4::test::scope::make_plugin("TERM", {{"BTXT", zstring("a")}, {"ZZZZ", Bytes(1)}, {"ISIZ", u32_bytes(0)}});
  const auto foreign_before = fo4::write_plugin(foreign);
  EXPECT_EQ(fo4::forms::set_terminal_entries(foreign, term_key(), {}), fo4::forms::TerminalEntriesWrite::unexpected_layout);
  EXPECT_EQ(fo4::write_plugin(foreign), foreign_before);
  auto message = fo4::test::scope::make_plugin("MESG", {});
  EXPECT_EQ(fo4::forms::set_terminal_entries(message, term_key(), {}), fo4::forms::TerminalEntriesWrite::unsupported_record);
}
// Invariant: this test must fail when a subrecord after the menu items makes the write refuse, or when that subrecord is dropped or moved in front of the rows.
TEST(TerminalEntries, KeepsSubrecordsThatFollowTheMenuItems) {
  auto body = old_terminal();
  body.push_back({"SNAM", u32_bytes(0x123)});
  auto plugin = fo4::test::scope::make_plugin("TERM", body);
  fo4::forms::TerminalEntries entries;
  entries.body = {{text("Only"), 0}};
  ASSERT_EQ(fo4::forms::set_terminal_entries(plugin, term_key(), entries), fo4::forms::TerminalEntriesWrite::written);
  const auto after = reparse(plugin);
  EXPECT_EQ(signatures(after), (std::vector<std::string>{"EDID", "OBND", "FULL", "FNAM", "BSIZ", "BTXT", "CTDA", "ISIZ", "SNAM"}));
  EXPECT_EQ(payloads(after, "SNAM").at(0), u32_bytes(0x123));
}
}  // namespace sec_test_terminal_entries

namespace sec_test_wp9_ltex_llkc_rows {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes;
namespace {
constexpr std::uint32_t k_retarget_raw = 0x01000A20;
Bytes llkc_payload(std::initializer_list<std::pair<std::uint32_t, std::uint32_t>> entries) {
  ByteWriter out;
  for (const auto& [keyword, chance] : entries) {
    out.u32(keyword);
    out.u32(chance);
  }
  return out.bytes;
}
ByteWriter make_plugin() {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 4, 0x900, 1.0f, 0);
  const auto ltex_group = fo4::test::begin_group(out, "LTEX", 0);
  const auto ltex = fo4::test::begin_record(out, "LTEX", 0, 0x02000A01);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Radicle\0", 8});
  fo4::test::write_subrecord(out, "TNAM", u32_bytes(0x00000A10));
  fo4::test::write_subrecord(out, "MNAM", u32_bytes(0x00000B10));
  fo4::test::write_subrecord(out, "HNAM", Bytes{std::byte{30}, std::byte{30}});
  fo4::test::write_subrecord(out, "SNAM", Bytes{std::byte{30}});
  fo4::test::end_record(out, ltex);
  fo4::test::end_group(out, ltex_group);
  const auto lvli_group = fo4::test::begin_group(out, "LVLI", 0);
  const auto lvli = fo4::test::begin_record(out, "LVLI", 0, 0x02000C01);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Radicle\0", 8});
  fo4::test::write_subrecord(out, "LLKC", llkc_payload({{0x00000C10u, 5u}, {0x00000C11u, 6u}}));
  fo4::test::end_record(out, lvli);
  fo4::test::end_group(out, lvli_group);
  const auto lvln_group = fo4::test::begin_group(out, "LVLN", 0);
  const auto lvln = fo4::test::begin_record(out, "LVLN", 0, 0x02000D01);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Radicle\0", 8});
  fo4::test::write_subrecord(out, "LLKC", llkc_payload({{0x00000D10u, 3u}, {0x00000D11u, 4u}}));
  fo4::test::end_record(out, lvln);
  fo4::test::end_group(out, lvln_group);
  return out;
}
Bytes subrecord_data(const fo4::Plugin& plugin, std::string_view key, std::string_view subrecord) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return {};
  }
  for (const auto& sub : record->subrecords) { if (sub.signature.to_string() == subrecord) return sub.data; }
  ADD_FAILURE() << subrecord;
  return {};
}
fo4::schema::FormLinkFieldDescriptor formlink_row(std::string_view record, std::string_view path) {
  const auto field = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string(record), path);
  EXPECT_TRUE(field.has_value()) << path;
  return field.value_or(fo4::schema::FormLinkFieldDescriptor{});
}
fo4::schema::ScalarFieldDescriptor scalar(std::string_view record, std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string(record), path);
  EXPECT_TRUE(field.has_value()) << path;
  return field.value_or(fo4::schema::ScalarFieldDescriptor{});
}
}  // namespace
TEST(WP9LtexLlkcRows, NewRowsMatchXEditShape) {
  const auto texture_set = formlink_row("LTEX", "LTEX\\TextureSet");
  EXPECT_EQ(texture_set.subrecord, fo4::Signature::from_string("TNAM"));
  EXPECT_FALSE(texture_set.nullable);
  EXPECT_EQ(texture_set.payload_sizes[0], 4u);
  EXPECT_TRUE(formlink_row("LTEX", "LTEX\\MaterialType").nullable);
  const auto friction = scalar("LTEX", "LTEX\\Friction");
  EXPECT_EQ(friction.scalar.subrecord, fo4::Signature::from_string("HNAM"));
  EXPECT_EQ(friction.scalar.storage, fo4::schema::ScalarStorage::u8);
  EXPECT_EQ(friction.scalar.payload_size, 2u);
  EXPECT_EQ(scalar("LTEX", "LTEX\\Restitution").scalar.offset, 1u);
  EXPECT_EQ(scalar("LTEX", "LTEX\\SpecularExponent").scalar.subrecord, fo4::Signature::from_string("SNAM"));
  for (const auto* record : {"LVLI", "LVLN"}) {
    SCOPED_TRACE(record);
    const auto keyword = formlink_row(record, std::string(record) + "\\FilterKeyword");
    EXPECT_EQ(keyword.subrecord, fo4::Signature::from_string("LLKC"));
    EXPECT_FALSE(keyword.nullable);
    EXPECT_EQ(keyword.address.stride, 8u);
    const auto chance = scalar(record, std::string(record) + "\\FilterChance");
    EXPECT_EQ(chance.scalar.storage, fo4::schema::ScalarStorage::u32);
    EXPECT_EQ(chance.scalar.offset, 4u);
    EXPECT_EQ(chance.scalar.address.stride, 8u);
  }
}
TEST(WP9LtexLlkcRows, LtexRowsReadAndWriteTheirSubrecords) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000A01:Patch.esp");
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, formlink_row("LTEX", "LTEX\\TextureSet"), fo4::FormKey::parse("000A20:Objects.esp")),
            fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar("LTEX", "LTEX\\Friction"), 0, "42"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar("LTEX", "LTEX\\Restitution"), 0, "7"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, scalar("LTEX", "LTEX\\SpecularExponent"), 0, "9"), fo4::ScalarMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_data(reread, "000A01:Patch.esp", "TNAM"), u32_bytes(k_retarget_raw));
  EXPECT_EQ(subrecord_data(reread, "000A01:Patch.esp", "HNAM"), (Bytes{std::byte{42}, std::byte{7}}));
  EXPECT_EQ(subrecord_data(reread, "000A01:Patch.esp", "SNAM"), Bytes{std::byte{9}});
  EXPECT_EQ(subrecord_data(reread, "000A01:Patch.esp", "MNAM"), u32_bytes(0x00000B10));
}
TEST(WP9LtexLlkcRows, MaterialTypeAllowsNullAndTextureSetRefusesIt) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000A01:Patch.esp");
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, formlink_row("LTEX", "LTEX\\MaterialType"), fo4::FormKey{}), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, key, formlink_row("LTEX", "LTEX\\TextureSet"), fo4::FormKey{}), fo4::schema::FormLinkFieldError);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_data(reread, "000A01:Patch.esp", "MNAM"), u32_bytes(0));
  EXPECT_EQ(subrecord_data(reread, "000A01:Patch.esp", "TNAM"), u32_bytes(0x00000A10));
}
TEST(WP9LtexLlkcRows, LeveledListKeywordRetargetsEntryIndexOneAndChanceIsPerEntry) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const std::pair<std::string_view, std::string_view> lists[] = {{"LVLI", "000C01:Patch.esp"}, {"LVLN", "000D01:Patch.esp"}};
  for (const auto& [record, key_text] : lists) {
    SCOPED_TRACE(record);
    const auto key = fo4::FormKey::parse(key_text);
    const auto keyword = formlink_row(record, std::string(record) + "\\FilterKeyword");
    const auto chance = scalar(record, std::string(record) + "\\FilterChance");
    EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, keyword, 2, fo4::FormKey::parse("000A20:Objects.esp")),
              fo4::FormLinkFieldMutationStatus::subrecord_missing);
    EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, keyword, 1, fo4::FormKey::parse("000A20:Objects.esp")), fo4::FormLinkFieldMutationStatus::updated);
    EXPECT_EQ(fo4::set_record_scalar(plugin, key, chance, 1, "9"), fo4::ScalarMutationStatus::updated);
  }
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(subrecord_data(reread, "000C01:Patch.esp", "LLKC"), llkc_payload({{0x00000C10u, 5u}, {k_retarget_raw, 9u}}));
  EXPECT_EQ(subrecord_data(reread, "000D01:Patch.esp", "LLKC"), llkc_payload({{0x00000D10u, 3u}, {k_retarget_raw, 9u}}));
}
}  // namespace sec_test_wp9_ltex_llkc_rows

namespace sec_test_sraf_formlinks {
namespace {
std::vector<std::byte> race_sraf_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 2, 0x802, 1.0f, 0, 131);
  const auto keywords = fo4::test::begin_group(out, "KYWD", 0);
  const auto keyword = fo4::test::begin_record(out, "KYWD", 0, 0x00000800, 131);
  fo4::test::end_record(out, keyword);
  fo4::test::end_group(out, keywords);
  const auto races = fo4::test::begin_group(out, "RACE", 0);
  const auto race = fo4::test::begin_record(out, "RACE", 0, 0x00000801, 131);
  fo4::test::ByteWriter link;
  link.u32(0x00000800);
  fo4::test::write_subrecord(out, "SAKD", link.bytes);
  const std::vector<std::byte> flags{
      std::byte{1}, std::byte{0}, std::byte{0}, std::byte{0}};
  fo4::test::write_subrecord(out, "SRAF", flags);
  fo4::test::end_record(out, race);
  fo4::test::end_group(out, races);
  return out.bytes;
}
std::vector<std::byte> info_sraf_plugin() {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 2, 0x802, 1.0f, 0, 131);
  const auto cameras = fo4::test::begin_group(out, "CPTH", 0);
  const auto camera = fo4::test::begin_record(out, "CPTH", 0, 0x00000800, 131);
  fo4::test::end_record(out, camera);
  fo4::test::end_group(out, cameras);
  const auto infos = fo4::test::begin_group(out, "INFO", 0);
  const auto info = fo4::test::begin_record(out, "INFO", 0, 0x00000801, 131);
  fo4::test::ByteWriter camera_link;
  camera_link.u32(0x00000800);
  fo4::test::write_subrecord(out, "SRAF", camera_link.bytes);
  fo4::test::end_record(out, info);
  fo4::test::end_group(out, infos);
  return out.bytes;
}
std::uint32_t sraf_raw(const fo4::Record& record) {
  const auto signature = fo4::Signature::from_string("SRAF");
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != signature) continue;
    EXPECT_EQ(subrecord.data.size(), 4u);
    if (subrecord.data.size() != 4) return 0;
    std::uint32_t raw = 0;
    std::memcpy(&raw, subrecord.data.data(), sizeof(raw));
    return raw;
  }
  ADD_FAILURE() << "missing SRAF";
  return 0;
}
}
TEST(SrafFormLinks, RaceSubgraphFlagsAreNotCollectedOrRekeyed) {
  auto plugin = fo4::read_plugin(race_sraf_plugin(), "Sraf.esp");
  const auto race_key = fo4::FormKey::parse("000801:Sraf.esp");
  const auto keyword_key = fo4::FormKey::parse("000800:Sraf.esp");
  const auto links = fo4::collect_form_links(plugin);
  std::size_t sakd_hits = 0;
  std::size_t sraf_hits = 0;
  for (const auto& link : links) {
    if (link.record != race_key) continue;
    if (link.subrecord.to_string() == "SAKD" && link.key == keyword_key) ++sakd_hits;
    if (link.subrecord.to_string() == "SRAF") ++sraf_hits;
  }
  EXPECT_EQ(sakd_hits, 1u);
  EXPECT_EQ(sraf_hits, 0u);
  const auto fake_old = fo4::FormKey::parse("000001:Sraf.esp");
  const auto fake_new = fo4::FormKey::parse("000002:Sraf.esp");
  fo4::rekey_form_links(plugin, fake_old, fake_new);
  const auto* race = fo4::find_record(plugin, race_key);
  ASSERT_NE(race, nullptr);
  EXPECT_EQ(sraf_raw(*race), 1u);
}
TEST(SrafFormLinks, InfoCameraPathRemainsAFormLink) {
  auto plugin = fo4::read_plugin(info_sraf_plugin(), "Sraf.esp");
  const auto info_key = fo4::FormKey::parse("000801:Sraf.esp");
  const auto camera_key = fo4::FormKey::parse("000800:Sraf.esp");
  const auto links = fo4::collect_form_links(plugin);
  std::size_t camera_hits = 0;
  for (const auto& link : links) {
    if (link.record == info_key && link.subrecord.to_string() == "SRAF" && link.key == camera_key) { ++camera_hits; }
  }
  EXPECT_EQ(camera_hits, 1u);
}
TEST(InfoFormLinks, UnknownFieldsFailOnlyWhenContextsDiffer) {
  fo4::Record record;
  record.header.signature = fo4::Signature::from_string("INFO");
  record.subrecords.push_back({
      fo4::Signature::from_string("ZZZZ"), {std::byte{0x10}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00}}, false});
  fo4::PluginFormIdContext context;
  context.current_plugin = fo4::PluginKey::from_filename("Same.esp");
  const auto other = fo4::PluginKey::from_filename("Other.esp");
  auto changed = context;
  changed.current_plugin = other;
  const auto before = record.subrecords[0].data;
  fo4::remap_record_form_links(record, context, context);
  EXPECT_EQ(record.subrecords[0].data, before);
  EXPECT_THROW( fo4::remap_record_form_links(record, context, changed), fo4::FormIdError);
}
}  // namespace sec_test_sraf_formlinks
