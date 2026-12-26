#include "cloth_topology.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <map>
#include <stdexcept>
#include <string>

#include "cloth_mesh.hpp"
#include "fo4/core/error.hpp"

namespace fo4::cloth::detail {

std::optional<SetShape> set_shape(std::string_view class_name) {
  if (class_name == k_standard) return SetShape{"links", "hclStandardLinkConstraintSetLink"};
  if (class_name == k_stretch) return SetShape{"links", "hclStretchLinkConstraintSetLink"};
  if (class_name == k_bend_link) return SetShape{"links", "hclBendLinkConstraintSetLink"};
  if (class_name == k_bend) return SetShape{"links", "hclBendStiffnessConstraintSetLink"};
  if (class_name == k_compressible) return SetShape{"links", "hclCompressibleLinkConstraintSetLink"};
  if (class_name == k_local) return SetShape{"localConstraints", "hclLocalRangeConstraintSetLocalConstraint"};
  return std::nullopt;
}

Elements elements_of(const HknpPackObject& object, const SetShape& shape) {
  const std::size_t size = class_size(shape.element);
  const auto ref = array_of(object, field(object.class_name, shape.list), size);
  return {ref.offset, ref.count, size};
}

std::vector<std::byte> element_bytes(const HknpPackObject& object, const Elements& rows) {
  const auto first = object.bytes.begin() + static_cast<std::ptrdiff_t>(rows.offset);
  return {first, first + static_cast<std::ptrdiff_t>(rows.count * rows.size)};
}

void keep_elements(HknpPackObject& object, const SetShape& shape, const std::set<std::size_t>& gone) {
  const auto rows = elements_of(object, shape);
  const auto source = element_bytes(object, rows);
  std::vector<std::byte> kept;
  for (std::size_t i = 0; i < rows.count; ++i) {
    if (gone.contains(i)) continue;
    const auto first = source.begin() + static_cast<std::ptrdiff_t>(i * rows.size);
    kept.insert(kept.end(), first, first + static_cast<std::ptrdiff_t>(rows.size));
  }
  set_flat_array(object, field(object.class_name, shape.list), rows.size, kept);
}

std::size_t append_element(HknpPackObject& object, const SetShape& shape, const std::vector<std::byte>& element) {
  const auto rows = elements_of(object, shape);
  auto bytes = element_bytes(object, rows);
  bytes.insert(bytes.end(), element.begin(), element.end());
  set_flat_array(object, field(object.class_name, shape.list), rows.size, bytes);
  return elements_of(object, shape).offset + rows.size * rows.count;
}

float mass_factor(const HknpPackObject& object, const SetShape& shape, std::size_t at,
                  const std::vector<Particle>& particles) {
  if (object.class_name == k_stretch) return 1.0f;
  const auto inverse = [&](std::string_view member) {
    const auto index = get_u16(object, at + field(shape.element, member));
    if (index >= particles.size()) {
      throw fo4::parse_error(at, "a constraint names a particle the cloth does not have");
    }
    return particles[index].inverse_mass;
  };
  if (object.class_name != k_bend) return inverse("particleA") + inverse("particleB");
  float sum = 0.0f;
  constexpr std::array<std::pair<std::string_view, std::string_view>, 4> k_corners{
      {{"particleA", "weightA"}, {"particleB", "weightB"}, {"particleC", "weightC"}, {"particleD", "weightD"}}};
  for (const auto& [particle, weight] : k_corners) {
    const float w = get_f32(object, at + field(shape.element, weight));
    sum += inverse(particle) * w * w;
  }
  return sum;
}

namespace {

constexpr std::string_view k_sim = "hclSimClothData";
constexpr std::array<std::string_view, 2> k_pair_members{"particleA", "particleB"};
constexpr std::array<std::string_view, 4> k_bend_members{"particleA", "particleB", "particleC", "particleD"};

std::vector<std::string_view> particle_members(std::string_view class_name) {
  if (class_name == k_local) return {"particleIndex"};
  if (class_name == k_bend) return {k_bend_members.begin(), k_bend_members.end()};
  return {k_pair_members.begin(), k_pair_members.end()};
}

void require_editable(const HknpPackfile& pack, const SimCloth& cloth) {
  if (find_sim_cloths(pack).size() != 1) {
    throw std::invalid_argument("particles can only be added or removed when the file holds one sim cloth");
  }
  static const std::set<std::string_view> k_operators{
      "hclObjectSpaceSkinPNOperator",    "hclMoveParticlesOperator",  "hclSimulateOperator",
      "hclSimpleMeshBoneDeformOperator", "hclCopyVerticesOperator", "hclGatherAllVerticesOperator"};
  const auto& data = pack.objects[only_object(pack, "hclClothData")];
  for (const std::size_t op : pointer_array(data, field("hclClothData", "operators"))) {
    if (op < pack.objects.size() && !k_operators.contains(pack.objects[op].class_name)) {
      throw std::invalid_argument("particles cannot be changed under " + pack.objects[op].class_name);
    }
  }
  for (const auto& set : cloth.sets) {
    if (!set_shape(set.class_name)) {
      throw std::invalid_argument("particles cannot be changed while the cloth has " + set.class_name);
    }
  }
}

Vec3 face_normal(const std::vector<Vec3>& positions, const Triangle& t) {
  return cross(minus(positions[t[1]], positions[t[0]]), minus(positions[t[2]], positions[t[0]]));
}

bool has(const Triangle& t, std::size_t particle) {
  return std::find(t.begin(), t.end(), particle) != t.end();
}

std::size_t nearest_triangle(const std::vector<Vec3>& positions, const std::vector<Triangle>& triangles,
                             const std::vector<std::size_t>& among, const Vec3& point) {
  std::size_t best = among.front();
  float closest = 0.0f;
  for (const std::size_t i : among) {
    const auto& t = triangles[i];
    const Vec3 centre = scaled(plus(plus(positions[t[0]], positions[t[1]]), positions[t[2]]), 1.0f / 3.0f);
    const float distance = length(minus(centre, point));
    if (i == among.front() || distance < closest) {
      best = i;
      closest = distance;
    }
  }
  return best;
}

std::vector<SkinVertex> read_full_skin(const HknpPackfile& pack, std::size_t skin, std::size_t reference_count) {
  auto vertices = read_skin(pack, skin);
  if (vertices.size() != reference_count ||
      std::any_of(vertices.begin(), vertices.end(), [](const auto& v) { return v.weights.empty(); })) {
    throw std::invalid_argument("the skin operator does not cover every reference vertex");
  }
  return vertices;
}

std::vector<Matrix> bind_models(const HknpPackfile& pack, std::size_t skin) {
  const auto& op = pack.objects[skin];
  const std::string_view name = "hclObjectSpaceSkinPNOperator";
  const auto subset = read_u16s(op, field(name, "transformSubset"));
  const auto binds = array_of(op, field(name, "boneFromSkinMeshTransforms"), 64);
  if (binds.count != subset.size()) throw std::invalid_argument("the skin operator lists differ in length");
  std::vector<Matrix> models;
  for (std::size_t i = 0; i < subset.size(); ++i) {
    if (subset[i] >= models.size()) models.resize(subset[i] + std::size_t{1});
    models[subset[i]] = inverse(read_matrix4(op, binds.offset + 64 * i));
  }
  return models;
}

void write_particle_extras(HknpPackfile& pack, const SimCloth& cloth, const MeshData& mesh, std::size_t before) {
  auto& sim = pack.objects[cloth.object];
  const std::size_t landscape_at = field(k_sim, "numLandscapeCollidableParticles");
  const std::size_t landscape = get_u32(sim, landscape_at);
  const std::size_t count = mesh.particles.size();
  put_u32(sim, landscape_at, static_cast<std::uint32_t>(landscape == before ? count : std::min(landscape, count)));
  const auto first = std::find_if(mesh.pinch_flags.begin(), mesh.pinch_flags.end(), [](auto f) { return f != 0; });
  if (first == mesh.pinch_flags.end()) return;
  const auto last = std::find_if(mesh.pinch_flags.rbegin(), mesh.pinch_flags.rend(), [](auto f) { return f != 0; });
  put_u16(sim, field(k_sim, "minPinchedParticleIndex"),
          static_cast<std::uint16_t>(first - mesh.pinch_flags.begin()));
  put_u16(sim, field(k_sim, "maxPinchedParticleIndex"),
          static_cast<std::uint16_t>(mesh.pinch_flags.rend() - last - 1));
}

const SetRef* first_set(const SimCloth& cloth, std::string_view class_name) {
  const auto found = std::find_if(cloth.sets.begin(), cloth.sets.end(),
                                  [&](const SetRef& set) { return set.class_name == class_name; });
  return found == cloth.sets.end() ? nullptr : &*found;
}

bool set_bend_row(HknpPackObject& object, const SetShape& shape, std::size_t at,
                  const std::array<std::size_t, 4>& corners, const std::vector<Vec3>& positions,
                  const Vec3& normal_a, float painted, const std::vector<Particle>& particles) {
  const auto geometry = bend_geometry(positions[corners[0]], positions[corners[1]], positions[corners[2]],
                                      positions[corners[3]], normal_a);
  if (!geometry) return false;
  constexpr std::array<std::string_view, 4> k_weights{"weightA", "weightB", "weightC", "weightD"};
  for (std::size_t i = 0; i < 4; ++i) {
    put_f32(object, at + field(shape.element, k_weights[i]), geometry->weights[i]);
    put_u16(object, at + field(shape.element, k_bend_members[i]), static_cast<std::uint16_t>(corners[i]));
  }
  put_f32(object, at + field(shape.element, "restCurvature"), geometry->curvature);
  const float factor = mass_factor(object, shape, at, particles);
  if (!(factor > 0.0f)) return false;
  put_f32(object, at + field(shape.element, "bendStiffness"), painted / factor);
  return true;
}

void split_links(HknpPackfile& pack, const SimCloth& cloth, const Triangle& corners, std::size_t added,
                 const std::vector<Particle>& particles, const std::vector<Vec3>& positions) {
  const SetRef* set = first_set(cloth, k_standard);
  if (!set) return;
  auto& object = pack.objects[set->object];
  const auto shape = *set_shape(k_standard);
  const auto rows = elements_of(object, shape);
  if (rows.count == 0) return;
  float sum = 0.0f;
  std::size_t known = 0;
  for (std::size_t i = 0; i < rows.count; ++i) {
    const std::size_t at = rows.offset + rows.size * i;
    const float factor = mass_factor(object, shape, at, particles);
    if (!(factor > 0.0f)) continue;
    sum += get_f32(object, at + field(shape.element, "stiffness")) * factor;
    ++known;
  }
  if (known == 0) return;
  const float painted = sum / static_cast<float>(known);
  for (const auto corner : corners) {
    const std::size_t at = append_element(object, shape, std::vector<std::byte>(rows.size));
    put_u16(object, at + field(shape.element, "particleA"), corner);
    put_u16(object, at + field(shape.element, "particleB"), static_cast<std::uint16_t>(added));
    put_f32(object, at + field(shape.element, "restLength"), length(minus(positions[corner], positions[added])));
    put_f32(object, at + field(shape.element, "stiffness"),
            painted / mass_factor(object, shape, at, particles));
  }
}

void split_local_range(HknpPackfile& pack, const SimCloth& cloth, const Triangle& corners, std::size_t added,
                       std::uint16_t reference_vertex) {
  for (const auto& set : cloth.sets) {
    if (set.class_name != k_local) continue;
    auto& object = pack.objects[set.object];
    const auto shape = *set_shape(k_local);
    const auto rows = elements_of(object, shape);
    std::vector<std::byte> copy;
    float sum = 0.0f;
    std::size_t found = 0;
    for (std::size_t i = 0; i < rows.count; ++i) {
      const std::size_t at = rows.offset + rows.size * i;
      const auto particle = get_u16(object, at + field(shape.element, "particleIndex"));
      if (!has(corners, particle)) continue;
      const auto first = object.bytes.begin() + static_cast<std::ptrdiff_t>(at);
      copy.assign(first, first + static_cast<std::ptrdiff_t>(rows.size));
      sum += get_f32(object, at + field(shape.element, "maximumDistance"));
      ++found;
    }
    if (found == 0) continue;
    const std::size_t at = append_element(object, shape, copy);
    put_u16(object, at + field(shape.element, "particleIndex"), static_cast<std::uint16_t>(added));
    put_u16(object, at + field(shape.element, "referenceVertex"), reference_vertex);
    put_f32(object, at + field(shape.element, "maximumDistance"), sum / static_cast<float>(found));
  }
}

void split_bends(HknpPackfile& pack, const SimCloth& cloth, const Triangle& corners, std::size_t added,
                 const std::vector<Particle>& particles, const std::vector<Vec3>& positions,
                 const std::vector<Triangle>& triangles) {
  for (const auto& set : cloth.sets) {
    if (set.class_name != k_bend) continue;
    auto& object = pack.objects[set.object];
    const auto shape = *set_shape(k_bend);
    const auto rows = elements_of(object, shape);
    std::set<std::size_t> gone;
    for (std::size_t i = 0; i < rows.count; ++i) {
      const std::size_t at = rows.offset + rows.size * i;
      std::array<std::size_t, 4> row{};
      for (std::size_t k = 0; k < 4; ++k) row[k] = get_u16(object, at + field(shape.element, k_bend_members[k]));
      if (!has(corners, row[2]) || !has(corners, row[3])) continue;
      const std::size_t wing = has(corners, row[0]) ? 0 : (has(corners, row[1]) ? 1 : 4);
      if (wing == 4) continue;
      const float painted = get_f32(object, at + field(shape.element, "bendStiffness")) *
                            mass_factor(object, shape, at, particles);
      row[wing] = added;
      const auto holder = std::find_if(triangles.begin(), triangles.end(), [&](const Triangle& t) {
        return has(t, row[0]) && has(t, row[2]) && has(t, row[3]);
      });
      if (holder == triangles.end() || !set_bend_row(object, shape, at, row, positions,
                                                     face_normal(positions, *holder), painted, particles)) {
        gone.insert(i);
      }
    }
    if (!gone.empty()) keep_elements(object, shape, gone);
  }
}

void set_pointers(HknpPackObject& object, std::size_t at, const std::vector<std::size_t>& targets) {
  const auto old = array_of(object, at, 8);
  std::erase_if(object.global, [&](const auto& fixup) {
    return fixup.source >= old.offset && fixup.source < old.offset + 8 * old.count;
  });
  set_flat_array(object, at, 8, std::vector<std::byte>(targets.size() * 8));
  const auto now = array_of(object, at, 8);
  for (std::size_t i = 0; i < targets.size(); ++i) {
    object.global.push_back(
        {static_cast<std::uint32_t>(now.offset + 8 * i), static_cast<std::uint32_t>(targets[i])});
  }
}

struct CollidableLists {
  std::vector<std::size_t> objects;
  std::vector<std::vector<std::byte>> transforms;
  std::vector<std::vector<std::byte>> offsets;
  std::vector<std::vector<std::byte>> pinching;
};

constexpr std::string_view k_instances = "perInstanceCollidables";
constexpr std::string_view k_transforms = "collidableTransformMap.transformIndices";
constexpr std::string_view k_offsets = "collidableTransformMap.offsets";
constexpr std::string_view k_pinching = "collidablePinchingDatas";

CollidableLists read_collidables(const HknpPackObject& sim) {
  CollidableLists out;
  out.objects = pointer_array(sim, field(k_sim, k_instances));
  const auto rows = [&](std::string_view member, std::size_t size) {
    const auto ref = array_of(sim, field(k_sim, member), size);
    if (ref.count != out.objects.size()) {
      throw std::invalid_argument("this cloth keeps its collidable lists at different lengths");
    }
    std::vector<std::vector<std::byte>> list;
    for (std::size_t i = 0; i < ref.count; ++i) {
      const auto first = sim.bytes.begin() + static_cast<std::ptrdiff_t>(ref.offset + size * i);
      list.emplace_back(first, first + static_cast<std::ptrdiff_t>(size));
    }
    return list;
  };
  out.transforms = rows(k_transforms, 4);
  out.offsets = rows(k_offsets, 64);
  out.pinching = rows(k_pinching, class_size("hclSimClothDataCollidablePinchingData"));
  return out;
}

void write_collidables(HknpPackObject& sim, const CollidableLists& lists) {
  const auto flat = [&](std::string_view member, std::size_t size, const std::vector<std::vector<std::byte>>& list) {
    std::vector<std::byte> bytes;
    for (const auto& row : list) bytes.insert(bytes.end(), row.begin(), row.end());
    set_flat_array(sim, field(k_sim, member), size, bytes);
  };
  set_pointers(sim, field(k_sim, k_instances), lists.objects);
  flat(k_transforms, 4, lists.transforms);
  flat(k_offsets, 64, lists.offsets);
  flat(k_pinching, class_size("hclSimClothDataCollidablePinchingData"), lists.pinching);
  std::size_t free = 0;
  const auto particles = array_of(sim, field(k_sim, "particleDatas"), class_size("hclSimClothDataParticleData"));
  const std::size_t inverse_at = field("hclSimClothDataParticleData", "invMass");
  for (std::size_t i = 0; i < particles.count; ++i) {
    if (get_f32(sim, particles.offset + class_size("hclSimClothDataParticleData") * i + inverse_at) != 0.0f) ++free;
  }
  put_u32(sim, field(k_sim, "maxCollisionPairs"), static_cast<std::uint32_t>(free * lists.objects.size()));
}

bool referenced(const HknpPackfile& pack, std::size_t index) {
  for (std::size_t i = 0; i < pack.objects.size(); ++i) {
    if (i == index) continue;
    for (const auto& fixup : pack.objects[i].global) {
      if (fixup.object == index) return true;
    }
  }
  return false;
}

void remove_object(HknpPackfile& pack, std::size_t index) {
  pack.objects.erase(pack.objects.begin() + static_cast<std::ptrdiff_t>(index));
  for (auto& object : pack.objects) {
    for (auto& fixup : object.global) {
      if (fixup.object > index) --fixup.object;
    }
  }
}

// Declaring a bone as read that a state does not need is harmless; missing one is not.
void declare_bone_read(HknpPackfile& pack, std::size_t bone) {
  const std::size_t access_size = class_size("hclClothStateTransformSetAccess");
  const std::size_t tracker_size = class_size("hclTransformSetUsageTransformTracker");
  for (const std::size_t state : find_objects(pack, "hclClothState")) {
    auto& object = pack.objects[state];
    const auto access = array_of(object, field("hclClothState", "usedTransformSets"), access_size);
    for (std::size_t a = 0; a < access.count; ++a) {
      const std::size_t list = access.offset + access_size * a +
                               field("hclClothStateTransformSetAccess",
                                     "transformSetUsage.perComponentTransformTrackers");
      const auto trackers = array_of(object, list, tracker_size);
      if (trackers.count == 0) continue;
      for (const std::string_view member : {"read", "readBeforeWrite"}) {
        const std::size_t at = trackers.offset + field("hclTransformSetUsageTransformTracker", member);
        const auto words = array_of(object, at, 4);
        if (bone / 32 >= words.count) continue;
        const std::size_t word = words.offset + 4 * (bone / 32);
        put_u32(object, word, get_u32(object, word) | (1U << (bone % 32)));
      }
    }
  }
}

}  // namespace

void add_bend(HknpPackfile& pack, const SimCloth& cloth, std::size_t set_object, std::size_t a, std::size_t b,
              float painted) {
  const auto particles = read_particles(pack, cloth);
  const auto positions = read_pose(pack, cloth);
  const auto indices = read_u16s(pack.objects[cloth.object], field(k_sim, "triangleIndices"));
  std::vector<Triangle> triangles;
  for (std::size_t i = 0; i + 2 < indices.size(); i += 3) {
    const Triangle t{indices[i], indices[i + 1], indices[i + 2]};
    if (std::any_of(t.begin(), t.end(), [&](auto p) { return p >= positions.size(); })) {
      throw std::invalid_argument("a cloth triangle names a missing particle");
    }
    triangles.push_back(t);
  }
  auto& object = pack.objects[set_object];
  const auto shape = *set_shape(k_bend);
  const auto rows = elements_of(object, shape);
  for (std::size_t i = 0; i < rows.count; ++i) {
    const std::size_t at = rows.offset + rows.size * i;
    const auto x = get_u16(object, at + field(shape.element, "particleA"));
    const auto y = get_u16(object, at + field(shape.element, "particleB"));
    if ((x == a && y == b) || (x == b && y == a)) throw std::invalid_argument("these particles already have a bend");
  }
  for (const auto& first : triangles) {
    if (!has(first, a) || has(first, b)) continue;
    for (const auto& second : triangles) {
      if (!has(second, b) || has(second, a)) continue;
      std::vector<std::size_t> edge;
      for (const auto p : first) {
        if (has(second, p)) edge.push_back(p);
      }
      if (edge.size() != 2) continue;
      const std::size_t at = append_element(object, shape, std::vector<std::byte>(rows.size));
      if (!set_bend_row(object, shape, at, {a, b, edge[0], edge[1]}, positions, face_normal(positions, first),
                        painted, particles)) {
        throw std::invalid_argument("these triangles cannot carry a bend: they are flat lines or fully pinned");
      }
      return;
    }
  }
  throw std::invalid_argument("a bend needs two particles facing each other across a shared triangle edge");
}

void add_particle(HknpPackfile& pack, const SimCloth& cloth, std::size_t triangle) {
  require_editable(pack, cloth);
  MeshData mesh = read_mesh(pack, cloth);
  if (triangle >= mesh.triangles.size()) throw std::invalid_argument("triangle is out of range");
  const std::size_t added = mesh.particles.size();
  if (added >= 0xFFFF) throw std::invalid_argument("the cloth has no room for another particle");
  const Triangle corners = mesh.triangles[triangle];
  const auto before_particles = mesh.particles;
  const auto before_triangles = mesh.triangles;
  const auto before_positions = mesh.positions;

  Particle particle;
  Vec3 position{};
  std::uint32_t mask = 0;
  float free_mass = 0.0f;
  std::size_t free = 0;
  for (const auto c : corners) {
    const auto& corner = mesh.particles[c];
    if (corner.inverse_mass != 0.0f) {
      free_mass += corner.mass;
      ++free;
    }
    particle.radius += corner.radius / 3.0f;
    particle.friction += corner.friction / 3.0f;
    position = plus(position, scaled(mesh.positions[c], 1.0f / 3.0f));
    if (c < mesh.collision_masks.size()) mask |= mesh.collision_masks[c];
  }
  if (free == 0) {
    for (const auto& other : mesh.particles) {
      if (other.inverse_mass != 0.0f) {
        free_mass += other.mass;
        ++free;
      }
    }
  }
  if (free == 0) throw std::invalid_argument("no free particle to take a mass from");
  particle.mass = free_mass / static_cast<float>(free);
  particle.inverse_mass = 1.0f / particle.mass;

  const std::size_t skin = only_object(pack, "hclObjectSpaceSkinPNOperator");
  auto vertices = read_full_skin(pack, skin, mesh.reference_count);
  const auto models = bind_models(pack, skin);
  SkinVertex vertex;
  std::map<std::uint16_t, float> weights;
  for (const auto c : corners) {
    const auto& source = vertices.at(mesh.reference_of[c]);
    vertex.position = plus(vertex.position, scaled(source.position, 1.0f / 3.0f));
    vertex.normal = plus(vertex.normal, source.normal);
    for (const auto& w : source.weights) weights[w.bone] += w.weight / 3.0f;
  }
  vertex.normal = normalized(vertex.normal);
  for (const auto& [bone, weight] : weights) vertex.weights.push_back({bone, weight});
  std::sort(vertex.weights.begin(), vertex.weights.end(),
            [](const Weight& x, const Weight& y) { return x.weight > y.weight; });
  if (vertex.weights.size() > 4) vertex.weights.resize(4);
  const auto reference = static_cast<std::uint16_t>(mesh.reference_count);
  vertices.push_back(vertex);

  mesh.particles.push_back(particle);
  mesh.positions.push_back(position);
  mesh.reference_of.push_back(reference);
  ++mesh.reference_count;
  if (!mesh.collision_masks.empty()) mesh.collision_masks.push_back(mask);
  if (!mesh.pinch_flags.empty()) mesh.pinch_flags.push_back(mesh.pinch_flags.at(corners[0]));
  const auto last = static_cast<std::uint16_t>(added);
  mesh.triangles[triangle] = {corners[0], corners[1], last};
  mesh.triangles.push_back({corners[1], corners[2], last});
  mesh.triangles.push_back({corners[2], corners[0], last});

  write_skin(pack, skin, vertices, models);
  for (const std::size_t op : find_objects(pack, "hclSimpleMeshBoneDeformOperator")) {
    auto bones = read_deform(pack, op, before_positions, before_triangles);
    for (auto& bone : bones) {
      if (bone.triangle != triangle) continue;
      const Vec3 origin{static_cast<float>(bone.model.m[0][3]), static_cast<float>(bone.model.m[1][3]),
                        static_cast<float>(bone.model.m[2][3])};
      bone.triangle = static_cast<std::uint32_t>(nearest_triangle(
          mesh.positions, mesh.triangles, {triangle, mesh.triangles.size() - 2, mesh.triangles.size() - 1}, origin));
    }
    write_deform(pack, op, bones, mesh.positions, mesh.triangles);
  }
  write_mesh(pack, cloth, mesh);
  write_particle_extras(pack, cloth, mesh, added);
  split_links(pack, cloth, corners, added, mesh.particles, mesh.positions);
  split_local_range(pack, cloth, corners, added, reference);
  split_bends(pack, cloth, corners, added, mesh.particles, mesh.positions, mesh.triangles);
}

void remove_particles(HknpPackfile& pack, const SimCloth& cloth, const std::set<std::size_t>& gone) {
  require_editable(pack, cloth);
  const MeshData old = read_mesh(pack, cloth);
  const bool copies = pack.objects.at(cloth.map_op).class_name == "hclCopyVerticesOperator";

  std::vector<std::size_t> renumbered(old.particles.size(), k_none);
  MeshData mesh;
  for (std::size_t i = 0; i < old.particles.size(); ++i) {
    if (gone.contains(i)) continue;
    renumbered[i] = mesh.particles.size();
    mesh.particles.push_back(old.particles[i]);
    mesh.positions.push_back(old.positions[i]);
    mesh.reference_of.push_back(copies ? static_cast<std::uint16_t>(renumbered[i]) : old.reference_of[i]);
    if (i < old.collision_masks.size()) mesh.collision_masks.push_back(old.collision_masks[i]);
    if (i < old.pinch_flags.size()) mesh.pinch_flags.push_back(old.pinch_flags[i]);
  }
  mesh.reference_count = copies ? mesh.particles.size() : old.reference_count;

  std::vector<std::size_t> triangle_of(old.triangles.size(), k_none);
  std::set<std::size_t> covered;
  for (std::size_t i = 0; i < old.triangles.size(); ++i) {
    const auto& t = old.triangles[i];
    if (std::any_of(t.begin(), t.end(), [&](auto p) { return gone.contains(p); })) continue;
    triangle_of[i] = mesh.triangles.size();
    Triangle next{};
    for (std::size_t k = 0; k < 3; ++k) {
      next[k] = static_cast<std::uint16_t>(renumbered[t[k]]);
      covered.insert(next[k]);
    }
    mesh.triangles.push_back(next);
  }
  if (mesh.triangles.empty()) throw std::invalid_argument("the cloth must keep at least one triangle");
  if (covered.size() != mesh.particles.size()) {
    throw std::invalid_argument("this would leave a particle outside every triangle; remove that one too");
  }

  for (const auto& set : cloth.sets) {
    auto& object = pack.objects[set.object];
    const auto shape = *set_shape(set.class_name);
    const auto rows = elements_of(object, shape);
    const auto members = particle_members(set.class_name);
    std::set<std::size_t> dropped;
    for (std::size_t i = 0; i < rows.count; ++i) {
      const std::size_t at = rows.offset + rows.size * i;
      for (const auto member : members) {
        const std::size_t where = at + field(shape.element, member);
        const std::size_t particle = get_u16(object, where);
        if (particle >= renumbered.size() || renumbered[particle] == k_none) {
          dropped.insert(i);
          continue;
        }
        put_u16(object, where, static_cast<std::uint16_t>(renumbered[particle]));
      }
      if (set.class_name == k_local && copies && !dropped.contains(i)) {
        const std::size_t where = at + field(shape.element, "referenceVertex");
        const std::size_t vertex = get_u16(object, where);
        if (vertex < renumbered.size() && renumbered[vertex] != k_none) {
          put_u16(object, where, static_cast<std::uint16_t>(renumbered[vertex]));
        } else {
          dropped.insert(i);
        }
      }
    }
    if (dropped.size() == rows.count && rows.count > 0) {
      throw std::invalid_argument("this would empty the constraint set " + set.name);
    }
    if (!dropped.empty()) keep_elements(object, shape, dropped);
  }

  if (copies) {
    const std::size_t skin = only_object(pack, "hclObjectSpaceSkinPNOperator");
    const auto vertices = read_full_skin(pack, skin, old.reference_count);
    const auto models = bind_models(pack, skin);
    std::vector<SkinVertex> kept;
    kept.reserve(mesh.particles.size());
    for (std::size_t i = 0; i < old.particles.size(); ++i) {
      if (gone.contains(i))
        continue;
      if (i < old.reference_of.size() && old.reference_of[i] < vertices.size()) {
        kept.push_back(vertices[old.reference_of[i]]);
      }
    }
    write_skin(pack, skin, kept, models);
    auto& copy_op = pack.objects.at(cloth.map_op);
    put_u32(copy_op, field("hclCopyVerticesOperator", "startVertexIn"), 0);
    put_u32(copy_op, field("hclCopyVerticesOperator", "startVertexOut"), 0);
  }
  std::vector<std::size_t> all(mesh.triangles.size());
  for (std::size_t i = 0; i < all.size(); ++i) all[i] = i;
  for (const std::size_t op : find_objects(pack, "hclSimpleMeshBoneDeformOperator")) {
    auto bones = read_deform(pack, op, old.positions, old.triangles);
    for (auto& bone : bones) {
      const std::size_t kept = triangle_of[bone.triangle];
      const Vec3 origin{static_cast<float>(bone.model.m[0][3]), static_cast<float>(bone.model.m[1][3]),
                        static_cast<float>(bone.model.m[2][3])};
      bone.triangle = static_cast<std::uint32_t>(
          kept != k_none ? kept : nearest_triangle(mesh.positions, mesh.triangles, all, origin));
    }
    write_deform(pack, op, bones, mesh.positions, mesh.triangles);
  }
  write_mesh(pack, cloth, mesh);
  write_particle_extras(pack, cloth, mesh, old.particles.size());
}

void add_capsule(HknpPackfile& pack, const SimCloth& cloth, std::size_t source_object) {
  const auto source = read_collidable(pack, source_object);
  if (!source.capsule) throw std::invalid_argument("only a capsule can be copied");
  auto lists = read_collidables(pack.objects[cloth.object]);
  const std::size_t count = lists.objects.size();
  if (count >= 32) throw std::invalid_argument("a cloth can collide with at most 32 shapes");

  std::optional<std::size_t> owner;
  std::size_t slot = 0;
  for (const auto& other : find_sim_cloths(pack)) {
    const auto used = pointer_array(pack.objects[other.object], field(k_sim, k_instances));
    const auto it = std::find(used.begin(), used.end(), source_object);
    if (it != used.end()) {
      owner = other.object;
      slot = static_cast<std::size_t>(it - used.begin());
      break;
    }
  }
  if (!owner) throw std::invalid_argument("no sim cloth uses that capsule, so it has no bone to copy");
  const auto from = read_collidables(pack.objects[*owner]);
  const std::uint32_t set_index =
      get_u32(pack.objects[*owner], field(k_sim, "collidableTransformMap.transformSetIndex"));
  const std::uint32_t current_set =
      get_u32(pack.objects[cloth.object], field(k_sim, "collidableTransformMap.transformSetIndex"));
  if (!lists.objects.empty() && current_set != set_index) {
    throw std::invalid_argument("that capsule uses a different transform set than this cloth's existing collidables");
  }

  pack.objects.push_back(HknpPackObject(pack.objects.at(source.shape)));
  const std::size_t shape = pack.objects.size() - 1;
  pack.objects.push_back(HknpPackObject(pack.objects.at(source_object)));
  for (auto& fixup : pack.objects.back().global) {
    if (fixup.source == field("hclCollidable", "shape")) fixup.object = static_cast<std::uint32_t>(shape);
  }

  lists.objects.push_back(pack.objects.size() - 1);
  lists.transforms.push_back(from.transforms[slot]);
  lists.offsets.push_back(from.offsets[slot]);
  lists.pinching.push_back(from.pinching[slot]);
  auto& sim = pack.objects[cloth.object];
  put_u32(sim, field(k_sim, "collidableTransformMap.transformSetIndex"), set_index);
  const auto masks = array_of(sim, field(k_sim, "staticCollisionMasks"), 4);
  const auto particles = read_particles(pack, cloth);
  bool any = false;
  for (std::size_t i = 0; i < masks.count; ++i) any = any || get_u32(sim, masks.offset + 4 * i) != 0;
  for (std::size_t i = 0; i < masks.count && i < particles.size(); ++i) {
    const std::uint32_t mask = get_u32(sim, masks.offset + 4 * i);
    if (any ? mask != 0 : particles[i].inverse_mass != 0.0f) {
      put_u32(sim, masks.offset + 4 * i, mask | (1U << count));
    }
  }
  write_collidables(sim, lists);
  std::uint32_t bone = 0;
  for (std::size_t i = 0; i < 4; ++i) bone |= std::to_integer<std::uint32_t>(from.transforms[slot][i]) << (8 * i);
  declare_bone_read(pack, bone);
}

void remove_capsule(HknpPackfile& pack, const SimCloth& cloth, std::size_t object) {
  auto lists = read_collidables(pack.objects[cloth.object]);
  const auto it = std::find(lists.objects.begin(), lists.objects.end(), object);
  if (it == lists.objects.end()) throw std::invalid_argument("this cloth does not collide with that shape");
  const auto slot = static_cast<std::size_t>(it - lists.objects.begin());
  const std::size_t shape = read_collidable(pack, object).shape;
  const auto drop = [slot](auto& list) { list.erase(list.begin() + static_cast<std::ptrdiff_t>(slot)); };
  drop(lists.objects);
  drop(lists.transforms);
  drop(lists.offsets);
  drop(lists.pinching);

  auto& sim = pack.objects[cloth.object];
  const auto masks = array_of(sim, field(k_sim, "staticCollisionMasks"), 4);
  const std::uint32_t low = (1U << slot) - 1U;
  for (std::size_t i = 0; i < masks.count; ++i) {
    const std::uint32_t mask = get_u32(sim, masks.offset + 4 * i);
    put_u32(sim, masks.offset + 4 * i, (mask & low) | ((mask >> 1U) & ~low));
  }
  write_collidables(sim, lists);

  if (referenced(pack, object)) return;
  remove_object(pack, object);
  const std::size_t moved = shape > object ? shape - 1 : shape;
  if (moved < pack.objects.size() && !referenced(pack, moved)) remove_object(pack, moved);
}

}  // namespace fo4::cloth::detail
