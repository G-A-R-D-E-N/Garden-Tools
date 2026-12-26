#include "gltf_read.hpp"
#include "gltf_frame.hpp"
#include "gltf_internal.hpp"
#include "fo4/archive/assets.hpp"
#include "fo4/material/material_file.hpp"
#include "fo4/nif/shader.hpp"
#include "fo4/texture/dds.hpp"
#include "fo4/texture/png.hpp"

#include <algorithm>
#include <bit>
#include <cctype>
#include <cmath>
#include <exception>

// --- gltf_read.cpp ---
namespace fo4::nif::gltf_detail {
namespace {

constexpr std::uint32_t k_glb_magic = 0x46546C67U;
constexpr std::uint32_t k_glb_version = 2;
constexpr std::uint32_t k_json_chunk = 0x4E4F534AU;
constexpr std::uint32_t k_bin_chunk = 0x004E4942U;
constexpr std::uint32_t k_i8 = 5120;
constexpr std::uint32_t k_u8 = 5121;
constexpr std::uint32_t k_i16 = 5122;
constexpr std::uint32_t k_u16 = 5123;
constexpr std::uint32_t k_u32 = 5125;
constexpr std::uint32_t k_f32 = gltf::k_float_component;

std::uint32_t read_u32(std::span<const std::byte> bytes, std::size_t at) {
  if (at + 4 > bytes.size()) throw std::runtime_error("glTF binary container is truncated");
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) value |= std::to_integer<std::uint32_t>(bytes[at + i]) << (8U * i);
  return value;
}

int hex_value(char ch) {
  if (ch >= '0' && ch <= '9') return ch - '0';
  if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
  if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
  return -1;
}

int base64_value(char ch) {
  if (ch >= 'A' && ch <= 'Z') return ch - 'A';
  if (ch >= 'a' && ch <= 'z') return ch - 'a' + 26;
  if (ch >= '0' && ch <= '9') return ch - '0' + 52;
  if (ch == '+') return 62;
  if (ch == '/') return 63;
  return -1;
}

std::vector<std::byte> decode_base64(std::string_view text) {
  std::vector<std::byte> out;
  std::uint32_t buffer = 0;
  int bits = 0;
  for (const char ch : text) {
    if (ch == '=') break;
    if (ch == ' ' || ch == '\n' || ch == '\r' || ch == '\t') continue;
    const int value = base64_value(ch);
    if (value < 0) throw std::runtime_error("glTF data URI is not valid base64");
    buffer = (buffer << 6U) | static_cast<std::uint32_t>(value);
    bits += 6;
    if (bits >= 8) {
      bits -= 8;
      out.push_back(static_cast<std::byte>((buffer >> static_cast<std::uint32_t>(bits)) & 0xFFU));
    }
  }
  return out;
}

bool climbs_out(std::string_view path) {
  std::size_t start = 0;
  while (true) {
    const auto end = path.find_first_of("/\\", start);
    if (path.substr(start, end - start) == "..") return true;
    if (end == std::string_view::npos) return false;
    start = end + 1;
  }
}

std::vector<std::byte> load_buffer(std::string_view uri, const GltfUriLoader& load_uri) {
  if (uri.starts_with("data:")) {
    const auto comma = uri.find(',');
    if (comma == std::string_view::npos || uri.substr(0, comma).find(";base64") == std::string_view::npos) {
      throw std::runtime_error("glTF data URI must be base64");
    }
    return decode_base64(uri.substr(comma + 1));
  }
  if (!load_uri) {
    throw std::runtime_error("glTF buffer '" + std::string(uri) +
                             "' is an external file; import the .gltf from its own path so it can be read");
  }
  const auto path = decode_uri(uri);
  if (climbs_out(path)) {
    throw std::runtime_error("glTF buffer '" + std::string(uri) +
                             "' climbs out of its folder with '..'; move the buffer under the .gltf folder");
  }
  return load_uri(path);
}

std::size_t components_of(std::string_view type) {
  if (type == "SCALAR") return 1;
  if (type == "VEC2") return 2;
  if (type == "VEC3") return 3;
  if (type == "VEC4") return 4;
  if (type == "MAT4") return 16;
  throw std::runtime_error("glTF accessor type " + std::string(type) + " is not supported");
}

std::size_t width_of(std::uint32_t component) {
  switch (component) {
    case k_i8:
    case k_u8:
      return 1;
    case k_i16:
    case k_u16:
      return 2;
    case k_u32:
    case k_f32:
      return 4;
    default:
      throw std::runtime_error("glTF component type " + std::to_string(component) + " is not supported");
  }
}

double component_value(const std::vector<std::byte>& buffer, std::size_t at, std::uint32_t component, bool normalized) {
  const auto width = width_of(component);
  std::uint32_t bits = 0;
  for (std::size_t i = 0; i < width; ++i) bits |= std::to_integer<std::uint32_t>(buffer[at + i]) << (8U * i);
  switch (component) {
    case k_f32:
      return std::bit_cast<float>(bits);
    case k_u8:
      return normalized ? bits / 255.0 : static_cast<double>(bits);
    case k_u16:
      return normalized ? bits / 65535.0 : static_cast<double>(bits);
    case k_u32:
      return normalized ? bits / 4294967295.0 : static_cast<double>(bits);
    case k_i8: {
      const auto value = static_cast<std::int8_t>(bits & 0xFFU);
      return normalized ? std::max(value / 127.0, -1.0) : static_cast<double>(value);
    }
    case k_i16: {
      const auto value = static_cast<std::int16_t>(bits & 0xFFFFU);
      return normalized ? std::max(value / 32767.0, -1.0) : static_cast<double>(value);
    }
    default:
      throw std::runtime_error("glTF component type " + std::to_string(component) + " is not supported");
  }
}

}

