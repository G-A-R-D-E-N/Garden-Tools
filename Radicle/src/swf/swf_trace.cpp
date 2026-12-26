#include "fo4/swf/swf_trace.hpp"

#include "../binary/png_filter.hpp"
#include "fo4/swf/swf_display.hpp"
#include "swf_internal.hpp"

#include <zlib.h>

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <tuple>
#include <unordered_map>
#include <utility>

namespace fo4::swf {
namespace {

constexpr std::array<std::uint8_t, 8> kPngSignature{137, 80, 78, 71, 13, 10, 26, 10};
constexpr std::uint8_t kGrey = 0;
constexpr std::uint8_t kRgb = 2;
constexpr std::uint8_t kPalette = 3;
constexpr std::uint8_t kGreyAlpha = 4;
constexpr std::uint8_t kRgba = 6;
constexpr std::uint8_t kOpaqueFrom = 128;
constexpr std::int32_t kTwipsPerPixel = 20;
constexpr std::size_t kMaxBoundaryEdges = 1u << 20;
// Constraint: an SWF edge delta is a signed field of at most 17 bits.
constexpr std::int32_t kMaxEdgeDelta = 65535;

struct PngParts {
  std::uint32_t width{0};
  std::uint32_t height{0};
  std::uint8_t depth{0};
  std::uint8_t colour{0};
  std::vector<std::uint8_t> palette;
  std::vector<std::uint8_t> transparency;
  std::vector<std::uint8_t> packed;
};

std::uint8_t octet(std::span<const std::byte> bytes, std::size_t at) {
  return std::to_integer<std::uint8_t>(bytes[at]);
}

std::uint32_t big_u32(std::span<const std::byte> bytes, std::size_t at) {
  return (std::uint32_t{octet(bytes, at)} << 24) | (std::uint32_t{octet(bytes, at + 1)} << 16) |
         (std::uint32_t{octet(bytes, at + 2)} << 8) | std::uint32_t{octet(bytes, at + 3)};
}

bool depth_allowed(std::uint8_t colour, std::uint8_t depth) {
  switch (colour) {
    case kGrey: return depth == 1 || depth == 2 || depth == 4 || depth == 8 || depth == 16;
    case kPalette: return depth == 1 || depth == 2 || depth == 4 || depth == 8;
    case kRgb:
    case kGreyAlpha:
    case kRgba: return depth == 8 || depth == 16;
    default: return false;
  }
}

std::size_t channel_count(std::uint8_t colour) {
  switch (colour) {
    case kRgb: return 3;
    case kGreyAlpha: return 2;
    case kRgba: return 4;
    default: return 1;
  }
}

bool read_png_parts(std::span<const std::byte> png, PngParts& parts, std::string& message) {
  if (png.size() < kPngSignature.size()) {
    message = "the image is not a PNG";
    return false;
  }
  for (std::size_t i = 0; i < kPngSignature.size(); ++i) {
    if (octet(png, i) != kPngSignature[i]) {
      message = "the image is not a PNG";
      return false;
    }
  }
  bool header = false;
  std::size_t at = kPngSignature.size();
  while (at + 12 <= png.size()) {
    const auto length = big_u32(png, at);
    if (length > png.size() - at - 12) {
      message = "the PNG is cut short";
      return false;
    }
    const std::string type(reinterpret_cast<const char*>(png.data() + at + 4), 4);
    const auto body = png.subspan(at + 8, length);
    const auto append = [&body](std::vector<std::uint8_t>& into) {
      for (std::size_t i = 0; i < body.size(); ++i) into.push_back(octet(body, i));
    };
    if (type == "IHDR") {
      if (length != 13 || octet(body, 10) != 0 || octet(body, 11) != 0) {
        message = "the PNG header is malformed";
        return false;
      }
      if (octet(body, 12) != 0) {
        message = "interlaced PNG images are not supported";
        return false;
      }
      parts.width = big_u32(body, 0);
      parts.height = big_u32(body, 4);
      parts.depth = octet(body, 8);
      parts.colour = octet(body, 9);
      header = true;
    } else if (type == "PLTE") {
      append(parts.palette);
    } else if (type == "tRNS") {
      append(parts.transparency);
    } else if (type == "IDAT") {
      append(parts.packed);
    } else if (type == "IEND") {
      break;
    }
    at += std::size_t{length} + 12;
  }
  if (!header || !depth_allowed(parts.colour, parts.depth)) {
    message = "the PNG has no usable header";
    return false;
  }
  if (parts.width == 0 || parts.height == 0 || parts.width > kTraceMaxSide ||
      parts.height > kTraceMaxSide) {
    message = "the image must be between 1 and " + std::to_string(kTraceMaxSide) + " pixels a side";
    return false;
  }
  return true;
}

std::uint32_t sample_at(const std::vector<std::uint8_t>& row, std::size_t index, std::uint8_t depth) {
  if (depth == 16) {
    return (std::uint32_t{row[index * 2]} << 8) | row[index * 2 + 1];
  }
  if (depth == 8) {
    return row[index];
  }
  const std::size_t bit = index * depth;
  const unsigned shift = 8u - depth - static_cast<unsigned>(bit % 8u);
  return (std::uint32_t{row[bit / 8]} >> shift) & ((1u << depth) - 1u);
}

std::uint8_t to_byte(std::uint32_t sample, std::uint8_t depth) {
  if (depth == 16) return static_cast<std::uint8_t>(sample >> 8);
  return static_cast<std::uint8_t>(sample * 255u / ((1u << depth) - 1u));
}

std::uint32_t key_at(const std::vector<std::uint8_t>& transparency, std::size_t index) {
  return (std::uint32_t{transparency[index * 2]} << 8) | transparency[index * 2 + 1];
}

bool expand_row(const PngParts& parts, const std::vector<std::uint8_t>& row, std::uint8_t* out,
                std::string& message) {
  const auto channels = channel_count(parts.colour);
  for (std::size_t x = 0; x < parts.width; ++x, out += 4) {
    std::array<std::uint32_t, 4> sample{};
    for (std::size_t c = 0; c < channels; ++c) {
      sample[c] = sample_at(row, x * channels + c, parts.depth);
    }
    if (parts.colour == kPalette) {
      const std::size_t index = sample[0];
      if ((index + 1) * 3 > parts.palette.size()) {
        message = "the PNG uses a colour its palette does not hold";
        return false;
      }
      std::copy_n(parts.palette.begin() + static_cast<std::ptrdiff_t>(index * 3), 3, out);
      out[3] = index < parts.transparency.size() ? parts.transparency[index] : std::uint8_t{255};
      continue;
    }
    const bool grey = parts.colour == kGrey || parts.colour == kGreyAlpha;
    out[0] = to_byte(sample[0], parts.depth);
    out[1] = grey ? out[0] : to_byte(sample[1], parts.depth);
    out[2] = grey ? out[0] : to_byte(sample[2], parts.depth);
    out[3] = 255;
    if (parts.colour == kGreyAlpha) out[3] = to_byte(sample[1], parts.depth);
    if (parts.colour == kRgba) out[3] = to_byte(sample[3], parts.depth);
    if (parts.colour == kGrey && parts.transparency.size() >= 2 &&
        sample[0] == key_at(parts.transparency, 0)) {
      out[3] = 0;
    }
    if (parts.colour == kRgb && parts.transparency.size() >= 6 &&
        sample[0] == key_at(parts.transparency, 0) && sample[1] == key_at(parts.transparency, 1) &&
        sample[2] == key_at(parts.transparency, 2)) {
      out[3] = 0;
    }
  }
  return true;
}

using Colour = std::array<std::uint8_t, 4>;

struct Shade {
  Colour colour{};
  std::uint64_t count{0};
};

struct Box {
  std::size_t begin{0};
  std::size_t end{0};
  std::size_t channel{0};
  std::uint64_t score{0};
};

struct Indexed {
  std::vector<std::uint8_t> labels;
  std::vector<Colour> palette;
};

std::uint32_t pack(const std::uint8_t* pixel) {
  return (std::uint32_t{pixel[0]} << 24) | (std::uint32_t{pixel[1]} << 16) |
         (std::uint32_t{pixel[2]} << 8) | std::uint32_t{pixel[3]};
}

Box measure(const std::vector<Shade>& shades, std::size_t begin, std::size_t end) {
  Box box{begin, end, 0, 0};
  std::uint64_t pixels = 0;
  Colour low{255, 255, 255, 255};
  Colour high{};
  for (std::size_t i = begin; i < end; ++i) {
    pixels += shades[i].count;
    for (std::size_t c = 0; c < 4; ++c) {
      low[c] = std::min(low[c], shades[i].colour[c]);
      high[c] = std::max(high[c], shades[i].colour[c]);
    }
  }
  std::uint8_t widest = 0;
  for (std::size_t c = 0; c < 4; ++c) {
    const auto range = static_cast<std::uint8_t>(high[c] - low[c]);
    if (range > widest) {
      widest = range;
      box.channel = c;
    }
  }
  box.score = std::uint64_t{widest} * pixels;
  return box;
}

// Median cut over the distinct opaque colours; label 0 stays empty and label i names palette[i - 1].
Indexed quantise(const RgbaImage& image, std::uint32_t max_colours) {
  const std::size_t pixels = std::size_t{image.width} * image.height;
  std::unordered_map<std::uint32_t, std::uint64_t> histogram;
  for (std::size_t i = 0; i < pixels; ++i) {
    const auto* pixel = image.rgba.data() + i * 4;
    if (pixel[3] >= kOpaqueFrom) ++histogram[pack(pixel)];
  }
  std::vector<Shade> shades;
  shades.reserve(histogram.size());
  for (const auto& [key, count] : histogram) {
    shades.push_back({{static_cast<std::uint8_t>(key >> 24), static_cast<std::uint8_t>(key >> 16),
                       static_cast<std::uint8_t>(key >> 8), static_cast<std::uint8_t>(key)},
                      count});
  }
  std::sort(shades.begin(), shades.end(),
            [](const Shade& a, const Shade& b) { return a.colour < b.colour; });

  Indexed result;
  result.labels.assign(pixels, 0);
  if (shades.empty()) return result;
  std::vector<Box> boxes{measure(shades, 0, shades.size())};
  while (boxes.size() < max_colours) {
    const auto widest = std::max_element(
        boxes.begin(), boxes.end(), [](const Box& a, const Box& b) { return a.score < b.score; });
    if (widest->score == 0) break;
    const Box box = *widest;
    const auto channel = box.channel;
    std::stable_sort(shades.begin() + static_cast<std::ptrdiff_t>(box.begin),
                     shades.begin() + static_cast<std::ptrdiff_t>(box.end),
                     [channel](const Shade& a, const Shade& b) {
                       return a.colour[channel] < b.colour[channel];
                     });
    std::uint64_t total = 0;
    for (std::size_t i = box.begin; i < box.end; ++i) total += shades[i].count;
    std::size_t split = box.begin + 1;
    for (std::uint64_t seen = shades[box.begin].count;
         split < box.end - 1 && seen * 2 < total; ++split) {
      seen += shades[split].count;
    }
    *widest = measure(shades, box.begin, split);
    boxes.push_back(measure(shades, split, box.end));
  }

  std::unordered_map<std::uint32_t, std::uint8_t> label_of;
  for (const Box& box : boxes) {
    std::array<std::uint64_t, 4> sum{};
    std::uint64_t total = 0;
    for (std::size_t i = box.begin; i < box.end; ++i) {
      total += shades[i].count;
      for (std::size_t c = 0; c < 4; ++c) sum[c] += shades[i].colour[c] * shades[i].count;
    }
    Colour mean{};
    for (std::size_t c = 0; c < 4; ++c) {
      mean[c] = static_cast<std::uint8_t>((sum[c] + total / 2) / total);
    }
    result.palette.push_back(mean);
    const auto label = static_cast<std::uint8_t>(result.palette.size());
    for (std::size_t i = box.begin; i < box.end; ++i) label_of[pack(shades[i].colour.data())] = label;
  }
  for (std::size_t i = 0; i < pixels; ++i) {
    const auto* pixel = image.rgba.data() + i * 4;
    if (pixel[3] >= kOpaqueFrom) result.labels[i] = label_of[pack(pixel)];
  }
  return result;
}

struct Point {
  std::int32_t x{0};
  std::int32_t y{0};
  bool operator==(const Point&) const = default;
};

struct Outline {
  std::uint8_t left{0};
  std::uint8_t right{0};
  std::vector<Point> points;
};

enum Direction : int { east = 0, south = 1, west = 2, north = 3 };

constexpr std::array<std::int32_t, 4> kStepX{1, 0, -1, 0};
constexpr std::array<std::int32_t, 4> kStepY{0, 1, 0, -1};

/* Invariant: an edge of the pixel grid is traced once and carries the colour on each side of it, so
   neighbouring regions share one outline and leave no gap. */
class Boundary {
public:
  Boundary(const std::vector<std::uint8_t>& labels, std::int32_t width, std::int32_t height)
      : labels_(labels), width_(width), height_(height),
        across_(static_cast<std::size_t>(width) * static_cast<std::size_t>(height + 1), 0),
        down_(static_cast<std::size_t>(width + 1) * static_cast<std::size_t>(height), 0) {}

