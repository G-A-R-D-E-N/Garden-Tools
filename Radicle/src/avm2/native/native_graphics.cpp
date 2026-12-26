#include "native_graphics.hpp"

#include <fo4/avm2/value.hpp>
#include <fo4/avm2/display.hpp>
#include <fo4/core/constants.hpp>
#include <fo4/swf/swf_text_edit.hpp>

#include "../native_internal.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <fo4/avm2/runtime.hpp>

// --- Merged from native/native_graphics.cpp ---
namespace fo4::avm2 {

namespace {

double number_property(const Object& object, const char* name, double fallback) {
  Multiname multiname = builtin_name(name);
  Value value;
  if (!object.read_value(multiname, value) || !value.is_number_like()) {
    return fallback;
  }
  return value.as_number();
}

std::int32_t twip_coord(double pixels) {
  if (std::isnan(pixels)) {
    return 0;
  }
  const double twips = pixels * k_twips_per_pixel;
  if (twips >= 2147483647.0) {
    return INT32_MAX;
  }
  if (twips <= -2147483648.0) {
    return INT32_MIN;
  }
  return static_cast<std::int32_t>(std::lround(twips));
}

std::uint32_t argb_of(std::uint32_t rgb, double alpha) {
  const double clamped = std::isnan(alpha) ? 0.0 : std::clamp(alpha, 0.0, 1.0);
  return (static_cast<std::uint32_t>(std::lround(clamped * 255.0)) << 24) | (rgb & 0xFFFFFFu);
}

std::int32_t fixed16_of(double value) {
  if (std::isnan(value)) {
    return 0;
  }
  return static_cast<std::int32_t>(
      std::lround(std::clamp(value * 65536.0, -2147483648.0, 2147483647.0)));
}

std::uint8_t byte_of(double value) {
  if (std::isnan(value)) {
    return 0;
  }
  return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0, 255.0)));
}

double number_argument(const std::vector<Value>& arguments, std::size_t index, double fallback) {
  return index < arguments.size() ? to_number(arguments[index]) : fallback;
}

std::string string_argument(const std::vector<Value>& arguments, std::size_t index) {
  const Value value = argument_at(arguments, index);
  return value.is_string() ? value.as_string() : std::string{};
}

std::vector<Value> array_argument(const std::vector<Value>& arguments, std::size_t index) {
  const Value value = argument_at(arguments, index);
  if (value.is_object() && value.as_object()->kind() == ObjectKind::Array) {
    return static_cast<const ArrayObject&>(*value.as_object()).elements();
  }
  return {};
}

swf::SwfFillStyle solid_fill_of(const std::vector<Value>& arguments) {
  swf::SwfFillStyle fill;
  fill.type = 0x00;
  fill.color = argb_of(to_uint32(argument_at(arguments, 0)), number_argument(arguments, 1, 1.0));
  return fill;
}

swf::SwfFillStyle gradient_fill_of(const std::vector<Value>& arguments) {
  swf::SwfFillStyle fill;
  fill.type = string_argument(arguments, 0) == "radial" ? std::uint8_t{0x12} : std::uint8_t{0x10};
  const double focal = number_argument(arguments, 7, 0.0);
  if (fill.type == 0x12 && !std::isnan(focal) && focal != 0.0) {
    fill.type = 0x13;
    fill.focal_point =
        static_cast<std::int16_t>(std::lround(std::clamp(focal, -1.0, 1.0) * 256.0));
  }
  const std::vector<Value> colors = array_argument(arguments, 1);
  const std::vector<Value> alphas = array_argument(arguments, 2);
  const std::vector<Value> ratios = array_argument(arguments, 3);
  for (std::size_t index = 0; index < colors.size(); ++index) {
    swf::SwfGradientStop stop;
    stop.ratio = index < ratios.size() ? byte_of(to_number(ratios[index])) : std::uint8_t{0};
    stop.color = argb_of(to_uint32(colors[index]),
                         index < alphas.size() ? to_number(alphas[index]) : 1.0);
    fill.stops.push_back(stop);
  }
  const Value matrix_value = argument_at(arguments, 4);
  if (matrix_value.is_object()) {
    const Object& matrix = *matrix_value.as_object();
    swf::SwfMatrix transform;
    transform.scale_x = fixed16_of(number_property(matrix, "a", 1.0));
    transform.rotate_skew0 = fixed16_of(number_property(matrix, "b", 0.0));
    transform.rotate_skew1 = fixed16_of(number_property(matrix, "c", 0.0));
    transform.scale_y = fixed16_of(number_property(matrix, "d", 1.0));
    transform.translate_x = twip_coord(number_property(matrix, "tx", 0.0));
    transform.translate_y = twip_coord(number_property(matrix, "ty", 0.0));
    fill.matrix = transform;
  }
  const std::string spread = string_argument(arguments, 5);
  if (spread == "reflect") {
    fill.spread = 1;
  } else if (spread == "repeat") {
    fill.spread = 2;
  }
  if (string_argument(arguments, 6) == "linearRGB") {
    fill.interpolation = 1;
  }
  return fill;
}

