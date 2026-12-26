#include "assets_test_common.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/c_api_collision_names.h"
#include "fo4/core/error.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/nif_write.hpp"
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
#include <filesystem>
#include <iostream>
#include <map>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace test_collision_attach_real_suite {

using fo4::test::assets_common::lower;

namespace {

constexpr std::size_t k_max_rebuilds = 40;
constexpr std::size_t k_entry_stride = 37;
constexpr std::string_view k_layout_refusal = "reference layout";
constexpr std::string_view k_ambiguous_refusal = "; the node is ambiguous";
constexpr std::string_view k_ragdoll_refusal = "part of a ragdoll system";

bool is_nif(const std::string& path) {
  const auto text = lower(path);
  return text.size() >= 4 && text.substr(text.size() - 4) == ".nif";
}

enum class Outcome { rebuilt, refused, failed, unchanged, ambiguous };

std::ptrdiff_t nodes_named(const fo4::nif::NifFile& nif, const std::string& name) {
  return std::count_if(nif.nodes().begin(), nif.nodes().end(), [&name](const auto& node) { return node.name == name; });
}

Outcome strip_and_reattach(const fo4::nif::NifFile& nif, const fo4::nif::CollisionBlob& blob, std::string& message) {
  const auto name = nif.nodes()[static_cast<std::size_t>(blob.target_node)].name;
  const auto same_name = nodes_named(nif, name);
  try {
    const auto stripped_bytes = fo4::nif::remove_node_collision(nif, name);
    if (same_name > 1) {
      message = "a name shared by " + std::to_string(same_name) + " nodes was not refused";
      return Outcome::failed;
    }
    if (stripped_bytes == fo4::nif::write_nif(nif)) return Outcome::unchanged;
    const auto stripped = fo4::nif::read_nif(stripped_bytes);
    const auto removed = nif.blocks().size() - stripped.blocks().size();
    if (removed < 1 || removed > 2) {
      message = "removed " + std::to_string(removed) + " blocks for one collision";
      return Outcome::failed;
    }
    const auto rebuilt = fo4::nif::read_nif(fo4::nif::set_node_collision(stripped, name, blob.bytes, blob.body_id));
    if (rebuilt.blocks().size() != nif.blocks().size() + 2 - removed) {
      message = "block count after re-attach is " + std::to_string(rebuilt.blocks().size());
      return Outcome::failed;
    }
    if (rebuilt.roots() != nif.roots() || rebuilt.nodes().size() != nif.nodes().size()) {
      message = "root or node list changed";
      return Outcome::failed;
    }
    const auto blobs = fo4::nif::read_collision_blobs(rebuilt);
    const auto found = std::find_if(blobs.begin(), blobs.end(), [&name, &rebuilt](const fo4::nif::CollisionBlob& other) {
      return other.target_node >= 0 && rebuilt.nodes()[static_cast<std::size_t>(other.target_node)].name == name;
    });
    if (found == blobs.end() || found->bytes != blob.bytes || found->flags != blob.flags ||
        found->body_id != blob.body_id) {
      message = "collision on " + name + " does not read back equal";
      return Outcome::failed;
    }
    fo4::nif::read_shapes(rebuilt);
    const auto original_findings = fo4::nif::lint_collision(nif);
    for (const auto& finding : fo4::nif::lint_collision(rebuilt)) {
      const auto known = std::any_of(original_findings.begin(), original_findings.end(),
                                     [&finding](const fo4::nif::CollisionFinding& kept) { return kept.issue == finding.issue; });
      if (!known) {
        message = "lint finding kind added on " + name;
        return Outcome::failed;
      }
    }
    return Outcome::rebuilt;
  } catch (const fo4::parse_error& error) {
    message = error.parse_message();
    if (message.find(k_ambiguous_refusal) != std::string::npos) {
      if (same_name > 1 && message.find("node '" + name + "' names " + std::to_string(same_name) + " nodes") == 0) {
        return Outcome::ambiguous;
      }
      message = "ambiguity refusal disagrees with the " + std::to_string(same_name) + " nodes named " + name + ": " + message;
      return Outcome::failed;
    }
    const bool refusal = message.find(k_layout_refusal) != std::string::npos ||
                         message.find(k_ragdoll_refusal) != std::string::npos;
    return refusal ? Outcome::refused : Outcome::failed;
  }
}

}

