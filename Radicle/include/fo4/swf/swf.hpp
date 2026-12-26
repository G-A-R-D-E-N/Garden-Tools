#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::swf {

enum class SwfCompression : std::uint8_t { none, zlib, lzma };

enum class SwfFormat : std::uint8_t { swf, gfx };

enum class SwfStatus : std::uint8_t {
  ok = 0,
  empty_input,
  bad_signature,
  truncated_header,
  unsupported_compression,
  decompress_failed,
  truncated_tag,
  malformed_tag,
  too_many_tags,
  out_of_memory,
};

std::string_view status_name(SwfStatus status) noexcept;

namespace tag {

inline constexpr std::uint16_t kEnd = 0;
inline constexpr std::uint16_t kShowFrame = 1;
inline constexpr std::uint16_t kDefineShape = 2;
inline constexpr std::uint16_t kPlaceObject = 4;
inline constexpr std::uint16_t kRemoveObject = 5;
inline constexpr std::uint16_t kDefineBits = 6;
inline constexpr std::uint16_t kDefineButton = 7;
inline constexpr std::uint16_t kJpegTables = 8;
inline constexpr std::uint16_t kSetBackgroundColor = 9;
inline constexpr std::uint16_t kDefineFont = 10;
inline constexpr std::uint16_t kDefineText = 11;
inline constexpr std::uint16_t kDoAction = 12;
inline constexpr std::uint16_t kDefineFontInfo = 13;
inline constexpr std::uint16_t kDefineSound = 14;
inline constexpr std::uint16_t kStartSound = 15;
inline constexpr std::uint16_t kDefineButtonSound = 17;
inline constexpr std::uint16_t kSoundStreamHead = 18;
inline constexpr std::uint16_t kSoundStreamBlock = 19;
inline constexpr std::uint16_t kDefineBitsLossless = 20;
inline constexpr std::uint16_t kDefineBitsJpeg2 = 21;
inline constexpr std::uint16_t kDefineShape2 = 22;
inline constexpr std::uint16_t kProtect = 24;
inline constexpr std::uint16_t kPlaceObject2 = 26;
inline constexpr std::uint16_t kRemoveObject2 = 28;
inline constexpr std::uint16_t kDefineShape3 = 32;
inline constexpr std::uint16_t kDefineText2 = 33;
inline constexpr std::uint16_t kDefineButton2 = 34;
inline constexpr std::uint16_t kDefineBitsJpeg3 = 35;
inline constexpr std::uint16_t kDefineBitsLossless2 = 36;
inline constexpr std::uint16_t kDefineEditText = 37;
inline constexpr std::uint16_t kDefineSprite = 39;
inline constexpr std::uint16_t kFrameLabel = 43;
inline constexpr std::uint16_t kSoundStreamHead2 = 45;
inline constexpr std::uint16_t kDefineMorphShape = 46;
inline constexpr std::uint16_t kDefineFont2 = 48;
inline constexpr std::uint16_t kExportAssets = 56;
inline constexpr std::uint16_t kImportAssets = 57;
inline constexpr std::uint16_t kEnableDebugger = 58;
inline constexpr std::uint16_t kDoInitAction = 59;
inline constexpr std::uint16_t kDefineVideoStream = 60;
inline constexpr std::uint16_t kVideoFrame = 61;
inline constexpr std::uint16_t kDefineFontInfo2 = 62;
inline constexpr std::uint16_t kEnableDebugger2 = 64;
inline constexpr std::uint16_t kScriptLimits = 65;
inline constexpr std::uint16_t kSetTabIndex = 66;
inline constexpr std::uint16_t kFileAttributes = 69;
inline constexpr std::uint16_t kPlaceObject3 = 70;
inline constexpr std::uint16_t kImportAssets2 = 71;
inline constexpr std::uint16_t kDoAbc2 = 82;
inline constexpr std::uint16_t kDefineFontAlignZones = 73;
inline constexpr std::uint16_t kCsmTextSettings = 74;
inline constexpr std::uint16_t kDefineFont3 = 75;
inline constexpr std::uint16_t kSymbolClass = 76;
inline constexpr std::uint16_t kMetadata = 77;
inline constexpr std::uint16_t kDefineScalingGrid = 78;
inline constexpr std::uint16_t kDoAbc = 72;
inline constexpr std::uint16_t kDefineShape4 = 83;
inline constexpr std::uint16_t kDefineMorphShape2 = 84;
inline constexpr std::uint16_t kDefineSceneAndFrameLabelData = 86;
inline constexpr std::uint16_t kDefineBinaryData = 87;
inline constexpr std::uint16_t kDefineFontName = 88;
inline constexpr std::uint16_t kStartSound2 = 89;
inline constexpr std::uint16_t kDefineBitsJpeg4 = 90;
inline constexpr std::uint16_t kDefineFont4 = 91;

inline constexpr std::uint16_t kExporterInfo = 1000;
inline constexpr std::uint16_t kDefineExternalImage = 1001;
inline constexpr std::uint16_t kFontTextureInfo = 1002;
// DefineExternalImage requires tag 1009 with a UI32 CharacterID in GFx 4.x (1001 unassigned).
inline constexpr std::uint16_t kDefineExternalImageV4 = 1009;

}  // namespace tag

