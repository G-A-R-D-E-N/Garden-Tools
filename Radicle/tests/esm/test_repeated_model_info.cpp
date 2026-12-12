#include "object_base_fixture.hpp"

using namespace object_base_fixture;

namespace {

constexpr ModelTexture k_stage_one_texture{0x01020304, "dds", 0x05060708};
constexpr ModelTexture k_stage_two_textures[] = {{0x11121314, "dds", 0x15161718},
                                                 {0x21222324, "dds", 0x25262728}};
constexpr ModelTexture k_stage_two_material{0x31323334, "bgsm", 0x35363738};
constexpr std::uint32_t k_stage_one_addon = 7;

}  // namespace

TEST(RepeatedModelInfo, EveryDestructionStageDecodesItsOwnModelInfo) {
  const auto plugin = destructible_acti_plugin(
      {{"DEST", zeros(8)}, {"DSTD", zeros(20)}, {"DMDL", zstr("Stage1.nif")},
       {"DMDT", modt_data({k_stage_one_texture}, {k_stage_one_addon}, {}, 1)},
       {"DSTF", Bytes{}}, {"DSTD", zeros(20)}, {"DMDL", zstr("Stage2.nif")},
       {"DMDT", modt_data({k_stage_two_textures[0], k_stage_two_textures[1]}, {}, {k_stage_two_material}, 1)},
       {"DSTF", Bytes{}}});
  const auto* acti = only_acti(plugin);
  ASSERT_NE(acti, nullptr);

  EXPECT_EQ(decoded_slots(*acti, "ACTI\\DestructionModelInfoTextureFileHash"),
            model_values({k_stage_one_texture.file_hash, k_stage_two_textures[0].file_hash,
                          k_stage_two_textures[1].file_hash}));
  EXPECT_EQ(decoded_slots(*acti, "ACTI\\DestructionModelInfoTextureFolderHash"),
            model_values({k_stage_one_texture.folder_hash, k_stage_two_textures[0].folder_hash,
                          k_stage_two_textures[1].folder_hash}));
  EXPECT_EQ(decoded_slots(*acti, "ACTI\\DestructionModelInfoAddonNode"),
            model_values({k_stage_one_addon}));
  EXPECT_EQ(decoded_slots(*acti, "ACTI\\DestructionModelInfoMaterialFileHash"),
            model_values({k_stage_two_material.file_hash}));
  EXPECT_EQ(decoded_slots(*acti, "ACTI\\DestructionModelInfoMaterialExtension"),
            model_values({four_cc(k_stage_two_material.extension)}));
}

TEST(RepeatedModelInfo, AMalformedStageDoesNotHideTheNextStage) {
  ByteWriter overrun;
  overrun.bytes = modt_data({k_stage_one_texture}, {}, {}, 1);
  overrun.patch_u32(4, 5);
  const auto plugin = destructible_acti_plugin(
      {{"DEST", zeros(8)}, {"DSTD", zeros(20)}, {"DMDL", zstr("Stage1.nif")}, {"DMDT", overrun.bytes},
       {"DSTF", Bytes{}}, {"DSTD", zeros(20)}, {"DMDL", zstr("Stage2.nif")},
       {"DMDT", modt_data({k_stage_two_textures[0]}, {}, {}, 1)}, {"DSTF", Bytes{}}});
  const auto* acti = only_acti(plugin);
  ASSERT_NE(acti, nullptr);
  EXPECT_EQ(decoded_slots(*acti, "ACTI\\DestructionModelInfoTextureFileHash"),
            model_values({k_stage_two_textures[0].file_hash}));
}

TEST(RepeatedModelInfo, StaticAndActivatorRecordsDecodeEveryDestructionStage) {
  for (const char* signature : {"MSTT", "TACT"}) {
    const auto plugin = template_record_plugin(
        signature, 0x832,
        {{"EDID", zstr("RadicleDestructible")},
         {"DEST", zeros(8)},
         {"DSTD", zeros(20)},
         {"DMDL", zstr("Stage1.nif")},
         {"DMDT", modt_data({k_stage_one_texture}, {k_stage_one_addon}, {}, 1)},
         {"DSTF", Bytes{}},
         {"DSTD", zeros(20)},
         {"DMDL", zstr("Stage2.nif")},
         {"DMDT", modt_data({k_stage_two_textures[0]}, {}, {k_stage_two_material}, 1)},
         {"DSTF", Bytes{}}});
    const auto* record = only_record(plugin, signature);
    ASSERT_NE(record, nullptr) << signature;
    const std::string prefix = std::string(signature) + "\\" + "DestructionModelInfo";
    EXPECT_EQ(decoded_slots(*record, prefix + "TextureFileHash"),
              model_values({k_stage_one_texture.file_hash, k_stage_two_textures[0].file_hash}));
    EXPECT_EQ(decoded_slots(*record, prefix + "AddonNode"), model_values({k_stage_one_addon}));
    EXPECT_EQ(decoded_slots(*record, prefix + "MaterialFileHash"),
              model_values({k_stage_two_material.file_hash}));
  }
}

TEST(RepeatedModelInfo, DebrisModelsDecodeEveryRepeatedModt) {
  const auto plugin = template_record_plugin(
      "DEBR", 0x831,
      {{"EDID", zstr("RadicleDebr")},
       {"DATA", Bytes{std::byte{50}, std::byte{'a'}, std::byte{0}, std::byte{0}}},
       {"MODT", modt_data({k_stage_one_texture}, {}, {}, 1)},
       {"DATA", Bytes{std::byte{50}, std::byte{'b'}, std::byte{0}, std::byte{0}}},
       {"MODT", modt_data({k_stage_two_textures[0], k_stage_two_textures[1]}, {}, {}, 1)}});
  const auto* debr = only_record(plugin, "DEBR");
  ASSERT_NE(debr, nullptr);
  EXPECT_EQ(decoded_slots(*debr, "DEBR\\DebrisModelInfoTextureFileHash"),
            model_values({k_stage_one_texture.file_hash, k_stage_two_textures[0].file_hash,
                          k_stage_two_textures[1].file_hash}));
}
