#include "assets_test_common.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/collision/collision.hpp"
#include "fo4/nif/havok/hknp_packfile.hpp"
#include "fo4/nif/nif.hpp"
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
#include <cstring>
#include <filesystem>
#include <functional>
#include <iostream>
#include <map>
#include <optional>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_hknp_constraints_real_suite {

namespace {

constexpr std::size_t k_entry_stride = 7;

struct ClassTally {
  std::size_t total{0};
  std::size_t exact{0};
  std::map<std::size_t, std::size_t> differing_offsets;
};

std::vector<std::size_t> packfile_starts(const std::vector<std::byte>& bytes) {
  static constexpr std::array<std::byte, 4> k_magic = {std::byte{0x57}, std::byte{0xE0}, std::byte{0xE0},
                                                       std::byte{0x57}};
  std::vector<std::size_t> starts;
  if (bytes.size() < 8) return starts;
  auto hit = std::search(bytes.begin() + 4, bytes.end(), k_magic.begin(), k_magic.end());
  while (hit != bytes.end()) {
    starts.push_back(static_cast<std::size_t>(hit - bytes.begin()));
    hit = std::search(hit + 4, bytes.end(), k_magic.begin(), k_magic.end());
  }
  return starts;
}

std::uint32_t u32_at(const std::vector<std::byte>& bytes, std::size_t at) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[at + i])) << (8 * i);
  }
  return value;
}

float f32_at(const std::vector<std::byte>& bytes, std::size_t at) {
  const std::uint32_t bits = u32_at(bytes, at);
  float value = 0.0f;
  std::memcpy(&value, &bits, sizeof value);
  return value;
}

bool mentions_constraints(const std::vector<std::byte>& bytes) {
  static constexpr std::array<std::byte, 10> k_text = {std::byte{'C'}, std::byte{'o'}, std::byte{'n'}, std::byte{'s'},
                                                       std::byte{'t'}, std::byte{'r'}, std::byte{'a'}, std::byte{'i'},
                                                       std::byte{'n'}, std::byte{'t'}};
  return std::search(bytes.begin(), bytes.end(), k_text.begin(), k_text.end()) != bytes.end();
}

void tally(std::map<std::string, ClassTally>& tallies, const std::string& kind, const std::vector<std::byte>& encoded,
           const std::vector<std::byte>& stored) {
  ClassTally& entry = tallies[kind];
  ++entry.total;
  if (encoded == stored) {
    ++entry.exact;
    return;
  }
  for (std::size_t i = 0; i < std::min(encoded.size(), stored.size()); ++i) {
    if (encoded[i] != stored[i]) ++entry.differing_offsets[i];
  }
}

}