Document open_document(std::span<const std::byte> bytes, const GltfUriLoader& load_uri) {
  Document doc;
  std::vector<std::byte> bin;
  bool has_bin = false;
  if (bytes.size() >= 4 && read_u32(bytes, 0) == k_glb_magic) {
    if (bytes.size() < 20 || read_u32(bytes, 4) != k_glb_version || read_u32(bytes, 8) != bytes.size() ||
        read_u32(bytes, 16) != k_json_chunk) {
      throw std::runtime_error("glTF binary must be version 2 with a JSON chunk first and a matching length");
    }
    const auto json_length = static_cast<std::size_t>(read_u32(bytes, 12));
    if (20 + json_length > bytes.size()) throw std::runtime_error("glTF JSON chunk runs past the end of the file");
    const auto text = bytes.subspan(20, json_length);
    doc.json = nlohmann::json::parse(std::string_view(reinterpret_cast<const char*>(text.data()), text.size()));
    const std::size_t at = 20 + json_length;
    if (at < bytes.size()) {
      const auto length = static_cast<std::size_t>(read_u32(bytes, at));
      if (read_u32(bytes, at + 4) != k_bin_chunk || at + 8 + length > bytes.size()) {
        throw std::runtime_error("glTF binary's second chunk is not a complete BIN chunk");
      }
      const auto chunk = bytes.subspan(at + 8, length);
      bin.assign(chunk.begin(), chunk.end());
      has_bin = true;
    }
  } else {
    doc.json = nlohmann::json::parse(std::string_view(reinterpret_cast<const char*>(bytes.data()), bytes.size()));
  }
  const auto required = doc.json.value("extensionsRequired", nlohmann::json::array());
  if (!required.empty()) {
    throw std::runtime_error("glTF requires extension " + required.front().get<std::string>() +
                             ", which the importer does not support");
  }
  const auto buffers = doc.json.value("buffers", nlohmann::json::array());
  for (std::size_t i = 0; i < buffers.size(); ++i) {
    if (buffers[i].contains("uri")) {
      doc.buffers.push_back(load_buffer(buffers[i].at("uri").get<std::string>(), load_uri));
    } else if (i == 0 && has_bin) {
      doc.buffers.push_back(std::move(bin));
    } else {
      throw std::runtime_error("glTF buffer " + std::to_string(i) + " has no URI and is not the GLB binary chunk");
    }
  }
  return doc;
}

