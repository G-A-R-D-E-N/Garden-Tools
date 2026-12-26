#include "fo4/nif/nif_write.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/structure.hpp"
#include "fo4/nif/skin/skin.hpp"
#include "../nif_internal.hpp"
#include "../write/write_refs.hpp"
#include "../shape/customization_remap_internal.hpp"
#include "../shape/mesh_tools.hpp"
#include "../shape/shape_ops_internal.hpp"
#include "../skin/skin_op_dispatch.hpp"

#include <bit>
#include <nlohmann/json.hpp>
#include <set>

// --- nif_assembly.cpp ---
namespace fo4::nif {
namespace {

using namespace write_detail;

constexpr std::size_t k_bone_transform_bytes = 68;

std::int32_t remap_block(std::int32_t ref, std::uint32_t donor_blocks, std::uint32_t base_blocks,
                         std::uint32_t donor_block) {
  if (ref < 0) return -1;
  if (static_cast<std::uint32_t>(ref) >= donor_blocks) {
    throw parse_error(0, "donor block " + std::to_string(donor_block) + " names a block past the donor file");
  }
  return static_cast<std::int32_t>(base_blocks + static_cast<std::uint32_t>(ref));
}

void remap_ref_at(Bytes& bytes, std::size_t at, std::uint32_t donor_blocks, std::uint32_t base_blocks,
                  std::uint32_t donor_block) {
  write_int(bytes, at, remap_block(read_int<std::int32_t>(bytes, at), donor_blocks, base_blocks, donor_block));
}

void remap_av_name(const NifFile& donor, std::uint32_t donor_block, Bytes& bytes,
                   const std::vector<std::int32_t>& string_remap) {
  const auto& info = donor.blocks()[donor_block];
  if (bytes.size() < 16) {
    throw parse_error(0, "donor block " + std::to_string(donor_block) + " is shorter than its object prefix");
  }
  const std::size_t extras = read_int<std::uint32_t>(bytes, 4);
  if (8 + extras * 4 + 4 + 4 + 52 > bytes.size()) {
    throw parse_error(0, "donor block " + std::to_string(donor_block) + " is shorter than its object prefix");
  }
  const auto name = read_int<std::int32_t>(bytes, 0);
  if (name == -1) {
  } else if (name < 0 || static_cast<std::size_t>(name) >= string_remap.size()) {
    throw parse_error(info.offset, "donor block names a string past the donor file");
  } else {
    write_int(bytes, 0, string_remap[static_cast<std::size_t>(name)]);
  }
  const std::size_t at = 8 + extras * 4 + 4 + 4 + 52;
  if (at + 4 > bytes.size()) {
    throw parse_error(info.offset, "donor block is shorter than its collision reference");
  }
  if (read_int<std::int32_t>(bytes, at) >= 0) {
    throw std::invalid_argument("donor block " + std::to_string(donor_block) + " carries collision");
  }
}

}

std::vector<std::byte> merge_nif_into(const NifFile& base, const NifFile& donor, std::uint32_t parent) {
  if (parent >= base.blocks().size() || base.node_for_block(parent) < 0) {
    throw std::invalid_argument("merge_nif_into needs a base node to parent the donor roots");
  }
  if (donor.blocks().empty()) return base.bytes();
  auto model = write_detail::load_model(base);
  const auto donor_model = write_detail::load_model(donor);
  const std::uint32_t base_blocks = static_cast<std::uint32_t>(model.blocks.size());
  const std::uint32_t donor_blocks = static_cast<std::uint32_t>(donor.blocks().size());

  std::map<std::string, std::int32_t> string_index;
  for (std::size_t i = 0; i < model.strings.size(); ++i) string_index[model.strings[i]] = static_cast<std::int32_t>(i);
  std::vector<std::int32_t> string_remap(donor.strings().size(), -1);
  for (std::size_t i = 0; i < donor.strings().size(); ++i) {
    const auto found = string_index.find(donor.strings()[i]);
    if (found != string_index.end()) {
      string_remap[i] = found->second;
      continue;
    }
    string_remap[i] = static_cast<std::int32_t>(model.strings.size());
    string_index[donor.strings()[i]] = string_remap[i];
    model.strings.push_back(donor.strings()[i]);
  }
  const auto remap_string_at = [&](Bytes& bytes, std::size_t at, std::uint32_t donor_block) {
    const auto ref = read_int<std::int32_t>(bytes, at);
    if (ref < 0) return;
    if (static_cast<std::size_t>(ref) >= string_remap.size()) {
      throw parse_error(0, "donor block " + std::to_string(donor_block) + " names a string past the donor file");
    }
    write_int(bytes, at, string_remap[static_cast<std::size_t>(ref)]);
  };

  std::map<std::string, std::uint16_t> type_index;
  for (std::size_t i = 0; i < model.block_types.size(); ++i) type_index[model.block_types[i]] = static_cast<std::uint16_t>(i);

  for (std::uint32_t d = 0; d < donor_blocks; ++d) {
    const auto& info = donor.blocks()[d];
    Bytes bytes(donor.bytes().begin() + static_cast<std::ptrdiff_t>(info.offset),
                donor.bytes().begin() + static_cast<std::ptrdiff_t>(info.offset + info.size));
    const std::string type = info.type;
    bool follow_refs = true;
    if (type == "BSSkin::BoneData") {
      follow_refs = false;
    } else if (type == "NiAlphaProperty") {
      if (bytes.size() < 12) throw parse_error(info.offset, "donor alpha property is truncated");
      const std::size_t extras = read_int<std::uint32_t>(bytes, 4);
      if (12 + extras * 4 > bytes.size()) throw parse_error(info.offset, "donor alpha property is truncated");
      remap_string_at(bytes, 0, d);
    } else if (type == "NiStringExtraData") {
      if (bytes.size() < 8) throw parse_error(info.offset, "donor string extra data is truncated");
      remap_string_at(bytes, 0, d);
      remap_string_at(bytes, 4, d);
      follow_refs = false;
    } else if (type == "BSShaderTextureSet") {
      follow_refs = false;
    } else if (type == "NiTransformData" || type == "NiKeyframeData" || type == "NiPosData" ||
               type == "NiFloatData" || type == "NiBoolData") {
      follow_refs = false;
    } else if (type == "NiTextKeyExtraData") {
      if (bytes.size() < 8) throw parse_error(info.offset, "donor text key block is truncated");
      const std::size_t keys = read_int<std::uint32_t>(bytes, 4);
      if (bytes.size() != 8 + keys * 8) throw parse_error(info.offset, "donor text key block is truncated");
      remap_string_at(bytes, 0, d);
      for (std::size_t i = 0; i < keys; ++i) remap_string_at(bytes, 8 + 8 * i + 4, d);
      follow_refs = false;
    } else if (type == "BSSkin::Instance" || type == "BSDismemberSkinInstance") {
    } else if (type == "BSLightingShaderProperty") {
      if (bytes.size() < 12) throw parse_error(info.offset, "donor shader block is truncated");
      remap_string_at(bytes, 4, d);
      const std::size_t extras = read_int<std::uint32_t>(bytes, 8);
      if (12 + extras * 4 + 4 + 8 + 16 + 4 + 12 + 4 + 4 > bytes.size()) {
        throw parse_error(info.offset, "donor shader block is truncated");
      }
      remap_string_at(bytes, 12 + extras * 4 + 4 + 8 + 16 + 4 + 12 + 4, d);
    } else if (type == "BSEffectShaderProperty") {
      if (bytes.size() < 4) throw parse_error(info.offset, "donor effect shader block is truncated");
      remap_string_at(bytes, 0, d);
    } else if (type == "BSXFlags" || type == "NiIntegerExtraData" || type == "NiFloatExtraData" ||
               type == "NiBooleanExtraData" || type == "BSConnectPoint::Parents" ||
               type == "BSConnectPoint::Children") {
      if (bytes.size() < 4) throw parse_error(info.offset, "donor extra-data block is truncated");
      remap_string_at(bytes, 0, d);
      follow_refs = false;
    } else if (donor.node_for_block(d) >= 0 || is_shape_block_type(type)) {
      remap_av_name(donor, d, bytes, string_remap);
    } else {
      throw std::invalid_argument("merge_nif_into refuses donor block type " + type);
    }
    if (follow_refs) {
      for (const auto at : write_detail::ref_offsets(donor_model, d, true)) {
        remap_ref_at(bytes, at, donor_blocks, base_blocks, d);
      }
    }
    const auto found = type_index.find(type);
    if (found != type_index.end()) {
      model.block_type_index.push_back(found->second);
    } else {
      const auto index = static_cast<std::uint16_t>(model.block_types.size());
      model.block_types.push_back(type);
      type_index[type] = index;
      model.block_type_index.push_back(index);
    }
    model.blocks.push_back(std::move(bytes));
  }
  auto bytes = write_detail::serialize(model);
  for (const auto root : donor.roots()) {
    const auto live = read_nif(bytes);
    bytes = append_child(live, parent, base_blocks + root);
  }
  const auto check = read_nif(bytes);
  if (check.blocks().size() != base.blocks().size() + donor_blocks) {
    throw std::runtime_error("internal error: the merged file lost blocks");
  }
  return bytes;
}

std::vector<std::byte> group_shapes_under_node(const NifFile& nif, const std::string& name) {
  if (nif.roots().empty()) throw std::invalid_argument("group_shapes_under_node needs a root node");
  auto model = write_detail::load_model(nif);
  const auto name_index = static_cast<std::int32_t>(model.strings.size());
  model.strings.push_back(name);
  const auto strung = read_nif(write_detail::serialize(model));
  Bytes payload;
  const auto put = [&payload](std::uint32_t value) {
    for (std::size_t i = 0; i < 4; ++i) payload.push_back(static_cast<std::byte>((value >> (8 * i)) & 0xFFU));
  };
  put(static_cast<std::uint32_t>(name_index));
  put(0);
  put(0xFFFFFFFFU);
  put(0xEU);
  for (const float value : {0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 1.0f}) {
    put(std::bit_cast<std::uint32_t>(value));
  }
  put(0xFFFFFFFFU);
  put(0);
  auto bytes = add_block(strung, strung.roots().front(), "NiNode", payload);
  const auto node = static_cast<std::uint32_t>(strung.blocks().size());
  const auto count = strung.blocks().size();
  for (std::uint32_t block = 0; block < count; ++block) {
    if (is_shape_block_type(strung.blocks()[block].type)) bytes = reparent_block(read_nif(bytes), block, node);
  }
  return bytes;
}

std::vector<std::byte> bake_shape_transforms(const NifFile& nif, const std::vector<std::uint32_t>& blocks,
                                             BakeReport* report) {
  BakeReport result;
  auto bytes = nif.bytes();
  for (const auto block : blocks) {
    if (block >= read_nif(bytes).blocks().size()) {
      result.skipped.push_back("block " + std::to_string(block) + ": no such block");
      continue;
    }
    ShapeOpRequest request;
    request.op = ShapeOp::apply_transform;
    request.blocks = {block};
    ShapeOpReport op_report;
    try {
      bytes = apply_shape_op(read_nif(bytes), request, &op_report);
    } catch (const std::exception& error) {
      result.skipped.push_back("block " + std::to_string(block) + ": " + error.what());
      continue;
    }
    if (!op_report.changed.empty()) {
      result.baked.push_back(block);
    } else {
      const std::string reason = op_report.skipped.empty() ? "no change" : op_report.skipped.front();
      result.skipped.push_back(reason);
    }
  }
  if (report != nullptr) *report = result;
  return bytes;
}

std::string write_pose_library(const std::vector<Pose>& poses) {
  nlohmann::json root = nlohmann::json::object();
  nlohmann::json list = nlohmann::json::array();
  std::set<std::string> seen;
  for (const auto& pose : poses) {
    if (pose.name.empty()) throw std::invalid_argument("pose library needs a name for every pose");
    if (!seen.insert(pose.name).second) {
      throw std::invalid_argument("pose library names pose \"" + pose.name + "\" twice");
    }
    nlohmann::json entry = nlohmann::json::object();
    entry["name"] = pose.name;
    nlohmann::json bones = nlohmann::json::object();
    for (const auto& [name, bone] : pose.bones) {
      for (const auto value : bone.translation) {
        if (!std::isfinite(value)) throw std::invalid_argument("pose \"" + pose.name + "\" has a bad translation");
      }
      for (const auto value : bone.rotation) {
        if (!std::isfinite(value)) throw std::invalid_argument("pose \"" + pose.name + "\" has a bad rotation");
      }
      if (!std::isfinite(bone.scale)) throw std::invalid_argument("pose \"" + pose.name + "\" has a bad scale");
      nlohmann::json record = nlohmann::json::object();
      record["t"] = bone.translation;
      record["r"] = bone.rotation;
      record["s"] = bone.scale;
      bones[name] = std::move(record);
    }
    entry["bones"] = std::move(bones);
    list.push_back(std::move(entry));
  }
  root["poses"] = std::move(list);
  return root.dump(2);
}

std::vector<Pose> read_pose_library(std::string_view text) {
  nlohmann::json root;
  try {
    root = nlohmann::json::parse(std::string(text));
  } catch (const nlohmann::json::exception& error) {
    throw parse_error(0, error.what());
  }
  if (!root.is_object() || !root.contains("poses") || !root.at("poses").is_array()) {
    throw parse_error(0, "pose library needs a poses array");
  }
  std::vector<Pose> poses;
  for (const auto& entry : root.at("poses")) {
    if (!entry.is_object() || !entry.contains("name") || !entry.at("name").is_string()) {
      throw parse_error(0, "pose library needs a name for every pose");
    }
    Pose pose;
    pose.name = entry.at("name").get<std::string>();
    if (!entry.contains("bones") || !entry.at("bones").is_object()) {
      throw parse_error(0, "pose \"" + pose.name + "\" needs a bones object");
    }
    for (const auto& [name, record] : entry.at("bones").items()) {
      if (!record.is_object() || !record.contains("t") || !record.contains("r") || !record.contains("s")) {
        throw parse_error(0, "pose \"" + pose.name + "\" bone \"" + name + "\" needs t, r and s");
      }
      PoseBone bone;
      if (!record.at("t").is_array() || record.at("t").size() != 3 || !record.at("r").is_array() ||
          record.at("r").size() != 4 || !record.at("s").is_number()) {
        throw parse_error(0, "pose \"" + pose.name + "\" bone \"" + name + "\" has invalid t, r or s");
      }
      try {
        bone.translation = record.at("t").get<std::array<float, 3>>();
        bone.rotation = record.at("r").get<std::array<float, 4>>();
        bone.scale = record.at("s").get<float>();
      } catch (const nlohmann::json::exception& error) {
        throw parse_error(0, "pose \"" + pose.name + "\" bone \"" + name + "\": " + error.what());
      }
      pose.bones[name] = bone;
    }
    poses.push_back(std::move(pose));
  }
  return poses;
}

std::vector<std::byte> apply_pose_to_skin(const NifFile& nif, std::uint32_t instance_block, const Pose& pose,
                                          PoseApplyReport* report) {
  if (instance_block >= nif.blocks().size()) throw std::invalid_argument("pose target is past the file");
  const auto& info = nif.blocks()[instance_block];
  std::vector<std::string> names;
  std::int32_t bonedata_ref = -1;
  if (info.type == "BSSkin::Instance") {
    for (const auto& bone : read_bones(nif, instance_block)) names.push_back(bone.name);
    auto cursor = detail::block_cursor(nif, instance_block);
    cursor.read_i32();
    bonedata_ref = cursor.read_i32();
  } else if (info.type == "BSDismemberSkinInstance") {
    const auto skin = read_dismember_skin(nif, instance_block);
    names = skin.bone_names;
    bonedata_ref = skin.bonedata_ref;
  } else {
    throw std::invalid_argument("pose target is " + info.type + ", not a skin instance");
  }
  if (bonedata_ref < 0 || static_cast<std::size_t>(bonedata_ref) >= nif.blocks().size()) {
    throw std::invalid_argument("pose target has no bone data block");
  }
  auto model = write_detail::load_model(nif);
  Bytes& bonedata = model.blocks[static_cast<std::uint32_t>(bonedata_ref)];
  if (bonedata.size() != 4 + names.size() * k_bone_transform_bytes) {
    throw std::invalid_argument("pose target bone data does not hold one transform per bone");
  }
  PoseApplyReport result;
  std::set<std::string> posed;
  for (std::size_t b = 0; b < names.size(); ++b) {
    const auto found = pose.bones.find(names[b]);
    if (found == pose.bones.end()) {
      result.unposed_bones.push_back(names[b]);
      continue;
    }
    const auto& bone = found->second;
    for (const auto value : bone.translation) {
      if (!std::isfinite(value)) throw std::invalid_argument("pose \"" + pose.name + "\" has a bad translation");
    }
    float norm_sq = 0.0f;
    for (const auto value : bone.rotation) {
      if (!std::isfinite(value)) throw std::invalid_argument("pose \"" + pose.name + "\" has a bad rotation");
      norm_sq += value * value;
    }
    if (!(norm_sq > 0.0f) || !std::isfinite(norm_sq)) {
      throw std::invalid_argument("pose \"" + pose.name + "\" bone \"" + names[b] + "\" has no usable rotation");
    }
    if (!std::isfinite(bone.scale)) throw std::invalid_argument("pose \"" + pose.name + "\" has a bad scale");
    const std::size_t at = 4 + b * k_bone_transform_bytes;
    const float inv = 1.0f / std::sqrt(norm_sq);
    const float x = bone.rotation[0] * inv;
    const float y = bone.rotation[1] * inv;
    const float z = bone.rotation[2] * inv;
    const float w = bone.rotation[3] * inv;
    const std::array<float, 9> matrix{1 - 2 * (y * y + z * z), 2 * (x * y - z * w),     2 * (x * z + y * w),
                                      2 * (x * y + z * w),     1 - 2 * (x * x + z * z), 2 * (y * z - x * w),
                                      2 * (x * z - y * w),     2 * (y * z + x * w),     1 - 2 * (x * x + y * y)};
    for (std::size_t k = 0; k < 9; ++k) {
      write_int(bonedata, at + 16 + 4 * k, std::bit_cast<std::uint32_t>(matrix[k]));
    }
    for (std::size_t k = 0; k < 3; ++k) {
      write_int(bonedata, at + 52 + 4 * k, std::bit_cast<std::uint32_t>(bone.translation[k]));
    }
    write_int(bonedata, at + 64, std::bit_cast<std::uint32_t>(bone.scale));
    result.applied++;
    posed.insert(names[b]);
  }
  for (const auto& [name, bone] : pose.bones) {
    (void)bone;
    if (posed.count(name) == 0) result.unknown_pose_bones.push_back(name);
  }
  if (report != nullptr) *report = result;
  auto bytes = write_detail::serialize(model);
  read_nif(bytes);
  return bytes;
}

}

