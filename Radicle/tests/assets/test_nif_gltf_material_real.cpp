#include "fo4/archive/assets.hpp"
#include "fo4/core/error.hpp"
#include "fo4/material/material_file.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/nif_write.hpp"
#include "fo4/nif/structure.hpp"
#include "fo4/nif/shader.hpp"
#include "gltf_glb_reader.hpp"
#include "gltf_validate.hpp"
#include "real_data.hpp"
#include "real_data_build.hpp"
#include "real_data_plugins.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>
#include <cstdlib>
#include <exception>
#include <filesystem>
#include <iostream>
#include <limits>
#include <map>
#include <nlohmann/json.hpp>
#include <optional>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace test_nif_gltf_export_real_suite {

namespace {

constexpr std::size_t k_per_folder = 10;

std::string texture_suffix(const std::string& path) {
  for (const std::string_view suffix : {"_d.dds", "_n.dds", "_s.dds"}) {
    if (path.ends_with(suffix)) return std::string(suffix);
  }
  return "other";
}

std::vector<double> position_extreme(const std::vector<float>& verts, bool lowest) {
  std::array<float, 3> value{};
  value.fill(lowest ? std::numeric_limits<float>::infinity() : -std::numeric_limits<float>::infinity());
  for (std::size_t i = 0; i < verts.size(); ++i) {
    value[i % 3] = lowest ? std::min(value[i % 3], verts[i]) : std::max(value[i % 3], verts[i]);
  }
  return std::vector<double>(value.begin(), value.end());
}

}  // namespace

