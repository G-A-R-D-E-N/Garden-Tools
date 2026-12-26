#include <gtest/gtest.h>
#include <fo4/avm2/display.hpp>
#include <fo4/avm2/events.hpp>
#include <fo4/avm2/runtime.hpp>
#include <fo4/avm2/value.hpp>
#include <fo4/avm2/swf_runtime.hpp>
#include <fo4/swf/swf.hpp>
#include "avm2_test_support.hpp"
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_avm2_host {
namespace {

namespace abc = fo4::abc;

using fo4::avm2::ExecutionResult;
using fo4::avm2::HostCallbacks;
using fo4::avm2::Interpreter;
using fo4::avm2::Runtime;
using fo4::avm2::SnapshotSoundEvent;
using fo4::avm2::SwfRuntime;

struct HostHarness {
  std::map<std::string, std::vector<std::uint8_t>> assets;
  std::vector<std::string> host_calls;
  Runtime runtime;
  Interpreter interpreter{runtime};

  HostHarness() {
    HostCallbacks callbacks;
    callbacks.resolve_asset = [this](std::string_view path)
        -> std::optional<std::vector<std::uint8_t>> {
      const auto found = assets.find(std::string{path});
      if (found == assets.end()) {
        return std::nullopt;
      }
      return found->second;
    };
    callbacks.host_call = [this](std::string_view method,
                                 std::vector<std::string> arguments)
        -> std::optional<std::string> {
      host_calls.push_back(std::string{method});
      host_calls.insert(host_calls.end(), arguments.begin(), arguments.end());
      return std::string{"answer"};
    };
    runtime.host().set_callbacks(std::move(callbacks));
  }

  ExecutionResult run(avm2_test::ScriptBuilder& script, avm2_test::CodeBuilder& code,
                      std::uint32_t local_count = 1) {
    const std::uint32_t method = script.method("init", code.bytes(), local_count);
    abc::AbcFile file = script.finish(method);
    runtime.add_file(file);
    if (!runtime.link().ok()) {
      ExecutionResult failure;
      failure.message = "runtime did not link";
      return failure;
    }
    return interpreter.run_script(0);
  }
};

fo4::swf::SwfFile minimal_movie() {
  fo4::swf::SwfFile file;
  file.header.frame_rate = 24u * 256u;
  file.header.frame_count = 1;
  file.header.frame_size.x_max = 8000;
  file.header.frame_size.y_max = 6000;
  return file;
}

TEST(Avm2Host, ExternalInterfaceForwardsCallsToTheHost) {
  HostHarness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t external = script.multiname("ExternalInterface", "flash.external");
  const std::uint32_t call_name = script.multiname("call");
  code.getlex(external);
  code.pushstring(script.string_of("GetFoo"));
  code.pushbyte(5);
  code.callproperty(call_name, 2);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "answer");
  ASSERT_EQ(harness.host_calls.size(), 2u);
  EXPECT_EQ(harness.host_calls[0], "GetFoo");
  EXPECT_EQ(harness.host_calls[1], "5");
  EXPECT_EQ(harness.runtime.host().stats().host_calls, 1u);
}

TEST(Avm2Host, ExternalInterfaceAvailableReflectsTheCallback) {
  HostHarness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t external = script.multiname("ExternalInterface", "flash.external");
  const std::uint32_t available = script.multiname("available");
  code.getlex(external);
  code.getproperty(available);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_boolean());
  EXPECT_TRUE(result.value.as_boolean());
}

TEST(Avm2Host, GetDefinitionByNameResolvesABuiltinClass) {
  HostHarness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t definition = script.multiname("getDefinitionByName");
  code.getlex(definition);
  code.pushnull();
  code.pushstring(script.string_of("flash.display::Sprite"));
  code.call(1);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  EXPECT_EQ(result.value.as_object()->kind(), fo4::avm2::ObjectKind::Class);
  const auto& class_object = static_cast<const fo4::avm2::ClassObject&>(*result.value.as_object());
  ASSERT_NE(class_object.represented_class(), nullptr);
  EXPECT_EQ(class_object.represented_class()->name, "flash.display::Sprite");
}

TEST(Avm2Host, GetDefinitionByNameAcceptsADottedName) {
  HostHarness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t definition = script.multiname("getDefinitionByName");
  code.getlex(definition);
  code.pushnull();
  code.pushstring(script.string_of("flash.display.Sprite"));
  code.call(1);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  EXPECT_EQ(result.value.as_object()->kind(), fo4::avm2::ObjectKind::Class);
  const auto& class_object = static_cast<const fo4::avm2::ClassObject&>(*result.value.as_object());
  ASSERT_NE(class_object.represented_class(), nullptr);
  EXPECT_EQ(class_object.represented_class()->name, "flash.display::Sprite");
}

