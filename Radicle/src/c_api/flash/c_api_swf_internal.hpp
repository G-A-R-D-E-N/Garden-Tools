#pragma once

#include "fo4/abc/abc.hpp"
#include "fo4/abc/opcodes.hpp"
#include "fo4/c_api_swf.h"
#include "fo4/swf/swf.hpp"
#include "fo4/swf/swf_display.hpp"
#include "fo4/swf/swf_layout.hpp"

#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace radicle_swf_detail {

struct tag_view {
  const fo4::swf::SwfTag* tag{nullptr};
  std::size_t parent{RADICLE_SWF_NO_INDEX};
  std::uint16_t sprite_id{0};
  bool inside_sprite{false};
};

struct abc_view {
  fo4::abc::AbcFile file;
  fo4::abc::AbcSummary summary;
  std::vector<std::string> method_names;  // invariant: parallel to file.methods
  std::vector<std::string> method_return_types;
  std::string name;
  std::uint32_t flags{0};
  std::size_t tag_index{0};
  std::size_t payload_size{0};
  bool parsed{false};
};

struct morph_frame {
  bool filled{false};
  double ratio{0.0};
  std::vector<fo4::swf::SwfShapeRecord> commands;
};

/* Requires a fresh set per build: a partial set must never reach a live handle. */
struct swf_views {
  fo4::swf::SwfSummary summary;
  std::vector<tag_view> tags;
  std::vector<fo4::swf::SwfSymbol> symbols;
  std::vector<fo4::swf::SwfSymbol> exports;
  std::vector<std::string> frame_labels;
  std::vector<std::size_t> frame_label_tags;
  std::vector<std::uint16_t> frame_label_sprites;
  std::vector<std::uint8_t> frame_label_inside_sprite;
  std::vector<abc_view> abcs;
};

/* Invariant: every frame-list handle shares one state, so the revision outlives the movie handle. */
struct revision_state {
  std::uint64_t revision{0};
};

/* Invariant: one build per movie revision; a refusal is cached with its message. */
struct character_cache {
  bool built{false};
  fo4::swf::SwfCharacterModel model;
  std::string message;
};

}  // namespace radicle_swf_detail

struct radicle_swf {
  fo4::swf::SwfFile file;
  fo4::swf::SwfSummary summary;
  bool declared_length_matches{true};
  std::shared_ptr<radicle_swf_detail::revision_state> revision{
      std::make_shared<radicle_swf_detail::revision_state>()};
  std::vector<radicle_swf_detail::tag_view> tags;
  std::vector<fo4::swf::SwfSymbol> symbols;
  std::vector<fo4::swf::SwfSymbol> exports;
  std::vector<std::string> frame_labels;
  std::vector<std::size_t> frame_label_tags;
  std::vector<std::uint16_t> frame_label_sprites;
  std::vector<std::uint8_t> frame_label_inside_sprite;
  std::vector<radicle_swf_detail::abc_view> abcs;
  mutable std::vector<radicle_swf_detail::morph_frame> morph_frames;
  mutable radicle_swf_detail::character_cache characters;
};

struct radicle_swf_history {
  fo4::swf::SwfEditHistory history;
};

namespace radicle_swf_detail {

/* Requires `out` to be a fresh set; the handle must stay untouched when this throws. */
void build_views(const fo4::swf::SwfFile& file, swf_views& out);

/* Invariant: the installed views must describe the file the handle already holds. */
void install_views(radicle_swf& swf, swf_views&& views);

/* Every cached view holds pointers into file.tags, so a mutation must rebuild them before any getter runs. */
void rebuild_views(radicle_swf& swf);

/* Invariant: the buffer carries a trailing NUL that *out_size does not count; nullptr means malloc failed and *out_size is untouched. */
std::uint8_t* copy_text(std::string_view text, std::size_t* out_size);
/* Constraint: the strings point into source, so a caller whose source is a temporary must repoint them at storage that outlives it. */
inline void fill_layout_text(const fo4::swf::SwfLayoutText& source, radicle_swf_layout_text& out) {
  if (source.font_id) {
    out.has_font_id = 1;
    out.font_id = *source.font_id;
  }
  if (source.font_height) {
    out.has_font_height = 1;
    out.font_height = *source.font_height;
  }
  if (source.color) {
    out.has_color = 1;
    out.color = *source.color;
  }
  if (source.has_layout) {
    out.has_layout = 1;
    out.align = source.align;
    out.left_margin = source.left_margin;
    out.right_margin = source.right_margin;
    out.indent = source.indent;
    out.leading = source.leading;
  }
  out.multiline = source.multiline ? 1 : 0;
  out.word_wrap = source.word_wrap ? 1 : 0;
  out.auto_size = source.auto_size ? 1 : 0;
  out.html = source.html ? 1 : 0;
  out.border = source.border ? 1 : 0;
  out.variable = source.variable.c_str();
  out.text = source.text.c_str();
  out.has_font_class = source.has_font_class ? 1 : 0;
  out.font_class = source.font_class.c_str();
}

/* Requires the payload pointer whenever the size is not zero, and a size the tag length field can hold. */
inline bool payload_ok(const std::uint8_t* payload, std::size_t size) {
  return (payload != nullptr || size == 0) && size <= std::numeric_limits<std::uint32_t>::max();
}

inline std::vector<std::byte> copy_payload(const std::uint8_t* payload, std::size_t size) {
  if (size == 0) return {};
  return std::vector<std::byte>(reinterpret_cast<const std::byte*>(payload),
                                reinterpret_cast<const std::byte*>(payload) + size);
}

// Constraint: a flat index from radicle_swf_tag_at must map to the top-level position a plan holds.
bool top_level_position(const fo4::swf::SwfFile& file, std::size_t flat, std::size_t& out);
// Constraint: out[k] must be the flat index radicle_swf_tag_at reports for tag k of timeline_id, where 0 is the root.
bool timeline_flat_indices(const fo4::swf::SwfFile& file, std::uint16_t timeline_id, std::vector<std::size_t>& out);

}  // namespace radicle_swf_detail