TEST(HknpConstraintRealData, VanillaConstraintsWalkFullyAndWriteBackToTheStoredBytes) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  }

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::map<std::string, ClassTally> tallies;
  std::size_t packfiles = 0;
  std::size_t rebuild_mismatches = 0;
  std::string first_rebuild;
  std::size_t constraints = 0;
  std::size_t unread = 0;
  std::size_t failures = 0;
  std::string first_unread;
  std::string first_failure;

  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); i += k_entry_stride) {
      const auto& path = reader.entries()[i].path;
      if (path.size() < 4 || path.compare(path.size() - 4, 4, ".nif") != 0) continue;
      const auto bytes = reader.extract(i);
      if (!mentions_constraints(bytes)) continue;
      for (const std::size_t m : packfile_starts(bytes)) {
        const std::size_t length = u32_at(bytes, m - 4);
        if (length < 0x50 || length > bytes.size() - m) continue;
        const std::span<const std::byte> packfile(bytes.data() + m, length);
        try {
          auto pack = fo4::nif::read_hknp_packfile(packfile);
          if (pack.objects.empty()) continue;
          const auto& root = pack.objects.front().class_name;
          if (root != "hknpPhysicsSystemData" && root != "hknpRagdollData") continue;
          ++packfiles;
          const auto rebuilt = fo4::nif::write_hknp_packfile(pack);
          if (!std::equal(rebuilt.begin(), rebuilt.end(), packfile.begin(), packfile.end())) {
            ++rebuild_mismatches;
            if (first_rebuild.empty()) first_rebuild = path + " at " + std::to_string(m);
          }
          const auto sys = fo4::nif::decode_hknp_system(std::move(pack));
          for (const auto& constraint : sys.constraints) {
            ++constraints;
            if (constraint.unread_atom != 0) {
              ++unread;
              if (first_unread.empty()) first_unread = path + " atom " + std::to_string(constraint.unread_atom);
            }
            if (constraint.object >= sys.packfile.objects.size()) continue;
            const auto& data = sys.packfile.objects[constraint.object].bytes;
            if (constraint.kind == "hkpRagdollConstraintData") {
              tally(tallies, constraint.kind, fo4::nif::encode_ragdoll_constraint(constraint), data);
            } else if (constraint.kind == "hkpLimitedHingeConstraintData") {
              tally(tallies, constraint.kind, fo4::nif::encode_limited_hinge_constraint(constraint), data);
            } else if (constraint.kind == "hkpBallAndSocketConstraintData") {
              tally(tallies, constraint.kind, fo4::nif::encode_ball_and_socket_constraint(constraint), data);
            } else if (constraint.kind == "hkpPrismaticConstraintData") {
              tally(tallies, constraint.kind, fo4::nif::encode_prismatic_constraint(constraint), data);
            }
          }
          for (const auto& object : sys.packfile.objects) {
            if (object.class_name == "hknpBreakableConstraintData") {
              fo4::nif::HknpConstraint wrapper;
              wrapper.break_threshold = f32_at(object.bytes, 0x20);
              tally(tallies, object.class_name, fo4::nif::encode_breakable_constraint(wrapper), object.bytes);
            } else if (object.class_name == "hkpPositionConstraintMotor") {
              fo4::nif::HknpPositionMotor motor;
              motor.tau = f32_at(object.bytes, 32);
              motor.damping = f32_at(object.bytes, 36);
              motor.proportional_recovery_velocity = f32_at(object.bytes, 40);
              motor.constant_recovery_velocity = f32_at(object.bytes, 44);
              tally(tallies, object.class_name, fo4::nif::encode_position_motor(motor), object.bytes);
            }
          }
        } catch (const fo4::parse_error& error) {
          ++failures;
          if (first_failure.empty()) first_failure = path + ": " + error.parse_message();
        }
      }
    }
  }

  std::cout << "packfiles with constraint roots " << packfiles << ", rebuild mismatches " << rebuild_mismatches
            << ", constraints " << constraints
            << ", unread atoms " << unread << ", failures " << failures << '\n';
  for (const auto& [kind, entry] : tallies) {
    std::cout << kind << ": " << entry.exact << " of " << entry.total << " write back exactly";
    std::size_t shown = 0;
    for (const auto& [offset, count] : entry.differing_offsets) {
      if (shown++ == 6) break;
      std::cout << (shown == 1 ? ", differing at 0x" : ", 0x") << std::hex << offset << std::dec << " (" << count << ")";
    }
    std::cout << '\n';
    RecordProperty(kind + "_count", std::to_string(entry.total));
    RecordProperty(kind + "_exact_count", std::to_string(entry.exact));
  }
  if (!first_unread.empty()) std::cout << "first unread atom: " << first_unread << '\n';

  EXPECT_EQ(failures, 0U) << first_failure;
  EXPECT_EQ(rebuild_mismatches, 0U) << first_rebuild;
  EXPECT_EQ(unread, 0U) << first_unread;
  EXPECT_GT(constraints, 0U);
  for (const auto& [kind, entry] : tallies) {
    EXPECT_EQ(entry.exact, entry.total) << kind;
  }
}

}  // namespace test_hknp_constraints_real_suite

