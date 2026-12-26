#include "esm_test_helpers.hpp"
#include "esm_dialogue_audio_fixture.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/forms/placed_reference.hpp"
#include "fo4/schema/condition_scopes.hpp"

namespace sec_test_info_copy_new {
namespace {
void write_header(fo4::test::ByteWriter& out, std::initializer_list<std::string_view> masters) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto master : masters) {
    std::vector<std::byte> name;
    name.reserve(master.size() + 1);
    for (const char ch : master) {
      name.push_back(std::byte{static_cast<std::uint8_t>(ch)});
    }
    name.push_back(std::byte{0});
    fo4::test::write_subrecord(out, "MAST", name);
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
}
std::size_t begin_group_raw(fo4::test::ByteWriter& out, std::uint32_t label, fo4::GroupType type) {
  const auto offset = out.size();
  out.sig("GRUP");
  out.u32(0);
  out.u32(label);
  out.i32(static_cast<std::int32_t>(type));
  out.u16(0);
  out.u16(0);
  out.u16(0);
  out.u16(0);
  return offset;
}
void end_group_raw(fo4::test::ByteWriter& out, std::size_t offset) { out.patch_u32(offset + 4, static_cast<std::uint32_t>(out.size() - offset)); }
const fo4::Group* find_group(const fo4::Plugin& plugin, fo4::GroupType type, std::uint32_t label) {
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
void write_info_record(fo4::test::ByteWriter& out, std::uint32_t raw, bool external_pnam, bool explicit_null_pnam, bool pnam_short = false,
                       std::uint32_t local_pnam = 0) {
  const auto info = fo4::test::begin_record(out, "INFO", 0, raw);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"DialogueInfo\0", 13});
  if (pnam_short) {
    const std::vector<std::byte> short_pnam(3);
    fo4::test::write_subrecord(out, "PNAM", short_pnam);
  } else if (external_pnam || explicit_null_pnam || local_pnam != 0) {
    fo4::test::ByteWriter pnam;
    pnam.u32(local_pnam != 0 ? local_pnam : (external_pnam ? 0x00000803u : 0u));
    fo4::test::write_subrecord(out, "PNAM", pnam.bytes);
  }
  fo4::test::ByteWriter sound;
  sound.u32(0x01000810u);
  fo4::test::write_subrecord(out, "SNAM", sound.bytes);
  fo4::test::ByteWriter trda;
  trda.u32(0xFFFFFFFFu);
  trda.u8(1);
  trda.u32(0x01000810u);
  trda.u32(0);
  trda.u32(0);
  trda.u8(0);
  trda.u8(0);
  trda.u8(0);
  fo4::test::write_subrecord(out, "TRDA", trda.bytes);
  fo4::test::end_record(out, info);
}
std::vector<std::byte> nested_info_source(bool external_pnam = false, bool explicit_null_pnam = false, bool duplicate_topic = false,
                                           bool null_topic_label = false, bool wrong_dial_signature = false, bool with_external_predecessor = false,
                                           bool qnam_mismatch = false, bool pnam_short = false, bool duplicate_qnam = false, std::uint32_t local_pnam = 0) {
  fo4::test::ByteWriter out;
  write_header(out, {"Base.esm", "Sound.esm"});
  const auto quest_top = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x00000800u);
  fo4::test::end_record(out, quest);
  const auto quest_children = begin_group_raw( out, 0x00000800u, fo4::GroupType::cell_visible_distant_children);
  const auto dial = fo4::test::begin_record( out, wrong_dial_signature ? "SCEN" : "DIAL", 0, 0x00000801u);
  fo4::test::ByteWriter qnam;
  qnam.u32(qnam_mismatch ? 0x00000899u : 0x00000800u);
  fo4::test::write_subrecord(out, "QNAM", qnam.bytes);
  if (duplicate_qnam) fo4::test::write_subrecord(out, "QNAM", qnam.bytes);
  fo4::test::end_record(out, dial);
  const auto topic = begin_group_raw( out, null_topic_label ? 0u : 0x00000801u, fo4::GroupType::topic_children);
  if (with_external_predecessor) {
    const auto previous = fo4::test::begin_record(out, "INFO", 0, 0x00000803u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"MasterInfo\0", 11});
    fo4::test::end_record(out, previous);
  }
  write_info_record(out, 0x02000802u, external_pnam, explicit_null_pnam, pnam_short, local_pnam);
  end_group_raw(out, topic);
  if (duplicate_topic) {
    const auto duplicate = begin_group_raw( out, 0x00000801u, fo4::GroupType::topic_children);
    end_group_raw(out, duplicate);
  }
  end_group_raw(out, quest_children);
  fo4::test::end_group(out, quest_top);
  return out.bytes;
}
std::vector<std::byte> nested_info_target(bool with_topic, bool with_existing_info, bool with_quest = true, bool with_dial = true,
                                           bool with_external_predecessor = false, bool external_predecessor_wrong_topic = false, bool qnam_mismatch = false) {
  fo4::test::ByteWriter out;
  write_header(out, {"Other.esm", "Base.esm"});
  if (!with_quest) return out.bytes;
  const auto quest_top = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x01000800u);
  fo4::test::end_record(out, quest);
  const auto quest_children = begin_group_raw( out, 0x01000800u, fo4::GroupType::cell_visible_distant_children);
  if (with_dial) {
    const auto dial = fo4::test::begin_record(out, "DIAL", 0, 0x01000801u);
    fo4::test::ByteWriter qnam;
    qnam.u32(qnam_mismatch ? 0x01000899u : 0x01000800u);
    fo4::test::write_subrecord(out, "QNAM", qnam.bytes);
    fo4::test::end_record(out, dial);
  }
  if (with_topic) {
    const auto topic = begin_group_raw( out, 0x01000801u, fo4::GroupType::topic_children);
    if (with_external_predecessor) {
      const auto previous = fo4::test::begin_record(out, "INFO", 0, 0x01000803u);
      fo4::test::write_subrecord(out, "EDID", std::string_view{"MasterInfo\0", 11});
      fo4::test::end_record(out, previous);
    }
    if (with_existing_info) {
      const auto info = fo4::test::begin_record(out, "INFO", 0, 0x02000820u);
      fo4::test::write_subrecord(out, "EDID", std::string_view{"ExistingInfo\0", 13});
      fo4::test::ByteWriter scalar;
      scalar.u32(0x02000842u);
      fo4::test::write_subrecord(out, "NAM0", scalar.bytes);
      fo4::test::end_record(out, info);
    }
    end_group_raw(out, topic);
  }
  if (external_predecessor_wrong_topic) {
    const auto wrong_dial = fo4::test::begin_record(out, "DIAL", 0, 0x01000806u);
    fo4::test::end_record(out, wrong_dial);
    const auto wrong_topic = begin_group_raw( out, 0x01000806u, fo4::GroupType::topic_children);
    const auto previous = fo4::test::begin_record(out, "INFO", 0, 0x01000803u);
    fo4::test::write_subrecord(out, "EDID", std::string_view{"MasterInfo\0", 11});
    fo4::test::end_record(out, previous);
    end_group_raw(out, wrong_topic);
  }
  end_group_raw(out, quest_children);
  fo4::test::end_group(out, quest_top);
  return out.bytes;
}
std::vector<std::byte> same_plugin_info_source(bool with_topic = true, bool duplicate_info = false) {
  fo4::test::ByteWriter out;
  write_header(out, {});
  const auto quest_top = fo4::test::begin_group(out, "QUST", 0);
  const auto quest = fo4::test::begin_record(out, "QUST", 0, 0x00000800u);
  fo4::test::end_record(out, quest);
  const auto quest_children = begin_group_raw( out, 0x00000800u, fo4::GroupType::cell_visible_distant_children);
  const auto dial = fo4::test::begin_record(out, "DIAL", 0, 0x00000801u);
  fo4::test::end_record(out, dial);
  if (with_topic) {
    const auto topic = begin_group_raw( out, 0x00000801u, fo4::GroupType::topic_children);
    const auto first = fo4::test::begin_record(out, "INFO", 0, 0x00000802u);
    fo4::test::end_record(out, first);
    const auto second = fo4::test::begin_record(out, "INFO", 0, 0x00000803u);
    fo4::test::ByteWriter pnam;
    pnam.u32(0x00000802u);
    fo4::test::write_subrecord(out, "PNAM", pnam.bytes);
    fo4::test::end_record(out, second);
    if (duplicate_info) {
      const auto duplicate = fo4::test::begin_record(out, "INFO", 0, 0x00000803u);
      fo4::test::end_record(out, duplicate);
    }
    end_group_raw(out, topic);
  }
  end_group_raw(out, quest_children);
  fo4::test::end_group(out, quest_top);
  return out.bytes;
}
std::vector<fo4::FormKey> direct_info_keys(const fo4::Plugin& plugin, std::uint32_t label) {
  const auto* topic = find_group(plugin, fo4::GroupType::topic_children, label);
  EXPECT_NE(topic, nullptr);
  std::vector<fo4::FormKey> keys;
  if (topic == nullptr) return keys;
  for (const auto& child : topic->children) {
    const auto* record = std::get_if<fo4::Record>(&child);
    if (record != nullptr && record->header.signature == fo4::Signature::from_string("INFO")) { keys.push_back(record->form_key); }
  }
  return keys;
}
const fo4::Subrecord* find_subrecord(const fo4::Record& record, std::string_view signature) {
  for (const auto& subrecord : record.subrecords) { if (subrecord.signature.to_string() == signature) return &subrecord; }
  return nullptr;
}
std::uint32_t read_u32(const fo4::Subrecord& subrecord, std::size_t offset) {
  std::uint32_t value = 0;
  std::memcpy(&value, subrecord.data.data() + offset, sizeof(value));
  return value;
}
}  // namespace
TEST(InfoCopyNew, CopiesFullQuestDialogueContainmentAndRemapsTrda) {
  const auto source = fo4::read_plugin(nested_info_source(), "Source.esp");
  auto target = fo4::read_plugin(nested_info_target(true, true), "Patch.esp");
  const auto source_bytes = fo4::test::original_bytes(source);
  const auto result = fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Source.esp"));
  EXPECT_EQ(result.status, fo4::forms::InfoCopyNewStatus::created);
  EXPECT_EQ(result.new_info, fo4::FormKey::parse("000900:Patch.esp"));
  ASSERT_EQ(target.header.masters.size(), 3u);
  EXPECT_EQ(target.header.masters[0].key.filename(), "Other.esm");
  EXPECT_EQ(target.header.masters[1].key.filename(), "Base.esm");
  EXPECT_EQ(target.header.masters[2].key.filename(), "Sound.esm");
  const auto existing_key = fo4::FormKey::parse("000820:Patch.esp");
  const auto* existing = fo4::find_record(target, existing_key);
  ASSERT_NE(existing, nullptr);
  const auto* existing_scalar = find_subrecord(*existing, "NAM0");
  ASSERT_NE(existing_scalar, nullptr);
  EXPECT_EQ(read_u32(*existing_scalar, 0), 0x02000842u);
  EXPECT_EQ(existing->header.form_id.value(), 0x03000820u);
  const auto* copied = fo4::find_record(target, result.new_info);
  ASSERT_NE(copied, nullptr);
  const auto* copied_trda = find_subrecord(*copied, "TRDA");
  ASSERT_NE(copied_trda, nullptr);
  ASSERT_EQ(copied_trda->data.size(), 20u);
  EXPECT_EQ(read_u32(*copied_trda, 0), 0xFFFFFFFFu);
  EXPECT_EQ(read_u32(*copied_trda, 5), 0x02000810u);
  const auto* copied_sound = find_subrecord(*copied, "SNAM");
  ASSERT_NE(copied_sound, nullptr);
  EXPECT_EQ(read_u32(*copied_sound, 0), 0x02000810u);
  const auto keys = direct_info_keys(target, 0x01000801u);
  ASSERT_EQ(keys.size(), 2u);
  EXPECT_EQ(keys[0], existing_key);
  EXPECT_EQ(keys[1], result.new_info);
  EXPECT_NE(find_group(target, fo4::GroupType::topic_children, 0x01000801u), nullptr);
  EXPECT_EQ(fo4::test::original_bytes(source), source_bytes);
  const auto reread = fo4::read_plugin(fo4::write_plugin(target), "Patch.esp");
  const auto* reread_info = fo4::find_record(reread, result.new_info);
  ASSERT_NE(reread_info, nullptr);
  const auto* reread_trda = find_subrecord(*reread_info, "TRDA");
  ASSERT_NE(reread_trda, nullptr);
  EXPECT_EQ(read_u32(*reread_trda, 0), 0xFFFFFFFFu);
  EXPECT_EQ(read_u32(*reread_trda, 5), 0x02000810u);
}
TEST(InfoCopyNew, FailsWithoutDestinationQuestAndLeavesBytesUnchanged) {
  const auto source = fo4::read_plugin(nested_info_source(), "Source.esp");
  auto target = fo4::read_plugin(nested_info_target(false, false, false), "Patch.esp");
  const auto before = fo4::write_plugin(target);
  const auto result = fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Source.esp"));
  EXPECT_EQ(result.status, fo4::forms::InfoCopyNewStatus::parent_dial_missing);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(InfoCopyNew, ExternalPnamUsesMasterAndLocalTopicHead) {
  const auto source = fo4::read_plugin(nested_info_source(true), "Source.esp");
  auto target = fo4::read_plugin(nested_info_target(true, true), "Patch.esp");
  const auto result = fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Source.esp"));
  EXPECT_EQ(result.status, fo4::forms::InfoCopyNewStatus::created);
  const auto keys = direct_info_keys(target, 0x01000801u);
  ASSERT_EQ(keys.size(), 2u);
  EXPECT_EQ(keys[0], result.new_info);
  EXPECT_EQ(keys[1], fo4::FormKey::parse("000820:Patch.esp"));
  const auto* copied = fo4::find_record(target, result.new_info);
  ASSERT_NE(copied, nullptr);
  const auto* pnam = find_subrecord(*copied, "PNAM");
  ASSERT_NE(pnam, nullptr);
  EXPECT_EQ(read_u32(*pnam, 0), 0x01000803u);
}
TEST(InfoCopyNew, MasterOwnedPnamOverrideUsesPhysicalTopicPredecessor) {
  const auto source = fo4::read_plugin( nested_info_source(true, false, false, false, false, true), "Source.esp");
  auto target = fo4::read_plugin( nested_info_target(true, true, true, true, true), "Patch.esp");
  const auto result = fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Source.esp"));
  EXPECT_EQ(result.status, fo4::forms::InfoCopyNewStatus::created);
  const auto keys = direct_info_keys(target, 0x01000801u);
  ASSERT_EQ(keys.size(), 3u);
  EXPECT_EQ(keys[0], fo4::FormKey::parse("000803:Base.esm"));
  EXPECT_EQ(keys[1], result.new_info);
  EXPECT_EQ(keys[2], fo4::FormKey::parse("000820:Patch.esp"));
  const auto* copied = fo4::find_record(target, result.new_info);
  ASSERT_NE(copied, nullptr);
  const auto* pnam = find_subrecord(*copied, "PNAM");
  ASSERT_NE(pnam, nullptr);
  EXPECT_EQ(read_u32(*pnam, 0), 0x01000803u);
  EXPECT_EQ( fo4::resolve_plugin_form_id( fo4::RawFormId{read_u32(*pnam, 0)}, fo4::plugin_form_id_context(target)), fo4::FormKey::parse("000803:Base.esm"));
}
TEST(InfoCopyNew, FailsWhenMasterOwnedPnamOverrideIsInAnotherTopic) {
  const auto source = fo4::read_plugin(nested_info_source(true), "Source.esp");
  auto target = fo4::read_plugin( nested_info_target(true, true, true, true, false, true), "Patch.esp");
  const auto before = fo4::write_plugin(target);
  EXPECT_THROW( fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Source.esp")), fo4::forms::InfoCopyError);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(InfoCopyNew, SamePluginDuplicateFollowsItsSource) {
  const auto source = fo4::read_plugin(same_plugin_info_source(), "Same.esp");
  auto target = fo4::read_plugin(same_plugin_info_source(), "Same.esp");
  const auto result = fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000803:Same.esp"));
  EXPECT_EQ(result.status, fo4::forms::InfoCopyNewStatus::created);
  EXPECT_EQ(result.new_info, fo4::FormKey::parse("000900:Same.esp"));
  const auto keys = direct_info_keys(target, 0x00000801u);
  ASSERT_EQ(keys.size(), 3u);
  EXPECT_EQ(keys[0], fo4::FormKey::parse("000802:Same.esp"));
  EXPECT_EQ(keys[1], fo4::FormKey::parse("000803:Same.esp"));
  EXPECT_EQ(keys[2], result.new_info);
  const auto reread = fo4::read_plugin(fo4::write_plugin(target), "Same.esp");
  const auto* dial = fo4::find_record(reread, fo4::FormKey::parse("000801:Same.esp"));
  ASSERT_NE(dial, nullptr);
  const auto* count = find_subrecord(*dial, "TIFC");
  ASSERT_NE(count, nullptr);
  EXPECT_EQ(read_u32(*count, 0), 3u);
  const auto* copied = fo4::find_record(target, result.new_info);
  ASSERT_NE(copied, nullptr);
  const auto* pnam = find_subrecord(*copied, "PNAM");
  ASSERT_NE(pnam, nullptr);
  EXPECT_EQ(read_u32(*pnam, 0), 0x00000803u);
}
TEST(InfoCopyNew, SamePluginDuplicateMiddleInfoRepointsSuccessorPnam) {
  const auto source = fo4::read_plugin(same_plugin_info_source(), "Same.esp");
  auto target = fo4::read_plugin(same_plugin_info_source(), "Same.esp");
  const auto result = fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Same.esp"));
  EXPECT_EQ(result.status, fo4::forms::InfoCopyNewStatus::created);
  EXPECT_EQ(result.new_info, fo4::FormKey::parse("000900:Same.esp"));
  const auto keys = direct_info_keys(target, 0x00000801u);
  ASSERT_EQ(keys.size(), 3u);
  EXPECT_EQ(keys[0], fo4::FormKey::parse("000802:Same.esp"));
  EXPECT_EQ(keys[1], result.new_info);
  EXPECT_EQ(keys[2], fo4::FormKey::parse("000803:Same.esp"));
  const auto* copied = fo4::find_record(target, result.new_info);
  ASSERT_NE(copied, nullptr);
  const auto* copied_pnam = find_subrecord(*copied, "PNAM");
  ASSERT_NE(copied_pnam, nullptr);
  EXPECT_EQ(read_u32(*copied_pnam, 0), 0x00000802u);
  const auto* successor = fo4::find_record(target, fo4::FormKey::parse("000803:Same.esp"));
  ASSERT_NE(successor, nullptr);
  const auto* successor_pnam = find_subrecord(*successor, "PNAM");
  ASSERT_NE(successor_pnam, nullptr);
  EXPECT_EQ(read_u32(*successor_pnam, 0), 0x00000900u);
}
TEST(InfoCopyNew, ExplicitNullPnamUsesLocalTopicHead) {
  const auto source = fo4::read_plugin( nested_info_source(false, true), "Source.esp");
  auto target = fo4::read_plugin(nested_info_target(true, true), "Patch.esp");
  const auto result = fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Source.esp"));
  EXPECT_EQ(result.status, fo4::forms::InfoCopyNewStatus::created);
  const auto keys = direct_info_keys(target, 0x01000801u);
  ASSERT_EQ(keys.size(), 2u);
  EXPECT_EQ(keys[0], result.new_info);
  EXPECT_EQ(keys[1], fo4::FormKey::parse("000820:Patch.esp"));
  const auto* copied = fo4::find_record(target, result.new_info);
  ASSERT_NE(copied, nullptr);
  const auto* pnam = find_subrecord(*copied, "PNAM");
  ASSERT_NE(pnam, nullptr);
  EXPECT_EQ(read_u32(*pnam, 0), 0u);
}
TEST(InfoCopyNew, CreatesOnlyMissingTopicChildrenGroup) {
  const auto source = fo4::read_plugin(nested_info_source(), "Source.esp");
  auto target = fo4::read_plugin(nested_info_target(false, false), "Patch.esp");
  const auto result = fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Source.esp"));
  EXPECT_EQ(result.status, fo4::forms::InfoCopyNewStatus::created);
  EXPECT_EQ(direct_info_keys(target, 0x01000801u), std::vector<fo4::FormKey>{result.new_info});
  EXPECT_NE(find_group(target, fo4::GroupType::topic_children, 0x01000801u), nullptr);
}
TEST(InfoCopyNew, CreatesTopicGroupBesideSiblingDialTopicGroup) {
  const auto source = fo4::read_plugin(nested_info_source(), "Source.esp");
  auto target = fo4::read_plugin( nested_info_target(false, false, true, true, false, true), "Patch.esp");
  const auto result = fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Source.esp"));
  EXPECT_EQ(result.status, fo4::forms::InfoCopyNewStatus::created);
  EXPECT_EQ(direct_info_keys(target, 0x01000801u), std::vector<fo4::FormKey>{result.new_info});
  EXPECT_EQ(direct_info_keys(target, 0x01000806u), std::vector<fo4::FormKey>{fo4::FormKey::parse("000803:Base.esm")});
}
TEST(InfoCopyNew, FailsWithoutDestinationDialAndLeavesBytesUnchanged) {
  const auto source = fo4::read_plugin(nested_info_source(), "Source.esp");
  auto target = fo4::read_plugin( nested_info_target(false, false, true, false), "Patch.esp");
  const auto before = fo4::write_plugin(target);
  const auto result = fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Source.esp"));
  EXPECT_EQ(result.status, fo4::forms::InfoCopyNewStatus::parent_dial_missing);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(InfoCopyNew, RejectsAmbiguousTopicChildrenGroup) {
  const auto source = fo4::read_plugin( nested_info_source(false, false, true), "Source.esp");
  auto target = fo4::read_plugin(nested_info_target(true, false), "Patch.esp");
  EXPECT_THROW( fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Source.esp")), fo4::forms::InfoCopyError);
}
TEST(InfoCopyNew, RejectsNullTopicLabel) {
  const auto source = fo4::read_plugin( nested_info_source(false, false, false, true), "Source.esp");
  auto target = fo4::read_plugin(nested_info_target(true, false), "Patch.esp");
  EXPECT_THROW( fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Source.esp")), fo4::forms::InfoCopyError);
}
TEST(InfoCopyNew, RejectsWrongDialogueParentSignature) {
  const auto source = fo4::read_plugin( nested_info_source(false, false, false, false, true), "Source.esp");
  auto target = fo4::read_plugin(nested_info_target(true, false), "Patch.esp");
  EXPECT_THROW( fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Source.esp")), fo4::forms::InfoCopyError);
}
TEST(InfoCopyNew, LeavesDestinationUnchangedWhenLocalPnamFailsAfterGroupCreation) {
  const auto source = fo4::read_plugin(same_plugin_info_source(), "Same.esp");
  auto target = fo4::read_plugin(same_plugin_info_source(false), "Same.esp");
  const auto before = fo4::write_plugin(target);
  EXPECT_THROW( fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000803:Same.esp")), fo4::forms::InfoCopyError);
  EXPECT_EQ(fo4::write_plugin(target), before);
  EXPECT_EQ(find_group(target, fo4::GroupType::topic_children, 0x00000801u), nullptr);
}
TEST(InfoCopyNew, RejectsDuplicateSourceInfoFormKey) {
  const auto source = fo4::read_plugin( same_plugin_info_source(true, true), "Same.esp");
  auto target = fo4::read_plugin(same_plugin_info_source(), "Same.esp");
  const auto before = fo4::write_plugin(target);
  EXPECT_THROW( fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000803:Same.esp")), fo4::forms::PlacedReferenceError);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(InfoCopyNew, RejectsSourceDialQnamThatDisagreesWithQuestParent) {
  const auto source = fo4::read_plugin( nested_info_source(false, false, false, false, false, false, true), "Source.esp");
  auto target = fo4::read_plugin(nested_info_target(true, true), "Patch.esp");
  const auto before = fo4::write_plugin(target);
  EXPECT_THROW( fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Source.esp")), fo4::forms::InfoCopyError);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(InfoCopyNew, RejectsDestinationDialQnamThatDisagreesWithQuestParent) {
  const auto source = fo4::read_plugin(nested_info_source(), "Source.esp");
  auto target = fo4::read_plugin( nested_info_target(true, true, true, true, false, false, true), "Patch.esp");
  const auto before = fo4::write_plugin(target);
  EXPECT_THROW( fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Source.esp")), fo4::forms::InfoCopyError);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(InfoCopyNew, RejectsPnamThatIsNotFourBytes) {
  const auto source = fo4::read_plugin( nested_info_source(false, false, false, false, false, false, false, true), "Source.esp");
  auto target = fo4::read_plugin(nested_info_target(true, true), "Patch.esp");
  const auto before = fo4::write_plugin(target);
  EXPECT_THROW( fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Source.esp")), fo4::forms::InfoCopyError);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(InfoCopyNew, RejectsDuplicateLinkSubrecordInDial) {
  const auto source = fo4::read_plugin( nested_info_source(false, false, false, false, false, false, false, false, true), "Source.esp");
  auto target = fo4::read_plugin(nested_info_target(true, true), "Patch.esp");
  const auto before = fo4::write_plugin(target);
  EXPECT_THROW( fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Source.esp")), fo4::forms::InfoCopyError);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
TEST(InfoCopyNew, RejectsLocalPnamMissingFromSource) {
  const auto source = fo4::read_plugin( nested_info_source(false, false, false, false, false, false, false, false, false, 0x02000899u), "Source.esp");
  auto target = fo4::read_plugin(nested_info_target(true, true), "Patch.esp");
  const auto before = fo4::write_plugin(target);
  EXPECT_THROW( fo4::forms::copy_info_as_new( target, source, fo4::FormKey::parse("000802:Source.esp")), fo4::forms::InfoCopyError);
  EXPECT_EQ(fo4::write_plugin(target), before);
}
}  // namespace sec_test_info_copy_new

namespace sec_test_scene_phase_edit {
namespace {
using namespace fo4::test::dialogue;
using Group = fo4::SubrecordGroupMutationStatus;
using Scalar = fo4::ScalarMutationStatus;
using Sub = std::pair<std::string, Bytes>;
std::vector<Sub> snapshot(const fo4::Plugin& plugin, std::uint32_t local) {
  std::vector<Sub> out;
  const auto* record = fo4::find_record(plugin, key(local));
  if (record == nullptr) return out;
  for (const auto& subrecord : record->subrecords) { out.emplace_back(subrecord.signature.to_string(), subrecord.data); }
  return out;
}
std::size_t count_of(const Order& names, const char* signature) { return static_cast<std::size_t>(std::count(names.begin(), names.end(), signature)); }
std::size_t last_index_of(const Order& names, const char* signature) {
  std::size_t found = names.size();
  for (std::size_t at = 0; at < names.size(); ++at) { if (names[at] == signature) found = at; }
  return found;
}
std::size_t first_index_of(const Order& names, const char* signature) {
  const auto found = std::find(names.begin(), names.end(), signature);
  return found == names.end() ? names.size() : static_cast<std::size_t>(std::distance(names.begin(), found));
}
std::size_t phase_count(const fo4::Plugin& plugin, std::uint32_t local = k_scene) {
  return fo4::scene_group_count(plugin, key(local), fo4::ScenePart::phase).value_or(9999);
}
}
TEST(ScenePhaseEdit, InsertingAPhaseKeepsEveryOtherGroupAndReadsBack) {
  auto plugin = read(build());
  EXPECT_EQ(fo4::insert_scene_phase(plugin, key(k_scene), 1, "Middle"), Group::updated);
  const auto reloaded = reload(plugin);
  EXPECT_EQ(phase_count(reloaded), 3u);
  EXPECT_EQ(fo4::scene_group_count(reloaded, key(k_scene), fo4::ScenePart::actor), 2u);
  EXPECT_EQ(fo4::scene_group_count(reloaded, key(k_scene), fo4::ScenePart::action), 3u);
  const auto names = order(reloaded, k_scene);
  EXPECT_EQ(count_of(names, "HNAM"), 6u);
  EXPECT_EQ(count_of(names, "NEXT"), 6u);
  EXPECT_EQ(count_of(names, "WNAM"), 3u);
  const SavedEnvironment saved(reloaded);
  const auto scene = fo4::env::decode_scene(saved.env(), saved.record(k_scene));
  ASSERT_EQ(scene.phases.size(), 3u);
  ASSERT_TRUE(scene.phases[0].name.has_value());
  EXPECT_EQ(*scene.phases[0].name, "Start");
  ASSERT_TRUE(scene.phases[1].name.has_value());
  EXPECT_EQ(*scene.phases[1].name, "Middle");
  EXPECT_EQ(scene.phases[1].editor_width, 350u);
  EXPECT_FALSE(scene.phases[1].flags.has_value());
  EXPECT_FALSE(scene.phases[1].quest_stages.has_value());
  ASSERT_TRUE(scene.phases[2].name.has_value());
  EXPECT_EQ(*scene.phases[2].name, "");
  EXPECT_EQ(scene.actors.size(), 2u);
  EXPECT_EQ(scene.actions.size(), 3u);
}
TEST(ScenePhaseEdit, APhaseAppendedLastLandsBeforeTheActors) {
  auto plugin = read(build());
  EXPECT_EQ(fo4::insert_scene_phase(plugin, key(k_scene), phase_count(plugin), "End"), Group::updated);
  const auto names = order(plugin, k_scene);
  const auto actors = first_index_of(names, "ALID");
  const auto actions = first_index_of(names, "ANAM");
  ASSERT_LT(actors, names.size());
  ASSERT_LT(actions, names.size());
  EXPECT_LT(last_index_of(names, "HNAM"), actors);
  EXPECT_LT(last_index_of(names, "NEXT"), actors);
  EXPECT_EQ(count_of(names, "HNAM"), 6u);
  const auto reloaded = reload(plugin);
  EXPECT_EQ(fo4::scene_group_count(reloaded, key(k_scene), fo4::ScenePart::actor), 2u);
  EXPECT_EQ(fo4::scene_group_count(reloaded, key(k_scene), fo4::ScenePart::action), 3u);
  const SavedEnvironment saved(reloaded);
  const auto scene = fo4::env::decode_scene(saved.env(), saved.record(k_scene));
  ASSERT_EQ(scene.phases.size(), 3u);
  ASSERT_TRUE(scene.phases[2].name.has_value());
  EXPECT_EQ(*scene.phases[2].name, "End");
}
TEST(ScenePhaseEdit, RemovingAnUnreferencedPhaseErasesExactlyItsOwnSubrecords) {
  auto plugin = read(build());
  EXPECT_EQ(fo4::set_scene_scalar(plugin, key(k_scene), "SCEN\\Action\\StartPhase", 1, "0"), Scalar::updated);
  EXPECT_EQ(fo4::set_scene_scalar(plugin, key(k_scene), "SCEN\\Action\\EndPhase", 0, "0"), Scalar::updated);
  EXPECT_EQ(fo4::set_scene_scalar(plugin, key(k_scene), "SCEN\\Action\\EndPhase", 2, "0"), Scalar::updated);
  const auto before = snapshot(plugin, k_scene);
  ASSERT_GT(before.size(), 4u);
  std::vector<std::size_t> markers;
  for (std::size_t at = 0; at < before.size(); ++at) { if (before[at].first == "HNAM") markers.push_back(at); }
  ASSERT_EQ(markers.size(), 4u);
  const auto open = markers[2];
  const auto first_close = markers[3];
  const auto removed = first_close - open + 1;
  EXPECT_EQ(before[open].second.size(), 0u);
  EXPECT_EQ(before[open + 1].first, "NAM0");
  EXPECT_EQ(before[open + 1].second, zstr(""));
  EXPECT_EQ(before[first_close].second.size(), 0u);
  EXPECT_EQ(fo4::remove_scene_phase(plugin, key(k_scene), 1), Group::updated);
  const auto after = snapshot(reload(plugin), k_scene);
  ASSERT_EQ(after.size(), before.size() - removed);
  for (std::size_t at = 0; at < open; ++at) { EXPECT_EQ(after[at], before[at]) << at; }
  for (std::size_t at = open; at < after.size(); ++at) { EXPECT_EQ(after[at], before[at + removed]) << at; }
  const auto reloaded = reload(plugin);
  EXPECT_EQ(phase_count(reloaded), 1u);
  EXPECT_EQ(count_of(order(reloaded, k_scene), "NEXT"), 2u);
  EXPECT_EQ(fo4::scene_group_count(reloaded, key(k_scene), fo4::ScenePart::actor), 2u);
  EXPECT_EQ(fo4::scene_group_count(reloaded, key(k_scene), fo4::ScenePart::action), 3u);
}
TEST(ScenePhaseEdit, RemovingAReferencedPhaseRefusesAndChangesNoByte) {
  auto plugin = read(build());
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW(static_cast<void>(fo4::remove_scene_phase(plugin, key(k_scene), 0)), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(ScenePhaseEdit, InsertingAPhaseShiftsEveryActionPhaseReference) {
  auto plugin = read(build());
  EXPECT_EQ(fo4::insert_scene_phase(plugin, key(k_scene), 1, "Middle"), Group::updated);
  const auto reloaded = reload(plugin);
  const SavedEnvironment saved(reloaded);
  const auto scene = fo4::env::decode_scene(saved.env(), saved.record(k_scene));
  ASSERT_EQ(scene.phases.size(), 3u);
  ASSERT_EQ(scene.actions.size(), 3u);
  EXPECT_EQ(scene.actions[0].start_phase, 0u);
  EXPECT_EQ(scene.actions[0].end_phase, 2u);
  EXPECT_EQ(scene.actions[1].start_phase, 2u);
  EXPECT_FALSE(scene.actions[1].end_phase.has_value());
  EXPECT_EQ(scene.actions[2].start_phase, 0u);
  EXPECT_EQ(scene.actions[2].end_phase, 2u);
}
TEST(ScenePhaseEdit, MovingAPhaseRemapsEveryActionPhaseReference) {
  auto plugin = read(build());
  EXPECT_EQ(fo4::move_scene_phase(plugin, key(k_scene), 0, 1), Group::updated);
  const auto reloaded = reload(plugin);
  const SavedEnvironment saved(reloaded);
  const auto scene = fo4::env::decode_scene(saved.env(), saved.record(k_scene));
  ASSERT_EQ(scene.phases.size(), 2u);
  ASSERT_TRUE(scene.phases[0].name.has_value());
  EXPECT_EQ(*scene.phases[0].name, "");
  ASSERT_TRUE(scene.phases[1].name.has_value());
  EXPECT_EQ(*scene.phases[1].name, "Start");
  ASSERT_EQ(scene.actions.size(), 3u);
  EXPECT_EQ(scene.actions[0].start_phase, 1u);
  EXPECT_EQ(scene.actions[0].end_phase, 0u);
  EXPECT_EQ(scene.actions[1].start_phase, 0u);
  EXPECT_EQ(scene.actions[2].start_phase, 1u);
  EXPECT_EQ(scene.actions[2].end_phase, 0u);
  EXPECT_EQ(fo4::move_scene_phase(plugin, key(k_scene), 0, 1), Group::updated);
  EXPECT_EQ(fo4::move_scene_phase(plugin, key(k_scene), 1, 1), fo4::SubrecordGroupMutationStatus::unchanged);
  EXPECT_EQ(fo4::move_scene_phase(plugin, key(k_scene), 2, 0), fo4::SubrecordGroupMutationStatus::index_out_of_range);
}
TEST(ScenePhaseEdit, APhaseEditRefusesAnActionReferenceTheSceneCannotFollow) {
  auto plugin = read(build());
  fo4::visit_records(plugin, [&](fo4::Record& record) {
    if (record.form_key != key(k_scene)) return;
    for (auto& sub : record.subrecords) {
      if (sub.signature != sig("ENAM")) continue;
      sub.data = words({7});
    }
    record.original_range.clear();
    plugin.original_range.clear();
  });
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW(static_cast<void>(fo4::insert_scene_phase(plugin, key(k_scene), 1, "Middle")), fo4::schema::ScalarError);
  EXPECT_THROW(static_cast<void>(fo4::move_scene_phase(plugin, key(k_scene), 0, 1)), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(ScenePhaseEdit, PhaseNamesAreSettableAndIdempotent) {
  auto plugin = read(build());
  EXPECT_EQ(fo4::set_scene_phase_name(plugin, key(k_scene), 0, "Opening"), Scalar::updated);
  EXPECT_EQ(fo4::set_scene_phase_name(plugin, key(k_scene), 0, "Opening"), Scalar::unchanged);
  EXPECT_EQ(fo4::set_scene_phase_name(plugin, key(k_scene), 2, "Ghost"), Scalar::subrecord_missing);
  EXPECT_EQ(fo4::set_scene_phase_name(plugin, key(0x8FF), 0, "Ghost"), Scalar::record_missing);
  const auto reloaded = reload(plugin);
  const SavedEnvironment saved(reloaded);
  const auto scene = fo4::env::decode_scene(saved.env(), saved.record(k_scene));
  ASSERT_EQ(scene.phases.size(), 2u);
  ASSERT_TRUE(scene.phases[0].name.has_value());
  EXPECT_EQ(*scene.phases[0].name, "Opening");
  ASSERT_TRUE(scene.phases[1].name.has_value());
  EXPECT_EQ(*scene.phases[1].name, "");
  EXPECT_EQ(scene.actions.size(), 3u);
}
TEST(ScenePhaseEdit, RefusalsChangeNoByteAndForeignRecordsThrow) {
  auto plugin = read(build());
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::insert_scene_phase(plugin, key(k_scene), 3, "TooFar"), Group::index_out_of_range);
  EXPECT_EQ(fo4::insert_scene_phase(plugin, key(0x8FF), 0, "Ghost"), Group::record_missing);
  EXPECT_EQ(fo4::remove_scene_phase(plugin, key(k_scene), 2), Group::index_out_of_range);
  EXPECT_EQ(fo4::remove_scene_phase(plugin, key(0x8FF), 0), Group::record_missing);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
  EXPECT_THROW(static_cast<void>(fo4::insert_scene_phase(plugin, key(k_quest), 0, "Outside")), fo4::schema::ScalarError);
  EXPECT_THROW(static_cast<void>(fo4::remove_scene_phase(plugin, key(k_quest), 0)), fo4::schema::ScalarError);
  EXPECT_THROW(static_cast<void>(fo4::set_scene_phase_name(plugin, key(k_quest), 0, "Outside")), fo4::schema::ScalarError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
// Detects: phase condition edits must preserve other phases and the scene root through save and reload.
TEST(ScenePhaseEdit, ScopedConditionsStayInTheirOwnWindows) {
  auto plugin = read(build());
  fo4::visit_records(plugin, [&](fo4::Record& record) {
    if (record.form_key != key(k_scene)) return;
    auto parent = record.subrecords.size();
    for (std::size_t at = record.subrecords.size(); at-- > 0;) {
      if (record.subrecords[at].signature != sig("PNAM")) continue;
      parent = at;
      break;
    }
    ASSERT_NE(parent, record.subrecords.size());
    record.subrecords.insert(record.subrecords.begin() + static_cast<std::ptrdiff_t>(parent), fo4::Subrecord{sig("ZZZZ"), words({0x1234}), false});
    record.original_range.clear(); plugin.original_range.clear();
  });
  const auto unaffected = [&](const fo4::Plugin& source) {
    const auto all = snapshot(source, k_scene);
    std::vector<Sub> out;
    int phase = -1, section = 0;
    bool inside = false;
    for (const auto& sub : all) {
      if (sub.first == "HNAM") { inside = !inside; if (inside) { ++phase; section = 0; } }
      else if (inside && sub.first == "NEXT") ++section;
      const bool edited_window = inside && ((phase == 0 && section <= 1) || (phase == 1 && section == 1));
      if (edited_window && (sub.first == "CTDA" || sub.first == "CIS1" || sub.first == "CIS2")) continue;
      out.push_back(sub);
    }
    return out;
  };
  const auto baseline = unaffected(plugin);
  ASSERT_TRUE(std::any_of(baseline.begin(), baseline.end(), [](const auto& sub) {
    return sub.first == "ZZZZ" && sub.second == words({0x1234});
  }));
  const auto start = fo4::schema::scoped_condition_path(sig("SCEN"), "Phases[0].Start Conditions");
  const auto completion = fo4::schema::scoped_condition_path(sig("SCEN"), "Phases[1].Completion Conditions");
  ASSERT_TRUE(start.has_value());
  ASSERT_TRUE(completion.has_value());
  fo4::CtdaCondition first; first.function = 7;
  fo4::CtdaCondition second; second.function = 8;
  fo4::CtdaCondition replacement; replacement.function = 9;
  const std::vector<fo4::CtdaCondition> first_list{first}, second_list{second}, replacement_list{replacement};
  using Status = fo4::schema::ScopedConditionStatus;
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions(plugin, key(k_scene), start->descriptor, 0, first_list), Status::updated);
  EXPECT_EQ(unaffected(plugin), baseline);
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions(plugin, key(k_scene), start->descriptor, 0, replacement_list), Status::updated);
  EXPECT_EQ(unaffected(plugin), baseline);
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions(plugin, key(k_scene), completion->descriptor, 0, second_list), Status::updated);
  EXPECT_EQ(unaffected(plugin), baseline);
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions(plugin, key(k_scene), completion->descriptor, 0, {}), Status::updated);
  EXPECT_EQ(unaffected(plugin), baseline);
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions(plugin, key(k_scene), completion->descriptor, 1, second_list), Status::updated);
  EXPECT_EQ(unaffected(plugin), baseline);
  const auto reread = reload(plugin);
  EXPECT_EQ(unaffected(reread), baseline);
  const auto* record = fo4::find_record(reread, key(k_scene));
  ASSERT_NE(record, nullptr);
  const auto start_first = fo4::schema::read_scoped_conditions(*record, start->descriptor, 0);
  const auto start_second = fo4::schema::read_scoped_conditions(*record, start->descriptor, 1);
  const auto end_first = fo4::schema::read_scoped_conditions(*record, completion->descriptor, 0);
  const auto end_second = fo4::schema::read_scoped_conditions(*record, completion->descriptor, 1);
  ASSERT_TRUE(start_first.ok); ASSERT_EQ(start_first.conditions.size(), 1u); EXPECT_EQ(start_first.conditions[0].function, 9u);
  ASSERT_TRUE(start_second.ok); ASSERT_EQ(start_second.conditions.size(), 1u); EXPECT_EQ(start_second.conditions[0].function, 14u);
  ASSERT_TRUE(end_first.ok); EXPECT_TRUE(end_first.conditions.empty());
  ASSERT_TRUE(end_second.ok); ASSERT_EQ(end_second.conditions.size(), 1u); EXPECT_EQ(end_second.conditions[0].function, 8u);
  const auto root = fo4::schema::read_root_conditions(*record);
  ASSERT_TRUE(root.ok); ASSERT_EQ(root.conditions.size(), 1u); EXPECT_EQ(root.conditions[0].function, 14u);
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions(plugin, key(k_scene), start->descriptor, 2, first_list), Status::container_index_out_of_range);
}
// Detects: malformed markers or unknown bytes in a phase window must not be moved by condition editing.
TEST(ScenePhaseEdit, ScopedConditionsRefuseMalformedAndUnknownWindows) {
  for (const int kind : {0, 1, 2}) {
    auto plugin = read(build());
    fo4::visit_records(plugin, [&](fo4::Record& record) {
      if (record.form_key != key(k_scene)) return;
      auto first = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& sub) { return sub.signature == sig("NEXT"); });
      ASSERT_NE(first, record.subrecords.end());
      if (kind == 1) record.subrecords.erase(first);
      else if (kind == 2) record.subrecords.insert(first, fo4::Subrecord{sig("CIS1"), zstr("orphan"), false});
      else record.subrecords.insert(first, fo4::Subrecord{sig("ZZZZ"), words({9}), false});
      record.original_range.clear(); plugin.original_range.clear();
    });
    const auto scope = fo4::schema::scoped_condition_path(sig("SCEN"), "Phases[0].Start Conditions");
    ASSERT_TRUE(scope.has_value());
    const auto before = fo4::write_plugin(plugin);
    fo4::CtdaCondition condition; condition.function = 7;
    EXPECT_EQ(fo4::schema::set_record_scoped_conditions(plugin, key(k_scene), scope->descriptor, 0,
              std::vector<fo4::CtdaCondition>{condition}), fo4::schema::ScopedConditionStatus::alias_structure_invalid);
    EXPECT_EQ(fo4::write_plugin(plugin), before);
  }
}
// Detects: the native scoped editor must preserve nonzero CTDA padding supplied by its caller.
TEST(ScenePhaseEdit, ScopedConditionsPreserveNativePadding) {
  auto plugin = read(build());
  fo4::visit_records(plugin, [&](fo4::Record& record) {
    if (record.form_key != key(k_scene)) return;
    auto at = std::find_if(record.subrecords.begin(), record.subrecords.end(), [](const auto& sub) { return sub.signature == sig("CTDA"); });
    ASSERT_NE(at, record.subrecords.end());
    at->data[1] = std::byte{0x7f};
    record.original_range.clear(); plugin.original_range.clear();
  });
  const auto scope = fo4::schema::scoped_condition_path(sig("SCEN"), "Phases[1].Start Conditions");
  ASSERT_TRUE(scope.has_value());
  const auto* record = fo4::find_record(plugin, key(k_scene)); ASSERT_NE(record, nullptr);
  auto read_result = fo4::schema::read_scoped_conditions(*record, scope->descriptor, 1);
  ASSERT_TRUE(read_result.ok); ASSERT_EQ(read_result.conditions.size(), 1u);
  read_result.conditions[0].function = 42;
  EXPECT_EQ(fo4::schema::set_record_scoped_conditions(plugin, key(k_scene), scope->descriptor, 1,
            read_result.conditions), fo4::schema::ScopedConditionStatus::updated);
  const auto reloaded = reload(plugin);
  const auto* saved = fo4::find_record(reloaded, key(k_scene)); ASSERT_NE(saved, nullptr);
  const auto result = fo4::schema::read_scoped_conditions(*saved, scope->descriptor, 1);
  ASSERT_TRUE(result.ok); ASSERT_EQ(result.conditions.size(), 1u);
  EXPECT_EQ(result.conditions[0].function, 42u);
  EXPECT_EQ(result.conditions[0].padding[0], std::byte{0x7f});
}
// Detects: phase-condition editing must not claim to validate required phase names or editor widths.
TEST(ScenePhaseEdit, ScopedConditionsDoNotValidateOtherRequiredPhaseMembers) {
  for (const auto* missing : {"NAM0", "WNAM"}) {
    auto plugin = read(build());
    fo4::visit_records(plugin, [&](fo4::Record& record) {
      if (record.form_key != key(k_scene)) return;
      auto at = std::find_if(record.subrecords.begin(), record.subrecords.end(), [&](const auto& sub) { return sub.signature == sig(missing); });
      ASSERT_NE(at, record.subrecords.end());
      record.subrecords.erase(at);
      record.original_range.clear(); plugin.original_range.clear();
    });
    const auto scope = fo4::schema::scoped_condition_path(sig("SCEN"), "Phases[0].Start Conditions");
    ASSERT_TRUE(scope.has_value());
    fo4::CtdaCondition value; value.function = 7;
    EXPECT_EQ(fo4::schema::set_record_scoped_conditions(plugin, key(k_scene), scope->descriptor, 0,
              std::vector<fo4::CtdaCondition>{value}), fo4::schema::ScopedConditionStatus::updated);
  }
}
}  // namespace sec_test_scene_phase_edit
