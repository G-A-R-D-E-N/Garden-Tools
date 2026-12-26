#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <vector>

#include "fo4/swf/swf.hpp"
#include "fo4/swf/swf_display.hpp"

namespace fo4::swf {

/* Byte offset span of the MATRIX inside a PlaceObject, PlaceObject2 or PlaceObject3 body. */
struct SwfMatrixSpan {
  std::size_t begin{0};
  std::size_t end{0};
};

/* Requires the placement to carry a MATRIX; false otherwise. */
bool placement_matrix_span(std::uint16_t tag_code, std::span<const std::byte> body, SwfMatrixSpan& out);

/* Requires every field to fit 31 bits; empty when a value does not. */
std::vector<std::byte> encode_matrix(const SwfTransform& transform);

/* Requires the body to have a MATRIX span; every other byte must stay untouched. */
bool replace_placement_transform(std::uint16_t tag_code, std::span<const std::byte> body,
                                 const SwfTransform& transform, std::vector<std::byte>& out);

/* Requires a placement or removal body; every other byte must stay untouched. */
bool replace_placement_depth(std::uint16_t tag_code, std::span<const std::byte> body,
                             std::uint16_t depth, std::vector<std::byte>& out);

/* Invariant: instance_id is the display list's id for the root frame the target was built from. */
struct SwfInstanceEditTarget {
  std::uint32_t instance_id{0};
  std::string path;
  bool inside_sprite{false};
  std::uint16_t sprite_id{0};
  std::size_t sprite_tag_index{0};
  bool has_authored_matrix{false};
  /* Invariant: a root target holds a top-level tag index, a sprite child an index inside the sprite payload. */
  std::size_t transform_tag_index{0};
  /* Invariant: the tag that created the object, which is a top-level index for a root target. */
  std::size_t create_tag_index{0};
};

std::vector<SwfInstanceEditTarget> build_instance_edit_targets(const SwfFile& file,
                                                               std::uint32_t root_frame);

struct SwfInstanceTransformEdit {
  std::uint32_t instance_id{0};
  SwfTransform transform{};
};

struct SwfTransformEditResult {
  std::vector<std::size_t> replaced_tag_indices;
  std::string message;
};

/* Invariant: a refusal must leave every tag body untouched and set message. */
bool apply_instance_transforms(SwfFile& file, std::uint32_t root_frame,
                               const std::vector<SwfInstanceTransformEdit>& edits,
                               SwfTransformEditResult& out);

struct SwfDepthReassignResult {
  std::uint32_t new_instance_id{0};
  std::uint16_t source_depth{0};
  std::uint16_t destination_depth{0};
  /* Invariant: indices name the pre-insertion tag positions, so they stay stable for a later diff. */
  std::vector<std::size_t> replaced_tag_indices;
  std::vector<std::size_t> inserted_tag_indices;
  std::string message;
};

/* Invariant: a refusal must leave the tag count and every tag body untouched and set message. */
bool reassign_instance_depth(SwfFile& file, std::uint32_t root_frame, std::uint32_t instance_id,
                             std::uint16_t destination_depth, SwfDepthReassignResult& out);

/* Invariant: one authored root frame without sprite expansion, so fields the display list drops stay visible. */
struct SwfAuthoredFrameObject {
  std::uint16_t depth{0};
  std::uint16_t character_id{0};
  std::string name;
  std::string class_name;
  std::optional<std::uint16_t> ratio;
  std::optional<std::uint16_t> clip_depth;
  /* Invariant: the depth of the innermost live mask range that covers this object. */
  std::optional<std::uint16_t> masked_by_depth;
  std::uint16_t filter_count{0};
  std::optional<std::uint8_t> blend_mode;
  /* Invariant: absent until a placement on this frame's path authors a MATRIX. */
  std::optional<SwfMatrix> matrix;
  std::size_t create_tag_index{0};
  std::size_t transform_tag_index{0};

