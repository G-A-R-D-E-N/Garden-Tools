#include "fo4/forms/activator_records.hpp"
#include "fo4/forms/definition_records.hpp"
#include "fo4/forms/gameplay_definitions.hpp"
#include "fo4/forms/land_edit.hpp"
#include "fo4/forms/manager_records.hpp"
#include "fo4/forms/placed_projectile.hpp"
#include "fo4/forms/visual_records.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "typed_record_testing.hpp"

#include <gtest/gtest.h>

#include <variant>

namespace typed_activator_real {

TEST(ActivatorRecordsRealData, MoveableStaticReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "MSTT", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_moveable_static(plugin, fo4::forms::decode_moveable_static(plugin, key));
      }));
}

TEST(ActivatorRecordsRealData, TalkingActivatorReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "TACT", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_talking_activator(plugin, fo4::forms::decode_talking_activator(plugin, key));
      }));
}

}  // namespace typed_activator_real

namespace typed_definition_real {

TEST(DefinitionRecordsRealData, PackInReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "PKIN", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_pack_in(plugin, fo4::forms::decode_pack_in(plugin, key));
      }));
}

TEST(DefinitionRecordsRealData, DualCastDataReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
                                     "DUAL",
                                     [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
                                       return fo4::forms::encode_dual_cast_data(
                                           plugin, fo4::forms::decode_dual_cast_data(plugin, key));
                                     }),
                                 false);
}

TEST(DefinitionRecordsRealData, SoundKeywordMappingReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "KSSM", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_sound_keyword_mapping(plugin, fo4::forms::decode_sound_keyword_mapping(plugin, key));
      }));
}

TEST(DefinitionRecordsRealData, CollisionLayerReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "COLL", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_collision_layer(plugin, fo4::forms::decode_collision_layer(plugin, key));
      }));
}

TEST(DefinitionRecordsRealData, MovementTypeReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "MOVT", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_movement_type(plugin, fo4::forms::decode_movement_type(plugin, key));
      }));
}

TEST(DefinitionRecordsRealData, ClassReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "CLAS", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_class(plugin, fo4::forms::decode_class(plugin, key));
      }));
}

TEST(DefinitionRecordsRealData, AssociationTypeReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "ASTP", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_association_type(plugin, fo4::forms::decode_association_type(plugin, key));
      }));
}

}  // namespace typed_definition_real

namespace typed_gameplay_definitions_real {

TEST(GameplayDefinitionsRealData, ActionReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "AACT", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_action(plugin, fo4::forms::decode_action(plugin, key));
      }));
}

TEST(GameplayDefinitionsRealData, LocationReferenceTypeReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "LCRT", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_location_reference_type(plugin, fo4::forms::decode_location_reference_type(plugin, key));
      }));
}

TEST(GameplayDefinitionsRealData, AimModelReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "AMDL", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_aim_model(plugin, fo4::forms::decode_aim_model(plugin, key));
      }));
}

TEST(GameplayDefinitionsRealData, AttractionRuleReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "AORU", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_attraction_rule(plugin, fo4::forms::decode_attraction_rule(plugin, key));
      }));
}

TEST(GameplayDefinitionsRealData, DefaultObjectReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "DFOB", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_default_object(plugin, fo4::forms::decode_default_object(plugin, key));
      }));
}

TEST(GameplayDefinitionsRealData, DialogViewReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "DLVW", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_dialog_view(plugin, fo4::forms::decode_dialog_view(plugin, key));
      }));
}

TEST(GameplayDefinitionsRealData, DamageTypeReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "DMGT", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_damage_type(plugin, fo4::forms::decode_damage_type(plugin, key));
      }));
}

TEST(GameplayDefinitionsRealData, EquipTypeReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "EQUP", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_equip_type(plugin, fo4::forms::decode_equip_type(plugin, key));
      }));
}

TEST(GameplayDefinitionsRealData, PlayerReferenceReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "PLYR", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_player_reference(plugin, fo4::forms::decode_player_reference(plugin, key));
      }), false);
}

