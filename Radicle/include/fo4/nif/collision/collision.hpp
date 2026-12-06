#pragma once

#include "fo4/nif/nif.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::nif {

inline constexpr std::string_view k_physics_system_type = "bhkPhysicsSystem";
inline constexpr std::string_view k_ragdoll_system_type = "bhkRagdollSystem";

inline bool is_collision_system_type(std::string_view type) {
  return type == k_physics_system_type || type == k_ragdoll_system_type;
}

struct CollisionOwner {
  std::int32_t owner{-1};
  std::uint16_t flags{0};
  std::int32_t system_ref{-1};
  std::uint32_t body_id{0};
  std::int32_t target{-1};
  std::int32_t target_node{-1};
};

struct CollisionBlob {
  std::uint32_t block{0};
  std::string type;
  std::vector<std::byte> bytes;
  std::int32_t owner{-1};
  std::uint16_t flags{0};
  std::int32_t system_ref{-1};
  std::uint32_t body_id{0};
  std::int32_t target{-1};
  std::int32_t target_node{-1};
  std::vector<CollisionOwner> owners;
};

struct CollisionObject {
  std::uint32_t block{0};
  std::int32_t target{-1};
  std::uint16_t flags{0};
  std::int32_t system{-1};
  std::uint32_t body_id{0};
};

std::vector<CollisionBlob> read_collision_blobs(const NifFile& nif);
CollisionObject read_collision_object(const NifFile& nif, std::uint32_t block);

}
