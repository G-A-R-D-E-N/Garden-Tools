#include "fo4/previs/patch_assets.hpp"

#include "fo4/archive/assets.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/policy/official.hpp"
#include "fo4/previs/uvd.hpp"

#include "fo4/previs/patch_io.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <memory>

namespace fo4::previs {

namespace {

// Constraint: a bounded candidate list keeps a resolution over a large archive set from reading every _OC of a cell.
constexpr std::size_t k_max_shell_candidates = 8;

std::string lowered_text(std::string text) {
  for (char& character : text) character = static_cast<char>(std::tolower(static_cast<unsigned char>(character)));
  return text;
}

std::string relative_to_data(const std::filesystem::path& data_dir, const std::filesystem::path& path) {
  std::error_code error;
  const auto root = std::filesystem::weakly_canonical(data_dir, error);
  if (error) return {};
  const auto target = std::filesystem::weakly_canonical(path, error);
  if (error) return {};
  const auto inside = target.lexically_relative(root);
  if (inside.empty() || fo4::io::utf8(inside).rfind("..", 0) == 0) return {};
  auto text = fo4::io::utf8(inside);
  std::ranges::replace(text, '\\', '/');
  return text;
}

std::vector<std::filesystem::path> data_archives(const std::filesystem::path& data_dir) {
  std::vector<std::filesystem::path> archives;
  std::error_code error;
  for (const auto& entry : std::filesystem::directory_iterator(data_dir, error)) {
    if (lowered_text(fo4::io::utf8(entry.path().extension())) == ".ba2") archives.push_back(entry.path());
  }
  std::sort(archives.begin(), archives.end());
  return archives;
}

std::string template_key(std::string text) {
  std::ranges::replace(text, '\\', '/');
  return lowered_text(std::move(text));
}

struct ShellCandidate {
  std::size_t rank;
  std::string key;
  std::filesystem::path loose;
  std::optional<archive::AssetListing> listed;
};

template <class Matches>
std::vector<std::filesystem::path> loose_cell_templates(const std::filesystem::path& data_dir, Matches&& matches) {
  std::vector<std::filesystem::path> loose;
  std::error_code error;
  // Constraint: the loose tree is walked directly, because resolving a template must not depend on an archive listing that shadows it.
  for (std::filesystem::recursive_directory_iterator it(data_dir / "Meshes" / "PreCombined", error), end;
       !error && it != end; it.increment(error)) {
    std::error_code file_error;
    if (it->is_regular_file(file_error) && matches(it->path())) loose.push_back(it->path());
  }
  return loose;
}

template <class Matches>
std::vector<archive::AssetListing> archived_cell_templates(archive::AssetResolver& assets, Matches&& matches) {
  std::vector<archive::AssetListing> archived;
  for (auto& listing : assets.list("Meshes/PreCombined", ".nif", false)) {
    if (matches(fo4::io::from_utf8(listing.path))) archived.push_back(std::move(listing));
  }
  return archived;
}

std::vector<OcShell> named_shell(const std::filesystem::path& data_dir, archive::AssetResolver& assets,
                                 std::string_view requested) {
  std::vector<OcShell> shells;
  const auto named = fo4::io::from_utf8(requested);
  // Constraint: a named template is the only one used, so a caller's choice is never silently replaced by another cell's shell. Constraint: a caller-supplied template may be a loose file, sit inside Data, or already be Data-relative.
  if (auto loose = read_patch_file(named); !loose.empty()) {
    shells.push_back({std::string(requested), std::move(loose)});
    return shells;
  }
  const auto relative = relative_to_data(data_dir, named);
  const auto key = relative.empty() ? std::string(requested) : relative;
  // Constraint: a typed path outside Data (a drive path) is not an archive path; the asset resolver throws on it, so it resolves to no template.
  if (key.find(':') != std::string::npos) return shells;
  if (const auto location = assets.locate(key); location.has_value()) {
    if (auto bytes = assets.read(*location); !bytes.empty()) shells.push_back({key, std::move(bytes)});
  }
  return shells;
}

struct TemplateMatch {
  std::string relative;
  std::string plugin;
  std::string oc_id;
};

std::optional<TemplateMatch> match_cell_template(const std::filesystem::path& file,
                                                 const std::filesystem::path& precombined,
                                                 std::string_view cell_prefix, std::string_view wanted_plugin) {
  const auto name = lowered_text(fo4::io::utf8(file.filename()));
  if (name.size() != 24 || name[8] != '_' || !name.ends_with("_oc.nif") || !name.starts_with(cell_prefix)) {
    return std::nullopt;
  }
  auto relative = fo4::io::utf8(file.lexically_relative(precombined));
  std::ranges::replace(relative, '\\', '/');
  const auto slash = relative.find('/');
  auto plugin = slash == std::string::npos ? std::string{} : relative.substr(0, slash);
  if (lowered_text(plugin.empty() ? std::string(fo4::policy::k_base_game_plugin) : plugin) != wanted_plugin) {
    return std::nullopt;
  }
  return TemplateMatch{std::move(relative), std::move(plugin), name.substr(9, 8)};
}

std::string suggested_output_oc(const std::filesystem::path& data_dir, std::string_view patch_plugin,
                                std::string_view cell_prefix, std::string_view oc_id) {
  auto name = std::string(cell_prefix) + '_' + std::string(oc_id);
  for (auto& letter : name) letter = static_cast<char>(std::toupper(static_cast<unsigned char>(letter)));
  const auto plugin_folder = fo4::io::from_utf8(patch_plugin).filename();
  return fo4::io::utf8(data_dir / "Meshes" / "PreCombined" / plugin_folder / (name + "_OC.NIF"));
}

struct TemplateSearch {
  nlohmann::json templates = nlohmann::json::array();
  std::string suggested_source;
  std::string suggested_id;
  std::string suggested_plugin;
  const std::filesystem::path* suggested_root{nullptr};
  bool truncated{false};