// --- shape_ops.cpp ---
namespace fo4::nif {
namespace {

using mesh_detail::Delta;
using namespace shape_detail;
using namespace write_detail;

constexpr std::array<std::pair<std::string_view, ShapeOp>, 15> k_op_names{{
    {"recalc_normals", ShapeOp::recalc_normals},
    {"recalc_tangents", ShapeOp::recalc_tangents},
    {"flip_normals", ShapeOp::flip_normals},
    {"flip_winding", ShapeOp::flip_winding},
    {"apply_transform", ShapeOp::apply_transform},
    {"refresh_bounds", ShapeOp::refresh_bounds},
    {"weld_vertices", ShapeOp::weld_vertices},
    {"remove_degenerate_triangles", ShapeOp::remove_degenerate_triangles},
    {"remove_unused_vertices", ShapeOp::remove_unused_vertices},
    {"simplify", ShapeOp::simplify},
    {"sanitize", ShapeOp::sanitize},
    {"normalize_weights", ShapeOp::normalize_weights},
    {"limit_influences", ShapeOp::limit_influences},
    {"prune_weights", ShapeOp::prune_weights},
    {"copy_weights", ShapeOp::copy_weights},
}};
constexpr std::string_view k_dynamic_type = "BSDynamicTriShape";
constexpr float k_max_crease_degrees = 180.0f;
constexpr std::uint32_t k_max_influences = 4;

using Reason = std::optional<std::string>;

std::string skipped_text(std::uint32_t block, std::string_view reason) {
  return "block " + std::to_string(block) + ": " + std::string(reason);
}

float determinant(const Transform& xf) {
  const auto& r = xf.r;
  return r[0] * (r[4] * r[8] - r[5] * r[7]) - r[1] * (r[3] * r[8] - r[5] * r[6]) +
         r[2] * (r[3] * r[7] - r[4] * r[6]);
}

Vec3 direction(const Transform& xf, const Vec3& v) {
  const auto turned = linear(xf, v);
  return dot(turned, turned) > 0.0f ? unit(turned) : turned;
}

void negate(std::vector<Vec3>& vectors) {
  for (auto& v : vectors) v = scale(v, -1.0f);
}

bool all_finite(const std::vector<Vec3>& vectors) {
  return std::all_of(vectors.begin(), vectors.end(), [](const Vec3& v) {
    return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]);
  });
}

