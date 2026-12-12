#include "fo4/c_api.h"
#include "fo4/c_api_save.h"
#include "fo4/save/papyrus_section.hpp"
#include "fo4/save/save_cleaner.hpp"
#include "fo4/save/save_file.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace {

using fo4::save::F4seCosaveStatus;
using fo4::save::GlobalVariableEntry;
using fo4::save::PapyrusSection;
using fo4::save::SaveCleanOptions;
using fo4::save::SaveCleanResult;
using fo4::save::SaveFile;
using fo4::save::SaveHealthReport;

class TempDir {
public:
  explicit TempDir(const std::string& suffix) {
    path_ = std::filesystem::temp_directory_path() / ("radicle_save_cleaner_test_" + suffix);
    std::filesystem::remove_all(path_);
    std::filesystem::create_directories(path_);
  }

  ~TempDir() {
    std::error_code ec;
    std::filesystem::remove_all(path_, ec);
  }

  const std::filesystem::path& path() const noexcept { return path_; }

private:
  std::filesystem::path path_;
};

void put_u8(std::vector<std::byte>& out, std::uint32_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFFU));
}

void put_u16(std::vector<std::byte>& out, std::uint32_t value) {
  put_u8(out, value & 0xFFU);
  put_u8(out, (value >> 8) & 0xFFU);
}

void put_u32(std::vector<std::byte>& out, std::uint32_t value) {
  put_u16(out, value & 0xFFFFU);
  put_u16(out, value >> 16);
}

void put_u64(std::vector<std::byte>& out, std::uint64_t value) {
  put_u32(out, static_cast<std::uint32_t>(value & 0xFFFFFFFFULL));
  put_u32(out, static_cast<std::uint32_t>(value >> 32));
}

void put_f32(std::vector<std::byte>& out, float value) {
  std::uint32_t bits = 0U;
  std::memcpy(&bits, &value, sizeof(bits));
  put_u32(out, bits);
}

void put_wstring(std::vector<std::byte>& out, const std::string& text) {
  put_u16(out, static_cast<std::uint32_t>(text.size()));
  for (const char ch : text) {
    put_u8(out, static_cast<unsigned char>(ch));
  }
}

void patch_u32(std::vector<std::byte>& out, std::size_t offset, std::uint32_t value) {
  out[offset] = static_cast<std::byte>(value & 0xFFU);
  out[offset + 1U] = static_cast<std::byte>((value >> 8) & 0xFFU);
  out[offset + 2U] = static_cast<std::byte>((value >> 16) & 0xFFU);
  out[offset + 3U] = static_cast<std::byte>((value >> 24) & 0xFFU);
}

