#include "fo4/fomod/fomod.hpp"

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <exception>
#include <fstream>
#include <iterator>
#include <span>
#include <system_error>
#include <utility>
#include <vector>

#include "fo4/io/atomic_write.hpp"

namespace fo4::fomod {
namespace {

namespace fs = std::filesystem;

bool valid_utf8(std::string_view text) {
  std::size_t i = 0;
  while (i < text.size()) {
    const auto lead = static_cast<unsigned char>(text[i]);
    std::size_t extra = 0;
    std::uint32_t cp = 0;
    if (lead < 0x80u) {
      ++i;
      continue;
    }
    if (lead >= 0xC2u && lead <= 0xDFu) {
      extra = 1;
      cp = lead & 0x1Fu;
    } else if (lead >= 0xE0u && lead <= 0xEFu) {
      extra = 2;
      cp = lead & 0x0Fu;
    } else if (lead >= 0xF0u && lead <= 0xF4u) {
      extra = 3;
      cp = lead & 0x07u;
    } else {
      return false;
    }
    if (i + extra >= text.size()) return false;
    for (std::size_t k = 1; k <= extra; ++k) {
      const auto next = static_cast<unsigned char>(text[i + k]);
      if ((next & 0xC0u) != 0x80u) return false;
      cp = (cp << 6u) | (next & 0x3Fu);
    }
    constexpr std::uint32_t kMaxUnicodeScalar = (0x11u << 16) - 1u;
    if ((extra == 2 && cp < 0x800u) || (extra == 3 && (cp < 0x10000u || cp > kMaxUnicodeScalar)) ||
        (cp >= 0xD800u && cp <= 0xDFFFu)) {
      return false;
    }
    i += extra + 1;
  }
  return true;
}

std::string latin1_to_utf8(std::string_view bytes) {
  std::string out;
  out.reserve(bytes.size());
  for (const char c : bytes) xml::append_utf8(out, static_cast<unsigned char>(c));
  return out;
}

std::string declared_encoding(std::string_view bytes) {
  const auto head = lower_ascii(std::string(bytes.substr(0, 200)));
  const auto at = head.find("encoding");
  if (at == std::string::npos) return {};
  const auto quote = head.find_first_of("\"'", at);
  if (quote == std::string::npos) return {};
  const auto end = head.find(head[quote], quote + 1);
  return end == std::string::npos ? std::string{} : head.substr(quote + 1, end - quote - 1);
}

Result<std::string> utf16_to_utf8(std::string_view bytes, bool big_endian) {
  if (bytes.size() % 2 != 0) return std::unexpected(FomodError{"BadEncoding", "UTF-16 data has an odd number of bytes"});
  std::string out;
  out.reserve(bytes.size());
  const auto unit = [&](std::size_t index) {
    const auto a = static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[index * 2]));
    const auto b = static_cast<std::uint32_t>(static_cast<unsigned char>(bytes[index * 2 + 1]));
    return big_endian ? ((a << 8u) | b) : ((b << 8u) | a);
  };
  const std::size_t count = bytes.size() / 2;
  for (std::size_t i = 0; i < count; ++i) {
    std::uint32_t cp = unit(i);
    if (cp >= 0xD800u && cp <= 0xDBFFu) {
      if (i + 1 >= count) return std::unexpected(FomodError{"BadEncoding", "UTF-16 data ends inside a surrogate pair"});
      const auto low = unit(i + 1);
      if (low < 0xDC00u || low > 0xDFFFu) return std::unexpected(FomodError{"BadEncoding", "UTF-16 data has a bad surrogate pair"});
      cp = 0x10000u + ((cp - 0xD800u) << 10u) + (low - 0xDC00u);
      ++i;
    } else if (cp >= 0xDC00u && cp <= 0xDFFFu) {
      return std::unexpected(FomodError{"BadEncoding", "UTF-16 data has a bad surrogate pair"});
    }
    xml::append_utf8(out, cp);
  }
  return out;
}

std::vector<std::string> split_segments(std::string_view relative) {
  std::vector<std::string> out;
  std::string current;
  for (const char c : relative) {
    if (c == '/' || c == '\\') {
      if (!current.empty()) out.push_back(std::move(current));
      current.clear();
    } else {
      current.push_back(c);
    }
  }
  if (!current.empty()) out.push_back(std::move(current));
  return out;
}

std::optional<fs::path> child_named(const fs::path& directory, const std::string& name) {
  std::error_code ec;
  const auto exact = directory / utf8_path(name);
  if (fs::exists(exact, ec)) return exact;
  ec.clear();
  const auto wanted = lower_ascii(name);
  for (fs::directory_iterator it(directory, ec), end; !ec && it != end; it.increment(ec)) {
    const auto& entry = it->path();
    if (lower_ascii(utf8_text(entry.filename())) == wanted) return entry;
  }
  return std::nullopt;
}

