#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/core/formid.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/container.hpp"

namespace fo4 {

std::vector<std::size_t> vmad_formid_offsets(std::span<const std::byte> data,
                                              Signature record_signature);

struct VmadCoverage {
  bool unsupported{false};
  bool failed{false};
  bool trailing_data{false};
  bool fully_consumed{false};
  std::uint32_t fragment_count{0};
  std::uint32_t fragment_script_count{0};

  bool complete() const {
    return !unsupported && !failed && !trailing_data && fully_consumed;
  }
};

VmadCoverage vmad_coverage(std::span<const std::byte> data,
                           Signature record_signature);

bool vmad_has_unsupported_properties(std::span<const std::byte> data,
                                     Signature record_signature);

std::optional<std::vector<std::size_t>> vmad_formid_offsets_for_remap(
    std::span<const std::byte> data,
    Signature record_signature);

struct QuestVmadBindings {
  bool binds_stages{false};
  bool binds_aliases{false};
  bool unparseable{false};
};

QuestVmadBindings quest_vmad_bindings(std::span<const std::byte> data);

struct QuestVmadAliasBinding {
  std::size_t alias_id_offset{0};
  std::int16_t alias_id{0};
};

struct QuestVmadFragmentBinding {
  std::size_t stage_offset{0};
  std::uint16_t stage{0};
  std::size_t stage_index_offset{0};
  std::int32_t stage_index{0};
};

struct QuestVmadLayout {
  bool unparseable{false};
  bool unsupported{false};
  std::int16_t object_format{0};
  std::vector<QuestVmadFragmentBinding> fragments;
  std::vector<QuestVmadAliasBinding> aliases;
};

QuestVmadLayout inspect_quest_vmad(std::span<const std::byte> data);

struct VmadObjectElement {
  RawFormId object;
  std::int16_t alias{0};
};

struct VmadStructMember {
  std::string name;
  std::uint8_t type{0};
  std::uint8_t flags{0};
  std::optional<VmadObjectElement> object;
  std::optional<std::string> text;
  std::optional<std::int32_t> integer;
  std::optional<float> real;
  std::optional<bool> boolean;
};

struct VmadStruct {
  std::vector<VmadStructMember> members;
};

// Invariant: a struct (type 7) holds its members as children, an array (types 11 through 15) holds one element per child with an empty name, and a struct array (type 17) holds one type 7 child per struct.
struct VmadValueNode {
  std::string name;
  std::uint8_t type{0};
  std::uint8_t flags{0};
  std::optional<VmadObjectElement> object;
  std::optional<std::string> text;
  std::optional<std::int32_t> integer;
  std::optional<float> real;
  std::optional<bool> boolean;
  std::vector<VmadValueNode> children;
};

struct VmadProperty {
  std::string name;
  std::uint8_t type{0};
  std::uint8_t flags{0};
  std::optional<RawFormId> object;
  std::optional<std::int16_t> alias;
  std::optional<std::string> text;
  std::optional<std::int32_t> integer;
  std::optional<float> real;
  std::optional<bool> boolean;
  // Leading u32 count of struct and array properties.
  std::optional<std::uint32_t> element_count;
  std::optional<std::vector<VmadObjectElement>> object_elements;
  std::optional<std::vector<std::string>> text_elements;
  std::optional<std::vector<std::int32_t>> integer_elements;
  std::optional<std::vector<float>> real_elements;
  std::optional<std::vector<bool>> boolean_elements;
  // Invariant: struct_elements is engaged only when every member is an object, string, int, float or bool; value_tree is engaged for every decoded struct and struct array property and carries nested arrays and structs.
  std::optional<std::vector<VmadStruct>> struct_elements;
  std::optional<VmadValueNode> value_tree;
  std::size_t offset{0};
  std::size_t value_offset{0};
  std::size_t value_size{0};
};

struct VmadScript {
  std::string name;
  std::uint8_t flags{0};
  std::vector<VmadProperty> properties;
  std::size_t offset{0};
  std::size_t property_count_offset{0};
};

// Invariant: a read that ended at an undecodable property names the script, the top-level property (name and type as stored, not the nested member that failed) and the declared script count, so a caller can tell the scripts before it from the one it cut.
struct VmadReadStop {
  std::size_t script_index{0};
  std::string property;
  std::uint8_t property_type{0};
  std::size_t declared_scripts{0};
};

struct VmadScripts {
  std::int16_t version{0};
  std::int16_t object_format{0};
  std::vector<VmadScript> scripts;
  bool unsupported{false};
  std::optional<VmadReadStop> stopped;
  // Bytes after the script list, e.g. record-specific fragment data.
  std::size_t trailing_bytes{0};
};

// Reads the leading script list of any VMAD; throws fo4::parse_error on truncated or unknown data.
VmadScripts read_vmad_scripts(std::span<const std::byte> data);

struct QuestVmadFragment {
  std::uint16_t stage{0};
  std::uint16_t unknown{0};
  std::int32_t stage_index{0};
  std::uint8_t unknown_byte{0};
  std::string script;
  std::string function;
  std::size_t offset{0};
  std::size_t end{0};
};

struct QuestVmadAliasScripts {
  std::int16_t alias_id{0};
  std::int16_t version{0};
  std::int16_t script_format{0};
  std::vector<VmadScript> scripts;
  std::size_t offset{0};
  std::size_t script_count_offset{0};
  std::size_t end{0};
};

struct QuestVmadExtras {
  std::string script_name;
  std::vector<VmadProperty> properties;
  std::vector<QuestVmadFragment> fragments;
  std::vector<QuestVmadAliasScripts> aliases;
  bool unsupported{false};
  std::string unsupported_reason;
  bool fully_consumed{false};
  std::size_t count_offset{0};
  std::size_t entries_begin{0};
  std::size_t aliases_count_offset{0};
};

QuestVmadExtras read_quest_vmad_extras(std::span<const std::byte> data, std::int16_t object_format);

struct SceneVmadFragment {
  std::uint8_t unknown{0};
  std::string script;
  std::string function;
  std::size_t offset{0};
  std::size_t end{0};
};

struct SceneVmadPhaseFragment {
  std::uint8_t flag{0};
  std::uint32_t index{0};
  std::uint8_t unknown{0};
  std::string script;
  std::string function;
  std::size_t offset{0};
  std::size_t end{0};
};

struct SceneVmadExtras {
  std::int8_t version{3};
  std::uint8_t flags{0};
  VmadScript script;
  std::optional<SceneVmadFragment> on_begin;
  std::optional<SceneVmadFragment> on_end;
  std::vector<SceneVmadPhaseFragment> phases;
  bool unsupported{false};
  std::string unsupported_reason;
  bool fully_consumed{false};
};

// The extras span must begin after the leading script list.
SceneVmadExtras read_scene_vmad_extras(std::span<const std::byte> data,
                                       std::int16_t object_format);

struct InfoVmadFragment {
  std::uint8_t unknown{0};
  std::string script;
  std::string function;
  std::size_t offset{0};
  std::size_t end{0};
};

struct InfoVmadExtras {
  std::int8_t version{3};
  std::uint8_t flags{0};
  VmadScript script;
  std::vector<InfoVmadFragment> fragments;
  bool unsupported{false};
  std::string unsupported_reason;
  bool fully_consumed{false};
};

// The extras span must begin after the leading script list.
InfoVmadExtras read_info_vmad_extras(std::span<const std::byte> data,
                                     std::int16_t object_format);

struct PackVmadFragment {
  std::uint8_t flag{0};
  std::uint8_t unknown{0};
  std::string script;
  std::string function;
  std::size_t offset{0};
  std::size_t end{0};
};

struct PackVmadExtras {
  std::int8_t version{3};
  std::uint8_t flags{0};
  std::string script_name;
  VmadScript script;
  std::vector<PackVmadFragment> fragments;
  bool unsupported{false};
  std::string unsupported_reason;
  bool fully_consumed{false};
};

// The extras span must begin after the leading script list.
PackVmadExtras read_pack_vmad_extras(std::span<const std::byte> data,
                                     std::int16_t object_format);

struct IndexedVmadFragment {
  std::uint32_t index{0};
  std::uint8_t unknown{0};
  std::string script;
  std::string function;
  std::size_t offset{0};
  std::size_t end{0};
};

struct IndexedVmadExtras {
  std::int8_t version{3};
  std::string script_name;
  VmadScript script;
  std::vector<IndexedVmadFragment> fragments;
  bool unsupported{false};
  std::string unsupported_reason;
  bool fully_consumed{false};
};

// The extras span must begin after the leading script list.
IndexedVmadExtras read_perk_vmad_extras(std::span<const std::byte> data,
                                        std::int16_t object_format);
IndexedVmadExtras read_term_vmad_extras(std::span<const std::byte> data,
                                        std::int16_t object_format);

}  // namespace fo4

namespace fo4 {

std::string_view vmad_property_type_name(std::uint8_t type) noexcept;

std::optional<VmadScripts> read_record_vmad_scripts(const Record& record);

std::optional<InfoVmadExtras> read_record_info_vmad_extras(const Record& record);
std::optional<SceneVmadExtras> read_record_scene_vmad_extras(const Record& record);
std::optional<IndexedVmadExtras> read_record_term_vmad_extras(const Record& record);
std::optional<IndexedVmadExtras> read_record_perk_vmad_extras(const Record& record);
std::optional<PackVmadExtras> read_record_pack_vmad_extras(const Record& record);

}  // namespace fo4