std::vector<std::byte> build_rich_papyrus_section() {
  std::vector<std::byte> sec;
  put_u16(sec, 2U);

  const std::vector<std::string> strings = {
      "QuestScript", "Quest", "iStage", "Int",
      "MissingModScript", "<undefined>", "OnUpdate", "ActiveState",
  };
  put_u32(sec, static_cast<std::uint32_t>(strings.size()));
  for (const auto& s : strings) {
    put_wstring(sec, s);
  }

  put_u32(sec, 2U);
  put_u32(sec, 0U);
  put_u32(sec, 1U);
  put_u32(sec, 1U);
  put_u32(sec, 2U);
  put_u32(sec, 3U);
  put_u32(sec, 5U);
  put_u32(sec, 1U);
  put_u32(sec, 0U);

  put_u32(sec, 3U);
  put_u32(sec, 1001U);
  put_u32(sec, 0U);
  put_u16(sec, 1U);
  put_u16(sec, 0U);
  put_u8(sec, 0x40U);
  put_u8(sec, 0x01U);
  put_u8(sec, 0x23U);
  put_u8(sec, 1U);

  put_u32(sec, 1002U);
  put_u32(sec, 0U);
  put_u16(sec, 1U);
  put_u16(sec, 0U);
  put_u8(sec, 0x00U);
  put_u8(sec, 0x00U);
  put_u8(sec, 0x00U);
  put_u8(sec, 0U);

  put_u32(sec, 1003U);
  put_u32(sec, 4U);
  put_u16(sec, 1U);
  put_u16(sec, 0U);
  put_u8(sec, 0x40U);
  put_u8(sec, 0x02U);
  put_u8(sec, 0x00U);
  put_u8(sec, 1U);

  put_u32(sec, 2U);
  put_u32(sec, 2001U);
  put_u32(sec, 0U);
  put_u16(sec, 0U);
  put_u16(sec, 0U);
  put_u8(sec, 0x40U);
  put_u8(sec, 0x00U);
  put_u8(sec, 0x10U);
  put_u8(sec, 1U);

  put_u32(sec, 2002U);
  put_u32(sec, 4U);
  put_u16(sec, 0U);
  put_u16(sec, 0U);
  put_u8(sec, 0x40U);
  put_u8(sec, 0x00U);
  put_u8(sec, 0x11U);
  put_u8(sec, 1U);

  put_u32(sec, 2U);
  put_u32(sec, 3001U);
  put_u8(sec, 3U);
  put_u32(sec, 4U);

  put_u32(sec, 3002U);
  put_u8(sec, 1U);
  put_u32(sec, 4U);
  put_u32(sec, 2U);

  put_u32(sec, 9000U);

  put_u32(sec, 2U);
  put_u32(sec, 77U);
  put_u8(sec, 1U);
  put_u8(sec, 0x01U);
  put_u32(sec, 1U);
  put_u32(sec, 2U);
  put_u8(sec, 0U);
  put_u8(sec, 0U);
  put_u32(sec, 0U);
  put_u32(sec, 6U);
  put_u32(sec, 7U);
  put_u32(sec, 12U);
  put_u32(sec, 1001U);

  put_u32(sec, 88U);
  put_u8(sec, 1U);
  put_u8(sec, 0x02U);
  put_u32(sec, 1U);
  put_u32(sec, 0U);
  put_u8(sec, 0U);
  put_u8(sec, 0U);
  put_u32(sec, 4U);
  put_u32(sec, 6U);
  put_u32(sec, 7U);
  put_u32(sec, 99U);
  put_u32(sec, 1003U);

  put_u32(sec, 0xAABBCCDDU);
  return sec;
}

