#include "assets_test_common.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/nif/shape/shape_mesh.hpp"
#include "nif_fixture.hpp"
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
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace test_nif_shape_ops_real_suite {

namespace {

using fo4::nif::Shape;
using fo4::nif::ShapeOp;
using fo4::nif::ShapeOpReport;
using fo4::nif::ShapeOpRequest;
using fo4::nif::apply_shape_op;
using fo4::nif::read_nif;
using fo4::nif::read_shapes;

std::vector<std::byte> run(const std::vector<std::byte>& bytes, ShapeOp op, std::vector<std::uint32_t> blocks,
                           float crease, ShapeOpReport* report) {
  ShapeOpRequest request;
  request.op = op;
  request.blocks = std::move(blocks);
  request.crease_degrees = crease;
  return apply_shape_op(read_nif(bytes), request, report);
}

bool is_changed(const ShapeOpReport& report, std::uint32_t block) {
  return std::find(report.changed.begin(), report.changed.end(), block) != report.changed.end();
}

using fo4::test::assets_common::is_nif;

struct Agreement {
  double sum{0.0};
  std::size_t count{0};
};

double cosine_at(const std::vector<float>& a, std::size_t i, const std::vector<float>& b, std::size_t j) {
  double dot = 0.0;
  double a_length = 0.0;
  double b_length = 0.0;
  for (std::size_t k = 0; k < 3; ++k) {
    dot += static_cast<double>(a[3 * i + k]) * b[3 * j + k];
    a_length += static_cast<double>(a[3 * i + k]) * a[3 * i + k];
    b_length += static_cast<double>(b[3 * j + k]) * b[3 * j + k];
  }
  if (a_length <= 0.0 || b_length <= 0.0) return std::nan("");
  return dot / std::sqrt(a_length * b_length);
}

std::vector<bool> agreeing_vertices(const Shape& shape) {
  std::map<std::array<float, 3>, std::vector<std::size_t>> by_position;
  const auto count = shape.verts.size() / 3;
  for (std::size_t v = 0; v < count; ++v) {
    by_position[{shape.verts[3 * v], shape.verts[3 * v + 1], shape.verts[3 * v + 2]}].push_back(v);
  }
  std::vector<bool> keep(count, false);
  for (const auto& group : by_position) {
    const auto& vertices = group.second;
    const bool agree = std::all_of(vertices.begin(), vertices.end(), [&](std::size_t w) {
      return cosine_at(shape.normals, w, shape.normals, vertices.front()) >= 0.99;
    });
    for (const auto v : vertices) keep[v] = agree;
  }
  return keep;
}

void measure_normals(const std::vector<float>& fresh, const std::vector<float>& authored,
                     const std::vector<bool>& keep, Agreement& total) {
  for (std::size_t v = 0; v < keep.size(); ++v) {
    if (!keep[v]) continue;
    const auto cosine = cosine_at(fresh, v, authored, v);
    if (std::isnan(cosine)) continue;
    total.sum += cosine;
    ++total.count;
  }
}

void measure_slot(const std::vector<float>& fresh, const std::vector<float>& authored, Agreement& total) {
  const auto count = std::min(fresh.size(), authored.size()) / 3;
  for (std::size_t v = 0; v < count; ++v) {
    const auto cosine = cosine_at(fresh, v, authored, v);
    if (std::isnan(cosine)) continue;
    total.sum += cosine;
    ++total.count;
  }
}

}

TEST(ShapeOpsCorpus, SmoothNormalsAndTangentsTrackTheAuthoredFrame) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  }

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  Agreement normals;
  Agreement tangents;
  Agreement bitangents;
  std::size_t nifs = 0;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); ++i) {
      if (!is_nif(reader.entries()[i].path)) continue;
      const auto bytes = reader.extract(i);
      const auto authored = read_shapes(read_nif(bytes));
      std::vector<std::uint32_t> blocks;
      for (const auto& shape : authored) {
        if (!shape.normals.empty() && !shape.tris.empty()) blocks.push_back(shape.block);
      }
      if (blocks.empty()) continue;
      ++nifs;
      ShapeOpReport smooth_report;
      const auto smooth = run(bytes, ShapeOp::recalc_normals, blocks, 180.0f, &smooth_report);
      ShapeOpReport tangent_report;
      const auto framed = run(bytes, ShapeOp::recalc_tangents, blocks, 180.0f, &tangent_report);
      const auto smooth_shapes = read_shapes(read_nif(smooth));
      const auto framed_shapes = read_shapes(read_nif(framed));
      for (std::size_t k = 0; k < authored.size(); ++k) {
        if (is_changed(smooth_report, authored[k].block)) {
          measure_normals(smooth_shapes[k].normals, authored[k].normals, agreeing_vertices(authored[k]), normals);
        }
        if (is_changed(tangent_report, authored[k].block)) {
          measure_slot(framed_shapes[k].tangents, authored[k].tangents, tangents);
          measure_slot(framed_shapes[k].bitangents, authored[k].bitangents, bitangents);
        }
      }
    }
  }
  const auto normal_mean = normals.count == 0 ? 0.0 : normals.sum / static_cast<double>(normals.count);
  const auto tangent_mean = tangents.count == 0 ? 0.0 : tangents.sum / static_cast<double>(tangents.count);
  const auto bitangent_mean = bitangents.count == 0 ? 0.0 : bitangents.sum / static_cast<double>(bitangents.count);
  std::cout << "shape ops corpus: nifs " << nifs << ", smoothed vertices " << normals.count
            << ", mean dot with authored normals " << normal_mean << ", tangent vertices " << tangents.count
            << ", mean dot with authored tangents " << tangent_mean << ", bitangent vertices " << bitangents.count
            << ", mean dot with authored bitangents " << bitangent_mean << '\n';
  EXPECT_GT(normals.count, 0U);
  EXPECT_GT(normal_mean, 0.9);
  EXPECT_GT(tangents.count, 0U);
  EXPECT_GT(tangent_mean, 0.8);
  EXPECT_GT(bitangents.count, 0U);
  EXPECT_GT(bitangent_mean, 0.8);
}

