#pragma once
#include "esm_test_helpers.hpp"
#include "fo4/forms/dialogue.hpp"
#include "fo4/schema/ctda.hpp"
#include "fo4/schema/preflight.hpp"
#include <functional>
#include <variant>

namespace test_dialogue_authoring_shared {
inline void write_header(fo4::test::ByteWriter& out, std::initializer_list<std::string_view> masters, std::uint32_t tes4_flags = 0) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", tes4_flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto master : masters) {
    const std::string name = std::string(master) + '\0';
    fo4::test::write_subrecord(out, "MAST", std::string_view{name});
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
}
inline std::size_t begin_group_raw(fo4::test::ByteWriter& out, std::uint32_t label, fo4::GroupType type) {
  const auto header = out.size();
  out.sig("GRUP");
  out.u32(0);
  out.u32(label);
  out.i32(static_cast<std::int32_t>(type));
  out.u16(0);
  out.u16(0);
  out.u16(0);
  out.u16(0);
  return header;
}
inline void end_group_raw(fo4::test::ByteWriter& out, std::size_t header) { out.patch_u32(header + 4, static_cast<std::uint32_t>(out.size() - header)); }
inline void write_node(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t raw) {
  const auto node = fo4::test::begin_record(out, signature, 0, raw);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Node\0", 5});
  fo4::test::end_record(out, node);
}
inline void one_topic(fo4::test::ByteWriter& out) { write_node(out, "DIAL", 0x00000801u); }
inline void topic_pair_and_scene(fo4::test::ByteWriter& out) {
  write_node(out, "DIAL", 0x00000801u);
  const auto topic = begin_group_raw(out, 0x00000801u, fo4::GroupType::topic_children);
  write_node(out, "INFO", 0x00000802u);
  end_group_raw(out, topic);
  write_node(out, "SCEN", 0x00000804u);
}
std::vector<std::byte> quest_plugin(std::initializer_list<std::string_view> masters, bool with_quest,
                                    const std::function<void(fo4::test::ByteWriter&)>& quest_children = {}, std::uint32_t tes4_flags = 0) {
  fo4::test::ByteWriter out;
  write_header(out, masters, tes4_flags);
  if (!with_quest) return out.bytes;
  const auto quest_top = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x00000800u);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Quest\0", 6});
  fo4::test::end_record(out, quest);
  if (quest_children) {
    const auto children = begin_group_raw(out, 0x00000800u, fo4::GroupType::quest_children);
    quest_children(out);
    end_group_raw(out, children);
  }
  fo4::test::end_group(out, quest_top);
  return out.bytes;
}
inline std::vector<std::byte> two_quest_plugin() {
  fo4::test::ByteWriter out;
  write_header(out, {});
  for (const auto raw : {0x00000800u, 0x00000801u}) {
    const auto quest_top = fo4::test::begin_group(out, "QUST", 0);
    const auto quest = fo4::test::begin_record(out, "QUST", 0, raw);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"Quest\0", 6});
    fo4::test::end_record(out, quest);
    fo4::test::end_group(out, quest_top);
  }
  return out.bytes;
}
inline fo4::FormKey quest_key() { return fo4::FormKey::parse("000800:Q.esp"); }
inline fo4::forms::DialogueBranchSpec branch_spec() {
  return {.editor_id = "RadicleBranch"};
}
inline fo4::forms::DialogueTopicSpec topic_spec() {
  fo4::forms::DialogueTopicSpec spec;
  spec.editor_id = "RadicleTopic";
  spec.name = "Hello";
  return spec;
}
inline fo4::forms::DialogueInfoSpec info_spec() {
  fo4::forms::DialogueInfoSpec spec;
  fo4::forms::DialogueResponseSpec response;
  response.text = "Hello";
  spec.responses.push_back(response);
  return spec;
}
inline fo4::forms::DialogueInfoSpec stage_info_spec(std::optional<std::uint16_t> begin, std::optional<std::uint16_t> end) {
  auto spec = info_spec();
  spec.set_stage_on_begin = begin;
  spec.set_stage_on_end = end;
  return spec;
}
inline std::vector<std::byte> stage_pair(std::uint16_t begin, std::uint16_t end) {
  std::vector<std::byte> out(4);
  std::memcpy(out.data(), &begin, sizeof(begin));
  std::memcpy(out.data() + sizeof(begin), &end, sizeof(end));
  return out;
}
inline const fo4::Group* find_group(const fo4::Plugin& plugin, fo4::GroupType type, std::uint32_t label) {
  const fo4::Group* found = nullptr;
  const auto visit = [&](const auto& self, const fo4::Group& group) -> void {
    if (group.header.group_type == static_cast<std::int32_t>(type) && group.header.label_as_u32() == label) {
      EXPECT_EQ(found, nullptr);
      found = &group;
    }
    for (const auto& child : group.children) {
      if (const auto* nested = std::get_if<fo4::Group>(&child); nested != nullptr) { self(self, *nested); }
    }
  };
  for (const auto& group : plugin.groups) visit(visit, group);
  return found;
}
inline std::vector<std::string> top_labels(const fo4::Plugin& plugin) {
  std::vector<std::string> labels;
  for (const auto& group : plugin.groups) labels.push_back(group.header.top_label().to_string());
  return labels;
}
inline std::vector<std::string> child_tags(const fo4::Group& group) {
  std::vector<std::string> tags;
  for (const auto& child : group.children) {
    if (const auto* record = std::get_if<fo4::Record>(&child); record != nullptr) {
      tags.push_back(record->header.signature.to_string());
    } else { tags.push_back("GRUP" + std::to_string(std::get<fo4::Group>(child).header.group_type)); }
  }
  return tags;
}
inline fo4::FormKey child_key(const fo4::Group& group, std::size_t index) {
  const auto* record = std::get_if<fo4::Record>(&group.children.at(index));
  return record != nullptr ? record->form_key : fo4::FormKey{};
}
inline const fo4::Subrecord* find_subrecord(const fo4::Record& record, std::string_view signature) {
  for (const auto& subrecord : record.subrecords) { if (subrecord.signature.to_string() == signature) return &subrecord; }
  return nullptr;
}
inline std::uint32_t read_u32(const fo4::Subrecord& subrecord) {
  std::uint32_t value = 0;
  std::memcpy(&value, subrecord.data.data(), sizeof(value));
  return value;
}
inline std::optional<std::uint32_t> u32_of(const fo4::Record& record, std::string_view signature) {
  const auto* subrecord = find_subrecord(record, signature);
  if (subrecord == nullptr || subrecord->data.size() < sizeof(std::uint32_t)) return std::nullopt;
  return read_u32(*subrecord);
}
inline std::string text_of(const fo4::Subrecord& subrecord) {
  std::string text;
  for (const auto byte : subrecord.data) {
    if (byte == std::byte{0}) break;
    text.push_back(static_cast<char>(byte));
  }
  return text;
}
inline std::vector<std::string> sub_tags(const fo4::Record& record) {
  std::vector<std::string> tags;
  for (const auto& subrecord : record.subrecords) tags.push_back(subrecord.signature.to_string());
  return tags;
}
inline std::vector<std::pair<std::string, std::vector<std::byte>>> subrecords_of(const fo4::Record& record) {
  std::vector<std::pair<std::string, std::vector<std::byte>>> out;
  for (const auto& subrecord : record.subrecords) { out.emplace_back(subrecord.signature.to_string(), subrecord.data); }
  return out;
}
inline void rich_info(fo4::test::ByteWriter& out) {
  const auto info = fo4::test::begin_record(out, "INFO", 0, 0x00000802u);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Rich\0", 5});
  fo4::test::write_subrecord(out, "ENAM", std::string_view{"\x01\x00\x05\x00", 4});
  fo4::test::write_subrecord(out, "TPIC", std::string_view{"\x01\x08\x00\x00", 4});
  fo4::test::write_subrecord(out, "PNAM", std::string_view{"\0\0\0\0", 4});
  fo4::test::write_subrecord(out, "DNAM", std::string_view{"\x07\x00", 2});
  fo4::test::write_subrecord(out, "GNAM", std::string_view{"\x09\x00\x00\x00", 4});
  fo4::test::write_subrecord(out, "IOVR", std::string_view{"\x0a\x00\x00\x00", 4});
  fo4::test::write_subrecord(out, "TRDA", std::string(20, '\0'));
  fo4::test::write_subrecord(out, "NAM1", std::string_view{"Old text\0", 9});
  fo4::test::write_subrecord(out, "NAM2", std::string_view{"\0", 1});
  fo4::test::write_subrecord(out, "NAM3", std::string_view{"Alternate\0", 10});
  fo4::test::write_subrecord(out, "NAM4", std::string_view{"Lip\0", 4});
  fo4::test::write_subrecord(out, "SNAM", std::string(4, '\0'));
  fo4::test::write_subrecord(out, "LNAM", std::string(4, '\0'));
  fo4::test::write_subrecord(out, "TNAM", std::string_view{"\x05\x00", 2});
  fo4::test::write_subrecord(out, "SRAF", std::string(4, '\0'));
  fo4::test::write_subrecord(out, "WZMD", std::string_view{});
  const auto old_condition = fo4::serialize_ctda_condition(fo4::CtdaCondition{});
  fo4::test::write_subrecord(out, "CTDA", std::span<const std::byte>{old_condition});
  fo4::test::write_subrecord(out, "NAM0", std::string_view{"\0", 1});
  fo4::test::write_subrecord(out, "INAM", std::string_view{"\x01\x00\x00\x00", 4});
  fo4::test::end_record(out, info);
}
inline void response_info(fo4::test::ByteWriter& out, bool duplicate, bool short_trda) {
  const auto info = fo4::test::begin_record(out, "INFO", 0, 0x00000802u);
  fo4::test::write_subrecord(out, "ENAM", std::string(4, '\0'));
  fo4::test::write_subrecord(out, "PNAM", std::string(4, '\0'));
  std::string trda(short_trda ? 5 : 20, '\0');
  trda[4] = 1;
  fo4::test::write_subrecord(out, "TRDA", trda);
  fo4::test::write_subrecord(out, "NAM1", std::string_view{"\x78\x56\x34\x12", 4});
  fo4::test::write_subrecord(out, "NAM2", std::string_view{"\0", 1});
  if (duplicate) {
    fo4::test::write_subrecord(out, "TRDA", trda);
    fo4::test::write_subrecord(out, "NAM1", std::string_view{"\x21\x43\x65\x07", 4});
  }
  fo4::test::end_record(out, info);
}
inline void localized_response_info(fo4::test::ByteWriter& out) { response_info(out, false, false); }
inline void duplicate_response_info(fo4::test::ByteWriter& out) { response_info(out, true, false); }
inline void short_response_info(fo4::test::ByteWriter& out) { response_info(out, false, true); }
inline void bare_info(fo4::test::ByteWriter& out) {
  const auto info = fo4::test::begin_record(out, "INFO", 0, 0x00000802u);
  fo4::test::write_subrecord(out, "ENAM", std::string_view{"\x01\x00\x05\x00", 4});
  fo4::test::write_subrecord(out, "PNAM", std::string_view{"\0\0\0\0", 4});
  fo4::test::write_subrecord(out, "RNAM", std::string_view{"\0", 1});
  fo4::test::write_subrecord(out, "NAM0", std::string_view{"\0", 1});
  fo4::test::write_subrecord(out, "INAM", std::string_view{"\x01\x00\x00\x00", 4});
  fo4::test::end_record(out, info);
}
inline void inam_info(fo4::test::ByteWriter& out) {
  const auto info = fo4::test::begin_record(out, "INFO", 0, 0x00000802u);
  fo4::test::write_subrecord(out, "ENAM", std::string_view{"\x01\x00\x05\x00", 4});
  fo4::test::write_subrecord(out, "PNAM", std::string_view{"\0\0\0\0", 4});
  fo4::test::write_subrecord(out, "INAM", std::string_view{"\x01\x00\x00\x00", 4});
  fo4::test::end_record(out, info);
}
std::function<void(fo4::test::ByteWriter&)> topic_with(void (*info)(fo4::test::ByteWriter&)) {
  return [info](fo4::test::ByteWriter& out) {
    write_node(out, "DIAL", 0x00000801u);
    const auto topic = begin_group_raw(out, 0x00000801u, fo4::GroupType::topic_children);
    info(out);
    end_group_raw(out, topic);
  };
}
}  // namespace test_dialogue_authoring_shared
