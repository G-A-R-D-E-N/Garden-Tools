#include "fo4/forms/quest.hpp"
#include "../form_io.hpp"

#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/localized_fields.hpp"

#include <algorithm>
#include <utility>

namespace fo4::forms {
namespace {

constexpr std::uint16_t k_qsta_keyword_form_version = 82;

QuestObjectiveTarget decode_qsta(const Subrecord& s, std::uint16_t form_version, const PluginFormIdContext& ctx) {
  const bool kw_layout = form_version >= k_qsta_keyword_form_version;
  if (s.data.size() != (kw_layout ? 12u : 8u)) {
    throw QuestError(kw_layout ? "QUST QSTA must be exactly twelve bytes" : "QUST QSTA must be exactly eight bytes");
  }
  QuestObjectiveTarget next{fio::read_le<std::int32_t>(s.data, 0), fio::read_le<std::uint32_t>(s.data, 4), {}, false, {}};
  if (kw_layout) {
    if (const RawFormId raw{fio::read_le<std::uint32_t>(s.data, 8)}; !raw.is_null()) {
      try {
        next.keyword = resolve_plugin_form_id(raw, ctx);
      } catch (const FormIdError&) {
        next.keyword_unresolved = true;
      }
    }
  }
  return next;
}

QuestObjectives decode_quest_objectives_record(const Plugin& plugin, const FormKey& quest, const Record* record) {
  if (record == nullptr) {
    throw QuestError("QUST record " + quest.to_string() + " was not found");
  }
  if (record->header.signature != sig_qust) {
    throw QuestError(quest.to_string() + " is not a QUST record");
  }

  const auto ctx = plugin_form_id_context(plugin);
  QuestObjectives result;
  QuestObjective* obj = nullptr;
  QuestObjectiveTarget* target = nullptr;
  for (const auto& s : record->subrecords) {
    if (s.signature == sig_anam) {
      break;
    }
    if (s.signature == sig_qobj) {
      if (s.data.size() != 2) {
        throw QuestError("QUST QOBJ must be exactly two bytes");
      }
      result.objectives.push_back({fio::read_le<std::uint16_t>(s.data, 0), 0, {}, {}});
      obj = &result.objectives.back();
      target = nullptr;
      continue;
    }
    if (obj == nullptr) {
      continue;
    }
    if (s.signature == sig_qsta) {
      obj->targets.push_back(decode_qsta(s, record->header.form_version, ctx));
      target = &obj->targets.back();
    } else if (s.signature == sig_fnam && target == nullptr) {
      if (s.data.size() != 4) {
        throw QuestError("QUST objective FNAM must be exactly four bytes");
      }
      obj->flags = fio::read_le<std::uint32_t>(s.data, 0);
    } else if (s.signature == sig_nnam && target == nullptr) {
      if (obj->display_text) {
        throw QuestError("QUST objective contains duplicate NNAM subrecords");
      }
      try {
        obj->display_text = schema::read_localized_string(plugin, sig_qust, sig_nnam, s);
      }
      catch (const std::exception& e) {
        throw QuestError(e.what());
      }
    } else {
      if (target == nullptr) {
        throw QuestError("QUST objective " + s.signature.to_string() + " appears before any QSTA target");
      }
      target->subrecords.push_back(s);
    }
  }
  return result;
}

std::pair<std::size_t, std::size_t> objective_array_bounds(const Record& record) {
  std::size_t begin = record.subrecords.size(), end = record.subrecords.size();
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) {
    const auto sig = record.subrecords[i].signature;
    if (sig == sig_anam) {
      return {std::min(begin, i), i}
      ;
    }
    if (sig == sig_qobj && begin == record.subrecords.size()) {
      begin = i;
    }
  }
  return {begin, end};
}

std::vector<Subrecord> encode_objectives(const Plugin& plugin, const QuestObjectives& objectives, std::uint16_t form_version) {
  const auto ctx = plugin_form_id_context(plugin);
  const bool kw_layout = form_version >= k_qsta_keyword_form_version;
  std::vector<Subrecord> out;
  for (const auto& obj : objectives.objectives) {
    out.push_back(make_subrecord(sig_qobj, fio::le_bytes(obj.index)));
    out.push_back(make_subrecord(sig_fnam, fio::le_bytes(obj.flags)));
    // Constraint: the game's objective reader only returns at NNAM, so a missing one swallows what follows.
    schema::LocalizedString no_text;
    if (plugin.header.tes4_flags.is_localized()) no_text.id = 0u;
    out.push_back(make_subrecord(sig_nnam, schema::write_localized_string(obj.display_text.value_or(no_text))));
    for (const auto& t : obj.targets) {
      if (t.keyword_unresolved) {
        throw QuestError("QUST objective target keyword does not resolve and cannot be rewritten");
      }
      if (!kw_layout && t.keyword) {
        throw QuestError("QUST objective target keyword requires form version 82 or later");
      }
      std::vector<std::byte> qsta(kw_layout ? 12 : 8);
      fio::write_le(qsta, 0, t.alias);
      fio::write_le(qsta, 4, t.flags);
      if (kw_layout) {
        fio::write_le(qsta, 8, t.keyword ? encode_plugin_form_id(*t.keyword, ctx).value() : 0u);
      }
      out.push_back(make_subrecord(sig_qsta, std::move(qsta)));
      out.insert(out.end(), t.subrecords.begin(), t.subrecords.end());
    }
  }
  return out;
}

}  // namespace