std::vector<std::byte> build_dirty_synthetic_fos() {
  std::vector<std::byte> header;
  put_u32(header, fo4::save::k_save_version);
  put_u32(header, 77U);
  put_wstring(header, "Nora");
  put_u32(header, 32U);
  put_wstring(header, "Diamond City");
  put_wstring(header, "1d.2h.30m");
  put_wstring(header, "HumanRace");
  put_u16(header, 1U);
  put_f32(header, 1200.0F);
  put_f32(header, 2500.0F);
  put_u64(header, 0x01DD26F9A3BF2C30ULL);
  put_u32(header, 1U);
  put_u32(header, 1U);

  std::vector<std::byte> plugins;
  put_u8(plugins, 2U);
  put_wstring(plugins, "Fallout4.esm");
  put_wstring(plugins, "RemovedMod.esp");
  put_u16(plugins, 1U);
  put_wstring(plugins, "RemovedLight.esl");

  std::vector<std::byte> file;
  for (const char ch : std::string("FO4_SAVEGAME")) {
    put_u8(file, static_cast<unsigned char>(ch));
  }
  put_u32(file, static_cast<std::uint32_t>(header.size()));
  file.insert(file.end(), header.begin(), header.end());
  put_u32(file, 0x11223344U);
  put_u8(file, 68U);
  put_wstring(file, "1.10.984");
  put_u32(file, static_cast<std::uint32_t>(plugins.size()));
  file.insert(file.end(), plugins.begin(), plugins.end());

  const std::size_t loc_offset = file.size();
  for (std::size_t i = 0; i < 25U; ++i) {
    put_u32(file, 0U);
  }

  const auto gd1_offset = static_cast<std::uint32_t>(file.size());
  std::vector<std::byte> globals_payload;
  put_u32(globals_payload, 2U);
  put_u8(globals_payload, 0x40U);
  put_u8(globals_payload, 0x00U);
  put_u8(globals_payload, 0x3BU);
  put_f32(globals_payload, 12.0F);
  put_u8(globals_payload, 0x00U);
  put_u8(globals_payload, 0x00U);
  put_u8(globals_payload, 0x01U);
  put_f32(globals_payload, 5.0F);

  put_u32(file, fo4::save::k_global_data_type_globals);
  put_u32(file, static_cast<std::uint32_t>(globals_payload.size()));
  file.insert(file.end(), globals_payload.begin(), globals_payload.end());

  const auto gd2_offset = static_cast<std::uint32_t>(file.size());
  put_u32(file, 100U);
  put_u32(file, 2U);
  put_u16(file, 0xCAFEU);

  const auto cf_offset = static_cast<std::uint32_t>(file.size());
  auto append_cf = [&](std::uint8_t b0, std::uint8_t b1, std::uint8_t b2, std::uint8_t payload_byte) {
    put_u8(file, b0);
    put_u8(file, b1);
    put_u8(file, b2);
    put_u32(file, 0x00000001U);
    put_u8(file, static_cast<std::uint8_t>((0U << 6) | 15U));
    put_u8(file, 68U);
    put_u8(file, 2U);
    put_u8(file, 0U);
    put_u8(file, payload_byte);
    put_u8(file, payload_byte);
  };
  append_cf(0x40U, 0x00U, 0x14U, 0xAAU);
  append_cf(0x00U, 0x00U, 0x01U, 0xBBU);
  append_cf(0x00U, 0x00U, 0x02U, 0xCCU);

  const auto gd3_offset = static_cast<std::uint32_t>(file.size());
  const auto papyrus = build_rich_papyrus_section();
  put_u32(file, fo4::save::k_global_data_type_papyrus);
  put_u32(file, static_cast<std::uint32_t>(papyrus.size()));
  file.insert(file.end(), papyrus.begin(), papyrus.end());

  const auto form_id_offset = static_cast<std::uint32_t>(file.size());
  put_u32(file, 2U);
  put_u32(file, 0x01000800U);
  put_u32(file, 0xFE000801U);

  put_u32(file, 2U);
  put_u32(file, 0x0000003CU);
  put_u32(file, 0x0001F0F0U);

  const auto unk3_offset = static_cast<std::uint32_t>(file.size());
  put_u32(file, 0x55667788U);

  patch_u32(file, loc_offset + 0U, form_id_offset);
  patch_u32(file, loc_offset + 4U, unk3_offset);
  patch_u32(file, loc_offset + 8U, gd1_offset);
  patch_u32(file, loc_offset + 12U, gd2_offset);
  patch_u32(file, loc_offset + 16U, cf_offset);
  patch_u32(file, loc_offset + 20U, gd3_offset);
  patch_u32(file, loc_offset + 24U, 1U);
  patch_u32(file, loc_offset + 28U, 1U);
  patch_u32(file, loc_offset + 32U, 1U);
  patch_u32(file, loc_offset + 36U, 3U);
  return file;
}

std::vector<std::byte> build_valid_f4se_cosave() {
  std::vector<std::byte> out;
  for (const char ch : std::string("F4SE")) {
    put_u8(out, static_cast<unsigned char>(ch));
  }
  put_u32(out, 1U);
  put_u32(out, 0x00070020U);
  put_u32(out, 0x010A3D80U);
  put_u32(out, 1U);
  put_u32(out, 0x54455354U);
  put_u32(out, 1U);
  put_u32(out, 16U);
  put_u32(out, 0x44415441U);
  put_u32(out, 1U);
  put_u32(out, 4U);
  put_u32(out, 0x12345678U);
  return out;
}

void write_bytes_to_file(const std::filesystem::path& path, std::span<const std::byte> bytes) {
  std::ofstream out(path, std::ios::binary | std::ios::trunc);
  ASSERT_TRUE(out.is_open());
  out.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  ASSERT_TRUE(out.good());
}