TEST(NifShapeOpsRealData, SeparateThenJoinKeepsEveryTriangleOnAVanillaShape) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) {
    GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  }
  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::size_t tried = 0;
  std::string first_failure;
  bool done = false;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size() && !done; ++i) {
      if (!is_nif(reader.entries()[i].path)) continue;
      const auto bytes = reader.extract(i);
      std::optional<fo4::nif::NifFile> nif;
      try {
        nif = read_nif(bytes);
      } catch (const std::exception&) {
        continue;
      }
      for (const auto& shape : read_shapes(*nif)) {
        if (shape.tris.size() < 12) continue;
        std::vector<std::uint32_t> first;
        std::vector<std::uint32_t> second;
        for (std::uint32_t t = 0; t < shape.tris.size() / 3; ++t) {
          (t % 2 == 0 ? first : second).push_back(t);
        }
        if (second.empty()) continue;
        ++tried;
        try {
          fo4::nif::SeparateRequest request;
          request.block = shape.block;
          request.groups = {first, second};
          fo4::nif::SeparateReport separate_report;
          const auto split = fo4::nif::separate_shape(*nif, request, &separate_report);
          fo4::nif::JoinRequest join;
          join.blocks = separate_report.blocks;
          fo4::nif::JoinReport join_report;
          const auto joined = fo4::nif::join_shapes(read_nif(split), join, &join_report);
          const auto check = read_nif(joined);
          const auto after = read_shape(check, join_report.target);
          EXPECT_EQ(after.tris.size(), shape.tris.size());
          EXPECT_EQ(join_report.triangles_after, shape.tris.size() / 3);
          ASSERT_EQ(after.bones.size(), shape.bones.size());
          for (std::size_t b = 0; b < shape.bones.size(); ++b) EXPECT_EQ(after.bones[b].name, shape.bones[b].name);
          std::cout << "separate then join: " << reader.entries()[i].path << " triangles "
                    << shape.tris.size() / 3 << ", bones " << shape.bones.size() << '\n';
          done = true;
          break;
        } catch (const std::exception& error) {
          if (first_failure.empty()) {
            first_failure = std::string(reader.entries()[i].path) + ": " + error.what();
          }
        }
      }
    }
    if (done) break;
  }
  EXPECT_TRUE(done) << "no vanilla shape survived separate then join; first failure: " << first_failure;
  EXPECT_GT(tried, 0U);
}

}  // namespace test_nif_shape_ops_real_suite

