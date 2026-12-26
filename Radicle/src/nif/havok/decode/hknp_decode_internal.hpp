#pragma once

#include "fo4/nif/havok/hknp_packfile.hpp"
#include "../hknp_shared.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

namespace fo4::nif::hknp_detail {

inline constexpr int k_shape_unvisited = -2;
inline constexpr int k_shape_in_progress = -3;
inline constexpr int k_shape_unsupported = -1;

struct ArrayRef {
  std::size_t offset{0};
  std::uint32_t count{0};
};

struct DecodeContext {
  const HknpPackfile& pack;
  HknpSystem& sys;
  std::vector<int> shape_of_object;
  int depth{0};
};

std::uint8_t u8_at(const HknpPackObject& object, std::size_t offset);
std::uint16_t u16_at(const HknpPackObject& object, std::size_t offset);
std::uint32_t u32_at(const HknpPackObject& object, std::size_t offset);
float f32_at(const HknpPackObject& object, std::size_t offset);
HknpVec3 vec3_at(const HknpPackObject& object, std::size_t offset);
HknpVec4 vec4_at(const HknpPackObject& object, std::size_t offset);
HknpVec3 packed_vec3_at(const HknpPackObject& object, std::size_t offset);

std::optional<std::size_t> local_target(const HknpPackObject& object, std::size_t source);
std::optional<std::size_t> global_target(const HknpPackfile& pack, const HknpPackObject& object, std::size_t source);
std::optional<ArrayRef> array_at(const HknpPackObject& object, std::size_t field);
ArrayRef rel_array_at(const HknpPackObject& object, std::size_t field);

int decode_shape(DecodeContext& ctx, std::size_t object);
int decode_compressed_mesh(DecodeContext& ctx, std::size_t object);
void decode_constraints(const HknpPackfile& pack, const HknpPackObject& root, HknpSystem& sys);

}
