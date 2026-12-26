#include "fo4/swf/swf_layout.hpp"
#include "fo4/swf/swf_display.hpp"
#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>
#include "swf_internal.hpp"
#include <cmath>
#include <span>

namespace fo4::swf {

namespace {

// Constraint: a frame is completed by its ShowFrame, so the search counts ShowFrames in tag order.
bool show_frame_index(const std::vector<SwfTag>& tags, std::uint32_t frame, std::size_t& out) {
  std::uint32_t current = 0;
  for (std::size_t index = 0; index < tags.size(); ++index) {
    if (tags[index].code != tag::kShowFrame) {
      continue;
    }
    if (current == frame) {
      out = index;
      return true;
    }
    ++current;
  }
  return false;
}

// Constraint: a tag's authored frame is the number of ShowFrames that precede it.
bool tag_frame(const std::vector<SwfTag>& tags, std::size_t tag_index, std::uint32_t& out) {
  if (tag_index >= tags.size()) {
    return false;
  }
  std::uint32_t frame = 0;
  for (std::size_t index = 0; index < tag_index; ++index) {
    if (tags[index].code == tag::kShowFrame) {
      ++frame;
    }
  }
  out = frame;
  return true;
}

// Constraint: only fields the tag authors are replaced, so an omitted field keeps the inherited value.
void merge_placement(SwfAuthoredFrameObject& object, const SwfPlacement& placement,
                     std::size_t tag_index) {
  if (placement.matrix) {
    object.matrix = placement.matrix;
    object.transform_tag_index = tag_index;
  }
  if (placement.name) {
    object.name = *placement.name;
  }
  if (placement.class_name) {
    object.class_name = *placement.class_name;
  }
  if (placement.ratio) {
    object.ratio = placement.ratio;
  }
  if (placement.clip_depth) {
    object.clip_depth = placement.clip_depth;
  }
  if (!placement.filters.empty()) {
    object.filter_count = static_cast<std::uint16_t>(placement.filters.size());
  }
  if (placement.blend_mode) {
    object.blend_mode = placement.blend_mode;
  }
}

void stamp_mask_membership(std::vector<SwfAuthoredFrameObject>& objects) {
  for (auto& object : objects) {
    object.masked_by_depth.reset();
    for (const auto& mask : objects) {
      if (!mask.clip_depth || *mask.clip_depth <= mask.depth) {
        continue;
      }
      if (mask.depth >= object.depth || object.depth > *mask.clip_depth) {
        continue;
      }
      if (!object.masked_by_depth || *object.masked_by_depth < mask.depth) {
        object.masked_by_depth = mask.depth;
      }
    }
  }
}

// Constraint: the comparator must ignore the transform source but catch every other authored field.
bool same_non_transform_state(const SwfAuthoredFrameObject& left,
                              const SwfAuthoredFrameObject& right) {
  return left.depth == right.depth && left.character_id == right.character_id &&
         left.name == right.name && left.class_name == right.class_name &&
         left.ratio == right.ratio && left.clip_depth == right.clip_depth &&
         left.masked_by_depth == right.masked_by_depth &&
         left.filter_count == right.filter_count && left.blend_mode == right.blend_mode;
}

// Constraint: the inserted tag is the canonical matrix-only Move, so it must carry no other state.
bool build_keyframe_tag(std::uint16_t depth, const SwfTransform& transform, SwfTag& out) {
  std::vector<std::byte> matrix = encode_matrix(transform);
  if (matrix.empty()) {
    return false;
  }
  out = {};
  out.code = tag::kPlaceObject2;
  out.payload.reserve(3 + matrix.size());
  out.payload.push_back(static_cast<std::byte>(0x05));
  out.payload.push_back(static_cast<std::byte>(depth & 0xFFu));
  out.payload.push_back(static_cast<std::byte>(depth >> 8));
  out.payload.insert(out.payload.end(), matrix.begin(), matrix.end());
  return true;
}

const SwfAuthoredFrameObject* find_authored_object(const SwfAuthoredFrame& frame,
                                                   std::size_t create_tag_index) {
  const auto found = std::find_if(frame.objects.begin(), frame.objects.end(),
                                  [&](const SwfAuthoredFrameObject& object) {
                                    return object.create_tag_index == create_tag_index;
                                  });
  return found == frame.objects.end() ? nullptr : &*found;
}

bool insert_keyframe(SwfFile& file, std::uint32_t root_frame, std::uint32_t instance_id,
                     const SwfTransform* requested, SwfKeyframeInsertResult& out) {
  out = {};
  out.root_frame = root_frame;
  if (file.header.version < 3) {
    out.message = "transform keyframe insertion requires SWF version 3 or newer";
    return false;
  }
  const auto targets = build_instance_edit_targets(file, root_frame);
  if (targets.empty()) {
    out.message = "the movie has no renderable root frame";
    return false;
  }
  const auto found = std::find_if(targets.begin(), targets.end(),
                                  [&](const SwfInstanceEditTarget& target) {
                                    return target.instance_id == instance_id;
                                  });
  if (found == targets.end()) {
    out.message = "instance id not found on that frame";
    return false;
  }
  if (found->inside_sprite) {
    out.message = "transform keyframe insertion is only supported on the root timeline";
    return false;
  }

  SwfAuthoredFrame before;
  if (!build_authored_frame(file.tags, root_frame, before, out.message)) {
    return false;
  }
  const SwfAuthoredFrameObject* object = find_authored_object(before, found->create_tag_index);
  if (object == nullptr) {
    out.message = "the instance does not resolve in the authored frame";
    return false;
  }
  out.depth = object->depth;

  std::uint32_t source_frame = 0;
  if (object->matrix && tag_frame(file.tags, object->transform_tag_index, source_frame) &&
      source_frame == root_frame) {
    out.message = "the authored frame already has an explicit transform source for this object";
    return false;
  }

  std::size_t show_frame = 0;
  if (!show_frame_index(file.tags, root_frame, show_frame)) {
    out.message = "the timeline has no ShowFrame for that frame";
    return false;
  }
  const SwfTransform transform = requested != nullptr ? *requested : authored_transform(object->matrix);
  SwfTag tag;
  if (!build_keyframe_tag(object->depth, transform, tag)) {
    out.message = "the transform does not fit the MATRIX fields";
    return false;
  }

  // Constraint: the insertion is proven on a copy first, so a refused edit leaves the movie byte identical.
  SwfFile preview;
  preview.header = file.header;
  preview.tags = file.tags;
  SwfTagPlan plan;
  plan.insertions.push_back(SwfTagInsertion{show_frame, std::move(tag)});
  SwfTagPlanResult applied;
  if (!apply_tag_plan(preview, plan, applied)) {
    out.message = "the tag plan was refused";
    return false;
  }

  // Constraint: every authored field the display list does not model must survive the insertion.
  SwfAuthoredFrame after;
  if (!build_authored_frame(preview.tags, root_frame, after, out.message)) {
    return false;
  }
  const SwfAuthoredFrameObject* updated = find_authored_object(after, object->create_tag_index);
  if (updated == nullptr) {
    out.message = "the transform keyframe removed the selected object";
    return false;
  }
  if (!same_non_transform_state(*object, *updated)) {
    out.message = "the transform keyframe would change non-transform authored state";
    return false;
  }
  const SwfTransform authored = authored_transform(updated->matrix);
  if (requested == nullptr) {
    if (!(authored == authored_transform(object->matrix))) {
      out.message = "the transform keyframe would change the authored frame render";
      return false;
    }
  } else if (!updated->matrix) {
    out.message = "the transform keyframe did not establish an explicit matrix source";
    return false;
  }

  // Constraint: the read side must reproduce the whole movie and show the authored transform on that frame.
  const SwfDisplayList display = build_display_list(preview);
  if (display.status != SwfTimelineStatus::ok || display.timelines.empty() ||
      root_frame >= display.timelines.front().frames.size()) {
    out.message = "the movie is not renderable after the keyframe insertion";
    return false;
  }
  const auto& instances = display.timelines.front().frames[root_frame].instances;
  const auto instance = std::find_if(instances.begin(), instances.end(),
                                     [&](const SwfFrameInstance& candidate) {
                                       return candidate.instance_id == instance_id;
                                     });
  if (instance == instances.end()) {
    out.message = "the instance does not resolve after the keyframe insertion";
    return false;
  }
  if (!(instance->transform == authored)) {
    out.message = "the display does not reproduce the authored transform after the insertion";
    return false;
  }

  if (!apply_tag_plan(file, plan, applied)) {
    out.message = "the tag plan was refused";
    return false;
  }
  out.inserted_tag_index = show_frame;
  return true;
}

}  // namespace

SwfTransform authored_transform(const std::optional<SwfMatrix>& matrix) noexcept {
  return matrix ? transform_from_matrix(*matrix) : SwfTransform{};
}

bool build_authored_frame(const std::vector<SwfTag>& tags, std::uint32_t frame,
                          SwfAuthoredFrame& out, std::string& message) {
  out = {};
  std::size_t stop = 0;
  if (!show_frame_index(tags, frame, stop)) {
    message = "the timeline has no ShowFrame for that frame";
    return false;
  }
  std::map<std::uint16_t, SwfAuthoredFrameObject> active;
  for (std::size_t index = 0; index < stop; ++index) {
    const SwfTag& tag = tags[index];
    if (tag.code == tag::kRemoveObject || tag.code == tag::kRemoveObject2) {
      if (!tag.removal) {
        message = "a removal payload did not decode";
        return false;
      }
      active.erase(tag.removal->depth);
      continue;
    }
    if (tag.code != tag::kPlaceObject && tag.code != tag::kPlaceObject2 &&
        tag.code != tag::kPlaceObject3) {
      continue;
    }
    if (!tag.placement) {
      message = "a placement payload did not decode";
      return false;
    }
    const SwfPlacement& placement = *tag.placement;
    // Constraint: a class-only placement has no depth state, so the read side skips it here too.
    if (placement.class_name && !placement.character_id) {
      continue;
    }
    auto existing = active.find(placement.depth);
    if (placement.move && existing == active.end()) {
      message = "a move targets a depth that is not live";
      return false;
    }
    if (!placement.character_id) {
      if (existing == active.end()) {
        message = "a placement without a character has no live depth";
        return false;
      }
      merge_placement(existing->second, placement, index);
      continue;
    }
    SwfAuthoredFrameObject object;
    if (placement.move && existing != active.end()) {
      object = existing->second;
    } else {
      object.depth = placement.depth;
      object.create_tag_index = index;
    }
    object.character_id = *placement.character_id;
    if (placement.move) {
      object.create_tag_index = index;
    }
    merge_placement(object, placement, index);
    active[placement.depth] = std::move(object);
  }

  out.objects.reserve(active.size());
  for (auto& entry : active) {
    out.objects.push_back(std::move(entry.second));
  }
  stamp_mask_membership(out.objects);
  return true;
}

bool insert_instance_transform_keyframe(SwfFile& file, std::uint32_t root_frame,
                                        std::uint32_t instance_id, SwfKeyframeInsertResult& out) {
  return insert_keyframe(file, root_frame, instance_id, nullptr, out);
}

bool insert_instance_transform_keyframe(SwfFile& file, std::uint32_t root_frame,
                                        std::uint32_t instance_id, const SwfTransform& transform,
                                        SwfKeyframeInsertResult& out) {
  return insert_keyframe(file, root_frame, instance_id, &transform, out);
}

}  // namespace fo4::swf

