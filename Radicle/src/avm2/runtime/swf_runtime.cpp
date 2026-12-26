#include <fo4/avm2/swf_runtime.hpp>

#include <fo4/avm2/display.hpp>
#include <fo4/avm2/events.hpp>
#include <fo4/avm2/hit_test.hpp>
#include <fo4/avm2/runtime.hpp>

#include "../native_internal.hpp"

#include <algorithm>
#include <atomic>
#include <cmath>
#include <map>
#include <numbers>
#include <set>
#include <span>
#include <unordered_set>
#include "runtime_internal.hpp"
namespace fo4::avm2 {

namespace {

thread_local std::string g_create_error;

std::uint64_t next_font_owner() {
  static std::atomic<std::uint64_t> last{0};
  return ++last;
}

void set_event_value(EventObject& event, const char* name, Value value) {
  Property& property = event.define_own_property(primary_key(builtin_name(name)));
  property.kind = PropertyKind::Value;
  property.value = std::move(value);
}

std::shared_ptr<DisplayObject> pointer_target(const std::shared_ptr<MovieClip>& root, double x,
                                              double y) {
  std::shared_ptr<DisplayObject> target = mouse_target_at(root, x, y);
  if (target != nullptr) {
    return target;
  }
  return root;
}

std::shared_ptr<EventObject> pointer_event(Interpreter& interpreter, const char* type,
                                           const DisplayObject& target, double x, double y) {
  const bool bubbles = std::string_view{type} != "rollOver" && std::string_view{type} != "rollOut";
  std::shared_ptr<EventObject> event =
      make_event(interpreter.runtime(), type, bubbles, false, "MouseEvent");
  if (event == nullptr) {
    return event;
  }
  double local_x = 0.0;
  double local_y = 0.0;
  stage_to_local(target, x, y, local_x, local_y);
  set_event_value(*event, "stageX", Value::number(x));
  set_event_value(*event, "stageY", Value::number(y));
  set_event_value(*event, "localX", Value::number(local_x));
  set_event_value(*event, "localY", Value::number(local_y));
  return event;
}

std::vector<std::shared_ptr<DisplayObject>> display_chain(
    const std::shared_ptr<DisplayObject>& node) {
  std::vector<std::shared_ptr<DisplayObject>> chain;
  for (DisplayObject* current = node.get(); current != nullptr; current = current->parent()) {
    chain.push_back(std::static_pointer_cast<DisplayObject>(current->shared_from_this()));
  }
  return chain;
}

void collect_frame_targets(const std::shared_ptr<DisplayObjectContainer>& container,
                           std::vector<std::shared_ptr<DisplayObject>>& out) {
  out.push_back(container);
  for (const auto& child : container->children()) {
    if (auto nested = std::dynamic_pointer_cast<DisplayObjectContainer>(child)) {
      collect_frame_targets(nested, out);
    } else {
      out.push_back(child);
    }
  }
}

FrameSnapshot stage_snapshot(const DisplayObject* root, const DisplayObjectContainer* stage) {
  FrameSnapshot snapshot = root == nullptr ? FrameSnapshot{} : build_frame_snapshot(*root);
  if (stage == nullptr) {
    return snapshot;
  }
  const auto& children = stage->children();
  for (std::size_t index = 0; index < children.size(); ++index) {
    if (children[index] == nullptr || children[index].get() == root) {
      continue;
    }
    FrameSnapshot content = build_frame_snapshot(*children[index]);
    for (SnapshotEntry& entry : content.entries) {
      entry.path = "/stage/" + std::to_string(index) + entry.path;
      snapshot.entries.push_back(std::move(entry));
    }
  }
  return snapshot;
}

void broadcast_frame_event(Interpreter& interpreter,
                           const std::shared_ptr<DisplayObjectContainer>& stage, const char* type) {
  if (stage == nullptr) {
    return;
  }
  std::vector<std::shared_ptr<DisplayObject>> targets;
  collect_frame_targets(stage, targets);
  Runtime& runtime = interpreter.runtime();
  const std::vector<std::shared_ptr<DisplayObject>> tracked = runtime.frame_listener_objects();
  for (const auto& object : tracked) {
    sync_frame_listener(runtime, object);
  }
  std::unordered_set<const DisplayObject*> seen;
  for (const auto& target : targets) {
    seen.insert(target.get());
  }
  for (const auto& object : runtime.frame_listener_objects()) {
    if (object->stage() == nullptr && seen.insert(object.get()).second) {
      targets.push_back(object);
    }
  }
  for (const auto& target : targets) {
    if (will_trigger(target, type)) {
      dispatch_event(interpreter, target, type, false, 0);
    }
  }
}

void dispatch_pointer(Interpreter& interpreter, const char* type,
                      const std::shared_ptr<DisplayObject>& node,
                      const std::shared_ptr<DisplayObject>& related, double x, double y) {
  std::shared_ptr<EventObject> event = pointer_event(interpreter, type, *node, x, y);
  if (event != nullptr) {
    set_event_value(*event, "relatedObject",
                    related == nullptr ? Value::null() : Value::object(related));
    dispatch_event(interpreter, node, event, 0);
  }
}

bool contains_node(const std::vector<std::shared_ptr<DisplayObject>>& nodes,
                   const std::shared_ptr<DisplayObject>& node) {
  return std::find(nodes.begin(), nodes.end(), node) != nodes.end();
}

void update_roll(Interpreter& interpreter, std::vector<std::weak_ptr<DisplayObject>>& rolled,
                 const std::shared_ptr<DisplayObject>& target, double x, double y) {
  std::shared_ptr<DisplayObject> previous;
  if (!rolled.empty()) {
    previous = rolled.front().lock();
  }
  std::vector<std::shared_ptr<DisplayObject>> before;
  for (const auto& weak : rolled) {
    if (std::shared_ptr<DisplayObject> node = weak.lock()) {
      before.push_back(node);
    }
  }
  const std::vector<std::shared_ptr<DisplayObject>> after = display_chain(target);
  rolled.assign(after.begin(), after.end());
  if (previous != nullptr && previous != target) {
    dispatch_pointer(interpreter, "mouseOut", previous, target, x, y);
  }
  for (const auto& node : before) {
    if (!contains_node(after, node)) {
      dispatch_pointer(interpreter, "rollOut", node, target, x, y);
    }
  }
  if (previous != target) {
    dispatch_pointer(interpreter, "mouseOver", target, previous, x, y);
  }
  for (auto node = after.rbegin(); node != after.rend(); ++node) {
    if (!contains_node(before, *node)) {
      dispatch_pointer(interpreter, "rollOver", *node, previous, x, y);
    }
  }
}

}

const std::string& SwfRuntime::last_error() { return g_create_error; }

void register_library_fonts(FontRegistry& fonts, const swf::SwfFile& library, std::uint64_t owner, std::size_t* movie_glyphs) {
  const auto data = read_swf_movie_data(library);
  if (data == nullptr) return;
  constexpr std::size_t kMaxLibraryGlyphRecords = 65536;
  std::set<std::uint16_t> font_ids;
  for (const FontResource& font : data->fonts) font_ids.insert(font.character_id);
  std::map<std::uint16_t, std::vector<std::string>> export_names;
  std::set<std::pair<std::uint16_t, std::string>> seen;
  bool overflow = false;
  const auto add_name = [&](std::uint16_t id, const std::string& name) {
    if (name.empty() || !font_ids.count(id)) return;
    if (seen.size() >= kMaxLibraryGlyphRecords) { overflow = true; return; }
    if (seen.emplace(id, name).second) export_names[id].push_back(name);
  };
  for (const auto& [id, name] : data->symbol_class_entries) add_name(id, name);
  for (const swf::SwfTag& tag : library.tags)
    if (tag.exports.has_value()) for (const swf::SwfSymbol& sym : *tag.exports) add_name(sym.tag_id, sym.name);
  std::size_t library_glyphs = 0, needed = 0;
  std::size_t& total_glyphs = movie_glyphs != nullptr ? *movie_glyphs : library_glyphs;
  for (const FontResource& font : data->fonts) {
    if (const auto exported = export_names.find(font.character_id); exported != export_names.end()) {
      const std::size_t per_alias = font.glyphs.size() + 1;
      if (overflow || exported->second.size() > (kMaxLibraryGlyphRecords - total_glyphs - needed) / per_alias) return;
      needed += per_alias * exported->second.size();
    }
  }
  total_glyphs += needed;
  for (const FontResource& font : data->fonts)
    if (const auto exported = export_names.find(font.character_id); exported != export_names.end())
      for (const std::string& name : exported->second) {
        FontResource entry = font; entry.owner = owner; entry.imported = true; entry.export_name = name;
        fonts.add(std::move(entry));
      }
}

namespace {

void register_imported_fonts(Runtime& runtime, const swf::SwfFile& file, std::uint64_t owner) {
  std::set<std::string> loaded;
  std::size_t movie_glyphs = 0;
  for (const swf::SwfTag& tag : file.tags) {
    if (!tag.imports.has_value() || !loaded.insert(tag.imports->source_movie).second) continue;
    const auto bytes = runtime.host().resolve_asset(tag.imports->source_movie);
    if (!bytes.has_value()) continue;
    const swf::SwfReadResult library = swf::read_swf(std::as_bytes(std::span(*bytes)));
    if (library.ok()) register_library_fonts(runtime.fonts(), library.file, owner, &movie_glyphs);
  }
}

}  // namespace

void SwfRuntime::release_fonts() {
  if (fonts_ != nullptr && data_ != nullptr) {
    fonts_->remove_owner(data_->font_owner);
  }
}

std::shared_ptr<SwfRuntime> SwfRuntime::create(Runtime& runtime, Interpreter& interpreter,
                                               const swf::SwfFile& file,
                                               const SwfRuntimeOptions& options,
                                               std::shared_ptr<ApplicationDomainObject> domain) {
  g_create_error.clear();
  std::uint64_t font_owner = 0;
  const auto fail = [&runtime, &font_owner](std::string message) {
    if (font_owner != 0) {
      runtime.fonts().remove_owner(font_owner);
    }
    g_create_error = std::move(message);
    return nullptr;
  };
  auto data = read_swf_movie_data(file, options);
  if (data == nullptr) {
    return fail("the movie data could not be read");
  }
  Class* stage_class = const_cast<Class*>(runtime.find_class("flash.display::Stage"));
  if (stage_class == nullptr) {
    return fail("the Stage class is missing");
  }
  font_owner = next_font_owner();
  data->font_owner = font_owner;
  for (FontResource font : data->fonts) {
    font.owner = data->font_owner;
    runtime.fonts().add(std::move(font));
  }
  register_imported_fonts(runtime, file, data->font_owner);
  auto stage_object = make_display_object(runtime, *stage_class);
  auto stage = std::dynamic_pointer_cast<DisplayObjectContainer>(stage_object);
  if (stage == nullptr) {
    return fail("the stage object is not a container");
  }
  stage->set_stage_width(data->stage_width);
  stage->set_stage_height(data->stage_height);
  stage->set_frame_rate(data->frame_rate);

  auto runtime_movie = std::shared_ptr<SwfRuntime>(new SwfRuntime());
  runtime_movie->runtime_ = &runtime;
  runtime_movie->fonts_ = runtime.font_registry();
  runtime_movie->data_ = std::move(data);
  runtime_movie->data_->bgs_host = options.bgs_host;
  /* The movie must run only its own scripts, never ones the host already ran or is running. */
  runtime_movie->next_script_ = runtime.scripts().size();
  for (const SoundResource& resource : runtime_movie->data_->sounds) {
    runtime.register_sound(resource);
  }
  const auto abc_blocks = swf::abc_blocks(file);
  for (const swf::SwfAbcBlock& block : abc_blocks) {
    auto abc_file = std::make_shared<abc::AbcFile>();
    if (abc::AbcFile::parse(reinterpret_cast<const std::uint8_t*>(block.payload.data()),
                            block.payload.size(), *abc_file) != abc::AbcStatus::Ok) {
      return fail("an ABC block did not parse");
    }
    if (!runtime.add_file(std::move(abc_file), domain).ok()) {
      return fail("the runtime refused the movie ABC file");
    }
    if (!runtime.link_added_file(runtime.file_count() - 1).ok()) {
      return fail("the movie ABC file did not link");
    }
  }
  register_movie_symbol_factories(runtime, runtime_movie->data_);
  while (runtime_movie->next_script_ < runtime.scripts().size()) {
    const ExecutionResult script_result =
        interpreter.run_script(static_cast<std::uint32_t>(runtime_movie->next_script_));
    ++runtime_movie->next_script_;
    if (!script_result.ok()) {
      return fail("a movie script initializer failed: " + script_result.message);
    }
  }
  runtime_movie->stage_ = stage;
  runtime_movie->root_ =
      build_movie_root(runtime, runtime_movie->data_, &runtime_movie->root_class_);
  if (runtime_movie->root_ == nullptr) {
    return fail("the root clip could not be built");
  }
  stage->add_child(runtime_movie->root_);
  if (runtime_movie->root_class_ != nullptr) {
    runtime_movie->root_class_->apply_slot_defaults(*runtime_movie->root_);
  }
  const ExecutionResult placed =
      runtime_movie->root_->place_frame(interpreter, 1, options.start_playing);
  if (!placed.ok()) {
    return fail("frame 1 failed: " + placed.message);
  }
  if (runtime_movie->root_class_ != nullptr) {
    const ExecutionResult prepare_result =
        interpreter.prepare_class(*runtime_movie->root_class_, 0);
    if (!prepare_result.ok()) {
      return fail("the document class initializer failed");
    }
    if (runtime_movie->root_class_->iinit != kNoMethod &&
        runtime_movie->root_class_->file != nullptr) {
      FunctionObject constructor(runtime_movie->root_class_->name, runtime_movie->root_class_->file,
                                 runtime_movie->root_class_->iinit);
      constructor.set_owner_class(runtime_movie->root_class_);
      const ExecutionResult constructor_result = interpreter.call_function(
          constructor, Value::object(runtime_movie->root_), {}, 0);
      if (!constructor_result.ok()) {
        return fail("the document class constructor failed: " + constructor_result.message);
      }
    }
  }
  if (options.bgs_host) {
    install_bgs_code_object_tree(runtime, *runtime_movie->root_);
  }
  runtime_movie->playing_ = options.start_playing;
  runtime_movie->root_->set_playing(runtime_movie->playing_);
  const ExecutionResult first_frame = runtime_movie->root_->run_frame_actions(interpreter);
  if (!first_frame.ok()) {
    return fail("frame 1 failed: " + first_frame.message);
  }
  runtime_movie->started_ = true;
  return runtime_movie;
}

namespace {

bool split_member_path(std::string_view path, std::vector<std::string>& out_segments) {
  out_segments.clear();
  if (path.empty()) {
    return false;
  }
  std::size_t start = 0;
  while (start <= path.size()) {
    const std::size_t dot = path.find('.', start);
    const std::size_t end = dot == std::string_view::npos ? path.size() : dot;
    if (end == start) {
      return false;
    }
    out_segments.emplace_back(path.substr(start, end - start));
    if (dot == std::string_view::npos) {
      break;
    }
    start = dot + 1;
  }
  return !out_segments.empty();
}

ExecutionResult step_child_object(Interpreter& interpreter, const std::shared_ptr<Object>& current,
                                  const std::string& segment, std::shared_ptr<Object>& out_next) {
  ExecutionResult failure;
  if (current == nullptr) {
    failure.status = InterpreterStatus::NoSuchProperty;
    failure.message = "path segment " + segment + " has no parent object";
    return failure;
  }
  const Multiname key = builtin_name(segment);
  if (current->lookup(key).found()) {
    const ExecutionResult read = interpreter.read_property(*current, key, 0);
    if (!read.ok()) {
      return read;
    }
    if (read.value.is_object() && read.value.as_object() != nullptr) {
      out_next = read.value.as_object();
      return ExecutionResult{};
    }
  }
  if (current->kind() == ObjectKind::Display) {
    auto& display = static_cast<DisplayObject&>(*current);
    if (display.is_container()) {
      auto& container = static_cast<DisplayObjectContainer&>(display);
      if (std::shared_ptr<DisplayObject> child = container.child_by_name(segment)) {
        out_next = std::move(child);
        return ExecutionResult{};
      }
    }
  }
  failure.status = InterpreterStatus::NoSuchProperty;
  failure.message = "path segment " + segment + " did not resolve to an object";
  return failure;
}

ExecutionResult resolve_target_and_member(Interpreter& interpreter,
                                          const std::shared_ptr<MovieClip>& root,
                                          std::string_view path,
                                          std::shared_ptr<Object>& out_target,
                                          std::string& out_member) {
  ExecutionResult failure;
  if (root == nullptr) {
    failure.status = InterpreterStatus::NotLinked;
    failure.message = "the movie has no root clip";
    return failure;
  }
  std::vector<std::string> segments;
  if (!split_member_path(path, segments)) {
    failure.status = InterpreterStatus::InvalidArgument;
    failure.message = "member path is empty or malformed";
    return failure;
  }
  std::shared_ptr<Object> current = root;
  for (std::size_t index = 0; index + 1 < segments.size(); ++index) {
    std::shared_ptr<Object> next;
    const ExecutionResult stepped = step_child_object(interpreter, current, segments[index], next);
    if (!stepped.ok()) {
      return stepped;
    }
    current = std::move(next);
  }
  out_target = std::move(current);
  out_member = std::move(segments.back());
  return ExecutionResult{};
}

}

ExecutionResult SwfRuntime::call_root(Interpreter& interpreter, std::string_view name,
                                      const std::vector<Value>& args) {
  return call_path(interpreter, name, args);
}

ExecutionResult SwfRuntime::call_path(Interpreter& interpreter, std::string_view path,
                                      const std::vector<Value>& args) {
  std::shared_ptr<Object> target;
  std::string member;
  const ExecutionResult resolved =
      resolve_target_and_member(interpreter, root_, path, target, member);
  if (!resolved.ok()) {
    return resolved;
  }
  ExecutionResult failure;
  const PropertyLookup lookup = target->lookup(builtin_name(member));
  if (!lookup.found()) {
    if (target->is_bgs_proxy() && !member.empty()) {
      return call_bgs_dynamic(interpreter, member, args);
    }
    failure.status = InterpreterStatus::NoSuchProperty;
    failure.message = "the movie target has no member " + std::string{path};
    return failure;
  }
  if (lookup.kind == LookupKind::Method) {
    if (lookup.trait == nullptr || lookup.trait->function == nullptr) {
      failure.status = InterpreterStatus::CannotCall;
      failure.message = "the movie member " + std::string{path} + " is not callable";
      return failure;
    }
    return interpreter.call_function(*lookup.trait->function, Value::object(target), args, 0);
  }
  if (lookup.kind == LookupKind::Dynamic || lookup.kind == LookupKind::Slot) {
    if (lookup.value.is_object() && lookup.value.as_object() != nullptr &&
        lookup.value.as_object()->is_callable()) {
      const auto& fn = static_cast<const FunctionObject&>(*lookup.value.as_object());
      return interpreter.call_function(fn, Value::object(target), args, 0);
    }
    failure.status = InterpreterStatus::CannotCall;
    failure.message = "the movie member " + std::string{path} + " is not a method";
    return failure;
  }
  if (lookup.kind == LookupKind::Accessor && lookup.getter != nullptr) {
    const ExecutionResult got =
        interpreter.call_function(*lookup.getter, Value::object(target), {}, 0);
    if (!got.ok()) {
      return got;
    }
    if (got.value.is_object() && got.value.as_object() != nullptr &&
        got.value.as_object()->is_callable()) {
      const auto& fn = static_cast<const FunctionObject&>(*got.value.as_object());
      return interpreter.call_function(fn, Value::object(target), args, 0);
    }
  }
  failure.status = InterpreterStatus::CannotCall;
  failure.message = "the movie member " + std::string{path} + " is not a method";
  return failure;
}

ExecutionResult SwfRuntime::get_property(Interpreter& interpreter, std::string_view path) {
  std::shared_ptr<Object> target;
  std::string member;
  const ExecutionResult resolved =
      resolve_target_and_member(interpreter, root_, path, target, member);
  if (!resolved.ok()) {
    return resolved;
  }
  const Multiname key = builtin_name(member);
  const bool found = target->lookup(key).found();
  if (!found && target->kind() == ObjectKind::Display) {
    auto& display = static_cast<DisplayObject&>(*target);
    if (display.is_container()) {
      auto& container = static_cast<DisplayObjectContainer&>(display);
      if (std::shared_ptr<DisplayObject> child = container.child_by_name(member)) {
        ExecutionResult result;
        result.value = Value::object(std::move(child));
        return result;
      }
    }
  }
  const ExecutionResult read = interpreter.read_property(*target, key, 0);
  if (!read.ok()) {
    return read;
  }
  if (!found && read.value.is_undefined() && !target->is_dynamic()) {
    ExecutionResult failure;
    failure.status = InterpreterStatus::NoSuchProperty;
    failure.message = "the movie target has no property " + std::string{path};
    return failure;
  }
  return read;
}

ExecutionResult SwfRuntime::set_property(Interpreter& interpreter, std::string_view path,
                                         const Value& value) {
  std::shared_ptr<Object> target;
  std::string member;
  const ExecutionResult resolved =
      resolve_target_and_member(interpreter, root_, path, target, member);
  if (!resolved.ok()) {
    return resolved;
  }
  return interpreter.write_property(*target, builtin_name(member), value, 0);
}

ExecutionResult SwfRuntime::install_bgs_code_object(Interpreter& interpreter,
                                                    std::string_view path) {
  ExecutionResult failure;
  if (root_ == nullptr || runtime_ == nullptr) {
    failure.status = InterpreterStatus::NotLinked;
    failure.message = "the movie has no root clip";
    return failure;
  }
  std::shared_ptr<Object> target = root_;
  if (!path.empty() && path != ".") {
    std::vector<std::string> segments;
    if (!split_member_path(path, segments)) {
      failure.status = InterpreterStatus::InvalidArgument;
      failure.message = "target path is malformed";
      return failure;
    }
    for (const std::string& segment : segments) {
      std::shared_ptr<Object> next;
      const ExecutionResult stepped = step_child_object(interpreter, target, segment, next);
      if (!stepped.ok()) {
        return stepped;
      }
      target = std::move(next);
    }
  }
  fo4::avm2::install_bgs_code_object(*runtime_, *target, true);
  return ExecutionResult{};
}

void SwfRuntime::advance(Interpreter& interpreter, double dt_seconds) {
  interpreter.advance_host_time(dt_seconds * 1000.0);
  if (!playing_ || root_ == nullptr || !started_) {
    return;
  }
  const double fps = data_ != nullptr && data_->frame_rate > 0.0 ? data_->frame_rate : 24.0;
  accumulator_ += dt_seconds * fps;
  while (accumulator_ >= 1.0) {
    broadcast_frame_event(interpreter, stage_, "enterFrame");
    const ExecutionResult result = root_->advance_timeline(interpreter);
    if (!result.ok()) {
      frame_error_ = result.message;
      playing_ = false;
      break;
    }
    if (runtime_ != nullptr) {
      const std::vector<std::shared_ptr<MovieClip>> clips = runtime_->movie_clips();
      for (const auto& clip : clips) {
        if (clip != nullptr) {
          const ExecutionResult clip_result = clip->advance_timeline(interpreter);
          if (!clip_result.ok()) {
            frame_error_ = clip_result.message;
            playing_ = false;
            break;
          }
        }
      }
    }
    broadcast_frame_event(interpreter, stage_, "exitFrame");
    if (runtime_ != nullptr && runtime_->take_render_request()) {
      broadcast_frame_event(interpreter, stage_, "render");
    }
    accumulator_ -= 1.0;
  }
}

void SwfRuntime::key_event(Interpreter& interpreter, std::uint32_t key_code, bool down) {
  if (root_ == nullptr) {
    return;
  }
  if (runtime_ != nullptr) {
    runtime_->set_key_pressed(key_code, down);
  }
  std::shared_ptr<EventObject> event =
      make_event(interpreter.runtime(), down ? "keyDown" : "keyUp", true, false, "KeyboardEvent");
  if (event == nullptr) {
    return;
  }
  Property& key_property = event->define_own_property(primary_key(builtin_name("keyCode")));
  key_property.kind = PropertyKind::Value;
  key_property.value = Value::uint32(key_code);
  Property& char_property = event->define_own_property(primary_key(builtin_name("charCode")));
  char_property.kind = PropertyKind::Value;
  char_property.value = Value::uint32(0);
  std::shared_ptr<DisplayObject> target;
  if (stage_ != nullptr) {
    target = stage_->focus();
  }
  if (target == nullptr) {
    target = root_;
  }
  dispatch_event(interpreter, target, event, 0);
}

void SwfRuntime::mouse_event(Interpreter& interpreter, double x, double y, std::int32_t button,
                             bool down) {
  if (root_ == nullptr) {
    return;
  }
  root_->set_mouse_position(x, y);
  if (stage_ != nullptr) stage_->set_mouse_position(x, y);
  const std::shared_ptr<DisplayObject> target = pointer_target(root_, x, y);
  update_roll(interpreter, roll_chain_, target, x, y);
  std::shared_ptr<EventObject> event =
      pointer_event(interpreter, down ? "mouseDown" : "mouseUp", *target, x, y);
  if (event == nullptr) {
    return;
  }
  set_event_value(*event, "button", Value::int32(button));
  if (down) {
    mouse_down_ = target;
    if (stage_ != nullptr && (target->is_text_field() || target->tab_enabled())) {
      set_display_focus(interpreter, *stage_, target, 0);
    }
  }
  dispatch_event(interpreter, target, event, 0);
  if (down) {
    return;
  }
  const bool clicked = mouse_down_.lock() == target;
  mouse_down_.reset();
  if (!clicked) {
    return;
  }
  std::shared_ptr<EventObject> click = pointer_event(interpreter, "click", *target, x, y);
  if (click != nullptr) {
    dispatch_event(interpreter, target, click, 0);
  }
}

SoundEventQueue& SwfRuntime::sound_events() {
  return runtime_ == nullptr ? sounds_fallback_ : runtime_->sound_events();
}

FrameSnapshot SwfRuntime::take_snapshot() {
  FrameSnapshot snapshot = stage_snapshot(root_.get(), stage_.get());
  if (runtime_ != nullptr) {
    runtime_->sound_events().append_to(snapshot.sounds);
  }
  return snapshot;
}

FrameSnapshot SwfRuntime::snapshot() const {
  return stage_snapshot(root_.get(), stage_.get());
}

void SwfRuntime::mouse_move(Interpreter& interpreter, double x, double y) {
  if (root_ == nullptr) {
    return;
  }
  root_->set_mouse_position(x, y);
  if (stage_ != nullptr) stage_->set_mouse_position(x, y);
  const std::shared_ptr<DisplayObject> target = pointer_target(root_, x, y);
  update_roll(interpreter, roll_chain_, target, x, y);
  std::shared_ptr<EventObject> event = pointer_event(interpreter, "mouseMove", *target, x, y);
  if (event != nullptr) {
    dispatch_event(interpreter, target, event, 0);
  }
}

void SwfRuntime::mouse_wheel(Interpreter& interpreter, double x, double y, std::int32_t delta) {
  if (root_ == nullptr) {
    return;
  }
  const std::shared_ptr<DisplayObject> target = pointer_target(root_, x, y);
  std::shared_ptr<EventObject> event = pointer_event(interpreter, "mouseWheel", *target, x, y);
  if (event == nullptr) {
    return;
  }
  set_event_value(*event, "delta", Value::int32(delta));
  dispatch_event(interpreter, target, event, 0);
}

void SwfRuntime::char_event(Interpreter& interpreter, std::uint32_t char_code) {
  if (root_ == nullptr) {
    return;
  }
  std::shared_ptr<EventObject> event =
      make_event(interpreter.runtime(), "textInput", true, false, "TextEvent");
  if (event == nullptr) {
    return;
  }
  Property& char_property = event->define_own_property(primary_key(builtin_name("charCode")));
  char_property.kind = PropertyKind::Value;
  char_property.value = Value::uint32(char_code);
  dispatch_event(interpreter, root_, event, 0);
}

void SwfRuntime::set_playing(bool playing) {
  playing_ = playing;
  if (root_ != nullptr) {
    root_->set_playing(playing);
  }
}

bool SwfRuntime::playing() const { return playing_; }

}

