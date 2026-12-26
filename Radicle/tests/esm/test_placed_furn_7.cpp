#include "esm_test_helpers.hpp"
#include "esm_cell_world_fixture.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_env.h"
#include "fo4/environment/environment.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/forms/placed_reference_batch.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/plugin/semantic_fields.hpp"
#include <filesystem>
#include <fstream>

namespace sec_test_linked_reference_rows {
using fo4::test::esm::words; using fo4::test::esm::label_of; using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter;
namespace {
constexpr std::uint32_t k_achr_id = 0x810u;
constexpr std::uint32_t k_refr_id = 0x811u;
constexpr std::uint32_t k_quest_id = 0x820u;
constexpr std::uint32_t k_pairs_id = 0x821u;
void write_placed(ByteWriter& out, std::string_view signature, std::uint32_t local, const Bytes& odd_link) {
  const auto at = fo4::test::begin_record(out, signature, 0, 0x01000000u | local);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Placed\0", 7});
  fo4::test::write_subrecord(out, "XLKR", words({0x00000A50u, 0x00000A51u}));
  fo4::test::write_subrecord(out, "XLKR", odd_link);
  fo4::test::write_subrecord(out, "XLKR", words({0x00000A53u, 0x00000A54u}));
  fo4::test::end_record(out, at);
}
void write_alias(ByteWriter& out, std::string_view start, std::uint32_t id, std::string_view name,
                 std::initializer_list<std::pair<std::string_view, std::uint32_t>> extra) {
  fo4::test::write_subrecord(out, start, words({id}));
  fo4::test::write_subrecord(out, "ALID", name);
  fo4::test::write_subrecord(out, "FNAM", words({0}));
  for (const auto& [signature, value] : extra) fo4::test::write_subrecord(out, signature, words({value}));
  fo4::test::write_subrecord(out, "ALED", Bytes{});
}
Bytes make_plugin(const Bytes& odd_link) {
  ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, {"Fallout4.esm"});
  const auto cell_group = fo4::test::begin_group(out, "CELL", 0);
  const auto cell = fo4::test::begin_record(out, "CELL", 0, 0x01000000u | 0x800u);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Garden\0", 7});
  fo4::test::end_record(out, cell);
  const auto label = label_of(0x01000000u | 0x800u);
  const auto children = fo4::test::begin_group(out, label, 6);
  const auto persistent = fo4::test::begin_group(out, label, 8);
  write_placed(out, "ACHR", k_achr_id, odd_link);
  write_placed(out, "REFR", k_refr_id, odd_link);
  fo4::test::end_group(out, persistent);
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, cell_group);
  const auto quest_group = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x01000000u | k_quest_id);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"AliasQuest\0", 11});
  fo4::test::write_subrecord(out, "ANAM", words({3}));
  write_alias(out, "ALST", 0, std::string_view{"One\0", 4}, {{"ALFR", 0x00000A70u}, {"ALDN", 0x00000A71u}});
  write_alias(out, "ALLS", 1, std::string_view{"Two\0", 4}, {});
  write_alias(out, "ALST", 2, std::string_view{"Three\0", 6}, {});
  fo4::test::end_record(out, quest);
  const auto pairs = fo4::test::begin_record(out, "QUST", 0, 0x01000000u | k_pairs_id);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"PairsQuest\0", 11});
  fo4::test::write_subrecord(out, "ANAM", words({5}));
  write_alias(out, "ALST", 0, std::string_view{"DisplayOnly\0", 12}, {{"ALFI", 0u}, {"ALDN", 0x00000B01u}});
  write_alias(out, "ALST", 1, std::string_view{"ForcedOnly\0", 11}, {{"ALFI", 0u}, {"ALFR", 0x00000B10u}});
  write_alias(out, "ALST", 2, std::string_view{"Both\0", 5}, {{"ALFI", 0u}, {"ALFR", 0x00000B20u}, {"ALFA", 0u}, {"ALDN", 0x00000B21u}});
  write_alias(out, "ALLS", 3, std::string_view{"Neither\0", 8}, {});
  fo4::test::write_subrecord(out, "ALCS", words({4}));
  fo4::test::write_subrecord(out, "ALMI", Bytes{std::byte{1}});
  write_alias(out, "ALST", 4, std::string_view{"Grouped\0", 8}, {});
  fo4::test::end_record(out, pairs);
  fo4::test::end_group(out, quest_group);
  return out.bytes;
}
fo4::FormKey patch_key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Patch.esp"), fo4::LocalFormId{local}};
}
std::string master_key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Fallout4.esm"), fo4::LocalFormId{local}}.to_string();
}
struct Read {
  fo4::FieldStatus status;
  std::string text;
};
Read read_row(const fo4::Plugin& plugin, std::uint32_t id, std::string_view path, std::size_t index) {
  const auto* record = fo4::find_record(plugin, patch_key(id));
  if (record == nullptr) throw std::runtime_error("missing record");
  Read out{fo4::FieldStatus::unknown_path, {}};
  out.status = fo4::read_record_field(plugin, *record, path, index, out.text);
  return out;
}
std::vector<std::size_t> xlkr_sizes(const fo4::Plugin& plugin, std::uint32_t id) {
  std::vector<std::size_t> out;
  for (const auto& sub : fo4::find_record(plugin, patch_key(id))->subrecords) {
    if (sub.signature == fo4::Signature::from_string("XLKR")) out.push_back(sub.data.size());
  }
  return out;
}
struct PlacedRows {
  const char* signature;
  std::uint32_t id;
  const char* keyword;
  const char* reference;
};
constexpr PlacedRows k_placed[] = {
    {"ACHR", k_achr_id, "ACHR\\LinkedReferenceKeyword", "ACHR\\LinkedReference"}, {"REFR", k_refr_id, "REFR\\LinkedKeyword", "REFR\\LinkedReference"}, };
