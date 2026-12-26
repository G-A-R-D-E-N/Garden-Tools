#include "fo4/save/save_file.hpp"
#include "fo4/io/atomic_write.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/text/encoding.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <unordered_set>
#include <utility>
#include <vector>
#include <optional>
#include <span>

namespace fo4::save {

// Invariant: a list without the save's first plugin is another load order; nothing is judged against it.
bool load_order_matches_save(const SaveHeader& header, std::span<const std::string> active_load_order) {
  if (header.plugins.empty())
    return false;
  const auto master = text::fold(header.plugins.front());
  for (const auto& name : active_load_order) {
    if (text::fold(name) == master)
      return true;
  }
  return false;
}

namespace {

struct RemovedPluginSets {
  std::unordered_set<std::uint8_t> removed_full_indices;
  std::unordered_set<std::uint16_t> removed_light_indices;
  std::vector<std::string> missing_plugins;
  std::vector<std::string> missing_light_plugins;
};

RemovedPluginSets compute_removed_plugins(const SaveHeader& header,
                                          std::span<const std::string> active_load_order) {
  RemovedPluginSets result;
  if (!load_order_matches_save(header, active_load_order)) {
    return result;
  }

  std::unordered_set<std::string> active_folded;
  active_folded.reserve(active_load_order.size());
  for (const auto& name : active_load_order) {
    active_folded.insert(text::fold(name));
  }

  for (std::size_t i = 0; i < header.plugins.size(); ++i) {
    if (active_folded.find(text::fold(header.plugins[i])) == active_folded.end()) {
      result.missing_plugins.push_back(header.plugins[i]);
      if (i < 254U) {
        result.removed_full_indices.insert(static_cast<std::uint8_t>(i));
      }
    }
  }

  for (std::size_t i = 0; i < header.light_plugins.size(); ++i) {
    if (active_folded.find(text::fold(header.light_plugins[i])) == active_folded.end()) {
      result.missing_light_plugins.push_back(header.light_plugins[i]);
      if (i <= 0x0FFFU) {
        result.removed_light_indices.insert(static_cast<std::uint16_t>(i));
      }
    }
  }

  return result;
}

bool form_id_belongs_to_removed_plugin(std::uint32_t form_id, const RemovedPluginSets& removed) noexcept {
  if (form_id == 0U) {
    return false;
  }
  const auto top_byte = static_cast<std::uint8_t>((form_id >> 24) & 0xFFU);
  if (top_byte == 0xFFU) {
    return false;
  }
  if (top_byte == 0xFEU) {
    const auto light_index = static_cast<std::uint16_t>((form_id >> 12) & 0x0FFFU);
    return removed.removed_light_indices.find(light_index) != removed.removed_light_indices.end();
  }
  return removed.removed_full_indices.find(top_byte) != removed.removed_full_indices.end();
}

bool is_orphan_ref_id(const std::array<std::uint8_t, 3>& ref_id,
                      std::span<const std::uint32_t> form_id_array,
                      const RemovedPluginSets& removed) noexcept {
  const auto type = static_cast<std::uint8_t>((ref_id[0] >> 6) & 0x03U);
  if (type == 3U) {
    return true;
  }
  const std::uint32_t resolved = resolve_ref_id(ref_id, form_id_array);
  if (type == 0U && resolved == 0U) {
    return true;
  }
  return form_id_belongs_to_removed_plugin(resolved, removed);
}

std::unordered_set<std::string> collect_valid_script_names(const PapyrusSection& papyrus) {
  std::unordered_set<std::string> valid;
  valid.reserve(papyrus.scripts.size());
  for (const auto& def : papyrus.scripts) {
    if (!is_undefined_script_name(def.name)) {
      valid.insert(text::fold(def.name));
    }
  }
  return valid;
}

bool is_undefined_type_ref(std::string_view type_name,
                           const std::unordered_set<std::string>& valid_scripts) {
  if (is_undefined_script_name(type_name)) {
    return true;
  }
  return valid_scripts.find(text::fold(type_name)) == valid_scripts.end();
}

bool read_file_bytes(const std::filesystem::path& path, std::vector<std::byte>& out, std::string& error) {
  std::ifstream input(path, std::ios::binary | std::ios::ate);
  if (!input.is_open()) {
    error = "failed to open file: " + io::utf8(path);
    return false;
  }
  const auto end_pos = input.tellg();
  if (end_pos < 0) {
    error = "failed to determine file size: " + io::utf8(path);
    return false;
  }
  const auto size = static_cast<std::size_t>(end_pos);
  std::vector<std::byte> buffer(size);
  input.seekg(0, std::ios::beg);
  if (size > 0U && !input.read(reinterpret_cast<char*>(buffer.data()), static_cast<std::streamsize>(size))) {
    error = "failed to read file bytes: " + io::utf8(path);
    return false;
  }
  out = std::move(buffer);
  return true;
}

}  // namespace

PluginCheck check_save_plugins(const SaveHeader& header, std::span<const std::string> active_load_order) {
  PluginCheck check;
  check.comparable = load_order_matches_save(header, active_load_order);
  auto removed = compute_removed_plugins(header, active_load_order);
  check.missing_plugins = std::move(removed.missing_plugins);
  check.missing_light_plugins = std::move(removed.missing_light_plugins);
  return check;
}

bool analyze_save_health(std::span<const std::byte> fos_bytes,
                         std::span<const std::string> active_load_order,
                         std::optional<std::span<const std::byte>> f4se_bytes,
                         SaveHealthReport& out,
                         std::string& error) {
  SaveFile save;
  if (!parse_save_file(fos_bytes, save, error)) {
    return false;
  }

  SaveHealthReport report;
  report.save_version = save.header.version;
  report.save_number = save.header.save_number;
  report.player_name = save.header.player_name;
  report.player_level = save.header.level;
  report.plugin_count = static_cast<std::uint32_t>(save.header.plugins.size());
  report.light_plugin_count = static_cast<std::uint32_t>(save.header.light_plugins.size());
  report.change_form_count = static_cast<std::uint32_t>(save.change_forms.size());

  const RemovedPluginSets removed = compute_removed_plugins(save.header, active_load_order);
  report.missing_plugins = removed.missing_plugins;
  report.missing_light_plugins = removed.missing_light_plugins;

  for (const auto& form : save.change_forms) {
    if (is_orphan_ref_id(form.ref_id, save.form_id_array, removed)) {
      ++report.orphan_change_form_count;
    }
  }

  if (const auto* globals_entry = save.find_global_data(k_global_data_type_globals)) {
    const auto payload = SaveFile::global_data_bytes(fos_bytes, *globals_entry);
    std::vector<GlobalVariableEntry> globals;
    std::string ignored_err;
    if (parse_global_variables(payload, save.form_id_array, globals, ignored_err)) {
      report.global_variable_count = static_cast<std::uint32_t>(globals.size());
    }
  }

  if (save.papyrus.has_value()) {
    const auto& papyrus = *save.papyrus;
    report.string_table_count = static_cast<std::uint32_t>(papyrus.strings.size());
    report.string_table_cap = k_papyrus_string_cap;
    report.string_table_usage_ratio = papyrus.string_table_usage_ratio();
    report.string_table_bloated = papyrus.is_string_table_bloated();
    report.script_def_count = static_cast<std::uint32_t>(papyrus.scripts.size());
    report.script_instance_count = static_cast<std::uint32_t>(papyrus.instances.size());

    const auto valid_scripts = collect_valid_script_names(papyrus);

    for (const auto& def : papyrus.scripts) {
      if (is_undefined_script_name(def.name)) {
        ++report.undefined_element_count;
      }
    }

    for (const auto& inst : papyrus.instances) {
      const bool unattached = is_unattached_instance(inst, save.form_id_array) ||
                              form_id_belongs_to_removed_plugin(
                                  resolve_ref_id(inst.ref_id, save.form_id_array), removed);
      if (unattached) {
        ++report.unattached_instance_count;
        report.unattached_instance_ids.push_back(inst.id);
      }
      if (is_undefined_type_ref(inst.script_name, valid_scripts)) {
        ++report.undefined_element_count;
      }
    }

    for (const auto& ref : papyrus.references) {
      if (is_undefined_type_ref(ref.type_name, valid_scripts)) {
        ++report.undefined_element_count;
      }
    }

    for (const auto& arr : papyrus.arrays) {
      if (arr.has_ref_type() && is_undefined_type_ref(arr.ref_type_name, valid_scripts)) {
        ++report.undefined_element_count;
      }
    }

    report.active_thread_count = static_cast<std::uint32_t>(papyrus.active_threads.size());
    report.active_threads = papyrus.active_threads;
  }

  if (f4se_bytes.has_value()) {
    F4seCosave cosave;
    std::string cosave_error;
    if (parse_f4se_cosave(*f4se_bytes, cosave, cosave_error)) {
      report.f4se_status = F4seCosaveStatus::Valid;
      report.f4se_version = cosave.f4se_version;
      report.f4se_runtime_version = cosave.runtime_version;
      report.f4se_plugin_count = static_cast<std::uint32_t>(cosave.plugins.size());
      std::uint32_t total_chunks = 0U;
      for (const auto& plugin : cosave.plugins) {
        total_chunks += static_cast<std::uint32_t>(plugin.chunks.size());
      }
      report.f4se_chunk_count = total_chunks;
    } else {
      report.f4se_status = F4seCosaveStatus::Corrupt;
    }
  } else {
    report.f4se_status = F4seCosaveStatus::Missing;
  }

  out = std::move(report);
  error.clear();
  return true;
}

bool analyze_save_health_file(const std::filesystem::path& fos_path,
                              std::span<const std::string> active_load_order,
                              SaveHealthReport& out,
                              std::string& error) {
  std::vector<std::byte> fos_bytes;
  if (!read_file_bytes(fos_path, fos_bytes, error)) {
    return false;
  }

  std::vector<std::byte> f4se_storage;
  std::optional<std::span<const std::byte>> f4se_span;
  auto cosave_path = fos_path;
  cosave_path.replace_extension(".f4se");
  std::error_code ec;
  if (std::filesystem::exists(cosave_path, ec) && !ec) {
    std::string cosave_read_err;
    if (!read_file_bytes(cosave_path, f4se_storage, cosave_read_err)) f4se_storage.clear();
    f4se_span = std::span<const std::byte>(f4se_storage);
  }

  return analyze_save_health(fos_bytes, active_load_order, f4se_span, out, error);
}

bool clean_save(std::span<const std::byte> fos_bytes,
                const SaveCleanOptions& options,
                SaveCleanResult& out,
                std::string& error) {
  SaveFile save;
  if (!parse_save_file(fos_bytes, save, error)) {
    return false;
  }

  SaveCleanResult result;
  result.dry_run = options.dry_run;
  result.original_size = fos_bytes.size();

  const RemovedPluginSets removed = compute_removed_plugins(save.header, options.active_load_order);
  SaveFileOverrides overrides;

  if (save.papyrus.has_value()) {
    PapyrusSection cleaned = *save.papyrus;
    const auto valid_scripts = collect_valid_script_names(cleaned);
    bool papyrus_modified = false;

    if (options.purge_unattached_instances || options.purge_undefined_elements) {
      std::vector<PapyrusScriptInstanceHeader> kept_instances;
      kept_instances.reserve(cleaned.instances.size());
      for (auto& inst : cleaned.instances) {
        const bool unattached = is_unattached_instance(inst, save.form_id_array) ||
                                form_id_belongs_to_removed_plugin(
                                    resolve_ref_id(inst.ref_id, save.form_id_array), removed);
        const bool undefined = is_undefined_type_ref(inst.script_name, valid_scripts);

        if (options.purge_unattached_instances && unattached) {
          ++result.removed_unattached_instances;
          papyrus_modified = true;
          continue;
        }
        if (options.purge_undefined_elements && undefined) {
          ++result.removed_undefined_elements;
          papyrus_modified = true;
          continue;
        }
        kept_instances.push_back(std::move(inst));
      }
      cleaned.instances = std::move(kept_instances);
    }

    if (options.purge_undefined_elements) {
      std::vector<PapyrusScriptDefHeader> kept_scripts;
      kept_scripts.reserve(cleaned.scripts.size());
      for (auto& def : cleaned.scripts) {
        if (is_undefined_script_name(def.name)) {
          ++result.removed_undefined_elements;
          papyrus_modified = true;
          continue;
        }
        kept_scripts.push_back(std::move(def));
      }
      cleaned.scripts = std::move(kept_scripts);

      std::vector<PapyrusReference> kept_refs;
      kept_refs.reserve(cleaned.references.size());
      for (auto& ref : cleaned.references) {
        if (is_undefined_type_ref(ref.type_name, valid_scripts)) {
          ++result.removed_undefined_elements;
          papyrus_modified = true;
          continue;
        }
        kept_refs.push_back(std::move(ref));
      }
      cleaned.references = std::move(kept_refs);

      std::vector<PapyrusArrayInfo> kept_arrays;
      kept_arrays.reserve(cleaned.arrays.size());
      for (auto& arr : cleaned.arrays) {
        if (arr.has_ref_type() && is_undefined_type_ref(arr.ref_type_name, valid_scripts)) {
          ++result.removed_undefined_elements;
          papyrus_modified = true;
          continue;
        }
        kept_arrays.push_back(std::move(arr));
      }
      cleaned.arrays = std::move(kept_arrays);
    }

    if (!options.terminate_thread_ids.empty()) {
      std::unordered_set<std::uint32_t> kill_ids(options.terminate_thread_ids.begin(),
                                                 options.terminate_thread_ids.end());
      std::vector<PapyrusActiveThread> kept_threads;
      kept_threads.reserve(cleaned.active_threads.size());
      for (auto& thread : cleaned.active_threads) {
        if (kill_ids.find(thread.thread_id) != kill_ids.end()) {
          ++result.terminated_threads;
          papyrus_modified = true;
          continue;
        }
        kept_threads.push_back(std::move(thread));
      }
      cleaned.active_threads = std::move(kept_threads);
    }

    if (!options.dry_run && papyrus_modified) {
      std::vector<std::byte> encoded_papyrus;
      if (!serialize_papyrus_section(cleaned, encoded_papyrus, error)) {
        return false;
      }
      overrides.global_data_replacements[k_global_data_type_papyrus] = std::move(encoded_papyrus);
    }
  }

  if (options.purge_orphan_change_forms) {
    std::vector<ChangeFormHeader> kept_forms;
    kept_forms.reserve(save.change_forms.size());
    for (const auto& form : save.change_forms) {
      if (is_orphan_ref_id(form.ref_id, save.form_id_array, removed)) {
        ++result.removed_orphan_change_forms;
        continue;
      }
      kept_forms.push_back(form);
    }
    save.change_forms = std::move(kept_forms);
  }

  if (!options.global_edits.empty()) {
    const auto* globals_entry = save.find_global_data(k_global_data_type_globals);
    if (globals_entry != nullptr) {
      const auto payload = SaveFile::global_data_bytes(fos_bytes, *globals_entry);
      std::vector<GlobalVariableEntry> globals;
      if (!parse_global_variables(payload, save.form_id_array, globals, error)) {
        return false;
      }
      for (const auto& edit : options.global_edits) {
        for (auto& entry : globals) {
          if (entry.form_id == edit.form_id) {
            entry.value = edit.value;
            ++result.edited_globals;
          }
        }
      }
      if (!options.dry_run && result.edited_globals > 0U) {
        std::vector<std::byte> encoded_globals;
        if (!serialize_global_variables(globals, encoded_globals, error)) {
          return false;
        }
        overrides.global_data_replacements[k_global_data_type_globals] = std::move(encoded_globals);
      }
    }
  }

  if (!options.dry_run) {
    if (!serialize_save_file(fos_bytes, save, overrides, result.cleaned_bytes, error)) {
      return false;
    }
    SaveFile reparsed;
    std::string parse_error;
    if (!parse_save_file(result.cleaned_bytes, reparsed, parse_error)) {
      error = "Refusing the clean: the cleaned save does not parse back (" + parse_error + ")";
      return false;
    }
    result.cleaned_size = result.cleaned_bytes.size();
  }

  out = std::move(result);
  error.clear();
  return true;
}

bool commit_cleaned_save(const std::filesystem::path& fos_path,
                         const std::filesystem::path& output_path,
                         std::span<const std::byte> original_bytes,
                         std::span<const std::byte> cleaned_bytes,
                         bool create_backup,
                         std::string& error) {
  SaveFile reparsed;
  std::string parse_error;
  if (!parse_save_file(cleaned_bytes, reparsed, parse_error)) {
    error = "Refusing to write: the cleaned save does not parse back (" + parse_error + ")";
    return false;
  }

  try {
    if (create_backup) {
      std::error_code ec;
      if (std::filesystem::exists(output_path, ec) && !ec) {
        std::vector<std::byte> existing_bytes;
        if (output_path == fos_path) {
          fo4::io::write_rotating_backup(output_path, original_bytes, 3);
        } else {
          if (!read_file_bytes(output_path, existing_bytes, error)) {
            return false;
          }
          fo4::io::write_rotating_backup(output_path, existing_bytes, 3);
        }
      }
    }
    fo4::io::write_file_atomic(output_path, cleaned_bytes);
  } catch (const std::exception& ex) {
    error = ex.what();
    return false;
  }
  error.clear();
  return true;
}

bool clean_save_file(const std::filesystem::path& fos_path,
                     const std::filesystem::path& output_path,
                     const SaveCleanOptions& options,
                     bool create_backup,
                     SaveCleanResult& out,
                     std::string& error,
                     std::optional<std::span<const std::byte>> checked_bytes) {
  std::vector<std::byte> original_bytes;
  if (!read_file_bytes(fos_path, original_bytes, error)) {
    return false;
  }
  if (checked_bytes && !std::ranges::equal(original_bytes, *checked_bytes)) {
    error = "the save changed since it was checked; analyze it again";
    return false;
  }

  SaveCleanResult result;
  if (!clean_save(original_bytes, options, result, error)) {
    return false;
  }

  if (!options.dry_run && checked_bytes && !fo4::io::file_matches_bytes(fos_path, original_bytes)) {
    error = "the save changed while it was being cleaned; analyze it again";
    return false;
  }

  if (!options.dry_run &&
      !commit_cleaned_save(fos_path, output_path, original_bytes, result.cleaned_bytes, create_backup, error)) {
    return false;
  }

  out = std::move(result);
  error.clear();
  return true;
}

}  // namespace fo4::save