// --- Merged from runtime/runtime_traits.cpp ---
namespace fo4::avm2 {

TraitKind map_trait_kind(abc::AbcTraitKind kind) {
  switch (kind) {
    case abc::AbcTraitKind::Slot:
      return TraitKind::Slot;
    case abc::AbcTraitKind::Method:
      return TraitKind::Method;
    case abc::AbcTraitKind::Getter:
      return TraitKind::Getter;
    case abc::AbcTraitKind::Setter:
      return TraitKind::Setter;
    case abc::AbcTraitKind::Class:
      return TraitKind::Class;
    case abc::AbcTraitKind::Function:
      return TraitKind::Function;
    case abc::AbcTraitKind::Const:
      return TraitKind::Const;
  }
  return TraitKind::Slot;
}

Value trait_default_value(const abc::AbcFile& file, const abc::AbcTrait& trait) {
  if (trait.value_index == 0) {
    return Value::undefined();
  }
  return constant_value(file, trait.value_kind, trait.value_index);
}

void number_auto_slots(std::vector<Trait>& traits, std::uint32_t first) {
  std::unordered_set<std::uint32_t> taken;
  for (const Trait& trait : traits) {
    if (trait.is_slot_like() && trait.slot_id != 0) {
      taken.insert(trait.slot_id);
    }
  }
  std::uint32_t next = first;
  for (Trait& trait : traits) {
    if (!trait.is_slot_like() || trait.slot_id != 0) {
      continue;
    }
    while (taken.count(next) != 0) {
      ++next;
    }
    trait.slot_id = next;
    taken.insert(next);
    ++next;
  }
}

}
