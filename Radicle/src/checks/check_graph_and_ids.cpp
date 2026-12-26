#include "fo4/checks/plugin_validation.hpp"
#include "fo4/checks/conflict_kind.hpp"
#include "fo4/core/hash.hpp"
#include "fo4/io/path_text.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cstring>
#include <fstream>
#include <limits>
#include <system_error>
#include <cstdio>
#include <iterator>
#include <utility>

// --- merged from src/checks/duplicate_formid.cpp ---
namespace fo4 {

namespace {

std::uint32_t read_u32_le(const std::byte* data) noexcept {
  const auto b0 = static_cast<std::uint32_t>(static_cast<unsigned char>(data[0]));
  const auto b1 = static_cast<std::uint32_t>(static_cast<unsigned char>(data[1]));
  const auto b2 = static_cast<std::uint32_t>(static_cast<unsigned char>(data[2]));
  const auto b3 = static_cast<std::uint32_t>(static_cast<unsigned char>(data[3]));
  return b0 | (b1 << 8u) | (b2 << 16u) | (b3 << 24u);
}

std::string read_signature(const std::byte* data) {
  std::string sig(4, '?');
  for (std::size_t i = 0; i < 4; ++i) {
    const auto ch = static_cast<unsigned char>(data[i]);
    if (ch >= 0x20u && ch < 0x7Fu && ch != ',') {
      sig[i] = static_cast<char>(ch);
    }
  }
  return sig;
}

class ByteReader {
 public:
  explicit ByteReader(std::span<const std::byte> bytes) noexcept : bytes_(bytes) {}

  std::uint64_t size() const noexcept { return static_cast<std::uint64_t>(bytes_.size()); }

  bool read_header(std::uint64_t offset, std::array<std::byte, kDuplicateFormIdHeaderLength>& out) const noexcept {
    if (offset > size() || size() - offset < kDuplicateFormIdHeaderLength) {
      return false;
    }
    std::memcpy(out.data(), bytes_.data() + static_cast<std::size_t>(offset), kDuplicateFormIdHeaderLength);
    return true;
  }

 private:
  std::span<const std::byte> bytes_;
};

class FileReader {
 public:
  FileReader(std::ifstream& stream, std::uint64_t size) noexcept : stream_(stream), size_(size) {}

  std::uint64_t size() const noexcept { return size_; }

  bool read_header(std::uint64_t offset, std::array<std::byte, kDuplicateFormIdHeaderLength>& out) const {
    if (offset > size_ || size_ - offset < kDuplicateFormIdHeaderLength) {
      return false;
    }
    stream_.clear();
    stream_.seekg(static_cast<std::streamoff>(offset), std::ios::beg);
    if (!stream_) {
      io_failed_ = true;
      return false;
    }
    stream_.read(reinterpret_cast<char*>(out.data()), static_cast<std::streamsize>(out.size()));
    if (stream_.gcount() != static_cast<std::streamsize>(out.size()) || !stream_) {
      io_failed_ = true;
      return false;
    }
    return true;
  }

  bool io_failed() const noexcept { return io_failed_; }