TEST(SaveCleanerTest, PapyrusSectionRoundTripsFullTablesAndStackFrames) {
  const auto bytes = build_rich_papyrus_section();
  PapyrusSection parsed;
  std::string error;
  ASSERT_TRUE(fo4::save::parse_papyrus_section(bytes, parsed, error)) << error;
  EXPECT_EQ(parsed.header_version, 2U);
  EXPECT_EQ(parsed.strings.size(), 8U);
  EXPECT_EQ(parsed.scripts.size(), 2U);
  ASSERT_EQ(parsed.scripts[0].members.size(), 1U);
  EXPECT_EQ(parsed.scripts[0].members[0].name, "iStage");
  EXPECT_EQ(parsed.scripts[0].members[0].type, "Int");
  EXPECT_EQ(parsed.instances.size(), 3U);
  EXPECT_EQ(parsed.references.size(), 2U);
  EXPECT_EQ(parsed.arrays.size(), 2U);
  EXPECT_EQ(parsed.active_threads.size(), 2U);
  ASSERT_EQ(parsed.active_threads[0].frames.size(), 1U);
  EXPECT_EQ(parsed.active_threads[0].frames[0].script_name, "QuestScript");
  EXPECT_EQ(parsed.active_threads[0].frames[0].base_name, "OnUpdate");
  EXPECT_EQ(parsed.active_threads[0].frames[0].state_name, "ActiveState");
  EXPECT_EQ(parsed.trailing_data.size(), 4U);

  std::vector<std::byte> reencoded;
  ASSERT_TRUE(fo4::save::serialize_papyrus_section(parsed, reencoded, error)) << error;
  EXPECT_EQ(reencoded, bytes);
}

TEST(SaveCleanerTest, AnalyzeSaveHealthDetectsAllIssuesAndF4seCosave) {
  const auto fos = build_dirty_synthetic_fos();
  const auto f4se = build_valid_f4se_cosave();
  const std::vector<std::string> active_load_order = {"Fallout4.esm"};

  SaveHealthReport report;
  std::string error;
  ASSERT_TRUE(fo4::save::analyze_save_health(fos, active_load_order,
                                             std::span<const std::byte>(f4se), report, error))
      << error;

  EXPECT_EQ(report.save_version, fo4::save::k_save_version);
  EXPECT_EQ(report.save_number, 77U);
  EXPECT_EQ(report.player_name, "Nora");
  EXPECT_EQ(report.player_level, 32U);
  EXPECT_EQ(report.string_table_count, 8U);
  EXPECT_EQ(report.string_table_cap, fo4::save::k_papyrus_string_cap);
  EXPECT_FALSE(report.string_table_bloated);
  EXPECT_EQ(report.plugin_count, 2U);
  EXPECT_EQ(report.light_plugin_count, 1U);
  ASSERT_EQ(report.missing_plugins.size(), 1U);
  EXPECT_EQ(report.missing_plugins[0], "RemovedMod.esp");
  ASSERT_EQ(report.missing_light_plugins.size(), 1U);
  EXPECT_EQ(report.missing_light_plugins[0], "RemovedLight.esl");
  EXPECT_EQ(report.unattached_instance_count, 1U);
  ASSERT_EQ(report.unattached_instance_ids.size(), 1U);
  EXPECT_EQ(report.unattached_instance_ids[0], 1002U);
  EXPECT_EQ(report.undefined_element_count, 4U);
  EXPECT_EQ(report.active_thread_count, 2U);
  EXPECT_EQ(report.change_form_count, 3U);
  EXPECT_EQ(report.orphan_change_form_count, 2U);
  EXPECT_EQ(report.global_variable_count, 2U);
  EXPECT_EQ(report.f4se_status, F4seCosaveStatus::Valid);
  EXPECT_EQ(report.f4se_plugin_count, 1U);
  EXPECT_EQ(report.f4se_chunk_count, 1U);
}

