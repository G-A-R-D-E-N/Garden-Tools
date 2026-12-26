#include "fo4/c_api_quest.h"
#include "fo4/c_api_schema.h"

#include "../core/c_api_env_internal.hpp"

#include "fo4/quest/runtime.hpp"
#include "fo4/quest/structure.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/editor_schemas.hpp"
#include "fo4/schema/record_flags.hpp"

#include <deque>
#include <type_traits>

// --- c_api_quest_structure.cpp ---
using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

namespace {

template <typename Cond, typename BytesFn>
radicle_quest_condition build_quest_condition(const Cond& condition, BytesFn&& to_bytes) {
  radicle_quest_condition row{};
  row.flags_byte = condition.flags_byte;
  row.comparison_raw = condition.comparison_raw;
  row.function = condition.function;
  row.unknown2 = condition.unknown2;
  row.param1 = condition.param1;
  row.param2 = condition.param2;
  row.run_on = condition.run_on;
  row.reference = condition.reference;
  row.unknown3 = condition.unknown3;
  row.parameter1_string = to_bytes(condition.parameter1_string, row.parameter1_size);
  row.parameter2_string = to_bytes(condition.parameter2_string, row.parameter2_size);
  return row;
}

}  // namespace

struct radicle_quest_structure {
  std::deque<std::string> strings;
  const char* editor_id{""};
  radicle_quest_text name{};
  std::vector<radicle_quest_stage> stages;
  std::vector<radicle_quest_log> logs;
  std::vector<radicle_quest_objective> objectives;
  std::vector<radicle_quest_target> targets;
  std::vector<radicle_quest_alias> aliases;
  std::vector<radicle_quest_collection_entry> collection_entries;
  std::vector<radicle_form_key> packages;
  std::vector<radicle_quest_alias_link> alias_links;
  std::vector<radicle_quest_condition_list> condition_lists;
  std::vector<radicle_quest_condition> conditions;
  std::vector<radicle_quest_unsupported> unsupported;
  radicle_quest_structure_view view{};

  const char* text(std::string_view bytes) {
    strings.emplace_back(bytes);
    return strings.back().c_str();
  }

  const uint8_t* bytes(const std::optional<std::string>& source, size_t& size) {
    size = source ? source->size() : 0;
    return source ? reinterpret_cast<const uint8_t*>(text(*source)) : nullptr;
  }

  const uint8_t* bytes(const std::optional<std::vector<std::byte>>& source, size_t& size) {
    size = source ? source->size() : 0;
    if (!source) return nullptr;
    const std::string_view chars(reinterpret_cast<const char*>(source->data()), source->size());
    return reinterpret_cast<const uint8_t*>(text(chars));
  }

  radicle_form_key key(const std::optional<fo4::FormKey>& source) {
    return source ? radicle_form_key{text(source->owner().filename()), source->local().value()}
                  : radicle_form_key{};
  }

  radicle_quest_text localized(const std::optional<fo4::schema::LocalizedString>& source) {
    radicle_quest_text out{};
    if (!source) return out;
    if (source->id) {
      out.kind = RADICLE_NAME_STRING_ID;
      out.string_id = *source->id;
    } else if (source->raw_id) {
      out.kind = RADICLE_NAME_MALFORMED;
      out.bytes = bytes(source->raw_id, out.size);
    } else {
      out.kind = RADICLE_NAME_INLINE;
      out.bytes = bytes(source->text, out.size);
    }
    return out;
  }

