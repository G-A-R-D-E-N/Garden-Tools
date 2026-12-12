#pragma once

#include "fo4/environment/world.hpp"
#include "fo4/schema/vmad.hpp"

#include <cstdint>
#include <string>
#include <vector>

namespace fo4::env {

enum class PackFragmentState : std::uint8_t { no_vmad = 0, no_section = 1, unreadable = 2, present = 3 };
enum class PackFragmentKind : std::uint8_t { on_begin = 0x01, on_end = 0x02, on_change = 0x04 };

struct PackFragmentRow {
  PackFragmentKind kind{PackFragmentKind::on_begin};
  std::uint8_t unknown{0};
  std::string script, function;
};

// Invariant: rows follow the flag bits in OnBegin, OnEnd, OnChange order; script keeps the fragment script's properties.
struct PackFragments {
  PackFragmentState state{PackFragmentState::no_vmad};
  std::string failure;
  std::int32_t version{0};
  std::uint8_t flags{0};
  VmadScript script;
  std::vector<PackFragmentRow> rows;
};

PackFragments decode_pack_fragments(const Environment& env, const RecordRef& ref);

}  // namespace fo4::env
