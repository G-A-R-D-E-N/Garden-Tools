#include "patcher_internal.hpp"

#include <array>
#include <cctype>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace fo4::patchers {
namespace {

std::string field_value(const FieldList& fields, std::string_view key) {
  for (const auto& [name, value] : fields) {
    if (detail::iequals(name, key)) return std::string(detail::trim(value));
  }
  return {};
}

bool has_line_break(std::string_view value) { return value.find_first_of("\r\n") != std::string_view::npos; }

FormatResult fail(std::string message) {
  FormatResult result;
  result.error = std::move(message);
  return result;
}

FormatResult format_robco(const FieldList& fields) {
  std::string line;
  for (const auto& [key, raw] : fields) {
    const auto name = std::string(detail::trim(key));
    const auto value = std::string(detail::trim(raw));
    if (name.empty()) return fail("a RobCo segment needs a key");
    if (name.find_first_of(":=\r\n") != std::string::npos || value.find_first_of(":\r\n") != std::string::npos) {
      return fail("RobCo keys and values cannot contain ':' or line breaks (key '" + name + "')");
    }
    if (!line.empty()) line += ':';
    line += name + '=' + value;
  }
  if (line.empty()) return fail("a RobCo line needs at least one key=value segment");
  FormatResult result;
  result.line = std::move(line);
  return result;
}

FormatResult format_spid(const FieldList& fields) {
  const auto type = field_value(fields, "type");
  if (type.empty() || type.find_first_of("=|\r\n") != std::string::npos) return fail("a SPID line needs a plain type name");
  std::array<std::string, 7> columns{field_value(fields, "form"),   field_value(fields, "strings"),
                                     field_value(fields, "forms"),  field_value(fields, "level"),
                                     field_value(fields, "traits"), field_value(fields, "count"),
                                     field_value(fields, "chance")};
  if (columns[0].empty()) return fail("a SPID line needs a form");
  for (auto& column : columns) {
    if (column.find_first_of("|\r\n") != std::string::npos) return fail("SPID fields cannot contain '|' or line breaks");
    if (column.empty()) column = "NONE";
  }
  auto last = columns.size();
  while (last > 1 && detail::iequals(columns[last - 1], "NONE")) --last;
  std::string line = type + " = ";
  for (std::size_t i = 0; i < last; ++i) {
    if (i != 0) line += '|';
    line += columns[i];
  }
  FormatResult result;
  result.line = std::move(line);
  return result;
}

std::string bos_section_name(const FieldList& fields) {
  const auto section = field_value(fields, "section");
  for (const std::string_view name : {"Forms", "References", "Transforms", "Properties"}) {
    if (detail::iequals(section, name)) return std::string(name);
  }
  return {};
}

FormatResult format_bos(const FieldList& fields) {
  const auto section = bos_section_name(fields);
  if (section.empty()) return fail("section must be Forms, References, Transforms or Properties");
  const auto original = field_value(fields, "original");
  const auto swaps = field_value(fields, "swaps");
  const auto transforms = field_value(fields, "transforms");
  const auto chance = field_value(fields, "chance");
  if (original.empty()) return fail("an entry needs an original object");
  const bool transform_section = section == "Transforms" || section == "Properties";
  if (!transform_section && swaps.empty()) return fail("a swap entry needs a swap object");
  if (transform_section && transforms.empty()) return fail("a [" + section + "] entry needs transform overrides");
  for (const auto* value : {&original, &swaps, &transforms, &chance}) {
    if (value->find_first_of("|\r\n") != std::string::npos) return fail("BOS fields cannot contain '|' or line breaks");
  }
  std::vector<std::string> columns{original};
  if (!transform_section) columns.push_back(swaps);
  columns.push_back(transforms.empty() ? "NONE" : transforms);
  if (!chance.empty()) columns.push_back(chance);
  else if (columns.back() == "NONE") columns.pop_back();
  std::string line;
  for (const auto& column : columns) {
    if (!line.empty()) line += '|';
    line += column;
  }
  FormatResult result;
  result.line = std::move(line);
  return result;
}

std::string header_key(std::string_view text) {
  std::string key;
  for (const char ch : detail::trim(text)) {
    if (ch == '[' || ch == ']' || std::isspace(static_cast<unsigned char>(ch)) != 0) continue;
    key += static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return key;
}

}  // namespace

FormatResult format_entry(Format format, const FieldList& fields) {
  switch (format) {
    case Format::robco: return format_robco(fields);
    case Format::spid: return format_spid(fields);
    case Format::bos: return format_bos(fields);
  }
  return fail("unknown format");
}

FormatResult add_entry(Document& document, const FieldList& fields) {
  auto result = format_entry(document.format(), fields);
  if (!result.ok()) return result;
  if (document.format() != Format::bos) {
    document.append_line(result.line);
    return result;
  }
  auto header = bos_section_name(fields);
  const auto filters = field_value(fields, "filters");
  if (has_line_break(filters) || filters.find(']') != std::string::npos) return fail("section filters cannot contain ']' or line breaks");
  if (!filters.empty()) header += '|' + filters;
  const auto wanted = header_key(header);

  const auto& lines = document.lines();
  std::optional<std::size_t> found;
  for (std::size_t i = 0; i < lines.size(); ++i) {
    if (lines[i].kind == LineKind::section && header_key(lines[i].text) == wanted) found = i;
  }
  if (!found) {
    if (!lines.empty() && !detail::trim(lines.back().text).empty()) document.append_line("");
    document.append_line('[' + header + ']');
    document.append_line(result.line);
    return result;
  }
  std::size_t insert_at = *found + 1;
  for (std::size_t i = *found + 1; i < lines.size() && lines[i].kind != LineKind::section; ++i) {
    if (lines[i].kind == LineKind::entry) insert_at = i + 1;
  }
  document.insert_line(insert_at, result.line);
  return result;
}

}  // namespace fo4::patchers
