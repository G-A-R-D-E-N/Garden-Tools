#include "fo4/audio/fuz.hpp"
#include "fo4/audio/lip_encode.hpp"
#include "fo4/audio/lip_file.hpp"

#include "fo4/c_api.h"
#include "fo4/c_api_nif.h"
#include "fo4/c_api_sound.h"
#include "fo4/core/error.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <limits>
#include <stdexcept>
#include <string>
#include <vector>

using fo4::audio::LipAnimation;
using fo4::audio::fuz_lip_block;
using fo4::audio::parse_lip;
using fo4::audio::write_lip;

namespace {

enum class Shape { A, B, C, D, E, F };

struct Spec {
  std::uint32_t flags{13};
  std::uint16_t phonemes{43};
  Shape shape{Shape::A};
  std::int32_t preroll{-8};
  std::uint32_t trailing_pad{0};
};

void put_u16(std::vector<std::byte>& out, std::uint16_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFFu));
  out.push_back(static_cast<std::byte>(value >> 8u));
}

void put_u32(std::vector<std::byte>& out, std::uint32_t value) {
  put_u16(out, static_cast<std::uint16_t>(value & 0xFFFFu));
  put_u16(out, static_cast<std::uint16_t>(value >> 16u));
}

void put_bytes(std::vector<std::byte>& out, std::initializer_list<std::uint8_t> bytes) {
  for (const auto byte : bytes) out.push_back(static_cast<std::byte>(byte));
}

std::uint32_t modifiers_for(std::uint32_t flags) { return (flags & 4u) != 0 ? 17u : 0u; }

std::vector<std::byte> encode_lip(const std::vector<float>& grid, std::uint16_t frames, const Spec& spec) {
  std::size_t leading = 0;
  while (leading < grid.size() && grid[leading] == 0.0f) ++leading;

  std::vector<std::byte> payload;
  std::size_t zero_bytes = 0;
  const auto flush = [&] {
    while (zero_bytes != 0) {
      const auto run = static_cast<std::uint16_t>(zero_bytes > 65535 ? 65535 : zero_bytes);
      payload.push_back(std::byte{0});
      put_u16(payload, run);
      zero_bytes -= run;
    }
  };
  for (std::size_t cell = leading; cell < grid.size(); ++cell) {
    std::byte raw[4];
    std::memcpy(raw, &grid[cell], 4);
    for (const auto byte : raw) {
      if (byte == std::byte{0}) {
        ++zero_bytes;
      } else {
        flush();
        payload.push_back(byte);
      }
    }
  }
  flush();
  for (std::uint32_t i = 0; i < spec.trailing_pad; ++i) payload.push_back(std::byte{0});

  std::vector<std::byte> out;
  put_u32(out, 1);
  put_u32(out, static_cast<std::uint32_t>(grid.size() * 4 + 28));
  put_u32(out, spec.flags);
  put_u16(out, frames);
  switch (spec.shape) {
    case Shape::A: put_bytes(out, {3, 0}); break;
    case Shape::B: put_bytes(out, {0, 2, 0}); break;
    case Shape::C: put_bytes(out, {0, 1, 0, 2, 0}); break;
    case Shape::D: put_bytes(out, {7, 0}); break;
    case Shape::E: put_bytes(out, {0, 6, 0}); break;
    case Shape::F: put_bytes(out, {0, 1, 0, 6, 0}); break;
  }
  if (spec.shape == Shape::A || spec.shape == Shape::B || spec.shape == Shape::C) {
    put_u32(out, static_cast<std::uint32_t>(spec.preroll));
  }
  put_u16(out, spec.phonemes);
  put_u16(out, static_cast<std::uint16_t>((leading << 2u) | 3u));
  out.insert(out.end(), payload.begin(), payload.end());
  return out;
}

std::vector<std::byte> wrap_fuz(const std::vector<std::byte>& lip, std::size_t audio_bytes = 16) {
  std::vector<std::byte> out{std::byte{'F'}, std::byte{'U'}, std::byte{'Z'}, std::byte{'E'}};
  put_u32(out, 1);
  put_u32(out, static_cast<std::uint32_t>(lip.size()));
  out.insert(out.end(), lip.begin(), lip.end());
  for (std::size_t i = 0; i < audio_bytes; ++i) out.push_back(static_cast<std::byte>(0x40 + i));
  return out;
}

std::vector<float> sample_grid(std::uint16_t frames, std::uint16_t phonemes, std::uint32_t modifiers) {
  const std::size_t slots = phonemes + modifiers;
  std::vector<float> grid(static_cast<std::size_t>(frames) * slots, 0.0f);
  grid[1 * slots + 2] = 0.5f;
  grid[2 * slots + 2] = 0.75f;
  grid[2 * slots + slots - 1] = -0.25f;
  grid[3 * slots + 0] = 1.0f;
  return grid;
}

std::vector<float> sample_grid_for(std::uint16_t frames, const Spec& spec) {
  return sample_grid(frames, spec.phonemes, modifiers_for(spec.flags));
}

