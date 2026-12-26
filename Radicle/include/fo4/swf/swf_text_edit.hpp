#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/swf/swf.hpp"

namespace fo4::swf {

struct ArtPoint {
  double x{0.0};
  double y{0.0};
};

struct ArtContour {
  std::vector<ArtPoint> points;
  bool closed{false};
};

struct ArtGradientStop {
  std::uint8_t ratio{0};
  std::uint32_t color{0};
};

struct ArtFill {
  std::uint8_t kind{0};
  std::uint32_t color{0};
  std::uint16_t bitmap_id{0};
  std::uint8_t spread{0};
  std::uint8_t interpolation{0};
  double focal_point{0.0};
  std::array<double, 6> matrix{1.0, 0.0, 0.0, 1.0, 0.0, 0.0};
  std::vector<ArtGradientStop> stops;
  std::vector<ArtContour> contours;
  bool bitmap_missing{false};
};

struct ArtLine {
  double width{0.0};
  std::uint32_t color{0};
  std::uint8_t caps{0};
  std::uint8_t joins{0};
  double miter_limit{0.0};
  std::vector<ArtContour> contours;
};

struct ArtShape {
  std::uint16_t character_id{0};
  std::vector<ArtFill> fills;
  std::vector<ArtLine> lines;
};

struct ArtBitmap {
  std::uint16_t character_id{0};
  std::uint16_t width{0};
  std::uint16_t height{0};
  std::vector<std::uint8_t> png;
};

struct ArtFont {
  std::uint16_t font_id{0};
  std::vector<ArtShape> glyphs;
};

struct MovieArt {
  std::vector<ArtShape> shapes;
  std::vector<ArtBitmap> bitmaps;
  std::vector<ArtFont> fonts;
};

/* Requires records in twips scaled by `scale` into output units; fill matrix translations are always twips. */
ArtShape shape_art(const SwfShape& shape, double scale);

/* Requires a parsed file; the first definition of an id wins, and a bitmap without a PNG export is left out. */
MovieArt movie_art(const SwfFile& file);

}  // namespace fo4::swf

namespace fo4::swf {

enum class SwfBitmapEditStatus : std::uint8_t {
  ok,
  unknown_character,
  not_a_lossless_bitmap,
  bad_dimensions,
  pixel_size_mismatch,
  malformed_file,
  encode_failed,
};

/* Requires a DefineBitsLossless or DefineBitsLossless2 character; rgba is row-major, unpremultiplied, 4 bytes per pixel. */
SwfBitmapEditStatus replace_bitmap_lossless(SwfFile& file, std::uint16_t character_id,
                                            std::uint16_t width, std::uint16_t height,
                                            std::span<const std::uint8_t> rgba, bool has_alpha);

}  // namespace fo4::swf

namespace fo4::swf {

std::optional<std::vector<std::uint8_t>> bitmap_to_png(const SwfBitmap& bitmap);

}  // namespace fo4::swf

namespace fo4::swf {

/* Requires a DefineFont2 or DefineFont3 with outlines, a code table and a layout; out is then a complete TrueType sfnt in which SWF glyph i is glyph i + 1 (glyph 0 is an empty .notdef). */
bool build_font_ttf(const SwfFont& font, std::vector<std::uint8_t>& out, std::string& message);

}  // namespace fo4::swf

namespace fo4::swf {

/* Requires a decoded DefineFont, DefineFont2 or DefineFont3 tag and a glyph index it holds; the payload keeps every other table. */
bool replace_glyph_payload(const SwfTag& tag, std::size_t glyph_index, const SwfGlyph& shape,
                           std::vector<std::byte>& out, std::string& message);

}  // namespace fo4::swf

