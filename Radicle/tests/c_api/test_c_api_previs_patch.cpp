#include "c_api_test_common.hpp"
#include "fo4/c_api_previs.h"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/previs/detect.hpp"
#include "fo4/previs/patch.hpp"
#include "fo4/previs/patch_assets.hpp"
#include "fo4/previs/patch_io.hpp"
#include "fo4/previs/patch_prep.hpp"
#include "fo4/previs/uvd.hpp"
#include "env_node_fixture.hpp"
#include "temp_data_dir.hpp"

#include <nlohmann/json.hpp>

#include <array>
#include <atomic>
#include <chrono>
#include <span>
#include <thread>

namespace part_test_c_api_previs_patch {
namespace {

using fo4::capi_test::take_text;
using fo4::capi_test::write_bytes_file;
using fo4::test::TempDataDir;

radicle_form_key cell_key() { return radicle_form_key{"Test.esp", 0x800}; }

std::vector<std::byte> cdx_bytes() {
  fo4::previs::CdxFile file;
  file.rows.push_back({0x00000006u, 0x00000801u, 1u, 2u});
  return fo4::previs::write_cdx(file);
}


namespace en = fo4::test::envnode;

struct Loaded {
  TempDataDir dir;
  radicle_env* env{nullptr};
  radicle_plugin* patch{nullptr};

  explicit Loaded(const std::vector<en::Node>& patch_groups = {}, std::uint16_t cell_version = 131) {
    const auto children = static_cast<std::int32_t>(fo4::GroupType::cell_children);
    const auto temporary = static_cast<std::int32_t>(fo4::GroupType::cell_temporary_children);
    const auto placed = [](std::uint32_t form_id) {
      return en::rec("REFR", form_id, {{"NAME", en::bytes_of({0x810u})}, {"DATA", en::floats({0, 0, 0, 0, 0, 0})}});
    };
    auto interior = en::grp(3u, 2, {en::grp(0u, 3, {
        en::rec("CELL", 0x801u, {{"DATA", {std::byte{1}}}}, 0, cell_version),
        en::grp(0x801u, children, {en::grp(0x801u, temporary, {placed(0x820u)})})})});
    auto exterior = en::rec("CELL", 0x902u, {{"DATA", {std::byte{0}}}, {"XCRI", en::bytes_of({0u, 0u})}},
                            fo4::previs::k_cell_no_previs_flag);
    dir.write("Mod.esm", en::make_plugin({}, {
        en::top("STAT", {en::rec("STAT", 0x810u, {{"MODL", en::zstring("Meshes\\Rock.nif")}})}),
        en::top("CELL", {std::move(interior)}),
        en::top("WRLD", {en::rec("WRLD", 0x900u, {{"EDID", en::zstring("World")}}),
                         en::grp(0x900u, 1, {en::grp(0u, 4, {en::grp(0u, 5, {std::move(exterior)})})})})}), 0);
    dir.write("Patch.esp", en::make_plugin({"Mod.esm"}, patch_groups), 1);
    const auto master = (dir.path() / "Mod.esm").string();
    const char* paths[] = {master.c_str()};
    EXPECT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK);
    EXPECT_EQ(radicle_plugin_read_file((dir.path() / "Patch.esp").string().c_str(), &patch), RADICLE_STATUS_OK);
  }
  ~Loaded() {
    radicle_plugin_destroy(patch);
    radicle_env_destroy(env);
  }

  std::string data_options() const { return nlohmann::json{{"dataDir", dir.path().string()}}.dump(); }

  std::string patch_bytes() const {
    std::uint8_t* bytes = nullptr;
    std::size_t size = 0;
    EXPECT_EQ(radicle_plugin_write_bytes(patch, &bytes, &size), RADICLE_STATUS_OK);
    return take_text(bytes, size);
  }

  std::size_t files() const {
    std::size_t count = 0;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(dir.path())) {
      if (entry.is_regular_file()) ++count;
    }
    return count;
  }
};

radicle_form_key mod_cell(std::uint32_t local) { return radicle_form_key{"Mod.esm", local}; }

void cancel_on_first_report(void* user, const char*, std::size_t, std::size_t) { *static_cast<std::int32_t*>(user) = 1; }

}  // namespace

