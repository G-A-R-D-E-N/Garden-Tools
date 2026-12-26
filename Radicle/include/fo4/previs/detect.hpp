#pragma once

#include "fo4/archive/assets.hpp"
#include "fo4/core/formid.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/previs/csg.hpp"

#include <filesystem>
#include <functional>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// --- cdx.hpp ---
namespace fo4::previs {

// Wire invariant: 16-byte rows ascending by (form, key).
struct CdxRow {
  // word0 invariant: exterior packs signed 12-bit x/y plus kind; interior holds only kind.
  std::uint32_t key{0};
  // word1 must be the full Form-ID of a WRLD (exterior) or interior CELL.
  std::uint32_t form{0};
  std::uint32_t value{0};  // word2 opaque
  std::uint32_t extra{0};  // word3 opaque
};

struct CdxFile {
  std::vector<CdxRow> rows;
};

CdxFile parse_cdx(std::span<const std::byte> data);
std::vector<std::byte> write_cdx(const CdxFile& file);

// Structure check invariant: magic, count/size, ascending rows, interior grid zero.
std::vector<std::string> validate_cdx(std::span<const std::byte> data);

// Kind invariant: interior kinds are 0x80 and up, exterior below.
inline constexpr std::uint8_t k_cdx_interior_kind_min = 0x80;

std::uint8_t cdx_kind(std::uint32_t key) noexcept;
bool cdx_kind_is_interior(std::uint32_t key) noexcept;

struct CdxGrid {
  std::int32_t x{0};
  std::int32_t y{0};
  friend bool operator==(const CdxGrid&, const CdxGrid&) = default;
};

// Exterior coordinates are signed 12-bit fields; encode and decode must round-trip.
CdxGrid decode_cdx_grid(std::uint32_t key) noexcept;
std::uint32_t encode_cdx_grid(const CdxGrid& grid) noexcept;


// A row's cell key: form plus packed grid; interior rows must use grid 0.
struct CdxCellKey {
  std::uint32_t form{0};
  std::uint32_t grid{0};
  friend bool operator==(const CdxCellKey&, const CdxCellKey&) = default;
};

// Constraint: NoPreVis is CELL record flag 0x80.
inline constexpr std::uint32_t k_cell_no_previs_flag = 0x80;

// Kind invariant: exterior OC mesh rows are kind 6 and the key is (packed grid << 8) | 6.
inline constexpr std::uint8_t k_cdx_kind_exterior_oc = 6;

// Invariant: rows are ascending by value, duplicate ids are dropped, form is the WRLD and extra the cell.
std::vector<CdxRow> build_exterior_oc_cdx_rows(std::uint32_t world_form,
                                               std::uint32_t cell_form,
                                               const CdxGrid& grid,
                                               std::span<const std::uint32_t> oc_mesh_ids);

std::vector<CdxRow> find_cdx_rows(const CdxFile& file, const CdxCellKey& key);

void merge_cdx_row(CdxFile& file, const CdxRow& row);

// Invariant: rows must share one (form, key), which replaces every existing row of it; one cell's kind-6 rows are such a block.
void replace_cdx_rows(CdxFile& file, std::span<const CdxRow> rows);

// Lookups must be per cell and never scan the 1.46M rows of Fallout4.cdx.
class CdxIndex {
 public:
  explicit CdxIndex(const CdxFile& file);

  bool contains(const CdxCellKey& key) const noexcept;
  bool has_exterior_row(std::uint32_t world_form, const CdxGrid& grid) const noexcept;
  bool has_interior_row(std::uint32_t cell_form) const noexcept;

 private:
  std::unordered_set<std::uint64_t> keys_;
};

}  // namespace fo4::previs

