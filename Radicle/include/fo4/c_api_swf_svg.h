#pragma once

#include "fo4/c_api.h"
#include "fo4/c_api_swf.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef struct radicle_swf_glyph_svg_params {
  double size;                 /* pixels per em; must be finite and above 0 */
  double advance_em;           /* read only when has_advance_em is 1; must be finite */
  uint8_t has_advance_em;
} radicle_swf_glyph_svg_params;

typedef struct radicle_swf_glyph_svg_info {
  double advance;              /* pixels at size: advance_em * size when the caller gave one, else the outline midpoint */
  double ascent;               /* pixels at size */
  uint8_t* text;               /* malloc'd NUL-terminated UTF-8 SVG document, released with radicle_free_bytes */
  size_t text_size;            /* bytes before the NUL */
} radicle_swf_glyph_svg_info;

/* The tag index must name a decoded DefineFont, DefineFont2 or DefineFont3 with a layout; any other tag, a font without a layout, a glyph past the table and a glyph whose outline has no drawn area are NOT_FOUND. A size that is not finite and above 0, or a non-finite advance_em, is INVALID_ARGUMENT. Returns the glyph as a white even-odd SVG document sized to its outline bounds at size pixels per em. */
RADICLE_API radicle_status radicle_swf_font_glyph_svg(const radicle_swf* swf, size_t index, size_t glyph,
                                                      const radicle_swf_glyph_svg_params* params,
                                                      radicle_swf_glyph_svg_info* out_info);

/* Invariant: svg is a radicle_swf_shape_svg document and svg_size its byte count; a null svg needs size 0. Scales the stroked paths to the given pixel scales and rewrites the viewBox, width and height to the new stroke bounds. *out_rescaled is 0 and the text is the input unchanged when the scales are within 5 percent of each other or below 0.01, the document has no unfilled stroke or a path the bounds cannot follow. Returns malloc'd NUL-terminated UTF-8 text released with radicle_free_bytes. */
RADICLE_API radicle_status radicle_swf_svg_rescale_stroked(const uint8_t* svg, size_t svg_size, double scale_x,
                                                           double scale_y, uint8_t* out_rescaled,
                                                           uint8_t** out_text, size_t* out_size);

typedef struct radicle_swf_svg_pad_info {
  uint8_t padded;              /* 0 when the document has no usable viewBox; every other field is then 0 */
  double origin_x;             /* viewBox origin after padding */
  double origin_y;
  double original_width;       /* viewBox size before padding */
  double original_height;
  double pad;                  /* margin applied on each side, never negative */
} radicle_swf_svg_pad_info;

/* Invariant: svg is a radicle_swf_shape_svg document and svg_size its byte count; a null svg needs size 0. Grows the viewBox by margin on each side, rounds its size up to whole pixels and rewrites width and height to match. A margin that is not finite or exceeds 1e9 is INVALID_ARGUMENT. The text is the input unchanged when padded is 0. Returns malloc'd NUL-terminated UTF-8 text released with radicle_free_bytes. */
RADICLE_API radicle_status radicle_swf_svg_pad(const uint8_t* svg, size_t svg_size, double margin,
                                               radicle_swf_svg_pad_info* out_info, uint8_t** out_text,
                                               size_t* out_size);

typedef struct radicle_swf_edit_text_decoded {
  uint16_t character_id;
  radicle_swf_rect bounds;     /* twips */
  radicle_swf_layout_text text;  /* strings are borrowed from the handle: valid until the swf is closed or edited */
} radicle_swf_edit_text_decoded;

/* Must refuse a character that is not a decoded DefineEditText with NOT_FOUND. Reports the same facts a layout row carries for that field. */
RADICLE_API radicle_status radicle_swf_edit_text_decoded_by_id(const radicle_swf* swf, uint16_t character_id,
                                                               radicle_swf_edit_text_decoded* out_edit);

#ifdef __cplusplus
}
#endif
