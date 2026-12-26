#include "esm_test_helpers.hpp"
#include "fo4/forms/effect_visuals.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"
#include "test_previs_real_fixture.hpp"
#include <filesystem>

namespace sec_test_previs_real_p1 {
using namespace test_previs_real_shared;
TEST(PrevisReal, CdxParsesAndRoundTrips) {
  const auto maybe_dir = data_dir_from_env();
  if (!maybe_dir) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  const fs::path& dir = *maybe_dir;
  const auto build = detect_game_build(dir);
  record_game_build(build);
  const std::map<std::string, std::size_t> expected_rows{
      {"fallout4.cdx", 1460027},   {"dlccoast.cdx", 427946},  {"dlcrobot.cdx", 76520},
      {"dlcnukaworld.cdx", 320839}, {"dlcworkshop01.cdx", 135}, {"dlcworkshop03.cdx", 43525}};
  std::size_t files = 0;
  std::set<std::string> seen;
  for (const auto& entry : fs::directory_iterator(dir)) {
    if (lowered(entry.path().extension().string()) != ".cdx") continue;
    SCOPED_TRACE(entry.path().string());
    const auto name = lowered(entry.path().filename().string());
    const auto bytes = read_bytes(entry.path());
    const auto issues = fo4::previs::validate_cdx(bytes);
    ASSERT_TRUE(issues.empty()) << issues.front();
    const auto file = fo4::previs::parse_cdx(bytes);
    EXPECT_EQ(fo4::previs::write_cdx(file), bytes);
    ++files;
    seen.insert(name);
    for (std::size_t i = 1; i < file.rows.size(); ++i) {
      const auto current = std::tie(file.rows[i].form, file.rows[i].key);
      const auto previous = std::tie(file.rows[i - 1].form, file.rows[i - 1].key);
      ASSERT_FALSE(current < previous) << "CDX rows descend at row " << i;
    }
    std::set<std::uint8_t> interior_kinds;
    for (const auto& row : file.rows) {
      ASSERT_LE(row.form >> 24u, 1u);
      if (fo4::previs::cdx_kind_is_interior(row.key)) {
        ASSERT_EQ(row.key >> 8u, 0u);
        interior_kinds.insert(fo4::previs::cdx_kind(row.key));
      }
    }
    for (const auto kind : interior_kinds) {
      EXPECT_TRUE(kind == 128 || kind == 129 || kind == 130 || kind == 131 || kind == 132 || kind == 134 || kind == 135 || kind == 136)
          << "unexpected interior kind " << static_cast<int>(kind);
    }
    if (exact_counts_known(build)) {
      const auto expected = expected_rows.find(name);
      ASSERT_NE(expected, expected_rows.end()) << "unexpected CDX file";
      EXPECT_EQ(file.rows.size(), expected->second);
    }
  }
  if (!exact_counts_known(build)) GTEST_SKIP() << "exact CDX counts are not measured for this build";
  EXPECT_EQ(files, 6u);
  EXPECT_EQ(seen.size(), 6u);
}
TEST(PrevisReal, CsgParsesAndRoundTrips) {
  const auto maybe_dir = data_dir_from_env();
  if (!maybe_dir) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  const fs::path& dir = *maybe_dir;
  const auto build = detect_game_build(dir);
  record_game_build(build);
  struct Expected {
    std::size_t rows;
    std::size_t chunks;
  };
  const std::map<std::string, Expected> expected_files{
      {"fallout4 - geometry.csg", {32370, 6841}}, {"dlccoast - geometry.csg", {14247, 2733}}, {"dlcnukaworld - geometry.csg", {14988, 2821}},
      {"dlcrobot - geometry.csg", {5290, 866}}, {"dlcworkshop03 - geometry.csg", {2956, 589}}, {"dlcworkshop01 - geometry.csg", {18, 1}}};
  std::size_t files = 0;
  std::size_t inflated_chunks = 0;
  for (const auto& entry : fs::directory_iterator(dir)) {
    const auto name = lowered(entry.path().filename().string());
    constexpr std::string_view k_csg_suffix = " - geometry.csg";
    if (name.size() < k_csg_suffix.size() || name.compare(name.size() - k_csg_suffix.size(), k_csg_suffix.size(), k_csg_suffix) != 0) { continue; }
    SCOPED_TRACE(entry.path().string());
    const auto bytes = read_bytes(entry.path());
    const auto issues = fo4::previs::validate_csg(bytes);
    ASSERT_TRUE(issues.empty()) << issues.front();
    const auto file = fo4::previs::parse_csg(bytes);
    EXPECT_EQ(fo4::previs::write_csg(file), bytes);
    ++files;
    for (std::size_t i = 0; i < file.chunks.size(); ++i) {
      const auto inflated = fo4::previs::decompress_csg_chunk(file.chunks[i]);
      ++inflated_chunks;
      if (i + 1 < file.chunks.size()) {
        ASSERT_EQ(inflated.size(), fo4::previs::k_csg_inflated_chunk_max);
      } else { ASSERT_LE(inflated.size(), fo4::previs::k_csg_inflated_chunk_max); }
    }
    if (exact_counts_known(build)) {
      const auto expected = expected_files.find(name);
      ASSERT_NE(expected, expected_files.end()) << "unexpected CSG file";
      EXPECT_EQ(file.rows.size(), expected->second.rows);
      EXPECT_EQ(file.chunks.size(), expected->second.chunks);
    }
  }
  RecordProperty("inflated_chunks", static_cast<int>(inflated_chunks));
  if (!exact_counts_known(build)) GTEST_SKIP() << "exact CSG counts are not measured for this build";
  EXPECT_EQ(files, 6u);
}
TEST(PrevisReal, PsgConversionReproducesTheShippedCsgBytes) {
  const auto maybe_dir = data_dir_from_env();
  if (!maybe_dir) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  constexpr std::size_t k_largest_chunks = 3000;
  std::size_t converted = 0;
  for (const auto& entry : fs::directory_iterator(*maybe_dir)) {
    const auto name = lowered(entry.path().filename().string());
    constexpr std::string_view k_csg_suffix = " - geometry.csg";
    if (name.size() < k_csg_suffix.size() || name.compare(name.size() - k_csg_suffix.size(), k_csg_suffix.size(), k_csg_suffix) != 0) { continue; }
    SCOPED_TRACE(entry.path().string());
    const auto bytes = read_bytes(entry.path());
    const auto file = fo4::previs::parse_csg(bytes);
    if (file.chunks.size() > k_largest_chunks) continue;
    fo4::previs::PsgFile psg;
    psg.rows = file.rows;
    psg.stream = fo4::previs::inflate_csg_stream(file);
    const auto psg_bytes = fo4::previs::write_psg(psg);
    ASSERT_TRUE(fo4::previs::validate_psg(psg_bytes).empty()) << fo4::previs::validate_psg(psg_bytes).front();
    EXPECT_EQ(fo4::previs::compress_psg(psg_bytes), bytes);
    ++converted;
  }
  EXPECT_GT(converted, 0u);
}
TEST(PrevisReal, CsgRowTableJudgesEveryShippedContainer) {
  const auto maybe_dir = data_dir_from_env();
  if (!maybe_dir) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  const fs::path& dir = *maybe_dir;
  const auto build = detect_game_build(dir);
  record_game_build(build);
  constexpr std::string_view k_csg_suffix = " - geometry.csg";
  std::size_t files = 0;
  std::size_t rows_total = 0;
  std::size_t closing_rows = 0;
  std::size_t misses = 0;
  std::map<std::uint64_t, std::size_t> descriptors;
  for (const auto& entry : fs::directory_iterator(dir)) {
    const auto name = lowered(entry.path().filename().string());
    if (name.size() < k_csg_suffix.size() || name.compare(name.size() - k_csg_suffix.size(), k_csg_suffix.size(), k_csg_suffix) != 0) { continue; }
    SCOPED_TRACE(entry.path().string());
    const auto file = fo4::previs::parse_csg(read_bytes(entry.path()));
    const auto index = fo4::previs::CsgRowIndex::build(file);
    ASSERT_EQ(index.rows().size(), file.rows.size());
    ASSERT_FALSE(index.rows().empty());
    EXPECT_EQ(index.unsorted_rows(), 0u) << "a shipped row table is not sorted by stream offset";
    ++files;
    rows_total += index.rows().size();
    std::vector<fo4::previs::CsgMeshSpan> meshes;
    meshes.reserve(index.rows().size());
    for (std::size_t i = 0; i < index.rows().size(); ++i) {
      const auto& row = index.rows()[i];
      ASSERT_TRUE(fo4::previs::csg_vertex_stride(row).has_value()) << "row " << i << " uses an unmeasured descriptor";
      ++descriptors[row.vertex_desc];
      ASSERT_EQ(index.find(row.data_offset), &row) << "row " << i << " is not reachable by its offset";
      meshes.push_back({static_cast<std::uint32_t>(i + 1), row.data_offset, row.vertex_count, row.index_count, row.vertex_desc});
      if (i + 1 < index.rows().size()) {
        const auto delta = std::uint64_t{index.rows()[i + 1].data_offset} - std::uint64_t{row.data_offset};
        if (delta == fo4::previs::csg_row_stream_bytes(row)) {
          ++closing_rows;
        } else { ++misses; }
      } else {
        EXPECT_EQ(std::uint64_t{row.data_offset} + fo4::previs::csg_row_stream_bytes(row), index.stream_length())
            << "the last row's mesh does not end at the inflated stream";
      }
    }
    const auto verdict = fo4::previs::check_csg_cell(index, meshes);
    ASSERT_TRUE(verdict.checked);
    ASSERT_FALSE(verdict.broken) << verdict.issues.front();
    auto tampered = meshes;
    ++tampered.front().index_count;
    EXPECT_TRUE(fo4::previs::check_csg_cell(index, tampered).broken);
  }
  RecordProperty("rows", static_cast<int>(rows_total));
  RecordProperty("rows_closing", static_cast<int>(closing_rows));
  RecordProperty("rows_missing_the_mesh_end", static_cast<int>(misses));
  if (!exact_counts_known(build)) GTEST_SKIP() << "exact CSG counts are not measured for this build";
  EXPECT_EQ(files, 6u);
  EXPECT_EQ(rows_total, 69869u);
  EXPECT_EQ(closing_rows, 69863u);
  EXPECT_EQ(misses, 0u);
  EXPECT_EQ(descriptors.size(), 4u);
  EXPECT_EQ(descriptors[0x0001B00000430205ull], 52295u);
  EXPECT_EQ(descriptors[0x0003B00005430206ull], 17572u);
  EXPECT_EQ(descriptors[0x0002900003020004ull], 1u);
  EXPECT_EQ(descriptors[0x0000900000020003ull], 1u);
}
TEST(PrevisReal, UvdTomesInArchives) {
  const auto maybe_dir = data_dir_from_env();
  if (!maybe_dir) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  const fs::path& dir = *maybe_dir;
  const auto build = detect_game_build(dir);
  record_game_build(build);
  const std::map<std::string, std::size_t> expected_archives{
      {"fallout4 - meshesextra.ba2", 966}, {"dlccoast - main.ba2", 246}, {"dlcnukaworld - main.ba2", 183}, {"dlcrobot - main.ba2", 15},
      {"dlcworkshop03 - main.ba2", 9}, {"dlcworkshop01 - main.ba2", 3}};
  std::vector<fs::path> archives;
  for (const auto& entry : fs::directory_iterator(dir)) {
    if (lowered(entry.path().extension().string()) != ".ba2") continue;
    if (!is_general_archive(entry.path())) continue;
    archives.push_back(entry.path());
  }
  std::sort(archives.begin(), archives.end());
  std::size_t checked = 0;
  std::map<std::string, std::size_t> per_archive;
  for (const auto& path : archives) {
    auto reader = fo4::archive::Ba2Reader::open(path);
    std::size_t in_archive = 0;
    for (std::size_t index = 0; index < reader.entries().size(); ++index) {
      const auto& stored = reader.entries()[index].path;
      const auto lowered_path = lowered(stored);
        if (lowered_path.size() < 13 || lowered_path.substr(lowered_path.size() - 4) != ".uvd") { continue; }
      if (lowered_path.compare(0, 4, "vis\\") != 0 && lowered_path.compare(0, 4, "vis/") != 0) { continue; }
      ++in_archive;
      const auto bytes = reader.extract(index);
      SCOPED_TRACE(stored);
      const auto issues = fo4::previs::validate_uvd(bytes);
      ASSERT_TRUE(issues.empty()) << issues.front();
      const auto tome = fo4::previs::parse_uvd(bytes);
      ASSERT_GE(bytes.size(), fo4::previs::k_uvd_header_min);
      ASSERT_FALSE(tome.banner.empty());
      ASSERT_EQ(tome.banner.front(), 'T');
      ASSERT_EQ(fo4::previs::crc32c(tome.body()), tome.stored_crc);
    }
    if (in_archive != 0) ++checked;
    per_archive[lowered(path.filename().string())] = in_archive;
  }
  std::size_t total = 0;
  for (const auto& [name, count] : per_archive) {
    static_cast<void>(name);
    total += count;
  }
  RecordProperty("tomes", static_cast<int>(total));
  if (!exact_counts_known(build)) GTEST_SKIP() << "exact tome counts are not measured for this build";
  EXPECT_EQ(checked, 6u);
  EXPECT_EQ(total, 1422u);
  for (const auto& [name, expected] : expected_archives) {
    const auto found = per_archive.find(name);
    ASSERT_NE(found, per_archive.end()) << name;
    EXPECT_EQ(found->second, expected) << name;
  }
}
TEST(PrevisReal, XcriCensusParses) {
  const auto maybe_dir = data_dir_from_env();
  if (!maybe_dir) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  const fs::path& dir = *maybe_dir;
  const auto build = detect_game_build(dir);
  record_game_build(build);
  const auto paths = official_masters(dir);
  if (paths.empty()) GTEST_SKIP() << "the six installed masters are not present";
  const auto env = fo4::env::Environment::load(paths);
  const std::map<std::string, std::size_t> expected{
      {"Fallout4.esm", 4600}, {"DLCCoast.esm", 1499}, {"DLCNukaWorld.esm", 1172}, {"DLCRobot.esm", 116},  {"DLCworkshop03.esm", 73}, {"DLCworkshop01.esm", 3}};
  const auto cell_signature = fo4::Signature::from_string("CELL");
  const auto xcri_signature = fo4::Signature::from_string("XCRI");
  const auto xpri_signature = fo4::Signature::from_string("XPRI");
  const auto visi_signature = fo4::Signature::from_string("VISI");
  const auto rvis_signature = fo4::Signature::from_string("RVIS");
  const auto pcmb_signature = fo4::Signature::from_string("PCMB");
  std::size_t all_cells = 0;
  std::size_t all_xcri = 0;
  std::size_t base_cells = 0;
  std::size_t base_visi = 0;
  std::size_t base_rvis = 0;
  std::size_t base_pcmb = 0;
  std::size_t base_xpri = 0;
  for (std::size_t plugin = 0; plugin < env.plugins().size(); ++plugin) {
    const auto& filename = env.plugins()[plugin].key.filename();
    std::size_t cells = 0;
    std::size_t with_xcri = 0;
    for (const auto* ref : env.plugin_records(plugin)) {
      if (ref == nullptr || ref->record == nullptr) continue;
      if (ref->record->header.signature != cell_signature) continue;
      ++cells;
      const bool base = filename == "Fallout4.esm";
      if (base) ++base_cells;
      if (find_subrecord(*ref->record, xpri_signature) != nullptr) { if (base) ++base_xpri; }
      if (sub_u16(find_subrecord(*ref->record, pcmb_signature)) != 0) { if (base) ++base_pcmb; }
      if (sub_u16(find_subrecord(*ref->record, visi_signature)) != 0) { if (base) ++base_visi; }
      if (find_subrecord(*ref->record, rvis_signature) != nullptr) { if (base) ++base_rvis; }
      const auto* xcri = find_subrecord(*ref->record, xcri_signature);
      if (xcri == nullptr) continue;
      ++with_xcri;
      ++all_xcri;
      SCOPED_TRACE(ref->record->form_key.to_string());
      ASSERT_GE(ref->record->header.form_version, fo4::previs::k_xcri_min_form_version);
      const auto raw = fo4::previs::parse_xcri_bytes(xcri->data);
      EXPECT_EQ(xcri->data.size(), static_cast<std::size_t>(8 + 4 * raw.mesh_ids.size() + 8 * raw.refs.size()));
      EXPECT_EQ(fo4::previs::write_xcri_bytes(raw), xcri->data);
      EXPECT_FALSE(raw.mesh_ids.empty());
    }
    all_cells += cells;
    if (exact_counts_known(build)) {
      const auto expected_count = expected.find(std::string(filename));
      ASSERT_NE(expected_count, expected.end()) << filename;
      EXPECT_EQ(with_xcri, expected_count->second) << filename;
    }
  }
  RecordProperty("cells", static_cast<int>(all_cells));
  RecordProperty("xcri", static_cast<int>(all_xcri));
  RecordProperty("base_cells", static_cast<int>(base_cells));
  RecordProperty("base_visi", static_cast<int>(base_visi));
  RecordProperty("base_rvis", static_cast<int>(base_rvis));
  RecordProperty("base_pcmb", static_cast<int>(base_pcmb));
  RecordProperty("base_xpri", static_cast<int>(base_xpri));
  if (!exact_counts_known(build)) GTEST_SKIP() << "exact XCRI counts are not measured for this build";
  EXPECT_EQ(all_xcri, 7463u);
  EXPECT_EQ(base_cells, 40165u);
  EXPECT_EQ(base_visi, 6900u);
  EXPECT_EQ(base_rvis, 6445u);
  EXPECT_EQ(base_pcmb, 6902u);
  EXPECT_EQ(base_xpri, 1975u);
}
TEST(PrevisReal, ExteriorCdxRowsRebuildFromVanillaXcri) {
  const auto maybe_dir = data_dir_from_env();
  if (!maybe_dir) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  const fs::path& dir = *maybe_dir;
  const auto build = detect_game_build(dir);
  record_game_build(build);
  const auto paths = official_masters(dir);
  if (paths.empty()) GTEST_SKIP() << "the six installed masters are not present";
  if (!fs::is_regular_file(dir / "Fallout4.cdx")) GTEST_SKIP() << "Fallout4.cdx is not present";
  const auto cdx = fo4::previs::parse_cdx(read_bytes(dir / "Fallout4.cdx"));
  const auto env = fo4::env::Environment::load(paths);
  const auto cell_signature = fo4::Signature::from_string("CELL");
  const auto xcri_signature = fo4::Signature::from_string("XCRI");
  std::size_t compared = 0;
  std::size_t without_rows = 0;
  std::size_t mismatched = 0;
  for (std::size_t plugin = 0; plugin < env.plugins().size(); ++plugin) {
    if (env.plugins()[plugin].key.filename() != "Fallout4.esm") continue;
    for (const auto* ref : env.plugin_records(plugin)) {
      if (ref == nullptr || ref->record == nullptr) continue;
      if (ref->record->header.signature != cell_signature) continue;
      const auto* xcri = find_subrecord(*ref->record, xcri_signature);
      if (xcri == nullptr) continue;
      const auto summary = fo4::env::describe_cell(env, ref->record->form_key);
      if (!summary || summary->interior || !summary->grid || !summary->worldspace) continue;
      SCOPED_TRACE(ref->record->form_key.to_string());
      const auto world = summary->worldspace->local().value();
      const auto cell = ref->record->form_key.local().value();
      const fo4::previs::CdxGrid grid{summary->grid->x, summary->grid->y};
      const auto raw = fo4::previs::parse_xcri_bytes(xcri->data);
      const auto built = fo4::previs::build_exterior_oc_cdx_rows(world, cell, grid, raw.mesh_ids);
      auto shipped = fo4::previs::find_cdx_rows(cdx, {world, fo4::previs::encode_cdx_grid(grid)});
      std::erase_if(shipped, [&](const fo4::previs::CdxRow& row) {
        return fo4::previs::cdx_kind(row.key) != fo4::previs::k_cdx_kind_exterior_oc || row.extra != cell;
      });
      if (shipped.empty()) {
        ++without_rows;
        continue;
      }
      ++compared;
      const bool same = built.size() == shipped.size() && std::equal(built.begin(), built.end(), shipped.begin(),
                                   [](const fo4::previs::CdxRow& left, const fo4::previs::CdxRow& right) {
                                     return left.key == right.key && left.form == right.form && left.value == right.value && left.extra == right.extra;
                                   });
      if (!same) ++mismatched;
    }
  }
  RecordProperty("compared", static_cast<int>(compared));
  RecordProperty("without_rows", static_cast<int>(without_rows));
  EXPECT_EQ(mismatched, 0u);
  EXPECT_GT(compared, 0u);
  if (!exact_counts_known(build)) GTEST_SKIP() << "exact exterior CDX counts are not measured for this build";
  EXPECT_EQ(compared, 4270u);
  EXPECT_EQ(without_rows, 17u);
}
TEST(PrevisReal, ExteriorMeshIdsMatchVanillaXcri) {
  const auto maybe_dir = data_dir_from_env();
  if (!maybe_dir) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  const fs::path& dir = *maybe_dir;
  const auto build = detect_game_build(dir);
  record_game_build(build);
  const auto master = dir / "Fallout4.esm";
  if (!fs::is_regular_file(master)) GTEST_SKIP() << "Fallout4.esm is not present";
  std::vector<fo4::archive::Ba2Reader> archives;
  for (const char* name : {"Fallout4 - Meshes.ba2", "Fallout4 - MeshesExtra.ba2"}) {
    if (!fs::is_regular_file(dir / name)) GTEST_SKIP() << name << " is not present";
    archives.push_back(fo4::archive::Ba2Reader::open(dir / name));
  }
  std::map<std::string, fo4::previs::ExteriorModelFacts> cache;
  const auto facts_of = [&](std::string_view model) -> const fo4::previs::ExteriorModelFacts& {
    const auto key = archive_entry_key(std::string(model));
    auto found = cache.find(key);
    if (found == cache.end()) {
      const auto path = key.compare(0, 7, "meshes\\") == 0 ? key : "meshes\\" + key;
      fo4::previs::ExteriorModelFacts facts;
      for (const auto& archive : archives) {
        const auto index = archive.find(path);
        if (!index) continue;
        facts = fo4::previs::exterior_model_facts(archive.extract(*index));
        break;
      }
      found = cache.emplace(key, std::move(facts)).first;
    }
    return found->second;
  };
  const auto env = fo4::env::Environment::load(std::vector<fs::path>{master});
  const auto cell_signature = fo4::Signature::from_string("CELL");
  const auto xcri_signature = fo4::Signature::from_string("XCRI");
  constexpr std::uint32_t commonwealth = 0x3C;
  const auto workshop = fo4::previs::build_exterior_workshop(env, fo4::FormKey::parse("00003C:Fallout4.esm"));
  std::size_t cells = 0;
  std::size_t planned_listed = 0;
  std::size_t matched = 0;
  std::size_t vanilla_groups = 0;
  std::size_t exact_groups = 0;
  std::size_t interior_listed = 0;
  std::size_t interior_matched = 0;
  for (std::size_t plugin = 0; plugin < env.plugins().size(); ++plugin) {
    if (env.plugins()[plugin].key.filename() != "Fallout4.esm") continue;
    for (const auto* ref : env.plugin_records(plugin)) {
      if (ref == nullptr || ref->record == nullptr) continue;
      if (ref->record->header.signature != cell_signature) continue;
      const auto* xcri = find_subrecord(*ref->record, xcri_signature);
      if (xcri == nullptr) continue;
      const auto summary = fo4::env::describe_cell(env, ref->record->form_key);
      if (!summary) continue;
      SCOPED_TRACE(ref->record->form_key.to_string());
      std::map<std::uint32_t, std::uint32_t> vanilla;
      const auto listed = fo4::previs::parse_xcri_bytes(xcri->data);
      for (const auto& [reference, id] : listed.refs) vanilla[reference] = id;
      if (summary->interior) {
        const auto layout = fo4::previs::load_interior_layout(env, ref->record->form_key);
        for (const auto& child : env.cell_children(ref->record->form_key)) {
          const auto found = child.ref == nullptr || child.ref->record == nullptr ? vanilla.end() : vanilla.find(child.ref->record->form_key.local().value());
          if (found == vanilla.end() || child.ref->record->header.signature != fo4::Signature::from_string("REFR")) continue;
          const auto& reference = *child.ref;
          const auto* name = find_subrecord(*reference.record, fo4::Signature::from_string("NAME"));
          const auto* data = find_subrecord(*reference.record, fo4::Signature::from_string("DATA"));
          if (name == nullptr || name->data.size() < 4 || data == nullptr || data->data.size() < 24) continue;
          const auto* base = env.winner(env.resolve_link(reference, fo4::RawFormId{sub_u32(name, 0)}));
          if (base == nullptr || base->record == nullptr) continue;
          const auto base_signature = base->record->header.signature;
          if (base_signature != fo4::Signature::from_string("STAT") && base_signature != fo4::Signature::from_string("SCOL")) continue;
          const auto* modl = find_subrecord(*base->record, fo4::Signature::from_string("MODL"));
          if (modl == nullptr) continue;
          std::string model;
          for (const auto byte : modl->data) {
            if (byte == std::byte{0}) break;
            model.push_back(static_cast<char>(byte));
          }
          fo4::previs::PrecombinePlanInstance instance;
          instance.transform.x = sub_f32(data, 0);
          instance.transform.y = sub_f32(data, 4);
          instance.transform.z = sub_f32(data, 8);
          instance.transform.rx = sub_f32(data, 12);
          instance.transform.ry = sub_f32(data, 16);
          instance.transform.rz = sub_f32(data, 20);
          const auto* xscl = find_subrecord(*reference.record, fo4::Signature::from_string("XSCL"));
          instance.scale = xscl != nullptr && xscl->data.size() >= 4 ? sub_f32(xscl, 0) : 1.0f;
          instance.occludes = !base->record->header.flags.test(fo4::RecordFlags::non_occluder);
          const auto bound = fo4::previs::precombine_world_bound(instance, facts_of(model).spheres, {0.0, 0.0, 0.0});
          if (!bound) continue;
          ++interior_listed;
          const auto key = fo4::previs::interior_key(layout, *bound, instance.occludes, fo4::previs::interior_named_room(env, reference));
          const auto hash = fo4::previs::interior_hash_id(bound->centre, instance.occludes);
          const auto want = found->second;
          const auto low = want & 0x3FFFFFFFu;
          if (key.kind == fo4::previs::InteriorKeyKind::portal) {
            if (low == key.id) ++interior_matched;
          } else if (want == hash || want == (hash | 0x40000000u)) {
            ++interior_matched;
          } else if (key.kind == fo4::previs::InteriorKeyKind::room && low == key.id) { ++interior_matched; }
        }
        continue;
      }
      if (!summary->grid || !summary->worldspace) continue;
      if (summary->worldspace->local().value() != commonwealth) continue;
      const auto plan = fo4::previs::build_precombine_plan(env, ref->record->form_key, "Fallout4.esm", 1, {}, true, &workshop);
      ASSERT_TRUE(plan.has_value());
      fo4::previs::ExteriorGroupingSources sources;
      sources.model_spheres = [&](std::string_view model) { return facts_of(model).spheres; };
      sources.model_traits = [&](std::string_view model) { return facts_of(model).traits; };
      sources.land_min_height = fo4::previs::cell_land_min_height(env, ref->record->form_key);
      const auto grouping = fo4::previs::group_exterior_instances(*plan, sources);
      ++cells;
      std::map<std::uint32_t, std::uint32_t> ours;
      std::map<std::uint32_t, std::size_t> group_sizes;
      for (const auto& group : grouping.groups) {
        group_sizes[group.mesh_id] = group.members.size();
        for (const auto& member : group.members) {
          const auto reference = member.instance.reference.local().value();
          ours[reference] = group.mesh_id;
          const auto found = vanilla.find(reference);
          if (found == vanilla.end()) continue;
          ++planned_listed;
          if (found->second == group.mesh_id) ++matched;
        }
      }
      for (const auto& member : grouping.unbounded) {
        if (!member.instance.scol_parts.empty() && vanilla.contains(member.instance.reference.local().value())) ++planned_listed;
      }
      std::map<std::uint32_t, std::vector<std::uint32_t>> vanilla_by_id;
      for (const auto& [reference, id] : vanilla) vanilla_by_id[id].push_back(reference);
      for (const auto& [id, members] : vanilla_by_id) {
        ++vanilla_groups;
        std::optional<std::uint32_t> ours_id;
        bool same = true;
        for (const auto reference : members) {
          const auto found = ours.find(reference);
          if (found == ours.end() || (ours_id && *ours_id != found->second)) {
            same = false;
            break;
          }
          ours_id = found->second;
        }
        if (same && ours_id && group_sizes[*ours_id] == members.size()) ++exact_groups;
      }
    }
  }
  RecordProperty("cells", static_cast<int>(cells));
  RecordProperty("planned_listed", static_cast<int>(planned_listed));
  RecordProperty("matched", static_cast<int>(matched));
  RecordProperty("vanilla_groups", static_cast<int>(vanilla_groups));
  RecordProperty("exact_groups", static_cast<int>(exact_groups));
  RecordProperty("interior_listed", static_cast<int>(interior_listed));
  RecordProperty("interior_matched", static_cast<int>(interior_matched));
  EXPECT_GT(planned_listed, 0u);
  EXPECT_GT(interior_listed, 0u);
  EXPECT_GE(matched * 10000, planned_listed * 9980);
  if (!exact_counts_known(build)) GTEST_SKIP() << "exact exterior mesh id counts are not measured for this build";
  EXPECT_GE(matched, 586111u);
  EXPECT_EQ(vanilla_groups, 96534u);
  EXPECT_GE(exact_groups, 94966u);
  EXPECT_GE(interior_matched, 348181u);
}
TEST(PrevisReal, VanillaLoadOrderGate) {
  const auto maybe_dir = data_dir_from_env();
  if (!maybe_dir) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  const fs::path& dir = *maybe_dir;
  const auto build = detect_game_build(dir);
  record_game_build(build);
  const auto paths = official_masters(dir);
  if (paths.empty()) GTEST_SKIP() << "the six installed masters are not present";
  const auto env = fo4::env::Environment::load(paths);
  const std::filesystem::path roots[]{dir};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  const auto report = fo4::previs::diagnose_load_order(env, data.indexes());
  std::size_t broken = 0;
  std::size_t outdated = 0;
  std::size_t skipped = 0;
  std::size_t csg_rows_missing = 0;
  std::size_t csg_not_run = 0;
  std::map<std::string, std::string> actual;
  std::map<std::string, std::size_t> actual_broken_per_plugin;
  std::map<std::string, std::size_t> pcmb_stale_per_plugin;
  std::map<std::string, std::size_t> visi_stale_per_plugin;
  std::map<std::string, std::size_t> skipped_per_plugin;
  for (const auto& diagnosis : report) {
    const std::string filename(env.plugins()[diagnosis.plugin].key.filename());
    if (diagnosis.status.skip_unsupported) {
      ++skipped;
      ++skipped_per_plugin[filename];
    }
    if (diagnosis.status.outdated) ++outdated;
    for (const auto& issue : diagnosis.status.outdated_issues) {
      if (issue.code == fo4::previs::PrevisIssue::pcmb_stale) ++pcmb_stale_per_plugin[filename];
      if (issue.code == fo4::previs::PrevisIssue::visi_stale) ++visi_stale_per_plugin[filename];
    }
    for (const auto& issue : diagnosis.status.issues) { if (issue.code == fo4::previs::PrevisIssue::csg_rows_missing) ++csg_rows_missing; }
    for (const auto& skip : diagnosis.status.skips) { if (skip.rfind("geometry check did not run", 0) == 0) ++csg_not_run; }
    if (!diagnosis.status.broken) continue;
    ++broken;
    ++actual_broken_per_plugin[filename];
    actual.emplace(diagnosis.cell.to_string(), issue_codes(diagnosis.status));
  }
  if (exact_counts_known(build)) {
    EXPECT_EQ(data.summary().cdx_files, 6u);
    EXPECT_EQ(data.summary().csg_files, 6u);
    EXPECT_EQ(data.summary().tome_files, 1422u);
    EXPECT_EQ(data.summary().oc_nif_files, 176569u);
    EXPECT_TRUE(data.summary().problems.empty());
    EXPECT_EQ(data.summary().cdx_rows, 2328992u);
    EXPECT_EQ(data.summary().csg_rows, 69869u);
    EXPECT_EQ(data.summary().csg_chunks, 13851u);
  }
  RecordProperty("cells", static_cast<int>(report.size()));
  RecordProperty("broken", static_cast<int>(broken));
  RecordProperty("outdated", static_cast<int>(outdated));
  RecordProperty("skipped", static_cast<int>(skipped));
  RecordProperty("csg_rows_missing", static_cast<int>(csg_rows_missing));
  RecordProperty("csg_not_run", static_cast<int>(csg_not_run));
  std::size_t skipped_total = 0;
  for (const auto& [name, count] : skipped_per_plugin) {
    static_cast<void>(name);
    skipped_total += count;
  }
  EXPECT_EQ(skipped_total, skipped);
  std::size_t pcmb_stale_total = 0;
  for (const auto& [name, count] : pcmb_stale_per_plugin) {
    static_cast<void>(name);
    pcmb_stale_total += count;
  }
  RecordProperty("pcmb_stale", static_cast<int>(pcmb_stale_total));
  if (!exact_counts_known(build)) GTEST_SKIP() << "exact verdict counts are not measured for this build";
  const auto expected = load_expected_broken(fs::path(FO4_TESTDATA_DIR));
  EXPECT_EQ(report.size(), 62393u);
  EXPECT_EQ(broken, expected.size());
  EXPECT_EQ(csg_rows_missing, 0u);
  EXPECT_EQ(csg_not_run, 0u);
  EXPECT_EQ(skipped, 207u);
  EXPECT_EQ(skipped_per_plugin["Fallout4.esm"], 205u);
  EXPECT_EQ(skipped_per_plugin["DLCNukaWorld.esm"], 2u);
  std::size_t mismatches = 0;
  for (const auto& [cell, codes] : expected) {
    const auto found = actual.find(cell);
    if (found == actual.end()) {
      ++mismatches;
      if (mismatches <= 10) ADD_FAILURE() << "expected broken but not reported: " << cell;
      continue;
    }
    if (found->second != codes) {
      ++mismatches;
      if (mismatches <= 10) { ADD_FAILURE() << cell << " reported " << found->second << ", expected " << codes; }
    }
  }
  for (const auto& [cell, codes] : actual) {
    if (expected.contains(cell)) continue;
    ++mismatches;
    if (mismatches <= 10) ADD_FAILURE() << "unexpected broken cell: " << cell << " (" << codes << ")";
  }
  EXPECT_EQ(mismatches, 0u);
  const std::map<std::string, std::size_t> expected_pcmb{
      {"Fallout4.esm", 343},  {"DLCRobot.esm", 94}, {"DLCworkshop01.esm", 3}, {"DLCCoast.esm", 142},  {"DLCworkshop03.esm", 65}, {"DLCNukaWorld.esm", 114}};
  const std::map<std::string, std::size_t> expected_visi{
      {"Fallout4.esm", 458}, {"DLCRobot.esm", 4}, {"DLCworkshop01.esm", 3}, {"DLCCoast.esm", 66},  {"DLCworkshop03.esm", 0}, {"DLCNukaWorld.esm", 175}};
  for (const auto& [name, count] : expected_pcmb) { EXPECT_EQ(pcmb_stale_per_plugin[name], count) << name; }
  for (const auto& [name, count] : expected_visi) { EXPECT_EQ(visi_stale_per_plugin[name], count) << name; }
  const std::map<std::string, std::size_t> expected_broken_per_plugin{
      {"Fallout4.esm", 6}, {"DLCNukaWorld.esm", 264}, {"DLCCoast.esm", 100}};
  EXPECT_EQ(actual_broken_per_plugin.size(), expected_broken_per_plugin.size());
  for (const auto& [name, count] : expected_broken_per_plugin) { EXPECT_EQ(actual_broken_per_plugin[name], count) << name; }
}
TEST(PrevisReal, CApiReportSurface) {
  const auto maybe_dir = data_dir_from_env();
  if (!maybe_dir) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  const fs::path& dir = *maybe_dir;
  const auto build = detect_game_build(dir);
  record_game_build(build);
  const auto paths = official_masters(dir);
  if (paths.empty()) GTEST_SKIP() << "the six installed masters are not present";
  const auto stamp = std::chrono::steady_clock::now().time_since_epoch().count();
  const auto scratch = fs::temp_directory_path() / ("radicle_previs_capi_" + std::to_string(stamp));
  std::error_code scratch_error;
  fs::create_directories(scratch, scratch_error);
  ASSERT_FALSE(scratch_error) << scratch_error.message();
  for (const auto& entry : fs::directory_iterator(dir)) {
    if (lowered(entry.path().extension().string()) != ".cdx") continue;
    fs::copy_file(entry.path(), scratch / entry.path().filename(), fs::copy_options::overwrite_existing, scratch_error);
    ASSERT_FALSE(scratch_error) << scratch_error.message();
  }
  std::vector<std::string> path_text;
  path_text.reserve(paths.size());
  for (const auto& path : paths) path_text.push_back(path.string());
  std::vector<const char*> path_pointers;
  path_pointers.reserve(path_text.size());
  for (const auto& text : path_text) path_pointers.push_back(text.c_str());
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(path_pointers.data(), path_pointers.size(), &env), RADICLE_STATUS_OK);
  radicle_previs_report* report = nullptr;
  ASSERT_EQ(radicle_previs_scan(env, scratch.string().c_str(), &report), RADICLE_STATUS_OK);
  ASSERT_NE(report, nullptr);
  radicle_previs_summary summary{};
  ASSERT_EQ(radicle_previs_report_summary(report, &summary), RADICLE_STATUS_OK);
  EXPECT_EQ(summary.cells, radicle_previs_report_cell_count(report));
  EXPECT_GT(summary.broken, 0u);
  if (exact_counts_known(build)) { EXPECT_EQ(summary.cells, 62393u); }
  bool saw_issue = false;
  for (std::size_t index = 0; index < summary.cells; ++index) {
    radicle_previs_cell cell{};
    ASSERT_EQ(radicle_previs_report_cell(report, index, &cell), RADICLE_STATUS_OK);
    if (cell.broken == 0 || cell.issue_count == 0) continue;
    int32_t code = -1;
    const char* detail = nullptr;
    ASSERT_EQ(radicle_previs_report_issue(report, index, 0, &code, &detail), RADICLE_STATUS_OK);
    ASSERT_NE(detail, nullptr);
    ASSERT_NE(cell.cell.plugin, nullptr);
    const char* name = radicle_previs_issue_name(code);
    ASSERT_NE(name, nullptr);
    EXPECT_STRNE(name, "unknown");
    saw_issue = true;
    break;
  }
  EXPECT_TRUE(saw_issue);
  EXPECT_STREQ(radicle_previs_issue_name(7), "visi_stale");
  EXPECT_STREQ(radicle_previs_issue_name(8), "rvis_malformed");
  EXPECT_STREQ(radicle_previs_issue_name(9), "pcmb_ref_newer");
  EXPECT_STREQ(radicle_previs_issue_name(10), "pcmb_record_untimed");
  EXPECT_STREQ(radicle_previs_issue_name(11), "previs_disabled_by_override");
  EXPECT_STREQ(radicle_previs_issue_name(12), "pcmb_dropped_by_override");
  EXPECT_STREQ(radicle_previs_issue_name(13), "tome_unreadable");
  EXPECT_STREQ(radicle_previs_issue_name(14), "csg_rows_missing");
  EXPECT_STREQ(radicle_previs_issue_name(15), "unknown");
  EXPECT_STREQ(radicle_previs_issue_name(256), "unknown");
  EXPECT_STREQ(radicle_previs_issue_name(-1), "unknown");
  radicle_previs_report_destroy(report);
  radicle_env_destroy(env);
  std::error_code cleanup_error;
  fs::remove_all(scratch, cleanup_error);
}
}  // namespace sec_test_previs_real_p1