std::optional<swf::SwfLineStyle> line_style_of(const std::vector<Value>& arguments) {
  const double thickness =
      number_argument(arguments, 0, std::numeric_limits<double>::quiet_NaN());
  if (std::isnan(thickness)) {
    return std::nullopt;
  }
  swf::SwfLineStyle line;
  line.width = static_cast<std::uint16_t>(std::lround(std::clamp(thickness * k_twips_per_pixel, 0.0, 65535.0)));
  line.color = argb_of(to_uint32(argument_at(arguments, 1)), number_argument(arguments, 2, 1.0));
  const std::string caps = string_argument(arguments, 5);
  const std::string joints = string_argument(arguments, 6);
  unsigned cap_style = 0;
  if (caps == "none") {
    cap_style = 1;
  } else if (caps == "square") {
    cap_style = 2;
  }
  unsigned join_style = 0;
  if (joints == "bevel") {
    join_style = 1;
  } else if (joints == "miter") {
    join_style = 2;
  }
  line.flags = static_cast<std::uint16_t>((cap_style << 14) | (join_style << 12));
  if (join_style == 2) {
    const double limit = number_argument(arguments, 7, 3.0);
    const double scaled = std::isnan(limit) ? 3.0 * 256.0 : limit * 256.0;
    line.miter_limit = static_cast<std::uint16_t>(std::lround(std::clamp(scaled, 0.0, 65535.0)));
  }
  return line;
}

struct GraphicsPen {
  std::int32_t x{0};
  std::int32_t y{0};
};

void emit_move(std::vector<swf::SwfShapeRecord>& records, GraphicsPen& pen, double x, double y) {
  swf::SwfShapeRecord record;
  record.kind = swf::SwfShapeRecordKind::move;
  record.x = twip_coord(x);
  record.y = twip_coord(y);
  pen.x = record.x;
  pen.y = record.y;
  records.push_back(record);
}

std::int32_t twip_delta(std::int32_t from, std::int32_t to) {
  const std::int64_t delta = static_cast<std::int64_t>(to) - static_cast<std::int64_t>(from);
  if (delta >= 2147483647LL) {
    return INT32_MAX;
  }
  if (delta <= -2147483648LL) {
    return INT32_MIN;
  }
  return static_cast<std::int32_t>(delta);
}

void emit_edge(std::vector<swf::SwfShapeRecord>& records, GraphicsPen& pen,
               swf::SwfShapeRecordKind kind, double control_x, double control_y, double x,
               double y) {
  const std::int32_t control_twip_x = twip_coord(control_x);
  const std::int32_t control_twip_y = twip_coord(control_y);
  const std::int32_t end_twip_x = twip_coord(x);
  const std::int32_t end_twip_y = twip_coord(y);
  const bool curved = kind == swf::SwfShapeRecordKind::curved_edge;
  swf::SwfShapeRecord record;
  record.kind = kind;
  record.control_x = twip_delta(pen.x, control_twip_x);
  record.control_y = twip_delta(pen.y, control_twip_y);
  record.x = twip_delta(curved ? control_twip_x : pen.x, end_twip_x);
  record.y = twip_delta(curved ? control_twip_y : pen.y, end_twip_y);
  pen.x = end_twip_x;
  pen.y = end_twip_y;
  records.push_back(record);
}

