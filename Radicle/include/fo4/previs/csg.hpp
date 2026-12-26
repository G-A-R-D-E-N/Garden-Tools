#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <expected>
#include <filesystem>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// --- lod_levels.hpp ---
// Constraint: a shipped combined object gives each LOD level its own contiguous vertex block, measured on 1200 objects.


namespace fo4::previs {

inline constexpr std::size_t k_previs_lod_levels = 3;

// Constraint: the weld cell follows the mesh mean edge, the only size-free scale that tracks shipped reductions across bands.
inline constexpr float k_previs_lod1_edge_factor = 1.40f;
inline constexpr float k_previs_lod2_edge_factor = 1.20f;

// Constraint: a level keeps a subset of the source vertices, so its vertices are re-packed from the source bytes.
struct LodLevel {
  std::vector<std::uint32_t> kept_vertices;
  std::vector<std::uint16_t> triangles;
};

using LodLevels = std::array<LodLevel, k_previs_lod_levels>;

// Constraint: the object buffer holds one vertex block per level in level order, so a level's indices shift by its block start.
struct PackedLodLevels {
  std::vector<std::byte> vertices;
  std::vector<std::uint16_t> indices;
  std::array<std::vector<std::uint16_t>, k_previs_lod_levels - 1> higher_lod_indices{};
  std::array<std::uint32_t, k_previs_lod_levels> level_vertex_count{};
  std::uint32_t vertex_count{0};
};

// Constraint: a weld cell is a world-space length per level, so a caller can hold the mesh and the rule apart.
struct LodWeldCells {
  float level1{0.0f};
  float level2{0.0f};
};

// Constraint: a shipped object states its ratios as triangle fractions, so a target is the same quantity per level.
struct LodLevelTarget {
  float level1{0.0f};
  float level2{0.0f};
};

// Constraint: the rule scales its cell by the mesh mean edge, so the harness needs the same measurement.
float mean_edge_length(std::span<const float> positions, std::span<const std::uint16_t> indices);

// Constraint: shrinking edges is what a weld removes, so its cell can be read off the edge-length distribution.
float edge_percentile(std::span<const float> positions, std::span<const std::uint16_t> indices, float percentile);

// Constraint: level 0 is the source mesh, so only levels above it are welded on a grid.
LodLevels reduce_mesh_levels(std::span<const float> positions, std::span<const std::uint16_t> indices);

// Constraint: the calibration harness sweeps cells directly, so the rule and the welding stay separable.
LodLevels reduce_mesh_levels_with_cells(std::span<const float> positions, std::span<const std::uint16_t> indices,
                                        const LodWeldCells& cells);

// Constraint: an object's own ratio is exact only through the weld cell, so the target is solved per level.
LodLevels reduce_mesh_levels_to_target(std::span<const float> positions, std::span<const std::uint16_t> indices,
                                       const LodLevelTarget& target);

// Constraint: the ratios a caller asked for are reported back, so a target is checked on the produced levels.
std::array<float, k_previs_lod_levels> lod_triangle_ratios(const LodLevels& levels);

// Constraint: a pinned level is only reproducible with the cell it solved to, so the solve is reported to the caller.
LodWeldCells solve_lod_weld_cells(std::span<const float> positions, std::span<const std::uint16_t> indices,
                                  const LodLevelTarget& target);


// Constraint: u16 indices address at most 65535 vertices, so a large mesh keeps fewer levels rather than failing the cell.
std::optional<PackedLodLevels> pack_lod_levels(const LodLevels& levels, std::span<const std::byte> vertices,
                                               std::size_t stride);

}  // namespace fo4::previs

