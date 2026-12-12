#include "fo4/hkx/relayout_layout_oracle.hpp"

namespace fo4::hkx {
namespace {

constexpr HkxRelayoutOffset k_oracle_offsets_hkRootLevelContainer[] = {{0u, 0u}};
constexpr HkxRelayoutOffset k_oracle_offsets_hkRootLevelContainerNamedVariant[] = {{0u, 0u}, {8u, 4u}, {16u, 8u}};
constexpr HkxRelayoutOffset k_oracle_offsets_hkaAnimationContainer[] = {{16u, 8u}, {32u, 20u}, {48u, 32u}, {64u, 44u}, {80u, 56u}};
constexpr HkxRelayoutOffset k_oracle_offsets_hkaSkeleton[] = {{16u, 8u}, {24u, 12u}, {40u, 24u}, {56u, 36u}, {72u, 48u}, {88u, 60u}, {104u, 72u}, {120u, 84u}};
constexpr HkxRelayoutOffset k_oracle_offsets_hkaBone[] = {{0u, 0u}, {8u, 4u}};
constexpr HkxRelayoutOffset k_oracle_offsets_hkaSkeletonLocalFrameOnBone[] = {{0u, 0u}, {8u, 4u}};
constexpr HkxRelayoutOffset k_oracle_offsets_hkaSkeletonPartition[] = {{0u, 0u}, {8u, 4u}, {10u, 6u}};
constexpr HkxRelayoutOffset k_oracle_offsets_hkaAnimationBinding[] = {{16u, 8u}, {24u, 12u}, {32u, 16u}, {48u, 28u}, {64u, 40u}, {80u, 52u}};
constexpr HkxRelayoutOffset k_oracle_offsets_hkaSplineCompressedAnimation[] = {
    {16u, 8u},  {20u, 12u},  {24u, 16u},  {28u, 20u},  {32u, 24u},  {40u, 28u},  {56u, 40u},  {60u, 44u}, {64u, 48u},
    {68u, 52u}, {72u, 56u},  {76u, 60u},  {80u, 64u},  {88u, 68u},  {104u, 80u}, {120u, 92u}, {136u, 104u}, {152u, 116u}, {168u, 128u}};
constexpr HkxRelayoutOffset k_oracle_offsets_hkaDefaultAnimatedReferenceFrame[] = {{32u, 16u}, {48u, 32u}, {64u, 48u}, {72u, 52u}};
constexpr HkxRelayoutOffset k_oracle_offsets_hkaAnnotationTrack[] = {{0u, 0u}, {8u, 4u}};
constexpr HkxRelayoutOffset k_oracle_offsets_hkaAnnotationTrackAnnotation[] = {{0u, 0u}, {8u, 4u}};
constexpr HkxRelayoutOffset k_oracle_offsets_hkMemoryResourceContainer[] = {{16u, 8u}, {32u, 16u}, {48u, 28u}};
constexpr HkxRelayoutOffset k_oracle_offsets_hkSimpleLocalFrame[] = {{16u, 16u}, {80u, 80u}, {96u, 92u}, {104u, 96u}, {112u, 100u}};

constexpr HkxRelayoutClass k_oracle_classes[] = {
    {"hkRootLevelContainer", 16u, 12u, k_oracle_offsets_hkRootLevelContainer},
    {"hkRootLevelContainerNamedVariant", 24u, 12u, k_oracle_offsets_hkRootLevelContainerNamedVariant},
    {"hkaAnimationContainer", 96u, 68u, k_oracle_offsets_hkaAnimationContainer},
    {"hkaSkeleton", 136u, 96u, k_oracle_offsets_hkaSkeleton},
    {"hkaBone", 16u, 8u, k_oracle_offsets_hkaBone},
    {"hkaSkeletonLocalFrameOnBone", 16u, 8u, k_oracle_offsets_hkaSkeletonLocalFrameOnBone},
    {"hkaSkeletonPartition", 16u, 8u, k_oracle_offsets_hkaSkeletonPartition},
    {"hkaAnimationBinding", 88u, 56u, k_oracle_offsets_hkaAnimationBinding},
    {"hkaSplineCompressedAnimation", 176u, 132u, k_oracle_offsets_hkaSplineCompressedAnimation},
    {"hkaDefaultAnimatedReferenceFrame", 96u, 64u, k_oracle_offsets_hkaDefaultAnimatedReferenceFrame},
    {"hkaAnnotationTrack", 24u, 16u, k_oracle_offsets_hkaAnnotationTrack},
    {"hkaAnnotationTrackAnnotation", 16u, 8u, k_oracle_offsets_hkaAnnotationTrackAnnotation},
    {"hkMemoryResourceContainer", 64u, 40u, k_oracle_offsets_hkMemoryResourceContainer},
    {"hkSimpleLocalFrame", 128u, 112u, k_oracle_offsets_hkSimpleLocalFrame},
};

}

std::span<const HkxRelayoutClass> relayout_oracle_classes() { return k_oracle_classes; }

const HkxRelayoutClass* find_relayout_oracle(const std::string_view class_name) {
  for (const HkxRelayoutClass& entry : k_oracle_classes) {
    if (entry.name == class_name) return &entry;
  }
  return nullptr;
}

}