#include "esm_test_helpers.hpp"
#include "fo4/environment/placed.hpp"
#include "fo4/forms/quest.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"
#include "real_sample_plugin.hpp"
#include "test_previs_real_fixture.hpp"
#include <cstdlib>
#include <filesystem>

namespace sec_test_previs_real_p2 {
using namespace test_previs_real_shared;
TEST(PrevisReal, ShippedPsgAndLightPluginContainersAreAbsent) {
  const auto maybe_dir = data_dir_from_env();
  if (!maybe_dir) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  const fs::path& dir = *maybe_dir;
  const auto build = detect_game_build(dir);
  record_game_build(build);
  std::set<std::string> light_loose;
  std::vector<std::string> light_prefixes;
  for (const auto& light : light_plugins(dir)) {
    const auto name = lowered(light.filename().string());
    const auto stem = name.substr(0, name.size() - 4);
    light_loose.insert(stem + ".cdx");
    light_loose.insert(stem + " - geometry.csg");
    light_prefixes.push_back("vis\\" + name + "\\");
    light_prefixes.push_back("meshes\\precombined\\" + name + "\\");
  }
  std::vector<std::string> offenders;
  std::error_code walk_error;
  for (fs::recursive_directory_iterator it(dir, walk_error), end; !walk_error && it != end;
       it.increment(walk_error)) {
    const auto name = lowered(it->path().filename().string());
    if (lowered(it->path().extension().string()) == ".psg" || light_loose.contains(name)) { offenders.push_back(it->path().string()); }
  }
  ASSERT_FALSE(walk_error) << walk_error.message();
  std::size_t entries = 0;
  for (const auto& entry : fs::directory_iterator(dir)) {
    if (lowered(entry.path().extension().string()) != ".ba2") continue;
    if (!is_general_archive(entry.path())) continue;
    const auto reader = fo4::archive::Ba2Reader::open(entry.path());
    for (const auto& info : reader.entries()) {
      ++entries;
      const auto key = archive_entry_key(info.path);
      if (key.ends_with(".psg")) offenders.push_back(entry.path().string() + ": " + key);
      for (const auto& prefix : light_prefixes) { if (key.starts_with(prefix)) offenders.push_back(entry.path().string() + ": " + key); }
    }
  }
  RecordProperty("archive_entries", static_cast<int>(entries));
  if (!exact_counts_known(build)) GTEST_SKIP() << "the shipped container inventory is not measured for this build";
  for (std::size_t i = 0; i < offenders.size() && i < 10; ++i) ADD_FAILURE() << offenders[i];
  EXPECT_EQ(offenders.size(), 0u);
}
TEST(PrevisReal, LightPluginPrevisOverridesBaseCellsAndStaysSkipped) {
  const auto maybe_dir = data_dir_from_env();
  if (!maybe_dir) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  const fs::path& dir = *maybe_dir;
  const auto build = detect_game_build(dir);
  record_game_build(build);
  auto paths = official_masters(dir);
  if (paths.empty()) GTEST_SKIP() << "the six installed masters are not present";
  const auto lights = light_plugins(dir);
  if (lights.empty()) GTEST_SKIP() << "no light plugins are installed";
  paths.insert(paths.end(), lights.begin(), lights.end());
  const auto env = fo4::env::Environment::load(paths);
  const std::filesystem::path roots[]{dir};
  const auto data = fo4::previs::PrevisData::load(roots, env);
  const auto indexes = data.indexes();
  const auto base = env.find_plugin("Fallout4.esm");
  ASSERT_TRUE(base.has_value());
  const auto cell_signature = fo4::Signature::from_string(k_cell_sig);
  const auto xcri_signature = fo4::Signature::from_string("XCRI");
  std::size_t light_previs_cells = 0;
  std::size_t light_own_previs_cells = 0;
  for (std::size_t plugin = 0; plugin < env.plugins().size(); ++plugin) {
    if (env.plugins()[plugin].kind != fo4::PluginKind::light) continue;
    for (const auto* ref : env.plugin_records(plugin)) {
      if (ref == nullptr || ref->record == nullptr) continue;
      if (ref->record->header.signature != cell_signature) continue;
      const bool previs = find_subrecord(*ref->record, xcri_signature) != nullptr ||
                          find_subrecord(*ref->record, fo4::Signature::from_string("VISI")) != nullptr ||
                          find_subrecord(*ref->record, fo4::Signature::from_string("PCMB")) != nullptr ||
                          find_subrecord(*ref->record, fo4::Signature::from_string("RVIS")) != nullptr;
      if (!previs) continue;
      ++light_previs_cells;
      if (ref->record->form_key.owner().filename() != "Fallout4.esm") ++light_own_previs_cells;
    }
  }
  std::size_t light_xcri = 0;
  std::size_t owner_rows = 0;
  for (const auto& diagnosis : fo4::previs::diagnose_load_order(env, indexes)) {
    if (env.plugins()[diagnosis.plugin].kind != fo4::PluginKind::light) continue;
    EXPECT_TRUE(diagnosis.status.skip_unsupported) << diagnosis.cell.to_string();
    EXPECT_FALSE(diagnosis.status.broken) << diagnosis.cell.to_string();
    const auto* ref = env.winner(diagnosis.cell);
    if (ref == nullptr || ref->record == nullptr) continue;
    if (find_subrecord(*ref->record, xcri_signature) == nullptr) continue;
    ++light_xcri;
    const auto cell_data = fo4::env::decode_cell(env, *ref);
    fo4::previs::CdxCellTarget target;
    target.cell = diagnosis.cell;
    target.world = cell_data.worldspace;
    if (cell_data.grid) target.grid = *cell_data.grid;
    const auto row = indexes.cdx_row(*base, target);
    if (row.has_value() && *row) {
      ++owner_rows;
    } else { ADD_FAILURE() << "no Fallout4.cdx row for light winner " << diagnosis.cell.to_string(); }
  }
  RecordProperty("light_plugins", static_cast<int>(lights.size()));
  RecordProperty("light_previs_cells", static_cast<int>(light_previs_cells));
  RecordProperty("light_xcri", static_cast<int>(light_xcri));
  if (!exact_counts_known(build)) GTEST_SKIP() << "exact light counts are not measured for this build";
  EXPECT_EQ(lights.size(), 9u);
  EXPECT_EQ(light_previs_cells, 32u);
  EXPECT_EQ(light_own_previs_cells, 0u);
  EXPECT_EQ(light_xcri, 31u);
  EXPECT_EQ(owner_rows, 31u);
}
TEST(PrevisReal, SharedGeometryOffsetsAddressVerticesAndTrianglesInTheCsg) {
  const auto maybe_dir = data_dir_from_env();
  if (!maybe_dir) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  const fs::path& dir = *maybe_dir;
  record_game_build(detect_game_build(dir));
  const std::vector<std::string> plugins{"DLCworkshop01.esm", "DLCRobot.esm", "DLCworkshop03.esm", "DLCCoast.esm"};
  std::size_t plugins_checked = 0;
  std::size_t nifs = 0;
  std::size_t objects = 0;
  for (const auto& plugin : plugins) {
    const auto stem = fs::path(plugin).stem().string();
    const auto csg_path = dir / (stem + " - Geometry.csg");
    const auto archive_path = dir / (stem + " - Main.ba2");
    if (!fs::is_regular_file(csg_path) || !fs::is_regular_file(archive_path)) continue;
    SCOPED_TRACE(plugin);
    const auto csg = fo4::previs::parse_csg(read_bytes(csg_path));
    std::vector<std::byte> stream;
    stream.reserve(csg.chunks.size() * fo4::previs::k_csg_inflated_chunk_max);
    for (const auto& chunk : csg.chunks) {
      const auto inflated = fo4::previs::decompress_csg_chunk(chunk);
      stream.insert(stream.end(), inflated.begin(), inflated.end());
    }
    const auto folder = "meshes\\precombined\\" + lowered(plugin) + "\\";
    auto reader = fo4::archive::Ba2Reader::open(archive_path);
    std::size_t in_plugin = 0;
    for (std::size_t index = 0; index < reader.entries().size(); ++index) {
      const auto key = archive_entry_key(reader.entries()[index].path);
      if (key.compare(0, folder.size(), folder) != 0) continue;
      if (key.size() < 7 || key.compare(key.size() - 7, 7, "_oc.nif") != 0) continue;
      SCOPED_TRACE(key);
      const auto bytes = reader.extract(index);
      const auto nif = fo4::nif::read_nif(bytes);
      ++nifs;
      ++in_plugin;
      for (const auto& block : nif.blocks()) {
        if (block.type != "BSPackedCombinedSharedGeomDataExtra") continue;
        const auto header = fo4::previs::read_shared_geom_header( std::span<const std::byte>(bytes).subspan(block.offset, block.size));
        ASSERT_TRUE(header.has_value());
        for (const auto& object : header->objects) {
          const auto vertex_bytes = std::size_t{object.vertex_count} * object.vertex_bytes();
          const auto end = std::size_t{object.data_offset} + object.stream_bytes();
          ASSERT_GT(object.vertex_bytes(), 0u);
          ASSERT_LE(end, stream.size());
          const auto* triangles = stream.data() + object.data_offset + vertex_bytes;
          for (std::size_t word = 0; word < object.triangles() * 3; ++word) {
            std::uint16_t vertex = 0;
            std::memcpy(&vertex, triangles + 2 * word, 2);
            ASSERT_LT(vertex, object.vertex_count) << "triangle word " << word;
          }
          ++objects;
        }
      }
    }
    if (in_plugin != 0) ++plugins_checked;
  }
  RecordProperty("oc_nifs", static_cast<int>(nifs));
  RecordProperty("objects", static_cast<int>(objects));
  if (nifs == 0) GTEST_SKIP() << "no DLC ships _OC.NIF files in its own plugin folder here";
  EXPECT_GT(plugins_checked, 0u);
  EXPECT_GT(objects, 0u);
}
TEST(PrevisReal, SharedObjectGeometryIsAddressedThroughTheCsgTable) {
  const auto maybe_dir = data_dir_from_env();
  if (!maybe_dir) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  const fs::path& dir = *maybe_dir;
  record_game_build(detect_game_build(dir));
  const std::vector<std::string> plugins{"DLCworkshop01.esm", "DLCRobot.esm", "DLCworkshop03.esm", "DLCCoast.esm"};
  constexpr std::size_t k_oc_per_plugin = 12;
  std::size_t objects = 0;
  std::size_t headers = 0;
  std::size_t hash_mismatches = 0;
  std::size_t slab_violations = 0;
  std::size_t index_violations = 0;
  std::size_t count_violations = 0;
  std::size_t shapes_seen = 0;
  for (const auto& plugin : plugins) {
    const auto stem = fs::path(plugin).stem().string();
    const auto csg_path = dir / (stem + " - Geometry.csg");
    const auto archive_path = dir / (stem + " - Main.ba2");
    if (!fs::is_regular_file(csg_path) || !fs::is_regular_file(archive_path)) continue;
    SCOPED_TRACE(plugin);
    const auto csg = fo4::previs::parse_csg(read_bytes(csg_path));
    std::vector<std::byte> stream;
    stream.reserve(csg.chunks.size() * fo4::previs::k_csg_inflated_chunk_max);
    for (const auto& chunk : csg.chunks) {
      const auto inflated = fo4::previs::decompress_csg_chunk(chunk);
      stream.insert(stream.end(), inflated.begin(), inflated.end());
    }
    const auto hash = fo4::previs::csg_file_hash(plugin);
    const auto folder = "meshes\\precombined\\" + lowered(plugin) + "\\";
    auto reader = fo4::archive::Ba2Reader::open(archive_path);
    std::size_t in_plugin = 0;
    for (std::size_t entry = 0; entry < reader.entries().size() && in_plugin < k_oc_per_plugin; ++entry) {
      const auto key = archive_entry_key(reader.entries()[entry].path);
      if (key.compare(0, folder.size(), folder) != 0) continue;
      if (key.size() < 7 || key.compare(key.size() - 7, 7, "_oc.nif") != 0) continue;
      ++in_plugin;
      SCOPED_TRACE(key);
      const auto bytes = reader.extract(entry);
      const auto nif = fo4::nif::read_nif(bytes);
      for (std::uint32_t block_index = 0; block_index < nif.blocks().size(); ++block_index) {
        if (fo4::nif::read_shape_mesh(nif, block_index).has_value()) ++shapes_seen;
      }
      for (const auto& block : nif.blocks()) {
        if (block.type != "BSPackedCombinedSharedGeomDataExtra") continue;
        const auto header = fo4::previs::read_shared_geom_header( std::span<const std::byte>(bytes).subspan(block.offset, block.size));
        ASSERT_TRUE(header.has_value());
        ++headers;
        std::uint64_t counted_vertices = 0;
        std::uint64_t counted_triangles = 0;
        for (const auto& object : header->objects) {
          counted_vertices += std::uint64_t{object.vertex_count} * object.combined_count;
          counted_triangles += std::uint64_t{object.triangles()} * object.combined_count;
        }
        if (counted_vertices != header->vertex_count || counted_triangles != header->triangle_count) { ++count_violations; }
        for (const auto& object : header->objects) {
          if (object.file_hash != hash) {
            ++hash_mismatches;
            continue;
          }
          ++objects;
          if (std::size_t{object.data_offset} + object.stream_bytes() > stream.size()) {
            ++slab_violations;
            continue;
          }
          const auto vertex_bytes = std::size_t{object.vertex_count} * object.vertex_bytes();
          const auto* triangles = stream.data() + object.data_offset + vertex_bytes;
          for (std::size_t word = 0; word < object.triangles() * 3; ++word) {
            std::uint16_t vertex = 0;
            std::memcpy(&vertex, triangles + 2 * word, 2);
            if (vertex >= object.vertex_count) {
              ++index_violations;
              break;
            }
          }
        }
      }
    }
  }
  RecordProperty("objects", static_cast<int>(objects));
  RecordProperty("headers", static_cast<int>(headers));
  RecordProperty("shapes_seen", static_cast<int>(shapes_seen));
  RecordProperty("hash_mismatches", static_cast<int>(hash_mismatches));
  RecordProperty("slab_violations", static_cast<int>(slab_violations));
  RecordProperty("index_violations", static_cast<int>(index_violations));
  RecordProperty("count_violations", static_cast<int>(count_violations));
  if (objects == 0) GTEST_SKIP() << "no DLC _OC object addresses a CSG of this Data folder";
  EXPECT_GT(headers, 0u);
  EXPECT_EQ(hash_mismatches, 0u);
  EXPECT_EQ(slab_violations, 0u);
  EXPECT_EQ(index_violations, 0u);
  EXPECT_EQ(count_violations, 0u);
}
TEST(PrevisReal, GeneratedLayoutsMatchVanillaCsgBytes) {
  const auto maybe_dir = data_dir_from_env();
  if (!maybe_dir) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  const fs::path& dir = *maybe_dir;
  const auto build = detect_game_build(dir);
  record_game_build(build);
  const auto archive_path = dir / "Fallout4 - Meshes.ba2";
  if (!fs::is_regular_file(archive_path)) GTEST_SKIP() << "no base-game Meshes archive here";
  struct Container {
    std::vector<std::byte> stream;
    std::vector<fo4::previs::CsgMeshRow> rows;
  };
  std::vector<Container> containers;
  std::map<std::string, std::vector<std::pair<std::size_t, std::size_t>>> by_first_vertex;
  for (const std::string stem : {"DLCRobot", "DLCworkshop03"}) {
    const auto path = dir / (stem + " - Geometry.csg");
    if (!fs::is_regular_file(path)) continue;
    const auto file = fo4::previs::parse_csg(read_bytes(path));
    Container container;
    container.stream = fo4::previs::inflate_csg_stream(file);
    for (const auto& raw : file.rows) container.rows.push_back(fo4::previs::decode_csg_row(raw.bytes));
    for (std::size_t i = 0; i < container.rows.size(); ++i) {
      const auto& row = container.rows[i];
      const auto stride = fo4::previs::csg_vertex_stride(row);
      ASSERT_TRUE(stride.has_value()) << stem << " row " << i;
      ASSERT_EQ(fo4::nif::vertex_layout_fault(fo4::nif::VertexDesc{row.vertex_desc}), "") << stem << " row " << i;
      std::string key(reinterpret_cast<const char*>(&row.vertex_desc), sizeof row.vertex_desc);
      key.append(reinterpret_cast<const char*>(container.stream.data() + row.data_offset), *stride);
      by_first_vertex[key].emplace_back(containers.size(), i);
    }
    containers.push_back(std::move(container));
  }
  if (containers.empty()) GTEST_SKIP() << "no DLC Geometry.csg here";
  constexpr std::array<fo4::nif::VertexAttribute, 5> attributes{
      fo4::nif::VertexAttribute::Position, fo4::nif::VertexAttribute::UV0, fo4::nif::VertexAttribute::Normal,
      fo4::nif::VertexAttribute::Binormal, fo4::nif::VertexAttribute::Color};
  std::map<std::pair<std::uint64_t, bool>, std::size_t> exact;
  std::size_t shapes = 0;
  std::size_t refused = 0;
  std::size_t first_vertex_only = 0;
  auto reader = fo4::archive::Ba2Reader::open(archive_path);
  for (std::size_t entry = 0; entry < reader.entries().size(); ++entry) {
    const auto key = archive_entry_key(reader.entries()[entry].path);
    if (key.size() < 4 || key.compare(key.size() - 4, 4, ".nif") != 0) continue;
    if (key.compare(0, 14, "meshes\\actors\\") == 0 || key.find("\\precombined\\") != std::string::npos) continue;
    const auto bytes = reader.extract(entry);
    if (bytes.empty()) continue;
    std::optional<fo4::nif::NifFile> nif;
    try {
      nif = fo4::nif::read_nif(bytes);
    } catch (const std::exception&) { continue; }
    for (std::uint32_t block = 0; block < nif->blocks().size(); ++block) {
      const auto shape = fo4::nif::read_shape_mesh(*nif, block);
      if (!shape.has_value()) continue;
      ++shapes;
      std::optional<fo4::previs::CsgMeshObject> mesh;
      try {
        mesh = fo4::previs::csg_mesh_from_shape(*shape);
      } catch (const fo4::parse_error&) {
        ++refused;
        continue;
      }
      const auto stride = fo4::previs::csg_vertex_stride(mesh->vertex_desc);
      ASSERT_TRUE(stride.has_value()) << key;
      ASSERT_EQ(mesh->vertices.size(), std::size_t{mesh->vertex_count} * *stride) << key;
      std::string first(reinterpret_cast<const char*>(&mesh->vertex_desc), sizeof mesh->vertex_desc);
      first.append(reinterpret_cast<const char*>(mesh->vertices.data()), *stride);
      const auto held = by_first_vertex.find(first);
      if (held == by_first_vertex.end()) continue;
      const fo4::nif::VertexDesc vanilla{mesh->vertex_desc};
      const bool narrowed = fo4::nif::VertexDesc{shape->vertex_desc}.full_precision();
      bool matched = false;
      for (const auto& [which, row_index] : held->second) {
        const auto& container = containers[which];
        const auto& row = container.rows[row_index];
        if (mesh->vertex_count > row.vertex_count) continue;
        bool same = true;
        for (std::size_t v = 0; v < mesh->vertex_count && same; ++v) {
          for (const auto attribute : attributes) {
            if (attribute != fo4::nif::VertexAttribute::Position && !vanilla.has(attribute)) continue;
            const auto offset = attribute == fo4::nif::VertexAttribute::Position ? 0u : vanilla.attribute_offset(attribute);
            const auto width = vanilla.attribute_bytes(attribute);
            if (std::memcmp(container.stream.data() + row.data_offset + v * *stride + offset, mesh->vertices.data() + v * *stride + offset, width) != 0) {
              same = false;
              break;
            }
          }
        }
        if (same) {
          matched = true;
          break;
        }
      }
      if (matched) {
        ++exact[{mesh->vertex_desc, narrowed}];
      } else { ++first_vertex_only; }
    }
  }
  RecordProperty("shapes", static_cast<int>(shapes));
  RecordProperty("refused", static_cast<int>(refused));
  RecordProperty("first_vertex_only", static_cast<int>(first_vertex_only));
  for (const auto& [kind, count] : exact) {
    RecordProperty((std::string(kind.second ? "narrowed_" : "kept_") + std::to_string((kind.first & 0xFu) * 4u)).c_str(), static_cast<int>(count));
  }
  if (!exact_counts_known(build)) GTEST_SKIP() << "the vanilla matches are not measured for this build";
  EXPECT_GT((exact[{0x0001B00000430205ull, false}]), 0u);
  EXPECT_GT((exact[{0x0003B00005430206ull, false}]), 0u);
  EXPECT_GT((exact[{0x0001B00000430205ull, true}]), 0u);
}
TEST(PrevisReal, ShippedSharedExtrasCarryMoreThanThirtyTwoInstances) {
  const auto maybe_dir = data_dir_from_env();
  if (!maybe_dir) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder";
  const fs::path& dir = *maybe_dir;
  record_game_build(detect_game_build(dir));
  const auto archive_path = dir / "Fallout4 - MeshesExtra.ba2";
  if (!fs::is_regular_file(archive_path)) GTEST_SKIP() << "no base-game MeshesExtra archive here";
  auto reader = fo4::archive::Ba2Reader::open(archive_path);
  std::size_t extras = 0;
  std::size_t objects = 0;
  std::size_t above_32 = 0;
  std::size_t unreadable = 0;
  std::size_t max_combined = 0;
  for (std::size_t index = 0; index < reader.entries().size(); ++index) {
    const auto key = archive_entry_key(reader.entries()[index].path);
    if (key.size() < 7 || key.compare(key.size() - 7, 7, "_oc.nif") != 0) continue;
    const auto bytes = reader.extract(index);
    if (bytes.empty()) continue;
    const auto nif = fo4::nif::read_nif(bytes);
    for (const auto& block : nif.blocks()) {
      if (block.type != "BSPackedCombinedSharedGeomDataExtra") continue;
      ++extras;
      const auto header = fo4::previs::read_shared_geom_header( std::span<const std::byte>(bytes).subspan(block.offset, block.size));
      if (!header.has_value()) {
        ++unreadable;
        continue;
      }
      for (const auto& object : header->objects) {
        ++objects;
        max_combined = std::max<std::size_t>(max_combined, object.combined_count);
        if (object.combined_count > 32) ++above_32;
      }
    }
  }
  RecordProperty("extras", static_cast<int>(extras));
  RecordProperty("objects", static_cast<int>(objects));
  RecordProperty("objects_above_32", static_cast<int>(above_32));
  RecordProperty("max_combined", static_cast<int>(max_combined));
  if (extras == 0) GTEST_SKIP() << "no _OC.NIF file in the base-game MeshesExtra archive";
  EXPECT_EQ(unreadable, 0u);
  EXPECT_GT(above_32, 0u);
  EXPECT_GE(max_combined, 100u);
}
}  // namespace sec_test_previs_real_p2

