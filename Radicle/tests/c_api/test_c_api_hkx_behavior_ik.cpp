#include "c_api_test_common.hpp"
#include "fo4/c_api_hkx.h"
#include "fo4/c_api_hkx_behavior.h"
#include "fo4/hkx/behavior_graph.hpp"
#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/packfile.hpp"
#include "fo4/hkx/skeleton.hpp"
#include "hkx_behavior_graph_fixture.hpp"
#include "hkx_test_fixture.hpp"
#include <nlohmann/json.hpp>

namespace part_test_c_api_hkx_behavior {
using namespace fo4::test::hkx;

namespace {

struct HkxDeleter {
  void operator()(radicle_hkx* hkx) const { radicle_hkx_destroy(hkx); }
};
using HkxHandle = std::unique_ptr<radicle_hkx, HkxDeleter>;

HkxHandle open(const std::vector<std::byte>& bytes) {
  radicle_hkx* raw = nullptr;
  EXPECT_EQ(radicle_hkx_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &raw), RADICLE_STATUS_OK);
  return HkxHandle(raw);
}

std::string take_text(uint8_t* bytes, size_t size) {
  if (!bytes) return {};
  std::string text(reinterpret_cast<const char*>(bytes), size);
  radicle_free_bytes(bytes);
  return text;
}

using TextGetter = radicle_status (*)(const radicle_hkx*, size_t, uint8_t**, size_t*);

std::string text_of(const radicle_hkx* hkx, TextGetter getter, size_t index) {
  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(getter(hkx, index, &bytes, &size), RADICLE_STATUS_OK);
  return take_text(bytes, size);
}

std::int16_t role_attribute_value(const char* member, std::string_view name) {
  const auto* layout = fo4::hkx::find_layout("hkbRoleAttribute");
  for (const auto& row : layout->members) {
    if (row.name != member || row.enumeration == nullptr) continue;
    EXPECT_EQ(row.type, std::string_view(member == std::string_view("role") ? "enum of int16" : "flags of int16"));
    for (const auto& value : row.enumeration->values) {
      if (value.name == name) return static_cast<std::int16_t>(value.value);
    }
  }
  ADD_FAILURE() << "hkbRoleAttribute." << member << " has no " << name;
  return -1;
}

}  // namespace

TEST(CApiHkxBehavior, SummaryCountsEveryTable) {
  const auto hkx = open(behavior_graph_packfile());
  radicle_hkx_behavior_summary summary{};
  ASSERT_EQ(radicle_hkx_behavior_read_summary(hkx.get(), &summary), RADICLE_STATUS_OK);
  EXPECT_EQ(summary.event_count, 3U);
  EXPECT_EQ(summary.variable_count, 3U);
  EXPECT_EQ(summary.state_machine_count, 1U);
  EXPECT_EQ(summary.state_count, 2U);
  EXPECT_EQ(summary.transition_count, 2U);
  EXPECT_EQ(summary.blender_count, 3U);
  EXPECT_EQ(summary.blend_child_count, 7U);
  EXPECT_EQ(summary.clip_count, 3U);
  EXPECT_EQ(summary.binding_count, 2U);
  EXPECT_GE(summary.root_node, 0);

  uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_hkx_behavior_graph_name(hkx.get(), &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "TestGraph");
}

TEST(CApiHkxBehavior, EventsAndVariablesCarryNamesAndValues) {
  const auto hkx = open(behavior_graph_packfile());
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_event_name, 1), "Stop");
  radicle_hkx_behavior_event_info event{};
  ASSERT_EQ(radicle_hkx_behavior_event_read_info(hkx.get(), 2, &event), RADICLE_STATUS_OK);
  EXPECT_EQ(event.flags, 0x102U);

  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_variable_name, 2), "vLook");
  radicle_hkx_behavior_variable_info variable{};
  ASSERT_EQ(radicle_hkx_behavior_variable_read_info(hkx.get(), 2, &variable), RADICLE_STATUS_OK);
  EXPECT_EQ(variable.type, 6);
  EXPECT_EQ(variable.has_vector, 1);
  EXPECT_FLOAT_EQ(variable.vector[1], 2.0f);
  ASSERT_EQ(radicle_hkx_behavior_variable_read_info(hkx.get(), 1, &variable), RADICLE_STATUS_OK);
  EXPECT_EQ(variable.type, 4);
  EXPECT_FLOAT_EQ(variable.real_value, 2.5f);
  EXPECT_EQ(variable.has_vector, 0);
}

TEST(CApiHkxBehavior, StatesTransitionsAndConditionsAreReadable) {
  const auto hkx = open(behavior_graph_packfile());
  radicle_hkx_behavior_state_machine_info machine{};
  ASSERT_EQ(radicle_hkx_behavior_state_machine_read_info(hkx.get(), 0, &machine), RADICLE_STATUS_OK);
  EXPECT_EQ(machine.start_state_id, 7);
  EXPECT_EQ(machine.state_count, 2U);
  EXPECT_EQ(machine.wildcard_count, 1U);
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_node_name, machine.node), "Root");
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_node_class, machine.node), "hkbStateMachine");

  radicle_hkx_behavior_state_info state{};
  ASSERT_EQ(radicle_hkx_behavior_state_read_info(hkx.get(), 1, &state), RADICLE_STATUS_OK);
  EXPECT_EQ(state.state_id, 9);
  EXPECT_EQ(state.enable, 1);
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_state_name, 1), "Mix");

  radicle_hkx_behavior_transition_info transition{};
  ASSERT_EQ(radicle_hkx_behavior_transition_read_info(hkx.get(), 0, &transition), RADICLE_STATUS_OK);
  EXPECT_EQ(transition.event_id, 1);
  EXPECT_EQ(transition.to_state_id, 9);
  EXPECT_EQ(transition.condition_kind, 2);
  EXPECT_EQ(transition.trigger_enter_event_id, 1);
  EXPECT_FLOAT_EQ(transition.trigger_enter_time, 0.25f);
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_transition_condition, 0), "x > 1");
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_transition_condition_class, 0), "hkbStringCondition");
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_node_name, static_cast<size_t>(transition.effect_node)), "fade");

  size_t effects = 0;
  ASSERT_EQ(radicle_hkx_behavior_effect_count(hkx.get(), &effects), RADICLE_STATUS_OK);
  ASSERT_EQ(effects, 1U);
  radicle_hkx_behavior_effect_info effect{};
  ASSERT_EQ(radicle_hkx_behavior_effect_read_info(hkx.get(), 0, &effect), RADICLE_STATUS_OK);
  EXPECT_EQ(effect.node, static_cast<size_t>(transition.effect_node));
  EXPECT_FLOAT_EQ(effect.duration, 0.5f);
  EXPECT_FLOAT_EQ(effect.start_fraction, 0.25f);
  EXPECT_EQ(effect.flags, 6U);
  EXPECT_EQ(effect.end_mode, 2);
  EXPECT_EQ(effect.blend_curve, 3);
  EXPECT_EQ(radicle_hkx_behavior_effect_read_info(hkx.get(), 1, &effect), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_effect_read_info(hkx.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_effect_count(hkx.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  ASSERT_EQ(radicle_hkx_behavior_transition_read_info(hkx.get(), 1, &transition), RADICLE_STATUS_OK);
  EXPECT_EQ(transition.state, -1);
  EXPECT_EQ(transition.condition_kind, 1);
}

TEST(CApiHkxBehavior, StateNotifyEventsAndTheirPayloadsAreReadable) {
  BehaviorFixtureOptions options;
  options.notify_events = true;
  const auto hkx = open(behavior_graph_packfile(options));
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_behavior_notify_count(hkx.get(), &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 3U);
  radicle_hkx_behavior_notify_info info{};
  ASSERT_EQ(radicle_hkx_behavior_notify_read_info(hkx.get(), 0, &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.state, 0U);
  EXPECT_EQ(info.exit, 0);
  EXPECT_EQ(info.event_id, 2);
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_notify_payload, 0), "LoopSound");
  ASSERT_EQ(radicle_hkx_behavior_notify_read_info(hkx.get(), 2, &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.state, 1U);
  EXPECT_EQ(info.exit, 1);
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_notify_payload, 2), "");
  EXPECT_EQ(radicle_hkx_behavior_notify_read_info(hkx.get(), 3, &info), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_notify_read_info(hkx.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_notify_count(hkx.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiHkxBehavior, BlendersClipsAndBindingsAreReadable) {
  const auto hkx = open(behavior_graph_packfile());
  radicle_hkx_behavior_blender_info blender{};
  ASSERT_EQ(radicle_hkx_behavior_blender_read_info(hkx.get(), 1, &blender), RADICLE_STATUS_OK);
  EXPECT_EQ(blender.parametric, 1);
  EXPECT_EQ(blender.resolved, 1);
  ASSERT_EQ(blender.child_count, 3U);
  radicle_hkx_behavior_blend_child_info child{};
  ASSERT_EQ(radicle_hkx_behavior_blend_child_read_info(hkx.get(), blender.first_child + 2, &child), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(child.weight, 50.0f);
  EXPECT_FLOAT_EQ(child.contribution, 0.5f);

  ASSERT_EQ(radicle_hkx_behavior_blender_read_info(hkx.get(), 2, &blender), RADICLE_STATUS_OK);
  EXPECT_EQ(blender.resolved, 0);
  EXPECT_EQ(blender.blend_parameter_variable, 1);

  radicle_hkx_behavior_clip_info clip{};
  ASSERT_EQ(radicle_hkx_behavior_clip_read_info(hkx.get(), 0, &clip), RADICLE_STATUS_OK);
  EXPECT_EQ(clip.mode, 1);
  EXPECT_FLOAT_EQ(clip.playback_speed, 1.5f);
  ASSERT_EQ(clip.trigger_count, 1U);
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_clip_animation, 0), "Animations\\A.hkt");
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_clip_bundle, 0), "");
  radicle_hkx_behavior_clip_trigger_info trigger{};
  ASSERT_EQ(radicle_hkx_behavior_clip_trigger_read_info(hkx.get(), 0, 0, &trigger), RADICLE_STATUS_OK);
  EXPECT_EQ(trigger.event_id, 2);
  EXPECT_EQ(trigger.acyclic, 1);

  radicle_hkx_behavior_binding_info binding{};
  ASSERT_EQ(radicle_hkx_behavior_binding_read_info(hkx.get(), 1, &binding), RADICLE_STATUS_OK);
  EXPECT_EQ(binding.owner_kind, 3);
  EXPECT_EQ(binding.variable_index, 1);
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_binding_member_path, 1), "blendParameter");
}