// --- merged from map_markers.cpp ---
namespace fo4::save {

namespace {

constexpr std::uint32_t k_change_form_flags = 0x00000001U;
constexpr std::uint32_t k_change_refr_move = 0x00000002U;
constexpr std::uint32_t k_change_refr_havok_move = 0x00000004U;
constexpr std::uint32_t k_change_refr_cell_changed = 0x00000008U;
constexpr std::uint32_t k_change_refr_scale = 0x00000010U;
constexpr std::uint32_t k_change_refr_base_object = 0x00000080U;
constexpr std::uint32_t k_change_refr_promoted = 0x02000000U;
constexpr std::uint32_t k_change_refr_extra_data = 0x0A6021C40U;

constexpr std::size_t k_initial_type_4_size = 27U;
constexpr std::size_t k_initial_type_5_size = 31U;
constexpr std::size_t k_initial_type_6_size = 34U;
constexpr std::size_t k_form_flags_size = 6U;
constexpr std::size_t k_ref_id_size = 3U;
constexpr std::size_t k_scale_size = 4U;
constexpr std::size_t k_max_extra_data_entries = 1024U;

constexpr std::uint8_t k_ref_id_type_created = 3U;

struct BodyReader {
  std::span<const std::byte> body;
  std::size_t offset{0};

