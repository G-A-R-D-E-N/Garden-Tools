#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "fo4/avm2/value.hpp"

namespace fo4::avm2 {

inline constexpr std::size_t kMaxByteArraySize = std::size_t{1} << 28;

class ByteArrayObject : public Object {
 public:
  explicit ByteArrayObject(Class* byte_array_class);

  std::size_t length() const noexcept { return bytes_.size(); }
  void resize(std::size_t count) { bytes_.resize(count); }

  std::uint8_t byte_at(std::size_t index) const noexcept {
    return index < bytes_.size() ? bytes_[index] : std::uint8_t{0};
  }
  void set_byte_at(std::size_t index, std::uint8_t value) {
    if (index >= kMaxByteArraySize) {
      return;
    }
    if (index >= bytes_.size()) {
      bytes_.resize(index + 1);
    }
    bytes_[index] = value;
  }

  std::size_t position() const noexcept { return position_; }
  void set_position(std::size_t offset) noexcept { position_ = offset; }

  bool little_endian() const noexcept { return little_endian_; }
  void set_little_endian(bool enabled) noexcept { little_endian_ = enabled; }

 private:
  std::vector<std::uint8_t> bytes_;
  std::size_t position_{0};
  bool little_endian_{false};
};

}  // namespace fo4::avm2

namespace fo4::avm2 {

class ByteArrayObject;

/* A domain must keep its parent alive, since definitions visible from the parent stay resolvable. */
class ApplicationDomainObject : public Object {
 public:
  ApplicationDomainObject(Class* domain_class, std::shared_ptr<ApplicationDomainObject> parent);

  const std::shared_ptr<ApplicationDomainObject>& parent() const noexcept { return parent_; }

  /* A domain must keep its own class table, so sibling movies never see each other's classes. */
  const Class* find_local_definition(const std::string& name) const {
    const auto found = local_definitions_.find(name);
    return found == local_definitions_.end() ? nullptr : found->second;
  }
  void define_local_definition(const std::string& name, const Class* defined) {
    local_definitions_.emplace(name, defined);
  }

  const std::shared_ptr<ByteArrayObject>& domain_memory() const noexcept { return domain_memory_; }
  void set_domain_memory(std::shared_ptr<ByteArrayObject> memory) noexcept {
    domain_memory_ = std::move(memory);
  }

 private:
  std::shared_ptr<ApplicationDomainObject> parent_;
  std::map<std::string, const Class*> local_definitions_;
  std::shared_ptr<ByteArrayObject> domain_memory_;
};

}  // namespace fo4::avm2

namespace fo4::avm2 {

class DisplayObject;
class Interpreter;
class Runtime;
struct ExecutionResult;

class EventObject : public Object {
 public:
  EventObject(Class* event_class, std::string type, bool bubbles, bool cancelable);

  const std::string& event_type() const noexcept { return type_; }
  bool bubbles() const noexcept { return bubbles_; }
  bool cancelable() const noexcept { return cancelable_; }
  bool default_prevented() const noexcept { return default_prevented_; }
  bool propagation_stopped() const noexcept { return propagation_stopped_; }
  bool immediate_stopped() const noexcept { return immediate_stopped_; }
  const std::shared_ptr<Object>& target() const noexcept { return target_; }
  const std::shared_ptr<Object>& current_target() const noexcept { return current_target_; }
  std::uint8_t event_phase() const noexcept { return event_phase_; }

  void prevent_default() noexcept { default_prevented_ = true; }
  void stop_propagation() noexcept { propagation_stopped_ = true; }
  void stop_immediate() noexcept {
    immediate_stopped_ = true;
    propagation_stopped_ = true;
  }
  void set_target(const std::shared_ptr<Object>& target) { target_ = target; }
  void set_current_target(const std::shared_ptr<Object>& current) { current_target_ = current; }
  void set_event_phase(std::uint8_t phase) noexcept { event_phase_ = phase; }
  void initialize(std::string type, bool bubbles, bool cancelable) {
    type_ = std::move(type);
    bubbles_ = bubbles;
    cancelable_ = cancelable;
  }

