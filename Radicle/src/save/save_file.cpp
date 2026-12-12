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
  for (const auto& form : save.change_forms) {
    const auto payload = SaveFile::change_form_bytes(original_bytes, form);
    if (payload.size() != form.stored_length) {
      throw parse_error(form.data_offset, "ChangeForm payload is out of bounds in original buffer");
    }
    write_u8(out, form.ref_id[0]);
    write_u8(out, form.ref_id[1]);
    write_u8(out, form.ref_id[2]);
    write_u32(out, form.change_flags);
    const auto raw_type = static_cast<std::uint8_t>(
        ((form.length_size_code & 0x03U) << 6) | (form.form_type & 0x3FU));
    write_u8(out, raw_type);
    write_u8(out, form.version);
    write_change_form_length(out, form.length_size_code, form.stored_length);
    write_change_form_length(out, form.length_size_code, form.uncompressed_length);
    out.insert(out.end(), payload.begin(), payload.end());
  }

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
