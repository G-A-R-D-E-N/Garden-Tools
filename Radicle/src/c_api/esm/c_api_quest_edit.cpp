#include "fo4/c_api_quest.h"

#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_json_reply.hpp"
#include "c_api_condition_json.hpp"
#include "fo4/forms/quest.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/vmad.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/scalar.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/text/encoding.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
namespace forms = fo4::forms;
using nlohmann::json;
using Members = std::vector<fo4::Subrecord>;

constexpr const char* k_stale_log_tokens = "the master list changed since this log entry was read; reopen the quest";

struct Refusal {
  radicle_status status;
  std::string message;
};

[[noreturn]] void refuse_argument(std::string message) {
  throw Refusal{RADICLE_STATUS_INVALID_ARGUMENT, std::move(message)};
}

[[noreturn]] void refuse_missing(std::string message) {
  throw Refusal{RADICLE_STATUS_NOT_FOUND, std::move(message)};
}

template <class Edit>
radicle_status quest_edit(radicle_plugin* plugin, radicle_form_key key, Edit edit) {
  clear_error();
  if (plugin == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin is required");
  return guarded("unknown exception while editing a quest", [&] {
    const auto record_key = to_form_key(key);
    if (!record_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "a valid record key is required");
    try {
      const auto* record = fo4::find_record(plugin->value, *record_key);
      if (record == nullptr) refuse_missing("plugin has no such record");
      if (record->header.signature != fo4::sig_qust) refuse_argument("record is not a QUST");
      edit(plugin->value, *record_key);
      return RADICLE_STATUS_OK;
    } catch (const Refusal& refusal) {
      return fail(refusal.status, refusal.message.c_str());
    } catch (const forms::QuestError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const fo4::schema::ScalarError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const json::exception& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    } catch (const std::invalid_argument& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

std::optional<fo4::FormKey> optional_key(radicle_form_key key) {
  if (key.plugin == nullptr) return std::nullopt;
  const auto parsed = to_form_key(key);
  if (!parsed) refuse_argument("invalid FormKey");
  return parsed;
}

fo4::FormKey required_key(radicle_form_key key, const char* what) {
  const auto parsed = optional_key(key);
  if (!parsed) refuse_argument(std::string(what) + " is required for this fill type");
  return *parsed;
}

std::string stored_text(const char* utf8, const char* what) {
  auto converted = fo4::text::utf8_to_windows1252(utf8);
  if (!converted) refuse_argument(std::string(what) + " must be valid UTF-8 representable in Windows-1252");
  return std::move(*converted);
}

std::optional<fo4::schema::LocalizedString> localized_text(const fo4::Plugin& plugin, radicle_name_kind kind,
                                                           const char* text, uint32_t string_id,
                                                           const char* field) {
  const bool localized = plugin.header.tes4_flags.is_localized();
  fo4::schema::LocalizedString value;
  switch (kind) {
    case RADICLE_NAME_ABSENT:
      return std::nullopt;
    case RADICLE_NAME_INLINE:
      if (text == nullptr) refuse_argument(std::string("inline ") + field + " is required");
      if (localized) refuse_argument(std::string("a localized plugin takes a string id, not inline ") + field);
      value.text = stored_text(text, field);
      return value;
    case RADICLE_NAME_STRING_ID:
      if (!localized) {
        refuse_argument(std::string("a non-localized plugin takes inline ") + field + ", not a string id");
      }
      value.id = string_id;
      return value;
    default:
      refuse_argument(std::string("unsupported ") + field + " kind");
  }
}

void set_quest_log_member(std::vector<fo4::Subrecord>& members, fo4::Signature signature,
                          std::vector<std::byte> data) {
  const auto found = std::find_if(members.begin(), members.end(),
                                  [&](const fo4::Subrecord& member) { return member.signature == signature; });
  if (found == members.end()) {
    const auto rank = [](fo4::Signature sig) { return sig == fo4::sig_nam2 ? 1 : sig == fo4::sig_cnam ? 2 : sig == fo4::sig_nam0 ? 3 : 0; };
    const auto insertion = std::find_if(members.begin(), members.end(), [&](const fo4::Subrecord& member) {
      return rank(member.signature) > rank(signature);
    });
    members.insert(insertion, fo4::Subrecord{signature, std::move(data), false});
  } else {
    found->data = std::move(data);
  }
}

bool same_members(const Members& a, const Members& b) {
  return std::equal(a.begin(), a.end(), b.begin(), b.end(), [](const fo4::Subrecord& x, const fo4::Subrecord& y) {
    return x.signature == y.signature && x.data == y.data && x.extended_size == y.extended_size;
  });
}

json master_names(const fo4::Plugin& plugin) {
  auto names = json::array();
  for (const auto& master : plugin.header.masters) names.push_back(std::string(master.key.filename()));
  return names;
}

std::string log_token(const fo4::Plugin& plugin, const Members& members) {
  auto rows = json::array();
  for (const auto& member : members) {
    const auto* first = reinterpret_cast<const std::uint8_t*>(member.data.data());
    const std::vector<std::uint8_t> bytes(first, first + member.data.size());
    rows.push_back({member.signature.to_string(), bytes, member.extended_size});
  }
  return json{{"masters", master_names(plugin)}, {"members", rows}}.dump();
}

// Constraint: nullopt means the token's form IDs are relative to another master list.
std::optional<Members> token_members(const fo4::Plugin& plugin, const std::string& token) {
  const auto document = json::parse(token);
  if (document.at("masters") != master_names(plugin)) return std::nullopt;
  const auto outside_entry = {fo4::sig_indx, fo4::sig_qsdt, fo4::sig_qobj, fo4::sig_anam, fo4::sig_xxxx,
                              fo4::sig_edid, fo4::sig_vmad, fo4::sig_alst, fo4::sig_alls, fo4::sig_alcs};
  Members members;
  for (const auto& row : document.at("members")) {
    const auto name = row.at(0).get<std::string>();
    const auto signature = fo4::Signature::from_string(name);
    if (name.size() != 4 || std::find(outside_entry.begin(), outside_entry.end(), signature) != outside_entry.end()) {
      refuse_argument("saved log entry is not valid");
    }
    const auto bytes = row.at(1).get<std::vector<std::uint8_t>>();
    const auto* first = reinterpret_cast<const std::byte*>(bytes.data());
    members.push_back({signature, {first, first + bytes.size()}, row.at(2).get<bool>()});
  }
  return members;
}

Members without_log_text(Members members) {
  std::erase_if(members, [](const fo4::Subrecord& member) {
    return member.signature == fo4::sig_cnam || member.signature == fo4::sig_nam2;
  });
  return members;
}

bool same_apart_from_empty_text(Members a, Members b) {
  const auto empty_text = [](const fo4::Subrecord& member) {
    return (member.signature == fo4::sig_cnam || member.signature == fo4::sig_nam2) &&
           member.data == std::vector<std::byte>{std::byte{0}};
  };
  std::erase_if(a, empty_text);
  std::erase_if(b, empty_text);
  return same_members(a, b);
}

bool shows(const fo4::Subrecord& member, const std::string& text) {
  std::string raw(reinterpret_cast<const char*>(member.data.data()), member.data.size());
  if (!raw.empty() && raw.back() == '\0') raw.pop_back();
  return text == fo4::text::windows1252_to_utf8(raw) ||
         text == json::parse(json(raw).dump(-1, ' ', false, json::error_handler_t::replace)).get<std::string>();
}

void set_log_text(Members& members, fo4::Signature signature, const std::string& text, const char* what) {
  const auto found = std::find_if(members.begin(), members.end(),
                                  [&](const fo4::Subrecord& member) { return member.signature == signature; });
  if (found == members.end() ? text.empty() : shows(*found, text)) return;
  if (text.find('\0') != std::string::npos) refuse_argument(std::string(what) + " cannot contain a NUL");
  set_quest_log_member(members, signature, fo4::encode_zstring(stored_text(text.c_str(), what)));
}

std::optional<Members> overlay_log(const fo4::Plugin& plugin, Members members, const json& sent, std::string& why) {
  const auto text = sent.value("logText", std::string());
  if (plugin.header.tes4_flags.is_localized()) {
    std::uint32_t id = 0;
    char shown[16] = "";
    const auto found = std::find_if(members.begin(), members.end(),
                                    [](const fo4::Subrecord& member) { return member.signature == fo4::sig_cnam; });
    if (found != members.end() && found->data.size() == sizeof(id)) {
      std::memcpy(&id, found->data.data(), sizeof(id));
      std::snprintf(shown, sizeof(shown), "STR#%08X", static_cast<unsigned>(id));
    }
    const auto sent_id = sent.find("logTextId");
    if (text != shown || (sent_id != sent.end() && (shown[0] == '\0' || sent_id->get<std::uint32_t>() != id))) {
      why = "the text of a localized log entry cannot be changed";
      return std::nullopt;
    }
  } else {
    set_log_text(members, fo4::sig_cnam, text, "quest log text");
  }
  set_log_text(members, fo4::sig_nam2, sent.value("note", std::string()), "quest log note");

  const auto rows = sent.find("conditions");
  if (rows == sent.end() || rows->is_null()) return members;
  const auto run = fo4::serialize_ctda_run(radicle_c_condition::build_rows(*rows, plugin));
  const auto is_condition = [](const fo4::Subrecord& member) {
    return member.signature == fo4::sig_ctda || member.signature == fo4::sig_cis1 ||
           member.signature == fo4::sig_cis2;
  };
  const auto end = std::find_if_not(members.begin(), members.end(), is_condition);
  if (same_members(Members(members.begin(), end), run)) return members;
  std::vector<fo4::CtdaCondition> current;
  std::size_t consumed = 0;
  if (std::any_of(end, members.end(), is_condition) ||
      !forms::lossless_quest_log_entry_conditions(std::span(members.begin(), end), current, consumed)) {
    why = "this log entry has condition data that cannot be rewritten";
    return std::nullopt;
  }
  members.insert(members.erase(members.begin(), end), run.begin(), run.end());
  return members;
}

void write_stage_log(fo4::Plugin& value, const fo4::FormKey& quest, std::uint16_t stage_index, const json& sent) {
  if (!sent.is_array()) refuse_argument("expected a log entry array");
  auto stages = forms::decode_quest_stages(value, quest);
  const auto is_stage = [&](const forms::QuestStage& item) { return item.index == stage_index; };
  const auto stage = std::find_if(stages.stages.begin(), stages.stages.end(), is_stage);
  if (stage == stages.stages.end()) refuse_missing("quest has no stage with that index");
  if (std::count_if(stages.stages.begin(), stages.stages.end(), is_stage) > 1) {
    refuse_argument("quest has more than one stage with that index");
  }
  const auto& entries = stage->log_entries;
  const std::size_t before = entries.size();
  const std::size_t after = sent.size();

  std::vector<std::optional<Members>> tokens(after);
  std::vector<bool> has_conditions(after);
  bool stale = false;
  for (std::size_t j = 0; j < after; ++j) {
    const auto token = sent[j].find("native");
    if (token != sent[j].end() && !token->is_null()) {
      tokens[j] = token_members(value, token->get<std::string>());
      stale = stale || !tokens[j];
    }
    has_conditions[j] = sent[j].contains("conditions") && !sent[j]["conditions"].is_null();
  }
  if (stale && before != after) refuse_argument(k_stale_log_tokens);

  std::string why;
  const auto apply = [&](std::size_t j, Members base) {
    auto result = overlay_log(value, std::move(base), sent[j], why);
    if (!result) refuse_argument(why);
    forms::QuestLogEntry entry;
    entry.flags = sent[j].at("flags").get<std::uint8_t>();
    entry.members = std::move(*result);
    return entry;
  };
  const auto twins = [&](const Members& members) {
    return std::count_if(entries.begin(), entries.end(), [&](const forms::QuestLogEntry& item) {
      return same_apart_from_empty_text(item.members, members);
    });
  };

  std::vector<forms::QuestLogEntry> next;
  std::vector<std::size_t> kept(before, after);
  std::vector<bool> unsure(before);
  if (before == after) {
    std::vector<Members> stored;
    std::vector<Members> carried;
    for (std::size_t i = 0; i < before; ++i) {
      next.push_back(apply(i, entries[i].members));
      kept[i] = i;
      stored.push_back(entries[i].members);
      carried.push_back(overlay_log(value, tokens[i].value_or(entries[i].members), sent[i], why)
                            .value_or(entries[i].members));
    }
    if (!std::equal(carried.begin(), carried.end(), stored.begin(), same_members) &&
        std::is_permutation(carried.begin(), carried.end(), stored.begin(), same_members)) {
      refuse_argument("log entries cannot be reordered");
    }
    if (stale) {
      std::size_t edited = 0;
      for (std::size_t i = 0; i < before; ++i) {
        if (!same_members(without_log_text(next[i].members), without_log_text(entries[i].members))) {
          refuse_argument(k_stale_log_tokens);
        }
        if (next[i].flags != entries[i].flags || !same_members(next[i].members, entries[i].members)) ++edited;
      }
      if (edited > 1) refuse_argument(k_stale_log_tokens);
    }
  } else {
    const auto identifies = [&](std::size_t i, std::size_t j, bool exact) {
      if (after < before && !tokens[j] && !has_conditions[j]) return false;
      const auto result = overlay_log(value, tokens[j].value_or(Members{}), sent[j], why);
      if (!result) return false;
      return exact ? same_members(*result, entries[i].members)
                   : same_apart_from_empty_text(*result, entries[i].members);
    };
    const auto claimed_later = [&](std::size_t i, std::size_t j) {
      if (identifies(i, j, true)) return false;
      for (auto k = j + 1; k < after; ++k) {
        if (identifies(i, k, true)) return true;
      }
      return false;
    };
    std::size_t i = 0;
    for (std::size_t j = 0; j < after; ++j) {
      if (after < before) {
        while (i < before && !identifies(i, j, false)) ++i;
      }
      if (i < before && identifies(i, j, false) && (after < before || !claimed_later(i, j))) {
        if (after > before && !identifies(i, j, true)) {
          for (std::size_t k = 0; k < after; ++k) {
            if (k != j && tokens[k] && identifies(i, k, false)) unsure[i] = true;
          }
        }
        next.push_back(apply(j, entries[i].members));
        kept[i++] = j;
      } else if (after > before && (tokens[j] || has_conditions[j])) {
        next.push_back(apply(j, tokens[j].value_or(Members{})));
      } else {
        refuse_argument("cannot tell which log entries were kept; reopen the quest");
      }
    }
    if (after > before && i != before) refuse_argument("cannot tell which log entries were kept; reopen the quest");
  }

  const auto unchanged = std::equal(next.begin(), next.end(), entries.begin(), entries.end(),
                                    [](const forms::QuestLogEntry& a, const forms::QuestLogEntry& b) {
                                      return a.flags == b.flags && same_members(a.members, b.members);
                                    });
  if (unchanged) return;

  auto updated = value;
  if (before != after) {
    fo4::Record* record = nullptr;
    fo4::visit_records(updated, [&](fo4::Record& item) {
      if (item.form_key == quest && item.header.signature == fo4::sig_qust) record = &item;
    });
    if (record == nullptr) refuse_missing("plugin has no such record");
    for (auto& subrecord : record->subrecords) {
      if (subrecord.signature != fo4::sig_vmad) continue;
      const auto layout = fo4::inspect_quest_vmad(subrecord.data);
      if (layout.unparseable || layout.unsupported) {
        refuse_argument("the quest scripts cannot be read, so log entries cannot be added or removed");
      }
      for (const auto& fragment : layout.fragments) {
        const auto old = static_cast<std::size_t>(fragment.stage_index);
        if (fragment.stage != stage_index || old >= before) continue;
        const auto moved = kept[old];
        if (moved == after || unsure[old] || ((after < before || moved != old) && twins(entries[old].members) > 1)) {
          refuse_argument("a script fragment is bound to this log entry");
        }
        const auto index = static_cast<std::int32_t>(moved);
        std::memcpy(subrecord.data.data() + fragment.stage_index_offset, &index, sizeof(index));
      }
    }
  }
  stage->log_entries = std::move(next);
  forms::write_quest_stages(updated, quest, stages);
  value = std::move(updated);
}

forms::QuestObjective& find_objective(forms::QuestObjectives& objectives, uint16_t index) {
  const auto found = std::find_if(objectives.objectives.begin(), objectives.objectives.end(),
                                  [&](const forms::QuestObjective& item) { return item.index == index; });
  if (found == objectives.objectives.end()) refuse_missing("quest has no objective with that index");
  return *found;
}

void alias_fill(forms::QuestAliasFill& fill, const radicle_quest_alias_input& input) {
  using namespace forms;
  const auto alias = [&] {
    if (!input.has_fill_alias) refuse_argument("fill_alias is required for this fill type");
    return input.fill_alias;
  };
  switch (input.fill_type) {
    case RADICLE_QUEST_FILL_NONE:
      fill.emplace<std::monostate>();
      return;
    case RADICLE_QUEST_FILL_SPECIFIC_REFERENCE:
      fill.emplace<QuestSpecificReferenceFill>(optional_key(input.target));
      return;
    case RADICLE_QUEST_FILL_UNIQUE_ACTOR:
      fill.emplace<QuestUniqueActorFill>(required_key(input.target, "target"));
      return;
    case RADICLE_QUEST_FILL_LOCATION_ALIAS_REFERENCE: {
      const auto id = alias();
      fill.emplace<QuestLocationAliasReferenceFill>(id, required_key(input.secondary_target, "secondary_target"));
      return;
    }
    case RADICLE_QUEST_FILL_EXTERNAL_ALIAS_REFERENCE: {
      auto target = optional_key(input.target);
      fill.emplace<QuestExternalAliasReferenceFill>(std::move(target), alias());
      return;
    }
    case RADICLE_QUEST_FILL_CREATE_REFERENCE: {
      const auto value = alias();
      if (value < INT16_MIN || value > INT16_MAX) refuse_argument("create reference alias does not fit 16 bits");
      fill.emplace<QuestCreateReferenceFill>(optional_key(input.target), static_cast<std::int16_t>(value),
                                             input.create_mode, input.level);
      return;
    }
    case RADICLE_QUEST_FILL_MATCHING_NEAR_ALIAS: {
      auto& matching = fill.emplace<QuestFindMatchingReferenceFill>();
      matching.selector.emplace<QuestMatchingReferenceNearAlias>(alias(), input.near_type);
      return;
    }
    case RADICLE_QUEST_FILL_MATCHING_REFERENCE_EVENT: {
      auto& matching = fill.emplace<QuestFindMatchingReferenceFill>();
      matching.selector.emplace<QuestMatchingReferenceEvent>(input.event, input.event_data);
      return;
    }
    case RADICLE_QUEST_FILL_MATCHING_CLOSEST: {
      auto& matching = fill.emplace<QuestFindMatchingReferenceFill>();
      matching.selector.emplace<QuestMatchingReferenceClosest>(alias());
      return;
    }
    case RADICLE_QUEST_FILL_SPECIFIC_LOCATION:
      fill.emplace<QuestSpecificLocationFill>(required_key(input.target, "target"));
      return;
    case RADICLE_QUEST_FILL_REFERENCE_ALIAS_LOCATION: {
      const auto id = alias();
      fill.emplace<QuestReferenceAliasLocationFill>(id, optional_key(input.secondary_target));
      return;
    }
    case RADICLE_QUEST_FILL_EXTERNAL_ALIAS_LOCATION:
      fill.emplace<QuestExternalAliasLocationFill>(optional_key(input.target),
                                                    input.has_fill_alias ? std::optional(input.fill_alias) : std::nullopt);
      return;
    case RADICLE_QUEST_FILL_MATCHING_LOCATION_EVENT:
      fill.emplace<QuestFindMatchingLocationFill>(input.event, input.event_data);
      return;
  }
  refuse_argument("unsupported alias fill type");
}

forms::QuestAliasCreation alias_creation(const radicle_quest_alias_input& input, std::string& name_storage) {
  if (input.kind != RADICLE_QUEST_ALIAS_REFERENCE && input.kind != RADICLE_QUEST_ALIAS_LOCATION &&
      input.kind != RADICLE_QUEST_ALIAS_COLLECTION) {
    refuse_argument("unsupported alias kind");
  }
  if (input.collection_entry_count != 0 && input.collection_entries == nullptr) {
    refuse_argument("collection_entries is required when collection_entry_count is not zero");
  }
  forms::QuestAliasCreation creation;
  creation.kind = static_cast<forms::QuestAliasKind>(input.kind);
  creation.id = input.id;
  if (input.name != nullptr) {
    name_storage = stored_text(input.name, "alias name");
    creation.name = std::string_view(name_storage);
  }
  creation.flags = input.flags;
  if (input.has_force_into_alias) creation.force_into_alias = input.force_into_alias;
  if (input.has_closest_to_alias) creation.closest_to_alias = input.closest_to_alias;
  alias_fill(creation.fill, input);
  for (size_t i = 0; i < input.collection_entry_count; ++i) {
    const auto& entry = input.collection_entries[i];
    creation.collection_entries.push_back(
        {entry.id, entry.has_max_initial_fill_count ? std::optional(entry.max_initial_fill_count) : std::nullopt});
  }
  return creation;
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_add_quest_stage(radicle_plugin* plugin, radicle_form_key key, uint16_t index,
                                              uint8_t flags) {
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    forms::QuestStage stage;
    stage.index = index;
    stage.flags = flags;
    forms::add_quest_stage(value, quest, stage);
  });
}

radicle_status radicle_plugin_set_quest_stage_flags(radicle_plugin* plugin, radicle_form_key key, uint16_t index,
                                                    uint8_t flags) {
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    auto stages = forms::decode_quest_stages(value, quest);
    const auto found = std::find_if(stages.stages.begin(), stages.stages.end(),
                                    [&](const forms::QuestStage& stage) { return stage.index == index; });
    if (found == stages.stages.end()) refuse_missing("quest has no stage with that index");
    found->flags = flags;
    forms::write_quest_stages(value, quest, stages);
  });
}

radicle_status radicle_plugin_remove_quest_stage(radicle_plugin* plugin, radicle_form_key key, uint16_t index) {
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    if (!forms::remove_quest_stage(value, quest, index)) refuse_missing("quest has no stage with that index");
  });
}

