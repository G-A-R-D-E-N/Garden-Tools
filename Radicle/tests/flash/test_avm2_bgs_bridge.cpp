#include "fo4/abc/abc.hpp"
#include "fo4/avm2/coercion.hpp"
#include "fo4/avm2/host.hpp"
#include "fo4/avm2/interpreter.hpp"
#include "fo4/avm2/name.hpp"
#include "fo4/avm2/object.hpp"
#include "fo4/avm2/runtime.hpp"
#include "fo4/avm2/swf_runtime.hpp"
#include "fo4/avm2/value.hpp"
#include "fo4/swf/swf.hpp"
#include "avm2_test_support.hpp"
#include "bgs_test_movies.hpp"
#include "fake_bgs_host.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace {

namespace abc = fo4::abc;

using bgs_test::document_movie;
using bgs_test::movie_of;
using bgs_test::score_root_file;
using fo4::avm2::ExecutionResult;
using fo4::avm2::HostCallbacks;
using fo4::avm2::Interpreter;
using fo4::avm2::Multiname;
using fo4::avm2::Namespace;
using fo4::avm2::Runtime;
using fo4::avm2::SwfRuntime;
using fo4::avm2::SwfRuntimeOptions;
using fo4::avm2::Value;

Multiname public_name(const std::string& name) {
  Multiname multiname;
  multiname.name = name;
  multiname.namespaces.push_back(Namespace{});
  return multiname;
}

abc::AbcFile call_script(bool absent) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t code_object = script.multiname("codeObj");
  const std::uint32_t name = script.multiname(absent ? "noSuchFunction" : "playSound");
  const std::uint32_t apply = script.multiname("apply");
  const std::uint32_t argument = script.string_of("x");
  avm2_test::CodeBuilder code;
  code.getlex(code_object);
  code.getproperty(name);
  if (!absent) {
    code.pushnull();
    code.pushstring(argument);
    code.newarray(1);
    code.callproperty(apply, 2);
  }
  code.returnvalue();
  const std::uint32_t init = script.method("init", code.bytes(), 1);
  return script.finish(init);
}

abc::AbcFile direct_call_script(const std::string& name, const std::vector<std::string>& arguments) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t code_object = script.multiname("codeObj");
  const std::uint32_t function = script.multiname(name);
  avm2_test::CodeBuilder code;
  code.getlex(code_object);
  for (const std::string& argument : arguments) {
    code.pushstring(script.string_of(argument));
  }
  code.callproperty(function, static_cast<std::uint32_t>(arguments.size()));
  code.returnvalue();
  const std::uint32_t init = script.method("init", code.bytes(), 1);
  return script.finish(init);
}

struct BgsHarness {
  Runtime runtime;
  Interpreter interpreter{runtime};
  std::vector<std::pair<std::string, std::vector<std::string>>> calls;

  BgsHarness() {
    HostCallbacks callbacks;
    callbacks.host_call = [this](std::string_view method, std::vector<std::string> arguments)
        -> std::optional<std::string> {
      calls.emplace_back(std::string{method}, std::move(arguments));
      return std::string{"answer"};
    };
    runtime.host().set_callbacks(std::move(callbacks));
  }

  std::shared_ptr<SwfRuntime> open(bool sets_code_object, const SwfRuntimeOptions& options) {
    EXPECT_TRUE(runtime.link().ok());
    const std::vector<std::byte> bytes = document_movie(sets_code_object);
    const fo4::swf::SwfReadResult read = fo4::swf::read_swf(bytes);
    EXPECT_TRUE(read.ok()) << fo4::swf::status_name(read.status);
    return SwfRuntime::create(runtime, interpreter, read.file, options);
  }

  void publish_code_object(const SwfRuntime& movie) {
    Value code_object;
    ASSERT_TRUE(movie.root()->read_value(public_name("BGSCodeObj"), code_object));
    fo4::avm2::Key key;
    key.name = "codeObj";
    runtime.global_object()->define_own_property(key).value = code_object;
  }

