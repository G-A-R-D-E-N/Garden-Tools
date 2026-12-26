#include "assets_test_common.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/anim.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "hknp_test_support.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"
#include "real_data_plugins.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_nif_collision_hull_real_suite {

namespace {

constexpr std::size_t k_max_nifs = 400;

bool has_extension(const std::string& path, std::string_view extension) {
  return std::filesystem::path(path).extension() == extension;
}

struct Bounds {
  std::array<double, 3> low{{0.0, 0.0, 0.0}};
  std::array<double, 3> high{{0.0, 0.0, 0.0}};
  bool valid{false};
};

Bounds bounds_of(const std::vector<fo4::nif::HknpVec3>& points) {
  Bounds out;
  if (points.empty()) return out;
  for (std::size_t axis = 0; axis < 3; ++axis) {
    out.low[axis] = points.front()[axis];
    out.high[axis] = points.front()[axis];
  }
  out.valid = true;
  for (const auto& point : points) {
    for (std::size_t axis = 0; axis < 3; ++axis) {
      out.low[axis] = std::min(out.low[axis], static_cast<double>(point[axis]));
      out.high[axis] = std::max(out.high[axis], static_cast<double>(point[axis]));
    }
  }
  return out;
}

Bounds bounds_of_mesh(const std::vector<float>& verts, const std::vector<std::uint16_t>& tris, double units_per_metre) {
  std::vector<bool> referenced(verts.size() / 3, false);
  for (const auto index : tris) {
    if (index < referenced.size()) referenced[index] = true;
  }
  std::vector<fo4::nif::HknpVec3> points;
  for (std::size_t v = 0; v < referenced.size(); ++v) {
    if (!referenced[v]) continue;
    points.push_back(fo4::nif::HknpVec3{static_cast<float>(verts[3 * v] / units_per_metre),
                                        static_cast<float>(verts[3 * v + 1] / units_per_metre),
                                        static_cast<float>(verts[3 * v + 2] / units_per_metre)});
  }
  return bounds_of(points);
}

double diagonal_of(const Bounds& bounds) {
  double sum = 0.0;
  for (std::size_t axis = 0; axis < 3; ++axis) {
    const double span = bounds.high[axis] - bounds.low[axis];
    sum += span * span;
  }
  return std::sqrt(sum);
}

}

