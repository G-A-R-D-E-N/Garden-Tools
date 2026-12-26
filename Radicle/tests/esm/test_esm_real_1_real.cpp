#include "esm_test_helpers.hpp"
#include "previs_test_includes.hpp"
#include "fo4/c_api_sound.h"
#include "fo4/environment/world.hpp"
#include "fo4/forms/definition_records.hpp"
#include "fo4/forms/land_edit.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/schema/field_address.hpp"
#include "fo4/schema/preflight.hpp"
#include "fo4/schema/record_constraints.hpp"
#include "fo4/text/encoding.hpp"
#include "official_masters.hpp"
#include "esm_record_schema_fixture.hpp"
#include <cstdlib>
#include <exception>
#include <iterator>
#include <variant>

namespace sec_test_typed_xedit_records_real {
namespace typed_activator_real {
TEST(ActivatorRecordsRealData, MoveableStaticReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "MSTT", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_moveable_static(plugin, fo4::forms::decode_moveable_static(plugin, key));
      }));
}
TEST(ActivatorRecordsRealData, TalkingActivatorReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "TACT", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_talking_activator(plugin, fo4::forms::decode_talking_activator(plugin, key));
      }));
}
}  // namespace typed_activator_real
namespace typed_definition_real {
TEST(DefinitionRecordsRealData, PackInReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "PKIN", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_pack_in(plugin, fo4::forms::decode_pack_in(plugin, key));
      }));
}
TEST(DefinitionRecordsRealData, DualCastDataReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "DUAL", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
                                       return fo4::forms::encode_dual_cast_data( plugin, fo4::forms::decode_dual_cast_data(plugin, key));
                                     }), false);
}
TEST(DefinitionRecordsRealData, SoundKeywordMappingReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "KSSM", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_sound_keyword_mapping(plugin, fo4::forms::decode_sound_keyword_mapping(plugin, key));
      }));
}
TEST(DefinitionRecordsRealData, CollisionLayerReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "COLL", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_collision_layer(plugin, fo4::forms::decode_collision_layer(plugin, key));
      }));
}
TEST(DefinitionRecordsRealData, MovementTypeReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "MOVT", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_movement_type(plugin, fo4::forms::decode_movement_type(plugin, key));
      }));
}
TEST(DefinitionRecordsRealData, ClassReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "CLAS", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_class(plugin, fo4::forms::decode_class(plugin, key));
      }));
}
TEST(DefinitionRecordsRealData, AssociationTypeReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "ASTP", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_association_type(plugin, fo4::forms::decode_association_type(plugin, key));
      }));
}
}  // namespace typed_definition_real
namespace typed_gameplay_definitions_real {
TEST(GameplayDefinitionsRealData, ActionReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "AACT", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_action(plugin, fo4::forms::decode_action(plugin, key));
      }));
}
TEST(GameplayDefinitionsRealData, LocationReferenceTypeReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "LCRT", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_location_reference_type(plugin, fo4::forms::decode_location_reference_type(plugin, key));
      }));
}
TEST(GameplayDefinitionsRealData, AimModelReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "AMDL", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_aim_model(plugin, fo4::forms::decode_aim_model(plugin, key));
      }));
}
TEST(GameplayDefinitionsRealData, AttractionRuleReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "AORU", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_attraction_rule(plugin, fo4::forms::decode_attraction_rule(plugin, key));
      }));
}
TEST(GameplayDefinitionsRealData, DefaultObjectReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "DFOB", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_default_object(plugin, fo4::forms::decode_default_object(plugin, key));
      }));
}
TEST(GameplayDefinitionsRealData, DialogViewReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "DLVW", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_dialog_view(plugin, fo4::forms::decode_dialog_view(plugin, key));
      }));
}
TEST(GameplayDefinitionsRealData, DamageTypeReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "DMGT", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_damage_type(plugin, fo4::forms::decode_damage_type(plugin, key));
      }));
}
TEST(GameplayDefinitionsRealData, EquipTypeReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "EQUP", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_equip_type(plugin, fo4::forms::decode_equip_type(plugin, key));
      }));
}
TEST(GameplayDefinitionsRealData, PlayerReferenceReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "PLYR", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_player_reference(plugin, fo4::forms::decode_player_reference(plugin, key));
      }), false);
}
TEST(GameplayDefinitionsRealData, RelationshipReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "RELA", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_relationship(plugin, fo4::forms::decode_relationship(plugin, key));
      }));
}
TEST(GameplayDefinitionsRealData, VisualEffectReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "RFCT", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_visual_effect(plugin, fo4::forms::decode_visual_effect(plugin, key));
      }));
}
TEST(GameplayDefinitionsRealData, ReferenceGroupReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "RFGP", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_reference_group(plugin, fo4::forms::decode_reference_group(plugin, key));
      }));
}
TEST(GameplayDefinitionsRealData, VoiceTypeReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "VTYP", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_voice_type(plugin, fo4::forms::decode_voice_type(plugin, key));
      }));
}
TEST(GameplayDefinitionsRealData, ZoomReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "ZOOM", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_zoom(plugin, fo4::forms::decode_zoom(plugin, key));
      }));
}
}  // namespace typed_gameplay_definitions_real
namespace typed_land_water_screenshot_real {
namespace {
std::vector<fo4::Subrecord> picked(const fo4::Record& record, std::initializer_list<const char*> signatures) {
  std::vector<fo4::Subrecord> out;
  for (const auto& sub : record.subrecords) {
    for (const auto* signature : signatures) { if (sub.signature == fo4::sig(signature)) out.push_back(sub); }
  }
  return out;
}
}  // namespace
TEST(LandWaterScreenshotRealData, MpcdXczaAndScrnMatchEveryShippedRecord) {
  const char* dir = fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  record_game_build(detect_game_build(dir));
  std::size_t lands = 0;
  std::size_t hires = 0;
  std::size_t currents = 0;
  std::vector<std::string> failures;
  for (const char* name : fo4::test::kOfficialMasters) {
    const auto path = std::filesystem::path{dir} / name;
    if (!std::filesystem::exists(path)) continue;
    const auto plugin = fo4::read_plugin_file(path);
    if (const auto* scrn = fo4::find_subrecord(plugin.tes4, fo4::sig("SCRN"))) {
      if (!plugin.header.screenshot || *plugin.header.screenshot != scrn->data) {
        failures.push_back(std::string{name} + ": TES4 SCRN not exposed");
      }
    }
    for (const auto* record : fo4::collect_records(plugin)) {
      const auto signature = record->header.signature.to_string();
      try {
        if (signature == "LAND") {
          ++lands;
          const auto payloads = fo4::forms::read_land_hires_heightfield(*record);
          hires += payloads.size();
          const auto message = fo4::test::first_difference_of( picked(*record, {"MPCD"}), fo4::forms::encode_land_hires_heightfield(payloads));
          if (!message.empty()) failures.push_back(std::string{name} + " " + record->form_key.to_string() + ": " + message);
        } else if (signature == "REFR" && (fo4::find_subrecord(*record, fo4::sig("XCZA")) != nullptr ||
                                            fo4::find_subrecord(*record, fo4::sig("XCZR")) != nullptr ||
                                            fo4::find_subrecord(*record, fo4::sig("XCZC")) != nullptr)) {
          const auto decoded = fo4::forms::decode_water_currents(plugin, record->form_key);
          currents += decoded.size();
          const auto message = fo4::test::first_difference_of( picked(*record, {"XCZR", "XCZC", "XCZA"}), fo4::forms::encode_water_currents(plugin, decoded));
          if (!message.empty()) failures.push_back(std::string{name} + " " + record->form_key.to_string() + ": " + message);
        }
      } catch (const std::exception& error) {
        failures.push_back(std::string{name} + " " + record->form_key.to_string() + ": " + error.what());
      }
    }
  }
  for (std::size_t i = 0; i < failures.size() && i < 25; ++i) ADD_FAILURE() << failures[i];
  EXPECT_TRUE(failures.empty());
  EXPECT_GT(lands, 0u);
  EXPECT_GT(hires, 0u);
  EXPECT_GT(currents, 0u);
}
}  // namespace typed_land_water_screenshot_real
namespace typed_manager_real {
TEST(ManagerRecordsRealData, NavmeshObstacleManagerReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "NOCM", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_navmesh_obstacle_manager(plugin, fo4::forms::decode_navmesh_obstacle_manager(plugin, key));
      }));
}
TEST(ManagerRecordsRealData, ObjectVisibilityManagerReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "OVIS", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_object_visibility_manager(plugin, fo4::forms::decode_object_visibility_manager(plugin, key));
      }));
}
}  // namespace typed_manager_real
namespace typed_placed_projectile_real {
namespace {
void expect_corpus_roundtrip(const char* signature, bool expect_records) {
  fo4::test::expect_clean_corpus( fo4::test::roundtrip_corpus(signature, [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
                                    return fo4::forms::encode_placed_projectile( plugin, fo4::forms::decode_placed_projectile(plugin, key));
                                  }), expect_records);
}
}  // namespace
TEST(PlacedProjectileRealData, PlacedGrenadeReencodesEveryShippedRecord) { expect_corpus_roundtrip("PGRE", true); }
TEST(PlacedProjectileRealData, PlacedHazardReencodesEveryShippedRecord) { expect_corpus_roundtrip("PHZD", true); }
TEST(PlacedProjectileRealData, PlacedMissileReencodesEveryShippedRecord) { expect_corpus_roundtrip("PMIS", true); }
TEST(PlacedProjectileRealData, PlacedArrowReencodesEveryShippedRecord) { expect_corpus_roundtrip("PARW", false); }
TEST(PlacedProjectileRealData, PlacedBarrierReencodesEveryShippedRecord) { expect_corpus_roundtrip("PBAR", false); }
TEST(PlacedProjectileRealData, PlacedBeamReencodesEveryShippedRecord) { expect_corpus_roundtrip("PBEA", false); }
TEST(PlacedProjectileRealData, PlacedConeReencodesEveryShippedRecord) { expect_corpus_roundtrip("PCON", false); }
TEST(PlacedProjectileRealData, PlacedFlameReencodesEveryShippedRecord) { expect_corpus_roundtrip("PFLA", false); }
}  // namespace typed_placed_projectile_real
namespace typed_visual_real {
TEST(VisualRecordsRealData, AnimatedObjectReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "ANIO", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_animated_object(plugin, fo4::forms::decode_animated_object(plugin, key));
      }));
}
TEST(VisualRecordsRealData, DebrisReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "DEBR", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_debris(plugin, fo4::forms::decode_debris(plugin, key));
      }));
}
TEST(VisualRecordsRealData, LensFlareReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "LENS", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_lens_flare(plugin, fo4::forms::decode_lens_flare(plugin, key));
      }));
}
TEST(VisualRecordsRealData, MaterialObjectReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "MATO", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_material_object(plugin, fo4::forms::decode_material_object(plugin, key));
      }));
}
TEST(VisualRecordsRealData, ShaderParticleGeometryReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "SPGD", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_shader_particle_geometry(plugin, fo4::forms::decode_shader_particle_geometry(plugin, key));
      }));
}
}  // namespace typed_visual_real
}  // namespace sec_test_typed_xedit_records_real

