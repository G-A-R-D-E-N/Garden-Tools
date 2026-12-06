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

struct Model {
  std::filesystem::path path;
  std::vector<std::byte> nif_bytes;
  std::string material;
  fo4::previs::CsgMeshObject mesh;
  std::vector<float> positions;
  float local_center[3]{};
  float local_radius{0.0f};
};

struct Prepared {
  fo4::previs::PrecombinePlan plan;
  std::vector<std::string> materials;
  std::vector<Model> models;
  fo4::previs::CsgBuilt csg;
};

fo4::nif::PhysicsMeshInput placed_physics_mesh(const Model& model, const fo4::previs::OcPlacementTransform& xform);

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

std::expected<Prepared, std::string> prepare(const std::filesystem::path& data_directory,
                                             fo4::previs::PrecombinePlan plan,
                                             const ReadModelBytes& read_model = {},
                                             std::span<const std::byte> existing_csg = {});

}