namespace test_nif_sidecar_generate_real_suite {

namespace {

constexpr std::size_t k_pinned_outfits_matched = 214;

std::string lower(std::string text) {
  for (auto& ch : text) ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  return text;
}

std::string directory_of(const std::string& path) {
  const auto cut = path.find_last_of("\\/");
  return cut == std::string::npos ? std::string{} : path.substr(0, cut + 1);
}

std::string leaf_of(const std::string& path) {
  const auto cut = path.find_last_of("\\/");
  return cut == std::string::npos ? path : path.substr(cut + 1);
}

std::map<std::string, std::vector<std::uint32_t>> deltas_by_bone(const fo4::nif::SsfShape& shape) {
  std::map<std::string, std::vector<std::uint32_t>> out;
  for (const auto& delta : shape.deltas) {
    auto ids = delta.segment_ids;
    std::sort(ids.begin(), ids.end());
    out[delta.bone_name] = std::move(ids);
  }
  return out;
}

bool same_assignments(const fo4::nif::SsfShape& generated, const fo4::nif::SsfShape& shipped) {
  return generated.base_bone == shipped.base_bone && deltas_by_bone(generated) == deltas_by_bone(shipped);
}

struct OutfitState {
  bool seen{false};
  bool refused{false};
  bool incomplete{false};
  bool all_matched{true};
};

struct ShippedShape {
  std::size_t outfit;
  std::string name;
  fo4::nif::SegmentTable table;
  fo4::nif::SsfShape shipped;
  std::vector<std::string> strings;
};

}

TEST(NifSidecarGenerateReal, RegeneratesShippedOutfitSidecarsFromTheirSegmentTables) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  std::vector<ShippedShape> shapes;
  std::set<std::string> bone_pool;
  std::size_t outfit = 0;
  std::size_t shapes_skipped = 0;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); ++i) {
      const auto& path = reader.entries()[i].path;
      if (lower(std::filesystem::path(path).extension().string()) != ".nif") continue;
      try {
        const auto bytes_of_nif = reader.extract(i);
        const auto nif = fo4::nif::read_nif(bytes_of_nif);
        if (lower(path).find("skeleton") != std::string::npos) {
          bone_pool.insert(nif.strings().begin(), nif.strings().end());
        }
        ++outfit;
        for (std::uint32_t block = 0; block < nif.blocks().size(); ++block) {
          if (nif.blocks()[block].type != "BSSubIndexTriShape") continue;
          auto table = fo4::nif::read_segments(nif, block);
          if (table.ssf_file.empty()) continue;
          const auto location = assets.locate_in_archives(directory_of(path) + leaf_of(table.ssf_file));
          if (!location) {
            ++shapes_skipped;
            continue;
          }
          const auto bytes = assets.read(*location);
          const std::string text(reinterpret_cast<const char*>(bytes.data()), bytes.size());
          auto name = fo4::nif::read_shape(nif, block).name;
          auto shipped = fo4::nif::read_ssf(text);
          const auto entry = std::find_if(shipped.begin(), shipped.end(),
                                          [&](const fo4::nif::SsfShape& shape) { return shape.name == name; });
          if (entry == shipped.end()) {
            ++shapes_skipped;
            continue;
          }
          shapes.push_back({outfit, std::move(name), std::move(table), *entry, nif.strings()});
        }
      } catch (const fo4::parse_error& error) {
        ADD_FAILURE() << path << ": " << error.what();
      }
    }
  }

  std::map<std::size_t, OutfitState> outfits;
  std::size_t shapes_compared = 0;
  std::size_t shapes_refused = 0;
  std::size_t shapes_listing_segments = 0;
  for (const auto& shape : shapes) {
    auto& state = outfits[shape.outfit];
    auto strings = shape.strings;
    strings.insert(strings.end(), bone_pool.begin(), bone_pool.end());
    fo4::nif::SsfDiagnostics diagnostics;
    bool matched = false;
    try {
      matched = same_assignments(fo4::nif::ssf_shape_from_segments(shape.table, shape.name, strings, &diagnostics), shape.shipped);
    } catch (const fo4::parse_error&) {
      ++shapes_refused;
      state.refused = true;
      continue;
    }
    state.seen = true;
    state.incomplete = state.incomplete || !diagnostics.unresolved_ids.empty() || !diagnostics.ambiguous_ids.empty();
    state.all_matched = state.all_matched && matched;
    ++shapes_compared;
    shapes_listing_segments += fo4::nif::ssf_lists_segments(shape.shipped, shape.table) ? 1 : 0;
  }
  std::size_t outfits_examined = 0;
  std::size_t outfits_matched = 0;
  std::size_t outfits_mismatched = 0;
  std::size_t outfits_refused = 0;
  std::size_t outfits_incomplete = 0;
  for (const auto& [id, state] : outfits) {
    if (state.refused) {
      ++outfits_refused;
    } else if (state.seen) {
      ++outfits_examined;
      if (state.all_matched) {
        ++outfits_matched;
      } else {
        ++outfits_mismatched;
      }
      outfits_incomplete += state.incomplete ? 1 : 0;
    }
  }
  std::cout << "outfits examined " << outfits_examined << ": partial-output matches " << outfits_matched
            << ", mismatched " << outfits_mismatched << ", refused by the generator " << outfits_refused
            << ", with unresolved or ambiguous bone IDs " << outfits_incomplete
            << "; shapes compared " << shapes_compared << ", refused " << shapes_refused
            << ", skipped (no sidecar or entry) " << shapes_skipped
            << "; bone-name pool " << bone_pool.size()
            << "; shipped sidecars list the same segments for " << shapes_listing_segments << " of " << shapes_compared << '\n';
  EXPECT_GT(outfits_examined, 0U);
  EXPECT_EQ(outfits_examined + outfits_refused, 724U);
  EXPECT_EQ(outfits_matched, k_pinned_outfits_matched);
  EXPECT_EQ(outfits_refused, 0U);
}

}  // namespace test_nif_sidecar_generate_real_suite

