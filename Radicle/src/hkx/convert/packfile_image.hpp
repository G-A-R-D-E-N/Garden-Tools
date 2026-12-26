#pragma once

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <map>
#include <span>
#include <string>
#include <utility>
#include <vector>

namespace fo4::hkx::packfile_image {

using Bytes = std::vector<std::byte>;

constexpr std::size_t kHeaderSize = 0x40;
constexpr std::size_t kSectionHeaderSize = 0x40;
constexpr std::size_t kTagSize = 20;
constexpr std::size_t kTailSize = 16;
constexpr std::size_t kMaxSections = 64;
constexpr std::uint32_t kMagicLow = 0x57E0E057u;
constexpr std::uint32_t kMagicHigh = 0x10C0C010u;
constexpr std::uint32_t kFileVersion = 11;
constexpr std::uint32_t kMaxOffset = 0x7FFFFFFFu;

struct Refused {
  std::string reason;
};

[[noreturn]] inline void refuse(std::string reason) { throw Refused{std::move(reason)}; }

inline std::uint32_t get16(std::span<const std::byte> b, std::size_t at) {
  return static_cast<std::uint32_t>(b[at]) | (static_cast<std::uint32_t>(b[at + 1]) << 8);
}

inline std::uint32_t get32(std::span<const std::byte> b, std::size_t at) {
  return static_cast<std::uint32_t>(b[at]) | (static_cast<std::uint32_t>(b[at + 1]) << 8) |
         (static_cast<std::uint32_t>(b[at + 2]) << 16) | (static_cast<std::uint32_t>(b[at + 3]) << 24);
}

inline void put32(Bytes& b, std::size_t at, std::uint32_t value) {
  for (std::size_t i = 0; i < 4; ++i) b[at + i] = static_cast<std::byte>((value >> (8 * i)) & 0xFFu);
}

inline void append32(Bytes& b, std::uint32_t value) {
  b.resize(b.size() + 4);
  put32(b, b.size() - 4, value);
}

inline std::size_t round_up(std::size_t value, std::size_t to) {
  return to <= 1 ? value : (value + to - 1) / to * to;
}

inline void pad16(Bytes& b) { b.resize(round_up(b.size(), 16), std::byte{0xFF}); }

struct Section {
  std::array<std::byte, kTagSize> tag_bytes{};
  std::array<std::byte, kTailSize> tail{};
  std::string tag;
  Bytes data;
  Bytes local;
  Bytes global;
  Bytes virt;
  Bytes exports;
  Bytes imports;
};

struct Image {
  std::array<std::byte, kHeaderSize> header{};
  Bytes predicates;
  std::array<std::byte, 4> rules{};
  std::uint32_t contents_offset{0};
  std::uint32_t contents_section{0};
  std::vector<Section> sections;
};

inline void check_header(std::span<const std::byte> in, bool allow_reused_padding = false) {
  if (in.size() < kHeaderSize) refuse("the file is shorter than a packfile header");
  if (get32(in, 0) != kMagicLow || get32(in, 4) != kMagicHigh) refuse("the packfile magic is wrong");
  if (get32(in, 0xC) != kFileVersion) refuse("the packfile version is not 11");
  const auto width = static_cast<unsigned>(in[0x10]);
  if ((width != 4 && width != 8) || in[0x11] != std::byte{1} || (in[0x12] != std::byte{0} && !(allow_reused_padding && in[0x12] == std::byte{1})) || in[0x13] != std::byte{1}) {
    refuse("the layout rules are not a little-endian 4 or 8 byte pointer with canonical packing");
  }
}

inline Image read_image(std::span<const std::byte> in, bool allow_reused_padding = false) {
  check_header(in, allow_reused_padding);
  Image image;
  std::copy_n(in.begin(), kHeaderSize, image.header.begin());
  std::copy_n(in.begin() + 0x10, 4, image.rules.begin());
  image.contents_section = get32(in, 0x18);
  image.contents_offset = get32(in, 0x1C);
  const std::size_t count = get32(in, 0x14);
  const std::size_t table_at = kHeaderSize + get16(in, 0x3E);
  if (count == 0 || count > kMaxSections) refuse("the section count is not between 1 and 64");
  if (table_at > in.size() || (in.size() - table_at) / kSectionHeaderSize < count) {
    refuse("the section table runs past the end of the file");
  }
  image.predicates.assign(in.begin() + static_cast<std::ptrdiff_t>(kHeaderSize),
                          in.begin() + static_cast<std::ptrdiff_t>(table_at));
  for (std::size_t i = 0; i < count; ++i) {
    const std::size_t at = table_at + i * kSectionHeaderSize;
    Section section;
    std::copy_n(in.begin() + static_cast<std::ptrdiff_t>(at), kTagSize, section.tag_bytes.begin());
    std::copy_n(in.begin() + static_cast<std::ptrdiff_t>(at + 0x30), kTailSize, section.tail.begin());
    for (const std::byte c : section.tag_bytes) {
      if (c == std::byte{0}) break;
      section.tag.push_back(static_cast<char>(c));
    }
    const std::size_t start = get32(in, at + 0x14);
    std::array<std::size_t, 6> marks{};
    for (std::size_t k = 0; k < marks.size(); ++k) {
      marks[k] = get32(in, at + 0x18 + 4 * k);
      if (k > 0 && marks[k] < marks[k - 1]) refuse("section " + section.tag + " has marks out of order");
    }
    if (start > in.size() || marks[5] > in.size() - start) refuse("section " + section.tag + " runs past the end of the file");
    const auto slice = [&](std::size_t from, std::size_t to) {
      return Bytes(in.begin() + static_cast<std::ptrdiff_t>(start + from), in.begin() + static_cast<std::ptrdiff_t>(start + to));
    };
    section.data = slice(0, marks[0]);
    section.local = slice(marks[0], marks[1]);
    section.global = slice(marks[1], marks[2]);
    section.virt = slice(marks[2], marks[3]);
    section.exports = slice(marks[3], marks[4]);
    section.imports = slice(marks[4], marks[5]);
    image.sections.push_back(std::move(section));
  }
  return image;
}

inline Bytes write_image(const Image& image) {
  Bytes out(image.header.begin(), image.header.end());
  std::copy(image.rules.begin(), image.rules.end(), out.begin() + 0x10);
  put32(out, 0x1C, image.contents_offset);
  out.insert(out.end(), image.predicates.begin(), image.predicates.end());
  const std::size_t table_at = out.size();
  out.resize(table_at + image.sections.size() * kSectionHeaderSize, std::byte{0});
  for (std::size_t i = 0; i < image.sections.size(); ++i) {
    const Section& section = image.sections[i];
    pad16(out);
    const std::size_t start = out.size();
    std::array<std::uint32_t, 6> marks{};
    const auto part = [&](const Bytes& bytes, std::size_t slot, bool pad) {
      out.insert(out.end(), bytes.begin(), bytes.end());
      if (pad) pad16(out);
      marks[slot] = static_cast<std::uint32_t>(out.size() - start);
    };
    part(section.data, 0, true);
    part(section.local, 1, true);
    part(section.global, 2, true);
    part(section.virt, 3, true);
    part(section.exports, 4, false);
    part(section.imports, 5, false);
    const std::size_t at = table_at + i * kSectionHeaderSize;
    std::copy(section.tag_bytes.begin(), section.tag_bytes.end(), out.begin() + static_cast<std::ptrdiff_t>(at));
    put32(out, at + 0x14, static_cast<std::uint32_t>(start));
    for (std::size_t k = 0; k < marks.size(); ++k) put32(out, at + 0x18 + 4 * k, marks[k]);
    std::copy(section.tail.begin(), section.tail.end(), out.begin() + static_cast<std::ptrdiff_t>(at + 0x30));
  }
  return out;
}

template <std::size_t N>
std::vector<std::array<std::uint32_t, N>> rows_of(const Bytes& raw, const std::string& what) {
  constexpr std::size_t kEntry = N * 4;
  const std::size_t whole = raw.size() - raw.size() % kEntry;
  for (std::size_t i = whole; i < raw.size(); ++i) {
    if (raw[i] != std::byte{0xFF}) refuse(what + " ends in a partial entry");
  }
  std::vector<std::array<std::uint32_t, N>> rows;
  for (std::size_t at = 0; at < whole; at += kEntry) {
    std::array<std::uint32_t, N> row{};
    bool filler = true;
    for (std::size_t n = 0; n < N; ++n) {
      row[n] = get32(raw, at + 4 * n);
      if (row[n] != 0xFFFFFFFFu) filler = false;
    }
    if (filler) continue;
    for (const std::uint32_t value : row) {
      if (value > kMaxOffset) refuse(what + " holds a value out of range");
    }
    rows.push_back(row);
  }
  return rows;
}

template <std::size_t N>
inline Bytes bytes_of(const std::vector<std::array<std::uint32_t, N>>& rows) {
  Bytes out;
  for (const auto& row : rows) {
    for (const std::uint32_t value : row) append32(out, value);
  }
  return out;
}

struct NameRecord {
  std::uint32_t signature;
  std::string name;
};

inline std::map<std::uint32_t, NameRecord> parse_class_names(const Bytes& blob) {
  std::map<std::uint32_t, NameRecord> out;
  std::size_t at = 0;
  while (at + 5 < blob.size()) {
    std::size_t end = at + 5;
    while (end < blob.size() && blob[end] != std::byte{0}) ++end;
    if (end == blob.size()) break;
    if (blob[at + 4] != std::byte{9}) refuse("the class name table has a record without the 0x09 separator");
    NameRecord record;
    record.signature = get32(blob, at);
    for (std::size_t i = at + 5; i < end; ++i) record.name.push_back(static_cast<char>(blob[i]));
    out.emplace(static_cast<std::uint32_t>(at + 5), std::move(record));
    at = end + 1;
  }
  for (std::size_t i = at; i < blob.size(); ++i) {
    if (blob[i] != std::byte{0xFF}) refuse("the class name table has trailing bytes");
  }
  return out;
}

}  // namespace fo4::hkx::packfile_image
