#include "fo4/archive/ba2_pack.hpp"

#include "ba2_file.hpp"

#include "fo4/archive/ba2_hash.hpp"
#include "fo4/archive/ba2_open.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <functional>
#include <map>
#include <stdexcept>
#include <system_error>
#include <unordered_map>
#include <utility>
#include <variant>

namespace fo4::archive {
namespace {

constexpr std::uint64_t k_header_bytes = 24;
constexpr std::uint64_t k_general_entry_bytes = 16;
constexpr std::uint64_t k_general_chunk_bytes = 20;
constexpr std::uint64_t k_texture_entry_bytes = 24;
constexpr std::uint64_t k_texture_chunk_bytes = 24;

struct PartSizing {
  std::uint64_t entry_bytes;
  std::uint64_t chunk_bytes;
};

template <class Archive, class Entry, class Write>
std::vector<Ba2PackPart> make_parts(std::vector<Entry>& entries, const Ba2PackOptions& options,
                                    PartSizing sizing, Write write) {
  std::vector<Ba2PackPart> parts;
  Archive current;
  current.version = options.version;
  detail::SharedChunks shared;
  std::uint64_t size = k_header_bytes;
  Ba2PackPart stats;

  const auto flush = [&] {
    if (current.entries.empty()) return;
    stats.file_count = current.entries.size();
    stats.bytes = write(current, options.share_data);
    parts.push_back(std::move(stats));
    stats = Ba2PackPart{};
    current = Archive{};
    current.version = options.version;
    shared = detail::SharedChunks{};
    size = k_header_bytes;
  };

  for (auto& entry : entries) {
    const std::uint64_t fixed = sizing.entry_bytes + entry.chunks.size() * sizing.chunk_bytes +
                                entry.path.size() + 2;
    std::uint64_t upper = fixed;
    for (const auto& chunk : entry.chunks) {
      const bool known = options.share_data && !chunk.data.empty() && shared.find(chunk);
      if (!known) upper += chunk.data.size();
    }
    if (options.split_bytes != 0 && !current.entries.empty() && size + upper > options.split_bytes) flush();

    size += fixed;
    for (const auto& chunk : entry.chunks) {
      if (options.share_data && !chunk.data.empty()) {
        if (shared.find(chunk)) {
          ++stats.shared_chunks;
          stats.shared_bytes += chunk.data.size();
          continue;
        }
        shared.add(chunk, 0);
      }
      size += chunk.data.size();
    }
    current.entries.push_back(std::move(entry));
  }
  flush();
  entries.clear();
  return parts;
}

}  // namespace

bool ba2_path_should_compress(std::string_view path) {
  const auto name = normalize_ba2_name(path);
  const auto root = std::string_view(name).substr(0, name.find('\\'));
  const bool quiet_root = name.find('\\') != std::string::npos &&
                          (root == "sound" || root == "music" || root == "strings");
  if (!quiet_root) return true;
  const auto ends = [&](std::string_view suffix) {
    return name.size() >= suffix.size() && name.compare(name.size() - suffix.size(), suffix.size(), suffix) == 0;
  };
  return ends(".fuz") || ends(".hkx");
}

std::filesystem::path ba2_split_path(const std::filesystem::path& base, std::size_t part_index) {
  if (part_index == 0) return base;
  std::filesystem::path name = base.stem();
  name += std::to_string(part_index + 1);
  name += base.extension();
  return base.parent_path() / name;
}

Ba2Packer::Ba2Packer(Ba2PackOptions options) : options_(options) {
  if (options_.kind == Ba2Kind::general ? !is_supported_ba2_general_version(options_.version)
                                        : !is_supported_ba2_texture_version(options_.version)) {
    throw Ba2Error("Radicle writes proven BA2 versions 1, 7 and 8 only");
  }
}

std::size_t Ba2Packer::size() const noexcept { return general_.size() + textures_.size(); }

void Ba2Packer::reserve_name(std::string_view path) {
  if (!names_.insert(normalize_ba2_name(path)).second) {
    throw Ba2Error("BA2 entry path appears twice: " + std::string(path));
  }
}

void Ba2Packer::add(std::string_view path, std::span<const std::byte> data, Ba2Compression compression) {
  const auto normal = normalize_ba2_path(path);
  if (normal == ".") throw Ba2Error("BA2 entry path is empty or too long: " + std::string(path));
  const auto stored = text::utf8_to_windows1252(normal);
  if (!stored) throw Ba2Error("BA2 entry path is not representable in Windows-1252: " + std::string(path));
  reserve_name(normal);

  if (options_.kind == Ba2Kind::texture) {
    const std::span<const std::uint8_t> dds(reinterpret_cast<const std::uint8_t*>(data.data()), data.size());
    textures_.push_back(build_ba2_texture_entry(normal, dds, true));
    return;
  }
  const bool deflate = compression == Ba2Compression::deflate ||
                       (compression == Ba2Compression::automatic && options_.compress &&
                        ba2_path_should_compress(normal));
  const auto hashes = compute_ba2_hashes(*stored);
  Ba2GeneralEntry entry;
  entry.name_hash = hashes.name;
  entry.extension_hash = hashes.extension;
  entry.directory_hash = hashes.directory;
  entry.path = normal;
  entry.chunks.push_back(deflate ? make_compressed_ba2_chunk(data) : make_stored_ba2_chunk(data));
  general_.push_back(std::move(entry));
}

void Ba2Packer::add_entry(Ba2GeneralEntry entry) {
  if (options_.kind != Ba2Kind::general) throw Ba2Error("a texture archive cannot take a general entry");
  if (entry.path.empty()) throw Ba2Error("BA2 entry has no path");
  reserve_name(entry.path);
  general_.push_back(std::move(entry));
}

void Ba2Packer::add_entry(Ba2TextureEntry entry) {
  if (options_.kind != Ba2Kind::texture) throw Ba2Error("a general archive cannot take a texture entry");
  if (entry.path.empty()) throw Ba2Error("BA2 entry has no path");
  reserve_name(entry.path);
  textures_.push_back(std::move(entry));
}

std::vector<Ba2PackPart> Ba2Packer::finish() {
  if (options_.kind == Ba2Kind::texture) {
    return make_parts<Ba2TextureArchive>(
        textures_, options_, {k_texture_entry_bytes, k_texture_chunk_bytes},
        [](const Ba2TextureArchive& archive, bool share) { return write_ba2_texture(archive, share); });
  }
  return make_parts<Ba2GeneralArchive>(
      general_, options_, {k_general_entry_bytes, k_general_chunk_bytes},
      [](const Ba2GeneralArchive& archive, bool share) { return write_ba2_general(archive, share); });
}

std::vector<Ba2PackPart> repack_ba2(const std::filesystem::path& source, std::span<const Ba2Edit> edits,
                                    Ba2PackOptions options) {
  auto archive = open_ba2(source);
  options.kind = std::holds_alternative<Ba2GeneralArchive>(archive) ? Ba2Kind::general : Ba2Kind::texture;
  std::visit([&](const auto& a) { options.version = a.version; }, archive);
  Ba2Packer packer(options);

  std::map<std::string, std::size_t> wanted;
  for (std::size_t i = 0; i < edits.size(); ++i) {
    if (!wanted.emplace(normalize_ba2_name(edits[i].path), i).second) {
      throw std::invalid_argument("BA2 edit names a path twice: " + edits[i].path);
    }
  }
  std::set<std::size_t> applied;
  const auto edit_for = [&](const std::string& path) -> const Ba2Edit* {
    const auto it = wanted.find(normalize_ba2_name(path));
    if (it == wanted.end()) return nullptr;
    applied.insert(it->second);
    return &edits[it->second];
  };

  std::visit([&](auto& a) {
    for (auto& entry : a.entries) {
      const auto* edit = edit_for(entry.path);
      if (edit == nullptr) {
        packer.add_entry(std::move(entry));
      } else if (edit->data) {
        packer.add(entry.path, *edit->data, edit->compression);
      }
    }
  }, archive);

  for (std::size_t i = 0; i < edits.size(); ++i) {
    if (applied.contains(i)) continue;
    if (!edits[i].data) throw std::invalid_argument("cannot remove '" + edits[i].path + "': it is not in the archive");
    packer.add(edits[i].path, *edits[i].data, edits[i].compression);
  }
  return packer.finish();
}

Ba2Summary summarize_ba2(const Ba2Reader& reader) {
  Ba2Summary summary;
  summary.kind = reader.kind();
  summary.version = reader.version();
  summary.has_name_table = reader.has_name_table();
  summary.entry_count = reader.entries().size();
  std::error_code ec;
  const auto size = std::filesystem::file_size(reader.path(), ec);
  summary.file_size = ec ? 0 : static_cast<std::uint64_t>(size);

  std::set<std::pair<std::uint64_t, std::uint64_t>> seen;
  for (const auto& entry : reader.entries()) {
    for (const auto& chunk : entry.chunks) {
      const bool packed = chunk.packed_size != 0;
      const std::uint64_t stored = packed ? chunk.packed_size : chunk.unpacked_size;
      ++summary.chunk_count;
      ++(packed ? summary.compressed_chunks : summary.stored_chunks);
      summary.unpacked_bytes += chunk.unpacked_size;
      if (seen.insert({chunk.offset, stored}).second) {
        summary.packed_bytes += stored;
      } else {
        ++summary.shared_chunks;
        summary.shared_bytes += stored;
      }
    }
  }
  return summary;
}

std::vector<Ba2IdenticalGroup> find_identical_entries(const Ba2Reader& reader) {
  std::map<std::uint64_t, std::vector<std::size_t>> by_size;
  const auto& entries = reader.entries();
  for (std::size_t i = 0; i < entries.size(); ++i) by_size[entries[i].unpacked_size()].push_back(i);

  std::vector<Ba2IdenticalGroup> groups;
  for (const auto& [size, bucket] : by_size) {
    if (bucket.size() < 2) continue;
    std::unordered_map<std::size_t, std::vector<std::size_t>> by_hash;
    for (const auto index : bucket) {
      const auto bytes = reader.extract(index);
      const std::string_view view(reinterpret_cast<const char*>(bytes.data()), bytes.size());
      by_hash[std::hash<std::string_view>{}(view)].push_back(index);
    }
    for (const auto& [hash, candidates] : by_hash) {
      if (candidates.size() < 2) continue;
      const auto base = reader.extract(candidates.front());
      Ba2IdenticalGroup group{size, {candidates.front()}};
      for (std::size_t i = 1; i < candidates.size(); ++i) {
        if (reader.extract(candidates[i]) == base) group.entries.push_back(candidates[i]);
      }
      if (group.entries.size() >= 2) groups.push_back(std::move(group));
    }
  }
  std::ranges::sort(groups, {}, [](const Ba2IdenticalGroup& g) { return g.entries.front(); });
  return groups;
}

}  // namespace fo4::archive
