#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "fo4/archive/assets.hpp"
#include "fo4/hkx/animation_index.hpp"
#include "fo4/hkx/behavior_graph.hpp"
#include "fo4/plugin_core/container.hpp"

namespace fo4::archive {
class AssetResolver;
}

namespace fo4::hkx {

std::string subgraph_normalize(std::string_view path);
std::uint32_t subgraph_raw_crc32(std::string_view text);
// Constraint: the id must be CRC-32 (reflected 0xEDB88320, init 0, no final xor) of the lowercased prefixes joined by '|' in the high half and the lowercased behaviour path in the low half; slashes are hashed as written, as the game does; every shipped id recomputes this way.
std::uint32_t subgraph_behavior_half(std::string_view behavior_path);
std::uint64_t subgraph_id(std::string_view behavior_path, std::span<const std::string> prefixes);

// Constraint: the manifest's id must be its third line; a path under \Behaviors\ is a behaviour and any other path an animation, with the first path standing in when none is named.
struct AnimationFileData {
  std::uint64_t id{0};
  std::vector<std::string> behavior_paths{};
  std::vector<std::string> animation_paths{};
};

std::optional<AnimationFileData> parse_animation_file_data(std::string_view text);

// Constraint: the third line's id must be readable on its own, so a manifest that names no path is a manifest of that id naming nothing, not an absent one.
std::optional<std::uint64_t> animation_file_data_id(std::string_view text);

// Constraint: an AnimationOffsets dump must start "V4" and carry one length-prefixed path at that offset; it names the behaviour a manifest may omit.
std::optional<std::string> parse_animation_offset_hint(std::span<const std::byte> bytes);

struct RaceSubgraph {
  std::string behavior_graph{};
  std::vector<std::string> path_prefixes{};
  std::uint64_t id{0};
  std::string ignored{};  // why the game never loads this block; empty when it does
};

struct RaceAnimationSet {
  std::vector<std::string> behavior_graphs{};  // RACE SGNM; ordering matters
  std::vector<std::string> path_prefixes{};    // RACE SAPT; ordering matters
  // Constraint: one entry per SRAF-closed block that names a behaviour graph.
  std::vector<RaceSubgraph> subgraphs{};
};

// Constraint: a record that is not a RACE must yield empty lists, so a caller can report "not a race" without a second read.
RaceAnimationSet race_animation_set(const Record& race);

struct SubgraphManifestText {
  std::string text{};
  std::string source{};  // "loose" or the archive file name
};

// Constraint: the path must be the lowercase backslash form below Data's meshes folder, the same text FO4IDE reports as the manifest path.
std::string subgraph_manifest_path(std::uint64_t id);

// Constraint: a loose file must win over an archive; an unreadable loose file falls through to the archives, and any read error reads as "not found".
std::optional<SubgraphManifestText> read_subgraph_manifest(const archive::AssetResolver& assets, std::uint64_t id);

// Constraint: a path must be relative to meshes and may omit ".hkx"; only a file counts, never a folder of that name.
bool animation_exists(const archive::AssetResolver& assets, std::string_view path);

// Invariant: a lookup that throws is reported through `error` and reads as not found, so an unreadable archive is never counted as an absent clip.
bool animation_lookup(const archive::AssetResolver& assets, std::string_view path, std::string& error);

}  // namespace fo4::hkx

