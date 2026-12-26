#pragma once

#include "retarget_math.hpp"

#include <span>

namespace fo4::hkx::retargeting {

struct Limb {
  std::size_t root{0};
  std::size_t middle{0};
  std::size_t end{0};
};

struct Grip {
  Limb arm;
  std::size_t anchor{0};
  std::optional<float> hold_within;
  std::optional<float> release_beyond;
};

struct LimbPlan {
  std::vector<Limb> feet;
  std::vector<Grip> grips;
  // Target leg length over source leg length, measured in the base poses.
  float leg_scale{1.0f};
  // Invariant: one flag per target bone, set for every bone above a leg.
  std::vector<char> above_legs;

  bool empty() const { return feet.empty() && grips.empty(); }
};

struct LimbFrame {
  std::span<const HkxQsTransform> source_pose;
  std::span<const HkxQsTransform> source_base;
  std::span<const HkxQsTransform> target_base;
};

HkxRetargetStatus plan_limbs(const HkxSkeleton& source, const HkxSkeleton& target, const HkxRetargetOptions& options,
                             const HkxRetargetMap& map, std::span<const HkxQsTransform> source_base,
                             std::span<const HkxQsTransform> target_base, LimbPlan& out, std::string& message);

// Moves the limb's end to `goal` by turning only its root and middle bones; the end keeps its model-space turn.
// Returns false when the goal is out of reach. `bend_hints` are model-space directions for a limb that is straight.
bool reach(const HkxSkeleton& skeleton, std::vector<HkxQsTransform>& local, const Limb& limb, const Vec& goal,
           std::span<const Vec> bend_hints);

// Pins the feet, then the gripping hands, and returns how many goals were out of reach.
std::size_t apply_limbs(const LimbPlan& plan, const HkxSkeleton& source, const HkxSkeleton& target, const HkxRetargetMap& map,
                        const LimbFrame& frame, std::vector<HkxQsTransform>& target_local);

}  // namespace fo4::hkx::retargeting