TEST(Avm2Host, QualifiedClassNameReportsTheClass) {
  HostHarness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t qualified = script.multiname("getQualifiedClassName");
  const std::uint32_t sprite = script.multiname("Sprite", "flash.display");
  code.getlex(qualified);
  code.pushnull();
  code.getlex(sprite);
  code.call(1);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "flash.display::Sprite");
}

TEST(Avm2Host, UrlLoaderReadsThroughTheAssetResolver) {
  HostHarness harness;
  harness.assets["config.xml"] = std::vector<std::uint8_t>{'h', 'e', 'l', 'l', 'o'};
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t request_class = script.multiname("URLRequest", "flash.net");
  const std::uint32_t loader_class = script.multiname("URLLoader", "flash.net");
  const std::uint32_t url_name = script.multiname("url");
  const std::uint32_t data_name = script.multiname("data");
  const std::uint32_t load_name = script.multiname("load");
  code.getlex(request_class);
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.pushstring(script.string_of("config.xml"));
  code.setproperty(url_name);
  code.getlex(loader_class);
  code.construct(0);
  code.setlocal(2);
  code.getlocal(2);
  code.getlocal(1);
  code.callproperty(load_name, 1);
  code.pop();
  code.getlocal(2);
  code.getproperty(data_name);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 3);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "hello");
  EXPECT_EQ(harness.runtime.host().stats().asset_requests, 1u);
}

TEST(Avm2Host, AFailingCompleteHandlerOfAUrlLoaderIsRecorded) {
  HostHarness harness;
  harness.assets["config.xml"] = std::vector<std::uint8_t>{'h', 'i'};
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder throw_code;
  throw_code.pushbyte(7);
  throw_code.throw_op();
  throw_code.returnvoid();
  const std::uint32_t throw_method = script.method("onComplete", throw_code.bytes(), 2);
  avm2_test::CodeBuilder code;
  const std::uint32_t request_class = script.multiname("URLRequest", "flash.net");
  const std::uint32_t loader_class = script.multiname("URLLoader", "flash.net");
  const std::uint32_t url_name = script.multiname("url");
  const std::uint32_t load_name = script.multiname("load");
  const std::uint32_t listen_name = script.multiname("addEventListener");
  code.getlex(request_class);
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.pushstring(script.string_of("config.xml"));
  code.setproperty(url_name);
  code.getlex(loader_class);
  code.construct(0);
  code.setlocal(2);
  code.getlocal(2);
  code.pushstring(script.string_of("complete"));
  code.newfunction(throw_method);
  code.callproperty(listen_name, 2);
  code.pop();
  code.getlocal(2);
  code.getlocal(1);
  code.callproperty(load_name, 1);
  code.pop();
  code.returnvoid();
  const ExecutionResult result = harness.run(script, code, 3);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_EQ(harness.interpreter.handler_failures().count, 1u);
  EXPECT_EQ(harness.interpreter.handler_failures().first_message, "uncaught exception: 7");
}

TEST(Avm2Host, UrlRequestConstructorArgumentIsTheRequestUrl) {
  HostHarness harness;
  harness.assets["config.xml"] = std::vector<std::uint8_t>{'h', 'e', 'l', 'l', 'o'};
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t request_class = script.multiname("URLRequest", "flash.net");
  const std::uint32_t loader_class = script.multiname("URLLoader", "flash.net");
  const std::uint32_t data_name = script.multiname("data");
  const std::uint32_t load_name = script.multiname("load");
  code.getlex(request_class);
  code.pushstring(script.string_of("config.xml"));
  code.construct(1);
  code.setlocal(1);
  code.getlex(loader_class);
  code.construct(0);
  code.setlocal(2);
  code.getlocal(2);
  code.getlocal(1);
  code.callproperty(load_name, 1);
  code.pop();
  code.getlocal(2);
  code.getproperty(data_name);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 3);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "hello");
}

TEST(Avm2Host, UrlRequestWithoutAUrlHasANullUrl) {
  HostHarness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t request_class = script.multiname("URLRequest", "flash.net");
  const std::uint32_t url_name = script.multiname("url");
  code.getlex(request_class);
  code.construct(0);
  code.getproperty(url_name);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_TRUE(result.value.is_null());
}