namespace sec_test_package_tree_real {
namespace {
using fo4::Signature;
using fo4::FormKey;
using Status = fo4::env::PackageTreeMutationStatus;
using Subs = std::vector<std::pair<std::string, std::vector<std::byte>>>;
std::vector<FormKey> pack_records(const fo4::Plugin& plugin) {
  std::vector<FormKey> keys;
  fo4::visit_records(plugin, [&](const fo4::Record& record) {
    if (record.header.signature == fo4::Signature::from_string("PACK")) keys.push_back(record.form_key);
  });
  return keys;
}
Subs subs_of(const fo4::Plugin& plugin, const FormKey& key) {
  Subs out;
  const auto* record = fo4::find_record(plugin, key);
  if (record == nullptr) return out;
  for (const auto& sub : record->subrecords) out.emplace_back(sub.signature.to_string(), sub.data);
  return out;
}
std::vector<std::uint8_t> leaf_input_ids(const fo4::Record& record, const fo4::env::PackageProcedureNode& node) {
  std::vector<std::uint8_t> ids;
  for (std::size_t at = node.opaque_begin; at < node.opaque_end; ++at) {
    const auto& sub = record.subrecords[at];
    if (sub.signature == Signature::from_string("PKC2") && sub.data.size() == 1) { ids.push_back(std::to_integer<std::uint8_t>(sub.data[0])); }
  }
  return ids;
}
bool references_known_inputs(const fo4::Record& record, const fo4::env::PackageProcedureTree& tree) {
  std::vector<std::uint8_t> ids;
  for (const auto& input : tree.inputs) ids.push_back(input.index);
  for (const auto& node : tree.nodes) {
    if (node.kind != fo4::env::PackageProcedureKind::leaf) continue;
    for (const auto id : leaf_input_ids(record, node)) {
      if (id > 0xFE) continue;
      bool found = false;
      for (const auto known : ids) found = found || known == id;
      if (!found) return false;
    }
  }
  return true;
}
void restore_subs(fo4::Plugin& plugin, const FormKey& key, const Subs& saved) {
  fo4::visit_records(plugin, [&](fo4::Record& record) {
    if (record.form_key != key) return;
    record.subrecords.clear();
    for (const auto& [signature, data] : saved) {
      fo4::Subrecord sub;
      sub.signature = Signature::from_string(signature);
      sub.data = data;
      record.subrecords.push_back(std::move(sub));
    }
  });
}
bool has_subrecord(const fo4::Record& record, std::string_view signature) {
  for (const auto& sub : record.subrecords) { if (sub.signature == Signature::from_string(signature)) return true; }
  return false;
}
std::vector<std::string> signatures_collapsing_pkc2(const fo4::Record& record) {
  std::vector<std::string> out;
  for (const auto& sub : record.subrecords) {
    const auto name = sub.signature.to_string();
    if (name == "PKC2" && !out.empty() && out.back() == "PKC2") continue;
    out.push_back(name);
  }
  return out;
}
int travel_node_count(const fo4::env::PackageProcedureTree& tree) {
  int count = 0;
  for (const auto& node : tree.nodes) count += node.name == "Travel" ? 1 : 0;
  return count;
}
}  // namespace
TEST(PackageTreeReal, AddsAndRemovesALeafOnAnOfficialPackageAndRestoresIt) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR for read-only official coverage";
  record_game_build(detect_game_build(dir));
  const auto path = std::filesystem::path(dir) / "Fallout4.esm";
  ASSERT_TRUE(std::filesystem::exists(path));
  auto plugin = fo4::read_plugin_file(path);
  int inserted = 0;
  for (const auto& key : pack_records(plugin)) {
    if (inserted != 0) break;
    const auto* record = fo4::find_record(plugin, key);
    if (record == nullptr) continue;
    const auto tree = fo4::env::decode_package_procedure(*record);
    if (!tree.decoded || tree.nodes.empty()) continue;
    if (tree.nodes[0].kind != fo4::env::PackageProcedureKind::container) continue;
    const auto original = subs_of(plugin, key);
    for (std::size_t index = 0; index < tree.nodes.size(); ++index) {
      if (tree.nodes[index].kind != fo4::env::PackageProcedureKind::container) continue;
      std::size_t added = 0;
      if (fo4::env::add_package_procedure_node(plugin, key, index, "Activate", &added) != Status::updated) continue;
      const auto grown = fo4::env::decode_package_procedure(*fo4::find_record(plugin, key));
      EXPECT_TRUE(grown.decoded);
      EXPECT_EQ(grown.nodes.size(), tree.nodes.size() + 1);
      EXPECT_EQ(fo4::env::remove_package_procedure_node(plugin, key, added), Status::updated);
      EXPECT_EQ(subs_of(plugin, key), original);
      ++inserted;
      break;
    }
  }
  RecordProperty("packages_edited", inserted);
  EXPECT_GT(inserted, 0);
}
TEST(PackageTreeReal, AddsAndRemovesTheDefaultInputsOfATravelLeafByteIdentically) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR for read-only official coverage";
  record_game_build(detect_game_build(dir));
  const auto path = std::filesystem::path(dir) / "Fallout4.esm";
  ASSERT_TRUE(std::filesystem::exists(path));
  auto plugin = fo4::read_plugin_file(path);
  int edited = 0;
  for (const auto& key : pack_records(plugin)) {
    if (edited != 0) break;
    const auto* record = fo4::find_record(plugin, key);
    if (record == nullptr) continue;
    const auto tree = fo4::env::decode_package_procedure(*record);
    if (!tree.decoded || tree.nodes.empty()) continue;
    if (tree.nodes[0].kind != fo4::env::PackageProcedureKind::container) continue;
    const bool deterministic_ids = tree.inputs.empty() || (tree.next_input_id && static_cast<std::size_t>(*tree.next_input_id) == tree.inputs.size());
    if (!deterministic_ids) continue;
    // Constraint: remove_package_procedure_node renumbers kept inputs, so only contiguous ids rebuild byte-identically.
    bool contiguous_ids = true;
    for (std::size_t at = 0; at < tree.inputs.size(); ++at) contiguous_ids = contiguous_ids && tree.inputs[at].index == at;
    if (!contiguous_ids) continue;
    const auto original = subs_of(plugin, key);
    for (std::size_t index = 0; index < tree.nodes.size(); ++index) {
      if (tree.nodes[index].kind != fo4::env::PackageProcedureKind::container) continue;
      std::size_t added = 0;
      if (fo4::env::add_package_procedure_node(plugin, key, index, "Travel", &added) != Status::updated) continue;
      const auto grown = fo4::env::decode_package_procedure(*fo4::find_record(plugin, key));
      ASSERT_TRUE(grown.decoded);
      ASSERT_LT(added, grown.nodes.size());
      EXPECT_EQ(grown.nodes[added].name, "Travel");
      ASSERT_EQ(grown.inputs.size(), 8u);
      const auto with_inputs = subs_of(plugin, key);
      EXPECT_EQ(fo4::env::remove_package_procedure_node(plugin, key, added), Status::updated);
      EXPECT_EQ(subs_of(plugin, key), original);
      const auto restored_tree = fo4::env::decode_package_procedure(*fo4::find_record(plugin, key));
      EXPECT_TRUE(restored_tree.decoded);
      EXPECT_EQ(restored_tree.inputs.size(), tree.inputs.size());
      std::size_t readded = 0;
      if (fo4::env::add_package_procedure_node(plugin, key, index, "Travel", &readded) != Status::updated) continue;
      EXPECT_EQ(readded, added);
      EXPECT_EQ(subs_of(plugin, key), with_inputs);
      ++edited;
      break;
    }
  }
  RecordProperty("travel_leaves_edited", edited);
  EXPECT_GT(edited, 0);
}
TEST(PackageTreeReal, RemovesALeafWithInputsDropsOnlyItsInputsAndKeepsReferencesResolvable) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR for read-only official coverage";
  record_game_build(detect_game_build(dir));
  const auto path = std::filesystem::path(dir) / "Fallout4.esm";
  ASSERT_TRUE(std::filesystem::exists(path));
  auto plugin = fo4::read_plugin_file(path);
  int cascaded = 0;
  for (const auto& key : pack_records(plugin)) {
    if (cascaded != 0) break;
    const auto* record = fo4::find_record(plugin, key);
    if (record == nullptr) continue;
    const auto tree = fo4::env::decode_package_procedure(*record);
    if (!tree.decoded || tree.nodes.size() < 2) continue;
    const auto original = subs_of(plugin, key);
    for (std::size_t index = 1; index < tree.nodes.size(); ++index) {
      if (tree.nodes[index].kind != fo4::env::PackageProcedureKind::leaf) continue;
      if (leaf_input_ids(*record, tree.nodes[index]).empty()) continue;
      const auto before_inputs = tree.inputs.size();
      if (fo4::env::remove_package_procedure_node(plugin, key, index) != Status::updated) {
        restore_subs(plugin, key, original);
        continue;
      }
      const auto* after_record = fo4::find_record(plugin, key);
      ASSERT_NE(after_record, nullptr);
      const auto after = fo4::env::decode_package_procedure(*after_record);
      EXPECT_TRUE(after.decoded);
      EXPECT_TRUE(references_known_inputs(*after_record, after));
      if (after.inputs.size() >= before_inputs) {
        restore_subs(plugin, key, original);
        continue;
      }
      const auto reread = fo4::read_plugin(fo4::write_plugin(plugin), "Fallout4.esm");
      const auto* saved = fo4::find_record(reread, key);
      ASSERT_NE(saved, nullptr);
      EXPECT_TRUE(fo4::env::decode_package_procedure(*saved).decoded);
      ++cascaded;
      break;
    }
  }
  RecordProperty("cascaded_leaves_removed", cascaded);
  EXPECT_GT(cascaded, 0);
}
TEST(PackageTreeReal, CreatesATravelPackageWithTheLayoutOfAVanillaFourInputTravelPackage) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR for read-only official coverage";
  record_game_build(detect_game_build(dir));
  const auto path = std::filesystem::path(dir) / "Fallout4.esm";
  ASSERT_TRUE(std::filesystem::exists(path));
  auto plugin = fo4::read_plugin_file(path);
  std::vector<std::string> vanilla;
  for (const auto& key : pack_records(plugin)) {
    const auto* record = fo4::find_record(plugin, key);
    if (record == nullptr) continue;
    const auto tree = fo4::env::decode_package_procedure(*record);
    if (!tree.decoded || tree.inputs.size() != 4u || travel_node_count(tree) != 1) continue;
    if (has_subrecord(*record, "PTDA") || has_subrecord(*record, "CTDA")) continue;
    vanilla = signatures_collapsing_pkc2(*record);
    break;
  }
  if (vanilla.empty()) GTEST_SKIP() << "no vanilla PACK with one Travel procedure and four data inputs";
  fo4::env::TravelPackageOptions options;
  options.location_type = fo4::env::PackageLocationType::near_self;
  const auto created = fo4::env::create_travel_package(plugin, "TravelReal", options);
  ASSERT_EQ(created.status, fo4::env::TravelPackageStatus::created);
  const auto* record = fo4::find_record(plugin, created.key);
  ASSERT_NE(record, nullptr);
  const auto tree = fo4::env::decode_package_procedure(*record);
  ASSERT_TRUE(tree.decoded);
  EXPECT_EQ(signatures_collapsing_pkc2(*record), vanilla);
}
}  // namespace sec_test_package_tree_real

