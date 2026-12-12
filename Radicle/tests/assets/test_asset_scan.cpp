#include "fo4/archive/asset_scan.hpp"
#include "fo4/hkx/animation_index.hpp"
#include "fo4/hkx/animation_sources.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "ba2_fixture.hpp"
#include "plugin_bytes.hpp"
#include "temp_data_dir.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <optional>
#include <string>
#include <string_view>
#include <vector>
#include "fo4/texture/dds.hpp"
#include "nif_build.hpp"
#include <array>
#include "fo4/asset_pipeline/asset_collect.hpp"
#include "fo4/asset_pipeline/script_assets.hpp"
#include "vmad_writer_fixture.hpp"
#include "fo4/archive/assets.hpp"
#include "material_file_builder.hpp"
#include "temp_dir.hpp"
#include "fo4/asset_pipeline/asset_optimize.hpp"
#include "fo4/nif/describe.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/texture/dds_mips.hpp"
#include <iterator>
#include <span>
#include <stdexcept>

namespace {

fo4::Subrecord path_subrecord(std::string_view signature, std::string_view path) {
  fo4::Subrecord subrecord;
  subrecord.signature = fo4::Signature::from_string(signature);
  for (const char ch : path) subrecord.data.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  subrecord.data.push_back(std::byte{0});
  return subrecord;
}

fo4::Record model_record() {
  fo4::Record record;
  record.header.signature = fo4::Signature::from_string("STAT");
  record.form_key = fo4::FormKey::parse("000800:Scan.esp");
  record.subrecords.push_back(path_subrecord("MODL", "Weapons\\gone.nif"));
  record.subrecords.push_back(path_subrecord("MODL", "Weapons\\gone.nif"));
  record.subrecords.push_back(path_subrecord("ICON", "Interface\\here.dds"));
  return record;
}

fo4::Plugin scan_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "STAT", 0);
  const auto record = fo4::test::begin_record(out, "STAT", 0, 0x000800);
  fo4::test::write_subrecord(out, "MODL", std::string_view{"Weapons\\gone.nif\0", 17});
  fo4::test::write_subrecord(out, "ICON", std::string_view{"Interface\\here.dds\0", 19});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Scan.esp");
}

// Detects: a Data-relative scan called every real model and icon missing, so paths must be rooted.
TEST(AssetScan, RecordAssetPathsCollectsModelAndIconOnce) {
  const auto paths = fo4::archive::record_asset_paths(model_record());
  ASSERT_EQ(paths.size(), 2u);
  EXPECT_EQ(paths[0], "meshes/weapons/gone.nif");
  EXPECT_EQ(paths[1], "textures/interface/here.dds");

  fo4::Record rooted;
  rooted.header.signature = fo4::Signature::from_string("STAT");
  rooted.form_key = fo4::FormKey::parse("000802:Scan.esp");
  rooted.subrecords.push_back(path_subrecord("MODL", "Meshes\\Weapons\\x.nif"));
  const auto rooted_paths = fo4::archive::record_asset_paths(rooted);
  ASSERT_EQ(rooted_paths.size(), 1u);
  EXPECT_EQ(rooted_paths[0], "meshes/weapons/x.nif");

  fo4::Record slashed;
  slashed.header.signature = fo4::Signature::from_string("STAT");
  slashed.form_key = fo4::FormKey::parse("000803:Scan.esp");
  slashed.subrecords.push_back(path_subrecord("MODL", "\\Meshes\\Weapons\\x.nif"));
  const auto slashed_paths = fo4::archive::record_asset_paths(slashed);
  ASSERT_EQ(slashed_paths.size(), 1u);
  EXPECT_EQ(slashed_paths[0], "meshes/weapons/x.nif");
}

TEST(AssetScan, EmptyAndUnterminatedPayloadsAreIgnored) {
  fo4::Record record;
  record.header.signature = fo4::Signature::from_string("STAT");
  record.form_key = fo4::FormKey::parse("000800:Scan.esp");
  fo4::Subrecord empty;
  empty.signature = fo4::Signature::from_string("MODL");
  empty.data.push_back(std::byte{0});
  record.subrecords.push_back(std::move(empty));
  fo4::Subrecord unterminated;
  unterminated.signature = fo4::Signature::from_string("ICON");
  unterminated.data = {std::byte{'x'}};
  record.subrecords.push_back(std::move(unterminated));
  fo4::Subrecord other;
  other.signature = fo4::Signature::from_string("EDID");
  other.data = {std::byte{'E'}, std::byte{0}};
  record.subrecords.push_back(std::move(other));
  EXPECT_TRUE(fo4::archive::record_asset_paths(record).empty());
}

TEST(AssetScan, FindMissingAssetsReportsAbsentOnly) {
  fo4::test::TempDataDir dir;
  dir.write("textures/interface/here.dds", {std::byte{0}}, 0);
  const std::vector<std::filesystem::path> roots{dir.path()};
  const std::vector<std::filesystem::path> no_archives{};
  const auto resolver = fo4::archive::AssetResolver::open_roots(roots, no_archives);
  const auto missing = fo4::archive::find_missing_assets(scan_plugin(), resolver);
  ASSERT_EQ(missing.size(), 1u);
  EXPECT_EQ(missing[0].record, fo4::FormKey::parse("000800:Scan.esp"));
  EXPECT_EQ(missing[0].path, "meshes/weapons/gone.nif");
}

// Detects: archive-only assets must be treated as present while genuinely absent paths remain reported.
TEST(AssetScan, FindMissingAssetsResolvesArchiveOnlyPaths) {
  fo4::test::TempDataDir dir;
  fo4::archive::Ba2GeneralArchive archive;
  archive.has_string_table = true;
  archive.entries.push_back(ba2_fixture::general("meshes\\weapons\\gone.nif", "archived model bytes"));
  const auto archive_path = dir.path() / "Assets.ba2";
  fo4::archive::write_ba2_general_file(archive, archive_path);

  const std::vector<std::filesystem::path> no_roots{};
  const std::vector<std::filesystem::path> archives{archive_path};
  const auto resolver = fo4::archive::AssetResolver::open_roots(no_roots, archives);
  const auto missing = fo4::archive::find_missing_assets(scan_plugin(), resolver);
  ASSERT_EQ(missing.size(), 1u);
  EXPECT_EQ(missing[0].record, fo4::FormKey::parse("000800:Scan.esp"));
  EXPECT_EQ(missing[0].path, "textures/interface/here.dds");
}

TEST(AssetScan, RecordAssetPathsSkipsArmorModelFormIds) {
  fo4::Record armor;
  armor.header.signature = fo4::Signature::from_string("ARMO");
  armor.form_key = fo4::FormKey::parse("000801:Scan.esp");
  fo4::Subrecord modl;
  modl.signature = fo4::Signature::from_string("MODL");
  modl.data = {std::byte{0x01}, std::byte{0x00}, std::byte{0x00}, std::byte{0x00}};
  armor.subrecords.push_back(modl);
  armor.subrecords.push_back(path_subrecord("MOD2", "Armor\\body.nif"));
  const auto paths = fo4::archive::record_asset_paths(armor);
  ASSERT_EQ(paths.size(), 1u);
  EXPECT_EQ(paths[0], "meshes/armor/body.nif");

  fo4::Record arma = armor;
  arma.header.signature = fo4::Signature::from_string("ARMA");
  EXPECT_EQ(fo4::archive::record_asset_paths(arma).size(), 1u);

  fo4::Record stature = armor;
  stature.header.signature = fo4::Signature::from_string("STAT");
  EXPECT_EQ(fo4::archive::record_asset_paths(stature).size(), 2u);
}

