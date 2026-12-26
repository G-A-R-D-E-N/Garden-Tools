#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

#include "fo4/abc/abc.hpp"
#include "fo4/avm2/events.hpp"
#include "fo4/avm2/runtime.hpp"
#include "fo4/avm2/value.hpp"
#include "fo4/core/constants.hpp"
#include "fo4/swf/swf.hpp"
#include "fo4/swf/swf_text_edit.hpp"

namespace fo4::avm2 {

struct ShapePoint {
  double x{0.0};
  double y{0.0};

  bool operator==(const ShapePoint&) const = default;
};

class DisplayObject;

/* A border fragment must stay open, so even-odd testing counts each raw segment once. */
struct ShapeEdge {
  std::vector<ShapePoint> points;
  std::uint32_t fill0{0};
  std::uint32_t fill1{0};

  bool operator==(const ShapeEdge&) const = default;
};

/* Raw border fragments must stay unlooped, because real edges border fill0 and fill1 without forming loops. */
struct ShapeGeometry {
  std::vector<ShapeEdge> edges;

  bool operator==(const ShapeGeometry&) const = default;
};

/* Requires the divisor that converts edge units to pixels; the returned edges are in pixels. */
ShapeGeometry geometry_from_shape_records(const std::vector<swf::SwfShapeRecord>& records,
                                          double twips_per_pixel = k_twips_per_pixel);

/* Requires open fragments; crossings count over raw segments, and a point with an odd count for any fill style hits. */
bool shape_contains(const ShapeGeometry& geometry, double x, double y);

/* Requires the object's graphics value; a missing Graphics object gives an empty geometry. */
std::shared_ptr<const ShapeGeometry> drawn_geometry_of(const DisplayObject& object);

/* Requires nothing; key must be 0 and shape null when the object has no Graphics object. */
struct DrawnArt {
  std::uint64_t key{0};
  std::uint64_t revision{0};
  std::shared_ptr<const swf::ArtShape> shape;
};

/* Requires nothing; the revision advances on every Graphics command and clear, and the shape is shared, never copied. */
DrawnArt drawn_art_of(const DisplayObject& object);

/* Requires nothing; placed geometry wins over drawn geometry, and both are shared, never copied. */
std::shared_ptr<const ShapeGeometry> effective_shape_geometry(const DisplayObject& object);

}  // namespace fo4::avm2

namespace fo4::avm2 {

class Runtime;

class Interpreter;

struct TimelineFrameLabel {
  std::string name;
  std::uint32_t frame{1};
};

/* Invariant: frame numbers are 1-based, matching MovieClip::currentFrame. */
struct TimelineDefinition {
  std::uint32_t frame_count{1};
  std::vector<TimelineFrameLabel> labels;
  std::map<std::uint32_t, std::uint32_t> frame_scripts;
  const abc::AbcFile* frame_script_file{nullptr};

  std::uint32_t frame_for_label(const std::string& name) const;
};

class DisplayObject : public Object {
 public:
  explicit DisplayObject(Class* display_class);

  double x() const noexcept { return x_; }
  void set_x(double value) noexcept { x_ = value; }
  double y() const noexcept { return y_; }
  void set_y(double value) noexcept { y_ = value; }
  double scale_x() const noexcept { return scale_x_; }
  void set_scale_x(double value) noexcept;
  double scale_y() const noexcept { return scale_y_; }
  void set_scale_y(double value) noexcept;
  double rotation() const noexcept { return rotation_; }
  void set_rotation(double value) noexcept;
  void set_linear_matrix(double a, double b, double c, double d) noexcept;
  const std::optional<std::array<double, 4>>& linear_matrix() const noexcept { return linear_matrix_; }
  bool transformed_by_script() const noexcept { return transformed_by_script_; }
  void set_transformed_by_script(bool transformed = true) noexcept { transformed_by_script_ = transformed; }
  double alpha() const noexcept { return alpha_; }
  void set_alpha(double value) noexcept { alpha_ = value; }

  const std::vector<Value>& filters() const noexcept { return filters_; }
  std::vector<Value>& filters() noexcept { return filters_; }
  /* A placed object must keep its colour transform so the snapshot reports it faithfully. */
  const double* color_multiply() const noexcept { return color_multiply_; }
  const double* color_add() const noexcept { return color_add_; }
  void set_color_multiply(const double values[4]) noexcept {
    for (int index = 0; index < 4; ++index) color_multiply_[index] = values[index];
  }
  void set_color_add(const double values[4]) noexcept {
    for (int index = 0; index < 4; ++index) color_add_[index] = values[index];
  }