// --- oc_nif_rewrite.hpp ---
namespace fo4::previs {

std::optional<std::vector<std::byte>> replace_shared_geom_extra_block(std::span<const std::byte> nif_bytes,
                                                                      std::span<const std::byte> new_extra_block);

std::optional<std::vector<std::byte>> replace_nif_block_at(std::span<const std::byte> nif_bytes,
                                                           std::size_t block_index,
                                                           std::span<const std::byte> new_block);

std::optional<std::vector<std::byte>> graft_first_shape_mesh_into_shell(std::span<const std::byte> shell_nif,
                                                                         std::span<const std::byte> stat_nif);

}  // namespace fo4::previs

// --- csg.hpp ---
// Read-side invariant: chunk entries are (compressed size, absolute offset) and
// chunks must be contiguous from the table end to EOF.
// A `.psg`-shaped file must fail closed: its layout is unmeasured.
// Constraint: a row is offset, descriptor low, descriptor high, vertex count and index count, measured on all rows.



namespace fo4::nif {
struct ShapeMeshData;
struct Transform;
}

namespace fo4::previs {

// Source of truth, measured: a shipped `_OC.NIF` carries no `BSTriShape` at all (0 shapes across 429 objects in 48 DLC extras), so its Shared extra is a `(file hash, stream offset)` table and the geometry it names is this CSG stream, never a shape in the same file.
inline constexpr std::string_view k_occluder_geometry_source = "csg";

inline constexpr std::size_t k_csg_row_bytes = 20;
inline constexpr std::size_t k_csg_chunk_entry_bytes = 8;
// Measured invariant: every chunk inflates to 65536 bytes except a smaller final chunk.
inline constexpr std::size_t k_csg_inflated_chunk_max = 65536;

struct CsgRow {
  std::array<std::byte, k_csg_row_bytes> bytes{};
};

struct CsgFile {
  std::vector<CsgRow> rows;
  std::vector<std::vector<std::byte>> chunks;
};

CsgFile parse_csg(std::span<const std::byte> data);
std::vector<std::byte> write_csg(const CsgFile& file);

// Structure check: magic, counts, table bounds, contiguous chunk offset ending at EOF, zlib headers.
std::vector<std::string> validate_csg(std::span<const std::byte> data);

// Decompresses one stored chunk; output must not exceed k_csg_inflated_chunk_max.
std::vector<std::byte> decompress_csg_chunk(std::span<const std::byte> chunk);

// Constraint: one mesh as the stream stores it, vertices at the descriptor stride then one u16 index list per LOD level.
struct CsgMeshObject {
  std::uint64_t vertex_desc{0};
  std::uint32_t vertex_count{0};
  std::vector<std::byte> vertices;
  std::vector<std::uint16_t> indices;
  // Constraint: levels above LOD0 own a vertex block of their own, so an empty list writes an absent level.
  std::array<std::vector<std::uint16_t>, k_previs_lod_levels - 1> higher_lod_indices{};
  // Constraint: a level's vertices are contiguous in the object buffer, measured on 241 of 241 tri-level objects.
  std::array<std::uint32_t, k_previs_lod_levels> level_vertex_count{};

  std::size_t vertex_bytes() const noexcept { return static_cast<std::size_t>(vertex_desc & 0xFu) * 4u; }

  std::vector<std::uint16_t> level_indices(std::size_t level) const {
    if (level == 0) return indices;
    return level <= higher_lod_indices.size() ? higher_lod_indices[level - 1] : std::vector<std::uint16_t>{};
  }

