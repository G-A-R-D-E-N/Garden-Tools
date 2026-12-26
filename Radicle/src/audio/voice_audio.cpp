#include <array>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <optional>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "fo4/audio/voice_path.hpp"

namespace fo4::audio {
namespace {

constexpr std::string_view k_prefix_root = "Sound";
constexpr std::string_view k_prefix_voice = "Voice";

char lower(char character) {
  return static_cast<char>(character >= 'A' && character <= 'Z' ? character - 'A' + 'a'
                                                                : character);
}

bool equal_case_insensitive(std::string_view left, std::string_view right) {
  if (left.size() != right.size()) return false;
  for (std::size_t index = 0; index < left.size(); ++index) {
    if (lower(left[index]) != lower(right[index])) return false;
  }
  return true;
}

bool is_separator(char character) { return character == '\\' || character == '/'; }

std::vector<std::string_view> split_components(std::string_view path) {
  std::vector<std::string_view> components;
  std::size_t start = 0;
  for (std::size_t index = 0; index <= path.size(); ++index) {
    if (index == path.size() || is_separator(path[index])) {
      components.push_back(path.substr(start, index - start));
      start = index + 1;
    }
  }
  return components;
}

bool valid_component(std::string_view component) {
  return !component.empty() && component != "." && component != "..";
}

int hex_value(char character) {
  if (character >= '0' && character <= '9') return character - '0';
  if (character >= 'a' && character <= 'f') return character - 'a' + 10;
  if (character >= 'A' && character <= 'F') return character - 'A' + 10;
  return -1;
}

bool is_identifier_character(char character) {
  return (character >= '0' && character <= '9') || (character >= 'a' && character <= 'z') ||
         (character >= 'A' && character <= 'Z');
}

std::optional<std::uint32_t> parse_form_id(std::string_view text) {
  if (text.empty() || text.size() > 8) return std::nullopt;
  std::uint32_t value = 0;
  for (const char character : text) {
    const auto digit = hex_value(character);
    if (digit < 0) return std::nullopt;
    value = (value << 4u) | static_cast<std::uint32_t>(digit);
  }
  return value;
}

std::optional<std::uint32_t> parse_response_index(std::string_view text) {
  if (text.empty() || text.size() > 10) return std::nullopt;
  std::uint64_t value = 0;
  for (const char character : text) {
    if (character < '0' || character > '9') return std::nullopt;
    value = value * 10u + static_cast<std::uint64_t>(character - '0');
  }
  if (value > std::numeric_limits<std::uint32_t>::max()) return std::nullopt;
  return static_cast<std::uint32_t>(value);
}

std::string format_form_id(std::uint32_t value) {
  static constexpr std::array<char, 16> digits{'0', '1', '2', '3', '4', '5', '6', '7',
                                               '8', '9', 'A', 'B', 'C', 'D', 'E', 'F'};
  std::string out(8, '0');
  for (std::size_t index = 0; index < 8; ++index) {
    out[7 - index] = digits[(value >> (index * 4u)) & 0xFu];
  }
  return out;
}

void require_component(std::string_view component, const char* what) {
  if (!valid_component(component) || component.find('\\') != std::string_view::npos ||
      component.find('/') != std::string_view::npos) {
    throw std::invalid_argument(std::string{"voice path "} + what +
                                " is not a single path component");
  }
}

std::string_view checked_extension(std::string_view extension) {
  if (extension != "fuz" && extension != "hkx") {
    throw std::invalid_argument("voice path extension must be fuz or hkx");
  }
  return extension;
}

}

std::optional<VoicePath> parse_voice_path(std::string_view data_relative_path) {
  const auto components = split_components(data_relative_path);
  if (components.size() < 5 || components.size() > 6) return std::nullopt;
  if (!equal_case_insensitive(components[0], k_prefix_root) ||
      !equal_case_insensitive(components[1], k_prefix_voice)) {
    return std::nullopt;
  }
  for (const auto component : components) {
    if (!valid_component(component)) return std::nullopt;
  }

  VoicePath path;
  path.plugin = std::string{components[2]};
  path.voice_type = std::string{components[3]};
  std::size_t file_index = 4;
  if (components.size() == 6) {
    path.language = std::string{components[4]};
    file_index = 5;
  }

  const auto file = components[file_index];
  const auto dot = file.find_last_of('.');
  if (dot == std::string_view::npos || dot == 0) return std::nullopt;
  std::string extension{file.substr(dot + 1)};
  for (auto& character : extension) character = lower(character);
  if (extension != "fuz" && extension != "hkx") return std::nullopt;
  path.extension = extension;
  path.stem = std::string{file.substr(0, dot)};

  const auto separator = path.stem.find('_');
  if (separator != std::string::npos) {
    const auto form_id = parse_form_id(std::string_view{path.stem}.substr(0, separator));
    if (form_id.has_value()) {
      const auto tail = std::string_view{path.stem}.substr(separator + 1);
      const auto variant_separator = tail.find('_');
      const auto response_text = tail.substr(0, variant_separator);
      const auto response = parse_response_index(response_text);
      if (!response.has_value() || *response == 0) return std::nullopt;
      if (response_text.size() > 1 && response_text.front() == '0') return std::nullopt;
      if (variant_separator != std::string_view::npos) {
        const auto variant = tail.substr(variant_separator + 1);
        if (variant.empty()) return std::nullopt;
        for (const char character : variant) {
          if (!is_identifier_character(character)) return std::nullopt;
        }
        path.variant = std::string{variant};
      }
      path.info_form_id = form_id;
      path.response_index = response;
    }
  }
  return path;
}

std::string format_voice_path(std::string_view plugin, std::string_view voice_type,
                              std::uint32_t info_form_id, std::uint32_t response_index,
                              std::string_view language, std::string_view variant,
                              std::string_view extension) {
  require_component(plugin, "plugin");
  require_component(voice_type, "voice type");
  if (!language.empty()) require_component(language, "language");
  if (!variant.empty()) {
    for (const char character : variant) {
      if (!is_identifier_character(character)) {
        throw std::invalid_argument("voice path variant is not alphanumeric");
      }
    }
  }
  if (response_index == 0) {
    throw std::invalid_argument("voice path response index must be at least one");
  }
  checked_extension(extension);

  std::string out{"Sound\\Voice\\"};
  out += plugin;
  out += '\\';
  out += voice_type;
  if (!language.empty()) {
    out += '\\';
    out += language;
  }
  out += '\\';
  out += format_form_id(info_form_id);
  out += '_';
  out += std::to_string(response_index);
  if (!variant.empty()) {
    out += '_';
    out += variant;
  }
  out += '.';
  out += extension;
  return out;
}

std::string voice_companion_path(const VoicePath& path) {
  std::string out{"Sound\\Voice\\"};
  out += path.plugin;
  out += '\\';
  out += path.voice_type;
  if (!path.language.empty()) {
    out += '\\';
    out += path.language;
  }
  out += '\\';
  out += path.stem;
  out += '.';
  out += path.extension == "fuz" ? "hkx" : "fuz";
  return out;
}

}

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <array>
#include <cstring>
#include <limits>
#include <span>
#include <stdexcept>
#include <utility>
#include <vector>

