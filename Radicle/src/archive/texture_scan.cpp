#include "fo4/archive/texture_scan.hpp"

#include "fo4/archive/ba2_compat.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/texture/dds.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <optional>
#include <string>
#include <utility>

namespace fo4::archive {
namespace {

namespace fs = std::filesystem;

constexpr std::size_t k_header_bytes = 148;
constexpr std::uint32_t k_four_cc_dx10 = 0x30315844;
constexpr std::uint32_t k_four_cc_dxt2 = 0x32545844;
constexpr std::uint32_t k_four_cc_dxt4 = 0x34545844;
constexpr std::uint32_t k_ddpf_four_cc = 0x4;
constexpr std::uint32_t k_ddsd_pitch = 0x8;
constexpr std::uint32_t k_ddsd_mip_count = 0x20000;
constexpr std::uint32_t k_ddsd_linear_size = 0x80000;
constexpr std::uint32_t k_caps_mipmap = 0x400000;
constexpr std::uint32_t k_caps2_cube_map = 0x200;
constexpr std::uint32_t k_caps2_all_faces = 0xFC00;
constexpr std::uint32_t k_caps2_volume = 0x200000;
constexpr std::uint32_t k_misc_cube = 0x4;
constexpr std::uint8_t k_private_dxgi_floor = 0xF0;

std::string lower(std::string_view text) {
  std::string out(text);
  std::ranges::transform(out, out.begin(), [](unsigned char ch) { return static_cast<char>(std::tolower(ch)); });
  return out;
}

bool ends_with(std::string_view text, std::string_view suffix) {
  return text.size() >= suffix.size() && text.substr(text.size() - suffix.size()) == suffix;
}

std::uint32_t u32(std::span<const std::uint8_t> bytes, std::size_t offset) {
  return static_cast<std::uint32_t>(bytes[offset]) | (static_cast<std::uint32_t>(bytes[offset + 1]) << 8U) |
         (static_cast<std::uint32_t>(bytes[offset + 2]) << 16U) |
         (static_cast<std::uint32_t>(bytes[offset + 3]) << 24U);
}

std::string hex(std::uint32_t value) {
  constexpr std::string_view digits = "0123456789ABCDEF";
  std::string out = "0x";
  for (int shift = 28; shift >= 0; shift -= 4) out.push_back(digits[(value >> shift) & 0xFU]);
  return out;
}

struct Sink {
  std::vector<TextureFinding>& out;
  std::string archive;
  std::string path;