namespace test_hknp_mass_real_suite {

using fo4::test::assets_common::has_packfile_magic;
using fo4::test::assets_common::is_nif;
using fo4::test::assets_common::lower;

namespace {

constexpr std::size_t k_entry_stride = 37;
constexpr std::size_t k_max_systems = 400;
constexpr double k_relative = 1.0e-4;

bool axis_aligned_box(const fo4::nif::HknpShape& shape, fo4::nif::HknpVec3& low, fo4::nif::HknpVec3& high) {
  if (shape.vertices.size() < 8) return false;
  low = shape.vertices.front();
  high = shape.vertices.front();
  for (const auto& v : shape.vertices) {
    for (std::size_t k = 0; k < 3; ++k) {
      low[k] = std::min(low[k], v[k]);
      high[k] = std::max(high[k], v[k]);
    }
  }
  std::vector<fo4::nif::HknpVec3> distinct;
  for (const auto& v : shape.vertices) {
    for (std::size_t k = 0; k < 3; ++k) {
      if (v[k] != low[k] && v[k] != high[k]) return false;
    }
    if (std::find(distinct.begin(), distinct.end(), v) == distinct.end()) distinct.push_back(v);
  }
  return distinct.size() == 8;
}

float largest_component(const fo4::nif::HknpVec3& v) {
  return std::max({std::fabs(v[0]), std::fabs(v[1]), std::fabs(v[2])});
}

std::array<double, 3> solid_half(const fo4::nif::HknpShape& shape, const fo4::nif::HknpVec3& low,
                                 const fo4::nif::HknpVec3& high) {
  std::array<double, 3> half{};
  for (std::size_t k = 0; k < 3; ++k) {
    half[k] = (static_cast<double>(high[k]) - static_cast<double>(low[k])) / 2.0 + shape.convex_radius;
  }
  return half;
}

}

TEST(HknpMassRealData, VanillaBoxMassFollowsOneAndAHalfPhysical) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  }

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::size_t systems = 0;
  std::size_t boxes = 0;
  std::size_t volume_ok = 0;
  std::size_t centre_ok = 0;
  std::size_t inertia_ok = 0;
  double worst_volume = 0.0;
  double worst_inertia = 0.0;

  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size() && systems < k_max_systems; i += k_entry_stride) {
      const auto& path = reader.entries()[i].path;
      if (!is_nif(path)) continue;
      const auto nif = fo4::nif::read_nif(reader.extract(i));
      for (const auto& blob : fo4::nif::read_collision_blobs(nif)) {
        if (!has_packfile_magic(blob.bytes)) continue;
        const auto sys = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blob.bytes));
        ++systems;
        for (const auto& shape : sys.shapes) {
          if (shape.kind != fo4::nif::HknpShapeKind::convex || !shape.has_mass_properties) continue;
          fo4::nif::HknpVec3 low{};
          fo4::nif::HknpVec3 high{};
          if (!axis_aligned_box(shape, low, high)) continue;
          ++boxes;
          const auto& stored = shape.mass_properties;
          const auto half = solid_half(shape, low, high);
          const double volume = 8.0 * half[0] * half[1] * half[2];
          const double volume_error = std::fabs(stored.volume - volume) / volume;
          worst_volume = std::max(worst_volume, volume_error);
          if (volume_error <= k_relative) ++volume_ok;

          bool centre_match = true;
          const double centre_slack = largest_component(stored.center) / 32768.0 + 1.0e-6;
          for (std::size_t k = 0; k < 3; ++k) {
            const double c = (static_cast<double>(low[k]) + static_cast<double>(high[k])) / 2.0;
            if (std::fabs(stored.center[k] - c) > centre_slack) centre_match = false;
          }
          if (centre_match) ++centre_ok;

          const double hx = half[0];
          const double hy = half[1];
          const double hz = half[2];
          std::array<double, 3> expected{volume * (hy * hy + hz * hz) / 2.0, volume * (hx * hx + hz * hz) / 2.0,
                                         volume * (hx * hx + hy * hy) / 2.0};
          std::array<double, 3> got{stored.inertia_raw[0], stored.inertia_raw[1], stored.inertia_raw[2]};
          std::sort(expected.begin(), expected.end());
          std::sort(got.begin(), got.end());
          const double inertia_slack = largest_component(stored.inertia_raw) / 32768.0;
          bool inertia_match = true;
          for (std::size_t k = 0; k < 3; ++k) {
            const double error = std::fabs(got[k] - expected[k]);
            worst_inertia = std::max(worst_inertia, error / expected[k]);
            if (error > k_relative * expected[k] + inertia_slack) inertia_match = false;
          }
          if (inertia_match) ++inertia_ok;
        }
      }
    }
  }

  std::cout << "systems " << systems << ", convex boxes " << boxes << ", volume within 1e-4 " << volume_ok
            << " (worst " << worst_volume << "), centre within packed bound " << centre_ok
            << ", inertia within 1e-4 plus packed bound " << inertia_ok << " (worst relative " << worst_inertia
            << ")\n";
  RecordProperty("box_count", std::to_string(boxes));
  RecordProperty("volume_match", std::to_string(volume_ok));
  RecordProperty("centre_match", std::to_string(centre_ok));
  RecordProperty("inertia_match", std::to_string(inertia_ok));
  EXPECT_GT(boxes, 0U);
  EXPECT_EQ(volume_ok, boxes);
  EXPECT_EQ(centre_ok, boxes);
  EXPECT_EQ(inertia_ok, boxes);
}

