#include "fo4/swf/swf_display.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>
#include "fo4/swf/swf_layout.hpp"
#include "fo4/core/constants.hpp"
#include "swf_internal.hpp"
#include <bit>
#include <cmath>
#include <limits>
#include <optional>
#include <span>
#include <tuple>

namespace fo4::swf {

namespace {

// Constraint: a raw character tag must start with its little-endian UI16 id.
bool leading_id(const SwfTag& tag, std::uint16_t& out, std::string& message) {
  if (tag.payload.size() < 2) {
    message = "tag " + std::to_string(tag.code) + " carries a character but no character id";
    return false;
  }
  out = static_cast<std::uint16_t>(std::to_integer<std::uint16_t>(tag.payload[0]) |
                                   (std::to_integer<std::uint16_t>(tag.payload[1]) << 8));
  return true;
}

// Constraint: one id must name one definition, so a repeated id is a refusal rather than a merge.
bool add_character(SwfCharacterModel& model, std::map<std::uint16_t, std::size_t>& by_id,
                   SwfCharacter character, std::string& message) {
  const auto existing = by_id.find(character.character_id);
  if (existing != by_id.end()) {
    message = "character id " + std::to_string(character.character_id) + " is defined twice (tags " +
              std::to_string(model.characters[existing->second].tag_index) + " and " +
              std::to_string(character.tag_index) + ")";
    return false;
  }
  by_id.emplace(character.character_id, model.characters.size());
  model.characters.push_back(std::move(character));
  return true;
}

// Constraint: a name-table entry for no defined character must name nothing, never refuse the model.
void apply_name(SwfCharacterModel& model, const std::map<std::uint16_t, std::size_t>& by_id,
                const SwfSymbol& symbol, bool overwrite) {
  const auto found = by_id.find(symbol.tag_id);
  if (found == by_id.end()) {
    return;
  }
  SwfCharacter& character = model.characters[found->second];
  if (overwrite || character.name.empty()) {
    character.name = symbol.name;
  }
}

// Constraint: the model must be cleared and marked refused together so a caller never sees a partial map.
bool refuse(SwfCharacterModel& model, std::string& message, std::string text) {
  model.refused = true;
  model.characters.clear();
  message = std::move(text);
  model.message = message;
  return false;
}

bool extract_shape_or_bitmap(const SwfTag& tag, std::size_t index, SwfCharacter& character,
                             bool& defined, std::string& message) {
  switch (tag.code) {
    case tag::kDefineShape:
    case tag::kDefineShape2:
    case tag::kDefineShape3:
    case tag::kDefineShape4:
      if (!tag.shape) {
        message = "shape tag " + std::to_string(index) + " did not decode";
        return false;
      }
      character.character_id = tag.shape->shape_id;
      character.kind = SwfCharacterKind::shape;
      character.has_bounds = true;
      character.bounds = tag.shape->bounds;
      defined = true;
      return true;
    case tag::kDefineMorphShape:
    case tag::kDefineMorphShape2:
      if (!tag.morph_shape) {
        message = "morph tag " + std::to_string(index) + " did not decode";
        return false;
      }
      character.character_id = tag.morph_shape->character_id;
      character.kind = SwfCharacterKind::morph;
      character.has_bounds = true;
      character.bounds = tag.morph_shape->start_bounds;
      defined = true;
      return true;
    case tag::kDefineBitsLossless:
    case tag::kDefineBitsLossless2:
      if (!tag.bitmap) {
        message = "bitmap tag " + std::to_string(index) + " did not decode";
        return false;
      }
      character.character_id = tag.bitmap->character_id;
      character.kind = SwfCharacterKind::bitmap;
      character.has_bitmap_size = true;
      character.bitmap_width = tag.bitmap->width;
      character.bitmap_height = tag.bitmap->height;
      defined = true;
      return true;
    case tag::kDefineBits:
    case tag::kDefineBitsJpeg2:
    case tag::kDefineBitsJpeg3:
    case tag::kDefineBitsJpeg4:
      if (!tag.jpeg) {
        message = "jpeg tag " + std::to_string(index) + " did not decode";
        return false;
      }
      character.character_id = tag.jpeg->character_id;
      character.kind = SwfCharacterKind::bitmap;
      defined = true;
      return true;
    default:
      return true;
  }
}

bool extract_text_or_media(const SwfTag& tag, std::size_t index, SwfCharacter& character,
                           bool& defined, std::string& message) {
  switch (tag.code) {
    case tag::kDefineText:
    case tag::kDefineText2:
      if (!tag.text) {
        message = "text tag " + std::to_string(index) + " did not decode";
        return false;
      }
      character.character_id = tag.text->character_id;
      character.kind = SwfCharacterKind::text;
      character.has_bounds = true;
      character.bounds = tag.text->bounds;
      defined = true;
      return true;
    case tag::kDefineEditText:
      if (!tag.edit_text) {
        message = "edit-text tag " + std::to_string(index) + " did not decode";
        return false;
      }
      character.character_id = tag.edit_text->character_id;
      character.kind = SwfCharacterKind::edit_text;
      character.has_bounds = true;
      character.bounds = tag.edit_text->bounds;
      defined = true;
      return true;
    case tag::kDefineFont:
    case tag::kDefineFont2:
    case tag::kDefineFont3:
      if (!tag.font) {
        message = "font tag " + std::to_string(index) + " did not decode";
        return false;
      }
      character.character_id = tag.font->font_id;
      character.kind = SwfCharacterKind::font;
      defined = true;
      return true;
    case tag::kDefineFont4:
      if (!tag.font4) {
        message = "font tag " + std::to_string(index) + " did not decode";
        return false;
      }
      character.character_id = tag.font4->font_id;
      character.kind = SwfCharacterKind::font;
      defined = true;
      return true;
    case tag::kDefineSprite:
      if (!tag.sprite_id) {
        message = "sprite tag " + std::to_string(index) + " did not decode";
        return false;
      }
      character.character_id = *tag.sprite_id;
      character.kind = SwfCharacterKind::sprite;
      defined = true;
      return true;
    case tag::kDefineButton:
    case tag::kDefineButton2:
      if (!leading_id(tag, character.character_id, message)) {
        return false;
      }
      character.kind = SwfCharacterKind::button;
      defined = true;
      return true;
    case tag::kDefineSound:
      if (!tag.sound) {
        message = "sound tag " + std::to_string(index) + " did not decode";
        return false;
      }
      character.character_id = tag.sound->sound_id;
      character.kind = SwfCharacterKind::sound;
      defined = true;
      return true;
    case tag::kDefineVideoStream:
      if (!leading_id(tag, character.character_id, message)) {
        return false;
      }
      character.kind = SwfCharacterKind::video;
      defined = true;
      return true;
    default:
      return true;
  }
}

bool add_imported_characters(const SwfTag& tag, std::size_t index, SwfCharacterModel& out,
                             std::map<std::uint16_t, std::size_t>& by_id, std::string& message) {
  if (!tag.imports) {
    message = "import tag " + std::to_string(index) + " did not decode";
    return false;
  }
  for (const SwfSymbol& symbol : tag.imports->symbols) {
    SwfCharacter imported;
    imported.character_id = symbol.tag_id;
    imported.kind = SwfCharacterKind::imported;
    imported.tag_index = index;
    imported.imported_from = tag.imports->source_movie;
    imported.imported_name = symbol.name;
    if (!add_character(out, by_id, std::move(imported), message)) {
      return false;
    }
  }
  return true;
}

void apply_character_names(const SwfFile& file, SwfCharacterModel& out,
                           const std::map<std::uint16_t, std::size_t>& by_id) {
  for (const SwfTag& tag : file.tags) {
    if (!tag.symbols) {
      continue;
    }
    for (const SwfSymbol& symbol : *tag.symbols) {
      apply_name(out, by_id, symbol, true);
    }
  }
  for (const SwfTag& tag : file.tags) {
    if (!tag.exports) {
      continue;
    }
    for (const SwfSymbol& symbol : *tag.exports) {
      apply_name(out, by_id, symbol, false);
    }
  }
}

}  // namespace

bool build_character_model(const SwfFile& file, SwfCharacterModel& out, std::string& message) {
  out = {};
  message.clear();
  std::map<std::uint16_t, std::size_t> by_id;

  for (std::size_t index = 0; index < file.tags.size(); ++index) {
    const SwfTag& tag = file.tags[index];
    if (tag.code == tag::kImportAssets || tag.code == tag::kImportAssets2) {
      if (!add_imported_characters(tag, index, out, by_id, message)) {
        return refuse(out, message, message);
      }
      continue;
    }
    SwfCharacter character;
    character.tag_index = index;
    bool defined = false;
    if (!extract_shape_or_bitmap(tag, index, character, defined, message) ||
        (!defined && !extract_text_or_media(tag, index, character, defined, message))) {
      return refuse(out, message, message);
    }
    if (defined && !add_character(out, by_id, std::move(character), message)) {
      return refuse(out, message, message);
    }
  }

  apply_character_names(file, out, by_id);
  std::sort(out.characters.begin(), out.characters.end(),
            [](const SwfCharacter& left, const SwfCharacter& right) {
              return left.character_id < right.character_id;
            });
  return true;
}

const SwfCharacter* find_character(const SwfCharacterModel& model,
                                   std::uint16_t character_id) noexcept {
  const auto found = std::find_if(model.characters.begin(), model.characters.end(),
                                  [character_id](const SwfCharacter& character) {
                                    return character.character_id == character_id;
                                  });
  return found == model.characters.end() ? nullptr : &*found;
}

const SwfScalingGrid* find_scaling_grid(const SwfFile& file, std::uint16_t character_id) noexcept {
  const SwfScalingGrid* found = nullptr;
  for (const SwfTag& tag : file.tags) {
    if (tag.scaling_grid && tag.scaling_grid->character_id == character_id) {
      found = &*tag.scaling_grid;
    }
  }
  return found;
}

}  // namespace fo4::swf

