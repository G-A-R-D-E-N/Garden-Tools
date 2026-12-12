#pragma once

#include "fo4/save/f4se_cosave.hpp"
#include "fo4/save/papyrus_section.hpp"
#include "fo4/save/save_file.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <vector>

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
  std::vector<std::uint32_t> unattached_instance_ids;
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
                     std::string& error);

}  // namespace fo4::save