TEST(HknpMassRealData, VanillaDynamicBoxesRelateDensityMassAndInverseInertia) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  }

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::size_t systems = 0;
  std::size_t mapped = 0;
  std::size_t identity_orientation = 0;
  std::vector<double> density_ratio;
  std::array<std::vector<double>, 3> inertia_ratio;

  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size() && systems < k_max_systems; i += k_entry_stride) {
      const auto& path = reader.entries()[i].path;
      if (!is_nif(path)) continue;
      const auto nif = fo4::nif::read_nif(reader.extract(i));
      for (const auto& blob : fo4::nif::read_collision_blobs(nif)) {
        if (!has_packfile_magic(blob.bytes)) continue;
        const auto sys = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blob.bytes));
        ++systems;
        for (const auto& body : sys.bodies) {
          if (!body.dynamic || body.shape < 0 || body.motion_index >= sys.inertias.size()) continue;
          const auto& shape = sys.shapes[static_cast<std::size_t>(body.shape)];
          fo4::nif::HknpVec3 low{};
          fo4::nif::HknpVec3 high{};
          if (shape.kind != fo4::nif::HknpShapeKind::convex || !shape.has_mass_properties ||
              !axis_aligned_box(shape, low, high)) {
            continue;
          }
          const auto& inertia = sys.inertias[body.motion_index];
          if (!(inertia.inverse_mass > 0.0f)) continue;
          ++mapped;
          const double mass = 1.0 / static_cast<double>(inertia.inverse_mass);
          const double density = static_cast<double>(inertia.density);
          density_ratio.push_back(density * shape.mass_properties.volume / mass);
          std::array<double, 3> stored{shape.mass_properties.inertia_raw[0], shape.mass_properties.inertia_raw[1],
                                       shape.mass_properties.inertia_raw[2]};
          std::array<double, 3> inverse{inertia.inverse_inertia[0], inertia.inverse_inertia[1],
                                        inertia.inverse_inertia[2]};
          std::sort(stored.begin(), stored.end(), std::greater<double>());
          std::sort(inverse.begin(), inverse.end());
          for (std::size_t k = 0; k < 3; ++k) inertia_ratio[k].push_back(inverse[k] * stored[k] * density);
          const auto& q = inertia.orientation;
          if (std::fabs(std::fabs(q[3]) - 1.0) < 1.0e-3) ++identity_orientation;
        }
      }
    }
  }

  const auto span_of = [](std::vector<double> values) {
    std::sort(values.begin(), values.end());
    return values.empty() ? std::array<double, 2>{0.0, 0.0} : std::array<double, 2>{values.front(), values.back()};
  };
  const auto density = span_of(density_ratio);
  std::cout << "systems " << systems << ", mapped dynamic box bodies " << mapped << ", identity orientation "
            << identity_orientation << '\n';
  std::cout << "density * volume / mass " << density[0] << " .. " << density[1] << '\n';
  for (std::size_t k = 0; k < 3; ++k) {
    const auto range = span_of(inertia_ratio[k]);
    std::cout << "inverse_inertia * stored_inertia * density [" << k << "] " << range[0] << " .. " << range[1] << '\n';
  }
  RecordProperty("dynamic_box_count", std::to_string(mapped));
  EXPECT_GT(mapped, 0U);
  EXPECT_NEAR(density[0], 1.0, 1.0e-3);
  EXPECT_NEAR(density[1], 1.0, 1.0e-3);
  for (std::size_t k = 0; k < 3; ++k) {
    const auto range = span_of(inertia_ratio[k]);
    EXPECT_NEAR(range[0], range[1], 1.0e-3 * range[1]);
    EXPECT_NEAR(range[0], 1.0, 1.0e-3);
  }
}

}  // namespace test_hknp_mass_real_suite

namespace test_hknp_mesh_decode_real_suite {

using fo4::test::assets_common::has_packfile_magic;
using fo4::test::assets_common::is_nif;
using fo4::test::assets_common::lower;

namespace {

constexpr std::size_t k_entry_stride = 37;
constexpr float k_domain_tolerance = 1.0e-6f;

std::uint8_t u8_of(const fo4::nif::HknpPackObject& object, std::size_t offset) {
  return std::to_integer<std::uint8_t>(object.bytes.at(offset));
}

std::uint32_t u32_of(const fo4::nif::HknpPackObject& object, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(object.bytes.at(offset + i))) << (8 * i);
  }
  return value;
}