TEST(AssetScan, ArmorAddonFemaleModelsAreRootedAndScannedOnlyOnArma) {
  fo4::Record arma;
  arma.header.signature = fo4::Signature::from_string("ARMA");
  arma.form_key = fo4::FormKey::parse("000804:Scan.esp");
  arma.subrecords.push_back(path_subrecord("MOD3", "Armor\\female.nif"));
  arma.subrecords.push_back(path_subrecord("MOD5", "Armor\\fp_female.nif"));
  const auto paths = fo4::archive::record_asset_paths(arma);
  ASSERT_EQ(paths.size(), 2u);
  EXPECT_EQ(paths[0], "meshes/armor/female.nif");
  EXPECT_EQ(paths[1], "meshes/armor/fp_female.nif");

  fo4::Record stature = arma;
  stature.header.signature = fo4::Signature::from_string("STAT");
  EXPECT_TRUE(fo4::archive::record_asset_paths(stature).empty());
}

fo4::Plugin addon_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "ARMA", 0);
  const auto record = fo4::test::begin_record(out, "ARMA", 0, 0x000800);
  fo4::test::write_subrecord(out, "MOD3", std::string_view{"Armor\\female.nif\0", 17});
  fo4::test::write_subrecord(out, "MOD5", std::string_view{"Armor\\fp_female.nif\0", 20});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Scan.esp");
}

TEST(AssetScan, FindMissingAssetsReportsAbsentArmorAddonFemaleModels) {
  fo4::test::TempDataDir dir;
  const std::vector<std::filesystem::path> roots{dir.path()};
  const std::vector<std::filesystem::path> no_archives{};
  const auto resolver = fo4::archive::AssetResolver::open_roots(roots, no_archives);
  const auto missing = fo4::archive::find_missing_assets(addon_plugin(), resolver);
  ASSERT_EQ(missing.size(), 2u);
  EXPECT_EQ(missing[0].record, fo4::FormKey::parse("000800:Scan.esp"));
  EXPECT_EQ(missing[0].path, "meshes/armor/female.nif");
  EXPECT_EQ(missing[1].path, "meshes/armor/fp_female.nif");
}

fo4::Plugin bad_path_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(0);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "STAT", 0);
  const auto record = fo4::test::begin_record(out, "STAT", 0, 0x000800);
  fo4::test::write_subrecord(out, "MODL", std::string_view{"..\\evil.nif\0", 12});
  fo4::test::write_subrecord(out, "MODL", std::string_view{"Weapons\\gone.nif\0", 17});
  fo4::test::end_record(out, record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Scan.esp");
}

TEST(AssetScan, FindMissingAssetsSkipsPathsThatCannotNormalize) {
  fo4::test::TempDataDir dir;
  const std::vector<std::filesystem::path> roots{dir.path()};
  const std::vector<std::filesystem::path> no_archives{};
  const auto resolver = fo4::archive::AssetResolver::open_roots(roots, no_archives);
  const auto missing = fo4::archive::find_missing_assets(bad_path_plugin(), resolver);
  ASSERT_EQ(missing.size(), 1u);
  EXPECT_EQ(missing[0].path, "meshes/weapons/gone.nif");
}

TEST(AssetScan, FindMissingAssetsIsCleanWhenEverythingResolves) {
  fo4::test::TempDataDir dir;
  dir.write("meshes/weapons/gone.nif", {std::byte{0}}, 0);
  dir.write("textures/interface/here.dds", {std::byte{0}}, 0);
  const std::vector<std::filesystem::path> roots{dir.path()};
  const std::vector<std::filesystem::path> no_archives{};
  const auto resolver = fo4::archive::AssetResolver::open_roots(roots, no_archives);
  EXPECT_TRUE(fo4::archive::find_missing_assets(scan_plugin(), resolver).empty());
}

fo4::Record acti_record() {
  fo4::Record record;
  record.header.signature = fo4::Signature::from_string("ACTI");
  record.form_key = fo4::FormKey::parse("000800:Scan.esp");
  record.subrecords.push_back(path_subrecord("MODL", "Clutter\\Gone.NIF"));
  record.subrecords.push_back(path_subrecord("DMDL", "Clutter\\Gone.nif"));
  record.subrecords.push_back(path_subrecord("DMDL", "Clutter\\Broken.nif"));
  record.subrecords.push_back(path_subrecord("DMDL", "Clutter\\notes.txt"));
  record.subrecords.push_back(path_subrecord("EDID", "PlainEditorId"));
  return record;
}

TEST(AssetScan, SchemaAssetStringsKeepModelAndDestructionPathsOnce) {
  const auto paths = fo4::archive::record_schema_asset_strings(acti_record());
  ASSERT_EQ(paths.size(), 2u);
  EXPECT_NE(std::find(paths.begin(), paths.end(), "clutter/gone.nif"), paths.end());
  EXPECT_NE(std::find(paths.begin(), paths.end(), "clutter/broken.nif"), paths.end());
}

TEST(AssetScan, SchemaAssetStringsIgnoreMalformedPayloads) {
  fo4::Record record;
  record.header.signature = fo4::Signature::from_string("ACTI");
  record.form_key = fo4::FormKey::parse("000800:Scan.esp");
  fo4::Subrecord unterminated;
  unterminated.signature = fo4::Signature::from_string("MODL");
  for (const char ch : std::string_view{"a.nif"}) unterminated.data.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  record.subrecords.push_back(std::move(unterminated));
  record.subrecords.push_back(path_subrecord("DMDL", "b.nif"));
  const auto paths = fo4::archive::record_schema_asset_strings(record);
  ASSERT_EQ(paths.size(), 1u);
  EXPECT_EQ(paths[0], "b.nif");
}

fo4::Plugin owned_and_master_plugin() {
  fo4::test::ByteWriter out;
  const auto tes4 = fo4::test::begin_record(out, "TES4", 0, 0);
  fo4::test::ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(2);
  hedr.u32(0x900);
  fo4::test::write_subrecord(out, "HEDR", hedr.bytes);
  fo4::test::write_subrecord(out, "MAST", std::string_view{"Base.esm\0", 9});
  fo4::test::ByteWriter data;
  data.u32(0);
  data.u32(0);
  fo4::test::write_subrecord(out, "DATA", data.bytes);
  fo4::test::end_record(out, tes4);
  const auto group = fo4::test::begin_group(out, "ACTI", 0);
  const auto own = fo4::test::begin_record(out, "ACTI", 0, 0x01000800);
  fo4::test::write_subrecord(out, "MODL", std::string_view{"Clutter\\Own.nif\0", 16});
  fo4::test::end_record(out, own);
  const auto override_record = fo4::test::begin_record(out, "ACTI", 0, 0x00000801);
  fo4::test::write_subrecord(out, "MODL", std::string_view{"Clutter\\Inherited.nif\0", 22});
  fo4::test::end_record(out, override_record);
  fo4::test::end_group(out, group);
  return fo4::read_plugin(out.bytes, "Scan.esp");
}

TEST(AssetScan, CollectAssetReferencesCoversOnlyRecordsTheCallerOwns) {
  const auto plugin = owned_and_master_plugin();
  const auto references = fo4::archive::collect_asset_references(plugin);
  ASSERT_EQ(references.size(), 1u);
  EXPECT_EQ(references[0].path, "clutter/own.nif");
  EXPECT_EQ(references[0].record.local().value(), 0x800u);
}

TEST(AssetScan, AssetPathCandidatesAddTheExtensionRootOnlyWhenUnrooted) {
  using fo4::archive::asset_path_candidates;
  EXPECT_EQ(asset_path_candidates("Clutter/Rock.NIF"),
            (std::vector<std::string>{"clutter/rock.nif", "meshes/clutter/rock.nif"}));
  EXPECT_EQ(asset_path_candidates("Meshes\\Clutter\\Rock.nif"),
            (std::vector<std::string>{"meshes/clutter/rock.nif"}));
  EXPECT_EQ(asset_path_candidates("Data\\Textures\\a.dds"), (std::vector<std::string>{"textures/a.dds"}));
  EXPECT_EQ(asset_path_candidates("a.dds"), (std::vector<std::string>{"a.dds", "textures/a.dds"}));
  EXPECT_EQ(asset_path_candidates("x/a.bgsm").back(), "materials/x/a.bgsm");
  EXPECT_EQ(asset_path_candidates("Interface\\a.dds"),
            (std::vector<std::string>{"interface/a.dds", "textures/interface/a.dds"}));
  EXPECT_THROW(asset_path_candidates("..\\evil.nif"), fo4::archive::AssetPathError);
}