 private:
  std::ifstream& stream_;
  std::uint64_t size_{0};
  mutable bool io_failed_{false};
};

template <typename Reader>
struct ScanState {
  const Reader& reader;
  std::unordered_map<std::uint32_t, std::string> first_types{};
  std::unordered_map<std::uint32_t, DuplicateFormIdEntry> duplicates{};
  std::optional<std::string> error{};
  bool io_error{false};
};

template <typename Reader>
bool scan_range(ScanState<Reader>& state, std::uint64_t start, std::uint64_t end, int depth) {
  if (depth > kDuplicateFormIdMaxGroupDepth) {
    state.error = "Plugin GRUP nesting exceeds maximum depth of 128.";
    return false;
  }

  std::uint64_t pos = start;
  std::array<std::byte, kDuplicateFormIdHeaderLength> header{};
  while (pos < end) {
    if (end - pos < kDuplicateFormIdHeaderLength) {
      state.error = "Truncated plugin record header.";
      return false;
    }
    if (!state.reader.read_header(pos, header)) {
      if constexpr (requires { state.reader.io_failed(); }) {
        if (state.reader.io_failed()) {
          state.io_error = true;
          state.error = "Failed to read plugin header.";
          return false;
        }
      }
      state.error = "Truncated plugin record header.";
      return false;
    }

    const std::string sig = read_signature(header.data());
    const std::uint32_t size = read_u32_le(header.data() + 4);

    if (sig == "GRUP") {
      if (size < kDuplicateFormIdHeaderLength) {
        state.error = "Invalid GRUP size in plugin.";
        return false;
      }
      if (size > end - pos) {
        state.error = "GRUP extends past end of parent range.";
        return false;
      }
      const std::uint64_t group_end = pos + size;
      if (!scan_range(state, pos + kDuplicateFormIdHeaderLength, group_end, depth + 1)) {
        return false;
      }
      pos = group_end;
      continue;
    }

    const std::uint64_t total_size = static_cast<std::uint64_t>(kDuplicateFormIdHeaderLength) + size;
    if (total_size > end - pos) {
      state.error = "Record extends past end of parent range.";
      return false;
    }
    const std::uint64_t record_end = pos + total_size;

    if (sig != "TES4") {
      const std::uint32_t raw_form_id = read_u32_le(header.data() + 12);
      auto [it, inserted] = state.first_types.try_emplace(raw_form_id, sig);
      if (!inserted) {
        auto& dup = state.duplicates[raw_form_id];
        if (dup.count == 0) {
          dup.raw_form_id = raw_form_id;
          dup.count = 2;
          dup.record_types.push_back(it->second);
          dup.record_types.push_back(sig);
        } else {
          dup.count += 1;
          dup.record_types.push_back(sig);
        }
      }
    }

    pos = record_end;
  }

  if (pos != end) {
    state.error = "Plugin scan did not end at expected boundary.";
    return false;
  }
  return true;
}

template <typename Reader>
DuplicateFormIdScanResult finalize_scan(const Reader& reader) {
  ScanState<Reader> state{reader, {}, {}, {}, false};
  DuplicateFormIdScanResult result;
  if (!scan_range(state, 0, reader.size(), 0)) {
    result.error = std::move(state.error);
    result.is_io_error = state.io_error;
    return result;
  }

  result.duplicates.reserve(state.duplicates.size());
  for (auto& [raw_id, entry] : state.duplicates) {
    result.duplicates.push_back(std::move(entry));
  }
  std::sort(result.duplicates.begin(), result.duplicates.end(),
            [](const DuplicateFormIdEntry& a, const DuplicateFormIdEntry& b) {
              return a.raw_form_id < b.raw_form_id;
            });
  return result;
}

}  // namespace

DuplicateFormIdScanResult scan_duplicate_form_ids(std::span<const std::byte> bytes) {
  ByteReader reader(bytes);
  return finalize_scan(reader);
}

DuplicateFormIdScanResult scan_duplicate_form_ids_file(const std::filesystem::path& path) {
  std::error_code ec;
  const auto file_size = std::filesystem::file_size(path, ec);
  if (ec) {
    return {{}, ec.message(), true};
  }
  std::ifstream stream(path, std::ios::binary);
  if (!stream.is_open()) {
    return {{}, "Failed to open plugin file: " + io::utf8(path), true};
  }
  FileReader reader(stream, static_cast<std::uint64_t>(file_size));
  return finalize_scan(reader);
}

std::string DuplicateFormIdCache::cache_key(const std::filesystem::path& path) {
  std::error_code ec;
  auto abs_path = std::filesystem::absolute(path, ec);
  if (ec) {
    abs_path = path;
  }
  auto normalized = abs_path.lexically_normal();
#if defined(_WIN32)
  auto utf8 = normalized.u8string();
  std::string out(reinterpret_cast<const char*>(utf8.data()), utf8.size());
  for (char& ch : out) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return out;
#else
  return normalized.string();
#endif
}

bool DuplicateFormIdCache::try_stat(const std::filesystem::path& path,
                                    std::uint64_t& out_size,
                                    std::int64_t& out_write_ns) {
  std::error_code ec;
  const auto sz = std::filesystem::file_size(path, ec);
  if (ec) {
    return false;
  }
  const auto ftime = std::filesystem::last_write_time(path, ec);
  if (ec) {
    return false;
  }
  out_size = static_cast<std::uint64_t>(sz);
  out_write_ns = std::chrono::duration_cast<std::chrono::nanoseconds>(ftime.time_since_epoch()).count();
  return true;
}

std::uint64_t DuplicateFormIdCache::current_generation_locked(const std::string& key) const {
  const auto it = generations_.find(key);
  return it == generations_.end() ? 0 : it->second;
}

std::optional<DuplicateFormIdScanResult> DuplicateFormIdCache::try_get_cached(
    const std::filesystem::path& path) {
  const std::string key = cache_key(path);
  std::uint64_t size = 0;
  std::int64_t write_ns = 0;
  if (!try_stat(path, size, write_ns)) {
    return std::nullopt;
  }

  std::lock_guard lock(mutex_);
  const auto it = entries_.find(key);
  if (it == entries_.end()) {
    return std::nullopt;
  }
  const FileStamp expected{size, write_ns, current_generation_locked(key)};
  if (it->second.stamp != expected) {
    return std::nullopt;
  }
  return it->second.result;
}

void DuplicateFormIdCache::invalidate(const std::filesystem::path& path) {
  const std::string key = cache_key(path);
  std::lock_guard lock(mutex_);
  generations_[key] += 1;
  entries_.erase(key);
}

#ifdef FO4_TEST_HOOKS
void DuplicateFormIdCache::set_before_publish_hook_for_test(BeforePublishHook hook) {
  std::lock_guard lock(mutex_);
  before_publish_hook_ = std::move(hook);
}
#endif

DuplicateFormIdScanResult DuplicateFormIdCache::scan(const std::filesystem::path& path) {
  const std::string key = cache_key(path);
  std::uint64_t size_before = 0;
  std::int64_t write_ns_before = 0;
  if (!try_stat(path, size_before, write_ns_before)) {
    return {{}, "Failed to stat plugin file: " + io::utf8(path), true};
  }

  std::uint64_t gen_before = 0;
  BeforePublishHook hook;
  {
    std::lock_guard lock(mutex_);
    gen_before = current_generation_locked(key);
    const FileStamp expected{size_before, write_ns_before, gen_before};
    if (const auto it = entries_.find(key); it != entries_.end() && it->second.stamp == expected) {
      return it->second.result;
    }
    hook = before_publish_hook_;
  }

  DuplicateFormIdScanResult scanned = scan_duplicate_form_ids_file(path);
  if (scanned.is_io_error) {
    return scanned;
  }

  if (hook) {
    hook();
  }

  std::uint64_t size_after = 0;
  std::int64_t write_ns_after = 0;
  const bool stat_ok = try_stat(path, size_after, write_ns_after);

  std::lock_guard lock(mutex_);
  const std::uint64_t gen_after = current_generation_locked(key);
  if (!stat_ok || size_after != size_before || write_ns_after != write_ns_before || gen_after != gen_before) {
    return {{},
            "Plugin changed or was invalidated while duplicate FormIDs were being scanned; retry validation.",
            false};
  }

  entries_[key] = CacheEntry{{size_before, write_ns_before, gen_before}, scanned};
  return scanned;
}

}  // namespace fo4