namespace fo4::hkx {

struct RaceAnimBlock {
  std::string behavior;
  std::vector<std::string> prefixes;
  std::uint32_t flags{0};
  std::vector<std::uint32_t> actor_keywords;
  std::vector<std::uint32_t> target_keywords;
  std::string ignored;
};

// Constraint: SRAF closes a block; an unclosed tail is discarded. `ignored` is set on a block the game never loads.
std::vector<RaceAnimBlock> race_animation_blocks(const Record& race);

struct WeaponTypeSet {
  std::string type;
  std::vector<std::string> prefixes;
};

// Constraint: only blocks whose behaviour file name contains "weapon" count; types sort by uppercase name, as BGS OrdinalIgnoreCase does, and prefixes keep first-seen order without case duplicates.
std::vector<WeaponTypeSet> weapon_type_sets(std::span<const RaceAnimBlock> blocks);

struct WeaponSets {
  std::vector<WeaponTypeSet> sets;
  std::size_t races{0};
  std::size_t blocks{0};
  // Invariant: empty when the master was read; otherwise the named reason the sets are empty.
  std::string reason;
};

// Invariant: filled at most once per cache, so a master is parsed once per call however many behaviours are checked.
struct WeaponSetCache {
  std::optional<WeaponSets> sets;
  std::map<std::string, std::vector<std::string>> folders;
  bool sets_failed{false};
  std::map<std::string, std::string> folder_failures;
  // Invariant: true once a weapon folder listing or a coverage probe could not be read, so an empty folder list or an absent copy is not evidence of a clean result.
  bool probe_failed{false};
  // Invariant: empty while probe_failed is false; otherwise the named reason the first failure gave.
  std::string probe_reason;
  // Invariant: counts every failed listing or probe, so a caller can tell whether one check raised it.
  std::size_t probe_failures{0};
  // Invariant: counts every re-raise of a master or folder listing failure already held by the cache, which a later check shares instead of raising it.
  std::size_t cached_probe_failures{0};
  // Invariant: the most recent failure reason, which a per-file report names instead of the first one.
  std::string last_probe_reason;
};

// Requires a resolver whose roots are highest priority first; the highest-priority loose Fallout4.esm is read.
const WeaponSets& weapon_sets(const archive::AssetResolver& assets, WeaponSetCache& cache);

inline constexpr std::size_t k_max_weapon_findings = 6;

struct WeaponGap {
  std::string leaf;
  std::string message;
  std::size_t node{0};
  // Invariant: true when no generic Animations\<leaf> copy exists either, so the engine has nothing to fall back to.
  bool crash{false};
};

struct WeaponCheck {
  // Invariant: true when any clip animation names Animations\Weapon\, whether or not the coverage test ran.
  bool weapon_subgraph{false};
  std::vector<WeaponGap> gaps;
  // Invariant: "race_sets", "folders" or empty when the coverage test did not run.
  std::string basis;
};

// Requires project_root to be the meshes-relative project folder with backslashes, for example actors\character.
// Invariant: a probe that cannot be read claims no gap for that clip and sets cache.probe_failed, so an unreadable archive is never reported as a crash.
WeaponCheck check_weapon_subgraph(const archive::AssetResolver& assets, WeaponSetCache& cache, std::string_view project_root,
                                  std::span<const HkxGraphClip> clips);

std::string weapon_gaps_more_message(std::size_t extra);

// Constraint: for an Animations\<leaf> clip, tries the race weapon prefixes first and then every weapon folder of the project, as BGS ModlistScan.Resolve does; returns the meshes-relative path of the first copy found.
// Invariant: `failed` is set when a probe could not be read, so a null result is then not evidence that the clip is absent.
std::optional<std::string> resolve_weapon_clip(const archive::AssetResolver& assets, WeaponSetCache& cache, std::string_view project_root,
                                               std::string_view leaf, bool* failed = nullptr);

}  // namespace fo4::hkx

namespace fo4::hkx {

struct CrashSubgraphId {
  std::uint64_t id{0};
  // Invariant: "animation_offsets_path" when the id came from an AnimationOffsets\<id>.txt path, "bare_number" when it is only the first run of 9 to 20 digits.
  std::string matched;
};

// Constraint: a bare-number match is a guess and must never be shown as a confirmed id.
std::optional<CrashSubgraphId> find_crash_subgraph_id(std::string_view text);

struct SubgraphEntry {
  std::uint64_t id{0};
  std::string manifest;
  std::string source;
  std::vector<std::string> behavior_paths;
  std::vector<std::string> animation_paths;
};

struct SubgraphManifestIndex {
  // Invariant: sorted by id, one entry per id.
  std::vector<SubgraphEntry> entries;
  std::size_t manifest_files{0};
  std::size_t duplicate_ids{0};
  std::size_t unparsed{0};
  std::size_t unreadable{0};
  bool truncated{false};
  bool incomplete{false};
  std::vector<std::string> notes;

  const SubgraphEntry* find(std::uint64_t id) const;
};

// Constraint: the manifest folder is listed once; two files carrying one id keep the first path in sorted order and count the other as a duplicate.
SubgraphManifestIndex discover_subgraphs(const archive::AssetResolver& assets, std::size_t max_manifests);

struct OffsetData {
  std::string source;
  std::size_t bytes{0};
  std::optional<std::string> hint;
};

std::optional<OffsetData> read_offset_data(const archive::AssetResolver& assets, std::uint64_t id,
                                           std::string* error = nullptr);

struct SweepLimits {
  std::size_t max_manifests{20000};
  std::size_t max_behaviors{3000};
  std::size_t max_failures{200};
};

struct SweepFailure {
  std::uint64_t id{0};
  std::string behavior;
  std::size_t gap_total{0};
  std::size_t crash_gaps{0};
  // Invariant: the first k_max_weapon_findings gaps; gap_total holds the exact count.
  std::vector<WeaponGap> gaps;
};

struct SubgraphSweep {
  std::size_t manifests{0};
  std::size_t duplicate_ids{0};
  std::size_t archives{0};
  std::size_t roots{0};
  std::size_t weapon_checked{0};
  std::size_t behaviors_read{0};
  std::size_t behaviors_missing{0};
  std::size_t behaviors_unreadable{0};
  // Invariant: behaviour paths that are not under a Behaviors folder, so they were never opened.
  std::size_t behaviors_skipped{0};
  std::size_t manifests_unread{0};
  std::size_t unchecked{0};
  std::size_t failures_total{0};
  std::vector<SweepFailure> failures;
  bool truncated_manifests{false};
  bool truncated_behaviors{false};
  bool truncated_failures{false};
  bool incomplete{false};
  std::size_t weapon_sets{0};
  std::string weapon_sets_reason;
  std::vector<std::string> notes;

