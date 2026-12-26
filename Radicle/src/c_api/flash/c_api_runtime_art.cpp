#include "fo4/c_api_runtime_art.h"
#include "fo4/c_api_swf.h"

#include "../core/c_api_env_internal.hpp"
#include "c_api_runtime_internal.hpp"
#include "c_api_swf_internal.hpp"

#include "fo4/avm2/swf_runtime.hpp"
#include "fo4/swf/swf.hpp"
#include "fo4/swf/swf_text_edit.hpp"
#include "fo4/swf/swf_display.hpp"
#include "fo4/swf/swf_layout.hpp"

#include <map>

// --- c_api_runtime_art.cpp ---
using radicle_c_detail::clear_error;
using radicle_c_detail::fail;
using radicle_c_env_detail::guarded;

namespace radicle_art_detail {

namespace {

std::uint8_t flag_of(bool value) { return static_cast<std::uint8_t>(value ? 1 : 0); }

void push_contour(const fo4::swf::ArtContour& contour, ShapeStore& store) {
  radicle_art_contour out{};
  out.point_count = contour.points.size();
  out.closed = flag_of(contour.closed);
  for (const fo4::swf::ArtPoint& point : contour.points) {
    store.points.push_back(radicle_art_point{point.x, point.y});
  }
  store.contours.push_back(out);
}

// Fill contours must be pushed before line contours, so one cursor per array walks them in step.
void link_pointers(ShapeStore& store) {
  std::size_t stop_at = 0;
  std::size_t contour_at = 0;
  std::size_t point_at = 0;
  const auto link_contours = [&](std::size_t count) {
    const radicle_art_contour* first = store.contours.data() + contour_at;
    for (std::size_t index = 0; index < count; ++index) {
      radicle_art_contour& contour = store.contours[contour_at++];
      contour.points = store.points.data() + point_at;
      point_at += contour.point_count;
    }
    return first;
  };
  for (radicle_art_fill& fill : store.fills) {
    fill.stops = store.stops.data() + stop_at;
    stop_at += fill.stop_count;
    fill.contours = link_contours(fill.contour_count);
  }
  for (radicle_art_line& line : store.lines) {
    line.contours = link_contours(line.contour_count);
  }
  store.shape.fills = store.fills.data();
  store.shape.lines = store.lines.data();
}

}  // namespace

std::unique_ptr<ShapeStore> store_shape(const fo4::swf::ArtShape& source,
                                        std::uint16_t character_id) {
  auto store = std::make_unique<ShapeStore>();
  for (const fo4::swf::ArtFill& fill : source.fills) {
    radicle_art_fill out{};
    out.kind = fill.kind;
    out.color = fill.color;
    out.bitmap_id = fill.bitmap_id;
    out.spread = fill.spread;
    out.interpolation = fill.interpolation;
    out.focal_point = fill.focal_point;
    for (std::size_t index = 0; index < 6; ++index) {
      out.matrix[index] = fill.matrix[index];
    }
    out.stop_count = fill.stops.size();
    out.contour_count = fill.contours.size();
    out.bitmap_missing = flag_of(fill.bitmap_missing);
    for (const fo4::swf::ArtGradientStop& stop : fill.stops) {
      store->stops.push_back(radicle_art_gradient_stop{stop.ratio, stop.color});
    }
    for (const fo4::swf::ArtContour& contour : fill.contours) {
      push_contour(contour, *store);
    }
    store->fills.push_back(out);
  }
  for (const fo4::swf::ArtLine& line : source.lines) {
    radicle_art_line out{};
    out.width = line.width;
    out.color = line.color;
    out.caps = line.caps;
    out.joins = line.joins;
    out.miter_limit = line.miter_limit;
    out.contour_count = line.contours.size();
    for (const fo4::swf::ArtContour& contour : line.contours) {
      push_contour(contour, *store);
    }
    store->lines.push_back(out);
  }
  link_pointers(*store);
  store->shape.character_id = character_id;
  store->shape.fill_count = store->fills.size();
  store->shape.line_count = store->lines.size();
  return store;
}

void fill_placed_filters(const fo4::avm2::SnapshotEntry& entry,
                         std::vector<radicle_snapshot_filter>& out) {
  out.clear();
  for (const fo4::swf::SwfFilter& filter : entry.placed_filters) {
    radicle_snapshot_filter item{};
    item.kind = filter.id;
    item.color = filter.color;
    item.highlight_color = filter.highlight_color;
    item.blur_x = filter.blur_x;
    item.blur_y = filter.blur_y;
    item.angle = filter.angle;
    item.distance = filter.distance;
    item.strength = filter.strength;
    item.inner = flag_of(filter.inner);
    item.knockout = flag_of(filter.knockout);
    item.composite_source = flag_of(filter.composite_source);
    item.on_top = flag_of(filter.on_top);
    item.passes = filter.passes;
    item.matrix_columns = filter.matrix_columns;
    item.matrix_rows = filter.matrix_rows;
    item.divisor = filter.divisor;
    item.bias = filter.bias;
    item.default_color = filter.default_color;
    item.clamp = flag_of(filter.clamp);
    item.preserve_alpha = flag_of(filter.preserve_alpha);
    item.gradient_count = filter.gradient_colors.size();
    item.gradient_colors = filter.gradient_colors.empty() ? nullptr : filter.gradient_colors.data();
    item.gradient_ratios = filter.gradient_ratios.empty() ? nullptr : filter.gradient_ratios.data();
    item.matrix_count = filter.matrix.size();
    item.matrix = filter.matrix.empty() ? nullptr : filter.matrix.data();
    out.push_back(item);
  }
}

}  // namespace radicle_art_detail

