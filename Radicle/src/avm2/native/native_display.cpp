#include <fo4/avm2/value.hpp>
#include <fo4/avm2/display.hpp>
#include <fo4/avm2/runtime.hpp>
#include "../native_internal.hpp"
#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>
#include <map>
#include <fo4/avm2/events.hpp>
#include <string_view>

namespace fo4::avm2 {

namespace {

DisplayObject* display_self(const Value& self) {
  if (!self.is_object() || self.as_object()->kind() != ObjectKind::Display) {
    return nullptr;
  }
  return static_cast<DisplayObject*>(self.as_object().get());
}

DisplayObjectContainer* container_self(const Value& self) {
  DisplayObject* object = display_self(self);
  return object != nullptr && object->is_container() ? static_cast<DisplayObjectContainer*>(object)
                                                     : nullptr;
}

MovieClip* movie_clip_self(const Value& self) {
  DisplayObject* object = display_self(self);
  return object != nullptr && object->is_movie_clip() ? static_cast<MovieClip*>(object) : nullptr;
}

std::shared_ptr<DisplayObject> display_argument(const std::vector<Value>& arguments,
                                                std::size_t index) {
  const Value value = argument_at(arguments, index);
  if (!value.is_object() || value.as_object()->kind() != ObjectKind::Display) {
    return nullptr;
  }
  return std::static_pointer_cast<DisplayObject>(value.as_object());
}

Value point_value(Interpreter& interpreter, double x, double y) {
  Class* point_class = find_display_class(interpreter.runtime(), "flash.geom::Point");
  if (point_class == nullptr) {
    auto plain = std::make_shared<Object>();
    interpreter.prepare_plain_object(*plain);
    Multiname x_name = builtin_name("x");
    Multiname y_name = builtin_name("y");
    Property& x_property = plain->define_own_property(primary_key(x_name));
    x_property.kind = PropertyKind::Value;
    x_property.value = Value::number(x);
    Property& y_property = plain->define_own_property(primary_key(y_name));
    y_property.kind = PropertyKind::Value;
    y_property.value = Value::number(y);
    return Value::object(std::move(plain));
  }
  auto instance = interpreter.make_instance(*point_class);
  Multiname x_name = builtin_name("x");
  Multiname y_name = builtin_name("y");
  Property& x_property = instance->define_own_property(primary_key(x_name));
  x_property.kind = PropertyKind::Value;
  x_property.value = Value::number(x);
  Property& y_property = instance->define_own_property(primary_key(y_name));
  y_property.kind = PropertyKind::Value;
  y_property.value = Value::number(y);
  return Value::object(std::move(instance));
}

void point_coordinates(const Value& point, double& x, double& y) {
  x = 0.0;
  y = 0.0;
  if (!point.is_object()) {
    return;
  }
  Object& object = *point.as_object();
  Value value;
  if (object.read_value(builtin_name("x"), value) && value.is_number_like()) {
    x = value.as_number();
  }
  value = Value::undefined();
  if (object.read_value(builtin_name("y"), value) && value.is_number_like()) {
    y = value.as_number();
  }
}

void accumulate_translation(const DisplayObject& object, double& x, double& y) {
  for (const DisplayObject* current = &object; current != nullptr; current = current->parent()) {
    x += current->x();
    y += current->y();
  }
}

ExecutionResult display_construct(Interpreter& interpreter, const Value& self) {
  if (!self.is_object() || self.as_object()->kind() != ObjectKind::Class) {
    return native_value(Value::undefined());
  }
  Class* klass = static_cast<const ClassObject&>(*self.as_object()).represented_class();
  if (klass == nullptr) {
    return native_value(Value::undefined());
  }
  auto object = make_display_object(interpreter.runtime(), *klass);
  return native_value(Value::object(std::move(object)));
}

ExecutionResult detach_child(Interpreter& interpreter, DisplayObjectContainer& container,
                             const std::shared_ptr<DisplayObject>& child, std::size_t depth) {
  if (child->parent() != &container || child->removing()) {
    return ExecutionResult{};
  }
  child->set_removing(true);
  ExecutionResult removed = dispatch_removed(interpreter, child, depth + 1);
  child->set_removing(false);
  container.remove_child(child);
  return removed;
}

ExecutionResult attach_child(Interpreter& interpreter, DisplayObjectContainer& container,
                             const std::shared_ptr<DisplayObject>& child, std::size_t index,
                             std::size_t depth) {
  if (child->removing() || !container.can_add(*child)) {
    return ExecutionResult{};
  }
  DisplayObject* previous = child->parent();
  if (previous == &container) {
    container.add_child_at(child, index);
    return ExecutionResult{};
  }
  ExecutionResult detached;
  if (previous != nullptr && previous->is_container()) {
    detached = detach_child(interpreter, static_cast<DisplayObjectContainer&>(*previous), child,
                            depth);
  }
  container.add_child_at(child, index);
  ExecutionResult added = dispatch_added(interpreter, child, depth + 1);
  return detached.ok() ? added : detached;
}

ExecutionResult display_add_child(Interpreter& interpreter, const Value& self,
                                  const std::vector<Value>& arguments, std::size_t depth) {
  DisplayObjectContainer* container = container_self(self);
  std::shared_ptr<DisplayObject> child = display_argument(arguments, 0);
  if (container == nullptr || child == nullptr) {
    return native_value(Value::undefined());
  }
  ExecutionResult attached =
      attach_child(interpreter, *container, child, container->children().size(), depth);
  if (!attached.ok()) {
    return attached;
  }
  return native_value(Value::object(std::move(child)));
}

ExecutionResult display_add_child_at(Interpreter& interpreter, const Value& self,
                                     const std::vector<Value>& arguments, std::size_t depth) {
  DisplayObjectContainer* container = container_self(self);
  std::shared_ptr<DisplayObject> child = display_argument(arguments, 0);
  if (container == nullptr || child == nullptr) {
    return native_value(Value::undefined());
  }
  const std::int32_t index = to_int32(argument_at(arguments, 1));
  ExecutionResult attached = attach_child(interpreter, *container, child,
                                          index < 0 ? 0u : static_cast<std::size_t>(index), depth);
  if (!attached.ok()) {
    return attached;
  }
  return native_value(Value::object(std::move(child)));
}

ExecutionResult display_remove_child(Interpreter& interpreter, const Value& self,
                                     const std::vector<Value>& arguments, std::size_t depth) {
  DisplayObjectContainer* container = container_self(self);
  std::shared_ptr<DisplayObject> child = display_argument(arguments, 0);
  if (container == nullptr || child == nullptr) {
    return native_value(Value::undefined());
  }
  ExecutionResult detached = detach_child(interpreter, *container, child, depth);
  if (!detached.ok()) {
    return detached;
  }
  return native_value(Value::object(std::move(child)));
}

ExecutionResult display_remove_child_at(Interpreter& interpreter, const Value& self,
                                        const std::vector<Value>& arguments, std::size_t depth) {
  DisplayObjectContainer* container = container_self(self);
  if (container == nullptr) {
    return native_value(Value::undefined());
  }
  const std::int32_t index = to_int32(argument_at(arguments, 0));
  if (index < 0) {
    return native_value(Value::undefined());
  }
  const std::shared_ptr<DisplayObject> child =
      container->child_at(static_cast<std::size_t>(index));
  if (child == nullptr) {
    return native_value(Value::undefined());
  }
  ExecutionResult detached = detach_child(interpreter, *container, child, depth);
  if (!detached.ok()) {
    return detached;
  }
  return native_value(Value::object(child));
}

ExecutionResult display_get_child_at(Interpreter& interpreter, const Value& self,
                                     const std::vector<Value>& arguments) {
  (void)interpreter;
  DisplayObjectContainer* container = container_self(self);
  if (container == nullptr) {
    return native_value(Value::undefined());
  }
  const std::int32_t index = to_int32(argument_at(arguments, 0));
  if (index < 0) {
    return native_value(Value::undefined());
  }
  std::shared_ptr<DisplayObject> child = container->child_at(static_cast<std::size_t>(index));
  return child == nullptr ? native_value(Value::undefined())
                          : native_value(Value::object(std::move(child)));
}

ExecutionResult display_get_child_by_name(Interpreter& interpreter, const Value& self,
                                          const std::vector<Value>& arguments) {
  (void)interpreter;
  DisplayObjectContainer* container = container_self(self);
  if (container == nullptr) {
    return native_value(Value::null());
  }
  std::shared_ptr<DisplayObject> child = container->child_by_name(to_string(argument_at(arguments, 0)));
  return child == nullptr ? native_value(Value::null())
                          : native_value(Value::object(std::move(child)));
}

ExecutionResult display_get_child_index(Interpreter& interpreter, const Value& self,
                                        const std::vector<Value>& arguments) {
  (void)interpreter;
  DisplayObjectContainer* container = container_self(self);
  std::shared_ptr<DisplayObject> child = display_argument(arguments, 0);
  if (container == nullptr || child == nullptr) {
    return native_value(Value::int32(-1));
  }
  const std::size_t index = container->child_index(child.get());
  if (index >= container->children().size()) {
    return native_value(Value::int32(-1));
  }
  return native_value(Value::int32(static_cast<std::int32_t>(index)));
}

ExecutionResult display_contains(Interpreter& interpreter, const Value& self,
                                 const std::vector<Value>& arguments) {
  (void)interpreter;
  DisplayObjectContainer* container = container_self(self);
  std::shared_ptr<DisplayObject> child = display_argument(arguments, 0);
  return native_value(
      Value::boolean(container != nullptr && child != nullptr && container->contains(child.get())));
}

ExecutionResult display_set_child_index(Interpreter& interpreter, const Value& self,
                                        const std::vector<Value>& arguments) {
  (void)interpreter;
  DisplayObjectContainer* container = container_self(self);
  std::shared_ptr<DisplayObject> child = display_argument(arguments, 0);
  if (container == nullptr || child == nullptr) {
    return native_value(Value::undefined());
  }
  const std::int32_t index = to_int32(argument_at(arguments, 1));
  if (index >= 0) {
    container->set_child_index(child.get(), static_cast<std::size_t>(index));
  }
  return native_value(Value::undefined());
}

ExecutionResult display_swap_children(Interpreter& interpreter, const Value& self,
                                      const std::vector<Value>& arguments) {
  (void)interpreter;
  DisplayObjectContainer* container = container_self(self);
  std::shared_ptr<DisplayObject> first = display_argument(arguments, 0);
  std::shared_ptr<DisplayObject> second = display_argument(arguments, 1);
  if (container != nullptr && first != nullptr && second != nullptr) {
    container->swap_children(first.get(), second.get());
  }
  return native_value(Value::undefined());
}

std::uint32_t requested_frame(const Multiname& multiname, MovieClip& clip, const Value& value) {
  (void)multiname;
  if (value.is_string() && clip.timeline() != nullptr) {
    return clip.timeline()->frame_for_label(value.as_string());
  }
  const double frame = to_number(value);
  return frame <= 0.0 ? 1u : static_cast<std::uint32_t>(frame);
}

ExecutionResult display_goto(Interpreter& interpreter, const Value& self,
                             const std::vector<Value>& arguments, bool play, std::size_t depth) {
  MovieClip* clip = movie_clip_self(self);
  if (clip == nullptr) {
    return native_value(Value::undefined());
  }
  const std::uint32_t frame = requested_frame(builtin_name("frame"), *clip,
                                              argument_at(arguments, 0));
  ExecutionResult result = clip->goto_frame(interpreter, frame, play, depth);
  if (!result.ok()) {
    return result;
  }
  return native_value(Value::undefined());
}

ExecutionResult display_stop_play(const Value& self, bool play) {
  MovieClip* clip = movie_clip_self(self);
  if (clip != nullptr) {
    clip->set_playing(play);
  }
  return native_value(Value::undefined());
}

ExecutionResult display_add_frame_script(const Value& self, const std::vector<Value>& arguments) {
  MovieClip* clip = movie_clip_self(self);
  if (clip == nullptr) {
    return native_value(Value::undefined());
  }
  for (std::size_t at = 0; at + 1 < arguments.size(); at += 2) {
    const std::int32_t frame = to_int32(arguments[at]);
    if (frame < 0) {
      continue;
    }
    const Value& script = arguments[at + 1];
    clip->set_frame_script(static_cast<std::uint32_t>(frame) + 1u,
                           script.is_object() && script.as_object()->kind() == ObjectKind::Function
                               ? std::static_pointer_cast<FunctionObject>(script.as_object())
                               : nullptr);
  }
  return native_value(Value::undefined());
}

ExecutionResult display_step(Interpreter& interpreter, const Value& self, int direction,
                             std::size_t depth) {
  MovieClip* clip = movie_clip_self(self);
  if (clip == nullptr) {
    return native_value(Value::undefined());
  }
  const std::uint32_t total = clip->total_frames();
  std::uint32_t frame = 1;
  if (direction > 0) {
    frame = clip->current_frame() >= total ? 1u : clip->current_frame() + 1;
  } else {
    frame = clip->current_frame() <= 1 ? total : clip->current_frame() - 1;
  }
  ExecutionResult result = clip->goto_frame(interpreter, frame, false, depth);
  if (!result.ok()) {
    return result;
  }
  return native_value(Value::undefined());
}

ExecutionResult display_to_global(Interpreter& interpreter, const Value& self,
                                  const std::vector<Value>& arguments, bool to_global) {
  DisplayObject* object = display_self(self);
  const Value point = argument_at(arguments, 0);
  if (object == nullptr) {
    return native_value(point);
  }
  double x = 0.0;
  double y = 0.0;
  point_coordinates(point, x, y);
  double offset_x = 0.0;
  double offset_y = 0.0;
  accumulate_translation(*object, offset_x, offset_y);
  if (to_global) {
    return native_value(point_value(interpreter, x + offset_x, y + offset_y));
  }
  return native_value(point_value(interpreter, x - offset_x, y - offset_y));
}

ExecutionResult geom_construct(Interpreter& interpreter, const Value& self,
                               const std::vector<Value>& arguments) {
  if (!self.is_object() || self.as_object()->kind() != ObjectKind::Class) {
    return native_value(Value::undefined());
  }
  Class* klass = static_cast<const ClassObject&>(*self.as_object()).represented_class();
  if (klass == nullptr) {
    return native_value(Value::undefined());
  }
  auto instance = interpreter.make_instance(*klass);
  const std::string& class_name = klass->name;
  const std::vector<std::string> point_fields{"x", "y"};
  const std::vector<std::string> rectangle_fields{"x", "y", "width", "height"};
  const std::vector<std::string> matrix_fields{"a", "b", "c", "d", "tx", "ty"};
  const std::vector<std::string> color_fields{"redMultiplier", "greenMultiplier",
                                              "blueMultiplier", "alphaMultiplier",
                                              "redOffset",     "greenOffset",
                                              "blueOffset",    "alphaOffset"};
  const std::vector<std::string>* fields = nullptr;
  if (class_name.find("::Point") != std::string::npos) {
    fields = &point_fields;
  } else if (class_name.find("::Rectangle") != std::string::npos) {
    fields = &rectangle_fields;
  } else if (class_name.find("::Matrix") != std::string::npos) {
    fields = &matrix_fields;
  } else if (class_name.find("::ColorTransform") != std::string::npos) {
    fields = &color_fields;
  }
  if (fields != nullptr) {
    for (std::size_t index = 0; index < fields->size() && index < arguments.size(); ++index) {
      Multiname field = builtin_name((*fields)[index]);
      Property& property = instance->define_own_property(primary_key(field));
      property.kind = PropertyKind::Value;
      property.value = Value::number(to_number(arguments[index]));
    }
  }
  return native_value(Value::object(std::move(instance)));
}

ExecutionResult dictionary_construct(Interpreter& interpreter, const Value& self,
                                     const std::vector<Value>& arguments) {
  (void)arguments;
  if (!self.is_object() || self.as_object()->kind() != ObjectKind::Class) {
    return native_value(Value::undefined());
  }
  Class* klass = static_cast<const ClassObject&>(*self.as_object()).represented_class();
  if (klass == nullptr) {
    return native_value(Value::undefined());
  }
  return native_value(Value::object(interpreter.make_instance(*klass)));
}

}

bool try_display_native(Interpreter& interpreter, native::Id id, const Value& self,
                        const std::vector<Value>& arguments, std::size_t depth,
                        ExecutionResult& out) {
  switch (id) {
    case native::Id::display_construct:
      out = display_construct(interpreter, self);
      return true;
    case native::Id::display_add_child:
      out = display_add_child(interpreter, self, arguments, depth);
      return true;
    case native::Id::display_add_child_at:
      out = display_add_child_at(interpreter, self, arguments, depth);
      return true;
    case native::Id::display_remove_child:
      out = display_remove_child(interpreter, self, arguments, depth);
      return true;
    case native::Id::display_remove_child_at:
      out = display_remove_child_at(interpreter, self, arguments, depth);
      return true;
    case native::Id::display_get_child_at:
      out = display_get_child_at(interpreter, self, arguments);
      return true;
    case native::Id::display_get_child_by_name:
      out = display_get_child_by_name(interpreter, self, arguments);
      return true;
    case native::Id::display_get_child_index:
      out = display_get_child_index(interpreter, self, arguments);
      return true;
    case native::Id::display_contains:
      out = display_contains(interpreter, self, arguments);
      return true;
    case native::Id::display_set_child_index:
      out = display_set_child_index(interpreter, self, arguments);
      return true;
    case native::Id::display_swap_children:
      out = display_swap_children(interpreter, self, arguments);
      return true;
    case native::Id::display_goto_and_play:
      out = display_goto(interpreter, self, arguments, true, depth);
      return true;
    case native::Id::display_goto_and_stop:
      out = display_goto(interpreter, self, arguments, false, depth);
      return true;
    case native::Id::display_stop:
      out = display_stop_play(self, false);
      return true;
    case native::Id::display_add_frame_script:
      out = display_add_frame_script(self, arguments);
      return true;
    case native::Id::display_play:
      out = display_stop_play(self, true);
      return true;
    case native::Id::display_next_frame:
      out = display_step(interpreter, self, 1, depth);
      return true;
    case native::Id::display_prev_frame:
      out = display_step(interpreter, self, -1, depth);
      return true;
    case native::Id::display_local_to_global:
      out = display_to_global(interpreter, self, arguments, true);
      return true;
    case native::Id::display_global_to_local:
      out = display_to_global(interpreter, self, arguments, false);
      return true;
    case native::Id::display_stage_invalidate:
      interpreter.runtime().request_render();
      out = native_value(Value::undefined());
      return true;
    case native::Id::geom_construct:
      out = geom_construct(interpreter, self, arguments);
      return true;
    case native::Id::dictionary_construct:
      out = dictionary_construct(interpreter, self, arguments);
      return true;
    default:
      return false;
  }
}

}

