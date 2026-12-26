#pragma once
#include "esm_test_helpers.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/record_constraints.hpp"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>

namespace test_omod_rows_shared {
using fo4::test::esm::words; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes; using fo4::test::esm::zstr;
using Bytes = std::vector<std::byte>;
constexpr auto k_omod = "OMOD";
constexpr auto k_key = "000D01:Patch.esp";
constexpr auto k_keyword_key = "000D02:Patch.esp";
constexpr auto k_static_key = "000D03:Patch.esp";
constexpr std::uint32_t raw_id(std::uint32_t local_id) { return 0x01000000u | local_id; }
constexpr std::size_t k_data_size = 47;
inline Bytes omod_data() {
  ByteWriter out;
  out.u32(1);
  out.u32(0);
  out.u8(1);
  out.u8(0);
  out.u32(1330467393u);
  out.u8(3);
  out.u8(2);
  out.u32(0x00000A10);
  out.u32(1);
  out.u32(0x00000A11);
  out.u32(1);
  out.u32(0x11223344);
  out.u32(0x55667788);
  out.u32(0x00000A12);
  out.u8(0);
  out.u8(1);
  out.u8(0);
  return out.bytes;
}
inline Bytes short_omod_data() {
  ByteWriter out;
  out.u32(0);
  out.u32(0);
  out.u8(0);
  out.u8(0);
  out.u32(0);
  out.u8(0);
  out.u8(0);
  return out.bytes;
}
inline void append_record(ByteWriter& out, std::string_view signature, std::uint32_t form_id, std::string_view editor_id) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, form_id);
  fo4::test::write_subrecord(out, "EDID", zstr(editor_id));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
inline Bytes make_plugin(Bytes data) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm"}, 4, 0x900, 1.0f, 0);
  append_record(out, "KYWD", raw_id(0x0D02), "RadicleKeyword");
  append_record(out, "STAT", raw_id(0x0D03), "RadicleStatic");
  const auto group = fo4::test::begin_group(out, "OMOD", 0);
  const auto record = fo4::test::begin_record(out, "OMOD", 0, raw_id(0x0D01));
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleOmod"));
  fo4::test::write_subrecord(out, "DATA", data);
  fo4::test::write_subrecord(out, "MNAM", words({0x00000A20}));
  fo4::test::write_subrecord(out, "FNAM", words({0x00000A21}));
  fo4::test::write_subrecord(out, "LNAM", u32_bytes(0x00000A22));
  fo4::test::write_subrecord(out, "NAM1", Bytes{std::byte{7}});
  fo4::test::write_subrecord(out, "FLTR", zstr("FilterText"));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
inline Bytes sub_bytes(const fo4::Plugin& plugin, std::string_view subrecord) {
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_key));
  if (record == nullptr) {
    ADD_FAILURE() << k_key;
    return {};
  }
  for (const auto& sub : record->subrecords) { if (sub.signature.to_string() == subrecord) return sub.data; }
  ADD_FAILURE() << subrecord;
  return {};
}
inline Bytes scalar_bytes(const fo4::Plugin& plugin, std::string_view path) {
  const auto field = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string(k_omod), path);
  if (!field.has_value()) {
    ADD_FAILURE() << path;
    return {};
  }
  const auto data = sub_bytes(plugin, field->scalar.subrecord.to_string());
  const auto bytes = fo4::schema::scalar_field_bytes(data, field->scalar);
  return Bytes(bytes.begin(), bytes.end());
}
inline std::optional<fo4::schema::ScalarFieldDescriptor> scalar_field(std::string_view path) {
  return fo4::schema::scalar_field_descriptor(fo4::Signature::from_string(k_omod), path);
}
inline std::uint32_t raw_at(const Bytes& data, std::size_t offset) {
  std::uint32_t value = 0;
  if (offset + 4 > data.size()) {
    ADD_FAILURE() << offset;
    return 0;
  }
  std::memcpy(&value, data.data() + offset, sizeof(value));
  return value;
}
inline std::uint32_t link_raw(const fo4::Plugin& plugin, std::string_view subrecord) {
  const auto record = fo4::FormKey::parse(k_key);
  for (const auto& hit : fo4::collect_form_links(plugin)) { if (hit.record == record && hit.subrecord.to_string() == subrecord) return hit.raw.value(); }
  ADD_FAILURE() << subrecord;
  return 0;
}
struct ScalarRow {
  std::string_view path;
  std::string_view subrecord;
  std::size_t offset;
  fo4::schema::ScalarStorage storage;
  std::size_t minimum_payload_size;
};
constexpr auto u8 = fo4::schema::ScalarStorage::u8;
constexpr auto u32 = fo4::schema::ScalarStorage::u32;
constexpr ScalarRow k_scalar_rows[] = {
    {"OMOD\\IncludeCount", "DATA", 0, u32, 20}, {"OMOD\\PropertyCount", "DATA", 4, u32, 20}, {"OMOD\\UnknownBool1", "DATA", 8, u8, 20},
    {"OMOD\\UnknownBool2", "DATA", 9, u8, 20}, {"OMOD\\FormType", "DATA", 10, u32, 20}, {"OMOD\\MaxRank", "DATA", 14, u8, 20},
    {"OMOD\\LevelTierScaledOffset", "DATA", 15, u8, 20}, };