TEST(NifGltfExportReal, SampledVanillaNifsKeepAccessorCountsBoundsAndSkinIndices) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  const auto assets = fo4::archive::AssetResolver::open({}, archives);

  std::size_t nifs = 0;
  std::size_t meshes = 0;
  std::size_t skinned = 0;
  std::size_t bones = 0;
  std::size_t warnings = 0;
  std::size_t files = 0;
  std::size_t png_fallbacks = 0;
  std::string first_png_failure;
  std::map<std::size_t, std::map<std::string, std::size_t>> slot_suffixes;
  for (const std::string_view folder : {"meshes/actors", "meshes/armor", "meshes/weapons"}) {
    const auto listing = assets.list(folder, ".nif", false);
    EXPECT_FALSE(listing.empty()) << folder;
    const auto step = std::max<std::size_t>(1, listing.size() / k_per_folder);
    for (std::size_t i = 0, picked = 0; i < listing.size() && picked < k_per_folder; i += step, ++picked) {
      const auto& entry = listing[i];
      ++nifs;
      try {
        const auto bytes = assets.read(entry.location);
        const auto nif = fo4::nif::read_nif(bytes);
        const auto shapes = fo4::nif::read_shapes(nif);
        fo4::nif::GltfOptions options;
        options.textures = fo4::nif::GltfTextureMode::copy;
        options.assets = &assets;
        const auto exported = fo4::nif::export_glb(nif, options);
        const auto glb = gltf_test::parse_glb(exported.glb);
        const auto& doc = glb.json;
        const auto faults = gltf_test::validate_glb(glb);
        EXPECT_TRUE(faults.empty()) << entry.path << ": " << (faults.empty() ? std::string{} : faults.front());
        EXPECT_EQ(exported.files.size(), doc.value("images", nlohmann::json::array()).size()) << entry.path;
        warnings += exported.warnings.size();        files += exported.files.size();
        options.textures = fo4::nif::GltfTextureMode::embed;
        const auto embedded = gltf_test::parse_glb(fo4::nif::export_glb(nif, options).glb);
        const auto embedded_faults = gltf_test::validate_glb(embedded);
        EXPECT_TRUE(embedded_faults.empty()) << entry.path << " (embed): "
                                             << (embedded_faults.empty() ? std::string{} : embedded_faults.front());
        options.textures = fo4::nif::GltfTextureMode::png;
        const auto converted = fo4::nif::export_glb(nif, options);
        for (const auto& file : converted.files) {
          if (file.path.ends_with(".dds")) ++png_fallbacks;
        }
        for (const auto& warning : converted.warnings) {
          if (warning.find("PNG conversion failed") != std::string::npos && first_png_failure.empty()) first_png_failure = warning;
        }
        const auto converted_faults = gltf_test::validate_glb(gltf_test::parse_glb(converted.glb));
        EXPECT_TRUE(converted_faults.empty()) << entry.path << " (png): "
                                              << (converted_faults.empty() ? std::string{} : converted_faults.front());
        const auto mesh_list = doc.value("meshes", nlohmann::json::array());
        const auto skin_list = doc.value("skins", nlohmann::json::array());

        std::size_t mesh = 0;
        std::size_t skin = 0;
        for (const auto& shape : shapes) {
          for (std::size_t slot = 0; slot < shape.textures.size(); ++slot) {
            if (!shape.textures[slot].empty()) ++slot_suffixes[slot][texture_suffix(shape.textures[slot])];
          }
          const std::size_t vertex_count = shape.verts.size() / 3;
          if (vertex_count == 0 || shape.tris.empty()) continue;
          ASSERT_LT(mesh, mesh_list.size()) << entry.path;
          const auto& primitive = mesh_list.at(mesh).at("primitives").at(0);
          ++mesh;
          const auto& attributes = primitive.at("attributes");

          const auto& position = doc.at("accessors").at(attributes.at("POSITION").get<std::size_t>());
          EXPECT_EQ(position.at("count").get<std::size_t>(), vertex_count) << entry.path << " " << shape.name;
          EXPECT_EQ(position.at("min").get<std::vector<double>>(), position_extreme(shape.verts, true)) << entry.path;
          EXPECT_EQ(position.at("max").get<std::vector<double>>(), position_extreme(shape.verts, false)) << entry.path;

          const auto index_accessor = primitive.at("indices").get<std::size_t>();
          EXPECT_EQ(doc.at("accessors").at(index_accessor).at("count").get<std::size_t>(), shape.tris.size());
          EXPECT_EQ(gltf_test::read_accessor(glb, index_accessor),
                    std::vector<double>(shape.tris.begin(), shape.tris.end())) << entry.path;

          if (attributes.contains("JOINTS_0")) {
            ASSERT_LT(skin, skin_list.size()) << entry.path;
            const auto& skin_json = skin_list.at(skin++);
            const auto joint_count = skin_json.at("joints").size();
            ++skinned;
            bones += shape.bones.size();
            EXPECT_EQ(joint_count, shape.bones.size()) << entry.path << " " << shape.name;
            const auto ibm = doc.at("accessors").at(skin_json.at("inverseBindMatrices").get<std::size_t>());
            EXPECT_EQ(ibm.at("count").get<std::size_t>(), shape.bones.size()) << entry.path;
            const auto joints = gltf_test::read_accessor(glb, attributes.at("JOINTS_0").get<std::size_t>());
            EXPECT_EQ(joints, std::vector<double>(shape.bone_indices.begin(), shape.bone_indices.end())) << entry.path;
            for (const double joint : joints) EXPECT_LT(joint, static_cast<double>(joint_count)) << entry.path;
          }
        }
        EXPECT_EQ(mesh, mesh_list.size()) << entry.path;
        EXPECT_EQ(skin, skin_list.size()) << entry.path;
        EXPECT_EQ(doc.value("materials", nlohmann::json::array()).size(), mesh) << entry.path;
        meshes += mesh;
      } catch (const fo4::parse_error& error) {
        ADD_FAILURE() << entry.path << ": " << error.what();
      }
    }
  }

  for (const auto& [slot, suffixes] : slot_suffixes) {
    for (const auto& [suffix, count] : suffixes) {
      std::cout << "texture slot " << slot << " " << suffix << " " << count << '\n';
    }
  }
  const auto share_of = [&slot_suffixes](std::size_t slot, const std::string& suffix) {
    const auto found = slot_suffixes.find(slot);
    if (found == slot_suffixes.end()) return 0.0;
    std::size_t total = 0;
    for (const auto& [name, count] : found->second) total += count;
    const auto hits = found->second.find(suffix);
    return total == 0 || hits == found->second.end() ? 0.0 : static_cast<double>(hits->second) / static_cast<double>(total);
  };
  // Detects: the texture slots the export reads as diffuse (0), normal (1) and smoothness/specular (7) that must hold their suffix on most vanilla shapes.
  EXPECT_GT(share_of(0, "_d.dds"), 0.8);
  EXPECT_GT(share_of(1, "_n.dds"), 0.8);
  EXPECT_GT(share_of(7, "_s.dds"), 0.8);
  std::cout << "gltf export materials: warnings=" << warnings << " files=" << files << " png_fallbacks=" << png_fallbacks << '\n';
  // Detects: a vanilla DDS that the in-process decoder cannot turn into PNG, which must fall back to DDS and show up here.
  EXPECT_EQ(png_fallbacks, 0U) << first_png_failure;
  RecordProperty("nifs_exported", std::to_string(nifs));
  RecordProperty("meshes_checked", std::to_string(meshes));
  RecordProperty("skinned_meshes_checked", std::to_string(skinned));
  RecordProperty("bones_checked", std::to_string(bones));
  std::cout << "gltf export sample: nifs=" << nifs << " skinned_meshes=" << skinned << " bones=" << bones << '\n';
  EXPECT_GT(skinned, 0U);
}

}  // namespace test_nif_gltf_export_real_suite

