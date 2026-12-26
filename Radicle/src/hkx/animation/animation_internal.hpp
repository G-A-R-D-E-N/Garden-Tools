#pragma once

#include "fo4/hkx/animation.hpp"
#include "fo4/hkx/layout.hpp"
#include "fo4/hkx/packfile.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <string>
#include <string_view>
#include <vector>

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

// Requires motion_previewable(motion); place_pose for one bone without the per-call validation.
HkxQsTransform place_bone_unchecked(const HkxQsTransform& bone, const HkxExtractedMotion& motion, float time);

std::array<float, 3> rotate_vector(const std::array<float, 4>& q, const std::array<float, 3>& v);
// Requires finite transforms; `child` is local to `parent`, and the result's rotation is normalised.
HkxQsTransform compose(const HkxQsTransform& parent, const HkxQsTransform& child);

// Constraint: the HKX annotation writers take at most 255 bytes of text with no NUL.
inline bool annotation_text_saves(std::string_view text) {
  return text.size() <= 255 && text.find('\0') == std::string_view::npos;
}

inline bool equal_ignore_case(std::string_view left, std::string_view right) {
  return std::equal(left.begin(), left.end(), right.begin(), right.end(), [](char a, char b) {
    return std::tolower(static_cast<unsigned char>(a)) == std::tolower(static_cast<unsigned char>(b));
  });
}

inline bool binding_names_other_skeleton(const std::string& skeleton, const std::string& binding) {
  return !skeleton.empty() && !binding.empty() && !equal_ignore_case(skeleton, binding);
}

// Requires one parent index per bone name.
inline std::vector<std::size_t> root_bones(const HkxSkeleton& skeleton) {
  std::vector<std::size_t> roots;
  for (std::size_t bone = 0; bone < skeleton.bone_names.size(); ++bone) {
    if (skeleton.parent_indices[bone] < 0)
      roots.push_back(bone);
  }
  return roots;
}
}
