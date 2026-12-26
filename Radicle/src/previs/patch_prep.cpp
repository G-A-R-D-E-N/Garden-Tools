#include "fo4/previs/patch_prep.hpp"

#include "fo4/io/path_text.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/shape/shape_mesh.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <format>
#include <system_error>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "fo4/previs/patch_io.hpp"

namespace fo4::previs {
namespace {

void measureSphere(PrepShape& shape) {
  const auto vertexCount = shape.positions.size() / 3u;
  if (vertexCount == 0) return;
  double center[3]{};
  for (std::size_t v = 0; v < vertexCount; ++v) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      center[axis] += static_cast<double>(shape.positions[3 * v + axis]) / static_cast<double>(vertexCount);
    }
  }
  double radiusSq = 0.0;
  for (std::size_t v = 0; v < vertexCount; ++v) {
    double distanceSq = 0.0;
    for (std::size_t axis = 0; axis < 3; ++axis) {
      const double delta = static_cast<double>(shape.positions[3 * v + axis]) - center[axis];
      distanceSq += delta * delta;
    }
    radiusSq = std::max(radiusSq, distanceSq);
  }
  for (std::size_t axis = 0; axis < 3; ++axis) shape.local_center[axis] = static_cast<float>(center[axis]);
  shape.local_radius = static_cast<float>(std::sqrt(radiusSq));
}

std::expected<PrepModel, std::string> loadModel(const std::vector<std::byte>& bytes, const std::filesystem::path& path, const std::string& modelPath) {
  if (bytes.empty()) return std::unexpected("STAT mesh could not be read: " + modelPath);
  PrepModel model;
  model.path = path;
  model.nif_bytes = bytes;
  std::string material;
  try {
    const auto nif = nif::read_nif(bytes);
    for (std::size_t block = 0; block < nif.blocks().size(); ++block) {
      const auto shapeMesh = nif::read_shape_mesh(nif, static_cast<std::uint32_t>(block));
      if (!shapeMesh.has_value()) continue;
      const auto frame = nif::shape_to_global(nif, static_cast<std::uint32_t>(block));
      if (!csg_frame_is_unrotated(frame)) {
        model.rotated_node = true;
        return model;
      }
      PrepShape shape;
      shape.mesh = csg_mesh_from_shape(*shapeMesh, frame);
      shape.positions = csg_mesh_positions(shape.mesh);
      measureSphere(shape);
      model.shapes.push_back(std::move(shape));
    }
    if (model.shapes.empty()) {
      return std::unexpected("STAT mesh carries no vertex data to combine: " + modelPath);
    }
    for (const auto& shape : nif::read_shapes(nif)) {
      if (material.empty()) material = shape.material;
      if (!shape.verts.empty()) break;
    }
  } catch (const std::exception& error) {
    return std::unexpected("STAT mesh could not be parsed: " + modelPath + ": " + error.what());
  }
  model.material = material;
  return model;
}

}

namespace {

bool pack_levels_into_mesh(const LodLevels& levels, CsgMeshObject& mesh) {
  const auto packed = pack_lod_levels(levels, mesh.vertices, mesh.vertex_bytes());
  if (!packed.has_value()) return false;
  mesh.indices = packed->indices;
  mesh.higher_lod_indices = packed->higher_lod_indices;
  mesh.vertices = packed->vertices;
  mesh.vertex_count = packed->vertex_count;
  mesh.level_vertex_count = packed->level_vertex_count;
  return true;
}

}