void put_file(const std::filesystem::path& file, std::string_view text = "x") {
  std::filesystem::create_directories(file.parent_path());
  std::ofstream out{file, std::ios::binary};
  out << text;
}

void put_ba2(const std::filesystem::path& file, const std::vector<std::string>& paths) {
  ba2_fixture::Ba2GeneralArchive archive;
  archive.has_string_table = true;
  for (const auto& path : paths) archive.entries.push_back(ba2_fixture::general(path, "ba2"));
  std::filesystem::create_directories(file.parent_path());
  fo4::archive::write_ba2_general_file(archive, file);
}

struct Mo2Tree {
  fo4::test::TempDataDir dir;

  explicit Mo2Tree(const std::string& modlist) {
    put_file(dir.path() / "ModOrganizer.ini",
             "selected_profile=Test\ngamePath=" + (dir.path() / "Game").string() + "\n");
    put_file(data() / "Fallout4.esm", "");
    put_file(dir.path() / "profiles" / "Test" / "modlist.txt", modlist);
    put_file(dir.path() / "profiles" / "Test" / "plugins.txt", "");
  }

  std::filesystem::path data() const { return dir.path() / "Game" / "Data"; }
  std::filesystem::path mod(const std::string& name) const { return dir.path() / "mods" / name; }
};

fo4::hkx::AnimationSources open_mo2(const Mo2Tree& tree, const std::string& profile = "") {
  fo4::hkx::AnimationSourceRequest request;
  request.mo2_instance = tree.dir.path();
  request.profile = profile;
  return fo4::hkx::open_animation_sources(request);
}

fo4::hkx::AnimationSources open_data(const std::filesystem::path& data) {
  fo4::hkx::AnimationSourceRequest request;
  request.data_dir = data;
  return fo4::hkx::open_animation_sources(request);
}

const fo4::hkx::AnimationIndexEntry* find_entry(const fo4::hkx::AnimationIndex& index, std::string_view path) {
  for (const auto& entry : index.entries) {
    if (entry.path == path) return &entry;
  }
  return nullptr;
}

std::vector<std::string> labels_of(const std::vector<fo4::hkx::AnimationProvider>& providers) {
  std::vector<std::string> labels;
  for (const auto& provider : providers) labels.push_back(provider.label);
  return labels;
}

constexpr std::string_view k_walk = "meshes/actors/character/animations/walk.hkx";

void layer_walk(const Mo2Tree& tree) {
  put_file(tree.data() / k_walk, "data");
  put_file(tree.mod("Low") / k_walk, "low");
  put_file(tree.mod("High") / k_walk, "high");
  put_file(tree.dir.path() / "overwrite" / k_walk, "overwrite!");
  put_file(tree.mod("Off") / k_walk, "off");
  put_file(tree.mod("Off") / "meshes/actors/ghost/animations/boo.hkx", "off");
  put_file(tree.mod("Low") / "meshes/actors/character/animations/dance.hkt", "low");
  put_ba2(tree.data() / "Base.ba2", {std::string(k_walk), "meshes/actors/wolf/animations/howl.hkx"});
  put_ba2(tree.mod("High") / "Pack.ba2", {std::string(k_walk)});
}

// Detects: the Data file beating the overwrite and mod files; roots must reach the resolver highest priority first.
TEST(AnimationIndex, Mo2WinnerIsOverwriteThenHighThenLowThenDataThenArchivesLastOpenedFirst) {
  Mo2Tree tree("+High\n+Low\n-Off\n+Tools_separator\n");
  layer_walk(tree);

  const auto sources = open_mo2(tree);
  const auto index = fo4::hkx::build_animation_index(sources.resolver);

  EXPECT_EQ(sources.manager, "mo2");
  EXPECT_EQ(sources.profile, "Test");
  const auto* walk = find_entry(index, k_walk);
  ASSERT_NE(walk, nullptr);
  EXPECT_EQ(walk->winner.label, "overwrite");
  EXPECT_FALSE(walk->winner.archive);
  EXPECT_EQ(walk->size, 10u);
  EXPECT_EQ(walk->winner.file, tree.dir.path() / "overwrite" / k_walk);
  EXPECT_EQ(labels_of(walk->shadowed),
            (std::vector<std::string>{"High", "Low", "Data", "Pack.ba2", "Base.ba2"}));
  EXPECT_EQ(labels_of(fo4::hkx::animation_index_sources(sources.resolver)),
            (std::vector<std::string>{"overwrite", "High", "Low", "Data", "Pack.ba2", "Base.ba2"}));
}

// Detects: a disabled mod, separator or dropped .hkt leaking into the index; each path must appear once, sorted.
TEST(AnimationIndex, DisabledModsAreExcludedAndEachPathAppearsOnceInSortedOrder) {
  Mo2Tree tree("+High\n+Low\n-Off\n+Tools_separator\n");
  layer_walk(tree);

  const auto sources = open_mo2(tree);
  const auto index = fo4::hkx::build_animation_index(sources.resolver);

  std::vector<std::string> paths;
  for (const auto& entry : index.entries) paths.push_back(entry.path);
  EXPECT_EQ(paths, (std::vector<std::string>{"meshes/actors/character/animations/dance.hkt",
                                             "meshes/actors/character/animations/walk.hkx",
                                             "meshes/actors/wolf/animations/howl.hkx"}));
}

// Detects: an archive-only file shown as loose; the provider must name the archive that supplies it.
TEST(AnimationIndex, ArchiveOnlyEntryNamesItsArchiveAsProvider) {
  Mo2Tree tree("+High\n+Low\n");
  layer_walk(tree);

  const auto sources = open_mo2(tree);
  const auto index = fo4::hkx::build_animation_index(sources.resolver);

  const auto* howl = find_entry(index, "meshes/actors/wolf/animations/howl.hkx");
  ASSERT_NE(howl, nullptr);
  EXPECT_TRUE(howl->winner.archive);
  EXPECT_EQ(howl->winner.label, "Base.ba2");
  EXPECT_TRUE(howl->shadowed.empty());
  EXPECT_EQ(howl->project, "wolf");
}

// Detects: the profile argument ignored; the requested profile must supply the modlist.
TEST(AnimationIndex, ExplicitProfileSelectsItsOwnModlist) {
  Mo2Tree tree("+High\n");
  put_file(tree.dir.path() / "profiles" / "Other" / "modlist.txt", "+Low\n");
  put_file(tree.dir.path() / "profiles" / "Other" / "plugins.txt", "");
  put_file(tree.mod("High") / "meshes/actors/character/animations/high_only.hkx");
  put_file(tree.mod("Low") / "meshes/actors/character/animations/low_only.hkx");

  const auto sources = open_mo2(tree, "Other");
  const auto index = fo4::hkx::build_animation_index(sources.resolver);

  EXPECT_EQ(sources.profile, "Other");
  EXPECT_NE(find_entry(index, "meshes/actors/character/animations/low_only.hkx"), nullptr);
  EXPECT_EQ(find_entry(index, "meshes/actors/character/animations/high_only.hkx"), nullptr);
}

// Detects: the absent overwrite folder reported as a problem; a missing enabled mod folder must be noted.
TEST(AnimationIndex, MissingEnabledModFolderIsNotedButAnAbsentOverwriteIsNot) {
  Mo2Tree tree("+Gone\n+Here\n");
  put_file(tree.mod("Here") / k_walk);

  const auto sources = open_mo2(tree);

  ASSERT_EQ(sources.notes.size(), 1u);
  EXPECT_NE(sources.notes[0].find("Gone"), std::string::npos);
}