inline Bytes property_row(std::uint8_t value_type, std::uint8_t function_type, std::uint16_t property, std::uint32_t value1, std::uint32_t value2, float step) {
  ByteWriter out;
  out.u8(value_type);
  out.u8(0);
  out.u8(0);
  out.u8(0);
  out.u8(function_type);
  out.u8(0);
  out.u8(0);
  out.u8(0);
  out.u16(property);
  out.u16(0);
  out.u32(value1);
  out.u32(value2);
  out.f32(step);
  return out.bytes;
}
inline Bytes omod_data_with_property(std::uint8_t value_type, std::uint32_t value1) {
  ByteWriter out;
  out.u32(1);
  out.u32(1);
  out.u8(1);
  out.u8(0);
  out.u32(1330467393u);
  out.u8(3);
  out.u8(2);
  out.u32(0x00000A10);
  out.u32(1);
  out.u32(0x00000A11);
  out.u32(1);
  out.u32(0x11223344);
  out.u32(0x55667788);
  out.u32(0x00000A12);
  out.u8(0);
  out.u8(1);
  out.u8(0);
  const auto row = property_row(value_type, 1, 0x0142, value1, 0x40000000, 0.5f);
  out.raw(row);
  return out.bytes;
}
inline const fo4::Record* omod_record(const fo4::Plugin& plugin) { return fo4::find_record(plugin, fo4::FormKey::parse(k_key)); }
// Constraint: the OBTS header is 16 bytes, then one keyword, the 2-byte rank trailer, one 7-byte include row
// and one 24-byte property row, so a stored count that disagrees with the payload length must be detectable here.
inline Bytes obts_payload() {
  ByteWriter out;
  out.u32(1);
  out.u32(1);
  out.u8(1);
  out.u8(0);
  out.u8(2);
  out.u8(0);
  out.u16(3);
  out.u8(4);
  out.u8(1);
  out.u32(0x00000A30);
  out.u8(7);
  out.u8(3);
  out.u32(0x00000A31);
  out.u8(5);
  out.u8(1);
  out.u8(0);
  out.raw(property_row(4, 1, 0x0142, 0x00000A33, 0x40000000, 0.5f));
  return out.bytes;
}
inline Bytes from_u8(std::initializer_list<std::uint8_t> values) {
  Bytes out;
  for (const auto value : values) out.push_back(static_cast<std::byte>(value));
  return out;
}
// Constraint: these are the stored bytes of one Fallout4.esm ARMO OBTS (0023CAA4, the 53-byte template), copied verbatim.
inline Bytes vanilla_armo_obts() {
  return from_u8({0x01, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF,
                  0x00, 0x01, 0x43, 0xDE, 0x20, 0x00, 0x00, 0x00, 0x3F, 0xDE, 0x20, 0x00, 0x00, 0x00,
                  0x01, 0x04, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00, 0x0D, 0x00, 0x00, 0x00, 0xA3,
                  0xCA, 0x23, 0x00, 0xB9, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00});
}
// Constraint: these are the stored bytes of one Fallout4.esm WEAP OBTS (0024A3A9), copied verbatim; its rank trailer is 17 00.
inline Bytes vanilla_weap_obts() {
  return from_u8({0x05, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF,
                  0x01, 0x00, 0x17, 0x00, 0xED, 0xEC, 0x12, 0x00, 0x00, 0x00, 0x01, 0x3D, 0x98, 0x09,
                  0x00, 0x00, 0x00, 0x01, 0x36, 0x98, 0x09, 0x00, 0x00, 0x00, 0x01, 0xFA, 0x77, 0x18,
                  0x00, 0x00, 0x00, 0x01, 0x1D, 0xF2, 0x04, 0x00, 0x00, 0x00, 0x01});
}
inline Bytes make_object_template_plugin(Bytes obts) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm"}, 4, 0x900, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "FURN", 0);
  const auto record = fo4::test::begin_record(out, "FURN", 0, raw_id(0x0D01));
  fo4::test::write_subrecord(out, "EDID", zstr("RadicleFurniture"));
  fo4::test::write_subrecord(out, "OBTS", std::move(obts));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
