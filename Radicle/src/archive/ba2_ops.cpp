#include "fo4/archive/ba2_reader.hpp"

#include "fo4/archive/path_filter.hpp"
#include "fo4/io/path_text.hpp"

#include <algorithm>
#include <cctype>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <functional>
#include <map>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

namespace fo4::archive {
namespace {

std::string lower_ascii(std::string_view value) {
  std::string out(value);
  std::ranges::transform(out, out.begin(), [](unsigned char ch) {
    return static_cast<char>(std::tolower(ch));
  });
  return out;
}

std::string normalized_archive_path(std::string_view path) {
  std::string out;
  out.reserve(path.size());
  for (const unsigned char ch : path) {
    if (ch == '/' || ch == '\\') out.push_back('\\');
    else out.push_back(static_cast<char>(std::tolower(ch)));
  }
  return out;
}

}  // namespace

bool ba2_entry_matches_disk(const std::filesystem::path& archive_path,
                            const AnyBa2Archive& archive,
                            std::string_view inner_path) noexcept {
  try {
    std::ifstream stream(archive_path, std::ios::binary);
    if (!stream) return false;
    return std::visit(
        [&](const auto& a) {
          const auto* entry = find_entry(a, inner_path);
          if (entry == nullptr) return false;
          std::vector<char> on_disk;
          for (const auto& chunk : entry->chunks) {
            if (chunk.data.empty()) continue;
            on_disk.resize(chunk.data.size());
            stream.seekg(static_cast<std::streamoff>(chunk.file_offset));
            stream.read(on_disk.data(), static_cast<std::streamsize>(on_disk.size()));
            if (!stream ||
                !std::equal(on_disk.begin(), on_disk.end(),
                            reinterpret_cast<const char*>(chunk.data.data()))) {
              return false;
            }
          }
          return true;
        },
        archive);
  } catch (...) {
    return false;
  }
}

Ba2ListResult list_ba2_entries(const std::filesystem::path& archive_path,
                               std::string_view filter_text,
                               std::string_view filter_mode,
                               int limit) {
  const PathFilter filter(std::string(filter_text), filter_mode);
  const auto clamped_limit = static_cast<std::size_t>(std::clamp(limit, 1, 100000));
  const auto archive = open_ba2(archive_path);

  Ba2ListResult result;
  result.archive_name = io::utf8(archive_path.filename());
  std::size_t matches = 0;
  std::visit(
      [&](const auto& a) {
        result.total_count = a.entries.size();
        for (const auto& entry : a.entries) {
          if (!filter.matches(entry.path)) continue;
          if (result.entries.size() < clamped_limit) {
            result.entries.push_back(Ba2ListEntry{entry.path, entry_decompressed_size(entry)});
          }
          ++matches;
        }
      },
      archive);
  result.shown_count = result.entries.size();
  result.truncated = result.shown_count < matches;
  return result;
}

std::vector<std::byte> extract_ba2_entry_bytes(const std::filesystem::path& archive_path,
                                               std::string_view inner_path,
                                               std::optional<std::uint64_t> max_entry_bytes) {
  const auto archive = open_ba2(archive_path);
  std::vector<std::byte> payload;
  std::visit(
      [&](const auto& a) {
        const auto* entry = find_entry(a, inner_path);
        if (entry == nullptr) {
          throw std::invalid_argument("archive entry not found: " + std::string(inner_path));
        }
        if (max_entry_bytes && entry_decompressed_size(*entry) > *max_entry_bytes) return;
        payload = extract_entry(*entry);
      },
      archive);
  return payload;
}

Ba2CompareResult compare_ba2_archives(const std::filesystem::path& archive_a_path,
                                      const std::filesystem::path& archive_b_path) {
  const auto archive_a = open_ba2(archive_a_path);
  const auto archive_b = open_ba2(archive_b_path);

  struct ErasedEntry {
    std::string path;
    std::uint64_t size;
    std::function<std::vector<std::byte>()> extract;
  };
  using EntryMap = std::map<std::string, ErasedEntry>;

  const auto make_map = [](const AnyBa2Archive& archive) {
    EntryMap map;
    std::visit(
        [&](const auto& a) {
          for (const auto& entry : a.entries) {
            const auto key = normalized_archive_path(entry.path);
            const auto* entry_ptr = &entry;
            if (!map.emplace(key, ErasedEntry{entry.path, entry_decompressed_size(entry),
                                              [entry_ptr] { return extract_entry(*entry_ptr); }})
                     .second) {
              throw std::invalid_argument("archive contains case-insensitive duplicate path: " + entry.path);
            }
          }
        },
        archive);
    return map;
  };

  const auto a = make_map(archive_a);
  const auto b = make_map(archive_b);

  Ba2CompareResult result;
  result.archive_a = io::utf8(archive_a_path.filename());
  result.archive_b = io::utf8(archive_b_path.filename());

  for (const auto& [key, entry_a] : a) {
    const auto found = b.find(key);
    if (found == b.end()) {
      result.removed.push_back(entry_a.path);
      continue;
    }
    const auto& entry_b = found->second;
    if (entry_a.size != entry_b.size || entry_a.extract() != entry_b.extract()) {
      result.changed.push_back(entry_b.path);
    } else {
      ++result.identical_count;
    }
  }
  for (const auto& [key, entry_b] : b) {
    if (!a.contains(key)) result.added.push_back(entry_b.path);
  }

  const auto sort_paths = [](std::vector<std::string>& paths) {
    std::ranges::sort(paths, {}, [](const std::string& path) { return lower_ascii(path); });
  };
  sort_paths(result.added);
  sort_paths(result.removed);
  sort_paths(result.changed);
  return result;
}

}  // namespace fo4::archive
