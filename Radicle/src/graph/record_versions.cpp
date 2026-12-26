#include "fo4/graph/record_versions.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <stdexcept>
#include <unordered_map>
#include <unordered_set>

#include <nlohmann/json.hpp>

#include "fo4/graph/record_search.hpp"

namespace fo4 {
namespace {

using Json = nlohmann::ordered_json;

constexpr std::string_view k_identity_title = "Identity & Flags";
constexpr std::string_view k_loose_title = "Fields";

struct Bucket {
  std::vector<std::string> paths;
  std::unordered_map<std::string, std::string> values;

  void set(const std::string& path, std::string value) {
    const auto [it, inserted] = values.try_emplace(path);
    it->second = std::move(value);
    if (inserted) paths.push_back(path);
  }

  const std::string* find(const std::string& path) const {
    const auto it = values.find(path);
    return it == values.end() ? nullptr : &it->second;
  }
};

struct Flat {
  std::vector<std::string> titles;
  std::unordered_map<std::string, Bucket> buckets;

  Bucket& bucket(const std::string& title) {
    const auto [it, inserted] = buckets.try_emplace(title);
    if (inserted) titles.push_back(title);
    return it->second;
  }

  const Bucket* find(const std::string& title) const {
    const auto it = buckets.find(title);
    return it == buckets.end() ? nullptr : &it->second;
  }
};

bool is_identity_key(std::string_view key) {
  std::string lower(key);
  std::transform(lower.begin(), lower.end(), lower.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return lower == "signature" || lower == "editorid" || lower == "formid" || lower == "formkey" ||
         lower == "recordflags" || lower.ends_with("flags");
}

std::string leaf_text(const Json& value) {
  if (value.is_array()) return "[]";
  if (value.is_object()) return "{}";
  if (value.is_string()) return value.get<std::string>();
  return value.dump();
}

void flatten(const Json& value, const std::string& path, Bucket& out) {
  if (value.is_array() && !value.empty()) {
    for (std::size_t index = 0; index < value.size(); ++index) {
      flatten(value.at(index), path + "[" + std::to_string(index) + "]", out);
    }
  } else if (value.is_object() && !value.empty()) {
    for (auto it = value.begin(); it != value.end(); ++it) {
      flatten(it.value(), path.empty() ? it.key() : path + "." + it.key(), out);
    }
  } else {
    out.set(path, leaf_text(value));
  }
}

Json keyed_by_field_identity(const Json& sub) {
  Json keyed = sub;
  Json fields = Json::object();
  std::unordered_set<std::string> keys;
  auto& rows = fields.get_ref<Json::object_t&>();
  for (const auto& field : sub.value("fields", Json::array())) {
    auto key = field.value("path", std::string{}) + "#" + std::to_string(field.value("slot", std::size_t{0}));
    while (!keys.insert(key).second) key += '+';
    rows.emplace_back(std::move(key), field);
  }
  if (!fields.empty()) keyed["fields"] = std::move(fields);
  return keyed;
}

Flat flatten_record(const Json& document) {
  Flat flat;
  for (auto it = document.begin(); it != document.end(); ++it) {
    const auto& key = it.key();
    if (key == "subrecords" && it.value().is_array()) {
      std::unordered_map<std::string, std::size_t> occurrence;
      auto& bucket = flat.bucket(key);
      for (const auto& sub : it.value()) {
        const auto sig = sub.value("sig", std::string{});
        const auto nth = occurrence[sig]++;
        flatten(keyed_by_field_identity(sub), key + "[" + sig + (nth == 0 ? "" : "#" + std::to_string(nth)) + "]",
                bucket);
      }
      continue;
    }
    const bool nested = it.value().is_array() || it.value().is_object();
    const std::string title = nested ? key
                              : is_identity_key(key) ? std::string(k_identity_title)
                                                     : std::string(k_loose_title);
    flatten(it.value(), key, flat.bucket(title));
  }
  return flat;
}

int title_rank(const std::string& title) {
  if (title == k_identity_title) return 0;
  return title == k_loose_title ? 2 : 1;
}

Json build_sections(const std::vector<Flat>& flats) {
  std::vector<std::string> titles;
  std::unordered_set<std::string> seen_titles;
  for (const auto& flat : flats) {
    for (const auto& title : flat.titles) {
      if (seen_titles.insert(title).second) titles.push_back(title);
    }
  }
  std::stable_sort(titles.begin(), titles.end(),
                   [](const std::string& a, const std::string& b) { return title_rank(a) < title_rank(b); });

  Json sections = Json::array();
  for (const auto& title : titles) {
    std::vector<std::string> paths;
    std::unordered_set<std::string> seen_paths;
    for (const auto& flat : flats) {
      const auto* bucket = flat.find(title);
      if (bucket == nullptr) continue;
      for (const auto& path : bucket->paths) {
        if (seen_paths.insert(path).second) paths.push_back(path);
      }
    }
    Json rows = Json::array();
    for (const auto& path : paths) {
      Json values = Json::array();
      std::optional<std::string> first;
      bool differs = false;
      for (std::size_t index = 0; index < flats.size(); ++index) {
        const auto* bucket = flats[index].find(title);
        const auto* value = bucket == nullptr ? nullptr : bucket->find(path);
        std::optional<std::string> cell;
        if (value != nullptr) cell = *value;
        values.push_back(cell ? Json(*cell) : Json(nullptr));
        if (index == 0) {
          first = cell;
        } else if (cell != first) {
          differs = true;
        }
      }
      Json row = Json::object();
      row["path"] = path;
      row["values"] = std::move(values);
      row["differs"] = differs;
      rows.push_back(std::move(row));
    }
    Json section = Json::object();
    section["id"] = title;
    section["title"] = title;
    section["rows"] = std::move(rows);
    sections.push_back(std::move(section));
  }
  return sections;
}

std::string_view role_at(std::size_t index, std::size_t count) {
  if (index == 0) return "master";
  return index + 1 == count ? "winner" : "override";
}

}  // namespace

std::vector<RecordVersionRow> record_version_stack(const env::Environment& env, const FormKey& key) {
  const auto versions = env.versions(key);
  std::vector<RecordVersionRow> rows;
  rows.reserve(versions.size());
  for (std::size_t index = 0; index < versions.size(); ++index) {
    const auto plugin = versions[index].plugin;
    rows.push_back({plugin, std::string(env.plugins().at(plugin).key.filename()), role_at(index, versions.size())});
  }
  return rows;
}

OverrideCheck later_overrides(const env::Environment& env, std::string_view target_plugin, const FormKey& key) {
  OverrideCheck check;
  const auto target = env.find_plugin(target_plugin);
  if (!target) return check;
  check.target_loaded = true;
  for (const auto& version : env.versions(key)) {
    if (version.plugin > *target) check.later.emplace_back(env.plugins().at(version.plugin).key.filename());
  }
  return check;
}

std::string record_version_diff_json(const env::Environment& env, const FormKey& key, bool include_raw) {
  const auto stack = record_version_stack(env, key);
  if (stack.empty()) throw std::out_of_range("record is not in the load order: " + key.to_string());

  std::vector<Flat> flats;
  flats.reserve(stack.size());
  for (const auto& row : stack) {
    const auto text = record_to_json(env.plugin(row.plugin_index), key, RecordJsonOptions{.include_raw = include_raw, .local_slots = true});
    flats.push_back(flatten_record(Json::parse(text)));
  }

  Json versions = Json::array();
  for (const auto& row : stack) {
    Json entry = Json::object();
    entry["plugin"] = row.plugin;
    entry["pluginIndex"] = row.plugin_index;
    entry["role"] = std::string(row.role);
    versions.push_back(std::move(entry));
  }
  Json out = Json::object();
  out["formKey"] = key.to_string();
  out["versions"] = std::move(versions);
  out["sections"] = build_sections(flats);
  return out.dump();
}

std::vector<SignatureCount> plugin_signature_counts(const env::Environment& env, std::size_t plugin) {
  std::map<std::string, std::size_t> counts;
  for (const auto* ref : env.plugin_records(plugin)) {
    const auto signature = ref->record->header.signature;
    if (signature == sig_tes4) continue;
    ++counts[signature.to_string()];
  }
  std::vector<SignatureCount> rows;
  rows.reserve(counts.size());
  for (const auto& [text, count] : counts) rows.push_back({Signature::from_string(text), count});
  return rows;
}

std::vector<FormKey> plugin_record_keys(const env::Environment& env, std::size_t plugin, Signature signature) {
  std::vector<FormKey> keys;
  for (const auto* ref : env.plugin_records(plugin)) {
    if (ref->record->header.signature != signature || ref->record->form_key.owner().filename().empty()) continue;
    keys.push_back(ref->record->form_key);
  }
  return keys;
}

}  // namespace fo4
