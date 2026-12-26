#include "fo4/nif/skin/skin.hpp"
#include "../nif_internal.hpp"
#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>
#include "../write/write_edit_internal.hpp"
#include "fo4/nif/shader.hpp"
#include "fo4/text/encoding.hpp"
#include "fo4/nif/vertex_desc.hpp"
#include <bit>

namespace fo4::nif {
namespace {

constexpr std::size_t k_slots = 4;
constexpr float k_sum_tolerance = 0.001f;
constexpr std::string_view k_bone_data_type = "BSSkin::BoneData";
constexpr std::size_t k_names_listed = 4;

std::string count_text(std::size_t count, std::string_view noun) {
  return std::to_string(count) + " " + std::string(noun);
}

std::size_t bind_transforms(const NifFile& nif, const Shape& shape) {
  if (shape.skin_ref < 0) return 0;
  const auto instance = static_cast<std::uint32_t>(shape.skin_ref);
  if (instance >= nif.blocks().size() || nif.blocks()[instance].type != "BSSkin::Instance") return 0;
  auto cursor = detail::block_cursor(nif, instance);
  cursor.read_i32();
  const auto data = cursor.read_i32();
  if (data < 0 || static_cast<std::size_t>(data) >= nif.blocks().size()) return 0;
  if (nif.blocks()[static_cast<std::size_t>(data)].type != k_bone_data_type) return 0;
  auto bones = detail::block_cursor(nif, static_cast<std::uint32_t>(data));
  return bones.read_u32();
}

std::string bone_names(const Shape& shape, const std::vector<bool>& used) {
  std::string names;
  std::size_t listed = 0;
  std::size_t total = 0;
  for (std::size_t bone = 0; bone < used.size(); ++bone) {
    if (used[bone]) continue;
    ++total;
    if (listed == k_names_listed) continue;
    names += (listed == 0 ? "" : ", ") + shape.bones[bone].name;
    ++listed;
  }
  if (total > listed) names += " and " + std::to_string(total - listed) + " more";
  return names;
}

}

bool SkinReport::ok() const noexcept {
  return std::none_of(findings.begin(), findings.end(),
                      [](const SkinFinding& finding) { return finding.level == SkinFindingLevel::error; });
}

std::size_t SkinReport::errors() const noexcept {
  return static_cast<std::size_t>(std::count_if(findings.begin(), findings.end(),
                                                [](const SkinFinding& finding) {
                                                  return finding.level == SkinFindingLevel::error;
                                                }));
}

std::size_t SkinReport::warnings() const noexcept {
  return findings.size() - errors();
}

SkinReport validate_skin(const NifFile& nif, const Shape& shape) {
  SkinReport report;
  report.block = shape.block;
  report.bones = shape.bones.size();
  if (shape.bones.empty()) return report;
  report.bind_transforms = bind_transforms(nif, shape);

  const auto vertices = shape.verts.size() / 3;
  if (shape.weights.size() != vertices * k_slots || shape.bone_indices.size() != vertices * k_slots) {
    report.findings.push_back({SkinFindingLevel::error, "skin",
                               "it names " + count_text(report.bones, "bone(s)") + " but holds " +
                                   count_text(shape.weights.size(), "weight(s)") + " for " +
                                   count_text(vertices, "vertices")});
    return report;
  }

  std::vector<bool> used(shape.bones.size(), false);
  std::size_t not_finite = 0;
  std::size_t negative = 0;
  std::size_t out_of_range = 0;
  std::size_t repeated = 0;
  std::size_t loose = 0;
  std::size_t off_sum = 0;
  float worst = 0.0f;

  for (std::size_t vertex = 0; vertex < vertices; ++vertex) {
    float total = 0.0f;
    bool broken = false;
    const auto base = vertex * k_slots;
    for (std::size_t slot = 0; slot < k_slots; ++slot) {
      const float weight = shape.weights[base + slot];
      if (!std::isfinite(weight)) {
        ++not_finite;
        broken = true;
        continue;
      }
      if (weight < 0.0f) {
        ++negative;
        continue;
      }
      if (weight == 0.0f) continue;
      total += weight;
      const auto bone = shape.bone_indices[base + slot];
      if (static_cast<std::size_t>(bone) >= shape.bones.size()) {
        ++out_of_range;
        continue;
      }
      bool duplicate = false;
      for (std::size_t earlier = 0; earlier < slot; ++earlier) {
        const std::size_t before = base + earlier;
        if (shape.weights[before] > 0.0f && shape.bone_indices[before] == bone) duplicate = true;
      }
      if (duplicate) {
        ++repeated;
        continue;
      }
      used[bone] = true;
    }
    if (broken) continue;
    if (total <= 0.0f) {
      ++loose;
      continue;
    }
    const float gap = std::fabs(total - 1.0f);
    if (gap > k_sum_tolerance) {
      ++off_sum;
      worst = std::max(worst, gap);
    }
  }

  for (bool bone : used) report.used_bones += bone ? 1U : 0U;

  if (not_finite > 0) {
    report.findings.push_back({SkinFindingLevel::error, "vertices",
                               count_text(not_finite, "hold a weight that is not a finite number")});
  }
  if (negative > 0) {
    report.findings.push_back({SkinFindingLevel::error, "weights",
                               count_text(negative, "carry a weight below zero")});
  }
  if (out_of_range > 0) {
    report.findings.push_back({SkinFindingLevel::error, "weights",
                               count_text(out_of_range, "name a bone this shape does not have; it names ") +
                                   std::to_string(shape.bones.size())});
  }
  if (repeated > 0) {
    report.findings.push_back({SkinFindingLevel::error, "weights",
                               count_text(repeated, "put the same bone in two slots of one vertex")});
  }
  if (loose > 0) {
    report.findings.push_back({SkinFindingLevel::error, "vertices",
                               count_text(loose, "have no weight at all, so nothing moves them")});
  }
  if (off_sum > 0) {
    report.findings.push_back({SkinFindingLevel::warning, "vertices",
                               count_text(off_sum, "do not add up to one, the worst by ") + std::to_string(worst)});
  }
  if (report.used_bones < report.bones) {
    report.findings.push_back({SkinFindingLevel::warning, "bones",
                               count_text(report.bones - report.used_bones, "move no vertex of this shape: ") +
                                   bone_names(shape, used)});
  }
  return report;
}

}

