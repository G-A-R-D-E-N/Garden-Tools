#include "fo4/papyrus/runtime.hpp"
#include "fo4/papyrus/save_state.hpp"

#include <gtest/gtest.h>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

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


std::uint8_t opcodeOf(const std::string& mnemonic) {
  const std::size_t count = sizeof(PexFile::kOpCodes) / sizeof(PexFile::kOpCodes[0]);
  for (std::size_t i = 0; i < count; ++i) {
    if (mnemonic == PexFile::kOpCodes[i].name) return static_cast<std::uint8_t>(i);
  }
  return 0xFF;
}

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

TEST(PapyrusSaveState, RestoreDecidesPerThreadAndRejectsLatentWaits) {
  SavedThread resumed = thread("a", "A", "fp");
  SavedThread unknown = thread("b", "B", "fp");
  SavedThread changed = thread("c", "C", "old");
  SavedThread latent = thread("d", "A", "fp");
  latent.waitingToken = 4;
  latent.waitingNative = "Wait";
  const SaveState state = captureSaveState({resumed, unknown, changed, latent}, {}, {}, {});
  const std::map<std::string, std::string> current = {{"A", "fp"}, {"C", "new"}};
  const auto report = restoreSaveState(state, current);
  EXPECT_EQ(report.resumed, 1);
  EXPECT_EQ(report.rejected, 3);
  ASSERT_EQ(report.threads.size(), 4u);
  EXPECT_EQ(report.threads[0].state, ThreadRestoreState::Resumed);
  EXPECT_EQ(report.threads[1].state, ThreadRestoreState::RejectedUnknownScript);
  EXPECT_EQ(report.threads[2].state, ThreadRestoreState::RejectedChangedScript);
  EXPECT_EQ(report.threads[3].state, ThreadRestoreState::RejectedLatentWait);
  EXPECT_NE(report.toReport().find("resumed=1 rejected=3"), std::string::npos);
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