  std::size_t stream_bytes() const noexcept {
    std::size_t words = indices.size();
    for (const auto& level : higher_lod_indices) words += level.size();
    return vertex_count * vertex_bytes() + words * 2u;
  }
};

struct CsgMeshRow {
  std::uint32_t data_offset{0};
  std::uint64_t vertex_desc{0};
  std::uint32_t vertex_count{0};
  std::uint32_t index_count{0};
  // Constraint: the _OC object record repeats these counts and their u16 offsets inside the index block.
  std::array<std::uint32_t, k_previs_lod_levels> lod_triangle_count{};
  std::array<std::uint32_t, k_previs_lod_levels> lod_index_offset{};
  std::array<std::uint32_t, k_previs_lod_levels> lod_vertex_count{};
  std::array<std::uint32_t, k_previs_lod_levels> lod_vertex_offset{};
};

// Constraint: a row is exactly k_csg_row_bytes.
CsgMeshRow decode_csg_row(std::span<const std::byte> row);
void encode_csg_row(const CsgMeshRow& row, std::span<std::byte> out);

struct CsgBuilt {
  std::vector<std::byte> bytes;
  std::vector<CsgMeshRow> rows;
};

// Constraint: vertex bytes and index words are written as they stand, and a descriptor csg_vertex_stride rejects throws.
// Constraint: a non-empty existing container is kept as is and the new meshes are appended after its stream, so earlier row offsets stay valid.
CsgBuilt build_csg(std::span<const CsgMeshObject> meshes, std::span<const std::byte> existing = {});

std::vector<std::byte> inflate_csg_stream(const CsgFile& file);

// Constraint: one zlib chunk per k_csg_inflated_chunk_max bytes of the stream, the last one smaller, each at the default level.
std::vector<std::vector<std::byte>> deflate_csg_stream(std::span<const std::byte> stream);

// Constraint: measured on DLCworkshop01 and DLCCoast: ba2_crc32 of the lowercased stem plus " - geometry".
std::uint32_t csg_file_hash(std::string_view plugin_filename);

// Constraint: the stride comes only from a descriptor a shipped container declares (12, 16, 20 and 24 bytes); any other is a skip.
std::optional<std::size_t> csg_vertex_stride(const CsgMeshRow& row) noexcept;
std::optional<std::size_t> csg_vertex_stride(std::uint64_t vertex_desc) noexcept;
// Invariant: the one shipped descriptor of a stride (12, 16, 20 or 24), the inverse of csg_vertex_stride.
std::optional<std::uint64_t> csg_shipped_descriptor(std::size_t stride) noexcept;
// Invariant: a half shape keeps its bytes, a full-precision one narrows to half with ties to even, and any other shape or a lane past 65504 must throw parse_error.
CsgMeshObject csg_mesh_from_shape(const nif::ShapeMeshData& shape);
// Requires the transform to be the shape's chain up to but not including the root node (nif::shape_to_global): p' = s * p + t, applied before the half narrowing; a transform whose rotation is not the identity must throw parse_error.
CsgMeshObject csg_mesh_from_shape(const nif::ShapeMeshData& shape, const nif::Transform& frame);
bool csg_frame_is_unrotated(const nif::Transform& frame);
// Invariant: the x, y, z of every vertex as the written half bytes read back, so callers work from what the container holds.
std::vector<float> csg_mesh_positions(const CsgMeshObject& mesh);
// Invariant: bytes the row's mesh occupies in the inflated stream, 0 for an unmeasured descriptor, never a guess.
std::size_t csg_row_stream_bytes(const CsgMeshRow& row) noexcept;

// Invariant: rows are looked up by data_offset, so build() keys the table and counts any row stored below its predecessor.
class CsgRowIndex {
 public:
  // Invariant: only the final chunk is inflated, so stream_length() is exact and the build throws when that chunk fails.
  static CsgRowIndex build(const CsgFile& file);

  std::uint64_t stream_length() const noexcept { return length_; }
  const std::vector<CsgMeshRow>& rows() const noexcept { return rows_; }
  std::size_t unsorted_rows() const noexcept { return unsorted_rows_; }
  // Invariant: nullptr when no row starts at that offset, which is what a dangling _OC.NIF object looks up to.
  const CsgMeshRow* find(std::uint32_t data_offset) const;

