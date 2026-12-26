#include <gtest/gtest.h>
#include <fo4/avm2/display.hpp>
#include <fo4/avm2/events.hpp>
#include <fo4/avm2/hit_test.hpp>
#include <fo4/avm2/runtime.hpp>
#include <fo4/avm2/value.hpp>
#include <fo4/avm2/swf_runtime.hpp>
#include <fo4/swf/swf.hpp>
#include "avm2_test_support.hpp"
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <optional>
#include <string>
#include <vector>

namespace test_avm2_display_api_loader {
namespace {

using namespace fo4::test::avm2_display;

TEST(Avm2DisplayApi, SnapshotHashCoversDrawnGeometry) {
  auto run_shape = [](bool draw) {
    Harness harness;
    avm2_test::ScriptBuilder script;
    avm2_test::CodeBuilder code;
    const std::uint32_t shape = script.multiname("Shape", "flash.display");
    code.getlex(shape);
    code.construct(0);
    code.setlocal(1);
    if (draw) {
      const std::uint32_t graphics = script.multiname("graphics");
      const std::uint32_t begin_fill = script.multiname("beginFill");
      const std::uint32_t draw_rect = script.multiname("drawRect");
      code.getlocal(1);
      code.getproperty(graphics);
      code.setlocal(2);
      code.getlocal(2);
      code.pushbyte(255);
      code.pushbyte(1);
      code.callproperty(begin_fill, 2);
      code.pop();
      code.getlocal(2);
      code.pushbyte(0);
      code.pushbyte(0);
      code.pushbyte(10);
      code.pushbyte(10);
      code.callproperty(draw_rect, 4);
      code.pop();
    }
    code.getlocal(1);
    code.returnvalue();
    const ExecutionResult result = harness.run(script, code, 3);
    EXPECT_TRUE(result.ok()) << result.message;
    if (!result.value.is_object()) {
      return fo4::avm2::FrameSnapshot{};
    }
    return fo4::avm2::build_frame_snapshot(
        static_cast<const fo4::avm2::DisplayObject&>(*result.value.as_object()));
  };
  const fo4::avm2::FrameSnapshot drawn = run_shape(true);
  const fo4::avm2::FrameSnapshot plain = run_shape(false);
  ASSERT_EQ(drawn.entries.size(), 1u);
  ASSERT_EQ(plain.entries.size(), 1u);
  EXPECT_NE(fo4::avm2::snapshot_hash(drawn), fo4::avm2::snapshot_hash(plain));
}

TEST(Avm2DisplayApi, HitTestPointHonorsShapeFlagThroughScript) {
  auto run_hit = [](int x, int y) {
    Harness harness;
    avm2_test::ScriptBuilder script;
    avm2_test::CodeBuilder code;
    const std::uint32_t shape = script.multiname("Shape", "flash.display");
    const std::uint32_t graphics = script.multiname("graphics");
    const std::uint32_t begin_fill = script.multiname("beginFill");
    const std::uint32_t draw_rect = script.multiname("drawRect");
    const std::uint32_t hit_test_point = script.multiname("hitTestPoint");
    code.getlex(shape);
    code.construct(0);
    code.setlocal(1);
    code.getlocal(1);
    code.getproperty(graphics);
    code.setlocal(2);
    code.getlocal(2);
    code.pushbyte(255);
    code.pushbyte(1);
    code.callproperty(begin_fill, 2);
    code.pop();
    code.getlocal(2);
    code.pushbyte(0);
    code.pushbyte(0);
    code.pushbyte(10);
    code.pushbyte(10);
    code.callproperty(draw_rect, 4);
    code.pop();
    code.getlocal(1);
    code.pushbyte(x);
    code.pushbyte(y);
    code.pushtrue();
    code.callproperty(hit_test_point, 3);
    code.returnvalue();
    const ExecutionResult result = harness.run(script, code, 3);
    EXPECT_TRUE(result.ok()) << result.message;
    return result.value;
  };
  EXPECT_TRUE(run_hit(5, 5).as_boolean());
  EXPECT_FALSE(run_hit(50, 50).as_boolean());
}

TEST(Avm2DisplayApi, ReportsATransformObjectWithColourTransform) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t movie_clip = script.multiname("MovieClip", "flash.display");
  const std::uint32_t transform = script.multiname("transform");
  const std::uint32_t color_transform = script.multiname("colorTransform");
  const std::uint32_t red_multiplier = script.multiname("redMultiplier");
  code.getlex(movie_clip);
  code.construct(0);
  code.getproperty(transform);
  code.getproperty(color_transform);
  code.getproperty(red_multiplier);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 1);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_DOUBLE_EQ(result.value.as_number(), 1.0);
}