  void add(std::string code, TextureSeverity severity, std::string message) {
    out.push_back(TextureFinding{std::move(code), severity, archive, path, std::move(message)});
  }
};

bool is_power_of_two(unsigned value) { return std::has_single_bit(value); }

// Invariant: a side of 1 or 2 is a power of two and always legal; any other side must be a multiple of 4 for a block format.
bool unaligned(unsigned side) { return side % 4 != 0 && !is_power_of_two(side); }

// Must return false when the format cannot be used at all, so size rules are skipped.
bool check_format(Sink& sink, std::uint8_t dxgi, const texture::DdsFormatInfo* format) {
  if (dxgi >= k_private_dxgi_floor || format == nullptr) {
    sink.add("DDS_UNSUPPORTED_FORMAT", TextureSeverity::error,
             "DXGI format " + std::to_string(dxgi) + " is not a format Fallout 4 can load.");
    return false;
  }
  if (dxgi == 85 || dxgi == 86 || dxgi == 115) {
    sink.add("DDS_LEGACY_FORMAT", TextureSeverity::warning,
             std::string(format->name) + " is a 16-bit packed format that shipped Fallout 4 textures do not use.");
  }
  return true;
}

struct Surface {
  unsigned width{};
  unsigned height{};
  unsigned mip_count{};
  bool cube{};
  const texture::DdsFormatInfo* format{};
};

void check_surface(Sink& sink, const Surface& surface, const TextureScanOptions& options) {
  const auto bc = surface.format->is_block_compressed();
  const auto size_text = std::to_string(surface.width) + "x" + std::to_string(surface.height);
  if (bc && (unaligned(surface.width) || unaligned(surface.height))) {
    sink.add("DDS_NOT_BLOCK_ALIGNED", TextureSeverity::error,
             size_text + " is not a multiple of 4 and " + std::string(surface.format->name) +
                 " stores 4x4 blocks.");
  } else if (bc && (!is_power_of_two(surface.width) || !is_power_of_two(surface.height))) {
    sink.add("DDS_NOT_POWER_OF_TWO", TextureSeverity::warning,
             size_text + " is not a power of two; " + std::string(surface.format->name) +
                 " textures of this size are not shipped in vanilla.");
  }
  if (surface.cube && surface.width != surface.height) {
    sink.add("DDS_CUBEMAP_INCONSISTENT", TextureSeverity::error,
             "cubemap faces must be square but the texture is " + size_text + ".");
  }

  const auto longest = std::max(surface.width, surface.height);
  if (options.large_dimension != 0 && longest > options.large_dimension) {
    sink.add("DDS_LARGE_TEXTURE", TextureSeverity::warning,
             size_text + " exceeds the " + std::to_string(options.large_dimension) + " pixel limit.");
  }

  const auto chain = static_cast<unsigned>(std::bit_width(longest));
  const auto path = lower(sink.path);
  if (surface.mip_count > chain) {
    sink.add("DDS_MIP_COUNT_MISMATCH", TextureSeverity::error,
             std::to_string(surface.mip_count) + " mips declared but a " + size_text + " texture has at most " +
                 std::to_string(chain) + ".");
  } else if (surface.mip_count == 1 && longest > 4 && path.find("interface") == std::string::npos) {
    sink.add("DDS_NO_MIPMAPS", TextureSeverity::warning,
             size_text + " has a single mip level; it will shimmer at a distance.");
  } else if (surface.mip_count > 1 && surface.mip_count + 2 < chain) {
    sink.add("DDS_MIP_CHAIN_INCOMPLETE", TextureSeverity::warning,
             std::to_string(surface.mip_count) + " mips stop above 4x4; a " + size_text + " chain has " +
                 std::to_string(chain) + ".");
  }

  if (ends_with(path, "_n.dds")) {
    const auto dxgi = surface.format->dxgi;
    const auto good = dxgi == 82 || dxgi == 83 || dxgi == 70 || dxgi == 71 || dxgi == 72;
    if (!good) {
      sink.add("DDS_NORMAL_MAP_FORMAT", TextureSeverity::warning,
               "normal map is " + std::string(surface.format->name) + "; BC5 (or BC1) is expected.");
    }
  }
}

void check_dds_flags(Sink& sink, std::span<const std::uint8_t> header, const texture::DdsInfo& info) {
  const auto flags = u32(header, 8);
  const auto pitch = u32(header, 20);
  const auto raw_mips = u32(header, 28);
  const auto caps = u32(header, 108);
  const auto caps2 = u32(header, 112);
  const auto pf_flags = u32(header, 80);
  const auto four_cc = u32(header, 84);
  const bool dx10 = (pf_flags & k_ddpf_four_cc) != 0 && four_cc == k_four_cc_dx10;

  if ((pf_flags & k_ddpf_four_cc) != 0 && (four_cc == k_four_cc_dxt2 || four_cc == k_four_cc_dxt4)) {
    sink.add("DDS_LEGACY_FORMAT", TextureSeverity::warning,
             "premultiplied-alpha DXT2/DXT4 is read as DXT3/DXT5 and shows dark fringes.");
  }

  const bool cube_caps = (caps2 & k_caps2_cube_map) != 0;
  if (cube_caps && (caps2 & k_caps2_all_faces) != k_caps2_all_faces) {
    sink.add("DDS_CUBEMAP_INCONSISTENT", TextureSeverity::error,
             "cubemap caps2 " + hex(caps2) + " does not list all six faces.");
  } else if (cube_caps && (caps2 & k_caps2_volume) != 0) {
    sink.add("DDS_CUBEMAP_INCONSISTENT", TextureSeverity::error, "cubemap and volume flags are both set.");
  } else if (dx10 && ((u32(header, 136) & k_misc_cube) != 0) != cube_caps) {
    sink.add("DDS_CUBEMAP_INCONSISTENT", TextureSeverity::error,
             "the DX10 cube flag and the caps2 cubemap flag disagree.");
  }

  const bool mip_flagged = (caps & k_caps_mipmap) != 0 || (flags & k_ddsd_mip_count) != 0;
  if (raw_mips > 1 && !mip_flagged) {
    sink.add("DDS_MIP_FLAGS_MISMATCH", TextureSeverity::warning,
             std::to_string(raw_mips) + " mips are declared but neither the mipmap caps nor the mip count flag is set.");
  } else if (raw_mips <= 1 && (caps & k_caps_mipmap) != 0) {
    sink.add("DDS_MIP_FLAGS_MISMATCH", TextureSeverity::warning,
             "the mipmap caps are set but the header declares " + std::to_string(raw_mips) + " mip level.");
  }

  if (info.format.is_block_compressed()) {
    const auto expected = static_cast<std::uint64_t>(info.mip_size(0));
    if ((flags & k_ddsd_linear_size) != 0 && pitch != 0 && pitch != expected) {
      sink.add("DDS_PITCH_MISMATCH", TextureSeverity::warning,
               "linear size " + std::to_string(pitch) + " does not match the " + std::to_string(expected) +
                   " bytes of the top mip.");
    }
  } else if ((flags & k_ddsd_pitch) != 0 && pitch != 0 &&
             pitch < static_cast<std::uint64_t>(info.width) * static_cast<std::uint64_t>(info.format.pixel_bytes)) {
    sink.add("DDS_PITCH_MISMATCH", TextureSeverity::warning,
             "row pitch " + std::to_string(pitch) + " is smaller than one row of " + std::to_string(info.width) +
                 " pixels.");
  }
}

}  // namespace

std::string_view texture_severity_name(TextureSeverity severity) noexcept {
  switch (severity) {
    case TextureSeverity::info: return "info";
    case TextureSeverity::warning: return "warning";
    case TextureSeverity::error: return "error";
  }
  return "info";
}

std::vector<TextureFinding> scan_dds_header(std::span<const std::uint8_t> header,
                                            std::uint64_t file_size,
                                            std::string_view path,
                                            const TextureScanOptions& options) {
  std::vector<TextureFinding> out;
  Sink sink{out, {}, std::string(path)};

  texture::DdsInfo info;
  try {
    info = texture::read_dds(header);
  } catch (const texture::dds_error& error) {
    sink.add(error.type() == "UnsupportedFormat" ? "DDS_UNSUPPORTED_FORMAT" : "DDS_INVALID_HEADER",
             TextureSeverity::error, error.what());
    return out;
  } catch (const std::exception& error) {
    sink.add("DDS_INVALID_HEADER", TextureSeverity::error, error.what());
    return out;
  }

  if (!check_format(sink, info.dxgi_format(), &info.format)) return out;
  check_surface(sink,
                Surface{static_cast<unsigned>(info.width), static_cast<unsigned>(info.height),
                        static_cast<unsigned>(info.mip_count), info.is_cube_map, &info.format},
                options);
  check_dds_flags(sink, header, info);

  if (info.depth > 1) return out;
  try {
    const auto needed = static_cast<std::uint64_t>(info.data_offset) + static_cast<std::uint64_t>(info.payload_size());
    if (file_size < needed) {
      sink.add("DDS_DATA_TRUNCATED", TextureSeverity::error,
               "file is " + std::to_string(file_size) + " bytes but its header needs " + std::to_string(needed) + ".");
    } else if (file_size > needed) {
      sink.add("DDS_DATA_TRAILING", TextureSeverity::warning,
               std::to_string(file_size - needed) + " bytes follow the last mip the header describes.");
    }
  } catch (const texture::dds_error& error) {
    sink.add("DDS_INVALID_HEADER", TextureSeverity::error, error.what());
  }
  return out;
}

std::vector<TextureFinding> scan_ba2_texture_entry(const Ba2EntryInfo& entry,
                                                   std::string_view archive,
                                                   const TextureScanOptions& options) {
  std::vector<TextureFinding> out;
  Sink sink{out, std::string(archive), entry.path};
  const auto& info = entry.texture;

  if (info.width == 0 || info.height == 0 || info.mip_count == 0 || entry.chunks.empty()) {
    sink.add("BA2_TEXTURE_INFO_INVALID", TextureSeverity::error,
             "entry has " + std::to_string(info.width) + "x" + std::to_string(info.height) + ", " +
                 std::to_string(info.mip_count) + " mips and " + std::to_string(entry.chunks.size()) + " chunks.");
    return out;
  }
  const auto format = info.dxgi_format >= k_private_dxgi_floor ? std::nullopt : texture::lookup_format(info.dxgi_format);
  if (!check_format(sink, info.dxgi_format, format ? &*format : nullptr)) return out;

  if (info.tile_mode != k_ba2_pc_linear_tile_mode) {
    sink.add("BA2_DX10_NON_PC_TILE_MODE", TextureSeverity::warning,
             "tile mode " + std::to_string(info.tile_mode) + " is not the PC linear mode 8; console-tiled data can corrupt or crash.");
  }
  const bool cube = (info.flags & 0x1U) != 0;
  check_surface(sink, Surface{info.width, info.height, info.mip_count, cube, &*format}, options);

  const auto mip_bytes = [&](unsigned mip) {
    const auto shift = std::min(mip, 31U);
    return static_cast<std::uint64_t>(texture::mip_size(*format, info.width >> shift, info.height >> shift));
  };
  std::uint64_t expected = 0;
  for (unsigned mip = 0; mip < info.mip_count; ++mip) expected += mip_bytes(mip);
  if (cube) expected *= 6;
  std::uint64_t stored = 0;
  for (const auto& chunk : entry.chunks) stored += chunk.unpacked_size;
  if (stored < expected) {
    sink.add("BA2_CHUNK_SIZE_MISMATCH", TextureSeverity::error,
             "chunks hold " + std::to_string(stored) + " bytes but " + std::string(format->name) + " " +
                 std::to_string(info.width) + "x" + std::to_string(info.height) + " with " +
                 std::to_string(info.mip_count) + " mips needs " + std::to_string(expected) + ".");
  } else if (stored > expected) {
    sink.add("BA2_CHUNK_SIZE_MISMATCH", TextureSeverity::warning,
             "chunks hold " + std::to_string(stored) + " bytes but the entry info describes " +
                 std::to_string(expected) + ".");
  }

  unsigned next_mip = 0;
  bool ranges_ok = true;
  for (const auto& chunk : entry.chunks) {
    if (static_cast<unsigned>(chunk.mip_first) != next_mip || chunk.mip_last < chunk.mip_first) {
      ranges_ok = false;
      break;
    }
    next_mip = static_cast<unsigned>(chunk.mip_last) + 1;
  }
  if (ranges_ok && next_mip != static_cast<unsigned>(info.mip_count)) ranges_ok = false;
  if (!ranges_ok) {
    sink.add("BA2_CHUNK_MIP_RANGE", TextureSeverity::warning,
             "chunk mip ranges do not cover mips 0 to " + std::to_string(info.mip_count - 1) + " in order across " +
                 std::to_string(entry.chunks.size()) + " chunks.");
  } else if (stored == expected && !cube) {
    for (std::size_t index = 0; index < entry.chunks.size(); ++index) {
      const auto& chunk = entry.chunks[index];
      std::uint64_t want = 0;
      for (unsigned mip = chunk.mip_first; mip <= static_cast<unsigned>(chunk.mip_last); ++mip) want += mip_bytes(mip);
      if (chunk.unpacked_size != want) {
        sink.add("BA2_CHUNK_SIZE_MISMATCH", TextureSeverity::warning,
                 "chunk " + std::to_string(index) + " holds " + std::to_string(chunk.unpacked_size) +
                     " bytes but mips " + std::to_string(chunk.mip_first) + " to " + std::to_string(chunk.mip_last) +
                     " need " + std::to_string(want) + ".");
        break;
      }
    }
  }
  return out;
}

namespace {

class Collector {
public:
  Collector(TextureScanResult& result, const TextureScanOptions& options) : result_(result), options_(options) {}