  std::size_t edge_count() const {
    std::size_t count = 0;
    for (std::int32_t y = 0; y <= height_; ++y) {
      for (std::int32_t x = 0; x <= width_; ++x) {
        count += has({x, y}, east) ? 1 : 0;
        count += has({x, y}, south) ? 1 : 0;
      }
    }
    return count;
  }

  std::vector<Outline> outlines() {
    std::vector<Outline> result;
    // Paths between junctions come first; what is left over is made of closed loops.
    for (const bool junctions_only : {true, false}) {
      for (std::int32_t y = 0; y <= height_; ++y) {
        for (std::int32_t x = 0; x <= width_; ++x) {
          const Point start{x, y};
          if (junctions_only && degree(start) == 2) continue;
          for (int direction = 0; direction < 4; ++direction) {
            if (has(start, direction) && !visited(start, direction)) {
              result.push_back(walk(start, direction));
            }
          }
        }
      }
    }
    return result;
  }

private:
  std::uint8_t label(std::int32_t x, std::int32_t y) const {
    if (x < 0 || y < 0 || x >= width_ || y >= height_) return 0;
    return labels_[static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) +
                   static_cast<std::size_t>(x)];
  }

  // The colours to the left and right of a step, with y growing downwards.
  std::pair<std::uint8_t, std::uint8_t> sides(Point at, int direction) const {
    switch (direction) {
      case east: return {label(at.x, at.y - 1), label(at.x, at.y)};
      case west: return {label(at.x - 1, at.y), label(at.x - 1, at.y - 1)};
      case south: return {label(at.x, at.y), label(at.x - 1, at.y)};
      default: return {label(at.x - 1, at.y - 1), label(at.x, at.y - 1)};
    }
  }