namespace sec_test_audio_records_real {
namespace {
class AudioRecordsReal : public testing::TestWithParam<const char*> {};
constexpr std::array<std::string_view, 8> kBatch{"AECH", "ASPC", "REVB", "SNCT", "SOPM", "SCSN", "STAG", "MUST"};
}  // namespace
TEST_P(AudioRecordsReal, EveryRowDecodesAndAuthoringMinimumsHold) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / GetParam();
  if (!std::filesystem::is_regular_file(path)) { GTEST_SKIP() << "missing official master: " << path; }
  auto plugin = fo4::read_plugin_file(path);
  const bool localized = plugin.header.tes4_flags.is_localized();
  std::map<std::string, std::size_t> counts;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    const auto name = record.header.signature.to_string();
    if (std::find(kBatch.begin(), kBatch.end(), std::string_view{name}) == kBatch.end()) return;
    ++counts[name];
    SCOPED_TRACE(record.form_key.to_string());
    for (const auto& issue : fo4::schema::preflight_record(record, localized)) {
      EXPECT_NE(issue.severity, fo4::schema::PreflightSeverity::error) << issue.path << ' ' << issue.message;
    }
    const auto constraint = fo4::schema::record_authoring_constraint(record.header.signature);
    EXPECT_TRUE(constraint.has_value());
    if (!constraint) return;
    const auto rules = fo4::schema::authoring_subrecords(*constraint);
    std::optional<std::size_t> last_rule;
    for (const auto& subrecord : record.subrecords) {
      const auto found = std::find_if(rules.begin(), rules.end(),
          [&](const fo4::schema::SubrecordAuthoringConstraint& rule) { return rule.signature == subrecord.signature; });
      if (found == rules.end()) continue;
      const auto index = static_cast<std::size_t>(found - rules.begin());
      EXPECT_FALSE(last_rule.has_value() && index < *last_rule) << subrecord.signature.to_string() << " is out of authoring order";
      last_rule = index;
    }
    for (const auto& rule : rules) {
      const auto present = static_cast<std::size_t>(std::count_if( record.subrecords.begin(), record.subrecords.end(),
          [&](const fo4::Subrecord& sub) { return sub.signature == rule.signature; }));
      EXPECT_GE(present, static_cast<std::size_t>(rule.minimum)) << rule.signature.to_string();
      EXPECT_LE(present, static_cast<std::size_t>(rule.maximum)) << rule.signature.to_string();
    }
  });
  if (std::string_view(GetParam()) == "Fallout4.esm") { EXPECT_GT(counts.size(), 0u); }
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, AudioRecordsReal, testing::ValuesIn(fo4::test::kOfficialMasters));
namespace typed_audio_real {
TEST(AudioRecordsRealData, EffectChainReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "AECH", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_audio_effect_chain(plugin, fo4::forms::decode_audio_effect_chain(plugin, key));
      }));
}
TEST(AudioRecordsRealData, SoundOutputModelReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "SOPM", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_sound_output_model(plugin, fo4::forms::decode_sound_output_model(plugin, key));
      }));
}
TEST(AudioRecordsRealData, CategorySnapshotReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "SCSN", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_audio_category_snapshot(plugin, fo4::forms::decode_audio_category_snapshot(plugin, key));
      }));
}
TEST(AudioRecordsRealData, AnimationSoundTagSetReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus( "STAG", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_animation_sound_tag_set(plugin, fo4::forms::decode_animation_sound_tag_set(plugin, key));
      }));
}
}  // namespace typed_audio_real
}  // namespace sec_test_audio_records_real

