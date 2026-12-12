#pragma once

#include "fo4/plugin_core/container.hpp"

#include <cstddef>

namespace fo4 {

enum class StructEditStatus {
  updated,
  unchanged,
  record_missing,
  subrecord_missing,
  unsupported,
};

// Invariant: only the optional structs xedit_optional_structs() lists can be reset; ordinal counts that signature within the record.
bool can_reset_record_struct(const Plugin& plugin, const FormKey& record_key, Signature subrecord, std::size_t ordinal);
StructEditStatus reset_record_struct(Plugin& plugin, const FormKey& record_key, Signature subrecord, std::size_t ordinal);

// Invariant: only the decider-less subrecord unions in struct_edit.cpp can change member; previous steps backwards and both wrap.
bool can_change_record_union_member(const Plugin& plugin, const FormKey& record_key, Signature subrecord, std::size_t ordinal);
StructEditStatus change_record_union_member(Plugin& plugin, const FormKey& record_key, Signature subrecord,
                                            std::size_t ordinal, bool previous);

}  // namespace fo4