bool finite_transform(const Transform& xf) {
  const auto finite = [](float value) { return std::isfinite(value); };
  return finite(xf.s) && std::all_of(xf.r, xf.r + 9, finite) && std::all_of(xf.t, xf.t + 3, finite);
}

bool finite_sphere(const std::array<float, 4>& sphere) {
  return std::all_of(sphere.begin(), sphere.end(), [](float value) { return std::isfinite(value); });
}

std::string crease_warning(const std::vector<std::uint32_t>& vertices) {
  constexpr std::size_t k_listed = 20;
  std::string text = "the crease is not honoured at vertices ";
  for (std::size_t i = 0; i < std::min(vertices.size(), k_listed); ++i) {
    if (i != 0) text += ", ";
    text += std::to_string(vertices[i]);
  }
  if (vertices.size() > k_listed) text += " and " + std::to_string(vertices.size() - k_listed) + " more";
  return text + ", which keep the normal of their larger corner group";
}

Reason recalc_normals_block(const Shape& shape, const Layout& layout, float crease_degrees, Bytes& bytes,
                            Delta* delta) {
  if (shape.normals.empty()) return "no normals stored";
  if (shape.tris.empty()) return "no triangles";
  if (layout.has_tangent && !layout.has_uv) {
    return "tangents are stored without UVs, so the tangent frame cannot follow new normals";
  }
  auto mesh = shape_detail::shape_mesh(shape);
  auto frame = shape_detail::read_frame(shape, layout);
  auto smoothed = shape_detail::smooth_normals(mesh, crease_degrees);
  frame.normals = std::move(smoothed.normals);
  if (delta != nullptr) delta->unhonoured_vertices = std::move(smoothed.unhonoured);
  if (layout.has_tangent && layout.has_uv) {
    mesh.normals = frame.normals;
    import_detail::add_tangent_frame(mesh);
    frame.tangents = mesh.tangents;
    frame.bitangents = mesh.bitangents;
  }
  shape_detail::write_frame(bytes, layout, frame);
  return std::nullopt;
}

