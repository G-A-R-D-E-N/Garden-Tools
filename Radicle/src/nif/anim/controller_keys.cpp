#include "fo4/nif/anim.hpp"

#include "fo4/binary/cursor.hpp"
#include "fo4/core/error.hpp"
#include "fo4/nif/nif_write.hpp"
#include "../nif_internal.hpp"
#include "../write/write_model.hpp"

#include <algorithm>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

namespace fo4::nif {
namespace {

using write_detail::Bytes;

constexpr std::size_t k_tbc_bytes = 12;
constexpr std::size_t k_string_ref_bytes = 4;
constexpr std::string_view k_transform_data = "NiTransformData";
constexpr std::string_view k_keyframe_data = "NiKeyframeData";
constexpr std::string_view k_pos_data = "NiPosData";
constexpr std::string_view k_float_data = "NiFloatData";
constexpr std::string_view k_bool_data = "NiBoolData";
constexpr std::string_view k_text_data = "NiTextKeyExtraData";

std::size_t key_value_size(std::uint32_t interpolation, std::size_t components, std::size_t element) {
  const std::size_t plain = components * element;
  switch (interpolation) {
    case k_key_linear:
    case k_key_const:
      return plain;
    case k_key_quadratic:
      return plain * 3;
    case k_key_tbc:
      return plain + k_tbc_bytes;
    default:
      throw parse_error(0, "key interpolation " + std::to_string(interpolation) + " is not a KeyType");
  }
}

KeyChannel read_group(binary::Cursor& cursor, std::size_t components, std::size_t element, std::uint32_t shape) {
  KeyChannel channel;
  const auto count = cursor.read_u32();
  if (count == 0) return channel;
  if (count > cursor.remaining() / 4) {
    throw parse_error(cursor.absolute_offset(), "block " + std::to_string(shape) + " key count runs past its block");
  }
  channel.interpolation = cursor.read_u32();
  const auto size = key_value_size(channel.interpolation, components, element);
  if (size > cursor.remaining() || (cursor.remaining() < count * (4 + size))) {
    throw parse_error(cursor.absolute_offset(), "block " + std::to_string(shape) + " keys run past their block");
  }
  for (std::uint32_t i = 0; i < count; ++i) {
    KeyRecord key;
    key.time = cursor.read_f32();
    if (!std::isfinite(key.time)) {
      throw parse_error(cursor.absolute_offset(), "block " + std::to_string(shape) + " has a non-finite key time");
    }
    const auto bytes = cursor.read_bytes(size);
    key.value.assign(bytes.begin(), bytes.end());
    channel.keys.push_back(std::move(key));
  }
  return channel;
}

std::size_t quat_value_size(std::uint32_t interpolation) {
  constexpr std::size_t k_quat_bytes = 16;
  return interpolation == k_key_tbc ? k_quat_bytes + k_tbc_bytes : k_quat_bytes;
}

KeyChannel read_quat_keys(binary::Cursor& cursor, std::uint32_t count, std::uint32_t interpolation,
                          std::uint32_t shape) {
  KeyChannel channel;
  if (interpolation < k_key_linear || interpolation > k_key_const || interpolation == k_key_xyz) {
    throw parse_error(cursor.absolute_offset(),
                      "block " + std::to_string(shape) + " has a rotation type that is not a quaternion KeyType");
  }
  channel.interpolation = interpolation;
  const auto size = quat_value_size(interpolation);
  if (count > cursor.remaining() / (4 + size)) {
    throw parse_error(cursor.absolute_offset(), "block " + std::to_string(shape) + " rotation keys run past its block");
  }
  for (std::uint32_t i = 0; i < count; ++i) {
    KeyRecord key;
    key.time = cursor.read_f32();
    if (!std::isfinite(key.time)) {
      throw parse_error(cursor.absolute_offset(), "block " + std::to_string(shape) + " has a non-finite key time");
    }
    const auto bytes = cursor.read_bytes(size);
    key.value.assign(bytes.begin(), bytes.end());
    channel.keys.push_back(std::move(key));
  }
  return channel;
}

void require_string_ref(const NifFile& nif, std::int32_t ref, std::size_t offset, std::uint32_t shape) {
  if (ref < -1 || (ref >= 0 && static_cast<std::size_t>(ref) >= nif.strings().size())) {
    throw parse_error(offset, "block " + std::to_string(shape) + " names a string past the header table");
  }
}

KeyChannel read_text_group(const NifFile& nif, binary::Cursor& cursor, std::uint32_t shape) {
  KeyChannel channel;
  if (cursor.remaining() < 8) {
    throw parse_error(cursor.absolute_offset(), "block " + std::to_string(shape) + " is shorter than its name and count");
  }
  require_string_ref(nif, cursor.read_i32(), cursor.absolute_offset(), shape);
  const auto count = cursor.read_u32();
  if (count == 0) return channel;
  if (count > cursor.remaining() / (4 + k_string_ref_bytes)) {
    throw parse_error(cursor.absolute_offset(), "block " + std::to_string(shape) + " text keys run past their block");
  }
  channel.interpolation = k_key_linear;
  for (std::uint32_t i = 0; i < count; ++i) {
    KeyRecord key;
    key.time = cursor.read_f32();
    const auto bytes = cursor.read_bytes(k_string_ref_bytes);
    key.value.assign(bytes.begin(), bytes.end());
    std::uint32_t ref = 0;
    for (std::size_t k = 0; k < 4; ++k) ref |= std::to_integer<std::uint32_t>(key.value[k]) << (8 * k);
    require_string_ref(nif, static_cast<std::int32_t>(ref), cursor.absolute_offset(), shape);
    channel.keys.push_back(std::move(key));
  }
  return channel;
}

void append_u32(Bytes& out, std::uint32_t value) {
  for (std::size_t i = 0; i < 4; ++i) out.push_back(std::byte{static_cast<std::uint8_t>(value >> (8 * i))});
}

void append_key(Bytes& out, const KeyRecord& key) {
  append_u32(out, std::bit_cast<std::uint32_t>(key.time));
  out.insert(out.end(), key.value.begin(), key.value.end());
}

void append_value(Bytes& out, const KeyRecord& key, std::size_t size, float previous, std::uint32_t shape) {
  if (!std::isfinite(key.time) || key.time < previous) {
    throw std::invalid_argument("block " + std::to_string(shape) + " keys must be finite and non-decreasing");
  }
  if (key.value.size() != size) {
    throw std::invalid_argument("block " + std::to_string(shape) + " has a key of the wrong size");
  }
  append_key(out, key);
}

void write_group(Bytes& out, const KeyChannel& channel, std::size_t components, std::size_t element,
                 std::uint32_t shape) {
  append_u32(out, static_cast<std::uint32_t>(channel.keys.size()));
  if (channel.keys.empty()) {
    if (channel.interpolation != 0) {
      throw std::invalid_argument("block " + std::to_string(shape) + " has an interpolation on an empty group");
    }
    return;
  }
  if (channel.interpolation < k_key_linear || channel.interpolation > k_key_const) {
    throw std::invalid_argument("block " + std::to_string(shape) + " has an interpolation that is not a KeyType");
  }
  const auto size = key_value_size(channel.interpolation, components, element);
  append_u32(out, channel.interpolation);
  float previous = -std::numeric_limits<float>::infinity();
  for (const auto& key : channel.keys) {
    append_value(out, key, size, previous, shape);
    previous = key.time;
  }
}

void write_text_group(Bytes& out, const NifFile& nif, const KeyChannel& channel, std::uint32_t shape) {
  auto existing = detail::block_cursor(nif, shape);
  if (existing.remaining() < 4) throw parse_error(0, "block " + std::to_string(shape) + " has no name reference");
  append_u32(out, static_cast<std::uint32_t>(existing.read_i32()));
  append_u32(out, static_cast<std::uint32_t>(channel.keys.size()));
  float previous = -std::numeric_limits<float>::infinity();
  for (const auto& key : channel.keys) {
    if (!std::isfinite(key.time) || key.time < previous) {
      throw std::invalid_argument("block " + std::to_string(shape) + " keys must be finite and non-decreasing");
    }
    previous = key.time;
    if (key.value.size() != k_string_ref_bytes) {
      throw std::invalid_argument("block " + std::to_string(shape) + " has a text key that is not a string index");
    }
    std::uint32_t ref = 0;
    for (std::size_t i = 0; i < 4; ++i) ref |= std::to_integer<std::uint32_t>(key.value[i]) << (8 * i);
    const auto index = static_cast<std::int32_t>(ref);
    if (index < -1 || (index >= 0 && static_cast<std::size_t>(index) >= nif.strings().size())) {
      throw std::invalid_argument("block " + std::to_string(shape) + " has a text key naming a string past the table");
    }
    append_key(out, key);
  }
}

FloatKeyChannel float_channel(std::string name, const KeyChannel& channel, std::uint32_t interpolation,
                              std::size_t components, bool quaternion) {
  const auto numbers = key_number_count(interpolation, components, quaternion);
  FloatKeyChannel out{std::move(name), interpolation, components, {}};
  for (const auto& key : channel.keys) {
    if (key.value.size() != numbers * 4) throw std::invalid_argument(out.name + " has a key of the wrong size");
    FloatKey decoded{key.time, {}};
    for (std::size_t at = 0; at < numbers; ++at) {
      std::uint32_t bits = 0;
      for (std::size_t i = 0; i < 4; ++i) bits |= std::to_integer<std::uint32_t>(key.value[at * 4 + i]) << (8 * i);
      decoded.value.push_back(std::bit_cast<float>(bits));
    }
    out.keys.push_back(std::move(decoded));
  }
  return out;
}

void require_float_keys(const NifKeys& keys) {
  if (keys.block_type == k_bool_data || keys.block_type == k_text_data) {
    throw std::invalid_argument(keys.block_type + " keys are not float values");
  }
}

struct ChannelSlot {
  KeyChannel* channel{nullptr};
  std::size_t components{1};
  bool quaternion{false};
  bool xyz{false};
};

ChannelSlot channel_slot(NifKeys& keys, std::string_view name) {
  if (keys.block_type == k_transform_data || keys.block_type == k_keyframe_data) {
    if (name == "translation") return {&keys.translations, 3};
    if (name == "scale") return {&keys.scales};
    if (name == "rotation_quat") return {&keys.rotation_quat, 4, true};
    if (name == "rotation_x") return {&keys.rotation_xyz[0], 1, false, true};
    if (name == "rotation_y") return {&keys.rotation_xyz[1], 1, false, true};
    if (name == "rotation_z") return {&keys.rotation_xyz[2], 1, false, true};
  } else if (name == "data") {
    return {&keys.data, keys.block_type == k_pos_data ? std::size_t{3} : std::size_t{1}};
  }
  throw std::invalid_argument("channel '" + std::string(name) + "' does not exist on " + keys.block_type);
}

std::vector<KeyRecord> key_records(std::span<const FloatKey> keys, std::size_t numbers) {
  std::vector<KeyRecord> records;
  for (std::size_t i = 0; i < keys.size(); ++i) {
    if (keys[i].value.size() != numbers) {
      throw std::invalid_argument("key " + std::to_string(i) + " needs " + std::to_string(numbers) + " numbers");
    }
    KeyRecord record{keys[i].time, {}};
    for (const float number : keys[i].value) {
      if (!std::isfinite(number)) throw std::invalid_argument("key " + std::to_string(i) + " holds a non-finite number");
      append_u32(record.value, std::bit_cast<std::uint32_t>(number));
    }
    records.push_back(std::move(record));
  }
  return records;
}

}

NifKeys read_controller_keys(const NifFile& nif, std::uint32_t block) {
  if (block >= nif.blocks().size()) throw std::invalid_argument("key block is past the file");
  const auto& info = nif.blocks()[block];
  NifKeys keys;
  keys.block_type = info.type;
  auto cursor = detail::block_cursor(nif, block);
  if (info.type == k_transform_data || info.type == k_keyframe_data) {
    const auto rotations = cursor.read_u32();
    if (rotations == 0) {
      keys.translations = read_group(cursor, 3, 4, block);
      keys.scales = read_group(cursor, 1, 4, block);
      if (!cursor.at_end()) throw parse_error(cursor.absolute_offset(), "key block has trailing bytes");
      return keys;
    }
    keys.rotation_type = cursor.read_u32();
    if (keys.rotation_type == k_key_xyz) {
      if (rotations != 1) {
        throw parse_error(cursor.absolute_offset(), "XYZ rotations need a rotation count of one");
      }
      for (auto& channel : keys.rotation_xyz) channel = read_group(cursor, 1, 4, block);
    } else {
      keys.rotation_quat = read_quat_keys(cursor, rotations, keys.rotation_type, block);
    }
    keys.translations = read_group(cursor, 3, 4, block);
    keys.scales = read_group(cursor, 1, 4, block);
    if (!cursor.at_end()) throw parse_error(cursor.absolute_offset(), "key block has trailing bytes");
    return keys;
  }
  if (info.type == k_pos_data) {
    keys.data = read_group(cursor, 3, 4, block);
  } else if (info.type == k_float_data) {
    keys.data = read_group(cursor, 1, 4, block);
  } else if (info.type == k_bool_data) {
    keys.data = read_group(cursor, 1, 1, block);
  } else if (info.type == k_text_data) {
    keys.data = read_text_group(nif, cursor, block);
  } else {
    throw std::invalid_argument("block " + std::to_string(block) + " is " + info.type + ", not a key block");
  }
  if (!cursor.at_end()) throw parse_error(cursor.absolute_offset(), "key block has trailing bytes");
  return keys;
}

std::vector<std::byte> write_controller_keys(const NifFile& nif, std::uint32_t block, const NifKeys& keys) {
  if (block >= nif.blocks().size()) throw std::invalid_argument("key block is past the file");
  if (nif.blocks()[block].type != keys.block_type) {
    throw std::invalid_argument("key replacement names a different block type");
  }
  const auto& type = keys.block_type;
  Bytes out;
  if (type == k_transform_data || type == k_keyframe_data) {
    const bool xyz_typed = keys.rotation_xyz[0].interpolation != 0 || keys.rotation_xyz[1].interpolation != 0 ||
                           keys.rotation_xyz[2].interpolation != 0;
    const bool has_xyz = keys.rotation_xyz[0].keys.size() + keys.rotation_xyz[1].keys.size() +
                             keys.rotation_xyz[2].keys.size() >
                         0;
    const bool has_quat = keys.rotation_type != k_key_xyz &&
                          (!keys.rotation_quat.keys.empty() || keys.rotation_quat.interpolation != 0 ||
                           (keys.rotation_type >= k_key_linear && keys.rotation_type <= k_key_const));
    if (has_quat && (has_xyz || xyz_typed)) {
      throw std::invalid_argument("key replacement mixes quaternion and XYZ rotations");
    }
    if (!has_quat && !has_xyz && !xyz_typed) {
      append_u32(out, 0);
      write_group(out, keys.translations, 3, 4, block);
      write_group(out, keys.scales, 1, 4, block);
    } else if (has_xyz || xyz_typed || keys.rotation_type == k_key_xyz) {
      append_u32(out, 1);
      append_u32(out, k_key_xyz);
      for (const auto& channel : keys.rotation_xyz) write_group(out, channel, 1, 4, block);
      write_group(out, keys.translations, 3, 4, block);
      write_group(out, keys.scales, 1, 4, block);
    } else {
      if (keys.rotation_type < k_key_linear || keys.rotation_type > k_key_const || keys.rotation_type == k_key_xyz) {
        throw std::invalid_argument("key replacement has a rotation type that is not a quaternion KeyType");
      }
      if (keys.rotation_quat.keys.size() > 0xFFFFFFFFU) {
        throw std::invalid_argument("key replacement holds too many rotation keys");
      }
      append_u32(out, static_cast<std::uint32_t>(keys.rotation_quat.keys.size()));
      append_u32(out, keys.rotation_type);
      const auto size = quat_value_size(keys.rotation_type);
      float previous = -std::numeric_limits<float>::infinity();
      for (const auto& key : keys.rotation_quat.keys) {
        append_value(out, key, size, previous, block);
        previous = key.time;
      }
      write_group(out, keys.translations, 3, 4, block);
      write_group(out, keys.scales, 1, 4, block);
    }
  } else if (type == k_pos_data) {
    write_group(out, keys.data, 3, 4, block);
  } else if (type == k_float_data) {
    write_group(out, keys.data, 1, 4, block);
  } else if (type == k_bool_data) {
    write_group(out, keys.data, 1, 1, block);
  } else if (type == k_text_data) {
    write_text_group(out, nif, keys.data, block);
  } else {
    throw std::invalid_argument("block " + std::to_string(block) + " is " + type + ", not a key block");
  }
  auto model = write_detail::load_model(nif);
  model.blocks[block] = std::move(out);
  auto bytes = write_detail::serialize(model);
  const auto check = read_controller_keys(read_nif(bytes), block);
  if (check.block_type != type || check.rotation_quat.keys.size() != keys.rotation_quat.keys.size() ||
      check.translations.keys.size() != keys.translations.keys.size() ||
      check.scales.keys.size() != keys.scales.keys.size() || check.data.keys.size() != keys.data.keys.size()) {
    throw std::runtime_error("internal error: the keys do not read back");
  }
  return bytes;
}

std::vector<FloatKeyChannel> read_key_channels(const NifFile& nif, std::uint32_t block) {
  const auto keys = read_controller_keys(nif, block);
  require_float_keys(keys);
  std::vector<FloatKeyChannel> out;
  const auto list = [&](const char* name, const KeyChannel& channel, std::uint32_t interpolation,
                        std::size_t components, bool quaternion) {
    if (interpolation == 0 || channel.keys.empty()) return;
    out.push_back(float_channel(name, channel, interpolation, components, quaternion));
  };
  if (keys.block_type == k_transform_data || keys.block_type == k_keyframe_data) {
    list("translation", keys.translations, keys.translations.interpolation, 3, false);
    list("scale", keys.scales, keys.scales.interpolation, 1, false);
    if (keys.rotation_type == k_key_xyz) {
      list("rotation_x", keys.rotation_xyz[0], keys.rotation_xyz[0].interpolation, 1, false);
      list("rotation_y", keys.rotation_xyz[1], keys.rotation_xyz[1].interpolation, 1, false);
      list("rotation_z", keys.rotation_xyz[2], keys.rotation_xyz[2].interpolation, 1, false);
    } else {
      list("rotation_quat", keys.rotation_quat, keys.rotation_type, 4, true);
    }
  } else {
    list("data", keys.data, keys.data.interpolation, keys.block_type == k_pos_data ? 3 : 1, false);
  }
  return out;
}

std::vector<std::byte> replace_key_channel(const NifFile& nif, std::uint32_t block, std::string_view channel,
                                           std::optional<std::uint32_t> interpolation, std::span<const FloatKey> keys) {
  auto current = read_controller_keys(nif, block);
  require_float_keys(current);
  if (keys.empty()) throw std::invalid_argument("at least one key is required");
  const auto slot = channel_slot(current, channel);
  const bool xyz_now = current.rotation_type == k_key_xyz;
  if (slot.quaternion && xyz_now) {
    throw std::invalid_argument("this block uses XYZ rotations; write rotation_x, rotation_y and rotation_z");
  }
  if (slot.xyz && !xyz_now && !current.rotation_quat.keys.empty()) {
    throw std::invalid_argument("this block uses quaternion rotations; write rotation_quat");
  }
  const auto kind = interpolation.value_or(slot.quaternion ? current.rotation_type : slot.channel->interpolation);
  if (kind < k_key_linear || kind > k_key_const || kind == k_key_xyz) {
    throw std::invalid_argument("interpolation must be 1 (linear), 2 (quadratic), 3 (TBC) or 5 (constant)");
  }
  slot.channel->keys = key_records(keys, key_number_count(kind, slot.components, slot.quaternion));
  slot.channel->interpolation = kind;
  if (slot.quaternion) current.rotation_type = kind;
  if (slot.xyz) current.rotation_type = k_key_xyz;
  return write_controller_keys(nif, block, current);
}

}
