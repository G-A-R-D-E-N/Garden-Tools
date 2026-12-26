#include "fo4/archive/assets.hpp"

#include "fo4/io/path_text.hpp"
#include "fo4/text/encoding.hpp"
#include <algorithm>
#include <cctype>
#include <exception>
#include <new>
#include <fstream>
#include <map>
#include <set>
#include <system_error>

namespace fo4::archive {
namespace {

std::string lower(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

std::filesystem::path from_utf8(std::string_view text) {
  return std::filesystem::path(std::u8string(text.begin(), text.end()));
}

using io::utf8;

bool usable_root(const std::filesystem::path& root) {
  std::error_code root_ec;
  const auto root_status = std::filesystem::status(root, root_ec);
  if (!std::filesystem::exists(root_status)) {
    if (root_ec && root_ec != std::errc::no_such_file_or_directory &&
        root_ec != std::errc::not_a_directory) {
      throw Ba2Error("asset root is unreadable: " + utf8(root));
    }
    return false;
  }
  std::error_code probe_ec;
  const std::filesystem::directory_iterator probe(root, probe_ec);
  (void)probe;
  if (probe_ec) throw Ba2Error("asset root is unreadable: " + utf8(root));
  return true;
}

std::string root_key(const std::filesystem::path& root) {
  std::error_code ec;
  const auto canonical = std::filesystem::weakly_canonical(root, ec);
  const auto key = utf8(ec ? root : canonical);
#if defined(_WIN32)
  return text::fold(key);
#else
  return key;
#endif
}

std::vector<std::pair<std::string, std::filesystem::path>> list_files(const std::filesystem::path& dir) {
  std::vector<std::pair<std::string, std::filesystem::path>> files;
  std::error_code ec;
  if (!std::filesystem::is_directory(dir, ec)) return files;
  for (const auto& entry : std::filesystem::directory_iterator(dir)) {
    std::error_code entry_ec;
    const bool regular = entry.is_regular_file(entry_ec);
    if (entry_ec) throw Ba2Error("asset entry is unreadable: " + utf8(entry.path()));
    if (regular) files.emplace_back(text::fold(utf8(entry.path().filename())), entry.path());
  }
  std::sort(files.begin(), files.end());
  return files;
}

bool cached_kind(LooseLookupCache* cache, const std::filesystem::path& path, bool file) {
  std::error_code ec;
  const auto probe = [&] { return file ? std::filesystem::is_regular_file(path, ec) : std::filesystem::is_directory(path, ec); };
  if (!cache) return probe();
  auto& memo = file ? cache->files : cache->directories;
  if (const auto hit = memo.find(path.native()); hit != memo.end()) return hit->second;
  return memo.emplace(path.native(), probe()).first->second;
}

const std::vector<std::filesystem::path>& cached_listing(LooseLookupCache* cache, const std::filesystem::path& dir,
                                                         std::vector<std::filesystem::path>& scratch) {
  if (cache) {
    if (const auto hit = cache->listings.find(dir.native()); hit != cache->listings.end()) return hit->second;
  }
  std::vector<std::filesystem::path> children;
  std::error_code ec;
  for (const auto& entry : std::filesystem::directory_iterator(dir, ec)) children.push_back(entry.path());
  if (!cache) return scratch = std::move(children);
  return cache->listings.emplace(dir.native(), std::move(children)).first->second;
}

std::optional<std::filesystem::path> find_loose(const std::filesystem::path& dir, std::string_view key,
                                                LooseLookupCache* cache) {
  const auto slash = key.find('/');
  const bool last = slash == std::string_view::npos;
  const auto name = key.substr(0, slash);
  const auto descend = [&](const std::filesystem::path& match) -> std::optional<std::filesystem::path> {
    if (last) return match;
    return find_loose(match, key.substr(slash + 1), cache);
  };
  const auto exact = dir / from_utf8(name);
  const auto is_kind = [&](const std::filesystem::path& path) { return cached_kind(cache, path, last); };
  if (is_kind(exact)) {
    if (auto found = descend(exact)) return found;
  }
  if (!cached_kind(cache, dir, false)) return std::nullopt;
  std::vector<std::filesystem::path> folded;
  std::vector<std::filesystem::path> scratch;
  for (const auto& entry : cached_listing(cache, dir, scratch)) {
    if (entry == exact || !text::equals_folded(utf8(entry.filename()), name)) continue;
    if (is_kind(entry)) folded.push_back(entry);
  }
  std::sort(folded.begin(), folded.end());
  for (const auto& match : folded) {
    if (auto found = descend(match)) return found;
  }
  return std::nullopt;
}

bool may_hold_wanted(const std::filesystem::path& folder, std::string_view wanted_folder) {
  if (wanted_folder.empty())
    return true;
  try {
    auto key = normalize_asset_path(utf8(folder / "_"));
    key.pop_back();
    return key.starts_with(wanted_folder) || wanted_folder.starts_with(key);
  } catch (const AssetPathError&) {
    return false;
  }
}

void walk_loose(const std::filesystem::path& dir, const std::filesystem::path& root, int depth,
                std::string_view wanted_folder, std::vector<std::pair<std::string, std::filesystem::path>>& out,
                std::set<std::string>& ancestors) {
  constexpr int k_max_depth = 64;
  std::error_code ec;
  std::vector<std::filesystem::path> children;
  for (std::filesystem::directory_iterator it(dir, ec), end; !ec && it != end; it.increment(ec)) {
    children.push_back(it->path());
  }
  if (ec) throw Ba2Error("asset directory is unreadable: " + utf8(dir));
  std::sort(children.begin(), children.end());
  for (const auto& path : children) {
    std::error_code entry_ec;
    const auto entry_status = std::filesystem::status(path, entry_ec);
    if (depth == 0 && text::equals_folded(utf8(path.filename()), "data"))
      continue;
    // Constraint: a missing target is skipped, but any other status failure could hide a wanted file.
    if (!std::filesystem::status_known(entry_status)) {
      if (may_hold_wanted(path.lexically_relative(root), wanted_folder))
        throw Ba2Error("asset entry is unreadable: " + utf8(path));
      continue;
    }
    if (std::filesystem::is_directory(entry_status)) {
      if (!may_hold_wanted(path.lexically_relative(root), wanted_folder))
        continue;
      const auto key = root_key(path);
      if (depth < k_max_depth && ancestors.insert(key).second) {
        walk_loose(path, root, depth + 1, wanted_folder, out, ancestors);
        ancestors.erase(key);
      }
      continue;
    }
    if (!std::filesystem::is_regular_file(entry_status))
      continue;
    const auto relative = path.lexically_relative(root);
    try {
      out.emplace_back(normalize_asset_path(utf8(relative)), path);
    } catch (const AssetPathError&) {
    }
  }
}
}

std::string normalize_asset_path(std::string_view path) {
  if (path.find(':') != std::string_view::npos) throw AssetPathError("asset path must not contain a drive or stream name");
  auto text = lower(path);
  std::replace(text.begin(), text.end(), '\\', '/');
  std::vector<std::string> parts;
  std::size_t start = 0;
  while (start <= text.size()) {
    const auto end = std::min(text.find('/', start), text.size());
    const auto part = text.substr(start, end - start);
    if (part == "." || part == "..") throw AssetPathError("asset path must not contain . or .. components");
    if (!part.empty()) parts.push_back(part);
    start = end + 1;
  }
  if (!parts.empty() && parts.front() == "data") parts.erase(parts.begin());
  if (parts.empty()) throw AssetPathError("asset path is empty");
  std::string out;
  for (const auto& part : parts) {
    if (!out.empty()) out.push_back('/');
    out += part;
  }
  return out;
}

ArchiveLoadOrderReport report_archive_load_order(const std::filesystem::path& data_dir,
                                                 std::span<const std::string> ini_archives,
                                                 std::span<const std::string> plugins) {
  return report_archive_load_order_roots(std::span<const std::filesystem::path>(&data_dir, 1), ini_archives, plugins);
}

ArchiveLoadOrderReport report_archive_load_order_roots(std::span<const std::filesystem::path> roots,
                                                       std::span<const std::string> ini_archives,
                                                       std::span<const std::string> plugins) {
  ArchiveLoadOrderReport report;
  report.directory_readable = false;
  std::map<std::string, std::filesystem::path> winners;
  for (const auto& root : roots) {
    if (!usable_root(root)) continue;
    report.directory_readable = true;
    for (auto& [name, path] : list_files(root)) winners.emplace(std::move(name), std::move(path));
  }
  const std::vector<std::pair<std::string, std::filesystem::path>> files(winners.begin(), winners.end());
  auto& order = report.archives;
  std::set<std::string> added;
  const auto add = [&](const std::string& name, const std::filesystem::path& path) {
    if (added.insert(name).second) order.push_back(path);
  };
  for (const auto& listed : ini_archives) {
    const auto wanted = text::fold(listed);
    const auto it = std::lower_bound(files.begin(), files.end(), std::make_pair(wanted, std::filesystem::path{}));
    if (it != files.end() && it->first == wanted) {
      add(it->first, it->second);
    } else {
      report.missing.push_back(listed);
    }
  }
  for (const auto& plugin : plugins) {
    auto stem = text::fold(plugin);
    if (const auto dot = stem.rfind('.'); dot != std::string::npos) stem.resize(dot);
    for (const auto& [name, path] : files) {
      if (name == stem + ".ba2") add(name, path);
    }
    for (const auto& [name, path] : files) {
      if (!name.ends_with(".ba2")) continue;
      const std::string_view base(name.data(), name.size() - 4);
      const auto separator = base.rfind(" - ");
      if (separator != std::string_view::npos && separator + 3 < base.size() && base.substr(0, separator) == stem) {
        add(name, path);
      }
    }
  }
  return report;
}

std::vector<std::filesystem::path> archive_load_order(const std::filesystem::path& data_dir,
                                                      std::span<const std::string> ini_archives,
                                                      std::span<const std::string> plugins) {
  return report_archive_load_order(data_dir, ini_archives, plugins).archives;
}

AssetResolver AssetResolver::open(const std::filesystem::path& data_dir,
                                  std::span<const std::filesystem::path> archives) {
  if (data_dir.empty()) return open_roots({}, archives);
  return open_roots(std::span<const std::filesystem::path>(&data_dir, 1), archives);
}

AssetResolver AssetResolver::open_roots(std::span<const std::filesystem::path> roots,
                                        std::span<const std::filesystem::path> archives) {
  return open_roots(roots, archives, ArchiveFailurePolicy::fail).resolver;
}

AssetOpenResult AssetResolver::open_roots(std::span<const std::filesystem::path> roots,
                                          std::span<const std::filesystem::path> archives,
                                          ArchiveFailurePolicy policy) {
  AssetOpenResult result;
  auto& resolver = result.resolver;
  std::set<std::string> seen;
  for (const auto& root : roots) {
    if (!root.empty() && seen.insert(root_key(root)).second) resolver.roots_.push_back(root);
  }
  resolver.archives_.reserve(archives.size());
  for (std::size_t i = 0; i < archives.size(); ++i) {
    if (policy == ArchiveFailurePolicy::fail) {
      resolver.archives_.push_back(Ba2Reader::open(archives[i]));
      continue;
    }
    try {
      resolver.archives_.push_back(Ba2Reader::open(archives[i]));
    } catch (const std::bad_alloc&) {
      throw;
    } catch (const std::exception& error) {
      result.failures.push_back({i, archives[i], error.what()});
    }
  }
  return result;
}

namespace {

std::optional<std::filesystem::path> locate_loose_in_roots(const std::vector<std::filesystem::path>& roots,
                                                           const std::string& key, LooseLookupCache* cache = nullptr) {
  for (const auto& root : roots) {
    bool usable;
    if (!cache) {
      usable = usable_root(root);
    } else if (const auto hit = cache->usable_roots.find(root.native()); hit != cache->usable_roots.end()) {
      usable = hit->second;
    } else {
      usable = cache->usable_roots.emplace(root.native(), usable_root(root)).first->second;
    }
    if (!usable) continue;
    if (auto found = find_loose(root, key, cache)) return found;
  }
  return std::nullopt;
}

}

std::optional<AssetLocation> AssetResolver::locate(std::string_view data_relative_path) const {
  const auto key = normalize_asset_path(data_relative_path);
  if (const auto loose = locate_loose_in_roots(roots_, key)) {
    return AssetLocation{AssetOrigin::loose, *loose, 0, 0};
  }
  return locate_in_archives(key);
}

std::optional<AssetLocation> AssetResolver::locate(std::string_view data_relative_path, LooseLookupCache& cache) const {
  const auto key = normalize_asset_path(data_relative_path);
  if (const auto loose = locate_loose_in_roots(roots_, key, &cache)) {
    return AssetLocation{AssetOrigin::loose, *loose, 0, 0};
  }
  return locate_in_archives(key);
}

std::optional<std::filesystem::path> AssetResolver::locate_loose(std::string_view data_relative_path) const {
  return locate_loose_in_roots(roots_, normalize_asset_path(data_relative_path));
}

std::optional<AssetLocation> AssetResolver::locate_in_archives(std::string_view data_relative_path) const {
  const auto key = normalize_asset_path(data_relative_path);
  for (std::size_t i = archives_.size(); i-- > 0;) {
    if (const auto entry = archives_[i].find(key)) {
      return AssetLocation{AssetOrigin::archive, {}, i, *entry};
    }
    if (archives_[i].is_ambiguous(key)) return std::nullopt;
  }
  return std::nullopt;
}

std::optional<std::size_t> AssetResolver::ambiguous_archive(std::string_view data_relative_path) const {
  const auto key = normalize_asset_path(data_relative_path);
  for (std::size_t i = archives_.size(); i-- > 0;) {
    if (archives_[i].find(key)) return std::nullopt;
    if (archives_[i].is_ambiguous(key)) return i;
  }
  return std::nullopt;
}

AssetListResult AssetResolver::list_report(std::string_view prefix, std::string_view extension,
                                           bool include_shadowed) const {
  AssetListResult result;
  const auto wanted_prefix = prefix.empty() ? std::string() : normalize_asset_path(prefix);
  auto wanted_extension = lower(extension);
  if (!wanted_extension.empty() && wanted_extension.front() != '.') {
    wanted_extension.insert(wanted_extension.begin(), '.');
  }
  const auto wanted = [&](const std::string& path) {
    if (!wanted_prefix.empty() && path != wanted_prefix &&
        !(path.size() > wanted_prefix.size() && path.starts_with(wanted_prefix) && path[wanted_prefix.size()] == '/')) {
      return false;
    }
    if (wanted_extension.empty()) return true;
    return path.ends_with(wanted_extension);
  };
  const auto wanted_folder = wanted_prefix.empty() ? std::string() : wanted_prefix + '/';
  std::vector<AssetListing> found;
  std::set<std::string> keys;
  for (const auto& root : roots_) {
    if (!usable_root(root)) continue;
    std::vector<std::pair<std::string, std::filesystem::path>> loose;
    std::set<std::string> ancestors{root_key(root)};
    walk_loose(root, root, 0, wanted_folder, loose, ancestors);
    for (auto& [key, path] : loose) {
      if (!wanted(key)) continue;
      std::error_code ec;
      const auto size = std::filesystem::file_size(path, ec);
      keys.insert(key);
      found.push_back({std::move(key), {AssetOrigin::loose, std::move(path), 0, 0}, ec ? 0 : size, false});
    }
  }
  std::vector<std::vector<AssetListing>> per_archive(archives_.size());
  for (std::size_t i = 0; i < archives_.size(); ++i) {
    if (!archives_[i].has_name_table()) continue;
    const auto& entries = archives_[i].entries();
    for (std::size_t e = 0; e < entries.size(); ++e) {
      if (entries[e].path.empty()) continue;
      std::string key;
      try {
        key = normalize_asset_path(entries[e].path);
      } catch (const AssetPathError&) {
        continue;
      }
      if (!wanted(key)) continue;
      const auto resolved = archives_[i].find(key);
      if (!resolved || *resolved != e) continue;
      keys.insert(key);
      per_archive[i].push_back({std::move(key), {AssetOrigin::archive, {}, i, e}, entries[e].unpacked_size(), false});
    }
  }
  for (std::size_t i = 0; i < archives_.size(); ++i) {
    if (archives_[i].has_name_table()) continue;
    result.nameless_archives.push_back(i);
    for (const auto& key : keys) {
      if (const auto entry = archives_[i].find(key)) {
        per_archive[i].push_back({key, {AssetOrigin::archive, {}, i, *entry}, archives_[i].entries()[*entry].unpacked_size(), false});
      }
    }
  }
  for (std::size_t i = archives_.size(); i-- > 0;) {
    for (auto& item : per_archive[i]) found.push_back(std::move(item));
  }
  std::stable_sort(found.begin(), found.end(), [](const auto& x, const auto& y) { return x.path < y.path; });
  for (auto& item : found) {
    const bool shadowed = !result.entries.empty() && result.entries.back().path == item.path;
    if (shadowed && !include_shadowed) continue;
    item.shadowed = shadowed;
    result.entries.push_back(std::move(item));
  }
  return result;
}

std::vector<AssetListing> AssetResolver::list(std::string_view prefix, std::string_view extension,
                                              bool include_shadowed) const {
  return list_report(prefix, extension, include_shadowed).entries;
}

std::vector<std::byte> AssetResolver::read(const AssetLocation& location) const {
  if (location.origin == AssetOrigin::archive) return archives_.at(location.archive).extract(location.entry);
  std::ifstream stream(location.loose_path, std::ios::binary | std::ios::ate);
  if (!stream) throw Ba2Error("could not open loose asset: " + utf8(location.loose_path));
  const auto end = stream.tellg();
  if (end < 0) throw Ba2Error("could not size loose asset: " + utf8(location.loose_path));
  std::vector<std::byte> bytes(static_cast<std::size_t>(end));
  stream.seekg(0, std::ios::beg);
  if (!bytes.empty()) {
    stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!stream) throw Ba2Error("could not read loose asset: " + utf8(location.loose_path));
  }
  return bytes;
}

}

