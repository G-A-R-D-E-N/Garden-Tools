#include <fo4/avm2/value.hpp>
#include <fo4/avm2/display.hpp>
#include <fo4/avm2/events.hpp>
#include <fo4/avm2/hit_test.hpp>
#include <fo4/avm2/runtime.hpp>

#include "native_graphics.hpp"
#include "../native_internal.hpp"

#include <cmath>

// --- Merged from native/native_compat.cpp ---
namespace fo4::avm2 {

namespace {

Class* class_from_self(const Value& self) {
  if (!self.is_object() || self.as_object()->kind() != ObjectKind::Class) {
    return nullptr;
  }
  return static_cast<const ClassObject&>(*self.as_object()).represented_class();
}

Class* find_class(Interpreter& interpreter, const char* name) {
  return const_cast<Class*>(interpreter.runtime().find_class(name));
}

DisplayObject* display_self(const Value& self) {
  if (!self.is_object() || self.as_object()->kind() != ObjectKind::Display) {
    return nullptr;
  }
  return static_cast<DisplayObject*>(self.as_object().get());
}

Value property_of(const Object& object, const char* name) {
  Multiname multiname = builtin_name(name);
  Value value;
  if (!object.read_value(multiname, value)) {
    return Value::undefined();
  }
  return value;
}

void set_property(Object& object, const char* name, Value value) {
  Multiname multiname = builtin_name(name);
  object.write_value(multiname, std::move(value));
}

double number_property(const Object& object, const char* name, double fallback) {
  const Value value = property_of(object, name);
  return value.is_number_like() ? value.as_number() : fallback;
}

/* The constructor field lists must match the AS3 signatures because scripts read them by name. */
const std::vector<const char*>* constructor_fields(const std::string& class_name) {
  static const std::vector<const char*> bitmap_data{"width", "height", "transparent", "fillColor"};
  static const std::vector<const char*> bitmap{"bitmapData", "pixelSnapping", "smoothing"};
  static const std::vector<const char*> frame_label{"name", "frame"};
  static const std::vector<const char*> blur{"blurX", "blurY", "quality"};
  static const std::vector<const char*> color_matrix{"matrix"};
  static const std::vector<const char*> drop_shadow{"distance", "angle", "color", "alpha", "blurX",
                                                    "blurY", "strength", "quality", "inner",
                                                    "knockout", "hideObject"};
  static const std::vector<const char*> glow{"color", "alpha", "blurX", "blurY", "strength",
                                             "quality", "inner", "knockout"};
  if (class_name.find("::BitmapData") != std::string::npos) return &bitmap_data;
  if (class_name.find("::Bitmap") != std::string::npos) return &bitmap;
  if (class_name.find("::FrameLabel") != std::string::npos) return &frame_label;
  if (class_name.find("::BlurFilter") != std::string::npos) return &blur;
  if (class_name.find("::ColorMatrixFilter") != std::string::npos) return &color_matrix;
  if (class_name.find("::DropShadowFilter") != std::string::npos) return &drop_shadow;
  if (class_name.find("::GlowFilter") != std::string::npos) return &glow;
  static const std::vector<const char*> none;
  return &none;
}

ExecutionResult compat_construct(Interpreter& interpreter, const Value& self,
                                 const std::vector<Value>& arguments) {
  Class* klass = class_from_self(self);
  if (klass == nullptr) {
    return native_value(Value::null());
  }
  if (klass->name == "flash.display::Graphics") {
    return native_value(Value::object(
        std::make_shared<GraphicsObject>(klass, interpreter.runtime().next_graphics_key())));
  }
  auto instance = interpreter.make_instance(*klass);
  const std::vector<const char*>* fields = constructor_fields(klass->name);
  for (std::size_t index = 0; index < fields->size() && index < arguments.size(); ++index) {
    set_property(*instance, (*fields)[index], arguments[index]);
  }
  return native_value(Value::object(std::move(instance)));
}

ExecutionResult compat_rect(Interpreter& interpreter, const Value& self) {
  Class* rectangle = find_class(interpreter, "flash.geom::Rectangle");
  if (rectangle == nullptr || !self.is_object()) {
    return native_value(Value::null());
  }
  auto instance = interpreter.make_instance(*rectangle);
  set_property(*instance, "x", Value::number(0.0));
  set_property(*instance, "y", Value::number(0.0));
  set_property(*instance, "width", property_of(*self.as_object(), "width"));
  set_property(*instance, "height", property_of(*self.as_object(), "height"));
  return native_value(Value::object(std::move(instance)));
}

ExecutionResult compat_number(const Value& self) {
  (void)self;
  return native_value(Value::int32(0));
}

ExecutionResult compat_false(const Value& self) {
  (void)self;
  return native_value(Value::boolean(false));
}

ExecutionResult compat_undefined(const Value& self) {
  (void)self;
  return native_value(Value::undefined());
}

ExecutionResult compat_null(const Value& self) {
  (void)self;
  return native_value(Value::null());
}

ExecutionResult compat_static_get(const Value& self, const char* name) {
  if (!self.is_object()) {
    return native_value(Value::undefined());
  }
  return native_value(property_of(*self.as_object(), name));
}

ExecutionResult compat_static_set(const Value& self, const std::vector<Value>& arguments,
                                  const char* name) {
  if (self.is_object()) {
    set_property(*self.as_object(), name, argument_at(arguments, 0));
  }
  return native_value(Value::undefined());
}

ExecutionResult graphics_command(const Value& self, std::uint8_t op,
                                 const std::vector<Value>& arguments) {
  record_graphics(self, op, arguments);
  return native_value(Value::undefined());
}

Value rectangle_value(Interpreter& interpreter, double x, double y, double width, double height) {
  Class* rectangle = find_class(interpreter, "flash.geom::Rectangle");
  if (rectangle == nullptr) return Value::null();
  auto instance = interpreter.make_instance(*rectangle);
  set_property(*instance, "x", Value::number(x));
  set_property(*instance, "y", Value::number(y));
  set_property(*instance, "width", Value::number(width));
  set_property(*instance, "height", Value::number(height));
  set_property(*instance, "left", Value::number(x));
  set_property(*instance, "top", Value::number(y));
  set_property(*instance, "right", Value::number(x + width));
  set_property(*instance, "bottom", Value::number(y + height));
  return Value::object(std::move(instance));
}

ExecutionResult display_graphics(Interpreter& interpreter, const Value& self) {
  DisplayObject* object = display_self(self);
  if (object == nullptr) {
    return native_value(Value::null());
  }
  if (object->graphics().is_object()) {
    return native_value(object->graphics());
  }
  Class* graphics_class = find_class(interpreter, "flash.display::Graphics");
  if (graphics_class == nullptr) {
    return native_value(Value::null());
  }
  Value graphics = Value::object(std::make_shared<GraphicsObject>(
      graphics_class, interpreter.runtime().next_graphics_key()));
  object->set_graphics(graphics);
  return native_value(std::move(graphics));
}

const DisplayObject* display_argument(const std::vector<Value>& arguments) {
  const Value value = argument_at(arguments, 0);
  if (!value.is_object() || value.as_object()->kind() != ObjectKind::Display) {
    return nullptr;
  }
  return static_cast<const DisplayObject*>(value.as_object().get());
}

ExecutionResult display_get_bounds(Interpreter& interpreter, const Value& self,
                                   const std::vector<Value>& arguments) {
  DisplayObject* object = display_self(self);
  if (object == nullptr) {
    return native_value(Value::null());
  }
  double x = 0.0;
  double y = 0.0;
  double width = 0.0;
  double height = 0.0;
  display_bounds(*object, display_argument(arguments), x, y, width, height);
  return native_value(rectangle_value(interpreter, x, y, width, height));
}

ExecutionResult display_hit_test(const Value& self, const std::vector<Value>& arguments) {
  DisplayObject* object = display_self(self);
  if (object == nullptr) {
    return native_value(Value::boolean(false));
  }
  if (const DisplayObject* other = display_argument(arguments)) {
    return native_value(Value::boolean(hit_test_object(*object, *other)));
  }
  const bool shape_flag = arguments.size() > 2 && to_boolean(arguments[2]);
  return native_value(Value::boolean(hit_test_point(*object, to_number(argument_at(arguments, 0)),
                                                    to_number(argument_at(arguments, 1)),
                                                    shape_flag)));
}

ExecutionResult display_hit_test_point(const Value& self, const std::vector<Value>& arguments) {
  DisplayObject* object = display_self(self);
  if (object == nullptr) {
    return native_value(Value::boolean(false));
  }
  const bool shape_flag = arguments.size() > 2 && to_boolean(arguments[2]);
  return native_value(Value::boolean(hit_test_point(*object, to_number(argument_at(arguments, 0)),
                                                    to_number(argument_at(arguments, 1)),
                                                    shape_flag)));
}

ExecutionResult display_hit_test_object(const Value& self, const std::vector<Value>& arguments) {
  DisplayObject* object = display_self(self);
  const DisplayObject* other = display_argument(arguments);
  return native_value(Value::boolean(object != nullptr && other != nullptr &&
                                     hit_test_object(*object, *other)));
}

ExecutionResult display_transform_get(Interpreter& interpreter, const Value& self) {
  DisplayObject* object = display_self(self);
  if (object == nullptr) {
    return native_value(Value::null());
  }
  Class* object_class = find_class(interpreter, "Object");
  Class* color_class = find_class(interpreter, "flash.geom::ColorTransform");
  Class* matrix_class = find_class(interpreter, "flash.geom::Matrix");
  if (object_class == nullptr || color_class == nullptr || matrix_class == nullptr) {
    return native_value(Value::null());
  }
  auto transform = interpreter.make_instance(*object_class);
  auto color = interpreter.make_instance(*color_class);
  set_property(*color, "redMultiplier", Value::number(object->color_multiply()[0]));
  set_property(*color, "greenMultiplier", Value::number(object->color_multiply()[1]));
  set_property(*color, "blueMultiplier", Value::number(object->color_multiply()[2]));
  set_property(*color, "alphaMultiplier", Value::number(object->color_multiply()[3]));
  set_property(*color, "redOffset", Value::number(object->color_add()[0]));
  set_property(*color, "greenOffset", Value::number(object->color_add()[1]));
  set_property(*color, "blueOffset", Value::number(object->color_add()[2]));
  set_property(*color, "alphaOffset", Value::number(object->color_add()[3]));
  auto matrix = interpreter.make_instance(*matrix_class);
  set_property(*matrix, "a", Value::number(object->scale_x()));
  set_property(*matrix, "b", Value::number(0.0));
  set_property(*matrix, "c", Value::number(0.0));
  set_property(*matrix, "d", Value::number(object->scale_y()));
  set_property(*matrix, "tx", Value::number(object->x()));
  set_property(*matrix, "ty", Value::number(object->y()));
  set_property(*transform, "colorTransform", Value::object(std::move(color)));
  set_property(*transform, "matrix", Value::object(std::move(matrix)));
  return native_value(Value::object(std::move(transform)));
}

ExecutionResult display_transform_set(Interpreter& interpreter, const Value& self,
                                      const std::vector<Value>& arguments) {
  (void)interpreter;
  DisplayObject* object = display_self(self);
  if (object == nullptr || !argument_at(arguments, 0).is_object()) {
    return native_value(Value::undefined());
  }
  const Object& transform = *argument_at(arguments, 0).as_object();
  const Value color_value = property_of(transform, "colorTransform");
  if (color_value.is_object()) {
    const Object& color = *color_value.as_object();
    const double multiply[4] = {number_property(color, "redMultiplier", 1.0),
                                number_property(color, "greenMultiplier", 1.0),
                                number_property(color, "blueMultiplier", 1.0),
                                number_property(color, "alphaMultiplier", 1.0)};
    const double add[4] = {number_property(color, "redOffset", 0.0),
                           number_property(color, "greenOffset", 0.0),
                           number_property(color, "blueOffset", 0.0),
                           number_property(color, "alphaOffset", 0.0)};
    object->set_color_multiply(multiply);
    object->set_color_add(add);
  }
  return native_value(Value::undefined());
}

void set_info_domain(Interpreter& interpreter, Object& info,
                     const std::shared_ptr<ApplicationDomainObject>& domain) {
  set_property(info, "applicationDomain",
               Value::object(domain == nullptr ? interpreter.runtime().current_domain() : domain));
}

Value make_loader_info(Interpreter& interpreter,
                       const std::shared_ptr<ApplicationDomainObject>& domain) {
  Class* info_class = find_class(interpreter, "flash.display::LoaderInfo");
  Class* object_class = find_class(interpreter, "Object");
  if (info_class == nullptr || object_class == nullptr) {
    return Value::null();
  }
  auto info = interpreter.make_instance(*info_class);
  set_info_domain(interpreter, *info, domain);
  set_property(*info, "parameters",
               Value::object(interpreter.make_instance(*object_class)));
  return Value::object(std::move(info));
}

Value content_loader_info(Interpreter& interpreter, LoaderObject& loader) {
  if (loader.content_loader_info.is_object()) return loader.content_loader_info;
  Value value = make_loader_info(interpreter, loader.domain);
  if (value.is_object()) {
    loader.content_loader_info = value;
    refresh_content_loader_info(interpreter, loader);
  }
  return value;
}

ExecutionResult loader_content_loader_info(Interpreter& interpreter, const Value& self) {
  auto* loader = self.is_object() ? dynamic_cast<LoaderObject*>(self.as_object().get()) : nullptr;
  if (loader == nullptr) return native_value(Value::null());
  return native_value(content_loader_info(interpreter, *loader));
}

ExecutionResult loader_content(const Value& self) {
  auto* loader = self.is_object() ? dynamic_cast<LoaderObject*>(self.as_object().get()) : nullptr;
  if (loader == nullptr || loader->content == nullptr) return native_value(Value::null());
  return native_value(Value::object(loader->content));
}

ExecutionResult display_loader_info(Interpreter& interpreter, const Value& self) {
  auto* content = self.is_object() ? dynamic_cast<DisplayObject*>(self.as_object().get()) : nullptr;
  auto* loader = content == nullptr ? nullptr : dynamic_cast<LoaderObject*>(content->parent());
  if (loader != nullptr && loader->content.get() == content) {
    return native_value(content_loader_info(interpreter, *loader));
  }
  return native_value(make_loader_info(interpreter, nullptr));
}

ExecutionResult keyboard_is_down(Interpreter& interpreter, const std::vector<Value>& arguments) {
  const std::uint32_t key_code = static_cast<std::uint32_t>(to_number(argument_at(arguments, 0)));
  return native_value(Value::boolean(interpreter.runtime().key_pressed(key_code)));
}

ExecutionResult event_format_to_string(const Value& self, const std::vector<Value>& arguments) {
  if (!self.is_object() || self.as_object()->kind() != ObjectKind::Event) {
    return native_value(Value::string(""));
  }
  const auto& event = static_cast<const EventObject&>(*self.as_object());
  const std::string class_name = arguments.empty() ? "Event" : to_string(arguments[0]);
  const std::string text = "[" + class_name + " type=\"" + event.event_type() + "\" bubbles=" +
                           (event.bubbles() ? "true" : "false") + " cancelable=" +
                           (event.cancelable() ? "true" : "false") + "]";
  return native_value(Value::string(text));
}

}

std::shared_ptr<const ShapeGeometry> effective_shape_geometry(const DisplayObject& object) {
  if (const auto& placed = object.shape_geometry()) {
    return placed;
  }
  return drawn_geometry_of(object);
}

void refresh_content_loader_info(Interpreter& interpreter, LoaderObject& loader) {
  if (loader.content_loader_info.is_object()) {
    set_info_domain(interpreter, *loader.content_loader_info.as_object(), loader.domain);
    if (loader.content != nullptr) {
      set_property(*loader.content_loader_info.as_object(), "content",
                   Value::object(loader.content));
    }
  }
}

bool try_compat_native(Interpreter& interpreter, native::Id id, const Value& self,
                       const std::vector<Value>& arguments, std::size_t depth,
                       ExecutionResult& out) {
  (void)depth;
  switch (id) {
    case native::Id::compat_construct:
      out = compat_construct(interpreter, self, arguments);
      return true;
    case native::Id::compat_rect:
      out = compat_rect(interpreter, self);
      return true;
    case native::Id::compat_number:
      out = compat_number(self);
      return true;
    case native::Id::compat_false:
      out = compat_false(self);
      return true;
    case native::Id::compat_undefined:
      out = compat_undefined(self);
      return true;
    case native::Id::compat_null:
      out = compat_null(self);
      return true;
    case native::Id::compat_static_get:
      out = compat_static_get(self, "soundTransform");
      return true;
    case native::Id::compat_static_set:
      out = compat_static_set(self, arguments, "soundTransform");
      return true;
    case native::Id::graphics_construct:
      out = compat_construct(interpreter, self, arguments);
      return true;
    case native::Id::graphics_begin_fill:
      out = graphics_command(self, 0, arguments);
      return true;
    case native::Id::graphics_begin_gradient_fill:
      out = graphics_command(self, 1, arguments);
      return true;
    case native::Id::graphics_end_fill:
      out = graphics_command(self, 2, arguments);
      return true;
    case native::Id::graphics_line_style:
      out = graphics_command(self, 3, arguments);
      return true;
    case native::Id::graphics_move_to:
      out = graphics_command(self, 4, arguments);
      return true;
    case native::Id::graphics_line_to:
      out = graphics_command(self, 5, arguments);
      return true;
    case native::Id::graphics_curve_to:
      out = graphics_command(self, 6, arguments);
      return true;
    case native::Id::graphics_draw_rect:
      out = graphics_command(self, 7, arguments);
      return true;
    case native::Id::graphics_draw_circle:
      out = graphics_command(self, 8, arguments);
      return true;
    case native::Id::graphics_draw_round_rect:
      out = graphics_command(self, 9, arguments);
      return true;
    case native::Id::graphics_clear:
      clear_graphics(self);
      out = native_value(Value::undefined());
      return true;
    case native::Id::graphics_copy_from:
      out = compat_undefined(self);
      return true;
    case native::Id::display_graphics:
      out = display_graphics(interpreter, self);
      return true;
    case native::Id::display_get_bounds:
      out = display_get_bounds(interpreter, self, arguments);
      return true;
    case native::Id::display_hit_test:
      out = display_hit_test(self, arguments);
      return true;
    case native::Id::display_hit_test_point:
      out = display_hit_test_point(self, arguments);
      return true;
    case native::Id::display_hit_test_object:
      out = display_hit_test_object(self, arguments);
      return true;
    case native::Id::display_transform_get:
      out = display_transform_get(interpreter, self);
      return true;
    case native::Id::display_transform_set:
      out = display_transform_set(interpreter, self, arguments);
      return true;
    case native::Id::loader_content_loader_info:
      out = loader_content_loader_info(interpreter, self);
      return true;
    case native::Id::loader_content:
      out = loader_content(self);
      return true;
    case native::Id::loader_unload_and_stop:
      out = compat_undefined(self);
      return true;
    case native::Id::event_format_to_string:
      out = event_format_to_string(self, arguments);
      return true;
    case native::Id::keyboard_is_down:
      out = keyboard_is_down(interpreter, arguments);
      return true;
    case native::Id::display_loader_info:
      out = display_loader_info(interpreter, self);
      return true;
    default:
      return false;
  }
}

}