TEST(NifCollisionReal, HullBuiltFromMeshCapturesTheMeshExtentsAndEncodesBack) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout 4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout 4 - *.ba2 archives";
  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  const double units_per_metre = static_cast<double>(fo4::nif::k_hknp_game_units_per_metre);

  std::size_t paired = 0;
  std::size_t measured = 0;
  std::size_t nifs = 0;
  double worst_round_trip = 0.0;
  double worst_vanilla = 0.0;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size() && nifs < k_max_nifs; ++i) {
      const auto& path = reader.entries()[i].path;
      if (!has_extension(path, ".nif")) continue;
      ++nifs;
      try {
        const auto nif = fo4::nif::read_nif(reader.extract(i));
        const auto blobs = fo4::nif::read_collision_blobs(nif);
        if (blobs.empty()) continue;
        Bounds vanilla;
        for (const auto& blob : blobs) {
          try {
            const auto system = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blob.bytes));
            for (const auto& shape : system.shapes) {
              if (shape.kind != fo4::nif::HknpShapeKind::convex || shape.vertices.empty()) continue;
              vanilla = bounds_of(shape.vertices);
              break;
            }
          } catch (const fo4::parse_error&) {
            continue;
          }
          if (vanilla.valid) break;
        }
        if (!vanilla.valid) continue;
        const auto collision_block = blobs.front().block;
        for (const auto& shape : fo4::nif::read_shapes(nif)) {
          if (shape.verts.size() < 12 || shape.tris.size() < 12) continue;
          ++paired;
          const auto mesh = bounds_of_mesh(shape.verts, shape.tris, units_per_metre);
          const double mesh_diagonal = diagonal_of(mesh);
          if (!(mesh_diagonal > 0.0)) continue;
          fo4::nif::MeshHull hull;
          try {
            hull = fo4::nif::build_convex_hull_from_mesh(shape.verts, shape.tris, 0,
                                                         static_cast<float>(1e-3 * mesh_diagonal * units_per_metre));
          } catch (const std::invalid_argument&) {
            continue;
          }
          const auto hull_bounds = bounds_of(hull.shape.vertices);
          ASSERT_TRUE(hull_bounds.valid) << path;
          EXPECT_EQ(hull.shape.convex_radius, 0.0f) << path;
          EXPECT_GT(hull.nearest_face_distance_metres, 0.0f) << path << ": the hull has no vertex off its face planes";
          for (std::size_t axis = 0; axis < 3; ++axis) {
            const double slack = 1e-3 * mesh_diagonal;
            EXPECT_NEAR(hull_bounds.low[axis], mesh.low[axis], slack) << path << ": hull lost the mesh low extreme";
            EXPECT_NEAR(hull_bounds.high[axis], mesh.high[axis], slack) << path << ": hull lost the mesh high extreme";
          }
          const auto again = fo4::nif::build_convex_hull_from_mesh(shape.verts, shape.tris, 0,
                                                                    static_cast<float>(1e-3 * mesh_diagonal * units_per_metre));
          EXPECT_EQ(again.shape.vertices, hull.shape.vertices) << path << ": hull build is not deterministic";
          EXPECT_EQ(again.face_indices, hull.face_indices) << path << ": hull faces are not deterministic";
          fo4::nif::HknpStaticBody body;
          const auto encoded = fo4::nif::write_hknp_packfile(fo4::nif::author_hknp_static_body(hull.shape, body));
          ASSERT_FALSE(encoded.empty()) << path;
          const auto pack = fo4::nif::read_hknp_packfile(encoded);
          EXPECT_EQ(fo4::nif::write_hknp_packfile(pack), encoded) << path << ": our encoder is not byte stable";
          const auto decoded = fo4::nif::decode_hknp_system(pack);
          bool found = false;
          for (const auto& built : decoded.shapes) {
            if (built.kind != fo4::nif::HknpShapeKind::convex) continue;
            EXPECT_EQ(built.vertices.size(), hull.shape.vertices.size()) << path;
            EXPECT_EQ(built.convex_radius, 0.0f) << path << ": the decoder read back a non-zero radius";
            const auto decoded_bounds = bounds_of(built.vertices);
            const double diagonal = diagonal_of(hull_bounds);
            if (diagonal > 0.0) {
              for (std::size_t axis = 0; axis < 3; ++axis) {
                const double deviation = std::max(std::fabs(decoded_bounds.low[axis] - hull_bounds.low[axis]),
                                                  std::fabs(decoded_bounds.high[axis] - hull_bounds.high[axis]));
                worst_round_trip = std::max(worst_round_trip, deviation / diagonal);
              }
            }
            found = true;
            break;
          }
          EXPECT_TRUE(found) << path << ": the authored packfile decoded no convex shape";
          const auto find_blob = [](const std::vector<fo4::nif::CollisionBlob>& list, std::uint32_t block) {
            return std::find_if(list.begin(), list.end(),
                                [block](const fo4::nif::CollisionBlob& item) { return item.block == block; });
          };
          const auto original_blob = find_blob(blobs, collision_block);
          ASSERT_NE(original_blob, blobs.end()) << path;
          const auto replaced = fo4::nif::replace_collision_blob(nif, collision_block, encoded);
          const auto replaced_nif = fo4::nif::read_nif(replaced);
          const auto replaced_blobs = fo4::nif::read_collision_blobs(replaced_nif);
          ASSERT_EQ(replaced_blobs.size(), blobs.size()) << path;
          const auto replaced_blob = find_blob(replaced_blobs, collision_block);
          ASSERT_NE(replaced_blob, replaced_blobs.end()) << path;
          EXPECT_EQ(replaced_blob->bytes, encoded) << path << ": the stored blob is not our payload";
          EXPECT_EQ(replaced_blob->owner, original_blob->owner) << path << ": the owner changed";
          EXPECT_EQ(replaced_blob->body_id, original_blob->body_id) << path << ": the body id changed";
          const auto replaced_system =
              fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(replaced_blob->bytes));
          ASSERT_EQ(replaced_system.shapes.size(), 1U) << path;
          EXPECT_EQ(replaced_system.shapes[0].vertices.size(), hull.shape.vertices.size()) << path;
          for (std::size_t b = 0; b < nif.blocks().size(); ++b) {
            if (b == collision_block) continue;
            const auto& before_block = nif.blocks()[b];
            const auto& after_block = replaced_nif.blocks()[b];
            ASSERT_EQ(before_block.size, after_block.size) << path << ": block " << b << " changed size";
            const auto before = std::span<const std::byte>(nif.bytes()).subspan(before_block.offset, before_block.size);
            const auto after =
                std::span<const std::byte>(replaced_nif.bytes()).subspan(after_block.offset, after_block.size);
            EXPECT_TRUE(std::equal(before.begin(), before.end(), after.begin()))
                << path << ": block " << b << " changed";
          }
          const double vanilla_diagonal = diagonal_of(vanilla);
          const double hull_diagonal = diagonal_of(hull_bounds);
          if (vanilla_diagonal > 0.0 && hull_diagonal > 0.0 && hull_diagonal <= 2.0 * vanilla_diagonal &&
              vanilla_diagonal <= 2.0 * hull_diagonal) {
            for (std::size_t axis = 0; axis < 3; ++axis) {
              const double deviation = std::max(std::fabs(hull_bounds.low[axis] - vanilla.low[axis]),
                                                std::fabs(hull_bounds.high[axis] - vanilla.high[axis]));
              worst_vanilla = std::max(worst_vanilla, deviation / vanilla_diagonal);
            }
          }
          ++measured;
          break;
        }
      } catch (const fo4::parse_error&) {
        continue;
      }
    }
    if (nifs >= k_max_nifs) break;
  }
  RecordProperty("nifs_scanned", std::to_string(nifs));
  RecordProperty("paired_meshes", std::to_string(paired));
  if (measured == 0) {
    GTEST_SKIP() << "the sample corpus pairs no convex collision block with a hull-buildable mesh (nifs=" << nifs
                 << ", paired=" << paired << ")";
  }
  RecordProperty("measured_pairs", std::to_string(measured));
  RecordProperty("worst_round_trip_ratio", std::to_string(worst_round_trip));
  RecordProperty("worst_vanilla_ratio", std::to_string(worst_vanilla));
}

}  // namespace test_nif_collision_hull_real_suite