  void fill(radicle_quest_alias& row, const fo4::forms::QuestAliasFill& source) {
    using namespace fo4::forms;
    std::visit([&](const auto& value) {
      using T = std::decay_t<decltype(value)>;
      if constexpr (std::is_same_v<T, QuestSpecificReferenceFill>) {
        row.fill_type = RADICLE_QUEST_FILL_SPECIFIC_REFERENCE;
        row.target = key(value.reference);
      } else if constexpr (std::is_same_v<T, QuestUniqueActorFill>) {
        row.fill_type = RADICLE_QUEST_FILL_UNIQUE_ACTOR;
        row.target = key(value.actor);
      } else if constexpr (std::is_same_v<T, QuestLocationAliasReferenceFill>) {
        row.fill_type = RADICLE_QUEST_FILL_LOCATION_ALIAS_REFERENCE;
        row.has_fill_alias = 1;
        row.fill_alias = value.alias;
        row.secondary_target = key(value.reference_type);
      } else if constexpr (std::is_same_v<T, QuestExternalAliasReferenceFill>) {
        row.fill_type = RADICLE_QUEST_FILL_EXTERNAL_ALIAS_REFERENCE;
        row.target = key(value.quest);
        row.has_fill_alias = 1;
        row.fill_alias = value.alias;
      } else if constexpr (std::is_same_v<T, QuestCreateReferenceFill>) {
        row.fill_type = RADICLE_QUEST_FILL_CREATE_REFERENCE;
        row.target = key(value.object);
        row.has_fill_alias = 1;
        row.fill_alias = value.alias;
        row.create_mode = value.create_mode;
        row.level = value.level;
      } else if constexpr (std::is_same_v<T, QuestFindMatchingReferenceFill>) {
        std::visit([&](const auto& selector) {
          using S = std::decay_t<decltype(selector)>;
          if constexpr (std::is_same_v<S, QuestMatchingReferenceNearAlias>) {
            row.fill_type = RADICLE_QUEST_FILL_MATCHING_NEAR_ALIAS;
            row.has_fill_alias = 1;
            row.fill_alias = selector.alias;
            row.near_type = selector.type;
          } else if constexpr (std::is_same_v<S, QuestMatchingReferenceEvent>) {
            row.fill_type = RADICLE_QUEST_FILL_MATCHING_REFERENCE_EVENT;
            row.event = selector.event;
            row.event_data = selector.data;
          } else if constexpr (std::is_same_v<S, QuestMatchingReferenceClosest>) {
            row.fill_type = RADICLE_QUEST_FILL_MATCHING_CLOSEST;
            row.has_fill_alias = 1;
            row.fill_alias = selector.alias;
          }
        }, value.selector);
      } else if constexpr (std::is_same_v<T, QuestSpecificLocationFill>) {
        row.fill_type = RADICLE_QUEST_FILL_SPECIFIC_LOCATION;
        row.target = key(value.location);
      } else if constexpr (std::is_same_v<T, QuestReferenceAliasLocationFill>) {
        row.fill_type = RADICLE_QUEST_FILL_REFERENCE_ALIAS_LOCATION;
        row.has_fill_alias = 1;
        row.fill_alias = value.alias;
        row.secondary_target = key(value.keyword);
      } else if constexpr (std::is_same_v<T, QuestExternalAliasLocationFill>) {
        row.fill_type = RADICLE_QUEST_FILL_EXTERNAL_ALIAS_LOCATION;
        row.target = key(value.quest);
        row.has_fill_alias = value.alias.has_value();
        row.fill_alias = value.alias.value_or(0);
      } else if constexpr (std::is_same_v<T, QuestFindMatchingLocationFill>) {
        row.fill_type = RADICLE_QUEST_FILL_MATCHING_LOCATION_EVENT;
        row.event = value.event;
        row.event_data = value.data;
      }
    }, source);
  }

