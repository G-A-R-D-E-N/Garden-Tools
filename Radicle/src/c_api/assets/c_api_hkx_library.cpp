#include "fo4/c_api_hkx_behavior.h"

#include "c_api_hkx_request.hpp"

#include "fo4/archive/assets.hpp"
#include "fo4/hkx/subgraph.hpp"
#include "fo4/io/atomic_write.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/io/sha256.hpp"

#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

namespace radicle_c_detail {

std::string hkx_text(const nlohmann::json& request, const char* key) {
  const auto found = request.find(key);
  if (found == request.end() || found->is_null()) return {};
  if (!found->is_string()) hkx_refuse(std::string(key) + " must be text");
  auto value = found->get<std::string>();
  if (value.find('\0') != std::string::npos) hkx_refuse(std::string(key) + " holds a NUL character");
  return value;
}

std::filesystem::path hkx_path(const nlohmann::json& request, const char* key) {
  return fo4::io::from_utf8(hkx_text(request, key));
}

fo4::hkx::AnimationSourceRequest hkx_sources(const nlohmann::json& request) {
  fo4::hkx::AnimationSourceRequest sources;
  sources.data_dir = hkx_path(request, "data_dir");
  sources.mo2_instance = hkx_path(request, "mo2_instance");
  sources.profile = hkx_text(request, "profile");
  if (sources.mo2_instance.empty() && !sources.profile.empty()) hkx_refuse("mo2_profile needs mo2_instance_dir");
  return sources;
}

radicle_status hkx_reply(const char* what, const char* request_json, uint8_t** out_json, size_t* out_size,
                         const std::function<nlohmann::json(const nlohmann::json&)>& body) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!request_json || !out_json || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "request_json and every output are required");
  }
  return guard_io_exceptions(what, [&]() -> radicle_status {
    const auto request = nlohmann::json::parse(request_json, nullptr, false);
    if (!request.is_object()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "request_json must be a JSON object");
    try {
      return copy_json(body(request), out_json, out_size);
    } catch (const HkxRequestError& error) {
      return fail(error.status, error.what());
    } catch (const fo4::hkx::AnimationSourceError& error) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, error.what());
    } catch (const fo4::archive::AssetPathError& error) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, error.what());
    }
  });
}

}  // namespace radicle_c_detail

namespace {

using namespace radicle_c_detail;
using Json = nlohmann::json;
namespace fs = std::filesystem;
namespace hkx = fo4::hkx;

constexpr std::size_t k_facet_cap = 400;
constexpr std::size_t k_default_page = 200;
constexpr std::size_t k_max_page = 5000;

Json id_list(const std::vector<std::uint64_t>& ids) {
  auto out = Json::array();
  for (const auto id : ids) out.push_back(std::to_string(id));
  return out;
}

Json gap_list(const std::vector<hkx::WeaponGap>& gaps) {
  auto out = Json::array();
  for (const auto& gap : gaps) out.push_back({{"leaf", gap.leaf}, {"message", gap.message}, {"crash", gap.crash}});
  return out;
}

Json provider_json(const hkx::AnimationProvider& provider) {
  return Json{{"label", provider.label},
              {"origin", provider.archive ? "archive" : "loose"},
              {"source", fo4::io::utf8(provider.source)},
              {"file", provider.archive ? std::string() : fo4::io::utf8(provider.file)}};
}

Json optional_provider(const std::optional<hkx::AnimationProvider>& provider) {
  return provider ? provider_json(*provider) : Json(nullptr);
}

Json optional_text(const std::optional<std::string>& text) { return text ? Json(*text) : Json(nullptr); }

Json entry_json(const hkx::AnimationIndexEntry& entry) {
  auto shadowed = Json::array();
  for (const auto& provider : entry.shadowed) shadowed.push_back(provider_json(provider));
  return Json{{"path", entry.path},
              {"kind", std::string(hkx::animation_kind_name(entry.kind))},
              {"project", entry.project},
              {"race", entry.race},
              {"character", entry.character},
              {"folder", entry.folder},
              {"size", entry.size},
              {"provider", provider_json(entry.winner)},
              {"shadowed", std::move(shadowed)}};
}

Json facet_json(const std::vector<std::string>& values) {
  const std::size_t shown = std::min(values.size(), k_facet_cap);
  return Json{{"values", std::vector<std::string>(values.begin(), values.begin() + static_cast<std::ptrdiff_t>(shown))},
              {"hidden", values.size() - shown}};
}

Json actor_json(const hkx::AnimationActorAssets& actor) {
  return Json{{"actor_root", actor.actor_root},
              {"skeleton", optional_text(actor.skeleton)},
              {"skeleton_provider", optional_provider(actor.skeleton_provider)},
              {"skeleton_candidates", actor.skeleton_candidates},
              {"skeleton_nif", optional_text(actor.skeleton_nif)},
              {"skeleton_nif_provider", optional_provider(actor.skeleton_nif_provider)},
              {"body", optional_text(actor.body)},
              {"body_provider", optional_provider(actor.body_provider)},
              {"body_candidates", actor.body_candidates},
              {"body_candidate_total", actor.body_candidate_total},
              {"notes", actor.notes}};
}

struct IndexSnapshot {
  std::string key;
  hkx::AnimationSources sources;
  hkx::AnimationIndex index;
};

std::mutex g_index_mutex;
std::unique_ptr<IndexSnapshot> g_index;

// Constraint: g_index_mutex must be held for as long as the returned snapshot is used.
const IndexSnapshot& index_snapshot(const Json& request, bool refresh) {
  const auto wanted = hkx_sources(request);
  const auto key = fo4::io::utf8(wanted.data_dir) + "|" + fo4::io::utf8(wanted.mo2_instance) + "|" + wanted.profile;
  if (refresh || !g_index || g_index->key != key) {
    auto built = std::make_unique<IndexSnapshot>();
    built->key = key;
    built->sources = hkx::open_animation_sources(wanted);
    built->index = hkx::build_animation_index(built->sources.resolver);
    g_index = std::move(built);
  }
  return *g_index;
}

void refuse_link(const fs::path& path, bool folder) {
  std::error_code ec;
  const auto status = fs::symlink_status(path, ec);
  if (fs::exists(status) && !(folder ? fs::is_directory(status) : fs::is_regular_file(status))) {
    throw HkxRequestError(RADICLE_STATUS_IO_ERROR, "refusing to write through " + fo4::io::utf8(path));
  }
}

}  // namespace

