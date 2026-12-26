#include "plugin_bytes.hpp"
#include "real_data_build.hpp"
#include <cstdint>
#include <cstdlib>
#include <fstream>
#include <gtest/gtest.h>
#include <sstream>
#include <stdexcept>
#include <system_error>
#include <vector>
#include <zlib.h>

namespace fo4::test {

void write_subrecord(ByteWriter& out, std::string_view signature, std::span<const std::byte> data) {
  if (data.size() > 0xFFFF) {
    write_xxxx_subrecord(out, signature, data);
    return;
  }
  out.sig(signature);
  out.u16(static_cast<std::uint16_t>(data.size()));
  out.raw(data);
}

void write_subrecord(ByteWriter& out, std::string_view signature, std::string_view data) {
  std::vector<std::byte> bytes;
  bytes.reserve(data.size());
  for (char ch : data) {
    bytes.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  }
  write_subrecord(out, signature, bytes);
}

void write_xxxx_subrecord(ByteWriter& out, std::string_view signature,
                          std::span<const std::byte> data) {
  out.sig("XXXX");
  out.u16(4);
  out.u32(static_cast<std::uint32_t>(data.size()));
  out.sig(signature);
  out.u16(0);
  out.raw(data);
}

std::size_t begin_record(ByteWriter& out, std::string_view signature, std::uint32_t flags,
                         std::uint32_t form_id, std::uint16_t form_version) {
  const auto offset = out.size();
  out.sig(signature);
  out.u32(0);
  out.u32(flags);
  out.u32(form_id);
  out.u16(0);
  out.u16(0);
  out.u16(form_version);
  out.u16(0);
  return offset;
}

void end_record(ByteWriter& out, std::size_t header_offset) {
  const auto payload = static_cast<std::uint32_t>(out.size() - (header_offset + 24));
  out.patch_u32(header_offset + 4, payload);
}

std::size_t begin_group(ByteWriter& out, std::string_view label, std::int32_t group_type) {
  const auto offset = out.size();
  out.sig("GRUP");
  out.u32(0);
  out.sig(label);
  out.i32(group_type);
  out.u16(0);
  out.u16(0);
  out.u16(0);
  out.u16(0);
  return offset;
}

void end_group(ByteWriter& out, std::size_t header_offset) {
  const auto size = static_cast<std::uint32_t>(out.size() - header_offset);
  out.patch_u32(header_offset + 4, size);
}

std::vector<std::byte> zlib_compress(std::span<const std::byte> data) {
  static const std::byte kEmpty{};
  const auto* source = data.empty() ? &kEmpty : data.data();
  uLongf bound = compressBound(static_cast<uLong>(data.size()));
  std::vector<std::byte> out(bound);
  const int rc = compress(reinterpret_cast<Bytef*>(out.data()), &bound,
                          reinterpret_cast<const Bytef*>(source),
                          static_cast<uLong>(data.size()));
  if (rc != Z_OK) {
    throw std::runtime_error("zlib compress failed");
  }
  out.resize(bound);
  return out;
}

std::vector<std::byte> make_tes4_plugin(std::uint32_t flags, float version,
                                        const std::vector<std::string>& masters) {
  ByteWriter out;
  const auto tes4 = begin_record(out, "TES4", flags, 0);
  ByteWriter hedr;
  hedr.f32(version);
  hedr.u32(0);
  hedr.u32(0x800);
  write_subrecord(out, "HEDR", hedr.bytes);
  for (const auto& master : masters) {
    write_subrecord(out, "MAST", master + '\0');
    ByteWriter data;
    data.u32(0);
    data.u32(0);
    write_subrecord(out, "DATA", data.bytes);
  }
  end_record(out, tes4);
  return out.bytes;
}

std::vector<std::byte> make_minimal_plugin() {
  ByteWriter out;
  const auto tes4 = begin_record(out, "TES4", 0, 0);
  ByteWriter hedr;
  hedr.f32(1.0f);
  hedr.u32(1);
  hedr.u32(0x800);
  write_subrecord(out, "HEDR", hedr.bytes);
  write_subrecord(out, "CNAM", std::string_view{"fo4sdk\0", 7});
  write_subrecord(out, "MAST", std::string_view{"Fallout4.esm\0", 13});
  ByteWriter data;
  data.u32(0);
  data.u32(0);
  write_subrecord(out, "DATA", data.bytes);
  end_record(out, tes4);

  const auto grup = begin_group(out, "GMST", 0);
  const auto rec = begin_record(out, "GMST", 0, 0x01000800);
  write_subrecord(out, "EDID", std::string_view{"sTest\0", 6});
  end_record(out, rec);
  end_group(out, grup);
  return out.bytes;
}

}  // namespace fo4::test

