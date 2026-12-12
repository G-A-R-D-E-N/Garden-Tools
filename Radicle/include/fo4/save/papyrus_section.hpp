#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::save {

inline constexpr std::uint32_t k_global_data_type_papyrus = 1001U;
inline constexpr std::uint32_t k_papyrus_string_cap = 65535U;

struct PapyrusScriptMember {
  std::uint32_t name_index{0};
  std::uint32_t type_index{0};
  std::string name;
  std::string type;
};

struct PapyrusScriptDefHeader {
  std::uint32_t name_index{0};
  std::uint32_t type_index{0};
  std::string name;
  std::string type;
  std::uint32_t member_count{0};
  std::vector<PapyrusScriptMember> members;
};

struct PapyrusScriptInstanceHeader {
  std::uint32_t id{0};
  std::uint32_t script_name_index{0};
  std::string script_name;
  std::uint16_t unknown_flags{0};
  std::uint16_t unknown_flag_bits{0};
  std::array<std::uint8_t, 3> ref_id{0, 0, 0};
  std::uint8_t used{0};
};

struct PapyrusReference {
  std::uint32_t id{0};
  std::uint32_t type_name_index{0};
  std::string type_name;
  std::uint16_t unknown_flags{0};
  std::uint16_t unknown_flag_bits{0};
  std::array<std::uint8_t, 3> ref_id{0, 0, 0};
  std::uint8_t used{0};
};

struct PapyrusArrayInfo {
  std::uint32_t id{0};
  std::uint8_t element_type{0};
  std::uint32_t ref_type_index{0};
  std::string ref_type_name;
  std::uint32_t length{0};

  bool has_ref_type() const noexcept { return element_type == 1U || element_type == 7U; }
};

struct PapyrusStackFrame {
  std::uint32_t variable_count{0};
  std::uint8_t flag{0};
  std::uint8_t function_type{0};
  std::uint32_t script_name_index{0};
  std::uint32_t base_name_index{0};
  std::uint32_t state_name_index{0};
  std::string script_name;
  std::string base_name;
  std::string state_name;
  std::uint32_t instruction_pointer{0};
  std::uint32_t owner_instance_id{0};
};

struct PapyrusActiveThread {
  std::uint32_t thread_id{0};
  std::uint8_t has_stack{0};
  std::uint8_t stack_flags{0};
  std::vector<PapyrusStackFrame> frames;
};

struct PapyrusSectionHeader {
  std::uint16_t header_version{0};
  std::uint32_t string_count{0};
  std::vector<std::string> strings;
  std::uint32_t script_count{0};
  std::vector<PapyrusScriptDefHeader> scripts;
  std::uint32_t instance_count{0};
  std::vector<PapyrusScriptInstanceHeader> instances;
  std::size_t parsed_bytes{0};
  std::size_t section_size{0};
};

struct PapyrusSection {
  std::uint16_t header_version{2};
  std::vector<std::string> strings;
  std::vector<PapyrusScriptDefHeader> scripts;
  bool has_instances_table{false};
  std::vector<PapyrusScriptInstanceHeader> instances;
  bool has_extended_tables{false};
  std::vector<PapyrusReference> references;
  std::vector<PapyrusArrayInfo> arrays;
  std::uint32_t next_runtime_id{0};
  std::vector<PapyrusActiveThread> active_threads;
  std::vector<std::byte> trailing_data;
  std::size_t parsed_bytes{0};
  std::size_t section_size{0};

  bool is_string_table_bloated() const noexcept { return strings.size() >= k_papyrus_string_cap; }
  double string_table_usage_ratio() const noexcept {
    return static_cast<double>(strings.size()) / static_cast<double>(k_papyrus_string_cap);
  }
};

bool is_ref_id_zero(const std::array<std::uint8_t, 3>& ref_id) noexcept;
std::uint32_t resolve_ref_id(const std::array<std::uint8_t, 3>& ref_id,
                             std::span<const std::uint32_t> form_id_array) noexcept;
bool is_unattached_instance(const PapyrusScriptInstanceHeader& instance,
                            std::span<const std::uint32_t> form_id_array) noexcept;
bool is_undefined_script_name(std::string_view name) noexcept;

// Invariant: `out` is untouched on failure; all counts are bounds-checked before allocation.
bool parse_papyrus_section_header(std::span<const std::byte> section_bytes,
                                  PapyrusSectionHeader& out,
                                  std::string& error);

// Invariant: `out` is untouched on failure; preserves trailing VM bytes verbatim.
bool parse_papyrus_section(std::span<const std::byte> section_bytes,
                           PapyrusSection& out,
                           std::string& error);

// Invariant: `out` is untouched on failure; validates version and string table indices.
bool serialize_papyrus_section(const PapyrusSection& section,
                               std::vector<std::byte>& out,
                               std::string& error);

}  // namespace fo4::save
