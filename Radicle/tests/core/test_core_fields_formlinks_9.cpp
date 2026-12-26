#include "core_test_common.hpp"
#include "fo4/core/formid.hpp"
#include "fo4/core/plugin_key.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/form_link_mixed.hpp"
#include "fo4/schema/form_links.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/plugin_core/conflict_graph.hpp"
#include "fo4/plugin/maintenance.hpp"
namespace sec_test_form_link_schema_remap {
namespace {
constexpr std::uint32_t k_own_record = 0x00000802u;
constexpr std::uint32_t k_fallout_link = 0x00000800u;
constexpr std::uint32_t k_remapped_link = 0x01000800u;
constexpr std::uint32_t k_own_old = 0x01000800u;
constexpr std::uint32_t k_own_new = 0x01000801u;
constexpr std::uint32_t k_sentinel = 0x00000900u;
struct TestSubrecord {
  std::string signature;
  std::vector<std::byte> data;
};
std::vector<std::byte> zeroed(std::size_t size) {
  return std::vector<std::byte>(size, std::byte{0});
}
void put_value(std::vector<std::byte>& data, std::size_t offset, std::uint64_t value,
               std::size_t width) {
  for (std::size_t i = 0; i < width; ++i) {
    data[offset + i] = std::byte{static_cast<std::uint8_t>(value >> (8 * i))};
  }
}
std::uint32_t read_u32(std::span<const std::byte> data, std::size_t offset) {
  std::uint32_t value = 0;
  std::memcpy(&value, data.data() + offset, sizeof(value));
  return value;
}
std::size_t link_offset(const fo4::schema::FormLinkFieldDescriptor& field) {
  return field.address.array_offset + field.offset;
}
std::vector<const fo4::schema::FormLinkFieldDescriptor*> rows_for(std::string_view record,
                                                                  std::string_view subrecord) {
  std::vector<const fo4::schema::FormLinkFieldDescriptor*> rows;
  for (const auto& field : fo4::schema::generated_formlink_fields()) {
    if (field.record.to_string() == record && field.subrecord.to_string() == subrecord) {
      rows.push_back(&field);
    }
  }
  return rows;
}
bool handler_owns(const fo4::Record& record, const fo4::Subrecord& sub) {
  return fo4::struct_payload_formid_offsets(record, sub, false).has_value() ||
         fo4::mixed_formid_offsets(record, sub, false).has_value();
}
bool owned_by_other_branch(const fo4::schema::FormLinkFieldDescriptor& field) {
  const auto record = field.record.to_string();
  const auto subrecord = field.subrecord.to_string();
  return record == "INFO" || record == "PACK" || (record == "NAVI" && subrecord == "NVMI") ||
         (record == "IDLE" && subrecord == "ANAM");
}
std::vector<TestSubrecord> row_subrecords(const fo4::schema::FormLinkFieldDescriptor& field) {
  const auto& address = field.address;
  const auto link = link_offset(field);
  auto size = field.payload_sizes[0] != 0 ? field.payload_sizes[0] : link + 4;
  if (field.payload_sizes[0] == 0 && address.stride != 0) {
    size = (size + address.stride - 1) / address.stride * address.stride;
  }
  std::vector<TestSubrecord> subs;
  auto target = zeroed(size);
  if (address.when.count != 0) {
    const auto width = fo4::schema::discriminator_width(address.when.storage);
    const auto equals = static_cast<std::uint64_t>(address.when.equals[0]);
    if (address.when.subrecord.packed() == 0) {
      const auto at = address.array_offset + address.when.offset;
      if (target.size() < at + width) target.resize(at + width, std::byte{0});
      put_value(target, at, equals, width);
    } else {
      auto value = zeroed(address.when.offset + width);
      put_value(value, address.when.offset, equals, width);
      subs.push_back({address.when.subrecord.to_string(), std::move(value)});
    }
  }
  put_value(target, link, k_fallout_link, 4);
  subs.push_back({field.subrecord.to_string(), std::move(target)});
  return subs;
}
std::uint16_t row_form_version(const fo4::schema::FormLinkFieldDescriptor& field) {
  return field.max_form_version != 0 ? static_cast<std::uint16_t>(field.max_form_version - 1) : std::uint16_t{131};
}
fo4::Plugin single_record_plugin(std::string_view name, std::string_view record_signature,
                                 const std::vector<TestSubrecord>& subrecords,
                                 const std::vector<std::string>& masters,
                                 std::uint32_t form_id,
                                 std::uint16_t form_version = 131) {
  fo4::test::ByteWriter out;
  out.bytes = fo4::test::make_tes4_plugin(0, 1.0f, masters);
  const auto group = fo4::test::begin_group(out, record_signature, 0);
  const auto record = fo4::test::begin_record(out, record_signature, 0, form_id, form_version);
  for (const auto& sub : subrecords) {
    fo4::test::write_subrecord(out, sub.signature, sub.data);
  }
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, std::string(name));
}
std::size_t hits_at(const std::vector<fo4::FormLinkHit>& hits, std::string_view subrecord,
                    std::size_t offset) {
  return static_cast<std::size_t>(
      std::count_if(hits.begin(), hits.end(), [&](const fo4::FormLinkHit& hit) {
        return hit.subrecord.to_string() == subrecord && hit.offset == offset;
      }));
}
const fo4::Subrecord* find_sub(const fo4::Record& record, fo4::Signature signature) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature == signature) return &sub;
  }
  return nullptr;
}
}  // namespace
TEST(FormLinkSchemaRemap, SchemaOffsetsCoverGeneratedRowsOutsideOwnedBranches) {
  std::size_t checked = 0;
  for (const auto& field : fo4::schema::generated_formlink_fields()) {
    if (owned_by_other_branch(field)) continue;
    SCOPED_TRACE(std::string(field.path));
    ++checked;
    auto plugin = single_record_plugin("Schema.esp", field.record.to_string(),
                                             row_subrecords(field), {}, k_own_record, row_form_version(field));
    const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000802:Schema.esp"));
    ASSERT_NE(record, nullptr);
    const auto offsets = fo4::schema::schema_formlink_offsets(*record);
    const auto target = record->subrecords.size() - 1;
    ASSERT_LT(target, offsets.size());
    if (handler_owns(*record, record->subrecords[target])) {
      EXPECT_TRUE(offsets[target].empty());
      continue;
    }
    EXPECT_TRUE(std::find(offsets[target].begin(), offsets[target].end(), link_offset(field)) !=
                offsets[target].end());
  }
  EXPECT_GT(checked, 0u);
}
TEST(FormLinkSchemaRemap, GeneratedRowsNeverTargetDeliberateNonFormIdSubrecords) {
  for (const auto& field : fo4::schema::generated_formlink_fields()) {
    SCOPED_TRACE(std::string(field.path));
    auto plugin = single_record_plugin("Schema.esp", field.record.to_string(),
                                             row_subrecords(field), {}, k_own_record, row_form_version(field));
    const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000802:Schema.esp"));
    ASSERT_NE(record, nullptr);
    EXPECT_FALSE(fo4::schema::deliberate_non_formid_subrecord(*record, record->subrecords.back()));
  }
}
TEST(FormLinkSchemaRemap, RemapChangesSchemaRowLinksAndLeavesNonLinkBytes) {
  const auto rows = rows_for("WEAP", "DNAM");
  ASSERT_FALSE(rows.empty());
  const auto size = rows.front()->payload_sizes[0];
  const auto gap = size - 4;
  auto dnam = zeroed(size);
  for (const auto* row : rows) {
    EXPECT_TRUE(link_offset(*row) + 4 <= gap || link_offset(*row) >= gap + 4);
    put_value(dnam, link_offset(*row), k_fallout_link, 4);
  }
  put_value(dnam, gap, k_sentinel, 4);
  auto plugin = single_record_plugin("Remap.esp", "WEAP", {{"DNAM", dnam}},
                                     {"Fallout4.esm", "Other.esm"}, 0x02000802u);
  plugin = fo4::remap_plugin_masters(
      std::move(plugin), std::vector<fo4::PluginKey>{fo4::PluginKey::from_filename("Other.esm"),
                                                     fo4::PluginKey::from_filename("Fallout4.esm")});
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Remap.esp");
  const auto* weap = fo4::find_record(reread, fo4::FormKey::parse("000802:Remap.esp"));
  ASSERT_NE(weap, nullptr);
  const auto* sub = find_sub(*weap, fo4::Signature::from_string("DNAM"));
  ASSERT_NE(sub, nullptr);
  const auto hits = fo4::collect_form_links(reread);
  for (const auto* row : rows) {
    EXPECT_EQ(read_u32(sub->data, link_offset(*row)), k_remapped_link);
    EXPECT_EQ(hits_at(hits, "DNAM", link_offset(*row)), 1u);
  }
  EXPECT_EQ(read_u32(sub->data, gap), k_sentinel);
  EXPECT_EQ(hits_at(hits, "DNAM", gap), 0u);
}
TEST(FormLinkSchemaRemap, LinkAlsoListedByGlobalTableIsVisitedOnce) {
  const auto vend = rows_for("FACT", "VEND");
  const auto xnam = rows_for("FACT", "XNAM");
  ASSERT_FALSE(vend.empty());
  ASSERT_FALSE(xnam.empty());
  auto subs = row_subrecords(*vend.front());
  const auto extra = row_subrecords(*xnam.front());
  subs.insert(subs.end(), extra.begin(), extra.end());
  const auto hits =
      fo4::collect_form_links(single_record_plugin("Schema.esp", "FACT", subs, {}, k_own_record));
  EXPECT_EQ(hits_at(hits, "VEND", link_offset(*vend.front())), 1u);
  EXPECT_EQ(hits_at(hits, "XNAM", link_offset(*xnam.front())), 1u);
}
TEST(FormLinkSchemaRemap, PayloadSizeGatesSchemaRows) {
  const auto rows = rows_for("WEAP", "DNAM");
  ASSERT_FALSE(rows.empty());
  const auto size = rows.front()->payload_sizes[0];
  const auto at = link_offset(*rows.front());
  auto wrong = zeroed(size + 4);
  put_value(wrong, at, k_fallout_link, 4);
  auto right = zeroed(size);
  put_value(right, at, k_fallout_link, 4);
  EXPECT_EQ(hits_at(fo4::collect_form_links(single_record_plugin(
                        "Schema.esp", "WEAP", {{"DNAM", wrong}}, {}, k_own_record)),
                    "DNAM", at),
            0u);
  EXPECT_EQ(hits_at(fo4::collect_form_links(single_record_plugin(
                        "Schema.esp", "WEAP", {{"DNAM", right}}, {}, k_own_record)),
                    "DNAM", at),
            1u);
}
TEST(FormLinkSchemaRemap, RekeyChangesSchemaRowLinks) {
  const auto rows = rows_for("WEAP", "DNAM");
  ASSERT_FALSE(rows.empty());
  const auto size = rows.front()->payload_sizes[0];
  auto dnam = zeroed(size);
  for (const auto* row : rows) put_value(dnam, link_offset(*row), k_own_old, 4);
  auto plugin = single_record_plugin("Rekey.esp", "WEAP", {{"DNAM", dnam}}, {"Fallout4.esm"},
                                     0x01000802u);
  fo4::rekey_form_links(plugin, fo4::FormKey::parse("000800:Rekey.esp"),
                        fo4::FormKey::parse("000801:Rekey.esp"));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Rekey.esp");
  const auto* weap = fo4::find_record(reread, fo4::FormKey::parse("000802:Rekey.esp"));
  ASSERT_NE(weap, nullptr);
  const auto* sub = find_sub(*weap, fo4::Signature::from_string("DNAM"));
  ASSERT_NE(sub, nullptr);
  for (const auto* row : rows) {
    EXPECT_EQ(read_u32(sub->data, link_offset(*row)), k_own_new);
  }
}
TEST(FormLinkSchemaRemap, OversizedAmmoDnamBytesAreNotRemapped) {
  const auto rows = rows_for("AMMO", "DNAM");
  ASSERT_FALSE(rows.empty());
  auto dnam = zeroed(rows.front()->payload_sizes[0] + 4);
  for (const auto* row : rows) put_value(dnam, link_offset(*row), k_fallout_link, 4);
  const auto original = dnam;
  auto plugin = single_record_plugin("Remap.esp", "AMMO", {{"DNAM", dnam}},
                                     {"Fallout4.esm", "Other.esm"}, 0x02000802u);
  plugin = fo4::remap_plugin_masters(
      std::move(plugin), std::vector<fo4::PluginKey>{fo4::PluginKey::from_filename("Other.esm"),
                                                     fo4::PluginKey::from_filename("Fallout4.esm")});
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Remap.esp");
  const auto* ammo = fo4::find_record(reread, fo4::FormKey::parse("000802:Remap.esp"));
  ASSERT_NE(ammo, nullptr);
  const auto* sub = find_sub(*ammo, fo4::Signature::from_string("DNAM"));
  ASSERT_NE(sub, nullptr);
  EXPECT_EQ(sub->data, original);
}
TEST(FormLinkSchemaRemap, FailedWhenGateSkipsSchemaRow) {
  const auto rows = rows_for("SNDR", "BNAM");
  ASSERT_FALSE(rows.empty());
  const auto match = static_cast<std::uint64_t>(rows.front()->address.when.equals[0]);
  auto bnam = zeroed(4);
  put_value(bnam, 0, k_fallout_link, 4);
  for (const auto gate : {match, match + 1}) {
    auto cnam = zeroed(4);
    put_value(cnam, 0, gate, 4);
    auto plugin = single_record_plugin("Schema.esp", "SNDR",
                                             {{"CNAM", cnam}, {"BNAM", bnam}}, {}, k_own_record);
    const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000802:Schema.esp"));
    ASSERT_NE(record, nullptr);
    const auto offsets = fo4::schema::schema_formlink_offsets(*record);
    ASSERT_EQ(offsets.size(), 2u);
    EXPECT_EQ(offsets[1].empty(), gate != match);
  }
}
TEST(FormLinkSchemaRemap, DuplicateNonRepeatedAmmoDnamYieldsNoSchemaHits) {
  const auto rows = rows_for("AMMO", "DNAM");
  ASSERT_FALSE(rows.empty());
  const auto size = rows.front()->payload_sizes[0];
  auto dnam = zeroed(size);
  for (const auto* row : rows) put_value(dnam, link_offset(*row), k_fallout_link, 4);
  const auto hits = fo4::collect_form_links(single_record_plugin(
      "Schema.esp", "AMMO", {{"DNAM", dnam}, {"DNAM", dnam}}, {}, k_own_record));
  for (const auto* row : rows) {
    EXPECT_EQ(hits_at(hits, "DNAM", link_offset(*row)), 0u);
  }
}
TEST(FormLinkSchemaRemap, AlchAddictionRowAddressesEnitOffsetEight) {
  const auto rows = rows_for("ALCH", "ENIT");
  const auto match = std::find_if(rows.begin(), rows.end(), [](const auto* field) {
    return field->path == "ALCH\\Addiction";
  });
  ASSERT_NE(match, rows.end());
  EXPECT_EQ((*match)->address.array_offset, 0u);
  EXPECT_EQ((*match)->offset, 8u);
  EXPECT_EQ((*match)->payload_sizes[0], 20u);
  ASSERT_EQ((*match)->target_count, 1u);
  EXPECT_EQ(fo4::schema::generated_formlink_field_targets()[(*match)->first_target].to_string(),
            "SPEL");
  auto enit = zeroed(20);
  put_value(enit, 8, k_fallout_link, 4);
  const auto hits = fo4::collect_form_links(
      single_record_plugin("Schema.esp", "ALCH", {{"ENIT", enit}}, {}, k_own_record));
  EXPECT_EQ(hits_at(hits, "ENIT", 8), 1u);
}
TEST(FormLinkSchemaRemap, BookTeachesRowIsMaskGuardedByDnamFlags) {
  const auto rows = rows_for("BOOK", "DNAM");
  const auto match = std::find_if(rows.begin(), rows.end(), [](const auto* field) {
    return field->path == "BOOK\\Teaches";
  });
  ASSERT_NE(match, rows.end());
  EXPECT_EQ((*match)->offset, 1u);
  EXPECT_EQ((*match)->payload_sizes[0], 13u);
  EXPECT_EQ((*match)->address.when.bits, 0x15u);
  ASSERT_EQ((*match)->target_count, 3u);
  const auto slots_for = [&](std::uint8_t flags) {
    auto dnam = zeroed(13);
    put_value(dnam, 0, flags, 1);
    put_value(dnam, 1, k_fallout_link, 4);
    auto plugin = single_record_plugin("Schema.esp", "BOOK", {{"DNAM", dnam}}, {}, k_own_record);
    const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000802:Schema.esp"));
    EXPECT_NE(record, nullptr);
    fo4::schema::FieldShape shape{};
    shape.subrecord = (*match)->subrecord;
    shape.offset = (*match)->offset;
    shape.width = 4;
    shape.payload_size = 13;
    return fo4::schema::resolve_field_slots(*record, shape, (*match)->address);
  };
  const auto spell = slots_for(0x04);
  ASSERT_EQ(spell.slots.size(), 1u);
  EXPECT_TRUE(spell.slots.front().valid);
  const auto not_teach = slots_for(0x02);
  ASSERT_EQ(not_teach.slots.size(), 1u);
  EXPECT_FALSE(not_teach.slots.front().valid);
}
TEST(FormLinkSchemaRemap, TeachingFlagsDecideWhetherTheTeachesLinkIsAttributed) {
  const auto fields = fo4::schema::formlink_fields(fo4::Signature::from_string("BOOK"));
  const auto subrecord = fo4::Signature::from_string("DNAM");
  const auto attribute = [&](std::uint8_t flags) {
    auto dnam = zeroed(13);
    put_value(dnam, 0, flags, 1);
    put_value(dnam, 1, k_fallout_link, 4);
    auto plugin = single_record_plugin("Schema.esp", "BOOK", {{"DNAM", dnam}}, {}, k_own_record);
    const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000802:Schema.esp"));
    EXPECT_NE(record, nullptr);
    return fo4::schema::formlink_field_at(fields, *record, subrecord, 0, 1);
  };
  const auto teaching = attribute(0x04);
  ASSERT_TRUE(teaching.has_value());
  EXPECT_EQ(teaching->path, "BOOK\\Teaches");
  EXPECT_FALSE(attribute(0x02).has_value());
}
TEST(FormLinkSchemaRemap, EffectArchetypeDecidesWhetherTheAssociatedItemIsALink) {
  const auto fields = fo4::schema::formlink_fields(fo4::Signature::from_string("MGEF"));
  const auto subrecord = fo4::Signature::from_string("DATA");
  const auto plugin_for = [&](std::uint32_t archetype) {
    auto data = zeroed(152);
    put_value(data, 8, k_fallout_link, 4);
    put_value(data, 64, archetype, 4);
    return single_record_plugin("Schema.esp", "MGEF", {{"DATA", data}}, {}, k_own_record);
  };
  for (const std::uint32_t archetype : {12u, 39u, 40u, 46u}) {
    SCOPED_TRACE(archetype);
    const auto plugin = plugin_for(archetype);
    const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000802:Schema.esp"));
    ASSERT_NE(record, nullptr);
    const auto field = fo4::schema::formlink_field_at(fields, *record, subrecord, 0, 8);
    ASSERT_TRUE(field.has_value());
    EXPECT_EQ(field->path, "MGEF\\AssociatedItem");
    EXPECT_EQ(hits_at(fo4::collect_form_links(plugin), "DATA", 8), 1u);
  }
  const auto plain = plugin_for(0);
  const auto* record = fo4::find_record(plain, fo4::FormKey::parse("000802:Schema.esp"));
  ASSERT_NE(record, nullptr);
  EXPECT_FALSE(fo4::schema::formlink_field_at(fields, *record, subrecord, 0, 8).has_value());
  EXPECT_EQ(hits_at(fo4::collect_form_links(plain), "DATA", 8), 0u);
}
TEST(FormLinkSchemaRemap, DiscriminatorMaskAndUncappedValueSets) {
  static constexpr std::int64_t k_extra_archetypes[] = {40, 45, 46};
  auto data = zeroed(152);
  put_value(data, 64, 46, 4);
  auto plugin = single_record_plugin("Schema.esp", "MGEF", {{"DATA", data}}, {}, k_own_record);
  const auto* record = fo4::find_record(plugin, fo4::FormKey::parse("000802:Schema.esp"));
  ASSERT_NE(record, nullptr);
  fo4::schema::FieldDiscriminator archetypes{};
  archetypes.subrecord = fo4::Signature::from_string("DATA");
  archetypes.offset = 64;
  archetypes.storage = fo4::schema::DiscriminatorStorage::u32;
  archetypes.count = 8;
  archetypes.equals = {12, 17, 18, 25, 34, 35, 36, 39};
  archetypes.extra = k_extra_archetypes;
  archetypes.extra_count = 3;
  EXPECT_TRUE(fo4::schema::record_discriminator_matches(*record, archetypes));
  fo4::schema::FieldDiscriminator mask{};
  mask.subrecord = fo4::Signature::from_string("DATA");
  mask.offset = 64;
  mask.storage = fo4::schema::DiscriminatorStorage::u32;
  mask.bits = 0x15;
  EXPECT_TRUE(fo4::schema::record_discriminator_matches(*record, mask));
  mask.bits = 0x01;
  EXPECT_FALSE(fo4::schema::record_discriminator_matches(*record, mask));
}
TEST(FormLinkSchemaRemap, MalformedStructPayloadYieldsNoSchemaHits) {
  const auto rows = rows_for("EXPL", "DATA");
  ASSERT_FALSE(rows.empty());
  auto data = zeroed(40);
  for (const auto* row : rows) put_value(data, link_offset(*row), k_fallout_link, 4);
  const auto hits = fo4::collect_form_links(
      single_record_plugin("Schema.esp", "EXPL", {{"DATA", data}}, {}, k_own_record));
  for (const auto* row : rows) {
    EXPECT_EQ(hits_at(hits, "DATA", link_offset(*row)), 0u);
  }
}
}  // namespace sec_test_form_link_schema_remap
namespace sec_test_remap_non_formid_slots {
namespace {
std::uint32_t sub_u32(const fo4::Record& record, std::string_view signature) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature.to_string() == signature && sub.data.size() == 4) {
      std::uint32_t value = 0;
      std::memcpy(&value, sub.data.data(), 4);
      return value;
    }
  }
  return 0;
}
std::vector<std::byte> u32_bytes(std::uint32_t v) {
  fo4::test::ByteWriter w;
  w.u32(v);
  return w.bytes;
}
void write_tes4(fo4::test::ByteWriter& out,
                std::initializer_list<const char*> masters,
                std::uint32_t flags = 0,
                std::uint32_t record_count = 1) {
  const auto tes4 = fo4::test::begin_record(out, "TES4", flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(record_count);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  for (const char* master : masters) {
    std::string z(master);
    z.push_back('\0');
    fo4::test::write_subrecord(out, "MAST", z);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
}
fo4::Plugin remap_and_reread(const std::vector<std::byte>& bytes,
                             std::initializer_list<const char*> masters) {
  auto plugin = fo4::read_plugin(bytes, "Patch.esp");
  std::vector<fo4::PluginKey> order;
  order.reserve(masters.size());
  for (const char* master : masters) order.push_back(fo4::PluginKey::from_filename(master));
  plugin = fo4::remap_plugin_masters(std::move(plugin), order);
  return fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
}
}  // namespace
TEST(RemapNonFormIdSlots, DialPriorityAndSubtypeSurviveMasterRemoval) {
  fo4::test::ByteWriter out;
  write_tes4(out, {"Fallout4.esm", "DLC01.esm", "Other.esp"});
  const auto group = fo4::test::begin_group(out, "DIAL", 0);
  const auto record = fo4::test::begin_record(out, "DIAL", 0, 0x00012345);
  fo4::test::ByteWriter priority;
  priority.f32(50.0f);
  fo4::test::write_subrecord(out, "PNAM", priority.bytes);
  fo4::test::write_subrecord(out, "SNAM", std::string_view{"CUST", 4});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  const auto reread = remap_and_reread(out.bytes, {"Fallout4.esm", "Other.esp"});
  const auto* dial = fo4::find_record(reread, fo4::FormKey::parse("012345:Fallout4.esm"));
  ASSERT_NE(dial, nullptr);
  EXPECT_EQ(sub_u32(*dial, "PNAM"), 0x42480000u);
  EXPECT_EQ(sub_u32(*dial, "SNAM"), 0x54535543u);
}
TEST(RemapNonFormIdSlots, NpcNam7FloatSurvivesMasterRemoval) {
  fo4::test::ByteWriter out;
  write_tes4(out, {"Fallout4.esm", "DLC01.esm", "Other.esp"});
  const auto group = fo4::test::begin_group(out, "NPC_", 0);
  const auto record = fo4::test::begin_record(out, "NPC_", 0, 0x00012351);
  fo4::test::write_subrecord(out, "NAM7", u32_bytes(0x02000ABC));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  const auto reread = remap_and_reread(out.bytes, {"Fallout4.esm", "Other.esp"});
  const auto* npc = fo4::find_record(reread, fo4::FormKey::parse("012351:Fallout4.esm"));
  ASSERT_NE(npc, nullptr);
  EXPECT_EQ(sub_u32(*npc, "NAM7"), 0x02000ABCu);
}
TEST(RemapNonFormIdSlots, PackDataInputValueStaysScalarButCombatStyleRemaps) {
  fo4::test::ByteWriter out;
  write_tes4(out, {"Fallout4.esm", "DLC01.esm", "Other.esp"});
  const auto group = fo4::test::begin_group(out, "PACK", 0);
  const auto record = fo4::test::begin_record(out, "PACK", 0, 0x00012346);
  fo4::test::write_subrecord(out, "CNAM", u32_bytes(0x02000ABC));
  fo4::test::write_subrecord(out, "ANAM", std::string_view{"Float\0", 6});
  fo4::test::ByteWriter value;
  value.f32(2.0f);
  fo4::test::write_subrecord(out, "CNAM", value.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  const auto reread = remap_and_reread(out.bytes, {"Fallout4.esm", "Other.esp"});
  const auto* pack = fo4::find_record(reread, fo4::FormKey::parse("012346:Fallout4.esm"));
  ASSERT_NE(pack, nullptr);
  std::vector<std::uint32_t> cnams;
  for (const auto& sub : pack->subrecords) {
    if (sub.signature.to_string() != "CNAM") continue;
    std::uint32_t v = 0;
    std::memcpy(&v, sub.data.data(), 4);
    cnams.push_back(v);
  }
  ASSERT_EQ(cnams.size(), 2u);
  EXPECT_EQ(cnams[0], 0x01000ABCu);
  EXPECT_EQ(cnams[1], 0x40000000u);
}
TEST(RemapNonFormIdSlots, SceneActionScalarsStayButRadioSoundAndTemplateRemap) {
  fo4::test::ByteWriter out;
  write_tes4(out, {"Fallout4.esm", "DLC01.esm", "Other.esp"});
  const auto action = [](std::uint16_t type) {
    return std::vector<std::byte>{std::byte(type & 0xFF), std::byte(type >> 8)};
  };
  const auto group = fo4::test::begin_group(out, "SCEN", 0);
  const auto record = fo4::test::begin_record(out, "SCEN", 0, 0x00012347);
  fo4::test::write_subrecord(out, "ANAM", action(2));
  fo4::test::write_subrecord(out, "TNAM", u32_bytes(0x40000000));
  fo4::test::write_subrecord(out, "ANAM", std::vector<std::byte>{});
  fo4::test::write_subrecord(out, "ANAM", action(0));
  fo4::test::write_subrecord(out, "HTID", u32_bytes(0x02000001));
  fo4::test::write_subrecord(out, "ANAM", std::vector<std::byte>{});
  fo4::test::write_subrecord(out, "ANAM", action(6));
  fo4::test::write_subrecord(out, "HTID", u32_bytes(0x02000ABC));
  fo4::test::write_subrecord(out, "ANAM", std::vector<std::byte>{});
  fo4::test::write_subrecord(out, "TNAM", u32_bytes(0x02000123));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  const auto reread = remap_and_reread(out.bytes, {"Fallout4.esm", "Other.esp"});
  const auto* scen = fo4::find_record(reread, fo4::FormKey::parse("012347:Fallout4.esm"));
  ASSERT_NE(scen, nullptr);
  std::vector<std::uint32_t> values;
  for (const auto& sub : scen->subrecords) {
    if (sub.data.size() != 4) continue;
    std::uint32_t v = 0;
    std::memcpy(&v, sub.data.data(), 4);
    values.push_back(v);
  }
  EXPECT_EQ(values, (std::vector<std::uint32_t>{0x40000000u, 0x02000001u, 0x01000ABCu, 0x01000123u}));
}
TEST(RemapNonFormIdSlots, SceneActionTopicDataRemapsOnlyForDialogueAndRadio) {
  fo4::test::ByteWriter out;
  write_tes4(out, {"Fallout4.esm", "DLC01.esm", "Other.esp"});
  const auto action = [](std::uint16_t type) {
    return std::vector<std::byte>{std::byte(type & 0xFF), std::byte(type >> 8)};
  };
  const auto group = fo4::test::begin_group(out, "SCEN", 0);
  const auto record = fo4::test::begin_record(out, "SCEN", 0, 0x00012353);
  fo4::test::write_subrecord(out, "ANAM", action(0));
  fo4::test::write_subrecord(out, "DATA", u32_bytes(0x02000042));
  fo4::test::write_subrecord(out, "ANAM", std::vector<std::byte>{});
  fo4::test::write_subrecord(out, "ANAM", action(2));
  fo4::test::write_subrecord(out, "DATA", u32_bytes(0x02000043));
  fo4::test::write_subrecord(out, "ANAM", std::vector<std::byte>{});
  fo4::test::write_subrecord(out, "ANAM", action(6));
  fo4::test::write_subrecord(out, "DATA", u32_bytes(0x02000044));
  fo4::test::write_subrecord(out, "ANAM", std::vector<std::byte>{});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  auto plugin = fo4::read_plugin(out.bytes, "Patch.esp");
  const auto* before = fo4::find_record(plugin, fo4::FormKey::parse("012353:Fallout4.esm"));
  ASSERT_NE(before, nullptr);
  const auto original_subs = before->subrecords;
  ASSERT_EQ(original_subs.size(), 9u);
  const auto reread = remap_and_reread(out.bytes, {"Fallout4.esm", "Other.esp"});
  const auto* scen = fo4::find_record(reread, fo4::FormKey::parse("012353:Fallout4.esm"));
  ASSERT_NE(scen, nullptr);
  ASSERT_EQ(scen->subrecords.size(), original_subs.size());
  for (std::size_t i = 0; i < original_subs.size(); ++i) {
    EXPECT_EQ(scen->subrecords[i].signature, original_subs[i].signature);
    if (i == 1) {
      EXPECT_EQ(scen->subrecords[i].data, u32_bytes(0x01000042));
    } else if (i == 7) {
      EXPECT_EQ(scen->subrecords[i].data, u32_bytes(0x01000044));
    } else {
      EXPECT_EQ(scen->subrecords[i].data, original_subs[i].data);
    }
  }
}
TEST(RemapNonFormIdSlots, SoundAndFootstepStringSlotsStayUnchanged) {
  fo4::test::ByteWriter out;
  write_tes4(out, {"Fallout4.esm", "DLC01.esm", "Other.esp"});
  const auto sndr_group = fo4::test::begin_group(out, "SNDR", 0);
  const auto sndr = fo4::test::begin_record(out, "SNDR", 0, 0x00012349);
  fo4::test::write_subrecord(out, "ANAM", u32_bytes(0x02000ABC));
  fo4::test::write_subrecord(out, "NNAM", u32_bytes(0x02000ABC));
  fo4::test::write_subrecord(out, "FNAM", u32_bytes(0x02000ABC));
  fo4::test::end_record(out, sndr);
  fo4::test::end_group(out, sndr_group);
  const auto fstp_group = fo4::test::begin_group(out, "FSTP", 0);
  const auto fstp = fo4::test::begin_record(out, "FSTP", 0, 0x0001234A);
  fo4::test::write_subrecord(out, "ANAM", u32_bytes(0x02000ABC));
  fo4::test::end_record(out, fstp);
  fo4::test::end_group(out, fstp_group);
  const auto reread = remap_and_reread(out.bytes, {"Fallout4.esm", "Other.esp"});
  const auto* sndr_out = fo4::find_record(reread, fo4::FormKey::parse("012349:Fallout4.esm"));
  ASSERT_NE(sndr_out, nullptr);
  EXPECT_EQ(sub_u32(*sndr_out, "ANAM"), 0x02000ABCu);
  EXPECT_EQ(sub_u32(*sndr_out, "NNAM"), 0x02000ABCu);
  EXPECT_EQ(sub_u32(*sndr_out, "FNAM"), 0x02000ABCu);
  const auto* fstp_out = fo4::find_record(reread, fo4::FormKey::parse("01234A:Fallout4.esm"));
  ASSERT_NE(fstp_out, nullptr);
  EXPECT_EQ(sub_u32(*fstp_out, "ANAM"), 0x02000ABCu);
}
TEST(RemapNonFormIdSlots, SopmAndMusicTrackFourByteSlotsStayUnchanged) {
  fo4::test::ByteWriter out;
  write_tes4(out, {"Fallout4.esm", "DLC01.esm", "Other.esp"});
  const auto sopm_group = fo4::test::begin_group(out, "SOPM", 0);
  const auto sopm = fo4::test::begin_record(out, "SOPM", 0, 0x0001234B);
  fo4::test::write_subrecord(out, "MNAM", u32_bytes(0x02000ABC));
  fo4::test::end_record(out, sopm);
  fo4::test::end_group(out, sopm_group);
  const auto must_group = fo4::test::begin_group(out, "MUST", 0);
  const auto must = fo4::test::begin_record(out, "MUST", 0, 0x0001234C);
  fo4::test::write_subrecord(out, "ANAM", u32_bytes(0x02000ABC));
  fo4::test::write_subrecord(out, "BNAM", u32_bytes(0x02000ABC));
  fo4::test::write_subrecord(out, "FNAM", u32_bytes(0x02000ABC));
  fo4::test::end_record(out, must);
  fo4::test::end_group(out, must_group);
  const auto reread = remap_and_reread(out.bytes, {"Fallout4.esm", "Other.esp"});
  const auto* sopm_out = fo4::find_record(reread, fo4::FormKey::parse("01234B:Fallout4.esm"));
  ASSERT_NE(sopm_out, nullptr);
  EXPECT_EQ(sub_u32(*sopm_out, "MNAM"), 0x02000ABCu);
  const auto* must_out = fo4::find_record(reread, fo4::FormKey::parse("01234C:Fallout4.esm"));
  ASSERT_NE(must_out, nullptr);
  EXPECT_EQ(sub_u32(*must_out, "ANAM"), 0x02000ABCu);
  EXPECT_EQ(sub_u32(*must_out, "BNAM"), 0x02000ABCu);
  EXPECT_EQ(sub_u32(*must_out, "FNAM"), 0x02000ABCu);
}
TEST(RemapNonFormIdSlots, InTableScalarsSurviveMasterReorder) {
  fo4::test::ByteWriter out;
  write_tes4(out, {"Fallout4.esm", "DLC01.esm"});
  const auto scen_group = fo4::test::begin_group(out, "SCEN", 0);
  const auto scen = fo4::test::begin_record(out, "SCEN", 0, 0x00012348);
  fo4::test::write_subrecord(out, "WNAM", u32_bytes(350));
  fo4::test::end_record(out, scen);
  fo4::test::end_group(out, scen_group);
  const auto acti_group = fo4::test::begin_group(out, "ACTI", 0);
  const auto acti = fo4::test::begin_record(out, "ACTI", 0, 0x00012349);
  fo4::test::write_subrecord(out, "PNAM", u32_bytes(0x00808080));
  fo4::test::end_record(out, acti);
  fo4::test::end_group(out, acti_group);
  const auto reread = remap_and_reread(out.bytes, {"DLC01.esm", "Fallout4.esm"});
  const auto* scen_record = fo4::find_record(reread, fo4::FormKey::parse("012348:Fallout4.esm"));
  const auto* acti_record = fo4::find_record(reread, fo4::FormKey::parse("012349:Fallout4.esm"));
  ASSERT_NE(scen_record, nullptr);
  ASSERT_NE(acti_record, nullptr);
  EXPECT_EQ(sub_u32(*scen_record, "WNAM"), 350u);
  EXPECT_EQ(sub_u32(*acti_record, "PNAM"), 0x00808080u);
}
TEST(RemapNonFormIdSlots, LocalizedStringIdsSurviveMasterReorder) {
  fo4::test::ByteWriter out;
  write_tes4(out, {"Fallout4.esm", "DLC01.esm"}, 0x80);
  const auto group = fo4::test::begin_group(out, "TERM", 0);
  const auto record = fo4::test::begin_record(out, "TERM", 0, 0x0001234A);
  fo4::test::write_subrecord(out, "WNAM", u32_bytes(0x0000ABCD));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  const auto reread = remap_and_reread(out.bytes, {"DLC01.esm", "Fallout4.esm"});
  const auto* term = fo4::find_record(reread, fo4::FormKey::parse("01234A:Fallout4.esm"));
  ASSERT_NE(term, nullptr);
  EXPECT_EQ(sub_u32(*term, "WNAM"), 0x0000ABCDu);
}
TEST(RemapNonFormIdSlots, NoneSentinelAndUndecodedSlotsSurviveMasterReorder) {
  fo4::test::ByteWriter out;
  write_tes4(out, {"Fallout4.esm", "DLC01.esm"});
  const auto one = [&](std::string_view signature, std::uint32_t id, std::string_view sub, std::uint32_t value) {
    const auto group = fo4::test::begin_group(out, signature, 0);
    const auto record = fo4::test::begin_record(out, signature, 0, id);
    fo4::test::write_subrecord(out, sub, u32_bytes(value));
    fo4::test::end_record(out, record);
    fo4::test::end_group(out, group);
  };
  one("EQUP", 0x00012350, "ANAM", 0xFFFFFFFFu);
  one("WRLD", 0x00012351, "NAM4", 0x43E10000u);
  one("TACT", 0x00012352, "PNAM", 0x00000123u);
  const auto reread = remap_and_reread(out.bytes, {"DLC01.esm", "Fallout4.esm"});
  const auto value = [&](std::string_view key, std::string_view sub) {
    const auto* record = fo4::find_record(reread, fo4::FormKey::parse(key));
    return record == nullptr ? 0u : sub_u32(*record, sub);
  };
  EXPECT_EQ(value("012350:Fallout4.esm", "ANAM"), 0xFFFFFFFFu);
  EXPECT_EQ(value("012351:Fallout4.esm", "NAM4"), 0x43E10000u);
  EXPECT_EQ(value("012352:Fallout4.esm", "PNAM"), 0x00000123u);
}
TEST(RemapNonFormIdSlots, NoneSentinelIsNotALinkWhenCopyingAnOverride) {
  const auto plugin_bytes = [](bool with_record) {
    fo4::test::ByteWriter out;
    write_tes4(out, {"Fallout4.esm"}, 0, with_record ? 1u : 0u);
    if (with_record) {
      const auto group = fo4::test::begin_group(out, "EQUP", 0);
      const auto record = fo4::test::begin_record(out, "EQUP", 0, 0x00012350);
      fo4::test::write_subrecord(out, "ANAM", u32_bytes(0xFFFFFFFFu));
      fo4::test::end_record(out, record);
      fo4::test::end_group(out, group);
    }
    return out.bytes;
  };
  const auto source = fo4::read_plugin(plugin_bytes(true), "Source.esp");
  const auto key = fo4::FormKey::parse("012350:Fallout4.esm");
  const auto links = fo4::collect_form_links(source);
  const auto anam = std::find_if(links.begin(), links.end(), [](const fo4::FormLinkHit& hit) {
    return hit.subrecord.to_string() == "ANAM";
  });
  ASSERT_NE(anam, links.end());
  EXPECT_EQ(anam->raw.value(), 0xFFFFFFFFu);
  EXPECT_TRUE(anam->key.owner().empty());
  const fo4::Plugin* order[] = {&source};
  const auto graph = fo4::ConflictGraph::build(order);
  EXPECT_TRUE(graph.references_from(key).empty());
  auto patch = fo4::read_plugin(plugin_bytes(false), "Patch.esp");
  ASSERT_EQ(fo4::copy_record_as_override(patch, source, key, false), fo4::RecordCopyStatus::inserted);
  ASSERT_EQ(patch.header.masters.size(), 1u);
  EXPECT_EQ(patch.header.masters[0].key, fo4::PluginKey::from_filename("Fallout4.esm"));
}
TEST(RemapNonFormIdSlots, FactionRankNumberSurvivesMasterReorder) {
  fo4::test::ByteWriter out;
  write_tes4(out, {"Fallout4.esm", "DLC01.esm"});
  const auto group = fo4::test::begin_group(out, "FACT", 0);
  const auto record = fo4::test::begin_record(out, "FACT", 0, 0x0001234B);
  fo4::test::write_subrecord(out, "RNAM", u32_bytes(3));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  const auto reread = remap_and_reread(out.bytes, {"DLC01.esm", "Fallout4.esm"});
  const auto* faction = fo4::find_record(reread, fo4::FormKey::parse("01234B:Fallout4.esm"));
  ASSERT_NE(faction, nullptr);
  EXPECT_EQ(sub_u32(*faction, "RNAM"), 3u);
  const auto links = fo4::collect_form_links(reread);
  EXPECT_TRUE(std::none_of(links.begin(), links.end(), [](const fo4::FormLinkHit& hit) {
    return hit.subrecord.to_string() == "RNAM";
  }));
}
TEST(RemapNonFormIdSlots, FloraActivateTextStringIdSurvivesMasterReorder) {
  fo4::test::ByteWriter out;
  write_tes4(out, {"Fallout4.esm", "DLC01.esm"}, 0x80);
  const auto group = fo4::test::begin_group(out, "FLOR", 0);
  const auto record = fo4::test::begin_record(out, "FLOR", 0, 0x0001234C);
  fo4::test::write_subrecord(out, "RNAM", u32_bytes(0x0000ABCD));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  const auto reread = remap_and_reread(out.bytes, {"DLC01.esm", "Fallout4.esm"});
  const auto* flor = fo4::find_record(reread, fo4::FormKey::parse("01234C:Fallout4.esm"));
  ASSERT_NE(flor, nullptr);
  EXPECT_EQ(sub_u32(*flor, "RNAM"), 0x0000ABCDu);
}
TEST(RemapNonFormIdSlots, ClimateSunTexturePathSurvivesMasterReorder) {
  fo4::test::ByteWriter out;
  write_tes4(out, {"Fallout4.esm", "DLC01.esm"});
  const auto group = fo4::test::begin_group(out, "CLMT", 0);
  const auto record = fo4::test::begin_record(out, "CLMT", 0, 0x0001234D);
  fo4::test::write_subrecord(out, "FNAM", std::string_view{"a.d\0", 4});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  const auto reread = remap_and_reread(out.bytes, {"DLC01.esm", "Fallout4.esm"});
  const auto* climate = fo4::find_record(reread, fo4::FormKey::parse("01234D:Fallout4.esm"));
  ASSERT_NE(climate, nullptr);
  EXPECT_EQ(sub_u32(*climate, "FNAM"), 0x00642E61u);
}
TEST(RemapNonFormIdSlots, WaterNoiseTexturePathSurvivesMasterReorder) {
  fo4::test::ByteWriter out;
  write_tes4(out, {"Fallout4.esm", "DLC01.esm"});
  const auto group = fo4::test::begin_group(out, "WATR", 0);
  const auto record = fo4::test::begin_record(out, "WATR", 0, 0x0001234E);
  fo4::test::write_subrecord(out, "NAM2", std::string_view{"a.d\0", 4});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  const auto reread = remap_and_reread(out.bytes, {"DLC01.esm", "Fallout4.esm"});
  const auto* water = fo4::find_record(reread, fo4::FormKey::parse("01234E:Fallout4.esm"));
  ASSERT_NE(water, nullptr);
  EXPECT_EQ(sub_u32(*water, "NAM2"), 0x00642E61u);
}
}  // namespace sec_test_remap_non_formid_slots
