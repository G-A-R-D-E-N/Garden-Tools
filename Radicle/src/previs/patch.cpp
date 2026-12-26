#include "fo4/previs/patch.hpp"

#include "fo4/environment/cell_view.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/record_flags.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/plugin/subrecord_authoring.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/previs/csg.hpp"
#include "fo4/previs/detect.hpp"
#include "fo4/previs/patch_io.hpp"
#include "fo4/previs/precombine_plan.hpp"
#include "fo4/previs/uvd.hpp"

#include <algorithm>
#include <array>
#include <optional>

namespace fo4::previs {

namespace {

PatchError make_error(PatchFailure kind, std::string code, std::string message) {
  return PatchError{kind, std::move(code), std::move(message)};
}

bool acknowledged(const PatchAcknowledge& acknowledge, const std::string& message) {
  return !acknowledge || acknowledge(nlohmann::json{{"message", message}});
}

PatchError reply_error() { return make_error(PatchFailure::internal, "PrevisReply", "the reply could not be prepared"); }

bool fits(const nlohmann::json& value, std::uint64_t limit) {
  return value.is_number_unsigned() && value.get<std::uint64_t>() <= limit;
}

std::optional<XcriRaw> parse_xcri(const nlohmann::json& value) {
  XcriRaw out;
  if (!value.is_object()) return out;
  if (value.contains("rvis_local") && !fits(value["rvis_local"], 0xFFFFFFu)) return std::nullopt;
  if (value.contains("mesh_ids")) {
    if (!value["mesh_ids"].is_array()) return std::nullopt;
    for (const auto& mesh : value["mesh_ids"]) {
      if (!fits(mesh, 0xFFFFFFFFu)) return std::nullopt;
      out.mesh_ids.push_back(mesh.get<std::uint32_t>());
    }
  }
  if (value.contains("refs")) {
    if (!value["refs"].is_array()) return std::nullopt;
    for (const auto& pair : value["refs"]) {
      if (!pair.is_array() || pair.size() != 2 || !fits(pair[0], 0xFFFFFFFFu) || !fits(pair[1], 0xFFFFFFFFu)) {
        return std::nullopt;
      }
      out.refs.emplace_back(pair[0].get<std::uint32_t>(), pair[1].get<std::uint32_t>());
    }
  }
  return out;
}

bool owns_records(const Plugin& plugin) {
  const auto context = plugin_form_id_context(plugin);
  bool owns = false;
  visit_records(plugin, [&](const Record& record) {
    if (owns || record.header.signature == sig_tes4 || record.header.form_id.is_null()) return;
    try {
      owns = resolve_plugin_form_id(record.header.form_id, context).owner() == plugin.key;
    } catch (const FormIdError&) {
      // An unresolvable FormID cannot be one this plugin owns.
      owns = false;
    }
  });
  return owns;
}

std::optional<float> json_float(const nlohmann::json& value) {
  if (value.is_number()) return value.get<float>();
  return std::nullopt;
}

std::optional<std::vector<OcPlacement>> parse_oc_placements(const nlohmann::json& value) {
  if (!value.is_array()) return std::nullopt;
  std::vector<OcPlacement> out;
  for (const auto& row : value) {
    if (!row.is_object()) return std::nullopt;
    OcPlacement placement;
    if (row.contains("translation") && row["translation"].is_array() && row["translation"].size() >= 3) {
      for (std::size_t i = 0; i < 3; ++i) {
        const auto field = json_float(row["translation"][i]);
        if (!field.has_value()) return std::nullopt;
        placement.xform.translation[i] = *field;
      }
    } else if (row.contains("position") && row["position"].is_object()) {
      const auto& position = row["position"];
      const auto x = json_float(position.value("x", nlohmann::json{}));
      const auto y = json_float(position.value("y", nlohmann::json{}));
      const auto z = json_float(position.value("z", nlohmann::json{}));
      if (!x.has_value() || !y.has_value() || !z.has_value()) return std::nullopt;
      float rx = 0.0f;
      float ry = 0.0f;
      float rz = 0.0f;
      if (row.contains("rotation") && row["rotation"].is_object()) {
        const auto& rotation = row["rotation"];
        rx = json_float(rotation.value("x", nlohmann::json{})).value_or(0.0f);
        ry = json_float(rotation.value("y", nlohmann::json{})).value_or(0.0f);
        rz = json_float(rotation.value("z", nlohmann::json{})).value_or(0.0f);
      }
      const float scale = json_float(row.value("scale", nlohmann::json{1.0})).value_or(1.0f);
      placement.xform = placement_transform_from_euler(*x, *y, *z, rx, ry, rz, scale);
    } else {
      return std::nullopt;
    }
    if (row.contains("rotation") && row["rotation"].is_array() && row["rotation"].size() >= 9) {
      for (std::size_t i = 0; i < 9; ++i) {
        const auto field = json_float(row["rotation"][i]);
        if (!field.has_value()) return std::nullopt;
        placement.xform.rotation[i] = *field;
      }
    }
    if (row.contains("scale")) {
      const auto scale = json_float(row["scale"]);
      if (!scale.has_value()) return std::nullopt;
      placement.xform.scale = *scale;
    }
    out.push_back(std::move(placement));
  }
  return out;
}

std::optional<std::vector<OcPlacement>> placements_from_plan_group(const nlohmann::json& plan, std::size_t group_index) {
  if (!plan.is_object() || !plan.contains("groups") || !plan["groups"].is_array()) return std::nullopt;
  const auto& groups = plan["groups"];
  if (group_index >= groups.size()) return std::nullopt;
  const auto& group = groups[group_index];
  if (!group.contains("instances") || !group["instances"].is_array()) return std::nullopt;
  const auto model_path = group.value("modelPath", std::string{});
  auto placements = parse_oc_placements(group["instances"]);
  if (!placements.has_value()) return std::nullopt;
  if (!model_path.empty()) {
    for (auto& placement : *placements) placement.source_nif = std::filesystem::path(model_path);
  }
  return placements;
}

nlohmann::json plan_to_json(const PrecombinePlan& plan, std::size_t group_limit, bool include_instances) {
  std::size_t eligible = 0;
  for (const auto& group : plan.groups) eligible += group.instances.size();
  const std::size_t shown = group_limit == 0 || group_limit > plan.groups.size() ? plan.groups.size() : group_limit;
  nlohmann::json groups = nlohmann::json::array();
  for (std::size_t index = 0; index < shown; ++index) {
    const auto& group = plan.groups[index];
    nlohmann::json instances = nlohmann::json::array();
    if (include_instances) {
      for (const auto& inst : group.instances) {
        instances.push_back({{"reference", inst.reference.to_string()},
                             {"editorId", inst.editor_id.value_or("")},
                             {"position", {{"x", inst.transform.x}, {"y", inst.transform.y}, {"z", inst.transform.z}}},
                             {"rotation", {{"x", inst.transform.rx}, {"y", inst.transform.ry}, {"z", inst.transform.rz}}},
                             {"scale", inst.scale}});
      }
    }
    nlohmann::json entry = {
        {"modelPath", group.model_path}, {"instanceCount", group.instances.size()}, {"instances", instances}};
    if (group.lod_target.has_value()) {
      entry["lodTarget"] = {{"level1", group.lod_target->level1}, {"level2", group.lod_target->level2}};
    }
    groups.push_back(std::move(entry));
  }
  return {{"cell", plan.cell.to_string()},
          {"plugin", plan.plugin},
          {"interior", plan.interior},
          {"temporaryReferences", plan.temporary_considered},
          {"groupCount", plan.groups.size()},
          {"eligibleReferences", eligible},
          {"groupsShown", shown},
          {"groupsOmitted", plan.groups.size() - shown},
          {"skipped",
           {{"scripted", plan.skipped.scripted},
            {"enableParent", plan.skipped.enable_parent},
            {"foreignPlugin", plan.skipped.foreign_plugin},
            {"unresolvedPlugin", plan.skipped.unresolved_plugin}}},
          {"groups", groups}};
}

}  // namespace

bool record_has_subrecord(const Plugin& plugin, const FormKey& key, Signature signature) {
  const auto* record = find_record(plugin, key);
  if (record == nullptr) return false;
  return std::ranges::any_of(record->subrecords, [&](const Subrecord& sub) { return sub.signature == signature; });
}

void set_no_previs_flag(Plugin& plugin, const FormKey& cell, bool value) {
  const auto* record = find_record(plugin, cell);
  if (record == nullptr) return;
  const auto current = record->header.flags.value();
  const auto wanted = value ? (current | k_cell_no_previs_flag) : (current & ~k_cell_no_previs_flag);
  if (wanted != current) set_record_flags(plugin, cell, wanted);
}

std::optional<PatchError> copy_cell_override(Plugin& patch, const Plugin& source, const FormKey& cell) {
  switch (forms::copy_cell_as_override(patch, source, cell)) {
    case forms::CellOverrideStatus::inserted:
    case forms::CellOverrideStatus::already_exists:
      return std::nullopt;
    case forms::CellOverrideStatus::source_missing:
      return make_error(PatchFailure::not_found, "RecordNotFound", "Record not in source plugin: " + cell.to_string());
    case forms::CellOverrideStatus::not_a_cell:
      return make_error(PatchFailure::invalid_argument, "CopyOverrideFailed", cell.to_string() + " is not a CELL");
  }
  return make_error(PatchFailure::internal, "CopyOverrideFailed", "Could not copy CELL override into patch");
}

PatchResult<const Plugin*> source_plugin_for(const env::Environment& env, const FormKey& cell, const std::string& named,
                                             std::string& out_name) {
  if (named.empty()) {
    const auto* winner = env.winner(cell);
    if (winner == nullptr) {
      return std::unexpected(make_error(PatchFailure::not_found, "CellNotFound", "Cell not found: " + cell.to_string()));
    }
    out_name = std::string(env.plugins().at(winner->plugin).key.filename());
  } else {
    out_name = named;
  }
  const auto index = env.find_plugin(out_name);
  if (!index.has_value()) {
    return std::unexpected(
        make_error(PatchFailure::not_found, "SourcePluginNotLoaded", "Source plugin is not loaded: " + out_name));
  }
  return &env.plugin(*index);
}

std::optional<PatchError> previs_patch_error(const env::Environment& env, const Plugin& patch) {
  const std::string name(patch.key.filename());
  for (const auto& other : env.plugins()) {
    if (std::ranges::any_of(other.masters, [&](const PluginKey& master) { return master == patch.key; })) {
      return make_error(PatchFailure::invalid_argument, "PrevisPatchNotNew",
                        "Patch plugin " + name + " is a master of " + std::string(other.key.filename()) +
                            "; previs goes into a new patch plugin only");
    }
  }
  if (owns_records(patch)) {
    return make_error(PatchFailure::invalid_argument, "PrevisPatchNotNew",
                      "Patch plugin " + name + " owns records of its own; previs goes into a new patch plugin only");
  }
  return std::nullopt;
}

PatchResult<std::string> stamp_cell_previs_patch(Plugin& patch, const env::Environment& env, const FormKey& cell,
                                                 const StampOptions& options) {
  std::string source_name;
  const auto source = source_plugin_for(env, cell, options.source_plugin, source_name);
  if (!source) return std::unexpected(source.error());
  const auto xcri = parse_xcri(options.xcri);
  if (!xcri) {
    return std::unexpected(make_error(PatchFailure::invalid_argument, "PrevisStampArgs",
                                      "xcri mesh_ids and refs must be 32-bit and rvis_local 24-bit unsigned integers"));
  }
  if (!options.apply) {
    return "DRY RUN: would stamp " + cell.to_string() + " in " + std::string(patch.key.filename()) +
           " (PCMB=" + std::to_string(options.pcmb) + ", VISI=" + std::to_string(options.visi) + ").";
  }
  if (auto refused = previs_patch_error(env, patch)) return std::unexpected(*refused);
  try {
    StampRequest request{.pcmb_stamp = options.pcmb,
                         .visi_stamp = options.visi,
                         .xcri = *xcri,
                         .rvis_root = std::nullopt};
    auto mutated = patch;
    if (auto failed = copy_cell_override(mutated, **source, cell)) return std::unexpected(*failed);
    assign_record_form_keys(mutated);
    const auto context = plugin_form_id_context(mutated);
    if (options.xcri.is_object() && options.xcri.contains("rvis_local")) {
      const FormKey root{cell.owner(), LocalFormId{options.xcri["rvis_local"].get<std::uint32_t>()}};
      request.rvis_root = encode_plugin_form_id(root, context);
    } else if (const auto summary = env::describe_cell(env, cell);
               summary && !summary->interior && !record_has_subrecord(mutated, cell, Signature::from_string("RVIS"))) {
      request.rvis_root = encode_plugin_form_id(cell, context);
    }
    const auto status = stamp_cell_previs(mutated, cell, request);
    if (status != StampStatus::ok) {
      return std::unexpected(make_error(PatchFailure::internal, "PrevisStampFailed",
                                        status == StampStatus::record_missing
                                            ? "CELL override missing in patch after copy"
                                            : status == StampStatus::form_version_unsupported
                                            ? "XCRI holds one-word references, which cannot be stamped"
                                            : "Could not write previs subrecords"));
    }
    set_no_previs_flag(mutated, cell, false);
    auto message = "Stamped previs on " + cell.to_string() + " in " + std::string(patch.key.filename()) + ".";
    if (!acknowledged(options.acknowledge, message)) return std::unexpected(reply_error());
    patch = std::move(mutated);
    return message;
  } catch (const std::exception& error) {
    return std::unexpected(make_error(PatchFailure::internal, "PrevisStampFailed", error.what()));
  }
}

PatchResult<std::string> disable_cell_previs_patch(Plugin& patch, const env::Environment& env, const FormKey& cell,
                                                   const std::string& source_plugin, bool apply,
                                                   const PatchAcknowledge& acknowledge) {
  const auto summary = env::describe_cell(env, cell);
  if (!summary) {
    return std::unexpected(make_error(PatchFailure::not_found, "CellNotFound", "Cell not found: " + cell.to_string()));
  }
  if (summary->interior) {
    return std::unexpected(make_error(PatchFailure::invalid_argument, "PrevisDisableInterior",
                                      "Interior cells are not supported for Disable PreVis (exterior previs/precombine only)."));
  }
  std::string source_name;
  const auto source = source_plugin_for(env, cell, source_plugin, source_name);
  if (!source) return std::unexpected(source.error());
  const auto* checked = find_record(patch, cell) != nullptr ? &patch : *source;
  const auto* checked_record = find_record(*checked, cell);
  const auto previs_subrecords = std::array{"PCMB", "VISI", "XCRI", "RVIS", "XPRI"};
  const bool has_previs_data = std::ranges::any_of(previs_subrecords, [&](const char* name) {
    return record_has_subrecord(*checked, cell, Signature::from_string(name));
  });
  if (checked_record != nullptr && !has_previs_data && checked_record->header.flags.test(k_cell_no_previs_flag)) {
    return "Nothing to disable: " + cell.to_string() + " has no previs data in " + std::string(checked->key.filename()) + ".";
  }
  if (!apply) {
    return "DRY RUN: would disable previs on " + cell.to_string() + " into " + std::string(patch.key.filename()) + ".";
  }
  if (auto refused = previs_patch_error(env, patch)) return std::unexpected(*refused);
  try {
    auto mutated = patch;
    if (auto failed = copy_cell_override(mutated, **source, cell)) return std::unexpected(*failed);
    for (const char* name : previs_subrecords) {
      while (remove_record_subrecord(mutated, cell, Signature::from_string(name), 0) == SubrecordRemoveStatus::removed) {
      }
    }
    if (std::ranges::any_of(previs_subrecords, [&](const char* name) {
          return record_has_subrecord(mutated, cell, Signature::from_string(name));
        })) {
      return std::unexpected(make_error(PatchFailure::invalid_argument, "PrevisDisableLeftover",
                                        "Could not clear every previs subrecord on " + cell.to_string() + "; nothing was changed."));
    }
    set_no_previs_flag(mutated, cell, true);
    auto message = "Disabled previs on " + cell.to_string() + " in " + std::string(patch.key.filename()) +
                   " (NoPreVis + cleared PCMB/VISI/XCRI/RVIS/XPRI).";
    if (!acknowledged(acknowledge, message)) return std::unexpected(reply_error());
    patch = std::move(mutated);
    return message;
  } catch (const std::exception& error) {
    return std::unexpected(make_error(PatchFailure::internal, "PrevisDisableFailed", error.what()));
  }
}

PatchResult<nlohmann::json> precombine_plan_json(const env::Environment& env, const FormKey& cell,
                                                 const PlanOptions& options) {
  if (options.plugin.empty()) {
    return std::unexpected(make_error(PatchFailure::invalid_argument, "PrecombinePlanArgs", "plan requires a plugin"));
  }
  const auto targets = options.lod_targets.is_null() ? PrecombineLodTargets{} : lod_targets_from_json(options.lod_targets);
  const auto plan = build_precombine_plan(env, cell, options.plugin, options.min_instances, targets);
  if (!plan.has_value()) {
    return std::unexpected(
        make_error(PatchFailure::not_found, "PrecombinePlanFailed", "Cell is not in the loaded environment."));
  }
  return plan_to_json(*plan, options.group_limit, options.include_instances);
}

PatchResult<std::string> bake_oc_patch(const BakeOptions& options) {
  if (options.source.empty() || options.output.empty()) {
    return std::unexpected(
        make_error(PatchFailure::invalid_argument, "BakeOcArgs", "bake requires source_nif and output_oc_nif paths"));
  }
  BakeOcStatus status = BakeOcStatus::invalid_input;
  std::size_t placement_count = 0;
  const auto message = [&] {
    return placement_count > 0 ? "Baked " + fo4::io::utf8(options.output) + " with " + std::to_string(placement_count) +
                                     " placement(s)."
                               : "Baked " + fo4::io::utf8(options.output) + ".";
  };
  std::string done;
  if (!options.placements.is_null()) {
    const auto parsed = options.placements.is_object() && options.placements.contains("groups")
                            ? placements_from_plan_group(options.placements, options.group_index)
                            : parse_oc_placements(options.placements);
    if (!parsed.has_value() || parsed->empty()) {
      return std::unexpected(make_error(PatchFailure::invalid_argument, "BakeOcArgs",
                                        "placements must be a non-empty array or plan groups JSON"));
    }
    auto placements = *parsed;
    placement_count = placements.size();
    done = message();
    if (!acknowledged(options.acknowledge, done)) return std::unexpected(reply_error());
    if (!options.shell.empty() && stat_mesh_nif(read_patch_file(options.source))) {
      status = bake_oc_author_from_stat_shell(options.source, options.shell, placements, options.output);
    } else {
      BakeOcPlacementsRequest request{.template_oc_nif = options.source, .placements = std::move(placements)};
      status = bake_oc_from_placements(request, options.output);
    }
  } else {
    done = message();
    if (!acknowledged(options.acknowledge, done)) return std::unexpected(reply_error());
    status = bake_oc_single_source(options.source, options.output);
  }
  switch (status) {
    case BakeOcStatus::ok:
      return done;
    case BakeOcStatus::invalid_input:
    case BakeOcStatus::unsupported:
      return std::unexpected(make_error(
          PatchFailure::invalid_argument, "BakeOcRejected",
          placement_count > 0 ? "Template _OC count/layout does not match placements or Shared extra is not patchable yet."
                              : "Source is not a measured _OC.NIF with BSPackedCombinedSharedGeomDataExtra."));
    case BakeOcStatus::io_error:
    default:
      return std::unexpected(
          make_error(PatchFailure::io, "BakeOcIo", "Could not read source or write output _OC.NIF"));
  }
}

PatchResult<std::string> write_previs_container(const std::string& kind, const std::filesystem::path& source,
                                                const std::filesystem::path& output,
                                                const PatchAcknowledge& acknowledge) {
  if (kind.empty() || source.empty() || output.empty()) {
    return std::unexpected(
        make_error(PatchFailure::invalid_argument, "PrevisContainerArgs", "write requires kind, source and output"));
  }
  if (kind != "cdx" && kind != "csg" && kind != "uvd") {
    return std::unexpected(make_error(PatchFailure::invalid_argument, "PrevisContainerKind", "unsupported container kind: " + kind));
  }
  const auto bytes = read_patch_file(source);
  if (bytes.empty()) {
    return std::unexpected(
        make_error(PatchFailure::io, "PrevisContainerIo", "Could not read source container: " + fo4::io::utf8(source)));
  }
  std::vector<std::byte> out;
  try {
    if (kind == "cdx") {
      out = write_cdx(parse_cdx(bytes));
      if (!validate_cdx(out).empty()) {
        return std::unexpected(make_error(PatchFailure::parse, "PrevisContainerInvalid", "CDX round-trip failed validation"));
      }
    } else if (kind == "csg") {
      out = write_csg(parse_csg(bytes));
      if (!validate_csg(out).empty()) {
        return std::unexpected(make_error(PatchFailure::parse, "PrevisContainerInvalid", "CSG round-trip failed validation"));
      }
    } else {
      const auto parsed = parse_uvd(bytes);
      if (!validate_uvd(bytes).empty()) {
        return std::unexpected(make_error(PatchFailure::parse, "PrevisContainerInvalid", "Source UVD failed validation"));
      }
      const std::string banner(parsed.banner);
      out = write_uvd(UvdWriteRequest{.banner = banner, .payload = parsed.body()});
      if (!validate_uvd(out).empty()) {
        return std::unexpected(make_error(PatchFailure::parse, "PrevisContainerInvalid", "UVD round-trip failed validation"));
      }
    }
  } catch (const std::exception& error) {
    return std::unexpected(make_error(PatchFailure::parse, "PrevisContainerFailed", error.what()));
  }
  auto message = "Wrote " + kind + " container (" + std::to_string(out.size()) + " bytes) to " + fo4::io::utf8(output) + ".";
  if (!acknowledged(acknowledge, message)) return std::unexpected(reply_error());
  FileTransaction files;
  files.write(output, std::move(out));
  if (const auto failed = files.commit()) {
    return std::unexpected(make_error(PatchFailure::io, "PrevisContainerIo", "Could not write output container: " + *failed));
  }
  return message;
}

}  // namespace fo4::previs
