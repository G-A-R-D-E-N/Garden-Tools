#include "RadiclePluginPrevisPrep.hpp"

#include <fo4/nif/nif.hpp>
#include <fo4/nif/shape/shape_mesh.hpp>
#include <fo4/previs/csg.hpp>
#include <fo4/previs/uvd.hpp>
#include <fo4/previs/uvd_tile_build.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <expected>
#include <format>
#include <fstream>
#include <system_error>
#include <map>
#include <set>
#include <string>
#include <utility>
#include <vector>

#include "RadiclePluginPrevisIo.hpp"

namespace fo4ide::plugin::previs_prep {
namespace {

constexpr std::uint32_t k_combined_id_prefix = 0xFD000000u;
constexpr std::size_t k_combined_id_mask = 0x00FFFFFFu;

void measureSphere(ModelShape& shape) {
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

std::expected<Model, std::string> loadModel(const std::vector<std::byte>& bytes, const std::filesystem::path& path, const std::string& modelPath) {
  if (bytes.empty()) return std::unexpected("STAT mesh could not be read: " + modelPath);
  Model model;
  model.path = path;
  model.nif_bytes = bytes;
  std::string material;
  try {
    const auto nif = fo4::nif::read_nif(bytes);
    for (std::size_t block = 0; block < nif.blocks().size(); ++block) {
      const auto shapeMesh = fo4::nif::read_shape_mesh(nif, static_cast<std::uint32_t>(block));
      if (!shapeMesh.has_value()) continue;
      const auto frame = fo4::nif::shape_to_global(nif, static_cast<std::uint32_t>(block));
      if (!fo4::previs::csg_frame_is_unrotated(frame)) {
        model.rotated_node = true;
        return model;
      }
      ModelShape shape;
      shape.mesh = fo4::previs::csg_mesh_from_shape(*shapeMesh, frame);
      shape.positions = fo4::previs::csg_mesh_positions(shape.mesh);
      measureSphere(shape);
      model.shapes.push_back(std::move(shape));
    }
    if (model.shapes.empty()) {
      return std::unexpected("STAT mesh carries no vertex data to combine: " + modelPath);
    }
    for (const auto& shape : fo4::nif::read_shapes(nif)) {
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

std::vector<fo4::nif::PhysicsMeshInput> placed_physics_meshes(const fo4::previs::PrecombinePlan& plan,
                                                              const std::vector<Model>& models,
                                                              std::size_t& triangles,
                                                              std::vector<std::array<float, 9>>& occluders) {
  std::vector<fo4::nif::PhysicsMeshInput> meshes;
  triangles = 0;
  occluders.clear();
  if (models.size() != plan.groups.size()) return meshes;
  for (std::size_t i = 0; i < plan.groups.size(); ++i) {
    for (const auto& shape : models[i].shapes) {
      if (shape.positions.empty() || shape.mesh.indices.empty()) continue;
      for (const auto& instance : plan.groups[i].instances) {
        const auto xform = fo4::previs::placement_transform_from_euler(
            instance.transform.x, instance.transform.y, instance.transform.z, instance.transform.rx,
            instance.transform.ry, instance.transform.rz, instance.scale);
        auto mesh = placed_physics_mesh(shape, xform);
        triangles += mesh.indices.size() / 3u;
        if (instance.occludes) {
          const std::size_t vertex_count = mesh.positions.size() / 3u;
          for (std::size_t corner = 0; corner + 2 < mesh.indices.size(); corner += 3) {
            std::array<float, 9> triangle{};
            bool usable = true;
            for (std::size_t k = 0; k < 3 && usable; ++k) {
              const std::size_t vertex = static_cast<std::size_t>(mesh.indices[corner + k]);
              if (vertex >= vertex_count) {
                usable = false;
                break;
              }
              for (std::size_t axis = 0; axis < 3; ++axis) {
                triangle[3 * k + axis] = mesh.positions[3 * vertex + axis];
              }
            }
            if (usable) occluders.push_back(triangle);
          }
        }
        meshes.push_back(std::move(mesh));
      }
    }
  }
  return meshes;
}

namespace {

bool pack_levels_into_mesh(const fo4::previs::LodLevels& levels, fo4::previs::CsgMeshObject& mesh) {
  const auto packed = fo4::previs::pack_lod_levels(levels, mesh.vertices, mesh.vertex_bytes());
  if (!packed.has_value()) return false;
  mesh.indices = packed->indices;
  mesh.higher_lod_indices = packed->higher_lod_indices;
  mesh.vertices = packed->vertices;
  mesh.vertex_count = packed->vertex_count;
  mesh.level_vertex_count = packed->level_vertex_count;
  return true;
}

}

std::vector<std::byte> read_model_file(const std::filesystem::path& data_directory,
                                       const std::string& model_path,
                                       const ReadModelBytes& read_model) {
  const std::filesystem::path relative(model_path);
  const auto path = relative.is_absolute() ? relative : data_directory / relative;
  std::error_code error;
  const auto meshes_path = data_directory / "Meshes" / relative;
  if (std::filesystem::is_regular_file(path, error)) return readBinaryFile(path);
  if (!relative.is_absolute() && std::filesystem::is_regular_file(meshes_path, error)) {
    return readBinaryFile(meshes_path);
  }
  if (!read_model) return {};
  const auto asset_path = relative.is_absolute() ? model_path : (std::filesystem::path{"Meshes"} / relative).string();
  return read_model(asset_path);
}

std::expected<Prepared, std::string> prepare(const std::filesystem::path& data_directory,
                                             fo4::previs::PrecombinePlan plan,
                                             const ReadModelBytes& read_model,
                                             std::span<const std::byte> existing_csg) {
  Prepared out;
  out.plan = std::move(plan);
  std::map<std::string, std::string, std::less<>> materialByModel;
  out.models.reserve(out.plan.groups.size());
  std::set<std::string, std::less<>> refused;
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
    for (auto& shape : model->shapes) {
      if (shape.positions.empty() || shape.mesh.indices.empty()) continue;
      try {
        const auto levels = group.lod_target.has_value()
                                ? fo4::previs::reduce_mesh_levels_to_target(
                                      shape.positions, shape.mesh.indices,
                                      fo4::previs::LodLevelTarget{group.lod_target->level1, group.lod_target->level2})
                                : fo4::previs::reduce_mesh_levels(shape.positions, shape.mesh.indices);
        if (!pack_levels_into_mesh(levels, shape.mesh)) {
          return std::unexpected("the STAT mesh cannot carry LOD levels: " + group.model_path);
        }
      } catch (const std::exception& error) {
        return std::unexpected(std::string("the STAT mesh cannot carry LOD levels: ") + error.what());
      }
    }
    materialByModel[group.model_path] = model->material;
    out.models.push_back(std::move(*model));
  }

  std::erase_if(out.plan.groups, [&](const auto& group) { return refused.contains(group.model_path); });
  if (out.plan.groups.empty()) return out;

  std::map<std::string, std::size_t, std::less<>> indexByPath;
  for (std::size_t index = 0; index < out.plan.groups.size(); ++index) {
    indexByPath[out.plan.groups[index].model_path] = index;
  }
  auto ordered = fo4::previs::order_plan_by_material(out.plan, materialByModel);
  out.plan = std::move(ordered.plan);
  out.materials = std::move(ordered.materials);
  std::vector<Model> reordered;
  reordered.reserve(out.plan.groups.size());
  for (const auto& group : out.plan.groups) {
    const auto found = indexByPath.find(group.model_path);
    if (found == indexByPath.end()) return std::unexpected("the material order lost a planned STAT mesh");
    reordered.push_back(std::move(out.models[found->second]));
  }
  out.models = std::move(reordered);

  std::vector<fo4::previs::CsgMeshObject> meshes;
  out.csg_row_start.reserve(out.models.size());
  for (const auto& model : out.models) {
    out.csg_row_start.push_back(meshes.size());
    for (const auto& shape : model.shapes) {
      if (shape.mesh.vertex_count == 0 || shape.mesh.vertices.empty() || shape.mesh.vertex_bytes() == 0) {
        return std::unexpected(std::format(
            "the STAT mesh has no usable vertex buffer (desc 0x{:x}, stride {}, {} vertices): {}",
            shape.mesh.vertex_desc, shape.mesh.vertex_bytes(), shape.mesh.vertex_count, model.path.string()));
      }
      meshes.push_back(shape.mesh);
    }
  }
  try {
    out.csg = fo4::previs::build_csg(meshes, existing_csg);
  } catch (const std::exception& error) {
    return std::unexpected(std::string("the patch geometry container could not be written: ") + error.what());
  }
  if (out.csg.rows.size() != meshes.size()) {
    return std::unexpected("the geometry container lost a planned mesh");
  }
  return out;
}

fo4::nif::PhysicsMeshInput placed_physics_mesh(const ModelShape& shape,
                                                   const fo4::previs::OcPlacementTransform& xform) {
  fo4::nif::PhysicsMeshInput physics;
  physics.positions.resize(shape.positions.size());
  const auto vertices = shape.positions.size() / 3u;
  for (std::size_t v = 0; v < vertices; ++v) {
    const float local[3] = {shape.positions[3 * v], shape.positions[3 * v + 1], shape.positions[3 * v + 2]};
    for (std::size_t axis = 0; axis < 3; ++axis) {
      const float rotated = xform.rotation[3 * axis] * local[0] + xform.rotation[3 * axis + 1] * local[1] +
                            xform.rotation[3 * axis + 2] * local[2];
      physics.positions[3 * v + axis] = xform.translation[axis] + xform.scale * rotated;
    }
  }
  physics.indices = shape.mesh.indices;
  return physics;
}

std::expected<TomeBuild, std::string> build_tome(const TomeRequest& tome_request) {
  const auto& bodies = tome_request.bodies;
  TomeBuild build;
  auto& result = build.result;
  if (tome_request.copy_vanilla) {
    auto source = std::move(tome_request.vanilla_tome_bytes);
    if (source.empty()) source = readBinaryFile(tome_request.vanilla_tome);
    if (source.empty()) {
      return std::unexpected("copy_vanilla_tome: no vanilla tome at " + tome_request.vanilla_tome.string());
    }
    if (const auto issues = fo4::previs::validate_uvd(source); !issues.empty()) {
      return std::unexpected("copy_vanilla_tome: source tome failed validation: " + issues.front());
    }
    result.bytes = source.size();
    result.copied_vanilla = true;
    build.bytes = std::move(source);
    return build;
  }
  if (bodies.size() > k_combined_id_mask) return std::unexpected("too many cell bodies for a tome: " + std::to_string(bodies.size()));
  fo4::previs::UvdBuildInput input;
  for (std::size_t index = 0; index < bodies.size(); ++index) {
    const auto box = fo4::previs::uvd_positions_box(bodies[index].positions);
    if (!box.has_value()) {
      result.warnings.push_back(std::format("tome: body {} has no finite positions and is left out of the tome", index));
      continue;
    }
    input.objects.push_back(fo4::previs::UvdBuildObject{
        .box = *box, .id = k_combined_id_prefix | static_cast<std::uint32_t>(index)});
  }
  input.occluders = tome_request.occluders;
  auto visible = fo4::previs::uvd_cull_occluded(input);
  result.culled = input.objects.size() - visible.size();
  if (input.objects.empty() || visible.empty()) {
    result.warnings.push_back("tome: no body is left to list, so no tome was written for this run");
    return build;
  }
  if (tome_request.cell_xy.has_value()) {
    std::array<float, 6> cell{(*tome_request.cell_xy)[0], (*tome_request.cell_xy)[1], visible.front().box[2],
                              (*tome_request.cell_xy)[2], (*tome_request.cell_xy)[3], visible.front().box[5]};
    for (const auto& object : visible) {
      cell[2] = std::min(cell[2], object.box[2]);
      cell[5] = std::max(cell[5], object.box[5]);
    }
    input.cell_box = cell;
  }
  input.objects = std::move(visible);
  input.occluders.clear();
  std::vector<std::byte> bytes;
  try {
    bytes = fo4::previs::write_uvd_tome_tiled(input);
  } catch (const std::exception& error) {
    return std::unexpected(std::string("generated tome could not be built: ") + error.what());
  }
  if (const auto issues = fo4::previs::validate_uvd_tome_tiled(bytes); !issues.empty()) {
    return std::unexpected("generated tome failed validation: " + issues.front());
  }
  result.bytes = bytes.size();
  result.objects = input.objects.size();
  build.bytes = std::move(bytes);
  return build;
}

std::expected<TomeResult, std::string> write_tome(const TomeRequest& tome_request) {
  auto build = build_tome(tome_request);
  if (!build) return std::unexpected(std::move(build.error()));
  FileTransaction files;
  if (!build->bytes.empty()) {
    files.write(tome_request.path, std::move(build->bytes));
  } else if (!build->result.copied_vanilla) {
    files.remove(tome_request.path);
  }
  if (const auto failed = files.commit()) {
    return std::unexpected("could not write " + tome_request.path.string() + ": " + *failed);
  }
  return std::move(build->result);
}

}
