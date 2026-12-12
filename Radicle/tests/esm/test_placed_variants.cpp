#include "fo4/forms/placed_reference.hpp"
#include "fo4/plugin/mutation.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/schema/formlink_lists.hpp"
#include "fo4/schema/scalar.hpp"
#include "plugin_bytes.hpp"
#include "fo4/forms/placed_projectile.hpp"
#include "typed_record_testing.hpp"

#include <gtest/gtest.h>

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <string>
#include <string_view>
#include <vector>

namespace {

constexpr std::array<std::string_view, 8> kVariants{
    "PARW", "PBAR", "PBEA", "PCON", "PFLA", "PGRE", "PHZD", "PMIS"};
constexpr std::uint32_t kCellLocal = 0x800;
constexpr std::uint32_t kAddnLocal = 0x900;
constexpr std::uint32_t kVariantLocal = 0x810;
constexpr std::uint32_t kReferenceLocal = 0x801;

fo4::FormKey local_key(std::uint32_t id) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Patch.esp"), fo4::LocalFormId{id}};
}

fo4::FormKey master_key(std::uint32_t id) {
  return fo4::FormKey{fo4::PluginKey::from_filename("Fallout4.esm"), fo4::LocalFormId{id}};
}

std::string label_of(std::uint32_t value) {
  std::string out;
  for (int shift = 0; shift < 32; shift += 8) out.push_back(static_cast<char>(value >> shift));
  return out;
}

void write_u32(fo4::test::ByteWriter& out, std::string_view signature, std::uint32_t value) {
  fo4::test::ByteWriter data;
  data.u32(value);
  fo4::test::write_subrecord(out, signature, data.bytes);
}

std::uint32_t subrecord_u32(const fo4::Record& record, std::string_view signature) {
  for (const auto& sub : record.subrecords) {
    if (sub.signature != fo4::Signature::from_string(signature)) continue;
    std::uint32_t value = 0;
    std::memcpy(&value, sub.data.data(), sizeof(value));
    return value;
  }
  return 0;
}

void write_placed(fo4::test::ByteWriter& out,
                  std::string_view signature,
                  std::uint32_t local,
                  std::uint32_t base) {
  const auto at = fo4::test::begin_record(out, signature, 0, 0x01000000u | local);
  write_u32(out, "NAME", base);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Placed\0", 7});
  fo4::test::ByteWriter transform;
  for (const float value : {1.0f, 2.0f, 3.0f, 0.0f, 0.0f, 0.5f}) transform.f32(value);
  fo4::test::write_subrecord(out, "DATA", transform.bytes);
  fo4::test::ByteWriter enable;
  enable.u32(0);
  enable.u32(0);
  fo4::test::write_subrecord(out, "XESP", enable.bytes);
  fo4::test::ByteWriter owner;
  owner.u32(0x903);
  owner.u32(0);
  owner.u32(0);
  fo4::test::write_subrecord(out, "XOWN", owner.bytes);
  write_u32(out, "XHLT", 100);
  fo4::test::ByteWriter scale;
  scale.f32(2.0f);
  fo4::test::write_subrecord(out, "XSCL", scale.bytes);
  fo4::test::end_record(out, at);
}

void write_addn(fo4::test::ByteWriter& out) {
  const auto at = fo4::test::begin_record(out, "ADDN", 0, 0x01000000u | kAddnLocal);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Addon\0", 6});
  write_u32(out, "DATA", 284);
  write_u32(out, "SNAM", 0x905);
  write_u32(out, "LNAM", 0x906);
  fo4::test::ByteWriter flags;
  flags.u16(10);
  flags.u16(1);
  fo4::test::write_subrecord(out, "DNAM", flags.bytes);
  fo4::test::end_record(out, at);
}

