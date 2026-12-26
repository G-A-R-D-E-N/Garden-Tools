#pragma once

#include "fo4/swf/swf.hpp"

#include <cstddef>
#include <cstdint>
#include <span>
#include <string>
#include <vector>

namespace fo4::swf {

inline constexpr std::uint32_t kTraceMaxSide = 2048;
inline constexpr std::uint32_t kTraceMaxColours = 64;

struct RgbaImage {
  std::uint32_t width{0};
  std::uint32_t height{0};
  std::vector<std::uint8_t> rgba;
};

struct TraceOptions {
  std::uint32_t max_colours{16};
  /* Invariant: how far in pixels a simplified outline may leave the pixel outline; 0 keeps it exact and uses straight edges only. */
  double tolerance{1.0};
};

struct TracedImport {
  std::uint16_t character_id{0};
  std::uint16_t depth{0};
  std::uint32_t colours{0};
  std::uint32_t edges{0};
};

// Requires a non-interlaced PNG of at most kTraceMaxSide pixels a side; out is replaced only on success.
bool decode_png_rgba(std::span<const std::byte> png, RgbaImage& out, std::string& message);

// Requires rgba to hold width * height * 4 bytes; pixels under half alpha are left empty.
bool trace_define_shape3(const RgbaImage& image, std::uint16_t shape_id, const TraceOptions& options,
                         std::vector<std::byte>& payload, TracedImport& out, std::string& message);

// Plans a DefineShape3 and a PlaceObject2 on the first frame, with an unused character id above every depth in use.
bool plan_trace_import(const SwfFile& file, const RgbaImage& image, const TraceOptions& options,
                       SwfTagPlan& plan, TracedImport& out, std::string& message);

}  // namespace fo4::swf