  ExecutionResult run(const abc::AbcFile& file) {
    if (!runtime.add_file(file).ok() ||
        !runtime.link_added_file(runtime.file_count() - 1).ok()) {
      ExecutionResult failure;
      failure.message = "the call script did not link";
      return failure;
    }
    return interpreter.run_script(runtime.scripts().size() - 1);
  }
};

SwfRuntimeOptions bgs_options() {
  SwfRuntimeOptions options;
  options.bgs_host = true;
  return options;
}

TEST(Avm2BgsBridge, BgsCodeObjApplyReachesTheHostWithItsName) {
  BgsHarness harness;
  const std::shared_ptr<SwfRuntime> movie = harness.open(true, bgs_options());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  harness.publish_code_object(*movie);

  const abc::AbcFile call = call_script(false);
  const ExecutionResult result = harness.run(call);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_EQ(harness.calls.size(), 1u);
  EXPECT_EQ(harness.calls[0].first, "bgs.playSound");
  EXPECT_EQ(harness.calls[0].second, std::vector<std::string>{"x"});
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "answer");
}

TEST(Avm2BgsBridge, DynamicBgsFunctionForwardsWithoutCallingOnRead) {
  BgsHarness harness;
  const std::shared_ptr<SwfRuntime> movie = harness.open(true, bgs_options());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  harness.publish_code_object(*movie);

  const abc::AbcFile read_only = call_script(true);
  const ExecutionResult read_result = harness.run(read_only);
  ASSERT_TRUE(read_result.ok()) << read_result.message;
  EXPECT_TRUE(read_result.value.is_object());
  EXPECT_TRUE(harness.calls.empty());

  const ExecutionResult direct = harness.run(direct_call_script("UpdatePreset", {"2", "preset"}));
  ASSERT_TRUE(direct.ok()) << direct.message;
  ASSERT_EQ(harness.calls.size(), 1u);
  EXPECT_EQ(harness.calls[0].first, "bgs.UpdatePreset");
  EXPECT_EQ(harness.calls[0].second, (std::vector<std::string>{"2", "preset"}));
  ASSERT_TRUE(direct.value.is_string());
  EXPECT_EQ(direct.value.as_string(), "answer");
}

TEST(Avm2BgsBridge, MovieWithoutBgsCodeObjCreatesWithNoCodeObject) {
  BgsHarness harness;
  const std::shared_ptr<SwfRuntime> movie = harness.open(false, bgs_options());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  Value code_object;
  EXPECT_FALSE(movie->root()->read_value(public_name("BGSCodeObj"), code_object));
}

// Catches a missing notifyScripts entry: the call must reach the host as bgs.notifyScripts.
TEST(Avm2BgsBridge, NotifyScriptsReachesTheHostWithItsArgument) {
  BgsHarness harness;
  const std::shared_ptr<SwfRuntime> movie = harness.open(true, bgs_options());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  harness.publish_code_object(*movie);

  const ExecutionResult result =
      harness.run(direct_call_script("notifyScripts", {"SetTurretStatusOff"}));
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_EQ(harness.calls.size(), 1u);
  EXPECT_EQ(harness.calls[0].first, "bgs.notifyScripts");
  EXPECT_EQ(harness.calls[0].second, std::vector<std::string>{"SetTurretStatusOff"});
}

// Catches a text lookup whose host answer is dropped: the answer must be the call's return value.
TEST(Avm2BgsBridge, TextReplaceIdReturnsTheHostAnswerToTheScript) {
  BgsHarness harness;
  const std::shared_ptr<SwfRuntime> movie = harness.open(true, bgs_options());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  harness.publish_code_object(*movie);

  const ExecutionResult result = harness.run(direct_call_script("getTextReplaceID", {"OnStatus"}));
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_EQ(harness.calls.size(), 1u);
  EXPECT_EQ(harness.calls[0].first, "bgs.getTextReplaceID");
  EXPECT_EQ(harness.calls[0].second, std::vector<std::string>{"OnStatus"});
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "answer");
}

