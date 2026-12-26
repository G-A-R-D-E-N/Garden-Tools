#pragma once

#include "fo4/archive/assets.hpp"
#include "fo4/asset_pipeline/pbr_upgrade.hpp"
#include "fo4/material/material_pbr.hpp"

#include <array>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <map>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::archive::pbr {

enum class TextureKind : std::uint8_t {
  constant_lighting,
  lighting,
  constant_reflectance,
  grey_reflectance,
  tinted_reflectance,
};

struct TextureJob {
  std::string out;
  TextureKind kind{TextureKind::constant_lighting};
  std::size_t folder{0};
  std::string spec;
  std::string diffuse;
  float smoothness{1.0F};
  float envmap_scale{1.0F};
  float constant{0.0F};
  bool translucent{false};
  std::array<float, 3> tint{1.0F, 1.0F, 1.0F};
  std::uint8_t format{0};
};

struct SurfaceTextures {
  std::string reflectance;
  std::string lighting;
  std::vector<std::string> outputs;
};

struct Output {
  std::string path;
  std::vector<std::byte> bytes;
};

// Invariant: an item is written only after every texture in textures and every item in needs has been produced.
struct PlannedItem {
  PbrUpgradeItem report;
  std::vector<std::string> textures;
  std::vector<std::size_t> needs;
  std::vector<Output> files;
};

struct Folder {
  std::filesystem::path root;
  AssetResolver assets;
};

class Planner {
public:
  explicit Planner(const PbrUpgradeRequest& request);

  std::size_t folder_of(const std::filesystem::path& root);
  std::optional<std::vector<std::byte>> read(std::size_t folder, std::string_view data_path) const;

  // Invariant: throws std::runtime_error when a texture the surface names cannot be found or read.
  SurfaceTextures plan_surface(std::size_t folder, const material::PbrSurface& surface,
                               std::vector<std::string>& notes);
  // Invariant: one item per material data path, so a material shared by several meshes is planned once.
  std::size_t plan_material(std::size_t folder, const std::string& data_path, const std::string& source,
                            const std::filesystem::path& disk_path);
  const std::optional<SurfaceTextures>& material_textures(std::size_t item) const;
  void plan_mesh(const std::filesystem::path& path, std::size_t folder, const std::string& data_path);
  void fail_input(const std::string& source, std::string detail);

  PbrUpgradeReport finish();

private:
  std::string claim(std::size_t folder, const std::string& base, const std::string& suffix,
                    const std::string& identity);
  void add_job(TextureJob job, SurfaceTextures& out);

  const PbrUpgradeRequest& request_;
  std::vector<Folder> folders_;
  std::vector<PlannedItem> items_;
  std::map<std::string, std::size_t> materials_;
  std::map<std::size_t, std::optional<SurfaceTextures>> material_textures_;
  std::map<std::string, std::string> claimed_;
  std::map<std::string, TextureJob> jobs_;
  std::vector<std::string> warnings_;
};

std::string lowered_data_path(std::string_view path);
// Invariant: returns "<root>/..." with forward slashes, or nullopt for a path that would leave the Data folder.
std::optional<std::string> rooted_data_path(std::string_view path, std::string_view root);
std::string joined_notes(const std::vector<std::string>& notes);

}  // namespace fo4::archive::pbr
