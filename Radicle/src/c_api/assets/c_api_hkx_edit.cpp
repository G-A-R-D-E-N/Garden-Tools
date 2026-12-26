#include "c_api_hkx_edit_internal.hpp"

#include "fo4/hkx/character_workspace.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/hkx/physics.hpp"
#include "fo4/hkx/platform_layout.hpp"
#include "fo4/hkx/skeleton.hpp"
#include "fo4/io/sha256.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <optional>

namespace {

using namespace radicle_c_detail;
using namespace radicle_hkx_edit;
using namespace fo4::hkx;

std::string status_text(HkxStatus status) { return std::string(fo4::hkx::status_name(status)); }

Json skeleton_document_json(const HkxSkeleton& skeleton) {
  const auto document = skeleton_document(skeleton);
  auto bones = Json::array();
  for (const auto& bone : document.bones) {
    bones.push_back({{"index", bone.index}, {"name", bone.name}, {"parent", bone.parent}, {"depth", bone.depth},
                     {"children", bone.children}, {"opposite", bone.opposite}});
  }
  Json out{{"name", document.name},
           {"bone_count", document.bones.size()},
           {"has_reference_pose", document.has_reference_pose},
           {"roots", document.roots},
           {"bones", std::move(bones)},
           {"diagnostics", document.diagnostics}};
  const auto count = skeleton.bone_names.size();
  if (skeleton.reference_pose.size() == count && skeleton.lock_translation.size() == count && out["bones"].size() == count) {
    for (size_t i = 0; i < count; ++i) {
      out["bones"][i]["lock"] = static_cast<bool>(skeleton.lock_translation[i]);
      out["bones"][i]["translation"] = skeleton.reference_pose[i].translation;
      out["bones"][i]["rotation"] = skeleton.reference_pose[i].rotation;
      out["bones"][i]["scale"] = skeleton.reference_pose[i].scale;
    }
  }
  return out;
}

radicle_status parse_skeleton_list(const char* edits_json, bool required, std::vector<HkxSkeletonEdit>& out) {
  Json edits;
  if (const auto status = parse(edits_json, "edits_json", Json::array(), edits); status != RADICLE_STATUS_OK) return status;
  if (const auto why = parse_skeleton_edits(edits, out); !why.empty()) return invalid(why);
  if (required && out.empty()) return invalid("edits_json must hold at least one edit");
  return RADICLE_STATUS_OK;
}

std::string bone_name_at(const HkxSkeleton& skeleton, std::int16_t bone) {
  if (bone < 0 || static_cast<size_t>(bone) >= skeleton.bone_names.size()) return {};
  return skeleton.bone_names[static_cast<size_t>(bone)];
}

Json mapper_pose_json(const HkxMapperTransform& transform) {
  return {{"translation", transform.translation()}, {"rotation", transform.rotation()}, {"scale", transform.scale()}};
}

Json mapper_json(const HkxSkeletonMapper& mapper, bool recompute) {
  auto rows = Json::array();
  for (const auto& row : mapper.rows) {
    Json out{{"bone_a", row.bone_a}, {"bone_b", row.bone_b}, {"bone_a_name", bone_name_at(mapper.skeleton_a, row.bone_a)},
             {"bone_b_name", bone_name_at(mapper.skeleton_b, row.bone_b)}, {"transform", mapper_pose_json(row.a_from_b)}};
    if (recompute) {
      const auto delta = mapper_row_delta(mapper, row);
      if (!delta.error.empty()) {
        out["recompute_error"] = delta.error;
      } else {
        out["recomputed"] = mapper_pose_json(delta.recomputed);
        out["translation_delta"] = delta.translation_delta;
        out["rotation_delta"] = delta.rotation_delta;
      }
    }
    rows.push_back(std::move(out));
  }
  auto chains = Json::array();
  for (const auto& chain : mapper.chains) {
    chains.push_back({{"start_bone_a", chain.start_bone_a}, {"end_bone_a", chain.end_bone_a},
                      {"start_bone_b", chain.start_bone_b}, {"end_bone_b", chain.end_bone_b},
                      {"start_a_from_b", mapper_pose_json(chain.start_a_from_b)},
                      {"end_a_from_b", mapper_pose_json(chain.end_a_from_b)}});
  }
  return {{"object_index", mapper.object_index},
          {"skeleton_a", {{"name", mapper.skeleton_a.name}, {"bone_count", mapper.skeleton_a.bone_names.size()}}},
          {"skeleton_b", {{"name", mapper.skeleton_b.name}, {"bone_count", mapper.skeleton_b.bone_names.size()}}},
          {"mapping_type", mapper.mapping_type},
          {"keep_unmapped_local", mapper.keep_unmapped_local},
          {"unmapped_bones", mapper.unmapped_bones},
          {"extracted_motion", mapper_pose_json(mapper.extracted_motion)},
          {"rows", std::move(rows)},
          {"chains", std::move(chains)},
          {"row_total", mapper.rows.size()},
          {"chain_total", mapper.chains.size()}};
}

std::optional<std::int16_t> int16_field(const Json& object, const char* key) {
  const auto found = object.find(key);
  if (found == object.end() || !found->is_number_integer()) return std::nullopt;
  if (found->is_number_unsigned()) {
    const auto value = found->get<std::uint64_t>();
    if (value > 32767) return std::nullopt;
    return static_cast<std::int16_t>(value);
  }
  const auto value = found->get<std::int64_t>();
  if (value < -32768 || value > 32767) return std::nullopt;
  return static_cast<std::int16_t>(value);
}

std::string overlay_lanes(const Json& pose, const char* key, size_t count, size_t first, HkxMapperTransform& transform) {
  const auto found = pose.find(key);
  if (found == pose.end()) return {};
  if (!found->is_array() || found->size() != count) return std::string(key) + " must be a list of " + std::to_string(count) + " numbers";
  for (size_t i = 0; i < count; ++i) {
    if (!(*found)[i].is_number()) return std::string(key) + " must hold only numbers";
    const auto value = (*found)[i].get<float>();
    if (!std::isfinite(value)) return std::string(key) + " must hold finite numbers";
    transform.lanes[first + i] = value;
  }
  return {};
}

std::string overlay_pose(const Json& edit, const char* key, bool needs_both, HkxMapperTransform& transform) {
  const auto found = edit.find(key);
  if (found == edit.end() || !found->is_object()) return std::string(key) + " must be an object";
  if (needs_both && (!found->contains("translation") || !found->contains("rotation"))) return std::string(key) + " needs translation and rotation";
  if (auto why = overlay_lanes(*found, "translation", 3, 0, transform); !why.empty()) return why;
  if (auto why = overlay_lanes(*found, "rotation", 4, 4, transform); !why.empty()) return why;
  return overlay_lanes(*found, "scale", 3, 8, transform);
}

std::string need_row(const Json& item, HkxMapperEdit& edit) {
  const auto row = item.find("row");
  if (row == item.end() || !row->is_number_integer() || row->get<std::int64_t>() < 0) return "row must be a whole number of zero or more";
  edit.row = static_cast<size_t>(row->get<std::int64_t>());
  return {};
}

std::string need_bones(const Json& item, const char* a, const char* b, std::int16_t& out_a, std::int16_t& out_b) {
  const auto bone_a = int16_field(item, a);
  const auto bone_b = int16_field(item, b);
  if (!bone_a || !bone_b) return std::string(a) + " and " + b + " must be whole numbers in the 16 bit range";
  out_a = *bone_a;
  out_b = *bone_b;
  return {};
}

std::string parse_row_bones_edit(const Json& item, const std::string& kind, const HkxSkeletonMapper& current, HkxMapperEdit& edit) {
  using Kind = HkxMapperEditKind;
  edit.kind = kind == "set_row_bones" ? Kind::SetRowBones : kind == "insert_row" ? Kind::InsertRow : Kind::InsertRowWithTransform;
  if (kind == "set_row_bones") {
    if (auto why = need_row(item, edit); !why.empty()) return why;
  } else {
    edit.row = current.rows.size();
    if (item.contains("row")) {
      if (auto why = need_row(item, edit); !why.empty()) return why;
    }
    const auto duplicate = item.find("allow_duplicate_pair");
    edit.allow_duplicate_pair = duplicate != item.end() && duplicate->is_boolean() && duplicate->get<bool>();
  }
  if (auto why = need_bones(item, "bone_a", "bone_b", edit.bone_a, edit.bone_b); !why.empty()) return why;
  if (kind == "insert_row_with_transform") return overlay_pose(item, "transform", true, edit.transform);
  return {};
}

std::string parse_row_pose_edit(const Json& item, const std::string& kind, const HkxSkeletonMapper& current, HkxMapperEdit& edit) {
  using Kind = HkxMapperEditKind;
  edit.kind = kind == "set_row_pose" ? Kind::SetRowPose : Kind::SetRowTransform;
  if (auto why = need_row(item, edit); !why.empty()) return why;
  if (const auto pose = item.find("transform"); kind == "set_row_pose" && pose != item.end() && pose->is_object() && pose->contains("scale")) {
    return "set_row_pose keeps the stored scale; use set_row_transform to change it";
  }
  if (kind == "set_row_transform" && edit.row < current.rows.size()) edit.transform = current.rows[edit.row].a_from_b;
  return overlay_pose(item, "transform", kind == "set_row_pose", edit.transform);
}

std::string parse_chain_edit(const Json& item, const std::string& kind, const HkxSkeletonMapper& current, HkxMapperEdit& edit) {
  using Kind = HkxMapperEditKind;
  if (auto why = need_row(item, edit); !why.empty()) return why;
  if (kind == "set_chain_bones") {
    edit.kind = Kind::SetChainBones;
    if (auto why = need_bones(item, "start_bone_a", "start_bone_b", edit.bone_a, edit.bone_b); !why.empty()) return why;
    return need_bones(item, "end_bone_a", "end_bone_b", edit.end_bone_a, edit.end_bone_b);
  }
  edit.kind = Kind::SetChainTransforms;
  if (edit.row < current.chains.size()) {
    edit.transform = current.chains[edit.row].start_a_from_b;
    edit.end_transform = current.chains[edit.row].end_a_from_b;
  }
  if (auto why = overlay_pose(item, "start_transform", false, edit.transform); !why.empty()) return why;
  return overlay_pose(item, "end_transform", false, edit.end_transform);
}

std::string parse_mapper_setting_edit(const Json& item, const std::string& kind, HkxMapperEdit& edit) {
  using Kind = HkxMapperEditKind;
  if (kind == "set_mapping_type") {
    const auto type = item.find("mapping_type");
    if (type == item.end() || !type->is_number_integer()) return "mapping_type must be a whole number";
    edit.kind = Kind::SetMappingType;
    edit.mapping_type = static_cast<std::int32_t>(std::clamp<std::int64_t>(type->get<std::int64_t>(), -1, 1000));
    return {};
  }
  const auto flag = item.find("value");
  if (flag == item.end() || !flag->is_boolean()) return "value must be true or false";
  edit.kind = Kind::SetKeepUnmappedLocal;
  edit.flag = flag->get<bool>();
  return {};
}

std::string parse_mapper_edit(const Json& item, const HkxSkeletonMapper& current, HkxMapperEdit& edit) {
  using Kind = HkxMapperEditKind;
  const auto kind_it = item.find("kind");
  if (kind_it == item.end() || !kind_it->is_string()) return "kind is missing";
  const auto kind = kind_it->get<std::string>();
  std::string why;
  if (kind == "set_row_bones" || kind == "insert_row" || kind == "insert_row_with_transform") {
    why = parse_row_bones_edit(item, kind, current, edit);
  } else if (kind == "set_row_transform" || kind == "set_row_pose") {
    why = parse_row_pose_edit(item, kind, current, edit);
  } else if (kind == "remove_row" || kind == "recompute_row") {
    edit.kind = kind == "remove_row" ? Kind::RemoveRow : Kind::RecomputeRow;
    why = need_row(item, edit);
  } else if (kind == "set_chain_bones" || kind == "set_chain_transforms") {
    why = parse_chain_edit(item, kind, current, edit);
  } else if (kind == "set_mapping_type" || kind == "set_keep_unmapped_local") {
    why = parse_mapper_setting_edit(item, kind, edit);
  } else {
    why = "unknown edit kind (chain rows are edited in place only)";
  }
  return why.empty() ? std::string{} : kind + ": " + why;
}

std::string build_mapper_rows(const Json& item, HkxSkeletonMapper& mapper) {
  std::vector<HkxMappingPair> pairs;
  if (const auto given = item.find("pairs"); given != item.end()) {
    if (!given->is_array()) return "pairs must be a list of {bone_a, bone_b}";
    for (const auto& pair : *given) {
      const auto bone_a = pair.is_object() ? int16_field(pair, "bone_a") : std::nullopt;
      const auto bone_b = pair.is_object() ? int16_field(pair, "bone_b") : std::nullopt;
      if (!bone_a || !bone_b) return "each pair needs bone_a and bone_b as whole numbers in the 16 bit range";
      pairs.push_back({*bone_a, *bone_b});
    }
  } else {
    constexpr size_t k_bone_limit = std::numeric_limits<std::int16_t>::max() + 1u;
    if (mapper.skeleton_a.bone_names.size() > k_bone_limit || mapper.skeleton_b.bone_names.size() > k_bone_limit) {
      return "a skeleton holds more bones than a 16 bit index addresses; give pairs";
    }
    std::vector<bool> used(mapper.skeleton_b.bone_names.size(), false);
    for (size_t a = 0; a < mapper.skeleton_a.bone_names.size(); ++a) {
      if (mapper.skeleton_a.bone_names[a].empty()) continue;
      for (size_t b = 0; b < used.size(); ++b) {
        if (used[b] || mapper.skeleton_b.bone_names[b] != mapper.skeleton_a.bone_names[a]) continue;
        used[b] = true;
        pairs.push_back({static_cast<std::int16_t>(a), static_cast<std::int16_t>(b)});
        break;
      }
    }
  }
  if (pairs.empty()) return "no bone pairs: give pairs, or the two skeletons share no bone name";
  std::vector<HkxMapperSimpleRow> rows;
  if (auto why = build_skeleton_mapping(mapper.skeleton_a, mapper.skeleton_b, pairs, rows); !why.empty()) return why;
  mapper.rows = std::move(rows);
  return {};
}

std::string apply_mapper_edits(const Json& edits, HkxSkeletonMapper& current) {
  for (size_t i = 0; i < edits.size(); ++i) {
    const auto& item = edits[i];
    const std::string where = "edit " + std::to_string(i + 1) + ": ";
    if (!item.is_object()) return where + "an edit must be an object";
    if (item.contains("kind") && item["kind"] == "build_rows") {
      if (auto why = build_mapper_rows(item, current); !why.empty()) return where + "build_rows: " + why;
      continue;
    }
    HkxMapperEdit edit;
    if (auto why = parse_mapper_edit(item, current, edit); !why.empty()) return where + why;
    HkxSkeletonMapper next;
    const auto report = apply_mapper_edit(current, edit, next);
    if (!report.refusal.empty()) return where + item["kind"].get<std::string>() + ": " + report.refusal;
    if (report.changed) current = std::move(next);
  }
  return {};
}

constexpr std::array<const char*, 7> k_shape_kinds{"unknown", "sphere", "capsule", "box", "convex_hull", "mesh", "compound"};
constexpr std::array<const char*, 3> k_severities{"info", "warning", "error"};

Json skeleton_brief(const std::optional<HkxSkeleton>& skeleton) {
  if (!skeleton) return nullptr;
  return {{"name", skeleton->name}, {"bone_count", skeleton->bone_names.size()}};
}

Json load_report_json(const HkxPhysicsLoadReport& report) {
  auto findings = Json::array();
  for (const auto& finding : report.findings) {
    findings.push_back({{"severity", k_severities[static_cast<size_t>(finding.severity)]}, {"message", finding.message}, {"hint", finding.hint}});
  }
  auto counts = Json::object();
  for (const auto& [name, count] : report.class_counts) counts[name] = count;
  auto unsupported_classes = Json::object();
  for (const auto& [name, count] : report.unsupported_shape_classes) unsupported_classes[name] = count;
  return {{"status", report.status_slug()}, {"status_label", report.status_label()}, {"headline", report.headline()},
          {"hint", report.hint()}, {"findings", std::move(findings)},
          {"file_version", report.file_version ? Json(*report.file_version) : Json(nullptr)},
          {"pointer_size", report.pointer_size ? Json(*report.pointer_size) : Json(nullptr)},
          {"failing_stage", report.failing_stage}, {"body_count", report.body_count}, {"usable_bodies", report.usable_bodies},
          {"skipped_bodies", report.skipped_bodies}, {"skipped_constraints", report.skipped_constraints},
          {"unsupported_shape_bodies", report.unsupported_shape_bodies},
          {"unsupported_shape_classes", std::move(unsupported_classes)},
          {"shape_count", report.shape_count}, {"constraint_count", report.constraint_count}, {"mappings", report.mappings},
          {"class_counts", std::move(counts)}};
}

Json ragdoll_model_json(const HkxRagdollModel& model, const HkxRagdollMeasures& measures) {
  Json out = Json::object();
  auto shapes = Json::array();
  for (const auto& shape : model.shapes) {
    shapes.push_back({{"id", shape.id}, {"kind", k_shape_kinds[static_cast<size_t>(shape.kind)]}, {"radius", shape.radius},
                      {"half_extents", shape.half_extents}, {"children", shape.children},
                      {"vertex_count", shape.vertices.size()}, {"face_count", shape.face_rings.size()}});
  }
  out["shapes"] = std::move(shapes);
  auto bodies = Json::array();
  for (const auto& body : model.bodies) {
    bodies.push_back({{"id", body.id}, {"name", body.name}, {"shape_id", body.shape_id}, {"bone_index", body.bone_index},
                      {"mass", body.mass}, {"center_of_mass", body.center_of_mass}, {"position", body.position}, {"rotation", body.rotation}});
  }
  out["bodies"] = std::move(bodies);
  auto constraints = Json::array();
  const auto frame_json = [&model](const std::optional<std::vector<float>>& source, std::int32_t body_id) -> Json {
    for (const auto& body : model.bodies) {
      if (body.id != body_id) continue;
      const auto frame = constraint_frame(source, body);
      if (!frame) break;
      return {{"pivot", frame->pivot}, {"axes", frame->axes}, {"world_pivot", frame->world_pivot}, {"world_axes", frame->world_axes}};
    }
    return nullptr;
  };
  for (const auto& constraint : model.constraints) {
    constraints.push_back({{"id", constraint.id}, {"kind", k_constraint_kinds[static_cast<size_t>(constraint.kind)]},
                           {"body_a", constraint.body_a}, {"body_b", constraint.body_b}, {"min_angle", constraint.min_angle},
                           {"max_angle", constraint.max_angle}, {"twist_min_angle", optional_json(constraint.twist_min_angle)},
                           {"twist_max_angle", optional_json(constraint.twist_max_angle)}, {"cone_max_angle", optional_json(constraint.cone_max_angle)},
                           {"plane_min_angle", optional_json(constraint.plane_min_angle)}, {"plane_max_angle", optional_json(constraint.plane_max_angle)},
                           {"friction", optional_json(constraint.friction)},
                           {"cone_angle_mode", constraint.cone_angle_mode ? Json(*constraint.cone_angle_mode) : Json(nullptr)},
                           {"plane_angle_mode", constraint.plane_angle_mode ? Json(*constraint.plane_angle_mode) : Json(nullptr)},
                           {"has_preview_limits", constraint.has_preview_limits},
                           {"frame_a", frame_json(constraint.frame_a, constraint.body_a)},
                           {"frame_b", frame_json(constraint.frame_b, constraint.body_b)},
                           {"twist_axis", constraint.twist_axis}, {"twist_ref_axis", constraint.twist_ref_axis},
                           {"cone_twist_axis", constraint.cone_twist_axis}, {"cone_ref_axis", constraint.cone_ref_axis},
                           {"limit_axis", constraint.limit_axis}});
  }
  out["constraints"] = std::move(constraints);
  auto bindings = Json::array();
  for (const auto& binding : model.bone_bindings) bindings.push_back({{"bone_index", binding.bone_index}, {"body_id", binding.body_id}});
  out["bone_bindings"] = std::move(bindings);
  auto capsules = Json::array();
  for (const auto& capsule : measures.capsules) {
    capsules.push_back({{"shape", capsule.shape}, {"a", capsule.a}, {"b", capsule.b}, {"radius", capsule.radius},
                        {"editable", capsule.editable}, {"reason", capsule.reason}});
  }
  out["capsules"] = std::move(capsules);
  auto materials = Json::array();
  for (const auto& material : measures.materials) {
    materials.push_back({{"material", material.material}, {"dynamic_friction", material.dynamic_friction},
                         {"static_friction", material.static_friction}, {"restitution", material.restitution}, {"shared", material.shared}});
  }
  out["materials"] = std::move(materials);
  out["mapping_total"] = model.mappings.size();
  out["skeleton"] = skeleton_brief(model.skeleton);
  out["animation_skeleton"] = skeleton_brief(model.animation_skeleton);
  std::optional<std::int32_t> bone_count;
  if (model.skeleton) bone_count = static_cast<std::int32_t>(model.skeleton->bone_names.size());
  auto validation = Json::array();
  for (const auto& finding : check_physics_model(model, bone_count)) {
    validation.push_back({{"level", finding.level == HkxPhysicsValidationLevel::Error ? "error" : "warning"},
                          {"where", finding.where}, {"message", finding.message}});
  }
  out["validation"] = std::move(validation);
  return out;
}

Json diagnostics_json(const std::vector<HkxConversionDiagnostic>& items) {
  auto out = Json::array();
  for (const auto& item : items) {
    const char* level = item.level == HkxDiagnosticLevel::Error ? "error" : item.level == HkxDiagnosticLevel::Warning ? "warning" : "info";
    out.push_back({{"level", level}, {"object", item.object_id}, {"member", item.member}, {"message", item.message}});
  }
  return out;
}

Json conversion_json(const HkxPackfileConversion& result) {
  auto changes = Json::array();
  for (const auto& item : result.changes) {
    changes.push_back({{"object", item.object}, {"class", item.class_name}, {"member", item.member}, {"before", item.before}, {"after", item.after}});
  }
  const auto& report = result.report;
  return {{"ok", result.status == HkxPackfileConvertStatus::Ok}, {"status", std::string(packfile_convert_status_name(result.status))},
          {"reason", result.reason}, {"source_version", result.source_version}, {"target_version", result.target_version},
          {"same_version", result.same_version}, {"evidence", result.evidence}, {"objects", result.object_count},
          {"exact_objects", report.exact_objects}, {"patched_objects", report.patched_objects},
          {"defaulted_fields", report.defaulted_fields}, {"dropped_fields", report.dropped_fields},
          {"dropped_references", report.dropped_references}, {"enum_mapped_fields", report.enum_mapped_fields},
          {"unsupported_enum_values", report.unsupported_enum_values}, {"unsupported_objects", report.unsupported_objects},
          {"changed_total", result.changed_total}, {"changes", std::move(changes)}, {"opaque_classes", result.opaque_classes},
          {"diagnostics", diagnostics_json(result.diagnostics)}, {"source_pointer_size", result.source_pointer_size},
          {"target_pointer_size", result.target_pointer_size}, {"relaid_out", result.relaid_out},
          {"derived_table_consistency_checked", result.derived_table_consistency_checked},
          {"narrow_layout_measured", result.narrow_layout_measured}, {"round_trip_checked", result.round_trip_checked},
          {"fields_compared", result.fields_compared}, {"relayout_blocks", result.relayout_blocks},
          {"relayout_classes", result.relayout_classes}, {"blocked_class", result.block.class_name},
          {"blocked_member", result.block.member}, {"blocked_reason", result.block.reason}, {"bytes", result.bytes.size()}};
}

radicle_status read_convert_options(const char* options_json, std::string& target, std::int64_t& pointer_size,
                                    std::optional<HkxPlatform>& layout) {
  Json options;
  if (const auto status = parse(options_json, "options_json", Json::object(), options); status != RADICLE_STATUS_OK) return status;
  if (!options.is_object()) return invalid("options_json must be a JSON object");
  if (const auto found = options.find("target_version"); found != options.end() && !found->is_null()) {
    if (!found->is_string()) return invalid("target_version must be text");
    target = found->get<std::string>();
  }
  if (const auto found = options.find("pointer_size"); found != options.end() && !found->is_null()) {
    if (!found->is_number_integer()) return invalid("pointer_size must be 0, 4 or 8");
    pointer_size = found->get<std::int64_t>();
  }
  if (pointer_size != 0 && pointer_size != 4 && pointer_size != 8) return invalid("pointer_size must be 0, 4 or 8");
  if (const auto found = options.find("layout"); found != options.end() && !found->is_null()) {
    if (*found == "pc") {
      layout = HkxPlatform::Pc;
    } else if (*found == "ps4") {
      layout = HkxPlatform::Ps4;
    } else {
      return invalid("layout must be pc or ps4");
    }
    if (pointer_size != 0) return invalid("layout and pointer_size cannot be set together");
  }
  return RADICLE_STATUS_OK;
}

}  // namespace