radicle_status radicle_plugin_reorder_quest_stage(radicle_plugin* plugin, radicle_form_key key, uint16_t index,
                                                  size_t to) {
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    if (!forms::reorder_quest_stage(value, quest, index, to)) refuse_missing("quest has no stage with that index");
  });
}

radicle_status radicle_plugin_set_quest_log_entry(radicle_plugin* plugin, radicle_form_key key,
                                                  uint16_t stage_index, size_t log_index, uint8_t flags,
                                                  radicle_name_kind text_kind, const char* text,
                                                  uint32_t text_string_id, const char* note) {
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    auto stages = forms::decode_quest_stages(value, quest);
    const auto stage = std::find_if(stages.stages.begin(), stages.stages.end(),
                                    [&](const forms::QuestStage& item) { return item.index == stage_index; });
    if (stage == stages.stages.end()) refuse_missing("quest has no stage with that index");
    if (log_index >= stage->log_entries.size()) refuse_missing("quest stage has no log entry at that index");

    auto& entry = stage->log_entries[log_index];
    entry.flags = flags;
    if (auto replacement = localized_text(value, text_kind, text, text_string_id, "quest log text")) {
      set_quest_log_member(entry.members, fo4::sig_cnam, fo4::schema::write_localized_string(*replacement));
      entry.log_text = std::move(replacement);
    }
    if (note != nullptr) {
      auto stored = stored_text(note, "quest log note");
      set_quest_log_member(entry.members, fo4::sig_nam2, fo4::encode_zstring(stored));
      entry.note = std::move(stored);
    }
    forms::write_quest_stages(value, quest, stages);
  });
}