std::string_view tag_code_name(std::uint16_t code) noexcept;

struct SwfRect {
  std::int32_t x_min{0};
  std::int32_t x_max{0};
  std::int32_t y_min{0};
  std::int32_t y_max{0};
  std::uint8_t nbits{0};
  std::uint8_t padding{0};

  bool operator==(const SwfRect&) const = default;
};

struct SwfHeader {
  SwfFormat format{SwfFormat::swf};
  SwfCompression compression{SwfCompression::none};
  std::uint8_t version{0};
  std::uint32_t file_length{0};
  SwfRect frame_size{};
  std::uint16_t frame_rate{0};
  std::uint16_t frame_count{0};

  double frame_rate_fps() const noexcept { return static_cast<double>(frame_rate) / 256.0; }
};

struct SwfFileAttributes {
  std::uint32_t raw{0};
  bool use_direct_blit{false};
  bool use_gpu{false};
  bool has_metadata{false};
  bool action_script3{false};
  bool use_network{false};
};

struct SwfScriptLimits {
  std::uint16_t max_recursion_depth{0};
  std::uint16_t script_timeout_seconds{0};
};

struct SwfSymbol {
  std::uint16_t tag_id{0};
  std::string name;
};

struct SwfImportAssets {
  std::string source_movie;
  std::uint8_t version{1};
  std::vector<SwfSymbol> symbols;
};

struct SwfAbc {
  std::uint32_t flags{0};
  std::string name;
  std::size_t payload_offset{0};
  std::size_t payload_size{0};
};

struct SwfAction {
  std::uint16_t sprite_id{0};
  std::size_t offset{0};
  std::size_t size{0};
};

struct SwfBinaryData {
  std::uint16_t tag_id{0};
  std::uint32_t reserved{0};
  std::size_t offset{0};
  std::size_t size{0};
};

struct SwfMatrix {
  std::int32_t scale_x{0x10000};
  std::int32_t scale_y{0x10000};
  std::int32_t rotate_skew0{0};
  std::int32_t rotate_skew1{0};
  std::int32_t translate_x{0};
  std::int32_t translate_y{0};

  bool operator==(const SwfMatrix&) const = default;
};

struct SwfColorTransform {
  bool has_alpha{false};
  std::array<std::int32_t, 4> multiply{256, 256, 256, 256};
  std::array<std::int32_t, 4> add{0, 0, 0, 0};

  bool operator==(const SwfColorTransform&) const = default;
};

struct SwfGradientStop {
  std::uint8_t ratio{0};
  std::uint32_t color{0};
};

struct SwfFillStyle {
  std::uint8_t type{0};
  std::uint32_t color{0};
  std::uint16_t bitmap_id{0};
  std::optional<SwfMatrix> matrix;
  std::uint8_t spread{0};
  std::uint8_t interpolation{0};
  std::vector<SwfGradientStop> stops;
  std::optional<std::int16_t> focal_point;
};

struct SwfLineStyle {
  std::uint16_t width{0};
  std::uint32_t color{0};
  std::uint16_t flags{0};
  std::optional<std::uint16_t> miter_limit;
  std::optional<SwfFillStyle> fill;
};

enum class SwfShapeRecordKind : std::uint8_t {
  move = 0,
  style_change = 1,
  straight_edge = 2,
  curved_edge = 3,
};

