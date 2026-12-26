#include "fo4/forms/leveled_spell.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/preflight.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>
#include <vector>

// --- merged from items/leveled_spell.cpp ---
namespace fo4::forms {
namespace {

LeveledListEntry to_list_entry(const LeveledSpellEntry& entry) {
  LeveledListEntry result;
  result.level = entry.level;
  result.reserved_before_form_id = entry.reserved_before_form_id;
  result.item = entry.spell;
  result.count = entry.count;
  result.chance_none = entry.chance_none;
  result.reserved_tail = entry.reserved_tail;
  return result;
}

LeveledSpellEntry to_spell_entry(const LeveledListEntry& entry) {
  LeveledSpellEntry result;
  result.level = entry.level;
  result.reserved_before_form_id = entry.reserved_before_form_id;
  result.spell = entry.item;
  result.count = entry.count;
  result.chance_none = entry.chance_none;
  result.reserved_tail = entry.reserved_tail;
  return result;
}

void require_lvsp(const Plugin& plugin, const FormKey& key) {
  const auto* record = find_record(plugin, key);
  if (record == nullptr) {
    throw LeveledSpellError("LVSP record not found: " + key.to_string());
  }
  if (record->header.signature != sig_lvsp) {
    throw LeveledSpellError("record is not LVSP: " + key.to_string());
  }
}

}

LeveledSpell decode_leveled_spell(const Plugin& plugin, const FormKey& key) {
  require_lvsp(plugin, key);
  const auto list = decode_leveled_list(plugin, key);
  LeveledSpell result;
  result.key = key;
  result.chance_none = list.chance_none;
  result.max_count = list.max_count;
  result.flags = list.flags;
  for (const auto& entry : list.entries) {
    result.entries.push_back(to_spell_entry(entry));
  }
  return result;
}

bool replace_leveled_spell_entries(Plugin& plugin,
                                   const FormKey& key,
                                   std::span<const LeveledSpellEntry> entries) {
  assign_record_form_keys(plugin);
  require_lvsp(plugin, key);
  std::vector<LeveledListEntry> converted;
  converted.reserve(entries.size());
  for (const auto& entry : entries) {
    converted.push_back(to_list_entry(entry));
  }
  return replace_leveled_list_entries(plugin, key, converted);
}

bool set_leveled_spell_settings(Plugin& plugin,
                                const FormKey& key,
                                std::uint8_t chance_none,
                                std::uint8_t max_count,
                                std::uint8_t flags) {
  assign_record_form_keys(plugin);
  require_lvsp(plugin, key);
  return set_leveled_list_settings(plugin, key, chance_none, max_count, flags);
}

}


// --- merged from items/leveled_spell_creation.cpp ---
namespace fo4::forms {
namespace {

Subrecord byte_subrecord(Signature signature, std::uint8_t value) {
  Subrecord subrecord;
  subrecord.signature = signature;
  subrecord.data.push_back(std::byte{value});
  return subrecord;
}

using fo4::detail::find_mutable_record;

void validate_local_entry_targets(const Plugin& plugin,
                                  std::span<const LeveledSpellEntry> entries) {
  for (const auto& entry : entries) {
    if (entry.spell.owner().empty()) {
      throw LeveledSpellError("LVSP entry must reference a SPEL or LVSP FormKey");
    }
    if (entry.spell.owner() != plugin.key) continue;

    const auto* target = find_record(plugin, entry.spell);
    if (target == nullptr ||
        (target->header.signature != sig_spel && target->header.signature != sig_lvsp)) {
      throw LeveledSpellError(
          "local LVSP entry FormKey must resolve to an existing SPEL or LVSP record: " +
          entry.spell.to_string());
    }
  }
}

}

FormKey create_leveled_spell(Plugin& plugin,
                             std::uint8_t chance_none,
                             std::uint8_t max_count,
                             std::uint8_t flags,
                             std::span<const LeveledSpellEntry> entries) {
  if ((flags & ~0x07u) != 0) {
    throw LeveledSpellError(
        "LVSP flags may use only defined bits 0x01, 0x02, and 0x04");
  }
  if (entries.size() > 0xFFu) {
    throw LeveledSpellError("LVSP cannot contain more than 255 LVLO entries");
  }

  auto next = plugin;
  assign_record_form_keys(next);
  validate_local_entry_targets(next, entries);

  const auto key = create_local_record(next, sig_lvsp);
  auto* record = find_mutable_record(next, key);
  if (record == nullptr) {
    throw LeveledSpellError("newly allocated LVSP record could not be resolved");
  }

  record->subrecords.push_back(Subrecord{sig_obnd, std::vector<std::byte>(12), false});
  record->subrecords.push_back(byte_subrecord(sig_lvld, chance_none));
  record->subrecords.push_back(byte_subrecord(sig_lvlm, max_count));
  record->subrecords.push_back(byte_subrecord(sig_lvlf, flags));
  record->subrecords.push_back(byte_subrecord(sig_llct, 0));

  if (!entries.empty()) {
    if (!replace_leveled_spell_entries(next, key, entries)) {
      throw LeveledSpellError("newly allocated LVSP record could not accept entries");
    }
  }

  for (const auto& issue : schema::preflight_authoring_record(next, key)) {
    if (issue.severity == schema::PreflightSeverity::error) {
      throw LeveledSpellError("LVSP authoring preflight failed: " + issue.message);
    }
  }

  plugin = std::move(next);
  return key;
}

}
