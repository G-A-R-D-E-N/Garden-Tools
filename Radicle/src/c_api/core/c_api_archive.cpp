#include "fo4/c_api_cell_edit.h"

#include "c_api_env_internal.hpp"

#include "fo4/archive/ba2.hpp"
#include "fo4/archive/ba2_hash.hpp"
#include "fo4/archive/ba2_reader.hpp"
#include "fo4/archive/ba2_texture.hpp"
#include "fo4/environment/strings.hpp"
#include "fo4/plugin/writer.hpp"

#include <chrono>
#include <limits>
#include <unordered_set>

// --- c_api_archive.cpp ---
struct radicle_asset_list {
  std::vector<fo4::archive::AssetListing> items;
};

struct radicle_ba2_pack {
  std::vector<fo4::archive::Ba2PackPart> parts;
};

struct radicle_ba2_identical {
  std::vector<fo4::archive::Ba2IdenticalGroup> groups;
};

namespace {

using namespace radicle_c_detail;
using namespace radicle_c_env_detail;

const fo4::archive::Ba2Reader* to_reader(const radicle_ba2* ba2) {
  return reinterpret_cast<const fo4::archive::Ba2Reader*>(ba2);
}

const radicle_ba2* to_ba2(const fo4::archive::Ba2Reader* reader) {
  return reinterpret_cast<const radicle_ba2*>(reader);
}

constexpr CopyMessages k_copy_messages{"out_bytes and out_size are required", "failed to allocate asset bytes"};

radicle_asset_location to_c_location(const fo4::archive::AssetLocation& location) {
  if (location.origin == fo4::archive::AssetOrigin::loose) return {RADICLE_ASSET_LOOSE, 0, 0};
  return {RADICLE_ASSET_ARCHIVE, location.archive, location.entry};
}

bool valid_list(const char* const* values, size_t count) {
  if (values == nullptr) return count == 0;
  for (size_t i = 0; i < count; ++i) {
    if (values[i] == nullptr) return false;
  }
  return true;
}

bool canonical_ba2_write_path(std::string_view text) {
  if (text.empty() || text.back() == '/' || text.back() == '\\') return false;
  if (text.find(':') != std::string_view::npos) return false;
  if (text.front() == '/' || text.front() == '\\') return false;
  std::size_t start = 0;
  bool first = true;
  while (start <= text.size()) {
    const auto end = std::min(text.find_first_of("/\\", start), text.size());
    const auto part = text.substr(start, end - start);
    if (part.empty()) return false;
    if (part == "." || part == "..") return false;
    if (first && fo4::text::equals_folded(part, "data")) return false;
    first = false;
    start = end + 1;
  }
  return true;
}

bool valid_ba2_write_path(const char* path) {
  const std::string_view text(path);
  if (!canonical_ba2_write_path(text)) return false;
  if (fo4::archive::normalize_ba2_name(text) == ".") return false;
  const auto stored = fo4::text::utf8_to_windows1252(text);
  return stored && !stored->empty() && fo4::archive::ba2_path_has_hash(*stored) &&
         stored->size() < fo4::archive::k_max_ba2_path_length;
}

radicle_status refuse_ba2_path(const char* reason, const char* path) {
  try {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, (std::string(reason) + path).c_str());
  } catch (const std::bad_alloc&) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, reason);
  }
}

radicle_status check_ba2_write_outputs(const radicle_ba2_file* files,
                                       size_t file_count,
                                       uint8_t** out_bytes,
                                       size_t* out_size) {
  radicle_c_detail::zero_outs(out_bytes, out_size);
  if ((files == nullptr && file_count != 0) || out_bytes == nullptr || out_size == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "files, out_bytes and out_size are required");
  }
  return RADICLE_STATUS_OK;
}

radicle_status check_ba2_write_files(const radicle_ba2_file* files, size_t file_count) {
  if constexpr (sizeof(size_t) > sizeof(std::uint32_t)) {
    if (file_count > std::numeric_limits<std::uint32_t>::max()) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "too many BA2 entries for the 32-bit file count");
    }
  }
  for (size_t i = 0; i < file_count; ++i) {
    if (files[i].path == nullptr || (files[i].data == nullptr && files[i].size != 0)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "every file needs a path and data");
    }
    if (!valid_ba2_write_path(files[i].path)) {
      return refuse_ba2_path(
          "every file needs a canonical ASCII relative path shorter than 260 "
          "bytes: no drive, no leading separator, no empty, '.' or '..' component, and "
          "no leading 'Data' component: ", files[i].path);
    }
    if constexpr (sizeof(size_t) > sizeof(std::uint32_t)) {
      if (files[i].size > std::numeric_limits<std::uint32_t>::max()) {
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "file data exceeds the 32-bit chunk size field");
      }
    }
  }
  return RADICLE_STATUS_OK;
}

