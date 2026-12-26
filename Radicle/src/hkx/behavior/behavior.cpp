#include "fo4/hkx/behavior_graph.hpp"
#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/character_workspace.hpp"
#include "fo4/core/hash.hpp"
#include "fo4/hkx/animation_index.hpp"
#include "fo4/hkx/subgraph.hpp"
#include "fo4/io/path_text.hpp"

#include <algorithm>
#include <cctype>
#include <exception>
#include <system_error>

// --- behavior.cpp ---
namespace fo4::hkx {
namespace {

constexpr std::string_view kBehaviorPrefix = "hkb";

}

HkxStatus inspect_behavior(const HkxPackfile& packfile, std::size_t limit, HkxBehaviorGraph& out) {
  out = HkxBehaviorGraph{};
  HkxObjectQuery query;
  query.class_prefix = std::string(kBehaviorPrefix);
  query.limit = limit == 0 ? 4096 : limit;
  query.decode_values = false;

  HkxObjectReport view;
  if (const auto status = inspect_objects(packfile, query, view); status != HkxStatus::Ok) return status;
  out.object_count = view.object_count;
  out.matched = view.matched;

  for (const std::string& name : view.classes) {
    if (name.rfind(kBehaviorPrefix, 0) == 0) out.classes.push_back(name);
  }

  std::unordered_map<std::size_t, std::size_t> position;
  std::vector<std::string> unknown;
  for (const HkxObjectDetail& object : view.objects) {
    position.emplace(object.index, out.nodes.size());
    out.nodes.push_back({object.index, std::string(object.class_name), object.offset, object.size, object.layout_known, 0, 0});
    if (!object.layout_known && std::find(unknown.begin(), unknown.end(), object.class_name) == unknown.end()) {
      unknown.push_back(std::string(object.class_name));
    }
  }

  std::size_t dangling = 0;
  for (const HkxObjectDetail& object : view.objects) {
    const auto from = position.find(object.index);
    if (from == position.end()) continue;
    for (const HkxObjectReference& reference : object.references) {
      if (reference.target_object < 0) {
        ++dangling;
        continue;
      }
      const auto to = position.find(static_cast<std::size_t>(reference.target_object));
      if (to == position.end()) continue;
      out.links.push_back({from->second, to->second, std::string(reference.member)});
      ++out.nodes[from->second].references_out;
      ++out.nodes[to->second].references_in;
    }
  }

  for (const std::string& name : unknown) {
    out.diagnostics.push_back("no generated layout for " + name + ", so only its links are reported");
  }
  if (dangling > 0) {
    out.diagnostics.push_back(std::to_string(dangling) +
                              " references point outside the behavior objects and are not graphed");
  }
  if (out.nodes.empty()) out.diagnostics.push_back("no behavior objects in this file");
  return HkxStatus::Ok;
}

}