float f32_of(const fo4::nif::HknpPackObject& object, std::size_t offset) {
  const std::uint32_t bits = u32_of(object, offset);
  float value = 0.0f;
  std::memcpy(&value, &bits, sizeof value);
  return value;
}

fo4::nif::HknpVec3 vec3_of(const fo4::nif::HknpPackObject& object, std::size_t offset) {
  return {f32_of(object, offset), f32_of(object, offset + 4), f32_of(object, offset + 8)};
}

std::optional<std::size_t> local_of(const fo4::nif::HknpPackObject& object, std::uint32_t source) {
  for (const auto& fixup : object.local) {
    if (fixup.source == source) return fixup.target;
  }
  return std::nullopt;
}

std::optional<std::size_t> global_of(const fo4::nif::HknpPackObject& object, std::uint32_t source) {
  for (const auto& fixup : object.global) {
    if (fixup.source == source) return fixup.object;
  }
  return std::nullopt;
}

bool outside_domain(float value, float lo, float hi) {
  const float slack = k_domain_tolerance * std::max(hi - lo, 1.0e-6f);
  return value < lo - slack || value > hi + slack;
}

}

TEST(HknpMeshDecodeRealData, VanillaCompressedMeshesDecodeWithinDomainAndCounts) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  }

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::size_t systems = 0;
  std::size_t meshes = 0;
  std::size_t unresolved = 0;
  std::size_t triangles = 0;
  std::size_t quads = 0;
  std::size_t vertices = 0;
  std::size_t sections = 0;
  std::size_t failures = 0;
  std::size_t out_of_domain = 0;
  std::size_t bad_index = 0;
  std::size_t count_mismatch = 0;
  std::size_t run_mismatch = 0;
  std::set<std::uint32_t> material_crcs;
  std::string first_failure;
  std::string first_out_of_domain;
  std::string first_bad_index;
  std::string first_count_mismatch;

  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); i += k_entry_stride) {
      const auto& path = reader.entries()[i].path;
      if (!is_nif(path)) continue;
      try {
        const auto nif = fo4::nif::read_nif(reader.extract(i));
        for (const auto& blob : fo4::nif::read_collision_blobs(nif)) {
          if (!has_packfile_magic(blob.bytes)) continue;
          ++systems;
          const auto sys = fo4::nif::decode_hknp_system(fo4::nif::read_hknp_packfile(blob.bytes));
          const auto& pack = sys.packfile;
          for (const auto& entry : sys.unsupported) {
            if (entry.class_name == "hknpCompressedMeshShape") ++unresolved;
          }
          for (const auto& shape : sys.shapes) {
            if (shape.kind != fo4::nif::HknpShapeKind::compressed_mesh) continue;
            ++meshes;
            const std::string where = path + " block " + std::to_string(blob.block);
            const auto& object = pack.objects[shape.object];
            const auto data_index = global_of(object, 0x60);
            const auto& data = pack.objects[data_index.value()];
            const auto lo = vec3_of(data, 0x20);
            const auto hi = vec3_of(data, 0x30);
            for (const auto& v : shape.mesh_vertices) {
              for (std::size_t k = 0; k < 3; ++k) {
                if (outside_domain(v[k], lo[k], hi[k])) {
                  ++out_of_domain;
                  if (first_out_of_domain.empty()) first_out_of_domain = where;
                  break;
                }
              }
            }
            vertices += shape.mesh_vertices.size();
            for (const auto& tri : shape.mesh_triangles) {
              ++triangles;
              if (tri.quad) ++quads;
              const std::size_t used = tri.quad ? 4 : 3;
              for (std::size_t k = 0; k < used; ++k) {
                if (tri.indices[k] >= shape.mesh_vertices.size()) {
                  ++bad_index;
                  if (first_bad_index.empty()) first_bad_index = where;
                }
              }
              material_crcs.insert(tri.material_crc);
            }

            const std::size_t section_base = local_of(data, 0x50).value_or(0);
            const std::uint32_t section_count = u32_of(data, 0x58);
            const std::size_t run_base = local_of(data, 0xA0).value_or(0);
            const std::uint32_t prim_count = u32_of(data, 0x68);
            std::uint64_t section_prims = 0;
            for (std::uint32_t s = 0; s < section_count; ++s) {
              const std::size_t at = section_base + 0x60 * std::size_t{s};
              const std::uint32_t num_prim = u32_of(data, at + 0x50) & 0xFFU;
              const std::uint32_t runs_word = u32_of(data, at + 0x54);
              std::uint32_t run_total = 0;
              for (std::uint32_t k = 0; k < (runs_word & 0xFFU); ++k) {
                const std::size_t run_at = run_base + 4 * std::size_t{(runs_word >> 8) + k};
                run_total += u8_of(data, run_at + 3);
              }
              ++sections;
              section_prims += num_prim;
              if (run_total != num_prim) {
                ++run_mismatch;
                if (first_count_mismatch.empty()) first_count_mismatch = where + " section " + std::to_string(s);
              }
            }
            if (section_prims != prim_count || shape.mesh_triangles.size() != prim_count ||
                shape.mesh_section_counts.size() != section_count) {
              ++count_mismatch;
              if (first_count_mismatch.empty()) first_count_mismatch = where;
            }
          }
        }
      } catch (const fo4::parse_error& error) {
        ++failures;
        if (first_failure.empty()) first_failure = path + ": " + error.parse_message();
      }
    }
  }

  std::cout << "decoded systems " << systems << ", compressed meshes " << meshes << " (unresolved shared "
            << unresolved << "), sections " << sections << ", triangles " << triangles << " (quads " << quads
            << "), vertices " << vertices << ", distinct material CRCs " << material_crcs.size() << '\n';
  std::cout << "failures " << failures << ", out of domain " << out_of_domain << ", bad index " << bad_index
            << ", count mismatch " << count_mismatch << ", run mismatch " << run_mismatch << '\n';
  RecordProperty("hknp_mesh_system_count", std::to_string(systems));
  RecordProperty("hknp_compressed_mesh_count", std::to_string(meshes));
  RecordProperty("hknp_compressed_mesh_unresolved_count", std::to_string(unresolved));
  RecordProperty("hknp_mesh_triangle_count", std::to_string(triangles));
  RecordProperty("hknp_mesh_quad_count", std::to_string(quads));
  RecordProperty("hknp_mesh_vertex_count", std::to_string(vertices));
  RecordProperty("hknp_mesh_material_crc_count", std::to_string(material_crcs.size()));

  EXPECT_GT(meshes, 0U);
  EXPECT_EQ(failures, 0U) << first_failure;
  EXPECT_EQ(out_of_domain, 0U) << first_out_of_domain;
  EXPECT_EQ(bad_index, 0U) << first_bad_index;
  EXPECT_EQ(count_mismatch, 0U) << first_count_mismatch;
  EXPECT_EQ(run_mismatch, 0U) << first_count_mismatch;
}