  bool has(Point at, int direction) const {
    const auto next_x = at.x + kStepX[static_cast<std::size_t>(direction)];
    const auto next_y = at.y + kStepY[static_cast<std::size_t>(direction)];
    if (next_x < 0 || next_y < 0 || next_x > width_ || next_y > height_) return false;
    const auto [left, right] = sides(at, direction);
    return left != right;
  }

  int degree(Point at) const {
    int count = 0;
    for (int direction = 0; direction < 4; ++direction) count += has(at, direction) ? 1 : 0;
    return count;
  }

  std::uint8_t& mark(Point at, int direction) {
    if (direction == west) --at.x;
    if (direction == north) --at.y;
    if (direction == east || direction == west) {
      return across_[static_cast<std::size_t>(at.y) * static_cast<std::size_t>(width_) +
                     static_cast<std::size_t>(at.x)];
    }
    return down_[static_cast<std::size_t>(at.y) * static_cast<std::size_t>(width_ + 1) +
                 static_cast<std::size_t>(at.x)];
  }

  bool visited(Point at, int direction) { return mark(at, direction) != 0; }

  Outline walk(Point start, int direction) {
    Outline outline;
    std::tie(outline.left, outline.right) = sides(start, direction);
    outline.points.push_back(start);
    Point at = start;
    for (;;) {
      mark(at, direction) = 1;
      at.x += kStepX[static_cast<std::size_t>(direction)];
      at.y += kStepY[static_cast<std::size_t>(direction)];
      if (at == start || degree(at) != 2) break;
      const int back = (direction + 2) % 4;
      int next = direction;
      for (int candidate = 0; candidate < 4; ++candidate) {
        if (candidate != back && has(at, candidate)) next = candidate;
      }
      if (next != direction) outline.points.push_back(at);
      direction = next;
    }
    outline.points.push_back(at);
    return outline;
  }