constexpr const char* k_object_template_leaves[] = {
    "LevelMin", "LevelMax", "ParentCombinationIndex", "Keyword", "MinLevelForRanks",
    "AltLevelsPerTier", "IncludeMod", "IncludeAttachPointIndex", "IncludeOptional",
    "IncludeDontUseAll", "PropertyValueType", "PropertyFunctionType", "PropertyProperty", "PropertyValue1", "PropertyValue2", "PropertyStep"};
inline fo4::schema::ScalarFieldDescriptor furn_field(std::string_view leaf) {
  const auto field = fo4::schema::scalar_field_descriptor("FURN\\ObjectTemplate" + std::string(leaf));
  if (!field) throw std::invalid_argument("unknown row FURN\\ObjectTemplate" + std::string(leaf));
  return *field;
}
inline std::optional<std::string> furn_row(const fo4::Plugin& plugin, std::string_view leaf, std::size_t index = 0) {
  return fo4::record_scalar_text(plugin, *omod_record(plugin), furn_field(leaf), index);
}
inline std::size_t furn_row_count(const fo4::Plugin& plugin, std::string_view leaf) {
  return fo4::record_field_count(plugin, fo4::FormKey::parse(k_key), furn_field(leaf)).value_or(~std::size_t{0});
}
inline std::size_t rewrite_object_template_rows(fo4::Plugin& plugin) {
  std::size_t rows = 0;
  for (const auto* leaf : k_object_template_leaves) {
    const auto field = furn_field(leaf);
    const auto count = furn_row_count(plugin, leaf);
    for (std::size_t index = 0; index < count; ++index) {
      const auto text = fo4::record_scalar_text(plugin, *omod_record(plugin), field, index);
      if (!text) {
        ADD_FAILURE() << leaf << " " << index;
        continue;
      }
      const auto status = fo4::set_record_scalar(plugin, fo4::FormKey::parse(k_key), field, index, *text);
      EXPECT_TRUE(status == fo4::ScalarMutationStatus::updated || status == fo4::ScalarMutationStatus::unchanged) << leaf;
      ++rows;
    }
  }
  return rows;
}
// Constraint: detects an object-template row rewrite that zeroes the Unused bytes (1-3, 5-7, 10-11) of a property row.
// Constraint: detects a row address that lands the keyword, include or property words on the wrong bytes of a stored template.
// Constraint: detects a row writer that changes a byte of a stored vanilla ARMO or WEAP template when a row is written back unchanged.
// Constraint: detects rows that accept a payload whose stored counts disagree with its length and read another section's bytes.
// Constraint: the managed tests load this emitted Omod.esp from disk, so its bytes must decode through the same reader path the row tests use.
struct OmodInclude {
  std::uint32_t mod{0x00000A12};
  std::uint8_t minimum_level{5};
  std::uint8_t optional{1};
  std::uint8_t dont_use_all{0};
};
struct OmodPropertyRow {
  std::uint8_t value_type{0};
  std::uint8_t function_type{0};
  std::uint16_t property{0};
  std::uint32_t value1{0};
  std::uint32_t value2{0};
  float step{0.0f};
};
struct OmodSpec {
  std::vector<std::uint32_t> slots{0x00000A11};
  std::vector<std::pair<std::uint32_t, std::uint32_t>> items{{0x11223344, 0x55667788}};
  std::vector<OmodInclude> includes{OmodInclude{}};
  std::vector<OmodPropertyRow> properties{{1, 2, 0x0102, 0x3F800000u, 7, 0.5f}, {4, 0, 0x0031, 0x00000A13, 77, -2.0f}};
};
inline Bytes omod_payload(const OmodSpec& spec) {
  ByteWriter out;
  out.u32(static_cast<std::uint32_t>(spec.includes.size()));
  out.u32(static_cast<std::uint32_t>(spec.properties.size()));
  out.u8(1);
  out.u8(0);
  out.u32(1330467393u);
  out.u8(3);
  out.u8(2);
  out.u32(0x00000A10);
  out.u32(static_cast<std::uint32_t>(spec.slots.size()));
  for (const auto slot : spec.slots) out.u32(slot);
  out.u32(static_cast<std::uint32_t>(spec.items.size()));
  for (const auto& item : spec.items) {
    out.u32(item.first);
    out.u32(item.second);
  }
  for (const auto& include : spec.includes) {
    out.u32(include.mod);
    out.u8(include.minimum_level);
    out.u8(include.optional);
    out.u8(include.dont_use_all);
  }
  for (const auto& property : spec.properties) {
    out.u8(property.value_type);
    for (int i = 0; i < 3; ++i) out.u8(0xAB);
    out.u8(property.function_type);
    for (int i = 0; i < 3; ++i) out.u8(0xAB);
    out.u16(property.property);
    out.u8(0xAB);
    out.u8(0xAB);
    out.u32(property.value1);
    out.u32(property.value2);
    out.f32(property.step);
  }
  return out.bytes;
}
inline std::optional<std::string> row_text(const fo4::Plugin& plugin, std::string_view path, std::size_t index) {
  const auto field = scalar_field(path);
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(k_key));
  if (!field.has_value() || record == nullptr) {
    ADD_FAILURE() << path;
    return std::nullopt;
  }
  return fo4::record_scalar_text(plugin, *record, *field, index);
}
inline std::size_t row_count(const fo4::Plugin& plugin, std::string_view path) {
  const auto field = scalar_field(path);
  if (!field.has_value()) {
    ADD_FAILURE() << path;
    return 0;
  }
  return fo4::record_field_count(plugin, fo4::FormKey::parse(k_key), *field).value_or(~std::size_t{0});
}
inline fo4::ScalarMutationStatus set_row(fo4::Plugin& plugin, std::string_view path, std::size_t index, std::string_view value) {
  const auto field = scalar_field(path);
  if (!field.has_value()) {
    ADD_FAILURE() << path;
    return fo4::ScalarMutationStatus::subrecord_missing;
  }
  return fo4::set_record_scalar(plugin, fo4::FormKey::parse(k_key), *field, index, value);
}
// Constraint: detects a run walker that skips the inline-counted slot and item sections wrongly, which moves every include and property row.
// Constraint: detects a row write that rebuilds a property row (zeroing its 0xAB Unused bytes) or moves the slot, item or FormID words.
// Constraint: detects an out-of-range or invalid include or property row write that mutates the record or reports success instead of refusing.
// Constraint: detects a run walker that accepts sections not ending at the payload end (trailing byte, inflated slot or property count, cut row).
// Constraint: detects a counted-section failure that hides the fixed-offset Attach Point of a malformed DATA.
// Constraint: detects a run row that reads a DATA stub shorter than the 20-byte header as holding no rows.
// Constraint: detects an own-count inline run that starts the slot rows at the wrong byte or moves the include and property rows when the slot count changes.
// Constraint: detects an own-count inline run that accepts a miscounted or short DATA payload as holding slot rows.
// Constraint: detects a property reader that goes through text and so rejects or rewrites a stored non-finite step.
}  // namespace test_omod_rows_shared
