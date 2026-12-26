#include "patcher_internal.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <cstdlib>
#include <limits>
#include <sstream>

namespace fo4::patchers {
namespace detail {

namespace {

char lower(char ch) noexcept { return static_cast<char>(std::tolower(static_cast<unsigned char>(ch))); }

bool is_blank(char ch) noexcept { return std::isspace(static_cast<unsigned char>(ch)) != 0; }

bool is_hex(char ch) noexcept { return std::isxdigit(static_cast<unsigned char>(ch)) != 0; }

bool is_identifier_char(char ch) noexcept {
  return std::isalnum(static_cast<unsigned char>(ch)) != 0 || ch == '_';
}

bool accumulate_hex(std::string_view digits, std::uint64_t& value, bool& overflow) noexcept {
  value = 0;
  overflow = false;
  for (const char ch : digits) {
    const auto digit = static_cast<std::uint64_t>(std::isdigit(static_cast<unsigned char>(ch)) != 0
                                                      ? ch - '0'
                                                      : lower(ch) - 'a' + 10);
    if (value > (std::numeric_limits<std::uint64_t>::max() >> 4)) {
      overflow = true;
      return false;
    }
    value = (value << 4) | digit;
  }
  overflow = value > 0xFFFFFFFFull;
  return true;
}

}  // namespace

bool iequals(std::string_view a, std::string_view b) noexcept {
  if (a.size() != b.size()) return false;
  for (std::size_t i = 0; i < a.size(); ++i) {
    if (lower(a[i]) != lower(b[i])) return false;
  }
  return true;
}

std::string_view trim(std::string_view text) noexcept {
  while (!text.empty() && is_blank(text.front())) text.remove_prefix(1);
  while (!text.empty() && is_blank(text.back())) text.remove_suffix(1);
  return text;
}

Span trimmed_span(std::string_view line, Span range) noexcept {
  range.end = std::min(range.end, line.size());
  range.begin = std::min(range.begin, range.end);
  while (range.begin < range.end && is_blank(line[range.begin])) ++range.begin;
  while (range.end > range.begin && is_blank(line[range.end - 1])) --range.end;
  return range;
}

std::string_view slice(std::string_view line, Span span) noexcept {
  span.end = std::min(span.end, line.size());
  span.begin = std::min(span.begin, span.end);
  return line.substr(span.begin, span.end - span.begin);
}

std::vector<Span> split_spans(std::string_view line, Span range, char separator, bool parens) {
  std::vector<Span> pieces;
  range.end = std::min(range.end, line.size());
  std::size_t start = range.begin;
  int depth = 0;
  for (std::size_t i = range.begin; i < range.end; ++i) {
    const char ch = line[i];
    if (parens && ch == '(') ++depth;
    else if (parens && ch == ')' && depth > 0) --depth;
    else if (ch == separator && depth == 0) {
      pieces.push_back(trimmed_span(line, {start, i}));
      start = i + 1;
    }
  }
  pieces.push_back(trimmed_span(line, {start, range.end}));
  return pieces;
}

std::optional<std::int64_t> parse_integer(std::string_view text) noexcept {
  text = trim(text);
  if (text.empty()) return std::nullopt;
  if (text.front() == '+') text.remove_prefix(1);
  std::int64_t value = 0;
  const auto* end = text.data() + text.size();
  const auto result = std::from_chars(text.data(), end, value);
  if (result.ec != std::errc{} || result.ptr != end) return std::nullopt;
  return value;
}

std::optional<double> parse_number(std::string_view text) noexcept {
  text = trim(text);
  if (text.empty()) return std::nullopt;
  const auto hex = text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
  if (hex) {
    std::uint64_t value = 0;
    bool overflow = false;
    const auto digits = text.substr(2);
    if (!std::all_of(digits.begin(), digits.end(), is_hex) || !accumulate_hex(digits, value, overflow)) {
      return std::nullopt;
    }
    return static_cast<double>(value);
  }
  const std::string copy(text);
  char* end = nullptr;
  const double value = std::strtod(copy.c_str(), &end);
  if (end != copy.c_str() + copy.size() || !std::isfinite(value)) return std::nullopt;
  return value;
}

bool is_none_token(std::string_view text) noexcept {
  text = trim(text);
  return text.empty() || iequals(text, "none");
}

std::string number_text(double value) {
  std::ostringstream out;
  out.precision(12);
  out << value;
  return out.str();
}

FormRef parse_form_ref(std::string_view line, Span span) {
  FormRef ref;
  ref.span = trimmed_span(line, span);
  const auto text = slice(line, ref.span);
  ref.text = std::string(text);
  if (is_none_token(text)) return ref;
  ref.kind = FormRefKind::malformed;
  if (text.size() >= 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X')) {
    const auto rest = text.substr(2);
    const auto tilde = rest.find('~');
    const auto digits = rest.substr(0, tilde);
    if (digits.empty() || !std::all_of(digits.begin(), digits.end(), is_hex)) return ref;
    if (tilde != std::string_view::npos) {
      ref.plugin = std::string(trim(rest.substr(tilde + 1)));
      if (ref.plugin.empty()) return ref;
    }
    bool overflow = false;
    accumulate_hex(digits, ref.id, overflow);
    ref.id_overflow = overflow;
    ref.kind = FormRefKind::form_id;
    return ref;
  }
  if (std::all_of(text.begin(), text.end(), is_identifier_char)) ref.kind = FormRefKind::editor_id;
  return ref;
}

FormRef parse_robco_form(std::string_view line, Span span, std::string& tail) {
  FormRef ref;
  tail.clear();
  ref.span = trimmed_span(line, span);
  const auto text = slice(line, ref.span);
  ref.text = std::string(text);
  if (is_none_token(text)) return ref;
  ref.kind = FormRefKind::malformed;
  const auto bar = text.find('|');
  if (bar == std::string_view::npos) return ref;
  const auto plugin = trim(text.substr(0, bar));
  const auto after = text.substr(bar + 1);
  std::size_t length = 0;
  while (length < after.size() && is_hex(after[length])) ++length;
  if (plugin.empty() || length == 0) return ref;
  bool overflow = false;
  accumulate_hex(after.substr(0, length), ref.id, overflow);
  ref.id_overflow = overflow;
  ref.plugin = std::string(plugin);
  tail = std::string(after.substr(length));
  ref.kind = FormRefKind::plugin_form;
  return ref;
}

void add_diagnostic(std::vector<Diagnostic>& out, std::size_t line_number, Span span, Severity severity,
                    std::string code, std::string message) {
  out.push_back({line_number, span, severity, std::move(code), std::move(message)});
}

}  // namespace detail

std::string_view format_name(Format format) noexcept {
  switch (format) {
    case Format::robco: return "robco";
    case Format::spid: return "spid";
    case Format::bos: return "bos";
  }
  return "robco";
}

std::optional<Format> parse_format_name(std::string_view name) noexcept {
  for (const auto format : {Format::robco, Format::spid, Format::bos}) {
    if (detail::iequals(detail::trim(name), format_name(format))) return format;
  }
  return std::nullopt;
}

std::optional<Format> format_from_filename(std::string_view path) noexcept {
  const auto slash = path.find_last_of("/\\");
  const auto name = slash == std::string_view::npos ? path : path.substr(slash + 1);
  const auto ends = [&](std::string_view suffix) {
    return name.size() >= suffix.size() && detail::iequals(name.substr(name.size() - suffix.size()), suffix);
  };
  if (ends("_DISTR.ini")) return Format::spid;
  if (ends("_SWAP.ini")) return Format::bos;
  return std::nullopt;
}

Document Document::parse(Format format, std::string_view bytes) {
  Document document;
  document.format_ = format;
  constexpr std::string_view bom = "\xEF\xBB\xBF";
  if (bytes.starts_with(bom)) {
    document.bom_ = std::string(bom);
    bytes.remove_prefix(bom.size());
  }
  std::size_t position = 0;
  while (position < bytes.size()) {
    Line line;
    const auto newline = bytes.find('\n', position);
    if (newline == std::string_view::npos) {
      line.text = std::string(bytes.substr(position));
      position = bytes.size();
    } else {
      auto end = newline;
      line.eol = "\n";
      if (end > position && bytes[end - 1] == '\r') {
        --end;
        line.eol = "\r\n";
      }
      line.text = std::string(bytes.substr(position, end - position));
      position = newline + 1;
    }
    document.lines_.push_back(std::move(line));
  }
  document.reparse();
  return document;
}

std::string Document::serialize() const {
  std::string out = bom_;
  for (const auto& line : lines_) {
    out += line.text;
    out += line.eol;
  }
  return out;
}

void Document::reparse() {
  syntax_.clear();
  detail::ParseContext context;
  context.diagnostics = &syntax_;
  for (std::size_t index = 0; index < lines_.size(); ++index) {
    auto& line = lines_[index];
    context.line_number = index + 1;
    line.parsed = {};
    line.kind = LineKind::blank;
    const auto trimmed = detail::trim(line.text);
    if (trimmed.empty()) continue;
    if (trimmed.front() == ';' || (format_ == Format::robco ? trimmed.starts_with("//") : trimmed.front() == '#')) {
      line.kind = LineKind::comment;
      continue;
    }
    switch (format_) {
      case Format::robco: detail::parse_robco_line(line.text, line, context); break;
      case Format::spid: detail::parse_spid_line(line.text, line, context); break;
      case Format::bos: detail::parse_bos_line(line.text, line, context); break;
    }
  }
}

namespace {

std::string dominant_eol(const std::vector<Line>& lines) {
  for (const auto& line : lines) {
    if (!line.eol.empty()) return line.eol;
  }
  return "\n";
}

}  // namespace

void Document::append_line(std::string_view text) {
  const auto eol = dominant_eol(lines_);
  if (!lines_.empty() && lines_.back().eol.empty()) lines_.back().eol = eol;
  Line line;
  line.text = std::string(text);
  line.eol = eol;
  lines_.push_back(std::move(line));
  reparse();
}

void Document::insert_line(std::size_t index, std::string_view text) {
  if (index >= lines_.size()) {
    append_line(text);
    return;
  }
  Line line;
  line.text = std::string(text);
  line.eol = dominant_eol(lines_);
  lines_.insert(lines_.begin() + static_cast<std::ptrdiff_t>(index), std::move(line));
  reparse();
}

void Document::replace_line(std::size_t index, std::string_view text) {
  if (index >= lines_.size()) return;
  lines_[index].text = std::string(text);
  reparse();
}

void Document::remove_line(std::size_t index) {
  if (index >= lines_.size()) return;
  lines_.erase(lines_.begin() + static_cast<std::ptrdiff_t>(index));
  reparse();
}

}  // namespace fo4::patchers
