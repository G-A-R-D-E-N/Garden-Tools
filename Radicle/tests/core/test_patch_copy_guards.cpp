#include "fo4/c_api.h"
#include "fo4/c_api_env.h"
#include "fo4/c_api_patch.h"
#include "fo4/environment/environment.hpp"
#include "fo4/patch/override_patch.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "plugin_bytes.hpp"
#include "core_test_common.hpp"
#include "temp_data_dir.hpp"
#include "fo4/patch/mod_override.hpp"
#include "fo4/plugin/mod_project.hpp"

#include <gtest/gtest.h>

#include <chrono>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <memory>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace {

using PluginPtr = std::unique_ptr<radicle_plugin, decltype(&radicle_plugin_destroy)>;
using EnvPtr = std::unique_ptr<radicle_env, decltype(&radicle_env_destroy)>;

std::vector<std::byte> build_plugin_bytes(std::uint32_t header_flags,
                                          std::span<const std::string_view> masters,
                                          const std::function<void(fo4::test::ByteWriter&)>& write_body) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", header_flags, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto master : masters) {
    std::string z(master);
    z.push_back('\0');
    fo4::test::write_subrecord(out, "MAST", z);
    fo4::test::ByteWriter data;
    data.u32(0);
    data.u32(0);
    fo4::test::write_subrecord(out, "DATA", data.bytes);
  }
  fo4::test::end_record(out, tes4);
  write_body(out);
  return out.bytes;
}

void write_file_bytes(const std::filesystem::path& path, const std::vector<std::byte>& bytes) {
  std::ofstream stream(path, std::ios::binary);
  stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
}

void append_coed_container(fo4::test::ByteWriter& out, std::uint32_t cont_id, std::uint32_t owner_id) {
  const auto grp = fo4::test::begin_group(out, "CONT", 0);
  const auto rec = fo4::test::begin_record(out, "CONT", 0, cont_id);
  fo4::test::ByteWriter cnto;
  cnto.u32(0);
  cnto.u32(1);
  fo4::test::write_subrecord(out, "CNTO", cnto.bytes);
  fo4::test::ByteWriter coed;
  coed.u32(owner_id);
  coed.u32(1);
  coed.f32(1.0f);
  fo4::test::write_subrecord(out, "COED", coed.bytes);
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grp);
}

void append_owner_record(fo4::test::ByteWriter& out, std::string_view sig, std::uint32_t id) {
  const auto grp = fo4::test::begin_group(out, sig, 0);
  const auto rec = fo4::test::begin_record(out, sig, 0, id);
  fo4::test::write_subrecord(out, "EDID", std::string_view("Owner\0", 6));
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grp);
}

void append_qust_record(fo4::test::ByteWriter& out, std::uint32_t flags, std::uint32_t form_id,
                        std::string_view edid) {
  const auto grp = fo4::test::begin_group(out, "QUST", 0);
  const auto rec = fo4::test::begin_record(out, "QUST", flags, form_id);
  std::string z(edid);
  z.push_back('\0');
  fo4::test::write_subrecord(out, "EDID", z);
  fo4::test::end_record(out, rec);
  fo4::test::end_group(out, grp);
}

fo4::Plugin read_qust_plugin(std::string_view name, std::span<const std::string_view> masters,
                             std::uint32_t flags, std::string_view edid) {
  const auto bytes = build_plugin_bytes(0, masters, [&](fo4::test::ByteWriter& out) {
    append_qust_record(out, flags, 0x800, edid);
  });
  auto plugin = fo4::read_plugin(bytes, name);
  fo4::assign_record_form_keys(plugin);
  return plugin;
}

