#include "fo4/loadorder/mo2_profile.hpp"

#include "fo4/core/constants.hpp"
#include "fo4/core/error.hpp"
#include "fo4/core/ini.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <optional>
#include <set>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>
#endif

namespace fo4::loadorder {
namespace {

constexpr std::string_view k_base_token = "%BASE_DIR%";
constexpr const char* k_stock_folders[] = {"Stock Folder", "Game Folder Files", "Stock Game", "Stock Game Folder"};
constexpr const char* k_game_inis[] = {"Fallout4.ini", "Fallout4Prefs.ini", "Fallout4Custom.ini"};
constexpr const char* k_archive_list_keys[] = {"sArchiveList",           "sResourceStartUpArchiveList",
                                               "sResourceArchiveList",   "sResourceArchiveList2",
                                               "sResourceIndexFileList", "sResourceArchive2List"};

bool starts_with_ci(std::string_view source, std::string_view prefix) {
  return source.size() >= prefix.size() && text::equals_folded(source.substr(0, prefix.size()), prefix);
}

bool ends_with_ci(std::string_view source, std::string_view suffix) {
  return source.size() >= suffix.size() && text::equals_folded(source.substr(source.size() - suffix.size()), suffix);
}

std::string_view trim(std::string_view text) {
  constexpr std::string_view spaces = " \t\r\n\v\f";
  const auto first = text.find_first_not_of(spaces);
  if (first == std::string_view::npos) return {};
  const auto last = text.find_last_not_of(spaces);
  return text.substr(first, last - first + 1);
}

bool is_single_folder_name(std::string_view name, bool allow_colon) {
  return !name.empty() && name != "." && name != ".." && name.find_first_of("/\\") == std::string_view::npos &&
         (allow_colon || name.find(':') == std::string_view::npos);
}

void replace_all(std::string& text, std::string_view from, std::string_view to) {
  for (std::string::size_type at = 0; (at = text.find(from, at)) != std::string::npos; at += to.size()) {
    text.replace(at, from.size(), to);
  }
}

std::vector<std::string> read_lines(const std::filesystem::path& path) {
  std::vector<std::string> lines;
  std::error_code ec;
  const auto status = std::filesystem::status(path, ec);
  if (status.type() == std::filesystem::file_type::not_found || (!ec && !std::filesystem::is_regular_file(status)))
    return lines;
  std::istringstream in{io::read_text_file(path)};
  for (std::string line; std::getline(in, line);)
    lines.push_back(std::move(line));
  return lines;
}

std::string unwrap(std::string_view raw) {
  constexpr std::string_view prefix = "@ByteArray(";
  auto value = trim(raw);
  if (value.size() > prefix.size() && starts_with_ci(value, prefix) && value.back() == ')') {
    value = value.substr(prefix.size(), value.size() - prefix.size() - 1);
  }
  std::string result{value};
  replace_all(result, "\\\\", "\\");
  return result;
}

std::map<std::string, std::string> read_ini(const std::filesystem::path& path) {
  std::map<std::string, std::string> values;
  for (const auto& raw : read_lines(path)) {
    const auto line = trim(raw);
    if (line.empty() || line.front() == ';' || line.front() == '#') continue;
    const auto split = line.find('=');
    if (split == std::string::npos) continue;
    values.insert_or_assign(text::fold(trim(line.substr(0, split))), unwrap(line.substr(split + 1)));
  }
  return values;
}

#if defined(_WIN32)
constexpr bool k_windows = true;
#else
constexpr bool k_windows = false;
#endif

bool drive_qualified(std::string_view value) {
  return value.size() >= 2 && std::isalpha(static_cast<unsigned char>(value[0])) && value[1] == ':';
}

std::filesystem::path join_utf8(const std::filesystem::path& base, std::string_view tail) {
  return tail.empty() ? base : base / io::from_utf8(tail);
}

std::filesystem::path resolve_ci(std::filesystem::path base, std::string_view rest) {
  std::error_code ec;
  while (!rest.empty()) {
    const auto cut = rest.find('/');
    const auto part = rest.substr(0, cut);
    const auto tail = rest;
    rest = cut == std::string_view::npos ? std::string_view{} : rest.substr(cut + 1);
    if (part.empty() || part == ".") continue;
    auto next = base / io::from_utf8(part);
    if (!std::filesystem::exists(next, ec)) {
      ec.clear();
      bool found = false;
      for (std::filesystem::directory_iterator it{base, ec}, end; !ec && it != end; it.increment(ec)) {
        if (text::equals_folded(io::utf8(it->path().filename()), part)) {
          next = it->path();
          found = true;
          break;
        }
      }
      if (!found) return join_utf8(base, tail);
    }
    base = std::move(next);
  }
  return base;
}

std::string swap_slashes(std::string_view value) {
  std::string text{value};
  std::replace(text.begin(), text.end(), '\\', '/');
  return text;
}

std::optional<std::filesystem::path> map_drive(std::string_view value, const std::filesystem::path& prefix,
                                               const std::filesystem::path& host_root) {
  auto rest = swap_slashes(value.substr(2));
  rest.erase(0, std::min(rest.find_first_not_of('/'), rest.size()));
  const auto letter = static_cast<char>(std::tolower(static_cast<unsigned char>(value[0])));
  if (letter == 'z') return resolve_ci(host_root, rest);
  if (prefix.empty()) return std::nullopt;
  std::error_code ec;
  for (const auto& mapped : {prefix / "dosdevices" / (std::string(1, letter) + ':'),
                             prefix / ("drive_" + std::string(1, letter))}) {
    if (std::filesystem::is_directory(mapped, ec)) return resolve_ci(mapped, rest);
  }
  return std::nullopt;
}

std::vector<std::filesystem::path> wine_prefixes([[maybe_unused]] const std::filesystem::path& instance_dir) {
  std::vector<std::filesystem::path> prefixes;
#if !defined(_WIN32)
  std::error_code ec;
  auto dir = std::filesystem::absolute(instance_dir, ec).lexically_normal();
  for (auto parent = dir.parent_path();; dir = parent, parent = dir.parent_path()) {
    if (std::filesystem::is_directory(dir / "dosdevices", ec)) {
      prefixes.push_back(dir);
      break;
    }
    if (parent == dir) break;
  }
  if (const char* env = std::getenv("WINEPREFIX"); env != nullptr && *env != '\0') prefixes.push_back(io::from_utf8(env));
  if (const char* env = std::getenv("HOME"); env != nullptr && *env != '\0') {
    const auto home = io::from_utf8(env);
    prefixes.push_back(home / ".wine");
    for (const auto& steam : {home / ".steam" / "steam", home / ".local" / "share" / "Steam"}) {
      for (std::filesystem::directory_iterator it{steam / "steamapps" / "compatdata", ec}, end; !ec && it != end;
           it.increment(ec)) {
        prefixes.push_back(it->path() / "pfx");
      }
      ec.clear();
    }
  }
#endif
  return prefixes;
}

std::filesystem::path native_path(std::string value, [[maybe_unused]] const std::vector<std::filesystem::path>& prefixes) {
  if constexpr (k_windows) {
    return io::from_utf8(value);
  } else {
    const auto trimmed = trim(value);
    if (drive_qualified(trimmed) && std::tolower(static_cast<unsigned char>(trimmed[0])) != 'z') {
      std::optional<std::filesystem::path> first;
      std::error_code ec;
      for (const auto& prefix : prefixes) {
        auto mapped = map_drive(trimmed, prefix, "/");
        if (!mapped) continue;
        if (std::filesystem::exists(*mapped, ec)) return *mapped;
        if (!first) first = std::move(mapped);
      }
      if (first) return *first;
    }
    return mo2_wine_native_path(trimmed, {});
  }
}

std::filesystem::path to_path(std::string value, const Mo2PathTranslator& translate) {
  return translate ? translate(std::move(value)) : io::from_utf8(value);
}

std::filesystem::path expand_dir(std::string value, const std::filesystem::path& base,
                                 const Mo2PathTranslator& translate) {
  replace_all(value, k_base_token, io::utf8(base));
  auto result = to_path(std::move(value), translate);
  if (result.is_relative()) result = base / result;
  std::error_code ec;
  auto absolute = std::filesystem::absolute(result, ec);
  return (ec ? result : absolute).lexically_normal();
}

bool is_plugin_file(const std::filesystem::path& file) {
  const auto ext = text::fold(io::utf8(file.extension()));
  return ext == ".esp" || ext == ".esm" || ext == ".esl";
}

std::map<std::string, std::filesystem::path> plugin_files_in(const std::vector<std::filesystem::path>& roots,
                                                             std::filesystem::path* unreadable) {
  std::map<std::string, std::filesystem::path> resolved;
  for (const auto& root : roots) {
    std::error_code ec;
    const auto type = std::filesystem::status(root, ec).type();
    if (type == std::filesystem::file_type::not_found)
      continue;
    if (!ec && type != std::filesystem::file_type::directory)
      continue;
    for (std::filesystem::directory_iterator it{root, ec}, end; !ec && it != end; it.increment(ec)) {
      if (!is_plugin_file(it->path()))
        continue;
      std::error_code entry_ec;
      const auto entry = it->status(entry_ec).type();
      if (entry == std::filesystem::file_type::regular) {
        resolved.insert_or_assign(text::fold(io::utf8(it->path().filename())), it->path());
      } else if (entry_ec && entry != std::filesystem::file_type::not_found && unreadable != nullptr) {
        *unreadable = it->path();
      }
    }
    if (ec && unreadable != nullptr)
      *unreadable = root;
  }
  return resolved;
}

}  // namespace

std::filesystem::path mo2_wine_native_path(std::string_view value, const std::filesystem::path& wine_prefix,
                                           const std::filesystem::path& host_root) {
  value = trim(value);
  if (drive_qualified(value)) {
    if (auto mapped = map_drive(value, wine_prefix, host_root)) return *mapped;
  }
  return io::from_utf8(swap_slashes(value));
}

Mo2Instance read_mo2_instance(const std::filesystem::path& instance_dir, const Mo2PathTranslator& override_translate) {
  const Mo2PathTranslator translate =
      override_translate ? override_translate
                         : Mo2PathTranslator{[prefixes = wine_prefixes(instance_dir)](std::string value) {
                             return native_path(std::move(value), prefixes);
                           }};
  const auto values = read_ini(instance_dir / "ModOrganizer.ini");
  const auto value_or = [&values](const char* key, const std::string& fallback) {
    const auto found = values.find(key);
    return found == values.end() || found->second.empty() ? fallback : found->second;
  };

  Mo2Instance instance;
  instance.instance_dir = instance_dir;
  instance.selected_profile = value_or("selected_profile", "Default");
  instance.base_dir = expand_dir(value_or("base_directory", io::utf8(instance_dir)), instance_dir, translate);
  instance.mods_dir = expand_dir(value_or("mod_directory", "%BASE_DIR%/mods"), instance.base_dir, translate);
  instance.overwrite_dir =
      expand_dir(value_or("overwrite_directory", "%BASE_DIR%/overwrite"), instance.base_dir, translate);
  instance.profiles_dir =
      expand_dir(value_or("profiles_directory", "%BASE_DIR%/profiles"), instance.base_dir, translate);

  const auto game = value_or("gamepath", "");
  if (!game.empty()) instance.game_path = to_path(game, translate);
  const auto lookup = [&instance](const std::filesystem::path& path) {
    std::error_code ec;
    const auto type = std::filesystem::status(path, ec).type();
    if (ec && type != std::filesystem::file_type::not_found)
      instance.unreadable_data_dir = path;
    return type;
  };
  if (!instance.game_path.empty()) {
    instance.data_dir = resolve_ci(instance.game_path, "Data");
    std::error_code ec;
    auto nearest = instance.game_path;
    while (nearest.has_relative_path() &&
           std::filesystem::status(nearest, ec).type() == std::filesystem::file_type::not_found) {
      nearest = nearest.parent_path();
    }
    std::filesystem::directory_iterator{nearest, ec};
    if (ec && ec != std::errc::no_such_file_or_directory) instance.unreadable_data_dir = nearest;
  }
  if (instance.unreadable_data_dir.empty() && lookup(instance.data_dir) != std::filesystem::file_type::directory) {
    for (const char* folder : k_stock_folders) {
      const auto data = resolve_ci(instance_dir, std::string{folder} + "/Data");
      const auto master = lookup(resolve_ci(data, k_game_master));
      if (master != std::filesystem::file_type::none && master != std::filesystem::file_type::not_found) {
        instance.data_dir = data;
        break;
      }
    }
  }
  return instance;
}

Mo2Profile read_mo2_mod_list(const Mo2Instance& instance, std::string_view profile) {
  if (!is_single_folder_name(profile, false)) throw std::invalid_argument("MO2 profile name must be a single folder name");
  Mo2Profile result;
  result.name = std::string{profile};
  const auto dir = instance.profiles_dir / io::from_utf8(profile);
  for (const auto& raw : read_lines(dir / "modlist.txt")) {
    const auto line = trim(raw);
    if (line.empty() || (line.front() != '+' && line.front() != '-' && line.front() != '*')) continue;
    const auto name = trim(line.substr(1));
    if (name.empty()) continue;
    if (!is_single_folder_name(name, true)) {
      throw std::invalid_argument("modlist.txt names a mod that is not a single folder name: " + std::string{name});
    }
    result.mods_high_to_low.push_back(Mo2Mod{std::string{name}, line.front() == '+', ends_with_ci(name, "_separator")});
  }
  return result;
}

Mo2Profile read_mo2_profile(const Mo2Instance& instance, std::string_view profile) {
  auto result = read_mo2_mod_list(instance, profile);
  result.plugins = read_plugin_list(instance.profiles_dir / io::from_utf8(profile) / "plugins.txt");
  return result;
}

std::vector<std::filesystem::path> mo2_asset_roots_low_to_high(const Mo2Instance& instance, const Mo2Profile& profile) {
  std::vector<std::filesystem::path> roots;
  if (!instance.data_dir.empty()) roots.push_back(instance.data_dir);
  for (auto mod = profile.mods_high_to_low.rbegin(); mod != profile.mods_high_to_low.rend(); ++mod) {
    if (mod->enabled && !mod->is_separator) roots.push_back(instance.mods_dir / io::from_utf8(mod->name));
  }
  roots.push_back(instance.overwrite_dir);
  return roots;
}

std::map<std::string, std::filesystem::path> mo2_resolve_plugin_paths(const Mo2Instance& instance,
                                                                      const Mo2Profile& profile) {
  return plugin_files_in(mo2_asset_roots_low_to_high(instance, profile), nullptr);
}

namespace {

bool same_selection(const Mo2Profile& a, const Mo2Profile& b) {
  return std::equal(a.mods_high_to_low.begin(), a.mods_high_to_low.end(), b.mods_high_to_low.begin(),
                    b.mods_high_to_low.end(),
                    [](const Mo2Mod& x, const Mo2Mod& y) { return x.name == y.name && x.enabled == y.enabled; }) &&
         std::equal(a.plugins.entries.begin(), a.plugins.entries.end(), b.plugins.entries.begin(),
                    b.plugins.entries.end(),
                    [](const auto& x, const auto& y) { return x.name == y.name && x.active == y.active; });
}

std::optional<std::filesystem::path> first_ccc_file(const std::filesystem::path& data_dir) {
  if (data_dir.empty()) return std::nullopt;
  std::error_code ec;
  std::vector<std::filesystem::path> found;
  for (std::filesystem::directory_iterator it{data_dir.parent_path(), ec}, end; !ec && it != end; it.increment(ec)) {
    if (!text::equals_folded(io::utf8(it->path().extension()), ".ccc"))
      continue;
    std::error_code entry_ec;
    const auto type = it->status(entry_ec).type();
    if (type == std::filesystem::file_type::regular) {
      found.push_back(it->path());
    } else if (entry_ec && type != std::filesystem::file_type::not_found) {
      throw fo4::io_error("the game folder cannot be read: " + io::utf8(it->path()));
    }
  }
  if (ec && ec != std::errc::no_such_file_or_directory) {
    throw fo4::io_error("the game folder cannot be read: " + io::utf8(data_dir.parent_path()));
  }
  if (found.empty()) return std::nullopt;
  return *std::min_element(found.begin(), found.end());
}

}  // namespace

std::vector<std::filesystem::path> mo2_active_plugin_paths(const Mo2Instance& instance, const Mo2Profile& profile,
                                                           OfficialTable table) {
  std::error_code mods_ec;
  const auto modlist = instance.profiles_dir / fo4::io::from_utf8(profile.name) / "modlist.txt";
  if (!std::filesystem::is_regular_file(modlist, mods_ec)) {
    throw fo4::io_error("the MO2 profile has no mod list: " + fo4::io::utf8(modlist));
  }
  const bool uses_mods = std::any_of(profile.mods_high_to_low.begin(), profile.mods_high_to_low.end(),
                                     [](const Mo2Mod& mod) { return mod.enabled && !mod.is_separator; });
  if (uses_mods && !std::filesystem::is_directory(instance.mods_dir, mods_ec)) {
    throw fo4::io_error("the MO2 mods folder does not exist: " + fo4::io::utf8(instance.mods_dir));
  }
  if (!instance.unreadable_data_dir.empty()) {
    throw fo4::io_error("the game Data folder cannot be read: " + fo4::io::utf8(instance.unreadable_data_dir));
  }
  std::filesystem::path unreadable;
  const auto resolved = plugin_files_in(mo2_asset_roots_low_to_high(instance, profile), &unreadable);
  if (!unreadable.empty())
    throw fo4::io_error("the MO2 profile cannot be read completely: " + fo4::io::utf8(unreadable));
  if (!same_selection(profile, read_mo2_profile(instance, profile.name))) {
    throw fo4::io_error("the MO2 profile changed while it was read");
  }
  std::vector<std::string> implicit{std::string{k_game_master}};
  for (auto& name : official_plugin_names(table)) implicit.push_back(std::move(name));
  if (const auto ccc = first_ccc_file(instance.data_dir)) {
    for (auto& name : read_ccc(*ccc)) implicit.push_back(std::move(name));
  }
  std::vector<std::filesystem::path> ordered;
  std::set<std::string> seen;
  const auto add = [&](const std::string& name) {
    const auto key = text::fold(name);
    if (key.empty() || !seen.insert(key).second) return;
    if (const auto found = resolved.find(key); found != resolved.end()) ordered.push_back(found->second);
  };
  for (const auto& name : implicit) add(name);
  for (const auto& entry : profile.plugins.entries) {
    if (entry.active) add(entry.name);
  }
  return ordered;
}

std::filesystem::path my_games_config_dir() {
  std::filesystem::path dir;
#if defined(_WIN32)
  PWSTR documents = nullptr;
  if (SUCCEEDED(::SHGetKnownFolderPath(FOLDERID_Documents, KF_FLAG_DEFAULT, nullptr, &documents))) {
    dir = std::filesystem::path(documents) / "My Games" / "Fallout4";
  }
  ::CoTaskMemFree(documents);
#endif
  return dir;
}

std::vector<std::string> read_ini_archive_list(const std::filesystem::path& mo2_instance_dir, std::string_view mo2_profile,
                                               const std::filesystem::path& my_games_dir) {
  auto config_dir = my_games_dir;
  if (!mo2_instance_dir.empty()) {
    const auto instance = read_mo2_instance(mo2_instance_dir);
    const std::string_view name = mo2_profile.empty() ? std::string_view{instance.selected_profile} : mo2_profile;
    if (!is_single_folder_name(name, false)) throw std::invalid_argument("MO2 profile name must be a single folder name");
    const auto profile_dir = instance.profiles_dir / io::from_utf8(name);
    const auto settings = read_ini(profile_dir / "settings.ini");
    const auto local = settings.find("localsettings");
    if (local != settings.end() && text::equals_folded(local->second, "true")) config_dir = profile_dir;
  }
  std::vector<std::string> names;
  if (config_dir.empty()) return names;
  std::vector<std::filesystem::path> cascade;
  for (const char* file : k_game_inis) cascade.push_back(resolve_ci(config_dir, file));
  core::IniDocument ini;
  std::string error;
  if (!ini.load_cascade(cascade, error)) throw std::runtime_error(error);
  for (const char* key : k_archive_list_keys) {
    auto list = ini.get_string("Archive", key).value_or(std::string_view{});
    while (!list.empty()) {
      const auto comma = list.find(',');
      auto entry = list.substr(0, comma);
      list = comma == std::string_view::npos ? std::string_view{} : list.substr(comma + 1);
      entry.remove_prefix(std::min(entry.find_first_not_of(" \t"), entry.size()));
      if (!entry.empty()) names.emplace_back(entry);
    }
  }
  return names;
}

}  // namespace fo4::loadorder