 private:
  std::string type_;
  bool bubbles_{false};
  bool cancelable_{false};
  bool default_prevented_{false};
  bool propagation_stopped_{false};
  bool immediate_stopped_{false};
  std::shared_ptr<Object> target_;
  std::shared_ptr<Object> current_target_;
  std::uint8_t event_phase_{0};
};

/* Requires a linked runtime; dispatches through the display ancestor chain in capture, target and
   bubble order. The event object must outlive the call. */
ExecutionResult dispatch_event(Interpreter& interpreter, const std::shared_ptr<Object>& target,
                               const std::shared_ptr<EventObject>& event, std::size_t depth);
ExecutionResult dispatch_event(Interpreter& interpreter, const std::shared_ptr<Object>& target,
                               std::string type, bool bubbles, std::size_t depth);

/* Call after the child is attached; its subtree gets addedToStage when it is on a stage. */
ExecutionResult dispatch_added(Interpreter& interpreter,
                               const std::shared_ptr<DisplayObject>& child, std::size_t depth);
/* Call before the child is detached, so listeners still see its parent and stage. */
ExecutionResult dispatch_removed(Interpreter& interpreter,
                                 const std::shared_ptr<DisplayObject>& child, std::size_t depth);

/* Requires the listener to be a Function value; the signature is the AS3 one. */
bool add_event_listener(Object& target, std::string_view type, const Value& listener,
                        bool use_capture, std::int32_t priority);
bool remove_event_listener(Object& target, std::string_view type, const Value& listener,
                           bool use_capture);
bool has_event_listener(const Object& target, std::string_view type);

/* Requires a target; true when it or a display ancestor listens for the type. */
bool will_trigger(const std::shared_ptr<Object>& target, std::string_view type);

/* Requires a linked runtime. */
void sync_frame_listener(Runtime& runtime, const std::shared_ptr<Object>& target);

/* Requires a linked runtime; moves focus and dispatches focusOut then focusIn, bubbling. */
ExecutionResult set_display_focus(Interpreter& interpreter, DisplayObject& owner,
                                  const std::shared_ptr<DisplayObject>& target, std::size_t depth);

/* Requires a constructed Timer; the host clock drives it and never the wall clock. */
class TimerObject : public Object {
 public:
  TimerObject(Class* timer_class, double delay, std::int32_t repeat_count);

  double delay() const noexcept { return delay_; }
  void set_delay(double delay) noexcept { delay_ = delay; }
  std::int32_t repeat_count() const noexcept { return repeat_count_; }
  void set_repeat_count(std::int32_t count) noexcept { repeat_count_ = count; }
  std::int32_t current_count() const noexcept { return current_count_; }
  bool running() const noexcept { return running_; }
  void set_running(bool running) noexcept { running_ = running; }
  void set_current_count(std::int32_t count) noexcept { current_count_ = count; }
  double accumulator() const noexcept { return accumulator_; }
  void add_accumulator(double value) noexcept { accumulator_ += value; }
  void reset_accumulator() noexcept { accumulator_ = 0.0; }

 private:
  double delay_{0.0};
  std::int32_t repeat_count_{0};
  std::int32_t current_count_{0};
  bool running_{false};
  double accumulator_{0.0};
};

class HostClock {
 public:
  double time_ms() const noexcept { return time_ms_; }
  void advance(Interpreter& interpreter, double dt_ms);
  void register_timer(const std::shared_ptr<TimerObject>& timer);
  void unregister_timer(const TimerObject* timer);

 private:
  double time_ms_{0.0};
  std::vector<std::shared_ptr<TimerObject>> timers_;
};

/* Requires a linked runtime; resolves the flash.events class for a dispatch. */
std::shared_ptr<EventObject> make_event(Runtime& runtime, std::string_view type, bool bubbles,
                                        bool cancelable, std::string_view class_name = "Event");

/* Requires an EventObject; answers the AS3 Event property surface. */
bool read_event_property(Interpreter& interpreter, EventObject& event, const Multiname& multiname,
                         Value& out);

}  // namespace fo4::avm2

namespace fo4::avm2 {

struct FontGlyph {
  std::uint16_t glyph_id{0};
  std::uint32_t code{0};
  /* Invariant: advance is an em fraction, so advance * font size is the pixel advance. */
  double advance{0.5};
};

struct FontResource {
  std::uint16_t character_id{0};
  std::string name;
  std::uint32_t units_per_em{1024};
  bool has_layout{false};
  /* Invariant: owner is the movie key the font was registered under; 0 is the runtime-level key. */
  std::uint64_t owner{0};
  /* Invariant: an imported font must only lend advances under export_name, never its id or glyph indices. */
  bool imported{false};
  std::string export_name;
  std::vector<FontGlyph> glyphs;