TEST(PatchCopyGuards, ValidateCopyOwnerTypesRejectsDisagreeingCoedOwner) {
  const auto source_bytes = build_plugin_bytes(0, {}, [](fo4::test::ByteWriter& out) {
    append_owner_record(out, "NPC_", 0x801);
    append_coed_container(out, 0x800, 0x801);
  });
  const auto dest_conflict_bytes = build_plugin_bytes(0, {}, [](fo4::test::ByteWriter& out) {
    append_owner_record(out, "FACT", 0x801);
  });
  const auto dest_match_bytes = build_plugin_bytes(0, {}, [](fo4::test::ByteWriter& out) {
    append_owner_record(out, "NPC_", 0x801);
  });

  auto source = fo4::read_plugin(source_bytes, "Source.esm");
  auto dest_conflict = fo4::read_plugin(dest_conflict_bytes, "Source.esm");
  auto dest_match = fo4::read_plugin(dest_match_bytes, "Source.esm");
  fo4::assign_record_form_keys(source);
  fo4::assign_record_form_keys(dest_conflict);
  fo4::assign_record_form_keys(dest_match);

  std::vector<fo4::Plugin> loaded;
  loaded.push_back(source);
  const auto env = fo4::env::Environment::from_plugins(std::move(loaded));
  const fo4::FormKey cont_key{fo4::PluginKey::from_filename("Source.esm"), fo4::LocalFormId{0x800}};

  EXPECT_THROW(fo4::patch::validate_copy_owner_types(env, dest_conflict, source, cont_key), fo4::FormIdError);
  EXPECT_NO_THROW(fo4::patch::validate_copy_owner_types(env, dest_match, source, cont_key));
}