// --- Merged from shape_geometry.cpp ---
namespace fo4::avm2 {

namespace {

// A curve must flatten to segments, so hit testing never evaluates a Bezier.
constexpr std::size_t kCurveSegments = 8;

void flatten_quadratic(std::vector<ShapePoint>& out, double x0, double y0, double control_x,
                       double control_y, double x1, double y1) {
  for (std::size_t index = 1; index <= kCurveSegments; ++index) {
    const double t = static_cast<double>(index) / static_cast<double>(kCurveSegments);
    const double rest = 1.0 - t;
    out.push_back({rest * rest * x0 + 2.0 * rest * t * control_x + t * t * x1,
                   rest * rest * y0 + 2.0 * rest * t * control_y + t * t * y1});
  }
}

bool crosses_right(const ShapePoint& first, const ShapePoint& second, double x, double y) {
  if ((first.y > y) == (second.y > y)) {
    return false;
  }
  return first.x + (y - first.y) * (second.x - first.x) / (second.y - first.y) > x;
}

}  // namespace

ShapeGeometry geometry_from_shape_records(const std::vector<swf::SwfShapeRecord>& records,
                                          double twips_per_pixel) {
  ShapeGeometry geometry;
  // The pen must stay in edge units, because real edge records carry deltas from it.
  double pen_x = 0.0;
  double pen_y = 0.0;
  std::uint32_t fill0 = 0;
  std::uint32_t fill1 = 0;
  const auto to_pixels = [&](double twips) { return twips / twips_per_pixel; };
  for (const swf::SwfShapeRecord& record : records) {
    switch (record.kind) {
      case swf::SwfShapeRecordKind::move:
        // A move must only lift the pen, since the parser emits it absolute.
        pen_x = static_cast<double>(record.x);
        pen_y = static_cast<double>(record.y);
        break;
      case swf::SwfShapeRecordKind::style_change:
        // Fill state must ride the style record, because edges carry deltas and no fill flags.
        if (record.has_fill0 || record.fill0 != 0) {
          fill0 = record.fill0;
        }
        if (record.has_fill1 || record.fill1 != 0) {
          fill1 = record.fill1;
        }
        break;
      case swf::SwfShapeRecordKind::straight_edge:
      case swf::SwfShapeRecordKind::curved_edge: {
        const bool lineal = record.kind == swf::SwfShapeRecordKind::straight_edge;
        const double control_x = pen_x + static_cast<double>(record.control_x);
        const double control_y = pen_y + static_cast<double>(record.control_y);
        const double end_x =
            (lineal ? pen_x : control_x) + static_cast<double>(record.x);
        const double end_y =
            (lineal ? pen_y : control_y) + static_cast<double>(record.y);
        if (fill0 != 0 || fill1 != 0) {
          ShapeEdge edge;
          edge.fill0 = fill0;
          edge.fill1 = fill1;
          edge.points.push_back({to_pixels(pen_x), to_pixels(pen_y)});
          if (lineal) {
            edge.points.push_back({to_pixels(end_x), to_pixels(end_y)});
          } else {
            flatten_quadratic(edge.points, to_pixels(pen_x), to_pixels(pen_y),
                              to_pixels(control_x), to_pixels(control_y), to_pixels(end_x),
                              to_pixels(end_y));
          }
          geometry.edges.push_back(std::move(edge));
        }
        pen_x = end_x;
        pen_y = end_y;
        break;
      }
    }
  }
  return geometry;
}

bool shape_contains(const ShapeGeometry& geometry, double x, double y) {
  // Crossings must count per fill style, so two styles over one point still hit.
  std::map<std::uint32_t, std::size_t> crossings;
  for (const ShapeEdge& edge : geometry.edges) {
    if (edge.fill0 == 0 && edge.fill1 == 0) {
      continue;
    }
    // An edge with one style on both sides borders a single region, so it must not count.
    if (edge.fill0 != 0 && edge.fill0 == edge.fill1) {
      continue;
    }
    // Fragments must stay open, so each raw segment counts once with no closing chord.
    for (std::size_t index = 0; index + 1 < edge.points.size(); ++index) {
      const ShapePoint& first = edge.points[index];
      const ShapePoint& second = edge.points[index + 1];
      if (crosses_right(first, second, x, y)) {
        if (edge.fill0 != 0) {
          ++crossings[edge.fill0];
        }
        if (edge.fill1 != 0) {
          ++crossings[edge.fill1];
        }
      }
    }
  }
  for (const auto& [style, count] : crossings) {
    if ((count % 2) == 1) {
      return true;
    }
  }
  return false;
}

}  // namespace fo4::avm2

