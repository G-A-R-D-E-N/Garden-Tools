#include "hkx_animation_fixture.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <utility>
#include <vector>

namespace test_hkx_animation_lossless_suite {

using fo4::hkx::HkxAnimation;
using fo4::hkx::HkxAnimationKind;
using fo4::hkx::HkxPackfile;
using fo4::hkx::HkxStatus;
using fo4::hkx::read_animation;
using fo4::hkx::read_packfile;
using namespace fo4::test::hkx;

TEST(HkxAnimation, ALosslessFloatOnlyClipKeepsItsDeclaredFramesAndFloatSamples) {
  // Constraint: detects a zero-track clip whose declared frames and float samples were dropped, so it read as empty.
  const auto bytes = lossless_shape_packfile(4, 0, 0, 0, 2, 8, 0, 0.0f, true, 2.5f);
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimation animation;
  ASSERT_EQ(read_animation(packfile, animation), HkxStatus::Ok);
  EXPECT_EQ(animation.kind, HkxAnimationKind::Lossless);
  EXPECT_EQ(animation.frame_count, 4u);
  EXPECT_FLOAT_EQ(animation.frame_duration, 2.0f / 3.0f);
  EXPECT_EQ(animation.blocks.count, 1u);
  EXPECT_EQ(animation.blocks.max_frames_per_block, 4u);
  EXPECT_EQ(animation.float_track_count, 2);
  ASSERT_EQ(animation.float_tracks.size(), 8u);
  EXPECT_FLOAT_EQ(animation.float_tracks[0], 2.5f);
  EXPECT_TRUE(animation.tracks.empty());
}

}  // namespace test_hkx_animation_lossless_suite

namespace test_hkx_animation_predictive_suite {

using fo4::hkx::HkxAnimation;
using fo4::hkx::HkxAnimationKind;
using fo4::hkx::HkxPackfile;
using fo4::hkx::HkxStatus;
using fo4::hkx::read_animation;
using fo4::hkx::read_packfile;
using namespace fo4::test::hkx;

namespace {

constexpr const char* kClass = "hkaPredictiveCompressedAnimation";
constexpr std::size_t kLaneComponents = 10;
constexpr std::array<std::uint16_t, kLaneComponents> kLaneSlots{0, 1, 2, 4, 5, 6, 7, 8, 9, 10};

enum class Fault {
  None,
  Width,
  Float,
  Boundary,
  Static,
  Renorm,
  Mixed,
  Reference,
  Truncated,
  Padding,
};

using Sampler = std::function<int(std::size_t lane, std::size_t frame)>;

struct Spec {
  std::size_t frames{1};
  std::size_t bones{1};
  bool fixed_range{false};
  Fault fault{Fault::None};
  Sampler sampler{};
  std::int64_t declared_tracks{-1};
};

Spec make_spec(std::size_t frames, std::size_t bones, bool fixed_range, Fault fault = Fault::None) {
  Spec spec;
  spec.frames = frames;
  spec.bones = bones;
  spec.fixed_range = fixed_range;
  spec.fault = fault;
  return spec;
}

using Block = std::array<std::array<int, 16>, 16>;

struct Bits {
  std::array<std::uint8_t, 17> bytes{};

