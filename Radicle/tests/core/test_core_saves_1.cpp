#include "core_test_common.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_save.h"
#include "fo4/io/binary_file.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/save/papyrus_section.hpp"
#include "fo4/save/save_file.hpp"
#include "fo4/papyrus/value.hpp"
namespace sec_test_save_cleaner {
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
std::vector<std::byte> build_rich_papyrus_section() {
  std::vector<std::byte> sec;
  fo4::test::core_common::put_u16(sec, 2U);
  const std::vector<std::string> strings = {
      "QuestScript", "Quest", "iStage", "Int",
      "MissingModScript", "<undefined>", "OnUpdate", "ActiveState",
  };
  fo4::test::core_common::put_u32(sec, static_cast<std::uint32_t>(strings.size()));
  for (const auto& s : strings) {
    fo4::test::core_common::put_wstring(sec, s);
  }
  fo4::test::core_common::put_u32(sec, 2U);
  fo4::test::core_common::put_u32(sec, 0U);
  fo4::test::core_common::put_u32(sec, 1U);
  fo4::test::core_common::put_u32(sec, 1U);
  fo4::test::core_common::put_u32(sec, 2U);
  fo4::test::core_common::put_u32(sec, 3U);
  fo4::test::core_common::put_u32(sec, 5U);
  fo4::test::core_common::put_u32(sec, 1U);
  fo4::test::core_common::put_u32(sec, 0U);
  fo4::test::core_common::put_u32(sec, 3U);
  fo4::test::core_common::put_u32(sec, 1001U);
  fo4::test::core_common::put_u32(sec, 0U);
  fo4::test::core_common::put_u16(sec, 1U);
  fo4::test::core_common::put_u16(sec, 0U);
  fo4::test::core_common::put_u8(sec, 0x40U);
  fo4::test::core_common::put_u8(sec, 0x01U);
  fo4::test::core_common::put_u8(sec, 0x23U);
  fo4::test::core_common::put_u8(sec, 1U);
  fo4::test::core_common::put_u32(sec, 1002U);
  fo4::test::core_common::put_u32(sec, 0U);
  fo4::test::core_common::put_u16(sec, 1U);
  fo4::test::core_common::put_u16(sec, 0U);
  fo4::test::core_common::put_u8(sec, 0x00U);
  fo4::test::core_common::put_u8(sec, 0x00U);
  fo4::test::core_common::put_u8(sec, 0x00U);
  fo4::test::core_common::put_u8(sec, 0U);
  fo4::test::core_common::put_u32(sec, 1003U);
  fo4::test::core_common::put_u32(sec, 4U);
  fo4::test::core_common::put_u16(sec, 1U);
  fo4::test::core_common::put_u16(sec, 0U);
  fo4::test::core_common::put_u8(sec, 0x40U);
  fo4::test::core_common::put_u8(sec, 0x02U);
  fo4::test::core_common::put_u8(sec, 0x00U);
  fo4::test::core_common::put_u8(sec, 1U);
  fo4::test::core_common::put_u32(sec, 2U);
  fo4::test::core_common::put_u32(sec, 2001U);
  fo4::test::core_common::put_u32(sec, 0U);
  fo4::test::core_common::put_u16(sec, 0U);
  fo4::test::core_common::put_u16(sec, 0U);
  fo4::test::core_common::put_u8(sec, 0x40U);
  fo4::test::core_common::put_u8(sec, 0x00U);
  fo4::test::core_common::put_u8(sec, 0x10U);
  fo4::test::core_common::put_u8(sec, 1U);
  fo4::test::core_common::put_u32(sec, 2002U);
  fo4::test::core_common::put_u32(sec, 4U);
  fo4::test::core_common::put_u16(sec, 0U);
  fo4::test::core_common::put_u16(sec, 0U);
  fo4::test::core_common::put_u8(sec, 0x40U);
  fo4::test::core_common::put_u8(sec, 0x00U);
  fo4::test::core_common::put_u8(sec, 0x11U);
  fo4::test::core_common::put_u8(sec, 1U);
  fo4::test::core_common::put_u32(sec, 2U);
  fo4::test::core_common::put_u32(sec, 3001U);
  fo4::test::core_common::put_u8(sec, 3U);
  fo4::test::core_common::put_u32(sec, 4U);
  fo4::test::core_common::put_u32(sec, 3002U);
  fo4::test::core_common::put_u8(sec, 1U);
  fo4::test::core_common::put_u32(sec, 4U);
  fo4::test::core_common::put_u32(sec, 2U);
  fo4::test::core_common::put_u32(sec, 9000U);
  fo4::test::core_common::put_u32(sec, 2U);
  fo4::test::core_common::put_u32(sec, 77U);
  fo4::test::core_common::put_u8(sec, 1U);
  fo4::test::core_common::put_u8(sec, 0x01U);
  fo4::test::core_common::put_u32(sec, 1U);
  fo4::test::core_common::put_u32(sec, 2U);
  fo4::test::core_common::put_u8(sec, 0U);
  fo4::test::core_common::put_u8(sec, 0U);
  fo4::test::core_common::put_u32(sec, 0U);
  fo4::test::core_common::put_u32(sec, 6U);
  fo4::test::core_common::put_u32(sec, 7U);
  fo4::test::core_common::put_u32(sec, 12U);
  fo4::test::core_common::put_u32(sec, 1001U);
  fo4::test::core_common::put_u32(sec, 88U);
  fo4::test::core_common::put_u8(sec, 1U);
  fo4::test::core_common::put_u8(sec, 0x02U);
  fo4::test::core_common::put_u32(sec, 1U);
  fo4::test::core_common::put_u32(sec, 0U);
  fo4::test::core_common::put_u8(sec, 0U);
  fo4::test::core_common::put_u8(sec, 0U);
  fo4::test::core_common::put_u32(sec, 4U);
  fo4::test::core_common::put_u32(sec, 6U);
  fo4::test::core_common::put_u32(sec, 7U);
  fo4::test::core_common::put_u32(sec, 99U);
  fo4::test::core_common::put_u32(sec, 1003U);
  fo4::test::core_common::put_u32(sec, 0xAABBCCDDU);
  return sec;
}
std::vector<std::byte> build_dirty_synthetic_fos() {
  std::vector<std::byte> header;
  fo4::test::core_common::put_u32(header, fo4::save::k_save_version);
  fo4::test::core_common::put_u32(header, 77U);
  fo4::test::core_common::put_wstring(header, "Nora");
  fo4::test::core_common::put_u32(header, 32U);
  fo4::test::core_common::put_wstring(header, "Diamond City");
  fo4::test::core_common::put_wstring(header, "1d.2h.30m");
  fo4::test::core_common::put_wstring(header, "HumanRace");
  fo4::test::core_common::put_u16(header, 1U);
  fo4::test::core_common::put_f32(header, 1200.0F);
  fo4::test::core_common::put_f32(header, 2500.0F);
  fo4::test::core_common::put_u64(header, 0x01DD26F9A3BF2C30ULL);
  fo4::test::core_common::put_u32(header, 1U);
  fo4::test::core_common::put_u32(header, 1U);
  std::vector<std::byte> plugins;
  fo4::test::core_common::put_u8(plugins, 2U);
  fo4::test::core_common::put_wstring(plugins, "Fallout4.esm");
  fo4::test::core_common::put_wstring(plugins, "RemovedMod.esp");
  fo4::test::core_common::put_u16(plugins, 1U);
  fo4::test::core_common::put_wstring(plugins, "RemovedLight.esl");
  std::vector<std::byte> file;
  for (const char ch : std::string("FO4_SAVEGAME")) {
    fo4::test::core_common::put_u8(file, static_cast<unsigned char>(ch));
  }
  fo4::test::core_common::put_u32(file, static_cast<std::uint32_t>(header.size()));
  file.insert(file.end(), header.begin(), header.end());
  fo4::test::core_common::put_u32(file, 0x11223344U);
  fo4::test::core_common::put_u8(file, 68U);
  fo4::test::core_common::put_wstring(file, "1.10.984");
  fo4::test::core_common::put_u32(file, static_cast<std::uint32_t>(plugins.size()));
  file.insert(file.end(), plugins.begin(), plugins.end());
  const std::size_t loc_offset = file.size();
  for (std::size_t i = 0; i < 25U; ++i) {
    fo4::test::core_common::put_u32(file, 0U);
  }
  const auto gd1_offset = static_cast<std::uint32_t>(file.size());
  std::vector<std::byte> globals_payload;
  fo4::test::core_common::put_u32(globals_payload, 2U);
  fo4::test::core_common::put_u8(globals_payload, 0x40U);
  fo4::test::core_common::put_u8(globals_payload, 0x00U);
  fo4::test::core_common::put_u8(globals_payload, 0x3BU);
  fo4::test::core_common::put_f32(globals_payload, 12.0F);
  fo4::test::core_common::put_u8(globals_payload, 0x00U);
  fo4::test::core_common::put_u8(globals_payload, 0x00U);
  fo4::test::core_common::put_u8(globals_payload, 0x01U);
  fo4::test::core_common::put_f32(globals_payload, 5.0F);
  fo4::test::core_common::put_u32(file, fo4::save::k_global_data_type_globals);
  fo4::test::core_common::put_u32(file, static_cast<std::uint32_t>(globals_payload.size()));
  file.insert(file.end(), globals_payload.begin(), globals_payload.end());
  const auto gd2_offset = static_cast<std::uint32_t>(file.size());
  fo4::test::core_common::put_u32(file, 100U);
  fo4::test::core_common::put_u32(file, 2U);
  fo4::test::core_common::put_u16(file, 0xCAFEU);
  const auto cf_offset = static_cast<std::uint32_t>(file.size());
  auto append_cf = [&](std::uint8_t b0, std::uint8_t b1, std::uint8_t b2, std::uint8_t payload_byte) {
    fo4::test::core_common::put_u8(file, b0);
    fo4::test::core_common::put_u8(file, b1);
    fo4::test::core_common::put_u8(file, b2);
    fo4::test::core_common::put_u32(file, 0x00000001U);
    fo4::test::core_common::put_u8(file, static_cast<std::uint8_t>((0U << 6) | 15U));
    fo4::test::core_common::put_u8(file, 68U);
    fo4::test::core_common::put_u8(file, 2U);
    fo4::test::core_common::put_u8(file, 0U);
    fo4::test::core_common::put_u8(file, payload_byte);
    fo4::test::core_common::put_u8(file, payload_byte);
  };
  append_cf(0x40U, 0x00U, 0x14U, 0xAAU);
  append_cf(0x00U, 0x00U, 0x01U, 0xBBU);
  append_cf(0x00U, 0x00U, 0x02U, 0xCCU);
  const auto gd3_offset = static_cast<std::uint32_t>(file.size());
  const auto papyrus = build_rich_papyrus_section();
  fo4::test::core_common::put_u32(file, fo4::save::k_global_data_type_papyrus);
  fo4::test::core_common::put_u32(file, static_cast<std::uint32_t>(papyrus.size()));
  file.insert(file.end(), papyrus.begin(), papyrus.end());
  const auto form_id_offset = static_cast<std::uint32_t>(file.size());
  fo4::test::core_common::put_u32(file, 2U);
  fo4::test::core_common::put_u32(file, 0x01000800U);
  fo4::test::core_common::put_u32(file, 0xFE000801U);
  fo4::test::core_common::put_u32(file, 2U);
  fo4::test::core_common::put_u32(file, 0x0000003CU);
  fo4::test::core_common::put_u32(file, 0x0001F0F0U);
  const auto unk3_offset = static_cast<std::uint32_t>(file.size());
  fo4::test::core_common::put_u32(file, 0x55667788U);
  fo4::test::core_common::patch_u32(file, loc_offset + 0U, form_id_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 4U, unk3_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 8U, gd1_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 12U, gd2_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 16U, cf_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 20U, gd3_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 24U, 1U);
  fo4::test::core_common::patch_u32(file, loc_offset + 28U, 1U);
  fo4::test::core_common::patch_u32(file, loc_offset + 32U, 1U);
  fo4::test::core_common::patch_u32(file, loc_offset + 36U, 3U);
  return file;
}
std::vector<std::byte> build_valid_f4se_cosave() {
  std::vector<std::byte> out;
  for (const char ch : std::string("F4SE")) {
    fo4::test::core_common::put_u8(out, static_cast<unsigned char>(ch));
  }
  fo4::test::core_common::put_u32(out, 1U);
  fo4::test::core_common::put_u32(out, 0x00070020U);
  fo4::test::core_common::put_u32(out, 0x010A3D80U);
  fo4::test::core_common::put_u32(out, 1U);
  fo4::test::core_common::put_u32(out, 0x54455354U);
  fo4::test::core_common::put_u32(out, 1U);
  fo4::test::core_common::put_u32(out, 16U);
  fo4::test::core_common::put_u32(out, 0x44415441U);
  fo4::test::core_common::put_u32(out, 1U);
  fo4::test::core_common::put_u32(out, 4U);
  fo4::test::core_common::put_u32(out, 0x12345678U);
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
// Regression: a partial load order (a few loaded plugins) reported installed mods as missing and cleaning stripped
// them.
TEST(SaveCleanerTest, PluginsAreOnlyMissingFromTheLoadOrderTheSaveWasMadeWith) {
  const auto fos = build_dirty_synthetic_fos();
  const auto* bytes = reinterpret_cast<const uint8_t*>(fos.data());
  for (const bool has_master : {true, false}) {
    const char* active[] = {has_master ? "fallout4.ESM" : "Unrelated.esp"};
    int32_t comparable = -1;
    char** full = nullptr;
    char** light = nullptr;
    size_t full_count = 0;
    size_t light_count = 0;
    ASSERT_EQ(radicle_save_missing_plugins(bytes, fos.size(), active, 1U, &comparable, &full, &full_count, &light,
                                           &light_count),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    EXPECT_EQ(comparable, has_master ? 1 : 0);
    ASSERT_EQ(full_count, has_master ? 1U : 0U);
    ASSERT_EQ(light_count, has_master ? 1U : 0U);
    if (has_master) {
      EXPECT_STREQ(full[0], "RemovedMod.esp");
      EXPECT_STREQ(light[0], "RemovedLight.esl");
    }
    radicle_free_string_array(full, full_count);
    radicle_free_string_array(light, light_count);
  }
  SaveCleanOptions opts;
  opts.dry_run = true;
  opts.purge_orphan_change_forms = true;
  opts.active_load_order = {"Unrelated.esp"};
  fo4::save::SaveCleanResult result;
  std::string error;
  ASSERT_TRUE(fo4::save::clean_save(fos, opts, result, error)) << error;
  EXPECT_EQ(result.removed_orphan_change_forms, 0U);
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
// Detects: a save replaced between the report and the clean is purged by the list confirmed for the old one.
TEST(SaveCleanerTest, CheckedCleanRefusesASaveThatNoLongerHoldsTheCheckedBytes) {
  TempDir dir("checked_clean");
  const auto fos_path = dir.path() / "Save1.fos";
  const auto bak_path = dir.path() / "Save1.fos.bak";
  const auto fos = build_dirty_synthetic_fos();
  auto checked = fos;
  checked.back() ^= std::byte{1};
  write_bytes_to_file(fos_path, fos);
  const std::string path = fo4::io::utf8(fos_path);
  const auto* bytes = reinterpret_cast<const uint8_t*>(checked.data());
  const char* active[] = {"Fallout4.esm"};
  radicle_save_clean_options options{};
  options.purge_unattached_instances = 1;
  options.active_plugins = active;
  options.active_plugin_count = 1U;
  options.create_backup = 1;
  radicle_save_clean_report report{};
  EXPECT_EQ(radicle_save_apply_checked_clean_file(path.c_str(), bytes, checked.size(), path.c_str(), &options, &report),
            RADICLE_STATUS_IO_ERROR);
  EXPECT_NE(std::string_view{radicle_last_error()}.find("changed"), std::string_view::npos);
  EXPECT_TRUE(fo4::io::file_matches_bytes(fos_path, fos));
  EXPECT_FALSE(std::filesystem::exists(bak_path));

  bytes = reinterpret_cast<const uint8_t*>(fos.data());
  ASSERT_EQ(radicle_save_apply_checked_clean_file(path.c_str(), bytes, fos.size(), path.c_str(), &options, &report),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_TRUE(fo4::io::file_matches_bytes(bak_path, fos));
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
}  // namespace sec_test_save_cleaner
namespace sec_test_save_file {
namespace {
using fo4::save::PapyrusSectionHeader;
using fo4::save::SaveFile;
std::vector<std::byte> build_papyrus_section_v2() {
  std::vector<std::byte> sec;
  fo4::test::core_common::put_u16(sec, 2U);
  const std::vector<std::string> strings = {"QuestScript", "Quest", "iStage", "Int"};
  fo4::test::core_common::put_u32(sec, static_cast<std::uint32_t>(strings.size()));
  for (const auto& s : strings) {
    fo4::test::core_common::put_wstring(sec, s);
  }
  fo4::test::core_common::put_u32(sec, 1U);
  fo4::test::core_common::put_u32(sec, 0U);
  fo4::test::core_common::put_u32(sec, 1U);
  fo4::test::core_common::put_u32(sec, 1U);
  fo4::test::core_common::put_u32(sec, 2U);
  fo4::test::core_common::put_u32(sec, 3U);
  fo4::test::core_common::put_u32(sec, 2U);
  fo4::test::core_common::put_u32(sec, 1001U);
  fo4::test::core_common::put_u32(sec, 0U);
  fo4::test::core_common::put_u16(sec, 0x0001U);
  fo4::test::core_common::put_u16(sec, 0x0000U);
  fo4::test::core_common::put_u8(sec, 0x40U);
  fo4::test::core_common::put_u8(sec, 0x01U);
  fo4::test::core_common::put_u8(sec, 0x23U);
  fo4::test::core_common::put_u8(sec, 1U);
  fo4::test::core_common::put_u32(sec, 1002U);
  fo4::test::core_common::put_u32(sec, 0U);
  fo4::test::core_common::put_u16(sec, 0x0002U);
  fo4::test::core_common::put_u16(sec, 0x0004U);
  fo4::test::core_common::put_u8(sec, 0x80U);
  fo4::test::core_common::put_u8(sec, 0x00U);
  fo4::test::core_common::put_u8(sec, 0x05U);
  fo4::test::core_common::put_u8(sec, 0U);
  return sec;
}
std::vector<std::byte> build_synthetic_fos(bool include_papyrus = true,
                                           std::uint8_t change_form_len_code = 0U) {
  std::vector<std::byte> header;
  fo4::test::core_common::put_u32(header, fo4::save::k_save_version);
  fo4::test::core_common::put_u32(header, 42U);
  fo4::test::core_common::put_wstring(header, "Nate");
  fo4::test::core_common::put_u32(header, 18U);
  fo4::test::core_common::put_wstring(header, "Sanctuary Hills");
  fo4::test::core_common::put_wstring(header, "0d.5h.12m");
  fo4::test::core_common::put_wstring(header, "HumanRace");
  fo4::test::core_common::put_u16(header, 0U);
  fo4::test::core_common::put_f32(header, 250.0F);
  fo4::test::core_common::put_f32(header, 500.0F);
  fo4::test::core_common::put_u64(header, 0x01DD26F9A3BF2C30ULL);
  fo4::test::core_common::put_u32(header, 1U);
  fo4::test::core_common::put_u32(header, 1U);
  std::vector<std::byte> plugins;
  fo4::test::core_common::put_u8(plugins, 2U);
  fo4::test::core_common::put_wstring(plugins, "Fallout4.esm");
  fo4::test::core_common::put_wstring(plugins, "DLCCoast.esm");
  fo4::test::core_common::put_u16(plugins, 1U);
  fo4::test::core_common::put_wstring(plugins, "ccBGSFO4001.esl");
  std::vector<std::byte> file;
  for (const char ch : std::string("FO4_SAVEGAME")) {
    fo4::test::core_common::put_u8(file, static_cast<unsigned char>(ch));
  }
  fo4::test::core_common::put_u32(file, static_cast<std::uint32_t>(header.size()));
  file.insert(file.end(), header.begin(), header.end());
  fo4::test::core_common::put_u32(file, 0x11223344U);
  fo4::test::core_common::put_u8(file, 68U);
  fo4::test::core_common::put_wstring(file, "1.10.984");
  fo4::test::core_common::put_u32(file, static_cast<std::uint32_t>(plugins.size()));
  file.insert(file.end(), plugins.begin(), plugins.end());
  const std::size_t loc_offset = file.size();
  for (std::size_t i = 0; i < 25U; ++i) {
    fo4::test::core_common::put_u32(file, 0U);
  }
  const auto gd1_offset = static_cast<std::uint32_t>(file.size());
  fo4::test::core_common::put_u32(file, fo4::save::k_global_data_type_globals);
  fo4::test::core_common::put_u32(file, 4U);
  fo4::test::core_common::put_u32(file, 0xDEADBEEFU);
  const auto gd2_offset = static_cast<std::uint32_t>(file.size());
  fo4::test::core_common::put_u32(file, 100U);
  fo4::test::core_common::put_u32(file, 2U);
  fo4::test::core_common::put_u16(file, 0xCAFEU);
  const auto cf_offset = static_cast<std::uint32_t>(file.size());
  fo4::test::core_common::put_u8(file, 0x40U);
  fo4::test::core_common::put_u8(file, 0x00U);
  fo4::test::core_common::put_u8(file, 0x14U);
  fo4::test::core_common::put_u32(file, 0x00000003U);
  fo4::test::core_common::put_u8(file, static_cast<std::uint8_t>((0U << 6) | 15U));
  fo4::test::core_common::put_u8(file, 68U);
  fo4::test::core_common::put_u8(file, 3U);
  fo4::test::core_common::put_u8(file, 0U);
  fo4::test::core_common::put_u8(file, 0xAAU);
  fo4::test::core_common::put_u8(file, 0xBBU);
  fo4::test::core_common::put_u8(file, 0xCCU);
  fo4::test::core_common::put_u8(file, 0x80U);
  fo4::test::core_common::put_u8(file, 0x01U);
  fo4::test::core_common::put_u8(file, 0x02U);
  fo4::test::core_common::put_u32(file, 0x000000F0U);
  fo4::test::core_common::put_u8(file, static_cast<std::uint8_t>((change_form_len_code << 6) | 22U));
  fo4::test::core_common::put_u8(file, 68U);
  if (change_form_len_code == 0U) {
    fo4::test::core_common::put_u8(file, 2U);
    fo4::test::core_common::put_u8(file, 16U);
  } else if (change_form_len_code == 1U) {
    fo4::test::core_common::put_u16(file, 2U);
    fo4::test::core_common::put_u16(file, 16U);
  } else if (change_form_len_code == 2U) {
    fo4::test::core_common::put_u32(file, 2U);
    fo4::test::core_common::put_u32(file, 16U);
  }
  fo4::test::core_common::put_u8(file, 0x11U);
  fo4::test::core_common::put_u8(file, 0x22U);
  const auto gd3_offset = static_cast<std::uint32_t>(file.size());
  std::uint32_t gd3_count = 0U;
  if (include_papyrus) {
    const auto papyrus_bytes = build_papyrus_section_v2();
    fo4::test::core_common::put_u32(file, fo4::save::k_global_data_type_papyrus);
    fo4::test::core_common::put_u32(file, static_cast<std::uint32_t>(papyrus_bytes.size()));
    file.insert(file.end(), papyrus_bytes.begin(), papyrus_bytes.end());
    gd3_count = 1U;
  }
  const auto formid_offset = static_cast<std::uint32_t>(file.size());
  fo4::test::core_common::put_u32(file, 3U);
  fo4::test::core_common::put_u32(file, 0x00000014U);
  fo4::test::core_common::put_u32(file, 0x01000800U);
  fo4::test::core_common::put_u32(file, 0xFE000001U);
  fo4::test::core_common::patch_u32(file, loc_offset + 0U, formid_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 4U, 0U);
  fo4::test::core_common::patch_u32(file, loc_offset + 8U, gd1_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 12U, gd2_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 16U, cf_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 20U, gd3_offset);
  fo4::test::core_common::patch_u32(file, loc_offset + 24U, 1U);
  fo4::test::core_common::patch_u32(file, loc_offset + 28U, 1U);
  fo4::test::core_common::patch_u32(file, loc_offset + 32U, gd3_count);
  fo4::test::core_common::patch_u32(file, loc_offset + 36U, 2U);
  return file;
}
}  // namespace
TEST(SaveFile, ParsesExpandedTablesChangeFormsAndPapyrusHeader) {
  const auto bytes = build_synthetic_fos(true, 1U);
  SaveFile save;
  std::string error;
  ASSERT_TRUE(fo4::save::parse_save_file(bytes, save, error)) << error;
  EXPECT_EQ(save.header.player_name, "Nate");
  EXPECT_EQ(save.header.plugins.size(), 2U);
  EXPECT_EQ(save.header.light_plugins.size(), 1U);
  EXPECT_EQ(save.header.light_plugins[0], "ccBGSFO4001.esl");
  ASSERT_EQ(save.global_data_table_1.size(), 1U);
  EXPECT_EQ(save.global_data_table_1[0].type, fo4::save::k_global_data_type_globals);
  EXPECT_EQ(SaveFile::global_data_bytes(bytes, save.global_data_table_1[0]).size(), 4U);
  ASSERT_EQ(save.global_data_table_2.size(), 1U);
  EXPECT_EQ(save.global_data_table_2[0].type, 100U);
  ASSERT_EQ(save.global_data_table_3.size(), 1U);
  EXPECT_EQ(save.global_data_table_3[0].type, fo4::save::k_global_data_type_papyrus);
  ASSERT_EQ(save.form_id_array.size(), 3U);
  EXPECT_EQ(save.form_id_array[0], 0x00000014U);
  EXPECT_EQ(save.form_id_array[2], 0xFE000001U);
  ASSERT_EQ(save.change_forms.size(), 2U);
  EXPECT_EQ(save.change_forms[0].ref_id_type(), 1U);
  EXPECT_EQ(save.change_forms[0].ref_id_value(), 0x000014U);
  EXPECT_EQ(save.change_forms[0].form_type, 15U);
  EXPECT_FALSE(save.change_forms[0].is_compressed());
  EXPECT_EQ(SaveFile::change_form_bytes(bytes, save.change_forms[0]).size(), 3U);
  EXPECT_EQ(save.change_forms[1].ref_id_type(), 2U);
  EXPECT_EQ(save.change_forms[1].form_type, 22U);
  EXPECT_TRUE(save.change_forms[1].is_compressed());
  EXPECT_EQ(save.change_forms[1].uncompressed_length, 16U);
  EXPECT_EQ(SaveFile::change_form_bytes(bytes, save.change_forms[1]).size(), 2U);
  ASSERT_TRUE(save.papyrus_header.has_value());
  EXPECT_EQ(save.papyrus_header->header_version, 2U);
  EXPECT_EQ(save.papyrus_header->string_count, 4U);
  EXPECT_EQ(save.papyrus_header->script_count, 1U);
  ASSERT_EQ(save.papyrus_header->scripts.size(), 1U);
  EXPECT_EQ(save.papyrus_header->scripts[0].name, "QuestScript");
  EXPECT_EQ(save.papyrus_header->scripts[0].type, "Quest");
  EXPECT_EQ(save.papyrus_header->scripts[0].member_count, 1U);
  EXPECT_EQ(save.papyrus_header->instance_count, 2U);
  ASSERT_EQ(save.papyrus_header->instances.size(), 2U);
  EXPECT_EQ(save.papyrus_header->instances[0].id, 1001U);
  EXPECT_EQ(save.papyrus_header->instances[0].script_name, "QuestScript");
  EXPECT_EQ(save.papyrus_header->instances[1].used, 0U);
}
TEST(SaveFile, FindChangeFormsResolvesEveryRefIdKind) {
  const auto bytes = build_synthetic_fos(false, 0U);
  SaveFile save;
  std::string error;
  ASSERT_TRUE(fo4::save::parse_save_file(bytes, save, error)) << error;
  EXPECT_EQ(fo4::save::find_change_forms(save, 0x00000014U), (std::vector<std::size_t>{0U}));
  EXPECT_EQ(fo4::save::find_change_forms(save, 0xFF000102U), (std::vector<std::size_t>{1U}));
  EXPECT_TRUE(fo4::save::find_change_forms(save, 0x00000102U).empty());
  EXPECT_TRUE(fo4::save::find_change_forms(save, 0x00000007U).empty());
  fo4::save::ChangeFormHeader indexed = save.change_forms[0];
  indexed.ref_id = {0x00U, 0x00U, 0x02U};
  fo4::save::ChangeFormHeader past_array = save.change_forms[0];
  past_array.ref_id = {0x00U, 0x00U, 0x09U};
  fo4::save::ChangeFormHeader reserved_kind = save.change_forms[0];
  reserved_kind.ref_id = {0xC0U, 0x00U, 0x01U};
  save.change_forms.push_back(indexed);
  save.change_forms.push_back(past_array);
  save.change_forms.push_back(reserved_kind);
  EXPECT_EQ(fo4::save::find_change_forms(save, 0x01000800U), (std::vector<std::size_t>{2U}));
  EXPECT_EQ(fo4::save::find_change_forms(save, 0x00000014U), (std::vector<std::size_t>{0U}));
  EXPECT_TRUE(fo4::save::find_change_forms(save, 0U).empty());
}
TEST(SaveFile, Supports4ByteChangeFormLengthsAndMissingPapyrusSection) {
  const auto bytes = build_synthetic_fos(false, 2U);
  SaveFile save;
  std::string error;
  ASSERT_TRUE(fo4::save::parse_save_file(bytes, save, error)) << error;
  EXPECT_FALSE(save.papyrus_header.has_value());
  ASSERT_EQ(save.change_forms.size(), 2U);
  EXPECT_EQ(save.change_forms[1].length_size_code, 2U);
  EXPECT_EQ(save.change_forms[1].stored_length, 2U);
  EXPECT_EQ(save.change_forms[1].uncompressed_length, 16U);
}
TEST(SaveFile, RejectsInvalidChangeFormLengthCodeAndTruncatedPayload) {
  const auto invalid_code = build_synthetic_fos(false, 3U);
  SaveFile save;
  std::string error;
  EXPECT_FALSE(fo4::save::parse_save_file(invalid_code, save, error));
  EXPECT_NE(error.find("size code"), std::string::npos) << error;
  auto truncated = build_synthetic_fos(true, 0U);
  truncated.resize(truncated.size() - 6U);
  EXPECT_FALSE(fo4::save::parse_save_file(truncated, save, error));
}
TEST(PapyrusBinarySection, BridgeInPapyrusNamespaceParsesAndRejectsBadCounts) {
  const auto sec = build_papyrus_section_v2();
  fo4::papyrus::BinarySaveSectionHeader header;
  std::string error;
  ASSERT_TRUE(fo4::papyrus::parseBinarySaveSectionHeader(sec, header, error)) << error;
  EXPECT_EQ(header.script_count, 1U);
  EXPECT_EQ(header.instance_count, 2U);
  std::vector<std::byte> bogus;
  fo4::test::core_common::put_u16(bogus, 2U);
  fo4::test::core_common::put_u32(bogus, 0x0FFFFFFFU);
  PapyrusSectionHeader out;
  EXPECT_FALSE(fo4::save::parse_papyrus_section_header(bogus, out, error));
  EXPECT_NE(error.find("exceeds"), std::string::npos) << error;
}
}  // namespace sec_test_save_file