// --- Merged from native/native_text.cpp ---
namespace fo4::avm2 {

namespace {

TextFieldObject* text_field_self(const Value& self) {
  if (!self.is_object() || self.as_object()->kind() != ObjectKind::Display) {
    return nullptr;
  }
  auto* display = static_cast<DisplayObject*>(self.as_object().get());
  return display->is_text_field() ? static_cast<TextFieldObject*>(display) : nullptr;
}

void set_dynamic(Interpreter& interpreter, Object& object, const char* name, Value value) {
  Multiname multiname;
  multiname.name = name;
  multiname.namespaces.push_back(Namespace{});
  Property& property = object.define_own_property(primary_key(multiname));
  property.kind = PropertyKind::Value;
  property.value = std::move(value);
  (void)interpreter;
}

ExecutionResult text_format_construct(Interpreter& interpreter, const Value& self,
                                      const std::vector<Value>& arguments) {
  if (!self.is_object() || self.as_object()->kind() != ObjectKind::Class) {
    return native_value(Value::null());
  }
  Class* klass = static_cast<const ClassObject&>(*self.as_object()).represented_class();
  if (klass == nullptr) {
    return native_value(Value::null());
  }
  auto instance = interpreter.make_instance(*klass);
  set_dynamic(interpreter, *instance, "font", argument_at(arguments, 0));
  set_dynamic(interpreter, *instance, "size", argument_at(arguments, 1));
  set_dynamic(interpreter, *instance, "color", argument_at(arguments, 2));
  set_dynamic(interpreter, *instance, "bold", argument_at(arguments, 3));
  set_dynamic(interpreter, *instance, "italic", argument_at(arguments, 4));
  set_dynamic(interpreter, *instance, "underline", argument_at(arguments, 5));
  set_dynamic(interpreter, *instance, "url", argument_at(arguments, 6));
  set_dynamic(interpreter, *instance, "target", argument_at(arguments, 7));
  set_dynamic(interpreter, *instance, "align", argument_at(arguments, 8));
  set_dynamic(interpreter, *instance, "leftMargin", argument_at(arguments, 9));
  set_dynamic(interpreter, *instance, "rightMargin", argument_at(arguments, 10));
  set_dynamic(interpreter, *instance, "indent", argument_at(arguments, 11));
  set_dynamic(interpreter, *instance, "leading", argument_at(arguments, 12));
  return native_value(Value::object(std::move(instance)));
}

ExecutionResult text_field_append_text(Interpreter& interpreter, const Value& self,
                                       const std::vector<Value>& arguments) {
  (void)interpreter;
  TextFieldObject* field = text_field_self(self);
  if (field == nullptr) {
    return native_value(Value::undefined());
  }
  field->set_text(field->text() + to_string(argument_at(arguments, 0)));
  return native_value(Value::undefined());
}

ExecutionResult text_field_get_line_text(Interpreter& interpreter, const Value& self,
                                         const std::vector<Value>& arguments) {
  (void)interpreter;
  TextFieldObject* field = text_field_self(self);
  if (field == nullptr) {
    return native_value(Value::string(std::string{}));
  }
  const std::int32_t index = to_int32(argument_at(arguments, 0));
  if (index < 0) {
    return native_value(Value::string(std::string{}));
  }
  return native_value(Value::string(field->line_text(static_cast<std::size_t>(index))));
}

ExecutionResult text_field_get_line_metrics(Interpreter& interpreter, const Value& self,
                                            const std::vector<Value>& arguments) {
  TextFieldObject* field = text_field_self(self);
  Class* metrics_class = const_cast<Class*>(interpreter.runtime().find_class("flash.text::TextLineMetrics"));
  auto instance = metrics_class != nullptr ? interpreter.make_instance(*metrics_class)
                                           : std::make_shared<Object>();
  double x = 0.0;
  double width = 0.0;
  double size = 12.0;
  double leading = 0.0;
  if (field != nullptr) {
    size = field->format().size > 0.0 ? field->format().size : 12.0;
    leading = field->format().leading;
    const std::int32_t index = to_int32(argument_at(arguments, 0));
    if (index >= 0 && static_cast<std::size_t>(index) < field->runs().size()) {
      const TextRun& run = field->runs()[static_cast<std::size_t>(index)];
      x = run.x;
      for (const GlyphPlacement& glyph : run.glyphs) {
        width += glyph.advance;
      }
    }
  }
  const double ascent = size * 0.8;
  const double descent = size * 0.2;
  const double height = ascent + descent + leading;
  set_dynamic(interpreter, *instance, "x", Value::number(x));
  set_dynamic(interpreter, *instance, "width", Value::number(width));
  set_dynamic(interpreter, *instance, "height", Value::number(height));
  set_dynamic(interpreter, *instance, "ascent", Value::number(ascent));
  set_dynamic(interpreter, *instance, "descent", Value::number(descent));
  set_dynamic(interpreter, *instance, "leading", Value::number(leading));
  return native_value(Value::object(std::move(instance)));
}

ExecutionResult text_field_get_char_boundaries(Interpreter& interpreter, const Value& self,
                                               const std::vector<Value>& arguments) {
  TextFieldObject* field = text_field_self(self);
  Class* rect_class = const_cast<Class*>(interpreter.runtime().find_class("flash.geom::Rectangle"));
  auto instance =
      rect_class != nullptr ? interpreter.make_instance(*rect_class) : std::make_shared<Object>();
  double x = 0.0;
  double y = 0.0;
  double width = 0.0;
  double height = 12.0;
  if (field != nullptr) {
    const double size = field->format().size > 0.0 ? field->format().size : 12.0;
    height = size * 1.2;
    const std::int32_t target_index = to_int32(argument_at(arguments, 0));
    std::size_t cursor = 0;
    bool found = false;
    if (target_index >= 0) {
      const std::size_t wanted = static_cast<std::size_t>(target_index);
      for (const TextRun& run : field->runs()) {
        if (wanted < cursor) {
          break;
        }
        if (wanted - cursor < run.glyphs.size()) {
          const GlyphPlacement& glyph = run.glyphs[wanted - cursor];
          x = glyph.x;
          y = run.y;
          width = glyph.advance;
          found = true;
          break;
        }
        cursor += run.glyphs.size() + 1;
      }
    }
    if (!found && target_index < 0) {
      return native_value(Value::null());
    }
  }
  set_dynamic(interpreter, *instance, "x", Value::number(x));
  set_dynamic(interpreter, *instance, "y", Value::number(y));
  set_dynamic(interpreter, *instance, "width", Value::number(width));
  set_dynamic(interpreter, *instance, "height", Value::number(height));
  return native_value(Value::object(std::move(instance)));
}

ExecutionResult text_field_set_text_format(Interpreter& interpreter, const Value& self,
                                           const std::vector<Value>& arguments) {
  (void)interpreter;
  TextFieldObject* field = text_field_self(self);
  if (field == nullptr) {
    return native_value(Value::undefined());
  }
  field->set_format(read_text_format_instance(argument_at(arguments, 0), field->format()));
  return native_value(Value::undefined());
}

ExecutionResult text_field_get_text_format(Interpreter& interpreter, const Value& self,
                                           const std::vector<Value>& arguments) {
  TextFieldObject* field = text_field_self(self);
  if (field == nullptr) {
    return native_value(Value::null());
  }
  (void)arguments;
  return native_value(make_text_format_instance(interpreter, field->format()));
}

}

bool try_text_native(Interpreter& interpreter, native::Id id, const Value& self,
                     const std::vector<Value>& arguments, std::size_t depth,
                     ExecutionResult& out) {
  (void)depth;
  switch (id) {
    case native::Id::text_format_construct:
      out = text_format_construct(interpreter, self, arguments);
      return true;
    case native::Id::text_field_append_text:
      out = text_field_append_text(interpreter, self, arguments);
      return true;
    case native::Id::text_field_get_line_text:
      out = text_field_get_line_text(interpreter, self, arguments);
      return true;
    case native::Id::text_field_get_line_metrics:
      out = text_field_get_line_metrics(interpreter, self, arguments);
      return true;
    case native::Id::text_field_get_char_boundaries:
      out = text_field_get_char_boundaries(interpreter, self, arguments);
      return true;
    case native::Id::text_field_set_text_format:
      out = text_field_set_text_format(interpreter, self, arguments);
      return true;
    case native::Id::text_field_get_text_format:
      out = text_field_get_text_format(interpreter, self, arguments);
      return true;
    default:
      return false;
  }
}

}