TEST(Avm2Host, UrlRequestWithANullUrlHasANullUrl) {
  HostHarness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t request_class = script.multiname("URLRequest", "flash.net");
  const std::uint32_t url_name = script.multiname("url");
  code.getlex(request_class);
  code.pushnull();
  code.construct(1);
  code.getproperty(url_name);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_TRUE(result.value.is_null());
}

TEST(Avm2Host, SoundPlayQueuesASnapshotSoundEvent) {
  HostHarness harness;
  harness.assets["sound"] = std::vector<std::uint8_t>{0x52, 0x49, 0x46, 0x58};
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t sound_class = script.multiname("Sound", "flash.media");
  const std::uint32_t request_class = script.multiname("URLRequest", "flash.net");
  const std::uint32_t url_name = script.multiname("url");
  const std::uint32_t load_name = script.multiname("load");
  const std::uint32_t play_name = script.multiname("play");
  code.getlex(sound_class);
  code.construct(0);
  code.setlocal(1);
  code.getlex(request_class);
  code.construct(0);
  code.setlocal(2);
  code.getlocal(2);
  code.pushstring(script.string_of("sound"));
  code.setproperty(url_name);
  code.getlocal(1);
  code.getlocal(2);
  code.callproperty(load_name, 1);
  code.pop();
  code.getlocal(1);
  code.callproperty(play_name, 0);
  code.pop();
  code.returnvoid();

  const std::uint32_t method = script.method("init", code.bytes(), 3);
  abc::AbcFile file = script.finish(method);
  harness.runtime.add_file(file);
  ASSERT_TRUE(harness.runtime.link().ok());
  const fo4::swf::SwfFile movie_file = minimal_movie();
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(harness.runtime, harness.interpreter, movie_file);
  ASSERT_NE(movie, nullptr);
  const ExecutionResult result = harness.interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  EXPECT_EQ(harness.runtime.sound_events().events().size(), 1u);
  const fo4::avm2::FrameSnapshot snapshot = movie->take_snapshot();
  ASSERT_EQ(snapshot.sounds.size(), 1u);
  EXPECT_EQ(snapshot.sounds[0].kind, SnapshotSoundEvent::Kind::Play);
  EXPECT_NE(snapshot.sounds[0].sound_id, 0);
  EXPECT_NE(harness.runtime.find_sound(snapshot.sounds[0].sound_id), nullptr);
}

fo4::swf::SwfTag rejected_abc_tag() {
  fo4::swf::SwfTag tag;
  tag.code = fo4::swf::tag::kDoAbc2;
  tag.payload = {std::byte{1}, std::byte{0}};
  fo4::swf::SwfAbc abc;
  abc.payload_size = tag.payload.size();
  tag.abc = abc;
  return tag;
}

TEST(Avm2Host, AFailedMovieCreateRemovesItsFontsFromTheRuntime) {
  HostHarness harness;
  ASSERT_TRUE(harness.runtime.link().ok());
  fo4::swf::SwfTag font;
  font.code = fo4::swf::tag::kDefineFont3;
  fo4::swf::SwfFont glyphs;
  glyphs.font_id = 3;
  glyphs.glyph_count = 2;
  glyphs.glyph_codes = {std::uint16_t{'A'}, std::uint16_t{' '}};
  glyphs.advances = {0.5, 0.25};
  font.font = glyphs;
  fo4::swf::SwfFile file = minimal_movie();
  file.tags = {font, rejected_abc_tag()};
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(harness.runtime, harness.interpreter, file);
  EXPECT_EQ(movie, nullptr);
  EXPECT_EQ(SwfRuntime::last_error(), "an ABC block did not parse");
  EXPECT_EQ(harness.runtime.fonts().size(), 0u);
}

}  // namespace
} // namespace test_avm2_host

namespace test_avm2_handler_failures {
namespace {

namespace abc = fo4::abc;

using fo4::avm2::Class;
using fo4::avm2::ExecutionResult;
using fo4::avm2::FunctionObject;
using fo4::avm2::Interpreter;
using fo4::avm2::Runtime;
using fo4::avm2::SwfRuntime;
using fo4::avm2::TimerObject;
using fo4::avm2::Value;

std::uint32_t thrower(avm2_test::ScriptBuilder& script, std::int32_t value) {
  avm2_test::CodeBuilder body;
  body.pushbyte(value);
  body.throw_op();
  body.returnvoid();
  return script.method("throw" + std::to_string(value), body.bytes(), 2);
}

struct ThrowingScene {
  avm2_test::ScriptBuilder script;
  std::uint32_t first{0};
  std::uint32_t second{0};
  abc::AbcFile file;
  Runtime runtime;
  std::unique_ptr<Interpreter> interpreter;

