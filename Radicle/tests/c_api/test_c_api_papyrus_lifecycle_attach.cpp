#include "c_api_test_common.hpp"
#include "fo4/c_api_papyrus.h"
#include "fo4/c_api_papyrus_lifecycle.h"
#include "fo4/c_api_papyrus_runtime.h"
#include "fo4/c_api_papyrus_save.h"
#include "fo4/c_api_pex.h"
#include "fo4/pex/pex.hpp"
#include <cstdlib>

namespace part_test_c_api_papyrus {
TEST(CApiPapyrusTest, ValueConstructorsRoundTrip) {
  radicle_papyrus_value* value = nullptr;
  ASSERT_EQ(radicle_papyrus_value_string("text", 4, &value), RADICLE_STATUS_OK);
  ASSERT_NE(value, nullptr);
  EXPECT_EQ(radicle_papyrus_value_kind_of(value), RADICLE_PAPYRUS_VALUE_STRING);
  EXPECT_STREQ(radicle_papyrus_value_text(value), "text");
  radicle_papyrus_value_destroy(value);

  ASSERT_EQ(radicle_papyrus_value_int(-3, &value), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_papyrus_value_int_of(value), -3);
  radicle_papyrus_value_destroy(value);

  ASSERT_EQ(radicle_papyrus_value_float(1.5F, &value), RADICLE_STATUS_OK);
  EXPECT_FLOAT_EQ(radicle_papyrus_value_float_of(value), 1.5F);
  radicle_papyrus_value_destroy(value);

  ASSERT_EQ(radicle_papyrus_value_bool(1, &value), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_papyrus_value_bool_of(value), 1);
  radicle_papyrus_value_destroy(value);

  ASSERT_EQ(radicle_papyrus_value_object(9, "Actor", "Alert", &value), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_papyrus_value_object_handle(value), 9u);
  EXPECT_STREQ(radicle_papyrus_value_object_type(value), "Actor");
  EXPECT_STREQ(radicle_papyrus_value_object_state(value), "Alert");
  radicle_papyrus_value_destroy(value);

  radicle_papyrus_value* array = nullptr;
  ASSERT_EQ(radicle_papyrus_value_array(2, &array), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_papyrus_value_array_count(array), 2u);
  radicle_papyrus_value* element = nullptr;
  ASSERT_EQ(radicle_papyrus_value_int(4, &element), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_papyrus_value_array_set(array, 0, element), RADICLE_STATUS_OK);
  radicle_papyrus_value_destroy(element);
  ASSERT_EQ(radicle_papyrus_value_array_get(array, 0, &element), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_papyrus_value_int_of(element), 4);
  radicle_papyrus_value_destroy(element);
  radicle_papyrus_value_destroy(array);

  radicle_papyrus_value* point = nullptr;
  ASSERT_EQ(radicle_papyrus_value_struct("Point", &point), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_papyrus_value_int(8, &element), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_papyrus_value_struct_set(point, "X", element), RADICLE_STATUS_OK);
  radicle_papyrus_value_destroy(element);
  ASSERT_EQ(radicle_papyrus_value_struct_get(point, "x", &element), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_papyrus_value_int_of(element), 8);
  radicle_papyrus_value_destroy(element);
  EXPECT_EQ(radicle_papyrus_value_struct_get(point, "Missing", &element), RADICLE_STATUS_NOT_FOUND);
  radicle_papyrus_value_destroy(point);
}

TEST(CApiPapyrusTest, ValueNoneIsTheNoneKindAndRefusesANullOutput) {
  radicle_papyrus_value* value = nullptr;
  ASSERT_EQ(radicle_papyrus_value_none(&value), RADICLE_STATUS_OK);
  ASSERT_NE(value, nullptr);
  EXPECT_EQ(radicle_papyrus_value_kind_of(value), RADICLE_PAPYRUS_VALUE_NONE);
  radicle_papyrus_value_destroy(value);
  EXPECT_EQ(radicle_papyrus_value_none(nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiPapyrusTest, ObjectReadersAnswerNullForANullObject) {
  EXPECT_EQ(radicle_papyrus_object_handle(nullptr), 0u);
  EXPECT_EQ(radicle_papyrus_object_type(nullptr), nullptr);
  EXPECT_EQ(radicle_papyrus_object_state(nullptr), nullptr);
}
}  // namespace part_test_c_api_papyrus

namespace part_test_c_api_papyrus_lifecycle {
namespace {

using fo4::pex::PexFile;
using fo4::pex::PexFunction;
using fo4::pex::PexInstruction;
using fo4::pex::PexObject;
using fo4::pex::PexState;
using fo4::pex::PexTypedName;
using fo4::pex::PexValue;
using fo4::pex::PexValueType;

std::uint8_t opcodeOf(const std::string& mnemonic) {
  const std::size_t count = sizeof(PexFile::kOpCodes) / sizeof(PexFile::kOpCodes[0]);
  for (std::size_t i = 0; i < count; ++i) {
    if (mnemonic == PexFile::kOpCodes[i].name) return static_cast<std::uint8_t>(i);
  }
  return 0xFF;
}

PexValue id(std::string name) {
  PexValue value;
  value.type = PexValueType::Identifier;
  value.str = std::move(name);
  return value;
}

PexInstruction ins(std::string mnemonic, std::vector<PexValue> args) {
  PexInstruction instruction;
  instruction.opCode = opcodeOf(mnemonic);
  instruction.mnemonic = std::move(mnemonic);
  instruction.fixedArgCount = static_cast<int>(args.size());
  instruction.hasVarArgs = false;
  instruction.args = std::move(args);
  return instruction;
}

PexFunction method(std::string name, std::vector<PexTypedName> params, std::vector<PexInstruction> body) {
  PexFunction function;
  function.name = std::move(name);
  function.returnType = "None";
  function.params = std::move(params);
  function.instructions = std::move(body);
  return function;
}

PexObject script(std::string name, std::vector<PexFunction> functions) {
  PexState entry;
  entry.name = "";
  entry.functions = std::move(functions);
  PexObject object;
  object.name = std::move(name);
  object.autoStateName = "";
  object.states.push_back(std::move(entry));
  return object;
}

PexFile model() {
  const std::vector<PexInstruction> done{ins("return", {id("::NoneVar")})};
  PexFile file;
  file.majorVersion = 3;
  file.minorVersion = 9;
  file.gameId = 2;
  file.sourceFileName = "Lifecycle.psc";
  file.objects.push_back(script("Plain", {method("OnInit", {}, done)}));
  file.objects.push_back(script(
      "Listener", {method("OnInit", {}, done),
                   method("::remote_Actor_OnDeath", {PexTypedName{"amount", "Int"}},
                          {ins("assign", {id("seen"), id("amount")}), ins("return", {id("::NoneVar")})})}));
  file.rebuildStringTable();
  return file;
}

struct GateState {
  std::string blocked;
  bool throws = false;
};

int32_t gateCallback(void* user, const char* key) {
  auto* state = static_cast<GateState*>(user);
  if (state->throws) throw 42;
  return state->blocked == key ? 0 : 1;
}

class CApiLifecycleTest : public ::testing::Test {
 protected:
  void SetUp() override {
    callbacks_.user = &gate_;
    callbacks_.gate = gateCallback;
    ASSERT_EQ(radicle_papyrus_runtime_create(&callbacks_, &runtime_), RADICLE_STATUS_OK);
    const std::vector<std::uint8_t> bytes = model().toBytes();
    ASSERT_EQ(radicle_pex_parse(bytes.data(), bytes.size(), &pex_), RADICLE_STATUS_OK);
    ASSERT_EQ(radicle_papyrus_runtime_add_pex(runtime_, pex_), RADICLE_STATUS_OK);
    ASSERT_EQ(radicle_papyrus_lifecycle_create(runtime_, &lifecycle_), RADICLE_STATUS_OK);
  }

  void TearDown() override {
    radicle_papyrus_lifecycle_destroy(lifecycle_);
    radicle_papyrus_runtime_destroy(runtime_);
    radicle_pex_destroy(pex_);
  }

  static radicle_papyrus_quest_startup_input quest(const char* key, const char* const* scripts, size_t count) {
    radicle_papyrus_quest_startup_input input{};
    input.quest = key;
    input.start_game_enabled = 1;
    input.scripts = scripts;
    input.script_count = count;
    return input;
  }

  GateState gate_;
  radicle_papyrus_runtime_callbacks callbacks_{};
  radicle_papyrus_runtime* runtime_{nullptr};
  radicle_pex* pex_{nullptr};
  radicle_papyrus_lifecycle_handle* lifecycle_{nullptr};
};

// Detects: the C boundary that must start a quest, expose its instances and counters, and stop it for a restart.
TEST_F(CApiLifecycleTest, StartsAQuestExposesItsInstancesAndRestartsAfterStop) {
  const char* scripts[] = {"Plain", "Listener"};
  const radicle_papyrus_quest_startup_input input = quest("QA", scripts, 2);

  radicle_papyrus_quest_startup_plan plan{};
  ASSERT_EQ(radicle_papyrus_lifecycle_preflight(lifecycle_, &input, 1, &plan), RADICLE_STATUS_OK);
  EXPECT_EQ(plan.ready, 1);
  EXPECT_NE(std::strstr(plan.report, "QA ready"), nullptr);
  EXPECT_EQ(std::strlen(plan.digest), 64u);
  radicle_papyrus_quest_startup_plan_destroy(&plan);

  radicle_papyrus_quest_startup_result result{};
  ASSERT_EQ(radicle_papyrus_lifecycle_start(lifecycle_, &input, 1, &result), RADICLE_STATUS_OK);
  EXPECT_EQ(result.applied, 1);
  EXPECT_EQ(result.started, 1);
  EXPECT_EQ(result.attached_scripts, 2);
  EXPECT_EQ(result.reason_count, 0u);
  radicle_papyrus_quest_startup_result_destroy(&result);

  EXPECT_EQ(radicle_papyrus_lifecycle_is_started(lifecycle_, "QA"), 1);
  EXPECT_EQ(radicle_papyrus_lifecycle_instance_count(lifecycle_, "QA"), 2u);
  uint64_t instance = 0;
  ASSERT_EQ(radicle_papyrus_lifecycle_instance_at(lifecycle_, "QA", 1, &instance), 1);
  EXPECT_EQ(radicle_papyrus_runtime_lifecycle(runtime_, instance), RADICLE_PAPYRUS_LIFECYCLE_READY);
  EXPECT_EQ(radicle_papyrus_lifecycle_instance_at(lifecycle_, "QA", 2, &instance), 0);
  radicle_papyrus_lifecycle_counters counters{};
  ASSERT_EQ(radicle_papyrus_lifecycle_get_counters(lifecycle_, &counters), RADICLE_STATUS_OK);
  EXPECT_EQ(counters.started, 1);
  EXPECT_EQ(counters.attached_scripts, 2);

  int32_t wasStarted = 0;
  ASSERT_EQ(radicle_papyrus_lifecycle_stop(lifecycle_, "QA", &wasStarted), RADICLE_STATUS_OK);
  EXPECT_EQ(wasStarted, 1);
  EXPECT_EQ(radicle_papyrus_lifecycle_is_started(lifecycle_, "QA"), 0);
  ASSERT_EQ(radicle_papyrus_lifecycle_start(lifecycle_, &input, 1, &result), RADICLE_STATUS_OK);
  EXPECT_EQ(result.applied, 1);
  radicle_papyrus_quest_startup_result_destroy(&result);
}

// Detects: the gate callback that must block a quest and report the reason strings across the C boundary.
TEST_F(CApiLifecycleTest, ABlockedQuestReportsItsReasonsAndAttachesNothing) {
  gate_.blocked = "quest.runtime.fragment_dispatch_timing";
  const char* scripts[] = {"Plain"};
  radicle_papyrus_quest_startup_input fragmented = quest("QB", scripts, 1);
  fragmented.fragments = 3;

  radicle_papyrus_quest_startup_result result{};
  ASSERT_EQ(radicle_papyrus_lifecycle_start(lifecycle_, &fragmented, 1, &result), RADICLE_STATUS_OK);

  EXPECT_EQ(result.applied, 0);
  ASSERT_EQ(result.reason_count, 1u);
  EXPECT_STREQ(result.reasons[0], "QB: the dispatch timing of stage fragments is unproven");
  EXPECT_EQ(radicle_papyrus_lifecycle_instance_count(lifecycle_, "QB"), 0u);
  radicle_papyrus_quest_startup_result_destroy(&result);
}

// Detects: alias and actor inputs that must cross the C boundary with their objectives, targets and counts intact.
TEST_F(CApiLifecycleTest, AliasesAttachBindToActorsAndClear) {
  const int32_t objectives[] = {4, 2};
  radicle_papyrus_alias_script_input plain{};
  plain.quest = "Q";
  plain.alias_id = 1;
  plain.script = "Plain";
  plain.objectives = objectives;
  plain.objective_count = 2;
  radicle_papyrus_alias_script_input none{};
  none.quest = "Q";
  none.alias_id = 2;
  const radicle_papyrus_alias_script_input aliases[] = {plain, none};

  radicle_papyrus_alias_attach_report report{};
  ASSERT_EQ(radicle_papyrus_lifecycle_attach_aliases(lifecycle_, aliases, 2, &report), RADICLE_STATUS_OK);
  EXPECT_EQ(report.attached, 1);
  EXPECT_EQ(report.skipped, 1);
  EXPECT_EQ(report.natives, 1);
  EXPECT_EQ(report.objectives, 2);
  radicle_papyrus_alias_attach_report_destroy(&report);
  EXPECT_EQ(radicle_papyrus_lifecycle_objective(lifecycle_, "Q", 1, 4), 1);
  EXPECT_EQ(radicle_papyrus_lifecycle_objective(lifecycle_, "Q", 1, 3), -1);
  uint64_t instance = 0;
  EXPECT_EQ(radicle_papyrus_lifecycle_alias_instance(lifecycle_, "Q", 1, &instance), 1);
  EXPECT_EQ(radicle_papyrus_lifecycle_alias_instance(lifecycle_, "Q", 2, &instance), 0);

  radicle_papyrus_actor_alias_input bound{};
  bound.alias.quest = "Q";
  bound.alias.alias_id = 7;
  bound.alias.script = "Plain";
  bound.bound = 1;
  bound.target = "Actor:0A";
  radicle_papyrus_actor_alias_input unbound{};
  unbound.alias.quest = "Q";
  unbound.alias.alias_id = 8;
  unbound.alias.script = "Plain";
  const radicle_papyrus_actor_alias_input actors[] = {bound, unbound};
  radicle_papyrus_actor_bind_report bind{};
  ASSERT_EQ(radicle_papyrus_lifecycle_bind_actors(lifecycle_, actors, 2, &bind), RADICLE_STATUS_OK);
  EXPECT_EQ(bind.bound, 1);
  EXPECT_EQ(bind.unbound, 1);
  EXPECT_EQ(bind.attached, 1);
  radicle_papyrus_actor_bind_report_destroy(&bind);

  int32_t cleared = 0;
  ASSERT_EQ(radicle_papyrus_lifecycle_clear_alias(lifecycle_, "Q", 1, &cleared), RADICLE_STATUS_OK);
  EXPECT_EQ(cleared, 1);
  ASSERT_EQ(radicle_papyrus_lifecycle_clear_quest_aliases(lifecycle_, "Q", &cleared), RADICLE_STATUS_OK);
  EXPECT_EQ(cleared, 1);
}

// Detects: fan-out that must deliver arguments and report per-script outcomes, and park state that must gate delivery.
TEST_F(CApiLifecycleTest, FanOutDeliversWithArgumentsAndHonoursParking) {
  const char* scripts[] = {"Listener"};
  const radicle_papyrus_quest_startup_input input = quest("QA", scripts, 1);
  radicle_papyrus_quest_startup_result started{};
  ASSERT_EQ(radicle_papyrus_lifecycle_start(lifecycle_, &input, 1, &started), RADICLE_STATUS_OK);
  radicle_papyrus_quest_startup_result_destroy(&started);

  radicle_papyrus_value* amount = nullptr;
  ASSERT_EQ(radicle_papyrus_value_int(7, &amount), RADICLE_STATUS_OK);
  const radicle_papyrus_value* args[] = {amount};

  radicle_papyrus_fanout_report report{};
  ASSERT_EQ(radicle_papyrus_runtime_fan_out_event(runtime_, RADICLE_PAPYRUS_OWNER_FORM, "QA", "", "Actor.OnDeath",
                                                  args, 1, &report),
            RADICLE_STATUS_OK);
  EXPECT_EQ(report.delivered, 1);
  ASSERT_EQ(report.count, 1u);
  EXPECT_STREQ(report.handler, "::remote_Actor_OnDeath");
  EXPECT_STREQ(report.outcomes[0].script, "Listener");
  EXPECT_EQ(report.outcomes[0].result, RADICLE_PAPYRUS_FANOUT_DELIVERED);
  const uint64_t instance = report.outcomes[0].instance;
  radicle_papyrus_fanout_report_destroy(&report);

  radicle_papyrus_step_result step{};
  ASSERT_EQ(radicle_papyrus_runtime_step(runtime_, 64, &step), RADICLE_STATUS_OK);
  EXPECT_EQ(step.completed, 1);
  radicle_papyrus_value* seen = nullptr;
  ASSERT_EQ(radicle_papyrus_runtime_get_variable(runtime_, instance, "seen", &seen), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_papyrus_value_int_of(seen), 7);
  radicle_papyrus_value_destroy(seen);

  ASSERT_EQ(radicle_papyrus_runtime_park_owner(runtime_, RADICLE_PAPYRUS_OWNER_FORM, "QA", "", 1), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_papyrus_runtime_broadcast_event(runtime_, "Actor.OnDeath", args, 1, &report), RADICLE_STATUS_OK);
  EXPECT_EQ(report.skipped_parked, 1);
  EXPECT_EQ(report.delivered, 0);
  radicle_papyrus_fanout_report_destroy(&report);

  gate_.blocked = "event.Actor.OnDeath";
  ASSERT_EQ(radicle_papyrus_runtime_park_owner(runtime_, RADICLE_PAPYRUS_OWNER_FORM, "QA", "", 0), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_papyrus_runtime_broadcast_event(runtime_, "Actor.OnDeath", args, 1, &report), RADICLE_STATUS_OK);
  EXPECT_EQ(report.refused, 1);
  radicle_papyrus_fanout_report_destroy(&report);
  radicle_papyrus_value_destroy(amount);
}

// Detects: missing handles and null arguments that must be refused instead of dereferenced.
TEST_F(CApiLifecycleTest, MissingHandlesAreRefused) {
  radicle_papyrus_lifecycle_handle* none = nullptr;
  EXPECT_EQ(radicle_papyrus_lifecycle_create(nullptr, &none), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(none, nullptr);
  radicle_papyrus_quest_startup_result result{};
  EXPECT_EQ(radicle_papyrus_lifecycle_start(nullptr, nullptr, 0, &result), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_papyrus_fanout_report report{};
  EXPECT_EQ(radicle_papyrus_runtime_broadcast_event(runtime_, nullptr, nullptr, 0, &report),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_papyrus_runtime_fan_out_event(runtime_, RADICLE_PAPYRUS_OWNER_FORM, nullptr, "", "OnHit", nullptr, 0,
                                                  &report),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_papyrus_lifecycle_is_started(nullptr, "QA"), 0);
}

TEST_F(CApiLifecycleTest, RejectsEmptyOwnersForFanoutAndParking) {
  radicle_papyrus_fanout_report report{};
  EXPECT_EQ(radicle_papyrus_runtime_fan_out_event(runtime_, RADICLE_PAPYRUS_OWNER_FORM, "", nullptr, "OnInit", nullptr, 0, &report), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_papyrus_runtime_park_owner(runtime_, RADICLE_PAPYRUS_OWNER_PLACED_REFERENCE, "base", "", 1), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_papyrus_runtime_park_owner(runtime_, RADICLE_PAPYRUS_OWNER_DYNAMIC_REFERENCE, "base", nullptr, 1), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(CApiLifecycleTest, RejectsMalformedNumericOwnerDiscriminators) {
  EXPECT_EQ(radicle_papyrus_runtime_park_owner(runtime_, RADICLE_PAPYRUS_OWNER_QUEST_ALIAS, "base", "abc", 1),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_papyrus_runtime_park_owner(runtime_, RADICLE_PAPYRUS_OWNER_QUEST_ALIAS, "base", "", 1),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_papyrus_runtime_park_owner(runtime_, RADICLE_PAPYRUS_OWNER_QUEST_ALIAS, "base", nullptr, 1),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_papyrus_runtime_park_owner(runtime_, RADICLE_PAPYRUS_OWNER_QUEST_ALIAS, "base", "99999999999", 1),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_papyrus_runtime_park_owner(runtime_, RADICLE_PAPYRUS_OWNER_RUNTIME_INSTANCE, "base", "12abc", 1),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_papyrus_runtime_park_owner(runtime_, RADICLE_PAPYRUS_OWNER_RUNTIME_INSTANCE, "base",
                                               "99999999999999999999", 1),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_papyrus_runtime_park_owner(runtime_, RADICLE_PAPYRUS_OWNER_QUEST_ALIAS, "base", "42", 1),
            RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_papyrus_runtime_park_owner(runtime_, RADICLE_PAPYRUS_OWNER_RUNTIME_INSTANCE, "base", "42", 1),
            RADICLE_STATUS_OK);
}

TEST_F(CApiLifecycleTest, RejectsNullNestedArraysWithNonZeroCount) {
  radicle_papyrus_quest_startup_input badScripts{};
  badScripts.quest = "QBad";
  badScripts.script_count = 1;
  radicle_papyrus_quest_startup_plan plan{};
  EXPECT_EQ(radicle_papyrus_lifecycle_preflight(lifecycle_, &badScripts, 1, &plan), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_papyrus_quest_startup_result startResult{};
  EXPECT_EQ(radicle_papyrus_lifecycle_start(lifecycle_, &badScripts, 1, &startResult), RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_papyrus_quest_startup_input badUnsupported{};
  badUnsupported.quest = "QBad";
  badUnsupported.unsupported_count = 1;
  EXPECT_EQ(radicle_papyrus_lifecycle_preflight(lifecycle_, &badUnsupported, 1, &plan),
            RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_papyrus_quest_startup_input badProps{};
  badProps.quest = "QBad";
  badProps.property_count = 1;
  EXPECT_EQ(radicle_papyrus_lifecycle_start(lifecycle_, &badProps, 1, &startResult), RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_papyrus_alias_script_input badAliasProps{};
  badAliasProps.quest = "QBad";
  badAliasProps.property_count = 1;
  radicle_papyrus_alias_attach_report attachReport{};
  EXPECT_EQ(radicle_papyrus_lifecycle_attach_aliases(lifecycle_, &badAliasProps, 1, &attachReport),
            RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_papyrus_alias_script_input badAliasObjectives{};
  badAliasObjectives.quest = "QBad";
  badAliasObjectives.objective_count = 1;
  EXPECT_EQ(radicle_papyrus_lifecycle_attach_aliases(lifecycle_, &badAliasObjectives, 1, &attachReport),
            RADICLE_STATUS_INVALID_ARGUMENT);

  radicle_papyrus_actor_alias_input badActor{};
  badActor.alias = badAliasObjectives;
  badActor.bound = 1;
  radicle_papyrus_actor_bind_report bindReport{};
  EXPECT_EQ(radicle_papyrus_lifecycle_bind_actors(lifecycle_, &badActor, 1, &bindReport),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(CApiLifecycleTest, CallbackExceptionReturnsInternalErrorAcrossCBoundary) {
  gate_.throws = true;
  const char* scripts[] = {"Plain"};
  auto input = quest("QB", scripts, 1);
  input.fragments = 3;
  radicle_papyrus_quest_startup_plan plan{};
  EXPECT_EQ(radicle_papyrus_lifecycle_preflight(lifecycle_, &input, 1, &plan), RADICLE_STATUS_INTERNAL_ERROR);
  EXPECT_NE(std::strstr(radicle_last_error(), "planning quest startup"), nullptr);
  EXPECT_EQ(plan.report, nullptr);
  radicle_papyrus_quest_startup_plan_destroy(&plan);
  radicle_papyrus_quest_startup_result result{};
  EXPECT_EQ(radicle_papyrus_lifecycle_start(lifecycle_, &input, 1, &result), RADICLE_STATUS_INTERNAL_ERROR);
  EXPECT_NE(std::strstr(radicle_last_error(), "starting quests"), nullptr);
  radicle_papyrus_quest_startup_result_destroy(&result);
  EXPECT_EQ(radicle_papyrus_lifecycle_is_started(lifecycle_, "QB"), 0);
  gate_.throws = false;
  EXPECT_EQ(radicle_papyrus_lifecycle_preflight(lifecycle_, &input, 1, &plan), RADICLE_STATUS_OK);
  radicle_papyrus_quest_startup_plan_destroy(&plan);
}

TEST_F(CApiLifecycleTest, GetterGuardsKeepStartedQuestReadableAfterGateException) {
  const char* scripts[] = {"Plain", "Listener"};
  const radicle_papyrus_quest_startup_input started = quest("QA", scripts, 2);
  radicle_papyrus_quest_startup_result result{};
  ASSERT_EQ(radicle_papyrus_lifecycle_start(lifecycle_, &started, 1, &result), RADICLE_STATUS_OK);
  radicle_papyrus_quest_startup_result_destroy(&result);

  gate_.throws = true;
  auto blocked = quest("QB", scripts, 1);
  blocked.fragments = 3;
  EXPECT_EQ(radicle_papyrus_lifecycle_start(lifecycle_, &blocked, 1, &result), RADICLE_STATUS_INTERNAL_ERROR);
  radicle_papyrus_quest_startup_result_destroy(&result);
  gate_.throws = false;

  EXPECT_EQ(radicle_papyrus_lifecycle_is_started(lifecycle_, "QA"), 1);
  EXPECT_EQ(radicle_papyrus_lifecycle_instance_count(lifecycle_, "QA"), 2u);
  EXPECT_STREQ(radicle_last_error(), "");
}

#ifdef FO4_TEST_HOOKS
TEST_F(CApiLifecycleTest, LifecycleGetterFaultMapsToErrorSentinel) {
  constexpr const char kFault[] = "\xff" "FO4_LIFECYCLE_GETTER_FAULT";
  uint64_t instance = 7;
  EXPECT_EQ(radicle_papyrus_lifecycle_is_started(lifecycle_, kFault), -1);
  EXPECT_NE(std::strstr(radicle_last_error(), "lifecycle getter fault"), nullptr);
  EXPECT_EQ(radicle_papyrus_lifecycle_instance_count(lifecycle_, kFault), static_cast<size_t>(-1));
  EXPECT_NE(std::strstr(radicle_last_error(), "lifecycle getter fault"), nullptr);
  EXPECT_EQ(radicle_papyrus_lifecycle_instance_at(lifecycle_, kFault, 0, &instance), -1);
  EXPECT_EQ(instance, 0u);
  EXPECT_NE(std::strstr(radicle_last_error(), "lifecycle getter fault"), nullptr);
  EXPECT_EQ(radicle_papyrus_lifecycle_alias_instance(lifecycle_, kFault, 1, &instance), -1);
  EXPECT_EQ(instance, 0u);
  EXPECT_EQ(radicle_papyrus_lifecycle_objective(lifecycle_, kFault, 1, 0), -2);
  EXPECT_NE(std::strstr(radicle_last_error(), "lifecycle getter fault"), nullptr);
  EXPECT_EQ(radicle_papyrus_lifecycle_is_started(lifecycle_, "Nope"), 0);
  EXPECT_STREQ(radicle_last_error(), "");
}
#endif

TEST_F(CApiLifecycleTest, GettersReportAbsentWithoutErrorForUnknownQuest) {
  uint64_t instance = 7;
  EXPECT_EQ(radicle_papyrus_lifecycle_is_started(lifecycle_, "Nope"), 0);
  EXPECT_EQ(radicle_papyrus_lifecycle_instance_count(lifecycle_, "Nope"), 0u);
  EXPECT_EQ(radicle_papyrus_lifecycle_instance_at(lifecycle_, "Nope", 0, &instance), 0);
  EXPECT_EQ(instance, 0u);
  EXPECT_EQ(radicle_papyrus_lifecycle_alias_instance(lifecycle_, "Nope", 1, &instance), 0);
  EXPECT_EQ(radicle_papyrus_lifecycle_objective(lifecycle_, "Nope", 1, 0), -1);
  EXPECT_STREQ(radicle_last_error(), "");
}

}  // namespace
}  // namespace part_test_c_api_papyrus_lifecycle

namespace part_test_c_api_papyrus_attach_remote {
namespace {

using fo4::pex::PexFile;
using fo4::pex::PexObject;

class CApiAttachRemoteTest : public ::testing::Test {
 protected:
  void SetUp() override {
    PexFile model;
    model.majorVersion = 3;
    model.minorVersion = 9;
    model.gameId = 2;
    model.sourceFileName = "Actor.psc";
    PexObject actor;
    actor.name = "Actor";
    actor.autoStateName = "";
    model.objects.push_back(std::move(actor));
    model.rebuildStringTable();
    const std::vector<std::uint8_t> bytes = model.toBytes();
    ASSERT_EQ(radicle_pex_parse(bytes.data(), bytes.size(), &pex_), RADICLE_STATUS_OK);
    ASSERT_EQ(radicle_papyrus_runtime_create(nullptr, &runtime_), RADICLE_STATUS_OK);
    ASSERT_EQ(radicle_papyrus_runtime_add_pex(runtime_, pex_), RADICLE_STATUS_OK);
  }

  void TearDown() override {
    radicle_papyrus_runtime_destroy(runtime_);
    radicle_pex_destroy(pex_);
  }

  uint64_t attachPlain(const char* base) {
    uint64_t instance = 0;
    EXPECT_EQ(radicle_papyrus_runtime_attach(runtime_, "Actor", RADICLE_PAPYRUS_OWNER_FORM, base, "", &instance),
              RADICLE_STATUS_OK);
    return instance;
  }

  radicle_pex* pex_{nullptr};
  radicle_papyrus_runtime* runtime_{nullptr};
};

TEST_F(CApiAttachRemoteTest, AttachWithPropertiesStoresEveryValueAndReadsThemBack) {
  radicle_papyrus_value* count = nullptr;
  radicle_papyrus_value* label = nullptr;
  ASSERT_EQ(radicle_papyrus_value_int(5, &count), RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_papyrus_value_string("a", 1, &label), RADICLE_STATUS_OK);
  const char* names[] = {"Count", "Label"};
  const radicle_papyrus_value* values[] = {count, label};
  uint64_t instance = 0;
  ASSERT_EQ(radicle_papyrus_runtime_attach_with_properties(runtime_, "Actor", RADICLE_PAPYRUS_OWNER_FORM,
                                                           "000800:Actor.esp", "", names, values, 2, &instance),
            RADICLE_STATUS_OK);
  EXPECT_NE(instance, 0u);
  radicle_papyrus_value_destroy(count);
  radicle_papyrus_value_destroy(label);

  radicle_papyrus_value* read = nullptr;
  ASSERT_EQ(radicle_papyrus_runtime_get_property(runtime_, instance, "COUNT", &read), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_papyrus_value_int_of(read), 5);
  radicle_papyrus_value_destroy(read);
  ASSERT_EQ(radicle_papyrus_runtime_get_property(runtime_, instance, "label", &read), RADICLE_STATUS_OK);
  EXPECT_STREQ(radicle_papyrus_value_text(read), "a");
  radicle_papyrus_value_destroy(read);
  EXPECT_EQ(radicle_papyrus_runtime_get_property(runtime_, instance, "Missing", &read), RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(read, nullptr);
}

TEST_F(CApiAttachRemoteTest, ABadPropertyRefusesTheWholeAttachAndLeavesNothingBehind) {
  radicle_papyrus_value* one = nullptr;
  ASSERT_EQ(radicle_papyrus_value_int(1, &one), RADICLE_STATUS_OK);
  uint64_t instance = 99;

  const char* duplicate[] = {"Count", "COUNT"};
  const radicle_papyrus_value* twice[] = {one, one};
  EXPECT_EQ(radicle_papyrus_runtime_attach_with_properties(runtime_, "Actor", RADICLE_PAPYRUS_OWNER_FORM,
                                                           "000800:Actor.esp", "", duplicate, twice, 2, &instance),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(instance, 0u);

  const char* blank[] = {"Count", " "};
  EXPECT_EQ(radicle_papyrus_runtime_attach_with_properties(runtime_, "Actor", RADICLE_PAPYRUS_OWNER_FORM,
                                                           "000800:Actor.esp", "", blank, twice, 2, &instance),
            RADICLE_STATUS_INVALID_ARGUMENT);

  const char* withNull[] = {"Count", nullptr};
  EXPECT_EQ(radicle_papyrus_runtime_attach_with_properties(runtime_, "Actor", RADICLE_PAPYRUS_OWNER_FORM,
                                                           "000800:Actor.esp", "", withNull, twice, 2, &instance),
            RADICLE_STATUS_INVALID_ARGUMENT);

  const radicle_papyrus_value* nullValue[] = {one, nullptr};
  EXPECT_EQ(radicle_papyrus_runtime_attach_with_properties(runtime_, "Actor", RADICLE_PAPYRUS_OWNER_FORM,
                                                           "000800:Actor.esp", "", duplicate, nullValue, 2, &instance),
            RADICLE_STATUS_INVALID_ARGUMENT);

  EXPECT_EQ(radicle_papyrus_runtime_attach_with_properties(runtime_, "Nothing", RADICLE_PAPYRUS_OWNER_FORM,
                                                           "000800:Actor.esp", "", nullptr, nullptr, 0, &instance),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_papyrus_runtime_attach_with_properties(runtime_, "Actor", RADICLE_PAPYRUS_OWNER_FORM, "", "",
                                                           nullptr, nullptr, 0, &instance),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_papyrus_runtime_attach_with_properties(runtime_, "Actor", RADICLE_PAPYRUS_OWNER_FORM,
                                                           "000800:Actor.esp", "", duplicate, nullptr, 2, &instance),
            RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_papyrus_value_destroy(one);

  EXPECT_EQ(attachPlain("000800:Actor.esp"), 1u);
}

TEST_F(CApiAttachRemoteTest, RemoteEventsRegisterMatchUnregisterAndListTheirTargets) {
  const uint64_t first = attachPlain("000800:Actor.esp");
  const uint64_t second = attachPlain("000900:Actor.esp");
  int64_t firstHandle = 0;
  int64_t secondHandle = 0;
  ASSERT_EQ(radicle_papyrus_runtime_register_remote_event(runtime_, first, RADICLE_PAPYRUS_OWNER_FORM,
                                                          "000801:Quests.esp", "", "Quest.OnStageSet", &firstHandle),
            RADICLE_STATUS_OK);
  ASSERT_EQ(radicle_papyrus_runtime_register_remote_event(runtime_, second, RADICLE_PAPYRUS_OWNER_FORM,
                                                          "000801:Quests.esp", "", "quest.onstageset", &secondHandle),
            RADICLE_STATUS_OK);
  int64_t otherHandle = 0;
  ASSERT_EQ(radicle_papyrus_runtime_register_remote_event(runtime_, first, RADICLE_PAPYRUS_OWNER_DYNAMIC_REFERENCE,
                                                          "000801:Quests.esp", "token", "Quest.OnStageSet",
                                                          &otherHandle),
            RADICLE_STATUS_OK);
  int64_t customHandle = 0;
  ASSERT_EQ(radicle_papyrus_runtime_register_custom_event(runtime_, first, "Quest.OnStageSet", &customHandle),
            RADICLE_STATUS_OK);

  size_t count = 99;
  ASSERT_EQ(radicle_papyrus_runtime_match_remote_event(runtime_, RADICLE_PAPYRUS_OWNER_FORM, "000801:Quests.esp", "",
                                                       "QUEST.ONSTAGESET", nullptr, nullptr, 0, &count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(count, 2u);
  int64_t handles[1] = {0};
  uint64_t instances[1] = {0};
  ASSERT_EQ(radicle_papyrus_runtime_match_remote_event(runtime_, RADICLE_PAPYRUS_OWNER_FORM, "000801:Quests.esp", "",
                                                       "Quest.OnStageSet", handles, instances, 1, &count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(count, 2u);
  EXPECT_EQ(handles[0], firstHandle);
  EXPECT_EQ(instances[0], first);

  int64_t both[4] = {0};
  uint64_t owners[4] = {0};
  ASSERT_EQ(radicle_papyrus_runtime_match_remote_event(runtime_, RADICLE_PAPYRUS_OWNER_FORM, "000801:Quests.esp", "",
                                                       "Quest.OnStageSet", both, owners, 4, &count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(both[1], secondHandle);
  EXPECT_EQ(owners[1], second);

  int32_t removed = 0;
  ASSERT_EQ(radicle_papyrus_runtime_unregister(runtime_, firstHandle, &removed), RADICLE_STATUS_OK);
  EXPECT_EQ(removed, 1);
  ASSERT_EQ(radicle_papyrus_runtime_match_remote_event(runtime_, RADICLE_PAPYRUS_OWNER_FORM, "000801:Quests.esp", "",
                                                       "Quest.OnStageSet", nullptr, nullptr, 0, &count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(count, 1u);
  (void)otherHandle;
  (void)customHandle;

  EXPECT_EQ(radicle_papyrus_runtime_detach(runtime_, second), 1);
  ASSERT_EQ(radicle_papyrus_runtime_match_remote_event(runtime_, RADICLE_PAPYRUS_OWNER_FORM, "000801:Quests.esp", "",
                                                       "Quest.OnStageSet", nullptr, nullptr, 0, &count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
}

TEST_F(CApiAttachRemoteTest, InvalidRemoteArgumentsAreRefusedAndRegisterNothing) {
  const uint64_t instance = attachPlain("000800:Actor.esp");
  int64_t handle = 7;
  EXPECT_EQ(radicle_papyrus_runtime_register_remote_event(runtime_, instance, RADICLE_PAPYRUS_OWNER_FORM, "", "",
                                                          "Quest.OnStageSet", &handle),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(handle, 0);
  EXPECT_EQ(radicle_papyrus_runtime_register_remote_event(runtime_, instance, RADICLE_PAPYRUS_OWNER_FORM,
                                                          "000801:Quests.esp", "", " ", &handle),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_papyrus_runtime_register_remote_event(runtime_, 999, RADICLE_PAPYRUS_OWNER_FORM,
                                                          "000801:Quests.esp", "", "Quest.OnStageSet", &handle),
            RADICLE_STATUS_NOT_FOUND);
  EXPECT_EQ(radicle_papyrus_runtime_register_remote_event(runtime_, instance, RADICLE_PAPYRUS_OWNER_PLACED_REFERENCE,
                                                          "000801:Quests.esp", "", "Quest.OnStageSet", &handle),
            RADICLE_STATUS_INVALID_ARGUMENT);
  size_t count = 5;
  ASSERT_EQ(radicle_papyrus_runtime_match_remote_event(runtime_, RADICLE_PAPYRUS_OWNER_FORM, "000801:Quests.esp", "",
                                                       "Quest.OnStageSet", nullptr, nullptr, 0, &count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_papyrus_runtime_match_remote_event(runtime_, RADICLE_PAPYRUS_OWNER_FORM, "000801:Quests.esp", "",
                                                       "Quest.OnStageSet", nullptr, nullptr, 1, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST_F(CApiAttachRemoteTest, RemoteRegistrationsRoundTripThroughTheSaveState) {
  const uint64_t instance = attachPlain("000800:Actor.esp");
  int64_t handle = 0;
  ASSERT_EQ(radicle_papyrus_runtime_register_remote_event(runtime_, instance, RADICLE_PAPYRUS_OWNER_FORM,
                                                          "000801:Quests.esp", "", "Quest.OnStageSet", &handle),
            RADICLE_STATUS_OK);
  char* json = nullptr;
  char* digest = nullptr;
  ASSERT_EQ(radicle_papyrus_save_capture(runtime_, &json, &digest), RADICLE_STATUS_OK);
  const std::string text(json);
  EXPECT_NE(text.find("\"kind\": \"RemoteEvent\""), std::string::npos);
  EXPECT_NE(text.find("\"source\": \"form:000801:Quests.esp#\""), std::string::npos);

  char* report = nullptr;
  int32_t resumed = -1;
  int32_t rejected = -1;
  ASSERT_EQ(radicle_papyrus_save_restore(json, nullptr, nullptr, 0, &report, &resumed, &rejected), RADICLE_STATUS_OK);
  EXPECT_NE(std::string(report).find("registrations=1"), std::string::npos);

  radicle_papyrus_string_free(report);
  report = nullptr;

  std::string stripped = text;
  const std::string marker = "\"source\": \"form:000801:Quests.esp#\"";
  stripped.replace(stripped.find(marker), marker.size(), "\"source\": \"\"");
  EXPECT_EQ(radicle_papyrus_save_restore(stripped.c_str(), nullptr, nullptr, 0, &report, &resumed, &rejected),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(report, nullptr);
  radicle_papyrus_string_free(json);
  radicle_papyrus_string_free(digest);
}

}  // namespace
}  // namespace part_test_c_api_papyrus_attach_remote
