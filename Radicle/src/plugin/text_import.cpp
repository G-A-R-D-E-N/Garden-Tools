#include "text_export_format.hpp"

#include "fo4/binary/cursor.hpp"
#include "fo4/binary/zlib_bound.hpp"
#include "fo4/core/signature.hpp"
#include "fo4/plugin/writer.hpp"
#include "fo4/plugin_core/reader.hpp"
#include "fo4/plugin_core/visit.hpp"

#include <algorithm>
#include <initializer_list>
#include <set>
#include <utility>
#include <zlib.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#else
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace fo4 {
namespace {

using text_export::Json;

#ifdef _WIN32

struct ReadHandle {
  HANDLE value = INVALID_HANDLE_VALUE;
  ~ReadHandle() { close(); }
  ReadHandle() = default;
  explicit ReadHandle(HANDLE h) : value(h) {}
  ReadHandle(const ReadHandle&) = delete;
  ReadHandle& operator=(const ReadHandle&) = delete;
  ReadHandle(ReadHandle&& other) noexcept : value(other.value) { other.value = INVALID_HANDLE_VALUE; }
  ReadHandle& operator=(ReadHandle&& other) noexcept {
    if (this != &other) {
      close();
      value = other.value;
      other.value = INVALID_HANDLE_VALUE;
    }
    return *this;
  }
  void close() {
    if (value != INVALID_HANDLE_VALUE) {
      ::CloseHandle(value);
      value = INVALID_HANDLE_VALUE;
    }
  }
};

std::filesystem::path final_path_of_handle(HANDLE handle, const std::filesystem::path& fallback) {
  const DWORD needed = ::GetFinalPathNameByHandleW(handle, nullptr, 0, FILE_NAME_NORMALIZED);
  if (needed == 0) return fallback;
  std::wstring buffer(needed, L'\0');
  const DWORD written = ::GetFinalPathNameByHandleW(handle, buffer.data(), needed, FILE_NAME_NORMALIZED);
  if (written == 0 || written >= needed) return fallback;
  buffer.resize(written);
  return std::filesystem::path(buffer);
}

std::string relative_key(const std::filesystem::path& root, const std::filesystem::path& file) {
  std::string key;
  for (const auto& part : std::filesystem::relative(file, root)) {
    if (!key.empty()) key += '/';
    key += io::utf8(part);
  }
  return key;
}

class ImportRoot {
 public:
  explicit ImportRoot(const std::filesystem::path& dir) : display_dir_(dir) {
    const auto stripped = text_export::strip_trailing_separators(dir);
    handle_.value = ::CreateFileW(stripped.c_str(), FILE_LIST_DIRECTORY | FILE_TRAVERSE | SYNCHRONIZE,
                                  FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                  FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (handle_.value == INVALID_HANDLE_VALUE) {
      throw std::invalid_argument("fo4txt: not a folder: " + io::utf8(dir));
    }
    BY_HANDLE_FILE_INFORMATION info{};
    if (!::GetFileInformationByHandle(handle_.value, &info)) {
      throw std::invalid_argument("fo4txt: not a folder: " + io::utf8(dir));
    }
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
      throw std::invalid_argument("fo4txt: folder is a link or reparse point: " + io::utf8(dir));
    }
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) {
      throw std::invalid_argument("fo4txt: not a folder: " + io::utf8(dir));
    }
    anchored_path_ = final_path_of_handle(handle_.value, stripped);
  }

  std::optional<std::string> try_read_relative(const std::string& relative) const {
    const auto parts = text_export::split_relative_parts(relative);
    auto current = anchored_path_;
    std::vector<ReadHandle> held_dirs;
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
      current /= io::from_utf8(parts[i]);
      ReadHandle sub(::CreateFileW(current.c_str(), FILE_LIST_DIRECTORY | FILE_TRAVERSE | SYNCHRONIZE,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING,
                                   FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
      if (sub.value == INVALID_HANDLE_VALUE) return std::nullopt;
      BY_HANDLE_FILE_INFORMATION info{};
      if (!::GetFileInformationByHandle(sub.value, &info)) return std::nullopt;
      if ((info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
        throw std::invalid_argument("fo4txt: entry is a link or reparse point: " + relative);
      }
      if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) == 0) return std::nullopt;
      current = final_path_of_handle(sub.value, current);
      held_dirs.push_back(std::move(sub));
    }
    const auto leaf = current / io::from_utf8(parts.back());
    ReadHandle file(::CreateFileW(leaf.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                                  FILE_FLAG_OPEN_REPARSE_POINT, nullptr));
    if (file.value == INVALID_HANDLE_VALUE) return std::nullopt;
    BY_HANDLE_FILE_INFORMATION info{};
    if (!::GetFileInformationByHandle(file.value, &info)) return std::nullopt;
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) != 0) {
      throw std::invalid_argument("fo4txt: entry is a link or reparse point: " + relative);
    }
    if ((info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) != 0) return std::nullopt;
    if (::GetFileType(file.value) != FILE_TYPE_DISK) return std::nullopt;
    std::string out;
    char buf[16384];
    DWORD read = 0;
    while (::ReadFile(file.value, buf, sizeof(buf), &read, nullptr)) {
      if (read == 0) break;
      out.append(buf, read);
    }
    return out;
  }

  std::vector<std::string> list_regular_files() const {
    std::vector<std::string> files;
    for (const auto& entry : std::filesystem::recursive_directory_iterator(anchored_path_)) {
      if (text_export::is_link_or_reparse_point(entry.path())) {
        throw std::invalid_argument("fo4txt: entry is a link or reparse point: " + io::utf8(entry.path()));
      }
      if (entry.is_regular_file()) files.push_back(relative_key(anchored_path_, entry.path()));
    }
    return files;
  }

  const std::filesystem::path& display_dir() const noexcept { return display_dir_; }

 private:
  std::filesystem::path display_dir_;
  ReadHandle handle_;
  std::filesystem::path anchored_path_;
};

