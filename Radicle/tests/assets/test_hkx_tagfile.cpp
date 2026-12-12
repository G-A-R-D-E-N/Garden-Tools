#include "fo4/hkx/tagfile.hpp"

#include "fo4/c_api_hkx.h"
#include "fo4/c_api_nif.h"
#include "fo4/core/error.hpp"

#include <gtest/gtest.h>

#include <cstring>
#include <string_view>
#include <vector>

namespace {

struct Writer {
  std::vector<std::byte> bytes;

  void raw(unsigned value) { bytes.push_back(static_cast<std::byte>(value)); }

  void num(long long value) {
    auto magnitude = static_cast<unsigned long long>(value < 0 ? -value : value);
    unsigned first = static_cast<unsigned>((magnitude & 0x3F) << 1) | (value < 0 ? 1u : 0u);
    magnitude >>= 6;
    raw(first | (magnitude ? 0x80u : 0u));
    while (magnitude) {
      const auto next = static_cast<unsigned>(magnitude & 0x7F);
      magnitude >>= 7;
      raw(next | (magnitude ? 0x80u : 0u));
    }
  }

  void text(std::string_view value) {
    num(static_cast<long long>(value.size()));
    for (const char c : value) raw(static_cast<unsigned char>(c));
  }

  void real(float value) {
    std::byte raw_bytes[sizeof value];
    std::memcpy(raw_bytes, &value, sizeof value);
    bytes.insert(bytes.end(), raw_bytes, raw_bytes + sizeof value);
  }

  void declare(std::string_view name, int members) {
    num(2);
    text(name);
    num(0);
    num(0);
    num(members);
  }

  void member(std::string_view name, int kind) {
    text(name);
    num(kind);
  }
};

std::vector<std::byte> terrain_file(bool with_scale, int version = 5) {
  Writer w;
  for (const unsigned b : {0x1Eu, 0x0Du, 0xB0u, 0xCAu, 0xCEu, 0xFAu, 0x11u, 0xD0u}) w.raw(b);
  w.num(1);
  w.num(version);
  w.text("hk_2014.1.0-r1");
  for (const unsigned b : {0x15u, 0u, 0u, 0u}) w.raw(b);

  w.declare("hknpBSMaterial", 1);
  w.member("uiMaterialCRC", 2);
  w.declare("hknpCompressedHeightFieldShape", 6);
  w.member("intSizeX", 2);
  w.member("intSizeZ", 2);
  w.member("storage", 0x12);
  w.member("shapeTags", 0x12);
  w.member("offset", 3);
  w.member("scale", 3);
  w.declare("hknpBSMaterialProperties", 1);
  w.member("MaterialA", 0x19);
  w.text("hknpBSMaterial");

  w.num(4);
  w.num(2);
  w.raw(with_scale ? 0x3Fu : 0x1Fu);
  w.num(32);
  w.num(32);
  for (const bool tags : {false, true}) {
    w.num(33 * 33);
    w.num(4);
    for (int i = 0; i < 33 * 33; ++i) w.num(tags ? (i == 0 ? 1 : 0xFFFF) : i);
  }
  w.real(100.0f);
  if (with_scale) w.real(0.5f);

  w.num(4);
  w.num(3);
  w.raw(1);
  w.num(2);
  w.raw(1);
  w.num(4);
  w.num(7);
  w.num(-553455049);
  w.num(7);
  return w.bytes;
}

TEST(HkxTerrainCollisionSynthetic, ReadsHeightsAndMaterialsSouthRowFirst) {
  const auto terrain = fo4::hkx::read_terrain_collision(terrain_file(true));
  ASSERT_EQ(terrain.heights.size(), 33u * 33u);
  ASSERT_EQ(terrain.materials.size(), 33u * 33u);
  EXPECT_FLOAT_EQ(terrain.heights[0], 100.0f + 32 * 33 * 0.5f);
  EXPECT_FLOAT_EQ(terrain.heights[32 * 33], 100.0f);
  EXPECT_FLOAT_EQ(terrain.heights[32 * 33 + 1], 100.5f);
  EXPECT_EQ(terrain.materials[32 * 33], static_cast<std::uint32_t>(-553455049));
  EXPECT_EQ(terrain.materials[0], 0u);
}

TEST(HkxTerrainCollisionSynthetic, AbsentScaleIsFlat) {
  const auto terrain = fo4::hkx::read_terrain_collision(terrain_file(false));
  for (const float height : terrain.heights) EXPECT_FLOAT_EQ(height, 100.0f);
}

TEST(HkxTerrainCollisionSynthetic, RefusesTruncatedAndUnknownData) {
  const auto whole = terrain_file(true);
  for (std::size_t size = 0; size < whole.size(); size += 7) {
    EXPECT_THROW(fo4::hkx::read_terrain_collision(std::span(whole).first(size)), fo4::parse_error) << size;
  }
  EXPECT_THROW(fo4::hkx::read_terrain_collision(terrain_file(true, 3)), fo4::parse_error);
  auto longer = whole;
  longer.push_back(std::byte{0});
  EXPECT_THROW(fo4::hkx::read_terrain_collision(longer), fo4::parse_error);
}

TEST(HkxTerrainCollisionSynthetic, CApiCopiesOutAndLeavesNothingOnRefusal) {
  const auto file = terrain_file(true);
  const auto* data = reinterpret_cast<const std::uint8_t*>(file.data());
  float* heights = nullptr;
  std::uint32_t* materials = nullptr;
  std::size_t height_count = 0;
  std::size_t material_count = 0;
  ASSERT_EQ(radicle_hkx_terrain_collision_read(data, file.size(), &heights, &height_count, &materials, &material_count),
            RADICLE_STATUS_OK);
  EXPECT_EQ(height_count, 33u * 33u);
  EXPECT_EQ(material_count, 33u * 33u);
  radicle_free_floats(heights);
  radicle_free_node_refs(materials);

  EXPECT_EQ(radicle_hkx_terrain_collision_read(data, 20, &heights, &height_count, &materials, &material_count),
            RADICLE_STATUS_PARSE_ERROR);
  EXPECT_EQ(heights, nullptr);
  EXPECT_EQ(materials, nullptr);
  EXPECT_EQ(height_count, 0u);
  EXPECT_EQ(material_count, 0u);
  EXPECT_EQ(radicle_hkx_terrain_collision_read(data, file.size(), nullptr, &height_count, &materials, &material_count),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

}  // namespace