Result<std::string> read_whole_file(const fs::path& path, std::uintmax_t max_bytes, const char* too_large_code) {
  std::error_code ec;
  const auto size = fs::file_size(path, ec);
  if (ec) return std::unexpected(FomodError{"ReadFailed", "Could not read " + utf8_text(path)});
  if (size > max_bytes) {
    return std::unexpected(FomodError{too_large_code, utf8_text(path.filename()) + " exceeds the size limit"});
  }
  std::ifstream stream(path, std::ios::binary);
  if (!stream) return std::unexpected(FomodError{"ReadFailed", "Could not open " + utf8_text(path)});
  std::string bytes((std::istreambuf_iterator<char>(stream)), std::istreambuf_iterator<char>());
  return bytes;
}

std::string image_mime_for_relative(std::string_view relative) {
  const auto dot = relative.find_last_of('.');
  const auto extension = dot == std::string_view::npos ? std::string{} : lower_ascii(std::string(relative.substr(dot)));
  if (extension == ".png") return "image/png";
  if (extension == ".jpg" || extension == ".jpeg") return "image/jpeg";
  if (extension == ".gif") return "image/gif";
  if (extension == ".bmp") return "image/bmp";
  return {};
}

}  // namespace

Result<DecodedText> decode_bytes(std::string_view bytes) {
  DecodedText out;
  const auto byte_at = [&](std::size_t i) { return static_cast<unsigned char>(bytes[i]); };
  const bool bom_le = bytes.size() >= 2 && byte_at(0) == 0xFF && byte_at(1) == 0xFE;
  const bool bom_be = bytes.size() >= 2 && byte_at(0) == 0xFE && byte_at(1) == 0xFF;
  const bool bare_be = bytes.size() >= 2 && byte_at(0) == 0 && byte_at(1) == '<';
  if (bom_le || bom_be || bare_be || (bytes.size() >= 2 && byte_at(0) == '<' && byte_at(1) == 0)) {
    auto text = utf16_to_utf8(bytes.substr(bom_le || bom_be ? 2 : 0), bom_be || bare_be);
    if (!text) return std::unexpected(text.error());
    out.utf8 = std::move(*text);
    out.encoding = Encoding::utf16;
    return out;
  }
  if (bytes.size() >= 3 && byte_at(0) == 0xEF && byte_at(1) == 0xBB && byte_at(2) == 0xBF) bytes.remove_prefix(3);
  const auto declared = declared_encoding(bytes);
  const bool single_byte = declared == "windows-1252" || declared == "iso-8859-1" || declared == "latin1" ||
                           declared == "iso-8859-15" || declared == "us-ascii" || declared == "cp1252";
  if (valid_utf8(bytes)) {
    out.utf8 = std::string(bytes);
  } else {
    out.utf8 = latin1_to_utf8(bytes);
    out.note = (single_byte ? "Read as " + declared : "Not valid UTF-8; read as Latin-1") + " and will be saved as UTF-8.";
  }
  return out;
}

std::string encode_bytes(std::string_view utf8, Encoding encoding) {
  if (encoding == Encoding::utf8) return std::string(utf8);
  std::string out;
  out.reserve(utf8.size() * 2 + 2);
  out.push_back(static_cast<char>(0xFF));
  out.push_back(static_cast<char>(0xFE));
  const auto put = [&out](std::uint32_t unit) {
    out.push_back(static_cast<char>(unit & 0xFFu));
    out.push_back(static_cast<char>((unit >> 8u) & 0xFFu));
  };
  std::size_t i = 0;
  while (i < utf8.size()) {
    const auto lead = static_cast<unsigned char>(utf8[i]);
    std::size_t extra = 0;
    std::uint32_t cp = lead;
    if (lead >= 0xF0u) {
      extra = 3;
      cp = lead & 0x07u;
    } else if (lead >= 0xE0u) {
      extra = 2;
      cp = lead & 0x0Fu;
    } else if (lead >= 0xC0u) {
      extra = 1;
      cp = lead & 0x1Fu;
    }
    for (std::size_t k = 1; k <= extra && i + k < utf8.size(); ++k) {
      cp = (cp << 6u) | (static_cast<unsigned char>(utf8[i + k]) & 0x3Fu);
    }
    i += extra + 1;
    if (cp >= 0x10000u) {
      const auto shifted = cp - 0x10000u;
      put(0xD800u + (shifted >> 10u));
      put(0xDC00u + (shifted & 0x3FFu));
    } else {
      put(cp);
    }
  }
  return out;
}

