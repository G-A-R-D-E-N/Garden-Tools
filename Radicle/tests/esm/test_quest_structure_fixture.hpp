#pragma once
#include "esm_test_helpers.hpp"
#include "fo4/c_api_pet_write.h"
#include "fo4/c_api_quest.h"
#include "fo4/localization/strings.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/quest/structure.hpp"
#include "quest_structure_fixture.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>
#include <memory>

namespace test_quest_structure_shared {
using namespace fo4::test;
using fo4::quest::QuestScope;
// Constraint: detects a startup marker read from the wrong INDX flag bit, which would start a quest at its done, shutdown or keep-instance stage.
// Constraint: quest bulk must return the winning quest's stages and must read that quest's own start-game flag.
// Constraint: the start-game flag must be set when DNAM bit 0 is set.
inline std::size_t list_size(const fo4::Plugin& plugin, std::string_view path) {
  std::size_t size = 0;
  EXPECT_EQ(fo4::record_list_size(plugin, structure_quest_key(), path, size), fo4::FieldStatus::ok) << path;
  return size;
}
inline void insert_element(fo4::Plugin& plugin, std::string_view path, std::size_t index) {
  ASSERT_EQ(fo4::insert_record_list_element(plugin, structure_quest_key(), path, index, nullptr), fo4::FieldStatus::ok) << path;
}
inline void write_field(fo4::Plugin& plugin, std::string_view path, std::size_t index, std::string_view text) {
  ASSERT_EQ(fo4::write_record_field(plugin, structure_quest_key(), path, index, text), fo4::FieldStatus::ok) << path << "[" << index << "]";
}
inline fo4::quest::QuestStructure read_structure(const fo4::Plugin& plugin) {
  auto structure = fo4::quest::read_quest_structure(plugin, structure_quest_key());
  EXPECT_TRUE(structure.stages_supported);
  EXPECT_TRUE(structure.objectives_supported);
  EXPECT_TRUE(structure.aliases_supported);
  EXPECT_TRUE(structure.unsupported.empty());
  return structure;
}
// Constraint: detects a generic QUST list write that splits a stage from its log entries, an objective from its targets, or an alias from its ALED, or that lands outside its own region, which the quest readers would then decode as a different quest.
inline std::string quest_layout(const fo4::Plugin& plugin) {
  const auto* record = fo4::find_record(plugin, structure_quest_key());
  std::string out;
  for (const auto& subrecord : record->subrecords) {
    if (!out.empty()) out += ' ';
    out += subrecord.signature.to_string();
  }
  return out;
}
inline std::vector<std::byte> quest_stage_vmad_fragment() {
  ByteWriter vmad;
  vmad.u16(6);
  vmad.u16(2);
  vmad.u16(0);
  vmad.u8(3);
  vmad.u16(1);
  vmad.u16(0);
  vmad.u16(10);
  vmad.u16(0);
  vmad.u32(0);
  vmad.u8(0);
  vmad.u16(0);
  vmad.u16(0);
  vmad.u16(0);
  return vmad.bytes;
}
inline std::string read_field(const fo4::Plugin& plugin, std::string_view path, std::size_t index) {
  const auto* record = fo4::find_record(plugin, structure_quest_key());
  std::string text;
  const auto status = fo4::read_record_field(plugin, *record, path, index, text);
  return status == fo4::FieldStatus::ok ? text : "status " + std::to_string(static_cast<int>(status));
}
inline std::string quest_target_widths(const fo4::Plugin& plugin) {
  const auto* record = fo4::find_record(plugin, structure_quest_key());
  std::string out;
  for (const auto& subrecord : record->subrecords) {
    if (subrecord.signature != fo4::Signature::from_string("QSTA")) continue;
    if (!out.empty()) out += ' ';
    out += std::to_string(subrecord.data.size());
  }
  return out;
}
inline void remove_element(fo4::Plugin& plugin, std::string_view path, std::size_t index) {
  ASSERT_EQ(fo4::remove_record_list_element(plugin, structure_quest_key(), path, index), fo4::FieldStatus::ok) << path << "[" << index << "]";
}
// Constraint: detects an 8-byte QSTA (form version below 82) that the target list refuses, or an inserted QSTA whose width disagrees with the record form version, which the objective decoder then reports as unsupported.
// Constraint: detects a stops or closer break in the greedy span walk; removing the last stage must not swallow the objectives and aliases, removing an objective must not swallow the aliases, and an element must end at its closer even when no leader follows.
// Constraint: detects a QUST without ANAM whose stage, log, objective or target removal swallows the alias and collection subrecords that follow, because the greedy walk had no alias leader to stop at.
// Constraint: detects alias rows that are addressed as if they were Aliases[i]; the rows count only their own signature across the whole record, so a collection alias or a location alias without ALID shifts the mapping.
// Constraint: detects an alias insert that starts picking ids or raising ANAM on its own; the new alias is ALST 0 and ANAM stays, so the caller sets the id and then a NextAliasID above it.
// Constraint: detects a collection entry insert that produces anything but the complete collection alias; a collection alias is one ALCS, ALMI, ALST..ALED unit, so an insert into an empty group must write the whole unit.
// Constraint: detects a log entry insert that is silently treated as parent-addressed; the index is positional across the whole record, so an append lands in the last stage (empty or not) and an insert before entry j lands in the stage that owns entry j.
const std::string k_quest_aliases = "ALST ALID FNAM ALFI ALFR CTDA ALED ALLS ALID FNAM ALFA KNAM CTDA ALCC ALED ALCS ALMI ALST ALID FNAM ALED ALCS ALMI ALST ALID FNAM ALED NNAM";
const std::string k_quest_head = "EDID CTDA NEXT CTDA ";
const std::string k_quest_stage0 = "INDX QSDT CTDA CIS1 CIS2 NAM2 CNAM ";
inline fo4::FieldStatus insert_status(fo4::Plugin& plugin, std::string_view path, std::size_t index) {
  return fo4::insert_record_list_element(plugin, structure_quest_key(), path, index, nullptr);
}
inline fo4::FieldStatus size_status(const fo4::Plugin& plugin, std::string_view path) {
  std::size_t size = 0;
  return fo4::record_list_size(plugin, structure_quest_key(), path, size);
}
// Constraint: detects a Stages[i]\LogEntries insert, remove or size that ignores the stage index, so an entry lands in or is taken from another stage, or an empty stage's entry falls behind the following stages.
// Constraint: detects a Stages[i]\LogEntries element write or append that lands in another stage, splits a variable-length CNAM wrongly, or leaves a layout the stage readers decode differently.
// Constraint: detects a scoped read that resolves its parent element from the plugin's record with the same FormKey instead of the record it was given.
// Constraint: detects an Objectives[i]\ObjectiveTargets insert or remove that lands in the wrong objective, or an 8-byte target list that is given the 12-byte width, which the objective decoder then reports as unsupported.
// Constraint: detects a nested insert or remove on a QUST without ANAM that runs past its parent element into the alias subrecords, which the alias decoder would then read as a different quest.
// Constraint: detects a member clear that ignores the parent index and strips the entry of another stage, or a scoped walk accepted for a group that has no parent.
// Constraint: detects a parent-addressed path that works on the C++ accessors but is refused or mis-statused by the existing C list and group-member exports, which are the only entry points the engine calls.
inline radicle_form_key quest_form_key() { return radicle_form_key{"Quests.esp", 0x800u}; }
class EditablePlugin {
public:
  explicit EditablePlugin(const fo4::Plugin& native) {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    dir_ = std::filesystem::temp_directory_path() / ("quest_edit_" + std::to_string(id));
    std::filesystem::create_directories(dir_);
    const auto path = dir_ / "Quests.esp";
    fo4::write_plugin_file(native, path);
    if (radicle_plugin_read_file(path.string().c_str(), &plugin_) != RADICLE_STATUS_OK) { throw std::runtime_error(radicle_last_error()); }
  }
  ~EditablePlugin() {
    radicle_plugin_destroy(plugin_);
    std::error_code error;
    std::filesystem::remove_all(dir_, error);
  }
  radicle_plugin* get() const { return plugin_; }
  fo4::Plugin readback() const {
    const auto path = dir_ / "Quests.esp";
    if (radicle_plugin_write_file(plugin_, path.string().c_str()) != RADICLE_STATUS_OK) { throw std::runtime_error(radicle_last_error()); }
    return fo4::read_plugin_file(path);
  }
private:
  std::filesystem::path dir_;
  radicle_plugin* plugin_{nullptr};
};
class ReadBack {
public:
  explicit ReadBack(const EditablePlugin& plugin) {
    EXPECT_EQ(radicle_quest_structure_read(plugin.get(), "000800:Quests.esp", &value_), RADICLE_STATUS_OK) << radicle_last_error();
    EXPECT_EQ(radicle_quest_structure_get_view(value_, &view), RADICLE_STATUS_OK);
  }
  ~ReadBack() { radicle_quest_structure_destroy(value_); }
  ReadBack(const ReadBack&) = delete;
  ReadBack& operator=(const ReadBack&) = delete;
  radicle_quest_structure_view view{};
private:
  radicle_quest_structure* value_{nullptr};
};
inline std::string text_of(const radicle_quest_alias& alias) {
  return alias.name == nullptr ? std::string{} : std::string(reinterpret_cast<const char*>(alias.name), alias.name_size);
}
inline std::vector<std::byte> override_plugin_bytes() {
  ByteWriter out;
  out.bytes = make_tes4_plugin(0, 1.0f, {"Quests.esp"});
  const auto quests = begin_group(out, "QUST", 0);
  const auto quest = begin_record(out, "QUST", 0, 0x00000800);
  write_subrecord(out, "EDID", std::string_view("TestQuest\0", 10));
  ByteWriter first;
  first.u16(99);
  first.u8(2);
  first.u8(0);
  write_subrecord(out, "INDX", first.bytes);
  ByteWriter second;
  second.u16(98);
  second.u8(0);
  second.u8(0);
  write_subrecord(out, "INDX", second.bytes);
  ByteWriter next;
  next.u32(1);
  write_subrecord(out, "ANAM", next.bytes);
  end_record(out, quest);
  end_group(out, quests);
  const auto globals = begin_group(out, "GLOB", 0);
  const auto global = begin_record(out, "GLOB", 0, 0x01000801);
  write_subrecord(out, "EDID", std::string_view("TestGlobal\0", 11));
  end_record(out, global);
  end_group(out, globals);
  return out.bytes;
}
// Constraint: read_env must return the winning override's stages and plugin, not the master's.
// Constraint: a quest with two marked stages or none must not report a start stage.
// Constraint: a stage write must change only the stage array; logs, objectives and aliases stay.
// Constraint: xEdit orders a log entry QSDT, conditions, NAM2, CNAM, NAM0, so a missing CNAM or NAM2 must never land after NAM0.
// Constraint: objective writes keep the other arrays and refuse text of the wrong kind for the plugin.
// Constraint: a localized plugin stores a string id for objective text, never inline text.
// Constraint: alias add, replace and remove work by id and keep conditions the replace input does not carry.
inline std::string bytes_of(const uint8_t* data, size_t size) {
  return data == nullptr ? std::string{} : std::string(reinterpret_cast<const char*>(data), size);
}
// Constraint: inline objective text and alias names are stored as Windows-1252, so Café is 43 61 66 E9, and unrepresentable text is refused.
// Constraint: reference alias flags are always written (zero included), collections ignore them, and a bad record key is refused.
// Constraint: replace keeps unwritten members, so FILL_NONE leaves the existing fill and the alias conditions in place.
inline std::string table_text(const fo4::localization::LocalizedStringTable& table, std::uint32_t id) {
  const auto* entry = fo4::localization::find_string(table, id);
  if (entry == nullptr) return "<missing>";
  std::string out;
  for (const auto byte : entry->text) out.push_back(static_cast<char>(std::to_integer<std::uint8_t>(byte)));
  return out;
}
inline std::uint32_t log_text_id(const fo4::Plugin& plugin) {
  const auto field = fo4::schema::scalar_field_descriptor("QUST\\LogEntryText");
  const auto* record = fo4::find_record(plugin, structure_quest_key());
  return fo4::record_localized_string_id(plugin, *record, *field, 0).value_or(0xFFFFFFFFu);
}
// Constraint: detects a localized string write that stores UTF-8 instead of Windows-1252 in the table, puts a DL field in the STRINGS table, edits a master's id in place, or is allowed without tables.
// Constraint: detects an in-place table rewrite of a string id that a second localized subrecord of the plugin still uses, which would change that other text too.
// Constraint: detects a localized-string write path that also changes a plugin that is not localized, which must keep storing inline text.
}  // namespace test_quest_structure_shared
