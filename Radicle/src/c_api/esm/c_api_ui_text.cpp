#include "fo4/c_api_ui_records.h"

#include "../core/c_api_internal.hpp"

#include <algorithm>
#include <cstdint>
#include <set>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace radicle_c_detail;

constexpr char32_t k_replacement = 0xFFFD;
constexpr std::string_view k_utf8_bom{"\xEF\xBB\xBF", 3};

std::string_view byte_text(const uint8_t* bytes, size_t size) {
  return bytes ? std::string_view(reinterpret_cast<const char*>(bytes), size) : std::string_view{};
}

void append_utf8(std::string& out, char32_t cp) {
  if (cp < 0x80) {
    out.push_back(static_cast<char>(cp));
  } else if (cp < 0x800) {
    out.push_back(static_cast<char>(0xC0 | (cp >> 6)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else if (cp < 0x10000) {
    out.push_back(static_cast<char>(0xE0 | (cp >> 12)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  } else {
    out.push_back(static_cast<char>(0xF0 | (cp >> 18)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 12) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | ((cp >> 6) & 0x3F)));
    out.push_back(static_cast<char>(0x80 | (cp & 0x3F)));
  }
}

struct Utf8Shape {
  std::size_t tail;
  std::uint8_t low;
  std::uint8_t high;
};

Utf8Shape utf8_shape(std::uint8_t lead) {
  if (lead >= 0xC2 && lead <= 0xDF) return {1, 0x80, 0xBF};
  if (lead == 0xE0) return {2, 0xA0, 0xBF};
  if (lead == 0xED) return {2, 0x80, 0x9F};
  if (lead >= 0xE1 && lead <= 0xEF) return {2, 0x80, 0xBF};
  if (lead == 0xF0) return {3, 0x90, 0xBF};
  if (lead == 0xF4) return {3, 0x80, 0x8F};
  if (lead >= 0xF1 && lead <= 0xF3) return {3, 0x80, 0xBF};
  return {0, 0, 0};
}

struct Utf8Run {
  std::size_t next;
  bool valid;
};

Utf8Run utf8_run(std::string_view in, std::size_t at, const Utf8Shape& shape) {
  std::size_t next = at + 1;
  for (std::size_t k = 0; k < shape.tail; ++k, ++next) {
    if (next >= in.size()) return {next, false};
    const auto c = static_cast<std::uint8_t>(in[next]);
    if (c < (k == 0 ? shape.low : 0x80) || c > (k == 0 ? shape.high : 0xBF)) return {next, false};
  }
  return {next, true};
}

// Constraint: replaces each maximal invalid subpart with one U+FFFD, matching the .NET UTF-8 decoder the C# reader used.
std::string decode_utf8(std::string_view in) {
  std::string out;
  out.reserve(in.size());
  std::size_t at = 0;
  while (at < in.size()) {
    const auto lead = static_cast<std::uint8_t>(in[at]);
    if (lead < 0x80) {
      out.push_back(in[at++]);
      continue;
    }
    const auto shape = utf8_shape(lead);
    if (shape.tail == 0) {
      append_utf8(out, k_replacement);
      ++at;
      continue;
    }
    const auto run = utf8_run(in, at, shape);
    if (run.valid) {
      out.append(in.substr(at, shape.tail + 1));
    } else {
      append_utf8(out, k_replacement);
    }
    at = run.next;
  }
  return out;
}

std::string decode_utf16(std::string_view in, bool big_endian) {
  const std::size_t units = in.size() / 2;
  const auto unit_at = [&](std::size_t u) {
    const auto first = static_cast<std::uint32_t>(static_cast<std::uint8_t>(in[2 * u]));
    const auto second = static_cast<std::uint32_t>(static_cast<std::uint8_t>(in[2 * u + 1]));
    return static_cast<char32_t>(big_endian ? (first << 8) | second : (second << 8) | first);
  };
  std::string out;
  for (std::size_t u = 0; u < units; ++u) {
    const char32_t c = unit_at(u);
    if (c >= 0xD800 && c <= 0xDBFF) {
      const bool paired = u + 1 < units && unit_at(u + 1) >= 0xDC00 && unit_at(u + 1) <= 0xDFFF;
      if (!paired) {
        append_utf8(out, k_replacement);
        continue;
      }
      append_utf8(out, 0x10000 + ((c - 0xD800) << 10) + (unit_at(u + 1) - 0xDC00));
      ++u;
    } else if (c >= 0xDC00 && c <= 0xDFFF) {
      append_utf8(out, k_replacement);
    } else {
      append_utf8(out, c);
    }
  }
  if (in.size() % 2 != 0) append_utf8(out, k_replacement);
  return out;
}

std::string decode_translations(std::string_view in) {
  if (in.size() >= 2 && static_cast<std::uint8_t>(in[0]) == 0xFF && static_cast<std::uint8_t>(in[1]) == 0xFE) {
    return decode_utf16(in.substr(2), false);
  }
  if (in.size() >= 2 && static_cast<std::uint8_t>(in[0]) == 0xFE && static_cast<std::uint8_t>(in[1]) == 0xFF) {
    return decode_utf16(in.substr(2), true);
  }
  if (in.starts_with(k_utf8_bom)) return decode_utf8(in.substr(k_utf8_bom.size()));
  return decode_utf8(in);
}

std::string_view trim_cr(std::string_view line) {
  while (!line.empty() && line.back() == '\r') line.remove_suffix(1);
  return line;
}

std::vector<std::string_view> split_lines(std::string_view text) {
  std::vector<std::string_view> lines;
  std::size_t start = 0;
  for (;;) {
    const auto end = text.find('\n', start);
    lines.push_back(text.substr(start, end == std::string_view::npos ? end : end - start));
    if (end == std::string_view::npos) return lines;
    start = end + 1;
  }
}

bool upper_word(std::string_view token, std::string& word) {
  for (std::size_t i = 0; i < token.size();) {
    const char c = token[i];
    if (c >= 'a' && c <= 'z') {
      word.push_back(static_cast<char>(c - ('a' - 'A')));
      ++i;
    } else if (c >= 'A' && c <= 'Z') {
      word.push_back(c);
      ++i;
    } else if (token.substr(i, 2) == "\xC4\xB1") {
      word.push_back('I');
      i += 2;
    } else if (token.substr(i, 2) == "\xC5\xBF") {
      word.push_back('S');
      i += 2;
    } else {
      return false;
    }
  }
  return true;
}

radicle_status copy_pairs(std::vector<std::string> keys,
                          std::vector<std::string> values,
                          char*** out_keys,
                          char*** out_values,
                          size_t* out_count) {
  size_t value_count = 0;
  if (auto status = copy_strings(keys, out_keys, out_count); status != RADICLE_STATUS_OK) return status;
  if (auto status = copy_strings(values, out_values, &value_count); status != RADICLE_STATUS_OK) {
    const std::string message = radicle_last_error();
    radicle_free_string_array(*out_keys, *out_count);
    *out_keys = nullptr;
    *out_count = 0;
    return fail(status, message.c_str());
  }
  return RADICLE_STATUS_OK;
}

}  // namespace

radicle_status radicle_ui_translation_pairs(const uint8_t* bytes,
                                            size_t size,
                                            char*** out_keys,
                                            char*** out_values,
                                            size_t* out_count) {
  clear_error();
  zero_outs(out_keys, out_values, out_count);
  if (!all_present(out_keys, out_values, out_count)) {
    return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_keys, out_values and out_count are required");
  }
  return guard_exceptions("unknown exception while reading translations", [&]() -> radicle_status {
    const auto text = decode_translations(byte_text(bytes, size));
    std::set<std::string> seen;
    std::vector<std::string> keys;
    std::vector<std::string> values;
    for (auto line : split_lines(text)) {
      line = trim_cr(line);
      const auto tab = line.find('\t');
      if (tab == std::string_view::npos || tab == 0 || line[0] != '$') continue;
      std::string key(line.substr(0, tab));
      if (!seen.insert(key).second) continue;
      keys.push_back(std::move(key));
      values.emplace_back(line.substr(tab + 1));
    }
    return copy_pairs(std::move(keys), std::move(values), out_keys, out_values, out_count);
  });
}

radicle_status radicle_ui_credits_lines(const uint8_t* bytes,
                                        size_t size,
                                        char*** out_lines,
                                        size_t* out_count) {
  clear_error();
  zero_outs(out_lines, out_count);
  if (!all_present(out_lines, out_count)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_lines and out_count are required");
  return guard_exceptions("unknown exception while reading credits", [&]() -> radicle_status {
    auto in = byte_text(bytes, size);
    if (in.starts_with(k_utf8_bom)) in.remove_prefix(k_utf8_bom.size());
    const auto text = decode_utf8(in);
    std::vector<std::string> lines;
    const auto parts = split_lines(text);
    for (std::size_t i = 1; i < parts.size(); ++i) lines.emplace_back(trim_cr(parts[i]));
    return copy_strings(lines, out_lines, out_count);
  });
}

radicle_status radicle_ui_hacking_words(const uint8_t* bytes,
                                        size_t size,
                                        char*** out_words,
                                        size_t* out_count) {
  clear_error();
  zero_outs(out_words, out_count);
  if (!all_present(out_words, out_count)) return fail(RADICLE_STATUS_INVALID_ARGUMENT, "out_words and out_count are required");
  return guard_exceptions("unknown exception while reading hacking words", [&]() -> radicle_status {
    const auto text = decode_utf8(byte_text(bytes, size));
    std::string_view view = text;
    while (view.starts_with(k_utf8_bom)) view.remove_prefix(k_utf8_bom.size());
    std::set<std::string> seen;
    std::vector<std::string> words;
    std::size_t at = 0;
    while (at < view.size()) {
      const auto end = std::min(view.find_first_of(" \r\n", at), view.size());
      const auto token = view.substr(at, end - at);
      std::string word;
      if (!token.empty() && upper_word(token, word) && seen.insert(word).second) words.push_back(std::move(word));
      at = end + 1;
    }
    return copy_strings(words, out_words, out_count);
  });
}
