#include "fo4/hkx/behavior_graph.hpp"
#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/packfile.hpp"
#include "hkx_behavior_graph_fixture.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <vector>

namespace {

using fo4::hkx::HkxGraphModel;
using fo4::hkx::HkxGraphNodeKind;
using fo4::hkx::HkxPackfile;
using fo4::hkx::HkxStatus;
using fo4::hkx::read_behavior_model;
using fo4::hkx::read_packfile;
using fo4::test::hkx::BehaviorFixture;

std::size_t layout_size(const char* class_name) {
  const auto* layout = fo4::hkx::find_layout(class_name);
  EXPECT_NE(layout, nullptr) << class_name;
  return layout ? layout->size : 0u;
}

struct ExtraGraph {
  BehaviorFixture f;
  std::size_t graph{0};
  std::size_t data{0};
  std::size_t clip{0};

  explicit ExtraGraph(bool wire_root = true) {
    graph = f.add("hkbBehaviorGraph");
    f.text(graph + f.member("hkbNode", "name"), "Wave3DGraph");
    data = f.add("hkbBehaviorGraphData");
    const auto strings = f.add("hkbBehaviorGraphStringData");
    f.point(data + f.member("hkbBehaviorGraphData", "stringData"), strings);
    f.point(graph + f.member("hkbBehaviorGraph", "data"), data);
    clip = f.add("hkbClipGenerator");
    f.text(clip + f.member("hkbNode", "name"), "Clip");
    f.set<std::int16_t>(clip + f.member("hkbClipGenerator", "animationBindingIndex"), 7);
    if (wire_root) {
      f.point(graph + f.member("hkbBehaviorGraph", "rootGenerator"), clip);
    }
  }

  HkxGraphModel decode() const {
    const auto bytes = f.bytes();
    HkxPackfile pack;
    HkxGraphModel model;
    EXPECT_EQ(read_packfile(bytes, pack), HkxStatus::Ok);
    EXPECT_EQ(read_behavior_model(pack, model), HkxStatus::Ok);
    return model;
  }
};

}  // namespace

TEST(HkxBehaviorGraphModelExtra, PoseMatchingGeneratorPopulatesBlenderAndPoseMatcherRows) {
  const auto bytes = fo4::test::hkx::generator_graph_packfile();
  HkxPackfile pack;
  HkxGraphModel model;
  ASSERT_EQ(read_packfile(bytes, pack), HkxStatus::Ok);
  ASSERT_EQ(read_behavior_model(pack, model), HkxStatus::Ok);
  ASSERT_EQ(model.blenders.size(), 1U);
  EXPECT_EQ(model.blend_children.size(), 2U);
  ASSERT_EQ(model.pose_matchers.size(), 1U);
  EXPECT_EQ(model.pose_matchers[0].blender, 0U);
  EXPECT_EQ(model.nodes[model.pose_matchers[0].node].kind, HkxGraphNodeKind::PoseMatching);
  EXPECT_EQ(model.clips.size(), 2U);
}