// --- detect.hpp ---
namespace fo4::previs {

// Section 1.3 findings that the report can prove per cell; tokens must stay stable for consumers.
enum class PrevisIssue : std::uint8_t {
  rvis_without_visi = 0,
  tome_missing = 1,
  tome_invalid = 2,
  cdx_row_missing = 3,
  oc_nif_missing = 4,
  xcri_malformed = 5,
  pcmb_stale = 6,
  visi_stale = 7,
  rvis_malformed = 8,
  pcmb_ref_newer = 9,
  pcmb_record_untimed = 10,
  previs_disabled_by_override = 11,
  pcmb_dropped_by_override = 12,
  tome_unreadable = 13,
  csg_rows_missing = 14,
};

std::string_view to_string(PrevisIssue issue) noexcept;

// Constraint: codes 0 to 13 must keep their values and tokens; a new issue takes the next free code.
// The C ABI must reject a code at or above this; a cast would otherwise wrap to a real token.
inline constexpr std::int32_t k_previs_issue_count = 15;

struct CellIssue {
  PrevisIssue code{PrevisIssue::rvis_without_visi};
  std::string detail;
};

struct OverrideRuleHit {
  PrevisIssue code{PrevisIssue::pcmb_ref_newer};
  FormKey record;
  std::size_t plugin{0};
};

struct CellPrevisInput {
  bool has_pcmb{false};
  bool has_visi{false};
  bool has_rvis{false};
  bool rvis_malformed{false};
  bool has_xcri{false};
  bool has_xpri{false};
  // A false presence flag requires a checked index; unchecked answers must skip.
  bool cdx_checked{false};
  bool has_cdx_row{false};
  bool uvd_checked{false};
  bool has_uvd{false};
  bool uvd_valid{false};
  // A tome that exists but could not be read must not be reported as invalid.
  bool uvd_unreadable{false};
  bool oc_nif_checked{false};
  std::uint32_t missing_oc_nifs{0};
  // Invariant: csg_checked stays false unless the container and the cell's meshes were read.
  bool csg_checked{false};
  bool csg_broken{false};
  // Invariant: csg_not_run requires an applicable check that could not run.
  bool csg_not_run{false};
  std::string csg_detail;
  bool pcmb_stale{false};
  bool visi_stale{false};
  // Cross-plugin override findings are outdated-class only: the pinned broken set must not move.
  std::uint32_t override_refs_newer{0};
  std::uint32_t override_records_untimed{0};
  std::vector<OverrideRuleHit> override_rule_hits;
  bool previs_disabled_by_override{false};
  bool pcmb_zeroed_by_override{false};
  bool xcri_removed_by_override{false};
  // XCRI bytes present below the measured form version must report a skip.
  bool xcri_unmeasured_version{false};
  // Suppressed XCRI findings must stay out of the report; the caller adds its own skip.
  bool xcri_index_checks_suppressed{false};
};

struct CellPrevisStatus {
  bool broken{false};
  bool outdated{false};
  bool skip_unsupported{false};
  std::vector<CellIssue> issues;
  std::vector<CellIssue> outdated_issues;
  std::vector<std::string> skips;
};

CellPrevisStatus diagnose_cell(const CellPrevisInput& input);

struct CellDiagnosis {
  FormKey cell;
  std::size_t plugin{0};
  CellPrevisInput input;
  CellPrevisStatus status;
};

// A cell's CDX location must be WRLD plus XCLC grid, or the cell itself for interior.
struct CdxCellTarget {
  std::optional<FormKey> world;
  std::optional<env::CellGrid> grid;
  FormKey cell;
};

struct TomeLookup {
  bool checked{false};
  bool found{false};
  // A read failure says nothing about the tome's content, so it must stay apart from issues.
  bool read_failed{false};
  std::vector<std::string> issues;
};

// Constraint: not_run requires an applicable check that could not run; an empty answer is silence.
struct CellCsgAnswer {
  bool checked{false};
  bool broken{false};
  bool not_run{false};
  std::vector<std::string> issues;
};

// A null callback requires a skip: the corresponding index was not supplied.
struct LoadOrderIndexes {
  // Answers for the winning record's plugin; an unreadable CDX requires nullopt.
  std::function<std::optional<bool>(std::size_t plugin, const CdxCellTarget& target)> cdx_row;
  // Missing OC NIF count over the XCRI mesh ids; unindexed NIFs require nullopt.
  std::function<std::optional<std::uint32_t>(const FormKey& cell,
                                             std::span<const std::uint32_t> mesh_ids)>
      missing_oc_nifs;
  // Constraint: a missing container must come back as not_run with its reason, never as a clean answer.
  std::function<std::optional<CellCsgAnswer>(const FormKey& cell,
                                             std::span<const std::uint32_t> mesh_ids)>
      csg_rows;
  // A tome lookup must use the RVIS root cell, or the cell itself when RVIS is absent.
  std::function<TomeLookup(const FormKey& tome_cell)> uvd;
  // A plugin without either container leaves its overrides unmeasured and must skip them.
  std::function<bool(std::size_t plugin)> plugin_ships_previs;
};

// Constraint: must return exactly the diagnosis diagnose_load_order gives that winning CELL.
CellDiagnosis diagnose_winning_cell(const env::Environment& env, const env::RecordRef& cell_ref,
                                    const LoadOrderIndexes& indexes);

// Every winning CELL requires a report on decode error, never an abort; unmeasured layouts skip.
std::vector<CellDiagnosis> diagnose_load_order(const env::Environment& env,
                                               const LoadOrderIndexes& indexes);

}  // namespace fo4::previs

