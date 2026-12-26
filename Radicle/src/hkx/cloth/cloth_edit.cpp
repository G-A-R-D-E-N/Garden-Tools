#include "fo4/hkx/cloth/edit.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <limits>
#include <map>
#include <set>
#include <stdexcept>
#include <utility>

#include <nlohmann/json.hpp>

#include "../../nif/write/write_model.hpp"
#include "cloth_graph.hpp"
#include "cloth_topology.hpp"
#include "fo4/core/error.hpp"

namespace fo4::cloth {
namespace {

using namespace detail;
using nlohmann::json;

constexpr std::string_view k_capsule = "hclCapsuleShape";
constexpr std::string_view k_tapered = "hclTaperedCapsuleShape";

bool is_distance_set(std::string_view class_name) { return class_name == k_standard || class_name == k_stretch; }

float mean(const std::vector<float>& values) {
  float sum = 0.0f;
  for (const float v : values) sum += v;
  return values.empty() ? 0.0f : sum / static_cast<float>(values.size());
}

std::vector<std::string_view> stiffness_members(std::string_view class_name) {
  if (class_name == k_bend) return {"bendStiffness"};
  if (class_name == k_bend_link) return {"bendStiffness", "stretchStiffness"};
  if (is_distance_set(class_name) || class_name == k_compressible) return {"stiffness"};
  return {};
}

// Constraint: a stored stiffness is the painted value divided by this factor, so it must follow every mass or pin change.
struct Painted {
  std::vector<std::optional<float>> values;
  std::optional<float> average;
};

Painted painted_stiffness(const HknpPackObject& object, std::string_view member,
                          const std::vector<Particle>& particles) {
  const auto shape = *set_shape(object.class_name);
  const auto rows = elements_of(object, shape);
  const std::size_t offset = field(shape.element, member);
  Painted painted;
  std::vector<float> known;
  for (std::size_t i = 0; i < rows.count; ++i) {
    const std::size_t at = rows.offset + rows.size * i;
    const float factor = mass_factor(object, shape, at, particles);
    std::optional<float> value;
    if (factor > 0.0f) {
      value = get_f32(object, at + offset) * factor;
      known.push_back(*value);
    }
    painted.values.push_back(value);
  }
  if (!known.empty()) painted.average = mean(known);
  return painted;
}

void keep_painted_stiffness(HknpPackfile& pack, const SimCloth& cloth, const std::vector<Particle>& before,
                            const std::vector<Particle>& after) {
  for (const auto& ref : cloth.sets) {
    auto& object = pack.objects[ref.object];
    if (ref.class_name == k_stretch) continue;
    for (const auto member : stiffness_members(ref.class_name)) {
      const auto painted = painted_stiffness(object, member, before);
      const auto shape = *set_shape(ref.class_name);
      const auto rows = elements_of(object, shape);
      const std::size_t offset = field(shape.element, member);
      for (std::size_t i = 0; i < rows.count; ++i) {
        const std::size_t at = rows.offset + rows.size * i;
        const float from = mass_factor(object, shape, at, before);
        const float to = mass_factor(object, shape, at, after);
        if (from == to || !(to > 0.0f)) continue;
        const auto value = painted.values[i] ? painted.values[i] : painted.average;
        if (value) put_f32(object, at + offset, *value / to);
      }
    }
  }
}

json describe_set(const HknpPackfile& pack, const SetRef& ref, std::size_t index,
                  const std::vector<Particle>& particles) {
  const auto& object = pack.objects[ref.object];
  json set = {{"index", index}, {"class", ref.class_name}, {"name", ref.name}, {"links", json::array()},
              {"count", 0}};
  const auto shape = set_shape(ref.class_name);
  if (!shape) return set;
  const auto rows = elements_of(object, *shape);
  set["count"] = rows.count;
  if (ref.class_name == k_local) return set;
  const auto painted = painted_stiffness(object, stiffness_members(ref.class_name).front(), particles);
  if (painted.average) {
    set["stiffness"] = *painted.average;
  }
  const auto particle = [&](std::size_t at, std::string_view member) {
    return get_u16(object, at + field(shape->element, member));
  };
  for (std::size_t i = 0; i < rows.count; ++i) {
    const std::size_t at = rows.offset + rows.size * i;
    const float value = painted.values[i].value_or(painted.average.value_or(0.0f));
    if (ref.class_name == k_bend) {
      set["links"].push_back({particle(at, "particleA"), particle(at, "particleB"), particle(at, "particleC"),
                              particle(at, "particleD"), value});
    } else {
      const std::string_view length = ref.class_name == k_bend_link ? "stretchMaxLength" : "restLength";
      set["links"].push_back({particle(at, "particleA"), particle(at, "particleB"),
                              get_f32(object, at + field(shape->element, length)), value});
    }
  }
  return set;
}

json describe_template(const HknpPackfile& pack, const SimCloth& cloth) {
  const auto& sim = pack.objects[cloth.object];
  json out = {{"gravity", get_vec3(sim, field("hclSimClothData", "simulationInfo.gravity"))},
              {"damping", get_f32(sim, field("hclSimClothData", "simulationInfo.globalDampingPerSecond"))},
              {"collisionTolerance", get_f32(sim, field("hclSimClothData", "simulationInfo.collisionTolerance"))}};
  if (cloth.simulate_op != k_none) {
    const auto& op = pack.objects[cloth.simulate_op];
    out["subSteps"] = get_u32(op, field("hclSimulateOperator", "subSteps"));
    out["iterations"] = get_u32(op, field("hclSimulateOperator", "numberOfSolveIterations"));
  }
  std::vector<float> mass, radius, friction;
  const auto particles = read_particles(pack, cloth);
  for (const auto& p : particles) {
    if (p.inverse_mass != 0.0f) mass.push_back(p.mass);
    radius.push_back(p.radius);
    friction.push_back(p.friction);
  }
  if (!mass.empty()) out["mass"] = mean(mass);
  if (!radius.empty()) {
    out["radius"] = mean(radius);
    out["friction"] = mean(friction);
  }
  json stiffness = json::object();
  for (const auto& set : cloth.sets) {
    const auto members = stiffness_members(set.class_name);
    if (members.empty()) continue;
    const auto painted = painted_stiffness(pack.objects[set.object], members.front(), particles);
    if (painted.average) stiffness[set.class_name] = *painted.average;
  }
  out["stiffness"] = stiffness;
  return out;
}

json describe_sim(const HknpPackfile& pack, const SimCloth& cloth,
                  const std::map<std::size_t, std::size_t>& collidable_numbers) {
  const auto& sim = pack.objects[cloth.object];
  const auto particles = read_particles(pack, cloth);
  const auto pose = read_pose(pack, cloth);
  std::vector<std::optional<float>> ranges(particles.size());
  for (const auto& set : cloth.sets) {
    if (set.class_name != k_local) continue;
    const auto& object = pack.objects[set.object];
    const auto shape = *set_shape(set.class_name);
    const auto rows = elements_of(object, shape);
    for (std::size_t i = 0; i < rows.count; ++i) {
      const std::size_t at = rows.offset + rows.size * i;
      const auto particle = get_u16(object, at + field(shape.element, "particleIndex"));
      if (particle < ranges.size()) {
        ranges[particle] = get_f32(object, at + field(shape.element, "maximumDistance"));
      }
    }
  }
  json out = describe_template(pack, cloth);
  json result = {{"name", get_string(sim, field("hclSimClothData", "name"))},
                 {"template", out},
                 {"totalMass", get_f32(sim, field("hclSimClothData", "totalMass"))},
                 {"canPin", !reference_vertex_map(pack, cloth).empty()},
                 {"particles", json::array()},
                 {"sets", json::array()},
                 {"collidables", json::array()}};
  for (std::size_t i = 0; i < particles.size(); ++i) {
    const Vec3 position = i < pose.size() ? pose[i] : Vec3{};
    result["particles"].push_back({{"p", position},
                                   {"mass", particles[i].mass},
                                   {"radius", particles[i].radius},
                                   {"friction", particles[i].friction},
                                   {"fixed", particles[i].inverse_mass == 0.0f},
                                   {"maxDistance", ranges[i] ? json(*ranges[i]) : json(nullptr)}});
  }
  result["triangles"] = read_u16s(sim, field("hclSimClothData", "triangleIndices"));
  for (std::size_t i = 0; i < cloth.sets.size(); ++i) {
    result["sets"].push_back(describe_set(pack, cloth.sets[i], i, particles));
  }
  for (const std::size_t object : cloth.collidables) {
    result["collidables"].push_back(collidable_numbers.at(object));
  }
  return result;
}

const json& arg_of(const json& op, const char* key) {
  static const json k_missing;
  const auto it = op.find(key);
  return it == op.end() ? k_missing : *it;
}

float number(const json& value, const char* what) {
  if (!value.is_number()) throw std::invalid_argument(std::string(what) + " must be a number");
  const auto result = value.get<double>();
  if (!std::isfinite(result) || std::fabs(result) > std::numeric_limits<float>::max()) {
    throw std::invalid_argument(std::string(what) + " must be a finite number");
  }
  return static_cast<float>(result);
}

float at_least_zero(const json& value, const char* what) {
  const float result = number(value, what);
  if (result < 0.0f) throw std::invalid_argument(std::string(what) + " cannot be negative");
  return result;
}

float above_zero(const json& value, const char* what) {
  const float result = number(value, what);
  if (!(result > 0.0f)) throw std::invalid_argument(std::string(what) + " must be greater than zero");
  return result;
}

std::size_t index_in(const json& value, std::size_t count, const char* what) {
  if (!value.is_number_unsigned() || value.get<std::uint64_t>() >= count) {
    throw std::invalid_argument(std::string(what) + " is out of range");
  }
  return static_cast<std::size_t>(value.get<std::uint64_t>());
}

std::uint32_t positive_count(const json& value, const char* what) {
  if (!value.is_number_unsigned() || value.get<std::uint64_t>() == 0 ||
      value.get<std::uint64_t>() > std::numeric_limits<std::int32_t>::max()) {
    throw std::invalid_argument(std::string(what) + " must be a positive whole number");
  }
  return static_cast<std::uint32_t>(value.get<std::uint64_t>());
}

Vec3 vec3_of(const json& value, const char* what) {
  if (!value.is_array() || value.size() != 3) {
    throw std::invalid_argument(std::string(what) + " must be three numbers");
  }
  return {number(value[0], what), number(value[1], what), number(value[2], what)};
}

std::set<std::size_t> indices_of(const json& op, std::size_t count, const char* what) {
  if (!op.contains("indices") || !op["indices"].is_array() || op["indices"].empty()) {
    throw std::invalid_argument("indices must be a non-empty list");
  }
  std::set<std::size_t> out;
  for (const auto& value : op["indices"]) out.insert(index_in(value, count, what));
  return out;
}

void set_sim_values(HknpPackfile& pack, const SimCloth& cloth, const json& op) {
  auto& sim = pack.objects[cloth.object];
  if (op.contains("gravity")) {
    const Vec3 g = vec3_of(op["gravity"], "gravity");
    const std::size_t at = field("hclSimClothData", "simulationInfo.gravity");
    for (std::size_t i = 0; i < 3; ++i) put_f32(sim, at + 4 * i, g[i]);
  }
  if (op.contains("damping")) {
    put_f32(sim, field("hclSimClothData", "simulationInfo.globalDampingPerSecond"),
            at_least_zero(op["damping"], "damping"));
  }
  if (op.contains("collisionTolerance")) {
    put_f32(sim, field("hclSimClothData", "simulationInfo.collisionTolerance"),
            at_least_zero(op["collisionTolerance"], "collisionTolerance"));
  }
  if (!op.contains("subSteps") && !op.contains("iterations")) return;
  if (cloth.simulate_op == k_none) throw std::invalid_argument("this cloth has no simulate operator");
  auto& simulate = pack.objects[cloth.simulate_op];
  if (op.contains("subSteps")) {
    put_u32(simulate, field("hclSimulateOperator", "subSteps"), positive_count(op["subSteps"], "subSteps"));
  }
  if (op.contains("iterations")) {
    put_u32(simulate, field("hclSimulateOperator", "numberOfSolveIterations"),
            positive_count(op["iterations"], "iterations"));
  }
}

void drop_broken_tethers(HknpPackfile& pack, const SimCloth& cloth, const std::set<std::size_t>& newly_pinned,
                         const std::set<std::size_t>& newly_freed);

void set_particle_values(Particle& particle, const json& op) {
  if (op.contains("mass") && particle.inverse_mass != 0.0f) {
    particle.mass = above_zero(op["mass"], "mass");
    particle.inverse_mass = 1.0f / particle.mass;
    if (!std::isfinite(particle.inverse_mass)) throw std::invalid_argument("mass is too small");
  }
  if (op.contains("radius")) particle.radius = at_least_zero(op["radius"], "radius");
  if (op.contains("friction")) particle.friction = at_least_zero(op["friction"], "friction");
}

void pin_particles(HknpPackfile& pack, const SimCloth& cloth, const std::set<std::size_t>& chosen, bool pinned) {
  const auto map = reference_vertex_map(pack, cloth);
  if (map.empty()) {
    throw std::invalid_argument("this cloth has no particle to reference vertex map, so pins cannot be changed");
  }
  auto particles = read_particles(pack, cloth);
  const auto before = particles;
  std::set<std::size_t> newly_pinned, newly_freed;
  std::vector<float> free_masses;
  for (const auto& p : particles) {
    if (p.inverse_mass != 0.0f) free_masses.push_back(p.mass);
  }
  std::map<std::size_t, std::uint16_t> pairs;
  auto& move = pack.objects[cloth.move_op];
  const std::size_t size = class_size("hclMoveParticlesOperatorVertexParticlePair");
  const std::size_t list = field("hclMoveParticlesOperator", "vertexParticlePairs");
  const std::size_t vertex_at = field("hclMoveParticlesOperatorVertexParticlePair", "vertexIndex");
  const std::size_t particle_at = field("hclMoveParticlesOperatorVertexParticlePair", "particleIndex");
  const auto rows = array_of(move, list, size);
  for (std::size_t i = 0; i < rows.count; ++i) {
    const std::size_t at = rows.offset + size * i;
    pairs[get_u16(move, at + particle_at)] = get_u16(move, at + vertex_at);
  }
  for (const std::size_t i : chosen) {
    const bool was_pinned = particles[i].inverse_mass == 0.0f;
    if (was_pinned == pinned) continue;
    if (pinned) {
      if (map[i] < 0 || static_cast<std::size_t>(map[i]) >= cloth.reference_vertices || map[i] > 0xFFFF) {
        throw std::invalid_argument("particle " + std::to_string(i) + " has no reference vertex to follow");
      }
      particles[i].mass = 0.0f;
      particles[i].inverse_mass = 0.0f;
      pairs[i] = static_cast<std::uint16_t>(map[i]);
      newly_pinned.insert(i);
    } else {
      if (free_masses.empty()) throw std::invalid_argument("no free particle to take a mass from");
      particles[i].mass = mean(free_masses);
      particles[i].inverse_mass = 1.0f / particles[i].mass;
      pairs.erase(i);
      newly_freed.insert(i);
    }
  }
  if (std::none_of(particles.begin(), particles.end(), [](const auto& p) { return p.inverse_mass != 0.0f; })) {
    throw std::invalid_argument("at least one particle must stay free");
  }

  std::vector<std::byte> bytes(pairs.size() * size, std::byte{0});
  std::vector<std::byte> fixed(pairs.size() * 2, std::byte{0});
  std::size_t row = 0;
  for (const auto& [particle, vertex] : pairs) {
    const auto put = [](std::vector<std::byte>& out, std::size_t at, std::uint16_t value) {
      out[at] = static_cast<std::byte>(value & 0xFFu);
      out[at + 1] = static_cast<std::byte>(value >> 8);
    };
    put(bytes, row * size + vertex_at, vertex);
    put(bytes, row * size + particle_at, static_cast<std::uint16_t>(particle));
    put(fixed, row * 2, static_cast<std::uint16_t>(particle));
    ++row;
  }
  set_flat_array(move, list, size, bytes);
  set_flat_array(pack.objects[cloth.object], field("hclSimClothData", "fixedParticles"), 2, fixed);
  write_particles(pack, cloth, particles);
  keep_painted_stiffness(pack, cloth, before, particles);
  drop_broken_tethers(pack, cloth, newly_pinned, newly_freed);
}

void set_local_range(HknpPackfile& pack, const SimCloth& cloth, const std::set<std::size_t>& chosen,
                     float distance) {
  std::size_t changed = 0;
  for (const auto& set : cloth.sets) {
    if (set.class_name != k_local) continue;
    auto& object = pack.objects[set.object];
    const auto shape = *set_shape(set.class_name);
    const auto rows = elements_of(object, shape);
    for (std::size_t i = 0; i < rows.count; ++i) {
      const std::size_t at = rows.offset + rows.size * i;
      if (!chosen.contains(get_u16(object, at + field(shape.element, "particleIndex")))) continue;
      put_f32(object, at + field(shape.element, "maximumDistance"), distance);
      ++changed;
    }
  }
  if (changed == 0) throw std::invalid_argument("none of these particles has a local range constraint");
}

HknpPackObject& set_at(HknpPackfile& pack, const SimCloth& cloth, const json& op) {
  const auto index = index_in(arg_of(op, "set"), cloth.sets.size(), "set");
  return pack.objects[cloth.sets[index].object];
}

void set_link_stiffness(HknpPackObject& object, float value, const std::optional<std::set<std::size_t>>& only,
                        const std::vector<Particle>& particles) {
  const auto members = stiffness_members(object.class_name);
  if (members.empty()) throw std::invalid_argument(object.class_name + " has no link stiffness to edit");
  if (object.class_name == k_bend) {
    if (value > 0.0f) throw std::invalid_argument("bend stiffness is zero or negative");
  } else if (value < 0.0f || value > 1.0f) {
    throw std::invalid_argument("stiffness must be between 0 and 1");
  }
  const auto shape = *set_shape(object.class_name);
  const auto rows = elements_of(object, shape);
  for (std::size_t i = 0; i < rows.count; ++i) {
    if (only && !only->contains(i)) continue;
    const std::size_t at = rows.offset + rows.size * i;
    const float factor = mass_factor(object, shape, at, particles);
    if (!(factor > 0.0f)) continue;
    for (const auto member : members) put_f32(object, at + field(shape.element, member), value / factor);
  }
}

void remove_links(HknpPackObject& object, const json& op) {
  const auto shape = set_shape(object.class_name);
  if (!shape || object.class_name == k_local) {
    throw std::invalid_argument(object.class_name + " links cannot be removed");
  }
  const auto rows = elements_of(object, *shape);
  const auto gone = indices_of(op, rows.count, "link");
  if (gone.size() >= rows.count) throw std::invalid_argument("a constraint set must keep at least one link");
  keep_elements(object, *shape, gone);
}

// Invariant: a stretch link runs from a pinned particle A to a free particle B and only moves B.
void drop_broken_tethers(HknpPackfile& pack, const SimCloth& cloth, const std::set<std::size_t>& newly_pinned,
                         const std::set<std::size_t>& newly_freed) {
  for (const auto& ref : cloth.sets) {
    if (ref.class_name != k_stretch) continue;
    auto& object = pack.objects[ref.object];
    const auto shape = *set_shape(ref.class_name);
    const auto rows = elements_of(object, shape);
    std::set<std::size_t> gone;
    for (std::size_t i = 0; i < rows.count; ++i) {
      const std::size_t at = rows.offset + rows.size * i;
      if (newly_freed.contains(get_u16(object, at + field(shape.element, "particleA"))) ||
          newly_pinned.contains(get_u16(object, at + field(shape.element, "particleB")))) {
        gone.insert(i);
      }
    }
    if (!gone.empty()) keep_elements(object, shape, gone);
  }
}

void add_link(HknpPackfile& pack, const SimCloth& cloth, const json& op) {
  auto& object = set_at(pack, cloth, op);
  if (!is_distance_set(object.class_name)) {
    throw std::invalid_argument("links can only be added to a standard or stretch link set");
  }
  const auto pose = read_pose(pack, cloth);
  const auto particles = read_particles(pack, cloth);
  const std::size_t limit = std::min<std::size_t>({pose.size(), particles.size(), 0x10000});
  auto a = index_in(arg_of(op, "a"), limit, "a");
  auto b = index_in(arg_of(op, "b"), limit, "b");
  if (a == b) throw std::invalid_argument("a link needs two different particles");
  const bool stretch = object.class_name == k_stretch;
  if (stretch) {
    if (particles[b].inverse_mass == 0.0f) std::swap(a, b);
    if (particles[a].inverse_mass != 0.0f || particles[b].inverse_mass == 0.0f) {
      throw std::invalid_argument("a stretch link runs from a pinned particle to a free one");
    }
  }
  const float factor = stretch ? 1.0f : particles[a].inverse_mass + particles[b].inverse_mass;
  if (!(factor > 0.0f)) throw std::invalid_argument("at least one end of a link must be free");
  const auto shape = *set_shape(object.class_name);
  const auto rows = elements_of(object, shape);
  const std::size_t a_at = field(shape.element, "particleA");
  const std::size_t b_at = field(shape.element, "particleB");
  for (std::size_t i = 0; i < rows.count; ++i) {
    const std::size_t at = rows.offset + rows.size * i;
    const auto x = get_u16(object, at + a_at);
    const auto y = get_u16(object, at + b_at);
    if ((x == a && y == b) || (x == b && y == a)) throw std::invalid_argument("these particles are already linked");
  }
  std::optional<float> painted = painted_stiffness(object, "stiffness", particles).average;
  if (op.contains("stiffness")) painted = number(op["stiffness"], "stiffness");
  if (!painted) throw std::invalid_argument("an empty set needs a stiffness for its first link");
  if (*painted < 0.0f || *painted > 1.0f) throw std::invalid_argument("stiffness must be between 0 and 1");
  float squared = 0.0f;
  for (std::size_t i = 0; i < 3; ++i) squared += (pose[a][i] - pose[b][i]) * (pose[a][i] - pose[b][i]);

  auto bytes = element_bytes(object, rows);
  bytes.resize(bytes.size() + rows.size, std::byte{0});
  set_flat_array(object, field(object.class_name, shape.list), rows.size, bytes);
  const auto grown = elements_of(object, shape);
  const std::size_t at = grown.offset + grown.size * rows.count;
  put_u16(object, at + a_at, static_cast<std::uint16_t>(a));
  put_u16(object, at + b_at, static_cast<std::uint16_t>(b));
  put_f32(object, at + field(shape.element, "restLength"), std::sqrt(squared));
  put_f32(object, at + field(shape.element, "stiffness"), *painted / factor);
}

void add_bend_link(HknpPackfile& pack, const SimCloth& cloth, const json& op) {
  const auto index = index_in(arg_of(op, "set"), cloth.sets.size(), "set");
  if (cloth.sets[index].class_name != k_bend) throw std::invalid_argument("pick a bend stiffness set");
  const std::size_t object = cloth.sets[index].object;
  const auto particles = read_particles(pack, cloth);
  auto a = index_in(arg_of(op, "a"), particles.size(), "a");
  auto b = index_in(arg_of(op, "b"), particles.size(), "b");
  if (a == b) throw std::invalid_argument("a bend needs two different particles");
  std::optional<float> painted = painted_stiffness(pack.objects[object], "bendStiffness", particles).average;
  if (op.contains("stiffness")) painted = number(op["stiffness"], "stiffness");
  if (!painted) throw std::invalid_argument("an empty set needs a stiffness for its first bend");
  if (*painted > 0.0f) throw std::invalid_argument("bend stiffness is zero or negative");
  add_bend(pack, cloth, object, a, b, *painted);
}

std::size_t collidable_object(const HknpPackfile& pack, const json& op) {
  const auto all = find_objects(pack, "hclCollidable");
  return all[index_in(arg_of(op, "collidable"), all.size(), "collidable")];
}

void set_capsule(HknpPackfile& pack, const json& op) {
  const auto collidable = read_collidable(pack, collidable_object(pack, op));
  if (!collidable.capsule) throw std::invalid_argument("this collidable is not a capsule");
  Capsule capsule = *collidable.capsule;
  if (op.contains("start")) capsule.start = vec3_of(op["start"], "start");
  if (op.contains("end")) capsule.end = vec3_of(op["end"], "end");
  if (op.contains("radius")) capsule.start_radius = above_zero(op["radius"], "radius");
  if (!capsule.tapered) capsule.end_radius = capsule.start_radius;
  if (op.contains("endRadius")) {
    if (!capsule.tapered) throw std::invalid_argument("a plain capsule has one radius");
    capsule.end_radius = above_zero(op["endRadius"], "endRadius");
  }
  Vec3 axis{};
  double squared = 0.0;
  for (std::size_t i = 0; i < 3; ++i) {
    axis[i] = capsule.end[i] - capsule.start[i];
    squared += static_cast<double>(axis[i]) * axis[i];
  }
  const double length = std::sqrt(squared);
  if (!(length > 1e-4)) throw std::invalid_argument("capsule end points must differ");
  for (float& v : axis) v = static_cast<float>(v / length);
  auto& shape = pack.objects[collidable.shape];
  const auto point = [](const Vec3& v) { return Vec4{v[0], v[1], v[2], 0.0f}; };
  if (!capsule.tapered) {
    put_vec4(shape, field(k_capsule, "start"), point(capsule.start));
    put_vec4(shape, field(k_capsule, "end"), point(capsule.end));
    put_vec4(shape, field(k_capsule, "dir"), point(axis));
    put_f32(shape, field(k_capsule, "radius"), capsule.start_radius);
    put_f32(shape, field(k_capsule, "capLenSqrdInv"), static_cast<float>(1.0 / squared));
    return;
  }
  const double grow = static_cast<double>(capsule.end_radius) - capsule.start_radius;
  if (!(grow > 0.0 && grow < length)) {
    throw std::invalid_argument("a tapered capsule needs endRadius above radius by less than its length");
  }
  const double sine = grow / length;
  const double cosine = std::sqrt(1.0 - sine * sine);
  const double tangent = sine / cosine;
  const double apex_distance = capsule.start_radius / sine;
  const auto splat = [](double v) {
    const auto f = static_cast<float>(v);
    return Vec4{f, f, f, f};
  };
  Vec3 apex{};
  for (std::size_t i = 0; i < 3; ++i) apex[i] = static_cast<float>(capsule.start[i] - axis[i] * apex_distance);
  put_vec4(shape, field(k_tapered, "small"), point(capsule.start));
  put_vec4(shape, field(k_tapered, "big"), point(capsule.end));
  put_vec4(shape, field(k_tapered, "coneApex"), point(apex));
  put_vec4(shape, field(k_tapered, "coneAxis"), point(axis));
  put_vec4(shape, field(k_tapered, "lVec"), splat(length));
  put_vec4(shape, field(k_tapered, "dVec"), splat(apex_distance));
  put_vec4(shape, field(k_tapered, "tanThetaVecNeg"), splat(-tangent));
  const auto scalar = [&shape](std::string_view member, double value) {
    put_f32(shape, field(k_tapered, member), static_cast<float>(value));
  };
  scalar("smallRadius", capsule.start_radius);
  scalar("bigRadius", capsule.end_radius);
  scalar("l", length);
  scalar("d", apex_distance);
  scalar("cosTheta", cosine);
  scalar("sinTheta", sine);
  scalar("tanTheta", tangent);
  scalar("tanThetaSqr", tangent * tangent);
}

void apply_template(HknpPackfile& pack, const SimCloth& cloth, const json& op) {
  set_sim_values(pack, cloth, op);
  const auto before = read_particles(pack, cloth);
  auto particles = before;
  for (auto& particle : particles) set_particle_values(particle, op);
  write_particles(pack, cloth, particles);
  keep_painted_stiffness(pack, cloth, before, particles);
  if (!op.contains("stiffness")) return;
  if (!op["stiffness"].is_object()) throw std::invalid_argument("stiffness must map set class names to values");
  for (const auto& set : cloth.sets) {
    if (!op["stiffness"].contains(set.class_name)) continue;
    set_link_stiffness(pack.objects[set.object], number(op["stiffness"][set.class_name], "stiffness"),
                       std::nullopt, particles);
  }
}

void apply_one(HknpPackfile& pack, const json& op) {
  const auto kind = op.value("op", std::string());
  if (kind == "capsule") {
    set_capsule(pack, op);
    return;
  }
  const auto cloths = find_sim_cloths(pack);
  const SimCloth& cloth = cloths[index_in(arg_of(op, "cloth"), cloths.size(), "cloth")];
  if (kind == "sim") {
    set_sim_values(pack, cloth, op);
  } else if (kind == "template") {
    apply_template(pack, cloth, op);
  } else if (kind == "particles" || kind == "pin" || kind == "localRange") {
    auto particles = read_particles(pack, cloth);
    const auto chosen = indices_of(op, particles.size(), "particle");
    if (kind == "particles") {
      const auto before = particles;
      for (const std::size_t i : chosen) set_particle_values(particles[i], op);
      write_particles(pack, cloth, particles);
      keep_painted_stiffness(pack, cloth, before, particles);
    } else if (kind == "pin") {
      if (!op.contains("pinned") || !op["pinned"].is_boolean()) {
        throw std::invalid_argument("pinned must be true or false");
      }
      pin_particles(pack, cloth, chosen, op["pinned"].get<bool>());
    } else {
      set_local_range(pack, cloth, chosen, at_least_zero(arg_of(op, "maxDistance"), "maxDistance"));
    }
  } else if (kind == "linkStiffness") {
    auto& object = set_at(pack, cloth, op);
    std::optional<std::set<std::size_t>> only;
    if (op.contains("indices")) {
      const auto shape = set_shape(object.class_name);
      if (!shape) throw std::invalid_argument(object.class_name + " has no links");
      only = indices_of(op, elements_of(object, *shape).count, "link");
    }
    set_link_stiffness(object, number(arg_of(op, "stiffness"), "stiffness"), only, read_particles(pack, cloth));
  } else if (kind == "removeLinks") {
    remove_links(set_at(pack, cloth, op), op);
  } else if (kind == "addLink") {
    add_link(pack, cloth, op);
  } else if (kind == "addBend") {
    add_bend_link(pack, cloth, op);
  } else if (kind == "addParticle") {
    const auto triangles = read_u16s(pack.objects[cloth.object], field("hclSimClothData", "triangleIndices"));
    add_particle(pack, cloth, index_in(arg_of(op, "triangle"), triangles.size() / 3, "triangle"));
  } else if (kind == "removeParticles") {
    remove_particles(pack, cloth, indices_of(op, read_particles(pack, cloth).size(), "particle"));
  } else if (kind == "addCapsule") {
    add_capsule(pack, cloth, collidable_object(pack, op));
    json shaped = op;
    shaped["collidable"] = find_objects(pack, "hclCollidable").size() - 1;
    set_capsule(pack, shaped);
  } else if (kind == "removeCapsule") {
    remove_capsule(pack, cloth, collidable_object(pack, op));
  } else {
    throw std::invalid_argument("unknown cloth op \"" + kind + "\"");
  }
}

std::span<const std::byte> cloth_block(const fo4::nif::NifFile& nif, std::size_t cloth_index, std::size_t& block) {
  std::size_t seen = 0;
  const auto& blocks = nif.blocks();
  for (std::size_t i = 0; i < blocks.size(); ++i) {
    if (blocks[i].type != "BSClothExtraData") continue;
    if (seen++ != cloth_index) continue;
    block = i;
    const auto& info = blocks[i];
    if (info.size < 8 || info.offset > nif.bytes().size() || info.size > nif.bytes().size() - info.offset) {
      throw fo4::parse_error(info.offset, "BSClothExtraData block is truncated");
    }
    return std::span<const std::byte>(nif.bytes()).subspan(info.offset, info.size);
  }
  throw std::invalid_argument("the NIF has no cloth block with that number");
}

std::uint32_t payload_size(std::span<const std::byte> block) {
  std::uint32_t size = 0;
  for (std::size_t i = 0; i < 4; ++i) size |= std::to_integer<std::uint32_t>(block[4 + i]) << (8 * i);
  if (size == 0 || size > block.size() - 8) {
    throw fo4::parse_error(4, "BSClothExtraData payload length runs past its block");
  }
  return size;
}

}  // namespace

std::string describe_cloth_json(const fo4::nif::HknpPackfile& pack) {
  json out = {{"cloths", json::array()}, {"collidables", json::array()}};
  std::map<std::size_t, std::size_t> numbers;
  for (const std::size_t object : find_objects(pack, "hclCollidable")) {
    const auto collidable = read_collidable(pack, object);
    const std::size_t index = numbers.size();
    numbers[object] = index;
    json row = {{"index", index}, {"name", collidable.name}, {"shape", nullptr}};
    if (collidable.capsule) {
      const auto& capsule = *collidable.capsule;
      row["shape"] = capsule.tapered ? "tapered" : "capsule";
      row["start"] = capsule.start;
      row["end"] = capsule.end;
      row["radius"] = capsule.start_radius;
      row["endRadius"] = capsule.end_radius;
      row["worldStart"] = to_model_space(collidable.transform, capsule.start);
      row["worldEnd"] = to_model_space(collidable.transform, capsule.end);
    }
    out["collidables"].push_back(row);
  }
  for (const auto& cloth : find_sim_cloths(pack)) out["cloths"].push_back(describe_sim(pack, cloth, numbers));
  return out.dump();
}

void apply_cloth_ops(fo4::nif::HknpPackfile& pack, std::string_view ops_json) {
  json document;
  try {
    document = json::parse(ops_json.begin(), ops_json.end());
  } catch (const json::exception& error) {
    throw std::invalid_argument(std::string("cloth ops are not valid JSON: ") + error.what());
  }
  if (!document.is_object() || !document.contains("ops") || !document["ops"].is_array()) {
    throw std::invalid_argument("cloth ops must be an object with an ops list");
  }
  fo4::nif::HknpPackfile edited = pack;
  std::size_t number_of_op = 0;
  for (const auto& op : document["ops"]) {
    ++number_of_op;
    try {
      if (!op.is_object()) throw std::invalid_argument("each op must be an object");
      apply_one(edited, op);
    } catch (const std::invalid_argument& error) {
      throw std::invalid_argument("cloth op " + std::to_string(number_of_op) + ": " + error.what());
    } catch (const json::exception& error) {
      throw std::invalid_argument("cloth op " + std::to_string(number_of_op) + ": " + error.what());
    }
  }
  pack = std::move(edited);
}

std::size_t nif_cloth_count(const fo4::nif::NifFile& nif) {
  std::size_t count = 0;
  for (const auto& block : nif.blocks()) {
    if (block.type == "BSClothExtraData") ++count;
  }
  return count;
}

std::vector<std::byte> nif_cloth_payload(const fo4::nif::NifFile& nif, std::size_t cloth_index) {
  std::size_t index = 0;
  const auto block = cloth_block(nif, cloth_index, index);
  const auto payload = block.subspan(8, payload_size(block));
  return {payload.begin(), payload.end()};
}

std::vector<std::byte> nif_with_cloth_payload(const fo4::nif::NifFile& nif, std::size_t cloth_index,
                                              std::span<const std::byte> payload) {
  namespace wd = fo4::nif::write_detail;
  std::size_t index = 0;
  const auto block = cloth_block(nif, cloth_index, index);
  const std::size_t old_size = payload_size(block);
  wd::Bytes next(block.begin(), block.begin() + 4);
  wd::append_int(next, static_cast<std::uint32_t>(payload.size()));
  next.insert(next.end(), payload.begin(), payload.end());
  const auto rest = block.subspan(8 + old_size);
  next.insert(next.end(), rest.begin(), rest.end());
  auto model = wd::load_model(nif);
  model.blocks.at(index) = std::move(next);
  return wd::serialize(model);
}

}  // namespace fo4::cloth