radicle_status radicle_hkx_subgraph_sweep(const char* request_json, uint8_t** out_json, size_t* out_size) {
  return hkx_reply("unknown exception while sweeping subgraphs", request_json, out_json, out_size, [](const Json& request) {
    const auto sweep = hkx::run_subgraph_sweep(hkx_sources(request), {});
    auto failures = Json::array();
    for (const auto& failure : sweep.failures) {
      failures.push_back({{"id", std::to_string(failure.id)},
                          {"behavior", failure.behavior},
                          {"gap_total", failure.gap_total},
                          {"crash_gaps", failure.crash_gaps},
                          {"gaps", gap_list(failure.gaps)}});
    }
    return Json{{"ok", sweep.ok()},
                {"complete", sweep.complete()},
                {"manifests", sweep.manifests},
                {"duplicate_ids", sweep.duplicate_ids},
                {"archives", sweep.archives},
                {"roots", sweep.roots},
                {"weapon_checked", sweep.weapon_checked},
                {"behaviors_read", sweep.behaviors_read},
                {"behaviors_missing", sweep.behaviors_missing},
                {"behaviors_unreadable", sweep.behaviors_unreadable},
                {"behaviors_skipped", sweep.behaviors_skipped},
                {"manifests_unread", sweep.manifests_unread},
                {"unchecked", sweep.unchecked},
                {"failures_total", sweep.failures_total},
                {"failures", std::move(failures)},
                {"truncated_manifests", sweep.truncated_manifests},
                {"truncated_behaviors", sweep.truncated_behaviors},
                {"truncated_failures", sweep.truncated_failures},
                {"incomplete", sweep.incomplete},
                {"weapon_sets", sweep.weapon_sets},
                {"weapon_sets_reason", sweep.weapon_sets_reason},
                {"notes", sweep.notes}};
  });
}