namespace fo4::swf {

enum class SwfSoundStatus : std::uint8_t { ok, truncated, unknown_compression };

struct SwfSoundEnvelopePoint {
  std::uint32_t position{0};
  std::uint16_t left{0};
  std::uint16_t right{0};
};

// Invariant: each optional is present exactly when its SOUNDINFO flag bit is set.
struct SwfSoundInfo {
  bool sync_stop{false};
  bool sync_no_multiple{false};
  std::optional<std::uint32_t> in_point;
  std::optional<std::uint32_t> out_point;
  std::optional<std::uint16_t> loop_count;
  std::optional<std::vector<SwfSoundEnvelopePoint>> envelope;
};

struct SwfStartSound {
  std::uint16_t sound_id{0};
  SwfSoundInfo info;
};

struct SwfStartSound2 {
  std::string class_name;
  SwfSoundInfo info;
};

struct SwfDefineSoundData {
  SwfSound header;
  std::span<const std::byte> data;
};

/* Requires the decoded payload to be read-only and any refusal leaves out empty. */
SwfSoundStatus decode_start_sound(std::span<const std::byte> payload, SwfStartSound& out);

/* Requires the decoded payload to be read-only and any refusal leaves out empty. */
SwfSoundStatus decode_start_sound2(std::span<const std::byte> payload, SwfStartSound2& out);

/* Requires the payload to outlive out.data, which is a view into it and is not decoded. */
SwfSoundStatus decode_define_sound(std::span<const std::byte> payload, SwfDefineSoundData& out);

/* Requires the stream compression to be a defined code, and MP3 heads to carry their latency. */
SwfSoundStatus decode_sound_stream_head(std::span<const std::byte> payload,
                                        SwfSoundStreamHead& out);

}  // namespace fo4::swf

namespace fo4::swf {

enum class SwfSoundEditStatus : std::uint8_t {
  ok,
  unknown_tag,
  unknown_sound,
  not_a_define_sound,
  not_a_start_sound,
  unknown_compression,
  bad_rate,
  data_too_large,
  malformed_file,
  malformed_tag,
  encode_failed,
};

/* Requires a DefineSound whose id is header.sound_id; header.data_size is derived from data and ignored. */
SwfSoundEditStatus replace_sound_data(SwfFile& file, const SwfSound& header,
                                      std::span<const std::byte> data, bool* changed = nullptr);

/* Requires a StartSound at tag_index and a DefineSound with new_sound_id; its SOUNDINFO bytes are kept. */
SwfSoundEditStatus retarget_start_sound(SwfFile& file, std::size_t tag_index,
                                        std::uint16_t new_sound_id, bool* changed = nullptr);

}  // namespace fo4::swf

namespace fo4::swf {

// Constraint: an unset field must leave the payload byte-identical, so an edit is a splice, not a rewrite.
struct SwfEditTextEdit {
  std::optional<std::string> text;
  std::optional<std::uint32_t> color;
  std::optional<SwfRect> bounds;
};

// Requires a tag 37 payload; the re-encode must reuse the original RECT bytes unless the bounds are edited.
bool replace_edit_text(const SwfTag& tag, const SwfEditTextEdit& edit, std::vector<std::byte>& out,
                       std::string& message);

// Requires a decoded tag 37 at the index; a refusal must leave the file's bytes untouched.
bool apply_edit_text(SwfFile& file, std::size_t tag_index, const SwfEditTextEdit& edit,
                     std::string& message);

// Constraint: timeline_id 0 is the root timeline; any other value is the DefineSprite character that owns it.
struct SwfFrameLabel {
  std::uint16_t timeline_id{0};
  std::size_t label_index{0};
  std::uint32_t frame{0};
  std::string name;
};

// Requires a decoded movie; labels are reported in tag order with the frame they sit on.
bool list_frame_labels(const SwfFile& file, std::uint16_t timeline_id,
                       std::vector<SwfFrameLabel>& out, std::string& message);

// Requires the label index on that timeline; a duplicate name on the same timeline is a refusal.
bool rename_frame_label(SwfFile& file, std::uint16_t timeline_id, std::size_t label_index,
                        std::string_view name, std::string& message);

// Requires a frame the timeline reaches; the label is inserted ahead of that frame's ShowFrame.
bool add_frame_label(SwfFile& file, std::uint16_t timeline_id, std::uint32_t frame,
                     std::string_view name, std::string& message);

// Requires the label index on that timeline; the tag is removed through the plan.
bool remove_frame_label(SwfFile& file, std::uint16_t timeline_id, std::size_t label_index,
                        std::string& message);

}  // namespace fo4::swf