namespace sec_test_base_items_real {
namespace {
constexpr std::string_view k_signatures[] = {"ALCH", "AMMO", "BOOK", "INGR", "KEYM", "ARTO", "IDLM"};
class BaseItemsReal : public testing::TestWithParam<const char*> {};
std::size_t count_subrecords(const fo4::Record& record, fo4::Signature signature) {
  return static_cast<std::size_t>(std::count_if( record.subrecords.begin(), record.subrecords.end(),
      [&](const fo4::Subrecord& sub) { return sub.signature == signature; }));
}
TEST_P(BaseItemsReal, RowsDecodeAndAuthoringLimitsHold) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / GetParam();
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  std::size_t total = 0;
  for (const auto signature_text : k_signatures) {
    const auto signature = fo4::Signature::from_string(signature_text);
    const auto constraint = fo4::schema::record_authoring_constraint(signature);
    ASSERT_TRUE(constraint.has_value()) << signature_text;
    const auto rules = fo4::schema::authoring_subrecords(*constraint);
    const auto scalars = fo4::schema::scalar_fields(signature);
    const auto links = fo4::schema::formlink_fields(signature);
    std::vector<fo4::FormKey> records;
    fo4::visit_records(plugin, [&](const fo4::Record& record) {
      if (record.header.signature == signature) records.push_back(record.form_key);
    });
    total += records.size();
    for (const auto& key : records) {
      const auto* record = fo4::find_record(plugin, key);
      ASSERT_NE(record, nullptr);
      for (const auto& sub : record->subrecords) {
        for (const auto& field : scalars) {
          if (sub.signature != field.scalar.subrecord) continue;
          if (field.scalar.payload_size != 0 && sub.data.size() != field.scalar.payload_size) {
            ADD_FAILURE() << GetParam() << ' ' << key.to_string() << ' ' << field.path << ": " << sub.signature.to_string() << " is " << sub.data.size()
                          << " bytes, expected " << field.scalar.payload_size;
            continue;
          }
          try {
            const auto bytes = fo4::schema::scalar_field_bytes(sub.data, field.scalar);
            if (!bytes.empty()) static_cast<void>(fo4::schema::decode_scalar(bytes, field.scalar));
          } catch (const std::exception& error) { ADD_FAILURE() << GetParam() << ' ' << key.to_string() << ' ' << field.path << ": " << error.what(); }
        }
        for (const auto& field : links) {
          if (sub.signature != field.subrecord) continue;
          const auto& sizes = field.payload_sizes;
          if (sizes[0] != 0 && sub.data.size() != sizes[0] && sub.data.size() != sizes[1]) {
            ADD_FAILURE() << GetParam() << ' ' << key.to_string() << ' ' << field.path << ": "
                          << sub.signature.to_string() << " is " << sub.data.size() << " bytes";
          }
        }
      }
      for (const auto& rule : rules) {
        const auto count = count_subrecords(*record, rule.signature);
        EXPECT_GE(count, static_cast<std::size_t>(rule.minimum)) << GetParam() << ' ' << key.to_string() << ' '
                                       << signature_text << ' ' << rule.signature.to_string();
        EXPECT_LE(count, static_cast<std::size_t>(rule.maximum)) << GetParam() << ' ' << key.to_string() << ' '
                                       << signature_text << ' ' << rule.signature.to_string();
      }
    }
  }
  if (std::string_view{GetParam()} == "Fallout4.esm") { EXPECT_GT(total, 0u); }
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, BaseItemsReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}
}  // namespace sec_test_base_items_real