namespace fo4::swf::detail {

namespace {

bool read_rgba(Cursor& cursor, std::uint32_t& out) {
  std::uint8_t red = 0;
  std::uint8_t green = 0;
  std::uint8_t blue = 0;
  std::uint8_t alpha = 0;
  if (!cursor.u8(red) || !cursor.u8(green) || !cursor.u8(blue) || !cursor.u8(alpha)) {
    return false;
  }
  out = (static_cast<std::uint32_t>(alpha) << 24) | (static_cast<std::uint32_t>(red) << 16) |
        (static_cast<std::uint32_t>(green) << 8) | static_cast<std::uint32_t>(blue);
  return true;
}

bool read_color_pair(Cursor& cursor, std::uint32_t& start, std::uint32_t& end) {
  return read_rgba(cursor, start) && read_rgba(cursor, end);
}

bool read_matrix_pair(Cursor& cursor, std::optional<SwfMatrix>& start,
                      std::optional<SwfMatrix>& end) {
  SwfMatrix first;
  SwfMatrix second;
  if (!cursor.matrix(first) || !cursor.matrix(second)) {
    return false;
  }
  start = first;
  end = second;
  return true;
}

bool read_morph_gradient_fill(Cursor& cursor, std::uint8_t kind, SwfMorphFillStyle& out) {
  if (!read_matrix_pair(cursor, out.start_matrix, out.end_matrix)) {
    return false;
  }
  std::uint8_t flags = 0;
  if (!cursor.u8(flags)) {
    return false;
  }
  out.spread = static_cast<std::uint8_t>((flags >> 6) & 0x03u);
  out.interpolation = static_cast<std::uint8_t>((flags >> 4) & 0x03u);
  const auto count = static_cast<unsigned>(flags & 0x0Fu);
  for (unsigned index = 0; index < count; ++index) {
    SwfMorphGradientStop stop;
    if (!cursor.u8(stop.start_ratio) || !read_rgba(cursor, stop.start_color) ||
        !cursor.u8(stop.end_ratio) || !read_rgba(cursor, stop.end_color)) {
      return false;
    }
    out.stops.push_back(stop);
  }
  if (kind != 0x13) {
    return true;
  }
  std::uint16_t start_focal = 0;
  std::uint16_t end_focal = 0;
  if (!cursor.u16(start_focal) || !cursor.u16(end_focal)) {
    return false;
  }
  out.start_focal_point = static_cast<std::int16_t>(start_focal);
  out.end_focal_point = static_cast<std::int16_t>(end_focal);
  return true;
}

bool read_morph_fill_style(Cursor& cursor, SwfMorphFillStyle& out) {
  std::uint8_t kind = 0;
  if (!cursor.u8(kind)) {
    return false;
  }
  out.type = kind;
  switch (kind) {
    case 0x00:
      return read_color_pair(cursor, out.start_color, out.end_color);
    case 0x10:
    case 0x12:
    case 0x13:
      return read_morph_gradient_fill(cursor, kind, out);
    case 0x40:
    case 0x41:
    case 0x42:
    case 0x43:
      return cursor.u16(out.bitmap_id) && read_matrix_pair(cursor, out.start_matrix, out.end_matrix);
    default:
      return false;
  }
}

bool read_morph_line_style(Cursor& cursor, unsigned version, SwfMorphLineStyle& out) {
  if (!cursor.u16(out.start_width) || !cursor.u16(out.end_width)) {
    return false;
  }
  if (version < 2) {
    return read_color_pair(cursor, out.start_color, out.end_color);
  }
  std::uint8_t high = 0;
  std::uint8_t low = 0;
  if (!cursor.u8(high) || !cursor.u8(low)) {
    return false;
  }
  out.flags = static_cast<std::uint16_t>(static_cast<std::uint16_t>(high) << 8 | low);
  if (((out.flags >> 12) & 0x03u) == 2) {
    std::uint16_t start_miter = 0;
    std::uint16_t end_miter = 0;
    if (!cursor.u16(start_miter) || !cursor.u16(end_miter)) {
      return false;
    }
    out.start_miter_limit = start_miter;
    out.end_miter_limit = end_miter;
  }
  if ((out.flags & 0x0800u) == 0) {
    return read_color_pair(cursor, out.start_color, out.end_color);
  }
  SwfMorphFillStyle fill;
  if (!read_morph_fill_style(cursor, fill)) {
    return false;
  }
  out.fill = std::move(fill);
  return true;
}

bool read_style_count(Cursor& cursor, std::size_t& count) {
  std::uint8_t first = 0;
  if (!cursor.u8(first)) {
    return false;
  }
  if (first != 0xFF) {
    count = first;
    return true;
  }
  std::uint16_t extended = 0;
  if (!cursor.u16(extended)) {
    return false;
  }
  count = extended;
  return true;
}

}  // namespace

bool read_morph_styles(Cursor& cursor, unsigned version, SwfMorphStyles& out) {
  std::size_t fill_count = 0;
  if (!read_style_count(cursor, fill_count) ||
      !style_count_fits(cursor, fill_count, kMinFillStyleBytes)) {
    return false;
  }
  for (std::size_t index = 0; index < fill_count; ++index) {
    SwfMorphFillStyle fill;
    if (!read_morph_fill_style(cursor, fill)) {
      return false;
    }
    out.fills.push_back(std::move(fill));
  }
  std::size_t line_count = 0;
  if (!read_style_count(cursor, line_count) ||
      !style_count_fits(cursor, line_count, kMinLineStyleBytes)) {
    return false;
  }
  for (std::size_t index = 0; index < line_count; ++index) {
    SwfMorphLineStyle line;
    if (!read_morph_line_style(cursor, version, line)) {
      return false;
    }
    out.lines.push_back(std::move(line));
  }
  std::uint8_t bits = 0;
  if (!cursor.u8(bits)) {
    return false;
  }
  out.fill_bits = static_cast<unsigned>(bits >> 4);
  out.line_bits = static_cast<unsigned>(bits & 0x0Fu);
  return true;
}

SwfStatus decode_morph_tag(std::span<const std::byte> data, SwfTag& out_tag) {
  const unsigned version = out_tag.code == tag::kDefineMorphShape2 ? 2u : 1u;
  Cursor cursor{data, 0};
  SwfMorphShape morph;
  morph.version = static_cast<std::uint8_t>(version);
  std::size_t next = 0;
  if (!cursor.u16(morph.character_id) ||
      !read_rect(data, cursor.position, morph.start_bounds, next)) {
    return SwfStatus::malformed_tag;
  }
  cursor.position = next;
  if (!read_rect(data, cursor.position, morph.end_bounds, next)) {
    return SwfStatus::malformed_tag;
  }
  cursor.position = next;
  if (version >= 2) {
    if (!read_rect(data, cursor.position, morph.start_edge_bounds, next)) {
      return SwfStatus::malformed_tag;
    }
    cursor.position = next;
    if (!read_rect(data, cursor.position, morph.end_edge_bounds, next)) {
      return SwfStatus::malformed_tag;
    }
    cursor.position = next;
    if (!cursor.u8(morph.flags)) {
      return SwfStatus::malformed_tag;
    }
    morph.has_edge_bounds = true;
  } else {
    morph.start_edge_bounds = morph.start_bounds;
    morph.end_edge_bounds = morph.end_bounds;
  }
  std::uint32_t offset = 0;
  if (!cursor.u32(offset)) {
    return SwfStatus::malformed_tag;
  }
  const auto end_edges = cursor.position + static_cast<std::size_t>(offset);
  if (end_edges >= data.size()) {
    return SwfStatus::malformed_tag;
  }
  SwfMorphStyles styles;
  if (!read_morph_styles(cursor, version, styles)) {
    return SwfStatus::malformed_tag;
  }
  StyleBounds bounds{styles.fills.size(), styles.lines.size()};
  ShapeRecordCounts start_counts;
  std::size_t start_end = 0;
  if (!read_morph_records(data, cursor.position, version, styles, bounds, start_counts, morph.start_records,
                          start_end)) {
    return SwfStatus::malformed_tag;
  }
  Cursor edges{data, start_end};
  if (start_end != end_edges) {
    edges.position = end_edges;
  }
  std::uint8_t end_bits = 0;
  if (!edges.u8(end_bits)) {
    return SwfStatus::malformed_tag;
  }
  styles.fill_bits = static_cast<unsigned>(end_bits >> 4);
  styles.line_bits = static_cast<unsigned>(end_bits & 0x0Fu);
  ShapeRecordCounts end_counts;
  std::size_t end_end = 0;
  if (!read_morph_records(data, edges.position, version, styles, bounds, end_counts, morph.end_records,
                          end_end)) {
    return SwfStatus::malformed_tag;
  }
  if (end_end != data.size()) {
    return SwfStatus::malformed_tag;
  }
  morph.fill_style_count = static_cast<std::uint32_t>(styles.fills.size());
  morph.line_style_count = static_cast<std::uint32_t>(styles.lines.size());
  morph.fill_styles = std::move(styles.fills);
  morph.line_styles = std::move(styles.lines);
  morph.start_edge_count = start_counts.edges;
  morph.end_edge_count = end_counts.edges;
  out_tag.morph_shape = morph;
  return SwfStatus::ok;
}

}  // namespace fo4::swf::detail