TEST(CollisionAttachRealData, VanillaStripAndReattachReadsBackEqual) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  }

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::size_t nifs = 0;
  std::size_t rebuilt = 0;
  std::size_t refused = 0;
  std::size_t failed = 0;
  std::string first_failure;
  std::string first_refusal;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size() && rebuilt + refused < k_max_rebuilds; i += k_entry_stride) {
      const auto& path = reader.entries()[i].path;
      if (!is_nif(path)) continue;
      ++nifs;
      try {
        const auto nif = fo4::nif::read_nif(reader.extract(i));
        const auto blobs = fo4::nif::read_collision_blobs(nif);
        const auto first = std::find_if(blobs.begin(), blobs.end(), [](const fo4::nif::CollisionBlob& blob) {
          return blob.owner >= 0 && blob.target_node >= 0;
        });
        if (first == blobs.end()) continue;
        std::string message;
        switch (strip_and_reattach(nif, *first, message)) {
          case Outcome::rebuilt:
            ++rebuilt;
            break;
          case Outcome::refused:
            ++refused;
            if (first_refusal.empty()) first_refusal = path + ": " + message;
            break;
          case Outcome::unchanged:
          case Outcome::ambiguous:
            break;
          case Outcome::failed:
            ++failed;
            if (first_failure.empty()) first_failure = path + ": " + message;
            break;
        }
      } catch (const fo4::parse_error& error) {
        ++failed;
        if (first_failure.empty()) first_failure = path + ": " + error.parse_message();
      }
    }
  }

  std::cout << "nifs " << nifs << ", strip and re-attach rebuilt " << rebuilt << ", refused for a missing layout "
            << refused << ", failed " << failed << '\n';
  if (!first_refusal.empty()) std::cout << "first refusal: " << first_refusal << '\n';
  if (!first_failure.empty()) std::cout << "first failure: " << first_failure << '\n';
  RecordProperty("rebuilt_count", std::to_string(rebuilt));
  RecordProperty("refused_count", std::to_string(refused));
  EXPECT_EQ(failed, 0U) << first_failure;
  EXPECT_GT(rebuilt, 0U);
}

namespace {

bool contains_text(const std::vector<std::byte>& bytes, std::string_view text) {
  const std::string_view view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  return view.find(text) != std::string_view::npos;
}

std::string refused_block_type(const std::string& message) {
  constexpr std::string_view k_prefix = "block type ";
  const auto start = message.find(k_prefix);
  if (start == std::string::npos) return message;
  const auto begin = start + k_prefix.size();
  const auto end = message.find(' ', begin);
  return message.substr(begin, end == std::string::npos ? std::string::npos : end - begin);
}

}

