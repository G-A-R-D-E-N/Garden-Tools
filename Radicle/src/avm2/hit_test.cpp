#include <fo4/avm2/hit_test.hpp>
#include <fo4/avm2/display.hpp>
#include <fo4/avm2/swf_runtime.hpp>
#include <algorithm>
#include <array>
#include <cstddef>
#include <memory>
#include <vector>
#include <fo4/core/hash.hpp>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <utility>

namespace fo4::avm2 {

namespace {

bool inverse_map(const SnapshotMatrix& matrix, double x, double y, double& out_x, double& out_y) {
  const double determinant = matrix.a * matrix.d - matrix.b * matrix.c;
  if (determinant == 0.0) {
    return false;
  }
  const double dx = x - matrix.tx;
  const double dy = y - matrix.ty;
  out_x = (matrix.d * dx - matrix.c * dy) / determinant;
  out_y = (-matrix.b * dx + matrix.a * dy) / determinant;
  return true;
}

bool has_size(const DisplayObject& object) {
  return object.width() > 0.0 && object.height() > 0.0;
}

struct StageBounds {
  double min_x{0.0};
  double min_y{0.0};
  double max_x{0.0};
  double max_y{0.0};
};

void extend_bounds(StageBounds& bounds, bool& has_any, double x, double y) {
  if (!has_any) {
    bounds.min_x = bounds.max_x = x;
    bounds.min_y = bounds.max_y = y;
    has_any = true;
    return;
  }
  bounds.min_x = std::min(bounds.min_x, x);
  bounds.max_x = std::max(bounds.max_x, x);
  bounds.min_y = std::min(bounds.min_y, y);
  bounds.max_y = std::max(bounds.max_y, y);
}

bool local_bounds(const DisplayObject& object, StageBounds& out, bool include_hidden = false) {
  if (has_size(object)) {
    out.min_x = object.origin_x();
    out.min_y = object.origin_y();
    out.max_x = object.origin_x() + object.width();
    out.max_y = object.origin_y() + object.height();
    return true;
  }
  bool has_any = false;
  const std::shared_ptr<const ShapeGeometry> geometry = effective_shape_geometry(object);
  if (geometry != nullptr) {
    for (const ShapeEdge& edge : geometry->edges) {
      for (const ShapePoint& point : edge.points) {
        extend_bounds(out, has_any, point.x, point.y);
      }
    }
  }
  if (object.is_container()) {
    const auto& children = static_cast<const DisplayObjectContainer&>(object).children();
    for (const auto& child : children) {
      if (child == nullptr || (!include_hidden && !child->visible())) {
        continue;
      }
      StageBounds child_bounds;
      if (!local_bounds(*child, child_bounds, include_hidden)) {
        continue;
      }
      const SnapshotMatrix matrix = local_matrix(*child);
      const std::array<double, 4> xs{child_bounds.min_x, child_bounds.max_x, child_bounds.min_x,
                                     child_bounds.max_x};
      const std::array<double, 4> ys{child_bounds.min_y, child_bounds.min_y, child_bounds.max_y,
                                     child_bounds.max_y};
      for (std::size_t index = 0; index < xs.size(); ++index) {
        extend_bounds(out, has_any, matrix.a * xs[index] + matrix.c * ys[index] + matrix.tx,
                      matrix.b * xs[index] + matrix.d * ys[index] + matrix.ty);
      }
    }
  }
  return has_any;
}

bool inside_bounds(const DisplayObject& object, double x, double y) {
  StageBounds bounds;
  return local_bounds(object, bounds) && x >= bounds.min_x && x <= bounds.max_x &&
         y >= bounds.min_y && y <= bounds.max_y;
}

bool own_shape_or_box_hit(const DisplayObject& object, const ShapeGeometry& geometry, double x,
                          double y) {
  // A leaf without geometry must keep its box, since text and empty shapes still hit it.
  return shape_contains(geometry, x, y) ||
         (!object.is_container() && geometry.edges.empty() && inside_bounds(object, x, y));
}

bool hits_shape_or_bounds(const DisplayObject& object, double x, double y, bool shape_flag) {
  if (!shape_flag) {
    return inside_bounds(object, x, y);
  }
  // The flag must test the drawing and the children, so no empty box claims and no child fill misses.
  if (own_shape_or_box_hit(object, *effective_shape_geometry(object), x, y)) {
    return true;
  }
  if (!object.is_container()) {
    return false;
  }
  const auto& children = static_cast<const DisplayObjectContainer&>(object).children();
  for (const auto& child : children) {
    if (child == nullptr || !child->visible()) {
      continue;
    }
    double child_x = 0.0;
    double child_y = 0.0;
    if (!inverse_map(local_matrix(*child), x, y, child_x, child_y)) {
      continue;
    }
    if (hits_shape_or_bounds(*child, child_x, child_y, true)) {
      return true;
    }
  }
  return false;
}

bool chain_visible(const DisplayObject& object) {
  for (const DisplayObject* node = &object; node != nullptr; node = node->parent()) {
    if (!node->visible()) {
      return false;
    }
  }
  return true;
}

std::vector<const DisplayObject*> ancestry(const DisplayObject& object) {
  std::vector<const DisplayObject*> chain;
  for (const DisplayObject* node = &object; node != nullptr; node = node->parent()) {
    chain.push_back(node);
  }
  return chain;
}

bool stage_bounds(const DisplayObject& object, StageBounds& out) {
  StageBounds local;
  if (!local_bounds(object, local)) {
    return false;
  }
  std::array<double, 4> xs{local.min_x, local.max_x, local.min_x, local.max_x};
  std::array<double, 4> ys{local.min_y, local.min_y, local.max_y, local.max_y};
  for (const DisplayObject* node = &object; node != nullptr; node = node->parent()) {
    const SnapshotMatrix matrix = local_matrix(*node);
    for (std::size_t index = 0; index < xs.size(); ++index) {
      const double px = xs[index];
      const double py = ys[index];
      xs[index] = matrix.a * px + matrix.c * py + matrix.tx;
      ys[index] = matrix.b * px + matrix.d * py + matrix.ty;
    }
  }
  out.min_x = *std::min_element(xs.begin(), xs.end());
  out.max_x = *std::max_element(xs.begin(), xs.end());
  out.min_y = *std::min_element(ys.begin(), ys.end());
  out.max_y = *std::max_element(ys.begin(), ys.end());
  return true;
}

struct Pick {
  std::shared_ptr<DisplayObject> target;
  bool hit{false};
};

// Requires need_hit to be true wherever the caller reads the returned hit flag.
Pick pick_at(const std::shared_ptr<DisplayObject>& node, double x, double y, bool need_hit) {
  if (!node->visible()) {
    return {};
  }
  double local_x = 0.0;
  double local_y = 0.0;
  if (!inverse_map(local_matrix(*node), x, y, local_x, local_y)) {
    return {};
  }
  const bool need_child_hits = need_hit || !node->mouse_children();
  bool child_hit = false;
  std::shared_ptr<DisplayObject> child_target;
  if (node->is_container()) {
    const auto& children = static_cast<const DisplayObjectContainer&>(*node).children();
    for (auto child = children.rbegin(); child != children.rend(); ++child) {
      if (*child == nullptr) {
        continue;
      }
      const Pick picked = pick_at(*child, local_x, local_y, need_child_hits);
      // The walk must stop at the first target only where no caller reads this subtree's hit flag.
      if (picked.target != nullptr && !need_child_hits) {
        return {picked.target, false};
      }
      child_hit = child_hit || picked.hit;
      if (child_target == nullptr) {
        child_target = picked.target;
      }
    }
  }
  // A subtree must be walked once per pick, so the hit flag and the target come from the same walk.
  const bool hit = child_hit || own_shape_or_box_hit(*node, *effective_shape_geometry(*node),
                                                     local_x, local_y);
  if (node->is_container() && node->mouse_children() && child_target != nullptr) {
    return {child_target, hit};
  }
  if (node->mouse_enabled() && hit) {
    return {node, hit};
  }
  return {nullptr, hit};
}

}  // namespace

bool display_bounds(const DisplayObject& object, const DisplayObject* target, double& x, double& y,
                    double& width, double& height) {
  StageBounds local;
  local_bounds(object, local, true);
  std::array<double, 4> xs{local.min_x, local.max_x, local.min_x, local.max_x};
  std::array<double, 4> ys{local.min_y, local.min_y, local.max_y, local.max_y};
  const auto apply = [&xs, &ys](const SnapshotMatrix& matrix) {
    for (std::size_t index = 0; index < xs.size(); ++index) {
      const double px = xs[index];
      const double py = ys[index];
      xs[index] = matrix.a * px + matrix.c * py + matrix.tx;
      ys[index] = matrix.b * px + matrix.d * py + matrix.ty;
    }
  };
  bool mapped = true;
  if (target == nullptr) {
    apply(local_matrix(object));
  } else if (target != &object) {
    const DisplayObject* node = &object;
    for (; node != nullptr && node != target; node = node->parent()) {
      apply(local_matrix(*node));
    }
    for (std::size_t index = 0; node == nullptr && index < xs.size() && mapped; ++index) {
      mapped = stage_to_local(*target, xs[index], ys[index], xs[index], ys[index]);
    }
  }
  if (!mapped) {
    x = y = width = height = 0.0;
    return false;
  }
  x = *std::min_element(xs.begin(), xs.end());
  y = *std::min_element(ys.begin(), ys.end());
  width = *std::max_element(xs.begin(), xs.end()) - x;
  height = *std::max_element(ys.begin(), ys.end()) - y;
  return true;
}

bool stage_to_local(const DisplayObject& object, double x, double y, double& local_x,
                    double& local_y) {
  const std::vector<const DisplayObject*> chain = ancestry(object);
  double px = x;
  double py = y;
  for (auto node = chain.rbegin(); node != chain.rend(); ++node) {
    double next_x = 0.0;
    double next_y = 0.0;
    if (!inverse_map(local_matrix(**node), px, py, next_x, next_y)) {
      return false;
    }
    px = next_x;
    py = next_y;
  }
  local_x = px;
  local_y = py;
  return true;
}

bool hit_test_point(const DisplayObject& object, double x, double y) {
  return hit_test_point(object, x, y, false);
}

bool hit_test_point(const DisplayObject& object, double x, double y, bool shape_flag) {
  double local_x = 0.0;
  double local_y = 0.0;
  return chain_visible(object) && stage_to_local(object, x, y, local_x, local_y) &&
         hits_shape_or_bounds(object, local_x, local_y, shape_flag);
}

bool hit_test_object(const DisplayObject& first, const DisplayObject& second) {
  if (!chain_visible(first) || !chain_visible(second)) {
    return false;
  }
  StageBounds a;
  StageBounds b;
  if (!stage_bounds(first, a) || !stage_bounds(second, b)) {
    return false;
  }
  return a.min_x <= b.max_x && b.min_x <= a.max_x && a.min_y <= b.max_y && b.min_y <= a.max_y;
}

std::shared_ptr<DisplayObject> mouse_target_at(const std::shared_ptr<DisplayObject>& root, double x,
                                               double y) {
  if (root == nullptr) {
    return nullptr;
  }
  return pick_at(root, x, y, false).target;
}

}  // namespace fo4::avm2