namespace test_nif_gltf_import_real_suite {

namespace {

constexpr std::size_t k_per_folder = 10;
constexpr float k_min_frame_length_squared = 0.25f;
constexpr std::size_t k_degenerate_frame_percent = 1;

struct Mode {
  const char* name;
  fo4::nif::GltfTextureMode textures;
  bool strip_extras;
};

constexpr std::array<Mode, 3> k_modes{{
    {"embed", fo4::nif::GltfTextureMode::embed, false},
    {"uri", fo4::nif::GltfTextureMode::uri, false},
    {"embed-no-extras", fo4::nif::GltfTextureMode::embed, true},
}};

struct Totals {
  double position{0.0};
  double normal{0.0};
  double uv{0.0};
  double weight{0.0};
  double bind{0.0};
  double colour{0.0};
  double tangent{0.0};
  double bitangent{0.0};
  std::size_t nifs{0};
  std::size_t shapeless{0};
  std::size_t shape_checks{0};
  std::size_t skinned{0};
  std::size_t bones{0};
  std::size_t textures{0};
  std::size_t bgsm_resolved_textures{0};
  std::size_t unresolved_textures{0};
  std::size_t case_only_textures{0};
  std::size_t bgsm{0};
  std::size_t colours{0};
  std::size_t tangents{0};
  std::size_t exporter_warnings{0};
  std::size_t skinned_shaders{0};
  std::size_t skinned_with_flag{0};
  std::size_t degenerate_vertices{0};
  std::size_t tangent_vertices{0};
  std::size_t degenerate_frames{0};
};

void strip_extras(nlohmann::json& document) {
  for (const char* list : {"images", "materials"}) {
    if (!document.contains(list)) continue;
    for (auto& entry : document.at(list)) entry.erase("extras");
  }
}

std::map<std::string, float> weights_by_bone(const fo4::nif::Shape& shape, const std::vector<fo4::nif::Bone>& bones,
                                             std::size_t vertex) {
  std::map<std::string, float> out;
  for (std::size_t k = 0; k < 4; ++k) {
    const auto weight = shape.weights[vertex * 4 + k];
    if (weight <= 0.0f) continue;
    out[bones.at(shape.bone_indices[vertex * 4 + k]).name] += weight;
  }
  return out;
}

void compare_shape(const fo4::nif::Shape& original, const fo4::nif::Shape& imported, const std::string& where,
                   const Mode& mode, const std::vector<std::string>& exported_warnings, Totals& totals) {
  ASSERT_EQ(imported.verts.size(), original.verts.size()) << where;
  for (std::size_t i = 0; i < original.verts.size(); ++i) {
    totals.position = std::max(totals.position, static_cast<double>(std::fabs(imported.verts[i] - original.verts[i])));
  }
  EXPECT_EQ(imported.tris, original.tris) << where;
  if (!original.normals.empty()) {
    ASSERT_EQ(imported.normals.size(), original.normals.size()) << where;
    for (std::size_t i = 0; i < original.normals.size(); ++i) {
      totals.normal = std::max(totals.normal, static_cast<double>(std::fabs(imported.normals[i] - original.normals[i])));
    }
  }
  if (!original.uvs.empty()) {
    ASSERT_EQ(imported.uvs.size(), original.uvs.size()) << where;
    for (std::size_t i = 0; i < original.uvs.size(); ++i) {
      totals.uv = std::max(totals.uv, static_cast<double>(std::fabs(imported.uvs[i] - original.uvs[i])));
    }
  }
  if (!original.colors.empty()) {
    ASSERT_EQ(imported.colors.size(), original.colors.size()) << where;
    for (std::size_t i = 0; i < original.colors.size(); ++i) {
      totals.colour = std::max(totals.colour, static_cast<double>(std::fabs(imported.colors[i] - original.colors[i])));
    }
    ++totals.colours;
  }
  if (!original.tangents.empty()) {
    ASSERT_EQ(imported.tangents.size(), original.tangents.size()) << where;
    ASSERT_EQ(original.normals.size(), original.tangents.size()) << where;
    ASSERT_EQ(imported.bitangents.size(), original.bitangents.size()) << where;
    for (std::size_t at = 0; at + 2 < original.tangents.size(); at += 3) {
      const float* n = &original.normals[at];
      const float* b = &original.bitangents[at];
      const float* t = &original.tangents[at];
      ++totals.tangent_vertices;
      if (b[0] * b[0] + b[1] * b[1] + b[2] * b[2] < k_min_frame_length_squared) {
        ++totals.degenerate_frames;
        continue;
      }
      const std::array<float, 3> nb{n[1] * b[2] - n[2] * b[1], n[2] * b[0] - n[0] * b[2], n[0] * b[1] - n[1] * b[0]};
      const float sign = nb[0] * t[0] + nb[1] * t[1] + nb[2] * t[2] < 0.0f ? -1.0f : 1.0f;
      for (std::size_t c = 0; c < 3; ++c) {
        totals.tangent =
            std::max(totals.tangent, static_cast<double>(std::fabs(imported.tangents[at + c] - nb[c] * sign)));
        totals.bitangent = std::max(totals.bitangent, static_cast<double>(std::fabs(imported.bitangents[at + c] - b[c])));
      }
    }
    ++totals.tangents;
  }
  for (std::size_t slot = 0; slot < 2 && slot < original.textures.size(); ++slot) {
    const auto imported_slot = slot < imported.textures.size() ? imported.textures[slot] : std::string{};
    const auto& written = original.textures[slot];
    const auto lowered = [](std::string text) {
      std::transform(text.begin(), text.end(), text.begin(), [](unsigned char ch) {
        return ch == '/' ? '\\' : static_cast<char>(std::tolower(ch));
      });
      return text;
    };
    const bool has_prefix = lowered(written).starts_with("textures\\");
    const std::string bgsm_resolved = has_prefix ? written.substr(9) : written;
    const auto file_name = lowered(written.substr(written.find_last_of("/\\") + 1));
    bool warned = false;
    for (const auto& warning : exported_warnings) {
      if (lowered(warning).find(file_name) != std::string::npos) warned = true;
    }
    if (imported_slot == written) {
      ++totals.textures;
    } else if (has_prefix && lowered(imported_slot) == lowered(bgsm_resolved)) {
      ++totals.bgsm_resolved_textures;
    } else if (lowered(imported_slot) == lowered(written)) {
      ++totals.case_only_textures;
    } else if (imported_slot.empty() && warned) {
      ++totals.unresolved_textures;
    } else {
      ADD_FAILURE() << where << " texture slot " << slot << " (" << mode.name << "): imported '" << imported_slot
                    << "' but the NIF stores '" << written << "'";
    }
  }
  if (!mode.strip_extras) {
    EXPECT_EQ(imported.material, original.material) << where << " (" << mode.name << ")";
    if (!original.material.empty()) ++totals.bgsm;
  }
  if (original.bones.empty() || original.weights.empty()) return;
  ASSERT_EQ(imported.bones.size(), original.bones.size()) << where;
  for (std::size_t b = 0; b < original.bones.size(); ++b) {
    EXPECT_EQ(imported.bones[b].name, original.bones[b].name) << where << " bone " << b;
    for (std::size_t k = 0; k < 3; ++k) {
      totals.bind = std::max(totals.bind, static_cast<double>(std::fabs(imported.bones[b].translation[k] - original.bones[b].translation[k])));
    }
    totals.bind = std::max(totals.bind, static_cast<double>(std::fabs(imported.bones[b].scale - original.bones[b].scale)));
    for (std::size_t k = 0; k < 9; ++k) {
      totals.bind = std::max(totals.bind, static_cast<double>(std::fabs(imported.bones[b].rotation[k] - original.bones[b].rotation[k])));
    }
  }
  const std::size_t vertices = original.verts.size() / 3;
  for (std::size_t v = 0; v < vertices; ++v) {
    const auto expected = weights_by_bone(original, original.bones, v);
    if (expected.empty()) {
      ++totals.degenerate_vertices;
      continue;
    }
    const auto actual = weights_by_bone(imported, imported.bones, v);
    EXPECT_EQ(actual.size(), expected.size()) << where << " vertex " << v;
    for (const auto& [name, weight] : expected) {
      const auto found = actual.find(name);
      if (found == actual.end()) {
        ADD_FAILURE() << where << " vertex " << v << " lost bone " << name;
        continue;
      }
      totals.weight = std::max(totals.weight, static_cast<double>(std::fabs(found->second - weight)));
    }
  }
  ++totals.skinned;
  totals.bones += original.bones.size();
}

}

// Detects: a vanilla NIF exported by the real exporter and re-imported must keep its positions, normals, UVs, tangents, colours, triangles, skin weights, bones and texture paths, or the edit round trip loses data; a stored tangent frame with a near-zero bitangent (alien_body.nif vertex 9633) is no frame to keep, so it is counted apart and capped at 1 percent.
TEST(NifGltfImportReal, ExporterOutputRoundTripsThroughTheImporter) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  const auto assets = fo4::archive::AssetResolver::open({}, archives);