namespace test_nif_uv_real_suite {

namespace {

bool has_extension(const std::string& path, std::string_view extension) {
  return std::filesystem::path(path).extension() == extension;
}

std::uint32_t read_u32(std::span<const std::byte> bytes, std::size_t at) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    value |= static_cast<std::uint32_t>(std::to_integer<std::uint8_t>(bytes[at + i])) << (8 * i);
  }
  return value;
}

std::uint64_t read_u64(std::span<const std::byte> bytes, std::size_t at) {
  std::uint64_t value = 0;
  for (std::size_t i = 0; i < 8; ++i) {
    value |= static_cast<std::uint64_t>(std::to_integer<std::uint8_t>(bytes[at + i])) << (8 * i);
  }
  return value;
}

struct Descriptor {
  std::size_t at{0};
  std::uint32_t flags{0};
  std::size_t stride{0};
  std::size_t vertex_count{0};
  std::size_t data_size{0};
};

Descriptor descriptor_of(const fo4::nif::NifFile& nif, const fo4::nif::BlockInfo& block) {
  const auto bytes = std::span<const std::byte>(nif.bytes());
  Descriptor out;
  const auto extra = static_cast<std::size_t>(read_u32(bytes, block.offset + 4));
  out.at = block.offset + 100 + 4 * extra;
  const auto descriptor = read_u64(bytes, out.at);
  out.stride = static_cast<std::size_t>(descriptor & 0xFU) * 4;
  out.flags = static_cast<std::uint32_t>(descriptor >> 44U);
  const auto vertex_count = static_cast<std::size_t>(read_u32(bytes, out.at + 12) & 0xFFFFU);
  out.vertex_count = vertex_count;
  out.data_size = static_cast<std::size_t>(read_u32(bytes, out.at + 14));
  return out;
}

bool corpus_open(const char*& reason) {
  if (::fo4::test::fo4_data_dir_cstr() == nullptr) {
    reason = "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
    return false;
  }
  reason = nullptr;
  return true;
}

