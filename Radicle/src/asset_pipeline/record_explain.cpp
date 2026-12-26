#include "fo4/asset_pipeline/record_explain.hpp"

#include "fo4/archive/asset_scan.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include "fo4/asset_pipeline/asset_collect.hpp"
#include "fo4/core/formid.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <deque>
#include <exception>
#include <map>
#include <optional>
#include <set>
#include <tuple>
#include <utility>

namespace fo4::archive {
namespace {

// Forms below this local id in the game master are built into the engine and have no record.
constexpr std::uint32_t k_first_record_id = 0x800;

struct LinkContext {
  PluginFormIdContext ids;
  FormLinkTypeLookup types;
};

struct Walk {
  const env::Environment& env;
  const AssetResolver& assets;
  std::size_t limit;
  nlohmann::json rows = nlohmann::json::array();
  nlohmann::json warnings = nlohmann::json::array();
  bool truncated{false};
  std::map<std::size_t, LinkContext> contexts{};

  bool add(nlohmann::json row) {
    if (rows.size() >= limit) {
      truncated = true;
      return false;
    }
    rows.push_back(std::move(row));
    return true;
  }

  const LinkContext& context(std::size_t plugin) {
    auto found = contexts.find(plugin);
    if (found == contexts.end()) {
      const auto& source = env.plugin(plugin);
      auto lookup = [&env = env](const FormKey& key) -> std::optional<Signature> {
        const auto* winner = env.winner(key);
        return winner != nullptr ? std::optional<Signature>(winner->record->header.signature) : std::nullopt;
      };
      found = contexts.emplace(plugin, LinkContext{plugin_form_id_context(source), std::move(lookup)}).first;
    }
    return found->second;
  }

  nlohmann::json describe(const env::RecordRef& ref) const {
    std::optional<Record> scratch;
    const Record& record = transient_view(*ref.record, scratch);
    return {{"formKey", record.form_key.to_string()},
            {"signature", record.header.signature.to_string()},
            {"editorId", text::bytes_to_utf8(editor_id_of(record).value_or(std::string{}))},
            {"plugin", std::string(env.plugins()[ref.plugin].key.filename())}};
  }

  nlohmann::json file_row(const char* kind, int depth, const std::string& from, const std::string& path) const {
    nlohmann::json row{{"kind", kind}, {"depth", depth}, {"from", from}, {"path", text::bytes_to_utf8(path)}};
    try {
      row["status"] = "missing";
      for (const auto& candidate : asset_path_candidates(path)) {
        const auto found = assets.locate(candidate);
        if (!found)
          continue;
        row["path"] = text::bytes_to_utf8(candidate);
        if (found->origin == AssetOrigin::loose) {
          row["status"] = "loose";
        } else {
          row["status"] = "archive";
          row["archive"] = io::utf8(assets.archives()[found->archive].path().filename());
        }
        break;
      }
    } catch (const AssetPathError&) {
      row["status"] = "invalid";
    }
    return row;
  }