TEST(Avm2DisplayApi, EventFormatToStringUsesTheEventFields) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t event_class = script.multiname("Event", "flash.events");
  const std::uint32_t format = script.multiname("formatToString");
  code.getlex(event_class);
  code.pushstring(script.string_of("timer"));
  code.pushtrue();
  code.pushfalse();
  code.construct(3);
  code.pushstring(script.string_of("Event"));
  code.callproperty(format, 1);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 1);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_string());
  EXPECT_NE(result.value.as_string().find("type=\"timer\""), std::string::npos);
  EXPECT_NE(result.value.as_string().find("bubbles=true"), std::string::npos);
}

TEST(Avm2DisplayApi, LoaderExposesALoaderInfoWithAnApplicationDomain) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t loader = script.multiname("Loader", "flash.display");
  const std::uint32_t info = script.multiname("contentLoaderInfo");
  const std::uint32_t domain = script.multiname("applicationDomain");
  code.getlex(loader);
  code.construct(0);
  code.getproperty(info);
  code.getproperty(domain);
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 1);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  EXPECT_EQ(result.value.as_object()->instance_class()->name, "flash.system::ApplicationDomain");
}

TEST(Avm2DisplayApi, ContentLoaderInfoIsTheSameObjectOnEveryRead) {
  Harness harness;
  avm2_test::ScriptBuilder script;
  avm2_test::CodeBuilder code;
  const std::uint32_t loader = script.multiname("Loader", "flash.display");
  const std::uint32_t info = script.multiname("contentLoaderInfo");
  code.getlex(loader);
  code.construct(0);
  code.setlocal(1);
  code.getlocal(1);
  code.getproperty(info);
  code.getlocal(1);
  code.getproperty(info);
  code.strictequals();
  code.returnvalue();
  const ExecutionResult result = harness.run(script, code, 2);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_boolean());
  EXPECT_TRUE(result.value.as_boolean());
}

TEST(Avm2DisplayApi, DisplayPropertyResolvesThroughTheScopeChain) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t x = script.multiname("x");
  avm2_test::CodeBuilder read_code;
  read_code.getlocal0();
  read_code.pushscope();
  read_code.getlex(x);
  read_code.returnvalue();
  const std::uint32_t read_method = script.method("readX", read_code.bytes(), 1);
  avm2_test::CodeBuilder init_code;
  init_code.returnvoid();
  const std::uint32_t init = script.method("init", init_code.bytes(), 1);
  abc::AbcFile file = script.finish(init);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter{runtime};
  auto sprite = fo4::avm2::make_display_object(
      runtime, *const_cast<fo4::avm2::Class*>(runtime.find_class("flash.display::Sprite")));
  ASSERT_NE(sprite, nullptr);
  sprite->set_x(5.0);
  const fo4::avm2::FunctionObject read("readX", &file, read_method);
  const ExecutionResult result =
      interpreter.call_function(read, fo4::avm2::Value::object(sprite), {}, 0);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_number_like());
  EXPECT_EQ(result.value.as_number(), 5.0);
}

TEST(Avm2DisplayApi, ClassExtendingSpriteConstructsADisplayObject) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t panel = script.multiname("Panel");
  const std::uint32_t sprite = script.multiname("Sprite", "flash.display");
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  avm2_test::CodeBuilder script_code;
  script_code.getlex(sprite);
  script_code.newclass(0);
  script_code.construct(0);
  script_code.returnvalue();
  const std::uint32_t script_method = script.method("init", script_code.bytes(), 1);
  abc::AbcFile file = script.finish(script_method);
  abc::AbcInstanceInfo instance;
  instance.name = panel;
  instance.super_index = sprite;
  instance.iinit = constructor;
  file.instances.push_back(instance);
  abc::AbcClassInfo klass;
  klass.cinit = constructor;
  file.classes.push_back(klass);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter{runtime};
  const ExecutionResult result = interpreter.run_script(0);
  ASSERT_TRUE(result.ok()) << result.message;
  ASSERT_TRUE(result.value.is_object());
  EXPECT_EQ(result.value.as_object()->kind(), fo4::avm2::ObjectKind::Display);
  ASSERT_NE(result.value.as_object()->instance_class(), nullptr);
  EXPECT_EQ(result.value.as_object()->instance_class()->name, "Panel");
}

