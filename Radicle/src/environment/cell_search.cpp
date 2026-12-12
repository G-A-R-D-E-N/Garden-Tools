#include "fo4/environment/cell_view.hpp"

#include <algorithm>
#include <cctype>
#include <charconv>
#include <cstddef>

namespace fo4::env {
namespace {

char fold(char ch) noexcept {
  return static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
}

std::string lowered(std::string_view text) {
  std::string out(text);
  std::transform(out.begin(), out.end(), out.begin(), fold);
  return out;
}

std::string_view trim(std::string_view text) noexcept {
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.front()))) text.remove_prefix(1);
  while (!text.empty() && std::isspace(static_cast<unsigned char>(text.back()))) text.remove_suffix(1);
  return text;
}

std::size_t find_folded(std::string_view haystack, std::string_view needle, std::size_t from = 0) noexcept {
  if (needle.empty()) return 0;
  if (from > haystack.size() || haystack.size() - from < needle.size()) return std::string_view::npos;
  const auto it = std::search(haystack.begin() + static_cast<std::ptrdiff_t>(from), haystack.end(),
                              needle.begin(), needle.end(),
                              [](char a, char b) { return fold(a) == b; });
  return it == haystack.end() ? std::string_view::npos
                              : static_cast<std::size_t>(it - haystack.begin());
}

bool contains_folded(std::string_view haystack, std::string_view needle) noexcept {
  return find_folded(haystack, needle) != std::string_view::npos;
}

bool starts_with_folded(std::string_view text, std::string_view prefix) noexcept {
  return text.size() >= prefix.size() && find_folded(text.substr(0, prefix.size()), prefix) == 0;
}

bool equals_folded(std::string_view a, std::string_view lower_b) noexcept {
  return a.size() == lower_b.size() && starts_with_folded(a, lower_b);
}

bool word_start(std::string_view text, std::size_t at) noexcept {
  if (at == 0) return true;
  const auto prev = static_cast<unsigned char>(text[at - 1]);
  const auto here = static_cast<unsigned char>(text[at]);
  if (!std::isalnum(prev)) return true;
  if (std::islower(prev) && std::isupper(here)) return true;
  return std::isdigit(prev) != std::isdigit(here);
}

bool has_word_start(std::string_view text, std::string_view token) noexcept {
  for (auto at = find_folded(text, token); at != std::string_view::npos;
       at = find_folded(text, token, at + 1)) {
    if (word_start(text, at)) return true;
  }
  return false;
}

std::optional<std::int32_t> parse_int(std::string_view text) noexcept {
  text = trim(text);
  if (!text.empty() && text.front() == '+') text.remove_prefix(1);
  std::int32_t value = 0;
  const auto* end = text.data() + text.size();
  const auto [ptr, ec] = std::from_chars(text.data(), end, value);
  if (text.empty() || ec != std::errc{} || ptr != end) return std::nullopt;
  return value;
}

std::optional<std::pair<std::int32_t, std::int32_t>> parse_grid(std::string_view text) {
  auto split = text.find(',');
  if (split == std::string_view::npos) {
    const auto first = text.find_first_of(" \t");
    if (first == std::string_view::npos) return std::nullopt;
    split = first;
  }
  const auto x = parse_int(text.substr(0, split));
  const auto y = parse_int(text.substr(split + 1));
  if (!x || !y) return std::nullopt;
  return std::pair{*x, *y};
}

std::optional<std::uint32_t> parse_form_id(std::string_view text) noexcept {
  const bool prefixed = text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
  if (prefixed) text.remove_prefix(2);
  if (text.empty() || text.size() > 8) return std::nullopt;
  const bool has_digit = std::any_of(text.begin(), text.end(),
                                     [](char ch) { return std::isdigit(static_cast<unsigned char>(ch)) != 0; });
  if (!prefixed && (text.size() < 4 || !has_digit)) return std::nullopt;
  std::uint32_t value = 0;
  const auto* end = text.data() + text.size();
  const auto [ptr, ec] = std::from_chars(text.data(), end, value, 16);
  if (ec != std::errc{} || ptr != end) return std::nullopt;
  return value;
}

bool form_id_matches(std::uint32_t query, std::size_t digits, std::uint32_t local) noexcept {
  constexpr std::uint32_t k_full_local = 0x00FFFFFFu;
  constexpr std::uint32_t k_light_local = 0x00000FFFu;
  if (digits <= 6) return (local & k_full_local) == query;
  if ((query >> 24) == 0xFEu) return (local & k_light_local) == (query & k_light_local);
  return (local & k_full_local) == (query & k_full_local);
}

std::size_t form_id_digits(std::string_view text) noexcept {
  const bool prefixed = text.size() > 2 && text[0] == '0' && (text[1] == 'x' || text[1] == 'X');
  return prefixed ? text.size() - 2 : text.size();
}

}  // namespace

CellSearchQuery parse_cell_search(std::string_view text) {
  CellSearchQuery query;
  const auto trimmed = trim(text);
  query.text = lowered(trimmed);
  query.grid = parse_grid(trimmed);
  query.form_id = parse_form_id(trimmed);
  std::size_t at = 0;
  while (at < query.text.size()) {
    const auto begin = query.text.find_first_not_of(" \t", at);
    if (begin == std::string::npos) break;
    const auto end = query.text.find_first_of(" \t", begin);
    query.tokens.push_back(query.text.substr(begin, end == std::string::npos ? std::string::npos : end - begin));
    at = end == std::string::npos ? query.text.size() : end;
  }
  return query;
}

std::optional<CellSearchRank> rank_cell_search(const CellSearchQuery& query,
                                               const CellSearchFields& fields) {
  if (query.text.empty()) return CellSearchRank::any_field;
  if (query.grid && fields.grid && *query.grid == *fields.grid) return CellSearchRank::exact;
  if (query.form_id && form_id_matches(*query.form_id, form_id_digits(query.text), fields.local_form_id)) {
    return CellSearchRank::exact;
  }
  if (equals_folded(fields.editor_id, query.text)) return CellSearchRank::exact;
  if (starts_with_folded(fields.editor_id, query.text)) return CellSearchRank::editor_id_prefix;
  if (starts_with_folded(fields.name, query.text)) return CellSearchRank::name_prefix;

  const auto every = [&](auto&& matches) {
    return std::all_of(query.tokens.begin(), query.tokens.end(), matches);
  };
  if (every([&](const std::string& token) {
        return has_word_start(fields.editor_id, token) || has_word_start(fields.name, token);
      })) {
    return CellSearchRank::word_starts;
  }
  if (every([&](const std::string& token) {
        return contains_folded(fields.editor_id, token) || contains_folded(fields.name, token);
      })) {
    return CellSearchRank::title_contains;
  }
  if (every([&](const std::string& token) {
        if (contains_folded(fields.editor_id, token) || contains_folded(fields.name, token) ||
            contains_folded(fields.form_key, token)) {
          return true;
        }
        return std::any_of(fields.context.begin(), fields.context.end(),
                           [&](std::string_view field) { return contains_folded(field, token); });
      })) {
    return CellSearchRank::any_field;
  }
  return std::nullopt;
}

}  // namespace fo4::env
