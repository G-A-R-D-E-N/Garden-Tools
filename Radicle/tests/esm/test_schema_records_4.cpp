#include "esm_test_helpers.hpp"
#include "fo4/plugin/field_access.hpp"
#include "fo4/schema/record_constraints.hpp"
#include "esm_record_schema_fixture.hpp"

namespace sec_test_formlink_lists {
namespace {
std::vector<std::byte> plugin_with_race_hair_colors(bool malformed_second = false) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 4, 0x804, 1.0f, 0, 131);
  const auto color_group = fo4::test::begin_group(out, "CLFM", 0);
  auto color = fo4::test::begin_record(out, "CLFM", 0, 0x00000800, 131);
  fo4::test::end_record(out, color);
  color = fo4::test::begin_record(out, "CLFM", 0, 0x00000801, 131);
  fo4::test::end_record(out, color);
  fo4::test::end_group(out, color_group);
  const auto npc_group = fo4::test::begin_group(out, "NPC_", 0);
  const auto npc = fo4::test::begin_record(out, "NPC_", 0, 0x00000802, 131);
  fo4::test::end_record(out, npc);
  fo4::test::end_group(out, npc_group);
  const auto race_group = fo4::test::begin_group(out, "RACE", 0);
  const auto race = fo4::test::begin_record(out, "RACE", 0, 0x00000803, 131);
  fo4::test::ByteWriter first;
  first.u32(0x00000800);
  fo4::test::write_subrecord(out, "AHCM", first.bytes);
  if (malformed_second) {
    const std::vector<std::byte> malformed{std::byte{0x01}, std::byte{0x02}};
    fo4::test::write_subrecord(out, "AHCM", malformed);
  } else {
    fo4::test::ByteWriter second;
    second.u32(0x00000800);
    fo4::test::write_subrecord(out, "AHCM", second.bytes);
  }
  fo4::test::end_record(out, race);
  fo4::test::end_group(out, race_group);
  return out.bytes;
}
std::uint32_t nth_raw(const fo4::Record& record, std::string_view signature, std::size_t wanted) {
  const auto sig = fo4::Signature::from_string(signature);
  std::size_t ordinal = 0;
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != sig) continue;
    if (ordinal++ != wanted) continue;
    EXPECT_EQ(subrecord.data.size(), 4u);
    if (subrecord.data.size() != 4) return 0;
    std::uint32_t raw = 0;
    std::memcpy(&raw, subrecord.data.data(), sizeof(raw));
    return raw;
  }
  ADD_FAILURE() << "missing requested subrecord ordinal";
  return 0;
}
std::size_t count_subrecords(const fo4::Record& record, std::string_view signature) {
  const auto sig = fo4::Signature::from_string(signature);
  std::size_t count = 0;
  for (const auto& subrecord : record.subrecords) { if (subrecord.signature == sig) ++count; }
  return count;
}
std::size_t index_of(const fo4::Record& record, std::string_view signature) {
  const auto sig = fo4::Signature::from_string(signature);
  for (std::size_t i = 0; i < record.subrecords.size(); ++i) { if (record.subrecords[i].signature == sig) return i; }
  ADD_FAILURE() << "missing requested subrecord";
  return record.subrecords.size();
}
std::vector<std::byte> plugin_with_race_sibling(std::string_view sibling_signature, std::uint32_t sibling_value) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 4, 0x804, 1.0f, 0, 131);
  const auto color_group = fo4::test::begin_group(out, "CLFM", 0);
  auto color = fo4::test::begin_record(out, "CLFM", 0, 0x00000800, 131);
  fo4::test::end_record(out, color);
  color = fo4::test::begin_record(out, "CLFM", 0, 0x00000801, 131);
  fo4::test::end_record(out, color);
  fo4::test::end_group(out, color_group);
  const auto npc_group = fo4::test::begin_group(out, "NPC_", 0);
  const auto npc = fo4::test::begin_record(out, "NPC_", 0, 0x00000802, 131);
  fo4::test::end_record(out, npc);
  fo4::test::end_group(out, npc_group);
  const auto race_group = fo4::test::begin_group(out, "RACE", 0);
  const auto race = fo4::test::begin_record(out, "RACE", 0, 0x00000803, 131);
  fo4::test::ByteWriter link;
  link.u32(sibling_value);
  fo4::test::write_subrecord(out, sibling_signature, link.bytes);
  fo4::test::end_record(out, race);
  fo4::test::end_group(out, race_group);
  return out.bytes;
}
std::vector<std::byte> plugin_with_door_destinations(const std::vector<std::uint32_t>& links) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x801, 1.0f, 0, 131);
  const auto cell_group = fo4::test::begin_group(out, "CELL", 0);
  for (std::uint32_t id = 0x00000800; id <= 0x00000804; ++id) {
    const auto cell = fo4::test::begin_record(out, "CELL", 0, id, 131);
    fo4::test::end_record(out, cell);
  }
  fo4::test::end_group(out, cell_group);
  const auto door_group = fo4::test::begin_group(out, "DOOR", 0);
  const auto door = fo4::test::begin_record(out, "DOOR", 0, 0x00000805, 131);
  for (const auto link : links) {
    fo4::test::ByteWriter destination;
    destination.u32(link);
    fo4::test::write_subrecord(out, "TNAM", destination.bytes);
  }
  fo4::test::end_record(out, door);
  fo4::test::end_group(out, door_group);
  return out.bytes;
}
std::vector<std::byte> plugin_with_otft_items(const std::vector<std::uint32_t>& items) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 1, 0x801, 1.0f, 0, 131);
  const auto armo_group = fo4::test::begin_group(out, "ARMO", 0);
  for (std::uint32_t id = 0x00000800; id <= 0x00000804; ++id) {
    const auto armo = fo4::test::begin_record(out, "ARMO", 0, id, 131);
    fo4::test::end_record(out, armo);
  }
  fo4::test::end_group(out, armo_group);
  const auto otft_group = fo4::test::begin_group(out, "OTFT", 0);
  const auto otft = fo4::test::begin_record(out, "OTFT", 0, 0x00000805, 131);
  fo4::test::ByteWriter payload;
  for (const auto item : items) payload.u32(item);
  fo4::test::write_subrecord(out, "INAM", payload.bytes);
  fo4::test::end_record(out, otft);
  fo4::test::end_group(out, otft_group);
  return out.bytes;
}
std::uint32_t nth_packed(const fo4::Record& record, std::string_view signature, std::size_t wanted) {
  const auto sig = fo4::Signature::from_string(signature);
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != sig) continue;
    EXPECT_EQ(subrecord.data.size() % 4, 0u);
    EXPECT_LT(wanted * 4 + 4, subrecord.data.size() + 1);
    std::uint32_t raw = 0;
    std::memcpy(&raw, subrecord.data.data() + wanted * 4, sizeof(raw));
    return raw;
  }
  ADD_FAILURE() << "missing packed list subrecord";
  return 0;
}
}
TEST(FormLinkListSchema, ParsesGeneratedIndexedRaceHeadPath) {
  const auto parsed = fo4::schema::indexed_formlink_list_path("RACE\\MaleHairColors[12]");
  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ(parsed->descriptor.record, fo4::Signature::from_string("RACE"));
  EXPECT_EQ(parsed->descriptor.subrecord, fo4::Signature::from_string("AHCM"));
  EXPECT_EQ(parsed->index, 12u);
  ASSERT_EQ(fo4::schema::formlink_list_targets(parsed->descriptor).size(), 1u);
  EXPECT_EQ(fo4::schema::formlink_list_targets(parsed->descriptor)[0], fo4::Signature::from_string("CLFM"));
  EXPECT_TRUE(parsed->descriptor.can_insert);
}
TEST(FormLinkListSchema, RejectsMalformedOrUnknownIndexedPaths) {
  EXPECT_FALSE(fo4::schema::indexed_formlink_list_path( "RACE\\MaleHairColors[]").has_value());
  EXPECT_FALSE(fo4::schema::indexed_formlink_list_path( "RACE\\MaleHairColors[-1]").has_value());
  EXPECT_FALSE(fo4::schema::indexed_formlink_list_path( "RACE\\Unknown[0]").has_value());
}
TEST(FormLinkListMutation, ReplacesOnlyRequestedExistingElement) {
  auto plugin = fo4::read_plugin( plugin_with_race_hair_colors(), "HeadLists.esp");
  const auto race_key = fo4::FormKey::parse("000803:HeadLists.esp");
  const auto new_color = fo4::FormKey::parse("000801:HeadLists.esp");
  const auto parsed = fo4::schema::indexed_formlink_list_path("RACE\\MaleHairColors[1]");
  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ( fo4::schema::set_record_formlink_list_element( plugin, race_key, parsed->descriptor, parsed->index, new_color),
      fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "HeadLists.esp");
  const auto* race = fo4::find_record(reread, race_key);
  ASSERT_NE(race, nullptr);
  EXPECT_EQ(nth_raw(*race, "AHCM", 0), 0x00000800u);
  EXPECT_EQ(nth_raw(*race, "AHCM", 1), 0x00000801u);
}
TEST(FormLinkListMutation, InsertsUsingExistingNeighborsWithoutTouchingThem) {
  auto plugin = fo4::read_plugin( plugin_with_race_hair_colors(), "HeadLists.esp");
  const auto race_key = fo4::FormKey::parse("000803:HeadLists.esp");
  const auto new_color = fo4::FormKey::parse("000801:HeadLists.esp");
  const auto descriptor = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("RACE"), "RACE\\MaleHairColors");
  ASSERT_TRUE(descriptor.has_value());
  EXPECT_EQ( fo4::schema::insert_record_formlink_list_element( plugin, race_key, *descriptor, 1, new_color), fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "HeadLists.esp");
  const auto* race = fo4::find_record(reread, race_key);
  ASSERT_NE(race, nullptr);
  ASSERT_EQ(count_subrecords(*race, "AHCM"), 3u);
  EXPECT_EQ(nth_raw(*race, "AHCM", 0), 0x00000800u);
  EXPECT_EQ(nth_raw(*race, "AHCM", 1), 0x00000801u);
  EXPECT_EQ(nth_raw(*race, "AHCM", 2), 0x00000800u);
}
TEST(FormLinkListMutation, AppendsUsingLastExistingNeighbor) {
  auto plugin = fo4::read_plugin( plugin_with_race_hair_colors(), "HeadLists.esp");
  const auto race_key = fo4::FormKey::parse("000803:HeadLists.esp");
  const auto new_color = fo4::FormKey::parse("000801:HeadLists.esp");
  const auto descriptor = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("RACE"), "RACE\\MaleHairColors");
  ASSERT_TRUE(descriptor.has_value());
  EXPECT_EQ( fo4::schema::insert_record_formlink_list_element( plugin, race_key, *descriptor, 2, new_color), fo4::schema::FormLinkListMutationStatus::updated);
  const auto* race = fo4::find_record(plugin, race_key);
  ASSERT_NE(race, nullptr);
  ASSERT_EQ(count_subrecords(*race, "AHCM"), 3u);
  EXPECT_EQ(nth_raw(*race, "AHCM", 2), 0x00000801u);
}
TEST(FormLinkListMutation, RemovesOnlyRequestedElement) {
  auto plugin = fo4::read_plugin( plugin_with_race_hair_colors(), "HeadLists.esp");
  const auto race_key = fo4::FormKey::parse("000803:HeadLists.esp");
  const auto descriptor = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("RACE"), "RACE\\MaleHairColors");
  ASSERT_TRUE(descriptor.has_value());
  EXPECT_EQ( fo4::schema::remove_record_formlink_list_element( plugin, race_key, *descriptor, 0), fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "HeadLists.esp");
  const auto* race = fo4::find_record(reread, race_key);
  ASSERT_NE(race, nullptr);
  ASSERT_EQ(count_subrecords(*race, "AHCM"), 1u);
  EXPECT_EQ(nth_raw(*race, "AHCM", 0), 0x00000800u);
}
TEST(FormLinkListMutation, EmptyListInsertionFailsClosedWithoutSchemaAnchor) {
  auto plugin = fo4::read_plugin( plugin_with_race_hair_colors(), "HeadLists.esp");
  const auto race_key = fo4::FormKey::parse("000803:HeadLists.esp");
  const auto color = fo4::FormKey::parse("000801:HeadLists.esp");
  const auto descriptor = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("RACE"), "RACE\\MaleHairColors");
  ASSERT_TRUE(descriptor.has_value());
  ASSERT_EQ( fo4::schema::remove_record_formlink_list_element( plugin, race_key, *descriptor, 1), fo4::schema::FormLinkListMutationStatus::updated);
  ASSERT_EQ( fo4::schema::remove_record_formlink_list_element( plugin, race_key, *descriptor, 0), fo4::schema::FormLinkListMutationStatus::updated);
  EXPECT_EQ( fo4::schema::insert_record_formlink_list_element( plugin, race_key, *descriptor, 0, color),
      fo4::schema::FormLinkListMutationStatus::insertion_boundary_unavailable);
}
TEST(FormLinkListMutation, InsertsFirstEmptyElementAfterPrecedingSibling) {
  auto plugin = fo4::read_plugin( plugin_with_race_sibling("RPRM", 0x00000802), "HeadLists.esp");
  const auto race_key = fo4::FormKey::parse("000803:HeadLists.esp");
  const auto color = fo4::FormKey::parse("000800:HeadLists.esp");
  const auto descriptor = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("RACE"), "RACE\\MaleHairColors");
  ASSERT_TRUE(descriptor.has_value());
  EXPECT_EQ( fo4::schema::insert_record_formlink_list_element( plugin, race_key, *descriptor, 0, color), fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "HeadLists.esp");
  const auto* race = fo4::find_record(reread, race_key);
  ASSERT_NE(race, nullptr);
  ASSERT_EQ(count_subrecords(*race, "AHCM"), 1u);
  EXPECT_EQ(nth_raw(*race, "AHCM", 0), 0x00000800u);
  EXPECT_EQ(index_of(*race, "AHCM"), index_of(*race, "RPRM") + 1);
}
TEST(FormLinkListMutation, InsertsFirstEmptyElementBeforeFollowingSibling) {
  auto plugin = fo4::read_plugin( plugin_with_race_sibling("FTSM", 0x00000801), "HeadLists.esp");
  const auto race_key = fo4::FormKey::parse("000803:HeadLists.esp");
  const auto color = fo4::FormKey::parse("000800:HeadLists.esp");
  const auto descriptor = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("RACE"), "RACE\\MaleHairColors");
  ASSERT_TRUE(descriptor.has_value());
  EXPECT_EQ( fo4::schema::insert_record_formlink_list_element( plugin, race_key, *descriptor, 0, color), fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "HeadLists.esp");
  const auto* race = fo4::find_record(reread, race_key);
  ASSERT_NE(race, nullptr);
  ASSERT_EQ(count_subrecords(*race, "AHCM"), 1u);
  EXPECT_EQ(nth_raw(*race, "AHCM", 0), 0x00000800u);
  EXPECT_EQ(index_of(*race, "AHCM") + 1, index_of(*race, "FTSM"));
}
TEST(FormLinkListMutation, RejectsWrongLocalTargetType) {
  auto plugin = fo4::read_plugin( plugin_with_race_hair_colors(), "HeadLists.esp");
  const auto race_key = fo4::FormKey::parse("000803:HeadLists.esp");
  const auto npc = fo4::FormKey::parse("000802:HeadLists.esp");
  const auto parsed = fo4::schema::indexed_formlink_list_path("RACE\\MaleHairColors[0]");
  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ( fo4::schema::set_record_formlink_list_element( plugin, race_key, parsed->descriptor, parsed->index, npc),
      fo4::schema::FormLinkListMutationStatus::target_type_mismatch);
}
TEST(FormLinkListMutation, RefusesOutOfRangeInsteadOfInserting) {
  auto plugin = fo4::read_plugin( plugin_with_race_hair_colors(), "HeadLists.esp");
  const auto race_key = fo4::FormKey::parse("000803:HeadLists.esp");
  const auto color = fo4::FormKey::parse("000801:HeadLists.esp");
  const auto parsed = fo4::schema::indexed_formlink_list_path("RACE\\MaleHairColors[2]");
  ASSERT_TRUE(parsed.has_value());
  EXPECT_EQ( fo4::schema::set_record_formlink_list_element( plugin, race_key, parsed->descriptor, parsed->index, color),
      fo4::schema::FormLinkListMutationStatus::index_out_of_range);
}
TEST(FormLinkListMutation, MalformedExistingElementFailsClosed) {
  auto plugin = fo4::read_plugin( plugin_with_race_hair_colors(true), "HeadLists.esp");
  const auto race_key = fo4::FormKey::parse("000803:HeadLists.esp");
  const auto color = fo4::FormKey::parse("000801:HeadLists.esp");
  const auto parsed = fo4::schema::indexed_formlink_list_path("RACE\\MaleHairColors[1]");
  ASSERT_TRUE(parsed.has_value());
  EXPECT_THROW( static_cast<void>(fo4::schema::set_record_formlink_list_element( plugin, race_key, parsed->descriptor, parsed->index, color)),
      fo4::schema::FormLinkListError);
  EXPECT_THROW( static_cast<void>(fo4::schema::insert_record_formlink_list_element( plugin, race_key, parsed->descriptor, 1, color)),
      fo4::schema::FormLinkListError);
  EXPECT_THROW( static_cast<void>(fo4::schema::remove_record_formlink_list_element( plugin, race_key, parsed->descriptor, 0)), fo4::schema::FormLinkListError);
}
TEST(FormLinkListRead, PreservesStoredOrderAndRefusesMalformedOrWrongRecord) {
  auto plugin = fo4::read_plugin(plugin_with_race_hair_colors(), "HeadLists.esp");
  const auto parsed = fo4::schema::indexed_formlink_list_path("RACE\\MaleHairColors[0]");
  ASSERT_TRUE(parsed.has_value());
  const auto key = fo4::FormKey::parse("000803:HeadLists.esp");
  const auto values = fo4::schema::record_formlink_list_values(plugin, key, parsed->descriptor);
  ASSERT_TRUE(values.has_value());
  ASSERT_EQ(values->size(), 2u);
  EXPECT_EQ((*values)[0], fo4::FormKey::parse("000800:HeadLists.esp"));
  EXPECT_EQ((*values)[1], fo4::FormKey::parse("000800:HeadLists.esp"));
  EXPECT_FALSE(fo4::schema::record_formlink_list_values( plugin, fo4::FormKey::parse("000900:HeadLists.esp"), parsed->descriptor));
  EXPECT_THROW(fo4::schema::record_formlink_list_values(
      plugin, fo4::FormKey::parse("000800:HeadLists.esp"), parsed->descriptor), fo4::schema::FormLinkListError);
  const auto malformed = fo4::read_plugin(plugin_with_race_hair_colors(true), "HeadLists.esp");
  EXPECT_THROW(fo4::schema::record_formlink_list_values(malformed, key, parsed->descriptor), fo4::schema::FormLinkListError);
}
namespace {
std::vector<std::byte> plugin_with_mgef_counter_effects(std::size_t data_size = 22) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 3, 0x804, 1.0f, 0, 131);
  const auto group = fo4::test::begin_group(out, "MGEF", 0);
  auto first = fo4::test::begin_record(out, "MGEF", 0, 0x00000800, 131);
  fo4::test::end_record(out, first);
  auto second = fo4::test::begin_record(out, "MGEF", 0, 0x00000801, 131);
  fo4::test::end_record(out, second);
  const auto host = fo4::test::begin_record(out, "MGEF", 0, 0x00000802, 131);
  std::vector<std::byte> data(data_size, std::byte{0});
  if (data_size >= 22) data[20] = std::byte{2};
  fo4::test::write_subrecord(out, "DATA", data);
  fo4::test::ByteWriter entry;
  entry.u32(0x00000800);
  fo4::test::write_subrecord(out, "ESCE", entry.bytes);
  entry = fo4::test::ByteWriter{};
  entry.u32(0x00000801);
  fo4::test::write_subrecord(out, "ESCE", entry.bytes);
  fo4::test::end_record(out, host);
  fo4::test::end_group(out, group);
  return out.bytes;
}
std::uint16_t data_u16(const fo4::Record& record, std::size_t offset) {
  const auto data = fo4::Signature::from_string("DATA");
  for (const auto& subrecord : record.subrecords) {
    if (subrecord.signature != data) continue;
    if (subrecord.data.size() < offset + 2) break;
    std::uint16_t value = 0;
    std::memcpy(&value, subrecord.data.data() + offset, sizeof(value));
    return value;
  }
  ADD_FAILURE() << "missing DATA long enough for the counter";
  return 0;
}
}  // namespace
TEST(FormLinkListSchema, SortedListsCarryTheXEditSortFlag) {
  const auto door = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("DOOR"), "DOOR\\RandomTeleportDestinations");
  ASSERT_TRUE(door.has_value());
  EXPECT_TRUE(door->sorted);
  const auto otft = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("OTFT"), "OTFT\\Items");
  ASSERT_TRUE(otft.has_value());
  EXPECT_TRUE(otft->sorted);
  const auto counter_effects = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("MGEF"), "MGEF\\CounterEffects");
  ASSERT_TRUE(counter_effects.has_value());
  EXPECT_TRUE(counter_effects->sorted);
  const auto hair_colors = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("RACE"), "RACE\\MaleHairColors");
  ASSERT_TRUE(hair_colors.has_value());
  EXPECT_FALSE(hair_colors->sorted);
}
TEST(FormLinkListMutation, SortedListsPlaceTheNewFormIdAtItsValueNotTheCallerIndex) {
// Constraint: Regression: D-25 inserts landed at the caller's index even for xEdit's
  // sorted arrays. A caller asking for index 0 with a high FormID must still get
// Constraint: ascending FormID order, for both per-subrecord and packed storage.
  const auto door_key = fo4::FormKey::parse("000805:Sorted.esp");
  const auto door = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("DOOR"), "DOOR\\RandomTeleportDestinations");
  ASSERT_TRUE(door.has_value());
  auto plugin = fo4::read_plugin( plugin_with_door_destinations({0x00000800, 0x00000804}), "Sorted.esp");
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, door_key, *door, 0, fo4::FormKey::parse("000801:Sorted.esp")),
            fo4::schema::FormLinkListMutationStatus::updated);
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Sorted.esp");
  auto* record = fo4::find_record(reread, door_key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(nth_raw(*record, "TNAM", 0), 0x00000800u);
  EXPECT_EQ(nth_raw(*record, "TNAM", 1), 0x00000801u);
  EXPECT_EQ(nth_raw(*record, "TNAM", 2), 0x00000804u);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, door_key, *door, 0, fo4::FormKey::parse("000803:Sorted.esp")),
            fo4::schema::FormLinkListMutationStatus::updated);
  reread = fo4::read_plugin(fo4::write_plugin(plugin), "Sorted.esp");
  record = fo4::find_record(reread, door_key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(nth_raw(*record, "TNAM", 0), 0x00000800u);
  EXPECT_EQ(nth_raw(*record, "TNAM", 1), 0x00000801u);
  EXPECT_EQ(nth_raw(*record, "TNAM", 2), 0x00000803u);
  EXPECT_EQ(nth_raw(*record, "TNAM", 3), 0x00000804u);
  const auto otft_key = fo4::FormKey::parse("000805:Sorted.esp");
  const auto otft = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("OTFT"), "OTFT\\Items");
  ASSERT_TRUE(otft.has_value());
  auto packed = fo4::read_plugin( plugin_with_otft_items({0x00000800, 0x00000802}), "Sorted.esp");
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( packed, otft_key, *otft, 0, fo4::FormKey::parse("000801:Sorted.esp")),
            fo4::schema::FormLinkListMutationStatus::updated);
  auto packed_reread = fo4::read_plugin(fo4::write_plugin(packed), "Sorted.esp");
  record = fo4::find_record(packed_reread, otft_key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(nth_packed(*record, "INAM", 0), 0x00000800u);
  EXPECT_EQ(nth_packed(*record, "INAM", 1), 0x00000801u);
  EXPECT_EQ(nth_packed(*record, "INAM", 2), 0x00000802u);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( packed, otft_key, *otft, 0, fo4::FormKey::parse("000804:Sorted.esp")),
            fo4::schema::FormLinkListMutationStatus::updated);
  packed_reread = fo4::read_plugin(fo4::write_plugin(packed), "Sorted.esp");
  record = fo4::find_record(packed_reread, otft_key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(nth_packed(*record, "INAM", 0), 0x00000800u);
  EXPECT_EQ(nth_packed(*record, "INAM", 1), 0x00000801u);
  EXPECT_EQ(nth_packed(*record, "INAM", 2), 0x00000802u);
  EXPECT_EQ(nth_packed(*record, "INAM", 3), 0x00000804u);
}
TEST(FormLinkListMutation, ReplacingSortedEntriesKeepsEncodedFormIdsInOrder) {
  const auto key = fo4::FormKey::parse("000805:Sorted.esp");
  const auto door = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("DOOR"), "DOOR\\RandomTeleportDestinations");
  const auto otft = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("OTFT"), "OTFT\\Items");
  ASSERT_TRUE(door.has_value());
  ASSERT_TRUE(otft.has_value());
  auto repeated = fo4::read_plugin( plugin_with_door_destinations({0x800, 0x802, 0x804}), "Sorted.esp");
  auto packed = fo4::read_plugin( plugin_with_otft_items({0x800, 0x802, 0x804}), "Sorted.esp");
  for (const auto& [plugin, descriptor] :
       {std::pair{&repeated, &*door}, std::pair{&packed, &*otft}}) {
    EXPECT_EQ(fo4::schema::set_record_formlink_list_element( *plugin, key, *descriptor, 0, fo4::FormKey::parse("000803:Sorted.esp")),
              fo4::schema::FormLinkListMutationStatus::updated);
    EXPECT_EQ(fo4::schema::set_record_formlink_list_element( *plugin, key, *descriptor, 2, fo4::FormKey::parse("000801:Sorted.esp")),
              fo4::schema::FormLinkListMutationStatus::updated);
  }
  const auto repeated_reread = fo4::read_plugin(fo4::write_plugin(repeated), "Sorted.esp");
  const auto packed_reread = fo4::read_plugin(fo4::write_plugin(packed), "Sorted.esp");
  const auto* repeated_record = fo4::find_record(repeated_reread, key);
  const auto* packed_record = fo4::find_record(packed_reread, key);
  ASSERT_NE(repeated_record, nullptr);
  ASSERT_NE(packed_record, nullptr);
  for (std::size_t i = 0; i < 3; ++i) {
    const std::uint32_t expected[] = {0x801, 0x802, 0x803};
    EXPECT_EQ(nth_raw(*repeated_record, "TNAM", i), expected[i]);
    EXPECT_EQ(nth_packed(*packed_record, "INAM", i), expected[i]);
  }
}
TEST(FormLinkListMutation, MaintainsTheCounterStoredInsideAnotherSubrecord) {
  auto plugin = fo4::read_plugin(plugin_with_mgef_counter_effects(), "CounterEffects.esp");
  const auto host_key = fo4::FormKey::parse("000802:CounterEffects.esp");
  const auto first = fo4::FormKey::parse("000800:CounterEffects.esp");
  const auto descriptor = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("MGEF"), "MGEF\\CounterEffects");
  ASSERT_TRUE(descriptor.has_value());
  EXPECT_EQ(descriptor->counter.to_string(), "DATA");
  EXPECT_EQ(descriptor->counter_offset, 20u);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, host_key, *descriptor, 2, first), fo4::schema::FormLinkListMutationStatus::updated);
  auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "CounterEffects.esp");
  const auto* host = fo4::find_record(reread, host_key);
  ASSERT_NE(host, nullptr);
  ASSERT_EQ(count_subrecords(*host, "ESCE"), 3u);
  EXPECT_EQ(data_u16(*host, 20), 3u);
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, host_key, *descriptor, 0), fo4::schema::FormLinkListMutationStatus::updated);
  reread = fo4::read_plugin(fo4::write_plugin(plugin), "CounterEffects.esp");
  host = fo4::find_record(reread, host_key);
  ASSERT_NE(host, nullptr);
  ASSERT_EQ(count_subrecords(*host, "ESCE"), 2u);
  EXPECT_EQ(data_u16(*host, 20), 2u);
  EXPECT_EQ(fo4::schema::clear_record_formlink_list(plugin, host_key, *descriptor), fo4::schema::FormLinkListMutationStatus::updated);
  reread = fo4::read_plugin(fo4::write_plugin(plugin), "CounterEffects.esp");
  host = fo4::find_record(reread, host_key);
  ASSERT_NE(host, nullptr);
  EXPECT_EQ(count_subrecords(*host, "ESCE"), 0u);
  EXPECT_EQ(count_subrecords(*host, "DATA"), 1u);
  EXPECT_EQ(data_u16(*host, 20), 0u);
}
TEST(FormLinkListMutation, RefusesACounterSubrecordTooShortForTheCount) {
  auto plugin = fo4::read_plugin(plugin_with_mgef_counter_effects(8), "CounterEffects.esp");
  const auto host_key = fo4::FormKey::parse("000802:CounterEffects.esp");
  const auto first = fo4::FormKey::parse("000800:CounterEffects.esp");
  const auto descriptor = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("MGEF"), "MGEF\\CounterEffects");
  ASSERT_TRUE(descriptor.has_value());
  const auto before = fo4::write_plugin(plugin);
  EXPECT_THROW(fo4::schema::insert_record_formlink_list_element( plugin, host_key, *descriptor, 2, first), fo4::schema::FormLinkListError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(FormLinkListMutation, LeavesThePluginUnchangedAfterAFailedRemoveClearOrRejectedEdit) {
  const auto host_key = fo4::FormKey::parse("000802:CounterEffects.esp");
  const auto first = fo4::FormKey::parse("000800:CounterEffects.esp");
  const auto descriptor = fo4::schema::formlink_list_descriptor( fo4::Signature::from_string("MGEF"), "MGEF\\CounterEffects");
  ASSERT_TRUE(descriptor.has_value());
  auto short_counter = fo4::read_plugin(plugin_with_mgef_counter_effects(8), "CounterEffects.esp");
  const auto short_before = fo4::write_plugin(short_counter);
  EXPECT_THROW(fo4::schema::remove_record_formlink_list_element( short_counter, host_key, *descriptor, 0), fo4::schema::FormLinkListError);
  EXPECT_EQ(fo4::write_plugin(short_counter), short_before);
  EXPECT_THROW(fo4::schema::clear_record_formlink_list(short_counter, host_key, *descriptor), fo4::schema::FormLinkListError);
  EXPECT_EQ(fo4::write_plugin(short_counter), short_before);
  auto plugin = fo4::read_plugin(plugin_with_mgef_counter_effects(), "CounterEffects.esp");
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, host_key, *descriptor, 9, first),
            fo4::schema::FormLinkListMutationStatus::index_out_of_range);
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, host_key, *descriptor, 9), fo4::schema::FormLinkListMutationStatus::index_out_of_range);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
}  // namespace sec_test_formlink_lists

