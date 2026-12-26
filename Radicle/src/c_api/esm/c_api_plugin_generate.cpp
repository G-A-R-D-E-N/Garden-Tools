#include "fo4/c_api_plugin_forms.h"

#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_refusal.hpp"

#include <fo4/io/atomic_write.hpp>
#include <fo4/patch/location_refs.hpp>
#include <fo4/plugin/batch_patch.hpp>
#include <fo4/plugin/plugin_delta.hpp>
#include <fo4/plugin_core/reader.hpp>
#include <fo4/quest/runtime.hpp>

#include <algorithm>
#include <set>

using namespace radicle_c_detail;

namespace {

nlohmann::json location_refs(fo4::Plugin& target, const fo4::env::Environment& env) {
  auto working = target;
  stamp_from_env(working, env);
  const std::string name(working.key.filename());
  std::vector<std::size_t> masters;
  for (const auto& master : working.header.masters) {
    const auto index = env.find_plugin(master.key.filename());
    if (!index) {
      throw Refusal{"MasterNotLoaded", "Load " + std::string(master.key.filename()) +
                                           " before rebuilding the location data of " + name};
    }
    masters.push_back(*index);
  }
  std::sort(masters.begin(), masters.end());
  std::vector<const fo4::Plugin*> order;
  for (const auto index : masters) order.push_back(&env.plugin(index));
  order.push_back(&working);

  auto mutated = working;
  fo4::patch::LocationRefsResult result;
  try {
    const auto borrowed = fo4::env::Environment::borrow(order);
    result = fo4::patch::rebuild_location_refs(borrowed, mutated);
  } catch (const std::exception& error) {
    throw Refusal{"LocationRefsRebuildFailed", error.what()};
  }
  const bool changed = result.counts.locations_written != 0;
  auto locations = nlohmann::json::array();
  for (const auto& key : result.locations) locations.push_back(key.to_string());
  if (changed) target = std::move(mutated);
  return edit_reply({{"locations", std::move(locations)},
                     {"overridesCreated", result.counts.overrides_created},
                     {"persistent", result.counts.persistent},
                     {"special", result.counts.special},
                     {"unique", result.counts.unique},
                     {"removed", result.counts.removed},
                     {"cells", result.counts.cells}},
                    changed);
}

bool start_game_enabled(const fo4::Record& record) {
  if (record.undecodable) {
    throw Refusal{"QuestUndecodable", "QUST payload could not be decoded, so its start-game flag is unknown: " +
                                          record.form_key.to_string()};
  }
  const auto flag = fo4::quest::read_start_game_flag(record);
  if (flag.duplicate) {
    throw Refusal{"QuestDataMalformed",
                  "QUST contains duplicate DNAM general-data subrecords: " + record.form_key.to_string()};
  }
  if (!flag.present) return false;
  if (flag.size != fo4::quest::k_quest_general_data_size) {
    throw Refusal{"QuestDataMalformed", "QUST DNAM must be exactly 12 bytes: " + record.form_key.to_string()};
  }
  return flag.enabled;
}

bool enabled_earlier(const fo4::env::Environment& env, std::size_t before, const fo4::FormKey& key) {
  for (std::size_t index = before; index-- > 0;) {
    const auto* previous = fo4::find_record(env.plugin(index), key);
    if (previous == nullptr) continue;
    return previous->header.signature == fo4::Signature::from_string("QUST") && start_game_enabled(*previous);
  }
  return false;
}

struct SeqQuests {
  std::vector<std::byte> bytes;
  std::vector<std::string> names;
};

SeqQuests seq_quests(const fo4::Plugin& plugin, const fo4::env::Environment& env) {
  if (plugin.header.masters.size() > 255) {
    throw Refusal{"TooManyMasters", "Cannot encode SEQ IDs for a plugin with more than 255 masters"};
  }
  const auto position = env.find_plugin(plugin.key.filename()).value_or(env.plugins().size());
  SeqQuests out;
  for (const auto* record : fo4::collect_records(plugin)) {
    if (record->header.signature != fo4::Signature::from_string("QUST") || !start_game_enabled(*record)) continue;
    if (enabled_earlier(env, position, record->form_key)) continue;
    std::uint32_t raw = 0;
    try {
      raw = fo4::encode_plugin_form_id(record->form_key, fo4::plugin_form_id_context(plugin)).value();
    } catch (const fo4::FormIdError& error) {
      throw Refusal{"SeqFormIdInvalid", error.what()};
    }
    for (int shift = 0; shift < 32; shift += 8) out.bytes.push_back(static_cast<std::byte>((raw >> shift) & 0xFFu));
    const auto editor = fo4::record_editor_id(*record);
    out.names.push_back((editor.empty() ? std::string("(no EditorID)") : editor) + " [" +
                        record->form_key.to_string() + "]");
  }
  return out;
}

nlohmann::json write_seq(const fo4::Plugin& source, const fo4::env::Environment& env,
                         const std::filesystem::path& output_dir) {
  auto plugin = source;
  stamp_from_env(plugin, env);
  const auto quests = seq_quests(plugin, env);
  const std::string name(plugin.key.filename());
  if (quests.names.empty()) {
    return edit_reply("'" + name + "' has no newly start-game-enabled quests, so it does not need a SEQ file.");
  }
  auto file = utf8_path(name);
  file.replace_extension(".seq");
  const auto output = output_dir / file;
  try {
    std::filesystem::create_directories(output_dir);
    fo4::io::write_file_atomic(output, quests.bytes);
  } catch (const std::exception& error) {
    throw Refusal{"SeqWriteFailed", error.what()};
  }
  const auto utf8_text = [](const std::filesystem::path& path) {
    const auto text = path.u8string();
    return std::string(text.begin(), text.end());
  };
  auto report = "Wrote " + utf8_text(output) + " with " + std::to_string(quests.names.size()) +
                " start-game-enabled quest(s):";
  const auto shown = std::min<std::size_t>(quests.names.size(), 50);
  for (std::size_t i = 0; i < shown; ++i) report += "\n  " + quests.names[i];
  if (quests.names.size() > shown) report += "\n  ... and " + std::to_string(quests.names.size() - shown) + " more";
  report += "\nDeploy it as Data/Seq/" + utf8_text(file) + " alongside the plugin.";
  return edit_reply(std::move(report));
}

std::string skip_text(const fo4::InnrSkip& item) {
  std::string text = "skipped ";
  if (item.key != fo4::FormKey{}) text += item.key.to_string() + " ";
  if (!item.plugin.empty()) text += "(" + std::string(item.plugin.filename()) + ") ";
  return text + "- " + item.reason;
}

nlohmann::json export_innr(const fo4::env::Environment& env, const char* plugins_csv) {
  const auto names = split_csv(plugins_csv);
  if (names.empty()) throw Refusal{"InnrNeedsSources", "Choose at least one plugin to export."};
  std::set<std::size_t> indices;
  for (const auto& name : names) {
    const auto index = env.find_plugin(name);
    if (!index) throw Refusal{"SourcePluginNotLoaded", "Plugin is not loaded: " + name};
    indices.insert(*index);
  }
  std::vector<const fo4::Plugin*> plugins;
  for (const auto index : indices) plugins.push_back(&env.plugin(index));

  const auto exported = fo4::export_innr_json(plugins);
  if (exported.status != fo4::InnrStatus::ok) throw Refusal{"ExportInnrFailed", exported.message};
  auto skipped = nlohmann::json::array();
  for (const auto& item : exported.skipped) skipped.push_back(skip_text(item));
  return edit_reply({{"records", exported.records},
                     {"skipped", std::move(skipped)},
                     {"json", nlohmann::json::parse(exported.json)}});
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_rebuild_location_refs(radicle_plugin* plugin, const radicle_env* env,
                                                    uint8_t** out_bytes, size_t* out_size) {
  return reply_json("rebuilding location data failed", out_bytes, out_size, [&] {
    if (!plugin || !env) throw std::invalid_argument("plugin and env are required");
    return location_refs(plugin->value, env->value);
  });
}

radicle_status radicle_plugin_write_seq(const radicle_plugin* plugin, const radicle_env* env, const char* output_dir,
                                        uint8_t** out_bytes, size_t* out_size) {
  return reply_json("writing the SEQ file failed", out_bytes, out_size, [&] {
    if (!plugin || !env || !output_dir) throw std::invalid_argument("plugin, env and output_dir are required");
    return write_seq(plugin->value, env->value, utf8_path(output_dir));
  });
}

radicle_status radicle_env_export_innr(const radicle_env* env, const char* plugins_csv, uint8_t** out_bytes,
                                       size_t* out_size) {
  return reply_json("exporting INNR rules failed", out_bytes, out_size, [&] {
    if (!env) throw std::invalid_argument("env is required");
    return export_innr(env->value, plugins_csv);
  });
}

}