struct Ba2WriteNames {
  std::unordered_set<std::string> names;
  std::unordered_set<std::string> folded_names;

  bool add(const char* utf8_path, const std::string& stored) {
    return names.insert(fo4::archive::normalize_ba2_name(stored)).second &&
           folded_names.insert(fo4::text::fold(utf8_path)).second;
  }
};

std::optional<fo4::archive::Ba2Compression> to_compression(const radicle_ba2_compression& value) {
  switch (radicle_c_detail::enum_bits(value)) {
  case RADICLE_BA2_COMPRESS_AUTO:
    return fo4::archive::Ba2Compression::automatic;
  case RADICLE_BA2_COMPRESS_STORED:
    return fo4::archive::Ba2Compression::stored;
  case RADICLE_BA2_COMPRESS_DEFLATE:
    return fo4::archive::Ba2Compression::deflate;
  }
  return std::nullopt;
}

std::optional<fo4::archive::Ba2PackOptions> to_pack_options(const radicle_ba2_pack_options* options) {
  if (options == nullptr) return std::nullopt;
  if (options->kind != RADICLE_BA2_GENERAL && options->kind != RADICLE_BA2_TEXTURE) return std::nullopt;
  fo4::archive::Ba2PackOptions out;
  out.kind = options->kind == RADICLE_BA2_TEXTURE ? fo4::archive::Ba2Kind::texture : fo4::archive::Ba2Kind::general;
  out.version = options->version;
  out.compress = options->compress != 0;
  out.share_data = options->share_data != 0;
  out.split_bytes = options->split_bytes;
  return out;
}

bool supported_pack_version(const fo4::archive::Ba2PackOptions& options) {
  return options.kind == fo4::archive::Ba2Kind::texture
             ? fo4::archive::is_supported_ba2_texture_version(options.version)
             : fo4::archive::is_supported_ba2_general_version(options.version);
}

radicle_status finish_pack(fo4::archive::Ba2Packer& packer, radicle_ba2_pack** out_pack) {
  auto result = std::make_unique<radicle_ba2_pack>();
  result->parts = packer.finish();
  *out_pack = result.release();
  return RADICLE_STATUS_OK;
}

}  // namespace