  bool skip(std::size_t count) noexcept {
    if (count > body.size() - offset) {
      return false;
    }
    offset += count;
    return true;
  }

  bool read_u8(std::uint8_t& out) noexcept {
    if (offset >= body.size()) {
      return false;
    }
    out = std::to_integer<std::uint8_t>(body[offset]);
    ++offset;
    return true;
  }

  bool read_vsval(std::uint32_t& out) noexcept {
    std::uint8_t first = 0;
    if (!read_u8(first)) {
      return false;
    }
    if ((first & 0x01U) == 0U) {
      out = static_cast<std::uint32_t>(first >> 1);
      return true;
    }
    if ((first & 0x02U) == 0U) {
      out = static_cast<std::uint32_t>(first >> 2);
      return true;
    }
    if ((first & 0x04U) == 0U) {
      out = static_cast<std::uint32_t>(first >> 3);
      return true;
    }
    if (body.size() - offset < 3U) {
      return false;
    }
    const auto second = std::to_integer<std::uint32_t>(body[offset]);
    const auto third = std::to_integer<std::uint32_t>(body[offset + 1U]);
    const auto fourth = std::to_integer<std::uint32_t>(body[offset + 2U]);
    offset += 3U;
    out = (static_cast<std::uint32_t>(first) >> 4) | (second << 4) | (third << 12) | (fourth << 20);
    return true;
  }
};

std::size_t initial_data_size(std::uint32_t change_flags, std::uint8_t ref_id_type) noexcept {
  if (ref_id_type == k_ref_id_type_created) {
    return k_initial_type_5_size;
  }
  if ((change_flags & (k_change_refr_promoted | k_change_refr_cell_changed)) != 0U) {
    return k_initial_type_6_size;
  }
  if ((change_flags & (k_change_refr_havok_move | k_change_refr_move)) != 0U) {
    return k_initial_type_4_size;
  }
  return 0U;
}

std::optional<std::uint8_t> marker_flags(std::span<const std::byte> body,
                                         std::uint32_t change_flags,
                                         std::uint8_t ref_id_type) noexcept {
  BodyReader in{body};
  if (!in.skip(initial_data_size(change_flags, ref_id_type))) {
    return std::nullopt;
  }
  if ((change_flags & k_change_refr_havok_move) != 0U) {
    std::uint32_t havok_size = 0;
    if (!in.read_vsval(havok_size) || !in.skip(havok_size)) {
      return std::nullopt;
    }
  }
  if ((change_flags & k_change_form_flags) != 0U && !in.skip(k_form_flags_size)) {
    return std::nullopt;
  }
  if ((change_flags & k_change_refr_base_object) != 0U && !in.skip(k_ref_id_size)) {
    return std::nullopt;
  }
  if ((change_flags & k_change_refr_scale) != 0U && !in.skip(k_scale_size)) {
    return std::nullopt;
  }
  if ((change_flags & k_change_refr_extra_data) == 0U) {
    return std::nullopt;
  }
  std::uint32_t count = 0;
  if (!in.read_vsval(count) || count == 0U || count > k_max_extra_data_entries) {
    return std::nullopt;
  }
  std::uint8_t type = 0;
  if (!in.read_u8(type) || type != k_extra_data_type_map_marker) {
    return std::nullopt;
  }
  std::uint8_t flags = 0;
  if (!in.read_u8(flags)) {
    return std::nullopt;
  }
  return flags;
}

}  // namespace

std::vector<SavedMapMarker> read_saved_map_markers(std::span<const std::byte> file_bytes,
                                                    const SaveFile& save) {
  std::vector<SavedMapMarker> markers;
  for (const auto& form : save.change_forms) {
    if (form.form_type != 0U || form.is_compressed()) {
      continue;
    }
    const auto body = SaveFile::change_form_bytes(file_bytes, form);
    if (body.size() != form.stored_length) {
      continue;
    }
    const auto flags = marker_flags(body, form.change_flags, form.ref_id_type());
    if (!flags.has_value()) {
      continue;
    }
    markers.push_back(SavedMapMarker{resolve_ref_id(form.ref_id, save.form_id_array), *flags});
  }
  return markers;
}

std::optional<SavedMapMarker> find_saved_map_marker(std::span<const std::byte> file_bytes,
                                                    const SaveFile& save,
                                                    std::uint32_t form_id) {
  for (const auto& marker : read_saved_map_markers(file_bytes, save)) {
    if (marker.form_id == form_id) {
      return marker;
    }
  }
  return std::nullopt;
}

}  // namespace fo4::save