Reason recalc_tangents_block(const Shape& shape, const Layout& layout, Bytes& bytes) {
  if (shape.normals.empty()) return "no normals stored";
  if (!layout.has_tangent) return "no tangents stored";
  if (!layout.has_uv) return "no UVs to take the tangent frame from";
  if (shape.tris.empty()) return "no triangles";
  auto mesh = shape_detail::shape_mesh(shape);
  import_detail::add_tangent_frame(mesh);
  auto frame = shape_detail::read_frame(shape, layout);
  frame.tangents = mesh.tangents;
  frame.bitangents = mesh.bitangents;
  shape_detail::write_frame(bytes, layout, frame);
  return std::nullopt;
}

Reason flip_normals_block(const Shape& shape, const Layout& layout, Bytes& bytes) {
  if (shape.normals.empty()) return "no normals stored";
  auto frame = shape_detail::read_frame(shape, layout);
  negate(frame.normals);
  negate(frame.tangents);
  negate(frame.bitangents);
  shape_detail::write_frame(bytes, layout, frame);
  return std::nullopt;
}

Reason flip_winding_block(const Shape& shape, const Layout& layout, Bytes& bytes) {
  if (shape.tris.empty()) return "no triangles";
  shape_detail::swap_winding(bytes, layout);
  return std::nullopt;
}