  ThrowingScene() {
    first = thrower(script, 1);
    second = thrower(script, 2);
    const std::uint32_t init = script.method("init", std::vector<std::uint8_t>{0x47}, 1);
    file = script.finish(init);
    runtime.add_file(file);
    runtime.link();
    interpreter = std::make_unique<Interpreter>(runtime);
  }

  Value listener(std::uint32_t method) {
    return Value::object(std::make_shared<FunctionObject>("throw", &file, method));
  }

  Class* timer_class() { return const_cast<Class*>(runtime.find_class("flash.utils::Timer")); }
};

fo4::swf::SwfFile minimal_movie() {
  fo4::swf::SwfFile file;
  file.header.frame_rate = 24u * 256u;
  file.header.frame_count = 1;
  file.header.frame_size.x_max = 8000;
  file.header.frame_size.y_max = 6000;
  return file;
}

}  // namespace

TEST(Avm2HandlerFailures, AFailingKeyHandlerDoesNotStopTheOthersAndIsRecorded) {
  ThrowingScene scene;
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(scene.runtime, *scene.interpreter, minimal_movie());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  ASSERT_TRUE(fo4::avm2::add_event_listener(*movie->root(), "keyDown", scene.listener(scene.first),
                                            false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*movie->root(), "keyDown", scene.listener(scene.second),
                                            false, 0));
  movie->key_event(*scene.interpreter, 65, true);
  EXPECT_EQ(scene.interpreter->handler_failures().count, 2u);
  EXPECT_EQ(scene.interpreter->handler_failures().first_message, "uncaught exception: 1");
}

TEST(Avm2HandlerFailures, AFailingTimerTickDoesNotStopTheTimerOrItsCompletion) {
  ThrowingScene scene;
  auto timer = std::make_shared<TimerObject>(scene.timer_class(), 100.0, 2);
  timer->set_running(true);
  ASSERT_TRUE(
      fo4::avm2::add_event_listener(*timer, "timer", scene.listener(scene.first), false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*timer, "timerComplete",
                                            scene.listener(scene.second), false, 0));
  scene.interpreter->host_clock().register_timer(timer);

  scene.interpreter->advance_host_time(250.0);
  EXPECT_EQ(scene.interpreter->handler_failures().count, 3u);
  EXPECT_EQ(scene.interpreter->handler_failures().first_message, "uncaught exception: 1");
  EXPECT_EQ(timer->current_count(), 2);
  EXPECT_FALSE(timer->running());
}

TEST(Avm2HandlerFailures, AFailingTimerCompleteHandlerIsRecorded) {
  ThrowingScene scene;
  auto timer = std::make_shared<TimerObject>(scene.timer_class(), 100.0, 1);
  timer->set_running(true);
  ASSERT_TRUE(fo4::avm2::add_event_listener(*timer, "timerComplete", scene.listener(scene.first),
                                            false, 0));
  scene.interpreter->host_clock().register_timer(timer);

  scene.interpreter->advance_host_time(100.0);
  EXPECT_EQ(scene.interpreter->handler_failures().count, 1u);
  EXPECT_EQ(scene.interpreter->handler_failures().first_message, "uncaught exception: 1");
}

TEST(Avm2HandlerFailures, AFailingAddedToStageHandlerDoesNotStopTheRestOfTheSubtree) {
  ThrowingScene scene;
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(scene.runtime, *scene.interpreter, minimal_movie());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  Class* sprite_class = const_cast<Class*>(scene.runtime.find_class("flash.display::Sprite"));
  ASSERT_NE(sprite_class, nullptr);
  auto parent = fo4::avm2::make_display_object(scene.runtime, *sprite_class);
  auto first = fo4::avm2::make_display_object(scene.runtime, *sprite_class);
  auto second = fo4::avm2::make_display_object(scene.runtime, *sprite_class);
  auto* container = static_cast<fo4::avm2::DisplayObjectContainer*>(parent.get());
  ASSERT_TRUE(movie->stage()->add_child(parent));
  ASSERT_TRUE(container->add_child(first));
  ASSERT_TRUE(container->add_child(second));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*first, "addedToStage", scene.listener(scene.first),
                                            false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*second, "addedToStage", scene.listener(scene.second),
                                            false, 0));
  const ExecutionResult result = fo4::avm2::dispatch_added(*scene.interpreter, parent, 0);
  EXPECT_FALSE(result.ok());
  EXPECT_EQ(scene.interpreter->handler_failures().count, 2u);
}

