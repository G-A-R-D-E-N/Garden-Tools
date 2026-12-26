#include "fo4/quest/structure.hpp"
#include "fo4/binary/raw.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include <algorithm>
#include <exception>
#include <map>
#include <new>
#include <span>
#include <stdexcept>
#include <string_view>
#include <utility>
#include "fo4/quest/runtime.hpp"
#include "fo4/core/signature.hpp"
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace fo4::quest {
namespace {

bool is(const Subrecord& member, std::string_view signature) {
  return member.signature == Signature::from_string(signature);
}

bool condition_member(const Subrecord& member) {
  return is(member, "CTDA") || is(member, "CIS1") || is(member, "CIS2");
}

void unsupported(QuestStructure& out, QuestScope scope, std::size_t primary,
                 std::size_t secondary, std::size_t member, Signature signature,
                 std::string reason) {
  out.unsupported.push_back({scope, primary, secondary, member, signature, std::move(reason)});
}

void conditions(QuestStructure& out, QuestScope scope, std::size_t primary,
                std::size_t secondary, std::span<const Subrecord> members,
                bool prefix_only = false, std::size_t prefix_size = 0) {
  QuestConditionList list{scope, primary, secondary, true, {}};
  std::size_t runs = 0;
  for (std::size_t i = 0; i < members.size();) {
    if (!condition_member(members[i])) {
      ++i;
      continue;
    }
    const auto begin = i;
    while (i < members.size() && condition_member(members[i])) ++i;
    ++runs;
    std::vector<CtdaCondition> parsed;
    std::size_t consumed = 0;
    const auto run = members.subspan(begin, i - begin);
    if ((prefix_only && begin != prefix_size) || !is(run.front(), "CTDA") ||
        !forms::lossless_quest_log_entry_conditions(run, parsed, consumed) ||
        consumed != run.size()) {
      list.supported = false;
      unsupported(out, scope, primary, secondary, begin, run.front().signature,
                  "condition run is out of scope order or is not losslessly decodable");
    } else {
      list.conditions = std::move(parsed);
    }
  }
  if (runs > 1) {
    list.supported = false;
    unsupported(out, scope, primary, secondary, 0, Signature::from_string("CTDA"),
                "scope contains more than one condition run");
  }
  if (!list.supported) list.conditions.clear();
  out.condition_lists.push_back(std::move(list));
}

void quest_conditions(QuestStructure& out, const Record& record) {
  const auto end = std::find_if(record.subrecords.begin(), record.subrecords.end(),
                               [](const Subrecord& member) {
                                 return is(member, "INDX") || is(member, "QOBJ") ||
                                        is(member, "ANAM");
                               });
  const auto prefix = std::span<const Subrecord>(record.subrecords.data(),
      static_cast<std::size_t>(end - record.subrecords.begin()));
  std::size_t boundary = prefix.size();
  std::size_t markers = 0;
  bool marker_empty = true;
  for (std::size_t i = 0; i < prefix.size(); ++i) {
    if (!is(prefix[i], "NEXT")) continue;
    boundary = i;
    ++markers;
    marker_empty = marker_empty && prefix[i].data.empty();
  }
  const bool has_conditions = std::any_of(prefix.begin(), prefix.end(), condition_member);
  if (markers > 1 || !marker_empty || (has_conditions && markers != 1)) {
    out.condition_lists.push_back({QuestScope::dialogue, 0, 0, false, {}});
    out.condition_lists.push_back({QuestScope::story_manager, 0, 0, false, {}});
    unsupported(out, QuestScope::dialogue, 0, 0, boundary, Signature::from_string("NEXT"),
                "quest condition ownership requires one empty NEXT boundary");
    return;
  }
  conditions(out, QuestScope::dialogue, 0, 0, prefix.first(boundary));
  conditions(out, QuestScope::story_manager, 0, 0,
             markers == 1 ? prefix.subspan(boundary + 1) : std::span<const Subrecord>{});
}

void validate_objective_flags(const Record& record) {
  bool objective = false;
  bool target = false;
  std::size_t flags = 0;
  for (const auto& member : record.subrecords) {
    if (is(member, "QOBJ") || is(member, "ANAM")) {
      if (objective && flags > 1) {
        throw forms::QuestError("objective allows at most one FNAM Flags member");
      }
      if (is(member, "ANAM")) return;
      objective = true;
      target = false;
      flags = 0;
    } else if (objective && is(member, "QSTA")) {
      target = true;
    } else if (objective && is(member, "FNAM")) {
      if (target) throw forms::QuestError("objective FNAM Flags follows a QSTA target");
      ++flags;
    }
  }
  if (objective && flags > 1) {
    throw forms::QuestError("objective allows at most one FNAM Flags member");
  }
}

void validate_alias_names(const forms::QuestAliases& aliases) {
  for (const auto& alias : aliases.aliases) {
    for (const auto& member : alias.subrecords) {
      if (!is(member, "ALID")) continue;
      if (!alias.name || member.data.size() != alias.name->size() + 1 ||
          member.data.back() != std::byte{0}) {
        throw forms::QuestError("alias name is not one exact NUL-terminated string");
      }
    }
  }
}

void project_stage_members(QuestStructure& out) {
  for (std::size_t s = 0; s < out.stages.stages.size(); ++s) {
    const auto& stage = out.stages.stages[s];
    for (std::size_t m = 0; m < stage.leading_members.size(); ++m) {
      unsupported(out, QuestScope::stages, s, 0, m, stage.leading_members[m].signature,
                  "stage leading member has no typed projection");
    }
    for (std::size_t e = 0; e < stage.log_entries.size(); ++e) {
      const auto& entry = stage.log_entries[e];
      conditions(out, QuestScope::log_entry, s, e, entry.members, true);
      for (std::size_t m = 0; m < entry.members.size(); ++m) {
        const auto& member = entry.members[m];
        if (!condition_member(member) && !is(member, "CNAM") && !is(member, "NAM2")) {
          unsupported(out, QuestScope::log_entry, s, e, m, member.signature,
                      "log entry member has no typed projection");
        }
      }
    }
  }
}

void project_target_members(QuestStructure& out) {
  for (std::size_t o = 0; o < out.objectives.objectives.size(); ++o) {
    const auto& objective = out.objectives.objectives[o];
    for (std::size_t t = 0; t < objective.targets.size(); ++t) {
      const auto& members = objective.targets[t].subrecords;
      conditions(out, QuestScope::objective_target, o, t, members, true);
      if (objective.targets[t].keyword_unresolved) {
        unsupported(out, QuestScope::objective_target, o, t, 0, Signature::from_string("QSTA"),
                    "objective target link is unresolved");
      }
      for (std::size_t m = 0; m < members.size(); ++m) {
        if (!condition_member(members[m])) {
          unsupported(out, QuestScope::objective_target, o, t, m, members[m].signature,
                      "objective target member has no typed projection");
        }
      }
    }
  }
}

void project_alias_members(QuestStructure& out) {
  constexpr std::string_view known_alias_members[] = {
      "ALST", "ALLS", "ALCS", "ALMI", "ALID", "FNAM", "ALFI", "ALFR", "ALUA",
      "ALFA", "ALRT", "ALEQ", "ALEA", "ALCO", "ALCA", "ALCL", "ALNA", "ALNT",
      "ALFE", "ALFD", "ALCC", "ALFL", "KNAM", "ALED", "KSIZ", "KWDA", "COCT",
      "CNTO", "COED", "SPOR", "OCOR", "GWOR", "ECOR", "ALLA", "ALDN", "ALFV",
      "ALDI", "ALSP", "ALFC", "ALPC", "VTCK"};
  for (std::size_t a = 0; a < out.aliases.aliases.size(); ++a) {
    const auto& alias = out.aliases.aliases[a];
    constexpr std::string_view prefix_members[] = {
        "ALCS", "ALMI", "ALST", "ALLS", "ALID", "FNAM", "ALFI", "ALFR", "ALUA", "ALFA", "ALRT",
        "ALEQ", "ALEA", "ALCO", "ALCA", "ALCL", "ALNA", "ALNT", "ALFE", "ALFD",
        "ALFL", "KNAM"};
    const auto is_prefix = [&](const Subrecord& member) {
      return (alias.kind != forms::QuestAliasKind::location && is(member, "ALCC")) ||
          std::any_of(std::begin(prefix_members), std::end(prefix_members),
                      [&](std::string_view name) { return is(member, name); });
    };
    const auto prefix_end = std::find_if(alias.subrecords.begin(), alias.subrecords.end(),
                                         [&](const auto& member) { return !is_prefix(member); });
    const auto prefix_size = static_cast<std::size_t>(prefix_end - alias.subrecords.begin());
    const bool prefix_closed = std::none_of(prefix_end, alias.subrecords.end(), is_prefix);
    conditions(out, QuestScope::alias, a, 0, alias.subrecords, true,
               prefix_closed ? prefix_size : alias.subrecords.size());
    for (const auto signature : alias.unresolved_links) {
      unsupported(out, QuestScope::alias, a, 0, 0, signature, "alias link is unresolved");
    }
    for (std::size_t m = 0; m < alias.subrecords.size(); ++m) {
      const auto& member = alias.subrecords[m];
      if (condition_member(member)) continue;
      if (std::none_of(std::begin(known_alias_members), std::end(known_alias_members),
                       [&](std::string_view name) { return is(member, name); })) {
        unsupported(out, QuestScope::alias, a, 0, m, member.signature,
                    "alias member has no typed projection");
      }
    }
  }
}

template <typename Source>
QuestStructure decode_structure(const Source& source, const FormKey& quest, const Record* record) {
  if (!record) throw std::out_of_range("QUST record not found: " + quest.to_string());
  if (record->header.signature != Signature::from_string("QUST")) {
    throw std::invalid_argument("record is not QUST: " + quest.to_string());
  }
  QuestStructure out;
  const auto family = [&](QuestScope scope, auto&& decode) {
    try {
      decode();
      return true;
    } catch (const std::bad_alloc&) {
      throw;
    } catch (const std::exception& error) {
      unsupported(out, scope, 0, 0, 0, Signature{}, error.what());
      return false;
    }
  };
  out.stages_supported = family(QuestScope::stages, [&] { out.stages = forms::decode_quest_stages(source, quest); });
  out.objectives_supported = family(QuestScope::objectives, [&] {
    validate_objective_flags(*record);
    out.objectives = forms::decode_quest_objectives(source, quest);
  });
  out.aliases_supported = family(QuestScope::aliases, [&] {
    auto aliases = forms::decode_quest_aliases(source, quest);
    validate_alias_names(aliases);
    out.aliases = std::move(aliases);
  });
  quest_conditions(out, *record);
  project_stage_members(out);
  project_target_members(out);
  project_alias_members(out);
  return out;
}

}  // namespace

QuestStructure read_quest_structure(const Plugin& plugin, const FormKey& quest) {
  return decode_structure(plugin, quest, find_record(plugin, quest));
}

QuestStructure read_quest_structure(const RecordIndex& index, const FormKey& quest) {
  return decode_structure(index, quest, index.find(quest));
}

namespace {

bool is_story_manager_signature(Signature signature) {
  return signature == Signature::from_string("SMBN") ||
         signature == Signature::from_string("SMQN") ||
         signature == Signature::from_string("SMEN");
}

StoryManagerNodeKind story_manager_kind(Signature signature) {
  if (signature == Signature::from_string("SMBN")) return StoryManagerNodeKind::branch;
  if (signature == Signature::from_string("SMQN")) return StoryManagerNodeKind::quest;
  if (signature == Signature::from_string("SMEN")) return StoryManagerNodeKind::event;
  throw std::invalid_argument("record is not a Story Manager node: " + signature.to_string());
}

bool exact_zstring(std::span<const std::byte> data, std::string& out) {
  if (data.empty() || data.back() != std::byte{0}) return false;
  for (std::size_t i = 0; i + 1 < data.size(); ++i) {
    if (data[i] == std::byte{0}) return false;
  }
  out.assign(reinterpret_cast<const char*>(data.data()), data.size() - 1);
  return true;
}

std::uint32_t require_u32(const Subrecord& subrecord, std::string_view label) {
  if (subrecord.data.size() != 4) {
    throw std::runtime_error(std::string(label) + " must be exactly 4 bytes");
  }
  return binary::raw::read_u32(subrecord.data, 0);
}

float require_f32(const Subrecord& subrecord, std::string_view label) {
  if (subrecord.data.size() != 4) {
    throw std::runtime_error(std::string(label) + " must be exactly 4 bytes");
  }
  return binary::raw::read_f32(subrecord.data, 0);
}

std::optional<FormKey> resolve_optional_link(const Subrecord& subrecord,
                                             const PluginFormIdContext& context,
                                             std::string_view label,
                                             std::size_t& unresolved_count) {
  const auto raw = RawFormId{require_u32(subrecord, label)};
  if (raw.is_null()) return std::nullopt;
  try {
    return resolve_plugin_form_id(raw, context);
  } catch (const FormIdError&) {
    ++unresolved_count;
    return std::nullopt;
  }
}

StoryManagerNode decode_story_manager_record(const Plugin& plugin, const Record& record) {
  StoryManagerNode node;
  node.key = record.form_key;
  node.kind = story_manager_kind(record.header.signature);
  const auto context = plugin_form_id_context(plugin);

  bool saw_edid = false;
  bool saw_pnam = false;
  bool saw_snam = false;
  bool saw_citc = false;
  std::uint32_t declared_conditions = 0;
  bool saw_dnam = false;
  bool saw_xnam = false;
  bool saw_enam = false;
  bool saw_mnam = false;
  bool saw_hnam = false;
  bool saw_qnam = false;
  std::uint32_t declared_quests = 0;
  std::size_t seen_quests = 0;

  bool in_conditions = false;
  bool conditions_closed = false;
  bool saw_cis1 = false;
  bool saw_cis2 = false;

  bool has_active_quest = false;
  bool active_quest_resolved = false;
  bool active_quest_has_rnam = false;

  for (const auto& sub : record.subrecords) {
    const bool is_cond = is(sub, "CTDA") || is(sub, "CIS1") || is(sub, "CIS2");
    if (is_cond) {
      if (conditions_closed) {
        throw std::runtime_error("Story Manager node contains multiple condition runs");
      }
      in_conditions = true;
    } else if (in_conditions) {
      in_conditions = false;
      conditions_closed = true;
    }

    if (!is(sub, "NNAM") && !is(sub, "FNAM") && !is(sub, "RNAM")) {
      has_active_quest = false;
      active_quest_resolved = false;
      active_quest_has_rnam = false;
    }

    if (is(sub, "EDID")) {
      if (saw_edid) throw std::runtime_error("Story Manager node contains duplicate EDID");
      if (!exact_zstring(sub.data, node.editor_id)) {
        throw std::runtime_error("Story Manager node EDID is not a valid NUL-terminated string");
      }
      saw_edid = true;
    } else if (is(sub, "PNAM")) {
      if (saw_pnam) throw std::runtime_error("Story Manager node contains duplicate PNAM");
      node.parent_node = resolve_optional_link(sub, context, "Story Manager PNAM", node.unresolved_link_count);
      saw_pnam = true;
    } else if (is(sub, "SNAM")) {
      if (saw_snam) throw std::runtime_error("Story Manager node contains duplicate SNAM");
      node.previous_node = resolve_optional_link(sub, context, "Story Manager SNAM", node.unresolved_link_count);
      saw_snam = true;
    } else if (is(sub, "CITC")) {
      if (saw_citc) throw std::runtime_error("Story Manager node contains duplicate CITC");
      declared_conditions = require_u32(sub, "Story Manager CITC");
      saw_citc = true;
    } else if (is(sub, "CTDA")) {
      try {
        node.conditions.push_back(parse_ctda_condition(sub.data));
      } catch (const std::exception& error) {
        throw std::runtime_error(std::string("Story Manager CTDA decode failed: ") + error.what());
      }
      saw_cis1 = false;
      saw_cis2 = false;
    } else if (is(sub, "CIS1")) {
      if (node.conditions.empty() || saw_cis1) {
        throw std::runtime_error("Story Manager CIS1 is orphaned or duplicated");
      }
      std::string text;
      if (!exact_zstring(sub.data, text)) {
        throw std::runtime_error("Story Manager CIS1 is not a valid NUL-terminated string");
      }
      node.conditions.back().parameter1_string = std::move(text);
      saw_cis1 = true;
    } else if (is(sub, "CIS2")) {
      if (node.conditions.empty() || saw_cis2) {
        throw std::runtime_error("Story Manager CIS2 is orphaned or duplicated");
      }
      std::string text;
      if (!exact_zstring(sub.data, text)) {
        throw std::runtime_error("Story Manager CIS2 is not a valid NUL-terminated string");
      }
      node.conditions.back().parameter2_string = std::move(text);
      saw_cis2 = true;
    } else if (is(sub, "DNAM")) {
      if (saw_dnam) throw std::runtime_error("Story Manager node contains duplicate DNAM");
      node.flags = require_u32(sub, "Story Manager DNAM");
      saw_dnam = true;
    } else if (is(sub, "XNAM")) {
      if (saw_xnam) throw std::runtime_error("Story Manager node contains duplicate XNAM");
      node.max_concurrent_quests = require_u32(sub, "Story Manager XNAM");
      saw_xnam = true;
    } else if (is(sub, "ENAM")) {
      if (node.kind != StoryManagerNodeKind::event) {
        throw std::runtime_error("ENAM is only valid on SMEN records");
      }
      if (saw_enam) throw std::runtime_error("SMEN contains duplicate ENAM");
      node.event_type = require_u32(sub, "SMEN ENAM");
      saw_enam = true;
    } else if (is(sub, "MNAM")) {
      if (node.kind != StoryManagerNodeKind::quest) {
        throw std::runtime_error("MNAM is only valid on SMQN records");
      }
      if (saw_mnam) throw std::runtime_error("SMQN contains duplicate MNAM");
      node.num_quests_to_run = require_u32(sub, "SMQN MNAM");
      saw_mnam = true;
    } else if (is(sub, "HNAM")) {
      if (node.kind != StoryManagerNodeKind::quest) {
        throw std::runtime_error("HNAM is only valid on SMQN records");
      }
      if (saw_hnam) throw std::runtime_error("SMQN contains duplicate HNAM");
      node.hours_until_reset = require_f32(sub, "SMQN HNAM");
      saw_hnam = true;
    } else if (is(sub, "QNAM")) {
      if (node.kind != StoryManagerNodeKind::quest) {
        throw std::runtime_error("QNAM is only valid on SMQN records");
      }
      if (saw_qnam) throw std::runtime_error("SMQN contains duplicate QNAM");
      declared_quests = require_u32(sub, "SMQN QNAM");
      saw_qnam = true;
    } else if (is(sub, "NNAM")) {
      if (node.kind != StoryManagerNodeKind::quest) {
        throw std::runtime_error("NNAM is only valid on SMQN records");
      }
      const auto raw = RawFormId{require_u32(sub, "SMQN NNAM")};
      if (raw.is_null()) {
        throw std::runtime_error("SMQN NNAM must not be a null FormID");
      }
      ++seen_quests;
      has_active_quest = true;
      active_quest_has_rnam = false;
      try {
        node.quests.push_back({resolve_plugin_form_id(raw, context), std::nullopt});
        active_quest_resolved = true;
      } catch (const FormIdError&) {
        ++node.unresolved_link_count;
        active_quest_resolved = false;
      }
    } else if (is(sub, "FNAM")) {
      if (node.kind != StoryManagerNodeKind::quest) {
        throw std::runtime_error("FNAM is only valid on SMQN records");
      }
      if (!has_active_quest) {
        throw std::runtime_error("SMQN FNAM must follow an NNAM subrecord");
      }
    } else if (is(sub, "RNAM")) {
      if (node.kind != StoryManagerNodeKind::quest) {
        throw std::runtime_error("RNAM is only valid on SMQN records");
      }
      if (!has_active_quest || active_quest_has_rnam) {
        throw std::runtime_error("SMQN RNAM must immediately follow one NNAM subrecord");
      }
      const float hours = require_f32(sub, "SMQN RNAM");
      if (active_quest_resolved) {
        node.quests.back().hours_until_reset = hours;
      }
      active_quest_has_rnam = true;
    } else {
      throw std::runtime_error("unexpected Story Manager subrecord: " + sub.signature.to_string());
    }
  }

  if (saw_citc && declared_conditions != node.conditions.size()) {
    throw std::runtime_error("Story Manager CITC count does not match CTDA count");
  }
  if (saw_qnam && declared_quests != seen_quests) {
    throw std::runtime_error("SMQN QNAM count does not match NNAM count");
  }
  return node;
}

std::vector<std::size_t> order_siblings(const std::vector<StoryManagerTreeNode>& nodes,
                                        std::vector<std::size_t> group) {
  const auto key_less = [&](std::size_t a, std::size_t b) {
    return nodes[a].node.key < nodes[b].node.key;
  };
  std::sort(group.begin(), group.end(), key_less);

  std::map<FormKey, std::size_t> group_index;
  for (const auto idx : group) {
    group_index.emplace(nodes[idx].node.key, idx);
  }

  std::map<FormKey, std::vector<std::size_t>> next_by_prev;
  std::vector<std::size_t> heads;
  for (const auto idx : group) {
    const auto& prev = nodes[idx].node.previous_node;
    if (!prev || prev == nodes[idx].node.key || group_index.find(*prev) == group_index.end()) {
      heads.push_back(idx);
    } else {
      next_by_prev[*prev].push_back(idx);
    }
  }

  std::vector<std::size_t> ordered;
  ordered.reserve(group.size());
  std::vector<bool> visited(nodes.size(), false);

  const auto walk = [&](std::size_t start) {
    std::vector<std::size_t> stack;
    stack.push_back(start);
    while (!stack.empty()) {
      const auto current = stack.back();
      stack.pop_back();
      if (visited[current]) continue;
      visited[current] = true;
      ordered.push_back(current);
      const auto found = next_by_prev.find(nodes[current].node.key);
      if (found != next_by_prev.end()) {
        for (auto it = found->second.rbegin(); it != found->second.rend(); ++it) {
          if (!visited[*it]) stack.push_back(*it);
        }
      }
    }
  };

  for (const auto head : heads) walk(head);
  for (const auto idx : group) {
    if (!visited[idx]) walk(idx);
  }
  return ordered;
}

}

StoryManagerNode read_story_manager_node(const Plugin& plugin, const FormKey& node) {
  const auto* record = find_record(plugin, node);
  if (record == nullptr) {
    throw std::out_of_range("Story Manager record not found: " + node.to_string());
  }
  if (!is_story_manager_signature(record->header.signature)) {
    throw std::invalid_argument("record is not SMBN, SMQN, or SMEN: " + node.to_string());
  }
  return decode_story_manager_record(plugin, *record);
}

StoryManagerTree build_story_manager_tree(std::vector<StoryManagerTreeNode> entries) {
  std::sort(entries.begin(), entries.end(), [](const StoryManagerTreeNode& a, const StoryManagerTreeNode& b) {
    return a.node.key < b.node.key;
  });

  StoryManagerTree tree;
  tree.nodes = std::move(entries);

  std::map<FormKey, std::size_t> by_key;
  for (std::size_t i = 0; i < tree.nodes.size(); ++i) {
    tree.nodes[i].parent_index = k_story_manager_no_index;
    tree.nodes[i].children.clear();
    by_key.emplace(tree.nodes[i].node.key, i);
  }

  std::vector<std::size_t> raw_roots;
  std::vector<std::vector<std::size_t>> raw_children(tree.nodes.size());
  for (std::size_t i = 0; i < tree.nodes.size(); ++i) {
    const auto& parent = tree.nodes[i].node.parent_node;
    if (parent) {
      const auto found = by_key.find(*parent);
      if (found != by_key.end() && found->second != i) {
        tree.nodes[i].parent_index = found->second;
        raw_children[found->second].push_back(i);
        continue;
      }
    }
    raw_roots.push_back(i);
  }

  tree.roots = order_siblings(tree.nodes, std::move(raw_roots));
  for (std::size_t i = 0; i < tree.nodes.size(); ++i) {
    if (!raw_children[i].empty()) {
      tree.nodes[i].children = order_siblings(tree.nodes, std::move(raw_children[i]));
    }
  }
  return tree;
}

StoryManagerTree read_story_manager_tree(const Plugin& plugin) {
  std::vector<StoryManagerTreeNode> entries;
  const std::string source_name(plugin.key.filename());
  visit_records(plugin, [&](const Record& record) {
    if (!is_story_manager_signature(record.header.signature)) return;
    StoryManagerTreeNode entry;
    entry.node = decode_story_manager_record(plugin, record);
    entry.source_plugin = source_name;
    entries.push_back(std::move(entry));
  });
  return build_story_manager_tree(std::move(entries));
}

}


// --- merged from runtime.cpp ---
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