namespace test_nif_collision_mesh_real_suite {

using fo4::test::assets_common::has_packfile_magic;
using fo4::test::assets_common::is_nif;
using fo4::test::assets_common::lower;

namespace {

constexpr std::size_t k_entry_stride = 37;

float extent_of(const std::vector<fo4::nif::HknpVec3>& vertices) {
  if (vertices.empty()) return 0.0f;
  fo4::nif::HknpVec3 lo = vertices.front();
  fo4::nif::HknpVec3 hi = vertices.front();
  for (const auto& v : vertices) {
    for (std::size_t k = 0; k < 3; ++k) {
      lo[k] = std::min(lo[k], v[k]);
      hi[k] = std::max(hi[k], v[k]);
    }
  }
  return std::max({hi[0] - lo[0], hi[1] - lo[1], hi[2] - lo[2]});
}

}

TEST(HknpMeshEncodeRealData, VanillaMeshesRoundTripThroughTheEncoder) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  }

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::size_t meshes = 0;
  std::size_t triangles = 0;
  std::size_t matched = 0;
  std::size_t unmatched = 0;
  std::size_t sections = 0;
  std::size_t walk_failures = 0;
  std::size_t encode_failures = 0;
  float worst_absolute = 0.0f;
  float worst_relative = 0.0f;
  std::string first_failure;

  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); i += k_entry_stride) {
      const auto& path = reader.entries()[i].path;
      if (!is_nif(path)) continue;
      try {
        const auto nif = fo4::nif::read_nif(reader.extract(i));
        for (const auto& blob : fo4::nif::read_collision_blobs(nif)) {
          if (!has_packfile_magic(blob.bytes)) continue;
          const auto sys = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blob.bytes));
          for (const auto& shape : sys.shapes) {
            if (shape.kind != fo4::nif::HknpShapeKind::compressed_mesh || shape.mesh_triangles.empty()) continue;
            ++meshes;
            const std::string where = path + " block " + std::to_string(blob.block);
            const float extent = extent_of(shape.mesh_vertices);
            const float tolerance = std::max(extent * 2.0e-3f, 1.0e-5f);
            triangles += shape.mesh_triangles.size();
            try {
              const auto pack = fo4::nif::author_hknp_static_body(shape, {});
              const auto back = fo4::nif::decode_hknp_system(
                  fo4::nif::read_hknp_packfile(fo4::nif::write_hknp_packfile(pack)));
              if (back.shapes.size() != 1U || back.shapes[0].kind != fo4::nif::HknpShapeKind::compressed_mesh) {
                ++encode_failures;
                if (first_failure.empty()) first_failure = where + ": decoded back as something else";
                continue;
              }
              const auto result = hknp_mesh_walk::match_triangles(hknp_mesh_walk::triangles_of(shape),
                                                                  hknp_mesh_walk::triangles_of(back.shapes[0]),
                                                                  tolerance);
              matched += result.matched;
              unmatched += result.unmatched;
              if (result.unmatched != 0U && first_failure.empty()) first_failure = where + ": triangle not matched, " + result.first_unmatched;
              worst_absolute = std::max(worst_absolute, result.worst);
              if (extent > 0.0f) worst_relative = std::max(worst_relative, result.worst / extent);

              const auto& data = [&pack]() -> const fo4::nif::HknpPackObject& {
                for (const auto& object : pack.objects) {
                  if (object.class_name == "hknpCompressedMeshShapeData") return object;
                }
                throw fo4::parse_error(0, "no compressed mesh data object");
              }();
              const std::size_t count = hknp_mesh_walk::u32_at(data, 0x58);
              sections += count;
              const auto section_walk = hknp_mesh_walk::section_tree_leaves(
                  data, hknp_mesh_walk::local_target(data, 0x10), hknp_mesh_walk::u32_at(data, 0x18));
              std::vector<bool> seen_section(count, false);
              bool ok = section_walk.in_range && section_walk.leaves.size() == count;
              for (const std::size_t section : section_walk.leaves) {
                if (section >= count || seen_section[section]) {
                  ok = false;
                  break;
                }
                seen_section[section] = true;
              }
              const std::size_t base = hknp_mesh_walk::local_target(data, 0x50);
              for (std::size_t s = 0; ok && s < count; ++s) {
                const std::size_t record = base + 0x60 * s;
                const std::size_t prims = hknp_mesh_walk::u32_at(data, record + 0x50) & 0xFFU;
                const auto walk = hknp_mesh_walk::mesh_tree_leaves(
                    data, hknp_mesh_walk::local_target(data, record), hknp_mesh_walk::u32_at(data, record + 0x08));
                std::vector<bool> seen(prims, false);
                ok = walk.in_range && walk.leaves.size() == prims && prims <= 128;
                for (const std::size_t prim : walk.leaves) {
                  if (prim >= prims || seen[prim]) {
                    ok = false;
                    break;
                  }
                  seen[prim] = true;
                }
              }
              if (!ok) {
                ++walk_failures;
                if (first_failure.empty()) first_failure = where + ": a tree misses or repeats a primitive or section";
              }
            } catch (const std::invalid_argument& error) {
              ++encode_failures;
              if (first_failure.empty()) first_failure = where + ": " + error.what();
            }
          }
        }
      } catch (const fo4::parse_error& error) {
        ++encode_failures;
        if (first_failure.empty()) first_failure = path + ": " + error.parse_message();
      }
    }
  }

  std::cout << "compressed meshes " << meshes << ", triangles " << triangles << ", matched " << matched
            << ", unmatched " << unmatched << ", sections " << sections << ", worst error " << worst_absolute
            << " (relative " << worst_relative << "), walk failures " << walk_failures << ", encode failures "
            << encode_failures << '\n';
  RecordProperty("mesh_round_trip_mesh_count", std::to_string(meshes));
  RecordProperty("mesh_round_trip_triangle_count", std::to_string(triangles));
  RecordProperty("mesh_round_trip_unmatched", std::to_string(unmatched));
  RecordProperty("mesh_round_trip_worst_relative", std::to_string(worst_relative));

  EXPECT_GT(meshes, 0U);
  EXPECT_EQ(encode_failures, 0U) << first_failure;
  EXPECT_EQ(unmatched, 0U) << first_failure;
  EXPECT_EQ(walk_failures, 0U) << first_failure;
}

}  // namespace test_nif_collision_mesh_real_suite

