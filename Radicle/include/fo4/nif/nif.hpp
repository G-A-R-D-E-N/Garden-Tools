#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>


namespace fo4::nif {

struct NifHeaderInfo {
  std::uint32_t file_version{0};
  std::uint32_t user_version{0};
  std::uint32_t block_count{0};
  bool readable{false};
  std::vector<std::string> block_types;
};

// Invariant: never throws; an unreadable header sets readable false and keeps every type name read before the failure.
// Constraint: reads any NetImmerse or Gamebryo version from 5.0.0.1 up, not only 20.2.0.7, so it is cheaper and wider than read_nif.
NifHeaderInfo read_nif_header(std::span<const std::byte> bytes) noexcept;

enum class NifSkinScan : std::int32_t { no_skin = 0, skin = 1, unknown = 2 };

// Invariant: a skin instance type name seen before a failure answers skin; otherwise a readable header answers no_skin and an unreadable one unknown.
NifSkinScan scan_nif_skin(std::span<const std::byte> bytes) noexcept;

}  // namespace fo4::nif

namespace fo4::nif {

struct Transform {
  float t[3]{};
  float r[9]{1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
  float s{1.0f};
};

struct BlockInfo {
  std::string type;
  std::size_t offset;
  std::size_t size;
};

struct Node {
  std::uint32_t block{0};
  std::string type;
  std::string name;
  std::int32_t parent{-1};
  std::vector<std::uint32_t> children;
  Transform local;
  std::uint32_t flags{0};
  bool hidden{false};
  std::optional<std::int32_t> value;
};

class NifFile;

namespace detail {
// Requires bytes of the block's own size, so no offset moves.
void overwrite_block_bytes(NifFile& nif, std::uint32_t block, std::span<const std::byte> bytes);
}  // namespace detail

class NifFile {
public:
  std::uint32_t version() const noexcept { return version_; }
  std::uint32_t user_version() const noexcept { return user_version_; }
  std::uint32_t bs_version() const noexcept { return bs_version_; }
  const std::vector<std::byte>& bytes() const noexcept { return bytes_; }
  const std::vector<std::string>& strings() const noexcept { return strings_; }
  const std::vector<BlockInfo>& blocks() const noexcept { return blocks_; }
  const std::vector<std::uint32_t>& roots() const noexcept { return roots_; }
  const std::vector<std::uint32_t>& children(std::uint32_t block) const { return children_.at(block); }
  std::int32_t parent(std::uint32_t block) const { return parents_.at(block); }
  const std::vector<Node>& nodes() const noexcept { return nodes_; }
  std::int32_t node_for_block(std::uint32_t block) const noexcept {
    return block < node_of_block_.size() ? node_of_block_[block] : -1;
  }

private:
  friend NifFile read_nif(std::span<const std::byte> bytes);
  friend void detail::overwrite_block_bytes(NifFile& nif, std::uint32_t block, std::span<const std::byte> bytes);

