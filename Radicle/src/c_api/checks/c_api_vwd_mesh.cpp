#include "fo4/c_api_plugin_ops.h"

#include "../core/c_api_env_internal.hpp"
#include "../core/c_api_json_reply.hpp"

#include "fo4/archive/assets.hpp"
#include "fo4/environment/base_records.hpp"
#include "fo4/environment/cell_view.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/forms/record_flags.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/record_flags.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <optional>
#include <set>
#include <string>
#include <utility>
#include <vector>

// --- c_api_vwd_mesh.cpp ---
namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;
using nlohmann::json;

constexpr std::uint32_t k_vwd_bit = 15;
constexpr std::uint32_t k_vwd_mask = 1u << k_vwd_bit;
constexpr std::size_t k_listed_candidates = 200;

std::string data_path(std::string_view text) {
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
  std::string out(text);
  std::replace(out.begin(), out.end(), '/', '\\');
  std::string head = out.substr(0, 7);
  std::transform(head.begin(), head.end(), head.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  if (head == "meshes\\") out.erase(0, 7);
  return out;
}

std::vector<std::string> vwd_mesh_paths(std::string_view signature, std::string_view model_path,
                                        const std::vector<std::string>& lod_meshes) {
  std::vector<std::string> out;
  for (const auto& mesh : lod_meshes) {
    const auto path = data_path(mesh);
    if (!path.empty()) out.push_back("meshes\\" + path);
  }
  const auto model = data_path(model_path);
  if (model.empty()) return out;
  const auto slash = model.find_last_of('\\');
  const auto dot = model.find_last_of('.');
  const bool has_extension = dot != std::string::npos && (slash == std::string::npos || dot > slash);
  const auto stem = has_extension ? model.substr(0, dot) : model;
  if (signature == "TREE") {
    out.push_back("textures\\trees\\billboards" + stem + ".dds");
    out.push_back("textures\\trees\\billboards\\" + stem + ".dds");
  } else {
    out.push_back("meshes\\" + stem + "_far.nif");
  }
  return out;
}

bool names_vwd_bit(std::string_view base_signature) {
  const auto rows = fo4::schema::placed_ref_flag_rows("REFR", base_signature);
  return std::any_of(rows.begin(), rows.end(), [](const auto& row) { return row.bit == k_vwd_bit; });
}

struct VwdScan {
  std::vector<fo4::FormKey> candidates;
  std::size_t already_vwd{0};
  std::size_t no_mesh{0};
  std::size_t interior{0};
  std::size_t not_applicable{0};
  std::size_t unresolved{0};
};

VwdScan scan_vwd(const fo4::env::Environment& env, std::size_t plugin,
                 const std::optional<std::set<std::string>>& only, const fo4::archive::AssetResolver& assets) {
  VwdScan scan;
  std::map<std::string, bool> mesh_by_base;
  std::map<std::string, bool> exterior_by_cell;
  for (const auto* ref : env.plugin_records(plugin)) {
    if (ref == nullptr || ref->record == nullptr) continue;
    const auto& header = ref->record->header;
    if (header.signature.to_string() != "REFR") continue;
    const auto key = ref->record->form_key;
    if (only && !only->contains(key.to_string())) continue;
    if (header.flags.is_deleted()) continue;
    if ((header.flags.value() & k_vwd_mask) != 0) {
      ++scan.already_vwd;
      continue;
    }
    try {
      const auto data = fo4::env::decode_placed_reference(env, *ref);
      if (!data.base || data.base->owner().empty()) {
        ++scan.unresolved;
        continue;
      }
      const auto info = fo4::env::describe_base_object(env, *data.base);
      const auto* base = env.winner(*data.base);
      if (!info || base == nullptr) {
        ++scan.unresolved;
        continue;
      }
      const auto signature = info->signature.to_string();
      if (!names_vwd_bit(signature)) {
        ++scan.not_applicable;
        continue;
      }
      const auto base_text = data.base->to_string();
      auto mesh = mesh_by_base.find(base_text);
      if (mesh == mesh_by_base.end()) {
        std::vector<std::string> lod_meshes;
        if (signature == "STAT") {
          try {
            for (const auto& level : fo4::env::decode_static_distant_lod(env, *base).meshes) {
              if (level) lod_meshes.emplace_back(*level);
            }
          } catch (const std::exception&) {
            lod_meshes.clear();
          }
        }
        const auto paths = vwd_mesh_paths(signature, info->model_path, lod_meshes);
        const bool found = std::any_of(paths.begin(), paths.end(),
                                       [&](const std::string& path) { return assets.locate(path).has_value(); });
        mesh = mesh_by_base.emplace(base_text, found).first;
      }
      if (!mesh->second) {
        ++scan.no_mesh;
        continue;
      }
      const auto cell = env.cell_of(*ref);
      if (!cell) {
        ++scan.unresolved;
        continue;
      }
      const auto cell_text = cell->to_string();
      auto exterior = exterior_by_cell.find(cell_text);
      if (exterior == exterior_by_cell.end()) {
        const auto summary = fo4::env::describe_cell(env, *cell);
        exterior = exterior_by_cell.emplace(cell_text, summary && !summary->interior).first;
      }
      if (!exterior->second) {
        ++scan.interior;
        continue;
      }
      scan.candidates.push_back(key);
    } catch (const std::exception&) {
      ++scan.unresolved;
    }
  }
  return scan;
}

std::size_t set_vwd(fo4::Plugin& plugin, const std::vector<fo4::FormKey>& keys) {
  auto next = plugin;
  std::size_t changed = 0;
  for (const auto& key : keys) {
    const auto* record = fo4::find_record(next, key);
    if (record == nullptr || record->header.flags.is_deleted()) continue;
    const auto flags = record->header.flags.value() | k_vwd_mask;
    if (fo4::set_record_flags(next, key, flags) == fo4::RecordFlagStatus::changed) ++changed;
  }
  if (changed != 0) plugin = std::move(next);
  return changed;
}

std::vector<std::filesystem::path> request_paths(const json& request, const char* key) {
  std::vector<std::filesystem::path> out;
  for (const auto& entry : request.at(key)) out.push_back(utf8_path(entry.get<std::string>()));
  return out;
}

}  // namespace