void emit_fill_break(std::vector<swf::SwfShapeRecord>& records, std::uint16_t fill1) {
  swf::SwfShapeRecord record;
  record.kind = swf::SwfShapeRecordKind::style_change;
  record.has_fill0 = true;
  record.has_fill1 = true;
  record.fill0 = 0;
  record.fill1 = fill1;
  records.push_back(record);
}

void emit_line_break(std::vector<swf::SwfShapeRecord>& records, std::uint16_t line) {
  swf::SwfShapeRecord record;
  record.kind = swf::SwfShapeRecordKind::style_change;
  record.has_line = true;
  record.line = line;
  records.push_back(record);
}

swf::SwfShape graphics_shape(const GraphicsObject& graphics) {
  swf::SwfShape shape;
  std::vector<swf::SwfShapeRecord>& records = shape.records;
  bool filling = false;
  std::uint16_t fill_index = 0;
  std::uint16_t line_index = 0;
  std::uint16_t active_line = 0;
  GraphicsPen pen;
  GraphicsPen subpath;
  auto edge_to = [&](double x, double y) {
    emit_edge(records, pen, swf::SwfShapeRecordKind::straight_edge, 0.0, 0.0, x, y);
  };
  auto curve_to = [&](double control_x, double control_y, double x, double y) {
    emit_edge(records, pen, swf::SwfShapeRecordKind::curved_edge, control_x, control_y, x, y);
  };
  auto close_subpath = [&]() {
    if (filling && (pen.x != subpath.x || pen.y != subpath.y)) {
      if (active_line != 0) emit_line_break(records, 0);
      edge_to(subpath.x / k_twips_per_pixel, subpath.y / k_twips_per_pixel);
      if (active_line != 0) emit_line_break(records, active_line);
    }
  };
  auto begin_subpath = [&](double x, double y) {
    close_subpath();
    emit_move(records, pen, x, y);
    subpath = pen;
  };
  for (const GraphicsCommand& command : graphics.commands) {
    switch (command.op) {
      case 0:
      case 1:
        close_subpath();
        filling = true;
        subpath = pen;
        if (fill_index < 0xFFFFu) {
          ++fill_index;
          shape.fill_styles.push_back(command.fill.value_or(swf::SwfFillStyle{}));
        }
        emit_fill_break(records, fill_index);
        break;
      case 2:
        close_subpath();
        filling = false;
        emit_fill_break(records, 0);
        break;
      case 3: {
        std::uint16_t next_line = 0;
        if (command.line && line_index < 0xFFFFu) {
          ++line_index;
          shape.line_styles.push_back(*command.line);
          next_line = line_index;
        }
        active_line = next_line;
        emit_line_break(records, next_line);
        break;
      }
      case 4:
        begin_subpath(command.values[0], command.values[1]);
        break;
      case 5:
        edge_to(command.values[0], command.values[1]);
        break;
      case 6:
        emit_edge(records, pen, swf::SwfShapeRecordKind::curved_edge, command.values[0],
                  command.values[1], command.values[2], command.values[3]);
        break;
      case 7: {
        const double x = command.values[0];
        const double y = command.values[1];
        const double right = x + command.values[2];
        const double bottom = y + command.values[3];
        begin_subpath(x, y);
        edge_to(right, y);
        edge_to(right, bottom);
        edge_to(x, bottom);
        edge_to(x, y);
        break;
      }
      case 8: {
        const double x = command.values[0];
        const double y = command.values[1];
        const double radius = command.values[2];
        const double arc = 3.141592653589793 / 4.0;
        const double control_radius = radius / std::cos(arc / 2.0);
        begin_subpath(x + radius, y);
        for (int step = 0; step < 8; ++step) {
          const double start = step * arc;
          const double middle = start + arc / 2.0;
          const double end = start + arc;
          curve_to(x + control_radius * std::cos(middle), y + control_radius * std::sin(middle),
                   x + radius * std::cos(end), y + radius * std::sin(end));
        }
        break;
      }
      case 9: {
        const double x = command.values[0];
        const double y = command.values[1];
        const double right = x + command.values[2];
        const double bottom = y + command.values[3];
        const double cut_x = command.values[4] / 2.0;
        const double cut_y = command.values[5] / 2.0;
        begin_subpath(x + cut_x, y);
        edge_to(right - cut_x, y);
        curve_to(right, y, right, y + cut_y);
        edge_to(right, bottom - cut_y);
        curve_to(right, bottom, right - cut_x, bottom);
        edge_to(x + cut_x, bottom);
        curve_to(x, bottom, x, bottom - cut_y);
        edge_to(x, y + cut_y);
        curve_to(x, y, x + cut_x, y);
        break;
      }
      default:
        break;
    }
  }
  close_subpath();
  return shape;
}