namespace {

std::shared_ptr<fo4::avm2::DisplayObject> make_shape(Runtime& runtime) {
  Class* klass = const_cast<Class*>(runtime.find_class("flash.display::Shape"));
  return klass == nullptr ? nullptr : fo4::avm2::make_display_object(runtime, *klass);
}

void define_global(Runtime& runtime, const char* name, const Value& value) {
  fo4::avm2::Multiname multiname;
  multiname.kind = fo4::avm2::MultinameKind::QName;
  multiname.name = name;
  multiname.namespaces.push_back(fo4::avm2::Namespace{});
  fo4::avm2::Property& property =
      runtime.global_object()->define_own_property(fo4::avm2::primary_key(multiname));
  property.kind = fo4::avm2::PropertyKind::Value;
  property.value = value;
}

std::shared_ptr<fo4::avm2::DisplayObject> make_sprite(Runtime& runtime) {
  Class* klass = const_cast<Class*>(runtime.find_class("flash.display::Sprite"));
  return klass == nullptr ? nullptr : fo4::avm2::make_display_object(runtime, *klass);
}

ExecutionResult call_display(Interpreter& interpreter,
                             const std::shared_ptr<fo4::avm2::DisplayObject>& target,
                             const char* method,
                             const std::shared_ptr<fo4::avm2::DisplayObject>& argument) {
  fo4::avm2::Multiname multiname;
  multiname.kind = fo4::avm2::MultinameKind::QName;
  multiname.name = method;
  multiname.namespaces.push_back(fo4::avm2::Namespace{});
  const fo4::avm2::Trait* trait = target->instance_class()->resolve_instance_trait(multiname);
  return interpreter.call_function(*trait->function, Value::object(target),
                                   {Value::object(argument)}, 0);
}

}  // namespace

TEST(Avm2HandlerFailures, AFailingAddedListenerDoesNotSkipTheAddedToStageHandlers) {
  ThrowingScene scene;
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(scene.runtime, *scene.interpreter, minimal_movie());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  auto child = make_shape(scene.runtime);
  ASSERT_NE(child, nullptr);
  ASSERT_TRUE(movie->stage()->add_child(child));
  ASSERT_TRUE(
      fo4::avm2::add_event_listener(*child, "added", scene.listener(scene.first), false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*child, "addedToStage", scene.listener(scene.second),
                                            false, 0));

  const ExecutionResult result = fo4::avm2::dispatch_added(*scene.interpreter, child, 0);
  EXPECT_FALSE(result.ok());
  EXPECT_EQ(scene.interpreter->handler_failures().count, 2u);
}

TEST(Avm2HandlerFailures, AFailingRemovedListenerDoesNotSkipTheRemovedFromStageHandlers) {
  ThrowingScene scene;
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(scene.runtime, *scene.interpreter, minimal_movie());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  auto child = make_shape(scene.runtime);
  ASSERT_NE(child, nullptr);
  ASSERT_TRUE(movie->stage()->add_child(child));
  ASSERT_TRUE(
      fo4::avm2::add_event_listener(*child, "removed", scene.listener(scene.first), false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*child, "removedFromStage",
                                            scene.listener(scene.second), false, 0));

  const ExecutionResult result = fo4::avm2::dispatch_removed(*scene.interpreter, child, 0);
  EXPECT_FALSE(result.ok());
  EXPECT_EQ(scene.interpreter->handler_failures().count, 2u);
}

TEST(Avm2HandlerFailures, AFailingFocusOutDoesNotSkipTheFocusInHandler) {
  ThrowingScene scene;
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(scene.runtime, *scene.interpreter, minimal_movie());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  auto previous = make_shape(scene.runtime);
  auto target = make_shape(scene.runtime);
  ASSERT_NE(previous, nullptr);
  ASSERT_NE(target, nullptr);
  ASSERT_TRUE(
      fo4::avm2::set_display_focus(*scene.interpreter, *movie->stage(), previous, 0).ok());
  ASSERT_TRUE(
      fo4::avm2::add_event_listener(*previous, "focusOut", scene.listener(scene.first), false, 0));
  ASSERT_TRUE(
      fo4::avm2::add_event_listener(*target, "focusIn", scene.listener(scene.second), false, 0));

  const ExecutionResult result =
      fo4::avm2::set_display_focus(*scene.interpreter, *movie->stage(), target, 0);
  EXPECT_FALSE(result.ok());
  EXPECT_EQ(scene.interpreter->handler_failures().count, 2u);
}