// Detects: the base skeleton winning over a mod override; the match must follow the resolver winner.
TEST(AnimationIndex, SkeletonOverriddenByAModIsTheOneMatched) {
  Mo2Tree tree("+High\n");
  const std::string assets = "meshes/actors/character/characterassets/";
  put_file(tree.data() / k_walk);
  put_file(tree.data() / (assets + "skeleton.hkx"), "base");
  put_file(tree.data() / (assets + "skeleton.nif"));
  put_file(tree.data() / "meshes/actors/character/bodyparts/malebody.nif");
  put_file(tree.mod("High") / (assets + "skeleton.hkx"), "mod");

  const auto sources = open_mo2(tree);
  const auto index = fo4::hkx::build_animation_index(sources.resolver);
  const auto actor = fo4::hkx::resolve_animation_actor(index, k_walk);

  EXPECT_EQ(actor.actor_root, "meshes/actors/character");
  ASSERT_TRUE(actor.skeleton.has_value());
  EXPECT_EQ(*actor.skeleton, assets + "skeleton.hkx");
  ASSERT_TRUE(actor.skeleton_provider.has_value());
  EXPECT_EQ(actor.skeleton_provider->label, "High");
  ASSERT_TRUE(actor.skeleton_nif.has_value());
  EXPECT_EQ(*actor.skeleton_nif, assets + "skeleton.nif");
  ASSERT_TRUE(actor.skeleton_nif_provider.has_value());
  EXPECT_EQ(actor.skeleton_nif_provider->label, "Data");
  ASSERT_TRUE(actor.body.has_value());
  EXPECT_EQ(*actor.body, "meshes/actors/character/bodyparts/malebody.nif");
  EXPECT_EQ(actor.body_candidate_total, 1u);
}

// Detects: a guessed skeleton or body among several; ambiguity must pick none and an exact skeleton name must win.
TEST(AnimationIndex, AmbiguousSkeletonOrBodyPicksNoneAndExactSkeletonNameWins) {
  fo4::test::TempDataDir dir;
  const auto data = dir.path() / "Data";
  put_file(data / "meshes/actors/wolf/characterassets/skeleton_a.hkx");
  put_file(data / "meshes/actors/wolf/characterassets/skeleton_b.hkx");
  put_file(data / "meshes/actors/wolf/animations/howl.hkx");
  put_file(data / "meshes/actors/wolf/body1.nif");
  put_file(data / "meshes/actors/wolf/body2.nif");
  put_file(data / "meshes/actors/dog/characterassets/skeleton.hkx");
  put_file(data / "meshes/actors/dog/characterassets/skeleton_old.hkx");
  put_file(data / "meshes/actors/cat/animations/purr.hkx");

  const auto sources = open_data(data);
  const auto index = fo4::hkx::build_animation_index(sources.resolver);

  const auto wolf = fo4::hkx::resolve_animation_actor(index, "meshes/actors/wolf/animations/howl.hkx");
  EXPECT_FALSE(wolf.skeleton.has_value());
  EXPECT_EQ(wolf.skeleton_candidates.size(), 2u);
  EXPECT_FALSE(wolf.body.has_value());
  EXPECT_EQ(wolf.body_candidate_total, 2u);
  EXPECT_EQ(wolf.body_candidates.size(), 2u);
  EXPECT_EQ(wolf.notes.size(), 2u);

  const auto dog = fo4::hkx::resolve_animation_actor(index, "meshes/actors/dog/animations/x.hkx");
  ASSERT_TRUE(dog.skeleton.has_value());
  EXPECT_EQ(*dog.skeleton, "meshes/actors/dog/characterassets/skeleton.hkx");
  EXPECT_EQ(dog.skeleton_candidates.size(), 2u);

  const auto cat = fo4::hkx::resolve_animation_actor(index, "meshes/actors/cat/animations/purr.hkx");
  EXPECT_FALSE(cat.skeleton.has_value());
  EXPECT_FALSE(cat.body.has_value());
  EXPECT_EQ(cat.notes.size(), 2u);

  const auto outside = fo4::hkx::resolve_animation_actor(index, "meshes/other/x.hkx");
  EXPECT_TRUE(outside.actor_root.empty());
  EXPECT_EQ(outside.notes.size(), 1u);
}

// Detects: a non-MO2 folder reading as an unmodded game; it must be refused and name Vortex as unsupported.
TEST(AnimationSources, FolderWithoutModOrganizerIniIsRefusedAndNamesVortexAsUnsupported) {
  fo4::test::TempDataDir dir;
  put_file(dir.path() / "Data" / "Fallout4.esm", "");
  fo4::hkx::AnimationSourceRequest request;
  request.mo2_instance = dir.path();

  try {
    fo4::hkx::open_animation_sources(request);
    FAIL() << "expected AnimationSourceError";
  } catch (const fo4::hkx::AnimationSourceError& error) {
    EXPECT_NE(std::string(error.what()).find("Vortex"), std::string::npos);
  }
}

// Detects: a missing modlist.txt, bad profile name or missing Data folder giving an empty index; each must throw.
TEST(AnimationSources, MissingProfileModlistBadProfileNameAndMissingDataFolderAreRefused) {
  Mo2Tree tree("+High\n");
  for (const auto& escaped : {tree.dir.path() / "Test", tree.dir.path() / "profiles" / "a\\b"}) {
    put_file(escaped / "modlist.txt", "+High\n");
    put_file(escaped / "plugins.txt", "");
  }
  EXPECT_THROW(open_mo2(tree, "NoSuchProfile"), fo4::hkx::AnimationSourceError);
  EXPECT_THROW(open_mo2(tree, "../Test"), fo4::hkx::AnimationSourceError);
  EXPECT_THROW(open_mo2(tree, "a\\b"), fo4::hkx::AnimationSourceError);
  EXPECT_THROW(open_mo2(tree, "C:Test"), fo4::hkx::AnimationSourceError);
  Mo2Tree dotdot("+..\n");
  EXPECT_THROW(open_mo2(dotdot), fo4::hkx::AnimationSourceError);
  Mo2Tree separated("+a/b\n");
  EXPECT_THROW(open_mo2(separated), fo4::hkx::AnimationSourceError);
  Mo2Tree noPlugins("+High\n");
  std::filesystem::remove(noPlugins.dir.path() / "profiles" / "Test" / "plugins.txt");
  EXPECT_THROW(open_mo2(noPlugins), fo4::hkx::AnimationSourceError);

  fo4::test::TempDataDir dir;
  EXPECT_THROW(open_data(dir.path() / "NoData"), fo4::hkx::AnimationSourceError);
  EXPECT_THROW(open_data({}), fo4::hkx::AnimationSourceError);
}

// Detects: a silent Vortex deployment; the marker must set the manager and a note while plain Data must not.
TEST(AnimationSources, VortexMarkerInDataSetsManagerAndNoteWhilePlainDataDoesNot) {
  fo4::test::TempDataDir dir;
  const auto data = dir.path() / "Data";
  put_file(data / "meshes/actors/character/animations/walk.hkx");

  const auto plain = open_data(data);
  EXPECT_EQ(plain.manager, "none");
  EXPECT_TRUE(plain.notes.empty());

  put_file(data / "vortex.deployment.json", "{}");
  const auto vortex = open_data(data);
  const auto index = fo4::hkx::build_animation_index(vortex.resolver);
  EXPECT_EQ(vortex.manager, "vortex");
  ASSERT_EQ(vortex.notes.size(), 1u);
  EXPECT_NE(vortex.notes[0].find("Vortex"), std::string::npos);
  ASSERT_EQ(index.entries.size(), 1u);
  EXPECT_EQ(index.entries[0].winner.label, "Data");
}