TEST(Avm2DisplayApi, LoaderInfoIsAnEventDispatcher) {
  Runtime runtime;
  ASSERT_TRUE(runtime.link().ok());
  const fo4::avm2::Class* loader_info = runtime.find_class("flash.display::LoaderInfo");
  const fo4::avm2::Class* dispatcher = runtime.find_class("flash.events::EventDispatcher");
  ASSERT_NE(loader_info, nullptr);
  ASSERT_NE(dispatcher, nullptr);
  EXPECT_TRUE(loader_info->is_subclass_of(dispatcher));
}

TEST(Avm2DisplayApi, AbcGetterOverridesTheNativeDisplayProperty) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t panel = script.multiname("Panel");
  const std::uint32_t sprite = script.multiname("Sprite", "flash.display");
  const std::uint32_t width = script.multiname("width");
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  avm2_test::CodeBuilder getter_code;
  getter_code.pushbyte(42);
  getter_code.returnvalue();
  const std::uint32_t getter = script.method("getWidth", getter_code.bytes(), 1);
  avm2_test::CodeBuilder script_code;
  script_code.getlex(sprite);
  script_code.newclass(0);
  script_code.construct(0);
  script_code.returnvalue();
  const std::uint32_t script_method = script.method("init", script_code.bytes(), 1);
  abc::AbcFile file = script.finish(script_method);
  abc::AbcTrait getter_trait;
  getter_trait.name = width;
  getter_trait.kind = abc::AbcTraitKind::Getter;
  getter_trait.method_index = getter;
  abc::AbcInstanceInfo instance;
  instance.name = panel;
  instance.super_index = sprite;
  instance.iinit = constructor;
  instance.traits.push_back(getter_trait);
  file.instances.push_back(instance);
  abc::AbcClassInfo klass;
  klass.cinit = constructor;
  file.classes.push_back(klass);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter{runtime};
  const ExecutionResult made = interpreter.run_script(0);
  ASSERT_TRUE(made.ok()) << made.message;
  ASSERT_TRUE(made.value.is_object());
  fo4::avm2::Multiname multiname;
  multiname.name = "width";
  multiname.namespaces.push_back(fo4::avm2::Namespace{});
  const ExecutionResult read =
      interpreter.read_property(*made.value.as_object(), multiname, 0);
  ASSERT_TRUE(read.ok()) << read.message;
  ASSERT_TRUE(read.value.is_number_like());
  EXPECT_EQ(read.value.as_number(), 42.0);
}

TEST(Avm2DisplayApi, ChildInstanceNameIsAPropertyOfItsParent) {
  Runtime runtime;
  ASSERT_TRUE(runtime.link().ok());
  auto clip = std::dynamic_pointer_cast<fo4::avm2::MovieClip>(fo4::avm2::make_display_object(
      runtime, *const_cast<fo4::avm2::Class*>(runtime.find_class("flash.display::MovieClip"))));
  auto child = fo4::avm2::make_display_object(
      runtime, *const_cast<fo4::avm2::Class*>(runtime.find_class("flash.display::Sprite")));
  ASSERT_NE(clip, nullptr);
  ASSERT_NE(child, nullptr);
  child->set_name("List_mc");
  ASSERT_TRUE(static_cast<fo4::avm2::DisplayObjectContainer*>(clip.get())->add_child(child));
  Interpreter interpreter{runtime};
  fo4::avm2::Multiname multiname;
  multiname.name = "List_mc";
  multiname.namespaces.push_back(fo4::avm2::Namespace{});
  const ExecutionResult read = interpreter.read_property(*clip, multiname, 0);
  ASSERT_TRUE(read.ok()) << read.message;
  ASSERT_TRUE(read.value.is_object());
  EXPECT_EQ(read.value.as_object().get(), static_cast<fo4::avm2::Object*>(child.get()));
}

