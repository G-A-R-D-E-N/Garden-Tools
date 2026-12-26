#include "esm_test_helpers.hpp"
#include "env_node_fixture.hpp"
#include "fo4/c_api_previs.h"
#include "fo4/environment/environment.hpp"
#include "fo4/previs/detect.hpp"
#include "temp_data_dir.hpp"
#include "test_previs_fixture.hpp"
#include <filesystem>

namespace sec_test_previs_p1 {
using namespace test_previs_shared;
TEST_F(PrevisLoadOrderTest, ComputesInputsFromRealIndexes) {
  const std::filesystem::path paths[] = {write("Previs.esp", make_previs_plugin())};
  const auto env = fo4::env::Environment::load(paths);
  fo4::previs::LoadOrderIndexes indexes;
  indexes.cdx_row = [](std::size_t, const fo4::previs::CdxCellTarget& target) {
    return std::optional<bool>{target.cell.local().value() == 0x801u};
  };
  indexes.missing_oc_nifs = [](const fo4::FormKey&, std::span<const std::uint32_t>) {
    return std::optional<std::uint32_t>{0u};
  };
  indexes.uvd = [](const fo4::FormKey& cell) {
    fo4::previs::TomeLookup answer;
    answer.checked = true;
    answer.found = cell.local().value() == 0x801u;
    return answer;
  };
  const auto report = fo4::previs::diagnose_load_order(env, indexes);
  ASSERT_EQ(report.size(), 3u);
  const auto* visi = find_cell(report, 0x800u);
  ASSERT_NE(visi, nullptr);
  EXPECT_TRUE(visi->input.has_visi);
  EXPECT_TRUE(visi->input.has_rvis);
  EXPECT_TRUE(visi->input.has_xpri);
  EXPECT_TRUE(visi->input.uvd_checked);
  EXPECT_TRUE(visi->input.has_uvd);
  EXPECT_FALSE(visi->status.broken);
  EXPECT_FALSE(visi->status.skip_unsupported);
  const auto* pcmb = find_cell(report, 0x801u);
  ASSERT_NE(pcmb, nullptr);
  EXPECT_TRUE(pcmb->input.has_pcmb);
  EXPECT_TRUE(pcmb->input.has_xcri);
  EXPECT_TRUE(pcmb->input.has_cdx_row);
  EXPECT_FALSE(pcmb->status.broken);
  EXPECT_FALSE(pcmb->status.skip_unsupported);
  const auto* bad = find_cell(report, 0x802u);
  ASSERT_NE(bad, nullptr);
  EXPECT_TRUE(bad->status.broken);
  EXPECT_NE(find_issue(bad->status.issues, fo4::previs::PrevisIssue::xcri_malformed), nullptr);
}
TEST_F(PrevisLoadOrderTest, UnreadableTomeIsReportedAsUnreadableNotInvalid) {
  const std::filesystem::path paths[] = {write("Previs.esp", make_previs_plugin())};
  const auto env = fo4::env::Environment::load(paths);
  fo4::previs::LoadOrderIndexes indexes;
  indexes.uvd = [](const fo4::FormKey&) {
    fo4::previs::TomeLookup answer;
    answer.checked = true;
    answer.found = true;
    answer.read_failed = true;
    return answer;
  };
  const auto report = fo4::previs::diagnose_load_order(env, indexes);
  const auto* visi = find_cell(report, 0x800u);
  ASSERT_NE(visi, nullptr);
  EXPECT_TRUE(visi->input.uvd_unreadable);
  EXPECT_FALSE(visi->input.uvd_valid);
  EXPECT_TRUE(visi->status.broken);
  EXPECT_NE(find_issue(visi->status.issues, fo4::previs::PrevisIssue::tome_unreadable), nullptr);
  EXPECT_EQ(find_issue(visi->status.issues, fo4::previs::PrevisIssue::tome_invalid), nullptr);
}
TEST_F(PrevisLoadOrderTest, MissingIndexesBecomeSkips) {
  const std::filesystem::path paths[] = {write("Previs.esp", make_previs_plugin())};
  const auto env = fo4::env::Environment::load(paths);
  fo4::previs::LoadOrderIndexes indexes;  // all null: nothing checked
  const auto report = fo4::previs::diagnose_load_order(env, indexes);
  ASSERT_EQ(report.size(), 3u);
  const auto* visi = find_cell(report, 0x800u);
  ASSERT_NE(visi, nullptr);
  EXPECT_TRUE(visi->input.has_visi);
  EXPECT_FALSE(visi->input.uvd_checked);
  EXPECT_FALSE(visi->status.broken);
  EXPECT_TRUE(visi->status.skip_unsupported);
  const auto* pcmb = find_cell(report, 0x801u);
  ASSERT_NE(pcmb, nullptr);
  EXPECT_FALSE(pcmb->status.broken);
  EXPECT_TRUE(pcmb->status.skip_unsupported);
}
TEST_F(PrevisLoadOrderTest, OverrideWithoutPrevisSkips) {
  fo4::test::ByteWriter xcri;
  xcri.u32(1);
  xcri.u32(2);
  xcri.u32(0x55);
  xcri.u32(0x810);
  xcri.u32(0x56);
  const auto make_cell = [&xcri](std::uint32_t local) {
    return en::rec("CELL", local, {{"DATA", {std::byte{0x01}, std::byte{0}}}, {"PCMB", {std::byte{0x34}, std::byte{0x12}}}, {"XCRI", xcri.bytes}});
  };
  const auto base_plugin = en::make_plugin({}, {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, {make_cell(0x800)})})})});
  const auto patch_plugin = en::make_plugin( {"Base.esm"}, {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, {make_cell(0x800), make_cell(0x801)})})})});
  const std::filesystem::path paths[] = {write("Base.esm", base_plugin), write("Patch.esp", patch_plugin)};
  const auto env = fo4::env::Environment::load(paths);
  fo4::previs::LoadOrderIndexes indexes;
  indexes.cdx_row = [](std::size_t, const fo4::previs::CdxCellTarget&) {
    return std::optional<bool>{false};
  };
  indexes.missing_oc_nifs = [](const fo4::FormKey&, std::span<const std::uint32_t>) {
    return std::optional<std::uint32_t>{0u};
  };
  indexes.plugin_ships_previs = [](std::size_t plugin) { return plugin == 0; };
  const auto report = fo4::previs::diagnose_load_order(env, indexes);
  ASSERT_EQ(report.size(), 2u);
  const auto* overridden = find_cell(report, 0x800u);
  ASSERT_NE(overridden, nullptr);
  EXPECT_TRUE(overridden->status.skip_unsupported);
  EXPECT_FALSE(overridden->status.broken);
  ASSERT_EQ(overridden->status.skips.size(), 1u);
  EXPECT_EQ(overridden->status.skips.front(), "override with no previs of its own: engine behaviour unverified");
  const auto* own = find_cell(report, 0x801u);
  ASSERT_NE(own, nullptr);
  EXPECT_TRUE(own->status.broken);
  EXPECT_FALSE(own->status.skip_unsupported);
  EXPECT_TRUE(overridden->status.issues.empty());
}
TEST_F(PrevisLoadOrderTest, OverrideWithoutPrevisKeepsStalePcmb) {
  fo4::test::ByteWriter xcri;
  xcri.u32(1);
  xcri.u32(2);
  xcri.u32(0x55);
  xcri.u32(0x810);
  xcri.u32(0x56);
  const auto base_cell = en::rec("CELL", 0x800);
  const auto patch_cell = en::rec("CELL", 0x800, {{"DATA", {std::byte{0x01}, std::byte{0x00}}}, {"PCMB", {std::byte{0x6F}, std::byte{0x30}}},
                                   {"XCRI", xcri.bytes}});
  const auto child = en::rec("REFR", 0x01000801, {}, 0, 131, 0x3070);
  const auto base_plugin = en::make_plugin({}, {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, {base_cell})})})});
  const auto patch_plugin = en::make_plugin( {"Base.esm"}, {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, {patch_cell, en::grp(0x00000800u, 6,
                                          {en::grp(0x00000800u, 9, {child})})})})})});
  const std::filesystem::path paths[]{write("Base.esm", base_plugin), write("Patch.esp", patch_plugin)};
  const auto env = fo4::env::Environment::load(paths);
  fo4::previs::LoadOrderIndexes indexes;
  indexes.cdx_row = [](std::size_t, const fo4::previs::CdxCellTarget&) {
    return std::optional<bool>{false};
  };
  indexes.missing_oc_nifs = [](const fo4::FormKey&, std::span<const std::uint32_t>) {
    return std::optional<std::uint32_t>{3u};
  };
  indexes.plugin_ships_previs = [](std::size_t plugin) { return plugin == 0; };
  const auto report = fo4::previs::diagnose_load_order(env, indexes);
  ASSERT_EQ(report.size(), 1u);
  const auto& status = report.front().status;
  EXPECT_TRUE(status.outdated);
  ASSERT_EQ(status.outdated_issues.size(), 1u);
  EXPECT_NE(find_issue(status.outdated_issues, fo4::previs::PrevisIssue::pcmb_stale), nullptr);
  EXPECT_TRUE(status.skip_unsupported);
  ASSERT_EQ(status.skips.size(), 1u);
  EXPECT_EQ(status.skips.front(), "override with no previs of its own: engine behaviour unverified");
  EXPECT_FALSE(status.broken);
  EXPECT_TRUE(status.issues.empty());
}
TEST_F(PrevisLoadOrderTest, LightPluginIsSkipped) {
  const auto cell = en::rec("CELL", 0x800, {{"DATA", {std::byte{0x01}, std::byte{0x00}}}, {"PCMB", {std::byte{0x6F}, std::byte{0x30}}}});
  const auto plugin_path = write("Light.esl", en::make_plugin({}, {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, {cell})})})}));
  const std::filesystem::path paths[]{plugin_path};
  const auto env = fo4::env::Environment::load(paths);
  ASSERT_EQ(env.plugins().size(), 1u);
  EXPECT_TRUE(env.plugins().front().kind == fo4::PluginKind::light);
  const auto report = fo4::previs::diagnose_load_order(env, fo4::previs::LoadOrderIndexes{});
  ASSERT_EQ(report.size(), 1u);
  EXPECT_TRUE(report.front().status.skip_unsupported);
  EXPECT_FALSE(report.front().status.broken);
  ASSERT_EQ(report.front().status.skips.size(), 1u);
  EXPECT_EQ(report.front().status.skips.front(), "light plugin layout not measured");
}
TEST_F(PrevisLoadOrderTest, MissingBaseGameMarksNifIndexIncomplete) {
  const auto plugin_path = write("Patch.esp", en::make_plugin({}, {}));
  const std::filesystem::path paths[]{plugin_path};
  const auto env = fo4::env::Environment::load(paths);
  const std::filesystem::path roots[]{root_};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  bool named = false;
  for (const auto& problem : data.summary().problems) { if (problem.find("Fallout4.esm is absent") != std::string::npos) named = true; }
  EXPECT_TRUE(named);
  const auto indexes = data.indexes();
  const auto cell = fo4::FormKey{env.plugins().front().key, fo4::LocalFormId{0x800}};
  const std::uint32_t ids[]{0x50u};
  EXPECT_FALSE(indexes.missing_oc_nifs(cell, ids).has_value());
  const auto csg = indexes.csg_rows(cell, ids);
  ASSERT_TRUE(csg.has_value());
  EXPECT_FALSE(csg->checked);
  EXPECT_FALSE(csg->broken);
  EXPECT_FALSE(csg->not_run);
  EXPECT_TRUE(csg->issues.empty());
}
TEST_F(PrevisLoadOrderTest, DecodeFailureBecomesSkip) {
  const auto cell = en::rec("CELL", 0x800, {{"DATA", {std::byte{0x01}, std::byte{0x00}}}, {"VISI", {std::byte{0x34}, std::byte{0x12}}},
                             {"VISI", {std::byte{0x34}, std::byte{0x13}}}});
  const auto plugin_path = write("Broken.esp", en::make_plugin({}, {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, {cell})})})}));
  const std::filesystem::path paths[]{plugin_path};
  const auto env = fo4::env::Environment::load(paths);
  const auto report = fo4::previs::diagnose_load_order(env, fo4::previs::LoadOrderIndexes{});
  ASSERT_EQ(report.size(), 1u);
  EXPECT_TRUE(report.front().status.skip_unsupported);
  EXPECT_FALSE(report.front().status.broken);
  ASSERT_FALSE(report.front().status.skips.empty());
  EXPECT_NE(report.front().status.skips.front().find("CELL failed to decode"), std::string::npos);
}
TEST_F(PrevisLoadOrderTest, UnreadableCdxStillCountsAsShippedContainer) {
  const auto plugin_path = write("Patch.esp", en::make_plugin({}, {}));
  write("Patch.cdx", std::vector<std::byte>{std::byte{'x'}, std::byte{'x'}, std::byte{'x'}, std::byte{'x'}, std::byte{0}, std::byte{0},
                                            std::byte{0}, std::byte{0}});
  const std::filesystem::path paths[]{plugin_path};
  const auto env = fo4::env::Environment::load(paths);
  const auto plugin = env.find_plugin("Patch.esp");
  ASSERT_TRUE(plugin.has_value());
  const std::filesystem::path roots[]{root_};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  const auto indexes = data.indexes();
  EXPECT_TRUE(indexes.plugin_ships_previs(*plugin));
  bool named = false;
  for (const auto& problem : data.summary().problems) { if (problem.find("CDX invalid for Patch.esp") != std::string::npos) named = true; }
  EXPECT_TRUE(named);
  const auto cell = fo4::FormKey{env.plugins().front().key, fo4::LocalFormId{0x800}};
  EXPECT_FALSE( indexes.cdx_row(*plugin, fo4::previs::CdxCellTarget{std::nullopt, std::nullopt, cell}) .has_value());
}
TEST_F(PrevisLoadOrderTest, ScanRootsLetsTheHigherRootWinTheSamePath) {
  const auto low = root_ / "low";
  const auto high = root_ / "high";
  std::filesystem::create_directories(low);
  std::filesystem::create_directories(high);
  const auto put = [](const std::filesystem::path& dir, const std::string& name, const std::vector<std::byte>& bytes) {
    std::ofstream stream(dir / name, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  };
  const auto base_path = write("Base.esm", en::make_plugin({}, {}));
  const auto patch_path = write("Patch.esp", en::make_plugin({"Base.esm"}, {}));
  const auto base_text = base_path.string();
  const auto patch_text = patch_path.string();
  const char* const plugin_paths[]{base_text.c_str(), patch_text.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(plugin_paths, 2, &env), RADICLE_STATUS_OK) << radicle_last_error();
  fo4::previs::CdxFile low_cdx;
  fo4::previs::CdxFile high_cdx;
  high_cdx.rows.push_back({0x80u, 0x01000800u, 0u, 0u});
  put(low, "Patch.cdx", fo4::previs::write_cdx(low_cdx));
  put(high, "Patch.cdx", fo4::previs::write_cdx(high_cdx));
  const auto low_text = low.string();
  const auto high_text = high.string();
  const auto rows_after_scan = [&](const char* const* roots, std::size_t count) {
    radicle_previs_report* report = nullptr;
    EXPECT_EQ(radicle_previs_scan_roots(env, roots, count, &report), RADICLE_STATUS_OK) << radicle_last_error();
    radicle_previs_summary summary{};
    if (report != nullptr) { EXPECT_EQ(radicle_previs_report_summary(report, &summary), RADICLE_STATUS_OK); }
    radicle_previs_report_destroy(report);
    EXPECT_EQ(summary.cdx_files, count);
    return summary.cdx_rows;
  };
  const char* const low_to_high[]{low_text.c_str(), high_text.c_str()};
  const char* const high_to_low[]{high_text.c_str(), low_text.c_str()};
  EXPECT_EQ(rows_after_scan(low_to_high, 2), 1u);
  EXPECT_EQ(rows_after_scan(high_to_low, 2), 0u);

  radicle_previs_report* report = nullptr;
  EXPECT_EQ(radicle_previs_scan_roots(env, low_to_high, 0, &report), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_previs_scan_roots(env, nullptr, 2, &report), RADICLE_STATUS_INVALID_ARGUMENT);
  const char* const with_null[]{low_text.c_str(), nullptr};
  EXPECT_EQ(radicle_previs_scan_roots(env, with_null, 2, &report), RADICLE_STATUS_INVALID_ARGUMENT);
  const auto missing_text = (root_ / "absent").string();
  const char* const with_missing[]{low_text.c_str(), missing_text.c_str()};
  EXPECT_EQ(radicle_previs_scan_roots(env, with_missing, 2, &report), RADICLE_STATUS_IO_ERROR);
  EXPECT_EQ(report, nullptr);
  EXPECT_EQ(radicle_previs_scan_roots(nullptr, low_to_high, 2, &report), RADICLE_STATUS_INVALID_ARGUMENT);
  radicle_env_destroy(env);
}
TEST_F(PrevisLoadOrderTest, HigherAssetRootWins) {
  const auto low = root_ / "low";
  const auto high = root_ / "high";
  std::filesystem::create_directories(low);
  std::filesystem::create_directories(high);
  const auto put = [](const std::filesystem::path& dir, const std::string& name, const std::vector<std::byte>& bytes) {
    const auto path = dir / name;
    std::filesystem::create_directories(path.parent_path());
    std::ofstream stream(path, std::ios::binary | std::ios::trunc);
    stream.write(reinterpret_cast<const char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
  };
  const auto plugin_path = write("Fallout4.esm", en::make_plugin({}, {}));
  const auto patch_path = write("Patch.esp", en::make_plugin({"Fallout4.esm"}, {}));
  const std::filesystem::path paths[]{plugin_path, patch_path};
  const auto env = fo4::env::Environment::load(paths);
  const auto plugin = env.find_plugin("Patch.esp");
  ASSERT_TRUE(plugin.has_value());
  const auto cell = fo4::FormKey{env.plugins()[*plugin].key, fo4::LocalFormId{0x800}};
  fo4::previs::CdxFile low_cdx;
  fo4::previs::CdxFile high_cdx;
  high_cdx.rows.push_back({0x80u, 0x01000800u, 0u, 0u});
  put(low, "Patch.cdx", fo4::previs::write_cdx(low_cdx));
  put(high, "Patch.cdx", fo4::previs::write_cdx(high_cdx));
  fo4::previs::CsgFile good_csg;
  good_csg.rows.push_back(fo4::previs::CsgRow{});
  good_csg.chunks.push_back({std::byte{0x78}, std::byte{0x9C}, std::byte{0x03}, std::byte{0x00},
                             std::byte{0x00}, std::byte{0x00}, std::byte{0x00}, std::byte{0x01}});
  auto bad_csg = fo4::previs::write_csg(good_csg);
  bad_csg[0] = std::byte{'x'};
  put(low, "Patch - Geometry.csg", bad_csg);
  put(high, "Patch - Geometry.csg", fo4::previs::write_csg(good_csg));
  auto bad_tome = make_uvd_bytes("T 512.0 SO 128.0");
  bad_tome[4] = static_cast<std::byte>(std::to_integer<int>(bad_tome[4]) ^ 0xFF);
  put(low, "Vis/Patch.esp/00000800.uvd", bad_tome);
  put(high, "Vis/Patch.esp/00000800.uvd", make_uvd_bytes("T 512.0 SO 128.0"));
  put(high, "Meshes/PreCombined/Patch.esp/00000800_00000050_OC.nif", std::vector<std::byte>{std::byte{1}});
  put(high, "Meshes/PreCombined/Fallout4.esm/00000800_00000050_OC.nif", std::vector<std::byte>{std::byte{1}});
  const std::filesystem::path roots[]{low, high};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  const auto indexes = data.indexes();
  const auto cdx = indexes.cdx_row(*plugin, fo4::previs::CdxCellTarget{std::nullopt, std::nullopt, cell});
  ASSERT_TRUE(cdx.has_value());
  EXPECT_TRUE(*cdx);
  const auto tome = indexes.uvd(cell);
  EXPECT_TRUE(tome.checked);
  EXPECT_TRUE(tome.found);
  ASSERT_TRUE(tome.issues.empty()) << tome.issues.front();
  const std::uint32_t ids[]{0x50u};
  const auto missing = indexes.missing_oc_nifs(cell, ids);
  ASSERT_TRUE(missing.has_value());
  EXPECT_EQ(*missing, 0u);
  // Detects: a plugin whose geometry check cannot run must not answer silence.
  const auto no_container = indexes.csg_rows(fo4::FormKey{env.plugins()[0].key, fo4::LocalFormId{0x800}}, ids);
  ASSERT_TRUE(no_container.has_value());
  EXPECT_TRUE(no_container->not_run);
  EXPECT_FALSE(no_container->checked);
  ASSERT_EQ(no_container->issues.size(), 1u);
  EXPECT_NE(no_container->issues.front().find("ships no Geometry.csg"), std::string::npos);
  const auto unreadable_oc = indexes.csg_rows(cell, ids);
  ASSERT_TRUE(unreadable_oc.has_value());
  EXPECT_TRUE(unreadable_oc->not_run);
  EXPECT_FALSE(unreadable_oc->broken);
  ASSERT_EQ(unreadable_oc->issues.size(), 1u);
  EXPECT_NE(unreadable_oc->issues.front().find("could not be read"), std::string::npos);
  EXPECT_TRUE(indexes.plugin_ships_previs(*plugin));
  ASSERT_TRUE(data.summary().problems.empty()) << data.summary().problems.front();
}
TEST_F(PrevisLoadOrderTest, UnindexableCsgSkipsTheGeometryCheck) {
  const auto plugin_path = write("Fallout4.esm", en::make_plugin({}, {}));
  const auto patch_path = write("Patch.esp", en::make_plugin({"Fallout4.esm"}, {}));
  const std::filesystem::path paths[]{plugin_path, patch_path};
  const auto env = fo4::env::Environment::load(paths);
  const auto plugin = env.find_plugin("Patch.esp");
  ASSERT_TRUE(plugin.has_value());
  const auto cell = fo4::FormKey{env.plugins()[*plugin].key, fo4::LocalFormId{0x800}};
  fo4::previs::CsgFile truncated;
  truncated.rows.push_back(fo4::previs::CsgRow{});
  truncated.chunks.push_back({std::byte{0x78}, std::byte{0x9C}, std::byte{0x03}, std::byte{0x00}});
  write("Patch - Geometry.csg", fo4::previs::write_csg(truncated));
  std::filesystem::create_directories(root_ / "Meshes/PreCombined/Patch.esp");
  write("Meshes/PreCombined/Patch.esp/00000800_00000050_OC.nif", std::vector<std::byte>{std::byte{1}});
  const std::filesystem::path roots[]{root_};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  const auto indexes = data.indexes();
  const std::uint32_t ids[]{0x50u};
  const auto answer = indexes.csg_rows(cell, ids);
  ASSERT_TRUE(answer.has_value());
  EXPECT_TRUE(answer->not_run);
  EXPECT_FALSE(answer->checked);
  EXPECT_FALSE(answer->broken);
  ASSERT_EQ(answer->issues.size(), 1u);
  EXPECT_NE(answer->issues.front().find("cannot be indexed"), std::string::npos);
}
TEST_F(PrevisLoadOrderTest, PsgIsReportedUnsupportedAndNotCountedAsCsg) {
  const auto plugin_path = write("Patch.esp", en::make_plugin({}, {}));
  const std::filesystem::path paths[]{plugin_path};
  const auto env = fo4::env::Environment::load(paths);
  write("Patch.psg", std::vector<std::byte>{std::byte{1}, std::byte{2}, std::byte{3}});
  const std::filesystem::path roots[]{root_};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  bool psg_problem = false;
  for (const auto& problem : data.summary().problems) { if (problem.find(".psg") != std::string::npos) psg_problem = true; }
  EXPECT_TRUE(psg_problem);
  EXPECT_EQ(data.summary().csg_files, 0u);
}
TEST_F(PrevisLoadOrderTest, ArchiveEntryLosesToLooseFile) {
  const auto base_path = write("Fallout4.esm", en::make_plugin({}, {}));
  const auto patch_path = write("Patch.esp", en::make_plugin({"Fallout4.esm"}, {}));
  const std::filesystem::path paths[]{base_path, patch_path};
  const auto env = fo4::env::Environment::load(paths);
  const auto base = env.find_plugin("Fallout4.esm");
  const auto patch = env.find_plugin("Patch.esp");
  ASSERT_TRUE(base.has_value());
  ASSERT_TRUE(patch.has_value());
  auto bad_tome = make_uvd_bytes("T 512.0 SO 128.0");
  bad_tome[4] = static_cast<std::byte>(std::to_integer<int>(bad_tome[4]) ^ 0xFF);
  fo4::archive::Ba2GeneralArchive archive;
  archive.has_string_table = true;
  fo4::archive::Ba2GeneralEntry tome_entry;
  tome_entry.path = "Vis/Patch.ESP/00000802.uvd";
  tome_entry.chunks.push_back(fo4::archive::make_stored_ba2_chunk(bad_tome));
  fo4::archive::Ba2GeneralEntry nif_entry;
  nif_entry.path = "Meshes/PreCombined/00000802_00000060_OC.NIF";
  nif_entry.chunks.push_back(fo4::archive::make_stored_ba2_chunk( std::vector<std::byte>{std::byte{1}}));
  fo4::archive::Ba2GeneralEntry broken_entry;
  broken_entry.path = "Meshes/PreCombined/not-a-cell.nif";
  broken_entry.chunks.push_back(fo4::archive::make_stored_ba2_chunk( std::vector<std::byte>{std::byte{2}}));
  archive.entries = {tome_entry, nif_entry, broken_entry};
  fo4::archive::write_ba2_general_file(archive, root_ / "Patch.ba2");
  const auto loose = root_ / "Vis" / "Patch.esp";
  std::filesystem::create_directories(loose);
  std::ofstream stream(loose / "00000802.uvd", std::ios::binary | std::ios::trunc);
  const auto good_tome = make_uvd_bytes("T 512.0 SO 128.0");
  stream.write(reinterpret_cast<const char*>(good_tome.data()), static_cast<std::streamsize>(good_tome.size()));
  stream.close();
  const std::filesystem::path roots[]{root_};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  const auto indexes = data.indexes();
  const auto patch_cell = fo4::FormKey{env.plugins()[*patch].key, fo4::LocalFormId{0x802}};
  const auto tome = indexes.uvd(patch_cell);
  EXPECT_TRUE(tome.checked);
  EXPECT_TRUE(tome.found);
  ASSERT_TRUE(tome.issues.empty()) << tome.issues.front();
  const auto base_cell = fo4::FormKey{env.plugins()[*base].key, fo4::LocalFormId{0x802}};
  const std::uint32_t ids[]{0x60u};
  const auto missing = indexes.missing_oc_nifs(base_cell, ids);
  ASSERT_TRUE(missing.has_value());
  EXPECT_EQ(*missing, 0u);
  EXPECT_EQ(data.summary().oc_nif_files, 1u);
}
TEST_F(PrevisLoadOrderTest, LaterLoadedArchiveWinsOverSortedFirstArchive) {
  const auto base_path = write("Fallout4.esm", en::make_plugin({}, {}));
  const auto mod_path = write("ZMod.esp", en::make_plugin({"Fallout4.esm"}, {}));
  const std::filesystem::path paths[]{base_path, mod_path};
  const auto env = fo4::env::Environment::load(paths);
  const auto mod = env.find_plugin("ZMod.esp");
  ASSERT_TRUE(mod.has_value());
  auto bad_tome = make_uvd_bytes("T 512.0 SO 128.0");
  bad_tome[4] = static_cast<std::byte>(std::to_integer<int>(bad_tome[4]) ^ 0xFF);
  write_tome_archive(root_ / "Fallout4 - Main.ba2", "Vis/ZMod.esp/00000803.uvd", bad_tome);
  write_tome_archive(root_ / "ZMod.ba2", "Vis/ZMod.esp/00000803.uvd", make_uvd_bytes("T 512.0 SO 128.0"));
  const std::filesystem::path roots[]{root_};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  const auto tome = data.indexes().uvd(fo4::FormKey{env.plugins()[*mod].key, fo4::LocalFormId{0x803}});
  EXPECT_TRUE(tome.found);
  ASSERT_TRUE(tome.issues.empty()) << tome.issues.front();
}
TEST_F(PrevisLoadOrderTest, LooseTomeBeatsEveryArchiveCopyInItsRoot) {
  const auto base_path = write("Fallout4.esm", en::make_plugin({}, {}));
  const auto mod_path = write("ZMod.esp", en::make_plugin({"Fallout4.esm"}, {}));
  const std::filesystem::path paths[]{base_path, mod_path};
  const auto env = fo4::env::Environment::load(paths);
  const auto mod = env.find_plugin("ZMod.esp");
  ASSERT_TRUE(mod.has_value());
  auto bad_tome = make_uvd_bytes("T 512.0 SO 128.0");
  bad_tome[4] = static_cast<std::byte>(std::to_integer<int>(bad_tome[4]) ^ 0xFF);
  write_tome_archive(root_ / "Fallout4 - Main.ba2", "Vis/ZMod.esp/00000803.uvd", bad_tome);
  write_tome_archive(root_ / "ZMod.ba2", "Vis/ZMod.esp/00000803.uvd", bad_tome);
  std::filesystem::create_directories(root_ / "Vis" / "ZMod.esp");
  write("Vis/ZMod.esp/00000803.uvd", make_uvd_bytes("T 512.0 SO 128.0"));
  const std::filesystem::path roots[]{root_};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  const auto tome = data.indexes().uvd(fo4::FormKey{env.plugins()[*mod].key, fo4::LocalFormId{0x803}});
  EXPECT_TRUE(tome.found);
  ASSERT_TRUE(tome.issues.empty()) << tome.issues.front();
}
TEST_F(PrevisLoadOrderTest, OcNifLookupFollowsTheWinningPlugin) {
  const auto base_cell = en::rec("CELL", 0x800);
  const auto mod_cell = en::rec("CELL", 0x800, {{"DATA", {std::byte{0x01}, std::byte{0x00}}}});
  const auto base_plugin = en::make_plugin({}, {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, {base_cell})})})});
  const auto mod_plugin = en::make_plugin( {"Fallout4.esm"}, {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, {mod_cell})})})});
  const std::filesystem::path paths[]{write("Fallout4.esm", base_plugin), write("Mod.esp", mod_plugin)};
  const auto env = fo4::env::Environment::load(paths);
  std::filesystem::create_directories(root_ / "Meshes" / "PreCombined" / "Mod.esp");
  write("Meshes/PreCombined/Mod.esp/00000800_00000050_OC.NIF", std::vector<std::byte>{std::byte{1}});
  std::filesystem::create_directories(root_ / "Meshes" / "PreCombined" / "Fallout4.esm");
  write("Meshes/PreCombined/Fallout4.esm/00000800_00000051_OC.NIF", std::vector<std::byte>{std::byte{1}});
  const std::filesystem::path roots[]{root_};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  const auto base = env.find_plugin("Fallout4.esm");
  ASSERT_TRUE(base.has_value());
  const auto cell = fo4::FormKey{env.plugins()[*base].key, fo4::LocalFormId{0x800}};
  const std::uint32_t ids[]{0x50u, 0x51u};
  const auto missing = data.indexes().missing_oc_nifs(cell, ids);
  ASSERT_TRUE(missing.has_value());
  EXPECT_EQ(*missing, 0u);
  const std::uint32_t with_absent[]{0x50u, 0x51u, 0x52u};
  EXPECT_EQ(data.indexes().missing_oc_nifs(cell, with_absent).value_or(0u), 1u);
}
TEST_F(PrevisLoadOrderTest, CsgCheckFollowsTheWinningPlugin) {
  const auto base_cell = en::rec("CELL", 0x800);
  const auto mod_cell = en::rec("CELL", 0x800, {{"DATA", {std::byte{0x01}, std::byte{0x00}}}});
  const auto base_plugin = en::make_plugin({}, {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, {base_cell})})})});
  const auto mod_plugin = en::make_plugin( {"Fallout4.esm"}, {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, {mod_cell})})})});
  const std::filesystem::path paths[]{write("Fallout4.esm", base_plugin), write("Mod.esp", mod_plugin)};
  const auto env = fo4::env::Environment::load(paths);
  std::filesystem::create_directories(root_ / "Meshes" / "PreCombined" / "Mod.esp");
  write("Meshes/PreCombined/Mod.esp/00000800_00000050_OC.NIF", std::vector<std::byte>{std::byte{1}});
  std::filesystem::create_directories(root_ / "Meshes" / "PreCombined" / "Fallout4.esm");
  write("Meshes/PreCombined/Fallout4.esm/00000800_00000050_OC.NIF", std::vector<std::byte>{std::byte{1}});
  fo4::previs::CsgFile truncated;
  truncated.rows.push_back(fo4::previs::CsgRow{});
  truncated.chunks.push_back({std::byte{0x78}, std::byte{0x9C}, std::byte{0x03}, std::byte{0x00}});
  write("Mod - Geometry.csg", fo4::previs::write_csg(truncated));
  const std::filesystem::path roots[]{root_};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  const auto base = env.find_plugin("Fallout4.esm");
  ASSERT_TRUE(base.has_value());
  const auto cell = fo4::FormKey{env.plugins()[*base].key, fo4::LocalFormId{0x800}};
  const std::uint32_t ids[]{0x50u};
  const auto answer = data.indexes().csg_rows(cell, ids);
  ASSERT_TRUE(answer.has_value());
  EXPECT_TRUE(answer->not_run);
  ASSERT_EQ(answer->issues.size(), 1u);
  EXPECT_NE(answer->issues.front().find("cannot be indexed"), std::string::npos);
}
TEST_F(PrevisLoadOrderTest, FolderlessOcNifIsCheckedAgainstTheContainerItsHashNames) {
  const auto answer = folderless_oc_answer(0u);
  ASSERT_TRUE(answer.has_value());
  EXPECT_TRUE(answer->checked);
  EXPECT_FALSE(answer->broken);
  EXPECT_FALSE(answer->not_run);
  EXPECT_TRUE(answer->issues.empty()) << answer->issues.front();
}
TEST_F(PrevisLoadOrderTest, FolderlessOcNifWithoutARowInItsHashedContainerIsBroken) {
  const auto answer = folderless_oc_answer(0x2000u);
  ASSERT_TRUE(answer.has_value());
  EXPECT_TRUE(answer->checked);
  EXPECT_TRUE(answer->broken);
  EXPECT_FALSE(answer->not_run);
  ASSERT_EQ(answer->issues.size(), 1u);
  EXPECT_NE(answer->issues.front().find("CSG has no row at stream offset 0 for OC id 80"), std::string::npos);
}
TEST_F(PrevisLoadOrderTest, UnreadableTomeIsNotReportedInvalid) {
  const auto base_path = write("Fallout4.esm", en::make_plugin({}, {}));
  const std::filesystem::path paths[]{base_path};
  const auto env = fo4::env::Environment::load(paths);
  const auto base = env.find_plugin("Fallout4.esm");
  ASSERT_TRUE(base.has_value());
  std::filesystem::create_directories(root_ / "Vis" / "Fallout4.esm");
  write("Vis/Fallout4.esm/00000802.uvd", make_uvd_bytes("T 512.0 SO 128.0"));
  const std::filesystem::path roots[]{root_};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  std::filesystem::remove(root_ / "Vis" / "Fallout4.esm" / "00000802.uvd");
  const auto tome = data.indexes().uvd(fo4::FormKey{env.plugins()[*base].key, fo4::LocalFormId{0x802}});
  EXPECT_TRUE(tome.found);
  EXPECT_TRUE(tome.read_failed);
  fo4::previs::CellPrevisInput input;
  input.has_visi = true;
  input.has_rvis = true;
  input.uvd_checked = true;
  input.has_uvd = true;
  input.uvd_unreadable = true;
  const auto status = fo4::previs::diagnose_cell(input);
  EXPECT_TRUE(status.broken);
  EXPECT_NE(find_issue(status.issues, fo4::previs::PrevisIssue::tome_unreadable), nullptr);
  EXPECT_EQ(find_issue(status.issues, fo4::previs::PrevisIssue::tome_invalid), nullptr);
}
TEST_F(PrevisLoadOrderTest, CaseInsensitiveLooseVisAndPrecombinedFolders) {
  const auto base_path = write("Fallout4.esm", en::make_plugin({}, {}));
  const auto patch_path = write("Patch.esp", en::make_plugin({"Fallout4.esm"}, {}));
  const std::filesystem::path paths[]{base_path, patch_path};
  const auto env = fo4::env::Environment::load(paths);
  const auto patch = env.find_plugin("Patch.esp");
  ASSERT_TRUE(patch.has_value());
  const auto tome = make_uvd_bytes("T 512.0 SO 128.0");
  std::filesystem::create_directories(root_ / "vis" / "Patch.esp");
  write("vis/Patch.esp/00000802.uvd", tome);
  std::filesystem::create_directories(root_ / "MESHeS" / "precombined" / "Patch.esp");
  write("MESHeS/precombined/Patch.esp/00000802_00000060_OC.NIF", oc_nif_stamped_with(0u));
  const std::filesystem::path roots[]{root_};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  const auto indexes = data.indexes();
  const auto patch_cell = fo4::FormKey{env.plugins()[*patch].key, fo4::LocalFormId{0x802}};
  const auto tome_answer = indexes.uvd(patch_cell);
  EXPECT_TRUE(tome_answer.checked);
  EXPECT_TRUE(tome_answer.found);
  ASSERT_TRUE(tome_answer.issues.empty()) << tome_answer.issues.front();
  const std::uint32_t ids[]{0x60u};
  const auto missing = indexes.missing_oc_nifs(patch_cell, ids);
  ASSERT_TRUE(missing.has_value());
  EXPECT_EQ(*missing, 0u);
}
TEST_F(PrevisLoadOrderTest, NamelessArchiveMakesAssetCoverageIncomplete) {
  const auto base_path = write("Fallout4.esm", en::make_plugin({}, {}));
  const std::filesystem::path paths[]{base_path};
  const auto env = fo4::env::Environment::load(paths);
  fo4::archive::Ba2GeneralArchive archive;
  archive.has_string_table = false;
  fo4::archive::Ba2GeneralEntry entry;
  entry.path = "Vis/Fallout4.esm/00000800.uvd";
  entry.chunks.push_back(fo4::archive::make_stored_ba2_chunk(make_uvd_bytes("T 512.0 SO 128.0")));
  archive.entries = {entry};
  fo4::archive::write_ba2_general_file(archive, root_ / "Fallout4 - Main.ba2");
  const std::filesystem::path roots[]{root_};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  const auto cell = fo4::FormKey{env.plugins().front().key, fo4::LocalFormId{0x800}};
  EXPECT_FALSE(data.indexes().uvd(cell).checked);
  const std::uint32_t ids[]{0x50u};
  EXPECT_FALSE(data.indexes().missing_oc_nifs(cell, ids).has_value());
}
TEST_F(PrevisLoadOrderTest, UnreadableGeneralArchiveMakesAssetCoverageIncomplete) {
  const auto base_path = write("Fallout4.esm", en::make_plugin({}, {}));
  const std::filesystem::path paths[]{base_path};
  const auto env = fo4::env::Environment::load(paths);
  const std::string header = std::string("BTDX\x01\x00\x00\x00", 8) + "GNRL";
  std::ofstream stream(root_ / "Fallout4 - Main.ba2", std::ios::binary);
  stream.write(header.data(), static_cast<std::streamsize>(header.size()));
  stream.close();
  const std::filesystem::path roots[]{root_};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  const auto cell = fo4::FormKey{env.plugins().front().key, fo4::LocalFormId{0x800}};
  EXPECT_FALSE(data.summary().problems.empty());
  EXPECT_FALSE(data.indexes().uvd(cell).checked);
  const std::uint32_t ids[]{0x50u};
  EXPECT_FALSE(data.indexes().missing_oc_nifs(cell, ids).has_value());
}
TEST_F(PrevisLoadOrderTest, SkipsNonGeneralArchiveEvenWhenItsContentsAreUnreadable) {
  const auto base_path = write("Fallout4.esm", en::make_plugin({}, {}));
  const std::filesystem::path paths[]{base_path};
  const auto env = fo4::env::Environment::load(paths);
  const std::string texture_header = std::string("BTDX\x01\x00\x00\x00", 8) + "DX10";
  std::ofstream stream(root_ / "Fallout4 - Textures.ba2", std::ios::binary);
  stream.write(texture_header.data(), static_cast<std::streamsize>(texture_header.size()));
  stream.close();
  const std::filesystem::path roots[]{root_};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  EXPECT_TRUE(data.summary().problems.empty());
}
TEST_F(PrevisLoadOrderTest, ArchiveOfAnUnloadedPluginIsNotScanned) {
  const auto base_path = write("Fallout4.esm", en::make_plugin({}, {}));
  const std::filesystem::path paths[]{base_path};
  const auto env = fo4::env::Environment::load(paths);
  write_tome_archive(root_ / "Unloaded.ba2", "Vis/Unloaded.esp/00000803.uvd", make_uvd_bytes("T 512.0 SO 128.0"));
  write_tome_archive(root_ / "Fallout4 - Main.ba2", "Vis/Fallout4.esm/00000804.uvd", make_uvd_bytes("T 512.0 SO 128.0"));
  const std::filesystem::path roots[]{root_};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  EXPECT_EQ(data.summary().tome_files, 1u);
}
TEST_F(PrevisLoadOrderTest, MalformedRvisStaysTolerantForWater) {
  const auto odd_size = en::rec( "CELL", 0x800, {{"DATA", {std::byte{0x01}, std::byte{0x00}}}, {"VISI", {std::byte{0x34}, std::byte{0x12}}},
       {"RVIS", {std::byte{0x01}}}, {"RVIS", en::bytes_of({0x801})}});
  const auto duplicate = en::rec( "CELL", 0x801, {{"DATA", {std::byte{0x01}, std::byte{0x00}}}, {"VISI", {std::byte{0x34}, std::byte{0x12}}},
       {"RVIS", en::bytes_of({0x802})}, {"RVIS", en::bytes_of({0x803})}});
  const auto plugin_path = write( "Tolerant.esp", en::make_plugin({}, {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, {odd_size, duplicate})})})}));
  const std::filesystem::path paths[]{plugin_path};
  const auto env = fo4::env::Environment::load(paths);
  const auto key = [&env](std::uint32_t local) {
    return fo4::FormKey{env.plugins()[0].key, fo4::LocalFormId{local}};
  };
  EXPECT_NO_THROW(fo4::env::resolve_water(env, *env.winner(key(0x800))));
  EXPECT_NO_THROW(fo4::env::resolve_water(env, *env.winner(key(0x801))));
  const auto report = fo4::previs::diagnose_load_order(env, fo4::previs::LoadOrderIndexes{});
  for (const auto local : {0x800u, 0x801u}) {
    const auto* entry = find_cell(report, local);
    ASSERT_NE(entry, nullptr);
    EXPECT_FALSE(entry->input.has_rvis);
    EXPECT_TRUE(entry->status.broken);
    EXPECT_NE(find_issue(entry->status.issues, fo4::previs::PrevisIssue::rvis_malformed), nullptr);
  }
}
TEST_F(PrevisLoadOrderTest, MalformedRvisIsBrokenWhileMissingRvisIsNot) {
  const auto malformed = en::rec("CELL", 0x800, {{"DATA", {std::byte{0x01}, std::byte{0x00}}}, {"RVIS", {std::byte{0x01}}}});
  const auto missing = en::rec("CELL", 0x801, {{"DATA", {std::byte{0x01}, std::byte{0x00}}}});
  const auto plugin_path = write( "Rvis.esp", en::make_plugin({}, {en::top("CELL", {en::grp(0, 2, {en::grp(0, 3, {malformed, missing})})})}));
  const std::filesystem::path paths[]{plugin_path};
  const auto env = fo4::env::Environment::load(paths);
  const auto report = fo4::previs::diagnose_load_order(env, fo4::previs::LoadOrderIndexes{});
  ASSERT_EQ(report.size(), 2u);
  const auto* bad = find_cell(report, 0x800u);
  ASSERT_NE(bad, nullptr);
  EXPECT_TRUE(bad->status.broken);
  EXPECT_NE(find_issue(bad->status.issues, fo4::previs::PrevisIssue::rvis_malformed), nullptr);
  const auto* absent = find_cell(report, 0x801u);
  ASSERT_NE(absent, nullptr);
  EXPECT_FALSE(absent->status.broken);
  EXPECT_EQ(find_issue(absent->status.issues, fo4::previs::PrevisIssue::rvis_malformed), nullptr);
}
TEST_F(PrevisLoadOrderTest, MalformedXcriReportedBroken) {
  const std::filesystem::path paths[] = {write("PrevisXcriVer.esp", make_xcri_version_plugin())};
  const auto env = fo4::env::Environment::load(paths);
  const auto report = fo4::previs::diagnose_load_order(env, fo4::previs::LoadOrderIndexes{});
  const auto* bad = find_cell(report, 0x901u);
  ASSERT_NE(bad, nullptr);
  EXPECT_TRUE(bad->status.broken);
  EXPECT_NE(find_issue(bad->status.issues, fo4::previs::PrevisIssue::xcri_malformed), nullptr);
  const auto* ok = find_cell(report, 0x900u);
  ASSERT_NE(ok, nullptr);
  EXPECT_FALSE(ok->status.broken);
}
TEST_F(PrevisLoadOrderTest, UnmeasuredXcriVersionSkips) {
  const std::filesystem::path paths[] = {write("PrevisXcriVer.esp", make_xcri_version_plugin())};
  const auto env = fo4::env::Environment::load(paths);
  const auto report = fo4::previs::diagnose_load_order(env, fo4::previs::LoadOrderIndexes{});
  const auto* entry = find_cell(report, 0x902u);
  ASSERT_NE(entry, nullptr);
  EXPECT_TRUE(entry->input.has_xcri);
  EXPECT_TRUE(entry->input.xcri_unmeasured_version);
  EXPECT_FALSE(entry->status.broken);
  EXPECT_TRUE(entry->status.skip_unsupported);
  ASSERT_FALSE(entry->status.skips.empty());
  EXPECT_EQ(entry->status.skips.front(), "XCRI form version not measured");
}
}  // namespace sec_test_previs_p1

