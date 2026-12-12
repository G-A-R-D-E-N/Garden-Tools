#include "fo4/asset_pipeline/asset_collect.hpp"

#include "asset_file_read.hpp"
#include "fo4/archive/asset_scan.hpp"
#include "fo4/archive/ba2_texture.hpp"
#include "fo4/material/material_file.hpp"
#include "fo4/nif/material_link.hpp"
#include "fo4/nif/nif.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <deque>
#include <exception>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <utility>
#include <variant>
#include <vector>

namespace fo4::archive {
namespace {

std::string lower_text(std::string text) {
  std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return text;
}

bool ends_with(const std::string& text, std::string_view suffix) {
  return text.size() >= suffix.size() && text.compare(text.size() - suffix.size(), suffix.size(), suffix) == 0;
}

std::string dedupe_key(const std::string& path) {
  try {
    return normalize_asset_path(path);
  } catch (const AssetPathError&) {
    return lower_text(path);
  }
}

std::vector<std::string> nif_dependencies(std::span<const std::byte> bytes) {
  std::vector<std::string> found;
  const auto parsed = nif::read_nif(bytes);
  for (const auto& shape : nif::read_shapes(parsed)) {
    for (const auto& texture : shape.textures) {
      if (!texture.empty()) found.push_back(texture);
    }
    const auto material = lower_text(shape.material);
    if (ends_with(material, ".bgsm") || ends_with(material, ".bgem")) {
      found.push_back(nif::data_relative_material_path(shape.material));
    }
  }
  return found;
}

std::vector<std::string> material_dependencies(std::span<const std::byte> bytes) {
  std::vector<std::string> found;
  const auto file = material::read_material_file(bytes);
  for (const auto& field : file.fields) {
    const auto* text = std::get_if<std::string>(&field.value);
    if (text == nullptr || !ends_with(field.name, "Texture")) continue;
    const auto value = material::text(*text);
    if (ends_with(lower_text(std::string(value)), ".dds")) found.emplace_back(value);
  }
  return found;
}

void classify(CollectedAsset& asset, const AssetResolver& resolver, const AssetCollectOptions& options) {
  std::vector<std::string> candidates;
  try {
    candidates = asset_path_candidates(asset.path);
  } catch (const AssetPathError&) {
    asset.fate = AssetFate::unusable;
    asset.data_path = asset.path;
    return;
  }
  asset.data_path = candidates.back();
  for (const auto& candidate : candidates) {
    if (const auto loose = resolver.locate_loose(candidate)) {
      asset.fate = AssetFate::loose;
      asset.data_path = candidate;
      asset.location = AssetLocation{AssetOrigin::loose, *loose, 0, 0};
      asset.in_scope = options.scope_root.empty() || detail::path_is_inside(*loose, options.scope_root);
      return;
    }
  }
  for (const auto& candidate : candidates) {
    if (const auto located = resolver.locate_in_archives(candidate)) {
      asset.fate = AssetFate::archive;
      asset.data_path = candidate;
      asset.location = *located;
      return;
    }
  }
}

void check_packable(CollectedAsset& asset) {
  if (!asset.packable() || !ends_with(asset.data_path, ".dds")) return;
  try {
    build_ba2_texture_entry(asset.data_path, detail::read_file_u8(asset.location.loose_path), false);
  } catch (const std::exception& error) {
    asset.fate = AssetFate::unpackable;
    asset.detail = error.what();
  }
}

}  // namespace

std::string_view asset_fate_name(AssetFate fate) noexcept {
  switch (fate) {
    case AssetFate::loose: return "loose";
    case AssetFate::archive: return "archive";
    case AssetFate::missing: return "missing";
    case AssetFate::unusable: return "unusable";
    case AssetFate::unpackable: return "unpackable";
  }
  return "missing";
}

AssetCollection collect_assets(std::span<const std::string> paths, const AssetResolver& resolver,
                               const AssetCollectOptions& options) {
  AssetCollection result;
  std::set<std::string> seen;
  std::deque<std::pair<std::string, bool>> queue;
  const auto enqueue = [&](std::string path, bool discovered) {
    if (seen.insert(dedupe_key(path)).second) queue.emplace_back(std::move(path), discovered);
  };
  for (const auto& path : paths) enqueue(path, false);
  for (const auto& folder : options.folders) {
    try {
      const auto listed = resolver.list_report(folder, {}, false);
      for (const auto& entry : listed.entries) enqueue(entry.path, true);
    } catch (const std::exception& error) {
      result.warnings.push_back(folder + ": " + error.what());
    }
  }

  std::set<std::string> located;
  while (!queue.empty()) {
    auto [path, discovered] = std::move(queue.front());
    queue.pop_front();
    CollectedAsset asset;
    asset.path = std::move(path);
    asset.discovered = discovered;
    classify(asset, resolver, options);
    if (asset.fate != AssetFate::missing && asset.fate != AssetFate::unusable && !located.insert(asset.data_path).second) continue;
    check_packable(asset);

    const auto lowered = lower_text(asset.data_path);
    const bool expands = options.follow_dependencies && asset.packable() &&
                         (ends_with(lowered, ".nif") || ends_with(lowered, ".bgsm") || ends_with(lowered, ".bgem"));
    if (expands) {
      try {
        const auto bytes = resolver.read(asset.location);
        const auto found = ends_with(lowered, ".nif") ? nif_dependencies(bytes) : material_dependencies(bytes);
        for (const auto& dependency : found) enqueue(dependency, true);
      } catch (const std::exception& error) {
        result.warnings.push_back(asset.data_path + ": " + error.what());
      }
    }
    result.assets.push_back(std::move(asset));
  }
  return result;
}

}  // namespace fo4::archive
