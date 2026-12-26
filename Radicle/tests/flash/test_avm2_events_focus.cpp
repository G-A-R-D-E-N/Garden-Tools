#include <gtest/gtest.h>
#include <fo4/avm2/display.hpp>
#include <fo4/avm2/events.hpp>
#include <fo4/avm2/runtime.hpp>
#include <fo4/avm2/value.hpp>
#include <fo4/avm2/swf_runtime.hpp>
#include <fo4/swf/swf.hpp>
#include "avm2_events_fixture.hpp"
#include "avm2_test_support.hpp"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace test_avm2_events__part2 {
namespace {
using namespace fo4::avm2_events_test;
TEST(Avm2Events, EventConstantsCarryTheAs3EventTypeStrings) {
  Fixture fixture;
  fixture.finish();
  auto event_class = class_for(fixture.runtime, "flash.events::Event");
  ASSERT_NE(event_class, nullptr);
  const ExecutionResult result =
      fixture.interpreter->read_property(*event_class->class_object, public_name("ENTER_FRAME"), 0);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_EQ(result.value.as_string(), "enterFrame");
}

TEST(Avm2Events, AddFrameScriptRunsItsFunctionEachTimeThePlayheadLandsOnItsFrame) {
  Fixture fixture;
  const std::uint32_t body = fixture.append_body("f");
  fixture.finish();
  auto clip_class = class_for(fixture.runtime, "flash.display::MovieClip");
  ASSERT_NE(clip_class, nullptr);
  auto clip = std::dynamic_pointer_cast<MovieClip>(
      fo4::avm2::make_display_object(fixture.runtime, *clip_class));
  ASSERT_NE(clip, nullptr);
  auto timeline = std::make_shared<fo4::avm2::TimelineDefinition>();
  timeline->frame_count = 3;
  clip->set_timeline(timeline);
  const ExecutionResult add =
      fixture.interpreter->read_property(*clip, public_name("addFrameScript"), 0);
  ASSERT_TRUE(add.ok()) << add.message;
  ASSERT_TRUE(add.value.is_object());
  const ExecutionResult added = fixture.interpreter->call_function(
      static_cast<const FunctionObject&>(*add.value.as_object()), Value::undefined(),
      {Value::int32(1), Value::object(fixture.function(body))}, 0);
  ASSERT_TRUE(added.ok()) << added.message;
  for (int step = 0; step < 4; ++step) {
    ASSERT_TRUE(clip->advance_frame(*fixture.interpreter).ok());
  }
  EXPECT_EQ(read_log(fixture.runtime), "ff");
}

TEST(Avm2Events, AddedFrameScriptWinsOverAFrameNTrait) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t trait_flag = script.multiname("traitRan");
  const std::uint32_t added_flag = script.multiname("addedRan");
  const std::uint32_t framed = script.multiname("Framed");
  const std::uint32_t movie_clip = script.multiname("MovieClip", "flash.display");
  const std::uint32_t frame2 = script.multiname("frame2");
  const auto flag_body = [&script](std::uint32_t flag) {
    avm2_test::CodeBuilder body;
    body.pushtrue();
    body.getglobalscope();
    body.swap();
    body.setproperty(flag);
    body.returnvoid();
    return body.bytes();
  };
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  const std::uint32_t trait_method = script.method("frame2", flag_body(trait_flag), 1);
  const std::uint32_t added_method = script.method("added", flag_body(added_flag), 1);
  avm2_test::CodeBuilder init_code;
  init_code.returnvoid();
  const std::uint32_t init = script.method("init", init_code.bytes(), 1);
  abc::AbcFile file = script.finish(init);
  abc::AbcTrait frame_trait;
  frame_trait.name = frame2;
  frame_trait.kind = abc::AbcTraitKind::Method;
  frame_trait.method_index = trait_method;
  abc::AbcInstanceInfo instance;
  instance.name = framed;
  instance.super_index = movie_clip;
  instance.iinit = constructor;
  instance.traits.push_back(frame_trait);
  file.instances.push_back(instance);
  abc::AbcClassInfo klass;
  klass.cinit = constructor;
  file.classes.push_back(klass);

  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter{runtime};
  auto clip = std::dynamic_pointer_cast<MovieClip>(fo4::avm2::make_display_object(
      runtime, *const_cast<fo4::avm2::Class*>(runtime.find_class("Framed"))));
  ASSERT_NE(clip, nullptr);
  auto timeline = std::make_shared<fo4::avm2::TimelineDefinition>();
  timeline->frame_count = 3;
  clip->set_timeline(timeline);
  clip->set_frame_script(2, std::make_shared<FunctionObject>("added", &file, added_method));
  ASSERT_TRUE(clip->advance_frame(interpreter).ok());
  Value added;
  EXPECT_TRUE(runtime.global_object()->read_value(public_name("addedRan"), added));
  Value traited;
  EXPECT_FALSE(runtime.global_object()->read_value(public_name("traitRan"), traited));
}

