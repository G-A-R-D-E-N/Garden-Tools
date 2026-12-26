#include "fo4/environment/asset_catalog.hpp"

#include "fo4/text/encoding.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <array>
#include <map>
#include <utility>

namespace fo4::env {
namespace {

using nlohmann::json;

constexpr std::string_view k_meshes_prefix = "meshes\\";
constexpr std::size_t k_default_limit = 50;
constexpr std::size_t k_max_limit = 200;
constexpr std::size_t k_max_depth = 10;
constexpr std::size_t k_folder_samples = 3;

struct PlaceableType {
  std::string_view signature;
  std::string_view name;
};

constexpr std::array k_placeable_types{
    PlaceableType{"ACTI", "Activator"},        PlaceableType{"ADDN", "Addon Node"},
    PlaceableType{"ALCH", "Potion"},           PlaceableType{"AMMO", "Ammo"},
    PlaceableType{"ARMO", "Armor"},            PlaceableType{"BNDS", "Bendable Spline"},
    PlaceableType{"BOOK", "Book"},             PlaceableType{"CONT", "Container"},
    PlaceableType{"DOOR", "Door"},             PlaceableType{"FLOR", "Flora"},
    PlaceableType{"FURN", "Furniture"},        PlaceableType{"HAZD", "Hazard"},
    PlaceableType{"IDLM", "Idle Marker"},      PlaceableType{"INGR", "Ingredient"},
    PlaceableType{"KEYM", "Key"},              PlaceableType{"LIGH", "Light"},
    PlaceableType{"LVLI", "Leveled Item"},     PlaceableType{"MISC", "Misc Item"},
    PlaceableType{"MSTT", "Movable Static"},   PlaceableType{"NOTE", "Note"},
    PlaceableType{"NPC_", "NPC"},              PlaceableType{"PROJ", "Projectile"},
    PlaceableType{"SCOL", "Static Collection"}, PlaceableType{"SCRL", "Scroll"},
    PlaceableType{"STAT", "Static"},           PlaceableType{"TACT", "Talking Activator"},
    PlaceableType{"TERM", "Terminal"},         PlaceableType{"TREE", "Tree"},
    PlaceableType{"WEAP", "Weapon"},
};

char lower_char(char ch) { return ch >= 'A' && ch <= 'Z' ? static_cast<char>(ch - 'A' + 'a') : ch; }

std::string lower_copy(std::string_view text) {
  std::string out(text);
  for (auto& ch : out) ch = lower_char(ch);
  return out;
}

bool equals_ignore_case(std::string_view left, std::string_view right) {
  return left.size() == right.size() &&
         std::equal(left.begin(), left.end(), right.begin(), [](char a, char b) { return lower_char(a) == lower_char(b); });
}

std::string join_segments(const std::vector<std::string>& parts, std::size_t count) {
  std::string out;
  for (std::size_t index = 0; index < count && index < parts.size(); ++index) {
    if (index > 0) out.push_back('\\');
    out += parts[index];
  }
  return out;
}

bool is_under_folder(std::string_view key, std::string_view base) {
  if (base.empty() || key == base) return true;
  return key.size() > base.size() && key.starts_with(base) && key[base.size()] == '\\';
}

bool matches_text(std::string_view haystack, std::string_view needle, AssetTextMatch match) {
  switch (match) {
    case AssetTextMatch::starts_with: return haystack.starts_with(needle);
    case AssetTextMatch::exact: return haystack == needle;
    case AssetTextMatch::contains: break;
  }
  return haystack.find(needle) != std::string_view::npos;
}

std::size_t group_index_of(std::string_view signature) {
  const auto& groups = asset_groups();
  for (std::size_t index = 0; index + 1 < groups.size(); ++index) {
    for (const auto& candidate : groups[index].signatures) {
      if (candidate == signature) return index;
    }
  }
  return groups.size() - 1;
}

json row_json(const AssetRow& row) {
  const auto type_name = placeable_type_name(row.signature);
  return {
      {"formKey", row.form_key},
      {"editorId", row.editor_id},
      {"name", row.name},
      {"signature", row.signature},
      {"typeName", type_name ? std::string(*type_name) : row.signature},
      {"group", asset_group_of(row.signature)},
      {"modelPath", row.model_path},
      {"plugin", row.plugin},
      {"deleted", row.deleted},
      {"hasModel", !row.model_path.empty()},
  };
}

template <class Value, std::size_t Count>
std::pair<std::string_view, Value> parse_choice(std::string_view text,
                                                const std::array<std::pair<std::string_view, Value>, Count>& choices,
                                                std::string_view what) {
  if (text.empty()) return choices.front();
  for (const auto& choice : choices) {
    if (choice.first == text) return choice;
  }
  throw EnvironmentError("Unknown " + std::string(what) + ": " + std::string(text));
}

constexpr std::array k_match_choices{std::pair{std::string_view{"contains"}, AssetTextMatch::contains},
                                     std::pair{std::string_view{"startsWith"}, AssetTextMatch::starts_with},
                                     std::pair{std::string_view{"exact"}, AssetTextMatch::exact}};
constexpr std::array k_field_choices{std::pair{std::string_view{"any"}, AssetTextField::any},
                                     std::pair{std::string_view{"editorId"}, AssetTextField::editor_id},
                                     std::pair{std::string_view{"name"}, AssetTextField::name},
                                     std::pair{std::string_view{"formKey"}, AssetTextField::form_key},
                                     std::pair{std::string_view{"modelPath"}, AssetTextField::model_path}};
constexpr std::array k_sort_choices{std::pair{std::string_view{"editorId"}, AssetSort::editor_id},
                                    std::pair{std::string_view{"name"}, AssetSort::name},
                                    std::pair{std::string_view{"type"}, AssetSort::type},
                                    std::pair{std::string_view{"modelPath"}, AssetSort::model_path},
                                    std::pair{std::string_view{"plugin"}, AssetSort::plugin},
                                    std::pair{std::string_view{"formKey"}, AssetSort::form_key}};

std::string canonical_group_or_throw(std::string_view group) {
  if (group.empty()) return {};
  const auto canonical = canonical_asset_group(group);
  if (!canonical) throw EnvironmentError("Unknown asset group: " + std::string(group));
  return *canonical;
}

std::string empty_search_hint(const AssetCatalog& catalog, const AssetSearch& query) {
  if (catalog.rows().empty()) {
    return "No placeable assets are indexed yet. Load Fallout4.esm or another plugin containing "
           "placeable base objects (STAT, SCOL, FURN, ACTI, etc.) first.";
  }
  if (!query.filter.plugin.empty()) {
    const auto plugins = catalog.plugin_counts(AssetFilter{});
    const bool loaded = std::any_of(plugins.begin(), plugins.end(), [&](const auto& entry) {
      return equals_ignore_case(entry.name, query.filter.plugin);
    });
    if (!loaded) {
      std::string names;
      for (std::size_t i = 0; i < plugins.size() && i < 8; ++i) {
        if (i > 0) names += ", ";
        names += plugins[i].name;
      }
      if (plugins.size() > 8) names += ", ...";
      return "Plugin '" + query.filter.plugin +
             "' has no placeable assets in the loaded session. Loaded plugins with placeable assets: " +
             (names.empty() ? std::string{"none"} : names) + ".";
    }
  }
  if (!query.filter.folder.empty()) {
    AssetSearch without_folder = query;
    without_folder.filter.folder.clear();
    const auto relaxed = catalog.search(without_folder);
    if (relaxed.total > 0) {
      return "No assets matched under folder '" + query.filter.folder + "', but " + std::to_string(relaxed.total) +
             " matched without the folder filter. Folder filters match from the root under Meshes\\ "
             "(e.g. 'Architecture\\Workshop', not just 'Workshop'); call browse_assets_folder to list valid paths.";
    }
    return "No assets matched under folder '" + query.filter.folder +
           "'. Folder filters match from the root under Meshes\\; call browse_assets_folder to list valid paths or "
           "omit folder.";
  }
  if (!query.text.empty()) {
    return "No placeable assets matched '" + query.text +
           "'. search_assets matches substrings in editorId, name, or formKey (use field='modelPath' to match NIF "
           "paths); try a shorter keyword or call browse_assets_categories.";
  }
  return "No placeable assets matched the active filters. Try clearing group, folder, plugin, or has_model, "
         "or call browse_assets_categories to see available groups.";
}

}  // namespace

const std::vector<AssetGroup>& asset_groups() {
  static const std::vector<AssetGroup> groups{
      {"Statics", {"STAT", "SCOL"}},
      {"Movable Statics", {"MSTT"}},
      {"Furniture", {"FURN"}},
      {"Doors", {"DOOR"}},
      {"Activators", {"ACTI", "TACT"}},
      {"Containers", {"CONT"}},
      {"Lights", {"LIGH"}},
      {"Weapons", {"WEAP", "PROJ"}},
      {"Armor", {"ARMO"}},
      {"Ammo", {"AMMO"}},
      {"Misc", {"MISC", "ALCH", "INGR", "KEYM", "BOOK", "NOTE", "SCRL"}},
      {"Terminals", {"TERM"}},
      {"NPCs", {"NPC_"}},
      {"Flora", {"FLOR", "TREE"}},
      {"Hazards", {"HAZD"}},
      {"Other", {"ADDN", "IDLM", "LVLI"}},
  };
  return groups;
}

std::string asset_group_of(std::string_view signature) { return asset_groups()[group_index_of(signature)].name; }

std::optional<std::string> canonical_asset_group(std::string_view name) {
  for (const auto& group : asset_groups()) {
    if (equals_ignore_case(group.name, name)) return group.name;
  }
  return std::nullopt;
}

std::optional<std::string_view> placeable_type_name(std::string_view signature) {
  for (const auto& type : k_placeable_types) {
    if (type.signature == signature) return type.name;
  }
  return std::nullopt;
}

std::vector<std::string> split_model_path(std::string_view raw) {
  std::string text(raw);
  std::replace(text.begin(), text.end(), '/', '\\');
  const auto start = text.find_first_not_of(" \t\\");
  text = start == std::string::npos ? std::string{} : text.substr(start);
  if (lower_copy(std::string_view(text).substr(0, k_meshes_prefix.size())) == k_meshes_prefix) {
    text.erase(0, k_meshes_prefix.size());
  }
  std::vector<std::string> parts;
  std::string current;
  for (const char ch : text) {
    if (ch == '\\') {
      if (!current.empty()) parts.push_back(std::move(current));
      current.clear();
    } else {
      current.push_back(ch);
    }
  }
  if (!current.empty()) parts.push_back(std::move(current));
  return parts;
}

std::vector<std::string> model_folder_segments(std::string_view model_path) {
  auto parts = split_model_path(model_path);
  if (!parts.empty()) parts.pop_back();
  return parts;
}

std::string normalize_asset_folder(std::string_view path) {
  auto parts = split_model_path(path);
  for (auto& part : parts) part = lower_copy(part);
  return join_segments(parts, parts.size());
}

AssetCatalog::AssetCatalog(std::vector<AssetRow> rows) : rows_(std::move(rows)) {
  derived_.reserve(rows_.size());
  for (const auto& row : rows_) {
    Derived derived;
    derived.group_index = group_index_of(row.signature);
    derived.plugin_key = lower_copy(row.plugin);
    derived.type_key = lower_copy(row.signature);
    derived.editor_id_key = lower_copy(row.editor_id);
    derived.name_key = lower_copy(row.name);
    derived.form_key_key = lower_copy(row.form_key);
    derived.model_key = lower_copy(row.model_path);
    derived.segment_names = model_folder_segments(row.model_path);
    derived.segment_keys.reserve(derived.segment_names.size());
    for (const auto& part : derived.segment_names) derived.segment_keys.push_back(lower_copy(part));
    derived.folder_key = join_segments(derived.segment_keys, derived.segment_keys.size());
    derived_.push_back(std::move(derived));
  }
  order_.resize(rows_.size());
  for (std::size_t index = 0; index < order_.size(); ++index) order_[index] = index;
  std::stable_sort(order_.begin(), order_.end(), [this](std::size_t left, std::size_t right) {
    return derived_[left].editor_id_key < derived_[right].editor_id_key;
  });
}

bool AssetCatalog::passes(std::size_t index, const AssetFilter& filter, const std::string& folder_key,
                          bool skip_group, bool skip_plugin) const {
  const auto& row = rows_[index];
  const auto& derived = derived_[index];
  if (filter.hide_deleted && row.deleted) return false;
  if (filter.with_model_only && row.model_path.empty()) return false;
  if (!skip_group && !filter.group.empty() &&
      !equals_ignore_case(asset_groups()[derived.group_index].name, filter.group)) {
    return false;
  }
  if (!skip_plugin && !filter.plugin.empty() && !equals_ignore_case(row.plugin, filter.plugin)) return false;
  return is_under_folder(derived.folder_key, folder_key);
}

bool AssetCatalog::text_hit(const Derived& derived, const AssetSearch& query, const std::string& needle) const {
  const auto hit = [&](const std::string& haystack) { return matches_text(haystack, needle, query.match); };
  switch (query.field) {
    case AssetTextField::editor_id: return hit(derived.editor_id_key);
    case AssetTextField::name: return hit(derived.name_key);
    case AssetTextField::form_key: return hit(derived.form_key_key);
    case AssetTextField::model_path: return hit(derived.model_key);
    case AssetTextField::any: break;
  }
  return hit(derived.editor_id_key) || hit(derived.name_key) || hit(derived.form_key_key);
}

std::vector<NamedCount> AssetCatalog::group_counts(const AssetFilter& filter) const {
  const auto folder_key = normalize_asset_folder(filter.folder);
  const auto& groups = asset_groups();
  std::vector<std::size_t> counts(groups.size(), 0);
  for (std::size_t index = 0; index < rows_.size(); ++index) {
    if (passes(index, filter, folder_key, true, false)) ++counts[derived_[index].group_index];
  }
  std::vector<NamedCount> out;
  for (std::size_t group = 0; group < groups.size(); ++group) {
    if (counts[group] > 0) out.push_back(NamedCount{groups[group].name, counts[group]});
  }
  return out;
}

std::vector<NamedCount> AssetCatalog::plugin_counts(const AssetFilter& filter) const {
  const auto folder_key = normalize_asset_folder(filter.folder);
  std::map<std::string, NamedCount> by_key;
  for (std::size_t index = 0; index < rows_.size(); ++index) {
    if (!passes(index, filter, folder_key, false, true)) continue;
    auto& entry = by_key[derived_[index].plugin_key];
    if (entry.name.empty()) entry.name = rows_[index].plugin;
    ++entry.count;
  }
  std::vector<NamedCount> out;
  for (const auto& [key, entry] : by_key) out.push_back(entry);
  return out;
}

FolderBrowse AssetCatalog::browse_folder(const AssetFilter& filter, std::string_view path, std::size_t depth,
                                         std::size_t sample_limit) const {
  const auto base_parts = split_model_path(path);
  std::vector<std::string> base_keys;
  base_keys.reserve(base_parts.size());
  for (const auto& part : base_parts) base_keys.push_back(lower_copy(part));

  std::map<std::string, FolderEntry> nodes;
  FolderBrowse browse;
  for (const auto index : order_) {
    if (!passes(index, filter, std::string{}, false, false)) continue;
    const auto& derived = derived_[index];
    const auto& segments = derived.segment_keys;
    if (segments.size() < base_keys.size()) continue;
    if (!std::equal(base_keys.begin(), base_keys.end(), segments.begin())) continue;
    ++browse.total;
    if (segments.size() == base_keys.size()) {
      ++browse.direct;
      continue;
    }
    const auto levels = std::min(depth, segments.size() - base_keys.size());
    for (std::size_t step = 1; step <= levels; ++step) {
      const auto level = base_keys.size() + step;
      auto& node = nodes[join_segments(segments, level)];
      if (node.path.empty()) {
        node.name = derived.segment_names[level - 1];
        node.path = join_segments(derived.segment_names, level);
        if (equals_ignore_case(derived.segment_names.front(), "meshes")) node.path.insert(0, "Meshes\\");
      }
      ++node.count;
      if (node.samples.size() < sample_limit) node.samples.push_back(index);
    }
  }
  for (auto& [key, node] : nodes) browse.folders.push_back(std::move(node));
  return browse;
}

AssetPage AssetCatalog::search(const AssetSearch& query) const {
  const auto folder_key = normalize_asset_folder(query.filter.folder);
  const auto needle = lower_copy(query.text);
  std::vector<std::size_t> hits;
  for (std::size_t index = 0; index < rows_.size(); ++index) {
    if (!passes(index, query.filter, folder_key, false, false)) continue;
    if (query.has_model && rows_[index].model_path.empty() == *query.has_model) continue;
    if (!needle.empty() && !text_hit(derived_[index], query, needle)) continue;
    hits.push_back(index);
  }

  const auto primary = [this, &query](std::size_t index) -> const std::string& {
    const auto& derived = derived_[index];
    switch (query.sort) {
      case AssetSort::name: return derived.name_key;
      case AssetSort::type: return derived.type_key;
      case AssetSort::model_path: return derived.model_key;
      case AssetSort::plugin: return derived.plugin_key;
      case AssetSort::form_key: return derived.form_key_key;
      case AssetSort::editor_id: break;
    }
    return derived.editor_id_key;
  };
  std::sort(hits.begin(), hits.end(), [&](std::size_t left, std::size_t right) {
    const auto& a = primary(left);
    const auto& b = primary(right);
    if (a != b) return query.descending ? a > b : a < b;
    const auto& ea = derived_[left].editor_id_key;
    const auto& eb = derived_[right].editor_id_key;
    if (ea != eb) return ea < eb;
    return left < right;
  });

  AssetPage page;
  page.total = hits.size();
  const auto begin = std::min(query.offset, hits.size());
  const auto end = hits.size() - begin <= query.limit ? hits.size() : begin + query.limit;
  for (auto position = begin; position < end; ++position) page.indices.push_back(hits[position]);
  if (end < hits.size()) page.next_offset = end;
  return page;
}

std::vector<std::size_t> AssetCatalog::editor_id_matches(std::string_view editor_id) const {
  std::vector<std::size_t> out;
  const auto key = lower_copy(editor_id);
  if (key.empty()) return out;
  for (std::size_t index = 0; index < derived_.size(); ++index) {
    if (derived_[index].editor_id_key == key) out.push_back(index);
  }
  return out;
}

AssetCatalog build_asset_catalog(const Environment& env, const LocalizedNameResolver& resolve_name) {
  std::vector<AssetRow> rows;
  for (const auto& type : k_placeable_types) {
    for (const auto* ref : env.winners_of(sig(type.signature))) {
      // Constraint: decode here, where bad_alloc can propagate; metadata reads subrecords through noexcept helpers.
      static_cast<void>(ref->record->subrecords.size());
      const auto meta = env.metadata(*ref);
      AssetRow row;
      row.form_key = meta.form_key.to_string();
      row.editor_id = meta.editor_id ? text::windows1252_to_utf8(*meta.editor_id) : std::string{};
      if (meta.name.kind == NameKind::inline_text) {
        row.name = text::windows1252_to_utf8(meta.name.text);
      } else if (meta.name.kind == NameKind::string_id && resolve_name) {
        if (auto localized = resolve_name(meta.plugin, meta.name.string_id)) row.name = std::move(*localized);
      }
      row.signature = std::string(type.signature);
      row.model_path = meta.model ? text::windows1252_to_utf8(*meta.model) : std::string{};
      row.plugin = meta.plugin < env.plugins().size() ? std::string(env.plugins()[meta.plugin].key.filename())
                                                      : std::string{};
      row.deleted = meta.deleted;
      rows.push_back(std::move(row));
    }
  }
  return AssetCatalog(std::move(rows));
}

std::string asset_categories_json(const AssetCatalog& catalog, std::string_view plugin) {
  AssetFilter filter;
  filter.plugin = std::string(plugin);
  json groups = json::array();
  std::size_t total = 0;
  for (const auto& group : catalog.group_counts(filter)) {
    groups.push_back({{"name", group.name}, {"count", group.count}});
    total += group.count;
  }
  json plugins = json::array();
  for (const auto& entry : catalog.plugin_counts(AssetFilter{})) {
    plugins.push_back({{"name", entry.name}, {"count", entry.count}});
  }
  const json document = {{"plugin", std::string(plugin)}, {"total", total}, {"groups", std::move(groups)},
                         {"plugins", std::move(plugins)}};
  return document.dump(-1, ' ', false, json::error_handler_t::replace);
}

std::string asset_folder_json(const AssetCatalog& catalog, std::string_view path, std::string_view group,
                              std::size_t depth) {
  AssetFilter filter;
  filter.group = canonical_group_or_throw(group);
  const auto levels = std::clamp(depth == 0 ? std::size_t{1} : depth, std::size_t{1}, k_max_depth);
  const auto browse = catalog.browse_folder(filter, path, levels, k_folder_samples);
  json folders = json::array();
  for (const auto& folder : browse.folders) {
    json samples = json::array();
    for (const auto index : folder.samples) samples.push_back(row_json(catalog.rows()[index]));
    folders.push_back({{"name", folder.name}, {"path", folder.path}, {"count", folder.count},
                       {"samples", std::move(samples)}});
  }
  const json document = {{"path", std::string(path)}, {"group", filter.group}, {"total", browse.total},
                         {"direct", browse.direct}, {"folders", std::move(folders)}};
  return document.dump(-1, ' ', false, json::error_handler_t::replace);
}

std::string asset_search_json(const AssetCatalog& catalog, const AssetSearchOptions& options) {
  AssetSearch query;
  query.filter.group = canonical_group_or_throw(options.group);
  query.filter.folder = options.folder;
  query.filter.plugin = options.plugin;
  query.text = options.text;
  query.has_model = options.has_model;

  query.match = parse_choice(options.match, k_match_choices, "match mode").second;
  query.field = parse_choice(options.field, k_field_choices, "search field").second;
  const auto [sort_name, sort] = parse_choice(options.sort, k_sort_choices, "sort");
  query.sort = sort;

  query.limit = std::clamp(options.limit == 0 ? k_default_limit : options.limit, std::size_t{1}, k_max_limit);
  query.offset = options.offset;

  const auto page = catalog.search(query);
  json items = json::array();
  for (const auto index : page.indices) items.push_back(row_json(catalog.rows()[index]));
  json document = {{"total", page.total},
                   {"offset", query.offset},
                   {"limit", query.limit},
                   {"sort", std::string(sort_name)},
                   {"nextOffset", page.next_offset ? json(*page.next_offset) : json(nullptr)},
                   {"items", std::move(items)}};
  if (page.total == 0) document["hint"] = empty_search_hint(catalog, query);
  return document.dump(-1, ' ', false, json::error_handler_t::replace);
}

}  // namespace fo4::env
