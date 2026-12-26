#include "fo4/c_api_nif.h"

#include "../core/c_api_env_internal.hpp"
#include "c_api_nif_studio.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/material/material_file.hpp"
#include "fo4/nif/anim.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/nif/shader.hpp"
#include "fo4/nif/shape/shape_mesh.hpp"
#include "fo4/nif/skin/skin.hpp"
#include "fo4/nif/structure.hpp"
#include "fo4/io/path_text.hpp"

#include <array>
#include <utility>

namespace {

using namespace nif_studio;
namespace nif = fo4::nif;

radicle_status put_bytes(const std::vector<std::byte>& bytes, uint8_t** out, size_t* out_size) {
  return radicle_c_detail::copy_out_bytes(std::span<const std::byte>(bytes), out, out_size, k_bytes_messages);
}

radicle_status put_bytes_and_report(const std::vector<std::byte>& bytes, const json& report, uint8_t** out, size_t* out_size,
                                    uint8_t** out_report, size_t* out_report_size) {
  const auto status = put_bytes(bytes, out, out_size);
  if (status != RADICLE_STATUS_OK) return status;
  return put_report(report, out_report, out_report_size);
}

template <std::size_t N>
std::array<float, N> number_array(const json& request, std::string_view key, std::array<float, N> fallback) {
  const auto* value = field(request, key);
  if (value == nullptr) return fallback;
  if (!value->is_array() || value->size() != N) throw std::invalid_argument(std::string(key) + " must be a list of " + std::to_string(N) + " numbers");
  std::array<float, N> out{};
  for (std::size_t i = 0; i < N; ++i) {
    if (!(*value)[i].is_number()) throw std::invalid_argument(std::string(key) + " must be a list of " + std::to_string(N) + " numbers");
    out[i] = (*value)[i].get<float>();
  }
  return out;
}

std::vector<std::pair<std::uint32_t, std::uint32_t>> edge_list(const json& request) {
  std::vector<std::pair<std::uint32_t, std::uint32_t>> edges;
  const auto* value = field(request, "edges");
  if (value == nullptr) return edges;
  if (!value->is_array()) throw std::invalid_argument("edges must be a list of vertex pairs");
  for (const auto& pair : *value) {
    if (!pair.is_array() || pair.size() != 2) throw std::invalid_argument("edges must be a list of vertex pairs");
    edges.emplace_back(whole_value(pair[0], "edges"), whole_value(pair[1], "edges"));
  }
  return edges;
}

json mesh_counts(std::size_t vertices_before, std::size_t vertices_after, std::size_t triangles_before, std::size_t triangles_after) {
  return {{"vertices_before", vertices_before}, {"vertices_after", vertices_after},
          {"triangles_before", triangles_before}, {"triangles_after", triangles_after}};
}

json block_list(const std::vector<std::uint32_t>& blocks) { return json(blocks); }

json shape_op_json(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  const auto name = text_field(request, "op");
  if (const auto op = nif::parse_shape_op(name)) {
    nif::ShapeOpRequest op_request;
    op_request.op = *op;
    op_request.blocks = whole_list(request, "blocks");
    op_request.crease_degrees = number_field(request, "crease_degrees").value_or(op_request.crease_degrees);
    op_request.ratio = number_field(request, "ratio").value_or(op_request.ratio);
    op_request.prune_threshold = number_field(request, "prune_threshold").value_or(op_request.prune_threshold);
    op_request.max_influences = whole_field(request, "max_influences").value_or(op_request.max_influences);
    op_request.source_block = whole_field(request, "source_block");
    if (op_request.max_influences < 1 || op_request.max_influences > 4) throw std::invalid_argument("max_influences must be 1 to 4");
    if (op_request.prune_threshold < 0.0f || op_request.prune_threshold >= 1.0f) throw std::invalid_argument("prune_threshold must be at least 0 and below 1");
    nif::ShapeOpReport report;
    bytes = nif::apply_shape_op(file, op_request, &report);
    auto out = mesh_counts(report.vertices_before, report.vertices_after, report.triangles_before, report.triangles_after);
    out["op"] = name;
    out["changed"] = block_list(report.changed);
    out["skipped"] = report.skipped;
    out["warnings"] = report.warnings;
    out["max_error"] = report.max_error;
    out["vertices_changed"] = report.vertices_changed;
    out["max_weight_change"] = report.max_weight_change;
    return out;
  }
  if (const auto op = nif::parse_model_op(name)) {
    nif::ModelOpRequest op_request;
    op_request.op = *op;
    op_request.block = required_whole(request, "block");
    op_request.tris = whole_list(request, "tris");
    op_request.distance = number_field(request, "distance").value_or(0.0f);
    op_request.loop_a = whole_list(request, "loop_a");
    op_request.loop_b = whole_list(request, "loop_b");
    op_request.normal = number_array<3>(request, "normal", op_request.normal);
    op_request.offset = number_field(request, "offset").value_or(0.0f);
    op_request.edges = edge_list(request);
    op_request.width = number_field(request, "width").value_or(0.0f);
    nif::ModelOpReport report;
    bytes = nif::apply_model_op(file, op_request, &report);
    auto out = mesh_counts(report.vertices_before, report.vertices_after, report.triangles_before, report.triangles_after);
    out["op"] = name;
    out["triangles_added"] = report.triangles_added;
    out["degenerate_dropped"] = report.degenerate_dropped;
    return out;
  }
  throw std::invalid_argument("unknown shape op: " + name);
}

nif::Pose find_pose(const json& request) {
  const auto path = path_field(request, "pose_path");
  const auto wanted = text_field(request, "pose");
  if (path.empty() || wanted.empty()) throw std::invalid_argument("pose_path and pose are required");
  for (auto& pose : nif::read_pose_library_file(path)) {
    if (pose.name == wanted) return std::move(pose);
  }
  throw std::invalid_argument("pose not found: " + wanted);
}

json pose_report_json(const nif::PoseApplyReport& report) {
  return {{"applied", report.applied}, {"unknown_pose_bones", report.unknown_pose_bones}, {"unposed_bones", report.unposed_bones}};
}

json duplicate_block_op(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  bytes = nif::duplicate_block(file, required_whole(request, "block"));
  return json::object();
}

json append_child_op(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  bytes = nif::append_child(file, required_whole(request, "block"), required_whole(request, "child"));
  return json::object();
}

json sort_children_op(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  bytes = nif::sort_children_by_name(file, required_whole(request, "block"));
  return json::object();
}

json reparent_block_op(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  bytes = nif::reparent_block(file, required_whole(request, "child"), required_whole(request, "block"));
  return json::object();
}

json remove_block_op(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  auto removal = nif::remove_block(file, required_whole(request, "block"));
  bytes = std::move(removal.bytes);
  return {{"removed", block_list(removal.removed)}, {"kept", block_list(removal.kept)}};
}

json attach_alpha_op(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  const auto flags = whole_field(request, "flags").value_or(236);
  const auto threshold = whole_field(request, "threshold").value_or(128);
  if (flags > 0xFFFFu || threshold > 0xFFu) throw std::invalid_argument("flags must fit 16 bits and threshold 8 bits");
  bytes = nif::attach_alpha_property(file, required_whole(request, "block"), static_cast<std::uint16_t>(flags),
                                     static_cast<std::uint8_t>(threshold));
  return json::object();
}

json create_texture_set_op(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  const auto textures = text_list(request, "textures");
  if (textures.empty()) throw std::invalid_argument("textures is required");
  bytes = nif::create_texture_set(file, required_whole(request, "block"), textures);
  return json::object();
}

json merge_nif_op(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  const auto donor = path_field(request, "donor_path");
  if (donor.empty()) throw std::invalid_argument("donor_path is required");
  bytes = nif::merge_nif_into(file, nif::read_nif(fo4::io::read_binary_file(donor)), required_whole(request, "block"));
  return json::object();
}

json bake_transforms_op(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  nif::BakeReport report;
  bytes = nif::bake_shape_transforms(file, whole_list(request, "blocks"), &report);
  return {{"baked", block_list(report.baked)}, {"skipped", report.skipped}};
}

json join_shapes_op(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  nif::JoinReport report;
  bytes = nif::join_shapes(file, nif::JoinRequest{whole_list(request, "blocks")}, &report);
  auto out = mesh_counts(report.vertices_before, report.vertices_after, report.triangles_before, report.triangles_after);
  out["target"] = report.target;
  out["removed"] = block_list(report.removed);
  return out;
}

json separate_by_bone_op(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  nif::SeparateReport report;
  bytes = nif::separate_by_bone(file, required_whole(request, "block"), &report);
  return {{"blocks", block_list(report.blocks)}};
}

json separate_shape_op(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  nif::SeparateRequest separate;
  separate.block = required_whole(request, "block");
  const auto* groups = field(request, "groups");
  if (groups == nullptr || !groups->is_array()) throw std::invalid_argument("groups must be a list of vertex lists");
  for (const auto& group : *groups) {
    if (!group.is_array()) throw std::invalid_argument("groups must be a list of vertex lists");
    auto& vertices = separate.groups.emplace_back();
    for (const auto& vertex : group) vertices.push_back(whole_value(vertex, "groups"));
  }
  nif::SeparateReport report;
  bytes = nif::separate_shape(file, separate, &report);
  return {{"blocks", block_list(report.blocks)}};
}

json apply_pose_op(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  nif::PoseApplyReport report;
  bytes = nif::apply_pose_to_skin(file, required_whole(request, "block"), find_pose(request), &report);
  return {{"report", pose_report_json(report)}};
}

std::vector<nif::FloatKey> float_keys(const json& request) {
  const auto* value = field(request, "keys");
  const std::string complaint = "keys must be a list of {\"time\": number, \"value\": [numbers]} entries";
  if (value == nullptr || !value->is_array()) throw std::invalid_argument(complaint);
  std::vector<nif::FloatKey> keys;
  for (const auto& entry : *value) {
    if (!entry.is_object()) throw std::invalid_argument(complaint);
    const auto time = number_field(entry, "time");
    const auto* numbers = field(entry, "value");
    if (!time || numbers == nullptr || !numbers->is_array()) throw std::invalid_argument(complaint);
    nif::FloatKey key{*time, {}};
    for (const auto& number : *numbers) {
      if (!number.is_number()) throw std::invalid_argument(complaint);
      key.value.push_back(number.get<float>());
    }
    keys.push_back(std::move(key));
  }
  return keys;
}

json set_keys_op(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  const auto channel = text_field(request, "channel");
  const auto keys = float_keys(request);
  bytes = nif::replace_key_channel(file, required_whole(request, "block"), channel, whole_field(request, "interpolation"), keys);
  return {{"channel", channel}, {"keys", keys.size()}};
}

// Constraint: a read; the returned bytes are the unchanged file.
json get_keys_op(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  const auto block = required_whole(request, "block");
  auto channels = json::array();
  for (const auto& channel : nif::read_key_channels(file, block)) {
    auto keys = json::array();
    for (const auto& key : channel.keys) keys.push_back({{"time", key.time}, {"value", key.value}});
    channels.push_back({{"channel", channel.name}, {"interpolation", channel.interpolation},
                        {"components", channel.components}, {"keys", std::move(keys)}});
  }
  bytes = file.bytes();
  return {{"block", block}, {"channels", std::move(channels)}};
}

// Constraint: the returned bytes are the .ssf sidecar text, not a NIF.
json segment_ssf_op(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  const auto block = required_whole(request, "block");
  if (block >= file.blocks().size() || file.blocks()[block].type != "BSSubIndexTriShape") {
    throw std::invalid_argument("block " + std::to_string(block) + " is not a BSSubIndexTriShape");
  }
  const auto name = nif::read_shape(file, block).name;
  nif::SsfDiagnostics diagnostics;
  const auto text = nif::generate_ssf(nif::read_segments(file, block), name, file.strings(), &diagnostics);
  const auto raw = std::as_bytes(std::span(text));
  bytes.assign(raw.begin(), raw.end());
  return {{"shape", name}, {"unresolved_ids", block_list(diagnostics.unresolved_ids)},
          {"ambiguous_ids", block_list(diagnostics.ambiguous_ids)}};
}

// Constraint: the open file is the candidate about to be written; no bytes are returned.
json new_failures_op(const nif::NifFile& file, const json& request, std::vector<std::byte>&) {
  const auto baseline = path_field(request, "baseline");
  const auto report = nif::verify_nif_bytes(file.bytes(), path_field(request, "folder"));
  return {{"failures", nif::new_verify_failures(report, baseline.empty() ? std::nullopt : std::optional(baseline))}};
}

json skin_edit_op(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  const auto kind = nif::parse_skin_edit_kind(text_field(request, "kind"));
  if (kind != nif::SkinEditKind::copy_bone && kind != nif::SkinEditKind::mirror_weights) {
    throw std::invalid_argument("kind must be copy_bone or mirror_weights");
  }
  nif::SkinEditRequest edit;
  edit.kind = *kind;
  edit.block = required_whole(request, "block");
  if (kind == nif::SkinEditKind::copy_bone) {
    edit.from_bone = static_cast<std::int32_t>(required_whole(request, "from_bone"));
    edit.to_bone = static_cast<std::int32_t>(required_whole(request, "to_bone"));
    edit.keep_source = flag_field(request, "keep_source");
  } else {
    const auto lane = whole_field(request, "lane").value_or(0);
    if (lane > 2) throw std::invalid_argument("lane must be 0, 1 or 2");
    edit.lane = static_cast<std::uint8_t>(lane);
    edit.from_positive_side = flag_field(request, "from_positive_side", true);
  }
  nif::SkinEditReport report;
  bytes = nif::apply_skin_edit(file, edit, &report);
  return {{"block", report.block}, {"changed", report.vertices_changed}, {"largest", report.max_weight_change},
          {"mirrored", report.mirrored}, {"no_partner_vertex", report.no_partner_vertex},
          {"ambiguous_vertex", report.ambiguous_vertex}, {"no_partner_bone", report.no_partner_bone},
          {"skipped", report.skipped}};
}

using BlockOp = json (*)(const nif::NifFile&, const json&, std::vector<std::byte>&);

constexpr std::array<std::pair<std::string_view, BlockOp>, 18> k_block_ops{{
    {"duplicate_block", duplicate_block_op},
    {"append_child", append_child_op},
    {"sort_children_by_name", sort_children_op},
    {"reparent_block", reparent_block_op},
    {"remove_block", remove_block_op},
    {"attach_alpha", attach_alpha_op},
    {"create_texture_set", create_texture_set_op},
    {"merge_nif_into", merge_nif_op},
    {"bake_shape_transforms", bake_transforms_op},
    {"join_shapes", join_shapes_op},
    {"separate_by_bone", separate_by_bone_op},
    {"separate_shape", separate_shape_op},
    {"apply_pose", apply_pose_op},
    {"set_keys", set_keys_op},
    {"get_keys", get_keys_op},
    {"segment_ssf", segment_ssf_op},
    {"new_failures", new_failures_op},
    {"skin_edit", skin_edit_op},
}};

json block_op_json(const nif::NifFile& file, const json& request, std::vector<std::byte>& bytes) {
  const auto op = text_field(request, "op");
  for (const auto& [name, run] : k_block_ops) {
    if (name != op) continue;
    auto out = run(file, request, bytes);
    out["op"] = op;
    return out;
  }
  json out;
  if (run_skin_tool_op(op, file, request, bytes, out)) {
    out["op"] = op;
    return out;
  }
  throw std::invalid_argument("unknown block op: " + op);
}

nif::VertexColorOp vertex_color_op(const json& request) {
  nif::VertexColorOp op;
  op.block = required_whole(request, "block");
  const auto kind = text_field(request, "kind");
  if (kind == "fill") op.kind = nif::VertexColorKind::fill;
  else if (kind == "channel") op.kind = nif::VertexColorKind::channel;
  else if (kind == "gradient") op.kind = nif::VertexColorKind::gradient;
  else if (kind == "enable") op.kind = nif::VertexColorKind::enable;
  else throw std::invalid_argument("kind must be fill, channel, gradient or enable");
  const auto channel = text_field(request, "channel");
  if (channel == "green") op.channel = nif::ColorChannel::green;
  else if (channel == "blue") op.channel = nif::ColorChannel::blue;
  else if (channel == "alpha") op.channel = nif::ColorChannel::alpha;
  else if (!channel.empty() && channel != "red") throw std::invalid_argument("channel must be red, green, blue or alpha");
  const auto axis = text_field(request, "axis");
  if (axis == "y") op.axis = nif::GradientAxis::y;
  else if (axis == "z") op.axis = nif::GradientAxis::z;
  else if (!axis.empty() && axis != "x") throw std::invalid_argument("axis must be x, y or z");
  op.value = number_field(request, "value").value_or(1.0f);
  op.color = number_array<4>(request, "color", {1.0f, 1.0f, 1.0f, 1.0f});
  op.end_color = number_array<4>(request, "end_color", {0.0f, 0.0f, 0.0f, 1.0f});
  if (field(request, "vertices") != nullptr) {
    op.vertices = whole_list(request, "vertices");
    if (op.vertices->empty()) throw std::invalid_argument("no vertices selected");
  }
  return op;
}

json edit_json(const nif::Edit& edit) {
  json value;
  if (const auto* text = std::get_if<std::string>(&edit.value)) value = *text;
  else if (const auto* number = std::get_if<float>(&edit.value)) value = *number;
  else if (const auto* numbers = std::get_if<std::vector<float>>(&edit.value)) value = *numbers;
  else if (const auto* names = std::get_if<std::vector<std::string>>(&edit.value)) value = *names;
  else if (const auto* whole = std::get_if<std::uint32_t>(&edit.value)) value = *whole;
  return {{"id", edit.id}, {"key", edit.key}, {"value", value}};
}

std::string block_name(const radicle_nif& handle, std::uint32_t block) {
  for (const auto& shape : handle.shapes) {
    if (shape.block == block) return shape.name;
  }
  return {};
}

fo4::material::MaterialFile load_material(const radicle_assets* assets, const json& request, std::string& resolved) {
  const auto explicit_path = path_field(request, "material_file");
  if (!explicit_path.empty()) {
    resolved = fo4::io::utf8(explicit_path);
    return fo4::material::read_material_file(fo4::io::read_binary_file(explicit_path));
  }
  const auto material = text_field(request, "material");
  if (material.empty()) throw std::invalid_argument("material or material_file is required");
  if (assets == nullptr) throw std::invalid_argument("assets are required to resolve a material path");
  resolved = nif::data_relative_material_path(material);
  const auto location = assets->value.locate(resolved);
  if (!location) throw std::invalid_argument("material not found: " + resolved);
  return fo4::material::read_material_file(assets->value.read(*location));
}

}  // namespace