  void put(std::size_t at, std::uint32_t value, std::size_t count) {
    for (std::size_t k = 0; k < count; ++k) {
      if (((value >> k) & 1u) != 0) bytes[(at + k) / 8] = static_cast<std::uint8_t>(bytes[(at + k) / 8] | (1u << ((at + k) % 8)));
    }
  }
};

bool fits(int value, std::size_t width) {
  if (width == 0) return value == 0;
  const int limit = 1 << (width - 1);
  return value >= -limit && value < limit;
}

std::vector<std::uint8_t> encode_fields(const Block& fields) {
  std::vector<std::uint8_t> bytes(16, 0);
  for (std::size_t track = 0; track < 16; ++track) {
    std::uint8_t descriptor = 0;
    for (std::size_t half = 0; half < 2; ++half) {
      Bits bits;
      std::size_t position = 0;
      for (std::size_t pair = 0; pair < 4; ++pair) {
        const int a = fields[track][half * 8 + pair * 2];
        const int b = fields[track][half * 8 + pair * 2 + 1];
        std::size_t width = 0;
        while (width < 14 && !(fits(a, width) && fits(b, width))) ++width;
        const std::uint32_t mask = (1u << width) - 1;
        bits.put(position, static_cast<std::uint32_t>(width), 4);
        bits.put(position + 4, static_cast<std::uint32_t>(a) & mask, width);
        bits.put(position + 4 + width, static_cast<std::uint32_t>(b) & mask, width);
        position += 4 + 2 * width;
      }
      const std::size_t count = (position + 7) / 8;
      descriptor = static_cast<std::uint8_t>(descriptor | ((count - 1) << (half == 0 ? 4 : 0)));
      for (std::size_t i = count; i-- > 0;) bytes.push_back(bits.bytes[i]);
    }
    bytes[track] = descriptor;
  }
  return bytes;
}

std::vector<std::uint8_t> encode_samples(const Block& samples) {
  Block fields{};
  for (std::size_t track = 0; track < 16; ++track) {
    std::array<std::int16_t, 16> differences{};
    for (std::size_t s = 0; s < 16; ++s) differences[s] = static_cast<std::int16_t>(samples[track][s] * 4);
    for (int pass = 0; pass < 3; ++pass) {
      for (std::size_t s = 15; s > 0; --s) {
        differences[s] = static_cast<std::int16_t>(differences[s] - differences[s - 1]);
      }
    }
    for (std::size_t s = 0; s < 16; ++s) fields[track][s] = differences[s] >> 2;
  }
  return encode_fields(fields);
}

int default_sample(std::size_t lane, std::size_t frame, bool fixed_range) {
  const std::size_t component = lane % kLaneComponents;
  if (component == 0) return static_cast<int>(frame + lane / kLaneComponents * 100);
  if (component >= 6) return fixed_range ? 8191 : 4;
  return 0;
}

float fixed_scale() {
  const std::uint32_t bits = 0x39000400u;
  float value = 0.0f;
  std::memcpy(&value, &bits, sizeof value);
  return value;
}

std::vector<std::byte> to_bytes(const std::vector<std::uint8_t>& source) {
  std::vector<std::byte> out(source.size());
  std::memcpy(out.data(), source.data(), source.size());
  return out;
}

void align_data(std::vector<std::byte>& data) {
  while (data.size() % 16 != 0) data.push_back(std::byte{0});
}

std::vector<std::byte> predictive_packfile(const Spec& spec) {
  const std::size_t frames = spec.frames;
  const std::size_t bones = spec.bones;
  const std::size_t blocks = (frames - 1) / 15 + 1;
  const std::size_t count = kLaneComponents * bones;
  const std::size_t groups = (count + 15) / 16;
  Sampler sampler = spec.sampler;
  if (!sampler) {
    sampler = [&](std::size_t lane, std::size_t frame) { return default_sample(lane, frame, spec.fixed_range); };
  }

  std::vector<std::uint8_t> compressed;
  std::vector<std::uint16_t> ints;
  for (std::size_t block = 0; block < blocks; ++block) {
    for (std::size_t group = 0; group < groups; ++group) {
      Block samples{};
      for (std::size_t lane = 0; lane < 16; ++lane) {
        for (std::size_t sample = 0; sample < 16; ++sample) {
          const std::size_t frame = std::min(frames - 1, block * 15 + sample);
          samples[lane][sample] = sampler(group * 16 + lane, frame);
        }
      }
      std::vector<std::uint8_t> bytes = encode_samples(samples);
      if (spec.fault == Fault::Width && block == 0 && group == 0) {
        const std::size_t first_end = 16 + (bytes[0] >> 4) + 1;
        bytes[first_end - 1] = static_cast<std::uint8_t>(bytes[first_end - 1] | 15);
      }
      if (spec.fault == Fault::Padding && block == 0 && group == 0) {
        std::size_t start = 16;
        for (std::size_t lane = 0; lane < 10; ++lane) start += (bytes[lane] >> 4) + 1 + (bytes[lane] & 15) + 1;
        const std::size_t first_end = start + (bytes[10] >> 4) + 1;
        bytes[first_end - 1] = static_cast<std::uint8_t>(bytes[first_end - 1] | 15);
      }
      compressed.insert(compressed.end(), bytes.begin(), bytes.end());
    }
    ints.push_back(static_cast<std::uint16_t>(compressed.size() & 0xffff));
    ints.push_back(static_cast<std::uint16_t>(compressed.size() >> 16));
  }

  std::array<std::uint32_t, 9> offsets{};
  offsets[1] = offsets[2] = static_cast<std::uint32_t>(ints.size());
  for (std::size_t i = 0; i < groups; ++i) ints.push_back(0xffff);
  offsets[3] = static_cast<std::uint32_t>(ints.size());
  for (std::size_t i = 0; i < groups; ++i) {
    ints.push_back(static_cast<std::uint16_t>(spec.fixed_range ? 0xffff : static_cast<std::uint16_t>(spec.fault == Fault::Mixed ? 1 : 0)));
  }
  offsets[4] = static_cast<std::uint32_t>(ints.size());
  for (std::size_t bone = 0; bone < bones; ++bone) {
    for (std::uint16_t slot : kLaneSlots) ints.push_back(static_cast<std::uint16_t>(bone * 12 + slot));
  }
  offsets[5] = static_cast<std::uint32_t>(ints.size());
  if (spec.fault == Fault::Boundary) ints.push_back(0);
  offsets[6] = static_cast<std::uint32_t>(ints.size());
  if (spec.fault == Fault::Static) ints.push_back(0);
  offsets[7] = offsets[8] = static_cast<std::uint32_t>(ints.size());
  if (spec.fault == Fault::Renorm) ints.push_back(0);
  if (spec.fault == Fault::Reference) ints[offsets[4] + 9] = 11;
  if (spec.fault == Fault::Truncated) compressed.pop_back();

  std::vector<std::byte> names;
  const auto name_at = add_class_name(names, signature_of(kClass), kClass);
  std::vector<std::byte> data(fo4::hkx::find_layout(kClass)->size, std::byte{0});
  std::vector<std::uint32_t> local;

  align_data(data);
  const std::size_t compressed_at = data.size();
  const std::vector<std::byte> compressed_bytes = to_bytes(compressed);
  data.insert(data.end(), compressed_bytes.begin(), compressed_bytes.end());
  align_data(data);
  const std::size_t ints_at = data.size();
  for (std::uint16_t value : ints) {
    data.push_back(static_cast<std::byte>(value & 0xff));
    data.push_back(static_cast<std::byte>(value >> 8));
  }
  align_data(data);
  const std::size_t floats_at = data.size();
  const std::size_t float_count = spec.fixed_range ? 0 : count * 2;
  for (std::size_t i = 0; i < float_count; ++i) put_float(data, i < count ? 0.25f : 0.0f);

  link(local, member_at(kClass, "compressedData"), compressed_at);
  set_count(data, member_at(kClass, "compressedData"), compressed.size());
  link(local, member_at(kClass, "intData"), ints_at);
  set_count(data, member_at(kClass, "intData"), ints.size());
  if (float_count > 0) link(local, member_at(kClass, "floatData"), floats_at);
  set_count(data, member_at(kClass, "floatData"), float_count);

  for (std::size_t i = 0; i < offsets.size(); ++i) {
    patch_u32(data, member_at(kClass, "intArrayOffsets") + 4 * i, offsets[i]);
  }
  patch_u32(data, member_at(kClass, "floatArrayOffsets") + 8, spec.fixed_range ? 0 : static_cast<std::uint32_t>(count));
  const std::uint32_t float_slots = spec.fault == Fault::Float ? 1 : 0;
  set_int_member(data, kClass, "numBones", static_cast<std::uint32_t>(bones));
  set_int_member(data, kClass, "numFloatSlots", float_slots);
  set_int_member(data, kClass, "numFrames", static_cast<std::uint32_t>(frames));
  set_float_member(data, "hkaAnimation", "duration", static_cast<float>(std::max<std::size_t>(1, frames - 1)));
  const auto declared_tracks = spec.declared_tracks < 0 ? bones : static_cast<std::size_t>(spec.declared_tracks);
  set_int_member(data, "hkaAnimation", "numberOfTransformTracks", static_cast<std::uint32_t>(declared_tracks));
  set_int_member(data, "hkaAnimation", "numberOfFloatTracks", float_slots);

  return build_packfile({
      TestSection{"__classnames__", names, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", std::move(data), std::move(local), {}, {0, 0, name_at}},
  });
}

HkxStatus decode(const std::vector<std::byte>& bytes, HkxAnimation& animation) {
  HkxPackfile packfile;
  EXPECT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  return read_animation(packfile, animation);
}

float expected_lane(int quantised, bool fixed_range) {
  const float scale = fixed_range ? fixed_scale() : 0.25f;
  return static_cast<float>(quantised) * scale;
}

}  // namespace

TEST(HkxAnimationPredictive, DecodesRampsAcrossBlockBoundaries) {
  // Constraint: detects a block stride of 16 instead of 15, which would shift every frame after the first block.
  struct Shape {
    std::size_t frames;
    std::size_t bones;
    bool fixed;
  };
  for (const Shape shape : {Shape{1, 1, false}, Shape{15, 1, false}, Shape{16, 1, false}, Shape{17, 2, false},
                            Shape{31, 2, false}, Shape{32, 1, true}}) {
    SCOPED_TRACE(shape.frames);
    HkxAnimation animation;
    ASSERT_EQ(decode(predictive_packfile(make_spec(shape.frames, shape.bones, shape.fixed)), animation), HkxStatus::Ok);
    EXPECT_EQ(animation.kind, HkxAnimationKind::Predictive);
    EXPECT_EQ(animation.class_name, kClass);
    EXPECT_EQ(animation.frame_count, shape.frames);
    EXPECT_EQ(animation.blocks.count, (shape.frames - 1) / 15 + 1);
    EXPECT_EQ(animation.float_track_count, 0);
    ASSERT_EQ(animation.tracks.size(), shape.bones);
    for (std::size_t bone = 0; bone < shape.bones; ++bone) {
      const auto& track = animation.tracks[bone];
      ASSERT_EQ(track.translations.size(), shape.frames);
      EXPECT_TRUE(track.rotation_animated);
      for (std::size_t frame = 0; frame < shape.frames; ++frame) {
        EXPECT_FLOAT_EQ(track.translations[frame][0],
                        expected_lane(static_cast<int>(frame + bone * 100), shape.fixed));
        EXPECT_FLOAT_EQ(track.rotations[frame][3], expected_lane(shape.fixed ? 8191 : 4, shape.fixed));
        EXPECT_FLOAT_EQ(track.scales[frame][0], expected_lane(shape.fixed ? 8191 : 4, shape.fixed));
      }
    }
  }
}

TEST(HkxAnimationPredictive, TimingFollowsTheDeclaredDuration) {
  HkxAnimation animation;
  ASSERT_EQ(decode(predictive_packfile(make_spec(31, 1, false)), animation), HkxStatus::Ok);
  EXPECT_FLOAT_EQ(animation.duration, 30.0f);
  EXPECT_FLOAT_EQ(animation.frame_duration, 1.0f);
  EXPECT_FLOAT_EQ(animation.blocks.block_duration, 15.0f);
  EXPECT_EQ(animation.blocks.max_frames_per_block, 16u);
}

TEST(HkxAnimationPredictive, ReconstructsWrappingThirdDifferencesOnEveryLane) {
  // Constraint: detects an inverse difference that does not wrap at int16 or that scatters lanes to the wrong slots.
  std::uint32_t state = 683;
  const auto next = [&state]() {
    state = state * 1664525u + 1013904223u;
    return static_cast<int>((state >> 8) % 16384u) - 8192;
  };
  constexpr std::size_t kFrames = 15;
  std::vector<std::array<int, kFrames>> values(kLaneComponents);
  for (auto& lane : values) {
    for (int& value : lane) value = next();
  }
  Spec spec = make_spec(kFrames, 1, false);
  spec.sampler = [&](std::size_t lane, std::size_t frame) { return lane < kLaneComponents ? values[lane][frame] : 0; };
  HkxAnimation animation;
  ASSERT_EQ(decode(predictive_packfile(spec), animation), HkxStatus::Ok);
  ASSERT_EQ(animation.tracks.size(), 1u);
  const auto& track = animation.tracks[0];
  for (std::size_t frame = 0; frame < kFrames; ++frame) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      EXPECT_FLOAT_EQ(track.translations[frame][axis], expected_lane(values[axis][frame], false));
      EXPECT_FLOAT_EQ(track.scales[frame][axis], expected_lane(values[7 + axis][frame], false));
    }
    for (std::size_t axis = 0; axis < 4; ++axis) {
      EXPECT_FLOAT_EQ(track.rotations[frame][axis], expected_lane(values[3 + axis][frame], false));
    }
  }
}

