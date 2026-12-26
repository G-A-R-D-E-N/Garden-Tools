#include "fo4/c_api_plugin_forms.h"

#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_refusal.hpp"

#include <fo4/plugin/maintenance.hpp>
#include <fo4/plugin/mutation.hpp>
#include <fo4/plugin/writer.hpp>
#include <fo4/plugin_core/reader.hpp>

#include <algorithm>
#include <charconv>
#include <format>
#include <set>

using namespace radicle_c_detail;

namespace {

std::string local_hex(std::uint64_t value) {
  return std::format("{:06X}", std::min<std::uint64_t>(value, 0xFFFFFFu));
}

std::uint32_t parse_start(const char* text, const char* message) {
  std::string_view digits = text != nullptr ? text : "";
  if (digits.starts_with("0x") || digits.starts_with("0X")) digits.remove_prefix(2);
  std::uint32_t value = 0;
  const auto [end, error] = std::from_chars(digits.data(), digits.data() + digits.size(), value, 16);
  if (error != std::errc{} || end != digits.data() + digits.size() || value == 0 || value > 0xFFFFFFu) {
    throw Refusal{"InvalidFormId", message};
  }
  return value;
}

std::vector<fo4::FormKey> native_keys(const fo4::Plugin& plugin) {
  std::vector<fo4::FormKey> keys;
  for (const auto* record : fo4::collect_records(plugin)) {
    if (record->header.signature != fo4::sig_tes4 && record->form_key.owner() == plugin.key) {
      keys.push_back(record->form_key);
    }
  }
  std::sort(keys.begin(), keys.end(),
            [](const auto& left, const auto& right) { return left.local().value() < right.local().value(); });
  return keys;
}

bool is_top_level(const fo4::Plugin& plugin, const fo4::FormKey& key) {
  for (const auto& group : plugin.groups) {
    if (group.header.group_type != static_cast<std::int32_t>(fo4::GroupType::top)) continue;
    for (const auto& child : group.children) {
      const auto* record = std::get_if<fo4::Record>(&child);
      if (record != nullptr && record->form_key == key) return true;
    }
  }
  return false;
}

std::optional<std::size_t> load_index(const fo4::env::Environment& env, const fo4::PluginKey& key) {
  return env.find_plugin(key.filename());
}

fo4::PluginKind master_kind(const fo4::env::Environment& env, const fo4::PluginKey& key) {
  if (const auto index = load_index(env, key)) {
    const auto& master = env.plugin(*index);
    return fo4::classify_plugin_kind(master.header.tes4_flags, master.key);
  }
  if (!key.looks_light()) {
    throw Refusal{"MasterNotLoaded",
                  "Cannot determine full/light kind for unloaded master: " + std::string(key.filename())};
  }
  return fo4::PluginKind::light;
}

void require_master_order(const fo4::env::Environment& env, const fo4::Plugin& target,
                          const std::vector<fo4::MasterDescriptor>& declared, const fo4::PluginKey& key) {
  const auto requested = load_index(env, key);
  if (!requested) return;
  const std::string name(key.filename());
  const std::string owner(target.key.filename());
  for (const auto& master : declared) {
    const auto index = load_index(env, master.key);
    if (!index || *index <= *requested) continue;
    throw Refusal{"MasterOrder", "Master " + name + " loads before " + std::string(master.key.filename()) +
                                     ", which " + owner + " already declares; masters must be declared in load order"};
  }
  if (const auto index = load_index(env, target.key); index && *index <= *requested) {
    throw Refusal{"MasterOrder", "Master " + name + " does not load before " + owner +
                                     "; a master must precede the plugin that declares it"};
  }
}

nlohmann::json add_masters(fo4::Plugin& target, const fo4::env::Environment& env, const char* csv) {
  const auto names = split_csv(csv);
  if (names.empty()) throw Refusal{"MastersMissing", "No usable master filenames were supplied"};

  auto stamped = target;
  stamp_from_env(stamped, env);
  std::vector<fo4::MasterDescriptor> masters;
  std::set<fo4::PluginKey> seen;
  for (const auto& master : stamped.header.masters) {
    masters.push_back({master.key, master.kind});
    seen.insert(master.key);
  }

  const std::string owner(target.key.filename());
  std::size_t added = 0;
  for (const auto& name : names) {
    auto key = fo4::PluginKey::from_filename(name);
    if (key.empty()) continue;
    if (key == target.key) {
      throw Refusal{"SelfMaster", "A plugin cannot declare itself as a master: " + std::string(key.filename())};
    }
    if (!seen.insert(key).second) continue;
    const auto kind = master_kind(env, key);
    require_master_order(env, target, masters, key);
    masters.push_back({std::move(key), kind});
    ++added;
  }
  if (added == 0) return edit_reply("No new masters were needed for " + owner + ".");

  target = fo4::remap_plugin_masters(std::move(stamped), std::move(masters));
  return edit_reply("Added " + std::to_string(added) + " master" + (added == 1 ? "" : "s") + " to " + owner + ".",
                    true);
}

nlohmann::json refresh_onam(fo4::Plugin& plugin) {
  const std::string name(plugin.key.filename());
  if (!fo4::is_master_plugin(plugin.header.tes4_flags, plugin.key)) {
    return edit_reply(name + " is not master-flagged; the game ignores ONAM there.");
  }
  auto rebuilt = plugin;
  fo4::rebuild_tes4_onam(rebuilt);
  if (rebuilt.header.overrides == plugin.header.overrides) return edit_reply("ONAM in " + name + " is already up to date.");
  const auto count = rebuilt.header.overrides.size();
  plugin = std::move(rebuilt);
  return edit_reply("Rebuilt ONAM in " + name + " (" + std::to_string(count) + " override(s)). SavePlugin to persist.",
                    true);
}

std::uint32_t require_range(const fo4::Plugin& owner, std::uint32_t start, std::size_t count, const char* code,
                            const std::string& suffix) {
  const auto [lowest, highest] = fo4::local_form_id_range(owner);
  const auto end = static_cast<std::uint64_t>(start) + count - 1u;
  if (start < lowest || end > highest) {
    throw Refusal{code, "Requested range " + local_hex(start) + "-" + local_hex(end) + suffix};
  }
  return static_cast<std::uint32_t>(end);
}

nlohmann::json renumber(fo4::Plugin& plugin, const char* start_hex, bool apply) {
  const auto start = parse_start(start_hex, "Starting FormID must be a non-zero 24-bit hexadecimal object id");
  const std::string name(plugin.key.filename());
  const auto keys = native_keys(plugin);
  if (keys.empty()) return edit_reply("'" + name + "' has no records of its own to renumber.");
  const auto end = require_range(plugin, start, keys.size(), "RenumberRangeInvalid",
                                 " is outside this plugin's allowed local FormID range");

  std::vector<fo4::FormKey> moving;
  for (std::size_t i = 0; i < keys.size(); ++i) {
    if (keys[i].local().value() != start + i) moving.push_back(keys[i]);
  }
  if (moving.empty()) {
    return edit_reply("'" + name + "' is already numbered consecutively from " + local_hex(start) + "; nothing to do.");
  }
  const auto blocked = [](const fo4::FormKey& key) {
    return edit_reply("Renumber is blocked by nested record " + key.to_string() +
                      ": parent GRUP label rewriting is not proven for plugin-wide rekeying. "
                      "Renumber this plugin in xEdit instead.");
  };
  for (const auto& key : moving) {
    if (!is_top_level(plugin, key)) return blocked(key);
  }

  auto next = plugin;
  const auto result = fo4::renumber_all_local_records(next, start);
  if (result.status == fo4::RenumberAllStatus::blocked_nested_records) return blocked(result.blockers.front());
  if (result.status != fo4::RenumberAllStatus::renumbered) {
    throw Refusal{"RenumberPluginFailed", "Could not renumber the records of " + name};
  }
  const auto range = local_hex(start) + "-" + local_hex(end);
  if (!apply) {
    return edit_reply("DRY RUN: would renumber " + std::to_string(moving.size()) + " of " +
                      std::to_string(keys.size()) + " record(s) in " + name + " into " + range +
                      ", repointing every supported in-plugin reference. References from OTHER plugins "
                      "into this one will still point at the old ids. Re-run with apply=true.");
  }
  plugin = std::move(next);
  return edit_reply("Renumbered " + std::to_string(result.renumbered) + " record(s) in " + name + " into " + range +
                        " and repointed every supported in-plugin reference. References from other plugins into "
                        "this one now dangle until patched. SavePlugin to persist.",
                    true);
}

const fo4::Plugin& listed_master(const fo4::Plugin& plugin, const fo4::env::Environment& env, const std::string& name) {
  const auto key = fo4::PluginKey::from_filename(name);
  const auto& declared = plugin.header.masters;
  if (std::none_of(declared.begin(), declared.end(), [&](const auto& master) { return master.key == key; })) {
    throw Refusal{"InjectMasterNotListed", "Master is not in the plugin master list: " + name};
  }
  const auto index = load_index(env, key);
  if (!index) throw Refusal{"InjectMasterNotLoaded", "Master is not loaded: " + name};
  return env.plugin(*index);
}

void require_free_targets(const fo4::Plugin& plugin, const fo4::Plugin& master,
                          const std::vector<fo4::FormKey>& targets) {
  for (const auto& target : targets) {
    if (fo4::find_record(plugin, target) != nullptr) {
      throw Refusal{"InjectTargetOccupied", "Target already has a record: " + target.to_string()};
    }
  }
  for (const auto& target : targets) {
    if (fo4::find_record(master, target) != nullptr) {
      throw Refusal{"InjectTargetOccupied", "Target already has a record in the master: " + target.to_string()};
    }
  }
}

nlohmann::json inject(fo4::Plugin& plugin, const fo4::env::Environment& env, const std::string& master_name,
                      const char* start_hex, bool apply) {
  const auto start = parse_start(start_hex, "Starting id must be a non-zero 24-bit hexadecimal object id");
  const auto& master = listed_master(plugin, env, master_name);
  const std::string name(plugin.key.filename());
  const auto keys = native_keys(plugin);
  if (keys.empty()) return edit_reply("'" + name + "' has no records of its own to inject.");
  const auto end = require_range(master, start, keys.size(), "InjectRangeInvalid",
                                 " is outside the range of " + master_name);
  std::vector<fo4::FormKey> targets;
  for (std::size_t i = 0; i < keys.size(); ++i) {
    targets.emplace_back(master.key, fo4::LocalFormId{start + static_cast<std::uint32_t>(i)});
  }
  require_free_targets(plugin, master, targets);
  for (const auto& key : keys) {
    if (!is_top_level(plugin, key)) {
      return edit_reply("Inject is blocked by nested record " + key.to_string() +
                        ". Inject this plugin in xEdit instead.");
    }
  }

  const auto range = local_hex(start) + "-" + local_hex(end);
  const auto count = std::to_string(keys.size());
  if (!apply) {
    return edit_reply("DRY RUN: would inject " + count + " of " + count + " record(s) of " + name + " into " +
                      master_name + " at " + range +
                      ", repointing every supported in-plugin reference. Re-run with apply=true.");
  }
  auto next = plugin;
  for (std::size_t i = 0; i < keys.size(); ++i) {
    if (fo4::inject_local_record(next, keys[i], targets[i]) != fo4::RecordRenumberStatus::renumbered) {
      throw Refusal{"InjectPluginFailed",
                    "Could not inject " + keys[i].to_string() + " as " + targets[i].to_string()};
    }
  }
  plugin = std::move(next);
  return edit_reply("Injected " + count + " record(s) from " + name + " into " + master_name + " at " + range +
                        ". References from other plugins to the old ids now dangle until patched. "
                        "SavePlugin to persist.",
                    true);
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_add_masters_in_load_order(radicle_plugin* plugin, const radicle_env* env,
                                                        const char* masters_csv, uint8_t** out_bytes,
                                                        size_t* out_size) {
  return reply_json("adding masters failed", out_bytes, out_size, [&] {
    if (!plugin || !env) throw std::invalid_argument("plugin and env are required");
    return add_masters(plugin->value, env->value, masters_csv);
  });
}

radicle_status radicle_plugin_refresh_onam(radicle_plugin* plugin, uint8_t** out_bytes, size_t* out_size) {
  return reply_json("rebuilding ONAM failed", out_bytes, out_size, [&] {
    if (!plugin) throw std::invalid_argument("plugin is required");
    return refresh_onam(plugin->value);
  });
}

radicle_status radicle_plugin_renumber_native(radicle_plugin* plugin, const char* start_hex, int32_t apply,
                                              uint8_t** out_bytes, size_t* out_size) {
  return reply_json("renumbering failed", out_bytes, out_size, [&] {
    if (!plugin) throw std::invalid_argument("plugin is required");
    return renumber(plugin->value, start_hex, apply != 0);
  });
}

radicle_status radicle_plugin_inject_native(radicle_plugin* plugin, const radicle_env* env, const char* master,
                                            const char* start_hex, int32_t apply, uint8_t** out_bytes,
                                            size_t* out_size) {
  return reply_json("injecting failed", out_bytes, out_size, [&] {
    if (!plugin || !env || !master) throw std::invalid_argument("plugin, env and master are required");
    return inject(plugin->value, env->value, master, start_hex, apply != 0);
  });
}

}
