#include "fo4/save/save_file.hpp"
#include "fo4/binary/cursor.hpp"
#include "fo4/core/error.hpp"
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <string>
#include <utility>
#include <vector>
#include "fo4/text/encoding.hpp"
#include <string_view>
#include <cstdio>

namespace fo4::save {

namespace {

constexpr std::size_t k_location_table_unused_words = 15U;
constexpr std::size_t k_location_table_total_words = 25U;

void write_u8(std::vector<std::byte>& out, std::uint8_t value) {
  out.push_back(static_cast<std::byte>(value));
}

void write_u16(std::vector<std::byte>& out, std::uint16_t value) {
  write_u8(out, static_cast<std::uint8_t>(value & 0xFFU));
  write_u8(out, static_cast<std::uint8_t>((value >> 8) & 0xFFU));
}

void write_u32(std::vector<std::byte>& out, std::uint32_t value) {
  write_u16(out, static_cast<std::uint16_t>(value & 0xFFFFU));
  write_u16(out, static_cast<std::uint16_t>((value >> 16) & 0xFFFFU));
}

void write_f32(std::vector<std::byte>& out, float value) {
  std::uint32_t bits = 0U;
  std::memcpy(&bits, &value, sizeof(bits));
  write_u32(out, bits);
}

void patch_u32(std::vector<std::byte>& out, std::size_t offset, std::uint32_t value) {
  out[offset] = static_cast<std::byte>(value & 0xFFU);
  out[offset + 1U] = static_cast<std::byte>((value >> 8) & 0xFFU);
  out[offset + 2U] = static_cast<std::byte>((value >> 16) & 0xFFU);
  out[offset + 3U] = static_cast<std::byte>((value >> 24) & 0xFFU);
}

std::uint32_t checked_u32_offset(std::size_t value, const char* label) {
  if (value > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
    throw parse_error(value, std::string(label) + " exceeds 32-bit .fos offset limit");
  }
  return static_cast<std::uint32_t>(value);
}

void write_change_form_length(std::vector<std::byte>& out, std::uint8_t size_code, std::uint32_t value) {
  switch (size_code) {
    case 0U:
      if (value > 0xFFU) {
        throw parse_error(out.size(), "ChangeForm length exceeds uint8 encoding");
      }
      write_u8(out, static_cast<std::uint8_t>(value));
      break;
    case 1U:
      if (value > 0xFFFFU) {
        throw parse_error(out.size(), "ChangeForm length exceeds uint16 encoding");
      }
      write_u16(out, static_cast<std::uint16_t>(value));
      break;
    case 2U:
      write_u32(out, value);
      break;
    default:
      throw parse_error(out.size(), "invalid ChangeForm length size code");
  }
}

std::uint8_t minimal_change_form_length_code(std::uint32_t stored_length,
                                             std::uint32_t uncompressed_length) noexcept {
  const std::uint32_t max_len = stored_length > uncompressed_length ? stored_length : uncompressed_length;
  if (max_len <= 0xFFU) {
    return 0U;
  }
  if (max_len <= 0xFFFFU) {
    return 1U;
  }
  return 2U;
}

void write_change_forms(std::vector<std::byte>& out,
                        std::span<const std::byte> original_bytes,
                        const std::vector<ChangeFormHeader>& forms,
                        const SaveFileOverrides& overrides) {
  for (const auto& entry : overrides.change_form_replacements) {
    if (entry.first >= forms.size()) {
      throw parse_error(out.size(), "ChangeForm override index is out of range");
    }
  }
  for (std::size_t i = 0; i < forms.size(); ++i) {
    const auto& form = forms[i];
    const auto it = overrides.change_form_replacements.find(i);
    std::uint32_t change_flags = form.change_flags;
    std::uint8_t form_type = form.form_type;
    std::uint8_t version = form.version;
    std::uint8_t length_size_code = form.length_size_code;
    std::uint32_t stored_length = form.stored_length;
    std::uint32_t uncompressed_length = form.uncompressed_length;
    std::span<const std::byte> payload;
    if (it != overrides.change_form_replacements.end()) {
      const auto& ov = it->second;
      change_flags = ov.change_flags.value_or(form.change_flags);
      form_type = ov.form_type.value_or(form.form_type);
      if (form_type > 0x3FU) {
        throw parse_error(out.size(), "ChangeForm override form_type exceeds 6-bit encoding");
      }
      version = ov.version.value_or(form.version);
      payload = ov.payload;
      stored_length = checked_u32_offset(payload.size(), "ChangeForm override payload length");
      uncompressed_length = ov.uncompressed_length;
      length_size_code = minimal_change_form_length_code(stored_length, uncompressed_length);
    } else {
      payload = SaveFile::change_form_bytes(original_bytes, form);
      if (payload.size() != form.stored_length) {
        throw parse_error(form.data_offset, "ChangeForm payload is out of bounds in original buffer");
      }
    }
    write_u8(out, form.ref_id[0]);
    write_u8(out, form.ref_id[1]);
    write_u8(out, form.ref_id[2]);
    write_u32(out, change_flags);
    const auto raw_type = static_cast<std::uint8_t>(
        ((length_size_code & 0x03U) << 6) | (form_type & 0x3FU));
    write_u8(out, raw_type);
    write_u8(out, version);
    write_change_form_length(out, length_size_code, stored_length);
    write_change_form_length(out, length_size_code, uncompressed_length);
    out.insert(out.end(), payload.begin(), payload.end());
  }
}

void write_global_data_table(std::vector<std::byte>& out,
                             std::span<const std::byte> original_bytes,
                             const std::vector<GlobalDataEntry>& entries,
                             const SaveFileOverrides& overrides) {
  for (const auto& entry : entries) {
    std::span<const std::byte> payload;
    const auto it = overrides.global_data_replacements.find(entry.type);
    if (it != overrides.global_data_replacements.end()) {
      payload = it->second;
    } else {
      payload = SaveFile::global_data_bytes(original_bytes, entry);
      if (payload.size() != entry.length) {
        throw parse_error(entry.data_offset, "Global Data entry payload is out of bounds in original buffer");
      }
    }
    const auto length = checked_u32_offset(payload.size(), "Global Data entry length");
    write_u32(out, entry.type);
    write_u32(out, length);
    out.insert(out.end(), payload.begin(), payload.end());
  }
}

std::vector<GlobalDataEntry> read_global_data_table(std::span<const std::byte> file_bytes,
                                                    std::uint32_t table_offset,
                                                    std::uint32_t entry_count,
                                                    const char* table_name) {
  std::vector<GlobalDataEntry> entries;
  if (entry_count == 0U) {
    return entries;
  }
  if (table_offset > file_bytes.size()) {
    throw parse_error(table_offset, std::string(table_name) + " offset is past end of save file");
  }
  binary::Cursor in(file_bytes.subspan(table_offset), table_offset);
  if (static_cast<std::uint64_t>(entry_count) * 8U > in.remaining()) {
    throw parse_error(in.absolute_offset(), std::string(table_name) + " count exceeds remaining save size");
  }
  entries.reserve(entry_count);
  for (std::uint32_t i = 0; i < entry_count; ++i) {
    GlobalDataEntry entry;
    entry.type = in.read_u32();
    entry.length = in.read_u32();
    entry.data_offset = in.absolute_offset();
    if (entry.length > in.remaining()) {
      throw parse_error(entry.data_offset, std::string(table_name) + " entry payload exceeds save size");
    }
    in.read_bytes(entry.length);
    entries.push_back(entry);
  }
  return entries;
}

std::vector<std::uint32_t> read_form_id_array(std::span<const std::byte> file_bytes, std::uint32_t offset) {
  std::vector<std::uint32_t> form_ids;
  if (offset == 0U) {
    return form_ids;
  }
  if (offset > file_bytes.size()) {
    throw parse_error(offset, "FormID array offset is past end of save file");
  }
  binary::Cursor in(file_bytes.subspan(offset), offset);
  const auto count = in.read_u32();
  if (static_cast<std::uint64_t>(count) * 4U > in.remaining()) {
    throw parse_error(in.absolute_offset(), "FormID array count exceeds remaining save size");
  }
  form_ids.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    form_ids.push_back(in.read_u32());
  }
  return form_ids;
}

std::uint32_t read_change_form_length(binary::Cursor& in, std::uint8_t size_code) {
  switch (size_code) {
    case 0U:
      return in.read_u8();
    case 1U:
      return in.read_u16();
    case 2U:
      return in.read_u32();
    default:
      throw parse_error(in.absolute_offset(), "invalid ChangeForm length size code 3");
  }
}

std::vector<ChangeFormHeader> read_change_forms(std::span<const std::byte> file_bytes,
                                                std::uint32_t offset,
                                                std::uint32_t count) {
  std::vector<ChangeFormHeader> forms;
  if (count == 0U) {
    return forms;
  }
  if (offset > file_bytes.size()) {
    throw parse_error(offset, "ChangeForms offset is past end of save file");
  }
  binary::Cursor in(file_bytes.subspan(offset), offset);
  if (static_cast<std::uint64_t>(count) * 11U > in.remaining()) {
    throw parse_error(in.absolute_offset(), "ChangeForm count exceeds remaining save size");
  }
  forms.reserve(count);
  for (std::uint32_t i = 0; i < count; ++i) {
    ChangeFormHeader form;
    form.ref_id[0] = in.read_u8();
    form.ref_id[1] = in.read_u8();
    form.ref_id[2] = in.read_u8();
    form.change_flags = in.read_u32();
    const auto raw_type = in.read_u8();
    form.form_type = static_cast<std::uint8_t>(raw_type & 0x3FU);
    form.length_size_code = static_cast<std::uint8_t>((raw_type >> 6) & 0x03U);
    form.version = in.read_u8();
    form.stored_length = read_change_form_length(in, form.length_size_code);
    form.uncompressed_length = read_change_form_length(in, form.length_size_code);
    form.data_offset = in.absolute_offset();
    if (form.stored_length > in.remaining()) {
      throw parse_error(form.data_offset, "ChangeForm payload exceeds save size");
    }
    in.read_bytes(form.stored_length);
    forms.push_back(form);
  }
  return forms;
}

SaveFile read_save_file(std::span<const std::byte> bytes, bool with_papyrus) {
  SaveFile out;
  std::size_t after_plugins = 0;
  std::string header_error;
  if (!parse_save_header_with_end(bytes, out.header, after_plugins, header_error)) {
    throw parse_error(0, header_error);
  }
  out.location_table_offset = after_plugins;

  binary::Cursor loc(bytes.subspan(after_plugins), after_plugins);
  out.location_table.form_id_array_count_offset = loc.read_u32();
  out.location_table.unknown_table_3_offset = loc.read_u32();
  out.location_table.global_data_table_1_offset = loc.read_u32();
  out.location_table.global_data_table_2_offset = loc.read_u32();
  out.location_table.change_forms_offset = loc.read_u32();
  out.location_table.global_data_table_3_offset = loc.read_u32();
  out.location_table.global_data_table_1_count = loc.read_u32();
  out.location_table.global_data_table_2_count = loc.read_u32();
  out.location_table.global_data_table_3_count = loc.read_u32();
  out.location_table.change_form_count = loc.read_u32();
  loc.read_bytes(k_location_table_unused_words * 4U);

  out.global_data_table_1 = read_global_data_table(
      bytes, out.location_table.global_data_table_1_offset,
      out.location_table.global_data_table_1_count, "Global Data Table 1");
  out.global_data_table_2 = read_global_data_table(
      bytes, out.location_table.global_data_table_2_offset,
      out.location_table.global_data_table_2_count, "Global Data Table 2");
  out.global_data_table_3 = read_global_data_table(
      bytes, out.location_table.global_data_table_3_offset,
      out.location_table.global_data_table_3_count, "Global Data Table 3");

  out.form_id_array = read_form_id_array(bytes, out.location_table.form_id_array_count_offset);
  out.change_forms = read_change_forms(
      bytes, out.location_table.change_forms_offset, out.location_table.change_form_count);

  const auto* papyrus_entry =
      with_papyrus ? out.find_global_data(k_global_data_type_papyrus) : nullptr;
  if (papyrus_entry != nullptr) {
    const auto papyrus_slice = SaveFile::global_data_bytes(bytes, *papyrus_entry);
    PapyrusSection parsed_papyrus;
    std::string papyrus_error;
    if (!parse_papyrus_section(papyrus_slice, parsed_papyrus, papyrus_error)) {
      throw parse_error(papyrus_entry->data_offset, "Papyrus section: " + papyrus_error);
    }
    PapyrusSectionHeader header_copy;
    header_copy.header_version = parsed_papyrus.header_version;
    header_copy.string_count = static_cast<std::uint32_t>(parsed_papyrus.strings.size());
    header_copy.strings = parsed_papyrus.strings;
    header_copy.script_count = static_cast<std::uint32_t>(parsed_papyrus.scripts.size());
    header_copy.scripts = parsed_papyrus.scripts;
    header_copy.instance_count = static_cast<std::uint32_t>(parsed_papyrus.instances.size());
    header_copy.instances = parsed_papyrus.instances;
    header_copy.parsed_bytes = parsed_papyrus.parsed_bytes;
    header_copy.section_size = parsed_papyrus.section_size;
    out.papyrus_header = std::move(header_copy);
    out.papyrus = std::move(parsed_papyrus);
  }

  return out;
}

std::vector<std::byte> write_save_file_impl(std::span<const std::byte> original_bytes,
                                            const SaveFile& save,
                                            const SaveFileOverrides& overrides) {
  const std::size_t loc_size = k_location_table_total_words * 4U;
  if (save.location_table_offset == 0U ||
      save.location_table_offset > original_bytes.size() ||
      loc_size > original_bytes.size() - save.location_table_offset) {
    throw parse_error(save.location_table_offset, "invalid location_table_offset for save serialization");
  }

  std::vector<std::byte> out;
  out.reserve(original_bytes.size());

  out.insert(out.end(), original_bytes.begin(),
             original_bytes.begin() + static_cast<std::ptrdiff_t>(save.location_table_offset));

  const std::size_t loc_offset = out.size();
  out.insert(out.end(),
             original_bytes.begin() + static_cast<std::ptrdiff_t>(save.location_table_offset),
             original_bytes.begin() + static_cast<std::ptrdiff_t>(save.location_table_offset + loc_size));

  const auto gd1_offset = checked_u32_offset(out.size(), "Global Data Table 1 offset");
  write_global_data_table(out, original_bytes, save.global_data_table_1, overrides);

  const auto gd2_offset = checked_u32_offset(out.size(), "Global Data Table 2 offset");
  write_global_data_table(out, original_bytes, save.global_data_table_2, overrides);

  const auto cf_offset = checked_u32_offset(out.size(), "ChangeForms offset");
  write_change_forms(out, original_bytes, save.change_forms, overrides);

  const auto gd3_offset = checked_u32_offset(out.size(), "Global Data Table 3 offset");
  write_global_data_table(out, original_bytes, save.global_data_table_3, overrides);

  std::uint32_t form_id_offset = 0U;
  if (save.location_table.form_id_array_count_offset != 0U || !save.form_id_array.empty()) {
    form_id_offset = checked_u32_offset(out.size(), "FormID array offset");
    write_u32(out, static_cast<std::uint32_t>(save.form_id_array.size()));
    for (const std::uint32_t fid : save.form_id_array) {
      write_u32(out, fid);
    }
  }

  // Constraint: the visited-worldspace array sits between the FormID array and unknown table 3 and is not modelled.
  std::size_t tail_start = save.location_table.unknown_table_3_offset;
  const std::size_t original_form_id_offset = save.location_table.form_id_array_count_offset;
  if (original_form_id_offset != 0U && tail_start != 0U) {
    if (original_form_id_offset > original_bytes.size() || original_bytes.size() - original_form_id_offset < 4U) {
      throw parse_error(original_form_id_offset, "FormID array offset is past end of save file");
    }
    binary::Cursor count_in(original_bytes.subspan(original_form_id_offset), original_form_id_offset);
    const std::uint64_t original_form_id_end =
        original_form_id_offset + 4ULL + static_cast<std::uint64_t>(count_in.read_u32()) * 4ULL;
    if (original_form_id_end > tail_start || tail_start > original_bytes.size()) {
      throw parse_error(tail_start, "unknown_table_3 offset does not follow the FormID array");
    }
    tail_start = static_cast<std::size_t>(original_form_id_end);
  }

  std::uint32_t unk3_offset = 0U;
  if (save.location_table.unknown_table_3_offset != 0U &&
      save.location_table.unknown_table_3_offset <= original_bytes.size()) {
    const auto copied_from = out.size();
    out.insert(out.end(), original_bytes.begin() + static_cast<std::ptrdiff_t>(tail_start), original_bytes.end());
    unk3_offset = checked_u32_offset(copied_from + (save.location_table.unknown_table_3_offset - tail_start),
                                     "unknown_table_3 offset");
  } else {
    unk3_offset = checked_u32_offset(out.size(), "unknown_table_3 offset");
  }

  patch_u32(out, loc_offset + 0U, form_id_offset);
  patch_u32(out, loc_offset + 4U, unk3_offset);
  patch_u32(out, loc_offset + 8U, gd1_offset);
  patch_u32(out, loc_offset + 12U, gd2_offset);
  patch_u32(out, loc_offset + 16U, cf_offset);
  patch_u32(out, loc_offset + 20U, gd3_offset);
  patch_u32(out, loc_offset + 24U, static_cast<std::uint32_t>(save.global_data_table_1.size()));
  patch_u32(out, loc_offset + 28U, static_cast<std::uint32_t>(save.global_data_table_2.size()));
  patch_u32(out, loc_offset + 32U, static_cast<std::uint32_t>(save.global_data_table_3.size()));
  patch_u32(out, loc_offset + 36U, static_cast<std::uint32_t>(save.change_forms.size()));

  return out;
}

}  // namespace