const nlohmann::json& element(const nlohmann::json& json, std::string_view array, std::size_t index) {
  const auto key = std::string(array);
  const auto found = json.find(key);
  if (found == json.end() || !found->is_array() || index >= found->size()) {
    throw std::runtime_error("glTF " + key + " index " + std::to_string(index) + " does not exist");
  }
  return (*found)[index];
}

std::string accessor_type(const Document& doc, std::size_t accessor) {
  return element(doc.json, "accessors", accessor).at("type").get<std::string>();
}

std::vector<double> read_accessor(const Document& doc, std::size_t index, std::string_view type) {
  const auto& accessor = element(doc.json, "accessors", index);
  const auto label = "glTF accessor " + std::to_string(index);
  if (accessor.contains("sparse")) throw std::runtime_error(label + " uses sparse storage, which is not supported");
  const auto actual = accessor.at("type").get<std::string>();
  if (actual != type) throw std::runtime_error(label + " is " + actual + ", expected " + std::string(type));
  const auto components = components_of(actual);
  const auto component = accessor.at("componentType").get<std::uint32_t>();
  const auto width = width_of(component);
  const auto count = accessor.at("count").get<std::size_t>();
  if (count == 0) return {};
  if (!accessor.contains("bufferView")) {
    // No backing data: the zero-filled result must stay within a decoded-size budget (16M values).
    constexpr std::size_t k_max_zero_values = std::size_t{1} << 24;
    if (count > k_max_zero_values / components) throw std::runtime_error(label + " declares too many elements");
    return std::vector<double>(count * components, 0.0);
  }

  const auto& view = element(doc.json, "bufferViews", accessor.at("bufferView").get<std::size_t>());
  const auto buffer_index = view.at("buffer").get<std::size_t>();
  if (buffer_index >= doc.buffers.size()) throw std::runtime_error(label + " reads a buffer that does not exist");
  const auto& buffer = doc.buffers[buffer_index];
  const auto view_offset = view.value("byteOffset", std::size_t{0});
  const auto view_length = view.at("byteLength").get<std::size_t>();
  if (view_offset > buffer.size() || view_length > buffer.size() - view_offset) {
    throw std::runtime_error(label + " names a buffer view past the end of its buffer");
  }
  const auto accessor_offset = accessor.value("byteOffset", std::size_t{0});
  const std::size_t element_bytes = components * width;
  const auto stride = view.value("byteStride", element_bytes);
  if (stride < element_bytes) throw std::runtime_error(label + " has a byte stride smaller than its element");
  const auto span = static_cast<std::size_t>(count - 1) * stride + element_bytes;
  if (accessor_offset > view_length || span > view_length - accessor_offset) {
    throw std::runtime_error(label + " runs past the end of its buffer view");
  }
  const auto base = view_offset + accessor_offset;
  if (base > buffer.size() || buffer.size() - base < element_bytes ||
      (count - 1) > (buffer.size() - base - element_bytes) / stride) {
    throw std::runtime_error(label + " runs past the end of its buffer");
  }
  std::vector<double> values(count * components, 0.0);
  const bool normalized = accessor.value("normalized", false);
  for (std::size_t i = 0; i < count; ++i) {
    for (std::size_t c = 0; c < components; ++c) {
      const auto value = component_value(buffer, base + i * stride + c * width, component, normalized);
      if (!std::isfinite(value)) throw std::runtime_error(label + " holds a non-finite value");
      values[i * components + c] = value;
    }
  }
  return values;
}

std::string decode_uri(std::string_view uri) {
  std::string out;
  for (std::size_t i = 0; i < uri.size(); ++i) {
    if (uri[i] == '%' && i + 2 < uri.size() && hex_value(uri[i + 1]) >= 0 && hex_value(uri[i + 2]) >= 0) {
      out.push_back(static_cast<char>(hex_value(uri[i + 1]) * 16 + hex_value(uri[i + 2])));
      i += 2;
    } else {
      out.push_back(uri[i]);
    }
  }
  return out;
}

}

