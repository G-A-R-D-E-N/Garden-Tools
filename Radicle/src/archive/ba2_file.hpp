#pragma once

#include "fo4/archive/ba2.hpp"
#include "fo4/binary/zlib_bound.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/text/encoding.hpp"

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <functional>
#include <optional>
#include <set>
#include <string>
#include <string_view>
#include <unordered_map>
#include <utility>
#include <vector>

namespace fo4::archive::detail {

inline void require_zlib_expansion_bound(std::size_t packed_size, std::uint32_t unpacked_size) {
  if (unpacked_size > static_cast<std::uint64_t>(packed_size) * binary::k_zlib_max_expansion +
                          binary::k_zlib_slack_bytes) {
    throw Ba2Error("BA2 compressed chunk declares " + std::to_string(unpacked_size) +
                   " bytes from " + std::to_string(packed_size) +
                   " packed bytes; exceeds zlib expansion bound");
  }
}

inline std::vector<std::byte> read_file_bytes(const std::filesystem::path& path) {
  const auto name = io::utf8(path);
  std::ifstream stream(path, std::ios::binary | std::ios::ate);
  if (!stream) throw Ba2Error("could not open BA2: " + name);
  const auto end = stream.tellg();
  if (end < 0) throw Ba2Error("could not determine BA2 size: " + name);
  std::vector<std::byte> bytes(static_cast<std::size_t>(end));
  stream.seekg(0, std::ios::beg);
  if (!bytes.empty()) {
    stream.read(reinterpret_cast<char*>(bytes.data()), static_cast<std::streamsize>(bytes.size()));
    if (!stream) throw Ba2Error("could not read BA2: " + name);
  }
  return bytes;
}

inline constexpr std::uint64_t k_shared_materialize_factor = 8;

// Invariant: a (offset, length) range is charged to max_bytes once; repeats of it are charged to the shared cap.
class MaterializeBudget {
public:
  explicit MaterializeBudget(std::uint64_t max_bytes) : max_bytes_(max_bytes) {}

  void charge(std::uint64_t offset, std::uint64_t length) {
    if (seen_.insert({offset, length}).second) {
      if (length > max_bytes_ - unique_) throw Ba2Error("BA2 chunk data exceeds the materialization limit");
      unique_ += length;
      return;
    }
    const auto cap = max_bytes_ > UINT64_MAX / k_shared_materialize_factor ? UINT64_MAX
                                                                          : max_bytes_ * k_shared_materialize_factor;
    if (length > cap - repeated_) throw Ba2Error("BA2 chunk data exceeds the materialization limit");
    repeated_ += length;
  }

private:
  std::uint64_t max_bytes_;
  std::uint64_t unique_{0};
  std::uint64_t repeated_{0};
  std::set<std::pair<std::uint64_t, std::uint64_t>> seen_;
};

// Invariant: a slot's data pointer stays valid because the archive being written is not changed while it is laid out.
class SharedChunks {
public:
  template <class Chunk>
  std::optional<std::uint64_t> find(const Chunk& chunk) const {
    const auto range = slots_.equal_range(hash(chunk));
    for (auto it = range.first; it != range.second; ++it) {
      const auto& slot = it->second;
      if (slot.compressed == chunk.compressed && slot.decompressed_size == chunk.decompressed_size &&
          slot.size == chunk.data.size() && std::memcmp(slot.data, chunk.data.data(), slot.size) == 0) {
        return slot.offset;
      }
    }
    return std::nullopt;
  }

  template <class Chunk>
  void add(const Chunk& chunk, std::uint64_t offset) {
    slots_.emplace(hash(chunk), Slot{chunk.data.data(), chunk.data.size(), chunk.decompressed_size,
                                     chunk.compressed, offset});
  }

private:
  struct Slot {
    const std::byte* data;
    std::size_t size;
    std::uint32_t decompressed_size;
    bool compressed;
    std::uint64_t offset;
  };

  template <class Chunk>
  static std::size_t hash(const Chunk& chunk) {
    const std::string_view bytes(reinterpret_cast<const char*>(chunk.data.data()), chunk.data.size());
    return std::hash<std::string_view>{}(bytes) ^ (static_cast<std::size_t>(chunk.decompressed_size) << 1) ^
           (chunk.compressed ? 1u : 0u);
  }

  std::unordered_multimap<std::size_t, Slot> slots_;
};

struct ChunkLayout {
  std::vector<std::uint64_t> offsets;
  std::vector<char> owned;
  std::uint64_t data_size{0};
};

template <class Entry>
ChunkLayout layout_chunks(const std::vector<Entry>& entries, std::uint64_t data_start, bool share) {
  ChunkLayout layout;
  SharedChunks shared;
  auto next = data_start;
  for (const auto& entry : entries) {
    for (const auto& chunk : entry.chunks) {
      const bool shareable = share && !chunk.data.empty();
      if (shareable) {
        if (const auto at = shared.find(chunk)) {
          layout.offsets.push_back(*at);
          layout.owned.push_back(0);
          continue;
        }
        shared.add(chunk, next);
      }
      layout.offsets.push_back(next);
      layout.owned.push_back(1);
      next += chunk.data.size();
    }
  }
  layout.data_size = next - data_start;
  return layout;
}

template <class Entry>
std::vector<std::string> stored_ba2_paths(const std::vector<Entry>& entries, bool has_string_table) {
  std::vector<std::string> stored;
  if (!has_string_table) return stored;
  stored.reserve(entries.size());
  for (const auto& entry : entries) {
    auto bytes = text::utf8_to_windows1252(entry.path);
    if (!bytes) throw Ba2Error("BA2 entry path is not UTF-8 text representable in Windows-1252: " + entry.path);
    stored.push_back(std::move(*bytes));
  }
  return stored;
}

}  // namespace fo4::archive::detail
