#include <fo4/avm2/events.hpp>
#include <cstddef>
#include <cstdint>
#include <vector>
#include <fo4/avm2/value.hpp>
#include <fo4/avm2/display.hpp>
#include <fo4/avm2/runtime.hpp>
#include "native_internal.hpp"
#include <algorithm>
#include <memory>
#include <string>
#include <utility>

namespace fo4::avm2 {

namespace {

/* The SWF ADPCM step/index tables must stay canonical because a wrong table decodes noise. */
constexpr std::int32_t kStepTable[89] = {
    7,     8,     9,     10,    11,    12,    13,    14,    16,    17,    19,    21,
    23,    25,    28,    31,    34,    37,    41,    45,    50,    55,    60,    66,
    73,    80,    88,    97,    107,   118,   130,   143,   157,   173,   190,   209,
    230,   253,   279,   307,   337,   371,   408,   449,   494,   544,   598,   658,
    724,   796,   876,   963,   1060,  1166,  1282,  1411,  1552,  1707,  1878,
    2066,  2272,  2499,  2749,  3024,  3327,  3660,  4026,  4428,  4871,  5358,
    5894,  6484,  7132,  7845,  8630,  9493,  10442, 11487, 12635, 13899, 15289,
    16818, 18500, 20350, 22385, 24623, 27086, 29794, 32767};

constexpr std::int8_t kIndexTable[16] = {-1, -1, -1, -1, 2, 4, 6, 8,
                                         -1, -1, -1, -1, 2, 4, 6, 8};

std::int16_t clamp_sample(std::int32_t value) {
  if (value > 32767) return 32767;
  if (value < -32768) return -32768;
  return static_cast<std::int16_t>(value);
}

std::uint32_t sample_rate_from(std::uint8_t rate) {
  switch (rate) {
    case 0:
      return 5512;
    case 1:
      return 11025;
    case 2:
      return 22050;
    default:
      return 44100;
  }
}

}  // namespace

bool decode_sound(const SoundResource& resource, DecodedSound& out) {
  out = {};
  out.sample_rate = sample_rate_from(resource.rate);
  out.channels = resource.stereo ? 2 : 1;
  if (resource.payload.size() <= 7 || resource.sample_count == 0) return false;
  const std::uint8_t* data = resource.payload.data() + 7;
  const std::size_t size = resource.payload.size() - 7;
  const std::uint32_t channels = out.channels;
  const std::uint32_t sample_count = resource.sample_count;

  if (resource.format == 0 || resource.format == 3) {
    if (resource.sample_16bit) {
      const std::size_t needed = static_cast<std::size_t>(sample_count) * channels * 2;
      if (size < needed) return false;
      out.samples.resize(static_cast<std::size_t>(sample_count) * channels);
      for (std::size_t index = 0; index < out.samples.size(); ++index) {
        const std::uint8_t first = data[index * 2];
        const std::uint8_t second = data[index * 2 + 1];
        const std::uint16_t raw = resource.format == 3
                                      ? static_cast<std::uint16_t>(first | (second << 8))
                                      : static_cast<std::uint16_t>((first << 8) | second);
        out.samples[index] = static_cast<std::int16_t>(raw);
      }
      return true;
    }
    const std::size_t needed = static_cast<std::size_t>(sample_count) * channels;
    if (size < needed) return false;
    out.samples.resize(needed);
    for (std::size_t index = 0; index < needed; ++index) {
      out.samples[index] = static_cast<std::int16_t>(
          static_cast<std::int16_t>(static_cast<std::int8_t>(data[index])) << 8);
    }
    return true;
  }

  if (resource.format != 1) return false;

  constexpr std::uint32_t kBlockSamples = 4096;
  std::size_t position = 0;
  std::uint32_t decoded = 0;
  while (decoded < sample_count) {
    if (position + 3 * channels > size) return false;
    std::vector<std::int32_t> predictors(channels, 0);
    std::vector<std::int32_t> indexes(channels, 0);
    for (std::uint32_t channel = 0; channel < channels; ++channel) {
      predictors[channel] =
          static_cast<std::int16_t>((data[position] << 8) | data[position + 1]);
      indexes[channel] = data[position + 2];
      position += 3;
      if (indexes[channel] > 88) return false;
    }
    const std::uint32_t block_samples =
        sample_count - decoded < kBlockSamples ? sample_count - decoded : kBlockSamples;
    const std::size_t channel_bytes = block_samples / 2;
    if (position + channel_bytes * channels > size) return false;
    for (std::uint32_t channel = 0; channel < channels; ++channel) {
      std::int32_t value = predictors[channel];
      std::int32_t index = indexes[channel];
      out.samples.push_back(clamp_sample(value));
      const std::uint8_t* channel_data = data + position + channel_bytes * channel;
      for (std::uint32_t sample = 1; sample < block_samples; ++sample) {
        const std::uint8_t packed = channel_data[(sample - 1) / 2];
        const std::uint8_t nibble = ((sample - 1) % 2 == 0)
                                        ? static_cast<std::uint8_t>(packed >> 4)
                                        : static_cast<std::uint8_t>(packed & 0x0Fu);
        const std::int32_t step = kStepTable[index];
        std::int32_t delta = step >> 3;
        if ((nibble & 4u) != 0) delta += step >> 2;
        if ((nibble & 2u) != 0) delta += step >> 1;
        if ((nibble & 1u) != 0) delta += step;
        if ((nibble & 8u) != 0) delta = -delta;
        value += delta;
        out.samples.push_back(clamp_sample(value));
        std::int32_t next_index = index + kIndexTable[nibble];
        if (next_index < 0) next_index = 0;
        if (next_index > 88) next_index = 88;
        index = next_index;
      }
    }
    position += channel_bytes * channels;
    decoded += block_samples;
  }
  return true;
}

}  // namespace fo4::avm2