// --- gltf_frame.cpp ---
namespace fo4::nif::gltf_detail {
namespace {

constexpr double k_metres_per_nif_unit = 0.0142875;
constexpr double k_tolerance = 1e-4;
constexpr std::array<double, 9> k_gltf_to_nif_axes{1.0, 0.0, 0.0, 0.0, 0.0, -1.0, 0.0, 1.0, 0.0};

double axis(std::size_t row, std::size_t col) { return k_gltf_to_nif_axes[row * 3 + col]; }

double column_length(const Matrix& m, std::size_t col) {
  return std::sqrt(m[col * 4] * m[col * 4] + m[col * 4 + 1] * m[col * 4 + 1] + m[col * 4 + 2] * m[col * 4 + 2]);
}

double column_dot(const Matrix& m, std::size_t a, std::size_t b) {
  return m[a * 4] * m[b * 4] + m[a * 4 + 1] * m[b * 4 + 1] + m[a * 4 + 2] * m[b * 4 + 2];
}

std::vector<double> numbers(const nlohmann::json& node, const char* key, std::size_t count,
                            std::vector<double> fallback) {
  if (!node.contains(key)) return fallback;
  auto values = node.at(key).get<std::vector<double>>();
  if (values.size() != count) throw std::runtime_error(std::string("glTF ") + key + " must have " + std::to_string(count) + " numbers");
  return values;
}

}

Matrix multiply(const Matrix& a, const Matrix& b) {
  Matrix out{};
  for (std::size_t col = 0; col < 4; ++col) {
    for (std::size_t row = 0; row < 4; ++row) {
      for (std::size_t k = 0; k < 4; ++k) out[col * 4 + row] += a[k * 4 + row] * b[col * 4 + k];
    }
  }
  return out;
}

Vec3 apply(const Matrix& m, const Vec3& p) {
  Vec3 out{};
  for (std::size_t row = 0; row < 3; ++row) {
    out[row] = static_cast<float>(m[row] * p[0] + m[4 + row] * p[1] + m[8 + row] * p[2] + m[12 + row]);
  }
  return out;
}

Matrix node_matrix(const nlohmann::json& node) {
  if (node.contains("matrix")) {
    const auto values = numbers(node, "matrix", 16, {});
    Matrix m{};
    std::copy(values.begin(), values.end(), m.begin());
    return m;
  }
  const auto t = numbers(node, "translation", 3, {0.0, 0.0, 0.0});
  const auto q = numbers(node, "rotation", 4, {0.0, 0.0, 0.0, 1.0});
  const auto s = numbers(node, "scale", 3, {1.0, 1.0, 1.0});
  const double x = q[0];
  const double y = q[1];
  const double z = q[2];
  const double w = q[3];
  const std::array<std::array<double, 3>, 3> rotation{{
      {1.0 - 2.0 * (y * y + z * z), 2.0 * (x * y + w * z), 2.0 * (x * z - w * y)},
      {2.0 * (x * y - w * z), 1.0 - 2.0 * (x * x + z * z), 2.0 * (y * z + w * x)},
      {2.0 * (x * z + w * y), 2.0 * (y * z - w * x), 1.0 - 2.0 * (x * x + y * y)},
  }};
  Matrix m{};
  for (std::size_t col = 0; col < 3; ++col) {
    for (std::size_t row = 0; row < 3; ++row) m[col * 4 + row] = rotation[col][row] * s[col];
    m[12 + col] = t[col];
  }
  m[15] = 1.0;
  return m;
}

Matrix Frame::conjugate(const Matrix& m) const {
  if (nif_units) return m;
  Matrix out = m;
  const double metres = k_metres_per_nif_unit;
  for (std::size_t row = 0; row < 3; ++row) {
    for (std::size_t col = 0; col < 3; ++col) {
      double value = 0.0;
      for (std::size_t i = 0; i < 3; ++i) {
        for (std::size_t j = 0; j < 3; ++j) value += axis(row, i) * m[j * 4 + i] * axis(col, j);
      }
      out[col * 4 + row] = value;
    }
    double translation = 0.0;
    for (std::size_t i = 0; i < 3; ++i) translation += axis(row, i) * m[12 + i];
    out[12 + row] = translation / metres;
  }
  return out;
}

Vec3 Frame::point(const Vec3& p) const {
  if (nif_units) return p;
  Vec3 out{};
  for (std::size_t row = 0; row < 3; ++row) {
    double value = 0.0;
    for (std::size_t i = 0; i < 3; ++i) value += axis(row, i) * p[i];
    out[row] = static_cast<float>(value / k_metres_per_nif_unit);
  }
  return out;
}

Vec3 Frame::direction(const Vec3& d) const {
  if (nif_units) return d;
  Vec3 out{};
  for (std::size_t row = 0; row < 3; ++row) {
    double value = 0.0;
    for (std::size_t i = 0; i < 3; ++i) value += axis(row, i) * d[i];
    out[row] = static_cast<float>(value);
  }
  return out;
}

Transform Frame::transform(const Matrix& m, const std::string& what) const {
  const auto c = conjugate(m);
  for (const double value : c) {
    if (!std::isfinite(value)) throw std::runtime_error("glTF " + what + " has a non-finite transform");
  }
  const double scale = column_length(c, 0);
  if (scale <= 0.0) throw std::runtime_error("glTF " + what + " has a zero scale, which a NIF transform cannot hold");
  for (std::size_t col = 1; col < 3; ++col) {
    if (std::fabs(column_length(c, col) - scale) > k_tolerance * scale) {
      throw std::runtime_error("glTF " + what + " has a non-uniform scale, which a NIF transform cannot hold");
    }
  }
  for (std::size_t a = 0; a < 3; ++a) {
    for (std::size_t b = a; b < 3; ++b) {
      const double expected = a == b ? scale * scale : 0.0;
      if (std::fabs(column_dot(c, a, b) - expected) > k_tolerance * scale * scale) {
        throw std::runtime_error("glTF " + what + " is sheared, which a NIF transform cannot hold");
      }
    }
  }
  const double determinant = c[0] * (c[5] * c[10] - c[9] * c[6]) - c[4] * (c[1] * c[10] - c[9] * c[2]) +
                             c[8] * (c[1] * c[6] - c[5] * c[2]);
  if (determinant <= 0.0) throw std::runtime_error("glTF " + what + " is mirrored, which a NIF transform cannot hold");

  Transform xf;
  for (std::size_t row = 0; row < 3; ++row) {
    xf.t[row] = static_cast<float>(c[12 + row]);
    for (std::size_t col = 0; col < 3; ++col) xf.r[row * 3 + col] = static_cast<float>(c[col * 4 + row] / scale);
  }
  xf.s = static_cast<float>(scale);
  return xf;
}

}