TEST(Avm2DisplayApi, SuperAccessorsReachTheNativeDisplayProperty) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t panel = script.multiname("Panel");
  const std::uint32_t sprite = script.multiname("Sprite", "flash.display");
  const std::uint32_t width = script.multiname("x");
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  avm2_test::CodeBuilder getter_code;
  getter_code.getlocal0();
  getter_code.getsuper(width);
  getter_code.returnvalue();
  const std::uint32_t getter = script.method("getWidth", getter_code.bytes(), 1);
  avm2_test::CodeBuilder setter_code;
  setter_code.getlocal0();
  setter_code.getlocal(1);
  setter_code.setsuper(width);
  setter_code.returnvoid();
  const std::uint32_t setter = script.method("setWidth", setter_code.bytes(), 2);
  avm2_test::CodeBuilder script_code;
  script_code.getlex(sprite);
  script_code.newclass(0);
  script_code.construct(0);
  script_code.returnvalue();
  const std::uint32_t script_method = script.method("init", script_code.bytes(), 1);
  abc::AbcFile file = script.finish(script_method);
  abc::AbcTrait getter_trait;
  getter_trait.name = width;
  getter_trait.kind = abc::AbcTraitKind::Getter;
  getter_trait.method_index = getter;
  abc::AbcTrait setter_trait;
  setter_trait.name = width;
  setter_trait.kind = abc::AbcTraitKind::Setter;
  setter_trait.method_index = setter;
  abc::AbcInstanceInfo instance;
  instance.name = panel;
  instance.super_index = sprite;
  instance.iinit = constructor;
  instance.traits = {getter_trait, setter_trait};
  file.instances.push_back(instance);
  abc::AbcClassInfo klass;
  klass.cinit = constructor;
  file.classes.push_back(klass);
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter{runtime};
  const ExecutionResult made = interpreter.run_script(0);
  ASSERT_TRUE(made.ok()) << made.message;
  ASSERT_TRUE(made.value.is_object());
  fo4::avm2::Multiname multiname;
  multiname.name = "x";
  multiname.namespaces.push_back(fo4::avm2::Namespace{});
  const ExecutionResult wrote = interpreter.write_property(
      *made.value.as_object(), multiname, fo4::avm2::Value::number(50.0), 0);
  ASSERT_TRUE(wrote.ok()) << wrote.message;
  const ExecutionResult read = interpreter.read_property(*made.value.as_object(), multiname, 0);
  ASSERT_TRUE(read.ok()) << read.message;
  ASSERT_TRUE(read.value.is_number_like());
  EXPECT_EQ(read.value.as_number(), 50.0);
}

TEST(Avm2DisplayApi, SuperGetterRunsTheSuperclassAccessor) {
  avm2_test::ScriptBuilder script;
  const std::uint32_t base = script.multiname("Base");
  const std::uint32_t derived = script.multiname("Derived");
  const std::uint32_t sprite = script.multiname("Sprite", "flash.display");
  const std::uint32_t label = script.multiname("label");
  avm2_test::CodeBuilder constructor_code;
  constructor_code.returnvoid();
  const std::uint32_t constructor = script.method("ctor", constructor_code.bytes(), 1);
  avm2_test::CodeBuilder base_code;
  base_code.pushbyte(7);
  base_code.returnvalue();
  const std::uint32_t base_getter = script.method("baseLabel", base_code.bytes(), 1);
  avm2_test::CodeBuilder derived_code;
  derived_code.getlocal0();
  derived_code.getsuper(label);
  derived_code.pushbyte(1);
  derived_code.add();
  derived_code.returnvalue();
  const std::uint32_t derived_getter = script.method("derivedLabel", derived_code.bytes(), 1);
  avm2_test::CodeBuilder script_code;
  script_code.getlex(sprite);
  script_code.newclass(0);
  script_code.newclass(1);
  script_code.construct(0);
  script_code.returnvalue();
  const std::uint32_t script_method = script.method("init", script_code.bytes(), 1);
  abc::AbcFile file = script.finish(script_method);
  abc::AbcTrait base_trait;
  base_trait.name = label;
  base_trait.kind = abc::AbcTraitKind::Getter;
  base_trait.method_index = base_getter;
  abc::AbcTrait derived_trait;
  derived_trait.name = label;
  derived_trait.kind = abc::AbcTraitKind::Getter;
  derived_trait.method_index = derived_getter;
  abc::AbcInstanceInfo base_instance;
  base_instance.name = base;
  base_instance.super_index = sprite;
  base_instance.iinit = constructor;
  base_instance.traits = {base_trait};
  file.instances.push_back(base_instance);
  abc::AbcInstanceInfo derived_instance;
  derived_instance.name = derived;
  derived_instance.super_index = base;
  derived_instance.iinit = constructor;
  derived_instance.traits = {derived_trait};
  file.instances.push_back(derived_instance);
  for (int index = 0; index < 2; ++index) {
    abc::AbcClassInfo klass;
    klass.cinit = constructor;
    file.classes.push_back(klass);
  }
  Runtime runtime;
  ASSERT_TRUE(runtime.add_file(file).ok());
  ASSERT_TRUE(runtime.link().ok());
  Interpreter interpreter{runtime};
  const ExecutionResult made = interpreter.run_script(0);
  ASSERT_TRUE(made.ok()) << made.message;
  ASSERT_TRUE(made.value.is_object());
  fo4::avm2::Multiname multiname;
  multiname.name = "label";
  multiname.namespaces.push_back(fo4::avm2::Namespace{});
  const ExecutionResult read = interpreter.read_property(*made.value.as_object(), multiname, 0);
  ASSERT_TRUE(read.ok()) << read.message;
  ASSERT_TRUE(read.value.is_number_like());
  EXPECT_EQ(read.value.as_number(), 8.0);
}

}  // namespace
} // namespace test_avm2_display_api_loader

