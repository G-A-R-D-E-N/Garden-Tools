#include "fo4/c_api_nif.h"

#include "../core/c_api_env_internal.hpp"
#include "c_api_nif_studio.hpp"
#include "fo4/io/file_io.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/nif_write.hpp"

#include <algorithm>
#include <cstdint>
#include <filesystem>
#include <memory>

namespace {

using namespace nif_studio;
namespace fs = std::filesystem;
namespace nif = fo4::nif;

nif::GltfTextureMode texture_mode(const std::string& name) {
  if (name.empty() || name == "png") return nif::GltfTextureMode::png;
  if (name == "copy") return nif::GltfTextureMode::copy;
  if (name == "uri") return nif::GltfTextureMode::uri;
  if (name == "embed") return nif::GltfTextureMode::embed;
  throw std::invalid_argument("textures must be copy, png, embed or uri");
}

constexpr std::uintmax_t k_max_buffer_bytes = 512ull * 1024 * 1024;
constexpr std::size_t k_max_buffer_count = 4096;

struct BufferBudget {
  std::uintmax_t bytes = 0;
  std::size_t count = 0;
};

bool escapes_folder(const fs::path& relative) {
  if (relative.empty() || relative.is_absolute() || relative.has_root_name() || relative.has_root_directory()) return true;
  return std::ranges::any_of(relative, [](const fs::path& part) { return part == ".."; });
}

nif::GltfUriLoader loader_in(const fs::path& base) {
  const auto budget = std::make_shared<BufferBudget>();
  return [base, budget](std::string_view uri) {
    if (base.empty()) throw std::invalid_argument("the glTF names an external file; pass base_dir");
    if (++budget->count > k_max_buffer_count) throw std::invalid_argument("the glTF names more external buffers than the limit");
    const auto relative = radicle_c_detail::utf8_path(uri);
    if (escapes_folder(relative)) throw std::invalid_argument("glTF buffer path leaves the glTF folder: " + std::string(uri));
    std::optional<std::vector<std::byte>> bytes;
    try {
      bytes = fo4::io::read_file_bytes_within(base, base / relative, k_max_buffer_bytes - budget->bytes);
    } catch (const std::length_error&) {
      throw std::invalid_argument("glTF buffer exceeds the remaining size limit: " + std::string(uri));
    }
    if (!bytes) throw std::invalid_argument("glTF buffer path leaves the glTF folder: " + std::string(uri));
    budget->bytes += bytes->size();
    return std::move(*bytes);
  };
}

}  // namespace

extern "C" {

radicle_status radicle_nif_gltf_export(const radicle_nif* nif_handle, const radicle_assets* assets, const char* options_json,
                                       radicle_nif_gltf_output* out) {
  radicle_c_detail::clear_error();
  if (out) *out = {};
  if (!nif_handle || !out) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "nif and out are required");
  }
  return guarded("unknown exception while exporting a NIF to glTF", [&] {
    const auto request = parse_request(options_json);
    nif::GltfOptions options;
    options.materials = flag_field(request, "materials", true);
    options.textures = texture_mode(text_field(request, "textures"));
    options.tangents = flag_field(request, "tangents", true);
    options.vertex_colours = flag_field(request, "vertex_colours", true);
    options.assets = assets ? &assets->value : nullptr;
    const auto exported = nif::export_glb(nif_handle->file, options);
    std::vector<std::byte> packed;
    auto listed = json::array();
    for (const auto& file : exported.files) {
      packed.insert(packed.end(), file.bytes.begin(), file.bytes.end());
      listed.push_back({{"path", file.path}, {"size", file.bytes.size()}});
    }
    radicle_nif_gltf_output made{};
    auto status = radicle_c_detail::copy_out_bytes(std::span<const std::byte>(exported.glb), &made.glb, &made.glb_size, k_bytes_messages);
    if (status == RADICLE_STATUS_OK) {
      status = radicle_c_detail::copy_out_bytes(std::span<const std::byte>(packed), &made.files, &made.files_size, k_bytes_messages);
    }
    if (status == RADICLE_STATUS_OK) {
      status = put_report({{"ok", true}, {"glb_size", exported.glb.size()}, {"files", std::move(listed)}, {"warnings", exported.warnings}},
                          &made.report, &made.report_size);
    }
    if (status != RADICLE_STATUS_OK) {
      radicle_free_bytes(made.glb);
      radicle_free_bytes(made.files);
      return status;
    }
    *out = made;
    return status;
  });
}

radicle_status radicle_nif_gltf_import(const uint8_t* gltf, size_t gltf_size, const uint8_t* skeleton, size_t skeleton_size,
                                       const char* options_json, uint8_t** out_bytes, size_t* out_size) {
  radicle_c_detail::clear_error();
  zero(out_bytes, out_size);
  if (!gltf || gltf_size == 0 || !out_bytes || !out_size || (skeleton_size != 0 && !skeleton)) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "gltf, out_bytes and out_size are required");
  }
  return guarded("unknown exception while importing a glTF", [&] {
    const auto request = parse_request(options_json);
    nif::ImportOptions options;
    options.material = text_field(request, "material");
    options.tex_diffuse = text_field(request, "tex_diffuse");
    options.tex_normal = text_field(request, "tex_normal");
    const auto collision = text_field(request, "collision");
    if (collision == "box") {
      options.box_collision = true;
    } else if (!collision.empty() && collision != "none") {
      throw std::invalid_argument("glTF import supports collision 'none' or 'box' only");
    }
    const auto skeleton_bytes = radicle_c_detail::as_bytes(skeleton, skeleton_size);
    options.skeleton.assign(skeleton_bytes.begin(), skeleton_bytes.end());
    const auto bytes = nif::import_gltf(radicle_c_detail::as_bytes(gltf, gltf_size), options, loader_in(path_field(request, "base_dir")));
    return radicle_c_detail::copy_out_bytes(std::span<const std::byte>(bytes), out_bytes, out_size, k_bytes_messages);
  });
}

radicle_status radicle_nif_import_obj_file_options(const char* obj_path, const char* options_json,
                                                   uint8_t** out_bytes, size_t* out_size) {
  radicle_c_detail::clear_error();
  zero(out_bytes, out_size);
  if (!obj_path || !*obj_path || !out_bytes || !out_size) {
    return radicle_c_detail::fail(RADICLE_STATUS_INVALID_ARGUMENT, "obj_path, out_bytes and out_size are required");
  }
  return guarded("unknown exception while importing an OBJ", [&] {
    const auto request = parse_request(options_json);
    nif::ImportOptions options;
    options.material = text_field(request, "material");
    options.tex_diffuse = text_field(request, "tex_diffuse");
    options.tex_normal = text_field(request, "tex_normal");
    const auto collision = text_field(request, "collision");
    if (collision == "box") {
      options.box_collision = true;
    } else if (collision == "hull") {
      options.hull_collision = true;
    } else if (collision == "mesh") {
      options.mesh_collision = true;
    } else if (!collision.empty() && collision != "none") {
      throw std::invalid_argument("collision must be none, box, hull or mesh");
    }
    options.body_mass = number_field(request, "mass").value_or(0.0f);
    options.from_blender = flag_field(request, "from_blender");
    const auto bytes = nif::import_obj_file(radicle_c_detail::utf8_path(obj_path), options);
    return radicle_c_detail::copy_out_bytes(std::span<const std::byte>(bytes), out_bytes, out_size, k_bytes_messages);
  });
}

}  // extern "C"