// --- write_edit_support.cpp ---
namespace fo4::nif::edit_detail {
namespace {

std::size_t shader_users(const Model& model, std::uint32_t shader) {
  std::size_t users = 0;
  for (std::uint32_t block = 0; block < model.blocks.size(); ++block) {
    const auto& bytes = model.blocks[block];
    if (!is_shape_type(write_detail::block_type(model, block)) || bytes.size() < 8) continue;
    const auto ref_at = 92 + 4 * static_cast<std::size_t>(write_detail::read_int<std::uint32_t>(bytes, 4));
    if (ref_at + 4 > bytes.size()) continue;
    if (write_detail::read_int<std::int32_t>(bytes, ref_at) == static_cast<std::int32_t>(shader)) ++users;
  }
  return users;
}

std::size_t texture_set_users(const Model& model, std::uint32_t texture_set) {
  std::size_t users = 0;
  for (std::uint32_t block = 0; block < model.blocks.size(); ++block) {
    const auto& bytes = model.blocks[block];
    if (write_detail::block_type(model, block) != k_lighting_type || bytes.size() < 12) continue;
    const auto ref_at = 40 + 4 * static_cast<std::size_t>(write_detail::read_int<std::uint32_t>(bytes, 8));
    if (ref_at + 4 > bytes.size()) continue;
    if (write_detail::read_int<std::int32_t>(bytes, ref_at) == static_cast<std::int32_t>(texture_set)) ++users;
  }
  return users;
}

std::size_t alpha_users(const Model& model, std::uint32_t alpha) {
  std::size_t users = 0;
  for (std::uint32_t block = 0; block < model.blocks.size(); ++block) {
    const auto& bytes = model.blocks[block];
    if (!is_shape_type(write_detail::block_type(model, block)) || bytes.size() < 12) continue;
    const auto ref_at = 96 + 4 * static_cast<std::size_t>(write_detail::read_int<std::uint32_t>(bytes, 4));
    if (ref_at + 4 > bytes.size()) continue;
    if (write_detail::read_int<std::int32_t>(bytes, ref_at) == static_cast<std::int32_t>(alpha)) ++users;
  }
  return users;
}

std::vector<std::string> texture_slots(const NifFile& nif, const Model& model, std::uint32_t block) {
  const auto& bytes = model.blocks[block];
  check_field(nif, model, block, 0, 4);
  const auto count = write_detail::read_int<std::uint32_t>(bytes, 0);
  std::vector<std::string> slots;
  std::size_t at = 4;
  for (std::uint32_t i = 0; i < count; ++i) {
    check_field(nif, model, block, at, 4);
    const auto length = write_detail::read_int<std::uint32_t>(bytes, at);
    at += 4;
    check_field(nif, model, block, at, length);
    slots.emplace_back(reinterpret_cast<const char*>(bytes.data() + at), length);
    at += length;
  }
  if (at != bytes.size()) fail(nif, block, "texture set has bytes after its slots");
  return slots;
}

}

Bytes texture_set_bytes(const std::vector<std::string>& slots) {
  Bytes bytes;
  write_detail::append_int(bytes, static_cast<std::uint32_t>(slots.size()));
  for (const auto& text : slots) write_detail::append_sized(bytes, text);
  return bytes;
}

std::uint32_t share_or_copy(const NifFile& nif, Model& model, std::uint32_t block, std::size_t ref_at,
                            std::size_t users) {
  check_field(nif, model, block, ref_at, 4);
  const auto ref = write_detail::read_int<std::int32_t>(model.blocks[block], ref_at);
  if (ref < 0 || static_cast<std::size_t>(ref) >= model.blocks.size()) fail(nif, block, "reference is unset");
  if (users <= 1) return static_cast<std::uint32_t>(ref);
  const auto copy = static_cast<std::uint32_t>(ref);
  const auto type_index = model.block_type_index[copy];
  const Bytes bytes = model.blocks[copy];
  model.block_type_index.push_back(type_index);
  model.blocks.push_back(bytes);
  const auto fresh = static_cast<std::uint32_t>(model.blocks.size() - 1);
  write_detail::write_int(model.blocks[block], ref_at, static_cast<std::int32_t>(fresh));
  return fresh;
}

[[noreturn]] void fail(const NifFile& nif, std::uint32_t block, const std::string& message) {
  const auto offset = block < nif.blocks().size() ? nif.blocks()[block].offset : std::size_t{0};
  throw parse_error(offset, "edit on block " + std::to_string(block) + ": " + message);
}

void check_field(const NifFile& nif, const Model& model, std::uint32_t block, std::size_t offset, std::size_t width) {
  const auto size = model.blocks[block].size();
  if (offset > size || width > size - offset) fail(nif, block, "block is too short for this edit");
}

const std::string& text_value(const NifFile& nif, const Edit& edit) {
  const auto* text = std::get_if<std::string>(&edit.value);
  if (text == nullptr) fail(nif, edit.id, "key '" + edit.key + "' expects a string");
  return *text;
}

const std::vector<std::string>& names_value(const NifFile& nif, const Edit& edit) {
  const auto* names = std::get_if<std::vector<std::string>>(&edit.value);
  if (names == nullptr) fail(nif, edit.id, "key '" + edit.key + "' expects a list of shader flag names");
  return *names;
}

float number_value(const NifFile& nif, const Edit& edit) {
  if (const auto* word = std::get_if<std::uint32_t>(&edit.value)) {
    const auto number = static_cast<float>(*word);
    if (static_cast<double>(number) != static_cast<double>(*word)) {
      fail(nif, edit.id, "key '" + edit.key + "' expects a number a 32-bit float stores exactly");
    }
    return number;
  }
  const auto* number = std::get_if<float>(&edit.value);
  if (number == nullptr || !std::isfinite(*number)) {
    fail(nif, edit.id, "key '" + edit.key + "' expects one finite number");
  }
  return *number;
}

std::vector<float> vector_value(const NifFile& nif, const Edit& edit, std::size_t count) {
  const auto* values = std::get_if<std::vector<float>>(&edit.value);
  if (values == nullptr || values->size() != count ||
      !std::all_of(values->begin(), values->end(), [](float value) { return std::isfinite(value); })) {
    if (const auto* names = std::get_if<std::vector<std::string>>(&edit.value); names != nullptr) {
      fail(nif, edit.id, "key '" + edit.key + "' expects " + std::to_string(count) + " numbers, not names");
    }
    fail(nif, edit.id, "key '" + edit.key + "' expects " + std::to_string(count) + " finite numbers");
  }
  return *values;
}

bool bool_value(const NifFile& nif, const Edit& edit) { return number_value(nif, edit) != 0.0f; }

std::uint32_t whole_number(const NifFile& nif, const Edit& edit, float max) {
  const auto value = number_value(nif, edit);
  if (value < 0.0f || value > max || value != std::floor(value)) {
    fail(nif, edit.id, "key '" + edit.key + "' expects a whole number in range");
  }
  return static_cast<std::uint32_t>(value);
}

std::uint32_t word_value(const NifFile& nif, const Edit& edit) {
  if (const auto* word = std::get_if<std::uint32_t>(&edit.value)) return *word;
  const auto value = number_value(nif, edit);
  if (value < 0.0f || value != std::floor(value) || static_cast<double>(value) >= 4294967296.0) {
    fail(nif, edit.id, "key '" + edit.key + "' expects a whole number from 0 to 4294967295");
  }
  return static_cast<std::uint32_t>(value);
}

void write_floats(const NifFile& nif, Model& model, std::uint32_t block, std::size_t offset,
                  const std::vector<float>& values) {
  check_field(nif, model, block, offset, 4 * values.size());
  for (std::size_t i = 0; i < values.size(); ++i) {
    write_detail::write_int(model.blocks[block], offset + 4 * i, std::bit_cast<std::uint32_t>(values[i]));
  }
}

void write_word(const NifFile& nif, Model& model, std::uint32_t block, std::size_t offset, std::uint32_t value) {
  check_field(nif, model, block, offset, 4);
  write_detail::write_int(model.blocks[block], offset, value);
}

void write_u16(const NifFile& nif, Model& model, std::uint32_t block, std::size_t offset, std::uint16_t value) {
  check_field(nif, model, block, offset, 2);
  write_detail::write_int(model.blocks[block], offset, value);
}

void write_byte(const NifFile& nif, Model& model, std::uint32_t block, std::size_t offset, std::uint8_t value) {
  check_field(nif, model, block, offset, 1);
  model.blocks[block][offset] = static_cast<std::byte>(value);
}

void set_name(const NifFile& nif, Model& model, std::uint32_t block, std::size_t offset, const std::string& text) {
  check_field(nif, model, block, offset, 4);
  write_detail::write_int(model.blocks[block], offset, write_detail::intern_string(model, text));
}

void set_sized_string(const NifFile& nif, Model& model, std::uint32_t block, std::size_t offset,
                      const std::string& text) {
  check_field(nif, model, block, offset, 4);
  auto& bytes = model.blocks[block];
  const auto length = static_cast<std::size_t>(write_detail::read_int<std::uint32_t>(bytes, offset));
  check_field(nif, model, block, offset + 4, length);
  Bytes rebuilt;
  rebuilt.insert(rebuilt.end(), bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(offset));
  write_detail::append_sized(rebuilt, text);
  rebuilt.insert(rebuilt.end(), bytes.begin() + static_cast<std::ptrdiff_t>(offset + 4 + length), bytes.end());
  bytes = std::move(rebuilt);
}

bool is_shape_type(std::string_view type) { return is_shape_block_type(type); }

std::size_t extra_offset(const NifFile& nif, const Model& model, std::uint32_t block, std::size_t count_at,
                         std::size_t fixed) {
  check_field(nif, model, block, count_at, 4);
  return fixed + 4 * static_cast<std::size_t>(write_detail::read_int<std::uint32_t>(model.blocks[block], count_at));
}

std::uint32_t shader_source_index(const NifFile& nif, Model& model, std::uint32_t block) {
  const auto type = write_detail::block_type(model, block);
  if (type == k_lighting_type || type == k_effect_type) return block;
  if (!is_shape_type(type)) fail(nif, block, "key needs a shape or shader block");
  const auto ref_at = extra_offset(nif, model, block, 4, 92);
  check_field(nif, model, block, ref_at, 4);
  const auto ref = write_detail::read_int<std::int32_t>(model.blocks[block], ref_at);
  if (ref < 0 || static_cast<std::size_t>(ref) >= model.blocks.size()) {
    fail(nif, block, "shape has no shader property");
  }
  const auto shader = static_cast<std::uint32_t>(ref);
  const auto shader_type = write_detail::block_type(model, shader);
  if (shader_type != k_lighting_type && shader_type != k_effect_type) {
    fail(nif, block, "shape has no lighting or effect shader property");
  }
  return shader;
}

std::uint32_t shader_block(const NifFile& nif, Model& model, std::uint32_t block, std::uint32_t source) {
  const auto type = write_detail::block_type(model, block);
  if (type == k_lighting_type || type == k_effect_type) return block;
  const auto ref_at = extra_offset(nif, model, block, 4, 92);
  if (shader_users(model, source) <= 1) return source;
  const auto type_index = model.block_type_index[source];
  const Bytes bytes = model.blocks[source];
  model.block_type_index.push_back(type_index);
  model.blocks.push_back(bytes);
  const auto fresh = static_cast<std::uint32_t>(model.blocks.size() - 1);
  write_detail::write_int(model.blocks[block], ref_at, static_cast<std::int32_t>(fresh));
  return fresh;
}

std::uint32_t alpha_source_index(const NifFile& nif, Model& model, std::uint32_t block) {
  if (write_detail::block_type(model, block) == k_alpha_type) return block;
  const auto ref_at = extra_offset(nif, model, block, 4, 96);
  check_field(nif, model, block, ref_at, 4);
  const auto ref = write_detail::read_int<std::int32_t>(model.blocks[block], ref_at);
  if (ref < 0 || static_cast<std::size_t>(ref) >= model.blocks.size() ||
      write_detail::block_type(model, static_cast<std::uint32_t>(ref)) != k_alpha_type) {
    fail(nif, block, "shape has no NiAlphaProperty");
  }
  return static_cast<std::uint32_t>(ref);
}

std::uint32_t alpha_block(const NifFile& nif, Model& model, std::uint32_t block, std::uint32_t source) {
  if (write_detail::block_type(model, block) == k_alpha_type) return block;
  const auto ref_at = extra_offset(nif, model, block, 4, 96);
  return share_or_copy(nif, model, block, ref_at, alpha_users(model, source));
}

std::uint32_t shader_texture_set(const NifFile& nif, Model& model, std::uint32_t shader, std::uint32_t source) {
  if (write_detail::block_type(model, shader) != k_lighting_type) {
    fail(nif, source, "an effect shader stores its textures itself");
  }
  const auto shader_offsets = read_lighting_shader(nif, source).offsets;
  check_field(nif, model, shader, shader_offsets.texture_set, 4);
  const auto ref = write_detail::read_int<std::int32_t>(model.blocks[shader], shader_offsets.texture_set);
  if (ref < 0 || static_cast<std::size_t>(ref) >= model.blocks.size() ||
      write_detail::block_type(model, static_cast<std::uint32_t>(ref)) != k_texture_set_type) {
    fail(nif, source, "shader has no BSShaderTextureSet");
  }
  return share_or_copy(nif, model, shader, shader_offsets.texture_set,
                       texture_set_users(model, static_cast<std::uint32_t>(ref)));
}

bool texture_key(const std::string& key, std::size_t& slot) {
  if (key.size() != 4 || !key.starts_with("tex") || key[3] < '0' ||
      key[3] >= '0' + static_cast<char>(k_texture_slots)) {
    return false;
  }
  slot = static_cast<std::size_t>(key[3] - '0');
  return true;
}

void check_texture_path(const NifFile& nif, std::uint32_t block, std::string_view text) {
  constexpr std::size_t k_max_path_bytes = 260;
  if (text.size() > k_max_path_bytes) fail(nif, block, "texture path is longer than 260 bytes");
  for (const unsigned char ch : text) {
    if (ch < 0x20 || ch == 0x7F) fail(nif, block, "texture path must not contain control characters");
  }
  if (!fo4::text::is_valid_utf8(text)) fail(nif, block, "texture path must be valid UTF-8");
}

void write_texture_slot(const NifFile& nif, Model& model, std::uint32_t block, std::size_t slot,
                        const std::string& text) {
  check_texture_path(nif, block, text);
  auto slots = texture_slots(nif, model, block);
  if (slot >= slots.size()) slots.resize(slot + 1);
  slots[slot] = text;
  model.blocks[block] = texture_set_bytes(slots);
}

bool apply_scalar_refs(const NifFile& nif, Model& model, std::uint32_t block, const Edit& edit,
                       std::initializer_list<ScalarRef> refs) {
  for (const auto& ref : refs) {
    if (ref.key != edit.key)
      continue;
    const auto values =
        ref.count == 1 ? std::vector<float>{number_value(nif, edit)} : vector_value(nif, edit, ref.count);
    write_floats(nif, model, block, ref.offset, values);
    return true;
  }
  return false;
}
}

