#pragma once
#include "esm_test_helpers.hpp"
#include "fo4/c_api_env.h"
#include "fo4/c_api_records.h"
#include "fo4/environment/base_records.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "official_masters.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>

namespace test_environment_base_records_shared {
using fo4::test::esm::words; using fo4::test::esm::floats;
struct Sub {
  std::string signature;
  std::vector<std::byte> data;
};
struct Node {
  bool group{false};
  std::string signature;
  std::uint32_t form_id{0};
  std::uint16_t form_version{131};
  std::vector<Sub> subrecords;
  std::uint32_t label{0};
  std::int32_t group_type{0};
  std::vector<Node> children;
};
inline Node rec(std::string signature, std::uint32_t form_id, std::vector<Sub> subrecords = {}) {
  Node node;
  node.signature = std::move(signature);
  node.form_id = form_id;
  node.subrecords = std::move(subrecords);
  return node;
}
inline Node grp(std::uint32_t label, std::int32_t type, std::vector<Node> children) {
  Node node;
  node.group = true;
  node.label = label;
  node.group_type = type;
  node.children = std::move(children);
  return node;
}
inline Node top(std::string_view signature, std::vector<Node> children) {
  std::uint32_t label = 0;
  std::memcpy(&label, signature.data(), 4);
  return grp(label, 0, std::move(children));
}
inline void write_node(fo4::test::ByteWriter& out, const Node& node) {
  if (node.group) {
    std::string label(4, '\0');
    std::memcpy(label.data(), &node.label, 4);
    const auto header = fo4::test::begin_group(out, label, node.group_type);
    for (const auto& child : node.children) write_node(out, child);
    fo4::test::end_group(out, header);
    return;
  }
  const auto header = fo4::test::begin_record(out, node.signature, 0, node.form_id, node.form_version);
  for (const auto& sub : node.subrecords) fo4::test::write_subrecord(out, sub.signature, sub.data);
  fo4::test::end_record(out, header);
}
inline std::vector<std::byte> make_plugin(std::uint32_t flags, const std::vector<std::string>& masters, const std::vector<Node>& groups) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto& master : masters) {
    std::vector<std::byte> name;
    for (const char ch : master) name.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    name.push_back(std::byte{0});
    fo4::test::write_subrecord(out, "MAST", name);
    fo4::test::write_subrecord(out, "DATA", words({0, 0}));
  }
  fo4::test::end_record(out, tes4);
  for (const auto& group : groups) write_node(out, group);
  return out.bytes;
}
inline std::vector<std::byte> text(std::string_view value) {
  std::vector<std::byte> out;
  for (const char ch : value) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  out.push_back(std::byte{0});
  return out;
}
inline std::vector<std::byte> light_data(std::size_t size) {
  fo4::test::ByteWriter out;
  out.i32(-1);
  out.u32(512);
  out.u32(0x00804020);
  out.u32(0x00000400 | 0x00000008);
  for (float v : {1.5f, 90.0f, 10.0f, 0.2f, 0.3f, 0.4f, 1.0f, 2.0f, 3.0f, 4.0f}) out.f32(v);
  out.u32(25);
  out.f32(0.5f);
  out.bytes.resize(size);
  return out.bytes;
}
inline std::vector<std::byte> spline_data(std::size_t size) {
  fo4::test::ByteWriter out;
  out.f32(2.0f);
  out.u16(6);
  out.u16(1);
  for (float v : {0.25f, 0.5f, 0.75f, 0.1f, 0.2f}) out.f32(v);
  out.bytes.resize(size);
  return out.bytes;
}
inline std::vector<std::byte> lgtm_data() {
  fo4::test::ByteWriter out;
  out.u32(0x00030201);
  out.u32(0x00060504);
  out.u32(0x00090807);
  for (float v : {100.0f, 5000.0f}) out.f32(v);
  out.i32(10);
  out.i32(20);
  for (float v : {1.0f, 9000.0f, 2.0f}) out.f32(v);
  for (int i = 0; i < 32; ++i) out.u8(0);
  out.u32(0x000C0B0A);
  for (float v : {0.9f, 100.0f, 200.0f}) out.f32(v);
  out.u32(0xFFFFFFFF);
  for (float v : {300.0f, 400.0f}) out.f32(v);
  out.u32(0x00332211);
  out.u32(0x00664455);
  for (float v : {2.0f, 3.0f, 4.0f, 5.0f, 6.0f}) out.f32(v);
  for (float v : {500.0f, 600.0f}) out.f32(v);
  return out.bytes;
}
inline std::vector<std::byte> weather_colors(std::size_t groups, std::size_t times) {
  std::vector<std::byte> out;
  for (std::size_t g = 0; g < groups; ++g) {
    for (std::size_t t = 0; t < times; ++t) {
      for (const auto value : {g, t, g + t, std::size_t{0}}) out.push_back(std::byte{static_cast<std::uint8_t>(value)});
    }
  }
  return out;
}
inline std::vector<std::byte> placement(float base) {
  fo4::test::ByteWriter out;
  for (int i = 0; i < 6; ++i) out.f32(base + static_cast<float>(i));
  out.f32(1.5f);
  return out.bytes;
}
inline std::vector<std::byte> efit(float magnitude, std::uint32_t area, std::uint32_t duration) {
  fo4::test::ByteWriter out;
  out.f32(magnitude);
  out.u32(area);
  out.u32(duration);
  return out.bytes;
}
inline std::vector<std::byte> concat(std::vector<std::byte> a, const std::vector<std::byte>& b) {
  a.insert(a.end(), b.begin(), b.end());
  return a;
}
inline Node versioned(Node node, std::uint16_t version) {
  node.form_version = version;
  return node;
}
inline std::vector<std::byte> make_base() {
  return make_plugin(0x1, {}, {top("LIGH", {rec("LIGH", 0x800, {{"DATA", light_data(64)}, {"FNAM", floats({0.75f})},
                                                        {"NAM0", text("Gobo.dds")}, {"LNAM", words({0x850})}}), rec("LIGH", 0x801, {{"DATA", light_data(48)}}),
                                   rec("LIGH", 0x802, {{"DATA", light_data(40)}}), rec("LIGH", 0x803, {{"DATA", light_data(50)}}),
                                   rec("LIGH", 0x804, {{"DATA", light_data(68)}})}),
                      top("BNDS", {rec("BNDS", 0x810, {{"DNAM", spline_data(28)}, {"TNAM", words({0x851})}}), rec("BNDS", 0x811, {{"DNAM", spline_data(24)}}),
                                   rec("BNDS", 0x812, {{"DNAM", spline_data(10)}})}),
                      top("LAYR", {rec("LAYR", 0x820), rec("LAYR", 0x821, {{"PNAM", words({0x820})}})}),
                      top("LGTM", {rec("LGTM", 0x830, {{"DATA", lgtm_data()}, {"WGDR", words({0x852})}})}),
                      top("CLMT", {rec("CLMT", 0x840, {{"WLST", words({0x841, 60, 0, 0x842, 40, 0x853})}, {"FNAM", text("Sun.dds")},
                                                        {"GNAM", text("Glare.dds")}}), rec("CLMT", 0x843, {{"WLST", words({0x841, 60})}})}),
                      top("WTHR", {rec("WTHR", 0x841, {{"NAM0", weather_colors(19, 8)}, {"FNAM", floats({100, 9000, 50, 4000, 1, 1, 1, 1, 0, 10000,
                                                                         0, 10000, 1, 1, 0, 0, 0, 0})}}),
                                   versioned(rec("WTHR", 0x842, {{"NAM0", weather_colors(17, 4)}, {"FNAM", floats({1, 2, 3, 4, 5, 6, 7, 8})}}), 100),
                                   rec("WTHR", 0x844, {{"NAM0", weather_colors(8, 8)}})}), top("SCOL", {rec("SCOL", 0x860, {{"EDID", text("Pile")},
                                                        {"ONAM", words({0x870})}, {"DATA", concat(placement(0), placement(10))}, {"ONAM", words({0})},
                                                        {"ONAM", words({0x871})}, {"DATA", placement(20)}}), rec("SCOL", 0x861, {{"DATA", placement(0)}})}),
                      top("ALCH", {rec("ALCH", 0x890, {{"EDID", text("Stimpak")}, {"ENIT", std::vector<std::byte>(20)},
                                                        {"EFID", words({0x850})}, {"EFIT", efit(50.0f, 3, 0)},
                                                        {"EFID", words({0x851})}, {"EFIT", efit(2.5f, 0, 60)},
                                                        {"CTDA", std::vector<std::byte>(32)}, {"CIS1", text("x")}}),
                                   rec("ALCH", 0x891, {{"EDID", text("Plain")}}),
                                   rec("ALCH", 0x893, {{"EFID", words({0x850})}, {"EFID", words({0x851})}, {"EFIT", efit(1.0f, 0, 0)}}),
                                   rec("ALCH", 0x894, {{"EFID", words({0x850})}, {"EFIT", std::vector<std::byte>(11)}}),
                                   rec("ALCH", 0x895, {{"EFID", words({0x850})}, {"EFIT", efit(1.0f, 0, 0)}, {"DATA", words({1})}}),
                                   rec("ALCH", 0x896, {{"EFID", words({0x850})}, {"EFIT", efit(1.0f, 0, 0)}, {"CIS1", text("x")}}),
                                   rec("ALCH", 0x897, {{"EFID", words({0x850})}, {"EFIT", efit(1.0f, 0, 0)},
                                                       {"CTDA", std::vector<std::byte>(32)}, {"EFIT", efit(2.0f, 0, 0)}}),
                                   rec("ALCH", 0x898, {{"EFID", std::vector<std::byte>(3)}, {"EFIT", efit(1.0f, 0, 0)}})}),
                      top("SPEL", {rec("SPEL", 0x892, {{"EFID", words({0x850})}, {"EFIT", efit(1.0f, 0, 0)},
                                                       {"CTDA", std::vector<std::byte>(32)}, {"CIS1", text("a")},
                                                       {"CIS2", text("b")}, {"CTDA", std::vector<std::byte>(32)},
                                                       {"EFID", words({0})}, {"EFIT", efit(0.0f, 0, 0)}})}),
                      top("ADDN", {rec("ADDN", 0x880, {{"DATA", words({283})}, {"LNAM", words({0x800})}, {"MODL", text("Lights\\FireAddOn.nif")},
                                                       {"DNAM", words({0x0002011B})}}), rec("ADDN", 0x881, {{"DATA", words({282})},
                                                       {"MODL", text("Lights\\Klaxon.nif")}, {"DNAM", words({0x00030000})}}),
                                   rec("ADDN", 0x882, {{"DATA", words({281})}, {"LNAM", words({0x801})}, {"DNAM", words({0x00040001})}}),
                                   rec("ADDN", 0x883, {{"DATA", words({280})}, {"LNAM", words({0x800})}, {"MODL", text("Lights\\LunchBox.nif")}}),
                                   rec("ADDN", 0x884, {{"DNAM", words({1, 2})}}), rec("ADDN", 0x885, {{"DATA", {std::byte{1}, std::byte{2}}}})})});
}
class BaseRecordsTest : public ::testing::Test {
protected:
  void SetUp() override {
    const auto id = std::chrono::steady_clock::now().time_since_epoch().count();
    root_ = std::filesystem::temp_directory_path() / ("radicle_base_records_" + std::to_string(id));
    std::filesystem::create_directories(root_);
    path_ = root_ / "Base.esm";
    const auto data = make_base();
    std::ofstream stream(path_, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(data.data()), static_cast<std::streamsize>(data.size()));
  }
  void TearDown() override {
    std::error_code ec;
    std::filesystem::remove_all(root_, ec);
  }
  std::filesystem::path root_;
  std::filesystem::path path_;
};
inline fo4::FormKey key(std::uint32_t local) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Base.esm"), fo4::LocalFormId{local}};
}
// Regression: ADDN decode must keep a missing LNAM or MODL absent instead of inventing a key or an empty path.
// Regression: the effect list read must keep the per-effect CTDA flag and effect order and must refuse a malformed effect block.
std::vector<std::byte> make_imad_dnam(std::size_t size, std::uint32_t animatable, float duration,
                                      std::uint32_t radial_use_target, float center_x, float center_y, std::uint8_t dof_use_target, std::uint8_t dof_flags) {
  std::vector<std::byte> out(size, std::byte{0});
  auto put_u32 = [&](std::size_t offset, std::uint32_t value) {
    std::memcpy(out.data() + offset, &value, 4);
  };
  auto put_f32 = [&](std::size_t offset, float value) {
    std::memcpy(out.data() + offset, &value, 4);
  };
  if (size >= 8) {
    put_u32(0, animatable);
    put_f32(4, duration);
  }
  if (size >= 226) {
    put_u32(200, radial_use_target);
    put_f32(204, center_x);
    put_f32(208, center_y);
    out[224] = std::byte{dof_use_target};
    out[225] = std::byte{dof_flags};
  }
  return out;
}
}  // namespace test_environment_base_records_shared
