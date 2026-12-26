#include "fo4/swf/swf_svg_fit.hpp"

#include "swf_svg_text.hpp"

#include <algorithm>
#include <cmath>
#include <limits>

namespace fo4::swf {

namespace {

// Invariant: every coordinate is in font units until it is written, then scaled by k; the first edge of a path that never moved starts at the origin, as the SWF pen does.
class GlyphOutline {
 public:
  explicit GlyphOutline(double k) : k_(k) {}

  void move(double x, double y) {
    x_ = x;
    y_ = y;
    started_ = true;
    path_ += "M" + point(x, y);
    mark(x, y);
  }

  void line(double dx, double dy) {
    begin();
    x_ += dx;
    y_ += dy;
    path_ += "L" + point(x_, y_);
    mark(x_, y_);
    drawn_ = true;
  }

  void curve(double control_dx, double control_dy, double dx, double dy) {
    begin();
    const double cx = x_ + control_dx;
    const double cy = y_ + control_dy;
    x_ = cx + dx;
    y_ = cy + dy;
    path_ += "Q" + point(cx, cy) + " " + point(x_, y_);
    mark(cx, cy);
    mark(x_, y_);
    drawn_ = true;
  }

  bool has_area() const { return drawn_ && max_x_ > min_x_ && max_y_ > min_y_; }

  bool fits() const {
    return std::isfinite(min_x_ * k_) && std::isfinite(max_x_ * k_) && std::isfinite(min_y_ * k_) &&
           std::isfinite(max_y_ * k_) && std::isfinite((max_x_ - min_x_) * k_) && std::isfinite((max_y_ - min_y_) * k_) &&
           std::isfinite(bearing_advance());
  }

  std::string svg() const {
    const std::string width = svg_detail::number_of((max_x_ - min_x_) * k_);
    const std::string height = svg_detail::number_of((max_y_ - min_y_) * k_);
    return "<svg xmlns=\"http://www.w3.org/2000/svg\" viewBox=\"" + point(min_x_, min_y_) + " " + width + " " + height +
           "\" width=\"" + width + "\" height=\"" + height + "\"><path fill=\"#fff\" fill-rule=\"evenodd\" d=\"" + path_ +
           "Z\"/></svg>";
  }

  double bearing_advance() const { return (min_x_ + max_x_) * k_; }

 private:
  void begin() {
    if (!started_) move(x_, y_);
  }

  std::string point(double x, double y) const { return svg_detail::number_of(x * k_) + " " + svg_detail::number_of(y * k_); }

  void mark(double x, double y) {
    min_x_ = std::min(min_x_, x);
    max_x_ = std::max(max_x_, x);
    min_y_ = std::min(min_y_, y);
    max_y_ = std::max(max_y_, y);
  }

  double k_;
  std::string path_;
  double x_{0};
  double y_{0};
  double min_x_{std::numeric_limits<double>::max()};
  double max_x_{std::numeric_limits<double>::lowest()};
  double min_y_{std::numeric_limits<double>::max()};
  double max_y_{std::numeric_limits<double>::lowest()};
  bool started_{false};
  bool drawn_{false};
};

void trace(const SwfShapeRecord& record, GlyphOutline& outline) {
  switch (record.kind) {
    case SwfShapeRecordKind::move:
      outline.move(record.x, record.y);
      break;
    case SwfShapeRecordKind::straight_edge:
      outline.line(record.x, record.y);
      break;
    case SwfShapeRecordKind::curved_edge:
      outline.curve(record.control_x, record.control_y, record.x, record.y);
      break;
    case SwfShapeRecordKind::style_change:
      break;
  }
}

}  // namespace

std::optional<GlyphSvg> glyph_to_svg(const std::vector<SwfShapeRecord>& records, double units_per_em, double ascent,
                                     double size, std::optional<double> advance_em) {
  if (!std::isfinite(size) || size <= 0 || !std::isfinite(units_per_em) || units_per_em <= 0) return std::nullopt;
  const double k = size / units_per_em;
  GlyphOutline outline(k);
  for (const SwfShapeRecord& record : records) trace(record, outline);
  if (!outline.has_area() || !outline.fits()) return std::nullopt;
  GlyphSvg out;
  out.svg = outline.svg();
  out.advance = advance_em ? *advance_em * size : outline.bearing_advance();
  out.ascent = ascent * k;
  if (!std::isfinite(out.advance) || !std::isfinite(out.ascent)) return std::nullopt;
  return out;
}

}  // namespace fo4::swf