namespace test_avm2_snapshot {
namespace {

using fo4::avm2::Class;
using fo4::avm2::DisplayObject;
using fo4::avm2::FrameSnapshot;
using fo4::avm2::Interpreter;
using fo4::avm2::Runtime;
using fo4::avm2::SnapshotColorTransform;
using fo4::avm2::SnapshotEntryKind;
using fo4::avm2::SnapshotSoundEvent;
using fo4::avm2::SwfRuntime;
using fo4::avm2::TextFieldObject;

fo4::swf::SwfTag make_tag(std::uint16_t code) {
  fo4::swf::SwfTag tag;
  tag.code = code;
  return tag;
}

fo4::swf::SwfTag place_tag(std::uint16_t depth, std::uint16_t character, double x, double y,
                           const char* name = nullptr) {
  fo4::swf::SwfTag tag = make_tag(fo4::swf::tag::kPlaceObject2);
  fo4::swf::SwfPlacement placement;
  placement.depth = depth;
  placement.character_id = character;
  fo4::swf::SwfMatrix matrix;
  matrix.translate_x = static_cast<std::int32_t>(x * 20.0);
  matrix.translate_y = static_cast<std::int32_t>(y * 20.0);
  placement.matrix = matrix;
  if (name != nullptr) {
    placement.name = std::string{name};
  }
  tag.placement = placement;
  return tag;
}

fo4::swf::SwfTag symbol_class_tag(std::uint16_t character, const char* name) {
  fo4::swf::SwfTag tag = make_tag(fo4::swf::tag::kSymbolClass);
  const std::uint16_t count = 1;
  tag.payload.push_back(static_cast<std::byte>(count & 0xFFu));
  tag.payload.push_back(std::byte{0});
  tag.payload.push_back(static_cast<std::byte>(character & 0xFFu));
  tag.payload.push_back(static_cast<std::byte>((character >> 8u) & 0xFFu));
  for (const char letter : std::string{name}) {
    tag.payload.push_back(static_cast<std::byte>(letter));
  }
  tag.payload.push_back(std::byte{0});
  return tag;
}

fo4::swf::SwfTag sprite_tag(std::uint16_t sprite_id, std::uint16_t frames,
                            std::vector<fo4::swf::SwfTag> children) {
  fo4::swf::SwfTag tag = make_tag(fo4::swf::tag::kDefineSprite);
  tag.sprite_id = sprite_id;
  tag.sprite_frame_count = frames;
  tag.children = std::move(children);
  return tag;
}

fo4::swf::SwfFile build_movie() {
  fo4::swf::SwfFile file;
  file.header.frame_rate = 24u * 256u;
  file.header.frame_count = 2;
  file.header.frame_size.x_max = 8000;
  file.header.frame_size.y_max = 6000;

  std::vector<fo4::swf::SwfTag> sprite_children;
  sprite_children.push_back(place_tag(1, 100, 1.0, 2.0, "shape"));
  sprite_children.push_back(make_tag(fo4::swf::tag::kShowFrame));
  sprite_children.push_back(make_tag(fo4::swf::tag::kShowFrame));

  std::vector<fo4::swf::SwfTag> root;
  root.push_back(symbol_class_tag(5, "flash.text::TextField"));
  root.push_back(sprite_tag(10, 2, std::move(sprite_children)));
  root.push_back(place_tag(1, 10, 0.0, 0.0, "loader"));
  root.push_back(make_tag(fo4::swf::tag::kShowFrame));
  root.push_back(place_tag(2, 5, 10.0, 20.0, "label"));
  root.push_back(make_tag(fo4::swf::tag::kShowFrame));
  file.tags = std::move(root);
  return file;
}

struct Harness {
  Runtime runtime;
  Interpreter interpreter{runtime};