  Totals totals;
  for (const std::string_view folder : {"meshes/actors", "meshes/armor", "meshes/weapons"}) {
    const auto listing = assets.list(folder, ".nif", false);
    EXPECT_FALSE(listing.empty()) << folder;
    const auto step = std::max<std::size_t>(1, listing.size() / k_per_folder);
    for (std::size_t i = 0, picked = 0; i < listing.size() && picked < k_per_folder; i += step, ++picked) {
      const auto& entry = listing[i];
      ++totals.nifs;
      try {
        const auto bytes = assets.read(entry.location);
        const auto nif = fo4::nif::read_nif(bytes);
        const auto original = fo4::nif::read_shapes(nif);
        std::vector<fo4::nif::Shape> comparable;
        for (const auto& shape : original) {
          if (!shape.verts.empty() && !shape.tris.empty()) comparable.push_back(shape);
        }
        if (comparable.empty()) {
          ++totals.shapeless;
          continue;
        }
        if (nif.blocks().size() > 0) {
          for (const auto& shape : comparable) {
            if (!shape.bones.empty() && shape.shader_ref >= 0 &&
                nif.blocks().at(static_cast<std::size_t>(shape.shader_ref)).type == "BSLightingShaderProperty") {
              const auto lighting = fo4::nif::read_lighting_shader(nif, static_cast<std::uint32_t>(shape.shader_ref));
              const auto names = fo4::nif::shader_flag_names(lighting.flags);
              ++totals.skinned_shaders;
              if (std::find(names.begin(), names.end(), std::string("Skinned")) != names.end()) ++totals.skinned_with_flag;
            }
          }
        }

        for (const auto& mode : k_modes) {
          fo4::nif::GltfOptions options;
          options.textures = mode.textures;
          options.assets = &assets;
          const auto exported = fo4::nif::export_glb(nif, options);
          totals.exporter_warnings += exported.warnings.size();
          auto glb = gltf_test::parse_glb(exported.glb);
          if (mode.strip_extras) strip_extras(glb.json);
          gltf_import_test::Gltf document{glb.json, glb.bin};

          fo4::nif::ImportOptions import;
          import.skeleton = bytes;
          const auto imported = fo4::nif::read_shapes(fo4::nif::read_nif(
              fo4::nif::import_gltf(gltf_import_test::to_glb(document), import)));

          EXPECT_EQ(imported.size(), comparable.size()) << entry.path << " (" << mode.name << ")";
          std::vector<bool> used(imported.size(), false);
          for (const auto& original_shape : comparable) {
            std::size_t match = imported.size();
            for (std::size_t k = 0; k < imported.size() && match == imported.size(); ++k) {
              if (!used[k] && imported[k].name == original_shape.name && imported[k].verts.size() == original_shape.verts.size()) {
                match = k;
              }
            }
            if (match == imported.size()) {
              ADD_FAILURE() << entry.path << " has no imported shape for " << original_shape.name << " (" << mode.name << ")";
              continue;
            }
            used[match] = true;
            compare_shape(original_shape, imported[match], entry.path + " " + original_shape.name, mode, exported.warnings,
                          totals);
            ++totals.shape_checks;
          }
        }
      } catch (const std::exception& error) {
        ADD_FAILURE() << entry.path << ": " << error.what();
      }
    }
  }