Reason apply_transform_block(const NifFile& nif, std::uint32_t block, const Shape& shape, const Layout& layout,
                             Bytes& bytes) {
  if (layout.skinned || shape.skin_ref >= 0) return "skinned, so its vertices are in skin space";
  if (!layout.full) return "half-precision positions have no exact bake";
  if (nif.blocks()[block].type == k_dynamic_type) {
    return "BSDynamicTriShape keeps dynamic vertices after its triangles, which are not baked";
  }
  const auto xf = block_transform(nif, block);
  if (!finite_transform(xf)) return "the transform has a non-finite component";
  if (!(xf.s > 0.0f) || determinant(xf) <= 0.0f) return "the transform mirrors or flattens the shape";
  auto positions = shape_detail::to_vec3(shape.verts);
  for (auto& p : positions) p = place(xf, p);
  auto frame = shape_detail::read_frame(shape, layout);
  for (auto& n : frame.normals) n = direction(xf, n);
  for (auto& t : frame.tangents) t = direction(xf, t);
  for (auto& b : frame.bitangents) b = direction(xf, b);
  if (!all_finite(positions) || !all_finite(frame.normals) || !all_finite(frame.tangents) ||
      !all_finite(frame.bitangents)) {
    return "a transformed vertex or normal is not finite";
  }
  const auto sphere = import_detail::bounding_sphere(positions);
  if (!finite_sphere(sphere)) return "the bounding sphere is not finite";
  shape_detail::write_positions(bytes, layout, positions);
  shape_detail::write_frame(bytes, layout, frame);
  shape_detail::write_sphere(bytes, layout, sphere);
  shape_detail::write_identity_transform(bytes, layout);
  return std::nullopt;
}