  bool operator==(const SwfAuthoredFrameObject&) const = default;
};

struct SwfAuthoredFrame {
  std::vector<SwfAuthoredFrameObject> objects;
};

/* Invariant: the identity transform when no MATRIX was authored. */
SwfTransform authored_transform(const std::optional<SwfMatrix>& matrix) noexcept;

/* Requires the frame to be completed by a ShowFrame. */
bool build_authored_frame(const std::vector<SwfTag>& tags, std::uint32_t frame,
                          SwfAuthoredFrame& out, std::string& message);

struct SwfKeyframeInsertResult {
  std::uint32_t root_frame{0};
  std::uint16_t depth{0};
  /* Invariant: the inserted tag's index after the insertion, which is the pre-insertion ShowFrame index. */
  std::size_t inserted_tag_index{0};
  std::string message;
};

/* Invariant: a refusal must leave the tag count and every tag body untouched and set message. */
bool insert_instance_transform_keyframe(SwfFile& file, std::uint32_t root_frame,
                                        std::uint32_t instance_id, SwfKeyframeInsertResult& out);

/* Requires the requested transform to fit the MATRIX fields; the frame and later frames carry it. */
bool insert_instance_transform_keyframe(SwfFile& file, std::uint32_t root_frame,
                                        std::uint32_t instance_id, const SwfTransform& transform,
                                        SwfKeyframeInsertResult& out);

/* Flat tag address: top names the top-level tag, and child names the sprite child when inside is set. */
struct SwfFlatTag {
  std::size_t top{0};
  std::size_t child{0};
  bool inside{false};
};

/* Requires flat to be the pre-order index radicle_swf_tag_at reports; nesting below a sprite child must be refused. */
bool resolve_flat_tag(const SwfFile& file, std::size_t flat, SwfFlatTag& out);

/* Requires flat_tag to name a flat placement index. */
bool set_placement_depth_flat(SwfFile& file, std::size_t flat_tag, std::uint16_t depth,
                              std::string& message);

/* Requires flat_tag to name a flat placement index and the transform to fit 31 bits. */
bool set_placement_transform_flat(SwfFile& file, std::size_t flat_tag, const SwfTransform& transform,
                                  std::string& message);

/* Requires flat_tag to name a flat PlaceObject2 index and frame to name a reached frame. */
bool insert_placement_keyframe_flat(SwfFile& file, std::size_t flat_tag, std::uint32_t frame,
                                    std::string& message);

}  // namespace fo4::swf

namespace fo4::swf {

// Constraint: a command must be replayable from the original bytes, so it stores the plan, not a snapshot.
struct SwfEditCommand {
  SwfTagPlan plan;
  std::uint64_t revision{0};
};

// Invariant: the applied prefix is commands_[:applied_] and the redo tail is the rest; a refused edit moves neither.
class SwfEditHistory {
 public:
  SwfEditHistory() = default;

  // Requires the bytes the editor opened; a failure must leave the history closed and empty.
  bool open(std::span<const std::byte> original_bytes, std::string& message);

  // Requires the plan to use top-level tag positions; success appends a command and drops the redo tail.
  bool apply(const SwfTagPlan& plan, std::string& message);
  bool undo(std::string& message);
  bool redo(std::string& message);

  // Keeps one snapshot of the commands and the redo tail; a later checkpoint replaces it.
  bool checkpoint(std::string& message);
  // Puts the snapshot back, redo tail included, and consumes it; the revision still moves forward when the movie changed.
  bool restore(std::string& message);

  const SwfFile& file() const noexcept { return file_; }
  std::uint64_t revision() const noexcept { return revision_; }
  std::size_t undo_count() const noexcept { return applied_; }
  std::size_t redo_count() const noexcept { return commands_.size() - applied_; }
  const std::vector<std::byte>& original_bytes() const noexcept { return original_; }
  bool write_bytes(std::vector<std::byte>& out) const;

 private:
  // Constraint: replay always starts from original_bytes so undo cannot depend on the current state.
  bool replay(std::size_t count, std::string& message);

  std::vector<std::byte> original_;
  SwfFile file_;
  std::vector<SwfEditCommand> commands_;
  std::size_t applied_{0};
  std::uint64_t revision_{0};

  struct Snapshot {
    SwfFile file;
    std::vector<SwfEditCommand> commands;
    std::size_t applied{0};
    std::uint64_t revision{0};
  };
  std::optional<Snapshot> checkpoint_;
};

}  // namespace fo4::swf

