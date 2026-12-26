#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/swf/swf.hpp"

namespace fo4::swf {

enum class SwfCharacterKind : std::uint8_t {
  shape = 0,
  morph = 1,
  bitmap = 2,
  text = 3,
  edit_text = 4,
  font = 5,
  sprite = 6,
  button = 7,
  sound = 8,
  video = 9,
  imported = 10,
};

// Constraint: one row per character id, with the definition tag, kind, drawn bounds and name-table entry.
struct SwfCharacter {
  std::uint16_t character_id{0};
  SwfCharacterKind kind{SwfCharacterKind::shape};
  std::size_t tag_index{0};
  bool has_bounds{false};
  SwfRect bounds{};
  bool has_bitmap_size{false};
  std::uint16_t bitmap_width{0};
  std::uint16_t bitmap_height{0};
  std::string name;
  std::string imported_from;
  std::string imported_name;

  bool operator==(const SwfCharacter&) const = default;
};

// Invariant: characters are sorted by character_id and the model is either complete or empty.
struct SwfCharacterModel {
  std::vector<SwfCharacter> characters;
  bool refused{false};
  std::string message;
};

// Requires every character tag to be decoded; a duplicate id or an unknown name-table reference is a refusal.
bool build_character_model(const SwfFile& file, SwfCharacterModel& out, std::string& message);

// Requires a built model; returns nullptr when no character carries the id.
const SwfCharacter* find_character(const SwfCharacterModel& model,
                                   std::uint16_t character_id) noexcept;

// Requires decoded top-level tags; a repeated id returns the last grid.
const SwfScalingGrid* find_scaling_grid(const SwfFile& file, std::uint16_t character_id) noexcept;

}  // namespace fo4::swf

namespace fo4::swf {

// Requires a file whose bitmap tags outlive the map.
using SvgBitmaps = std::map<std::uint16_t, const SwfBitmap*>;

struct SvgImage {
  std::string width;
  std::string height;
  std::string png_base64;
};

using SvgImages = std::map<std::uint16_t, SvgImage>;

// Requires a decoded shape; the output is one complete <svg> document with a trailing newline.
std::string shape_to_svg(const SwfShape& shape);

// Requires a decoded shape; bitmap fills take their image from the bitmap tags of file.
std::string shape_to_svg(const SwfShape& shape, const SwfFile& file);

// Requires a finite value.
std::string svg_number(double value);

// Requires bounds in twips; the output ends with a newline.
std::string svg_open(const SwfRect& bounds);

// Requires file to outlive the returned map.
SvgBitmaps index_bitmaps(const SwfFile& file);

// Requires a decoded shape and the bitmaps of the file it came from.
SvgImages shape_images(const SwfShape& shape, const SvgBitmaps& bitmaps);

// Requires a decoded shape, an id_prefix unique within the document, and its shape_images.
std::string shape_defs_to_svg(const SwfShape& shape, const std::string& id_prefix,
                              const SvgImages& images);

// Requires a decoded shape; the output has no <svg> wrapper.
std::string shape_paths_to_svg(const SwfShape& shape, const std::string& id_prefix,
                               const SvgImages& images);

// Requires a decoded shape and an id_prefix unique within the document; no stroke paths.
std::string shape_fill_paths_to_svg(const SwfShape& shape, const std::string& id_prefix,
                                    const SvgImages& images, const std::string& transform = {});

}  // namespace fo4::swf

namespace fo4::swf {

struct SvgFilterDefs {
  std::string defs;
  std::vector<std::string> ids;
  std::vector<std::uint8_t> skipped;
};

// Requires an id unique within the document and the stage in twips; skipped lists the SWF filter ids that are not drawn.
SvgFilterDefs filter_defs(const std::vector<SwfFilter>& filters, const std::string& id,
                          const SwfRect& stage);

// Requires a SWF blend mode value; returns an empty string when no CSS mix-blend-mode declaration applies.
std::string blend_mode_style(std::uint8_t blend_mode);

struct FilterWrap {
  std::string open;
  std::string close;
};

// Requires the id that filter_defs was given for this content; open and close are empty when it has no filter or blend.
FilterWrap filtered_wrap(const std::vector<SwfFilter>& filters,
                         std::optional<std::uint8_t> blend_mode, const std::string& id,
                         const SwfRect& stage);

// Requires the id that filter_defs was given for this content; returns content unchanged when it has no filter or blend.
std::string filtered_group(const std::vector<SwfFilter>& filters,
                           std::optional<std::uint8_t> blend_mode, const std::string& id,
                           const SwfRect& stage, const std::string& content);

}  // namespace fo4::swf