#include "fo4/archive/asset_scan.hpp"

#include "fo4/plugin_core/reader.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/localized_fields.hpp"
#include "fo4/schema/scalar.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <optional>
#include <string>
#include <string_view>

namespace fo4::archive {
namespace {

Signature sig(std::string_view text) { return Signature::from_string(text); }

std::string rooted_path(std::string_view text, std::string_view root) {
  std::string folded;
  folded.reserve(text.size());
  for (const char ch : text) {
    folded.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
  }
  std::replace(folded.begin(), folded.end(), '\\', '/');
  folded.erase(0, folded.find_first_not_of("/ "));
  const std::string prefix = std::string{root} + '/';
  if (folded.starts_with("data/")) return folded;
  if (folded.compare(0, prefix.size(), prefix) == 0) return folded;
  return prefix + folded;
}

std::optional<std::string_view> path_text(const Subrecord& subrecord) noexcept {
  const auto& data = subrecord.data;
  const auto nul = std::find(data.begin(), data.end(), std::byte{0});
  if (nul == data.begin() || nul == data.end()) return std::nullopt;
  const auto* begin = reinterpret_cast<const char*>(data.data());
  return std::string_view{begin, static_cast<std::size_t>(nul - data.begin())};
}

struct ExtensionRoot {
  std::string_view extension;
  std::string_view root;
};

constexpr std::array<ExtensionRoot, 11> k_asset_extensions{{
    {".nif", "meshes"},
    {".hkx", "meshes"},
    {".dds", "textures"},
    {".bgsm", "materials"},
    {".bgem", "materials"},
    {".wav", "sound"},
    {".xwm", "sound"},
    {".fuz", "sound"},
    {".swf", "interface"},
    {".pex", "scripts"},
    {".seq", "seq"},
}};

constexpr std::array<std::string_view, 8> k_data_roots{
    {"meshes", "textures", "materials", "sound", "interface", "scripts", "seq", "music"}};

std::string lowered_slashed(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (const char ch : text) {
    out.push_back(ch == '\\' ? '/' : static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
  }
  out.erase(0, out.find_first_not_of("/ "));
  return out;
}

const ExtensionRoot* asset_extension(std::string_view path) {
  const auto dot = path.rfind('.');
  if (dot == std::string_view::npos || path.find('/', dot) != std::string_view::npos) return nullptr;
  const auto ext = path.substr(dot);
  for (const auto& entry : k_asset_extensions) {
    if (ext == entry.extension) return &entry;
  }
  return nullptr;
}

}

std::vector<std::string> record_asset_paths(const Record& record) {
  static constexpr std::array<std::string_view, 7> k_path_subrecords{
      {"MODL", "MOD2", "MOD3", "MOD4", "MOD5", "ICON", "MICO"}};
  const auto rec = record.header.signature;
  std::vector<std::string> out;
  for (const auto& subrecord : record.subrecords) {
    bool wanted = false;
    for (const auto name : k_path_subrecords) {
      if (subrecord.signature == sig(name)) {
        wanted = true;
        break;
      }
    }
    if (!wanted) continue;
    if (subrecord.signature == sig("MODL") && (rec == sig("ARMO") || rec == sig("ARMA"))) continue;
    if ((subrecord.signature == sig("MOD3") || subrecord.signature == sig("MOD5")) && rec != sig("ARMA")) continue;
    if (const auto text = path_text(subrecord)) {
      const bool mesh = subrecord.signature != sig("ICON") && subrecord.signature != sig("MICO");
      std::string path = rooted_path(*text, mesh ? "meshes" : "textures");
      if (std::find(out.begin(), out.end(), path) == out.end()) out.push_back(std::move(path));
    }
  }
  return out;
}

std::vector<std::string> record_schema_asset_strings(const Record& record) {
  std::vector<std::string> out;
  for (const auto& field : schema::scalar_fields(record.header.signature)) {
    if (field.scalar.storage != schema::ScalarStorage::zstring || field.scalar.localized ||
        schema::is_localized_field(field.record, field.scalar.subrecord)) {
      continue;
    }
    const auto resolved = schema::resolve_field_slots(record, schema::scalar_field_shape(field.scalar),
                                                      field.scalar.address);
    for (const auto& slot : resolved.slots) {
      if (!slot.valid) continue;
      std::string text;
      try {
        const auto bytes = schema::scalar_slot_bytes(record.subrecords[slot.subrecord].data, slot, field.scalar);
        text = schema::decode_scalar(bytes, field.scalar);
      } catch (const schema::ScalarError&) {
        continue;
      }
      auto path = lowered_slashed(text);
      if (asset_extension(path) == nullptr) continue;
      if (std::find(out.begin(), out.end(), path) == out.end()) out.push_back(std::move(path));
    }
  }
  return out;
}

std::vector<AssetReference> collect_asset_references(const Plugin& plugin, bool include_overrides) {
  std::vector<AssetReference> out;
  for (const auto* record : collect_records(plugin)) {
    if (record == nullptr || record->header.signature == sig("TES4") ||
        (!include_overrides && record->form_key.owner() != plugin.key)) {
      continue;
    }
    for (auto& path : record_schema_asset_strings(*record)) {
      out.push_back(AssetReference{record->form_key, std::move(path)});
    }
  }
  return out;
}

std::vector<std::string> asset_path_candidates(std::string_view path) {
  auto normalized = normalize_asset_path(path);
  const auto* entry = asset_extension(normalized);
  const auto slash = normalized.find('/');
  const auto first = std::string_view{normalized}.substr(0, slash);
  const bool rooted = slash != std::string::npos &&
                      (entry != nullptr
                           ? first == entry->root
                           : std::find(k_data_roots.begin(), k_data_roots.end(), first) != k_data_roots.end());
  std::vector<std::string> out;
  if (entry != nullptr && !rooted) {
    out.push_back(normalized);
    out.push_back(std::string{entry->root} + '/' + normalized);
  } else {
    out.push_back(std::move(normalized));
  }
  return out;
}

std::vector<MissingAsset> find_missing_assets(const Plugin& plugin, const AssetResolver& resolver) {
  std::vector<MissingAsset> out;
  for (const auto* record : collect_records(plugin)) {
    if (record == nullptr) continue;
    for (auto& path : record_asset_paths(*record)) {
      std::optional<AssetLocation> found;
      try {
        found = resolver.locate(path);
      } catch (const AssetPathError&) {
        continue;
      }
      if (!found.has_value()) out.push_back(MissingAsset{record->form_key, std::move(path)});
    }
  }
  return out;
}

}

#include "fo4/archive/path_filter.hpp"

#include <algorithm>
#include <cctype>
#include <stdexcept>

namespace fo4::archive {
namespace {

std::string filter_lower(std::string_view value) {
    std::string out(value);
    std::ranges::transform(out, out.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
    return out;
}

}

PathFilter::PathFilter(std::string filter, std::string_view mode, std::chrono::milliseconds regex_timeout) {
    if (filter.empty()) return;
    const auto normalized = filter_lower(mode);
    if (normalized.empty() || normalized == "simple") {
        simple_ = filter_lower(filter);
        return;
    }
    if (normalized == "wildcard") {
        std::string expression{"^"};
        for (const char ch : filter) {
            if (ch == '*') {
                expression += ".*";
            } else if (ch == '?') {
                expression += '.';
            } else {
                if (std::string_view{".^$|()[]{}+\\"}.find(ch) != std::string_view::npos) expression.push_back('\\');
                expression.push_back(ch);
            }
        }
        expression += '$';
        pattern_.emplace(expression, true, regex_timeout);
        return;
    }
    if (normalized == "regex") {
        pattern_.emplace(filter, true, regex_timeout);
        return;
    }
    throw std::invalid_argument("filterMode must be simple, wildcard, or regex");
}

bool PathFilter::matches(std::string_view path) const {
    if (!simple_.empty()) return filter_lower(path).find(simple_) != std::string::npos;
    if (pattern_) return pattern_->search(path);
    return true;
}

}