std::string take_path(uint8_t* path, size_t size) {
  std::string text(reinterpret_cast<const char*>(path), size);
  radicle_free_bytes(path);
  return text;
}

std::vector<std::byte> encode_tom3(std::uint32_t frames, std::uint32_t slots, const std::vector<float>& grid) {
  std::vector<std::byte> out{std::byte{'T'}, std::byte{'O'}, std::byte{'M'}, std::byte{'3'}};
  put_u32(out, static_cast<std::uint32_t>(13 + grid.size() * sizeof(float)));
  put_u32(out, 12);
  put_u32(out, frames);
  put_u32(out, 0);
  put_u32(out, slots);
  const auto* raw = reinterpret_cast<const std::byte*>(grid.data());
  out.insert(out.end(), raw, raw + grid.size() * sizeof(float));
  return out;
}

std::vector<float> tom3_grid(std::uint32_t frames, std::uint32_t slots) {
  std::vector<float> grid(static_cast<std::size_t>(frames) * slots, 0.0f);
  for (std::uint32_t frame = 0; frame < frames; ++frame) {
    for (std::uint32_t slot = 0; slot < slots; ++slot) {
      grid[static_cast<std::size_t>(frame) * slots + slot] = slot < 49 ? (frame * 49 + slot) / 1000.0f : 30.0f;
    }
  }
  return grid;
}

template <typename Fn>
void expect_parse_error(Fn&& fn, const std::string& fragment) {
  try {
    fn();
    ADD_FAILURE() << "expected a parse_error containing: " << fragment;
  } catch (const fo4::parse_error& error) {
    EXPECT_NE(std::string(error.what()).find(fragment), std::string::npos) << error.what();
  }
}

}  // namespace

TEST(LipFile, DecodesTheCompressedGridWithModifiers) {
  const Spec spec;
  const auto grid = sample_grid_for(5, spec);
  const auto lip = parse_lip(encode_lip(grid, 5, spec));
  EXPECT_EQ(lip.frame_count, 5u);
  EXPECT_EQ(lip.preroll_frames, -8);
  EXPECT_EQ(lip.phoneme_count, 43u);
  EXPECT_EQ(lip.modifier_count, 17u);
  EXPECT_EQ(lip.slot_count(), 60u);
  EXPECT_EQ(lip.flags, 13u);
  EXPECT_EQ(lip.clamped_cells, 0u);
  ASSERT_EQ(lip.weights.size(), grid.size());
  EXPECT_EQ(lip.weights, grid);
  EXPECT_FLOAT_EQ(lip.weight(2, 2), 0.75f);
  EXPECT_FLOAT_EQ(lip.weight(2, 59), -0.25f);
}

TEST(LipFile, DecodesTheGridWithoutModifiersWhenTheGestureFlagIsClear) {
  Spec spec;
  spec.flags = 9;
  spec.phonemes = 16;
  const auto grid = sample_grid_for(5, spec);
  const auto lip = parse_lip(encode_lip(grid, 5, spec));
  EXPECT_EQ(lip.modifier_count, 0u);
  EXPECT_EQ(lip.slot_count(), 16u);
  EXPECT_EQ(lip.flags, 9u);
  EXPECT_EQ(lip.weights, grid);
  EXPECT_FLOAT_EQ(lip.weight(2, 15), -0.25f);
}

TEST(LipFile, DecodesEveryHeaderShape) {
  for (const auto shape : {Shape::A, Shape::B, Shape::C, Shape::D, Shape::E, Shape::F}) {
    Spec spec;
    spec.shape = shape;
    const auto grid = sample_grid_for(5, spec);
    const auto lip = parse_lip(encode_lip(grid, 5, spec));
    const bool prerolled = shape == Shape::A || shape == Shape::B || shape == Shape::C;
    EXPECT_EQ(lip.preroll_frames, prerolled ? -8 : 0) << static_cast<int>(shape);
    EXPECT_EQ(lip.phoneme_count, 43u) << static_cast<int>(shape);
    EXPECT_EQ(lip.weights, grid) << static_cast<int>(shape);
  }
}

TEST(LipFile, DecodesAHandWrittenGoldenBlock) {
  std::vector<std::byte> golden;
  put_bytes(golden, {0x01, 0x00, 0x00, 0x00, 0x34, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00, 0x02, 0x00, 0x03, 0x00, 0xF8,
                     0xFF, 0xFF, 0xFF, 0x03, 0x00, 0x07, 0x00, 0x00, 0x03, 0x00, 0x3F, 0x00, 0x06, 0x00, 0x80, 0x3F, 0x00,
                     0x08, 0x00});
  const auto lip = parse_lip(golden);
  EXPECT_EQ(lip.frame_count, 2u);
  EXPECT_EQ(lip.preroll_frames, -8);
  EXPECT_EQ(lip.phoneme_count, 3u);
  EXPECT_EQ(lip.modifier_count, 0u);
  EXPECT_EQ(lip.weights, (std::vector<float>{0.0f, 0.5f, 0.0f, 1.0f, 0.0f, 0.0f}));
}

