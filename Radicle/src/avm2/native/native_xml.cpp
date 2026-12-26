#include <fo4/avm2/value.hpp>
#include <fo4/avm2/runtime.hpp>
#include <fo4/avm2/events.hpp>

#include "../interpreter_internal.hpp"
#include "../native_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

// --- Merged from native/native_xml.cpp ---
namespace fo4::avm2 {

namespace {

XmlObject* xml_self(const Value& self) {
  if (!self.is_object() || self.as_object()->kind() != ObjectKind::Xml) {
    return nullptr;
  }
  return static_cast<XmlObject*>(self.as_object().get());
}

Value make_xml(Interpreter& interpreter, bool list, std::vector<std::shared_ptr<XmlNode>> nodes) {
  Class* klass = const_cast<Class*>(interpreter.runtime().find_class(list ? "XMLList" : "XML"));
  return Value::object(std::make_shared<XmlObject>(klass, std::move(nodes), list));
}

void add_instance_trait(Class& klass, const char* name, TraitKind kind, native::Id id) {
  auto function = std::make_shared<FunctionObject>(name, nullptr, kNoMethod);
  function->set_native_id(static_cast<std::uint32_t>(id));
  function->set_owner_class(&klass);
  Trait trait;
  trait.multiname = builtin_name(name);
  trait.kind = kind;
  trait.function = std::move(function);
  klass.instance_traits.push_back(std::move(trait));
}

ExecutionResult type_failure(std::string message) {
  ExecutionResult failure;
  failure.status = InterpreterStatus::TypeError;
  failure.message = std::move(message);
  return failure;
}

ExecutionResult convert(Interpreter& interpreter, const Value& argument, bool list) {
  if (argument.is_object() && argument.as_object()->kind() == ObjectKind::Xml) {
    const auto& source = static_cast<const XmlObject&>(*argument.as_object());
    if (list) {
      return native_value(make_xml(interpreter, true, source.nodes()));
    }
    if (!source.is_list()) {
      return native_value(argument);
    }
    if (source.nodes().size() != 1) {
      return type_failure("an XMLList of " + std::to_string(source.nodes().size()) +
                          " nodes does not convert to XML");
    }
    return native_value(make_xml(interpreter, false, source.nodes()));
  }
  if (argument.is_nullish()) {
    return native_value(make_xml(interpreter, list, {}));
  }
  std::vector<std::shared_ptr<XmlNode>> nodes;
  std::string message;
  if (!parse_xml(to_string(argument), list, nodes, message)) {
    return type_failure(message);
  }
  return native_value(make_xml(interpreter, list, std::move(nodes)));
}

ExecutionResult children(Interpreter& interpreter, const Value& self) {
  XmlObject* object = xml_self(self);
  if (object == nullptr) {
    return native_value(Value::undefined());
  }
  std::vector<std::shared_ptr<XmlNode>> found;
  for (const auto& node : object->nodes()) {
    if (node->kind == XmlNode::Kind::Element) {
      found.insert(found.end(), node->children.begin(), node->children.end());
    }
  }
  return native_value(make_xml(interpreter, true, std::move(found)));
}

ExecutionResult text_children(Interpreter& interpreter, const Value& self) {
  XmlObject* object = xml_self(self);
  if (object == nullptr) {
    return native_value(Value::undefined());
  }
  std::vector<std::shared_ptr<XmlNode>> found;
  for (const auto& node : object->nodes()) {
    if (node->kind != XmlNode::Kind::Element) {
      continue;
    }
    for (const auto& child : node->children) {
      if (child->kind == XmlNode::Kind::Text) {
        found.push_back(child);
      }
    }
  }
  return native_value(make_xml(interpreter, true, std::move(found)));
}

ExecutionResult length_of(const Value& self) {
  XmlObject* object = xml_self(self);
  if (object == nullptr) {
    return native_value(Value::undefined());
  }
  return native_value(Value::number(static_cast<double>(object->nodes().size())));
}

ExecutionResult text_of(const Value& self) {
  XmlObject* object = xml_self(self);
  if (object == nullptr) {
    return native_value(Value::undefined());
  }
  return native_value(Value::string(xml_default_string(*object)));
}

ExecutionResult markup_of(const Value& self) {
  XmlObject* object = xml_self(self);
  if (object == nullptr) {
    return native_value(Value::undefined());
  }
  std::string markup;
  for (std::size_t index = 0; index < object->nodes().size(); ++index) {
    if (index != 0) {
      markup += "\n";
    }
    markup += xml_markup(*object->nodes()[index]);
  }
  return native_value(Value::string(markup));
}

ExecutionResult copy_of(const Value& self) {
  XmlObject* object = xml_self(self);
  if (object == nullptr) {
    return native_value(Value::undefined());
  }
  std::vector<std::shared_ptr<XmlNode>> copies;
  const auto document_nodes = std::make_shared<std::size_t>(0);
  for (const auto& node : object->nodes()) {
    copies.push_back(copy_xml_node(*node, document_nodes));
  }
  return native_value(Value::object(std::make_shared<XmlObject>(
      object->instance_class(), std::move(copies), object->is_list())));
}

constexpr const char* kXmlNodeLimitMessage = "the XML has more nodes than the limit";
constexpr const char* kXmlDepthLimitMessage = "the XML would nest deeper than the limit";

std::size_t subtree_size(const XmlNode& node) {
  std::size_t count = 1;
  for (const auto& attribute : node.attributes) {
    count += subtree_size(*attribute);
  }
  for (const auto& child : node.children) {
    count += subtree_size(*child);
  }
  return count;
}

std::shared_ptr<XmlNode> new_xml_node(XmlNode::Kind kind, std::string name, std::string text,
                                      const std::shared_ptr<std::size_t>& document_nodes) {
  auto node = std::make_shared<XmlNode>();
  node->kind = kind;
  node->name = std::move(name);
  node->text = std::move(text);
  node->document_nodes = document_nodes;
  ++*document_nodes;
  return node;
}

void move_to_counter(XmlNode& node, const std::shared_ptr<std::size_t>& counter) {
  node.document_nodes = counter;
  ++*counter;
  for (const auto& attribute : node.attributes) {
    move_to_counter(*attribute, counter);
  }
  for (const auto& child : node.children) {
    move_to_counter(*child, counter);
  }
}

}

Value read_xml_property(Interpreter& interpreter, const XmlObject& object,
                        const Multiname& multiname) {
  std::vector<std::shared_ptr<XmlNode>> found;
  std::uint32_t index = 0;
  if (multiname.attribute) {
    for (const auto& node : object.nodes()) {
      if (node->kind != XmlNode::Kind::Element) {
        continue;
      }
      for (const auto& attribute : node->attributes) {
        if (attribute->name == multiname.name) {
          found.push_back(attribute);
        }
      }
    }
  } else if (detail::is_array_index(multiname.name, index)) {
    if (index >= object.nodes().size()) {
      return Value::undefined();
    }
    return make_xml(interpreter, false, {object.nodes()[index]});
  } else {
    for (const auto& node : object.nodes()) {
      if (node->kind != XmlNode::Kind::Element) {
        continue;
      }
      for (const auto& child : node->children) {
        if (child->kind == XmlNode::Kind::Element && child->name == multiname.name) {
          found.push_back(child);
        }
      }
    }
  }
  return make_xml(interpreter, true, std::move(found));
}

ExecutionResult write_xml_property(XmlObject& object, const Multiname& multiname,
                                   const Value& value) {
  std::uint32_t index = 0;
  if (!multiname.has_fixed_name() ||
      (!multiname.attribute && detail::is_array_index(multiname.name, index))) {
    return type_failure("writing " + multiname.name + " on XML needs a child or attribute name");
  }
  if (!is_xml_name(multiname.name)) {
    return type_failure("\"" + multiname.name + "\" is not a valid XML name");
  }
  if (object.nodes().size() != 1) {
    return type_failure("writing a property needs one XML node, not " +
                        std::to_string(object.nodes().size()));
  }
  XmlNode& target = *object.nodes()[0];
  if (target.kind != XmlNode::Kind::Element) {
    return type_failure("only an XML element takes a property write");
  }
  const std::shared_ptr<std::size_t>& budget = target.document_nodes;
  const std::string text = to_string(value);
  if (multiname.attribute) {
    for (const auto& attribute : target.attributes) {
      if (attribute->name == multiname.name) {
        attribute->text = text;
        return ExecutionResult{};
      }
    }
    if (*budget + 1 > kMaxXmlNodes) {
      return type_failure(kXmlNodeLimitMessage);
    }
    target.attributes.push_back(
        new_xml_node(XmlNode::Kind::Attribute, multiname.name, text, budget));
    return ExecutionResult{};
  }
  std::shared_ptr<XmlNode> element;
  for (const auto& child : target.children) {
    if (child->kind == XmlNode::Kind::Element && child->name == multiname.name) {
      element = child;
      break;
    }
  }
  if (element != nullptr) {
    std::size_t removed = 0;
    for (const auto& child : element->children) {
      removed += subtree_size(*child);
    }
    const std::size_t added = text.empty() ? 0 : 1;
    if (*budget - removed + added > kMaxXmlNodes) {
      return type_failure(kXmlNodeLimitMessage);
    }
    const auto detached = std::make_shared<std::size_t>(0);
    for (const auto& child : element->children) {
      move_to_counter(*child, detached);
    }
    *budget -= removed;
    element->children.clear();
    if (!text.empty()) {
      element->children.push_back(new_xml_node(XmlNode::Kind::Text, "", text, budget));
    }
    return ExecutionResult{};
  }
  if (target.depth + 1 >= kMaxXmlDepth) {
    return type_failure(kXmlDepthLimitMessage);
  }
  if (*budget + (text.empty() ? 1 : 2) > kMaxXmlNodes) {
    return type_failure(kXmlNodeLimitMessage);
  }
  auto created = new_xml_node(XmlNode::Kind::Element, multiname.name, "", budget);
  created->depth = target.depth + 1;
  if (!text.empty()) {
    created->children.push_back(new_xml_node(XmlNode::Kind::Text, "", text, budget));
  }
  target.children.push_back(created);
  return ExecutionResult{};
}

bool try_xml_native(Interpreter& interpreter, native::Id id, const Value& self,
                    const std::vector<Value>& arguments, std::size_t depth, ExecutionResult& out) {
  (void)depth;
  switch (id) {
    case native::Id::xml_construct:
      out = convert(interpreter, argument_at(arguments, 0), false);
      return true;
    case native::Id::xmllist_construct:
      out = convert(interpreter, argument_at(arguments, 0), true);
      return true;
    case native::Id::xml_children:
      out = children(interpreter, self);
      return true;
    case native::Id::xml_length:
      out = length_of(self);
      return true;
    case native::Id::xml_to_string:
      out = text_of(self);
      return true;
    case native::Id::xml_to_xml_string:
      out = markup_of(self);
      return true;
    case native::Id::xml_text:
      out = text_children(interpreter, self);
      return true;
    case native::Id::xml_copy:
      out = copy_of(self);
      return true;
    default:
      return false;
  }
}

RuntimeStatus Runtime::install_xml_builtins() {
  Class* object_class = const_cast<Class*>(find_class("Object"));
  Class* xml = add_builtin_class("XML", "", object_class);
  Class* xml_list = add_builtin_class("XMLList", "", object_class);
  if (object_class == nullptr || xml == nullptr || xml_list == nullptr) {
    return RuntimeStatus::InvalidTrait;
  }
  xml->native_constructor = static_cast<std::uint32_t>(native::Id::xml_construct);
  xml_list->native_constructor = static_cast<std::uint32_t>(native::Id::xmllist_construct);
  for (Class* klass : {xml, xml_list}) {
    add_instance_trait(*klass, "children", TraitKind::Method, native::Id::xml_children);
    add_instance_trait(*klass, "length", TraitKind::Method, native::Id::xml_length);
    add_instance_trait(*klass, "toString", TraitKind::Method, native::Id::xml_to_string);
    add_instance_trait(*klass, "toXMLString", TraitKind::Method, native::Id::xml_to_xml_string);
    add_instance_trait(*klass, "text", TraitKind::Method, native::Id::xml_text);
    add_instance_trait(*klass, "copy", TraitKind::Method, native::Id::xml_copy);
  }
  return RuntimeStatus::Ok;
}

}