#include "fo4/audio/lip_file.hpp"
#include "fo4/core/error.hpp"

namespace fo4::audio {
namespace {

constexpr std::size_t k_fuz_header_size = 12;
constexpr std::size_t k_fixed_header_size = 14;
constexpr std::uint32_t k_lip_version = 1;
constexpr std::uint32_t k_tom3_version = 0x334D4F54u;
constexpr std::size_t k_tom3_header_size = 24;
constexpr std::uint32_t k_max_tom3_slot_count = 256;
constexpr std::uint32_t k_known_flags = 15;
constexpr std::uint32_t k_max_phoneme_count = 128;
constexpr std::uint16_t k_start_token_bias = 3;
constexpr std::size_t k_max_leading_bytes = 65532;
constexpr std::size_t k_max_zero_run = 0xFFFFu;
constexpr std::size_t k_max_frames = 0xFFFFu;
constexpr std::size_t k_plain_header_size = 24;

struct HeaderShape {
  std::array<std::uint8_t, 5> prefix;
  std::size_t prefix_size;
  bool has_preroll;
};

// Invariant: index order matches header_layout's shape numbers.
constexpr std::array<HeaderShape, 6> k_header_shapes{{
    {{3, 0}, 2, true},
    {{0, 2, 0}, 3, true},
    {{0, 1, 0, 2, 0}, 5, true},
    {{7, 0}, 2, false},
    {{0, 6, 0}, 3, false},
    {{0, 1, 0, 6, 0}, 5, false},
}};

void put_u16(std::vector<std::byte>& out, std::uint32_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFFu));
  out.push_back(static_cast<std::byte>((value >> 8u) & 0xFFu));
}

void put_u32(std::vector<std::byte>& out, std::uint32_t value) {
  put_u16(out, value & 0xFFFFu);
  put_u16(out, value >> 16u);
}