// --- write_vertex_color.cpp ---
namespace fo4::nif {
namespace {

using write_detail::Bytes;
using write_detail::Model;

constexpr std::uint32_t k_has_uv = 1U << 1;
constexpr std::uint32_t k_has_uv2 = 1U << 2;
constexpr std::uint32_t k_has_normal = 1U << 3;
constexpr std::uint32_t k_has_tangent = 1U << 4;
constexpr std::uint32_t k_has_colour = 1U << 5;
constexpr std::uint32_t k_full_precision = 1U << 10;
constexpr std::size_t k_descriptor_fixed = 100;
constexpr std::size_t k_descriptor_bytes = 18;
constexpr std::size_t k_triangle_bytes = 6;
constexpr std::size_t k_colour_bytes = 4;
constexpr std::size_t k_max_stride = 60;
constexpr std::uint64_t k_colour_descriptor_bit = static_cast<std::uint64_t>(k_has_colour) << 44U;

[[noreturn]] void fail(const NifFile& nif, std::uint32_t block, const std::string& message) {
  const auto offset = block < nif.blocks().size() ? nif.blocks()[block].offset : std::size_t{0};
  throw parse_error(offset, "vertex colour on block " + std::to_string(block) + ": " + message);
}

struct Layout {
  std::size_t descriptor_at{0};
  std::uint64_t descriptor{0};
  std::size_t triangle_count{0};
  std::size_t vertex_count{0};
  std::size_t data_size{0};
  std::size_t stride{0};
  std::uint32_t flags{0};

