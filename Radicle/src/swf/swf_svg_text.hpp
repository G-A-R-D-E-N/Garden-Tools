#pragma once

#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::swf::svg_detail {

struct Span {
  std::size_t begin{0};
  std::size_t end{0};
};

struct ViewBox {
  Span whole;
  float values[4]{};
  bool numeric{false};
};

struct PathToken {
  std::size_t begin{0};
  std::size_t end{0};
  bool letter{false};
};

// Mirrors float.Parse(NumberStyles.Float, InvariantCulture) on a run of the number class: an overflow is infinity, a malformed run is refused.
bool parse_float(std::string_view text, float& out);

// Mirrors Number.Format for the custom format "0.###" on a float or a double.
std::string number_of(float value);
std::string number_of(double value);

// Mirrors \bd\s*=\s*"([^"]+)" ; value is the capture.
bool find_path_data(const std::string& text, std::size_t from, Span& whole, Span& value);

// Mirrors \bNAME\s*=\s*"\s*([\d.eE+-]+)\s*" ; value is the capture.
bool find_number_attribute(const std::string& text, std::string_view name, bool word_boundary, Span& whole, Span& value);

bool find_view_box(const std::string& text, ViewBox& out);

// Constraint: rewrites the first viewBox, width and height; a missing one is left alone.
void write_box(std::string& svg, const std::string& ox, const std::string& oy, const std::string& w, const std::string& h);

// Splits path data into letters and numbers; clean is false when anything else than blanks sits between tokens.
std::vector<PathToken> path_tokens(std::string_view text, bool& clean);

}  // namespace fo4::swf::svg_detail