const GlobalDataEntry* SaveFile::find_global_data(std::uint32_t type) const noexcept {
  for (const auto& entry : global_data_table_1) {
    if (entry.type == type) return &entry;
  }
  for (const auto& entry : global_data_table_2) {
    if (entry.type == type) return &entry;
  }
  for (const auto& entry : global_data_table_3) {
    if (entry.type == type) return &entry;
  }
  return nullptr;
}

std::span<const std::byte> SaveFile::global_data_bytes(std::span<const std::byte> file_bytes,
                                                       const GlobalDataEntry& entry) noexcept {
  if (entry.data_offset > file_bytes.size() || entry.length > file_bytes.size() - entry.data_offset) {
    return {};
  }
  return file_bytes.subspan(entry.data_offset, entry.length);
}

std::span<const std::byte> SaveFile::change_form_bytes(std::span<const std::byte> file_bytes,
                                                       const ChangeFormHeader& form) noexcept {
  if (form.data_offset > file_bytes.size() || form.stored_length > file_bytes.size() - form.data_offset) {
    return {};
  }
  return file_bytes.subspan(form.data_offset, form.stored_length);
}

std::vector<std::size_t> find_change_forms(const SaveFile& save, std::uint32_t form_id) {
  std::vector<std::size_t> found;
  if (form_id == 0U) return found;
  for (std::size_t i = 0; i < save.change_forms.size(); ++i) {
    if (resolve_ref_id(save.change_forms[i].ref_id, save.form_id_array) == form_id) {
      found.push_back(i);
    }
  }
  return found;
}