TEST(CApiPrevisPatch, NullAndMalformedArgumentsAreInvalid) {
  uint8_t* out = nullptr;
  size_t size = 0;
  EXPECT_EQ(radicle_previs_generate(nullptr, nullptr, cell_key(), "{}", nullptr, &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_previs_generate(nullptr, nullptr, cell_key(), "{}", nullptr, nullptr, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_previs_stamp(nullptr, nullptr, cell_key(), "{}", &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_previs_disable(nullptr, nullptr, cell_key(), "{}", &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_previs_plan_json(nullptr, cell_key(), "{}", &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_previs_bake_oc("[1]", &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_previs_bake_oc("{}", &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_previs_write_container("{}", &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_previs_resolve_oc_template(radicle_form_key{nullptr, 0}, "{}", &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_previs_resolve_oc_template(cell_key(), "{}", &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out, nullptr);
  EXPECT_EQ(size, 0u);
}

TEST(CApiPrevisPatch, WritesAContainerThroughARoundTripAndRejectsAnUnknownKind) {
  TempDataDir dir;
  const auto source = dir.path() / "in.cdx";
  const auto output = dir.path() / "out" / "round.cdx";
  write_bytes_file(source, cdx_bytes());
  const auto options = nlohmann::json{{"kind", "cdx"}, {"source", source.string()}, {"output", output.string()}}.dump();
  uint8_t* out = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_previs_write_container(options.c_str(), &out, &size), RADICLE_STATUS_OK);
  const auto reply = nlohmann::json::parse(take_text(out, size));
  EXPECT_NE(reply["message"].get<std::string>().find("cdx container"), std::string::npos);
  EXPECT_EQ(fo4::previs::read_patch_file(output), cdx_bytes());

  const auto bad = nlohmann::json{{"kind", "zip"}, {"source", source.string()}, {"output", output.string()}}.dump();
  EXPECT_EQ(radicle_previs_write_container(bad.c_str(), &out, &size), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out, nullptr);

  const auto missing = nlohmann::json{{"kind", "cdx"}, {"source", (dir.path() / "none.cdx").string()}, {"output", output.string()}}.dump();
  EXPECT_EQ(radicle_previs_write_container(missing.c_str(), &out, &size), RADICLE_STATUS_IO_ERROR);
}

TEST(CApiPrevisPatch, BuildCdxCopiesIndexRowsAndBuildsExteriorMeshRowsWithoutWritingAFile) {
  const auto children = en::grp(0x900u, 1,
                                {en::grp(0u, 4,
                                         {en::grp(0u, 5,
                                                  {en::rec("CELL", 0x902u,
                                                           {{"DATA", {std::byte{0}}},
                                                            {"XCLC", en::bytes_of({1u, 2u, 0u})},
                                                            {"XCRI", en::bytes_of({2u, 0u, 5u, 4u})}})})})});
  Loaded loaded({en::top("WRLD", {en::rec("WRLD", 0x900u, {{"EDID", en::zstring("World")}}), children})});
  const auto master = (loaded.dir.path() / "Mod.esm").string();
  const auto patch = (loaded.dir.path() / "Patch.esp").string();
  const char* paths[] = {master.c_str(), patch.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 2, &env), RADICLE_STATUS_OK);
  fo4::previs::CdxFile index;
  index.rows = {{0x80u, 0x801u, 1u, 2u}, {0x80u, 0x801u, 3u, 4u}};
  write_bytes_file(loaded.dir.path() / "Mod.cdx", fo4::previs::write_cdx(index));
  const auto files = loaded.files();
  const radicle_form_key cells[] = {mod_cell(0x801u), mod_cell(0x801u), mod_cell(0x902u), mod_cell(0x999u)};
  uint8_t* cdx = nullptr;
  uint8_t* out = nullptr;
  size_t cdx_size = 0;
  size_t size = 0;
  ASSERT_EQ(
      radicle_previs_build_cdx(env, "Patch.esp", cells, 4, loaded.data_options().c_str(), &cdx, &cdx_size, &out, &size),
      RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto report = nlohmann::json::parse(take_text(out, size));
  EXPECT_EQ(report["written"], 2);
  EXPECT_EQ(report["missing"], 1);
  const auto built = fo4::previs::parse_cdx(std::as_bytes(std::span<const uint8_t>(cdx, cdx_size))).rows;
  radicle_free_bytes(cdx);
  std::vector<std::array<std::uint32_t, 3>> rows;
  for (const auto& row : built)
    rows.push_back({row.form, row.value, row.extra});
  EXPECT_EQ(rows, (std::vector<std::array<std::uint32_t, 3>>{
                      {0x801u, 1u, 2u}, {0x801u, 3u, 4u}, {0x900u, 4u, 0x902u}, {0x900u, 5u, 0x902u}}));
  EXPECT_EQ(loaded.files(), files);

  EXPECT_EQ(radicle_previs_build_cdx(env, "Patch.esp", nullptr, 0, "{}", &cdx, &cdx_size, &out, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(cdx, nullptr);
  radicle_env_destroy(env);
}

TEST(CApiPrevisPatch, BuildCdxKeepsAnExistingPatchCdxAndRefusesWhatItCannotTrust) {
  Loaded loaded;
  const auto master = (loaded.dir.path() / "Mod.esm").string();
  const auto patch = (loaded.dir.path() / "Patch.esp").string();
  const char* paths[] = {master.c_str(), patch.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 2, &env), RADICLE_STATUS_OK);
  fo4::previs::CdxFile index;
  index.rows = {{0x80u, 0x801u, 1u, 2u}};
  write_bytes_file(loaded.dir.path() / "Mod.cdx", fo4::previs::write_cdx(index));
  fo4::previs::CdxFile existing;
  existing.rows = {{0x80u, 0x7FFu, 8u, 9u}};
  const auto patch_cdx = loaded.dir.path() / "Patch.cdx";
  const auto ledger = loaded.dir.path() / "Patch - Generated tomes.json";
  write_bytes_file(patch_cdx, fo4::previs::write_cdx(existing));

  const auto cell = mod_cell(0x801u);
  uint8_t* cdx = nullptr;
  uint8_t* out = nullptr;
  size_t cdx_size = 0;
  size_t size = 0;
  const auto build = [&] {
    return radicle_previs_build_cdx(env, "Patch.esp", &cell, 1, loaded.data_options().c_str(), &cdx, &cdx_size, &out,
                                    &size);
  };
  ASSERT_EQ(build(), RADICLE_STATUS_OK) << radicle_last_error();
  take_text(out, size);
  std::vector<std::array<std::uint32_t, 2>> rows;
  for (const auto& row : fo4::previs::parse_cdx(std::as_bytes(std::span<const uint8_t>(cdx, cdx_size))).rows) {
    rows.push_back({row.form, row.value});
  }
  radicle_free_bytes(cdx);
  EXPECT_EQ(rows, (std::vector<std::array<std::uint32_t, 2>>{{0x7FFu, 8u}, {0x801u, 1u}}));
  EXPECT_FALSE(std::filesystem::exists(ledger));

  const auto bytes_of_text = [](std::string_view text) {
    const auto* first = reinterpret_cast<const std::byte*>(text.data());
    return std::vector<std::byte>(first, first + text.size());
  };
  const auto refuses = [&](const char* code) {
    EXPECT_EQ(build(), RADICLE_STATUS_IO_ERROR);
    EXPECT_NE(std::string(radicle_last_error()).find(code), std::string::npos) << radicle_last_error();
    EXPECT_EQ(cdx, nullptr);
    EXPECT_EQ(cdx_size, 0u);
    EXPECT_EQ(out, nullptr);
  };
  for (const auto* text : {R"({"plugin":"Other.esp","tomes":{}})", "not a ledger"}) {
    write_bytes_file(ledger, bytes_of_text(text));
    refuses("PrevisGenerateTome");
    EXPECT_EQ(fo4::previs::read_patch_file(ledger), bytes_of_text(text));
  }
  std::filesystem::remove(ledger);

  write_bytes_file(patch_cdx, {std::byte{1}});
  refuses("PrevisGenerateCdx");
  EXPECT_EQ(fo4::previs::read_patch_file(patch_cdx), std::vector<std::byte>{std::byte{1}});
  radicle_env_destroy(env);
}

TEST(CApiPrevisPatch, BuildCdxRemapsCopiedKindSixCellsToThePatchMastersAndDropsTheRest) {
  Loaded loaded;
  loaded.dir.write("Extra.esm", en::make_plugin({}, {}), 0);
  loaded.dir.write("Index.esp", en::make_plugin({"Extra.esm", "Mod.esm"}, {}), 1);
  const auto master = (loaded.dir.path() / "Mod.esm").string();
  const auto extra = (loaded.dir.path() / "Extra.esm").string();
  const auto indexer = (loaded.dir.path() / "Index.esp").string();
  const auto patch = (loaded.dir.path() / "Patch.esp").string();
  const char* paths[] = {master.c_str(), extra.c_str(), indexer.c_str(), patch.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 4, &env), RADICLE_STATUS_OK) << radicle_last_error();
  fo4::previs::CdxFile fallback;
  fallback.rows = {{0x80u, 0x801u, 7u, 8u}};
  write_bytes_file(loaded.dir.path() / "Mod.cdx", fo4::previs::write_cdx(fallback));

  const auto cell = mod_cell(0x801u);
  using Rows = std::vector<std::array<std::uint32_t, 3>>;
  const auto expect_copy = [&](std::vector<fo4::previs::CdxRow> indexed, const std::string& source,
                               const Rows& wanted) {
    fo4::previs::CdxFile index;
    index.rows = std::move(indexed);
    write_bytes_file(loaded.dir.path() / "Index.cdx", fo4::previs::write_cdx(index));
    uint8_t* cdx = nullptr;
    uint8_t* out = nullptr;
    size_t cdx_size = 0;
    size_t size = 0;
    ASSERT_EQ(radicle_previs_build_cdx(env, "Patch.esp", &cell, 1, loaded.data_options().c_str(), &cdx, &cdx_size, &out,
                                       &size),
              RADICLE_STATUS_OK)
        << radicle_last_error();
    const auto report = nlohmann::json::parse(take_text(out, size));
    EXPECT_EQ(report["cells"][0].value("source", std::string{}), source);
    Rows rows;
    for (const auto& row : fo4::previs::parse_cdx(std::as_bytes(std::span<const uint8_t>(cdx, cdx_size))).rows)
      rows.push_back({row.form, row.value, row.extra});
    radicle_free_bytes(cdx);
    EXPECT_EQ(rows, wanted);
  };
  expect_copy({{0x06u, 0x01000801u, 1u, 0x01000902u}, {0x06u, 0x01000801u, 2u, 0x900u}}, "Index.cdx",
              {{0x801u, 1u, 0x902u}});
  expect_copy({{0x06u, 0x01000801u, 2u, 0x900u}}, "Mod.cdx", {{0x801u, 7u, 8u}});
  radicle_env_destroy(env);
}

TEST(CApiPrevisPatch, BuildCdxRefusesAPatchThatSharesItsStemWithAnotherPlugin) {
  Loaded loaded;
  const auto master = (loaded.dir.path() / "Mod.esm").string();
  const auto patch = (loaded.dir.path() / "Patch.esp").string();
  const char* paths[] = {master.c_str(), patch.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 2, &env), RADICLE_STATUS_OK);
  fo4::previs::CdxFile index;
  index.rows = {{0x80u, 0x801u, 1u, 2u}};
  write_bytes_file(loaded.dir.path() / "Mod.cdx", fo4::previs::write_cdx(index));
  loaded.dir.write("Patch.esm", en::make_plugin({}, {}), 0);

  const auto cell = mod_cell(0x801u);
  uint8_t* cdx = nullptr;
  uint8_t* out = nullptr;
  size_t cdx_size = 0;
  size_t size = 0;
  EXPECT_EQ(
      radicle_previs_build_cdx(env, "Patch.esp", &cell, 1, loaded.data_options().c_str(), &cdx, &cdx_size, &out, &size),
      RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("PrevisGenerateStemAlias"), std::string::npos)
      << radicle_last_error();
  EXPECT_EQ(cdx, nullptr);
  EXPECT_EQ(out, nullptr);
  radicle_env_destroy(env);
}

TEST(CApiPrevisPatch, BakeRejectsASourceThatIsNotAMeasuredOcShell) {
  TempDataDir dir;
  const auto source = dir.path() / "not_oc.nif";
  write_bytes_file(source, {std::byte{1}, std::byte{2}, std::byte{3}});
  const auto options = nlohmann::json{{"source", source.string()}, {"output", (dir.path() / "o.nif").string()}}.dump();
  uint8_t* out = nullptr;
  size_t size = 0;
  EXPECT_NE(radicle_previs_bake_oc(options.c_str(), &out, &size), RADICLE_STATUS_OK);
  EXPECT_FALSE(std::filesystem::exists(dir.path() / "o.nif"));
}

TEST(CApiPrevisPatch, ResolvesTheCellsOwnTemplatesAndSuggestsAnOutput) {
  TempDataDir dir;
  const auto folder = dir.path() / "Meshes" / "PreCombined" / "Test.esp";
  std::filesystem::create_directories(folder);
  write_bytes_file(folder / "00000800_0A82376A_OC.NIF", {std::byte{1}});
  write_bytes_file(folder / "00000900_0A82376A_OC.NIF", {std::byte{1}});
  const auto options = nlohmann::json{{"dataDir", dir.path().string()}, {"patchPlugin", "Patch.esp"}}.dump();
  uint8_t* out = nullptr;
  size_t size = 0;
  ASSERT_EQ(radicle_previs_resolve_oc_template(cell_key(), options.c_str(), &out, &size), RADICLE_STATUS_OK);
  const auto reply = nlohmann::json::parse(take_text(out, size));
  EXPECT_EQ(reply["cellPrefix"], "00000800");
  ASSERT_EQ(reply["templates"].size(), 1u);
  EXPECT_EQ(reply["templates"][0]["ocId"], "0a82376a");
  EXPECT_NE(reply["suggestedOutputOc"].get<std::string>().find("00000800_0A82376A_OC.NIF"), std::string::npos);
  EXPECT_FALSE(reply["truncated"].get<bool>());
}

TEST(CApiPrevisPatch, ACancelledGenerateWritesNothingAndLeavesThePatch) {
  Loaded loaded;
  const auto before = loaded.patch_bytes();
  const auto files = loaded.files();
  std::int32_t cancel = 0;
  const radicle_previs_progress progress{cancel_on_first_report, &cancel, &cancel};
  std::uint8_t* out = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_previs_generate(loaded.patch, loaded.env, mod_cell(0x801), loaded.data_options().c_str(), &progress,
                                    &out, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  const auto reply = nlohmann::json::parse(take_text(out, size));
  EXPECT_TRUE(reply.value("cancelled", false));
  EXPECT_EQ(reply.value("stage", std::string{}), "plan");
  EXPECT_EQ(loaded.files(), files);
  EXPECT_EQ(loaded.patch_bytes(), before);
}

TEST(CApiPrevisPatch, GenerateRefusesAPatchThatOwnsRecords) {
  Loaded loaded({en::top("STAT", {en::rec("STAT", 0x01000800u)})});
  std::uint8_t* out = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_previs_generate(loaded.patch, loaded.env, mod_cell(0x801), loaded.data_options().c_str(), nullptr,
                                    &out, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("PrevisPatchNotNew"), std::string::npos) << radicle_last_error();
  EXPECT_EQ(out, nullptr);
}

TEST(CApiPrevisPatch, StampRejectsMissingAndOversizedIdsAndLeavesThePatch) {
  Loaded loaded;
  const auto before = loaded.patch_bytes();
  std::uint8_t* out = nullptr;
  std::size_t size = 0;
  for (const char* options : {R"({"pcmb":1})", R"({"pcmb":65536,"visi":1})",
                              R"({"pcmb":1,"visi":2,"xcri":{"mesh_ids":[4294967296]}})",
                              R"({"pcmb":1,"visi":2,"xcri":{"refs":[[-1,0]]}})",
                              R"({"pcmb":1,"visi":2,"apply":false,"xcri":{"rvis_local":16777216}})"}) {
    EXPECT_EQ(radicle_previs_stamp(loaded.patch, loaded.env, mod_cell(0x801), options, &out, &size),
              RADICLE_STATUS_INVALID_ARGUMENT)
        << options;
    EXPECT_EQ(loaded.patch_bytes(), before) << options;
  }
  ASSERT_EQ(radicle_previs_stamp(loaded.patch, loaded.env, mod_cell(0x801), R"({"pcmb":1,"visi":2})", &out, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_NE(take_text(out, size).find("Stamped previs"), std::string::npos);
  EXPECT_NE(loaded.patch_bytes(), before);
}

TEST(CApiPrevisPatch, StampRaisesAnOldCellSoItsReferencePairsLoad) {
  Loaded loaded({}, 40);
  std::uint8_t* out = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_previs_stamp(loaded.patch, loaded.env, mod_cell(0x801),
                                 R"({"pcmb":1,"visi":2,"xcri":{"mesh_ids":[1],"refs":[[2080,1]]}})", &out, &size),
            RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_NE(take_text(out, size).find("Stamped previs"), std::string::npos);
  const auto text = loaded.patch_bytes();
  const auto patch = fo4::read_plugin(std::as_bytes(std::span{text}));
  std::size_t pairs = 0;
  fo4::visit_records(patch, [&](const fo4::Record& record) {
    if (record.header.signature != fo4::Signature::from_string("CELL")) return;
    EXPECT_EQ(record.header.form_version, 131);
    for (const auto& sub : record.subrecords) {
      if (sub.signature != fo4::Signature::from_string("XCRI")) continue;
      pairs += fo4::previs::parse_xcri_bytes(sub.data, record.header.form_version).refs.size();
    }
  });
  EXPECT_EQ(pairs, 1u);
}

TEST(CApiPrevisPatch, DisableRejectsInteriorsAndClearsLeftoverPrevisData) {
  Loaded loaded;
  std::uint8_t* out = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_previs_disable(loaded.patch, loaded.env, mod_cell(0x801), "{}", &out, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_previs_disable(loaded.patch, loaded.env, mod_cell(0x902), "{}", &out, &size), RADICLE_STATUS_OK)
      << radicle_last_error();
  EXPECT_NE(take_text(out, size).find("Disabled previs"), std::string::npos);
}

TEST(CApiPrevisPatch, AValidTomeThisToolDidNotGenerateIsNeverReplaced) {
  TempDataDir dir;
  const auto tome = dir.path() / "Vis" / "Test.esp" / "00000800.uvd";
  std::filesystem::create_directories(tome.parent_path());
  const auto build = [](float extent) {
    fo4::previs::UvdBuildInput input;
    input.cell_box = std::array<float, 6>{-100, -100, -100, 300, 300, 300};
    input.objects.push_back({{0, 0, 0, extent, extent, extent}, 1});
    return fo4::previs::write_uvd_tome_tiled(input);
  };
  const auto shipped = build(100.0f);
  write_bytes_file(tome, shipped);
  fo4::previs::GeneratedTomeLedger ledger(dir.path() / "ledger.json");
  fo4::previs::FileTransaction files;
  const auto refused = fo4::previs::stage_generated_tomes(files, ledger, tome, std::nullopt, build(200.0f),
                                                          fo4::previs::TomeOrigin::generated);
  ASSERT_TRUE(refused.has_value());
  EXPECT_NE(refused->find("refusing to replace"), std::string::npos) << *refused;
  EXPECT_EQ(fo4::previs::read_patch_file(tome), shipped);
}

TEST(CApiPrevisPatch, ShellsDirectlyUnderPreCombinedBelongToTheGivenBasePlugin) {
  TempDataDir dir;
  const auto precombined = dir.path() / "Meshes" / "PreCombined";
  std::filesystem::create_directories(precombined / "Patch.esp");
  write_bytes_file(precombined / "00000800_AAAAAAAA_OC.NIF", {std::byte{1}});
  write_bytes_file(precombined / "Patch.esp" / "00000800_BBBBBBBB_OC.NIF", {std::byte{2}});
  const auto shells = fo4::previs::oc_shells(dir.path(), "", "00000800", {"Patch.esp", "Base.esm"}, "Base.esm");
  ASSERT_EQ(shells.size(), 2u);
  EXPECT_NE(shells[0].path.find("BBBBBBBB"), std::string::npos);
  EXPECT_NE(shells[1].path.find("AAAAAAAA"), std::string::npos);
}

TEST(CApiPrevisPatch, TheSuggestedTemplatePrefersThePluginFolderOverARootFile) {
  TempDataDir dir;
  const auto precombined = dir.path() / "Meshes" / "PreCombined";
  std::filesystem::create_directories(precombined / "Test.esp");
  write_bytes_file(precombined / "00000800_AAAAAAAA_OC.NIF", {std::byte{1}});
  write_bytes_file(precombined / "Test.esp" / "00000800_BBBBBBBB_OC.NIF", {std::byte{2}});
  const auto options = nlohmann::json{{"dataDir", dir.path().string()}, {"patchPlugin", "Patch.esp"}}.dump();
  std::uint8_t* out = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_previs_resolve_oc_template(cell_key(), options.c_str(), &out, &size), RADICLE_STATUS_OK);
  const auto reply = nlohmann::json::parse(take_text(out, size));
  EXPECT_NE(reply["suggestedSourceNif"].get<std::string>().find("BBBBBBBB"), std::string::npos);
}

TEST(CApiPrevisPatch, TheSuggestedTemplateComesFromTheHighestPriorityRoot) {
  TempDataDir low;
  TempDataDir high;
  const auto folder = low.path() / "Meshes" / "PreCombined" / "Fallout4.esm";
  const auto root_folder = high.path() / "Meshes" / "PreCombined";
  std::filesystem::create_directories(folder);
  std::filesystem::create_directories(root_folder);
  write_bytes_file(folder / "00000800_AAAAAAAA_OC.NIF", {std::byte{1}});
  write_bytes_file(root_folder / "00000800_BBBBBBBB_OC.NIF", {std::byte{2}});
  const auto options = nlohmann::json{{"dataDir", low.path().string()},
                                      {"roots", {low.path().string(), high.path().string()}},
                                      {"patchPlugin", "Patch.esp"}}
                           .dump();
  std::uint8_t* out = nullptr;
  std::size_t size = 0;
  ASSERT_EQ(radicle_previs_resolve_oc_template(radicle_form_key{"Fallout4.esm", 0x800}, options.c_str(), &out, &size),
            RADICLE_STATUS_OK);
  const auto reply = nlohmann::json::parse(take_text(out, size));
  EXPECT_EQ(reply["templates"].size(), 2u);
  EXPECT_NE(reply["suggestedSourceNif"].get<std::string>().find("BBBBBBBB"), std::string::npos);
}

TEST(CApiPrevisPatch, AFailedCommitPutsBackWhatItReplaced) {
  TempDataDir dir;
  const auto first = dir.path() / "first.bin";
  const auto blocked = dir.path() / "blocked";
  std::filesystem::create_directories(blocked / "child");
  write_bytes_file(first, {std::byte{1}});
  fo4::previs::FileTransaction files;
  files.write(first, {std::byte{2}});
  files.write(blocked, {std::byte{3}});
  EXPECT_TRUE(files.commit().has_value());
  EXPECT_EQ(fo4::previs::read_patch_file(first), std::vector<std::byte>{std::byte{1}});

  fo4::previs::FileTransaction stale;
  stale.write(first, {std::byte{4}});
  stale.expect_before(first, {std::byte{9}});
  EXPECT_TRUE(stale.commit().has_value());
  EXPECT_EQ(fo4::previs::read_patch_file(first), std::vector<std::byte>{std::byte{1}});
}

TEST(CApiPrevisPatch, AnInterruptedPublishStillRecognisesTheTomeItWasReplacing) {
  TempDataDir dir;
  const auto tome = dir.path() / "00000800.uvd";
  const std::vector<std::byte> old_bytes{std::byte{1}};
  const std::vector<std::byte> new_bytes{std::byte{2}};
  fo4::previs::GeneratedTomeLedger ledger(dir.path() / "ledger.json");
  ledger.claim("Patch.esp", "Mod.esm:000800");
  ledger.record(tome, new_bytes, fo4::previs::TomeOrigin::generated, old_bytes);
  write_bytes_file(ledger.path(), ledger.pending_bytes());

  fo4::previs::GeneratedTomeLedger reloaded(ledger.path());
  reloaded.claim("Patch.esp", "Mod.esm:000800");
  EXPECT_EQ(reloaded.origin_of(tome, old_bytes), fo4::previs::TomeOrigin::generated);
  EXPECT_EQ(reloaded.origin_of(tome, new_bytes), fo4::previs::TomeOrigin::generated);
  EXPECT_FALSE(reloaded.other_cell(tome).has_value());
  reloaded.claim("Patch.esp", "Other.esm:000800");
  EXPECT_TRUE(reloaded.other_cell(tome).has_value());
  EXPECT_FALSE(reloaded.problem().has_value());
  reloaded.claim("Patch.esm", "Mod.esm:000800");
  EXPECT_TRUE(reloaded.problem().has_value());
}

TEST(CApiPrevisPatch, TheCdxMasterTableFollowsTheCdxBytes) {
  TempDataDir dir;
  const std::vector<std::byte> old_cdx{std::byte{1}};
  const std::vector<std::byte> new_cdx{std::byte{2}};
  fo4::previs::GeneratedTomeLedger ledger(dir.path() / "ledger.json");
  ledger.record_cdx(new_cdx, {"Mod.esm", "Other.esm"}, old_cdx, {"Mod.esm"});
  EXPECT_EQ(ledger.cdx_masters(new_cdx), (std::vector<std::string>{"Mod.esm", "Other.esm"}));
  EXPECT_EQ(ledger.cdx_masters(old_cdx), (std::vector<std::string>{"Mod.esm"}));
  EXPECT_FALSE(ledger.cdx_masters(std::vector<std::byte>{std::byte{3}}).has_value());
}

TEST(CApiPrevisPatch, APathLockIsExclusiveUntilReleased) {
  TempDataDir dir;
  const auto target = dir.path() / "shared.uvd";
  auto held = fo4::previs::lock_patch_paths({target, target});
  std::atomic<bool> entered{false};
  std::thread other([&] {
    const auto lock = fo4::previs::lock_patch_paths({target});
    entered = true;
  });
  std::this_thread::sleep_for(std::chrono::milliseconds(100));
  EXPECT_FALSE(entered);
  held.reset();
  other.join();
  EXPECT_TRUE(entered);
}

TEST(CApiPrevisPatch, ARefusedAcknowledgmentLeavesTheDestination) {
  TempDataDir dir;
  const auto source = dir.path() / "in.cdx";
  const auto output = dir.path() / "out.cdx";
  write_bytes_file(source, cdx_bytes());
  const auto result = fo4::previs::write_previs_container("cdx", source, output, [](const nlohmann::json&) { return false; });
  EXPECT_FALSE(result.has_value());
  EXPECT_FALSE(std::filesystem::exists(output));
}

TEST(CApiPrevisPatch, GenerateRefusesAPatchThatSharesItsStemWithAnotherPlugin) {
  Loaded loaded;
  loaded.dir.write("Patch.esm", en::make_plugin({}, {}), 0);
  std::uint8_t* out = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_previs_generate(loaded.patch, loaded.env, mod_cell(0x801), loaded.data_options().c_str(), nullptr,
                                    &out, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("PrevisGenerateStemAlias"), std::string::npos) << radicle_last_error();
  EXPECT_EQ(out, nullptr);
}

TEST(CApiPrevisPatch, GenerateRefusesAHandleOlderThanTheSavedPatch) {
  Loaded loaded;
  const auto children = static_cast<std::int32_t>(fo4::GroupType::cell_children);
  loaded.dir.write("Patch.esp", en::make_plugin({"Mod.esm"}, {en::top("CELL", {en::grp(3u, 2, {en::grp(0u, 3, {
      en::rec("CELL", 0x801u, {{"DATA", {std::byte{1}}}}), en::grp(0x801u, children, {})})})})}), 1);
  const auto before = loaded.patch_bytes();
  const auto files = loaded.files();
  std::uint8_t* out = nullptr;
  std::size_t size = 0;
  EXPECT_EQ(radicle_previs_generate(loaded.patch, loaded.env, mod_cell(0x801), loaded.data_options().c_str(), nullptr,
                                    &out, &size),
            RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_NE(std::string(radicle_last_error()).find("PrevisPatchStale"), std::string::npos) << radicle_last_error();
  EXPECT_EQ(out, nullptr);
  EXPECT_EQ(loaded.files(), files);
  EXPECT_EQ(loaded.patch_bytes(), before);
}

TEST(CApiPrevisPatch, ALooseModelSpelledWithBackslashesIsFound) {
  TempDataDir dir;
  const auto bytes = cdx_bytes();
  std::filesystem::create_directories(dir.path() / "Meshes" / "Architecture");
  write_bytes_file(dir.path() / "Meshes" / "Architecture" / "x.nif", bytes);
  EXPECT_EQ(fo4::previs::read_model_file(dir.path(), "Architecture\\x.nif", {}), bytes);
}

}  // namespace part_test_c_api_previs_patch
