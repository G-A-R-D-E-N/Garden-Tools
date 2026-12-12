#include "fo4/previs/psg.hpp"

#include "fo4/binary/raw.hpp"
#include "fo4/core/error.hpp"

#include <cstring>
#include <exception>
#include <string_view>
#include <utility>

namespace fo4::previs {
namespace {

constexpr std::string_view k_psg_magic = "bpsg";

}  // namespace

PsgFile parse_psg(std::span<const std::byte> data) {
  if (data.size() < k_psg_header_bytes) throw parse_error(0, "PSG is shorter than its 8-byte header");
  if (std::memcmp(data.data(), k_psg_magic.data(), k_psg_magic.size()) != 0) {
    throw parse_error(0, "PSG magic is not bpsg");
  }
  const std::uint64_t row_count = binary::raw::read_u32(data, 4);
  const std::uint64_t rows_end = k_psg_header_bytes + row_count * k_csg_row_bytes;
  if (rows_end > data.size()) throw parse_error(4, "PSG row table runs past the end of the file");
  PsgFile file;
  file.rows.reserve(static_cast<std::size_t>(row_count));
  for (std::uint64_t i = 0; i < row_count; ++i) {
    CsgRow row;
    std::memcpy(row.bytes.data(), data.data() + k_psg_header_bytes + static_cast<std::size_t>(i) * k_csg_row_bytes,
                k_csg_row_bytes);
    file.rows.push_back(row);
  }
  file.stream.assign(data.begin() + static_cast<std::ptrdiff_t>(rows_end), data.end());
  return file;
}

std::vector<std::byte> write_psg(const PsgFile& file) {
  if (file.rows.size() > 0xFFFFFFFFu) throw parse_error(0, "PSG row count exceeds u32");
  std::vector<std::byte> out(k_psg_header_bytes);
  std::memcpy(out.data(), k_psg_magic.data(), k_psg_magic.size());
  binary::raw::write_u32(out, 4, static_cast<std::uint32_t>(file.rows.size()));
  for (const auto& row : file.rows) out.insert(out.end(), row.bytes.begin(), row.bytes.end());
  out.insert(out.end(), file.stream.begin(), file.stream.end());
  return out;
}

std::vector<std::string> validate_psg(std::span<const std::byte> data) {
  PsgFile file;
  try {
    file = parse_psg(data);
  } catch (const std::exception& e) {
    return {e.what()};
  }
  if (file.rows.empty() || file.stream.empty()) return {"PSG holds no geometry"};
  std::uint64_t expected = 0;
  for (std::size_t i = 0; i < file.rows.size(); ++i) {
    const auto row = decode_csg_row(file.rows[i].bytes);
    if (row.data_offset != expected) {
      return {"PSG row " + std::to_string(i) + " starts at stream offset " + std::to_string(row.data_offset) +
              ", expected " + std::to_string(expected)};
    }
    if (!csg_vertex_stride(row)) return {};
    expected += csg_row_stream_bytes(row);
    if (expected > file.stream.size()) {
      return {"PSG row " + std::to_string(i) + " ends at stream offset " + std::to_string(expected) +
              ", past the " + std::to_string(file.stream.size()) + "-byte stream"};
    }
  }
  if (expected != file.stream.size()) {
    return {"PSG stream is " + std::to_string(file.stream.size()) + " bytes but its rows cover " +
            std::to_string(expected)};
  }
  return {};
}

CsgFile csg_from_psg(const PsgFile& file) {
  CsgFile out;
  out.rows = file.rows;
  out.chunks = deflate_csg_stream(file.stream);
  return out;
}

std::vector<std::byte> compress_psg(std::span<const std::byte> psg) {
  const auto issues = validate_psg(psg);
  if (!issues.empty()) throw parse_error(0, issues.front());
  const auto bytes = write_csg(csg_from_psg(parse_psg(psg)));
  const auto csg_issues = validate_csg(bytes);
  if (!csg_issues.empty()) throw parse_error(0, csg_issues.front());
  return bytes;
}

}  // namespace fo4::previs