  const std::vector<std::uint8_t>& labels_;
  std::int32_t width_;
  std::int32_t height_;
  std::vector<std::uint8_t> across_;
  std::vector<std::uint8_t> down_;
};

double distance_to_segment(Point p, Point a, Point b) {
  const double dx = b.x - a.x;
  const double dy = b.y - a.y;
  const double length = dx * dx + dy * dy;
  const double along =
      length == 0.0 ? 0.0 : std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length, 0.0, 1.0);
  return std::hypot(p.x - a.x - along * dx, p.y - a.y - along * dy);
}

// Douglas-Peucker: marks the points between first and last that a straight line cannot replace.
void keep_corners(const std::vector<Point>& points, std::size_t first, std::size_t last,
                  double tolerance, std::vector<std::uint8_t>& keep) {
  std::vector<std::pair<std::size_t, std::size_t>> open{{first, last}};
  while (!open.empty()) {
    const auto [from, to] = open.back();
    open.pop_back();
    double worst = tolerance;
    std::size_t split = 0;
    for (std::size_t i = from + 1; i < to; ++i) {
      const double distance = distance_to_segment(points[i], points[from], points[to]);
      if (distance > worst) {
        worst = distance;
        split = i;
      }
    }
    if (split != 0) {
      keep[split] = 1;
      open.push_back({from, split});
      open.push_back({split, to});
    }
  }
}

