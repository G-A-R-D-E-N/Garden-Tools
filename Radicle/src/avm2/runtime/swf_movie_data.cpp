#include <fo4/avm2/swf_runtime.hpp>

#include <fo4/avm2/display.hpp>
#include <fo4/avm2/events.hpp>
#include <fo4/core/constants.hpp>
#include <fo4/swf/swf.hpp>
#include <fo4/swf/swf_display.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace fo4::avm2 {

namespace {

std::string tag_string(std::span<const std::byte> payload) {
  std::string text;
  for (const std::byte raw : payload) {
    const char character = static_cast<char>(static_cast<unsigned char>(raw));
    if (character == '\0') {
      break;
    }
    text.push_back(character);
  }
  return text;
}

double fixed_to_double(std::int32_t value) {
  return static_cast<double>(value) / 65536.0;
}

double twips_to_pixels(std::int32_t value) {
  return static_cast<double>(value) / k_twips_per_pixel;
}

SwfPlacementRow placement_row(const swf::SwfPlacement& placement) {
  SwfPlacementRow row;
  row.kind = SwfPlacementRow::Kind::Place;
  row.depth = placement.depth;
  row.move = placement.move;
  row.has_character = placement.character_id.has_value();
  row.character_id = placement.character_id.value_or(0);
  row.name = placement.name.value_or(std::string{});
  if (placement.matrix.has_value()) {
    const swf::SwfMatrix& matrix = *placement.matrix;
    row.has_matrix = true;
    row.scale_x = fixed_to_double(matrix.scale_x);
    row.scale_y = fixed_to_double(matrix.scale_y);
    row.rotate_skew0 = fixed_to_double(matrix.rotate_skew0);
    row.rotate_skew1 = fixed_to_double(matrix.rotate_skew1);
    row.translate_x = twips_to_pixels(matrix.translate_x);
    row.translate_y = twips_to_pixels(matrix.translate_y);
  }
  if (placement.color_transform.has_value()) {
    const swf::SwfColorTransform& transform = *placement.color_transform;
    row.has_color_transform = true;
    for (int channel = 0; channel < 4; ++channel) {
      row.color_multiply[channel] = static_cast<double>(transform.multiply[channel]) / 256.0;
      row.color_add[channel] = static_cast<double>(transform.add[channel]) / 256.0;
    }
  }
  if (placement.clip_depth.has_value()) {
    row.has_clip_depth = true;
    row.clip_depth = *placement.clip_depth;
  }
  if (placement.ratio.has_value()) {
    row.has_ratio = true;
    row.ratio = *placement.ratio;
  }
  if (placement.blend_mode.has_value()) {
    row.has_blend_mode = true;
    row.blend_mode = *placement.blend_mode;
  }
  if (placement.visible.has_value()) {
    row.has_visible = true;
    row.visible = *placement.visible;
  }
  if (placement.bitmap_cache.has_value()) {
    row.has_bitmap_cache = true;
    row.bitmap_cache = *placement.bitmap_cache != 0;
  }
  row.has_filters = placement.has_filter_list;
  row.filters = placement.filters;
  return row;
}

SwfCharacterBounds character_bounds_of(const swf::SwfRect& rect) {
  SwfCharacterBounds bounds;
  bounds.origin_x = twips_to_pixels(rect.x_min);
  bounds.origin_y = twips_to_pixels(rect.y_min);
  bounds.width = twips_to_pixels(rect.x_max - rect.x_min);
  bounds.height = twips_to_pixels(rect.y_max - rect.y_min);
  return bounds;
}

SwfTextFieldData text_field_of(const swf::SwfEditText& edit) {
  SwfTextFieldData field;
  field.text = edit.text;
  field.html = (edit.flags2 & 0x02u) != 0;
  field.word_wrap = (edit.flags1 & 0x40u) != 0;
  field.multiline = (edit.flags1 & 0x20u) != 0;
  field.auto_size = (edit.flags2 & 0x40u) != 0 ? TextFieldAutoSize::left : TextFieldAutoSize::none;
  field.format.font_name = edit.font_class;
  if (edit.font_id.has_value()) {
    field.format.font_id = *edit.font_id;
  }
  if (edit.font_height_twips.has_value()) {
    field.format.size = twips_to_pixels(*edit.font_height_twips);
  }
  if (edit.color.has_value()) {
    field.format.color = *edit.color & 0xFFFFFFu;
  }
  if (edit.layout.has_value()) {
    if (edit.layout->align == 1) {
      field.format.align = "right";
    } else if (edit.layout->align == 2) {
      field.format.align = "center";
    }
    field.format.left_margin = twips_to_pixels(edit.layout->left_margin);
    field.format.right_margin = twips_to_pixels(edit.layout->right_margin);
    field.format.indent = twips_to_pixels(edit.layout->indent);
    field.format.leading = twips_to_pixels(edit.layout->leading);
  }
  return field;
}

std::vector<StaticTextRecord> static_text_records_of(const swf::SwfText& text) {
  std::vector<StaticTextRecord> records;
  std::optional<std::uint16_t> font_id;
  for (const swf::SwfTextRecord& record : text.records) {
    if (record.font_id.has_value()) {
      font_id = record.font_id;
    }
    StaticTextRecord out;
    out.font_id = font_id;
    out.glyph_indexes.reserve(record.glyphs.size());
    for (const swf::SwfTextGlyph& glyph : record.glyphs) {
      out.glyph_indexes.push_back(glyph.glyph_index);
    }
    records.push_back(std::move(out));
  }
  return records;
}

void read_symbol_classes(std::span<const std::byte> payload,
                         std::map<std::uint16_t, std::string>& classes,
                         std::vector<std::pair<std::uint16_t, std::string>>& entries,
                         std::string& root_class_name) {
  if (payload.size() < 2) {
    return;
  }
  const std::size_t count = static_cast<std::size_t>(payload[0]) |
                            (static_cast<std::size_t>(payload[1]) << 8u);
  std::size_t offset = 2;
  for (std::size_t index = 0; index < count && offset + 2 <= payload.size(); ++index) {
    const std::uint16_t character = static_cast<std::uint16_t>(
        static_cast<unsigned char>(payload[offset]) |
        (static_cast<unsigned char>(payload[offset + 1]) << 8u));
    offset += 2;
    std::string name;
    while (offset < payload.size() && payload[offset] != std::byte{0}) {
      name.push_back(static_cast<char>(static_cast<unsigned char>(payload[offset])));
      ++offset;
    }
    ++offset;
    name = rendered_class_name(name);
    classes[character] = name;
    entries.emplace_back(character, name);
    if (character == 0) {
      root_class_name = name;
    }
  }
}

FontResource font_resource_of(const swf::SwfFont& swf_font) {
  FontResource font;
  font.character_id = swf_font.font_id;
  font.name = swf_font.name;
  font.units_per_em = swf_font.units_per_em;
  font.has_layout = swf_font.has_layout;
  font.glyphs.resize(swf_font.glyph_count);
  for (std::size_t index = 0; index < font.glyphs.size(); ++index) {
    font.glyphs[index].glyph_id = static_cast<std::uint16_t>(index);
    if (index < swf_font.glyph_codes.size()) {
      font.glyphs[index].code = swf_font.glyph_codes[index];
    }
    if (index < swf_font.advances.size()) {
      const double advance = swf_font.advances[index];
      /* Wide DefineFont3 glyphs exceed 32767 units in SI16; keep DefineFont2 signed advances unchanged. */
      font.glyphs[index].advance =
          (swf_font.define_font3 && advance < 0.0) ? advance + 65536.0 / swf_font.units_per_em : advance;
    }
  }
  return font;
}

SoundResource sound_resource_of(const swf::SwfTag& tag) {
  SoundResource resource;
  resource.source_id = tag.sound->sound_id;
  resource.format = tag.sound->format;
  resource.rate = tag.sound->rate;
  resource.sample_16bit = tag.sound->sample_16bit;
  resource.stereo = tag.sound->stereo;
  resource.sample_count = tag.sound->sample_count;
  resource.payload.reserve(tag.payload.size());
  for (const std::byte raw : tag.payload) {
    resource.payload.push_back(static_cast<std::uint8_t>(raw));
  }
  return resource;
}

void collect_timeline(const std::vector<swf::SwfTag>& tags, std::uint32_t declared_frames,
                      std::size_t depth, const SwfRuntimeOptions& options, SwfMovieData& data,
                      SwfTimelineRows& out) {
  std::uint32_t frame_index = 0;
  out.frames.emplace_back();
  for (const swf::SwfTag& tag : tags) {
    switch (tag.code) {
      case swf::tag::kPlaceObject:
      case swf::tag::kPlaceObject2:
      case swf::tag::kPlaceObject3: {
        if (tag.placement.has_value()) {
          out.frames[frame_index].push_back(placement_row(*tag.placement));
        }
        break;
      }
      case swf::tag::kRemoveObject:
      case swf::tag::kRemoveObject2: {
        if (tag.removal.has_value()) {
          SwfPlacementRow row;
          row.kind = SwfPlacementRow::Kind::Remove;
          row.depth = tag.removal->depth;
          out.frames[frame_index].push_back(row);
        }
        break;
      }
      case swf::tag::kShowFrame: {
        ++frame_index;
        out.frames.emplace_back();
        break;
      }
      case swf::tag::kFrameLabel: {
        TimelineFrameLabel label;
        label.name = tag_string(tag.payload);
        label.frame = frame_index + 1;
        if (!label.name.empty()) {
          out.labels.push_back(std::move(label));
        }
        break;
      }
      case swf::tag::kDefineFont2:
      case swf::tag::kDefineFont3: {
        if (tag.font.has_value()) {
          data.fonts.push_back(font_resource_of(*tag.font));
        }
        break;
      }
      case swf::tag::kDefineSound: {
        if (tag.sound.has_value()) {
          data.sounds.push_back(sound_resource_of(tag));
        }
        break;
      }
      case swf::tag::kDefineEditText: {
        if (tag.edit_text.has_value()) {
          data.text_fields[tag.edit_text->character_id] = text_field_of(*tag.edit_text);
        }
        break;
      }
      case swf::tag::kDefineText:
      case swf::tag::kDefineText2: {
        if (tag.text.has_value()) {
          data.static_texts[tag.text->character_id] = static_text_records_of(*tag.text);
        }
        break;
      }
      case swf::tag::kSymbolClass: {
        read_symbol_classes(tag.payload, data.symbol_classes, data.symbol_class_entries,
                            data.root_class_name);
        break;
      }
      case swf::tag::kDefineSprite: {
        if (!tag.sprite_id.has_value() || depth >= options.max_sprite_depth) {
          break;
        }
        SwfTimelineRows sprite_rows;
        collect_timeline(tag.children, tag.sprite_frame_count.value_or(0), depth + 1, options,
                         data, sprite_rows);
        data.sprites[*tag.sprite_id] = std::move(sprite_rows);
        break;
      }
      default:
        break;
    }
  }
  out.frame_count = std::max<std::uint32_t>(declared_frames, frame_index);
  if (out.frames.size() > out.frame_count) {
    out.frames.resize(out.frame_count);
  }
  while (out.frames.size() < out.frame_count) {
    out.frames.emplace_back();
  }
  if (out.frame_count == 0) {
    out.frame_count = 1;
    out.frames.emplace_back();
  }
}

SwfTimelineRows collect_root(const swf::SwfFile& file, const SwfRuntimeOptions& options,
                             SwfMovieData& data) {
  SwfTimelineRows rows;
  collect_timeline(file.tags, file.header.frame_count, 0, options, data, rows);
  return rows;
}

}