TEST(CollisionAttachRealData, VanillaSegmentedShapeCollisionsRebuildWithoutARefusal) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  }

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::size_t candidates = 0;
  std::size_t rebuilt = 0;
  std::size_t unchanged = 0;
  std::size_t ambiguous = 0;
  std::size_t segmented_refusals = 0;
  std::size_t failed = 0;
  std::map<std::string, std::size_t> refused_types;
  std::string first_segmented;
  std::string first_failure;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); ++i) {
      const auto& path = reader.entries()[i].path;
      if (!is_nif(path)) continue;
      const auto bytes = reader.extract(i);
      if (!contains_text(bytes, "bhkNPCollisionObject")) continue;
      if (!contains_text(bytes, "BSSubIndexTriShape") && !contains_text(bytes, "BSConnectPoint")) continue;
      ++candidates;
      try {
        const auto nif = fo4::nif::read_nif(bytes);
        const auto blobs = fo4::nif::read_collision_blobs(nif);
        const auto first = std::find_if(blobs.begin(), blobs.end(), [](const fo4::nif::CollisionBlob& blob) {
          return blob.owner >= 0 && blob.target_node >= 0;
        });
        if (first == blobs.end()) continue;
        const auto name = nif.nodes()[static_cast<std::size_t>(first->target_node)].name;
        try {
          fo4::nif::remove_node_collision(nif, name);
        } catch (const fo4::parse_error& error) {
          const auto message = error.parse_message();
          if (message.find(k_ambiguous_refusal) != std::string::npos) {
            std::string checked;
            if (strip_and_reattach(nif, *first, checked) == Outcome::ambiguous) {
              ++ambiguous;
            } else {
              ++failed;
              if (first_failure.empty()) first_failure = path + ": " + checked;
            }
            continue;
          }
          if (message.find(k_ragdoll_refusal) != std::string::npos) continue;
          if (message.find(k_layout_refusal) == std::string::npos) {
            ++failed;
            if (first_failure.empty()) first_failure = path + ": " + message;
            continue;
          }
          const auto type = refused_block_type(message);
          ++refused_types[type];
          if (type == "BSSubIndexTriShape") {
            ++segmented_refusals;
            if (first_segmented.empty()) first_segmented = path + ": " + message;
          }
          continue;
        }
        std::string message;
        switch (strip_and_reattach(nif, *first, message)) {
          case Outcome::rebuilt:
            ++rebuilt;
            break;
          case Outcome::unchanged:
            ++unchanged;
            break;
          case Outcome::ambiguous:
            ++ambiguous;
            break;
          case Outcome::refused:
            ++failed;
            if (first_failure.empty()) first_failure = path + ": " + message;
            break;
          case Outcome::failed:
            ++failed;
            if (first_failure.empty()) first_failure = path + ": " + message;
            break;
        }
      } catch (const fo4::parse_error& error) {
        ++failed;
        if (first_failure.empty()) first_failure = path + ": " + error.parse_message();
      }
    }
  }

  std::cout << "collision files with a segmented or connect-point block " << candidates << ", strip and re-attach rebuilt "
            << rebuilt << ", unchanged " << unchanged << ", refused for a node name shared by several nodes " << ambiguous << ", failed " << failed << ", segmented refusals "
            << segmented_refusals << '\n';
  for (const auto& [type, count] : refused_types) std::cout << "refused for block type " << type << ": " << count << '\n';
  if (!first_segmented.empty()) std::cout << "first segmented refusal: " << first_segmented << '\n';
  if (!first_failure.empty()) std::cout << "first failure: " << first_failure << '\n';
  RecordProperty("segmented_candidate_count", std::to_string(candidates));
  RecordProperty("segmented_rebuilt_count", std::to_string(rebuilt));
  RecordProperty("ambiguous_refused_count", std::to_string(ambiguous));
  EXPECT_EQ(failed, 0U) << first_failure;
  EXPECT_EQ(segmented_refusals, 0U) << first_segmented;
  EXPECT_GT(rebuilt, 0U);
  EXPECT_EQ(ambiguous, 18U);
}

}  // namespace test_collision_attach_real_suite

namespace test_collision_names_real_suite {

TEST(CapiCollisionNamesReal, NamesLayersAndMaterialsFromTheBaseGame) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const auto master = (std::filesystem::path{dir} / "Fallout4.esm").string();
  if (!std::filesystem::exists(master)) GTEST_SKIP() << "no Fallout4.esm under " << dir;

