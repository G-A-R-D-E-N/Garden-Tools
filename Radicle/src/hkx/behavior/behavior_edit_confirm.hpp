#pragma once

#include "fo4/hkx/behavior_graph.hpp"

#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::hkx::edit_confirm {

inline bool refuse(std::string& refusal, std::string text) {
  refusal = std::move(text);
  return false;
}

inline bool same_owner(const HkxGraphBinding& a, const HkxGraphBinding& b) {
  return a.owner_kind == b.owner_kind && a.owner_index == b.owner_index;
}

// Invariant: the clip an AddClipNode writes and the clip its read-back expects come from this one function.
struct ExpectedClip {
  std::string animation;
  float speed;
  std::int8_t mode;
};

inline ExpectedClip expected_clip(const HkxBehaviorEdit& e) {
  return {e.secondary_name.empty() ? std::string("Animations\\Idle.hkx") : e.secondary_name,
          std::isfinite(e.real) ? e.real : 1.0f, static_cast<std::int8_t>(e.flags <= 3 ? e.flags : 1U)};
}

bool confirm(const HkxGraphModel& before, const HkxGraphModel& after, const HkxBehaviorEdit& e, std::string& refusal);
bool confirm_states(const HkxGraphModel& before, const HkxGraphModel& after, const HkxBehaviorEdit& e, std::string& refusal);
bool confirm_blend_children(const HkxGraphModel& before, const HkxGraphModel& after, const HkxBehaviorEdit& e,
                            std::string& refusal);
bool confirm_subtree(const HkxGraphModel& before, const HkxGraphModel& after, const std::vector<bool>& dead,
                     std::string& refusal);
bool confirm_added_node(const HkxGraphModel& before, const HkxGraphModel& after, const HkxBehaviorEdit& e,
                        std::string_view target_class, std::string& refusal);

}