namespace radicle_art_detail {

struct BitmapStore {
  std::vector<std::uint8_t> png;
  radicle_art_bitmap bitmap{};
};

struct FontStore {
  std::vector<std::unique_ptr<ShapeStore>> glyphs;
  std::vector<radicle_art_shape> glyph_shapes;
  radicle_art_font font{};
};

}  // namespace radicle_art_detail

struct radicle_art {
  std::vector<std::unique_ptr<radicle_art_detail::ShapeStore>> shapes;
  std::vector<std::unique_ptr<radicle_art_detail::BitmapStore>> bitmaps;
  std::vector<std::unique_ptr<radicle_art_detail::FontStore>> fonts;
};

namespace {

template <typename Store, typename Out, typename Field>
radicle_status art_at(const radicle_art* art, const std::vector<std::unique_ptr<Store>> radicle_art::*member,
                      size_t index, Out* out, Field Store::*field, const char* msg) {
  clear_error();
  if (out) *out = Out();
  if (art == nullptr || out == nullptr || index >= (art->*member).size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, msg);
  }
  return guarded("unknown exception while reading art entry", [&] {
    *out = (art->*member)[index].get()->*field;
    return RADICLE_STATUS_OK;
  });
}

}  // namespace

extern "C" {

radicle_status radicle_movie_art_open(radicle_movie* movie, radicle_art** out_art) {
  clear_error();
  if (out_art) *out_art = nullptr;
  if (movie == nullptr || movie->file == nullptr || out_art == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "movie and out_art are required");
  }
  return guarded("unknown exception while building the art table", [&] {
    const fo4::swf::MovieArt source = fo4::swf::movie_art(*movie->file);
    auto art = std::make_unique<radicle_art>();
    for (const fo4::swf::ArtShape& shape : source.shapes) {
      art->shapes.push_back(radicle_art_detail::store_shape(shape, shape.character_id));
    }
    for (const fo4::swf::ArtBitmap& bitmap : source.bitmaps) {
      auto stored = std::make_unique<radicle_art_detail::BitmapStore>();
      stored->png = bitmap.png;
      stored->bitmap = radicle_art_bitmap{bitmap.character_id, bitmap.width, bitmap.height,
                                          stored->png.size(), stored->png.data()};
      art->bitmaps.push_back(std::move(stored));
    }
    for (const fo4::swf::ArtFont& font : source.fonts) {
      auto stored = std::make_unique<radicle_art_detail::FontStore>();
      for (const fo4::swf::ArtShape& glyph : font.glyphs) {
        stored->glyphs.push_back(radicle_art_detail::store_shape(glyph, glyph.character_id));
      }
      for (const auto& glyph : stored->glyphs) {
        stored->glyph_shapes.push_back(glyph->shape);
      }
      stored->font = radicle_art_font{font.font_id, stored->glyph_shapes.size(),
                                      stored->glyph_shapes.data()};
      art->fonts.push_back(std::move(stored));
    }
    *out_art = art.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_art_destroy(radicle_art* art) { delete art; }

size_t radicle_art_shape_count(const radicle_art* art) {
  return art == nullptr ? 0 : art->shapes.size();
}

radicle_status radicle_art_shape_at(const radicle_art* art, size_t index, radicle_art_shape* out_shape) {
  return art_at(art, &radicle_art::shapes, index, out_shape, &radicle_art_detail::ShapeStore::shape,
                "the art shape index is out of range");
}

size_t radicle_art_bitmap_count(const radicle_art* art) {
  return art == nullptr ? 0 : art->bitmaps.size();
}

radicle_status radicle_art_bitmap_at(const radicle_art* art, size_t index, radicle_art_bitmap* out_bitmap) {
  return art_at(art, &radicle_art::bitmaps, index, out_bitmap, &radicle_art_detail::BitmapStore::bitmap,
                "the art bitmap index is out of range");
}

size_t radicle_art_font_count(const radicle_art* art) {
  return art == nullptr ? 0 : art->fonts.size();
}

radicle_status radicle_art_font_at(const radicle_art* art, size_t index, radicle_art_font* out_font) {
  return art_at(art, &radicle_art::fonts, index, out_font, &radicle_art_detail::FontStore::font,
                "the art font index is out of range");
}

radicle_status radicle_runtime_snapshot_entry_extra_at(const radicle_runtime_snapshot* snapshot,  size_t index, 
    radicle_snapshot_entry_extra* out_extra) {
  clear_error();
  if (out_extra) *out_extra = {};
  if (snapshot == nullptr || out_extra == nullptr || index >= snapshot->frame.entries.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the snapshot entry index is out of range");
  }
  const fo4::avm2::SnapshotEntry& entry = snapshot->frame.entries[index];
  const std::vector<radicle_snapshot_filter>& filters = snapshot->filters[index];
  out_extra->drawn_key = entry.drawn_key;
  out_extra->drawn_revision = entry.drawn_revision;
  out_extra->placed_filter_count = filters.size();
  out_extra->placed_filters = filters.empty() ? nullptr : filters.data();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_runtime_snapshot_drawn_at(const radicle_runtime_snapshot* snapshot,  size_t index, 
    radicle_art_shape* out_shape) {
  clear_error();
  if (out_shape) *out_shape = {};
  if (snapshot == nullptr || out_shape == nullptr || index >= snapshot->frame.entries.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the snapshot entry index is out of range");
  }
  const fo4::avm2::SnapshotEntry& entry = snapshot->frame.entries[index];
  if (entry.drawn_art == nullptr) return fail(RADICLE_STATUS_NOT_FOUND, "the snapshot entry has no drawn shape");
  std::unique_ptr<radicle_art_detail::ShapeStore>& cached = snapshot->drawn[index];
  if (cached == nullptr) cached = radicle_art_detail::store_shape(*entry.drawn_art, 0);
  *out_shape = cached->shape;
  return RADICLE_STATUS_OK;
}

}  // extern "C"

// --- c_api_swf_display.cpp ---
struct radicle_swf_frames {
  fo4::swf::SwfDisplayList display;
  std::shared_ptr<radicle_swf_detail::revision_state> revision;
  std::uint64_t built_revision{0};
};

namespace {

// Invariant: every accessor must fail once the movie revision this list copied has moved.
bool stale(const radicle_swf_frames* frames) {
  return frames != nullptr && frames->revision &&
         frames->revision->revision != frames->built_revision;
}

radicle_status fail_stale() {
  return fail(RADICLE_STATUS_INVALID_ARGUMENT,
              "this frame list was built before the movie was edited; reopen it");
}

const fo4::swf::SwfDisplayTimeline* timeline_at(const radicle_swf_frames* frames, std::size_t index) {
  if (frames == nullptr || index >= frames->display.timelines.size()) return nullptr;
  return &frames->display.timelines[index];
}

const fo4::swf::SwfDisplayFrame* frame_at(const radicle_swf_frames* frames, std::size_t timeline,
                                          std::size_t frame) {
  const auto* found = timeline_at(frames, timeline);
  if (found == nullptr || frame >= found->frames.size()) return nullptr;
  return &found->frames[frame];
}

radicle_swf_transform to_transform(const fo4::swf::SwfTransform& value) {
  radicle_swf_transform out{};
  out.scale_x = value.scale_x;
  out.rotate_skew0 = value.rotate_skew0;
  out.rotate_skew1 = value.rotate_skew1;
  out.scale_y = value.scale_y;
  out.translate_x = value.translate_x;
  out.translate_y = value.translate_y;
  return out;
}

radicle_swf_bounds to_bounds(const fo4::swf::SwfBounds& value) {
  radicle_swf_bounds out{};
  out.x = value.x;
  out.y = value.y;
  out.width = value.width;
  out.height = value.height;
  return out;
}

// Invariant: after this, every create and transform index of the list is a flat radicle_swf_tag_at index.
bool to_flat_indices(const fo4::swf::SwfFile& file, fo4::swf::SwfDisplayList& display) {
  std::map<std::uint16_t, std::vector<std::size_t>> flat_by_timeline;
  for (auto& timeline : display.timelines) {
    for (auto& frame : timeline.frames) {
      for (auto& instance : frame.instances) {
        auto cached = flat_by_timeline.find(instance.timeline_id);
        if (cached == flat_by_timeline.end()) {
          std::vector<std::size_t> positions;
          if (!radicle_swf_detail::timeline_flat_indices(file, instance.timeline_id, positions)) return false;
          cached = flat_by_timeline.emplace(instance.timeline_id, std::move(positions)).first;
        }
        const std::vector<std::size_t>& flat = cached->second;
        if (instance.create_tag_index >= flat.size()) return false;
        instance.create_tag_index = flat[instance.create_tag_index];
        if (!instance.transform_tag_index) continue;
        if (*instance.transform_tag_index >= flat.size()) return false;
        instance.transform_tag_index = flat[*instance.transform_tag_index];
      }
    }
  }
  return true;
}

radicle_status build_checked_display(const fo4::swf::SwfFile& file, fo4::swf::SwfDisplayList& display) {
  fo4::swf::SwfDisplayOptions options;
  options.apply_frame_control = true;
  display = fo4::swf::build_display_list(file, options);
  if (display.status != fo4::swf::SwfTimelineStatus::ok) {
    return fail(RADICLE_STATUS_PARSE_ERROR,
                display.message.empty() ? "the display list did not build" : display.message.c_str());
  }
  if (!to_flat_indices(file, display)) return fail(RADICLE_STATUS_PARSE_ERROR, "the display list does not address the movie's tags");
  return RADICLE_STATUS_OK;
}

template <typename Out, typename Fill>
radicle_status frame_instance_at(const radicle_swf_frames* frames, size_t timeline, size_t frame,
                                 size_t index, Out* out, const char* req_msg, Fill&& fill) {
  clear_error();
  if (out) *out = Out();
  if (stale(frames)) return fail_stale();
  const auto* found = frame_at(frames, timeline, frame);
  if (found == nullptr || out == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, req_msg);
  if (index >= found->instances.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the instance index is out of range");
  }
  fill(found->instances[index], *out);
  return RADICLE_STATUS_OK;
}

}  // namespace

extern "C" {

radicle_status radicle_swf_frames_open(const radicle_swf* swf, radicle_swf_frames** out_frames) {
  clear_error();
  if (out_frames) *out_frames = nullptr;
  if (!radicle_c_detail::all_present(swf, out_frames)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf and out_frames are required");
  return guarded("unknown exception while building the display list", [&] {
    std::unique_ptr<radicle_swf_frames> frames(new radicle_swf_frames());
    const auto status = build_checked_display(swf->file, frames->display);
    if (status != RADICLE_STATUS_OK) return status;
    frames->revision = swf->revision;
    frames->built_revision = swf->revision ? swf->revision->revision : 0;
    *out_frames = frames.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_swf_frames_destroy(radicle_swf_frames* frames) { delete frames; }

size_t radicle_swf_frames_timeline_count(const radicle_swf_frames* frames) {
  clear_error();
  if (stale(frames)) {
    fail_stale();
    return 0;
  }
  return frames == nullptr ? 0 : frames->display.timelines.size();
}

radicle_status radicle_swf_frames_timeline_at(const radicle_swf_frames* frames,  size_t index, 
    uint16_t* out_character_id,  size_t* out_frame_count) {
  clear_error();
  radicle_c_detail::zero_outs(out_character_id, out_frame_count);
  if (stale(frames)) return fail_stale();
  const auto* found = timeline_at(frames, index);
  if (found == nullptr || out_character_id == nullptr || out_frame_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "frames, an in-range index and both outputs are required");
  }
  *out_character_id = found->character_id;
  *out_frame_count = found->frames.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_swf_frames_instance_count(const radicle_swf_frames* frames,  size_t timeline,  size_t frame, 
    size_t* out_count) {
  clear_error();
  if (out_count) *out_count = 0;
  if (stale(frames)) return fail_stale();
  const auto* found = frame_at(frames, timeline, frame);
  if (found == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "frames, an in-range timeline and frame, and out_count are required");
  }
  *out_count = found->instances.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_swf_frames_instance_at(const radicle_swf_frames* frames,  size_t timeline,  size_t frame, 
    size_t index,  radicle_swf_frames_instance* out_instance) {
  return frame_instance_at(
      frames, timeline, frame, index, out_instance,
      "frames, an in-range timeline and frame, and out_instance are required",
      [](const auto& source, radicle_swf_frames_instance& instance) {
        instance.instance_id = source.instance_id;
        instance.timeline_frame = source.timeline_frame;
        instance.depth = source.depth;
        instance.character_id = source.character_id;
        instance.timeline_id = source.timeline_id;
        instance.clip_depth = source.clip_depth.value_or(0);
        instance.is_sprite = source.is_sprite ? 1 : 0;
        instance.has_bounds = source.has_bounds ? 1 : 0;
        instance.has_clip_depth = source.clip_depth ? 1 : 0;
        instance.transform = to_transform(source.transform);
        instance.world_transform = to_transform(source.world_transform);
        instance.bounds = to_bounds(source.bounds);
        instance.name = source.name.c_str();
        instance.path = source.path.c_str();
        instance.create_tag_index = static_cast<std::uint32_t>(source.create_tag_index);
        instance.transform_tag_index =
            source.transform_tag_index ? static_cast<std::uint32_t>(*source.transform_tag_index) : UINT32_MAX;
        instance.has_ratio = source.ratio ? 1 : 0;
        instance.ratio = source.ratio.value_or(0);
      });
}

radicle_status radicle_swf_frames_instance_effects(const radicle_swf_frames* frames,  size_t timeline,  size_t frame, 
    size_t index,  radicle_swf_frames_effects* out_effects) {
  return frame_instance_at(
      frames, timeline, frame, index, out_effects,
      "frames, an in-range timeline and frame, and out_effects are required",
      [](const auto& source, radicle_swf_frames_effects& effects) {
        for (int i = 0; i < 4; ++i) {
          effects.color_multiply[i] = 256;
        }
        if (source.world_color_transform) {
          effects.has_color_transform = 1;
          effects.has_alpha = source.world_color_transform->has_alpha ? 1 : 0;
          for (std::size_t i = 0; i < 4; ++i) {
            effects.color_multiply[i] = source.world_color_transform->multiply[i];
            effects.color_add[i] = source.world_color_transform->add[i];
          }
        }
        effects.has_blend_mode = source.blend_mode ? 1 : 0;
        effects.blend_mode = source.blend_mode.value_or(0);
        effects.world_visible = source.world_visible ? 1 : 0;
        effects.filter_count = static_cast<std::uint32_t>(source.filters.size());
      });
}

radicle_status radicle_swf_frames_instance_filter_at(const radicle_swf_frames* frames,  size_t timeline,  size_t frame, 
    size_t index,  size_t filter,  radicle_swf_frames_filter* out_filter) {
  clear_error();
  if (out_filter) *out_filter = {};
  if (stale(frames)) return fail_stale();
  const auto* found = frame_at(frames, timeline, frame);
  if (found == nullptr || out_filter == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "frames, an in-range timeline and frame, and out_filter are required");
  }
  if (index >= found->instances.size() || filter >= found->instances[index].filters.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "the instance or filter index is out of range");
  }
  const auto& source = found->instances[index].filters[filter];
  radicle_swf_frames_filter out{};
  out.id = source.id;
  out.inner = source.inner ? 1 : 0;
  out.knockout = source.knockout ? 1 : 0;
  out.passes = source.passes;
  out.color = source.color;
  out.highlight_color = source.highlight_color;
  out.blur_x = source.blur_x;
  out.blur_y = source.blur_y;
  out.angle = source.angle;
  out.distance = source.distance;
  out.strength = source.strength;
  *out_filter = out;
  return RADICLE_STATUS_OK;
}

radicle_status radicle_swf_frame_svg(const radicle_swf* swf, uint32_t frame, uint8_t** out_svg, size_t* out_size) {
  clear_error();
  radicle_c_detail::zero_outs(out_svg, out_size);
  if (!radicle_c_detail::all_present(swf, out_svg, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf, out_svg and out_size are required");
  return guarded("unknown exception while exporting a frame", [&] {
    fo4::swf::SwfDisplayList display;
    const auto status = build_checked_display(swf->file, display);
    if (status != RADICLE_STATUS_OK) return status;
    const std::string svg = fo4::swf::frame_to_svg(swf->file, display, frame);
    *out_svg = radicle_swf_detail::copy_text(svg, out_size);
    if (*out_svg == nullptr) return fail(RADICLE_STATUS_OUT_OF_MEMORY, "failed to allocate the SVG text");
    return RADICLE_STATUS_OK;
  });
}

}  // extern "C"

// --- c_api_swf_layout.cpp ---
struct radicle_swf_layout {
  fo4::swf::SwfLayout layout;
  std::shared_ptr<radicle_swf_detail::revision_state> revision;
  std::uint64_t built_revision{0};
};

namespace {

// Invariant: every accessor must fail once the movie revision this layout copied has moved.
bool stale(const radicle_swf_layout* layout) {
  return layout != nullptr && layout->revision &&
         layout->revision->revision != layout->built_revision;
}

radicle_status fail_stale_layout() {
  return fail(RADICLE_STATUS_INVALID_ARGUMENT,
              "this layout was built before the movie was edited; reopen it");
}

template <typename Item, typename Out, typename Fill>
radicle_status layout_item_at(const radicle_swf_layout* layout,
                              const std::vector<Item> fo4::swf::SwfLayout::*member, size_t index,
                              Out* out, const char* req_msg, Fill&& fill) {
  clear_error();
  if (out) *out = Out();
  if (stale(layout)) return fail_stale_layout();
  if (layout == nullptr || out == nullptr || index >= (layout->layout.*member).size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, req_msg);
  }
  fill((layout->layout.*member)[index], *out);
  return RADICLE_STATUS_OK;
}

void fill_row(const fo4::swf::SwfLayoutRow& source, radicle_swf_layout_row& out) {
  out.depth = source.depth;
  out.character_id = source.character_id;
  out.kind = static_cast<std::uint8_t>(source.kind);
  out.visible = source.visible ? 1 : 0;
  out.has_rect = source.has_rect ? 1 : 0;
  out.flags = source.flags;
  if (source.clip_depth) {
    out.has_clip_depth = 1;
    out.clip_depth = *source.clip_depth;
  }
  out.world_transform = to_transform(source.world_transform);
  if (source.has_rect) out.rect = to_bounds(source.rect);
  out.clip_frame_count = source.clip_frame_count;
  out.clip_first_frame = source.clip_first_frame;
  out.clip_last_frame = source.clip_last_frame;
  out.path = source.path.c_str();
  out.parent_path = source.parent_path.c_str();
  out.text.variable = "";
  out.text.text = "";
  if (source.text) {
    out.has_text = 1;
    radicle_swf_detail::fill_layout_text(*source.text, out.text);
  }
}

}  // namespace

extern "C" {

radicle_status radicle_swf_layout_open(const radicle_swf* swf, radicle_swf_layout** out_layout) {
  clear_error();
  if (out_layout) *out_layout = nullptr;
  if (!radicle_c_detail::all_present(swf, out_layout)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "swf and out_layout are required");
  return guarded("unknown exception while building the layout", [&] {
    std::unique_ptr<radicle_swf_layout> built(new radicle_swf_layout());
    std::string message;
    if (!fo4::swf::build_layout(swf->file, built->layout, message)) {
      return fail(RADICLE_STATUS_PARSE_ERROR,
                  message.empty() ? "the layout did not build" : message.c_str());
    }
    built->revision = swf->revision;
    built->built_revision = swf->revision ? swf->revision->revision : 0;
    *out_layout = built.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_swf_layout_destroy(radicle_swf_layout* layout) { delete layout; }

radicle_status radicle_swf_layout_get_info(const radicle_swf_layout* layout, radicle_swf_layout_info* out_info) {
  clear_error();
  if (out_info) *out_info = {};
  if (stale(layout)) return fail_stale_layout();
  if (!radicle_c_detail::all_present(layout, out_info)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "layout and out_info are required");
  out_info->stage = to_bounds(layout->layout.stage);
  out_info->frame_rate = layout->layout.frame_rate;
  out_info->scripted = layout->layout.scripted ? 1 : 0;
  out_info->has_as3 = layout->layout.has_as3 ? 1 : 0;
  out_info->legacy_moves = layout->layout.legacy_moves ? 1 : 0;
  out_info->state_count = layout->layout.states.size();
  out_info->row_count = layout->layout.rows.size();
  out_info->font_count = layout->layout.fonts.size();
  return RADICLE_STATUS_OK;
}

radicle_status radicle_swf_layout_state_at(const radicle_swf_layout* layout,  size_t index, 
    radicle_swf_layout_state* out_state) {
  return layout_item_at(
      layout, &fo4::swf::SwfLayout::states, index, out_state,
      "layout, an in-range state index and out_state are required",
      [](const fo4::swf::SwfLayoutState& state, radicle_swf_layout_state& out) {
        out.label = state.label.c_str();
        out.timeline_id = state.timeline_id;
        out.frame = state.frame;
        out.first_row = state.first_row;
        out.row_count = state.row_count;
      });
}

radicle_status radicle_swf_layout_row_at(const radicle_swf_layout* layout,  size_t index, 
    radicle_swf_layout_row* out_row) {
  return layout_item_at(
      layout, &fo4::swf::SwfLayout::rows, index, out_row,
      "layout, an in-range row index and out_row are required",
      [](const fo4::swf::SwfLayoutRow& row, radicle_swf_layout_row& out) {
        fill_row(row, out);
      });
}

radicle_status radicle_swf_layout_font_at(const radicle_swf_layout* layout,  size_t index, 
    radicle_swf_layout_font* out_font) {
  return layout_item_at(
      layout, &fo4::swf::SwfLayout::fonts, index, out_font,
      "layout, an in-range font index and out_font are required",
      [](const fo4::swf::SwfLayoutFont& font, radicle_swf_layout_font& out) {
        out.font_id = font.font_id;
        out.version = font.version;
        out.has_style = font.has_style ? 1 : 0;
        out.bold = font.bold ? 1 : 0;
        out.italic = font.italic ? 1 : 0;
        out.has_language = font.has_language ? 1 : 0;
        out.language = font.language;
        out.has_glyph_count = font.has_glyph_count ? 1 : 0;
        out.glyph_count = font.glyph_count;
        out.has_outlines = font.has_outlines ? 1 : 0;
        out.has_metrics = font.has_metrics ? 1 : 0;
        out.ascent = font.ascent;
        out.descent = font.descent;
        out.leading = font.leading;
        out.units_per_em = font.units_per_em;
        out.name = font.name.c_str();
        out.has_codes = font.has_codes ? 1 : 0;
        out.has_font_name = font.has_font_name ? 1 : 0;
        out.has_font_class = font.has_font_class ? 1 : 0;
        out.code_count = font.codes.size();
        out.font_name = font.font_name.c_str();
        out.font_copyright = font.font_copyright.c_str();
        out.font_class = font.font_class.c_str();
      });
}

radicle_status radicle_swf_layout_font_code_at(const radicle_swf_layout* layout,  size_t font_index, 
    size_t code_index,  uint16_t* out_code) {
  clear_error();
  if (out_code) *out_code = 0;
  if (stale(layout)) return fail_stale_layout();
  if (layout == nullptr || out_code == nullptr || font_index >= layout->layout.fonts.size() ||
      code_index >= layout->layout.fonts[font_index].codes.size()) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                "layout, an in-range font index, an in-range code index and out_code are required");
  }
  *out_code = layout->layout.fonts[font_index].codes[code_index];
  return RADICLE_STATUS_OK;
}

}  // extern "C"
