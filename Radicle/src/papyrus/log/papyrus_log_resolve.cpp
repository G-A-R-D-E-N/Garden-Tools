#include "fo4/papyrus/papyrus_log_resolve.hpp"

#include "fo4/archive/assets.hpp"
#include "fo4/core/formid.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/papyrus/script_names.hpp"
#include "fo4/plugin/load_order.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <exception>
#include <set>
#include <utility>
#include <vector>

namespace fo4::papyrus::log {

namespace {

RuntimeFormIdContext runtime_context(const env::Environment& environment) {
  std::vector<const Plugin*> load_order;
  load_order.reserve(environment.plugins().size());
  for (std::size_t i = 0; i < environment.plugins().size(); ++i) load_order.push_back(&environment.plugin(i));
  return build_runtime_form_id_context(load_order);
}

ResolvedForm resolve_form(const env::Environment& environment, const RuntimeFormIdContext& context, std::uint32_t raw) {
  ResolvedForm row;
  row.raw = raw;
  const RawFormId id{raw};
  if (id.is_created()) {
    row.status = FormStatus::created;
    return row;
  }
  FormKey key;
  try {
    key = resolve_runtime_form_id(id, context);
  } catch (const FormIdError&) {
    row.status = FormStatus::outside_load_order;
    return row;
  }
  row.form_key = key.to_string();
  const auto* winner = environment.winner(key);
  if (winner == nullptr) {
    row.status = FormStatus::record_missing;
    return row;
  }
  const auto meta = environment.metadata(*winner);
  row.status = FormStatus::resolved;
  row.signature = meta.signature.to_string();
  if (meta.editor_id) row.editor_id = std::string(*meta.editor_id);
  row.winner_plugin = std::string(environment.plugins().at(winner->plugin).key.filename());
  row.deleted = meta.deleted;
  const auto versions = environment.versions(key).size();
  row.override_count = versions > 0 ? versions - 1 : 0;
  return row;
}

ResolvedScript resolve_script(const archive::AssetResolver& assets, const std::string& name) {
  ResolvedScript row;
  row.name = name;
  if (!safeScriptObjectName(name)) {
    row.status = ScriptStatus::invalid;
    return row;
  }
  auto path = "scripts/" + name + ".pex";
  std::ranges::replace(path.begin() + 8, path.end() - 4, ':', '/');
  try {
    const auto key = archive::normalize_asset_path(path);
    const auto found = assets.locate(key);
    if (!found) {
      row.status = ScriptStatus::missing;
    } else if (found->origin == archive::AssetOrigin::loose) {
      row.status = ScriptStatus::loose;
      row.shadows_archive = assets.locate_in_archives(key).has_value();
    } else {
      row.status = ScriptStatus::archive;
      row.archive = assets.archives().at(found->archive).path().filename().string();
    }
  } catch (const std::exception&) {
    row.status = ScriptStatus::invalid;
  }
  return row;
}

}  // namespace

LogAnalysis analyze_papyrus_log(ParsedLog log, const env::Environment& environment, const archive::AssetResolver* assets) {
  LogAnalysis analysis;
  analysis.log = std::move(log);

  std::set<std::uint32_t> seen_forms;
  std::set<std::string> seen_scripts;
  const auto context = runtime_context(environment);
  analysis.scripts_checked = assets != nullptr && (!assets->roots().empty() || !assets->archives().empty());
  for (const auto& group : analysis.log.groups) {
    for (const auto raw : group.form_ids) {
      if (raw != 0 && seen_forms.insert(raw).second) analysis.forms.push_back(resolve_form(environment, context, raw));
    }
    for (const auto& name : group.scripts) {
      if (!seen_scripts.insert(text::fold(name)).second) continue;
      if (analysis.scripts_checked) {
        analysis.scripts.push_back(resolve_script(*assets, name));
      } else {
        analysis.scripts.push_back({name, ScriptStatus::unchecked, {}, false});
      }
    }
  }
  if (!analysis.forms.empty()) {
    analysis.warnings.push_back(
        "Record IDs in the log are matched against the load order loaded now. They are only right when it matches the "
        "load order of the session that wrote the log.");
  }
  return analysis;
}

}  // namespace fo4::papyrus::log
