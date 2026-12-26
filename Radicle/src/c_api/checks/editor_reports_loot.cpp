#include "editor_reports.hpp"

#include "fo4/checks/conflict_kind.hpp"
#include "fo4/plugin/maintenance.hpp"

#include <cstdio>
#include <optional>
#include <vector>

namespace radicle_editor_reports {

namespace {

Reply build_loot_report(const radicle_env& env, const std::string& name, std::size_t index) {
  const auto crc = fo4::file_crc32(env.value.plugins()[index].path);
  if (!crc) return refuse("PluginReadFailed", "Cannot read " + env.paths[index]);
  std::vector<const fo4::Plugin*> load_order;
  for (std::size_t i = 0; i <= index; ++i) load_order.push_back(&env.value.plugin(i));
  const auto itm = fo4::find_identical_to_master(load_order, index).size();
  const auto deleted = fo4::count_deleted_records(env.value.plugin(index));

  char crc_text[11];
  std::snprintf(crc_text, sizeof(crc_text), "0x%08lX", static_cast<unsigned long>(*crc));
  const bool dirty = itm != 0 || deleted.references != 0 || deleted.navmeshes != 0;
  std::string yaml = "- name: '" + name + "'\n";
  yaml += dirty ? "  dirty:\n" : "  clean:\n";
  yaml += "    - crc: " + std::string(crc_text) + "\n";
  yaml += "      util: 'PluginEditTool'\n";
  if (dirty) {
    yaml += "      itm: " + std::to_string(itm) + "\n";
    yaml += "      udr: " + std::to_string(deleted.references) + "\n";
    yaml += "      nav: " + std::to_string(deleted.navmeshes) + "\n";
  }
  return nlohmann::json(std::move(yaml));
}

}  // namespace

Reply loot_cleaning_report(const Call& call) {
  const auto name = call.text(0);
  if (name.empty()) return refuse("PluginMissing", "Plugin name is empty");
  const auto index = call.env ? call.env->value.find_plugin(name) : std::nullopt;
  if (!index) return refuse("PluginNotLoaded", "Plugin is not loaded: " + name);
  try {
    return build_loot_report(*call.env, name, *index);
  } catch (const std::exception& error) {
    return refuse("LootCleaningReportFailed", error.what());
  }
}

}  // namespace radicle_editor_reports