// Catches an anim call that forwards the SWF's arguments: the host must receive none.
TEST(Avm2BgsBridge, AnimCallsSendNoArgumentsEvenWhenTheScriptPassesSome) {
  BgsHarness harness;
  const std::shared_ptr<SwfRuntime> movie = harness.open(true, bgs_options());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  harness.publish_code_object(*movie);

  const ExecutionResult result = harness.run(direct_call_script("playLeftAnim", {"a", "b"}));
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_EQ(harness.calls.size(), 1u);
  EXPECT_EQ(harness.calls[0].first, "bgs.playLeftAnim");
  EXPECT_TRUE(harness.calls[0].second.empty());
}

// Catches playRightAnim forwarding the SWF's arguments: the host must receive none.
TEST(Avm2BgsBridge, PlayRightAnimSendsNoArgumentsEvenWhenTheScriptPassesSome) {
  BgsHarness harness;
  const std::shared_ptr<SwfRuntime> movie = harness.open(true, bgs_options());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  harness.publish_code_object(*movie);

  const ExecutionResult result = harness.run(direct_call_script("playRightAnim", {"a", "b"}));
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_EQ(harness.calls.size(), 1u);
  EXPECT_EQ(harness.calls[0].first, "bgs.playRightAnim");
  EXPECT_TRUE(harness.calls[0].second.empty());
}

// Catches playActionAnim forwarding the SWF's arguments: the host must receive none.
TEST(Avm2BgsBridge, PlayActionAnimSendsNoArgumentsEvenWhenTheScriptPassesSome) {
  BgsHarness harness;
  const std::shared_ptr<SwfRuntime> movie = harness.open(true, bgs_options());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  harness.publish_code_object(*movie);

  const ExecutionResult result = harness.run(direct_call_script("playActionAnim", {"a", "b"}));
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_EQ(harness.calls.size(), 1u);
  EXPECT_EQ(harness.calls[0].first, "bgs.playActionAnim");
  EXPECT_TRUE(harness.calls[0].second.empty());
}

// Catches a getHighscore that returns the host answer: the answer must arrive by callback.
TEST(Avm2BgsBridge, GetHighscoreAnswersByCallbackNotAsAReturnValue) {
  BgsHarness harness;
  const std::shared_ptr<SwfRuntime> movie = harness.open(true, bgs_options());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  harness.publish_code_object(*movie);

  const ExecutionResult result =
      harness.run(direct_call_script("getHighscore", {"GAME_HIGH_SCORE_KEY"}));
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_EQ(harness.calls.size(), 1u);
  EXPECT_EQ(harness.calls[0].first, "bgs.getHighscore");
  EXPECT_EQ(harness.calls[0].second, std::vector<std::string>{"GAME_HIGH_SCORE_KEY"});
  EXPECT_TRUE(result.value.is_null());
}

// Catches a getSaveData that returns the host answer: the answer must arrive by callback.
TEST(Avm2BgsBridge, GetSaveDataAnswersByCallbackNotAsAReturnValue) {
  BgsHarness harness;
  const std::shared_ptr<SwfRuntime> movie = harness.open(true, bgs_options());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  harness.publish_code_object(*movie);

  const ExecutionResult result =
      harness.run(direct_call_script("getSaveData", {"GAME_SAVE_DATA_KEY"}));
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_EQ(harness.calls.size(), 1u);
  EXPECT_EQ(harness.calls[0].first, "bgs.getSaveData");
  EXPECT_EQ(harness.calls[0].second, std::vector<std::string>{"GAME_SAVE_DATA_KEY"});
  EXPECT_TRUE(result.value.is_null());
}