bool parse_save_file(std::span<const std::byte> bytes, SaveFile& out, std::string& error) {
  try {
    SaveFile parsed = read_save_file(bytes, true);
    out = std::move(parsed);
    error.clear();
    return true;
  } catch (const parse_error& failure) {
    error = failure.parse_message() + " (offset " + std::to_string(failure.offset()) + ")";
    return false;
  }
}

bool parse_save_file_structure(std::span<const std::byte> bytes, SaveFile& out, std::string& error) {
  try {
    SaveFile parsed = read_save_file(bytes, false);
    out = std::move(parsed);
    error.clear();
    return true;
  } catch (const parse_error& failure) {
    error = failure.parse_message() + " (offset " + std::to_string(failure.offset()) + ")";
    return false;
  }
}

bool parse_global_variables(std::span<const std::byte> payload,
                            std::span<const std::uint32_t> form_id_array,
                            std::vector<GlobalVariableEntry>& out,
                            std::string& error) {
  try {
    if (payload.size() < 4U) {
      error = "Global Variables payload is smaller than count header";
      return false;
    }
    binary::Cursor in(payload);
    const std::uint32_t count = in.read_u32();
    const std::uint64_t expected_bytes = static_cast<std::uint64_t>(count) * 7U;
    if (expected_bytes != in.remaining()) {
      error = "Global Variables payload size does not match entry count";
      return false;
    }
    std::vector<GlobalVariableEntry> parsed;
    parsed.reserve(count);
    for (std::uint32_t i = 0; i < count; ++i) {
      GlobalVariableEntry entry;
      entry.ref_id[0] = in.read_u8();
      entry.ref_id[1] = in.read_u8();
      entry.ref_id[2] = in.read_u8();
      entry.form_id = resolve_ref_id(entry.ref_id, form_id_array);
      entry.value = in.read_f32();
      parsed.push_back(entry);
    }
    out = std::move(parsed);
    error.clear();
    return true;
  } catch (const parse_error& failure) {
    error = failure.parse_message();
    return false;
  }
}

