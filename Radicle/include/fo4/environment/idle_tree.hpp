#pragma once

#include "fo4/environment/environment.hpp"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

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