namespace sec_test_previs_impact {
namespace {
using namespace fo4::test::envnode;
using fo4::FormKey;
using fo4::previs::ImpactCertainty;
using fo4::previs::previs_impact;
const std::vector<std::byte> k_stamp{std::byte{0x34}, std::byte{0x12}};
std::vector<Node> cell_with(std::uint32_t id, std::vector<Sub> subs, std::vector<Node> refs, std::uint32_t flags = 0) {
  subs.insert(subs.begin(), Sub{"DATA", {std::byte{0x01}, std::byte{0}}});
  std::vector<Node> out{rec("CELL", id, std::move(subs), flags)};
  if (!refs.empty()) out.push_back(grp(id, 6, {grp(id, 9, std::move(refs))}));
  return out;
}
Node ref(std::uint32_t id, std::uint16_t timestamp = 0) {
  return rec("REFR", id, {{"NAME", bytes_of({0x900})}}, 0, 131, timestamp);
}
std::vector<Sub> precombined() {
  return {{"PCMB", k_stamp}, {"VISI", k_stamp}, {"XCRI", bytes_of({1, 2, 0x55, 0x810, 0x56})}};
}
Node block(const std::vector<std::vector<Node>>& cells) {
  std::vector<Node> flat;
  for (const auto& cell : cells) flat.insert(flat.end(), cell.begin(), cell.end());
  return top("CELL", {grp(0, 2, {grp(0, 3, std::move(flat))})});
}
fo4::env::Environment load(fo4::test::TempDataDir& dir, const std::vector<std::string>& names) {
  std::vector<std::filesystem::path> paths;
  for (const auto& name : names) paths.push_back(dir.path() / name);
  return fo4::env::Environment::load(paths);
}
void write_base(fo4::test::TempDataDir& dir) {
  auto clustered = std::vector<Sub>{{"VISI", k_stamp}, {"RVIS", bytes_of({0x800})}};
  auto lone = std::vector<Sub>{{"VISI", k_stamp}, {"RVIS", bytes_of({0x804})}};
  dir.write("Base.esm", make_plugin({}, {block({cell_with(0x800, precombined(), {ref(0x810), ref(0x811)}),
                                    cell_with(0x803, clustered, {}), cell_with(0x804, lone, {}), cell_with(0x805, {}, {ref(0x850)})})}), 0);
}
}  // namespace
// Catches a missing cluster neighbour or an unsaved edit shown as certain: only a cell with previs must warn, and unsaved edits must be may.
TEST(PrevisImpact, UnsavedEditsOfPrecombinedCellsWarnAndNeighboursComeFromTheSharedRoot) {
  fo4::test::TempDataDir dir;
  write_base(dir);
  dir.write("Patch.esp", make_plugin({"Base.esm"}, {block({cell_with(0x800, precombined(), {ref(0x810, 0x100), ref(0x811, 0x100)}),
                                              cell_with(0x805, {}, {ref(0x850)})})}), 1);
  const auto env = load(dir, {"Base.esm", "Patch.esp"});
  const auto impact = previs_impact(env, *env.find_plugin("Patch.esp"));
  ASSERT_EQ(impact.size(), 2u);
  EXPECT_EQ(impact[0].cell, FormKey::parse("000800:Base.esm"));
  EXPECT_EQ(impact[0].certainty, ImpactCertainty::may);
  EXPECT_EQ(impact[0].edited, 2u);
  EXPECT_EQ(impact[0].reasons, (std::vector<std::string>{"precombined_reference_edited", "child_record_changed"}));
  EXPECT_EQ(impact[1].cell, FormKey::parse("000803:Base.esm"));
  EXPECT_EQ(impact[1].edited, 0u);
  EXPECT_EQ(impact[1].reasons, (std::vector<std::string>{"shares_cluster_tome:000800:Base.esm"}));
}
TEST(PrevisImpact, OnlyCellNarrowsTheScan) {
  fo4::test::TempDataDir dir;
  write_base(dir);
  dir.write("Patch.esp", make_plugin({"Base.esm"}, {block({cell_with(0x800, precombined(), {ref(0x810, 0x100)}), cell_with(0x805, {}, {ref(0x850)})})}), 1);
  const auto env = load(dir, {"Base.esm", "Patch.esp"});
  const auto index = *env.find_plugin("Patch.esp");
  EXPECT_TRUE(previs_impact(env, index, FormKey::parse("000805:Base.esm")).empty());
  EXPECT_EQ(previs_impact(env, index, FormKey::parse("000800:Base.esm")).size(), 2u);
}
// Catches a NoPreVis override shown as only possible: the existing detect rule must make it loses.
TEST(PrevisImpact, ACellOverrideThatDisablesPrevisLosesItByTheDetectRules) {
  fo4::test::TempDataDir dir;
  write_base(dir);
  dir.write("Patch.esp", make_plugin({"Base.esm"}, {block({cell_with(0x800, {}, {}, 0x80)})}), 1);
  const auto env = load(dir, {"Base.esm", "Patch.esp"});
  const auto impact = previs_impact(env, *env.find_plugin("Patch.esp"));
  ASSERT_EQ(impact.size(), 1u);
  EXPECT_EQ(impact[0].cell, FormKey::parse("000800:Base.esm"));
  EXPECT_EQ(impact[0].certainty, ImpactCertainty::loses);
  EXPECT_EQ(impact[0].reasons, (std::vector<std::string>{"previs_disabled_by_override", "pcmb_dropped_by_override"}));
}
// Catches an untimed override of a precombined reference shown as only possible: it must be loses.
TEST(PrevisImpact, AnUntimedOverrideOfAPrecombinedReferenceLosesItByTheDetectRules) {
  fo4::test::TempDataDir dir;
  write_base(dir);
  dir.write("Patch.esp", make_plugin({"Base.esm"}, {block({cell_with(0x800, precombined(), {ref(0x810)})})}), 1);
  const auto env = load(dir, {"Base.esm", "Patch.esp"});
  const auto impact = previs_impact(env, *env.find_plugin("Patch.esp"));
  ASSERT_EQ(impact.size(), 2u);
  EXPECT_EQ(impact[0].certainty, ImpactCertainty::loses);
  EXPECT_EQ(impact[0].reasons, (std::vector<std::string>{"pcmb_record_untimed", "precombined_reference_edited"}));
  EXPECT_EQ(impact[1].certainty, ImpactCertainty::may);
}
TEST(PrevisImpact, ACellRuleTheOtherWinnerBreaksIsNotBlamedOnThisPlugin) {
  fo4::test::TempDataDir dir;
  write_base(dir);
  dir.write("Edit.esp", make_plugin({"Base.esm"}, {block({cell_with(0x800, precombined(), {})})}), 1);
  dir.write("Later.esp", make_plugin({"Base.esm"}, {block({cell_with(0x800, {}, {}, 0x80)})}), 1);
  const auto env = load(dir, {"Base.esm", "Edit.esp", "Later.esp"});
  EXPECT_TRUE(previs_impact(env, *env.find_plugin("Edit.esp")).empty());
}
// Detects: a reference rule that another plugin's override fires being reported as this plugin's loses.
TEST(PrevisImpact, AReferenceRuleAnotherPluginsOverrideFiresIsNotBlamedOnThisPlugin) {
  fo4::test::TempDataDir dir;
  auto both = std::vector<Sub>{{"PCMB", k_stamp}, {"VISI", k_stamp}, {"XCRI", bytes_of({1, 4, 0x55, 0x810, 0x55, 0x811, 0x55})}};
  dir.write("Base.esm", make_plugin({}, {block({cell_with(0x800, both, {ref(0x810), ref(0x811)})})}), 0);
  dir.write("Edit.esp", make_plugin({"Base.esm"}, {block({cell_with(0x800, both, {ref(0x811, 0x100)})})}), 1);
  dir.write("Untimed.esp", make_plugin({"Base.esm"}, {block({cell_with(0x800, both, {ref(0x810)})})}), 1);
  const auto env = load(dir, {"Base.esm", "Edit.esp", "Untimed.esp"});
  const auto edit = previs_impact(env, *env.find_plugin("Edit.esp"));
  ASSERT_EQ(edit.size(), 1u);
  EXPECT_EQ(edit[0].cell, FormKey::parse("000800:Base.esm"));
  EXPECT_EQ(edit[0].certainty, ImpactCertainty::may);
  EXPECT_EQ(edit[0].reasons, (std::vector<std::string>{"precombined_reference_edited"}));
  const auto untimed = previs_impact(env, *env.find_plugin("Untimed.esp"));
  ASSERT_EQ(untimed.size(), 1u);
  EXPECT_EQ(untimed[0].certainty, ImpactCertainty::loses);
  EXPECT_EQ(untimed[0].reasons, (std::vector<std::string>{"pcmb_record_untimed", "precombined_reference_edited"}));
}
}  // namespace sec_test_previs_impact