// --- impact.hpp ---
namespace fo4::previs {

// Invariant: loses requires an existing detect rule to fire on the environment; anything unproven must be may.
enum class ImpactCertainty : std::uint8_t { loses = 0, may = 1 };

std::string_view to_string(ImpactCertainty certainty) noexcept;

struct PrevisImpactCell {
  FormKey cell;
  ImpactCertainty certainty{ImpactCertainty::may};
  std::size_t edited{0};
  // Tokens must stay stable: detect issue codes, precombined_reference_edited, land_edited, child_record_changed, shares_cluster_tome:<root>.
  std::vector<std::string> reasons;
};

// Requires an environment that already holds the plugin's pending edits; a plugin index is an index into env.plugins().
// Constraint: a date-stamp rule cannot see an unsaved edit, so membership in the cell's XCRI list is a may, never a loses.
std::vector<PrevisImpactCell> previs_impact(const env::Environment& env, std::size_t plugin,
                                            const std::optional<FormKey>& only_cell = std::nullopt);

}  // namespace fo4::previs

// --- xcri.hpp ---
namespace fo4::previs {

// Wire format invariant: u32 mesh count, u32 reference word count, mesh ids,
// then (REFR local id, OC id) word pairs; size must equal 8 + 4*meshes + 4*words.
inline constexpr std::uint16_t k_xcri_min_form_version = 0x72;

struct CombinedReference {
  std::uint32_t mesh{0};
  FormKey ref{};
};

struct CombinedIndex {
  std::vector<std::uint32_t> mesh_ids;
  std::vector<CombinedReference> refs;
};

struct XcriRaw {
  std::vector<std::uint32_t> mesh_ids;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> refs;
  bool one_word_refs{false};
};

// Malformed payload must throw fo4::parse_error.
XcriRaw parse_xcri_bytes(std::span<const std::byte> data, std::uint16_t form_version = k_xcri_min_form_version);
// Serialization must round-trip: write(parse(x)) == x on every vanilla payload.
std::vector<std::byte> write_xcri_bytes(const XcriRaw& raw);

// A malformed present subrecord must throw fo4::env::WorldDecodeError.
std::optional<CombinedIndex> decode_combined_index(const env::Environment& env,
                                                   const env::RecordRef& cell_ref);

// Packed date invariant: year = 2000 + (v >> 9), month = (v >> 5) & 15, day = v & 31.
struct PackedDate {
  unsigned year{0};
  unsigned month{0};
  unsigned day{0};
};

PackedDate decode_packed_date(std::uint16_t value) noexcept;
// A newer child version date requires the CELL stamp to be restamped.
bool is_precalc_stale(std::uint16_t cell_stamp, std::uint16_t child_date) noexcept;

}  // namespace fo4::previs

// --- previs_data.hpp ---
namespace fo4::previs {

// Census of one asset scan; a problem must mark the touched index unchecked or fail closed.
struct PrevisDataSummary {
  std::size_t cdx_files{0};
  std::size_t cdx_rows{0};
  std::size_t csg_files{0};
  std::size_t csg_rows{0};
  std::size_t csg_chunks{0};
  std::size_t tome_files{0};
  std::size_t oc_nif_files{0};
  std::vector<std::string> problems;
};

// File system answers for diagnose_load_order; all logic must stay native, the panel only displays.
class PrevisData {
 public:
  // Asset roots must be lowest priority first; later roots win and loose must beat archives.
  // A scan must cover <plugin>.cdx, `<plugin> - Geometry.csg`, every GNRL BA2 and loose Vis and
  // Meshes/PreCombined files; a .psg must fail the CSG container check closed.
  static PrevisData load(std::span<const std::filesystem::path> asset_roots,
                         const env::Environment& env);

  LoadOrderIndexes indexes() const;

  const PrevisDataSummary& summary() const noexcept { return summary_; }
  const env::Environment& environment() const noexcept { return *env_; }

 private:
  struct TomeLocation {
    std::size_t resolver{0};
    archive::AssetLocation location;
  };

  struct NifIndex {
    // Key assembly must be (cell low 24 bits << 32) | OC id.
    std::unordered_set<std::uint64_t> entries;
    std::unordered_set<std::uint32_t> cells;
  };

