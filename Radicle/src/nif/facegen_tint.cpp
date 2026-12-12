#include "fo4/forms/facegen_export.hpp"

#include "fo4/nif/nif.hpp"
#include "fo4/nif/shape/facegen_shape.hpp"
#include "fo4/plugin_core/container.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"
#include "fo4/texture/dds.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <limits>
#include <optional>
#include <stdexcept>

namespace fo4::forms {
namespace {

constexpr int k_color_size = 1024;
constexpr int k_spec_size = 512;
constexpr std::uint8_t k_dxgi_bc1 = 71;
constexpr std::uint8_t k_dxgi_bc5 = 83;
constexpr std::uint32_t k_part_head = 1;
constexpr std::uint16_t k_slot_skin_tone = 12;
constexpr std::uint16_t k_slot_scars = 21;
constexpr std::uint16_t k_slot_face_detail = 22;
constexpr float k_axis_fit_limit = 0.25f;
constexpr std::size_t k_fit_stride = 7;
constexpr float k_opposite_normals = -0.99f;

struct Image {
  int size{0};
  std::vector<float> px;
};

std::string detail_normal_path(std::string path) {
  const std::string suffix = "_d.dds";
  if (path.size() < suffix.size()) return path;
  const auto tail = path.size() - suffix.size();
  for (std::size_t i = 0; i < suffix.size(); ++i) {
    if (std::tolower(static_cast<unsigned char>(path[tail + i])) != suffix[i]) return path;
  }
  path[tail + 1] = 'n';
  return path;
}

Image load_image(const FaceGenAssetReader& read, const std::string& path, int size) {
  const auto bytes = read(path);
  if (!bytes) throw FaceGenExportError("texture " + path + " was not found");
  std::uint32_t w = 0;
  std::uint32_t h = 0;
  const auto rgba = texture::decode_dds_rgba(
      std::span<const std::uint8_t>(reinterpret_cast<const std::uint8_t*>(bytes->data()), bytes->size()), 0, false, w, h);
  if (w == 0 || h == 0) throw FaceGenExportError("texture " + path + " is empty");
  Image out;
  out.size = size;
  out.px.resize(static_cast<std::size_t>(size) * size * 4);
  for (int y = 0; y < size; ++y) {
    const float fy = std::max(0.0f, (y + 0.5f) * static_cast<float>(h) / size - 0.5f);
    const auto y0 = std::min<std::uint32_t>(h - 1, static_cast<std::uint32_t>(fy));
    const auto y1 = std::min<std::uint32_t>(h - 1, y0 + 1);
    const float ty = fy - static_cast<float>(y0);
    for (int x = 0; x < size; ++x) {
      const float fx = std::max(0.0f, (x + 0.5f) * static_cast<float>(w) / size - 0.5f);
      const auto x0 = std::min<std::uint32_t>(w - 1, static_cast<std::uint32_t>(fx));
      const auto x1 = std::min<std::uint32_t>(w - 1, x0 + 1);
      const float tx = fx - static_cast<float>(x0);
      for (int c = 0; c < 4; ++c) {
        const auto at = [&](std::uint32_t px, std::uint32_t py) {
          return static_cast<float>(rgba[(static_cast<std::size_t>(py) * w + px) * 4 + c]) / 255.0f;
        };
        const float top = at(x0, y0) + (at(x1, y0) - at(x0, y0)) * tx;
        const float bottom = at(x0, y1) + (at(x1, y1) - at(x0, y1)) * tx;
        out.px[(static_cast<std::size_t>(y) * size + x) * 4 + c] = top + (bottom - top) * ty;
      }
    }
  }
  return out;
}

float blend_channel(std::uint32_t op, float base, float color) {
  switch (op) {
    case 1: return base * color;
    case 2: return base < 0.5f ? 2.0f * base * color : 1.0f - 2.0f * (1.0f - base) * (1.0f - color);
    case 3: return color <= 0.5f ? base - (1.0f - 2.0f * color) * base * (1.0f - base) : base + (2.0f * color - 1.0f) * (std::sqrt(base) - base);
    case 4: return color < 0.5f ? 2.0f * base * color : 1.0f - 2.0f * (1.0f - base) * (1.0f - color);
    default: return color;
  }
}

std::uint8_t to_byte(float v) {
  return static_cast<std::uint8_t>(std::lround(std::clamp(v, 0.0f, 1.0f) * 255.0f));
}

struct AxisFit {
  std::size_t red{0};
  std::size_t green{1};
  float red_sign{1.0f};
  float green_sign{1.0f};
  float error{std::numeric_limits<float>::infinity()};
};

AxisFit fit_normal_axes(const Image& normal, const nif::MorphNormalField& field) {
  AxisFit best;
  for (std::size_t red = 0; red < 3; ++red) {
    for (std::size_t green = 0; green < 3; ++green) {
      if (green == red) continue;
      for (const float red_sign : {1.0f, -1.0f}) {
        for (const float green_sign : {1.0f, -1.0f}) {
          float sum = 0.0f;
          std::size_t count = 0;
          for (std::size_t t = 0; t * 3 < field.base.size(); t += k_fit_stride) {
            const float* n = &field.base[t * 3];
            if (n[0] == 0.0f && n[1] == 0.0f && n[2] == 0.0f) continue;
            sum += std::abs(normal.px[t * 4] * 2.0f - 1.0f - red_sign * n[red]) +
                   std::abs(normal.px[t * 4 + 1] * 2.0f - 1.0f - green_sign * n[green]);
            ++count;
          }
          const float error = count == 0 ? std::numeric_limits<float>::infinity() : sum / (2.0f * static_cast<float>(count));
          if (error < best.error) best = {red, green, red_sign, green_sign, error};
        }
      }
    }
  }
  return best;
}

std::array<float, 3> cross3(const float* a, const std::array<float, 3>& b) {
  return {a[1] * b[2] - a[2] * b[1], a[2] * b[0] - a[0] * b[2], a[0] * b[1] - a[1] * b[0]};
}

void turn_normal_map(Image& normal, const FaceGenHeadMorph& morph, std::vector<std::string>& notes) {
  nif::MorphNormalField field;
  try {
    field = nif::rasterize_morph_normals(morph.base_positions, morph.morphed_positions, morph.uvs, morph.tris, normal.size);
  } catch (const std::invalid_argument& error) {
    notes.push_back(std::string("the normal map was not turned to the morphed head: ") + error.what());
    return;
  }
  const auto fit = fit_normal_axes(normal, field);
  if (!(fit.error <= k_axis_fit_limit)) {
    notes.push_back("the normal map was not turned to the morphed head: no pair of model axes matches its red and green channels");
    return;
  }
  const std::size_t third = 3 - fit.red - fit.green;
  for (std::size_t t = 0; t * 3 < field.base.size(); ++t) {
    const float* b = &field.base[t * 3];
    const float* m = &field.morphed[t * 3];
    if (b[0] == 0.0f && b[1] == 0.0f && b[2] == 0.0f) continue;
    const float c = b[0] * m[0] + b[1] * m[1] + b[2] * m[2];
    if (c < k_opposite_normals) continue;
    std::array<float, 3> texel{};
    texel[fit.red] = fit.red_sign * (normal.px[t * 4] * 2.0f - 1.0f);
    texel[fit.green] = fit.green_sign * (normal.px[t * 4 + 1] * 2.0f - 1.0f);
    const float rest = 1.0f - texel[fit.red] * texel[fit.red] - texel[fit.green] * texel[fit.green];
    texel[third] = std::copysign(std::sqrt(std::max(0.0f, rest)), b[third]);
    const std::array<float, 3> axis{b[1] * m[2] - b[2] * m[1], b[2] * m[0] - b[0] * m[2], b[0] * m[1] - b[1] * m[0]};
    const auto once = cross3(axis.data(), texel);
    const auto twice = cross3(axis.data(), once);
    std::array<float, 3> turned{};
    for (std::size_t k = 0; k < 3; ++k) turned[k] = texel[k] + once[k] + twice[k] / (1.0f + c);
    normal.px[t * 4] = std::clamp((fit.red_sign * turned[fit.red] + 1.0f) * 0.5f, 0.0f, 1.0f);
    normal.px[t * 4 + 1] = std::clamp((fit.green_sign * turned[fit.green] + 1.0f) * 0.5f, 0.0f, 1.0f);
  }
}

std::vector<std::byte> dds_with_mips(const Image& image, std::uint8_t dxgi, bool opaque_blue_zero) {
  const auto format = texture::lookup_format(dxgi);
  if (!format) throw FaceGenExportError("no DDS layout for the face texture format");
  texture::DdsInfo info;
  info.width = image.size;
  info.height = image.size;
  info.array_size = 1;
  info.depth = 1;
  info.mip_count = 1;
  for (int side = image.size; side > 1; side >>= 1) ++info.mip_count;
  info.format = *format;
  auto out = texture::build_dds_header(info);

  std::vector<std::uint8_t> level(image.px.size());
  for (std::size_t i = 0; i < level.size(); ++i) level[i] = to_byte(image.px[i]);
  if (opaque_blue_zero) {
    for (std::size_t i = 0; i < level.size(); i += 4) {
      level[i + 2] = 0;
      level[i + 3] = 255;
    }
  }
  int side = image.size;
  for (int mip = 0; mip < info.mip_count; ++mip) {
    const auto blocks = dxgi == k_dxgi_bc1 ? texture::encode_bc1(level, side, side) : texture::encode_bc5(level, side, side);
    out.insert(out.end(), blocks.begin(), blocks.end());
    const int next = std::max(1, side / 2);
    std::vector<std::uint8_t> smaller(static_cast<std::size_t>(next) * next * 4);
    for (int y = 0; y < next; ++y) {
      for (int x = 0; x < next; ++x) {
        for (int c = 0; c < 4; ++c) {
          int sum = 0;
          for (int dy = 0; dy < 2; ++dy) {
            for (int dx = 0; dx < 2; ++dx) {
              const int sx = std::min(side - 1, x * 2 + dx);
              const int sy = std::min(side - 1, y * 2 + dy);
              sum += level[(static_cast<std::size_t>(sy) * side + sx) * 4 + c];
            }
          }
          smaller[(static_cast<std::size_t>(y) * next + x) * 4 + c] = static_cast<std::uint8_t>((sum + 2) / 4);
        }
      }
    }
    level = std::move(smaller);
    side = next;
  }
  const auto* bytes = reinterpret_cast<const std::byte*>(out.data());
  return std::vector<std::byte>(bytes, bytes + out.size());
}

}

FaceGenBaseTextures facegen_base_textures(const env::Environment& environment, const NpcFaceGen& data,
                                          const FaceGenAssetReader& read) {
  const HeadPart* head = nullptr;
  for (const auto& part : data.head_parts) {
    if (part.part_type == k_part_head && !part.model_entry.empty()) {
      head = &part;
      break;
    }
  }
  if (head == nullptr) throw FaceGenExportError("the NPC has no head part with a model");

  FaceGenBaseTextures out;
  if (head->texture_set) {
    if (const auto* ref = environment.winner(*head->texture_set)) {
      for (const auto& sub : ref->record->subrecords) {
        const auto name = sub.signature.to_string();
        if (name == "TX00") out.diffuse = npc_visual_texture_entry(zstring_lossy(sub.data));
        else if (name == "TX01") out.normal = npc_visual_texture_entry(zstring_lossy(sub.data));
        else if (name == "TX07") out.specular = npc_visual_texture_entry(zstring_lossy(sub.data));
      }
    }
  }
  if (out.diffuse.empty() || out.normal.empty() || out.specular.empty()) {
    const auto bytes = read(head->model_entry);
    if (bytes) {
      const auto shapes = nif::read_shapes(nif::read_nif(*bytes));
      if (!shapes.empty()) {
        const auto& shape = shapes.front();
        const auto slot = [&](std::size_t i) {
          return shape.textures.size() > i ? npc_visual_texture_entry(shape.textures[i]) : std::string();
        };
        if (out.diffuse.empty()) out.diffuse = slot(0);
        if (out.normal.empty()) out.normal = slot(1);
        if (out.specular.empty()) out.specular = slot(7);
      }
    }
  }
  if (out.diffuse.empty() || out.normal.empty() || out.specular.empty()) {
    throw FaceGenExportError("the head part has no diffuse, normal and smooth spec textures to start from");
  }
  return out;
}

FaceGenExport build_facegen_textures(const NpcFaceGen& data, const FaceGenAssetReader& read,
                                     const FaceGenBaseTextures& base, std::string_view texture_stem,
                                     const FaceGenHeadMorph* head_morph) {
  FaceGenExport out;
  auto diffuse = load_image(read, base.diffuse, k_color_size);
  auto normal = load_image(read, base.normal, k_color_size);
  const bool has_skin_layer = std::any_of(data.tint_layers.begin(), data.tint_layers.end(),
                                          [](const NpcTintLayer& layer) { return layer.data_type == 1 && layer.slot == k_slot_skin_tone; });
  if (data.skin_tint && !has_skin_layer) {
    const float alpha = std::clamp((*data.skin_tint)[3], 0.0f, 1.0f);
    for (std::size_t i = 0; i < diffuse.px.size(); i += 4) {
      for (int c = 0; c < 3; ++c) {
        const float mixed = blend_channel(3, diffuse.px[i + c], std::clamp((*data.skin_tint)[c], 0.0f, 1.0f));
        diffuse.px[i + c] += (mixed - diffuse.px[i + c]) * alpha;
      }
    }
  }

  for (const auto& layer : data.tint_layers) {
    const std::string label = "tint layer " + std::to_string(layer.index);
    if (layer.mask_texture.empty()) {
      out.notes.push_back(label + " skipped, the race gives it no texture");
      continue;
    }
    const float amount = std::clamp(static_cast<float>(layer.value) / 100.0f, 0.0f, 1.0f);
    if (amount == 0.0f) continue;
    const bool colored = layer.data_type == 1;
    if (!colored && layer.data_type != 2) {
      out.notes.push_back(label + " skipped, unknown layer type " + std::to_string(layer.data_type));
      continue;
    }
    if (colored && !layer.has_color) {
      out.notes.push_back(label + " skipped, it has no colour");
      continue;
    }
    const bool unmasked = colored && layer.slot == k_slot_skin_tone;
    Image mask;
    try {
      mask = load_image(read, layer.mask_texture, k_color_size);
    } catch (const FaceGenExportError& error) {
      out.notes.push_back(label + " skipped, " + error.what());
      continue;
    }
    for (std::size_t i = 0; i < diffuse.px.size(); i += 4) {
      const float alpha = amount * (unmasked ? 1.0f : colored ? mask.px[i] : mask.px[i + 3]);
      if (alpha <= 0.0f) continue;
      for (int c = 0; c < 3; ++c) {
        const float color = colored ? static_cast<float>(layer.color[c]) / 255.0f : mask.px[i + c];
        const float mixed = blend_channel(layer.blend_op, diffuse.px[i + c], color);
        diffuse.px[i + c] += (mixed - diffuse.px[i + c]) * alpha;
      }
    }
    if (!colored && (layer.slot == k_slot_scars || layer.slot == k_slot_face_detail)) {
      std::optional<Image> detail;
      const auto detail_path = detail_normal_path(layer.mask_texture);
      if (read(detail_path)) detail = load_image(read, detail_path, k_color_size);
      for (std::size_t i = 0; i < normal.px.size(); i += 4) {
        const float alpha = amount * mask.px[i + 3];
        if (alpha <= 0.0f) continue;
        for (int c = 0; c < 2; ++c) {
          const float target = detail ? detail->px[i + c] : 0.5f;
          normal.px[i + c] += (target - normal.px[i + c]) * alpha;
        }
      }
    }
  }

  if (head_morph != nullptr) turn_normal_map(normal, *head_morph, out.notes);
  const std::string stem(texture_stem);
  out.files.push_back({stem + "_d.dds", dds_with_mips(diffuse, k_dxgi_bc1, false)});
  out.files.push_back({stem + "_msn.dds", dds_with_mips(normal, k_dxgi_bc1, true)});
  out.files.push_back({stem + "_s.dds", dds_with_mips(load_image(read, base.specular, k_spec_size), k_dxgi_bc5, false)});
  out.notes.push_back("tint textures are an approximation: the head diffuse times the skin tint with each tint layer blended on, "
                      "and the model space normal map is the head normal map with the scar and face detail layers blended in and turned by the morph, not a fresh bake");
  return out;
}

}  // namespace fo4::forms