radicle_status radicle_plugin_add_quest_log_entry(radicle_plugin* plugin, radicle_form_key key,
                                                  uint16_t stage_index, uint8_t flags,
                                                  radicle_name_kind text_kind, const char* text,
                                                  uint32_t text_string_id, const char* note) {
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    auto stages = forms::decode_quest_stages(value, quest);
    const auto stage = std::find_if(stages.stages.begin(), stages.stages.end(),
                                    [&](const forms::QuestStage& item) { return item.index == stage_index; });
    if (stage == stages.stages.end()) refuse_missing("quest has no stage with that index");

    forms::QuestLogEntry entry;
    entry.flags = flags;
    if (auto text_value = localized_text(value, text_kind, text, text_string_id, "quest log text")) {
      entry.log_text = *text_value;
    }
    if (note != nullptr) entry.note = stored_text(note, "quest log note");
    if (entry.note.has_value()) {
      entry.members.push_back(fo4::Subrecord{fo4::sig_nam2, fo4::encode_zstring(*entry.note), false});
    }
    if (entry.log_text.has_value()) {
      entry.members.push_back(fo4::Subrecord{fo4::sig_cnam,
                                            fo4::schema::write_localized_string(*entry.log_text), false});
    }
    stage->log_entries.push_back(std::move(entry));
    forms::write_quest_stages(value, quest, stages);
  });
}