struct SwfShapeRecord {
  SwfShapeRecordKind kind{SwfShapeRecordKind::move};
  std::int32_t x{0};
  std::int32_t y{0};
  std::int32_t control_x{0};
  std::int32_t control_y{0};
  std::uint16_t fill0{0};
  std::uint16_t fill1{0};
  std::uint16_t line{0};
  bool has_fill0{false};
  bool has_fill1{false};
  bool has_line{false};
};

struct SwfShape {
  std::uint16_t shape_id{0};
  SwfRect bounds{};
  bool has_edge_bounds{false};
  SwfRect edge_bounds{};
  std::uint8_t flags{0};
  std::vector<SwfFillStyle> fill_styles;
  std::vector<SwfLineStyle> line_styles;
  std::vector<SwfShapeRecord> records;
  std::uint32_t edge_count{0};
  std::uint32_t curved_edge_count{0};
  std::uint32_t style_change_count{0};
};

struct SwfMorphGradientStop {
  std::uint8_t start_ratio{0};
  std::uint8_t end_ratio{0};
  std::uint32_t start_color{0};
  std::uint32_t end_color{0};
};

struct SwfMorphFillStyle {
  std::uint8_t type{0};
  std::uint32_t start_color{0};
  std::uint32_t end_color{0};
  std::optional<SwfMatrix> start_matrix;
  std::optional<SwfMatrix> end_matrix;
  std::uint8_t spread{0};
  std::uint8_t interpolation{0};
  std::vector<SwfMorphGradientStop> stops;
  std::optional<std::int16_t> start_focal_point;
  std::optional<std::int16_t> end_focal_point;
  std::uint16_t bitmap_id{0};
};

struct SwfMorphLineStyle {
  std::uint16_t start_width{0};
  std::uint16_t end_width{0};
  std::uint16_t flags{0};
  std::optional<std::uint16_t> start_miter_limit;
  std::optional<std::uint16_t> end_miter_limit;
  std::optional<SwfMorphFillStyle> fill;
  std::uint32_t start_color{0};
  std::uint32_t end_color{0};
};

struct SwfMorphShape {
  std::uint16_t character_id{0};
  std::uint8_t version{1};
  SwfRect start_bounds{};
  SwfRect end_bounds{};
  bool has_edge_bounds{false};
  SwfRect start_edge_bounds{};
  SwfRect end_edge_bounds{};
  std::uint8_t flags{0};
  std::vector<SwfMorphFillStyle> fill_styles;
  std::vector<SwfMorphLineStyle> line_styles;
  std::vector<SwfShapeRecord> start_records;
  std::vector<SwfShapeRecord> end_records;
  std::uint32_t fill_style_count{0};
  std::uint32_t line_style_count{0};
  std::uint32_t start_edge_count{0};
  std::uint32_t end_edge_count{0};
};

// Constraint: a PlaceObject ratio is 0..65535 and 65535 is the end shape of a morph.
inline constexpr double kMorphRatioLimit = 65535.0;

std::vector<SwfShapeRecord> interpolate_morph_commands(const SwfMorphShape& morph, double ratio);
std::optional<SwfShape> interpolate_morph_shape(const SwfMorphShape& morph, double ratio);

struct SwfBitmap {
  std::uint16_t character_id{0};
  std::uint8_t format{0};
  std::uint16_t width{0};
  std::uint16_t height{0};
  std::optional<std::uint8_t> color_table_size;
  std::size_t data_size{0};
  bool has_alpha{false};
  /* Invariant: the zlib stream as the tag carried it, inflated on demand by bitmap_to_png. */
  std::vector<std::byte> packed;
};

struct SwfJpeg {
  std::uint16_t character_id{0};
  std::uint16_t deblock{0};
  std::size_t image_size{0};
  bool has_alpha{false};
  std::size_t alpha_size{0};
};

struct SwfJpegTables {
  std::size_t size{0};
};

struct SwfFilter {
  std::uint8_t id{0};
  std::uint32_t color{0};
  std::uint32_t highlight_color{0};
  std::vector<std::uint32_t> gradient_colors;
  std::vector<std::uint8_t> gradient_ratios;
  double blur_x{0.0};
  double blur_y{0.0};
  double angle{0.0};
  double distance{0.0};
  double strength{0.0};
  bool inner{false};
  bool knockout{false};
  bool composite_source{false};
  bool on_top{false};
  std::uint8_t passes{0};
  std::uint8_t matrix_columns{0};
  std::uint8_t matrix_rows{0};
  float divisor{0.0f};
  float bias{0.0f};
  std::vector<float> matrix;
  std::uint32_t default_color{0};
  bool clamp{false};
  bool preserve_alpha{false};

