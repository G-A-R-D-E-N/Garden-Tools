#pragma once

#include "fo4/binary/checked.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/subrecord_ops.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
#include <vector>

namespace fo4::forms::fio {

template <typename T>
T read_le(std::span<const std::byte> data, std::size_t offset = 0) {
  static_assert(std::is_trivially_copyable_v<T>);
  T value{};
  std::memcpy(&value, data.data() + offset, sizeof(T));
  return value;
}

template <typename T, typename Err>
T read_at(const Record& record, const Subrecord& sub, std::size_t offset) {
  static_assert(std::is_trivially_copyable_v<T>);
  if (offset + sizeof(T) > sub.data.size()) {
    throw Err(record.form_key.to_string() + " " + sub.signature.to_string() +
              " is shorter than " + std::to_string(offset + sizeof(T)) + " bytes");
  }
  return read_le<T>(sub.data, offset);
}

template <typename T>
void write_le(std::vector<std::byte>& data, std::size_t offset, T value) {
  static_assert(std::is_trivially_copyable_v<T>);
  std::memcpy(data.data() + offset, &value, sizeof(T));
}

template <typename T>
void append_le(std::vector<std::byte>& data, T value) {
  static_assert(std::is_trivially_copyable_v<T>);
  const auto offset = data.size();
  data.resize(offset + sizeof(T));
  std::memcpy(data.data() + offset, &value, sizeof(T));
}

template <typename T>
std::vector<std::byte> le_bytes(T value) {
  static_assert(std::is_trivially_copyable_v<T>);
  std::vector<std::byte> out(sizeof(T));
  std::memcpy(out.data(), &value, sizeof(T));
  return out;
}

inline std::uint8_t u8_at(std::span<const std::byte> data, std::size_t offset) {
  return std::to_integer<std::uint8_t>(data[offset]);
}

inline std::string read_zstring_lossy(std::span<const std::byte> data) {
  std::string out;
  out.reserve(data.size());
  for (const auto byte : data) {
    const auto ch = std::to_integer<unsigned char>(byte);
    if (ch == 0) {
      break;
    }
    out.push_back(static_cast<char>(ch));
  }
  return out;
}

template <typename Err>
std::string read_zstring_strict(const Record& record, const Subrecord& sub) {
  const auto view = zstring_view(sub);
  if (!view) {
    throw Err(record.form_key.to_string() + " " + sub.signature.to_string() +
              " must be one NUL-terminated string");
  }
  return std::string{*view};
}

inline std::string string_field(const Record& record, Signature sig) {
  const auto* sub = find_subrecord(record, sig);
  return sub == nullptr ? std::string{} : read_zstring_lossy(sub->data);
}

template <typename Err>
const Record& require_record(const Plugin& plugin, const FormKey& key, Signature expected) {
  const auto* record = find_record(plugin, key);
  if (record == nullptr) {
    throw Err("no such record: " + key.to_string());
  }
  if (record->header.signature != expected) {
    throw Err(key.to_string() + " is a " + record->header.signature.to_string() +
              ", not a " + expected.to_string());
  }
  return *record;
}

template <typename Err>
void require_decodable_sig(const Record& record, Signature expected) {
  if (record.header.signature != expected) {
    throw Err(record.form_key.to_string() + " is not a " + expected.to_string());
  }
  try {
    require_decodable(record);
  } catch (const std::invalid_argument& error) {
    throw Err(error.what());
  }
}

template <typename Err>
const Subrecord* optional_sized(const Record& record, Signature sig, std::size_t size) {
  const auto* sub = find_subrecord(record, sig);
  if (sub != nullptr && sub->data.size() != size) {
    throw Err(record.header.signature.to_string() + " " + sig.to_string() +
              " is " + std::to_string(sub->data.size()) + " bytes, expected " +
              std::to_string(size));
  }
  return sub;
}

template <typename Err>
const Subrecord& require_sized(const Record& record, Signature sig, std::size_t size) {
  const auto* sub = optional_sized<Err>(record, sig, size);
  if (sub == nullptr) {
    throw Err(record.header.signature.to_string() + " " + sig.to_string() + " is missing");
  }
  return *sub;
}

inline FormKey decode_slot(std::span<const std::byte> data, std::size_t offset,
                           const PluginFormIdContext& ctx) {
  const auto raw = RawFormId{fo4::binary::checked::read_u32(data, offset)};
  return raw.is_null() ? FormKey{} : resolve_plugin_form_id(raw, ctx);
}

inline RawFormId encode_slot(const FormKey& key, const PluginFormIdContext& ctx) {
  return key.owner().empty() ? RawFormId{0} : encode_plugin_form_id(key, ctx);
}

template <typename Err>
std::optional<FormKey> optional_link(const Record& record, Signature sig,
                                     const PluginFormIdContext& ctx) {
  const auto* sub = optional_sized<Err>(record, sig, 4);
  if (sub == nullptr) {
    return std::nullopt;
  }
  return decode_slot(sub->data, 0, ctx);
}

template <typename Err>
FormKey slot_field(const Record& record, Signature sig, const PluginFormIdContext& ctx) {
  const auto* sub = optional_sized<Err>(record, sig, 4);
  return sub == nullptr ? FormKey{} : decode_slot(sub->data, 0, ctx);
}

template <typename Err>
std::optional<float> optional_f32(const Record& record, Signature sig) {
  const auto* sub = optional_sized<Err>(record, sig, 4);
  return sub == nullptr ? std::nullopt : std::optional<float>{fo4::binary::checked::read_f32(sub->data, 0)};
}

inline std::array<std::int16_t, 6> decode_bounds_lossy(std::span<const std::byte> data) {
  std::array<std::int16_t, 6> bounds{};
  if (data.size() < 12) {
    return bounds;
  }
  for (std::size_t i = 0; i < 6; ++i) {
    bounds[i] = read_le<std::int16_t>(data, i * 2);
  }
  return bounds;
}

inline std::vector<std::byte> encode_bounds_12(const std::array<std::int16_t, 6>& bounds) {
  std::vector<std::byte> out;
  out.reserve(12);
  for (const auto v : bounds) {
    append_le(out, v);
  }
  return out;
}

inline std::string to_lower_ascii(std::string_view input) {
  std::string out;
  out.reserve(input.size());
  for (const char ch : input) {
    out.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(ch))));
  }
  return out;
}

