#pragma once

#include "esm_support_common.hpp"
#include "fo4/core/formid.hpp"

// --- quest_plugin_fixture.hpp ---
namespace fo4::test {

inline void wstring(ByteWriter& out, const std::string& text) {
  out.u16(static_cast<std::uint16_t>(text.size()));
  out.raw(text);
}

inline void int_property(ByteWriter& out, const std::string& name, std::int32_t value,
                         std::uint8_t flags = 0) {
  wstring(out, name);
  out.u8(3);
  out.u8(flags);
  out.i32(value);
}

inline void float_property(ByteWriter& out, const std::string& name, float value,
                           std::uint8_t flags = 0) {
  wstring(out, name);
  out.u8(4);
  out.u8(flags);
  out.f32(value);
}

inline void bool_property(ByteWriter& out, const std::string& name, bool value,
                          std::uint8_t flags = 0) {
  wstring(out, name);
  out.u8(5);
  out.u8(flags);
  out.u8(value ? 1 : 0);
}

inline void string_property(ByteWriter& out, const std::string& name, const std::string& value,
                            std::uint8_t flags = 0) {
  wstring(out, name);
  out.u8(2);
  out.u8(flags);
  wstring(out, value);
}

inline void int_array_property(ByteWriter& out, const std::string& name,
                               const std::vector<std::int32_t>& values, std::uint8_t flags = 0) {
  wstring(out, name);
  out.u8(13);
  out.u8(flags);
  out.u32(static_cast<std::uint32_t>(values.size()));
  for (const auto value : values) {
    out.i32(value);
  }
}

inline void object_property(ByteWriter& out,
                            const std::string& name,
                            std::uint16_t alias,
                            std::uint32_t form_id,
                            std::uint8_t flags = 0) {
  wstring(out, name);
  out.u8(1);
  out.u8(flags);
  out.u16(0);
  out.u16(alias);
  out.u32(form_id);
}

inline void string_array_property(ByteWriter& out, const std::string& name,
                                  const std::vector<std::string>& values, std::uint8_t flags = 0) {
  wstring(out, name);
  out.u8(12);
  out.u8(flags);
  out.u32(static_cast<std::uint32_t>(values.size()));
  for (const auto& value : values) {
    wstring(out, value);
  }
}

inline void object_array_property(ByteWriter& out, const std::string& name,
                                  const std::vector<std::uint32_t>& form_ids,
                                  std::uint8_t flags = 0) {
  wstring(out, name);
  out.u8(11);
  out.u8(flags);
  out.u32(static_cast<std::uint32_t>(form_ids.size()));
  for (const auto form_id : form_ids) {
    out.u16(0);
    out.u16(0xFFFF);
    out.u32(form_id);
  }
}

inline void struct_array_property(ByteWriter& out, const std::string& name, std::uint32_t count) {
  wstring(out, name);
  out.u8(17);
  out.u8(0);
  out.u32(count);
  for (std::uint32_t index = 0; index < count; ++index) {
    out.u32(0);
  }
}

inline void struct_property(ByteWriter& out, const std::string& name, std::uint32_t member_count,
                            std::uint8_t flags = 0) {
  wstring(out, name);
  out.u8(7);
  out.u8(flags);
  out.u32(member_count);
}

inline void struct_array_header(ByteWriter& out, const std::string& name, std::uint32_t count,
                                std::uint8_t flags = 0) {
  wstring(out, name);
  out.u8(17);
  out.u8(flags);
  out.u32(count);
}

inline std::vector<std::byte> vmad_scripts(std::int32_t count = 7) {
  ByteWriter out;
  out.u16(5);
  out.u16(2);
  out.u16(1);
  wstring(out, "QuestScript");
  out.u8(0);
  out.u16(7);
  int_property(out, "Count", count);
  float_property(out, "Ratio", 1.5f, 1);
  bool_property(out, "Enabled", true);
  string_property(out, "Label", "Garden\tPatch");
  int_array_property(out, "Stages", {1, 2, 3});
  string_property(out, "Embedded", std::string("Garden\0Patch", 12));
  string_property(out, "Empty", std::string());
  return out.bytes;
}

inline std::vector<std::byte> vmad_extras(const std::vector<std::uint16_t>& alias_ids = {5}) {
  ByteWriter out;
  out.u8(0);
  out.u16(1);
  wstring(out, "QF_TestQuest");
  out.u8(0);
  out.u16(1);
  int_property(out, "Stage", 10);

  out.u16(10);
  out.u16(0);
  out.u32(0);
  out.u8(0);
  wstring(out, "QF_TestQuest");
  wstring(out, "Fragment_Stage_0010");

  out.u16(static_cast<std::uint16_t>(alias_ids.size()));
  for (const auto alias_id : alias_ids) {
    out.u16(0);
    out.u16(alias_id);
    out.u32(0);
    out.u16(0);
    out.u16(2);
    out.u16(1);
    wstring(out, "AliasScript");
    out.u8(0);
    out.u16(1);
    object_property(out, "Target", 5, 0x00012345);
  }
  return out.bytes;
}

inline std::vector<std::byte> vmad_subrecord(std::int32_t count = 7) {
  ByteWriter out;
  const auto scripts = vmad_scripts(count);
  const auto extras = vmad_extras();
  out.raw(scripts);
  out.raw(extras);
  return out.bytes;
}

inline std::vector<std::byte> array_vmad_subrecord() {
  ByteWriter out;
  out.u16(5);
  out.u16(2);
  out.u16(1);
  wstring(out, "ArrayScript");
  out.u8(0);
  out.u16(4);
  int_array_property(out, "Ints", {4, 5, 6});
  string_array_property(out, "Words", {"Alpha", "", "Garden"});
  object_array_property(out, "Targets", {0x805, 0x806});
  struct_array_property(out, "Structs", 1);

  out.u8(0);
  out.u16(0);
  wstring(out, "QF_Arrays");
  out.u8(0);
  out.u16(3);
  int_array_property(out, "FragInts", {9});
  string_array_property(out, "FragWords", {"Stage"});
  object_array_property(out, "FragTargets", {0x807});

  out.u16(1);
  out.u16(0);
  out.u16(5);
  out.u32(0);
  out.u16(0);
  out.u16(2);
  out.u16(1);
  wstring(out, "AliasArrays");
  out.u8(0);
  out.u16(1);
  object_array_property(out, "AliasTargets", {0x808});
  return out.bytes;
}

inline std::vector<std::byte> struct_vmad_subrecord() {
  ByteWriter out;
  out.u16(5);
  out.u16(2);
  out.u16(1);
  wstring(out, "StructScript");
  out.u8(0);
  out.u16(2);
  struct_property(out, "Point", 3);
  int_property(out, "X", 4);
  string_property(out, "Label", "Alpha");
  object_property(out, "Target", 0xFFFF, 0x805);
  struct_array_header(out, "Pairs", 2);
  out.u32(1);
  int_property(out, "Left", 1);
  out.u32(2);
  bool_property(out, "Flag", true);
  float_property(out, "Scale", 2.5f);

  out.u8(0);
  out.u16(0);
  wstring(out, "QF_Structs");
  out.u8(0);
  out.u16(1);
  struct_property(out, "FragPoint", 1);
  int_property(out, "Stage", 9);

  out.u16(1);
  out.u16(0);
  out.u16(5);
  out.u32(0);
  out.u16(0);
  out.u16(2);
  out.u16(1);
  wstring(out, "AliasStructs");
  out.u8(0);
  out.u16(1);
  struct_property(out, "AliasPoint", 1);
  object_property(out, "Target", 5, 0x806);
  return out.bytes;
}

inline std::vector<std::byte> make_quest_plugin_with_vmad(std::uint16_t dnam_flags,
                                                          const std::vector<std::byte>& vmad) {
  ByteWriter out;
  const auto tes4 = begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x900);
  write_subrecord(out, "HEDR", hedr.bytes);
  end_record(out, tes4);