TEST(SaveCleanerTest, CleanSaveDryRunAndApplyRoundTripVerification) {
  const auto fos = build_dirty_synthetic_fos();

  SaveCleanOptions opts;
  opts.dry_run = true;
  opts.purge_unattached_instances = true;
  opts.purge_undefined_elements = true;
  opts.purge_orphan_change_forms = true;
  opts.terminate_thread_ids = {88U};
  opts.active_load_order = {"Fallout4.esm"};
  opts.global_edits = {{0x0000003BU, 18.5F}};

  SaveCleanResult preview;
  std::string error;
  ASSERT_TRUE(fo4::save::clean_save(fos, opts, preview, error)) << error;
  EXPECT_TRUE(preview.dry_run);
  EXPECT_EQ(preview.removed_unattached_instances, 1U);
  EXPECT_EQ(preview.removed_undefined_elements, 4U);
  EXPECT_EQ(preview.terminated_threads, 1U);
  EXPECT_EQ(preview.removed_orphan_change_forms, 2U);
  EXPECT_EQ(preview.edited_globals, 1U);
  EXPECT_TRUE(preview.cleaned_bytes.empty());

  opts.dry_run = false;
  SaveCleanResult applied;
  ASSERT_TRUE(fo4::save::clean_save(fos, opts, applied, error)) << error;
  EXPECT_FALSE(applied.dry_run);
  EXPECT_GT(applied.cleaned_size, 0U);
  EXPECT_LT(applied.cleaned_size, applied.original_size);
  EXPECT_EQ(applied.cleaned_bytes.size(), applied.cleaned_size);

  SaveFile reparsed;
  ASSERT_TRUE(fo4::save::parse_save_file(applied.cleaned_bytes, reparsed, error)) << error;
  EXPECT_EQ(reparsed.header.player_name, "Nora");
  EXPECT_EQ(reparsed.change_forms.size(), 1U);
  EXPECT_EQ(reparsed.change_forms[0].ref_id_value(), 0x14U);
  ASSERT_TRUE(reparsed.papyrus.has_value());
  EXPECT_EQ(reparsed.papyrus->scripts.size(), 1U);
  EXPECT_EQ(reparsed.papyrus->instances.size(), 1U);
  EXPECT_EQ(reparsed.papyrus->instances[0].id, 1001U);
  EXPECT_EQ(reparsed.papyrus->references.size(), 1U);
  EXPECT_EQ(reparsed.papyrus->arrays.size(), 1U);
  ASSERT_EQ(reparsed.papyrus->active_threads.size(), 1U);
  EXPECT_EQ(reparsed.papyrus->active_threads[0].thread_id, 77U);
  EXPECT_EQ(reparsed.papyrus->trailing_data.size(), 4U);

  // Regression: the writer dropped the visited-worldspace array between the FormID array and unknown table 3.
  const auto u32_at = [&](std::size_t offset) {
    std::uint32_t value = 0U;
    std::memcpy(&value, applied.cleaned_bytes.data() + offset, sizeof(value));
    return value;
  };
  const std::size_t worldspaces = reparsed.location_table.form_id_array_count_offset + 4U + 4U * reparsed.form_id_array.size();
  ASSERT_EQ(reparsed.location_table.unknown_table_3_offset, worldspaces + 12U);
  EXPECT_EQ(u32_at(worldspaces), 2U);
  EXPECT_EQ(u32_at(worldspaces + 4U), 0x0000003CU);
  EXPECT_EQ(u32_at(worldspaces + 8U), 0x0001F0F0U);
  EXPECT_EQ(u32_at(reparsed.location_table.unknown_table_3_offset), 0x55667788U);

  const auto* globals_entry = reparsed.find_global_data(fo4::save::k_global_data_type_globals);
  ASSERT_NE(globals_entry, nullptr);
  std::vector<GlobalVariableEntry> globals;
  ASSERT_TRUE(fo4::save::parse_global_variables(
      SaveFile::global_data_bytes(applied.cleaned_bytes, *globals_entry),
      reparsed.form_id_array, globals, error))
      << error;
  ASSERT_EQ(globals.size(), 2U);
  EXPECT_FLOAT_EQ(globals[0].value, 18.5F);
  EXPECT_FLOAT_EQ(globals[1].value, 5.0F);

  SaveHealthReport after_health;
  ASSERT_TRUE(fo4::save::analyze_save_health(applied.cleaned_bytes, opts.active_load_order,
                                             std::nullopt, after_health, error))
      << error;
  EXPECT_EQ(after_health.unattached_instance_count, 0U);
  EXPECT_EQ(after_health.undefined_element_count, 0U);
  EXPECT_EQ(after_health.orphan_change_form_count, 0U);
  EXPECT_EQ(after_health.active_thread_count, 1U);
}