bool serialize_global_variables(std::span<const GlobalVariableEntry> entries,
                                std::vector<std::byte>& out,
                                std::string& error) {
  if (entries.size() > static_cast<std::size_t>(std::numeric_limits<std::uint32_t>::max())) {
    error = "Global Variables count exceeds uint32 limit";
    return false;
  }
  std::vector<std::byte> encoded;
  encoded.reserve(4U + entries.size() * 7U);
  write_u32(encoded, static_cast<std::uint32_t>(entries.size()));
  for (const auto& entry : entries) {
    write_u8(encoded, entry.ref_id[0]);
    write_u8(encoded, entry.ref_id[1]);
    write_u8(encoded, entry.ref_id[2]);
    write_f32(encoded, entry.value);
  }
  out = std::move(encoded);
  error.clear();
  return true;
}

bool serialize_save_file(std::span<const std::byte> original_bytes,
                         const SaveFile& save,
                         const SaveFileOverrides& overrides,
                         std::vector<std::byte>& out,
                         std::string& error) {
  try {
    std::vector<std::byte> encoded = write_save_file_impl(original_bytes, save, overrides);
    out = std::move(encoded);
    error.clear();
    return true;
  } catch (const parse_error& failure) {
    error = failure.parse_message() + " (offset " + std::to_string(failure.offset()) + ")";
    return false;
  }
}

}  // namespace fo4::save