  RecordProperty("nifs_round_tripped", std::to_string(totals.nifs - totals.shapeless));
  RecordProperty("nifs_without_geometry_skipped", std::to_string(totals.shapeless));
  RecordProperty("shape_checks", std::to_string(totals.shape_checks));
  RecordProperty("texture_slots_compared", std::to_string(totals.textures));
  RecordProperty("bgsm_resolved_texture_slots", std::to_string(totals.bgsm_resolved_textures));
  RecordProperty("unresolved_texture_slots_warned_by_exporter", std::to_string(totals.unresolved_textures));
  RecordProperty("bgsm_compared", std::to_string(totals.bgsm));
  RecordProperty("colour_shapes_compared", std::to_string(totals.colours));
  RecordProperty("tangent_shapes_compared", std::to_string(totals.tangents));
  RecordProperty("skinned_shapes_compared", std::to_string(totals.skinned));
  RecordProperty("bones_compared", std::to_string(totals.bones));
  RecordProperty("exporter_warnings", std::to_string(totals.exporter_warnings));
  RecordProperty("skinned_shaders", std::to_string(totals.skinned_shaders));
  RecordProperty("skinned_shaders_with_skinned_flag", std::to_string(totals.skinned_with_flag));
  std::cout << "gltf real round trip: nifs=" << totals.nifs - totals.shapeless << " without_geometry=" << totals.shapeless
            << " modes=" << k_modes.size() << " shape_checks=" << totals.shape_checks << " textures=" << totals.textures
            << " bgsm=" << totals.bgsm << " colour_shapes=" << totals.colours << " tangent_shapes=" << totals.tangents
            << " skinned=" << totals.skinned << " bones=" << totals.bones << " exporter_warnings=" << totals.exporter_warnings
            << " max_position=" << totals.position << " max_normal=" << totals.normal << " max_uv=" << totals.uv
            << " max_weight=" << totals.weight << " max_bind=" << totals.bind << " max_colour=" << totals.colour
            << " max_tangent=" << totals.tangent << " max_bitangent=" << totals.bitangent
            << " degenerate_vertices=" << totals.degenerate_vertices << " tangent_vertices=" << totals.tangent_vertices
            << " degenerate_frames=" << totals.degenerate_frames << '\n';
  std::cout << "bgsm_resolved_texture_slots=" << totals.bgsm_resolved_textures
            << " case_only_texture_slots=" << totals.case_only_textures
            << " unresolved_warned_slots=" << totals.unresolved_textures << '\n';
  RecordProperty("case_only_texture_slots", std::to_string(totals.case_only_textures));
  std::cout << "skinned shaders=" << totals.skinned_shaders << " with Skinned flag=" << totals.skinned_with_flag << '\n';
  EXPECT_GT(totals.shape_checks, 0U);
  EXPECT_EQ(totals.skinned_with_flag, totals.skinned_shaders);
  EXPECT_LE(totals.position, 1e-3);
  EXPECT_LE(totals.normal, 0.02);
  EXPECT_LE(totals.uv, 1e-4);
  EXPECT_LE(totals.weight, 2e-3);
  EXPECT_LE(totals.bind, 1e-3);
  EXPECT_LE(totals.colour, 0.005);
  EXPECT_LE(totals.tangent, 0.02);
  EXPECT_LE(totals.bitangent, 0.02);
  EXPECT_LE(totals.degenerate_frames * 100, totals.tangent_vertices * k_degenerate_frame_percent);
}

}  // namespace test_nif_gltf_import_real_suite

