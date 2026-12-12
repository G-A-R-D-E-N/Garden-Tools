#include "fo4/material/material_file.hpp"
#include "fo4/material/material_json.hpp"
#include "material_file_builder.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <stdexcept>
#include <string>
#include <variant>
#include <vector>

namespace {

using fo4::material::Color3;
using fo4::material::MaterialFile;
using fo4::material::RawBool;

constexpr std::uint32_t kBgsmVersions[] = {0, 1, 2, 3, 6, 7, 8, 9, 10, 12, 13, 17, 20};
constexpr std::uint32_t kBgemVersions[] = {2, 10, 11, 15, 16, 20, 21, 22};

MaterialFile load(const std::vector<std::byte>& bytes) { return fo4::material::read_material_file(bytes); }

std::vector<std::byte> via_json(const std::vector<std::byte>& bytes) {
  return fo4::material::write_material_file(fo4::material::material_from_json(fo4::material::to_json(load(bytes))));
}

float float_of_bits(std::uint32_t bits) {
  float value{};
  std::memcpy(&value, &bits, sizeof(value));
  return value;
}

}  // namespace

// Detects: the JSON conversion must not drop, retype or reorder a field for any version or branch.
TEST(MaterialJson, BgsmRoundTripsByteIdenticalAcrossVersionsAndBranches) {
  for (const auto version : kBgsmVersions) {
    for (const bool emit : {false, true}) {
      for (const bool terrain : {false, true}) {
        const auto bytes = fo4::test::material_bgsm({.version = version, .emit = emit, .terrain = terrain});
        EXPECT_TRUE(via_json(bytes) == bytes) << "version " << version << " emit " << emit << " terrain " << terrain;
      }
    }
  }
}

// Detects: BGEM must round-trip too, including the glass branch that only exists from version 21.
TEST(MaterialJson, BgemRoundTripsByteIdenticalAcrossVersionsAndBranches) {
  for (const auto version : kBgemVersions) {
    for (const bool glass : {false, true}) {
      const auto bytes = fo4::test::material_bgem({.version = version, .glass = glass});
      EXPECT_TRUE(via_json(bytes) == bytes) << "version " << version << " glass " << glass;
    }
  }
}

// Detects: trailing opaque bytes, a string without its NUL and a raw bool of 2 must survive the JSON mapping.
TEST(MaterialJson, KeepsTrailingBytesMissingNulAndRawBoolBytes) {
  const auto bytes = fo4::test::material_bgsm({.version = 20});
  const auto json = fo4::material::to_json(load(bytes));
  EXPECT_NE(json.find("\"trailing\": \"deadbeef\""), std::string::npos);
  EXPECT_NE(json.find("\"noNul\": true"), std::string::npos);
  const auto back = fo4::material::material_from_json(json);
  EXPECT_EQ(back.trailing.size(), 4u);
  const auto* alpha_test = fo4::material::find_field(back, "AlphaTest");
  ASSERT_NE(alpha_test, nullptr);
  EXPECT_EQ(std::get<RawBool>(alpha_test->value).raw, 2);
}

// Detects: NaN, infinity, negative zero and denormals must keep their exact bits.
TEST(MaterialJson, FloatsKeepTheirExactBits) {
  const std::uint32_t patterns[] = {0x7FC00001u, 0x7F800000u, 0xFF800000u, 0x80000000u, 0x00000001u, 0x3DCCCCCDu, 0x7F7FFFFFu};
  for (const auto bits : patterns) {
    auto file = load(fo4::test::material_bgsm({.version = 20, .emit = true}));
    ASSERT_TRUE(fo4::material::set_field(file, "Alpha", float_of_bits(bits)));
    ASSERT_TRUE(fo4::material::set_field(file, "EmittanceColor", Color3{float_of_bits(bits), 1.0F, float_of_bits(bits)}));
    const auto bytes = fo4::material::write_material_file(file);
    EXPECT_TRUE(via_json(bytes) == bytes) << std::hex << bits;
  }
}

// Detects: a plain 0.1 float must read as 0.1 in the JSON, not as 0.10000000149011612.
TEST(MaterialJson, FiniteFloatsPrintTheirShortestForm) {
  auto file = load(fo4::test::material_bgsm({.version = 20}));
  ASSERT_TRUE(fo4::material::set_field(file, "Alpha", 0.1F));
  const auto json = fo4::material::to_json(file);
  EXPECT_NE(json.find("0.1\n"), std::string::npos);
  EXPECT_EQ(json.find("0.1000000"), std::string::npos);
}

