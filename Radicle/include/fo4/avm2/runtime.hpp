#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

#include "fo4/abc/abc.hpp"
#include "fo4/abc/opcodes.hpp"
#include "fo4/avm2/events.hpp"
#include "fo4/avm2/value.hpp"

namespace fo4::avm2 {

class DisplayObject;
class Interpreter;
class MovieClip;
struct ExecutionResult;

enum class RuntimeStatus : std::uint8_t {
  Ok = 0,
  InvalidArgument,
  InvalidMultiname,
  DuplicateClass,
  UnresolvedClass,
  ClassCycle,
  InvalidTrait,
  AlreadyLinked,
  NotLinked,
};

const char* runtime_status_name(RuntimeStatus status) noexcept;

struct RuntimeLoad {
  RuntimeStatus status{RuntimeStatus::Ok};
  std::string message;

  bool ok() const noexcept { return status == RuntimeStatus::Ok; }
};

RuntimeStatus resolve_multiname(const abc::AbcFile& file, std::uint32_t index, Multiname& out);
Value constant_value(const abc::AbcFile& file, abc::AbcValueKind kind, std::uint32_t index);

struct ScriptEntry {
  const abc::AbcFile* file{nullptr};
  std::uint32_t init_method{0};
  std::uint32_t script_index{0};
  std::shared_ptr<Object> global;
};

class Runtime {
 public:
  Runtime();
  ~Runtime();

  Runtime(const Runtime&) = delete;
  Runtime& operator=(const Runtime&) = delete;

  /* A null domain must mean the current domain, so a plain add_file keeps its classes visible from root. */
  RuntimeLoad add_file(const abc::AbcFile& file,
                       std::shared_ptr<ApplicationDomainObject> domain = nullptr);
  /* The runtime must keep the file alive until it is destroyed, since classes and scripts point into it. */
  RuntimeLoad add_file(std::shared_ptr<const abc::AbcFile> file,
                       std::shared_ptr<ApplicationDomainObject> domain = nullptr);
  RuntimeLoad link();
  /* Requires a linked runtime; links the file added at file_index and registers its scripts. */
  RuntimeLoad link_added_file(std::size_t file_index);
  std::size_t file_count() const noexcept { return files_.size(); }
  std::size_t class_count() const noexcept { return classes_.size(); }

  bool linked() const noexcept { return linked_; }
  const std::vector<Class*>& classes() const noexcept { return classes_; }
  const std::vector<ScriptEntry>& scripts() const noexcept { return scripts_; }
  Object* global_object() const noexcept { return global_object_.get(); }
  const std::shared_ptr<Object>& global_object_shared() const noexcept { return global_object_; }
  FontRegistry& fonts() noexcept { return *fonts_; }
  const FontRegistry& fonts() const noexcept { return *fonts_; }
  const std::shared_ptr<FontRegistry>& font_registry() const noexcept { return fonts_; }
  HostBridge& host() noexcept { return host_; }
  const HostBridge& host() const noexcept { return host_; }
  SoundEventQueue& sound_events() noexcept { return sound_events_; }
  /* The host must feed key state through the movie so Keyboard.isDown can answer. */
  void set_key_pressed(std::uint32_t key_code, bool pressed) {
    if (pressed) {
      pressed_keys_.insert(key_code);
    } else {
      pressed_keys_.erase(key_code);
    }
  }
  bool key_pressed(std::uint32_t key_code) const { return pressed_keys_.count(key_code) != 0; }
  const SoundEventQueue& sound_events() const noexcept { return sound_events_; }
  /* Requires a decoded resource; returns the runtime id the host plays by. */
  std::uint32_t register_sound(SoundResource resource);
  const SoundResource* find_sound(std::uint32_t id) const;
  /* Requires nothing; keys count from one per runtime, so the same movie and replay number its Graphics the same way. */
  std::uint64_t next_graphics_key() noexcept { return ++graphics_keys_; }
  /* A loaded movie's independent root clip must be advanced by the host frame driver. */
  void register_movie_clip(const std::shared_ptr<MovieClip>& clip);
  const std::vector<std::shared_ptr<MovieClip>>& movie_clips() const noexcept {
    return movie_clips_;
  }
  void track_frame_listener(const std::shared_ptr<DisplayObject>& object);
  void untrack_frame_listener(const DisplayObject* object);
  const std::vector<std::shared_ptr<DisplayObject>>& frame_listener_objects() const noexcept {
    return frame_listener_objects_;
  }
  void request_render() noexcept { render_requested_ = true; }
  bool take_render_request() noexcept {
    const bool requested = render_requested_;
    render_requested_ = false;
    return requested;
  }