extern "C" {

radicle_status radicle_nif_shape_op_json(const radicle_nif* nif_handle, const char* request_json, uint8_t** out_bytes,
                                         size_t* out_size, uint8_t** out_report, size_t* out_report_size) {
  radicle_c_detail::clear_error();
  zero(out_bytes, out_size);
  zero(out_report, out_report_size);
  if (!nif_handle || !out_bytes || !out_size || !out_report || !out_report_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and every output are required");
  }
  return guarded("unknown exception while running a shape op", [&] {
    std::vector<std::byte> bytes;
    const auto report = shape_op_json(nif_handle->file, parse_request(request_json), bytes);
    return put_bytes_and_report(bytes, report, out_bytes, out_size, out_report, out_report_size);
  });
}

radicle_status radicle_nif_block_op_json(const radicle_nif* nif_handle, const char* request_json, uint8_t** out_bytes,
                                         size_t* out_size, uint8_t** out_report, size_t* out_report_size) {
  radicle_c_detail::clear_error();
  zero(out_bytes, out_size);
  zero(out_report, out_report_size);
  if (!nif_handle || !out_bytes || !out_size || !out_report || !out_report_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and every output are required");
  }
  return guarded("unknown exception while running a block op", [&] {
    std::vector<std::byte> bytes;
    const auto report = block_op_json(nif_handle->file, parse_request(request_json), bytes);
    return put_bytes_and_report(bytes, report, out_bytes, out_size, out_report, out_report_size);
  });
}

radicle_status radicle_nif_fix(const radicle_nif* nif_handle, const char* check, uint8_t** out_bytes, size_t* out_size) {
  radicle_c_detail::clear_error();
  zero(out_bytes, out_size);
  if (!nif_handle || !out_bytes || !out_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif, out_bytes and out_size are required");
  }
  return guarded("unknown exception while fixing a NIF", [&] {
    const bool all = check == nullptr || *check == '\0';
    return put_bytes(all ? nif::fix_nif(nif_handle->file) : nif::fix_nif(nif_handle->file, check), out_bytes, out_size);
  });
}

radicle_status radicle_nif_vertex_color_json(const radicle_nif* nif_handle, const char* request_json, uint8_t** out_bytes,
                                             size_t* out_size) {
  radicle_c_detail::clear_error();
  zero(out_bytes, out_size);
  if (!nif_handle || !out_bytes || !out_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif, out_bytes and out_size are required");
  }
  return guarded("unknown exception while writing vertex colours", [&] {
    return put_bytes(nif::apply_vertex_color(nif_handle->file, vertex_color_op(parse_request(request_json))), out_bytes, out_size);
  });
}

radicle_status radicle_nif_connect_points_apply_json(const radicle_nif* nif_handle, const char* edits_json, uint8_t** out_bytes,
                                                     size_t* out_size) {
  radicle_c_detail::clear_error();
  zero(out_bytes, out_size);
  if (!nif_handle || !edits_json || !out_bytes || !out_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif, edits_json, out_bytes and out_size are required");
  }
  return guarded("unknown exception while applying connect point edits", [&] {
    return put_bytes(nif::apply_connect_point_edits_json(nif_handle->file, edits_json), out_bytes, out_size);
  });
}

radicle_status radicle_nif_pose_list_json(const radicle_nif* nif_handle, const char* request_json, uint8_t** out_report,
                                          size_t* out_report_size) {
  radicle_c_detail::clear_error();
  zero(out_report, out_report_size);
  if (!nif_handle || !out_report || !out_report_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif, out_report and out_report_size are required");
  }
  return guarded("unknown exception while listing poses", [&] {
    const auto request = parse_request(request_json);
    const auto path = path_field(request, "pose_path");
    if (path.empty()) throw std::invalid_argument("pose_path is required");
    const auto block = whole_field(request, "block");
    auto poses = json::array();
    for (const auto& pose : nif::read_pose_library_file(path)) {
      json entry = {{"name", pose.name}, {"bones", pose.bones.size()}};
      if (block) {
        try {
          nif::PoseApplyReport report;
          nif::apply_pose_to_skin(nif_handle->file, *block, pose, &report);
          entry["applied"] = report.applied;
          entry["unknown_pose_bones"] = report.unknown_pose_bones;
          entry["unposed_bones"] = report.unposed_bones;
        } catch (const std::exception& error) {
          entry["error"] = message_of(error);
        }
      }
      poses.push_back(std::move(entry));
    }
    return put_report({{"poses", std::move(poses)}}, out_report, out_report_size);
  });
}

radicle_status radicle_nif_material_link_json(const radicle_nif* nif_handle, const radicle_assets* assets, const char* request_json,
                                              uint8_t** out_report, size_t* out_report_size) {
  radicle_c_detail::clear_error();
  zero(out_report, out_report_size);
  if (!nif_handle || !out_report || !out_report_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif, out_report and out_report_size are required");
  }
  return guarded("unknown exception while reading a material link", [&] {
    const auto request = parse_request(request_json);
    const auto op = text_field(request, "op");
    if (op == "shapes") {
      const auto material = nif::data_relative_material_path(text_field(request, "material"));
      auto shapes = json::array();
      for (const auto block : nif::shapes_using_material(nif_handle->file, material)) {
        shapes.push_back({{"block", block}, {"name", block_name(*nif_handle, block)}});
      }
      return put_report({{"material", material}, {"shapes", std::move(shapes)}}, out_report, out_report_size);
    }
    if (op != "compare" && op != "texture_edits") throw std::invalid_argument("op must be shapes, compare or texture_edits");
    const auto shape = required_whole(request, "shape");
    std::string resolved;
    const auto file = load_material(assets, request, resolved);
    json out = {{"shape", shape}, {"material", resolved}, {"format", file.format == fo4::material::MaterialFormat::bgsm ? "bgsm" : "bgem"}};
    if (op == "compare") {
      auto mismatches = json::array();
      for (const auto& item : nif::compare_shape_material(nif_handle->file, shape, file)) {
        mismatches.push_back({{"field", item.field}, {"nif", item.nif_value}, {"material", item.material_value}});
      }
      out["mismatches"] = std::move(mismatches);
    } else {
      auto edits = json::array();
      for (const auto& edit : nif::shape_material_texture_edits(nif_handle->file, shape, file)) edits.push_back(edit_json(edit));
      out["edits"] = std::move(edits);
      out["missing_texture_set_slots"] = nif::missing_texture_set_slots(nif_handle->file, shape, file);
    }
    return put_report(out, out_report, out_report_size);
  });
}

radicle_status radicle_nif_collision_set(const radicle_nif* nif_handle, const char* node_name, const uint8_t* packfile,
                                         size_t packfile_size, uint32_t body_id, uint8_t** out_bytes, size_t* out_size) {
  radicle_c_detail::clear_error();
  zero(out_bytes, out_size);
  if (!nif_handle || !node_name || !packfile || packfile_size == 0 || !out_bytes || !out_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif, node_name, packfile and every output are required");
  }
  return guarded("unknown exception while setting node collision", [&] {
    const auto body = radicle_c_detail::as_bytes(packfile, packfile_size);
    return put_bytes(nif::ensure_havok_flag(nif::set_node_collision(nif_handle->file, node_name, body, body_id)), out_bytes,
                     out_size);
  });
}

radicle_status radicle_nif_collision_generate(const radicle_nif* nif_handle, const char* node_name, const char* kind,
                                              float mass_kg, uint8_t** out_bytes, size_t* out_size) {
  radicle_c_detail::clear_error();
  zero(out_bytes, out_size);
  if (!nif_handle || !node_name || !kind || !out_bytes || !out_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif, node_name, kind and every output are required");
  }
  return guarded("unknown exception while generating node collision", [&] {
    return put_bytes(nif::generate_node_collision(nif_handle->file, node_name, kind, mass_kg), out_bytes, out_size);
  });
}

radicle_status radicle_nif_collision_remove(const radicle_nif* nif_handle, const char* node_name, uint8_t** out_bytes,
                                            size_t* out_size) {
  radicle_c_detail::clear_error();
  zero(out_bytes, out_size);
  if (!nif_handle || !node_name || !out_bytes || !out_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif, node_name, out_bytes and out_size are required");
  }
  return guarded("unknown exception while removing node collision", [&] {
    return put_bytes(nif::remove_node_collision(nif_handle->file, node_name), out_bytes, out_size);
  });
}

}  // extern "C"
