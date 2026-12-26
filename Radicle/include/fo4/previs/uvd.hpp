#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

// --- uvd.hpp ---
// Read-side invariant: `Vis/<plugin>/<cell>.uvd` tomes are read and validated only.
// Native tome writing is Phase 4. The real-data test must pin the CRC variant.


namespace fo4::previs {

inline constexpr std::uint32_t k_uvd_magic = 0xD6000012u;
inline constexpr std::size_t k_uvd_banner_offset = 0xBC;
inline constexpr std::size_t k_uvd_header_min = 0x100;

struct UvdFile {
  std::uint32_t stored_crc{0};
  std::string_view banner;
  // Borrowed image; the caller must keep the bytes alive while the view is used.
  std::span<const std::byte> bytes;

  // CRC invariant: covers bytes [8, end).
  [[nodiscard]] std::span<const std::byte> body() const noexcept {
    return bytes.size() <= 8 ? std::span<const std::byte>{} : bytes.subspan(8);
  }
};

UvdFile parse_uvd(std::span<const std::byte> data);

// CRC-32C (Castagnoli); init and xorout must be 0xFFFFFFFF.
std::uint32_t crc32c(std::span<const std::byte> data) noexcept;

// A bad magic, size, alignment, CRC or banner must be reported.
std::vector<std::string> validate_uvd(std::span<const std::byte> data);

struct UvdWriteRequest {
  std::string_view banner;
  // Payload after the 8-byte header (bytes [8,end)); padded to 16-byte alignment.
  std::span<const std::byte> payload;
};

std::vector<std::byte> write_uvd(const UvdWriteRequest& req);

}  // namespace fo4::previs

// --- uvd_hiz.hpp ---
// Constraint: an object is reported hidden only when every eye finds it behind the occluders, so a missing, empty or non-finite input leaves it visible.


namespace fo4::previs {

// Constraint: one cube-map face is this many pixels square; the mip pyramid above it is built down to one texel.
inline constexpr std::uint32_t k_hiz_face_size = 64;
inline constexpr double k_hiz_near = 1.0;
// Constraint: a box hides only when its nearest depth exceeds the pyramid depth by this much, so a body's own triangles never hide it.
inline constexpr double k_hiz_depth_margin = 0.5;
inline constexpr float k_hiz_view_step = 256.0f;
inline constexpr float k_hiz_view_margin = 256.0f;
inline constexpr std::array<std::uint32_t, 3> k_hiz_max_eyes_per_axis{12, 12, 6};

// Constraint: eyes lie on a grid over the volume, both ends included, at most k_hiz_max_eyes_per_axis per axis; an inverted or non-finite volume gives no eyes.
std::vector<std::array<float, 3>> uvd_hiz_sample_points(const std::array<float, 6>& volume);

// Constraint: one flag per box, 1 when the box is hidden from every eye; occluders are xyz triangles in any winding, and the result is a pure function of the inputs.
std::vector<std::uint8_t> uvd_hiz_hidden(std::span<const std::array<float, 9>> occluders, std::span<const std::array<float, 6>> boxes,
                                         std::span<const std::array<float, 3>> eyes);

}  // namespace fo4::previs

// --- uvd_tile_model.hpp ---
// Constraint: parse and write share these size rules; every offset, count and size in a written tome is derived from the model, never copied from the input.