TEST(Avm2Events, BoundMethodListenerRunsWithItsReceiverAndRemovesByAFreshRead) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t holder = script.multiname("Holder");
  const std::uint32_t object = script.multiname("Object");
  const std::uint32_t tick = script.multiname("tick");
  const std::uint32_t ticked_on = script.multiname("tickedOn");
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  avm2_test::CodeBuilder tick_code;
  tick_code.getlocal0();
  tick_code.getglobalscope();
  tick_code.swap();
  tick_code.setproperty(ticked_on);
  tick_code.returnvoid();
  const std::uint32_t tick_method = script.method("tick", tick_code.bytes(), 1);
  avm2_test::CodeBuilder init_code;
  init_code.returnvoid();
  const std::uint32_t init = script.method("init", init_code.bytes(), 1);
  abc::AbcFile file = script.finish(init);
  abc::AbcTrait tick_trait;
  tick_trait.name = tick;
  tick_trait.kind = abc::AbcTraitKind::Method;
  tick_trait.method_index = tick_method;
  abc::AbcInstanceInfo instance;
  instance.name = holder;
  instance.super_index = object;
  instance.iinit = constructor;
  instance.traits.push_back(tick_trait);
  file.instances.push_back(instance);
  abc::AbcClassInfo klass;
  klass.cinit = constructor;
  file.classes.push_back(klass);

  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter{runtime};
  auto receiver = std::make_shared<fo4::avm2::Object>();
  receiver->set_instance_class(const_cast<fo4::avm2::Class*>(runtime.find_class("Holder")));
  auto dispatcher = make_sprite(runtime);
  ASSERT_NE(dispatcher, nullptr);

  const ExecutionResult first = interpreter.read_property(*receiver, public_name("tick"), 0);
  ASSERT_TRUE(first.ok()) << first.message;
  ASSERT_TRUE(fo4::avm2::add_event_listener(*dispatcher, "ping", first.value, false, 0));
  auto event = fo4::avm2::make_event(runtime, "ping", false, false);
  ASSERT_NE(event, nullptr);
  ASSERT_TRUE(fo4::avm2::dispatch_event(interpreter, dispatcher, event, 0).ok());
  Value ticked;
  ASSERT_TRUE(runtime.global_object()->read_value(public_name("tickedOn"), ticked));
  ASSERT_TRUE(ticked.is_object());
  EXPECT_EQ(ticked.as_object().get(), receiver.get());

  const ExecutionResult again = interpreter.read_property(*receiver, public_name("tick"), 0);
  ASSERT_TRUE(again.ok()) << again.message;
  EXPECT_TRUE(fo4::avm2::remove_event_listener(*dispatcher, "ping", again.value, false));
}

