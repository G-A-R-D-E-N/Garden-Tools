#pragma once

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
#include "fo4/avm2/display.hpp"
#include "fo4/avm2/events.hpp"
#include "fo4/avm2/runtime.hpp"
#include "fo4/avm2/value.hpp"
#include "fo4/swf/swf.hpp"
#include "fo4/swf/swf_text_edit.hpp"

namespace fo4::avm2 {

struct SnapshotMatrix {
  double a{1.0};
  double b{0.0};
  double c{0.0};
  double d{1.0};
  double tx{0.0};
  double ty{0.0};

  bool operator==(const SnapshotMatrix&) const = default;
};

struct SnapshotColorTransform {
  double red_multiplier{1.0};
  double green_multiplier{1.0};
  double blue_multiplier{1.0};
  double alpha_multiplier{1.0};
  std::int32_t red_offset{0};
  std::int32_t green_offset{0};
  std::int32_t blue_offset{0};
  std::int32_t alpha_offset{0};

  bool operator==(const SnapshotColorTransform&) const = default;
};

struct SnapshotGlyph {
  std::uint16_t font_id{0};
  std::uint16_t glyph_id{0};
  double x{0.0};
  double advance{0.0};

  bool operator==(const SnapshotGlyph&) const = default;
};

struct SnapshotTextRun {
  std::uint16_t font_id{0};
  double font_size{0.0};
  double x{0.0};
  double y{0.0};
  std::uint32_t color{0};
  std::vector<SnapshotGlyph> glyphs;

  bool operator==(const SnapshotTextRun&) const = default;
};

enum class SnapshotEntryKind : std::uint8_t {
  DisplayObject = 0,
  Shape,
  Bitmap,
  Text,
};

struct SnapshotEntry {
  SnapshotEntryKind kind{SnapshotEntryKind::DisplayObject};
  std::uint32_t character_id{0};
  std::int32_t clip_depth{0};
  std::uint8_t blend_mode{0};
  bool visible{true};
  double alpha{1.0};
  std::string path;
  std::string name;
  SnapshotMatrix matrix;
  SnapshotColorTransform color;
  std::vector<SnapshotTextRun> runs;
  /* Invariant: geometry stays out of the text dump, so existing text pins keep passing. */
  std::shared_ptr<const ShapeGeometry> geometry;
  std::size_t filter_count{0};
  std::optional<std::uint16_t> ratio;
  bool cache_as_bitmap{false};
  std::vector<swf::SwfFilter> placed_filters;
  /* Invariant: drawn fields stay out of snapshot_hash, so pinned hashes keep their values. */
  std::uint64_t drawn_key{0};
  std::uint64_t drawn_revision{0};
  std::shared_ptr<const swf::ArtShape> drawn_art;

  bool operator==(const SnapshotEntry&) const = default;
};


struct FrameSnapshot {
  std::vector<SnapshotEntry> entries;
  std::vector<SnapshotSoundEvent> sounds;

  bool operator==(const FrameSnapshot&) const = default;
};

/* Requires only the object itself; the matrix is its own translation, rotation and scale. */
SnapshotMatrix local_matrix(const DisplayObject& object);

/* Requires child to be local to parent; the result maps child space into the parent's space. */
SnapshotMatrix compose_matrix(const SnapshotMatrix& parent, const SnapshotMatrix& child);

/* A display tree must snapshot depth-first in child order with composed transforms. */
FrameSnapshot build_frame_snapshot(const DisplayObject& root);

/* A snapshot's own fields must hash only from its contents, so equal snapshots hash equal. */
std::uint64_t snapshot_hash(const FrameSnapshot& snapshot);

}  // namespace fo4::avm2

namespace fo4::avm2 {

struct SwfPlacementRow {
  enum class Kind : std::uint8_t { Place, Remove };