std::vector<std::byte> make_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  fo4::test::ByteWriter master_data;
  master_data.u32(0);
  master_data.u32(0);
  fo4::test::write_subrecord(out, "DATA", master_data.bytes);
  fo4::test::end_record(out, tes4);

  const auto addn_group = fo4::test::begin_group(out, "ADDN", 0);
  write_addn(out);
  fo4::test::end_group(out, addn_group);

  const auto cell_group = fo4::test::begin_group(out, "CELL", 0);
  const auto cell = fo4::test::begin_record(out, "CELL", 0, 0x01000000u | kCellLocal);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Garden\0", 7});
  fo4::test::end_record(out, cell);
  const auto label = label_of(0x01000000u | kCellLocal);
  const auto children = fo4::test::begin_group(out, label, 6);
  const auto persistent = fo4::test::begin_group(out, label, 8);
  write_placed(out, "REFR", kReferenceLocal, 0x900);
  fo4::test::end_group(out, persistent);
  const auto temporary = fo4::test::begin_group(out, label, 9);
  for (std::size_t i = 0; i < kVariants.size(); ++i) {
    write_placed(out, kVariants[i], kVariantLocal + static_cast<std::uint32_t>(i), 0x900);
  }
  fo4::test::end_group(out, temporary);
  fo4::test::end_group(out, children);
  fo4::test::end_group(out, cell_group);
  return out.bytes;
}

}  // namespace

TEST(PlacedVariants, CellListingDecodesEveryVariantAsVariant) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto refs = fo4::forms::placed_references_for_cell(plugin, local_key(kCellLocal));
  ASSERT_EQ(refs.size(), 1 + kVariants.size());
  EXPECT_EQ(refs[0].kind, fo4::forms::PlacedReferenceKind::object);
  for (std::size_t i = 0; i < kVariants.size(); ++i) {
    const auto& ref = refs[i + 1];
    EXPECT_EQ(ref.kind, fo4::forms::PlacedReferenceKind::variant) << kVariants[i];
    ASSERT_TRUE(ref.base.has_value()) << kVariants[i];
    EXPECT_EQ(*ref.base, master_key(0x900)) << kVariants[i];
    EXPECT_EQ(ref.transform.x, 1.0f);
    EXPECT_EQ(ref.transform.y, 2.0f);
    EXPECT_EQ(ref.transform.z, 3.0f);
    EXPECT_EQ(ref.transform.rz, 0.5f);
    EXPECT_EQ(ref.scale, 2.0f);
    EXPECT_FALSE(ref.persistent);
  }
}

TEST(PlacedVariants, DecodeSkipsAddonNodeBecauseItIsNotAReference) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto* addn = fo4::find_record(plugin, local_key(kAddnLocal));
  ASSERT_NE(addn, nullptr);
  EXPECT_FALSE(fo4::forms::decode_placed_reference(plugin, *addn).has_value());
}

TEST(PlacedVariants, EveryScalarAndFormLinkRowReadsItsSubrecord) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  std::size_t scalar_rows = 0;
  std::size_t link_rows = 0;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    for (const auto& field : fo4::schema::scalar_fields(record.header.signature)) {
      for (const auto& sub : record.subrecords) {
        if (sub.signature != field.scalar.subrecord) continue;
        const auto bytes = fo4::schema::scalar_field_bytes(sub.data, field.scalar);
        EXPECT_FALSE(bytes.empty()) << field.path;
        static_cast<void>(fo4::schema::decode_scalar(bytes, field.scalar));
        ++scalar_rows;
      }
    }
    for (const auto& field : fo4::schema::formlink_fields(record.header.signature)) {
      for (const auto& sub : record.subrecords) {
        if (sub.signature != field.subrecord) continue;
        EXPECT_GE(sub.data.size(), field.offset + 4) << field.path;
        ++link_rows;
      }
    }
  });
  EXPECT_EQ(scalar_rows, kVariants.size() * 10u + 10u + 3u);
  EXPECT_EQ(link_rows, kVariants.size() * 3u + 3u + 2u);
}

