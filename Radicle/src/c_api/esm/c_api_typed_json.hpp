#pragma once

#include "../core/c_api_env_internal.hpp"

#include <nlohmann/json.hpp>

#include <cmath>
#include <limits>
#include <stdexcept>
#include <utility>

namespace radicle_c_typed {

using nlohmann::json;

struct Refusal : std::runtime_error {
  Refusal(std::string code_, const std::string& message) : std::runtime_error(message), code(std::move(code_)) {}
  std::string code;
};

// Constraint: base is the saved load order; its plugin folders hold the string tables a session copy does not.
// Constraint: plugin_dir, when set, is the real folder of the named plugin; env may hold a deleted temporary copy.
struct ReadContext {
  const fo4::env::Environment& env;
  const radicle_env& base;
  std::filesystem::path plugin_dir;
};

// Constraint: plugin is a scratch copy; a refusal or an unchanged edit leaves the caller's plugin as it was.
struct EditContext {
  const fo4::env::Environment& env;
  fo4::Plugin& plugin;
  std::string name;
};

struct Edit {
  json result;
  bool changed{true};
};

struct Version {
  const fo4::Plugin& plugin;
  const fo4::Record& record;
};

inline const json& arg_at(const json& args, std::size_t index) {
  static const json none;
  return args.is_array() && index < args.size() ? args[index] : none;
}

inline std::string string_arg(const json& args, std::size_t index) {
  const auto& value = arg_at(args, index);
  return value.is_string() ? value.get<std::string>() : std::string();
}

template <class T>
std::optional<T> integer(const json& value) {
  if (value.is_number_unsigned()) {
    const auto number = value.get<std::uint64_t>();
    if (std::cmp_greater(number, std::numeric_limits<T>::max())) return std::nullopt;
    return static_cast<T>(number);
  }
  if (value.is_number_integer()) {
    const auto number = value.get<std::int64_t>();
    if (!std::in_range<T>(number)) return std::nullopt;
    return static_cast<T>(number);
  }
  return std::nullopt;
}

template <class T>
std::optional<T> integer_field(const json& object, const char* name) {
  const auto found = object.find(name);
  return found == object.end() ? std::nullopt : integer<T>(*found);
}

inline std::optional<float> finite_float(const json& value) {
  if (!value.is_number()) return std::nullopt;
  const auto number = value.get<double>();
  const auto limit = static_cast<double>(std::numeric_limits<float>::max());
  if (!std::isfinite(number) || number < -limit || number > limit) return std::nullopt;
  return static_cast<float>(number);
}

inline fo4::FormKey form_key(const std::string& text) {
  if (text.empty()) throw Refusal("FormKeyMissing", "FormKey is empty");
  try {
    return fo4::FormKey::parse(text);
  } catch (const std::exception& error) {
    throw Refusal("InvalidFormKey", error.what());
  }
}

inline json key_json(const fo4::FormKey& key) {
  return key == fo4::FormKey{} ? json(nullptr) : json(key.to_string());
}

inline json key_json(const std::optional<fo4::FormKey>& key) { return key ? key_json(*key) : json(nullptr); }

inline std::string utf8(std::string_view stored) { return fo4::text::windows1252_to_utf8(stored); }

inline std::string plugin_name(const fo4::env::Environment& env, std::size_t index) {
  return std::string(env.plugins()[index].key.filename());
}

inline const fo4::Plugin& loaded_plugin(const fo4::env::Environment& env, const std::string& name) {
  const auto index = env.find_plugin(name);
  if (!index) throw Refusal("PluginNotLoaded", "Plugin is not loaded: " + name);
  return env.plugin(*index);
}

// Constraint: an empty name reads the winning version across the load order.
inline Version version_of(const fo4::env::Environment& env, const std::string& name, const fo4::FormKey& key) {
  if (name.empty()) {
    const auto* winner = env.winner(key);
    if (winner == nullptr) throw Refusal("RecordNotFound", "Record not found: " + key.to_string());
    if (winner->record->header.flags.is_deleted()) {
      throw Refusal("RecordDeleted", "The winning version of " + key.to_string() + " is deleted in " +
                                         plugin_name(env, winner->plugin));
    }
    return {env.plugin(winner->plugin), *winner->record};
  }
  const auto& plugin = loaded_plugin(env, name);
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) {
    throw Refusal("RecordNotFound", "Record is not present in " + name + ": " + key.to_string());
  }
  if (record->header.flags.is_deleted()) {
    throw Refusal("RecordDeleted", "The record is deleted in " + name + ": " + key.to_string());
  }
  return {plugin, *record};
}

json read_npc(const ReadContext& context, const json& args);
json read_faction(const ReadContext& context, const json& args);
json read_leveled_list(const ReadContext& context, const json& args);
json read_weapon_damage(const ReadContext& context, const json& args);
json read_magic(const ReadContext& context, const json& args);
json read_perk(const ReadContext& context, const json& args);
json read_terminal(const ReadContext& context, const json& args);
json read_race_skeletons(const ReadContext& context, const json& args);
json read_actor_bodies(const ReadContext& context, const json& args);
json read_idle_tree(const ReadContext& context, const json& args);
json read_form_visual(const ReadContext& context, const json& args);
json read_swap(const ReadContext& context, const json& args);

}  // namespace radicle_c_typed