  // Invariant: ok means no subgraph has a gap; complete means no read was cut, missed, missing, skipped or unreadable (a display list cut at its cap is not one, the totals are exact), so ok without complete is not a clean verdict.
  bool ok() const { return failures_total == 0; }
  bool complete() const {
    return !truncated_manifests && !truncated_behaviors && !incomplete && behaviors_missing == 0 &&
           behaviors_unreadable == 0 && behaviors_skipped == 0 && manifests_unread == 0 && unchecked == 0;
  }
};

SubgraphSweep sweep_subgraphs(const archive::AssetResolver& assets, const SweepLimits& limits);

struct DiffLimits {
  std::size_t max_manifests{20000};
  std::size_t max_listed{200};
  std::size_t max_weapon_reads{500};
};

struct SubgraphDiff {
  std::size_t vanilla_manifests{0};
  std::size_t modded_manifests{0};
  std::size_t new_ids_total{0};
  std::size_t gone_ids_total{0};
  std::size_t new_behaviors_total{0};
  std::size_t clusters_total{0};
  std::size_t new_weapon_total{0};
  std::size_t weapon_unread{0};
  std::size_t weapon_missing{0};
  std::size_t weapon_unreadable{0};
  std::size_t weapon_skipped{0};
  std::size_t manifests_unread{0};
  std::vector<std::uint64_t> new_ids;
  std::vector<std::uint64_t> gone_ids;
  std::vector<std::string> new_behaviors;
  // Invariant: sorted by count descending, then behaviour path.
  std::vector<std::pair<std::string, std::size_t>> clusters;
  std::vector<std::string> new_weapon_behaviors;
  bool truncated_manifests{false};
  // Invariant: a display cap only; the totals are exact, so it does not make the diff incomplete.
  bool truncated_lists{false};
  bool truncated_weapon_reads{false};
  bool incomplete{false};
  std::vector<std::string> notes;

  bool complete() const {
    return !truncated_manifests && !truncated_weapon_reads && !incomplete && weapon_missing == 0 &&
           weapon_unreadable == 0 && weapon_skipped == 0 && manifests_unread == 0;
  }
};

SubgraphDiff diff_subgraph_coverage(const archive::AssetResolver& vanilla, const archive::AssetResolver& modded,
                                    const DiffLimits& limits);

// Requires a game Data folder or an MO2 instance; throws AnimationSourceError otherwise.
SubgraphSweep run_subgraph_sweep(const AnimationSourceRequest& request, const SweepLimits& limits);

// Requires an MO2 instance, because the vanilla side is the Data folder alone; throws AnimationSourceError with that reason when none is given.
SubgraphDiff run_subgraph_diff(const AnimationSourceRequest& request, const DiffLimits& limits);

struct CrashInput {
  std::filesystem::path log;
  std::string text;
};

struct CrashLimits {
  std::size_t max_log_bytes{16u * 1024u * 1024u};
  std::size_t max_missing_listed{20};
};

struct CrashSubgraph {
  bool id_found{false};
  std::uint64_t id{0};
  std::string matched;
  bool confirmed{false};
  bool manifest_found{false};
  std::string manifest;
  std::string source;
  std::vector<std::string> behavior_paths;
  std::size_t animation_total{0};
  std::size_t animation_present{0};
  std::size_t missing_total{0};
  std::vector<std::string> missing;
  bool offsets_found{false};
  std::string offsets_source;
  std::size_t offsets_bytes{0};
  std::string offsets_hint;
  std::size_t behaviors_checked{0};
  // Invariant: one "<path>: missing|unreadable|not under a Behaviors folder" line per named behaviour that was not read.
  std::vector<std::string> unchecked_behaviors;
  bool weapon_subgraph{false};
  std::size_t gap_total{0};
  std::vector<WeaponGap> gaps;
  // Invariant: 1 when a manifest carrying the id was found, by its <id>.txt path or by listing the folder; otherwise 0.
  std::size_t manifests{0};
  // Invariant: true when no id was found in the input, no manifest carries the id, no behaviour was named or read, an animation or offsets file could not be read, an archive or mod folder was skipped, or the manifest search was cut, so an empty gap list is not a clean verdict.
  bool incomplete{false};
  // Invariant: non-empty when the input could not be used (no input, both a log and text, log too large or unreadable); the other fields are then unset.
  std::string refusal;
  std::vector<std::string> notes;
};

// Requires a log file or text, not both; a log over max_log_bytes is refused by name and never partly read.
CrashSubgraph analyze_crash_subgraph(const AnimationSourceRequest& request, const CrashInput& input, const CrashLimits& limits);

}  // namespace fo4::hkx