// --- gltf_binary.cpp ---
namespace fo4::nif::gltf {

std::size_t BinaryChunk::add_view(const std::vector<std::byte>& data) {
  while (bytes_.size() % 4 != 0)
    bytes_.push_back(std::byte{0});
  views_.push_back({{"buffer", 0}, {"byteOffset", bytes_.size()}, {"byteLength", data.size()}});
  bytes_.insert(bytes_.end(), data.begin(), data.end());
  return views_.size() - 1;
}

std::size_t BinaryChunk::add_accessor(const std::vector<std::byte>& data, std::uint32_t component, std::size_t count,
                                      std::string_view type, const nlohmann::json& bounds) {
  const auto view = add_view(data);
  accessors_.push_back(
      {{"bufferView", view}, {"componentType", component}, {"count", count}, {"type", std::string(type)}});
  accessors_.back().update(bounds);
  return accessors_.size() - 1;
}

void BinaryChunk::finish(nlohmann::json& document) {
  if (bytes_.empty())
    return;
  while (bytes_.size() % 4 != 0)
    bytes_.push_back(std::byte{0});
  nlohmann::json buffers = nlohmann::json::array();
  buffers.push_back({{"byteLength", bytes_.size()}});
  document["buffers"] = buffers;
  document["bufferViews"] = views_;
  document["accessors"] = accessors_;
}

}  // namespace fo4::nif::gltf

