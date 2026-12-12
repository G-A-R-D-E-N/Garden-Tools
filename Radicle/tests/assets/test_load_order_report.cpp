#include "fo4/archive/assets.hpp"
#include "fo4/material/material_file.hpp"
#include "fo4/nif/lint/load_order_health.hpp"
#include "fo4/nif/nif_import.hpp"
#include "fo4/texture/dds.hpp"
#include "material_file_builder.hpp"
#include "temp_data_dir.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <cstddef>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

namespace {

using fo4::nif::HealthPluginInput;
using fo4::nif::HealthRow;
using fo4::nif::HealthSeverity;

fo4::archive::AssetResolver open_dir(const fo4::test::TempDataDir& dir) {
  const std::vector<std::filesystem::path> roots{dir.path()};
  const std::vector<std::filesystem::path> no_archives{};
  return fo4::archive::AssetResolver::open_roots(roots, no_archives);
}

const HealthRow* find_row(const fo4::nif::LoadOrderHealthReport& report, const std::string& code,
                          const std::string& plugin) {
  for (const auto& row : report.rows) {
    if (row.code == code && row.plugin == plugin) return &row;
  }
  return nullptr;
}

std::vector<std::byte> dds_bytes(bool with_payload) {
  const auto format = fo4::texture::lookup_format(71);
  const auto header = fo4::texture::build_dds_header(fo4::texture::DdsInfo{4, 4, 1, false, 1, 1, 148, *format});
  std::vector<std::byte> out;
  for (const auto byte : header) out.push_back(static_cast<std::byte>(byte));
  if (with_payload) out.resize(out.size() + 8);
  return out;
}

// Invariant: fails when a master that is absent or loads after its dependent was not reported, or was sorted below warnings.
TEST(LoadOrderReport, FlagsMissingMastersAndMastersAfterTheirDependents) {
  fo4::test::TempDataDir dir;
  dir.write("placeholder.txt", {std::byte{0}}, 0);
  const auto resolver = open_dir(dir);
  const std::vector<HealthPluginInput> plugins{
      {"Fallout4.esm", false, {}, {}},
      {"Early.esp", false, {"Late.esp", "Gone.esp", "Fallout4.esm"}, {"Meshes/absent.nif"}},
      {"Late.esp", false, {"Fallout4.esm"}, {}},
  };
  const auto report = fo4::nif::build_load_order_report(plugins, resolver);

  const auto* missing = find_row(report, "MISSING_MASTER", "Early.esp");
  ASSERT_NE(missing, nullptr);
  EXPECT_EQ(missing->severity, HealthSeverity::error);
  EXPECT_EQ(missing->examples, std::vector<std::string>{"Gone.esp"});
  const auto* late = find_row(report, "MASTER_AFTER_DEPENDENT", "Early.esp");
  ASSERT_NE(late, nullptr);
  EXPECT_EQ(late->count, 1u);
  EXPECT_EQ(find_row(report, "MISSING_MASTER", "Late.esp"), nullptr);
  EXPECT_EQ(find_row(report, "MASTER_AFTER_DEPENDENT", "Late.esp"), nullptr);
  ASSERT_NE(find_row(report, "ASSET_MISSING", "Early.esp"), nullptr);
  EXPECT_EQ(report.errors, 2u);
  EXPECT_EQ(report.warnings, 1u);
  EXPECT_EQ(report.rows.back().severity, HealthSeverity::warning);
}

// Invariant: fails when the meter counted light plugins as full, or the archive limit claimed a default value.
TEST(LoadOrderReport, CountsPluginKindsAndAppliesConfiguredLimits) {
  fo4::test::TempDataDir dir;
  dir.write("placeholder.txt", {std::byte{0}}, 0);
  const auto resolver = open_dir(dir);
  const std::vector<HealthPluginInput> plugins{
      {"A.esp", false, {}, {}}, {"B.esp", false, {}, {}}, {"C.esp", false, {}, {}}, {"L.esl", true, {}, {}}};

  const auto defaults = fo4::nif::build_load_order_report(plugins, resolver);
  EXPECT_EQ(defaults.counts.full_plugins, 3u);
  EXPECT_EQ(defaults.counts.light_plugins, 1u);
  EXPECT_EQ(defaults.limits.full_plugins, 254u);
  EXPECT_EQ(defaults.limits.light_plugins, 4096u);
  EXPECT_EQ(defaults.limits.ba2_archives, 0u);
  EXPECT_TRUE(defaults.rows.empty());

  fo4::nif::HealthOptions tight;
  tight.limits.full_plugins = 2;
  tight.limits.light_plugins = 1;
  const auto report = fo4::nif::build_load_order_report(plugins, resolver, tight);
  const auto* full = find_row(report, "LIMIT_FULL_PLUGINS", "");
  ASSERT_NE(full, nullptr);
  EXPECT_EQ(full->severity, HealthSeverity::error);
  const auto* light = find_row(report, "LIMIT_LIGHT_PLUGINS", "");
  ASSERT_NE(light, nullptr);
  EXPECT_EQ(light->severity, HealthSeverity::warning);
}

// Invariant: fails when a broken model or truncated texture was summarized as healthy, or a healthy texture was flagged.
TEST(LoadOrderReport, SummarizesBadNifAndDdsPerPlugin) {
  fo4::test::TempDataDir dir;
  dir.write("meshes/bad.nif", {std::byte{1}, std::byte{2}, std::byte{3}}, 0);
  dir.write("textures/good.dds", dds_bytes(true), 0);
  dir.write("textures/short.dds", dds_bytes(false), 0);
  const auto resolver = open_dir(dir);
  const std::vector<HealthPluginInput> plugins{
      {"Art.esp", false, {}, {"Meshes/bad.nif", "Textures/good.dds", "Textures/short.dds"}}};

  const auto report = fo4::nif::build_load_order_report(plugins, resolver);
  const auto* nif = find_row(report, "NIF_LINT_FAILED", "Art.esp");
  ASSERT_NE(nif, nullptr);
  EXPECT_EQ(nif->count, 1u);
  const auto* dds = find_row(report, "DDS_PROBLEM", "Art.esp");
  ASSERT_NE(dds, nullptr);
  EXPECT_EQ(dds->count, 1u);
  EXPECT_NE(dds->examples.front().find("short.dds"), std::string::npos);
  EXPECT_EQ(find_row(report, "ASSET_MISSING", "Art.esp"), nullptr);

  fo4::nif::HealthOptions hooked;
  hooked.dds_probe = [](std::string_view, std::span<const std::byte>) { return std::string("hook says no"); };
  const auto hooked_report = fo4::nif::build_load_order_report(plugins, resolver, hooked);
  EXPECT_EQ(find_row(hooked_report, "DDS_PROBLEM", "Art.esp")->count, 2u);
}

// Invariant: fails when with no data roots every asset was reported missing instead of the checks being skipped.
TEST(LoadOrderReport, SkipsAssetChecksWithoutDataRoots) {
  const std::vector<std::filesystem::path> none{};
  const auto resolver = fo4::archive::AssetResolver::open_roots(none, none);
  const std::vector<HealthPluginInput> plugins{{"A.esp", false, {}, {"Meshes/a.nif"}}};
  const auto report = fo4::nif::build_load_order_report(plugins, resolver);
  EXPECT_NE(find_row(report, "NO_DATA_ROOTS", ""), nullptr);
  EXPECT_EQ(find_row(report, "ASSET_MISSING", "A.esp"), nullptr);
}

// Invariant: fails when the per-plugin NIF or DDS cap stopped counting skipped files, an unusable path was reported missing, or a texture two plugins share was probed twice.
TEST(LoadOrderReport, CapsLintPerPluginReportsUnusablePathsAndProbesSharedAssetsOnce) {
  fo4::test::TempDataDir dir;
  dir.write("meshes/a.nif", {std::byte{1}, std::byte{2}, std::byte{3}}, 0);
  dir.write("meshes/b.nif", {std::byte{1}, std::byte{2}, std::byte{3}}, 0);
  dir.write("textures/a.dds", dds_bytes(true), 0);
  dir.write("textures/b.dds", dds_bytes(true), 0);
  const auto resolver = open_dir(dir);
  const std::vector<HealthPluginInput> plugins{
      {"First.esp", false, {}, {"Meshes/a.nif", "Meshes/b.nif", "Textures/a.dds", "Textures/b.dds", "..\\evil.nif"}},
      {"Second.esp", false, {}, {"Textures/a.dds"}}};

  std::size_t probes = 0;
  fo4::nif::HealthOptions options;
  options.max_nifs_per_plugin = 1;
  options.max_dds_per_plugin = 1;
  options.dds_probe = [&probes](std::string_view, std::span<const std::byte>) {
    ++probes;
    return std::string("hook says no");
  };
  const auto report = fo4::nif::build_load_order_report(plugins, resolver, options);

  const auto* nif = find_row(report, "NIF_LINT_FAILED", "First.esp");
  ASSERT_NE(nif, nullptr);
  EXPECT_EQ(nif->count, 1u);
  const auto* nif_skipped = find_row(report, "NIF_LINT_SKIPPED", "First.esp");
  ASSERT_NE(nif_skipped, nullptr);
  EXPECT_EQ(nif_skipped->severity, HealthSeverity::info);
  EXPECT_EQ(nif_skipped->count, 1u);
  const auto* dds_skipped = find_row(report, "DDS_SKIPPED", "First.esp");
  ASSERT_NE(dds_skipped, nullptr);
  EXPECT_EQ(dds_skipped->count, 1u);
  const auto* unusable = find_row(report, "ASSET_PATH_UNUSABLE", "First.esp");
  ASSERT_NE(unusable, nullptr);
  EXPECT_EQ(unusable->examples, std::vector<std::string>{"..\\evil.nif"});
  EXPECT_EQ(find_row(report, "ASSET_MISSING", "First.esp"), nullptr);

  const auto* first_dds = find_row(report, "DDS_PROBLEM", "First.esp");
  ASSERT_NE(first_dds, nullptr);
  EXPECT_EQ(first_dds->count, 1u);
  const auto* second_dds = find_row(report, "DDS_PROBLEM", "Second.esp");
  ASSERT_NE(second_dds, nullptr);
  EXPECT_EQ(second_dds->count, 1u);
  EXPECT_EQ(probes, 1u);
}

// Invariant: fails when a texture or material named only inside a model or material went unchecked, or a limit of 0 still skipped files.
TEST(LoadOrderReport, ChecksTexturesAndMaterialsNamedInsideModelsAndMaterials) {
  fo4::test::TempDataDir dir;
  fo4::nif::ImportOptions import;
  import.material = "Materials\\Rock.bgsm";
  import.tex_diffuse = "textures\\rock_d.dds";
  dir.write("meshes/rock.nif", fo4::nif::import_obj("o quad\nv 0 0 0\nv 1 0 0\nv 0 1 0\nf 1 2 3\n", import), 0);
  auto material = fo4::material::read_material_file(fo4::test::material_bgsm({.version = 2}));
  std::vector<std::string> slots;
  for (const auto& field : material.fields) {
    if (std::holds_alternative<std::string>(field.value) && field.name.ends_with("Texture")) slots.push_back(field.name);
  }
  for (const auto& slot : slots) ASSERT_TRUE(fo4::material::set_text(material, slot, ""));
  ASSERT_TRUE(fo4::material::set_text(material, "DiffuseTexture", "Textures\\rock_short.dds"));
  ASSERT_TRUE(fo4::material::set_text(material, "NormalTexture", "textures\\gone_n.dds"));
  dir.write("materials/rock.bgsm", fo4::material::write_material_file(material), 0);
  dir.write("materials/bad.bgsm", {std::byte{1}, std::byte{2}}, 0);
  dir.write("textures/rock_short.dds", dds_bytes(false), 0);
  const auto resolver = open_dir(dir);
  const std::vector<HealthPluginInput> plugins{{"Rock.esp", false, {}, {"Meshes/rock.nif", "Materials/bad.bgsm"}}};

  fo4::nif::HealthOptions every;
  every.max_nifs_per_plugin = 0;
  every.max_dds_per_plugin = 0;
  const auto report = fo4::nif::build_load_order_report(plugins, resolver, every);

  const auto* nested = find_row(report, "NESTED_ASSET_MISSING", "Rock.esp");
  ASSERT_NE(nested, nullptr);
  EXPECT_EQ(nested->severity, HealthSeverity::warning);
  EXPECT_EQ(nested->count, 2u);
  const auto mentions = [&](std::string_view text) {
    return std::any_of(nested->examples.begin(), nested->examples.end(),
                       [&](const std::string& example) { return example.find(text) != std::string::npos; });
  };
  EXPECT_TRUE(mentions("rock_d.dds"));
  EXPECT_TRUE(mentions("gone_n.dds"));
  const auto* dds = find_row(report, "DDS_PROBLEM", "Rock.esp");
  ASSERT_NE(dds, nullptr);
  EXPECT_NE(dds->examples.front().find("rock_short.dds"), std::string::npos);
  const auto* bad = find_row(report, "MATERIAL_PROBLEM", "Rock.esp");
  ASSERT_NE(bad, nullptr);
  EXPECT_NE(bad->examples.front().find("bad.bgsm"), std::string::npos);
  EXPECT_EQ(find_row(report, "NIF_LINT_SKIPPED", "Rock.esp"), nullptr);
  EXPECT_EQ(find_row(report, "DDS_SKIPPED", "Rock.esp"), nullptr);
  EXPECT_EQ(find_row(report, "ASSET_MISSING", "Rock.esp"), nullptr);
}

}  // namespace

// Invariant: fails when the report stops telling its caller how far it got, or ends without reporting every plugin done.
TEST(LoadOrderReport, ReportsProgressBeforeEachPluginAndAtTheEnd) {
  fo4::test::TempDataDir dir;
  dir.write("placeholder.txt", {std::byte{0}}, 0);
  const auto resolver = open_dir(dir);
  const std::vector<HealthPluginInput> plugins{{"Fallout4.esm", false, {}, {}}, {"Mod.esp", false, {"Fallout4.esm"}, {}}};
  std::vector<std::pair<std::size_t, std::size_t>> seen;
  fo4::nif::HealthOptions options;
  options.progress = [&](std::size_t done, std::size_t total) { seen.emplace_back(done, total); };
  fo4::nif::build_load_order_report(plugins, resolver, options);
  const std::vector<std::pair<std::size_t, std::size_t>> expected{{0, 2}, {1, 2}, {2, 2}};
  EXPECT_EQ(seen, expected);
}