namespace fo4::swf {

namespace {

double clamp_ratio(double ratio) {
  if (!(ratio > 0.0)) {
    return 0.0;
  }
  return ratio > 1.0 ? 1.0 : ratio;
}

std::int32_t blend_twips(double start, double end, double ratio) {
  return static_cast<std::int32_t>(std::lround(start + (end - start) * ratio));
}

std::int32_t blend_twips(std::int32_t start, std::int32_t end, double ratio) {
  return blend_twips(static_cast<double>(start), static_cast<double>(end), ratio);
}

SwfShapeRecord blend_edges(const SwfShapeRecord& from, const SwfShapeRecord& to, double ratio) {
  const bool from_curves = from.kind == SwfShapeRecordKind::curved_edge;
  const bool to_curves = to.kind == SwfShapeRecordKind::curved_edge;
  if (!from_curves && !to_curves) {
    SwfShapeRecord command{SwfShapeRecordKind::straight_edge};
    command.x = blend_twips(from.x, to.x, ratio);
    command.y = blend_twips(from.y, to.y, ratio);
    return command;
  }
  SwfShapeRecord command{SwfShapeRecordKind::curved_edge};
  const double from_control_x = from_curves ? static_cast<double>(from.control_x) : from.x / 2.0;
  const double from_control_y = from_curves ? static_cast<double>(from.control_y) : from.y / 2.0;
  const double from_anchor_x = from_curves ? static_cast<double>(from.x) : from.x / 2.0;
  const double from_anchor_y = from_curves ? static_cast<double>(from.y) : from.y / 2.0;
  const double to_control_x = to_curves ? static_cast<double>(to.control_x) : to.x / 2.0;
  const double to_control_y = to_curves ? static_cast<double>(to.control_y) : to.y / 2.0;
  const double to_anchor_x = to_curves ? static_cast<double>(to.x) : to.x / 2.0;
  const double to_anchor_y = to_curves ? static_cast<double>(to.y) : to.y / 2.0;
  command.control_x = blend_twips(from_control_x, to_control_x, ratio);
  command.control_y = blend_twips(from_control_y, to_control_y, ratio);
  command.x = blend_twips(from_anchor_x, to_anchor_x, ratio);
  command.y = blend_twips(from_anchor_y, to_anchor_y, ratio);
  return command;
}

constexpr std::uint8_t kSolidFill = 0x00;

std::uint32_t blend_color(std::uint32_t start, std::uint32_t end, double ratio) {
  std::uint32_t blended = 0;
  for (unsigned shift = 0; shift < 32; shift += 8) {
    const auto from = static_cast<std::int32_t>((start >> shift) & 0xFFu);
    const auto to = static_cast<std::int32_t>((end >> shift) & 0xFFu);
    blended |= static_cast<std::uint32_t>(blend_twips(from, to, ratio)) << shift;
  }
  return blended;
}

SwfFillStyle blend_solid_fill(const SwfMorphFillStyle& fill, double ratio) {
  SwfFillStyle blended;
  blended.type = kSolidFill;
  blended.color = blend_color(fill.start_color, fill.end_color, ratio);
  return blended;
}

SwfLineStyle blend_line_style(const SwfMorphLineStyle& line, double ratio) {
  SwfLineStyle blended;
  blended.width = static_cast<std::uint16_t>(blend_twips(line.start_width, line.end_width, ratio));
  blended.color = blend_color(line.start_color, line.end_color, ratio);
  blended.flags = line.flags;
  if (line.start_miter_limit && line.end_miter_limit) {
    blended.miter_limit = static_cast<std::uint16_t>(
        blend_twips(*line.start_miter_limit, *line.end_miter_limit, ratio));
  }
  return blended;
}

SwfRect blend_rect(const SwfRect& start, const SwfRect& end, double ratio) {
  SwfRect blended;
  blended.x_min = blend_twips(start.x_min, end.x_min, ratio);
  blended.y_min = blend_twips(start.y_min, end.y_min, ratio);
  blended.x_max = blend_twips(start.x_max, end.x_max, ratio);
  blended.y_max = blend_twips(start.y_max, end.y_max, ratio);
  return blended;
}

}  // namespace

std::vector<SwfShapeRecord> interpolate_morph_commands(const SwfMorphShape& morph, double ratio) {
  const double t = clamp_ratio(ratio);
  std::vector<SwfShapeRecord> commands;
  commands.reserve(morph.start_records.size());
  std::size_t end_index = 0;
  for (const auto& from : morph.start_records) {
    if (from.kind == SwfShapeRecordKind::style_change) {
      commands.push_back(from);
      continue;
    }
    while (end_index < morph.end_records.size() &&
           morph.end_records[end_index].kind == SwfShapeRecordKind::style_change) {
      ++end_index;
    }
    if (end_index >= morph.end_records.size()) {
      break;
    }
    const auto& to = morph.end_records[end_index++];
    if (from.kind == SwfShapeRecordKind::move) {
      SwfShapeRecord command{SwfShapeRecordKind::move};
      command.x = blend_twips(from.x, to.x, t);
      command.y = blend_twips(from.y, to.y, t);
      commands.push_back(command);
      continue;
    }
    commands.push_back(blend_edges(from, to, t));
  }
  return commands;
}

std::optional<SwfShape> interpolate_morph_shape(const SwfMorphShape& morph, double ratio) {
  const double t = clamp_ratio(ratio);
  SwfShape shape;
  shape.shape_id = morph.character_id;
  shape.bounds = blend_rect(morph.start_bounds, morph.end_bounds, t);
  for (const SwfMorphFillStyle& fill : morph.fill_styles) {
    if (fill.type != kSolidFill) {
      return std::nullopt;
    }
    shape.fill_styles.push_back(blend_solid_fill(fill, t));
  }
  for (const SwfMorphLineStyle& line : morph.line_styles) {
    if (line.fill) {
      return std::nullopt;
    }
    shape.line_styles.push_back(blend_line_style(line, t));
  }
  shape.records = interpolate_morph_commands(morph, t);
  return shape;
}

}  // namespace fo4::swf