// --- gltf_material.cpp ---
namespace fo4::nif::gltf {
namespace {

constexpr std::size_t k_smooth_spec_slot = 7;
constexpr std::size_t k_effect_normal_slot = 3;
constexpr float k_alpha_levels = 255.0f;

struct Alpha {
  bool blend{false};
  bool test{false};
  std::uint8_t threshold{0};
};

struct Surface {
  std::string name;
  std::string diffuse;
  std::string normal;
  std::string spec;
  bool two_sided{false};
  float roughness{1.0f};
  Alpha alpha;
  bool has_alpha{false};
};

bool has_flag(const ShaderFlags& flags, std::string_view name) {
  const auto names = shader_flag_names(flags);
  return std::ranges::find(names, name) != names.end();
}

bool is_material_name(std::string_view name) {
  if (is_bgsm_path(name)) return true;
  if (name.size() < 5) return false;
  std::string tail(name.substr(name.size() - 5));
  std::ranges::transform(tail, tail.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return tail == ".bgem";
}

std::string slot(const std::vector<std::string>& textures, std::size_t index) {
  return index < textures.size() ? textures[index] : std::string{};
}

float unit(float value) { return std::clamp(value, 0.0f, 1.0f); }

void read_nif_surface(const NifFile& nif, const Shape& shape, Surface& surface) {
  if (shape.shader_ref >= 0) {
    const auto block = static_cast<std::uint32_t>(shape.shader_ref);
    const auto& type = nif.blocks().at(block).type;
    if (type == "BSLightingShaderProperty") {
      const auto shader = read_lighting_shader(nif, block);
      surface.name = shader.name;
      surface.diffuse = slot(shader.textures, 0);
      surface.normal = slot(shader.textures, 1);
      surface.spec = slot(shader.textures, k_smooth_spec_slot);
      surface.two_sided = has_flag(shader.flags, "Double_Sided");
      surface.roughness = 1.0f - unit(shader.smoothness);
    } else if (type == "BSEffectShaderProperty") {
      const auto effect = read_effect_shader(nif, block);
      surface.name = effect.name;
      surface.diffuse = effect.source_texture;
      surface.normal = slot(effect.textures, k_effect_normal_slot);
      surface.two_sided = has_flag(effect.flags, "Double_Sided");
    }
  }
  if (shape.alpha_ref >= 0 && static_cast<std::size_t>(shape.alpha_ref) < nif.blocks().size() &&
      nif.blocks()[static_cast<std::size_t>(shape.alpha_ref)].type == "NiAlphaProperty") {
    const auto property = read_alpha(nif, static_cast<std::uint32_t>(shape.alpha_ref));
    surface.alpha = {property.blend_enabled, property.test_enabled, property.threshold};
    surface.has_alpha = true;
  }
}

void apply_material_file(const material::MaterialFile& file, Surface& surface) {
  const bool bgem = file.format == material::MaterialFormat::bgem;
  const auto text_of = [&file](std::string_view field) {
    const auto value = material::get_field<std::string>(file, field);
    return value ? std::string(material::text(*value)) : std::string{};
  };
  surface.diffuse = text_of(bgem ? "BaseTexture" : "DiffuseTexture");
  surface.normal = text_of("NormalTexture");
  surface.spec = text_of(bgem ? "SpecularTexture" : "SmoothSpecTexture");
  surface.two_sided = surface.two_sided || material::get_field<bool>(file, "TwoSided").value_or(false);
  if (!bgem) {
    if (const auto smoothness = material::get_field<float>(file, "Smoothness")) surface.roughness = 1.0f - unit(*smoothness);
  }
  if (!surface.has_alpha) {
    surface.alpha.blend = material::get_field<std::uint8_t>(file, "AlphaBlendMode0").value_or(0) != 0;
    surface.alpha.test = material::get_field<bool>(file, "AlphaTest").value_or(false);
    surface.alpha.threshold = material::get_field<std::uint8_t>(file, "AlphaTestRef").value_or(0);
  }
}

void read_material_surface(const GltfOptions& options, Surface& surface, GltfExport& out) {
  if (!is_material_name(surface.name)) return;
  if (options.assets == nullptr) {
    out.warnings.push_back("material not read, no asset resolver: " + surface.name);
    return;
  }
  try {
    const auto location = options.assets->locate(surface.name);
    if (!location) {
      out.warnings.push_back("material not found, the NIF texture set is used: " + surface.name);
      return;
    }
    apply_material_file(material::read_material_file(options.assets->read(*location)), surface);
  } catch (const std::exception& error) {
    out.warnings.push_back("material not read, the NIF texture set is used: " + surface.name + " (" + error.what() + ")");
  }
}

nlohmann::json material_json(const Shape& shape, const Surface& surface, TextureTable& textures) {
  nlohmann::json material{{"name", shape.name}};
  nlohmann::json pbr{{"metallicFactor", 0.0}, {"roughnessFactor", surface.roughness}};
  if (const auto index = textures.add(surface.diffuse, false)) pbr["baseColorTexture"] = {{"index", *index}};
  material["pbrMetallicRoughness"] = std::move(pbr);
  if (const auto index = textures.add(surface.normal, true)) material["normalTexture"] = {{"index", *index}};

  nlohmann::json extras = nlohmann::json::object();
  if (!surface.name.empty()) extras["fo4Material"] = surface.name;
  if (!surface.diffuse.empty()) extras["fo4DiffuseTexture"] = surface.diffuse;
  if (!surface.normal.empty()) extras["fo4NormalTexture"] = surface.normal;
  if (const auto index = textures.add(surface.spec, false)) extras["fo4SmoothSpecTexture"] = {{"index", *index}};
  if (!extras.empty()) material["extras"] = std::move(extras);

  if (surface.alpha.blend) {
    material["alphaMode"] = "BLEND";
  } else if (surface.alpha.test) {
    material["alphaMode"] = "MASK";
    material["alphaCutoff"] = static_cast<float>(surface.alpha.threshold) / k_alpha_levels;
  }
  if (surface.two_sided) material["doubleSided"] = true;
  return material;
}

}

nlohmann::json shape_material(const NifFile& nif, const Shape& shape, const GltfOptions& options, TextureTable& textures,
                              GltfExport& out) {
  Surface surface;
  try {
    read_nif_surface(nif, shape, surface);
  } catch (const std::exception& error) {
    out.warnings.push_back("shader of " + shape.name + " not read: " + error.what());
    surface = Surface{};
  }
  read_material_surface(options, surface, out);
  return material_json(shape, surface, textures);
}

}

// --- gltf_textures.cpp ---
namespace fo4::nif::gltf {
namespace {

constexpr std::string_view k_dds_mime = "image/vnd-ms.dds";
constexpr std::string_view k_dds_extension = ".dds";
constexpr std::string_view k_textures_root = "textures/";

std::string_view embedded_mime(std::string_view path) {
  if (path.ends_with(k_dds_extension))
    return k_dds_mime;
  if (path.ends_with(".png"))
    return "image/png";
  if (path.ends_with(".jpg") || path.ends_with(".jpeg"))
    return "image/jpeg";
  return {};
}

std::string percent_encode(std::string_view path) {
  constexpr std::string_view hex = "0123456789ABCDEF";
  std::string out;
  for (const char ch : path) {
    const auto byte = static_cast<unsigned char>(ch);
    const bool plain = (byte >= 'a' && byte <= 'z') || (byte >= 'A' && byte <= 'Z') || (byte >= '0' && byte <= '9') ||
                       ch == '-' || ch == '.' || ch == '_' || ch == '~' || ch == '/';
    if (plain) {
      out.push_back(ch);
      continue;
    }
    out.push_back('%');
    out.push_back(hex[byte >> 4U]);
    out.push_back(hex[byte & 0xFU]);
  }
  return out;
}

std::span<const std::uint8_t> as_octets(const std::vector<std::byte>& bytes) {
  return {reinterpret_cast<const std::uint8_t*>(bytes.data()), bytes.size()};
}

std::vector<std::byte> to_bytes(const std::vector<std::uint8_t>& octets) {
  std::vector<std::byte> out;
  out.reserve(octets.size());
  for (const auto octet : octets) out.push_back(static_cast<std::byte>(octet));
  return out;
}

}

std::optional<std::size_t> TextureTable::add(std::string_view raw, bool normal) {
  if (raw.empty()) return std::nullopt;
  std::string path;
  try {
    path = archive::normalize_asset_path(raw);
    if (!path.starts_with(k_textures_root)) path.insert(0, k_textures_root);
  } catch (const archive::AssetPathError& error) {
    warn("texture path skipped: " + std::string(raw) + " (" + error.what() + ")");
    return std::nullopt;
  }
  const std::string key = path + (normal ? "\nbc5" : "\nplain");
  if (const auto found = index_.find(key); found != index_.end()) return found->second;
  const auto index = build(std::string(raw), path, normal);
  index_.emplace(key, index);
  return index;
}

std::optional<std::size_t> TextureTable::build(const std::string& raw, const std::string& path, bool normal) {
  nlohmann::json image;
  image["name"] = raw;
  image["extras"] = {{"fo4Path", raw}};
  if (options_.textures == GltfTextureMode::uri) {
    image["uri"] = percent_encode(path);
  } else {
    if (options_.assets == nullptr) {
      warn("texture not exported, no asset resolver: " + path);
      return std::nullopt;
    }
    const auto location = options_.assets->locate(path);
    if (!location) {
      warn("texture not found: " + path);
      return std::nullopt;
    }
    auto bytes = options_.assets->read(*location);
    if (options_.textures == GltfTextureMode::embed) {
      const auto mime = embedded_mime(path);
      if (mime.empty()) {
        warn("texture not embedded, only DDS, PNG and JPEG are embedded: " + path);
        return std::nullopt;
      }
      image["bufferView"] = bin_.add_view(bytes);
      image["mimeType"] = std::string(mime);
    } else {
      std::string file = path;
      if (options_.textures == GltfTextureMode::png && path.ends_with(k_dds_extension)) {
        try {
          std::uint32_t width = 0;
          std::uint32_t height = 0;
          const auto rgba = texture::decode_dds_rgba(as_octets(bytes), 0, normal && texture::is_bc5(as_octets(bytes)),
                                                     width, height);
          bytes = to_bytes(texture::encode_png_rgba(rgba, width, height));
          file = path.substr(0, path.size() - k_dds_extension.size()) + ".png";
        } catch (const std::exception& error) {
          warn("texture kept as DDS, PNG conversion failed: " + path + " (" + error.what() + ")");
        }
      }
      file = claim(std::move(file));
      image["uri"] = percent_encode(file);
      out_.files.push_back({file, std::move(bytes)});
    }
  }
  images_.push_back(std::move(image));
  textures_.push_back({{"source", images_.size() - 1}});
  return textures_.size() - 1;
}

std::string TextureTable::claim(std::string name) {
  const auto slash = name.rfind('/');
  const auto dot = name.rfind('.');
  const bool has_extension = dot != std::string::npos && (slash == std::string::npos || dot > slash);
  const std::string stem = has_extension ? name.substr(0, dot) : name;
  const std::string extension = has_extension ? name.substr(dot) : std::string{};
  std::string candidate = name;
  for (std::size_t n = 2; !claimed_.insert(candidate).second; ++n) {
    candidate = stem + "_" + std::to_string(n) + extension;
  }
  return candidate;
}

void TextureTable::write(nlohmann::json& document) const {
  if (images_.empty()) return;
  document["images"] = images_;
  document["textures"] = textures_;
}

}