// Detects: a code-page texture path is not valid UTF-8 and must not make the JSON writer throw or change the bytes.
TEST(MaterialJson, NonUtf8StringsRoundTripThroughHex) {
  auto file = load(fo4::test::material_bgsm({.version = 20}));
  std::string odd = "Textures/caf\xE9.dds";
  odd.push_back('\0');
  ASSERT_TRUE(fo4::material::set_field(file, "DiffuseTexture", odd));
  const auto bytes = fo4::material::write_material_file(file);
  const auto json = fo4::material::to_json(load(bytes));
  EXPECT_NE(json.find("\"hex\""), std::string::npos);
  EXPECT_TRUE(via_json(bytes) == bytes);
}

// Detects: an edited path in the JSON must reach the written file with its NUL terminator.
TEST(MaterialJson, EditedTextureIsWrittenBackWithItsNul) {
  const auto bytes = fo4::test::material_bgsm({.version = 20});
  auto json = fo4::material::to_json(load(bytes));
  const std::string old_path = "Textures/d.dds";
  const auto at = json.find(old_path);
  ASSERT_NE(at, std::string::npos);
  json.replace(at, old_path.size(), "Textures/new.dds");
  const auto file = fo4::material::material_from_json(json);
  const auto value = fo4::material::get_field<std::string>(file, "DiffuseTexture");
  ASSERT_TRUE(value.has_value());
  EXPECT_EQ(*value, std::string("Textures/new.dds") + '\0');
}

// Detects: a typo in a field name must be reported and not silently turned into a default value.
TEST(MaterialJson, RejectsUnknownFieldsBadTypesAndBadDocuments) {
  const auto bytes = fo4::test::material_bgsm({.version = 20});
  const auto good = fo4::material::to_json(load(bytes));

  auto typo = good;
  typo.replace(typo.find("\"AlphaTestRef\""), 14, "\"AlphaTestRff\"");
  EXPECT_THROW(fo4::material::material_from_json(typo), std::invalid_argument);

  auto retyped = good;
  retyped.replace(retyped.find("\"u8\""), 4, "\"u32\"");
  EXPECT_THROW(fo4::material::material_from_json(retyped), std::invalid_argument);

  EXPECT_THROW(fo4::material::material_from_json("[]"), std::invalid_argument);
  EXPECT_THROW(fo4::material::material_from_json("not json"), std::invalid_argument);
  EXPECT_THROW(fo4::material::material_from_json(R"({"format":"bgsm","version":99,"fields":[]})"), std::invalid_argument);
  EXPECT_THROW(fo4::material::material_from_json(R"({"format":"xyz","version":2,"fields":[]})"), std::invalid_argument);
  EXPECT_THROW(fo4::material::material_from_json(R"({"format":"bgsm","version":2,"fields":[{"name":"Version","type":"u32","value":3}]})"),
               std::invalid_argument);
}

// Detects: a field that the layout reads only when another flag is set must be rejected when that flag is off.
TEST(MaterialJson, RejectsAConditionalFieldWhileItsSwitchIsOff) {
  const auto bytes = fo4::test::material_bgsm({.version = 20, .emit = true});
  auto json = fo4::material::to_json(load(bytes));
  const auto at = json.find("\"name\": \"EmitEnabled\"");
  ASSERT_NE(at, std::string::npos);
  const auto value = json.find("true", at);
  ASSERT_NE(value, std::string::npos);
  json.replace(value, 4, "false");
  EXPECT_THROW(fo4::material::material_from_json(json), std::invalid_argument);
}

// Detects: a field left out of the JSON must be reported and not silently written as zero.
TEST(MaterialJson, RejectsAMissingField) {
  const auto bytes = fo4::test::material_bgsm({.version = 20});
  auto doc = nlohmann::json::parse(fo4::material::to_json(load(bytes)));
  auto& fields = doc["fields"];
  const auto before = fields.size();
  for (auto it = fields.begin(); it != fields.end(); ++it) {
    if ((*it)["name"] == "AlphaTestRef") {
      fields.erase(it);
      break;
    }
  }
  ASSERT_EQ(fields.size(), before - 1);
  EXPECT_THROW(fo4::material::material_from_json(doc.dump()), std::invalid_argument);
}
