#pragma once

#include "fo4/hkx/packfile.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string_view>

namespace fo4::hkx {

// Invariant: both platforms use little-endian 8-byte pointers; PS4 reuses a base class's tail padding and PC does not.
enum class HkxPlatform : std::uint8_t { Pc, Ps4 };

enum class HkxPlatformMemberKind : std::uint8_t { Plain, Struct, Array, RelArray, Opaque };

struct HkxPlatformMember {
  std::uint32_t pc;
  std::uint32_t ps4;
  std::uint32_t pc_width;
  std::uint32_t ps4_width;
  std::uint32_t count;
  HkxPlatformMemberKind kind;
  std::string_view element;
  std::uint32_t element_size;
};

struct HkxPlatformClass {
  std::string_view name;
  std::uint32_t signature;
  std::uint32_t pc_size;
  std::uint32_t ps4_size;
  bool differs;
  std::span<const HkxPlatformMember> members;
};

// Invariant: sorted by name; a class whose layout on either platform is not decided by the metadata is absent.
std::span<const HkxPlatformClass> platform_classes();

// True when the bytes are a packfile whose layout rules say it was written for PS4.
bool is_ps4_packfile(std::span<const std::byte> bytes) noexcept;

// Constraint: hk_2014.1.0-r1 only; a class absent from platform_classes(), a signature that differs, or data the table does not describe is refused, never guessed.
// Invariant: bytes is empty unless the status is Ok; a file already in the target layout comes back unchanged with relaid_out false.
HkxPackfileConversion convert_packfile_platform(std::span<const std::byte> bytes, HkxPlatform target);

}  // namespace fo4::hkx
