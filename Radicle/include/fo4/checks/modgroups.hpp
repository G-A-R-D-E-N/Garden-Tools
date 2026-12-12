#pragma once

#include "fo4/core/plugin_key.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4 {

struct ModGroupItem {
  std::string filename;
  std::vector<std::uint32_t> crc32s;
  bool optional{false};
  bool target{true};
  bool source{true};
  bool forbidden{false};
  bool ignore_order{false};
  bool ignore_order_in_block{false};
};

struct ModGroup {
  std::string name;
  std::vector<ModGroupItem> items;
  bool enabled{true};
};

struct ModGroupModule {
  PluginKey key;
  std::size_t load_order{0};
  std::uint32_t crc32{0};
};

enum class ModGroupMessageLevel { hint, warning, error };

struct ModGroupMessage {
  ModGroupMessageLevel level{ModGroupMessageLevel::hint};
  std::string text;
};

struct ModGroupStatus {
  bool valid{false};
  std::size_t present{0};
  std::vector<ModGroupMessage> messages;
};

struct ModGroupHide {
  PluginKey source;
  PluginKey target;
};

std::string_view mod_group_level_name(ModGroupMessageLevel level) noexcept;

// Invariant: input is xEdit .modgroups text and lines before the first [section], blank lines and ; lines are skipped.
std::vector<ModGroup> parse_mod_groups(std::string_view text);
std::string format_mod_group(const ModGroup& group);
std::string format_mod_groups(std::span<const ModGroup> groups);

// Requires: modules lists the loaded plugins in load order with their file CRC-32.
ModGroupStatus check_mod_group(const ModGroup& group, std::span<const ModGroupModule> modules);
std::vector<ModGroupHide> active_mod_group_hides(std::span<const ModGroup> groups,
                                                 std::span<const ModGroupModule> modules);

// Invariant: add writes the current CRC into a present item that lists none, update appends it to an item whose list lacks it; forbidden items are never touched.
bool update_mod_group_crcs(ModGroup& group,
                           std::span<const ModGroupModule> modules,
                           bool add,
                           bool update);

// Requires: plugin_paths are loaded plugin files; every distinct <stem>.modgroups beside one is read once, in order, and a group name seen earlier wins.
std::vector<ModGroup> load_mod_groups_beside(std::span<const std::filesystem::path> plugin_paths);

std::uint32_t crc32_of(std::span<const std::byte> bytes) noexcept;
std::optional<std::uint32_t> file_crc32(const std::filesystem::path& path);

}  // namespace fo4