// Catches a host store that keeps the last score: the callback must carry the greater score.
TEST(Avm2BgsBridge, HighscoreCallbackCarriesTheGreaterStoredScore) {
  fake_bgs::FakeBgsHost host;
  Runtime runtime;
  Interpreter interpreter{runtime};
  HostCallbacks callbacks;
  callbacks.host_call = [&host](std::string_view method, std::vector<std::string> arguments) {
    return host.host_call(method, std::move(arguments));
  };
  runtime.host().set_callbacks(std::move(callbacks));
  ASSERT_TRUE(runtime.link().ok());
  const std::vector<std::byte> bytes = movie_of(score_root_file());
  const fo4::swf::SwfReadResult read = fo4::swf::read_swf(bytes);
  ASSERT_TRUE(read.ok()) << fo4::swf::status_name(read.status);
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(runtime, interpreter, read.file, bgs_options());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  ASSERT_TRUE(movie->call_root(interpreter, "SetScore", {Value::int32(50)}).ok());
  ASSERT_TRUE(movie->call_root(interpreter, "SetScore", {Value::int32(20)}).ok());
  ASSERT_TRUE(movie->call_root(interpreter, "RequestScore", {}).ok());
  ASSERT_FALSE(host.calls().empty());
  EXPECT_EQ(host.calls().back().method, "bgs.getHighscore");
  EXPECT_EQ(host.calls().back().arguments, std::vector<std::string>{"GAME_HIGH_SCORE_KEY"});
  const std::optional<std::string> answer =
      host.host_call("bgs.getHighscore", {"GAME_HIGH_SCORE_KEY"});
  ASSERT_TRUE(answer.has_value());
  ASSERT_TRUE(
      movie->call_root(interpreter, "SetHighscore", {Value::int32(std::stoi(*answer))}).ok());
  Value stored;
  ASSERT_TRUE(movie->root()->read_value(public_name("lastHighscore"), stored));
  EXPECT_EQ(fo4::avm2::to_string(stored), "50");
}

TEST(Avm2BgsBridge, DisabledHostLeavesBgsCodeObjWithoutFunctions) {
  BgsHarness harness;
  const std::shared_ptr<SwfRuntime> movie = harness.open(true, SwfRuntimeOptions{});
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  Value code_object;
  ASSERT_TRUE(movie->root()->read_value(public_name("BGSCodeObj"), code_object));
  ASSERT_TRUE(code_object.is_object());
  EXPECT_TRUE(code_object.as_object()->own_properties().empty());
}

abc::AbcTrait slot_trait(std::uint32_t name, std::uint32_t slot_id, std::uint32_t type_name) {
  abc::AbcTrait trait;
  trait.name = name;
  trait.kind = abc::AbcTraitKind::Slot;
  trait.slot_id = slot_id;
  trait.type_name = type_name;
  return trait;
}

abc::AbcTrait getter_trait(std::uint32_t name, std::uint32_t method) {
  abc::AbcTrait trait;
  trait.name = name;
  trait.kind = abc::AbcTraitKind::Getter;
  trait.method_index = method;
  return trait;
}

abc::AbcTrait setter_trait(std::uint32_t name, std::uint32_t method) {
  abc::AbcTrait trait;
  trait.name = name;
  trait.kind = abc::AbcTraitKind::Setter;
  trait.method_index = method;
  return trait;
}