TEST(LipFile, ReadsTheBlockEmbeddedInAFuzContainer) {
  const Spec spec;
  const auto grid = sample_grid_for(5, spec);
  const auto raw = encode_lip(grid, 5, spec);
  const auto fuz = wrap_fuz(raw);
  const auto block = fuz_lip_block(fuz);
  EXPECT_EQ(block.size(), raw.size());
  EXPECT_EQ(static_cast<std::size_t>(block.data() - fuz.data()), 12u);
  EXPECT_EQ(parse_lip(fuz).weights, grid);
}

TEST(LipFile, DecodesAStartTokenThatIsNotAWholeNumberOfCells) {
  std::vector<std::byte> block;
  put_bytes(block, {0x01, 0x00, 0x00, 0x00, 0x34, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x00, 0x02, 0x00, 0x03, 0x00, 0xF8,
                    0xFF, 0xFF, 0xFF, 0x03, 0x00, 0x06, 0x00, 0x3F, 0x00, 0x14, 0x00});
  const auto lip = parse_lip(block);
  EXPECT_EQ(lip.weights, (std::vector<float>{0.5f, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f}));
  block[22] = std::byte{0};
  expect_parse_error([&] { parse_lip(block); }, "start token is out of range");
}

TEST(LipFile, RefusesPayloadsThatMissTheGridByEvenOneByte) {
  const Spec spec;
  const auto grid = sample_grid_for(5, spec);
  const auto exact = encode_lip(grid, 5, spec);
  EXPECT_EQ(parse_lip(exact).weights, grid);
  Spec padded = spec;
  padded.trailing_pad = 2;
  expect_parse_error([&] { parse_lip(encode_lip(grid, 5, padded)); }, "ends inside a zero run");
  expect_parse_error([&] { parse_lip(encode_lip(grid, 2, spec)); }, "longer than its declared frame grid");
  auto more_frames = exact;
  more_frames[12] = std::byte{6};
  expect_parse_error([&] { parse_lip(more_frames); }, "shorter than its declared frame grid");
  auto shortened = exact;
  shortened.resize(shortened.size() - 3);
  expect_parse_error([&] { parse_lip(shortened); }, "shorter than its declared frame grid");
  auto one_cell_more = exact;
  one_cell_more[12] = std::byte{4};
  expect_parse_error([&] { parse_lip(one_cell_more); }, "longer than its declared frame grid");
}

TEST(LipFile, RefusesAnAbsurdGridBeforeAllocatingIt) {
  std::vector<std::byte> header;
  put_u32(header, 1);
  put_u32(header, 0);
  put_u32(header, 13);
  put_u16(header, 65535);
  put_bytes(header, {3, 0, 0, 0, 0, 0});
  put_u16(header, 128);
  put_u16(header, 3);
  ASSERT_EQ(header.size(), 24u);
  expect_parse_error([&] { parse_lip(header); }, "shorter than its declared frame grid");
}

TEST(LipFile, RefusesUnsupportedFlagsAndVersions) {
  const Spec spec;
  const auto grid = sample_grid_for(5, spec);
  const auto valid = encode_lip(grid, 5, spec);
  const auto with_flags = [&](std::uint32_t flags) {
    auto block = valid;
    block[8] = static_cast<std::byte>(flags);
    return block;
  };
  expect_parse_error([&] { parse_lip(with_flags(12)); }, "uncompressed lip files with modifiers are not supported");
  expect_parse_error([&] { parse_lip(with_flags(15)); }, "big-endian");
  expect_parse_error([&] { parse_lip(with_flags(29)); }, "unknown bits");
  auto tom3 = valid;
  tom3[0] = std::byte{'T'};
  tom3[1] = std::byte{'O'};
  tom3[2] = std::byte{'M'};
  tom3[3] = std::byte{'3'};
  expect_parse_error([&] { parse_lip(tom3); }, "TOM3");
  auto version_two = valid;
  version_two[0] = std::byte{2};
  expect_parse_error([&] { parse_lip(version_two); }, "version is not 1");
}

TEST(LipFile, DecodesTom3FaceMorphColumnsAndDropsExtraColumns) {
  for (const std::uint32_t slots : {49u, 53u, 54u, 58u}) {
    const auto block = encode_tom3(3, slots, tom3_grid(3, slots));
    ASSERT_TRUE(fo4::audio::is_face_lip(block));
    EXPECT_FALSE(fo4::audio::is_face_lip(encode_lip(sample_grid_for(5, Spec{}), 5, Spec{})));
    for (const auto& bytes : {block, wrap_fuz(block)}) {
      const auto lip = fo4::audio::parse_face_lip(bytes);
      EXPECT_EQ(lip.frame_count, 3u);
      EXPECT_EQ(lip.file_slot_count, slots);
      EXPECT_EQ(lip.clamped_cells, 0u);
      ASSERT_EQ(lip.weights.size(), 3u * fo4::audio::k_lip_face_morph_count);
      EXPECT_FLOAT_EQ(lip.weight(0, 0), 0.0f);
      EXPECT_FLOAT_EQ(lip.weight(1, 2), 51 / 1000.0f);
      EXPECT_FLOAT_EQ(lip.weight(2, 48), 146 / 1000.0f);
    }
  }
}