  std::vector<std::byte> bytes_;
  std::uint32_t version_{0};
  std::uint32_t user_version_{0};
  std::uint32_t bs_version_{0};
  std::vector<std::string> strings_;
  std::vector<BlockInfo> blocks_;
  std::vector<std::uint32_t> roots_;
  std::vector<std::vector<std::uint32_t>> children_;
  std::vector<std::int32_t> parents_;
  std::vector<Node> nodes_;
  std::vector<std::int32_t> node_of_block_;
};

NifFile read_nif(std::span<const std::byte> bytes);

struct Bone {
  std::string name;
  std::int32_t block{-1};
  float center[3]{};
  float radius{0.0f};
  float rotation[9]{1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f};
  float translation[3]{};
  float scale{1.0f};
};

struct Shader {
  std::uint32_t block{0};
  std::uint32_t type{0};
  std::string name;
  std::int32_t texture_set_ref{-1};
  std::vector<std::string> textures;
};

struct Shape {
  std::uint32_t block{0};
  std::string name;
  std::vector<float> verts;
  std::vector<float> dynamic_verts;
  std::vector<float> normals;
  std::vector<float> uvs;
  std::vector<float> uvs2;
  std::vector<float> tangents;
  std::vector<float> bitangents;
  std::vector<float> colors;
  std::vector<std::uint16_t> tris;
  std::vector<float> weights;
  std::vector<std::uint8_t> bone_indices;
  std::vector<Bone> bones;
  std::int32_t parent_node{-1};
  std::int32_t skin_ref{-1};
  std::int32_t shader_ref{-1};
  std::int32_t alpha_ref{-1};
  std::string material;
  std::vector<std::string> textures;
  std::string warning;
  bool hidden{false};
  bool skin_lost{false};
};

std::vector<Shape> read_shapes(const NifFile& nif);
// Invariant: the four tri-shape types share the BSTriShape layout read_shape decodes.
bool is_shape_block_type(std::string_view type);
// Requires is_shape_block_type(nif.blocks().at(block).type); throws parse_error for a malformed block.
Shape read_shape(const NifFile& nif, std::uint32_t block);
Transform shape_to_global(const NifFile& nif, std::uint32_t block);
// Invariant: unlike shape_to_global this applies the root node transform, as the engine and xLODGen do.
Transform shape_to_world(const NifFile& nif, std::uint32_t block);
Transform block_transform(const NifFile& nif, std::uint32_t block);
// Requires is_shape_block_type; the sphere is centre xyz then radius.
std::array<float, 4> shape_bounding_sphere(const NifFile& nif, std::uint32_t block);
std::int32_t billboard_mode(const NifFile& nif, std::uint32_t block);

std::int32_t shape_parent_node(const NifFile& nif, std::uint32_t block);

Shader read_shader(const NifFile& nif, std::uint32_t block);

std::vector<Bone> read_bones(const NifFile& nif, std::uint32_t instance_block);

// Invariant: BSXFlags is a NiIntegerExtraData, so a block is a u32 name index then the u32 flag word.
constexpr std::uint32_t k_bsx_editor_marker_bit = 1U << 5U;
// Requires a BSXFlags block; the word is the one the engine tests for is_editor_marker.
std::uint32_t read_bsx_flags(const NifFile& nif, std::uint32_t block);
bool is_editor_marker(std::uint32_t bsx_flags) noexcept;
// Invariant: owner_block is the first node or shape block whose extra data list names this block, -1 when none does.
struct StringExtraData {
  std::uint32_t block{0};
  std::int32_t owner_block{-1};
  std::string name;
  std::string value;
};
constexpr std::size_t k_max_string_extra_data_text = std::size_t{16} * 1024 * 1024;
// Invariant: one entry per NiStringExtraData block in block order; throws parse_error for a malformed block or when the names and values together exceed k_max_string_extra_data_text.
std::vector<StringExtraData> read_string_extra_data(const NifFile& nif);
struct ScannedConnectPoint {
  std::string parent;
  std::string name;
  float rotation_wxyz[4]{1.0f, 0.0f, 0.0f, 0.0f};
  float translation[3]{};
  float scale{1.0f};
};
struct ScannedConnectChildren {
  bool skinned{false};
  std::vector<std::string> names;
};
struct SubSegment {
  std::uint32_t start_index{0};
  std::uint32_t primitives{0};
  std::uint32_t parent_array_index{0};
  std::uint32_t unused{0};
};
struct Segment {
  std::uint32_t start_index{0};
  std::uint32_t primitives{0};
  std::uint32_t parent_array_index{0};
  std::vector<SubSegment> sub_segments;
};
struct SegmentUserData {
  std::uint32_t user_index{0};
  std::uint32_t bone_id{0};
  std::vector<float> cut_offsets;
};
struct SegmentTable {
  std::uint32_t primitives{0};
  std::uint32_t total_segments{0};
  std::vector<Segment> segments;
  std::vector<std::uint32_t> segment_starts;
  std::vector<SegmentUserData> user_data;
  std::string ssf_file;
};
std::vector<ScannedConnectPoint> read_connect_parents(const NifFile& nif);
std::vector<ScannedConnectChildren> read_connect_children(const NifFile& nif);
SegmentTable read_segments(const NifFile& nif, std::uint32_t block);

}  // namespace fo4::nif

namespace fo4::nif {

// Constraint: sorting keeps the on-disk child count, drops null slots and fills the tail with -1.
std::vector<std::byte> sort_children_by_name(const NifFile& nif, std::uint32_t node);

// Constraint: the child needs no parent and must not be an ancestor; the node's child list must end its block.
std::vector<std::byte> append_child(const NifFile& nif, std::uint32_t node, std::uint32_t child);

// Constraint: only childless nodes and shape blocks may be copied; a shape copy shares skin, shader and texture refs.
std::vector<std::byte> duplicate_block(const NifFile& nif, std::uint32_t block);

}  // namespace fo4::nif

namespace fo4::nif {

constexpr std::string_view k_connect_parents_type = "BSConnectPoint::Parents";
constexpr std::string_view k_connect_children_type = "BSConnectPoint::Children";
// Invariant: vanilla workshop meshes name this parent with no node of that name in the file.
constexpr std::string_view k_workshop_connect_parent = "WorkshopConnectPoints";

// Invariant: field order follows nif.xml:BSConnectPoint; rotation is w, x, y, z (nif.xml:Quaternion).
struct ConnectPoint {
  std::string parent;
  std::string name;
  float rotation[4]{1.0f, 0.0f, 0.0f, 0.0f};
  float translation[3]{};
  float scale{1.0f};
};

struct ConnectParents {
  std::string name;
  std::vector<ConnectPoint> points;
};

struct ConnectChildren {
  std::string name;
  bool skinned{false};
  std::vector<std::string> names;
};

std::vector<std::uint32_t> connect_point_blocks(const NifFile& nif);
// Requires a BSConnectPoint::Parents block; throws parse_error for any other block.
ConnectParents read_connect_parents(const NifFile& nif, std::uint32_t block);
// Requires a BSConnectPoint::Children block; throws parse_error for any other block.
ConnectChildren read_connect_children(const NifFile& nif, std::uint32_t block);
enum class ConnectParentResolution { local, resolved, unresolved, ambiguous };
// Invariant: local is an empty or WorkshopConnectPoints parent; resolved names one node; unresolved names none; ambiguous names two or more.
ConnectParentResolution connect_parent_resolution(const NifFile& nif, const ConnectPoint& point);
// Requires a local or resolved parent (see connect_parent_resolution); throws parse_error otherwise.
std::array<float, 3> connect_point_world_position(const NifFile& nif, const ConnectPoint& point);

// Requires a JSON array of ops {op, block, index?, field?, value?}; see docs/NIF.md for the op table.
// Invariant: refuses a missing block, a bad index, a non-finite number and a parent that is not a node in the file, unless the same name already sits on a point in that block (set parent ops only).
std::vector<std::byte> apply_connect_point_edits_json(const NifFile& nif, std::string_view text);

}  // namespace fo4::nif

namespace fo4::archive {
class AssetResolver;
}

namespace fo4::nif {

// Invariant: uri keeps a relative texture URI, copy and png write beside the .glb, embed puts DDS, PNG and JPEG in BIN.
enum class GltfTextureMode : std::uint8_t { uri, copy, png, embed };

struct GltfOptions {
  bool materials{true};
  GltfTextureMode textures{GltfTextureMode::uri};
  bool tangents{true};
  bool vertex_colours{true};
  const archive::AssetResolver* assets{nullptr};
};

struct GltfFile {
  std::string path;  // relative to the .glb, '/' separated
  std::vector<std::byte> bytes;
};

struct GltfExport {
  std::vector<std::byte> glb;
  std::vector<GltfFile> files;
  std::vector<std::string> warnings;
};

// Invariant: the glb is one binary glTF 2.0 scene in metres, Y-up, with node transforms and inverse binds in NIF units; HKX clips are not written.
GltfExport export_glb(const NifFile& nif, const GltfOptions& options = {});

}  // namespace fo4::nif

namespace fo4::nif {

// Invariant: spot angles are not decoded; the third colour triple holds the radius on vanilla point lights (see code-notes).
struct Light {
  std::uint32_t block{0};
  std::string type;
  std::string name;
  std::int32_t parent_block{-1};
  std::uint32_t flags{0};
  Transform local;
  bool has_colors{false};
  float dimmer{0.0f};
  std::array<float, 3> ambient_color{};
  std::array<float, 3> diffuse_color{};
  std::array<float, 3> specular_or_radius{};
  bool has_attenuation{false};
  std::array<float, 3> attenuation{};
};

// Requires a parsed NIF; light blocks are NiPointLight, NiAmbientLight, NiDirectionalLight and NiSpotLight, in block order.
std::vector<Light> read_lights(const NifFile& nif);

}  // namespace fo4::nif

namespace fo4::nif::import_detail {
struct Mesh;
}  // namespace fo4::nif::import_detail

namespace fo4::nif::model_detail {

using import_detail::Mesh;
using Vec3 = std::array<float, 3>;

// Invariant: every op refuses with a reason instead of writing a partial mesh.
// Invariant: new vertices copy every attribute channel the mesh carries.
// Invariant: skin bone indices are inherited from the nearer endpoint and never blended.

// Constraint: the selection names triangle indices, not corners.
// Constraint: an empty selection is a refusal.
// Constraint: an out-of-range face is a refusal.
// Constraint: a non-positive or non-finite distance is a refusal.
// Constraint: missing or non-finite normals are a refusal.
std::optional<std::string> extrude_faces(Mesh& mesh, const std::vector<std::uint32_t>& tris, float distance);

// Constraint: the loops hold vertex indices of equal length (at least two).
// Constraint: every index must be in range and no vertex may appear twice.
// Invariant: the band follows the loop order and wraps around.
std::optional<std::string> bridge_loops(Mesh& mesh, const std::vector<std::uint32_t>& loop_a,
                                        const std::vector<std::uint32_t>& loop_b);

// Constraint: the normal must be non-zero and finite.
// Constraint: the offset must be finite.
// Invariant: triangles fully on either side (within the epsilon) are kept.
// Invariant: crossing triangles are split and zero-area pieces are dropped and counted.
// Invariant: triangles_added counts the pieces written for split triangles.
// Constraint: a cut that needs past 65535 vertices is a refusal.
struct KnifeResult {
  std::size_t triangles_added{0};
  std::size_t degenerate_dropped{0};
};
std::optional<std::string> knife_plane(Mesh& mesh, const Vec3& normal, float offset, KnifeResult* result = nullptr,
                                       float epsilon = 1e-6f);

// Constraint: consecutive ring edges share a vertex; first and last share a vertex.
// Constraint: no vertex appears in more than two ring edges.
// Invariant: every ring edge is split at its midpoint.
// Invariant: every triangle the cut passes through is re-triangulated.
// Constraint: a loop no triangle crosses cleanly is refused.
std::optional<std::string> cut_loop(Mesh& mesh, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& ring);

// Constraint: every selected edge must exist in the mesh and be manifold.
// Constraint: selected edges share no endpoint, so each corner takes one inset.
// Constraint: every endpoint may touch only the edge's adjacent triangles, so no crack is left.
// Invariant: each endpoint is chamfered at width into its adjacent face.
// Invariant: a two-face edge gains the chamfer quad and a boundary edge gains a strip.
std::optional<std::string> bevel_edges(Mesh& mesh, const std::vector<std::pair<std::uint32_t, std::uint32_t>>& edges,
                                       float width);

// Constraint: the quaternion must be finite with a non-zero length.
// Constraint: the scale must be finite and non-zero.
// Invariant: rotation about the pivot applies first, then axial scale about the pivot, then translation.
// Invariant: modal (interactive) transforms call this per pointer event.
struct ModalTransform {
  Vec3 translation{0.0f, 0.0f, 0.0f};
  std::array<float, 4> rotation{0.0f, 0.0f, 0.0f, 1.0f};
  Vec3 scale{1.0f, 1.0f, 1.0f};
  Vec3 pivot{0.0f, 0.0f, 0.0f};
};
std::optional<std::string> transform_about_pivot(Mesh& mesh, const ModalTransform& xf);

}  // namespace fo4::nif::model_detail