Reason refresh_bounds_block(const Shape& shape, const Layout& layout, Bytes& bytes) {
  const auto sphere = import_detail::bounding_sphere(shape_detail::to_vec3(shape.verts));
  if (!finite_sphere(sphere)) return "the bounding sphere is not finite";
  shape_detail::write_sphere(bytes, layout, sphere);
  return std::nullopt;
}

Reason apply_to_block(const NifFile& nif, Model& model, const ShapeOpRequest& request, std::uint32_t block,
                      Delta* delta) {
  const auto shape = read_shape(nif, block);
  if (shape.verts.empty()) return "no vertex data";
  const auto layout = shape_detail::read_layout(nif, block);
  if (is_mesh_shape_op(request.op)) {
    if (request.op == ShapeOp::remove_degenerate_triangles) {
      return mesh_detail::apply_mesh_op(model, block, request.op, layout, request.ratio, delta);
    }
    CustomizationRemap remap;
    if (const auto reason = remap_detail::load_for_op(nif, block, remap)) return *reason;
    const auto result = mesh_detail::apply_mesh_op(model, block, request.op, layout, request.ratio, delta,
                                                   remap.remap_block >= 0 ? &remap.records : nullptr);
    if (!result && remap.remap_block >= 0) remap_detail::store_records(model, remap.remap_block, remap.records);
    return result;
  }
  auto& bytes = model.blocks[block];
  Reason reason;
  switch (request.op) {
    case ShapeOp::recalc_normals:
      reason = recalc_normals_block(shape, layout, request.crease_degrees, bytes, delta);
      break;
    case ShapeOp::recalc_tangents:
      reason = recalc_tangents_block(shape, layout, bytes);
      break;
    case ShapeOp::flip_normals:
      reason = flip_normals_block(shape, layout, bytes);
      break;
    case ShapeOp::flip_winding:
      reason = flip_winding_block(shape, layout, bytes);
      break;
    case ShapeOp::apply_transform:
      reason = apply_transform_block(nif, block, shape, layout, bytes);
      break;
    case ShapeOp::refresh_bounds:
      reason = refresh_bounds_block(shape, layout, bytes);
      break;
    case ShapeOp::sanitize:
      reason = mesh_detail::sanitize_normals(bytes, shape, layout);
      break;
    case ShapeOp::normalize_weights:
    case ShapeOp::limit_influences:
    case ShapeOp::prune_weights:
    case ShapeOp::copy_weights:
      reason = skin_detail::apply_skin_op(nif, request, block, shape, layout, bytes, delta);
      break;
    default:
      reason = "unknown operation";
      break;
  }
  if (!reason && delta != nullptr) {
    delta->vertices_before = shape.verts.size() / 3;
    delta->vertices_after = delta->vertices_before;
    delta->triangles_before = shape.tris.size() / 3;
    delta->triangles_after = delta->triangles_before;
  }
  return reason;
}