TEST(LipFile, ClampsTom3WeightsIntoZeroToOne) {
  auto grid = tom3_grid(2, 49);
  grid[3] = 1.5f;
  grid[50] = -0.25f;
  grid[51] = std::numeric_limits<float>::quiet_NaN();
  const auto lip = fo4::audio::parse_face_lip(encode_tom3(2, 49, grid));
  EXPECT_EQ(lip.clamped_cells, 3u);
  EXPECT_FLOAT_EQ(lip.weight(0, 3), 1.0f);
  EXPECT_FLOAT_EQ(lip.weight(1, 1), 0.0f);
  EXPECT_FLOAT_EQ(lip.weight(1, 2), 0.0f);
}

TEST(LipFile, RefusesMalformedTom3Blocks) {
  const auto good = encode_tom3(2, 54, tom3_grid(2, 54));
  expect_parse_error([&] { fo4::audio::parse_face_lip(std::vector<std::byte>(good.begin(), good.begin() + 20)); },
                     "ends inside its header");
  auto short_grid = good;
  short_grid.resize(short_grid.size() - 4);
  expect_parse_error([&] { fo4::audio::parse_face_lip(short_grid); }, "does not match the block size");
  expect_parse_error([&] { fo4::audio::parse_face_lip(encode_tom3(2, 48, tom3_grid(2, 48))); },
                     "slot count is out of range");
  expect_parse_error([&] { fo4::audio::parse_face_lip(encode_tom3(0, 54, {})); }, "has no frames");
  auto odd_header = good;
  odd_header[8] = std::byte{13};
  expect_parse_error([&] { fo4::audio::parse_face_lip(odd_header); }, "header fields are not recognised");
  expect_parse_error([&] { fo4::audio::parse_face_lip(encode_lip(sample_grid_for(5, Spec{}), 5, Spec{})); },
                     "not TOM3");
  expect_parse_error([&] { parse_lip(good); }, "TOM3 lip files are not supported");
}

TEST(LipFile, RefusesAnUnrecognisedHeaderVariantWithoutBlamingTheLength) {
  const Spec spec;
  auto block = encode_lip(sample_grid_for(5, spec), 5, spec);
  ASSERT_GE(block.size(), 24u);
  block.resize(24);
  block[14] = std::byte{9};
  expect_parse_error([&] { parse_lip(block); }, "header variant is not recognised");
  block[14] = std::byte{0};
  block[15] = std::byte{5};
  expect_parse_error([&] { parse_lip(block); }, "header variant is not recognised");
}

TEST(LipFile, RefusesEveryTruncatedHeader) {
  const Spec spec;
  const auto block = encode_lip(sample_grid_for(5, spec), 5, spec);
  for (std::size_t size = 0; size < 24; ++size) {
    const std::vector<std::byte> prefix(block.begin(), block.begin() + static_cast<std::ptrdiff_t>(size));
    EXPECT_THROW(parse_lip(prefix), fo4::parse_error) << size;
  }
}

TEST(LipFile, RefusesMalformedBlocks) {
  const Spec spec;
  const auto grid = sample_grid_for(5, spec);
  expect_parse_error([&] { parse_lip(encode_lip(grid, 0, spec)); }, "no frames");
  Spec no_phonemes = spec;
  no_phonemes.phonemes = 0;
  expect_parse_error([&] { parse_lip(encode_lip(grid, 5, no_phonemes)); }, "phoneme count is out of range");
  EXPECT_THROW(fuz_lip_block(std::vector<std::byte>(16)), fo4::parse_error);
}

static std::vector<std::byte> plain_lip(std::uint32_t frames, std::int32_t preroll, std::uint32_t slots,
                                 const std::vector<float>& grid, std::size_t trailing) {
  std::vector<std::byte> out;
  put_u32(out, 1);
  put_u32(out, 0);
  put_u32(out, 8);
  put_u32(out, frames);
  put_u32(out, static_cast<std::uint32_t>(preroll));
  put_u32(out, slots);
  for (const float weight : grid) {
    std::uint32_t bits = 0;
    std::memcpy(&bits, &weight, sizeof(bits));
    put_u32(out, bits);
  }
  out.insert(out.end(), trailing, std::byte{0});
  const auto size = static_cast<std::uint32_t>(out.size() - 12);
  for (std::size_t i = 0; i < 4; ++i) out[4 + i] = static_cast<std::byte>((size >> (8u * i)) & 0xFFu);
  return out;
}

TEST(LipFile, DecodesAnUncompressedSingleTrackBlockLikeTheShippedRobotLines) {
  const std::vector<float> grid{0.0f, 0.25f, 1.0f, 0.5f, 1.5f};
  const auto lip = parse_lip(wrap_fuz(plain_lip(5, -8, 1, grid, 1)));
  EXPECT_EQ(lip.flags, 8u);
  EXPECT_EQ(lip.frame_count, 5u);
  EXPECT_EQ(lip.preroll_frames, -8);
  EXPECT_EQ(lip.phoneme_count, 1u);
  EXPECT_EQ(lip.modifier_count, 0u);
  EXPECT_EQ(lip.weights, (std::vector<float>{0.0f, 0.25f, 1.0f, 0.5f, 1.0f}));
  EXPECT_EQ(lip.clamped_cells, 1u);
  EXPECT_FLOAT_EQ(lip.weight(2, 0), 1.0f);
  EXPECT_THROW(write_lip(lip), std::invalid_argument);
}