TEST(LinkedReferenceRows, ReferenceRowAdmitsTheFourByteEntryAndKeepsTheSizeOrder) {
  for (const auto& rows : k_placed) {
    SCOPED_TRACE(rows.reference);
    const auto signature = fo4::Signature::from_string(rows.signature);
    const auto reference = fo4::schema::formlink_field_descriptor(signature, rows.reference);
    ASSERT_TRUE(reference.has_value());
    EXPECT_EQ(reference->offset, 4u);
    EXPECT_EQ(reference->payload_sizes[0], 8u);
    EXPECT_EQ(reference->payload_sizes[1], 4u);
  }
}
TEST(LinkedReferenceRows, MixedEntrySizesKeepKeywordAndReferenceIndexesPaired) {
  const auto plugin = fo4::read_plugin(make_plugin(words({0x00000A52u})), "Patch.esp");
  for (const auto& rows : k_placed) {
    SCOPED_TRACE(rows.signature);
    ASSERT_EQ(xlkr_sizes(plugin, rows.id), (std::vector<std::size_t>{8, 4, 8}));
    EXPECT_EQ(fo4::record_field_count(plugin, patch_key(rows.id), rows.keyword), 3u);
    EXPECT_EQ(fo4::record_field_count(plugin, patch_key(rows.id), rows.reference), 3u);
    const auto keyword = std::vector<std::string>{master_key(0xA50), master_key(0xA52), master_key(0xA53)};
    const auto reference = std::vector<std::string>{master_key(0xA51), "", master_key(0xA54)};
    for (std::size_t index = 0; index < 3; ++index) {
      SCOPED_TRACE(index);
      const auto keyword_read = read_row(plugin, rows.id, rows.keyword, index);
      EXPECT_EQ(keyword_read.status, fo4::FieldStatus::ok);
      EXPECT_EQ(keyword_read.text, keyword[index]);
      const auto reference_read = read_row(plugin, rows.id, rows.reference, index);
      EXPECT_EQ(reference_read.status, fo4::FieldStatus::ok);
      EXPECT_EQ(reference_read.text, reference[index]);
    }
    EXPECT_EQ(read_row(plugin, rows.id, rows.keyword, 3).status, fo4::FieldStatus::occurrence_missing);
    EXPECT_EQ(read_row(plugin, rows.id, rows.reference, 3).status, fo4::FieldStatus::occurrence_missing);
  }
}
TEST(LinkedReferenceRows, ShortEntryRefusesAReferenceWriteAndTakesAKeywordWriteInPlace) {
  auto plugin = fo4::read_plugin(make_plugin(words({0x00000A52u})), "Patch.esp");
  for (const auto& rows : k_placed) {
    SCOPED_TRACE(rows.signature);
    const auto signature = fo4::Signature::from_string(rows.signature);
    const auto keyword = fo4::schema::formlink_field_descriptor(signature, rows.keyword);
    const auto reference = fo4::schema::formlink_field_descriptor(signature, rows.reference);
    ASSERT_TRUE(keyword.has_value());
    ASSERT_TRUE(reference.has_value());
    EXPECT_THROW(fo4::set_record_formlink_field(plugin, patch_key(rows.id), *reference, 1, fo4::FormKey::parse("00000A99:Fallout4.esm")),
                 fo4::schema::FormLinkFieldError);
    EXPECT_EQ(fo4::set_record_formlink_field(plugin, patch_key(rows.id), *keyword, 1, fo4::FormKey::parse("00000A99:Fallout4.esm")),
              fo4::FormLinkFieldMutationStatus::updated);
    EXPECT_EQ(xlkr_sizes(plugin, rows.id), (std::vector<std::size_t>{8, 4, 8}));
    EXPECT_EQ(read_row(plugin, rows.id, rows.keyword, 1).text, master_key(0xA99));
    EXPECT_EQ(read_row(plugin, rows.id, rows.reference, 1).text, "");
  }
}
TEST(LinkedReferenceRows, SemanticCellsEmitAnEmptyLinkForAShortXlkrEntry) {
  const auto plugin = fo4::read_plugin(make_plugin(words({0x00000A52u})), "Patch.esp");
  for (const auto& rows : k_placed) {
    SCOPED_TRACE(rows.signature);
    const auto* record = fo4::find_record(plugin, patch_key(rows.id));
    ASSERT_NE(record, nullptr);
    const auto cells = fo4::semantic_field_cells(plugin, *record);
    ASSERT_TRUE(cells.has_value());
    const auto cell = [&](const std::string& path) -> const fo4::SemanticFieldCell* {
      const auto found = std::find_if(cells->begin(), cells->end(), [&](const auto& candidate) { return candidate.path == path; });
      return found == cells->end() ? nullptr : &*found;
    };
    const auto* paired = cell(std::string(rows.reference) + "[0]");
    const auto* short_entry = cell(std::string(rows.reference) + "[1]");
    const auto* keyword = cell(std::string(rows.keyword) + "[1]");
    ASSERT_NE(paired, nullptr);
    ASSERT_NE(short_entry, nullptr);
    ASSERT_NE(keyword, nullptr);
    EXPECT_TRUE(paired->available);
    EXPECT_EQ(paired->value, master_key(0xA51));
    EXPECT_TRUE(short_entry->available);
    EXPECT_EQ(short_entry->value, fo4::FormKey{}.to_string());
    EXPECT_TRUE(keyword->available);
    EXPECT_EQ(keyword->value, master_key(0xA52));
  }
}
TEST(LinkedReferenceRows, AliasEndRefusesANonEmptyWrite) {
  auto plugin = fo4::read_plugin(make_plugin(words({0x00000A52u})), "Patch.esp");
  const auto end = fo4::schema::scalar_field_descriptor(fo4::Signature::from_string("QUST"), "QUST\\AliasEnd");
  ASSERT_TRUE(end.has_value());
  EXPECT_THROW(fo4::set_record_scalar(plugin, patch_key(k_quest_id), *end, 0, "00"), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::set_record_scalar(plugin, patch_key(k_quest_id), *end, 0, ""), fo4::ScalarMutationStatus::unchanged);
}
TEST(LinkedReferenceRows, AnUnsupportedEntrySizeStillRefusesTheReferenceRow) {
  const auto plugin = fo4::read_plugin(make_plugin(Bytes(6, std::byte{0})), "Patch.esp");
  for (const auto& rows : k_placed) {
    SCOPED_TRACE(rows.signature);
    EXPECT_THROW(read_row(plugin, rows.id, rows.reference, 0), fo4::schema::FormLinkFieldError);
  }
}
TEST(LinkedReferenceRows, QuestAliasRowsReadTheForcedReferenceDisplayNameAndEndMarker) {
  const auto plugin = fo4::read_plugin(make_plugin(words({0x00000A52u})), "Patch.esp");
  const auto forced = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("QUST"), "QUST\\AliasForcedReference");
  const auto display = fo4::schema::formlink_field_descriptor(fo4::Signature::from_string("QUST"), "QUST\\AliasDisplayName");
  ASSERT_TRUE(forced.has_value());
  ASSERT_TRUE(display.has_value());
  EXPECT_EQ(forced->subrecord, fo4::Signature::from_string("ALFR"));
  EXPECT_TRUE(forced->address.repeated);
  EXPECT_FALSE(forced->nullable);
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(*forced, fo4::Signature::from_string("REFR")));
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(*forced, fo4::Signature::from_string("PLYR")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(*forced, fo4::Signature::from_string("PBEA")));
  EXPECT_EQ(display->subrecord, fo4::Signature::from_string("ALDN"));
  EXPECT_TRUE(fo4::schema::formlink_field_target_allowed(*display, fo4::Signature::from_string("MESG")));
  EXPECT_FALSE(fo4::schema::formlink_field_target_allowed(*display, fo4::Signature::from_string("KYWD")));
  EXPECT_EQ(fo4::record_field_count(plugin, patch_key(k_quest_id), "QUST\\AliasForcedReference"), 1u);
  EXPECT_EQ(fo4::record_field_count(plugin, patch_key(k_quest_id), "QUST\\AliasDisplayName"), 1u);
  EXPECT_EQ(fo4::record_field_count(plugin, patch_key(k_quest_id), "QUST\\AliasEnd"), 3u);
  const auto forced_read = read_row(plugin, k_quest_id, "QUST\\AliasForcedReference", 0);
  EXPECT_EQ(forced_read.status, fo4::FieldStatus::ok);
  EXPECT_EQ(forced_read.text, master_key(0xA70));
  const auto display_read = read_row(plugin, k_quest_id, "QUST\\AliasDisplayName", 0);
  EXPECT_EQ(display_read.status, fo4::FieldStatus::ok);
  EXPECT_EQ(display_read.text, master_key(0xA71));
  EXPECT_EQ(read_row(plugin, k_quest_id, "QUST\\AliasForcedReference", 1).status, fo4::FieldStatus::occurrence_missing);
  for (std::size_t index = 0; index < 3; ++index) {
    const auto end = read_row(plugin, k_quest_id, "QUST\\AliasEnd", index);
    EXPECT_EQ(end.status, fo4::FieldStatus::ok);
    EXPECT_EQ(end.text, "");
  }
  EXPECT_EQ(read_row(plugin, k_quest_id, "QUST\\AliasEnd", 3).status, fo4::FieldStatus::occurrence_missing);
}
std::size_t list_size_of(const fo4::Plugin& plugin, std::uint32_t id, std::string_view path) {
  std::size_t size = 0;
  if (fo4::record_list_size(plugin, patch_key(id), path, size) != fo4::FieldStatus::ok) { throw std::runtime_error("list size refused"); }
  return size;
}
fo4::FieldStatus list_size_status(const fo4::Plugin& plugin, std::uint32_t id, std::string_view path) {
  std::size_t size = 0;
  return fo4::record_list_size(plugin, patch_key(id), path, size);
}
struct AliasPair {
  std::string forced;
  std::string display;
};
std::vector<AliasPair> alias_pairs(const fo4::Plugin& plugin, std::uint32_t id) {
  std::vector<AliasPair> out;
  std::size_t forced_at = 0;
  std::size_t display_at = 0;
  const auto aliases = list_size_of(plugin, id, "QUST\\Aliases");
  for (std::size_t alias = 0; alias < aliases; ++alias) {
    const auto scope = "QUST\\Aliases[" + std::to_string(alias) + "]\\";
    AliasPair pair;
    if (list_size_of(plugin, id, scope + "AliasForcedReferences") != 0) { pair.forced = read_row(plugin, id, "QUST\\AliasForcedReference", forced_at++).text; }
    if (list_size_of(plugin, id, scope + "AliasDisplayNames") != 0) { pair.display = read_row(plugin, id, "QUST\\AliasDisplayName", display_at++).text; }
    out.push_back(std::move(pair));
  }
  return out;
}
// Constraint: detects an alias reader that pairs the flat ALFR and ALDN rows by index, which gives an alias the forced reference or display name of a neighbouring alias as soon as one alias has only one of them, and scoped per-alias counts that count a collection alias or lose an alias.
TEST(LinkedReferenceRows, PerAliasRowsKeepForcedReferenceAndDisplayNamePairedWhenOneIsMissing) {
  const auto plugin = fo4::read_plugin(make_plugin(words({0x00000A52u})), "Patch.esp");
  EXPECT_EQ(list_size_of(plugin, k_pairs_id, "QUST\\Aliases"), 4u);
  EXPECT_EQ(fo4::record_field_count(plugin, patch_key(k_pairs_id), "QUST\\AliasEnd"), 5u);
  EXPECT_EQ(fo4::record_field_count(plugin, patch_key(k_pairs_id), "QUST\\AliasForcedReference"), 2u);
  EXPECT_EQ(fo4::record_field_count(plugin, patch_key(k_pairs_id), "QUST\\AliasDisplayName"), 2u);
  EXPECT_EQ(read_row(plugin, k_pairs_id, "QUST\\AliasForcedReference", 0).text, master_key(0xB10));
  EXPECT_EQ(read_row(plugin, k_pairs_id, "QUST\\AliasDisplayName", 0).text, master_key(0xB01));
  const auto pairs = alias_pairs(plugin, k_pairs_id);
  ASSERT_EQ(pairs.size(), 4u);
  EXPECT_EQ(pairs[0].forced, "");
  EXPECT_EQ(pairs[0].display, master_key(0xB01));
  EXPECT_EQ(pairs[1].forced, master_key(0xB10));
  EXPECT_EQ(pairs[1].display, "");
  EXPECT_EQ(pairs[2].forced, master_key(0xB20));
  EXPECT_EQ(pairs[2].display, master_key(0xB21));
  EXPECT_EQ(pairs[3].forced, "");
  EXPECT_EQ(pairs[3].display, "");
  EXPECT_EQ(read_row(plugin, k_pairs_id, "QUST\\Aliases[1]\\AliasForcedReferences", 0).text, "100b0000");
  EXPECT_EQ(read_row(plugin, k_pairs_id, "QUST\\Aliases[2]\\AliasForcedReferences", 0).text, "200b0000");
  EXPECT_EQ(read_row(plugin, k_pairs_id, "QUST\\Aliases[2]\\AliasDisplayNames", 0).text, "210b0000");
  EXPECT_EQ(read_row(plugin, k_pairs_id, "QUST\\Aliases[0]\\AliasForcedReferences", 0).status, fo4::FieldStatus::occurrence_missing);
  EXPECT_EQ(read_row(plugin, k_pairs_id, "QUST\\Aliases[2]\\AliasForcedReferences", 1).status, fo4::FieldStatus::index_out_of_range);
  EXPECT_EQ(list_size_status(plugin, k_pairs_id, "QUST\\Aliases[4]\\AliasForcedReferences"), fo4::FieldStatus::index_out_of_range);
  EXPECT_EQ(list_size_status(plugin, k_pairs_id, "QUST\\Stages[0]\\AliasForcedReferences"), fo4::FieldStatus::unknown_path);
}
// Constraint: detects an insert into an alias that has no ALFR or ALDN writing the new subrecord after the alias ALED, outside the alias, or an unscoped append that lands at the record end, which the strict alias decode then refuses.
TEST(LinkedReferenceRows, EmptyPerAliasChildRefusesAnInsertThatWouldLandPastAliasEnd) {
  auto plugin = fo4::read_plugin(make_plugin(words({0x00000A52u})), "Patch.esp");
  const auto signatures = [&] {
    std::vector<std::string> out;
    for (const auto& sub : fo4::find_record(plugin, patch_key(k_pairs_id))->subrecords) { out.push_back(sub.signature.to_string()); }
    return out;
  };
  const auto before = signatures();
  EXPECT_THROW(fo4::insert_record_list_element(plugin, patch_key(k_pairs_id), "QUST\\Aliases[0]\\AliasForcedReferences", 0, nullptr),
               fo4::schema::SubrecordGroupError);
  EXPECT_THROW(fo4::insert_record_list_element(plugin, patch_key(k_pairs_id), "QUST\\Aliases[3]\\AliasDisplayNames", 0, nullptr),
               fo4::schema::SubrecordGroupError);
  EXPECT_THROW(fo4::insert_record_list_element(plugin, patch_key(k_pairs_id), "QUST\\AliasForcedReferences", 2, nullptr), fo4::schema::SubrecordGroupError);
  EXPECT_EQ(signatures(), before);
}
}  // namespace
}  // namespace sec_test_linked_reference_rows