namespace {

fo4::abc::AbcFile holder_method_file(avm2_test::ScriptBuilder& script,
                                     const std::vector<std::uint8_t>& init_code) {
  const std::uint32_t holder = script.multiname("Holder");
  const std::uint32_t object = script.multiname("Object");
  const std::uint32_t tick = script.multiname("tick");
  const std::uint32_t ticked_on = script.multiname("tickedOn");
  const std::uint32_t get_tick = script.multiname("getTick");
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  avm2_test::CodeBuilder tick_code;
  tick_code.getlocal0();
  tick_code.getproperty(tick);
  tick_code.pop();
  tick_code.getlocal0();
  tick_code.getglobalscope();
  tick_code.swap();
  tick_code.setproperty(ticked_on);
  tick_code.returnvoid();
  const std::uint32_t tick_method = script.method("tick", tick_code.bytes(), 1);
  avm2_test::CodeBuilder get_code;
  get_code.getlocal0();
  get_code.getproperty(tick);
  get_code.returnvalue();
  const std::uint32_t get_method = script.method("getTick", get_code.bytes(), 1);
  const std::uint32_t init = script.method("init", init_code, 1);
  fo4::abc::AbcFile file = script.finish(init);
  fo4::abc::AbcTrait tick_trait;
  tick_trait.name = tick;
  tick_trait.kind = fo4::abc::AbcTraitKind::Method;
  tick_trait.method_index = tick_method;
  fo4::abc::AbcTrait get_trait;
  get_trait.name = get_tick;
  get_trait.kind = fo4::abc::AbcTraitKind::Method;
  get_trait.method_index = get_method;
  fo4::abc::AbcInstanceInfo instance;
  instance.name = holder;
  instance.super_index = object;
  instance.iinit = constructor;
  instance.traits = {tick_trait, get_trait};
  file.instances.push_back(instance);
  fo4::abc::AbcClassInfo klass;
  klass.cinit = constructor;
  file.classes.push_back(klass);
  return file;
}

}  // namespace

TEST(Avm2Events, BoundMethodFromACalledMethodKeepsItsReceiverAlive) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t get_tick = script.multiname("getTick");
  const std::uint32_t holder_global = script.multiname("holder");
  const std::uint32_t bound_global = script.multiname("bound");
  avm2_test::CodeBuilder init_code;
  init_code.findpropstrict(holder_global);
  init_code.getproperty(holder_global);
  init_code.callproperty(get_tick, 0);
  init_code.getglobalscope();
  init_code.swap();
  init_code.setproperty(bound_global);
  init_code.returnvoid();
  fo4::abc::AbcFile file = holder_method_file(script, init_code.bytes());

  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter{runtime};
  auto holder = std::make_shared<fo4::avm2::Object>();
  holder->set_instance_class(const_cast<fo4::avm2::Class*>(runtime.find_class("Holder")));
  const fo4::avm2::Object* holder_address = holder.get();
  std::weak_ptr<fo4::avm2::Object> watch = holder;
  Property& holder_property =
      runtime.global_object()->define_own_property(fo4::avm2::primary_key(public_name("holder")));
  holder_property.kind = fo4::avm2::PropertyKind::Value;
  holder_property.value = Value::object(holder);
  ASSERT_TRUE(interpreter.run_script(0).ok());

  Value bound;
  ASSERT_NE(runtime.scripts()[0].global, nullptr);
  ASSERT_TRUE(runtime.scripts()[0].global->read_value(public_name("bound"), bound));
  ASSERT_TRUE(bound.is_object());
  holder_property.value = Value::undefined();
  holder.reset();
  EXPECT_FALSE(watch.expired());
  watch.reset();

  const ExecutionResult called = interpreter.call_function(
      static_cast<const FunctionObject&>(*bound.as_object()), Value::undefined(), {}, 0);
  ASSERT_TRUE(called.ok()) << called.message;
  Value ticked;
  ASSERT_TRUE(runtime.global_object()->read_value(public_name("tickedOn"), ticked));
  ASSERT_TRUE(ticked.is_object());
  EXPECT_EQ(ticked.as_object().get(), holder_address);
}