namespace fo4::swf {

struct SwfTransform {
  double scale_x{1.0};
  double scale_y{1.0};
  double rotate_skew0{0.0};
  double rotate_skew1{0.0};
  double translate_x{0.0};
  double translate_y{0.0};

  bool operator==(const SwfTransform&) const = default;
};

struct SwfBounds {
  double x{0.0};
  double y{0.0};
  double width{0.0};
  double height{0.0};

  bool operator==(const SwfBounds&) const = default;
};

SwfTransform transform_from_matrix(const SwfMatrix& matrix) noexcept;

SwfTransform compose_transform(const SwfTransform& parent, const SwfTransform& child) noexcept;

SwfBounds transformed_bounds(const SwfTransform& transform, const SwfRect& bounds) noexcept;

struct SwfDisplayObject {
  std::uint16_t depth{0};
  std::uint16_t character_id{0};
  std::string name;
  SwfTransform transform{};
  std::optional<std::uint16_t> ratio;
  std::optional<std::uint16_t> clip_depth;

  bool operator==(const SwfDisplayObject&) const = default;
};

struct SwfPlacementRow {
  std::size_t tag_index{0};
  std::uint32_t frame{1};
  std::uint16_t depth{0};
  std::uint16_t character_id{0};
  std::string name;
  SwfTransform transform{};
};

struct SwfTimelineFrame {
  std::vector<SwfDisplayObject> objects;

  bool operator==(const SwfTimelineFrame&) const = default;
};

struct SwfTimeline {
  std::uint16_t character_id{0};
  std::uint32_t declared_frames{0};
  std::vector<SwfTimelineFrame> frames;
  std::vector<std::string> labels;
  std::vector<SwfPlacementRow> placements;
};

enum class SwfTimelineStatus : std::uint8_t { ok, malformed };

struct SwfMovie {
  SwfTimeline root;
  std::map<std::uint16_t, SwfTimeline> sprites;
  SwfTimelineStatus status{SwfTimelineStatus::malformed};
  std::string message;
};

struct SwfCensus {
  std::uint32_t shapes{0};
  std::uint32_t sprites{0};
  std::uint32_t morphs{0};
  std::uint32_t images{0};
  std::uint32_t text_fields{0};
  std::uint32_t buttons{0};
  std::uint32_t videos{0};
  std::uint32_t symbols{0};
  std::uint32_t imports{0};
  std::uint32_t root_frames{0};
  std::uint32_t root_labels{0};
  std::uint32_t sprite_labels{0};
  std::uint32_t labelled_sprite_definitions{0};
};

struct SwfInspectionOptions {
  std::size_t max_rows{400};
  unsigned max_depth{4};
};

SwfMovie build_movie(const SwfFile& file);

SwfCensus census(const SwfFile& file);

std::string inspect_swf(const SwfFile& file, std::string_view name,
                        const SwfInspectionOptions& options = {});

}  // namespace fo4::swf

namespace fo4::swf {

struct SwfFrameInstance {
  std::uint32_t instance_id{0};
  std::uint16_t depth{0};
  std::uint16_t character_id{0};
  std::uint16_t timeline_id{0};
  std::uint32_t timeline_frame{0};
  std::string name;
  std::string path;
  /* Invariant: 0 on the root timeline, plus one for each enclosing sprite, and never derived from path. */
  std::uint32_t nesting_level{0};
  SwfTransform transform{};
  SwfTransform world_transform{};
  SwfBounds bounds{};
  bool has_bounds{false};
  bool is_sprite{false};
  std::optional<std::uint16_t> clip_depth;
  std::optional<std::uint16_t> ratio;
  std::optional<SwfColorTransform> world_color_transform;
  std::vector<SwfFilter> filters;
  std::optional<std::uint8_t> blend_mode;
  /* Invariant: false when this row or any sprite above it is hidden by a PlaceObject3 visible flag. */
  bool world_visible{true};
  /* Invariant: the tag that created the object, top level for a root row and a child index inside its DefineSprite. */
  std::size_t create_tag_index{0};
  /* Invariant: absent until a placement authors a MATRIX, otherwise the address of the one that last authored it. */
  std::optional<std::size_t> transform_tag_index;