  bool operator==(const SwfFilter&) const = default;
};

struct SwfPlacement {
  std::uint16_t depth{0};
  bool move{false};
  bool has_clip_actions{false};
  std::optional<std::uint16_t> character_id;
  std::optional<SwfMatrix> matrix;
  std::optional<SwfColorTransform> color_transform;
  std::optional<std::uint16_t> ratio;
  std::optional<std::string> name;
  std::optional<std::uint16_t> clip_depth;
  std::optional<std::string> class_name;
  std::vector<SwfFilter> filters;
  /* Invariant: set exactly when the PlaceObject3 filter flag is present, so an empty list clears filters and an absent flag keeps them. */
  bool has_filter_list{false};
  std::optional<std::uint8_t> blend_mode;
  std::optional<std::uint8_t> bitmap_cache;
  std::optional<bool> visible;
  std::optional<std::uint32_t> background_color;
};

struct SwfRemoval {
  std::optional<std::uint16_t> character_id;
  std::uint16_t depth{0};
};

struct SwfButtonRecord {
  bool up{false};
  bool over{false};
  bool down{false};
  bool hit_test{false};
  std::uint16_t character_id{0};
  std::uint16_t depth{0};
  SwfMatrix matrix{};
  std::optional<SwfColorTransform> color_transform;
};

struct SwfButton {
  std::uint16_t character_id{0};
  std::vector<SwfButtonRecord> records;
  /* Invariant: set only for a DefineButton (tag 7) whose records decoded; the payload offset where its action list starts. */
  std::optional<std::size_t> action_list_offset;
};

/* Invariant: a glyph SHAPE has no style table, so fill style 1 is the implicit text colour. */
struct SwfGlyph {
  std::uint8_t fill_bits{0};
  std::uint8_t line_bits{0};
  std::vector<SwfShapeRecord> records;
};

struct SwfKerning {
  std::uint16_t code1{0};
  std::uint16_t code2{0};
  std::int16_t adjustment{0};
};

struct SwfFont {
  std::uint16_t font_id{0};
  std::uint32_t glyph_count{0};
  std::uint8_t flags{0};
  std::uint8_t language{0};
  std::string name;
  bool wide_offsets{false};
  bool wide_codes{false};
  bool define_font3{false};
  bool has_layout{false};
  std::vector<std::uint32_t> glyph_offsets;
  std::vector<SwfGlyph> glyphs;
  std::vector<std::uint16_t> glyph_codes;
  /* Invariant: advances are em fractions (glyph advance / units per em). */
  std::vector<double> advances;
  std::vector<SwfRect> glyph_bounds;
  std::vector<SwfKerning> kerning;
  std::uint32_t units_per_em{1024};
  std::uint16_t ascent{0};
  std::uint16_t descent{0};
  std::int16_t leading{0};
};

/* Invariant: font_data holds the trailing CFF/OpenType bytes exactly when has_font_data is set. */
struct SwfFont4 {
  std::uint16_t font_id{0};
  std::uint8_t flags{0};
  bool has_font_data{false};
  bool italic{false};
  bool bold{false};
  std::string name;
  std::size_t font_data_offset{0};
  std::size_t font_data_size{0};
  std::vector<std::byte> font_data;
};

struct SwfTextGlyph {
  std::uint32_t glyph_index{0};
  std::int32_t advance{0};
};

struct SwfTextRecord {
  std::optional<std::uint16_t> font_id;
  /* Invariant: colour is 0xAARRGGBB; DefineText RGB records store alpha 0xFF. */
  std::optional<std::uint32_t> color;
  std::optional<std::int16_t> x_offset;
  std::optional<std::int16_t> y_offset;
  std::optional<std::uint16_t> height;
  std::vector<SwfTextGlyph> glyphs;
};

struct SwfText {
  std::uint16_t character_id{0};
  SwfRect bounds{};
  /* Invariant: the DefineText MATRIX after the bounds, applied to glyph space before placement. */
  SwfMatrix matrix{};
  std::size_t record_count{0};
  std::size_t glyph_count{0};
  std::vector<SwfTextRecord> records;
};