TEST(HkxAnimationPredictive, AResidualWidthOfFifteenIsUnsupported) {
  HkxAnimation animation;
  EXPECT_EQ(decode(predictive_packfile(make_spec(31, 1, false, Fault::Width)), animation), HkxStatus::UnsupportedLayout);
  EXPECT_TRUE(animation.tracks.empty());
  // Constraint: detects a refusal that reaches the caller without the case that was declined.
  EXPECT_EQ(animation.refusal.class_name, kClass);
  EXPECT_EQ(animation.refusal.feature, "a residual width above the supported 0..14 arithmetic");
}

TEST(HkxAnimationPredictive, UnresolvedLayoutsAreUnsupportedAndNameTheRefusedCase) {
  // Constraint: detects a refused clip listed as "unsupported" only, so nobody can tell which unresolved layout to close first.
  const std::array<std::pair<Fault, const char*>, 6> cases{{
      {Fault::Float, "float-track and float/bone boundary sampling"},
      {Fault::Boundary, "float-track and float/bone boundary sampling"},
      {Fault::Static, "static track index walks"},
      {Fault::Renorm, "quaternion renormalization index consumption"},
      {Fault::Mixed, "mixed fixed/ranged scale-array cursor association"},
      {Fault::Reference, "reference/default pose reconstruction"},
  }};
  for (const auto& [fault, feature] : cases) {
    SCOPED_TRACE(static_cast<int>(fault));
    HkxAnimation animation;
    EXPECT_EQ(decode(predictive_packfile(make_spec(31, 1, false, fault)), animation), HkxStatus::UnsupportedLayout);
    EXPECT_TRUE(animation.tracks.empty());
    EXPECT_EQ(animation.refusal.class_name, kClass);
    EXPECT_EQ(animation.refusal.feature, feature);
  }
}

