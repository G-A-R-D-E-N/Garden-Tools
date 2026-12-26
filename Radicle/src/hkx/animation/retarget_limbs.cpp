#include "retarget_limbs.hpp"

namespace fo4::hkx::retargeting {
namespace {

constexpr float kReachSlack = 1e-3f;
constexpr float kStraightShare = 1e-4f;

using Pose = std::vector<HkxQsTransform>;

Pose model_of(const HkxSkeleton& skeleton, std::span<const HkxQsTransform> local) {
  Pose out;
  if (model_space_pose(skeleton, local, out) != HkxStatus::Ok) out.assign(local.begin(), local.end());
  return out;
}

bool descends(const HkxSkeleton& skeleton, std::size_t bone, std::size_t ancestor) {
  for (std::int16_t at = skeleton.parent_indices[bone]; at >= 0; at = skeleton.parent_indices[static_cast<std::size_t>(at)]) {
    if (static_cast<std::size_t>(at) == ancestor) return true;
  }
  return false;
}

Quat shortest_turn(const Vec& from, const Vec& to) {
  const float along = dot(from, to);
  if (along < -0.999999f) {
    const auto axis = direction(cross(from, Vec{1.0f, 0.0f, 0.0f}), 1e-3f);
    const Vec side = axis ? *axis : *direction(cross(from, Vec{0.0f, 1.0f, 0.0f}));
    return {side[0], side[1], side[2], 0.0f};
  }
  const Vec axis = cross(from, to);
  return normalised({axis[0], axis[1], axis[2], 1.0f + along});
}

std::optional<Vec> across(const Vec& v, const Vec& along, float shortest) {
  return direction(subtract(v, scaled(along, dot(v, along))), shortest);
}

void set_model_turn(const HkxSkeleton& skeleton, const Pose& model, std::size_t bone, const Quat& turn, Pose& local) {
  const std::int16_t parent = skeleton.parent_indices[bone];
  local[bone].rotation = parent < 0 ? turn : product(conjugate(model[static_cast<std::size_t>(parent)].rotation), turn);
}

Vec bend_of(const Pose& model, const Limb& limb) {
  const Vec root = model[limb.root].translation;
  const Vec middle = subtract(model[limb.middle].translation, root);
  const auto along = direction(subtract(model[limb.end].translation, root));
  if (!along) return Vec{};
  return subtract(middle, scaled(*along, dot(middle, *along)));
}

std::optional<Limb> resolve(const HkxSkeleton& target, const HkxRetargetMap& map, const HkxLimb& limb, std::string& message) {
  const std::array<const std::string*, 3> names{&limb.root, &limb.middle, &limb.end};
  std::array<std::size_t, 3> bones{};
  for (std::size_t i = 0; i < names.size(); ++i) {
    const auto bone = bone_named(target, *names[i]);
    if (!bone) {
      message = "the target skeleton has no bone '" + *names[i] + "'";
      return std::nullopt;
    }
    if (map.source_of[*bone] < 0) {
      message = "limb bone '" + *names[i] + "' is not mapped to a source bone";
      return std::nullopt;
    }
    bones[i] = *bone;
  }
  if (!descends(target, bones[1], bones[0]) || !descends(target, bones[2], bones[1])) {
    message = "'" + limb.root + "', '" + limb.middle + "' and '" + limb.end + "' are not one chain, from the top down";
    return std::nullopt;
  }
  return Limb{bones[0], bones[1], bones[2]};
}

float chain_length(const Pose& model, std::size_t root, std::size_t middle, std::size_t end) {
  return length_of(subtract(model[middle].translation, model[root].translation)) +
         length_of(subtract(model[end].translation, model[middle].translation));
}

std::size_t from_of(const HkxRetargetMap& map, std::size_t bone) { return static_cast<std::size_t>(map.source_of[bone]); }

float hold_weight(const Grip& grip, float distance) {
  if (!grip.hold_within || distance <= *grip.hold_within) return 1.0f;
  if (distance >= *grip.release_beyond) return 0.0f;
  return (*grip.release_beyond - distance) / (*grip.release_beyond - *grip.hold_within);
}

}  // namespace

HkxRetargetStatus plan_limbs(const HkxSkeleton& source, const HkxSkeleton& target, const HkxRetargetOptions& options,
                             const HkxRetargetMap& map, std::span<const HkxQsTransform> source_base,
                             std::span<const HkxQsTransform> target_base, LimbPlan& out, std::string& message) {
  out = LimbPlan{};
  out.above_legs.assign(target.bone_names.size(), 0);
  if (options.feet.empty() && options.grips.empty()) return HkxRetargetStatus::Ok;
  const Pose source_model = model_of(source, source_base);
  const Pose target_model = model_of(target, target_base);

  float source_legs = 0.0f;
  float target_legs = 0.0f;
  for (const HkxLimb& asked : options.feet) {
    const auto limb = resolve(target, map, asked, message);
    if (!limb) return HkxRetargetStatus::BadLimb;
    const float theirs =
        chain_length(source_model, from_of(map, limb->root), from_of(map, limb->middle), from_of(map, limb->end));
    const float ours = chain_length(target_model, limb->root, limb->middle, limb->end);
    if (!(theirs > kTinyLength) || !(ours > kTinyLength)) {
      message = "the leg ending at '" + asked.end + "' has no length";
      return HkxRetargetStatus::BadLimb;
    }
    source_legs += theirs;
    target_legs += ours;
    for (std::int16_t at = target.parent_indices[limb->root]; at >= 0;
         at = target.parent_indices[static_cast<std::size_t>(at)]) {
      out.above_legs[static_cast<std::size_t>(at)] = 1;
    }
    out.feet.push_back(*limb);
  }
  if (!out.feet.empty()) out.leg_scale = target_legs / source_legs;

  for (const HkxHandGrip& asked : options.grips) {
    const auto arm = resolve(target, map, asked.arm, message);
    if (!arm) return HkxRetargetStatus::BadLimb;
    const auto anchor = bone_named(target, asked.anchor);
    if (!anchor || map.source_of[*anchor] < 0) {
      message = "grip anchor '" + asked.anchor + "' is not a mapped target bone";
      return HkxRetargetStatus::BadLimb;
    }
    if (*anchor == arm->root || descends(target, *anchor, arm->root)) {
      message = "grip anchor '" + asked.anchor + "' moves with the arm that has to reach it";
      return HkxRetargetStatus::BadLimb;
    }
    const bool both = asked.hold_within.has_value() && asked.release_beyond.has_value();
    const bool neither = !asked.hold_within.has_value() && !asked.release_beyond.has_value();
    if (!neither && !(both && *asked.hold_within >= 0.0f && *asked.release_beyond >= *asked.hold_within &&
                      std::isfinite(*asked.release_beyond))) {
      message = "the grip distances need 0 <= hold_within <= release_beyond, both or neither";
      return HkxRetargetStatus::BadLimb;
    }
    out.grips.push_back({*arm, *anchor, asked.hold_within, asked.release_beyond});
  }
  return HkxRetargetStatus::Ok;
}

bool reach(const HkxSkeleton& skeleton, std::vector<HkxQsTransform>& local, const Limb& limb, const Vec& goal,
           std::span<const Vec> bend_hints) {
  Pose model = model_of(skeleton, local);
  const Vec root = model[limb.root].translation;
  const Vec middle = model[limb.middle].translation;
  const Vec end = model[limb.end].translation;
  const Quat end_turn = model[limb.end].rotation;
  const float upper = length_of(subtract(middle, root));
  const float lower_length = length_of(subtract(end, middle));
  if (!(upper > kTinyLength) || !(lower_length > kTinyLength)) return false;

  const Vec to = subtract(goal, root);
  const float wanted = length_of(to);
  const float nearest = std::fabs(upper - lower_length);
  const float furthest = upper + lower_length;
  const bool reached = wanted >= nearest - kReachSlack && wanted <= furthest + kReachSlack;
  const float distance = std::clamp(wanted, nearest, furthest);

  auto now = direction(subtract(end, root));
  if (!now) now = direction(subtract(middle, root));
  const Vec aim = direction(to).value_or(*now);
  if (!(distance > kTinyLength)) {
    const auto shin = direction(subtract(end, middle));
    const auto back = direction(subtract(root, middle));
    if (!shin || !back) {
      return false;
    }
    set_model_turn(skeleton, model, limb.middle, product(shortest_turn(*shin, *back), model[limb.middle].rotation),
                   local);
    model = model_of(skeleton, local);
    set_model_turn(skeleton, model, limb.end, end_turn, local);
    return reached;
  }

  auto bend = across(subtract(middle, root), *now, kStraightShare * upper);
  for (const Vec& hint : bend_hints) {
    if (!bend) bend = across(hint, *now, kStraightShare * upper);
  }
  if (!bend) bend = across(Vec{1.0f, 0.0f, 0.0f}, *now, 0.5f);
  if (!bend) bend = across(Vec{0.0f, 1.0f, 0.0f}, *now, 0.5f);

  const Quat swing = shortest_turn(*now, aim);
  const Vec side = rotate(swing, *bend);
  const float cosine = std::clamp((upper * upper + distance * distance - lower_length * lower_length) /
                                      (2.0f * upper * distance),
                                  -1.0f, 1.0f);
  const float sine = std::sqrt(std::max(0.0f, 1.0f - cosine * cosine));
  const Vec knee = add(scaled(aim, cosine * upper), scaled(side, sine * upper));
  const Vec swung = rotate(swing, subtract(middle, root));
  const auto from = direction(swung);
  const auto onto = direction(knee);
  if (!from || !onto) return false;
  const Quat folded = product(shortest_turn(*from, *onto), swing);
  set_model_turn(skeleton, model, limb.root, product(folded, model[limb.root].rotation), local);

  model = model_of(skeleton, local);
  const Vec foot = add(root, scaled(aim, distance));
  const auto shin = direction(subtract(model[limb.end].translation, model[limb.middle].translation));
  const auto onward = direction(subtract(foot, model[limb.middle].translation));
  if (!shin || !onward) return false;
  set_model_turn(skeleton, model, limb.middle, product(shortest_turn(*shin, *onward), model[limb.middle].rotation), local);

  model = model_of(skeleton, local);
  set_model_turn(skeleton, model, limb.end, end_turn, local);
  return reached;
}

std::size_t apply_limbs(const LimbPlan& plan, const HkxSkeleton& source, const HkxSkeleton& target, const HkxRetargetMap& map,
                        const LimbFrame& frame, std::vector<HkxQsTransform>& target_local) {
  const Pose source_now = model_of(source, frame.source_pose);
  const Pose source_rest = model_of(source, frame.source_base);
  const Pose target_rest = model_of(target, frame.target_base);
  std::size_t missed = 0;

  const auto hints = [&](const Limb& limb) {
    const Limb theirs{from_of(map, limb.root), from_of(map, limb.middle), from_of(map, limb.end)};
    return std::array<Vec, 2>{bend_of(source_now, theirs), bend_of(target_rest, limb)};
  };
  for (const Limb& leg : plan.feet) {
    const std::size_t foot = from_of(map, leg.end);
    const Vec moved = subtract(source_now[foot].translation, source_rest[foot].translation);
    const Vec goal = add(target_rest[leg.end].translation, scaled(moved, plan.leg_scale));
    const auto bends = hints(leg);
    if (!reach(target, target_local, leg, goal, bends)) ++missed;
  }
  for (const Grip& grip : plan.grips) {
    const std::size_t hand = from_of(map, grip.arm.end);
    const std::size_t anchor = from_of(map, grip.anchor);
    const Vec hold = subtract(source_now[hand].translation, source_now[anchor].translation);
    const float weight = hold_weight(grip, length_of(hold));
    if (!(weight > 0.0f)) continue;
    const Pose model = model_of(target, target_local);
    const Quat theirs = product(source_now[anchor].rotation, conjugate(source_rest[anchor].rotation));
    const Quat ours = product(model[grip.anchor].rotation, conjugate(target_rest[grip.anchor].rotation));
    const Vec held = add(model[grip.anchor].translation, rotate(product(ours, conjugate(theirs)), hold));
    const Vec current = model[grip.arm.end].translation;
    const Vec goal = add(current, scaled(subtract(held, current), weight));
    const auto bends = hints(grip.arm);
    if (!reach(target, target_local, grip.arm, goal, bends)) ++missed;
  }
  return missed;
}

}  // namespace fo4::hkx::retargeting