TEST(PatchCopyGuards, GuardedPatchMapsMissingLocalizationTablesToInvalidArgument) {
  const auto root = std::filesystem::temp_directory_path() /
                    ("radicle_patch_copy_guards_" +
                     std::to_string(std::chrono::steady_clock::now().time_since_epoch().count()));
  std::filesystem::create_directories(root);
  struct Cleanup {
    std::filesystem::path dir;
    ~Cleanup() {
      std::error_code ec;
      std::filesystem::remove_all(dir, ec);
    }
  } cleanup{root};

  constexpr std::uint32_t kLocalizedFlag = 0x80;
  const auto write_misc = [](fo4::test::ByteWriter& out, std::uint32_t form_id, std::uint32_t full_id) {
    const auto grp = fo4::test::begin_group(out, "MISC", 0);
    const auto rec = fo4::test::begin_record(out, "MISC", 0, form_id);
    fo4::test::write_subrecord(out, "EDID", std::string_view("sItem\0", 6));
    fo4::test::ByteWriter full;
    full.u32(full_id);
    fo4::test::write_subrecord(out, "FULL", full.bytes);
    fo4::test::end_record(out, rec);
    fo4::test::end_group(out, grp);
  };

  const auto master_path = root / "Master.esm";
  const auto mod_a_path = root / "ModA.esp";
  const auto patch_path = root / "Patch.esp";

  write_file_bytes(master_path, build_plugin_bytes(kLocalizedFlag, {}, [&](fo4::test::ByteWriter& out) {
                     write_misc(out, 0x800, 0x1234);
                   }));
  const std::string_view masters[] = {"Master.esm"};
  write_file_bytes(mod_a_path, build_plugin_bytes(kLocalizedFlag, masters, [&](fo4::test::ByteWriter& out) {
                     write_misc(out, 0x800, 0x5678);
                   }));
  write_file_bytes(patch_path, build_plugin_bytes(0, {}, [](fo4::test::ByteWriter&) {}));

  radicle_plugin* raw_patch = nullptr;
  ASSERT_EQ(radicle_plugin_read_file(patch_path.string().c_str(), &raw_patch), RADICLE_STATUS_OK);
  PluginPtr patch(raw_patch, radicle_plugin_destroy);

  const std::string master_str = master_path.string();
  const std::string mod_a_str = mod_a_path.string();
  const char* env_paths[] = {master_str.c_str(), mod_a_str.c_str()};
  radicle_env* raw_env = nullptr;
  ASSERT_EQ(radicle_env_load(env_paths, 2, &raw_env), RADICLE_STATUS_OK);
  EnvPtr env(raw_env, radicle_env_destroy);

  const char* sources[] = {"Master.esm", "ModA.esp"};
  uint8_t* out_text = nullptr;
  size_t out_size = 0;
  const auto status = radicle_env_merged_patch(env.get(), patch.get(), sources, 2, 1, &out_text, &out_size);
  EXPECT_EQ(status, RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(out_text, nullptr);
  EXPECT_NE(std::string_view(radicle_last_error()).find("string"), std::string_view::npos);
}

TEST(PatchCopyGuards, PartialFormsAreExcludedFromWinnerAndRevertSelection) {
  const std::string_view masters[] = {"Master.esm"};
  std::vector<fo4::Plugin> loaded;
  loaded.push_back(read_qust_plugin("Master.esm", {}, 0, "Q_Base"));
  loaded.push_back(read_qust_plugin("ModFull.esp", masters, 0, "Q_Full"));
  loaded.push_back(read_qust_plugin("ModPartialMid.esp", masters, fo4::RecordFlags::partial_form, "Q_PartMid"));
  loaded.push_back(read_qust_plugin("ModBad.esp", masters, 0, "Q_Bad"));
  loaded.push_back(read_qust_plugin("ModPartialTop.esp", masters, fo4::RecordFlags::partial_form, "Q_PartTop"));

  const auto env = fo4::env::Environment::from_plugins(std::move(loaded));
  const fo4::FormKey key{fo4::PluginKey::from_filename("Master.esm"), fo4::LocalFormId{0x800}};

  const auto merged = fo4::patch::plan_merged_patch(env, {}, "Patch.esp");
  ASSERT_EQ(merged.contested.size(), 1u);
  EXPECT_EQ(merged.contested[0].key, key);
  EXPECT_EQ(merged.contested[0].winner, 3u);

  const std::vector<std::string> partial_pair = {"Master.esm", "ModPartialTop.esp"};
  const auto merged_partial_pair = fo4::patch::plan_merged_patch(env, partial_pair, "Patch.esp");
  ASSERT_EQ(merged_partial_pair.contested.size(), 1u);
  EXPECT_EQ(merged_partial_pair.contested[0].winner, 0u);

  const auto revert_bad = fo4::patch::plan_revert_overrides(env, "ModBad.esp", {});
  EXPECT_EQ(revert_bad.overrides_found, 1u);
  EXPECT_EQ(revert_bad.skipped, 0u);
  ASSERT_EQ(revert_bad.reverts.size(), 1u);
  EXPECT_EQ(revert_bad.reverts[0].key, key);
  EXPECT_EQ(revert_bad.reverts[0].prior, 1u);

  const auto revert_partial = fo4::patch::plan_revert_overrides(env, "ModPartialTop.esp", {});
  EXPECT_EQ(revert_partial.overrides_found, 1u);
  EXPECT_EQ(revert_partial.skipped, 1u);
  EXPECT_TRUE(revert_partial.reverts.empty());
}

}  // namespace

namespace sec_test_mod_project {
namespace {

void write_text(const std::filesystem::path& path, const std::string& text) {
  std::filesystem::create_directories(path.parent_path());
  std::ofstream out{path, std::ios::binary | std::ios::trunc};
  out << text;
}

std::string read_text(const std::filesystem::path& path) {
  std::ifstream in{path, std::ios::binary};
  return {std::istreambuf_iterator<char>{in}, {}};
}

fo4::mod::ModProjectRequest request_for(const std::filesystem::path& root) {
  fo4::mod::ModProjectRequest request;
  request.root = root;
  return request;
}

fo4::mod::ModProjectRequest create_project(const std::filesystem::path& root) {
  auto request = request_for(root);
  request.plugin = "Example.esp";
  request.loose = true;
  static_cast<void>(fo4::mod::create_mod_project(request));
  request.plugin.clear();
  write_text(root / "data/Meshes/a.nif", "mesh");
  return request;
}

void write_item_plugin(const std::filesystem::path& path) {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x801);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto grup = fo4::test::begin_group(out, "MISC", 0);
  const auto record = fo4::test::begin_record(out, "MISC", 0, 0x800);
  fo4::test::write_subrecord(out, "EDID", std::string_view{"Item\0", 5});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, grup);
  write_text(path, std::string(reinterpret_cast<const char*>(out.bytes.data()), out.bytes.size()));
}

}  // namespace

