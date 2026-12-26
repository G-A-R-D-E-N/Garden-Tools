#pragma once

#include "esm_support_common.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/environment/world.hpp"
#include "fo4/forms/cell.hpp"
#include "fo4/forms/cell_edit.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/previs/detect.hpp"
#include "fo4/previs/uvd.hpp"
#include "fo4/schema/vmad.hpp"
#include "temp_data_dir.hpp"
#include <cctype>
#include <limits>

// --- xcll_fixture.hpp ---
namespace fo4::test {

inline std::vector<std::byte> xcll_bytes(std::size_t size) {
  ByteWriter out;
  out.u32(0x00302010);  // ambient
  out.u32(0x00050403);  // directional
  out.u32(0x00090807);  // fog near color
  out.f32(64.0f);
  out.f32(4096.0f);
  out.i32(45);
  out.i32(-30);
  out.f32(1.0f);
  out.f32(8192.0f);
  out.f32(2.0f);
  for (int i = 0; i < 32; ++i) out.u8(0);  // directional ambient + specular + fresnel
  out.u32(0x00CCBBAA);                     // fog far color
  out.f32(0.75f);
  out.f32(100.0f);
  out.f32(200.0f);
  out.u32(0x14);  // inherits fog near + fog far
  out.f32(300.0f);
  out.f32(400.0f);
  out.u32(0x00121110);
  out.u32(0x00222120);
  out.f32(2.0f);
  out.f32(3.0f);
  out.f32(4.0f);
  out.f32(5.0f);
  out.f32(6.0f);
  out.f32(500.0f);
  out.f32(600.0f);
  out.bytes.resize(size);
  return out.bytes;
}

}  // namespace fo4::test

// --- previs_test_support.hpp ---
namespace fo4::test::previs {

inline std::vector<std::byte> bytes_of(std::initializer_list<std::uint32_t> words) {
  std::vector<std::byte> out;
  for (const auto v : words) {
    out.push_back(static_cast<std::byte>(v & 0xFFu));
    out.push_back(static_cast<std::byte>((v >> 8) & 0xFFu));
    out.push_back(static_cast<std::byte>((v >> 16) & 0xFFu));
    out.push_back(static_cast<std::byte>((v >> 24) & 0xFFu));
  }
  return out;
}

inline std::vector<std::byte> make_uvd_bytes(const std::string& banner, std::size_t size = 0x110) {
  // The banner lives at +0xBC; the image must stay 16-byte aligned.
  if (size < 0x100) size = 0x100;
  if (0xBC + banner.size() + 1 > size) size = 0xBC + banner.size() + 1;
  size = (size + 15) & ~std::size_t{15};
  std::vector<std::byte> out(size, std::byte{0});
  // Byte offset 0 must hold the LE u32 magic 0xD6000012.
  out[0] = static_cast<std::byte>(0x12);
  out[1] = static_cast<std::byte>(0x00);
  out[2] = static_cast<std::byte>(0x00);
  out[3] = static_cast<std::byte>(0xD6);
  std::memcpy(out.data() + 0xBC, banner.data(), banner.size() + 1);
  const std::span<const std::byte> body(out.data() + 8, out.size() - 8);
  const auto crc = fo4::previs::crc32c(body);
  out[4] = static_cast<std::byte>(crc & 0xFFu);
  out[5] = static_cast<std::byte>((crc >> 8) & 0xFFu);
  out[6] = static_cast<std::byte>((crc >> 16) & 0xFFu);
  out[7] = static_cast<std::byte>((crc >> 24) & 0xFFu);
  return out;
}

inline const fo4::previs::CellIssue* find_issue(const std::vector<fo4::previs::CellIssue>& issues,
                                         fo4::previs::PrevisIssue code) {
  for (const auto& issue : issues) {
    if (issue.code == code) return &issue;
  }
  return nullptr;
}

}  // namespace fo4::test::previs