  void add(const std::filesystem::path& root, const std::filesystem::path& file, const TemplateMatch& match) {
    constexpr std::size_t k_max_reported = 64;
    if (templates.size() < k_max_reported) {
      templates.push_back({{"path", fo4::io::utf8(file)},
                           {"relative", match.relative},
                           {"plugin", match.plugin},
                           {"ocId", match.oc_id}});
    } else {
      truncated = true;
    }
    // Constraint: the highest root with a match supplies the suggestion; a plugin folder only outranks a root file of that same root.
    const bool outranks = suggested_root == &root && suggested_plugin.empty() && !match.plugin.empty();
    if (suggested_root != nullptr && !outranks) return;
    suggested_root = &root;
    suggested_plugin = match.plugin;
    suggested_source = fo4::io::utf8(file);
    suggested_id = match.oc_id;
  }
};

void search_templates(const std::filesystem::path& root, std::string_view cell_prefix, std::string_view wanted_plugin,
                      TemplateSearch& found) {
  const auto precombined = root / "Meshes" / "PreCombined";
  std::error_code error;
  if (!std::filesystem::is_directory(precombined, error)) return;
  for (std::filesystem::recursive_directory_iterator it(precombined, error), end; !error && it != end;
       it.increment(error)) {
    std::error_code file_error;
    if (!it->is_regular_file(file_error)) continue;
    const auto match = match_cell_template(it->path(), precombined, cell_prefix, wanted_plugin);
    if (match) found.add(root, it->path(), *match);
  }
}

}  // namespace

std::filesystem::path resolve_output_root(const std::filesystem::path& data_dir,
                                        const std::filesystem::path& configured_root,
                                        const std::filesystem::path& plugin_path) {
  if (!configured_root.empty()) return configured_root;
  // Constraint: the game loads previs output from the data root (Meshes\PreCombined, Vis), and the patch plugin in an MO2 profile lives outside it, so the plugin's own folder cannot be the default output root.
  if (!data_dir.empty()) return data_dir;
  return plugin_path.parent_path();
}

ReadModelBytes archive_model_reader(const std::filesystem::path& data_dir) {
  auto assets = std::make_shared<const archive::AssetResolver>(
      archive::AssetResolver::open(data_dir, data_archives(data_dir)));
  return [assets](const std::string& modelPath) -> std::vector<std::byte> {
    const auto location = assets->locate(modelPath);
    if (!location.has_value()) return {};
    return assets->read(*location);
  };
}

std::vector<OcShell> oc_shells(const std::filesystem::path& data_dir,
                             std::string_view requested,
                             std::string_view cell_prefix,
                             const std::vector<std::string>& owner_folders,
                             std::string_view base_plugin) {
  std::vector<OcShell> shells;
  auto assets = archive::AssetResolver::open(data_dir, data_archives(data_dir));

  if (!requested.empty()) return named_shell(data_dir, assets, requested);

  // Constraint: only a file named after the cell can be that cell's template, so every candidate is filtered by the cell prefix.
  std::vector<std::string> owners;
  for (const auto& folder : owner_folders) owners.push_back(lowered_text(folder));
  // Constraint: a shell directly under PreCombined belongs to the base game plugin, as the load-order scan reads it.
  const auto base_folder = lowered_text(std::string(base_plugin));
  const auto owner_rank = [&](const std::filesystem::path& path) {
    auto folder = lowered_text(fo4::io::utf8(path.parent_path().filename()));
    if (folder == "precombined") folder = base_folder;
    return static_cast<std::size_t>(std::find(owners.begin(), owners.end(), folder) - owners.begin());
  };
  // Constraint: the file name is lowered before the compare, so the cell prefix must be lowered too.
  const auto lowered_prefix = lowered_text(std::string(cell_prefix));
  const auto is_cell_template = [&](const std::filesystem::path& path) {
    if (!owners.empty() && owner_rank(path) == owners.size()) return false;
    const auto name = lowered_text(fo4::io::utf8(path.filename()));
    return name.rfind(lowered_prefix, 0) == 0 && name.find("_oc.nif") != std::string::npos;
  };
  const auto key_of = [&](const std::filesystem::path& path) {
    const auto relative = relative_to_data(data_dir, path);
    return template_key(relative.empty() ? fo4::io::utf8(path) : relative);
  };
  const auto loose = loose_cell_templates(data_dir, is_cell_template);
  std::vector<ShellCandidate> candidates;
  for (const auto& path : loose) candidates.push_back({owner_rank(path), key_of(path), path, std::nullopt});
  for (auto& listing : archived_cell_templates(assets, is_cell_template)) {
    auto key = template_key(listing.path);
    if (std::ranges::any_of(loose, [&](const auto& path) { return key_of(path) == key; })) continue;
    const auto rank = owner_rank(fo4::io::from_utf8(listing.path));
    candidates.push_back({rank, std::move(key), {}, std::move(listing)});
  }
  std::sort(candidates.begin(), candidates.end(), [](const ShellCandidate& left, const ShellCandidate& right) {
    return left.rank != right.rank ? left.rank < right.rank : left.key < right.key;
  });
  for (auto& candidate : candidates) {
    if (shells.size() >= k_max_shell_candidates) break;
    if (candidate.listed) {
      auto bytes = assets.read(candidate.listed->location);
      if (!bytes.empty()) shells.push_back({candidate.listed->path, std::move(bytes)});
      continue;
    }
    auto bytes = read_patch_file(candidate.loose);
    if (!bytes.empty()) shells.push_back({fo4::io::utf8(candidate.loose), std::move(bytes)});
  }
  return shells;
}

static std::vector<std::filesystem::path> asset_roots_with_output(
    const std::filesystem::path& data_dir,
    std::span<const std::filesystem::path> asset_roots_low_to_high,
    const std::filesystem::path& output_root) {
  std::vector<std::filesystem::path> roots(asset_roots_low_to_high.begin(), asset_roots_low_to_high.end());
  if (!data_dir.empty() && std::find(roots.begin(), roots.end(), data_dir) == roots.end()) {
    roots.insert(roots.begin(), data_dir);
  }
  if (!output_root.empty() &&
      std::find(roots.begin(), roots.end(), output_root) == roots.end()) {
    roots.push_back(output_root);
  }
  return roots;
}

std::optional<std::vector<std::byte>> read_vis_tome(const std::filesystem::path& data_dir,
                                   std::string_view plugin_folder,
                                   std::uint32_t cell_low24,
                                   std::span<const std::string> plugin_load_order,
                                   std::span<const std::filesystem::path> asset_roots_low_to_high,
                                   const std::filesystem::path& output_root) {
  const auto roots_low_to_high = asset_roots_with_output(data_dir, asset_roots_low_to_high, output_root);
  const auto loosePath = uvd_tome_path(data_dir, plugin_folder, cell_low24);
  const auto relative = fo4::io::generic_utf8(loosePath.lexically_relative(data_dir));
  if (relative.empty() || relative.rfind("..", 0) == 0) return {};
  bool saw_empty = false;
  for (auto root = roots_low_to_high.rbegin(); root != roots_low_to_high.rend(); ++root) {
    const auto archives = archive::archive_load_order(*root, {}, plugin_load_order);
    const auto assets = archive::AssetResolver::open(*root, archives);
    if (const auto location = assets.locate(relative); location.has_value()) {
      if (auto bytes = assets.read(*location); !bytes.empty()) {
        return bytes;
      }
      saw_empty = true;
    }
  }
  if (saw_empty) return std::vector<std::byte>{};
  return {};
}

std::vector<MaterialRun> material_runs(const PrepResult* prepared, std::size_t group_count) {
  std::vector<MaterialRun> runs;
  for (std::size_t index = 0; index < group_count; ++index) {
    const auto material = prepared != nullptr ? prepared->materials[index] : std::string{};
    if (prepared == nullptr || runs.empty() || runs.back().material != material) {
      runs.push_back(MaterialRun{material, {}});
    }
    runs.back().group_indices.push_back(index);
  }
  return runs;
}

nlohmann::json resolve_oc_template(std::span<const std::filesystem::path> roots_low_to_high,
                                   const std::filesystem::path& data_dir, const FormKey& cell,
                                   std::string_view source_plugin, std::string_view patch_plugin) {
  char prefix_buffer[9]{};
  std::snprintf(prefix_buffer, sizeof(prefix_buffer), "%08x", cell.local().value() & 0xFFFFFFu);
  const std::string cell_prefix = prefix_buffer;
  const auto wanted_plugin = lowered_text(source_plugin.empty() ? std::string(cell.owner().filename()) : std::string(source_plugin));
  TemplateSearch found;
  for (auto root = roots_low_to_high.rbegin(); root != roots_low_to_high.rend(); ++root) {
    search_templates(*root, cell_prefix, wanted_plugin, found);
  }
  const auto suggested_output = patch_plugin.empty() || found.suggested_root == nullptr
                                    ? std::string{}
                                    : suggested_output_oc(data_dir, patch_plugin, cell_prefix, found.suggested_id);
  return nlohmann::json{{"cell", cell.to_string()},
                        {"cellPrefix", cell_prefix},
                        {"dataDir", fo4::io::utf8(data_dir)},
                        {"templates", std::move(found.templates)},
                        {"suggestedSourceNif", found.suggested_source},
                        {"suggestedOutputOc", suggested_output},
                        {"truncated", found.truncated}};
}

}  // namespace fo4::previs
