#include "fo4/quest/runtime.hpp"

#include "fo4/plugin_core/reader.hpp"
#include "fo4/core/signature.hpp"

#include <cstdint>
#include <cstring>
#include <exception>
#include <span>
#include <string>
#include <vector>

namespace fo4::quest {
namespace {

const Subrecord* single_subrecord(const Record& record,
                                  Signature signature,
                                  const char* label,
                                  std::vector<std::string>& unsupported) {
  const Subrecord* found = nullptr;
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != signature) continue;
    if (found != nullptr) {
      unsupported.push_back(std::string("QUST has more than one ") + label +
                            " subrecord; the first one was used");
      break;
    }
    found = &subrecord;
  }
  return found;
}

bool read_start_game_enabled(const Record& record, std::vector<std::string>& unsupported) {
  const auto flag = read_start_game_flag(record);
  if (!flag.present) return false;
  if (flag.duplicate) {
    unsupported.push_back("QUST has more than one DNAM subrecord; the first one was used");
  }
  if (flag.size != k_quest_general_data_size) {
    unsupported.push_back("QUST DNAM is not the measured 12 bytes, so the start-game flag is unknown");
    return false;
  }
  return flag.enabled;
}

QuestRuntimeData quest_runtime_data_record(const FormKey& quest, const Record* record) {
  QuestRuntimeData data;
  data.quest = quest;

  if (record == nullptr) {
    data.unsupported.push_back("QUST record " + quest.to_string() + " was not found");
    return data;
  }
  if (record->header.signature != sig_qust) {
    data.unsupported.push_back(quest.to_string() + " is not a QUST record");
    return data;
  }
  if (record->undecodable) {
    data.unsupported.push_back(quest.to_string() +
                               " is undecodable; its startup flag, scripts and fragments are unknown");
    return data;
  }

  data.start_game_enabled = read_start_game_enabled(*record, data.unsupported);

  const auto* vmad = single_subrecord(*record, sig_vmad, "VMAD", data.unsupported);
  if (vmad == nullptr) return data;

  try {
    const VmadScripts scripts = read_vmad_scripts(vmad->data);
    data.scripts = scripts.scripts;
    if (scripts.unsupported) {
      data.unsupported.push_back("a VMAD property is unsupported, so the script list stops there");
    }
    if (scripts.trailing_bytes == 0) return data;

    const auto offset = vmad->data.size() - scripts.trailing_bytes;
    const QuestVmadExtras extras = read_quest_vmad_extras(
        std::span<const std::byte>(vmad->data).subspan(offset), scripts.object_format);
    data.fragment_script = extras.script_name;
    data.fragment_properties = extras.properties;
    data.fragments = extras.fragments;
    data.alias_scripts = extras.aliases;
    if (extras.unsupported) {
      data.unsupported.push_back(extras.unsupported_reason);
    } else if (!extras.fully_consumed) {
      data.unsupported.push_back("the quest VMAD extras were not fully consumed");
    }
  } catch (const std::exception& error) {
    data.unsupported.push_back(std::string("VMAD decode failed: ") + error.what());
  }
  return data;
}

}

StartGameFlag read_start_game_flag(const Record& record) {
  StartGameFlag flag;
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != sig_dnam) continue;
    if (flag.present) {
      flag.duplicate = true;
      break;
    }
    flag.present = true;
    flag.size = subrecord.data.size();
    if (flag.size >= sizeof(std::uint16_t)) {
      std::uint16_t bits = 0;
      std::memcpy(&bits, subrecord.data.data(), sizeof(bits));
      flag.enabled = (bits & 0x0001u) != 0u;
    }
  }
  return flag;
}

QuestRuntimeData quest_runtime_data(const Plugin& plugin, const FormKey& quest) {
  return quest_runtime_data_record(quest, find_record(plugin, quest));
}

QuestRuntimeData quest_runtime_data(const RecordIndex& index, const FormKey& quest) {
  return quest_runtime_data_record(quest, index.find(quest));
}

}