// --- navmesh_writer_fixture.hpp ---
namespace fo4::test {

inline Plugin navmesh_writer_fixture(std::uint16_t stored_edge0 = 0xFFFF, std::uint16_t stored_edge1 = 0xFFFF, bool with_link = false) {
  ByteWriter geometry;
  geometry.u32(15); geometry.u32(0x12345678); geometry.u32(0); geometry.u32(0x810);
  geometry.u32(3);
  for (int i = 0; i < 9; ++i) geometry.f32(static_cast<float>(i));
  geometry.u32(1);
  for (std::uint16_t i = 0; i < 3; ++i) geometry.u16(i);
  geometry.u16(stored_edge0); geometry.u16(stored_edge1); geometry.u16(0xFFFF);
  geometry.f32(4.5f); geometry.u8(0xAA); geometry.u32(0xABCD8012);
  geometry.u32(with_link ? 1 : 0);
  if (with_link) { geometry.u32(0xdeadbeef); geometry.u32(0x800); geometry.u16(0x1234); geometry.u8(0x56); }
  geometry.u32(1); geometry.u16(0); geometry.u32(0xABCDE); geometry.u32(0x811);
  for (int i = 0; i < 12; ++i) geometry.u32(0);
  ByteWriter out;
  auto record = begin_record(out, "TES4", 0, 0, 131);
  ByteWriter header; header.f32(1); header.u32(11); header.u32(0x900);
  write_subrecord(out, "HEDR", header.bytes); end_record(out, record);
  auto group = begin_group(out, "NAVM", 0);
  record = begin_record(out, "NAVM", 0, 0x800, 131);
  write_subrecord(out, "NVNM", geometry.bytes);
  ByteWriter sentinel; sentinel.u32(0x12345678); write_subrecord(out, "ZZZZ", sentinel.bytes);
  end_record(out, record);
  record = begin_record(out, "NAVM", 0, 0x802, 131);
  write_subrecord(out, "NVNM", geometry.bytes); end_record(out, record); end_group(out, group);
  for (const auto id : {0x811u, 0x812u}) {
    group = begin_group(out, "REFR", 0); record = begin_record(out, "REFR", 0, id);
    write_subrecord(out, "ZZZZ", sentinel.bytes); end_record(out, record); end_group(out, group);
  }
  group = begin_group(out, "MISC", 0); record = begin_record(out, "MISC", 0, 0x813);
  write_subrecord(out, "ZZZZ", sentinel.bytes); end_record(out, record); end_group(out, group);
  group = begin_group(out, "NAVI", 0); record = begin_record(out, "NAVI", 0, 0x801);
  write_subrecord(out, "ZZZZ", sentinel.bytes);
  ByteWriter version; version.u32(15); write_subrecord(out, "NVER", version.bytes);
  ByteWriter info; info.u32(0x800); info.u32(0x12345678);
  for (int i = 0; i < 4; ++i) info.f32(static_cast<float>(i));
  info.u32(1); info.u32(0x800); info.u32(1); info.u32(0x800);
  info.u32(1); info.u32(0xabcdef01); info.u32(0x811);
  info.u8(1); for (int i = 0; i < 6; ++i) info.f32(static_cast<float>(i));
  info.u32(0); info.u32(0); info.u32(0x87654321); info.u32(0); info.u32(0x810);
  ByteWriter paths; paths.u32(2); paths.u32(1); paths.u32(0x800);
  paths.u32(2); paths.u32(0x800); paths.u32(0x800);
  paths.u32(1); paths.u32(0x811); paths.u32(0x12345678);
  write_subrecord(out, "NVPP", paths.bytes); write_subrecord(out, "NVMI", info.bytes);
  end_record(out, record); end_group(out, group);
  return read_plugin(out.bytes, "Navigation.esp");
}

inline FormKey navmesh_key(std::uint32_t id = 0x800) {
  return {PluginKey::from_filename("Navigation.esp"), LocalFormId{id}};
}

}

