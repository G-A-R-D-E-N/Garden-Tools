#include <gtest/gtest.h>
#include "fo4/papyrus/quest_rules.hpp"
#include "fo4/papyrus/runtime.hpp"
#include "fo4/papyrus/value.hpp"
#include "papyrus_test_helpers.hpp"
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_papyrus_quest_lifecycle {
namespace {

using fo4::papyrus::ActorAliasInput;
using fo4::papyrus::ActorBindState;
using fo4::papyrus::AliasAttachState;
using fo4::papyrus::AliasScriptInput;
using fo4::papyrus::Lifecycle;
using fo4::papyrus::OwnerId;
using fo4::papyrus::QuestLifecycle;
using fo4::papyrus::QuestStartupInput;
using fo4::papyrus::QuestStartupProperty;
using fo4::papyrus::QuestStartupState;
using fo4::papyrus::Runtime;
using fo4::papyrus::VmadValueShape;
using fo4::pex::PexFile;
using fo4::pex::PexFunction;
using fo4::pex::PexInstruction;
using fo4::pex::PexObject;
using fo4::pex::PexState;
using fo4::pex::PexValue;
using fo4::pex::PexValueType;

using fo4::papyrus_test_helpers::opcodeOf;

using fo4::papyrus_test_helpers::id;

using fo4::papyrus_test_helpers::literal;

using fo4::papyrus_test_helpers::ins;

PexObject script(std::string name, std::vector<PexInstruction> onInit, std::string parent = std::string()) {
  PexFunction function;
  function.name = "OnInit";
  function.returnType = "None";
  function.instructions = std::move(onInit);
  PexState entry;
  entry.name = "";
  entry.functions.push_back(std::move(function));
  PexObject object;
  object.name = std::move(name);
  object.parentClassName = std::move(parent);
  object.autoStateName = "";
  object.states.push_back(std::move(entry));
  return object;
}

std::vector<PexInstruction> doNothing() { return {ins("return", {id("::NoneVar")})}; }

VmadValueShape intProperty(std::string name, std::int64_t number) {
  VmadValueShape shape;
  shape.name = std::move(name);
  shape.type = "int";
  shape.integer = number;
  return shape;
}

class LifecycleTest : public ::testing::Test {
 protected:
  void SetUp() override {
    scripts_.push_back(script("Reader", {ins("propget", {id("Count"), id("self"), id("result")}),
                                         ins("return", {id("::NoneVar")})}));
    scripts_.push_back(script("Plain", doNothing()));
    scripts_.push_back(script("Second", doNothing()));
    scripts_.push_back(script("Boom", {ins("callstatic", {literal("Missing"), literal("Boom"), id("::nonevar")}),
                                       ins("return", {id("::NoneVar")})}));
    scripts_.push_back(script("Orphan", doNothing(), "NotLoaded"));
    std::vector<const PexObject*> pointers;
    for (const PexObject& object : scripts_) pointers.push_back(&object);
    runtime_ = std::make_unique<Runtime>(std::move(pointers));
  }

  void gateOff(const std::string& blocked) {
    lifecycle_ = std::make_unique<QuestLifecycle>(*runtime_, [blocked](std::string_view key) { return key != blocked; });
  }

  QuestLifecycle& lifecycle() {
    if (!lifecycle_) lifecycle_ = std::make_unique<QuestLifecycle>(*runtime_, nullptr);
    return *lifecycle_;
  }

  static QuestStartupInput quest(std::string key, std::vector<std::string> scripts) {
    QuestStartupInput input;
    input.quest = std::move(key);
    input.scripts = std::move(scripts);
    return input;
  }

  std::vector<PexObject> scripts_;
  std::unique_ptr<Runtime> runtime_;
  std::unique_ptr<QuestLifecycle> lifecycle_;
};

// Detects: quest properties that must be bound before OnInit, so OnInit never reads an unset property.
TEST_F(LifecycleTest, QuestPropertiesAreBoundBeforeOnInitRuns) {
  QuestStartupInput input = quest("000800:Quest.esp", {"Reader"});
  input.properties.push_back(QuestStartupProperty{"Reader", intProperty("Count", 5)});

  const auto result = lifecycle().start({input});

  ASSERT_TRUE(result.applied);
  EXPECT_EQ(result.started, 1);
  EXPECT_EQ(result.attachedScripts, 1);
  const auto instances = lifecycle().instancesFor("000800:Quest.esp");
  ASSERT_EQ(instances.size(), 1u);
  EXPECT_EQ(runtime_->lifecycle(instances[0]), Lifecycle::Ready);
  const auto seen = runtime_->instanceVariable(instances[0], "result");
  ASSERT_TRUE(seen.has_value());
  EXPECT_EQ(seen->integer, 5);
}

// Detects: a batch that must attach nothing while any quest in it is blocked by the gate.
TEST_F(LifecycleTest, ABlockedQuestKeepsTheWholeBatchFromAttaching) {
  gateOff("quest.runtime.fragment_dispatch_timing");
  QuestStartupInput fragmented = quest("QB", {"Plain"});
  fragmented.fragments = 2;

  const auto plan = lifecycle().preflight({quest("QA", {"Plain"}), fragmented});
  const auto result = lifecycle().start({quest("QA", {"Plain"}), fragmented});

  EXPECT_FALSE(plan.canApply());
  EXPECT_EQ(plan.ready, 1);
  EXPECT_EQ(plan.blocked, 1);
  EXPECT_EQ(plan.outcomes[1].state, QuestStartupState::Blocked);
  EXPECT_FALSE(result.applied);
  ASSERT_EQ(result.reasons.size(), 1u);
  EXPECT_EQ(result.reasons[0], "QB: the dispatch timing of stage fragments is unproven");
  EXPECT_TRUE(lifecycle().instancesFor("QA").empty());
  EXPECT_FALSE(lifecycle().isStarted("QA"));
  EXPECT_EQ(lifecycle().counters().blocked, 1);
  EXPECT_EQ(lifecycle().counters().approximations, 1);
  EXPECT_EQ(plan.digest().size(), 64u);
}

// Detects: script defects that must refuse the batch before any quest attaches.
TEST_F(LifecycleTest, ScriptDefectsRefuseTheBatchWithNothingAttached) {
  const auto missing = lifecycle().start({quest("QA", {"Plain"}), quest("QB", {"Nope"})});
  ASSERT_FALSE(missing.applied);
  ASSERT_EQ(missing.reasons.size(), 1u);
  EXPECT_EQ(missing.reasons[0], "missing script Nope");

  const auto orphan = lifecycle().start({quest("QA", {"Plain"}), quest("QC", {"Orphan"})});
  ASSERT_FALSE(orphan.applied);
  ASSERT_EQ(orphan.reasons.size(), 1u);
  EXPECT_EQ(orphan.reasons[0], "QC: missing or cyclic parent chain in a quest script");

  QuestStartupInput textless = quest("QD", {"Reader"});
  VmadValueShape noText;
  noText.name = "Label";
  noText.type = "string";
  textless.properties.push_back(QuestStartupProperty{"Reader", noText});
  const auto bad = lifecycle().start({quest("QA", {"Plain"}), textless});
  ASSERT_FALSE(bad.applied);
  EXPECT_EQ(bad.reasons[0], "QD: a string property carried no value");

  EXPECT_TRUE(lifecycle().instancesFor("QA").empty());
  EXPECT_TRUE(runtime_->instancesForOwner(OwnerId::forForm("QA")).empty());
}

// Detects: scripted quests that must be refused while the OnInit barrier is unproven.
TEST_F(LifecycleTest, AnUnprovenOnInitBarrierRefusesScriptedQuests) {
  gateOff("vm.lifecycle.oninit_barrier");

  const auto result = lifecycle().start({quest("QA", {"Plain"})});

  EXPECT_FALSE(result.applied);
  ASSERT_EQ(result.reasons.size(), 1u);
  EXPECT_EQ(result.reasons[0], "QA: vm.lifecycle.oninit_barrier: the OnInit barrier is unproven");
  EXPECT_TRUE(lifecycle().instancesFor("QA").empty());
}

// Detects: duplicate quests that must block, and started or disabled quests that must be skipped.
TEST_F(LifecycleTest, DuplicatesBlockWhileStartedAndDisabledQuestsAreSkipped) {
  const auto duplicate = lifecycle().preflight({quest("QA", {"Plain"}), quest("QA", {"Plain"})});
  EXPECT_EQ(duplicate.blocked, 2);
  EXPECT_EQ(duplicate.outcomes[0].reason, "duplicate quest inputs are unsupported");

  ASSERT_TRUE(lifecycle().start({quest("QA", {"Plain"})}).applied);
  QuestStartupInput disabled = quest("QB", {"Plain"});
  disabled.startGameEnabled = false;

  const auto again = lifecycle().start({quest("QA", {"Plain"}), disabled});

  EXPECT_TRUE(again.applied);
  EXPECT_EQ(again.started, 0);
  EXPECT_EQ(lifecycle().counters().skipped, 2);
  EXPECT_EQ(lifecycle().instancesFor("QA").size(), 1u);
  EXPECT_FALSE(lifecycle().isStarted("QB"));
}

// Detects: a failed OnInit that must stay memoised until stop clears it.
TEST_F(LifecycleTest, AFailedOnInitIsMemoisedUntilTheQuestIsStopped) {
  const auto result = lifecycle().start({quest("QBoom", {"Boom"})});

  ASSERT_FALSE(result.applied);
  ASSERT_EQ(result.reasons.size(), 1u);
  EXPECT_EQ(result.reasons[0].rfind("QBoom Boom: ", 0), 0u);
  EXPECT_FALSE(lifecycle().isStarted("QBoom"));
  const auto memo = lifecycle().preflight({quest("QBoom", {"Plain"})});
  EXPECT_EQ(memo.blocked, 1);

  EXPECT_FALSE(lifecycle().stop("QBoom"));
  EXPECT_EQ(lifecycle().preflight({quest("QBoom", {"Plain"})}).ready, 1);
  EXPECT_TRUE(lifecycle().start({quest("QBoom", {"Plain"})}).applied);
}

// Detects: stop that must detach the quest scripts and allow a restart.
TEST_F(LifecycleTest, StopDetachesTheScriptsAndAllowsARestart) {
  ASSERT_TRUE(lifecycle().start({quest("QA", {"Plain", "Second"})}).applied);
  const auto first = lifecycle().instancesFor("QA");
  ASSERT_EQ(first.size(), 2u);

  EXPECT_TRUE(lifecycle().stop("QA"));

  EXPECT_FALSE(lifecycle().isStarted("QA"));
  EXPECT_TRUE(lifecycle().instancesFor("QA").empty());
  EXPECT_TRUE(runtime_->instanceDetached(first[0]));
  EXPECT_TRUE(runtime_->instanceDetached(first[1]));
  EXPECT_FALSE(lifecycle().stop("QA"));
  ASSERT_TRUE(lifecycle().start({quest("QA", {"Plain", "Second"})}).applied);
  EXPECT_NE(lifecycle().instancesFor("QA")[0], first[0]);
}

// Detects: alias attach counts, ordering and refusal reasons that must match the verified GE alias runtime.
TEST_F(LifecycleTest, AliasScriptsAttachInKeyOrderWithCountedRefusals) {
  AliasScriptInput plain{"Q", 2, std::string("Plain"), {}, {3, 1, 3}};
  AliasScriptInput none{"Q", 1, std::nullopt, {}, {}};
  AliasScriptInput missing{"Q", 5, std::string("Nope"), {}, {}};
  AliasScriptInput counted{"Q", 3, std::string("Reader"), {intProperty("Count", 9)}, {}};

  const auto report = lifecycle().attachAliases({plain, missing, counted, none});

  EXPECT_EQ(report.attached, 2);
  EXPECT_EQ(report.skipped, 1);
  EXPECT_EQ(report.refused, 1);
  EXPECT_EQ(report.properties, 1);
  EXPECT_EQ(report.natives, 1);
  EXPECT_EQ(report.objectives, 2);
  ASSERT_EQ(report.aliases.size(), 4u);
  EXPECT_EQ(report.aliases[0].owner, OwnerId::forQuestAlias("Q", 1));
  EXPECT_EQ(report.aliases[0].state, AliasAttachState::Skipped);
  EXPECT_EQ(report.aliases[3].state, AliasAttachState::Refused);
  EXPECT_EQ(report.aliases[3].reason, "missing script Nope");
  EXPECT_EQ(lifecycle().objectiveOf(OwnerId::forQuestAlias("Q", 2), 3), 1);
  EXPECT_EQ(lifecycle().objectiveOf(OwnerId::forQuestAlias("Q", 2), 2), -1);
  const auto reader = lifecycle().aliasInstance(OwnerId::forQuestAlias("Q", 3));
  ASSERT_TRUE(reader.has_value());
  EXPECT_EQ(runtime_->instanceVariable(*reader, "result")->integer, 9);

  const auto second = lifecycle().attachAliases({plain});
  EXPECT_EQ(second.refused, 1);
  EXPECT_EQ(second.aliases[0].reason, "the alias already has an attached script");
  EXPECT_EQ(report.digest().size(), 64u);
}

// Detects: alias scripts that must be refused while the alias runtime evidence is unproven.
TEST_F(LifecycleTest, AnUnprovenAliasRuntimeRefusesEveryAliasScript) {
  gateOff("quest.alias.runtime");

  const auto report = lifecycle().attachAliases({AliasScriptInput{"Q", 1, std::string("Plain"), {}, {}}});

  EXPECT_EQ(report.refused, 1);
  EXPECT_EQ(report.aliases[0].reason, "unverified quest.alias.runtime");
  EXPECT_FALSE(lifecycle().aliasInstance(OwnerId::forQuestAlias("Q", 1)).has_value());
}

// Detects: actor aliases that must run their script only when bound.
TEST_F(LifecycleTest, ActorAliasesRunTheirScriptOnlyWhenBound) {
  ActorAliasInput boundWithScript{AliasScriptInput{"Q", 1, std::string("Plain"), {}, {}}, true, std::string("Actor:0A")};
  ActorAliasInput boundNoScript{AliasScriptInput{"Q", 2, std::nullopt, {}, {}}, true, std::string("Actor:0B")};
  ActorAliasInput unbound{AliasScriptInput{"Q", 3, std::string("Plain"), {}, {}}, false, std::nullopt};
  ActorAliasInput refused{AliasScriptInput{"Q", 4, std::string("Nope"), {}, {}}, true, std::string("Actor:0C")};

  const auto report = lifecycle().bindActors({refused, unbound, boundNoScript, boundWithScript});

  EXPECT_EQ(report.bound, 3);
  EXPECT_EQ(report.unbound, 1);
  EXPECT_EQ(report.attached, 1);
  EXPECT_EQ(report.refused, 1);
  ASSERT_EQ(report.unresolved.size(), 1u);
  EXPECT_EQ(report.aliases[0].state, ActorBindState::Attached);
  EXPECT_EQ(report.aliases[0].reason, "the alias runs its script against its actor");
  EXPECT_EQ(report.aliases[1].state, ActorBindState::Bound);
  EXPECT_EQ(report.aliases[2].state, ActorBindState::Unbound);
  EXPECT_EQ(report.aliases[3].reason, "the alias is bound to its actor but script properties refused: missing script Nope");
  EXPECT_EQ(lifecycle().aliasActor(OwnerId::forQuestAlias("Q", 1)), std::string("Actor:0A"));
  EXPECT_FALSE(lifecycle().aliasInstance(OwnerId::forQuestAlias("Q", 3)).has_value());
}

// Detects: clearing an alias that must detach its script, and stop that must clear the quest aliases.
TEST_F(LifecycleTest, ClearingAnAliasDetachesItsScriptAndStopClearsTheQuestAliases) {
  ASSERT_TRUE(lifecycle().start({quest("Q", {"Plain"})}).applied);
  lifecycle().attachAliases({AliasScriptInput{"Q", 1, std::string("Plain"), {}, {1}},
                             AliasScriptInput{"Q", 2, std::string("Plain"), {}, {}},
                             AliasScriptInput{"Other", 1, std::string("Plain"), {}, {}}});
  const auto one = lifecycle().aliasInstance(OwnerId::forQuestAlias("Q", 1));
  ASSERT_TRUE(one.has_value());

  EXPECT_TRUE(lifecycle().clearAlias(OwnerId::forQuestAlias("Q", 1)));
  EXPECT_FALSE(lifecycle().clearAlias(OwnerId::forQuestAlias("Q", 1)));
  EXPECT_TRUE(runtime_->instanceDetached(*one));
  EXPECT_EQ(lifecycle().objectiveOf(OwnerId::forQuestAlias("Q", 1), 1), -1);

  EXPECT_TRUE(lifecycle().stop("Q"));
  EXPECT_FALSE(lifecycle().aliasInstance(OwnerId::forQuestAlias("Q", 2)).has_value());
  EXPECT_TRUE(lifecycle().aliasInstance(OwnerId::forQuestAlias("Other", 1)).has_value());
  EXPECT_EQ(lifecycle().clearQuestAliases("Other"), 1);
}

}  // namespace
} // namespace test_papyrus_quest_lifecycle

