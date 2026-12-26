#include "swf_svg_text.hpp"

namespace fo4::swf::svg_detail {

namespace {

constexpr std::string_view kAsciiSpace = " \t\n\v\f\r";
constexpr std::string_view kPathBlanks = " ,\t\r\n";
constexpr std::string_view kNumberClass = "0123456789.eE+-";
constexpr std::string_view kPathLetters = "MLQCZz";

bool is_digit(char c) { return c >= '0' && c <= '9'; }

bool is_word(char c) { return is_digit(c) || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || c == '_'; }

bool is_space(char c) { return kAsciiSpace.find(c) != std::string_view::npos; }

bool in_number_class(char c) { return kNumberClass.find(c) != std::string_view::npos; }

void skip_space(const std::string& text, std::size_t& at) {
  while (at < text.size() && is_space(text[at])) ++at;
}

std::size_t run_of(const std::string& text, std::size_t at, bool (*accept)(char)) {
  std::size_t end = at;
  while (end < text.size() && accept(text[end])) ++end;
  return end;
}

// Mirrors the regex \bNAME\s*=\s*" at `at`; returns the position after the quote.
bool attribute_head(const std::string& text, std::size_t at, std::string_view name, bool word_boundary, std::size_t& after) {
  if (text.compare(at, name.size(), name) != 0) return false;
  if (word_boundary && at > 0 && is_word(text[at - 1])) return false;
  std::size_t i = at + name.size();
  skip_space(text, i);
  if (i >= text.size() || text[i] != '=') return false;
  ++i;
  skip_space(text, i);
  if (i >= text.size() || text[i] != '"') return false;
  after = i + 1;
  return true;
}

void replace_first_view_box(std::string& svg, const std::string& view_box) {
  ViewBox found;
  if (find_view_box(svg, found)) svg.replace(found.whole.begin, found.whole.end - found.whole.begin, view_box);
}

void replace_first_number_attribute(std::string& svg, std::string_view name, const std::string& value) {
  Span whole;
  Span capture;
  if (find_number_attribute(svg, name, true, whole, capture)) {
    svg.replace(whole.begin, whole.end - whole.begin, std::string(name) + "=\"" + value + "\"");
  }
}

std::size_t scan_digits(std::string_view text, std::size_t i) {
  while (i < text.size() && is_digit(text[i])) ++i;
  return i;
}

// Mirrors (?:\d+\.?\d*|\.\d+) at i; advances i past the mantissa.
bool scan_mantissa(std::string_view text, std::size_t& i) {
  if (i < text.size() && is_digit(text[i])) {
    i = scan_digits(text, i);
    if (i < text.size() && text[i] == '.') ++i;
    i = scan_digits(text, i);
    return true;
  }
  if (i + 1 < text.size() && text[i] == '.' && is_digit(text[i + 1])) {
    i = scan_digits(text, i + 1);
    return true;
  }
  return false;
}

// Mirrors (?:[eE][-+]?\d+)? at i; a dangling exponent letter is left unread.
void scan_exponent(std::string_view text, std::size_t& i) {
  if (i >= text.size() || (text[i] != 'e' && text[i] != 'E')) return;
  std::size_t j = i + 1;
  if (j < text.size() && (text[j] == '-' || text[j] == '+')) ++j;
  if (j < text.size() && is_digit(text[j])) i = scan_digits(text, j);
}

// Mirrors the regex [MLQCZz]|[-+]?(?:\d+\.?\d*|\.\d+)(?:[eE][-+]?\d+)? at `at`.
bool path_token_at(std::string_view text, std::size_t at, PathToken& out) {
  if (kPathLetters.find(text[at]) != std::string_view::npos) {
    out = {at, at + 1, true};
    return true;
  }
  std::size_t i = at;
  if (text[i] == '-' || text[i] == '+') ++i;
  if (!scan_mantissa(text, i)) return false;
  scan_exponent(text, i);
  out = {at, i, false};
  return true;
}

}  // namespace

bool find_path_data(const std::string& text, std::size_t from, Span& whole, Span& value) {
  for (std::size_t at = from; at < text.size(); ++at) {
    std::size_t i = 0;
    if (!attribute_head(text, at, "d", true, i)) continue;
    const std::size_t close = text.find('"', i);
    if (close == std::string::npos || close == i) continue;
    whole = {at, close + 1};
    value = {i, close};
    return true;
  }
  return false;
}

bool find_number_attribute(const std::string& text, std::string_view name, bool word_boundary, Span& whole, Span& value) {
  for (std::size_t at = 0; at < text.size(); ++at) {
    std::size_t i = 0;
    if (!attribute_head(text, at, name, word_boundary, i)) continue;
    skip_space(text, i);
    const std::size_t end = run_of(text, i, in_number_class);
    if (end == i) continue;
    std::size_t close = end;
    skip_space(text, close);
    if (close >= text.size() || text[close] != '"') continue;
    whole = {at, close + 1};
    value = {i, end};
    return true;
  }
  return false;
}

// Mirrors viewBox\s*=\s*"\s*(-?[\d.eE+-]+)[ ,]+(-?[\d.eE+-]+)[ ,]+([\d.eE+-]+)[ ,]+([\d.eE+-]+)\s*" ; numeric is false when a capture is not a float.
bool find_view_box(const std::string& text, ViewBox& out) {
  for (std::size_t at = 0; at < text.size(); ++at) {
    std::size_t i = 0;
    if (!attribute_head(text, at, "viewBox", false, i)) continue;
    skip_space(text, i);
    std::string_view captures[4];
    bool ok = true;
    for (int n = 0; n < 4 && ok; ++n) {
      const std::size_t end = run_of(text, i, in_number_class);
      if (end == i) {
        ok = false;
        break;
      }
      captures[n] = std::string_view(text).substr(i, end - i);
      i = end;
      if (n < 3) {
        const std::size_t separator_end = text.find_first_not_of(" ,", i);
        if (separator_end == i) ok = false;
        i = separator_end == std::string::npos ? text.size() : separator_end;
      }
    }
    if (!ok) continue;
    skip_space(text, i);
    if (i >= text.size() || text[i] != '"') continue;
    out.whole = {at, i + 1};
    out.numeric = true;
    for (int n = 0; n < 4; ++n) {
      if (!parse_float(captures[n], out.values[n])) out.numeric = false;
    }
    return true;
  }
  return false;
}

void write_box(std::string& svg, const std::string& ox, const std::string& oy, const std::string& w, const std::string& h) {
  replace_first_view_box(svg, "viewBox=\"" + ox + " " + oy + " " + w + " " + h + "\"");
  replace_first_number_attribute(svg, "width", w);
  replace_first_number_attribute(svg, "height", h);
}

std::vector<PathToken> path_tokens(std::string_view text, bool& clean) {
  std::vector<PathToken> tokens;
  clean = true;
  for (std::size_t at = 0; at < text.size();) {
    PathToken token;
    if (path_token_at(text, at, token)) {
      tokens.push_back(token);
      at = token.end;
    } else {
      if (kPathBlanks.find(text[at]) == std::string_view::npos) clean = false;
      ++at;
    }
  }
  return tokens;
}

}  // namespace fo4::swf::svg_detail