std::vector<std::byte> child_menu_movie(bool null_code_obj_slot) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t child_class = script.multiname("ChildMenuClip");
  const std::uint32_t movie_clip = script.multiname("MovieClip", "flash.display");
  const std::uint32_t object_type = script.multiname("Object");
  const std::uint32_t array_type = script.multiname("Array");
  const std::uint32_t bool_type = script.multiname("Boolean");
  const std::uint32_t code_obj = script.multiname("BGSCodeObj");
  const std::uint32_t entry_list = script.multiname("entryList");
  const std::uint32_t female_backing = script.multiname("_female");
  const std::uint32_t is_female = script.multiname("isFemale");
  const std::uint32_t on_create = script.multiname("onCodeObjCreate");
  const std::uint32_t init_menu = script.multiname("initMenu");
  const std::uint32_t has_details = script.multiname("GetHasDetailsApplied");
  const std::uint32_t echo_arg = script.multiname("echoArg");

  avm2_test::CodeBuilder ctor;
  ctor.getlocal0();
  ctor.pushscope();
  if (!null_code_obj_slot) {
    ctor.getlocal0();
    ctor.newobject(0);
    ctor.initproperty(code_obj);
  }
  ctor.getlocal0();
  ctor.newarray(0);
  ctor.initproperty(entry_list);
  ctor.returnvoid();
  const std::uint32_t ctor_method = script.method("ChildMenuClip", ctor.bytes(), 1);

  avm2_test::CodeBuilder get_female;
  get_female.getlocal0();
  get_female.getproperty(female_backing);
  get_female.returnvalue();
  const std::uint32_t get_female_method = script.method("get_isFemale", get_female.bytes(), 1);

  avm2_test::CodeBuilder set_female;
  set_female.getlocal0();
  set_female.getlocal(1);
  set_female.setproperty(female_backing);
  set_female.returnvoid();
  const std::uint32_t set_female_method = script.method("set_isFemale", set_female.bytes(), 2);

  avm2_test::CodeBuilder on_create_code;
  on_create_code.getlocal0();
  on_create_code.getproperty(code_obj);
  on_create_code.getlocal0();
  on_create_code.getproperty(entry_list);
  on_create_code.callproperty(init_menu, 1);
  on_create_code.pop();
  on_create_code.getlocal0();
  on_create_code.getproperty(code_obj);
  on_create_code.callproperty(has_details, 0);
  on_create_code.returnvalue();
  const std::uint32_t on_create_method = script.method("onCodeObjCreate", on_create_code.bytes(), 1);

  avm2_test::CodeBuilder echo_code;
  echo_code.getlocal(1);
  echo_code.returnvalue();
  const std::uint32_t echo_method = script.method("echoArg", echo_code.bytes(), 2);

  const std::uint32_t class_init = script.method("cinit", {0x47}, 1);
  const std::uint32_t script_init = script.method("init", {0x47}, 1);
  abc::AbcFile file = script.finish(script_init);
  file.methods[set_female_method].param_types = {bool_type};
  file.methods[echo_method].param_types = {0};

  abc::AbcInstanceInfo instance;
  instance.name = child_class;
  instance.super_index = movie_clip;
  instance.iinit = ctor_method;
  instance.traits.push_back(slot_trait(code_obj, 1, object_type));
  instance.traits.push_back(slot_trait(entry_list, 2, array_type));
  instance.traits.push_back(slot_trait(female_backing, 3, bool_type));
  instance.traits.push_back(getter_trait(is_female, get_female_method));
  instance.traits.push_back(setter_trait(is_female, set_female_method));
  instance.traits.push_back(bgs_test::method_trait(on_create, on_create_method));
  instance.traits.push_back(bgs_test::method_trait(echo_arg, echo_method));
  file.instances.push_back(instance);

  abc::AbcClassInfo klass;
  klass.cinit = class_init;
  file.classes.push_back(klass);
  abc::AbcTrait class_trait;
  class_trait.name = child_class;
  class_trait.kind = abc::AbcTraitKind::Class;
  class_trait.class_index = 0;
  file.scripts.front().traits.push_back(class_trait);

  std::vector<std::uint8_t> abc_bytes;
  EXPECT_EQ(file.serialize(abc_bytes), abc::AbcStatus::Ok);

  swf_test::SwfBuilder abc_payload;
  abc_payload.u32(0);
  abc_payload.text("child_menu");
  abc_payload.bytes(std::span<const std::byte>(
      reinterpret_cast<const std::byte*>(abc_bytes.data()), abc_bytes.size()));

  swf_test::SwfBuilder sprite;
  sprite.u16(1);
  sprite.u16(1);
  sprite.tag(fo4::swf::tag::kShowFrame);
  sprite.tag(fo4::swf::tag::kEnd);

  swf_test::SwfBuilder symbols;
  symbols.u16(1);
  symbols.u16(1);
  symbols.text("ChildMenuClip");

  swf_test::SwfBuilder place;
  place.u8(0x22);
  place.u16(1);
  place.u16(1);
  place.text("Menu_mc");

  swf_test::SwfBuilder builder;
  builder.rect(0, 400, 0, 200, 9);
  builder.u16(24u * 256u);
  builder.u16(1);
  builder.tag(fo4::swf::tag::kDoAbc2, abc_payload.body, true);
  builder.tag(fo4::swf::tag::kDefineSprite, sprite.body, true);
  builder.tag(fo4::swf::tag::kSymbolClass, symbols.body, false);
  builder.tag(fo4::swf::tag::kPlaceObject2, place.body, false);
  builder.tag(fo4::swf::tag::kShowFrame);
  builder.tag(fo4::swf::tag::kEnd);
  return swf_test::wrap_body(builder.body, 10, false, false);
}