TEST(ModProject, OverrideAuthorsAPatchSourceAndKeepsUnchangedFiles) {
  fo4::test::TempDataDir scratch;
  const auto root = scratch.path() / "mod";
  auto request = create_project(root);
  write_item_plugin(scratch.path() / "Base.esm");
  request.plugin = "Patch.esp";
  request.from = scratch.path() / "Base.esm";
  request.record = "000800:Base.esm";

  request.dry_run = true;
  static_cast<void>(fo4::patch::add_mod_override(request));
  EXPECT_FALSE(std::filesystem::exists(root / "source/Patch.esp.fo4yaml"));

  request.dry_run = false;
  static_cast<void>(fo4::patch::add_mod_override(request));
  const auto patch = fo4::mod::read_mod_source(request);
  ASSERT_EQ(patch.header.masters.size(), 1u);
  EXPECT_EQ(patch.header.masters.front().key.filename(), "Base.esm");

  EXPECT_THROW(static_cast<void>(fo4::patch::add_mod_override(request)), std::invalid_argument);
  const auto header = root / "source/Patch.esp.fo4yaml/header.yaml";
  write_text(header, "# mine\n" + read_text(header));
  request.overwrite = true;
  static_cast<void>(fo4::patch::add_mod_override(request));
  EXPECT_TRUE(read_text(header).starts_with("# mine\n"));
}

TEST(ModProject, CreateDryRunWritesNothing) {
  fo4::test::TempDataDir scratch;
  auto request = request_for(scratch.path() / "mod");
  request.plugin = "Example.esp";
  request.dry_run = true;
  const auto report = fo4::mod::create_mod_project(request);
  EXPECT_FALSE(report.actions.empty());
  EXPECT_FALSE(std::filesystem::exists(scratch.path() / "mod"));
}

TEST(ModProject, CreateRefusesAnOfficialNameAndAnExistingProject) {
  fo4::test::TempDataDir scratch;
  auto official = request_for(scratch.path() / "official");
  official.plugin = "Fallout4.esm";
  EXPECT_THROW(static_cast<void>(fo4::mod::create_mod_project(official)), std::invalid_argument);
  auto request = create_project(scratch.path() / "mod");
  request.plugin = "Example.esp";
  EXPECT_THROW(static_cast<void>(fo4::mod::create_mod_project(request)), std::invalid_argument);
}

TEST(ModProject, BuildPackDeployAndUndeploy) {
  fo4::test::TempDataDir scratch;
  const auto root = scratch.path() / "mod";
  const auto target = scratch.path() / "target";
  auto request = create_project(root);
  request.target = target;

  EXPECT_THROW(static_cast<void>(fo4::mod::deploy_mod_project(request)), std::invalid_argument);
  static_cast<void>(fo4::mod::build_mod_project(request));
  EXPECT_TRUE(std::filesystem::is_regular_file(root / "build/plugins/Example.esp"));
  static_cast<void>(fo4::mod::pack_mod_project(request));
  static_cast<void>(fo4::mod::pack_mod_project(request));

  request.dry_run = true;
  const auto planned = fo4::mod::deploy_mod_project(request);
  EXPECT_EQ(planned.actions.size(), 2u);
  EXPECT_FALSE(std::filesystem::exists(target));

  request.dry_run = false;
  static_cast<void>(fo4::mod::deploy_mod_project(request));
  EXPECT_EQ(read_text(target / "Meshes/a.nif"), "mesh");
  EXPECT_TRUE(std::filesystem::is_regular_file(target / "Example.esp"));

  static_cast<void>(fo4::mod::undeploy_mod_project(request));
  EXPECT_FALSE(std::filesystem::exists(target));
  EXPECT_FALSE(std::filesystem::exists(root / "deploy.json"));
}