  /* Requires glyphs in glyph order; returns the index of the glyph for a code or npos. */
  std::size_t glyph_index_for_code(std::uint32_t code) const;
};

class FontRegistry {
 public:
  void add(FontResource font);
  /* Requires a nonzero movie owner key; the remaining fonts keep their registration order. */
  void remove_owner(std::uint64_t owner);
  /* Requires the owner key of the movie that holds the text; find never crosses owners, and owner 0 (script-made text) matches any owner in find_by_name and first_with_layout. */
  const FontResource* find(std::uint64_t owner, std::uint16_t character_id) const;
  const FontResource* find_by_name(std::uint64_t owner, std::string_view name) const;
  const FontResource* first_with_layout(std::uint64_t owner) const;
  std::size_t size() const noexcept { return fonts_.size(); }
  const std::vector<FontResource>& fonts() const noexcept { return fonts_; }

 private:
  std::vector<FontResource> fonts_;
};

}  // namespace fo4::avm2

namespace fo4::avm2 {

using HostFunction = std::function<std::optional<std::string>(std::vector<std::string> arguments)>;

struct HostValueCallResult {
  std::optional<std::string> result_json;
  std::optional<std::string> mutated_args_json;
};

using HostValueCallFunction = std::function<std::optional<HostValueCallResult>(
    std::string_view method, std::string_view args_json)>;

/* A host must supply callbacks at open time; a missing hook must report unavailable. */
struct HostCallbacks {
  /* A sibling SWF or XML load must resolve through this; a miss returns nullopt. */
  std::function<std::optional<std::vector<std::uint8_t>>(std::string_view path)> resolve_asset;
  /* SharedObject bytes must come from host storage; a miss returns nullopt. */
  std::function<std::optional<std::vector<std::uint8_t>>(std::string_view name)> read_storage;
  /* A SharedObject flush must write through this and report success. */
  std::function<bool(std::string_view name, std::vector<std::uint8_t> bytes)> write_storage;
  /* ExternalInterface and the Scaleform bridge must be forwarded here; nullopt means no answer. */
  std::function<std::optional<std::string>(std::string_view method,
                                           std::vector<std::string> arguments)>
      host_call;
  HostValueCallFunction host_call_json;
};

struct HostStats {
  std::size_t asset_requests{0};
  std::size_t asset_misses{0};
  std::size_t storage_reads{0};
  std::size_t storage_writes{0};
  std::size_t host_calls{0};
  std::size_t host_call_misses{0};
};

/* A bridge must stay usable with no callbacks, so a bare runtime must report every request. */
class HostBridge {
 public:
  HostBridge() = default;
  explicit HostBridge(HostCallbacks callbacks) : callbacks_(std::move(callbacks)) {}

  void set_callbacks(HostCallbacks callbacks) { callbacks_ = std::move(callbacks); }
  const HostCallbacks& callbacks() const noexcept { return callbacks_; }
  const HostStats& stats() const noexcept { return stats_; }
  HostStats& stats() noexcept { return stats_; }

  /* A named host function must answer its method before the unnamed host_call hook is tried. */
  void install_function(std::string method, HostFunction function) {
    functions_[std::move(method)] = std::move(function);
  }
  void set_host_call_json(HostValueCallFunction callback) {
    callbacks_.host_call_json = std::move(callback);
  }
  bool has_host_call_json() const noexcept { return callbacks_.host_call_json != nullptr; }
  bool available() const noexcept {
    return callbacks_.host_call != nullptr || callbacks_.host_call_json != nullptr ||
           !functions_.empty();
  }

  std::optional<std::vector<std::uint8_t>> resolve_asset(std::string_view path);
  std::optional<std::string> call_host(std::string_view method,
                                       std::vector<std::string> arguments);
  std::optional<HostValueCallResult> call_host_json(std::string_view method,
                                                    std::string_view args_json);
  std::optional<std::vector<std::uint8_t>> read_storage(std::string_view name);
  bool write_storage(std::string_view name, std::vector<std::uint8_t> bytes);