namespace sec_test_wp9_list_rows {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter; using fo4::test::esm::u32_bytes;
namespace {
Bytes u8_bytes(std::uint8_t value) {
  ByteWriter out;
  out.u8(value);
  return out.bytes;
}
Bytes snapshot_multiplier(std::uint32_t category, float multiplier) {
  ByteWriter out;
  out.u32(category);
  out.f32(multiplier);
  return out.bytes;
}
Bytes u32_words(std::initializer_list<std::uint32_t> values) {
  ByteWriter out;
  for (const auto value : values) out.u32(value);
  return out.bytes;
}
void add_record(ByteWriter& out, std::string_view signature, std::uint32_t local, std::initializer_list<std::pair<std::string_view, Bytes>> subrecords) {
  const auto group = fo4::test::begin_group(out, signature, 0);
  const auto record = fo4::test::begin_record(out, signature, 0, 0x02000000u | local);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Radicle\0", 8});
  for (const auto& [subrecord, data] : subrecords) { fo4::test::write_subrecord(out, subrecord, data); }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
}
ByteWriter make_plugin() {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm", "Objects.esp"}, 4, 0x900, 1.0f, 0);
  add_record(out, "CPTH", 0xA01, {{"SNAM", u32_bytes(0x00000A10)}, {"SNAM", u32_bytes(0x00000A11)}});
  add_record(out, "DOOR", 0xA02, {{"TNAM", u32_bytes(0x00000A20)}, {"TNAM", u32_bytes(0x00000A21)}});
  add_record(out, "EQUP", 0xA03, {{"PNAM", u32_words({0x00000A30, 0x00000A31, 0x00000A32})}, {"DATA", u32_bytes(0)}});
  add_record(out, "EQUP", 0xA05, {{"DATA", u32_bytes(0)}});
  add_record(out, "LVSP", 0xA04, {{"OBND", Bytes(12)}, {"LVLD", u8_bytes(5)}, {"LVLM", u8_bytes(0)}, {"LVLF", u8_bytes(1)}, {"LLCT", u8_bytes(0)}});
  add_record(out, "OTFT", 0xB01, {{"INAM", u32_words({0x00000B40, 0x00000B41})}});
  add_record(out, "COLL", 0xB02, {{"DESC", u32_bytes(0)}, {"BNAM", u32_bytes(7)}, {"FNAM", Bytes{std::byte{16}, std::byte{32}, std::byte{48}, std::byte{99}}},
              {"GNAM", u32_bytes(1)}, {"MNAM", Bytes{std::byte{'L'}, std::byte{0}}}, {"INTV", u32_bytes(0)}});
  add_record(out, "SCSN", 0xB04, {{"PNAM", Bytes(2)}, {"CNAM", snapshot_multiplier(0x00000B50, 0.25f)}, {"CNAM", snapshot_multiplier(0x00000B51, 0.5f)}});
  add_record(out, "ARMO", 0xB10, {});
  add_record(out, "LVLI", 0xB11, {});
  add_record(out, "SNCT", 0xB12, {});
  return out;
}
fo4::schema::FormLinkListDescriptor list(std::string_view record, std::string_view path) {
  const auto descriptor = fo4::schema::formlink_list_descriptor(fo4::Signature::from_string(record), path);
  if (!descriptor) throw std::invalid_argument("unknown FormLink list row " + std::string(path));
  return *descriptor;
}
std::vector<Bytes> payloads(const fo4::Plugin& plugin, std::string_view key, std::string_view signature) {
  std::vector<Bytes> out;
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return out;
  }
  for (const auto& sub : record->subrecords) { if (sub.signature.to_string() == signature) out.push_back(sub.data); }
  return out;
}
Bytes payload(const fo4::Plugin& plugin, std::string_view key, std::string_view signature) {
  const auto all = payloads(plugin, key, signature);
  if (all.empty()) {
    ADD_FAILURE() << key << ' ' << signature;
    return {};
  }
  return all.front();
}
std::string signature_list(const fo4::Plugin& plugin, std::string_view key) {
  std::string out;
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse(key));
  if (record == nullptr) {
    ADD_FAILURE() << key;
    return out;
  }
  for (std::size_t index = 0; index < record->subrecords.size(); ++index) {
    if (index != 0) out += ',';
    out += record->subrecords[index].signature.to_string();
  }
  return out;
}
}  // namespace
TEST(WP9ListRows, PerSubrecordListsRetargetAtIndexOne) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const struct {
    std::string_view record;
    std::string_view key;
    std::string_view path;
    std::string_view subrecord;
  } rows[] = {
      {"CPTH", "000A01:Patch.esp", "CPTH\\CameraShots", "SNAM"}, {"DOOR", "000A02:Patch.esp", "DOOR\\RandomTeleportDestinations", "TNAM"}, };
  for (const auto& row : rows) {
    SCOPED_TRACE(row.path);
    const auto descriptor = list(row.record, row.path);
    EXPECT_EQ(descriptor.storage, fo4::schema::FormLinkListStorage::per_subrecord);
    EXPECT_EQ(descriptor.subrecord, fo4::Signature::from_string(row.subrecord));
    EXPECT_FALSE(descriptor.nullable);
    const auto key = fo4::FormKey::parse(row.key);
    EXPECT_EQ(fo4::schema::record_formlink_list_size(plugin, key, descriptor), 2u);
    EXPECT_EQ(fo4::schema::set_record_formlink_list_element( plugin, key, descriptor, 1, fo4::FormKey::parse("000A20:Objects.esp")),
              fo4::schema::FormLinkListMutationStatus::updated);
  }
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payloads(reread, "000A01:Patch.esp", "SNAM"), (std::vector<Bytes>{u32_bytes(0x00000A10), u32_bytes(0x01000A20)}));
  EXPECT_EQ(payloads(reread, "000A02:Patch.esp", "TNAM"), (std::vector<Bytes>{u32_bytes(0x00000A20), u32_bytes(0x01000A20)}));
}
TEST(WP9ListRows, PackedSlotParentsRetargetAtIndexOne) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto descriptor = list("EQUP", "EQUP\\SlotParents");
  EXPECT_EQ(descriptor.storage, fo4::schema::FormLinkListStorage::packed_array);
  EXPECT_EQ(descriptor.subrecord, fo4::Signature::from_string("PNAM"));
  EXPECT_FALSE(descriptor.nullable);
  const auto key = fo4::FormKey::parse("000A03:Patch.esp");
  EXPECT_EQ(fo4::schema::record_formlink_list_size(plugin, key, descriptor), 3u);
  EXPECT_EQ(fo4::schema::set_record_formlink_list_element( plugin, key, descriptor, 1, fo4::FormKey::parse("000A20:Objects.esp")),
            fo4::schema::FormLinkListMutationStatus::updated);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, "000A03:Patch.esp", "PNAM"), u32_words({0x00000A30, 0x01000A20, 0x00000A32}));
  EXPECT_EQ(fo4::schema::record_formlink_list_size(reread, key, descriptor), 3u);
}
TEST(WP9ListRows, LvspChanceNoneMaxCountAndFlagsReadAndWrite) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000A04:Patch.esp");
  const std::string_view paths[] = {"LVSP\\ChanceNone", "LVSP\\MaxCount", "LVSP\\Flags"};
  const std::string_view subrecords[] = {"LVLD", "LVLM", "LVLF"};
  const std::string_view initial[] = {"5", "0", "1"};
  const std::string_view written[] = {"9", "2", "4"};
  for (std::size_t i = 0; i < 3; ++i) {
    SCOPED_TRACE(paths[i]);
    const auto field = fo4::schema::scalar_field_descriptor(paths[i]);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->scalar.subrecord, fo4::Signature::from_string(subrecords[i]));
    const auto data = payload(plugin, "000A04:Patch.esp", subrecords[i]);
    EXPECT_EQ(fo4::schema::decode_scalar(fo4::schema::scalar_field_bytes(data, field->scalar), field->scalar), initial[i]);
    EXPECT_EQ(fo4::set_record_scalar(plugin, key, *field, written[i]), fo4::ScalarMutationStatus::updated);
  }
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, "000A04:Patch.esp", "LVLD"), u8_bytes(9));
  EXPECT_EQ(payload(reread, "000A04:Patch.esp", "LVLM"), u8_bytes(2));
  EXPECT_EQ(payload(reread, "000A04:Patch.esp", "LVLF"), u8_bytes(4));
}
TEST(WP9ListRows, PackedSlotParentsInsertAndRemoveKeepAuthoringOrder) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto descriptor = list("EQUP", "EQUP\\SlotParents");
  const auto key = fo4::FormKey::parse("000A03:Patch.esp");
  const auto target = fo4::FormKey::parse("000A20:Objects.esp");
  const auto updated = fo4::schema::FormLinkListMutationStatus::updated;
  const std::string authored = "EDID,PNAM,DATA";
  const Bytes three = u32_words({0x00000A30, 0x00000A31, 0x00000A32});
  const Bytes four = u32_words({0x00000A30, 0x00000A31, 0x00000A32, 0x01000A20});
  const Bytes five = u32_words({0x01000A20, 0x00000A30, 0x00000A31, 0x00000A32, 0x01000A20});
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, key, descriptor, 3, target), updated);
  EXPECT_EQ(signature_list(plugin, "000A03:Patch.esp"), authored);
  EXPECT_EQ(payload(plugin, "000A03:Patch.esp", "PNAM"), four);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, key, descriptor, 0, target), updated);
  EXPECT_EQ(signature_list(plugin, "000A03:Patch.esp"), authored);
  EXPECT_EQ(payload(plugin, "000A03:Patch.esp", "PNAM"), five);
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, key, descriptor, 0), updated);
  EXPECT_EQ(signature_list(plugin, "000A03:Patch.esp"), authored);
  EXPECT_EQ(payload(plugin, "000A03:Patch.esp", "PNAM"), four);
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, key, descriptor, 3), updated);
  EXPECT_EQ(signature_list(plugin, "000A03:Patch.esp"), authored);
  EXPECT_EQ(payload(plugin, "000A03:Patch.esp", "PNAM"), three);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signature_list(reread, "000A03:Patch.esp"), authored);
  EXPECT_EQ(fo4::schema::record_formlink_list_size(reread, key, descriptor), 3u);
}
TEST(WP9ListRows, PackedSlotParentsInsertIntoAbsentListAnchorsAfterEdid) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto descriptor = list("EQUP", "EQUP\\SlotParents");
  const auto key = fo4::FormKey::parse("000A05:Patch.esp");
  const auto target = fo4::FormKey::parse("000A20:Objects.esp");
  const auto updated = fo4::schema::FormLinkListMutationStatus::updated;
  const std::string authored = "EDID,PNAM,DATA";
  const Bytes one = u32_words({0x01000A20});
  EXPECT_EQ(fo4::schema::record_formlink_list_size(plugin, key, descriptor), 0u);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element(plugin, key, descriptor, 0, target), updated);
  EXPECT_EQ(signature_list(plugin, "000A05:Patch.esp"), authored);
  EXPECT_EQ(payload(plugin, "000A05:Patch.esp", "PNAM"), one);
  EXPECT_EQ(fo4::schema::remove_record_formlink_list_element(plugin, key, descriptor, 0), updated);
  const std::string emptied = "EDID,DATA";
  EXPECT_EQ(signature_list(plugin, "000A05:Patch.esp"), emptied);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(signature_list(reread, "000A05:Patch.esp"), emptied);
  EXPECT_EQ(fo4::schema::record_formlink_list_size(reread, key, descriptor), 0u);
}
TEST(WP9ListRows, RepeatedSubrecordsAreAddableInAuthoring) {
  const std::string_view records[] = {"CPTH", "DOOR"};
  const std::string_view subrecords[] = {"SNAM", "TNAM"};
  for (std::size_t i = 0; i < 2; ++i) {
    SCOPED_TRACE(records[i]);
    const auto constraint = fo4::schema::record_authoring_constraint(fo4::Signature::from_string(records[i]));
    ASSERT_TRUE(constraint.has_value());
    const auto rules = fo4::schema::authoring_subrecords(*constraint);
    const auto wanted = fo4::Signature::from_string(subrecords[i]);
    const auto rule = std::find_if( rules.begin(), rules.end(), [&](const fo4::schema::SubrecordAuthoringConstraint& candidate) {
          return candidate.signature == wanted;
        });
    ASSERT_NE(rule, rules.end());
    EXPECT_EQ(rule->maximum, std::uint16_t{65535});
  }
}
TEST(WP9ListRows, OutfitItemsAndCollidesWithAreAppendablePackedListsInXEditOrder) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto outfit = list("OTFT", "OTFT\\Items");
  const auto collides = list("COLL", "COLL\\CollidesWith");
  EXPECT_EQ(outfit.storage, fo4::schema::FormLinkListStorage::packed_array);
  EXPECT_EQ(collides.storage, fo4::schema::FormLinkListStorage::packed_array);
  EXPECT_FALSE(outfit.nullable);
  EXPECT_FALSE(collides.nullable);
  const auto otft = fo4::FormKey::parse("000B01:Patch.esp");
  const auto coll = fo4::FormKey::parse("000B02:Patch.esp");
  const auto updated = fo4::schema::FormLinkListMutationStatus::updated;
  EXPECT_EQ(fo4::schema::record_formlink_list_size(plugin, otft, outfit), 2u);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, otft, outfit, 2, fo4::FormKey::parse("000B10:Patch.esp")), updated);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, otft, outfit, 3, fo4::FormKey::parse("000B11:Patch.esp")), updated);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, otft, outfit, 4, fo4::FormKey::parse("000B02:Patch.esp")),
            fo4::schema::FormLinkListMutationStatus::target_type_mismatch);
  EXPECT_THROW(fo4::schema::insert_record_formlink_list_null_element(plugin, otft, outfit, 0), fo4::schema::FormLinkListError);
  EXPECT_EQ(payload(plugin, "000B01:Patch.esp", "INAM"), u32_words({0x00000B40, 0x00000B41, 0x02000B10, 0x02000B11}));
  EXPECT_EQ(fo4::schema::record_formlink_list_size(plugin, coll, collides), 0u);
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, coll, collides, 0, fo4::FormKey::parse("000B02:Patch.esp")), updated);
  EXPECT_EQ(signature_list(plugin, "000B02:Patch.esp"), "EDID,DESC,BNAM,FNAM,GNAM,MNAM,INTV,CNAM");
  EXPECT_EQ(fo4::schema::insert_record_formlink_list_element( plugin, coll, collides, 1, fo4::FormKey::parse("000B10:Patch.esp")),
            fo4::schema::FormLinkListMutationStatus::target_type_mismatch);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(fo4::schema::record_formlink_list_size(reread, otft, outfit), 4u);
  EXPECT_EQ(payload(reread, "000B02:Patch.esp", "CNAM"), u32_words({0x02000B02}));
}
TEST(WP9ListRows, CollisionDebugColorEditsRgbAndKeepsTheUnusedByte) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000B02:Patch.esp");
  const std::string_view paths[] = {"COLL\\DebugColorRed", "COLL\\DebugColorGreen", "COLL\\DebugColorBlue"};
  const std::string_view initial[] = {"16", "32", "48"};
  const std::string_view written[] = {"255", "0", "7"};
  for (std::size_t i = 0; i < 3; ++i) {
    SCOPED_TRACE(paths[i]);
    const auto field = fo4::schema::scalar_field_descriptor(paths[i]);
    ASSERT_TRUE(field.has_value());
    const auto data = payload(plugin, "000B02:Patch.esp", "FNAM");
    EXPECT_EQ(fo4::schema::decode_scalar(fo4::schema::scalar_field_bytes(data, field->scalar), field->scalar), initial[i]);
    EXPECT_EQ(fo4::set_record_scalar(plugin, key, *field, written[i]), fo4::ScalarMutationStatus::updated);
  }
  const auto blue = fo4::schema::scalar_field_descriptor("COLL\\DebugColorBlue");
  EXPECT_THROW(fo4::set_record_scalar(plugin, key, *blue, "256"), fo4::schema::ScalarError);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payload(reread, "000B02:Patch.esp", "FNAM"), (Bytes{std::byte{255}, std::byte{0}, std::byte{7}, std::byte{99}}));
}
TEST(WP9ListRows, SnapshotCategoryMultipliersEditPerSubrecordAndRefuseWrongTargets) {
  const auto out = make_plugin();
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto key = fo4::FormKey::parse("000B04:Patch.esp");
  const auto multiplier = fo4::schema::scalar_field_descriptor("SCSN\\Multiplier");
  const auto category = fo4::schema::formlink_field_descriptor("SCSN\\Category");
  ASSERT_TRUE(multiplier.has_value());
  ASSERT_TRUE(category.has_value());
  EXPECT_EQ(fo4::record_field_count(plugin, key, *multiplier), 2u);
  EXPECT_EQ(fo4::record_field_count(plugin, key, *category), 2u);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *multiplier, 1, "0.125"), fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *category, 0, fo4::FormKey::parse("000B12:Patch.esp")), fo4::FormLinkFieldMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_scalar(plugin, key, *multiplier, 2, "0.5"), fo4::ScalarMutationStatus::subrecord_missing);
  EXPECT_THROW(fo4::set_record_formlink_field(plugin, key, *category, 1, fo4::FormKey::parse("000B02:Patch.esp")), fo4::schema::FormLinkFieldError);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  EXPECT_EQ(payloads(reread, "000B04:Patch.esp", "CNAM"), (std::vector<Bytes>{snapshot_multiplier(0x02000B12, 0.25f),
                                snapshot_multiplier(0x00000B51, 0.125f)}));
}
}  // namespace sec_test_wp9_list_rows