TEST(HkxBehaviorGraphModelExtra, DecodesGraphDataAttributesBoundsAndCharacterProperties) {
  ExtraGraph g;
  const auto attr_arr = g.f.array(g.data + g.f.member("hkbBehaviorGraphData", "attributeDefaults"), 2, 4);
  g.f.set<float>(attr_arr, 1.25f);
  g.f.set<float>(attr_arr + 4, 2.5f);

  const auto bounds_size = layout_size("hkbVariableBounds");
  ASSERT_GT(bounds_size, 0u);
  const auto bounds_arr = g.f.array(g.data + g.f.member("hkbBehaviorGraphData", "variableBounds"), 1, bounds_size);
  g.f.set<std::int32_t>(bounds_arr + g.f.member("hkbVariableBounds", "min"), -10);
  g.f.set<std::int32_t>(bounds_arr + g.f.member("hkbVariableBounds", "max"), 42);

  const auto prop_size = layout_size("hkbVariableInfo");
  ASSERT_GT(prop_size, 0u);
  const auto prop_arr = g.f.array(g.data + g.f.member("hkbBehaviorGraphData", "characterPropertyInfos"), 1, prop_size);
  g.f.set<std::int16_t>(prop_arr + g.f.member("hkbVariableInfo", "role") + g.f.member("hkbRoleAttribute", "role"), 3);
  g.f.set<std::uint16_t>(prop_arr + g.f.member("hkbVariableInfo", "role") + g.f.member("hkbRoleAttribute", "flags"), 5);
  g.f.set<std::int8_t>(prop_arr + g.f.member("hkbVariableInfo", "type"), 4);

  const HkxGraphModel model = g.decode();
  ASSERT_EQ(model.attribute_defaults.size(), 2U);
  EXPECT_FLOAT_EQ(model.attribute_defaults[0], 1.25f);
  EXPECT_FLOAT_EQ(model.attribute_defaults[1], 2.5f);
  ASSERT_EQ(model.variable_bounds.size(), 1U);
  EXPECT_EQ(model.variable_bounds[0].min_int, -10);
  EXPECT_EQ(model.variable_bounds[0].max_int, 42);
  ASSERT_EQ(model.character_properties.size(), 1U);
  EXPECT_EQ(model.character_properties[0].role, 3);
  EXPECT_EQ(model.character_properties[0].role_flags, 5U);
  EXPECT_EQ(model.character_properties[0].type, 4);
}

TEST(HkxBehaviorGraphModelExtra, DecodesSelectorFields) {
  ExtraGraph g(false);
  const auto effect = g.f.add("hkbBlendingTransitionEffect");
  g.f.text(effect + g.f.member("hkbNode", "name"), "SelFx");
  const auto sel = g.f.add("hkbManualSelectorGenerator");
  g.f.text(sel + g.f.member("hkbNode", "name"), "Sel");
  g.f.set<std::int16_t>(sel + g.f.member("hkbManualSelectorGenerator", "selectedGeneratorIndex"), 0);
  g.f.set<std::uint8_t>(sel + g.f.member("hkbManualSelectorGenerator", "selectedIndexCanChangeAfterActivate"), 0);
  g.f.point(sel + g.f.member("hkbManualSelectorGenerator", "generatorChangedTransitionEffect"), effect);
  const auto sel_slots = g.f.array(sel + g.f.member("hkbManualSelectorGenerator", "generators"), 1, 8);
  g.f.point(sel_slots, g.clip);
  g.f.point(g.graph + g.f.member("hkbBehaviorGraph", "rootGenerator"), sel);

  const HkxGraphModel model = g.decode();
  ASSERT_EQ(model.selectors.size(), 1U);
  EXPECT_FALSE(model.selectors[0].has_index_selector);
  EXPECT_FALSE(model.selectors[0].selected_index_can_change_after_activate);
  EXPECT_GE(model.selectors[0].generator_changed_transition_effect, 0);
}