  const Class* find_class(const Multiname& multiname) const;
  const Class* find_class(std::string_view rendered_name) const;
  const Class* class_at(const abc::AbcFile& file, std::uint32_t instance_index) const;

  /* Requires a linked runtime; the root domain is created on first use and owns the builtins. */
  std::shared_ptr<ApplicationDomainObject> current_domain();
  /* Requires a domain of this runtime; a definition loaded into an unrelated domain stays hidden. */
  const Class* find_domain_definition(const ApplicationDomainObject& domain,
                                      std::string_view name) const;

  /* Requires a callable object; addCallback stores it so the host can invoke it by name. */
  void set_external_callback(std::string name, std::shared_ptr<Object> function) {
    external_callbacks_[std::move(name)] = std::move(function);
  }
  std::shared_ptr<Object> external_callback(std::string_view name) const {
    const auto found = external_callbacks_.find(std::string{name});
    return found == external_callbacks_.end() ? std::shared_ptr<Object>{} : found->second;
  }

  /* A linked runtime must create and register an external class on first unresolved use. */
  Class* resolve_or_create_global_class(const Multiname& multiname);

  /* Requires a linked runtime; gives a function object the Function builtin class so its methods
     resolve. A function created after link must call this explicitly. */
  void bind_function_class(FunctionObject& function);

  void track_function(const std::shared_ptr<FunctionObject>& function);

  using SymbolClipFactory = std::function<std::shared_ptr<DisplayObject>(
      Interpreter&, Class&, std::size_t, ExecutionResult&)>;
  void register_symbol_clip_factory(std::string class_name, SymbolClipFactory factory) {
    symbol_clip_factories_[std::move(class_name)] = std::move(factory);
  }
  const SymbolClipFactory* find_symbol_clip_factory(std::string_view class_name) const {
    const auto found = symbol_clip_factories_.find(std::string{class_name});
    return found == symbol_clip_factories_.end() ? nullptr : &found->second;
  }

  /* A linked runtime must create and cache the concrete Vector.<T> class on first use. */
  Class* resolve_vector_class(Class* element);

 private:
  struct FileState {
    const abc::AbcFile* file{nullptr};
    bool scripts_registered{false};
    std::shared_ptr<ApplicationDomainObject> domain;
    std::shared_ptr<const abc::AbcFile> owned;
  };

  Class* ensure_external_class(const Multiname& multiname);
  Class* add_builtin_class(std::string name, std::string package, Class* super);
  RuntimeStatus build_class_shells();
  RuntimeStatus build_shells_for_file(const abc::AbcFile& file,
                                      const std::shared_ptr<ApplicationDomainObject>& domain);
  RuntimeStatus resolve_hierarchy();
  RuntimeStatus build_traits();
  RuntimeStatus install_builtins();
  RuntimeStatus install_system_builtins();
  RuntimeStatus install_bytearray_builtins();
  RuntimeStatus install_xml_builtins();
  RuntimeStatus build_script_globals();
  void apply_class_slots();
  void build_prototypes();
  Class* class_for_instance(const abc::AbcFile& file, std::uint32_t instance_index) const;
  std::shared_ptr<FunctionObject> function_for_method(const abc::AbcFile& file,
                                                      std::uint32_t method_index,
                                                      std::string name);
  void register_class_global(Class& klass);