  void build_aliases(const fo4::quest::QuestStructure& source) {
    for (std::size_t i = 0; i < source.aliases.aliases.size(); ++i) {
      const auto& alias = source.aliases.aliases[i];
      radicle_quest_alias row{};
      row.kind = static_cast<radicle_quest_alias_kind>(alias.kind);
      row.id = alias.id;
      row.name = bytes(alias.name, row.name_size);
      row.has_flags = alias.flags.has_value();
      row.flags = alias.flags.value_or(0);
      row.has_force_into_alias = alias.force_into_alias.has_value();
      row.force_into_alias = alias.force_into_alias.value_or(0);
      row.has_closest_to_alias = alias.closest_to_alias.has_value();
      row.closest_to_alias = alias.closest_to_alias.value_or(0);
      row.fill_supported = alias.unresolved_links.empty() &&
          std::none_of(source.unsupported.begin(), source.unsupported.end(), [&](const auto& item) {
            return item.scope == fo4::quest::QuestScope::alias && item.primary == i &&
                   item.signature != fo4::sig_ctda &&
                   item.signature != fo4::Signature::from_string("CIS1") &&
                   item.signature != fo4::Signature::from_string("CIS2");
          });
      fill(row, alias.fill);
      row.has_level = row.fill_type == RADICLE_QUEST_FILL_CREATE_REFERENCE &&
          std::any_of(alias.subrecords.begin(), alias.subrecords.end(), [](const auto& member) {
        return member.signature == fo4::Signature::from_string("ALCL");
      });
      row.first_collection_entry = collection_entries.size();
      row.collection_entry_count = alias.collection_entries.size();
      for (const auto& entry : alias.collection_entries) {
        collection_entries.push_back({entry.id, static_cast<uint8_t>(entry.max_initial_fill_count.has_value()),
                                       entry.max_initial_fill_count.value_or(0)});
      }
      row.first_package = packages.size();
      row.package_count = alias.packages.size();
      for (const auto& package : alias.packages) packages.push_back(key(package));
      row.display_name = key(alias.display_name);
      row.first_link = alias_links.size();
      const auto link = [&](radicle_quest_alias_link_kind kind, const auto& form, int32_t value = 0) {
        radicle_quest_alias_link entry{};
        entry.kind = kind;
        entry.form = key(form);
        entry.value = value;
        alias_links.push_back(entry);
      };
      const auto optional_link = [&](radicle_quest_alias_link_kind kind, const auto& form) {
        if (form) link(kind, *form);
      };
      for (const auto& keyword : alias.keywords) link(RADICLE_QUEST_LINK_KEYWORD, keyword);
      for (const auto& item : alias.items) {
        link(RADICLE_QUEST_LINK_ITEM, item.item, item.count);
        if (!item.extra) continue;
        auto& entry = alias_links.back();
        entry.has_extra = 1;
        entry.owner = key(item.extra->owner);
        entry.global = key(item.extra->global);
        entry.has_required_rank = item.extra->required_rank.has_value();
        entry.required_rank = item.extra->required_rank.value_or(0);
        entry.item_condition = item.extra->item_condition;
      }
      for (const auto& spell : alias.spells) link(RADICLE_QUEST_LINK_SPELL, spell);
      for (const auto& faction : alias.factions) link(RADICLE_QUEST_LINK_FACTION, faction);
      for (const auto& linked : alias.linked_aliases) {
        link(RADICLE_QUEST_LINK_LINKED_ALIAS, linked.keyword, linked.alias);
      }
      optional_link(RADICLE_QUEST_LINK_SPECTATOR_OVERRIDE, alias.spectator_override);
      optional_link(RADICLE_QUEST_LINK_OBSERVE_DEAD_BODY_OVERRIDE, alias.observe_dead_body_override);
      optional_link(RADICLE_QUEST_LINK_GUARD_WARN_OVERRIDE, alias.guard_warn_override);
      optional_link(RADICLE_QUEST_LINK_COMBAT_OVERRIDE, alias.combat_override);
      optional_link(RADICLE_QUEST_LINK_FORCED_VOICE, alias.forced_voice);
      optional_link(RADICLE_QUEST_LINK_DEATH_ITEM, alias.death_item);
      optional_link(RADICLE_QUEST_LINK_VOICE_TYPES, alias.voice_types);
      row.link_count = alias_links.size() - row.first_link;
      aliases.push_back(row);
    }
  }

