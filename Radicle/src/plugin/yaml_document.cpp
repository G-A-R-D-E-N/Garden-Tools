#include "yaml_document.hpp"

#include <algorithm>
#include <array>
#include <charconv>
#include <cstddef>
#include <cstdint>
#include <stdexcept>
#include <system_error>
#include <vector>

namespace fo4::yaml {
namespace {

using Json = nlohmann::json;

constexpr std::size_t k_max_depth = 256;
constexpr std::array<std::string_view, 7> k_leading_keys{"format",  "filename", "signature", "sig",
                                                         "form_id", "record",   "group"};

bool is_plain_key(std::string_view key) {
  if (key.empty() || (key.front() >= '0' && key.front() <= '9') || key.front() == '-') return false;
  return std::all_of(key.begin(), key.end(), [](char ch) {
    return (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z') || (ch >= '0' && ch <= '9') || ch == '_' || ch == '-';
  });
}

bool is_block(const Json& value) { return (value.is_object() || value.is_array()) && !value.empty(); }

std::vector<std::string> ordered_keys(const Json& object) {
  std::vector<std::string> keys;
  keys.reserve(object.size());
  for (const auto leading : k_leading_keys) {
    if (object.contains(std::string(leading))) keys.emplace_back(leading);
  }
  for (const auto& item : object.items()) {
    if (std::find(k_leading_keys.begin(), k_leading_keys.end(), item.key()) == k_leading_keys.end()) {
      keys.push_back(item.key());
    }
  }
  return keys;
}

void emit_block(std::string& out, const Json& value, std::size_t indent, bool first_inline);

void emit_mapping(std::string& out, const Json& object, std::size_t indent, bool first_inline) {
  for (const auto& key : ordered_keys(object)) {
    if (!first_inline) out.append(indent, ' ');
    first_inline = false;
    out += is_plain_key(key) ? key : Json(key).dump();
    out += ':';
    const auto& child = object.at(key);
    if (is_block(child)) {
      out += '\n';
      emit_block(out, child, indent + 2, false);
    } else {
      out += ' ';
      out += child.dump();
      out += '\n';
    }
  }
}

void emit_sequence(std::string& out, const Json& array, std::size_t indent, bool first_inline) {
  for (const auto& item : array) {
    if (!first_inline) out.append(indent, ' ');
    first_inline = false;
    if (is_block(item)) {
      out += "- ";
      emit_block(out, item, indent + 2, true);
    } else {
      out += "- ";
      out += item.dump();
      out += '\n';
    }
  }
}

void emit_block(std::string& out, const Json& value, std::size_t indent, bool first_inline) {
  if (value.is_object()) {
    emit_mapping(out, value, indent, first_inline);
  } else {
    emit_sequence(out, value, indent, first_inline);
  }
}

struct Line {
  std::size_t number;
  std::size_t indent;
  std::string_view content;
};

[[noreturn]] void fail(std::size_t line, const std::string& message) {
  throw std::invalid_argument("line " + std::to_string(line) + ": " + message);
}

std::string_view trim_right(std::string_view text) {
  while (!text.empty() && (text.back() == ' ' || text.back() == '\t' || text.back() == '\r')) text.remove_suffix(1);
  return text;
}

std::string_view trim_left(std::string_view text) {
  while (!text.empty() && (text.front() == ' ' || text.front() == '\t')) text.remove_prefix(1);
  return text;
}

bool is_blank_or_comment(std::string_view text) {
  text = trim_left(text);
  return text.empty() || text.front() == '#';
}

void append_utf8(std::string& out, std::uint32_t code, std::size_t line) {
  if (code > 0x10FFFF || (code >= 0xD800 && code <= 0xDFFF)) fail(line, "escape is not a Unicode scalar value");
  if (code < 0x80) {
    out += static_cast<char>(code);
  } else if (code < 0x800) {
    out += static_cast<char>(0xC0 | (code >> 6));
    out += static_cast<char>(0x80 | (code & 0x3F));
  } else if (code < 0x10000) {
    out += static_cast<char>(0xE0 | (code >> 12));
    out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (code & 0x3F));
  } else {
    out += static_cast<char>(0xF0 | (code >> 18));
    out += static_cast<char>(0x80 | ((code >> 12) & 0x3F));
    out += static_cast<char>(0x80 | ((code >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (code & 0x3F));
  }
}

std::uint32_t read_hex(std::string_view text, std::size_t& at, std::size_t digits, std::size_t line) {
  if (at + digits > text.size()) fail(line, "truncated escape");
  std::uint32_t value = 0;
  const auto* begin = text.data() + at;
  const auto result = std::from_chars(begin, begin + digits, value, 16);
  if (result.ec != std::errc{} || result.ptr != begin + digits) fail(line, "bad hex escape");
  at += digits;
  return value;
}

std::string read_double_quoted(std::string_view text, std::size_t& at, std::size_t line) {
  std::string out;
  ++at;
  while (at < text.size()) {
    const char ch = text[at++];
    if (ch == '"') return out;
    if (ch != '\\') {
      out += ch;
      continue;
    }
    if (at >= text.size()) break;
    const char escape = text[at++];
    switch (escape) {
      case '0': out += '\0'; break;
      case 'a': out += '\a'; break;
      case 'b': out += '\b'; break;
      case 't': out += '\t'; break;
      case 'n': out += '\n'; break;
      case 'v': out += '\v'; break;
      case 'f': out += '\f'; break;
      case 'r': out += '\r'; break;
      case 'e': out += '\x1b'; break;
      case '"': out += '"'; break;
      case '/': out += '/'; break;
      case '\\': out += '\\'; break;
      case ' ': out += ' '; break;
      case 'x': append_utf8(out, read_hex(text, at, 2, line), line); break;
      case 'U': append_utf8(out, read_hex(text, at, 8, line), line); break;
      case 'u': {
        std::uint32_t code = read_hex(text, at, 4, line);
        if (code >= 0xD800 && code <= 0xDBFF) {
          if (text.substr(at, 2) != "\\u") fail(line, "unpaired surrogate escape");
          at += 2;
          const std::uint32_t low = read_hex(text, at, 4, line);
          if (low < 0xDC00 || low > 0xDFFF) fail(line, "unpaired surrogate escape");
          code = 0x10000 + ((code - 0xD800) << 10) + (low - 0xDC00);
        }
        append_utf8(out, code, line);
        break;
      }
      default: fail(line, std::string("unknown escape \\") + escape);
    }
  }
  fail(line, "unterminated double-quoted string");
}

std::string read_single_quoted(std::string_view text, std::size_t& at, std::size_t line) {
  std::string out;
  ++at;
  while (at < text.size()) {
    const char ch = text[at++];
    if (ch != '\'') {
      out += ch;
    } else if (at < text.size() && text[at] == '\'') {
      out += '\'';
      ++at;
    } else {
      return out;
    }
  }
  fail(line, "unterminated single-quoted string");
}

bool all_digits(std::string_view text) {
  return !text.empty() && text.find_first_not_of("0123456789") == std::string_view::npos;
}

Json resolve_plain(std::string_view text, std::size_t line) {
  if (text.empty() || text == "~" || text == "null" || text == "Null" || text == "NULL") return nullptr;
  if (std::string_view{"&*!|>%@`"}.find(text.front()) != std::string_view::npos) {
    fail(line, "anchors, aliases, tags, directives and block scalars are not supported");
  }
  if (text == "true" || text == "True" || text == "TRUE") return true;
  if (text == "false" || text == "False" || text == "FALSE") return false;
  const bool negative = text.front() == '-';
  const auto digits = negative ? text.substr(1) : text;
  if (all_digits(digits) && (digits.size() == 1 || digits.front() != '0')) {
    const auto* end = text.data() + text.size();
    if (negative) {
      std::int64_t value = 0;
      const auto result = std::from_chars(text.data(), end, value);
      if (result.ec == std::errc{} && result.ptr == end) return value;
    } else {
      std::uint64_t value = 0;
      const auto result = std::from_chars(text.data(), end, value);
      if (result.ec == std::errc{} && result.ptr == end) return value;
    }
  }
  if (text.find(": ") != std::string_view::npos) fail(line, "quote a value that holds ': '");
  return std::string(text);
}

class FlowReader {
 public:
  FlowReader(std::string_view text, std::size_t line) : text_(text), line_(line) {}

  Json read(std::size_t depth, bool key = false) {
    if (depth > k_max_depth) fail(line_, "document nests too deeply");
    skip_space();
    if (at_ >= text_.size()) fail(line_, "unterminated flow collection");
    const char ch = text_[at_];
    if (ch == '[') return read_sequence(depth);
    if (ch == '{') return read_mapping(depth);
    if (ch == '"') return read_double_quoted(text_, at_, line_);
    if (ch == '\'') return read_single_quoted(text_, at_, line_);
    const auto start = at_;
    const std::string_view stops = key ? ",]}:" : ",]}";
    while (at_ < text_.size() && stops.find(text_[at_]) == std::string_view::npos) ++at_;
    const auto plain = trim_right(text_.substr(start, at_ - start));
    if (plain.find(" #") != std::string_view::npos) fail(line_, "a comment cannot follow an unquoted value");
    return resolve_plain(plain, line_);
  }

  void expect_end() {
    skip_space();
    if (at_ < text_.size() && text_[at_] != '#') fail(line_, "unexpected text after value");
  }

 private:
  void skip_space() {
    while (at_ < text_.size() && (text_[at_] == ' ' || text_[at_] == '\t')) ++at_;
  }

  bool consume(char ch) {
    skip_space();
    if (at_ >= text_.size() || text_[at_] != ch) return false;
    ++at_;
    return true;
  }

  Json read_sequence(std::size_t depth) {
    ++at_;
    Json out = Json::array();
    if (consume(']')) return out;
    do {
      out.push_back(read(depth + 1));
    } while (consume(','));
    if (!consume(']')) fail(line_, "expected ']' (flow collections must fit on one line)");
    return out;
  }

  Json read_mapping(std::size_t depth) {
    ++at_;
    Json out = Json::object();
    if (consume('}')) return out;
    do {
      const Json key = read(depth + 1, true);
      if (!key.is_string()) fail(line_, "mapping key is not a string");
      if (!consume(':')) fail(line_, "expected ':' in flow mapping");
      const auto name = key.get<std::string>();
      if (out.contains(name)) fail(line_, "duplicate key " + name);
      out[name] = read(depth + 1);
    } while (consume(','));
    if (!consume('}')) fail(line_, "expected '}' (flow collections must fit on one line)");
    return out;
  }

  std::string_view text_;
  std::size_t line_;
  std::size_t at_{0};
};

Json parse_inline(std::string_view text, std::size_t line) {
  if (text.front() == '[' || text.front() == '{' || text.front() == '"' || text.front() == '\'') {
    FlowReader reader(text, line);
    Json value = reader.read(0);
    reader.expect_end();
    return value;
  }
  if (text.find(" #") != std::string_view::npos) {
    fail(line, "a comment cannot follow an unquoted value; quote the value or move the comment to its own line");
  }
  return resolve_plain(trim_right(text), line);
}

struct Key {
  std::string name;
  std::string_view rest;
};

bool split_key(const Line& line, Key& out) {
  const auto text = line.content;
  std::size_t at = 0;
  if (text.front() == '"') {
    out.name = read_double_quoted(text, at, line.number);
  } else if (text.front() == '\'') {
    out.name = read_single_quoted(text, at, line.number);
  } else {
    if (std::string_view{"[{#&*!|>%@`"}.find(text.front()) != std::string_view::npos) return false;
    while (at < text.size() && !(text[at] == ':' && (at + 1 == text.size() || text[at + 1] == ' '))) {
      if (text[at] == '#' && at > 0 && text[at - 1] == ' ') return false;
      ++at;
    }
    if (at == text.size()) return false;
    out.name = std::string(trim_right(text.substr(0, at)));
  }
  if (at >= text.size() || text[at] != ':' || (at + 1 < text.size() && text[at + 1] != ' ')) return false;
  out.rest = trim_left(text.substr(at + 1));
  if (!out.rest.empty() && out.rest.front() == '#') out.rest = {};
  return true;
}

bool is_sequence_entry(std::string_view content) { return content == "-" || content.starts_with("- "); }

class BlockReader {
 public:
  explicit BlockReader(std::vector<Line> lines) : lines_(std::move(lines)) {}

  Json read_document() {
    if (lines_.empty()) return nullptr;
    Json value = read_node(0);
    if (at_ < lines_.size()) fail(lines_[at_].number, "unexpected indentation or content");
    return value;
  }

 private:
  Json read_node(std::size_t depth) {
    const Line& line = lines_[at_];
    if (depth > k_max_depth) fail(line.number, "document nests too deeply");
    if (is_sequence_entry(line.content)) return read_sequence(line.indent, depth);
    Key key;
    if (split_key(line, key)) return read_mapping(line.indent, depth);
    ++at_;
    return parse_inline(line.content, line.number);
  }

  Json read_sequence(std::size_t indent, std::size_t depth) {
    Json out = Json::array();
    while (at_ < lines_.size() && lines_[at_].indent == indent && is_sequence_entry(lines_[at_].content)) {
      Line& line = lines_[at_];
      const auto item = trim_left(line.content.substr(1));
      if (item.empty() || item.front() == '#') {
        ++at_;
        out.push_back(at_ < lines_.size() && lines_[at_].indent > indent ? read_node(depth + 1) : Json(nullptr));
        continue;
      }
      line.indent = indent + static_cast<std::size_t>(item.data() - line.content.data());
      line.content = item;
      out.push_back(read_node(depth + 1));
      if (at_ < lines_.size() && lines_[at_].indent > indent) fail(lines_[at_].number, "unexpected indentation");
    }
    return out;
  }

  Json read_mapping(std::size_t indent, std::size_t depth) {
    Json out = Json::object();
    while (at_ < lines_.size() && lines_[at_].indent == indent && !is_sequence_entry(lines_[at_].content)) {
      const Line line = lines_[at_];
      Key key;
      if (!split_key(line, key)) fail(line.number, "expected 'key: value'");
      if (out.contains(key.name)) fail(line.number, "duplicate key " + key.name);
      ++at_;
      if (!key.rest.empty()) {
        out[key.name] = parse_inline(key.rest, line.number);
        continue;
      }
      const bool nested = at_ < lines_.size() &&
                          (lines_[at_].indent > indent ||
                           (lines_[at_].indent == indent && is_sequence_entry(lines_[at_].content)));
      out[key.name] = nested ? read_node(depth + 1) : Json(nullptr);
    }
    return out;
  }

  std::vector<Line> lines_;
  std::size_t at_{0};
};

std::vector<Line> split_lines(std::string_view text) {
  if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
  std::vector<Line> lines;
  std::size_t number = 0;
  while (!text.empty()) {
    const auto end = text.find('\n');
    auto raw = trim_right(text.substr(0, end));
    text = end == std::string_view::npos ? std::string_view{} : text.substr(end + 1);
    ++number;
    if (is_blank_or_comment(raw)) continue;
    std::size_t indent = 0;
    while (indent < raw.size() && raw[indent] == ' ') ++indent;
    if (raw[indent] == '\t') fail(number, "tabs cannot indent YAML");
    const auto content = raw.substr(indent);
    if (indent == 0 && (content == "---" || content == "...")) {
      if (content == "---" && lines.empty()) continue;
      fail(number, "only one YAML document per file is supported");
    }
    lines.push_back(Line{number, indent, content});
  }
  return lines;
}

}

std::string dump_document(const Json& value) {
  std::string out;
  if (is_block(value)) {
    emit_block(out, value, 0, false);
  } else {
    out = value.dump() + "\n";
  }
  return out;
}

Json parse_yaml_document(std::string_view text) { return BlockReader(split_lines(text)).read_document(); }

}
