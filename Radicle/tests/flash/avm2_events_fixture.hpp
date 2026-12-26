#pragma once

#include <fo4/avm2/display.hpp>
#include <fo4/avm2/events.hpp>
#include <fo4/avm2/hit_test.hpp>
#include <fo4/avm2/runtime.hpp>
#include <fo4/avm2/value.hpp>
#include <fo4/avm2/swf_runtime.hpp>
#include <fo4/swf/swf.hpp>
#include "avm2_test_support.hpp"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace fo4::avm2_events_test {

namespace abc = fo4::abc;
using fo4::avm2::DisplayObject;
using fo4::avm2::EventObject;
using fo4::avm2::ExecutionResult;
using fo4::avm2::FunctionObject;
using fo4::avm2::Interpreter;
using fo4::avm2::MovieClip;
using fo4::avm2::Multiname;
using fo4::avm2::MultinameKind;
using fo4::avm2::Namespace;
using fo4::avm2::Property;
using fo4::avm2::Runtime;
using fo4::avm2::SwfRuntime;
using fo4::avm2::TimerObject;
using fo4::avm2::Value;

inline Multiname public_name(const char* name) {
  Multiname multiname;
  multiname.kind = MultinameKind::QName;
  multiname.name = name;
  multiname.namespaces.push_back(Namespace{});
  return multiname;
}

inline void reset_log(Runtime& runtime) {
  Property& property =
      runtime.global_object()->define_own_property(fo4::avm2::primary_key(public_name("log")));
  property.kind = fo4::avm2::PropertyKind::Value;
  property.value = Value::string(std::string{});
}

inline std::string read_log(Runtime& runtime) {
  Value value;
  if (!runtime.global_object()->read_value(public_name("log"), value) || !value.is_string()) {
    return {};
  }
  return value.as_string();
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

  std::uint32_t stop_body(const std::string& tag) {
    avm2_test::CodeBuilder body;
    const std::uint32_t log_name = log_multiname();
    const std::uint32_t stop_name = script.multiname("stopPropagation");
    body.getlocal(1);
    body.callproperty(stop_name, 0);
    body.pop();
    body.findpropstrict(log_name);
    body.dup();
    body.getproperty(log_name);
    body.pushstring(script.string_of(tag));
    body.add();
    body.initproperty(log_name);
    body.returnvoid();
    return script.method("stop_" + tag, body.bytes(), 2);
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

inline fo4::avm2::Class* class_for(Runtime& runtime, const char* name) {
  return const_cast<fo4::avm2::Class*>(runtime.find_class(name));
}

inline std::shared_ptr<DisplayObject> make_sprite(Runtime& runtime) {
  auto klass = class_for(runtime, "flash.display::Sprite");
  if (klass == nullptr) {
    return nullptr;
  }
  return std::static_pointer_cast<DisplayObject>(
      fo4::avm2::make_display_object(runtime, *klass));
}

} // namespace fo4::avm2_events_test