// Detects: project, race, character or kind read from the wrong folder; classification must follow the role folder.
TEST(AnimationIndex, ClassifyHandlesNestedProjectsFirstPersonAndPathsWithoutARoleFolder) {
  using fo4::hkx::AnimationKind;
  using fo4::hkx::classify_animation_path;

  const auto first = classify_animation_path("Meshes\\Actors\\Character\\_1stPerson\\Animations\\Reload.hkx");
  EXPECT_EQ(first.path, "meshes/actors/character/_1stperson/animations/reload.hkx");
  EXPECT_EQ(first.kind, AnimationKind::animation);
  EXPECT_EQ(first.project, "character/_1stperson");
  EXPECT_EQ(first.race, "_1stperson");
  EXPECT_EQ(first.actor_root, "meshes/actors/character/_1stperson");
  EXPECT_TRUE(first.character.empty());

  const auto nested = classify_animation_path("meshes/actors/fx/deathclaw/behaviors/main.hkx");
  EXPECT_EQ(nested.kind, AnimationKind::behaviour);
  EXPECT_EQ(nested.project, "fx/deathclaw");
  EXPECT_EQ(nested.race, "deathclaw");

  const auto character = classify_animation_path("meshes/actors/character/characters/femalecharacter.hkx");
  EXPECT_EQ(character.kind, AnimationKind::character);
  EXPECT_EQ(character.project, "character");
  EXPECT_EQ(character.character, "femalecharacter");

  const auto skeleton = classify_animation_path("meshes/actors/character/characterassets/skeleton.hkx");
  EXPECT_EQ(skeleton.kind, AnimationKind::skeleton);
  EXPECT_EQ(skeleton.character, "skeleton");

  const auto bare = classify_animation_path("meshes/actors/character/misc/project.hkx");
  EXPECT_EQ(bare.kind, AnimationKind::project);
  EXPECT_EQ(bare.project, "character/misc");
  EXPECT_EQ(bare.race, "misc");

  const auto shallow = classify_animation_path("meshes/actors/loose.hkx");
  EXPECT_EQ(shallow.kind, AnimationKind::project);
  EXPECT_TRUE(shallow.project.empty());
  EXPECT_TRUE(shallow.actor_root.empty());

  const auto outside = classify_animation_path("meshes/animtextdata/thing.hkx");
  EXPECT_EQ(outside.kind, AnimationKind::other);
  EXPECT_TRUE(outside.project.empty());
  EXPECT_TRUE(outside.actor_root.empty());

  EXPECT_EQ(fo4::hkx::animation_kind_from_name("skeleton"), AnimationKind::skeleton);
  EXPECT_FALSE(fo4::hkx::animation_kind_from_name("nonsense").has_value());
}

// Detects: case-sensitive filters or duplicate facets; each filter must narrow the result and facets must be unique.
TEST(AnimationIndex, FiltersNarrowByKindProjectRaceCharacterAndQueryAndFacetsAreUnique) {
  using fo4::hkx::AnimationIndexFilter;
  using fo4::hkx::AnimationKind;
  fo4::hkx::AnimationIndex index;
  const std::vector<std::pair<std::string, std::string>> rows{
      {"meshes/actors/character/animations/walk.hkx", "High"},
      {"meshes/actors/character/behaviors/main.hkx", "Data"},
      {"meshes/actors/character/characters/femalecharacter.hkx", "Data"},
      {"meshes/actors/wolf/animations/howl.hkx", "Data"}};
  for (const auto& [path, label] : rows) {
    auto entry = fo4::hkx::classify_animation_path(path);
    entry.winner.label = label;
    index.entries.push_back(std::move(entry));
  }
  const auto matched = [&](AnimationIndexFilter filter) { return fo4::hkx::filter_animation_index(index, filter); };
  using Hits = std::vector<std::size_t>;

  AnimationIndexFilter by_kind;
  by_kind.kind = AnimationKind::animation;
  EXPECT_EQ(matched(by_kind), (Hits{0, 3}));

  AnimationIndexFilter by_project;
  by_project.project = "CHARACTER";
  EXPECT_EQ(matched(by_project), (Hits{0, 1, 2}));

  AnimationIndexFilter by_race;
  by_race.race = "Wolf";
  EXPECT_EQ(matched(by_race), (Hits{3}));

  AnimationIndexFilter by_character;
  by_character.character = "FemaleCharacter";
  EXPECT_EQ(matched(by_character), (Hits{2}));

  AnimationIndexFilter by_provider;
  by_provider.query = "high";
  EXPECT_EQ(matched(by_provider), (Hits{0}));

  AnimationIndexFilter by_path;
  by_path.query = "BEHAVIORS";
  EXPECT_EQ(matched(by_path), (Hits{1}));

  AnimationIndexFilter combined;
  combined.kind = AnimationKind::animation;
  combined.project = "character";
  EXPECT_EQ(matched(combined), (Hits{0}));

  const auto facets = fo4::hkx::animation_index_facets(index);
  EXPECT_EQ(facets.projects, (std::vector<std::string>{"character", "wolf"}));
  EXPECT_EQ(facets.races, (std::vector<std::string>{"character", "wolf"}));
  EXPECT_EQ(facets.characters, (std::vector<std::string>{"femalecharacter"}));
}

// Detects: a plugin's archives opened in the wrong order or an unplaced archive beating a placed one, so this must hold.
TEST(AnimationIndex, PluginArchivesBeatUnplacedOnesAndKeepArchiveLoadOrderWithinAPlugin) {
  Mo2Tree tree("");
  put_file(tree.dir.path() / "profiles" / "Test" / "plugins.txt", "*Mod.esp\n");
  put_ba2(tree.data() / "Aaa.ba2", {std::string(k_walk)});
  put_ba2(tree.data() / "Mod - Main.ba2", {std::string(k_walk)});
  put_ba2(tree.data() / "Mod.ba2", {std::string(k_walk)});

  const auto sources = open_mo2(tree);
  const auto index = fo4::hkx::build_animation_index(sources.resolver);

  const auto* walk = find_entry(index, k_walk);
  ASSERT_NE(walk, nullptr);
  EXPECT_EQ(walk->winner.label, "Mod - Main.ba2");
  EXPECT_EQ(labels_of(walk->shadowed), (std::vector<std::string>{"Mod.ba2", "Aaa.ba2"}));
}

std::string text_of(const std::vector<std::byte>& bytes) {
  return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
}

// Constraint: detects a BA2 winner that cannot be extracted, a loose mod winner replaced by an archive copy, or a lookup that serves other file types or paths outside the data tree.
TEST(AnimationIndex, ReadAnimationAssetExtractsArchiveAndLooseWinnersAndRefusesOtherTypesAndUnsafePaths) {
  Mo2Tree tree("+High\n+Low\n-Off\n+Tools_separator\n");
  layer_walk(tree);
  put_ba2(tree.data() / "Bodies.ba2", {"meshes/actors/wolf/body.nif", "meshes/actors/wolf/notes.txt"});

  const auto sources = open_mo2(tree);

  const auto loose = fo4::hkx::read_animation_asset(sources.resolver, "Meshes\\Actors\\Character\\Animations\\Walk.hkx");
  ASSERT_TRUE(loose.has_value());
  EXPECT_EQ(loose->path, k_walk);
  EXPECT_EQ(loose->provider.label, "overwrite");
  EXPECT_FALSE(loose->provider.archive);
  EXPECT_TRUE(loose->bytes.empty());
  EXPECT_EQ(loose->size, 10u);
  EXPECT_TRUE(std::filesystem::equivalent(loose->loose_path, tree.dir.path() / "overwrite" / k_walk));

  const auto packed = fo4::hkx::read_animation_asset(sources.resolver, "meshes/actors/wolf/animations/howl.hkx");
  ASSERT_TRUE(packed.has_value());
  EXPECT_EQ(packed->provider.label, "Base.ba2");
  EXPECT_TRUE(packed->provider.archive);
  EXPECT_EQ(text_of(packed->bytes), "ba2");
  EXPECT_EQ(packed->size, 3u);
  EXPECT_TRUE(packed->loose_path.empty());

  const auto body = fo4::hkx::read_animation_asset(sources.resolver, "meshes/actors/wolf/body.nif");
  ASSERT_TRUE(body.has_value());
  EXPECT_EQ(body->provider.label, "Bodies.ba2");

  EXPECT_FALSE(fo4::hkx::read_animation_asset(sources.resolver, "meshes/actors/wolf/missing.hkx").has_value());
  EXPECT_THROW(fo4::hkx::read_animation_asset(sources.resolver, "meshes/actors/wolf/notes.txt"),
               fo4::archive::AssetPathError);
  EXPECT_THROW(fo4::hkx::read_animation_asset(sources.resolver, "meshes/../../outside.hkx"),
               fo4::archive::AssetPathError);
  EXPECT_THROW(fo4::hkx::read_animation_asset(sources.resolver, "C:/Windows/system.nif"),
               fo4::archive::AssetPathError);
}

