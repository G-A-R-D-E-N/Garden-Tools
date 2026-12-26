#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/nif/nif.hpp"
#include "fo4/nif/shader.hpp"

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

namespace fo4::nif {

enum class SkinBoneMatch : std::uint8_t { exact, node_chain, skin_parent, unmatched };

const char* skin_bone_match_name(SkinBoneMatch match) noexcept;

struct SkinBoneBinding {
  std::string name;
  SkinBoneMatch match{SkinBoneMatch::unmatched};
  std::int32_t skeleton_bone{-1};
  std::string via;
  std::string source;
  bool ambiguous{false};
  std::size_t weighted_vertices{0};
};

struct SkinBindingReport {
  std::uint32_t block{0};
  std::string name;
  std::vector<SkinBoneBinding> bones;
  std::size_t exact{0};
  std::size_t node_chain{0};
  std::size_t skin_parent{0};
  std::size_t unmatched{0};
  std::size_t ambiguous{0};
  std::size_t vertices{0};
  std::size_t fully_bound_vertices{0};
  std::string warning;
  bool complete() const noexcept { return !bones.empty() && unmatched == 0 && skin_parent == 0; }
};

struct SkinNodeSource {
  const NifFile* nif{nullptr};
  std::string label;
};

SkinBindingReport bind_skin_to_skeleton(const Shape& shape, std::span<const std::string> skeleton_bones,
                                        std::span<const SkinNodeSource> node_sources = {});

enum class SkinShapesStatus : std::uint8_t { ok, invalid_block, not_a_shape, refused, parse_error, no_skinned_shape };

const char* skin_shapes_status_name(SkinShapesStatus status) noexcept;

struct SkinShapeRefusal {
  std::uint32_t block{0};
  std::string name;
  std::string reason;
};

struct SkinShapesBinding {
  SkinShapesStatus status{SkinShapesStatus::ok};
  std::string message;
  std::vector<SkinBindingReport> shapes;
  std::vector<SkinShapeRefusal> refused;
  std::size_t unskinned{0};
};

SkinShapesBinding bind_skin_shapes(const NifFile& nif, std::optional<std::uint32_t> block,
                                   std::span<const std::string> skeleton_bones,
                                   std::span<const SkinNodeSource> node_sources = {});

}

namespace fo4::nif {

std::vector<VerifyCheck> skin_checks(const NifFile& nif, const std::vector<Shape>& shapes);

}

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

namespace fo4::nif {

enum class SkinFindingLevel : std::uint8_t { error, warning };

struct SkinFinding {
  SkinFindingLevel level{SkinFindingLevel::error};
  std::string where;
  std::string what;
};

struct SkinReport {
  std::uint32_t block{0};
  std::size_t bones{0};
  std::size_t bind_transforms{0};
  std::size_t used_bones{0};
  std::vector<SkinFinding> findings;
  bool ok() const noexcept;
  std::size_t errors() const noexcept;
  std::size_t warnings() const noexcept;
};

SkinReport validate_skin(const NifFile& nif, const Shape& shape);

}