TEST(GameplayDefinitionsRealData, RelationshipReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "RELA", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_relationship(plugin, fo4::forms::decode_relationship(plugin, key));
      }));
}

TEST(GameplayDefinitionsRealData, VisualEffectReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "RFCT", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_visual_effect(plugin, fo4::forms::decode_visual_effect(plugin, key));
      }));
}

TEST(GameplayDefinitionsRealData, ReferenceGroupReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "RFGP", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_reference_group(plugin, fo4::forms::decode_reference_group(plugin, key));
      }));
}

TEST(GameplayDefinitionsRealData, VoiceTypeReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "VTYP", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_voice_type(plugin, fo4::forms::decode_voice_type(plugin, key));
      }));
}

TEST(GameplayDefinitionsRealData, ZoomReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "ZOOM", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_zoom(plugin, fo4::forms::decode_zoom(plugin, key));
      }));
}

}  // namespace typed_gameplay_definitions_real

namespace typed_land_water_screenshot_real {

namespace {

std::vector<fo4::Subrecord> picked(const fo4::Record& record, std::initializer_list<const char*> signatures) {
  std::vector<fo4::Subrecord> out;
  for (const auto& sub : record.subrecords) {
    for (const auto* signature : signatures) {
      if (sub.signature == fo4::sig(signature)) out.push_back(sub);
    }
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
          const auto message = fo4::test::first_difference_of(
              picked(*record, {"MPCD"}), fo4::forms::encode_land_hires_heightfield(payloads));
          if (!message.empty()) failures.push_back(std::string{name} + " " + record->form_key.to_string() + ": " + message);
        } else if (signature == "REFR" && (fo4::find_subrecord(*record, fo4::sig("XCZA")) != nullptr ||
                                            fo4::find_subrecord(*record, fo4::sig("XCZR")) != nullptr ||
                                            fo4::find_subrecord(*record, fo4::sig("XCZC")) != nullptr)) {
          const auto decoded = fo4::forms::decode_water_currents(plugin, record->form_key);
          currents += decoded.size();
          const auto message = fo4::test::first_difference_of(
              picked(*record, {"XCZR", "XCZC", "XCZA"}), fo4::forms::encode_water_currents(plugin, decoded));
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
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "NOCM", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_navmesh_obstacle_manager(plugin, fo4::forms::decode_navmesh_obstacle_manager(plugin, key));
      }));
}

TEST(ManagerRecordsRealData, ObjectVisibilityManagerReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "OVIS", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_object_visibility_manager(plugin, fo4::forms::decode_object_visibility_manager(plugin, key));
      }));
}

}  // namespace typed_manager_real

namespace typed_placed_projectile_real {

namespace {

void expect_corpus_roundtrip(const char* signature, bool expect_records) {
  fo4::test::expect_clean_corpus(
      fo4::test::roundtrip_corpus(signature,
                                  [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
                                    return fo4::forms::encode_placed_projectile(
                                        plugin, fo4::forms::decode_placed_projectile(plugin, key));
                                  }),
      expect_records);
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
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "ANIO", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_animated_object(plugin, fo4::forms::decode_animated_object(plugin, key));
      }));
}

TEST(VisualRecordsRealData, DebrisReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "DEBR", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_debris(plugin, fo4::forms::decode_debris(plugin, key));
      }));
}

TEST(VisualRecordsRealData, LensFlareReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "LENS", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_lens_flare(plugin, fo4::forms::decode_lens_flare(plugin, key));
      }));
}

TEST(VisualRecordsRealData, MaterialObjectReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "MATO", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_material_object(plugin, fo4::forms::decode_material_object(plugin, key));
      }));
}

TEST(VisualRecordsRealData, ShaderParticleGeometryReencodesEveryShippedRecord) {
  fo4::test::expect_clean_corpus(fo4::test::roundtrip_corpus(
      "SPGD", [](const fo4::Plugin& plugin, const fo4::FormKey& key) {
        return fo4::forms::encode_shader_particle_geometry(plugin, fo4::forms::decode_shader_particle_geometry(plugin, key));
      }));
}

}  // namespace typed_visual_real