TEST(ModProject, DeployBacksUpReplacedFilesAndUndeployRestoresThem) {
  fo4::test::TempDataDir scratch;
  const auto root = scratch.path() / "mod";
  const auto target = scratch.path() / "target";
  auto request = create_project(root);
  request.target = target;
  write_text(target / "Meshes/a.nif", "original");
  static_cast<void>(fo4::mod::build_mod_project(request));
  static_cast<void>(fo4::mod::pack_mod_project(request));

  EXPECT_THROW(static_cast<void>(fo4::mod::deploy_mod_project(request)), std::invalid_argument);
  EXPECT_EQ(read_text(target / "Meshes/a.nif"), "original");

  request.overwrite = true;
  static_cast<void>(fo4::mod::deploy_mod_project(request));
  EXPECT_EQ(read_text(target / "Meshes/a.nif"), "mesh");
  request.overwrite = false;
  static_cast<void>(fo4::mod::deploy_mod_project(request));
  static_cast<void>(fo4::mod::undeploy_mod_project(request));
  EXPECT_EQ(read_text(target / "Meshes/a.nif"), "original");
  EXPECT_FALSE(std::filesystem::exists(target / "Example.esp"));
}

TEST(ModProject, UndeployKeepsAFileChangedSinceDeploy) {
  fo4::test::TempDataDir scratch;
  const auto root = scratch.path() / "mod";
  const auto target = scratch.path() / "target";
  auto request = create_project(root);
  request.target = target;
  static_cast<void>(fo4::mod::build_mod_project(request));
  static_cast<void>(fo4::mod::pack_mod_project(request));
  static_cast<void>(fo4::mod::deploy_mod_project(request));
  write_text(target / "Meshes/a.nif", "edited by the user");
  static_cast<void>(fo4::mod::undeploy_mod_project(request));
  EXPECT_EQ(read_text(target / "Meshes/a.nif"), "edited by the user");
  EXPECT_FALSE(std::filesystem::exists(target / "Example.esp"));
}

TEST(ModProject, UndeployRestoresAReplacedFileTheUserDeletedAndKeepsUnrelatedOnes) {
  fo4::test::TempDataDir scratch;
  const auto root = scratch.path() / "mod";
  const auto target = scratch.path() / "target";
  auto request = create_project(root);
  request.target = target;
  request.overwrite = true;
  write_text(target / "Meshes/a.nif", "original");
  write_text(target / "Meshes/other.nif", "unrelated");
  static_cast<void>(fo4::mod::build_mod_project(request));
  static_cast<void>(fo4::mod::pack_mod_project(request));
  static_cast<void>(fo4::mod::deploy_mod_project(request));
  std::filesystem::remove(target / "Meshes/a.nif");
  request.overwrite = false;
  EXPECT_THROW(static_cast<void>(fo4::mod::undeploy_mod_project(request)), std::invalid_argument);
  EXPECT_THROW(static_cast<void>(fo4::mod::deploy_mod_project(request)), std::invalid_argument);
  EXPECT_FALSE(std::filesystem::exists(target / "Meshes/a.nif"));
  EXPECT_TRUE(std::filesystem::exists(root / "deploy.json"));
  request.overwrite = true;
  static_cast<void>(fo4::mod::undeploy_mod_project(request));
  EXPECT_EQ(read_text(target / "Meshes/a.nif"), "original");
  EXPECT_EQ(read_text(target / "Meshes/other.nif"), "unrelated");
  EXPECT_FALSE(std::filesystem::exists(target / "Example.esp"));
  EXPECT_FALSE(std::filesystem::exists(root / "deploy-backup"));
}