// Constraint: detects an extraction that serves a different archive than the one the index names when two BA2s hold the same inner path.
TEST(AnimationIndex, ReadAnimationAssetServesTheArchiveTheIndexNamesWhenTwoHoldTheSamePath) {
  Mo2Tree tree("");
  put_ba2(tree.data() / "Aaa.ba2", {std::string(k_walk)});
  put_ba2(tree.data() / "Zzz.ba2", {std::string(k_walk)});

  const auto sources = open_mo2(tree);
  const auto index = fo4::hkx::build_animation_index(sources.resolver);
  const auto* walk = find_entry(index, k_walk);
  ASSERT_NE(walk, nullptr);
  ASSERT_EQ(walk->shadowed.size(), 1u);

  const auto asset = fo4::hkx::read_animation_asset(sources.resolver, k_walk);
  ASSERT_TRUE(asset.has_value());
  EXPECT_TRUE(asset->provider.archive);
  EXPECT_EQ(asset->provider.label, walk->winner.label);
  EXPECT_NE(asset->provider.label, walk->shadowed.front().label);
}

}  // namespace

namespace asset_pipeline_fixture {

inline std::vector<std::byte> nif_with(const std::vector<std::string>& textures, const std::string& material,
                                       const std::array<float, 4>& sphere = nif_build::k_triangle_sphere) {
  using namespace nif_build;
  nif_build::Writer set;
  set.u32(static_cast<std::uint32_t>(textures.size()));
  for (const auto& path : textures) set.sized(path);
  LightingFields lighting;
  lighting.name = 2;
  lighting.texture_set = 3;
  const std::vector<Block> blocks{
      named_node_block("NiNode", 0, fo4::nif::Transform{}, {1}),
      shape_with_refs("BSTriShape", 1, fo4::nif::Transform{}, k_full, 16, -1, 2, -1, triangle_vertices(), {0, 1, 2}, sphere),
      full_lighting_shader_block(lighting),
      Block{"BSShaderTextureSet", set.bytes()},
  };
  return build_nif({"Root", "Body", material}, blocks, {0});
}

inline std::vector<std::uint8_t> dds_file(std::uint8_t dxgi, int width, int height, const std::vector<std::uint8_t>& payload,
                                          int pitch = 0) {
  const auto format = fo4::texture::lookup_format(dxgi);
  fo4::texture::DdsInfo info{width, height, 1, false, 1, 1, 148, *format};
  auto bytes = fo4::texture::build_dds_header(info);
  if (pitch > 0) {
    bytes[8] = 0x0F;
    bytes[9] = 0x10;
    bytes[10] = 0x08;
    bytes[11] = 0x00;
    bytes[20] = static_cast<std::uint8_t>(pitch & 0xFF);
    bytes[21] = static_cast<std::uint8_t>(pitch >> 8);
  }
  bytes.insert(bytes.end(), payload.begin(), payload.end());
  return bytes;
}

}  // namespace asset_pipeline_fixture

namespace asset_collect_tests {
namespace {

namespace fs = std::filesystem;
using asset_pipeline_fixture::dds_file;
using asset_pipeline_fixture::nif_with;
using fo4::archive::AssetFate;
using fo4::archive::CollectedAsset;

void put(const fs::path& path, const void* data, std::size_t size) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
}

void put(const fs::path& path, const std::vector<std::byte>& bytes) { put(path, bytes.data(), bytes.size()); }
void put(const fs::path& path, const std::vector<std::uint8_t>& bytes) { put(path, bytes.data(), bytes.size()); }

const CollectedAsset* find(const fo4::archive::AssetCollection& collection, const std::string& data_path) {
  for (const auto& asset : collection.assets) {
    if (asset.data_path == data_path) return &asset;
  }
  return nullptr;
}

struct Fixture {
  fo4::test::TempDir dir{"asset_collect"};
  fs::path mod() const { return dir.path / "mod"; }
  fs::path other() const { return dir.path / "other"; }

  Fixture() {
    const std::vector<std::uint8_t> pixels(64, 7);
    put(mod() / "meshes/thing.nif", nif_with({"Textures\\thing_d.dds", "Textures\\thing_n.dds"}, "Materials\\thing.bgsm"));
    put(mod() / "materials/thing.bgsm", fo4::test::material_bgsm({.version = 2}));
    put(mod() / "textures/thing_d.dds", dds_file(28, 4, 4, pixels));
    put(mod() / "textures/d.dds", dds_file(28, 4, 4, pixels));
    put(mod() / "textures/padded.dds", dds_file(28, 4, 4, std::vector<std::uint8_t>(96, 1), 24));
    put(mod() / "meshes/broken.nif", std::vector<std::uint8_t>{1, 2, 3});
    put(other() / "textures/s.dds", dds_file(28, 4, 4, pixels));

    fo4::archive::Ba2GeneralArchive archive;
    archive.entries.push_back(ba2_fixture::general("meshes\\vanilla.nif", "model"));
    fo4::archive::write_ba2_general_file(archive, dir.path / "Vanilla.ba2");
  }

  fo4::archive::AssetResolver resolver() const {
    const std::vector<fs::path> roots{mod(), other()};
    const std::vector<fs::path> archives{dir.path / "Vanilla.ba2"};
    return fo4::archive::AssetResolver::open_roots(roots, archives);
  }
};

fo4::archive::AssetCollectOptions scoped(const Fixture& fixture) {
  fo4::archive::AssetCollectOptions options;
  options.scope_root = fixture.mod();
  return options;
}

}  // namespace

// Invariant: this test must fail on a missing, archive-served, unusable or unpackable path being counted as packable, and record paths misclassified.
TEST(AssetCollect, ClassifiesEveryReferencedPath) {
  Fixture fixture;
  const std::vector<std::string> paths{"meshes/thing.nif", "meshes/vanilla.nif", "meshes/gone.nif", "textures/padded.dds",
                                       "meshes/../x.nif", "meshes/thing.nif"};
  const auto collection = fo4::archive::collect_assets(paths, fixture.resolver(), scoped(fixture));

  const auto* thing = find(collection, "meshes/thing.nif");
  ASSERT_NE(thing, nullptr);
  EXPECT_EQ(thing->fate, AssetFate::loose);
  EXPECT_TRUE(thing->packable());
  EXPECT_FALSE(thing->discovered);

  EXPECT_EQ(find(collection, "meshes/vanilla.nif")->fate, AssetFate::archive);
  EXPECT_FALSE(find(collection, "meshes/vanilla.nif")->packable());
  EXPECT_EQ(find(collection, "meshes/gone.nif")->fate, AssetFate::missing);

  const auto* padded = find(collection, "textures/padded.dds");
  ASSERT_NE(padded, nullptr);
  EXPECT_EQ(padded->fate, AssetFate::unpackable);
  EXPECT_FALSE(padded->packable());
  EXPECT_FALSE(padded->detail.empty());

  bool unusable = false;
  std::size_t thing_rows = 0;
  for (const auto& asset : collection.assets) {
    unusable = unusable || asset.fate == AssetFate::unusable;
    if (asset.data_path == "meshes/thing.nif") ++thing_rows;
  }
  EXPECT_TRUE(unusable);
  EXPECT_EQ(thing_rows, 1u);
}