  std::vector<FileState> files_;
  std::vector<std::unique_ptr<Class>> owned_classes_;
  std::vector<Class*> classes_;
  std::unordered_map<std::string, Class*> class_by_key_;
  std::unordered_map<std::string, Class*> class_by_local_name_;
  std::unordered_map<std::string, Class*> class_by_instance_;
  std::unordered_map<const Class*, Class*> vector_classes_;
  std::vector<ScriptEntry> scripts_;
  std::vector<std::shared_ptr<FunctionObject>> script_functions_;
  std::vector<std::weak_ptr<FunctionObject>> tracked_functions_;
  std::size_t tracked_functions_compact_at_{1024};
  std::shared_ptr<Object> global_object_;
  std::shared_ptr<FontRegistry> fonts_{std::make_shared<FontRegistry>()};
  HostBridge host_;
  SoundEventQueue sound_events_;
  std::set<std::uint32_t> pressed_keys_;
  std::map<std::uint32_t, SoundResource> sound_table_;
  std::uint32_t next_sound_id_{1};
  std::uint64_t graphics_keys_{0};
  std::vector<std::shared_ptr<MovieClip>> movie_clips_;
  std::vector<std::shared_ptr<DisplayObject>> frame_listener_objects_;
  bool render_requested_{false};
  std::shared_ptr<ApplicationDomainObject> current_domain_;
  std::map<std::string, std::shared_ptr<Object>> external_callbacks_;
  std::unordered_map<std::string, SymbolClipFactory> symbol_clip_factories_;
  bool linked_{false};
  bool failed_{false};
};

}  // namespace fo4::avm2

namespace fo4::avm2 {

enum class InterpreterStatus : std::uint8_t {
  Ok = 0,
  NotImplemented,
  NotLinked,
  InvalidArgument,
  StackUnderflow,
  StackOverflow,
  LocalOutOfRange,
  ScopeUnderflow,
  NullReference,
  NoSuchProperty,
  CannotCall,
  CannotConstruct,
  TypeError,
  UncaughtException,
  InstructionBudget,
  CallDepthExceeded,
  InstructionIndexOutOfRange,
  MethodIndexOutOfRange,
  ClassIndexOutOfRange,
  ScopeDepthExceeded,
  ResourceLimit,
};

const char* interpreter_status_name(InterpreterStatus status) noexcept;

struct InterpreterLimits {
  std::size_t max_instructions{1000000};
  std::size_t max_call_depth{128};
  std::size_t max_stack{65536};
  /* A probe may refuse an unbound builtin instead of stopping; the default must refuse. */
  bool lenient_builtins{false};
};

/* Invariant: a failing result names the opcode and offset that refused when one was executing. */
struct ExecutionResult {
  InterpreterStatus status{InterpreterStatus::Ok};
  Value value;
  std::string message;
  std::size_t instructions{0};
  std::size_t frames{0};
  std::uint8_t opcode{0};
  std::uint32_t offset{0};

  bool ok() const noexcept { return status == InterpreterStatus::Ok; }
};

/* Invariant: first_message is the text of the first counted failure. */
struct HandlerFailures {
  std::size_t count{0};
  std::string first_message;
};

/* The interpreter must stay single threaded and clock free, so equal inputs give equal results. */
class Interpreter {
 public:
  explicit Interpreter(Runtime& runtime, InterpreterLimits limits = {});

  Interpreter(const Interpreter&) = delete;
  Interpreter& operator=(const Interpreter&) = delete;

  /* Requires a linked runtime; runs one script initializer from Runtime::scripts by index. */
  ExecutionResult run_script(std::size_t script_index);

  /* Requires a linked runtime and a function with a body. */
  ExecutionResult run_function(const FunctionObject& function, Value this_value,
                               std::vector<Value> arguments);

  const InterpreterLimits& limits() const noexcept { return limits_; }