namespace sec_test_static_light_records_real {
namespace {
constexpr std::array<std::string_view, 7> k_batch{"STAT", "LIGH", "BNDS", "LAYR", "LGTM", "MSWP", "TXST"};
constexpr std::size_t k_authoring_sample = 64;
class StaticLightReal : public testing::TestWithParam<const char*> {};
bool in_batch(fo4::Signature signature) {
  return std::any_of(k_batch.begin(), k_batch.end(), [&](std::string_view name) { return signature == fo4::Signature::from_string(name); });
}
}  // namespace
TEST_P(StaticLightReal, BatchRowsDecodeAndAuthoringMinimumsHold) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / GetParam();
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  std::vector<fo4::FormKey> keys;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (in_batch(record.header.signature)) keys.push_back(record.form_key);
  });
  for (const auto& key : keys) {
    try {
      const auto* record = fo4::find_record(plugin, key);
      ASSERT_NE(record, nullptr);
      const auto fields = fo4::schema::scalar_fields(record->header.signature);
      for (const auto& field : fields) {
        for (const auto& subrecord : record->subrecords) {
          if (subrecord.signature != field.scalar.subrecord) continue;
          const auto bytes = fo4::schema::scalar_field_bytes(subrecord.data, field.scalar);
          if (!bytes.empty()) static_cast<void>(fo4::schema::decode_scalar(bytes, field.scalar));
        }
      }
      for (const auto& field : fo4::schema::formlink_fields(record->header.signature)) {
        const fo4::schema::FieldShape shape{field.subrecord, field.offset, 4, 0, false};
        const auto slots = fo4::schema::resolve_field_slots(*record, shape, field.address);
        for (const auto& slot : slots.slots) {
          if (!slot.valid) { ADD_FAILURE() << GetParam() << ' ' << key.to_string() << ' ' << field.path << " is not decodable"; }
        }
      }
    } catch (const std::exception& error) { ADD_FAILURE() << GetParam() << ' ' << key.to_string() << ": " << error.what(); }
  }
  const auto step = std::max<std::size_t>(1, keys.size() / k_authoring_sample);
  for (std::size_t index = 0; index < keys.size(); index += step) {
    for (const auto& issue : fo4::schema::preflight_authoring_record(plugin, keys[index])) {
      if (issue.severity == fo4::schema::PreflightSeverity::error) {
        ADD_FAILURE() << GetParam() << ' ' << keys[index].to_string() << ' ' << issue.path << ": " << issue.message;
      }
    }
  }
  if (std::string_view(GetParam()) == "Fallout4.esm") { EXPECT_GT(keys.size(), 0u); }
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, StaticLightReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}  // namespace sec_test_static_light_records_real

