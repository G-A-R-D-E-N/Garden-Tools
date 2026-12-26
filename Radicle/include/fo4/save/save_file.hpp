#pragma once

#include "fo4/save/papyrus_section.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

// --- f4se_cosave.hpp ---
namespace fo4::save {

inline constexpr std::uint32_t k_f4se_cosave_format_version = 1U;

struct F4seChunkHeader {
  std::uint32_t type{0};
  std::uint32_t version{0};
  std::uint32_t length{0};
  std::size_t data_offset{0};
};

struct F4sePluginDirectory {
  std::uint32_t uid{0};
  std::uint32_t chunk_count{0};
  std::uint32_t length{0};
  std::size_t data_offset{0};
  std::vector<F4seChunkHeader> chunks;
};

struct F4seCosave {
  std::uint32_t format_version{0};
  std::uint32_t f4se_version{0};
  std::uint32_t runtime_version{0};
  std::uint32_t plugin_count{0};
  std::vector<F4sePluginDirectory> plugins;

  const F4sePluginDirectory* find_plugin(std::uint32_t uid) const noexcept;

  static std::span<const std::byte> chunk_bytes(std::span<const std::byte> file_bytes,
                                                const F4seChunkHeader& chunk) noexcept;

  static std::string format_tag(std::uint32_t tag);
};

// Invariant: `out` is untouched on failure; plugin and chunk lengths are bounds-checked.
bool parse_f4se_cosave(std::span<const std::byte> bytes, F4seCosave& out, std::string& error);

}  // namespace fo4::save

// --- save_header.hpp ---
namespace fo4::save {

inline constexpr std::uint32_t k_save_version = 15;
inline constexpr std::uint32_t k_max_screenshot_dimension = 16384;

struct SaveHeader {
  std::uint32_t version{0};
  std::uint32_t save_number{0};
  std::string player_name;
  std::uint32_t level{0};
  std::string location;
  std::string playtime;
  std::string race;
  std::uint16_t sex{0};
  float current_xp{0.0F};
  float required_xp{0.0F};
  std::uint64_t filetime{0};
  std::uint32_t screenshot_width{0};
  std::uint32_t screenshot_height{0};
  // Invariant: aliases the buffer passed to parse_save_header; 4 bytes per pixel, exactly as stored in the file.
  // Constraint: the span dangles if the caller's buffer is a temporary or is freed before the header is dropped.
  std::span<const std::byte> screenshot;
  std::uint8_t form_version{0};
  std::string game_version;
  std::vector<std::string> plugins;
  std::vector<std::string> light_plugins;
};

// Invariant: `out` is untouched on failure; text is Windows-1252 decoded to UTF-8; filetime is the raw 100 ns tick count.
bool parse_save_header(std::span<const std::byte> bytes, SaveHeader& out, std::string& error);

bool parse_save_header_with_end(std::span<const std::byte> bytes,
                                SaveHeader& out,
                                std::size_t& end_offset,
                                std::string& error);

}  // namespace fo4::save

// --- save_file.hpp ---
namespace fo4::save {

inline constexpr std::uint32_t k_global_data_type_globals = 3U;

struct FileLocationTable {
  std::uint32_t form_id_array_count_offset{0};
  std::uint32_t unknown_table_3_offset{0};
  std::uint32_t global_data_table_1_offset{0};
  std::uint32_t global_data_table_2_offset{0};
  std::uint32_t change_forms_offset{0};
  std::uint32_t global_data_table_3_offset{0};
  std::uint32_t global_data_table_1_count{0};
  std::uint32_t global_data_table_2_count{0};
  std::uint32_t global_data_table_3_count{0};
  std::uint32_t change_form_count{0};
};

struct GlobalDataEntry {
  std::uint32_t type{0};
  std::uint32_t length{0};
  std::size_t data_offset{0};
};

struct GlobalVariableEntry {
  std::array<std::uint8_t, 3> ref_id{0, 0, 0};
  std::uint32_t form_id{0};
  float value{0.0F};
};

struct ChangeFormHeader {
  std::array<std::uint8_t, 3> ref_id{0, 0, 0};
  std::uint32_t change_flags{0};
  std::uint8_t form_type{0};
  std::uint8_t length_size_code{0};
  std::uint8_t version{0};
  std::uint32_t stored_length{0};
  std::uint32_t uncompressed_length{0};
  std::size_t data_offset{0};

