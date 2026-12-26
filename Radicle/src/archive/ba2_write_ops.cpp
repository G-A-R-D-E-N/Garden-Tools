#include "fo4/archive/ba2_reader.hpp"

#include "fo4/io/file_io.hpp"
#include "fo4/io/held_directory.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/io/sha256.hpp"

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <string>
#include <system_error>
#include <utility>
#include <variant>
#include <vector>

namespace fo4::archive {
namespace {

Ba2OpError output_exists_error(const std::filesystem::path& destination) {
  return Ba2OpError{"ArchiveOutputExists",
                    "Output archive already exists: " + io::utf8(destination) +
                        ". Pass overwrite=true to replace it"};
}

std::shared_ptr<Ba2Backup> back_up(const io::HeldDirectory& directory, const std::filesystem::path& filename) {
  const auto current = directory.child(filename);
  std::error_code ec;
  if (std::filesystem::symlink_status(current, ec).type() == std::filesystem::file_type::not_found) return nullptr;
  std::filesystem::path name;
  int attempt = 0;
  do {
    name = filename;
    name += ".radicle-backup" + std::to_string(attempt++);
  } while (std::filesystem::exists(std::filesystem::symlink_status(directory.child(name), ec)));
  auto backup = std::make_shared<Ba2Backup>();
  const auto spare = directory.child(name);
  std::filesystem::create_hard_link(current, spare, ec);
  if (ec) {
    std::filesystem::copy_file(current, spare, ec);
    if (ec) {
      std::error_code ignored;
      if (ec != std::errc::file_exists) std::filesystem::remove(spare, ignored);
      throw std::filesystem::filesystem_error("could not back up the file", current, spare, ec);
    }
  }
  backup->path = directory.resolved() / name;
  return backup;
}

}  // namespace

bool write_ba2_output(const io::HeldDirectory& directory,
                      const std::filesystem::path& filename,
                      std::span<const std::byte> bytes,
                      bool overwrite,
                      std::vector<Ba2CreatedFile>* created) {
  // Ownership is decided at publication: a create-only publish succeeds only if the name was absent
  // at that moment. A record without a backup is a file this call made; one with a backup is a file it replaced.
  const auto recorded = created != nullptr ? created->size() : 0;
  const auto target = directory.resolved() / filename;
  std::shared_ptr<Ba2Backup> previous;
  const auto record = [&](const std::filesystem::path& staged) {
    if (created != nullptr) {
      created->push_back(Ba2CreatedFile{target, bytes.size(), io::sha256_hex(bytes), io::file_identity(staged), previous});
    }
  };
  if (directory.write_file(filename, bytes, false, record)) return true;
  if (created != nullptr) created->resize(recorded);
  if (!overwrite) return false;
  if (created != nullptr) previous = back_up(directory, filename);
  try {
    return directory.write_file(filename, bytes, true, record);
  } catch (...) {
    // Constraint: a replacing write throws only when the target is unchanged, so its record and backup go.
    if (created != nullptr) created->resize(recorded);
    throw;
  }
}

bool write_ba2_output(const std::filesystem::path& output,
                      std::span<const std::byte> bytes,
                      bool overwrite,
                      std::vector<Ba2CreatedFile>* created) {
  const auto parent = output.has_parent_path() ? output.parent_path() : std::filesystem::current_path();
  std::error_code ec;
  if (!std::filesystem::exists(parent, ec)) std::filesystem::create_directories(parent, ec);
  const io::HeldDirectory directory(parent);
  return write_ba2_output(directory, output.filename(), bytes, overwrite, created);
}

std::expected<std::vector<Ba2WrittenPart>, Ba2OpError> write_ba2_parts(
    const std::vector<Ba2PackPart>& parts,
    const std::filesystem::path& output_ba2,
    bool overwrite,
    bool prune_stale,
    const std::function<bool(const std::filesystem::path&)>& is_protected_archive,
    std::vector<Ba2CreatedFile>* created) {
  std::vector<std::filesystem::path> destinations;
  destinations.reserve(parts.size());
  for (std::size_t index = 0; index < parts.size(); ++index) {
    destinations.push_back(ba2_split_path(output_ba2, index));
  }
  if (!overwrite) {
    for (const auto& destination : destinations) {
      std::error_code ec;
      if (std::filesystem::exists(destination, ec) || ec) {
        return std::unexpected(output_exists_error(destination));
      }
    }
  }
  std::vector<Ba2WrittenPart> written;
  written.reserve(parts.size());
  for (std::size_t index = 0; index < parts.size(); ++index) {
    if (!write_ba2_output(destinations[index], parts[index].bytes, overwrite, created)) {
      std::error_code remove_ec;
      if (created == nullptr) {
        for (const auto& prior : written) {
          std::filesystem::remove(prior.path, remove_ec);
        }
      }
      return std::unexpected(output_exists_error(destinations[index]));
    }
    written.push_back(Ba2WrittenPart{destinations[index], parts[index].file_count,
                                     parts[index].bytes.size(), parts[index].shared_chunks,
                                     parts[index].shared_bytes});
  }
  if (overwrite && prune_stale) {
    for (std::size_t index = parts.size();; ++index) {
      const auto stale = ba2_split_path(output_ba2, index);
      std::error_code ec;
      if ((is_protected_archive && is_protected_archive(stale)) ||
          !std::filesystem::is_regular_file(stale, ec)) {
        break;
      }
      std::filesystem::remove(stale, ec);
      if (ec) break;
    }
  }
  return written;
}

std::expected<std::vector<Ba2WrittenPart>, Ba2OpError> pack_ba2_files_to_disk(
    const std::vector<Ba2SourceFile>& files,
    const std::filesystem::path& output_ba2,
    const Ba2PackOptions& options,
    Ba2Compression mode,
    bool overwrite,
    bool prune_stale,
    const std::function<bool(const std::filesystem::path&)>& is_protected_archive,
    std::vector<Ba2CreatedFile>* created) {
  Ba2Packer packer(options);
  for (const auto& file : files) {
    packer.add(sanitize_relative_archive_path(file.relative_path),
               io::read_file_bytes(file.source_path), mode);
  }
  return write_ba2_parts(packer.finish(), output_ba2, overwrite, prune_stale,
                         is_protected_archive, created);
}

std::expected<std::vector<Ba2WrittenPart>, Ba2OpError> edit_ba2_file_to_disk(
    const std::filesystem::path& archive_path,
    const std::vector<Ba2DiskEdit>& edits,
    const std::filesystem::path& output_ba2,
    const Ba2PackOptions& options,
    Ba2Compression mode,
    bool overwrite,
    std::vector<Ba2CreatedFile>* created) {
  std::vector<Ba2Edit> converted;
  converted.reserve(edits.size());
  for (const auto& edit : edits) {
    Ba2Edit item;
    item.path = sanitize_relative_archive_path(edit.relative_path);
    item.compression = mode;
    if (!edit.remove) item.data = io::read_file_bytes(edit.source_path);
    converted.push_back(std::move(item));
  }
  return write_ba2_parts(repack_ba2(archive_path, converted, options), output_ba2, overwrite, false,
                         {}, created);
}

std::expected<Ba2RewriteResult, Ba2OpError> rewrite_ba2_version(
    const std::filesystem::path& archive_path,
    const std::filesystem::path& output_ba2,
    std::uint32_t version,
    bool overwrite) {
  if (version != 1 && version != 8) {
    return std::unexpected(
        Ba2OpError{"ArchiveVersionInvalid", "version must be 1 (original game) or 8 (next-gen)"});
  }
  auto opened = open_ba2(archive_path);
  Ba2RewriteResult result;
  result.output = output_ba2;
  result.version = version;
  std::vector<std::byte> serialized;

  if (auto* general = std::get_if<Ba2GeneralArchive>(&opened)) {
    result.type = "General";
    result.from_version = general->version;
    result.entries = general->entries.size();
    general->version = version;
    result.diagnostics = validate_ba2_general_for_target(*general);
    serialized = version == 1 ? write_ba2_general_v1(*general) : write_ba2_general(*general);
  } else {
    auto& texture = std::get<Ba2TextureArchive>(opened);
    result.type = "DX10";
    result.from_version = texture.version;
    result.entries = texture.entries.size();
    texture.version = version;
    result.diagnostics = validate_ba2_texture_for_target(texture);
    serialized = version == 1 ? write_ba2_texture_v1(texture) : write_ba2_texture(texture);
  }

  for (const auto& diagnostic : result.diagnostics) {
    if (diagnostic.is_error) {
      return result;
    }
  }
  if (!io::write_file_checked(output_ba2, serialized, overwrite)) {
    return std::unexpected(output_exists_error(output_ba2));
  }
  result.bytes = serialized.size();
  return result;
}

}  // namespace fo4::archive
