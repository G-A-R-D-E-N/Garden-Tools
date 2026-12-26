#pragma once

#include "fo4/checks/conflict_kind.hpp"

#include <cstddef>
#include <filesystem>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace fo4 {

class ModGroupStoreError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

struct ModGroupPlugin {
  PluginKey key;
  std::filesystem::path path;
};

// Invariant: stored JSON is an array of {name, enabled, items[{file, crcs, optional, target, source, forbidden, ignoreOrder, ignoreOrderInBlock}]}; the host keeps it per profile and Radicle never touches the host's store.
// Constraint: throws ModGroupStoreError on a bad name, a duplicate name (ASCII case-insensitive), a plugin name with a path character or a CRC that is not 32-bit hex.
std::vector<ModGroup> mod_groups_from_json(std::string_view json_text);
std::string mod_groups_to_json(std::span<const ModGroup> groups);

// Invariant: groups from .modgroups files beside the plugins come first; a stored group of the same name replaces the file group when it has items, otherwise it only carries the file group's enabled flag.
std::vector<ModGroup> effective_mod_groups(std::span<const ModGroupPlugin> plugins, std::string_view stored_json);

// Constraint: the CRC of each plugin file is cached by path, size and write time, and only plugins an item of `groups` names are read (all of them when all_items).
std::vector<ModGroupModule> mod_group_modules(std::span<const ModGroupPlugin> plugins,
                                              std::span<const ModGroup> groups,
                                              bool all_items);

// Invariant: result is {groups[{... source file|profile, valid, present, active, messages, items[{... loaded, currentCrc}]}], hides[{source, target}], text}.
std::string describe_mod_groups_json(std::span<const ModGroupPlugin> plugins, std::string_view stored_json);

// Invariant: groups sourced from a file are stored only as a disabled marker, so the .modgroups file stays the single owner of their items.
std::string mod_groups_stored_from_rows(std::string_view rows_json);

struct ModGroupsImport {
  std::string stored_json;
  std::size_t imported{0};
};

// Constraint: an empty parse is an error; replace drops every stored group first and an imported group keeps the enabled flag of the stored one it replaces.
ModGroupsImport import_mod_groups_text(std::string_view text, bool replace, std::string_view stored_json);

struct ModGroupsCrcUpdate {
  std::string stored_json;
  std::size_t changed{0};
};

// Constraint: an empty name updates every stored group, groups from files are skipped, and an unknown name throws ModGroupStoreError.
ModGroupsCrcUpdate update_stored_mod_group_crcs(std::span<const ModGroupPlugin> plugins,
                                                std::string_view stored_json,
                                                std::string_view name,
                                                bool add,
                                                bool update);

}  // namespace fo4