std::uint8_t byte_at(std::span<const std::byte> bytes, std::size_t offset) {
  return std::to_integer<std::uint8_t>(bytes[offset]);
}

std::uint16_t u16_at(std::span<const std::byte> bytes, std::size_t offset) {
  return static_cast<std::uint16_t>(byte_at(bytes, offset) | (byte_at(bytes, offset + 1) << 8u));
}

std::uint32_t u32_at(std::span<const std::byte> bytes, std::size_t offset) {
  return static_cast<std::uint32_t>(u16_at(bytes, offset)) |
         (static_cast<std::uint32_t>(u16_at(bytes, offset + 2)) << 16u);
}

bool is_fuz(std::span<const std::byte> bytes) {
  return bytes.size() >= 4 && byte_at(bytes, 0) == 'F' && byte_at(bytes, 1) == 'U' &&
         byte_at(bytes, 2) == 'Z' && byte_at(bytes, 3) == 'E';
}

struct HeaderLayout {
  std::size_t preroll_offset{0};
  bool has_preroll{false};
  std::size_t phoneme_offset{0};
  std::uint32_t shape{0};
};

void require(std::span<const std::byte> bytes, std::size_t size) {
  if (bytes.size() < size) throw parse_error(bytes.size(), "lip block ends inside its header");
}

HeaderLayout header_layout(std::span<const std::byte> bytes) {
  require(bytes, 16);
  const auto word14 = u16_at(bytes, 14);
  if (word14 == 3) return {16, true, 20, 0};
  if (word14 == 7) return {0, false, 16, 3};
  if (byte_at(bytes, 14) == 0) {
    require(bytes, 17);
    const auto word15 = u16_at(bytes, 15);
    if (word15 == 2) return {17, true, 21, 1};
    if (word15 == 6) return {0, false, 17, 4};
    if (word15 == 1) {
      require(bytes, 19);
      const auto word17 = u16_at(bytes, 17);
      if (word17 == 2) return {19, true, 23, 2};
      if (word17 == 6) return {0, false, 19, 5};
    }
  }
  throw parse_error(14, "lip header variant is not recognised");
}

std::size_t decoded_size(std::span<const std::byte> payload, std::size_t leading_bytes,
                         std::size_t limit) {
  std::size_t produced = leading_bytes;
  std::size_t at = 0;
  while (at < payload.size() && produced <= limit) {
    if (payload[at] != std::byte{0}) {
      ++produced;
      ++at;
      continue;
    }
    if (payload.size() - at < 3) throw parse_error(at, "lip payload ends inside a zero run");
    produced += u16_at(payload, at + 1);
    at += 3;
  }
  return produced;
}

void clamp_weights(LipAnimation& lip) {
  for (auto& weight : lip.weights) {
    if (!std::isfinite(weight) || weight < -1.0f || weight > 1.0f) {
      ++lip.clamped_cells;
      lip.max_clamped_magnitude = std::isfinite(weight)
                                      ? std::max(lip.max_clamped_magnitude, std::fabs(weight))
                                      : std::numeric_limits<float>::infinity();
      weight = std::isfinite(weight) ? std::clamp(weight, -1.0f, 1.0f) : 0.0f;
    }
  }
}

// Invariant: shipped uncompressed blocks are u32 frames, i32 preroll, u32 slot count, the float grid, then one byte per slot (meaning UNVERIFIED).
LipAnimation parse_plain_lip(std::span<const std::byte> bytes, LipAnimation lip) {
  if ((lip.flags & k_lip_flag_has_modifiers) != 0) {
    throw parse_error(8, "uncompressed lip files with modifiers are not supported");
  }
  require(bytes, k_plain_header_size);
  lip.frame_count = u32_at(bytes, 12);
  lip.preroll_frames = static_cast<std::int32_t>(u32_at(bytes, 16));
  lip.phoneme_count = u32_at(bytes, 20);
  if (lip.frame_count == 0) {
    throw parse_error(12, "lip has no frames");
  }
  if (lip.frame_count > k_max_frames) {
    throw parse_error(12, "lip frame count is out of range");
  }
  if (lip.phoneme_count == 0 || lip.phoneme_count > k_max_phoneme_count) {
    throw parse_error(20, "lip phoneme count is out of range");
  }
  const std::size_t cells = static_cast<std::size_t>(lip.frame_count) * lip.phoneme_count;
  if (bytes.size() != k_plain_header_size + cells * sizeof(float) + lip.phoneme_count) {
    throw parse_error(k_plain_header_size, "uncompressed lip grid does not match the block size");
  }
  lip.weights.resize(cells);
  std::memcpy(lip.weights.data(), bytes.data() + k_plain_header_size, cells * sizeof(float));
  clamp_weights(lip);
  return lip;
}

}