radicle_status radicle_plugin_quest_log_tokens(radicle_plugin* plugin, radicle_form_key key, uint8_t** out_text,
                                               size_t* out_size) {
  if (out_text == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_text and out_size are required");
  }
  *out_text = nullptr;
  *out_size = 0;
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    auto rows = json::array();
    for (const auto& stage : forms::decode_quest_stages(value, quest).stages) {
      auto logs = json::array();
      for (const auto& entry : stage.log_entries) logs.push_back(log_token(value, entry.members));
      rows.push_back({{"index", stage.index}, {"logs", logs}});
    }
    const auto status = copy_json(json{{"stages", rows}}, out_text, out_size);
    if (status != RADICLE_STATUS_OK) throw Refusal{status, "cannot copy the quest log tokens"};
  });
}

radicle_status radicle_plugin_set_quest_stage_log(radicle_plugin* plugin, radicle_form_key key, uint16_t stage_index,
                                                  const char* entries_json) {
  if (entries_json == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "entries_json is required");
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    write_stage_log(value, quest, stage_index, json::parse(entries_json));
  });
}

radicle_status radicle_plugin_add_quest_objective(radicle_plugin* plugin, radicle_form_key key, uint16_t index,
                                                  uint32_t flags, radicle_name_kind text_kind, const char* text,
                                                  uint32_t text_string_id) {
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    forms::QuestObjective objective;
    objective.index = index;
    objective.flags = flags;
    objective.display_text = localized_text(value, text_kind, text, text_string_id, "objective text");
    forms::add_quest_objective(value, quest, objective);
  });
}

