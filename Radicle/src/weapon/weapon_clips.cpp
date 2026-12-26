#include "fo4/weapon/weapon_clips.hpp"

#include "weapon_internal.hpp"

#include "fo4/hkx/subgraph.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstdint>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

namespace fo4::weapon {
namespace {

using nlohmann::json;
using FormRef = std::pair<std::string, std::uint32_t>;

// Constraint: these are the clip names GunBehavior.hkx plays for its sighted and ready idle states.
constexpr std::string_view k_aim_clip = "wpnidlesighted";
constexpr std::string_view k_ready_clip = "wpnidleready";

struct Found {
  const Plugin* plugin{nullptr};
  const Record* record{nullptr};
};

std::uint32_t u32_at(const std::vector<std::byte>& data, std::size_t at) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) value |= std::to_integer<std::uint32_t>(data.at(at + i)) << (8 * i);
  return value;
}

FormRef form_ref(const Plugin& plugin, std::uint32_t raw) {
  const std::size_t index = raw >> 24;
  const auto& owner =
      index < plugin.header.masters.size() ? plugin.header.masters[index].key : plugin.key;
  return {detail::lower(owner.filename()), raw & 0x00FFFFFFU};
}

std::string editor_id(const Record& record) {
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature.view() != "EDID") continue;
    std::string out;
    for (const auto value : subrecord.data) {
      if (value == std::byte{0}) break;
      out.push_back(static_cast<char>(value));
    }
    return out;
  }
  return {};
}

Plugin load(const hkx::AnimationSources& sources, std::string_view name) {
  const auto path = sources.resolver.locate_loose(name);
  if (!path) throw std::invalid_argument("plugin '" + std::string(name) + "' was not found in the data folders");
  return read_plugin_file(*path);
}

std::string asset_folder(std::string_view prefix) {
  std::string out = detail::lower(prefix);
  std::replace(out.begin(), out.end(), '\\', '/');
  while (!out.empty() && out.back() == '/') out.pop_back();
  while (!out.empty() && out.front() == '/') out.erase(out.begin());
  if (!out.empty() && !out.starts_with("meshes/")) out.insert(0, "meshes/");
  return out;
}

struct ClipSet {
  json body;
  bool first_person{false};
  bool shared_race{false};
  std::size_t actors{0};
  std::size_t targets{0};
};

std::string clip_path(const json& clips, std::string_view name) {
  for (const auto& clip : clips) {
    if (detail::lower(clip.at("name").get<std::string>()) == name) return clip.at("path").get<std::string>();
  }
  return {};
}

void suggest_bases(json& clips) {
  const auto aim = clip_path(clips, k_aim_clip);
  const auto ready = clip_path(clips, k_ready_clip);
  for (auto& clip : clips) {
    const auto sighted = detail::lower(clip.at("name").get<std::string>()).find("sighted") != std::string::npos;
    const auto& base = sighted ? aim : ready;
    clip["base"] = clip.at("path") == base ? std::string() : base;
  }
}

}  // namespace