// --- merged from src/checks/modgroups.cpp ---
namespace fo4 {
namespace {

bool is_space(char c) { return c == ' ' || c == '\t' || c == '\r' || c == '\n'; }

std::string_view trim(std::string_view value) {
  while (!value.empty() && is_space(value.front())) value.remove_prefix(1);
  while (!value.empty() && is_space(value.back())) value.remove_suffix(1);
  return value;
}

char fold(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

bool same_name(std::string_view left, std::string_view right) {
  return left.size() == right.size() &&
         std::equal(left.begin(), left.end(), right.begin(),
                    [](char a, char b) { return fold(a) == fold(b); });
}

std::optional<std::uint32_t> parse_crc(std::string_view token) {
  token = trim(token);
  if (!token.empty() && token.front() == '$') token.remove_prefix(1);
  if (token.empty() || token.size() > 8) return std::nullopt;
  std::uint32_t value = 0;
  for (const char c : token) {
    std::uint32_t digit = 0;
    if (c >= '0' && c <= '9') digit = static_cast<std::uint32_t>(c - '0');
    else if (c >= 'a' && c <= 'f') digit = static_cast<std::uint32_t>(c - 'a' + 10);
    else if (c >= 'A' && c <= 'F') digit = static_cast<std::uint32_t>(c - 'A' + 10);
    else return std::nullopt;
    value = (value << 4) | digit;
  }
  return value;
}

std::optional<ModGroupItem> parse_item(std::string_view line) {
  line = trim(line);
  if (line.empty() || line.front() == ';') return std::nullopt;
  ModGroupItem item;
  std::size_t at = 0;
  for (; at < line.size(); ++at) {
    const char c = line[at];
    if (c == ' ') continue;
    bool known = true;
    switch (c) {
      case '+': item.optional = true; break;
      case '-': item.target = false; item.source = false; break;
      case '!': item.forbidden = true; item.target = false; item.source = false; break;
      case '@': item.source = false; break;
      case '#': item.target = false; break;
      case '}': item.ignore_order = true; break;
      case '{': item.ignore_order_in_block = true; break;
      default: known = false; break;
    }
    if (!known) break;
  }
  line = trim(line.substr(at));
  if (line.empty()) return std::nullopt;

  const auto colon = line.find(':');
  const auto name = trim(line.substr(0, colon));
  if (name.empty()) return std::nullopt;
  item.filename = std::string(name);
  if (colon == std::string_view::npos) return item;

  auto rest = line.substr(colon + 1);
  if (rest.find(':') != std::string_view::npos) return std::nullopt;
  while (!rest.empty()) {
    const auto comma = rest.find(',');
    const auto token = trim(rest.substr(0, comma));
    if (!token.empty()) {
      if (const auto crc = parse_crc(token)) item.crc32s.push_back(*crc);
    }
    if (comma == std::string_view::npos) break;
    rest.remove_prefix(comma + 1);
  }
  if (item.crc32s.empty()) item.crc32s.push_back(0xFFFFFFFFu);
  return item;
}

std::string format_item(const ModGroupItem& item) {
  std::string out;
  if (item.ignore_order) out += '}';
  else if (item.ignore_order_in_block) out += '{';
  if (item.forbidden) out += '!';
  else if (item.optional) out += '+';
  if (!item.forbidden && item.target && !item.source) out += '@';
  if (!item.forbidden && !item.target) out += item.source ? '#' : '-';
  out += item.filename;
  if (!item.crc32s.empty()) {
    out += ':';
    for (std::size_t index = 0; index < item.crc32s.size(); ++index) {
      if (index != 0) out += ',';
      std::array<char, 9> digits{};
      std::snprintf(digits.data(), digits.size(), "%08X", static_cast<unsigned>(item.crc32s[index]));
      out += digits.data();
    }
  }
  return out;
}

const ModGroupModule* find_module(std::span<const ModGroupModule> modules, std::string_view name) {
  for (const auto& module : modules) {
    if (same_name(module.key.filename(), name)) return &module;
  }
  return nullptr;
}

bool lists_crc(const std::vector<std::uint32_t>& crcs, std::optional<std::uint32_t> crc) {
  return crc && std::find(crcs.begin(), crcs.end(), *crc) != crcs.end();
}

struct ItemState {
  const ModGroupModule* module{nullptr};
  bool has_file{false};
  bool valid{false};
};

ItemState evaluate_item(const ModGroupItem& item,
                        std::span<const ModGroupModule> modules,
                        std::vector<ModGroupMessage>* messages) {
  ItemState state;
  const auto* module = find_module(modules, item.filename);
  const char* kind = item.forbidden ? "Forbidden" : item.optional ? "Optional" : "Required";
  if (module != nullptr) {
    if (item.crc32s.empty() || lists_crc(item.crc32s, module->crc32)) {
      state.module = module;
      state.has_file = true;
    } else if (messages != nullptr) {
      const auto level = item.forbidden ? ModGroupMessageLevel::hint
                         : item.optional ? ModGroupMessageLevel::warning
                                         : ModGroupMessageLevel::error;
      messages->push_back({level, std::string(kind) + " module \"" + item.filename +
                                      "\" is present, but will be ignored as it doesn't match any of the specified CRC32s"});
    }
  }
  if (state.has_file && item.forbidden) {
    if (messages != nullptr) {
      messages->push_back({ModGroupMessageLevel::error,
                           "Forbidden module \"" + item.filename + "\" is present"});
    }
    return state;
  }
  state.valid = state.has_file || item.optional || item.forbidden;
  if (!state.valid && module == nullptr && messages != nullptr) {
    messages->push_back({ModGroupMessageLevel::error,
                         "Required module \"" + item.filename + "\" is not loaded"});
  }
  return state;
}

}  // namespace

std::string_view mod_group_level_name(ModGroupMessageLevel level) noexcept {
  switch (level) {
    case ModGroupMessageLevel::hint: return "hint";
    case ModGroupMessageLevel::warning: return "warning";
    case ModGroupMessageLevel::error: return "error";
  }
  return "hint";
}

std::vector<ModGroup> parse_mod_groups(std::string_view text) {
  std::vector<ModGroup> out;
  if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
  std::size_t position = 0;
  while (position <= text.size()) {
    const auto end = text.find('\n', position);
    auto line = text.substr(position, end == std::string_view::npos ? std::string_view::npos : end - position);
    position = end == std::string_view::npos ? text.size() + 1 : end + 1;
    line = trim(line);
    if (line.empty()) continue;
    if (line.front() == '[') {
      const auto close = line.rfind(']');
      if (close != std::string_view::npos && close > 0) {
        ModGroup group;
        group.name = std::string(trim(line.substr(1, close - 1)));
        out.push_back(std::move(group));
        continue;
      }
    }
    if (out.empty()) continue;
    if (auto item = parse_item(line)) out.back().items.push_back(std::move(*item));
  }
  return out;
}

std::string format_mod_group(const ModGroup& group) {
  std::string out = "[" + group.name + "]\n";
  for (const auto& item : group.items) {
    out += format_item(item);
    out += '\n';
  }
  return out;
}

std::string format_mod_groups(std::span<const ModGroup> groups) {
  std::string out;
  for (std::size_t index = 0; index < groups.size(); ++index) {
    if (index != 0) out += '\n';
    out += format_mod_group(groups[index]);
  }
  return out;
}

ModGroupStatus check_mod_group(const ModGroup& group, std::span<const ModGroupModule> modules) {
  ModGroupStatus out;
  bool any_invalid = false;
  std::size_t source_count = 0;
  std::size_t target_count = 0;
  long long last_order = -1;
  std::size_t last_index = 0;
  long long block_order = -1;
  std::size_t block_index = 0;
  for (std::size_t index = 0; index < group.items.size(); ++index) {
    const auto& item = group.items[index];
    const auto state = evaluate_item(item, modules, &out.messages);
    if (!state.valid) {
      any_invalid = true;
      continue;
    }
    if (!state.has_file) continue;
    ++out.present;
    if (item.source) {
      if (target_count > 0) {
        ++source_count;
      } else if (index > 0) {
        out.messages.push_back({ModGroupMessageLevel::hint,
                                "\"" + item.filename + "\" is ignored as a source as it has no valid targets above it"});
      }
    }
    if (item.target) ++target_count;
    if (item.ignore_order) continue;

    const auto order = static_cast<long long>(state.module->load_order);
    if (item.ignore_order_in_block) {
      if (order > block_order) {
        block_order = order;
        block_index = index;
      }
    } else if (block_order >= 0) {
      if (block_order > last_order) {
        last_order = block_order;
        last_index = block_index;
      }
      block_order = -1;
    }
    if (last_order >= 0 && order < last_order) {
      any_invalid = true;
      out.messages.push_back({ModGroupMessageLevel::error,
                              "\"" + item.filename + "\" has a lower load order than \"" +
                                  group.items[last_index].filename + "\""});
    }
    if (!item.ignore_order_in_block) {
      last_order = order;
      last_index = index;
    }
  }
  if (source_count < 1) {
    out.messages.push_back({ModGroupMessageLevel::error, "No active sources"});
  }
  out.valid = !any_invalid && source_count > 0;
  return out;
}

std::vector<ModGroupHide> active_mod_group_hides(std::span<const ModGroup> groups,
                                                 std::span<const ModGroupModule> modules) {
  std::vector<ModGroupHide> out;
  for (const auto& group : groups) {
    if (!group.enabled || !check_mod_group(group, modules).valid) continue;
    std::vector<ItemState> states;
    states.reserve(group.items.size());
    for (const auto& item : group.items) states.push_back(evaluate_item(item, modules, nullptr));
    for (std::size_t index = 0; index < group.items.size(); ++index) {
      if (!group.items[index].source || !states[index].has_file) continue;
      const auto* source = states[index].module;
      for (std::size_t above = 0; above < index; ++above) {
        if (!group.items[above].target || !states[above].has_file) continue;
        const auto* target = states[above].module;
        if (target->load_order >= source->load_order) continue;
        const bool known = std::any_of(out.begin(), out.end(), [&](const ModGroupHide& hide) {
          return hide.source == source->key && hide.target == target->key;
        });
        if (!known) out.push_back(ModGroupHide{source->key, target->key});
      }
    }
  }
  return out;
}

bool update_mod_group_crcs(ModGroup& group,
                           std::span<const ModGroupModule> modules,
                           bool add,
                           bool update) {
  bool changed = false;
  for (auto& item : group.items) {
    if (item.forbidden) continue;
    const auto* module = find_module(modules, item.filename);
    if (module == nullptr || !module->crc32) continue;
    const bool wanted = item.crc32s.empty() ? add : (update && !lists_crc(item.crc32s, module->crc32));
    if (!wanted) continue;
    item.crc32s.push_back(*module->crc32);
    changed = true;
  }
  return changed;
}

std::uint32_t crc32_of(std::span<const std::byte> bytes) noexcept {
  std::uint32_t crc = 0xFFFFFFFFu;
  for (const std::byte byte : bytes) crc = crc32_raw_step(crc, std::to_integer<std::uint8_t>(byte));
  return crc ^ 0xFFFFFFFFu;
}

std::vector<ModGroup> load_mod_groups_beside(std::span<const std::filesystem::path> plugin_paths) {
  std::vector<ModGroup> out;
  std::vector<std::filesystem::path> seen;
  for (auto path : plugin_paths) {
    path.replace_extension(".modgroups");
    if (std::find(seen.begin(), seen.end(), path) != seen.end()) continue;
    seen.push_back(path);
    std::ifstream stream(path, std::ios::binary);
    if (!stream) continue;
    const std::string text{std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    for (auto& group : parse_mod_groups(text)) {
      const bool known = std::any_of(out.begin(), out.end(), [&](const ModGroup& existing) {
        return same_name(existing.name, group.name);
      });
      if (!known) out.push_back(std::move(group));
    }
  }
  return out;
}

std::optional<std::uint32_t> file_crc32(const std::filesystem::path& path) {
  std::ifstream stream(path, std::ios::binary);
  if (!stream) return std::nullopt;
  std::array<char, 1 << 16> buffer{};
  std::uint32_t crc = 0xFFFFFFFFu;
  while (stream) {
    stream.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
    const auto count = static_cast<std::size_t>(stream.gcount());
    for (std::size_t index = 0; index < count; ++index) {
      crc = crc32_raw_step(crc, static_cast<std::uint8_t>(buffer[index]));
    }
  }
  if (stream.bad()) return std::nullopt;
  return crc ^ 0xFFFFFFFFu;
}

}  // namespace fo4