std::span<const std::byte> fuz_lip_block(std::span<const std::byte> fuz) {
  if (!is_fuz(fuz) || fuz.size() < k_fuz_header_size) {
    throw parse_error(0, "sound payload is not a FUZE container");
  }
  if (u32_at(fuz, 4) != 1) {
    throw parse_error(4, "FUZE version is not 1");
  }
  const std::size_t lip_size = u32_at(fuz, 8);
  if (lip_size > fuz.size() - k_fuz_header_size) {
    throw parse_error(8, "FUZE lip size exceeds the remaining data");
  }
  return fuz.subspan(k_fuz_header_size, lip_size);
}

LipAnimation parse_lip(std::span<const std::byte> bytes) {
  if (is_fuz(bytes)) bytes = fuz_lip_block(bytes);

  if (bytes.empty()) {
    throw parse_error(0, "lip block is empty");
  }
  require(bytes, k_fixed_header_size);
  const auto version = u32_at(bytes, 0);
  if (version == k_tom3_version) {
    throw parse_error(0, "TOM3 lip files are not supported");
  }
  if (version != k_lip_version) {
    throw parse_error(0, "lip version is not 1");
  }
  LipAnimation lip;
  lip.flags = u32_at(bytes, 8);
  if ((lip.flags & ~k_known_flags) != 0) {
    throw parse_error(8, "lip flags contain unknown bits");
  }
  if ((lip.flags & k_lip_flag_big_endian) != 0) {
    throw parse_error(8, "big-endian lip files are not supported");
  }
  if ((lip.flags & k_lip_flag_compressed) == 0) {
    return parse_plain_lip(bytes, std::move(lip));
  }

  const auto layout = header_layout(bytes);
  const std::size_t header_size = layout.phoneme_offset + 4;
  require(bytes, header_size);

  lip.frame_count = u16_at(bytes, 12);
  lip.header_shape = layout.shape;
  lip.preroll_frames =
      layout.has_preroll ? static_cast<std::int32_t>(u32_at(bytes, layout.preroll_offset)) : 0;
  lip.phoneme_count = u16_at(bytes, layout.phoneme_offset);
  lip.modifier_count = (lip.flags & k_lip_flag_has_modifiers) != 0 ? k_lip_modifier_count : 0;
  if (lip.frame_count == 0) {
    throw parse_error(12, "lip has no frames");
  }
  if (lip.phoneme_count == 0 || lip.phoneme_count > k_max_phoneme_count) {
    throw parse_error(layout.phoneme_offset, "lip phoneme count is out of range");
  }

  const std::size_t grid_bytes =
      static_cast<std::size_t>(lip.frame_count) * lip.slot_count() * sizeof(float);
  const std::uint16_t start_token = u16_at(bytes, layout.phoneme_offset + 2);
  if (start_token < k_start_token_bias) {
    throw parse_error(layout.phoneme_offset + 2, "lip start token is out of range");
  }
  const std::size_t leading_bytes = start_token - k_start_token_bias;
  const auto payload = bytes.subspan(header_size);
  const std::size_t produced = decoded_size(payload, leading_bytes, grid_bytes);
  if (produced > grid_bytes) {
    throw parse_error(header_size, "lip payload is longer than its declared frame grid");
  }
  if (produced < grid_bytes) {
    throw parse_error(header_size, "lip payload is shorter than its declared frame grid");
  }

  std::vector<std::byte> grid(grid_bytes, std::byte{0});
  std::size_t out = std::min(leading_bytes, grid_bytes);
  std::size_t at = 0;
  while (at < payload.size() && out < grid_bytes) {
    if (payload[at] != std::byte{0}) {
      grid[out++] = payload[at++];
      continue;
    }
    if (payload.size() - at < 3) break;
    out += std::min<std::size_t>(u16_at(payload, at + 1), grid_bytes - out);
    at += 3;
  }

  lip.weights.resize(grid_bytes / sizeof(float));
  std::memcpy(lip.weights.data(), grid.data(), grid_bytes);
  clamp_weights(lip);
  return lip;
}