  /* A placed shape must keep its fill geometry, so shape-flag hit tests use the drawing. */
  const std::shared_ptr<const ShapeGeometry>& shape_geometry() const noexcept {
    return shape_geometry_;
  }
  void set_shape_geometry(std::shared_ptr<const ShapeGeometry> geometry) {
    shape_geometry_ = std::move(geometry);
  }

  /* A drawable must keep one Graphics object for its lifetime, because scripts keep drawing into it. */
  const Value& graphics() const noexcept { return graphics_; }
  void set_graphics(Value value) { graphics_ = std::move(value); }
  bool stage_focus_rect() const noexcept { return stage_focus_rect_; }
  void set_stage_focus_rect(bool value) noexcept { stage_focus_rect_ = value; }
  /* Invariant: focus is held weakly, so the stage never keeps a removed object alive. */
  std::shared_ptr<DisplayObject> focus() const { return focus_.lock(); }
  void set_focus(const std::shared_ptr<DisplayObject>& target) { focus_ = target; }

  /* A Bitmap must keep the BitmapData the script assigned, so a snapshot can report it. */
  const Value& bitmap_data() const noexcept { return bitmap_data_; }
  void set_bitmap_data(Value value) { bitmap_data_ = std::move(value); }
  const Value& hit_area() const noexcept { return hit_area_; }
  void set_hit_area(Value value) { hit_area_ = std::move(value); }
  double width() const noexcept { return width_; }
  void set_width(double value) noexcept { width_ = value; }
  double height() const noexcept { return height_; }
  void set_height(double value) noexcept { height_ = value; }
  double origin_x() const noexcept { return origin_x_; }
  double origin_y() const noexcept { return origin_y_; }
  void set_origin(double x, double y) noexcept {
    origin_x_ = x;
    origin_y_ = y;
  }
  bool visible() const noexcept { return visible_; }
  double mouse_x() const noexcept { return mouse_x_; }
  double mouse_y() const noexcept { return mouse_y_; }
  void set_mouse_position(double x, double y) noexcept {
    mouse_x_ = x;
    mouse_y_ = y;
  }
  void set_visible(bool value) noexcept { visible_ = value; }
  bool tab_enabled() const noexcept { return tab_enabled_; }
  void set_tab_enabled(bool value) noexcept { tab_enabled_ = value; }
  bool tab_children() const noexcept { return tab_children_; }
  void set_tab_children(bool value) noexcept { tab_children_ = value; }
  bool mouse_enabled() const noexcept { return mouse_enabled_; }
  void set_mouse_enabled(bool value) noexcept { mouse_enabled_ = value; }
  bool mouse_children() const noexcept { return mouse_children_; }
  void set_mouse_children(bool value) noexcept { mouse_children_ = value; }
  bool button_mode() const noexcept { return button_mode_; }
  void set_button_mode(bool value) noexcept { button_mode_ = value; }
  const std::string& name() const noexcept { return name_; }
  void set_name(std::string name) { name_ = std::move(name); }

  DisplayObject* parent() const noexcept { return parent_; }
  void set_parent(DisplayObject* parent) noexcept { parent_ = parent; }
  DisplayObject* root() const noexcept;
  DisplayObject* stage() const noexcept;

  double stage_width() const noexcept { return stage_width_; }
  void set_stage_width(double value) noexcept { stage_width_ = value; }
  double stage_height() const noexcept { return stage_height_; }
  void set_stage_height(double value) noexcept { stage_height_ = value; }
  double frame_rate() const noexcept { return frame_rate_; }
  void set_frame_rate(double value) noexcept { frame_rate_ = value; }

  virtual bool is_container() const noexcept { return false; }
  virtual bool is_movie_clip() const noexcept { return false; }
  virtual bool is_text_field() const noexcept { return false; }
  virtual bool is_static_text() const noexcept { return false; }

  void set_display_class(Class* display_class) noexcept { display_class_ = display_class; }
  Class* display_class() const noexcept { return display_class_; }