  std::size_t data_at() const { return descriptor_at + k_descriptor_bytes; }
  bool coloured() const { return (flags & k_has_colour) != 0; }
};

std::size_t colour_offset(std::uint32_t flags) {
  std::size_t at = (flags & k_full_precision) != 0 ? 16 : 8;
  for (const std::uint32_t bit : {k_has_uv, k_has_uv2, k_has_normal, k_has_tangent}) {
    if ((flags & bit) != 0) at += 4;
  }
  return at;
}

std::uint64_t nibble_at(std::uint64_t descriptor, std::size_t index) { return (descriptor >> (4 * index)) & 0xFU; }

std::uint64_t with_nibble(std::uint64_t descriptor, std::size_t index, std::uint64_t value) {
  const auto shift = 4 * index;
  return (descriptor & ~(std::uint64_t{0xF} << shift)) | ((value & 0xFU) << shift);
}

Layout read_layout(const NifFile& nif, const Model& model, std::uint32_t block) {
  const auto type = write_detail::block_type(model, block);
  if (type != "BSTriShape" && type != "BSSubIndexTriShape") {
    fail(nif, block, "vertex colour edits need a BSTriShape or BSSubIndexTriShape block");
  }
  const auto& bytes = model.blocks[block];
  if (bytes.size() < 8) fail(nif, block, "block is too short for this edit");
  Layout layout;
  layout.descriptor_at =
      k_descriptor_fixed + 4 * static_cast<std::size_t>(write_detail::read_int<std::uint32_t>(bytes, 4));
  if (layout.descriptor_at > bytes.size() || bytes.size() - layout.descriptor_at < k_descriptor_bytes) {
    fail(nif, block, "block is too short for this edit");
  }
  const auto at = layout.descriptor_at;
  layout.descriptor = write_detail::read_int<std::uint64_t>(bytes, at);
  layout.triangle_count = write_detail::read_int<std::uint32_t>(bytes, at + 8);
  layout.vertex_count = write_detail::read_int<std::uint16_t>(bytes, at + 12);
  layout.data_size = write_detail::read_int<std::uint32_t>(bytes, at + 14);
  layout.stride = static_cast<std::size_t>(layout.descriptor & 0xFU) * 4;
  layout.flags = static_cast<std::uint32_t>(layout.descriptor >> 44U);
  if (layout.stride == 0 || layout.vertex_count == 0 || layout.data_size == 0) {
    fail(nif, block, "shape has no vertex data");
  }
  if (layout.stride != vertex_bytes_for(layout.flags)) {
    fail(nif, block, "vertex attributes do not fill the vertex stride exactly");
  }
  const auto vertex_bytes = layout.vertex_count * layout.stride;
  if (layout.data_size < vertex_bytes) fail(nif, block, "vertex data size is smaller than its vertices");
  if (layout.data_size - vertex_bytes != layout.triangle_count * k_triangle_bytes) {
    fail(nif, block, "shape triangle count disagrees with its data size");
  }
  if (layout.data_size > bytes.size() - layout.data_at()) fail(nif, block, "block is too short for this edit");
  return layout;
}

std::vector<std::size_t> target_vertices(const NifFile& nif, const VertexColorOp& op, std::size_t vertex_count) {
  std::vector<std::size_t> targets;
  if (!op.vertices) {
    targets.reserve(vertex_count);
    for (std::size_t v = 0; v < vertex_count; ++v) targets.push_back(v);
    return targets;
  }
  for (const auto v : *op.vertices) {
    if (v >= vertex_count) {
      fail(nif, op.block,
           "vertex " + std::to_string(v) + " is past the shape's " + std::to_string(vertex_count) + " vertices");
    }
    targets.push_back(v);
  }
  return targets;
}

void check_unit(const NifFile& nif, std::uint32_t block, float value) {
  if (!std::isfinite(value) || value < 0.0f || value > 1.0f) {
    fail(nif, block, "vertex colour values must be finite numbers in [0, 1]");
  }
}

void check_colour(const NifFile& nif, std::uint32_t block, const std::array<float, 4>& rgba) {
  for (const float value : rgba) check_unit(nif, block, value);
}

std::uint8_t byte_of(double value) {
  return static_cast<std::uint8_t>(std::lround(std::clamp(value, 0.0, 1.0) * 255.0));
}

void write_rgba(Bytes& bytes, std::size_t at, const std::array<float, 4>& rgba) {
  for (std::size_t c = 0; c < 4; ++c) write_detail::write_int<std::uint8_t>(bytes, at + c, byte_of(rgba[c]));
}

std::vector<float> shape_positions(const NifFile& nif, std::uint32_t block, std::size_t vertex_count) {
  const auto shape = read_shape(nif, block);
  if (shape.verts.size() != 3 * vertex_count) fail(nif, block, "the shape's positions could not be read");
  for (const float value : shape.verts) {
    if (!std::isfinite(value)) fail(nif, block, "the shape's positions must be finite numbers");
  }
  return shape.verts;
}

void paint_colours(const NifFile& nif, Model& model, const VertexColorOp& op, const Layout& layout) {
  if (!layout.coloured()) fail(nif, op.block, "shape has no vertex colours; enable them first");
  const auto targets = target_vertices(nif, op, layout.vertex_count);
  const auto colour_at = layout.data_at() + colour_offset(layout.flags);
  auto& bytes = model.blocks[op.block];
  if (op.kind == VertexColorKind::channel) {
    check_unit(nif, op.block, op.value);
    const auto channel = static_cast<std::size_t>(op.channel);
    for (const auto v : targets) {
      write_detail::write_int<std::uint8_t>(bytes, colour_at + v * layout.stride + channel, byte_of(op.value));
    }
    return;
  }
  check_colour(nif, op.block, op.color);
  if (op.kind == VertexColorKind::fill) {
    for (const auto v : targets) write_rgba(bytes, colour_at + v * layout.stride, op.color);
    return;
  }
  check_colour(nif, op.block, op.end_color);
  const auto positions = shape_positions(nif, op.block, layout.vertex_count);
  const auto axis = static_cast<std::size_t>(op.axis);
  double low = positions[axis];
  double high = positions[axis];
  for (std::size_t v = 0; v < layout.vertex_count; ++v) {
    low = std::min(low, static_cast<double>(positions[3 * v + axis]));
    high = std::max(high, static_cast<double>(positions[3 * v + axis]));
  }
  const double span = high - low;
  for (const auto v : targets) {
    const double along = span > 0.0 ? (static_cast<double>(positions[3 * v + axis]) - low) / span : 0.0;
    std::array<float, 4> rgba{};
    for (std::size_t c = 0; c < 4; ++c) {
      const double value = op.color[c] + (static_cast<double>(op.end_color[c]) - op.color[c]) * along;
      if (!std::isfinite(value)) fail(nif, op.block, "the gradient produced a colour that is not a finite number");
      rgba[c] = static_cast<float>(value);
    }
    write_rgba(bytes, colour_at + v * layout.stride, rgba);
  }
}

void enable_colours(const NifFile& nif, Model& model, const VertexColorOp& op, const Layout& layout) {
  if (layout.coloured()) fail(nif, op.block, "shape already has vertex colours");
  if (op.vertices) fail(nif, op.block, "enable adds colours to every vertex, so it takes no vertex list");
  const auto stride = layout.stride + k_colour_bytes;
  if (stride > k_max_stride) fail(nif, op.block, "enabling vertex colours would make the vertex stride exceed 60 bytes");
  const auto& bytes = model.blocks[op.block];
  const auto data_at = layout.data_at();
  const auto colour_at = colour_offset(layout.flags);
  auto descriptor = layout.descriptor;
  for (std::size_t index = 7; index <= 9; ++index) {
    const auto offset = nibble_at(descriptor, index);
    if (offset >= colour_at / 4) descriptor = with_nibble(descriptor, index, offset + 1);
  }
  descriptor = with_nibble(descriptor, 6, colour_at / 4);
  descriptor = with_nibble(descriptor, 0, stride / 4);
  descriptor |= k_colour_descriptor_bit;
  Bytes out(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(data_at));
  write_detail::write_int<std::uint64_t>(out, layout.descriptor_at, descriptor);
  write_detail::write_int<std::uint32_t>(
      out, layout.descriptor_at + 14,
      static_cast<std::uint32_t>(layout.data_size + layout.vertex_count * k_colour_bytes));
  const auto* vertex_at = bytes.data() + data_at;
  for (std::size_t v = 0; v < layout.vertex_count; ++v) {
    const auto* vertex = vertex_at + v * layout.stride;
    out.insert(out.end(), vertex, vertex + colour_at);
    out.insert(out.end(), k_colour_bytes, std::byte{0xFF});
    out.insert(out.end(), vertex + colour_at, vertex + layout.stride);
  }
  out.insert(out.end(), vertex_at + layout.vertex_count * layout.stride, bytes.data() + bytes.size());
  model.blocks[op.block] = std::move(out);
}

void enable_shader_flag(const NifFile& nif, Model& model, std::uint32_t block) {
  const auto source = read_shape(nif, block).shader_ref;
  if (source < 0) return;
  const auto shader = static_cast<std::uint32_t>(source);
  const auto& type = nif.blocks()[shader].type;
  const bool lighting = type == edit_detail::k_lighting_type;
  if (!lighting && type != edit_detail::k_effect_type) return;
  auto names = shader_flag_names(lighting ? read_lighting_shader(nif, shader).flags : read_effect_shader(nif, shader).flags);
  if (std::find(names.begin(), names.end(), "Vertex_Colors") != names.end()) return;
  names.emplace_back("Vertex_Colors");
  const Edit edit{block, "shaderFlags", std::move(names)};
  const auto target = edit_detail::shader_block(nif, model, block, shader);
  if (lighting) {
    edit_detail::apply_lighting_edit(nif, model, target, shader, edit);
    return;
  }
  edit_detail::apply_effect_edit(nif, model, target, shader, edit);
}

void check_enums(const VertexColorOp& op) {
  if (static_cast<std::uint8_t>(op.kind) > static_cast<std::uint8_t>(VertexColorKind::enable) ||
      static_cast<std::uint8_t>(op.channel) > static_cast<std::uint8_t>(ColorChannel::alpha) ||
      static_cast<std::uint8_t>(op.axis) > static_cast<std::uint8_t>(GradientAxis::z)) {
    throw parse_error(0, "vertex colour edit has a kind, channel or axis outside its values");
  }
}

void apply_op(const NifFile& nif, Model& model, const VertexColorOp& op) {
  const auto layout = read_layout(nif, model, op.block);
  if (op.kind == VertexColorKind::enable) {
    enable_colours(nif, model, op, layout);
    enable_shader_flag(nif, model, op.block);
    return;
  }
  paint_colours(nif, model, op, layout);
}

}

std::vector<std::byte> apply_vertex_color(const NifFile& nif, const VertexColorOp& op) {
  if (op.block >= nif.blocks().size()) {
    throw parse_error(0, "vertex colour edit targets block " + std::to_string(op.block) + ", which is not in the file");
  }
  check_enums(op);
  if (op.vertices && op.vertices->empty()) throw parse_error(0, "no vertices selected");
  auto model = write_detail::load_model(nif);
  apply_op(nif, model, op);
  auto bytes = write_detail::serialize(model);
  read_nif(bytes);
  return bytes;
}

}
