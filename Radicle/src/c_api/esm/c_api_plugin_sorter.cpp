#include "fo4/c_api_plugin_forms.h"

#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_refusal.hpp"

#include <fo4/archive/assets.hpp>
#include <fo4/environment/strings.hpp>
#include <fo4/patch/list_merge.hpp>
#include <fo4/plugin/writer.hpp>
#include <fo4/text/encoding.hpp>

#include <algorithm>
#include <array>
#include <cctype>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <unordered_map>

using namespace radicle_c_detail;

namespace {

constexpr std::size_t k_max_sorter_rows = 20000;

class TableLookup final : public fo4::LocalizedStringLookup {
 public:
  void add(std::size_t plugin, const std::vector<fo4::env::PluginStringTable>& tables) {
    auto& slot = tables_[plugin];
    for (const auto& table : tables) {
      auto& strings = slot[static_cast<std::size_t>(table.source)];
      for (const auto& entry : table.table.entries) {
        strings.emplace(entry.id, std::string(reinterpret_cast<const char*>(entry.text.data()), entry.text.size()));
      }
    }
  }

  std::optional<std::string_view> lookup_field(std::size_t plugin, fo4::Signature record, fo4::Signature subrecord,
                                               std::uint32_t id) const noexcept override {
    const auto found = tables_.find(plugin);
    if (found == tables_.end()) return std::nullopt;
    const auto& strings = found->second[static_cast<std::size_t>(fo4::env::string_source(record, subrecord))];
    const auto text = strings.find(id);
    if (text == strings.end()) return std::nullopt;
    return std::string_view{text->second};
  }