  const auto grup = begin_group(out, "QUST", 0);
  const auto rec = begin_record(out, "QUST", 0, 0x00000800);
  write_subrecord(out, "EDID", std::string_view{"TestQuest\0", 10});
  ByteWriter dnam;
  dnam.u16(dnam_flags);
  dnam.u8(0);
  dnam.u8(0);
  dnam.u32(0);
  dnam.u32(0);
  write_subrecord(out, "DNAM", dnam.bytes);
  write_subrecord(out, "VMAD", vmad);
  end_record(out, rec);
  end_group(out, grup);
  return out.bytes;
}

inline std::vector<std::byte> make_quest_plugin(std::uint16_t dnam_flags, std::int32_t count = 7) {
  return make_quest_plugin_with_vmad(dnam_flags, vmad_subrecord(count));
}

inline fo4::FormKey quest_key() { return fo4::FormKey::parse("000800:Quests.esp"); }

}

// --- package_tree_fixture.hpp ---
namespace fo4::test::packtree {

inline std::vector<std::byte> z(std::string_view text) {
  std::vector<std::byte> out;
  for (const char ch : text) out.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  out.push_back(std::byte{0});
  return out;
}

inline std::vector<std::byte> d(std::uint32_t value) {
  std::vector<std::byte> out(4, std::byte{0});
  std::memcpy(out.data(), &value, 4);
  return out;
}

inline std::vector<std::byte> u8(std::uint8_t value) { return {std::byte{value}}; }

inline void header(ByteWriter& out) {
  const auto tes4 = begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  write_subrecord(out, "HEDR", hedr.bytes);
  end_record(out, tes4);
}

inline void pku(ByteWriter& out, std::uint32_t count, std::uint32_t template_form = 0) {
  ByteWriter body;
  body.u32(count);
  body.u32(template_form);
  body.u32(1);
  write_subrecord(out, "PKCU", body.bytes);
}

inline void prcb(ByteWriter& out, std::uint32_t children) {
  ByteWriter body;
  body.u32(children);
  body.u32(0);
  write_subrecord(out, "PRCB", body.bytes);
}

inline void input_bool(ByteWriter& out) {
  write_subrecord(out, "ANAM", z("Bool"));
  write_subrecord(out, "CNAM", u8(0));
}

inline void input_location_input_id(ByteWriter& out, std::uint32_t target) {
  write_subrecord(out, "ANAM", z("Location"));
  ByteWriter body;
  body.u32(11);
  body.u32(target);
  body.u32(0);
  body.u32(0);
  write_subrecord(out, "PLDT", body.bytes);
}

inline void unam(ByteWriter& out, std::uint8_t id) { write_subrecord(out, "UNAM", u8(id)); }

inline void xnam(ByteWriter& out, std::uint8_t id) { write_subrecord(out, "XNAM", u8(id)); }

inline void leaf(ByteWriter& out, std::string_view procedure, std::initializer_list<std::uint8_t> ids) {
  write_subrecord(out, "ANAM", z("Procedure"));
  write_subrecord(out, "CITC", d(0));
  write_subrecord(out, "PNAM", z(procedure));
  for (const auto id : ids) write_subrecord(out, "PKC2", u8(id));
}

inline void leaf_without_payload(ByteWriter& out, std::string_view procedure) {
  leaf(out, procedure, {});
}

inline void leaf_with_unknown_payload(ByteWriter& out, std::string_view procedure) {
  write_subrecord(out, "ANAM", z("Procedure"));
  write_subrecord(out, "CITC", d(0));
  write_subrecord(out, "PNAM", z(procedure));
  write_subrecord(out, "ZZZZ", std::vector<std::byte>{});
}

inline std::vector<std::byte> plugin() {
  ByteWriter out;
  header(out);
  const auto pack = begin_group(out, "PACK", 0);

  const auto nested = begin_record(out, "PACK", 0, 0x800);
  pku(out, 0);
  write_subrecord(out, "ANAM", z("Sequence"));
  write_subrecord(out, "CITC", d(0));
  prcb(out, 1);
  write_subrecord(out, "ANAM", z("Stacked"));
  write_subrecord(out, "CITC", d(0));
  prcb(out, 2);
  leaf_without_payload(out, "Activate");
  leaf_without_payload(out, "Wander");
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, nested);