TEST(Avm2Events, ReadingAMethodTwiceGivesTheSameClosureAndADuplicateListenerIsIgnored) {
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder init_code;
  init_code.returnvoid();
  fo4::abc::AbcFile file = holder_method_file(script, init_code.bytes());
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter{runtime};
  auto receiver = std::make_shared<fo4::avm2::Object>();
  receiver->set_instance_class(const_cast<fo4::avm2::Class*>(runtime.find_class("Holder")));
  auto dispatcher = make_sprite(runtime);
  ASSERT_NE(dispatcher, nullptr);

  const ExecutionResult first = interpreter.read_property(*receiver, public_name("tick"), 0);
  const ExecutionResult second = interpreter.read_property(*receiver, public_name("tick"), 0);
  ASSERT_TRUE(first.ok()) << first.message;
  ASSERT_TRUE(second.ok()) << second.message;
  ASSERT_TRUE(first.value.is_object());
  EXPECT_EQ(first.value.as_object().get(), second.value.as_object().get());
  ASSERT_TRUE(fo4::avm2::add_event_listener(*dispatcher, "ping", first.value, false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*dispatcher, "ping", second.value, false, 0));
  EXPECT_EQ(dispatcher->event_listeners().size(), 1u);
}

TEST(Avm2Events, TimerSettersUpdateDelayRepeatCountAndRunning) {
  Runtime runtime;
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter{runtime};
  auto* timer_class = const_cast<fo4::avm2::Class*>(runtime.find_class("flash.utils::Timer"));
  ASSERT_NE(timer_class, nullptr);
  auto timer = std::make_shared<TimerObject>(timer_class, 100.0, 1);

  ASSERT_TRUE(
      interpreter.write_property(*timer, public_name("delay"), fo4::avm2::Value::number(500.0), 0)
          .ok());
  ASSERT_TRUE(interpreter
                  .write_property(*timer, public_name("repeatCount"),
                                  fo4::avm2::Value::int32(3), 0)
                  .ok());
  ASSERT_TRUE(interpreter
                  .write_property(*timer, public_name("running"),
                                  fo4::avm2::Value::boolean(true), 0)
                  .ok());
  ASSERT_TRUE(interpreter
                  .write_property(*timer, public_name("currentCount"),
                                  fo4::avm2::Value::int32(99), 0)
                  .ok());
  EXPECT_DOUBLE_EQ(timer->delay(), 500.0);
  EXPECT_EQ(timer->repeat_count(), 3);
  EXPECT_TRUE(timer->running());
  EXPECT_EQ(timer->current_count(), 0);
}

TEST(Avm2Events, AbcSubclassOfEventBuildsNativeEventAndDispatches) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t event_super = script.multiname("Event", "flash.events");
  const std::uint32_t custom_name = script.multiname("CustomEvent");

  avm2_test::CodeBuilder iinit_code;
  iinit_code.getlocal0();
  iinit_code.getlocal(1);
  iinit_code.constructsuper(1);
  iinit_code.returnvoid();
  const std::uint32_t iinit = script.method("CustomEvent", iinit_code.bytes(), 2);

  avm2_test::CodeBuilder cinit_code;
  cinit_code.returnvoid();
  const std::uint32_t cinit = script.method("CustomEvent$cinit", cinit_code.bytes(), 1);

  avm2_test::CodeBuilder script_code;
  script_code.getlex(custom_name);
  script_code.pushstring(script.string_of("ping"));
  script_code.construct(1);
  script_code.returnvalue();
  const std::uint32_t init = script.method("init", script_code.bytes(), 1);

  fo4::abc::AbcFile file = script.finish(init);
  fo4::abc::AbcInstanceInfo instance;
  instance.name = custom_name;
  instance.super_index = event_super;
  instance.iinit = iinit;
  file.instances.push_back(instance);
  fo4::abc::AbcClassInfo klass;
  klass.cinit = cinit;
  file.classes.push_back(klass);
  fo4::abc::AbcTrait class_trait;
  class_trait.name = custom_name;
  class_trait.kind = fo4::abc::AbcTraitKind::Class;
  class_trait.class_index = 0;
  file.scripts[0].traits.push_back(class_trait);

  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter{runtime};
  const ExecutionResult built = interpreter.run_script(0);
  ASSERT_TRUE(built.ok()) << built.message;
  ASSERT_TRUE(built.value.is_object());
  ASSERT_EQ(built.value.as_object()->kind(), fo4::avm2::ObjectKind::Event);
  const ExecutionResult type_read =
      interpreter.read_property(*built.value.as_object(), public_name("type"), 0);
  ASSERT_TRUE(type_read.ok()) << type_read.message;
  ASSERT_TRUE(type_read.value.is_string());
  EXPECT_EQ(type_read.value.as_string(), "ping");
}