TEST(HkxBehaviorGraphModelExtra, DecodesLayerFieldsAndBoneWeights) {
  ExtraGraph g;
  const auto bw = g.f.add("hkbBoneWeightArray");
  const auto bw_arr = g.f.array(bw + g.f.member("hkbBoneWeightArray", "boneWeights"), 3, 4);
  g.f.set<float>(bw_arr, 0.25f);
  g.f.set<float>(bw_arr + 4, 0.5f);
  g.f.set<float>(bw_arr + 8, 1.0f);

  const auto lg = g.f.add("hkbLayerGenerator");
  g.f.set<std::int16_t>(lg + g.f.member("hkbLayerGenerator", "indexOfSyncMasterChild"), 0);
  g.f.set<std::uint16_t>(lg + g.f.member("hkbLayerGenerator", "flags"), 3);
  const auto layer_list = g.f.array(lg + g.f.member("hkbLayerGenerator", "layers"), 1, 8);
  const auto layer = g.f.add("hkbLayer");
  g.f.point(layer + g.f.member("hkbLayer", "generator"), g.clip);
  g.f.point(layer + g.f.member("hkbLayer", "boneWeights"), bw);
  g.f.set<float>(layer + g.f.member("hkbLayer", "weight"), 0.8f);
  g.f.set<float>(layer + g.f.member("hkbLayer", "fadeInDuration"), 0.15f);
  g.f.set<float>(layer + g.f.member("hkbLayer", "fadeOutDuration"), 0.35f);
  g.f.set<std::int32_t>(layer + g.f.member("hkbLayer", "onEventId"), 11);
  g.f.set<std::int32_t>(layer + g.f.member("hkbLayer", "offEventId"), 12);
  g.f.set<std::uint8_t>(layer + g.f.member("hkbLayer", "onByDefault"), 1);
  g.f.set<std::uint8_t>(layer + g.f.member("hkbLayer", "useMotion"), 0);
  g.f.set<std::uint8_t>(layer + g.f.member("hkbLayer", "forceFullFadeDurations"), 1);
  g.f.point(layer_list, layer);

  const HkxGraphModel model = g.decode();
  ASSERT_EQ(model.layer_generators.size(), 1U);
  EXPECT_EQ(model.layer_generators[0].index_of_sync_master_child, 0);
  EXPECT_EQ(model.layer_generators[0].flags, 3U);
  ASSERT_EQ(model.layers.size(), 1U);
  EXPECT_FLOAT_EQ(model.layers[0].fade_in_duration, 0.15f);
  EXPECT_FLOAT_EQ(model.layers[0].fade_out_duration, 0.35f);
  EXPECT_EQ(model.layers[0].on_event_id, 11);
  EXPECT_EQ(model.layers[0].off_event_id, 12);
  EXPECT_TRUE(model.layers[0].on_by_default);
  EXPECT_FALSE(model.layers[0].use_motion);
  EXPECT_TRUE(model.layers[0].force_full_fade_durations);
  EXPECT_TRUE(model.layers[0].has_bone_weights);
  EXPECT_EQ(model.layers[0].bone_weights, (std::vector<float>{0.25f, 0.5f, 1.0f}));
}

TEST(HkxBehaviorGraphModelExtra, DecodesPoseMatchingFields) {
  ExtraGraph g;
  const auto pose = g.f.add("hkbPoseMatchingGenerator");
  g.f.set<float>(pose + g.f.member("hkbPoseMatchingGenerator", "blendSpeed"), 2.0f);
  g.f.set<float>(pose + g.f.member("hkbPoseMatchingGenerator", "minSpeedToSwitch"), 0.4f);
  g.f.set<std::int32_t>(pose + g.f.member("hkbPoseMatchingGenerator", "startPlayingEventId"), 21);
  g.f.set<std::int32_t>(pose + g.f.member("hkbPoseMatchingGenerator", "startMatchingEventId"), 22);
  g.f.set<std::int16_t>(pose + g.f.member("hkbPoseMatchingGenerator", "rootBoneIndex"), 1);
  g.f.set<std::int16_t>(pose + g.f.member("hkbPoseMatchingGenerator", "pelvisIndex"), 2);
  g.f.set<std::int8_t>(pose + g.f.member("hkbPoseMatchingGenerator", "mode"), 1);

  const HkxGraphModel model = g.decode();
  ASSERT_EQ(model.pose_matchers.size(), 1U);
  EXPECT_FLOAT_EQ(model.pose_matchers[0].blend_speed, 2.0f);
  EXPECT_FLOAT_EQ(model.pose_matchers[0].min_speed_to_switch, 0.4f);
  EXPECT_EQ(model.pose_matchers[0].start_playing_event_id, 21);
  EXPECT_EQ(model.pose_matchers[0].start_matching_event_id, 22);
  EXPECT_EQ(model.pose_matchers[0].root_bone_index, 1);
  EXPECT_EQ(model.pose_matchers[0].pelvis_index, 2);
  EXPECT_EQ(model.pose_matchers[0].mode, 1);
}