radicle_status radicle_plugin_set_quest_objective(radicle_plugin* plugin, radicle_form_key key, uint16_t index,
                                                  uint32_t flags, radicle_name_kind text_kind, const char* text,
                                                  uint32_t text_string_id) {
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    auto objectives = forms::decode_quest_objectives(value, quest);
    auto& objective = find_objective(objectives, index);
    objective.flags = flags;
    if (auto replacement = localized_text(value, text_kind, text, text_string_id, "objective text")) {
      objective.display_text = std::move(replacement);
    }
    forms::write_quest_objectives(value, quest, objectives);
  });
}

radicle_status radicle_plugin_remove_quest_objective(radicle_plugin* plugin, radicle_form_key key, uint16_t index) {
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    if (!forms::remove_quest_objective(value, quest, index)) refuse_missing("quest has no objective with that index");
  });
}

radicle_status radicle_plugin_reorder_quest_objective(radicle_plugin* plugin, radicle_form_key key, uint16_t index,
                                                      size_t to) {
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    if (!forms::reorder_quest_objective(value, quest, index, to)) {
      refuse_missing("quest has no objective with that index");
    }
  });
}

radicle_status radicle_plugin_add_quest_objective_target(radicle_plugin* plugin, radicle_form_key key,
                                                         uint16_t objective_index, int32_t alias, uint32_t flags,
                                                         radicle_form_key keyword) {
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    auto objectives = forms::decode_quest_objectives(value, quest);
    auto& objective = find_objective(objectives, objective_index);
    forms::QuestObjectiveTarget target;
    target.alias = alias;
    target.flags = flags;
    target.keyword = optional_key(keyword);
    objective.targets.push_back(std::move(target));
    forms::write_quest_objectives(value, quest, objectives);
  });
}