TEST(Avm2Events, AbcSubclassOfTimerBuildsNativeTimerAndTicks) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t timer_super = script.multiname("Timer", "flash.utils");
  const std::uint32_t custom_name = script.multiname("CustomTimer");
  const std::uint32_t start_name = script.multiname("start");

  avm2_test::CodeBuilder iinit_code;
  iinit_code.getlocal0();
  iinit_code.pushbyte(50);
  iinit_code.pushbyte(2);
  iinit_code.constructsuper(2);
  iinit_code.returnvoid();
  const std::uint32_t iinit = script.method("CustomTimer", iinit_code.bytes(), 1);

  avm2_test::CodeBuilder cinit_code;
  cinit_code.returnvoid();
  const std::uint32_t cinit = script.method("CustomTimer$cinit", cinit_code.bytes(), 1);

  avm2_test::CodeBuilder script_code;
  script_code.getlex(custom_name);
  script_code.construct(0);
  script_code.setlocal(1);
  script_code.getlocal(1);
  script_code.callpropvoid(start_name, 0);
  script_code.getlocal(1);
  script_code.returnvalue();
  const std::uint32_t init = script.method("init", script_code.bytes(), 2);

  fo4::abc::AbcFile file = script.finish(init);
  fo4::abc::AbcInstanceInfo instance;
  instance.name = custom_name;
  instance.super_index = timer_super;
  instance.iinit = iinit;
  file.instances.push_back(instance);
  fo4::abc::AbcClassInfo klass;
  klass.cinit = cinit;
  file.classes.push_back(klass);
  fo4::abc::AbcTrait class_trait;
  class_trait.name = custom_name;
  class_trait.kind = fo4::abc::AbcTraitKind::Class;
  class_trait.class_index = 0;
  file.scripts[0].traits.push_back(class_trait);

  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter{runtime};
  const ExecutionResult built = interpreter.run_script(0);
  ASSERT_TRUE(built.ok()) << built.message;
  ASSERT_TRUE(built.value.is_object());
  interpreter.advance_host_time(50.0);
  const ExecutionResult count_read =
      interpreter.read_property(*built.value.as_object(), public_name("currentCount"), 0);
  ASSERT_TRUE(count_read.ok()) << count_read.message;
  ASSERT_TRUE(count_read.value.is_int32());
  EXPECT_EQ(count_read.value.as_int32(), 1);
}

}  // namespace
} // namespace test_avm2_events__part2