// --- project_index.cpp ---
namespace fo4::hkx {
namespace {
constexpr std::size_t kMaxClassesPerFile = 16;

std::uint64_t hash_bytes(std::uint64_t hash, std::span<const std::byte> bytes) {
  return fnv1a64_bytes(bytes, hash);
}

std::uint64_t hash_text(std::uint64_t hash, std::string_view text) {
  return fnv1a64(text, hash);
}

bool is_animation_class_local(std::string_view name) { return name.ends_with("Animation"); }

bool is_skeleton_class(std::string_view name) { return name == "hkaSkeleton"; }

std::string lower_of(std::string_view text) {
  std::string lowered;
  lowered.reserve(text.size());
  for (const char ch : text) lowered.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
  return lowered;
}

}

HkxProjectFile index_project_file(std::string_view name, std::span<const std::byte> bytes) {
  HkxProjectFile file;
  file.name = std::string(name);
  HkxPackfile packfile;
  if (const auto status = read_packfile(bytes, packfile); status != HkxStatus::Ok) {
    file.error = "packfile read failed";
    return file;
  }
  file.read_ok = true;
  file.object_count = packfile.objects.size();
  std::uint64_t hash = k_fnv64_offset;
  bool hashed = false;
  for (const HkxObjectView& object : packfile.objects) {
    if (object.class_name.rfind(kBehaviorPrefix, 0) == 0) {
      ++file.behavior_objects;
      hash = hash_text(hash, object.class_name);
      hash = hash_bytes(hash, object.data);
      hashed = true;
    }
    if (is_animation_class_local(object.class_name)) ++file.animation_objects;
    if (is_skeleton_class(object.class_name)) ++file.skeleton_objects;
    if (file.classes.size() < kMaxClassesPerFile &&
        std::find(file.classes.begin(), file.classes.end(), object.class_name) == file.classes.end()) {
      file.classes.push_back(std::string(object.class_name));
    }
  }
  file.behavior_hash = hashed ? hash : 0;
  return file;
}

std::vector<std::size_t> search_project_index(const HkxProjectIndex& index, std::string_view query) {
  std::vector<std::size_t> hits;
  const std::string needle = lower_of(query);
  for (std::size_t at = 0; at < index.files.size(); ++at) {
    const HkxProjectFile& file = index.files[at];
    if (needle.empty() || lower_of(file.name).find(needle) != std::string::npos) {
      hits.push_back(at);
      continue;
    }
    const bool match = std::any_of(file.classes.begin(), file.classes.end(), [&](const std::string& name) {
      return lower_of(name).find(needle) != std::string::npos;
    });
    if (match) hits.push_back(at);
  }
  return hits;
}

std::vector<std::vector<std::size_t>> duplicate_behavior_groups(const HkxProjectIndex& index) {
  std::map<std::uint64_t, std::vector<std::size_t>> by_hash;
  for (std::size_t at = 0; at < index.files.size(); ++at) {
    const HkxProjectFile& file = index.files[at];
    if (!file.read_ok || file.behavior_hash == 0) continue;
    by_hash[file.behavior_hash].push_back(at);
  }
  std::vector<std::vector<std::size_t>> groups;
  for (const auto& [hash, members] : by_hash) {
    (void)hash;
    if (members.size() < 2) continue;
    groups.push_back(members);
  }
  return groups;
}

}

// --- modlist_scan.cpp ---
namespace fo4::hkx {
namespace {

std::string lower(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return out;
}

bool under(const std::filesystem::path& file, const std::filesystem::path& root) {
  const std::filesystem::path relative = file.lexically_normal().lexically_relative(root.lexically_normal());
  return !relative.empty() && *relative.begin() != "..";
}

bool is_mod_owned(const archive::AssetResolver& assets, const archive::AssetListing& entry, const std::vector<std::filesystem::path>& mods) {
  const std::filesystem::path where = entry.location.origin == archive::AssetOrigin::archive
                                          ? assets.archives().at(entry.location.archive).path()
                                          : entry.location.loose_path;
  return std::any_of(mods.begin(), mods.end(), [&](const std::filesystem::path& root) { return under(where, root); });
}

std::string source_of(const archive::AssetResolver& assets, const archive::AssetLocation& location) {
  if (location.origin == archive::AssetOrigin::archive) return io::utf8(assets.archives().at(location.archive).path().filename());
  return "loose";
}

class Scan {
public:
  Scan(const archive::AssetResolver& assets, const ModlistScanLimits& limits, ModlistScan& out) : assets_(assets), limits_(limits), out_(out) {}

  void run(const std::vector<std::string>& paths);

private:
  const archive::AssetResolver& assets_;
  const ModlistScanLimits& limits_;
  ModlistScan& out_;
  WeaponSetCache weapons_;
  std::set<std::string> animations_seen_;