namespace fo4::avm2 {

namespace {

constexpr double kPi = 3.14159265358979323846;

}  // namespace

SnapshotMatrix local_matrix(const DisplayObject& object) {
  const double radians = object.rotation() * kPi / 180.0;
  const double cosine = std::cos(radians);
  const double sine = std::sin(radians);
  SnapshotMatrix matrix;
  matrix.a = cosine * object.scale_x();
  matrix.b = sine * object.scale_x();
  matrix.c = -sine * object.scale_y();
  matrix.d = cosine * object.scale_y();
  if (object.linear_matrix()) {
    const auto& linear = *object.linear_matrix();
    matrix.a = linear[0];
    matrix.b = linear[1];
    matrix.c = linear[2];
    matrix.d = linear[3];
  }
  matrix.tx = object.x();
  matrix.ty = object.y();
  return matrix;
}

SnapshotMatrix compose_matrix(const SnapshotMatrix& parent, const SnapshotMatrix& child) {
  SnapshotMatrix result;
  result.a = parent.a * child.a + parent.c * child.b;
  result.b = parent.b * child.a + parent.d * child.b;
  result.c = parent.a * child.c + parent.c * child.d;
  result.d = parent.b * child.c + parent.d * child.d;
  result.tx = parent.a * child.tx + parent.c * child.ty + parent.tx;
  result.ty = parent.b * child.tx + parent.d * child.ty + parent.ty;
  return result;
}

namespace {

constexpr double kOffsetLimit = 2147483647.0;

std::int32_t color_offset(double value) {
  if (std::isnan(value)) {
    return 0;
  }
  return static_cast<std::int32_t>(std::clamp(value, -kOffsetLimit - 1.0, kOffsetLimit));
}

SnapshotEntryKind entry_kind(const DisplayObject& object) {
  if (object.is_text_field()) {
    return SnapshotEntryKind::Text;
  }
  if (object.is_static_text()) {
    return SnapshotEntryKind::Shape;
  }
  const Class* klass = object.display_class();
  if (klass != nullptr) {
    if (klass->name.find("Bitmap") != std::string::npos) {
      return SnapshotEntryKind::Bitmap;
    }
    if (klass->name.find("Shape") != std::string::npos) {
      return SnapshotEntryKind::Shape;
    }
  }
  return SnapshotEntryKind::DisplayObject;
}

SnapshotEntry make_entry(const DisplayObject& object, const std::string& path,
                         const SnapshotMatrix& matrix) {
  SnapshotEntry entry;
  entry.kind = entry_kind(object);
  entry.character_id = object.character_id();
  entry.clip_depth = object.clip_depth();
  entry.blend_mode = object.blend_mode();
  entry.visible = object.visible();
  entry.alpha = object.alpha();
  entry.path = path;
  entry.name = object.name();
  entry.matrix = matrix;
  entry.color.red_multiplier = object.color_multiply()[0];
  entry.color.green_multiplier = object.color_multiply()[1];
  entry.color.blue_multiplier = object.color_multiply()[2];
  entry.color.alpha_multiplier = object.color_multiply()[3] * object.alpha();
  entry.color.red_offset = color_offset(object.color_add()[0]);
  entry.color.green_offset = color_offset(object.color_add()[1]);
  entry.color.blue_offset = color_offset(object.color_add()[2]);
  entry.color.alpha_offset = color_offset(object.color_add()[3]);
  entry.filter_count = object.filters().size();
  entry.ratio = object.ratio();
  entry.cache_as_bitmap = object.cache_as_bitmap();
  entry.placed_filters = object.placed_filters();
  entry.geometry = effective_shape_geometry(object);
  const DrawnArt drawn = drawn_art_of(object);
  entry.drawn_key = drawn.key;
  entry.drawn_revision = drawn.revision;
  entry.drawn_art = drawn.shape;
  if (object.is_text_field()) {
    const auto& text_field = static_cast<const TextFieldObject&>(object);
    for (const TextRun& run : text_field.runs()) {
      SnapshotTextRun snapshot_run;
      snapshot_run.font_id = run.font_id;
      snapshot_run.font_size = run.font_size;
      snapshot_run.x = run.x;
      snapshot_run.y = run.y;
      snapshot_run.color = run.color;
      for (const GlyphPlacement& glyph : run.glyphs) {
        SnapshotGlyph snapshot_glyph;
        snapshot_glyph.font_id = run.font_id;
        snapshot_glyph.glyph_id = glyph.glyph_id;
        snapshot_glyph.x = glyph.x;
        snapshot_glyph.advance = glyph.advance;
        snapshot_run.glyphs.push_back(snapshot_glyph);
      }
      entry.runs.push_back(std::move(snapshot_run));
    }
  }
  return entry;
}

void walk(const DisplayObject& object, const std::string& path, const SnapshotMatrix& parent,
          bool root, std::vector<SnapshotEntry>& entries) {
  const SnapshotMatrix matrix =
      root ? local_matrix(object) : compose_matrix(parent, local_matrix(object));
  entries.push_back(make_entry(object, path, matrix));
  if (!object.is_container()) {
    return;
  }
  const auto& container = static_cast<const DisplayObjectContainer&>(object);
  for (std::size_t index = 0; index < container.children().size(); ++index) {
    const auto& child = container.children()[index];
    if (child == nullptr) {
      continue;
    }
    walk(*child, path + "/" + std::to_string(index), matrix, false, entries);
  }
}

class Hasher {
 public:
  void bytes(const void* data, std::size_t size) {
    const auto* raw = static_cast<const unsigned char*>(data);
    for (std::size_t index = 0; index < size; ++index) {
      hash_ ^= raw[index];
      hash_ *= k_fnv64_prime;
    }
  }
  void u8(std::uint8_t value) { bytes(&value, sizeof(value)); }
  void u16(std::uint16_t value) { bytes(&value, sizeof(value)); }
  void u32(std::uint32_t value) { bytes(&value, sizeof(value)); }
  void i32(std::int32_t value) { bytes(&value, sizeof(value)); }
  void f64(double value) { bytes(&value, sizeof(value)); }
  void text(const std::string& value) {
    u32(static_cast<std::uint32_t>(value.size()));
    bytes(value.data(), value.size());
  }
  std::uint64_t value() const noexcept { return hash_; }