TEST(PlacedVariants, EditsOneScalarAndOneLinkPerRecordAndRoundTrips) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  for (std::size_t i = 0; i < kVariants.size(); ++i) {
    const auto signature = fo4::Signature::from_string(kVariants[i]);
    const auto prefix = std::string(kVariants[i]);
    const auto key = local_key(kVariantLocal + static_cast<std::uint32_t>(i));
    const auto health = fo4::schema::scalar_field_descriptor(signature, prefix + "\\HealthPercent");
    const auto scale = fo4::schema::scalar_field_descriptor(signature, prefix + "\\Scale");
    const auto base = fo4::schema::formlink_field_descriptor(signature, prefix + "\\Base");
    const auto owner = fo4::schema::formlink_field_descriptor(signature, prefix + "\\Owner");
    ASSERT_TRUE(health.has_value() && scale.has_value() && base.has_value() && owner.has_value());
    EXPECT_EQ(fo4::set_record_scalar(plugin, key, *health, 0, "50"),
              fo4::ScalarMutationStatus::updated);
    EXPECT_EQ(fo4::set_record_scalar(plugin, key, *scale, 0, "3.5"),
              fo4::ScalarMutationStatus::updated);
    EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *base, 0, master_key(0x901)),
              fo4::FormLinkFieldMutationStatus::updated);
    EXPECT_EQ(fo4::set_record_formlink_field(plugin, key, *owner, 0, master_key(0x902)),
              fo4::FormLinkFieldMutationStatus::updated);
  }

  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  for (std::size_t i = 0; i < kVariants.size(); ++i) {
    const auto* record = fo4::find_record(reread, local_key(kVariantLocal + static_cast<std::uint32_t>(i)));
    ASSERT_NE(record, nullptr) << kVariants[i];
    const auto view = fo4::forms::decode_placed_reference(reread, *record);
    ASSERT_TRUE(view.has_value()) << kVariants[i];
    EXPECT_EQ(view->kind, fo4::forms::PlacedReferenceKind::variant) << kVariants[i];
    ASSERT_TRUE(view->base.has_value()) << kVariants[i];
    EXPECT_EQ(*view->base, master_key(0x901)) << kVariants[i];
    EXPECT_EQ(view->scale, 3.5f) << kVariants[i];
    EXPECT_EQ(subrecord_u32(*record, "XHLT"), 50u) << kVariants[i];
    EXPECT_EQ(subrecord_u32(*record, "XOWN"), 0x902u) << kVariants[i];
  }
}

TEST(PlacedVariants, EditsAddonIndexAndSoundLinkAndRoundTrips) {
  auto plugin = fo4::read_plugin(make_plugin(), "Patch.esp");
  const auto addn = fo4::Signature::from_string("ADDN");
  const auto index = fo4::schema::scalar_field_descriptor(addn, "ADDN\\Index");
  const auto sound = fo4::schema::formlink_field_descriptor(addn, "ADDN\\Sound");
  ASSERT_TRUE(index.has_value() && sound.has_value());
  EXPECT_EQ(fo4::set_record_scalar(plugin, local_key(kAddnLocal), *index, 0, "300"),
            fo4::ScalarMutationStatus::updated);
  EXPECT_EQ(fo4::set_record_formlink_field(plugin, local_key(kAddnLocal), *sound, 0, master_key(0x907)),
            fo4::FormLinkFieldMutationStatus::updated);

  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, local_key(kAddnLocal));
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(subrecord_u32(*record, "DATA"), 300u);
  EXPECT_EQ(subrecord_u32(*record, "SNAM"), 0x907u);
}