namespace test_nif_material_link_real_suite {

namespace {

using MaterialCache = std::unordered_map<std::string, std::optional<fo4::material::MaterialFile>>;

struct LinkCounts {
  std::size_t nifs{0};
  std::size_t nif_failures{0};
  std::size_t shapes{0};
  std::size_t shapes_with_material{0};
  std::size_t shapes_without_material_file{0};
  std::size_t shapes_compared{0};
  std::size_t shapes_with_mismatch{0};
  std::size_t texture_mismatches{0};
  std::size_t refused_shapes{0};
  std::size_t shapes_needing_fill{0};
  std::size_t shapes_unfillable{0};
  std::size_t fill_edits{0};
  std::size_t fill_errors{0};
  std::size_t texture_sets_created{0};
  std::size_t fill_failures{0};
  std::map<std::string, std::size_t> field_mismatches;
  std::map<std::string, std::size_t> texture_nonempty;
  std::map<std::string, std::size_t> texture_disagree;
};

constexpr std::string_view k_lighting_texture_fields[] = {"DiffuseTexture", "NormalTexture", "GlowTexture",
                                                          "GreyscaleTexture", "EnvmapTexture", "SmoothSpecTexture"};

std::string lower_extension(const std::string& path) {
  std::string extension = std::filesystem::path(path).extension().string();
  std::transform(extension.begin(), extension.end(), extension.begin(),
                 [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return extension;
}

bool is_texture_field(const std::string& field) { return field.ends_with("Texture"); }

struct AgreementFloor {
  std::string_view field;
  std::size_t percent;
};

// Constraint: the floors sit about two points under the full-corpus agreement measured for each slot.
constexpr AgreementFloor k_agreement_floors[] = {
    {"DiffuseTexture", 97}, {"NormalTexture", 97}, {"SmoothSpecTexture", 97},
    {"GlowTexture", 95},    {"GreyscaleTexture", 93}, {"EnvmapTexture", 92},
};

// Constraint: the sample is every 37th NIF in archive order, so one data set always gives the same counts.
constexpr std::size_t k_nif_sample_stride = 37;

const std::optional<fo4::material::MaterialFile>& material_for(const fo4::archive::AssetResolver& assets,
                                                               MaterialCache& cache, const std::string& stored) {
  const auto path = fo4::nif::data_relative_material_path(stored);
  std::string key = path;
  try {
    key = fo4::archive::normalize_asset_path(path);
  } catch (const fo4::archive::AssetPathError&) {
  }
  const auto found = cache.find(key);
  if (found != cache.end()) return found->second;
  std::optional<fo4::material::MaterialFile> file;
  try {
    if (const auto location = assets.locate(path)) file = fo4::material::read_material_file(assets.read(*location));
  } catch (const std::exception&) {
    file.reset();
  }
  return cache.emplace(std::move(key), std::move(file)).first->second;
}

}  // namespace

TEST(NifMaterialLinkReal, VanillaShapesCompareWithTheirMaterialsAndFillRoundTrips) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  record_game_build(detect_game_build(dir));
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";

  const auto assets = fo4::archive::AssetResolver::open({}, archives);
  MaterialCache materials;
  LinkCounts counts;
  std::size_t nif_index = 0;
  for (const auto& reader : assets.archives()) {
    if (reader.kind() != fo4::archive::Ba2Kind::general) continue;
    for (std::size_t i = 0; i < reader.entries().size(); ++i) {
      if (lower_extension(reader.entries()[i].path) != ".nif") continue;
      if (nif_index++ % k_nif_sample_stride != 0) continue;
      ++counts.nifs;
      const auto bytes = reader.extract(i);
      try {
        const auto nif = fo4::nif::read_nif(bytes);
        for (const auto& shape : fo4::nif::read_shapes(nif)) {
          ++counts.shapes;
          if (shape.material.empty()) continue;
          ++counts.shapes_with_material;
          const auto& file = material_for(assets, materials, shape.material);
          if (!file) {
            ++counts.shapes_without_material_file;
            continue;
          }
          try {
            const auto mismatches = fo4::nif::compare_shape_material(nif, shape.block, *file);
            ++counts.shapes_compared;
            if (!mismatches.empty()) ++counts.shapes_with_mismatch;
            for (const auto& mismatch : mismatches) {
              ++counts.field_mismatches[mismatch.field];
              if (is_texture_field(mismatch.field)) ++counts.texture_mismatches;
            }
            if (file->format == fo4::material::MaterialFormat::bgsm && !shape.textures.empty()) {
              for (const auto field : k_lighting_texture_fields) {
                const auto value = fo4::material::get_field<std::string>(*file, field);
                if (value && !fo4::material::text(*value).empty()) ++counts.texture_nonempty[std::string(field)];
              }
              for (const auto& mismatch : mismatches) {
                if (!fo4::material::text(mismatch.material_value).empty()) ++counts.texture_disagree[mismatch.field];
              }
            }
            std::vector<fo4::nif::Edit> edits;
            try {
              edits = fo4::nif::shape_material_texture_edits(nif, shape.block, *file);
            } catch (const fo4::parse_error&) {
              ++counts.shapes_unfillable;
              continue;
            }
            if (edits.empty()) continue;
            ++counts.shapes_needing_fill;
            counts.fill_edits += edits.size();
            try {
              const auto slots = fo4::nif::missing_texture_set_slots(nif, shape.block, *file);
              if (!slots.empty()) ++counts.texture_sets_created;
              const auto base = slots.empty() ? nif : fo4::nif::read_nif(fo4::nif::create_texture_set(nif, shape.block, slots));
              const auto filled = fo4::nif::read_nif(fo4::nif::apply_edits(base, edits));
              for (const auto& mismatch : fo4::nif::compare_shape_material(filled, shape.block, *file)) {
                if (is_texture_field(mismatch.field)) ++counts.fill_failures;
              }
            } catch (const fo4::parse_error&) {
              ++counts.fill_errors;
            }
          } catch (const fo4::parse_error&) {
            ++counts.refused_shapes;
          }
        }
      } catch (const fo4::parse_error&) {
        ++counts.nif_failures;
      }
    }
  }

  std::size_t missing_materials = 0;
  for (const auto& [key, file] : materials) {
    if (!file) ++missing_materials;
  }
  std::cout << "nifs " << counts.nifs << ", nif failures " << counts.nif_failures << ", shapes " << counts.shapes
            << ", shapes with material " << counts.shapes_with_material << ", material files unresolved "
            << missing_materials << " (shapes " << counts.shapes_without_material_file << ")\n";
  std::cout << "compared " << counts.shapes_compared << ", with mismatch " << counts.shapes_with_mismatch
            << ", texture mismatches " << counts.texture_mismatches << ", refused " << counts.refused_shapes << "\n";
  std::cout << "fill: shapes " << counts.shapes_needing_fill << ", edits " << counts.fill_edits << ", unfillable "
            << counts.shapes_unfillable << ", texture sets created " << counts.texture_sets_created << ", errors " << counts.fill_errors << ", texture mismatches after fill "
            << counts.fill_failures << '\n';
  for (const auto& [field, count] : counts.field_mismatches) std::cout << "mismatch " << field << ": " << count << '\n';
  for (const auto& floor : k_agreement_floors) {
    const auto total = counts.texture_nonempty[std::string(floor.field)];
    const auto agree = total - counts.texture_disagree[std::string(floor.field)];
    std::cout << "agreement " << floor.field << ": " << agree << "/" << total << '\n';
    RecordProperty("agreement_" + std::string(floor.field), std::to_string(agree) + "/" + std::to_string(total));
    if (total > 0) {
      EXPECT_GE(agree * 100, total * floor.percent) << floor.field << " agrees with the NIF slot on too few vanilla shapes";
    }
  }

  RecordProperty("shapes_with_material", std::to_string(counts.shapes_with_material));
  RecordProperty("shapes_compared", std::to_string(counts.shapes_compared));
  RecordProperty("shapes_with_mismatch", std::to_string(counts.shapes_with_mismatch));
  RecordProperty("texture_mismatches", std::to_string(counts.texture_mismatches));
  RecordProperty("shapes_without_material_file", std::to_string(counts.shapes_without_material_file));
  RecordProperty("material_files_unresolved", std::to_string(missing_materials));
  RecordProperty("shapes_needing_fill", std::to_string(counts.shapes_needing_fill));
  RecordProperty("shapes_unfillable", std::to_string(counts.shapes_unfillable));
  RecordProperty("texture_sets_created", std::to_string(counts.texture_sets_created));
  RecordProperty("texture_mismatches_after_fill", std::to_string(counts.fill_failures));
  for (const auto& [field, count] : counts.field_mismatches) {
    RecordProperty("mismatch_" + field, std::to_string(count));
  }

  EXPECT_EQ(counts.nif_failures, 0U);
  EXPECT_EQ(counts.refused_shapes, 0U);
  EXPECT_EQ(counts.fill_errors, 0U);
  EXPECT_EQ(counts.fill_failures, 0U);
  EXPECT_GT(counts.shapes_compared, 0U);
}

}  // namespace test_nif_material_link_real_suite

namespace test_nif_mesh_plain_real_suite {

namespace {

constexpr std::size_t k_per_folder = 12;
constexpr float k_slack = 1e-4f;

bool all_finite(const std::vector<float>& values) {
  return std::all_of(values.begin(), values.end(), [](float value) { return std::isfinite(value); });
}

}  // namespace

TEST(NifMeshPlainReal, SampledVanillaNifsGiveConsistentPlainPartsSkinsAndMaterials) {
  FO4_REQUIRE_DATA_DIR(dir, "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives");
  const auto archives = fo4::archive::archive_load_order(dir, {}, installed_master_and_cc_plugins(dir));
  if (archives.empty()) GTEST_SKIP() << "set FO4_DATA_DIR to a Fallout 4 Data folder with its Fallout4 - *.ba2 archives";
  const auto assets = fo4::archive::AssetResolver::open({}, archives);

  std::size_t nifs = 0;
  std::size_t parts = 0;
  std::size_t skinned = 0;
  std::size_t with_material = 0;
  std::size_t textured = 0;
  std::size_t lit = 0;
  std::size_t effects = 0;
  std::size_t warnings = 0;
  for (const std::string_view folder :
       {"meshes/actors/character/characterassets", "meshes/armor", "meshes/weapons", "meshes/actors"}) {
    const auto listing = assets.list(folder, ".nif", false);
    EXPECT_FALSE(listing.empty()) << folder;
    const auto step = std::max<std::size_t>(1, listing.size() / k_per_folder);
    for (std::size_t i = 0, picked = 0; i < listing.size() && picked < k_per_folder; i += step, ++picked) {
      const auto& entry = listing[i];
      ++nifs;
      try {
        const auto nif = fo4::nif::read_nif(assets.read(entry.location));
        const auto mesh = fo4::nif::read_plain_mesh(nif);
        for (const auto& part : mesh.parts) {
          ++parts;
          const std::size_t count = part.positions.size() / 3;
          EXPECT_GT(count, 0U) << entry.path;
          EXPECT_EQ(part.positions.size(), count * 3) << entry.path;
          EXPECT_TRUE(all_finite(part.positions)) << entry.path;
          EXPECT_EQ(part.indices.size() % 3, 0U) << entry.path;
          for (const auto index : part.indices) {
            ASSERT_LT(index, count) << entry.path;
          }
          if (!part.normals.empty()) {
            EXPECT_EQ(part.normals.size(), count * 3) << entry.path;
          }
          if (!part.tangents.empty()) {
            EXPECT_EQ(part.tangents.size(), count * 4) << entry.path;
          }
          if (!part.uv0.empty()) {
            EXPECT_EQ(part.uv0.size(), count * 2) << entry.path;
          }
          for (std::size_t at = 0; at + 2 < part.positions.size(); at += 3) {
            for (std::size_t axis = 0; axis < 3; ++axis) {
              EXPECT_GE(part.positions[at + axis], part.bounds_min[axis] - k_slack) << entry.path;
              EXPECT_LE(part.positions[at + axis], part.bounds_max[axis] + k_slack) << entry.path;
            }
          }
          EXPECT_LT(part.bounds_radius, 200.0f) << entry.path;
          if (part.material >= 0) {
            ++with_material;
            EXPECT_LT(static_cast<std::size_t>(part.material), mesh.materials.size()) << entry.path;
          }
          if (part.skin) {
            ++skinned;
            const auto& skin = *part.skin;
            EXPECT_EQ(skin.bone_names.size(), skin.inverse_binds.size()) << entry.path;
            EXPECT_EQ(skin.bone_indices.size(), count * 4) << entry.path;
            EXPECT_EQ(skin.bone_weights.size(), count * 4) << entry.path;
            for (std::size_t v = 0; v < count; ++v) {
              float sum = 0.0f;
              for (std::size_t k = 0; k < 4; ++k) {
                sum += skin.bone_weights[v * 4 + k];
                EXPECT_LT(skin.bone_indices[v * 4 + k], skin.bone_names.size()) << entry.path;
              }
              EXPECT_TRUE(std::fabs(sum - 1.0f) < 1e-3f || sum == 0.0f) << entry.path << " vertex " << v << " sum " << sum;
            }
            for (const auto& bind : skin.inverse_binds) {
              EXPECT_TRUE(all_finite({bind.basis, bind.basis + 9})) << entry.path;
              EXPECT_TRUE(all_finite({bind.origin, bind.origin + 3})) << entry.path;
            }
          }
          if (!part.warning.empty()) ++warnings;
        }
        for (const auto& material : mesh.materials) {
          if (!material.key.empty() || !material.diffuse.empty()) ++textured;
          if (material.kind == fo4::nif::PlainMaterialKind::lighting) {
            ++lit;
            EXPECT_TRUE(std::isfinite(material.lighting.glossiness)) << entry.path;
            EXPECT_TRUE(std::isfinite(material.lighting.specular_strength)) << entry.path;
            EXPECT_TRUE(std::isfinite(material.lighting.fresnel_power)) << entry.path;
            EXPECT_TRUE(all_finite({material.emissive_color, material.emissive_color + 3})) << entry.path;
          }
          if (material.kind == fo4::nif::PlainMaterialKind::effect) {
            ++effects;
            EXPECT_TRUE(all_finite({material.effect.base_color, material.effect.base_color + 4})) << entry.path;
            EXPECT_TRUE(std::isfinite(material.effect.soft_falloff_depth)) << entry.path;
          }
          if (material.alpha_property.present) {
            EXPECT_LE(material.alpha_property.source_blend, 15U) << entry.path;
          }
        }
      } catch (const std::exception& error) {
        ADD_FAILURE() << entry.path << ": " << error.what();
      }
    }
  }
  std::cout << "[mesh-plain] nifs=" << nifs << " parts=" << parts << " skinned=" << skinned
            << " with_material=" << with_material << " textured_materials=" << textured << " warnings=" << warnings
            << " lighting=" << lit << " effect=" << effects
            << "\n";
  EXPECT_GT(parts, 0U);
  EXPECT_GT(skinned, 0U);
  EXPECT_GT(with_material, 0U);
  EXPECT_GT(textured, 0U);
  EXPECT_GT(lit, 0U);
}

}  // namespace test_nif_mesh_plain_real_suite