  Kind kind{Kind::Place};
  std::uint16_t depth{0};
  bool move{false};
  bool has_character{false};
  std::uint16_t character_id{0};
  std::string name;
  bool has_matrix{false};
  double scale_x{1.0};
  double scale_y{1.0};
  double rotate_skew0{0.0};
  double rotate_skew1{0.0};
  double translate_x{0.0};
  double translate_y{0.0};
  bool has_clip_depth{false};
  std::uint16_t clip_depth{0};
  bool has_color_transform{false};
  double color_multiply[4]{1.0, 1.0, 1.0, 1.0};
  double color_add[4]{0.0, 0.0, 0.0, 0.0};
  bool has_ratio{false};
  std::uint16_t ratio{0};
  bool has_blend_mode{false};
  std::uint8_t blend_mode{0};
  bool has_visible{false};
  bool visible{true};
  bool has_bitmap_cache{false};
  bool bitmap_cache{false};
  bool has_filters{false};
  std::vector<swf::SwfFilter> filters;
};

/* Invariant: frames[i] must hold the rows that run when frame i+1 becomes current. */
struct SwfTimelineRows {
  std::uint32_t frame_count{1};
  std::vector<TimelineFrameLabel> labels;
  std::vector<std::vector<SwfPlacementRow>> frames;
};

struct SwfCharacterBounds {
  double origin_x{0.0};
  double origin_y{0.0};
  double width{0.0};
  double height{0.0};
};

struct SwfTextFieldData {
  std::string text;
  bool html{false};
  bool word_wrap{false};
  bool multiline{false};
  TextFieldAutoSize auto_size{TextFieldAutoSize::none};
  TextFormatData format;
};

struct SwfMovieData {
  SwfTimelineRows root;
  std::map<std::uint16_t, SwfTimelineRows> sprites;
  std::map<std::uint16_t, std::string> symbol_classes;
  std::vector<std::pair<std::uint16_t, std::string>> symbol_class_entries;
  /* Invariant: a character appears here only when its definition tag carries drawn bounds. */
  std::map<std::uint16_t, SwfCharacterBounds> character_bounds;
  /* Invariant: a character appears here only when its shape tag carries fill edges. */
  std::map<std::uint16_t, ShapeGeometry> character_shapes;
  std::map<std::uint16_t, SwfTextFieldData> text_fields;
  std::map<std::uint16_t, std::vector<StaticTextRecord>> static_texts;
  /* Invariant: font_owner is unique per created movie and never 0. */
  std::uint64_t font_owner{0};
  std::vector<FontResource> fonts;
  std::vector<SoundResource> sounds;
  std::string root_class_name;
  double frame_rate{24.0};
  double stage_width{0.0};
  double stage_height{0.0};
  bool bgs_host{false};
};

struct SwfRuntimeOptions {
  bool start_playing{true};
  std::size_t max_sprite_depth{32};
  std::size_t max_tags{200000};
  bool bgs_host{false};
};

/* Requires the file's parsed tags; builds the movie data with no AVM2 state involved. */
std::shared_ptr<SwfMovieData> read_swf_movie_data(const swf::SwfFile& file,
                                                  const SwfRuntimeOptions& options = {});

/* A linked runtime must build the root clip, using the linked document class when present. */
std::shared_ptr<MovieClip> build_movie_root(Runtime& runtime,
                                            const std::shared_ptr<SwfMovieData>& data,
                                            Class** out_root_class = nullptr);
void register_movie_symbol_factories(Runtime& runtime, const std::shared_ptr<SwfMovieData>& data);
/* Requires the parsed library a movie imports and that movie's font owner; only exported fonts register, as imported fonts. */
/* The glyph cap counts from movie_glyphs when given, so one movie's imports share it. */
void register_library_fonts(FontRegistry& fonts, const swf::SwfFile& library, std::uint64_t owner,
                            std::size_t* movie_glyphs = nullptr);

/* The host driver must be the only clock; the same dt sequence must give the same frames. */
class SwfRuntime {
 public:
  /* Requires a linked runtime; applies frame 1 of the root timeline before returning. */
  static std::shared_ptr<SwfRuntime> create(Runtime& runtime, Interpreter& interpreter,
                                            const swf::SwfFile& file,
                                            const SwfRuntimeOptions& options = {},
                                            std::shared_ptr<ApplicationDomainObject> domain = nullptr);
  /* A failed create must leave the reason available here for host diagnostics. */
  static const std::string& last_error();
  /* Requires that no text of this movie is read after the call. */
  void release_fonts();