  /* Invariant: compares what the frame displays, never where each placement lives. */
  bool operator==(const SwfFrameInstance& other) const {
    return instance_id == other.instance_id && depth == other.depth &&
           character_id == other.character_id && timeline_id == other.timeline_id &&
           timeline_frame == other.timeline_frame && name == other.name && path == other.path &&
           transform == other.transform && world_transform == other.world_transform &&
           bounds == other.bounds && has_bounds == other.has_bounds && is_sprite == other.is_sprite &&
           nesting_level == other.nesting_level && clip_depth == other.clip_depth &&
           ratio == other.ratio && world_color_transform == other.world_color_transform &&
           world_visible == other.world_visible && filters == other.filters &&
           blend_mode == other.blend_mode;
  }
};

/* Invariant: transform_tag_index names the placement that last authored the visible MATRIX. */
struct SwfInstancePlacement {
  std::uint32_t instance_id{0};
  std::uint32_t frame{0};
  std::string path;
  bool inside_sprite{false};
  std::uint16_t sprite_id{0};
  std::size_t sprite_tag_index{0};
  bool has_authored_matrix{false};
  std::size_t transform_tag_index{0};
  /* Invariant: the tag that created the object, top level for a root instance and a child index for a sprite one. */
  std::size_t create_tag_index{0};

  bool operator==(const SwfInstancePlacement&) const = default;
};

struct SwfDisplayFrame {
  std::uint32_t frame{0};
  std::vector<SwfFrameInstance> instances;

  bool operator==(const SwfDisplayFrame&) const = default;
};

struct SwfDisplayTimeline {
  std::uint16_t character_id{0};
  std::vector<SwfDisplayFrame> frames;

  bool operator==(const SwfDisplayTimeline&) const = default;
};

struct SwfDisplayOptions {
  std::size_t max_instances{250000};
  unsigned max_depth{64};
  /* Constraint: off by default, so a read-only frame handle does not pay for the separate placement list. */
  bool record_placements{false};
  /* Constraint: off by default, since frame-indexed consumers require the linear playhead. */
  bool apply_frame_control{false};
};

/* Diagnostic emitted when AVM1 frame control skips a DoAction or DoInitAction block. */
struct SwfFrameControlWarning {
  std::uint16_t timeline_id{0};
  std::uint32_t frame{0};
  std::uint8_t opcode{0};
  bool is_init_action{false};
  std::string message;

  bool operator==(const SwfFrameControlWarning&) const = default;
};

struct SwfDisplayList {
  std::vector<SwfDisplayTimeline> timelines;
  /* Invariant: only the root traversal fills this. */
  std::vector<SwfInstancePlacement> placements;
  /* Diagnostics emitted when apply_frame_control skips a DoAction or DoInitAction block. */
  std::vector<SwfFrameControlWarning> warnings;
  SwfTimelineStatus status{SwfTimelineStatus::malformed};
  std::string message;
};

/* timelines[0] must be the root and the rest must follow in character order; each frame must be the state at its own index with every sprite expanded at the age its placement gives it. */
SwfDisplayList build_display_list(const SwfFile& file, const SwfDisplayOptions& options = {});

}  // namespace fo4::swf

namespace fo4::swf {

struct NineSliceCell {
  SwfBounds source{};
  SwfBounds destination{};
};

// Requires a placement with positive scale and no rotation, and a placed box with positive size.
std::array<NineSliceCell, 9> nine_slice_regions(const SwfRect& splitter, const SwfBounds& placed,
                                                const SwfTransform& placement);

// Requires display built from the same file by build_display_list; a frame past the root timeline draws no shapes.
std::string frame_to_svg(const SwfFile& file, const SwfDisplayList& display, std::uint32_t frame);

}  // namespace fo4::swf
