#pragma once

#include "fo4/nif/nif.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fo4::nif {

struct JoinRequest {
  std::vector<std::uint32_t> blocks;
};

struct JoinReport {
  std::uint32_t target{0};
  std::vector<std::uint32_t> removed;
  std::size_t vertices_before{0};
  std::size_t vertices_after{0};
  std::size_t triangles_before{0};
  std::size_t triangles_after{0};
};

std::vector<std::byte> join_shapes(const NifFile& nif, const JoinRequest& request, JoinReport* report = nullptr);

struct SeparateRequest {
  std::uint32_t block{0};
  std::vector<std::vector<std::uint32_t>> groups;
};

struct SeparateReport {
  std::vector<std::uint32_t> blocks;
};

std::vector<std::byte> separate_shape(const NifFile& nif, const SeparateRequest& request,
                                      SeparateReport* report = nullptr);

std::vector<std::byte> separate_by_bone(const NifFile& nif, std::uint32_t block, SeparateReport* report = nullptr);

}
