#pragma once

#include <string>

#include "fo4/core/formid.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/plugin_core/conflict_graph.hpp"

namespace fo4 {

// Records that link to `key`, as a JSON array of {Kind, Plugin, FormKey, EditorID, Type, Via[], Refs?}: one row per referencing record, placed references rolled up to their cell with a Refs count, Kind one of Cell, Quest, LeveledList, Script (a VMAD link) or Other. An unreferenced or unknown key gives [].
std::string record_use_info_json(const env::Environment& env, const ConflictGraph& graph, const FormKey& key);

// What `key` links to from its winning plugin only, one row per distinct target, as a JSON array of {Kind (link|missing), FormKey, EditorId, Type, Plugin}. Throws std::out_of_range when no loaded plugin holds the record.
std::string record_dependencies_json(const env::Environment& env, const ConflictGraph& graph, const FormKey& key);

// Every version of `key`, lowest priority first, as a JSON array of {Plugin, LoadOrder, Action (Origin|Override|Winning override), ChangedFields (subrecords differing from the version before, 0 for the first), LastModified (UTC ISO-8601 of the plugin file, empty when it has no file)}. Throws std::out_of_range when no loaded plugin holds the record.
std::string record_history_json(const env::Environment& env, const FormKey& key);

}  // namespace fo4
