#pragma once

#include "fo4/archive/ba2.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include "fo4/archive/ba2_texture.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <set>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace fo4::archive {

enum class Ba2Compression : std::uint8_t {
  automatic,
  stored,
  deflate,
};

bool ba2_path_should_compress(std::string_view path);

struct Ba2PackOptions {
  Ba2Kind kind{Ba2Kind::general};
  std::uint32_t version{1};
  bool compress{true};
  bool share_data{true};
  std::uint64_t split_bytes{0};
};

struct Ba2PackPart {
  std::vector<std::byte> bytes;
  std::size_t file_count{0};
  std::size_t shared_chunks{0};
  std::uint64_t shared_bytes{0};
};

std::filesystem::path ba2_split_path(const std::filesystem::path& base, std::size_t part_index);

class Ba2Packer {
public:
  explicit Ba2Packer(Ba2PackOptions options);

  void add(std::string_view path, std::span<const std::byte> data,
           Ba2Compression compression = Ba2Compression::automatic);
  // Requires an entry of the packer's kind with a path; its chunks are kept as they are.
  void add_entry(Ba2GeneralEntry entry);
  void add_entry(Ba2TextureEntry entry);

  std::size_t size() const noexcept;
  std::vector<Ba2PackPart> finish();

private:
  void reserve_name(std::string_view path);

  Ba2PackOptions options_;
  std::set<std::string> names_;
  std::vector<Ba2GeneralEntry> general_;
  std::vector<Ba2TextureEntry> textures_;
};

struct Ba2Edit {
  std::string path;
  std::optional<std::vector<std::byte>> data;
  Ba2Compression compression{Ba2Compression::automatic};
};

std::vector<Ba2PackPart> repack_ba2(const std::filesystem::path& source,
                                    std::span<const Ba2Edit> edits,
                                    Ba2PackOptions options);

struct Ba2Summary {
  Ba2Kind kind{Ba2Kind::general};
  std::uint32_t version{0};
  bool has_name_table{false};
  std::uint64_t file_size{0};
  std::size_t entry_count{0};
  std::size_t chunk_count{0};
  std::size_t compressed_chunks{0};
  std::size_t stored_chunks{0};
  std::size_t shared_chunks{0};
  std::uint64_t shared_bytes{0};
  std::uint64_t packed_bytes{0};
  std::uint64_t unpacked_bytes{0};
};

Ba2Summary summarize_ba2(const Ba2Reader& reader);

struct Ba2IdenticalGroup {
  std::uint64_t size{0};
  std::vector<std::size_t> entries;
};

std::vector<Ba2IdenticalGroup> find_identical_entries(const Ba2Reader& reader);

}  // namespace fo4::archive
