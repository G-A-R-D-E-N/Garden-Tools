#include "fo4/archive/ba2_mod_export.hpp"

#include "fo4/archive/ba2.hpp"
#include "fo4/archive/ba2_hash.hpp"
#include "fo4/archive/ba2_texture.hpp"
#include "fo4/archive/path_filter.hpp"
#include "fo4/io/file_io.hpp"
#include "fo4/io/held_directory.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/io/sha256.hpp"
#include "fo4/policy/official.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <system_error>

namespace fo4::archive {
namespace {

namespace fs = std::filesystem;

// Constraint: held across each export run (with its rollback) and each discard, not between them.
std::mutex export_mutex;

std::string lower_ascii(std::string_view value) {
  std::string out(value);
  std::ranges::transform(out, out.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return out;
}

std::string trimmed(std::string_view value) {
  std::size_t begin = 0;
  std::size_t end = value.size();
  while (begin < end && std::isspace(static_cast<unsigned char>(value[begin]))) ++begin;
  while (end > begin && std::isspace(static_cast<unsigned char>(value[end - 1]))) --end;
  return std::string(value.substr(begin, end - begin));
}

std::string slashes_forward(std::string_view value) {
  std::string out(value);
  std::ranges::replace(out, '\\', '/');
  return out;
}

Ba2OpError op_error(std::string code, std::string message) {
  return Ba2OpError{std::move(code), std::move(message)};
}

bool is_protected_archive_name(const fs::path& path) {
  const auto name = io::utf8(path.filename());
  return policy::is_official_archive_name(name) || policy::is_creation_club_archive_name(name);
}

bool lies_under(const fs::path& base, const fs::path& candidate) {
  const auto rel = candidate.lexically_normal().lexically_relative(base.lexically_normal());
  return !rel.empty() && rel != "." && *rel.begin() != "..";
}

bool really_lies_under(const fs::path& base, const fs::path& candidate) {
  std::error_code ec;
  const auto real_base = fs::weakly_canonical(base, ec);
  const auto real_candidate = ec ? fs::path{} : fs::weakly_canonical(candidate, ec);
  return lies_under(base, candidate) && !ec && lies_under(real_base, real_candidate);
}

fs::path relative_fs_path(std::string_view backslash_path) {
  return io::from_utf8(slashes_forward(backslash_path));
}

std::string relative_to(const fs::path& file, const fs::path& base) {
  return io::utf8(file.lexically_normal().lexically_relative(base.lexically_normal()));
}

std::string dest_key(const fs::path& dest) {
  std::error_code ec;
  const auto resolved = fs::weakly_canonical(dest, ec);
  return lower_ascii(io::generic_utf8((ec ? dest : resolved).lexically_normal()));
}

std::string normal_relative(std::string_view raw) {
  auto normal = io::generic_utf8(relative_fs_path(sanitize_relative_archive_path(raw)).lexically_normal());
  std::ranges::replace(normal, '/', '\\');
  return normal;
}

std::string filter_mode_name(std::string_view mode) {
  auto name = lower_ascii(trimmed(mode));
  if (!name.empty() && name != "simple" && name != "wildcard" && name != "regex") {
    throw std::invalid_argument("filterMode must be simple, wildcard, or regex");
  }
  return name;
}

}  // namespace

std::expected<Ba2PackPolicy, Ba2OpError> resolve_ba2_pack_policy(Ba2Kind kind, const Ba2PackSettings& settings) {
  const auto version = settings.version == 0 ? k_ba2_version_v1 : settings.version;
  const bool supported =
      kind == Ba2Kind::texture ? is_supported_ba2_texture_version(version) : is_supported_ba2_general_version(version);
  if (!supported) {
    return std::unexpected(op_error("ArchiveVersionInvalid", "unsupported BA2 version; supported versions are 1, 7 and 8"));
  }
  if (settings.split_mb > k_ba2_max_split_mb) {
    return std::unexpected(
        op_error("InvalidArguments", "splitMb must be at most " + std::to_string(k_ba2_max_split_mb)));
  }
  const auto mode = lower_ascii(trimmed(settings.compression.empty() ? std::string_view{"perType"} : settings.compression));
  if (mode != "pertype" && mode != "all" && mode != "none") {
    return std::unexpected(op_error("InvalidArguments", "compression must be perType, all or none"));
  }
  Ba2PackPolicy policy;
  policy.options.kind = kind;
  policy.options.version = version;
  policy.options.compress = settings.compress && mode != "none";
  policy.options.share_data = settings.share_data;
  policy.options.split_bytes = settings.split_mb << 20;
  policy.file_compression = mode == "all"             ? Ba2Compression::deflate
                            : policy.options.compress ? Ba2Compression::automatic
                                                      : Ba2Compression::stored;
  return policy;
}

Ba2PathMatcher::Ba2PathMatcher(std::string_view filter, std::string_view mode)
    : fold_slashes_(filter_mode_name(mode) != "regex"),
      filter_(fold_slashes_ ? slashes_forward(trimmed(filter)) : trimmed(filter), filter_mode_name(mode)) {}

bool Ba2PathMatcher::matches(std::string_view path) const {
  return fold_slashes_ ? filter_.matches(slashes_forward(path)) : filter_.matches(path);
}

bool ba2_path_matches(std::string_view path, std::string_view filter, std::string_view mode) {
  return Ba2PathMatcher(filter, mode).matches(path);
}

std::expected<std::vector<Ba2SourceFile>, Ba2OpError> collect_ba2_pack_sources(
    const std::vector<fs::path>& sources,
    const fs::path& root) {
  std::vector<Ba2SourceFile> files;
  std::set<std::string> seen;
  const auto add = [&](const fs::path& file, const std::string& relative) -> std::optional<Ba2OpError> {
    std::string sanitized;
    try {
      sanitized = sanitize_relative_archive_path(relative);
    } catch (const std::invalid_argument& error) {
      return op_error("InvalidArchivePath", error.what());
    }
    if (seen.insert(lower_ascii(sanitized)).second) files.push_back(Ba2SourceFile{file, std::move(sanitized)});
    return std::nullopt;
  };
  const auto relative_for = [&](const fs::path& file, const fs::path& own_root) -> std::expected<std::string, Ba2OpError> {
    const auto base = fs::absolute(root.empty() ? own_root : root);
    const auto full = fs::absolute(file);
    if (!really_lies_under(base, full)) {
      return std::unexpected(op_error("InvalidArguments", io::utf8(file) + " is not inside rootDirectory"));
    }
    return relative_to(full, base);
  };
  for (const auto& source : sources) {
    std::error_code ec;
    if (fs::is_directory(source, ec)) {
      std::vector<fs::path> found;
      for (fs::recursive_directory_iterator it(source, fs::directory_options::skip_permission_denied, ec), end;
           !ec && it != end; it.increment(ec)) {
        std::error_code entry_ec;
        if (it->is_regular_file(entry_ec)) found.push_back(it->path());
      }
      if (ec) return std::unexpected(op_error("SourceReadFailed", io::utf8(source) + ": " + ec.message()));
      std::ranges::sort(found, [](const fs::path& a, const fs::path& b) { return io::generic_utf8(a) < io::generic_utf8(b); });
      for (const auto& file : found) {
        const auto relative = relative_for(file, source);
        if (!relative) return std::unexpected(relative.error());
        if (auto bad = add(file, *relative)) return std::unexpected(*bad);
      }
    } else if (fs::is_regular_file(source, ec)) {
      std::string relative;
      if (root.empty()) {
        relative = io::utf8(source.filename());
      } else {
        const auto rooted = relative_for(source, root);
        if (!rooted) return std::unexpected(rooted.error());
        relative = *rooted;
      }
      if (auto bad = add(source, relative)) return std::unexpected(*bad);
    } else {
      return std::unexpected(op_error("SourceMissing", io::utf8(source) + " does not exist"));
    }
  }
  if (files.empty()) return std::unexpected(op_error("NothingToPack", "No files found in the sources"));
  return files;
}

namespace {

std::optional<Ba2OpError> check_export_dest(const fs::path& output_dir, const fs::path& dest, bool overwrite) {
  if (!really_lies_under(output_dir, dest)) {
    return op_error("ModPathInvalid", "Output path escapes the output folder: " + io::utf8(dest));
  }
  std::error_code ec;
  if (!overwrite && (fs::exists(dest, ec) || ec)) {
    return op_error("ModOutputExists", "Refusing to overwrite existing file: " + io::utf8(dest));
  }
  return std::nullopt;
}

bool is_backup_name(std::string_view lower) {
  const auto stem_end = lower.find_last_not_of("0123456789");
  return stem_end + 1 < lower.size() && lower.substr(0, stem_end + 1).ends_with(".radicle-backup");
}

std::optional<Ba2OpError> check_copy_dest(const fs::path& output_dir, const fs::path& dest, bool overwrite) {
  if (is_protected_archive_name(dest)) {
    return op_error("OfficialArchiveProtected",
                    io::utf8(dest.filename()) + " is an official archive name and cannot be written");
  }
  for (const auto& part : dest.lexically_relative(output_dir)) {
    if (is_backup_name(lower_ascii(io::utf8(part)))) {
      return op_error("ModPathInvalid", io::utf8(part) + " is a name reserved for export backups");
    }
  }
  std::error_code ec;
  if (overwrite && policy::is_official_plugin_name(io::utf8(dest.filename())) && (fs::exists(dest, ec) || ec)) {
    return op_error("OfficialPluginProtected",
                    io::utf8(dest.filename()) + " is an official plugin name and cannot be replaced");
  }
  return check_export_dest(output_dir, dest, overwrite);
}

std::string name_key(const fs::path& path) {
  return dest_key(path.parent_path()) + '/' + lower_ascii(io::utf8(path.filename()));
}

bool archive_writes_over(const fs::path& archive, const fs::path& file, bool split) {
  if (dest_key(file) == dest_key(archive)) return true;
  const auto target = name_key(archive);
  const auto other = name_key(file);
  if (other == target) return true;
  const auto extension = lower_ascii(io::utf8(archive.extension()));
  const auto stem_size = target.size() - extension.size();
  return split && other.size() > target.size() && other.starts_with(target.substr(0, stem_size)) &&
         other.ends_with(extension) &&
         std::all_of(other.begin() + static_cast<std::ptrdiff_t>(stem_size),
                     other.end() - static_cast<std::ptrdiff_t>(extension.size()),
                     [](unsigned char ch) { return std::isdigit(ch) != 0; });
}

bool still_as_written(const Ba2CreatedFile& file) {
  std::error_code ec;
  if (!fs::is_regular_file(file.path, ec)) return false;
  try {
    return io::file_identity(file.path) == file.identity &&
           io::sha256_hex(io::read_file_bytes(file.path)) == file.sha256;
  } catch (const std::exception&) {
    return false;
  }
}

void roll_back(const std::vector<Ba2CreatedFile>& files, const std::vector<fs::path>& dirs) {
  std::error_code ec;
  for (const auto& file : files) {
    const bool ours = still_as_written(file);
    if (!file.replaced) {
      if (ours) fs::remove(file.path, ec);
    } else if (ours) {
      fs::rename(file.replaced->path, file.path, ec);
      // Constraint: a renamed backup's name is free for another export, so it is never removed after this.
      file.replaced->keep = true;
    } else {
      file.replaced->keep = !fs::equivalent(file.replaced->path, file.path, ec);
    }
  }
  for (auto dir = dirs.rbegin(); dir != dirs.rend(); ++dir) {
    if (fs::is_directory(fs::symlink_status(*dir, ec))) fs::remove(*dir, ec);
  }
}

void make_dirs(const fs::path& dir, std::vector<fs::path>& made) {
  std::vector<fs::path> missing;
  std::error_code ec;
  for (auto next = dir; next.has_relative_path() && !fs::exists(next, ec) && !ec; next = next.parent_path()) {
    missing.push_back(next);
  }
  made.reserve(made.size() + missing.size());
  for (auto next = missing.rbegin(); next != missing.rend(); ++next) {
    if (fs::create_directory(*next)) made.push_back(std::move(*next));
  }
  fs::create_directories(dir);
}

using CopyClaims = std::map<std::string, std::pair<std::string, fs::path>>;

std::expected<bool, Ba2OpError> reserve_copy(const fs::path& dest, const fs::path& source, CopyClaims& claims) {
  const auto claim = std::pair{lower_ascii(io::generic_utf8(dest.lexically_normal())), source};
  const auto [found, inserted] = claims.try_emplace(dest_key(dest), claim);
  if (inserted || found->second == claim) return inserted;
  return std::unexpected(op_error("ModOutputExists", "Two different files would be written to " + io::utf8(dest)));
}

std::optional<Ba2OpError> write_copy(const fs::path& real_out, const fs::path& dest, const std::vector<std::byte>& bytes,
                                     bool overwrite, std::vector<Ba2CreatedFile>& created,
                                     std::set<std::string>& published) {
  const io::HeldDirectory parent(dest.parent_path());
  const auto target = parent.resolved() / dest.filename();
  if (!lies_under(real_out, target)) {
    return op_error("ModPathInvalid", "Output path escapes the output folder: " + io::utf8(dest));
  }
  if (!published.insert(dest_key(target)).second) {
    return op_error("ModOutputExists", "Two copies resolve to the same file: " + io::utf8(dest));
  }
  const bool replace = overwrite && !policy::is_official_plugin_name(io::utf8(dest.filename()));
  const auto recorded = created.size();
  if (!write_ba2_output(parent, dest.filename(), bytes, replace, &created)) {
    return op_error("ModOutputExists", "Refusing to overwrite existing file: " + io::utf8(dest));
  }
  if (created.size() != recorded) created.back().path = target;
  return std::nullopt;
}

std::optional<Ba2OpError> plan_plugin_copies(const ModExportRequest& request,
                                             ModExportPlan& plan,
                                             CopyClaims& seen_dest) {
  std::error_code ec;
  for (const auto& plugin : request.plugins) {
    if (!fs::is_regular_file(plugin.source_path, ec)) {
      return op_error("ModSourceMissing", "Plugin file not found: " + io::utf8(plugin.source_path));
    }
    const auto name = plugin.name.empty() ? io::utf8(plugin.source_path.filename()) : plugin.name;
    if (!is_plain_file_name(name)) {
      return op_error("ModNameInvalid", "Plugin name must be a single file name without path separators: " + name);
    }
    const auto dest = request.output_dir / io::from_utf8(name);
    const auto fresh = reserve_copy(dest, plugin.source_path, seen_dest);
    if (!fresh) return fresh.error();
    if (!*fresh) continue;
    if (auto bad = check_copy_dest(request.output_dir, dest, request.overwrite)) return bad;
    plan.copies.push_back(ModExportCopy{plugin.source_path, dest, "plugin"});
  }
  plan.plugin_count = plan.copies.size();
  return std::nullopt;
}

std::optional<Ba2OpError> plan_loose_asset(const ModExportRequest& request,
                                           const ModExportAsset& asset,
                                           const std::string& relative,
                                           ModExportPlan& plan,
                                           CopyClaims& seen_dest) {
  for (const auto& part : relative_fs_path(relative)) {
    if (!is_plain_file_name(io::utf8(part))) {
      return op_error("InvalidArchivePath", "invalid loose file path: " + asset.relative_path);
    }
  }
  const auto dest = request.output_dir / relative_fs_path(relative);
  const auto fresh = reserve_copy(dest, asset.source_path, seen_dest);
  if (!fresh) return fresh.error();
  if (!*fresh) return std::nullopt;
  if (auto bad = check_copy_dest(request.output_dir, dest, request.overwrite)) return bad;
  plan.copies.push_back(ModExportCopy{asset.source_path, dest, "loose"});
  return std::nullopt;
}

std::optional<Ba2OpError> plan_asset(const ModExportRequest& request,
                                     const ModExportAsset& asset,
                                     ModExportArchive& main_archive,
                                     ModExportArchive& texture_archive,
                                     ModExportPlan& plan,
                                     CopyClaims& seen_dest) {
  std::error_code ec;
  if (!fs::is_regular_file(asset.source_path, ec)) {
    return op_error("ModSourceMissing", "Asset file not found: " + io::utf8(asset.source_path));
  }
  std::string relative;
  try {
    relative = normal_relative(asset.relative_path);
  } catch (const std::invalid_argument& error) {
    return op_error("InvalidArchivePath", error.what());
  }
  if (request.loose) return plan_loose_asset(request, asset, relative, plan, seen_dest);
  // Constraint: refuse here the names the packer refuses, so an export that cannot finish writes nothing.
  if (!ba2_path_has_hash(relative) || normalize_ba2_path(relative) == ".") {
    return op_error("InvalidArchivePath", "BA2 entry path must be ASCII and shorter than 260 bytes: " + asset.relative_path);
  }
  auto& target = is_dds_archive_path(relative) ? texture_archive : main_archive;
  if (seen_dest.try_emplace((target.textures ? "t:" : "m:") + lower_ascii(relative)).second) {
    target.files.push_back(Ba2SourceFile{asset.source_path, relative});
  }
  return std::nullopt;
}

std::optional<Ba2OpError> check_copy_nesting(const ModExportPlan& plan, const CopyClaims& claims) {
  for (const auto& copy : plan.copies) {
    for (auto parent = copy.dest.parent_path(); parent.has_relative_path() && parent != plan.output_dir;
         parent = parent.parent_path()) {
      if (claims.contains(dest_key(parent))) {
        return op_error("ModOutputExists", io::utf8(parent) + " would be both a file and a folder");
      }
    }
  }
  return std::nullopt;
}

std::optional<Ba2OpError> plan_archive(const ModExportRequest& request, ModExportArchive& archive, ModExportPlan& plan) {
  if (archive.files.empty()) return std::nullopt;
  if (is_protected_archive_name(archive.path)) {
    return op_error("OfficialArchiveProtected",
                    io::utf8(archive.path.filename()) + " is an official archive name and cannot be written");
  }
  if (auto bad = check_export_dest(request.output_dir, archive.path, request.overwrite)) return bad;
  const bool split = plan.policy.options.split_bytes != 0;
  if (std::ranges::any_of(plan.copies, [&](const ModExportCopy& copy) {
        return archive_writes_over(archive.path, copy.dest, split);
      })) {
    return op_error("ModOutputExists", io::utf8(archive.path.filename()) + " is also the destination of a copied file");
  }
  plan.archives.push_back(std::move(archive));
  return std::nullopt;
}

std::expected<ModExportPlan, Ba2OpError> build_plan(const ModExportRequest& request) {
  if (!is_plain_file_name(request.mod_name)) {
    return std::unexpected(op_error("ModNameInvalid", "modName must be a plain file name"));
  }
  if (request.output_dir.empty()) return std::unexpected(op_error("InvalidArguments", "outputDir is required"));
  auto policy = resolve_ba2_pack_policy(Ba2Kind::general, request.settings);
  if (!policy) return std::unexpected(policy.error());

  ModExportPlan plan;
  plan.mod_name = request.mod_name;
  plan.loose = request.loose;
  plan.output_dir = request.output_dir;
  plan.policy = *policy;
  CopyClaims seen_dest;
  if (auto bad = plan_plugin_copies(request, plan, seen_dest)) return std::unexpected(*bad);

  ModExportArchive main_archive{"main", false, request.output_dir / io::from_utf8(request.mod_name + " - Main.ba2"), {}};
  ModExportArchive texture_archive{"textures", true,
                                   request.output_dir / io::from_utf8(request.mod_name + " - Textures.ba2"), {}};
  for (const auto& asset : request.assets) {
    if (auto bad = plan_asset(request, asset, main_archive, texture_archive, plan, seen_dest)) {
      return std::unexpected(*bad);
    }
  }
  if (auto bad = check_copy_nesting(plan, seen_dest)) return std::unexpected(*bad);
  for (auto* archive : {&main_archive, &texture_archive}) {
    if (auto bad = plan_archive(request, *archive, plan)) return std::unexpected(*bad);
  }
  return plan;
}

}  // namespace

std::expected<ModExportPlan, Ba2OpError> plan_mod_export(const ModExportRequest& request) {
  try {
    return build_plan(request);
  } catch (const std::exception& error) {
    return std::unexpected(op_error("ModExportFailed", error.what()));
  }
}

std::expected<ModExportResult, Ba2OpError> run_mod_export(const ModExportRequest& request) {
  const std::lock_guard lock(export_mutex);
  std::vector<Ba2CreatedFile> created;
  std::vector<fs::path> created_dirs;
  const auto give_up = [&](Ba2OpError error) {
    roll_back(created, created_dirs);
    return std::unexpected(std::move(error));
  };
  try {
    auto plan = build_plan(request);
    if (!plan) return std::unexpected(plan.error());
    make_dirs(plan->output_dir, created_dirs);
    const auto real_out = io::HeldDirectory(plan->output_dir).resolved();
    ModExportResult result;
    std::set<std::string> published;
    for (const auto& copy : plan->copies) {
      make_dirs(copy.dest.parent_path(), created_dirs);
      const auto bytes = io::read_file_bytes(copy.source);
      if (auto bad = write_copy(real_out, copy.dest, bytes, request.overwrite, created, published)) {
        return give_up(std::move(*bad));
      }
      result.total_bytes += bytes.size();
      if (copy.kind == "loose") ++result.loose_file_count;
      result.written.push_back(ModExportWritten{copy.dest, copy.kind, bytes.size(), 0, 0, 0});
    }
    for (const auto& archive : plan->archives) {
      auto options = plan->policy.options;
      options.kind = archive.textures ? Ba2Kind::texture : Ba2Kind::general;
      auto packed = pack_ba2_files_to_disk(archive.files, archive.path, options, plan->policy.file_compression,
                                           request.overwrite, false, is_protected_archive_name, &created);
      if (!packed) {
        auto error = packed.error();
        if (error.code == "ArchiveOutputExists") error.code = "ModOutputExists";
        return give_up(std::move(error));
      }
      for (const auto& part : *packed) {
        result.total_bytes += part.bytes;
        result.shared_bytes += part.shared_bytes;
        result.written.push_back(ModExportWritten{part.path, "ba2-" + archive.kind, part.bytes, part.files,
                                                  part.shared_chunks, part.shared_bytes});
      }
    }
    result.plan = std::move(*plan);
    result.created = std::move(created);
    result.created_dirs = std::move(created_dirs);
    return result;
  } catch (const std::exception& error) {
    // Constraint: roll back before anything that allocates, or an unwind releases the backups unrestored.
    roll_back(created, created_dirs);
    return std::unexpected(op_error("ModExportFailed", error.what()));
  }
}

void discard_mod_export(const ModExportResult& result) {
  const std::lock_guard lock(export_mutex);
  roll_back(result.created, result.created_dirs);
}

}  // namespace fo4::archive