namespace fo4::swf {

namespace {

// Constraint: a negative value must use one bit more than its magnitude's complement.
unsigned signed_bits(std::int32_t value) noexcept {
  if (value == 0) {
    return 0;
  }
  const auto magnitude =
      value < 0 ? static_cast<std::uint32_t>(~value) : static_cast<std::uint32_t>(value);
  return 33u - static_cast<unsigned>(std::countl_zero(magnitude));
}

bool quantize(double value, double scale, std::int32_t& out) noexcept {
  const double scaled = std::round(value * scale);
  if (!std::isfinite(scaled) || scaled < -2147483648.0 || scaled > 2147483647.0) {
    return false;
  }
  out = static_cast<std::int32_t>(scaled);
  return true;
}

}  // namespace

bool matrix_from_transform(const SwfTransform& transform, SwfMatrix& out) noexcept {
  SwfMatrix matrix;
  if (!quantize(transform.scale_x, 65536.0, matrix.scale_x) ||
      !quantize(transform.scale_y, 65536.0, matrix.scale_y) ||
      !quantize(transform.rotate_skew0, 65536.0, matrix.rotate_skew0) ||
      !quantize(transform.rotate_skew1, 65536.0, matrix.rotate_skew1) ||
      !quantize(transform.translate_x, k_twips_per_pixel, matrix.translate_x) ||
      !quantize(transform.translate_y, k_twips_per_pixel, matrix.translate_y)) {
    return false;
  }
  out = matrix;
  return true;
}

// Constraint: flags and widths must be minimal, so an unchanged matrix keeps its bytes.
bool encode_matrix_fields(const SwfMatrix& matrix, std::vector<std::byte>& out) {
  const bool has_scale = matrix.scale_x != 0x10000 || matrix.scale_y != 0x10000;
  const bool has_rotate = matrix.rotate_skew0 != 0 || matrix.rotate_skew1 != 0;
  std::vector<std::byte> bytes;
  BitWriter writer(bytes);
  writer.write_bits(has_scale ? 1u : 0u, 1);
  if (has_scale) {
    unsigned bits = std::max(signed_bits(matrix.scale_x), signed_bits(matrix.scale_y));
    if (bits == 0) {
      bits = 1;
    }
    if (bits > 31) {
      return false;
    }
    writer.write_bits(bits, 5);
    writer.write_bits(static_cast<std::uint32_t>(matrix.scale_x), bits);
    writer.write_bits(static_cast<std::uint32_t>(matrix.scale_y), bits);
  }
  writer.write_bits(has_rotate ? 1u : 0u, 1);
  if (has_rotate) {
    unsigned bits = std::max(signed_bits(matrix.rotate_skew0), signed_bits(matrix.rotate_skew1));
    if (bits == 0) {
      bits = 1;
    }
    if (bits > 31) {
      return false;
    }
    writer.write_bits(bits, 5);
    writer.write_bits(static_cast<std::uint32_t>(matrix.rotate_skew0), bits);
    writer.write_bits(static_cast<std::uint32_t>(matrix.rotate_skew1), bits);
  }
  const unsigned bits = std::max(signed_bits(matrix.translate_x), signed_bits(matrix.translate_y));
  if (bits > 31) {
    return false;
  }
  writer.write_bits(bits, 5);
  if (bits != 0) {
    writer.write_bits(static_cast<std::uint32_t>(matrix.translate_x), bits);
    writer.write_bits(static_cast<std::uint32_t>(matrix.translate_y), bits);
  }
  writer.align();
  out = std::move(bytes);
  return true;
}

bool append_tag(std::vector<std::byte>& out, const SwfTag& tag, std::span<const std::byte> payload) {
  if (payload.size() > std::numeric_limits<std::uint32_t>::max()) {
    return false;
  }
  const auto length = static_cast<std::uint32_t>(payload.size());
  const auto code = static_cast<std::uint16_t>((tag.code & 0x3FFu) << 6);
  if (tag.long_header || length >= 0x3Fu) {
    const auto header = static_cast<std::uint16_t>(code | 0x3Fu);
    out.push_back(static_cast<std::byte>(header & 0xFFu));
    out.push_back(static_cast<std::byte>(header >> 8));
    for (unsigned byte = 0; byte < 4; ++byte) {
      out.push_back(static_cast<std::byte>((length >> (8 * byte)) & 0xFFu));
    }
  } else {
    const auto header = static_cast<std::uint16_t>(code | (length & 0x3Fu));
    out.push_back(static_cast<std::byte>(header & 0xFFu));
    out.push_back(static_cast<std::byte>(header >> 8));
  }
  out.insert(out.end(), payload.begin(), payload.end());
  return true;
}

namespace {

// Constraint: the rebuilt body must keep the id, the frame count and every child header.
bool assemble_sprite_body(const SwfTag& sprite,
                          const std::map<std::size_t, std::vector<std::byte>>& replaced,
                          std::vector<std::byte>& out) {
  if (!sprite.sprite_id.has_value() || !sprite.sprite_frame_count.has_value()) {
    return false;
  }
  out.clear();
  out.push_back(static_cast<std::byte>(*sprite.sprite_id & 0xFFu));
  out.push_back(static_cast<std::byte>((*sprite.sprite_id >> 8) & 0xFFu));
  out.push_back(static_cast<std::byte>(*sprite.sprite_frame_count & 0xFFu));
  out.push_back(static_cast<std::byte>((*sprite.sprite_frame_count >> 8) & 0xFFu));
  for (std::size_t index = 0; index < sprite.children.size(); ++index) {
    const SwfTag& child = sprite.children[index];
    const auto found = replaced.find(index);
    const std::span<const std::byte> payload =
        found == replaced.end() ? std::span<const std::byte>(child.payload)
                                : std::span<const std::byte>(found->second);
    if (!append_tag(out, child, payload)) {
      return false;
    }
  }
  return true;
}

}  // namespace

// Precondition: the unedited rebuild must equal the body, so an edit cannot drop bytes it does not explain.
bool rebuild_sprite_payload(const SwfTag& sprite,
                            const std::map<std::size_t, std::vector<std::byte>>& replaced,
                            std::vector<std::byte>& out) {
  std::vector<std::byte> base;
  if (!assemble_sprite_body(sprite, {}, base) || base != sprite.payload) {
    return false;
  }
  return assemble_sprite_body(sprite, replaced, out);
}

// Constraint: the caller passes an already quantized MATRIX so an edit cannot re-round itself.
bool splice_matrix(std::uint16_t tag_code, std::span<const std::byte> body, const SwfMatrix& matrix,
                   std::vector<std::byte>& out) {
  SwfMatrixSpan span;
  if (!placement_matrix_span(tag_code, body, span)) {
    return false;
  }
  std::vector<std::byte> encoded;
  if (!encode_matrix_fields(matrix, encoded)) {
    return false;
  }
  out.clear();
  out.reserve(body.size() - (span.end - span.begin) + encoded.size());
  out.insert(out.end(), body.begin(), body.begin() + static_cast<std::ptrdiff_t>(span.begin));
  out.insert(out.end(), encoded.begin(), encoded.end());
  out.insert(out.end(), body.begin() + static_cast<std::ptrdiff_t>(span.end), body.end());
  return true;
}

bool placement_matrix_span(std::uint16_t tag_code, std::span<const std::byte> body,
                           SwfMatrixSpan& out) {
  std::size_t start = 0;
  if (tag_code == tag::kPlaceObject) {
    // MATRIX offset follows character and depth in a v1 PlaceObject.
    if (body.size() < 4) {
      return false;
    }
    start = 4;
  } else if (tag_code == tag::kPlaceObject2 || tag_code == tag::kPlaceObject3) {
    if (body.empty()) {
      return false;
    }
    const auto flags = std::to_integer<std::uint8_t>(body[0]);
    if ((flags & 0x04u) == 0) {
      return false;
    }
    detail::SwfReader reader(body, 0);
    std::uint8_t flags1 = 0;
    std::uint8_t flags3 = 0;
    if (!reader.read_u8(flags1)) {
      return false;
    }
    if (tag_code == tag::kPlaceObject3 && !reader.read_u8(flags3)) {
      return false;
    }
    std::uint16_t depth = 0;
    if (!reader.read_u16(depth)) {
      return false;
    }
    const bool has_character = (flags1 & 0x02u) != 0;
    const bool has_image = (flags3 & 0x10u) != 0;
    const bool has_class_name = (flags3 & 0x08u) != 0 || (has_image && !has_character);
    if (has_class_name) {
      std::string name;
      if (!reader.read_zstring(name)) {
        return false;
      }
    }
    if (has_character) {
      std::uint16_t character = 0;
      if (!reader.read_u16(character)) {
        return false;
      }
    }
    start = reader.position();
  } else {
    return false;
  }

  detail::BitReader bits(body, start * 8);
  SwfMatrix matrix;
  if (!detail::read_matrix(bits, matrix)) {
    return false;
  }
  if (bits.byte_position() <= start) {
    return false;
  }
  out.begin = start;
  out.end = bits.byte_position();
  return true;
}

std::vector<std::byte> encode_matrix(const SwfTransform& transform) {
  SwfMatrix matrix;
  if (!matrix_from_transform(transform, matrix)) {
    return {};
  }
  std::vector<std::byte> out;
  if (!encode_matrix_fields(matrix, out)) {
    return {};
  }
  return out;
}

bool replace_placement_transform(std::uint16_t tag_code, std::span<const std::byte> body,
                                 const SwfTransform& transform, std::vector<std::byte>& out) {
  SwfMatrix matrix;
  if (!matrix_from_transform(transform, matrix)) {
    return false;
  }
  return splice_matrix(tag_code, body, matrix, out);
}

namespace {

std::vector<SwfInstanceEditTarget> instance_targets(const SwfDisplayList& display,
                                                    std::uint32_t root_frame) {
  std::vector<SwfInstanceEditTarget> out;
  for (const auto& placement : display.placements) {
    if (placement.frame != root_frame) {
      continue;
    }
    SwfInstanceEditTarget target;
    target.instance_id = placement.instance_id;
    target.path = placement.path;
    target.inside_sprite = placement.inside_sprite;
    target.sprite_id = placement.sprite_id;
    target.sprite_tag_index = placement.sprite_tag_index;
    target.has_authored_matrix = placement.has_authored_matrix;
    target.transform_tag_index = placement.transform_tag_index;
    target.create_tag_index = placement.create_tag_index;
    out.push_back(std::move(target));
  }
  return out;
}

}  // namespace

std::vector<SwfInstanceEditTarget> build_instance_edit_targets(const SwfFile& file,
                                                               std::uint32_t root_frame) {
  SwfDisplayOptions options;
  options.record_placements = true;
  const SwfDisplayList display = build_display_list(file, options);
  if (display.status != SwfTimelineStatus::ok) {
    return {};
  }
  return instance_targets(display, root_frame);
}

namespace {

using PlacementKey = std::tuple<bool, std::size_t, std::size_t>;

bool collect_wanted_matrices(const std::vector<SwfInstanceEditTarget>& targets,
                             const std::vector<SwfInstanceTransformEdit>& edits,
                             std::map<PlacementKey, SwfMatrix>& wanted,
                             std::string& message) {
  for (const auto& edit : edits) {
    const auto found = std::find_if(targets.begin(), targets.end(),
                                    [&](const SwfInstanceEditTarget& target) {
                                      return target.instance_id == edit.instance_id;
                                    });
    if (found == targets.end()) {
      message = "instance id not found on that frame";
      return false;
    }
    if (!found->has_authored_matrix) {
      message = "instance has no editable explicit matrix";
      return false;
    }
    SwfMatrix matrix;
    if (!matrix_from_transform(edit.transform, matrix)) {
      message = "the transform does not fit the MATRIX fields";
      return false;
    }
    std::vector<std::byte> encoded;
    if (!encode_matrix_fields(matrix, encoded)) {
      message = "the transform does not fit the MATRIX fields";
      return false;
    }
    const auto key =
        std::make_tuple(found->inside_sprite, found->sprite_tag_index, found->transform_tag_index);
    const auto inserted = wanted.emplace(key, matrix);
    if (!inserted.second && !(inserted.first->second == matrix)) {
      message = "conflicting transforms target the same shared authored placement";
      return false;
    }
  }
  return true;
}

bool build_transform_replacements(const SwfFile& file,
                                  const std::map<PlacementKey, SwfMatrix>& wanted,
                                  std::map<std::size_t, std::vector<std::byte>>& replacements,
                                  std::string& message) {
  std::map<std::size_t, std::map<std::size_t, std::vector<std::byte>>> sprite_children;
  for (const auto& entry : wanted) {
    const auto& [inside_sprite, sprite_tag_index, tag_index] = entry.first;
    const SwfTag* tag = nullptr;
    if (inside_sprite) {
      if (sprite_tag_index >= file.tags.size()) {
        message = "the sprite tag index is out of range";
        return false;
      }
      const SwfTag& sprite = file.tags[sprite_tag_index];
      if (tag_index >= sprite.children.size()) {
        message = "the sprite placement index is out of range";
        return false;
      }
      tag = &sprite.children[tag_index];
    } else {
      if (tag_index >= file.tags.size()) {
        message = "the placement tag index is out of range";
        return false;
      }
      tag = &file.tags[tag_index];
    }
    // The visible matrix already equals the request, so the authored encoding must not be normalised.
    if (tag->placement && tag->placement->matrix && *tag->placement->matrix == entry.second) {
      continue;
    }
    std::vector<std::byte> body;
    if (!splice_matrix(tag->code, tag->payload, entry.second, body)) {
      message = "the placement body has no MATRIX to rewrite";
      return false;
    }
    if (inside_sprite) {
      sprite_children[sprite_tag_index][tag_index] = std::move(body);
    } else {
      replacements[tag_index] = std::move(body);
    }
  }
  for (const auto& entry : sprite_children) {
    std::vector<std::byte> payload;
    if (!rebuild_sprite_payload(file.tags[entry.first], entry.second, payload)) {
      message = "the sprite payload could not be rebuilt";
      return false;
    }
    if (payload == file.tags[entry.first].payload) {
      continue;
    }
    replacements[entry.first] = std::move(payload);
  }
  return true;
}

}  // namespace

bool apply_instance_transforms(SwfFile& file, std::uint32_t root_frame,
                               const std::vector<SwfInstanceTransformEdit>& edits,
                               SwfTransformEditResult& out) {
  out = {};
  if (edits.empty()) {
    return true;
  }
  SwfDisplayOptions options;
  options.record_placements = true;
  const SwfDisplayList display = build_display_list(file, options);
  if (display.status != SwfTimelineStatus::ok) {
    out.message = "the movie timeline could not be walked";
    return false;
  }
  if (display.timelines.empty() || root_frame >= display.timelines.front().frames.size()) {
    out.message = "the root frame index is out of range";
    return false;
  }
  const auto targets = instance_targets(display, root_frame);
  if (targets.empty()) {
    out.message = "the root frame has no instances";
    return false;
  }

  // Constraint: one key per authored placement, so shared bytes cannot disagree.
  std::map<PlacementKey, SwfMatrix> wanted;
  if (!collect_wanted_matrices(targets, edits, wanted, out.message)) {
    return false;
  }
  std::map<std::size_t, std::vector<std::byte>> replacements;
  if (!build_transform_replacements(file, wanted, replacements, out.message)) {
    return false;
  }
  if (replacements.empty()) {
    return true;
  }

  SwfTagPlan plan;
  plan.replacements.reserve(replacements.size());
  for (const auto& entry : replacements) {
    plan.replacements.push_back(SwfTagReplacement{entry.first, entry.second});
  }
  SwfTagPlanResult applied;
  if (!apply_tag_plan(file, plan, applied)) {
    out.message = "the tag plan was refused";
    return false;
  }
  out.replaced_tag_indices.reserve(replacements.size());
  for (const auto& entry : replacements) {
    out.replaced_tag_indices.push_back(entry.first);
  }
  return true;
}

}  // namespace fo4::swf