std::vector<float> negated(const std::vector<float>& values) {
  std::vector<float> out(values.size());
  std::transform(values.begin(), values.end(), out.begin(), [](float value) { return -value; });
  return out;
}

std::vector<float> swapped(const std::vector<float>& values) {
  std::vector<float> out(values);
  for (std::size_t i = 0; i + 1 < out.size(); i += 2) std::swap(out[i], out[i + 1]);
  return out;
}

}  // namespace

TEST(NifCorpus, Uv2WritesRoundTripWithUv0ByteIdentical) {
  const char* reason = nullptr;
  if (!corpus_open(reason)) GTEST_SKIP() << reason;
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  const auto assets = fo4::archive::AssetResolver::open({}, archives);

  std::size_t uv2_shapes = 0;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); ++i) {
      const auto& path = reader.entries()[i].path;
      if (!has_extension(path, ".nif")) continue;
      const auto file = reader.extract(i);
      fo4::nif::NifFile nif;
      try {
        nif = fo4::nif::read_nif(file);
      } catch (const fo4::parse_error&) {
        continue;
      }
      for (const auto& shape : fo4::nif::read_shapes(nif)) {
        if (shape.uvs2.empty()) continue;
        ++uv2_shapes;
        const std::vector<fo4::nif::Edit> edits{
            fo4::nif::Edit{shape.block, "uvs2", negated(shape.uvs2)}};
        std::vector<std::byte> out;
        try {
          out = fo4::nif::apply_edits(nif, edits);
        } catch (const fo4::parse_error& error) {
          ADD_FAILURE() << path << ": UV2 write failed: " << error.what();
          continue;
        }
        const auto after = fo4::nif::read_shapes(fo4::nif::read_nif(out));
        const auto match = std::find_if(after.begin(), after.end(),
                                        [&shape](const fo4::nif::Shape& item) { return item.block == shape.block; });
        ASSERT_NE(match, after.end()) << path;
        EXPECT_EQ(match->uvs, shape.uvs) << path << ": a UV2 write changed UV0";
        const auto expected = negated(shape.uvs2);
        ASSERT_EQ(match->uvs2.size(), expected.size()) << path;
        for (std::size_t v = 0; v < expected.size(); ++v) {
          EXPECT_EQ(match->uvs2[v], expected[v]) << path << ": UV2 value " << v;
        }
        const std::vector<fo4::nif::Edit> noop{fo4::nif::Edit{shape.block, "uvs2", shape.uvs2}};
        EXPECT_EQ(fo4::nif::apply_edits(nif, noop), file) << path << ": re-writing the read UV2 bytes is not byte identical";
      }
    }
  }
  if (uv2_shapes == 0) GTEST_SKIP() << "the sample corpus contains no UV2 shapes";
}

TEST(NifCorpus, SkinnedPartitionShapesKeepSkinDataWhenUvsAreWritten) {
  const char* reason = nullptr;
  if (!corpus_open(reason)) GTEST_SKIP() << reason;
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  const auto assets = fo4::archive::AssetResolver::open({}, archives);

  std::size_t skinned = 0;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); ++i) {
      const auto& path = reader.entries()[i].path;
      if (!has_extension(path, ".nif")) continue;
      const auto file = reader.extract(i);
      fo4::nif::NifFile nif;
      try {
        nif = fo4::nif::read_nif(file);
      } catch (const fo4::parse_error&) {
        continue;
      }
      for (const auto& shape : fo4::nif::read_shapes(nif)) {
        if (shape.weights.empty() || shape.uvs.empty()) continue;
        ++skinned;
        const auto block_info = nif.blocks()[shape.block];
        const std::vector<fo4::nif::Edit> edits{
            fo4::nif::Edit{shape.block, "uvs", swapped(shape.uvs)}};
        std::vector<std::byte> out;
        try {
          out = fo4::nif::apply_edits(nif, edits);
        } catch (const fo4::parse_error& error) {
          ADD_FAILURE() << path << ": UV write on a skinned shape failed: " << error.what();
          continue;
        }
        const auto out_nif = fo4::nif::read_nif(out);
        const auto after = fo4::nif::read_shapes(out_nif);
        const auto match = std::find_if(after.begin(), after.end(),
                                        [&shape](const fo4::nif::Shape& item) { return item.block == shape.block; });
        ASSERT_NE(match, after.end()) << path;
        EXPECT_EQ(match->weights, shape.weights) << path << ": UV write changed the weights";
        EXPECT_EQ(match->bone_indices, shape.bone_indices) << path << ": UV write changed the bone indices";
        EXPECT_EQ(match->bones.size(), shape.bones.size()) << path << ": UV write changed the bone list";
        EXPECT_EQ(match->skin_ref, shape.skin_ref) << path << ": UV write changed the skin reference";
        EXPECT_EQ(match->tris, shape.tris) << path;
        EXPECT_EQ(match->verts, shape.verts) << path;
        EXPECT_EQ(out_nif.blocks()[shape.block].size, block_info.size)
            << path << ": UV write changed the block size, so partition data moved";
        ASSERT_EQ(match->uvs.size(), shape.uvs.size()) << path;
        for (std::size_t v = 0; v + 1 < shape.uvs.size(); v += 2) {
          EXPECT_EQ(match->uvs[v], shape.uvs[v + 1]) << path;
          EXPECT_EQ(match->uvs[v + 1], shape.uvs[v]) << path;
        }
      }
    }
  }
  if (skinned == 0) GTEST_SKIP() << "the sample corpus contains no skinned shapes";
}