std::vector<std::byte> write_lip(const LipAnimation& lip) {
  if ((lip.flags & ~k_known_flags) != 0 || (lip.flags & k_lip_flag_big_endian) != 0 ||
      (lip.flags & k_lip_flag_compressed) == 0) {
    throw std::invalid_argument("lip flags must be compressed little-endian with known bits only");
  }
  if (lip.frame_count == 0 || lip.frame_count > k_max_frames) {
    throw std::invalid_argument("lip frame count must be 1 to 65535");
  }
  if (lip.phoneme_count == 0 || lip.phoneme_count > k_max_phoneme_count) {
    throw std::invalid_argument("lip phoneme count must be 1 to 128");
  }
  const std::uint32_t modifiers = (lip.flags & k_lip_flag_has_modifiers) != 0 ? k_lip_modifier_count : 0;
  if (lip.modifier_count != modifiers) {
    throw std::invalid_argument("lip modifier count must be 17 with the modifier flag and 0 without it");
  }
  if (lip.header_shape >= k_header_shapes.size()) {
    throw std::invalid_argument("lip header shape must be 0 to 5");
  }
  const HeaderShape& shape = k_header_shapes[lip.header_shape];
  if (!shape.has_preroll && lip.preroll_frames != 0) {
    throw std::invalid_argument("lip header shape has no preroll word");
  }
  const std::size_t cells = static_cast<std::size_t>(lip.frame_count) * lip.slot_count();
  if (lip.weights.size() != cells) {
    throw std::invalid_argument("lip weights must hold frame count times slot count cells");
  }
  for (const float weight : lip.weights) {
    if (!std::isfinite(weight) || weight < -1.0f || weight > 1.0f) {
      throw std::invalid_argument("lip weights must be finite and within -1 to 1");
    }
  }

  std::vector<std::byte> grid(cells * sizeof(float));
  std::memcpy(grid.data(), lip.weights.data(), grid.size());
  std::size_t leading = 0;
  while (leading + 4 <= grid.size() && leading < k_max_leading_bytes &&
         std::all_of(grid.begin() + static_cast<std::ptrdiff_t>(leading),
                     grid.begin() + static_cast<std::ptrdiff_t>(leading + 4),
                     [](std::byte byte) { return byte == std::byte{0}; })) {
    leading += 4;
  }

  std::vector<std::byte> payload;
  std::size_t zeros = 0;
  const auto flush = [&] {
    while (zeros != 0) {
      const std::size_t run = std::min(zeros, k_max_zero_run);
      payload.push_back(std::byte{0});
      put_u16(payload, static_cast<std::uint32_t>(run));
      zeros -= run;
    }
  };
  for (std::size_t at = leading; at < grid.size(); ++at) {
    if (grid[at] == std::byte{0}) {
      ++zeros;
    } else {
      flush();
      payload.push_back(grid[at]);
    }
  }
  flush();

  std::vector<std::byte> out;
  out.reserve(k_fixed_header_size + 12 + payload.size());
  put_u32(out, k_lip_version);
  put_u32(out, static_cast<std::uint32_t>(grid.size() + 28));
  put_u32(out, lip.flags);
  put_u16(out, lip.frame_count);
  for (std::size_t i = 0; i < shape.prefix_size; ++i) out.push_back(static_cast<std::byte>(shape.prefix[i]));
  if (shape.has_preroll) put_u32(out, static_cast<std::uint32_t>(lip.preroll_frames));
  put_u16(out, lip.phoneme_count);
  put_u16(out, static_cast<std::uint32_t>(leading + k_start_token_bias));
  out.insert(out.end(), payload.begin(), payload.end());
  return out;
}

bool is_face_lip(std::span<const std::byte> bytes) {
  if (is_fuz(bytes)) bytes = fuz_lip_block(bytes);
  return bytes.size() >= 4 && u32_at(bytes, 0) == k_tom3_version;
}