TEST(CApiHkxBehavior, ClipTriggerPayloadTextIsReadable) {
  BehaviorFixtureOptions options;
  options.trigger_payload = "FootLeft";
  const auto hkx = open(behavior_graph_packfile(options));
  uint8_t* bytes = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_hkx_behavior_clip_trigger_payload(hkx.get(), 0, 0, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "FootLeft");

  const auto plain = open(behavior_graph_packfile());
  bytes = nullptr;
  ASSERT_EQ(radicle_hkx_behavior_clip_trigger_payload(plain.get(), 0, 0, &bytes, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(bytes, size), "");

  EXPECT_EQ(radicle_hkx_behavior_clip_trigger_payload(hkx.get(), 0, 1, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_clip_trigger_payload(hkx.get(), 9, 0, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_clip_trigger_payload(hkx.get(), 0, 0, nullptr, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiHkxBehavior, ModifierLinksFollowListsAndWrappersThroughACycle) {
  const auto hkx = open(modifier_graph_packfile());
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_behavior_modifier_count(hkx.get(), &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 6U);
  const char* names[] = {"List", "Timer", "Expr", "Driven", "Gate", "Seq"};
  for (size_t i = 0; i < count; ++i) {
    EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_modifier_name, i), names[i]);
  }
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_modifier_class, 1), "hkbTimerModifier");
  radicle_hkx_behavior_modifier_info info{};
  ASSERT_EQ(radicle_hkx_behavior_modifier_read_info(hkx.get(), 1, &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.decoded, 1);
  EXPECT_EQ(info.enable, 1);
  EXPECT_EQ(radicle_hkx_behavior_modifier_read_info(hkx.get(), 6, &info), RADICLE_STATUS_INVALID_ARGUMENT);

  ASSERT_EQ(radicle_hkx_behavior_modifier_link_count(hkx.get(), &count), RADICLE_STATUS_OK);
  std::vector<std::string> links;
  for (size_t i = 0; i < count; ++i) {
    radicle_hkx_behavior_modifier_link_info link{};
    ASSERT_EQ(radicle_hkx_behavior_modifier_link_read_info(hkx.get(), i, &link), RADICLE_STATUS_OK);
    links.push_back(std::to_string(link.owner_kind) + ":" + std::to_string(link.owner_index) + " " +
                    text_of(hkx.get(), radicle_hkx_behavior_modifier_link_member, i) + " " +
                    std::to_string(link.slot) + " " + std::to_string(link.modifier));
  }
  EXPECT_EQ(links, (std::vector<std::string>{"1:0 modifier 0 0", "2:0 modifiers 0 1", "2:0 modifiers 1 2",
                                             "2:0 modifiers 2 3", "2:0 modifiers 3 4", "2:0 modifiers 4 5",
                                             "2:3 modifier 0 1", "2:4 modifier 0 0"}));
}

TEST(CApiHkxBehavior, ModifierTextLongerThanAClassNameIsKept) {
  const std::string name(300, 'n');
  const auto hkx = open(modifier_graph_packfile(0, name));
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_modifier_name, 1), name);
}

TEST(CApiHkxBehavior, ModifierListsSharingOneNullFilledArrayAreAParseError) {
  const auto count_modifiers = [](std::size_t owners) {
    BehaviorFixture f;
    const auto graph = f.add("hkbBehaviorGraph");
    const auto field = f.member("hkbModifierList", "modifiers");
    const auto first = f.add("hkbModifierList");
    f.point(graph + f.member("hkbBehaviorGraph", "rootGenerator"), first);
    const auto array = f.array(first + field, 1000, 8);
    for (std::size_t i = 1; i < owners; ++i) f.share_array(f.add("hkbModifierList") + field, array, 1000);
    const auto hkx = open(f.bytes());
    size_t count = 0;
    return radicle_hkx_behavior_modifier_count(hkx.get(), &count);
  };
  EXPECT_EQ(count_modifiers(1), RADICLE_STATUS_OK);
  EXPECT_EQ(count_modifiers(64), RADICLE_STATUS_PARSE_ERROR);
}