namespace sec_test_story_manager_records_real {
namespace {
constexpr std::string_view k_batch[] = {"SMBN", "SMEN", "SMQN", "SCCO", "TRNS", "CPTH"};
constexpr std::size_t k_link_sample = 64;
std::size_t batch_index(fo4::Signature signature) {
  for (std::size_t i = 0; i < std::size(k_batch); ++i) { if (signature == fo4::Signature::from_string(k_batch[i])) return i; }
  return std::size(k_batch);
}
class StoryManagerRecordsReal : public testing::TestWithParam<const char*> {};
TEST_P(StoryManagerRecordsReal, EveryBatchRecordMatchesItsAuthoringAndDecodesEveryRow) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / GetParam();
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  std::size_t batch_records = 0;
  std::array<std::size_t, std::size(k_batch)> sampled{};
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    const auto signature = record.header.signature;
    const auto index = batch_index(signature);
    if (index == std::size(k_batch)) return;
    ++batch_records;
    const auto rules = fo4::schema::authoring_subrecords(*fo4::schema::record_authoring_constraint(signature));
    for (const auto& rule : rules) {
      const auto count = static_cast<std::size_t>(std::count_if( record.subrecords.begin(), record.subrecords.end(),
          [&](const auto& subrecord) { return subrecord.signature == rule.signature; }));
      EXPECT_GE(count, static_cast<std::size_t>(rule.minimum)) << record.form_key.to_string() << ' ' << rule.signature.to_string();
      EXPECT_LE(count, static_cast<std::size_t>(rule.maximum)) << record.form_key.to_string() << ' ' << rule.signature.to_string();
    }
    std::size_t last = 0;
    for (const auto& subrecord : record.subrecords) {
      const auto rule = std::find_if(rules.begin(), rules.end(), [&](const auto& candidate) { return candidate.signature == subrecord.signature; });
      if (rule == rules.end()) continue;
      const auto position = static_cast<std::size_t>(std::distance(rules.begin(), rule));
      EXPECT_GE(position, last) << record.form_key.to_string() << ' ' << subrecord.signature.to_string();
      last = position;
    }
    for (const auto& field : fo4::schema::scalar_fields(signature)) {
      for (const auto& subrecord : record.subrecords) {
        if (subrecord.signature != field.scalar.subrecord) continue;
        const auto bytes = fo4::schema::scalar_field_bytes(subrecord.data, field.scalar);
        if (!bytes.empty()) static_cast<void>(fo4::schema::decode_scalar(bytes, field.scalar));
      }
    }
    if (sampled[index]++ < k_link_sample) {
      for (const auto& field : fo4::schema::formlink_fields(signature)) {
        EXPECT_TRUE(fo4::record_field_count(plugin, record.form_key, field).has_value()) << field.path;
      }
    }
    if (signature == fo4::Signature::from_string("SMQN")) {
      // Regression: the list length must equal the derived QNAM counter, or a list that skips an entry desyncs the node's quest count.
      const auto quests = fo4::schema::formlink_list_descriptor(signature, "SMQN\\Quests");
      ASSERT_TRUE(quests.has_value());
      std::uint32_t declared = 0;
      std::size_t counters = 0;
      for (const auto& subrecord : record.subrecords) {
        if (subrecord.signature != fo4::Signature::from_string("QNAM")) continue;
        ++counters;
        if (subrecord.data.size() != 4) continue;
        for (std::size_t byte = 0; byte < 4; ++byte) {
          declared |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(subrecord.data[byte])) << (8 * byte);
        }
      }
      EXPECT_EQ(counters, 1u) << record.form_key.to_string();
      try {
        const auto values = fo4::schema::record_formlink_list_values(plugin, record.form_key, *quests);
        ASSERT_TRUE(values.has_value());
        EXPECT_EQ(values->size(), declared) << record.form_key.to_string();
      } catch (const fo4::FormIdError& error) {
        if (record.form_key != fo4::FormKey::parse("00089E:Fallout4.esm") || std::string_view{error.what()}.find("master index 1") == std::string_view::npos) {
          FAIL() << record.form_key.to_string() << ": " << error.what();
        }
      }
    }
  });
  if (std::string_view(GetParam()) == "Fallout4.esm") { EXPECT_GT(batch_records, 0u); }
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, StoryManagerRecordsReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}  // namespace
}  // namespace sec_test_story_manager_records_real

