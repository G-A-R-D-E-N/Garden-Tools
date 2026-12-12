#pragma once

#include "fo4/hkx/relayout_widths.hpp"

#include <string_view>

namespace fo4::hkx {

// Invariant: hand-written 4-byte class sizes and member offsets for the fourteen verified decode-table classes; derived from HavokClassTypes.json member lists with the BGS LayoutWalker rule, not from relayout_widths.generated.cpp or hkx_relayout_codegen.py output.
std::span<const HkxRelayoutClass> relayout_oracle_classes();

const HkxRelayoutClass* find_relayout_oracle(std::string_view class_name);

}  // namespace fo4::hkx