  Runtime& runtime() noexcept { return runtime_; }
  const Runtime& runtime() const noexcept { return runtime_; }

  /* Builtin natives must share this surface; depth is the caller's call depth. */
  ExecutionResult call_function(const FunctionObject& function, Value this_value,
                                std::vector<Value> arguments, std::size_t depth);
  /* Requires a linked runtime; runs the class initializer once before any instance is built. */
  ExecutionResult prepare_class(Class& klass, std::size_t depth);
  ExecutionResult read_property(Object& object, const Multiname& multiname, std::size_t depth);
  ExecutionResult write_property(Object& object, const Multiname& multiname, const Value& value,
                                 std::size_t depth);
  std::shared_ptr<Object> make_instance(Class& klass);
  std::shared_ptr<ArrayObject> make_array(std::vector<Value> elements);
  /* Requires a resolvable class type; coerces through the class's declared type name. */
  ExecutionResult coerce_to_class(const Class& target, Value& value, std::string& message);
  Value box(const Value& value);
  static Value unbox(const Value& value);
  Value global_this();
  /* Requires a linked runtime; a plain object gets the Object builtin class so its methods resolve. */
  void prepare_plain_object(Object& object);
  /* The random source must depend only on this interpreter's seed. */
  double next_random();
  /* Host time must only advance through these; getTimer and timers read it. */
  HostClock& host_clock() noexcept { return host_clock_; }
  double host_time_ms() const noexcept { return host_clock_.time_ms(); }
  void advance_host_time(double dt_ms);
  ExecutionResult call_native_id(std::uint32_t native_id, const Value& self,
                                 const std::vector<Value>& arguments, std::size_t depth,
                                 std::string_view native_name = {});
  ExecutionResult throw_error(std::string_view error_name, std::string message) const;
  /* Requires the result of one handler call; a success is ignored. */
  void record_handler_failure(const ExecutionResult& result);
  const HandlerFailures& handler_failures() const noexcept { return handler_failures_; }

 private:
  struct Enumeration {
    std::weak_ptr<Object> owner;
    std::vector<Key> keys;
    std::unordered_set<Key, KeyHash> listed;
    std::unordered_set<Key, KeyHash> slots;
    std::size_t dense{0};
  };

  struct Frame {
    const abc::AbcFile* file{nullptr};
    const abc::AbcMethodBody* body{nullptr};
    std::uint32_t method_index{0};
    std::vector<abc::AbcInstruction> instructions;
    std::vector<std::uint32_t> instruction_offsets;
    std::vector<Value> locals;
    std::vector<Value> stack;
    std::vector<std::shared_ptr<Object>> scopes;
    const std::vector<std::shared_ptr<Object>>* outer_scope{nullptr};
    Value this_value;
    Class* owner_class{nullptr};
    std::size_t entry_scope_count{0};
    std::size_t ip{0};
    std::map<const Object*, Enumeration> iterator_keys;
    std::size_t iterator_prune_size{16};
    Multiname runtime_name;
    std::string default_xml_namespace;
  };

  ExecutionResult execute_frame(Frame& frame, std::size_t depth);
  std::optional<ExecutionResult> dispatch_value_op(Frame& frame, const abc::AbcInstruction& instruction,
                                                   std::size_t depth);
  std::optional<ExecutionResult> dispatch_object_op(Frame& frame, const abc::AbcInstruction& instruction,
                                                    std::size_t depth);
  ExecutionResult call_indexed(Frame& frame, const abc::AbcInstruction& instruction,
                               std::size_t depth);
  ExecutionResult outer_scope_value(const Frame& frame, std::uint32_t index) const;
  ExecutionResult invoke(const FunctionObject& function, Value this_value,
                         std::vector<Value> arguments,
                         const std::vector<std::shared_ptr<Object>>& scopes,
                         std::size_t depth);
  ExecutionResult fail(InterpreterStatus status, std::string message) const;
  bool try_catch_exception(Frame& frame, std::uint32_t throw_offset, const Value& value);
  void initialize_native_super(Object& instance, const Class& super,
                               const std::vector<Value>& arguments);