namespace test_papyrus_attach_remote {
namespace {

using fo4::papyrus::AttachRefusal;
using fo4::papyrus::ClockSource;
using fo4::papyrus::OwnerId;
using fo4::papyrus::RegistrationKind;
using fo4::papyrus::RegistrationRegistry;
using fo4::papyrus::Runtime;
using fo4::papyrus::SavedRegistration;
using fo4::papyrus::SaveState;
using fo4::papyrus::ScriptRegistration;
using fo4::papyrus::Value;
using fo4::pex::PexObject;

class AttachRemoteTest : public ::testing::Test {
 protected:
  void SetUp() override {
    object_.name = "Actor";
    object_.autoStateName = "";
    runtime_ = std::make_unique<Runtime>(std::vector<const PexObject*>{&object_});
  }

  PexObject object_;
  std::unique_ptr<Runtime> runtime_;
  const OwnerId owner_ = OwnerId::forForm("000800:Actor.esp");
  const OwnerId source_ = OwnerId::forForm("000801:Quests.esp");
};

TEST_F(AttachRemoteTest, PlainAttachFoldsPropertyNamesSoMixedCaseKeysAreFound) {
  std::map<std::string, Value> properties;
  properties["Count"] = fo4::papyrus::integerValue(3);
  const auto instance = runtime_->attach("Actor", owner_, std::move(properties));
  ASSERT_TRUE(instance.has_value());
  const auto value = runtime_->instanceProperty(*instance, "COUNT");
  ASSERT_TRUE(value.has_value());
  EXPECT_EQ(value->integer, 3);
}

TEST_F(AttachRemoteTest, AttachWithPropertiesStoresEveryValueAndReadsThemBackWithoutCase) {
  const auto result = runtime_->attachWithProperties(
      "actor", owner_, {{"Count", fo4::papyrus::integerValue(5)}, {"Label", fo4::papyrus::stringValue("a")}});
  ASSERT_TRUE(result.instance.has_value());
  EXPECT_EQ(result.refusal, AttachRefusal::None);
  EXPECT_EQ(runtime_->instanceProperty(*result.instance, "count")->integer, 5);
  EXPECT_EQ(runtime_->instanceProperty(*result.instance, "LABEL")->str, "a");
  EXPECT_FALSE(runtime_->instanceProperty(*result.instance, "Missing").has_value());
  EXPECT_EQ(runtime_->instanceForOwner(owner_), result.instance);
}

TEST_F(AttachRemoteTest, ARefusedAttachLeavesNoInstanceAndConsumesNoId) {
  const auto duplicate = runtime_->attachWithProperties(
      "Actor", owner_, {{"Count", fo4::papyrus::integerValue(1)}, {"COUNT", fo4::papyrus::integerValue(2)}});
  EXPECT_FALSE(duplicate.instance.has_value());
  EXPECT_EQ(duplicate.refusal, AttachRefusal::DuplicatePropertyName);

  const auto empty = runtime_->attachWithProperties("Actor", owner_, {{"Count", fo4::papyrus::integerValue(1)}, {"  ", fo4::papyrus::integerValue(2)}});
  EXPECT_FALSE(empty.instance.has_value());
  EXPECT_EQ(empty.refusal, AttachRefusal::EmptyPropertyName);

  const auto unknown = runtime_->attachWithProperties("Nothing", owner_, {});
  EXPECT_FALSE(unknown.instance.has_value());
  EXPECT_EQ(unknown.refusal, AttachRefusal::UnknownScript);

  EXPECT_FALSE(runtime_->instanceForOwner(owner_).has_value());
  const auto good = runtime_->attachWithProperties("Actor", owner_, {});
  ASSERT_TRUE(good.instance.has_value());
  EXPECT_EQ(*good.instance, 1u);
}

TEST_F(AttachRemoteTest, RemoteMatchNeedsTheExactSourceAndEventWithoutCaseAndKeepsHandleOrder) {
  RegistrationRegistry registry;
  const std::int64_t firstHandle =
      registry.registerRegistration(owner_, ScriptRegistration::forRemoteEvent(source_, "Quest.OnStageSet"))->handle;
  const std::int64_t secondHandle =
      registry.registerRegistration(owner_, ScriptRegistration::forRemoteEvent(source_, "quest.onstageset"))->handle;
  const OwnerId other = OwnerId::forDynamicReference("000801:Quests.esp", "token");
  registry.registerRegistration(owner_, ScriptRegistration::forRemoteEvent(other, "Quest.OnStageSet"));
  registry.registerRegistration(owner_, ScriptRegistration::forCustomEvent("Quest.OnStageSet"));

  const auto matches = registry.matchRemoteEvent(source_, "QUEST.ONSTAGESET");
  ASSERT_EQ(matches.size(), 2u);
  EXPECT_EQ(matches[0]->handle, firstHandle);
  EXPECT_EQ(matches[1]->handle, secondHandle);
  EXPECT_EQ(registry.matchRemoteEvent(other, "Quest.OnStageSet").size(), 1u);
  EXPECT_EQ(registry.matchCustomEvent("Quest.OnStageSet").size(), 1u);
  EXPECT_TRUE(registry.matchRemoteEvent(source_, "Quest.Other").empty());
  EXPECT_EQ(registry.advance("GameSession", 100.0, ClockSource::RealTime), 0);
  EXPECT_EQ(registry.count(), 4u);

  EXPECT_TRUE(registry.unregister(firstHandle));
  ASSERT_EQ(registry.matchRemoteEvent(source_, "Quest.OnStageSet").size(), 1u);
  EXPECT_EQ(registry.unregisterAll(owner_), 3u);
  EXPECT_TRUE(registry.matchRemoteEvent(source_, "Quest.OnStageSet").empty());
}

TEST_F(AttachRemoteTest, InvalidRemotePayloadsRefuseBeforeTheRegistryChanges) {
  RegistrationRegistry registry;
  EXPECT_THROW(ScriptRegistration::forRemoteEvent(OwnerId{}, "Quest.OnStageSet"), std::invalid_argument);
  EXPECT_THROW(ScriptRegistration::forRemoteEvent(source_, " "), std::invalid_argument);
  ScriptRegistration noSource;
  noSource.kind = RegistrationKind::RemoteEvent;
  noSource.eventName = "Quest.OnStageSet";
  EXPECT_THROW(registry.registerRegistration(owner_, noSource), std::invalid_argument);
  ScriptRegistration noName = ScriptRegistration::forRemoteEvent(source_, "x");
  noName.eventName = " ";
  EXPECT_THROW(registry.registerRegistration(owner_, noName), std::invalid_argument);
  EXPECT_EQ(registry.count(), 0u);
  EXPECT_EQ(registry.registerRegistration(owner_, ScriptRegistration::forRemoteEvent(source_, "Quest.OnStageSet"))->handle, 1);
}

TEST_F(AttachRemoteTest, DetachDropsTheOwnersRemoteRegistrations) {
  const auto instance = runtime_->attach("Actor", owner_);
  ASSERT_TRUE(instance.has_value());
  runtime_->registrations().registerRegistration(owner_, ScriptRegistration::forRemoteEvent(source_, "Quest.OnStageSet"));
  EXPECT_TRUE(runtime_->detach(*instance));
  EXPECT_TRUE(runtime_->registrations().matchRemoteEvent(source_, "Quest.OnStageSet").empty());
}

TEST_F(AttachRemoteTest, RemoteSourceSurvivesCaptureSerializationAndRestore) {
  SavedRegistration remote;
  remote.ownerKey = owner_.key();
  remote.kind = "RemoteEvent";
  remote.eventName = "Quest.OnStageSet";
  remote.clock = "RealTime";
  remote.sourceKey = source_.key();
  const SaveState state = fo4::papyrus::captureSaveState({}, {remote}, {}, {});
  const std::string text = state.serialize();
  std::string error;
  const auto decoded = SaveState::deserialize(text, error);
  ASSERT_TRUE(decoded.has_value()) << error;
  ASSERT_EQ(decoded->registrations.size(), 1u);
  EXPECT_EQ(decoded->registrations[0].sourceKey, source_.key());
  EXPECT_EQ(decoded->serialize(), text);
  EXPECT_EQ(decoded->digest(), state.digest());
  const auto report = fo4::papyrus::restoreSaveState(*decoded, {});
  ASSERT_EQ(report.registrations.size(), 1u);
  EXPECT_EQ(report.registrations[0].sourceKey, source_.key());
}

TEST_F(AttachRemoteTest, ARemoteRegistrationWithoutASourceIsRefusedEverywhere) {
  SavedRegistration remote;
  remote.ownerKey = owner_.key();
  remote.kind = "remoteevent";
  remote.eventName = "Quest.OnStageSet";
  remote.clock = "RealTime";
  EXPECT_THROW(fo4::papyrus::captureSaveState({}, {remote}, {}, {}), std::invalid_argument);
  SaveState raw;
  raw.registrations.push_back(remote);
  EXPECT_THROW(raw.serialize(), std::invalid_argument);
  EXPECT_THROW(fo4::papyrus::restoreSaveState(raw, {}), std::invalid_argument);

  const std::string json =
      "{\"version\":2,\"threads\":[],\"timers\":[],\"objectives\":[],\"registrations\":[{\"owner\":\"o\","
      "\"kind\":\"RemoteEvent\",\"event\":\"e\",\"interval\":0,\"repeats\":false,\"clock\":\"RealTime\",\"source\":null}]}";
  std::string error;
  EXPECT_FALSE(SaveState::deserialize(json, error).has_value());
  EXPECT_NE(error.find("source owner key"), std::string::npos);
}

TEST_F(AttachRemoteTest, InstanceForOwnerSkipsDetachedInstancesAndReturnsNewestLiveInstance) {
  const auto first = runtime_->attachWithProperties("Actor", owner_, {});
  ASSERT_TRUE(first.instance.has_value());
  EXPECT_EQ(runtime_->instanceForOwner(owner_), first.instance);

  EXPECT_TRUE(runtime_->detach(*first.instance));
  EXPECT_FALSE(runtime_->instanceForOwner(owner_).has_value());

  const auto second = runtime_->attachWithProperties("Actor", owner_, {});
  ASSERT_TRUE(second.instance.has_value());
  EXPECT_NE(*second.instance, *first.instance);
  EXPECT_EQ(runtime_->instanceForOwner(owner_), second.instance);
}

}  // namespace
} // namespace test_papyrus_attach_remote