  struct NifLocation {
    std::size_t resolver{0};
    archive::AssetLocation location;
  };

  // The lookup conversions require the load order, so PrevisData borrows it.
  const env::Environment* env_{nullptr};
  std::size_t base_plugin_{0};
  bool base_known_{false};
  std::unordered_map<std::string, std::size_t> plugin_by_name_;
  std::unordered_map<std::string, std::size_t> plugin_by_stem_;
  std::unordered_map<std::size_t, CdxIndex> cdx_;
  std::unordered_set<std::size_t> cdx_present_;
  std::unordered_set<std::size_t> cdx_unreadable_;
  bool cdx_complete_{true};
  std::unordered_set<std::size_t> csg_present_;
  // Invariant: filled once at load, after every CSG root is scanned, from csg_present_.
  std::vector<std::pair<std::uint32_t, std::size_t>> csg_hashed_containers_;
  // A decided plugin must not be re-read from a lower-priority root.
  std::unordered_set<std::size_t> csg_decided_;
  std::unordered_map<std::size_t, NifIndex> nifs_;
  std::map<std::pair<std::size_t, std::uint64_t>, NifLocation> nif_locations_;
  bool nif_complete_{true};
  // Winning container per plugin, plus caches: building an index must not decompress.
  std::unordered_map<std::size_t, std::filesystem::path> csg_paths_;
  std::unordered_set<std::size_t> csg_unreadable_;
  mutable std::unordered_map<std::size_t, std::optional<CsgRowIndex>> csg_index_;
  // Invariant: a csg_failures_ entry is why that plugin's index is unavailable.
  mutable std::unordered_map<std::size_t, std::string> csg_failures_;
  mutable std::map<std::pair<std::size_t, std::uint64_t>, std::optional<std::vector<CsgMeshSpan>>> nif_meshes_;
  std::unordered_map<std::string, TomeLocation> tomes_;
  bool tome_complete_{true};
  std::vector<archive::AssetResolver> resolvers_;
  mutable std::unordered_map<std::string, TomeLookup> tome_cache_;
  PrevisDataSummary summary_;

  std::optional<bool> cdx_answer(std::size_t plugin, const CdxCellTarget& target) const;
  std::optional<std::uint32_t> missing_oc_nifs(const FormKey& cell,
                                               std::span<const std::uint32_t> mesh_ids) const;
  CellCsgAnswer csg_answer(const FormKey& cell, std::span<const std::uint32_t> mesh_ids) const;
  const CsgRowIndex* csg_index(std::size_t plugin) const;
  std::optional<std::vector<CsgMeshSpan>> nif_meshes(std::size_t plugin, std::uint64_t key) const;
  TomeLookup tome_answer(const FormKey& tome_cell) const;

  bool encode_in_plugin(const FormKey& key, std::size_t plugin, std::uint32_t& out) const;
  std::optional<std::size_t> owner_plugin(const FormKey& cell) const;
  std::string base_plugin_lower() const;
  bool plugin_ships_previs(std::size_t plugin) const;
  void check_csg_containers();
  void scan_assets(const std::filesystem::path& root);
  std::unordered_set<std::string> seen_archive_names_;
  void scan_cdx(const std::filesystem::path& root);
  void scan_csg(const std::filesystem::path& root);
  void add_tome(const std::string& plugin_lower, std::uint32_t value, TomeLocation location);
  void add_nif(const std::string& plugin_lower, std::uint32_t cell, std::uint32_t id,
               NifLocation location);
};

}  // namespace fo4::previs

// --- stamp.hpp ---
namespace fo4::previs {

enum class StampStatus {
  ok,
  record_missing,
  subrecord_error,
  form_version_unsupported,
};

struct StampRequest {
  std::uint16_t pcmb_stamp{0};
  std::uint16_t visi_stamp{0};
  XcriRaw xcri{};
  // RVIS is a 4-byte file Form-ID of the root cell, encoded against the stamped plugin's master list.
  // Empty leaves the record's RVIS as it is.
  std::optional<RawFormId> rvis_root;
};

StampStatus stamp_cell_previs(Plugin& plugin, const FormKey& cell_key, const StampRequest& req);

// Raises a CELL override to the form version that can hold XCRI, converting the older XOWN and XCLL layouts.
void raise_cell_form_version(Plugin& plugin, const FormKey& cell_key);

}  // namespace fo4::previs