radicle_status radicle_hkx_subgraph_diff(const char* request_json, uint8_t** out_json, size_t* out_size) {
  return hkx_reply("unknown exception while comparing subgraphs", request_json, out_json, out_size, [](const Json& request) {
    const auto diff = hkx::run_subgraph_diff(hkx_sources(request), {});
    auto clusters = Json::array();
    for (const auto& cluster : diff.clusters) {
      clusters.push_back({{"behavior", cluster.first}, {"new_manifests", cluster.second}});
    }
    return Json{{"complete", diff.complete()},
                {"vanilla_manifests", diff.vanilla_manifests},
                {"modded_manifests", diff.modded_manifests},
                {"new_ids_total", diff.new_ids_total},
                {"gone_ids_total", diff.gone_ids_total},
                {"new_behaviors_total", diff.new_behaviors_total},
                {"clusters_total", diff.clusters_total},
                {"new_weapon_total", diff.new_weapon_total},
                {"weapon_unread", diff.weapon_unread},
                {"weapon_missing", diff.weapon_missing},
                {"weapon_unreadable", diff.weapon_unreadable},
                {"weapon_skipped", diff.weapon_skipped},
                {"manifests_unread", diff.manifests_unread},
                {"new_ids", id_list(diff.new_ids)},
                {"gone_ids", id_list(diff.gone_ids)},
                {"new_behaviors", diff.new_behaviors},
                {"clusters", std::move(clusters)},
                {"new_weapon_behaviors", diff.new_weapon_behaviors},
                {"truncated_manifests", diff.truncated_manifests},
                {"truncated_lists", diff.truncated_lists},
                {"truncated_weapon_reads", diff.truncated_weapon_reads},
                {"incomplete", diff.incomplete},
                {"notes", diff.notes}};
  });
}

radicle_status radicle_hkx_crash_subgraph(const char* request_json, uint8_t** out_json, size_t* out_size) {
  return hkx_reply("unknown exception while reading a crash log", request_json, out_json, out_size, [](const Json& request) {
    hkx::CrashInput input;
    input.log = hkx_path(request, "log");
    input.text = hkx_text(request, "text");
    const auto crash = hkx::analyze_crash_subgraph(hkx_sources(request), input, {});
    return Json{{"refusal", crash.refusal},
                {"id_found", crash.id_found},
                {"id", crash.id_found ? Json(std::to_string(crash.id)) : Json(nullptr)},
                {"matched", crash.matched},
                {"confirmed", crash.confirmed},
                {"manifest_found", crash.manifest_found},
                {"manifest", crash.manifest},
                {"source", crash.source},
                {"behavior_paths", crash.behavior_paths},
                {"animation_total", crash.animation_total},
                {"animation_present", crash.animation_present},
                {"missing_total", crash.missing_total},
                {"missing", crash.missing},
                {"offsets_found", crash.offsets_found},
                {"offsets_source", crash.offsets_source},
                {"offsets_bytes", crash.offsets_bytes},
                {"offsets_hint", crash.offsets_hint},
                {"behaviors_checked", crash.behaviors_checked},
                {"unchecked_behaviors", crash.unchecked_behaviors},
                {"incomplete", crash.incomplete},
                {"weapon_subgraph", crash.weapon_subgraph},
                {"gap_total", crash.gap_total},
                {"gaps", gap_list(crash.gaps)},
                {"manifests", crash.manifests},
                {"notes", crash.notes}};
  });
}

radicle_status radicle_hkx_modlist_scan(const char* request_json, uint8_t** out_json, size_t* out_size) {
  return hkx_reply("unknown exception while scanning a modlist", request_json, out_json, out_size, [](const Json& request) {
    const auto mode = hkx_text(request, "mode");
    if (mode != "characters" && mode != "clips") hkx_refuse("mode must be characters or clips");
    const auto scan = hkx::run_modlist_scan(
        hkx_sources(request), mode == "clips" ? hkx::ModlistScanMode::clips : hkx::ModlistScanMode::characters, {});
    auto findings = Json::array();
    for (const auto& finding : scan.findings) {
      findings.push_back({{"kind", finding.kind},
                          {"path", finding.path},
                          {"source", finding.source},
                          {"details", finding.details},
                          {"detail_total", finding.detail_total}});
    }
    return Json{{"mode", mode},
                {"ok", scan.ok()},
                {"complete", scan.complete()},
                {"mod_roots", scan.mod_roots},
                {"candidates", scan.candidates},
                {"scanned", scan.scanned},
                {"checked", scan.checked},
                {"broken", scan.broken},
                {"missing", scan.missing},
                {"unreadable", scan.unreadable},
                {"round_trip_losses", scan.round_trip_losses},
                {"findings_total", scan.findings_total},
                {"findings", std::move(findings)},
                {"truncated_files", scan.truncated_files},
                {"truncated_findings", scan.truncated_findings},
                {"truncated_animations", scan.truncated_animations},
                {"incomplete", scan.incomplete},
                {"notes", scan.notes}};
  });
}