TEST(CApiHkxBehavior, ModifierFieldsNameTheirEventsVariablesAndNodes) {
  const auto hkx = open(modifier_graph_packfile());
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_behavior_modifier_field_count(hkx.get(), &count), RADICLE_STATUS_OK);
  std::vector<std::string> rows;
  for (size_t i = 0; i < count; ++i) {
    radicle_hkx_behavior_modifier_field_info field{};
    ASSERT_EQ(radicle_hkx_behavior_modifier_field_read_info(hkx.get(), i, &field), RADICLE_STATUS_OK);
    std::string value = std::to_string(field.integer);
    if (field.kind == 2) value = std::to_string(field.real[0]);
    rows.push_back(std::to_string(field.modifier) + " " +
                   text_of(hkx.get(), radicle_hkx_behavior_modifier_field_path, i) + " " + std::to_string(field.kind) +
                   " " + value + " " + text_of(hkx.get(), radicle_hkx_behavior_modifier_field_text, i));
  }
  EXPECT_EQ(rows, (std::vector<std::string>{
                      "1 alarmTimeSeconds 2 2.500000 ",
                      "1 alarmEvent 5 1 ping",
                      "2 expressions.expressionsData[0].expression 4 0 fSpeed > 1",
                      "2 expressions.expressionsData[0].assignmentVariableIndex 6 4 ",
                      "2 expressions.expressionsData[0].assignmentEventIndex 5 2 ",
                      "2 expressions.expressionsData[0].eventMode 1 2 EVENT_MODE_SEND_ON_FALSE_TO_TRUE",
                      "3 activateEventId 5 3 ",
                      "3 deactivateEventId 5 -1 ",
                      "3 activeByDefault 0 0 ",
                      "4 applyModifierDuringTransition 0 0 ",
                      "4 stateIds[0] 1 7 ",
                      "4 stateIds[1] 1 9 ",
                      "4 isActive 0 0 ",
                      "4 stateMachine 7 1 ",
                      "5 enableEventId 5 0 ",
                      "5 disableEventId 5 -1 ",
                      "5 realVariableSequencedData[0].samples[0].time 2 0.000000 ",
                      "5 realVariableSequencedData[0].samples[0].value 2 4.000000 ",
                      "5 realVariableSequencedData[0].variableIndex 6 5 ",
                  }));

  ASSERT_EQ(radicle_hkx_behavior_modifier_binding_count(hkx.get(), &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 1U);
  radicle_hkx_behavior_modifier_binding_info binding{};
  ASSERT_EQ(radicle_hkx_behavior_modifier_binding_read_info(hkx.get(), 0, &binding), RADICLE_STATUS_OK);
  EXPECT_EQ(binding.modifier, 1U);
  EXPECT_EQ(binding.variable_index, 6);
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_modifier_binding_member_path, 0), "alarmTimeSeconds");
}

TEST(CApiHkxBehavior, AModifierOfAnUnknownSignatureIsListedWithoutItsContents) {
  const auto hkx = open(modifier_graph_packfile(1));
  radicle_hkx_behavior_modifier_info info{};
  ASSERT_EQ(radicle_hkx_behavior_modifier_read_info(hkx.get(), 1, &info), RADICLE_STATUS_OK);
  EXPECT_EQ(info.decoded, 0);
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_modifier_class, 1), "hkbTimerModifier");
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_behavior_modifier_binding_count(hkx.get(), &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0U);
  ASSERT_EQ(radicle_hkx_behavior_modifier_field_count(hkx.get(), &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 17U);
}

