#include "fo4/swf/swf_layout.hpp"

#include "fo4/swf/swf_display.hpp"
#include "swf_internal.hpp"

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>
#include "fo4/swf/swf_text_edit.hpp"
#include "fo4/core/constants.hpp"
#include <compare>
#include <set>

// --- Merged from swf_placement_edit.cpp ---
namespace fo4::swf {

namespace {

// Constraint: sprite children never nest, so a flat address is a top tag or one direct child.
bool resolve_flat(const std::vector<SwfTag>& tags, std::size_t flat, SwfFlatTag& out) {
  std::size_t cursor = flat;
  for (std::size_t top = 0; top < tags.size(); ++top) {
    if (cursor == 0) {
      out = SwfFlatTag{top, 0, false};
      return true;
    }
    cursor -= 1;
    const std::vector<SwfTag>& children = tags[top].children;
    for (std::size_t child = 0; child < children.size(); ++child) {
      if (cursor == 0) {
        out = SwfFlatTag{top, child, true};
        return true;
      }
      cursor -= 1;
      const std::size_t nested = subtree_size(children[child].children);
      if (cursor < nested) {
        return false;
      }
      cursor -= nested;
    }
  }
  return false;
}

bool is_flat_placement(std::uint16_t code) noexcept {
  return code == tag::kPlaceObject || code == tag::kPlaceObject2 || code == tag::kPlaceObject3;
}

// Requires the playhead scan and the linear lookup to share this predicate.
bool addresses_tag(const SwfFrameInstance& instance, std::size_t top_tag, bool match_create,
                   bool match_transform) {
  if (instance.timeline_id != 0) {
    return false;
  }
  const bool create_hit = match_create && instance.create_tag_index == top_tag;
  const bool transform_hit = match_transform && instance.transform_tag_index &&
                             *instance.transform_tag_index == top_tag;
  return create_hit || transform_hit;
}

// Invariant: out_instance comes from the linear list the verbs edit; out_addressed tells an empty scan from a refusal.
bool root_instance_for_tag(const SwfFile& file, std::size_t top_tag, bool match_create,
                           bool match_transform, const std::optional<std::uint32_t>& only_frame,
                           std::uint32_t& out_frame, std::uint32_t& out_instance,
                           bool& out_addressed, std::string& message) {
  out_addressed = false;
  SwfDisplayOptions options;
  options.apply_frame_control = true;
  const SwfDisplayList display = build_display_list(file, options);
  if (display.status != SwfTimelineStatus::ok) {
    message = display.message.empty() ? "the display list did not build" : display.message;
    return false;
  }
  if (display.timelines.empty()) {
    message = "the movie has no root timeline";
    return false;
  }
  const std::vector<SwfDisplayFrame>& frames = display.timelines.front().frames;
  std::optional<std::uint32_t> shown;
  const auto scan = [&](std::uint32_t index) {
    for (const auto& instance : frames[index].instances) {
      if (addresses_tag(instance, top_tag, match_create, match_transform)) {
        shown = instance.timeline_frame;
      }
    }
  };
  if (only_frame) {
    if (*only_frame >= frames.size()) {
      message = "the frame is out of range";
      return false;
    }
    scan(*only_frame);
  } else {
    for (std::uint32_t index = 0; index < frames.size(); ++index) {
      scan(index);
      if (shown) {
        break;
      }
    }
  }
  if (!shown) {
    return true;
  }
  out_addressed = true;
  const SwfDisplayList linear = build_display_list(file);
  if (linear.status != SwfTimelineStatus::ok || linear.timelines.empty() ||
      *shown >= linear.timelines.front().frames.size()) {
    message = "the displayed root frame does not exist on the authored timeline";
    return false;
  }
  std::optional<std::uint32_t> instance;
  for (const auto& row : linear.timelines.front().frames[*shown].instances) {
    if (!addresses_tag(row, top_tag, match_create, match_transform)) {
      continue;
    }
    if (instance && *instance != row.instance_id) {
      message = "the placement addresses more than one instance; refusing to guess";
      return false;
    }
    instance = row.instance_id;
  }
  if (!instance) {
    message = "no root-timeline instance is addressed by that placement";
    return false;
  }
  out_frame = *shown;
  out_instance = *instance;
  return true;
}

// Requires code to name a PlaceObject2 or PlaceObject3; the returned offset must start the MATRIX bits.
bool matrix_insert_offset(std::uint16_t code, std::span<const std::byte> body, std::size_t& out) {
  if (code != tag::kPlaceObject2 && code != tag::kPlaceObject3) {
    return false;
  }
  if (body.empty()) {
    return false;
  }
  detail::SwfReader reader(body, 0);
  std::uint8_t flags1 = 0;
  std::uint8_t flags3 = 0;
  if (!reader.read_u8(flags1)) {
    return false;
  }
  if (code == tag::kPlaceObject3 && !reader.read_u8(flags3)) {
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
  out = reader.position();
  return true;
}

// Invariant: a missing HasMatrix flag must be set on the copy, so the spliced MATRIX stays addressed.
bool splice_matrix_forgiving(std::uint16_t code, std::span<const std::byte> body,
                             const SwfMatrix& matrix, std::vector<std::byte>& out) {
  SwfMatrixSpan span;
  if (placement_matrix_span(code, body, span)) {
    return splice_matrix(code, body, matrix, out);
  }
  if (code != tag::kPlaceObject2 && code != tag::kPlaceObject3) {
    return false;
  }
  std::size_t start = 0;
  if (!matrix_insert_offset(code, body, start)) {
    return false;
  }
  std::vector<std::byte> encoded;
  if (!encode_matrix_fields(matrix, encoded)) {
    return false;
  }
  out.assign(body.begin(), body.end());
  out.insert(out.begin() + static_cast<std::ptrdiff_t>(start), encoded.begin(), encoded.end());
  out[0] = static_cast<std::byte>(std::to_integer<std::uint8_t>(out[0]) | 0x04u);
  return true;
}

bool replace_flat_top(SwfFile& file, std::size_t top, std::vector<std::byte> payload,
                      std::string& message) {
  SwfTagPlan plan;
  plan.replacements.push_back(SwfTagReplacement{top, std::move(payload)});
  SwfTagPlanResult applied;
  if (!apply_tag_plan(file, plan, applied)) {
    message = "the tag plan was refused";
    return false;
  }
  return true;
}

std::size_t count_show_frames(const std::vector<SwfTag>& tags) {
  std::size_t total = 0;
  for (const auto& tag : tags) {
    if (tag.code == tag::kShowFrame) {
      ++total;
    }
  }
  return total;
}

}  // namespace

bool resolve_flat_tag(const SwfFile& file, std::size_t flat, SwfFlatTag& out) {
  return resolve_flat(file.tags, flat, out);
}

bool set_placement_depth_flat(SwfFile& file, std::size_t flat_tag, std::uint16_t depth,
                              std::string& message) {
  SwfFlatTag addr;
  if (!resolve_flat(file.tags, flat_tag, addr)) {
    message = "the tag index is out of range";
    return false;
  }
  const SwfTag& tag = addr.inside ? file.tags[addr.top].children[addr.child] : file.tags[addr.top];
  if (!is_flat_placement(tag.code)) {
    message = "the tag is not a placement";
    return false;
  }
  if (!addr.inside) {
    std::uint32_t frame = 0;
    std::uint32_t instance = 0;
    bool addressed = false;
    if (!root_instance_for_tag(file, addr.top, true, false, std::nullopt, frame, instance, addressed,
                               message)) {
      return false;
    }
    if (!addressed) {
      message = "no root-timeline instance is addressed by that placement";
      return false;
    }
    SwfDepthReassignResult result;
    if (!reassign_instance_depth(file, frame, instance, depth, result)) {
      message = result.message;
      return false;
    }
    return true;
  }
  std::vector<std::byte> body;
  if (!replace_placement_depth(tag.code, tag.payload, depth, body)) {
    message = "the placement payload is too short";
    return false;
  }
  std::vector<std::byte> payload;
  std::map<std::size_t, std::vector<std::byte>> replaced;
  replaced[addr.child] = std::move(body);
  if (!rebuild_sprite_payload(file.tags[addr.top], replaced, payload)) {
    message = "the sprite payload could not be rebuilt";
    return false;
  }
  return replace_flat_top(file, addr.top, std::move(payload), message);
}

bool set_placement_transform_flat(SwfFile& file, std::size_t flat_tag, const SwfTransform& transform,
                                  std::string& message) {
  SwfFlatTag addr;
  if (!resolve_flat(file.tags, flat_tag, addr)) {
    message = "the tag index is out of range";
    return false;
  }
  const SwfTag& tag = addr.inside ? file.tags[addr.top].children[addr.child] : file.tags[addr.top];
  if (!is_flat_placement(tag.code)) {
    message = "the tag is not a placement";
    return false;
  }
  if (!addr.inside) {
    std::uint32_t frame = 0;
    std::uint32_t instance = 0;
    bool addressed = false;
    if (!root_instance_for_tag(file, addr.top, false, true, std::nullopt, frame, instance, addressed,
                               message)) {
      return false;
    }
    if (addressed) {
      std::vector<SwfInstanceTransformEdit> edits;
      edits.push_back(SwfInstanceTransformEdit{instance, transform});
      SwfTransformEditResult result;
      if (!apply_instance_transforms(file, frame, edits, result)) {
        message = result.message;
        return false;
      }
      return true;
    }
    message.clear();
  }
  SwfMatrix matrix;
  if (!matrix_from_transform(transform, matrix) || encode_matrix(transform).empty()) {
    message = "the transform does not fit the MATRIX fields";
    return false;
  }
  std::vector<std::byte> body;
  if (!splice_matrix_forgiving(tag.code, tag.payload, matrix, body)) {
    message = "the placement body has no MATRIX to rewrite";
    return false;
  }
  if (!addr.inside) {
    return replace_flat_top(file, addr.top, std::move(body), message);
  }
  std::vector<std::byte> payload;
  std::map<std::size_t, std::vector<std::byte>> replaced;
  replaced[addr.child] = std::move(body);
  if (!rebuild_sprite_payload(file.tags[addr.top], replaced, payload)) {
    message = "the sprite payload could not be rebuilt";
    return false;
  }
  return replace_flat_top(file, addr.top, std::move(payload), message);
}

bool insert_placement_keyframe_flat(SwfFile& file, std::size_t flat_tag, std::uint32_t frame,
                                    std::string& message) {
  SwfFlatTag addr;
  if (!resolve_flat(file.tags, flat_tag, addr)) {
    message = "the tag index is out of range";
    return false;
  }
  const SwfTag& tag = addr.inside ? file.tags[addr.top].children[addr.child] : file.tags[addr.top];
  if (tag.code != tag::kPlaceObject2) {
    message = "only a PlaceObject2 placement can carry a keyframe this round";
    return false;
  }
  if (!addr.inside) {
    if (frame >= count_show_frames(file.tags)) {
      message = "the frame is out of range";
      return false;
    }
    std::uint32_t root_frame = 0;
    std::uint32_t instance = 0;
    bool addressed = false;
    if (!root_instance_for_tag(file, addr.top, true, true, frame, root_frame, instance, addressed,
                               message)) {
      return false;
    }
    if (!addressed) {
      message = "no root-timeline instance is addressed by that placement";
      return false;
    }
    SwfKeyframeInsertResult result;
    if (!insert_instance_transform_keyframe(file, root_frame, instance, result)) {
      message = result.message;
      return false;
    }
    return true;
  }
  const SwfTag& sprite = file.tags[addr.top];
  if (sprite.code != tag::kDefineSprite) {
    message = "the placement parent is not a DefineSprite";
    return false;
  }
  std::vector<std::size_t> sprite_frames;
  for (std::size_t index = 0; index < sprite.children.size(); ++index) {
    if (sprite.children[index].code == tag::kShowFrame) {
      sprite_frames.push_back(index);
    }
  }
  if (frame >= sprite_frames.size()) {
    message = "the frame is out of range";
    return false;
  }
  const SwfTag& source = sprite.children[addr.child];
  if (source.payload.size() < 3u) {
    message = "the placement payload is too short";
    return false;
  }
  std::vector<std::byte> move_bytes(source.payload.begin(), source.payload.end());
  if ((std::to_integer<std::uint8_t>(move_bytes[0]) & 0x02u) != 0) {
    if (move_bytes.size() < 5u) {
      message = "the placement payload is too short";
      return false;
    }
    move_bytes.erase(move_bytes.begin() + 3, move_bytes.begin() + 5);
  }
  move_bytes[0] = static_cast<std::byte>((std::to_integer<std::uint8_t>(move_bytes[0]) & ~0x02u) | 0x01u);
  SwfTag move_tag;
  move_tag.code = tag::kPlaceObject2;
  std::vector<std::byte> child_bytes;
  if (!append_tag(child_bytes, move_tag, move_bytes)) {
    message = "the placement payload is too large";
    return false;
  }
  const SwfTag& target = sprite.children[sprite_frames[frame]];
  const std::size_t header_size = target.long_header ? 6 : 2;
  if (target.offset < header_size) {
    message = "the sprite child offset is out of range";
    return false;
  }
  const std::size_t header_start = target.offset - header_size;
  if (header_start > sprite.payload.size()) {
    message = "the sprite child offset is out of range";
    return false;
  }
  std::vector<std::byte> payload;
  payload.reserve(sprite.payload.size() + child_bytes.size());
  payload.insert(payload.end(), sprite.payload.begin(),
                 sprite.payload.begin() + static_cast<std::ptrdiff_t>(header_start));
  payload.insert(payload.end(), child_bytes.begin(), child_bytes.end());
  payload.insert(payload.end(),
                 sprite.payload.begin() + static_cast<std::ptrdiff_t>(header_start),
                 sprite.payload.end());
  return replace_flat_top(file, addr.top, std::move(payload), message);
}

}  // namespace fo4::swf

// --- Merged from swf_art.cpp ---
namespace fo4::swf {

namespace {

constexpr double kFixedPointOne = 65536.0;
constexpr double kFocalPointOne = 256.0;
constexpr double kMiterLimitOne = 256.0;
constexpr double kFontUnits = 1024.0;
constexpr double kFont3Units = 20480.0;
constexpr std::size_t kCurveSegments = 8;
constexpr std::uint8_t kSolidFill = 0x00;
constexpr std::uint8_t kFirstBitmapFill = 0x40;
constexpr std::uint8_t kLastBitmapFill = 0x43;
constexpr std::uint32_t kOpaqueBlack = 0xFF000000u;

struct Point {
  std::int64_t x{0};
  std::int64_t y{0};