  const char* paths[] = {master.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_collision_names* names = nullptr;
  ASSERT_EQ(radicle_collision_names_build(env, &names), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_env_destroy(env);

  size_t layers = 0;
  size_t materials = 0;
  ASSERT_EQ(radicle_collision_names_counts(names, &layers, &materials), RADICLE_STATUS_OK);
  std::cout << "[collision names] layers=" << layers << " materials=" << materials << "\n";
  EXPECT_GT(layers, 0u);
  EXPECT_GT(materials, 0u);

  size_t named = 0;
  for (std::uint32_t id = 0; id < layers; ++id) {
    const char* name = nullptr;
    ASSERT_EQ(radicle_collision_names_layer(names, id, &name), RADICLE_STATUS_OK);
    if (name != nullptr) {
      EXPECT_NE(std::string{name}.size(), 0u);
      ++named;
    }
  }
  EXPECT_GT(named, 0u);
  radicle_collision_names_destroy(names);
}

// Detects: the collides-with-nothing flag drifting from the COLL CollidesWith data on the base game: only L_NAVCUT (49) has an empty list nobody lists, so the flagged set must be exactly {49}; it must also stay inside the 21 layers the engine freezes as collides-with-nothing (HavokLayers.VanillaCollidesWithNothing, used here only as an oracle), which a read of the lists wrongly widened or a parse failure that flags every layer would break.
TEST(CapiCollisionNamesReal, FlagsOnlyL_NavcutAsCollidingWithNothingInTheBaseGame) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const auto master = (std::filesystem::path{dir} / "Fallout4.esm").string();
  if (!std::filesystem::exists(master)) GTEST_SKIP() << "no Fallout4.esm under " << dir;

  const char* paths[] = {master.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_collision_names* names = nullptr;
  ASSERT_EQ(radicle_collision_names_build(env, &names), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_env_destroy(env);

  size_t layers = 0;
  size_t materials = 0;
  ASSERT_EQ(radicle_collision_names_counts(names, &layers, &materials), RADICLE_STATUS_OK);
  constexpr std::array<std::uint32_t, 21> engine_list{12, 16, 18, 19, 21, 22, 23, 24, 25, 34, 36,
                                                      37, 42, 44, 45, 47, 48, 49, 51, 52, 54};
  std::vector<std::uint32_t> flagged;
  for (std::uint32_t id = 0; id < layers; ++id) {
    std::int32_t flag = -1;
    ASSERT_EQ(radicle_collision_names_layer_collides_with_nothing(names, id, &flag), RADICLE_STATUS_OK);
    if (flag == 1) flagged.push_back(id);
  }
  radicle_collision_names_destroy(names);
  std::cout << "[collision names] flagged layers=" << flagged.size() << '\n';
  EXPECT_EQ(flagged, (std::vector<std::uint32_t>{49}));
  for (const auto id : flagged) EXPECT_NE(std::find(engine_list.begin(), engine_list.end(), id), engine_list.end()) << id;
}

// Detects (invariant): the per-layer CollidesWith read drifting from the base game's COLL data: a read scan of Fallout4.esm shows the lists are symmetric (A lists B exactly when B lists A), L_NAVCUT (49) is empty, L_ACOUSTIC_SPACE (21) lists only L_CAMERASPHERE (36) and L_DEADACTORZONE (47) only L_DEADBIP (32); a wrong index mapping or a dropped entry breaks the symmetry or those rows.
TEST(CapiCollisionNamesReal, ReturnsSymmetricCollidesWithListsInTheBaseGame) {
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  if (dir == nullptr) GTEST_SKIP() << "set FO4_DATA_DIR to the Fallout 4 Data folder to run this";
  const auto master = (std::filesystem::path{dir} / "Fallout4.esm").string();
  if (!std::filesystem::exists(master)) GTEST_SKIP() << "no Fallout4.esm under " << dir;

  const char* paths[] = {master.c_str()};
  radicle_env* env = nullptr;
  ASSERT_EQ(radicle_env_load(paths, 1, &env), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_collision_names* names = nullptr;
  ASSERT_EQ(radicle_collision_names_build(env, &names), RADICLE_STATUS_OK) << radicle_last_error();
  radicle_env_destroy(env);

  size_t layers = 0;
  size_t materials = 0;
  ASSERT_EQ(radicle_collision_names_counts(names, &layers, &materials), RADICLE_STATUS_OK);
  std::vector<std::set<std::uint32_t>> lists(layers);
  for (std::uint32_t id = 0; id < layers; ++id) {
    const std::uint32_t* values = nullptr;
    size_t count = 0;
    ASSERT_EQ(radicle_collision_names_layer_collides_with(names, id, &values, &count), RADICLE_STATUS_OK);
    lists[id].insert(values, values + count);
    EXPECT_EQ(lists[id].size(), count) << "layer " << id << " list is not unique";
  }
  size_t buoyant_materials = 0;
  for (size_t index = 0; index < materials; ++index) {
    std::uint32_t mat_id = 0;
    const char* mat_name = nullptr;
    ASSERT_EQ(radicle_collision_names_material_at(names, index, &mat_id, &mat_name), RADICLE_STATUS_OK);
    float buoyancy = 0.0f;
    std::int32_t found = 0;
    ASSERT_EQ(radicle_collision_names_material_buoyancy(names, mat_id, &buoyancy, &found), RADICLE_STATUS_OK);
    EXPECT_EQ(found, 1);
    EXPECT_TRUE(std::isfinite(buoyancy)) << "material " << (mat_name ? mat_name : "?") << " has non-finite buoyancy";
    if (buoyancy > 0.0f) ++buoyant_materials;
  }
  EXPECT_GT(buoyant_materials, 0u);
  radicle_collision_names_destroy(names);
  size_t asymmetric = 0;
  for (std::uint32_t id = 0; id < layers; ++id)
    for (const auto other : lists[id])
      if (other >= layers || !lists[other].contains(id)) ++asymmetric;
  EXPECT_EQ(asymmetric, 0u);
  ASSERT_GT(layers, 54u);
  EXPECT_TRUE(lists[49].empty());
  EXPECT_EQ(lists[21], (std::set<std::uint32_t>{36}));
  EXPECT_EQ(lists[47], (std::set<std::uint32_t>{32}));
}

}  // namespace test_collision_names_real_suite

namespace test_collision_plain_real_suite {

using fo4::test::assets_common::is_nif;
using fo4::test::assets_common::lower;

namespace {

constexpr std::size_t k_entry_stride = 11;
constexpr std::size_t k_max_models = 1500;
constexpr float k_zero_vertex = 1.0e-4f;

bool finite(const std::array<float, 3>& v) { return std::isfinite(v[0]) && std::isfinite(v[1]) && std::isfinite(v[2]); }

bool shape_is_sound(const fo4::nif::PlainShape& shape) {
  using fo4::nif::PlainShapeKind;
  if (!finite(shape.origin)) return false;
  for (const float value : shape.basis) {
    if (!std::isfinite(value)) return false;
  }
  switch (shape.kind) {
    case PlainShapeKind::box:
      return finite(shape.half_extents) && shape.half_extents[0] > 0.0f && shape.half_extents[1] > 0.0f &&
             shape.half_extents[2] > 0.0f;
    case PlainShapeKind::sphere:
      return shape.radius > 0.0f && std::isfinite(shape.radius);
    case PlainShapeKind::capsule:
      return shape.radius > 0.0f && std::isfinite(shape.radius) && finite(shape.point_a) && finite(shape.point_b);
    case PlainShapeKind::convex_hull:
      return shape.points.size() >= 12 && shape.points.size() % 3 == 0 &&
             std::all_of(shape.points.begin(), shape.points.end(), [](float v) { return std::isfinite(v); });
    case PlainShapeKind::triangle_mesh: {
      const std::size_t vertices = shape.points.size() / 3;
      if (shape.indices.empty() || shape.indices.size() % 3 != 0) return false;
      if (shape.triangle_materials.size() != shape.indices.size() / 3) return false;
      return std::all_of(shape.indices.begin(), shape.indices.end(),
                         [&](std::uint32_t index) { return index < vertices; });
    }
  }
  return false;
}

}

TEST(CollisionPlainReal, VanillaSystemsBuildSoundShapesInEngineAxes) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  }

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::size_t models = 0;
  std::size_t systems = 0;
  std::size_t bodies = 0;
  std::size_t shapes = 0;
  std::size_t skipped = 0;
  std::size_t undecodable = 0;
  std::size_t unsound = 0;
  std::size_t read_failures = 0;
  std::string first_failure;
  std::size_t dynamic_with_mass = 0;
  std::size_t dynamic_without_mass = 0;
  std::size_t spheres_at_origin_with_body_offset = 0;
  std::size_t spheres_off_origin = 0;
  std::array<std::size_t, 6> by_kind{};

  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size() && models < k_max_models; i += k_entry_stride) {
      const auto& path = reader.entries()[i].path;
      if (!is_nif(path)) continue;
      std::vector<fo4::nif::CollisionBlob> blobs;
      try {
        blobs = fo4::nif::read_collision_blobs(fo4::nif::read_nif(reader.extract(i)));
      } catch (const fo4::parse_error& error) {
        ++read_failures;
        if (first_failure.empty()) first_failure = path + ": " + error.what();
        continue;
      }
      if (blobs.empty()) continue;
      ++models;
      systems += blobs.size();
      const auto plain = fo4::nif::build_plain_collision(blobs);
      bodies += plain.bodies.size();
      shapes += plain.shapes.size();
      skipped += plain.skipped_shapes;
      undecodable += plain.undecodable_systems;
      for (const auto& shape : plain.shapes) {
        ++by_kind[static_cast<std::size_t>(shape.kind)];
        if (!shape_is_sound(shape)) {
          ++unsound;
          ADD_FAILURE() << path << " collision " << shape.system << " body " << shape.body;
        }
      }
      for (const auto& body : plain.bodies) {
        if (!body.dynamic) continue;
        ++(body.has_mass ? dynamic_with_mass : dynamic_without_mass);
      }
      for (const auto& blob : blobs) {
        try {
          const auto sys = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blob.bytes));
          for (const auto& body : sys.bodies) {
            if (body.shape < 0) continue;
            const auto& shape = sys.shapes[static_cast<std::size_t>(body.shape)];
            if (shape.kind != fo4::nif::HknpShapeKind::sphere) continue;
            const bool zero_vertex = std::fabs(shape.point_a[0]) < k_zero_vertex &&
                                     std::fabs(shape.point_a[1]) < k_zero_vertex &&
                                     std::fabs(shape.point_a[2]) < k_zero_vertex;
            const bool body_offset = std::fabs(body.position[0]) > k_zero_vertex ||
                                     std::fabs(body.position[1]) > k_zero_vertex ||
                                     std::fabs(body.position[2]) > k_zero_vertex;
            if (zero_vertex && body_offset) ++spheres_at_origin_with_body_offset;
            if (!zero_vertex) ++spheres_off_origin;
          }
        } catch (const fo4::parse_error&) {
        }
      }
    }
  }

  std::cout << "models " << models << ", systems " << systems << ", bodies " << bodies << ", shapes " << shapes
            << ", skipped " << skipped << ", undecodable systems " << undecodable << '\n';
  std::cout << "box " << by_kind[1] << ", sphere " << by_kind[2] << ", capsule " << by_kind[3] << ", hull "
            << by_kind[4] << ", mesh " << by_kind[5] << '\n';
  std::cout << "dynamic bodies with mass " << dynamic_with_mass << ", without " << dynamic_without_mass << '\n';
  std::cout << "top-level spheres with a zero vertex and an offset body " << spheres_at_origin_with_body_offset
            << ", with a non-zero vertex " << spheres_off_origin << '\n';
  RecordProperty("shape_count", std::to_string(shapes));
  RecordProperty("skipped_shapes", std::to_string(skipped));
  RecordProperty("undecodable_systems", std::to_string(undecodable));
  EXPECT_GT(shapes, 0U);
  EXPECT_EQ(unsound, 0U);
  EXPECT_EQ(read_failures, 0U) << first_failure;
}

}  // namespace test_collision_plain_real_suite