namespace sec_test_quest_authoring_real {
namespace {
constexpr auto k_qust = fo4::Signature::from_string("QUST");
struct Snapshot {
  std::vector<std::pair<std::string, std::vector<std::byte>>> members;
};
Snapshot snapshot(const fo4::Record& record) {
  Snapshot out;
  for (const auto& sub : record.subrecords) { out.members.emplace_back(sub.signature.to_string(), sub.data); }
  return out;
}
std::string describe(const Snapshot& before, const Snapshot& after) {
  if (before.members.size() != after.members.size()) {
    return "subrecord count " + std::to_string(before.members.size()) + " -> " + std::to_string(after.members.size());
  }
  for (std::size_t i = 0; i < before.members.size(); ++i) {
    if (before.members[i].first != after.members[i].first) {
      return "at " + std::to_string(i) + ": " + before.members[i].first + " -> " + after.members[i].first;
    }
    if (before.members[i].second != after.members[i].second) { return "payload changed at " + std::to_string(i) + " (" + before.members[i].first + ")"; }
  }
  return {};
}
}  // namespace
TEST(QuestAuthoringRealData, PartialFormMasterFragmentsSurviveSerialization) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to the Fallout 4 Data folder");
  record_game_build(detect_game_build(dir));
  const std::pair<const char*, const char*> cases[] = {
      {"DLCCoast.esm", "0AE51C:Fallout4.esm"}, {"DLCNukaWorld.esm", "05DEE4:Fallout4.esm"}, };
  for (const auto& [name, form_key] : cases) {
    SCOPED_TRACE(name);
    const auto path = std::filesystem::path{dir} / name;
    ASSERT_TRUE(std::filesystem::exists(path));
    auto plugin = fo4::read_plugin_file(path);
    const auto key = fo4::FormKey::parse(form_key);
    const auto* record = fo4::find_record(plugin, key);
    ASSERT_NE(record, nullptr);
    ASSERT_TRUE(record->header.flags.test(0x4000));
    const auto before = snapshot(*record);
    ASSERT_EQ(before.members.size(), 2u);
    ASSERT_EQ(before.members[1].first, "VMAD");
    const auto flags = record->header.flags;
    const auto stages = fo4::forms::decode_quest_stages(plugin, key);
    ASSERT_TRUE(stages.stages.empty());
    fo4::forms::write_quest_stages(plugin, key, stages);
    fo4::forms::write_quest_objectives( plugin, key, fo4::forms::decode_quest_objectives(plugin, key));
    const auto reloaded = fo4::read_plugin(fo4::write_plugin(plugin), name);
    const auto* after = fo4::find_record(reloaded, key);
    ASSERT_NE(after, nullptr);
    EXPECT_EQ(after->header.flags, flags);
    EXPECT_EQ(snapshot(*after).members, before.members);
    EXPECT_TRUE(fo4::forms::decode_quest_stages(reloaded, key).stages.empty());
  }
}
TEST(QuestAuthoringRealData, RewritingUnchangedStagesAndObjectivesIsByteExact) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) { GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this"; }
  record_game_build(detect_game_build(dir));
  std::size_t quests = 0;
  std::vector<std::string> failures;
  int files = 0;
  for (const char* name : {"Fallout4.esm", "DLCCoast.esm", "DLCNukaWorld.esm", "DLCRobot.esm"}) {
    const auto path = std::filesystem::path{dir} / name;
    if (!std::filesystem::exists(path)) continue;
    ++files;
    const auto reduced = fo4::test::make_sample(fo4::read_plugin_file(path), [](const fo4::Record& record) {
      return record.header.signature == k_qust;
    }, 0);
    std::vector<fo4::FormKey> keys;
    for (const auto* record : fo4::collect_records(reduced)) { if (record->header.signature == k_qust) keys.push_back(record->form_key); }
    for (const auto& key : keys) {
      ++quests;
      const auto* before_record = fo4::find_record(reduced, key);
      ASSERT_NE(before_record, nullptr);
      const auto before = snapshot(*before_record);
      auto working = reduced;
      try {
        const auto stages = fo4::forms::decode_quest_stages(working, key);
        fo4::forms::write_quest_stages(working, key, stages);
        const auto objectives = fo4::forms::decode_quest_objectives(working, key);
        fo4::forms::write_quest_objectives(working, key, objectives);
      } catch (const std::exception& error) {
        failures.push_back(std::string{name} + " " + key.to_string() + ": " + error.what());
        continue;
      }
      const auto* after_record = fo4::find_record(working, key);
      ASSERT_NE(after_record, nullptr);
      const auto diff = describe(before, snapshot(*after_record));
      if (!diff.empty()) {
        failures.push_back(std::string{name} + " " + key.to_string() + ": " + diff);
      }
    }
  }
  if (files == 0) GTEST_SKIP() << "no official masters found under " << dir;
  for (std::size_t i = 0; i < failures.size() && i < 20; ++i) ADD_FAILURE() << failures[i];
  EXPECT_TRUE(failures.empty()) << failures.size() << " quest(s) did not round-trip";
  EXPECT_GT(quests, 1000u);
}
}  // namespace sec_test_quest_authoring_real