// --- Merged from native/native_events.cpp ---
namespace fo4::avm2 {

namespace {

const char* class_local_name(const Class* klass) {
  if (klass == nullptr) {
    return "";
  }
  const std::size_t separator = klass->name.rfind("::");
  return separator == std::string::npos ? klass->name.c_str() : klass->name.c_str() + separator + 2;
}

EventObject* event_self(const Value& self) {
  if (!self.is_object() || self.as_object()->kind() != ObjectKind::Event) {
    return nullptr;
  }
  return static_cast<EventObject*>(self.as_object().get());
}

TimerObject* timer_self(const Value& self) {
  if (!self.is_object()) {
    return nullptr;
  }
  for (const Class* cursor = self.as_object()->instance_class(); cursor != nullptr;
       cursor = cursor->super) {
    if (cursor->name == "flash.utils::Timer") {
      return static_cast<TimerObject*>(self.as_object().get());
    }
  }
  return nullptr;
}

void set_dynamic_number(Object& object, const char* name, double value) {
  Property& property = object.define_own_property(primary_key(builtin_name(name)));
  property.kind = PropertyKind::Value;
  property.value = Value::number(value);
}

void set_dynamic_boolean(Object& object, const char* name, bool value) {
  Property& property = object.define_own_property(primary_key(builtin_name(name)));
  property.kind = PropertyKind::Value;
  property.value = Value::boolean(value);
}

void set_dynamic_value(Object& object, const char* name, Value value) {
  Property& property = object.define_own_property(primary_key(builtin_name(name)));
  property.kind = PropertyKind::Value;
  property.value = std::move(value);
}

ExecutionResult event_construct(Interpreter& interpreter, const Value& self,
                                const std::vector<Value>& arguments) {
  Class* klass = nullptr;
  if (self.is_object() && self.as_object()->kind() == ObjectKind::Class) {
    klass = static_cast<const ClassObject&>(*self.as_object()).represented_class();
  }
  if (klass == nullptr) {
    return native_value(Value::undefined());
  }
  const std::string type = arguments.empty() ? std::string{} : to_string(arguments[0]);
  const bool bubbles = arguments.size() > 1 && to_boolean(arguments[1]);
  const bool cancelable = arguments.size() > 2 && to_boolean(arguments[2]);
  auto event = std::make_shared<EventObject>(klass, type, bubbles, cancelable);
  const std::string local_name = class_local_name(klass);
  if (local_name == "KeyboardEvent") {
    set_dynamic_number(*event, "charCode", to_number(argument_at(arguments, 3)));
    set_dynamic_number(*event, "keyCode", to_number(argument_at(arguments, 4)));
    set_dynamic_number(*event, "keyLocation", to_number(argument_at(arguments, 5)));
    set_dynamic_boolean(*event, "ctrlKey", to_boolean(argument_at(arguments, 6)));
    set_dynamic_boolean(*event, "altKey", to_boolean(argument_at(arguments, 7)));
    set_dynamic_boolean(*event, "shiftKey", to_boolean(argument_at(arguments, 8)));
  } else if (local_name == "MouseEvent") {
    const double local_x = to_number(argument_at(arguments, 3));
    const double local_y = to_number(argument_at(arguments, 4));
    set_dynamic_number(*event, "localX", local_x);
    set_dynamic_number(*event, "localY", local_y);
    set_dynamic_number(*event, "stageX", local_x);
    set_dynamic_number(*event, "stageY", local_y);
    set_dynamic_value(*event, "relatedObject", argument_at(arguments, 5));
    set_dynamic_boolean(*event, "ctrlKey", to_boolean(argument_at(arguments, 6)));
    set_dynamic_boolean(*event, "altKey", to_boolean(argument_at(arguments, 7)));
    set_dynamic_boolean(*event, "shiftKey", to_boolean(argument_at(arguments, 8)));
    set_dynamic_boolean(*event, "buttonDown", to_boolean(argument_at(arguments, 9)));
    set_dynamic_number(*event, "delta", to_number(argument_at(arguments, 10)));
  } else if (local_name == "FocusEvent") {
    set_dynamic_value(*event, "relatedObject", argument_at(arguments, 3));
    set_dynamic_boolean(*event, "shiftKey", to_boolean(argument_at(arguments, 4)));
  }
  (void)interpreter;
  return native_value(Value::object(std::move(event)));
}

ExecutionResult event_prevent_default(const Value& self) {
  if (EventObject* event = event_self(self)) {
    event->prevent_default();
  }
  return native_value(Value::undefined());
}

ExecutionResult event_stop_propagation(const Value& self) {
  if (EventObject* event = event_self(self)) {
    event->stop_propagation();
  }
  return native_value(Value::undefined());
}

ExecutionResult event_stop_immediate(const Value& self) {
  if (EventObject* event = event_self(self)) {
    event->stop_immediate();
  }
  return native_value(Value::undefined());
}

ExecutionResult event_is_default_prevented(const Value& self) {
  const EventObject* event = event_self(self);
  return native_value(Value::boolean(event != nullptr && event->default_prevented()));
}

ExecutionResult event_clone(const Value& self) {
  EventObject* event = event_self(self);
  if (event == nullptr) {
    return native_value(Value::undefined());
  }
  Class* klass = event->instance_class();
  auto clone = std::make_shared<EventObject>(klass, event->event_type(), event->bubbles(),
                                             event->cancelable());
  for (const auto& entry : event->own_properties()) {
    Property& property = clone->define_own_property(entry.first);
    property.kind = entry.second.kind;
    property.value = entry.second.value;
    property.getter = entry.second.getter;
    property.setter = entry.second.setter;
  }
  return native_value(Value::object(std::move(clone)));
}

ExecutionResult event_to_string(const Value& self) {
  const EventObject* event = event_self(self);
  if (event == nullptr) {
    return native_value(Value::string("[Event]"));
  }
  const Class* klass = event->instance_class();
  const std::string name = klass == nullptr ? std::string{"Event"} : std::string{class_local_name(klass)};
  std::string text = "[" + name + " type=\"" + event->event_type() + "\" bubbles=" +
                     (event->bubbles() ? "true" : "false") + " cancelable=" +
                     (event->cancelable() ? "true" : "false") + "]";
  return native_value(Value::string(std::move(text)));
}

ExecutionResult dispatcher_construct(Interpreter& interpreter, const Value& self) {
  if (!self.is_object() || self.as_object()->kind() != ObjectKind::Class) {
    return native_value(Value::undefined());
  }
  Class* klass = static_cast<const ClassObject&>(*self.as_object()).represented_class();
  if (klass == nullptr) {
    return native_value(Value::undefined());
  }
  return native_value(Value::object(interpreter.make_instance(*klass)));
}

ExecutionResult dispatcher_add_listener(Interpreter& interpreter, const Value& self,
                                        const std::vector<Value>& arguments) {
  if (!self.is_object()) {
    return native_value(Value::undefined());
  }
  add_event_listener(*self.as_object(), to_string(argument_at(arguments, 0)),
                     argument_at(arguments, 1), to_boolean(argument_at(arguments, 2)),
                     to_int32(argument_at(arguments, 3)));
  sync_frame_listener(interpreter.runtime(), self.as_object());
  return native_value(Value::undefined());
}

ExecutionResult dispatcher_remove_listener(Interpreter& interpreter, const Value& self,
                                           const std::vector<Value>& arguments) {
  if (!self.is_object()) {
    return native_value(Value::undefined());
  }
  remove_event_listener(*self.as_object(), to_string(argument_at(arguments, 0)),
                        argument_at(arguments, 1), to_boolean(argument_at(arguments, 2)));
  sync_frame_listener(interpreter.runtime(), self.as_object());
  return native_value(Value::undefined());
}

ExecutionResult dispatcher_dispatch_event(Interpreter& interpreter, const Value& self,
                                          const std::vector<Value>& arguments, std::size_t depth) {
  if (!self.is_object()) {
    return native_value(Value::boolean(true));
  }
  const Value event_value = argument_at(arguments, 0);
  EventObject* event = event_self(event_value);
  if (event == nullptr) {
    return native_value(Value::boolean(true));
  }
  std::shared_ptr<EventObject> event_shared =
      std::static_pointer_cast<EventObject>(event_value.as_object());
  dispatch_event(interpreter, self.as_object(), event_shared, depth);
  return native_value(Value::boolean(!event->default_prevented()));
}

ExecutionResult dispatcher_has_listener(Interpreter& interpreter, const Value& self,
                                        const std::vector<Value>& arguments) {
  (void)interpreter;
  if (!self.is_object()) {
    return native_value(Value::boolean(false));
  }
  return native_value(Value::boolean(
      has_event_listener(*self.as_object(), to_string(argument_at(arguments, 0)))));
}

ExecutionResult dispatcher_will_trigger(Interpreter& interpreter, const Value& self,
                                        const std::vector<Value>& arguments) {
  (void)interpreter;
  if (!self.is_object()) {
    return native_value(Value::boolean(false));
  }
  return native_value(Value::boolean(
      will_trigger(self.as_object(), to_string(argument_at(arguments, 0)))));
}

ExecutionResult timer_construct(Interpreter& interpreter, const Value& self,
                                const std::vector<Value>& arguments) {
  Class* klass = nullptr;
  if (self.is_object() && self.as_object()->kind() == ObjectKind::Class) {
    klass = static_cast<const ClassObject&>(*self.as_object()).represented_class();
  }
  if (klass == nullptr) {
    return native_value(Value::undefined());
  }
  auto timer = std::make_shared<TimerObject>(klass, to_number(argument_at(arguments, 0)),
                                             to_int32(argument_at(arguments, 1)));
  interpreter.host_clock().register_timer(timer);
  return native_value(Value::object(std::move(timer)));
}

ExecutionResult timer_start(const Value& self) {
  if (TimerObject* timer = timer_self(self)) {
    timer->set_running(true);
  }
  return native_value(Value::undefined());
}

ExecutionResult timer_stop(const Value& self) {
  if (TimerObject* timer = timer_self(self)) {
    timer->set_running(false);
  }
  return native_value(Value::undefined());
}

ExecutionResult timer_reset(const Value& self) {
  if (TimerObject* timer = timer_self(self)) {
    timer->set_running(false);
    timer->set_current_count(0);
    timer->reset_accumulator();
  }
  return native_value(Value::undefined());
}

}

bool try_event_native(Interpreter& interpreter, native::Id id, const Value& self,
                      const std::vector<Value>& arguments, std::size_t depth,
                      ExecutionResult& out) {
  switch (id) {
    case native::Id::event_construct:
      out = event_construct(interpreter, self, arguments);
      return true;
    case native::Id::event_prevent_default:
      out = event_prevent_default(self);
      return true;
    case native::Id::event_stop_propagation:
      out = event_stop_propagation(self);
      return true;
    case native::Id::event_stop_immediate:
      out = event_stop_immediate(self);
      return true;
    case native::Id::event_is_default_prevented:
      out = event_is_default_prevented(self);
      return true;
    case native::Id::event_clone:
      out = event_clone(self);
      return true;
    case native::Id::event_to_string:
      out = event_to_string(self);
      return true;
    case native::Id::dispatcher_construct:
      out = dispatcher_construct(interpreter, self);
      return true;
    case native::Id::dispatcher_add_listener:
      out = dispatcher_add_listener(interpreter, self, arguments);
      return true;
    case native::Id::dispatcher_remove_listener:
      out = dispatcher_remove_listener(interpreter, self, arguments);
      return true;
    case native::Id::dispatcher_dispatch_event:
      out = dispatcher_dispatch_event(interpreter, self, arguments, depth);
      return true;
    case native::Id::dispatcher_will_trigger:
      out = dispatcher_will_trigger(interpreter, self, arguments);
      return true;
    case native::Id::dispatcher_has_listener:
      out = dispatcher_has_listener(interpreter, self, arguments);
      return true;
    case native::Id::timer_construct:
      out = timer_construct(interpreter, self, arguments);
      return true;
    case native::Id::timer_start:
      out = timer_start(self);
      return true;
    case native::Id::timer_stop:
      out = timer_stop(self);
      return true;
    case native::Id::timer_reset:
      out = timer_reset(self);
      return true;
    default:
      return false;
  }
}

}