TEST(SaveCleanerTest, DiskCleanCreatesBackupAndAutoDetectsF4se) {
  TempDir dir("disk_backup");
  const auto fos_path = dir.path() / "Save1.fos";
  const auto f4se_path = dir.path() / "Save1.f4se";
  const auto bak_path = dir.path() / "Save1.fos.bak";

  const auto fos = build_dirty_synthetic_fos();
  const auto f4se = build_valid_f4se_cosave();
  write_bytes_to_file(fos_path, fos);
  write_bytes_to_file(f4se_path, f4se);

  const std::vector<std::string> active = {"Fallout4.esm"};
  SaveHealthReport health;
  std::string error;
  ASSERT_TRUE(fo4::save::analyze_save_health_file(fos_path, active, health, error)) << error;
  EXPECT_EQ(health.f4se_status, F4seCosaveStatus::Valid);

  SaveCleanOptions opts;
  opts.dry_run = false;
  opts.purge_unattached_instances = true;
  opts.purge_undefined_elements = true;
  opts.active_load_order = active;

  SaveCleanResult result;
  ASSERT_TRUE(fo4::save::clean_save_file(fos_path, fos_path, opts, true, result, error)) << error;
  EXPECT_TRUE(std::filesystem::exists(bak_path));

  SaveHealthReport after_disk;
  ASSERT_TRUE(fo4::save::analyze_save_health_file(fos_path, active, after_disk, error)) << error;
  EXPECT_EQ(after_disk.unattached_instance_count, 0U);
  EXPECT_EQ(after_disk.undefined_element_count, 0U);
}

