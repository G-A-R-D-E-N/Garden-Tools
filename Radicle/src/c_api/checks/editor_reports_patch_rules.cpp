#include "editor_reports.hpp"

#include "fo4/environment/strings.hpp"
#include "fo4/forms/patch_rules.hpp"
#include "fo4/plugin/batch_patch.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <algorithm>
#include <cctype>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <optional>
#include <stdexcept>
#include <system_error>
#include <vector>

namespace radicle_editor_reports {

namespace {

constexpr std::size_t k_default_preview_rows = 200;
constexpr std::size_t k_max_preview_rows = 5000;
constexpr std::size_t k_shown_skips = 50;
constexpr std::size_t k_shown_errors = 5;
constexpr std::uintmax_t k_max_rule_file_bytes = 4u * 1024u * 1024u;

std::string trimmed(std::string_view value) {
  while (!value.empty() && std::isspace(static_cast<unsigned char>(value.front()))) value.remove_prefix(1);
  while (!value.empty() && std::isspace(static_cast<unsigned char>(value.back()))) value.remove_suffix(1);
  return std::string(value);
}

std::string lowered(std::string_view value) {
  std::string out(value);
  for (auto& c : out) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return out;
}

std::expected<fo4::PatchRuleSet, Failure> load_rules(std::string text, const std::string& path_text) {
  if (trimmed(text).empty()) {
    if (path_text.empty()) return refuse("RulesMissing", "Provide rules_json or rules_path.");
    const auto path = radicle_c_detail::utf8_path(path_text);
    std::error_code ec;
    const auto size = std::filesystem::file_size(path, ec);
    if (ec) return refuse("RulesFileUnreadable", "Cannot read the rules file: " + path_text);
    if (size > k_max_rule_file_bytes) return refuse("RulesFileTooLarge", "The rules file is over 4 MiB.");
    std::ifstream stream(path, std::ios::binary);
    if (!stream) return refuse("RulesFileUnreadable", "Cannot read the rules file: " + path_text);
    text.assign(std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>());
  }
  auto parsed = fo4::parse_patch_rule_set(text);
  if (!parsed) return refuse(parsed.error().code, parsed.error().message);
  return std::move(*parsed);
}

std::optional<fo4::FormKey> find_editor_id(const fo4::Plugin& plugin, const std::string& wanted) {
  for (const auto* record : fo4::collect_records(plugin)) {
    if (lowered(fo4::record_editor_id(*record)) == wanted) return record->form_key;
  }
  return std::nullopt;
}

std::optional<fo4::FormKey> resolve_value(const Call& call, std::string_view value) {
  if (value.find(':') != std::string_view::npos) {
    try {
      return fo4::FormKey::parse(value);
    } catch (const std::exception&) {
      return std::nullopt;
    }
  }
  const auto wanted = lowered(value);
  if (call.env) {
    for (std::size_t i = 0; i < call.env->value.plugins().size(); ++i) {
      if (const auto found = find_editor_id(call.env->value.plugin(i), wanted)) return found;
    }
  }
  return call.patch ? find_editor_id(call.patch->value, wanted) : std::nullopt;
}

std::optional<std::size_t> loaded_index(const Call& call, const fo4::PluginKey& key) {
  if (!call.env) return std::nullopt;
  for (std::size_t i = 0; i < call.env->value.plugins().size(); ++i) {
    if (call.env->value.plugin(i).key == key) return i;
  }
  return std::nullopt;
}

void ensure_owner_master(const Call& call, fo4::Plugin& plugin, const fo4::PluginKey& owner) {
  if (owner.empty() || owner == plugin.key) return;
  for (const auto& master : plugin.header.masters) {
    if (master.key == owner) return;
  }
  const auto owner_index = loaded_index(call, owner);
  if (!owner_index) return;
  const auto target_index = loaded_index(call, plugin.key);
  if (target_index && *target_index <= *owner_index) {
    throw std::runtime_error("Master " + std::string(owner.filename()) + " does not load before " +
                             std::string(plugin.key.filename()) +
                             "; a master must precede the plugin that declares it");
  }
  const auto kind = fo4::classify_plugin_kind(call.env->value.plugin(*owner_index).header.tes4_flags, owner);
  std::vector<fo4::MasterDescriptor> masters;
  bool placed = false;
  for (const auto& master : plugin.header.masters) {
    const auto declared = loaded_index(call, master.key);
    if (!placed && declared && *declared > *owner_index) {
      masters.push_back({owner, kind});
      placed = true;
    }
    masters.push_back({master.key, master.kind});
  }
  if (!placed) masters.push_back({owner, kind});
  plugin = fo4::remap_plugin_masters(std::move(plugin), std::move(masters));
}

std::optional<std::string> display_name(const Call& call,
                                        std::optional<fo4::env::StringTables>& tables,
                                        const fo4::Plugin& plugin,
                                        const fo4::Record& record) {
  const auto full = fo4::record_full_name(plugin, record);
  if (full.state != fo4::RecordNameState::present) return std::nullopt;
  if (!full.value.localized()) return fo4::text::bytes_to_utf8(full.value.inline_text());
  if (!call.env || call.data_dir.empty()) return std::nullopt;
  for (std::size_t i = 0; i < call.env->value.plugins().size(); ++i) {
    if (&call.env->value.plugin(i) != &plugin) continue;
    if (!tables) {
      std::vector<std::string> names;
      for (const auto& info : call.env->value.plugins()) names.emplace_back(info.key.filename());
      const auto archives = fo4::archive::archive_load_order(call.data_dir, {}, names);
      const std::vector<std::filesystem::path> roots{call.data_dir};
      const auto opened =
          fo4::archive::AssetResolver::open_roots(roots, archives, fo4::archive::ArchiveFailurePolicy::skip);
      tables = fo4::env::StringTables::load_from_assets(call.env->value, "en", opened.resolver);
    }
    const auto found = tables->lookup(i, fo4::env::StringSource::normal, *full.value.id);
    if (!found || found->empty()) return std::nullopt;
    return std::string(*found);
  }
  return std::nullopt;
}

fo4::PatchRuleHost rule_host(const Call& call, std::optional<fo4::env::StringTables>& tables) {
  fo4::PatchRuleHost host;
  host.resolve_value = [&call](std::string_view value) { return resolve_value(call, value); };
  host.winner_signature = [&call](const fo4::FormKey& key) -> std::optional<fo4::Signature> {
    const auto* winner = call.env ? call.env->value.winner(key) : nullptr;
    if (!winner) return std::nullopt;
    return winner->record->header.signature;
  };
  host.ensure_master = [&call](fo4::Plugin& plugin, const fo4::PluginKey& owner) {
    ensure_owner_master(call, plugin, owner);
  };
  host.display_name = [&call, &tables](const fo4::Plugin& plugin, const fo4::Record& record) {
    return display_name(call, tables, plugin, record);
  };
  return host;
}

std::expected<fo4::PatchPlan, Failure> plan_rules(const Call& call,
                                                  const fo4::PatchRuleSet& rules,
                                                  const fo4::PatchRuleHost& host,
                                                  const std::string& patch_name) {
  // No optional here: GCC 13 -O3 reports a false -Wmaybe-uninitialized on comparing one.
  constexpr auto no_patch = static_cast<std::size_t>(-1);
  std::size_t patch_index = no_patch;
  if (call.env && !patch_name.empty()) patch_index = call.env->value.find_plugin(patch_name).value_or(no_patch);
  std::vector<const fo4::Plugin*> load_order;
  if (call.env) {
    for (std::size_t i = 0; i < call.env->value.plugins().size(); ++i) {
      if (patch_index != i) load_order.push_back(&call.env->value.plugin(i));
    }
  }
  bool localized = false;
  if (call.patch)
    localized = call.patch->value.header.tes4_flags.is_localized();
  else if (patch_index != no_patch)
    localized = call.env->value.plugins()[patch_index].localized;
  auto plan = fo4::plan_patch_rules(load_order, rules, host, localized);
  if (!plan) return refuse(plan.error().code, plan.error().message);
  return std::move(*plan);
}

std::string skipped_note(const fo4::PatchPlan& plan) {
  if (plan.skipped.empty()) return {};
  std::string note = "\n" + std::to_string(plan.skipped.size()) + " rule action(s) were skipped:";
  for (std::size_t i = 0; i < std::min(plan.skipped.size(), k_shown_errors); ++i) {
    const auto& skip = plan.skipped[i];
    note += "\n  " + (skip.editor_id.empty() ? skip.key.to_string() : skip.editor_id) + " [" + skip.key.to_string() +
            "] " + skip.rule + ": " + skip.reason;
  }
  if (plan.skipped.size() > k_shown_errors) note += "\n  ... run patch_rules_preview to see the rest.";
  return note;
}

nlohmann::json preview_json(const fo4::PatchPlan& plan, std::size_t limit) {
  nlohmann::json rows = nlohmann::json::array();
  for (std::size_t i = 0; i < std::min(plan.changes.size(), limit); ++i) {
    const auto& change = plan.changes[i];
    rows.push_back({{"formKey", change.key.to_string()},
                    {"editorId", change.editor_id},
                    {"signature", change.signature.to_string()},
                    {"plugin", change.plugin},
                    {"rule", change.rule},
                    {"field", change.field},
                    {"oldValue", change.old_value},
                    {"newValue", change.new_value}});
  }
  nlohmann::json skipped = nlohmann::json::array();
  for (std::size_t i = 0; i < std::min(plan.skipped.size(), k_shown_skips); ++i) {
    const auto& skip = plan.skipped[i];
    skipped.push_back({{"formKey", skip.key.to_string()},
                       {"editorId", skip.editor_id},
                       {"rule", skip.rule},
                       {"reason", skip.reason}});
  }
  const bool truncated = plan.changes.size() > rows.size();
  return {{"dryRun", true},
          {"recordsMatched", plan.records_matched},
          {"changeCount", plan.changes.size()},
          {"unchanged", plan.unchanged},
          {"skippedCount", plan.skipped.size()},
          {"truncated", truncated},
          {"rows", std::move(rows)},
          {"skipped", std::move(skipped)}};
}

Reply apply_plan(radicle_plugin& patch,
                 const std::string& patch_name,
                 const fo4::PatchPlan& plan,
                 const fo4::PatchRuleHost& host) {
  if (plan.changes.empty()) {
    if (!plan.skipped.empty()) return nlohmann::json("No change was made." + skipped_note(plan));
    return nlohmann::json("No change: no record matches the rules or every matched value is already as requested.");
  }
  auto applied = fo4::apply_patch_plan(patch.value, plan, host);
  if (applied.failed != 0) {
    std::string message = std::to_string(applied.failed) + " change(s) failed; nothing was staged.";
    for (std::size_t i = 0; i < std::min(applied.errors.size(), k_shown_errors); ++i)
      message += "\n  " + applied.errors[i];
    return refuse("PatchRulesFailed", std::move(message));
  }
  if (!applied.plugin)
    return nlohmann::json("No change: '" + patch_name + "' already has these values." + skipped_note(plan));
  patch.value = std::move(*applied.plugin);
  return nlohmann::json("Patch rules applied to " + std::to_string(applied.records) + " record(s) in '" + patch_name +
                        "' (" + std::to_string(applied.applied) + " change(s), " + std::to_string(applied.inserted) +
                        " new override(s)). SavePlugin to persist." + skipped_note(plan));
}

std::expected<std::size_t, Failure> preview_limit(const nlohmann::json& value) {
  if (value.is_null()) return k_default_preview_rows;
  if (value.is_number_unsigned() && value.get<std::uint64_t>() > 0)
    return static_cast<std::size_t>(std::min<std::uint64_t>(value.get<std::uint64_t>(), k_max_preview_rows));
  return refuse("InvalidLimit", "limit must be a positive integer");
}

}  // namespace

// Arguments: rulesJson, rulesPath, patchPlugin, limit.
Reply patch_rules_preview(const Call& call) {
  const auto limit = preview_limit(call.arg(3));
  if (!limit) return std::unexpected(limit.error());
  const auto rules = load_rules(call.text(0), trimmed(call.text(1)));
  if (!rules) return std::unexpected(rules.error());
  std::optional<fo4::env::StringTables> tables;
  const auto plan = plan_rules(call, *rules, rule_host(call, tables), trimmed(call.text(2)));
  if (!plan) return std::unexpected(plan.error());
  return preview_json(*plan, *limit);
}

// Arguments: patchPlugin, rulesJson, rulesPath.
Reply patch_rules_apply(const Call& call) {
  const auto patch_name = trimmed(call.text(0));
  if (patch_name.empty()) return refuse("PatchPluginMissing", "Provide patch_plugin.");
  const auto rules = load_rules(call.text(1), trimmed(call.text(2)));
  if (!rules) return std::unexpected(rules.error());
  if (!call.patch) return refuse("TargetPluginNotLoaded", "Target plugin is not loaded yet: " + patch_name);
  try {
    std::optional<fo4::env::StringTables> tables;
    const auto host = rule_host(call, tables);
    const auto plan = plan_rules(call, *rules, host, patch_name);
    if (!plan) return std::unexpected(plan.error());
    return apply_plan(*call.patch, patch_name, *plan, host);
  } catch (const std::exception& error) {
    return refuse("PatchRulesFailed", error.what());
  }
}

}  // namespace radicle_editor_reports
