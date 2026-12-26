#include "fo4/c_api_nif.h"
#include "fo4/material/material_file.hpp"

#include "material_file_builder.hpp"
#include "nif_build.hpp"
#include "temp_data_dir.hpp"

#include <gtest/gtest.h>
#include <nlohmann/json.hpp>

#include <cstddef>
#include <cstdint>
#include <string>

namespace {

using ReportFn = radicle_status (*)(const radicle_nif*, uint8_t**, size_t*);

nlohmann::json reply_of(const radicle_nif* nif, ReportFn fn) {
  uint8_t* out = nullptr;
  size_t size = 0;
  EXPECT_EQ(fn(nif, &out, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const std::string text(reinterpret_cast<const char*>(out), size);
  radicle_free_bytes(out);
  return nlohmann::json::parse(text, nullptr, false);
}

nlohmann::json geometry_of(const radicle_nif* nif, const radicle_assets* assets = nullptr) {
  uint8_t* out = nullptr;
  size_t size = 0;
  const auto status = assets ? radicle_nif_geometry_json_with_assets(nif, assets, &out, &size)
                             : radicle_nif_geometry_json(nif, &out, &size);
  EXPECT_EQ(status, RADICLE_STATUS_OK) << radicle_last_error();
  const std::string text(reinterpret_cast<const char*>(out), size);
  radicle_free_bytes(out);
  return nlohmann::json::parse(text, nullptr, false);
}

TEST(CapiNifReport, DescribeAndCollisionReportAnswerTheShapesTheEditorReads) {
  const auto bytes = nif_build::build_nif({"a"}, {nif_build::node_block("BSFadeNode", fo4::nif::Transform{}, {})}, {0});
  radicle_nif* nif = nullptr;
  ASSERT_EQ(radicle_nif_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &nif), RADICLE_STATUS_OK)
      << radicle_last_error();

  const auto tree = reply_of(nif, radicle_nif_describe_json);
  ASSERT_EQ(tree.at("blocks").size(), 1U);
  const auto& block = tree.at("blocks").at(0);
  EXPECT_EQ(block.at("group"), "Nodes");
  EXPECT_TRUE(block.at("fields").is_array());
  EXPECT_TRUE(block.contains("cat"));

  const auto report = reply_of(nif, radicle_nif_collision_report_json);
  EXPECT_TRUE(report.at("systems").empty());
  EXPECT_TRUE(report.at("findings").is_array());

  uint8_t* out = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_nif_describe_json(nullptr, &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_collision_report_json(nif, nullptr, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_nif_destroy(nif);
}

TEST(CapiNifReport, ControllerKeysReadFloatDataAndRefuseOtherBlocks) {
  nif_build::Writer w;
  w.u32(1);
  w.u32(1);
  w.f32(0.5f);
  w.f32(2.5f);
  const auto bytes = nif_build::build_nif({}, {{"NiFloatData", w.bytes()}}, {});
  radicle_nif* nif = nullptr;
  ASSERT_EQ(radicle_nif_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &nif), RADICLE_STATUS_OK)
      << radicle_last_error();

  uint8_t* out = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_nif_controller_keys_json(nif, 0, &out, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto reply = nlohmann::json::parse(std::string(reinterpret_cast<const char*>(out), size), nullptr, false);
  radicle_free_bytes(out);
  const auto& channel = reply.at("channels").at(0);
  EXPECT_EQ(channel.at("channel"), "data");
  EXPECT_EQ(channel.at("interpolation"), 1);
  EXPECT_EQ(channel.at("keys").at(0).at("value").at(0), 2.5f);

  EXPECT_NE(radicle_nif_controller_keys_json(nif, 7, &out, &size), RADICLE_STATUS_OK);
  radicle_nif_destroy(nif);
}

// Regression: a saved vehicle cannot be opened again through the ABI, or a bad request is accepted.
TEST(CApiNifReport, VehicleSavesAndOpensAgain) {
  uint8_t* out = nullptr;
  size_t size = 0;
  const nlohmann::json project{{"vehicle", {{"id", "Car"}, {"plugin", "Car.esl"}, {"type", "car"}}},
                               {"parts", {{{"name", "F"}, {"kind", "wheel"}, {"pivot", {0, 70, 20}}},
                                          {{"name", "R"}, {"kind", "wheel"}, {"pivot", {0, -70, 20}}}}}};
  const auto save = nlohmann::json{{"project", project}}.dump();
  ASSERT_EQ(radicle_vehicle_save_json(save.c_str(), &out, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto saved = nlohmann::json::parse(std::string(reinterpret_cast<const char*>(out), size));
  radicle_free_bytes(out);
  const auto open = nlohmann::json{{"catalog", saved.at("catalog")}, {"key", saved.at("key")}}.dump();
  ASSERT_EQ(radicle_vehicle_open_json(open.c_str(), &out, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto opened = nlohmann::json::parse(std::string(reinterpret_cast<const char*>(out), size));
  radicle_free_bytes(out);
  EXPECT_EQ(opened.at("project").at("vehicle").at("id"), "Car");
  EXPECT_EQ(radicle_vehicle_save_json("{}", &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out, nullptr);
}

// Detects effect meshes losing their blend settings (drawn as solid domes) and editor-marker shapes being drawn.
TEST(CapiNifReport, GeometryCarriesEffectBlendingAndLeavesOutEditorMarkers) {
  fo4::nif::Transform moved{};
  moved.t[0] = 0.1f;
  const auto shape = [&](std::int32_t name, const fo4::nif::Transform& xf) {
    return nif_build::shape_with_refs("BSTriShape", name, xf, nif_build::k_full, 16, -1, 3, 4,
                                      nif_build::triangle_vertices(), {0, 1, 2});
  };
  const auto bytes = nif_build::build_nif(
      {"Mist", "EditorMarker:0"},
      {nif_build::node_block("BSFadeNode", fo4::nif::Transform{}, {1, 2}), shape(0, moved), shape(1, {}),
       nif_build::effect_shader_block(-1, {"Effects/Mist_d.dds"}, 0xC0000030U), nif_build::alpha_block(0x00ED, 0)},
      {0});
  radicle_nif* nif = nullptr;
  ASSERT_EQ(radicle_nif_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &nif), RADICLE_STATUS_OK)
      << radicle_last_error();

  const auto geometry = geometry_of(nif);
  radicle_nif_destroy(nif);
  EXPECT_FALSE(geometry.contains("editorOnly"));
  ASSERT_EQ(geometry.at("shapes").size(), 1U);
  const auto& mist = geometry.at("shapes").at(0);
  EXPECT_EQ(mist.at("name"), "Mist");
  EXPECT_EQ(mist.at("effectShader"), true);
  EXPECT_EQ(mist.at("effect").at("alphaBlend"), true);
  EXPECT_EQ(mist.at("effect").at("alphaSrcBlend"), 6);
  EXPECT_EQ(mist.at("effect").at("alphaDstBlend"), 7);
  EXPECT_EQ(mist.at("effect").at("softEffect"), true);
  EXPECT_EQ(mist.at("effect").at("paletteColor"), true);
  EXPECT_EQ(mist.at("effect").at("paletteAlpha"), true);
  EXPECT_EQ(mist.at("textures").at(0).at("path"), "Effects/Mist_d.dds");
  EXPECT_EQ(mist.at("verts").at(0).get<double>(), 0.1);
}

// Detects a model made only of marker shapes reaching the viewport as an unreadable mesh instead of a marker.
TEST(CapiNifReport, GeometryOfAMarkerOnlyModelKeepsItsShapesApart) {
  const auto bytes =
      nif_build::build_nif({"EditorMarker"},
                           {nif_build::node_block("BSFadeNode", fo4::nif::Transform{}, {1}),
                            nif_build::shape_with_refs("BSTriShape", 0, fo4::nif::Transform{}, nif_build::k_full, 16,
                                                       -1, -1, -1, nif_build::triangle_vertices(), {0, 1, 2})},
                           {0});
  radicle_nif* nif = nullptr;
  ASSERT_EQ(radicle_nif_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &nif), RADICLE_STATUS_OK)
      << radicle_last_error();

  const auto geometry = geometry_of(nif);
  radicle_nif_destroy(nif);
  EXPECT_EQ(geometry.at("editorOnly"), true);
  EXPECT_TRUE(geometry.at("shapes").empty());
  EXPECT_EQ(geometry.at("markerShapes").size(), 1U);
}

// Detects a shape whose textures and draw state live only in its material file being drawn untextured.
TEST(CapiNifReport, GeometryTakesAMaterialOnlyShapesMapsFromTheMaterialFile) {
  auto material = fo4::material::read_material_file(fo4::test::material_bgsm({.version = 2}));
  for (const auto* slot : {"DiffuseTexture", "NormalTexture", "SmoothSpecTexture", "GreyscaleTexture", "EnvmapTexture",
                           "GlowTexture"}) {
    ASSERT_TRUE(fo4::material::set_text(material, slot, "")) << slot;
  }
  ASSERT_TRUE(fo4::material::set_text(material, "DiffuseTexture", "test\\floor_d.dds"));
  ASSERT_TRUE(fo4::material::set_text(material, "NormalTexture", "test\\floor_n.dds"));
  ASSERT_TRUE(fo4::material::set_field<bool>(material, "TwoSided", false));
  ASSERT_TRUE(fo4::material::set_field<std::uint32_t>(material, "TileFlags", 2U));
  fo4::test::TempDataDir dir;
  dir.write("materials/test/floor.bgsm", fo4::material::write_material_file(material), 0);

  nif_build::LightingFields lighting;
  lighting.name = 0;
  const auto bytes = nif_build::build_nif(
      {"Materials\\test\\floor.bgsm", "Floor"},
      {nif_build::node_block("BSFadeNode", fo4::nif::Transform{}, {1}),
       nif_build::shape_with_refs("BSTriShape", 1, fo4::nif::Transform{}, nif_build::k_full, 16, -1, 2, -1,
                                  nif_build::triangle_vertices(), {0, 1, 2}),
       nif_build::full_lighting_shader_block(lighting)},
      {0});
  radicle_nif* nif = nullptr;
  ASSERT_EQ(radicle_nif_read(reinterpret_cast<const uint8_t*>(bytes.data()), bytes.size(), &nif), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto root = dir.path().string();
  const char* roots[] = {root.c_str()};
  radicle_assets* assets = nullptr;
  ASSERT_EQ(radicle_assets_open_roots(roots, 1, nullptr, 0, &assets), RADICLE_STATUS_OK) << radicle_last_error();

  const auto geometry = geometry_of(nif, assets);
  const auto without_assets = geometry_of(nif);
  radicle_assets_destroy(assets);
  radicle_nif_destroy(nif);

  EXPECT_EQ(geometry.at("fileVersion"), 0x14020007U);
  EXPECT_EQ(geometry.at("userVersion"), 12U);
  ASSERT_EQ(geometry.at("shapes").size(), 1U);
  const auto& floor = geometry.at("shapes").at(0);
  EXPECT_EQ(floor.at("shader"), "Materials\\test\\floor.bgsm");
  const auto& drawn = floor.at("material");
  EXPECT_EQ(drawn.at("diffuse"), "textures/test/floor_d.dds");
  EXPECT_EQ(drawn.at("normal"), "textures/test/floor_n.dds");
  EXPECT_EQ(drawn.at("twoSided"), false);
  EXPECT_EQ(drawn.at("alphaTest"), true);
  EXPECT_EQ(drawn.at("alphaTestRef"), 128);
  EXPECT_EQ(drawn.at("tileU"), true);
  EXPECT_EQ(drawn.at("tileV"), false);
  EXPECT_EQ(drawn.at("format"), "BGSM");
  EXPECT_FALSE(without_assets.at("shapes").at(0).contains("material"));
}

}  // namespace
