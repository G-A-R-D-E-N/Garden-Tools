#pragma once

#include "fo4/vehicle/vehicle_export.hpp"
#include "fo4/vehicle_mesh/cut.hpp"

#include <string>
#include <vector>

namespace fo4::vehicle {

// Invariant: the region object of the cut plan contract in c_api_nif_mesh.h; throws std::invalid_argument otherwise.
vehicle_mesh::Region region_of(const Json& region);

// Invariant: one cut part per project part, in order. A part without a region takes its selection's middles, and a lens without either takes the lamps.
vehicle_mesh::CutPlan cut_plan(const Project& project);

// Invariant: fills only the empty fields of each part from the triangles it took, then names the unnamed parts.
void fit_parts(Project& project, const vehicle_mesh::CutResult& cut, std::vector<std::string>& warnings);

struct CutModel {
  std::vector<std::byte> bytes;
  std::vector<ShapeAssignment> assignments;
  std::vector<std::string> warnings;
};

// Requires cut to be cut_mesh of input, and input to be bake_mesh of source.
// Invariant: an untouched shape keeps its bytes; a split or trimmed one becomes a plain tri-shape, in several when its vertices pass 65535.
CutModel write_cut(const nif::NifFile& source, const vehicle_mesh::Mesh& input, const vehicle_mesh::CutResult& cut);

VehicleModel export_marked_nif(const nif::NifFile& source, const Project& project);
nif::FbxResult export_marked_fbx(const nif::NifFile& source, const Project& project);

}
