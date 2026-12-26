#include "fo4/c_api_plugin_ops.h"

#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_json_reply.hpp"

#include "fo4/archive/asset_scan.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/forms/object_bounds.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/structure.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/text/encoding.hpp"

#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

// --- c_api_object_bounds.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using nlohmann::json;

constexpr std::size_t k_bounds_rows = 2000;

struct MeasuredBounds {
  std::optional<fo4::forms::ObjectBounds> bounds;
  std::string path;
  std::string problem;
};

json bounds_json(const std::optional<fo4::forms::ObjectBounds>& bounds) {
  if (!bounds) return nullptr;
  return json::array({bounds->min_x, bounds->min_y, bounds->min_z, bounds->max_x, bounds->max_y, bounds->max_z});
}

MeasuredBounds measure_model(const fo4::archive::AssetResolver& assets, const std::string& model) {
  std::vector<std::string> candidates;
  try {
    candidates = fo4::archive::asset_path_candidates(model);
  } catch (const std::exception&) {
    return {std::nullopt, model, "The model path is not a usable Data path"};
  }
  for (auto at = candidates.rbegin(); at != candidates.rend(); ++at) {
    const auto location = assets.locate(*at);
    if (!location) continue;
    try {
      const auto bounds = fo4::nif::model_object_bounds(fo4::nif::read_nif(assets.read(*location)));
      if (!bounds) return {std::nullopt, *at, "The model has no geometry"};
      return {bounds, *at, {}};
    } catch (const std::exception& error) {
      return {std::nullopt, *at, std::string("The model could not be read: ") + error.what()};
    }
  }
  return {std::nullopt, candidates.empty() ? model : candidates.back(),
          "The model was not found in the loose files or archives"};
}

}  // namespace

extern "C" {

radicle_status radicle_plugin_recalculate_object_bounds(radicle_plugin* plugin, const char* request_json,
                                                        uint8_t** out_json, size_t* out_size) {
  clear_error();
  if (!radicle_c_detail::all_present(plugin, request_json, out_json, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "plugin, request_json, out_json and out_size are required");
  radicle_c_detail::zero_outs(out_json, out_size);
  return radicle_c_detail::guard_io_exceptions("radicle_plugin_recalculate_object_bounds failed",
                                               [&]() -> radicle_status {
    const auto request = json::parse(request_json, nullptr, false);
    if (!request.is_object()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "request_json must be a JSON object");
    std::vector<std::filesystem::path> roots;
    for (const auto& root : request.at("roots")) roots.push_back(utf8_path(root.get<std::string>()));
    std::vector<std::filesystem::path> archives;
    for (const auto& archive : request.at("archives")) archives.push_back(utf8_path(archive.get<std::string>()));
    const auto opened =
        fo4::archive::AssetResolver::open_roots(roots, archives, fo4::archive::ArchiveFailurePolicy::skip);

    auto skipped = json::array();
    std::size_t skipped_count = 0;
    std::vector<const fo4::Record*> targets;
    const auto& keys = request.at("form_keys");
    if (keys.empty()) {
      for (const auto* record : fo4::collect_records(plugin->value)) {
        if (record->undecodable || !fo4::forms::takes_object_bounds(record->header.signature)) continue;
        if (fo4::forms::object_bounds_model(*record)) targets.push_back(record);
      }
    } else {
      std::set<std::string> seen;
      for (const auto& item : keys) {
        const auto key = fo4::FormKey::parse(item.get<std::string>());
        if (!seen.insert(key.to_string()).second) continue;
        const auto* record = fo4::find_record(plugin->value, key);
        std::string reason;
        if (record == nullptr) {
          reason = "The record is not in this plugin";
        } else if (record->undecodable) {
          reason = "The record could not be read";
        } else if (!fo4::forms::takes_object_bounds(record->header.signature)) {
          reason = record->header.signature.to_string() + " records have no object bounds";
        } else if (!fo4::forms::object_bounds_model(*record)) {
          reason = "The record names no model";
        }
        if (reason.empty()) {
          targets.push_back(record);
          continue;
        }
        ++skipped_count;
        skipped.push_back({{"formKey", key.to_string()}, {"reason", reason}});
      }
    }

    std::map<std::string, MeasuredBounds> measured;
    std::vector<std::pair<fo4::FormKey, fo4::forms::ObjectBounds>> writes;
    auto changed = json::array();
    std::size_t unchanged = 0;
    for (const auto* record : targets) {
      const auto model = fo4::text::windows1252_to_utf8(*fo4::forms::object_bounds_model(*record));
      auto found = measured.find(model);
      if (found == measured.end()) found = measured.emplace(model, measure_model(opened.resolver, model)).first;
      const auto& result = found->second;
      const auto editor_id = fo4::editor_id_of(*record).value_or("");
      if (!result.bounds) {
        ++skipped_count;
        if (skipped.size() < k_bounds_rows) {
          skipped.push_back({{"formKey", record->form_key.to_string()},
                             {"editorId", editor_id},
                             {"model", result.path},
                             {"reason", result.problem}});
        }
        continue;
      }
      const auto before = fo4::forms::read_object_bounds(*record);
      if (before && fo4::forms::same_object_bounds(*before, *result.bounds)) {
        ++unchanged;
        continue;
      }
      writes.emplace_back(record->form_key, *result.bounds);
      if (changed.size() < k_bounds_rows) {
        changed.push_back({{"formKey", record->form_key.to_string()},
                           {"editorId", editor_id},
                           {"signature", record->header.signature.to_string()},
                           {"model", result.path},
                           {"before", bounds_json(before)},
                           {"after", bounds_json(result.bounds)}});
      }
    }

    auto unreadable = json::array();
    for (const auto& failure : opened.failures) {
      unreadable.push_back({{"path", fo4::io::utf8(failure.path)}, {"reason", failure.message}});
    }
    json report{{"plugin", std::string(plugin->value.key.filename())},
                {"applied", false},
                {"changedCount", writes.size()},
                {"unchanged", unchanged},
                {"skippedCount", skipped_count},
                {"changed", std::move(changed)},
                {"skipped", std::move(skipped)},
                {"truncated", writes.size() > k_bounds_rows || skipped_count > k_bounds_rows},
                {"skippedArchives", std::move(unreadable)}};
    if (request.value("apply", false) && !writes.empty()) {
      auto next = plugin->value;
      std::size_t written = 0;
      for (const auto& [key, bounds] : writes) {
        if (fo4::forms::set_object_bounds(next, key, bounds) == fo4::forms::ObjectBoundsWrite::written) ++written;
      }
      plugin->value = std::move(next);
      report["applied"] = true;
      report["written"] = written;
    }
    return radicle_c_detail::copy_json(report, out_json, out_size);
  });
}

}
