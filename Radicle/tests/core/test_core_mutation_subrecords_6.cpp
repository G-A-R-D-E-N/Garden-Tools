#include "core_test_common.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_env.h"
#include "fo4/forms/copy_as_new.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "temp_dir.hpp"
#include "fo4/schema/form_links.hpp"
namespace sec_test_copy_as_new {
namespace {
void write_header(fo4::test::ByteWriter& out,
                  std::initializer_list<std::string_view> masters,
                  std::uint32_t next_form_id) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(next_form_id);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto master : masters) {
    std::string name(master);
    name.push_back('\0');
    fo4::test::write_subrecord(out, "MAST", std::string_view{name});
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
}
std::vector<std::byte> header_only(std::initializer_list<std::string_view> masters,
                                   std::uint32_t next_form_id) {
  fo4::test::ByteWriter out;
  write_header(out, masters, next_form_id);
  return out.bytes;
}
std::size_t begin_group_raw(fo4::test::ByteWriter& out,
                            std::uint32_t label,
                            fo4::GroupType type) {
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
void end_group_raw(fo4::test::ByteWriter& out, std::size_t offset) {
  out.patch_u32(offset + 4, static_cast<std::uint32_t>(out.size() - offset));
}
void write_stat(fo4::test::ByteWriter& out,
                std::uint32_t raw,
                std::uint32_t swap_raw,
                std::string_view editor_id) {
  const auto stat = fo4::test::begin_record(out, "STAT", 0, raw);
  if (!editor_id.empty()) {
    std::string text(editor_id);
    text.push_back('\0');
    fo4::test::write_subrecord(out, "EDID", std::string_view{text});
  }
  fo4::test::ByteWriter swap;
  swap.u32(swap_raw);
  fo4::test::write_subrecord(out, "MODS", swap.bytes);
  fo4::test::end_record(out, stat);
}
std::vector<std::byte> stat_source(std::string_view editor_id) {
  fo4::test::ByteWriter out;
  write_header(out, {"Base.esm"}, 0x900);
  const auto top = fo4::test::begin_group(out, "STAT", 0);
  write_stat(out, 0x01000801u, 0x00000802u, editor_id);
  fo4::test::end_group(out, top);
  return out.bytes;
}
std::vector<std::byte> top_level_source(std::string_view signature) {
  fo4::test::ByteWriter out;
  write_header(out, {"Base.esm"}, 0x900);
  const auto top = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, 0x01000801u);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, top);
  return out.bytes;
}
std::vector<std::byte> container_source(std::string_view owner_signature,
                                        std::uint32_t owner_raw,
                                        std::uint32_t union_raw) {
  fo4::test::ByteWriter out;
  write_header(out, {"Base.esm"}, 0x900);
  const auto top = fo4::test::begin_group(out, "CONT", 0);
  const auto container = fo4::test::begin_record(out, "CONT", 0, 0x01000800u);
  fo4::test::ByteWriter cnto;
  cnto.u32(0x01000803u);
  cnto.i32(1);
  fo4::test::write_subrecord(out, "CNTO", cnto.bytes);
  fo4::test::ByteWriter coed;
  coed.u32(owner_raw);
  coed.u32(union_raw);
  coed.f32(1.0f);
  fo4::test::write_subrecord(out, "COED", coed.bytes);
  fo4::test::end_record(out, container);
  fo4::test::end_group(out, top);
  const auto owner_group = fo4::test::begin_group(out, owner_signature, 0);
  fo4::test::end_record(out, fo4::test::begin_record(out, owner_signature, 0, 0x01000801u));
  fo4::test::end_group(out, owner_group);
  const auto glob_group = fo4::test::begin_group(out, "GLOB", 0);
  fo4::test::end_record(out, fo4::test::begin_record(out, "GLOB", 0, 0x01000802u));
  fo4::test::end_group(out, glob_group);
  return out.bytes;
}
std::vector<std::byte> faction_container_target() {
  fo4::test::ByteWriter out;
  write_header(out, {"Other.esm"}, 0x802);
  const auto factions = fo4::test::begin_group(out, "FACT", 0);
  fo4::test::end_record(out, fo4::test::begin_record(out, "FACT", 0, 0x01000800u));
  fo4::test::end_group(out, factions);
  const auto containers = fo4::test::begin_group(out, "CONT", 0);
  const auto container = fo4::test::begin_record(out, "CONT", 0, 0x01000801u);
  fo4::test::ByteWriter coed;
  coed.u32(0x01000800u);
  coed.u32(3u);
  coed.f32(1.0f);
  fo4::test::write_subrecord(out, "COED", coed.bytes);
  fo4::test::end_record(out, container);
  fo4::test::end_group(out, containers);
  return out.bytes;
}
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
  for (int index = 0; index < 6; ++index) {
    data.f32(10.0f + static_cast<float>(index));
  }
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, refr);
}
std::vector<std::byte> interior_reference_source() {
  fo4::test::ByteWriter out;
  write_header(out, {"Base.esm"}, 0x900);
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto block = begin_group_raw(out, 0, fo4::GroupType::interior_cell_block);
  const auto subblock = begin_group_raw(out, 0, fo4::GroupType::interior_cell_subblock);
  write_cell(out, 0x00000800u);
  const auto children = begin_group_raw(out, 0x00000800u, fo4::GroupType::cell_children);
  const auto temporary = begin_group_raw(out, 0x00000800u, fo4::GroupType::cell_temporary_children);
  write_reference(out, 0x00000801u, 0x00000802u);
  end_group_raw(out, temporary);
  end_group_raw(out, children);
  end_group_raw(out, subblock);
  end_group_raw(out, block);
  fo4::test::end_group(out, top);
  return out.bytes;
}
std::vector<std::byte> cell_target() {
  fo4::test::ByteWriter out;
  write_header(out, {"Base.esm"}, 0x900);
  const auto top = fo4::test::begin_group(out, "CELL", 0);
  const auto block = begin_group_raw(out, 0, fo4::GroupType::interior_cell_block);
  const auto subblock = begin_group_raw(out, 0, fo4::GroupType::interior_cell_subblock);
  write_cell(out, 0x00000800u);
  end_group_raw(out, subblock);
  end_group_raw(out, block);
  fo4::test::end_group(out, top);
  return out.bytes;
}
const fo4::Subrecord* find_subrecord(const fo4::Record& record, std::string_view signature) {
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature == fo4::Signature::from_string(signature)) return &subrecord;
  }
  return nullptr;
}
std::string edid_of(const fo4::Record& record) {
  const auto* edid = find_subrecord(record, "EDID");
  if (edid == nullptr) return {};
  const std::string_view view(reinterpret_cast<const char*>(edid->data.data()), edid->data.size());
  return std::string(view.substr(0, view.find('\0')));
}
std::uint32_t u32_field(const fo4::Record& record,
                        std::string_view signature,
                        std::size_t offset = 0) {
  const auto* subrecord = find_subrecord(record, signature);
  if (subrecord == nullptr) return 0;
  std::uint32_t value = 0;
  for (std::size_t index = 0; index < 4 && offset + index < subrecord->data.size(); ++index) {
    value |= std::to_integer<std::uint32_t>(subrecord->data[offset + index]) << (8 * index);
  }
  return value;
}
using fo4::test::TempDir;
std::filesystem::path write_file(const TempDir& dir,
                                 const std::string& name,
                                 const std::vector<std::byte>& bytes) {
  const auto path = dir.path / name;
  std::ofstream out(path, std::ios::binary);
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  return path;
}
}  // namespace
TEST(CopyAsNewRecord, CopiesTopLevelRecordAndAddsTheLinkedMaster) {
  const auto source = fo4::read_plugin(stat_source("Crate"), "Source.esp");
  auto target = fo4::read_plugin(header_only({"Other.esm"}, 0x800), "Patch.esp");
  const auto source_bytes = fo4::test::original_bytes(source);
  const auto result = fo4::forms::copy_record_as_new(
      target, source, fo4::FormKey::parse("000801:Source.esp"));
  EXPECT_EQ(result.status, fo4::forms::RecordCopyNewStatus::created);
  EXPECT_EQ(result.new_record, fo4::FormKey::parse("000800:Patch.esp"));
  ASSERT_EQ(target.header.masters.size(), 2u);
  EXPECT_EQ(target.header.masters[1].key.filename(), "Base.esm");
  const auto* copied = fo4::find_record(target, result.new_record);
  ASSERT_NE(copied, nullptr);
  EXPECT_EQ(copied->header.signature, fo4::Signature::from_string("STAT"));
  EXPECT_EQ(edid_of(*copied), "Crate");
  EXPECT_EQ(u32_field(*copied, "MODS"), 0x01000802u);
  EXPECT_EQ(fo4::test::original_bytes(source), source_bytes);
}
TEST(CopyAsNewRecord, EditorIdOptionReplacesTheCopiedEditorId) {
  const auto source = fo4::read_plugin(stat_source("Crate"), "Source.esp");
  auto target = fo4::read_plugin(header_only({"Base.esm"}, 0x800), "Patch.esp");
  fo4::forms::RecordCopyNewOptions options;
  options.editor_id = "CrateNew";
  options.editor_id_prefix = "Ignored_";
  const auto result = fo4::forms::copy_record_as_new(
      target, source, fo4::FormKey::parse("000801:Source.esp"), options);
  ASSERT_EQ(result.status, fo4::forms::RecordCopyNewStatus::created);
  const auto* copied = fo4::find_record(target, result.new_record);
  ASSERT_NE(copied, nullptr);
  EXPECT_EQ(edid_of(*copied), "CrateNew");
}
TEST(CopyAsNewRecord, PrefixAndSuffixWrapTheSourceEditorId) {
  const auto source = fo4::read_plugin(stat_source("Crate"), "Source.esp");
  auto target = fo4::read_plugin(header_only({"Base.esm"}, 0x800), "Patch.esp");
  fo4::forms::RecordCopyNewOptions options;
  options.editor_id_prefix = "New_";
  options.editor_id_suffix = "_v2";
  const auto result = fo4::forms::copy_record_as_new(
      target, source, fo4::FormKey::parse("000801:Source.esp"), options);
  ASSERT_EQ(result.status, fo4::forms::RecordCopyNewStatus::created);
  const auto* copied = fo4::find_record(target, result.new_record);
  ASSERT_NE(copied, nullptr);
  EXPECT_EQ(edid_of(*copied), "New_Crate_v2");
}
TEST(CopyAsNewRecord, RemovePrefixIgnoresCaseBeforeTheNewPrefix) {
  const auto source = fo4::read_plugin(stat_source("Old_Crate"), "Source.esp");
  auto target = fo4::read_plugin(header_only({"Base.esm"}, 0x800), "Patch.esp");
  fo4::forms::RecordCopyNewOptions options;
  options.editor_id_remove_prefix = "old_";
  options.editor_id_prefix = "New_";
  const auto result = fo4::forms::copy_record_as_new(
      target, source, fo4::FormKey::parse("000801:Source.esp"), options);
  ASSERT_EQ(result.status, fo4::forms::RecordCopyNewStatus::created);
  const auto* copied = fo4::find_record(target, result.new_record);
  ASSERT_NE(copied, nullptr);
  EXPECT_EQ(edid_of(*copied), "New_Crate");
}
TEST(CopyAsNewRecord, EditorIdOptionsSkipRecordsWithoutAnEditorId) {
  const auto source = fo4::read_plugin(stat_source(""), "Source.esp");
  auto target = fo4::read_plugin(header_only({"Base.esm"}, 0x800), "Patch.esp");
  fo4::forms::RecordCopyNewOptions options;
  options.editor_id_prefix = "New_";
  const auto result = fo4::forms::copy_record_as_new(
      target, source, fo4::FormKey::parse("000801:Source.esp"), options);
  ASSERT_EQ(result.status, fo4::forms::RecordCopyNewStatus::created);
  const auto* copied = fo4::find_record(target, result.new_record);
  ASSERT_NE(copied, nullptr);
  EXPECT_EQ(find_subrecord(*copied, "EDID"), nullptr);
}
TEST(CopyAsNewRecord, DelegatesContainedReferenceToThePlacedCopy) {
  const auto source = fo4::read_plugin(interior_reference_source(), "Source.esp");
  auto target = fo4::read_plugin(cell_target(), "Patch.esp");
  const auto cell = fo4::FormKey::parse("000800:Base.esm");
  const auto result = fo4::forms::copy_record_as_new(
      target, source, fo4::FormKey::parse("000801:Base.esm"));
  EXPECT_EQ(result.status, fo4::forms::RecordCopyNewStatus::created);
  EXPECT_EQ(result.new_record.owner().filename(), "Patch.esp");
  EXPECT_NE(fo4::find_record(target, result.new_record), nullptr);
  EXPECT_EQ(fo4::forms::placed_references_for_cell(target, cell).size(), 1u);
}
void expect_refused_before_writing(std::string_view signature) {
  const auto source = fo4::read_plugin(top_level_source(signature), "Source.esp");
  auto target = fo4::read_plugin(header_only({"Other.esm"}, 0x800), "Patch.esp");
  const auto result = fo4::forms::copy_record_as_new(
      target, source, fo4::FormKey::parse("000801:Source.esp"));
  EXPECT_EQ(result.status, fo4::forms::RecordCopyNewStatus::unsupported_signature);
  EXPECT_EQ(target.header.masters.size(), 1u);
  EXPECT_EQ(target.header.next_form_id, 0x800u);
}
TEST(CopyAsNewRecord, RefusesPlayerAndNoiseRecordsBeforeWriting) {
  expect_refused_before_writing("PLYR");
  expect_refused_before_writing("NOCM");
}
TEST(CopyAsNewRecord, ReportsAMissingSource) {
  const auto source = fo4::read_plugin(stat_source("Crate"), "Source.esp");
  auto target = fo4::read_plugin(header_only({"Base.esm"}, 0x800), "Patch.esp");
  const auto result = fo4::forms::copy_record_as_new(
      target, source, fo4::FormKey::parse("000999:Source.esp"));
  EXPECT_EQ(result.status, fo4::forms::RecordCopyNewStatus::source_missing);
}
TEST(CopyAsNewRecord, ReadsOnlyTheCopiedRecordOfTheSource) {
  auto source = fo4::read_plugin(stat_source("Crate"), "Source.esp");
  auto target = fo4::read_plugin(header_only({"Base.esm"}, 0x800), "Patch.esp");
  fo4::Record unreadable;
  unreadable.header.signature = fo4::Signature::from_string("GLOB");
  unreadable.form_key = fo4::FormKey::parse("000900:Source.esp");
  unreadable.compressed = true;
  unreadable.subrecords = fo4::SubrecordList{
      std::make_shared<const std::vector<std::byte>>(64, std::byte{0xFF}), 0, 40, true};
  fo4::Group globals;
  globals.header.label = {std::byte{'G'}, std::byte{'L'}, std::byte{'O'}, std::byte{'B'}};
  globals.children.emplace_back(std::move(unreadable));
  source.groups.push_back(std::move(globals));
  const auto result = fo4::forms::copy_record_as_new(
      target, source, fo4::FormKey::parse("000801:Source.esp"));
  ASSERT_EQ(result.status, fo4::forms::RecordCopyNewStatus::created);
  ASSERT_EQ(target.header.masters.size(), 1u);
  EXPECT_EQ(target.header.masters[0].key.filename(), "Base.esm");
  const auto* copied = fo4::find_record(target, result.new_record);
  ASSERT_NE(copied, nullptr);
  EXPECT_EQ(edid_of(*copied), "Crate");
}
TEST(CopyAsNewRecordCApi, CopiesThroughTheHandlesAndWritesTheResult) {
  TempDir dir;
  const auto source_path = write_file(dir, "Source.esp", stat_source("Crate"));
  const auto target_path = write_file(dir, "Patch.esp", header_only({"Other.esm"}, 0x800));
  const auto out_path = dir.path / "Out.esp";
  radicle_plugin* source = nullptr;
  radicle_plugin* target = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(source_path.string().c_str(), &source), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_plugin_read_file(target_path.string().c_str(), &target), RADICLE_STATUS_OK);
  const radicle_form_key record{"Source.esp", 0x801};
  radicle_form_key created{nullptr, 0};
  EXPECT_EQ(radicle_plugin_copy_record_as_new(
                target, source, record, "CrateNew", nullptr, nullptr, nullptr, nullptr, &created),
            RADICLE_STATUS_OK);
  EXPECT_STREQ(created.plugin, "Patch.esp");
  EXPECT_EQ(created.local_id, 0x800u);
  ASSERT_EQ(radicle_plugin_write_file(target, out_path.string().c_str()), RADICLE_STATUS_OK);
  const auto patch = fo4::read_plugin_file(out_path);
  const auto* copied = fo4::find_record(patch, fo4::FormKey::parse("000800:Out.esp"));
  ASSERT_NE(copied, nullptr);
  EXPECT_EQ(edid_of(*copied), "CrateNew");
  radicle_form_key unnamed{nullptr, 0};
  ASSERT_EQ(radicle_plugin_copy_record_as_new(
                target, source, record, "", nullptr, nullptr, nullptr, nullptr, &unnamed),
            RADICLE_STATUS_OK);
  const auto unnamed_path = dir.path / "Unnamed.esp";
  ASSERT_EQ(radicle_plugin_write_file(target, unnamed_path.string().c_str()), RADICLE_STATUS_OK);
  const auto reread = fo4::read_plugin_file(unnamed_path);
  const auto* kept = fo4::find_record(reread, fo4::FormKey::parse("000801:Unnamed.esp"));
  ASSERT_NE(kept, nullptr);
  EXPECT_EQ(edid_of(*kept), "Crate");
  radicle_form_key missing{nullptr, 0};
  const radicle_form_key absent{"Source.esp", 0x999};
  EXPECT_EQ(radicle_plugin_copy_record_as_new(
                target, source, absent, nullptr, nullptr, nullptr, "New_", nullptr, &missing),
            RADICLE_STATUS_NOT_FOUND);
  radicle_plugin_destroy(source);
  radicle_plugin_destroy(target);
}
TEST(CopyAsNewRecord, CopiesAContainerWhoseCoedOwnerIsAnNpcAndRemapsTheGlobal) {
  const auto source = fo4::read_plugin(container_source("NPC_", 0x01000801u, 0x01000802u), "Source.esp");
  auto target = fo4::read_plugin(header_only({"Other.esm", "Base.esm"}, 0x800), "Patch.esp");
  const auto result = fo4::forms::copy_record_as_new(
      target, source, fo4::FormKey::parse("000800:Source.esp"));
  ASSERT_EQ(result.status, fo4::forms::RecordCopyNewStatus::created);
  ASSERT_EQ(target.header.masters.size(), 3u);
  EXPECT_EQ(target.header.masters[2].key.filename(), "Source.esp");
  const auto* copied = fo4::find_record(target, result.new_record);
  ASSERT_NE(copied, nullptr);
  EXPECT_EQ(u32_field(*copied, "COED", 0), 0x02000801u);
  EXPECT_EQ(u32_field(*copied, "COED", 4), 0x02000802u);
}
TEST(CopyAsNewRecord, CopiesAContainerWhoseCoedOwnerIsAFactionAndKeepsTheRank) {
  const auto source = fo4::read_plugin(container_source("FACT", 0x01000801u, 3u), "Source.esp");
  auto target = fo4::read_plugin(header_only({"Other.esm", "Base.esm"}, 0x800), "Patch.esp");
  const auto result = fo4::forms::copy_record_as_new(
      target, source, fo4::FormKey::parse("000800:Source.esp"));
  ASSERT_EQ(result.status, fo4::forms::RecordCopyNewStatus::created);
  const auto* copied = fo4::find_record(target, result.new_record);
  ASSERT_NE(copied, nullptr);
  EXPECT_EQ(u32_field(*copied, "COED", 0), 0x02000801u);
  EXPECT_EQ(u32_field(*copied, "COED", 4), 3u);
}
TEST(CopyAsNewRecord, AddsAMasterToADestinationWithUnassignedFormKeys) {
  const auto source = fo4::read_plugin(stat_source("Crate"), "Source.esp");
  auto target = fo4::read_plugin(faction_container_target(), "Patch.esp");
  fo4::visit_records(target, [](fo4::Record& record) { record.form_key = fo4::FormKey{}; });
  const auto result = fo4::forms::copy_record_as_new(
      target, source, fo4::FormKey::parse("000801:Source.esp"));
  ASSERT_EQ(result.status, fo4::forms::RecordCopyNewStatus::created);
  ASSERT_EQ(target.header.masters.size(), 2u);
  EXPECT_EQ(target.header.masters[1].key.filename(), "Base.esm");
  const auto* container = fo4::find_record(target, fo4::FormKey::parse("000801:Patch.esp"));
  ASSERT_NE(container, nullptr);
  EXPECT_EQ(u32_field(*container, "COED", 0), 0x02000800u);
  EXPECT_EQ(u32_field(*container, "COED", 4), 3u);
}
TEST(CopyAsNewRecord, RefusesACoedOwnerThatNoPluginDefines) {
  const auto source = fo4::read_plugin(container_source("NPC_", 0x00000802u, 3u), "Source.esp");
  auto target = fo4::read_plugin(header_only({"Other.esm", "Base.esm"}, 0x800), "Patch.esp");
  EXPECT_THROW(
      fo4::forms::copy_record_as_new(target, source, fo4::FormKey::parse("000800:Source.esp")),
      fo4::FormIdError);
}
}  // namespace sec_test_copy_as_new
namespace sec_test_record_lifecycle {
namespace {
std::vector<std::byte> make_renumber_plugin(bool malformed_mnam = false,
                                             bool light = false) {
  fo4::test::ByteWriter out;
  const auto tes4_flags = light ? fo4::RecordFlags::small_file : 0u;
  const auto tes4 = fo4::test::begin_record(out, "TES4", tes4_flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(malformed_mnam ? 5u : 3u);
  hedr.u32(0x802);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto misc_group = fo4::test::begin_group(out, "MISC", 0);
  const auto target = fo4::test::begin_record(out, "MISC", 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Target\0", 7});
  fo4::test::end_record(out, target);
  const auto referrer = fo4::test::begin_record(out, "MISC", 0, 0x00000801);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Referrer\0", 9});
  fo4::test::ByteWriter name;
  name.u32(0x00000800);
  fo4::test::write_subrecord(out, "NAME", name.bytes);
  fo4::test::end_record(out, referrer);
  fo4::test::end_group(out, misc_group);
  if (malformed_mnam) {
    const auto navm_group = fo4::test::begin_group(out, "NAVM", 0);
    const auto navm = fo4::test::begin_record(out, "NAVM", 0, 0x00000802);
    fo4::test::ByteWriter mnam;
    mnam.u32(0x00000800);
    mnam.u16(0xFFFFu);
    fo4::test::write_subrecord(out, "MNAM", mnam.bytes);
    fo4::test::end_record(out, navm);
    fo4::test::end_group(out, navm_group);
  }
  return out.bytes;
}
std::vector<std::byte> make_child_group_plugin(std::string_view parent_type,
                                               std::string_view child_type,
                                               std::int32_t child_group_type) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x802);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto top = fo4::test::begin_group(out, parent_type, 0);
  const auto parent = fo4::test::begin_record(out, parent_type, 0, 0x00000800);
  fo4::test::end_record(out, parent);
  const auto children =
      fo4::test::begin_group(out, std::string_view{"\0\x08\0\0", 4}, child_group_type);
  const auto child = fo4::test::begin_record(out, child_type, 0, 0x00000801);
  fo4::test::end_record(out, child);
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, top);
  return out.bytes;
}
const fo4::Group* group_of_type(const fo4::Plugin& plugin, std::int32_t type) {
  const fo4::Group* found = nullptr;
  fo4::visit_groups(plugin, [&](const fo4::Group& group) {
    if (found == nullptr && group.header.group_type == type) found = &group;
  });
  return found;
}
std::string editor_id(const fo4::Record& record) {
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != fo4::sig_edid) continue;
    const auto* begin = reinterpret_cast<const char*>(subrecord.data.data());
    const auto* end = begin + subrecord.data.size();
    const auto* nul = std::find(begin, end, '\0');
    return std::string(begin, nul);
  }
  return {};
}
std::vector<std::byte> make_inject_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x802);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Master.esp\0", 11});
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, tes4);
  const auto misc_group = fo4::test::begin_group(out, "MISC", 0);
  const auto target = fo4::test::begin_record(out, "MISC", 0, 0x01000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Target\0", 7});
  fo4::test::end_record(out, target);
  const auto referrer = fo4::test::begin_record(out, "MISC", 0, 0x01000801);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Referrer\0", 9});
  fo4::test::ByteWriter name;
  name.u32(0x01000800);
  fo4::test::write_subrecord(out, "NAME", name.bytes);
  fo4::test::end_record(out, referrer);
  fo4::test::end_group(out, misc_group);
  return out.bytes;
}
}
TEST(RecordLifecycle, RenumberRekeysKnownInternalFormLinksAndRoundTrips) {
  auto plugin = fo4::read_plugin(make_renumber_plugin(), "Lifecycle.esp");
  const auto old_key = fo4::FormKey::parse("000800:Lifecycle.esp");
  const auto new_key = fo4::FormKey::parse("000900:Lifecycle.esp");
  const auto referrer_key = fo4::FormKey::parse("000801:Lifecycle.esp");
  ASSERT_EQ(fo4::renumber_local_record(plugin, old_key, fo4::LocalFormId{0x900}),
            fo4::RecordRenumberStatus::renumbered);
  EXPECT_EQ(plugin.header.next_form_id, 0x901u);
  const auto bytes = fo4::write_plugin(plugin);
  const auto reloaded = fo4::read_plugin(bytes, "Lifecycle.esp");
  EXPECT_EQ(reloaded.header.next_form_id, 0x901u);
  EXPECT_EQ(reloaded.header.record_count, 3u);
  EXPECT_EQ(fo4::find_record(reloaded, old_key), nullptr);
  const auto* moved = fo4::find_record(reloaded, new_key);
  ASSERT_NE(moved, nullptr);
  EXPECT_EQ(moved->header.form_id, fo4::RawFormId{0x00000900});
  EXPECT_EQ(editor_id(*moved), "Target");
  const auto* referrer = fo4::find_record(reloaded, referrer_key);
  ASSERT_NE(referrer, nullptr);
  EXPECT_EQ(editor_id(*referrer), "Referrer");
  const auto links = fo4::collect_form_links(reloaded);
  const auto link = std::find_if(links.begin(), links.end(), [&](const auto& hit) {
    return hit.record == referrer_key && hit.subrecord == fo4::sig_name;
  });
  ASSERT_NE(link, links.end());
  EXPECT_EQ(link->key, new_key);
  EXPECT_EQ(link->raw, fo4::RawFormId{0x00000900});
}
TEST(RecordLifecycle, DeleteRefusesReferencedRecordWithoutMutation) {
  auto plugin = fo4::read_plugin(make_renumber_plugin(), "Lifecycle.esp");
  const auto key = fo4::FormKey::parse("000800:Lifecycle.esp");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_EQ(fo4::delete_local_record(plugin, key), fo4::RecordDeleteStatus::referenced);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
  EXPECT_NE(fo4::find_record(plugin, key), nullptr);
}
TEST(RecordLifecycle, RenumberRefusesExistingTargetWithoutMutation) {
  auto plugin = fo4::read_plugin(make_renumber_plugin(), "Lifecycle.esp");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_EQ(
      fo4::renumber_local_record(
          plugin,
          fo4::FormKey::parse("000800:Lifecycle.esp"),
          fo4::LocalFormId{0x801}),
      fo4::RecordRenumberStatus::target_exists);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
}
TEST(RecordLifecycle, RenumberFailsClosedOnMalformedMixedFormLinkSurface) {
  auto plugin = fo4::read_plugin(make_renumber_plugin(true), "Lifecycle.esp");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_THROW(
      static_cast<void>(fo4::renumber_local_record(
          plugin,
          fo4::FormKey::parse("000800:Lifecycle.esp"),
          fo4::LocalFormId{0x900})),
      fo4::FormIdError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
  EXPECT_NE(fo4::find_record(plugin, fo4::FormKey::parse("000800:Lifecycle.esp")), nullptr);
}
TEST(RecordLifecycle, RenumberLightPluginWithinTheProvenRange) {
  auto plugin = fo4::read_plugin(make_renumber_plugin(false, true), "Lifecycle.esl");
  EXPECT_EQ(fo4::renumber_local_record(plugin,
                                       fo4::FormKey::parse("000800:Lifecycle.esl"),
                                       fo4::LocalFormId{0x900}),
            fo4::RecordRenumberStatus::renumbered);
  EXPECT_NE(fo4::find_record(plugin, fo4::FormKey::parse("000900:Lifecycle.esl")), nullptr);
  EXPECT_EQ(plugin.header.next_form_id, 0x901u);
}
TEST(RecordLifecycle, RenumberRefusesLightPluginAboveTwelveBits) {
  auto plugin = fo4::read_plugin(make_renumber_plugin(false, true), "Lifecycle.esl");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_THROW(
      static_cast<void>(fo4::renumber_local_record(
          plugin,
          fo4::FormKey::parse("000800:Lifecycle.esl"),
          fo4::LocalFormId{0x1000})),
      fo4::FormIdError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
  EXPECT_EQ(plugin.header.next_form_id, 0x802u);
}
TEST(RecordLifecycle, RenumberRelabelsDialTopicChildren) {
  auto plugin = fo4::read_plugin(make_child_group_plugin("DIAL", "INFO", 7), "Lifecycle.esp");
  const auto key = fo4::FormKey::parse("000800:Lifecycle.esp");
  const auto moved = fo4::FormKey::parse("000900:Lifecycle.esp");
  ASSERT_EQ(fo4::renumber_local_record(plugin, key, fo4::LocalFormId{0x900}),
            fo4::RecordRenumberStatus::renumbered);
  EXPECT_EQ(fo4::find_record(plugin, key), nullptr);
  ASSERT_NE(fo4::find_record(plugin, moved), nullptr);
  EXPECT_EQ(fo4::find_record(plugin, moved)->header.form_id, fo4::RawFormId{0x00000900});
  const auto* children = group_of_type(plugin, 7);
  ASSERT_NE(children, nullptr);
  EXPECT_EQ(children->header.label_as_u32(), 0x00000900u);
  EXPECT_NE(fo4::find_record(plugin, fo4::FormKey::parse("000801:Lifecycle.esp")), nullptr);
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(plugin), "Lifecycle.esp");
  ASSERT_NE(fo4::find_record(reloaded, moved), nullptr);
  const auto* reloaded_children = group_of_type(reloaded, 7);
  ASSERT_NE(reloaded_children, nullptr);
  EXPECT_EQ(reloaded_children->header.label_as_u32(), 0x00000900u);
}
TEST(RecordLifecycle, RenumberRelabelsWrldWorldChildren) {
  auto plugin = fo4::read_plugin(make_child_group_plugin("WRLD", "CELL", 1), "Lifecycle.esp");
  const auto key = fo4::FormKey::parse("000800:Lifecycle.esp");
  const auto moved = fo4::FormKey::parse("000900:Lifecycle.esp");
  ASSERT_EQ(fo4::renumber_local_record(plugin, key, fo4::LocalFormId{0x900}),
            fo4::RecordRenumberStatus::renumbered);
  ASSERT_NE(fo4::find_record(plugin, moved), nullptr);
  EXPECT_EQ(fo4::find_record(plugin, key), nullptr);
  const auto* children = group_of_type(plugin, 1);
  ASSERT_NE(children, nullptr);
  EXPECT_EQ(children->header.label_as_u32(), 0x00000900u);
}
TEST(RecordLifecycle, InjectMovesOwnRecordsIntoMasterIdSpaceAndRoundTrips) {
  auto plugin = fo4::read_plugin(make_inject_plugin(), "Inject.esp");
  const auto old_key = fo4::FormKey::parse("000800:Inject.esp");
  const auto new_key = fo4::FormKey::parse("000850:Master.esp");
  const auto referrer_key = fo4::FormKey::parse("000801:Inject.esp");
  ASSERT_EQ(fo4::inject_local_record(plugin, old_key, new_key),
            fo4::RecordRenumberStatus::renumbered);
  EXPECT_EQ(plugin.header.next_form_id, 0x802u);
  EXPECT_EQ(fo4::find_record(plugin, old_key), nullptr);
  const auto* moved = fo4::find_record(plugin, new_key);
  ASSERT_NE(moved, nullptr);
  EXPECT_EQ(moved->header.form_id, fo4::RawFormId{0x00000850});
  EXPECT_EQ(fo4::resolve_plugin_form_id(moved->header.form_id,
                                        fo4::plugin_form_id_context(plugin)),
            new_key);
  const auto links = fo4::collect_form_links(plugin);
  const auto link = std::find_if(links.begin(), links.end(), [&](const auto& hit) {
    return hit.record == referrer_key && hit.subrecord == fo4::sig_name;
  });
  ASSERT_NE(link, links.end());
  EXPECT_EQ(link->key, new_key);
  EXPECT_EQ(link->raw, fo4::RawFormId{0x00000850});
  const auto reloaded = fo4::read_plugin(fo4::write_plugin(plugin), "Inject.esp");
  const auto* reloaded_moved = fo4::find_record(reloaded, new_key);
  ASSERT_NE(reloaded_moved, nullptr);
  EXPECT_EQ(reloaded_moved->header.form_id, fo4::RawFormId{0x00000850});
  EXPECT_EQ(editor_id(*reloaded_moved), "Target");
  const auto reloaded_links = fo4::collect_form_links(reloaded);
  const auto reloaded_link =
      std::find_if(reloaded_links.begin(), reloaded_links.end(), [&](const auto& hit) {
        return hit.record == referrer_key && hit.subrecord == fo4::sig_name;
      });
  ASSERT_NE(reloaded_link, reloaded_links.end());
  EXPECT_EQ(reloaded_link->key, new_key);
}
TEST(RecordLifecycle, InjectRefusesForeignRecordAndNonMasterOwnerWithoutMutation) {
  auto plugin = fo4::read_plugin(make_inject_plugin(), "Inject.esp");
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_EQ(fo4::inject_local_record(plugin,
                                     fo4::FormKey::parse("000800:Master.esp"),
                                     fo4::FormKey::parse("000850:Master.esp")),
            fo4::RecordRenumberStatus::not_local);
  EXPECT_THROW(
      static_cast<void>(fo4::inject_local_record(plugin,
                                                 fo4::FormKey::parse("000800:Inject.esp"),
                                                 fo4::FormKey::parse("000850:Other.esp"))),
      fo4::FormIdError);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
  EXPECT_NE(fo4::find_record(plugin, fo4::FormKey::parse("000800:Inject.esp")), nullptr);
}
TEST(RecordLifecycle, InjectRefusesTargetAlreadyUsedByPluginWithoutMutation) {
  auto plugin = fo4::read_plugin(make_inject_plugin(), "Inject.esp");
  const auto new_key = fo4::FormKey::parse("000850:Master.esp");
  ASSERT_EQ(fo4::inject_local_record(plugin, fo4::FormKey::parse("000800:Inject.esp"), new_key),
            fo4::RecordRenumberStatus::renumbered);
  const auto original = fo4::test::original_bytes(plugin);
  EXPECT_EQ(fo4::inject_local_record(plugin, fo4::FormKey::parse("000801:Inject.esp"), new_key),
            fo4::RecordRenumberStatus::target_exists);
  EXPECT_EQ(fo4::test::original_bytes(plugin), original);
  EXPECT_NE(fo4::find_record(plugin, fo4::FormKey::parse("000801:Inject.esp")), nullptr);
}
}  // namespace sec_test_record_lifecycle
