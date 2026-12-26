#include "fo4/hkx/cloth/edit.hpp"

#include <algorithm>
#include <cmath>
#include <numbers>
#include <stdexcept>

#include <nlohmann/json.hpp>

#include "cloth_graph.hpp"
#include "cloth_mesh.hpp"
#include "cloth_topology.hpp"

namespace fo4::cloth {
namespace {

using namespace detail;
using nlohmann::json;

constexpr float k_frame_rate = 60.0f;
constexpr std::size_t k_max_frames = 600;
constexpr std::uint32_t k_max_sub_steps = 16;
constexpr std::uint32_t k_max_iterations = 16;

struct Link {
  std::size_t a{0};
  std::size_t b{0};
  float rest{0.0f};
  float stiffness{0.0f};
};

struct Bend {
  std::array<std::size_t, 4> particle{};
  std::array<float, 4> weight{};
  float stiffness{0.0f};
  float curvature{0.0f};
};

struct Range {
  std::size_t particle{0};
  float distance{0.0f};
  float stiffness{0.0f};
};

struct Limit {
  std::size_t a{0};
  std::size_t b{0};
  float shortest{0.0f};
  float longest{0.0f};
  float push{0.0f};
  float pull{0.0f};
};

struct Plane {
  std::size_t particle{0};
  Vec3 normal{};
  float offset{0.0f};
  float stiffness{0.0f};
};

struct Anchor {
  std::size_t particle{0};
  Vec3 rest{};
  float amount{0.0f};
};

struct Volume {
  std::vector<Anchor> frame;
  std::vector<Anchor> apply;
};

struct Solver {
  std::string class_name;
  bool rest_curvature{false};
  std::vector<Link> links;
  std::vector<Bend> bends;
  std::vector<Range> ranges;
  std::vector<Limit> limits;
  std::vector<Plane> planes;
  Volume volume;
};

struct Body {
  Vec3 start{};
  Vec3 end{};
  float start_radius{0.0f};
  float end_radius{0.0f};
  bool solid{false};
};

// Constraint: a volume constraint stores its rows both as blocks of sixteen and singly, with the same members.
void read_volume_rows(const HknpPackObject& object, std::string_view batch_list, std::string_view batch,
                      std::string_view single_list, std::string_view single, std::string_view amount,
                      std::size_t particles, std::vector<Anchor>& out) {
  const auto take = [&](std::size_t vector_at, std::size_t index_at, std::size_t amount_at) {
    Anchor anchor;
    anchor.particle = get_u16(object, index_at);
    anchor.rest = get_vec3(object, vector_at);
    anchor.amount = get_f32(object, amount_at);
    if (anchor.amount == 0.0f) return;
    if (anchor.particle >= particles) {
      throw std::invalid_argument("a constraint names a particle the cloth does not have");
    }
    out.push_back(anchor);
  };
  const std::string_view volume = "hclVolumeConstraintMx";
  const std::size_t batch_size = class_size(batch);
  const auto batches = array_of(object, field(volume, batch_list), batch_size);
  for (std::size_t i = 0; i < batches.count; ++i) {
    const std::size_t at = batches.offset + batch_size * i;
    for (std::size_t lane = 0; lane < 16; ++lane) {
      take(at + field(batch, "frameVector") + 16 * lane, at + field(batch, "particleIndex") + 2 * lane,
           at + field(batch, amount) + 4 * lane);
    }
  }
  const std::size_t single_size = class_size(single);
  const auto singles = array_of(object, field(volume, single_list), single_size);
  for (std::size_t i = 0; i < singles.count; ++i) {
    const std::size_t at = singles.offset + single_size * i;
    take(at + field(single, "frameVector"), at + field(single, "particleIndex"), at + field(single, amount));
  }
}

Solver read_solver(const HknpPackfile& pack, const SetRef& ref, std::size_t particles,
                   const std::vector<Matrix>& bones) {
  const auto& object = pack.objects[ref.object];
  Solver solver;
  solver.class_name = ref.class_name;
  const auto walk = [&](std::string_view list, std::string_view element, const auto& take) {
    const std::size_t size = class_size(element);
    const auto rows = array_of(object, field(ref.class_name, list), size);
    for (std::size_t i = 0; i < rows.count; ++i) take(rows.offset + size * i, element);
  };
  const auto index = [&](std::size_t at, std::string_view element, std::string_view member) -> std::size_t {
    const auto value = get_u16(object, at + field(element, member));
    if (value >= particles) throw std::invalid_argument("a constraint names a particle the cloth does not have");
    return value;
  };
  const auto real = [&](std::size_t at, std::string_view element, std::string_view member) {
    return get_f32(object, at + field(element, member));
  };
  const auto link = [&](std::size_t at, std::string_view element) {
    solver.links.push_back({index(at, element, "particleA"), index(at, element, "particleB"),
                            real(at, element, "restLength"), real(at, element, "stiffness")});
  };
  if (ref.class_name == "hclVolumeConstraintMx") {
    read_volume_rows(object, "frameBatchDatas", "hclVolumeConstraintMxFrameBatchData", "frameSingleDatas",
                     "hclVolumeConstraintMxFrameSingleData", "weight", particles, solver.volume.frame);
    read_volume_rows(object, "applyBatchDatas", "hclVolumeConstraintMxApplyBatchData", "applySingleDatas",
                     "hclVolumeConstraintMxApplySingleData", "stiffness", particles, solver.volume.apply);
  } else if (ref.class_name == k_bend_link) {
    walk("links", "hclBendLinkConstraintSetLink", [&](std::size_t at, std::string_view element) {
      solver.limits.push_back({index(at, element, "particleA"), index(at, element, "particleB"),
                               real(at, element, "bendMinLength"), real(at, element, "stretchMaxLength"),
                               real(at, element, "bendStiffness"), real(at, element, "stretchStiffness")});
    });
  } else if (ref.class_name == k_compressible) {
    walk("links", "hclCompressibleLinkConstraintSetLink", [&](std::size_t at, std::string_view element) {
      const float stiffness = real(at, element, "stiffness");
      solver.limits.push_back({index(at, element, "particleA"), index(at, element, "particleB"),
                               real(at, element, "compressionLength"), real(at, element, "restLength"), stiffness,
                               stiffness});
    });
  } else if (ref.class_name == "hclBonePlanesConstraintSet") {
    walk("bonePlanes", "hclBonePlanesConstraintSetBonePlane", [&](std::size_t at, std::string_view element) {
      const std::size_t bone = get_u16(object, at + field(element, "transformIndex"));
      if (bone >= bones.size()) throw std::invalid_argument("a bone plane names a bone the skeleton does not have");
      const std::size_t equation = at + field(element, "planeEquationBone");
      const Vec3 local = get_vec3(object, equation);
      const Matrix& pose = bones[bone];
      Plane plane;
      plane.particle = index(at, element, "particleIndex");
      for (std::size_t r = 0; r < 3; ++r) {
        plane.normal[r] = static_cast<float>(pose.m[r][0] * local[0] + pose.m[r][1] * local[1] +
                                             pose.m[r][2] * local[2]);
      }
      const Vec3 origin{static_cast<float>(pose.m[0][3]), static_cast<float>(pose.m[1][3]),
                        static_cast<float>(pose.m[2][3])};
      plane.offset = get_f32(object, equation + 12) - dot(plane.normal, origin);
      plane.stiffness = real(at, element, "stiffness");
      solver.planes.push_back(plane);
    });
  } else if (ref.class_name == "hclStandardLinkConstraintSet") {
    walk("links", "hclStandardLinkConstraintSetLink", link);
  } else if (ref.class_name == "hclStretchLinkConstraintSet") {
    walk("links", "hclStretchLinkConstraintSetLink", link);
  } else if (ref.class_name == "hclBendStiffnessConstraintSet") {
    solver.rest_curvature = get_u8(object, field(ref.class_name, "useRestPoseConfig")) != 0;
    walk("links", "hclBendStiffnessConstraintSetLink", [&](std::size_t at, std::string_view element) {
      Bend bend;
      bend.particle = {index(at, element, "particleA"), index(at, element, "particleB"),
                       index(at, element, "particleC"), index(at, element, "particleD")};
      bend.weight = {real(at, element, "weightA"), real(at, element, "weightB"), real(at, element, "weightC"),
                     real(at, element, "weightD")};
      bend.stiffness = real(at, element, "bendStiffness");
      bend.curvature = real(at, element, "restCurvature");
      solver.bends.push_back(bend);
    });
  } else if (ref.class_name == "hclLocalRangeConstraintSet") {
    const float stiffness = get_f32(object, field(ref.class_name, "stiffness"));
    walk("localConstraints", "hclLocalRangeConstraintSetLocalConstraint",
         [&](std::size_t at, std::string_view element) {
           solver.ranges.push_back(
               {index(at, element, "particleIndex"), real(at, element, "maximumDistance"), stiffness});
         });
  }
  return solver;
}

// Turns the frame toward the best rotation of the cross covariance; stays defined when the particles are flat.
std::array<Vec3, 3> rotation_of(const std::array<Vec3, 3>& covariance) {
  std::array<Vec3, 3> frame{{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
  for (int pass = 0; pass < 24; ++pass) {
    Vec3 turn{};
    float overlap = 0.0f;
    for (std::size_t c = 0; c < 3; ++c) {
      turn = plus(turn, cross(frame[c], covariance[c]));
      overlap += dot(frame[c], covariance[c]);
    }
    turn = scaled(turn, 1.0f / (std::fabs(overlap) + 1e-9f));
    const float angle = length(turn);
    if (angle < 1e-6f) break;
    const Vec3 axis = scaled(turn, 1.0f / angle);
    for (auto& column : frame) {
      column = plus(plus(scaled(column, std::cos(angle)), scaled(cross(axis, column), std::sin(angle))),
                    scaled(axis, dot(axis, column) * (1.0f - std::cos(angle))));
    }
  }
  return frame;
}

void solve_volume(const Volume& volume, std::vector<Vec3>& p, const std::vector<float>& inverse_mass) {
  Vec3 centre{};
  float total = 0.0f;
  for (const auto& anchor : volume.frame) {
    centre = plus(centre, scaled(p[anchor.particle], anchor.amount));
    total += anchor.amount;
  }
  if (!(total > 0.0f)) return;
  centre = scaled(centre, 1.0f / total);
  std::array<Vec3, 3> covariance{};
  for (const auto& anchor : volume.frame) {
    const Vec3 offset = scaled(minus(p[anchor.particle], centre), anchor.amount);
    for (std::size_t c = 0; c < 3; ++c) covariance[c] = plus(covariance[c], scaled(offset, anchor.rest[c]));
  }
  const auto frame = rotation_of(covariance);
  for (const auto& anchor : volume.apply) {
    if (inverse_mass[anchor.particle] == 0.0f) continue;
    Vec3 target = centre;
    for (std::size_t c = 0; c < 3; ++c) target = plus(target, scaled(frame[c], anchor.rest[c]));
    p[anchor.particle] = plus(p[anchor.particle], scaled(minus(target, p[anchor.particle]),
                                                         std::clamp(anchor.amount, 0.0f, 1.0f)));
  }
}

void solve(const Solver& solver, std::vector<Vec3>& p, const std::vector<float>& inverse_mass,
           const std::vector<Vec3>& anchor, float shift) {
  if (!solver.volume.frame.empty()) solve_volume(solver.volume, p, inverse_mass);
  for (const auto& limit : solver.limits) {
    const Vec3 delta = minus(p[limit.b], p[limit.a]);
    const float distance = length(delta);
    if (!(distance > 0.0f)) continue;
    const float target = std::clamp(distance, std::min(limit.shortest, limit.longest), limit.longest);
    const float stiffness = distance < target ? limit.push : limit.pull;
    const Vec3 move = scaled(delta, (distance - target) * stiffness / distance);
    p[limit.a] = plus(p[limit.a], scaled(move, inverse_mass[limit.a]));
    p[limit.b] = minus(p[limit.b], scaled(move, inverse_mass[limit.b]));
  }
  for (const auto& plane : solver.planes) {
    if (inverse_mass[plane.particle] == 0.0f) continue;
    const float side = dot(plane.normal, p[plane.particle]) + plane.offset - plane.normal[0] * shift;
    if (side >= 0.0f) continue;
    p[plane.particle] =
        minus(p[plane.particle], scaled(plane.normal, side * std::clamp(plane.stiffness, 0.0f, 1.0f)));
  }
  const bool stretch = solver.class_name == "hclStretchLinkConstraintSet";
  for (const auto& link : solver.links) {
    const Vec3 delta = minus(p[link.b], p[link.a]);
    const float distance = length(delta);
    if (!(distance > 0.0f)) continue;
    const Vec3 direction = scaled(delta, 1.0f / distance);
    if (stretch) {
      const float over = std::min(link.rest - distance, 0.0f) * link.stiffness;
      if (inverse_mass[link.b] != 0.0f) p[link.b] = plus(p[link.b], scaled(direction, over));
      continue;
    }
    const Vec3 push = scaled(direction, (distance - link.rest) * link.stiffness);
    p[link.a] = plus(p[link.a], scaled(push, inverse_mass[link.a]));
    p[link.b] = minus(p[link.b], scaled(push, inverse_mass[link.b]));
  }
  for (const auto& bend : solver.bends) {
    const auto& i = bend.particle;
    Vec3 delta{};
    for (std::size_t k = 0; k < 4; ++k) delta = plus(delta, scaled(p[i[k]], bend.weight[k]));
    if (solver.rest_curvature) {
      const Vec3 edge_a = minus(p[i[0]], p[i[2]]);
      const Vec3 edge_b = minus(p[i[1]], p[i[2]]);
      const Vec3 edge_d = minus(p[i[3]], p[i[2]]);
      const Vec3 normal_a = cross(edge_d, edge_a);
      const Vec3 normal_b = cross(edge_b, edge_d);
      const float length_a = length(normal_a);
      const float length_b = length(normal_b);
      const float shared = dot(edge_d, edge_d);
      if (length_a > 0.0f && length_b > 0.0f && shared > 0.0f) {
        const Vec3 sum = plus(scaled(normal_a, 1.0f / length_a), scaled(normal_b, 1.0f / length_b));
        const float size = length(sum);
        if (size > 0.0f) {
          delta = minus(delta, scaled(sum, bend.curvature * length_a * length_b / (shared * size)));
        }
      }
    }
    for (std::size_t k = 0; k < 4; ++k) {
      p[i[k]] = plus(p[i[k]], scaled(delta, inverse_mass[i[k]] * bend.weight[k] * bend.stiffness));
    }
  }
  for (const auto& range : solver.ranges) {
    if (inverse_mass[range.particle] == 0.0f) continue;
    const Vec3 delta = minus(p[range.particle], anchor[range.particle]);
    const float distance = length(delta);
    if (distance <= range.distance || !(distance > 0.0f)) continue;
    const float excess = (distance - range.distance) / distance;
    p[range.particle] = minus(p[range.particle], scaled(delta, excess * std::clamp(range.stiffness, 0.0f, 1.0f)));
  }
}

void collide(const std::vector<Body>& bodies, const std::vector<std::uint32_t>& masks,
             const std::vector<Particle>& particles, std::vector<Vec3>& p) {
  for (std::size_t i = 0; i < p.size(); ++i) {
    if (particles[i].inverse_mass == 0.0f) continue;
    for (std::size_t b = 0; b < bodies.size(); ++b) {
      const auto& body = bodies[b];
      if (!body.solid || (i < masks.size() && b < 32 && (masks[i] & (1u << b)) == 0)) continue;
      const Vec3 axis = minus(body.end, body.start);
      const float squared = dot(axis, axis);
      const float t = squared > 0.0f ? std::clamp(dot(minus(p[i], body.start), axis) / squared, 0.0f, 1.0f) : 0.0f;
      const Vec3 centre = plus(body.start, scaled(axis, t));
      const float reach =
          body.start_radius + (body.end_radius - body.start_radius) * t + particles[i].radius;
      const Vec3 delta = minus(p[i], centre);
      const float distance = length(delta);
      if (distance >= reach) {
        continue;
      }
      if (!(distance > 0.0f)) {
        Vec3 push{1.0f, 0.0f, 0.0f};
        if (squared > 0.0f) {
          const Vec3 unit = scaled(axis, 1.0f / std::sqrt(squared));
          const Vec3 ref = std::fabs(unit[0]) < 0.9f ? Vec3{1.0f, 0.0f, 0.0f} : Vec3{0.0f, 1.0f, 0.0f};
          const Vec3 perp = cross(unit, ref);
          const float perp_len = length(perp);
          if (perp_len > 0.0f) {
            push = scaled(perp, 1.0f / perp_len);
          }
        }
        p[i] = plus(centre, scaled(push, reach));
        continue;
      }
      p[i] = plus(centre, scaled(delta, reach / distance));
    }
  }
}

std::vector<Matrix> read_bone_pose(const HknpPackfile& pack) {
  const auto& skeleton = pack.objects[only_object(pack, "hkaSkeleton")];
  const auto parents = array_of(skeleton, field("hkaSkeleton", "parentIndices"), 2);
  const auto poses = array_of(skeleton, field("hkaSkeleton", "referencePose"), 4 * k_pose_floats);
  if (parents.count != poses.count) throw std::invalid_argument("the skeleton lists differ in length");
  std::vector<SkeletonBone> bones(parents.count);
  for (std::size_t i = 0; i < bones.size(); ++i) {
    bones[i].parent = static_cast<std::int16_t>(get_u16(skeleton, parents.offset + 2 * i));
    if (bones[i].parent >= static_cast<int>(i)) throw std::invalid_argument("the skeleton is out of order");
    for (std::size_t k = 0; k < k_pose_floats; ++k) {
      bones[i].pose[k] = get_f32(skeleton, poses.offset + 4 * k_pose_floats * i + 4 * k);
    }
  }
  return model_pose(bones);
}

float option(const json& options, const char* key, float fallback) {
  if (!options.contains(key)) return fallback;
  if (!options[key].is_number() || !std::isfinite(options[key].get<double>())) {
    throw std::invalid_argument(std::string(key) + " must be a finite number");
  }
  return options[key].get<float>();
}

}  // namespace

std::string simulate_cloth_json(const fo4::nif::HknpPackfile& pack, std::string_view options_json) {
  json options;
  try {
    options = json::parse(options_json.begin(), options_json.end());
  } catch (const json::exception& error) {
    throw std::invalid_argument(std::string("preview options are not valid JSON: ") + error.what());
  }
  if (!options.is_object()) throw std::invalid_argument("preview options must be an object");
  const auto cloths = find_sim_cloths(pack);
  const float wanted_cloth = option(options, "cloth", 0.0f);
  if (wanted_cloth < 0.0f || wanted_cloth >= static_cast<float>(cloths.size())) {
    throw std::invalid_argument("cloth is out of range");
  }
  const auto& cloth = cloths[static_cast<std::size_t>(wanted_cloth)];
  const auto frames = static_cast<std::size_t>(
      std::clamp(option(options, "frames", 120.0f), 1.0f, static_cast<float>(k_max_frames)));
  const float sway = option(options, "sway", 0.0f);
  const float sway_rate = option(options, "swayHz", 1.0f);
  Vec3 wind{};
  if (options.contains("wind")) {
    const auto& value = options["wind"];
    if (!value.is_array() || value.size() != 3 || !value[0].is_number() || !value[1].is_number() ||
        !value[2].is_number()) {
      throw std::invalid_argument("wind must be three numbers");
    }
    wind = {value[0].get<float>(), value[1].get<float>(), value[2].get<float>()};
  }

  const auto particles = read_particles(pack, cloth);
  const auto pose = read_pose(pack, cloth);
  if (particles.empty() || pose.size() != particles.size()) {
    throw std::invalid_argument("this cloth has no rest pose for its particles");
  }
  const auto& sim = pack.objects[cloth.object];
  const Vec3 gravity = get_vec3(sim, field("hclSimClothData", "simulationInfo.gravity"));
  const float damping = get_f32(sim, field("hclSimClothData", "simulationInfo.globalDampingPerSecond"));
  std::uint32_t sub_steps = 1;
  std::uint32_t iterations = 1;
  std::vector<std::uint32_t> order;
  if (cloth.simulate_op != k_none) {
    const auto& op = pack.objects[cloth.simulate_op];
    sub_steps = std::clamp(get_u32(op, field("hclSimulateOperator", "subSteps")), 1u, k_max_sub_steps);
    iterations = std::clamp(get_u32(op, field("hclSimulateOperator", "numberOfSolveIterations")), 1u,
                            k_max_iterations);
    const auto list = array_of(op, field("hclSimulateOperator", "constraintExecution"), 4);
    for (std::size_t i = 0; i < list.count; ++i) order.push_back(get_u32(op, list.offset + 4 * i));
  }
  if (order.empty()) {
    for (std::uint32_t i = 0; i < cloth.sets.size(); ++i) order.push_back(i);
  }
  std::vector<Matrix> bones;
  if (std::any_of(cloth.sets.begin(), cloth.sets.end(),
                  [](const SetRef& set) { return set.class_name == "hclBonePlanesConstraintSet"; })) {
    bones = read_bone_pose(pack);
  }
  std::vector<Solver> solvers;
  for (const auto& set : cloth.sets) solvers.push_back(read_solver(pack, set, particles.size(), bones));

  std::vector<Body> bodies;
  for (const std::size_t object : cloth.collidables) {
    const auto collidable = read_collidable(pack, object);
    Body body;
    if (collidable.capsule) {
      body.start = to_model_space(collidable.transform, collidable.capsule->start);
      body.end = to_model_space(collidable.transform, collidable.capsule->end);
      body.start_radius = collidable.capsule->start_radius;
      body.end_radius = collidable.capsule->end_radius;
      body.solid = true;
    }
    bodies.push_back(body);
  }
  std::vector<std::uint32_t> masks;
  const auto mask_list = array_of(sim, field("hclSimClothData", "staticCollisionMasks"), 4);
  if (mask_list.count == particles.size()) {
    for (std::size_t i = 0; i < mask_list.count; ++i) masks.push_back(get_u32(sim, mask_list.offset + 4 * i));
  }

  std::vector<float> inverse_mass;
  for (const auto& p : particles) inverse_mass.push_back(p.inverse_mass);
  const float step = 1.0f / (k_frame_rate * static_cast<float>(sub_steps));
  const float keep = damping >= 1.0f ? 0.0f : std::pow(1.0f - std::max(damping, 0.0f), step);
  const Vec3 pull = plus(gravity, wind);
  std::vector<Vec3> current = pose;
  std::vector<Vec3> previous = pose;
  std::vector<Vec3> anchor = pose;
  json out = {{"fps", k_frame_rate}, {"frames", json::array()}};
  float time = 0.0f;
  for (std::size_t frame = 0; frame < frames; ++frame) {
    for (std::uint32_t s = 0; s < sub_steps; ++s) {
      time += step;
      const float shift = sway * std::sin(2.0f * std::numbers::pi_v<float> * sway_rate * time);
      for (std::size_t i = 0; i < current.size(); ++i) {
        anchor[i] = pose[i];
        anchor[i][0] += shift;
        if (inverse_mass[i] == 0.0f) {
          previous[i] = current[i] = anchor[i];
          continue;
        }
        const Vec3 velocity = scaled(minus(current[i], previous[i]), keep);
        previous[i] = current[i];
        current[i] = plus(current[i], plus(velocity, scaled(pull, step * step)));
      }
      std::vector<Body> moved = bodies;
      for (auto& body : moved) {
        body.start[0] += shift;
        body.end[0] += shift;
      }
      for (std::uint32_t k = 0; k < iterations; ++k) {
        bool collided = false;
        for (const std::uint32_t entry : order) {
          if (entry < solvers.size()) {
            solve(solvers[entry], current, inverse_mass, anchor, shift);
          } else {
            collide(moved, masks, particles, current);
            collided = true;
          }
        }
        if (!collided) collide(moved, masks, particles, current);
      }
    }
    json flat = json::array();
    for (const auto& p : current) {
      for (const float v : p) {
        if (!std::isfinite(v)) throw std::invalid_argument("the preview became unstable with these values");
        flat.push_back(v);
      }
    }
    out["frames"].push_back(std::move(flat));
  }
  return out.dump();
}

}  // namespace fo4::cloth