  std::uint32_t character_id() const noexcept { return character_id_; }
  void set_character_id(std::uint32_t character_id) noexcept { character_id_ = character_id; }
  std::int32_t clip_depth() const noexcept { return clip_depth_; }
  void set_clip_depth(std::int32_t clip_depth) noexcept { clip_depth_ = clip_depth; }
  std::uint8_t blend_mode() const noexcept { return blend_mode_; }
  void set_blend_mode(std::uint8_t blend_mode) noexcept { blend_mode_ = blend_mode; }
  /* Invariant: absent for a display object that no placement gave a morph ratio. */
  std::optional<std::uint16_t> ratio() const noexcept { return ratio_; }
  void set_ratio(std::optional<std::uint16_t> ratio) noexcept { ratio_ = ratio; }
  bool cache_as_bitmap() const noexcept { return cache_as_bitmap_; }
  void set_cache_as_bitmap(bool value) noexcept { cache_as_bitmap_ = value; }
  /* Invariant: the decoded PlaceObject3 filter list, kept apart from the AS3 filters array. */
  const std::vector<swf::SwfFilter>& placed_filters() const noexcept { return placed_filters_; }
  void set_placed_filters(std::vector<swf::SwfFilter> filters) {
    placed_filters_ = std::move(filters);
  }

  bool assigned() const noexcept { return assigned_; }
  void set_assigned(bool assigned) noexcept { assigned_ = assigned; }
  bool removing() const noexcept { return removing_; }
  void set_removing(bool removing) noexcept { removing_ = removing; }

 private:
  Class* display_class_{nullptr};
  std::uint32_t character_id_{0};
  std::int32_t clip_depth_{0};
  std::uint8_t blend_mode_{0};
  std::optional<std::uint16_t> ratio_;
  bool cache_as_bitmap_{false};
  std::vector<swf::SwfFilter> placed_filters_;
  double x_{0.0};
  double y_{0.0};
  double scale_x_{1.0};
  double scale_y_{1.0};
  double rotation_{0.0};
  std::optional<std::array<double, 4>> linear_matrix_;
  double alpha_{1.0};
  double mouse_x_{0.0};
  double mouse_y_{0.0};
  std::vector<Value> filters_;
  Value bitmap_data_;
  Value hit_area_{Value::null()};
  std::shared_ptr<const ShapeGeometry> shape_geometry_;
  Value graphics_;
  std::weak_ptr<DisplayObject> focus_;
  bool stage_focus_rect_{true};
  double color_multiply_[4]{1.0, 1.0, 1.0, 1.0};
  double color_add_[4]{0.0, 0.0, 0.0, 0.0};
  double width_{0.0};
  double height_{0.0};
  double origin_x_{0.0};
  double origin_y_{0.0};
  bool visible_{true};
  bool transformed_by_script_{false};
  bool tab_enabled_{false};
  bool tab_children_{false};
  bool mouse_enabled_{true};
  bool mouse_children_{true};
  bool button_mode_{false};
  bool assigned_{false};
  bool removing_{false};
  double stage_width_{0.0};
  double stage_height_{0.0};
  double frame_rate_{24.0};
  DisplayObject* parent_{nullptr};
  std::string name_;
};

class DisplayObjectContainer : public DisplayObject {
 public:
  explicit DisplayObjectContainer(Class* display_class);

  bool is_container() const noexcept override { return true; }

  const std::vector<std::shared_ptr<DisplayObject>>& children() const noexcept {
    return children_;
  }

  bool add_child(const std::shared_ptr<DisplayObject>& child);
  bool add_child_at(const std::shared_ptr<DisplayObject>& child, std::size_t index);
  bool can_add(const DisplayObject& child) const;
  bool remove_child(const std::shared_ptr<DisplayObject>& child);
  std::shared_ptr<DisplayObject> remove_child_at(std::size_t index);
  std::shared_ptr<DisplayObject> child_at(std::size_t index) const;
  std::shared_ptr<DisplayObject> child_by_name(const std::string& name) const;
  bool contains(const DisplayObject* child) const;
  bool set_child_index(const DisplayObject* child, std::size_t index);
  bool swap_children(const DisplayObject* first, const DisplayObject* second);
  std::size_t child_index(const DisplayObject* child) const;

 private:
  std::vector<std::shared_ptr<DisplayObject>> children_;
};

class MovieClip : public DisplayObjectContainer {
 public:
  explicit MovieClip(Class* display_class);

  bool is_movie_clip() const noexcept override { return true; }

