#pragma once

#include "fo4/nif/nif.hpp"
#include "fo4/nif/nif_write.hpp"

#include <array>
#include <cstddef>
#include <span>
#include <string>
#include <vector>

namespace fo4::nif {

enum class FbxUpAxis { file, y, z };

struct FbxImportOptions {
  ImportOptions nif;
  FbxUpAxis up_axis{FbxUpAxis::file};
  float yaw_degrees{0.0f};
  bool drop_to_ground{false};
};

struct FbxResult {
  std::vector<std::byte> bytes;
  std::vector<std::string> warnings;
};

// Requires binary FBX 7.1 or later; the result is NIF bytes.
FbxResult import_fbx(std::span<const std::byte> fbx, const FbxImportOptions& options);
struct FbxBone {
  std::string name;
  std::string parent;
  std::array<float, 3> position{};
  float yaw_degrees{0.0f};
  float scale{1.0f};
};

struct FbxExportOptions {
  std::vector<std::string> bone_nodes;
  std::vector<FbxBone> added_bones;
};

// The result is binary FBX 7.4 in NIF units, Z up and +Y forward.
FbxResult export_fbx(const NifFile& nif, const FbxExportOptions& options = {});

}