 private:
  HostCallbacks callbacks_{};
  HostStats stats_{};
  std::map<std::string, HostFunction> functions_;
};

inline std::optional<std::vector<std::uint8_t>> HostBridge::resolve_asset(std::string_view path) {
  ++stats_.asset_requests;
  if (!callbacks_.resolve_asset) {
    ++stats_.asset_misses;
    return std::nullopt;
  }
  std::optional<std::vector<std::uint8_t>> result = callbacks_.resolve_asset(path);
  if (!result.has_value()) {
    ++stats_.asset_misses;
  }
  return result;
}

inline std::optional<std::string> HostBridge::call_host(std::string_view method,
                                                       std::vector<std::string> arguments) {
  ++stats_.host_calls;
  std::optional<std::string> result;
  const auto named = functions_.find(std::string{method});
  if (named != functions_.end()) {
    result = named->second(std::move(arguments));
  } else if (callbacks_.host_call) {
    result = callbacks_.host_call(method, std::move(arguments));
  }
  if (!result.has_value()) {
    ++stats_.host_call_misses;
  }
  return result;
}

inline std::optional<HostValueCallResult> HostBridge::call_host_json(std::string_view method,
                                                                     std::string_view args_json) {
  if (!callbacks_.host_call_json) {
    return std::nullopt;
  }
  ++stats_.host_calls;
  std::optional<HostValueCallResult> result = callbacks_.host_call_json(method, args_json);
  if (!result.has_value()) {
    ++stats_.host_call_misses;
  }
  return result;
}

inline std::optional<std::vector<std::uint8_t>> HostBridge::read_storage(std::string_view name) {
  ++stats_.storage_reads;
  if (!callbacks_.read_storage) {
    return std::nullopt;
  }
  return callbacks_.read_storage(name);
}

inline bool HostBridge::write_storage(std::string_view name, std::vector<std::uint8_t> bytes) {
  ++stats_.storage_writes;
  if (!callbacks_.write_storage) {
    return false;
  }
  return callbacks_.write_storage(name, std::move(bytes));
}

}  // namespace fo4::avm2

namespace fo4::avm2 {

struct SnapshotSoundEvent {
  enum class Kind : std::uint8_t { Play = 0, Stop, Volume };

  Kind kind{Kind::Play};
  std::uint16_t sound_id{0};
  double volume{1.0};
  std::uint32_t loops{0};

  bool operator==(const SnapshotSoundEvent&) const = default;
};

/* A decoded DefineSound body must carry what the host needs to play it. */
struct SoundResource {
  std::uint16_t source_id{0};
  std::uint8_t format{0};
  std::uint8_t rate{0};
  bool sample_16bit{false};
  bool stereo{false};
  std::uint32_t sample_count{0};
  std::vector<std::uint8_t> payload;

  bool operator==(const SoundResource&) const = default;
};

/* The sound queue must be drained by exactly one snapshot, so a host never plays an event twice. */
class SoundEventQueue {
 public:
  void push(SnapshotSoundEvent event) { events_.push_back(std::move(event)); }
  void append_to(std::vector<SnapshotSoundEvent>& snapshot);
  void clear() noexcept { events_.clear(); }
  const std::vector<SnapshotSoundEvent>& events() const noexcept { return events_; }
  bool empty() const noexcept { return events_.empty(); }

 private:
  std::vector<SnapshotSoundEvent> events_;
};

}  // namespace fo4::avm2

namespace fo4::avm2 {

inline constexpr std::size_t kMaxXmlDepth = 64;
inline constexpr std::size_t kMaxXmlBytes = std::size_t{16} * 1024 * 1024;
inline constexpr std::size_t kMaxXmlNodes = std::size_t{1} << 18;

struct XmlNode {
  enum class Kind : std::uint8_t {
    Element = 0,
    Text,
    Attribute,
  };

  Kind kind{Kind::Element};
  std::string name;
  std::string text;
  std::vector<std::shared_ptr<XmlNode>> attributes;
  std::vector<std::shared_ptr<XmlNode>> children;
  /* Invariant: all nodes of one document share this counter of its nodes. */
  std::shared_ptr<std::size_t> document_nodes;
  /* Invariant: depth is never below the nesting level (root 0); detached nodes keep their depth. */
  std::size_t depth{0};
};

class XmlObject : public Object {
 public:
  XmlObject(Class* klass, std::vector<std::shared_ptr<XmlNode>> nodes, bool list);

  const std::vector<std::shared_ptr<XmlNode>>& nodes() const noexcept { return nodes_; }
  bool is_list() const noexcept { return list_; }

 private:
  std::vector<std::shared_ptr<XmlNode>> nodes_;
  bool list_{false};
};

bool parse_xml(std::string_view text, bool fragment, std::vector<std::shared_ptr<XmlNode>>& out,
               std::string& message);
bool is_xml_name(std::string_view name);
std::shared_ptr<XmlNode> copy_xml_node(const XmlNode& node,
                                       const std::shared_ptr<std::size_t>& document_nodes);
std::string xml_markup(const XmlNode& node);
std::string xml_text(const XmlNode& node);
std::string xml_default_string(const XmlObject& object);

}  // namespace fo4::avm2

namespace fo4::avm2 {

/* A decoded body must carry interleaved signed 16-bit samples so the host can feed an audio device. */
struct DecodedSound {
  std::uint32_t sample_rate{44100};
  std::uint16_t channels{1};
  std::vector<std::int16_t> samples;
};

/* Requires a DefineSound body; an unsupported codec must refuse instead of guessing. */
bool decode_sound(const SoundResource& resource, DecodedSound& out);

}  // namespace fo4::avm2
