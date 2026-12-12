#include "fo4/papyrus/script_shadowing.hpp"

#include "fo4/archive/ba2_reader.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <exception>
#include <system_error>
#include <utility>

namespace fo4::papyrus {

namespace {

namespace fs = std::filesystem;

std::string utf8(const fs::path& path) {
  const auto text = path.generic_u8string();
  return std::string(text.begin(), text.end());
}

std::int64_t modified_unix(const fs::path& path) {
  std::error_code ec;
  const auto stamp = fs::last_write_time(path, ec);
  if (ec) return 0;
  return std::chrono::duration_cast<std::chrono::seconds>(
             std::chrono::clock_cast<std::chrono::system_clock>(stamp).time_since_epoch())
      .count();
}

std::optional<fs::path> find_scripts_directory(const fs::path& data_dir, std::string& error) {
  std::error_code ec;
  fs::directory_iterator it(data_dir, ec);
  for (const fs::directory_iterator end; !ec && it != end; it.increment(ec)) {
    std::error_code kind;
    if (it->is_directory(kind) && text::equals_folded(utf8(it->path().filename()), "scripts")) return it->path();
  }
  if (ec) error = "Cannot read the Data folder: " + ec.message();
  return std::nullopt;
}

}  // namespace

bool holds_no_script_archive(std::string_view archive_name) {
  constexpr std::array<std::string_view, 8> k_non_script_kinds{" - textures",  " - meshes",    " - sounds",
                                                               " - voices",    " - materials", " - shaders",
                                                               " - interface", " - animations"};
  const auto folded = text::fold(archive_name);
  return std::ranges::any_of(k_non_script_kinds,
                             [&](std::string_view kind) { return folded.find(kind) != std::string::npos; });
}

std::vector<fs::path> loaded_script_archives(const fs::path& data_dir, std::span<const std::string> plugin_names) {
  std::vector<std::string> names{"Fallout4.esm"};
  for (const auto& plugin : plugin_names) {
    if (!text::equals_folded(plugin, "Fallout4.esm")) names.push_back(plugin);
  }
  std::vector<fs::path> archives;
  for (auto& path : archive::archive_load_order(data_dir, {}, names)) {
    if (!holds_no_script_archive(utf8(path.filename()))) archives.push_back(std::move(path));
  }
  return archives;
}

archive::AssetOpenResult open_script_assets(const fs::path& data_dir, std::span<const std::string> plugin_names) {
  std::vector<fs::path> roots;
  if (!data_dir.empty()) roots.push_back(data_dir);
  const auto archives = loaded_script_archives(data_dir, plugin_names);
  return archive::AssetResolver::open_roots(roots, archives, archive::ArchiveFailurePolicy::skip);
}

ScriptShadowReport find_loose_script_shadows(const fs::path& data_dir, std::span<const std::string> plugin_names) {
  ScriptShadowReport report;
  const auto scripts_dir = find_scripts_directory(data_dir, report.scan_error);
  if (!scripts_dir) return report;
  report.scripts_folder_found = true;

  const auto opened = open_script_assets(data_dir, plugin_names);
  const auto& assets = opened.resolver;
  report.archives_checked = assets.archives().size();
  for (const auto& failure : opened.failures) report.unreadable_archives.push_back(utf8(failure.path.filename()));

  std::error_code walk_error;
  for (fs::recursive_directory_iterator it(*scripts_dir, fs::directory_options::none, walk_error), end;
       !walk_error && it != end; it.increment(walk_error)) {
    std::error_code file_error;
    const bool regular = it->is_regular_file(file_error);
    if (file_error && report.scan_error.empty()) report.scan_error = "Cannot read a file in Data/Scripts: " + file_error.message();
    if (!regular || !text::equals_folded(utf8(it->path().extension()), ".pex")) continue;
    ++report.loose_scripts;

    std::string key;
    try {
      key = archive::normalize_asset_path(utf8(it->path().lexically_relative(data_dir)));
    } catch (const std::exception&) {
      continue;
    }

    ScriptShadow shadow;
    std::vector<archive::AssetLocation> locations;
    for (std::size_t i = assets.archives().size(); i-- > 0;) {
      const auto& reader = assets.archives()[i];
      const auto entry = reader.find(key);
      if (!entry) continue;
      shadow.archive_copies.push_back(
          {utf8(reader.path().filename()), reader.entries()[*entry].unpacked_size(), modified_unix(reader.path())});
      locations.push_back({archive::AssetOrigin::archive, {}, i, *entry});
    }
    if (shadow.archive_copies.empty()) continue;

    auto name = utf8(it->path().lexically_relative(*scripts_dir).replace_extension());
    std::ranges::replace(name, '/', ':');
    shadow.script = std::move(name);
    shadow.loose_file = utf8(it->path().lexically_relative(data_dir));
    std::error_code size_error;
    shadow.loose_size = static_cast<std::uint64_t>(fs::file_size(it->path(), size_error));
    shadow.loose_modified_unix = modified_unix(it->path());

    if (shadow.loose_size != shadow.archive_copies.front().size) {
      shadow.identical = false;
    } else if (shadow.loose_size <= k_shadow_compare_limit) {
      try {
        const auto loose = assets.read({archive::AssetOrigin::loose, it->path(), 0, 0});
        shadow.identical = loose == assets.read(locations.front());
      } catch (const std::exception&) {
        shadow.identical.reset();
      }
    }
    report.shadows.push_back(std::move(shadow));
  }

  if (walk_error && report.scan_error.empty()) report.scan_error = "Stopped reading Data/Scripts: " + walk_error.message();

  std::ranges::sort(report.shadows, [](const ScriptShadow& a, const ScriptShadow& b) {
    return text::compare_folded(a.script, b.script) < 0;
  });
  return report;
}

}  // namespace fo4::papyrus
