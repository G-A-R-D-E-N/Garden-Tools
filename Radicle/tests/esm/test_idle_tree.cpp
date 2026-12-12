#include "fo4/environment/idle_tree.hpp"
#include "env_node_fixture.hpp"
#include "fo4/plugin_core/reader.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace {

using fo4::test::envnode::bytes_of;
using fo4::test::envnode::make_plugin;
using fo4::test::envnode::rec;
using fo4::test::envnode::Sub;
using fo4::test::envnode::top;
using fo4::test::envnode::zstring;

std::vector<std::byte> idle_data(std::uint8_t loop_min, std::uint8_t loop_max, std::uint8_t flags, std::uint16_t delay) {
  return {std::byte{loop_min}, std::byte{loop_max}, std::byte{flags}, std::byte{0},
          std::byte{static_cast<std::uint8_t>(delay & 0xFF)}, std::byte{static_cast<std::uint8_t>(delay >> 8)}};
}

fo4::test::envnode::Node idle(std::uint32_t id, std::string editor_id, std::uint32_t parent, std::uint32_t previous,
                              std::vector<Sub> extra = {}) {
  std::vector<Sub> subs{{"EDID", zstring(editor_id)}};
  for (auto& sub : extra) subs.push_back(std::move(sub));
  subs.push_back({"ANAM", bytes_of({parent, previous})});
  subs.push_back({"DATA", idle_data(1, 2, 0, 0)});
  return rec("IDLE", id, std::move(subs));
}

fo4::env::Environment environment(std::vector<fo4::test::envnode::Node> idles) {
  const auto bytes = make_plugin({}, {top("AACT", {rec("AACT", 0x800, {{"EDID", zstring("ActionIdle")}})}),
                                      top("IDLE", std::move(idles))});
  std::vector<fo4::Plugin> plugins;
  plugins.push_back(fo4::read_plugin(bytes, "Test.esm"));
  return fo4::env::Environment::from_plugins(std::move(plugins));
}

std::vector<fo4::test::envnode::Node> tree() {
  return {idle(0x803, "IdleC", 0x800, 0x802),
          idle(0x801, "IdleA", 0x800, 0,
               {{"CTDA", std::vector<std::byte>(32)},
                {"DNAM", zstring("Actors\\Character\\Behaviors\\RaiderRootBehavior.hkx")},
                {"ENAM", zstring("idleChairSitting")},
                {"GNAM", zstring("Anim\\Sit.hkx")}}),
          idle(0x802, "IdleB", 0x800, 0x801),
          idle(0x804, "IdleD", 0x803, 0)};
}

fo4::FormKey key(std::uint32_t id) {
  static const char* hex = "0123456789ABCDEF";
  std::string text;
  for (int shift = 20; shift >= 0; shift -= 4) text.push_back(hex[(id >> shift) & 0xF]);
  return fo4::FormKey::parse(text + ":Test.esm");
}

std::vector<std::string> names(const std::vector<fo4::env::IdleNode>& nodes, const std::vector<std::size_t>& order) {
  std::vector<std::string> out;
  for (const auto index : order) out.push_back(nodes[index].editor_id);
  return out;
}

const fo4::env::IdleNode& by_name(const std::vector<fo4::env::IdleNode>& nodes, const std::string& name) {
  for (const auto& node : nodes) {
    if (node.editor_id == name) return node;
  }
  throw std::runtime_error("no node " + name);
}

std::vector<std::string> change_names(const std::vector<fo4::env::IdleNode>& nodes, const fo4::env::IdleMovePlan& plan) {
  std::vector<std::string> out;
  for (const auto& change : plan.changes) {
    for (const auto& node : nodes) {
      if (node.form_key == change.idle) out.push_back(node.editor_id);
    }
  }
  return out;
}

}  // namespace

TEST(IdleTree, DecodesIdlesAndOrdersSiblingsByPreviousLinks) {
  // Detects: the tree listing idles in file order instead of the CK's Previous-sibling order, or losing the IDLE fields.
  const auto env = environment(tree());
  const auto nodes = fo4::env::idle_nodes(env);
  ASSERT_EQ(nodes.size(), 5u);
  const auto a = by_name(nodes, "IdleA");
  EXPECT_EQ(a.behavior_graph, "Actors\\Character\\Behaviors\\RaiderRootBehavior.hkx");
  EXPECT_EQ(a.animation_event, "idleChairSitting");
  EXPECT_EQ(a.animation_file, "Anim\\Sit.hkx");
  EXPECT_EQ(a.conditions, 1u);
  EXPECT_EQ(a.loop_min, 1);
  EXPECT_EQ(a.loop_max, 2);
  EXPECT_EQ(a.parent, key(0x800));
  EXPECT_FALSE(a.malformed);
  EXPECT_EQ(nodes.back().editor_id, "ActionIdle");
  EXPECT_EQ(nodes.back().signature, fo4::Signature::from_string("AACT"));

  EXPECT_EQ(names(nodes, fo4::env::idle_children(nodes, key(0x800))), (std::vector<std::string>{"IdleA", "IdleB", "IdleC"}));
  EXPECT_EQ(names(nodes, fo4::env::idle_children(nodes, key(0x803))), (std::vector<std::string>{"IdleD"}));
  EXPECT_TRUE(fo4::env::idle_children(nodes, fo4::FormKey{}).empty());
}