namespace test_papyrus_save_state {
namespace {

using fo4::papyrus::OwnerId;
using fo4::papyrus::Runtime;
using fo4::papyrus::SavedObjective;
using fo4::papyrus::SavedRegistration;
using fo4::papyrus::SavedThread;
using fo4::papyrus::SavedTimer;
using fo4::papyrus::SaveState;
using fo4::papyrus::ThreadRestoreState;
using fo4::papyrus::captureSaveState;
using fo4::papyrus::restoreSaveState;
using fo4::papyrus::scriptFingerprint;
using fo4::pex::PexFile;
using fo4::pex::PexFunction;
using fo4::pex::PexInstruction;
using fo4::pex::PexObject;
using fo4::pex::PexState;
using fo4::pex::PexValue;
using fo4::pex::PexValueType;

SavedThread thread(const std::string& owner, const std::string& script, const std::string& fingerprint) {
  SavedThread saved;
  saved.ownerKey = owner;
  saved.script = script;
  saved.fingerprint = fingerprint;
  saved.function = "Run";
  saved.pc = 3;
  saved.locals = {"1", "text"};
  return saved;
}

using fo4::papyrus_test_helpers::opcodeOf;

PexValue idValue(std::string name) {
  PexValue value;
  value.type = PexValueType::Identifier;
  value.str = std::move(name);
  return value;
}

PexValue textValue(std::string text) {
  PexValue value;
  value.type = PexValueType::String;
  value.str = std::move(text);
  return value;
}
PexObject scriptObject(const std::string& name) {
  PexFunction function;
  function.name = "Run";
  function.returnType = "None";
  PexInstruction wait;
  wait.opCode = opcodeOf("callstatic");
  wait.mnemonic = "callstatic";
  wait.args = {textValue("Waiter"), textValue("Wait"), idValue("::nonevar")};
  function.instructions.push_back(wait);
  PexInstruction ret;
  ret.opCode = opcodeOf("return");
  ret.mnemonic = "return";
  ret.args = {idValue("::NoneVar")};
  function.instructions.push_back(ret);
  PexState state;
  state.name = "";
  state.functions.push_back(function);
  PexObject object;
  object.name = name;
  object.autoStateName = "";
  object.states.push_back(state);
  return object;
}

TEST(PapyrusSaveState, SerializeRoundTripsAndDigestIsStable) {
  SavedRegistration registration;
  registration.ownerKey = "form:0001:Q.esp#";
  registration.kind = "CustomEvent";
  registration.eventName = "OnPing";
  SavedTimer timer;
  timer.ownerKey = "form:0001:Q.esp#";
  timer.eventName = "Tick";
  timer.elapsed = 0.5;
  timer.fires = 2;
  SavedObjective objective;
  objective.ownerKey = "alias:0001:Q.esp#0";
  objective.index = 1;
  objective.state = 2;
  const SaveState state = captureSaveState({thread("b", "B", "fpb"), thread("a", "A", "fpa")},
                                           {registration}, {timer}, {objective});
  ASSERT_EQ(state.threads.size(), 2u);
  EXPECT_EQ(state.threads[0].ownerKey, "a");
  const std::string text = state.serialize();
  EXPECT_NE(text.find("\"version\": 2"), std::string::npos);
  EXPECT_EQ(state.digest(), state.digest());
  std::string error;
  const auto parsed = SaveState::deserialize(text, error);
  ASSERT_TRUE(parsed.has_value()) << error;
  EXPECT_EQ(parsed->serialize(), text);
  EXPECT_EQ(parsed->digest(), state.digest());
  EXPECT_EQ(parsed->registrations.size(), 1u);
  EXPECT_EQ(parsed->timers.size(), 1u);
  EXPECT_EQ(parsed->objectives.size(), 1u);
}

TEST(PapyrusSaveState, RestoreDecidesPerThreadAndResumesLatentWaitsOnMatchingFingerprint) {
  SavedThread resumed = thread("a", "A", "fp");
  SavedThread unknown = thread("b", "B", "fp");
  SavedThread changed = thread("c", "C", "old");
  SavedThread latent = thread("d", "A", "fp");
  latent.waitingToken = 4;
  latent.waitingNative = "Wait";
  const SaveState state = captureSaveState({resumed, unknown, changed, latent}, {}, {}, {});
  const std::map<std::string, std::string> current = {{"A", "fp"}, {"C", "new"}};
  const auto report = restoreSaveState(state, current);
  EXPECT_EQ(report.resumed, 2);
  EXPECT_EQ(report.rejected, 2);
  ASSERT_EQ(report.threads.size(), 4u);
  EXPECT_EQ(report.threads[0].state, ThreadRestoreState::Resumed);
  EXPECT_EQ(report.threads[1].state, ThreadRestoreState::RejectedUnknownScript);
  EXPECT_EQ(report.threads[2].state, ThreadRestoreState::RejectedChangedScript);
  EXPECT_EQ(report.threads[3].state, ThreadRestoreState::Resumed);
  EXPECT_NE(report.threads[3].reason.find("latent wait"), std::string::npos);
  EXPECT_NE(report.toReport().find("resumed=2 rejected=2"), std::string::npos);
  EXPECT_EQ(report.digest(), report.digest());
}

TEST(PapyrusSaveState, RestoreRejectsAnUnsupportedVersion) {
  std::string error;
  const auto parsed = SaveState::deserialize("{\"version\": 1, \"threads\": [], \"registrations\": [], "
                                             "\"timers\": [], \"objectives\": []}",
                                             error);
  EXPECT_FALSE(parsed.has_value());
  EXPECT_NE(error.find("unsupported Papyrus save version"), std::string::npos);
}

TEST(PapyrusSaveState, FingerprintChangesWhenTheScriptChanges) {
  PexObject object = scriptObject("Actor");
  const std::string first = scriptFingerprint(object);
  EXPECT_EQ(first, scriptFingerprint(object));
  object.states[0].functions[0].instructions[0].opCode = 1;
  EXPECT_NE(first, scriptFingerprint(object));
}

TEST(PapyrusSaveState, RuntimeCapturesASuspendedLatentThread) {
  PexObject object = scriptObject("Actor");
  Runtime runtime({&object});
  runtime.registerNative("Waiter", "Wait",
                         fo4::papyrus::NativeRegistration{fo4::papyrus::NativeTargetKind::Static, "", {}, true,
                                                          [](const std::vector<fo4::papyrus::Value>&,
                                                             fo4::papyrus::Status&) { return std::uint64_t{5}; }, {}});
  const auto instance = runtime.attach("Actor", OwnerId::forForm("0001:Actor.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime.initialize(*instance), fo4::papyrus::Status::Ok);
  EXPECT_EQ(runtime.sendEvent(*instance, "Run"), fo4::papyrus::Status::Ok);
  runtime.runStep(64);
  const std::vector<SavedThread> threads = runtime.captureThreads();
  ASSERT_FALSE(threads.empty());
  EXPECT_EQ(threads[0].script, "Actor");
  EXPECT_EQ(threads[0].fingerprint, scriptFingerprint(object));
  ASSERT_TRUE(threads[0].waitingToken.has_value());
  ASSERT_FALSE(threads[0].frames.empty());
}

TEST(PapyrusSaveState, MultiFrameAndLatentThreadRoundTripsFullCallStack) {
  PexObject object;
  object.name = "MultiActor";
  fo4::pex::PexState st;
  fo4::pex::PexFunction inner;
  inner.name = "Inner";
  inner.returnType = "Int";
  inner.locals = {fo4::pex::PexTypedName{"answer", "Int"}};
  using fo4::papyrus_test_helpers::ins;
  inner.instructions = {
      ins("callstatic", {textValue("Waiter"), textValue("Wait"), idValue("answer")}),
      ins("return", {idValue("answer")}),
  };
  fo4::pex::PexFunction outer;
  outer.name = "Outer";
  outer.returnType = "Int";
  outer.locals = {fo4::pex::PexTypedName{"res", "Int"}};
  outer.instructions = {
      ins("callmethod", {textValue("Inner"), idValue("self"), idValue("res")}),
      ins("return", {idValue("res")}),
  };
  st.functions = {inner, outer};
  object.states.push_back(std::move(st));

  Runtime runtime({&object});
  runtime.registerNative("Waiter", "Wait",
                         fo4::papyrus::NativeRegistration{fo4::papyrus::NativeTargetKind::Static, "", {}, true,
                                                          [](const std::vector<fo4::papyrus::Value>&,
                                                             fo4::papyrus::Status&) { return std::uint64_t{9}; }, {}});
  const auto instance = runtime.attach("MultiActor", OwnerId::forForm("0002:MultiActor.esp"));
  ASSERT_TRUE(instance.has_value());
  ASSERT_EQ(runtime.initialize(*instance), fo4::papyrus::Status::Ok);
  ASSERT_EQ(runtime.sendEvent(*instance, "Outer"), fo4::papyrus::Status::Ok);
  runtime.runStep(64);

  const std::vector<SavedThread> threads = runtime.captureThreads();
  ASSERT_EQ(threads.size(), 1u);
  ASSERT_EQ(threads[0].frames.size(), 2u);
  EXPECT_EQ(threads[0].frames[0].function, "Outer");
  EXPECT_EQ(threads[0].frames[1].function, "Inner");
  EXPECT_EQ(threads[0].frames[1].destination, "res");

  const SaveState saved = captureSaveState(threads, {}, {}, {});
  const std::string json = saved.serialize();
  std::string error;
  const auto loaded = SaveState::deserialize(json, error);
  ASSERT_TRUE(loaded.has_value()) << error;
  ASSERT_EQ(loaded->threads.size(), 1u);
  ASSERT_EQ(loaded->threads[0].frames.size(), 2u);
  EXPECT_EQ(loaded->threads[0].frames[0].script, "MultiActor");
  EXPECT_EQ(loaded->threads[0].frames[0].function, "Outer");
  EXPECT_EQ(loaded->threads[0].frames[1].function, "Inner");
  EXPECT_EQ(loaded->threads[0].frames[1].destination, "res");
  EXPECT_EQ(loaded->threads[0].waitingToken, 9);

  const auto report = restoreSaveState(*loaded, {{"MultiActor", scriptFingerprint(object)}});
  EXPECT_EQ(report.resumed, 1);
  EXPECT_EQ(report.rejected, 0);
  EXPECT_EQ(report.threads[0].state, ThreadRestoreState::Resumed);
  EXPECT_NE(report.threads[0].reason.find("2 frames"), std::string::npos);
  EXPECT_NE(report.threads[0].reason.find("pending latent wait"), std::string::npos);
  EXPECT_EQ(loaded->threads[0].frames[0].fingerprint, scriptFingerprint(object));
  EXPECT_EQ(loaded->threads[0].frames[1].fingerprint, scriptFingerprint(object));
}

TEST(PapyrusSaveState, RejectsInvalidFramePcAndValidatesEveryFrameScriptFingerprint) {
  std::string error;
  const std::string fractional =
      "{\"version\": 2, \"threads\": [{\"owner\": \"a\", \"script\": \"A\", \"fingerprint\": \"fp\", "
      "\"function\": \"F\", \"pc\": 0, \"locals\": [], \"waitingToken\": null, \"waitingNative\": null, "
      "\"frames\": [{\"script\": \"A\", \"fingerprint\": \"fp\", \"state\": \"\", \"function\": \"F\", "
      "\"pc\": 1.5, \"locals\": [], \"destination\": \"\"}]}], "
      "\"registrations\": [], \"timers\": [], \"objectives\": []}";
  EXPECT_FALSE(SaveState::deserialize(fractional, error).has_value());

  const std::string overflow =
      "{\"version\": 2, \"threads\": [{\"owner\": \"a\", \"script\": \"A\", \"fingerprint\": \"fp\", "
      "\"function\": \"F\", \"pc\": 0, \"locals\": [], \"waitingToken\": null, \"waitingNative\": null, "
      "\"frames\": [{\"script\": \"A\", \"fingerprint\": \"fp\", \"state\": \"\", \"function\": \"F\", "
      "\"pc\": 1e100, \"locals\": [], \"destination\": \"\"}]}], "
      "\"registrations\": [], \"timers\": [], \"objectives\": []}";
  EXPECT_FALSE(SaveState::deserialize(overflow, error).has_value());

  // Older save omitting frames remains accepted.
  const std::string legacy =
      "{\"version\": 2, \"threads\": [{\"owner\": \"a\", \"script\": \"A\", \"fingerprint\": \"fp\", "
      "\"function\": \"F\", \"pc\": 0, \"locals\": [], \"waitingToken\": null, \"waitingNative\": null}], "
      "\"registrations\": [], \"timers\": [], \"objectives\": []}";
  const auto legacyState = SaveState::deserialize(legacy, error);
  ASSERT_TRUE(legacyState.has_value()) << error;
  EXPECT_EQ(restoreSaveState(*legacyState, {{"A", "fp"}}).resumed, 1);

  // Cross-script frame fingerprint validation: Root -> Helper.
  SavedThread cross = thread("a", "Root", "fpRoot");
  cross.frames.push_back(fo4::papyrus::SavedFrame{"Root", "fpRoot", "", "Outer", 0, {}, ""});
  cross.frames.push_back(fo4::papyrus::SavedFrame{"Helper", "fpHelper", "", "Inner", 1, {}, "res"});
  const SaveState savedCross = captureSaveState({cross}, {}, {}, {});

  const auto okReport = restoreSaveState(savedCross, {{"Root", "fpRoot"}, {"Helper", "fpHelper"}});
  EXPECT_EQ(okReport.resumed, 1);
  EXPECT_EQ(okReport.rejected, 0);

  const auto missingReport = restoreSaveState(savedCross, {{"Root", "fpRoot"}});
  EXPECT_EQ(missingReport.rejected, 1);
  EXPECT_EQ(missingReport.threads[0].state, ThreadRestoreState::RejectedUnknownScript);

  const auto changedReport = restoreSaveState(savedCross, {{"Root", "fpRoot"}, {"Helper", "fpNew"}});
  EXPECT_EQ(changedReport.rejected, 1);
  EXPECT_EQ(changedReport.threads[0].state, ThreadRestoreState::RejectedChangedScript);

  SavedThread stripped = cross;
  stripped.frames[1].fingerprint.clear();
  const auto strippedReport =
      restoreSaveState(captureSaveState({stripped}, {}, {}, {}), {{"Root", "fpRoot"}, {"Helper", "fpHelper"}});
  EXPECT_EQ(strippedReport.rejected, 1);
  EXPECT_EQ(strippedReport.threads[0].state, ThreadRestoreState::RejectedChangedScript);
}

TEST(PapyrusSaveState, RoundTripsControlCharactersThroughUnicodeEscapes) {
  SaveState state;
  SavedThread saved = thread("form:0001:Actor.esp", "Actor", "fp");
  saved.locals = {std::string("esc\x1b" "bs\b" "ctrl\x01")};
  state.threads.push_back(saved);

  const std::string encoded = state.serialize();
  EXPECT_NE(encoded.find("\\u001b"), std::string::npos);
  std::string error;
  const auto decoded = SaveState::deserialize(encoded, error);
  ASSERT_TRUE(decoded.has_value()) << error;
  ASSERT_EQ(decoded->threads.size(), 1u);
  ASSERT_EQ(decoded->threads[0].locals.size(), 1u);
  EXPECT_EQ(decoded->threads[0].locals[0], saved.locals[0]);

  std::string badError;
  EXPECT_FALSE(SaveState::deserialize(
                   "{\"version\":2,\"threads\":[{\"owner\":\"o\",\"script\":\"\\q\",\"fingerprint\":\"f\","
                   "\"function\":\"fn\",\"pc\":0,\"locals\":[]}],\"registrations\":[],\"timers\":[],\"objectives\":[]}",
                   badError)
                   .has_value());
}

TEST(PapyrusSaveState, FingerprintDetectsFloatBoolDefaultsAndPropertyHandlers) {
  PexObject base = scriptObject("Actor");
  PexValue fval;
  fval.type = PexValueType::Float;
  fval.float_ = 1.5F;
  PexValue bval;
  bval.type = PexValueType::Bool;
  bval.bool_ = false;
  base.states[0].functions[0].instructions[0].args.push_back(fval);
  base.states[0].functions[0].instructions[0].args.push_back(bval);

  fo4::pex::PexVariable var;
  var.name = "x";
  var.type = "Int";
  PexValue defInt;
  defInt.type = PexValueType::Integer;
  defInt.int_ = 1;
  var.defaultValue = defInt;
  base.variables.push_back(var);

  fo4::pex::PexProperty prop;
  prop.name = "P";
  prop.type = "Int";
  prop.flags = 0x03;
  PexFunction getter;
  getter.name = "get_P";
  getter.returnType = "Int";
  PexInstruction ret;
  ret.opCode = opcodeOf("return");
  ret.args = {defInt};
  getter.instructions.push_back(ret);
  prop.readHandler = getter;
  base.properties.push_back(prop);

  fo4::pex::PexStruct st;
  st.name = "S";
  fo4::pex::PexStructMember mem;
  mem.name = "m";
  mem.type = "Int";
  mem.defaultValue = defInt;
  st.members.push_back(mem);
  base.structs.push_back(st);

  const std::string fpBase = scriptFingerprint(base);

  PexObject changedFloat = base;
  changedFloat.states[0].functions[0].instructions[0].args[base.states[0].functions[0].instructions[0].args.size() - 2].float_ = 2.5F;
  EXPECT_NE(fpBase, scriptFingerprint(changedFloat));

  PexObject changedBool = base;
  changedBool.states[0].functions[0].instructions[0].args.back().bool_ = true;
  EXPECT_NE(fpBase, scriptFingerprint(changedBool));

  PexObject changedVarDef = base;
  changedVarDef.variables[0].defaultValue->int_ = 2;
  EXPECT_NE(fpBase, scriptFingerprint(changedVarDef));

  PexObject changedHandler = base;
  changedHandler.properties[0].readHandler->instructions[0].args[0].int_ = 9;
  EXPECT_NE(fpBase, scriptFingerprint(changedHandler));

  PexObject changedStructDef = base;
  changedStructDef.structs[0].members[0].defaultValue->int_ = 7;
  EXPECT_NE(fpBase, scriptFingerprint(changedStructDef));
}

}  // namespace
} // namespace test_papyrus_save_state
