#include "fo4/environment/plugin_worklist.hpp"

#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/text/encoding.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>

namespace fo4::env {
namespace {

using nlohmann::json;

constexpr std::size_t k_default_limit = 200;
constexpr std::size_t k_max_limit = 5000;

std::string ascii_lower(std::string_view text) {
  std::string out(text);
  for (auto& ch : out) {
    if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
  }
  return out;
}

std::string name_text(std::string_view name) {
  return text::windows1252_to_utf8(name);
}

bool includes_kind(WorklistKind kind, bool is_added, bool is_winner, bool is_conflicted) {
  switch (kind) {
    case WorklistKind::all: return true;
    case WorklistKind::added: return is_added;
    case WorklistKind::overrides: return !is_added;
    case WorklistKind::winning: return is_winner;
    case WorklistKind::losing: return !is_winner;
    case WorklistKind::conflicted: return is_conflicted;
  }
  return true;
}

json worklist_row(const Environment& env, const Record& record, std::span<const RecordRef> versions,
                  std::size_t depth, bool is_added, const RecordRef& winner) {
  json chain = json::array();
  json overridden_by = json::array();
  for (std::size_t index = 0; index < versions.size(); ++index) {
    const auto name = std::string(env.plugins()[versions[index].plugin].key.filename());
    chain.push_back(name);
    if (index > depth) overridden_by.push_back(name);
  }
  return {
      {"FormKey", record.form_key.to_string()},
      {"EditorID", name_text(editor_id_of(record).value_or(std::string{}))},
      {"Type", record.header.signature.to_string()},
      {"Kind", is_added ? "Added" : "Override"},
      {"OverrideDepth", depth},
      {"Origin", std::string(record.form_key.owner().filename())},
      {"OriginLoaded", env.find_plugin(record.form_key.owner().filename()).has_value()},
      {"Winner", std::string(env.plugins()[winner.plugin].key.filename())},
      {"IsWinner", winner.plugin == versions[depth].plugin},
      {"OverriddenBy", std::move(overridden_by)},
      {"Plugins", std::move(chain)},
  };
}

}  // namespace

std::optional<WorklistKind> worklist_kind(std::string_view text) {
  const auto lowered = ascii_lower(text);
  if (lowered.empty() || lowered == "all") return WorklistKind::all;
  if (lowered == "added") return WorklistKind::added;
  if (lowered == "overrides") return WorklistKind::overrides;
  if (lowered == "winning") return WorklistKind::winning;
  if (lowered == "losing") return WorklistKind::losing;
  if (lowered == "conflicted") return WorklistKind::conflicted;
  return std::nullopt;
}

std::string plugin_worklist_json(const Environment& env, std::size_t plugin_index, const WorklistOptions& options) {
  if (plugin_index >= env.plugins().size()) throw EnvironmentError("plugin index is out of range");
  const auto& self_key = env.plugins()[plugin_index].key;
  const auto limit = options.limit == 0 ? k_default_limit : std::min(options.limit, k_max_limit);

  std::size_t added = 0;
  std::size_t overrides = 0;
  std::size_t winning = 0;
  std::size_t losing = 0;
  std::size_t conflicted = 0;
  std::size_t total = 0;
  json rows = json::array();

  for (const auto* record : collect_records(env.plugin(plugin_index))) {
    if (record->header.signature == sig_tes4 || record->form_key.owner().empty()) continue;
    if (options.signature && record->header.signature != *options.signature) continue;

    const auto versions = env.versions(record->form_key);
    const auto self = std::find_if(versions.begin(), versions.end(),
                                   [&](const RecordRef& version) { return version.plugin == plugin_index; });
    if (self == versions.end()) {
      throw EnvironmentError("environment has no version of " + record->form_key.to_string() + " in " +
                             std::string(self_key.filename()));
    }

    const bool is_added = record->form_key.owner() == self_key;
    const auto& winner = *env.winner(record->form_key);
    const bool is_winner = winner.plugin == plugin_index;
    const bool is_conflicted = versions.size() > 1;
    added += is_added;
    overrides += !is_added;
    winning += is_winner;
    losing += !is_winner;
    conflicted += is_conflicted;

    if (!includes_kind(options.kind, is_added, is_winner, is_conflicted)) continue;
    const auto index = total++;
    if (index < options.offset || index - options.offset >= limit) continue;
    rows.push_back(worklist_row(env, *record, versions, static_cast<std::size_t>(self - versions.begin()), is_added,
                                winner));
  }

  return json{{"Plugin", std::string(self_key.filename())},
              {"Total", total},
              {"Offset", std::min(options.offset, total)},
              {"Counts",
               {{"Added", added},
                {"Overrides", overrides},
                {"Winning", winning},
                {"Losing", losing},
                {"Conflicted", conflicted}}},
              {"Rows", std::move(rows)}}
      .dump(-1, ' ', false, json::error_handler_t::replace);
}

}  // namespace fo4::env