namespace test_avm2_focus_events {
namespace {

namespace abc = fo4::abc;

using fo4::avm2::DisplayObject;
using fo4::avm2::DisplayObjectContainer;
using fo4::avm2::FunctionObject;
using fo4::avm2::Interpreter;
using fo4::avm2::Multiname;
using fo4::avm2::MultinameKind;
using fo4::avm2::Namespace;
using fo4::avm2::Property;
using fo4::avm2::Runtime;
using fo4::avm2::SwfRuntime;
using fo4::avm2::Value;

Multiname public_name(const char* name) {
  Multiname multiname;
  multiname.kind = MultinameKind::QName;
  multiname.name = name;
  multiname.namespaces.push_back(Namespace{});
  return multiname;
}

void reset_log(Runtime& runtime) {
  Property& property =
      runtime.global_object()->define_own_property(fo4::avm2::primary_key(public_name("log")));
  property.kind = fo4::avm2::PropertyKind::Value;
  property.value = Value::string(std::string{});
}

std::string read_log(Runtime& runtime) {
  Value value;
  if (!runtime.global_object()->read_value(public_name("log"), value) || !value.is_string()) {
    return {};
  }
  return value.as_string();
}

void define_global(Runtime& runtime, const char* name) {
  Property& property =
      runtime.global_object()->define_own_property(fo4::avm2::primary_key(public_name(name)));
  property.kind = fo4::avm2::PropertyKind::Value;
  property.value = Value::null();
}

const fo4::avm2::Object* related_of(Runtime& runtime, const char* holder) {
  Value event;
  if (!runtime.global_object()->read_value(public_name(holder), event) || !event.is_object()) {
    return nullptr;
  }
  Value related;
  if (!event.as_object()->read_value(public_name("relatedObject"), related) ||
      !related.is_object()) {
    return nullptr;
  }
  return related.as_object().get();
}

struct Fixture {
  avm2_test::ScriptBuilder script;
  std::vector<std::uint32_t> methods;
  abc::AbcFile file;
  Runtime runtime;
  std::unique_ptr<Interpreter> interpreter;

  std::uint32_t append_body(const std::string& tag) {
    avm2_test::CodeBuilder body;
    const std::uint32_t log_name = log_multiname();
    body.findpropstrict(log_name);
    body.dup();
    body.getproperty(log_name);
    body.pushstring(script.string_of(tag));
    body.add();
    body.initproperty(log_name);
    body.returnvoid();
    return script.method("append_" + tag, body.bytes(), 2);
  }

  std::uint32_t store_body(const std::string& tag, const std::string& holder) {
    avm2_test::CodeBuilder body;
    const std::uint32_t holder_name = script.multiname(holder);
    body.findpropstrict(holder_name);
    body.getlocal(1);
    body.initproperty(holder_name);
    body.returnvoid();
    return script.method("store_" + tag, body.bytes(), 2);
  }

  std::uint32_t log_multiname() { return script.multiname("log"); }

  void finish() {
    const std::uint32_t init = script.method("init", std::vector<std::uint8_t>{0x47}, 1);
    file = script.finish(init);
    runtime.add_file(file);
    runtime.link();
    interpreter = std::make_unique<Interpreter>(runtime);
    reset_log(runtime);
  }