namespace fo4::avm2 {

namespace {

std::vector<std::shared_ptr<Object>> propagation_path(const std::shared_ptr<Object>& target) {
  std::vector<std::shared_ptr<Object>> path;
  Object* current = target.get();
  while (current != nullptr) {
    auto shared = current->kind() == ObjectKind::Display
                      ? static_cast<DisplayObject*>(current)->shared_from_this()
                      : std::shared_ptr<Object>{};
    path.push_back(shared != nullptr ? shared : target);
    if (current->kind() != ObjectKind::Display) {
      break;
    }
    current = static_cast<DisplayObject*>(current)->parent();
  }
  std::reverse(path.begin(), path.end());
  return path;
}

ExecutionResult invoke_listeners(Interpreter& interpreter, Object& node,
                                 const std::shared_ptr<Object>& node_value,
                                 const std::shared_ptr<EventObject>& event, bool capture_only,
                                 std::size_t depth) {
  std::vector<EventListener> listeners = node.event_listeners();
  ExecutionResult first;
  for (const EventListener& listener : listeners) {
    if (listener.type != event->event_type() || listener.function == nullptr) {
      continue;
    }
    if (capture_only && !listener.use_capture) {
      continue;
    }
    if (!capture_only && event->event_phase() != 2 && listener.use_capture) {
      continue;
    }
    event->set_current_target(node_value);
    ExecutionResult result = interpreter.call_function(*listener.function, Value::object(node_value),
                                                       {Value::object(event)}, depth + 1);
    interpreter.record_handler_failure(result);
    if (first.ok()) {
      first = std::move(result);
    }
    if (event->immediate_stopped()) {
      break;
    }
  }
  return first;
}

ExecutionResult dispatch_focus(Interpreter& interpreter, const std::shared_ptr<DisplayObject>& node,
                               const char* type, const std::shared_ptr<DisplayObject>& related,
                               std::size_t depth) {
  std::shared_ptr<EventObject> event =
      make_event(interpreter.runtime(), type, true, false, "FocusEvent");
  if (event == nullptr) {
    return ExecutionResult{};
  }
  Property& related_property =
      event->define_own_property(primary_key(builtin_name("relatedObject")));
  related_property.kind = PropertyKind::Value;
  related_property.value = related == nullptr ? Value::null() : Value::object(related);
  return dispatch_event(interpreter, node, event, depth);
}

bool same_listener_function(const FunctionObject* registered, const FunctionObject* given) {
  if (registered == given) {
    return true;
  }
  return registered != nullptr && given != nullptr && registered->bound_receiver() != nullptr &&
         registered->bound_receiver() == given->bound_receiver() &&
         registered->file() == given->file() &&
         registered->method_index() == given->method_index() &&
         registered->native_id() == given->native_id();
}

ExecutionResult dispatch_stage_tree(Interpreter& interpreter,
                                    const std::shared_ptr<DisplayObject>& node, const char* type,
                                    std::size_t depth) {
  ExecutionResult result = dispatch_event(interpreter, node, type, false, depth);
  if (!node->is_container()) {
    return result;
  }
  const auto children = static_cast<DisplayObjectContainer&>(*node).children();
  for (const auto& child : children) {
    ExecutionResult child_result = dispatch_stage_tree(interpreter, child, type, depth);
    if (result.ok()) {
      result = std::move(child_result);
    }
  }
  return result;
}

}  // namespace

EventObject::EventObject(Class* event_class, std::string type, bool bubbles, bool cancelable)
    : Object(ObjectKind::Event),
      type_(std::move(type)),
      bubbles_(bubbles),
      cancelable_(cancelable) {
  if (event_class != nullptr) {
    set_instance_class(event_class);
    if (event_class->prototype_object != nullptr) {
      set_prototype(event_class->prototype_object);
    }
  }
  set_dynamic(true);
}

ExecutionResult dispatch_event(Interpreter& interpreter, const std::shared_ptr<Object>& target,
                               const std::shared_ptr<EventObject>& event, std::size_t depth) {
  if (target == nullptr || event == nullptr) {
    return ExecutionResult{};
  }
  const std::vector<std::shared_ptr<Object>> path = propagation_path(target);
  event->set_target(target);
  if (event->propagation_stopped()) {
    return ExecutionResult{};
  }

  ExecutionResult first;
  const auto keep = [&first](ExecutionResult result) {
    if (first.ok()) {
      first = std::move(result);
    }
  };
  event->set_event_phase(1);
  for (std::size_t index = 0; index + 1 < path.size(); ++index) {
    keep(invoke_listeners(interpreter, *path[index], path[index], event, true, depth));
    if (event->propagation_stopped()) {
      return first;
    }
  }

  event->set_event_phase(2);
  keep(invoke_listeners(interpreter, *path.back(), path.back(), event, false, depth));
  if (event->propagation_stopped() || !event->bubbles()) {
    event->set_current_target(nullptr);
    return first;
  }

  event->set_event_phase(3);
  for (std::size_t index = path.size() - 1; index > 0; --index) {
    keep(invoke_listeners(interpreter, *path[index - 1], path[index - 1], event, false, depth));
    if (event->propagation_stopped()) {
      break;
    }
  }
  event->set_current_target(nullptr);
  return first;
}

ExecutionResult dispatch_event(Interpreter& interpreter, const std::shared_ptr<Object>& target,
                               std::string type, bool bubbles, std::size_t depth) {
  if (target == nullptr) {
    return ExecutionResult{};
  }
  std::shared_ptr<EventObject> event = make_event(interpreter.runtime(), type, bubbles, false);
  if (event == nullptr) {
    return ExecutionResult{};
  }
  return dispatch_event(interpreter, target, event, depth);
}

ExecutionResult dispatch_added(Interpreter& interpreter,
                               const std::shared_ptr<DisplayObject>& child, std::size_t depth) {
  ExecutionResult added = dispatch_event(interpreter, child, "added", true, depth);
  if (child->stage() == nullptr) {
    return added;
  }
  ExecutionResult tree = dispatch_stage_tree(interpreter, child, "addedToStage", depth);
  return added.ok() ? tree : added;
}

ExecutionResult dispatch_removed(Interpreter& interpreter,
                                 const std::shared_ptr<DisplayObject>& child, std::size_t depth) {
  const bool on_stage = child->stage() != nullptr;
  ExecutionResult removed = dispatch_event(interpreter, child, "removed", true, depth);
  if (!on_stage) {
    return removed;
  }
  ExecutionResult tree = dispatch_stage_tree(interpreter, child, "removedFromStage", depth);
  return removed.ok() ? tree : removed;
}

bool add_event_listener(Object& target, std::string_view type, const Value& listener,
                        bool use_capture, std::int32_t priority) {
  if (!listener.is_object() || listener.as_object()->kind() != ObjectKind::Function) {
    return false;
  }
  const auto* function = static_cast<const FunctionObject*>(listener.as_object().get());
  for (const EventListener& existing : target.event_listeners()) {
    if (existing.type == type && existing.use_capture == use_capture &&
        same_listener_function(existing.function.get(), function)) {
      return true;
    }
  }
  EventListener entry;
  entry.type = std::string{type};
  entry.function = std::static_pointer_cast<FunctionObject>(listener.as_object());
  entry.use_capture = use_capture;
  entry.priority = priority;
  target.event_listeners().push_back(std::move(entry));
  std::stable_sort(target.event_listeners().begin(), target.event_listeners().end(),
                   [](const EventListener& left, const EventListener& right) {
                     return left.priority > right.priority;
                   });
  return true;
}

bool remove_event_listener(Object& target, std::string_view type, const Value& listener,
                           bool use_capture) {
  if (!listener.is_object() || listener.as_object()->kind() != ObjectKind::Function) {
    return false;
  }
  const auto* function = static_cast<const FunctionObject*>(listener.as_object().get());
  auto& listeners = target.event_listeners();
  const auto found = std::find_if(listeners.begin(), listeners.end(),
                                  [&](const EventListener& entry) {
                                    return entry.type == type && entry.use_capture == use_capture &&
                                           same_listener_function(entry.function.get(), function);
                                  });
  if (found == listeners.end()) {
    return false;
  }
  listeners.erase(found);
  return true;
}

bool has_event_listener(const Object& target, std::string_view type) {
  for (const EventListener& entry : target.event_listeners()) {
    if (entry.type == type) {
      return true;
    }
  }
  return false;
}

bool will_trigger(const std::shared_ptr<Object>& target, std::string_view type) {
  if (target == nullptr) {
    return false;
  }
  for (const auto& node : propagation_path(target)) {
    if (has_event_listener(*node, type)) {
      return true;
    }
  }
  return false;
}

void sync_frame_listener(Runtime& runtime, const std::shared_ptr<Object>& target) {
  if (target == nullptr || target->kind() != ObjectKind::Display) {
    return;
  }
  const auto display = std::static_pointer_cast<DisplayObject>(target);
  if (has_event_listener(*target, "enterFrame") || has_event_listener(*target, "exitFrame") ||
      has_event_listener(*target, "render")) {
    runtime.track_frame_listener(display);
  } else {
    runtime.untrack_frame_listener(display.get());
  }
}

ExecutionResult set_display_focus(Interpreter& interpreter, DisplayObject& owner,
                                  const std::shared_ptr<DisplayObject>& target, std::size_t depth) {
  const std::shared_ptr<DisplayObject> previous = owner.focus();
  if (previous == target) {
    return ExecutionResult{};
  }
  owner.set_focus(target);
  ExecutionResult unfocused;
  if (previous != nullptr) {
    unfocused = dispatch_focus(interpreter, previous, "focusOut", target, depth);
  }
  if (target == nullptr) {
    return unfocused;
  }
  ExecutionResult focused = dispatch_focus(interpreter, target, "focusIn", previous, depth);
  return unfocused.ok() ? focused : unfocused;
}

TimerObject::TimerObject(Class* timer_class, double delay, std::int32_t repeat_count)
    : Object(ObjectKind::Object), delay_(delay), repeat_count_(repeat_count) {
  if (timer_class != nullptr) {
    set_instance_class(timer_class);
    if (timer_class->prototype_object != nullptr) {
      set_prototype(timer_class->prototype_object);
    }
  }
  set_dynamic(true);
}

void HostClock::register_timer(const std::shared_ptr<TimerObject>& timer) {
  if (timer == nullptr) {
    return;
  }
  for (const auto& existing : timers_) {
    if (existing.get() == timer.get()) {
      return;
    }
  }
  timers_.push_back(timer);
}

void HostClock::unregister_timer(const TimerObject* timer) {
  timers_.erase(std::remove_if(timers_.begin(), timers_.end(),
                               [timer](const std::shared_ptr<TimerObject>& entry) {
                                 return entry.get() == timer;
                               }),
                timers_.end());
}

void HostClock::advance(Interpreter& interpreter, double dt_ms) {
  if (dt_ms <= 0.0) {
    return;
  }
  time_ms_ += dt_ms;
  const std::vector<std::shared_ptr<TimerObject>> timers = timers_;
  for (const auto& timer : timers) {
    if (timer == nullptr || !timer->running()) {
      continue;
    }
    const double delay = std::max(1.0, timer->delay());
    timer->add_accumulator(dt_ms);
    std::size_t fired = 0;
    while (timer->running() && timer->accumulator() >= delay && fired < 1000) {
      timer->add_accumulator(-delay);
      timer->set_current_count(timer->current_count() + 1);
      ++fired;
      std::shared_ptr<EventObject> event =
          make_event(interpreter.runtime(), "timer", false, false, "TimerEvent");
      if (event != nullptr) {
        dispatch_event(interpreter, std::static_pointer_cast<Object>(timer), event, 0);
      }
      if (timer->repeat_count() != 0 && timer->current_count() >= timer->repeat_count()) {
        timer->set_running(false);
        std::shared_ptr<EventObject> complete =
            make_event(interpreter.runtime(), "timerComplete", false, false, "TimerEvent");
        if (complete != nullptr) {
          dispatch_event(interpreter, std::static_pointer_cast<Object>(timer), complete, 0);
        }
        break;
      }
    }
  }
}

bool read_event_property(Interpreter& interpreter, EventObject& event, const Multiname& multiname,
                         Value& out) {
  if (!multiname.has_fixed_name()) {
    return false;
  }
  const std::string& name = multiname.name;
  if (name == "type") {
    out = Value::string(event.event_type());
    return true;
  }
  if (name == "bubbles") {
    out = Value::boolean(event.bubbles());
    return true;
  }
  if (name == "cancelable") {
    out = Value::boolean(event.cancelable());
    return true;
  }
  if (name == "eventPhase") {
    out = Value::uint32(event.event_phase());
    return true;
  }
  if (name == "target") {
    const auto& target = event.target();
    out = target == nullptr ? Value::null() : Value::object(target);
    return true;
  }
  if (name == "currentTarget") {
    const auto& current = event.current_target();
    out = current == nullptr ? Value::null() : Value::object(current);
    return true;
  }
  (void)interpreter;
  return false;
}

void Interpreter::advance_host_time(double dt_ms) { host_clock_.advance(*this, dt_ms); }

std::shared_ptr<EventObject> make_event(Runtime& runtime, std::string_view type, bool bubbles,
                                        bool cancelable, std::string_view class_name) {
  const std::string rendered = "flash.events::" + std::string{class_name};
  Class* event_class = const_cast<Class*>(runtime.find_class(rendered));
  if (event_class == nullptr) {
    event_class = const_cast<Class*>(runtime.find_class("flash.events::Event"));
  }
  if (event_class == nullptr) {
    return nullptr;
  }
  return std::make_shared<EventObject>(event_class, std::string{type}, bubbles, cancelable);
}

}  // namespace fo4::avm2