namespace fo4::previs {

using UvdBytes = std::vector<std::byte>;

inline constexpr std::size_t k_uvd_tome_header_bytes = 0x150;
inline constexpr std::size_t k_uvd_tile_header_bytes = 0x50;

class UvdTileLayoutError : public std::runtime_error {
public:
  explicit UvdTileLayoutError(const std::string& reason) : std::runtime_error(reason) {}
  const char* reason() const noexcept { return what(); }
};

struct UvdKdBytes {
  std::uint32_t node_count{0};
  std::uint32_t map_width{0};
  UvdBytes nodes;
  UvdBytes splits;
  UvdBytes leaf_map;
};

struct UvdTopKdBytes {
  UvdBytes nodes;
  UvdBytes splits;
};

struct UvdTileBytes {
  std::array<float, 6> box{};
  bool leaf{false};
  std::uint32_t flags{0};
  float expand{0.0f};
  std::uint32_t cluster_count{0};
  UvdBytes cells;
  UvdBytes portals;
  UvdBytes planes;
  UvdBytes bsp;
  std::optional<UvdKdBytes> kd;
};

struct UvdRunListBytes {
  std::uint32_t count{0};
  UvdBytes bytes;
};

struct UvdGateBytes {
  std::uint32_t count{0};
  UvdBytes records;
  UvdBytes lists;
  UvdBytes trailer;
};

struct UvdLeafRowBytes {
  std::array<std::uint32_t, 3> words{};
  UvdBytes block;
  std::uint32_t trees_before{0};
};

struct UvdChildBytes {
  std::vector<std::optional<UvdKdBytes>> trees;
  std::vector<UvdLeafRowBytes> rows;
};

struct UvdTileModel {
  std::string banner;
  float lod_base{0.0f};
  std::uint32_t reserved10{0};
  std::array<float, 3> world_min{};
  std::array<float, 3> world_max{};
  std::uint32_t path_bits{0};
  UvdTopKdBytes top_kd;
  UvdBytes slot_paths;
  UvdBytes lod;
  UvdBytes cell_starts;
  std::array<std::uint32_t, 4> widths{};
  UvdRunListBytes run_list_a;
  UvdRunListBytes run_list_b;
  UvdBytes cluster_nodes;
  UvdBytes cluster_portals;
  UvdGateBytes gates;
  UvdBytes object_boxes;
  std::optional<UvdBytes> object_distances;
  UvdBytes object_ids;
  std::vector<std::optional<UvdTileBytes>> slots;
  UvdChildBytes child;
};

// Constraint: the kd node region is 2 bits per node, then a u16 rank per 256 nodes, then one u8 rank per 16 nodes except every sixteenth (measured on 189,036 trees).
std::uint64_t uvd_node_region_bytes(std::uint64_t node_count);
std::uint64_t uvd_leaf_map_bytes(std::uint64_t node_count, std::uint64_t map_width);
std::uint64_t uvd_slot_path_bytes(std::uint64_t slots, std::uint64_t path_bits);
std::uint64_t uvd_run_list_bytes(std::uint64_t count, std::uint64_t bits);

// Constraint: throws UvdTileLayoutError on any gap, overlap, nonzero padding or size/CRC mismatch instead of skipping it.
UvdTileModel parse_uvd_tiles(std::span<const std::byte> bytes);

// Constraint: every offset, count, size, padding byte and the CRC-32C over [8, size) come from the model alone.
UvdBytes write_uvd_tiles(const UvdTileModel& model);

}  // namespace fo4::previs

// --- uvd_tome.hpp ---
// Constraint: a generated tome comes only from the cell's own geometry, never from a vanilla file.


namespace fo4::previs {

// Constraint: the vertex-run length equation at +0x50 scores 0/40 on retail tomes, so this int16 xyz packing is the writer's own layout.
inline constexpr int k_uvd_quantisation = 16384;
inline constexpr std::uint16_t k_uvd_index_end = 0x7FFFu;
inline constexpr std::size_t k_uvd_first_section = 0x150;
inline constexpr std::size_t k_uvd_page_record = 0x70;

struct UvdLeaf {
  // Constraint: leaf count/kind stay a fallback: byte range childAt..childAt+8, scored 2/40 at best by tools/previs/uvd_search.mjs.
  std::uint32_t count{0};
  std::uint32_t kind{0};
};

struct UvdPage {
  float min[3]{};
  float max[3]{};
  // Constraint: positions are xyz triples in cell units and indices stay u16, so one page is one mesh.
  std::vector<float> positions;
  std::vector<std::uint16_t> indices;
  std::vector<UvdLeaf> leaves;
};

struct UvdTomeRequest {
  float world_min[3]{};
  float world_max[3]{};
  std::vector<UvdPage> pages;
  std::string banner;
};

// Constraint: every count and offset in the result is computed from the bytes written, so no vanilla constant leaks in.
std::vector<std::byte> write_uvd_tome(const UvdTomeRequest& request);

// Constraint: patching one page must not disturb another page's bytes, so the reader and writer share one page record.
std::optional<UvdPage> read_uvd_page(std::span<const std::byte> tome, std::size_t page_index);

// Constraint: the tome is rebuilt from its own page table, so a patched page keeps every other payload byte and the table, leaf rows and total size follow the new payload length; the cell body CRC is recomputed over [8, size).
std::vector<std::byte> patch_uvd_page(std::span<const std::byte> tome, std::size_t page_index, const UvdPage& page);

}  // namespace fo4::previs