// --- Merged from domain.cpp ---
namespace fo4::avm2 {

ApplicationDomainObject::ApplicationDomainObject(Class* domain_class,
                                                 std::shared_ptr<ApplicationDomainObject> parent)
    : Object(ObjectKind::Object), parent_(std::move(parent)) {
  set_instance_class(domain_class);
  if (domain_class->prototype_object != nullptr) {
    set_prototype(domain_class->prototype_object);
  }
  Multiname multiname;
  multiname.name = "parentDomain";
  multiname.namespaces.push_back(Namespace{});
  Property& property = define_own_property(primary_key(multiname));
  property.kind = PropertyKind::Value;
  property.value = parent_ == nullptr ? Value::null() : Value::object(parent_);
}

std::shared_ptr<ApplicationDomainObject> Runtime::current_domain() {
  if (current_domain_ == nullptr) {
    Class* domain_class = const_cast<Class*>(find_class("flash.system::ApplicationDomain"));
    current_domain_ = std::make_shared<ApplicationDomainObject>(domain_class, nullptr);
  }
  return current_domain_;
}

const Class* Runtime::find_domain_definition(const ApplicationDomainObject& domain,
                                             std::string_view name) const {
  const Class* klass = find_class(name);
  if (klass == nullptr || klass->file == nullptr) {
    // Builtins and external placeholders must resolve from every domain.
    return klass;
  }
  const std::string key{name};
  for (const ApplicationDomainObject* scope = &domain; scope != nullptr;
       scope = scope->parent().get()) {
    if (const Class* local = scope->find_local_definition(key)) {
      return local;
    }
  }
  for (const FileState& state : files_) {
    // A root-loaded file must stay visible from every domain, like a parent's definitions.
    if (state.file == klass->file && state.domain == nullptr) {
      return klass;
    }
  }
  return nullptr;
}

}  // namespace fo4::avm2
