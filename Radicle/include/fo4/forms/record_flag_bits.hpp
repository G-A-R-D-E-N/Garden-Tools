#pragma once

#include <cstdint>

#include "fo4/core/formid.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/plugin_core/container.hpp"

namespace fo4 {

enum class RecordFlagBitStatus {
  changed,
  unchanged,
  record_missing,
  header_record,
  deleted_bit,
  target_cell_missing,
  storage_bit,
  persistent_bit_on_placed,
  not_a_named_flag,
  bit_out_of_range,
};

// Constraint: Deleted (5) and the storage bits Partial Form (14) and Compressed (18) are never editable, and Persistent (10) is not on a placed reference because it moves the reference between cell groups.
bool record_flag_bit_editable(Signature signature, std::uint32_t bit) noexcept;

// Sets or clears one named header flag bit through set_record_flags; a placed reference's base signature picks its flag table when env holds the plugin, and an unknown base selects the default table.
RecordFlagBitStatus set_record_flag_bit(Plugin& plugin, const env::Environment* env, const FormKey& record_key,
                                        std::uint32_t bit, bool value);

}  // namespace fo4
