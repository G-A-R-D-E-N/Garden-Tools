#include "fo4/loadorder/load_order_files.hpp"

#include "fo4/io/atomic_write.hpp"
#include "fo4/io/binary_file.hpp"
#include "fo4/io/path_text.hpp"
#include "fo4/core/plugin_key.hpp"
#include "fo4/text/encoding.hpp"

#include <algorithm>
#include <cstddef>
#include <map>
#include <set>
#include <span>
#include <stdexcept>
#include <string>
#include <vector>

namespace fo4::loadorder {
namespace {

// RE-020: fgets with a 512-byte buffer returns at most 511 bytes per call
constexpr std::size_t k_chunk_limit = 511;

struct Chunk {
  std::string_view text;
  std::size_t line = 0;
};

bool has_control_character(std::string_view name) {
  return std::any_of(name.begin(), name.end(), [](char ch) { return static_cast<unsigned char>(ch) < 0x20; });
}

std::string text_mode(std::string_view text) {
  text = text.substr(0, text.find('\x1A'));
  std::string out;
  out.reserve(text.size());
  for (std::size_t at = 0; at < text.size(); ++at) {
    if (text[at] == '\r' && at + 1 < text.size() && text[at + 1] == '\n') continue;
    out.push_back(text[at]);
  }
  return out;
}

std::vector<Chunk> split_chunks(std::string_view text) {
  std::vector<Chunk> chunks;
  std::size_t line = 1;
  while (!text.empty()) {
    const auto window = text.substr(0, k_chunk_limit);
    const auto lf = window.find('\n');
    const auto length = lf == std::string_view::npos ? window.size() : lf + 1;
    chunks.push_back({text.substr(0, length), line});
    if (lf != std::string_view::npos) ++line;
    text.remove_prefix(length);
  }
  return chunks;
}

struct ListLine {
  std::string_view body;
  std::string_view ending;
};

std::vector<ListLine> list_lines(std::string_view text) {
  std::vector<ListLine> lines;
  while (!text.empty()) {
    const auto lf = text.find('\n');
    const auto length = lf == std::string_view::npos ? text.size() : lf + 1;
    auto body = text.substr(0, length);
    if (body.ends_with('\n')) body.remove_suffix(1);
    if (body.ends_with('\r')) body.remove_suffix(1);
    lines.push_back({body, text.substr(body.size(), length - body.size())});
    text.remove_prefix(length);
  }
  return lines;
}

bool line_names(std::string_view body, const PluginKey& key) {
  if (body.empty() || body.front() == '#') return false;
  if (body.front() == '*') body.remove_prefix(1);
  return !body.empty() && !has_control_character(body) &&
         PluginKey::from_filename(text::windows1252_to_utf8(body)) == key;
}

bool line_names_any(std::string_view body, std::span<const std::string> names) {
  return std::any_of(names.begin(), names.end(),
                     [&](const std::string& name) { return line_names(body, PluginKey::from_filename(name)); });
}

}  // namespace

PluginListChange enable_plugins(std::string& list_text, std::span<const std::string> names) {
  if (list_text.find('\x1A') != std::string::npos) {
    throw std::runtime_error("plugin list holds an end-of-file mark, so an added entry would be ignored");
  }
  PluginListChange change;
  for (const auto& name : names) {
    const auto stored = text::utf8_to_windows1252(name);
    if (!stored || stored->empty() || has_control_character(*stored) || stored->front() == '*' ||
        stored->front() == '#') {
      throw std::invalid_argument("plugin list name cannot be written: " + name);
    }
    const auto key = PluginKey::from_filename(name);
    const auto lines = list_lines(list_text);
    bool listed = false;
    bool active = false;
    for (const auto& line : lines) {
      if (!line_names(line.body, key)) continue;
      listed = true;
      active = active || line.body.front() == '*';
    }
    if (active) continue;
    if (!listed) {
      if (!list_text.empty() && list_text.back() != '\n') list_text += "\r\n";
      list_text += "*" + *stored + "\r\n";
      change.added.push_back(name);
      continue;
    }
    std::string out;
    bool done = false;
    for (const auto& line : lines) {
      if (!done && line_names(line.body, key)) {
        out.push_back('*');
        done = true;
      }
      out += line.body;
      out += line.ending;
    }
    list_text = std::move(out);
    change.activated.push_back(name);
  }
  return change;
}

void revert_plugins(std::string& list_text, const PluginListChange& change) {
  std::string out;
  for (const auto& line : list_lines(list_text)) {
    auto body = line.body;
    if (line_names_any(body, change.added)) continue;
    if (body.starts_with('*') && line_names_any(body, change.activated)) body.remove_prefix(1);
    out += body;
    out += line.ending;
  }
  list_text = std::move(out);
}

PluginList parse_plugin_list(std::string_view text) {
  PluginList list;
  std::map<PluginKey, std::size_t> seen;
  const auto translated = text_mode(text);
  for (const auto& chunk : split_chunks(translated)) {
    if (chunk.text.size() <= 1 || chunk.text.front() == '#') continue;
    const bool active = chunk.text.front() == '*';
    auto name = active ? chunk.text.substr(1) : chunk.text;
    if (name.ends_with('\n')) name.remove_suffix(1);
    if (has_control_character(name)) {
      list.invalid_lines.push_back(chunk.line);
      continue;
    }
    PluginListEntry entry{text::windows1252_to_utf8(name), active, chunk.line};
    const auto key = PluginKey::from_filename(entry.name);
    const auto found = seen.find(key);
    if (found != seen.end()) {
      if (active) list.entries[found->second].active = true;
      list.duplicates.push_back(std::move(entry));
      continue;
    }
    seen.emplace(key, list.entries.size());
    list.entries.push_back(std::move(entry));
  }
  return list;
}

PluginList read_plugin_list(const std::filesystem::path& path) {
  return parse_plugin_list(io::read_text_file(path));
}

void write_plugin_list(const std::filesystem::path& path, const PluginList& list) {
  constexpr std::size_t k_max_name_bytes = k_chunk_limit - 2;
  std::string out;
  std::set<PluginKey> seen;
  for (const auto& entry : list.entries) {
    const auto stored = text::utf8_to_windows1252(entry.name);
    if (!stored || stored->empty() || stored->size() > k_max_name_bytes || has_control_character(*stored) ||
        stored->front() == '*' || (!entry.active && stored->front() == '#')) {
      throw std::invalid_argument("plugin list name cannot be written: " + entry.name);
    }
    if (!seen.insert(PluginKey::from_filename(entry.name)).second) {
      throw std::invalid_argument("plugin list repeats " + entry.name);
    }
    if (entry.active) out.push_back('*');
    out += *stored;
    out += "\r\n";
  }
  io::write_file_atomic(path, std::as_bytes(std::span(out)));
}

std::vector<std::string> parse_ccc(std::string_view text) {
  std::vector<std::string> names;
  while (!text.empty()) {
    const auto end = text.find_first_of("\r\n");
    const auto token = text.substr(0, end);
    if (!token.empty() && !has_control_character(token)) names.push_back(text::windows1252_to_utf8(token));
    if (end == std::string_view::npos) break;
    text.remove_prefix(end + 1);
  }
  return names;
}

std::vector<std::string> read_ccc(const std::filesystem::path& path) {
  return parse_ccc(io::read_text_file(path));
}

}  // namespace fo4::loadorder