// --- cell_edit_fixture.hpp ---
namespace fo4::test::cell_edit {

struct Sub {
  std::string signature;
  std::vector<std::byte> data;
};

struct Node {
  bool group{false};
  std::string signature;
  std::uint32_t form_id{0};
  std::uint32_t flags{0};
  std::vector<Sub> subrecords;
  std::uint32_t label{0};
  std::int32_t group_type{0};
  std::vector<Node> children;
};

inline Node rec(std::string signature, std::uint32_t form_id, std::vector<Sub> subrecords = {},
         std::uint32_t flags = 0) {
  Node node;
  node.signature = std::move(signature);
  node.form_id = form_id;
  node.flags = flags;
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

inline std::vector<std::byte> bytes_of(std::initializer_list<std::uint32_t> words) {
  fo4::test::ByteWriter out;
  for (const auto word : words) out.u32(word);
  return out.bytes;
}

inline std::vector<std::byte> floats(std::initializer_list<float> values) {
  fo4::test::ByteWriter out;
  for (const auto value : values) out.f32(value);
  return out.bytes;
}

using fo4::test::zstr;

inline std::vector<std::byte> xtel_bytes() {
  fo4::test::ByteWriter out;
  out.u32(0x820);
  for (int i = 0; i < 6; ++i) out.f32(0.0f);
  out.u32(0);
  return out.bytes;
}

inline std::vector<std::byte> xprm_bytes() {
  fo4::test::ByteWriter out;
  for (int i = 0; i < 3; ++i) out.f32(1.0f);
  for (int i = 0; i < 5; ++i) out.u32(0);
  return out.bytes;
}

inline std::vector<std::byte> lighting_bytes(std::size_t size) {
  std::vector<std::byte> bytes(size, std::byte{0});
  for (std::size_t i = 40; i < size; ++i) bytes[i] = std::byte{0xAB};
  return bytes;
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
  const auto header = fo4::test::begin_record(out, node.signature, node.flags, node.form_id);
  for (const auto& sub : node.subrecords) fo4::test::write_subrecord(out, sub.signature, sub.data);
  fo4::test::end_record(out, header);
}

inline std::vector<std::byte> make_plugin(const std::vector<std::string>& masters,
                                   const std::vector<Node>& groups) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto& master : masters) {
    fo4::test::write_subrecord(out, "MAST", zstr(master));
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  for (const auto& group : groups) write_node(out, group);
  return out.bytes;
}

inline std::vector<std::byte> make_base() {
  const auto cell_802 = rec("CELL", 0x802, {{"DATA", {std::byte{0x02}, std::byte{0}}}, {"XCLC", bytes_of({1, 2, 0})}});
  const auto cell_803 = rec("CELL", 0x803, {{"DATA", {std::byte{0x02}, std::byte{0}}}, {"XCLC", bytes_of({2, 2, 0})}});
  const auto refs = grp(0x802, 6,
                        {grp(0x802, 8,
                             {rec("REFR", 0x815,
                                  {{"NAME", bytes_of({0x820})},
                                   {"DATA", floats({4190.0f, 8290.0f, 0.0f, 0.0f, 0.0f, 0.0f})}},
                                  0x400)}),
                         grp(0x802, 9,
                             {rec("REFR", 0x814,
                                  {{"NAME", bytes_of({0x820})},
                                   {"DATA", floats({4196.0f, 8292.0f, 0.0f, 0.0f, 0.0f, 0.0f})}},
                                  0x400),
                              rec("REFR", 0x811,
                                  {{"EDID", zstr("Crate")},
                                   {"NAME", bytes_of({0x820})},
                                   {"DATA", floats({4196.0f, 8292.0f, 0.0f, 0.0f, 0.0f, 0.0f})},
                                   {"XTEL", xtel_bytes()},
                                   {"XPRM", xprm_bytes()}}),
                              rec("REFR", 0x812,
                                  {{"NAME", bytes_of({0x820})},
                                   {"DATA", floats({4200.0f, 8300.0f, 0.0f, 0.0f, 0.0f, 0.0f})}}),
                              rec("REFR", 0x813,
                                  {{"NAME", bytes_of({0x820})},
                                   {"DATA", floats({4300.0f, 8300.0f, 0.0f, 0.0f, 0.0f, 0.0f})}})})});
  const auto interior_804 = rec("CELL", 0x804, {{"DATA", {std::byte{0x01}, std::byte{0}}}, {"XCLL", lighting_bytes(72)}});
  const auto interior_805 = rec("CELL", 0x805, {{"DATA", {std::byte{0x01}, std::byte{0}}}, {"XCLL", lighting_bytes(40)}});
  return make_plugin(
      {},
      {top("WRLD",
           {rec("WRLD", 0x800, {{"EDID", zstr("TestWorld")}}),
            grp(0x800, 1, {rec("CELL", 0x801, {{"DATA", {std::byte{0x02}, std::byte{0}}}}), grp(0, 4, {grp(0, 5, {cell_802, refs, cell_803})})})}),
       top("CELL", {interior_804, interior_805}),
       top("FACT", {rec("FACT", 0x830)})});
}

inline std::vector<std::byte> make_patch() {
  const auto cell_802 = rec("CELL", 0x802, {{"DATA", {std::byte{0x02}, std::byte{0}}}, {"XCLC", bytes_of({1, 2, 0})}});
  return make_plugin(
      {"Base.esm"},
      {top("WRLD",
           {rec("WRLD", 0x800, {{"EDID", zstr("TestWorld")}}),
            grp(0x800, 1,
                {grp(0, 4,
                     {grp(0, 5,
                          {cell_802,
                           grp(0x802, 6,
                               {grp(0x802, 9,
                                    {rec("REFR", 0x812,
                                         {{"NAME", bytes_of({0x820})},
                                          {"DATA", floats({99.0f, 8300.0f, 0.0f, 0.0f, 0.0f, 0.0f})}}),
                                     rec("REFR", 0x813, {}, 0x20)})})})})})})});
}

inline const fo4::Plugin& plugin_named(const fo4::env::Environment& env, std::string_view name) {
  return env.plugin(*env.find_plugin(name));
}

inline fo4::Plugin empty_edit() {
  const auto bytes = make_plugin({"Base.esm"}, {});
  return fo4::read_plugin(bytes, "Edit.esp");
}

inline bool has_subrecord(const fo4::Record& record, std::string_view signature) {
  const auto wanted = fo4::Signature::from_string(signature);
  return std::any_of(record.subrecords.begin(), record.subrecords.end(),
                     [&](const fo4::Subrecord& sub) { return sub.signature == wanted; });
}

inline const fo4::Subrecord* subrecord_of(const fo4::Record& record, std::string_view signature) {
  const auto wanted = fo4::Signature::from_string(signature);
  const auto found = std::find_if(record.subrecords.begin(), record.subrecords.end(),
                                  [&](const fo4::Subrecord& sub) { return sub.signature == wanted; });
  return found == record.subrecords.end() ? nullptr : &*found;
}

inline bool has_reference(const fo4::Plugin& plugin, const fo4::FormKey& cell, const fo4::FormKey& reference) {
  for (const auto& view : fo4::forms::placed_references_for_cell(plugin, cell)) {
    if (view.record->form_key == reference) return true;
  }
  return false;
}

inline std::optional<std::int32_t> bucket_type_of(const fo4::Group& group, const fo4::FormKey& key) {
  for (const auto& child : group.children) {
    if (const auto* record = std::get_if<fo4::Record>(&child); record != nullptr && record->form_key == key) {
      return group.header.group_type;
    }
    if (const auto* nested = std::get_if<fo4::Group>(&child)) {
      if (const auto type = bucket_type_of(*nested, key)) return type;
    }
  }
  return std::nullopt;
}

inline std::optional<std::int32_t> bucket_type_of(const fo4::Plugin& plugin, const fo4::FormKey& key) {
  for (const auto& group : plugin.groups) {
    if (const auto type = bucket_type_of(group, key)) return type;
  }
  return std::nullopt;
}

inline std::vector<std::byte> make_targets() {
  return make_plugin({}, {top("WATR", {rec("WATR", 0x900)}), top("IMGS", {rec("IMGS", 0x901)}),
                          top("ECZN", {rec("ECZN", 0x902)}), top("LCTN", {rec("LCTN", 0x903)}),
                          top("LGTM", {rec("LGTM", 0x904)}), top("REGN", {rec("REGN", 0x905), rec("REGN", 0x907)}),
                          top("FACT", {rec("FACT", 0x906)}), top("LAYR", {rec("LAYR", 0x908)})});
}

inline fo4::Plugin props_patch() {
  return fo4::read_plugin(make_plugin({"Base.esm", "Targets.esm"}, {}), "Props.esp");
}

inline fo4::env::Environment load_plugins(fo4::test::TempDataDir& dir, const std::vector<std::string>& names) {
  std::vector<std::filesystem::path> paths;
  for (const auto& name : names) paths.push_back(dir.path() / name);
  return fo4::env::Environment::load(paths);
}

inline fo4::env::Environment base_and_targets(fo4::test::TempDataDir& dir) {
  dir.write("Targets.esm", make_targets(), 1);
  return load_plugins(dir, {"Base.esm", "Targets.esm"});
}

inline fo4::env::Environment reread_patched(fo4::test::TempDataDir& dir, const fo4::Plugin& patch) {
  dir.write("Readback.esp", fo4::write_plugin(patch), 2);
  return load_plugins(dir, {"Base.esm", "Targets.esm", "Readback.esp"});
}

inline std::vector<std::string> signatures_of(const fo4::Record& record) {
  std::vector<std::string> signatures;
  for (const auto& sub : record.subrecords) signatures.push_back(sub.signature.to_string());
  return signatures;
}

class CellEditTest : public ::testing::Test {
protected:
  void SetUp() override {
    dir_.write("Base.esm", make_base(), 0);
    dir_.write("Patch.esp", make_patch(), 1);
    paths_ = {dir_.path() / "Base.esm", dir_.path() / "Patch.esp"};
  }

