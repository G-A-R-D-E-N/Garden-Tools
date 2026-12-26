#include "fo4/forms/quest.hpp"
#include "../form_io.hpp"

#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/ctda.hpp"
#include "fo4/schema/localized_fields.hpp"

#include <algorithm>
#include <exception>
#include <utility>

namespace fo4::forms {
namespace {

bool exact_zstring(std::span<const std::byte> data, std::string& text) {
  if (data.empty() || data.back() != std::byte{0}) {
    return false;
  }
  text.clear();
  text.reserve(data.size() - 1);
  for (std::size_t i = 0; i + 1 < data.size(); ++i) {
    const auto ch = static_cast<char>(fio::u8_at(data, i));
    if (ch == '\0') {
      return false;
    }
    text.push_back(ch);
  }
  return true;
}

QuestStages decode_quest_stages_record(const Plugin& plugin, const FormKey& quest, const Record* record) {
  if (record == nullptr) {
    throw QuestError("QUST record " + quest.to_string() + " was not found");
  }
  if (record->header.signature != sig_qust) {
    throw QuestError(quest.to_string() + " is not a QUST record");
  }

  QuestStages result;
  QuestStage* stage = nullptr;
  QuestLogEntry* entry = nullptr;
  for (const auto& s : record->subrecords) {
    if (s.signature == sig_qobj || s.signature == sig_anam) {
      break;
    }
    if (s.signature == sig_indx) {
      if (s.data.size() != 4) {
        throw QuestError("QUST stage INDX must be exactly four bytes");
      }
      result.stages.push_back({fio::read_le<std::uint16_t>(s.data, 0), fio::u8_at(s.data, 2), fio::u8_at(s.data, 3), {}, {}});
      stage = &result.stages.back();
      entry = nullptr;
      continue;
    }
    if (stage == nullptr) {
      continue;
    }
    if (s.signature == sig_qsdt) {
      if (s.data.size() != 1) {
        throw QuestError("QUST stage QSDT must be exactly one byte");
      }
      stage->log_entries.push_back({fio::u8_at(s.data, 0), {}, {}, {}});
      entry = &stage->log_entries.back();
      continue;
    }
    if (entry == nullptr) {
      stage->leading_members.push_back(s);
      continue;
    }
    if (s.signature == sig_cnam) {
      if (entry->log_text) {
        throw QuestError("QUST log entry contains duplicate CNAM subrecords");
      }
      try {
        entry->log_text = schema::read_localized_string(plugin, sig_qust, sig_cnam, s);
      } catch (const std::exception& e) {
        throw QuestError(e.what());
      }
      if (entry->log_text->raw_id) {
        throw QuestError("QUST CNAM is localized and must be exactly four bytes");
      }
    } else if (s.signature == sig_nam2) {
      if (entry->note) {
        throw QuestError("QUST log entry contains duplicate NAM2 subrecords");
      }
      if (s.data.empty() || s.data.back() != std::byte{0}) {
        throw QuestError("QUST stage NAM2 is not a NUL-terminated string");
      }
      entry->note = std::string(reinterpret_cast<const char*>(s.data.data()), s.data.size() - 1);
    }
    entry->members.push_back(s);
  }
  return result;
}

std::pair<std::size_t, std::size_t> stage_array_bounds(const Record& record) {
  std::size_t begin = record.subrecords.size(), end = record.subrecords.size();
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
    const auto sig = record.subrecords[i].signature;
    if (sig == sig_qobj || sig == sig_anam) {
      return {std::min(begin, i), i}
      ;
    }
    if (sig == sig_indx && begin == record.subrecords.size()) {
      begin = i;
    }
  }
  return {begin, end};
}

std::vector<Subrecord> encode_stages(const QuestStages& stages) {
  std::vector<Subrecord> out;
  for (const auto& stage : stages.stages) {
    std::vector<std::byte> indx(4);
    fio::write_le(indx, 0, stage.index);
    indx[2] = std::byte{stage.flags};
    indx[3] = std::byte{stage.unknown};
    out.push_back(make_subrecord(sig_indx, std::move(indx)));
    out.insert(out.end(), stage.leading_members.begin(), stage.leading_members.end());
    for (const auto& entry : stage.log_entries) {
      out.push_back(make_subrecord(sig_qsdt, {std::byte{entry.flags}}));
      out.insert(out.end(), entry.members.begin(), entry.members.end());
    }
  }
  return out;
}

}  // namespace