 private:
  std::vector<CsgMeshRow> rows_;
  std::uint64_t length_{0};
  std::size_t unsorted_rows_{0};
};

// Constraint: every span must come from one cell's `_OC.NIF` object tables; index_count is the row's unit (3 per triangle).
struct CsgMeshSpan {
  std::uint32_t mesh_id{0};
  std::uint32_t data_offset{0};
  std::uint32_t vertex_count{0};
  std::uint32_t index_count{0};
  // Invariant: a zero vertex_desc must skip the descriptor comparison, never report a mismatch.
  std::uint64_t vertex_desc{0};
  // Invariant: the object's own container hash names the CSG holding its row, whatever folder its _OC.NIF sits in.
  std::uint32_t file_hash{0};

  std::size_t vertex_bytes() const noexcept { return static_cast<std::size_t>(vertex_desc & 0xFu) * 4u; }
};

struct CsgCellVerdict {
  // Invariant: an unmeasured vertex layout makes the whole answer a skip, never a verdict.
  bool checked{false};
  bool broken{false};
  std::vector<std::string> issues;
};

CsgCellVerdict check_csg_cell(const CsgRowIndex& index, std::span<const CsgMeshSpan> meshes);

}  // namespace fo4::previs

// --- shared_geom_extra.hpp ---
namespace fo4::previs {

std::size_t shared_combined_geom_extra_size(std::size_t object_count, std::size_t combined_per_object);

struct SharedGeomExtraLayout {
  std::size_t object_count{0};
  std::size_t combined_per_object{0};
};

bool measure_shared_combined_geom_extra(std::span<const std::byte> block, SharedGeomExtraLayout& out);

std::optional<SharedGeomExtraLayout> detect_shared_geom_layout(std::span<const std::byte> block);

bool walk_shared_combined_geom_extra(std::span<const std::byte> block);

std::size_t shared_combined_object_slots(std::span<const std::byte> block);

struct SharedCombinedRecordXform {
  float translation[3]{};
  float rotation[9]{1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
  float scale{1.0f};
  // Constraint: the stored bound is the mesh's own sphere placed under this transform.
  float bound_center[3]{};
  float bound_radius{0.0f};
};

std::optional<std::size_t> shared_combined_record_offset(std::span<const std::byte> block,
                                                           std::size_t object_index,
                                                           std::size_t combined_index);

bool read_shared_combined_record_xform(std::span<const std::byte> block,
                                       std::size_t object_index,
                                       std::size_t combined_index,
                                       SharedCombinedRecordXform& out);

// Constraint: the record's grayscale word is left as it is and its bounding sphere is moved with the
// transform, so the written instance keeps the bounds of the mesh the record already describes.
bool write_shared_combined_record_xform(std::span<std::byte> block,
                                        std::size_t object_index,
                                        std::size_t combined_index,
                                        const SharedCombinedRecordXform& xform);

// One source mesh of a Shared extra, measured on the vanilla oracles. The extra opens with a table of
// (file hash, data offset) pairs; data_offset addresses the inflated `<plugin> - Geometry.csg` stream, where
// the mesh's vertices (vertex_desc's size each) are followed by its triangles (three u16 each).
struct SharedGeomObject {
  std::uint32_t file_hash{0};
  std::uint32_t data_offset{0};
  std::uint32_t vertex_count{0};
  std::uint32_t lod_levels{0};
  std::uint32_t triangle_count[3]{};
  std::uint32_t triangle_offset[3]{};
  std::uint32_t combined_count{0};
  std::uint64_t vertex_desc{0};

