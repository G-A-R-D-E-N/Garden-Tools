#include "fo4/texture/dds.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace fo4::texture {
namespace {

using Texel = std::array<int, 4>;
using Block = std::array<Texel, 16>;
using Vector = std::array<double, 4>;

constexpr std::array<int, 16> k_weights{0, 4, 9, 13, 17, 21, 26, 30, 34, 38, 43, 47, 51, 55, 60, 64};
constexpr int k_refine_passes = 2;
constexpr int k_axis_passes = 8;

struct Candidate {
  std::array<Texel, 2> ends{};
  std::array<int, 16> indices{};
  std::int64_t error{std::numeric_limits<std::int64_t>::max()};
};

int with_low_bit(double value, int bit) {
  const auto high = static_cast<int>(std::lround((value - bit) / 2.0));
  return std::clamp(high, 0, 127) * 2 + bit;
}

Candidate score(const Block& block, const Vector& low, const Vector& high, int low_bit, int high_bit) {
  Candidate out;
  for (std::size_t c = 0; c < 4; ++c) {
    out.ends[0][c] = with_low_bit(low[c], low_bit);
    out.ends[1][c] = with_low_bit(high[c], high_bit);
  }
  std::array<Texel, 16> palette{};
  for (std::size_t i = 0; i < palette.size(); ++i) {
    for (std::size_t c = 0; c < 4; ++c) {
      palette[i][c] = (out.ends[0][c] * (64 - k_weights[i]) + out.ends[1][c] * k_weights[i] + 32) >> 6;
    }
  }
  out.error = 0;
  for (std::size_t at = 0; at < block.size(); ++at) {
    int best = std::numeric_limits<int>::max();
    for (std::size_t i = 0; i < palette.size(); ++i) {
      int error = 0;
      for (std::size_t c = 0; c < 4; ++c) {
        const int delta = palette[i][c] - block[at][c];
        error += delta * delta;
      }
      if (error < best) {
        best = error;
        out.indices[at] = static_cast<int>(i);
      }
    }
    out.error += best;
  }
  return out;
}

void keep_better(const Block& block, const Vector& low, const Vector& high, Candidate& best) {
  int least = 255;
  int most = 0;
  for (const auto& texel : block) {
    least = std::min(least, texel[3]);
    most = std::max(most, texel[3]);
  }
  for (int low_bit = 0; low_bit < 2; ++low_bit) {
    for (int high_bit = 0; high_bit < 2; ++high_bit) {
      if (least == 255 && (low_bit == 0 || high_bit == 0)) continue;
      if (most == 0 && (low_bit == 1 || high_bit == 1)) continue;
      const auto next = score(block, low, high, low_bit, high_bit);
      if (next.error < best.error) best = next;
    }
  }
}

void principal_line(const Block& block, Vector& low, Vector& high) {
  Vector mean{};
  for (const auto& texel : block) {
    for (std::size_t c = 0; c < 4; ++c) mean[c] += texel[c] / 16.0;
  }
  std::array<Vector, 4> spread{};
  for (const auto& texel : block) {
    for (std::size_t a = 0; a < 4; ++a) {
      for (std::size_t b = 0; b < 4; ++b) spread[a][b] += (texel[a] - mean[a]) * (texel[b] - mean[b]);
    }
  }
  std::size_t widest = 0;
  for (std::size_t c = 1; c < 4; ++c) {
    if (spread[c][c] > spread[widest][widest]) widest = c;
  }
  Vector axis = spread[widest];
  for (int pass = 0; pass < k_axis_passes; ++pass) {
    Vector next{};
    double length = 0.0;
    for (std::size_t a = 0; a < 4; ++a) {
      for (std::size_t b = 0; b < 4; ++b) next[a] += spread[a][b] * axis[b];
      length += next[a] * next[a];
    }
    if (length <= 0.0) break;
    for (std::size_t c = 0; c < 4; ++c) axis[c] = next[c] / std::sqrt(length);
  }
  double first = 0.0;
  double last = 0.0;
  for (const auto& texel : block) {
    double along = 0.0;
    for (std::size_t c = 0; c < 4; ++c) along += (texel[c] - mean[c]) * axis[c];
    first = std::min(first, along);
    last = std::max(last, along);
  }
  for (std::size_t c = 0; c < 4; ++c) {
    low[c] = std::clamp(mean[c] + axis[c] * first, 0.0, 255.0);
    high[c] = std::clamp(mean[c] + axis[c] * last, 0.0, 255.0);
  }
}

bool least_squares(const Block& block, const Candidate& from, Vector& low, Vector& high) {
  double aa = 0.0;
  double ab = 0.0;
  double bb = 0.0;
  Vector to_low{};
  Vector to_high{};
  for (std::size_t at = 0; at < block.size(); ++at) {
    const double b = k_weights[static_cast<std::size_t>(from.indices[at])] / 64.0;
    const double a = 1.0 - b;
    aa += a * a;
    ab += a * b;
    bb += b * b;
    for (std::size_t c = 0; c < 4; ++c) {
      to_low[c] += a * block[at][c];
      to_high[c] += b * block[at][c];
    }
  }
  const double determinant = aa * bb - ab * ab;
  if (std::abs(determinant) < 1e-9) return false;
  for (std::size_t c = 0; c < 4; ++c) {
    low[c] = std::clamp((bb * to_low[c] - ab * to_high[c]) / determinant, 0.0, 255.0);
    high[c] = std::clamp((aa * to_high[c] - ab * to_low[c]) / determinant, 0.0, 255.0);
  }
  return true;
}

class BitWriter {
 public:
  explicit BitWriter(std::uint8_t* block) noexcept : block_(block) {}

