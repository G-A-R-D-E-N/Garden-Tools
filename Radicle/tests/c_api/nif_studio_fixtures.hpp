#pragma once

#include "c_api_test_common.hpp"
#include "fo4/c_api_nif.h"
#include "fo4/nif/nif.hpp"
#include "nif_fixture.hpp"
#include "temp_dir.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace nif_studio_fixture {

using nlohmann::json;
using Points = std::vector<std::array<float, 3>>;
namespace fs = std::filesystem;

inline const Points k_body_points{{-10.0f, -10.0f, 0.0f}, {10.0f, -10.0f, 0.0f}, {0.0f, 10.0f, 0.0f}};

inline std::vector<std::byte> shape_file(const std::string& name, const Points& points, bool with_frame = false) {
  nif_fixture::Writer writer;
  for (const auto& point : points) {
    for (const float value : point) writer.f32(value);
    writer.f32(0.0f);
    if (with_frame) {
      writer.u8(128);
      writer.u8(128);
      writer.u8(255);
      writer.u8(128);
      writer.u8(255);
      writer.u8(128);
      writer.u8(128);
      writer.u8(128);
    }
  }
  const std::uint32_t flags =
      with_frame ? (nif_fixture::k_full | nif_fixture::k_has_normal | nif_fixture::k_has_tangent) : nif_fixture::k_full;
  const std::uint64_t attribute_offsets = with_frame ? (std::uint64_t{4} << 16U) | (std::uint64_t{5} << 20U) : 0;
  const std::vector<nif_fixture::Block> blocks{
      nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1}),
      nif_fixture::shape_block("BSTriShape", 1, fo4::nif::Transform{}, flags, with_frame ? 24 : 16, -1, -1, -1,
                               writer.bytes(), {0, 1, 2}, 0, attribute_offsets)};
  return nif_fixture::build_nif({"root", name}, blocks, {0});
}

inline void put_u16(std::vector<std::byte>& out, std::uint16_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFF));
  out.push_back(static_cast<std::byte>(value >> 8));
}

inline void put_u32(std::vector<std::byte>& out, std::uint32_t value) {
  put_u16(out, static_cast<std::uint16_t>(value & 0xFFFF));
  put_u16(out, static_cast<std::uint16_t>(value >> 16));
}

inline void put_f32(std::vector<std::byte>& out, float value) {
  std::uint32_t bits = 0;
  std::memcpy(&bits, &value, sizeof(bits));
  put_u32(out, bits);
}

inline std::vector<std::byte> osd_bytes() {
  struct Record {
    std::uint16_t vertex;
    std::array<float, 3> delta;
  };
  const std::vector<std::pair<std::string, std::vector<Record>>> sets{
      {"Lift", {{0, {0, 0, 1}}, {1, {0, 0, 1}}, {2, {0, 0, 1}}}}, {"Widen", {{0, {-1, 0, 0}}, {1, {1, 0, 0}}}}};
  std::vector<std::byte> out;
  put_u32(out, 0x4F534400U);
  put_u32(out, 1);
  put_u32(out, static_cast<std::uint32_t>(sets.size()));
  for (const auto& [name, records] : sets) {
    out.push_back(static_cast<std::byte>(name.size()));
    for (const char ch : name) out.push_back(static_cast<std::byte>(ch));
    put_u16(out, static_cast<std::uint16_t>(records.size()));
    for (const auto& record : records) {
      put_u16(out, record.vertex);
      for (const float value : record.delta) put_f32(out, value);
    }
  }
  return out;
}

inline constexpr const char* k_osp =
    "<?xml version=\"1.0\" encoding=\"UTF-8\"?><SliderSetInfo version=\"1\"><SliderSet name=\"Body\">"
    "<SourceFile>Body.nif</SourceFile><OutputPath>meshes\\body</OutputPath><OutputFile>built</OutputFile>"
    "<Shape target=\"BodyT\">Body</Shape>"
    "<Slider name=\"Lift\" small=\"0\" big=\"100\"><Data name=\"Lift\" target=\"BodyT\" local=\"true\">Body.osd\\Lift</Data></Slider>"
    "<Slider name=\"Widen\"><Data name=\"Widen\" target=\"BodyT\" local=\"true\">Body.osd\\Widen</Data></Slider>"
    "</SliderSet></SliderSetInfo>";

inline void write_text_file(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  std::ofstream(path, std::ios::binary) << text;
}

inline json parse_report(std::uint8_t* bytes, std::size_t size) { return json::parse(fo4::capi_test::take_text(bytes, size)); }

struct Handle {
  radicle_nif* nif{nullptr};
  explicit Handle(const std::vector<std::byte>& bytes) {
    EXPECT_EQ(radicle_nif_read(fo4::capi_test::as_u8(bytes), bytes.size(), &nif), RADICLE_STATUS_OK) << radicle_last_error();
  }
  Handle(const Handle&) = delete;
  Handle& operator=(const Handle&) = delete;
  ~Handle() { radicle_nif_destroy(nif); }
};

inline std::vector<std::byte> take_bytes(std::uint8_t* bytes, std::size_t size) {
  std::vector<std::byte> out(reinterpret_cast<const std::byte*>(bytes), reinterpret_cast<const std::byte*>(bytes) + size);
  radicle_free_bytes(bytes);
  return out;
}

inline std::vector<float> verts_of(const std::vector<std::byte>& bytes, std::uint32_t block = 1) {
  return fo4::nif::read_shape(fo4::nif::read_nif(bytes), block).verts;
}

inline std::string quoted(const fs::path& path) { return json(path.generic_string()).dump(); }

struct Studio {
  fo4::test::TempDir dir{"radicle_studio"};
  fs::path osp = dir.path / "Body.osp";
  fs::path osd = dir.path / "Body.osd";

  Studio() {
    write_text_file(osp, k_osp);
    fo4::capi_test::write_bytes_file(osd, osd_bytes());
  }

  std::string files() const { return "\"osp\":" + quoted(osp) + ",\"osd\":" + quoted(osd); }
};

}  // namespace nif_studio_fixture