  bool is_compressed() const noexcept { return uncompressed_length != 0U; }
  std::uint8_t ref_id_type() const noexcept { return static_cast<std::uint8_t>((ref_id[0] >> 6) & 0x03U); }
  std::uint32_t ref_id_value() const noexcept {
    return (static_cast<std::uint32_t>(ref_id[0] & 0x3FU) << 16) |
           (static_cast<std::uint32_t>(ref_id[1]) << 8) |
           static_cast<std::uint32_t>(ref_id[2]);
  }
};

struct SaveFile {
  SaveHeader header;
  std::size_t location_table_offset{0};
  FileLocationTable location_table;
  std::vector<GlobalDataEntry> global_data_table_1;
  std::vector<GlobalDataEntry> global_data_table_2;
  std::vector<GlobalDataEntry> global_data_table_3;
  std::vector<std::uint32_t> form_id_array;
  std::vector<ChangeFormHeader> change_forms;
  std::optional<PapyrusSectionHeader> papyrus_header;
  std::optional<PapyrusSection> papyrus;

  const GlobalDataEntry* find_global_data(std::uint32_t type) const noexcept;
  static std::span<const std::byte> global_data_bytes(std::span<const std::byte> file_bytes,
                                                      const GlobalDataEntry& entry) noexcept;
  static std::span<const std::byte> change_form_bytes(std::span<const std::byte> file_bytes,
                                                      const ChangeFormHeader& form) noexcept;
};

struct ChangeFormOverride {
  std::optional<std::uint32_t> change_flags;
  std::optional<std::uint8_t> form_type;
  std::optional<std::uint8_t> version;
  std::uint32_t uncompressed_length{0};
  std::vector<std::byte> payload;
};

struct SaveFileOverrides {
  std::unordered_map<std::uint32_t, std::vector<std::byte>> global_data_replacements;
  std::unordered_map<std::size_t, ChangeFormOverride> change_form_replacements;
};

// Invariant: `out` is untouched on failure; all offsets and counts are strictly bounds-checked.
bool parse_save_file(std::span<const std::byte> bytes, SaveFile& out, std::string& error);

bool parse_save_file_structure(std::span<const std::byte> bytes, SaveFile& out, std::string& error);

// Invariant: matches on the resolved form id, never on form_type; returns indices into save.change_forms in file order.
std::vector<std::size_t> find_change_forms(const SaveFile& save, std::uint32_t form_id);

// Invariant: returns false if payload size does not match count * 7 + 4.
bool parse_global_variables(std::span<const std::byte> payload,
                            std::span<const std::uint32_t> form_id_array,
                            std::vector<GlobalVariableEntry>& out,
                            std::string& error);

bool serialize_global_variables(std::span<const GlobalVariableEntry> entries,
                                std::vector<std::byte>& out,
                                std::string& error);

// Invariant: `out` is untouched on failure; recalculates all FileLocationTable offsets and counts.
bool serialize_save_file(std::span<const std::byte> original_bytes,
                         const SaveFile& save,
                         const SaveFileOverrides& overrides,
                         std::vector<std::byte>& out,
                         std::string& error);

}  // namespace fo4::save

// --- map_markers.hpp ---
namespace fo4::save {

inline constexpr std::uint8_t k_extra_data_type_map_marker = 0x2CU;
inline constexpr std::uint8_t k_marker_flag_visible = 0x01U;
inline constexpr std::uint8_t k_marker_flag_can_travel_to = 0x02U;

struct SavedMapMarker {
  std::uint32_t form_id{0};
  std::uint8_t flags{0};

  bool has_flag(std::uint8_t flag) const noexcept { return (flags & flag) != 0U; }
  bool visible() const noexcept { return has_flag(k_marker_flag_visible); }
  bool can_travel_to() const noexcept { return has_flag(k_marker_flag_can_travel_to); }
  bool discovered() const noexcept { return visible() && can_travel_to(); }
};

std::vector<SavedMapMarker> read_saved_map_markers(std::span<const std::byte> file_bytes,
                                                    const SaveFile& save);

std::optional<SavedMapMarker> find_saved_map_marker(std::span<const std::byte> file_bytes,
                                                    const SaveFile& save,
                                                    std::uint32_t form_id);

}  // namespace fo4::save

