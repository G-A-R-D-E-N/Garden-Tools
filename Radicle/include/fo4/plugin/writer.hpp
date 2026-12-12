#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/schema/form_links.hpp"

#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <string_view>
#include <vector>

namespace fo4 {

std::vector<std::byte> write_plugin(const Plugin& plugin);
std::vector<std::byte> write_plugin(const Plugin& plugin, const std::filesystem::path& path);
void write_plugin_file(const Plugin& plugin, const std::filesystem::path& path);

std::uint32_t expected_hedr_record_count(const Plugin& plugin);
// The HEDR numRecords write_plugin stores for this plugin, without serializing
// it. Empty when the TES4 it would write has no readable HEDR count.
std::optional<std::uint32_t> written_hedr_record_count(const Plugin& plugin);
void repair_hedr_record_count(Plugin& plugin);
Plugin apply_extension_flags(Plugin plugin, const std::filesystem::path& path);

Plugin set_plugin_light_flag(Plugin plugin, bool light);
Plugin set_plugin_master_flag(Plugin plugin, bool master);
Plugin set_plugin_localized_flag(Plugin plugin, bool localized);
Plugin set_plugin_author(Plugin plugin, std::string_view author);
Plugin set_plugin_description(Plugin plugin, std::string_view description);
Plugin remap_plugin_masters(Plugin plugin, std::vector<PluginKey> new_masters);
Plugin remap_plugin_masters(Plugin plugin, std::vector<MasterDescriptor> new_masters,
                            FormLinkTypeLookup type_lookup = {});
Plugin sort_plugin_masters(Plugin plugin, std::span<const PluginKey> load_order,
                           FormLinkTypeLookup type_lookup = {});
Plugin make_empty_plugin(std::string_view filename);

}  // namespace fo4
