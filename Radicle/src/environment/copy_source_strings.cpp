// Constraint: defined here because the plugin module must not include environment headers.
#include "fo4/plugin/copy_localization.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/environment/strings.hpp"

#include <filesystem>
#include <format>
#include <string>
#include <system_error>
#include <utility>

namespace fo4 {

std::optional<localization::LocalizationTables> load_copy_source_tables(const Plugin& source) try {
  if (!source.header.tes4_flags.is_localized() || source.path.empty()) return std::nullopt;
  std::error_code error;
  const auto folder = std::filesystem::absolute(source.path, error).parent_path();
  if (error) return std::nullopt;
  const std::string names[]{std::string(source.key.filename())};
  const auto archives = archive::archive_load_order(folder, {}, names);
  const std::filesystem::path roots[]{folder};
  const auto assets =
      archive::AssetResolver::open_roots(roots, archives, archive::ArchiveFailurePolicy::skip).resolver;
  const std::filesystem::path strings_dirs[]{folder / "Strings"};
  auto found = env::load_plugin_string_tables(strings_dirs, source, "en", &assets);
  if (found.empty()) return std::nullopt;
  localization::LocalizationTables tables;
  for (auto& entry : found) localization::table_for(tables, entry.table.kind) = std::move(entry.table);
  return tables;
} catch (const std::runtime_error& failure) {
  throw CopyLocalizationError(
      std::format("{} string tables could not be read: {}", source.key.filename(), failure.what()));
}

}  // namespace fo4
