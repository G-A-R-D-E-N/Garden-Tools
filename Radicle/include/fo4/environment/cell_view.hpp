#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "fo4/environment/environment.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/plugin/placed_decode.hpp"

namespace fo4::env {

class CellViewError : public std::runtime_error {
public:
  using std::runtime_error::runtime_error;
};

struct CellSummary {
  FormKey key;
  std::string editor_id;
  RecordName name;
  bool interior{false};
  std::optional<CellGrid> grid;
  std::optional<FormKey> worldspace;
  std::size_t winning_plugin{0};
  bool localized{false};
};

struct DecalInfo {
  std::string diffuse;
  std::optional<float> width;
  std::optional<float> height;
};

struct ScolPart {
  std::string model_path;
  std::vector<StaticPlacementView> placements;
};

struct BaseObjectInfo {
  FormKey key;
  Signature signature{};
  std::string editor_id;
  std::string type_name;
  std::string model_path;
  std::optional<DecalInfo> decal;
  std::vector<ScolPart> scol_parts;
  bool editor_marker{false};
};

struct CellReferenceListing {
  FormKey key;
  PlacedReferenceKind kind{PlacedReferenceKind::object};
  std::string record_type;
  std::string editor_id;
  std::optional<FormKey> base;
  std::optional<BaseObjectInfo> base_info;
  PositionRotation transform{};
  float scale{1.0f};
  bool persistent{false};
  bool initially_disabled{false};
  std::optional<Primitive> primitive;
  std::optional<Spline> spline;
  std::vector<FormKey> spline_connections;
  std::optional<FormKey> layer;
  std::size_t winning_plugin{0};
};

struct CellReferences {
  CellSummary cell;
  std::vector<CellReferenceListing> references;
  std::size_t with_model_count{0};
};

std::optional<FormKey> resolve_cell_id(const Environment& env, std::string_view id);
std::optional<FormKey> resolve_worldspace_id(const Environment& env, std::string_view id);
std::vector<FormKey> find_cells_at_grid(const Environment& env,
                                        const FormKey& world,
                                        std::int32_t x,
                                        std::int32_t y);
std::optional<FormKey> find_cell_at_grid(const Environment& env,
                                         const FormKey& world,
                                         std::int32_t x,
                                         std::int32_t y);
std::optional<CellSummary> describe_cell(const Environment& env, const FormKey& cell);

std::string base_type_name(Signature signature);
std::optional<BaseObjectInfo> describe_base_object(const Environment& env, const FormKey& key);

CellReferences list_cell_references(const Environment& env, const FormKey& cell);

struct CellSearchQuery {
  std::string text;
  std::vector<std::string> tokens;
  std::optional<std::pair<std::int32_t, std::int32_t>> grid;
  std::optional<std::uint32_t> form_id;
};

struct CellSearchFields {
  std::string_view editor_id;
  std::string_view name;
  std::string_view form_key;
  std::uint32_t local_form_id{0};
  std::optional<std::pair<std::int32_t, std::int32_t>> grid;
  std::span<const std::string_view> context;
};

enum class CellSearchRank : std::uint8_t {
  exact = 0,
  editor_id_prefix = 1,
  name_prefix = 2,
  word_starts = 3,
  title_contains = 4,
  any_field = 5,
};

CellSearchQuery parse_cell_search(std::string_view text);

std::optional<CellSearchRank> rank_cell_search(const CellSearchQuery& query,
                                               const CellSearchFields& fields);

}  // namespace fo4::env

namespace fo4::env {

struct IdleNode {
  FormKey form_key;
  Signature signature{};
  std::string editor_id;
  FormKey parent;
  FormKey previous;
  std::string behavior_graph;
  std::string animation_event;
  std::string animation_file;
  std::uint8_t loop_min{0};
  std::uint8_t loop_max{0};
  std::uint8_t flags{0};
  std::uint8_t group_section{0};
  std::uint16_t replay_delay{0};
  std::size_t conditions{0};
  std::size_t plugin{0};
  bool malformed{false};
};

// Constraint: winning IDLE records in load order, then the winning AACT records an IDLE names as its parent; deleted winners are left out.
// Constraint: an IDLE whose ANAM or DATA has the wrong size, or that could not be decoded, keeps its key and editor ID and is marked malformed.
std::vector<IdleNode> idle_nodes(const Environment& env);

// Constraint: indexes of the IDLE nodes under parent (an empty key lists the roots) in sibling order.
// Constraint: a child whose Previous is not one of its siblings starts a run, each run follows the Previous links forward, and children a cycle hides come last in node order.
std::vector<std::size_t> idle_children(const std::vector<IdleNode>& nodes, const FormKey& parent);

struct IdleLinkChange {
  FormKey idle;
  FormKey parent;
  FormKey previous;
};

enum class IdleMoveStatus { planned, unchanged, idle_missing, parent_missing, previous_not_sibling, would_cycle };

struct IdleMovePlan {
  IdleMoveStatus status{IdleMoveStatus::idle_missing};
  std::vector<IdleLinkChange> changes;
};

// Requires: new_previous is empty (first child) or a sibling under new_parent other than the idle itself.
// Constraint: only the idle, the sibling that followed it and the sibling that will follow it change; the moved idle is listed first.
IdleMovePlan plan_idle_move(const std::vector<IdleNode>& nodes, const FormKey& idle, const FormKey& new_parent,
                            const FormKey& new_previous);

}  // namespace fo4::env
