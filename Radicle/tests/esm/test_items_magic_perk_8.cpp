#include "esm_test_helpers.hpp"
#include "fo4/forms/perk.hpp"
#include "fo4/forms/proj_expl_hazd.hpp"
#include "fo4/schema/condition_scopes.hpp"
#include "fo4/schema/form_links.hpp"

namespace sec_test_proj_expl_hazd_creation {
namespace {
std::vector<std::byte> make_target(std::string_view existing_signature) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 2, 0x801, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, existing_signature, 0);
  const auto record = fo4::test::begin_record(out, existing_signature, 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"ExistingTarget\0", 15});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
const fo4::Subrecord* find_subrecord(const fo4::Record& record, std::string_view signature) {
  for (const auto& sub : record.subrecords) { if (sub.signature.to_string() == signature) return &sub; }
  return nullptr;
}
}  // namespace
TEST(ProjExplHazdCreation, ProjectileWritesTheMeasuredNinetyThreeByteDnam) {
  auto plugin = fo4::read_plugin(make_target("EXPL"), "Patch.esp");
  fo4::forms::ProjectileCreation creation;
  creation.editor_id = "TestProjectile";
  creation.speed = 12000.0F;
  creation.range = 4096.0F;
  creation.explosion_type = fo4::FormKey::parse("000800:Patch.esp");
  creation.tracer_frequency = 4;
  creation.muzzle_flash_model = "Effects\\MuzPistolSmall01.nif";
  creation.sound_level = 2;
  const auto key = fo4::forms::create_projectile(plugin, creation);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(record->header.signature.to_string(), "PROJ");
  const auto* dnam = find_subrecord(*record, "DNAM");
  ASSERT_NE(dnam, nullptr);
  EXPECT_EQ(dnam->data.size(), fo4::forms::k_proj_dnam_size);
  const auto* data = find_subrecord(*record, "DATA");
  ASSERT_NE(data, nullptr);
  EXPECT_TRUE(data->data.empty());
  const auto decoded = fo4::forms::decode_projectile(reread, key);
  EXPECT_EQ(decoded.speed, 12000.0F);
  EXPECT_EQ(decoded.range, 4096.0F);
  EXPECT_EQ(decoded.explosion_type, creation.explosion_type);
  EXPECT_EQ(decoded.tracer_frequency, 4u);
  EXPECT_EQ(decoded.muzzle_flash_model, creation.muzzle_flash_model);
  EXPECT_EQ(decoded.sound_level, 2u);
  EXPECT_EQ(decoded.editor_id, "TestProjectile");
}
TEST(ProjExplHazdCreation, ProjectileRoundTripsTheUnalignedVatsSlot) {
  auto plugin = fo4::read_plugin(make_target("PROJ"), "Patch.esp");
  fo4::forms::ProjectileCreation creation;
  creation.editor_id = "VatsHost";
  creation.vats_projectile = fo4::FormKey::parse("000800:Patch.esp");
  creation.tracer_frequency = 1;
  const auto key = fo4::forms::create_projectile(plugin, creation);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto decoded = fo4::forms::decode_projectile(reread, key);
  EXPECT_EQ(decoded.vats_projectile, creation.vats_projectile);
  EXPECT_EQ(decoded.tracer_frequency, 1u);
  // The neighbouring byte must not be disturbed by the unaligned write.
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  const auto* dnam = find_subrecord(*record, "DNAM");
  ASSERT_NE(dnam, nullptr);
  ASSERT_EQ(dnam->data.size(), fo4::forms::k_proj_dnam_size);
  EXPECT_EQ(std::to_integer<std::uint8_t>(dnam->data[88]), 1u);
}
TEST(ProjExplHazdCreation, ProjectileFlagsAndTypeOccupySeparateLeadingWords) {
  auto plugin = fo4::read_plugin(make_target("EXPL"), "Patch.esp");
  fo4::forms::ProjectileCreation creation;
  creation.editor_id = "SplitProjectile";
  creation.flags = 0x0005;
  creation.type = 0x0040;
  creation.explosion_type = fo4::FormKey::parse("000800:Patch.esp");
  const auto key = fo4::forms::create_projectile(plugin, creation);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  const auto* dnam = find_subrecord(*record, "DNAM");
  ASSERT_NE(dnam, nullptr);
  ASSERT_EQ(dnam->data.size(), fo4::forms::k_proj_dnam_size);
  EXPECT_EQ(std::to_integer<std::uint8_t>(dnam->data[0]), 0x05u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(dnam->data[1]), 0x00u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(dnam->data[2]), 0x40u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(dnam->data[3]), 0x00u);
  const auto decoded = fo4::forms::decode_projectile(reread, key);
  EXPECT_EQ(decoded.flags, 0x0005u);
  EXPECT_EQ(decoded.type, 0x0040u);
}
TEST(ProjExplHazdCreation, ProjectileTypeDefaultsToMissile) {
  auto plugin = fo4::read_plugin(make_target("EXPL"), "Patch.esp");
  fo4::forms::ProjectileCreation creation;
  creation.editor_id = "DefaultProjectile";
  creation.explosion_type = fo4::FormKey::parse("000800:Patch.esp");
  const auto key = fo4::forms::create_projectile(plugin, creation);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  const auto* dnam = find_subrecord(*record, "DNAM");
  ASSERT_NE(dnam, nullptr);
  ASSERT_EQ(dnam->data.size(), fo4::forms::k_proj_dnam_size);
  EXPECT_EQ(std::to_integer<std::uint8_t>(dnam->data[0]), 0x00u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(dnam->data[1]), 0x00u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(dnam->data[2]), 0x01u);
  EXPECT_EQ(std::to_integer<std::uint8_t>(dnam->data[3]), 0x00u);
}
TEST(ProjExplHazdCreation, ProjectileFlagsRefuseValuesPastU16AndTypeIsTheSecondWord) {
  const auto flags = fo4::schema::scalar_field_descriptor("PROJ\\Flags");
  ASSERT_TRUE(flags.has_value());
  EXPECT_EQ(fo4::schema::encode_scalar("65535", flags->scalar), (std::vector<std::byte>{std::byte{0xFF}, std::byte{0xFF}}));
  EXPECT_THROW(fo4::schema::encode_scalar("65536", flags->scalar), fo4::schema::ScalarError);
  const auto type = fo4::schema::scalar_field_descriptor("PROJ\\Type");
  ASSERT_TRUE(type.has_value());
  std::vector<std::byte> dnam(fo4::forms::k_proj_dnam_size, std::byte{0});
  fo4::schema::patch_scalar_field(dnam, type->scalar, fo4::schema::encode_scalar("64", type->scalar));
  EXPECT_EQ(dnam[0], std::byte{0x00});
  EXPECT_EQ(dnam[1], std::byte{0x00});
  EXPECT_EQ(dnam[2], std::byte{0x40});
  EXPECT_EQ(dnam[3], std::byte{0x00});
  EXPECT_EQ(fo4::schema::decode_scalar(fo4::schema::scalar_field_bytes(dnam, type->scalar), type->scalar), "64");
}
// Regression: the engine looks these bits up by name; a shifted or invented bit changes projectile behaviour.
TEST(ProjExplHazdCreation, ProjectileFlagNamesFollowTheEngineBits) {
  const auto flags = fo4::schema::scalar_field_descriptor("PROJ\\Flags");
  ASSERT_TRUE(flags.has_value());
  const auto bit = [&](std::string_view name) -> std::int64_t {
    for (const auto& entry : flags->scalar.names) {
      if (entry.name == name) return entry.value;
    }
    return 0;
  };
  EXPECT_EQ(bit("Explosive"), 0x02);
  EXPECT_EQ(bit("Can Be Picked Up"), 0x40);
  for (const auto* absent : {"Gravity", "Proximity", "Timer", "Mine"}) {
    EXPECT_EQ(bit(absent), 0) << absent;
  }
}
TEST(ProjExplHazdCreation, ExplosionWritesTheMeasuredEightyFourByteData) {
  auto plugin = fo4::read_plugin(make_target("PROJ"), "Patch.esp");
  fo4::forms::ExplosionCreation creation;
  creation.editor_id = "TestExplosion";
  creation.spawn_projectile = fo4::FormKey::parse("000800:Patch.esp");
  creation.force = 1024.0F;
  creation.damage = 25.0F;
  creation.inner_radius = 300.0F;
  creation.outer_radius = 1024.0F;
  creation.sound_level = 2;
  creation.stagger_magnitude = 3;
  creation.spawn_projectile_vector = {0.0F, 1.0F, -0.25F};
  creation.projectile_spread = 180.0F;
  creation.projectile_count = 15;
  const auto key = fo4::forms::create_explosion(plugin, creation);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  const auto* data = find_subrecord(*record, "DATA");
  ASSERT_NE(data, nullptr);
  EXPECT_EQ(data->data.size(), fo4::forms::k_expl_data_size);
  const auto decoded = fo4::forms::decode_explosion(reread, key);
  EXPECT_EQ(decoded.spawn_projectile, creation.spawn_projectile);
  EXPECT_EQ(decoded.force, 1024.0F);
  EXPECT_EQ(decoded.inner_radius, 300.0F);
  EXPECT_EQ(decoded.sound_level, 2u);
  EXPECT_EQ(decoded.stagger_magnitude, 3u);
  EXPECT_EQ(decoded.spawn_projectile_vector, creation.spawn_projectile_vector);
  EXPECT_EQ(decoded.projectile_spread, 180.0F);
  EXPECT_EQ(decoded.projectile_count, 15u);
}
TEST(ProjExplHazdCreation, HazardWritesTheMeasuredFiftyTwoByteDnam) {
  auto plugin = fo4::read_plugin(make_target("SPEL"), "Patch.esp");
  fo4::forms::HazardCreation creation;
  creation.editor_id = "TestHazard";
  creation.model = "Effects\\FXFireMedSmokey01.nif";
  creation.limit = 20;
  creation.radius = 351.0F;
  creation.lifetime = 30.0F;
  creation.target_interval = 0.1F;
  creation.flags = 36;
  creation.spell = fo4::FormKey::parse("000800:Patch.esp");
  creation.taper_weight = 1.0F;
  const auto key = fo4::forms::create_hazard(plugin, creation);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* record = fo4::find_record(reread, key);
  ASSERT_NE(record, nullptr);
  const auto* dnam = find_subrecord(*record, "DNAM");
  ASSERT_NE(dnam, nullptr);
  EXPECT_EQ(dnam->data.size(), fo4::forms::k_hazd_dnam_size);
  const auto* modt = find_subrecord(*record, "MODT");
  ASSERT_NE(modt, nullptr);
  EXPECT_EQ(modt->data, fo4::forms::empty_model_texture_data());
  const auto decoded = fo4::forms::decode_hazard(reread, key);
  EXPECT_EQ(decoded.model, creation.model);
  EXPECT_EQ(decoded.limit, 20u);
  EXPECT_EQ(decoded.radius, 351.0F);
  EXPECT_EQ(decoded.flags, 36u);
  EXPECT_EQ(decoded.spell, creation.spell);
  EXPECT_EQ(decoded.taper_weight, 1.0F);
}
TEST(ProjExplHazdCreation, HazardRefusesAMissingModel) {
  auto plugin = fo4::read_plugin(make_target("SPEL"), "Patch.esp");
  const auto before = fo4::write_plugin(plugin);
  fo4::forms::HazardCreation creation;
  creation.editor_id = "NoModel";
  creation.spell = fo4::FormKey::parse("000800:Patch.esp");
  EXPECT_THROW(fo4::forms::create_hazard(plugin, creation), fo4::forms::ProjExplHazdError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(ProjExplHazdCreation, RejectsLocalFormKeyOfTheWrongType) {
  auto plugin = fo4::read_plugin(make_target("SPEL"), "Patch.esp");
  const auto before = fo4::write_plugin(plugin);
  fo4::forms::ProjectileCreation creation;
  creation.editor_id = "BadLight";
  creation.light = fo4::FormKey::parse("000800:Patch.esp");  // a SPEL, not a LIGH
  EXPECT_THROW(fo4::forms::create_projectile(plugin, creation), fo4::forms::ProjExplHazdError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(ProjExplHazdCreation, RejectsALocalFormKeyThatDoesNotExist) {
  auto plugin = fo4::read_plugin(make_target("LIGH"), "Patch.esp");
  const auto before = fo4::write_plugin(plugin);
  fo4::forms::ProjectileCreation creation;
  creation.editor_id = "DanglingLight";
  creation.light = fo4::FormKey::parse("000FFF:Patch.esp");
  EXPECT_THROW(fo4::forms::create_projectile(plugin, creation), fo4::forms::ProjExplHazdError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(ProjExplHazdCreation, RejectsAnEditorIdContainingANullByte) {
  auto plugin = fo4::read_plugin(make_target("LIGH"), "Patch.esp");
  fo4::forms::ExplosionCreation creation;
  creation.editor_id = std::string{"Bad\0Id", 6};
  EXPECT_THROW(fo4::forms::create_explosion(plugin, creation), fo4::forms::ProjExplHazdError);
}
TEST(ProjExplHazdCreation, StoresEditorIdAsWindows1252) {
  auto plugin = fo4::read_plugin(make_target("EXPL"), "Patch.esp");
  fo4::forms::ProjectileCreation creation;
  creation.editor_id = "Caf\xC3\xA9";
  creation.explosion_type = fo4::FormKey::parse("000800:Patch.esp");
  const auto key = fo4::forms::create_projectile(plugin, creation);
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  const auto* edid = find_subrecord(*record, "EDID");
  ASSERT_NE(edid, nullptr);
  const std::vector<std::byte> expected{
      std::byte{'C'}, std::byte{'a'}, std::byte{'f'}, std::byte{0xE9}, std::byte{0}};
  EXPECT_EQ(edid->data, expected);
}
TEST(ProjExplHazdCreation, EditorIdOutsideWindows1252IsRefusedBeforeAnyMutation) {
  auto plugin = fo4::read_plugin(make_target("EXPL"), "Patch.esp");
  const auto before = fo4::write_plugin(plugin);
  fo4::forms::ProjectileCreation creation;
  creation.editor_id = "Snow\xE2\x98\x83";
  creation.explosion_type = fo4::FormKey::parse("000800:Patch.esp");
  EXPECT_THROW(static_cast<void>(fo4::forms::create_projectile(plugin, creation)), fo4::FormIdError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(ProjExplHazdCreation, DecodesTruncatedExplosionDataAsAPrefix) {
  fo4::test::ByteWriter out;
  fo4::test::esm::write_tes4(out, {}, 2, 0x801, 1.0f, 0);
  const auto group = fo4::test::begin_group(out, "EXPL", 0);
  const auto record = fo4::test::begin_record(out, "EXPL", 0, 0x00000800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Legacy\0", 7});
  fo4::test::write_subrecord(out, "OBND", std::vector<std::byte>(12, std::byte{0}));
  fo4::test::ByteWriter data;
  for (int i = 0; i < 6; ++i) data.u32(0);   // six FormID slots
  data.f32(500.0F);                          // +24 force
  data.f32(10.0F);                           // +28 damage
  data.f32(0.0F);                            // +32 innerRadius
  data.f32(256.0F);                          // +36 outerRadius
  data.f32(0.0F);                            // +40 imageSpaceRadius
  data.f32(0.3F);                            // +44 verticalOffsetMult
  data.u32(1);                               // +48 flags -- 52-byte shape ends here
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  auto plugin = fo4::read_plugin(out.bytes, "Legacy.esp");
  const auto decoded = fo4::forms::decode_explosion(plugin, fo4::FormKey::parse("000800:Legacy.esp"));
  EXPECT_EQ(decoded.force, 500.0F);
  EXPECT_EQ(decoded.outer_radius, 256.0F);
  EXPECT_EQ(decoded.vertical_offset_mult, 0.3F);
  EXPECT_EQ(decoded.flags, 1u);
  EXPECT_EQ(decoded.projectile_count, 0u);
  EXPECT_EQ(decoded.stagger_magnitude, 0u);
}
TEST(ProjExplHazdCreation, EmptyEditorIdIsRefusedBeforeAnyMutation) {
  auto plugin = fo4::read_plugin(make_target("EXPL"), "Patch.esp");
  const auto before = fo4::write_plugin(plugin);
  const auto refusal = [](auto&& create) -> std::string {
    try {
      create();
    } catch (const fo4::forms::ProjExplHazdError& error) { return error.what(); }
    return {};
  };
  fo4::forms::ProjectileCreation projectile;
  projectile.explosion_type = fo4::FormKey::parse("000800:Patch.esp");
  EXPECT_NE(refusal([&] { static_cast<void>(fo4::forms::create_projectile(plugin, projectile)); }) .find("editor ID is empty"), std::string::npos);
  fo4::forms::ExplosionCreation explosion;
  EXPECT_NE(refusal([&] { static_cast<void>(fo4::forms::create_explosion(plugin, explosion)); }) .find("editor ID is empty"), std::string::npos);
  fo4::forms::HazardCreation hazard;
  hazard.model = "Effects\\FXFireMedSmokey01.nif";
  EXPECT_NE(refusal([&] { static_cast<void>(fo4::forms::create_hazard(plugin, hazard)); }) .find("editor ID is empty"), std::string::npos);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(ProjExplHazdCreation, EmptyNameWritesNoFullSubrecordButNamedRecordKeepsIt) {
  auto plugin = fo4::read_plugin(make_target("EXPL"), "Patch.esp");
  fo4::forms::ProjectileCreation projectile;
  projectile.editor_id = "NoNameProjectile";
  projectile.name = std::string{};
  projectile.explosion_type = fo4::FormKey::parse("000800:Patch.esp");
  const auto projectile_key = fo4::forms::create_projectile(plugin, projectile);
  fo4::forms::ExplosionCreation explosion;
  explosion.editor_id = "NoNameExplosion";
  explosion.name = std::string{};
  const auto explosion_key = fo4::forms::create_explosion(plugin, explosion);
  explosion.editor_id = "NamedExplosion";
  explosion.name = std::string{"Named Explosion"};
  const auto named_key = fo4::forms::create_explosion(plugin, explosion);
  fo4::forms::HazardCreation hazard;
  hazard.editor_id = "NoNameHazard";
  hazard.name = std::string{};
  hazard.model = "Effects\\FXFireMedSmokey01.nif";
  const auto hazard_key = fo4::forms::create_hazard(plugin, hazard);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  for (const auto& key : {projectile_key, explosion_key, hazard_key}) {
    const auto* record = fo4::find_record(reread, key);
    ASSERT_NE(record, nullptr);
    EXPECT_EQ(find_subrecord(*record, "FULL"), nullptr);
  }
  const auto* named = fo4::find_record(reread, named_key);
  ASSERT_NE(named, nullptr);
  EXPECT_NE(find_subrecord(*named, "FULL"), nullptr);
}
}  // namespace sec_test_proj_expl_hazd_creation

namespace sec_test_perk_authoring {
using fo4::test::esm::Bytes; using fo4::test::esm::ByteWriter;
namespace {
Bytes make_patch(std::uint32_t flags) {
  ByteWriter out;
  fo4::test::esm::write_tes4(out, {"Fallout4.esm"}, 1, 0xD10, 1.0f, flags);
  return out.bytes;
}
fo4::schema::LocalizedString inline_text(std::string text) {
  fo4::schema::LocalizedString value;
  value.text = std::move(text);
  return value;
}
fo4::schema::LocalizedString string_id(std::uint32_t id) {
  fo4::schema::LocalizedString value;
  value.id = id;
  return value;
}
fo4::CtdaCondition function_condition(std::uint16_t function) {
  fo4::CtdaCondition condition;
  condition.function = function;
  return condition;
}
fo4::forms::PerkEffectEntry quest_effect() {
  fo4::forms::PerkEffectEntry effect;
  effect.type = fo4::forms::PerkEffectType::quest_stage;
  effect.rank = 1;
  effect.priority = 2;
  effect.quest = fo4::FormKey::parse("000900:Fallout4.esm");
  effect.quest_stage = 10;
  return effect;
}
fo4::forms::PerkEffectEntry ability_effect() {
  fo4::forms::PerkEffectEntry effect;
  effect.type = fo4::forms::PerkEffectType::ability;
  effect.ability = fo4::FormKey::parse("000A00:Fallout4.esm");
  return effect;
}
fo4::forms::PerkEffectEntry entry_point_effect() {
  fo4::forms::PerkEffectEntry effect;
  effect.type = fo4::forms::PerkEffectType::entry_point;
  effect.entry_point = 3;
  effect.function = 5;
  effect.parameters.type = 4;
  effect.parameters.entry_id = 7;
  effect.parameters.script_flags = 1;
  effect.parameters.data = Bytes{std::byte{1}, std::byte{0}, std::byte{0}, std::byte{0}};
  return effect;
}
std::vector<std::string> signatures(const fo4::Record& record) {
  std::vector<std::string> out;
  for (const auto& subrecord : record.subrecords) out.push_back(subrecord.signature.to_string());
  return out;
}
}  // namespace
TEST(PerkAuthoring, CreatesHeaderTextAndEffectsInSchemaOrder) {
  auto plugin = fo4::read_plugin(make_patch(0), "Patch.esp");
  fo4::forms::PerkCreation creation;
  creation.editor_id = "RadicleCreated";
  creation.full_name = inline_text("Created");
  creation.description = inline_text("Made in test");
  creation.trait = 1;
  creation.level = 5;
  creation.ranks = 3;
  creation.playable = 0;
  creation.effects = {quest_effect(), ability_effect(), entry_point_effect()};
  const auto key = fo4::forms::create_perk(plugin, creation);
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(signatures(*record), (std::vector<std::string>{"EDID", "FULL", "DESC", "DATA", "PRKE", "DATA", "PRKF",
                                      "PRKE", "DATA", "PRKF", "PRKE", "DATA", "EPFT", "EPFB", "EPF3", "EPFD", "PRKF"}));
  EXPECT_EQ(record->subrecords[3].data, (Bytes{std::byte{1}, std::byte{5}, std::byte{3}, std::byte{0}, std::byte{0}}));
  const auto effects = fo4::forms::read_perk_effects(plugin, *record);
  ASSERT_EQ(effects.size(), 3u);
  EXPECT_EQ(effects[0].type, fo4::forms::PerkEffectType::quest_stage);
  EXPECT_EQ(effects[0].rank, 1);
  EXPECT_EQ(effects[0].priority, 2);
  EXPECT_EQ(effects[0].quest, fo4::FormKey::parse("000900:Fallout4.esm"));
  EXPECT_EQ(effects[0].quest_stage, 10);
  EXPECT_EQ(effects[1].ability, fo4::FormKey::parse("000A00:Fallout4.esm"));
  EXPECT_EQ(effects[2].entry_point, 3);
  EXPECT_EQ(effects[2].function, 5);
  EXPECT_EQ(effects[2].parameters.type, 4);
  EXPECT_EQ(effects[2].parameters.entry_id, 7);
  EXPECT_EQ(effects[2].parameters.script_flags, 1);
  ASSERT_TRUE(effects[2].parameters.data.has_value());
  EXPECT_EQ(*effects[2].parameters.data, (Bytes{std::byte{1}, std::byte{0}, std::byte{0}, std::byte{0}}));
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* persisted = fo4::find_record(reread, key);
  ASSERT_NE(persisted, nullptr);
  EXPECT_EQ(signatures(*persisted), signatures(*record));
}
TEST(PerkAuthoring, CreatesDefaultHeaderWithoutEffects) {
  auto plugin = fo4::read_plugin(make_patch(0), "Patch.esp");
  fo4::forms::PerkCreation creation;
  creation.editor_id = "RadicleBare";
  const auto key = fo4::forms::create_perk(plugin, creation);
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(signatures(*record), (std::vector<std::string>{"EDID", "DATA"}));
  EXPECT_EQ(record->subrecords[1].data, (Bytes{std::byte{0}, std::byte{0}, std::byte{1}, std::byte{1}, std::byte{0}}));
  EXPECT_TRUE(fo4::forms::read_perk_effects(plugin, *record).empty());
}
TEST(PerkAuthoring, RefusesLocalizedTextAndLeavesThePluginUnchanged) {
  constexpr std::uint32_t localized_flag = 0x80;
  auto plugin = fo4::read_plugin(make_patch(localized_flag), "Patch.esp");
  const auto before = fo4::write_plugin(plugin);
  fo4::forms::PerkCreation creation;
  creation.editor_id = "RadicleLocalized";
  creation.full_name = inline_text("Localized");
  EXPECT_THROW(fo4::forms::create_perk(plugin, creation), fo4::forms::PerkError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
// Detects: create_perk must write FULL and DESC as four-byte string IDs in a localized plugin and refuse inline text there.
TEST(PerkAuthoring, CreatesLocalizedFullAndDescAsStringIds) {
  constexpr std::uint32_t localized_flag = 0x80;
  auto plugin = fo4::read_plugin(make_patch(localized_flag), "Patch.esp");
  fo4::forms::PerkCreation creation;
  creation.editor_id = "RadicleStringIds";
  creation.full_name = string_id(7);
  creation.description = string_id(9);
  const auto key = fo4::forms::create_perk(plugin, creation);
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(signatures(*record), (std::vector<std::string>{"EDID", "FULL", "DESC", "DATA"}));
  EXPECT_EQ(record->subrecords[1].data, (Bytes{std::byte{7}, std::byte{0}, std::byte{0}, std::byte{0}}));
  EXPECT_EQ(record->subrecords[2].data, (Bytes{std::byte{9}, std::byte{0}, std::byte{0}, std::byte{0}}));
  fo4::forms::PerkCreation inline_creation;
  inline_creation.editor_id = "RadicleInlineRefused";
  inline_creation.full_name = inline_text("Inline");
  EXPECT_THROW(fo4::forms::create_perk(plugin, inline_creation), fo4::forms::PerkError);
}
// Detects: create_perk must write root CTDA before DATA and SNAM, NNAM, FNAM after DATA, in schema order, and read them back.
TEST(PerkAuthoring, CreatesConditionsLinksAndSoundInSchemaOrder) {
  auto plugin = fo4::read_plugin(make_patch(0), "Patch.esp");
  fo4::forms::PerkCreation creation;
  creation.editor_id = "RadicleLinks";
  creation.full_name = inline_text("Linked");
  creation.conditions = {function_condition(7)};
  creation.sound = fo4::FormKey::parse("000B00:Fallout4.esm");
  creation.next_perk = fo4::FormKey::parse("000C00:Fallout4.esm");
  creation.swf = "Interface\\Perk.swf";
  creation.effects = {ability_effect()};
  const auto key = fo4::forms::create_perk(plugin, creation);
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(signatures(*record), (std::vector<std::string>{"EDID", "FULL", "CTDA", "DATA", "SNAM", "NNAM", "FNAM", "PRKE", "DATA", "PRKF"}));
  const auto links = fo4::forms::read_perk_links(plugin, *record);
  EXPECT_EQ(links.sound, fo4::FormKey::parse("000B00:Fallout4.esm"));
  EXPECT_EQ(links.next_perk, fo4::FormKey::parse("000C00:Fallout4.esm"));
  ASSERT_TRUE(links.swf.has_value());
  EXPECT_EQ(*links.swf, "Interface\\Perk.swf");
  const auto root = fo4::schema::read_root_conditions(*record);
  ASSERT_TRUE(root.ok);
  ASSERT_EQ(root.conditions.size(), 1u);
  EXPECT_EQ(root.conditions[0].function, 7);
  EXPECT_EQ(fo4::forms::read_perk_effects(plugin, *record).size(), 1u);
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Patch.esp");
  const auto* persisted = fo4::find_record(reread, key);
  ASSERT_NE(persisted, nullptr);
  EXPECT_EQ(signatures(*persisted), signatures(*record));
}
// Detects: set_perk_next must insert NNAM before the first FNAM or PRKE and rewrite an existing NNAM in place.
TEST(PerkAuthoring, SetPerkNextInsertsBeforeEffectsAndRewritesInPlace) {
  auto plugin = fo4::read_plugin(make_patch(0), "Patch.esp");
  fo4::forms::PerkCreation creation;
  creation.editor_id = "RadicleNext";
  creation.effects = {ability_effect()};
  const auto key = fo4::forms::create_perk(plugin, creation);
  const auto first = fo4::FormKey::parse("000C00:Fallout4.esm");
  EXPECT_EQ(fo4::forms::set_perk_next(plugin, key, first), fo4::forms::PerkLinkWrite::written);
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(signatures(*record), (std::vector<std::string>{"EDID", "DATA", "NNAM", "PRKE", "DATA", "PRKF"}));
  EXPECT_EQ(fo4::forms::read_perk_links(plugin, *record).next_perk, first);
  const auto second = fo4::FormKey::parse("000D00:Fallout4.esm");
  EXPECT_EQ(fo4::forms::set_perk_next(plugin, key, second), fo4::forms::PerkLinkWrite::written);
  record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  EXPECT_EQ(signatures(*record), (std::vector<std::string>{"EDID", "DATA", "NNAM", "PRKE", "DATA", "PRKF"}));
  EXPECT_EQ(fo4::forms::read_perk_links(plugin, *record).next_perk, second);
  EXPECT_EQ(fo4::forms::set_perk_next(plugin, fo4::FormKey::parse("000E01:Patch.esp"), second), fo4::forms::PerkLinkWrite::record_missing);
}
// Detects: EPFT 2 read as an actor value FormID for the functions the game converts from two floats at load.
TEST(PerkAuthoring, PerkFunctionTypeFollowsEpftAndEntryFunction) {
  fo4::forms::PerkEffectEntry effect;
  effect.type = fo4::forms::PerkEffectType::entry_point;
  effect.function = 5;
  effect.parameters.type = 2;
  for (const int function : {4, 5, 12, 13, 14}) {
    effect.function = static_cast<std::uint8_t>(function);
    EXPECT_EQ(fo4::forms::perk_function_type(effect), fo4::forms::PerkFunctionType::float_pair);
  }
  effect.parameters.type = 8;
  EXPECT_EQ(fo4::forms::perk_function_type(effect), fo4::forms::PerkFunctionType::actor_value);
  effect.parameters.type = 1;
  EXPECT_EQ(fo4::forms::perk_function_type(effect), fo4::forms::PerkFunctionType::single_float);
  effect.parameters.type.reset();
  EXPECT_EQ(fo4::forms::perk_function_type(effect), fo4::forms::PerkFunctionType::none);
}
// Detects: set_perk_sound and set_perk_swf must insert SNAM and FNAM at their schema positions, rewrite them in place, and remove them on an empty value.
TEST(PerkAuthoring, SetPerkSoundAndSwfInsertInSchemaOrderRewriteAndRemove) {
  auto plugin = fo4::read_plugin(make_patch(0), "Patch.esp");
  fo4::forms::PerkCreation creation;
  creation.editor_id = "RadicleSoundSwf";
  creation.effects = {ability_effect()};
  const auto key = fo4::forms::create_perk(plugin, creation);
  const auto signatures_now = [&plugin, &key]() {
    const auto* record = fo4::find_record(plugin, key);
    return signatures(*record);
  };
  EXPECT_EQ(fo4::forms::set_perk_swf(plugin, key, "Interface\\Perk.swf"), fo4::forms::PerkLinkWrite::written);
  EXPECT_EQ(fo4::forms::set_perk_sound(plugin, key, fo4::FormKey::parse("000B00:Fallout4.esm")), fo4::forms::PerkLinkWrite::written);
  EXPECT_EQ(fo4::forms::set_perk_next(plugin, key, fo4::FormKey::parse("000C00:Fallout4.esm")), fo4::forms::PerkLinkWrite::written);
  EXPECT_EQ(signatures_now(), (std::vector<std::string>{"EDID", "DATA", "SNAM", "NNAM", "FNAM", "PRKE", "DATA", "PRKF"}));
  const auto* record = fo4::find_record(plugin, key);
  ASSERT_NE(record, nullptr);
  auto links = fo4::forms::read_perk_links(plugin, *record);
  EXPECT_EQ(links.sound, fo4::FormKey::parse("000B00:Fallout4.esm"));
  ASSERT_TRUE(links.swf.has_value());
  EXPECT_EQ(*links.swf, "Interface\\Perk.swf");
  EXPECT_EQ(fo4::forms::set_perk_sound(plugin, key, fo4::FormKey::parse("000D00:Fallout4.esm")), fo4::forms::PerkLinkWrite::written);
  EXPECT_EQ(fo4::forms::set_perk_swf(plugin, key, "Other.swf"), fo4::forms::PerkLinkWrite::written);
  EXPECT_EQ(signatures_now(), (std::vector<std::string>{"EDID", "DATA", "SNAM", "NNAM", "FNAM", "PRKE", "DATA", "PRKF"}));
  record = fo4::find_record(plugin, key);
  links = fo4::forms::read_perk_links(plugin, *record);
  EXPECT_EQ(links.sound, fo4::FormKey::parse("000D00:Fallout4.esm"));
  ASSERT_TRUE(links.swf.has_value());
  EXPECT_EQ(*links.swf, "Other.swf");
  EXPECT_EQ(fo4::forms::set_perk_sound(plugin, key, fo4::FormKey{}), fo4::forms::PerkLinkWrite::written);
  EXPECT_EQ(signatures_now(), (std::vector<std::string>{"EDID", "DATA", "NNAM", "FNAM", "PRKE", "DATA", "PRKF"}));
  EXPECT_EQ(fo4::forms::set_perk_swf(plugin, key, ""), fo4::forms::PerkLinkWrite::written);
  EXPECT_EQ(signatures_now(), (std::vector<std::string>{"EDID", "DATA", "NNAM", "PRKE", "DATA", "PRKF"}));
  record = fo4::find_record(plugin, key);
  links = fo4::forms::read_perk_links(plugin, *record);
  EXPECT_EQ(links.sound, fo4::FormKey{});
  EXPECT_FALSE(links.swf.has_value());
  EXPECT_EQ(links.next_perk, fo4::FormKey::parse("000C00:Fallout4.esm"));
  EXPECT_EQ(fo4::forms::set_perk_swf(plugin, fo4::FormKey::parse("000E01:Patch.esp"), "x"), fo4::forms::PerkLinkWrite::record_missing);
  EXPECT_EQ(fo4::forms::set_perk_sound(plugin, fo4::FormKey::parse("000E01:Patch.esp"), fo4::FormKey{}), fo4::forms::PerkLinkWrite::record_missing);
}
// Detects: set_perk_next must refuse a null FormKey and a self link, and must leave the record unchanged on either refusal.
TEST(PerkAuthoring, SetPerkNextRefusesNullAndSelfLinkAndLeavesTheRecordUnchanged) {
  auto plugin = fo4::read_plugin(make_patch(0), "Patch.esp");
  fo4::forms::PerkCreation creation;
  creation.editor_id = "RadicleSelfLink";
  const auto key = fo4::forms::create_perk(plugin, creation);
  const auto before = fo4::write_plugin(plugin);
  EXPECT_EQ(fo4::forms::set_perk_next(plugin, key, fo4::FormKey{}), fo4::forms::PerkLinkWrite::null_target);
  EXPECT_EQ(fo4::forms::set_perk_next(plugin, key, key), fo4::forms::PerkLinkWrite::self_link);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
// Detects: create_perk must refuse a NUL byte in inline FULL, DESC or SWF text instead of storing it cut short.
TEST(PerkAuthoring, CreatePerkRefusesNulInInlineTextAndSwf) {
  auto plugin = fo4::read_plugin(make_patch(0), "Patch.esp");
  const auto before = fo4::write_plugin(plugin);
  fo4::forms::PerkCreation full;
  full.editor_id = "RadicleNulFull";
  full.full_name = inline_text(std::string("a\0b", 3));
  EXPECT_THROW(fo4::forms::create_perk(plugin, full), fo4::forms::PerkError);
  fo4::forms::PerkCreation description;
  description.editor_id = "RadicleNulDesc";
  description.description = inline_text(std::string("a\0b", 3));
  EXPECT_THROW(fo4::forms::create_perk(plugin, description), fo4::forms::PerkError);
  fo4::forms::PerkCreation swf;
  swf.editor_id = "RadicleNulSwf";
  swf.swf = std::string_view{"a\0b", 3};
  EXPECT_THROW(fo4::forms::create_perk(plugin, swf), fo4::forms::PerkError);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
TEST(PerkAuthoring, RefusesOutOfRangeTraitAndLeavesThePluginUnchanged) {
  auto plugin = fo4::read_plugin(make_patch(0), "Patch.esp");
  const auto before = fo4::write_plugin(plugin);
  fo4::forms::PerkCreation creation;
  creation.editor_id = "RadicleBadTrait";
  creation.trait = 2;
  EXPECT_THROW(fo4::forms::create_perk(plugin, creation), std::runtime_error);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}
}  // namespace sec_test_perk_authoring

namespace sec_test_perk_entrypoints {
namespace {
std::vector<std::byte> epft(std::uint8_t type) {
  return {std::byte{type}};
}
std::vector<std::byte> prke(std::uint8_t type) {
  return {std::byte{type}, std::byte{1}, std::byte{0}};
}
std::vector<std::byte> entry_point(std::uint8_t function) {
  return {std::byte{0}, std::byte{function}, std::byte{0}};
}
std::vector<std::byte> u32_payload(std::uint32_t value) {
  fo4::test::ByteWriter out;
  out.u32(value);
  return out.bytes;
}
std::vector<std::byte> two_u32_payload(std::uint32_t first, std::uint32_t second) {
  fo4::test::ByteWriter out;
  out.u32(first);
  out.u32(second);
  return out.bytes;
}
std::uint32_t read_u32(const std::vector<std::byte>& data, std::size_t offset = 0) {
  std::uint32_t value = 0;
  std::memcpy(&value, data.data() + offset, 4);
  return value;
}
std::vector<const fo4::Subrecord*> find_subs(const fo4::Record& record, std::string_view signature) {
  std::vector<const fo4::Subrecord*> out;
  for (const auto& sub : record.subrecords) { if (sub.signature.to_string() == signature) out.push_back(&sub); }
  return out;
}
std::vector<std::byte> make_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"DropMe.esm\0", 11});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"KeepMe.esm\0", 11});
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "PERK", 0);
  const auto record = fo4::test::begin_record(out, "PERK", 0, 0x03000800);
  fo4::test::write_subrecord(out, "DATA", std::vector<std::byte>{std::byte{0x50}, std::byte{0x08}, std::byte{0x00}, std::byte{0x02}, std::byte{0x00}});
  fo4::test::write_subrecord(out, "EPFT", epft(1));
  fo4::test::write_subrecord(out, "EPFD", u32_payload(0x02000811));
  fo4::test::write_subrecord(out, "PRKE", prke(2));
  fo4::test::write_subrecord(out, "DATA", entry_point(4));
  fo4::test::write_subrecord(out, "EPFT", epft(2));
  fo4::test::write_subrecord(out, "EPFD", two_u32_payload(0x02000812, 0x02000813));
  fo4::test::write_subrecord(out, "EPFT", epft(3));
  fo4::test::write_subrecord(out, "EPFD", u32_payload(0x02000814));
  fo4::test::write_subrecord(out, "EPFT", epft(4));
  fo4::test::write_subrecord(out, "EPFD", u32_payload(0x02000815));
  fo4::test::write_subrecord(out, "EPF2", std::string_view{"Activate\0", 9});
  fo4::test::ByteWriter flags;
  flags.u32(0x02000899);
  fo4::test::write_subrecord(out, "EPF3", flags.bytes);
  fo4::test::write_subrecord(out, "EPFT", epft(5));
  fo4::test::write_subrecord(out, "EPFD", u32_payload(0x02000816));
  fo4::test::write_subrecord(out, "EPFT", epft(6));
  fo4::test::write_subrecord(out, "EPFD", u32_payload(0x02000817));
  fo4::test::write_subrecord(out, "EPFT", epft(8));
  fo4::test::write_subrecord(out, "EPFD", two_u32_payload(0x02000830, 0x3F800000u));
  const std::uint8_t entry_codes[] = {5, 12, 13, 14};
  std::uint32_t next_form = 0x02000818;
  for (const auto code : entry_codes) {
    fo4::test::write_subrecord(out, "PRKE", prke(2));
    fo4::test::write_subrecord(out, "DATA", entry_point(code));
    fo4::test::write_subrecord(out, "EPFT", epft(2));
    fo4::test::write_subrecord(out, "EPFD", two_u32_payload(next_form++, 0x3F800000u));
  }
  fo4::test::write_subrecord(out, "PRKE", prke(0));
  fo4::test::ByteWriter quest;
  quest.u32(0x02000860);
  quest.u16(5);
  fo4::test::write_subrecord(out, "DATA", quest.bytes);
  fo4::test::write_subrecord(out, "PRKE", prke(1));
  fo4::test::write_subrecord(out, "DATA", u32_payload(0x02000870));
  fo4::test::write_subrecord(out, "PRKE", prke(2));
  fo4::test::write_subrecord(out, "DATA", entry_point(4));
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return out.bytes;
}
}
TEST(FormLink, PerkEntryPointRemapsOnlyFormIdEpfdVariants) {
  auto plugin = fo4::read_plugin(make_plugin(), "PerkPatch.esp");
  plugin = fo4::remap_plugin_masters( std::move(plugin), {fo4::PluginKey::from_filename("Fallout4.esm"), fo4::PluginKey::from_filename("KeepMe.esm")});
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "PerkPatch.esp");
  const auto* record = fo4::find_record( reread, fo4::FormKey::parse("000800:PerkPatch.esp"));
  ASSERT_NE(record, nullptr);
  const auto epfd = find_subs(*record, "EPFD");
  ASSERT_EQ(epfd.size(), 11u);
  EXPECT_EQ(read_u32(epfd[0]->data), 0x02000811u);
  ASSERT_EQ(epfd[1]->data.size(), 8u);
  EXPECT_EQ(read_u32(epfd[1]->data, 0), 0x02000812u);
  EXPECT_EQ(read_u32(epfd[1]->data, 4), 0x02000813u);
  EXPECT_EQ(read_u32(epfd[2]->data), 0x01000814u);
  EXPECT_EQ(read_u32(epfd[3]->data), 0x01000815u);
  EXPECT_EQ(read_u32(epfd[4]->data), 0x01000816u);
  EXPECT_EQ(read_u32(epfd[5]->data), 0x02000817u);
  ASSERT_EQ(epfd[6]->data.size(), 8u);
  EXPECT_EQ(read_u32(epfd[6]->data, 0), 0x01000830u);
  EXPECT_EQ(read_u32(epfd[6]->data, 4), 0x3F800000u);
  for (std::size_t at = 7; at < 11; ++at) {
    ASSERT_EQ(epfd[at]->data.size(), 8u);
    EXPECT_EQ(read_u32(epfd[at]->data, 0), 0x02000818u + static_cast<std::uint32_t>(at - 7));
    EXPECT_EQ(read_u32(epfd[at]->data, 4), 0x3F800000u);
  }
  const auto epf3 = find_subs(*record, "EPF3");
  ASSERT_EQ(epf3.size(), 1u);
  EXPECT_EQ(read_u32(epf3[0]->data), 0x02000899u);
}
TEST(FormLink, PerkEffectDataRemapsOnlyQuestAndAbilityFormIds) {
  auto plugin = fo4::read_plugin(make_plugin(), "PerkPatch.esp");
  plugin = fo4::remap_plugin_masters( std::move(plugin), {fo4::PluginKey::from_filename("Fallout4.esm"), fo4::PluginKey::from_filename("KeepMe.esm")});
  const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "PerkPatch.esp");
  const auto* record = fo4::find_record( reread, fo4::FormKey::parse("000800:PerkPatch.esp"));
  ASSERT_NE(record, nullptr);
  const auto data = find_subs(*record, "DATA");
  ASSERT_EQ(data.size(), 9u);
  EXPECT_EQ(data[0]->data.size(), 5u);
  EXPECT_EQ(read_u32(data[0]->data), 0x02000850u);
  EXPECT_EQ(data[1]->data, entry_point(4));
  for (std::size_t at = 1; at < 6; ++at) { EXPECT_EQ(data[at]->data.size(), 3u); }
  ASSERT_EQ(data[6]->data.size(), 6u);
  EXPECT_EQ(read_u32(data[6]->data), 0x01000860u);
  EXPECT_EQ(data[6]->data[4], std::byte{5});
  EXPECT_EQ(data[6]->data[5], std::byte{0});
  ASSERT_EQ(data[7]->data.size(), 4u);
  EXPECT_EQ(read_u32(data[7]->data), 0x01000870u);
  EXPECT_EQ(data[8]->data, entry_point(4));
}
TEST(FormLink, PerkEntryPointCollectionReportsOnlyFormIdEpfdVariants) {
  auto plugin = fo4::read_plugin(make_plugin(), "PerkPatch.esp");
  const auto links = fo4::collect_form_links(plugin);
  std::vector<std::uint32_t> epfd;
  for (const auto& link : links) {
    if (link.subrecord.to_string() != "EPFD") continue;
    epfd.push_back(link.raw.value());
    EXPECT_EQ(link.offset, 0u);
    EXPECT_EQ(link.key.owner().filename(), "KeepMe.esm");
  }
  const std::vector<std::uint32_t> expected{0x02000814u, 0x02000815u, 0x02000816u, 0x02000830u};
  EXPECT_EQ(epfd, expected);
}
TEST(FormLink, PerkEffectDataCollectionReportsOnlyQuestAndAbilityFormIds) {
  auto plugin = fo4::read_plugin(make_plugin(), "PerkPatch.esp");
  const auto links = fo4::collect_form_links(plugin);
  std::vector<std::uint32_t> data;
  for (const auto& link : links) {
    if (link.subrecord.to_string() != "DATA") continue;
    data.push_back(link.raw.value());
    EXPECT_EQ(link.offset, 0u);
    EXPECT_EQ(link.key.owner().filename(), "KeepMe.esm");
  }
  const std::vector<std::uint32_t> expected{0x02000860u, 0x02000870u};
  EXPECT_EQ(data, expected);
}
}  // namespace sec_test_perk_entrypoints
