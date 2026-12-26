#include "fo4/previs/detect.hpp"
#include "fo4/core/error.hpp"
#include <algorithm>
#include <cstring>
#include <stdexcept>
#include <string_view>
#include <tuple>
#include "fo4/previs/csg.hpp"
#include "fo4/binary/raw.hpp"
#include <exception>
#include <utility>
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/record_edit.hpp"
#include "fo4/plugin_core/visit.hpp"
#include "fo4/core/signature.hpp"
#include <span>
#include <string>

namespace fo4::previs {
namespace {

constexpr std::string_view k_magic = "bcdx";
constexpr std::size_t k_header_bytes = 8;
constexpr std::size_t k_row_bytes = 16;

std::uint32_t u32le(std::span<const std::byte> data, std::size_t at) {
  std::uint32_t v = 0;
  std::memcpy(&v, data.data() + at, 4);
  return v;
}

void append_le(std::vector<std::byte>& out, std::uint32_t v) {
  out.push_back(static_cast<std::byte>(v & 0xFFu));
  out.push_back(static_cast<std::byte>((v >> 8) & 0xFFu));
  out.push_back(static_cast<std::byte>((v >> 16) & 0xFFu));
  out.push_back(static_cast<std::byte>((v >> 24) & 0xFFu));
}

std::uint64_t pack_key(const CdxCellKey& key) noexcept {
  return static_cast<std::uint64_t>(key.form) << 32u | key.grid;
}

}  // namespace

CdxFile parse_cdx(std::span<const std::byte> data) {
  if (data.size() < k_header_bytes) throw parse_error(0, "CDX is shorter than its header");
  for (std::size_t i = 0; i < 4; ++i) {
    if (std::to_integer<char>(data[i]) != k_magic[i]) throw parse_error(0, "CDX has a bad magic");
  }
  const auto count = u32le(data, 4);
  const std::uint64_t want = k_header_bytes + std::uint64_t{k_row_bytes} * count;
  if (want != data.size()) throw parse_error(4, "CDX count does not match its size");
  CdxFile file;
  file.rows.reserve(count);
  for (std::uint64_t i = 0; i < count; ++i) {
    const std::size_t at = k_header_bytes + static_cast<std::size_t>(i) * k_row_bytes;
    file.rows.push_back(CdxRow{u32le(data, at), u32le(data, at + 4), u32le(data, at + 8),
                               u32le(data, at + 12)});
  }
  return file;
}

std::vector<std::byte> write_cdx(const CdxFile& file) {
  if (file.rows.size() > 0xFFFFFFFFu) throw parse_error(0, "CDX row count exceeds u32");
  std::vector<std::byte> out;
  out.reserve(k_header_bytes + file.rows.size() * k_row_bytes);
  for (const char c : k_magic) out.push_back(static_cast<std::byte>(c));
  append_le(out, static_cast<std::uint32_t>(file.rows.size()));
  for (const auto& row : file.rows) {
    append_le(out, row.key);
    append_le(out, row.form);
    append_le(out, row.value);
    append_le(out, row.extra);
  }
  return out;
}

std::uint8_t cdx_kind(std::uint32_t key) noexcept {
  return static_cast<std::uint8_t>(key & 0xFFu);
}

bool cdx_kind_is_interior(std::uint32_t key) noexcept {
  return cdx_kind(key) >= k_cdx_interior_kind_min;
}

CdxGrid decode_cdx_grid(std::uint32_t key) noexcept {
  const auto raw_x = static_cast<std::int32_t>((key >> 12u) & 0xFFFu);
  const auto raw_y = static_cast<std::int32_t>(key & 0xFFFu);
  return CdxGrid{raw_x >= 0x800 ? raw_x - 0x1000 : raw_x, raw_y >= 0x800 ? raw_y - 0x1000 : raw_y};
}

std::uint32_t encode_cdx_grid(const CdxGrid& grid) noexcept {
  return (static_cast<std::uint32_t>(grid.x) & 0xFFFu) << 12u |
         (static_cast<std::uint32_t>(grid.y) & 0xFFFu);
}

std::vector<CdxRow> build_exterior_oc_cdx_rows(std::uint32_t world_form,
                                               std::uint32_t cell_form,
                                               const CdxGrid& grid,
                                               std::span<const std::uint32_t> oc_mesh_ids) {
  std::vector<std::uint32_t> ids(oc_mesh_ids.begin(), oc_mesh_ids.end());
  std::sort(ids.begin(), ids.end());
  ids.erase(std::unique(ids.begin(), ids.end()), ids.end());
  const std::uint32_t key = (encode_cdx_grid(grid) << 8u) | k_cdx_kind_exterior_oc;
  std::vector<CdxRow> rows;
  rows.reserve(ids.size());
  for (const auto id : ids) rows.push_back(CdxRow{key, world_form, id, cell_form});
  return rows;
}

std::vector<CdxRow> find_cdx_rows(const CdxFile& file, const CdxCellKey& key) {
  std::vector<CdxRow> out;
  const auto at = std::lower_bound(file.rows.begin(), file.rows.end(), key,
                                   [](const CdxRow& row, const CdxCellKey& want) {
                                     return row.form < want.form ||
                                            (row.form == want.form && (row.key >> 8u) < want.grid);
                                   });
  for (auto it = at; it != file.rows.end() && it->form == key.form && (it->key >> 8u) == key.grid;
       ++it) {
    out.push_back(*it);
  }
  return out;
}

void merge_cdx_row(CdxFile& file, const CdxRow& row) {
  const auto at = std::lower_bound(file.rows.begin(), file.rows.end(), row,
                                   [](const CdxRow& left, const CdxRow& right) {
                                     return left.form < right.form ||
                                            (left.form == right.form && left.key < right.key);
                                   });
  if (at != file.rows.end() && at->form == row.form && at->key == row.key) {
    *at = row;
    return;
  }
  file.rows.insert(at, row);
}

void replace_cdx_rows(CdxFile& file, std::span<const CdxRow> rows) {
  if (rows.empty()) return;
  for (const auto& row : rows) {
    if (row.form != rows.front().form || row.key != rows.front().key) {
      throw std::invalid_argument("replace_cdx_rows: rows must share one (form, key)");
    }
  }
  const auto order = [](const CdxRow& left, const CdxRow& right) {
    return left.form < right.form || (left.form == right.form && left.key < right.key);
  };
  const auto [first, last] = std::equal_range(file.rows.begin(), file.rows.end(), rows.front(), order);
  const auto at = file.rows.erase(first, last);
  file.rows.insert(at, rows.begin(), rows.end());
}

CdxIndex::CdxIndex(const CdxFile& file) {
  keys_.reserve(file.rows.size() / 4 + 1);
  for (const auto& row : file.rows) {
    keys_.insert(pack_key(CdxCellKey{row.form, row.key >> 8u}));
  }
}

bool CdxIndex::contains(const CdxCellKey& key) const noexcept {
  return keys_.contains(pack_key(key));
}

bool CdxIndex::has_exterior_row(std::uint32_t world_form, const CdxGrid& grid) const noexcept {
  return contains(CdxCellKey{world_form, encode_cdx_grid(grid)});
}

bool CdxIndex::has_interior_row(std::uint32_t cell_form) const noexcept {
  return contains(CdxCellKey{cell_form, 0});
}

std::vector<std::string> validate_cdx(std::span<const std::byte> data) {
  CdxFile file;
  try {
    file = parse_cdx(data);
  } catch (const std::exception& e) {
    return {e.what()};
  }
  std::vector<std::string> issues;
  for (std::size_t i = 1; i < file.rows.size(); ++i) {
    const auto& a = file.rows[i - 1];
    const auto& b = file.rows[i];
    if (std::tie(b.form, b.key) < std::tie(a.form, a.key)) {
      issues.push_back("CDX rows are not ascending by (form, key)");
      break;
    }
  }
  for (const auto& row : file.rows) {
    if (!cdx_kind_is_interior(row.key)) continue;
    if ((row.key >> 8u) != 0) {
      issues.push_back("CDX interior row carries a nonzero grid");
      break;
    }
  }
  return issues;
}

}  // namespace fo4::previs


