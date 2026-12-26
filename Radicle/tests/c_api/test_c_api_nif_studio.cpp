#include "c_api_test_common.hpp"
#include "fo4/c_api_nif.h"
#include "fo4/c_api_nif_mesh.h"
#include "fo4/io/binary_file.hpp"
#include "fo4/io/file_io.hpp"
#include "fo4/io/file_lock.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/nif_write.hpp"
#include "nif_build.hpp"
#include "nif_fixture.hpp"
#include "nif_studio_fixtures.hpp"
#include "temp_dir.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <future>
#include <cmath>
#include <string>
#include <vector>

namespace test_c_api_nif_studio {

using namespace nif_studio_fixture;

namespace {

using nlohmann::json;
using Points = std::vector<std::array<float, 3>>;
namespace fs = std::filesystem;

std::vector<std::byte> two_shape_file() {
  nif_fixture::Writer writer;
  for (const auto& point : k_body_points) {
    for (const float value : point) writer.f32(value);
    writer.f32(0.0f);
  }
  const std::vector<nif_fixture::Block> blocks{
      nif_fixture::node_block("NiNode", 0, fo4::nif::Transform{}, {1, 2}),
      nif_fixture::shape_block("BSTriShape", 1, fo4::nif::Transform{}, nif_fixture::k_full, 16, -1, -1, -1,
                               writer.bytes(), {0, 1, 2}),
      nif_fixture::shape_block("BSTriShape", 2, fo4::nif::Transform{}, nif_fixture::k_full, 16, -1, -1, -1,
                               writer.bytes(), {0, 1, 2})};
  return nif_fixture::build_nif({"root", "Zed", "Alpha"}, blocks, {0});
}

std::vector<std::byte> colour_file() {
  nif_fixture::Writer writer;
  const float positions[3][3] = {{0.0f, 0.0f, 0.0f}, {1.0f, 0.0f, 0.0f}, {0.0f, 4.0f, 2.0f}};
  for (const auto& point : positions) {
    for (const float value : point) writer.f32(value);
    writer.f32(0.0f);
    writer.u16(0x3800);
    writer.u16(0x3400);
    for (int i = 0; i < 4; ++i) writer.u8(10);
  }
  const std::vector<nif_fixture::Block> blocks{
      nif_fixture::node_block("NiNode", -1, fo4::nif::Transform{}, {}),
      nif_fixture::shape_block("BSTriShape", -1, fo4::nif::Transform{}, nif_fixture::k_full | nif_fixture::k_has_uv | nif_fixture::k_has_colour,
                               24, -1, -1, -1, writer.bytes(), {0, 1, 2})};
  return nif_fixture::build_nif({}, blocks, {0});
}

}  // namespace

TEST(CApiNifStudio, SliderListNamesTheShapesAndEverySliderWithItsRange) {
  const Studio studio;
  const Handle handle(shape_file("Body", k_body_points));
  std::uint8_t* report = nullptr;
  std::size_t size = 0;
  const auto request = "{" + studio.files() + "}";
  ASSERT_EQ(radicle_nif_slider_list_json(handle.nif, request.c_str(), &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto out = parse_report(report, size);
  ASSERT_EQ(out.at("shapes").size(), 1U);
  EXPECT_EQ(out.at("shapes")[0].at("name"), "Body");
  EXPECT_EQ(out.at("set"), "Body");
  ASSERT_EQ(out.at("sliders").size(), 2U);
  EXPECT_EQ(out.at("sliders")[0].at("name"), "Lift");
  EXPECT_EQ(out.at("sliders")[0].at("big"), 100.0);
  EXPECT_TRUE(out.at("sliders")[0].at("usable").get<bool>());
}

TEST(CApiNifStudio, SliderListWithoutFilesStillListsTheShapes) {
  const Handle handle(shape_file("Body", k_body_points));
  std::uint8_t* report = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_nif_slider_list_json(handle.nif, nullptr, &report, &size), RADICLE_STATUS_OK);
  const auto out = parse_report(report, size);
  EXPECT_EQ(out.at("shapes").size(), 1U);
  EXPECT_TRUE(out.at("sliders").empty());
}

TEST(CApiNifStudio, SliderApplyMovesTheVerticesAndLeavesTheHandleUntouched) {
  const Studio studio;
  const auto input = shape_file("Body", k_body_points);
  const Handle handle(input);
  const auto request = "{" + studio.files() + ",\"sliders\":[{\"name\":\"Lift\",\"weight\":0.5},{\"name\":\"Widen\",\"weight\":1}]}";
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  std::uint8_t* report = nullptr;
  std::size_t report_size = 0;
  ASSERT_EQ(radicle_nif_slider_apply_json(handle.nif, request.c_str(), &bytes, &size, &report, &report_size), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto verts = verts_of(take_bytes(bytes, size));
  ASSERT_EQ(verts.size(), 9U);
  EXPECT_NEAR(verts[0], -11.0f, 1e-4f);
  EXPECT_NEAR(verts[2], 0.5f, 1e-4f);
  EXPECT_NEAR(verts[3], 11.0f, 1e-4f);
  const auto out = parse_report(report, report_size);
  EXPECT_EQ(out.at("moved"), 3);
  EXPECT_EQ(verts_of(input), (std::vector<float>{-10, -10, 0, 10, -10, 0, 0, 10, 0}));
}

TEST(CApiNifStudio, SliderApplyRefusesAnUnknownSliderAndMissingFiles) {
  const Studio studio;
  const Handle handle(shape_file("Body", k_body_points));
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  std::uint8_t* report = nullptr;
  std::size_t report_size = 0;
  const auto unknown = "{" + studio.files() + ",\"sliders\":[{\"name\":\"Nope\",\"weight\":1}]}";
  EXPECT_NE(radicle_nif_slider_apply_json(handle.nif, unknown.c_str(), &bytes, &size, &report, &report_size), RADICLE_STATUS_OK);
  EXPECT_EQ(bytes, nullptr);
  const auto missing = "{\"osp\":" + quoted(studio.dir.path / "gone.osp") + "}";
  EXPECT_EQ(radicle_nif_slider_apply_json(handle.nif, missing.c_str(), &bytes, &size, &report, &report_size), RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(radicle_nif_slider_apply_json(handle.nif, "[1]", &bytes, &size, &report, &report_size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_slider_apply_json(nullptr, "{}", &bytes, &size, &report, &report_size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifStudio, ConformPushesTheOutfitOutToTheBody) {
  const Studio studio;
  const auto body = shape_file("Body", k_body_points);
  const auto outfit = shape_file("Outfit", {{-1.0f, -1.0f, -1.0f}, {1.0f, -1.0f, 2.0f}, {0.0f, 1.0f, 0.25f}});
  const auto request = "{\"body_block\":1,\"mode\":\"push_out\",\"offset\":0.1," + std::string("\"body_osp\":") + quoted(studio.osp) +
                       ",\"body_osd\":" + quoted(studio.osd) + ",\"body_sliders\":[{\"name\":\"Lift\",\"weight\":0.5}]}";
  radicle_nif_report_output made{};
  ASSERT_EQ(radicle_nif_slider_conform_json(fo4::capi_test::as_u8(body), body.size(), fo4::capi_test::as_u8(outfit), outfit.size(),
                                            request.c_str(), &made),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto verts = verts_of(take_bytes(made.bytes, made.size));
  ASSERT_EQ(verts.size(), 9U);
  EXPECT_NEAR(verts[2], 0.6f, 1e-4f);
  EXPECT_NEAR(verts[5], 2.0f, 1e-6f);
  const auto out = parse_report(made.report, made.report_size);
  EXPECT_EQ(out.at("shapes")[0].at("name"), "Outfit");
  EXPECT_EQ(out.at("shapes")[0].at("moved"), 2);
}

TEST(CApiNifStudio, ConformRefusesABodyBlockThatIsNotAShape) {
  const auto body = shape_file("Body", k_body_points);
  radicle_nif_report_output made{};
  EXPECT_EQ(radicle_nif_slider_conform_json(fo4::capi_test::as_u8(body), body.size(), fo4::capi_test::as_u8(body), body.size(),
                                            "{\"body_block\":0}", &made),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_slider_conform_json(nullptr, 0, fo4::capi_test::as_u8(body), body.size(), "{}", &made),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_slider_conform_json(fo4::capi_test::as_u8(body), body.size(), fo4::capi_test::as_u8(body), body.size(),
                                            "{\"body_block\":1,\"mode\":\"melt\"}", &made),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(made.bytes, nullptr);
  EXPECT_EQ(made.report, nullptr);
}

TEST(CApiNifStudio, PresetsSaveListAndResolveIntoWeights) {
  const Studio studio;
  const auto preset_path = studio.dir.path / "presets" / "Body.xml";
  const Handle handle(shape_file("Body", k_body_points));
  std::uint8_t* report = nullptr;
  std::size_t size = 0;
  const auto save = "{\"preset_path\":" + quoted(preset_path) +
                    ",\"preset\":\"Mine\",\"set\":\"Body\",\"size\":\"big\",\"groups\":[\"CBBE\"],"
                    "\"sliders\":[{\"name\":\"Lift\",\"weight\":0.5},{\"name\":\"Widen\",\"weight\":1}]}";
  ASSERT_EQ(radicle_slider_preset_save_json(save.c_str(), &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(parse_report(report, size).at("presets"), 1);

  EXPECT_EQ(radicle_slider_preset_save_json(save.c_str(), &report, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  const auto overwrite = save.substr(0, save.size() - 1) + ",\"overwrite\":true}";
  ASSERT_EQ(radicle_slider_preset_save_json(overwrite.c_str(), &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(parse_report(report, size).at("presets"), 1);

  const auto list = "{\"preset_path\":" + quoted(preset_path) + "}";
  ASSERT_EQ(radicle_slider_presets_list_json(list.c_str(), &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto listed = parse_report(report, size);
  ASSERT_EQ(listed.at("presets").size(), 1U);
  EXPECT_EQ(listed.at("presets")[0].at("name"), "Mine");
  EXPECT_EQ(listed.at("presets")[0].at("groups"), json::array({"CBBE"}));
  EXPECT_EQ(listed.at("presets")[0].at("sliders").size(), 2U);

  const auto weights = "{\"preset_path\":" + quoted(preset_path) + ",\"size\":\"big\"," + studio.files() + "}";
  ASSERT_EQ(radicle_nif_slider_preset_weights_json(handle.nif, weights.c_str(), &report, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto resolved = parse_report(report, size);
  EXPECT_EQ(resolved.at("preset"), "Mine");
  ASSERT_EQ(resolved.at("weights").size(), 2U);
  EXPECT_EQ(resolved.at("weights")[0].at("name"), "Lift");
  EXPECT_NEAR(resolved.at("weights")[0].at("weight").get<float>(), 0.5f, 1e-5f);

  const auto missing = "{\"preset_path\":" + quoted(studio.dir.path / "none.xml") + "}";
  EXPECT_EQ(radicle_slider_presets_list_json(missing.c_str(), &report, &size), RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(radicle_slider_preset_save_json("{}", &report, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_slider_presets_list_json("{}", nullptr, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifStudio, PresetSaveReportsANonAnsiPathAsUtf8) {
  const fo4::test::TempDir dir("radicle_preset_utf8");
  const auto preset_path = dir.path / fs::path(u8"\u4F53.xml");
  const auto save = "{\"preset_path\":" + json(fo4::io::generic_utf8(preset_path)).dump() +
                    ",\"preset\":\"Mine\",\"set\":\"Body\",\"sliders\":[]}";
  std::uint8_t* report = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_slider_preset_save_json(save.c_str(), &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto saved = parse_report(report, size).at("saved").get<std::string>();
  EXPECT_EQ(fo4::io::from_utf8(saved).filename(), preset_path.filename());
  EXPECT_TRUE(fs::exists(preset_path));
}

TEST(CApiNifStudio, PresetSaveWaitsForAnotherWriterOfTheSameFile) {
  const fo4::test::TempDir dir("radicle_preset_lock");
  const auto preset_path = dir.path / "Body.xml";
  const auto save = "{\"preset_path\":" + quoted(preset_path) + ",\"preset\":\"Mine\",\"set\":\"Body\",\"sliders\":[]}";
  std::future<radicle_status> pending;
  {
    const fo4::io::FileLock other_writer(preset_path);
    pending = std::async(std::launch::async, [&save] {
      std::uint8_t* report = nullptr;
      std::size_t size = 0;
      const auto status = radicle_slider_preset_save_json(save.c_str(), &report, &size);
      radicle_free_bytes(report);
      return status;
    });
    EXPECT_EQ(pending.wait_for(std::chrono::milliseconds(200)), std::future_status::timeout);
    EXPECT_FALSE(fs::exists(preset_path));
  }
  EXPECT_EQ(pending.get(), RADICLE_STATUS_OK);
  EXPECT_TRUE(fs::exists(preset_path));
}

TEST(CApiNifStudio, CategoriesMergeAFolderOfFiles) {
  fo4::test::TempDir dir("radicle_categories");
  write_text_file(dir.path / "a.xml",
                  "<SliderCategories><Category name=\"Breasts\"><Slider name=\"Lift\" displayname=\"Breasts Lift\"/></Category></SliderCategories>");
  write_text_file(dir.path / "b.xml",
                  "<SliderCategories><Category name=\"Breasts\"><Slider name=\"Widen\"/></Category></SliderCategories>");
  write_text_file(dir.path / "bad.xml", "<Nope/>");
  std::uint8_t* report = nullptr;
  std::size_t size = 0;
  const auto request = "{\"path\":" + quoted(dir.path) + "}";
  ASSERT_EQ(radicle_slider_categories_json(request.c_str(), &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto out = parse_report(report, size);
  ASSERT_EQ(out.at("categories").size(), 1U);
  EXPECT_EQ(out.at("categories")[0].at("sliders").size(), 2U);
  EXPECT_EQ(out.at("files").size(), 2U);
  EXPECT_EQ(out.at("failed").size(), 1U);
  const auto single = "{\"path\":" + quoted(dir.path / "bad.xml") + "}";
  EXPECT_NE(radicle_slider_categories_json(single.c_str(), &report, &size), RADICLE_STATUS_OK);
  EXPECT_EQ(radicle_slider_categories_json("{}", &report, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifStudio, BatchBuildWritesTheOutputAndRefusesToOverwriteOrReplaceTheSource) {
  const Studio studio;
  const auto shape_data = studio.dir.path / "ShapeData";
  fs::create_directories(shape_data / "Body");
  fo4::capi_test::write_bytes_file(shape_data / "Body.nif", shape_file("Body", k_body_points));
  fo4::capi_test::write_bytes_file(shape_data / "Body.osd", osd_bytes());
  const auto data_dir = studio.dir.path / "Data";
  const auto preset_path = studio.dir.path / "Presets.xml";
  write_text_file(preset_path,
                  "<SliderPresets><Preset name=\"Up\" set=\"Body\"><SetSlider name=\"Lift\" size=\"big\" value=\"50\"/></Preset></SliderPresets>");
  const auto request = "{\"osp_paths\":[" + quoted(studio.osp) + "],\"shape_data_dir\":" + quoted(shape_data) +
                       ",\"data_dir\":" + quoted(data_dir) + ",\"preset_path\":" + quoted(preset_path) + ",\"preset\":\"Up\"";
  std::uint8_t* report = nullptr;
  std::size_t size = 0;

  const auto dry = request + ",\"dry_run\":true}";
  ASSERT_EQ(radicle_slider_batch_build_json(dry.c_str(), &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  auto out = parse_report(report, size);
  EXPECT_EQ(out.at("built"), 1) << out.dump();
  EXPECT_FALSE(fs::exists(data_dir));

  const auto real = request + "}";
  ASSERT_EQ(radicle_slider_batch_build_json(real.c_str(), &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  out = parse_report(report, size);
  ASSERT_EQ(out.at("built"), 1) << out.dump();
  const auto built = data_dir / "meshes" / "body" / "built.nif";
  ASSERT_TRUE(fs::exists(built));
  const auto verts = verts_of(fo4::io::read_binary_file(built));
  EXPECT_NEAR(verts[2], 0.5f, 1e-4f);

  ASSERT_EQ(radicle_slider_batch_build_json(real.c_str(), &report, &size), RADICLE_STATUS_OK);
  out = parse_report(report, size);
  EXPECT_EQ(out.at("failed"), 1);
  EXPECT_NE(out.at("sets")[0].at("error").get<std::string>().find("without overwrite"), std::string::npos);

  const auto previous = fo4::io::read_binary_file(built);
  const auto replace = request + ",\"overwrite\":true}";
  ASSERT_EQ(radicle_slider_batch_build_json(replace.c_str(), &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  out = parse_report(report, size);
  ASSERT_EQ(out.at("built"), 1) << out.dump();
  EXPECT_EQ(fo4::io::read_binary_file(fs::path(built) += ".bak"), previous);

  EXPECT_EQ(radicle_slider_batch_build_json("{\"osp_paths\":[]}", &report, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_slider_batch_build_json("{\"osp_paths\":[\"x.osp\"],\"shape_data_dir\":\"d\"}", &report, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifStudio, BatchBuildNamesANonAnsiOutputInItsOverwriteRefusal) {
  const Studio studio;
  const auto shape_data = studio.dir.path / "ShapeData";
  fs::create_directories(shape_data / "Body");
  fo4::capi_test::write_bytes_file(shape_data / "Body.nif", shape_file("Body", k_body_points));
  fo4::capi_test::write_bytes_file(shape_data / "Body.osd", osd_bytes());
  const auto data_dir = studio.dir.path / fs::path(u8"\u4F53");
  const auto preset_path = studio.dir.path / "Presets.xml";
  write_text_file(preset_path,
                  "<SliderPresets><Preset name=\"Up\" set=\"Body\"><SetSlider name=\"Lift\" size=\"big\" value=\"50\"/></Preset></SliderPresets>");
  const auto request = "{\"osp_paths\":[" + quoted(studio.osp) + "],\"shape_data_dir\":" + quoted(shape_data) + ",\"data_dir\":" +
                       json(fo4::io::generic_utf8(data_dir)).dump() + ",\"preset_path\":" + quoted(preset_path) + ",\"preset\":\"Up\"}";
  std::uint8_t* report = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_slider_batch_build_json(request.c_str(), &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  ASSERT_EQ(parse_report(report, size).at("built"), 1);
  ASSERT_EQ(radicle_slider_batch_build_json(request.c_str(), &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto error = parse_report(report, size).at("sets")[0].at("error").get<std::string>();
  EXPECT_NE(error.find("without overwrite"), std::string::npos) << error;
  EXPECT_NE(error.find(fo4::io::utf8(data_dir.filename())), std::string::npos) << error;
}

TEST(CApiNifStudio, BatchBuildRefusesAnOutputThatReplacesAnotherSetsSource) {
  const Studio studio;
  const auto shape_data = studio.dir.path / "ShapeData";
  fs::create_directories(shape_data);
  fo4::capi_test::write_bytes_file(shape_data / "Body.nif", shape_file("Body", k_body_points));
  fo4::capi_test::write_bytes_file(shape_data / "Second.nif", shape_file("Second", k_body_points));
  const auto before = fo4::io::read_binary_file(shape_data / "Second.nif");
  const auto pair = studio.dir.path / "Pair.osp";
  write_text_file(pair,
                  "<?xml version=\"1.0\" encoding=\"UTF-8\"?><SliderSetInfo version=\"1\">"
                  "<SliderSet name=\"Front\"><SourceFile>Body.nif</SourceFile><OutputFile>Second</OutputFile></SliderSet>"
                  "<SliderSet name=\"Back\"><SourceFile>Second.nif</SourceFile><OutputFile>Third</OutputFile></SliderSet>"
                  "</SliderSetInfo>");
  const auto request = "{\"osp_paths\":[" + quoted(pair) + "],\"shape_data_dir\":" + quoted(shape_data) +
                       ",\"data_dir\":" + quoted(shape_data) + ",\"overwrite\":true}";
  std::uint8_t* report = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_slider_batch_build_json(request.c_str(), &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto out = parse_report(report, size);
  EXPECT_NE(out.at("sets")[0].at("error").get<std::string>().find("Refusing to save over the source NIF"), std::string::npos) << out.dump();
  EXPECT_EQ(fo4::io::read_binary_file(shape_data / "Second.nif"), before);
}

TEST(CApiNifStudio, BatchBuildProtectsTheSourceOfAnUnselectedSet) {
  const Studio studio;
  const auto shape_data = studio.dir.path / "ShapeData";
  fs::create_directories(shape_data);
  fo4::capi_test::write_bytes_file(shape_data / "Body.nif", shape_file("Body", k_body_points));
  fo4::capi_test::write_bytes_file(shape_data / "Second.nif", shape_file("Second", k_body_points));
  const auto before = fo4::io::read_binary_file(shape_data / "Second.nif");
  const auto pair = studio.dir.path / "Pair.osp";
  write_text_file(pair,
                  "<?xml version=\"1.0\" encoding=\"UTF-8\"?><SliderSetInfo version=\"1\">"
                  "<SliderSet name=\"Front\"><SourceFile>Body.nif</SourceFile><OutputFile>Second</OutputFile></SliderSet>"
                  "<SliderSet name=\"Back\"><SourceFile>Second.nif</SourceFile><OutputFile>Third</OutputFile></SliderSet>"
                  "</SliderSetInfo>");
  const auto request = "{\"osp_paths\":[" + quoted(pair) + "],\"sets\":[\"Front\"],\"shape_data_dir\":" + quoted(shape_data) +
                       ",\"data_dir\":" + quoted(shape_data) + ",\"overwrite\":true}";
  std::uint8_t* report = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_slider_batch_build_json(request.c_str(), &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto out = parse_report(report, size);
  EXPECT_NE(out.at("sets")[0].at("error").get<std::string>().find("Refusing to save over the source NIF"), std::string::npos) << out.dump();
  EXPECT_EQ(fo4::io::read_binary_file(shape_data / "Second.nif"), before);
}

TEST(CApiNifStudio, BatchBuildRefusesTwoSetsWritingTheSameOutput) {
  const Studio studio;
  const auto shape_data = studio.dir.path / "ShapeData";
  fs::create_directories(shape_data);
  fo4::capi_test::write_bytes_file(shape_data / "Body.nif", shape_file("Body", k_body_points));
  fo4::capi_test::write_bytes_file(shape_data / "Second.nif", shape_file("Second", k_body_points));
  const auto pair = studio.dir.path / "Pair.osp";
  write_text_file(pair,
                  "<?xml version=\"1.0\" encoding=\"UTF-8\"?><SliderSetInfo version=\"1\">"
                  "<SliderSet name=\"Front\"><SourceFile>Body.nif</SourceFile><OutputFile>Out</OutputFile></SliderSet>"
                  "<SliderSet name=\"Back\"><SourceFile>Second.nif</SourceFile><OutputFile>Out</OutputFile></SliderSet>"
                  "</SliderSetInfo>");
  const auto data_dir = studio.dir.path / "Data";
  const auto request = "{\"osp_paths\":[" + quoted(pair) + "],\"shape_data_dir\":" + quoted(shape_data) +
                       ",\"data_dir\":" + quoted(data_dir) + ",\"overwrite\":true}";
  std::uint8_t* report = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_slider_batch_build_json(request.c_str(), &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto out = parse_report(report, size);
  EXPECT_EQ(out.at("built"), 1) << out.dump();
  EXPECT_NE(out.at("sets")[1].at("error").get<std::string>().find("an earlier set in this batch writes it"), std::string::npos) << out.dump();
}

TEST(CApiNifStudio, GltfExportThenImportKeepsTheShape) {
  const Handle handle(shape_file("Body", k_body_points));
  radicle_nif_gltf_output made{};
  ASSERT_EQ(radicle_nif_gltf_export(handle.nif, nullptr, "{\"materials\":false,\"textures\":\"uri\"}", &made), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto out = parse_report(made.report, made.report_size);
  EXPECT_TRUE(out.at("ok").get<bool>());
  EXPECT_EQ(out.at("glb_size"), made.glb_size);
  radicle_free_bytes(made.files);
  ASSERT_GT(made.glb_size, 12U);
  EXPECT_EQ(std::memcmp(made.glb, "glTF", 4), 0);

  std::uint8_t* imported = nullptr;
  std::size_t imported_size = 0;
  ASSERT_EQ(radicle_nif_gltf_import(made.glb, made.glb_size, nullptr, 0, "{\"collision\":\"none\"}", &imported, &imported_size), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto bytes = take_bytes(imported, imported_size);
  radicle_free_bytes(made.glb);
  const auto shapes = fo4::nif::read_shapes(fo4::nif::read_nif(bytes));
  ASSERT_EQ(shapes.size(), 1U);
  EXPECT_EQ(shapes[0].verts.size(), 9U);
}

TEST(CApiNifStudio, GltfRefusesBadOptionsAndAnEscapingBufferPath) {
  const Handle handle(shape_file("Body", k_body_points));
  radicle_nif_gltf_output made{};
  EXPECT_EQ(radicle_nif_gltf_export(handle.nif, nullptr, "{\"textures\":\"zip\"}", &made), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_gltf_export(nullptr, nullptr, "{}", &made), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(made.glb, nullptr);

  const std::string gltf = R"({"asset":{"version":"2.0"},"buffers":[{"uri":"../outside.bin","byteLength":4}]})";
  std::uint8_t* imported = nullptr;
  std::size_t imported_size = 0;
  fo4::test::TempDir dir("radicle_gltf");
  const auto options = "{\"base_dir\":" + quoted(dir.path) + "}";
  EXPECT_NE(radicle_nif_gltf_import(reinterpret_cast<const std::uint8_t*>(gltf.data()), gltf.size(), nullptr, 0, options.c_str(), &imported,
                                    &imported_size),
            RADICLE_STATUS_OK);
  EXPECT_EQ(imported, nullptr);
  EXPECT_EQ(radicle_nif_gltf_import(nullptr, 0, nullptr, 0, "{}", &imported, &imported_size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_gltf_import(reinterpret_cast<const std::uint8_t*>(gltf.data()), gltf.size(), nullptr, 0, "{\"collision\":\"hull\"}",
                                    &imported, &imported_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifStudio, GltfRefusesABufferThatReachesOutsideTheFolderThroughALink) {
  fo4::test::TempDir dir("radicle_gltf_link");
  const auto base = dir.path / "base";
  const auto outside = dir.path / "outside";
  fs::create_directories(base);
  fs::create_directories(outside);
  fo4::capi_test::write_bytes_file(outside / "secret.bin", std::vector<std::byte>(4, std::byte{7}));
  std::error_code ec;
  fs::create_directory_symlink(outside, base / "link", ec);
#ifdef _WIN32
  if (ec && std::system(("mklink /J \"" + (base / "link").string() + "\" \"" + outside.string() + "\" >nul").c_str()) == 0) ec.clear();
#endif
  if (ec) GTEST_SKIP() << "cannot create a directory symlink here: " << ec.message();
  const std::string gltf = R"({"asset":{"version":"2.0"},"buffers":[{"uri":"link/secret.bin","byteLength":4}]})";
  std::uint8_t* imported = nullptr;
  std::size_t imported_size = 0;
  const auto options = "{\"base_dir\":" + quoted(base) + "}";
  EXPECT_NE(radicle_nif_gltf_import(reinterpret_cast<const std::uint8_t*>(gltf.data()), gltf.size(), nullptr, 0, options.c_str(), &imported,
                                    &imported_size),
            RADICLE_STATUS_OK);
  EXPECT_NE(std::string(radicle_last_error()).find("leaves the glTF folder"), std::string::npos);
}

TEST(CApiNifStudio, GltfReportsAnOversizedExternalBufferAsBadInput) {
  const fo4::test::TempDir dir("radicle_gltf_size");
  fo4::capi_test::write_bytes_file(dir.path / "big.bin", std::vector<std::byte>(1, std::byte{1}));
  fs::resize_file(dir.path / "big.bin", 512ull * 1024 * 1024 + 1);
  const std::string gltf = R"({"asset":{"version":"2.0"},"buffers":[{"uri":"big.bin","byteLength":4}]})";
  std::uint8_t* imported = nullptr;
  std::size_t imported_size = 0;
  const auto options = "{\"base_dir\":" + quoted(dir.path) + "}";
  EXPECT_EQ(radicle_nif_gltf_import(reinterpret_cast<const std::uint8_t*>(gltf.data()), gltf.size(), nullptr, 0, options.c_str(), &imported,
                                    &imported_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("size limit"), std::string::npos);
}

#ifdef _WIN32
TEST(CApiNifStudio, ConfinedReadAcceptsAFileBelowANetworkShareRoot) {
  const fo4::test::TempDir dir("radicle_unc");
  fo4::capi_test::write_bytes_file(dir.path / "a.bin", std::vector<std::byte>(3, std::byte{9}));
  const auto local = fs::canonical(dir.path);
  const auto drive = local.root_name().wstring();
  const fs::path share = fs::path(L"\\\\localhost\\" + drive.substr(0, 1) + L"$\\") / local.relative_path();
  std::error_code ec;
  if (!fs::exists(share / "a.bin", ec)) GTEST_SKIP() << "no administrative share for this drive";
  const auto read = fo4::io::read_file_bytes_within(share, share / "a.bin");
  ASSERT_TRUE(read.has_value());
  EXPECT_EQ(read->size(), 3U);
}
#endif

TEST(CApiNifStudio, GltfRefusesMoreExternalBufferReferencesThanTheLimit) {
  fo4::test::TempDir dir("radicle_gltf_count");
  fo4::capi_test::write_bytes_file(dir.path / "a.bin", std::vector<std::byte>(1, std::byte{1}));
  std::string buffers = "{\"uri\":\"a.bin\",\"byteLength\":1}";
  for (int i = 0; i < 4096; ++i) buffers += ",{\"uri\":\"a.bin\",\"byteLength\":1}";
  const std::string gltf = R"({"asset":{"version":"2.0"},"buffers":[)" + buffers + "]}";
  std::uint8_t* imported = nullptr;
  std::size_t imported_size = 0;
  const auto options = "{\"base_dir\":" + quoted(dir.path) + "}";
  EXPECT_NE(radicle_nif_gltf_import(reinterpret_cast<const std::uint8_t*>(gltf.data()), gltf.size(), nullptr, 0, options.c_str(), &imported,
                                    &imported_size),
            RADICLE_STATUS_OK);
  EXPECT_NE(std::string(radicle_last_error()).find("more external buffers than the limit"), std::string::npos);
}

TEST(CApiNifStudio, ShapeOpReportsWhatItChangedAndModelOpsShareTheEntryPoint) {
  const Handle handle(shape_file("Body", k_body_points));
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  std::uint8_t* report = nullptr;
  std::size_t report_size = 0;
  ASSERT_EQ(radicle_nif_shape_op_json(handle.nif, "{\"op\":\"flip_winding\",\"blocks\":[1]}", &bytes, &size, &report, &report_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  auto out = parse_report(report, report_size);
  EXPECT_EQ(out.at("changed"), json::array({1}));
  EXPECT_EQ(fo4::nif::read_shape(fo4::nif::read_nif(take_bytes(bytes, size)), 1).tris, (std::vector<std::uint16_t>{0, 2, 1}));

  const Handle normal_handle(shape_file("Body", k_body_points, true));
  ASSERT_EQ(radicle_nif_shape_op_json(normal_handle.nif, "{\"op\":\"extrude_faces\",\"block\":1,\"tris\":[0],\"distance\":1}", &bytes, &size,
                                      &report, &report_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  out = parse_report(report, report_size);
  EXPECT_EQ(out.at("op"), "extrude_faces");
  EXPECT_GT(out.at("vertices_after").get<int>(), out.at("vertices_before").get<int>());
  radicle_free_bytes(bytes);

  EXPECT_EQ(radicle_nif_shape_op_json(handle.nif, "{\"op\":\"melt\"}", &bytes, &size, &report, &report_size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_shape_op_json(handle.nif, "{\"op\":\"limit_influences\",\"max_influences\":9}", &bytes, &size, &report, &report_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_shape_op_json(nullptr, "{}", &bytes, &size, &report, &report_size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifStudio, BlockOpRemovesAShapeAndRefusesUnknownOps) {
  const Handle handle(shape_file("Body", k_body_points));
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  std::uint8_t* report = nullptr;
  std::size_t report_size = 0;
  ASSERT_EQ(radicle_nif_block_op_json(handle.nif, "{\"op\":\"remove_block\",\"block\":1}", &bytes, &size, &report, &report_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto out = parse_report(report, report_size);
  EXPECT_TRUE(out.at("removed").empty());
  EXPECT_TRUE(out.at("kept").empty());
  EXPECT_TRUE(fo4::nif::read_shapes(fo4::nif::read_nif(take_bytes(bytes, size))).empty());

  ASSERT_EQ(radicle_nif_block_op_json(handle.nif, "{\"op\":\"duplicate_block\",\"block\":1}", &bytes, &size, &report, &report_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  radicle_free_bytes(bytes);
  radicle_free_bytes(report);
  EXPECT_NE(radicle_nif_block_op_json(handle.nif, "{\"op\":\"sort_children_by_name\",\"block\":0}", &bytes, &size, &report, &report_size),
            RADICLE_STATUS_OK);
  const Handle pair(two_shape_file());
  ASSERT_EQ(radicle_nif_block_op_json(pair.nif, "{\"op\":\"sort_children_by_name\",\"block\":0}", &bytes, &size, &report, &report_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  radicle_free_bytes(bytes);
  radicle_free_bytes(report);

  EXPECT_EQ(radicle_nif_block_op_json(handle.nif, "{\"op\":\"melt\"}", &bytes, &size, &report, &report_size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_block_op_json(handle.nif, "{\"op\":\"remove_block\"}", &bytes, &size, &report, &report_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_block_op_json(handle.nif, "{\"op\":\"attach_alpha\",\"block\":1,\"flags\":70000}", &bytes, &size, &report, &report_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifStudio, SegmentSsfRefusesAShapeWithoutSegments) {
  const Handle handle(shape_file("Body", k_body_points));
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  std::uint8_t* report = nullptr;
  std::size_t report_size = 0;
  EXPECT_EQ(radicle_nif_block_op_json(handle.nif, "{\"op\":\"segment_ssf\",\"block\":1}", &bytes, &size, &report, &report_size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("block 1 is not a BSSubIndexTriShape"), std::string::npos) << radicle_last_error();
  EXPECT_EQ(bytes, nullptr);
}

TEST(CApiNifStudio, SegmentSsfReturnsTheSidecarTextOfASegmentedShape) {
  const fo4::nif::Segment segment{0, 12, 0, {{0, 12, 0, 0}}};
  const std::vector<fo4::nif::SegmentUserData> users{{0, 0xFFFFFFFFU, {}},
                                                     {1, fo4::nif::bone_id_hash("RArm_UpperArm"), {0.5f}}};
  const auto table = nif_build::segment_table_bytes(12, 2, {segment}, nif_build::shared_segment_bytes({0}, users, "Body.ssf"));
  const Handle handle(nif_build::build_nif(
      {"Body", "RArm_UpperArm"},
      {nif_build::node_block("NiNode", fo4::nif::Transform{}, {1}), nif_build::sub_index_shape_block(-1, -1, table)}, {0}));
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  std::uint8_t* report = nullptr;
  std::size_t report_size = 0;
  ASSERT_EQ(radicle_nif_block_op_json(handle.nif, "{\"op\":\"segment_ssf\",\"block\":1}", &bytes, &size, &report, &report_size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto text = take_bytes(bytes, size);
  const std::string ssf(reinterpret_cast<const char*>(text.data()), text.size());
  EXPECT_NE(ssf.find("RArm_UpperArm"), std::string::npos) << ssf;
  EXPECT_EQ(parse_report(report, report_size).at("shape"), "Body");
}

TEST(CApiNifStudio, VertexColorFillPaintsEveryVertex) {
  const Handle handle(colour_file());
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_nif_vertex_color_json(handle.nif, "{\"block\":1,\"kind\":\"fill\",\"color\":[1,0,0,1]}", &bytes, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto shape = fo4::nif::read_shapes(fo4::nif::read_nif(take_bytes(bytes, size))).at(0);
  ASSERT_EQ(shape.colors.size(), 12U);
  EXPECT_NEAR(shape.colors[0], 1.0f, 1e-5f);
  EXPECT_NEAR(shape.colors[1], 0.0f, 1e-5f);

  EXPECT_EQ(radicle_nif_vertex_color_json(handle.nif, "{\"block\":1,\"kind\":\"smear\"}", &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_vertex_color_json(handle.nif, "{\"block\":1,\"kind\":\"fill\",\"vertices\":[]}", &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_vertex_color_json(handle.nif, "{\"block\":1,\"kind\":\"fill\",\"color\":[1,0]}", &bytes, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_vertex_color_json(nullptr, "{}", &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifStudio, FixReturnsAReadableNifForOneCheckOrAll) {
  const Handle handle(shape_file("Body", k_body_points));
  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_nif_fix(handle.nif, nullptr, &bytes, &size), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_EQ(fo4::nif::read_shapes(fo4::nif::read_nif(take_bytes(bytes, size))).size(), 1U);
  EXPECT_EQ(radicle_nif_fix(handle.nif, "no such check", &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(bytes, nullptr);
  EXPECT_EQ(radicle_nif_fix(nullptr, nullptr, &bytes, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifStudio, PoseListReadsTheLibraryNames) {
  fo4::test::TempDir dir("radicle_pose");
  fo4::nif::Pose pose;
  pose.name = "Tpose";
  pose.bones["Spine"] = {};
  write_text_file(dir.path / "poses.json", fo4::nif::write_pose_library({pose}));
  const Handle handle(shape_file("Body", k_body_points));
  std::uint8_t* report = nullptr;
  std::size_t size = 0;
  const auto request = "{\"pose_path\":" + quoted(dir.path / "poses.json") + "}";
  ASSERT_EQ(radicle_nif_pose_list_json(handle.nif, request.c_str(), &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto out = parse_report(report, size);
  ASSERT_EQ(out.at("poses").size(), 1U);
  EXPECT_EQ(out.at("poses")[0].at("name"), "Tpose");
  EXPECT_EQ(out.at("poses")[0].at("bones"), 1);
  EXPECT_EQ(radicle_nif_pose_list_json(handle.nif, "{}", &report, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_pose_list_json(nullptr, request.c_str(), &report, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifStudio, MaterialLinkListsShapesAndRefusesAnUnresolvableMaterial) {
  const Handle handle(shape_file("Body", k_body_points));
  std::uint8_t* report = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_nif_material_link_json(handle.nif, nullptr, "{\"op\":\"shapes\",\"material\":\"materials\\\\a.bgsm\"}", &report, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto out = parse_report(report, size);
  EXPECT_TRUE(out.at("shapes").empty());
  EXPECT_EQ(radicle_nif_material_link_json(handle.nif, nullptr, "{\"op\":\"compare\",\"shape\":1,\"material\":\"materials\\\\a.bgsm\"}", &report,
                                           &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_material_link_json(handle.nif, nullptr, "{\"op\":\"dance\"}", &report, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_material_link_json(nullptr, nullptr, "{}", &report, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(CApiNifStudio, GltfImportRejectsCumulativeIndexBudgetExhaustion) {
  auto make_gltf = [](std::size_t index_count, std::size_t primitive_count) {
    nlohmann::json primitives = nlohmann::json::array();
    for (std::size_t i = 0; i < primitive_count; ++i) {
      primitives.push_back({{"attributes", {{"POSITION", 0}, {"NORMAL", 1}, {"TANGENT", 2}}}, {"indices", 3}});
    }
    const nlohmann::json doc = {
        {"asset", {{"version", "2.0"}}},
        {"buffers", {{{"uri", "data:application/octet-stream;base64,AAAAAAAAAAAAAIA/AACAPwAAAAAAAAAAAACAPw=="}, {"byteLength", 28}}}},
        {"bufferViews", {{{"buffer", 0}, {"byteOffset", 0}, {"byteLength", 12}}, {{"buffer", 0}, {"byteOffset", 12}, {"byteLength", 16}}}},
        {"accessors",
         {{{"componentType", 5126}, {"count", 1}, {"type", "VEC3"}},
          {{"bufferView", 0}, {"componentType", 5126}, {"count", 1}, {"type", "VEC3"}},
          {{"bufferView", 1}, {"componentType", 5126}, {"count", 1}, {"type", "VEC4"}},
          {{"componentType", 5125}, {"count", index_count}, {"type", "SCALAR"}}}},
        {"meshes", {{{"name", "Huge"}, {"primitives", std::move(primitives)}}}},
        {"nodes", {{{"name", "Root"}, {"mesh", 0}}}},
        {"scenes", {{{"nodes", {0}}}}},
        {"scene", 0},
    };
    return doc.dump();
  };

  std::uint8_t* bytes = nullptr;
  std::size_t size = 0;
  const std::string small_doc = make_gltf(3, 1);
  ASSERT_EQ(radicle_nif_gltf_import(reinterpret_cast<const std::uint8_t*>(small_doc.data()), small_doc.size(), nullptr, 0, "{}", &bytes,
                                    &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  radicle_free_bytes(bytes);
  bytes = nullptr;
  size = 0;

  const std::string huge_doc = make_gltf(16777215, 64);
  EXPECT_NE(radicle_nif_gltf_import(reinterpret_cast<const std::uint8_t*>(huge_doc.data()), huge_doc.size(), nullptr, 0, "{}", &bytes,
                                    &size),
            RADICLE_STATUS_OK);
  EXPECT_EQ(bytes, nullptr);
  EXPECT_EQ(size, 0U);
}

// Regression: a cut reply whose owners do not line up with the triangles, or a hull refusal that fails the whole call.
TEST(CApiNifVehicle, CutSplitsAShapeAndReportsTheHullItCannotBuild) {
  const Handle handle(shape_file("Body", k_body_points));
  std::uint8_t* report = nullptr;
  std::size_t size = 0;
  const char* request =
      R"({"parts":[{"node":"Door","region":{"kind":"slice","planes":[[0,1,0,0]]}}],"collision":[]})";
  ASSERT_EQ(radicle_nif_vehicle_cut_json(handle.nif, request, &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto out = parse_report(report, size);
  ASSERT_EQ(out.at("surfaces").size(), 1U);
  EXPECT_EQ(out.at("surfaces")[0].at("name"), "Body");
  const auto triangles = out.at("surfaces")[0].at("triangles").size() / 3;
  EXPECT_EQ(out.at("owner").size(), triangles);
  EXPECT_EQ(out.at("source").size(), triangles);
  EXPECT_EQ(out.at("piece").size(), triangles);
  EXPECT_EQ(out.at("parts")[0].at("node"), "Door");
  EXPECT_GT(out.at("parts")[0].at("triangles").get<int>(), 0);
  EXPECT_LE(out.at("parts")[0].at("bounds")[3].get<float>(), 0.01f);
  ASSERT_EQ(out.at("collision").size(), 1U);
  EXPECT_TRUE(out.at("collision")[0].contains("refusal"));
}

// Regression: a select or fit call that reads the stored middles differently from the cut.
TEST(CApiNifVehicle, SelectsByMiddlesAndFitsTheSelection) {
  const Handle handle(shape_file("Body", k_body_points));
  std::uint8_t* report = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_nif_vehicle_select_json(handle.nif, R"({"gesture":{"kind":"paint","triangles":[0]}})", &report, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto picked = parse_report(report, size);
  EXPECT_EQ(picked.at("triangles"), json::array({0}));
  ASSERT_EQ(picked.at("middles").size(), 1U);

  const auto erase = json{{"selection", picked.at("middles")},
                          {"gesture", {{"kind", "paint"}, {"mode", "remove"}, {"triangles", {0}}}}}
                         .dump();
  ASSERT_EQ(radicle_nif_vehicle_select_json(handle.nif, erase.c_str(), &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  EXPECT_TRUE(parse_report(report, size).at("triangles").empty());

  const auto fit = json{{"kind", "wheel"}, {"selection", picked.at("middles")}}.dump();
  ASSERT_EQ(radicle_nif_vehicle_fit_json(handle.nif, fit.c_str(), &report, &size), RADICLE_STATUS_OK) << radicle_last_error();
  const auto wheel = parse_report(report, size);
  EXPECT_NEAR(wheel.at("radius").get<float>(), 10.0f, 1e-4f);
  EXPECT_NEAR(wheel.at("width").get<float>(), 20.0f, 1e-4f);
  EXPECT_EQ(wheel.at("unmatched"), 0);
}

// Regression: a bad request reported as success, or an output left pointing at freed memory.
TEST(CApiNifVehicle, RefusesBadRequests) {
  const Handle handle(shape_file("Body", k_body_points));
  std::uint8_t* report = nullptr;
  std::size_t size = 0;
  for (const char* request : {"[1]", R"({"parts":[{"region":{"kind":"cone"}}]})", R"({"parts":[{"region":{"kind":"wheel"}}]})",
                              R"({"deleted":[[1,2]]})"}) {
    EXPECT_EQ(radicle_nif_vehicle_cut_json(handle.nif, request, &report, &size), RADICLE_STATUS_INVALID_ARGUMENT) << request;
    EXPECT_EQ(report, nullptr);
  }
  EXPECT_EQ(radicle_nif_vehicle_fit_json(handle.nif, R"({"kind":"wheel"})", &report, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_nif_vehicle_select_json(nullptr, "{}", &report, &size), RADICLE_STATUS_INVALID_ARGUMENT);
}

}  // namespace test_c_api_nif_studio