 private:
  std::uint64_t hash_{k_fnv64_offset};
};

void hash_filter(Hasher& hasher, const swf::SwfFilter& filter) {
  hasher.u8(filter.id);
  hasher.u32(filter.color);
  hasher.u32(filter.highlight_color);
  hasher.u32(static_cast<std::uint32_t>(filter.gradient_colors.size()));
  for (const std::uint32_t color : filter.gradient_colors) {
    hasher.u32(color);
  }
  hasher.u32(static_cast<std::uint32_t>(filter.gradient_ratios.size()));
  for (const std::uint8_t ratio : filter.gradient_ratios) {
    hasher.u8(ratio);
  }
  hasher.f64(filter.blur_x);
  hasher.f64(filter.blur_y);
  hasher.f64(filter.angle);
  hasher.f64(filter.distance);
  hasher.f64(filter.strength);
  hasher.u8(filter.inner ? 1 : 0);
  hasher.u8(filter.knockout ? 1 : 0);
  hasher.u8(filter.composite_source ? 1 : 0);
  hasher.u8(filter.on_top ? 1 : 0);
  hasher.u8(filter.passes);
  hasher.u8(filter.matrix_columns);
  hasher.u8(filter.matrix_rows);
  hasher.f64(filter.divisor);
  hasher.f64(filter.bias);
  hasher.u32(static_cast<std::uint32_t>(filter.matrix.size()));
  for (const float value : filter.matrix) {
    hasher.f64(value);
  }
  hasher.u32(filter.default_color);
  hasher.u8(filter.clamp ? 1 : 0);
  hasher.u8(filter.preserve_alpha ? 1 : 0);
}

}  // namespace

FrameSnapshot build_frame_snapshot(const DisplayObject& root) {
  FrameSnapshot snapshot;
  walk(root, std::string{}, SnapshotMatrix{}, true, snapshot.entries);
  return snapshot;
}

std::uint64_t snapshot_hash(const FrameSnapshot& snapshot) {
  Hasher hasher;
  hasher.u32(static_cast<std::uint32_t>(snapshot.entries.size()));
  for (const SnapshotEntry& entry : snapshot.entries) {
    hasher.u8(static_cast<std::uint8_t>(entry.kind));
    hasher.u32(entry.character_id);
    hasher.i32(entry.clip_depth);
    hasher.u8(entry.blend_mode);
    hasher.u8(entry.visible ? 1 : 0);
    hasher.f64(entry.alpha);
    hasher.text(entry.path);
    hasher.text(entry.name);
    hasher.f64(entry.matrix.a);
    hasher.f64(entry.matrix.b);
    hasher.f64(entry.matrix.c);
    hasher.f64(entry.matrix.d);
    hasher.f64(entry.matrix.tx);
    hasher.f64(entry.matrix.ty);
    hasher.f64(entry.color.red_multiplier);
    hasher.f64(entry.color.green_multiplier);
    hasher.f64(entry.color.blue_multiplier);
    hasher.f64(entry.color.alpha_multiplier);
    hasher.i32(entry.color.red_offset);
    hasher.i32(entry.color.green_offset);
    hasher.i32(entry.color.blue_offset);
    hasher.i32(entry.color.alpha_offset);
    hasher.u32(static_cast<std::uint32_t>(entry.filter_count));
    hasher.u8(entry.ratio.has_value() ? 1 : 0);
    hasher.u16(entry.ratio.value_or(0));
    hasher.u8(entry.cache_as_bitmap ? 1 : 0);
    hasher.u32(static_cast<std::uint32_t>(entry.placed_filters.size()));
    for (const swf::SwfFilter& filter : entry.placed_filters) {
      hash_filter(hasher, filter);
    }
    static const ShapeGeometry kNoEdges;
    const ShapeGeometry& geometry = entry.geometry ? *entry.geometry : kNoEdges;
    hasher.u32(static_cast<std::uint32_t>(geometry.edges.size()));
    for (const ShapeEdge& edge : geometry.edges) {
      hasher.u32(edge.fill0);
      hasher.u32(edge.fill1);
      hasher.u32(static_cast<std::uint32_t>(edge.points.size()));
      for (const ShapePoint& point : edge.points) {
        hasher.f64(point.x);
        hasher.f64(point.y);
      }
    }
    hasher.u32(static_cast<std::uint32_t>(entry.runs.size()));
    for (const SnapshotTextRun& run : entry.runs) {
      hasher.u16(run.font_id);
      hasher.f64(run.font_size);
      hasher.f64(run.x);
      hasher.f64(run.y);
      hasher.u32(run.color);
      hasher.u32(static_cast<std::uint32_t>(run.glyphs.size()));
      for (const SnapshotGlyph& glyph : run.glyphs) {
        hasher.u16(glyph.font_id);
        hasher.u16(glyph.glyph_id);
        hasher.f64(glyph.x);
        hasher.f64(glyph.advance);
      }
    }
  }
  hasher.u32(static_cast<std::uint32_t>(snapshot.sounds.size()));
  for (const SnapshotSoundEvent& sound : snapshot.sounds) {
    hasher.u8(static_cast<std::uint8_t>(sound.kind));
    hasher.u16(sound.sound_id);
    hasher.f64(sound.volume);
    hasher.u32(sound.loops);
  }
  return hasher.value();
}

void SoundEventQueue::append_to(std::vector<SnapshotSoundEvent>& snapshot) {
  snapshot.insert(snapshot.end(), events_.begin(), events_.end());
  events_.clear();
}

}  // namespace fo4::avm2