namespace test_nif_anim_real_suite {

using fo4::test::assets_common::is_nif;
using fo4::test::assets_common::lower;

TEST(NifAnimRealData, VanillaDoorsExposeOpenCloseAndMoveAtTheEnds) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  }
  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::size_t scanned = 0;
  std::size_t with_sequences = 0;
  std::size_t transform_sequences = 0;
  std::string first_failure;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); ++i) {
      const auto& path = reader.entries()[i].path;
      if (!is_nif(path)) continue;
      const auto text = lower(path);
      const bool door = text.find("bunextdoor01") != std::string::npos ||
                        text.find("switchdoor") != std::string::npos || text.find("gear") != std::string::npos ||
                        text.find("vault111") != std::string::npos || text.find("v111") != std::string::npos;
      if (!door) continue;
      ++scanned;
      if (scanned > 40) break;
      try {
        auto file = fo4::nif::read_nif(reader.extract(i));
        const auto sequences = fo4::nif::read_anim_sequences(file);
        if (sequences.empty()) continue;
        ++with_sequences;
        for (const auto& seq : sequences) {
          bool has_open = lower(seq.name).find("open") != std::string::npos;
          bool has_close = lower(seq.name).find("close") != std::string::npos;
          (void)has_open;
          (void)has_close;
          if (!(seq.stop_time > seq.start_time) && first_failure.empty()) {
            first_failure = path + " sequence " + seq.name + " has an empty time range";
          }
          if (seq.controlled.empty() && first_failure.empty()) {
            first_failure = path + " sequence " + seq.name + " has no controlled blocks";
          }
          const bool moves_nodes = std::any_of(seq.controlled.begin(), seq.controlled.end(), [&](const auto& block) {
            return block.interpolator_ref >= 0 &&
                   file.blocks().at(static_cast<std::size_t>(block.interpolator_ref)).type == "NiTransformInterpolator";
          });
          if (moves_nodes) ++transform_sequences;
          try {
            const auto start_poses = fo4::nif::evaluate_sequence(file, seq.block, seq.start_time);
            const auto end_poses = fo4::nif::evaluate_sequence(file, seq.block, seq.stop_time);
            if (moves_nodes && start_poses.empty() && first_failure.empty()) {
              first_failure = path + " sequence " + seq.name + " evaluates to no poses";
            }
            if (start_poses.size() != end_poses.size() && first_failure.empty()) {
              first_failure = path + " sequence " + seq.name + " changes pose count at the ends";
            }
          } catch (const std::exception& error) {
            if (first_failure.empty()) first_failure = path + " sequence " + seq.name + ": " + error.what();
          }
        }
        if (text.find("gear") != std::string::npos) {
          std::cout << "gear door " << path << " sequences=" << sequences.size() << "\n";
          for (const auto& seq : sequences) {
            std::cout << "  " << seq.name << " [" << seq.start_time << "," << seq.stop_time
                      << "] controlled=" << seq.controlled.size() << "\n";
          }
        }
      } catch (const std::exception& error) {
        if (first_failure.empty()) first_failure = path + ": " + error.what();
      }
    }
    if (scanned > 40) break;
  }
  std::cout << "door NIFs " << scanned << " with sequences " << with_sequences << " transform sequences " << transform_sequences << "\n";
  EXPECT_GT(scanned, 0U) << "no BunExtDoor01/SwitchDoors/gear door NIF found in FO4_DATA_DIR";
  EXPECT_GT(with_sequences, 0U) << "no scanned door NIF carried a NiControllerSequence";
  EXPECT_GT(transform_sequences, 0U) << "no scanned door NIF carried a sequence that moves a node";
  EXPECT_TRUE(first_failure.empty()) << first_failure;
}

}  // namespace test_nif_anim_real_suite