inline bool contains_ci(std::string_view haystack_lower, std::string_view needle_lower) {
  return haystack_lower.find(needle_lower) != std::string_view::npos;
}

inline bool any_ci(std::string_view hay, std::initializer_list<std::string_view> needles) {
  for (const auto n : needles) {
    if (contains_ci(hay, n)) {
      return true;
    }
  }
  return false;
}

inline std::optional<FormKey> env_read_link(const auto& env, const auto& ref, Signature tag) {
  const auto* sub = find_subrecord(*ref.record, tag);
  if (sub == nullptr) {
    return std::nullopt;
  }
  const auto key = env.resolve_link(ref, RawFormId{fo4::binary::checked::read_u32(sub->data, 0)});
  return key.owner().empty() ? std::nullopt : std::optional<FormKey>{key};
}

inline std::vector<std::string> env_keywords_lower(const auto& env, const auto& ref, Signature list_tag,
                                                   std::uint32_t* raw_count = nullptr) {
  std::vector<std::string> out;
  if (raw_count != nullptr) {
    *raw_count = 0;
  }
  for (const auto& sub : ref.record->subrecords) {
    if (sub.signature != list_tag) {
      continue;
    }
    const std::size_t n = sub.data.size() / 4;
    if (raw_count != nullptr) {
      *raw_count += static_cast<std::uint32_t>(n);
    }
    for (std::size_t i = 0; i < n; ++i) {
      const auto key = env.resolve_link(ref, RawFormId{read_le<std::uint32_t>(sub.data, i * 4)});
      if (key.owner().empty()) {
        continue;
      }
      const auto* kw = env.winner(key);
      if (kw == nullptr || kw->record == nullptr || kw->record->header.flags.is_deleted()) {
        continue;
      }
      if (const auto edid = editor_id_of(*kw->record); edid && !edid->empty()) {
        out.push_back(to_lower_ascii(*edid));
      }
    }
  }
  return out;
}

}  // namespace fo4::forms::fio
