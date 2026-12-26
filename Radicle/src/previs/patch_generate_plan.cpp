#include "patch_generate_internal.hpp"

#include "fo4/io/path_text.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/previs/csg.hpp"
#include "fo4/previs/patch_assets.hpp"

#include <algorithm>
#include <map>
#include <unordered_set>

namespace fo4::previs::generate_detail {

namespace {

// Constraint: output names carry only the low 24 bits of the CELL id, so a patch may hold one CELL override per low-24 value.
std::optional<FormKey> output_name_clash(const Plugin& patch, const FormKey& cell) {
  const auto context = plugin_form_id_context(patch);
  std::optional<FormKey> clash;
  visit_records(patch, [&](const Record& record) {
    if (clash || record.header.signature != sig_cell || record.header.form_id.is_null()) return;
    try {
      const auto other = resolve_plugin_form_id(record.header.form_id, context);
      if (other != cell && (other.local().value() & 0xFFFFFFu) == (cell.local().value() & 0xFFFFFFu)) clash = other;
    } catch (const FormIdError&) {
      return;  // an unresolvable id cannot clash
    }
  });
  return clash;
}

// Constraint: a reference with no bound or a refused model has no mesh id, so it must leave the plan before the CSG, tome and physics are built.
void drop_ungrouped_instances(PrecombinePlan& plan, const ExteriorGrouping& grouping) {
  std::unordered_set<FormKey> dropped;
  for (const auto* members : {&grouping.unbounded, &grouping.refused}) {
    for (const auto& member : *members) dropped.insert(member.instance.reference);
  }
  for (auto& group : plan.groups) {
    std::erase_if(group.instances,
                  [&](const PrecombinePlanInstance& instance) { return dropped.contains(instance.reference); });
  }
  std::erase_if(plan.groups, [](const PrecombineModelGroup& group) { return group.instances.empty(); });
}

// Constraint: XCRI and CDX rows come from the grouping, so a model prepare refused must leave it too.
void drop_unbaked_members(ExteriorGrouping& grouping, const PrecombinePlan& plan) {
  std::unordered_set<std::string_view> baked;
  for (const auto& group : plan.groups) baked.insert(group.model_path);
  for (auto& mesh_group : grouping.groups) {
    std::erase_if(mesh_group.members,
                  [&](const PrecombineMeshMember& member) { return !baked.contains(member.model_path); });
  }
  std::erase_if(grouping.groups, [](const auto& mesh_group) { return mesh_group.members.empty(); });
}

// Constraint: a CELL override only the saved patch holds would be dropped by this handle's next save, while the CDX keeps its rows.
std::optional<FormKey> cell_missing_from_handle(const Plugin& patch) {
  std::error_code error;
  if (!std::filesystem::is_regular_file(patch.path, error)) return std::nullopt;
  const auto saved = read_plugin_file(patch.path);
  const auto context = plugin_form_id_context(saved);
  std::optional<FormKey> missing;
  visit_records(saved, [&](const Record& record) {
    if (missing || record.header.signature != sig_cell || record.header.form_id.is_null()) return;
    const auto cell = resolve_plugin_form_id(record.header.form_id, context);
    if (find_record(patch, cell) == nullptr) missing = cell;
  });
  return missing;
}

}  // namespace

// Constraint: the game names the CDX and CSG by plugin stem, so two plugins with one stem would share them.
std::optional<std::string> stem_alias(const env::Environment& env, const std::string& patch_name,
                                      const std::filesystem::path& patch_dir, const std::filesystem::path& data_dir) {
  const auto stem = fo4::io::utf8(fo4::io::from_utf8(patch_name).stem());
  const auto name = lower_ascii(patch_name);
  for (const auto& info : env.plugins()) {
    const std::string other(info.key.filename());
    if (lower_ascii(other) != name &&
        lower_ascii(fo4::io::utf8(fo4::io::from_utf8(other).stem())) == lower_ascii(stem)) {
      return other;
    }
  }
  const auto patch_folder = patch_dir.empty() ? data_dir : patch_dir;
  for (const auto* extension : {".esp", ".esm", ".esl"}) {
    const auto other = stem + extension;
    if (lower_ascii(other) == name)
      continue;
    for (const auto& folder : {patch_folder, data_dir}) {
      if (!existing_file_ignoring_case(folder, other).empty())
        return other;
    }
  }
  return std::nullopt;
}

Stop check_handle_current(const GenerateRun& run) {
  if (!run.options.apply) return std::nullopt;
  const auto missing = cell_missing_from_handle(run.patch);
  if (!missing) return std::nullopt;
  return std::unexpected(make_error(PatchFailure::invalid_argument, "PrevisPatchStale",
                                    "The saved patch overrides cell " + missing->to_string() +
                                        ", which this handle does not; reload the patch before generating."));
}

Stop plan_cell(GenerateRun& run) {
  const auto& env = run.env;
  const auto& key = run.key;
  const auto& options = run.options;
  const auto& progress = run.progress;
  const auto& patch = run.patch;
  const auto& patch_name = run.patch_name;
  auto& winner_name = run.winner_name;
  auto& plan = run.plan;
  auto& worldspace_key = run.worldspace_key;
  auto& cell_grid = run.cell_grid;
  auto& cluster_root = run.cluster_root;
  auto& land_min_height = run.land_min_height;
  const bool apply = options.apply;
  const std::filesystem::path& data_dir = options.data_dir;
  if (patch_name.empty()) {
    return std::unexpected(make_error(PatchFailure::invalid_argument, "PrevisGenerateArgs", "the patch plugin has no name"));
  }
  if (data_dir.empty()) {
    return std::unexpected(make_error(PatchFailure::invalid_argument, "PrevisDataDir", "no Data folder was given"));
  }
  constexpr std::size_t min_instances = 1;
  const auto lod_targets =
      options.lod_targets.is_null() ? PrecombineLodTargets{} : lod_targets_from_json(options.lod_targets);

  progress.step("plan", 0, 1);
  const auto source_lookup = source_plugin_for(env, key, options.source_plugin, winner_name);
  if (!source_lookup) return std::unexpected(source_lookup.error());
  run.source = *source_lookup;

  try {
    auto built = build_precombine_plan(env, key, winner_name, min_instances, lod_targets, true);
    if (!built.has_value()) {
      return std::unexpected(make_error(
          PatchFailure::not_found, "PrevisGeneratePlan",
          "Cell is missing or could not be planned; generation needs a cell with placed STAT references."));
    }
    plan = std::move(*built);
    if (plan.grid.has_value()) land_min_height = cell_land_min_height(env, key);
    if (const auto* cell_ref = env.winner(key); cell_ref != nullptr) {
      const auto decoded = env::decode_previs_root(env, *cell_ref);
      if (decoded.root.has_value() && *decoded.root != key) cluster_root = *decoded.root;
    }
    if (apply && cluster_root.has_value()) {
      return std::unexpected(make_error(
          PatchFailure::invalid_argument, "PrevisGenerateCluster",
          "Cell " + key.to_string() + " shares the previs of cluster root " + cluster_root->to_string() +
              "; generating one member of a previs cluster is not supported, so nothing was written."));
    }
    if (const auto summary = env::describe_cell(env, key)) {
      worldspace_key = summary->worldspace;
      cell_grid = summary->grid;
    }
  } catch (const std::exception& error) {
    return std::unexpected(
        make_error(PatchFailure::internal, "PrevisGeneratePlan", std::string("planning failed: ") + error.what()));
  }
  if (plan.groups.empty()) {
    return std::unexpected(make_error(PatchFailure::not_found, "PrevisGeneratePlan",
                                      "No STAT model group reaches min_instances in this cell; nothing can be precombined."));
  }
  if (apply) {
    if (auto refused = previs_patch_error(env, patch)) return std::unexpected(*refused);
    if (const auto other = stem_alias(env, patch_name, options.patch_dir, options.data_dir)) {
      return std::unexpected(make_error(PatchFailure::invalid_argument, "PrevisGenerateStemAlias",
                                        patch_name + " would share its CDX with " + *other + "; rename the patch plugin"));
    }
    if (const auto clash = output_name_clash(patch, key)) {
      return std::unexpected(make_error(
          PatchFailure::invalid_argument, "PrevisGenerateNameClash",
          "Cell " + key.to_string() + " would write the same _OC.NIF and UVD file names as " + clash->to_string() +
              ", which this patch already holds; file names carry only the low 24 bits of the CELL id."));
    }
  }
  run.output_root = resolve_output_root(data_dir, options.output_root, options.patch_dir / fo4::io::from_utf8(patch_name));
  if (progress.cancelled()) return cancelled_result(run, "plan");
  return std::nullopt;
}

Stop group_exterior(GenerateRun& run) {
  auto& plan = run.plan;
  auto& read_model = run.read_model;
  auto& exterior = run.exterior;
  const auto& data_dir = run.options.data_dir;
  const auto land_min_height = run.land_min_height;
  if (!plan.grid.has_value()) return std::nullopt;
  read_model = archive_model_reader(data_dir);
  std::vector<std::string> missing_models;
  ExteriorGroupingSources sources;
  sources.land_min_height = land_min_height;
  std::map<std::string, ExteriorModelFacts, std::less<>> facts_of;
  const auto facts_for = [&](std::string_view model_path) -> const ExteriorModelFacts& {
    const std::string path(model_path);
    const auto cached = facts_of.find(path);
    if (cached != facts_of.end()) return cached->second;
    const auto bytes = read_model_file(data_dir, path, read_model);
    if (bytes.empty()) missing_models.push_back(path);
    return facts_of.emplace(path, bytes.empty() ? ExteriorModelFacts{} : exterior_model_facts(bytes)).first->second;
  };
  sources.model_spheres = [&](std::string_view model_path) { return facts_for(model_path).spheres; };
  sources.model_traits = [&](std::string_view model_path) { return facts_for(model_path).traits; };
  exterior = group_exterior_instances(plan, sources);
  if (!missing_models.empty()) {
    return std::unexpected(make_error(PatchFailure::not_found, "PrevisGenerateMesh",
                                      "STAT mesh is missing under the Data folder: " + missing_models.front()));
  }
  drop_ungrouped_instances(plan, *exterior);
  if (plan.groups.empty()) {
    return std::unexpected(make_error(
        PatchFailure::not_found, "PrevisGeneratePlan",
        "No placed STAT reference in this exterior cell has a model bound, so nothing can be precombined."));
  }
  return std::nullopt;
}

Stop prepare_plan(GenerateRun& run) {
  if (!run.options.apply) return std::nullopt;
  auto& plan = run.plan;
  auto& read_model = run.read_model;
  auto& exterior = run.exterior;
  auto& prepared = run.prepared;
  const auto& progress = run.progress;
  const auto& data_dir = run.options.data_dir;
  const auto& csg_path = run.csg_path;
  progress.step("prepare", 0, plan.groups.size());
  auto& existing_csg = run.existing_csg;
  existing_csg = read_patch_file(csg_path);
  std::error_code size_error;
  if (existing_csg.empty() && std::filesystem::file_size(csg_path, size_error) > 0 && !size_error) {
    return std::unexpected(make_error(PatchFailure::io, "PrevisGenerateCsg",
                                      "the existing geometry container " + fo4::io::utf8(csg_path) +
                                          " could not be read, so it was not replaced"));
  }
  if (!existing_csg.empty()) {
    const auto csg_issues = validate_csg(existing_csg);
    if (!csg_issues.empty()) {
      return std::unexpected(make_error(PatchFailure::parse, "PrevisGenerateCsg",
                                        "the existing geometry container " + fo4::io::utf8(csg_path) +
                                            " cannot be extended: " + csg_issues.front()));
    }
  }
  auto loaded = prepare_models(data_dir, plan, read_model ? read_model : archive_model_reader(data_dir), existing_csg);
  if (!loaded) return std::unexpected(make_error(PatchFailure::parse, "PrevisGenerateMesh", std::move(loaded.error())));
  plan = std::move(loaded->plan);
  prepared = std::move(*loaded);
  if (exterior) drop_unbaked_members(*exterior, plan);
  progress.step("prepare", plan.groups.size(), plan.groups.size());
  if (progress.cancelled()) return cancelled_result(run, "prepare");
  return std::nullopt;
}

}  // namespace fo4::previs::generate_detail