TEST(NifCorpus, FullPrecisionShapesWriteUv0AndUv2AtTheSixteenByteOffsets) {
  const char* reason = nullptr;
  if (!corpus_open(reason)) GTEST_SKIP() << reason;
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  const auto assets = fo4::archive::AssetResolver::open({}, archives);

  constexpr std::uint32_t k_has_uv = 1U << 1;
  constexpr std::uint32_t k_has_uv2 = 1U << 2;
  constexpr std::uint32_t k_full_precision = 1U << 10;
  std::size_t full = 0;
  std::size_t full_uv2 = 0;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); ++i) {
      const auto& path = reader.entries()[i].path;
      if (!has_extension(path, ".nif")) continue;
      const auto file = reader.extract(i);
      fo4::nif::NifFile nif;
      try {
        nif = fo4::nif::read_nif(file);
      } catch (const fo4::parse_error&) {
        continue;
      }
      const auto before_bytes = std::span<const std::byte>(nif.bytes());
      for (const auto& shape : fo4::nif::read_shapes(nif)) {
        const auto info = descriptor_of(nif, nif.blocks()[shape.block]);
        if ((info.flags & k_full_precision) == 0 || (info.flags & k_has_uv) == 0) continue;
        ++full;
        const bool with_uv2 = (info.flags & k_has_uv2) != 0 && !shape.uvs2.empty();
        if (with_uv2) ++full_uv2;
        const std::vector<fo4::nif::Edit> edits{
            fo4::nif::Edit{shape.block, with_uv2 ? "uvs2" : "uvs",
                           negated(with_uv2 ? shape.uvs2 : shape.uvs)}};
        std::vector<std::byte> out;
        try {
          out = fo4::nif::apply_edits(nif, edits);
        } catch (const fo4::parse_error& error) {
          ADD_FAILURE() << path << ": full-precision UV write failed: " << error.what();
          continue;
        }
        const auto out_nif = fo4::nif::read_nif(out);
        const auto after = fo4::nif::read_shapes(out_nif);
        const auto match = std::find_if(after.begin(), after.end(),
                                        [&shape](const fo4::nif::Shape& item) { return item.block == shape.block; });
        ASSERT_NE(match, after.end()) << path;
        if (with_uv2) {
          EXPECT_EQ(match->uvs, shape.uvs) << path << ": a full-precision UV2 write changed UV0";
        } else {
          EXPECT_EQ(match->uvs2, shape.uvs2) << path;
        }
        const auto expected = negated(with_uv2 ? shape.uvs2 : shape.uvs);
        const auto& got = with_uv2 ? match->uvs2 : match->uvs;
        ASSERT_EQ(got.size(), expected.size()) << path;
        for (std::size_t v = 0; v < expected.size(); ++v) EXPECT_EQ(got[v], expected[v]) << path;
        const auto after_bytes = std::span<const std::byte>(out_nif.bytes());
        ASSERT_EQ(before_bytes.size(), after_bytes.size()) << path;
        const auto data_at = info.at + 18;
        for (std::size_t v = 0; v < info.vertex_count; ++v) {
          const auto uv_at = data_at + v * info.stride + 16;
          const auto uv2_at = data_at + v * info.stride + 20;
          for (std::size_t b = 0; b < info.stride; ++b) {
            const auto at = data_at + v * info.stride + b;
            const bool may_change = with_uv2 ? (b >= 20 && b < 24) : (b >= 16 && b < 20);
            if (!may_change) {
              EXPECT_EQ(before_bytes[at], after_bytes[at])
                  << path << ": byte " << at << " of a full-precision vertex changed (uv_at " << uv_at
                  << ", uv2_at " << uv2_at << ")";
            }
          }
        }
      }
    }
  }
  if (full == 0) GTEST_SKIP() << "the sample corpus contains no full-precision shapes";
  if (full_uv2 == 0) GTEST_SKIP() << "the sample corpus contains no full-precision shapes with UV2";
}

}  // namespace test_nif_uv_real_suite

