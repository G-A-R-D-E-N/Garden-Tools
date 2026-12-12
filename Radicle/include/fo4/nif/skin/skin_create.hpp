#pragma once

#include "fo4/nif/nif.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fo4::nif {

std::vector<std::byte> create_skin(const NifFile& nif, std::uint32_t shape, std::int32_t skeleton_root,
                                   const std::vector<Bone>& bones);

struct DismemberPartition {
  std::uint16_t flags{0};
  std::uint16_t body_part{0};
};

struct DismemberSkin {
  std::int32_t skeleton_root{-1};
  std::int32_t skin_partition_ref{-1};
  std::int32_t bonedata_ref{-1};
  std::vector<std::int32_t> bone_refs;
  std::vector<std::string> bone_names;
  std::vector<DismemberPartition> partitions;
};

DismemberSkin read_dismember_skin(const NifFile& nif, std::uint32_t instance_block);

std::vector<std::byte> attach_partitions(const NifFile& nif, std::uint32_t shape,
                                         const std::vector<DismemberPartition>& partitions);

std::vector<std::byte> adopt_donor_bones(const NifFile& nif, std::uint32_t target_shape, std::uint32_t donor_shape,
                                         std::uint32_t* adopted = nullptr);

struct PaintDab {
  std::array<float, 3> center{0.0f, 0.0f, 0.0f};
  float radius{1.0f};
  std::uint32_t bone{0};
  float weight{1.0f};
  float strength{1.0f};
  bool add{false};
};

std::vector<std::byte> paint_dab(const NifFile& nif, std::uint32_t shape, const PaintDab& dab,
                                 std::uint32_t* changed = nullptr);

}