struct SwfEditTextLayout {
  std::uint8_t align{0};
  std::uint16_t left_margin{0};
  std::uint16_t right_margin{0};
  std::uint16_t indent{0};
  std::int16_t leading{0};
};

struct SwfEditText {
  std::uint16_t character_id{0};
  SwfRect bounds{};
  std::uint8_t flags1{0};
  std::uint8_t flags2{0};
  std::optional<std::uint16_t> font_id;
  std::string font_class;
  std::optional<std::uint16_t> font_height_twips;
  std::optional<std::uint32_t> color;
  std::optional<std::uint16_t> max_length;
  /* Invariant: present exactly when flags2 carries the layout bit; the leading is signed 1/20 px. */
  std::optional<SwfEditTextLayout> layout;
  std::string variable;
  std::string text;
};

struct SwfSound {
  std::uint16_t sound_id{0};
  std::uint8_t format{0};
  std::uint8_t rate{0};
  bool sample_16bit{false};
  bool stereo{false};
  std::uint32_t sample_count{0};
  std::size_t data_size{0};
};

struct SwfSoundStreamHead {
  std::uint8_t reserved{0};
  std::uint8_t playback_rate{0};
  bool playback_16bit{false};
  bool playback_stereo{false};
  std::uint8_t compression{0};
  std::uint8_t rate{0};
  bool sample_16bit{false};
  bool stereo{false};
  std::uint16_t sample_count{0};
  /* Invariant: latency_seek is present exactly when compression is 2 (MP3). */
  std::optional<std::int16_t> latency_seek;
};

struct SwfExporterInfo {
  std::uint16_t version{0};
  std::uint32_t flags{0};
  std::uint16_t bitmap_format{0};
  std::string prefix;
  std::string swf_name;
  std::size_t code_offset_count{0};
};

struct SwfExternalImage {
  std::uint32_t character_id{0};
  std::uint16_t bitmap_format{0};
  std::uint16_t target_width{0};
  std::uint16_t target_height{0};
  std::string export_name;
  std::string file_name;
};

struct SwfFontTextureInfo {
  std::uint32_t texture_id{0};
  std::uint16_t texture_format{0};
  std::string file_name;
  std::uint16_t texture_width{0};
  std::uint16_t texture_height{0};
  std::uint8_t pad_pixels{0};
  std::uint16_t nominal_glyph_size{0};
  std::uint32_t texture_glyph_count{0};
  std::uint32_t font_count{0};
};

struct SwfScalingGrid {
  std::uint16_t character_id{0};
  SwfRect splitter{};
};

struct SwfTag {
  std::uint16_t code{0};
  std::uint32_t length{0};
  std::size_t offset{0};
  bool long_header{false};
  std::vector<std::byte> payload;
  std::vector<SwfTag> children;

  std::optional<SwfFileAttributes> attributes;
  std::optional<std::string> metadata;
  std::optional<SwfScriptLimits> script_limits;
  std::optional<std::uint32_t> background_color;
  std::optional<std::uint16_t> sprite_id;
  std::optional<std::uint16_t> sprite_frame_count;
  std::optional<std::vector<SwfSymbol>> symbols;
  std::optional<std::vector<SwfSymbol>> exports;
  std::optional<SwfImportAssets> imports;
  std::optional<SwfAbc> abc;
  std::optional<SwfAction> action;
  std::optional<SwfBinaryData> binary_data;
  std::optional<SwfShape> shape;
  std::optional<SwfBitmap> bitmap;
  std::optional<SwfFont> font;
  std::optional<SwfFont4> font4;
  std::optional<SwfText> text;
  std::optional<SwfEditText> edit_text;
  std::optional<SwfSound> sound;
  std::optional<SwfSoundStreamHead> sound_stream_head;
  std::optional<SwfExporterInfo> exporter_info;
  std::optional<SwfExternalImage> external_image;
  std::optional<SwfFontTextureInfo> font_texture;
  std::optional<SwfScalingGrid> scaling_grid;
  std::optional<SwfPlacement> placement;
  std::optional<SwfRemoval> removal;
  std::optional<SwfMorphShape> morph_shape;
  std::optional<SwfButton> button;
  std::optional<SwfJpeg> jpeg;
  std::optional<SwfJpegTables> jpeg_tables;