namespace test_nif_vertex_color_real_suite {

namespace {

using fo4::nif::apply_vertex_color;
using fo4::nif::VertexColorKind;
using fo4::nif::VertexColorOp;

bool has_extension(const std::string& path, std::string_view extension) {
  return std::filesystem::path(path).extension() == extension;
}

std::uint64_t colour_offset_units(std::uint64_t descriptor) {
  const auto flags = static_cast<std::uint32_t>(descriptor >> 44U);
  std::uint64_t bytes = (flags & nif_fixture::k_full) != 0 ? 16 : 8;
  for (const std::uint32_t bit :
       {nif_fixture::k_has_uv, nif_fixture::k_has_uv2, nif_fixture::k_has_normal, nif_fixture::k_has_tangent}) {
    if ((flags & bit) != 0) bytes += 4;
  }
  return bytes / 4;
}

bool corpus_open(const char*& reason) {
  if (::fo4::test::fo4_data_dir_cstr() == nullptr) {
    reason = "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
    return false;
  }
  reason = nullptr;
  return true;
}

}  // namespace

TEST(NifVertexColorRealData, FillOnVanillaColouredMeshKeepsBlockSizeAndGeometry) {
  const char* reason = nullptr;
  if (!corpus_open(reason)) GTEST_SKIP() << reason;
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  const auto assets = fo4::archive::AssetResolver::open({}, archives);

  std::size_t coloured = 0;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); ++i) {
      const auto& path = reader.entries()[i].path;
      if (!has_extension(path, ".nif")) continue;
      const auto file = reader.extract(i);
      fo4::nif::NifFile nif;
      try {
        nif = fo4::nif::read_nif(file);
      } catch (const fo4::parse_error&) {
        continue;
      }
      for (const auto& shape : fo4::nif::read_shapes(nif)) {
        const auto& type = nif.blocks()[shape.block].type;
        if (type != "BSTriShape" && type != "BSSubIndexTriShape") continue;
        if (shape.colors.size() < 4) continue;
        ++coloured;
        VertexColorOp op;
        op.kind = VertexColorKind::fill;
        op.block = shape.block;
        op.color = {shape.colors[0], shape.colors[1], shape.colors[2], shape.colors[3]};
        std::vector<std::byte> out;
        try {
          out = apply_vertex_color(nif, op);
        } catch (const fo4::parse_error& error) {
          ADD_FAILURE() << path << ": colour fill failed: " << error.what();
          continue;
        }
        const auto out_nif = fo4::nif::read_nif(out);
        const auto after = fo4::nif::read_shapes(out_nif);
        const auto match = std::find_if(after.begin(), after.end(),
                                        [&shape](const fo4::nif::Shape& item) { return item.block == shape.block; });
        ASSERT_NE(match, after.end()) << path;
        EXPECT_EQ(out_nif.blocks()[shape.block].size, nif.blocks()[shape.block].size)
            << path << ": colour fill changed the block size, so segment or partition data moved";
        EXPECT_EQ(out.size(), file.size()) << path;
        EXPECT_TRUE(nif_fixture::same_floats(match->verts, shape.verts)) << path;
        EXPECT_TRUE(nif_fixture::same_floats(match->uvs, shape.uvs)) << path;
        EXPECT_EQ(match->tris, shape.tris) << path;
        ASSERT_EQ(match->colors.size(), shape.colors.size()) << path;
        for (std::size_t v = 0; v < match->colors.size(); ++v) {
          EXPECT_EQ(match->colors[v], op.color[v % 4]) << path << ": colour value " << v;
        }
      }
    }
  }
  if (coloured == 0) GTEST_SKIP() << "the sample corpus contains no coloured shapes";
}