std::vector<Point> simplify(const std::vector<Point>& points, double tolerance) {
  if (tolerance <= 0.0 || points.size() < 3) return points;
  const std::size_t last = points.size() - 1;
  const bool closed = points.front() == points.back();
  std::vector<std::uint8_t> keep(points.size(), 0);
  keep.front() = 1;
  keep.back() = 1;
  if (closed) {
    std::size_t far = 0;
    double longest = 0.0;
    for (std::size_t i = 1; i < last; ++i) {
      const double distance = distance_to_segment(points[i], points[0], points[0]);
      if (distance > longest) {
        longest = distance;
        far = i;
      }
    }
    keep[far] = 1;
    keep_corners(points, 0, far, tolerance, keep);
    keep_corners(points, far, last, tolerance, keep);
  } else {
    keep_corners(points, 0, last, tolerance, keep);
  }
  std::vector<Point> result;
  for (std::size_t i = 0; i < points.size(); ++i) {
    if (keep[i] != 0) result.push_back(points[i]);
  }
  // A loop flattened to a line would drop its region, so a small loop keeps its pixel outline.
  if (closed && result.size() < 4) return points;
  return result;
}

struct Vec {
  double x{0.0};
  double y{0.0};
};

// Constraint: control and to are absolute twips.
struct Segment {
  bool curve{false};
  Point control;
  Point to;
};

Vec vec(Point p) { return {static_cast<double>(p.x), static_cast<double>(p.y)}; }

double segment_distance(Vec p, Vec a, Vec b) {
  const double dx = b.x - a.x;
  const double dy = b.y - a.y;
  const double length = dx * dx + dy * dy;
  const double t = length > 0.0 ? std::clamp(((p.x - a.x) * dx + (p.y - a.y) * dy) / length, 0.0, 1.0) : 0.0;
  return std::hypot(p.x - a.x - t * dx, p.y - a.y - t * dy);
}

double polyline_distance(Vec p, const std::vector<Vec>& line) {
  double best = segment_distance(p, line.front(), line.front());
  for (std::size_t i = 1; i < line.size(); ++i) best = std::min(best, segment_distance(p, line[i - 1], line[i]));
  return best;
}

// Invariant: a fit is accepted only when curve and pixel outline stay within tolerance of each other both ways.
bool fit_quadratic(const std::vector<Point>& raw, std::size_t first, std::size_t last, double tolerance,
                   Vec& control) {
  std::vector<Vec> samples{vec(raw[first])};
  for (std::size_t i = first + 1; i <= last; ++i) {
    const Vec a = vec(raw[i - 1]);
    const Vec b = vec(raw[i]);
    const int steps = std::max(1, static_cast<int>(std::ceil(std::hypot(b.x - a.x, b.y - a.y))));
    for (int step = 1; step <= steps; ++step) {
      const double t = static_cast<double>(step) / steps;
      samples.push_back({a.x + (b.x - a.x) * t, a.y + (b.y - a.y) * t});
    }
  }
  std::vector<double> along(samples.size(), 0.0);
  for (std::size_t i = 1; i < samples.size(); ++i) {
    along[i] = along[i - 1] + std::hypot(samples[i].x - samples[i - 1].x, samples[i].y - samples[i - 1].y);
  }
  if (along.back() <= 0.0) return false;
  const Vec p0 = samples.front();
  const Vec p2 = samples.back();
  Vec sum;
  double weight = 0.0;
  for (std::size_t i = 1; i + 1 < samples.size(); ++i) {
    const double t = along[i] / along.back();
    const double w = 2.0 * t * (1.0 - t);
    const double a = (1.0 - t) * (1.0 - t);
    const double c = t * t;
    sum.x += w * (samples[i].x - a * p0.x - c * p2.x);
    sum.y += w * (samples[i].y - a * p0.y - c * p2.y);
    weight += w * w;
  }
  if (weight <= 0.0) return false;
  control = {sum.x / weight, sum.y / weight};

  constexpr int kFlatSteps = 32;
  std::vector<Vec> flat;
  for (int step = 0; step <= kFlatSteps; ++step) {
    const double t = static_cast<double>(step) / kFlatSteps;
    const double a = (1.0 - t) * (1.0 - t);
    const double b = 2.0 * t * (1.0 - t);
    const double c = t * t;
    flat.push_back({a * p0.x + b * control.x + c * p2.x, a * p0.y + b * control.y + c * p2.y});
  }
  for (const Vec& sample : samples) {
    if (polyline_distance(sample, flat) > tolerance) return false;
  }
  for (const Vec& point : flat) {
    if (polyline_distance(point, samples) > tolerance) return false;
  }
  return true;
}