// --- uvd_tile_body.hpp ---
// Constraint: every decoder here has an encoder that rebuilds the identical bytes, and a decode is claimed only for the shapes the retail sweep proves.



namespace fo4::previs {

inline constexpr std::uint32_t k_uvd_outside_target = 0x3ffffffu;

struct UvdCell {
  std::uint32_t portal_start{0};
  std::uint32_t portal_count{0};
  std::uint32_t list_start{0};
  std::uint32_t list_count{0};
  std::uint32_t cluster{0};
  std::uint32_t tag{0};
  std::array<std::uint16_t, 2> x{};
  std::array<std::uint16_t, 2> y{};
  std::array<std::uint16_t, 2> z{};
};

struct UvdPortal {
  std::uint32_t target{0};
  std::uint32_t hier{0};
  std::uint32_t door{0};
  std::uint32_t outside{0};
  std::uint32_t face{0};
  std::uint16_t plane{0};
  std::uint16_t target_cell{0};
  std::array<std::uint16_t, 2> rect0{};
  std::array<std::uint16_t, 2> rect1{};
};

struct UvdBspNode {
  std::uint32_t low_is_cell{0};
  std::uint32_t high_is_cell{0};
  std::uint32_t plane{0};
  std::uint16_t low{0};
  std::uint16_t high{0};
};

using UvdPlane = std::array<float, 4>;

struct UvdKd {
  std::uint32_t node_count{0};
  std::uint32_t map_width{0};
  std::vector<std::uint8_t> symbols;
  std::vector<float> splits;
  std::vector<std::uint32_t> entries;
};

struct UvdTileBody {
  std::array<float, 6> box{};
  bool leaf{false};
  std::uint32_t flags{0};
  float expand{0.0f};
  std::uint32_t cluster_count{0};
  std::vector<UvdCell> cells;
  std::vector<UvdPortal> portals;
  std::vector<UvdPlane> planes;
  std::vector<UvdBspNode> bsp;
  std::optional<UvdKd> kd;
};

struct UvdBodies {
  std::vector<std::optional<UvdTileBody>> slots;
};

// Constraint: the node region is 2 bits per node (3 = leaf), a u16 internal-node rank per 256 nodes, then a u8 rank per 16 nodes except every sixteenth.
UvdBytes encode_uvd_nodes(std::span<const std::uint8_t> symbols);
std::vector<std::uint8_t> decode_uvd_symbols(std::span<const std::byte> nodes, std::size_t count);

UvdKd decode_uvd_kd(const UvdKdBytes& kd);
UvdKdBytes encode_uvd_kd(const UvdKd& kd);

struct UvdKdRegion {
  std::array<double, 3> lo{};
  std::array<double, 3> hi{};
};

struct UvdKdCut {
  std::uint32_t axis{0};
  double cut{0.0};
  bool stored{false};
};

struct UvdKdWalk {
  std::vector<UvdKdRegion> regions;
  std::vector<std::optional<UvdKdCut>> cuts;
  bool ok{false};
};

// Constraint: children of internal node k are the next two unused indices in level order; a stored cut applies for index < splits.size(), later internals cut at the midpoint.
UvdKdWalk walk_uvd_kd(std::span<const std::uint8_t> symbols, std::span<const float> splits, const std::array<double, 3>& root_lo,
                      const std::array<double, 3>& root_hi, bool implicit_midpoint = true);

UvdTileBody decode_uvd_tile(const UvdTileBytes& tile);
UvdTileBytes encode_uvd_tile(const UvdTileBody& tile);

UvdBodies decode_uvd_bodies(const UvdTileModel& model);
UvdTileModel encode_uvd_bodies(const UvdBodies& bodies, const UvdTileModel& model);

}  // namespace fo4::previs

// --- uvd_tile_build.hpp ---
// Constraint: the builder emits one open tile that lists every object the Hi-Z bake finds visible from at least one sample eye, and leaves the remaining visibility to the retail tooling.