// Constraint: the archive lookup takes an archive path, so a MODL that already names Meshes is not prefixed again.
std::string archive_model_path(std::string model_path) {
  std::ranges::replace(model_path, '\\', '/');
  auto root = model_path.substr(0, 7);
  std::ranges::transform(root, root.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return root == "meshes/" ? model_path : "Meshes/" + model_path;
}

std::vector<std::byte> read_model_file(const std::filesystem::path& data_directory,
                                       const std::string& model_path,
                                       const ReadModelBytes& read_model) {
  auto spelled = model_path;
  std::ranges::replace(spelled, '\\', '/');
  const std::filesystem::path relative(spelled);
  const auto path = relative.is_absolute() ? relative : data_directory / relative;
  std::error_code error;
  const auto meshes_path = data_directory / "Meshes" / relative;
  if (std::filesystem::is_regular_file(path, error)) return read_patch_file(path);
  if (!relative.is_absolute() && std::filesystem::is_regular_file(meshes_path, error)) {
    return read_patch_file(meshes_path);
  }
  if (!read_model) return {};
  return read_model(relative.is_absolute() ? model_path : archive_model_path(model_path));
}

namespace {

std::optional<std::string> reduce_shapes(PrepModel& model, const PrecombineModelGroup& group) {
  for (auto& shape : model.shapes) {
    if (shape.positions.empty() || shape.mesh.indices.empty()) continue;
    try {
      const auto levels = group.lod_target.has_value()
                              ? reduce_mesh_levels_to_target(
                                    shape.positions, shape.mesh.indices,
                                    LodLevelTarget{group.lod_target->level1, group.lod_target->level2})
                              : reduce_mesh_levels(shape.positions, shape.mesh.indices);
      if (!pack_levels_into_mesh(levels, shape.mesh)) {
        return "the STAT mesh cannot carry LOD levels: " + group.model_path;
      }
    } catch (const std::exception& error) {
      return std::string("the STAT mesh cannot carry LOD levels: ") + error.what();
    }
  }
  return std::nullopt;
}

std::optional<std::string> order_by_material(PrepResult& out,
                                             const std::map<std::string, std::string, std::less<>>& materialByModel) {
  std::map<std::string, std::size_t, std::less<>> indexByPath;
  for (std::size_t index = 0; index < out.plan.groups.size(); ++index) {
    indexByPath[out.plan.groups[index].model_path] = index;
  }
  auto ordered = order_plan_by_material(out.plan, materialByModel);
  out.plan = std::move(ordered.plan);
  out.materials = std::move(ordered.materials);
  std::vector<PrepModel> reordered;
  reordered.reserve(out.plan.groups.size());
  for (const auto& group : out.plan.groups) {
    const auto found = indexByPath.find(group.model_path);
    if (found == indexByPath.end()) return "the material order lost a planned STAT mesh";
    reordered.push_back(std::move(out.models[found->second]));
  }
  out.models = std::move(reordered);
  return std::nullopt;
}

}  // namespace

std::expected<PrepResult, std::string> prepare_models(const std::filesystem::path& data_directory,
                                             PrecombinePlan plan,
                                             const ReadModelBytes& read_model,
                                             std::span<const std::byte> existing_csg) {
  PrepResult out;
  out.plan = std::move(plan);
  std::map<std::string, std::string, std::less<>> materialByModel;
  out.models.reserve(out.plan.groups.size());
  std::set<std::string, std::less<>> refused;
  std::set<std::string, std::less<>> planned;
  for (const auto& group : out.plan.groups) {
    if (!planned.insert(group.model_path).second) {
      return std::unexpected("the plan has more than one group for the STAT mesh " + group.model_path);
    }
  }
  for (const auto& group : out.plan.groups) {
    const std::filesystem::path relative(group.model_path);
    const auto path = relative.is_absolute() ? relative : data_directory / relative;
    const auto bytes = read_model_file(data_directory, group.model_path, read_model);
    if (bytes.empty()) {
      return std::unexpected("STAT mesh is missing under the Data folder: " + group.model_path);
    }
    auto model = loadModel(bytes, path, group.model_path);
    if (!model) return std::unexpected(model.error());
    if (model->rotated_node) {
      out.plan.skipped.rotated_node += group.instances.size();
      refused.insert(group.model_path);
      continue;
    }
    if (auto failed = reduce_shapes(*model, group)) return std::unexpected(std::move(*failed));
    materialByModel[group.model_path] = model->material;
    out.models.push_back(std::move(*model));
  }

  std::erase_if(out.plan.groups, [&](const auto& group) { return refused.contains(group.model_path); });
  if (out.plan.groups.empty()) return out;

  if (auto failed = order_by_material(out, materialByModel)) return std::unexpected(std::move(*failed));

  std::vector<CsgMeshObject> meshes;
  out.csg_row_start.reserve(out.models.size());
  for (const auto& model : out.models) {
    out.csg_row_start.push_back(meshes.size());
    for (const auto& shape : model.shapes) {
      if (shape.mesh.vertex_count == 0 || shape.mesh.vertices.empty() || shape.mesh.vertex_bytes() == 0) {
        return std::unexpected(std::format(
            "the STAT mesh has no usable vertex buffer (desc 0x{:x}, stride {}, {} vertices): {}",
            shape.mesh.vertex_desc, shape.mesh.vertex_bytes(), shape.mesh.vertex_count, fo4::io::utf8(model.path)));
      }
      meshes.push_back(shape.mesh);
    }
  }
  try {
    out.csg = build_csg(meshes, existing_csg);
  } catch (const std::exception& error) {
    return std::unexpected(std::string("the patch geometry container could not be written: ") + error.what());
  }
  if (out.csg.rows.size() != meshes.size()) {
    return std::unexpected("the geometry container lost a planned mesh");
  }
  return out;
}

}  // namespace fo4::previs