std::vector<Segment> fit_outline(const std::vector<Point>& raw, const std::vector<Point>& simplified,
                                 double tolerance) {
  const auto twips = [](double value) { return static_cast<std::int32_t>(std::lround(value * kTwipsPerPixel)); };
  const auto line_to = [&](Point p) { return Segment{false, {}, {p.x * kTwipsPerPixel, p.y * kTwipsPerPixel}}; };
  std::vector<Segment> result;
  if (tolerance <= 0.0 || simplified.size() < 3) {
    for (std::size_t i = 1; i < simplified.size(); ++i) result.push_back(line_to(simplified[i]));
    return result;
  }
  std::vector<std::size_t> at;
  for (std::size_t i = 0, next = 0; i < raw.size() && next < simplified.size(); ++i) {
    if (raw[i] == simplified[next]) {
      at.push_back(i);
      ++next;
    }
  }
  const std::size_t count = simplified.size() - 1;
  const auto corner = [&](std::size_t i) {
    const Vec a = vec(simplified[i - 1]);
    const Vec b = vec(simplified[i]);
    const Vec c = vec(simplified[i + 1]);
    const double length = std::hypot(b.x - a.x, b.y - a.y) * std::hypot(c.x - b.x, c.y - b.y);
    // Turns sharper than 60 degrees stay corners.
    return length <= 0.0 || ((b.x - a.x) * (c.x - b.x) + (b.y - a.y) * (c.y - b.y)) / length < 0.5;
  };
  // A closed loop keeps at least three pieces so its region cannot collapse.
  const bool closed = simplified.front() == simplified.back();
  const std::size_t widest = closed ? std::max<std::size_t>(1, count / 3) : count;
  const std::size_t limit = std::min<std::size_t>(16, widest);
  for (std::size_t start = 0; start < count;) {
    std::size_t end = start + 1;
    Vec best;
    bool curved = false;
    while (end < count && end - start < limit && !corner(end)) {
      Vec control;
      if (!fit_quadratic(raw, at[start], at[end + 1], tolerance, control)) break;
      best = control;
      curved = true;
      ++end;
    }
    Segment segment = line_to(simplified[end]);
    if (curved) {
      segment.curve = true;
      segment.control = {twips(best.x), twips(best.y)};
    }
    result.push_back(segment);
    start = end;
  }
  return result;
}

unsigned signed_width(std::int32_t value) {
  if (value == 0) return 0;
  const auto magnitude =
      value < 0 ? static_cast<std::uint32_t>(~value) : static_cast<std::uint32_t>(value);
  return 33u - static_cast<unsigned>(std::countl_zero(magnitude));
}

void write_signed(BitWriter& writer, std::int32_t value, unsigned bits) {
  writer.write_bits(static_cast<std::uint32_t>(value), bits);
}

void put_u16(std::vector<std::byte>& out, std::uint16_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFFu));
  out.push_back(static_cast<std::byte>(value >> 8));
}

void put_rect(std::vector<std::byte>& out, const std::array<std::int32_t, 4>& rect) {
  unsigned bits = 1;
  for (const auto value : rect) bits = std::max(bits, signed_width(value));
  BitWriter writer(out);
  writer.write_bits(bits, 5);
  for (const auto value : rect) write_signed(writer, value, bits);
  writer.align();
}

void put_line(BitWriter& writer, std::int32_t dx, std::int32_t dy, std::uint32_t& edges) {
  const std::int32_t longest = std::max(std::abs(dx), std::abs(dy));
  const std::int32_t pieces = std::max(1, (longest + kMaxEdgeDelta - 1) / kMaxEdgeDelta);
  for (std::int32_t piece = 0; piece < pieces; ++piece) {
    const std::int32_t x = dx * (piece + 1) / pieces - dx * piece / pieces;
    const std::int32_t y = dy * (piece + 1) / pieces - dy * piece / pieces;
    const unsigned bits = std::max({2u, signed_width(x), signed_width(y)});
    writer.write_bits(0b11u, 2);
    writer.write_bits(bits - 2u, 4);
    if (x != 0 && y != 0) {
      writer.write_bits(1u, 1);
      write_signed(writer, x, bits);
      write_signed(writer, y, bits);
    } else {
      writer.write_bits(0u, 1);
      writer.write_bits(x == 0 ? 1u : 0u, 1);
      write_signed(writer, x == 0 ? y : x, bits);
    }
    ++edges;
  }
}