// Invariant: this test must fail on a mesh whose textures and material are not followed, so the packed archive is missing the art a record never names.
TEST(AssetCollect, FollowsMeshesToTexturesAndMaterialsToTextures) {
  Fixture fixture;
  const std::vector<std::string> paths{"meshes/thing.nif"};
  const auto collection = fo4::archive::collect_assets(paths, fixture.resolver(), scoped(fixture));

  const auto* texture = find(collection, "textures/thing_d.dds");
  ASSERT_NE(texture, nullptr);
  EXPECT_TRUE(texture->discovered);
  EXPECT_TRUE(texture->packable());
  EXPECT_EQ(find(collection, "textures/thing_n.dds")->fate, AssetFate::missing);

  const auto* material = find(collection, "materials/thing.bgsm");
  ASSERT_NE(material, nullptr);
  EXPECT_TRUE(material->packable());

  const auto* from_material = find(collection, "textures/d.dds");
  ASSERT_NE(from_material, nullptr);
  EXPECT_TRUE(from_material->discovered);
  EXPECT_TRUE(from_material->packable());
  EXPECT_EQ(find(collection, "textures/g.dds")->fate, AssetFate::missing);
  EXPECT_EQ(find(collection, "nonul"), nullptr);
}

// Invariant: this test must fail on another mod's loose file that happens to resolve being packed into this mod's archive.
TEST(AssetCollect, LooseFileOutsideTheScopeRootIsReportedNotPacked) {
  Fixture fixture;
  const std::vector<std::string> paths{"meshes/thing.nif"};
  const auto collection = fo4::archive::collect_assets(paths, fixture.resolver(), scoped(fixture));
  const auto* theirs = find(collection, "textures/s.dds");
  ASSERT_NE(theirs, nullptr);
  EXPECT_EQ(theirs->fate, AssetFate::loose);
  EXPECT_FALSE(theirs->in_scope);
  EXPECT_FALSE(theirs->packable());

  const auto everything = fo4::archive::collect_assets(paths, fixture.resolver());
  EXPECT_TRUE(find(everything, "textures/s.dds")->packable());
}

// Invariant: this test must fail on dependency following being impossible to switch off, which makes the report larger than the record scan.
TEST(AssetCollect, DependencyFollowingCanBeSwitchedOff) {
  Fixture fixture;
  auto options = scoped(fixture);
  options.follow_dependencies = false;
  const std::vector<std::string> paths{"meshes/thing.nif"};
  const auto collection = fo4::archive::collect_assets(paths, fixture.resolver(), options);
  ASSERT_EQ(collection.assets.size(), 1u);
  EXPECT_TRUE(collection.warnings.empty());
}

// Invariant: this test must fail on one unreadable mesh aborting the whole collection instead of adding a warning.
TEST(AssetCollect, UnreadableMeshAddsAWarningAndKeepsGoing) {
  Fixture fixture;
  const std::vector<std::string> paths{"meshes/broken.nif", "meshes/thing.nif"};
  const auto collection = fo4::archive::collect_assets(paths, fixture.resolver(), scoped(fixture));
  ASSERT_EQ(collection.warnings.size(), 1u);
  EXPECT_NE(collection.warnings[0].find("meshes/broken.nif"), std::string::npos);
  EXPECT_NE(find(collection, "textures/thing_d.dds"), nullptr);
}
// Invariant: this test must fail on the plugin's voice folder being skipped, which leaves its dialogue out of the packed archive.
TEST(AssetCollect, ListedFoldersAddEveryLooseFileUnderThem) {
  Fixture fixture;
  put(fixture.mod() / "sound/voice/mod.esp/npcmale/line.fuz", std::vector<std::uint8_t>{1, 2, 3});
  auto options = scoped(fixture);
  options.folders = {fo4::archive::plugin_voice_folder("Mod.esp")};
  const std::vector<std::string> paths;
  const auto collection = fo4::archive::collect_assets(paths, fixture.resolver(), options);
  const auto* line = find(collection, "sound/voice/mod.esp/npcmale/line.fuz");
  ASSERT_NE(line, nullptr);
  EXPECT_TRUE(line->discovered);
  EXPECT_TRUE(line->packable());
  EXPECT_EQ(fo4::archive::plugin_voice_folder("My Mod.ESP"), "sound/voice/my mod.esp");
}

// Invariant: this test must fail on a quest's own script, its fragment script or a namespaced name not becoming a Scripts .pex path.
TEST(ScriptAssets, CollectsRecordAndFragmentScriptsAsPexPaths) {
  fo4::test::ByteWriter vmad;
  vmad.u16(6);
  vmad.u16(2);
  vmad.u16(1);
  fo4::test::vmad::name(vmad, "MyMod:QuestMain");
  vmad.u8(0);
  vmad.u16(0);
  vmad.u8(3);
  vmad.u16(1);
  fo4::test::vmad::name(vmad, "Fragments:Quests:QF_Main");
  vmad.u8(0);
  vmad.u16(0);
  vmad.u16(10);
  vmad.u16(0);
  vmad.i32(0);
  vmad.u8(0);
  fo4::test::vmad::name(vmad, "Fragments:Quests:QF_Main");
  fo4::test::vmad::name(vmad, "Fragment_10");
  vmad.u16(0);
  const auto plugin = fo4::read_plugin(fo4::test::vmad::plugin_bytes(vmad.bytes, "QUST"), "Mod.esp");
  const auto scan = fo4::archive::collect_script_references(plugin);
  std::vector<std::string> paths;
  for (const auto& reference : scan.references) paths.push_back(reference.path);
  std::sort(paths.begin(), paths.end());
  EXPECT_EQ(paths, (std::vector<std::string>{"scripts/fragments/quests/qf_main.pex", "scripts/mymod/questmain.pex"}));
  EXPECT_TRUE(scan.warnings.empty());

  const std::vector<std::byte> junk{std::byte{6}, std::byte{0}, std::byte{2}};
  const auto broken = fo4::read_plugin(fo4::test::vmad::plugin_bytes(junk, "QUST"), "Mod.esp");
  const auto failed = fo4::archive::collect_script_references(broken);
  EXPECT_TRUE(failed.references.empty());
  EXPECT_EQ(failed.warnings.size(), 1u);
}
}  // namespace asset_collect_tests

namespace asset_optimize_tests {
namespace {

namespace fs = std::filesystem;
using asset_pipeline_fixture::dds_file;
using asset_pipeline_fixture::nif_with;
using fo4::archive::OptimizeAction;

void put(const fs::path& path, const void* data, std::size_t size) {
  fs::create_directories(path.parent_path());
  std::ofstream out(path, std::ios::binary);
  out.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
}

void put(const fs::path& path, const std::vector<std::byte>& bytes) { put(path, bytes.data(), bytes.size()); }
void put(const fs::path& path, const std::vector<std::uint8_t>& bytes) { put(path, bytes.data(), bytes.size()); }

std::vector<std::uint8_t> get(const fs::path& path) {
  std::ifstream in(path, std::ios::binary);
  return {std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>()};
}

const fo4::archive::OptimizeItem* row(const fo4::archive::OptimizeReport& report, const std::string& path) {
  for (const auto& item : report.items) {
    if (item.path == path) return &item;
  }
  return nullptr;
}

struct Folder {
  fo4::test::TempDir dir{"asset_optimize"};
  fs::path in() const { return dir.path / "in"; }
  fs::path out() const { return dir.path / "out"; }