namespace sec_test_placed_reference_move_exterior {
namespace {
constexpr std::int32_t k_persistent_bucket = static_cast<std::int32_t>(fo4::GroupType::cell_persistent_children);
constexpr std::int32_t k_temporary_bucket = static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children);
constexpr std::int32_t k_visible_distant_bucket = static_cast<std::int32_t>(fo4::GroupType::cell_visible_distant_children);
std::size_t begin_group_raw(fo4::test::ByteWriter& out, std::uint32_t label, fo4::GroupType type) {
  const auto offset = out.size();
  out.sig("GRUP");
  out.u32(0);
  out.u32(label);
  out.i32(static_cast<std::int32_t>(type));
  out.u16(0);
  out.u16(0);
  out.u16(0);
  out.u16(0);
  return offset;
}
void end_group_raw(fo4::test::ByteWriter& out, std::size_t offset) { out.patch_u32(offset + 4, static_cast<std::uint32_t>(out.size() - offset)); }
void write_header(fo4::test::ByteWriter& out) {
  fo4::test::esm::write_tes4(out, {}, 2, 0x900, 1.0f, 0, 131);
}
void write_worldspace(fo4::test::ByteWriter& out) {
  const auto wrld = fo4::test::begin_record(out, "WRLD", 0, 0x00000800, 131);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"TestWorld\0", 10});
  fo4::test::end_record(out, wrld);
}
void write_exterior_cell(fo4::test::ByteWriter& out, std::uint32_t flags, std::uint32_t form_id, bool grid) {
  const auto cell = fo4::test::begin_record(out, "CELL", flags, form_id, 131);
  fo4::test::ByteWriter cell_flags;
  cell_flags.u16(0x0002);
  fo4::test::write_subrecord(out, "DATA", cell_flags.bytes);
  if (grid) {
    fo4::test::ByteWriter xclc;
    xclc.i32(1);
    xclc.i32(0);
    xclc.u32(0);
    fo4::test::write_subrecord(out, "XCLC", xclc.bytes);
  }
  fo4::test::end_record(out, cell);
}
void write_reference(fo4::test::ByteWriter& out, std::uint32_t flags, std::uint32_t form_id) {
  const auto ref = fo4::test::begin_record(out, "REFR", flags, form_id, 131);
  fo4::test::ByteWriter name;
  name.u32(0x00000900u);
  fo4::test::write_subrecord(out, "NAME", name.bytes);
  fo4::test::ByteWriter transform;
  for (int i = 0; i < 6; ++i) transform.f32(10.0f + static_cast<float>(i));
  fo4::test::write_subrecord(out, "DATA", transform.bytes);
  fo4::test::end_record(out, ref);
}
struct ExteriorShape {
  fo4::GroupType bucket{fo4::GroupType::cell_temporary_children};
  fo4::GroupType children{fo4::GroupType::cell_children};
  fo4::GroupType owner{fo4::GroupType::exterior_cell_subblock};
  std::uint32_t reference_flags{0};
  bool cell_record{true};
  bool bucket_group{true};
  bool worldspace_record{true};
};
std::vector<std::byte> exterior_plugin(const ExteriorShape& shape) {
  fo4::test::ByteWriter out;
  write_header(out);
  const auto wrld_group = fo4::test::begin_group(out, "WRLD", 0);
  if (shape.worldspace_record) write_worldspace(out);
  const auto world_children = begin_group_raw(out, 0x00000800u, fo4::GroupType::world_children);
  const bool in_block = shape.owner == fo4::GroupType::exterior_cell_subblock;
  const auto block = in_block ? begin_group_raw(out, 0u, fo4::GroupType::exterior_cell_block) : std::size_t{0};
  const auto owner = begin_group_raw(out, 0u, shape.owner);
  if (shape.cell_record) write_exterior_cell(out, 0u, 0x00000901u, true);
  const auto children = begin_group_raw(out, 0x00000901u, shape.children);
  if (shape.bucket_group) {
    const auto bucket = begin_group_raw(out, 0x00000901u, shape.bucket);
    write_reference(out, shape.reference_flags, 0x00000902u);
    end_group_raw(out, bucket);
  } else { write_reference(out, shape.reference_flags, 0x00000902u); }
  end_group_raw(out, children);
  end_group_raw(out, owner);
  if (in_block) end_group_raw(out, block);
  end_group_raw(out, world_children);
  fo4::test::end_group(out, wrld_group);
  return out.bytes;
}
std::vector<std::byte> persistent_cell_with_grid_reference_plugin() {
  fo4::test::ByteWriter out;
  write_header(out);
  const auto wrld_group = fo4::test::begin_group(out, "WRLD", 0);
  write_worldspace(out);
  const auto world_children = begin_group_raw(out, 0x00000800u, fo4::GroupType::world_children);
  write_exterior_cell(out, 0x00000400u, 0x00000901u, false);
  const auto block = begin_group_raw(out, 0u, fo4::GroupType::exterior_cell_block);
  const auto subblock = begin_group_raw(out, 0u, fo4::GroupType::exterior_cell_subblock);
  write_exterior_cell(out, 0u, 0x00000902u, true);
  const auto children = begin_group_raw(out, 0x00000902u, fo4::GroupType::cell_children);
  const auto bucket = begin_group_raw(out, 0x00000902u, fo4::GroupType::cell_temporary_children);
  write_reference(out, 0x00000400u, 0x00000903u);
  write_reference(out, 0u, 0x00000904u);
  end_group_raw(out, bucket);
  end_group_raw(out, children);
  end_group_raw(out, subblock);
  end_group_raw(out, block);
  end_group_raw(out, world_children);
  fo4::test::end_group(out, wrld_group);
  return out.bytes;
}
const fo4::Group* find_group(const fo4::Group& group, fo4::GroupType type, std::uint32_t label) {
  if (group.header.group_type == static_cast<std::int32_t>(type) && group.header.label_as_u32() == label) { return &group; }
  for (const auto& child : group.children) {
    const auto* nested = std::get_if<fo4::Group>(&child);
    if (nested == nullptr) continue;
    if (const auto* found = find_group(*nested, type, label)) return found;
  }
  return nullptr;
}
const fo4::Group* find_group(const fo4::Plugin& plugin, fo4::GroupType type, std::uint32_t label) {
  for (const auto& group : plugin.groups) { if (const auto* found = find_group(group, type, label)) return found; }
  return nullptr;
}
const fo4::Group* cell_children_of(const fo4::Plugin& plugin, const fo4::FormKey& cell) {
  const auto label = fo4::encode_plugin_form_id(cell, fo4::plugin_form_id_context(plugin)).value();
  return find_group(plugin, fo4::GroupType::cell_children, label);
}
std::int32_t bucket_type_of(const fo4::Plugin& plugin, const fo4::FormKey& cell, const fo4::FormKey& reference) {
  const auto* children = cell_children_of(plugin, cell);
  if (children == nullptr) return -1;
  for (const auto& child : children->children) {
    const auto* bucket = std::get_if<fo4::Group>(&child);
    if (bucket == nullptr) continue;
    for (const auto& member : bucket->children) {
      const auto* record = std::get_if<fo4::Record>(&member);
      if (record != nullptr && record->form_key == reference) return bucket->header.group_type;
    }
  }
  return -1;
}
void expect_move_refused(const std::vector<std::byte>& bytes) {
  auto plugin = fo4::read_plugin(bytes, "Exterior.esp");
  const auto ref = fo4::FormKey::parse("000902:Exterior.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW(static_cast<void>(fo4::forms::move_placed_reference(plugin, ref, {.x = 4106.0f})), fo4::forms::PlacedReferenceError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
void expect_move_refused_with_status(const std::vector<std::byte>& bytes, const fo4::forms::PositionRotation& transform,
                                     fo4::forms::PlacedReferenceMoveStatus expected) {
  auto plugin = fo4::read_plugin(bytes, "Exterior.esp");
  const auto ref = fo4::FormKey::parse("000902:Exterior.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, transform), expected);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
}  // namespace
TEST(PlacedReferenceMoveExterior, PersistentBucketWithAClearFlagRebucketsToTemporary) {
  auto plugin = fo4::read_plugin( exterior_plugin({.bucket = fo4::GroupType::cell_persistent_children}), "Exterior.esp");
  const auto cell = fo4::FormKey::parse("000901:Exterior.esp");
  const auto ref = fo4::FormKey::parse("000902:Exterior.esp");
  ASSERT_EQ(bucket_type_of(plugin, cell, ref), k_persistent_bucket);
  const fo4::forms::PositionRotation moved_transform{
      .x = 4106.0f, .y = 20.0f, .z = 30.0f, .rx = 13.0f, .ry = 14.0f, .rz = 15.0f};
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, moved_transform), fo4::forms::PlacedReferenceMoveStatus::moved);
  EXPECT_EQ(bucket_type_of(plugin, cell, ref), k_temporary_bucket);
  const auto refs = fo4::forms::placed_references_for_cell(plugin, cell);
  ASSERT_EQ(refs.size(), 1u);
  EXPECT_EQ(refs[0].record->form_key, ref);
  EXPECT_FALSE(refs[0].persistent);
  EXPECT_EQ(refs[0].base, fo4::FormKey::parse("000900:Exterior.esp"));
  EXPECT_FLOAT_EQ(refs[0].transform.x, 4106.0f);
  EXPECT_FLOAT_EQ(refs[0].transform.rz, 15.0f);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Exterior.esp");
  EXPECT_EQ(bucket_type_of(reread, cell, ref), k_temporary_bucket);
  const auto reloaded = fo4::forms::placed_references_for_cell(reread, cell);
  ASSERT_EQ(reloaded.size(), 1u);
  EXPECT_EQ(reloaded[0].record->form_key, ref);
  EXPECT_FLOAT_EQ(reloaded[0].transform.x, 4106.0f);
}
TEST(PlacedReferenceMoveExterior, SameCellMoveFromTheVisibleDistantBucketRebucketsToTemporary) {
  auto plugin = fo4::read_plugin( exterior_plugin({.bucket = fo4::GroupType::cell_visible_distant_children}), "Exterior.esp");
  const auto cell = fo4::FormKey::parse("000901:Exterior.esp");
  const auto ref = fo4::FormKey::parse("000902:Exterior.esp");
  ASSERT_EQ(bucket_type_of(plugin, cell, ref), k_visible_distant_bucket);
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, {.x = 4106.0f, .y = 20.0f, .z = 30.0f}), fo4::forms::PlacedReferenceMoveStatus::moved);
  EXPECT_EQ(bucket_type_of(plugin, cell, ref), k_temporary_bucket);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Exterior.esp");
  EXPECT_EQ(bucket_type_of(reread, cell, ref), k_temporary_bucket);
  const auto reloaded = fo4::forms::placed_references_for_cell(reread, cell);
  ASSERT_EQ(reloaded.size(), 1u);
  EXPECT_FLOAT_EQ(reloaded[0].transform.x, 4106.0f);
}
TEST(PlacedReferenceMoveExterior, SameCellMoveWithAMatchingBucketWritesOnlyData) {
  auto plugin = fo4::read_plugin(exterior_plugin({}), "Exterior.esp");
  const auto ref = fo4::FormKey::parse("000902:Exterior.esp");
  const fo4::forms::PositionRotation transform{.x = 4106.0f, .y = 20.0f, .z = 30.0f};
  auto transform_only = plugin;
  ASSERT_TRUE(fo4::forms::set_placed_reference_transform(transform_only, ref, transform));
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, transform), fo4::forms::PlacedReferenceMoveStatus::moved);
  EXPECT_EQ(fo4::write_plugin(plugin), fo4::write_plugin(transform_only));
}
TEST(PlacedReferenceMoveExterior, PersistentReferenceUnderAGridCellMovesToThePersistentCell) {
  auto plugin = fo4::read_plugin(persistent_cell_with_grid_reference_plugin(), "Exterior.esp");
  const auto persistent_cell = fo4::FormKey::parse("000901:Exterior.esp");
  const auto grid_cell = fo4::FormKey::parse("000902:Exterior.esp");
  const auto ref = fo4::FormKey::parse("000903:Exterior.esp");
  const auto other = fo4::FormKey::parse("000904:Exterior.esp");
  ASSERT_EQ(bucket_type_of(plugin, grid_cell, ref), k_temporary_bucket);
  EXPECT_EQ(fo4::forms::move_placed_reference(plugin, ref, {.x = 4106.0f, .y = 20.0f, .z = 30.0f}), fo4::forms::PlacedReferenceMoveStatus::relocated);
  EXPECT_EQ(bucket_type_of(plugin, persistent_cell, ref), k_persistent_bucket);
  const auto moved = fo4::forms::placed_references_for_cell(plugin, persistent_cell);
  ASSERT_EQ(moved.size(), 1u);
  EXPECT_EQ(moved[0].record->form_key, ref);
  EXPECT_TRUE(moved[0].persistent);
  EXPECT_FLOAT_EQ(moved[0].transform.x, 4106.0f);
  const auto remaining = fo4::forms::placed_references_for_cell(plugin, grid_cell);
  ASSERT_EQ(remaining.size(), 1u);
  EXPECT_EQ(remaining[0].record->form_key, other);
  EXPECT_FLOAT_EQ(remaining[0].transform.x, 10.0f);
  EXPECT_EQ(bucket_type_of(plugin, grid_cell, other), k_temporary_bucket);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Exterior.esp");
  EXPECT_EQ(bucket_type_of(reread, persistent_cell, ref), k_persistent_bucket);
  const auto still_there = fo4::forms::placed_references_for_cell(reread, grid_cell);
  ASSERT_EQ(still_there.size(), 1u);
  EXPECT_EQ(still_there[0].record->form_key, other);
  const auto reloaded = fo4::forms::placed_references_for_cell(reread, persistent_cell);
  ASSERT_EQ(reloaded.size(), 1u);
  EXPECT_EQ(reloaded[0].record->form_key, ref);
  EXPECT_TRUE(reloaded[0].persistent);
  EXPECT_FLOAT_EQ(reloaded[0].transform.x, 4106.0f);
}
TEST(PlacedReferenceMoveExterior, RefusesAReferenceThatIsNotInACellBucket) {
  expect_move_refused(exterior_plugin({.bucket_group = false}));
}
TEST(PlacedReferenceMoveExterior, RefusesAReferenceThatIsNotBeneathACellChildGroup) {
  expect_move_refused(exterior_plugin({.children = fo4::GroupType::topic_children}));
}
TEST(PlacedReferenceMoveExterior, RefusesAReferenceWhoseCellRecordIsMissing) {
  expect_move_refused(exterior_plugin({.cell_record = false}));
}
TEST(PlacedReferenceMoveExterior, RefusesAnExteriorCellOutsideAWorldspace) {
  expect_move_refused(exterior_plugin({.owner = fo4::GroupType::exterior_cell_block}));
}
TEST(PlacedReferenceMoveExterior, RefusesAnExteriorCellWithNoWorldspaceRecord) {
  expect_move_refused(exterior_plugin({.worldspace_record = false}));
}
TEST(PlacedReferenceMoveExterior, RefusesAPersistentReferenceWithNoPersistentCellInTheWorldspace) {
  expect_move_refused_with_status( exterior_plugin({.reference_flags = 0x00000400u}), {.x = 4106.0f, .y = 20.0f, .z = 30.0f},
      fo4::forms::PlacedReferenceMoveStatus::target_cell_missing);
}
TEST(PlacedReferenceMoveExterior, CAbiNamesTheMissingPersistentCell) {
  const auto dir = std::filesystem::temp_directory_path() / "radicle_move_persistent_cell";
  std::filesystem::create_directories(dir);
  const auto path = dir / "Exterior.esp";
  const auto bytes = exterior_plugin({.reference_flags = 0x00000400u});
  {
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    ASSERT_TRUE(file.good());
  }
  radicle_plugin* plugin = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(path.string().c_str(), &plugin), RADICLE_STATUS_OK) << radicle_last_error();
  const float position[3] = {4106.0f, 20.0f, 30.0f};
  const float rotation[3] = {0.0f, 0.0f, 0.0f};
  EXPECT_EQ(radicle_plugin_move_placed_ref(plugin, {"Exterior.esp", 0x902u}, position, rotation, nullptr),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_STREQ(radicle_last_error(), "plugin has no persistent CELL in the worldspace; create it first");
  radicle_plugin_destroy(plugin);
  std::filesystem::remove_all(dir);
}
TEST(PlacedReferenceMoveExterior, RefusesAClearFlagRecordInAPersistentBucketWithNoGridCell) {
  expect_move_refused_with_status( exterior_plugin({.bucket = fo4::GroupType::cell_persistent_children}), {.x = 32768.0f},
      fo4::forms::PlacedReferenceMoveStatus::target_cell_missing);
}
}  // namespace sec_test_placed_reference_move_exterior