void put_curve(BitWriter& writer, Point from, const Segment& segment, std::uint32_t& edges) {
  const std::array<std::int32_t, 4> deltas{segment.control.x - from.x, segment.control.y - from.y,
                                           segment.to.x - segment.control.x, segment.to.y - segment.control.y};
  unsigned bits = 2;
  for (const auto delta : deltas) bits = std::max(bits, signed_width(delta));
  writer.write_bits(0b10u, 2);
  writer.write_bits(bits - 2u, 4);
  for (const auto delta : deltas) write_signed(writer, delta, bits);
  ++edges;
}

std::uint16_t read_character_top(const SwfCharacterModel& model, const SwfFile& file,
                                 std::uint32_t& top) {
  top = 0;
  for (const auto& character : model.characters) {
    top = std::max(top, std::uint32_t{character.character_id});
  }
  std::uint16_t depth = 0;
  for (const auto& tag : file.tags) {
    if (tag.external_image) top = std::max(top, tag.external_image->character_id);
    if (tag.placement) depth = std::max(depth, tag.placement->depth);
  }
  return depth;
}

}  // namespace

bool decode_png_rgba(std::span<const std::byte> png, RgbaImage& out, std::string& message) {
  PngParts parts;
  if (!read_png_parts(png, parts, message)) return false;
  const std::size_t bits = channel_count(parts.colour) * parts.depth;
  const std::size_t row_bytes = (std::size_t{parts.width} * bits + 7) / 8;
  const std::size_t pixel_bytes = std::max<std::size_t>(1, bits / 8);
  std::vector<std::uint8_t> raw((row_bytes + 1) * parts.height);
  uLongf size = static_cast<uLongf>(raw.size());
  if (uncompress(raw.data(), &size, parts.packed.data(), static_cast<uLong>(parts.packed.size())) !=
          Z_OK ||
      size != raw.size()) {
    message = "the PNG pixel data is damaged";
    return false;
  }
  RgbaImage image{parts.width, parts.height, {}};
  image.rgba.resize(std::size_t{parts.width} * parts.height * 4);
  std::vector<std::uint8_t> previous(row_bytes, 0);
  std::vector<std::uint8_t> current(row_bytes, 0);
  for (std::size_t y = 0; y < parts.height; ++y) {
    const auto* line = raw.data() + y * (row_bytes + 1);
    if (auto error = binary::unfilter_png_row(line[0], line + 1, row_bytes, pixel_bytes, previous,
                                              current)) {
      message = *error;
      return false;
    }
    if (!expand_row(parts, current, image.rgba.data() + y * parts.width * 4, message)) return false;
    previous.swap(current);
  }
  out = std::move(image);
  return true;
}

