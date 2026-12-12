#pragma once

#include "fo4/save/papyrus_section.hpp"
#include "fo4/save/save_header.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <unordered_map>
#include <vector>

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

struct SaveFileOverrides {
  std::unordered_map<std::uint32_t, std::vector<std::byte>> global_data_replacements;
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
