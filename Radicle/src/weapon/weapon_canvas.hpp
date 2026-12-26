#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

namespace fo4::weapon::detail {

struct Rgb {
  std::uint8_t r{0};
  std::uint8_t g{0};
  std::uint8_t b{0};
};

constexpr int k_glyph_advance = 6;
constexpr int k_glyph_height = 7;

// Invariant: every drawing call is clipped to the image and to the current clip rectangle.
class Canvas {
public:
  Canvas(int wide, int tall, Rgb fill);

  int width() const noexcept { return width_; }
  int height() const noexcept { return height_; }
  void clip(int x, int y, int wide, int tall);
  void unclip();
  void set(int x, int y, Rgb colour);
  void rect(int x, int y, int wide, int tall, Rgb colour);
  void line(int x0, int y0, int x1, int y1, Rgb colour);
  // Invariant: letters draw as capitals and a character outside printable ASCII draws as '?'.
  void text(int x, int y, std::string_view words, Rgb colour, int scale = 1);
  std::vector<std::uint8_t> png() const;

private:
  int width_{0};
  int height_{0};
  int left_{0};
  int top_{0};
  int right_{0};
  int bottom_{0};
  std::vector<std::uint8_t> rgba_;
};

// Invariant: a larger depth is nearer the viewer and part is -1 where nothing was drawn.
class Layer {
public:
  Layer(int width, int height);

  int part(int x, int y) const { return parts_[at(x, y)]; }
  float depth(int x, int y) const { return depths_[at(x, y)]; }
  // Requires finite corners; x and y are pixels in this layer and z is the depth.
  void triangle(const std::array<std::array<float, 3>, 3>& corners, int owner);

private:
  std::size_t at(int x, int y) const {
    return static_cast<std::size_t>(y) * static_cast<std::size_t>(width_) + static_cast<std::size_t>(x);
  }

  int width_{0};
  int height_{0};
  std::vector<int> parts_;
  std::vector<float> depths_;
};

}  // namespace fo4::weapon::detail
