#include "write_edit_internal.hpp"

#include "fo4/core/error.hpp"
#include "fo4/nif/nif.hpp"
#include "fo4/nif/shader.hpp"
#include "fo4/text/encoding.hpp"
#include "../nif_internal.hpp"
#include "write_model.hpp"

#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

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

bool is_texture_slot_name(const std::string& key) {
  if (key.size() != 4 || !key.starts_with("tex") || key[3] < '0' || key[3] > '9') return false;
  std::size_t slot = 0;
  return !texture_key(key, slot);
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