namespace fo4::nif {

using Point = std::array<float, 3>;

struct VertexWeights {
  std::array<std::uint8_t, k_max_influences_per_vertex> bone{};
  std::array<float, k_max_influences_per_vertex> weight{};
};

enum class BrushMode : std::uint8_t { add, subtract, replace, smooth, blur, gradient, flood };
enum class BrushFalloff : std::uint8_t { smoothstep, linear, constant };

struct WeightBrush {
  BrushMode mode{BrushMode::add};
  BrushFalloff falloff{BrushFalloff::smoothstep};
  Point center{0.0f, 0.0f, 0.0f};
  float radius{1.0f};
  float strength{1.0f};
  std::uint32_t bone{0};
  float target{1.0f};
  // Invariant: gradient ramps from start at center to target at end; no other mode reads either field.
  Point end{0.0f, 0.0f, 0.0f};
  float start{0.0f};
};

struct WeightBrushReport {
  std::size_t in_reach{0};
  std::size_t changed{0};
  std::size_t skipped{0};
  float max_weight_change{0.0f};
};

VertexWeights pack_influences(std::span<const Influence> influences, std::span<const std::uint8_t> locked_bones = {});

WeightBrushReport apply_weight_brush(std::span<const Point> positions, std::span<const std::uint16_t> triangles,
                                     std::span<VertexWeights> vertices, const WeightBrush& brush,
                                     std::span<const std::uint8_t> locked_bones = {});

// Constraint: centers replace brush.center; masked vertex indices are never edited.
WeightBrushReport apply_weight_stroke(std::span<const Point> positions, std::span<const std::uint16_t> triangles,
                                      std::span<VertexWeights> vertices, const WeightBrush& brush,
                                      std::span<const Point> centers,
                                      std::span<const std::uint8_t> locked_bones = {},
                                      std::span<const std::uint32_t> masked_vertices = {});

// Constraint: centers are in the shape's own vertex space, not the skeleton space brush_shape_weights uses.
std::vector<std::byte> paint_shape_weights(const NifFile& nif, std::uint32_t shape, const WeightBrush& brush,
                                           std::span<const Point> centers,
                                           std::span<const std::uint8_t> locked_bones = {},
                                           std::span<const std::uint32_t> masked_vertices = {},
                                           WeightBrushReport* report = nullptr);

std::vector<VertexWeights> read_shape_weights(const NifFile& nif, std::uint32_t shape);

std::vector<std::byte> write_shape_weights(const NifFile& nif, std::uint32_t shape,
                                           std::span<const VertexWeights> weights);

std::vector<std::byte> brush_shape_weights(const NifFile& nif, std::uint32_t shape, const WeightBrush& brush,
                                           std::span<const std::uint8_t> locked_bones = {},
                                           WeightBrushReport* report = nullptr);

}

namespace fo4::nif {

struct SurfaceHit {
  std::int32_t triangle{-1};
  std::array<float, 3> bary{};
  Point point{};
  Point normal{};
  float distance{0.0f};
  float signed_distance{0.0f};
};

std::vector<SurfaceHit> project_onto_surface(std::span<const Point> targets, std::span<const Point> positions,
                                             std::span<const std::uint16_t> triangles, float max_distance = 0.0f);

enum class TransferMethod : std::uint8_t { nearest_vertex, barycentric };

struct WeightTransferOptions {
  TransferMethod method{TransferMethod::barycentric};
  float max_distance{0.0f};
};

struct WeightTransferReport {
  std::size_t transferred{0};
  std::size_t out_of_reach{0};
  std::size_t unmapped{0};
};

std::vector<std::int32_t> map_bones_by_name(std::span<const std::string> source, std::span<const std::string> target);

WeightTransferReport transfer_weights(std::span<const Point> targets, std::span<VertexWeights> target_weights,
                                      std::span<const Point> reference, std::span<const std::uint16_t> triangles,
                                      std::span<const VertexWeights> reference_weights,
                                      std::span<const std::int32_t> bone_map, const WeightTransferOptions& options);

enum class ConformMode : std::uint8_t { snap, push_out };

struct ConformOptions {
  ConformMode mode{ConformMode::push_out};
  float offset{0.0f};
  float max_distance{0.0f};
};

struct ConformReport {
  std::size_t moved{0};
  std::size_t out_of_reach{0};
  float max_move{0.0f};
};

ConformReport conform_to_surface(std::span<Point> positions, std::span<const Point> reference,
                                 std::span<const std::uint16_t> triangles, const ConformOptions& options);

std::vector<std::byte> transfer_shape_weights(const NifFile& nif, std::uint32_t source_shape,
                                              std::uint32_t target_shape, const WeightTransferOptions& options,
                                              WeightTransferReport* report = nullptr);

std::vector<std::byte> transfer_shape_weights(std::span<const std::byte> source_nif, std::uint32_t source_shape,
                                              std::span<const std::byte> target_nif, std::uint32_t target_shape,
                                              const WeightTransferOptions& options,
                                              WeightTransferReport* report = nullptr);

std::vector<std::byte> conform_shape_to_surface(const NifFile& nif, std::uint32_t target_shape,
                                                std::uint32_t reference_shape, const ConformOptions& options,
                                                ConformReport* report = nullptr);

std::vector<std::byte> conform_shape_to_surface(std::span<const std::byte> reference_nif,
                                                std::uint32_t reference_shape, std::span<const std::byte> target_nif,
                                                std::uint32_t target_shape, const ConformOptions& options,
                                                ConformReport* report = nullptr);

}