LipFaceAnimation parse_face_lip(std::span<const std::byte> bytes) {
  if (is_fuz(bytes)) bytes = fuz_lip_block(bytes);
  if (!is_face_lip(bytes)) throw parse_error(0, "lip block is not TOM3");
  if (bytes.size() < k_tom3_header_size) throw parse_error(bytes.size(), "TOM3 lip block ends inside its header");
  if (u32_at(bytes, 8) != 12 || u32_at(bytes, 16) != 0) throw parse_error(8, "TOM3 header fields are not recognised");
  LipFaceAnimation lip;
  lip.frame_count = u32_at(bytes, 12);
  lip.file_slot_count = u32_at(bytes, 20);
  if (lip.frame_count == 0) throw parse_error(12, "TOM3 lip has no frames");
  if (lip.file_slot_count < k_lip_face_morph_count || lip.file_slot_count > k_max_tom3_slot_count) {
    throw parse_error(20, "TOM3 slot count is out of range");
  }
  const std::size_t row_bytes = static_cast<std::size_t>(lip.file_slot_count) * sizeof(float);
  const std::size_t grid_bytes = bytes.size() - k_tom3_header_size;
  if (grid_bytes % row_bytes != 0 || grid_bytes / row_bytes != lip.frame_count) {
    throw parse_error(12, "TOM3 frame grid does not match the block size");
  }
  lip.weights.resize(static_cast<std::size_t>(lip.frame_count) * k_lip_face_morph_count);
  for (std::uint32_t frame = 0; frame < lip.frame_count; ++frame) {
    std::memcpy(lip.weights.data() + static_cast<std::size_t>(frame) * k_lip_face_morph_count,
                bytes.data() + k_tom3_header_size + frame * row_bytes, k_lip_face_morph_count * sizeof(float));
  }
  for (auto& weight : lip.weights) {
    if (!std::isfinite(weight) || weight < 0.0f || weight > 1.0f) {
      ++lip.clamped_cells;
      weight = std::isfinite(weight) ? std::clamp(weight, 0.0f, 1.0f) : 0.0f;
    }
  }
  return lip;
}

}

#include <algorithm>
#include <array>
#include <cstddef>
#include <stdexcept>
#include <string>

#include "fo4/audio/lip_morph.hpp"