radicle_status radicle_hkx_animation_index(const char* request_json, uint8_t** out_json, size_t* out_size) {
  return hkx_reply("unknown exception while indexing animations", request_json, out_json, out_size, [](const Json& request) {
    hkx::AnimationIndexFilter filter;
    const auto kind = hkx_text(request, "kind");
    if (!kind.empty()) {
      filter.kind = hkx::animation_kind_from_name(kind);
      if (!filter.kind) {
        hkx_refuse("kind must be animation, behaviour, project, character, skeleton or other: " + kind);
      }
    }
    filter.project = hkx_text(request, "project");
    filter.race = hkx_text(request, "race");
    filter.character = hkx_text(request, "character");
    filter.query = hkx_text(request, "query");
    const auto resolve_path = hkx_text(request, "resolve_path");

    const std::lock_guard lock(g_index_mutex);
    const auto& snapshot = index_snapshot(request, request.value("refresh", false));
    const auto& index = snapshot.index;
    const auto matched = hkx::filter_animation_index(index, filter);
    const std::size_t offset = std::min(request.value("offset", std::size_t{0}), matched.size());
    const std::size_t limit = std::clamp(request.value("limit", k_default_page), std::size_t{1}, k_max_page);
    const std::size_t end = offset + std::min(limit, matched.size() - offset);

    auto entries = Json::array();
    for (std::size_t i = offset; i < end; ++i) entries.push_back(entry_json(index.entries[matched[i]]));
    std::array<std::size_t, 6> per_kind{};
    for (const auto& entry : index.entries) ++per_kind[static_cast<std::size_t>(entry.kind)];
    auto counts = Json::object();
    for (std::size_t i = 0; i < per_kind.size(); ++i) {
      counts[std::string(hkx::animation_kind_name(static_cast<hkx::AnimationKind>(i)))] = per_kind[i];
    }
    auto sources = Json::array();
    for (const auto& provider : hkx::animation_index_sources(snapshot.sources.resolver)) {
      sources.push_back(provider_json(provider));
    }
    auto notes = snapshot.sources.notes;
    notes.insert(notes.end(), index.notes.begin(), index.notes.end());
    const auto facets = hkx::animation_index_facets(index);

    Json reply{{"manager", snapshot.sources.manager},
               {"profile", snapshot.sources.profile},
               {"data_folder", fo4::io::utf8(snapshot.sources.data_dir)},
               {"sources", std::move(sources)},
               {"notes", std::move(notes)},
               {"total", index.entries.size()},
               {"counts", std::move(counts)},
               {"matched", matched.size()},
               {"offset", offset},
               {"limit", limit},
               {"truncated", end < matched.size()},
               {"entries", std::move(entries)},
               {"facets",
                {{"projects", facet_json(facets.projects)},
                 {"races", facet_json(facets.races)},
                 {"characters", facet_json(facets.characters)}}}};
    if (!resolve_path.empty()) reply["actor"] = actor_json(hkx::resolve_animation_actor(index, resolve_path));
    return reply;
  });
}

radicle_status radicle_hkx_animation_extract(const char* request_json, uint8_t** out_json, size_t* out_size) {
  return hkx_reply("unknown exception while extracting an animation asset", request_json, out_json, out_size,
                   [](const Json& request) {
    const auto path = hkx_text(request, "path");
    const auto scratch = hkx_path(request, "scratch_dir");

    const std::lock_guard lock(g_index_mutex);
    const auto asset = hkx::read_animation_asset(index_snapshot(request, false).sources.resolver, path);
    if (!asset) throw HkxRequestError(RADICLE_STATUS_NOT_FOUND, "no source holds " + path);

    fs::path file = asset->loose_path;
    if (asset->provider.archive) {
      if (scratch.empty()) hkx_refuse("scratch_dir is required");
      refuse_link(scratch, true);
      fs::create_directories(scratch);
      file = scratch / fo4::io::from_utf8(fo4::io::sha256_hex(asset->bytes).substr(0, 24));
      file += fo4::io::from_utf8(asset->path).extension();
      refuse_link(file, false);
      std::error_code ec;
      if (!fs::is_regular_file(file, ec) || !fo4::io::file_matches_bytes(file, asset->bytes)) {
        auto staged = fo4::io::StagedFile::create(file);
        staged.write(asset->bytes);
        staged.finish();
        staged.verify(asset->bytes.size());
        std::move(staged).commit();
      }
    }
    return Json{{"path", fo4::io::utf8(file)},
                {"extracted", asset->provider.archive},
                {"asset", asset->path},
                {"provider", provider_json(asset->provider)},
                {"size", asset->size}};
  });
}