  auto operator<=>(const Point&) const = default;
};

using StartIndex = std::map<Point, std::vector<std::size_t>>;

struct Edge {
  Point start;
  Point control;
  Point end;
  bool curve{false};
  std::size_t fill0{0};
  std::size_t fill1{0};
  std::size_t line{0};
};

ArtPoint twips_point(Point point) {
  return ArtPoint{static_cast<double>(point.x), static_cast<double>(point.y)};
}

std::vector<Edge> trace_edges(const SwfShape& shape) {
  std::vector<Edge> edges;
  Point pen;
  std::size_t fill0 = 0;
  std::size_t fill1 = 0;
  std::size_t line = 0;
  for (const SwfShapeRecord& record : shape.records) {
    switch (record.kind) {
      case SwfShapeRecordKind::move:
        pen = Point{record.x, record.y};
        break;
      case SwfShapeRecordKind::style_change:
        if (record.has_fill0 || record.fill0 != 0) {
          fill0 = record.fill0;
        }
        if (record.has_fill1 || record.fill1 != 0) {
          fill1 = record.fill1;
        }
        if (record.has_line || record.line != 0) {
          line = record.line;
        }
        break;
      case SwfShapeRecordKind::straight_edge: {
        const Point end{pen.x + record.x, pen.y + record.y};
        edges.push_back(Edge{pen, pen, end, false, fill0, fill1, line});
        pen = end;
        break;
      }
      case SwfShapeRecordKind::curved_edge: {
        const Point control{pen.x + record.control_x, pen.y + record.control_y};
        const Point end{control.x + record.x, control.y + record.y};
        edges.push_back(Edge{pen, control, end, true, fill0, fill1, line});
        pen = end;
        break;
      }
    }
  }
  return edges;
}

Edge reversed(Edge edge) {
  std::swap(edge.start, edge.end);
  return edge;
}

std::vector<Edge> fill_edges(const std::vector<Edge>& edges, std::size_t index) {
  std::vector<Edge> out;
  for (const Edge& edge : edges) {
    if (edge.fill0 == index) {
      out.push_back(edge);
    }
    if (edge.fill1 == index) {
      out.push_back(reversed(edge));
    }
  }
  return out;
}

StartIndex index_by_start(const std::vector<Edge>& edges) {
  StartIndex index;
  for (std::size_t edge = edges.size(); edge-- > 0;) {
    index[edges[edge].start].push_back(edge);
  }
  return index;
}

std::optional<std::size_t> take_unused_from(StartIndex& index, std::vector<bool>& used,
                                            Point from) {
  const auto bucket = index.find(from);
  if (bucket == index.end()) {
    return std::nullopt;
  }
  auto& starting = bucket->second;
  while (!starting.empty() && used[starting.back()]) {
    starting.pop_back();
  }
  if (starting.empty()) {
    return std::nullopt;
  }
  used[starting.back()] = true;
  return starting.back();
}

void append_edge(const Edge& edge, std::vector<ArtPoint>& out) {
  if (!edge.curve) {
    out.push_back(twips_point(edge.end));
    return;
  }
  const ArtPoint start = twips_point(edge.start);
  const ArtPoint control = twips_point(edge.control);
  const ArtPoint end = twips_point(edge.end);
  for (std::size_t index = 1; index < kCurveSegments; ++index) {
    const double t = static_cast<double>(index) / static_cast<double>(kCurveSegments);
    const double rest = 1.0 - t;
    out.push_back({rest * rest * start.x + 2.0 * rest * t * control.x + t * t * end.x,
                   rest * rest * start.y + 2.0 * rest * t * control.y + t * t * end.y});
  }
  out.push_back(end);
}

ArtContour contour_of(std::vector<ArtPoint> points, bool closed, double scale) {
  if (closed) {
    points.pop_back();
  }
  ArtContour contour;
  contour.closed = closed;
  contour.points.reserve(points.size());
  for (const ArtPoint& point : points) {
    contour.points.push_back({point.x * scale, point.y * scale});
  }
  return contour;
}

std::vector<ArtContour> fill_contours(const std::vector<Edge>& edges, std::size_t index,
                                      double scale) {
  const std::vector<Edge> directed = fill_edges(edges, index);
  std::vector<ArtContour> contours;
  std::vector<bool> used(directed.size(), false);
  StartIndex starts = index_by_start(directed);
  for (std::size_t first = 0; first < directed.size(); ++first) {
    if (used[first]) {
      continue;
    }
    used[first] = true;
    const Point origin = directed[first].start;
    Point pen = directed[first].end;
    std::vector<ArtPoint> points{twips_point(origin)};
    append_edge(directed[first], points);
    while (pen != origin) {
      const std::optional<std::size_t> next = take_unused_from(starts, used, pen);
      if (!next) {
        break;
      }
      append_edge(directed[*next], points);
      pen = directed[*next].end;
    }
    contours.push_back(contour_of(std::move(points), pen == origin, scale));
  }
  return contours;
}

std::vector<ArtContour> line_contours(const std::vector<Edge>& edges, std::size_t index,
                                      double scale) {
  std::vector<ArtContour> contours;
  std::vector<ArtPoint> points;
  bool connected = false;
  Point origin;
  Point pen;
  const auto flush = [&]() {
    if (connected) {
      contours.push_back(contour_of(std::move(points), pen == origin, scale));
    }
    points.clear();
    connected = false;
  };
  for (const Edge& edge : edges) {
    if (edge.line != index) {
      continue;
    }
    if (!connected || edge.start != pen) {
      flush();
      origin = edge.start;
      points.push_back(twips_point(edge.start));
    }
    append_edge(edge, points);
    pen = edge.end;
    connected = true;
  }
  flush();
  return contours;
}

bool is_bitmap_fill(std::uint8_t type) {
  return type >= kFirstBitmapFill && type <= kLastBitmapFill;
}

ArtFill fill_art(const SwfFillStyle& style) {
  ArtFill fill;
  fill.kind = style.type;
  fill.color = style.color;
  fill.bitmap_id = style.bitmap_id;
  fill.spread = style.spread;
  fill.interpolation = style.interpolation;
  if (style.focal_point) {
    fill.focal_point = *style.focal_point / kFocalPointOne;
  }
  const SwfMatrix matrix = style.matrix.value_or(SwfMatrix{});
  const double linear =
      is_bitmap_fill(style.type) ? kFixedPointOne * k_twips_per_pixel : kFixedPointOne;
  fill.matrix = {matrix.scale_x / linear,
                 matrix.rotate_skew0 / linear,
                 matrix.rotate_skew1 / linear,
                 matrix.scale_y / linear,
                 matrix.translate_x / k_twips_per_pixel,
                 matrix.translate_y / k_twips_per_pixel};
  for (const SwfGradientStop& stop : style.stops) {
    fill.stops.push_back({stop.ratio, stop.color});
  }
  return fill;
}

std::uint32_t line_colour(const SwfLineStyle& line) {
  if (!line.fill) {
    return line.color;
  }
  if (line.fill->type == kSolidFill) {
    return line.fill->color;
  }
  return line.fill->stops.empty() ? 0u : line.fill->stops.front().color;
}

ArtLine line_art(const SwfLineStyle& style, double scale) {
  ArtLine line;
  line.width = style.width * scale;
  line.color = line_colour(style);
  line.caps = static_cast<std::uint8_t>((style.flags >> 14) & 0x03u);
  line.joins = static_cast<std::uint8_t>((style.flags >> 12) & 0x03u);
  if (style.miter_limit) {
    line.miter_limit = *style.miter_limit / kMiterLimitOne;
  }
  return line;
}

}  // namespace

ArtShape shape_art(const SwfShape& shape, double scale) {
  ArtShape art;
  const std::vector<Edge> edges = trace_edges(shape);
  for (std::size_t index = 0; index < shape.fill_styles.size(); ++index) {
    ArtFill fill = fill_art(shape.fill_styles[index]);
    fill.contours = fill_contours(edges, index + 1, scale);
    if (!fill.contours.empty()) {
      art.fills.push_back(std::move(fill));
    }
  }
  for (std::size_t index = 0; index < shape.line_styles.size(); ++index) {
    ArtLine line = line_art(shape.line_styles[index], scale);
    line.contours = line_contours(edges, index + 1, scale);
    if (!line.contours.empty()) {
      art.lines.push_back(std::move(line));
    }
  }
  return art;
}

MovieArt movie_art(const SwfFile& file) {
  MovieArt art;
  std::set<std::uint16_t> shape_ids;
  std::set<std::uint16_t> bitmap_ids;
  std::set<std::uint16_t> font_ids;
  for (const SwfTag& tag : file.tags) {
    if (tag.shape) {
      ArtShape shape = shape_art(*tag.shape, 1.0 / k_twips_per_pixel);
      shape.character_id = tag.shape->shape_id;
      if ((!shape.fills.empty() || !shape.lines.empty()) &&
          shape_ids.insert(shape.character_id).second) {
        art.shapes.push_back(std::move(shape));
      }
    }
    if (tag.bitmap && bitmap_ids.count(tag.bitmap->character_id) == 0) {
      std::optional<std::vector<std::uint8_t>> png = bitmap_to_png(*tag.bitmap);
      if (png) {
        ArtBitmap bitmap;
        bitmap.character_id = tag.bitmap->character_id;
        bitmap.width = tag.bitmap->width;
        bitmap.height = tag.bitmap->height;
        bitmap.png = std::move(*png);
        bitmap_ids.insert(bitmap.character_id);
        art.bitmaps.push_back(std::move(bitmap));
      }
    }
    if (tag.font && font_ids.insert(tag.font->font_id).second) {
      ArtFont font;
      font.font_id = tag.font->font_id;
      const double units = tag.font->define_font3 ? kFont3Units : kFontUnits;
      SwfFillStyle solid;
      solid.type = kSolidFill;
      solid.color = kOpaqueBlack;
      for (std::size_t index = 0; index < tag.font->glyphs.size(); ++index) {
        SwfShape glyph;
        glyph.fill_styles.push_back(solid);
        glyph.records = tag.font->glyphs[index].records;
        ArtShape outline = shape_art(glyph, 1.0 / units);
        outline.character_id = static_cast<std::uint16_t>(index);
        font.glyphs.push_back(std::move(outline));
      }
      art.fonts.push_back(std::move(font));
    }
  }
  for (ArtShape& shape : art.shapes) {
    for (ArtFill& fill : shape.fills) {
      fill.bitmap_missing = is_bitmap_fill(fill.kind) && bitmap_ids.count(fill.bitmap_id) == 0;
    }
  }
  return art;
}

}  // namespace fo4::swf
