#include "write_blocks.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <vector>

namespace fo4::nif::write_detail {
namespace {

constexpr std::uint32_t k_node_flags = 14;
constexpr std::uint16_t k_collision_owner_flags = 0x80;

void put_float(Bytes& out, float value) {
  append_int(out, std::bit_cast<std::uint32_t>(value));
}

void append_transform(Bytes& out, const Transform& xf) {
  for (const float value : xf.t)
    put_float(out, value);
  for (const float value : xf.r)
    put_float(out, value);
  put_float(out, xf.s);
}

}  // namespace

Bytes ni_node(const Transform& xf, std::int32_t name, const std::vector<std::int32_t>& extras,
              const std::vector<std::int32_t>& children, std::int32_t collision) {
  Bytes out;
  append_int(out, name);
  append_int(out, static_cast<std::uint32_t>(extras.size()));
  for (const auto extra : extras)
    append_int(out, extra);
  append_int(out, std::int32_t{-1});
  append_int(out, k_node_flags);
  append_transform(out, xf);
  append_int(out, collision);
  append_int(out, static_cast<std::uint32_t>(children.size()));
  for (const auto child : children)
    append_int(out, child);
  return out;
}

Bytes bsx_block(std::int32_t name, std::uint32_t flags) {
  Bytes out;
  append_int(out, name);
  append_int(out, flags);
  return out;
}

Bytes collision_object_block(std::int32_t physics_block) {
  Bytes out;
  append_int(out, std::int32_t{0});
  append_int(out, k_collision_owner_flags);
  append_int(out, physics_block);
  append_int(out, std::uint32_t{0});
  return out;
}

Bytes physics_system_block(const Bytes& packfile) {
  Bytes out;
  append_int(out, static_cast<std::uint32_t>(packfile.size()));
  out.insert(out.end(), packfile.begin(), packfile.end());
  return out;
}

}  // namespace fo4::nif::write_detail
