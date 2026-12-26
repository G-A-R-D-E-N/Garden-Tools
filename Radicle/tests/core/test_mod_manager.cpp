#include "fo4/mods/ck_jobs.hpp"
#include "fo4/mods/fomod_install.hpp"
#include "fo4/mods/mod_manager.hpp"
#include "fo4/mods/mod_tools.hpp"

#include "support/temp_dir.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <fstream>
#include <iterator>
#include <stdexcept>
#include <string>

namespace {

namespace fs = std::filesystem;
namespace mods = fo4::mods;

void put(const fs::path& path, const std::string& text) {
  fs::create_directories(path.parent_path());
  std::ofstream out{path, std::ios::binary | std::ios::trunc};
  out << text;
}

std::string get(const fs::path& path) {
  std::ifstream in{path, std::ios::binary};
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

struct Fixture {
  fo4::test::TempDir temp{"radicle_mods"};
  fs::path game = temp.path / "game";
  fs::path instance = temp.path / "instance";
  fs::path plugin_list = temp.path / "Plugins.txt";

  Fixture() {
    put(game / "Data" / "textures" / "a.dds", "vanilla");
    mods::create_instance(instance, game, plugin_list);
  }

  void install(const std::string& name, const fs::path& source) {
    mods::install_mod(instance, {source, name, "", false, false});
    mods::set_mod_enabled(instance, "Default", name, true);
  }

  // The later install sits on top of the mod list, so High wins over Low.
  void install_pair() {
    put(temp.path / "low" / "textures" / "a.dds", "low");
    put(temp.path / "low" / "textures" / "low.dds", "low only");
    put(temp.path / "high" / "textures" / "a.dds", "high");
    put(temp.path / "high" / "High.esp", "plugin");
    install("Low", temp.path / "low");
    install("High", temp.path / "high");
  }

  mods::DeployRequest request(bool copy_only) const { return {"Default", copy_only, true, plugin_list}; }
};

// Detects: a deploy that lets the lower priority mod win, or an undeploy that loses the replaced game file or list.
TEST(ModManager, DeployAppliesPriorityAndUndeployRestoresTheGame) {
  Fixture setup;
  setup.install_pair();
  put(setup.plugin_list, "*Gone.esp\r\n");

  const auto report = mods::deploy(setup.instance, setup.request(false));
  EXPECT_EQ(report.replaced, 1u);
  EXPECT_EQ(report.linked + report.copied, 3u);
  EXPECT_EQ(get(setup.game / "Data" / "textures" / "a.dds"), "high");
  EXPECT_EQ(get(setup.game / "Data" / "textures" / "low.dds"), "low only");
  EXPECT_NE(get(setup.plugin_list).find("*High.esp"), std::string::npos);
  EXPECT_THROW(mods::deploy(setup.instance, setup.request(false)), std::invalid_argument);
  EXPECT_THROW(mods::remove_mod(setup.instance, "High"), std::invalid_argument);

  const auto undone = mods::undeploy(setup.instance);
  EXPECT_EQ(undone.restored, 1u);
  EXPECT_EQ(undone.moved_to_overwrite, 0u);
  EXPECT_EQ(get(setup.game / "Data" / "textures" / "a.dds"), "vanilla");
  EXPECT_FALSE(fs::exists(setup.game / "Data" / "textures" / "low.dds"));
  EXPECT_FALSE(fs::exists(setup.game / "Data" / "High.esp"));
  EXPECT_EQ(get(setup.plugin_list), "*Gone.esp\r\n");
  EXPECT_FALSE(mods::read_instance(setup.instance).deployed_profile.has_value());
}

// Detects: a hard link that lets a Creation Kit write to a deployed file change the installed mod as well.
TEST(ModManager, HardLinkDeployCopiesTheFilesTheCreationKitRewrites) {
  Fixture setup;
  setup.install_pair();
  put(setup.temp.path / "previs" / "Meshes" / "PreCombined" / "High.esp" / "a.nif", "combined");
  put(setup.temp.path / "previs" / "Vis" / "High.esp" / "a.uvd", "visibility");
  setup.install("Previs", setup.temp.path / "previs");

  const auto report = mods::deploy(setup.instance, setup.request(false));
  EXPECT_EQ(report.linked, 2u);
  EXPECT_EQ(report.copied, 3u);
  const auto data = setup.game / "Data";
  put(data / "High.esp", "saved by the Creation Kit");
  put(data / "Meshes" / "PreCombined" / "High.esp" / "a.nif", "rebuilt");
  put(data / "Vis" / "High.esp" / "a.uvd", "rebuilt");

  const auto mods_dir = setup.instance / "mods";
  EXPECT_EQ(get(mods_dir / "High" / "High.esp"), "plugin");
  EXPECT_EQ(get(mods_dir / "Previs" / "Meshes" / "PreCombined" / "High.esp" / "a.nif"), "combined");
  EXPECT_EQ(get(mods_dir / "Previs" / "Vis" / "High.esp" / "a.uvd"), "visibility");
  EXPECT_EQ(mods::undeploy(setup.instance).moved_to_overwrite, 3u);
  EXPECT_EQ(get(setup.instance / "overwrite" / "High.esp"), "saved by the Creation Kit");
}

// Detects: an undeploy that deletes a file the game or a tool rewrote while the mods were deployed.
TEST(ModManager, UndeployKeepsRewrittenFilesInOverwrite) {
  Fixture setup;
  setup.install_pair();
  mods::deploy(setup.instance, setup.request(true));
  const auto changed = setup.game / "Data" / "textures" / "low.dds";
  fs::remove(changed);
  put(changed, "rewritten by the game");

  const auto report = mods::undeploy(setup.instance);
  EXPECT_EQ(report.moved_to_overwrite, 1u);
  EXPECT_EQ(get(setup.instance / "overwrite" / "textures" / "low.dds"), "rewritten by the game");
  EXPECT_FALSE(fs::exists(changed));
}

// Detects: a deploy that drops a plugin the player already had active in the game's own list.
TEST(ModManager, DeployKeepsPluginsAlreadyActiveInTheGame) {
  Fixture setup;
  setup.install_pair();
  put(setup.game / "Data" / "Mine.esp", "plugin");
  put(setup.plugin_list, "*Mine.esp\r\n");

  mods::deploy(setup.instance, setup.request(true));
  const auto listed = get(setup.plugin_list);
  EXPECT_LT(listed.find("*Mine.esp"), listed.find("*High.esp"));
  mods::undeploy(setup.instance);
}

// Detects: a second Creation Kit session whose newest plugin lands under another name and the older one is deployed.
TEST(ModManager, UndeployGivesTheNewestFileItsRealNameInOverwrite) {
  Fixture setup;
  setup.install_pair();
  const auto plugin = setup.game / "Data" / "High.esp";
  mods::deploy(setup.instance, setup.request(true));
  put(plugin, "first session");
  mods::undeploy(setup.instance);
  mods::deploy(setup.instance, setup.request(true));
  put(plugin, "the second session");

  const auto report = mods::undeploy(setup.instance);
  const auto overwrite = setup.instance / "overwrite";
  EXPECT_EQ(get(overwrite / "High.esp"), "the second session");
  EXPECT_FALSE(fs::exists(overwrite / "High.esp.changed"));
  EXPECT_EQ(get(setup.instance / "overwrite-replaced" / "High.esp"), "first session");
  EXPECT_FALSE(report.warnings.empty());
}

// Detects: an undeploy that follows a damaged record, or a changed game folder, to files outside the deployment.
TEST(ModManager, UndeployRefusesPathsOutsideTheDeployedGameFolder) {
  Fixture setup;
  setup.install_pair();
  mods::deploy(setup.instance, setup.request(true));
  put(setup.temp.path / "outside.txt", "mine");
  const auto record = setup.instance / "fo4ide-deploy.json";
  const auto written = get(record);
  auto damaged = written;
  const std::string listed = "\"path\": \"textures/low.dds\"";
  ASSERT_NE(damaged.find(listed), std::string::npos);
  damaged.replace(damaged.find(listed), listed.size(), "\"path\": \"../../outside.txt\"");
  put(record, damaged);

  EXPECT_THROW(mods::undeploy(setup.instance), std::runtime_error);
  EXPECT_EQ(get(setup.temp.path / "outside.txt"), "mine");
  EXPECT_EQ(get(setup.game / "Data" / "textures" / "a.dds"), "high");

  put(record, written);
  put(setup.temp.path / "other" / "Data" / "keep.txt", "x");
  const auto ini = setup.instance / "ModOrganizer.ini";
  const auto settings = get(ini);
  auto moved = settings;
  const auto game = "gamePath=" + setup.game.generic_string();
  ASSERT_NE(moved.find(game), std::string::npos);
  moved.replace(moved.find(game), game.size(), "gamePath=" + (setup.temp.path / "other").generic_string());
  put(ini, moved);
  EXPECT_THROW(mods::undeploy(setup.instance), std::runtime_error);

  put(ini, settings);
  EXPECT_NO_THROW(mods::undeploy(setup.instance));
  EXPECT_EQ(get(setup.game / "Data" / "textures" / "a.dds"), "vanilla");
}

// Detects: a second instance deploying over the first one's files, which neither could then undo.
TEST(ModManager, OnlyOneInstanceDeploysIntoAGameFolder) {
  Fixture setup;
  setup.install_pair();
  const auto second = setup.temp.path / "second";
  mods::create_instance(second, setup.game, setup.plugin_list);
  mods::deploy(setup.instance, setup.request(true));

  EXPECT_THROW(mods::deploy(second, setup.request(true)), std::invalid_argument);
  mods::undeploy(setup.instance);
  EXPECT_NO_THROW(mods::deploy(second, setup.request(true)));
  mods::undeploy(second);
}

// Detects: an undeploy that deletes a plugin list the user edited after deploying.
TEST(ModManager, UndeployKeepsAPluginListChangedAfterDeploying) {
  Fixture setup;
  setup.install_pair();
  mods::deploy(setup.instance, setup.request(true));
  mods::undeploy(setup.instance);
  EXPECT_FALSE(fs::exists(setup.plugin_list));

  mods::deploy(setup.instance, setup.request(true));
  put(setup.plugin_list, "*Mine.esp\r\n");
  const auto report = mods::undeploy(setup.instance);
  EXPECT_EQ(get(setup.plugin_list), "*Mine.esp\r\n");
  EXPECT_FALSE(report.warnings.empty());
}

// Detects: a read-only plugin list that is written anyway, or that leaves the mods deployed for good.
TEST(ModManager, AReadOnlyPluginListDoesNotBlockDeployOrUndeploy) {
  Fixture setup;
  setup.install_pair();
  put(setup.plugin_list, "*Gone.esp\r\n");
  const auto writable = fs::perms::owner_write | fs::perms::group_write | fs::perms::others_write;

  fs::permissions(setup.plugin_list, writable, fs::perm_options::remove);
  const auto report = mods::deploy(setup.instance, setup.request(true));
  EXPECT_TRUE(std::any_of(report.warnings.begin(), report.warnings.end(),
                          [](const std::string& warning) { return warning.find("read-only") != std::string::npos; }));
  EXPECT_EQ(get(setup.plugin_list), "*Gone.esp\r\n");
  EXPECT_NO_THROW(mods::undeploy(setup.instance));

  fs::permissions(setup.plugin_list, fs::perms::owner_write, fs::perm_options::add);
  mods::deploy(setup.instance, setup.request(true));
  fs::permissions(setup.plugin_list, writable, fs::perm_options::remove);
  EXPECT_NO_THROW(mods::undeploy(setup.instance));
  EXPECT_FALSE(mods::read_instance(setup.instance).deployed_profile.has_value());
  EXPECT_EQ(get(setup.game / "Data" / "textures" / "a.dds"), "vanilla");
  fs::permissions(setup.plugin_list, fs::perms::owner_write, fs::perm_options::add);
}

// Detects: a replace interrupted between its renames losing the installed mod on the next attempt.
TEST(ModManager, AnInterruptedReplaceBringsTheOldModBack) {
  Fixture setup;
  setup.install_pair();
  const auto installed = setup.instance / "mods";
  fs::rename(installed / "Low", installed / ".Low.replaced");

  EXPECT_THROW(mods::install_mod(setup.instance, {setup.temp.path / "low", "Low", "", false, false}),
               std::invalid_argument);
  EXPECT_EQ(get(installed / "Low" / "textures" / "a.dds"), "low");
}

#ifdef _WIN32
// Detects: a replace that destroys the installed mod when the new files cannot take its place.
TEST(ModManager, AFailedReplaceKeepsTheInstalledMod) {
  Fixture setup;
  put(setup.temp.path / "old" / "textures" / "a.dds", "old");
  put(setup.temp.path / "old" / "textures" / "z.dds", "old too");
  put(setup.temp.path / "new" / "textures" / "n.dds", "new");
  setup.install("Mod", setup.temp.path / "old");
  const auto installed = setup.instance / "mods" / "Mod" / "textures";
  const mods::InstallRequest replace{setup.temp.path / "new", "Mod", "", true, false};
  {
    const std::ifstream held{installed / "z.dds"};
    ASSERT_TRUE(held.is_open());
    EXPECT_ANY_THROW(mods::install_mod(setup.instance, replace));
  }
  EXPECT_EQ(get(installed / "a.dds"), "old");
  EXPECT_EQ(get(installed / "z.dds"), "old too");
  EXPECT_FALSE(fs::exists(setup.instance / "mods" / ".Mod.installing"));

  mods::install_mod(setup.instance, replace);
  EXPECT_EQ(get(installed / "n.dds"), "new");
  EXPECT_FALSE(fs::exists(installed / "a.dds"));
  EXPECT_FALSE(fs::exists(setup.instance / "mods" / ".Mod.replaced"));
}

// Detects: a rollback that treats a game file it could not move as a changed file and takes it into overwrite.
TEST(ModManager, AGameFileThatCannotBeMovedStaysWhereItIs) {
  Fixture setup;
  setup.install_pair();
  const auto original = setup.game / "Data" / "textures" / "a.dds";
  {
    const std::ifstream held{original};
    ASSERT_TRUE(held.is_open());
    EXPECT_THROW(mods::deploy(setup.instance, setup.request(true)), std::runtime_error);
  }
  EXPECT_EQ(get(original), "vanilla");
  EXPECT_FALSE(fs::exists(setup.instance / "overwrite" / "textures" / "a.dds"));
  EXPECT_FALSE(fs::exists(setup.instance / "deploy-backup" / "textures" / "a.dds"));
  EXPECT_FALSE(mods::read_instance(setup.instance).deployed_profile.has_value());
}
#endif

// Detects: a mod archive whose Data wrapper is installed as-is, or a FOMOD mod installed with every option at once.
TEST(ModManager, InstallFindsTheDataRootAndRefusesUnrunInstallers) {
  Fixture setup;
  put(setup.temp.path / "wrapped" / "Wrapper" / "Data" / "meshes" / "m.nif", "mesh");
  const auto installed = mods::install_mod(setup.instance, {setup.temp.path / "wrapped", "Wrapped", "", false, false});
  EXPECT_EQ(installed.files, 1u);
  EXPECT_TRUE(fs::is_regular_file(setup.instance / "mods" / "Wrapped" / "meshes" / "m.nif"));

  put(setup.temp.path / "fomod_mod" / "fomod" / "ModuleConfig.xml", "<config/>");
  put(setup.temp.path / "fomod_mod" / "00 Core" / "core.esp", "plugin");
  EXPECT_THROW(mods::install_mod(setup.instance, {setup.temp.path / "fomod_mod", "Choices", "", false, false}),
               std::invalid_argument);
  EXPECT_THROW(mods::install_mod(setup.instance, {setup.temp.path / "fomod_mod", "Choices", "..", false, false}),
               std::invalid_argument);
  put(setup.temp.path / "elsewhere" / "core.esp", "plugin");
  const auto outside = "/" + (setup.temp.path / "elsewhere").relative_path().generic_string();
  EXPECT_THROW(mods::install_mod(setup.instance, {setup.temp.path / "fomod_mod", "Stolen", outside, false, false}),
               std::invalid_argument);
  mods::install_mod(setup.instance, {setup.temp.path / "fomod_mod", "Choices", "00 Core", false, false});
  EXPECT_TRUE(fs::is_regular_file(setup.instance / "mods" / "Choices" / "core.esp"));
}

// Detects: an archive list that includes plugins or settings files, or writes paths the archiver cannot resolve.
TEST(ModTools, ArchlistNamesOnlyPackableDataPaths) {
  fo4::test::TempDir temp{"radicle_archlist"};
  put(temp.path / "mod" / "textures" / "a.dds", "x");
  put(temp.path / "mod" / "Mod.esp", "x");
  put(temp.path / "mod" / "meta.ini", "x");
  EXPECT_EQ(mods::write_archlist(temp.path / "mod", temp.path / "out.achlist"), 1u);
  EXPECT_EQ(get(temp.path / "out.achlist"), "[\r\n\t\"Data\\\\textures\\\\a.dds\"\r\n]\r\n");
}

// Detects: textures packed into the general archive, or a second archive built over one a mod already ships.
TEST(ModTools, MassPackScanSeparatesTexturesAndSkipsPackedMods) {
  fo4::test::TempDir temp{"radicle_masspack"};
  put(temp.path / "Loose" / "Loose.esp", "x");
  put(temp.path / "Loose" / "textures" / "a.dds", "x");
  put(temp.path / "Loose" / "meshes" / "a.nif", "x");
  put(temp.path / "Loose" / "f4se" / "plugins" / "a.dll", "x");
  put(temp.path / "Packed" / "Packed.esp", "x");
  put(temp.path / "Packed" / "Packed - Main.ba2", "x");
  put(temp.path / "Packed" / "meshes" / "b.nif", "x");

  const auto found = mods::scan_mass_pack(temp.path);
  ASSERT_EQ(found.size(), 2u);
  EXPECT_EQ(found[0].stem, "Loose");
  EXPECT_EQ(found[0].textures, std::vector<std::string>{"textures/a.dds"});
  EXPECT_EQ(found[0].general, std::vector<std::string>{"meshes/a.nif"});
  EXPECT_TRUE(found[0].skip_reason.empty());
  EXPECT_FALSE(found[1].skip_reason.empty());

  EXPECT_THROW(mods::set_aside(found[0].root, {"../Packed/Packed.esp"}, temp.path / "aside"), std::invalid_argument);
  EXPECT_EQ(mods::set_aside(found[0].root, found[0].general, temp.path / "aside"), 1u);
  EXPECT_TRUE(fs::is_regular_file(temp.path / "aside" / "meshes" / "a.nif"));
}

// Detects: a Creation Kit run started for a plugin outside Data, or without the executable it needs.
TEST(CkJobs, PlanChecksTheGameFolderBeforeBuildingArguments) {
  fo4::test::TempDir temp{"radicle_ck"};
  put(temp.path / "Data" / "My.esp", "x");
  const mods::CkRequest request{temp.path, "build-cdx", "My.esp", {}};
  EXPECT_THROW(mods::plan_ck_job(request), std::invalid_argument);
  put(temp.path / "CreationKit.exe", "x");
  const auto plan = mods::plan_ck_job(request);
  EXPECT_EQ(plan.args, std::vector<std::string>{"-BuildCDX:My.esp"});
  ASSERT_EQ(plan.expected_outputs.size(), 1u);
  EXPECT_EQ(plan.expected_outputs[0].filename(), "My.cdx");
  EXPECT_THROW(mods::plan_ck_job({temp.path, "build-cdx", "../My.esp", {}}), std::invalid_argument);
  EXPECT_THROW(mods::plan_ck_job({temp.path, "previs", "Missing.esp", {}}), std::invalid_argument);
}

// Detects: a Creation Kit job whose deleted or rewritten files cannot be brought back.
TEST(CkJobs, BackupCoversEveryFileTheJobMayRewriteAndRestoreBringsThemBack) {
  fo4::test::TempDir temp{"radicle_ck_backup"};
  const auto data = temp.path / "Data";
  put(data / "My.esp", "plugin");
  put(data / "My - Geometry.psg", "psg");
  put(data / "Meshes" / "PreCombined" / "My.esp" / "old.nif", "old");
  put(data / "Vis" / "My.esp" / "old.uvd", "uvd");

  const auto backup = mods::backup_ck_job({temp.path, "precombined", "My.esp", {}});
  EXPECT_EQ(backup.files, 4u);

  put(data / "My.esp", "rewritten");
  fs::remove_all(data / "Meshes" / "PreCombined");
  put(data / "Meshes" / "PreCombined" / "My.esp" / "new.nif", "new");
  put(data / "CombinedObjects.esp", "generated");

  const auto restored = mods::restore_ck_backup(temp.path);
  EXPECT_EQ(restored.folder, backup.folder);
  EXPECT_EQ(restored.restored, 4u);
  EXPECT_EQ(restored.moved, 2u);
  EXPECT_EQ(get(data / "My.esp"), "plugin");
  EXPECT_EQ(get(data / "Meshes" / "PreCombined" / "My.esp" / "old.nif"), "old");
  EXPECT_FALSE(fs::exists(data / "CombinedObjects.esp"));
  EXPECT_EQ(get(backup.folder / "created" / "data" / "CombinedObjects.esp"), "generated");
  EXPECT_EQ(get(backup.folder / "replaced" / "data" / "My.esp"), "rewritten");
  EXPECT_THROW(mods::backup_ck_job({temp.path, "precombined", "../My.esp", {}}), std::invalid_argument);
}

// Detects: a default restore that picks an older backup because its job name sorts later.
TEST(CkJobs, RestoreWithoutAFolderTakesTheLatestBackupOfAnyJob) {
  fo4::test::TempDir temp{"radicle_ck_latest"};
  put(temp.path / "Data" / "My.esp", "plugin");
  mods::backup_ck_job({temp.path, "previs", "My.esp", {}});
  const auto latest = mods::backup_ck_job({temp.path, "build-cdx", "My.esp", {}});

  EXPECT_EQ(mods::restore_ck_backup(temp.path).folder, latest.folder);
}

// Detects: an AnimTextData backup that takes in, and a restore that moves away, files the job never wrote.
TEST(CkJobs, AnimTextDataOutputNeedsItsOwnFolder) {
  fo4::test::TempDir temp{"radicle_ck_anim"};
  put(temp.path / "CreationKit.exe", "x");
  put(temp.path / "Data" / "My.esp", "plugin");
  const auto output = temp.path / "output";
  put(output / "mine.txt", "mine");
  const mods::CkRequest request{temp.path, "animdata", "My.esp", output};

  EXPECT_THROW(mods::plan_ck_job(request), std::invalid_argument);
  EXPECT_THROW(mods::backup_ck_job(request), std::invalid_argument);
  EXPECT_EQ(get(output / "mine.txt"), "mine");

  fs::remove(output / "mine.txt");
  mods::backup_ck_job(request);
  put(output / "written.txt", "generated");
  EXPECT_NO_THROW(mods::plan_ck_job(request));
  EXPECT_EQ(mods::restore_ck_backup(temp.path).moved, 1u);
  EXPECT_FALSE(fs::exists(output / "written.txt"));
}

// Detects: a FOMOD wizard that installs an unchosen option, ignores flags and priority, or accepts an empty forced
// choice.
TEST(ModManager, FomodInstallFollowsChoicesFlagsAndPriority) {
  Fixture setup;
  const auto mod = setup.temp.path / "fomod_mod";
  put(mod / "fomod" / "ModuleConfig.xml",
      "<config><moduleName>Pick</moduleName><installSteps><installStep name=\"One\"><optionalFileGroups>"
      "<group name=\"Colour\" type=\"SelectExactlyOne\"><plugins>"
      "<plugin name=\"Red\"><files><file source=\"red.dds\" destination=\"textures\\paint.dds\"/></files>"
      "<conditionFlags><flag name=\"colour\">red</flag></conditionFlags>"
      "<typeDescriptor><type name=\"Recommended\"/></typeDescriptor></plugin>"
      "<plugin name=\"Blue\"><files><file source=\"blue.dds\" destination=\"textures\\paint.dds\"/></files>"
      "<conditionFlags><flag name=\"colour\">blue</flag></conditionFlags>"
      "<typeDescriptor><type name=\"Optional\"/></typeDescriptor></plugin>"
      "</plugins></group></optionalFileGroups></installStep></installSteps>"
      "<conditionalFileInstalls><patterns><pattern><dependencies><flagDependency flag=\"colour\" value=\"blue\"/>"
      "</dependencies><files><file source=\"extra.dds\" destination=\"textures\\extra.dds\"/></files>"
      "</pattern></patterns></conditionalFileInstalls></config>");
  put(mod / "red.dds", "red");
  put(mod / "blue.dds", "blue");
  put(mod / "extra.dds", "extra");

  const auto first = mods::plan_fomod(setup.instance, "Default", mod, {});
  ASSERT_EQ(first.steps.size(), 1u);
  EXPECT_TRUE(first.steps[0].groups[0].options[0].selected);
  EXPECT_EQ(first.files.size(), 1u);
  EXPECT_FALSE(mods::plan_fomod(setup.instance, "Default", mod, {{0, 0, {}}}).errors.empty());

  const auto result = mods::install_fomod(setup.instance, "Default", {mod, "Painted", "", false, false}, {{0, 0, {1}}});

  EXPECT_EQ(result.files, 2u);
  const auto installed = setup.instance / "mods" / "Painted" / "textures";
  EXPECT_EQ(get(installed / "paint.dds"), "blue");
  EXPECT_EQ(get(installed / "extra.dds"), "extra");
}

// Detects: a virtual mapping that lets a lower priority mod win, loses new game files or touches the game's own list.
TEST(ModManager, TheVirtualMappingLinksByPriorityAndKeepsTheGameListUntouched) {
  Fixture setup;
  setup.install_pair();
  put(setup.game / "Fallout4.exe", "exe");
  put(setup.plugin_list, "*Gone.esp\r\n");

  const auto plan = mods::plan_vfs(setup.instance, "Default", setup.plugin_list);

  ASSERT_EQ(plan.links.size(), 4u);
  EXPECT_EQ(plan.links[0].source.filename(), "Low");
  EXPECT_EQ(plan.links[1].source.filename(), "High");
  EXPECT_TRUE(plan.links[2].create_target);
  EXPECT_FALSE(plan.links[3].directory);
  EXPECT_EQ(plan.links[3].destination, setup.plugin_list);
  EXPECT_EQ(get(setup.plugin_list), "*Gone.esp\r\n");
  EXPECT_NE(get(plan.links[3].source).find("*High.esp"), std::string::npos);
  EXPECT_EQ(get(setup.game / "Data" / "textures" / "a.dds"), "vanilla");

  mods::deploy(setup.instance, setup.request(true));
  EXPECT_THROW(mods::plan_vfs(setup.instance, "Default", setup.plugin_list), std::invalid_argument);
}

// Detects: a new profile that forgets which plugins the game already had active, or in what order.
TEST(ModManager, NewProfilesStartFromTheGamesPluginList) {
  Fixture setup;
  put(setup.game / "Data" / "B.esp", "plugin");
  put(setup.game / "Data" / "A.esp", "plugin");
  put(setup.plugin_list, "*B.esp\r\nA.esp\r\n*Gone.esp\r\n");

  mods::create_profile(setup.instance, "Seeded", "", setup.plugin_list);
  const auto state = mods::read_instance(setup.instance, "Seeded");

  ASSERT_EQ(state.plugins.size(), 2u);
  EXPECT_EQ(state.plugins[0].name, "B.esp");
  EXPECT_TRUE(state.plugins[0].active);
  EXPECT_EQ(state.plugins[1].name, "A.esp");
  EXPECT_FALSE(state.plugins[1].active);
}

}  // namespace