const GraphicsObject* drawn_graphics_of(const DisplayObject& object) {
  if (!object.graphics().is_object()) {
    return nullptr;
  }
  const Object& graphics_value = *object.graphics().as_object();
  const Class* klass = graphics_value.instance_class();
  if (klass == nullptr || klass->name != "flash.display::Graphics") {
    return nullptr;
  }
  return static_cast<const GraphicsObject*>(&graphics_value);
}

void rebuild_geometry(const GraphicsObject& graphics) {
  graphics.geometry = std::make_shared<const ShapeGeometry>(
      geometry_from_shape_records(graphics_shape(graphics).records, k_twips_per_pixel));
}

void build_art(const GraphicsObject& graphics) {
  graphics.art = std::make_shared<const swf::ArtShape>(
      swf::shape_art(graphics_shape(graphics), 1.0 / k_twips_per_pixel));
}

}

GraphicsObject::GraphicsObject(Class* graphics_class, std::uint64_t graphics_key)
    : Object(ObjectKind::Object), key(graphics_key) {
  if (graphics_class != nullptr) {
    set_instance_class(graphics_class);
    if (graphics_class->prototype_object != nullptr) {
      set_prototype(graphics_class->prototype_object);
    }
  }
  set_dynamic(true);
}

GraphicsObject* graphics_self(const Value& self) {
  if (!self.is_object()) {
    return nullptr;
  }
  const Class* klass = self.as_object()->instance_class();
  if (klass == nullptr || klass->name != "flash.display::Graphics") {
    return nullptr;
  }
  return static_cast<GraphicsObject*>(self.as_object().get());
}

void record_graphics(const Value& self, std::uint8_t op, const std::vector<Value>& arguments) {
  GraphicsObject* graphics = graphics_self(self);
  if (graphics == nullptr) {
    return;
  }
  GraphicsCommand command;
  command.op = op;
  std::size_t number_index = 0;
  for (const Value& argument : arguments) {
    if (argument.is_number_like() && number_index < 6) {
      command.values[number_index++] = argument.as_number();
    }
  }
  if (op == 0) {
    command.fill = solid_fill_of(arguments);
  } else if (op == 1) {
    command.fill = gradient_fill_of(arguments);
  } else if (op == 3) {
    command.line = line_style_of(arguments);
  }
  graphics->commands.push_back(command);
  graphics->revision += 1;
  graphics->geometry.reset();
  graphics->art.reset();
}

void clear_graphics(const Value& self) {
  if (GraphicsObject* graphics = graphics_self(self)) {
    graphics->commands.clear();
    graphics->geometry.reset();
    graphics->art.reset();
    graphics->revision += 1;
  }
}

std::shared_ptr<const ShapeGeometry> drawn_geometry_of(const DisplayObject& object) {
  static const std::shared_ptr<const ShapeGeometry> kNone =
      std::make_shared<const ShapeGeometry>();
  const GraphicsObject* graphics = drawn_graphics_of(object);
  if (graphics == nullptr) {
    return kNone;
  }
  if (graphics->geometry == nullptr) {
    rebuild_geometry(*graphics);
  }
  return graphics->geometry;
}