std::shared_ptr<SwfMovieData> read_swf_movie_data(const swf::SwfFile& file,
                                                  const SwfRuntimeOptions& options) {
  auto data = std::make_shared<SwfMovieData>();
  if (file.tags.size() > options.max_tags) {
    return nullptr;
  }
  data->frame_rate = file.header.frame_rate_fps();
  data->stage_width = twips_to_pixels(file.header.frame_size.x_max - file.header.frame_size.x_min);
  data->stage_height = twips_to_pixels(file.header.frame_size.y_max - file.header.frame_size.y_min);
  swf::SwfCharacterModel model;
  std::string message;
  if (swf::build_character_model(file, model, message)) {
    for (const swf::SwfCharacter& character : model.characters) {
      if (character.has_bounds) {
        data->character_bounds[character.character_id] = character_bounds_of(character.bounds);
      }
    }
  }
  for (const swf::SwfTag& tag : file.tags) {
    if (!tag.shape || tag.shape->records.empty()) {
      continue;
    }
    ShapeGeometry geometry = geometry_from_shape_records(tag.shape->records);
    if (!geometry.edges.empty()) {
      data->character_shapes.emplace(tag.shape->shape_id, std::move(geometry));
    }
  }
  data->root = collect_root(file, options, *data);
  return data;
}

}