TEST(IdleTree, KeepsCycledSiblingsAndMarksMalformedIdles) {
  // Detects: a Previous cycle dropping idles from the tree, or a short ANAM being read past its end.
  auto idles = std::vector<fo4::test::envnode::Node>{idle(0x801, "IdleA", 0x800, 0x802), idle(0x802, "IdleB", 0x800, 0x801),
                                                     rec("IDLE", 0x805, {{"EDID", zstring("Broken")}, {"ANAM", bytes_of({0x800})}})};
  const auto env = environment(std::move(idles));
  const auto nodes = fo4::env::idle_nodes(env);
  EXPECT_EQ(names(nodes, fo4::env::idle_children(nodes, key(0x800))), (std::vector<std::string>{"IdleA", "IdleB"}));
  EXPECT_TRUE(by_name(nodes, "Broken").malformed);
  EXPECT_TRUE(by_name(nodes, "Broken").parent == fo4::FormKey{});
}

TEST(IdleTree, PlansMovesThatRelinkOnlyTheNeighbours) {
  // Detects: a move that leaves the old or new next sibling pointing at the wrong idle, which reorders the CK tree.
  const auto env = environment(tree());
  const auto nodes = fo4::env::idle_nodes(env);

  const auto first = fo4::env::plan_idle_move(nodes, key(0x803), key(0x800), fo4::FormKey{});
  ASSERT_EQ(first.status, fo4::env::IdleMoveStatus::planned);
  EXPECT_EQ(change_names(nodes, first), (std::vector<std::string>{"IdleC", "IdleA"}));
  EXPECT_TRUE(first.changes[0].previous == fo4::FormKey{});
  EXPECT_EQ(first.changes[1].previous, key(0x803));

  const auto under = fo4::env::plan_idle_move(nodes, key(0x801), key(0x803), key(0x804));
  ASSERT_EQ(under.status, fo4::env::IdleMoveStatus::planned);
  EXPECT_EQ(change_names(nodes, under), (std::vector<std::string>{"IdleA", "IdleB"}));
  EXPECT_EQ(under.changes[0].parent, key(0x803));
  EXPECT_EQ(under.changes[0].previous, key(0x804));
  EXPECT_TRUE(under.changes[1].previous == fo4::FormKey{});
  EXPECT_EQ(under.changes[1].parent, key(0x800));

  const auto down = fo4::env::plan_idle_move(nodes, key(0x801), key(0x800), key(0x802));
  ASSERT_EQ(down.status, fo4::env::IdleMoveStatus::planned);
  EXPECT_EQ(change_names(nodes, down), (std::vector<std::string>{"IdleA", "IdleB", "IdleC"}));
  EXPECT_EQ(down.changes[0].previous, key(0x802));

  EXPECT_EQ(fo4::env::plan_idle_move(nodes, key(0x802), key(0x800), key(0x801)).status,
            fo4::env::IdleMoveStatus::unchanged);
  EXPECT_EQ(fo4::env::plan_idle_move(nodes, key(0x803), key(0x804), fo4::FormKey{}).status,
            fo4::env::IdleMoveStatus::would_cycle);
  EXPECT_EQ(fo4::env::plan_idle_move(nodes, key(0x801), key(0x800), key(0x804)).status,
            fo4::env::IdleMoveStatus::previous_not_sibling);
  EXPECT_EQ(fo4::env::plan_idle_move(nodes, key(0x801), key(0x800), key(0x801)).status,
            fo4::env::IdleMoveStatus::previous_not_sibling);
  EXPECT_EQ(fo4::env::plan_idle_move(nodes, key(0x801), key(0x899), fo4::FormKey{}).status,
            fo4::env::IdleMoveStatus::parent_missing);
  EXPECT_EQ(fo4::env::plan_idle_move(nodes, key(0x800), fo4::FormKey{}, fo4::FormKey{}).status,
            fo4::env::IdleMoveStatus::idle_missing);
}