TEST(ModProject, FailedRedeploySaysTheModIsNoLongerDeployed) {
  fo4::test::TempDataDir scratch;
  const auto root = scratch.path() / "mod";
  const auto target = scratch.path() / "target";
  auto request = create_project(root);
  request.target = target;
  static_cast<void>(fo4::mod::build_mod_project(request));
  static_cast<void>(fo4::mod::pack_mod_project(request));
  static_cast<void>(fo4::mod::deploy_mod_project(request));
  write_text(root / "data/Textures/t.dds", "texture");
  static_cast<void>(fo4::mod::pack_mod_project(request));
  write_text(target / "Textures", "a file where a folder is needed");

  try {
    static_cast<void>(fo4::mod::deploy_mod_project(request));
    FAIL() << "the redeploy should fail";
  } catch (const std::runtime_error& error) {
    EXPECT_NE(std::string_view(error.what()).find("not deployed"), std::string_view::npos);
  }
  EXPECT_FALSE(std::filesystem::exists(root / "deploy.json"));
  EXPECT_FALSE(std::filesystem::exists(target / "Meshes/a.nif"));
}

TEST(ModProject, DeployEnablesThePluginOnlyWhenAskedAndUndeployRevertsIt) {
  fo4::test::TempDataDir scratch;
  const auto root = scratch.path() / "mod";
  const auto list = scratch.path() / "plugins.txt";
  const std::string original = "# keep this comment\r\n*Other.esp\r\nSecond.esp";
  write_text(list, original);
  auto request = create_project(root);
  request.target = scratch.path() / "target";
  request.plugins_list = list;
  static_cast<void>(fo4::mod::build_mod_project(request));
  static_cast<void>(fo4::mod::pack_mod_project(request));

  static_cast<void>(fo4::mod::deploy_mod_project(request));
  EXPECT_EQ(read_text(list), original);

  request.enable = true;
  static_cast<void>(fo4::mod::deploy_mod_project(request));
  static_cast<void>(fo4::mod::deploy_mod_project(request));
  EXPECT_EQ(read_text(list), original + "\r\n*Example.esp\r\n");

  write_text(list, read_text(list) + "*Later.esp\r\n");
  static_cast<void>(fo4::mod::undeploy_mod_project(request));
  EXPECT_EQ(read_text(list), original + "\r\n*Later.esp\r\n");
}

TEST(ModProject, UndeployUnchecksAnEntryThatDeployChecked) {
  fo4::test::TempDataDir scratch;
  const auto root = scratch.path() / "mod";
  const auto list = scratch.path() / "plugins.txt";
  write_text(list, "example.esp\r\n*Other.esp\r\n");
  auto request = create_project(root);
  request.target = scratch.path() / "target";
  request.plugins_list = list;
  request.enable = true;
  static_cast<void>(fo4::mod::build_mod_project(request));
  static_cast<void>(fo4::mod::pack_mod_project(request));
  static_cast<void>(fo4::mod::deploy_mod_project(request));
  EXPECT_EQ(read_text(list), "*example.esp\r\n*Other.esp\r\n");
  static_cast<void>(fo4::mod::undeploy_mod_project(request));
  EXPECT_EQ(read_text(list), "example.esp\r\n*Other.esp\r\n");
}

TEST(ModProject, PrepareScriptsListsSourcesAndRemovesStaleOutput) {
  fo4::test::TempDataDir scratch;
  const auto root = scratch.path() / "mod";
  auto request = create_project(root);
  write_text(root / "scripts/Example/Quest.psc", "Scriptname Example:Quest\n");
  write_text(root / "build/compiled/Scripts/Old.pex", "stale");
  const auto report = fo4::mod::prepare_mod_scripts(request);
  ASSERT_EQ(report.scripts.size(), 1u);
  EXPECT_EQ(report.scripts.front(), "Example/Quest.psc");
  EXPECT_FALSE(std::filesystem::exists(root / "build/compiled/Scripts/Old.pex"));
}

}  // namespace sec_test_mod_project
