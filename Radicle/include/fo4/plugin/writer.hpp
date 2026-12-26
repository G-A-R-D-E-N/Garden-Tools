#pragma once

#include <cstddef>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/core/formid.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/schema/form_links.hpp"

namespace fo4 {

inline constexpr std::size_t k_edit_history_max_entries = 50;
inline constexpr std::size_t k_edit_history_byte_budget = std::size_t{256} * 1024 * 1024;

class PluginEditHistory {
public:
  explicit PluginEditHistory(std::size_t byte_budget = k_edit_history_byte_budget);

  void record(const Plugin& before);
  [[nodiscard]] std::optional<Plugin> undo(const Plugin& current);
  [[nodiscard]] std::optional<Plugin> redo(const Plugin& current);

  [[nodiscard]] std::size_t undo_count() const noexcept;
  [[nodiscard]] std::size_t redo_count() const noexcept;
  [[nodiscard]] std::size_t undo_bytes() const noexcept;
  void clear() noexcept;
  [[nodiscard]] std::uint64_t revision() const noexcept;
  [[nodiscard]] bool bound_to(const PluginKey& key) const noexcept;

private:
  struct Entry {
    Plugin plugin;
    std::size_t bytes{0};
  };

  void trim_undo();

  std::deque<Entry> undo_;
  std::deque<Entry> redo_;
  std::optional<PluginKey> plugin_;
  std::size_t byte_budget_;
  std::size_t undo_bytes_{0};
  std::size_t redo_bytes_{0};
  std::uint64_t revision_{0};
};

}  // namespace fo4

namespace fo4 {

enum class LocalizedFlagConflict { none, inline_text, string_id, undecodable_record };

struct LocalizedFlagCheck {
  LocalizedFlagConflict conflict{LocalizedFlagConflict::none};
  std::optional<FormKey> record;
};

LocalizedFlagCheck check_localized_flag_change(const Plugin& plugin, bool localized);

bool strings_folder_present(const std::filesystem::path& plugin_path);

}  // namespace fo4

namespace fo4 {

bool tes4_matches_hedr_repair(const Plugin& plugin);

// Rebuild TES4 ONAM from the current record tree using the Fallout 4 writer
// rule evidenced in xEdit. Only master-owned, non-persistent overrides of the
// record families that participate in ONAM are emitted. Existing ONAM data is
// replaced deterministically.
void rebuild_tes4_onam(Plugin& plugin, bool preserve_intact_structure = false);

}  // namespace fo4

namespace fo4 {

enum class RecordJsonEntryStatus {
  applied,
  unchanged,
  unknown_path,
  invalid_value,
  refused,
};

enum class RecordJsonImportStatus {
  committed,
  refused,
  malformed_json,
  form_key_mismatch,
  signature_mismatch,
  record_missing,
  record_undecodable,
};

struct RecordJsonEntryResult {
  std::string path;
  RecordJsonEntryStatus status{RecordJsonEntryStatus::refused};
};

struct RecordJsonImportOptions {
  bool allow_raw{false};
  bool ignore_form_key{false};
  bool skip_unknown{false};
};

struct RecordJsonImportResult {
  RecordJsonImportStatus status{RecordJsonImportStatus::refused};
  std::vector<RecordJsonEntryResult> entries;
};

std::string_view to_string(RecordJsonEntryStatus status) noexcept;
std::string_view to_string(RecordJsonImportStatus status) noexcept;

RecordJsonImportResult record_apply_json(Plugin& plugin,
                                         const FormKey& key,
                                         std::string_view json_text,
                                         const RecordJsonImportOptions& options = {});

}

namespace fo4::localization {
struct LocalizationTables;
}

namespace fo4 {

enum class SubrecordCopyStatus {
  copied,
  record_missing,
  source_missing,
  source_occurrence_missing,
  occurrence_unreachable,
  owner_not_master,
  not_authorable,
  unknown_order,
  no_default,
  localized_mismatch,
  localized_unresolved,
};

struct SubrecordCopyOptions {
  std::vector<PluginKey>* missing_owners{nullptr};
  const localization::LocalizationTables* source_strings{nullptr};
};

SubrecordCopyStatus copy_record_subrecord(Plugin& destination,
                                          const FormKey& destination_key,
                                          const Plugin& source,
                                          const FormKey& source_key,
                                          Signature subrecord,
                                          std::size_t occurrence,
                                          SubrecordCopyOptions options = {});

}  // namespace fo4

namespace fo4 {

enum class TextFormat { json, yaml };

struct TextExportOptions {
  bool schema_labels{false};
  TextFormat format{TextFormat::json};
};

std::filesystem::path text_export_target(const Plugin& plugin,
                                         const std::filesystem::path& parent_dir,
                                         TextFormat format = TextFormat::json);
std::filesystem::path export_plugin_text(const Plugin& plugin,
                                         const std::filesystem::path& parent_dir,
                                         const TextExportOptions& options = {});
Plugin import_plugin_text(const std::filesystem::path& fo4txt_dir);

}  // namespace fo4

namespace fo4 {

struct WritePluginOptions {
  bool apply_extension_flags = true;
};

std::vector<std::byte> write_plugin(const Plugin& plugin);
std::vector<std::byte> write_plugin(const Plugin& plugin, const std::filesystem::path& path);
std::vector<std::byte> write_plugin(const Plugin& plugin, const std::filesystem::path& path,
                                    WritePluginOptions options);
void write_plugin_file(const Plugin& plugin, const std::filesystem::path& path);
void write_plugin_file(const Plugin& plugin, const std::filesystem::path& path,
                       WritePluginOptions options);
std::optional<std::string> validate_extension_flags(const Plugin& plugin,
                                                    const std::filesystem::path& path);

std::uint32_t expected_hedr_record_count(const Plugin& plugin);
// The HEDR numRecords write_plugin stores for this plugin, without serializing
// it. Empty when the TES4 it would write has no readable HEDR count.
std::optional<std::uint32_t> written_hedr_record_count(const Plugin& plugin);
void repair_hedr_record_count(Plugin& plugin);
Plugin apply_extension_flags(Plugin plugin, const std::filesystem::path& path);

Plugin set_plugin_light_flag(Plugin plugin, bool light);
Plugin set_plugin_master_flag(Plugin plugin, bool master);
Plugin set_plugin_localized_flag(Plugin plugin, bool localized);
Plugin set_plugin_author(Plugin plugin, std::string_view author);
Plugin set_plugin_description(Plugin plugin, std::string_view description);
Plugin remap_plugin_masters(Plugin plugin, std::vector<PluginKey> new_masters);
Plugin remap_plugin_masters(Plugin plugin, std::vector<MasterDescriptor> new_masters,
                            FormLinkTypeLookup type_lookup = {});
Plugin sort_plugin_masters(Plugin plugin, std::span<const PluginKey> load_order,
                           FormLinkTypeLookup type_lookup = {});
Plugin make_empty_plugin(std::string_view filename);

}  // namespace fo4
