#pragma once

#include "fo4/nif/fbx.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/vehicle/vehicle_model.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fo4::vehicle {

inline constexpr std::int32_t k_body_triangle = -1;
inline constexpr std::int32_t k_deleted_triangle = -2;

struct ShapeAssignment {
  std::uint32_t shape{0};
  std::vector<std::int32_t> triangles;
};

struct VehicleModel {
  std::vector<std::byte> bytes;
  Project project;
  std::vector<std::string> nodes;
  std::vector<std::string> warnings;
};

nif::FbxResult export_vehicle_fbx(const nif::NifFile& source, const Project& project,
                                  std::span<const ShapeAssignment> assignments);

VehicleModel export_vehicle_nif(const nif::NifFile& source, const Project& project,
                                std::span<const ShapeAssignment> assignments);

}
