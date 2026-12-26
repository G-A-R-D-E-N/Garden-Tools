#pragma once

#include "fo4/core/formid.hpp"
#include "fo4/environment/cell_view.hpp"
#include "fo4/environment/environment.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/previs/detect.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <functional>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

// --- precombine_plan.hpp ---
namespace fo4::previs {

struct PrecombinePlanInstance {
  FormKey reference;
  std::optional<std::string> editor_id;
  forms::PositionRotation transform{};
  float scale{1.0f};
  // Constraint: a base object that clears occludes must not be used as an occluder box by the tome builder.
  bool occludes{true};
  // Constraint: the base object's OBND, unscaled; the world box and diagonal multiply it by scale.
  std::optional<env::ObjectBounds> bounds;
  // Invariant: a SCOL base's parts in file order, filled only by the exterior ck filter; empty for a STAT.
  std::vector<env::ScolPart> scol_parts;
};

// Constraint: a shipped object's own triangle ratios are the exact target, keyed by model path.
struct PrecombineLodTarget {
  float level1{0.0f};
  float level2{0.0f};
};

// Constraint: the caller names targets by the model path the plan groups under, so lookup is case and separator free.
using PrecombineLodTargets = std::map<std::string, PrecombineLodTarget, std::less<>>;

struct PrecombineModelGroup {
  std::string model_path;
  std::vector<PrecombinePlanInstance> instances;
  // Constraint: the writer reads the target off the group it is emitting, so a pinned ratio survives material reordering.
  std::optional<PrecombineLodTarget> lod_target;
};

struct PrecombineSkipCounts {
  std::size_t scripted{0};
  std::size_t enable_parent{0};
  std::size_t foreign_plugin{0};
  std::size_t unresolved_plugin{0};
  std::size_t rotated_node{0};
};

struct PrecombinePlan {
  FormKey cell;
  std::string plugin;
  bool interior{false};
  // Invariant: set only for an exterior cell that has an XCLC grid.
  std::optional<env::CellGrid> grid;
  std::size_t temporary_considered{0};
  std::vector<PrecombineModelGroup> groups;
  // Constraint: targets are reported with the plan, so a caller can see which objects were pinned.
  PrecombineLodTargets lod_targets;
  // Invariant: counts include only references that passed the STAT, model, ownership and not-disabled tests.
  PrecombineSkipCounts skipped;
};

// Invariant: world space, a workshop build primitive's oriented box; reach_squared is (box diagonal + lift) squared.
struct ExteriorWorkshopBox {
  std::array<double, 3> centre{};
  std::array<std::array<double, 3>, 3> rotation{};
  std::array<double, 3> half{};
  double reach_squared{0.0};
};

// Invariant: items are every COBJ product and every member of a product that is a FLST.
struct ExteriorWorkshop {
  std::set<FormKey> items;
  std::vector<ExteriorWorkshopBox> boxes;
  std::set<FormKey> link_targets;
  std::map<std::pair<std::int32_t, std::int32_t>, std::vector<env::CellReferenceListing>> persistent_by_grid;
};

// Constraint: scans the whole load order once, so a caller planning many cells must build it once and pass it in.
ExteriorWorkshop build_exterior_workshop(const env::Environment& env, const FormKey& world);

// Invariant: the point is lifted 3 units before the box test, as the oracle does.
bool exterior_workshop_covers(const ExteriorWorkshop& workshop, const FormKey& base, const std::array<double, 3>& position);

// Constraint: exterior_ck_filter takes effect only on a cell with an XCLC grid; a null workshop is built for the cell's worldspace.
std::optional<PrecombinePlan> build_precombine_plan(const env::Environment& env,
                                                      const FormKey& cell,
                                                      std::string_view plugin_filename,
                                                      std::size_t min_instances = 2,
                                                      const PrecombineLodTargets& lod_targets = {},
                                                      bool exterior_ck_filter = false,
                                                      const ExteriorWorkshop* workshop = nullptr);

// Constraint: targets arrive from C++ and from a backend request, so one attach sets the plan and every group it pins.
void attach_lod_targets(PrecombinePlan& plan, const PrecombineLodTargets& lod_targets);

// Constraint: a request names a target by model path, so the JSON form is an object of path to two fractions.
PrecombineLodTargets lod_targets_from_json(const nlohmann::json& document);

// Constraint: mesh ids follow group order and each instance pairs its REFR with its group's OC id.
// XCRI reference words are file Form-IDs, so each REFR is encoded against dest's master list; a REFR
// whose owner dest does not declare must throw fo4::FormIdError.
XcriRaw xcri_from_plan(const PrecombinePlan& plan,
                       std::span<const std::uint32_t> oc_ids,
                       const PluginFormIdContext& dest);


// Constraint: the CK groups by shader material, so meshes of one material are emitted together.
struct PrecombineMaterialOrder {
  PrecombinePlan plan;
  // Constraint: parallel to plan.groups, the material each mesh was grouped under.
  std::vector<std::string> materials;
};

// Constraint: one XCRI mesh id per emitted _OC, so a material file contributing many objects is listed once.
XcriRaw xcri_from_group_ids(const PrecombinePlan& plan,
                            std::span<const std::uint32_t> group_ids,
                            const PluginFormIdContext& dest);

// Constraint: a model with no material groups under the empty key, last, and is not dropped.
PrecombineMaterialOrder order_plan_by_material(
    const PrecombinePlan& plan,
    const std::map<std::string, std::string, std::less<>>& material_by_model);

// Invariant: model space, before any reference scale or rotation.
struct ExteriorBoundSphere {
  std::array<double, 3> centre{};
  double radius{0.0};
};

// Constraint: the parent chain leaves out the root node; a NIF that does not parse gives none.
std::vector<ExteriorBoundSphere> model_bound_spheres(std::span<const std::byte> nif_bytes);

// Invariant: block-type tests of the oracle; animated is true when controlled is, and a model that does not parse has none.
struct ExteriorModelTraits {
  bool animated{false};
  bool controlled{false};
  bool constrained{false};
};

struct ExteriorModelFacts {
  std::vector<ExteriorBoundSphere> spheres;
  ExteriorModelTraits traits;
};

// Constraint: one parse gives the spheres of model_bound_spheres and the traits; constrained means a bhkPhysicsSystem with constraints.
ExteriorModelFacts exterior_model_facts(std::span<const std::byte> nif_bytes);

// Invariant: SCOL space, the placed spheres of every part in file order; a part model with no spheres adds none.
std::vector<ExteriorBoundSphere> scol_bound_spheres(
    std::span<const env::ScolPart> parts,
    const std::function<std::vector<ExteriorBoundSphere>(std::string_view model_path)>& model_spheres);

// Invariant: world units; 0 when the cell has no usable LAND.
double cell_land_min_height(const env::Environment& env, const FormKey& cell);

// Invariant: bit x*3+y of dword z for a 2x2x4 grid over a cell; the centre is cell local.
std::array<std::uint32_t, 5> exterior_voxel_bitmap(const std::array<double, 3>& centre, double radius);

// Invariant: CRC of the 20 little-endian bytes, seed 0, shifted right by 2.
std::uint32_t exterior_bitmap_class(const std::array<std::uint32_t, 5>& bitmap);

// Invariant: the merged bound of the spheres placed by the reference, minus origin; none when there are no spheres.
std::optional<ExteriorBoundSphere> precombine_world_bound(const PrecombinePlanInstance& instance,
                                                          std::span<const ExteriorBoundSphere> spheres,
                                                          const std::array<double, 3>& origin);

// Constraint: no spheres means no id; bit 31 is non-occluder and bit 30 is radius under 100.
std::optional<std::uint32_t> precombine_mesh_id(const PrecombinePlanInstance& instance,
                                                std::span<const ExteriorBoundSphere> spheres,
                                                const env::CellGrid& grid,
                                                double land_min_height);

struct PrecombineMeshMember {
  std::string model_path;
  PrecombinePlanInstance instance;
};

// Invariant: the members of one mesh id may come from several models.
struct PrecombineMeshGroup {
  std::uint32_t mesh_id{0};
  std::vector<PrecombineMeshMember> members;
};

struct ExteriorGrouping {
  // Invariant: ascending by mesh id; members ascending by reference local id.
  std::vector<PrecombineMeshGroup> groups;
  // Invariant: references with no bound sphere, so no id.
  std::vector<PrecombineMeshMember> unbounded;
  // Invariant: references whose model is animated or constrained, or whose SCOL part model is animated; never combined.
  std::vector<PrecombineMeshMember> refused;
};

struct ExteriorGroupingSources {
  // Constraint: called once per model path; a null function means no model has bounds.
  std::function<std::vector<ExteriorBoundSphere>(std::string_view model_path)> model_spheres;
  // Constraint: called once per model path and per SCOL part path; a null function means no model is animated or constrained.
  std::function<ExteriorModelTraits(std::string_view model_path)> model_traits;
  double land_min_height{0.0};
};

// Constraint: requires a plan built with exterior_ck_filter and min_instances 1.
ExteriorGrouping group_exterior_instances(const PrecombinePlan& plan, const ExteriorGroupingSources& sources);

// Constraint: one pair per grouped reference with its own mesh id; unbounded references get none. A REFR whose owner dest
// does not declare must throw fo4::FormIdError.
XcriRaw xcri_from_exterior_grouping(const ExteriorGrouping& grouping, const PluginFormIdContext& dest);

}  // namespace fo4::previs