std::optional<std::string> unsafe_relative_path(std::string_view relative) {
  for (const char c : relative) {
    if (static_cast<unsigned char>(c) < 0x20u) return "contains a control character";
    if (c == ':') return "contains ':' (drive letters and streams are not allowed)";
  }
  if (!relative.empty() && (relative.front() == '/' || relative.front() == '\\')) {
    return "must be relative to the mod folder";
  }
  for (const auto& segment : split_segments(relative)) {
    if (segment == "..") return "must not contain '..'";
  }
  return std::nullopt;
}

std::optional<fs::path> resolve_in_folder(const fs::path& root, std::string_view relative) {
  if (unsafe_relative_path(relative)) return std::nullopt;
  fs::path current = root;
  for (const auto& segment : split_segments(relative)) {
    if (segment == ".") continue;
    const auto next = child_named(current, segment);
    if (!next) return std::nullopt;
    current = *next;
  }
  return current;
}

FomodFiles locate_fomod_files(const fs::path& mod_folder) {
  FomodFiles files;
  std::error_code ec;
  const auto folder = child_named(mod_folder, "fomod");
  files.folder = folder && fs::is_directory(*folder, ec) ? *folder : mod_folder / "fomod";
  const auto info_path = fs::is_directory(files.folder, ec) ? child_named(files.folder, "info.xml") : std::nullopt;
  const auto module_path =
      fs::is_directory(files.folder, ec) ? child_named(files.folder, "ModuleConfig.xml") : std::nullopt;
  files.info_file = info_path ? *info_path : files.folder / "info.xml";
  files.module_file = module_path ? *module_path : files.folder / "ModuleConfig.xml";
  return files;
}

Result<ReadOutcome> read_fomod_folder(const fs::path& mod_folder) {
  std::error_code ec;
  if (!fs::is_directory(mod_folder, ec)) {
    return std::unexpected(FomodError{"NotADirectory", "Mod folder does not exist: " + utf8_text(mod_folder)});
  }
  ReadOutcome out;
  out.files = locate_fomod_files(mod_folder);

  const auto load = [&out](const fs::path& path, const char* label, auto parse, auto& slot, Encoding& encoding) {
    std::error_code exists;
    if (!fs::is_regular_file(path, exists)) return;
    auto bytes = read_whole_file(path, xml::k_max_xml_bytes * 2u, "FileTooLarge");
    if (!bytes) {
      out.errors.push_back(std::string(label) + ": " + bytes.error().message);
      return;
    }
    auto decoded = decode_bytes(*bytes);
    if (!decoded) {
      out.errors.push_back(std::string(label) + ": " + decoded.error().message);
      return;
    }
    if (!decoded->note.empty()) out.notes.push_back(std::string(label) + ": " + decoded->note);
    auto parsed = parse(decoded->utf8);
    if (!parsed) {
      out.errors.push_back(std::string(label) + ": " + parsed.error().message);
      return;
    }
    slot = std::move(*parsed);
    encoding = decoded->encoding;
  };
  load(out.files.info_file, "info.xml", [](std::string_view text) { return parse_info(text); }, out.document.info,
       out.document.info_encoding);
  load(out.files.module_file, "ModuleConfig.xml", [](std::string_view text) { return parse_module_config(text); },
       out.document.config, out.document.module_encoding);
  return out;
}