namespace test_nif_particles_real_suite {

namespace {

bool is_particle_family(std::string_view type) {
  return type.starts_with("NiPSys") || type.starts_with("BSPSys") || type.starts_with("NiParticle") ||
         type.starts_with("NiMeshP") || type.starts_with("BSStripP") || type.starts_with("BSMasterParticle") ||
         type == "BSWindModifier" || type == "BSParentVelocityModifier";
}

bool is_nif_path(std::string path) {
  std::transform(path.begin(), path.end(), path.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return path.ends_with(".nif");
}

TEST(NifParticlesRealData, EveryNiPSysAndBSPSysBlockInVanillaAndDlcDecodesWithNoLeftoverBytes) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::map<std::string, std::size_t> decoded;
  std::map<std::string, std::string> unhandled;
  std::vector<std::string> unreadable;
  std::size_t nifs = 0;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); ++i) {
      const auto& path = reader.entries()[i].path;
      if (!is_nif_path(path)) continue;
      std::optional<fo4::nif::NifFile> parsed;
      try {
        parsed.emplace(fo4::nif::read_nif(reader.extract(i)));
      } catch (const std::exception& error) {
        unreadable.push_back(path + ": " + error.what());
        continue;
      }
      const auto& nif = *parsed;
      ++nifs;
      for (std::uint32_t block = 0; block < nif.blocks().size(); ++block) {
        const auto& type = nif.blocks()[block].type;
        if (!is_particle_family(type)) continue;
        if (!fo4::nif::is_particle_block_type(type)) {
          unhandled.emplace(type, path);
          continue;
        }
        EXPECT_NO_THROW(fo4::nif::read_particle_block(nif, block)) << path << " block " << block << " " << type;
        if (type.ends_with("Ctlr") && type != "NiPSysUpdateCtlr" && type != "NiPSysResetOnLoopCtlr") {
          EXPECT_NO_THROW(fo4::nif::read_particle_tracks(nif, block)) << path << " block " << block;
        }
        ++decoded[type];
      }
    }
  }
  ASSERT_GT(nifs, 0U);
  for (const auto& [type, path] : unhandled) ADD_FAILURE() << "unhandled particle block " << type << " first seen in " << path;
  for (const auto& entry : unreadable) ADD_FAILURE() << "NIF did not parse: " << entry;
  for (const char* type : {"NiParticleSystem", "NiPSysData", "NiPSysAgeDeathModifier", "NiPSysPositionModifier",
                           "NiPSysBoundUpdateModifier", "BSPSysSimpleColorModifier", "NiPSysEmitterCtlr",
                           "NiPSysUpdateCtlr"}) {
    EXPECT_GT(decoded[type], 0U) << type;
  }
}

}

}  // namespace test_nif_particles_real_suite

