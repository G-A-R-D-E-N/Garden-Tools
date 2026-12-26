#include "fo4/hkx/packfile.hpp"
#include "hkx_test_fixture.hpp"

#include <gtest/gtest.h>

#include <cstddef>
#include <cstdint>
#include <vector>

using fo4::hkx::HkxPackfile;
using fo4::hkx::HkxStatus;
using fo4::hkx::read_packfile;

namespace {

using namespace fo4::test::hkx;

constexpr std::uint32_t kSkeletonSignature = 0xfec1cedbu;

}

TEST(HkxPackfile, RejectsAShortHeaderAndAnEmptyClassName) {
  HkxPackfile packfile;
  EXPECT_EQ(read_packfile(std::vector<std::byte>(0x3F, std::byte{0}), packfile), HkxStatus::Truncated);
  const auto bytes = single_object_packfile("", kSkeletonSignature, filled(16, std::byte{0}), {});
  EXPECT_EQ(read_packfile(bytes, packfile), HkxStatus::BadClassName);
}

TEST(HkxPackfile, SurvivesEverySingleByteFlip) {
  const auto good = single_object_packfile("hkaSkeleton", kSkeletonSignature, filled(16, std::byte{0}), {0, 8});
  for (std::size_t at = 0; at < good.size(); ++at) {
    auto bytes = good;
    bytes[at] ^= std::byte{0xFF};
    HkxPackfile packfile;
    if (read_packfile(bytes, packfile) != HkxStatus::Ok) continue;
    for (const fo4::hkx::HkxObjectView& object : packfile.objects) {
      EXPECT_LE(object.offset + object.data.size(), packfile.sections[packfile.data_section].data.size()) << at;
    }
  }
}