#else

struct ReadFd {
  int fd = -1;
  ~ReadFd() { close(); }
  ReadFd() = default;
  explicit ReadFd(int v) : fd(v) {}
  ReadFd(const ReadFd&) = delete;
  ReadFd& operator=(const ReadFd&) = delete;
  void close() {
    if (fd >= 0) {
      ::close(fd);
      fd = -1;
    }
  }
};

void scan_dir_at(int dir_fd, const std::string& prefix, std::vector<std::string>& out) {
  std::vector<std::string> names;
  {
    const int dup_fd = ::dup(dir_fd);
    if (dup_fd < 0) throw std::runtime_error("fo4txt: cannot inspect import folder");
    DIR* dir = ::fdopendir(dup_fd);
    if (dir == nullptr) {
      ::close(dup_fd);
      throw std::runtime_error("fo4txt: cannot inspect import folder");
    }
    ::rewinddir(dir);
    for (;;) {
      errno = 0;
      const struct dirent* entry = ::readdir(dir);
      if (entry == nullptr) {
        const int saved_errno = errno;
        ::closedir(dir);
        if (saved_errno != 0) {
          throw std::runtime_error("fo4txt: cannot read import folder");
        }
        break;
      }
      const std::string_view name(entry->d_name);
      if (name != "." && name != "..") names.emplace_back(name);
    }
  }
  for (const auto& name : names) {
    const auto rel = prefix.empty() ? name : (prefix + "/" + name);
    struct stat st{};
    if (::fstatat(dir_fd, name.c_str(), &st, AT_SYMLINK_NOFOLLOW) != 0) {
      throw std::runtime_error("fo4txt: cannot inspect import entry: " + rel);
    }
    if (S_ISLNK(st.st_mode)) {
      throw std::invalid_argument("fo4txt: entry is a link or reparse point: " + rel);
    }
    if (S_ISDIR(st.st_mode)) {
      ReadFd child(::openat(dir_fd, name.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
      if (child.fd < 0) {
        if (errno == ELOOP) throw std::invalid_argument("fo4txt: entry is a link or reparse point: " + rel);
        throw std::runtime_error("fo4txt: cannot open import subfolder: " + rel);
      }
      scan_dir_at(child.fd, rel, out);
    } else if (S_ISREG(st.st_mode)) {
      out.push_back(rel);
    }
  }
}

class ImportRoot {
 public:
  explicit ImportRoot(const std::filesystem::path& dir) : display_dir_(dir) {
    const auto stripped = text_export::strip_trailing_separators(dir);
    root_fd_.fd = ::open(stripped.c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC);
    if (root_fd_.fd < 0) {
      if (errno == ELOOP) {
        throw std::invalid_argument("fo4txt: folder is a link or reparse point: " + io::utf8(dir));
      }
      throw std::invalid_argument("fo4txt: not a folder: " + io::utf8(dir));
    }
    struct stat st{};
    if (::fstat(root_fd_.fd, &st) != 0 || !S_ISDIR(st.st_mode)) {
      throw std::invalid_argument("fo4txt: not a folder: " + io::utf8(dir));
    }
  }

  std::optional<std::string> try_read_relative(const std::string& relative) const {
    const auto parts = text_export::split_relative_parts(relative);
    ReadFd owned_cur;
    int cur = root_fd_.fd;
    for (std::size_t i = 0; i + 1 < parts.size(); ++i) {
      ReadFd next(::openat(cur, parts[i].c_str(), O_RDONLY | O_DIRECTORY | O_NOFOLLOW | O_CLOEXEC));
      if (next.fd < 0) {
        if (errno == ELOOP) throw std::invalid_argument("fo4txt: entry is a link or reparse point: " + relative);
        return std::nullopt;
      }
      owned_cur.close();
      owned_cur.fd = next.fd;
      next.fd = -1;
      cur = owned_cur.fd;
    }
    ReadFd file(::openat(cur, parts.back().c_str(), O_RDONLY | O_NOFOLLOW | O_CLOEXEC | O_NONBLOCK));
    if (file.fd < 0) {
      if (errno == ELOOP) throw std::invalid_argument("fo4txt: entry is a link or reparse point: " + relative);
      return std::nullopt;
    }
    struct stat st{};
    if (::fstat(file.fd, &st) != 0 || !S_ISREG(st.st_mode)) return std::nullopt;
    std::string out;
    char buf[16384];
    for (;;) {
      const ssize_t n = ::read(file.fd, buf, sizeof(buf));
      if (n < 0) {
        if (errno == EINTR) continue;
        throw std::runtime_error("fo4txt: cannot read " + relative);
      }
      if (n == 0) break;
      out.append(buf, static_cast<std::size_t>(n));
    }
    return out;
  }

  std::vector<std::string> list_regular_files() const {
    std::vector<std::string> files;
    scan_dir_at(root_fd_.fd, {}, files);
    return files;
  }

  const std::filesystem::path& display_dir() const noexcept { return display_dir_; }

 private:
  std::filesystem::path display_dir_;
  ReadFd root_fd_;
};

#endif

struct ImportState {
  const ImportRoot& root;
  const text_export::TextLayout& layout;
  std::set<std::string> expected;
  bool localized{false};
};

bool is_strict(const text_export::TextLayout& layout) { return layout.format == TextFormat::yaml; }

// Invariant: a YAML source is edited by hand, so a key the import would not read is refused rather than dropped.
void require_known_keys(const text_export::TextLayout& layout, const Json& object,
                        std::initializer_list<std::string_view> known, std::string_view what) {
  if (!is_strict(layout) || !object.is_object()) return;
  for (const auto& item : object.items()) {
    if (std::find(known.begin(), known.end(), std::string_view(item.key())) == known.end()) {
      throw std::invalid_argument("fo4txt: unknown key '" + item.key() + "' in " + std::string(what));
    }
  }
}

void require_known_record_keys(const text_export::TextLayout& layout, const Json& document) {
  if (!is_strict(layout)) return;
  require_known_keys(layout, document,
                     {"signature", "form_id", "header", "compressed", "subrecords", "compressed_payload", "labels"},
                     "a record");
  require_known_keys(layout, text_export::field(document, "header"),
                     {"flags", "form_version", "timestamp", "version_control", "vc_version"}, "a record header");
  for (const auto& entry : text_export::array_field(document, "subrecords")) {
    require_known_keys(layout, entry, {"sig", "hex", "zstring", "extended"}, "a subrecord");
  }
  if (document.contains("compressed_payload")) {
    require_known_keys(layout, text_export::field(document, "compressed_payload"),
                       {"declared_size", "base64", "subrecords_fnv1a64"}, "compressed_payload");
  }
}

// Invariant: labels are a read-only view of the bytes, so an edited label is refused rather than ignored.
void require_current_labels(const text_export::TextLayout& layout, const Json& document, const Record& record,
                            bool localized) {
  if (!is_strict(layout) || !document.contains("labels")) return;
  if (document.at("labels") != text_export::schema_labels_json(record, localized)) {
    throw std::invalid_argument("fo4txt: labels of " + record.header.signature.to_string() + " " +
                                text_export::u32_hex(record.header.form_id.value()) +
                                " disagree with its subrecords; labels are not read back, so edit the hex or zstring "
                                "and delete the labels");
  }
}

std::uint16_t optional_u16(const Json& object, const char* key) {
  if (!object.contains(key)) return 0;
  return static_cast<std::uint16_t>(text_export::unsigned_field(object, key, 0xFFFFu));
}

std::uint16_t required_u16(const Json& object, const char* key) {
  return static_cast<std::uint16_t>(text_export::unsigned_field(object, key, 0xFFFFu));
}

Signature signature_from_text(const std::string& text) {
  if (!text_export::is_plain_signature(text)) {
    throw std::invalid_argument("fo4txt: signature is not 4 plain characters: " + text);
  }
  return Signature::from_string(text);
}

Signature subrecord_signature_from_text(const std::string& text) {
  if (text.size() == 4 && text_export::is_printable_ascii(text)) return Signature::from_string(text);
  if (text.size() == 10 && text.starts_with("0x")) {
    return Signature::from_bytes(text_export::parse_u32_hex(text));
  }
  throw std::invalid_argument("fo4txt: subrecord signature is neither 4 printable characters nor 0x hex: " +
                              text);
}

std::optional<std::vector<std::byte>> try_inflate_raw_payload(const RawCompressedPayload& raw) {
  constexpr std::uint64_t k_max_uncompressed_bytes = std::uint64_t{1} << 30;
  if (raw.bytes.empty() || raw.bytes.size() > std::numeric_limits<uInt>::max()) return std::nullopt;
  const auto limit = static_cast<std::uint64_t>(raw.bytes.size()) * binary::k_zlib_max_expansion +
                     binary::k_zlib_slack_bytes;
  if (raw.declared_size > limit || raw.declared_size > k_max_uncompressed_bytes) return std::nullopt;
  std::vector<std::byte> inflated(raw.declared_size == 0 ? 1 : raw.declared_size);
  z_stream stream{};
  if (inflateInit2(&stream, MAX_WBITS) != Z_OK) return std::nullopt;
  stream.next_in = const_cast<Bytef*>(reinterpret_cast<const Bytef*>(raw.bytes.data()));
  stream.avail_in = static_cast<uInt>(raw.bytes.size());
  stream.next_out = reinterpret_cast<Bytef*>(inflated.data());
  stream.avail_out = static_cast<uInt>(inflated.size());
  const int rc = inflate(&stream, Z_FINISH);
  const auto produced = static_cast<std::size_t>(stream.total_out);
  const auto consumed = static_cast<std::size_t>(stream.total_in);
  inflateEnd(&stream);
  if (rc != Z_STREAM_END || consumed != raw.bytes.size() || produced != raw.declared_size) return std::nullopt;
  inflated.resize(produced);
  return inflated;
}

bool subrecord_matches(const Subrecord& want, Signature signature, bool extended, std::span<const std::byte> data) {
  if (want.signature != signature || want.extended_size != extended || want.data.size() != data.size()) return false;
  for (std::size_t i = 0; i < data.size(); ++i) {
    if (want.data[i] != data[i]) return false;
  }
  return true;
}

bool compressed_stream_matches_subrecords(const RawCompressedPayload& raw, const SubrecordList& expected) {
  const auto inflated = try_inflate_raw_payload(raw);
  if (!inflated) return false;
  binary::Cursor cursor{*inflated, 0};
  std::optional<std::uint32_t> extended_size;
  std::size_t index = 0;
  while (!cursor.at_end()) {
    if (cursor.remaining() < k_subrecord_header_size || index >= expected.size()) return false;
    const auto signature = cursor.read_signature();
    std::uint32_t size = cursor.read_u16();
    const bool extended = extended_size.has_value();
    if (extended_size) {
      size = *extended_size;
      extended_size.reset();
    }
    if (size > cursor.remaining()) return false;
    const auto data = cursor.read_bytes(size);
    if (signature == sig_xxxx) {
      if (data.size() != 4) return false;
      extended_size = binary::Cursor{data, 0}.read_u32();
    }
    if (!subrecord_matches(expected[index++], signature, extended, data)) return false;
  }
  return !extended_size && index == expected.size();
}

std::vector<std::byte> zstring_bytes(const Json& entry) {
  if (entry.contains("hex")) throw std::invalid_argument("fo4txt: subrecord holds both hex and zstring");
  const auto utf8 = text_export::string_field(entry, "zstring");
  const auto encoded = text::utf8_to_windows1252(utf8);
  if (!encoded || encoded->find('\0') != std::string::npos) {
    throw std::invalid_argument("fo4txt: zstring is not a Windows-1252 string without NUL: " + utf8);
  }
  std::vector<std::byte> data;
  data.reserve(encoded->size() + 1);
  for (const char ch : *encoded) data.push_back(std::byte{static_cast<std::uint8_t>(ch)});
  data.push_back(std::byte{0});
  return data;
}

Record record_from_json(const Json& document) {
  Record record;
  record.header.signature = signature_from_text(text_export::string_field(document, "signature"));
  record.header.form_id = RawFormId{text_export::parse_u32_hex(text_export::string_field(document, "form_id"))};
  const auto& header = text_export::field(document, "header");
  record.header.flags =
      RecordFlags{text_export::parse_u32_hex(text_export::string_field(header, "flags"))};
  record.header.form_version = optional_u16(header, "form_version");
  record.header.timestamp = optional_u16(header, "timestamp");
  record.header.version_control = optional_u16(header, "version_control");
  record.header.vc_version = optional_u16(header, "vc_version");
  record.compressed = text_export::bool_field(document, "compressed");
  if (record.compressed != record.header.flags.is_compressed()) {
    throw std::invalid_argument("fo4txt: record " + record.header.signature.to_string() +
                                " compressed flag disagrees with its header flags");
  }
  for (const auto& entry : text_export::array_field(document, "subrecords")) {
    Subrecord sub;
    sub.signature = subrecord_signature_from_text(text_export::string_field(entry, "sig"));
    if (entry.contains("zstring")) {
      sub.data = zstring_bytes(entry);
    } else {
      sub.data = text_export::hex_decode(text_export::string_field(entry, "hex"));
    }
    if (entry.contains("extended")) {
      sub.extended_size = text_export::bool_field(entry, "extended");
    }
    record.subrecords.push_back(std::move(sub));
  }
  if (document.contains("compressed_payload")) {
    if (!record.compressed) {
      throw std::invalid_argument("fo4txt: record " + record.header.signature.to_string() +
                                  " has a compressed payload but is not compressed");
    }
    const auto& stored = text_export::field(document, "compressed_payload");
    RawCompressedPayload raw;
    raw.declared_size = text_export::unsigned_field(stored, "declared_size", std::numeric_limits<std::uint32_t>::max());
    raw.bytes = text_export::base64_decode(text_export::string_field(stored, "base64"));
    if (text_export::string_field(stored, "subrecords_fnv1a64") == text_export::subrecords_digest(record.subrecords) &&
        compressed_stream_matches_subrecords(raw, record.subrecords)) {
      record.raw_compressed = std::move(raw);
    }
  }
  return record;
}

void require_record_path(const std::string& relative, std::string_view extension) {
  const auto slash = relative.find('/');
  if (slash != 4 || !text_export::is_plain_signature(relative.substr(0, 4)) ||
      relative.find('/', slash + 1) != std::string::npos || relative.find('\\') != std::string::npos) {
    throw std::invalid_argument("fo4txt: manifest record path must be SIG/name" + std::string(extension) + ": " +
                                relative);
  }
  const auto name = relative.substr(slash + 1);
  if (!name.ends_with(extension) || !text_export::is_safe_name(name)) {
    throw std::invalid_argument("fo4txt: manifest record path has an unusable file name: " + relative);
  }
}

Record read_record_file(ImportState& state, const std::string& relative) {
  require_record_path(relative, state.layout.record_extension);
  if (!state.expected.insert(text::fold(relative)).second) {
    throw std::invalid_argument("fo4txt: manifests name record file twice: " + relative);
  }
  const auto text = state.root.try_read_relative(relative);
  if (!text) {
    throw std::invalid_argument("fo4txt: manifest names a missing record file: " + relative);
  }
  const auto document = text_export::parse_document(*text, state.root.display_dir() / io::from_utf8(relative));
  try {
    require_known_record_keys(state.layout, document);
    auto record = record_from_json(document);
    require_current_labels(state.layout, document, record, state.localized);
    return record;
  } catch (const std::invalid_argument& error) {
    throw std::invalid_argument(std::string(error.what()) + " (in " + relative + ")");
  }
}

GroupHeader group_header_from_json(const Json& object) {
  GroupHeader header;
  header.group_type = text_export::int32_field(object, "group_type");
  const auto label = text_export::string_field(object, "label");
  if (label.size() == 4) {
    for (std::size_t index = 0; index < 4; ++index) {
      header.label[index] = std::byte{static_cast<std::uint8_t>(label[index])};
    }
  } else if (label.size() == 10) {
    header.set_label_as_u32(text_export::parse_u32_hex(label));
  } else {
    throw std::invalid_argument("fo4txt: group label is neither 4 characters nor a hex value: " + label);
  }
  header.timestamp = required_u16(object, "timestamp");
  header.version_control = required_u16(object, "version_control");
  header.form_version = required_u16(object, "form_version");
  header.unknown = required_u16(object, "unknown");
  return header;
}

Group read_group(ImportState& state, const Json& object) {
  Group group;
  group.header = group_header_from_json(object);
  for (const auto& child : text_export::array_field(object, "children")) {
    if (!child.is_object() || child.size() != 1) {
      throw std::invalid_argument("fo4txt: group child must hold exactly one record or group entry");
    }
    require_known_keys(state.layout, child, {"record", "group"}, "a group child");
    if (child.contains("record")) {
      group.children.emplace_back(read_record_file(state, text_export::string_field(child, "record")));
    } else if (child.contains("group")) {
      const auto& nested = text_export::field(child, "group");
      require_known_keys(state.layout, nested,
                         {"label", "group_type", "timestamp", "version_control", "form_version", "unknown", "children"},
                         "a nested group");
      group.children.emplace_back(read_group(state, nested));
    } else {
      throw std::invalid_argument("fo4txt: group child must hold exactly one record or group entry");
    }
  }
  return group;
}

const text_export::TextLayout& detect_layout(const ImportRoot& root) {
  const bool yaml = root.try_read_relative(std::string(text_export::k_yaml_layout.header_file)).has_value();
  const bool json = root.try_read_relative(std::string(text_export::k_json_layout.header_file)).has_value();
  if (yaml && json) {
    throw std::invalid_argument("fo4txt: folder has both header.json and header.yaml: " +
                                io::utf8(root.display_dir()));
  }
  return yaml ? text_export::k_yaml_layout : text_export::k_json_layout;
}

Json read_header_document(const ImportRoot& root, const text_export::TextLayout& layout) {
  const auto header_name = std::string(layout.header_file);
  const auto text = root.try_read_relative(header_name);
  if (!text) {
    throw std::invalid_argument("fo4txt: folder has no header.json or header.yaml: " + io::utf8(root.display_dir()));
  }
  const auto header_path = root.display_dir() / header_name;
  auto document = text_export::parse_document(*text, header_path);
  if (text_export::string_field(document, "format") != layout.marker) {
    throw std::invalid_argument("fo4txt: unknown format marker in " + io::utf8(header_path));
  }
  return document;
}

Plugin plugin_from_header(const Json& document, const text_export::TextLayout& layout) {
  require_known_keys(layout, document, {"format", "filename", "tes4", "groups", "record_count"}, "the header");
  const auto filename = text_export::string_field(document, "filename");
  if (!text_export::is_safe_name(filename)) {
    throw std::invalid_argument("fo4txt: plugin filename is not a plain file name: " + filename);
  }
  text_export::require_windows1252(filename, "plugin filename");

  Plugin plugin;
  plugin.key = PluginKey::from_filename(filename);
  if (plugin.key.filename() != filename) {
    throw std::invalid_argument("fo4txt: plugin filename is not a bare plugin name: " + filename);
  }
  const auto& tes4 = text_export::field(document, "tes4");
  require_known_record_keys(layout, tes4);
  plugin.tes4 = record_from_json(tes4);
  if (plugin.tes4.header.signature != sig_tes4) {
    throw std::invalid_argument("fo4txt: tes4 entry is not a TES4 record");
  }
  plugin.header = parse_tes4_header(plugin.tes4);
  require_current_labels(layout, tes4, plugin.tes4, plugin.header.tes4_flags.is_localized());
  for (const auto& master : plugin.header.masters) {
    text_export::require_windows1252(master.key.filename(), "master name");
  }
  return plugin;
}

Group read_top_group(ImportState& state, const Json& entry) {
  const auto label = text_export::string_field(entry, "label");
  if (!text_export::is_plain_signature(label)) {
    throw std::invalid_argument("fo4txt: top-level group label is not a record signature: " + label);
  }
  std::string folder = label;
  for (std::size_t suffix = 2;
       state.expected.contains(text::fold(folder + "/" + std::string(state.layout.group_file))); ++suffix) {
    folder = label + "~" + std::to_string(suffix);
  }
  require_known_keys(state.layout, entry,
                     {"label", "group_type", "timestamp", "version_control", "form_version", "unknown"},
                     "a header group entry");
  const auto relative = folder + "/" + std::string(state.layout.group_file);
  state.expected.insert(text::fold(relative));
  const auto text = state.root.try_read_relative(relative);
  if (!text) {
    throw std::invalid_argument("fo4txt: missing group manifest: " + relative);
  }
  const auto manifest = text_export::parse_document(*text, state.root.display_dir() / io::from_utf8(relative));
  auto group = read_group(state, manifest);
  Json fields = manifest;
  fields.erase("children");
  if (fields != entry) {
    throw std::invalid_argument("fo4txt: group manifest disagrees with " + std::string(state.layout.header_file) +
                                ": " + relative);
  }
  return group;
}

void reject_unnamed_files(const ImportState& state) {
  std::set<std::string> seen;
  for (const auto& key : state.root.list_regular_files()) {
    const auto folded = text::fold(key);
    if (!state.expected.contains(folded)) {
      throw std::invalid_argument("fo4txt: file is not named by any manifest: " + key);
    }
    if (!seen.insert(folded).second) {
      throw std::invalid_argument("fo4txt: duplicate file differing only in case: " + key);
    }
  }
}

Subrecord* hedr_with_count(Plugin& plugin) {
  Subrecord* hedr = nullptr;
  for (auto& sub : plugin.tes4.subrecords) {
    if (sub.signature == sig_hedr) hedr = &sub;
  }
  return hedr != nullptr && hedr->data.size() >= 8 ? hedr : nullptr;
}

void set_record_count(Plugin& plugin, Subrecord& hedr, std::uint32_t count) {
  for (std::size_t i = 0; i < 4; ++i) {
    hedr.data[4 + i] = std::byte{static_cast<std::uint8_t>(count >> (8 * i))};
  }
  plugin.header.record_count = count;
}

// Invariant: export zeroes the HEDR count, so an import without a stored override restores the counted value.
void restore_record_count(Plugin& plugin, const Json& document) {
  auto* hedr = hedr_with_count(plugin);
  if (!document.contains("record_count")) {
    if (hedr != nullptr) set_record_count(plugin, *hedr, expected_hedr_record_count(plugin));
    return;
  }
  const auto& counts = text_export::field(document, "record_count");
  constexpr auto max = std::numeric_limits<std::uint32_t>::max();
  const auto stored = text_export::unsigned_field(counts, "stored", max);
  if (text_export::unsigned_field(counts, "counted", max) != expected_hedr_record_count(plugin)) return;
  if (hedr == nullptr) throw std::invalid_argument("fo4txt: record_count needs a TES4 HEDR of at least 8 bytes");
  set_record_count(plugin, *hedr, stored);
  plugin.original_structure_fingerprint = (static_cast<std::uint64_t>(collect_groups(plugin).size()) << 32) |
                                          static_cast<std::uint64_t>(collect_records(plugin).size());
}

}

Plugin import_plugin_text(const std::filesystem::path& fo4txt_dir) {
  ImportRoot root(fo4txt_dir);
  const auto& layout = detect_layout(root);
  const auto document = read_header_document(root, layout);
  auto plugin = plugin_from_header(document, layout);
  ImportState state{root, layout, {text::fold(std::string(layout.header_file))},
                    plugin.header.tes4_flags.is_localized()};
  if (document.contains("record_count")) {
    require_known_keys(layout, text_export::field(document, "record_count"), {"stored", "counted"}, "record_count");
  }
  for (const auto& entry : text_export::array_field(document, "groups")) {
    plugin.groups.push_back(read_top_group(state, entry));
  }
  reject_unnamed_files(state);
  restore_record_count(plugin, document);
  assign_record_form_keys(plugin);
  if (is_strict(layout)) text_export::require_lossless_write(plugin);
  return plugin;
}

}