std::vector<std::uint32_t> target_blocks(const NifFile& nif, std::vector<std::uint32_t> requested) {
  if (requested.empty()) {
    for (std::uint32_t block = 0; block < nif.blocks().size(); ++block) {
      if (is_shape_block_type(nif.blocks()[block].type)) requested.push_back(block);
    }
    return requested;
  }
  std::sort(requested.begin(), requested.end());
  requested.erase(std::unique(requested.begin(), requested.end()), requested.end());
  return requested;
}

void require_round_trip(const NifFile& nif, const std::vector<std::byte>& bytes, const ShapeOpRequest& request,
                        const ShapeOpReport& report) {
  const auto before = read_shapes(nif);
  const auto after = read_shapes(read_nif(bytes));
  if (before.size() != after.size()) {
    throw std::runtime_error("internal error: the edited NIF has a different shape count");
  }
  for (std::size_t i = 0; i < before.size(); ++i) {
    const bool changed =
        std::find(report.changed.begin(), report.changed.end(), before[i].block) != report.changed.end();
    if (changed && is_mesh_shape_op(request.op)) continue;
    if (after[i].verts.size() != before[i].verts.size() || after[i].tris.size() != before[i].tris.size()) {
      throw std::runtime_error("internal error: a shape kept its counts but reads back differently");
    }
  }
}

}

