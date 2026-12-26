#include "swf_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <utility>

namespace fo4::swf::detail {

namespace {

bool decode_text_records(std::span<const std::byte> data, std::size_t offset, bool rgba,
                         unsigned glyph_bits, unsigned advance_bits, SwfText& out) noexcept {
  std::size_t position = offset;
  while (position < data.size()) {
    const auto flags = byte_at(data, position);
    ++position;
    if (flags == 0) {
      out.record_count = out.records.size();
      out.glyph_count = 0;
      for (const auto& record : out.records) {
        out.glyph_count += record.glyphs.size();
      }
      return true;
    }
    if ((flags & 0x80u) == 0) {
      return false;
    }
    SwfTextRecord record;
    SwfReader reader(data, position);
    if ((flags & 0x08u) != 0) {
      std::uint16_t font_id = 0;
      if (!reader.read_u16(font_id)) {
        return false;
      }
      record.font_id = font_id;
    }
    if ((flags & 0x04u) != 0) {
      std::uint8_t red = 0;
      std::uint8_t green = 0;
      std::uint8_t blue = 0;
      std::uint8_t alpha = 0xFFu;
      if (!reader.read_u8(red) || !reader.read_u8(green) || !reader.read_u8(blue) ||
          (rgba && !reader.read_u8(alpha))) {
        return false;
      }
      record.color = (static_cast<std::uint32_t>(alpha) << 24) |
                     (static_cast<std::uint32_t>(red) << 16) |
                     (static_cast<std::uint32_t>(green) << 8) | static_cast<std::uint32_t>(blue);
    }
    if ((flags & 0x01u) != 0) {
      std::int16_t x_offset = 0;
      if (!reader.read_s16(x_offset)) {
        return false;
      }
      record.x_offset = x_offset;
    }
    if ((flags & 0x02u) != 0) {
      std::int16_t y_offset = 0;
      if (!reader.read_s16(y_offset)) {
        return false;
      }
      record.y_offset = y_offset;
    }
    if ((flags & 0x08u) != 0) {
      std::uint16_t height = 0;
      if (!reader.read_u16(height)) {
        return false;
      }
      record.height = height;
    }
    std::uint8_t glyph_total = 0;
    if (!reader.read_u8(glyph_total)) {
      return false;
    }
    BitReader bits(data, reader.position() * 8);
    for (std::size_t index = 0; index < static_cast<std::size_t>(glyph_total); ++index) {
      std::uint32_t glyph_index = 0;
      std::int32_t advance = 0;
      if (!bits.read_unsigned(glyph_bits, glyph_index) ||
          !bits.read_signed(advance_bits, advance)) {
        return false;
      }
      record.glyphs.push_back(SwfTextGlyph{glyph_index, advance});
    }
    position = bits.byte_position();
    out.records.push_back(std::move(record));
  }
  return false;
}

bool read_font_code(SwfReader& reader, bool wide, std::uint16_t& code) {
  if (wide) {
    return reader.read_u16(code);
  }
  std::uint8_t narrow = 0;
  if (!reader.read_u8(narrow)) {
    return false;
  }
  code = narrow;
  return true;
}

bool read_font_offset(SwfReader& reader, bool wide, std::uint32_t& offset) {
  if (wide) {
    return reader.read_u32(offset);
  }
  std::uint16_t narrow = 0;
  if (!reader.read_u16(narrow)) {
    return false;
  }
  offset = narrow;
  return true;
}

SwfStatus decode_define_font(std::span<const std::byte> data, SwfTag& out_tag) {
  SwfReader reader(data, 0);
  SwfFont font;
  std::uint16_t first_offset = 0;
  if (!reader.read_u16(font.font_id) || !reader.read_u16(first_offset) ||
      (first_offset % 2u) != 0) {
    return SwfStatus::malformed_tag;
  }
  font.glyph_count = static_cast<std::uint32_t>(first_offset / 2u);
  if (reader.remaining() < static_cast<std::size_t>(font.glyph_count) * 2u) {
    return SwfStatus::malformed_tag;
  }
  for (std::uint32_t index = 0; index < font.glyph_count; ++index) {
    std::uint16_t offset = first_offset;
    if (index != 0 && !reader.read_u16(offset)) {
      return SwfStatus::malformed_tag;
    }
    font.glyph_offsets.push_back(offset);
  }
  read_glyph_shapes(data, 2, font);
  out_tag.font = font;
  return SwfStatus::ok;
}

bool decode_font_layout(std::span<const std::byte> data, std::size_t offset,
                        std::uint32_t glyph_count, SwfFont& font) {
  SwfReader layout_reader(data, offset);
  if (!layout_reader.read_u16(font.ascent) || !layout_reader.read_u16(font.descent) ||
      !layout_reader.read_s16(font.leading)) {
    return false;
  }
  font.units_per_em = font.define_font3 ? 20480u : 1024u;
  font.advances.resize(glyph_count);
  for (std::uint32_t index = 0; index < glyph_count; ++index) {
    std::int16_t advance = 0;
    if (!layout_reader.read_s16(advance)) {
      return false;
    }
    font.advances[index] =
        static_cast<double>(advance) / static_cast<double>(font.units_per_em);
  }
  std::size_t bounds_position = layout_reader.position();
  for (std::uint32_t index = 0; index < glyph_count; ++index) {
    SwfRect rect;
    std::size_t next = 0;
    if (!read_rect(data, bounds_position, rect, next)) {
      return false;
    }
    font.glyph_bounds.push_back(rect);
    bounds_position = next;
  }
  SwfReader kerning_reader(data, bounds_position);
  std::uint16_t kerning_count = 0;
  if (!kerning_reader.read_u16(kerning_count)) {
    return false;
  }
  for (std::uint16_t index = 0; index < kerning_count; ++index) {
    SwfKerning pair;
    if (!read_font_code(kerning_reader, font.wide_codes, pair.code1) ||
        !read_font_code(kerning_reader, font.wide_codes, pair.code2) ||
        !kerning_reader.read_s16(pair.adjustment)) {
      return false;
    }
    font.kerning.push_back(pair);
  }
  return true;
}

SwfStatus decode_define_font2_or_3(std::span<const std::byte> data, bool is_font3,
                                   SwfTag& out_tag) {
  SwfReader reader(data, 0);
  SwfFont font;
  font.define_font3 = is_font3;
  std::uint8_t name_length = 0;
  std::uint16_t glyph_count = 0;
  if (!reader.read_u16(font.font_id) || !reader.read_u8(font.flags) ||
      !reader.read_u8(font.language) || !reader.read_u8(name_length) ||
      reader.remaining() < static_cast<std::size_t>(name_length)) {
    return SwfStatus::malformed_tag;
  }
  if (name_length != 0) {
    font.name.assign(reinterpret_cast<const char*>(data.data() + reader.position()), name_length);
    reader.skip(name_length);
  }
  if (!reader.read_u16(glyph_count)) {
    return SwfStatus::malformed_tag;
  }
  font.glyph_count = glyph_count;
  font.wide_offsets = (font.flags & 0x08u) != 0;
  font.wide_codes = font.define_font3 || (font.flags & 0x04u) != 0;
  font.has_layout = (font.flags & 0x80u) != 0;
  const std::size_t offset_table_start = reader.position();
  font.glyph_offsets.resize(glyph_count);
  for (std::uint32_t index = 0; index < glyph_count; ++index) {
    if (!read_font_offset(reader, font.wide_offsets, font.glyph_offsets[index])) {
      return SwfStatus::malformed_tag;
    }
  }
  std::uint32_t code_table_offset = 0;
  if (!read_font_offset(reader, font.wide_offsets, code_table_offset)) {
    return SwfStatus::malformed_tag;
  }
  read_glyph_shapes(data, offset_table_start, font);
  const std::size_t code_table_absolute = offset_table_start + code_table_offset;
  if (code_table_absolute < reader.position() || code_table_absolute > data.size()) {
    return SwfStatus::malformed_tag;
  }
  SwfReader codes_reader(data, code_table_absolute);
  font.glyph_codes.resize(glyph_count);
  for (std::uint32_t index = 0; index < glyph_count; ++index) {
    if (!read_font_code(codes_reader, font.wide_codes, font.glyph_codes[index])) {
      return SwfStatus::malformed_tag;
    }
  }
  if (font.has_layout && !decode_font_layout(data, codes_reader.position(), glyph_count, font)) {
    return SwfStatus::malformed_tag;
  }
  out_tag.font = font;
  return SwfStatus::ok;
}

SwfStatus decode_define_font4(std::span<const std::byte> data, SwfTag& out_tag) {
  SwfReader reader(data, 0);
  SwfFont4 font4;
  if (!reader.read_u16(font4.font_id) || !reader.read_u8(font4.flags) ||
      !reader.read_zstring(font4.name)) {
    return SwfStatus::malformed_tag;
  }
  font4.has_font_data = (font4.flags & 0x04u) != 0;
  font4.italic = (font4.flags & 0x02u) != 0;
  font4.bold = (font4.flags & 0x01u) != 0;
  font4.font_data_offset = reader.position();
  if (font4.has_font_data) {
    if (reader.remaining() == 0) {
      return SwfStatus::malformed_tag;
    }
    font4.font_data_size = reader.remaining();
    font4.font_data.assign(data.begin() + static_cast<std::ptrdiff_t>(reader.position()),
                           data.end());
  } else {
    font4.font_data_size = 0;
  }
  out_tag.font4 = std::move(font4);
  return SwfStatus::ok;
}

SwfStatus decode_define_text(std::span<const std::byte> data, bool rgba, SwfTag& out_tag) {
  SwfReader reader(data, 0);
  SwfText text;
  std::size_t bounds_next = 0;
  std::uint8_t glyph_bits = 0;
  std::uint8_t advance_bits = 0;
  if (!reader.read_u16(text.character_id) ||
      !read_rect(data, reader.position(), text.bounds, bounds_next)) {
    return SwfStatus::malformed_tag;
  }
  BitReader matrix_bits(data, bounds_next * 8);
  if (!read_matrix(matrix_bits, text.matrix)) {
    return SwfStatus::malformed_tag;
  }
  SwfReader after_matrix(data, matrix_bits.byte_position());
  if (!after_matrix.read_u8(glyph_bits) || !after_matrix.read_u8(advance_bits) ||
      !decode_text_records(data, after_matrix.position(), rgba, glyph_bits, advance_bits, text)) {
    return SwfStatus::malformed_tag;
  }
  out_tag.text = text;
  return SwfStatus::ok;
}

}  // namespace

SwfStatus decode_text_tag(std::span<const std::byte> data, SwfTag& out_tag) {
  switch (out_tag.code) {
    case tag::kDefineFont:
      return decode_define_font(data, out_tag);
    case tag::kDefineFont2:
    case tag::kDefineFont3:
      return decode_define_font2_or_3(data, out_tag.code == tag::kDefineFont3, out_tag);
    case tag::kDefineFont4:
      return decode_define_font4(data, out_tag);
    case tag::kDefineText:
    case tag::kDefineText2:
      return decode_define_text(data, out_tag.code == tag::kDefineText2, out_tag);
    default:
      return SwfStatus::ok;
  }
}

}  // namespace fo4::swf::detail