  Harness() { runtime.link(); }
};

const DisplayObject* child_at(const DisplayObject& parent, std::size_t index) {
  const auto& container = static_cast<const fo4::avm2::DisplayObjectContainer&>(parent);
  return index < container.children().size() ? container.children()[index].get() : nullptr;
}

TEST(Avm2Snapshot, FlattensTheDisplayTreeWithComposedTransforms) {
  Harness harness;
  const fo4::swf::SwfFile file = build_movie();
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(harness.runtime, harness.interpreter, file);
  ASSERT_NE(movie, nullptr);
  const FrameSnapshot snapshot = movie->take_snapshot();
  ASSERT_EQ(snapshot.entries.size(), 3u);
  EXPECT_EQ(snapshot.entries[0].path, "");
  EXPECT_EQ(snapshot.entries[1].path, "/0");
  EXPECT_EQ(snapshot.entries[2].path, "/0/0");
  const std::shared_ptr<DisplayObject> sprite = fo4::avm2::make_display_object(
      harness.runtime,
      *const_cast<fo4::avm2::Class*>(harness.runtime.find_class("flash.display::Sprite")));
  ASSERT_NE(sprite, nullptr);
  sprite->set_name("added_to_stage");
  ASSERT_TRUE(movie->stage()->add_child(sprite));
  const FrameSnapshot with_stage_child = movie->take_snapshot();
  ASSERT_EQ(with_stage_child.entries.size(), 4u);
  EXPECT_EQ(with_stage_child.entries[3].path, "/stage/1");
  EXPECT_EQ(with_stage_child.entries[3].name, "added_to_stage");
  EXPECT_EQ(snapshot.entries[1].name, "loader");
  EXPECT_EQ(snapshot.entries[2].name, "shape");
  EXPECT_EQ(snapshot.entries[1].character_id, 10u);
  EXPECT_EQ(snapshot.entries[2].character_id, 100u);
  EXPECT_EQ(snapshot.entries[2].kind, SnapshotEntryKind::Shape);
  EXPECT_DOUBLE_EQ(snapshot.entries[2].matrix.tx, 1.0);
  EXPECT_DOUBLE_EQ(snapshot.entries[2].matrix.ty, 2.0);
}

TEST(Avm2Snapshot, IncludesPlacedTextFieldRuns) {
  Harness harness;
  const fo4::swf::SwfFile file = build_movie();
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(harness.runtime, harness.interpreter, file);
  ASSERT_NE(movie, nullptr);
  movie->advance(harness.interpreter, 1.0 / 24.0);
  const DisplayObject* placed = child_at(*movie->root(), 1);
  ASSERT_NE(placed, nullptr);
  ASSERT_TRUE(placed->is_text_field());
  auto* text_field = static_cast<TextFieldObject*>(const_cast<DisplayObject*>(placed));
  text_field->set_text("AB");
  const FrameSnapshot snapshot = movie->snapshot();
  const fo4::avm2::SnapshotEntry* text_entry = nullptr;
  for (const auto& entry : snapshot.entries) {
    if (entry.kind == SnapshotEntryKind::Text) {
      text_entry = &entry;
    }
  }
  ASSERT_NE(text_entry, nullptr);
  ASSERT_EQ(text_entry->runs.size(), 1u);
  ASSERT_EQ(text_entry->runs[0].glyphs.size(), 2u);
  EXPECT_DOUBLE_EQ(text_entry->runs[0].glyphs[1].x, 6.0);
  EXPECT_DOUBLE_EQ(text_entry->runs[0].glyphs[1].advance, 6.0);
}

TEST(Avm2Snapshot, SnapshotHashIsStableForTheSameTree) {
  Harness harness;
  const fo4::swf::SwfFile file = build_movie();
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(harness.runtime, harness.interpreter, file);
  ASSERT_NE(movie, nullptr);
  movie->advance(harness.interpreter, 1.0 / 24.0);
  const FrameSnapshot first = movie->snapshot();
  const FrameSnapshot second = movie->snapshot();
  EXPECT_EQ(first, second);
  EXPECT_EQ(fo4::avm2::snapshot_hash(first), fo4::avm2::snapshot_hash(second));
}

TEST(Avm2Snapshot, IdenticalRunsProduceIdenticalSnapshotHashes) {
  const fo4::swf::SwfFile file = build_movie();
  const auto run_once = [&file]() {
    std::vector<std::uint64_t> hashes;
    Harness harness;
    const std::shared_ptr<SwfRuntime> movie =
        SwfRuntime::create(harness.runtime, harness.interpreter, file);
    if (movie == nullptr) {
      return hashes;
    }
    hashes.push_back(fo4::avm2::snapshot_hash(movie->take_snapshot()));
    for (const double dt : {1.0 / 48.0, 1.0 / 48.0, 1.0 / 24.0, 1.0 / 24.0}) {
      movie->advance(harness.interpreter, dt);
      hashes.push_back(fo4::avm2::snapshot_hash(movie->take_snapshot()));
    }
    return hashes;
  };
  const std::vector<std::uint64_t> first = run_once();
  const std::vector<std::uint64_t> second = run_once();
  ASSERT_FALSE(first.empty());
  EXPECT_EQ(first, second);
}

TEST(Avm2Snapshot, SoundQueueIsDrainedByTheSnapshot) {
  Harness harness;
  const fo4::swf::SwfFile file = build_movie();
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(harness.runtime, harness.interpreter, file);
  ASSERT_NE(movie, nullptr);
  SnapshotSoundEvent event;
  event.kind = SnapshotSoundEvent::Kind::Play;
  event.sound_id = 7;
  event.volume = 0.5;
  movie->sound_events().push(event);
  const FrameSnapshot first = movie->take_snapshot();
  ASSERT_EQ(first.sounds.size(), 1u);
  EXPECT_EQ(first.sounds[0], event);
  EXPECT_TRUE(movie->sound_events().empty());
  const FrameSnapshot second = movie->take_snapshot();
  EXPECT_TRUE(second.sounds.empty());
}

TEST(Avm2Snapshot, ColorOffsetsOutsideTheIntRangeClampToIt) {
  Class klass;
  klass.name = "flash.display::Sprite";
  const auto object = std::make_shared<DisplayObject>(&klass);
  const double add[4] = {1e300, -1e300, std::numeric_limits<double>::quiet_NaN(), 12.0};
  object->set_color_add(add);
  const FrameSnapshot snapshot = fo4::avm2::build_frame_snapshot(*object);
  ASSERT_EQ(snapshot.entries.size(), 1u);
  const SnapshotColorTransform& color = snapshot.entries[0].color;
  EXPECT_EQ(color.red_offset, std::numeric_limits<std::int32_t>::max());
  EXPECT_EQ(color.green_offset, std::numeric_limits<std::int32_t>::min());
  EXPECT_EQ(color.blue_offset, 0);
  EXPECT_EQ(color.alpha_offset, 12);
}

TEST(Avm2Snapshot, HiddenPlacementStaysInTheSnapshotFlagged) {
  // Detects: a visible=false placement that the snapshot drops or reports as visible; the host must still receive it flagged.
  Harness harness;
  fo4::swf::SwfFile file = build_movie();
  fo4::swf::SwfTag hidden = place_tag(3, 6, 1.0, 1.0, "hidden");
  hidden.placement->visible = false;
  hidden.placement->blend_mode = std::uint8_t{8};
  hidden.placement->ratio = std::uint16_t{3};
  file.tags.insert(file.tags.begin() + 2, hidden);
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(harness.runtime, harness.interpreter, file);
  ASSERT_NE(movie, nullptr);
  const FrameSnapshot snapshot = movie->take_snapshot();
  const fo4::avm2::SnapshotEntry* entry = nullptr;
  for (const auto& candidate : snapshot.entries) {
    if (candidate.name == "hidden") {
      entry = &candidate;
    }
  }
  ASSERT_NE(entry, nullptr);
  EXPECT_FALSE(entry->visible);
  EXPECT_EQ(entry->blend_mode, std::uint8_t{8});
  EXPECT_EQ(entry->ratio, std::optional<std::uint16_t>{3});
}

TEST(Avm2Snapshot, PlacedRatioFiltersAndCacheChangeTheSnapshotHash) {
  // Detects: a placed ratio, filter list or cacheAsBitmap flag that the snapshot hash skips; the hash must change with each one.
  Harness harness;
  const fo4::swf::SwfFile file = build_movie();
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(harness.runtime, harness.interpreter, file);
  ASSERT_NE(movie, nullptr);
  const std::shared_ptr<DisplayObject> loader = movie->root()->child_at(0);
  ASSERT_NE(loader, nullptr);
  const std::uint64_t before = fo4::avm2::snapshot_hash(movie->snapshot());
  loader->set_ratio(std::uint16_t{7});
  const std::uint64_t with_ratio = fo4::avm2::snapshot_hash(movie->snapshot());
  EXPECT_NE(with_ratio, before);
  fo4::swf::SwfFilter shadow;
  shadow.blur_x = 2.0;
  loader->set_placed_filters({shadow});
  const std::uint64_t with_filter = fo4::avm2::snapshot_hash(movie->snapshot());
  EXPECT_NE(with_filter, with_ratio);
  shadow.blur_x = 3.0;
  loader->set_placed_filters({shadow});
  const std::uint64_t with_blur = fo4::avm2::snapshot_hash(movie->snapshot());
  EXPECT_NE(with_blur, with_filter);
  loader->set_cache_as_bitmap(true);
  EXPECT_NE(fo4::avm2::snapshot_hash(movie->snapshot()), with_blur);
}

TEST(Avm2Snapshot, ScriptMovedTimelineChildKeepsItsPositionWhenTheFrameRebuilds) {
  // Detects: a one-frame clip re-applying the authored matrix on every tick, undoing a script write to x; a script-moved child must keep its transform.
  Harness harness;
  fo4::swf::SwfFile file;
  file.header.frame_rate = 24u * 256u;
  file.header.frame_count = 1;
  file.header.frame_size.x_max = 8000;
  file.header.frame_size.y_max = 6000;
  std::vector<fo4::swf::SwfTag> bar_children;
  bar_children.push_back(place_tag(1, 100, 1.0, 2.0, "bracket"));
  bar_children.push_back(place_tag(2, 101, 3.0, 4.0, "other"));
  bar_children.push_back(make_tag(fo4::swf::tag::kShowFrame));
  file.tags.push_back(sprite_tag(10, 1, std::move(bar_children)));
  file.tags.push_back(place_tag(1, 10, 0.0, 0.0, "bar"));
  file.tags.push_back(make_tag(fo4::swf::tag::kShowFrame));
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(harness.runtime, harness.interpreter, file);
  ASSERT_NE(movie, nullptr);
  ASSERT_TRUE(
      movie->set_property(harness.interpreter, "bar.bracket.x", fo4::avm2::Value::number(-91.0))
          .ok());
  for (int frame = 0; frame < 3; ++frame) {
    movie->advance(harness.interpreter, 1.0 / 24.0);
  }
  const FrameSnapshot snapshot = movie->take_snapshot();
  const fo4::avm2::SnapshotEntry* bracket = nullptr;
  const fo4::avm2::SnapshotEntry* other = nullptr;
  for (const auto& entry : snapshot.entries) {
    if (entry.name == "bracket") {
      bracket = &entry;
    } else if (entry.name == "other") {
      other = &entry;
    }
  }
  ASSERT_NE(bracket, nullptr);
  ASSERT_NE(other, nullptr);
  EXPECT_DOUBLE_EQ(bracket->matrix.tx, -91.0);
  EXPECT_DOUBLE_EQ(bracket->matrix.ty, 2.0);
  EXPECT_DOUBLE_EQ(other->matrix.tx, 3.0);
}

TEST(Avm2Snapshot, ScriptMoveDoesNotCarryOverToALaterPlacementAtTheSameDepth) {
  // Detects: a frame jump reusing the object of an ended placement and keeping its scripted x, so the fresh placement's authored matrix is lost.
  Harness harness;
  fo4::swf::SwfFile file;
  file.header.frame_rate = 24u * 256u;
  file.header.frame_count = 3;
  file.header.frame_size.x_max = 8000;
  file.header.frame_size.y_max = 6000;
  fo4::swf::SwfTag removal = make_tag(fo4::swf::tag::kRemoveObject2);
  removal.removal = fo4::swf::SwfRemoval{std::nullopt, 1};
  file.tags.push_back(place_tag(1, 100, 1.0, 2.0, "bracket"));
  file.tags.push_back(make_tag(fo4::swf::tag::kShowFrame));
  file.tags.push_back(std::move(removal));
  file.tags.push_back(make_tag(fo4::swf::tag::kShowFrame));
  file.tags.push_back(place_tag(1, 100, 10.0, 2.0, "bracket"));
  file.tags.push_back(make_tag(fo4::swf::tag::kShowFrame));
  const std::shared_ptr<SwfRuntime> movie =
      SwfRuntime::create(harness.runtime, harness.interpreter, file);
  ASSERT_NE(movie, nullptr);
  ASSERT_TRUE(
      movie->set_property(harness.interpreter, "bracket.x", fo4::avm2::Value::number(-91.0)).ok());
  ASSERT_TRUE(movie->root()->goto_frame(harness.interpreter, 3, false).ok());
  const FrameSnapshot snapshot = movie->take_snapshot();
  const fo4::avm2::SnapshotEntry* bracket = nullptr;
  for (const auto& entry : snapshot.entries) {
    if (entry.name == "bracket") {
      bracket = &entry;
    }
  }
  ASSERT_NE(bracket, nullptr);
  EXPECT_DOUBLE_EQ(bracket->matrix.tx, 10.0);
}

}  // namespace
} // namespace test_avm2_snapshot
