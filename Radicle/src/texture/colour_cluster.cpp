#include "colour_cluster.hpp"

#include <algorithm>
#include <cstdint>
#include <limits>

namespace fo4::texture {
namespace {

constexpr int k_refine_passes = 12;

struct Bucket {
  std::array<std::uint64_t, 3> sum{};
  std::uint64_t pixels{0};
};

struct Box {
  std::size_t first{0};
  std::size_t last{0};
  double spread{0.0};
  int axis{0};
};

Box measure(const std::vector<ColourPoint>& points, std::size_t first, std::size_t last) {
  Box box{first, last, 0.0, 0};
  double weight = 0.0;
  std::array<double, 3> sum{};
  std::array<double, 3> square{};
  for (std::size_t i = first; i < last; ++i) {
    weight += points[i].weight;
    for (std::size_t c = 0; c < 3; ++c) {
      const double value = points[i].at[c];
      sum[c] += value * points[i].weight;
      square[c] += value * value * points[i].weight;
    }
  }
  if (last - first < 2 || weight <= 0.0) return box;
  for (std::size_t c = 0; c < 3; ++c) {
    const double spread = square[c] - sum[c] * sum[c] / weight;
    if (spread > box.spread) {
      box.spread = spread;
      box.axis = static_cast<int>(c);
    }
  }
  return box;
}

std::size_t split_at_median(std::vector<ColourPoint>& points, const Box& box) {
  const auto axis = static_cast<std::size_t>(box.axis);
  std::stable_sort(points.begin() + static_cast<std::ptrdiff_t>(box.first),
                   points.begin() + static_cast<std::ptrdiff_t>(box.last),
                   [axis](const ColourPoint& a, const ColourPoint& b) { return a.at[axis] < b.at[axis]; });
  double total = 0.0;
  for (std::size_t i = box.first; i < box.last; ++i) total += points[i].weight;
  double seen = 0.0;
  for (std::size_t i = box.first; i + 1 < box.last; ++i) {
    seen += points[i].weight;
    if (seen * 2.0 >= total) return i + 1;
  }
  return box.last - 1;
}

Colour3 weighted_mean(const std::vector<ColourPoint>& points, std::size_t first, std::size_t last) {
  std::array<double, 3> sum{};
  double weight = 0.0;
  for (std::size_t i = first; i < last; ++i) {
    weight += points[i].weight;
    for (std::size_t c = 0; c < 3; ++c) sum[c] += static_cast<double>(points[i].at[c]) * points[i].weight;
  }
  Colour3 mean{};
  if (weight > 0.0) {
    for (std::size_t c = 0; c < 3; ++c) mean[c] = static_cast<float>(sum[c] / weight);
  }
  return mean;
}

void refine(const std::vector<ColourPoint>& points, std::vector<Colour3>& centres) {
  for (int pass = 0; pass < k_refine_passes; ++pass) {
    std::vector<std::array<double, 3>> sum(centres.size());
    std::vector<double> weight(centres.size(), 0.0);
    for (const auto& point : points) {
      const auto index = nearest_centre(point.at, centres);
      weight[index] += point.weight;
      for (std::size_t c = 0; c < 3; ++c) sum[index][c] += static_cast<double>(point.at[c]) * point.weight;
    }
    bool moved = false;
    for (std::size_t i = 0; i < centres.size(); ++i) {
      if (weight[i] <= 0.0) continue;
      for (std::size_t c = 0; c < 3; ++c) {
        const auto value = static_cast<float>(sum[i][c] / weight[i]);
        moved = moved || value != centres[i][c];
        centres[i][c] = value;
      }
    }
    if (!moved) return;
  }
}

}  // namespace

std::vector<ColourPoint> colour_points(const RgbaImage& image, bool skip_transparent) {
  std::vector<Bucket> buckets(std::size_t{1} << 18);
  for (std::size_t at = 0; at + 3 < image.pixels.size(); at += 4) {
    if (skip_transparent && image.pixels[at + 3] == 0) continue;
    const std::size_t key = (std::size_t{image.pixels[at]} >> 2 << 12) | (std::size_t{image.pixels[at + 1]} >> 2 << 6) |
                            (std::size_t{image.pixels[at + 2]} >> 2);
    auto& bucket = buckets[key];
    for (std::size_t c = 0; c < 3; ++c) bucket.sum[c] += image.pixels[at + c];
    ++bucket.pixels;
  }
  std::vector<ColourPoint> points;
  for (const auto& bucket : buckets) {
    if (bucket.pixels == 0) continue;
    ColourPoint point;
    for (std::size_t c = 0; c < 3; ++c) {
      point.at[c] = static_cast<float>(static_cast<double>(bucket.sum[c]) / static_cast<double>(bucket.pixels));
    }
    point.weight = static_cast<float>(bucket.pixels);
    points.push_back(point);
  }
  return points;
}

std::vector<Colour3> cluster_colours(std::vector<ColourPoint> points, std::size_t count) {
  if (points.empty() || count == 0) return {};
  std::vector<Box> boxes{measure(points, 0, points.size())};
  while (boxes.size() < count) {
    const auto widest = std::max_element(boxes.begin(), boxes.end(),
                                         [](const Box& a, const Box& b) { return a.spread < b.spread; });
    if (widest->spread <= 0.0) break;
    const Box box = *widest;
    const auto middle = split_at_median(points, box);
    *widest = measure(points, box.first, middle);
    boxes.push_back(measure(points, middle, box.last));
  }
  std::vector<Colour3> centres;
  centres.reserve(boxes.size());
  for (const auto& box : boxes) centres.push_back(weighted_mean(points, box.first, box.last));
  refine(points, centres);
  return centres;
}

std::size_t nearest_centre(const Colour3& colour, std::span<const Colour3> centres) noexcept {
  std::size_t best = 0;
  float distance = std::numeric_limits<float>::max();
  for (std::size_t i = 0; i < centres.size(); ++i) {
    const float x = colour[0] - centres[i][0];
    const float y = colour[1] - centres[i][1];
    const float z = colour[2] - centres[i][2];
    const float next = x * x + y * y + z * z;
    if (next < distance) {
      distance = next;
      best = i;
    }
  }
  return best;
}

}  // namespace fo4::texture