TEST(NifVertexColorRealData, EnableOnVanillaMeshWithoutColoursAddsWhiteAndKeepsGeometry) {
  const char* reason = nullptr;
  if (!corpus_open(reason)) GTEST_SKIP() << reason;
  const char* dir = ::fo4::test::fo4_data_dir_cstr();
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  const auto assets = fo4::archive::AssetResolver::open({}, archives);

  std::size_t plain = 0;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); ++i) {
      const auto& path = reader.entries()[i].path;
      if (!has_extension(path, ".nif")) continue;
      const auto file = reader.extract(i);
      fo4::nif::NifFile nif;
      try {
        nif = fo4::nif::read_nif(file);
      } catch (const fo4::parse_error&) {
        continue;
      }
      for (const auto& shape : fo4::nif::read_shapes(nif)) {
        const auto& type = nif.blocks()[shape.block].type;
        if (type != "BSTriShape" && type != "BSSubIndexTriShape") continue;
        if (!shape.colors.empty() || shape.verts.empty()) continue;
        ++plain;
        VertexColorOp op;
        op.kind = VertexColorKind::enable;
        op.block = shape.block;
        const auto before_descriptor = nif_fixture::descriptor_of(file, nif, shape.block);
        std::vector<std::byte> out;
        try {
          out = apply_vertex_color(nif, op);
        } catch (const fo4::parse_error& error) {
          ADD_FAILURE() << path << ": colour enable failed: " << error.what();
          continue;
        }
        const auto out_nif = fo4::nif::read_nif(out);
        const auto descriptor = nif_fixture::descriptor_of(out, out_nif, shape.block);
        EXPECT_EQ((descriptor >> 24U) & 0xFU, colour_offset_units(descriptor)) << path;
        for (std::size_t index = 1; index <= 9; ++index) {
          if (index == 6) continue;
          const auto before_nibble = (before_descriptor >> (4U * index)) & 0xFU;
          const auto moved = index >= 7 && before_nibble >= colour_offset_units(before_descriptor);
          EXPECT_EQ((descriptor >> (4U * index)) & 0xFU, moved ? before_nibble + 1 : before_nibble)
              << path << " nibble " << index;
        }
        const auto after = fo4::nif::read_shapes(out_nif);
        const auto match = std::find_if(after.begin(), after.end(),
                                        [&shape](const fo4::nif::Shape& item) { return item.block == shape.block; });
        ASSERT_NE(match, after.end()) << path;
        const auto vertex_count = shape.verts.size() / 3;
        ASSERT_EQ(match->colors.size(), 4 * vertex_count) << path;
        for (const float value : match->colors) EXPECT_EQ(value, 1.0f) << path;
        EXPECT_EQ(out_nif.blocks()[shape.block].size, nif.blocks()[shape.block].size + 4 * vertex_count) << path;
        EXPECT_TRUE(nif_fixture::same_floats(match->verts, shape.verts)) << path;
        EXPECT_TRUE(nif_fixture::same_floats(match->uvs, shape.uvs)) << path;
        EXPECT_TRUE(nif_fixture::same_floats(match->uvs2, shape.uvs2)) << path;
        EXPECT_EQ(match->tris, shape.tris) << path;
        EXPECT_TRUE(nif_fixture::same_floats(match->weights, shape.weights)) << path;
        EXPECT_EQ(match->bone_indices, shape.bone_indices) << path;
      }
    }
  }
  if (plain == 0) GTEST_SKIP() << "the sample corpus contains no shapes without vertex colours";
}

}  // namespace test_nif_vertex_color_real_suite