// --- merged from save_header.cpp ---
namespace fo4::save {

namespace {

constexpr char k_magic[] = "FO4_SAVEGAME";
constexpr std::size_t k_magic_size = sizeof(k_magic) - 1;

std::string read_wstring(binary::Cursor& in) {
  const auto bytes = in.read_bytes(in.read_u16());
  return text::windows1252_to_utf8(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
}

SaveHeader read_header(std::span<const std::byte> bytes, std::size_t& end_offset) {
  if (bytes.size() < k_magic_size || std::memcmp(bytes.data(), k_magic, k_magic_size) != 0) {
    throw parse_error(0, "not a Fallout 4 save: bad magic");
  }
  binary::Cursor in(bytes);
  in.read_bytes(k_magic_size);
  const auto header_size = in.read_u32();
  const auto header_offset = in.absolute_offset();
  binary::Cursor header(in.read_bytes(header_size), header_offset);

  SaveHeader out;
  out.version = header.read_u32();
  if (out.version != k_save_version) {
    throw parse_error(header_offset, "unsupported save version " + std::to_string(out.version));
  }
  out.save_number = header.read_u32();
  out.player_name = read_wstring(header);
  out.level = header.read_u32();
  out.location = read_wstring(header);
  out.playtime = read_wstring(header);
  out.race = read_wstring(header);
  out.sex = header.read_u16();
  out.current_xp = header.read_f32();
  out.required_xp = header.read_f32();
  const auto filetime_low = header.read_u32();
  out.filetime = (static_cast<std::uint64_t>(header.read_u32()) << 32) | filetime_low;
  out.screenshot_width = header.read_u32();
  out.screenshot_height = header.read_u32();
  if (!header.at_end()) {
    throw parse_error(header.absolute_offset(), "save header size does not match its fields");
  }
  if (out.screenshot_width > k_max_screenshot_dimension || out.screenshot_height > k_max_screenshot_dimension) {
    throw parse_error(in.absolute_offset(), "save screenshot dimensions are too large: " +
                                                std::to_string(out.screenshot_width) + "x" +
                                                std::to_string(out.screenshot_height));
  }
  out.screenshot = in.read_bytes(static_cast<std::size_t>(std::uint64_t{out.screenshot_width} *
                                                          out.screenshot_height * 4U));

  out.form_version = in.read_u8();
  out.game_version = read_wstring(in);
  const auto plugin_size = in.read_u32();
  const auto plugin_offset = in.absolute_offset();
  binary::Cursor plugins(in.read_bytes(plugin_size), plugin_offset);
  for (std::size_t left = plugins.read_u8(); left > 0; --left) {
    out.plugins.push_back(read_wstring(plugins));
  }
  if (!plugins.at_end()) {
    for (std::size_t left = plugins.read_u16(); left > 0; --left) {
      out.light_plugins.push_back(read_wstring(plugins));
    }
    if (!plugins.at_end()) {
      throw parse_error(plugins.absolute_offset(), "save plugin list size does not match its entries");
    }
  }
  end_offset = in.position();
  return out;
}

}  // namespace

bool parse_save_header_with_end(std::span<const std::byte> bytes,
                                SaveHeader& out,
                                std::size_t& end_offset,
                                std::string& error) {
  try {
    std::size_t parsed_end = 0;
    SaveHeader parsed = read_header(bytes, parsed_end);
    out = std::move(parsed);
    end_offset = parsed_end;
    error.clear();
    return true;
  } catch (const parse_error& failure) {
    error = failure.parse_message() + " (offset " + std::to_string(failure.offset()) + ")";
    return false;
  }
}

bool parse_save_header(std::span<const std::byte> bytes, SaveHeader& out, std::string& error) {
  std::size_t ignored_end = 0;
  return parse_save_header_with_end(bytes, out, ignored_end, error);
}

}  // namespace fo4::save


// --- merged from f4se_cosave.cpp ---
namespace fo4::save {

namespace {

constexpr char k_f4se_magic[] = "F4SE";
constexpr std::size_t k_f4se_magic_size = sizeof(k_f4se_magic) - 1U;
constexpr std::size_t k_plugin_header_size = 12U;
constexpr std::size_t k_chunk_header_size = 12U;

F4seCosave read_cosave(std::span<const std::byte> bytes) {
  if (bytes.size() < k_f4se_magic_size || std::memcmp(bytes.data(), k_f4se_magic, k_f4se_magic_size) != 0) {
    throw parse_error(0, "not an F4SE co-save: bad magic");
  }

  binary::Cursor in(bytes);
  in.read_bytes(k_f4se_magic_size);

  F4seCosave out;
  out.format_version = in.read_u32();
  if (out.format_version == 0U || out.format_version > k_f4se_cosave_format_version) {
    throw parse_error(4, "unsupported F4SE co-save format version " + std::to_string(out.format_version));
  }
  out.f4se_version = in.read_u32();
  out.runtime_version = in.read_u32();
  out.plugin_count = in.read_u32();

  if (static_cast<std::uint64_t>(out.plugin_count) * k_plugin_header_size > in.remaining()) {
    throw parse_error(in.absolute_offset(), "F4SE co-save plugin count exceeds remaining file size");
  }

  out.plugins.reserve(out.plugin_count);
  for (std::uint32_t p = 0; p < out.plugin_count; ++p) {
    F4sePluginDirectory plugin;
    plugin.uid = in.read_u32();
    plugin.chunk_count = in.read_u32();
    plugin.length = in.read_u32();
    plugin.data_offset = in.absolute_offset();

    if (plugin.length > in.remaining()) {
      throw parse_error(plugin.data_offset, "F4SE plugin block length exceeds file size");
    }
    const auto plugin_payload = in.read_bytes(plugin.length);
    binary::Cursor chunk_in(plugin_payload, plugin.data_offset);

    if (static_cast<std::uint64_t>(plugin.chunk_count) * k_chunk_header_size > chunk_in.remaining()) {
      throw parse_error(chunk_in.absolute_offset(), "F4SE plugin chunk count exceeds plugin block size");
    }

    plugin.chunks.reserve(plugin.chunk_count);
    for (std::uint32_t c = 0; c < plugin.chunk_count; ++c) {
      F4seChunkHeader chunk;
      chunk.type = chunk_in.read_u32();
      chunk.version = chunk_in.read_u32();
      chunk.length = chunk_in.read_u32();
      chunk.data_offset = chunk_in.absolute_offset();
      if (chunk.length > chunk_in.remaining()) {
        throw parse_error(chunk.data_offset, "F4SE chunk payload exceeds plugin block size");
      }
      chunk_in.read_bytes(chunk.length);
      plugin.chunks.push_back(chunk);
    }

    if (!chunk_in.at_end()) {
      throw parse_error(chunk_in.absolute_offset(), "F4SE plugin block has trailing unread bytes");
    }
    out.plugins.push_back(std::move(plugin));
  }

  return out;
}

}  // namespace

const F4sePluginDirectory* F4seCosave::find_plugin(std::uint32_t uid) const noexcept {
  for (const auto& plugin : plugins) {
    if (plugin.uid == uid) {
      return &plugin;
    }
  }
  return nullptr;
}

std::span<const std::byte> F4seCosave::chunk_bytes(std::span<const std::byte> file_bytes,
                                                   const F4seChunkHeader& chunk) noexcept {
  if (chunk.data_offset > file_bytes.size() || chunk.length > file_bytes.size() - chunk.data_offset) {
    return {};
  }
  return file_bytes.subspan(chunk.data_offset, chunk.length);
}

std::string F4seCosave::format_tag(std::uint32_t tag) {
  char chars[4] = {
      static_cast<char>(tag & 0xFFU),
      static_cast<char>((tag >> 8) & 0xFFU),
      static_cast<char>((tag >> 16) & 0xFFU),
      static_cast<char>((tag >> 24) & 0xFFU),
  };
  bool printable = true;
  for (const char ch : chars) {
    const auto uch = static_cast<unsigned char>(ch);
    if (uch < 0x20U || uch > 0x7EU) {
      printable = false;
      break;
    }
  }
  if (printable) {
    return std::string(chars, 4U);
  }
  char hex[16];
  std::snprintf(hex, sizeof(hex), "0x%08X", static_cast<unsigned int>(tag));
  return std::string(hex);
}

bool parse_f4se_cosave(std::span<const std::byte> bytes, F4seCosave& out, std::string& error) {
  try {
    F4seCosave parsed = read_cosave(bytes);
    out = std::move(parsed);
    error.clear();
    return true;
  } catch (const parse_error& failure) {
    error = failure.parse_message() + " (offset " + std::to_string(failure.offset()) + ")";
    return false;
  }
}

}  // namespace fo4::save

