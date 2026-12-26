#pragma once

#include "fo4/environment/environment.hpp"
#include "fo4/localization/strings.hpp"

#include <cstddef>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::env {

struct AssetRow {
  std::string form_key;
  std::string editor_id;
  std::string name;
  std::string signature;
  std::string model_path;
  std::string plugin;
  bool deleted{false};
};

struct AssetGroup {
  std::string name;
  std::vector<std::string> signatures;
};

const std::vector<AssetGroup>& asset_groups();
std::string asset_group_of(std::string_view signature);
std::optional<std::string> canonical_asset_group(std::string_view name);
std::optional<std::string_view> placeable_type_name(std::string_view signature);

std::vector<std::string> split_model_path(std::string_view raw);
std::vector<std::string> model_folder_segments(std::string_view model_path);
std::string normalize_asset_folder(std::string_view path);

struct AssetFilter {
  std::string group;
  std::string folder;
  std::string plugin;
  bool with_model_only{false};
  bool hide_deleted{true};
};

struct NamedCount {
  std::string name;
  std::size_t count{0};
};

struct FolderEntry {
  std::string name;
  std::string path;
  std::size_t count{0};
  std::vector<std::size_t> samples;
};

struct FolderBrowse {
  std::size_t total{0};
  std::size_t direct{0};
  std::vector<FolderEntry> folders;
};

enum class AssetTextField { any, editor_id, name, form_key, model_path };
enum class AssetTextMatch { contains, starts_with, exact };
enum class AssetSort { editor_id, name, type, model_path, plugin, form_key };

struct AssetSearch {
  AssetFilter filter;
  std::string text;
  AssetTextField field{AssetTextField::any};
  AssetTextMatch match{AssetTextMatch::contains};
  std::optional<bool> has_model;
  AssetSort sort{AssetSort::editor_id};
  bool descending{false};
  std::size_t offset{0};
  std::size_t limit{50};
};

struct AssetPage {
  std::size_t total{0};
  std::vector<std::size_t> indices;
  std::optional<std::size_t> next_offset;
};

class AssetCatalog {
public:
  explicit AssetCatalog(std::vector<AssetRow> rows);

  const std::vector<AssetRow>& rows() const noexcept { return rows_; }

  std::vector<NamedCount> group_counts(const AssetFilter& filter) const;
  std::vector<NamedCount> plugin_counts(const AssetFilter& filter) const;
  FolderBrowse browse_folder(const AssetFilter& filter, std::string_view path, std::size_t depth,
                             std::size_t sample_limit) const;
  AssetPage search(const AssetSearch& query) const;
  std::vector<std::size_t> editor_id_matches(std::string_view editor_id) const;

private:
  struct Derived {
    std::size_t group_index{0};
    std::string plugin_key;
    std::string type_key;
    std::string editor_id_key;
    std::string name_key;
    std::string form_key_key;
    std::string model_key;
    std::string folder_key;
    std::vector<std::string> segment_keys;
    std::vector<std::string> segment_names;
  };

  bool passes(std::size_t index, const AssetFilter& filter, const std::string& folder_key, bool skip_group,
              bool skip_plugin) const;
  bool text_hit(const Derived& derived, const AssetSearch& query, const std::string& needle) const;

  std::vector<AssetRow> rows_;
  std::vector<Derived> derived_;
  std::vector<std::size_t> order_;
};

// Rows are the winning, placeable base objects (STAT, FURN, ACTI, ...) of the loaded environment.
AssetCatalog build_asset_catalog(const Environment& env, const LocalizedNameResolver& resolve_name = {});

// Invariant: {plugin, total, groups[{name,count}], plugins[{name,count}]}; the plugin filter narrows groups only.
std::string asset_categories_json(const AssetCatalog& catalog, std::string_view plugin);
// Invariant: {path, group, total, direct, folders[{name,path,count,samples[row]}]}; depth is clamped to 1..10.
// Throws EnvironmentError on an unknown group.
std::string asset_folder_json(const AssetCatalog& catalog, std::string_view path, std::string_view group,
                              std::size_t depth);

struct AssetSearchOptions {
  std::string text;
  std::string group;
  std::string folder;
  std::string plugin;
  std::string match;
  std::string field;
  std::optional<bool> has_model;
  std::string sort;
  std::size_t limit{0};
  std::size_t offset{0};
};

// Invariant: {total, offset, limit, sort, nextOffset, items[row], hint?}; limit 0 means 50, clamped to 1..200.
// Throws EnvironmentError on an unknown group, match, field or sort.
std::string asset_search_json(const AssetCatalog& catalog, const AssetSearchOptions& options);

}  // namespace fo4::env
