#pragma once

#include <fo4/nif/collision/physics_nif.hpp>
#include <fo4/previs/bake_oc.hpp>
#include <fo4/previs/csg.hpp>
#include <fo4/previs/precombine_plan.hpp>

#include <array>
#include <cstddef>
#include <expected>
#include <filesystem>
#include <functional>
#include <optional>
#include <span>
#include <string>
#include <vector>

namespace fo4ide::plugin::previs_prep {

struct ModelShape {
  fo4::previs::CsgMeshObject mesh;
  std::vector<float> positions;
  float local_center[3]{};
  float local_radius{0.0f};
};

// Invariant: one shape per renderable NIF shape in block order, so shapes.front() is the shape a first-shape read gave.
struct Model {
  std::filesystem::path path;
  std::vector<std::byte> nif_bytes;
  std::string material;
  std::vector<ModelShape> shapes;
  // Constraint: set means the model cannot be baked and shapes is incomplete.
  bool rotated_node{false};
};

struct Prepared {
  fo4::previs::PrecombinePlan plan;
  std::vector<std::string> materials;
  std::vector<Model> models;
  // Invariant: model i owns csg.rows[csg_row_start[i]] through the row before csg_row_start[i] + models[i].shapes.size().
  std::vector<std::size_t> csg_row_start;
  fo4::previs::CsgBuilt csg;
};

fo4::nif::PhysicsMeshInput placed_physics_mesh(const ModelShape& shape, const fo4::previs::OcPlacementTransform& xform);

std::vector<fo4::nif::PhysicsMeshInput> placed_physics_meshes(const fo4::previs::PrecombinePlan& plan,
                                                              const std::vector<Model>& models,
                                                              std::size_t& triangles,
                                                              std::vector<std::array<float, 9>>& occluders);

struct TomeResult {
  std::size_t bytes{0};
  std::size_t objects{0};
  std::size_t culled{0};
  bool copied_vanilla{false};
  std::vector<std::string> warnings;
};

struct TomeRequest {
  std::filesystem::path path;
  std::vector<fo4::nif::PhysicsMeshInput> bodies;
  std::vector<std::array<float, 9>> occluders;
  bool copy_vanilla{false};
  std::filesystem::path vanilla_tome;
  std::vector<std::byte> vanilla_tome_bytes;
  std::optional<std::array<float, 4>> cell_xy;
};

struct TomeBuild {
  TomeResult result;
  std::vector<std::byte> bytes;
};

std::expected<TomeBuild, std::string> build_tome(const TomeRequest& request);

std::expected<TomeResult, std::string> write_tome(const TomeRequest& request);

using ReadModelBytes = std::function<std::vector<std::byte>(const std::string& model_path)>;

// Constraint: an empty result means the model was not found; prepare and the exterior grouping must read the same bytes.
std::vector<std::byte> read_model_file(const std::filesystem::path& data_directory,
                                       const std::string& model_path,
                                       const ReadModelBytes& read_model = {});

std::expected<Prepared, std::string> prepare(const std::filesystem::path& data_directory,
                                             fo4::previs::PrecombinePlan plan,
                                             const ReadModelBytes& read_model = {},
                                             std::span<const std::byte> existing_csg = {});

}