namespace sec_test_sound_real {
namespace {
class SoundRealData : public testing::TestWithParam<const char*> {};
void expect_link(const std::optional<fo4::FormKey>& native, radicle_form_key abi) {
  const bool present = native && !native->owner().empty();
  EXPECT_EQ(abi.plugin != nullptr, present);
  if (present && abi.plugin) {
    EXPECT_EQ(fo4::PluginKey::from_filename(abi.plugin), native->owner());
    EXPECT_EQ(abi.local_id, native->local().value());
  } else { EXPECT_EQ(abi.local_id, 0u); }
}
void expect_text(std::optional<std::string_view> native, const char* abi) {
  EXPECT_EQ(abi != nullptr, native.has_value());
  if (native && abi) {
    EXPECT_EQ(std::string_view{abi}, fo4::text::windows1252_to_utf8(*native));
  }
}
bool same_subrecords(const fo4::Record& left, const fo4::Record& right) {
  return left.header.flags.value() == right.header.flags.value() &&
         left.header.form_version == right.header.form_version && left.compressed == right.compressed && left.subrecords.size() == right.subrecords.size() &&
         std::equal(left.subrecords.begin(), left.subrecords.end(), right.subrecords.begin(), [](const fo4::Subrecord& a, const fo4::Subrecord& b) {
                      return a.signature == b.signature && a.extended_size == b.extended_size && a.data == b.data;
                    });
}
TEST_P(SoundRealData, DecodesEverySoundRecordThroughNativeAndAbiAndPreservesSubrecords) {
  const auto* dir = ::fo4::test::fo4_data_dir_cstr();
  if (!dir) { GTEST_SKIP() << "set FO4_DATA_DIR to installed Fallout 4 data"; }
  record_game_build(detect_game_build(dir));
  const auto path = std::filesystem::path{dir} / GetParam();
  if (!std::filesystem::exists(path)) { GTEST_SKIP() << "missing official master: " << path; }
  const std::filesystem::path paths[] = {path};
  const auto env = fo4::env::Environment::load(paths);
  const auto name = path.string(); const char* names[] = {name.c_str()}; radicle_env* abi = nullptr;
  ASSERT_EQ(radicle_env_load(names, 1, &abi), RADICLE_STATUS_OK);
  const radicle_record** records = nullptr; std::size_t count = 0;
  ASSERT_EQ(radicle_env_plugin_records(abi, 0, &records, &count), RADICLE_STATUS_OK);
  const auto native_records = env.plugin_records(0);
  ASSERT_EQ(count, native_records.size());
  std::map<std::string, int> totals{{"SNDR", 0}, {"SOUN", 0}, {"MUSC", 0}, {"FSTP", 0}, {"FSTS", 0}};
  for (std::size_t i = 0; i < count; ++i) {
    const auto* ref = native_records[i];
    const auto type = ref->record->header.signature.to_string();
    if (type != "SNDR" && type != "SOUN" && type != "MUSC" && type != "FSTP" && type != "FSTS") continue;
    SCOPED_TRACE(ref->record->form_key.to_string()); ++totals[type];
    if (type == "SNDR") {
      const auto native = fo4::env::decode_sound_descriptor(env, *ref);
      const radicle_sound_descriptor* d = nullptr;
      ASSERT_EQ(radicle_sound_descriptor_decode(abi, records[i], &d), RADICLE_STATUS_OK);
      ASSERT_NE(d, nullptr);
      EXPECT_EQ(d->has_kind, native.kind.has_value());
      if (native.kind) { EXPECT_EQ(d->kind, *native.kind); }
      expect_link(native.category, d->category);
      expect_link(native.alternate, d->alternate);
      expect_link(native.output_model, d->output_model);
      expect_link(native.base_descriptor, d->base_descriptor);
      ASSERT_EQ(d->descriptor_count, native.descriptors.size());
      for (std::size_t j = 0; j < native.descriptors.size(); ++j) { expect_link(native.descriptors[j], d->descriptors[j]); }
      ASSERT_EQ(d->file_count, native.files.size());
      for (std::size_t j = 0; j < native.files.size(); ++j) { expect_text(native.files[j], d->files[j].path); }
      EXPECT_EQ(d->has_controls, native.controls.has_value());
      if (native.controls) {
        for (std::size_t j = 0; j < native.controls->size(); ++j) { EXPECT_EQ(d->controls[j], (*native.controls)[j]); }
      }
      EXPECT_EQ(d->has_playback, native.playback.has_value());
      if (native.playback) {
        EXPECT_EQ(d->playback.frequency_shift, native.playback->frequency_shift);
        EXPECT_EQ(d->playback.frequency_variance, native.playback->frequency_variance);
        EXPECT_EQ(d->playback.priority, native.playback->priority);
        EXPECT_EQ(d->playback.db_variance, native.playback->db_variance);
        EXPECT_EQ(d->playback.attenuation_hundredths, native.playback->attenuation_hundredths);
      }
      ASSERT_EQ(d->rate_file_count, native.rate_files.size());
      for (std::size_t j = 0; j < native.rate_files.size(); ++j) {
        EXPECT_EQ(d->rate_files[j].rpm, native.rate_files[j].rpm);
        expect_text(native.rate_files[j].file, d->rate_files[j].path);
      }
      radicle_sound_descriptor_free(d);
    } else if (type == "SOUN") {
      const auto native = fo4::env::decode_sound_marker(env, *ref);
      radicle_sound_marker_info m{};
      ASSERT_EQ(radicle_sound_marker_get_info(abi, records[i], &m), RADICLE_STATUS_OK);
      expect_link(native.descriptor, m.descriptor);
      EXPECT_EQ(m.has_repeat, native.repeat.has_value());
      if (native.repeat) {
        EXPECT_EQ(m.min_time, native.repeat->min_time);
        EXPECT_EQ(m.max_time, native.repeat->max_time);
        EXPECT_EQ(m.has_stackable, native.repeat->stackable.has_value());
        if (native.repeat->stackable) { EXPECT_EQ(m.stackable, *native.repeat->stackable); }
      }
    } else if (type == "MUSC") {
      const auto native = fo4::env::decode_music_type(env, *ref);
      const radicle_music_type* m = nullptr;
      ASSERT_EQ(radicle_music_type_decode(abi, records[i], &m), RADICLE_STATUS_OK);
      ASSERT_NE(m, nullptr);
      EXPECT_EQ(m->has_flags, native.flags.has_value());
      if (native.flags) { EXPECT_EQ(m->flags, *native.flags); }
      EXPECT_EQ(m->has_priority, native.priority.has_value());
      if (native.priority) { EXPECT_EQ(m->priority, *native.priority); }
      EXPECT_EQ(m->ducking_hundredths, native.ducking_hundredths.value_or(0));
      EXPECT_EQ(m->has_fade_duration, native.fade_duration.has_value());
      if (native.fade_duration) { EXPECT_EQ(m->fade_duration, *native.fade_duration); }
      ASSERT_EQ(m->track_count, native.tracks.size());
      for (std::size_t j = 0; j < native.tracks.size(); ++j) { expect_link(native.tracks[j], m->tracks[j]); }
      radicle_music_type_free(m);
    } else if (type == "FSTP") {
      const auto native = fo4::env::decode_footstep(env, *ref);
      radicle_footstep_info f{};
      ASSERT_EQ(radicle_footstep_get_info(abi, records[i], &f), RADICLE_STATUS_OK);
      expect_link(native.impact_set, f.impact_set);
      expect_text(native.tag, f.tag);
    } else {
      const auto native = fo4::env::decode_footstep_set(env, *ref);
      const radicle_footstep_set* f = nullptr;
      ASSERT_EQ(radicle_footstep_set_decode(abi, records[i], &f), RADICLE_STATUS_OK);
      ASSERT_NE(f, nullptr);
      std::size_t offset = 0;
      for (std::size_t category = 0; category < native.categories.size(); ++category) {
        EXPECT_EQ(f->counts[category], native.categories[category].size());
        ASSERT_LE(offset + native.categories[category].size(), f->step_count);
        for (const auto& key : native.categories[category]) { expect_link(key, f->steps[offset++]); }
      }
      EXPECT_EQ(f->step_count, offset);
      radicle_footstep_set_free(f);
    }
  }
  radicle_free_record_array(records); radicle_env_destroy(abi);
  for (const auto& [type, total] : totals) RecordProperty(type, total);
  int unresolved = 0;
  int cross_master = 0;
  for (const auto* ref : native_records) {
    if (ref->record->header.signature.to_string() != "SOUN") continue;
    const auto marker = fo4::env::decode_sound_marker(env, *ref);
    if (!marker.descriptor) continue;
    if (env.winner(*marker.descriptor) == nullptr) { ++cross_master; continue; }
    try {
      const auto files = fo4::env::resolve_sound_files(env, *ref);
      if (std::none_of(files.begin(), files.end(), [](std::string_view file) { return !file.empty(); })) ++unresolved;
    } catch (const fo4::env::WorldDecodeError&) { ++unresolved; }
  }
  RecordProperty("SoundMarkerUnresolved", unresolved);
  RecordProperty("SoundMarkerCrossMaster", cross_master);
  EXPECT_EQ(unresolved, 0);
  auto plugin = env.plugin(0);
  plugin.original_range.clear();
  fo4::visit_records(plugin, [](auto& record) {
    if (record.header.signature != fo4::sig_tes4) record.original_range.clear();
  });
  const auto bytes = fo4::write_plugin(plugin);
  const auto reread = fo4::read_plugin(bytes, plugin.path);
  const fo4::RecordIndex index(reread);
  for (const auto* ref : native_records) {
    if (ref->record->header.signature == fo4::sig_tes4) continue;
    SCOPED_TRACE(ref->record->form_key.to_string());
    const auto* after = index.find(ref->record->form_key);
    ASSERT_NE(after, nullptr);
    EXPECT_TRUE(same_subrecords(*after, *ref->record));
  }
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, SoundRealData, testing::ValuesIn(fo4::test::kOfficialMasters));
}
}  // namespace sec_test_sound_real