namespace sec_test_placed_reference_persistence {
namespace {
using namespace fo4::test::cell_edit;
constexpr std::int32_t k_persistent_bucket = 8;
constexpr std::int32_t k_temporary_bucket = 9;
const std::vector<std::byte> k_exterior_data{std::byte{0x02}, std::byte{0}};
const std::vector<std::byte> k_interior_data{std::byte{0x01}, std::byte{0}};
Node placed(const char* signature, std::uint32_t id, float x, float y, std::uint32_t flags = 0) {
  return rec(signature, id, {{"NAME", bytes_of({0x820})}, {"DATA", floats({x, y, 0.0f, 0.0f, 0.0f, 0.0f})}}, flags);
}
std::vector<std::byte> persistence_base() {
  const auto world_persistent = grp( 0x801, 6, {grp(0x801, 8, {placed("REFR", 0x816, 4200.0f, 8300.0f, 0x400), placed("REFR", 0x817, 20500.0f, 20500.0f, 0x400),
            placed("REFR", 0x818, 10000000.0f, 8300.0f, 0x400)})});
  const auto grid_cell = rec("CELL", 0x802, {{"DATA", k_exterior_data}, {"XCLC", bytes_of({1, 2, 0})}});
  const auto grid_refs = grp( 0x802, 6, {grp(0x802, 9, {placed("REFR", 0x812, 4200.0f, 8300.0f), placed("ACHR", 0x813, 4300.0f, 8300.0f),
            placed("PGRE", 0x814, 4400.0f, 8300.0f), placed("REFR", 0x819, 4500.0f, 8300.0f, 0x20)})});
  const auto interior = rec("CELL", 0x804, {{"DATA", k_interior_data}});
  const auto interior_refs = grp(0x804, 6, {grp(0x804, 9, {placed("REFR", 0x821, 1.0f, 2.0f), placed("ACHR", 0x822, 3.0f, 4.0f)})});
  return make_plugin( {}, {top("WRLD", {rec("WRLD", 0x800, {{"EDID", zstr("TestWorld")}}), grp(0x800, 1,
                {rec("CELL", 0x801, {{"DATA", k_exterior_data}}), world_persistent, grp(0, 4, {grp(0, 5, {grid_cell, grid_refs})})})}),
       top("CELL", {grp(0, 2, {grp(0, 3, {interior, interior_refs})})})});
}
class PersistenceTest : public ::testing::Test {
protected:
  void SetUp() override {
    dir_.write("Base.esm", persistence_base(), 0);
    const std::vector<std::filesystem::path> paths{dir_.path() / "Base.esm"};
    env_.emplace(fo4::env::Environment::load(paths));
  }
  fo4::forms::PersistenceResult set(fo4::Plugin& patch, const char* reference, bool persistent) {
    return fo4::forms::set_placed_reference_persistent(patch, *env_, fo4::FormKey::parse(reference), persistent);
  }
  fo4::forms::BatchResult batch(fo4::Plugin& patch, const char* reference, bool persistent) {
    const std::vector<fo4::FormKey> references{fo4::FormKey::parse(reference)};
    fo4::forms::BatchAction action;
    action.persistent = persistent;
    return fo4::forms::apply_placed_batch(patch, *env_, references, action);
  }
  static std::string holder_of(const fo4::Plugin& plugin, const char* reference) {
    const auto ref = fo4::FormKey::parse(reference);
    std::vector<fo4::FormKey> cells{fo4::FormKey::parse("000801:Base.esm"), fo4::FormKey::parse("000802:Base.esm")};
    if (const auto* created = fo4::forms::find_exterior_cell(plugin, fo4::FormKey::parse("000800:Base.esm"), 5, 5)) { cells.push_back(created->form_key); }
    for (const auto& cell : cells) { if (has_reference(plugin, cell, ref)) return cell.to_string(); }
    return {};
  }
  static fo4::Plugin round_trip(const fo4::Plugin& patch) { return fo4::read_plugin(fo4::write_plugin(patch), "Edit.esp"); }
  fo4::test::TempDataDir dir_;
  std::optional<fo4::env::Environment> env_;
};
}  // namespace
TEST_F(PersistenceTest, InteriorReferenceMovesBetweenBucketsAndRoundTrips) {
  auto patch = empty_edit();
  const auto ref = fo4::FormKey::parse("000821:Base.esm");
  const auto cell = fo4::FormKey::parse("000804:Base.esm");
  const auto marked = set(patch, "000821:Base.esm", true);
  EXPECT_EQ(marked.status, fo4::forms::PersistenceStatus::changed);
  EXPECT_EQ(marked.copied_from, "Base.esm");
  EXPECT_EQ(bucket_type_of(patch, ref), k_persistent_bucket);
  const auto reread = round_trip(patch);
  EXPECT_EQ(bucket_type_of(reread, ref), k_persistent_bucket);
  ASSERT_NE(fo4::find_record(reread, ref), nullptr);
  EXPECT_TRUE(fo4::find_record(reread, ref)->header.flags.is_persistent());
  EXPECT_TRUE(has_reference(reread, cell, ref));
  EXPECT_EQ(fo4::forms::placed_references_for_cell(reread, cell).size(), 1u);
  const auto cleared = set(patch, "000821:Base.esm", false);
  EXPECT_EQ(cleared.status, fo4::forms::PersistenceStatus::changed);
  EXPECT_TRUE(cleared.copied_from.empty());
  const auto back = round_trip(patch);
  EXPECT_EQ(bucket_type_of(back, ref), k_temporary_bucket);
  ASSERT_NE(fo4::find_record(back, ref), nullptr);
  EXPECT_FALSE(fo4::find_record(back, ref)->header.flags.is_persistent());
  EXPECT_EQ(fo4::forms::placed_references_for_cell(back, cell).size(), 1u);
}
TEST_F(PersistenceTest, AlreadyMatchingFlagLeavesPatchUntouched) {
  auto patch = empty_edit();
  const auto before = fo4::write_plugin(patch);
  EXPECT_EQ(set(patch, "000821:Base.esm", false).status, fo4::forms::PersistenceStatus::unchanged);
  EXPECT_EQ(set(patch, "000816:Base.esm", true).status, fo4::forms::PersistenceStatus::unchanged);
  EXPECT_EQ(fo4::find_record(patch, fo4::FormKey::parse("000821:Base.esm")), nullptr);
  EXPECT_TRUE(fo4::write_plugin(patch) == before);
}
TEST_F(PersistenceTest, ExteriorReferenceMovesToWorldPersistentCellAndKeepsItsRecord) {
  auto patch = empty_edit();
  const auto ref = fo4::FormKey::parse("000812:Base.esm");
  const auto grid = fo4::FormKey::parse("000802:Base.esm");
  const auto persistent_cell = fo4::FormKey::parse("000801:Base.esm");
  const auto* original = fo4::find_record(plugin_named(*env_, "Base.esm"), ref);
  ASSERT_NE(original, nullptr);
  EXPECT_EQ(set(patch, "000812:Base.esm", true).status, fo4::forms::PersistenceStatus::changed);
  const auto reread = round_trip(patch);
  EXPECT_EQ(bucket_type_of(reread, ref), k_persistent_bucket);
  EXPECT_TRUE(has_reference(reread, persistent_cell, ref));
  EXPECT_FALSE(has_reference(reread, grid, ref));
  EXPECT_NE(fo4::forms::find_persistent_exterior_cell(reread, fo4::FormKey::parse("000800:Base.esm")), nullptr);
  EXPECT_EQ(reread.header.masters.size(), 1u);
  const auto* moved = fo4::find_record(reread, ref);
  ASSERT_NE(moved, nullptr);
  EXPECT_TRUE(moved->header.flags.is_persistent());
  ASSERT_EQ(moved->subrecords.size(), original->subrecords.size());
  for (std::size_t index = 0; index < moved->subrecords.size(); ++index) {
    EXPECT_EQ(moved->subrecords[index].signature, original->subrecords[index].signature);
    EXPECT_TRUE(moved->subrecords[index].data == original->subrecords[index].data);
  }
}
TEST_F(PersistenceTest, VariantReferencesMoveTogetherInOneCopy) {
  auto patch = empty_edit();
  for (const char* reference : {"000812:Base.esm", "000813:Base.esm", "000814:Base.esm"}) {
    EXPECT_EQ(set(patch, reference, true).status, fo4::forms::PersistenceStatus::changed) << reference;
  }
  const auto reread = round_trip(patch);
  const auto persistent_cell = fo4::FormKey::parse("000801:Base.esm");
  EXPECT_EQ(fo4::forms::placed_references_for_cell(reread, persistent_cell).size(), 3u);
  EXPECT_EQ(fo4::forms::placed_references_for_cell(reread, fo4::FormKey::parse("000802:Base.esm")).size(), 0u);
}
TEST_F(PersistenceTest, ClearingPersistentMovesReferenceIntoItsGridCell) {
  auto patch = empty_edit();
  const auto ref = fo4::FormKey::parse("000816:Base.esm");
  const auto grid = fo4::FormKey::parse("000802:Base.esm");
  const auto cleared = set(patch, "000816:Base.esm", false);
  EXPECT_EQ(cleared.status, fo4::forms::PersistenceStatus::changed);
  const auto reread = round_trip(patch);
  EXPECT_EQ(bucket_type_of(reread, ref), k_temporary_bucket);
  EXPECT_TRUE(has_reference(reread, grid, ref));
  ASSERT_NE(fo4::find_record(reread, ref), nullptr);
  EXPECT_FALSE(fo4::find_record(reread, ref)->header.flags.is_persistent());
}
TEST_F(PersistenceTest, ClearingPersistentCreatesTheGridCellWhenNoPluginHasIt) {
  auto patch = empty_edit();
  const auto ref = fo4::FormKey::parse("000817:Base.esm");
  const auto world = fo4::FormKey::parse("000800:Base.esm");
  EXPECT_EQ(set(patch, "000817:Base.esm", false).status, fo4::forms::PersistenceStatus::changed);
  const auto reread = round_trip(patch);
  const auto* created = fo4::forms::find_exterior_cell(reread, world, 5, 5);
  ASSERT_NE(created, nullptr);
  EXPECT_TRUE(has_reference(reread, created->form_key, ref));
  EXPECT_EQ(bucket_type_of(reread, ref), k_temporary_bucket);
  EXPECT_EQ(set(patch, "000817:Base.esm", true).status, fo4::forms::PersistenceStatus::changed);
  const auto again = round_trip(patch);
  EXPECT_EQ(bucket_type_of(again, ref), k_persistent_bucket);
  EXPECT_FALSE(has_reference(again, created->form_key, ref));
}
TEST_F(PersistenceTest, RefusalsLeavePatchBytesUnchanged) {
  auto patch = empty_edit();
  const auto before = fo4::write_plugin(patch);
  EXPECT_EQ(set(patch, "000999:Base.esm", true).status, fo4::forms::PersistenceStatus::reference_missing);
  EXPECT_EQ(set(patch, "000802:Base.esm", true).status, fo4::forms::PersistenceStatus::not_a_placed_reference);
  EXPECT_EQ(set(patch, "000819:Base.esm", true).status, fo4::forms::PersistenceStatus::reference_deleted);
  const auto far_away = set(patch, "000818:Base.esm", false);
  EXPECT_EQ(far_away.status, fo4::forms::PersistenceStatus::target_cell_missing);
  EXPECT_FALSE(far_away.message.empty());
  EXPECT_TRUE(fo4::write_plugin(patch) == before);
  EXPECT_EQ(fo4::find_record(patch, fo4::FormKey::parse("000818:Base.esm")), nullptr);
}
TEST_F(PersistenceTest, SingleAndBatchFileAReferenceIntoTheSameCell) {
  struct Case {
    const char* reference;
    bool persistent;
  };
  for (const auto& item : {Case{"000812:Base.esm", true}, Case{"000816:Base.esm", false}, Case{"000817:Base.esm", false}}) {
    auto single = empty_edit();
    auto batched = empty_edit();
    ASSERT_EQ(set(single, item.reference, item.persistent).status, fo4::forms::PersistenceStatus::changed) << item.reference;
    const auto result = batch(batched, item.reference, item.persistent);
    ASSERT_EQ(result.changed, 1u) << item.reference;
    EXPECT_TRUE(result.skipped.empty()) << item.reference;
    const auto from_single = round_trip(single);
    const auto from_batch = round_trip(batched);
    EXPECT_FALSE(holder_of(from_single, item.reference).empty()) << item.reference;
    EXPECT_EQ(holder_of(from_single, item.reference), holder_of(from_batch, item.reference)) << item.reference;
    EXPECT_EQ(bucket_type_of(from_single, fo4::FormKey::parse(item.reference)), bucket_type_of(from_batch, fo4::FormKey::parse(item.reference)))
        << item.reference;
  }
}
}  // namespace sec_test_placed_reference_persistence