namespace sec_test_effect_visuals_real {
TEST(EffectVisualsRealData, EveryShippedArtObjectAndEffectShaderDecodes) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) { GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this"; }
  record_game_build(detect_game_build(dir));
  const auto arto = fo4::Signature::from_string("ARTO");
  const auto efsh = fo4::Signature::from_string("EFSH");
  std::size_t art_objects = 0;
  std::size_t shaders = 0;
  std::size_t old_shaders = 0;
  std::size_t shaders_with_fill_texture = 0;
  std::vector<std::string> failures;
  int files = 0;
  for (const char* name : {"Fallout4.esm", "DLCCoast.esm", "DLCNukaWorld.esm", "DLCRobot.esm", "DLCworkshop01.esm", "DLCworkshop02.esm", "DLCworkshop03.esm"}) {
    const auto path = std::filesystem::path{dir} / name;
    if (!std::filesystem::exists(path)) continue;
    ++files;
    auto plugin = fo4::read_plugin_file(path);
    fo4::assign_record_form_keys(plugin);
    for (const auto* record : fo4::collect_records(plugin)) {
      const auto signature = record->header.signature;
      if (signature != arto && signature != efsh) continue;
      try {
        if (signature == arto) {
          const auto art = fo4::forms::decode_art_object(plugin, record->form_key);
          ++art_objects;
          if (art.has_art_type && !art.art_type.has_value()) {
            failures.push_back(std::string{name} + " " + record->form_key.to_string() + " ARTO art type " + std::to_string(art.art_type_raw) +
                               " is outside 0..2");
          }
        } else {
          if (record->header.form_version < fo4::forms::k_efsh_dnam_min_form_version) {
            ++old_shaders;
            continue;
          }
          const auto shader = fo4::forms::decode_effect_shader(plugin, record->form_key);
          ++shaders;
          if (!shader.fill_texture.empty()) ++shaders_with_fill_texture;
        }
      } catch (const std::exception& error) {
        failures.push_back(std::string{name} + " " + record->form_key.to_string() + ": " + error.what());
      }
    }
  }
  if (files == 0) GTEST_SKIP() << "no official masters found under " << dir;
  for (std::size_t i = 0; i < failures.size() && i < 25; ++i) ADD_FAILURE() << failures[i];
  EXPECT_TRUE(failures.empty()) << failures.size() << " record(s) failed to decode";
  EXPECT_GT(art_objects, 50u);
  EXPECT_GT(shaders + old_shaders, 30u);
  EXPECT_GT(shaders, 0u);
  EXPECT_GT(shaders_with_fill_texture, 0u);
}
}  // namespace sec_test_effect_visuals_real