  void build(const fo4::Plugin& plugin, const fo4::quest::QuestStructure& source) {
    view.source_plugin = text(plugin.key.filename());
    view.stages_supported = source.stages_supported;
    view.objectives_supported = source.objectives_supported;
    view.aliases_supported = source.aliases_supported;
    for (const auto& stage : source.stages.stages) {
      const auto startup = (stage.flags & static_cast<std::uint8_t>(fo4::forms::QuestStageFlag::RunOnStart)) != 0;
      stages.push_back({stage.index, stage.flags, stage.unknown, static_cast<uint8_t>(startup), logs.size(),
                        stage.log_entries.size()});
      for (const auto& entry : stage.log_entries) {
        radicle_quest_log row{};
        row.flags = entry.flags;
        row.text = localized(entry.log_text);
        row.note = bytes(entry.note, row.note_size);
        logs.push_back(row);
      }
    }
    for (const auto& objective : source.objectives.objectives) {
      objectives.push_back({objective.index, objective.flags, localized(objective.display_text),
                            targets.size(), objective.targets.size()});
      for (const auto& target : objective.targets) {
        targets.push_back({target.alias, target.flags, key(target.keyword)});
      }
    }
    build_aliases(source);
    for (const auto& list : source.condition_lists) {
      condition_lists.push_back({static_cast<radicle_quest_scope>(list.scope), list.primary, list.secondary,
                                 static_cast<uint8_t>(list.supported), conditions.size(), list.conditions.size()});
      for (const auto& condition : list.conditions) {
        conditions.push_back(build_quest_condition(condition, [&](const auto& src, size_t& sz) {
          return bytes(src, sz);
        }));
      }
    }
    for (const auto& item : source.unsupported) {
      radicle_quest_unsupported row{};
      row.scope = static_cast<radicle_quest_scope>(item.scope);
      row.primary = item.primary;
      row.secondary = item.secondary;
      row.member = item.member;
      std::memcpy(row.signature, item.signature.bytes().data(), 4);
      row.reason = text(item.reason);
      unsupported.push_back(row);
    }
    view.stages = data_or_null(stages);
    view.stage_count = stages.size();
    view.logs = data_or_null(logs);
    view.log_count = logs.size();
    view.objectives = data_or_null(objectives);
    view.objective_count = objectives.size();
    view.targets = data_or_null(targets);
    view.target_count = targets.size();
    view.aliases = data_or_null(aliases);
    view.alias_count = aliases.size();
    view.collection_entries = data_or_null(collection_entries);
    view.collection_entry_count = collection_entries.size();
    view.condition_lists = data_or_null(condition_lists);
    view.condition_list_count = condition_lists.size();
    view.conditions = data_or_null(conditions);
    view.condition_count = conditions.size();
    view.unsupported = data_or_null(unsupported);
    view.unsupported_count = unsupported.size();
    view.packages = data_or_null(packages);
    view.package_count = packages.size();
    view.alias_links = data_or_null(alias_links);
    view.alias_link_count = alias_links.size();
  }
};

