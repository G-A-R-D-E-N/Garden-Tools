#include "patch_generate_internal.hpp"

#include "fo4/io/path_text.hpp"
#include "fo4/previs/csg.hpp"
#include "fo4/previs/detect.hpp"
#include "fo4/previs/patch_assets.hpp"

#include <algorithm>
#include <ctime>
#include <map>

namespace fo4::previs::generate_detail {

namespace {

std::uint16_t packed_date_today() {
  const std::time_t now = std::time(nullptr);
  std::tm local{};
#ifdef _WIN32
  localtime_s(&local, &now);
#else
  localtime_r(&now, &local);
#endif
  const auto year = static_cast<std::uint32_t>(std::clamp(local.tm_year + 1900, 2000, 2031));
  const auto month = static_cast<std::uint32_t>(std::clamp(local.tm_mon + 1, 1, 12));
  const auto day = static_cast<std::uint32_t>(std::clamp(local.tm_mday, 1, 31));
  return static_cast<std::uint16_t>(((year - 2000) << 9) | (month << 5) | day);
}

std::uint16_t previs_stamp_for_cell(const env::Environment& env, const FormKey& key) {
  std::uint16_t stamp = packed_date_today();
  const auto* winner = env.winner(key);
  if (winner == nullptr || winner->record == nullptr) return stamp;
  stamp = std::max(stamp, winner->record->header.timestamp);
  for (const auto& child : env.cell_children(key)) {
    if (child.ref == nullptr || child.ref->record == nullptr) continue;
    if (child.ref->plugin != winner->plugin) continue;
    if (is_partial_form(*child.ref->record)) continue;
    stamp = std::max(stamp, child.ref->record->header.timestamp);
  }
  return stamp;
}

// Invariant: an interior cell keeps one file per material run with ids 1..n, each model carrying every plan instance.
std::vector<OcFile> oc_files_from_runs(const PrecombinePlan& plan, const std::vector<MaterialRun>& runs) {
  std::vector<OcFile> files;
  files.reserve(runs.size());
  for (std::size_t run = 0; run < runs.size(); ++run) {
    OcFile file;
    file.oc_id = static_cast<std::uint32_t>(run + 1);
    for (const auto index : runs[run].group_indices) {
      OcObject object{index, {}};
      for (const auto& instance : plan.groups[index].instances) object.instances.push_back(&instance);
      file.objects.push_back(std::move(object));
    }
    files.push_back(std::move(file));
  }
  return files;
}

// Invariant: one file per mesh id, one object per model in plan order, so a model shared by several ids keeps one CSG row.
std::vector<OcFile> oc_files_from_grouping(const PrecombinePlan& plan, const ExteriorGrouping& grouping) {
  std::map<std::string, std::size_t, std::less<>> group_by_model;
  for (std::size_t index = 0; index < plan.groups.size(); ++index) group_by_model[plan.groups[index].model_path] = index;
  std::vector<OcFile> files;
  files.reserve(grouping.groups.size());
  for (const auto& mesh_group : grouping.groups) {
    std::map<std::size_t, OcObject> by_group;
    for (const auto& member : mesh_group.members) {
      const auto found = group_by_model.find(member.model_path);
      if (found == group_by_model.end()) continue;
      auto& object = by_group[found->second];
      object.group_index = found->second;
      object.instances.push_back(&member.instance);
    }
    if (by_group.empty()) continue;
    OcFile file;
    file.oc_id = mesh_group.mesh_id;
    for (auto& entry : by_group) file.objects.push_back(std::move(entry.second));
    files.push_back(std::move(file));
  }
  return files;
}

}  // namespace

Stop describe_layout(GenerateRun& run) {
  const auto& env = run.env;
  const auto& key = run.key;
  const auto& patch_name = run.patch_name;
  const auto& output_root = run.output_root;
  const auto& plan = run.plan;
  const auto& exterior = run.exterior;
  const auto& prepared = run.prepared;
  const auto& worldspace_key = run.worldspace_key;
  const auto& cluster_root = run.cluster_root;
  auto& materials = run.materials;
  auto& oc_files = run.oc_files;
  auto& group_ids = run.group_ids;
  auto& outputs = run.outputs;
  auto& plugin_load_order = run.plugin_load_order;
  auto& result = run.result;
  const bool apply = run.options.apply;
  run.materials = prepared ? prepared->materials : std::vector<std::string>{};
  const auto cell_low24 = key.local().value() & 0xFFFFFFu;
  const auto cell_prefix = hex8(cell_low24);
  const auto plugin_folder = fo4::io::from_utf8(patch_name).filename();
  const auto runs = material_runs(prepared ? &*prepared : nullptr, plan.groups.size());
  oc_files = exterior ? oc_files_from_grouping(plan, *exterior) : oc_files_from_runs(plan, runs);
  const auto material_of = [&](const OcFile& file) {
    return materials.empty() ? std::string{} : materials[file.objects.front().group_index];
  };
  group_ids.assign(plan.groups.size(), 0);
  std::vector<std::uint32_t> oc_ids;
  nlohmann::json groups = nlohmann::json::array();
  for (const auto& file : oc_files) {
    const auto id_text = hex8(file.oc_id);
    const auto output = output_root / "Meshes" / "PreCombined" / plugin_folder / (cell_prefix + '_' + id_text + "_OC.NIF");
    oc_ids.push_back(file.oc_id);
    outputs.push_back(output);
    std::size_t instances = 0;
    for (const auto& object : file.objects) {
      group_ids[object.group_index] = file.oc_id;
      instances += object.instances.size();
    }
    groups.push_back({{"ocId", file.oc_id},
                      {"ocIdText", id_text},
                      {"material", material_of(file)},
                      {"objects", file.objects.size()},
                      {"instanceCount", instances},
                      {"path", fo4::io::utf8(output)}});
  }
  std::size_t reference_count = 0;
  for (const auto& group : plan.groups) reference_count += group.instances.size();
  if (reference_count == 0) {
    return std::unexpected(make_error(PatchFailure::not_found, "PrevisGeneratePlan", "the plan produced no XCRI reference pairs"));
  }

  const auto stamp = previs_stamp_for_cell(env, key);
  run.stamp = stamp;
  plugin_load_order.reserve(env.plugins().size());
  for (const auto& info : env.plugins()) plugin_load_order.emplace_back(info.key.filename());

  result = nlohmann::json{{"cell", key.to_string()},
                               {"plugin", patch_name},
                               {"dryRun", !apply},
                               {"pcmbStamp", stamp},
                               {"visiStamp", stamp},
                               {"meshIds", oc_ids.size()},
                               {"references", reference_count},
                               {"groups", groups}};
  result["geometry"] = {{"source", std::string(k_occluder_geometry_source)},
                        {"container", fo4::io::utf8(run.csg_path)},
                        {"readFrom", "planned STAT model shapes decoded from Data, packed into this CSG and addressed "
                                     "by the baked _OC.NIF Shared extras"}};
  result["planSkipped"] = {{"foreignPlugin", plan.skipped.foreign_plugin},
                           {"unresolvedPlugin", plan.skipped.unresolved_plugin},
                           {"rotatedNode", plan.skipped.rotated_node}};
  if (exterior) {
    result["planSkipped"]["unbounded"] = exterior->unbounded.size();
    result["planSkipped"]["refused"] = exterior->refused.size();
  }
  if (!apply) {
    const bool cdx_known_missing = !plan.interior && !worldspace_key;
    const bool blocked = attach_completeness(result, plan, !cdx_known_missing, true,
                                             cdx_known_missing ? std::string(k_no_worldspace_cdx_note) : std::string{});
    result["planOk"] = !blocked && !cluster_root.has_value();
    if (!result.contains("limitations")) result["limitations"] = nlohmann::json::array();
    if (cluster_root.has_value()) result["limitations"].push_back("previs_cluster_member:" + cluster_root->to_string());
    result["limitations"].push_back("dry_run_only");
    result["complete"] = false;
    result["ok"] = false;
    return result;
  }
  return std::nullopt;
}

}  // namespace fo4::previs::generate_detail