  void files(const Record& record, int depth) {
    const auto from = record.form_key.to_string();
    std::string failure;
    for (const auto& raw : record_script_names(record, failure)) {
      auto path = text::windows1252_to_utf8(raw);
      std::replace(path.begin(), path.end(), ':', '/');
      auto row = file_row("script", depth, from, "scripts/" + path + ".pex");
      row["name"] = text::windows1252_to_utf8(raw);
      add(std::move(row));
    }
    if (!failure.empty())
      warnings.push_back(from + ": " + failure);
    for (const auto& path : record_schema_asset_strings(record))
      add(file_row("asset", depth, from, path));
  }
};

bool engine_form(const FormKey& key) {
  return key.owner() == PluginKey::from_filename("Fallout4.esm") && key.local().value() < k_first_record_id;
}

std::expected<const env::RecordRef*, ExplainFailure> subject_of(const env::Environment& env,
                                                                const ExplainRequest& request) {
  const auto missing = [&] {
    return std::unexpected(ExplainFailure{"RecordNotFound", "No loaded record matches " + request.record});
  };
  std::optional<std::size_t> plugin;
  if (!request.plugin.empty()) {
    plugin = env.find_plugin(request.plugin);
    if (!plugin)
      return std::unexpected(ExplainFailure{"PluginNotLoaded", "Plugin is not loaded: " + request.plugin});
  }
  FormKey key;
  if (request.record.find(':') != std::string::npos) {
    try {
      key = FormKey::parse(request.record);
    } catch (const std::exception&) {
      return missing();
    }
  } else {
    auto same_ci = [](std::string_view a, std::string_view b) {
      if (a.size() != b.size())
        return false;
      for (std::size_t i = 0; i < a.size(); ++i) {
        auto ca = static_cast<unsigned char>(a[i]);
        auto cb = static_cast<unsigned char>(b[i]);
        if (ca >= 'A' && ca <= 'Z')
          ca = static_cast<unsigned char>(ca - 'A' + 'a');
        if (cb >= 'A' && cb <= 'Z')
          cb = static_cast<unsigned char>(cb - 'A' + 'a');
        if (ca != cb)
          return false;
      }
      return true;
    };
    bool matched_in_plugin = false;
    if (plugin) {
      for (const auto* rec : collect_records(env.plugin(*plugin))) {
        std::optional<Record> scratch;
        const auto edid = editor_id_of(transient_view(*rec, scratch));
        if (edid && same_ci(*edid, request.record)) {
          key = rec->form_key;
          matched_in_plugin = true;
          break;
        }
      }
    }
    if (!matched_in_plugin) {
      const auto* named = env.find_by_editor_id(request.record);
      if (named == nullptr)
        return missing();
      key = named->record->form_key;
    }
  }
  if (plugin) {
    for (const auto& version : env.versions(key)) {
      if (version.plugin == *plugin)
        return &version;
    }
  }
  const auto* winner = env.winner(key);
  if (winner == nullptr)
    return missing();
  return winner;
}

}  // namespace

std::expected<nlohmann::json, ExplainFailure> explain_record(const env::Environment& env, const AssetResolver& assets,
                                                             const ExplainRequest& request) {
  const auto subject = subject_of(env, request);
  if (!subject)
    return std::unexpected(subject.error());

  Walk walk{env, assets, request.limit};
  const FormKey root = (*subject)->record->form_key;
  std::set<FormKey> seen{root};
  std::deque<std::pair<const env::RecordRef*, int>> queue{{*subject, 0}};
  while (!queue.empty() && !walk.truncated) {
    const auto [ref, depth] = queue.front();
    queue.pop_front();
    std::optional<Record> scratch;
    const Record& record = transient_view(*ref->record, scratch);
    const auto from = record.form_key.to_string();
    if (record.undecodable) {
      walk.warnings.push_back(from + ": record could not be decoded");
      continue;
    }
    walk.files(record, depth);
    if (depth >= request.depth)
      continue;

    const auto& context = walk.context(ref->plugin);
    std::set<std::pair<std::string, FormKey>> listed;
    for (const auto& link : collect_record_form_links(record, context.ids, context.types).links) {
      if (link.key.owner().filename().empty())
        continue;
      const auto via = link.subrecord.to_string();
      if (!listed.insert({via, link.key}).second)
        continue;
      nlohmann::json row;
      const auto* target = env.winner(link.key);
      if (target != nullptr) {
        row = walk.describe(*target);
        row["status"] = "found";
      } else {
        row = {{"formKey", link.key.to_string()}, {"status", engine_form(link.key) ? "engine" : "missing"}};
      }
      row["kind"] = "reference";
      row["depth"] = depth + 1;
      row["from"] = from;
      row["via"] = via;
      if (!walk.add(std::move(row)))
        break;
      if (target != nullptr && depth + 1 < request.depth && seen.insert(link.key).second) {
        queue.emplace_back(target, depth + 1);
      }
    }
  }

  nlohmann::json overrides = nlohmann::json::array();
  for (const auto& version : env.versions(root)) {
    overrides.push_back(std::string(env.plugins()[version.plugin].key.filename()));
  }
  return nlohmann::json{{"record", walk.describe(**subject)},
                        {"overrides", std::move(overrides)},
                        {"rows", std::move(walk.rows)},
                        {"truncated", walk.truncated},
                        {"warnings", std::move(walk.warnings)}};
}

std::expected<std::size_t, ExplainFailure> explain_subject_plugin(const env::Environment& env,
                                                                  const ExplainRequest& request) {
  const auto subject = subject_of(env, request);
  if (!subject)
    return std::unexpected(subject.error());
  return (*subject)->plugin;
}

}  // namespace fo4::archive