namespace fo4::previs {

inline constexpr char k_uvd_default_banner[] = "T 512.0 SO 128.0 SH 16.000 BF 100 F 0 CS 0.0 - 3.3.17 F 1 0 OG 0";
inline constexpr float k_uvd_lod_base = 512.0f;
inline constexpr std::uint32_t k_uvd_build_faces = 6;

struct UvdBuildObject {
  std::array<float, 6> box{};
  std::uint32_t id{0};
};

struct UvdBuildInput {
  std::optional<std::array<float, 6>> cell_box;
  std::vector<UvdBuildObject> objects;
  // Constraint: an occluder is one placed triangle, so walls assembled from separate bodies occlude together.
  std::vector<std::array<float, 9>> occluders;
  std::string banner;
  std::optional<float> expand;
};

// Constraint: an object is dropped only when uvd_hiz_hidden finds it behind the occluders from every eye over the cell box (the objects' and occluders' padded extent without one); the survivors keep their input order.
std::vector<UvdBuildObject> uvd_cull_occluded(const UvdBuildInput& input);

// Constraint: the box of an xyz triple list, or nothing for an empty, ragged or non-finite list.
std::optional<std::array<float, 6>> uvd_positions_box(std::span<const float> xyz);

// Constraint: a tile's LOD value is cbrt(volume) / lod base rounded to float, measured exact on 321,002 retail tiles.
float uvd_tile_lod(const std::array<float, 6>& box, float lod_base);

// Constraint: expand is the largest power of two of at most longest side / 64 within 16..128, a guess that sits within a factor of two of retail on 99.3% of tiles.
float uvd_default_expand(const std::array<float, 6>& box);

// Constraint: the world box is the cell box joined with every object box, any axis without thickness is widened by one lod base, and a build with neither a box nor an object is refused.
std::array<float, 6> uvd_build_world_box(const UvdBuildInput& input);

// Constraint: throws UvdTileLayoutError for a non-finite or inverted box, a repeated object id, or an input with no extent.
UvdTileModel build_conservative_uvd_model(const UvdBuildInput& input);

// Constraint: the bytes are checked against validate_uvd_tiles before they are returned, so a builder bug cannot reach disk.
UvdBytes write_uvd_tome_tiled(const UvdBuildInput& input);

// Constraint: container issues first, then the tile model's reason or every violated invariant; an empty list is a structurally valid tome.
std::vector<std::string> validate_uvd_tome_tiled(std::span<const std::byte> bytes);

// Constraint: the tome lands at Vis/<plugin folder>/<cell low 24 as %08X>.uvd, and a generated tome's folder is the patch plugin's file name.
std::filesystem::path uvd_tome_path(const std::filesystem::path& data_dir, std::string_view plugin_folder,
                                    std::uint32_t cell_low24);

// Constraint: bytes that fail validation are refused before the file is opened, so a VISI never names a tome the reader rejects.
std::filesystem::path write_visi_tome(const std::filesystem::path& data_dir, std::string_view plugin_folder,
                                      std::uint32_t cell_low24, std::span<const std::byte> tome);

}  // namespace fo4::previs

// --- uvd_tile_check.hpp ---
// Constraint: a claim counts as an invariant only when its table entry is enforced; the measured claims are statistics that never fail a tome.



namespace fo4::previs {

enum class UvdClaim : std::uint8_t {
  CellPortalChain,
  CellPortalSum,
  CellAabbOrdered,
  LeafClusterCount,
  PortalFace,
  PortalOutsideTarget,
  PortalOutsideCellHier,
  PortalTargetTile,
  PortalTargetCell,
  PortalHierarchy,
  PortalPlaneBoundary,
  PortalRects,
  KdConsume,
  KdReencode,
  KdLeafNoCut,
  KdCutsInside,
  KdMapEntries,
  KdMapWidth,
  KdEveryCell,
  PlaneUnit,
  BspPlaneRange,
  BspChildRange,
  BspReachable,
  TopConsume,
  TopLeafFltMax,
  TopBox,
  TopLeafFlag,
  TopLeafSlot,
  TopReencode,
  SlotPaths,
  CellStarts,
  LodEmpty,
  LodPositive,
  HeaderLodBase,
  HeaderWorld,
  HeaderReserved,
  ObjectBoxes,
  ObjectIds,
  ObjectPadding,
  ClusterChain,
  ClusterSum,
  ClusterAabb,
  GatesPresence,
  ChildConsume,
  ChildReencode,
  ChildRows,
  KdMapWidthBsp,
  PortalReciprocity,
  ObjectDistanceBox,
  Count,
};

inline constexpr std::size_t k_uvd_claim_count = static_cast<std::size_t>(UvdClaim::Count);
inline constexpr std::size_t k_uvd_enforced_claims = 46;

struct UvdClaimInfo {
  const char* name;
  bool enforced;
};

const UvdClaimInfo& uvd_claim_info(UvdClaim claim);

struct UvdClaimCount {
  std::uint64_t pass{0};
  std::uint64_t total{0};
};

struct UvdTileViolation {
  std::string claim;
  std::uint64_t failed{0};
  std::uint64_t of{0};
  std::vector<std::string> where;
};

class UvdTileClaims {
public:
  // Constraint: where is called only for the first three failures of a claim, so a retail sweep never formats a string for a passing check.
  template <class Where>
  bool check(UvdClaim claim, bool ok, Where&& where) {
    Slot& slot = slots_[static_cast<std::size_t>(claim)];
    ++slot.count.total;
    if (ok) {
      ++slot.count.pass;
      return true;
    }
    if (slot.examples.size() < 3) {
      slot.examples.push_back(where());
    }
    return false;
  }