  const auto undetermined = begin_record(out, "PACK", 0, 0x801);
  pku(out, 0);
  write_subrecord(out, "ANAM", z("Sequence"));
  write_subrecord(out, "CITC", d(0));
  prcb(out, 2);
  leaf_without_payload(out, "Activate");
  leaf_with_unknown_payload(out, "Wait");
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, undetermined);

  const auto shared = begin_record(out, "PACK", 0, 0x804);
  pku(out, 2);
  input_bool(out);
  input_bool(out);
  unam(out, 1);
  unam(out, 3);
  xnam(out, 4);
  write_subrecord(out, "ANAM", z("Sequence"));
  write_subrecord(out, "CITC", d(0));
  prcb(out, 2);
  leaf(out, "Activate", {1});
  leaf(out, "Wander", {3, 1});
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, shared);

  const auto exclusive = begin_record(out, "PACK", 0, 0x805);
  pku(out, 2);
  input_bool(out);
  input_bool(out);
  unam(out, 7);
  unam(out, 9);
  xnam(out, 11);
  write_subrecord(out, "ANAM", z("Sequence"));
  write_subrecord(out, "CITC", d(0));
  prcb(out, 2);
  leaf(out, "Activate", {7});
  leaf(out, "Wander", {9});
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, exclusive);

  const auto cross_referenced = begin_record(out, "PACK", 0, 0x806);
  pku(out, 2);
  input_location_input_id(out, 7);
  input_bool(out);
  unam(out, 5);
  unam(out, 7);
  write_subrecord(out, "ANAM", z("Sequence"));
  write_subrecord(out, "CITC", d(0));
  prcb(out, 2);
  leaf(out, "Activate", {7});
  leaf(out, "Wander", {5});
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, cross_referenced);

  const auto templated = begin_record(out, "PACK", 0, 0x807);
  pku(out, 0, 0x800);
  write_subrecord(out, "ANAM", z("Sequence"));
  write_subrecord(out, "CITC", d(0));
  prcb(out, 1);
  leaf_without_payload(out, "Activate");
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, templated);

  const auto duplicate_ids = begin_record(out, "PACK", 0, 0x808);
  pku(out, 2);
  input_bool(out);
  input_bool(out);
  unam(out, 1);
  unam(out, 1);
  write_subrecord(out, "ANAM", z("Sequence"));
  write_subrecord(out, "CITC", d(0));
  prcb(out, 1);
  leaf(out, "Activate", {1});
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, duplicate_ids);

  const auto undecodable = begin_record(out, "PACK", 0, 0x803);
  pku(out, 0);
  write_subrecord(out, "ANAM", z("Sequence"));
  write_subrecord(out, "CITC", d(0));
  prcb(out, 2);
  leaf_without_payload(out, "Activate");
  write_subrecord(out, "POBA", std::string_view{});
  end_record(out, undecodable);

  end_group(out, pack);

  const auto misc = begin_group(out, "MISC", 0);
  const auto other = begin_record(out, "MISC", 0, 0x802);
  write_subrecord(out, "EDID", z("Other"));
  end_record(out, other);
  end_group(out, misc);
  return out.bytes;
}

}  // namespace fo4::test::packtree