Result<WriteOutcome> write_fomod_folder(const fs::path& mod_folder, const FomodDocument& document, bool dry_run) {
  std::error_code ec;
  if (!fs::is_directory(mod_folder, ec)) {
    return std::unexpected(FomodError{"NotADirectory", "Mod folder does not exist: " + utf8_text(mod_folder)});
  }
  if (!document.info && !document.config) {
    return std::unexpected(FomodError{"NothingToWrite", "The document has neither info nor module configuration"});
  }
  WriteOutcome out;
  if (document.info) out.info_xml = write_info(*document.info, document.info_encoding);
  if (document.config) out.module_xml = write_module_config(*document.config, document.module_encoding);
  if (dry_run) return out;

  const auto files = locate_fomod_files(mod_folder);
  fs::create_directories(files.folder, ec);
  if (ec) return std::unexpected(FomodError{"WriteFailed", "Could not create " + utf8_text(files.folder)});

  struct Item {
    fs::path path;
    std::string bytes;
    bool existed = false;
  };
  std::vector<Item> items;
  if (document.info) items.push_back({files.info_file, encode_bytes(out.info_xml, document.info_encoding)});
  if (document.config) items.push_back({files.module_file, encode_bytes(out.module_xml, document.module_encoding)});

  std::vector<fo4::io::StagedFile> staged;
  const auto cancel_from = [&staged](std::size_t first) {
    for (std::size_t i = first; i < staged.size(); ++i) std::move(staged[i]).cancel();
  };
  try {
    for (const auto& item : items) {
      auto stage = fo4::io::StagedFile::create(item.path);
      stage.write(std::as_bytes(std::span<const char>(item.bytes.data(), item.bytes.size())));
      stage.finish();
      staged.push_back(std::move(stage));
    }
  } catch (const std::exception& ex) {
    cancel_from(0);
    return std::unexpected(FomodError{"WriteFailed", std::string("Could not stage the installer files: ") + ex.what()});
  }

  for (auto& item : items) {
    std::error_code local;
    if (!fs::is_regular_file(item.path, local)) continue;
    auto backup = item.path;
    backup += ".bak";
    fs::copy_file(item.path, backup, fs::copy_options::overwrite_existing, local);
    if (local) {
      cancel_from(0);
      return std::unexpected(FomodError{"BackupFailed", "Could not back up " + utf8_text(item.path)});
    }
    item.existed = true;
    out.backups.push_back(backup);
  }

  for (std::size_t i = 0; i < items.size(); ++i) {
    try {
      std::move(staged[i]).commit();
    } catch (const std::exception& ex) {
      for (std::size_t done = 0; done < i; ++done) {
        std::error_code restore;
        auto backup = items[done].path;
        backup += ".bak";
        if (items[done].existed) fs::copy_file(backup, items[done].path, fs::copy_options::overwrite_existing, restore);
        else fs::remove(items[done].path, restore);
      }
      cancel_from(i + 1);
      return std::unexpected(FomodError{"WriteFailed", "Could not write " + utf8_text(items[i].path) + ": " + ex.what()});
    }
    out.written.push_back(items[i].path);
  }
  return out;
}

Result<DirectoryListing> list_directory(const fs::path& mod_folder,
                                        std::string_view relative,
                                        std::size_t max_entries) {
  if (const auto problem = unsafe_relative_path(relative)) {
    return std::unexpected(FomodError{"InvalidArgument", "relative path " + *problem});
  }
  const auto directory = resolve_in_folder(mod_folder, relative);
  if (!directory) {
    return std::unexpected(FomodError{"NotFound", "No such folder in the mod: " + std::string(relative)});
  }
  std::error_code ec;
  const bool is_dir = fs::is_directory(*directory, ec);
  if (ec) {
    return std::unexpected(FomodError{"ReadFailed", "Could not inspect folder: " + ec.message()});
  }
  if (!is_dir) {
    return std::unexpected(FomodError{"NotFound", "No such folder in the mod: " + std::string(relative)});
  }
  DirectoryListing out;
  out.relative = std::string(relative);
  for (fs::directory_iterator it(*directory, ec), end; !ec && it != end; it.increment(ec)) {
    if (out.entries.size() >= max_entries) {
      out.truncated = true;
      break;
    }
    std::error_code local;
    const bool is_dir_entry = it->is_directory(local);
    const auto size = is_dir_entry ? std::uintmax_t{0} : it->file_size(local);
    out.entries.push_back(
        DirectoryEntry{utf8_text(it->path().filename()), is_dir_entry, local ? std::uintmax_t{0} : size});
  }
  if (ec) {
    return std::unexpected(FomodError{"ReadFailed", "Could not list folder: " + ec.message()});
  }
  std::ranges::sort(out.entries, [](const DirectoryEntry& a, const DirectoryEntry& b) {
    if (a.is_directory != b.is_directory) return a.is_directory;
    return lower_ascii(a.name) < lower_ascii(b.name);
  });
  return out;
}

Result<ImagePayload> read_image(const fs::path& mod_folder, std::string_view relative, std::uintmax_t max_bytes) {
  if (const auto problem = unsafe_relative_path(relative)) {
    return std::unexpected(FomodError{"InvalidArgument", "relative path " + *problem});
  }
  const auto mime = image_mime_for_relative(relative);
  if (mime.empty()) {
    return std::unexpected(FomodError{"InvalidArgument", "Only png, jpg, gif and bmp images can be previewed"});
  }
  const auto path = resolve_in_folder(mod_folder, relative);
  std::error_code ec;
  if (!path || !fs::is_regular_file(*path, ec)) {
    return std::unexpected(FomodError{"NotFound", "No such image in the mod: " + std::string(relative)});
  }
  auto bytes = read_whole_file(*path, max_bytes, "TooLarge");
  if (!bytes) return std::unexpected(bytes.error());
  return ImagePayload{mime, std::move(*bytes)};
}

}  // namespace fo4::fomod