namespace sec_test_name_rows {
using namespace object_base_fixture;
namespace {
void expect_text_row(std::string_view signature, std::string_view subrecord, std::string_view label) {
  const auto path = std::string(signature) + "\\" + std::string(label);
  SCOPED_TRACE(path);
  const auto plugin = template_record_plugin(signature, 0x840, {{subrecord, zstr("Radicle text")}});
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000840:Patch.esp"));
  ASSERT_NE(record, nullptr);
  std::string text;
  ASSERT_EQ(fo4::read_record_field(plugin, *record, path, 0, text), fo4::FieldStatus::ok);
  EXPECT_EQ(text, "Radicle text");
}
}  // namespace
TEST(NameRows, EveryNamedRecordTypeReadsItsName) {
  for (const auto* signature :
       {"ACTI", "ALCH", "AMMO", "AVIF", "BOOK", "CELL", "CLAS", "CLFM", "CMPO", "CONT", "DOOR", "ENCH", "EXPL",
        "FACT", "FLOR", "FLST", "HAZD", "HDPT", "INGR", "KEYM", "KYWD", "LCTN", "LIGH", "MESG", "MGEF", "MISC",
        "MSTT", "NOTE", "OMOD", "PERK", "PROJ", "REFR", "SCOL", "SNCT", "SPEL", "STAT", "TACT", "TERM", "WRLD"}) { expect_text_row(signature, "FULL", "Name"); }
}
TEST(NameRows, DescribedRecordTypesReadTheirDescription) {
  for (const auto* signature : {"ALCH", "AMMO", "ARMO", "AVIF", "CLAS", "COLL", "OMOD", "SPEL", "WEAP"}) { expect_text_row(signature, "DESC", "Description"); }
}
}  // namespace sec_test_name_rows
