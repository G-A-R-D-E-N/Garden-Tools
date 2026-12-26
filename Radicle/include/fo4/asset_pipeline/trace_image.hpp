#pragma once

#include "fo4/swf/swf_trace.hpp"

#include <cstddef>
#include <span>
#include <string>

namespace fo4::asset_pipeline {

// Requires Windows for JPEG; a large DDS yields its first mip within swf::kTraceMaxSide; out changes only on success.
bool decode_trace_image(std::span<const std::byte> bytes, swf::RgbaImage& out, std::string& message);

}  // namespace fo4::asset_pipeline
