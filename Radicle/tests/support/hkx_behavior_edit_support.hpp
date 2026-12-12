#pragma once

#include "fo4/hkx/behavior_edit.hpp"
#include "fo4/hkx/behavior_graph.hpp"
#include "fo4/hkx/packfile.hpp"
#include "hkx_behavior_graph_fixture.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <limits>
#include <string>
#include <vector>

namespace fo4::test::hkx {

using fo4::hkx::apply_behavior_edits;
using fo4::hkx::HkxBehaviorEdit;
using fo4::hkx::HkxBehaviorEditKind;
using fo4::hkx::HkxGraphModel;
using fo4::hkx::HkxGraphTransition;
using fo4::hkx::HkxPackfile;
using fo4::hkx::HkxStatus;
using fo4::hkx::read_behavior_model;
using fo4::hkx::read_packfile;

inline HkxStatus decode(const std::vector<std::byte>& bytes, HkxGraphModel& model) {
  HkxPackfile packfile;
  const HkxStatus status = read_packfile(bytes, packfile);
  if (status != HkxStatus::Ok) return status;
  return read_behavior_model(packfile, model);
}

inline HkxGraphModel decode_ok(const BehaviorFixtureOptions& options = {}) {
  HkxGraphModel model;
  EXPECT_EQ(decode(behavior_graph_packfile(options), model), HkxStatus::Ok);
  return model;
}

struct EditRun {
  fo4::hkx::HkxBehaviorEditReport report;
  std::vector<std::byte> out;
  HkxGraphModel model;
};

inline EditRun run_edits(const std::vector<std::byte>& bytes, const std::vector<HkxBehaviorEdit>& edits) {
  EditRun run;
  run.report = apply_behavior_edits(bytes, edits, run.out);
  if (run.report.ok) { EXPECT_EQ(decode(run.out, run.model), HkxStatus::Ok); }
  return run;
}

inline HkxGraphTransition row(std::int32_t event, std::int32_t to) {
  HkxGraphTransition transition;
  transition.event_id = event;
  transition.to_state_id = to;
  transition.priority = 4;
  transition.flags = 0x0800;
  return transition;
}

inline HkxBehaviorEdit transition_edit(HkxBehaviorEditKind kind, std::int32_t state, std::size_t index,
                                const HkxGraphTransition& transition = {}) {
  HkxBehaviorEdit edit;
  edit.kind = kind;
  edit.state = state;
  edit.index = index;
  edit.transition = transition;
  return edit;
}

inline HkxBehaviorEdit event_edit(HkxBehaviorEditKind kind, std::size_t index, const std::string& name, std::uint32_t flags = 0) {
  HkxBehaviorEdit edit;
  edit.kind = kind;
  edit.index = index;
  edit.name = name;
  edit.flags = flags;
  return edit;
}

inline constexpr std::uint32_t kBlenderOwner = static_cast<std::uint32_t>(fo4::hkx::HkxGraphOwnerKind::Blender);

inline HkxBehaviorEdit binding_row_edit(HkxBehaviorEditKind kind, std::size_t index, std::int32_t value = 0,
                                 std::uint32_t owner_kind = 0, const std::string& path = "") {
  HkxBehaviorEdit edit;
  edit.kind = kind;
  edit.index = index;
  edit.value = value;
  edit.flags = owner_kind;
  edit.name = path;
  return edit;
}

inline HkxBehaviorEdit child_edit(HkxBehaviorEditKind kind, std::size_t index, std::int32_t node = -1, float real = std::numeric_limits<float>::quiet_NaN(), std::int32_t value = 0) {
  HkxBehaviorEdit edit;
  edit.kind = kind;
  edit.index = index;
  edit.node = node;
  edit.real = real;
  edit.value = value;
  return edit;
}

inline std::int32_t node_named(const HkxGraphModel& model, const std::string& name) {
  for (std::size_t i = 0; i < model.nodes.size(); ++i) {
    if (model.nodes[i].name == name) return static_cast<std::int32_t>(i);
  }
  return -1;
}
}