  const Multiname* resolve_multiname(const abc::AbcFile& file, std::uint32_t index);
  const Class* class_at(const abc::AbcFile& file, std::uint32_t instance_index);

  InterpreterStatus push(Frame& frame, Value value, std::string& message);
  InterpreterStatus pop(Frame& frame, Value& value, std::string& message);
  InterpreterStatus pop_arguments(Frame& frame, std::size_t count, std::vector<Value>& out,
                                  std::string& message);
  InterpreterStatus resolve_runtime_multiname(Frame& frame, std::size_t above,
                                              const Multiname*& multiname, std::string& message) {
    if (multiname->has_fixed_name() && multiname->has_fixed_namespace()) {
      return InterpreterStatus::Ok;
    }
    return pop_runtime_operands(frame, above, multiname, message);
  }
  InterpreterStatus pop_runtime_operands(Frame& frame, std::size_t above,
                                         const Multiname*& multiname, std::string& message);
  InterpreterStatus jump_to_offset(Frame& frame, std::int32_t offset, std::string& message);
  std::uint32_t instruction_index_at(const Frame& frame, std::int32_t offset) const;

  ExecutionResult get_property(Frame& frame, const std::shared_ptr<Object>& owner,
                               const Multiname& multiname, std::size_t depth);
  ExecutionResult set_property(Frame& frame, const std::shared_ptr<Object>& owner,
                               const Multiname& multiname, const Value& value, bool define,
                               std::size_t depth);
  InterpreterStatus find_scope_binding(Frame& frame, const Multiname& multiname,
                                       bool create_on_global, std::shared_ptr<Object>& owner,
                                       bool& found, std::string& message);
  ExecutionResult call_property(Frame& frame, const std::shared_ptr<Object>& owner,
                                const Multiname& multiname, const std::vector<Value>& arguments,
                                std::size_t depth);
  ExecutionResult construct(Frame& frame, const ClassObject& class_object,
                            const std::vector<Value>& arguments, std::size_t depth);
  ExecutionResult call_class(const ClassObject& class_object, const std::vector<Value>& arguments,
                             std::size_t depth);
  ExecutionResult ensure_class_initialized(Class& klass, std::size_t depth);
  ExecutionResult initialize_class_value(const Value& value, std::size_t depth);
  bool is_instance_of(const Value& value, const Value& type) const;
  std::uint32_t next_enumeration_cursor(Frame& frame, Object& object, std::uint32_t cursor);
  InterpreterStatus coerce_value(const Multiname& multiname, Value& value,
                                 std::string& message);
  InterpreterStatus coerce_parameter(const abc::AbcFile& file, std::uint32_t type_index,
                                     Value& value, std::string& message);
  InterpreterStatus bind_arguments(Frame& frame, const abc::AbcMethodInfo& info,
                                   const std::string& name, std::vector<Value>& arguments,
                                   std::string& message);
  InterpreterStatus array_property(Object& object, const Multiname& multiname, bool write,
                                   Value& value, bool& handled, std::string& message);
  InterpreterStatus domain_memory_load(std::uint8_t opcode, const Value& address, Value& value,
                                       std::string& message);
  InterpreterStatus domain_memory_store(std::uint8_t opcode, const Value& address,
                                        const Value& value, std::string& message);

  Runtime& runtime_;
  InterpreterLimits limits_;
  std::size_t instructions_{0};
  std::size_t frames_{0};
  std::uint64_t random_state_{0x9E3779B97F4A7C15ULL};
  HostClock host_clock_;
  HandlerFailures handler_failures_;
  std::uint8_t current_opcode_{0};
  std::uint32_t current_offset_{0};
  std::map<std::pair<const abc::AbcFile*, std::uint32_t>, Multiname> multinames_;
};

}  // namespace fo4::avm2