// --- real_data_build.cpp ---
namespace {

constexpr std::uint32_t k_fixed_file_info_signature = 0xFEEF04BDu;
constexpr std::uint32_t k_fixed_file_info_struct_version = 0x00010000u;
constexpr std::size_t k_fixed_file_info_prefix = 16;
constexpr std::size_t k_version_scan_chunk = std::size_t{1} << 20;

std::uint32_t read_u32_le(std::span<const std::byte> bytes, std::size_t offset) {
  std::uint32_t value = 0;
  for (std::size_t i = 0; i < 4; ++i) {
    value |= std::to_integer<std::uint32_t>(bytes[offset + i]) << (8 * i);
  }
  return value;
}

std::string parse_file_version_at(std::span<const std::byte> bytes, std::size_t at) {
  if (at + k_fixed_file_info_prefix > bytes.size()) return {};
  if (read_u32_le(bytes, at) != k_fixed_file_info_signature) return {};
  if (read_u32_le(bytes, at + 4) != k_fixed_file_info_struct_version) return {};
  const auto ms = read_u32_le(bytes, at + 8);
  const auto ls = read_u32_le(bytes, at + 12);
  return std::to_string(ms >> 16) + '.' + std::to_string(ms & 0xFFFFu) + '.' +
         std::to_string(ls >> 16) + '.' + std::to_string(ls & 0xFFFFu);
}

std::string scan_file_version_backward(std::ifstream& in, std::uintmax_t size) {
  if (size < k_fixed_file_info_prefix) return {};
  std::uintmax_t hi = size - k_fixed_file_info_prefix + 1;
  std::vector<std::byte> window;
  while (hi > 0) {
    const auto lo = hi > k_version_scan_chunk ? hi - k_version_scan_chunk : 0;
    const auto len = static_cast<std::size_t>(hi - lo) + k_fixed_file_info_prefix - 1;
    window.resize(len);
    in.seekg(static_cast<std::streamoff>(lo));
    if (!in.read(reinterpret_cast<char*>(window.data()), static_cast<std::streamsize>(len))) return {};
    for (auto at = hi; at-- > lo;) {
      if (auto version = parse_file_version_at(window, static_cast<std::size_t>(at - lo)); !version.empty()) {
        return version;
      }
    }
    hi = lo;
  }
  return {};
}

}  // namespace

std::string parse_file_version(std::span<const std::byte> bytes) {
  for (std::size_t at = 0; at < bytes.size(); ++at) {
    if (auto version = parse_file_version_at(bytes, at); !version.empty()) return version;
  }
  return {};
}

GameBuild game_build_from_version(const std::string& file_version) {
  unsigned major = 0;
  unsigned minor = 0;
  unsigned build = 0;
  char dot1 = 0;
  char dot2 = 0;
  std::istringstream in{file_version};
  if (!(in >> major >> dot1 >> minor >> dot2 >> build) || dot1 != '.' || dot2 != '.') {
    return {file_version, GameRelease::Unknown};
  }
  if (major == 1 && minor == 10 && build == 163) return {file_version, GameRelease::OG};
  if (major == 1 && minor == 10 && (build == 980 || build == 984)) return {file_version, GameRelease::NG};
  if (major == 1 && minor == 11) return {file_version, GameRelease::AE};
  return {file_version, GameRelease::Unknown};
}

GameBuild detect_game_build(const std::filesystem::path& data_dir) {
  if (const char* override_version = std::getenv("FO4_GAME_BUILD");
      override_version != nullptr && *override_version != '\0') {
    return game_build_from_version(override_version);
  }
  const auto exe = data_dir / ".." / "Fallout4.exe";
  std::error_code ec;
  const auto size = std::filesystem::file_size(exe, ec);
  if (ec) return game_build_from_version("");
  std::ifstream in{exe, std::ios::binary};
  return game_build_from_version(scan_file_version_backward(in, size));
}

bool exact_counts_known(const GameBuild& build) {
  return build.release == GameRelease::AE && build.file_version == "1.11.240.0";
}

void record_game_build(const GameBuild& build) {
  testing::Test::RecordProperty("game_build", build.file_version.empty() ? std::string{"unknown"} : build.file_version);
}
