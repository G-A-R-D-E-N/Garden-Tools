#include "fo4/core/ini.hpp"
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <fstream>
#include <iterator>
#include <limits>
#include <string>
#include <string_view>
#include <utility>
#include <vector>
#include "fo4/core/constants.hpp"
#include "fo4/core/formid.hpp"
#include <iomanip>
#include <sstream>

namespace fo4::core {

namespace {

// Constraint: core may not include io, so this cannot use fo4::io::utf8.
std::string utf8_path(const std::filesystem::path& path) {
  const auto text = path.u8string();
  return std::string(text.begin(), text.end());
}

bool is_ascii_space(char ch) noexcept {
  return ch == ' ' || ch == '\t' || ch == '\r' || ch == '\n' || ch == '\v' || ch == '\f';
}

char to_lower_ascii(char ch) noexcept {
  if (ch >= 'A' && ch <= 'Z') {
    return static_cast<char>(ch - 'A' + 'a');
  }
  return ch;
}

std::string_view trim(std::string_view text) noexcept {
  std::size_t first = 0;
  while (first < text.size() && is_ascii_space(text[first])) {
    ++first;
  }
  std::size_t last = text.size();
  while (last > first && is_ascii_space(text[last - 1])) {
    --last;
  }
  return text.substr(first, last - first);
}

bool equals_ignore_case(std::string_view left, std::string_view right) noexcept {
  if (left.size() != right.size()) {
    return false;
  }
  for (std::size_t i = 0; i < left.size(); ++i) {
    if (to_lower_ascii(left[i]) != to_lower_ascii(right[i])) {
      return false;
    }
  }
  return true;
}

std::string_view strip_utf8_bom(std::string_view text) noexcept {
  if (text.size() >= 3 &&
      static_cast<unsigned char>(text[0]) == 0xEFU &&
      static_cast<unsigned char>(text[1]) == 0xBBU &&
      static_cast<unsigned char>(text[2]) == 0xBFU) {
    return text.substr(3);
  }
  return text;
}

}  // namespace

std::string IniDocument::normalize_key(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (const char ch : text) {
    out.push_back(to_lower_ascii(ch));
  }
  return out;
}

const IniDocument::Section* IniDocument::find_section(std::string_view section) const {
  const auto normalized = normalize_key(trim(section));
  const auto it = section_index_.find(normalized);
  if (it == section_index_.end()) {
    return nullptr;
  }
  return &sections_[it->second];
}

IniDocument::Section& IniDocument::ensure_section(std::string_view section) {
  const auto trimmed = trim(section);
  const auto normalized = normalize_key(trimmed);
  const auto it = section_index_.find(normalized);
  if (it != section_index_.end()) {
    return sections_[it->second];
  }
  const auto index = sections_.size();
  sections_.push_back(Section{std::string(trimmed), {}, {}});
  section_index_.emplace(normalized, index);
  return sections_.back();
}

void IniDocument::set(std::string_view section, std::string_view key, std::string_view value) {
  const auto trimmed_key = trim(key);
  if (trimmed_key.empty()) {
    return;
  }
  Section& sec = ensure_section(section);
  const auto normalized_key = normalize_key(trimmed_key);
  const auto it = sec.key_index.find(normalized_key);
  if (it != sec.key_index.end()) {
    sec.entries[it->second].value.assign(value);
    return;
  }
  const auto index = sec.entries.size();
  sec.entries.push_back(Entry{std::string(trimmed_key), std::string(value)});
  sec.key_index.emplace(normalized_key, index);
}

void IniDocument::parse_and_merge(std::string_view text) {
  text = strip_utf8_bom(text);
  std::string current_section;

  std::size_t pos = 0;
  while (pos < text.size()) {
    const auto newline = text.find_first_of("\r\n", pos);
    const auto line_end = (newline == std::string_view::npos) ? text.size() : newline;
    const auto raw_line = text.substr(pos, line_end - pos);

    pos = line_end;
    if (pos < text.size()) {
      if (text[pos] == '\r' && pos + 1 < text.size() && text[pos + 1] == '\n') {
        pos += 2;
      } else {
        ++pos;
      }
    }

    const auto line = trim(raw_line);
    if (line.empty() || line[0] == ';' || line[0] == '#') {
      continue;
    }

    if (line[0] == '[') {
      const auto close = line.find(']');
      if (close != std::string_view::npos) {
        current_section = std::string(trim(line.substr(1, close - 1)));
      }
      continue;
    }

    const auto eq = line.find('=');
    if (eq == std::string_view::npos) {
      continue;
    }

    const auto key = trim(line.substr(0, eq));
    const auto value = trim(line.substr(eq + 1));
    if (!key.empty()) {
      set(current_section, key, value);
    }
  }
}

IniDocument IniDocument::parse(std::string_view text) {
  IniDocument doc;
  doc.parse_and_merge(text);
  return doc;
}

void IniDocument::merge(const IniDocument& overrides) {
  for (const auto& sec : overrides.sections_) {
    for (const auto& entry : sec.entries) {
      set(sec.name, entry.key, entry.value);
    }
  }
}

bool IniDocument::load_file(const std::filesystem::path& path, std::string& error) {
  std::ifstream input(path, std::ios::binary);
  if (!input.is_open()) {
    error = "failed to open INI file: " + utf8_path(path);
    return false;
  }
  std::string content((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
  if (input.bad()) {
    error = "failed to read INI file: " + utf8_path(path);
    return false;
  }
  parse_and_merge(content);
  error.clear();
  return true;
}

bool IniDocument::load_cascade(const std::vector<std::filesystem::path>& paths, std::string& error) {
  for (const auto& path : paths) {
    std::error_code ec;
    const bool exists = std::filesystem::exists(path, ec);
    if (ec) {
      error = "failed to stat INI file " + utf8_path(path) + ": " + ec.message();
      return false;
    }
    if (!exists) {
      continue;
    }
    if (!load_file(path, error)) {
      return false;
    }
  }
  error.clear();
  return true;
}

bool IniDocument::load_fo4_cascade(const std::filesystem::path& config_dir, std::string& error) {
  const std::vector<std::filesystem::path> cascade = {
      config_dir / "Fallout4.ini",
      config_dir / "Fallout4Prefs.ini",
      config_dir / "Fallout4Custom.ini",
  };
  return load_cascade(cascade, error);
}

bool IniDocument::has_section(std::string_view section) const {
  return find_section(section) != nullptr;
}

bool IniDocument::has(std::string_view section, std::string_view key) const {
  return get_string(section, key).has_value();
}

std::optional<std::string_view> IniDocument::get_string(std::string_view section, std::string_view key) const {
  const Section* sec = find_section(section);
  if (sec == nullptr) {
    return std::nullopt;
  }
  const auto normalized = normalize_key(trim(key));
  const auto it = sec->key_index.find(normalized);
  if (it == sec->key_index.end()) {
    return std::nullopt;
  }
  return std::string_view(sec->entries[it->second].value);
}

std::string IniDocument::get_string_or(std::string_view section,
                                       std::string_view key,
                                       std::string_view fallback) const {
  const auto found = get_string(section, key);
  return found.has_value() ? std::string(*found) : std::string(fallback);
}

std::optional<std::int64_t> IniDocument::get_int(std::string_view section, std::string_view key) const {
  const auto found = get_string(section, key);
  if (!found.has_value()) {
    return std::nullopt;
  }
  auto text = trim(*found);
  if (text.empty()) {
    return std::nullopt;
  }
  if (text.front() == '+') {
    text.remove_prefix(1);
    if (text.empty() || text.front() == '-') {
      return std::nullopt;
    }
  }
  std::int64_t value = 0;
  const char* begin = text.data();
  const char* end = begin + text.size();
  const auto result = std::from_chars(begin, end, value, 10);
  if (result.ec != std::errc{} || result.ptr != end) {
    return std::nullopt;
  }
  return value;
}

std::optional<double> IniDocument::get_float(std::string_view section, std::string_view key) const {
  const auto found = get_string(section, key);
  if (!found.has_value()) {
    return std::nullopt;
  }
  const auto text = trim(*found);
  if (text.empty()) {
    return std::nullopt;
  }
  std::string copy(text);
  char* end_ptr = nullptr;
  const double value = std::strtod(copy.c_str(), &end_ptr);
  if (end_ptr != copy.c_str() + copy.size() || !std::isfinite(value)) {
    return std::nullopt;
  }
  return value;
}

std::optional<bool> IniDocument::get_bool(std::string_view section, std::string_view key) const {
  const auto found = get_string(section, key);
  if (!found.has_value()) {
    return std::nullopt;
  }
  const auto text = trim(*found);
  if (text == "1" || equals_ignore_case(text, "true") ||
      equals_ignore_case(text, "yes") || equals_ignore_case(text, "on")) {
    return true;
  }
  if (text == "0" || equals_ignore_case(text, "false") ||
      equals_ignore_case(text, "no") || equals_ignore_case(text, "off")) {
    return false;
  }
  return std::nullopt;
}

std::size_t IniDocument::entry_count() const noexcept {
  std::size_t total = 0;
  for (const auto& sec : sections_) {
    total += sec.entries.size();
  }
  return total;
}

void IniDocument::clear() noexcept {
  sections_.clear();
  section_index_.clear();
}

std::vector<std::string> IniDocument::sections() const {
  std::vector<std::string> out;
  out.reserve(sections_.size());
  for (const auto& sec : sections_) {
    out.push_back(sec.name);
  }
  return out;
}

std::vector<std::pair<std::string, std::string>> IniDocument::entries(std::string_view section) const {
  std::vector<std::pair<std::string, std::string>> out;
  const Section* sec = find_section(section);
  if (sec == nullptr) {
    return out;
  }
  out.reserve(sec->entries.size());
  for (const auto& entry : sec->entries) {
    out.emplace_back(entry.key, entry.value);
  }
  return out;
}

}  // namespace fo4::core


// --- merged from formid.cpp ---
namespace fo4 {
namespace {

std::uint32_t parse_hex(std::string_view text) {
  std::uint32_t value = 0;
  const auto* begin = text.data();
  const auto* end = text.data() + text.size();
  const auto [ptr, ec] = std::from_chars(begin, end, value, 16);
  if (ec != std::errc{} || ptr != end) {
    throw FormIdError("invalid hex FormID: " + std::string{text});
  }
  return value;
}

constexpr std::uint32_t k_last_hardcoded_id = 0x7FFu;

PluginKey game_master_key() {
  static const PluginKey key = PluginKey::from_filename(k_game_master);
  return key;
}

// Invariant: a raw link of 1..0x7FF is a game master form only when no Fallout4.esm master or current plugin can own it; record header ids never use this rule.
bool is_hardcoded_link(RawFormId raw, const PluginFormIdContext& context) {
  if (raw.value() == 0 || raw.value() > k_last_hardcoded_id) return false;
  const auto game = game_master_key();
  if (context.current_plugin == game) return false;
  for (const auto& master : context.masters) {
    if (master.key == game) return false;
  }
  return true;
}

}  // namespace

std::string FormKey::to_string() const {
  if (owner_.empty() && local_.value() == 0) {
    return {};
  }
  std::ostringstream out;
  out << std::uppercase << std::hex << std::setw(6) << std::setfill('0')
      << (local_.value() & k_full_local_mask) << ':' << owner_.filename();
  return out.str();
}

FormKey FormKey::parse(std::string_view text) {
  const auto colon = text.find(':');
  if (colon == std::string_view::npos || colon == 0 || colon + 1 >= text.size()) {
    throw FormIdError("FormKey must look like 00009A:Plugin.esp");
  }
  auto hex = text.substr(0, colon);
  if (hex.size() >= 2 && hex[0] == '0' && (hex[1] == 'x' || hex[1] == 'X')) {
    hex.remove_prefix(2);
  }
  const auto local = LocalFormId{parse_hex(hex)};
  const auto owner = PluginKey::from_filename(text.substr(colon + 1));
  return FormKey{owner, local};
}

bool operator<(const FormKey& a, const FormKey& b) noexcept {
  if (a.owner() < b.owner()) return true;
  if (b.owner() < a.owner()) return false;
  return a.local() < b.local();
}

FormKey resolve_plugin_form_id(RawFormId raw, const PluginFormIdContext& context) {
  if (raw.is_null()) {
    return FormKey{};
  }
  if (raw.is_created()) {
    throw FormIdError("created/save FormIDs (index 0xFF) are not plugin identities");
  }

  // Invariant: on-disk FormIDs index MAST directly with full 24-bit local ID; runtime 0xFE lives in resolve_runtime_form_id().
  const auto index = raw.index_byte();
  const auto local = LocalFormId{raw.local_24()};
  if (index < context.masters.size()) {
    return FormKey{context.masters[index].key, local};
  }
  if (index == context.masters.size()) {
    return FormKey{context.current_plugin, local};
  }
  throw FormIdError("master index " + std::to_string(index) +
                    " is outside this plugin's master table");
}

FormKey resolve_plugin_link(RawFormId raw, const PluginFormIdContext& context) {
  if (raw.is_none()) return FormKey{};
  if (is_hardcoded_link(raw, context)) return FormKey{game_master_key(), LocalFormId{raw.value()}};
  if (raw.index_byte() > context.masters.size()) return FormKey{context.current_plugin, LocalFormId{raw.local_24()}};
  return resolve_plugin_form_id(raw, context);
}

FormKey resolve_record_link(RawFormId raw, const PluginFormIdContext& context) {
  return raw.index_byte() > context.masters.size() ? resolve_plugin_form_id(raw, context) : resolve_plugin_link(raw, context);
}

RawFormId encode_plugin_form_id(const FormKey& key, const PluginFormIdContext& dest) {
  if (key.owner() == game_master_key()) {
    const RawFormId raw{key.local().value()};
    if (is_hardcoded_link(raw, dest)) return raw;
  }

  return encode_plugin_record_id(key, dest);
}

RawFormId encode_plugin_link(const FormKey& key, const PluginFormIdContext& dest) {
  const auto raw = encode_plugin_form_id(key, dest);
  if (raw.value() != 0 && raw.value() <= k_last_hardcoded_id && resolve_record_link(raw, dest) != key) {
    throw FormIdError(key.to_string() + " would read back as another form");
  }
  return raw;
}

RawFormId encode_plugin_record_id(const FormKey& key, const PluginFormIdContext& dest) {
  if (key.owner().empty() && key.local().value() == 0) {
    return RawFormId{0};
  }

  const auto mask_for = [](PluginKind kind) {
    return kind == PluginKind::light ? k_light_local_mask : k_full_local_mask;
  };
  const auto local_within = [&](PluginKind kind) {
    if (key.local().value() > mask_for(kind)) {
      throw FormIdError("local form ID is wider than the destination mask");
    }
    return key.local().value();
  };

  if (key.owner() == dest.current_plugin) {
    const auto index = static_cast<std::uint32_t>(dest.masters.size());
    if (index > 0xFEu) {
      throw FormIdError("too many masters to encode a local FormID");
    }
    return RawFormId{(index << 24) | local_within(dest.current_kind)};
  }

  for (std::size_t i = 0; i < dest.masters.size(); ++i) {
    if (dest.masters[i].key == key.owner()) {
      const auto local = local_within(dest.masters[i].kind);
      return RawFormId{(static_cast<std::uint32_t>(i) << 24) | local};
    }
  }

  throw FormIdError("owner " + std::string{key.owner().filename()} +
                    " is not in the destination master table");
}

FormKey resolve_runtime_form_id(RawFormId raw, const RuntimeFormIdContext& context) {
  if (raw.is_null()) {
    return FormKey{};
  }
  if (raw.is_created()) {
    throw FormIdError("created/save FormIDs (index 0xFF) are not plugin identities");
  }

  if (raw.is_runtime_light()) {
    const auto slot = raw.light_slot();
    if (slot >= context.light_plugins.size()) {
      throw FormIdError("light slot " + std::to_string(slot) +
                        " is outside the runtime light table");
    }
    return FormKey{context.light_plugins[slot].key, LocalFormId{raw.light_local()}};
  }

  const auto index = raw.index_byte();
  if (index >= context.full_plugins.size()) {
    throw FormIdError("compile index " + std::to_string(index) +
                      " is outside the runtime full-plugin table");
  }
  return FormKey{context.full_plugins[index].key, LocalFormId{raw.local_24()}};
}

PluginKind classify_plugin_kind(RecordFlags tes4_flags, const PluginKey& key) noexcept {
  return tes4_flags.is_small_file() || key.looks_light() ? PluginKind::light : PluginKind::full;
}

bool is_master_plugin(RecordFlags tes4_flags, const PluginKey& key) noexcept {
  return tes4_flags.is_master() || key.looks_master();
}

}  // namespace fo4

