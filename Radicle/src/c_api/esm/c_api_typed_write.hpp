#pragma once

#include "c_api_typed_json.hpp"

#include "fo4/patch/override_patch.hpp"
#include "fo4/plugin/writer.hpp"

#include <algorithm>

namespace radicle_c_typed {

// Constraint: inserts added ahead of the first master that loads after it.
void place_master(std::vector<fo4::MasterDescriptor>& masters, const fo4::env::Environment& env,
                  const fo4::MasterDescriptor& added);

// Constraint: owned COED entries need the environment to type their owner; the plugin is copied so the lookup stays valid.
inline void remap_masters(EditContext& context, std::vector<fo4::MasterDescriptor> masters) {
  context.plugin = fo4::remap_plugin_masters(context.plugin, std::move(masters),
                                             fo4::patch::environment_type_lookup(context.env, context.plugin));
}

// Constraint: adds owner ahead of any master that loads after it; refuses with MasterOrder when owner loads after the edited plugin. It rewrites the plugin, so record pointers taken earlier are dead.
void ensure_owner_master(EditContext& context, const fo4::PluginKey& owner);

inline const fo4::Record& require_record(const EditContext& context, const fo4::FormKey& key) {
  const auto* record = fo4::find_record(context.plugin, key);
  if (record == nullptr) {
    throw Refusal("RecordNotFound", "Record is not present in " + context.name + ": " + key.to_string());
  }
  if (record->header.flags.is_deleted()) {
    throw Refusal("RecordDeleted", "The record is deleted in " + context.name + ": " + key.to_string());
  }
  return *record;
}

// Constraint: masters are added before the snapshot, so a write that leaves the record alone reports false and its masters are discarded with the copy.
template <class Run>
bool edit_record(EditContext& context, const fo4::FormKey& key, const std::vector<fo4::PluginKey>& owners, Run run) {
  require_record(context, key);
  for (const auto& owner : owners) ensure_owner_master(context, owner);
  const auto before = require_record(context, key).subrecords;
  run();
  const auto* after = fo4::find_record(context.plugin, key);
  if (after == nullptr) return true;
  return !std::equal(before.begin(), before.end(), after->subrecords.begin(), after->subrecords.end(),
                     [](const fo4::Subrecord& a, const fo4::Subrecord& b) {
                       return a.signature == b.signature && a.extended_size == b.extended_size && a.data == b.data;
                     });
}

Edit edit_npc(EditContext& context, const json& args);
Edit edit_faction(EditContext& context, const json& args);
Edit set_leveled_settings(EditContext& context, const json& args);
Edit edit_leveled_entry(EditContext& context, const json& args);
Edit add_magic(EditContext& context, const json& args);
Edit set_magic(EditContext& context, const json& args);
Edit remove_magic(EditContext& context, const json& args);
Edit set_message_buttons(EditContext& context, const json& args);
Edit set_terminal(EditContext& context, const json& args);
Edit move_idle(EditContext& context, const json& args);
Edit set_swap(EditContext& context, const json& args);
Edit merge_innr(EditContext& context, const json& args);
Edit import_innr(EditContext& context, const json& args);

}  // namespace radicle_c_typed