namespace test_nif_collision_compound_real_suite {

using fo4::test::assets_common::has_packfile_magic;
using fo4::test::assets_common::is_nif;
using fo4::test::assets_common::lower;

namespace {

constexpr std::size_t k_entry_stride = 37;

std::size_t child_primitive_count(const fo4::nif::HknpShape& shape) {
  if (shape.kind == fo4::nif::HknpShapeKind::compressed_mesh) return shape.mesh_triangles.size();
  return shape.vertices.size();
}

}

TEST(NifCollisionCompoundRealData, VanillaCompoundsReauthorToTheSameChildren) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  }

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::size_t compounds = 0;
  std::size_t rebuilt = 0;
  std::size_t skipped_unsupported = 0;
  std::size_t failures = 0;
  std::string first_failure;
  std::string first_mismatch;

  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); i += k_entry_stride) {
      const auto& path = reader.entries()[i].path;
      if (!is_nif(path)) continue;
      try {
        const auto nif = fo4::nif::read_nif(reader.extract(i));
        for (const auto& blob : fo4::nif::read_collision_blobs(nif)) {
          if (!has_packfile_magic(blob.bytes, 0)) continue;
          const auto system =
              fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blob.bytes));
          for (const auto& shape : system.shapes) {
            if (shape.kind != fo4::nif::HknpShapeKind::compound) continue;
            if (shape.instances.empty()) continue;
            bool supported = true;
            for (const auto& instance : shape.instances) {
              if (instance.shape < 0 ||
                  static_cast<std::size_t>(instance.shape) >= system.shapes.size()) {
                supported = false;
                break;
              }
            }
            if (!supported) {
              ++skipped_unsupported;
              continue;
            }
            ++compounds;
            std::vector<fo4::nif::HknpCompoundChild> children;
            children.reserve(shape.instances.size());
            for (const auto& instance : shape.instances) {
              fo4::nif::HknpCompoundChild child;
              child.shape = system.shapes[static_cast<std::size_t>(instance.shape)];
              child.placement = instance;
              children.push_back(std::move(child));
            }
            try {
              const auto authored = fo4::nif::author_hknp_compound_body(children, {});
              const auto again = fo4::nif::decode_hknp_system(
                  fo4::nif::read_hknp_packfile(fo4::nif::write_hknp_packfile(authored)));
              const fo4::nif::HknpShape* again_compound = nullptr;
              for (const auto& candidate : again.shapes) {
                if (candidate.kind == fo4::nif::HknpShapeKind::compound) {
                  again_compound = &candidate;
                  break;
                }
              }
              if (again_compound == nullptr ||
                  again_compound->instances.size() != shape.instances.size()) {
                if (first_mismatch.empty()) first_mismatch = path + " block " + std::to_string(blob.block);
                continue;
              }
              bool same = true;
              for (std::size_t k = 0; k < shape.instances.size() && same; ++k) {
                const auto& want = system.shapes[static_cast<std::size_t>(shape.instances[k].shape)];
                const auto& got =
                    again.shapes[static_cast<std::size_t>(again_compound->instances[k].shape)];
                same = got.kind == want.kind &&
                       child_primitive_count(got) == child_primitive_count(want);
                for (std::size_t axis = 0; axis < 3 && same; ++axis) {
                  same = std::fabs(again_compound->instances[k].translation[axis] -
                                   shape.instances[k].translation[axis]) <= 1.0e-4f;
                }
              }
              if (same) {
                ++rebuilt;
              } else if (first_mismatch.empty()) {
                first_mismatch = path + " block " + std::to_string(blob.block);
              }
            } catch (const std::invalid_argument& error) {
              ++failures;
              if (first_failure.empty()) first_failure = path + ": " + error.what();
            } catch (const fo4::parse_error& error) {
              ++failures;
              if (first_failure.empty()) first_failure = path + ": " + error.parse_message();
            }
          }
        }
      } catch (const fo4::parse_error& error) {
        ++failures;
        if (first_failure.empty()) first_failure = path + ": " + error.parse_message();
      }
    }
  }

  std::cout << "compounds " << compounds << ", rebuilt to the same children " << rebuilt
            << ", skipped unsupported " << skipped_unsupported << ", failures " << failures << '\n';
  if (!first_mismatch.empty()) std::cout << "first mismatch: " << first_mismatch << '\n';
  if (!first_failure.empty()) std::cout << "first failure: " << first_failure << '\n';
  RecordProperty("compound_count", std::to_string(compounds));
  RecordProperty("compound_rebuilt_count", std::to_string(rebuilt));

  EXPECT_EQ(failures, 0U) << first_failure;
  EXPECT_GT(compounds, 0U);
  EXPECT_EQ(rebuilt, compounds) << first_mismatch;
}

}  // namespace test_nif_collision_compound_real_suite