std::string weapon_clips_json(const hkx::AnimationSourceRequest& request, std::string_view plugin,
                              std::string_view weapon) {
  const auto sources = hkx::open_animation_sources(request);
  const Plugin chosen = load(sources, plugin);
  std::vector<Plugin> order;
  order.reserve(chosen.header.masters.size());
  auto notes = json::array();
  for (const auto& master : chosen.header.masters) {
    const auto name = std::string(master.key.filename());
    if (!sources.resolver.locate_loose(name)) {
      notes.push_back("master '" + name + "' was not found, so its records are not searched");
      continue;
    }
    order.push_back(load(sources, name));
  }
  std::vector<const Plugin*> plugins;
  for (const auto& entry : order) plugins.push_back(&entry);
  plugins.push_back(&chosen);

  std::map<FormRef, Found> weapons;
  std::map<FormRef, Found> races;
  std::map<FormRef, std::string> keyword_names;
  std::map<std::string, FormRef> weapons_by_name;
  std::set<FormRef> shared_races;
  for (const Plugin* entry : plugins) {
    for (const Record* record : collect_records(*entry)) {
      const auto signature = record->header.signature.view();
      if (signature != "WEAP" && signature != "RACE" && signature != "KYWD") continue;
      const auto key = form_ref(*entry, record->header.form_id.value());
      if (signature == "KYWD") {
        keyword_names[key] = editor_id(*record);
      } else if (signature == "RACE") {
        races[key] = {entry, record};
        for (const auto& subrecord : record->subrecords) {
          if (subrecord.signature.view() == "SRAC" && subrecord.data.size() >= 4) {
            shared_races.insert(form_ref(*entry, u32_at(subrecord.data, 0)));
          }
        }
      } else {
        weapons[key] = {entry, record};
        weapons_by_name[detail::lower(editor_id(*record))] = key;
      }
    }
  }

  const auto named = weapons_by_name.find(detail::lower(weapon));
  if (named == weapons_by_name.end()) {
    throw std::invalid_argument("no weapon has the editor ID '" + std::string(weapon) + "' in that plugin or its masters");
  }
  const Found found = weapons.at(named->second);
  std::set<FormRef> carried;
  for (const auto& subrecord : found.record->subrecords) {
    if (subrecord.signature.view() != "KWDA") continue;
    for (std::size_t at = 0; at + 4 <= subrecord.data.size(); at += 4) {
      carried.insert(form_ref(*found.plugin, u32_at(subrecord.data, at)));
    }
  }

  const auto keyword = [&](const FormRef& key) {
    const auto name = keyword_names.find(key);
    return name != keyword_names.end() && !name->second.empty() ? name->second
                                                               : key.first + ":" + std::to_string(key.second);
  };
  auto keywords = json::array();
  for (const auto& key : carried) keywords.push_back(keyword(key));

  std::vector<ClipSet> found_sets;
  for (const auto& [race_key, race] : races) {
    for (const auto& block : hkx::race_animation_blocks(*race.record)) {
      if (!block.ignored.empty() || block.target_keywords.empty()) continue;
      auto targets = json::array();
      bool matches = true;
      for (const auto raw : block.target_keywords) {
        const auto key = form_ref(*race.plugin, raw);
        matches = matches && carried.contains(key);
        targets.push_back(keyword(key));
      }
      if (!matches) continue;
      auto actors = json::array();
      for (const auto raw : block.actor_keywords) actors.push_back(keyword(form_ref(*race.plugin, raw)));

      auto clips = json::array();
      std::set<std::string> seen;
      for (const auto& prefix : block.prefixes) {
        const auto folder = asset_folder(prefix);
        if (folder.empty()) continue;
        for (const auto& asset : sources.resolver.list(folder, ".hkx", false)) {
          if (asset.path.size() <= folder.size() + 1) continue;
          const auto file = asset.path.substr(folder.size() + 1);
          if (file.find('/') != std::string::npos || !seen.insert(file).second) continue;
          clips.push_back({{"name", file.substr(0, file.size() - 4)}, {"path", asset.path}});
        }
      }
      if (clips.empty()) continue;
      suggest_bases(clips);
      ClipSet set;
      set.first_person = detail::lower(block.behavior).find("_1stperson") != std::string::npos;
      set.shared_race = shared_races.contains(race_key);
      set.actors = actors.size();
      set.targets = targets.size();
      set.body = {{"race", editor_id(*race.record)},
                  {"graph", block.behavior},
                  {"first_person", set.first_person},
                  {"actor_keywords", std::move(actors)},
                  {"target_keywords", std::move(targets)},
                  {"clips", std::move(clips)}};
      found_sets.push_back(std::move(set));
    }
  }
  // Invariant: the best set for an unqualified player comes first: first person, no actor condition, the race data other races share, most specific.
  std::stable_sort(found_sets.begin(), found_sets.end(), [](const ClipSet& a, const ClipSet& b) {
    if (a.first_person != b.first_person) return a.first_person;
    if (a.actors != b.actors) return a.actors < b.actors;
    if (a.shared_race != b.shared_race) return a.shared_race;
    return a.targets > b.targets;
  });
  std::string aim;
  std::string ready;
  auto sets = json::array();
  for (auto& set : found_sets) {
    if (set.first_person && set.actors == 0) {
      if (aim.empty()) aim = clip_path(set.body.at("clips"), k_aim_clip);
      if (ready.empty()) ready = clip_path(set.body.at("clips"), k_ready_clip);
    }
    sets.push_back(std::move(set.body));
  }
  if (sets.empty()) notes.push_back("no race animation block matches this weapon's keywords; pick the clip by hand");

  const json out{{"keywords", std::move(keywords)}, {"sets", std::move(sets)}, {"aim", std::move(aim)},
                 {"ready", std::move(ready)}, {"notes", std::move(notes)}};
  return out.dump(-1, ' ', false, json::error_handler_t::replace);
}

std::vector<std::byte> read_weapon_clip(const hkx::AnimationSourceRequest& request, std::string_view path) {
  if (!detail::lower(path).ends_with(".hkx")) throw std::invalid_argument("a clip path must end in .hkx");
  const auto sources = hkx::open_animation_sources(request);
  const auto location = sources.resolver.locate(path);
  if (!location) throw std::invalid_argument("clip '" + std::string(path) + "' was not found in the data folders");
  return sources.resolver.read(*location);
}

}  // namespace fo4::weapon