TEST(HkxBehaviorGraphModelExtra, DecodesWrapperAndReferenceGenerators) {
  ExtraGraph g;
  const auto tag = g.f.add("BSiStateTaggingGenerator");
  g.f.point(tag + g.f.member("BSiStateTaggingGenerator", "pDefaultGenerator"), g.clip);
  g.f.set<std::int32_t>(tag + g.f.member("BSiStateTaggingGenerator", "iStateToSetAs"), 6);
  g.f.set<std::int32_t>(tag + g.f.member("BSiStateTaggingGenerator", "iPriority"), 9);

  const auto cyc = g.f.add("BSCyclicBlendTransitionGenerator");
  g.f.point(cyc + g.f.member("BSCyclicBlendTransitionGenerator", "pBlenderGenerator"), g.clip);
  g.f.set<std::int32_t>(cyc + g.f.member("BSCyclicBlendTransitionGenerator", "EventToFreezeBlendValue"), 31);
  g.f.set<std::int32_t>(cyc + g.f.member("BSCyclicBlendTransitionGenerator", "EventToCrossBlend"), 32);
  g.f.set<std::int32_t>(cyc + g.f.member("BSCyclicBlendTransitionGenerator", "TransitionOutEvent"), 33);
  g.f.set<std::int32_t>(cyc + g.f.member("BSCyclicBlendTransitionGenerator", "TransitionInEvent"), 34);
  g.f.set<float>(cyc + g.f.member("BSCyclicBlendTransitionGenerator", "fBlendParameter"), 0.6f);
  g.f.set<float>(cyc + g.f.member("BSCyclicBlendTransitionGenerator", "fTransitionDuration"), 0.7f);
  g.f.set<std::int8_t>(cyc + g.f.member("BSCyclicBlendTransitionGenerator", "eBlendCurve"), 2);

  const auto off = g.f.add("BSOffsetAnimationGenerator");
  g.f.point(off + g.f.member("BSOffsetAnimationGenerator", "pDefaultGenerator"), g.clip);
  g.f.set<float>(off + g.f.member("BSOffsetAnimationGenerator", "fOffsetVariable"), 0.3f);
  g.f.set<float>(off + g.f.member("BSOffsetAnimationGenerator", "fOffsetRangeStart"), -1.0f);
  g.f.set<float>(off + g.f.member("BSOffsetAnimationGenerator", "fOffsetRangeEnd"), 2.0f);

  const auto ref = g.f.add("hkbBehaviorReferenceGenerator");
  g.f.text(ref + g.f.member("hkbBehaviorReferenceGenerator", "behaviorName"), "Behaviors\\Sub.hkx");

  const HkxGraphModel model = g.decode();
  ASSERT_EQ(model.state_taggings.size(), 1U);
  EXPECT_EQ(model.state_taggings[0].state_to_set_as, 6);
  EXPECT_EQ(model.state_taggings[0].priority, 9);

  ASSERT_EQ(model.cyclic_blend_transitions.size(), 1U);
  EXPECT_EQ(model.cyclic_blend_transitions[0].event_to_freeze_blend_value, 31);
  EXPECT_EQ(model.cyclic_blend_transitions[0].event_to_cross_blend, 32);
  EXPECT_EQ(model.cyclic_blend_transitions[0].transition_out_event, 33);
  EXPECT_EQ(model.cyclic_blend_transitions[0].transition_in_event, 34);
  EXPECT_FLOAT_EQ(model.cyclic_blend_transitions[0].blend_parameter, 0.6f);
  EXPECT_FLOAT_EQ(model.cyclic_blend_transitions[0].transition_duration, 0.7f);
  EXPECT_EQ(model.cyclic_blend_transitions[0].blend_curve, 2);

  ASSERT_EQ(model.offset_animations.size(), 1U);
  EXPECT_FLOAT_EQ(model.offset_animations[0].offset_variable, 0.3f);
  EXPECT_FLOAT_EQ(model.offset_animations[0].offset_range_start, -1.0f);
  EXPECT_FLOAT_EQ(model.offset_animations[0].offset_range_end, 2.0f);

  ASSERT_EQ(model.behavior_references.size(), 1U);
  EXPECT_EQ(model.behavior_references[0], "Behaviors\\Sub.hkx");
}
