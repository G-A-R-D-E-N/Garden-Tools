#pragma once

#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/packfile.hpp"

#include <string>

namespace fo4::hkx::detail {

HkxStatus decode_annotation_tracks(const HkxPackfile& packfile, const HkxObjectView& object,
                                   std::vector<HkxAnnotationTrack>& out);

HkxStatus decode_spline_animation(const HkxPackfile& packfile, const HkxObjectView& object,
                                  const HkxClassLayout& layout, HkxAnimation& out);
HkxStatus decode_interleaved_animation(const HkxPackfile& packfile, const HkxObjectView& object,
                                      const HkxClassLayout& layout, HkxAnimation& out);
HkxStatus decode_lossless_animation(const HkxPackfile& packfile, const HkxObjectView& object,
                                    const HkxClassLayout& layout, HkxAnimation& out);

HkxStatus decode_predictive_animation(const HkxPackfile& packfile, const HkxObjectView& object,
                                      const HkxClassLayout& layout, HkxAnimation& out, std::string& feature);
HkxStatus decode_quantized_animation(const HkxPackfile& packfile, const HkxObjectView& object,
                                     const HkxClassLayout& layout, HkxAnimation& out);

}