bool trace_define_shape3(const RgbaImage& image, std::uint16_t shape_id, const TraceOptions& options,
                         std::vector<std::byte>& payload, TracedImport& out, std::string& message) {
  if (image.width == 0 || image.height == 0 || image.width > kTraceMaxSide ||
      image.height > kTraceMaxSide ||
      image.rgba.size() != std::size_t{image.width} * image.height * 4) {
    message = "the image size is outside the supported range";
    return false;
  }
  if (options.max_colours == 0 || options.max_colours > kTraceMaxColours) {
    message = "the colour count must be between 1 and " + std::to_string(kTraceMaxColours);
    return false;
  }
  if (!(options.tolerance >= 0.0 && options.tolerance <= 16.0)) {
    message = "the tolerance must be between 0 and 16 pixels";
    return false;
  }
  const Indexed indexed = quantise(image, options.max_colours);
  if (indexed.palette.empty()) {
    message = "the image is fully transparent, so there is nothing to trace";
    return false;
  }
  const auto width = static_cast<std::int32_t>(image.width);
  const auto height = static_cast<std::int32_t>(image.height);
  Boundary boundary(indexed.labels, width, height);
  if (boundary.edge_count() > kMaxBoundaryEdges) {
    message = "the image is too detailed to trace; use fewer colours or a smaller image";
    return false;
  }
  auto outlines = boundary.outlines();

  std::array<std::int32_t, 4> bounds{width * kTwipsPerPixel, 0, height * kTwipsPerPixel, 0};
  const auto include = [&](Point twips) {
    bounds[0] = std::min(bounds[0], twips.x);
    bounds[1] = std::max(bounds[1], twips.x);
    bounds[2] = std::min(bounds[2], twips.y);
    bounds[3] = std::max(bounds[3], twips.y);
  };
  std::vector<std::vector<Segment>> paths;
  paths.reserve(outlines.size());
  for (const auto& outline : outlines) {
    paths.push_back(fit_outline(outline.points, simplify(outline.points, options.tolerance), options.tolerance));
    include({outline.points.front().x * kTwipsPerPixel, outline.points.front().y * kTwipsPerPixel});
    for (const Segment& segment : paths.back()) {
      include(segment.to);
      if (segment.curve) include(segment.control);
    }
  }

  std::vector<std::byte> body;
  put_u16(body, shape_id);
  put_rect(body, bounds);
  body.push_back(static_cast<std::byte>(indexed.palette.size()));
  for (const Colour& colour : indexed.palette) {
    body.push_back(std::byte{0});
    for (const auto channel : colour) body.push_back(static_cast<std::byte>(channel));
  }
  body.push_back(std::byte{0});
  const auto fill_bits = static_cast<unsigned>(std::bit_width(indexed.palette.size()));
  body.push_back(static_cast<std::byte>(fill_bits << 4));

  std::uint32_t edges = 0;
  BitWriter writer(body);
  for (std::size_t path = 0; path < outlines.size(); ++path) {
    const auto& outline = outlines[path];
    const Point start{outline.points.front().x * kTwipsPerPixel,
                      outline.points.front().y * kTwipsPerPixel};
    const unsigned move_bits = std::max({1u, signed_width(start.x), signed_width(start.y)});
    // StyleChange record: fill style 1, fill style 0 and MoveTo are set.
    writer.write_bits(0b000111u, 6);
    writer.write_bits(move_bits, 5);
    write_signed(writer, start.x, move_bits);
    write_signed(writer, start.y, move_bits);
    writer.write_bits(outline.left, fill_bits);
    writer.write_bits(outline.right, fill_bits);
    Point pen = start;
    for (const Segment& segment : paths[path]) {
      if (segment.curve) {
        put_curve(writer, pen, segment, edges);
      } else {
        put_line(writer, segment.to.x - pen.x, segment.to.y - pen.y, edges);
      }
      pen = segment.to;
    }
  }
  writer.write_bits(0, 6);
  writer.align();

  payload = std::move(body);
  out.colours = static_cast<std::uint32_t>(indexed.palette.size());
  out.edges = edges;
  return true;
}

bool plan_trace_import(const SwfFile& file, const RgbaImage& image, const TraceOptions& options,
                       SwfTagPlan& plan, TracedImport& out, std::string& message) {
  SwfCharacterModel model;
  if (!build_character_model(file, model, message)) return false;
  std::uint32_t top_id = 0;
  const std::uint16_t top_depth = read_character_top(model, file, top_id);
  if (top_id >= 0xFFFFu || top_depth == 0xFFFFu) {
    message = "the movie has no free character id or depth left";
    return false;
  }
  TracedImport traced;
  traced.character_id = static_cast<std::uint16_t>(top_id + 1);
  traced.depth = static_cast<std::uint16_t>(top_depth + 1);

  SwfTag shape;
  shape.code = tag::kDefineShape3;
  if (!trace_define_shape3(image, traced.character_id, options, shape.payload, traced, message)) {
    return false;
  }

  SwfTag place;
  place.code = tag::kPlaceObject2;
  // PlaceObject2 flags: a character and a matrix follow the depth.
  place.payload.push_back(std::byte{0x06});
  put_u16(place.payload, traced.depth);
  put_u16(place.payload, traced.character_id);
  std::vector<std::byte> matrix;
  if (!encode_matrix_fields(SwfMatrix{}, matrix)) {
    message = "the placement matrix did not encode";
    return false;
  }
  place.payload.insert(place.payload.end(), matrix.begin(), matrix.end());

  const bool has_end = !file.tags.empty() && file.tags.back().code == tag::kEnd;
  std::size_t at = file.tags.size() - (has_end ? 1 : 0);
  for (std::size_t index = 0; index < file.tags.size(); ++index) {
    if (file.tags[index].code == tag::kShowFrame) {
      at = index;
      break;
    }
  }
  plan = {};
  plan.insertions.push_back(SwfTagInsertion{at, std::move(shape)});
  plan.insertions.push_back(SwfTagInsertion{at, std::move(place)});
  out = traced;
  return true;
}

}  // namespace fo4::swf
