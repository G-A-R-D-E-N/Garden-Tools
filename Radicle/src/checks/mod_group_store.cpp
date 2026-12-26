#include "fo4/checks/mod_group_store.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <cstdio>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <system_error>
#include <utility>

namespace fo4 {
namespace {

using nlohmann::json;

std::string dump_json(const json& value) {
  return value.dump(-1, ' ', false, json::error_handler_t::replace);
}

std::string ascii_lower(std::string_view text) {
  std::string out(text);
  for (auto& ch : out) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  }
  return out;
}

std::string crc_text(std::uint32_t crc) {
  char digits[9]{};
  std::snprintf(digits, sizeof(digits), "%08X", static_cast<unsigned>(crc));
  return digits;
}

std::optional<std::uint32_t> crc_value(const json& value) {
  if (value.is_number_unsigned()) {
    const auto raw = value.get<std::uint64_t>();
    if (raw > 0xFFFFFFFFull) return std::nullopt;
    return static_cast<std::uint32_t>(raw);
  }
  if (!value.is_string()) return std::nullopt;
  auto text = value.get<std::string>();
  if (!text.empty() && text.front() == '$') text.erase(text.begin());
  if (text.empty() || text.size() > 8) return std::nullopt;
  std::uint32_t out = 0;
  for (const char c : text) {
    std::uint32_t digit = 0;
    if (c >= '0' && c <= '9') digit = static_cast<std::uint32_t>(c - '0');
    else if (c >= 'a' && c <= 'f') digit = static_cast<std::uint32_t>(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') digit = static_cast<std::uint32_t>(c - 'A' + 10);
    else return std::nullopt;
    out = (out << 4) | digit;
  }
  return out;
}

// Constraint: the .modgroups parser reads these leading characters and edge spaces as syntax.
bool plain_filename(const std::string& name) {
  constexpr std::string_view blank = " \t\v\f";
  return !name.empty() && name.find_first_of("/\\:*?\"<>|\r\n") == std::string::npos &&
         std::string_view(";+-!@#{}").find(name.front()) == std::string_view::npos &&
         blank.find(name.front()) == std::string_view::npos && blank.find(name.back()) == std::string_view::npos;
}

std::string string_field(const json& object, const char* key) {
  if (!object.is_object() || !object.contains(key) || !object.at(key).is_string()) return {};
  return object.at(key).get<std::string>();
}

bool flag_field(const json& item, const char* name, bool fallback) {
  return item.contains(name) && item.at(name).is_boolean() ? item.at(name).get<bool>() : fallback;
}

json item_json(const ModGroupItem& item) {
  json crcs = json::array();
  for (const auto crc : item.crc32s) crcs.push_back(crc_text(crc));
  return {{"file", item.filename},
          {"crcs", std::move(crcs)},
          {"optional", item.optional},
          {"target", item.target},
          {"source", item.source},
          {"forbidden", item.forbidden},
          {"ignoreOrder", item.ignore_order},
          {"ignoreOrderInBlock", item.ignore_order_in_block}};
}

json group_json(const ModGroup& group) {
  json items = json::array();
  for (const auto& item : group.items) items.push_back(item_json(item));
  return {{"name", group.name}, {"enabled", group.enabled}, {"items", std::move(items)}};
}

ModGroup group_from_json(const json& value) {
  if (!value.is_object()) throw ModGroupStoreError("a ModGroup must be an object");
  ModGroup group;
  group.name = string_field(value, "name");
  if (group.name.empty() || group.name.find_first_of("[]\r\n") != std::string::npos) {
    throw ModGroupStoreError("a ModGroup needs a name without brackets or line breaks");
  }
  group.enabled = flag_field(value, "enabled", true);
  if (!value.contains("items") || !value.at("items").is_array()) {
    throw ModGroupStoreError("ModGroup '" + group.name + "' needs an items array");
  }
  for (const auto& entry : value.at("items")) {
    if (!entry.is_object()) throw ModGroupStoreError("ModGroup '" + group.name + "' has an item that is not an object");
    ModGroupItem item;
    item.filename = string_field(entry, "file");
    if (!plain_filename(item.filename)) {
      throw ModGroupStoreError("ModGroup '" + group.name + "' has an invalid plugin name: " + item.filename);
    }
    item.optional = flag_field(entry, "optional", false);
    item.forbidden = flag_field(entry, "forbidden", false);
    item.target = !item.forbidden && flag_field(entry, "target", true);
    item.source = !item.forbidden && flag_field(entry, "source", true);
    item.ignore_order = flag_field(entry, "ignoreOrder", false);
    item.ignore_order_in_block = flag_field(entry, "ignoreOrderInBlock", false);
    if (entry.contains("crcs")) {
      if (!entry.at("crcs").is_array()) throw ModGroupStoreError("crcs of '" + item.filename + "' must be an array");
      for (const auto& crc : entry.at("crcs")) {
        const auto parsed = crc_value(crc);
        if (!parsed) throw ModGroupStoreError("invalid CRC-32 for '" + item.filename + "'");
        item.crc32s.push_back(*parsed);
      }
    }
    group.items.push_back(std::move(item));
  }
  return group;
}

std::vector<ModGroup> groups_from_value(const json& value) {
  if (!value.is_array()) throw ModGroupStoreError("ModGroups must be an array");
  std::vector<ModGroup> out;
  std::set<std::string> names;
  for (const auto& entry : value) {
    auto group = group_from_json(entry);
    if (!names.insert(ascii_lower(group.name)).second) throw ModGroupStoreError("Duplicate ModGroup name: " + group.name);
    out.push_back(std::move(group));
  }
  return out;
}

json parse_text(std::string_view text) {
  if (text.empty()) return json::array();
  auto parsed = json::parse(text.begin(), text.end(), nullptr, false);
  if (parsed.is_discarded()) throw ModGroupStoreError("ModGroups JSON is not valid");
  if (parsed.is_null()) return json::array();
  return parsed;
}

std::vector<ModGroup> stored_groups_lenient(std::string_view stored_json) {
  try {
    const auto value = parse_text(stored_json);
    return value.is_array() ? groups_from_value(value) : std::vector<ModGroup>{};
  } catch (const ModGroupStoreError&) {
    return {};
  }
}

json groups_to_value(std::span<const ModGroup> groups) {
  json out = json::array();
  for (const auto& group : groups) out.push_back(group_json(group));
  return out;
}

struct CrcEntry {
  std::uintmax_t size{0};
  std::filesystem::file_time_type written{};
  std::optional<std::uint32_t> crc;
};

std::optional<std::uint32_t> cached_file_crc32(const std::filesystem::path& path) {
  static std::mutex mutex;
  static std::map<std::filesystem::path, CrcEntry> cache;
  std::error_code size_ec;
  std::error_code time_ec;
  const auto size = std::filesystem::file_size(path, size_ec);
  const auto written = std::filesystem::last_write_time(path, time_ec);
  if (size_ec || time_ec) return std::nullopt;
  const std::lock_guard lock(mutex);
  auto& entry = cache[path];
  if (entry.size != size || entry.written != written || !entry.crc) {
    entry.crc = file_crc32(path);
    entry.size = size;
    entry.written = written;
  }
  return entry.crc;
}

struct EffectiveGroups {
  std::vector<ModGroup> groups;
  std::set<std::string> from_files;
};

EffectiveGroups effective_groups(std::span<const ModGroupPlugin> plugins, std::string_view stored_json) {
  std::vector<std::filesystem::path> paths;
  for (const auto& plugin : plugins) {
    if (!plugin.path.empty()) paths.push_back(plugin.path);
  }
  EffectiveGroups out;
  out.groups = load_mod_groups_beside(paths);
  for (const auto& group : out.groups) out.from_files.insert(ascii_lower(group.name));
  for (auto& stored : stored_groups_lenient(stored_json)) {
    const auto same = std::find_if(out.groups.begin(), out.groups.end(), [&](const ModGroup& existing) {
      return ascii_lower(existing.name) == ascii_lower(stored.name);
    });
    if (same == out.groups.end()) {
      out.groups.push_back(std::move(stored));
    } else if (stored.items.empty()) {
      same->enabled = stored.enabled;
    } else {
      out.from_files.erase(ascii_lower(stored.name));
      *same = std::move(stored);
    }
  }
  return out;
}

}  // namespace

std::vector<ModGroup> mod_groups_from_json(std::string_view json_text) {
  return groups_from_value(parse_text(json_text));
}

std::string mod_groups_to_json(std::span<const ModGroup> groups) {
  return dump_json(groups_to_value(groups));
}

std::vector<ModGroup> effective_mod_groups(std::span<const ModGroupPlugin> plugins, std::string_view stored_json) {
  return effective_groups(plugins, stored_json).groups;
}

std::vector<ModGroupModule> mod_group_modules(std::span<const ModGroupPlugin> plugins,
                                              std::span<const ModGroup> groups,
                                              bool all_items) {
  std::set<std::string> need_crc;
  for (const auto& group : groups) {
    for (const auto& item : group.items) {
      if (all_items || !item.crc32s.empty()) need_crc.insert(ascii_lower(item.filename));
    }
  }
  std::vector<ModGroupModule> modules;
  modules.reserve(plugins.size());
  for (std::size_t index = 0; index < plugins.size(); ++index) {
    const auto& plugin = plugins[index];
    std::optional<std::uint32_t> crc;
    if (need_crc.contains(ascii_lower(plugin.key.filename())) && !plugin.path.empty()) crc = cached_file_crc32(plugin.path);
    modules.push_back(ModGroupModule{plugin.key, index, crc});
  }
  return modules;
}

std::string describe_mod_groups_json(std::span<const ModGroupPlugin> plugins, std::string_view stored_json) {
  const auto effective = effective_groups(plugins, stored_json);
  const auto modules = mod_group_modules(plugins, effective.groups, true);
  json rows = json::array();
  for (const auto& group : effective.groups) {
    const auto status = check_mod_group(group, modules);
    auto row = group_json(group);
    row["source"] = effective.from_files.contains(ascii_lower(group.name)) ? "file" : "profile";
    row["valid"] = status.valid;
    row["present"] = status.present;
    row["active"] = status.valid && group.enabled;
    json messages = json::array();
    for (const auto& message : status.messages) {
      messages.push_back({{"level", std::string(mod_group_level_name(message.level))}, {"text", message.text}});
    }
    row["messages"] = std::move(messages);
    json items = json::array();
    for (const auto& item : group.items) {
      auto entry = item_json(item);
      const auto module = std::find_if(modules.begin(), modules.end(), [&](const ModGroupModule& candidate) {
        return ascii_lower(candidate.key.filename()) == ascii_lower(item.filename);
      });
      entry["loaded"] = module != modules.end();
      entry["currentCrc"] = module != modules.end() && module->crc32 ? json(crc_text(*module->crc32)) : json(nullptr);
      items.push_back(std::move(entry));
    }
    row["items"] = std::move(items);
    rows.push_back(std::move(row));
  }
  json hides = json::array();
  for (const auto& hide : active_mod_group_hides(effective.groups, modules)) {
    hides.push_back({{"source", std::string(hide.source.filename())}, {"target", std::string(hide.target.filename())}});
  }
  return dump_json(json{{"groups", std::move(rows)}, {"hides", std::move(hides)}, {"text", format_mod_groups(effective.groups)}});
}

std::string mod_groups_stored_from_rows(std::string_view rows_json) {
  const auto rows = parse_text(rows_json);
  const auto groups = groups_from_value(rows);
  json stored = json::array();
  for (std::size_t index = 0; index < groups.size(); ++index) {
    const auto& group = groups[index];
    if (string_field(rows[index], "source") != "file") {
      stored.push_back(group_json(group));
    } else if (!group.enabled) {
      stored.push_back({{"name", group.name}, {"enabled", false}, {"items", json::array()}});
    }
  }
  return dump_json(stored);
}

ModGroupsImport import_mod_groups_text(std::string_view text, bool replace, std::string_view stored_json) {
  auto imported = parse_mod_groups(text);
  if (imported.empty()) throw ModGroupStoreError("No [Name] sections were found in the .modgroups text");
  const auto raw = parse_text(stored_json);
  if (!raw.is_array()) {
    throw ModGroupStoreError("Stored ModGroups are unreadable; import refused so they are not overwritten");
  }
  if (!raw.empty()) {
    try {
      groups_from_value(raw);
    } catch (const ModGroupStoreError&) {
      throw ModGroupStoreError("Stored ModGroups are unreadable; import refused so they are not overwritten");
    }
  }
  auto previous = stored_groups_lenient(stored_json);
  auto groups = replace ? std::vector<ModGroup>{} : previous;
  const auto find = [](std::vector<ModGroup>& list, const std::string& name) {
    return std::find_if(list.begin(), list.end(), [&](const ModGroup& existing) {
      return ascii_lower(existing.name) == ascii_lower(name);
    });
  };
  const auto count = imported.size();
  for (auto& incoming : imported) {
    const auto old = find(previous, incoming.name);
    if (old != previous.end()) incoming.enabled = old->enabled;
    const auto same = find(groups, incoming.name);
    if (same == groups.end()) {
      groups.push_back(std::move(incoming));
    } else {
      *same = std::move(incoming);
    }
  }
  auto stored = groups_to_value(groups);
  groups_from_value(stored);
  return ModGroupsImport{dump_json(stored), count};
}

ModGroupsCrcUpdate update_stored_mod_group_crcs(std::span<const ModGroupPlugin> plugins,
                                                std::string_view stored_json,
                                                std::string_view name,
                                                bool add,
                                                bool update) {
  auto groups = stored_groups_lenient(stored_json);
  const auto effective = effective_groups(plugins, stored_json);
  std::vector<ModGroupModule> modules;
  modules.reserve(plugins.size());
  for (std::size_t index = 0; index < plugins.size(); ++index) {
    const auto& plugin = plugins[index];
    modules.push_back(ModGroupModule{plugin.key, index, file_crc32(plugin.path)});
  }
  std::size_t changed = 0;
  bool found = name.empty();
  for (auto& group : groups) {
    if (!name.empty() && ascii_lower(group.name) != ascii_lower(name)) continue;
    if (effective.from_files.contains(ascii_lower(group.name))) continue;
    found = true;
    if (update_mod_group_crcs(group, modules, add, update)) ++changed;
  }
  if (!found) {
    throw ModGroupStoreError("No ModGroup of this profile is named '" + std::string(name) +
                             "' (groups from .modgroups files are read only)");
  }
  return ModGroupsCrcUpdate{changed != 0 ? mod_groups_to_json(groups) : std::string(stored_json), changed};
}

}  // namespace fo4