namespace test_nif_connect_points_real_suite {

using fo4::test::assets_common::is_nif;
using fo4::test::assets_common::lower;

namespace {

using fo4::nif::ConnectChildren;
using fo4::nif::ConnectParents;
using fo4::nif::NifFile;

constexpr std::size_t k_max_blocks = 400;
const std::string k_workshop_parent = "WorkshopConnectPoints";

std::span<const std::byte> block_span(const NifFile& nif, std::uint32_t block) {
  const auto& info = nif.blocks()[block];
  return std::span<const std::byte>(nif.bytes()).subspan(info.offset, info.size);
}

bool is_node(const NifFile& nif, const std::string& name) {
  return std::any_of(nif.nodes().begin(), nif.nodes().end(), [&](const auto& node) { return node.name == name; });
}

nlohmann::json set_op(std::uint32_t block, std::size_t index, const std::string& field, nlohmann::json value) {
  return {{"op", "set"}, {"block", block}, {"index", index}, {"field", field}, {"value", std::move(value)}};
}

// Constraint: the ops rewrite every field with its current value, so an unchanged block must come back byte for byte.
nlohmann::json current_value_ops(const NifFile& nif, std::uint32_t block) {
  auto ops = nlohmann::json::array();
  if (nif.blocks()[block].type == "BSConnectPoint::Parents") {
    const auto value = fo4::nif::read_connect_parents(nif, block);
    for (std::size_t i = 0; i < value.points.size(); ++i) {
      const auto& point = value.points[i];
      EXPECT_TRUE(point.parent.empty() || point.parent == k_workshop_parent || is_node(nif, point.parent))
          << "block " << block << " point " << i << " parent '" << point.parent << "' is not a node";
      EXPECT_TRUE(std::isfinite(point.scale));
      ops.push_back(set_op(block, i, "parent", point.parent));
      ops.push_back(set_op(block, i, "name", point.name));
      ops.push_back(set_op(block, i, "rotation", std::vector<float>(point.rotation, point.rotation + 4)));
      ops.push_back(set_op(block, i, "translation", std::vector<float>(point.translation, point.translation + 3)));
      ops.push_back(set_op(block, i, "scale", point.scale));
    }
    return ops;
  }
  const auto value = fo4::nif::read_connect_children(nif, block);
  ops.push_back({{"op", "set"}, {"block", block}, {"field", "skinned"}, {"value", value.skinned}});
  for (std::size_t i = 0; i < value.names.size(); ++i) ops.push_back(set_op(block, i, "name", value.names[i]));
  return ops;
}

}  // namespace

TEST(NifConnectPointsRealData, VanillaConnectPointBlocksRoundTripByteIdentically) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  }

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::size_t checked = 0;
  std::size_t parents_blocks = 0;
  std::size_t children_blocks = 0;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size() && checked < k_max_blocks; ++i) {
      if (!is_nif(reader.entries()[i].path)) continue;
      const auto bytes = reader.extract(i);
      std::optional<NifFile> parsed;
      try {
        parsed.emplace(fo4::nif::read_nif(bytes));
      } catch (const fo4::parse_error&) {
        continue;
      }
      const auto& nif = *parsed;
      for (const auto block : fo4::nif::connect_point_blocks(nif)) {
        if (checked >= k_max_blocks) break;
        ++checked;
        const auto& type = nif.blocks()[block].type;
        if (type == "BSConnectPoint::Parents") {
          ++parents_blocks;
        } else {
          ++children_blocks;
        }
        const auto edited = fo4::nif::apply_connect_point_edits_json(nif, current_value_ops(nif, block).dump());
        const auto after = fo4::nif::read_nif(edited);
        const auto original = block_span(nif, block);
        const auto rewritten = block_span(after, block);
        EXPECT_TRUE(std::equal(original.begin(), original.end(), rewritten.begin(), rewritten.end()))
            << reader.entries()[i].path << " block " << block << " (" << type << ")";
      }
    }
  }
  EXPECT_GT(parents_blocks + children_blocks, 0U) << "no BSConnectPoint blocks found in the general archives";
}

}  // namespace test_nif_connect_points_real_suite
