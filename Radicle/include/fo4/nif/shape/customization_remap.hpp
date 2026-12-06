#pragma once

#include "fo4/nif/nif.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::nif {

inline constexpr std::string_view k_customization_remap_name = "CustomizationRemapData";
inline constexpr std::string_view k_customization_remap_new_bones_name = "CustomizationRemapNewBonesData";
inline constexpr std::size_t k_remap_record_bytes = 12;
inline constexpr std::size_t k_remap_new_bone_bytes = 208;
inline constexpr std::size_t k_remap_new_bone_name_bytes = 16;
inline constexpr std::size_t k_remap_new_bone_matrix_at = 0x90;

struct RemapRecord {
  std::array<float, 4> weight{};
  std::array<std::uint8_t, 4> bone{};
};

struct RemapNewBone {
  std::array<std::byte, k_remap_new_bone_bytes> raw{};
};

struct CustomizationRemap {
  std::int32_t remap_block{-1};
  std::int32_t new_bones_block{-1};
  std::vector<RemapRecord> records;
  std::vector<RemapNewBone> new_bones;
};

std::string remap_new_bone_name(const RemapNewBone& bone);
std::array<float, 16> remap_new_bone_matrix(const RemapNewBone& bone);
void set_remap_new_bone_matrix(RemapNewBone& bone, const std::array<float, 16>& matrix);

CustomizationRemap read_customization_remap(const NifFile& nif, std::uint32_t shape);

std::vector<std::byte> write_customization_remap(const NifFile& nif, std::uint32_t shape,
                                                 const CustomizationRemap& remap);

std::vector<std::byte> create_customization_remap(const NifFile& nif, std::uint32_t shape,
                                                  const CustomizationRemap& remap);

std::vector<std::string> validate_customization_remap(const CustomizationRemap& remap, std::size_t skin_bone_count,
                                                      std::size_t vertex_count);

std::vector<RemapRecord> reindex_remap_records(std::span<const RemapRecord> records,
                                               std::span<const std::int32_t> source_of_vertex);

}