QuestStages decode_quest_stages(const Plugin& plugin, const FormKey& quest) {
  return decode_quest_stages_record(plugin, quest, find_record(plugin, quest));
}
QuestStages decode_quest_stages(const RecordIndex& index, const FormKey& quest) {
  return decode_quest_stages_record(index.plugin(), quest, index.find(quest));
}

bool lossless_quest_log_entry_conditions(std::span<const Subrecord> members,
                                         std::vector<CtdaCondition>& conditions, std::size_t& consumed) {
  conditions.clear();
  consumed = 0;
  std::vector<Subrecord> prefix;
  std::size_t i = 0;
  while (i < members.size()) {
    const auto& m = members[i];
    if (m.signature == sig_nam2 || m.signature == sig_cnam) {
      break;
    }
    if (m.signature != sig_ctda) {
      return false;
    }
    CtdaCondition cond;
    try {
      cond = parse_ctda_condition(m.data);
    } catch (const std::exception&) {
      return false;
    }
    if (serialize_ctda_condition(cond) != m.data) {
      return false;
    }
    prefix.push_back(m);
    ++i;
    bool saw1 = false, saw2 = false;
    while (i < members.size() && (members[i].signature == sig_cis1 || members[i].signature == sig_cis2)) {
      std::string text;
      if (!exact_zstring(members[i].data, text)) {
        return false;
      }
      const bool first = members[i].signature == sig_cis1;
      if (first ? saw1 : saw2) {
        return false;
      }
      (first ? saw1 : saw2) = true;
      (first ? cond.parameter1_string : cond.parameter2_string) = std::move(text);
      prefix.push_back(members[i++]);
    }
    conditions.push_back(std::move(cond));
  }
  consumed = i;
  const auto rebuilt = serialize_ctda_run(conditions);
  if (rebuilt.size() != prefix.size()) {
    return false;
  }
  for (std::size_t n = 0; n < prefix.size(); ++n) {
    if (rebuilt[n].signature != prefix[n].signature || rebuilt[n].data != prefix[n].data) {
      return false;
    }
  }
  return true;
}

void write_quest_stages(Plugin& plugin, const FormKey& quest, const QuestStages& stages) {
  auto next = plugin;
  Record* record = nullptr;
  visit_records(next, [&](Record& r) { if (r.form_key == quest && r.header.signature == sig_qust) { record = &r; } });
  if (record == nullptr) {
    throw QuestError("QUST record " + quest.to_string() + " was not found");
  }
  require_decodable(*record);
  sync_quest_vmad_stages(*record, decode_quest_stages(next, quest), stages);
  const auto [begin, end] = stage_array_bounds(*record);
  const auto encoded = encode_stages(stages);
  record->subrecords.erase(record->subrecords.begin() + static_cast<std::ptrdiff_t>(begin),
                           record->subrecords.begin() + static_cast<std::ptrdiff_t>(end));
  record->subrecords.insert(record->subrecords.begin() + static_cast<std::ptrdiff_t>(begin),
                            encoded.begin(), encoded.end());
  fo4::detail::mark_record_modified(next, *record);
  plugin = std::move(next);
}

void add_quest_stage(Plugin& plugin, const FormKey& quest, const QuestStage& stage) {
  auto stages = decode_quest_stages(plugin, quest);
  for (const auto& s : stages.stages) {
    if (s.index == stage.index) {
      throw QuestError("QUST already has a stage with index " + std::to_string(stage.index));
    }
  }
  stages.stages.push_back(stage);
  write_quest_stages(plugin, quest, stages);
}

bool remove_quest_stage(Plugin& plugin, const FormKey& quest, std::uint16_t index) {
  auto stages = decode_quest_stages(plugin, quest);
  if (std::erase_if(stages.stages, [&](const QuestStage& s) { return s.index == index; }) == 0) {
    return false;
  }
  write_quest_stages(plugin, quest, stages);
  return true;
}

bool reorder_quest_stage(Plugin& plugin, const FormKey& quest, std::uint16_t index, std::size_t to) {
  auto stages = decode_quest_stages(plugin, quest);
  const auto it = std::find_if(stages.stages.begin(), stages.stages.end(), [&](const QuestStage& s) { return s.index == index; });
  if (it == stages.stages.end()) {
    return false;
  }
  if (to >= stages.stages.size()) {
    throw QuestError("QUST stage reorder target is out of range");
  }
  auto moved = *it;
  stages.stages.erase(it);
  stages.stages.insert(stages.stages.begin() + static_cast<std::ptrdiff_t>(to), std::move(moved));
  write_quest_stages(plugin, quest, stages);
  return true;
}

}  // namespace fo4::forms