TEST(HknpMeshDecodeRealData, VanillaBodySlotIsItsOwnBodyIndex) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  }

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::size_t bodies = 0;
  std::size_t slot_mismatch = 0;
  std::size_t failures = 0;
  std::string first_mismatch;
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
          for (std::size_t b = 0; b < sys.bodies.size(); ++b) {
            ++bodies;
            if (sys.bodies[b].material_slot != b) {
              ++slot_mismatch;
              if (first_mismatch.empty()) first_mismatch = path + " body " + std::to_string(b);
            }
          }
        }
      } catch (const fo4::parse_error& error) {
        ++failures;
        if (first_failure.empty()) first_failure = path + ": " + error.parse_message();
      }
    }
  }

  std::cout << "bodies " << bodies << ", material slot not equal to body index " << slot_mismatch << ", failures "
            << failures << '\n';
  RecordProperty("hknp_body_count", std::to_string(bodies));
  RecordProperty("hknp_body_slot_mismatch_count", std::to_string(slot_mismatch));
  EXPECT_GT(bodies, 0U);
  EXPECT_EQ(failures, 0U) << first_failure;
  EXPECT_EQ(slot_mismatch, 0U) << first_mismatch;
}

}  // namespace test_hknp_mesh_decode_real_suite

namespace test_hknp_ragdoll_encode_real_suite {

namespace {

std::vector<std::size_t> packfile_starts(const std::vector<std::byte>& bytes) {
  static constexpr std::array<std::byte, 4> k_magic = {std::byte{0x57}, std::byte{0xE0}, std::byte{0xE0},
                                                       std::byte{0x57}};
  std::vector<std::size_t> starts;
  if (bytes.size() < 8) return starts;
  auto hit = std::search(bytes.begin() + 4, bytes.end(), k_magic.begin(), k_magic.end());
  while (hit != bytes.end()) {
    starts.push_back(static_cast<std::size_t>(hit - bytes.begin()));
    hit = std::search(hit + 4, bytes.end(), k_magic.begin(), k_magic.end());
  }
  return starts;
}

std::uint32_t u32_at(const std::vector<std::byte>& bytes, std::size_t at) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[at + i])) << (8 * i);
  }
  return value;
}

