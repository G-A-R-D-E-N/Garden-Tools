#include "fo4/plugin/reference_remap_list.hpp"

#include <array>
#include <cstdint>
#include <cstdio>
#include <optional>

namespace fo4 {
namespace {

constexpr std::size_t k_xedit_columns = 7;
constexpr std::int64_t k_max_local_id = 0xFFFFFF;

std::string_view trim(std::string_view value) {
  while (!value.empty() && (value.front() == ' ' || value.front() == '\t' || value.front() == '\r')) {
    value.remove_prefix(1);
  }
  while (!value.empty() && (value.back() == ' ' || value.back() == '\t' || value.back() == '\r')) {
    value.remove_suffix(1);
  }
  return value;
}

char fold(char c) { return c >= 'A' && c <= 'Z' ? static_cast<char>(c + 32) : c; }

bool same_text(std::string_view left, std::string_view right) {
  if (left.size() != right.size()) return false;
  for (std::size_t index = 0; index < left.size(); ++index) {
    if (fold(left[index]) != fold(right[index])) return false;
  }
  return true;
}

std::vector<std::string> split_fields(std::string_view line) {
  std::vector<std::string> out;
  std::string field;
  bool quoted = false;
  for (std::size_t index = 0; index < line.size(); ++index) {
    const char c = line[index];
    if (quoted) {
      if (c == '"' && index + 1 < line.size() && line[index + 1] == '"') {
        field += '"';
        ++index;
      } else if (c == '"') {
        quoted = false;
      } else {
        field += c;
      }
    } else if (c == '"') {
      quoted = true;
    } else if (c == ',') {
      out.emplace_back(trim(field));
      field.clear();
    } else {
      field += c;
    }
  }
  out.emplace_back(trim(field));
  return out;
}

std::optional<std::int64_t> parse_local_id(std::string_view text) {
  text = trim(text);
  int base = 10;
  if (!text.empty() && text.front() == '$') {
    base = 16;
    text.remove_prefix(1);
  } else if (text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
    base = 16;
    text.remove_prefix(2);
  }
  if (text.empty() || text.size() > 10) return std::nullopt;
  std::int64_t value = 0;
  for (const char c : text) {
    int digit = 0;
    if (c >= '0' && c <= '9') digit = c - '0';
    else if (base == 16 && c >= 'a' && c <= 'f') digit = c - 'a' + 10;
    else if (base == 16 && c >= 'A' && c <= 'F') digit = c - 'A' + 10;
    else return std::nullopt;
    value = value * base + digit;
  }
  return value;
}

std::string form_key_text(std::int64_t local_id, std::string_view master) {
  std::array<char, 16> digits{};
  std::snprintf(digits.data(), digits.size(), "%06X", static_cast<unsigned>(local_id));
  return std::string(digits.data()) + ":" + std::string(master);
}

std::string skip(std::size_t line, const std::string& reason) {
  return "Skipping line " + std::to_string(line) + ": " + reason;
}

void parse_xedit_row(std::size_t line, const std::vector<std::string>& fields, ReferenceRemapList& out) {
  if (fields.size() != k_xedit_columns) {
    out.messages.push_back(skip(line, "7 values expected but " + std::to_string(fields.size()) + " found."));
    return;
  }
  if (fields[1].empty()) {
    out.messages.push_back(skip(line, "Old Master is empty."));
    return;
  }
  if (fields[5].empty()) {
    out.messages.push_back(skip(line, "New Master is empty."));
    return;
  }
  const auto old_id = parse_local_id(fields[2]);
  if (!old_id || *old_id < 0 || *old_id > k_max_local_id) {
    out.messages.push_back(skip(line, "Old FormID \"" + fields[2] + "\" is not in the valid range."));
    return;
  }
  const auto new_id = parse_local_id(fields[6]);
  if (!new_id || *new_id < 0 || *new_id > k_max_local_id) {
    out.messages.push_back(skip(line, "New FormID \"" + fields[6] + "\" is not in the valid range."));
    return;
  }
  ReferenceRemapEntry entry;
  entry.line = line;
  entry.from = form_key_text(*old_id, fields[1]);
  entry.to = form_key_text(*new_id, fields[5]);
  if (same_text(entry.from, entry.to)) {
    out.messages.push_back(skip(line, "Old and new Record are identical."));
    return;
  }
  entry.signature = fields[0];
  entry.old_editor_id = fields[3];
  entry.new_editor_id = fields[4];
  out.entries.push_back(std::move(entry));
}

void parse_pair_row(std::size_t line, const std::vector<std::string>& fields, ReferenceRemapList& out) {
  if (fields.size() != 2 || fields[0].empty() || fields[1].empty()) {
    out.messages.push_back(skip(line, "2 values expected (from,to)."));
    return;
  }
  if (same_text(fields[0], fields[1])) {
    out.messages.push_back(skip(line, "Old and new Record are identical."));
    return;
  }
  out.entries.push_back({line, fields[0], fields[1], {}, {}, {}});
}

}  // namespace

ReferenceRemapList parse_reference_remap_list(std::string_view text) {
  ReferenceRemapList out;
  if (text.starts_with("\xEF\xBB\xBF")) text.remove_prefix(3);
  std::optional<bool> xedit;
  std::size_t line_number = 0;
  std::size_t position = 0;
  while (position <= text.size()) {
    const auto end = text.find('\n', position);
    const auto line = trim(text.substr(position, end == std::string_view::npos ? std::string_view::npos : end - position));
    position = end == std::string_view::npos ? text.size() + 1 : end + 1;
    ++line_number;
    if (line.empty() || line.front() == '#' || line.front() == ';') continue;
    const auto fields = split_fields(line);
    if (!xedit) {
      xedit = fields.size() == k_xedit_columns;
      if (*xedit) continue;
      if (fields.size() == 2 && same_text(fields[0], "from")) continue;
    }
    if (*xedit) parse_xedit_row(line_number, fields, out);
    else parse_pair_row(line_number, fields, out);
  }
  return out;
}

}  // namespace fo4
