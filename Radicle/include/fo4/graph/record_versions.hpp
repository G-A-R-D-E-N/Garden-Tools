#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/core/formid.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/environment/environment.hpp"

namespace fo4 {

struct RecordVersionRow {
  std::size_t plugin_index{0};
  std::string plugin;
  std::string_view role;
};

// Every plugin holding the record, lowest priority first; the first is "master", the last "winner", the rest "override". A lone version is the master.
std::vector<RecordVersionRow> record_version_stack(const env::Environment& env, const FormKey& key);

struct OverrideCheck {
  bool target_loaded{false};
  // Filenames of plugins loading after the target that also hold the record.
  std::vector<std::string> later;
  bool loses() const noexcept { return !later.empty(); }
};

// A copied override in `target_plugin` loses when a later plugin also holds the record. A target that is not loaded has no later plugins.
OverrideCheck later_overrides(const env::Environment& env, std::string_view target_plugin, const FormKey& key);

// Section, row and per-field "differs" flags across the record's versions, as a JSON object: formKey, versions[{plugin, pluginIndex, role}], sections[{id, title, rows[{path, values[string|null], differs}]}]. Throws std::out_of_range when the record is unknown.
std::string record_version_diff_json(const env::Environment& env, const FormKey& key, bool include_raw);

struct SignatureCount {
  Signature signature;
  std::size_t count{0};
};

// Records of one plugin grouped by signature, ordered by signature text, skipping the file header record. Empty for an unknown plugin index.
std::vector<SignatureCount> plugin_signature_counts(const env::Environment& env, std::size_t plugin);

// Form keys of the plugin's records of one signature, in on-disk order.
std::vector<FormKey> plugin_record_keys(const env::Environment& env, std::size_t plugin, Signature signature);

}  // namespace fo4