TEST(Avm2HandlerFailures, AFailingListenerInsideANestedDispatchIsCountedOnce) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t target_name = script.multiname("target_b");
  const std::uint32_t event_class = script.multiname("Event", "flash.events");
  const std::uint32_t dispatch_name = script.multiname("dispatchEvent");
  avm2_test::CodeBuilder outer;
  outer.getglobalscope();
  outer.getproperty(target_name);
  outer.getlex(event_class);
  outer.pushstring(script.string_of("ping"));
  outer.construct(1);
  outer.callproperty(dispatch_name, 1);
  outer.pop();
  outer.returnvoid();
  const std::uint32_t outer_method = script.method("outer", outer.bytes(), 2);
  const std::uint32_t thrower_method = thrower(script, 1);
  const std::uint32_t init = script.method("init", std::vector<std::uint8_t>{0x47}, 1);
  abc::AbcFile file = script.finish(init);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter(runtime);
  auto source = make_shape(runtime);
  auto target = make_shape(runtime);
  ASSERT_NE(source, nullptr);
  ASSERT_NE(target, nullptr);
  define_global(runtime, "target_b", Value::object(target));
  ASSERT_TRUE(fo4::avm2::add_event_listener(
      *target, "ping", Value::object(std::make_shared<FunctionObject>("throw", &file, thrower_method)),
      false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(
      *source, "outer", Value::object(std::make_shared<FunctionObject>("outer", &file, outer_method)),
      false, 0));

  auto event = fo4::avm2::make_event(runtime, "outer", false, false);
  ASSERT_NE(event, nullptr);
  const ExecutionResult result = fo4::avm2::dispatch_event(interpreter, source, event, 0);
  EXPECT_TRUE(result.ok()) << result.message;
  EXPECT_EQ(interpreter.handler_failures().count, 1u);
}

TEST(Avm2HandlerFailures, AFailingRemovedListenerStillRemovesTheChildOnce) {
  ThrowingScene scene;
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(scene.runtime, *scene.interpreter, minimal_movie());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  auto child = make_shape(scene.runtime);
  ASSERT_NE(child, nullptr);
  ASSERT_TRUE(movie->stage()->add_child(child));
  ASSERT_TRUE(
      fo4::avm2::add_event_listener(*child, "removed", scene.listener(scene.first), false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*child, "removedFromStage",
                                            scene.listener(scene.second), false, 0));

  EXPECT_FALSE(call_display(*scene.interpreter, movie->stage(), "removeChild", child).ok());
  EXPECT_EQ(child->parent(), nullptr);
  EXPECT_EQ(child->stage(), nullptr);
  EXPECT_EQ(scene.interpreter->handler_failures().count, 2u);
  EXPECT_TRUE(call_display(*scene.interpreter, movie->stage(), "removeChild", child).ok());
  EXPECT_EQ(scene.interpreter->handler_failures().count, 2u);
}

TEST(Avm2HandlerFailures, AFailingRemovedListenerDuringAMoveLeavesTheChildOnTheNewParentOnly) {
  ThrowingScene scene;
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(scene.runtime, *scene.interpreter, minimal_movie());
  ASSERT_NE(movie, nullptr) << SwfRuntime::last_error();
  auto from = make_sprite(scene.runtime);
  auto to = make_sprite(scene.runtime);
  auto child = make_shape(scene.runtime);
  ASSERT_TRUE(from != nullptr && to != nullptr && child != nullptr);
  ASSERT_TRUE(movie->stage()->add_child(from));
  ASSERT_TRUE(movie->stage()->add_child(to));
  auto* source = static_cast<fo4::avm2::DisplayObjectContainer*>(from.get());
  ASSERT_TRUE(source->add_child(child));
  ASSERT_TRUE(
      fo4::avm2::add_event_listener(*child, "removed", scene.listener(scene.first), false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*child, "removedFromStage",
                                            scene.listener(scene.second), false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*child, "addedToStage", scene.listener(scene.second),
                                            false, 0));

  EXPECT_FALSE(call_display(*scene.interpreter, to, "addChild", child).ok());
  EXPECT_EQ(child->parent(), to.get());
  EXPECT_TRUE(source->children().empty());
  EXPECT_EQ(scene.interpreter->handler_failures().count, 3u);
}
} // namespace test_avm2_handler_failures