// --- merged from psg.cpp ---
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


// --- merged from stamp.cpp ---
namespace fo4::previs {
namespace {

constexpr auto k_cell = Signature::from_string("CELL");
constexpr auto k_xcri = Signature::from_string("XCRI");
constexpr auto k_rvis = Signature::from_string("RVIS");

bool set_whole_subrecord(Plugin& plugin,
                         const FormKey& record_key,
                         Signature signature,
                         std::span<const std::byte> data) {
  bool found = false;
  bool changed = false;
  visit_records(plugin, [&](Record& record) {
    if (found || record.header.signature != k_cell || record.form_key != record_key) return;
    found = true;
    require_decodable(record);
    for (auto& sub : record.subrecords) {
      if (sub.signature != signature) continue;
      const std::span<const std::byte> next{sub.data};
      if (next.size() == data.size() &&
          (data.empty() || std::memcmp(next.data(), data.data(), data.size()) == 0)) {
        return;
      }
      sub.data.assign(data.begin(), data.end());
      record.original_range.clear();
      plugin.original_range.clear();
      changed = true;
      return;
    }
    Subrecord sub;
    sub.signature = signature;
    sub.data.assign(data.begin(), data.end());
    record.subrecords.push_back(std::move(sub));
    record.original_range.clear();
    plugin.original_range.clear();
    changed = true;
  });
  return found;
}

std::vector<std::byte> encode_u16_stamp(std::uint16_t value) {
  return {static_cast<std::byte>(value & 0xFFu),
          static_cast<std::byte>((value >> 8) & 0xFFu)};
}

std::vector<std::byte> encode_rvis(RawFormId root) {
  const auto value = root.value();
  return {static_cast<std::byte>(value & 0xFFu), static_cast<std::byte>((value >> 8) & 0xFFu),
          static_cast<std::byte>((value >> 16) & 0xFFu), static_cast<std::byte>((value >> 24) & 0xFFu)};
}

}  // namespace

void raise_cell_form_version(Plugin& plugin, const FormKey& cell_key) {
  auto* cell = fo4::detail::find_mutable_record(plugin, cell_key);
  if (cell == nullptr || cell->header.signature != k_cell || cell->header.form_version >= k_xcri_min_form_version) {
    return;
  }
  if (cell->header.form_version < 84) {
    for (auto& sub : cell->subrecords) {
      if (sub.signature == Signature::from_string("XOWN")) {
        // Below form version 84 the game reads XOWN as the owner FormID alone.
        sub.data.resize(4);
        sub.data.resize(12);
      } else if (sub.signature == Signature::from_string("XCLL") && cell->header.form_version < 30 && sub.data.size() >= 64) {
        // From form version 30 the XCLL ambient block holds 8 more bytes at offset 64.
        sub.data.insert(sub.data.begin() + 64, 8, std::byte{0});
      }
    }
  }
  cell->header.form_version = 131;
  fo4::detail::mark_record_modified(plugin, *cell);
}

StampStatus stamp_cell_previs(Plugin& plugin, const FormKey& cell_key, const StampRequest& req) {
  assign_record_form_keys(plugin);
  if (!req.xcri.refs.empty() && req.xcri.one_word_refs) return StampStatus::form_version_unsupported;
  raise_cell_form_version(plugin, cell_key);
  const auto k_pcmb = Signature::from_string("PCMB");
  const auto k_visi = Signature::from_string("VISI");
  if (!set_whole_subrecord(plugin, cell_key, k_pcmb, encode_u16_stamp(req.pcmb_stamp))) {
    return StampStatus::record_missing;
  }
  if (!set_whole_subrecord(plugin, cell_key, k_visi, encode_u16_stamp(req.visi_stamp))) {
    return StampStatus::record_missing;
  }

  const auto xcri = write_xcri_bytes(req.xcri);
  if (!set_whole_subrecord(plugin, cell_key, k_xcri, xcri)) return StampStatus::record_missing;

  if (req.rvis_root) {
    const auto rvis = encode_rvis(*req.rvis_root);
    if (!set_whole_subrecord(plugin, cell_key, k_rvis, rvis)) return StampStatus::subrecord_error;
  }

  return StampStatus::ok;
}

}  // namespace fo4::previs