extern "C" {

radicle_status radicle_ba2_open(const char* path, radicle_ba2** out_ba2) {
  clear_error();
  if (path == nullptr || out_ba2 == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path and out_ba2 are required");
  *out_ba2 = nullptr;
  return guarded("unknown exception while opening BA2", [&] {
    auto reader = std::make_unique<fo4::archive::Ba2Reader>(fo4::archive::Ba2Reader::open(utf8_path(path)));
    *out_ba2 = const_cast<radicle_ba2*>(to_ba2(reader.release()));
    return RADICLE_STATUS_OK;
  });
}

void radicle_ba2_close(radicle_ba2* ba2) {
  clear_error();
  delete to_reader(ba2);
}

radicle_status radicle_ba2_get_info(const radicle_ba2* ba2, radicle_ba2_info* out_info) {
  clear_error();
  if (ba2 == nullptr || out_info == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ba2 and out_info are required");
  const auto& reader = *to_reader(ba2);
  *out_info = {reader.kind() == fo4::archive::Ba2Kind::texture ? RADICLE_BA2_TEXTURE : RADICLE_BA2_GENERAL,
               reader.version(), reader.has_name_table() ? 1 : 0, reader.entries().size()};
  return RADICLE_STATUS_OK;
}

radicle_status radicle_ba2_get_entry(const radicle_ba2* ba2, size_t index, radicle_ba2_entry_info* out_entry) {
  clear_error();
  if (!radicle_c_detail::all_present(ba2, out_entry)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ba2 and out_entry are required");
  const auto& reader = *to_reader(ba2);
  if (index >= reader.entries().size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "entry index is out of range");
  const auto& entry = reader.entries()[index];
  *out_entry = {};
  out_entry->path = entry.path.c_str();
  out_entry->name_hash = entry.name_hash;
  out_entry->extension_hash = entry.extension_hash;
  out_entry->directory_hash = entry.directory_hash;
  out_entry->unpacked_size = entry.unpacked_size();
  out_entry->chunk_count = entry.chunks.size();
  if (reader.kind() == fo4::archive::Ba2Kind::texture) {
    out_entry->width = entry.texture.width;
    out_entry->height = entry.texture.height;
    out_entry->mip_count = entry.texture.mip_count;
    out_entry->dxgi_format = entry.texture.dxgi_format;
    out_entry->texture_flags = entry.texture.flags;
    out_entry->tile_mode = entry.texture.tile_mode;
  }
  return RADICLE_STATUS_OK;
}

radicle_status radicle_ba2_find(const radicle_ba2* ba2, const char* path, size_t* out_index) {
  clear_error();
  if (!radicle_c_detail::all_present(ba2, path, out_index))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ba2, path and out_index are required");
  *out_index = 0;
  return guarded("unknown exception while searching BA2", [&] {
    const auto index = to_reader(ba2)->find(path);
    if (!index && to_reader(ba2)->is_ambiguous(path)) {
      return fail(RADICLE_STATUS_PARSE_ERROR, "path matches more than one entry in the nameless archive");
    }
    if (!index) return fail(RADICLE_STATUS_NOT_FOUND, "path is not in the archive");
    *out_index = *index;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ba2_extract(const radicle_ba2* ba2, size_t index, uint8_t** out_bytes, size_t* out_size) {
  clear_error();
  if (!radicle_c_detail::all_present(ba2, out_bytes, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ba2, out_bytes and out_size are required");
  radicle_c_detail::zero_outs(out_bytes, out_size);
  if (index >= to_reader(ba2)->entries().size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "entry index is out of range");
  return guarded("unknown exception while extracting BA2 entry",
                 [&] { return radicle_c_detail::copy_out_bytes(to_reader(ba2)->extract(index), out_bytes, out_size, k_copy_messages); });
}

radicle_status radicle_ba2_write_general(const radicle_ba2_file* files,  size_t file_count,  uint32_t version, 
    int32_t compress,  uint8_t** out_bytes,  size_t* out_size) {
  clear_error();
  if (const auto status = check_ba2_write_outputs(files, file_count, out_bytes, out_size);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  if (!fo4::archive::is_supported_ba2_general_version(version)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                (std::string("unsupported BA2 general version ") + std::to_string(version) +
                 "; supported GNRL versions are 1, 7 and 8").c_str());
  }
  if (const auto status = check_ba2_write_files(files, file_count); status != RADICLE_STATUS_OK) return status;
  return guarded("unknown exception while writing BA2", [&] {
    fo4::archive::Ba2GeneralArchive archive;
    archive.version = version;
    Ba2WriteNames names;
    archive.entries.reserve(file_count);
    for (size_t i = 0; i < file_count; ++i) {
      const auto& input = files[i];
      // requires valid_ba2_write_path to have accepted input.path
      const auto stored = *fo4::text::utf8_to_windows1252(input.path);
      if (!names.add(input.path, stored)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "BA2 entry path duplicates an earlier entry");
      const auto hashes = fo4::archive::compute_ba2_hashes(stored);
      fo4::archive::Ba2GeneralEntry entry;
      entry.name_hash = hashes.name;
      entry.extension_hash = hashes.extension;
      entry.directory_hash = hashes.directory;
      entry.path = input.path;
      const std::span<const std::byte> data(reinterpret_cast<const std::byte*>(input.data), input.size);
      entry.chunks.push_back(compress != 0 ? fo4::archive::make_compressed_ba2_chunk(data)
                                           : fo4::archive::make_stored_ba2_chunk(data));
      archive.entries.push_back(std::move(entry));
    }
    return radicle_c_detail::copy_out_bytes(fo4::archive::write_ba2_general(archive), out_bytes, out_size, k_copy_messages);
  });
}

radicle_status radicle_ba2_write_textures(const radicle_ba2_file* files,  size_t file_count,  uint32_t version, 
    int32_t compress,  uint8_t** out_bytes,  size_t* out_size) {
  clear_error();
  if (const auto status = check_ba2_write_outputs(files, file_count, out_bytes, out_size);
      status != RADICLE_STATUS_OK) {
    return status;
  }
  if (!fo4::archive::is_supported_ba2_texture_version(version)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT,
                (std::string("unsupported BA2 texture version ") + std::to_string(version) +
                 "; supported DX10 versions are 1, 7 and 8").c_str());
  }
  if (const auto status = check_ba2_write_files(files, file_count); status != RADICLE_STATUS_OK) return status;
  return guarded("unknown exception while writing BA2", [&] {
    fo4::archive::Ba2TextureArchive archive;
    archive.version = version;
    Ba2WriteNames names;
    archive.entries.reserve(file_count);
    for (size_t i = 0; i < file_count; ++i) {
      const auto& input = files[i];
      // requires valid_ba2_write_path to have accepted input.path
      const auto stored = *fo4::text::utf8_to_windows1252(input.path);
      if (!names.add(input.path, stored)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "BA2 entry path duplicates an earlier entry");
      archive.entries.push_back(fo4::archive::build_ba2_texture_entry(
          input.path, std::span<const std::uint8_t>(input.data, input.size), compress != 0));
    }
    return radicle_c_detail::copy_out_bytes(fo4::archive::write_ba2_texture(archive), out_bytes, out_size, k_copy_messages);
  });
}

radicle_status radicle_ba2_pack_files(const radicle_ba2_pack_file* files,  size_t file_count, 
    const radicle_ba2_pack_options* options,  radicle_ba2_pack** out_pack) {
  clear_error();
  if (out_pack != nullptr) *out_pack = nullptr;
  if ((files == nullptr && file_count != 0) || out_pack == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "files and out_pack are required");
  }
  const auto pack_options = to_pack_options(options);
  if (!pack_options) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "options with a valid kind are required");
  if (!supported_pack_version(*pack_options)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "unsupported BA2 version; supported versions are 1, 7 and 8");
  }
  for (size_t i = 0; i < file_count; ++i) {
    if (files[i].path == nullptr || (files[i].data == nullptr && files[i].size != 0) ||
        !to_compression(files[i].compression)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "every file needs a path, data and a known compression");
    }
    if (!valid_ba2_write_path(files[i].path)) {
      return refuse_ba2_path("every file needs a canonical ASCII relative path shorter than 260 bytes: ", files[i].path);
    }
    if constexpr (sizeof(size_t) > sizeof(std::uint32_t)) {
      if (files[i].size > std::numeric_limits<std::uint32_t>::max()) {
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "file data exceeds the 32-bit chunk size field");
      }
    }
  }
  return guarded("unknown exception while packing BA2", [&] {
    fo4::archive::Ba2Packer packer(*pack_options);
    Ba2WriteNames names;
    for (size_t i = 0; i < file_count; ++i) {
      // requires valid_ba2_write_path to have accepted files[i].path
      const auto stored = *fo4::text::utf8_to_windows1252(files[i].path);
      if (!names.add(files[i].path, stored)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "BA2 entry path duplicates an earlier entry");
      packer.add(files[i].path, radicle_c_detail::as_bytes(files[i].data, files[i].size),
                 *to_compression(files[i].compression));
    }
    return finish_pack(packer, out_pack);
  });
}

radicle_status radicle_ba2_repack(const char* source_path,  const radicle_ba2_edit* edits,  size_t edit_count, 
    const radicle_ba2_pack_options* options,  radicle_ba2_pack** out_pack) {
  clear_error();
  if (out_pack != nullptr) *out_pack = nullptr;
  if (source_path == nullptr || (edits == nullptr && edit_count != 0) || out_pack == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "source_path, edits and out_pack are required");
  }
  auto pack_options = to_pack_options(options);
  if (!pack_options) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "options with a valid kind are required");
  std::vector<fo4::archive::Ba2Edit> converted;
  converted.reserve(edit_count);
  for (size_t i = 0; i < edit_count; ++i) {
    const auto compression = to_compression(edits[i].compression);
    if (edits[i].path == nullptr || !compression ||
        (edits[i].remove == 0 && edits[i].data == nullptr && edits[i].size != 0)) {
      return fail(RADICLE_STATUS_INVALID_ARGUMENT, "every edit needs a path, data and a known compression");
    }
    if (!(edits[i].remove != 0 ? canonical_ba2_write_path(edits[i].path) : valid_ba2_write_path(edits[i].path))) {
      return refuse_ba2_path(
          "every edit needs a canonical relative path, ASCII and shorter than 260 bytes unless removed: ", edits[i].path);
    }
    if constexpr (sizeof(size_t) > sizeof(std::uint32_t)) {
      if (edits[i].size > std::numeric_limits<std::uint32_t>::max()) {
        return fail(RADICLE_STATUS_INVALID_ARGUMENT, "edit data exceeds the 32-bit chunk size field");
      }
    }
    fo4::archive::Ba2Edit edit;
    edit.path = edits[i].path;
    edit.compression = *compression;
    if (edits[i].remove == 0) {
      const auto* begin = reinterpret_cast<const std::byte*>(edits[i].data);
      edit.data = std::vector<std::byte>(begin, begin + edits[i].size);
    }
    converted.push_back(std::move(edit));
  }
  return guarded("unknown exception while repacking BA2", [&]() -> radicle_status {
    try {
      auto parts = fo4::archive::repack_ba2(utf8_path(source_path), converted, *pack_options);
      auto result = std::make_unique<radicle_ba2_pack>();
      result->parts = std::move(parts);
      *out_pack = result.release();
      return RADICLE_STATUS_OK;
    } catch (const std::invalid_argument& error) {
      return fail_exception(RADICLE_STATUS_INVALID_ARGUMENT, error);
    }
  });
}

size_t radicle_ba2_pack_part_count(const radicle_ba2_pack* pack) {
  clear_error();
  return pack == nullptr ? 0 : pack->parts.size();
}

radicle_status radicle_ba2_pack_get_part(const radicle_ba2_pack* pack, size_t index, radicle_ba2_pack_part* out_part) {
  clear_error();
  if (pack == nullptr || out_part == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "pack and out_part are required");
  if (index >= pack->parts.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "part index is out of range");
  const auto& part = pack->parts[index];
  *out_part = {reinterpret_cast<const uint8_t*>(part.bytes.data()), part.bytes.size(), part.file_count,
               part.shared_chunks, part.shared_bytes};
  return RADICLE_STATUS_OK;
}

void radicle_ba2_pack_destroy(radicle_ba2_pack* pack) {
  clear_error();
  delete pack;
}

radicle_status radicle_ba2_path_should_compress(const char* path, int32_t* out_compress) {
  clear_error();
  if (path == nullptr || out_compress == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "path and out_compress are required");
  return guarded("unknown exception while checking a BA2 path", [&] {
    *out_compress = fo4::archive::ba2_path_should_compress(path) ? 1 : 0;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ba2_get_summary(const radicle_ba2* ba2, radicle_ba2_summary* out_summary) {
  clear_error();
  if (ba2 == nullptr || out_summary == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ba2 and out_summary are required");
  return guarded("unknown exception while summarizing BA2", [&] {
    const auto summary = fo4::archive::summarize_ba2(*to_reader(ba2));
    *out_summary = {summary.kind == fo4::archive::Ba2Kind::texture ? RADICLE_BA2_TEXTURE : RADICLE_BA2_GENERAL,
                    summary.version, summary.has_name_table ? 1 : 0, summary.file_size, summary.entry_count,
                    summary.chunk_count, summary.compressed_chunks, summary.stored_chunks, summary.shared_chunks,
                    summary.shared_bytes, summary.packed_bytes, summary.unpacked_bytes};
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_ba2_find_identical(const radicle_ba2* ba2, radicle_ba2_identical** out_groups) {
  clear_error();
  if (out_groups != nullptr) *out_groups = nullptr;
  if (ba2 == nullptr || out_groups == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "ba2 and out_groups are required");
  return guarded("unknown exception while comparing BA2 entries", [&] {
    auto result = std::make_unique<radicle_ba2_identical>();
    result->groups = fo4::archive::find_identical_entries(*to_reader(ba2));
    *out_groups = result.release();
    return RADICLE_STATUS_OK;
  });
}

size_t radicle_ba2_identical_count(const radicle_ba2_identical* groups) {
  clear_error();
  return groups == nullptr ? 0 : groups->groups.size();
}

radicle_status radicle_ba2_identical_get(const radicle_ba2_identical* groups,  size_t index, 
    radicle_ba2_identical_group* out_group) {
  clear_error();
  if (groups == nullptr || out_group == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "groups and out_group are required");
  if (index >= groups->groups.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "group index is out of range");
  const auto& group = groups->groups[index];
  *out_group = {group.size, group.entries.data(), group.entries.size()};
  return RADICLE_STATUS_OK;
}

void radicle_ba2_identical_destroy(radicle_ba2_identical* groups) {
  clear_error();
  delete groups;
}

radicle_status radicle_archive_load_order(const char* data_dir,  const char* const* ini_archives,  size_t ini_count, 
    const char* const* plugins,  size_t plugin_count,  char*** out_paths,  size_t* out_count) {
  clear_error();
  if (data_dir == nullptr || !valid_list(ini_archives, ini_count) || !valid_list(plugins, plugin_count) ||
      out_paths == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "data_dir, non-NULL name lists and outputs are required");
  }
  radicle_c_detail::zero_outs(out_paths, out_count);
  return guarded("unknown exception while ordering archives", [&] {
    const std::vector<std::string> ini(ini_archives, ini_archives + ini_count);
    const std::vector<std::string> names(plugins, plugins + plugin_count);
    std::vector<std::string> paths;
    for (const auto& path : fo4::archive::archive_load_order(utf8_path(data_dir), ini, names)) {
      const auto utf8 = path.u8string();
      paths.emplace_back(utf8.begin(), utf8.end());
    }
    return copy_strings(paths, out_paths, out_count);
  });
}

radicle_status radicle_archive_load_order_roots(const radicle_string_list* roots,  const radicle_string_list* ini_archives,
    const radicle_string_list* plugins,  char*** out_paths,  size_t* out_count) {
  clear_error();
  const auto usable = [](const radicle_string_list* list) { return list != nullptr && valid_list(list->items, list->count); };
  if (!usable(roots) || !usable(ini_archives) || !usable(plugins) || out_paths == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "non-NULL root paths, name lists and outputs are required");
  }
  radicle_c_detail::zero_outs(out_paths, out_count);
  return guarded("unknown exception while ordering archives", [&] {
    std::vector<std::filesystem::path> folders;
    for (size_t i = 0; i < roots->count; ++i) folders.push_back(utf8_path(roots->items[i]));
    const std::vector<std::string> ini(ini_archives->items, ini_archives->items + ini_archives->count);
    const std::vector<std::string> names(plugins->items, plugins->items + plugins->count);
    std::vector<std::string> paths;
    for (const auto& path : fo4::archive::report_archive_load_order_roots(folders, ini, names).archives) {
      const auto utf8 = path.u8string();
      paths.emplace_back(utf8.begin(), utf8.end());
    }
    return copy_strings(paths, out_paths, out_count);
  });
}

radicle_status radicle_archive_check_integrity(const char* const* archive_paths,  size_t archive_count, 
    char*** out_strings,  size_t* out_count) {
  clear_error();
  if (!valid_list(archive_paths, archive_count) || out_strings == nullptr || out_count == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "non-NULL archive paths and outputs are required");
  }
  radicle_c_detail::zero_outs(out_strings, out_count);
  return guarded("unknown exception while checking archive integrity", [&] {
    std::vector<std::filesystem::path> archives;
    for (size_t i = 0; i < archive_count; ++i) archives.push_back(utf8_path(archive_paths[i]));
    std::vector<std::string> rows;
    for (const auto& finding : fo4::archive::check_ba2_integrity(archives)) {
      const auto path = finding.path.u8string();
      std::string plugin_column(path.begin(), path.end());
      for (char& c : plugin_column) c = c == '\t' || c == '\n' || c == '\r' ? ' ' : c;
      std::string row = "ba2_integrity\terror\t" + plugin_column + "\t\t\t0\t\t";
      for (const char c : finding.message) row += c == '\t' || c == '\n' || c == '\r' ? ' ' : c;
      rows.push_back(std::move(row));
    }
    return copy_strings(rows, out_strings, out_count);
  });
}

radicle_status radicle_assets_open(const char* data_dir,  const char* const* archive_paths,  size_t archive_count, 
    radicle_assets** out_assets) {
  clear_error();
  if (!valid_list(archive_paths, archive_count) || out_assets == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "non-NULL archive paths and out_assets are required");
  }
  *out_assets = nullptr;
  return guarded("unknown exception while opening assets", [&] {
    std::vector<std::filesystem::path> archives;
    for (size_t i = 0; i < archive_count; ++i) archives.push_back(utf8_path(archive_paths[i]));
    const auto dir = data_dir == nullptr ? std::filesystem::path{} : utf8_path(data_dir);
    auto assets = std::make_unique<radicle_assets>(radicle_assets{fo4::archive::AssetResolver::open(dir, archives)});
    *out_assets = assets.release();
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_assets_open_roots(const char* const* root_paths,  size_t root_count, 
    const char* const* archive_paths,  size_t archive_count,  radicle_assets** out_assets) {
  clear_error();
  if (!valid_list(root_paths, root_count) || !valid_list(archive_paths, archive_count) || out_assets == nullptr) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "non-NULL root paths, archive paths and out_assets are required");
  }
  *out_assets = nullptr;
  return guarded("unknown exception while opening assets", [&] {
    std::vector<std::filesystem::path> roots;
    for (size_t i = 0; i < root_count; ++i) roots.push_back(utf8_path(root_paths[i]));
    std::vector<std::filesystem::path> archives;
    for (size_t i = 0; i < archive_count; ++i) archives.push_back(utf8_path(archive_paths[i]));
    auto assets = std::make_unique<radicle_assets>(radicle_assets{fo4::archive::AssetResolver::open_roots(roots, archives)});
    *out_assets = assets.release();
    return RADICLE_STATUS_OK;
  });
}

void radicle_assets_destroy(radicle_assets* assets) {
  clear_error();
  delete assets;
}

size_t radicle_assets_archive_count(const radicle_assets* assets) {
  clear_error();
  return assets == nullptr ? 0 : assets->value.archives().size();
}

size_t radicle_assets_root_count(const radicle_assets* assets) {
  clear_error();
  return assets == nullptr ? 0 : assets->value.roots().size();
}

radicle_status radicle_assets_get_archive(const radicle_assets* assets, size_t index, const radicle_ba2** out_ba2) {
  clear_error();
  if (!radicle_c_detail::all_present(assets, out_ba2)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "assets and out_ba2 are required");
  *out_ba2 = nullptr;
  if (index >= assets->value.archives().size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "archive index is out of range");
  *out_ba2 = to_ba2(&assets->value.archives()[index]);
  return RADICLE_STATUS_OK;
}

radicle_status radicle_assets_locate(const radicle_assets* assets, const char* path, radicle_asset_location* out_location) {
  clear_error();
  if (!radicle_c_detail::all_present(assets, path, out_location))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "assets, path and out_location are required");
  *out_location = {};
  return guarded("unknown exception while locating asset", [&] {
    const auto location = assets->value.locate(path);
    if (!location) return fail(RADICLE_STATUS_NOT_FOUND, "no loose file or archive provides this path");
    *out_location = to_c_location(*location);
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_assets_locate_loose(const radicle_assets* assets,  const char* path,  uint8_t** out_host_path, 
    size_t* out_host_path_size,  uint64_t* out_size,  int64_t* out_modified_filetime) {
  clear_error();
  radicle_c_detail::zero_outs(out_host_path, out_host_path_size);
  if (!radicle_c_detail::all_present(assets, path, out_host_path, out_host_path_size, out_size, out_modified_filetime))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "assets, path and every output are required");
  radicle_c_detail::zero_outs(out_size, out_modified_filetime);
  return guarded("unknown exception while locating a loose asset", [&] {
    const auto loose = assets->value.locate_loose(path);
    if (!loose) return fail(RADICLE_STATUS_NOT_FOUND, "no loose file provides this path");
    std::error_code ec;
    const auto size = std::filesystem::file_size(*loose, ec);
    if (ec) return fail(RADICLE_STATUS_IO_ERROR, "the loose file cannot be read");
    const auto written = std::filesystem::last_write_time(*loose, ec);
    if (ec) return fail(RADICLE_STATUS_IO_ERROR, "the loose file has no modification time");
    const auto unix_ticks = std::chrono::duration_cast<std::chrono::duration<std::int64_t, std::ratio<1, 10000000>>>(
        std::chrono::clock_cast<std::chrono::system_clock>(written).time_since_epoch());
    constexpr std::int64_t k_unix_epoch_filetime = 116444736000000000;
    const auto host = loose->u8string();
    const std::string utf8(host.begin(), host.end());
    const auto status = copy_out(utf8, out_host_path, out_host_path_size, k_copy_messages);
    if (status != RADICLE_STATUS_OK) return status;
    *out_size = size;
    *out_modified_filetime = unix_ticks.count() + k_unix_epoch_filetime;
    return RADICLE_STATUS_OK;
  });
}

radicle_status radicle_assets_list(const radicle_assets* assets,  const char* prefix,  const char* extension, 
    int32_t include_shadowed,  radicle_asset_list** out_list) {
  clear_error();
  if (assets == nullptr || out_list == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "assets and out_list are required");
  *out_list = nullptr;
  return guarded("unknown exception while listing assets", [&] {
    auto list = std::make_unique<radicle_asset_list>();
    list->items = assets->value.list(prefix == nullptr ? "" : prefix, extension == nullptr ? "" : extension,
                                     include_shadowed != 0);
    *out_list = list.release();
    return RADICLE_STATUS_OK;
  });
}

size_t radicle_asset_list_count(const radicle_asset_list* list) {
  clear_error();
  return list == nullptr ? 0 : list->items.size();
}

radicle_status radicle_asset_list_get(const radicle_asset_list* list, size_t index, radicle_asset_list_entry* out_entry) {
  clear_error();
  if (list == nullptr || out_entry == nullptr) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "list and out_entry are required");
  if (index >= list->items.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "list index is out of range");
  const auto& item = list->items[index];
  *out_entry = {item.path.c_str(), to_c_location(item.location), item.size, item.shadowed ? 1 : 0};
  return RADICLE_STATUS_OK;
}

void radicle_asset_list_destroy(radicle_asset_list* list) {
  clear_error();
  delete list;
}

radicle_status radicle_assets_read(const radicle_assets* assets,  const char* path,  uint8_t** out_bytes, 
    size_t* out_size,  radicle_asset_location* out_location) {
  clear_error();
  if (!radicle_c_detail::all_present(assets, path, out_bytes, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "assets, path, out_bytes and out_size are required");
  radicle_c_detail::zero_outs(out_bytes, out_size);
  if (out_location != nullptr) *out_location = {};
  return guarded("unknown exception while reading asset", [&] {
    const auto location = assets->value.locate(path);
    if (!location) return fail(RADICLE_STATUS_NOT_FOUND, "no loose file or archive provides this path");
    const auto status = radicle_c_detail::copy_out_bytes(assets->value.read(*location), out_bytes, out_size, k_copy_messages);
    if (status == RADICLE_STATUS_OK && out_location != nullptr) *out_location = to_c_location(*location);
    return status;
  });
}

radicle_status radicle_asset_list_read(const radicle_assets* assets,  const radicle_asset_list* list,  size_t index, 
    uint8_t** out_bytes,  size_t* out_size) {
  clear_error();
  if (!radicle_c_detail::all_present(assets, list, out_bytes, out_size))
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "assets, list, out_bytes and out_size are required");
  radicle_c_detail::zero_outs(out_bytes, out_size);
  if (index >= list->items.size()) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "list index is out of range");
  return guarded("unknown exception while reading a listed asset", [&] {
    return radicle_c_detail::copy_out_bytes(assets->value.read(list->items[index].location), out_bytes, out_size, k_copy_messages);
  });
}

radicle_status radicle_strings_load_with_assets(const radicle_env* env,  const char* strings_dir, 
    const char* language,  const radicle_assets* assets,  radicle_strings** out_strings) {
  if (strings_dir == nullptr) {
    clear_error();
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "env, strings_dir, language and out_strings are required");
  }
  return load_strings(env, strings_dir, language, assets == nullptr ? nullptr : &assets->value, out_strings);
}

radicle_status radicle_strings_load_from_assets(const radicle_env* env,  const char* language, 
    const radicle_assets* assets,  radicle_strings** out_strings) {
  if (assets == nullptr) {
    clear_error();
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "assets is required");
  }
  return load_strings(env, nullptr, language, &assets->value, out_strings);
}

}  // extern "C"
