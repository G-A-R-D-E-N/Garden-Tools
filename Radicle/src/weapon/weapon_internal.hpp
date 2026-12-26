#pragma once

#include "fo4/nif/nif.hpp"

#include <nlohmann/json_fwd.hpp>

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::weapon::detail {

using Vec3 = std::array<float, 3>;

constexpr std::size_t k_max_clip_frames = 240;
constexpr std::size_t k_default_clip_frames = 30;

// Invariant: rotation_degrees is pitch about X, roll about Y, yaw about Z, composed as Rz * Rx * Ry.
struct Offset {
  float translation[3]{};
  float rotation_degrees[3]{};
  float scale{1.0f};
};

nif::Transform offset_transform(const Offset& offset);
Offset transform_offset(const nif::Transform& transform);
nif::Transform compose(const nif::Transform& outer, const nif::Transform& inner);
nif::Transform inverse(const nif::Transform& transform);
nif::Transform quat_transform(float w, float x, float y, float z, const float translation[3], float scale);
std::array<float, 4> rotation_wxyz(const float r[9]);
Vec3 transform_point(const nif::Transform& transform, const Vec3& point);
std::array<float, 12> matrix(const nif::Transform& transform);

std::string lower(std::string_view text);

std::uint32_t root_block(const nif::NifFile& nif);
// Invariant: every block reachable as a child of the first root, parents before children, root excluded.
std::vector<std::uint32_t> scene_blocks(const nif::NifFile& nif);
std::string block_name(const nif::NifFile& nif, std::uint32_t block);
std::optional<std::uint32_t> find_node(const nif::NifFile& nif, std::string_view name);

struct PlacedPoint {
  std::uint32_t block{0};
  std::size_t index{0};
  std::string name;
  std::string parent;
  nif::Transform world;
};

std::vector<PlacedPoint> placed_points(const nif::NifFile& nif);

class Rig {
public:
  Rig() = default;
  Rig(std::span<const std::byte> skeleton, std::span<const std::byte> clip, std::span<const std::byte> base,
      std::vector<std::string>& warnings);

  bool loaded() const noexcept { return !names_.empty(); }
  bool animated() const noexcept { return animated_; }
  float duration() const noexcept { return duration_; }
  std::size_t frame_count() const noexcept { return frame_count_; }
  const std::vector<std::string>& bone_names() const noexcept { return names_; }
  std::optional<std::size_t> bone(std::string_view name) const;
  // Invariant: model-space bone transforms; time is ignored without a clip.
  std::vector<nif::Transform> pose(float time) const;

private:
  struct Data;
  std::vector<std::string> names_;
  std::map<std::string, std::size_t> index_;
  std::shared_ptr<const Data> data_;
  bool animated_{false};
  float duration_{0.0f};
  std::size_t frame_count_{0};
};

// Invariant: maps the weapon file's rest space to posed model space for anything hanging under block.
nif::Transform mover(const nif::NifFile& weapon, std::uint32_t block, const Rig& rig,
                     const std::vector<nif::Transform>& pose, const std::string& attach_bone, bool* own_bone);

// Invariant: positions are in posed model space, or the file's rest space without a loaded rig; moving reports a bone other than attach_bone.
std::vector<std::array<float, 3>> skinned_points(const nif::NifFile& nif, std::uint32_t block, const Rig& rig,
                                                 const std::vector<nif::Transform>& pose,
                                                 const std::string& attach_bone, bool* moving = nullptr);
// Constraint: before and after hold node world transforms by block; only BSSkin::BoneData is rewritten.
std::vector<std::byte> move_skins(const nif::NifFile& nif, const std::set<std::uint32_t>& shapes,
                                  const nif::Transform& change, const std::map<std::uint32_t, nif::Transform>& before,
                                  const std::map<std::uint32_t, nif::Transform>& after,
                                  std::vector<std::string>& warnings);

struct PartChoice {
  std::uint32_t block{0};
  std::string name;
  std::string node;
  std::string method;
  bool skinned{false};
};

struct Proposal {
  Offset offset;
  std::string translation_method;
  std::string rotation_method;
  std::string scale_method;
  std::vector<std::string> anchors;
};

Proposal propose_alignment(const nif::NifFile& weapon, const nif::NifFile& attachment, bool match_length);
std::vector<std::string> animated_node_names(const nif::NifFile& weapon);
std::vector<PartChoice> assign_parts(const nif::NifFile& weapon, const nif::NifFile& attachment,
                                     const std::map<std::uint32_t, std::string>& chosen);

std::vector<std::byte> move_attachment(const nif::NifFile& attachment, const Offset& offset, const std::string& target,
                                       std::vector<std::string>& warnings);
std::vector<std::byte> fit_weapon(const nif::NifFile& weapon, const nif::NifFile& attachment, const Offset& offset,
                                  const std::vector<PartChoice>& parts, bool copy_points,
                                  std::vector<std::string>& warnings);

struct ClipFrame {
  float time{0.0f};
  std::size_t body_vertices{0};
  float body_depth{0.0f};
  std::string body_part;
  std::size_t base_body_vertices{0};
  float base_body_depth{0.0f};
  std::size_t part_vertices{0};
  float part_depth{0.0f};
  std::string part_pair;
};

struct ClipRequest {
  std::string attach_bone;
  float tolerance{0.0f};
  std::size_t frames{k_default_clip_frames};
};

std::vector<ClipFrame> check_clipping(const nif::NifFile& weapon, const nif::NifFile& fitted, const nif::NifFile* body,
                                      const Rig& rig, const ClipRequest& request, std::vector<std::string>& warnings);

struct SheetInput {
  const nif::NifFile& base;
  const nif::NifFile& fitted;
  const nif::NifFile& attachment;
  nif::Transform change;
  std::string base_name;
  std::string new_name;
};

// Requires change to be the transform that placed attachment in fitted; throws std::invalid_argument when neither side has a shape.
std::vector<std::uint8_t> render_sheet(const SheetInput& input, nlohmann::json& report,
                                       std::vector<std::string>& warnings);

}  // namespace fo4::weapon::detail