// Detects: cleaned bytes that do not parse back must be refused before the save is written or its backups rotate.
TEST(SaveCleanerTest, CommitCleanedSaveRefusesBytesThatDoNotParseAndTouchesNothing) {
  TempDir dir("commit_refusal");
  const auto fos_path = dir.path() / "Save1.fos";
  const auto fos = build_dirty_synthetic_fos();
  write_bytes_to_file(fos_path, fos);

  std::vector<std::byte> garbage(64U, std::byte{0x5A});
  std::string error;
  EXPECT_FALSE(fo4::save::commit_cleaned_save(fos_path, fos_path, fos, garbage, true, error));
  EXPECT_NE(error.find("does not parse"), std::string::npos) << error;

  std::ifstream in(fos_path, std::ios::binary);
  const std::vector<char> on_disk((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  ASSERT_EQ(on_disk.size(), fos.size());
  EXPECT_EQ(std::memcmp(on_disk.data(), fos.data(), fos.size()), 0);
  EXPECT_FALSE(std::filesystem::exists(dir.path() / "Save1.fos.bak"));
}

// Detects: a valid cleaned save must still commit through the re-parse gate and keep the in-place backup.
TEST(SaveCleanerTest, CommitCleanedSaveWritesParsedBytesAndKeepsBackup) {
  TempDir dir("commit_accept");
  const auto fos_path = dir.path() / "Save1.fos";
  const auto fos = build_dirty_synthetic_fos();
  write_bytes_to_file(fos_path, fos);

  SaveCleanOptions opts;
  opts.dry_run = false;
  opts.active_load_order = {"Fallout4.esm"};
  SaveCleanResult cleaned;
  std::string error;
  ASSERT_TRUE(fo4::save::clean_save(fos, opts, cleaned, error)) << error;
  ASSERT_TRUE(fo4::save::commit_cleaned_save(fos_path, fos_path, fos, cleaned.cleaned_bytes, true, error)) << error;
  EXPECT_EQ(std::filesystem::file_size(fos_path), cleaned.cleaned_bytes.size());
  EXPECT_EQ(std::filesystem::file_size(dir.path() / "Save1.fos.bak"), fos.size());
}

// Detects: a dry-run clean_save_file must never reach commit_cleaned_save, so it neither writes nor rotates backups.
TEST(SaveCleanerTest, DryRunCleanSaveFileWritesNothingAndKeepsNoBackup) {
  TempDir dir("dry_run_no_commit");
  const auto fos_path = dir.path() / "Save1.fos";
  const auto fos = build_dirty_synthetic_fos();
  write_bytes_to_file(fos_path, fos);

  SaveCleanOptions opts;
  opts.dry_run = true;
  opts.purge_unattached_instances = true;
  opts.active_load_order = {"Fallout4.esm"};
  SaveCleanResult result;
  std::string error;
  ASSERT_TRUE(fo4::save::clean_save_file(fos_path, fos_path, opts, true, result, error)) << error;
  EXPECT_TRUE(result.dry_run);

  std::ifstream in(fos_path, std::ios::binary);
  const std::vector<char> on_disk((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
  ASSERT_EQ(on_disk.size(), fos.size());
  EXPECT_EQ(std::memcmp(on_disk.data(), fos.data(), fos.size()), 0);
  EXPECT_FALSE(std::filesystem::exists(dir.path() / "Save1.fos.bak"));
}

TEST(SaveCleanerTest, CApiAnalyzePreviewAndApplyRoundTrip) {
  const auto fos = build_dirty_synthetic_fos();
  const auto f4se = build_valid_f4se_cosave();
  const char* active_plugins[] = {"Fallout4.esm"};

  radicle_save_health health{};
  ASSERT_EQ(radicle_save_analyze(reinterpret_cast<const uint8_t*>(fos.data()), fos.size(),
                                 active_plugins, 1U,
                                 reinterpret_cast<const uint8_t*>(f4se.data()), f4se.size(),
                                 &health),
            RADICLE_STATUS_OK);
  EXPECT_EQ(health.unattached_instance_count, 1U);
  EXPECT_EQ(health.undefined_element_count, 4U);
  EXPECT_EQ(health.orphan_change_form_count, 2U);
  EXPECT_EQ(health.f4se_status, RADICLE_F4SE_COSAVE_VALID);

  const uint32_t kill_threads[] = {88U};
  const radicle_save_global_edit edits[] = {{0x0000003BU, 6.0F}};
  radicle_save_clean_options opts{};
  opts.purge_unattached_instances = 1;
  opts.purge_undefined_elements = 1;
  opts.purge_orphan_change_forms = 1;
  opts.terminate_thread_ids = kill_threads;
  opts.terminate_thread_count = 1U;
  opts.active_plugins = active_plugins;
  opts.active_plugin_count = 1U;
  opts.global_edits = edits;
  opts.global_edit_count = 1U;
  opts.create_backup = 1;

  radicle_save_clean_report preview{};
  ASSERT_EQ(radicle_save_preview_clean(reinterpret_cast<const uint8_t*>(fos.data()), fos.size(),
                                       &opts, &preview),
            RADICLE_STATUS_OK);
  EXPECT_EQ(preview.dry_run, 1);
  EXPECT_EQ(preview.removed_unattached_instances, 1U);
  EXPECT_EQ(preview.removed_undefined_elements, 4U);
  EXPECT_EQ(preview.terminated_threads, 1U);
  EXPECT_EQ(preview.removed_orphan_change_forms, 2U);
  EXPECT_EQ(preview.edited_globals, 1U);

  radicle_save_clean_report applied{};
  uint8_t* cleaned_bytes = nullptr;
  size_t cleaned_size = 0U;
  ASSERT_EQ(radicle_save_apply_clean(reinterpret_cast<const uint8_t*>(fos.data()), fos.size(),
                                     &opts, &applied, &cleaned_bytes, &cleaned_size),
            RADICLE_STATUS_OK);
  ASSERT_NE(cleaned_bytes, nullptr);
  EXPECT_GT(cleaned_size, 0U);
  EXPECT_EQ(applied.cleaned_size, cleaned_size);

  radicle_save_health after{};
  ASSERT_EQ(radicle_save_analyze(cleaned_bytes, cleaned_size, active_plugins, 1U,
                                 nullptr, 0U, &after),
            RADICLE_STATUS_OK);
  EXPECT_EQ(after.unattached_instance_count, 0U);
  EXPECT_EQ(after.undefined_element_count, 0U);
  EXPECT_EQ(after.orphan_change_form_count, 0U);
  EXPECT_EQ(after.active_thread_count, 1U);
  EXPECT_EQ(after.f4se_status, RADICLE_F4SE_COSAVE_MISSING);
  radicle_free_bytes(cleaned_bytes);

  EXPECT_EQ(radicle_save_analyze(nullptr, 10U, nullptr, 0U, nullptr, 0U, &health),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

}