  void clear_decoded();
};

// Invariant: counts every tag below these, so the sum of subtree sizes is the pre-order flat span.
inline std::size_t subtree_size(const std::vector<SwfTag>& tags) noexcept {
  std::size_t total = 0;
  for (const auto& tag : tags) {
    total += 1 + subtree_size(tag.children);
  }
  return total;
}

struct SwfFile {
  SwfHeader header{};
  std::vector<SwfTag> tags;
  std::vector<std::byte> trailing_bytes;
  std::vector<std::byte> source_body;
  std::vector<std::byte> source_compressed_body;
  bool source_compressed_body_known{false};
};

struct SwfTagReplacement {
  std::size_t tag_index{0};
  std::vector<std::byte> payload;
};

struct SwfTagInsertion {
  std::size_t before_tag_index{0};
  SwfTag tag;
};

/* Constraint: a removal index names a tag in the plan stream and must never name the End tag. */
struct SwfTagRemoval {
  std::size_t tag_index{0};
};

struct SwfTagPlan {
  std::vector<SwfTagReplacement> replacements;
  std::vector<SwfTagInsertion> insertions;
  std::vector<SwfTagRemoval> removals;
};

struct SwfTagPlanResult {
  std::vector<std::size_t> inserted_tag_indices;
  /* Invariant: a plan whose bodies all match the bytes in force must report false and move nothing. */
  bool changed{false};
};

struct SwfReadResult {
  SwfFile file;
  SwfStatus status{SwfStatus::ok};
  bool declared_length_matches{true};
  std::string message;

  bool ok() const noexcept { return status == SwfStatus::ok; }
};

struct SwfAbcInfo {
  std::string name;
  std::uint32_t size{0};
};

struct SwfSummary {
  std::uint8_t version{0};
  bool compressed{false};
  bool is_gfx{false};
  bool action_script3{false};
  bool has_metadata{false};
  bool use_network{false};
  std::uint16_t frame_count{0};
  std::size_t tag_count{0};
  std::size_t shape_tags{0};
  std::size_t bitmap_tags{0};
  std::size_t font_tags{0};
  std::size_t text_tags{0};
  std::size_t sound_tags{0};
  std::size_t exporter_info_tags{0};
  std::size_t external_image_tags{0};
  std::size_t font_texture_tags{0};
  std::vector<SwfSymbol> symbol_classes;
  std::vector<SwfAbcInfo> abc_blocks;
  std::vector<std::string> export_names;
};

struct SwfAbcBlock {
  std::size_t tag_index{0};
  std::uint32_t flags{0};
  std::string name;
  std::span<const std::byte> payload;
};

SwfReadResult read_swf(std::span<const std::byte> bytes);
SwfReadResult read_swf(std::span<const std::byte> bytes, std::size_t max_tags);
SwfReadResult read_swf(std::span<const std::byte> bytes, std::size_t max_tags,
                       std::size_t max_nested_bytes);

std::vector<std::byte> write_swf(const SwfFile& file);
std::vector<std::byte> write_swf(const SwfFile& file, SwfCompression compression);

std::vector<std::byte> encode_define_sound(const SwfSound& sound, std::span<const std::byte> data);
std::vector<std::byte> encode_sound_stream_head(const SwfSoundStreamHead& head);

/* Requires every field to fit its SHAPE bit width (fill and line indices, edge deltas up to 17 bits). */
bool encode_glyph_shape(const SwfGlyph& glyph, std::vector<std::byte>& out, std::string& message);

/* Requires one glyph shape, advance, code and bounds per glyph; the offsets are recomputed from the layout. */
bool encode_define_font(const SwfFont& font, std::uint16_t code, std::vector<std::byte>& out,
                        std::string& message);

bool replace_tag_payload(SwfFile& file, std::size_t tag_index, std::span<const std::byte> payload);

bool apply_tag_plan(SwfFile& file, const SwfTagPlan& plan, SwfTagPlanResult& out);

std::span<const std::byte> abc_payload(const SwfTag& tag) noexcept;
std::vector<SwfAbcBlock> abc_blocks(const SwfFile& file);

SwfSummary summarize(const SwfFile& file);

}  // namespace fo4::swf