namespace fo4::swf {

inline constexpr std::uint8_t kLayoutScripted = 1;
inline constexpr std::uint8_t kLayoutDuplicatePath = 2;
inline constexpr std::uint8_t kLayoutHasAs3 = 4;
inline constexpr std::uint8_t kLayoutLegacyMoves = 8;

struct SwfLayoutText {
  std::optional<std::uint16_t> font_id;
  // Constraint: set from the DefineEditText HasFontClass flag, so a field that names its font by class has no font_id.
  bool has_font_class{false};
  std::string font_class;
  std::optional<double> font_height;
  std::optional<std::uint32_t> color;
  bool has_layout{false};
  std::uint8_t align{0};
  double left_margin{0.0};
  double right_margin{0.0};
  double indent{0.0};
  double leading{0.0};
  bool multiline{false};
  bool word_wrap{false};
  bool auto_size{false};
  bool html{false};
  bool border{false};
  std::string variable;
  std::string text;
};

// Constraint: every field is only what the defining tag holds; an absent fact is left unset, never defaulted to false or zero.
struct SwfLayoutFont {
  std::uint16_t font_id{0};
  std::uint8_t version{0};
  std::string name;
  bool has_style{false};
  bool bold{false};
  bool italic{false};
  bool has_language{false};
  std::uint8_t language{0};
  bool has_glyph_count{false};
  std::uint32_t glyph_count{0};
  bool has_outlines{false};
  bool has_metrics{false};
  std::uint16_t ascent{0};
  std::uint16_t descent{0};
  std::int16_t leading{0};
  std::uint32_t units_per_em{0};
  // Constraint: codes[i] is the character code of glyph index i; has_codes is false when the movie holds no table for this font.
  bool has_codes{false};
  std::vector<std::uint16_t> codes;
  bool has_font_name{false};
  std::string font_name;
  std::string font_copyright;
  bool has_font_class{false};
  std::string font_class;
};

struct SwfLayoutRow {
  std::string path;
  // Constraint: an unnamed enclosing clip appears in parent_path as #<character id> and has no row of its own.
  std::string parent_path;
  std::uint16_t depth{0};
  std::uint16_t character_id{0};
  SwfCharacterKind kind{SwfCharacterKind::shape};
  bool visible{true};
  bool has_rect{false};
  SwfBounds rect{};
  SwfTransform world_transform{};
  std::optional<std::uint16_t> clip_depth;
  std::uint32_t clip_frame_count{0};
  // Constraint: the inclusive span of the clip's own timeline, read only when clip_frame_count is nonzero; never the frame the clip rests on.
  std::uint32_t clip_first_frame{0};
  std::uint32_t clip_last_frame{0};
  std::uint8_t flags{0};
  std::optional<SwfLayoutText> text;
};

struct SwfLayoutState {
  std::string label;
  std::uint16_t timeline_id{0};
  // Constraint: a frame at or past the last ShowFrame gives a state with zero rows and raises no flag.
  std::uint32_t frame{0};
  std::size_t first_row{0};
  std::size_t row_count{0};
};

struct SwfLayout {
  SwfBounds stage{};
  double frame_rate{0.0};
  // Constraint: scripted is decided per movie, so every row of a scripted movie carries kLayoutScripted.
  bool scripted{false};
  // Constraint: scripted is has_as3 or legacy_moves; every row carries kLayoutHasAs3 and kLayoutLegacyMoves the same way.
  bool has_as3{false};
  bool legacy_moves{false};
  // Invariant: sorted by font_id; a text row's font_id with no entry names a font the movie does not define.
  std::vector<SwfLayoutFont> fonts;
  std::vector<SwfLayoutState> states;
  std::vector<SwfLayoutRow> rows;
};

// Requires a movie whose display list builds and whose character model is complete; on refusal out is left as it was and message names the cause.
bool build_layout(const SwfFile& file, SwfLayout& out, std::string& message);

// Reports the facts a layout row carries for a DefineEditText field.
SwfLayoutText layout_text_of(const SwfEditText& edit);

}  // namespace fo4::swf