TEST(CApiHkxBehavior, EveryTransitionEffectClassReportsItsModes) {
  const auto hkx = open(modifier_graph_packfile());
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_behavior_effect_mode_count(hkx.get(), &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 1U);
  radicle_hkx_behavior_effect_mode_info mode{};
  ASSERT_EQ(radicle_hkx_behavior_effect_mode_read_info(hkx.get(), 0, &mode), RADICLE_STATUS_OK);
  EXPECT_EQ(mode.node, 2U);
  EXPECT_EQ(mode.self_transition_mode, 2);
  EXPECT_EQ(mode.event_mode, 3);
  EXPECT_EQ(radicle_hkx_behavior_effect_mode_read_info(hkx.get(), 1, &mode), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_effect_mode_count(hkx.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_hkx_behavior_effect_count(hkx.get(), &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0U);
}

TEST(CApiHkxBehavior, OutOfRangeIndexesAndMissingArgumentsAreInvalidArguments) {
  const auto hkx = open(behavior_graph_packfile());
  radicle_hkx_behavior_event_info event{};
  EXPECT_EQ(radicle_hkx_behavior_event_read_info(hkx.get(), 3, &event), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_event_read_info(hkx.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_event_read_info(nullptr, 0, &event), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_read_summary(hkx.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_hkx_behavior_event_name(hkx.get(), 99, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_event_name(hkx.get(), 0, nullptr, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_hkx_behavior_clip_trigger_info trigger{};
  EXPECT_EQ(radicle_hkx_behavior_clip_trigger_read_info(hkx.get(), 0, 1, &trigger), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_clip_trigger_read_info(hkx.get(), 9, 0, &trigger), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiHkxBehavior, AFileWithoutAGraphIsNotFoundAndAForeignGraphIsAParseError) {
  const auto* layout = fo4::hkx::find_layout("hkbClipGenerator");
  const auto without = open(single_object_packfile("hkbClipGenerator", layout->signature,
                                                   std::vector<std::byte>(layout->size, std::byte{0}), {}));
  radicle_hkx_behavior_summary summary{};
  EXPECT_EQ(radicle_hkx_behavior_read_summary(without.get(), &summary), RADICLE_STATUS_NOT_FOUND);
  size_t modifiers = 0;
  EXPECT_EQ(radicle_hkx_behavior_modifier_count(without.get(), &modifiers), RADICLE_STATUS_NOT_FOUND);

  BehaviorFixtureOptions options;
  options.machine_signature = 1234U;
  const auto foreign = open(behavior_graph_packfile(options));
  EXPECT_EQ(radicle_hkx_behavior_read_summary(foreign.get(), &summary), RADICLE_STATUS_PARSE_ERROR);
}

TEST(CApiHkxBehavior, GeneratorKindsAndEdgesAreReadable) {
  const auto hkx = open(generator_graph_packfile());
  size_t count = 0;
  ASSERT_EQ(radicle_hkx_behavior_edge_count(hkx.get(), &count), RADICLE_STATUS_OK);
  ASSERT_EQ(count, 15U);

  radicle_hkx_behavior_node_info node{};
  ASSERT_EQ(radicle_hkx_behavior_node_read_info(hkx.get(), 4, &node), RADICLE_STATUS_OK);
  EXPECT_EQ(node.kind, 5);
  EXPECT_EQ(node.kind_index, 0U);
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_node_class, 4), "hkbLayerGenerator");
  ASSERT_EQ(radicle_hkx_behavior_node_read_info(hkx.get(), 6, &node), RADICLE_STATUS_OK);
  EXPECT_EQ(node.kind, 12);

  radicle_hkx_behavior_edge_info edge{};
  ASSERT_EQ(radicle_hkx_behavior_edge_read_info(hkx.get(), 4, &edge), RADICLE_STATUS_OK);
  EXPECT_EQ(edge.parent, 4U);
  EXPECT_EQ(edge.child, 1);
  EXPECT_EQ(edge.role, 4);
  EXPECT_EQ(edge.slot, 1);
  EXPECT_FLOAT_EQ(edge.weight, 0.75f);
  EXPECT_EQ(edge.has_bone_weights, 1);
  ASSERT_EQ(radicle_hkx_behavior_edge_read_info(hkx.get(), 10, &edge), RADICLE_STATUS_OK);
  EXPECT_EQ(edge.role, 2);
  EXPECT_EQ(edge.child, 1);

  EXPECT_EQ(radicle_hkx_behavior_edge_read_info(hkx.get(), 15, &edge), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_edge_read_info(hkx.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_edge_count(hkx.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_edge_count(nullptr, &count), RADICLE_STATUS_INVALID_ARGUMENT);

  size_t seq_count = 0;
  ASSERT_EQ(radicle_hkx_behavior_sequence_count(hkx.get(), &seq_count), RADICLE_STATUS_OK);
  ASSERT_EQ(seq_count, 1U);
  radicle_hkx_behavior_sequence_info seq{};
  ASSERT_EQ(radicle_hkx_behavior_sequence_read_info(hkx.get(), 0, &seq), RADICLE_STATUS_OK);
  EXPECT_EQ(seq.node, 13U);
  EXPECT_EQ(seq.blend_mode_function, 1);
  EXPECT_FLOAT_EQ(seq.percent, 0.5f);
  EXPECT_EQ(seq.use_time_percentage, 1);
  EXPECT_FLOAT_EQ(seq.time_percent, 0.25f);
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_sequence_name, 0), "noLoopAnim");
  EXPECT_EQ(radicle_hkx_behavior_sequence_read_info(hkx.get(), 1, &seq), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_sequence_read_info(hkx.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_sequence_count(hkx.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_sequence_count(nullptr, &seq_count), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiHkxBehavior, AGraphWithNoGeneratorsHasNoEdges) {
  const auto hkx = open(behavior_graph_packfile());
  size_t count = 99;
  ASSERT_EQ(radicle_hkx_behavior_edge_count(hkx.get(), &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0U);
  size_t seq_count = 99;
  ASSERT_EQ(radicle_hkx_behavior_sequence_count(hkx.get(), &seq_count), RADICLE_STATUS_OK);
  EXPECT_EQ(seq_count, 0U);
}

TEST(CApiHkxBehavior, VariableRolesStayInt16NumbersThroughAnEditAndBack) {
  const std::int16_t fallback = role_attribute_value("role", "ROLE_DEFAULT");
  const std::int16_t bone = role_attribute_value("role", "ROLE_BONE_INDEX");
  const std::int16_t file = role_attribute_value("role", "ROLE_FILE_NAME");
  const std::int16_t output = role_attribute_value("flags", "FLAG_OUTPUT");
  const std::int16_t hidden = role_attribute_value("flags", "FLAG_HIDDEN");
  EXPECT_EQ(fallback, 0);
  EXPECT_EQ(bone, 2);
  EXPECT_EQ(file, 1);
  BehaviorFixtureOptions options;
  options.roles = {fallback, bone, file};
  options.role_flags = {0, output, static_cast<std::int16_t>(output | hidden)};

  fo4::hkx::HkxBehaviorEdit add;
  add.kind = fo4::hkx::HkxBehaviorEditKind::AddVariable;
  add.name = "iCount";
  add.flags = 3;
  fo4::hkx::HkxBehaviorEdit rename;
  rename.kind = fo4::hkx::HkxBehaviorEditKind::RenameVariable;
  rename.index = 0;
  rename.name = "bActive";
  const std::vector<fo4::hkx::HkxBehaviorEdit> edits{add, rename};
  std::vector<std::byte> out;
  const auto report = fo4::hkx::apply_behavior_edits(behavior_graph_packfile(options), edits, out);
  ASSERT_TRUE(report.ok) << report.refusal;

  const auto hkx = open(out);
  const std::int32_t roles[] = {fallback, bone, file, fallback};
  const std::uint32_t flags[] = {0, static_cast<std::uint32_t>(output), static_cast<std::uint32_t>(output | hidden), 0};
  for (size_t i = 0; i < 4; ++i) {
    SCOPED_TRACE(i);
    radicle_hkx_behavior_variable_info variable{};
    ASSERT_EQ(radicle_hkx_behavior_variable_read_info(hkx.get(), i, &variable), RADICLE_STATUS_OK);
    EXPECT_EQ(variable.role, roles[i]);
    EXPECT_EQ(variable.role_flags, flags[i]);
  }
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_variable_name, 0), "bActive");
  EXPECT_EQ(text_of(hkx.get(), radicle_hkx_behavior_variable_name, 3), "iCount");
}
TEST(CApiHkxBehavior, InspectBehaviorRepliesWithNodesAndLinks) {
  const auto packfile = behavior_graph_packfile();
  const auto inspect = [&](size_t limit) {
    uint8_t* bytes = nullptr;
    size_t size = 0;
    EXPECT_EQ(radicle_hkx_inspect_behavior(reinterpret_cast<const uint8_t*>(packfile.data()), packfile.size(), limit,
                                           &bytes, &size),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    return nlohmann::json::parse(take_text(bytes, size));
  };

  const auto all = inspect(0);
  EXPECT_EQ(all["nodes"].size(), all["matched"].get<size_t>());
  EXPECT_FALSE(all["links"].empty());
  const auto classes = all["classes"].get<std::vector<std::string>>();
  EXPECT_NE(std::find(classes.begin(), classes.end(), "hkbBehaviorGraph"), classes.end());
  for (const char* key : {"object", "class_name", "offset", "size", "layout_known", "references_out", "references_in"}) {
    EXPECT_TRUE(all["nodes"][0].contains(key)) << key;
  }

  EXPECT_EQ(inspect(2)["nodes"].size(), 2u);

  const uint8_t junk[] = {1, 2, 3, 4};
  uint8_t* bytes = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_hkx_inspect_behavior(junk, sizeof(junk), 0, &bytes, &size), RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(radicle_hkx_inspect_behavior(nullptr, 0, 0, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bytes, nullptr);
}

TEST(CApiHkxBehavior, ExportsReferencesSelectorsClipBindingAndStartStateSelector) {
  const auto hkx = open(generator_graph_packfile());
  size_t ref_count = 0;
  ASSERT_EQ(radicle_hkx_behavior_reference_count(hkx.get(), &ref_count), RADICLE_STATUS_OK);
  EXPECT_EQ(ref_count, 0U);
  EXPECT_EQ(radicle_hkx_behavior_reference_count(hkx.get(), nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
  uint8_t* ref_bytes = nullptr;
  size_t ref_size = 0;
  EXPECT_EQ(radicle_hkx_behavior_reference_name(hkx.get(), 0, &ref_bytes, &ref_size), RADICLE_STATUS_INVALID_ARGUMENT);

  size_t sel_count = 0;
  ASSERT_EQ(radicle_hkx_behavior_selector_count(hkx.get(), &sel_count), RADICLE_STATUS_OK);
  ASSERT_EQ(sel_count, 1U);
  radicle_hkx_behavior_selector_info sel{};
  ASSERT_EQ(radicle_hkx_behavior_selector_read_info(hkx.get(), 0, &sel), RADICLE_STATUS_OK);
  EXPECT_EQ(sel.generator_count, 3U);
  EXPECT_EQ(sel.null_generator_count, 1U);
  EXPECT_EQ(radicle_hkx_behavior_selector_read_info(hkx.get(), 1, &sel), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_selector_read_info(hkx.get(), 0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  const auto graph_hkx = open(behavior_graph_packfile());
  uint8_t has_selector = 1;
  ASSERT_EQ(radicle_hkx_behavior_state_machine_has_start_state_selector(graph_hkx.get(), 0, &has_selector),
            RADICLE_STATUS_OK);
  EXPECT_EQ(has_selector, 0U);
  EXPECT_EQ(radicle_hkx_behavior_state_machine_has_start_state_selector(graph_hkx.get(), 99, &has_selector),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_state_machine_has_start_state_selector(graph_hkx.get(), 0, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
  int32_t binding_index = 99;
  ASSERT_EQ(radicle_hkx_behavior_clip_animation_binding_index(graph_hkx.get(), 0, &binding_index), RADICLE_STATUS_OK);
  EXPECT_EQ(binding_index, -1);
  EXPECT_EQ(radicle_hkx_behavior_clip_animation_binding_index(graph_hkx.get(), 99, &binding_index),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_behavior_clip_animation_binding_index(graph_hkx.get(), 0, nullptr),
            RADICLE_STATUS_INVALID_ARGUMENT);
}
}  // namespace part_test_c_api_hkx_behavior

namespace part_test_c_api_hkx_ik {
using namespace fo4::test::hkx;

namespace {

struct HkxDeleter {
  void operator()(radicle_hkx* hkx) const { radicle_hkx_destroy(hkx); }
};
using HkxHandle = std::unique_ptr<radicle_hkx, HkxDeleter>;

HkxHandle open_hkx(const std::vector<std::byte>& bytes) {
  radicle_hkx* raw = nullptr;
  EXPECT_EQ(radicle_hkx_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &raw), RADICLE_STATUS_OK);
  return HkxHandle(raw);
}

std::string take_text(uint8_t* bytes, size_t size) {
  if (!bytes) return {};
  std::string text(reinterpret_cast<const char*>(bytes), size);
  radicle_free_bytes(bytes);
  return text;
}

template <typename T>
void write_at(std::vector<std::byte>& data, std::size_t at, T value) {
  std::memcpy(data.data() + at, &value, sizeof value);
}

void write_vec4(std::vector<std::byte>& data, std::size_t at, float x, float y, float z, float w) {
  write_at<float>(data, at, x);
  write_at<float>(data, at + 4, y);
  write_at<float>(data, at + 8, z);
  write_at<float>(data, at + 12, w);
}

std::size_t append_text(std::vector<std::byte>& data, const std::string& text) {
  const std::size_t at = data.size();
  for (char ch : text) data.push_back(static_cast<std::byte>(ch));
  data.push_back(std::byte{0});
  while (data.size() % 16 != 0) data.push_back(std::byte{0});
  return at;
}

std::size_t align16(std::vector<std::byte>& data) {
  while (data.size() % 16 != 0) data.push_back(std::byte{0});
  return data.size();
}

std::size_t layout_size(const char* name) {
  return fo4::hkx::find_layout(name)->size;
}

std::uint32_t layout_sig(const char* name) {
  return fo4::hkx::find_layout(name)->signature;
}

std::vector<std::byte> build_ik_packfile() {
  std::vector<std::byte> names;
  std::vector<std::byte> data;
  std::vector<std::uint32_t> local;
  std::vector<std::uint32_t> virtuals;

  auto add_object = [&](const char* cls) -> std::size_t {
    const std::size_t off = align16(data);
    const std::uint32_t name_at = add_class_name(names, layout_sig(cls), cls);
    virtuals.push_back(static_cast<std::uint32_t>(off));
    virtuals.push_back(0u);
    virtuals.push_back(name_at);
    data.resize(off + layout_size(cls), std::byte{0});
    return off;
  };

  const std::size_t foot_drv = add_object("hkbFootIkDriverInfo");
  write_at<float>(data, foot_drv + member_at("hkbFootIkDriverInfo", "raycastDistanceUp"), 0.5f);
  write_at<float>(data, foot_drv + member_at("hkbFootIkDriverInfo", "raycastDistanceDown"), 0.8f);
  write_at<std::uint8_t>(data, foot_drv + member_at("hkbFootIkDriverInfo", "lockFeetWhenPlanted"), 1u);
  const std::size_t drv_leg_at = align16(data);
  const std::size_t drv_leg_sz = layout_size("hkbFootIkDriverInfoLeg");
  data.resize(drv_leg_at + drv_leg_sz, std::byte{0});
  write_vec4(data, drv_leg_at + member_at("hkbFootIkDriverInfoLeg", "kneeAxisLS"), 0.0f, 0.0f, 1.0f, 0.0f);
  write_at<float>(data, drv_leg_at + member_at("hkbFootIkDriverInfoLeg", "maxKneeAngleDegrees"), 165.0f);
  write_at<std::int16_t>(data, drv_leg_at + member_at("hkbFootIkDriverInfoLeg", "hipIndex"), 10);
  write_at<std::int16_t>(data, drv_leg_at + member_at("hkbFootIkDriverInfoLeg", "kneeIndex"), 11);
  write_at<std::int16_t>(data, drv_leg_at + member_at("hkbFootIkDriverInfoLeg", "ankleIndex"), 12);
  link(local, foot_drv + member_at("hkbFootIkDriverInfo", "legs"), drv_leg_at);
  set_count(data, foot_drv + member_at("hkbFootIkDriverInfo", "legs"), 1);

  const std::size_t foot_ctl = add_object("hkbFootIkControlsModifier");
  const std::size_t foot_ctl_name = append_text(data, "FootControls");
  link(local, foot_ctl + member_at("hkbNode", "name"), foot_ctl_name);
  write_at<std::uint8_t>(data, foot_ctl + member_at("hkbModifier", "enable"), 1u);
  const std::size_t ctl_gains = foot_ctl + member_at("hkbFootIkControlsModifier", "controlData") +
                                member_at("hkbFootIkControlData", "gains");
  write_at<float>(data, ctl_gains + member_at("hkbFootIkGains", "onOffGain"), 0.75f);
  const std::size_t ctl_leg_at = align16(data);
  data.resize(ctl_leg_at + layout_size("hkbFootIkControlsModifierLeg"), std::byte{0});
  write_vec4(data, ctl_leg_at + member_at("hkbFootIkControlsModifierLeg", "groundPosition"), 1.0f, 2.0f, 3.0f, 0.0f);
  write_at<float>(data, ctl_leg_at + member_at("hkbFootIkControlsModifierLeg", "verticalError"), -0.15f);
  write_at<std::uint8_t>(data, ctl_leg_at + member_at("hkbFootIkControlsModifierLeg", "hitSomething"), 1u);
  write_at<std::uint8_t>(data, ctl_leg_at + member_at("hkbFootIkControlsModifierLeg", "enabled"), 1u);
  link(local, foot_ctl + member_at("hkbFootIkControlsModifier", "legs"), ctl_leg_at);
  set_count(data, foot_ctl + member_at("hkbFootIkControlsModifier", "legs"), 1);

  const std::size_t look = add_object("hkbLookAtModifier");
  const std::size_t look_name = append_text(data, "HeadLook");
  link(local, look + member_at("hkbNode", "name"), look_name);
  write_at<std::uint8_t>(data, look + member_at("hkbModifier", "enable"), 1u);
  write_vec4(data, look + member_at("hkbLookAtModifier", "targetWS"), 4.0f, 5.0f, 6.0f, 0.0f);
  write_at<float>(data, look + member_at("hkbLookAtModifier", "onGain"), 0.25f);
  write_at<float>(data, look + member_at("hkbLookAtModifier", "limitAngleDegrees"), 70.0f);
  write_at<std::int16_t>(data, look + member_at("hkbLookAtModifier", "headIndex"), 20);
  write_at<std::int16_t>(data, look + member_at("hkbLookAtModifier", "neckIndex"), 19);
  write_at<std::uint8_t>(data, look + member_at("hkbLookAtModifier", "isOn"), 1u);

  const std::size_t bs_look = add_object("BSLookAtModifier");
  const std::size_t bs_name = append_text(data, "BSHeadAim");
  link(local, bs_look + member_at("hkbNode", "name"), bs_name);
  write_at<std::uint8_t>(data, bs_look + member_at("hkbModifier", "enable"), 1u);
  write_at<std::uint8_t>(data, bs_look + member_at("BSLookAtModifier", "additive"), 1u);
  write_at<float>(data, bs_look + member_at("BSLookAtModifier", "onGain"), 0.4f);
  write_vec4(data, bs_look + member_at("BSLookAtModifier", "targetLocation"), 7.0f, 8.0f, 9.0f, 0.0f);
  const std::size_t root_at = bs_look + member_at("BSLookAtModifier", "rootBone");
  write_at<std::int16_t>(data, root_at + member_at("BSLookAtModifierBoneData", "index"), 5);
  write_at<std::uint8_t>(data, root_at + member_at("BSLookAtModifierBoneData", "enabled"), 1u);

  const std::size_t bs_bone_sz = layout_size("BSLookAtModifierBoneData");
  const std::size_t body_at = align16(data);
  data.resize(body_at + bs_bone_sz, std::byte{0});
  write_at<std::int16_t>(data, body_at + member_at("BSLookAtModifierBoneData", "index"), 21);
  write_at<float>(data, body_at + member_at("BSLookAtModifierBoneData", "limitAngleDegrees"), 45.0f);
  write_at<std::uint8_t>(data, body_at + member_at("BSLookAtModifierBoneData", "enabled"), 1u);
  link(local, bs_look + member_at("BSLookAtModifier", "bones"), body_at);
  set_count(data, bs_look + member_at("BSLookAtModifier", "bones"), 1);

  const std::size_t eye_at = align16(data);
  data.resize(eye_at + bs_bone_sz, std::byte{0});
  write_at<std::int16_t>(data, eye_at + member_at("BSLookAtModifierBoneData", "index"), 22);
  write_at<std::uint8_t>(data, eye_at + member_at("BSLookAtModifierBoneData", "enabled"), 1u);
  link(local, bs_look + member_at("BSLookAtModifier", "eyeBones"), eye_at);
  set_count(data, bs_look + member_at("BSLookAtModifier", "eyeBones"), 1);

  const std::size_t hand_drv = add_object("hkbHandIkDriverInfo");
  write_at<std::int8_t>(data, hand_drv + member_at("hkbHandIkDriverInfo", "fadeInOutCurve"), 2);
  const std::size_t hand_at = align16(data);
  data.resize(hand_at + layout_size("hkbHandIkDriverInfoHand"), std::byte{0});
  write_at<float>(data, hand_at + member_at("hkbHandIkDriverInfoHand", "maxElbowAngleDegrees"), 140.0f);
  write_at<std::int16_t>(data, hand_at + member_at("hkbHandIkDriverInfoHand", "shoulderIndex"), 30);
  write_at<std::int16_t>(data, hand_at + member_at("hkbHandIkDriverInfoHand", "elbowIndex"), 31);
  write_at<std::int16_t>(data, hand_at + member_at("hkbHandIkDriverInfoHand", "wristIndex"), 32);
  write_at<std::uint8_t>(data, hand_at + member_at("hkbHandIkDriverInfoHand", "enforceEndPosition"), 1u);
  const std::size_t frame_name = append_text(data, "RHandGrip");
  link(local, hand_at + member_at("hkbHandIkDriverInfoHand", "localFrameName"), frame_name);
  link(local, hand_drv + member_at("hkbHandIkDriverInfo", "hands"), hand_at);
  set_count(data, hand_drv + member_at("hkbHandIkDriverInfo", "hands"), 1);

  const std::size_t hand_ctl = add_object("hkbHandIkControlsModifier");
  const std::size_t hand_ctl_name = append_text(data, "RightHandIk");
  link(local, hand_ctl + member_at("hkbNode", "name"), hand_ctl_name);
  write_at<std::uint8_t>(data, hand_ctl + member_at("hkbModifier", "enable"), 1u);
  const std::size_t ctl_hand_at = align16(data);
  data.resize(ctl_hand_at + layout_size("hkbHandIkControlsModifierHand"), std::byte{0});
  const std::size_t ctl_hand_data = ctl_hand_at + member_at("hkbHandIkControlsModifierHand", "controlData");
  write_vec4(data, ctl_hand_data + member_at("hkbHandIkControlData", "targetPosition"), 0.1f, 0.2f, 0.3f, 0.0f);
  write_at<float>(data, ctl_hand_data + member_at("hkbHandIkControlData", "transformOnFraction"), 0.9f);
  write_at<float>(data, ctl_hand_data + member_at("hkbHandIkControlData", "fadeInDuration"), 0.25f);
  write_at<std::int32_t>(data, ctl_hand_at + member_at("hkbHandIkControlsModifierHand", "handIndex"), 1);
  write_at<std::uint8_t>(data, ctl_hand_at + member_at("hkbHandIkControlsModifierHand", "enable"), 1u);
  link(local, hand_ctl + member_at("hkbHandIkControlsModifier", "hands"), ctl_hand_at);
  set_count(data, hand_ctl + member_at("hkbHandIkControlsModifier", "hands"), 1);

  return build_packfile({
      TestSection{"__classnames__", std::move(names), {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", std::move(data), std::move(local), {}, std::move(virtuals)},
  });
}

}  // namespace

TEST(CApiHkxIk, DecodesFootLookAtAndHandIkBlocksThroughCAbi) {
  const auto bytes = build_ik_packfile();
  const auto hkx = open_hkx(bytes);
  ASSERT_NE(hkx, nullptr);

  radicle_hkx_ik_summary summary{};
  ASSERT_EQ(radicle_hkx_ik_read_summary(hkx.get(), &summary), RADICLE_STATUS_OK);
  EXPECT_EQ(summary.foot_ik_driver_count, 1U);
  EXPECT_EQ(summary.foot_ik_leg_count, 1U);
  EXPECT_EQ(summary.foot_ik_controls_count, 1U);
  EXPECT_EQ(summary.foot_ik_control_leg_count, 1U);
  EXPECT_EQ(summary.look_at_count, 1U);
  EXPECT_EQ(summary.bs_look_at_count, 1U);
  EXPECT_EQ(summary.bs_look_at_bone_count, 3U);
  EXPECT_EQ(summary.hand_ik_driver_count, 1U);
  EXPECT_EQ(summary.hand_ik_hand_count, 1U);
  EXPECT_EQ(summary.hand_ik_controls_count, 1U);
  EXPECT_EQ(summary.hand_ik_control_hand_count, 1U);

  radicle_hkx_foot_ik_driver_info foot_drv{};
  ASSERT_EQ(radicle_hkx_foot_ik_driver_read(hkx.get(), 0, &foot_drv), RADICLE_STATUS_OK);
  EXPECT_EQ(foot_drv.kind, 0);
  EXPECT_FLOAT_EQ(foot_drv.raycast_distance_up, 0.5f);
  EXPECT_FLOAT_EQ(foot_drv.raycast_distance_down, 0.8f);
  EXPECT_EQ(foot_drv.lock_feet_when_planted, 1);
  EXPECT_EQ(foot_drv.leg_count, 1U);

  radicle_hkx_foot_ik_leg_info leg{};
  ASSERT_EQ(radicle_hkx_foot_ik_leg_read(hkx.get(), 0, &leg), RADICLE_STATUS_OK);
  EXPECT_EQ(leg.hip_index, 10);
  EXPECT_EQ(leg.knee_index, 11);
  EXPECT_EQ(leg.ankle_index, 12);
  EXPECT_FLOAT_EQ(leg.knee_axis_ls[2], 1.0f);
  EXPECT_FLOAT_EQ(leg.max_knee_angle_degrees, 165.0f);

  radicle_hkx_foot_ik_controls_info foot_ctl{};
  ASSERT_EQ(radicle_hkx_foot_ik_controls_read(hkx.get(), 0, &foot_ctl), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(foot_ctl.gains.on_off_gain, 0.75f);
  uint8_t* name_bytes = nullptr;
  size_t name_size = 0;
  ASSERT_EQ(radicle_hkx_foot_ik_controls_name(hkx.get(), 0, &name_bytes, &name_size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(name_bytes, name_size), "FootControls");

  radicle_hkx_foot_ik_control_leg_info ctl_leg{};
  ASSERT_EQ(radicle_hkx_foot_ik_control_leg_read(hkx.get(), 0, &ctl_leg), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(ctl_leg.ground_position[1], 2.0f);
  EXPECT_FLOAT_EQ(ctl_leg.vertical_error, -0.15f);
  EXPECT_EQ(ctl_leg.hit_something, 1);

  radicle_hkx_look_at_info look{};
  ASSERT_EQ(radicle_hkx_look_at_read(hkx.get(), 0, &look), RADICLE_STATUS_OK);
  EXPECT_EQ(look.head_index, 20);
  EXPECT_EQ(look.neck_index, 19);
  EXPECT_FLOAT_EQ(look.target_ws[0], 4.0f);
  EXPECT_FLOAT_EQ(look.limit_angle_degrees, 70.0f);
  EXPECT_EQ(look.is_on, 1);

  radicle_hkx_bs_look_at_info bs_look{};
  ASSERT_EQ(radicle_hkx_bs_look_at_read(hkx.get(), 0, &bs_look), RADICLE_STATUS_OK);
  EXPECT_EQ(bs_look.additive, 1);
  EXPECT_FLOAT_EQ(bs_look.on_gain, 0.4f);
  EXPECT_FLOAT_EQ(bs_look.target_location[2], 9.0f);
  EXPECT_EQ(bs_look.bone_count, 3U);

  radicle_hkx_bs_look_at_bone_info bs_bone{};
  ASSERT_EQ(radicle_hkx_bs_look_at_bone_read(hkx.get(), 1, &bs_bone), RADICLE_STATUS_OK);
  EXPECT_EQ(bs_bone.role, 1);
  EXPECT_EQ(bs_bone.bone_index, 21);
  EXPECT_FLOAT_EQ(bs_bone.limit_angle_degrees, 45.0f);

  radicle_hkx_hand_ik_hand_info hand{};
  ASSERT_EQ(radicle_hkx_hand_ik_hand_read(hkx.get(), 0, &hand), RADICLE_STATUS_OK);
  EXPECT_EQ(hand.shoulder_index, 30);
  EXPECT_EQ(hand.elbow_index, 31);
  EXPECT_EQ(hand.wrist_index, 32);
  EXPECT_EQ(hand.enforce_end_position, 1);
  ASSERT_EQ(radicle_hkx_hand_ik_hand_local_frame_name(hkx.get(), 0, &name_bytes, &name_size), RADICLE_STATUS_OK);
  EXPECT_EQ(take_text(name_bytes, name_size), "RHandGrip");

  radicle_hkx_hand_ik_control_hand_info ctl_hand{};
  ASSERT_EQ(radicle_hkx_hand_ik_control_hand_read(hkx.get(), 0, &ctl_hand), RADICLE_STATUS_OK);
  EXPECT_EQ(ctl_hand.hand_index, 1);
  EXPECT_EQ(ctl_hand.enable, 1);
  EXPECT_FLOAT_EQ(ctl_hand.target_position[2], 0.3f);
  EXPECT_FLOAT_EQ(ctl_hand.transform_on_fraction, 0.9f);
  EXPECT_FLOAT_EQ(ctl_hand.fade_in_duration, 0.25f);
}

TEST(CApiHkxIk, ReportsNotFoundWithoutIkAndRejectsOutOfRange) {
  const auto empty_pack = single_object_packfile("hkbBehaviorGraphStringData", 0x12345678u, filled(64, std::byte{0}), {});
  const auto hkx = open_hkx(empty_pack);
  ASSERT_NE(hkx, nullptr);
  radicle_hkx_ik_summary summary{};
  EXPECT_EQ(radicle_hkx_ik_read_summary(hkx.get(), &summary), RADICLE_STATUS_NOT_FOUND);

  const auto ik_pack = open_hkx(build_ik_packfile());
  radicle_hkx_foot_ik_leg_info leg{};
  EXPECT_EQ(radicle_hkx_foot_ik_leg_read(ik_pack.get(), 99, &leg), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_hkx_ik_read_summary(nullptr, &summary), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiHkxIk, ReadsBsDirectAtAndBsLimbIkModifiersAndBsLookAtExtras) {
  const auto* dir_layout = fo4::hkx::find_layout("BSDirectAtModifier");
  const auto* limb_layout = fo4::hkx::find_layout("BSLimbIKModifier");
  const auto* look_layout = fo4::hkx::find_layout("BSLookAtModifier");
  const auto* bone_layout = fo4::hkx::find_layout("BSLookAtModifierBoneData");
  ASSERT_NE(dir_layout, nullptr);
  ASSERT_NE(limb_layout, nullptr);
  ASSERT_NE(look_layout, nullptr);
  ASSERT_NE(bone_layout, nullptr);

  auto set_i8 = [](std::vector<std::byte>& buf, std::size_t off, std::int8_t v) { buf[off] = static_cast<std::byte>(v); };
  auto set_i16 = [](std::vector<std::byte>& buf, std::size_t off, std::int16_t v) { std::memcpy(buf.data() + off, &v, 2); };
  auto set_i32 = [](std::vector<std::byte>& buf, std::size_t off, std::int32_t v) { std::memcpy(buf.data() + off, &v, 4); };
  auto set_f32 = [](std::vector<std::byte>& buf, std::size_t off, float v) { std::memcpy(buf.data() + off, &v, 4); };

  auto dir_buf = filled(dir_layout->size, std::byte{0});
  set_i8(dir_buf, *fo4::hkx::find_member_offset(*dir_layout, "directAtOn"), 1);
  set_i8(dir_buf, *fo4::hkx::find_member_offset(*dir_layout, "target"), 2);
  set_i8(dir_buf, *fo4::hkx::find_member_offset(*dir_layout, "context"), 3);
  set_i16(dir_buf, *fo4::hkx::find_member_offset(*dir_layout, "sourceBoneIndex"), 10);
  set_i16(dir_buf, *fo4::hkx::find_member_offset(*dir_layout, "startBoneIndex"), 12);
  set_i16(dir_buf, *fo4::hkx::find_member_offset(*dir_layout, "endBoneIndex"), 15);
  set_f32(dir_buf, *fo4::hkx::find_member_offset(*dir_layout, "limitHeadingDegreesCCW"), 60.0f);
  set_f32(dir_buf, *fo4::hkx::find_member_offset(*dir_layout, "directAtCameraY"), 1.5f);
  set_i32(dir_buf, *fo4::hkx::find_member_offset(*dir_layout, "snapToTargetEventId"), 77);
  set_i8(dir_buf, *fo4::hkx::find_member_offset(*dir_layout, "active"), 1);
  set_f32(dir_buf, *fo4::hkx::find_member_offset(*dir_layout, "currentGain"), 0.75f);

  const auto dir_pack = single_object_packfile("BSDirectAtModifier", dir_layout->signature, dir_buf, {});
  fo4::hkx::HkxPackfile pack;
  ASSERT_EQ(fo4::hkx::read_packfile(dir_pack, pack), fo4::hkx::HkxStatus::Ok);
  fo4::hkx::HkxIkModel model;
  ASSERT_EQ(fo4::hkx::read_ik_model(pack, model), fo4::hkx::HkxStatus::Ok);
  ASSERT_EQ(model.bs_direct_at_modifiers.size(), 1U);
  EXPECT_TRUE(model.bs_direct_at_modifiers[0].direct_at_on);
  EXPECT_EQ(model.bs_direct_at_modifiers[0].target, 2);
  EXPECT_EQ(model.bs_direct_at_modifiers[0].context, 3);
  EXPECT_EQ(model.bs_direct_at_modifiers[0].source_bone_index, 10);
  EXPECT_EQ(model.bs_direct_at_modifiers[0].start_bone_index, 12);
  EXPECT_EQ(model.bs_direct_at_modifiers[0].end_bone_index, 15);
  EXPECT_FLOAT_EQ(model.bs_direct_at_modifiers[0].limit_heading_degrees_ccw, 60.0f);
  EXPECT_FLOAT_EQ(model.bs_direct_at_modifiers[0].direct_at_camera_y, 1.5f);
  EXPECT_EQ(model.bs_direct_at_modifiers[0].snap_to_target_event_id, 77);
  EXPECT_TRUE(model.bs_direct_at_modifiers[0].active);
  EXPECT_FLOAT_EQ(model.bs_direct_at_modifiers[0].current_gain, 0.75f);

  auto limb_buf = filled(limb_layout->size, std::byte{0});
  set_f32(limb_buf, *fo4::hkx::find_member_offset(*limb_layout, "limitAngleDegrees"), 85.0f);
  set_i16(limb_buf, *fo4::hkx::find_member_offset(*limb_layout, "startBoneIndex"), 4);
  set_i16(limb_buf, *fo4::hkx::find_member_offset(*limb_layout, "endBoneIndex"), 6);
  set_f32(limb_buf, *fo4::hkx::find_member_offset(*limb_layout, "gain"), 0.65f);
  set_f32(limb_buf, *fo4::hkx::find_member_offset(*limb_layout, "boneRadius"), 0.9f);
  set_f32(limb_buf, *fo4::hkx::find_member_offset(*limb_layout, "castOffset"), 2.5f);
  const auto limb_pack = single_object_packfile("BSLimbIKModifier", limb_layout->signature, limb_buf, {});
  ASSERT_EQ(fo4::hkx::read_packfile(limb_pack, pack), fo4::hkx::HkxStatus::Ok);
  ASSERT_EQ(fo4::hkx::read_ik_model(pack, model), fo4::hkx::HkxStatus::Ok);
  ASSERT_EQ(model.bs_limb_ik_modifiers.size(), 1U);
  EXPECT_FLOAT_EQ(model.bs_limb_ik_modifiers[0].limit_angle_degrees, 85.0f);
  EXPECT_EQ(model.bs_limb_ik_modifiers[0].start_bone_index, 4);
  EXPECT_EQ(model.bs_limb_ik_modifiers[0].end_bone_index, 6);
  EXPECT_FLOAT_EQ(model.bs_limb_ik_modifiers[0].gain, 0.65f);
  EXPECT_FLOAT_EQ(model.bs_limb_ik_modifiers[0].bone_radius, 0.9f);
  EXPECT_FLOAT_EQ(model.bs_limb_ik_modifiers[0].cast_offset, 2.5f);

  auto look_buf = filled(look_layout->size, std::byte{0});
  set_i8(look_buf, *fo4::hkx::find_member_offset(*look_layout, "HeadTrackingOn1"), 0);
  set_i8(look_buf, *fo4::hkx::find_member_offset(*look_layout, "HeadTrackingOn2"), 1);
  set_i32(look_buf, *fo4::hkx::find_member_offset(*look_layout, "restoreDefaultRefPosEventId"), 14);
  set_i8(look_buf, *fo4::hkx::find_member_offset(*look_layout, "targetOutsideLimits"), 1);
  set_i32(look_buf, *fo4::hkx::find_member_offset(*look_layout, "targetOutOfLimitEvent"), 19);
  set_i32(look_buf, *fo4::hkx::find_member_offset(*look_layout, "snapToTargetEventId"), 23);
  set_i8(look_buf, *fo4::hkx::find_member_offset(*look_layout, "lookActive"), 1);
  set_i8(look_buf, *fo4::hkx::find_member_offset(*look_layout, "modificationActive"), 1);
  set_f32(look_buf, *fo4::hkx::find_member_offset(*look_layout, "lookAtCameraZ"), -3.0f);
  set_i8(look_buf, *fo4::hkx::find_member_offset(*look_layout, "drawDebugInfo"), 1);
  const std::size_t root_off = *fo4::hkx::find_member_offset(*look_layout, "rootBone");
  set_i8(look_buf, root_off + *fo4::hkx::find_member_offset(*bone_layout, "specifyAxesByColor"), 1);
  set_i8(look_buf, root_off + *fo4::hkx::find_member_offset(*bone_layout, "forwardAxisColor"), 2);
  set_i8(look_buf, root_off + *fo4::hkx::find_member_offset(*bone_layout, "upAxisColor"), 4);
  set_i8(look_buf, root_off + *fo4::hkx::find_member_offset(*bone_layout, "rotateAboutAxes"), 0);
  set_i8(look_buf, root_off + *fo4::hkx::find_member_offset(*bone_layout, "drawDebugInfo"), 1);
  const auto look_pack = single_object_packfile("BSLookAtModifier", look_layout->signature, look_buf, {});
  ASSERT_EQ(fo4::hkx::read_packfile(look_pack, pack), fo4::hkx::HkxStatus::Ok);
  ASSERT_EQ(fo4::hkx::read_ik_model(pack, model), fo4::hkx::HkxStatus::Ok);
  ASSERT_EQ(model.bs_look_at_modifiers.size(), 1U);
  EXPECT_FALSE(model.bs_look_at_modifiers[0].head_tracking_on_1);
  EXPECT_TRUE(model.bs_look_at_modifiers[0].head_tracking_on_2);
  EXPECT_EQ(model.bs_look_at_modifiers[0].restore_default_ref_pos_event_id, 14);
  EXPECT_TRUE(model.bs_look_at_modifiers[0].target_outside_limits);
  EXPECT_EQ(model.bs_look_at_modifiers[0].target_out_of_limit_event_id, 19);
  EXPECT_EQ(model.bs_look_at_modifiers[0].snap_to_target_event_id, 23);
  EXPECT_TRUE(model.bs_look_at_modifiers[0].look_active);
  EXPECT_TRUE(model.bs_look_at_modifiers[0].modification_active);
  EXPECT_FLOAT_EQ(model.bs_look_at_modifiers[0].look_at_camera_z, -3.0f);
  EXPECT_TRUE(model.bs_look_at_modifiers[0].draw_debug_info);
  ASSERT_GE(model.bs_look_at_bones.size(), 1U);
  EXPECT_TRUE(model.bs_look_at_bones[0].specify_axes_by_color);
  EXPECT_EQ(model.bs_look_at_bones[0].forward_axis_color, 2);
  EXPECT_EQ(model.bs_look_at_bones[0].up_axis_color, 4);
  EXPECT_FALSE(model.bs_look_at_bones[0].rotate_about_axes);
  EXPECT_TRUE(model.bs_look_at_bones[0].draw_debug_info);
}
}  // namespace part_test_c_api_hkx_ik