QuestObjectives decode_quest_objectives(const Plugin& plugin, const FormKey& quest) {
  return decode_quest_objectives_record(plugin, quest, find_record(plugin, quest));
}
QuestObjectives decode_quest_objectives(const RecordIndex& index, const FormKey& quest) {
  return decode_quest_objectives_record(index.plugin(), quest, index.find(quest));
}

void write_quest_objectives(Plugin& plugin, const FormKey& quest, const QuestObjectives& objectives) {
  auto next = plugin;
  Record* record = nullptr;
  visit_records(next, [&](Record& r) { if (r.form_key == quest && r.header.signature == sig_qust) { record = &r; } });
  if (record == nullptr) {
    throw QuestError("QUST record " + quest.to_string() + " was not found");
  }
  require_decodable(*record);
  const auto [begin, end] = objective_array_bounds(*record);
  const auto encoded = encode_objectives(next, objectives, record->header.form_version);
  record->subrecords.erase(record->subrecords.begin() + static_cast<std::ptrdiff_t>(begin),
                           record->subrecords.begin() + static_cast<std::ptrdiff_t>(end));
  record->subrecords.insert(record->subrecords.begin() + static_cast<std::ptrdiff_t>(begin),
                            encoded.begin(), encoded.end());
  fo4::detail::mark_record_modified(next, *record);
  plugin = std::move(next);
}

void add_quest_objective(Plugin& plugin, const FormKey& quest, const QuestObjective& obj) {
  auto objectives = decode_quest_objectives(plugin, quest);
  for (const auto& o : objectives.objectives) {
    if (o.index == obj.index) {
      throw QuestError("QUST already has an objective with index " + std::to_string(obj.index));
    }
  }
  objectives.objectives.push_back(obj);
  write_quest_objectives(plugin, quest, objectives);
}

bool remove_quest_objective(Plugin& plugin, const FormKey& quest, std::uint16_t index) {
  auto objectives = decode_quest_objectives(plugin, quest);
  if (std::erase_if(objectives.objectives, [&](const QuestObjective& o) { return o.index == index; }) == 0) {
    return false;
  }
  write_quest_objectives(plugin, quest, objectives);
  return true;
}

bool reorder_quest_objective(Plugin& plugin, const FormKey& quest, std::uint16_t index, std::size_t to) {
  auto objectives = decode_quest_objectives(plugin, quest);
  auto& list = objectives.objectives;
  const auto it = std::find_if(list.begin(), list.end(), [&](const QuestObjective& o) { return o.index == index; });
  if (it == list.end()) {
    return false;
  }
  if (to >= list.size()) {
    throw QuestError("QUST objective reorder target is out of range");
  }
  auto moved = *it;
  list.erase(it);
  list.insert(list.begin() + static_cast<std::ptrdiff_t>(to), std::move(moved));
  write_quest_objectives(plugin, quest, objectives);
  return true;
}

void merge_quest_objective_target_subrecords(QuestObjectiveTarget& target, const QuestObjectiveTarget* previous,
                                             bool replace_conditions, std::span<const CtdaCondition> new_conditions) {
  if (previous != nullptr) {
    target.keyword = previous->keyword;
    target.keyword_unresolved = previous->keyword_unresolved;
    for (const auto& m : previous->subrecords) {
      const bool is_cond = m.signature == sig_ctda || m.signature == sig_cis1 || m.signature == sig_cis2;
      if (replace_conditions && is_cond) {
        continue;
      }
      target.subrecords.push_back(m);
    }
  }
  if (!new_conditions.empty()) {
    auto run = serialize_ctda_run(new_conditions);
    target.subrecords.insert(target.subrecords.begin(), run.begin(), run.end());
  }
}

}  // namespace fo4::forms
