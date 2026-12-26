#pragma once

#include <fo4/swf/swf.hpp>

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <vector>

namespace fo4::swf_test_helpers {

inline std::vector<std::byte> bytes_of(std::initializer_list<unsigned> values) {
  std::vector<std::byte> out;
  out.reserve(values.size());
  for (const unsigned value : values) {
    out.push_back(static_cast<std::byte>(value));
  }
  return out;
}

inline fo4::swf::SwfShapeRecord move_to(std::int32_t x, std::int32_t y) {
  fo4::swf::SwfShapeRecord record{fo4::swf::SwfShapeRecordKind::move};
  record.x = x;
  record.y = y;
  return record;
}

inline fo4::swf::SwfShapeRecord line_by(std::int32_t dx, std::int32_t dy) {
  fo4::swf::SwfShapeRecord record{fo4::swf::SwfShapeRecordKind::straight_edge};
  record.x = dx;
  record.y = dy;
  return record;
}

inline fo4::swf::SwfShapeRecord style_change(std::uint16_t fill0, std::uint16_t fill1,
                                             std::uint16_t line) {
  fo4::swf::SwfShapeRecord record{fo4::swf::SwfShapeRecordKind::style_change};
  record.fill0 = fill0;
  record.fill1 = fill1;
  record.line = line;
  record.has_fill0 = true;
  record.has_fill1 = true;
  record.has_line = true;
  return record;
}

inline fo4::swf::SwfTag square_glyph_font_tag(std::uint16_t font_id, std::int32_t side) {
  fo4::swf::SwfFont font;
  font.font_id = font_id;
  fo4::swf::SwfGlyph glyph;
  glyph.records = {move_to(0, 0), style_change(1, 0, 0), line_by(side, 0),
                   line_by(0, side), line_by(-side, 0), line_by(0, -side)};
  font.glyphs.push_back(glyph);
  fo4::swf::SwfTag tag;
  tag.font = font;
  return tag;
}

} // namespace fo4::swf_test_helpers
