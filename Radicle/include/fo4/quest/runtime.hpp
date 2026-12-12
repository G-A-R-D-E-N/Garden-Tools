#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/vmad.hpp"

#include <cstddef>
#include <string>
#include <vector>

namespace fo4::quest {

/*
 * The VMAD-derived runtime data Garden needs to start and drive one quest.
 *
 * Every field comes from the QUST record's VMAD and DNAM subrecords. Nothing is
 * inferred from a plugin name or a load order, and anything that cannot be decoded
 * is appended to `unsupported` instead of being guessed, so the caller can count it.
 */
struct QuestRuntimeData {
  FormKey quest;
  bool start_game_enabled{false};
  /* Scripts attached to the record, in file order, with their typed properties. */
  std::vector<VmadScript> scripts;
  /* The script the stage fragments belong to, and its typed properties. */
  std::string fragment_script;
  std::vector<VmadProperty> fragment_properties;
  /* Stage fragments in file order: stage, stage index, script and function names. */
  std::vector<QuestVmadFragment> fragments;
  /* Per-alias script attachments. */
  std::vector<QuestVmadAliasScripts> alias_scripts;
  /* Explicit, human-readable reasons data was left undecoded. */
  std::vector<std::string> unsupported;
};

inline constexpr std::size_t k_quest_general_data_size = 12;

struct StartGameFlag {
  bool present{false};
  bool duplicate{false};
  std::size_t size{0};
  bool enabled{false};
};

StartGameFlag read_start_game_flag(const Record& record);

QuestRuntimeData quest_runtime_data(const Plugin& plugin, const FormKey& quest);
QuestRuntimeData quest_runtime_data(const RecordIndex& index, const FormKey& quest);

}