  Folder() {
    put(in() / "meshes/dirty.nif", nif_with({"C:\\Art\\Textures\\a_d.dds"}, "shader", {}));
    put(in() / "meshes/clean.nif", nif_with({"Textures\\a_d.dds"}, "shader"));
    put(in() / "meshes/sub/inner.nif", nif_with({"C:\\Art\\Textures\\b_d.dds"}, "shader", {}));
    put(in() / "meshes/broken.nif", std::vector<std::uint8_t>{1, 2, 3, 4});
    put(in() / "textures/flat.dds", dds_file(28, 4, 4, std::vector<std::uint8_t>(64, 9)));
    put(in() / "textures/full.dds", fo4::texture::generate_dds_mips(dds_file(28, 4, 4, std::vector<std::uint8_t>(64, 9))));
    put(in() / "textures/bc7.dds", dds_file(98, 8, 8, std::vector<std::uint8_t>(64, 0)));
    put(in() / "textures/junk.dds", std::vector<std::uint8_t>(200, 0x55));
    put(in() / "readme.txt", std::vector<std::uint8_t>{'x'});
  }
};

}  // namespace

// Invariant: this test must fail on a dry run writing files, and rows that do not match what an apply would do.
TEST(AssetOptimize, DryRunReportsEveryFileAndWritesNothing) {
  Folder folder;
  const auto report = fo4::archive::optimize_folder(folder.in(), folder.out());

  EXPECT_FALSE(fs::exists(folder.out()));
  EXPECT_EQ(report.nif_files, 4u);
  EXPECT_EQ(report.dds_files, 4u);
  EXPECT_EQ(report.items.size(), 8u);
  EXPECT_EQ(report.changed, 3u);
  EXPECT_EQ(report.written, 0u);
  EXPECT_EQ(report.failed, 2u);
  EXPECT_EQ(report.items.front().path, "meshes/broken.nif");

  EXPECT_EQ(row(report, "meshes/dirty.nif")->action, OptimizeAction::fixed);
  EXPECT_EQ(row(report, "meshes/sub/inner.nif")->action, OptimizeAction::fixed);
  EXPECT_EQ(row(report, "meshes/clean.nif")->action, OptimizeAction::unchanged);
  EXPECT_EQ(row(report, "meshes/broken.nif")->action, OptimizeAction::failed);
  EXPECT_EQ(row(report, "textures/flat.dds")->action, OptimizeAction::generated_mips);
  EXPECT_EQ(row(report, "textures/flat.dds")->detail, "1 -> 3 mips");
  EXPECT_EQ(row(report, "textures/full.dds")->action, OptimizeAction::unchanged);
  EXPECT_EQ(row(report, "textures/bc7.dds")->action, OptimizeAction::needs_mips);
  EXPECT_FALSE(row(report, "textures/bc7.dds")->detail.empty());
  EXPECT_EQ(row(report, "textures/junk.dds")->action, OptimizeAction::failed);
  EXPECT_EQ(row(report, "readme.txt"), nullptr);
  EXPECT_TRUE(report.warnings.empty());
}

// Invariant: this test must fail on a folder that cannot be listed being dropped from the report without a warning.
TEST(AssetOptimize, UnreadableSubfolderIsReportedNotSkipped) {
#ifdef _WIN32
  GTEST_SKIP() << "folder permission bits are POSIX only";
#else
  Folder folder;
  const auto locked = folder.in() / "meshes/sub";
  fs::permissions(locked, fs::perms::none);
  std::error_code probe;
  const fs::directory_iterator probe_it(locked, probe);
  if (!probe) {
    fs::permissions(locked, fs::perms::owner_all);
    GTEST_SKIP() << "running with rights that ignore folder permissions";
  }
  const auto report = fo4::archive::optimize_folder(folder.in(), folder.out());
  fs::permissions(locked, fs::perms::owner_all);

  ASSERT_EQ(report.warnings.size(), 1u);
  EXPECT_NE(report.warnings.front().find("meshes/sub"), std::string::npos);
  EXPECT_EQ(row(report, "meshes/sub/inner.nif"), nullptr);
  EXPECT_EQ(report.nif_files, 3u);
#endif
}

// Invariant: this test must fail on the source being modified, an unchanged file being copied, and a repaired NIF or DDS that is still broken.
TEST(AssetOptimize, ApplyWritesOnlyChangedFilesBesideTheSource) {
  Folder folder;
  const auto dirty_before = get(folder.in() / "meshes/dirty.nif");
  const auto flat_before = get(folder.in() / "textures/flat.dds");

  fo4::archive::OptimizeOptions options;
  options.apply = true;
  const auto report = fo4::archive::optimize_folder(folder.in(), folder.out(), options);

  EXPECT_EQ(report.written, 3u);
  EXPECT_EQ(get(folder.in() / "meshes/dirty.nif"), dirty_before);
  EXPECT_EQ(get(folder.in() / "textures/flat.dds"), flat_before);
  EXPECT_TRUE(fs::exists(folder.out() / "meshes/dirty.nif"));
  EXPECT_TRUE(fs::exists(folder.out() / "meshes/sub/inner.nif"));
  EXPECT_TRUE(fs::exists(folder.out() / "textures/flat.dds"));
  EXPECT_FALSE(fs::exists(folder.out() / "meshes/clean.nif"));
  EXPECT_FALSE(fs::exists(folder.out() / "textures/full.dds"));
  EXPECT_FALSE(fs::exists(folder.out() / "textures/bc7.dds"));

  const auto fixed = get(folder.out() / "meshes/dirty.nif");
  const auto shapes = fo4::nif::read_shapes(fo4::nif::read_nif(std::as_bytes(std::span(fixed))));
  ASSERT_EQ(shapes.size(), 1u);
  ASSERT_EQ(shapes[0].textures.size(), 1u);
  EXPECT_EQ(shapes[0].textures[0], "Textures\\a_d.dds");

  EXPECT_TRUE(fo4::texture::check_dds_mips(get(folder.out() / "textures/flat.dds")).complete);
}

// Invariant: this test must fail on a second run replacing earlier output, which would hide a user's edits to it.
TEST(AssetOptimize, ExistingOutputIsNeverReplaced) {
  Folder folder;
  fo4::archive::OptimizeOptions options;
  options.apply = true;
  fo4::archive::optimize_folder(folder.in(), folder.out(), options);
  put(folder.out() / "meshes/dirty.nif", std::vector<std::uint8_t>{7, 7, 7});

  const auto again = fo4::archive::optimize_folder(folder.in(), folder.out(), options);
  EXPECT_EQ(again.written, 0u);
  EXPECT_EQ(row(again, "meshes/dirty.nif")->action, OptimizeAction::failed);
  EXPECT_EQ(get(folder.out() / "meshes/dirty.nif"), (std::vector<std::uint8_t>{7, 7, 7}));
}

// Invariant: this test must fail on in-place optimisation, or an output folder inside the input being walked as input.
TEST(AssetOptimize, OutputMustBeOutsideTheInput) {
  Folder folder;
  EXPECT_THROW(fo4::archive::optimize_folder(folder.in(), folder.in()), std::invalid_argument);
  EXPECT_THROW(fo4::archive::optimize_folder(folder.in(), folder.in() / "meshes" / "optimized"), std::invalid_argument);
  EXPECT_THROW(fo4::archive::optimize_folder(folder.in(), {}), std::invalid_argument);
  EXPECT_THROW(fo4::archive::optimize_folder(folder.dir.path / "absent", folder.out()), std::invalid_argument);
  EXPECT_NO_THROW(fo4::archive::optimize_folder(folder.in(), folder.dir.path / "in2"));
}

// Invariant: this test must fail on the nif and dds switches being ignored.
TEST(AssetOptimize, KindSwitchesNarrowTheWalk) {
  Folder folder;
  fo4::archive::OptimizeOptions options;
  options.dds = false;
  const auto nifs = fo4::archive::optimize_folder(folder.in(), folder.out(), options);
  EXPECT_EQ(nifs.dds_files, 0u);
  EXPECT_EQ(nifs.nif_files, 4u);

  options.dds = true;
  options.nif = false;
  const auto dds = fo4::archive::optimize_folder(folder.in(), folder.out(), options);
  EXPECT_EQ(dds.nif_files, 0u);
  EXPECT_EQ(dds.dds_files, 4u);
}
}  // namespace asset_optimize_tests
