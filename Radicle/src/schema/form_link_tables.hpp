#pragma once

#include <cstdint>
#include <span>

namespace fo4 {

struct StructuredFormIdSlot {
  std::uint32_t signature;
  std::uint16_t offset;
  std::uint16_t min_size;
};

struct UnclaimedLinkPair {
  const char* record;
  const char* subrecord;
};

std::span<const std::uint32_t> generated_formid_subrecords();
std::span<const StructuredFormIdSlot> generated_structured_formids();
std::span<const UnclaimedLinkPair> generated_unclaimed_link_allowlist();

}  // namespace fo4