TEST(LipFile, RefusesUncompressedBlocksWhoseGridMissesTheBlockSize) {
  const std::vector<float> grid{0.5f, 0.5f, 0.5f};
  expect_parse_error([&] { parse_lip(plain_lip(3, -8, 1, grid, 0)); }, "uncompressed lip grid does not match the block size");
  expect_parse_error([&] { parse_lip(plain_lip(3, -8, 1, grid, 2)); }, "uncompressed lip grid does not match the block size");
  expect_parse_error([&] { parse_lip(plain_lip(4, -8, 1, grid, 1)); }, "uncompressed lip grid does not match the block size");
  expect_parse_error([&] { parse_lip(plain_lip(0, -8, 1, {}, 1)); }, "lip has no frames");
  expect_parse_error([&] { parse_lip(plain_lip(3, -8, 0, {}, 0)); }, "phoneme count is out of range");
  auto header_only = plain_lip(3, -8, 1, grid, 1);
  header_only.resize(20);
  expect_parse_error([&] { parse_lip(header_only); }, "ends inside its header");
}

TEST(LipFile, ReportsAnEmptyLipBlockInsideAFuzContainer) {
  const auto fuz = wrap_fuz({});
  EXPECT_EQ(fuz_lip_block(fuz).size(), 0u);
  expect_parse_error([&] { parse_lip(fuz); }, "lip block is empty");
}

TEST(LipFile, ClampsWeightsToTheSignedUnitRangeAndCountsThem) {
  Spec spec;
  spec.phonemes = 3;
  std::vector<float> grid(4 * 20, 0.0f);
  grid[3] = 4.0f;
  grid[7] = -9.0f;
  grid[9] = 0.5f;
  const auto lip = parse_lip(encode_lip(grid, 4, spec));
  EXPECT_FLOAT_EQ(lip.weights[3], 1.0f);
  EXPECT_FLOAT_EQ(lip.weights[7], -1.0f);
  EXPECT_FLOAT_EQ(lip.weights[9], 0.5f);
  EXPECT_EQ(lip.clamped_cells, 2u);
  EXPECT_FLOAT_EQ(lip.max_clamped_magnitude, 9.0f);
}

TEST(LipWriter, ReproducesTheHandBuiltEncodingForEveryHeaderShapeAndFlagSet) {
  for (const auto shape : {Shape::A, Shape::B, Shape::C, Shape::D, Shape::E, Shape::F}) {
    for (const std::uint32_t flags : {13u, 9u}) {
      Spec spec;
      spec.shape = shape;
      spec.flags = flags;
      spec.phonemes = flags == 13 ? 43 : 16;
      const auto raw = encode_lip(sample_grid_for(5, spec), 5, spec);
      const auto lip = parse_lip(raw);
      EXPECT_EQ(lip.header_shape, static_cast<std::uint32_t>(shape)) << static_cast<int>(shape);
      EXPECT_EQ(write_lip(lip), raw) << static_cast<int>(shape) << " flags " << flags;
    }
  }
}

TEST(LipWriter, ParseOfWriteReturnsTheSameAnimation) {
  LipAnimation lip;
  lip.frame_count = 4;
  lip.preroll_frames = -12;
  lip.phoneme_count = 43;
  lip.modifier_count = 17;
  lip.flags = 13;
  lip.header_shape = 1;
  lip.weights.assign(4 * 60, 0.0f);
  lip.weights[0 * 60 + 40] = 1.0f;
  lip.weights[1 * 60 + 5] = 0.37f;
  lip.weights[2 * 60 + 5] = -0.5f;
  lip.weights[2 * 60 + 59] = 0.001f;
  lip.weights[3 * 60 + 40] = 1.0f;
  EXPECT_EQ(parse_lip(write_lip(lip)), lip);
}

TEST(LipWriter, WritesAnAllSilentGridAsOnlyTheStartToken) {
  LipAnimation lip;
  lip.frame_count = 3;
  lip.phoneme_count = 16;
  lip.flags = 9;
  lip.weights.assign(3 * 16, 0.0f);
  const auto block = write_lip(lip);
  EXPECT_EQ(block.size(), 24u);
  EXPECT_EQ(parse_lip(block), lip);
}

TEST(LipWriter, KeepsTheStartTokenInRangeWhenTheOpeningSilenceIsLong) {
  LipAnimation lip;
  lip.frame_count = 300;
  lip.phoneme_count = 43;
  lip.modifier_count = 17;
  lip.flags = 13;
  lip.weights.assign(300u * 60u, 0.0f);
  lip.weights[17000] = 0.5f;
  lip.weights.back() = 0.25f;
  const auto block = write_lip(lip);
  EXPECT_EQ(static_cast<std::uint8_t>(block[22]) | (static_cast<std::uint8_t>(block[23]) << 8), 65535);
  EXPECT_EQ(parse_lip(block), lip);
}