DrawnArt drawn_art_of(const DisplayObject& object) {
  DrawnArt drawn;
  const GraphicsObject* graphics = drawn_graphics_of(object);
  if (graphics == nullptr) {
    return drawn;
  }
  if (graphics->art == nullptr) {
    build_art(*graphics);
  }
  drawn.key = graphics->key;
  drawn.revision = graphics->revision;
  drawn.shape = graphics->art;
  return drawn;
}

}

// --- Merged from native/native_system.cpp ---
namespace fo4::avm2 {

namespace {

void add_constant(Class& klass, const char* name, Value value, std::uint32_t& next_slot) {
  Trait trait;
  trait.multiname = builtin_name(name);
  trait.kind = TraitKind::Const;
  trait.slot_id = next_slot;
  next_slot += 1;
  trait.has_default = true;
  trait.default_value = std::move(value);
  klass.class_traits.push_back(std::move(trait));
}

void add_static_method(Class& klass, const char* name, native::Id id) {
  auto function = std::make_shared<FunctionObject>(name, nullptr, kNoMethod);
  function->set_native_id(static_cast<std::uint32_t>(id));
  function->set_owner_class(&klass);
  Trait trait;
  trait.multiname = builtin_name(name);
  trait.kind = TraitKind::Method;
  trait.function = std::move(function);
  klass.class_traits.push_back(std::move(trait));
}

ExecutionResult enumerate_fonts(Interpreter& interpreter) {
  return native_value(Value::object(make_array_value(interpreter, {})));
}

ExecutionResult scaleform_visible_rect(Interpreter& interpreter, const Value& self) {
  Class* rect_class = const_cast<Class*>(interpreter.runtime().find_class("flash.geom::Rectangle"));
  auto instance =
      rect_class != nullptr ? interpreter.make_instance(*rect_class) : std::make_shared<Object>();
  double width = 1280.0;
  double height = 720.0;
  if (self.is_object() && self.as_object()->kind() == ObjectKind::Display) {
    const auto& display = static_cast<const DisplayObject&>(*self.as_object());
    if (display.stage_width() > 0.0) {
      width = display.stage_width();
    }
    if (display.stage_height() > 0.0) {
      height = display.stage_height();
    }
  }
  const auto set_num = [&](const char* name, double value) {
    Property& property = instance->define_own_property(primary_key(builtin_name(name)));
    property.kind = PropertyKind::Value;
    property.value = Value::number(value);
  };
  set_num("x", 0.0);
  set_num("y", 0.0);
  set_num("width", width);
  set_num("height", height);
  return native_value(Value::object(std::move(instance)));
}

void add_static_getter_sys(Class& klass, const char* name, native::Id id) {
  auto function = std::make_shared<FunctionObject>(name, nullptr, kNoMethod);
  function->set_native_id(static_cast<std::uint32_t>(id));
  function->set_owner_class(&klass);
  Trait trait;
  trait.multiname = builtin_name(name);
  trait.kind = TraitKind::Getter;
  trait.function = std::move(function);
  klass.class_traits.push_back(std::move(trait));
}

}

RuntimeStatus Runtime::install_system_builtins() {
  Class* object_class = const_cast<Class*>(find_class("Object"));
  Class* event_dispatcher = const_cast<Class*>(find_class("flash.events::EventDispatcher"));
  Class* text_auto_size = add_builtin_class("TextFieldAutoSize", "flash.text", object_class);
  Class* capabilities = add_builtin_class("Capabilities", "flash.system", object_class);
  Class* security = add_builtin_class("Security", "flash.system", object_class);
  Class* security_domain = add_builtin_class("SecurityDomain", "flash.system", object_class);
  Class* font = add_builtin_class("Font", "flash.text", object_class);
  Class* filter_quality = add_builtin_class("BitmapFilterQuality", "flash.filters", object_class);
  Class* event_dispatcher_interface =
      add_builtin_class("IEventDispatcher", "flash.events", nullptr);
  if (object_class == nullptr || event_dispatcher == nullptr || text_auto_size == nullptr ||
      capabilities == nullptr || security == nullptr || security_domain == nullptr ||
      font == nullptr || filter_quality == nullptr || event_dispatcher_interface == nullptr) {
    return RuntimeStatus::InvalidTrait;
  }

  event_dispatcher_interface->is_interface = true;
  event_dispatcher->interfaces.push_back(event_dispatcher_interface);

  std::uint32_t auto_size_slot = 0;
  add_constant(*text_auto_size, "NONE", Value::string("none"), auto_size_slot);
  add_constant(*text_auto_size, "LEFT", Value::string("left"), auto_size_slot);
  add_constant(*text_auto_size, "RIGHT", Value::string("right"), auto_size_slot);
  add_constant(*text_auto_size, "CENTER", Value::string("center"), auto_size_slot);

  std::uint32_t capabilities_slot = 0;
  add_constant(*capabilities, "language", Value::string("en"), capabilities_slot);
  add_constant(*capabilities, "os", Value::string("Windows"), capabilities_slot);
  add_constant(*capabilities, "version", Value::string("WIN 32,0,0,0"), capabilities_slot);
  add_constant(*capabilities, "playerType", Value::string("StandAlone"), capabilities_slot);
  add_constant(*capabilities, "isDebugger", Value::boolean(false), capabilities_slot);

  std::uint32_t security_slot = 0;
  add_constant(*security, "sandboxType", Value::string("application"), security_slot);
  add_constant(*security, "LOCAL_TRUSTED", Value::string("localTrusted"), security_slot);
  add_constant(*security, "LOCAL_WITH_FILE", Value::string("localWithFile"), security_slot);
  add_constant(*security, "LOCAL_WITH_NETWORK", Value::string("localWithNetwork"), security_slot);
  add_constant(*security, "REMOTE", Value::string("remote"), security_slot);
  add_constant(*security, "APPLICATION", Value::string("application"), security_slot);
  add_static_method(*security, "allowDomain", native::Id::compat_undefined);
  add_static_method(*security, "allowInsecureDomain", native::Id::compat_undefined);
  add_static_method(*security, "loadPolicyFile", native::Id::compat_undefined);

  add_static_method(*font, "registerFont", native::Id::compat_undefined);
  add_static_method(*font, "enumerateFonts", native::Id::font_enumerate_fonts);

  std::uint32_t filter_quality_slot = 0;
  add_constant(*filter_quality, "LOW", Value::int32(1), filter_quality_slot);
  add_constant(*filter_quality, "MEDIUM", Value::int32(2), filter_quality_slot);
  add_constant(*filter_quality, "HIGH", Value::int32(3), filter_quality_slot);

  Class* stage_align = add_builtin_class("StageAlign", "flash.display", object_class);
  if (stage_align != nullptr) {
    std::uint32_t align_slot = 0;
    add_constant(*stage_align, "TOP", Value::string("T"), align_slot);
    add_constant(*stage_align, "BOTTOM", Value::string("B"), align_slot);
    add_constant(*stage_align, "LEFT", Value::string("L"), align_slot);
    add_constant(*stage_align, "RIGHT", Value::string("R"), align_slot);
    add_constant(*stage_align, "TOP_LEFT", Value::string("TL"), align_slot);
    add_constant(*stage_align, "TOP_RIGHT", Value::string("TR"), align_slot);
    add_constant(*stage_align, "BOTTOM_LEFT", Value::string("BL"), align_slot);
    add_constant(*stage_align, "BOTTOM_RIGHT", Value::string("BR"), align_slot);
  }
  Class* stage_quality = add_builtin_class("StageQuality", "flash.display", object_class);
  if (stage_quality != nullptr) {
    std::uint32_t quality_slot = 0;
    add_constant(*stage_quality, "LOW", Value::string("low"), quality_slot);
    add_constant(*stage_quality, "MEDIUM", Value::string("medium"), quality_slot);
    add_constant(*stage_quality, "HIGH", Value::string("high"), quality_slot);
    add_constant(*stage_quality, "BEST", Value::string("best"), quality_slot);
  }
  Class* scaleform_extensions = add_builtin_class("Extensions", "scaleform.gfx", object_class);
  if (scaleform_extensions != nullptr) {
    std::uint32_t ext_slot = 0;
    add_constant(*scaleform_extensions, "isScaleform", Value::boolean(true), ext_slot);
    add_static_getter_sys(*scaleform_extensions, "visibleRect", native::Id::scaleform_visible_rect);
    add_static_method(*scaleform_extensions, "getTopMostEntity", native::Id::compat_null);
    add_static_method(*scaleform_extensions, "setEdgeAAMode", native::Id::compat_undefined);
    add_static_method(*scaleform_extensions, "getEdgeAAMode", native::Id::compat_number);
    add_static_method(*scaleform_extensions, "setMouseCursorType", native::Id::compat_undefined);
    add_static_method(*scaleform_extensions, "getMouseCursorType", native::Id::compat_undefined);
  }
  return RuntimeStatus::Ok;
}

bool try_system_native(Interpreter& interpreter, native::Id id, const Value& self,
                       const std::vector<Value>& arguments, std::size_t depth,
                       ExecutionResult& out) {
  (void)self;
  (void)arguments;
  (void)depth;
  if (id == native::Id::font_enumerate_fonts) {
    out = enumerate_fonts(interpreter);
    return true;
  }
  if (id == native::Id::scaleform_visible_rect) {
    out = scaleform_visible_rect(interpreter, self);
    return true;
  }
  return false;
}

}