namespace sec_test_magic_location_records_real {
namespace {
constexpr std::string_view k_signatures[] = {"MGEF", "SPEL", "LCTN"};
class MagicLocationReal : public testing::TestWithParam<const char*> {};
std::size_t count_subrecords(const fo4::Record& record, fo4::Signature signature) {
  return static_cast<std::size_t>(std::count_if( record.subrecords.begin(), record.subrecords.end(),
      [&](const fo4::Subrecord& sub) { return sub.signature == signature; }));
}
TEST_P(MagicLocationReal, RowsDecodeAndAuthoringLimitsHold) {
  const auto* directory = ::fo4::test::fo4_data_dir_cstr();
  if (!directory) { GTEST_SKIP() << "set FO4_DATA_DIR to run official-master coverage"; }
  record_game_build(detect_game_build(directory));
  const auto path = std::filesystem::path(directory) / GetParam();
  ASSERT_TRUE(std::filesystem::is_regular_file(path));
  auto plugin = fo4::read_plugin_file(path);
  std::size_t total = 0;
  for (const auto signature_text : k_signatures) {
    const auto signature = fo4::Signature::from_string(signature_text);
    const auto constraint = fo4::schema::record_authoring_constraint(signature);
    ASSERT_TRUE(constraint.has_value()) << signature_text;
    const auto rules = fo4::schema::authoring_subrecords(*constraint);
    const auto scalars = fo4::schema::scalar_fields(signature);
    const auto links = fo4::schema::formlink_fields(signature);
    std::vector<const fo4::Record*> records;
    fo4::visit_records(plugin, [&](const fo4::Record& record) {
      if (record.header.signature == signature) records.push_back(&record);
    });
    total += records.size();
    for (const auto* record : records) {
      const auto& key = record->form_key;
      for (const auto& sub : record->subrecords) {
        for (const auto& field : scalars) {
          if (sub.signature != field.scalar.subrecord) continue;
          if (field.scalar.payload_size != 0 && sub.data.size() != field.scalar.payload_size) {
            ADD_FAILURE() << GetParam() << ' ' << key.to_string() << ' ' << field.path << ": " << sub.signature.to_string() << " is " << sub.data.size()
                          << " bytes, expected " << field.scalar.payload_size;
            continue;
          }
          try {
            const auto bytes = fo4::schema::scalar_field_bytes(sub.data, field.scalar);
            if (!bytes.empty()) static_cast<void>(fo4::schema::decode_scalar(bytes, field.scalar));
          } catch (const std::exception& error) { ADD_FAILURE() << GetParam() << ' ' << key.to_string() << ' ' << field.path << ": " << error.what(); }
        }
        for (const auto& field : links) {
          if (sub.signature != field.subrecord) continue;
          const auto& sizes = field.payload_sizes;
          if (sizes[0] != 0 && sub.data.size() != sizes[0] && sub.data.size() != sizes[1]) {
            ADD_FAILURE() << GetParam() << ' ' << key.to_string() << ' ' << field.path << ": "
                          << sub.signature.to_string() << " is " << sub.data.size() << " bytes";
          }
        }
      }
      std::size_t last = 0;
      for (const auto& sub : record->subrecords) {
        const auto it = std::find_if(rules.begin(), rules.end(), [&](const auto& rule) { return rule.signature == sub.signature; });
        if (it == rules.end()) continue;
        const auto index = static_cast<std::size_t>(it - rules.begin());
        EXPECT_GE(index, last) << GetParam() << ' ' << key.to_string() << ' ' << sub.signature.to_string();
        last = index;
      }
      for (const auto& rule : rules) {
        const auto count = count_subrecords(*record, rule.signature);
        EXPECT_GE(count, static_cast<std::size_t>(rule.minimum)) << GetParam() << ' ' << key.to_string() << ' '
                                       << signature_text << ' ' << rule.signature.to_string();
        EXPECT_LE(count, static_cast<std::size_t>(rule.maximum)) << GetParam() << ' ' << key.to_string() << ' '
                                       << signature_text << ' ' << rule.signature.to_string();
      }
    }
  }
  if (std::string_view{GetParam()} == "Fallout4.esm") { EXPECT_GT(total, 0u); }
}
INSTANTIATE_TEST_SUITE_P(OfficialMasters, MagicLocationReal, testing::ValuesIn(fo4::test::kOfficialMasters));
}
}  // namespace sec_test_magic_location_records_real