TEST(LipWriter, SplitsZeroRunsLongerThanTheRunFieldCanHold) {
  Spec spec;
  spec.flags = 9;
  spec.phonemes = 16;
  std::vector<float> grid(2200u * 16u, 0.0f);
  grid.front() = 1.0f;
  grid.back() = 1.0f;
  const auto raw = encode_lip(grid, 2200, spec);
  const auto lip = parse_lip(raw);
  EXPECT_EQ(lip.weights, grid);
  EXPECT_EQ(write_lip(lip), raw);
}

TEST(LipWriter, KeepsNegativeZeroAndTinyWeightsBitForBit) {
  LipAnimation lip;
  lip.frame_count = 2;
  lip.phoneme_count = 3;
  lip.flags = 9;
  lip.weights = {-0.0f, 1e-30f, 0.0f, 0.5f, 0.0f, -1.0f};
  const auto again = parse_lip(write_lip(lip));
  ASSERT_EQ(again.weights.size(), lip.weights.size());
  EXPECT_EQ(std::memcmp(again.weights.data(), lip.weights.data(), lip.weights.size() * sizeof(float)), 0);
}

TEST(LipWriter, RefusesAnimationsTheParserCouldNotReturn) {
  LipAnimation good;
  good.frame_count = 2;
  good.phoneme_count = 3;
  good.flags = 9;
  good.weights.assign(6, 0.25f);
  ASSERT_NO_THROW(write_lip(good));

  const auto refused = [&](auto&& change) {
    auto lip = good;
    change(lip);
    EXPECT_THROW(write_lip(lip), std::invalid_argument);
  };
  refused([](LipAnimation& lip) { lip.weights.pop_back(); });
  refused([](LipAnimation& lip) { lip.weights[2] = 1.5f; });
  refused([](LipAnimation& lip) { lip.weights[2] = -1.5f; });
  refused([](LipAnimation& lip) { lip.weights[2] = std::numeric_limits<float>::quiet_NaN(); });
  refused([](LipAnimation& lip) { lip.weights[2] = std::numeric_limits<float>::infinity(); });
  refused([](LipAnimation& lip) { lip.frame_count = 0; lip.weights.clear(); });
  refused([](LipAnimation& lip) { lip.phoneme_count = 0; lip.weights.clear(); });
  refused([](LipAnimation& lip) { lip.phoneme_count = 129; lip.weights.assign(2 * 129, 0.0f); });
  refused([](LipAnimation& lip) { lip.flags = 8; });
  refused([](LipAnimation& lip) { lip.flags = 11; });
  refused([](LipAnimation& lip) { lip.flags = 25; });
  refused([](LipAnimation& lip) { lip.flags = 13; });
  refused([](LipAnimation& lip) { lip.modifier_count = 17; });
  refused([](LipAnimation& lip) { lip.header_shape = 6; });
  refused([](LipAnimation& lip) { lip.header_shape = 3; lip.preroll_frames = -4; });
  refused([](LipAnimation& lip) { lip.frame_count = 65536; });
}

TEST(LipFileCApi, FormatsTheVoicePath) {
  uint8_t* path = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_audio_format_voice_path("Fallout4.esm", "MaleEvenToned", 0x1649A2u, 1, nullptr, nullptr, nullptr, &path,
                                            &size),
            RADICLE_STATUS_OK);
  EXPECT_EQ(take_path(path, size), "Sound\\Voice\\Fallout4.esm\\MaleEvenToned\\001649A2_1.fuz");

  ASSERT_EQ(radicle_audio_format_voice_path("DLCCoast.esm", "DLC03MaleDiMA", 0x2DFDDu, 2, "English", "", "hkx", &path,
                                            &size),
            RADICLE_STATUS_OK);
  EXPECT_EQ(take_path(path, size), "Sound\\Voice\\DLCCoast.esm\\DLC03MaleDiMA\\English\\0002DFDD_2.hkx");
}