TEST(Avm2BgsBridge, ChildClipBgsCodeObjSupportsStructuredArgsInPlaceFillTypedReturnsAndAccessors) {
  for (const bool null_slot : {false, true}) {
    Runtime runtime;
    Interpreter interpreter{runtime};
    std::vector<std::pair<std::string, std::string>> json_calls;
    std::vector<std::string> legacy_calls;
    HostCallbacks callbacks;
    callbacks.host_call = [&legacy_calls](std::string_view method, std::vector<std::string>)
        -> std::optional<std::string> {
      legacy_calls.emplace_back(method);
      return std::string{"legacy"};
    };
    callbacks.host_call_json = [&json_calls](std::string_view method, std::string_view args_json)
        -> std::optional<fo4::avm2::HostValueCallResult> {
      json_calls.emplace_back(std::string{method}, std::string{args_json});
      if (method == "bgs.initMenu") {
        fo4::avm2::HostValueCallResult out;
        out.result_json = "null";
        out.mutated_args_json = R"({"0":[{"text":"STRENGTH","value":5},{"text":"PERCEPTION","value":3}]})";
        return out;
      }
      if (method == "bgs.GetHasDetailsApplied") {
        fo4::avm2::HostValueCallResult out;
        out.result_json = "false";
        return out;
      }
      return std::nullopt;
    };
    runtime.host().set_callbacks(std::move(callbacks));
    ASSERT_TRUE(runtime.link().ok());

    const std::vector<std::byte> bytes = child_menu_movie(null_slot);
    const fo4::swf::SwfReadResult read = fo4::swf::read_swf(bytes);
    ASSERT_TRUE(read.ok()) << fo4::swf::status_name(read.status);
    const std::shared_ptr<SwfRuntime> movie =
        SwfRuntime::create(runtime, interpreter, read.file, bgs_options());
    ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();

    ASSERT_TRUE(movie->set_property(interpreter, "Menu_mc.isFemale", Value::boolean(true)).ok());
    const ExecutionResult female = movie->get_property(interpreter, "Menu_mc.isFemale");
    ASSERT_TRUE(female.ok()) << female.message;
    ASSERT_TRUE(female.value.is_boolean());
    EXPECT_TRUE(female.value.as_boolean());

    const ExecutionResult created = movie->call_path(interpreter, "Menu_mc.onCodeObjCreate", {});
    ASSERT_TRUE(created.ok()) << created.message;
    ASSERT_TRUE(created.value.is_boolean());
    EXPECT_FALSE(created.value.as_boolean());

    ASSERT_EQ(json_calls.size(), 2u);
    EXPECT_EQ(json_calls[0].first, "bgs.initMenu");
    EXPECT_EQ(json_calls[0].second, "[[]]");
    EXPECT_EQ(json_calls[1].first, "bgs.GetHasDetailsApplied");
    EXPECT_EQ(json_calls[1].second, "[]");
    EXPECT_TRUE(legacy_calls.empty());

    const ExecutionResult list = movie->get_property(interpreter, "Menu_mc.entryList");
    ASSERT_TRUE(list.ok()) << list.message;
    EXPECT_EQ(fo4::avm2::avm2_value_to_json_text(list.value),
              R"([{"text":"STRENGTH","value":5},{"text":"PERCEPTION","value":3}])");

    const std::optional<Value> payload =
        fo4::avm2::avm2_value_from_json_text(interpreter, R"({"regions":["forehead","jaw"]})");
    ASSERT_TRUE(payload.has_value());
    const ExecutionResult echoed = movie->call_path(interpreter, "Menu_mc.echoArg", {*payload});
    ASSERT_TRUE(echoed.ok()) << echoed.message;
    EXPECT_EQ(fo4::avm2::avm2_value_to_json_text(echoed.value),
              R"({"regions":["forehead","jaw"]})");
  }
}

}  // namespace
