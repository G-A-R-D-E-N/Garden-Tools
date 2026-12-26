#pragma once
#include "esm_test_helpers.hpp"
#include "fo4/environment/navmesh.hpp"
#include <chrono>
#include <filesystem>
#include <fstream>

namespace sec_test_navmesh {
using fo4::test::esm::ByteWriter;
inline ByteWriter info(bool island) {
  ByteWriter b;
  b.u32(0x800); b.u32(0xFEDCBA98); b.f32(5); b.f32(6); b.f32(7); b.f32(0.25f);
  b.u32(1); b.u32(0x812); b.u32(1); b.u32(0x814);
  b.u32(1); b.u32(0xDEADBEEF); b.u32(0x813); b.u8(island);
  if (island) {
    for (int i = 0; i < 6; ++i) b.f32(static_cast<float>(i));
    b.u32(1); b.u16(0); b.u16(1); b.u16(2);
    b.u32(1); b.f32(1); b.f32(2); b.f32(3);
  }
  b.u32(0x87654321); b.u32(0); b.u32(0x811);
  return b;
}
class NavmeshRead : public testing::Test {
protected:
  void SetUp() override {
    root = std::filesystem::temp_directory_path() / ("radicle_navmesh_" + std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
    std::filesystem::create_directories(root); path = root / "Navigation.esm";
  }
  void TearDown() override { std::error_code error; std::filesystem::remove_all(root, error); }
  void write(const ByteWriter& nvnm, const ByteWriter& nvmi, bool duplicate = false, std::uint16_t form_version = 131,
             const ByteWriter* nvpp = nullptr, std::uint32_t navi_version = 15, const ByteWriter* mnam = nullptr) {
    ByteWriter out;
    auto r = fo4::test::begin_record(out, "TES4", 1, 0);
    ByteWriter h; h.f32(1); h.u32(2); h.u32(0x900);
    fo4::test::write_subrecord(out, "HEDR", h.bytes); fo4::test::end_record(out, r);
    auto g = fo4::test::begin_group(out, "NAVM", 0); r = fo4::test::begin_record(out, "NAVM", 0, 0x800, form_version);
    if (!nvnm.bytes.empty()) fo4::test::write_subrecord(out, "NVNM", nvnm.bytes);
    if (duplicate) fo4::test::write_subrecord(out, "NVNM", nvnm.bytes);
    if (mnam) fo4::test::write_subrecord(out, "MNAM", mnam->bytes);
    fo4::test::end_record(out, r); fo4::test::end_group(out, g);
    g = fo4::test::begin_group(out, "NAVI", 0); r = fo4::test::begin_record(out, "NAVI", 0, 0x801);
    ByteWriter v; v.u32(navi_version); fo4::test::write_subrecord(out, "NVER", v.bytes);
    fo4::test::write_subrecord(out, "NVMI", nvmi.bytes);
    if (nvpp) fo4::test::write_subrecord(out, "NVPP", nvpp->bytes);
    fo4::test::end_record(out, r); fo4::test::end_group(out, g);
    std::ofstream file(path, std::ios::binary | std::ios::trunc);
    file.write(reinterpret_cast<const char*>(out.bytes.data()), static_cast<std::streamsize>(out.bytes.size()));
  }
  fo4::env::Environment load() { const std::filesystem::path paths[] = {path}; return fo4::env::Environment::load(paths); }
  const fo4::env::RecordRef& record(const fo4::env::Environment& env, std::uint32_t id) {
    return *env.winner(fo4::FormKey{fo4::PluginKey::from_filename("Navigation.esm"), fo4::LocalFormId{id}});
  }
  std::filesystem::path root, path;
};
}  // namespace sec_test_navmesh
