#pragma once

#include "fo4/schema/record_flags.hpp"
#include "fo4/schema/scalar.hpp"

#include <span>

namespace fo4::schema {

std::span<const ScalarFieldDescriptor> generated_scalar_fields();
std::span<const CountedArrayDescriptor> generated_counted_arrays();
std::span<const SubrecordGroupDescriptor> generated_subrecord_groups();
std::span<const RecordFlagDescriptor> generated_record_flags();

}  // namespace fo4::schema