  const std::shared_ptr<TimelineDefinition>& timeline() const noexcept { return timeline_; }
  void set_timeline(std::shared_ptr<TimelineDefinition> timeline) { timeline_ = std::move(timeline); }

  std::uint32_t current_frame() const noexcept { return current_frame_; }
  std::uint32_t total_frames() const noexcept;
  bool playing() const noexcept { return playing_; }
  void set_playing(bool playing) noexcept { playing_ = playing; }
  void set_frame_script(std::uint32_t frame, std::shared_ptr<FunctionObject> script);

  ExecutionResult goto_frame(Interpreter& interpreter, std::uint32_t frame, bool play,
                             std::size_t depth = 0);
  /* Requires a linked runtime; advances one frame and runs the frame lifecycle hooks in order. */
  ExecutionResult advance_frame(Interpreter& interpreter);
  /* Requires a linked runtime; advances one frame without frame events, which the stage sends. */
  ExecutionResult advance_timeline(Interpreter& interpreter, std::size_t depth = 0);
  /* Places a frame and sets the playhead; runs no frame script and dispatches no event. */
  ExecutionResult place_frame(Interpreter& interpreter, std::uint32_t frame, bool play,
                              std::size_t depth = 0);
  /* Runs the current frame's script unless goto_frame already ran it since the frame was placed. */
  ExecutionResult run_frame_actions(Interpreter& interpreter, std::size_t depth = 0);

  /* enterFrame runs before placement and the frame script; exitFrame runs after them. */
  ExecutionResult run_frame_lifecycle(Interpreter& interpreter);

 protected:
  /* The bridge subclass must apply the timeline's PlaceObject/RemoveObject rows here. */
  virtual ExecutionResult apply_frame_state(Interpreter& interpreter, std::size_t depth,
                                            bool advance_children);

 private:
  ExecutionResult run_frame_script(Interpreter& interpreter, std::size_t depth);
  void step_playhead();

  std::shared_ptr<TimelineDefinition> timeline_;
  std::map<std::uint32_t, std::shared_ptr<FunctionObject>> added_frame_scripts_;
  std::uint32_t current_frame_{1};
  bool playing_{true};
  bool frame_actions_ran_{false};
};

/* Requires a linked runtime; resolves a display class by rendered name. */
Class* find_display_class(const Runtime& runtime, std::string_view rendered_name);

/* Requires a runtime whose display classes are installed; builds the display object for a class. */
std::shared_ptr<DisplayObject> make_display_object(Runtime& runtime, Class& klass);

/* Requires the property name to be a public package name; returns true when handled. */
bool read_display_property(Interpreter& interpreter, DisplayObject& object,
                           const Multiname& multiname, Value& out);
bool write_display_property(DisplayObject& object, const Multiname& multiname, const Value& value);

}  // namespace fo4::avm2

namespace fo4::avm2 {

/* Requires a display root; returns one line per node, depth-first, indented by nesting level. */
std::string display_snapshot_text(const DisplayObject& root);

std::uint64_t fnv1a64(std::string_view bytes);

/* Requires the same root as display_snapshot_text; the hash is fnv1a64 of that text. */
std::uint64_t display_snapshot_hash(const DisplayObject& root);

}  // namespace fo4::avm2

namespace fo4::avm2 {

/* A Loader must own its movie's root clip so a snapshot shows it under the Loader entry. */
class SwfRuntime;
class ApplicationDomainObject;

class LoaderObject : public DisplayObjectContainer {
 public:
  explicit LoaderObject(Class* display_class);
  std::shared_ptr<MovieClip> content;
  std::shared_ptr<SwfRuntime> child_runtime;
  std::shared_ptr<ApplicationDomainObject> domain;
  Value content_loader_info;
  std::shared_ptr<swf::SwfFile> movie;
  std::vector<std::uint8_t> bytes;
  std::string data;
  bool loaded{false};
};

/* A Sound instance must keep the registered sound id, so play() can queue a snapshot event. */
class SoundObject : public Object {
 public:
  explicit SoundObject(Class* sound_class);
  std::uint32_t sound_id{0};
  bool loaded{false};
};

class SoundChannelObject : public Object {
 public:
  explicit SoundChannelObject(Class* channel_class);
  std::uint32_t sound_id{0};
  double volume{1.0};
  double pan{0.0};
};

/* A SharedObject must keep its name and last decoded data so flush can write the same body back. */
class SharedObjectObject : public Object {
 public:
  explicit SharedObjectObject(Class* shared_class);
  std::string name;
  Value data;
  bool dirty{false};
};

}  // namespace fo4::avm2