bool is_mesh_shape_op(ShapeOp op) noexcept {
  return op == ShapeOp::weld_vertices || op == ShapeOp::remove_degenerate_triangles ||
         op == ShapeOp::remove_unused_vertices || op == ShapeOp::simplify;
}

std::optional<ShapeOp> parse_shape_op(std::string_view name) {
  for (const auto& [text, op] : k_op_names) {
    if (text == name) return op;
  }
  return std::nullopt;
}

const char* shape_op_name(ShapeOp op) noexcept {
  for (const auto& [text, value] : k_op_names) {
    if (value == op) return text.data();
  }
  return "";
}

std::vector<std::byte> apply_shape_op(const NifFile& nif, const ShapeOpRequest& request, ShapeOpReport* report) {
  if (!(request.crease_degrees >= 0.0f && request.crease_degrees <= k_max_crease_degrees)) {
    throw std::invalid_argument("crease_degrees must be between 0 and 180");
  }
  if (request.op == ShapeOp::simplify && !(request.ratio > 0.0f && request.ratio < 1.0f)) {
    throw std::invalid_argument("ratio must be above 0 and below 1");
  }
  if (request.op == ShapeOp::limit_influences &&
      (request.max_influences < 1 || request.max_influences > k_max_influences)) {
    throw std::invalid_argument("max_influences must be between 1 and 4");
  }
  if (request.op == ShapeOp::prune_weights && !(request.prune_threshold >= 0.0f && request.prune_threshold < 1.0f)) {
    throw std::invalid_argument("prune_threshold must be at least 0 and below 1");
  }
  if (request.op == ShapeOp::copy_weights) {
    if (!request.source_block) throw std::invalid_argument("copy_weights needs a source_block");
    const auto source = *request.source_block;
    if (source >= nif.blocks().size() || !is_shape_block_type(nif.blocks()[source].type)) {
      throw std::invalid_argument("source_block must be a tri-shape block");
    }
  }
  auto model = write_detail::load_model(nif);
  ShapeOpReport result;
  for (const auto block : target_blocks(nif, request.blocks)) {
    if (block >= nif.blocks().size()) {
      result.skipped.push_back(skipped_text(block, "no such block"));
    } else if (!is_shape_block_type(nif.blocks()[block].type)) {
      result.skipped.push_back(skipped_text(block, "not a tri-shape"));
    } else {
      Delta delta;
      if (const auto reason = apply_to_block(nif, model, request, block, &delta)) {
        result.skipped.push_back(skipped_text(block, *reason));
      } else {
        result.changed.push_back(block);
        if (!delta.unhonoured_vertices.empty()) {
          result.warnings.push_back(skipped_text(block, crease_warning(delta.unhonoured_vertices)));
        }
        result.vertices_before += delta.vertices_before;
        result.vertices_after += delta.vertices_after;
        result.triangles_before += delta.triangles_before;
        result.triangles_after += delta.triangles_after;
        result.max_error = std::max(result.max_error, delta.max_error);
        result.vertices_changed += delta.vertices_changed;
        result.max_weight_change = std::max(result.max_weight_change, delta.max_weight_change);
      }
    }
  }
  auto bytes = write_detail::serialize(model);
  require_round_trip(nif, bytes, request, result);
  if (report != nullptr) *report = std::move(result);
  return bytes;
}

}