// --- interior_key.hpp ---
namespace fo4::previs {

struct InteriorRoom {
  // Invariant: the file-local form id of the room reference, which is what the mesh id stores.
  std::uint32_t id{0};
  forms::PositionRotation transform{};
  // Invariant: XMBO half extents along the room's own axes.
  std::array<double, 3> extent{};
  // Invariant: the u16 at XRMR offset 2, not RoomBounds::flags; bit 0 marks a room other rooms resolve to.
  std::uint16_t flags{0};
  // Invariant: XLRM links in file order, as file-local ids.
  std::vector<std::uint32_t> links;
};

struct InteriorPortal {
  std::uint32_t id{0};
  forms::PositionRotation transform{};
  // Invariant: XPRM bound x and z, the half width and half height of the portal plane.
  double half_width{0.0};
  double half_height{0.0};
  // Invariant: the two rooms XPOD names, origin then destination.
  std::array<std::uint32_t, 2> rooms{};
};

struct InteriorLayout {
  std::vector<InteriorRoom> rooms;
  std::vector<InteriorPortal> portals;
  // Invariant: the file-local ids of every REFR of the cell that has NAME and DATA; a portal naming an id outside it is cell level.
  std::set<std::uint32_t> refs;
};

enum class InteriorKeyKind { portal, room, spatial_hash };

struct InteriorKey {
  InteriorKeyKind kind{InteriorKeyKind::spatial_hash};
  // Invariant: a portal or room reference id for those kinds; the full hash word, bit 31 set for a non-occluder, for the hash.
  std::uint32_t id{0};
};

// Constraint: reads the cell's REFR children with NAME and DATA; XMBO makes a room, XPOD with XPRM and no XMBO a portal.
InteriorLayout load_interior_layout(const env::Environment& env, const FormKey& cell);

// Invariant: inclusive on every axis, in the room's own frame (the transposed rotation).
bool interior_room_contains(const InteriorRoom& room, const std::array<double, 3>& point);

// Invariant: a literal port of the oracle's portal_hit, including the cosine step of the plane test.
bool interior_portal_hit(const InteriorPortal& portal, const std::array<double, 3>& centre, double radius);

// Invariant: the smallest flagged room of contained, else the smallest contained; contained must not be empty.
std::uint32_t interior_first_room(const InteriorLayout& layout, std::span<const std::uint32_t> contained);

// Invariant: breadth first through XLRM links to the first flagged room; an unresolved start room resolves to itself.
std::uint32_t interior_resolve_room(const InteriorLayout& layout, std::span<const std::uint32_t> contained);

// Invariant: the ids of the rooms whose box holds the point, in layout order.
std::vector<std::uint32_t> interior_rooms_containing(const InteriorLayout& layout, const std::array<double, 3>& point);

// Invariant: floor, clear the low 9 bits, wrap to 32 bits unsigned, narrow to float; CRC seed 0 shifted by 2.
std::uint32_t interior_hash_id(const std::array<double, 3>& centre, bool occludes);

// Invariant: the file-local id the reference's XMBR names, or 0 when it has none.
std::uint32_t interior_named_room(const env::Environment& env, const env::RecordRef& reference);

// Constraint: bits 30 and 31 of a portal or room id are not measured, so the caller must compare the low 30 bits only.
// Invariant: a named_room that is a room of the layout replaces the bound centre search; a reference in no room counts only cell level portals.
InteriorKey interior_key(const InteriorLayout& layout, const ExteriorBoundSphere& bound, bool occludes,
                         std::uint32_t named_room = 0);

}  // namespace fo4::previs