// --- Merged from native/native_error.cpp ---
namespace fo4::avm2 {

namespace {

std::string error_name_from_class(const Value& self) {
  if (!self.is_object() || self.as_object()->kind() != ObjectKind::Class) {
    return "Error";
  }
  const Class* klass = static_cast<const ClassObject&>(*self.as_object()).represented_class();
  if (klass == nullptr) {
    return "Error";
  }
  const std::string& rendered = klass->name;
  const std::size_t separator = rendered.rfind("::");
  return separator == std::string::npos ? rendered : rendered.substr(separator + 2);
}

ExecutionResult error_construct(Interpreter& interpreter, const Value& self,
                                const std::vector<Value>& arguments) {
  (void)interpreter;
  const std::string error_name = error_name_from_class(self);
  std::string message;
  if (!arguments.empty() && !arguments[0].is_undefined()) {
    message = to_string(arguments[0]);
  }
  auto error = std::make_shared<ErrorObject>(error_name, message);
  Class* klass = nullptr;
  if (self.is_object() && self.as_object()->kind() == ObjectKind::Class) {
    klass = static_cast<const ClassObject&>(*self.as_object()).represented_class();
  }
  if (klass != nullptr) {
    error->set_instance_class(klass);
    if (klass->prototype_object != nullptr) {
      error->set_prototype(klass->prototype_object);
    }
  }
  return native_value(Value::object(std::move(error)));
}

ExecutionResult error_to_string(const Value& self) {
  if (self.is_object() && self.as_object()->kind() == ObjectKind::Error) {
    const auto& error = static_cast<const ErrorObject&>(*self.as_object());
    if (error.message().empty()) {
      return native_value(Value::string(error.error_name()));
    }
    return native_value(Value::string(error.error_name() + ": " + error.message()));
  }
  return native_value(Value::string(std::string{"Error"}));
}

}

bool try_error_native(Interpreter& interpreter, native::Id id, const Value& self,
                      const std::vector<Value>& arguments, std::size_t depth,
                      ExecutionResult& out) {
  (void)interpreter;
  (void)depth;
  switch (id) {
    case native::Id::error_construct:
      out = error_construct(interpreter, self, arguments);
      return true;
    case native::Id::error_to_string:
      out = error_to_string(self);
      return true;
    default:
      return false;
  }
}

}