  std::size_t vertex_bytes() const noexcept { return static_cast<std::size_t>(vertex_desc & 0xFu) * 4u; }
  std::size_t triangles() const noexcept {
    return std::size_t{triangle_count[0]} + triangle_count[1] + triangle_count[2];
  }
  // Bytes the mesh occupies in the inflated CSG stream.
  std::size_t stream_bytes() const noexcept { return vertex_count * vertex_bytes() + triangles() * 6u; }
};

struct SharedGeomHeader {
  std::uint64_t vertex_desc{0};
  std::uint32_t vertex_count{0};
  std::uint32_t triangle_count{0};
  std::vector<SharedGeomObject> objects;
};

// Empty unless the block walks as the table layout (hash/offset pairs, then one record per object).
std::optional<SharedGeomHeader> read_shared_geom_header(std::span<const std::byte> block);

std::optional<std::vector<std::byte>> rebuild_compact_shared_geom_extra(
    std::span<const std::byte> template_block,
    std::size_t object_count,
    std::span<const SharedCombinedRecordXform> xforms);

// Constraint: one authored object is its CSG address, its shape descriptor and counts, and one record per placement.
struct SharedGeomObjectWrite {
  std::uint32_t data_offset{0};
  std::uint64_t vertex_desc{0};
  std::uint32_t vertex_count{0};
  // Constraint: one count per LOD level; vanilla may leave lower levels empty (e.g. {0,0,276}).
  std::array<std::uint32_t, k_previs_lod_levels> triangle_count{};
  std::uint32_t lod_levels{k_previs_lod_levels};
  std::vector<SharedCombinedRecordXform> records;
};

// Constraint: triangles are u16 indices, so one object holds at most 65535 vertices; the header totals are bounded by their u32 words only.
inline constexpr std::uint32_t k_shared_geom_max_object_vertices = 65535u;
// Constraint: this is the reader's own bound (header_walkable), not a game limit; a larger block would not re-read.
inline constexpr std::size_t k_shared_geom_max_objects = 512;

enum class SharedGeomBuildError {
  no_objects,
  object_without_records,
  object_without_geometry,
  too_many_objects,
  vertex_count_exceeds_u16,
  totals_exceed_u32,
  template_unsupported,
  result_unreadable,
};

// Constraint: the template must be table layout with one record, and supplies the fields the writer does not own.
std::expected<std::vector<std::byte>, SharedGeomBuildError> build_shared_geom_extra_checked(
    std::span<const std::byte> template_block,
    std::uint32_t file_hash,
    std::span<const SharedGeomObjectWrite> objects);

std::optional<std::vector<std::byte>> build_shared_geom_extra(std::span<const std::byte> template_block,
                                                              std::uint32_t file_hash,
                                                              std::span<const SharedGeomObjectWrite> objects);

}  // namespace fo4::previs

// --- psg.hpp ---
// Constraint: a .psg is `bpsg`, a u32 row count, that many 20-byte CSG rows, then the raw stream to EOF.
// Constraint: the CK's -CompressPSG copies the rows unchanged and deflates the stream in 64 KiB chunks into a `bcsg` container.



namespace fo4::previs {

inline constexpr std::size_t k_psg_header_bytes = 8;

struct PsgFile {
  std::vector<CsgRow> rows;
  // Invariant: the stream a .csg inflates to, so a row's data offset indexes it directly.
  std::vector<std::byte> stream;
};

// Constraint: throws parse_error on a wrong magic or a row table that runs past the file.
PsgFile parse_psg(std::span<const std::byte> data);
std::vector<std::byte> write_psg(const PsgFile& file);

// Invariant: only a definite fault is an issue; a row whose vertex descriptor is unmeasured ends the layout check without a verdict.
std::vector<std::string> validate_psg(std::span<const std::byte> data);

CsgFile csg_from_psg(const PsgFile& file);

// Constraint: throws parse_error when validate_psg reports an issue, so a broken .psg never becomes a .csg.
std::vector<std::byte> compress_psg(std::span<const std::byte> psg);

}  // namespace fo4::previs

// --- bake_oc.hpp ---
namespace fo4::previs {

enum class BakeOcStatus {
  ok,
  io_error,
  invalid_input,
  unsupported,
};

bool oc_nif_has_shared_combined_geom(std::span<const std::byte> nif_bytes);

bool stat_mesh_nif(std::span<const std::byte> nif_bytes);

BakeOcStatus bake_oc_single_source(const std::filesystem::path& source_nif,
                                   const std::filesystem::path& output_oc_nif);

BakeOcStatus bake_oc_single_source_bytes(std::span<const std::byte> source,
                                         const std::filesystem::path& output_oc_nif);

struct OcPlacementTransform {
  float translation[3]{};
  float rotation[9]{1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
  float scale{1.0f};
};

OcPlacementTransform placement_transform_from_euler(float x, float y, float z, float rx, float ry, float rz,
                                                    float scale = 1.0f);

struct OcPlacement {
  std::filesystem::path source_nif;
  OcPlacementTransform xform{};
};

struct BakeOcPlacementsRequest {
  std::filesystem::path template_oc_nif;
  std::vector<OcPlacement> placements;
  // Constraint: a patched object addresses the patch's own container, so the hash and the object's offset come from the caller.
  std::uint32_t csg_file_hash{0};
  std::uint32_t csg_data_offset{0};
  // Constraint: each record's bound is the source STAT's own sphere, measured on the mesh rather than copied from the template.
  float local_center[3]{};
  float local_radius{0.0f};
};

BakeOcStatus bake_oc_from_placements(const BakeOcPlacementsRequest& request,
                                     const std::filesystem::path& output_oc_nif);

BakeOcStatus bake_oc_author_from_stat_shell(const std::filesystem::path& stat_mesh,
                                            const std::filesystem::path& oc_shell,
                                            std::span<const OcPlacement> placements,
                                            const std::filesystem::path& output_oc_nif);

// Constraint: the object addresses the patch's own CSG, so the _OC is self-contained once it ships.
struct OcObjectMesh {
  std::uint64_t vertex_desc{0};
  std::uint32_t vertex_count{0};
  // Constraint: the _OC object carries one triangle list per LOD level, so all three counts are written.
  std::array<std::uint32_t, k_previs_lod_levels> triangle_count{};
  std::uint32_t data_offset{0};
  // Constraint: the bound is the source mesh's own sphere, in the mesh's local space.
  float local_center[3]{};
  float local_radius{0.0f};
};

BakeOcStatus bake_oc_shared_object(const std::filesystem::path& stat_mesh,
                                   const std::filesystem::path& oc_shell,
                                   const OcObjectMesh& mesh,
                                   std::uint32_t csg_file_hash,
                                   std::span<const OcPlacement> placements,
                                   const std::filesystem::path& output_oc_nif);

// Constraint: the bound is the mesh's own sphere moved into cell space by the placement.
SharedCombinedRecordXform record_for_placement(const OcPlacement& placement,
                                                const float local_center[3],
                                                float local_radius);

// Constraint: a shipped STAT mesh arrives from an archive, so the same writer takes its bytes instead of a loose path.
BakeOcStatus bake_oc_shared_objects_bytes(std::span<const std::byte> stat_mesh,
                                          const std::filesystem::path& oc_shell,
                                          std::uint32_t csg_file_hash,
                                          std::span<const SharedGeomObjectWrite> objects,
                                          const std::filesystem::path& output_oc_nif);

// Constraint: a caller that must not leave a half-written cell takes the image instead of a file path.
std::optional<std::vector<std::byte>> bake_oc_shared_objects_image(std::span<const std::byte> stat_mesh,
                                                                  std::span<const std::byte> shell_bytes,
                                                                  std::uint32_t csg_file_hash,
                                                                  std::span<const SharedGeomObjectWrite> objects);

// Constraint: one _OC holds every object of a material, as the shipped multi-object extras do.
BakeOcStatus bake_oc_shared_objects(const std::filesystem::path& stat_mesh,
                                    const std::filesystem::path& oc_shell,
                                    std::uint32_t csg_file_hash,
                                    std::span<const SharedGeomObjectWrite> objects,
                                    const std::filesystem::path& output_oc_nif);

}  // namespace fo4::previs
