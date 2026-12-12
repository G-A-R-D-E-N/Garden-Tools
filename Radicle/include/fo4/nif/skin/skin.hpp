#pragma once

#include "fo4/nif/nif.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::nif {

inline constexpr std::size_t k_max_influences_per_vertex = 4;

struct Influence {
  std::int32_t bone{0};
  float weight{0.0f};
};

std::vector<Influence> influences_of(const Shape& shape, std::uint32_t vertex);

struct BoneInfluence {
  std::int32_t bone{-1};
  std::string name;
  std::vector<std::uint32_t> vertices;
  float weight{0.0f};
  std::array<float, 3> min{};
  std::array<float, 3> max{};
  bool any() const noexcept { return !vertices.empty(); }
};

BoneInfluence influenced_by(const Shape& shape, std::int32_t bone, float minimum = 0.01f);

struct SkeletonPairs {
  std::vector<std::int32_t> partner;
  std::vector<std::string> ambiguous;
  std::vector<std::string> unconfirmed;
  std::size_t pairs{0};
};

SkeletonPairs skeleton_pairs(std::span<const std::string> names);

enum class SkinEditKind : std::uint8_t { set_influences, copy_bone, mirror_weights };

std::optional<SkinEditKind> parse_skin_edit_kind(std::string_view name) noexcept;
const char* skin_edit_kind_name(SkinEditKind kind) noexcept;

struct SkinEditRequest {
  SkinEditKind kind{SkinEditKind::set_influences};
  std::uint32_t block{0};
  std::uint32_t vertex{0};
  std::vector<Influence> influences;
  std::int32_t from_bone{-1};
  std::int32_t to_bone{-1};
  bool keep_source{false};
  std::uint8_t lane{0};
  bool from_positive_side{true};
  float vertex_tolerance{0.05f};
  float bone_tolerance{0.0f};
};

struct SkinEditReport {
  std::uint32_t block{0};
  std::size_t vertices_changed{0};
  float max_weight_change{0.0f};
  std::size_t mirrored{0};
  std::size_t no_partner_vertex{0};
  std::size_t ambiguous_vertex{0};
  std::size_t no_partner_bone{0};
  std::size_t unconfirmed_bone{0};
  float worst{0.0f};
  std::vector<std::string> skipped;
};

std::vector<std::byte> apply_skin_edit(const NifFile& nif, const SkinEditRequest& request,
                                       SkinEditReport* report = nullptr);

}