 private:
  std::map<std::size_t, std::array<std::unordered_map<std::uint32_t, std::string>, 3>> tables_;
};

std::string language_of(const char* value) {
  const std::string_view language = value != nullptr ? value : "";
  if (language.empty()) return "en";
  if (!std::all_of(language.begin(), language.end(), [](unsigned char ch) { return std::isalnum(ch) != 0; })) {
    throw Refusal{"InvalidStringLanguage", "string table language must be an alphanumeric token"};
  }
  return fo4::text::fold(language);
}

fo4::patch::SorterRules rules_from(const std::string& path) {
  if (path.empty()) return fo4::patch::default_sorter_rules();
  std::ifstream file(utf8_path(path), std::ios::binary);
  if (!file) throw Refusal{"SorterRulesUnreadable", "cannot read " + path};
  std::ostringstream text;
  text << file.rdbuf();
  try {
    return fo4::patch::parse_sorter_rules(text.str());
  } catch (const std::exception& error) {
    throw Refusal{"SorterRulesInvalid", error.what()};
  }
}

void load_strings(TableLookup& lookup, const fo4::env::Environment& env, const std::vector<std::string>& scope,
                  const std::string& language, const std::filesystem::path& data_dir) {
  std::set<std::string> wanted;
  for (const auto& name : scope) wanted.insert(fo4::text::fold(name));
  std::vector<std::string> names;
  for (const auto& info : env.plugins()) names.emplace_back(info.key.filename());
  std::optional<fo4::archive::AssetOpenResult> assets;
  for (std::size_t index = 0; index < env.plugins().size(); ++index) {
    const auto& info = env.plugins()[index];
    if (!info.localized) continue;
    if (!wanted.empty() && !wanted.contains(fo4::text::fold(info.key.filename()))) continue;
    std::vector<std::filesystem::path> directories{info.path.parent_path() / "Strings"};
    if (!data_dir.empty()) directories.push_back(data_dir / "Strings");
    try {
      auto tables = fo4::env::load_plugin_string_tables(directories, env.plugin(index), language);
      if (tables.size() != 3 && !data_dir.empty()) {
        if (!assets) {
          const std::vector<std::filesystem::path> roots{data_dir};
          assets = fo4::archive::AssetResolver::open_roots(roots, fo4::archive::archive_load_order(data_dir, {}, names),
                                                           fo4::archive::ArchiveFailurePolicy::skip);
        }
        tables = fo4::env::load_plugin_string_tables(directories, env.plugin(index), language, &assets->resolver);
      }
      lookup.add(index, tables);
    } catch (const std::exception&) {
      // Unreadable tables leave the plugin's rows reported as localized_unresolved.
    }
  }
}

nlohmann::json row_json(const fo4::patch::SorterRow& row) {
  return {{"key", row.key.to_string()},
          {"type", row.signature.to_string()},
          {"editorId", row.editor_id},
          {"oldName", row.old_name},
          {"newName", row.new_name},
          {"rule", row.rule_id},
          {"status", std::string(fo4::patch::sorter_row_status_name(row.status))},
          {"reason", row.reason}};
}

struct SorterPlan {
  std::vector<fo4::patch::SorterRow> rows;
  std::vector<fo4::patch::SorterRow> planned;
  std::map<std::string, std::size_t> counts;
  bool truncated{false};
};

SorterPlan plan_rows(const fo4::env::Environment& env, const fo4::patch::SorterRules& rules,
                     const fo4::patch::SorterOptions& options) {
  SorterPlan plan;
  plan.rows = fo4::patch::plan_sorter_rows(env, rules, options);
  for (const auto& row : plan.rows) {
    ++plan.counts[std::string(fo4::patch::sorter_row_status_name(row.status))];
    if (row.status == fo4::patch::SorterRowStatus::planned) plan.planned.push_back(row);
  }
  plan.truncated = plan.planned.size() > k_max_sorter_rows;
  if (plan.truncated) plan.planned.resize(k_max_sorter_rows);
  return plan;
}

std::string preview(const SorterPlan& plan, const std::string& patch_name, fo4::patch::SorterStyle style) {
  auto shown = nlohmann::json::array();
  for (const auto& row : plan.rows) {
    if (row.status == fo4::patch::SorterRowStatus::no_name ||
        row.status == fo4::patch::SorterRowStatus::already_tagged) {
      continue;
    }
    if (row.status == fo4::patch::SorterRowStatus::planned && shown.size() >= k_max_sorter_rows) continue;
    shown.push_back(row_json(row));
  }
  const nlohmann::json report{{"patch", patch_name},
                              {"style", std::string(fo4::patch::sorter_style_name(style))},
                              {"counts", plan.counts},
                              {"truncated", plan.truncated},
                              {"rows", std::move(shown)}};
  return report.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

nlohmann::json apply_plan(const fo4::env::Environment& env, const SorterPlan& plan, const std::string& patch_name,
                          fo4::Plugin& target, const fo4::LocalizedStringLookup& lookup) {
  const bool fresh = target.groups.empty();
  auto built = fo4::patch::build_sorter_patch(env, plan.planned, target, &lookup);
  target = fresh ? fo4::set_plugin_light_flag(std::move(built.patch), true) : std::move(built.patch);
  auto result = "Sorter patch " + patch_name + ": tagged " + std::to_string(built.written) + " item(s)";
  if (fresh) result += ", ESL-flagged";
  if (built.skipped != 0) result += ", " + std::to_string(built.skipped) + " already in the patch";
  if (plan.truncated) result += ", more items remain; run again to tag the rest";
  if (const auto innr = plan.counts.find("innr_instance"); innr != plan.counts.end()) {
    result += ", " + std::to_string(innr->second) + " instance-named item(s) left alone";
  }
  if (const auto missing = plan.counts.find("localized_unresolved"); missing != plan.counts.end()) {
    result += ", " + std::to_string(missing->second) + " skipped for missing string tables";
  }
  return edit_reply(result + ". Ensure " + patch_name + " loads last. SavePlugin to persist.", true);
}

nlohmann::json item_sorter(const fo4::env::Environment& env, const radicle_sorter_request& request,
                           radicle_plugin* patch) {
  const auto text = [](const char* value) { return trimmed(value != nullptr ? value : ""); };
  const auto patch_name = text(request.patch_name);
  const auto style_name = text(request.style);
  const auto style = fo4::patch::parse_sorter_style(style_name.empty() ? "bracket" : style_name);
  if (!style) throw Refusal{"InvalidSorterStyle", "style must be bracket, icon_braces or icon_parens"};
  const auto language = language_of(request.language);
  const auto rules = rules_from(text(request.rules_path));
  try {
    fo4::patch::SorterOptions options;
    options.style = *style;
    options.plugins = split_csv(request.plugins_csv);
    options.excluded = split_csv(request.excluded_csv);
    TableLookup lookup;
    load_strings(lookup, env, options.plugins, language, utf8_path(text(request.data_dir)));
    options.strings = &lookup;
    const auto plan = plan_rows(env, rules, options);
    nlohmann::json out;
    if (patch == nullptr) {
      out = edit_reply(preview(plan, patch_name, *style));
    } else if (plan.planned.empty()) {
      out = edit_reply("Nothing to tag: no item name needs a tag with these rules and scope.");
    } else {
      out = apply_plan(env, plan, patch_name, patch->value, lookup);
    }
    out["planned"] = plan.planned.size();
    return out;
  } catch (const std::exception& error) {
    throw Refusal{"SorterPatchFailed", error.what()};
  }
}

}  // namespace

extern "C" radicle_status radicle_env_item_sorter(const radicle_env* env, const radicle_sorter_request* request,
                                                  radicle_plugin* patch, uint8_t** out_bytes, size_t* out_size) {
  return reply_json("the item sorter failed", out_bytes, out_size, [&] {
    if (!env || !request) throw std::invalid_argument("env and request are required");
    return item_sorter(env->value, *request, patch);
  });
}
