#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/nif/havok/hknp_packfile.hpp"

namespace fo4::cloth::detail {

using fo4::nif::HknpPackfile;
using fo4::nif::HknpPackObject;

inline constexpr std::size_t k_none = fo4::nif::k_no_object;

using Vec3 = std::array<float, 3>;
using Vec4 = std::array<float, 4>;

// Constraint: offsets come from the generated Havok class tables; a dotted path walks embedded structs.
std::size_t field(std::string_view class_name, std::string_view path);
std::size_t class_size(std::string_view class_name);

std::uint8_t get_u8(const HknpPackObject& object, std::size_t at);
std::uint16_t get_u16(const HknpPackObject& object, std::size_t at);
std::uint32_t get_u32(const HknpPackObject& object, std::size_t at);
float get_f32(const HknpPackObject& object, std::size_t at);
Vec3 get_vec3(const HknpPackObject& object, std::size_t at);

void put_u16(HknpPackObject& object, std::size_t at, std::uint16_t value);
void put_u32(HknpPackObject& object, std::size_t at, std::uint32_t value);
void put_f32(HknpPackObject& object, std::size_t at, float value);
void put_vec4(HknpPackObject& object, std::size_t at, const Vec4& value);

std::string get_string(const HknpPackObject& object, std::size_t at);

struct ArrayRef {
  std::size_t offset{0};
  std::size_t count{0};
};

// Invariant: every element of the returned range lies inside the object.
ArrayRef array_of(const HknpPackObject& object, std::size_t at, std::size_t element_size);

// Invariant: entries are object indices, k_none for a null pointer.
std::vector<std::size_t> pointer_array(const HknpPackObject& object, std::size_t at);

std::optional<std::size_t> pointer_at(const HknpPackObject& object, std::size_t at);

// Requires a flat array whose elements hold no pointers; later payloads move and their fixups follow.
void set_flat_array(HknpPackObject& object, std::size_t at, std::size_t element_size,
                    const std::vector<std::byte>& bytes);

struct SetRef {
  std::size_t object{k_none};
  std::string class_name;
  std::string name;
};

struct SimCloth {
  std::size_t object{k_none};
  std::size_t simulate_op{k_none};
  std::size_t move_op{k_none};
  std::size_t map_op{k_none};
  std::size_t pose{k_none};
  std::size_t reference_vertices{0};
  std::vector<SetRef> sets;
  std::vector<std::size_t> collidables;
};

std::vector<SimCloth> find_sim_cloths(const HknpPackfile& pack);
std::vector<std::size_t> find_objects(const HknpPackfile& pack, std::string_view class_name);

struct Particle {
  float mass{0.0f};
  float inverse_mass{0.0f};
  float radius{0.0f};
  float friction{0.0f};
};

std::vector<Particle> read_particles(const HknpPackfile& pack, const SimCloth& cloth);
void write_particles(HknpPackfile& pack, const SimCloth& cloth, const std::vector<Particle>& particles);
std::vector<Vec3> read_pose(const HknpPackfile& pack, const SimCloth& cloth);
std::vector<std::uint16_t> read_u16s(const HknpPackObject& object, std::size_t at);

// Invariant: empty when the file gives no single particle-to-reference-vertex map that agrees with every pinned pair.
std::vector<std::int32_t> reference_vertex_map(const HknpPackfile& pack, const SimCloth& cloth);

struct Capsule {
  Vec3 start{};
  Vec3 end{};
  float start_radius{0.0f};
  float end_radius{0.0f};
  bool tapered{false};
};

struct Collidable {
  std::size_t object{k_none};
  std::size_t shape{k_none};
  std::string name;
  std::array<Vec4, 4> transform{};
  std::optional<Capsule> capsule;
};

Collidable read_collidable(const HknpPackfile& pack, std::size_t object);

// Requires a column-major hkTransform: three rotation columns then the translation.
Vec3 to_model_space(const std::array<Vec4, 4>& transform, const Vec3& local);

}  // namespace fo4::cloth::detail