  fo4::test::TempDataDir dir_;
  std::vector<std::filesystem::path> paths_;
};
}  // namespace fo4::test::cell_edit

// --- vmad_writer_fixture.hpp ---
namespace fo4::test::vmad {

inline void name(ByteWriter& out, std::string_view text) {
  out.u16(static_cast<std::uint16_t>(text.size()));
  out.raw(text);
}

inline std::vector<std::byte> payload(std::uint16_t format = 2) {
  ByteWriter out;
  out.u16(6); out.u16(format); out.u16(1);
  name(out, "Script"); out.u8(3); out.u16(12);
  for (std::uint8_t type = 1; type <= 5; ++type) {
    for (int array = 0; array < 2; ++array) {
      name(out, std::to_string(type) + (array ? "Array" : "Value"));
      out.u8(static_cast<std::uint8_t>(type + (array ? 10 : 0))); out.u8(7);
      if (array) out.u32(2);
      for (int i = 0; i < (array ? 2 : 1); ++i) {
        if (type == 1) {
          if (format == 1) out.u32(0x801);
          out.u16(format == 2 ? 0 : 0xFFFF);
          out.u16(format == 2 ? 0xFFFF : 0);
          if (format == 2) out.u32(0x801);
        } else if (type == 2) {
          name(out, i == 0 ? "old" : "second");
        } else if (type == 3) {
          out.i32(-10 - i);
        } else if (type == 4) {
          out.f32(1.5f + static_cast<float>(i));
        } else {
          out.u8(static_cast<std::uint8_t>(i));
        }
      }
    }
  }
  name(out, "EmptyStruct"); out.u8(7); out.u8(1); out.u32(0);
  name(out, "EmptyVariableArray"); out.u8(16); out.u8(1); out.u32(0);
  return out.bytes;
}

inline std::vector<std::byte> plugin_bytes(std::vector<std::byte> vmad_data = payload(),
                                           std::string_view signature = "REFR", bool duplicate = false) {
  ByteWriter out;
  auto record = begin_record(out, "TES4", 0, 0);
  ByteWriter hedr; hedr.f32(1); hedr.u32(3); hedr.u32(0x900);
  write_subrecord(out, "HEDR", hedr.bytes); end_record(out, record);
  auto group = begin_group(out, signature, 0);
  record = begin_record(out, signature, 0, 0x800);
  write_subrecord(out, "VMAD", vmad_data);
  if (duplicate) write_subrecord(out, "VMAD", vmad_data);
  write_subrecord(out, "ZZZZ", "untouched");
  end_record(out, record); end_group(out, group);
  group = begin_group(out, "MISC", 0);
  record = begin_record(out, "MISC", 0, 0x801);
  write_subrecord(out, "ZZZZ", "other record");
  end_record(out, record); end_group(out, group);
  group = begin_group(out, "ZZZZ", 0);
  record = begin_record(out, "ZZZZ", 0, 0x802);
  end_record(out, record); end_group(out, group);
  return out.bytes;
}

inline std::vector<std::byte> scene_plugin_bytes(std::vector<std::byte> vmad_data, std::size_t phases) {
  ByteWriter out;
  auto record = begin_record(out, "TES4", 0, 0);
  ByteWriter hedr; hedr.f32(1); hedr.u32(3); hedr.u32(0x900);
  write_subrecord(out, "HEDR", hedr.bytes); end_record(out, record);
  auto group = begin_group(out, "SCEN", 0);
  record = begin_record(out, "SCEN", 0, 0x800);
  write_subrecord(out, "VMAD", vmad_data);
  const std::vector<std::byte> empty{};
  for (std::size_t i = 0; i < phases; ++i) {
    write_subrecord(out, "HNAM", empty);
    write_subrecord(out, "NEXT", empty);
    write_subrecord(out, "NEXT", empty);
    write_subrecord(out, "HNAM", empty);
  }
  write_subrecord(out, "ZZZZ", "untouched");
  end_record(out, record); end_group(out, group);
  group = begin_group(out, "MISC", 0);
  record = begin_record(out, "MISC", 0, 0x801);
  write_subrecord(out, "ZZZZ", "other record");
  end_record(out, record); end_group(out, group);
  group = begin_group(out, "ZZZZ", 0);
  record = begin_record(out, "ZZZZ", 0, 0x802);
  end_record(out, record); end_group(out, group);
  return out.bytes;
}

inline std::vector<std::byte> plugin_bytes_without_vmad(std::string_view signature = "MISC",
                                                        bool editor_id = true) {
  ByteWriter out;
  auto record = begin_record(out, "TES4", 0, 0);
  ByteWriter hedr; hedr.f32(1); hedr.u32(3); hedr.u32(0x900);
  write_subrecord(out, "HEDR", hedr.bytes); end_record(out, record);
  auto group = begin_group(out, signature, 0);
  record = begin_record(out, signature, 0, 0x800);
  if (editor_id) write_subrecord(out, "EDID", "TestRecord");
  write_subrecord(out, "ZZZZ", "kept");
  end_record(out, record); end_group(out, group);
  return out.bytes;
}

inline FormKey key(std::uint32_t local = 0x800, std::string_view owner = "Vmad.esp") {
  return {PluginKey::from_filename(owner), LocalFormId{local}};
}

inline const Subrecord& subrecord(const Plugin& plugin, std::string_view owner = "Vmad.esp") {
  const auto* record = find_record(plugin, key(0x800, owner));
  if (record == nullptr) throw std::runtime_error("fixture record missing");
  for (const auto& sub : record->subrecords) {
    if (sub.signature.to_string() == "VMAD") return sub;
  }
  throw std::runtime_error("fixture VMAD missing");
}

}