TEST(LipFileCApi, RefusesBadVoicePathArguments) {
  uint8_t* path = reinterpret_cast<uint8_t*>(1);
  size_t size = 7;
  EXPECT_EQ(radicle_audio_format_voice_path("Fallout4.esm", "A\\B", 1, 1, nullptr, nullptr, nullptr, &path, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(path, nullptr);
  EXPECT_EQ(size, 0u);
  EXPECT_EQ(radicle_audio_format_voice_path("Fallout4.esm", "Voice", 1, 0, nullptr, nullptr, nullptr, &path, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_audio_format_voice_path("Fallout4.esm", "Voice", 1, 1, nullptr, nullptr, "wav", &path, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_audio_format_voice_path(nullptr, "Voice", 1, 1, nullptr, nullptr, nullptr, &path, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(LipFileCApi, DecodesLipFromAFuzContainer) {
  for (const auto& spec : {Spec{}, Spec{9, 16, Shape::B, -3, 0}}) {
    const auto grid = sample_grid_for(5, spec);
    const auto raw = encode_lip(grid, 5, spec);
    const auto fuz = wrap_fuz(raw);
    const auto* bytes = reinterpret_cast<const uint8_t*>(fuz.data());

    uint32_t frames = 0;
    int32_t preroll = 0;
    uint32_t phonemes = 0;
    uint32_t modifiers = 0;
    float* weights = nullptr;
    size_t count = 0;
    ASSERT_EQ(radicle_audio_decode_lip(bytes, fuz.size(), &frames, &preroll, &phonemes, &modifiers, &weights, &count),
              RADICLE_STATUS_OK);
    EXPECT_EQ(frames, 5u);
    EXPECT_EQ(preroll, spec.preroll);
    EXPECT_EQ(phonemes, spec.phonemes);
    EXPECT_EQ(modifiers, modifiers_for(spec.flags));
    ASSERT_EQ(count, grid.size());
    EXPECT_EQ(std::vector<float>(weights, weights + count), grid);
    radicle_free_floats(weights);
  }

  uint32_t frames = 0;
  int32_t preroll = 0;
  uint32_t phonemes = 0;
  uint32_t modifiers = 0;
  float* weights = nullptr;
  size_t count = 0;
  const std::vector<std::byte> junk(32, std::byte{0x11});
  EXPECT_EQ(radicle_audio_decode_lip(reinterpret_cast<const uint8_t*>(junk.data()), junk.size(), &frames, &preroll,
                                     &phonemes, &modifiers, &weights, &count),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(weights, nullptr);
  EXPECT_EQ(radicle_audio_decode_lip(nullptr, 0, &frames, &preroll, &phonemes, &modifiers, &weights, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(LipFileCApi, DecodesTom3FaceMorphsAndAnswersZeroForOtherBlocks) {
  const auto fuz = wrap_fuz(encode_tom3(2, 54, tom3_grid(2, 54)));
  uint32_t frames = 0;
  uint32_t morphs = 0;
  float* weights = nullptr;
  size_t count = 0;
  ASSERT_EQ(radicle_audio_decode_face_lip(reinterpret_cast<const uint8_t*>(fuz.data()), fuz.size(), &frames, &morphs,
                                          &weights, &count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(frames, 2u);
  EXPECT_EQ(morphs, 49u);
  ASSERT_EQ(count, 98u);
  EXPECT_FLOAT_EQ(weights[49 + 2], 51 / 1000.0f);
  radicle_free_floats(weights);

  const auto v1 = encode_lip(sample_grid_for(5, Spec{}), 5, Spec{});
  weights = nullptr;
  ASSERT_EQ(radicle_audio_decode_face_lip(reinterpret_cast<const uint8_t*>(v1.data()), v1.size(), &frames, &morphs,
                                          &weights, &count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(frames, 0u);
  EXPECT_EQ(morphs, 0u);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(weights, nullptr);

  auto broken = encode_tom3(2, 54, tom3_grid(2, 54));
  broken.resize(broken.size() - 4);
  EXPECT_EQ(radicle_audio_decode_face_lip(reinterpret_cast<const uint8_t*>(broken.data()), broken.size(), &frames,
                                          &morphs, &weights, &count),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(weights, nullptr);
  EXPECT_EQ(radicle_audio_decode_face_lip(nullptr, 0, &frames, &morphs, &weights, &count),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

namespace fuz_lip_encode_tests {

using namespace fo4::audio;

std::vector<std::byte> bytes_of(const std::string& text) {
  std::vector<std::byte> out;
  for (const char c : text) out.push_back(static_cast<std::byte>(c));
  return out;
}

std::uint32_t u32_at(const std::vector<std::byte>& data, std::size_t at) {
  std::uint32_t value = 0;
  for (unsigned i = 0; i < 4; ++i) value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(data[at + i])) << (8 * i);
  return value;
}

float peak(const LipAnimation& lip, std::uint32_t slot) {
  float best = 0.0f;
  for (std::uint32_t frame = 0; frame < lip.frame_count; ++frame) best = std::max(best, lip.weight(frame, slot));
  return best;
}

void put_u32(std::string& out, std::uint32_t value) {
  for (unsigned i = 0; i < 4; ++i) out.push_back(static_cast<char>((value >> (8 * i)) & 0xFF));
}

void put_u16(std::string& out, std::uint16_t value) {
  out.push_back(static_cast<char>(value & 0xFF));
  out.push_back(static_cast<char>(value >> 8));
}


TEST(Fuz, PackThenUnpackReturnsTheSameParts) {
  const auto lip = bytes_of("lip-bytes");
  const auto audio = bytes_of("RIFF-audio-bytes");
  const auto fuz = pack_fuz(lip, audio);
  ASSERT_EQ(fuz.size(), 12 + lip.size() + audio.size());
  EXPECT_EQ(std::to_integer<char>(fuz[0]), 'F');
  EXPECT_EQ(u32_at(fuz, 4), 1u);
  EXPECT_EQ(u32_at(fuz, 8), lip.size());
  const auto parts = unpack_fuz(fuz);
  EXPECT_TRUE(std::equal(parts.lip.begin(), parts.lip.end(), lip.begin(), lip.end()));
  EXPECT_TRUE(std::equal(parts.audio.begin(), parts.audio.end(), audio.begin(), audio.end()));
}

TEST(Fuz, VoiceOnlyFuzHasAnEmptyLip) {
  const auto audio = bytes_of("audio");
  const auto parts_source = pack_fuz({}, audio);
  const auto parts = unpack_fuz(parts_source);
  EXPECT_TRUE(parts.lip.empty());
  EXPECT_EQ(parts.audio.size(), audio.size());
}

TEST(Fuz, UnpackRejectsBadContainers) {
  EXPECT_THROW(unpack_fuz(bytes_of("not a fuz at all")), fo4::parse_error);
  auto fuz = pack_fuz(bytes_of("lip"), bytes_of("audio"));
  fuz[8] = std::byte{0xFF};
  EXPECT_THROW(unpack_fuz(fuz), fo4::parse_error);
}

TEST(LipEncode, HeaderAndSizeFieldMatchTheShippedLayout) {
  LipAnimation lip;
  lip.frame_count = 2;
  lip.preroll_frames = -8;
  lip.phoneme_count = 43;
  lip.modifier_count = 17;
  lip.flags = 13;
  lip.weights.assign(2 * 60, 0.0f);
  lip.weights[5] = 0.5f;
  const auto bytes = encode_lip(lip);
  EXPECT_EQ(u32_at(bytes, 0), 1u);
  EXPECT_EQ(u32_at(bytes, 4), 2u * 60u * 4u + 28u);
  EXPECT_EQ(u32_at(bytes, 8), 13u);
  const auto parsed = parse_lip(bytes);
  EXPECT_EQ(parsed.frame_count, 2u);
  EXPECT_EQ(parsed.preroll_frames, -8);
  EXPECT_FLOAT_EQ(parsed.weight(0, 5), 0.5f);
}

TEST(LipEncode, RejectsAGridThatDoesNotMatchItsFrameCount) {
  LipAnimation lip;
  lip.frame_count = 3;
  lip.phoneme_count = 43;
  lip.modifier_count = 17;
  lip.flags = 13;
  lip.weights.assign(10, 0.0f);
  EXPECT_THROW(encode_lip(lip), fo4::parse_error);
  lip.weights.assign(3 * 60, 0.0f);
  lip.modifier_count = 0;
  EXPECT_THROW(encode_lip(lip), fo4::parse_error);
}

TEST(LipGenerate, RoundTripsThroughParseLipAtFrameCountBoundaries) {
  for (const double seconds : {0.5, 8.0, 241.0 / 30.0, 9.0}) {
    const auto lip = generate_lip("Hello there, friend. Welcome to the wasteland.", seconds);
    const auto parsed = parse_lip(encode_lip(lip));
    ASSERT_EQ(parsed.frame_count, lip.frame_count) << seconds;
    EXPECT_EQ(parsed.preroll_frames, -8);
    EXPECT_EQ(parsed.phoneme_count, 43u);
    ASSERT_EQ(parsed.weights.size(), lip.weights.size());
    EXPECT_EQ(parsed.weights, lip.weights) << seconds;
  }
}

TEST(LipGenerate, FrameCountFollowsDurationAndSpeechHitsItsPhonemes) {
  const auto lip = generate_lip("mama", 2.0);
  EXPECT_EQ(lip.frame_count, 75u);
  EXPECT_GT(peak(lip, 24), 0.9f);
  EXPECT_GT(peak(lip, 4), 0.9f);
  EXPECT_EQ(peak(lip, 30), 0.0f);
}

TEST(LipGenerate, EmptyTextIsSilenceAndBadDurationsThrow) {
  const auto lip = generate_lip("", 1.0);
  for (std::uint32_t slot = 0; slot < lip.slot_count(); ++slot) {
    if (slot != k_lip_slot_sil) {
      EXPECT_EQ(peak(lip, slot), 0.0f) << slot;
    }
  }
  EXPECT_GT(peak(lip, k_lip_slot_sil), 0.9f);
  EXPECT_THROW(generate_lip("hi", 0.0), fo4::parse_error);
  EXPECT_THROW(generate_lip("hi", 601.0), fo4::parse_error);
}

TEST(WavDuration, ReadsTheDataChunkLength) {
  std::string wav{"RIFF"};
  put_u32(wav, 36);
  wav += "WAVEfmt ";
  put_u32(wav, 16);
  put_u16(wav, 1);
  put_u16(wav, 1);
  put_u32(wav, 8000);
  put_u32(wav, 16000);
  put_u16(wav, 2);
  put_u16(wav, 16);
  wav += "data";
  put_u32(wav, 24000);
  wav.append(24000, '\0');
  EXPECT_DOUBLE_EQ(wav_duration_seconds(bytes_of(wav)), 1.5);
  EXPECT_THROW(wav_duration_seconds(bytes_of("junk")), fo4::parse_error);
}

}  // namespace fuz_lip_encode_tests