  void add(std::vector<TextureFinding> findings) {
    for (auto& finding : findings) {
      switch (finding.severity) {
        case TextureSeverity::error: ++result_.errors; break;
        case TextureSeverity::warning: ++result_.warnings; break;
        case TextureSeverity::info: ++result_.infos; break;
      }
      if (result_.findings.size() < options_.max_findings) {
        result_.findings.push_back(std::move(finding));
      } else {
        result_.truncated = true;
      }
    }
  }

  void scan_loose(const fs::path& file) {
    const auto label = io::utf8(file);
    std::error_code ec;
    const auto size = fs::file_size(file, ec);
    std::ifstream in(file, std::ios::binary);
    if (ec || !in) {
      add({TextureFinding{"DDS_UNREADABLE", TextureSeverity::error, {}, label, "the file could not be opened."}});
      return;
    }
    std::array<std::uint8_t, k_header_bytes> buffer{};
    in.read(reinterpret_cast<char*>(buffer.data()),
            static_cast<std::streamsize>(std::min<std::uint64_t>(size, buffer.size())));
    ++result_.textures_scanned;
    add(scan_dds_header(std::span<const std::uint8_t>(buffer.data(), static_cast<std::size_t>(in.gcount())), size,
                        label, options_));
  }

  void scan_archive(const fs::path& file) {
    const auto label = io::utf8(file);
    try {
      const auto reader = Ba2Reader::open(file);
      if (reader.kind() != Ba2Kind::texture) return;
      ++result_.archives_scanned;
      for (const auto& entry : reader.entries()) {
        ++result_.textures_scanned;
        add(scan_ba2_texture_entry(entry, label, options_));
      }
    } catch (const std::exception& error) {
      add({TextureFinding{"BA2_UNREADABLE", TextureSeverity::error, label, {}, error.what()}});
    }
  }

private:
  TextureScanResult& result_;
  const TextureScanOptions& options_;
};

}  // namespace

TextureScanResult scan_textures(std::span<const fs::path> roots, const TextureScanOptions& options) {
  TextureScanResult result;
  Collector collector(result, options);
  const auto unreadable = [&](const fs::path& root, const std::error_code& ec) {
    collector.add({TextureFinding{"SCAN_ROOT_UNREADABLE", TextureSeverity::error, {}, io::utf8(root),
                                  "the folder could not be read: " + ec.message()}});
  };

  std::vector<fs::path> files;
  for (const auto& root : roots) {
    std::error_code ec;
    if (fs::is_regular_file(root, ec)) {
      files.push_back(root);
      continue;
    }
    const fs::directory_iterator probe(root, ec);
    if (ec) {
      unreadable(root, ec);
      continue;
    }
    fs::recursive_directory_iterator it(root, fs::directory_options::skip_permission_denied, ec);
    for (; !ec && it != fs::recursive_directory_iterator(); it.increment(ec)) {
      std::error_code status_ec;
      if (it->is_regular_file(status_ec)) files.push_back(it->path());
    }
    if (ec) unreadable(root, ec);
  }

  std::vector<std::pair<std::string, fs::path>> keyed;
  for (auto& file : files) {
    const auto extension = lower(io::utf8(file.extension()));
    if ((extension == ".dds" && options.loose) || (extension == ".ba2" && options.archives)) {
      keyed.emplace_back(io::utf8(file), std::move(file));
    }
  }
  std::ranges::sort(keyed, {}, &std::pair<std::string, fs::path>::first);
  keyed.erase(std::ranges::unique(keyed, {}, &std::pair<std::string, fs::path>::first).begin(), keyed.end());

  for (const auto& [key, file] : keyed) {
    if (lower(io::utf8(file.extension())) == ".ba2") {
      collector.scan_archive(file);
    } else {
      collector.scan_loose(file);
    }
  }
  return result;
}

}  // namespace fo4::archive