  void advance(Interpreter& interpreter, double dt_seconds);
  /* Requires a linked, created movie; an absent or non-method member fails with its reason and must not throw. */
  ExecutionResult call_root(Interpreter& interpreter, std::string_view name,
                            const std::vector<Value>& args);
  ExecutionResult call_path(Interpreter& interpreter, std::string_view path,
                            const std::vector<Value>& args);
  ExecutionResult get_property(Interpreter& interpreter, std::string_view path);
  ExecutionResult set_property(Interpreter& interpreter, std::string_view path, const Value& value);
  ExecutionResult install_bgs_code_object(Interpreter& interpreter, std::string_view path);
  /* The host must take one snapshot per rendered frame; it drains the sound queue. */
  FrameSnapshot take_snapshot();
  FrameSnapshot snapshot() const;
  SoundEventQueue& sound_events();
  /* Host input must go through these; keys go to the stage focus, mouse to the hit object. */
  void key_event(Interpreter& interpreter, std::uint32_t key_code, bool down);
  void mouse_event(Interpreter& interpreter, double x, double y, std::int32_t button, bool down);
  void mouse_move(Interpreter& interpreter, double x, double y);
  void mouse_wheel(Interpreter& interpreter, double x, double y, std::int32_t delta);
  void char_event(Interpreter& interpreter, std::uint32_t char_code);
  void set_playing(bool playing);
  bool playing() const;
  const std::string& frame_error() const noexcept { return frame_error_; }

  const std::shared_ptr<MovieClip>& root() const noexcept { return root_; }
  const std::shared_ptr<DisplayObjectContainer>& stage() const noexcept { return stage_; }
  const std::shared_ptr<SwfMovieData>& data() const noexcept { return data_; }
  double accumulator() const noexcept { return accumulator_; }

 private:
  SwfRuntime() = default;

  std::shared_ptr<SwfMovieData> data_;
  std::size_t next_script_{0};
  Class* root_class_{nullptr};
  std::shared_ptr<DisplayObjectContainer> stage_;
  std::shared_ptr<MovieClip> root_;
  Runtime* runtime_{nullptr};
  std::shared_ptr<FontRegistry> fonts_;
  SoundEventQueue sounds_fallback_;
  double accumulator_{0.0};
  std::vector<std::weak_ptr<DisplayObject>> roll_chain_;
  std::weak_ptr<DisplayObject> mouse_down_;
  bool playing_{true};
  bool started_{false};
  std::string frame_error_;
};

std::optional<Value> avm2_value_from_json_text(Interpreter& interpreter,
                                               std::string_view json_text);
std::string avm2_value_to_json_text(const Value& value);

}  // namespace fo4::avm2

namespace fo4::avm2 {

enum class ReplayInputKind : std::uint8_t {
  MouseMove = 0,
  MouseDown,
  MouseUp,
  KeyDown,
  KeyUp,
  Char,
  Wheel,
};

struct ReplayInput {
  double time_ms{0.0};
  ReplayInputKind kind{ReplayInputKind::MouseMove};
  double x{0.0};
  double y{0.0};
  std::int32_t button{0};
  std::uint32_t key_code{0};
  std::int32_t delta{0};
};

/* The host must feed inputs in nondecreasing time order; a replay of the same log and dt sequence
   must produce the same hash sequence. */
struct ReplayResult {
  std::vector<std::uint64_t> frame_hashes;
  std::size_t frames{0};
};

void apply_input(SwfRuntime& movie, Interpreter& interpreter, const ReplayInput& input);

ReplayResult replay(SwfRuntime& movie, Interpreter& interpreter,
                    const std::vector<ReplayInput>& inputs, double frame_dt_seconds,
                    std::size_t frame_count);

}  // namespace fo4::avm2