  void add(std::string kind, const std::string& path, const std::string& source, std::vector<std::string> details);
  void unreadable(const char* kind, const std::string& path, std::string reason);
  void losses(const std::vector<std::byte>& bytes, const std::string& path, const std::string& source);
  void character(const std::string& path, const std::string& root, const std::vector<std::byte>& bytes, const std::string& source);
  void behavior(const std::string& path, const std::string& root, const std::vector<std::byte>& bytes, const std::string& source);
  std::optional<std::string> resolve_clip(const std::string& root, const std::string& animation, std::string& error);
};

void Scan::add(std::string kind, const std::string& path, const std::string& source, std::vector<std::string> details) {
  ++out_.findings_total;
  if (out_.findings.size() >= limits_.max_findings) {
    out_.truncated_findings = true;
    return;
  }
  ModlistFinding finding;
  finding.kind = std::move(kind);
  finding.path = path;
  finding.source = source;
  finding.detail_total = details.size();
  if (details.size() > limits_.max_details) details.resize(limits_.max_details);
  finding.details = std::move(details);
  out_.findings.push_back(std::move(finding));
}

void Scan::unreadable(const char* kind, const std::string& path, std::string reason) {
  ++out_.unreadable;
  add(kind, path, std::string{}, {std::move(reason)});
}

void Scan::losses(const std::vector<std::byte>& bytes, const std::string& path, const std::string& source) {
  const std::vector<HkxRoundTripLoss> found = project_round_trip_losses(bytes);
  if (found.empty()) return;
  out_.round_trip_losses += found.size();
  std::vector<std::string> details;
  for (const HkxRoundTripLoss& loss : found) details.push_back(loss.kind + ": " + loss.message);
  add("roundtrip-loss", path, source, std::move(details));
}

void Scan::character(const std::string& path, const std::string& root, const std::vector<std::byte>& bytes, const std::string& source) {
  HkxPackfile packfile;
  if (read_packfile(bytes, packfile) != HkxStatus::Ok) {
    unreadable("unreadable-character", path, "cannot be read as a packfile");
    return;
  }
  HkxCharacterLinks links;
  const HkxStatus status = read_character_links(packfile, links);
  if (status == HkxStatus::MissingObject) return;
  if (status != HkxStatus::Ok) {
    unreadable("unreadable-character", path, "unsupported HKX class layout");
    return;
  }
  if (links.animations.empty()) return;
  ++out_.checked;
  std::vector<std::string> gone;
  for (const std::string& declared : links.animations) {
    const HkxChainLink link = resolve_declared_animation(assets_, root, declared);
    if (link.exists) continue;
    if (!link.blocked && !link.note.empty()) {
      unreadable("unreadable-character", path, declared + ": " + link.note);
      continue;
    }
    gone.push_back(declared);
  }
  if (gone.empty()) return;
  ++out_.broken;
  out_.missing += gone.size();
  add("missing-animations", path, source, std::move(gone));
}

std::optional<std::string> Scan::resolve_clip(const std::string& root, const std::string& animation, std::string& error) {
  error.clear();
  const HkxChainLink direct = resolve_declared_animation(assets_, root, animation);
  if (direct.exists) return direct.resolved;
  if (!direct.blocked && !direct.note.empty()) {
    error = animation + ": " + direct.note;
    return std::nullopt;
  }
  std::string flat = animation;
  std::replace(flat.begin(), flat.end(), '\\', '/');
  std::vector<std::string> parts;
  std::size_t begin = 0;
  while (begin <= flat.size()) {
    const std::size_t stop = flat.find('/', begin);
    const std::string part = flat.substr(begin, stop == std::string::npos ? std::string::npos : stop - begin);
    if (!part.empty()) parts.push_back(part);
    if (stop == std::string::npos) break;
    begin = stop + 1;
  }
  if (parts.size() != 2 || lower(parts[0]) != "animations") return std::nullopt;
  const std::string relative_root = root.size() > 7 ? root.substr(7) : std::string{};
  bool failed = false;
  const auto found = resolve_weapon_clip(assets_, weapons_, relative_root, parts[1], &failed);
  if (found) return "meshes\\" + *found;
  if (failed) error = animation + ": " + weapons_.last_probe_reason;
  return std::nullopt;
}

void Scan::behavior(const std::string& path, const std::string& root, const std::vector<std::byte>& bytes, const std::string& source) {
  HkxPackfile packfile;
  if (read_packfile(bytes, packfile) != HkxStatus::Ok) {
    unreadable("unreadable-behaviour", path, "cannot be read as a packfile");
    return;
  }
  HkxGraphModel model;
  const HkxStatus status = read_behavior_model(packfile, model);
  if (status == HkxStatus::MissingObject) return;
  if (status != HkxStatus::Ok) {
    unreadable("unreadable-behaviour", path, "unsupported HKX class layout");
    return;
  }
  std::vector<const HkxGraphClip*> clips;
  for (const HkxGraphClip& clip : model.clips) {
    const bool blank = std::all_of(clip.animation.begin(), clip.animation.end(), [](unsigned char ch) { return std::isspace(ch) != 0; });
    if (!blank) clips.push_back(&clip);
  }
  if (clips.empty()) return;
  ++out_.checked;

  std::vector<std::string> gone;
  for (const HkxGraphClip* clip : clips) {
    std::string error;
    const auto resolved = resolve_clip(root, clip->animation, error);
    if (!resolved) {
      if (!error.empty()) {
        unreadable("unreadable-behaviour", path, error);
        continue;
      }
      const std::string name = clip->node < model.nodes.size() ? model.nodes[clip->node].name : std::string{};
      gone.push_back("clip '" + name + "' plays '" + clip->animation + "' - resolves nowhere");
      continue;
    }
    if (!animations_seen_.insert(lower(*resolved)).second) continue;
    if (animations_seen_.size() > limits_.max_animations) {
      out_.truncated_animations = true;
      continue;
    }
    try {
      std::optional<archive::AssetLocation> location = assets_.locate(*resolved);
      if (!location) location = assets_.locate(*resolved + ".hkx");
      if (!location) {
        unreadable("unreadable-behaviour", path, *resolved + ": resolved path is not present");
        continue;
      }
      losses(assets_.read(*location), *resolved, source_of(assets_, *location));
    } catch (const std::exception& ex) {
      out_.incomplete = true;
      out_.notes.push_back("could not read " + *resolved + " to check its round trip: " + ex.what());
    }
  }
  if (gone.empty()) return;
  ++out_.broken;
  out_.missing += gone.size();
  add("missing-clip-animations", path, source, std::move(gone));
}

void Scan::run(const std::vector<std::string>& paths) {
  const bool characters = out_.mode == ModlistScanMode::characters;
  const std::string folder = characters ? "/characters/" : "/behaviors/";
  for (const std::string& path : paths) {
    ++out_.scanned;
    std::vector<std::byte> bytes;
    std::string source;
    try {
      const auto location = assets_.locate(path);
      if (!location) {
        unreadable(characters ? "unreadable-character" : "unreadable-behaviour", path, "winning copy could not be read");
        continue;
      }
      bytes = assets_.read(*location);
      source = source_of(assets_, *location);
    } catch (const std::exception& ex) {
      unreadable(characters ? "unreadable-character" : "unreadable-behaviour", path, ex.what());
      continue;
    }
    losses(bytes, path, source);
    const std::size_t at = path.find(folder);
    if (at == std::string::npos) continue;
    const std::string root = path.substr(0, at);
    if (characters) {
      character(path, root, bytes, source);
    } else {
      behavior(path, root, bytes, source);
    }
  }
}

}

ModlistScan scan_modlist(const archive::AssetResolver& assets, const std::filesystem::path& data_dir, ModlistScanMode mode,
                         const ModlistScanLimits& limits) {
  ModlistScan out;
  out.mode = mode;
  std::vector<std::filesystem::path> mods;
  for (const std::filesystem::path& root : assets.roots()) {
    std::error_code ec;
    if (data_dir.empty() || !std::filesystem::equivalent(root, data_dir, ec)) mods.push_back(root);
  }
  out.mod_roots = mods.size();
  if (mods.empty()) {
    out.incomplete = true;
    out.notes.push_back("no mod root was found besides the Data folder, so there is nothing to scan");
    return out;
  }

  const std::string folder = mode == ModlistScanMode::characters ? "/characters/" : "/behaviors/";
  std::set<std::string> owned;
  try {
    const archive::AssetListResult listing = assets.list_report("meshes", ".hkx", true);
    if (listing.incomplete()) {
      out.incomplete = true;
      out.notes.push_back(std::to_string(listing.nameless_archives.size()) + " archive(s) carry no file names, so the listing may miss files");
    }
    for (const archive::AssetListing& entry : listing.entries) {
      if (entry.path.find(folder) != std::string::npos && is_mod_owned(assets, entry, mods)) owned.insert(entry.path);
    }
  } catch (const std::exception& ex) {
    out.incomplete = true;
    out.notes.push_back(std::string("could not list the meshes folder: ") + ex.what());
    return out;
  }
  std::vector<std::string> paths(owned.begin(), owned.end());
  out.candidates = paths.size();
  if (paths.empty()) {
    out.incomplete = true;
    out.notes.push_back("no mod-owned file was found under " + folder + " in the meshes folder, so nothing was scanned");
  }
  if (paths.size() > limits.max_files) {
    out.truncated_files = true;
    paths.resize(limits.max_files);
  }
  Scan(assets, limits, out).run(paths);
  return out;
}

ModlistScan run_modlist_scan(const AnimationSourceRequest& request, ModlistScanMode mode, const ModlistScanLimits& limits) {
  if (request.mo2_instance.empty()) throw AnimationSourceError("a modlist scan is about the mods, so it needs an MO2 instance");
  const AnimationSources sources = open_animation_sources(request);
  ModlistScan out = scan_modlist(sources.resolver, sources.data_dir, mode, limits);
  out.incomplete = out.incomplete || sources.incomplete;
  out.notes.insert(out.notes.begin(), sources.notes.begin(), sources.notes.end());
  return out;
}

}