// --- save_cleaner.hpp ---
namespace fo4::save {

enum class F4seCosaveStatus : std::uint8_t {
  Missing = 0,
  Valid = 1,
  Corrupt = 2,
};

struct SaveHealthReport {
  std::uint32_t save_version{0};
  std::uint32_t save_number{0};
  std::string player_name;
  std::uint32_t player_level{0};

  std::uint32_t string_table_count{0};
  std::uint32_t string_table_cap{k_papyrus_string_cap};
  double string_table_usage_ratio{0.0};
  bool string_table_bloated{false};

  std::uint32_t plugin_count{0};
  std::uint32_t light_plugin_count{0};
  std::vector<std::string> missing_plugins;
  std::vector<std::string> missing_light_plugins;

  std::uint32_t script_def_count{0};
  std::uint32_t script_instance_count{0};
  std::uint32_t unattached_instance_count{0};
  std::vector<std::uint64_t> unattached_instance_ids;
  std::uint32_t undefined_element_count{0};

  std::uint32_t active_thread_count{0};
  std::vector<PapyrusActiveThread> active_threads;

  std::uint32_t change_form_count{0};
  std::uint32_t orphan_change_form_count{0};
  std::uint32_t global_variable_count{0};

  F4seCosaveStatus f4se_status{F4seCosaveStatus::Missing};
  std::uint32_t f4se_version{0};
  std::uint32_t f4se_runtime_version{0};
  std::uint32_t f4se_plugin_count{0};
  std::uint32_t f4se_chunk_count{0};
};

struct GlobalVariableEdit {
  std::uint32_t form_id{0};
  float value{0.0F};
};

struct SaveCleanOptions {
  bool dry_run{true};
  bool purge_unattached_instances{true};
  bool purge_undefined_elements{true};
  bool purge_orphan_change_forms{false};
  std::vector<std::uint32_t> terminate_thread_ids;
  std::vector<std::string> active_load_order;
  std::vector<GlobalVariableEdit> global_edits;
};

struct SaveCleanResult {
  bool dry_run{true};
  std::uint32_t removed_unattached_instances{0};
  std::uint32_t removed_undefined_elements{0};
  std::uint32_t terminated_threads{0};
  std::uint32_t removed_orphan_change_forms{0};
  std::uint32_t edited_globals{0};
  std::size_t original_size{0};
  std::size_t cleaned_size{0};
  std::vector<std::byte> cleaned_bytes;
};

// Invariant: false when the list is empty or does not hold the save's first plugin.
bool load_order_matches_save(const SaveHeader& header, std::span<const std::string> active_load_order);

struct PluginCheck {
  bool comparable{false};
  std::vector<std::string> missing_plugins;
  std::vector<std::string> missing_light_plugins;
};

// Invariant: both lists are empty when `comparable` is false.
PluginCheck check_save_plugins(const SaveHeader& header, std::span<const std::string> active_load_order);

// Invariant: `out` is untouched on failure.
bool analyze_save_health(std::span<const std::byte> fos_bytes,
                         std::span<const std::string> active_load_order,
                         std::optional<std::span<const std::byte>> f4se_bytes,
                         SaveHealthReport& out,
                         std::string& error);

bool analyze_save_health_file(const std::filesystem::path& fos_path,
                              std::span<const std::string> active_load_order,
                              SaveHealthReport& out,
                              std::string& error);

// Invariant: `out` is untouched on failure; `cleaned_bytes` is populated only when !options.dry_run.
bool clean_save(std::span<const std::byte> fos_bytes,
                const SaveCleanOptions& options,
                SaveCleanResult& out,
                std::string& error);

// Invariant: nothing on disk changes (no backup rotation either) when `cleaned_bytes` does not parse with parse_save_file.
bool commit_cleaned_save(const std::filesystem::path& fos_path,
                         const std::filesystem::path& output_path,
                         std::span<const std::byte> original_bytes,
                         std::span<const std::byte> cleaned_bytes,
                         bool create_backup,
                         std::string& error);

// Invariant: writes atomically when !options.dry_run and creates rotating .bak when create_backup is true.
bool clean_save_file(const std::filesystem::path& fos_path,
                     const std::filesystem::path& output_path,
                     const SaveCleanOptions& options,
                     bool create_backup,
                     SaveCleanResult& out,
                     std::string& error,
                     std::optional<std::span<const std::byte>> checked_bytes = std::nullopt);

}  // namespace fo4::save