extern "C" {

radicle_status radicle_env_vwd_from_meshes(const radicle_env* env, radicle_plugin* target, const char* request_json,
                                           uint8_t** out_json, size_t* out_size) {
  clear_error();
  if (!radicle_c_detail::all_present(env, request_json, out_json, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, request_json, out_json and out_size are required");
  radicle_c_detail::zero_outs(out_json, out_size);
  return radicle_c_detail::guard_io_exceptions("radicle_env_vwd_from_meshes failed", [&]() -> radicle_status {
    const auto request = json::parse(request_json, nullptr, false);
    if (!request.is_object()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "request_json must be a JSON object");
    const auto plugin = env->value.find_plugin(request.at("plugin").get<std::string>());
    if (!plugin) return fail(RADICLE_STATUS_NOT_FOUND, "plugin is not loaded in this environment");
    std::optional<std::set<std::string>> only;
    if (const auto keys = request.find("form_keys"); keys != request.end() && !keys->is_null()) {
      only.emplace();
      for (const auto& key : *keys) only->insert(fo4::FormKey::parse(key.get<std::string>()).to_string());
    }
    const auto opened = fo4::archive::AssetResolver::open_roots(
        request_paths(request, "roots"), request_paths(request, "archives"),
        fo4::archive::ArchiveFailurePolicy::skip);
    const auto scan = scan_vwd(env->value, *plugin, only, opened.resolver);
    const auto changed = target == nullptr ? std::size_t{0} : set_vwd(target->value, scan.candidates);

    auto listed = json::array();
    for (std::size_t i = 0; i < scan.candidates.size() && i < k_listed_candidates; ++i) {
      listed.push_back(scan.candidates[i].to_string());
    }
    auto unreadable = json::array();
    for (const auto& failure : opened.failures) {
      unreadable.push_back({{"path", fo4::io::utf8(failure.path)}, {"reason", failure.message}});
    }
    return radicle_c_detail::copy_json(json{{"candidates", scan.candidates.size()},
                                            {"changed", changed},
                                            {"formKeys", std::move(listed)},
                                            {"alreadyVisibleWhenDistant", scan.already_vwd},
                                            {"baseHasNoDistantMesh", scan.no_mesh},
                                            {"inInteriorCells", scan.interior},
                                            {"baseHasNoVisibleWhenDistantFlag", scan.not_applicable},
                                            {"unresolved", scan.unresolved},
                                            {"unreadableArchives", std::move(unreadable)}},
                                       out_json, out_size);
  });
}

}