  std::shared_ptr<FunctionObject> function(std::uint32_t index) {
    return std::make_shared<FunctionObject>("listener", &file, index);
  }
};

fo4::avm2::Class* class_for(Runtime& runtime, const char* name) {
  return const_cast<fo4::avm2::Class*>(runtime.find_class(name));
}

std::shared_ptr<DisplayObject> make_sprite(Runtime& runtime) {
  auto klass = class_for(runtime, "flash.display::Sprite");
  if (klass == nullptr) {
    return nullptr;
  }
  return std::static_pointer_cast<DisplayObject>(
      fo4::avm2::make_display_object(runtime, *klass));
}

using avm2_test::set_box_hit_area;

fo4::swf::SwfFile minimal_movie() {
  fo4::swf::SwfFile file;
  file.header.frame_rate = 24u * 256u;
  file.header.frame_count = 1;
  file.header.frame_size.x_max = 8000;
  file.header.frame_size.y_max = 6000;
  return file;
}

TEST(Avm2FocusEvents, RollOverAndRollOutFollowTheAncestorBoundary) {
  Fixture fixture;
  const std::uint32_t outer_over_body = fixture.append_body("o");
  const std::uint32_t inner_over_body = fixture.append_body("i");
  const std::uint32_t outer_out_body = fixture.append_body("O");
  const std::uint32_t inner_out_body = fixture.append_body("I");
  const std::uint32_t other_over_body = fixture.append_body("s");
  fixture.finish();
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(fixture.runtime, *fixture.interpreter, minimal_movie());
  ASSERT_NE(movie, nullptr);
  auto* root = static_cast<DisplayObjectContainer*>(movie->root().get());
  auto outer = make_sprite(fixture.runtime);
  auto inner = make_sprite(fixture.runtime);
  auto other = make_sprite(fixture.runtime);
  ASSERT_NE(outer, nullptr);
  ASSERT_NE(inner, nullptr);
  ASSERT_NE(other, nullptr);
  outer->set_width(100.0);
  outer->set_height(100.0);
  inner->set_width(50.0);
  inner->set_height(50.0);
  other->set_x(200.0);
  other->set_width(50.0);
  other->set_height(50.0);
  set_box_hit_area(*outer);
  set_box_hit_area(*inner);
  set_box_hit_area(*other);
  ASSERT_TRUE(root->add_child(outer));
  ASSERT_TRUE(static_cast<DisplayObjectContainer*>(outer.get())->add_child(inner));
  ASSERT_TRUE(root->add_child(other));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*outer, "rollOver",
                                            Value::object(fixture.function(outer_over_body)),
                                            false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*inner, "rollOver",
                                            Value::object(fixture.function(inner_over_body)),
                                            false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*outer, "rollOut",
                                            Value::object(fixture.function(outer_out_body)),
                                            false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*inner, "rollOut",
                                            Value::object(fixture.function(inner_out_body)),
                                            false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*other, "rollOver",
                                            Value::object(fixture.function(other_over_body)),
                                            false, 0));
  movie->mouse_move(*fixture.interpreter, 10.0, 10.0);
  EXPECT_EQ(read_log(fixture.runtime), "oi");
  movie->mouse_move(*fixture.interpreter, 20.0, 20.0);
  EXPECT_EQ(read_log(fixture.runtime), "oi");
  movie->mouse_move(*fixture.interpreter, 70.0, 70.0);
  EXPECT_EQ(read_log(fixture.runtime), "oiI");
  movie->mouse_move(*fixture.interpreter, 220.0, 10.0);
  EXPECT_EQ(read_log(fixture.runtime), "oiIOs");
}

TEST(Avm2FocusEvents, MouseDownOnATabEnabledObjectMovesStageFocus) {
  Fixture fixture;
  const std::uint32_t in_body = fixture.append_body("i");
  const std::uint32_t out_body = fixture.append_body("o");
  fixture.finish();
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(fixture.runtime, *fixture.interpreter, minimal_movie());
  ASSERT_NE(movie, nullptr);
  auto* root = static_cast<DisplayObjectContainer*>(movie->root().get());
  auto first = make_sprite(fixture.runtime);
  auto second = make_sprite(fixture.runtime);
  auto plain = make_sprite(fixture.runtime);
  ASSERT_NE(first, nullptr);
  ASSERT_NE(second, nullptr);
  ASSERT_NE(plain, nullptr);
  first->set_width(50.0);
  first->set_height(50.0);
  first->set_tab_enabled(true);
  second->set_x(100.0);
  second->set_width(50.0);
  second->set_height(50.0);
  second->set_tab_enabled(true);
  plain->set_x(200.0);
  plain->set_width(50.0);
  plain->set_height(50.0);
  set_box_hit_area(*first);
  set_box_hit_area(*second);
  set_box_hit_area(*plain);
  ASSERT_TRUE(root->add_child(first));
  ASSERT_TRUE(root->add_child(second));
  ASSERT_TRUE(root->add_child(plain));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*first, "focusIn",
                                            Value::object(fixture.function(in_body)), false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*first, "focusOut",
                                            Value::object(fixture.function(out_body)), false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*second, "focusIn",
                                            Value::object(fixture.function(in_body)), false, 0));
  movie->mouse_event(*fixture.interpreter, 10.0, 10.0, 0, true);
  EXPECT_EQ(movie->stage()->focus().get(), first.get());
  EXPECT_EQ(read_log(fixture.runtime), "i");
  movie->mouse_event(*fixture.interpreter, 110.0, 10.0, 0, true);
  EXPECT_EQ(movie->stage()->focus().get(), second.get());
  EXPECT_EQ(read_log(fixture.runtime), "ioi");
  movie->mouse_event(*fixture.interpreter, 210.0, 10.0, 0, true);
  EXPECT_EQ(movie->stage()->focus().get(), second.get());
  EXPECT_EQ(read_log(fixture.runtime), "ioi");
}