TEST(HkxAnimationPredictive, TruncatedCompressedDataIsMalformedNotUnsupported) {
  HkxAnimation animation;
  EXPECT_EQ(decode(predictive_packfile(make_spec(31, 1, false, Fault::Truncated)), animation), HkxStatus::BadSection);
  // Constraint: detects a BadSection clip listed as an unresolved layout, which would send a corrupt file to the decode backlog.
  EXPECT_TRUE(animation.refusal.class_name.empty());
  EXPECT_TRUE(animation.refusal.feature.empty());
}

TEST(HkxAnimationPredictive, ASignatureWithoutAVerifiedLayoutIsRefusedAndNamed) {
  // Constraint: detects a known animation class with a foreign signature read as the verified layout, or refused with no class named.
  std::vector<std::byte> names;
  const auto name_at = add_class_name(names, signature_of(kClass) ^ 1u, kClass);
  const auto bytes = build_packfile({
      TestSection{"__classnames__", names, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", filled(fo4::hkx::find_layout(kClass)->size, std::byte{0}), {}, {}, {0, 0, name_at}},
  });
  HkxAnimation animation;
  EXPECT_EQ(decode(bytes, animation), HkxStatus::UnsupportedLayout);
  EXPECT_EQ(animation.refusal.class_name, kClass);
  EXPECT_EQ(animation.refusal.feature, "no verified layout for this class signature");
}

TEST(HkxAnimationPredictive, JunkInAPaddingLaneDoesNotRefuseTheFile) {
  // Constraint: detects a decoder that reads the lanes past the dynamic count instead of skipping them.
  HkxAnimation animation;
  ASSERT_EQ(decode(predictive_packfile(make_spec(31, 1, false, Fault::Padding)), animation), HkxStatus::Ok);
  EXPECT_EQ(animation.frame_count, 31u);
}

TEST(HkxAnimationPredictive, AnEmptyClipDecodesToNoTracks) {
  std::vector<std::byte> names;
  const auto name_at = add_class_name(names, signature_of(kClass), kClass);
  const auto bytes = build_packfile({
      TestSection{"__classnames__", names, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", filled(fo4::hkx::find_layout(kClass)->size, std::byte{0}), {}, {}, {0, 0, name_at}},
  });
  HkxAnimation animation;
  ASSERT_EQ(decode(bytes, animation), HkxStatus::Ok);
  EXPECT_EQ(animation.kind, HkxAnimationKind::Predictive);
  EXPECT_TRUE(animation.tracks.empty());
  EXPECT_EQ(animation.frame_count, 0u);
}

TEST(HkxAnimationPredictive, ABaseTrackCountThatDisagreesWithTheCodecCountIsBadSection) {
  HkxAnimation animation;
  Spec spec = make_spec(16, 1, false);
  spec.declared_tracks = 2;
  EXPECT_EQ(decode(predictive_packfile(spec), animation), HkxStatus::BadSection);
}

TEST(HkxAnimationPredictive, ASecondSupportedClipInTheFileIsStillRefused) {
  std::vector<std::byte> names;
  const auto first = add_class_name(names, signature_of(kClass), kClass);
  const auto second = add_class_name(names, signature_of("hkaQuantizedAnimation"), "hkaQuantizedAnimation");
  std::vector<std::byte> data = filled(fo4::hkx::find_layout(kClass)->size, std::byte{0});
  const std::size_t quantized_at = data.size();
  const auto quantized = filled(fo4::hkx::find_layout("hkaQuantizedAnimation")->size, std::byte{0});
  data.insert(data.end(), quantized.begin(), quantized.end());
  const auto bytes = build_packfile({
      TestSection{"__classnames__", names, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", std::move(data), {}, {}, {0, 0, first, static_cast<std::uint32_t>(quantized_at), 0, second}},
  });
  HkxPackfile packfile;
  ASSERT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  HkxAnimation animation;
  EXPECT_EQ(read_animation(packfile, animation), HkxStatus::UnsupportedLayout);
}

}  // namespace test_hkx_animation_predictive_suite

namespace test_hkx_animation_quantized_suite {

using fo4::hkx::HkxAnimation;
using fo4::hkx::HkxAnimationKind;
using fo4::hkx::HkxPackfile;
using fo4::hkx::HkxStatus;
using fo4::hkx::read_animation;
using fo4::hkx::read_packfile;
using namespace fo4::test::hkx;

namespace {

constexpr const char* kClass = "hkaQuantizedAnimation";
constexpr std::size_t kHeaderBytes = 40;
constexpr float kRotationStep = 4.3161006e-05f;
constexpr float kRotationBias = 0.70710677f;

using Rot = std::array<std::uint8_t, 6>;
using Bytes = std::vector<std::uint8_t>;

Rot encode_quaternion(const std::array<float, 4>& q) {
  std::size_t omitted = 0;
  for (std::size_t i = 1; i < 4; ++i) {
    if (std::fabs(q[i]) > std::fabs(q[omitted])) omitted = i;
  }
  std::array<std::uint16_t, 3> words{};
  for (std::size_t i = 0, next = 0; i < 4; ++i) {
    if (i == omitted) continue;
    const float step = std::round((q[i] + kRotationBias) / kRotationStep);
    words[next++] = static_cast<std::uint16_t>(std::clamp(step, 0.0f, 32767.0f));
  }
  words[0] = static_cast<std::uint16_t>(words[0] | ((omitted & 1) << 15));
  words[1] = static_cast<std::uint16_t>(words[1] | (((omitted >> 1) & 1) << 15));
  words[2] = static_cast<std::uint16_t>(words[2] | (q[omitted] < 0.0f ? 0x8000 : 0));
  Rot out{};
  for (std::size_t i = 0; i < 3; ++i) {
    out[2 * i] = static_cast<std::uint8_t>(words[i] & 0xff);
    out[2 * i + 1] = static_cast<std::uint8_t>(words[i] >> 8);
  }
  return out;
}

struct Scalar {
  std::size_t slot;
  float value;
};

struct Dynamic {
  std::size_t slot;
  float scale;
  float offset;
  std::vector<std::uint16_t> frames;
};

struct StaticRotation {
  std::size_t slot;
  Rot bytes;
};

struct DynamicRotation {
  std::size_t slot;
  std::vector<Rot> frames;
};

struct Spec {
  std::size_t bones{1};
  std::size_t floats{0};
  std::size_t frames{1};
  float duration{1.0f};
  std::vector<Scalar> static_a;
  std::vector<Scalar> static_b;
  std::vector<StaticRotation> static_rotations;
  std::vector<Scalar> static_floats;
  std::vector<Dynamic> dynamic_a;
  std::vector<Dynamic> dynamic_b;
  std::vector<DynamicRotation> dynamic_rotations;
  std::vector<Dynamic> dynamic_floats;
  std::size_t extra_stride{0};
};

void push16(Bytes& bytes, std::uint16_t value) {
  bytes.push_back(static_cast<std::uint8_t>(value & 0xff));
  bytes.push_back(static_cast<std::uint8_t>(value >> 8));
}

void push_float(Bytes& bytes, float value) {
  std::uint8_t raw[4];
  std::memcpy(raw, &value, sizeof raw);
  bytes.insert(bytes.end(), raw, raw + 4);
}

void pad16(Bytes& bytes) {
  while (bytes.size() % 16 != 0) bytes.push_back(0);
}

void set_word(Bytes& blob, std::size_t index, std::uint16_t value) {
  blob[2 * index] = static_cast<std::uint8_t>(value & 0xff);
  blob[2 * index + 1] = static_cast<std::uint8_t>(value >> 8);
}

std::size_t word(const Bytes& blob, std::size_t index) {
  return static_cast<std::size_t>(blob[2 * index]) | (static_cast<std::size_t>(blob[2 * index + 1]) << 8);
}

Bytes build_blob(const Spec& spec) {
  Bytes blob(kHeaderBytes, 0);
  const std::size_t nr = spec.static_rotations.size();
  const std::size_t nf = spec.static_floats.size();
  const std::size_t ds = spec.dynamic_a.size() + spec.dynamic_b.size();
  const std::size_t dr = spec.dynamic_rotations.size();
  const std::size_t df = spec.dynamic_floats.size();
  const std::size_t stride = 2 * ds + 6 * dr + 2 * df + spec.extra_stride;

  pad16(blob);
  const std::size_t static_indices = blob.size();
  for (const auto* list : {&spec.static_a, &spec.static_b}) {
    for (const Scalar& scalar : *list) push16(blob, static_cast<std::uint16_t>(scalar.slot));
  }
  for (const StaticRotation& rotation : spec.static_rotations) push16(blob, static_cast<std::uint16_t>(rotation.slot / 4));
  for (const Scalar& scalar : spec.static_floats) push16(blob, static_cast<std::uint16_t>(scalar.slot));

  pad16(blob);
  const std::size_t dynamic_indices = blob.size();
  for (const auto* list : {&spec.dynamic_a, &spec.dynamic_b}) {
    for (const Dynamic& scalar : *list) push16(blob, static_cast<std::uint16_t>(scalar.slot));
  }
  for (const DynamicRotation& rotation : spec.dynamic_rotations) {
    push16(blob, static_cast<std::uint16_t>(rotation.slot / 4));
  }
  for (const Dynamic& scalar : spec.dynamic_floats) push16(blob, static_cast<std::uint16_t>(scalar.slot));

  pad16(blob);
  const std::size_t static_values = blob.size();
  for (const auto* list : {&spec.static_a, &spec.static_b}) {
    for (const Scalar& scalar : *list) push_float(blob, scalar.value);
  }
  for (const StaticRotation& rotation : spec.static_rotations) blob.insert(blob.end(), rotation.bytes.begin(), rotation.bytes.end());
  pad16(blob);
  for (const Scalar& scalar : spec.static_floats) push_float(blob, scalar.value);

  pad16(blob);
  const std::size_t offsets_at = blob.size();
  for (const auto* list : {&spec.dynamic_a, &spec.dynamic_b}) {
    for (const Dynamic& scalar : *list) push_float(blob, scalar.offset);
  }
  pad16(blob);
  for (const Dynamic& scalar : spec.dynamic_floats) push_float(blob, scalar.offset);

  pad16(blob);
  const std::size_t scales_at = blob.size();
  for (const auto* list : {&spec.dynamic_a, &spec.dynamic_b}) {
    for (const Dynamic& scalar : *list) push_float(blob, scalar.scale);
  }
  pad16(blob);
  for (const Dynamic& scalar : spec.dynamic_floats) push_float(blob, scalar.scale);

  pad16(blob);
  const std::size_t records_at = blob.size();
  for (std::size_t frame = 0; frame < spec.frames; ++frame) {
    const std::size_t record = blob.size();
    for (const auto* list : {&spec.dynamic_a, &spec.dynamic_b}) {
      for (const Dynamic& scalar : *list) push16(blob, scalar.frames[frame]);
    }
    for (const DynamicRotation& rotation : spec.dynamic_rotations) {
      blob.insert(blob.end(), rotation.frames[frame].begin(), rotation.frames[frame].end());
    }
    for (const Dynamic& scalar : spec.dynamic_floats) push16(blob, scalar.frames[frame]);
    blob.resize(record + stride, 0);
  }

  set_word(blob, 0, static_cast<std::uint16_t>(records_at));
  set_word(blob, 1, static_cast<std::uint16_t>(spec.bones));
  set_word(blob, 2, static_cast<std::uint16_t>(spec.floats));
  set_word(blob, 3, static_cast<std::uint16_t>(spec.frames));
  std::memcpy(blob.data() + 8, &spec.duration, sizeof spec.duration);
  set_word(blob, 6, static_cast<std::uint16_t>(spec.static_a.size()));
  set_word(blob, 7, static_cast<std::uint16_t>(nr));
  set_word(blob, 8, static_cast<std::uint16_t>(spec.static_b.size()));
  set_word(blob, 9, static_cast<std::uint16_t>(nf));
  set_word(blob, 10, static_cast<std::uint16_t>(spec.dynamic_a.size()));
  set_word(blob, 11, static_cast<std::uint16_t>(dr));
  set_word(blob, 12, static_cast<std::uint16_t>(spec.dynamic_b.size()));
  set_word(blob, 13, static_cast<std::uint16_t>(df));
  set_word(blob, 14, static_cast<std::uint16_t>(stride));
  set_word(blob, 15, static_cast<std::uint16_t>(static_indices));
  set_word(blob, 16, static_cast<std::uint16_t>(dynamic_indices));
  set_word(blob, 17, static_cast<std::uint16_t>(static_values));
  set_word(blob, 18, static_cast<std::uint16_t>(offsets_at));
  set_word(blob, 19, static_cast<std::uint16_t>(scales_at));
  return blob;
}

std::vector<std::byte> quantized_packfile(const Bytes& blob, std::size_t bones, std::size_t floats,
                                          std::uint32_t endian = 0) {
  std::vector<std::byte> names;
  const auto name_at = add_class_name(names, signature_of(kClass), kClass);
  std::vector<std::byte> data(fo4::hkx::find_layout(kClass)->size, std::byte{0});
  std::vector<std::uint32_t> local;
  while (data.size() % 16 != 0) data.push_back(std::byte{0});
  const std::size_t blob_at = data.size();
  for (std::uint8_t value : blob) data.push_back(static_cast<std::byte>(value));
  if (!blob.empty()) link(local, member_at(kClass, "data"), blob_at);
  set_count(data, member_at(kClass, "data"), blob.size());
  set_int_member(data, kClass, "endian", endian);
  set_int_member(data, "hkaAnimation", "type", 1);
  set_float_member(data, "hkaAnimation", "duration", 2.0f);
  set_int_member(data, "hkaAnimation", "numberOfTransformTracks", static_cast<std::uint32_t>(bones));
  set_int_member(data, "hkaAnimation", "numberOfFloatTracks", static_cast<std::uint32_t>(floats));
  return build_packfile({
      TestSection{"__classnames__", names, {}, {}, {}},
      TestSection{"__types__", {}, {}, {}, {}},
      TestSection{"__data__", std::move(data), std::move(local), {}, {0, 0, name_at}},
  });
}

HkxStatus decode(const std::vector<std::byte>& bytes, HkxAnimation& animation) {
  HkxPackfile packfile;
  EXPECT_EQ(read_packfile(bytes, packfile), HkxStatus::Ok);
  return read_animation(packfile, animation);
}

std::array<float, 4> z_rotation(std::size_t frame) {
  const float half = static_cast<float>(frame + 1) * 0.15f;
  return {0.0f, 0.0f, std::sin(half), std::cos(half)};
}

Spec rich_spec() {
  Spec spec;
  spec.bones = 2;
  spec.floats = 2;
  spec.frames = 3;
  spec.duration = 2.0f;
  spec.static_a = {{0, 1.0f}, {1, 2.0f}, {2, 3.0f}};
  spec.static_b = {{8, 1.5f}, {9, 1.0f}, {10, 1.0f}};
  spec.static_rotations = {{4, encode_quaternion({0.0f, 0.0f, 0.0f, 1.0f})}};
  spec.static_floats = {{0, 7.5f}};
  for (std::size_t i = 0; i < 6; ++i) {
    Dynamic scalar{i < 3 ? 12 + i : 17 + i, 0.5f, -10.0f + static_cast<float>(i), {}};
    for (std::size_t frame = 0; frame < 3; ++frame) scalar.frames.push_back(static_cast<std::uint16_t>(frame * 10 + i));
    (i < 3 ? spec.dynamic_a : spec.dynamic_b).push_back(scalar);
  }
  DynamicRotation rotation{16, {}};
  for (std::size_t frame = 0; frame < 3; ++frame) rotation.frames.push_back(encode_quaternion(z_rotation(frame)));
  spec.dynamic_rotations.push_back(rotation);
  spec.dynamic_floats = {{1, 0.25f, 1.0f, {100, 101, 102}}};
  return spec;
}

}  // namespace

TEST(HkxAnimationQuantized, DecodesStaticAndDynamicScalarsRotationsAndFloats) {
  // Constraint: detects a static/dynamic mix-up, a swapped scale and offset, or a scatter that misses a bone slot.
  const Spec spec = rich_spec();
  HkxAnimation animation;
  ASSERT_EQ(decode(quantized_packfile(build_blob(spec), 2, 2), animation), HkxStatus::Ok);
  EXPECT_EQ(animation.kind, HkxAnimationKind::Quantized);
  EXPECT_EQ(animation.class_name, kClass);
  EXPECT_EQ(animation.frame_count, 3u);
  EXPECT_FLOAT_EQ(animation.duration, 2.0f);
  EXPECT_FLOAT_EQ(animation.frame_duration, 1.0f);
  EXPECT_EQ(animation.blocks.count, 1u);
  EXPECT_EQ(animation.blocks.max_frames_per_block, 3u);
  EXPECT_EQ(animation.float_track_count, 2);
  ASSERT_EQ(animation.tracks.size(), 2u);
  ASSERT_EQ(animation.float_tracks.size(), 6u);

  for (std::size_t frame = 0; frame < 3; ++frame) {
    const auto& still = animation.tracks[0];
    EXPECT_TRUE(still.rotation_animated);
    EXPECT_EQ(still.translations[frame], (std::array<float, 3>{1.0f, 2.0f, 3.0f}));
    EXPECT_EQ(still.scales[frame], (std::array<float, 3>{1.5f, 1.0f, 1.0f}));
    EXPECT_NEAR(still.rotations[frame][3], 1.0f, 1e-4f);
    EXPECT_NEAR(still.rotations[frame][0], 0.0f, 1e-4f);

    const auto& moving = animation.tracks[1];
    for (std::size_t i = 0; i < 3; ++i) {
      EXPECT_FLOAT_EQ(moving.translations[frame][i],
                      static_cast<float>(frame * 10 + i) * 0.5f + (-10.0f + static_cast<float>(i)));
      EXPECT_FLOAT_EQ(moving.scales[frame][i],
                      static_cast<float>(frame * 10 + 3 + i) * 0.5f + (-10.0f + static_cast<float>(3 + i)));
    }
    const auto expected = z_rotation(frame);
    for (std::size_t axis = 0; axis < 4; ++axis) EXPECT_NEAR(moving.rotations[frame][axis], expected[axis], 3e-4f);

    EXPECT_FLOAT_EQ(animation.float_tracks[frame * 2], 7.5f);
    EXPECT_FLOAT_EQ(animation.float_tracks[frame * 2 + 1], static_cast<float>(100 + frame) * 0.25f + 1.0f);
  }
}

TEST(HkxAnimationQuantized, RotationsKeepTheOmittedComponentAndItsSign) {
  // Constraint: detects an omitted-component index decoded from the wrong word bits or a dropped sign bit.
  Spec spec;
  spec.bones = 8;
  std::vector<std::array<float, 4>> expected;
  for (std::size_t bone = 0; bone < 8; ++bone) {
    const std::size_t axis = bone / 2;
    const float sign = (bone % 2 == 0) ? 1.0f : -1.0f;
    std::array<float, 4> q{0.3f, -0.2f, 0.1f, 0.25f};
    q[axis] = 0.9f * sign;
    float length = 0.0f;
    for (float value : q) length += value * value;
    length = std::sqrt(length);
    for (float& value : q) value /= length;
    expected.push_back(q);
    for (std::size_t c = 0; c < 3; ++c) spec.static_a.push_back({bone * 12 + c, 0.0f});
    for (std::size_t c = 0; c < 3; ++c) spec.static_b.push_back({bone * 12 + 8 + c, 1.0f});
    spec.static_rotations.push_back({bone * 12 + 4, encode_quaternion(q)});
  }
  HkxAnimation animation;
  ASSERT_EQ(decode(quantized_packfile(build_blob(spec), 8, 0), animation), HkxStatus::Ok);
  ASSERT_EQ(animation.tracks.size(), 8u);
  EXPECT_EQ(animation.frame_duration, 0.0f);
  for (std::size_t bone = 0; bone < 8; ++bone) {
    for (std::size_t axis = 0; axis < 4; ++axis) {
      EXPECT_NEAR(animation.tracks[bone].rotations[0][axis], expected[bone][axis], 3e-4f);
    }
  }
}

TEST(HkxAnimationQuantized, AnEmptyDataArrayDecodesToNoTracks) {
  HkxAnimation animation;
  ASSERT_EQ(decode(quantized_packfile({}, 0, 0), animation), HkxStatus::Ok);
  EXPECT_EQ(animation.kind, HkxAnimationKind::Quantized);
  EXPECT_TRUE(animation.tracks.empty());
}

TEST(HkxAnimationQuantized, AnEmptyDataArrayThatDeclaresTracksIsBadSection) {
  HkxAnimation animation;
  EXPECT_EQ(decode(quantized_packfile({}, 2, 0), animation), HkxStatus::BadSection);
  EXPECT_EQ(decode(quantized_packfile({}, 0, 2), animation), HkxStatus::BadSection);
}

TEST(HkxAnimationQuantized, ANonZeroEndianMemberIsUnsupported) {
  HkxAnimation animation;
  EXPECT_EQ(decode(quantized_packfile(build_blob(rich_spec()), 2, 2, 1), animation), HkxStatus::UnsupportedLayout);
  EXPECT_TRUE(animation.tracks.empty());
}

TEST(HkxAnimationQuantized, ATrackCountThatDisagreesWithTheBlobIsBadSection) {
  HkxAnimation animation;
  EXPECT_EQ(decode(quantized_packfile(build_blob(rich_spec()), 3, 2), animation), HkxStatus::BadSection);
  EXPECT_EQ(decode(quantized_packfile(build_blob(rich_spec()), 2, 1), animation), HkxStatus::BadSection);
}

TEST(HkxAnimationQuantized, ClipsThatLeaveComponentsUnspecifiedAreUnsupported) {
  Spec missing_component = rich_spec();
  missing_component.static_a.pop_back();
  HkxAnimation animation;
  EXPECT_EQ(decode(quantized_packfile(build_blob(missing_component), 2, 2), animation), HkxStatus::UnsupportedLayout);

  Spec missing_float = rich_spec();
  missing_float.floats = 3;
  EXPECT_EQ(decode(quantized_packfile(build_blob(missing_float), 2, 3), animation), HkxStatus::UnsupportedLayout);
}

TEST(HkxAnimationQuantized, AShortHeaderIsTruncated) {
  Bytes blob = build_blob(rich_spec());
  blob.resize(kHeaderBytes - 1);
  HkxAnimation animation;
  EXPECT_EQ(decode(quantized_packfile(blob, 2, 2), animation), HkxStatus::Truncated);
}

TEST(HkxAnimationQuantized, DamagedHeadersAreBadSection) {
  struct Damage {
    const char* name;
    void (*apply)(Bytes&);
  };
  const Damage damages[] = {
      {"zero frames", [](Bytes& blob) { set_word(blob, 3, 0); }},
      {"stride below the used bytes", [](Bytes& blob) { set_word(blob, 14, 0); }},
      {"records past the blob", [](Bytes& blob) { set_word(blob, 0, 0xfff0); }},
      {"overlapping index lists", [](Bytes& blob) { set_word(blob, 16, static_cast<std::uint16_t>(word(blob, 15))); }},
      {"zero duration with several frames",
       [](Bytes& blob) {
         const float zero = 0.0f;
         std::memcpy(blob.data() + 8, &zero, sizeof zero);
       }},
      {"non-finite duration",
       [](Bytes& blob) {
         const float bad = std::numeric_limits<float>::quiet_NaN();
         std::memcpy(blob.data() + 8, &bad, sizeof bad);
       }},
      {"non-finite static scalar",
       [](Bytes& blob) {
         const float bad = std::numeric_limits<float>::infinity();
         std::memcpy(blob.data() + word(blob, 17), &bad, sizeof bad);
       }},
      {"duplicate scatter slot",
       [](Bytes& blob) {
         const std::size_t at = word(blob, 15);
         blob[at + 2] = blob[at];
         blob[at + 3] = blob[at + 1];
       }},
      {"scatter slot past the bone slots",
       [](Bytes& blob) {
         const std::size_t at = word(blob, 15);
         blob[at] = 0xff;
         blob[at + 1] = 0xff;
       }},
      {"rotation off component four",
       [](Bytes& blob) {
         const std::size_t at = word(blob, 15) + 2 * 6;
         blob[at] = 2;
         blob[at + 1] = 0;
       }},
      {"quaternion beyond unit length",
       [](Bytes& blob) {
         const std::size_t at = word(blob, 17) + 4 * 6;
         for (std::size_t i = 0; i < 3; ++i) {
           blob[at + 2 * i] = 0xff;
           blob[at + 2 * i + 1] = 0x7f;
         }
       }},
  };
  for (const Damage& damage : damages) {
    SCOPED_TRACE(damage.name);
    Bytes blob = build_blob(rich_spec());
    damage.apply(blob);
    HkxAnimation animation;
    EXPECT_EQ(decode(quantized_packfile(blob, 2, 2), animation), HkxStatus::BadSection);
    EXPECT_TRUE(animation.tracks.empty());
  }
}

}  // namespace test_hkx_animation_quantized_suite
