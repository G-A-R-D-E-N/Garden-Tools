#include "fo4/previs/patch_io.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/previs/patch_prep.hpp"
#include "fo4/previs/uvd.hpp"

#include <algorithm>
#include <array>
#include <exception>
#include <format>

namespace fo4::previs {
namespace {

constexpr std::uint32_t k_combined_id_prefix = 0xFD000000u;
constexpr std::size_t k_combined_id_mask = 0x00FFFFFFu;

}  // namespace

std::vector<nif::PhysicsMeshInput> placed_physics_meshes(const PrecombinePlan& plan,
                                                              const std::vector<PrepModel>& models,
                                                              std::size_t& triangles,
                                                              std::vector<std::array<float, 9>>& occluders) {
  std::vector<nif::PhysicsMeshInput> meshes;
  triangles = 0;
  occluders.clear();
  if (models.size() != plan.groups.size()) return meshes;
  for (std::size_t i = 0; i < plan.groups.size(); ++i) {
    for (const auto& shape : models[i].shapes) {
      if (shape.positions.empty() || shape.mesh.indices.empty()) continue;
      for (const auto& instance : plan.groups[i].instances) {
        const auto xform = placement_transform_from_euler(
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

nif::PhysicsMeshInput placed_physics_mesh(const PrepShape& shape,
                                                   const OcPlacementTransform& xform) {
  nif::PhysicsMeshInput physics;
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

std::expected<TomeBuild, std::string> build_tome(TomeRequest tome_request) {
  const auto& bodies = tome_request.bodies;
  TomeBuild build;
  auto& result = build.result;
  if (tome_request.copy_vanilla) {
    auto source = std::move(tome_request.vanilla_tome_bytes);
    if (source.empty()) source = read_patch_file(tome_request.vanilla_tome);
    if (source.empty()) {
      return std::unexpected("copy_vanilla_tome: no vanilla tome at " + fo4::io::utf8(tome_request.vanilla_tome));
    }
    if (const auto issues = validate_uvd(source); !issues.empty()) {
      return std::unexpected("copy_vanilla_tome: source tome failed validation: " + issues.front());
    }
    result.bytes = source.size();
    result.copied_vanilla = true;
    build.bytes = std::move(source);
    return build;
  }
  if (bodies.size() > k_combined_id_mask) return std::unexpected("too many cell bodies for a tome: " + std::to_string(bodies.size()));
  UvdBuildInput input;
  for (std::size_t index = 0; index < bodies.size(); ++index) {
    const auto box = uvd_positions_box(bodies[index].positions);
    if (!box.has_value()) {
      result.warnings.push_back(std::format("tome: body {} has no finite positions and is left out of the tome", index));
      continue;
    }
    input.objects.push_back(UvdBuildObject{
        .box = *box, .id = k_combined_id_prefix | static_cast<std::uint32_t>(index)});
  }
  input.occluders = tome_request.occluders;
  if (tome_request.cell_xy.has_value() && !input.objects.empty()) {
    const auto& xy = *tome_request.cell_xy;
    std::array<float, 6> cell{xy[0], xy[1], input.objects.front().box[2], xy[2], xy[3], input.objects.front().box[5]};
    for (const auto& object : input.objects) {
      cell[2] = std::min(cell[2], object.box[2]);
      cell[5] = std::max(cell[5], object.box[5]);
    }
    input.cell_box = cell;
  }
  auto visible = uvd_cull_occluded(input);
  result.culled = input.objects.size() - visible.size();
  if (input.objects.empty() || visible.empty()) {
    result.warnings.push_back("tome: no body is left to list, so no tome was written for this run");
    return build;
  }
  input.objects = std::move(visible);
  input.occluders.clear();
  std::vector<std::byte> bytes;
  try {
    bytes = write_uvd_tome_tiled(input);
  } catch (const std::exception& error) {
    return std::unexpected(std::string("generated tome could not be built: ") + error.what());
  }
  if (const auto issues = validate_uvd_tome_tiled(bytes); !issues.empty()) {
    return std::unexpected("generated tome failed validation: " + issues.front());
  }
  result.bytes = bytes.size();
  result.objects = input.objects.size();
  build.bytes = std::move(bytes);
  return build;
}

}  // namespace fo4::previs