  void put(int value, int count) noexcept {
    for (int i = 0; i < count; ++i, ++at_) {
      if ((value >> i) & 1) block_[at_ / 8] = static_cast<std::uint8_t>(block_[at_ / 8] | (1 << (at_ % 8)));
    }
  }

 private:
  std::uint8_t* block_;
  int at_{0};
};

void encode_block(const Block& block, std::uint8_t* out) {
  Vector low{};
  Vector high{};
  principal_line(block, low, high);
  Candidate best;
  keep_better(block, low, high, best);
  for (int pass = 0; pass < k_refine_passes && best.error != 0; ++pass) {
    if (!least_squares(block, best, low, high)) break;
    keep_better(block, low, high, best);
  }
  // Invariant: the first texel's index is stored in 3 bits, so its top bit must be clear.
  if (best.indices[0] >= 8) {
    std::swap(best.ends[0], best.ends[1]);
    for (auto& index : best.indices) index = 15 - index;
  }
  BitWriter bits(out);
  bits.put(1 << 6, 7);
  for (std::size_t c = 0; c < 4; ++c) {
    bits.put(best.ends[0][c] >> 1, 7);
    bits.put(best.ends[1][c] >> 1, 7);
  }
  bits.put(best.ends[0][0] & 1, 1);
  bits.put(best.ends[1][0] & 1, 1);
  for (std::size_t at = 0; at < best.indices.size(); ++at) bits.put(best.indices[at], at == 0 ? 3 : 4);
}

}  // namespace

std::vector<std::uint8_t> encode_bc7(std::span<const std::uint8_t> rgba, int width, int height) {
  if (width <= 0 || height <= 0 || rgba.size() < static_cast<std::size_t>(width) * height * 4) {
    throw dds_error{"InvalidData", "BC7: the pixels do not match the size"};
  }
  const int columns = (width + 3) / 4;
  const int rows = (height + 3) / 4;
  std::vector<std::uint8_t> out(static_cast<std::size_t>(columns) * rows * 16);
  Block block{};
  for (int by = 0; by < rows; ++by) {
    for (int bx = 0; bx < columns; ++bx) {
      for (int i = 0; i < 16; ++i) {
        const int x = std::min(width - 1, bx * 4 + i % 4);
        const int y = std::min(height - 1, by * 4 + i / 4);
        const auto at = (static_cast<std::size_t>(y) * width + x) * 4;
        for (std::size_t c = 0; c < 4; ++c) block[static_cast<std::size_t>(i)][c] = rgba[at + c];
      }
      encode_block(block, out.data() + (static_cast<std::size_t>(by) * columns + bx) * 16);
    }
  }
  return out;
}

}  // namespace fo4::texture