radicle_status radicle_plugin_set_quest_objective_target(radicle_plugin* plugin, radicle_form_key key,
                                                         uint16_t objective_index, size_t target_index,
                                                         int32_t alias, uint32_t flags,
                                                         radicle_form_key keyword) {
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    auto objectives = forms::decode_quest_objectives(value, quest);
    auto& objective = find_objective(objectives, objective_index);
    if (target_index >= objective.targets.size()) refuse_missing("objective has no target at that index");
    auto& target = objective.targets[target_index];
    target.alias = alias;
    target.flags = flags;
    target.keyword = optional_key(keyword);
    // Constraint: an unresolved keyword reads as absent, so an absent input must not clear it.
    if (target.keyword_unresolved && !target.keyword) {
      refuse_argument("the target keyword does not resolve and this change would clear it");
    }
    target.keyword_unresolved = false;
    forms::write_quest_objectives(value, quest, objectives);
  });
}

radicle_status radicle_plugin_remove_quest_objective_target(radicle_plugin* plugin, radicle_form_key key,
                                                            uint16_t objective_index, size_t target_index) {
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    auto objectives = forms::decode_quest_objectives(value, quest);
    auto& objective = find_objective(objectives, objective_index);
    if (target_index >= objective.targets.size()) refuse_missing("objective has no target at that index");
    objective.targets.erase(objective.targets.begin() + static_cast<std::ptrdiff_t>(target_index));
    forms::write_quest_objectives(value, quest, objectives);
  });
}