  void add_layout_error(const std::string& reason) {
    ++layout_failures_;
    if (layout_reasons_.size() < 3) {
      layout_reasons_.push_back(reason);
    }
  }

  UvdClaimCount count(UvdClaim claim) const { return slots_[static_cast<std::size_t>(claim)].count; }
  std::vector<UvdTileViolation> violations() const;
  std::vector<std::string> lines() const;

private:
  struct Slot {
    UvdClaimCount count;
    std::vector<std::string> examples;
  };
  std::array<Slot, k_uvd_claim_count> slots_{};
  std::uint64_t layout_failures_{0};
  std::vector<std::string> layout_reasons_;
};

struct UvdTileRoundTrip {
  bool stage1{false};
  bool stage2{false};
  bool stage3{false};
};

// Constraint: stage 1 rewrites the byte-range model, stage 2 also decodes and re-encodes every tile interior, stage 3 also re-derives the header sections.
UvdTileRoundTrip uvd_tile_round_trips(std::span<const std::byte> bytes, const UvdTileModel& model);

// Constraint: a model that cannot be decoded is reported as one violation carrying the decode reason, never as a thrown error.
void validate_uvd_tiles(const UvdTileModel& model, UvdTileClaims& claims);
std::vector<UvdTileViolation> validate_uvd_tiles(const UvdTileModel& model);

}  // namespace fo4::previs

// --- uvd_tile_header.hpp ---
// Constraint: slot paths, cell starts, tile leaf flags and the empty-slot LOD marker are derived on encode from the tree and the tiles, never stored in the decoded form.



namespace fo4::previs {

struct UvdCluster {
  std::uint32_t portal_start{0};
  std::uint32_t portal_count{0};
  std::array<std::uint16_t, 2> x{};
  std::array<std::uint16_t, 2> y{};
  std::array<std::uint16_t, 2> z{};
};

struct UvdObjects {
  std::vector<std::array<float, 6>> boxes;
  std::optional<std::vector<std::array<float, 8>>> distances;
  std::vector<std::uint32_t> ids;
};

struct UvdGates {
  std::uint32_t count{0};
  std::vector<std::array<std::uint32_t, 3>> records;
  UvdBytes lists;
  UvdBytes trailer;
};

struct UvdHeader {
  std::string banner;
  float lod_base{0.0f};
  std::uint32_t reserved10{0};
  std::array<float, 3> world_min{};
  std::array<float, 3> world_max{};
  std::array<std::uint32_t, 4> widths{};
  std::vector<std::uint8_t> top_symbols;
  std::vector<float> top_splits;
  std::vector<float> lod;
  UvdObjects objects;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> run_a;
  std::vector<std::pair<std::uint32_t, std::uint32_t>> run_b;
  std::vector<UvdCluster> clusters;
  UvdBytes cluster_portals;
  UvdGates gates;
  std::vector<std::optional<UvdKd>> child_trees;
  std::vector<UvdLeafRowBytes> child_rows;
};

struct UvdSlotPaths {
  std::uint32_t path_bits{0};
  UvdBytes bytes;
};

// Constraint: a slot path is one sentinel bit at pathBits-1-depth with the inverted turns (root first) in the bits above it, measured on 321,002 slots; a tree deeper than 62 levels is refused.
UvdSlotPaths uvd_slot_paths(std::span<const std::uint8_t> symbols);

UvdHeader decode_uvd_header(const UvdTileModel& model);
UvdTileModel encode_uvd_header(const UvdHeader& header, const UvdTileModel& model);

}  // namespace fo4::previs