bool mentions_ragdoll(const std::vector<std::byte>& bytes) {
  const std::string_view text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
  return text.find("hknpRagdollData") != std::string_view::npos;
}

}

TEST(HknpRagdollRealData, EveryVanillaRagdollRebuildsByteForByte) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  }

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::size_t ragdolls = 0;
  std::size_t rebuilt = 0;
  std::size_t plain_mismatches = 0;
  std::size_t mismatches = 0;
  std::size_t failures = 0;
  std::string first_plain;
  std::string first_mismatch;
  std::string first_failure;
  std::map<std::pair<std::size_t, std::size_t>, std::size_t> kits;

  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); ++i) {
      const auto& path = reader.entries()[i].path;
      if (path.size() < 4 || path.compare(path.size() - 4, 4, ".nif") != 0) continue;
      const auto bytes = reader.extract(i);
      if (!mentions_ragdoll(bytes)) continue;
      for (const std::size_t m : packfile_starts(bytes)) {
        const std::size_t length = u32_at(bytes, m - 4);
        if (length < 0x50 || length > bytes.size() - m) continue;
        const std::span<const std::byte> packfile(bytes.data() + m, length);
        const std::vector<std::byte> stored(packfile.begin(), packfile.end());
        try {
          auto pack = fo4::nif::read_hknp_packfile(packfile);
          if (pack.objects.empty() || pack.objects.front().class_name != "hknpRagdollData") continue;
          ++ragdolls;
          if (fo4::nif::write_hknp_packfile(pack) != stored) {
            ++plain_mismatches;
            if (first_plain.empty()) first_plain = path + " at " + std::to_string(m);
          }
          const auto sys = fo4::nif::decode_hknp_system(std::move(pack));
          ++kits[{sys.bodies.size(), sys.bones.size()}];
          if (fo4::nif::write_hknp_packfile(fo4::nif::encode_hknp_ragdoll(sys)) == stored) {
            ++rebuilt;
          } else {
            ++mismatches;
            if (first_mismatch.empty()) first_mismatch = path + " at " + std::to_string(m);
          }
        } catch (const fo4::parse_error& error) {
          ++failures;
          if (first_failure.empty()) first_failure = path + ": " + error.parse_message();
        } catch (const std::invalid_argument& error) {
          ++failures;
          if (first_failure.empty()) first_failure = path + ": " + error.what();
        }
      }
    }
  }

  std::cout << "ragdoll packfiles " << ragdolls << ", rebuilt byte for byte " << rebuilt << ", plain packfile mismatches "
            << plain_mismatches << ", mismatches " << mismatches << ", failures " << failures << '\n';
  for (const auto& [kit, count] : kits) {
    std::cout << "bodies " << kit.first << " bones " << kit.second << ": " << count << '\n';
  }
  if (!first_plain.empty()) std::cout << "first plain mismatch: " << first_plain << '\n';
  if (!first_mismatch.empty()) std::cout << "first rebuild mismatch: " << first_mismatch << '\n';
  if (!first_failure.empty()) std::cout << "first failure: " << first_failure << '\n';
  RecordProperty("ragdoll_count", std::to_string(ragdolls));
  RecordProperty("ragdoll_rebuilt_count", std::to_string(rebuilt));

  EXPECT_EQ(failures, 0U) << first_failure;
  EXPECT_EQ(plain_mismatches, 0U) << first_plain;
  EXPECT_EQ(mismatches, 0U) << first_mismatch;
  EXPECT_GT(ragdolls, 0U);
  EXPECT_EQ(rebuilt, ragdolls);
  const auto kit_count = [&kits](std::size_t bodies, std::size_t bones) { return kits[{bodies, bones}]; };
  EXPECT_GE(kit_count(48, 11), 1U);
  EXPECT_GE(kit_count(24, 9), 1U);
  EXPECT_GE(kit_count(5, 4), 1U);
}

}  // namespace test_hknp_ragdoll_encode_real_suite
