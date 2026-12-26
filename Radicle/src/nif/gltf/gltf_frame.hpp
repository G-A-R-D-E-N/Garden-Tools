#pragma once

#include "fo4/nif/nif.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <string>

namespace fo4::nif::gltf_detail {

using Vec3 = std::array<float, 3>;
using Matrix = std::array<double, 16>;

Matrix multiply(const Matrix& a, const Matrix& b);
Vec3 apply(const Matrix& m, const Vec3& p);
Matrix node_matrix(const nlohmann::json& node);

struct Frame {
  bool nif_units{false};

  Matrix conjugate(const Matrix& m) const;
  Vec3 point(const Vec3& p) const;
  Vec3 direction(const Vec3& d) const;
  Transform transform(const Matrix& m, const std::string& what) const;
};

}