extern "C" {

radicle_status radicle_quest_structure_read(const radicle_plugin* plugin, const char* form_key,
                                            radicle_quest_structure** out_structure) {
  clear_error();
  if (out_structure) *out_structure = nullptr;
  if (!all_present(plugin, form_key, out_structure)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, form_key and out_structure are required");
  }
  return guarded("unknown exception while reading quest structure", [&] {
    fo4::FormKey key;
    try {
      key = fo4::FormKey::parse(form_key);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
    try {
      const auto source = fo4::quest::read_quest_structure(plugin->value, key);
      auto result = std::make_unique<radicle_quest_structure>();
      result->build(plugin->value, source);
      if (const auto* record = fo4::find_record(plugin->value, key)) {
        result->editor_id = result->text(fo4::editor_id_of(*record).value_or(""));
        const auto full = fo4::Signature::from_string("FULL");
        if (const auto* payload = fo4::find_subrecord(*record, full)) {
          result->name = result->localized(
              fo4::schema::read_localized_string(plugin->value, record->header.signature, full, *payload));
        }
      }
      *out_structure = result.release();
      return RADICLE_STATUS_OK;
    } catch (const std::out_of_range& error) {
      return fail_exception(RADICLE_STATUS_NOT_FOUND, error);
    } catch (const std::invalid_argument& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

radicle_status radicle_quest_structure_identity(const radicle_quest_structure* structure,
                                                const char** out_editor_id, radicle_quest_text* out_name) {
  clear_error();
  if (!all_present(structure, out_editor_id, out_name)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "structure, out_editor_id and out_name are required");
  }
  *out_editor_id = structure->editor_id;
  *out_name = structure->name;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_quest_structure_get_view(const radicle_quest_structure* structure,
                                                radicle_quest_structure_view* out_view) {
  clear_error();
  if (out_view) *out_view = {};
  if (!all_present(structure, out_view)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "structure and out_view are required");
  }
  *out_view = structure->view;
  return RADICLE_STATUS_OK;
}

void radicle_quest_structure_destroy(radicle_quest_structure* structure) {
  delete structure;
}

radicle_status radicle_env_quest_bulk(const radicle_env* env, radicle_quest_bulk_row** out_rows, size_t* out_count) {
  clear_error();
  zero_outs(out_rows, out_count);
  if (!all_present(env, out_rows, out_count)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, out_rows and out_count are required");
  }
  return guarded("unknown exception while reading quests", [&] {
    struct Held {
      radicle_form_key key{};
      int32_t start_game_enabled{0};
      std::unique_ptr<radicle_quest_structure> structure;
    };
    std::vector<Held> held;
    for (const auto* ref : env->value.winners_of(fo4::sig_qust)) {
      const auto& plugin = env->value.plugin(ref->plugin);
      const auto& key = ref->record->form_key;
      const auto& records = env->record_index(ref->plugin);
      const auto runtime = fo4::quest::quest_runtime_data(records, key);
      const auto source = fo4::quest::read_quest_structure(records, key);
      Held row;
      const auto* owner = env->value.stable_owner(key);
      row.key = radicle_form_key{owner == nullptr ? nullptr : owner->filename().data(), key.local().value()};
      row.start_game_enabled = runtime.start_game_enabled ? 1 : 0;
      row.structure = std::make_unique<radicle_quest_structure>();
      row.structure->build(plugin, source);
      held.push_back(std::move(row));
    }
    if (held.empty()) return RADICLE_STATUS_OK;
    auto* rows = static_cast<radicle_quest_bulk_row*>(std::malloc(held.size() * sizeof(radicle_quest_bulk_row)));
    if (rows == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate quest rows");
    for (std::size_t index = 0; index < held.size(); ++index) {
      rows[index].key = held[index].key;
      rows[index].start_game_enabled = held[index].start_game_enabled;
      rows[index].structure = held[index].structure.release();
    }
    *out_rows = rows;
    *out_count = held.size();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_quest_structure_read_env(const radicle_env* env, radicle_form_key key,
                                                radicle_quest_structure** out_structure) {
  clear_error();
  if (out_structure != nullptr) *out_structure = nullptr;
  if (!all_present(env, out_structure)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_structure are required");
  return guarded("unknown exception while reading quest structure", [&] {
    const auto form_key = to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    const auto* ref = env->value.winner(*form_key);
    if (ref == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "record is not in the load order");
    if (ref->record->header.signature != fo4::sig_qust) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "winning record is not a QUST");
    }
    const auto& plugin = env->value.plugin(ref->plugin);
    const auto source = fo4::quest::read_quest_structure(env->record_index(ref->plugin), ref->record->form_key);
    auto result = std::make_unique<radicle_quest_structure>();
    result->build(plugin, source);
    *out_structure = result.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_quest_structure_read_record(const radicle_env* env, const radicle_record* record,
                                                   radicle_quest_structure** out_structure) {
  clear_error();
  if (out_structure != nullptr) *out_structure = nullptr;
  if (!all_present(env, record, out_structure)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, record and out_structure are required");
  }
  return guarded("unknown exception while reading quest structure", [&] {
    const auto* ref = to_ref(record);
    if (!belongs_to_env(env, ref)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record does not belong to this environment");
    if (ref->record->header.signature != fo4::sig_qust) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "record is not a QUST");
    const auto& plugin = env->value.plugin(ref->plugin);
    const auto source = fo4::quest::read_quest_structure(env->record_index(ref->plugin), ref->record->form_key);
    auto result = std::make_unique<radicle_quest_structure>();
    result->build(plugin, source);
    *out_structure = result.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_quest_structure_start_stage(const radicle_quest_structure* structure,
                                                   radicle_quest_start_stage* out_start_stage) {
  clear_error();
  if (out_start_stage != nullptr) *out_start_stage = {};
  if (!all_present(structure, out_start_stage)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "structure and out_start_stage are required");
  }
  out_start_stage->stages_supported = structure->view.stages_supported;
  for (const auto& stage : structure->stages) {
    if (stage.is_startup_stage == 0) continue;
    ++out_start_stage->marked_count;
    out_start_stage->stage = stage.index;
  }
  out_start_stage->resolved = out_start_stage->marked_count == 1;
  if (!out_start_stage->resolved) out_start_stage->stage = 0;
  return RADICLE_STATUS_OK;
}

void radicle_env_quest_bulk_free(radicle_quest_bulk_row* rows, size_t count) {
  clear_error();
  if (rows == nullptr) return;
  for (size_t index = 0; index < count; ++index) delete rows[index].structure;
  std::free(rows);
}

}

struct radicle_story_manager_tree {
  std::deque<std::string> strings;
  std::vector<radicle_story_manager_node> nodes;
  std::vector<size_t> roots;
  std::vector<size_t> children;
  std::vector<radicle_quest_condition> conditions;
  std::vector<radicle_story_manager_quest_entry> quests;
  radicle_story_manager_tree_view view{};

  const char* text(std::string_view value) {
    strings.emplace_back(value);
    return strings.back().c_str();
  }

  const uint8_t* bytes(const std::optional<std::string>& source, size_t& size) {
    size = source ? source->size() : 0;
    return source ? reinterpret_cast<const uint8_t*>(text(*source)) : nullptr;
  }

  radicle_form_key key(const std::optional<fo4::FormKey>& source) {
    return source ? radicle_form_key{text(source->owner().filename()), source->local().value()}
                  : radicle_form_key{};
  }

  void build(const fo4::quest::StoryManagerTree& source) {
    roots.assign(source.roots.begin(), source.roots.end());
    nodes.reserve(source.nodes.size());
    for (const auto& entry : source.nodes) {
      const auto& node = entry.node;
      radicle_story_manager_node row{};
      row.key = radicle_form_key{text(node.key.owner().filename()), node.key.local().value()};
      row.kind = static_cast<radicle_story_manager_node_kind>(node.kind);
      row.source_plugin = text(entry.source_plugin);
      row.editor_id = text(node.editor_id);
      row.parent_node = key(node.parent_node);
      row.previous_node = key(node.previous_node);
      row.flags = node.flags;
      row.has_max_concurrent_quests = node.max_concurrent_quests.has_value() ? 1 : 0;
      row.max_concurrent_quests = node.max_concurrent_quests.value_or(0);
      row.has_event_type = node.event_type.has_value() ? 1 : 0;
      row.event_type = node.event_type.value_or(0);
      row.has_num_quests_to_run = node.num_quests_to_run.has_value() ? 1 : 0;
      row.num_quests_to_run = node.num_quests_to_run.value_or(0);
      row.has_hours_until_reset = node.hours_until_reset.has_value() ? 1 : 0;
      row.hours_until_reset = node.hours_until_reset.value_or(0.0f);
      row.has_parent_index = entry.parent_index != fo4::quest::k_story_manager_no_index ? 1 : 0;
      row.parent_index = entry.parent_index != fo4::quest::k_story_manager_no_index ? entry.parent_index : 0;
      row.first_child = children.size();
      row.child_count = entry.children.size();
      for (const auto child_index : entry.children) children.push_back(child_index);
      row.first_condition = conditions.size();
      row.condition_count = node.conditions.size();
      for (const auto& condition : node.conditions) {
        conditions.push_back(build_quest_condition(condition, [&](const auto& src, size_t& sz) {
          return bytes(src, sz);
        }));
      }
      row.first_quest = quests.size();
      row.quest_count = node.quests.size();
      for (const auto& quest_entry : node.quests) {
        radicle_story_manager_quest_entry item{};
        item.quest = radicle_form_key{text(quest_entry.quest.owner().filename()),
                                      quest_entry.quest.local().value()};
        item.has_hours_until_reset = quest_entry.hours_until_reset.has_value() ? 1 : 0;
        item.hours_until_reset = quest_entry.hours_until_reset.value_or(0.0f);
        quests.push_back(item);
      }
      row.unresolved_link_count = node.unresolved_link_count;
      nodes.push_back(row);
    }
    view.nodes = data_or_null(nodes);
    view.node_count = nodes.size();
    view.roots = data_or_null(roots);
    view.root_count = roots.size();
    view.children = data_or_null(children);
    view.child_count = children.size();
    view.conditions = data_or_null(conditions);
    view.condition_count = conditions.size();
    view.quests = data_or_null(quests);
    view.quest_count = quests.size();
  }
};

namespace {

radicle_status finish_story_tree(const fo4::quest::StoryManagerTree& tree,
                                 radicle_story_manager_tree** out_tree) {
  auto result = std::make_unique<radicle_story_manager_tree>();
  result->build(tree);
  *out_tree = result.release();
  return RADICLE_STATUS_OK;
}

radicle_status read_single_story_node(const fo4::Plugin& plugin, const fo4::FormKey& key,
                                      radicle_story_manager_tree** out_tree) {
  try {
    fo4::quest::StoryManagerTreeNode entry;
    entry.node = fo4::quest::read_story_manager_node(plugin, key);
    entry.source_plugin = std::string(plugin.key.filename());
    std::vector<fo4::quest::StoryManagerTreeNode> entries;
    entries.push_back(std::move(entry));
    return finish_story_tree(fo4::quest::build_story_manager_tree(std::move(entries)), out_tree);
  } catch (const std::out_of_range& error) {
    return fail_exception(RADICLE_STATUS_NOT_FOUND, error);
  } catch (const std::invalid_argument& error) {
    return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
  } catch (const std::runtime_error& error) {
    return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
  }
}

template <typename Out, typename Lookup>
radicle_status schema_table_op(const char* what, const char* req_msg, const char* missing_msg,
                               const char* table_name, Out** out_rows, std::size_t* out_count,
                               Lookup&& lookup) {
  return guard_exceptions(what, [&]() -> radicle_status {
    clear_error();
    if (table_name == nullptr || out_rows == nullptr || out_count == nullptr) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, req_msg);
    }
    const auto rows = lookup(table_name);
    if (rows.empty()) {
      zero_outs(out_rows, out_count);
      return fail(RADICLE_STATUS_NOT_FOUND, missing_msg);
    }
    *out_rows = reinterpret_cast<Out*>(rows.data());
    *out_count = rows.size();
    return RADICLE_STATUS_OK;
  });
}

}  // namespace

extern "C" {

radicle_status radicle_story_manager_node_read(const radicle_plugin* plugin, const char* form_key,
                                               radicle_story_manager_tree** out_tree) {
  clear_error();
  if (out_tree != nullptr) *out_tree = nullptr;
  if (!all_present(plugin, form_key, out_tree)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, form_key and out_tree are required");
  }
  return guarded("unknown exception while reading Story Manager node", [&] {
    fo4::FormKey key;
    try {
      key = fo4::FormKey::parse(form_key);
    } catch (const fo4::FormIdError& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
    return read_single_story_node(plugin->value, key, out_tree);
  });
}

radicle_status radicle_story_manager_node_read_env(const radicle_env* env, radicle_form_key key,
                                                   radicle_story_manager_tree** out_tree) {
  clear_error();
  if (out_tree != nullptr) *out_tree = nullptr;
  if (!all_present(env, out_tree)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_tree are required");
  return guarded("unknown exception while reading Story Manager node", [&] {
    const auto form_key = to_form_key(key);
    if (!form_key) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "invalid FormKey");
    const auto* ref = env->value.winner(*form_key);
    if (ref == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "record is not in the load order");
    return read_single_story_node(env->value.plugin(ref->plugin), ref->record->form_key, out_tree);
  });
}

radicle_status radicle_story_manager_tree_read(const radicle_plugin* plugin, radicle_story_manager_tree** out_tree) {
  clear_error();
  if (out_tree != nullptr) *out_tree = nullptr;
  if (!all_present(plugin, out_tree)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin and out_tree are required");
  return guarded("unknown exception while reading Story Manager tree", [&] {
    try {
      return finish_story_tree(fo4::quest::read_story_manager_tree(plugin->value), out_tree);
    } catch (const std::runtime_error& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

radicle_status radicle_story_manager_tree_read_env(const radicle_env* env, radicle_story_manager_tree** out_tree) {
  clear_error();
  if (out_tree != nullptr) *out_tree = nullptr;
  if (!all_present(env, out_tree)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env and out_tree are required");
  return guarded("unknown exception while reading Story Manager tree", [&] {
    try {
      constexpr std::string_view k_signatures[] = {"SMEN", "SMBN", "SMQN"};
      std::vector<fo4::quest::StoryManagerTreeNode> entries;
      for (const auto sig_name : k_signatures) {
        const auto sig = fo4::Signature::from_string(sig_name);
        for (const auto* ref : env->value.winners_of(sig)) {
          const auto& plugin = env->value.plugin(ref->plugin);
          fo4::quest::StoryManagerTreeNode entry;
          entry.node = fo4::quest::read_story_manager_node(plugin, ref->record->form_key);
          entry.source_plugin = std::string(plugin.key.filename());
          entries.push_back(std::move(entry));
        }
      }
      return finish_story_tree(fo4::quest::build_story_manager_tree(std::move(entries)), out_tree);
    } catch (const std::runtime_error& error) {
      return fail_exception(RADICLE_STATUS_PARSE_ERROR, error);
    }
  });
}

radicle_status radicle_story_manager_tree_get_view(const radicle_story_manager_tree* tree,
                                                   radicle_story_manager_tree_view* out_view) {
  clear_error();
  if (out_view != nullptr) *out_view = {};
  if (!all_present(tree, out_view)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "tree and out_view are required");
  *out_view = tree->view;
  return RADICLE_STATUS_OK;
}

void radicle_story_manager_tree_destroy(radicle_story_manager_tree* tree) {
  delete tree;
}

}

// --- c_api_schema.cpp ---
namespace {

static_assert(sizeof(radicle_schema_flag_entry) == sizeof(fo4::schema::EditorFlagEntry));
static_assert(std::is_same_v<decltype(radicle_schema_flag_entry::bit), decltype(fo4::schema::EditorFlagEntry::bit)>);
static_assert(std::is_same_v<decltype(radicle_schema_flag_entry::label), decltype(fo4::schema::EditorFlagEntry::label)>);
static_assert(std::is_same_v<decltype(radicle_schema_flag_entry::short_label), decltype(fo4::schema::EditorFlagEntry::short_label)>);
static_assert(std::is_same_v<decltype(radicle_schema_flag_entry::help), decltype(fo4::schema::EditorFlagEntry::help)>);
static_assert(std::is_same_v<decltype(radicle_schema_flag_entry::locked), decltype(fo4::schema::EditorFlagEntry::locked)>);
static_assert(std::is_standard_layout_v<radicle_schema_flag_entry> && std::is_standard_layout_v<fo4::schema::EditorFlagEntry>);

static_assert(sizeof(radicle_schema_enum_entry) == sizeof(fo4::schema::EditorEnumEntry));
static_assert(std::is_same_v<decltype(radicle_schema_enum_entry::value), decltype(fo4::schema::EditorEnumEntry::value)>);
static_assert(std::is_same_v<decltype(radicle_schema_enum_entry::label), decltype(fo4::schema::EditorEnumEntry::label)>);
static_assert(std::is_standard_layout_v<radicle_schema_enum_entry> && std::is_standard_layout_v<fo4::schema::EditorEnumEntry>);

}  // namespace

extern "C" radicle_status radicle_schema_flag_table(const char* table_name,
                                                    const radicle_schema_flag_entry** out_rows,
                                                    std::size_t* out_count) {
  return schema_table_op("radicle_schema_flag_table failed", "table_name, out_rows and out_count are required",
                         "unknown schema flag table", table_name, out_rows, out_count,
                         fo4::schema::editor_flag_table);
}

extern "C" radicle_status radicle_schema_enum_table(const char* table_name,
                                                    const radicle_schema_enum_entry** out_rows,
                                                    std::size_t* out_count) {
  return schema_table_op("radicle_schema_enum_table failed", "table_name, out_rows and out_count are required",
                         "unknown schema enum table", table_name, out_rows, out_count,
                         fo4::schema::editor_enum_table);
}

extern "C" radicle_status radicle_schema_string_enum_table(const char* table_name,
                                                           const char* const** out_values,
                                                           std::size_t* out_count) {
  return schema_table_op("radicle_schema_string_enum_table failed",
                         "table_name, out_values and out_count are required",
                         "unknown schema string enum table", table_name, out_values, out_count,
                         fo4::schema::editor_string_enum_table);
}

extern "C" radicle_status radicle_schema_tables_json(const char** out_json) {
  return guard_exceptions("radicle_schema_tables_json failed", [&]() -> radicle_status {
    clear_error();
    if (out_json == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_json is required");
    *out_json = fo4::schema::editor_schema_tables_json().data();
    return RADICLE_STATUS_OK;
  });
}

// --- c_api_placed_ref_flags.cpp ---
namespace {

static_assert(sizeof(radicle_placed_ref_flag_row) == sizeof(fo4::schema::FlagRow));
static_assert(std::is_same_v<decltype(radicle_placed_ref_flag_row::bit), decltype(fo4::schema::FlagRow::bit)>);
static_assert(std::is_same_v<decltype(radicle_placed_ref_flag_row::name), decltype(fo4::schema::FlagRow::name)>);
static_assert(std::is_standard_layout_v<radicle_placed_ref_flag_row> && std::is_standard_layout_v<fo4::schema::FlagRow>);

}  // namespace

extern "C" radicle_status radicle_placed_ref_flag_table(const char* placed_signature,
                                                        const char* base_signature,
                                                        const radicle_placed_ref_flag_row** out_rows,
                                                        std::size_t* out_count) {
  if (placed_signature == nullptr || out_rows == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "placed_signature, out_rows and out_count are required");
  }
  const auto rows = fo4::schema::placed_ref_flag_rows(placed_signature, base_signature == nullptr ? std::string_view{} : base_signature);
  *out_rows = reinterpret_cast<const radicle_placed_ref_flag_row*>(rows.data());
  *out_count = rows.size();
  return RADICLE_STATUS_OK;
}
