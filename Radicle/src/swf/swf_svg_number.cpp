#include "swf_svg_text.hpp"

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstdint>
#include <limits>

namespace fo4::swf::svg_detail {

namespace {

constexpr int kFractionDigits = 3;
constexpr int kFloatDigits = 7;
constexpr int kDoubleDigits = 15;

bool is_digit(char c) { return c >= '0' && c <= '9'; }

struct Decimal {
  std::string digits;
  int point{0};
};

// Constraint: the value is 0.DIGITS * 10^point, cut to `digits` significant digits.
Decimal significant_digits(double magnitude, int digits) {
  char buffer[64];
  const auto written = std::to_chars(buffer, buffer + sizeof buffer, magnitude, std::chars_format::scientific, digits - 1);
  const std::string_view text(buffer, static_cast<std::size_t>(written.ptr - buffer));
  const std::size_t e = text.find('e');
  Decimal out;
  for (const char c : text.substr(0, e)) {
    if (is_digit(c)) out.digits.push_back(c);
  }
  std::string_view tail = text.substr(e + 1);
  if (tail.front() == '+') tail.remove_prefix(1);
  int exponent = 0;
  std::from_chars(tail.data(), tail.data() + tail.size(), exponent);
  out.point = exponent + 1;
  return out;
}

void carry_one(Decimal& dec) {
  std::size_t at = dec.digits.size();
  while (at > 0 && dec.digits[at - 1] == '9') dec.digits[--at] = '0';
  if (at > 0) {
    ++dec.digits[at - 1];
  } else {
    dec.digits.insert(dec.digits.begin(), '1');
    ++dec.point;
  }
}

void round_half_up(Decimal& dec, int keep) {
  if (keep >= static_cast<int>(dec.digits.size())) return;
  const bool up = dec.digits[static_cast<std::size_t>(keep)] >= '5';
  dec.digits.resize(static_cast<std::size_t>(keep));
  if (up) carry_one(dec);
}

char digit_at(const Decimal& dec, int index) {
  return index >= 0 && static_cast<std::size_t>(index) < dec.digits.size() ? dec.digits[static_cast<std::size_t>(index)] : '0';
}

std::string layout_decimal(const Decimal& dec) {
  std::string whole;
  for (int i = 0; i < dec.point; ++i) whole.push_back(digit_at(dec, i));
  if (whole.empty()) whole = "0";
  std::string fraction;
  for (int j = 0; j < kFractionDigits; ++j) fraction.push_back(digit_at(dec, dec.point + j));
  while (!fraction.empty() && fraction.back() == '0') fraction.pop_back();
  return fraction.empty() ? whole : whole + "." + fraction;
}

// Mirrors Number.Format for the custom format "0.###": the value is cut to the digits the type carries, then rounded half up at the third decimal; a negative value keeps its sign even when it rounds to zero.
std::string net_number(double value, int digits) {
  if (std::isnan(value)) return "NaN";
  if (std::isinf(value)) return value < 0 ? "-Infinity" : "Infinity";
  const std::string sign = std::signbit(value) ? "-" : "";
  Decimal dec = significant_digits(std::fabs(value), digits);
  if (dec.digits.find_first_not_of('0') == std::string::npos) return sign + "0";
  const int keep = dec.point + kFractionDigits;
  if (keep < 0) return sign + "0";
  round_half_up(dec, keep);
  return sign + layout_decimal(dec);
}

bool shrinks_to_zero(std::string_view text) {
  const std::size_t exponent_at = text.find_first_of("eE");
  const std::string_view mantissa = text.substr(0, exponent_at);
  const std::size_t point = mantissa.find('.');
  const std::size_t int_end = point == std::string_view::npos ? mantissa.size() : point;
  std::int64_t magnitude = 0;
  const std::size_t first = mantissa.find_first_of("123456789");
  if (first == std::string_view::npos) return true;
  magnitude = first < int_end ? static_cast<std::int64_t>(int_end - first) - 1 : -static_cast<std::int64_t>(first - int_end);
  std::int64_t exponent = 0;
  const std::int64_t cap = static_cast<std::int64_t>(text.size()) + 100000;
  if (exponent_at != std::string_view::npos) {
    const std::string_view digits = text.substr(exponent_at + 1);
    const bool negative = !digits.empty() && digits.front() == '-';
    for (const char c : digits.substr(!digits.empty() && (negative || digits.front() == '+') ? 1 : 0)) {
      if (!is_digit(c)) break;
      exponent = std::min(exponent * 10 + (c - '0'), cap);
    }
    if (negative) exponent = -exponent;
  }
  return magnitude + exponent < 0;
}

}  // namespace

bool parse_float(std::string_view text, float& out) {
  const bool plus = !text.empty() && text.front() == '+';
  if (plus) text.remove_prefix(1);
  if (text.empty() || text.front() == '+' || (plus && text.front() == '-')) return false;
  const char* const first = text.data();
  const char* const last = first + text.size();
  const auto result = std::from_chars(first, last, out);
  if (result.ptr != last) return false;
  if (result.ec == std::errc::result_out_of_range) {
    out = shrinks_to_zero(text) ? 0.0F : std::numeric_limits<float>::infinity();
    if (text.front() == '-') out = -out;
    return true;
  }
  return result.ec == std::errc{} && result.ptr == last;
}

std::string number_of(float value) { return net_number(static_cast<double>(value), kFloatDigits); }

std::string number_of(double value) { return net_number(value, kDoubleDigits); }

}  // namespace fo4::swf::svg_detail