extern "C" {

radicle_status radicle_hkx_skeleton_edit(const uint8_t* bytes, size_t size, const char* edits_json, uint8_t** out_bytes,
                                         size_t* out_size, int32_t* out_changed) {
  clear_error();
  zero_outs(out_bytes, out_size, out_changed);
  if (!bytes || size == 0 || !edits_json || !out_bytes || !out_size || !out_changed) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size, edits_json, out_bytes, out_size and out_changed are required");
  }
  return guard_exceptions("unknown exception while editing an HKX skeleton", [&] {
    std::vector<HkxSkeletonEdit> edits;
    if (const auto status = parse_skeleton_list(edits_json, true, edits); status != RADICLE_STATUS_OK) return status;
    HkxSkeletonWrite written;
    const auto status = write_skeleton(as_bytes(bytes, size), edits, written);
    if (status != HkxStatus::Ok) {
      return written.refusal.empty() ? fail(RADICLE_STATUS_PARSE_ERROR, ("the skeleton writer failed: " + status_text(status)).c_str())
                                     : invalid(written.refusal);
    }
    if (!written.changed) return RADICLE_STATUS_OK;
    if (const auto copied = copy_out_bytes(written.bytes, out_bytes, out_size, k_bytes); copied != RADICLE_STATUS_OK) return copied;
    *out_changed = 1;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_hkx_skeleton_preview_json(const uint8_t* bytes, size_t size, const char* edits_json, uint8_t** out_json,
                                                 size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!out_json || !out_size) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_json and out_size are required");
  return guard_exceptions("unknown exception while previewing an HKX skeleton", [&] {
    std::vector<HkxSkeletonEdit> edits;
    if (const auto status = parse_skeleton_list(edits_json, false, edits); status != RADICLE_STATUS_OK) return status;
    HkxPackfile packfile;
    if (const auto status = open_pack(bytes, size, packfile); status != RADICLE_STATUS_OK) return status;
    HkxSkeleton skeleton;
    if (const auto status = read_skeleton(packfile, skeleton); status != HkxStatus::Ok) {
      return fail(status == HkxStatus::MissingObject ? RADICLE_STATUS_NOT_FOUND : RADICLE_STATUS_PARSE_ERROR,
                  ("skeleton read: " + status_text(status)).c_str());
    }
    HkxSkeleton edited;
    const auto report = apply_skeleton_edits(skeleton, edits, edited);
    if (!report.refusal.empty()) return invalid(report.refusal);
    auto reply = skeleton_document_json(edited);
    reply["edit_count"] = edits.size();
    reply["changed"] = report.changed;
    bool saveable = false;
    Json refusal = nullptr;
    if (edits.empty()) {
      refusal = "there are no edits";
    } else {
      HkxSkeletonWrite written;
      const auto status = write_skeleton(as_bytes(bytes, size), edits, written);
      saveable = status == HkxStatus::Ok && written.changed;
      if (status != HkxStatus::Ok) {
        refusal = written.refusal.empty() ? "the skeleton writer failed: " + status_text(status) : written.refusal;
      } else if (!written.changed) {
        refusal = "the edits change nothing";
      }
    }
    reply["saveable"] = saveable;
    reply["save_refusal"] = refusal;
    return emit(reply, out_json, out_size);
  });
}

radicle_status radicle_hkx_mappers_json(const uint8_t* bytes, size_t size, int32_t recompute, uint8_t** out_json, size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!out_json || !out_size) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_json and out_size are required");
  return guard_exceptions("unknown exception while reading HKX skeleton mappers", [&] {
    HkxPackfile packfile;
    if (const auto status = open_pack(bytes, size, packfile); status != RADICLE_STATUS_OK) return status;
    std::vector<HkxSkeletonMapper> found;
    if (const auto status = read_skeleton_mappers(packfile, found); status != HkxStatus::Ok) {
      return fail(status == HkxStatus::MissingObject ? RADICLE_STATUS_NOT_FOUND : RADICLE_STATUS_PARSE_ERROR,
                  ("skeleton mapper read: " + status_text(status)).c_str());
    }
    auto mappers = Json::array();
    for (const auto& mapper : found) mappers.push_back(mapper_json(mapper, recompute != 0));
    return emit({{"mapper_count", found.size()},
                 {"recompute", recompute != 0},
                 {"source_sha256", fo4::io::sha256_hex(as_bytes(bytes, size))},
                 {"mappers", std::move(mappers)}},
                out_json, out_size);
  });
}

radicle_status radicle_hkx_mapper_edit(const uint8_t* bytes, size_t size, size_t mapper_index, const char* edits_json,
                                       uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  zero_outs(out_bytes, out_size);
  if (!bytes || size == 0 || !edits_json || !out_bytes || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size, edits_json, out_bytes and out_size are required");
  }
  return guard_exceptions("unknown exception while editing an HKX skeleton mapper", [&] {
    Json edits;
    if (const auto status = parse(edits_json, "edits_json", Json::array(), edits); status != RADICLE_STATUS_OK) return status;
    if (!edits.is_array() || edits.empty()) return invalid("edits_json must be a non-empty list");
    HkxPackfile packfile;
    if (const auto status = open_pack(bytes, size, packfile); status != RADICLE_STATUS_OK) return status;
    std::vector<HkxSkeletonMapper> mappers;
    if (const auto status = read_skeleton_mappers(packfile, mappers); status != HkxStatus::Ok) {
      return fail(status == HkxStatus::MissingObject ? RADICLE_STATUS_NOT_FOUND : RADICLE_STATUS_PARSE_ERROR,
                  ("skeleton mapper read: " + status_text(status)).c_str());
    }
    if (mapper_index >= mappers.size()) {
      return invalid("file holds " + std::to_string(mappers.size()) + " mapper(s), so there is no mapper " + std::to_string(mapper_index));
    }
    auto current = mappers[mapper_index];
    if (auto why = apply_mapper_edits(edits, current); !why.empty()) return invalid(why);
    mappers[mapper_index] = std::move(current);
    std::vector<std::byte> produced;
    std::string refusal;
    if (const auto status = write_skeleton_mappers(as_bytes(bytes, size), mappers, produced, &refusal); status != HkxStatus::Ok) {
      return invalid("not writable: " + (refusal.empty() ? status_text(status) : refusal));
    }
    return copy_out_bytes(produced, out_bytes, out_size, k_bytes);
  });
}

radicle_status radicle_hkx_ragdoll_json(const uint8_t* bytes, size_t size, uint8_t** out_json, size_t* out_size) {
  clear_error();
  zero_outs(out_json, out_size);
  if (!bytes || size == 0 || !out_json || !out_size) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size, out_json and out_size are required");
  return guard_exceptions("unknown exception while reading an HKX ragdoll", [&] {
    HkxRagdollModel model;
    HkxPhysicsLoadReport report;
    const auto status = read_ragdoll(as_bytes(bytes, size), model, report);
    auto reply = load_report_json(report);
    reply["loaded"] = status == HkxStatus::Ok;
    reply["read_status"] = status_text(status);
    if (status == HkxStatus::Ok) {
      HkxPackfile packfile;
      HkxRagdollMeasures measures;
      reply["measures_error"] = nullptr;
      if (read_packfile(as_bytes(bytes, size), packfile) != HkxStatus::Ok || read_ragdoll_measures(packfile, measures) != HkxStatus::Ok) {
        measures = {};
        reply["measures_error"] = "capsules and materials could not be read from this file";
      }
      auto described = ragdoll_model_json(model, measures);
      for (auto it = described.begin(); it != described.end(); ++it) reply[it.key()] = std::move(it.value());
    }
    return emit(reply, out_json, out_size);
  });
}

radicle_status radicle_hkx_ragdoll_edit(const uint8_t* bytes, size_t size, const char* edits_json, uint8_t** out_bytes,
                                        size_t* out_size) {
  clear_error();
  zero_outs(out_bytes, out_size);
  if (!bytes || size == 0 || !edits_json || !out_bytes || !out_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size, edits_json, out_bytes and out_size are required");
  }
  return guard_exceptions("unknown exception while editing an HKX ragdoll", [&] {
    Json source;
    if (const auto status = parse(edits_json, "edits_json", Json::object(), source); status != RADICLE_STATUS_OK) return status;
    HkxRagdollEdits edits;
    if (const auto why = parse_ragdoll_edits(source, edits); !why.empty()) return invalid(why);
    const auto outcome = apply_ragdoll_edits(as_bytes(bytes, size), edits);
    if (outcome.status != HkxRagdollEditStatus::Ok) {
      return invalid(std::string(ragdoll_edit_status_name(outcome.status)) + ": " + outcome.message + "; nothing was written");
    }
    return copy_out_bytes(outcome.bytes, out_bytes, out_size, k_bytes);
  });
}

radicle_status radicle_hkx_convert(const uint8_t* bytes, size_t size, const char* options_json, uint8_t** out_bytes, size_t* out_size,
                                   uint8_t** out_report, size_t* out_report_size) {
  clear_error();
  zero_outs(out_bytes, out_size, out_report, out_report_size);
  if (!bytes || size == 0 || !out_bytes || !out_size || !out_report || !out_report_size) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size, out_bytes, out_size, out_report and out_report_size are required");
  }
  return guard_exceptions("unknown exception while converting an HKX packfile", [&] {
    std::string target;
    std::int64_t pointer_size = 0;
    std::optional<HkxPlatform> layout;
    if (const auto status = read_convert_options(options_json, target, pointer_size, layout); status != RADICLE_STATUS_OK) return status;
    const auto source = as_bytes(bytes, size);
    const auto probed = probe_havok_version(source);
    if (target.empty() && probed) target = probed->version;
    if (pointer_size != 0 && probed && target != probed->version) {
      return invalid("pointer_size never changes the Havok version; leave target_version empty or equal to " + probed->version);
    }
    if (layout && probed && target != probed->version) {
      return invalid("layout never changes the Havok version; leave target_version empty or equal to " + probed->version);
    }
    auto result = layout              ? convert_packfile_platform(source, *layout)
                  : pointer_size != 0 ? convert_packfile_pointer_size(source, static_cast<std::uint8_t>(pointer_size))
                                      : convert_packfile(source, target);
    auto report = conversion_json(result);
    if (layout) report["layout"] = *layout == HkxPlatform::Ps4 ? "ps4" : "pc";
    if (const auto status = emit(report, out_report, out_report_size); status != RADICLE_STATUS_OK) return status;
    if (result.status != HkxPackfileConvertStatus::Ok) return RADICLE_STATUS_OK;
    return radicle_hkx_edit::copy_out_with_report(result.bytes, out_bytes, out_size, out_report, out_report_size);
  });
}

radicle_status radicle_hkx_probe_version(const uint8_t* bytes, size_t size, uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  zero_outs(out_bytes, out_size);
  if (!bytes || size == 0 || !out_bytes || !out_size) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "bytes, size, out_bytes and out_size are required");
  return guard_exceptions("unknown exception while probing an HKX version", [&] {
    const auto probed = probe_havok_version(as_bytes(bytes, size));
    if (!probed) return fail(RADICLE_STATUS_NOT_FOUND, "the header names no Havok version");
    return copy_out_bytes(probed->version, out_bytes, out_size, k_bytes);
  });
}

}  // extern "C"
