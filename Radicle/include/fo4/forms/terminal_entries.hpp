#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/schema/localized_fields.hpp"

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace fo4::forms {

enum class TerminalEntriesWrite {
  written,
  record_missing,
  unsupported_record,
  too_many_entries,
  invalid_text,
  localization_mismatch,
  unknown_source,
  unknown_submenu,
  unexpected_layout,
};

// Constraint: from names the body text, counting from 0 in the record as it is now, whose CTDA, CIS1 and CIS2 rows move with this entry; an empty from starts with no conditions.
struct TerminalBodyEntry {
  schema::LocalizedString text;
  std::optional<std::size_t> from;
};

// Constraint: from names the menu item whose conditions move with this entry, as for TerminalBodyEntry; an empty image or submenu writes no VNAM or TNAM.
struct TerminalMenuEntry {
  schema::LocalizedString text;
  std::optional<schema::LocalizedString> response;
  std::optional<schema::LocalizedString> display;
  std::uint8_t type{0};
  std::uint16_t id{0};
  std::string image;
  std::optional<FormKey> submenu;
  std::optional<std::size_t> from;
};

// Constraint: an empty header or welcome removes NAM0 or WNAM; a present one is written after EDID, VMAD, OBND and PTRN, with WNAM after NAM0.
struct TerminalEntries {
  std::optional<schema::LocalizedString> header;
  std::optional<schema::LocalizedString> welcome;
  std::vector<TerminalBodyEntry> body;
  std::vector<TerminalMenuEntry> items;
};

// Constraint: replaces NAM0, WNAM and every BSIZ, BTXT, ISIZ and menu item row (ITXT, RNAM, ANAM, ITID, UNAM, VNAM, TNAM) of a TERM, with each entry's conditions taken from its from row; a BSIZ or ISIZ is written for a non-empty list and kept at 0 for an empty one that had it. Body and menu text must be non-empty, a response or display text may be empty only inline, and every text must be an id in a localized plugin and NUL-free inline text otherwise. Subrecords after the last row that belong to neither list are kept after the rewritten rows; a block row after one of them is refused as an unexpected layout. A refusal changes nothing.
TerminalEntriesWrite set_terminal_entries(Plugin& plugin, const FormKey& record_key, const TerminalEntries& entries);

}  // namespace fo4::forms