namespace fo4::audio {
namespace {

constexpr std::array<std::string_view, k_lip_phoneme_count> k_phonemes{
    "IY", "IH", "Eh", "EY", "AE", "AA", "AW", "AY",  "AH",       "AO",  "OY",
    "OW", "UH", "UW", "ER", "AX", "S",  "SH", "Z",   "ZH",       "F",   "Th",
    "V",  "DH", "M",  "N",  "NG", "L",  "R",  "W",   "Y",        "HH",  "B",
    "D",  "JH", "G",  "P",  "T",  "K",  "CH", "SIL", "SHORTSIL", "FLAP"};

constexpr std::array<std::string_view, k_lip_viseme_count> k_visemes{
    "Aah", "BigAah", "BMP", "ChJSh", "DST",  "Eee", "Eh", "FV",
    "I",   "K",      "N",   "Oh",    "OohQ", "R",   "Th", "W"};

constexpr std::array<std::string_view, k_lip_face_morph_count> k_face_morphs{
    "BrowSqueeze",  "JawFwd",       "JawOpen",      "LBrowOutUp",   "LCheekUp",      "LFrown",
    "LJaw",         "LLipCornerIn", "LLipCornerOut", "LLwrLidDn",   "LLwrLidUp",     "LLwrLipDn",
    "LLwrLipUp",    "LMidBrowDn",   "LMidBrowUp",   "LNoseUp",      "LOutBrowDn",    "LSmile",
    "LUprLidDn",    "LUprLidUp",    "LUprLipDn",    "LUprLipUp",    "LwrLipFunnel",  "LwrLipRollIn",
    "LwrLipRollOut", "Pucker",      "RBrowOutUp",   "RCheekUp",     "RFrown",        "RJaw",
    "RLipCornerIn", "RLipCornerOut", "RLwrLidDn",   "RLwrLidUp",    "RLwrLipDn",     "RLwrLipUp",
    "RMidBrowDn",   "RMidBrowUp",   "RNoseUp",      "ROutBrowDn",   "RSmile",        "RUprLidDn",
    "RUprLidUp",    "RUprLipDn",    "RUprLipUp",    "StickyLips",   "UprLipFunnel",  "UprLipRollIn",
    "UprLipRollOut"};

constexpr LipVisemeWeight k_slot_0[]{{5, 1.0f}};
constexpr LipVisemeWeight k_slot_1[]{{5, 0.2f}, {6, 0.7f}};
constexpr LipVisemeWeight k_slot_2[]{{6, 1.0f}};
constexpr LipVisemeWeight k_slot_3[]{{0, 0.6f}, {5, 0.3f}};
constexpr LipVisemeWeight k_slot_4[]{{0, 0.8f}};
constexpr LipVisemeWeight k_slot_5[]{{0, 1.0f}};
constexpr LipVisemeWeight k_slot_6[]{{0, 0.2f}, {11, 0.6f}};
constexpr LipVisemeWeight k_slot_7[]{{5, 0.2f}, {8, 0.8f}};
constexpr LipVisemeWeight k_slot_8[]{{0, 0.8f}, {11, 0.2f}};
constexpr LipVisemeWeight k_slot_9[]{{0, 0.1f}, {11, 0.5f}, {15, 0.2f}};
constexpr LipVisemeWeight k_slot_10[]{{5, 0.3f}, {11, 0.6f}};
constexpr LipVisemeWeight k_slot_11[]{{1, 0.8f}, {11, 0.2f}};
constexpr LipVisemeWeight k_slot_12[]{{1, 0.5f}, {11, 0.2f}};
constexpr LipVisemeWeight k_slot_13[]{{12, 1.0f}};
constexpr LipVisemeWeight k_slot_14[]{{8, 0.5f}, {13, 0.3f}};
constexpr LipVisemeWeight k_slot_15[]{{1, 0.8f}};
constexpr LipVisemeWeight k_slot_16[]{{4, 0.9f}};
constexpr LipVisemeWeight k_slot_17[]{{3, 0.8f}};
constexpr LipVisemeWeight k_slot_18[]{{4, 0.8f}};
constexpr LipVisemeWeight k_slot_19[]{{3, 0.7f}};
constexpr LipVisemeWeight k_slot_20[]{{7, 0.8f}};
constexpr LipVisemeWeight k_slot_21[]{{14, 1.0f}};
constexpr LipVisemeWeight k_slot_22[]{{7, 1.0f}};
constexpr LipVisemeWeight k_slot_23[]{{4, 0.2f}, {14, 0.8f}};
constexpr LipVisemeWeight k_slot_24[]{{2, 1.0f}};
constexpr LipVisemeWeight k_slot_25[]{{10, 1.0f}};
constexpr LipVisemeWeight k_slot_26[]{{10, 0.9f}};
constexpr LipVisemeWeight k_slot_27[]{{10, 0.6f}, {14, 0.2f}};
constexpr LipVisemeWeight k_slot_28[]{{13, 1.0f}};
constexpr LipVisemeWeight k_slot_29[]{{15, 1.0f}};
constexpr LipVisemeWeight k_slot_30[]{{0, 0.2f}, {5, 0.4f}, {8, 0.4f}};
constexpr LipVisemeWeight k_slot_31[]{{0, 0.6f}};
constexpr LipVisemeWeight k_slot_32[]{{2, 1.0f}};
constexpr LipVisemeWeight k_slot_33[]{{4, 1.0f}};
constexpr LipVisemeWeight k_slot_34[]{{3, 1.0f}};
constexpr LipVisemeWeight k_slot_35[]{{0, 0.4f}, {3, 0.3f}};
constexpr LipVisemeWeight k_slot_36[]{{2, 0.9f}};
constexpr LipVisemeWeight k_slot_37[]{{4, 0.8f}};
constexpr LipVisemeWeight k_slot_38[]{{9, 1.0f}};
constexpr LipVisemeWeight k_slot_39[]{{3, 1.0f}};

constexpr std::array<std::span<const LipVisemeWeight>, k_lip_phoneme_count> k_slot_visemes{
    {k_slot_0,
     k_slot_1,
     k_slot_2,
     k_slot_3,
     k_slot_4,
     k_slot_5,
     k_slot_6,
     k_slot_7,
     k_slot_8,
     k_slot_9,
     k_slot_10,
     k_slot_11,
     k_slot_12,
     k_slot_13,
     k_slot_14,
     k_slot_15,
     k_slot_16,
     k_slot_17,
     k_slot_18,
     k_slot_19,
     k_slot_20,
     k_slot_21,
     k_slot_22,
     k_slot_23,
     k_slot_24,
     k_slot_25,
     k_slot_26,
     k_slot_27,
     k_slot_28,
     k_slot_29,
     k_slot_30,
     k_slot_31,
     k_slot_32,
     k_slot_33,
     k_slot_34,
     k_slot_35,
     k_slot_36,
     k_slot_37,
     k_slot_38,
     k_slot_39,
     std::span<const LipVisemeWeight>{},
     std::span<const LipVisemeWeight>{},
     std::span<const LipVisemeWeight>{}}};

constexpr LipMorphWeight k_recipe_Aah[]{{"JawOpen", 0.6f}};
constexpr LipMorphWeight k_recipe_BigAah[]{{"JawOpen", 1.0f}};
constexpr LipMorphWeight k_recipe_BMP[]{{"StickyLips", 1.0f}};
constexpr LipMorphWeight k_recipe_ChJSh[]{
    {"Pucker", 0.5f}, {"UprLipFunnel", 0.4f}, {"LwrLipFunnel", 0.4f}, {"JawOpen", 0.2f}};
constexpr LipMorphWeight k_recipe_DST[]{
    {"JawOpen", 0.2f}, {"LLipCornerOut", 0.3f}, {"RLipCornerOut", 0.3f}};
constexpr LipMorphWeight k_recipe_Eee[]{{"LSmile", 0.6f},
                                        {"RSmile", 0.6f},
                                        {"LLipCornerOut", 0.3f},
                                        {"RLipCornerOut", 0.3f},
                                        {"JawOpen", 0.15f}};
constexpr LipMorphWeight k_recipe_Eh[]{
    {"JawOpen", 0.4f}, {"LLipCornerOut", 0.2f}, {"RLipCornerOut", 0.2f}};
constexpr LipMorphWeight k_recipe_FV[]{{"LwrLipRollIn", 0.8f}, {"JawOpen", 0.1f}};
constexpr LipMorphWeight k_recipe_I[]{
    {"JawOpen", 0.3f}, {"LLipCornerOut", 0.3f}, {"RLipCornerOut", 0.3f}};
constexpr LipMorphWeight k_recipe_K[]{{"JawOpen", 0.3f}};
constexpr LipMorphWeight k_recipe_N[]{{"JawOpen", 0.2f}};
constexpr LipMorphWeight k_recipe_Oh[]{
    {"Pucker", 0.6f}, {"UprLipFunnel", 0.5f}, {"LwrLipFunnel", 0.5f}, {"JawOpen", 0.4f}};
constexpr LipMorphWeight k_recipe_OohQ[]{
    {"Pucker", 1.0f}, {"UprLipFunnel", 0.7f}, {"LwrLipFunnel", 0.7f}, {"JawOpen", 0.1f}};
constexpr LipMorphWeight k_recipe_R[]{
    {"Pucker", 0.3f}, {"UprLipFunnel", 0.3f}, {"LwrLipFunnel", 0.3f}, {"JawOpen", 0.2f}};
constexpr LipMorphWeight k_recipe_Th[]{{"JawOpen", 0.25f}};
constexpr LipMorphWeight k_recipe_W[]{
    {"Pucker", 0.8f}, {"UprLipFunnel", 0.5f}, {"LwrLipFunnel", 0.5f}};

constexpr std::array<std::span<const LipMorphWeight>, k_lip_viseme_count> k_recipes{
    {k_recipe_Aah, k_recipe_BigAah, k_recipe_BMP, k_recipe_ChJSh, k_recipe_DST, k_recipe_Eee,
     k_recipe_Eh, k_recipe_FV, k_recipe_I, k_recipe_K, k_recipe_N, k_recipe_Oh, k_recipe_OohQ,
     k_recipe_R, k_recipe_Th, k_recipe_W}};

}

std::string_view lip_phoneme_name(std::uint32_t slot) {
  if (slot >= k_lip_phoneme_count) throw std::invalid_argument("lip phoneme slot is out of range");
  return k_phonemes[slot];
}

std::string_view lip_viseme_name(std::uint32_t viseme) {
  if (viseme >= k_lip_viseme_count) throw std::invalid_argument("lip viseme is out of range");
  return k_visemes[viseme];
}

std::string_view lip_face_morph_name(std::uint32_t slot) {
  if (slot >= k_lip_face_morph_count) throw std::invalid_argument("lip face morph slot is out of range");
  return k_face_morphs[slot];
}

std::span<const LipVisemeWeight> lip_slot_visemes(std::uint32_t slot) {
  if (slot >= k_lip_phoneme_count) throw std::invalid_argument("lip phoneme slot is out of range");
  return k_slot_visemes[slot];
}

std::span<const LipMorphWeight> lip_viseme_recipe(std::uint32_t viseme) {
  if (viseme >= k_lip_viseme_count) throw std::invalid_argument("lip viseme is out of range");
  return k_recipes[viseme];
}

std::vector<LipMorphWeight> lip_slot_morphs(std::uint32_t slot) {
  std::vector<LipMorphWeight> out;
  for (const auto& viseme : lip_slot_visemes(slot)) {
    for (const auto& entry : lip_viseme_recipe(viseme.viseme)) {
      const float add = viseme.weight * entry.weight;
      const auto found = std::find_if(out.begin(), out.end(), [&](const LipMorphWeight& have) {
        return have.morph == entry.morph;
      });
      if (found == out.end())
        out.push_back({entry.morph, std::min(add, 1.0f)});
      else
        found->weight = std::min(found->weight + add, 1.0f);
    }
  }
  return out;
}

}
