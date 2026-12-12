#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace fo4::nif {

struct SclpBone;

struct FitBone {
  std::string name;
  std::array<float, 3> reference{0.0f, 0.0f, 0.0f};
  std::array<float, 3> fitted{0.0f, 0.0f, 0.0f};
};

struct FitScales {
  std::vector<SclpBone> bones;
  std::vector<std::string> skipped;
};

FitScales fit_sclp_scales(const std::vector<FitBone>& bones, float epsilon = 1e-6f);

}