namespace typed_placed_projectile {

namespace {

using fo4::FormKey;
using fo4::forms::TypedRecordError;
using fo4::test::ByteWriter;
using fo4::test::expect_same_subrecords;
using fo4::test::typed_key;
using fo4::test::typed_link;
using fo4::test::typed_plugin;
using fo4::test::typed_zstr;

std::vector<std::byte> u32_bytes(std::uint32_t value) {
  ByteWriter w;
  w.u32(value);
  return w.bytes;
}

std::vector<std::byte> float_bytes(float value) {
  ByteWriter w;
  w.f32(value);
  return w.bytes;
}

std::vector<std::byte> vec3(float a, float b, float c) {
  ByteWriter w;
  w.f32(a);
  w.f32(b);
  w.f32(c);
  return w.bytes;
}

std::vector<std::byte> placement() {
  ByteWriter w;
  for (const float v : {1.0F, 2.0F, 3.0F, 0.1F, 0.2F, 0.3F}) w.f32(v);
  return w.bytes;
}

std::vector<std::byte> pair32(std::uint32_t a, std::uint32_t b) {
  ByteWriter w;
  w.u32(a);
  w.u32(b);
  return w.bytes;
}

std::vector<std::byte> xesp() {
  ByteWriter w;
  w.u32(0x801);
  w.u8(3);
  w.u8(7);
  w.u8(8);
  w.u8(9);
  return w.bytes;
}

std::vector<std::byte> xown() {
  ByteWriter w;
  w.u32(0x802);
  w.u32(0xAABBCCDD);
  w.u8(1);
  w.u8(4);
  w.u8(5);
  w.u8(6);
  return w.bytes;
}

std::vector<fo4::test::TypedSub> every_field() {
  return {{"EDID", typed_zstr("TestPlaced")},
          {"VMAD", {std::byte{6}, std::byte{0}, std::byte{2}, std::byte{0}, std::byte{0}, std::byte{0}}},
          {"NAME", typed_link(0x803)},
          {"XEZN", typed_link(0x804)},
          {"XHTW", float_bytes(0.5F)},
          {"XFVC", float_bytes(1.5F)},
          {"XPWR", pair32(0x805, 2)},
          {"XPWR", typed_link(0x806)},
          {"XLKR", pair32(0x807, 0x808)},
          {"XLKR", pair32(0, 0x809)},
          {"XAPD", {std::byte{1}}},
          {"XAPR", [] { ByteWriter w; w.u32(0x80A); w.f32(2.5F); return w.bytes; }()},
          {"XASP", typed_link(0x80B)},
          {"XATP", {}},
          {"XAMC", u32_bytes(12)},
          {"XLKT", {}},
          {"XLYR", typed_link(0x80C)},
          {"XMSP", typed_link(0x80D)},
          {"XRFG", typed_link(0x80E)},
          {"XCVR", vec3(1.0F, 2.0F, 3.0F)},
          {"XESP", xesp()},
          {"XOWN", xown()},
          {"XRNK", u32_bytes(0xFFFFFFFE)},
          {"XRGD", [] {
             ByteWriter w;
             for (const std::uint8_t bone : {std::uint8_t{7}, std::uint8_t{8}}) {
               w.u8(bone);
               w.u8(1);
               w.u8(2);
               w.u8(3);
               for (std::size_t i = 0; i < 6; ++i) w.f32(static_cast<float>(bone) + static_cast<float>(i));
             }
             return w.bytes;
           }()},
          {"XRGB", vec3(4.0F, 5.0F, 6.0F)},
          {"XHLT", u32_bytes(80)},
          {"XEMI", typed_link(0x80F)},
          {"XMBR", typed_link(0x810)},
          {"XIS2", {}},
          {"XLRT", pair32(0x811, 0)},
          {"XLRL", typed_link(0x812)},
          {"XSCL", float_bytes(1.25F)},
          {"XLOD", vec3(7.0F, 8.0F, 9.0F)},
          {"DATA", placement()},
          {"MNAM", typed_zstr("note")}};
}

}  // namespace

TEST(PlacedProjectile, DecodesEveryField) {
  const auto plugin = typed_plugin("PGRE", every_field());
  const auto ref = fo4::forms::decode_placed_projectile(plugin, typed_key());
  EXPECT_EQ(ref.editor_id, "TestPlaced");
  EXPECT_EQ(ref.script_data->size(), 6u);
  EXPECT_EQ(ref.projectile, FormKey::parse("000803:Patch.esp"));
  EXPECT_EQ(ref.encounter_zone, FormKey::parse("000804:Patch.esp"));
  EXPECT_EQ(ref.head_tracking_weight, 0.5F);
  EXPECT_EQ(ref.favor_cost, 1.5F);
  ASSERT_EQ(ref.water_effects.size(), 2u);
  EXPECT_EQ(ref.water_effects[0].type, 2u);
  EXPECT_FALSE(ref.water_effects[1].type.has_value());
  ASSERT_EQ(ref.linked_references.size(), 2u);
  EXPECT_EQ(ref.linked_references[0].reference, FormKey::parse("000808:Patch.esp"));
  EXPECT_TRUE(ref.linked_references[1].keyword_or_reference.owner().empty());
  EXPECT_EQ(ref.parent_activate_only, 1u);
  ASSERT_EQ(ref.activate_parents.size(), 1u);
  EXPECT_EQ(ref.activate_parents[0].delay, 2.5F);
  EXPECT_EQ(ref.acoustic_parent, FormKey::parse("00080B:Patch.esp"));
  EXPECT_TRUE(ref.has_activation_point);
  EXPECT_EQ(ref.ammo_count, 12u);
  EXPECT_TRUE(ref.has_linked_ref_transient);
  EXPECT_EQ(ref.layer, FormKey::parse("00080C:Patch.esp"));
  EXPECT_EQ(ref.material_swap, FormKey::parse("00080D:Patch.esp"));
  EXPECT_EQ(ref.reference_group, FormKey::parse("00080E:Patch.esp"));
  EXPECT_EQ((*ref.water_current_zone)[2], 3.0F);
  ASSERT_TRUE(ref.enable_parent.has_value());
  EXPECT_EQ(ref.enable_parent->flags, 3u);
  EXPECT_EQ(ref.enable_parent->reserved[2], 9u);
  ASSERT_TRUE(ref.ownership.has_value());
  EXPECT_EQ(ref.ownership->owner, FormKey::parse("000802:Patch.esp"));
  EXPECT_EQ(ref.ownership->reserved_after_owner, 0xAABBCCDDu);
  EXPECT_EQ(ref.ownership->no_crime, 1u);
  EXPECT_EQ(ref.ownership->reserved_after_no_crime[2], 6u);
  EXPECT_EQ(ref.faction_rank, -2);
  ASSERT_EQ(ref.ragdoll_bones->size(), 2u);
  EXPECT_EQ((*ref.ragdoll_bones)[1].bone_id, 8u);
  EXPECT_EQ((*ref.ragdoll_bones)[1].reserved[2], 3u);
  EXPECT_EQ((*ref.ragdoll_bones)[0].position[2], 9.0F);
  EXPECT_EQ((*ref.ragdoll_bones)[1].rotation[2], 13.0F);
  EXPECT_EQ((*ref.biped_rotation)[0], 4.0F);
  EXPECT_EQ(ref.health_percent, 80u);
  EXPECT_EQ(ref.emittance, FormKey::parse("00080F:Patch.esp"));
  EXPECT_EQ(ref.multibound_reference, FormKey::parse("000810:Patch.esp"));
  EXPECT_TRUE(ref.ignored_by_sandbox);
  ASSERT_EQ(ref.location_ref_types->size(), 2u);
  EXPECT_EQ(ref.location_reference, FormKey::parse("000812:Patch.esp"));
  EXPECT_EQ(ref.scale, 1.25F);
  EXPECT_EQ((*ref.distant_lod)[1], 8.0F);
  EXPECT_EQ(ref.placement->position[2], 3.0F);
  EXPECT_EQ(ref.placement->rotation[0], 0.1F);
  EXPECT_EQ(ref.comments, "note");
}

TEST(PlacedProjectile, EveryShapeReencodesByteForByte) {
  for (const char* signature : {"PARW", "PBAR", "PBEA", "PCON", "PFLA", "PGRE", "PHZD", "PMIS"}) {
    const auto plugin = typed_plugin(signature, every_field());
    expect_same_subrecords(plugin, fo4::forms::encode_placed_projectile(
                                       plugin, fo4::forms::decode_placed_projectile(plugin, typed_key())));
  }
}

TEST(PlacedProjectile, KeepsTheStoredFieldOrder) {
  const auto plugin = typed_plugin("PGRE", {{"NAME", typed_link(0x803)},
                                            {"XOWN", xown()},
                                            {"XLYR", typed_link(0x80C)},
                                            {"XESP", xesp()},
                                            {"DATA", placement()}});
  const auto ref = fo4::forms::decode_placed_projectile(plugin, typed_key());
  EXPECT_FALSE(ref.editor_id.has_value());
  ASSERT_EQ(ref.stored_order.size(), 5u);
  EXPECT_EQ(ref.stored_order[1], "XOWN");
  expect_same_subrecords(plugin, fo4::forms::encode_placed_projectile(plugin, ref));
}

TEST(PlacedProjectile, FieldsAddedAfterDecodeFollowXEditOrder) {
  const auto plugin = typed_plugin("PHZD", {{"XLYR", typed_link(0x80C)}, {"NAME", typed_link(0x803)}, {"DATA", placement()}});
  auto ref = fo4::forms::decode_placed_projectile(plugin, typed_key());
  ref.scale = 2.0F;
  ref.editor_id = "Added";
  const auto encoded = fo4::forms::encode_placed_projectile(plugin, ref);
  ASSERT_EQ(encoded.size(), 5u);
  EXPECT_EQ(encoded[0].signature.to_string(), "XLYR");
  EXPECT_EQ(encoded[1].signature.to_string(), "NAME");
  EXPECT_EQ(encoded[2].signature.to_string(), "DATA");
  EXPECT_EQ(encoded[3].signature.to_string(), "EDID");
  EXPECT_EQ(encoded[4].signature.to_string(), "XSCL");

  auto fresh = ref;
  fresh.stored_order.clear();
  const auto canonical = fo4::forms::encode_placed_projectile(plugin, fresh);
  EXPECT_EQ(canonical[0].signature.to_string(), "EDID");
  EXPECT_EQ(canonical[1].signature.to_string(), "NAME");
  EXPECT_EQ(canonical[2].signature.to_string(), "XLYR");
  EXPECT_EQ(canonical[3].signature.to_string(), "XSCL");
  EXPECT_EQ(canonical[4].signature.to_string(), "DATA");
}

TEST(PlacedProjectile, DeletedRecordWithOnlyANameRoundTrips) {
  const auto plugin = typed_plugin("PHZD", {{"NAME", typed_link(0x803)}});
  const auto ref = fo4::forms::decode_placed_projectile(plugin, typed_key());
  EXPECT_FALSE(ref.placement.has_value());
  expect_same_subrecords(plugin, fo4::forms::encode_placed_projectile(plugin, ref));
}

TEST(PlacedProjectile, RefusesMalformedRecords) {
  EXPECT_THROW(fo4::forms::decode_placed_projectile(typed_plugin("REFR", {{"NAME", typed_link(1)}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_placed_projectile(
                   typed_plugin("PGRE", {{"NAME", typed_link(1)}, {"XLYR", typed_link(2)}, {"NAME", typed_link(1)}}),
                   typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_placed_projectile(
                   typed_plugin("PGRE", {{"XLKR", pair32(1, 2)}, {"XLYR", typed_link(2)}, {"XLKR", pair32(1, 2)}}),
                   typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_placed_projectile(typed_plugin("PGRE", {{"DATA", float_bytes(1.0F)}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_placed_projectile(typed_plugin("PGRE", {{"XOWN", typed_link(1)}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_placed_projectile(typed_plugin("PGRE", {{"ZZZZ", typed_link(1)}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_placed_projectile(typed_plugin("PGRE", {{"XATP", typed_link(1)}}), typed_key()),
               TypedRecordError);
  EXPECT_THROW(fo4::forms::decode_placed_projectile(
                   typed_plugin("PGRE", {{"XRGD", std::vector<std::byte>(27)}}), typed_key()),
               TypedRecordError);
}

}  // namespace typed_placed_projectile