TEST(Avm2FocusEvents, RollStateSurvivesRemovingTheHoveredChild) {
  Fixture fixture;
  const std::uint32_t outer_over_body = fixture.append_body("o");
  const std::uint32_t inner_out_body = fixture.append_body("I");
  const std::uint32_t outer_out_body = fixture.append_body("O");
  fixture.finish();
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(fixture.runtime, *fixture.interpreter, minimal_movie());
  ASSERT_NE(movie, nullptr);
  auto* root = static_cast<DisplayObjectContainer*>(movie->root().get());
  auto outer = make_sprite(fixture.runtime);
  auto inner = make_sprite(fixture.runtime);
  ASSERT_NE(outer, nullptr);
  ASSERT_NE(inner, nullptr);
  outer->set_width(100.0);
  outer->set_height(100.0);
  inner->set_width(50.0);
  inner->set_height(50.0);
  set_box_hit_area(*outer);
  set_box_hit_area(*inner);
  ASSERT_TRUE(root->add_child(outer));
  ASSERT_TRUE(static_cast<DisplayObjectContainer*>(outer.get())->add_child(inner));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*outer, "rollOver",
                                            Value::object(fixture.function(outer_over_body)),
                                            false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*outer, "rollOut",
                                            Value::object(fixture.function(outer_out_body)),
                                            false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*inner, "rollOut",
                                            Value::object(fixture.function(inner_out_body)),
                                            false, 0));
  movie->mouse_move(*fixture.interpreter, 10.0, 10.0);
  EXPECT_EQ(read_log(fixture.runtime), "o");
  ASSERT_TRUE(static_cast<DisplayObjectContainer*>(outer.get())->remove_child(inner));
  movie->mouse_move(*fixture.interpreter, 70.0, 70.0);
  EXPECT_EQ(read_log(fixture.runtime), "oI");
  movie->mouse_move(*fixture.interpreter, 500.0, 500.0);
  EXPECT_EQ(read_log(fixture.runtime), "oIO");
}

TEST(Avm2FocusEvents, RollEventsCarryTheObjectMovedFromOrTo) {
  Fixture fixture;
  const std::uint32_t out_body = fixture.store_body("out", "out_event");
  const std::uint32_t over_body = fixture.store_body("over", "over_event");
  fixture.finish();
  define_global(fixture.runtime, "out_event");
  define_global(fixture.runtime, "over_event");
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(fixture.runtime, *fixture.interpreter, minimal_movie());
  ASSERT_NE(movie, nullptr);
  auto* root = static_cast<DisplayObjectContainer*>(movie->root().get());
  auto outer = make_sprite(fixture.runtime);
  auto other = make_sprite(fixture.runtime);
  ASSERT_NE(outer, nullptr);
  ASSERT_NE(other, nullptr);
  outer->set_width(100.0);
  outer->set_height(100.0);
  other->set_x(200.0);
  other->set_width(50.0);
  other->set_height(50.0);
  set_box_hit_area(*outer);
  set_box_hit_area(*other);
  ASSERT_TRUE(root->add_child(outer));
  ASSERT_TRUE(root->add_child(other));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*outer, "rollOut",
                                            Value::object(fixture.function(out_body)), false, 0));
  ASSERT_TRUE(fo4::avm2::add_event_listener(*other, "rollOver",
                                            Value::object(fixture.function(over_body)), false, 0));
  movie->mouse_move(*fixture.interpreter, 10.0, 10.0);
  movie->mouse_move(*fixture.interpreter, 220.0, 10.0);
  EXPECT_EQ(related_of(fixture.runtime, "out_event"), other.get());
  EXPECT_EQ(related_of(fixture.runtime, "over_event"), outer.get());
}

}  // namespace
} // namespace test_avm2_focus_events