namespace fo4::avm2 {

struct TextFormatData {
  std::string font_name;
  std::uint16_t font_id{0};
  double size{12.0};
  std::uint32_t color{0xFF000000u};
  bool bold{false};
  bool italic{false};
  bool underline{false};
  std::string align{"left"};
  double left_margin{0.0};
  double right_margin{0.0};
  double indent{0.0};
  double leading{0.0};
};

struct GlyphPlacement {
  std::uint16_t glyph_id{0};
  std::uint32_t code{0};
  double advance{0.0};
  double x{0.0};
};

struct TextRun {
  std::uint16_t font_id{0};
  double font_size{12.0};
  std::uint32_t color{0xFF000000u};
  double x{0.0};
  double y{0.0};
  std::vector<GlyphPlacement> glyphs;
};

enum class TextFieldAutoSize : std::uint8_t { none = 0, left, center, right };

class TextFieldObject : public DisplayObject {
 public:
  explicit TextFieldObject(Class* display_class, FontRegistry* registry = nullptr);

  bool is_text_field() const noexcept override { return true; }

  void set_font_registry(FontRegistry* registry) noexcept { registry_ = registry; }
  void set_font_owner(std::uint64_t owner) noexcept { font_owner_ = owner; }

  const std::string& text() const noexcept { return text_; }
  void set_text(std::string text);
  const std::string& html_text() const noexcept { return html_text_; }
  /* Requires an AS3 htmlText subset: tags are stripped and the five basic entities decoded. */
  void set_html_text(std::string html);

  const TextFormatData& format() const noexcept { return format_; }
  void set_format(TextFormatData format);

  TextFieldAutoSize auto_size() const noexcept { return auto_size_; }
  void set_auto_size(TextFieldAutoSize value) {
    auto_size_ = value;
    relayout();
  }
  bool word_wrap() const noexcept { return word_wrap_; }
  void set_word_wrap(bool value);
  bool multiline() const noexcept { return multiline_; }
  void set_multiline(bool value) noexcept { multiline_ = value; }
  std::uint32_t text_color() const noexcept { return format_.color; }
  void set_text_color(std::uint32_t color) noexcept { format_.color = color; }

  /* Requires the current text and registry; refreshes the runs and the measured size. */
  void relayout();
  const std::vector<TextRun>& runs() const noexcept { return runs_; }
  double text_width() const noexcept { return text_width_; }
  double text_height() const noexcept { return text_height_; }
  std::size_t line_count() const noexcept { return lines_; }
  std::string line_text(std::size_t index) const;

 private:
  FontRegistry* registry_{nullptr};
  std::uint64_t font_owner_{0};
  std::string text_;
  std::string html_text_;
  TextFormatData format_{};
  TextFieldAutoSize auto_size_{TextFieldAutoSize::none};
  bool word_wrap_{false};
  bool multiline_{false};
  std::vector<TextRun> runs_;
  double text_width_{0.0};
  double text_height_{0.0};
  std::size_t lines_{1};
};

struct StaticTextRecord {
  std::optional<std::uint16_t> font_id;
  std::vector<std::uint32_t> glyph_indexes;
};

class StaticTextObject : public DisplayObject {
 public:
  StaticTextObject(Class* display_class, const FontRegistry* registry);

  bool is_static_text() const noexcept override { return true; }

  void set_records(std::vector<StaticTextRecord> records) { records_ = std::move(records); }
  void set_font_owner(std::uint64_t owner) noexcept { font_owner_ = owner; }
  /* Requires the registry that holds the record fonts; one unmapped glyph makes the text empty. */
  std::string text() const;

 private:
  const FontRegistry* registry_{nullptr};
  std::uint64_t font_owner_{0};
  std::vector<StaticTextRecord> records_;
};

/* Requires a linked runtime; creates the TextFormat instance carrying the data. */
Value make_text_format_instance(Interpreter& interpreter, const TextFormatData& format);
/* Requires a TextFormat instance; unset fields keep their value from base. */
TextFormatData read_text_format_instance(const Value& value, TextFormatData base = {});

}  // namespace fo4::avm2