radicle_status radicle_plugin_add_quest_alias(radicle_plugin* plugin, radicle_form_key key,
                                              const radicle_quest_alias_input* alias) {
  if (alias == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "alias is required");
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    std::string name;
    forms::add_quest_alias(value, quest, alias_creation(*alias, name));
  });
}

radicle_status radicle_plugin_replace_quest_alias(radicle_plugin* plugin, radicle_form_key key, uint32_t alias_id,
                                                  const radicle_quest_alias_input* alias) {
  if (alias == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "alias is required");
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    std::string name;
    const auto creation = alias_creation(*alias, name);
    const auto aliases = forms::decode_quest_aliases(value, quest);
    const auto found = std::any_of(aliases.aliases.begin(), aliases.aliases.end(), [&](const forms::QuestAlias& item) {
      return item.id == alias_id;
    });
    if (!found) refuse_missing("quest has no alias with that id");
    forms::replace_quest_alias(value, quest, alias_id, creation);
  });
}

radicle_status radicle_plugin_remove_quest_alias(radicle_plugin* plugin, radicle_form_key key, uint32_t alias_id) {
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    if (!forms::remove_quest_alias(value, quest, alias_id)) refuse_missing("quest has no alias with that id");
  });
}

radicle_status radicle_plugin_reorder_quest_alias(radicle_plugin* plugin, radicle_form_key key, uint32_t alias_id,
                                                  size_t to) {
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    if (!forms::reorder_quest_alias(value, quest, alias_id, to)) refuse_missing("quest has no alias with that id");
  });
}

radicle_status radicle_plugin_set_quest_alias_packages(radicle_plugin* plugin, radicle_form_key key, uint32_t alias_id,
                                                       const radicle_form_key* packages, size_t package_count) {
  if (package_count != 0 && packages == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "packages is required when package_count is not zero");
  }
  return quest_edit(plugin, key, [&](fo4::Plugin& value, const fo4::FormKey& quest) {
    std::vector<fo4::FormKey> keys;
    keys.reserve(package_count);
    for (size_t i = 0; i < package_count; ++i) {
      const auto parsed = optional_key(packages[i]);
      if (!parsed) refuse_argument("each alias package must be a valid FormKey");
      keys.push_back(*parsed);
    }
    if (!forms::set_quest_alias_packages(value, quest, alias_id, keys)) {
      refuse_missing("quest has no alias with that id");
    }
  });
}

}
