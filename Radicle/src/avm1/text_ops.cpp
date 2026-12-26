#include "text_ops.hpp"
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <format>
#include <limits>
#include <string>
#include <string_view>
#include "state.hpp"
#include <cstddef>
#include "control_ops.hpp"
#include <optional>
#include <variant>
#include "misc_ops.hpp"
#include <algorithm>

// --- inlined from timeline_ops.hpp ---
namespace fo4::avm1::timeline_ops {

Avm1RunStatus execute(Avm1Run& run, const Avm1Block& block, const Avm1Action& action,
                      std::size_t& next, std::string& message);

}  // namespace fo4::avm1::timeline_ops


namespace fo4::avm1::text_ops {

namespace {

constexpr const char* kWhitespace = " \t\r\n\v\f";
constexpr double kUint32Range = 4294967296.0;

struct Decoded {
  std::uint32_t value;
  std::size_t length;
};

std::size_t utf8_length(std::uint8_t lead) {
  if (lead < 0x80) {
    return 1;
  }
  if (lead >= 0xC2 && lead <= 0xDF) {
    return 2;
  }
  if (lead >= 0xE0 && lead <= 0xEF) {
    return 3;
  }
  if (lead >= 0xF0 && lead <= 0xF4) {
    return 4;
  }
  return 0;
}

Decoded decode_code_point(std::string_view text) {
  const auto lead = static_cast<std::uint8_t>(text.front());
  const std::size_t length = utf8_length(lead);
  if (length == 0 || text.size() < length) {
    return {lead, 1};
  }
  std::uint32_t value = length == 1 ? lead : lead & (0xFFu >> (length + 1));
  for (std::size_t i = 1; i < length; ++i) {
    const auto continuation = static_cast<std::uint8_t>(text[i]);
    if ((continuation & 0xC0u) != 0x80u) {
      return {lead, 1};
    }
    value = (value << 6) | (continuation & 0x3Fu);
  }
  constexpr std::uint32_t kShortest[] = {0, 0, 0x80, 0x800, 0x10000};
  if (value < kShortest[length] || value > 0x10FFFFu) {
    return {lead, 1};
  }
  return {value, length};
}

std::size_t code_point_count(std::string_view text) {
  std::size_t count = 0;
  for (std::size_t at = 0; at < text.size(); ++count) {
    at += decode_code_point(text.substr(at)).length;
  }
  return count;
}

std::size_t byte_offset(std::string_view text, std::size_t code_points) {
  std::size_t at = 0;
  for (std::size_t seen = 0; seen < code_points && at < text.size(); ++seen) {
    at += decode_code_point(text.substr(at)).length;
  }
  return at;
}

std::string number_text(double value) {
  if (std::isnan(value)) {
    return "NaN";
  }
  if (std::isinf(value)) {
    return value < 0.0 ? "-Infinity" : "Infinity";
  }
  if (value == 0.0) {
    return "0";
  }
  const std::string scientific = std::format("{:.14e}", std::fabs(value));
  const std::size_t e_at = scientific.find('e');
  std::string digits = scientific.substr(0, 1) + scientific.substr(2, e_at - 2);
  while (digits.size() > 1 && digits.back() == '0') {
    digits.pop_back();
  }
  const int point = std::stoi(scientific.substr(e_at + 1)) + 1;
  const int count = static_cast<int>(digits.size());
  std::string out = value < 0.0 ? "-" : "";
  if (count <= point && point <= 21) {
    out += digits + std::string(static_cast<std::size_t>(point - count), '0');
  } else if (0 < point && point <= 21) {
    out += digits.substr(0, static_cast<std::size_t>(point)) + "." +
           digits.substr(static_cast<std::size_t>(point));
  } else if (-6 < point && point <= 0) {
    out += "0." + std::string(static_cast<std::size_t>(-point), '0') + digits;
  } else {
    out += digits.substr(0, 1);
    if (count > 1) {
      out += "." + digits.substr(1);
    }
    const int exponent = point - 1;
    out += exponent < 0 ? "e-" : "e+";
    out += std::to_string(std::abs(exponent));
  }
  return out;
}

std::string_view trim(std::string_view text) {
  const std::size_t first = text.find_first_not_of(kWhitespace);
  if (first == std::string_view::npos) {
    return {};
  }
  return text.substr(first, text.find_last_not_of(kWhitespace) - first + 1);
}

std::size_t digits_end(std::string_view text, std::size_t at) {
  return std::min(text.find_first_not_of("0123456789", at), text.size());
}

std::size_t after_sign(std::string_view text, std::size_t at) {
  return at < text.size() && (text[at] == '+' || text[at] == '-') ? at + 1 : at;
}

bool is_decimal(std::string_view text) {
  const std::size_t start = after_sign(text, 0);
  std::size_t at = digits_end(text, start);
  std::size_t count = at - start;
  if (at < text.size() && text[at] == '.') {
    const std::size_t end = digits_end(text, at + 1);
    count += end - at - 1;
    at = end;
  }
  if (count == 0) {
    return false;
  }
  if (at < text.size() && (text[at] == 'e' || text[at] == 'E')) {
    const std::size_t exponent = after_sign(text, at + 1);
    at = digits_end(text, exponent);
    if (at == exponent) {
      return false;
    }
  }
  return at == text.size();
}

bool is_hex(std::string_view text) {
  return text.size() > 2 && (text.starts_with("0x") || text.starts_with("0X")) &&
         text.find_first_not_of("0123456789abcdefABCDEF", 2) == std::string_view::npos;
}

double parse_number(const std::string& text) {
  const std::string_view trimmed = trim(text);
  // Invariant: trimmed points into text, and only whitespace or the terminator follows it.
  return is_hex(trimmed) ? std::strtod(trimmed.data(), nullptr) : parse_decimal(text);
}

}  // namespace

double parse_decimal(const std::string& text) {
  const std::string_view trimmed = trim(text);
  if (trimmed.empty()) {
    return 0.0;
  }
  if (!is_decimal(trimmed)) {
    return std::numeric_limits<double>::quiet_NaN();
  }
  // Invariant: trimmed points into text, and only whitespace or the terminator follows it.
  return std::strtod(trimmed.data(), nullptr);
}

const std::string& borrow_text(const Avm1Data& data, std::uint8_t swf_version, std::string& storage) {
  if (data.kind == Avm1DataKind::String) {
    return data.text;
  }
  storage = to_text(data, swf_version);
  return storage;
}

std::uint32_t first_code_point(std::string_view text) {
  return text.empty() ? 0 : decode_code_point(text).value;
}

// Invariant: callers mask the unit to 16 bits, so three bytes is the longest form.
std::string encode_code_unit(std::uint32_t unit) {
  if (unit < 0x80) {
    return std::string(1, static_cast<char>(unit));
  }
  if (unit < 0x800) {
    return {static_cast<char>(0xC0u | (unit >> 6)), static_cast<char>(0x80u | (unit & 0x3Fu))};
  }
  return {static_cast<char>(0xE0u | (unit >> 12)),
          static_cast<char>(0x80u | ((unit >> 6) & 0x3Fu)),
          static_cast<char>(0x80u | (unit & 0x3Fu))};
}

std::string to_text(const Avm1Data& data, std::uint8_t swf_version) {
  switch (data.kind) {
    case Avm1DataKind::Undefined:
      return swf_version >= 1 && swf_version <= 6 ? "" : "undefined";
    case Avm1DataKind::Null:
      return "null";
    case Avm1DataKind::Boolean:
      return data.boolean ? "true" : "false";
    case Avm1DataKind::Number:
      return number_text(data.number);
    case Avm1DataKind::String:
      return data.text;
    case Avm1DataKind::Object:
      return "[object Object]";
    case Avm1DataKind::Function:
      return "[type Function]";
  }
  return "undefined";
}

// Invariant: swf_version 0 keeps the unspecified rules, where null is 0 and undefined is NaN.
double to_number(const Avm1Data& data, std::uint8_t swf_version) {
  switch (data.kind) {
    case Avm1DataKind::Undefined:
      if (swf_version == 0 || swf_version >= 7) {
        return std::numeric_limits<double>::quiet_NaN();
      }
      return 0.0;
    case Avm1DataKind::Null:
      if (swf_version >= 7) {
        return std::numeric_limits<double>::quiet_NaN();
      }
      return 0.0;
    case Avm1DataKind::Boolean:
      return data.boolean ? 1.0 : 0.0;
    case Avm1DataKind::Number:
      return data.number;
    case Avm1DataKind::String:
      return parse_number(data.text);
    case Avm1DataKind::Object:
    case Avm1DataKind::Function:
      return std::numeric_limits<double>::quiet_NaN();
  }
  return std::numeric_limits<double>::quiet_NaN();
}

std::uint32_t to_uint32(const Avm1Data& data, std::uint8_t swf_version) {
  const double number = to_number(data, swf_version);
  if (!std::isfinite(number)) {
    return 0;
  }
  const double modulo = std::fmod(std::trunc(number), kUint32Range);
  return static_cast<std::uint32_t>(modulo < 0.0 ? modulo + kUint32Range : modulo);
}

std::size_t unit_count(std::string_view text, std::uint8_t swf_version) {
  return swf_version >= kCodePointVersion ? code_point_count(text) : text.size();
}

std::size_t unit_offset(std::string_view text, std::size_t units, std::uint8_t swf_version) {
  return swf_version >= kCodePointVersion ? byte_offset(text, units) : units;
}

}  // namespace fo4::avm1::text_ops


// --- merged from timeline_ops.cpp ---
namespace fo4::avm1::timeline_ops {

namespace {

constexpr std::uint8_t kCurrentFrame = 4;
constexpr std::uint8_t kTotalFrames = 5;

std::optional<std::uint8_t> standard_property(double number) {
  if (!(number > -1.0 && number < 14.0)) {
    return std::nullopt;
  }
  const int index = static_cast<int>(number);
  if (index == 11 || index == 12) {
    return std::nullopt;
  }
  return static_cast<std::uint8_t>(index);
}

bool is_read_only(std::uint8_t index) { return index == kCurrentFrame || index == kTotalFrames; }

Avm1RunStatus next_frame(Avm1TimelineHost& host) {
  const std::uint32_t current = host.current_frame();
  if (current < host.total_frames()) {
    host.goto_frame(current + 1);
  }
  return Avm1RunStatus::Ok;
}

Avm1RunStatus previous_frame(Avm1TimelineHost& host) {
  const std::uint32_t current = host.current_frame();
  if (current > 1) {
    host.goto_frame(current - 1);
  }
  return Avm1RunStatus::Ok;
}

Avm1RunStatus go_to_label(Avm1TimelineHost& host, const std::string& label) {
  if (const auto frame = host.frame_for_label(label)) {
    host.goto_frame(*frame);
  }
  return Avm1RunStatus::Ok;
}

Avm1RunStatus goto_frame_2(Avm1TimelineHost& host, Avm1State& state, const Avm1GotoFrame2& action,
                           std::string& message) {
  Avm1Data target;
  if (const Avm1RunStatus status = pop(state, target, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  std::string text =
      target.kind == Avm1DataKind::String ? std::move(target.text) : text_ops::to_text(target, state.swf_version);
  if (const std::size_t colon = text.find(':'); colon != std::string::npos) {
    text.erase(0, colon + 1);
  }
  const std::int64_t bias = action.scene_bias.value_or(0);
  std::int64_t frame = 0;
  const bool non_finite = target.kind == Avm1DataKind::Number && !std::isfinite(target.number);
  const double number = non_finite ? target.number : text_ops::parse_decimal(text);
  if (!std::isnan(number)) {
    const Avm1Data plain{.kind = Avm1DataKind::Number, .number = number};
    frame = static_cast<std::int32_t>(text_ops::to_uint32(plain, state.swf_version)) + bias;
  } else if (const auto label = host.frame_for_label(text)) {
    frame = static_cast<std::int64_t>(*label) + bias;
  }
  if (frame <= 0) {
    return Avm1RunStatus::Ok;
  }
  if ((action.flags & 1u) != 0) {
    host.play();
  } else {
    host.stop();
  }
  host.goto_frame(static_cast<std::uint32_t>(frame));
  return Avm1RunStatus::Ok;
}

Avm1RunStatus get_property(Avm1TimelineHost& host, Avm1State& state, std::string& message) {
  Avm1Data index;
  Avm1Data target;
  if (const Avm1RunStatus status = pop(state, index, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  if (const Avm1RunStatus status = pop(state, target, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  const auto property = standard_property(text_ops::to_number(index, state.swf_version));
  Avm1Data value = property ? host.get_property(*property) : Avm1Data{};
  if (const Avm1RunStatus status = charge_string(state, value.text.size(), message);
      status != Avm1RunStatus::Ok) {
    return status;
  }
  state.stack.push_back(std::move(value));
  return Avm1RunStatus::Ok;
}

Avm1RunStatus set_property(Avm1TimelineHost& host, Avm1State& state, std::string& message) {
  Avm1Data value;
  Avm1Data index;
  Avm1Data target;
  if (const Avm1RunStatus status = pop(state, value, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  if (const Avm1RunStatus status = pop(state, index, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  if (const Avm1RunStatus status = pop(state, target, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  const auto property = standard_property(text_ops::to_number(index, state.swf_version));
  if (property && !is_read_only(*property)) {
    host.set_property(*property, value);
  }
  return Avm1RunStatus::Ok;
}

Avm1RunStatus set_target_2(Avm1TimelineHost& host, Avm1State& state, std::string& message) {
  Avm1Data target;
  if (const Avm1RunStatus status = pop(state, target, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  std::string storage;
  host.set_target(text_ops::borrow_text(target, state.swf_version, storage));
  return Avm1RunStatus::Ok;
}

}  // namespace

Avm1RunStatus execute(Avm1Run& run, const Avm1Block& block, const Avm1Action& action,
                      std::size_t& next, std::string& message) {
  Avm1TimelineHost* host = run.state.timeline;
  if (host == nullptr) {
    return control_ops::execute(run, block, action, next, message);
  }
  switch (action.code) {
    case 0x04:
      return next_frame(*host);
    case 0x05:
      return previous_frame(*host);
    case 0x06:
      host->play();
      return Avm1RunStatus::Ok;
    case 0x07:
      host->stop();
      return Avm1RunStatus::Ok;
    case 0x20:
      return set_target_2(*host, run.state, message);
    case 0x22:
      return get_property(*host, run.state, message);
    case 0x23:
      return set_property(*host, run.state, message);
    case 0x81:
      host->goto_frame(static_cast<std::uint32_t>(std::get<Avm1Frame>(action.payload).frame) + 1u);
      return Avm1RunStatus::Ok;
    case 0x8B:
      host->set_target(std::get<Avm1Text>(action.payload).text);
      return Avm1RunStatus::Ok;
    case 0x8C:
      return go_to_label(*host, std::get<Avm1Text>(action.payload).text);
    case 0x9F:
      return goto_frame_2(*host, run.state, std::get<Avm1GotoFrame2>(action.payload), message);
    default:
      return control_ops::execute(run, block, action, next, message);
  }
}

}  // namespace fo4::avm1::timeline_ops


// --- merged from misc_ops.cpp ---
namespace fo4::avm1::misc_ops {

namespace {

constexpr double kMaxRandomBound = 2147483647.0;
constexpr std::uint32_t kRandomMask = 0x7FFFFFFFu;

void push_number(Avm1State& state, double number) {
  state.stack.push_back(Avm1Data{.kind = Avm1DataKind::Number, .number = number});
}

std::uint32_t next_random(Avm1State& state) {
  std::uint32_t value = state.random_state;
  value ^= value << 13;
  value ^= value >> 17;
  value ^= value << 5;
  state.random_state = value;
  return value & kRandomMask;
}

Avm1RunStatus random_number(Avm1State& state, std::string& message) {
  Avm1Data bound;
  if (const Avm1RunStatus status = pop(state, bound, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  const double limit = text_ops::to_number(bound, state.swf_version);
  if (!(limit >= 1.0)) {
    push_number(state, 0.0);
    return Avm1RunStatus::Ok;
  }
  const auto modulus = static_cast<std::uint32_t>(std::min(std::trunc(limit), kMaxRandomBound));
  push_number(state, static_cast<double>(next_random(state) % modulus));
  return Avm1RunStatus::Ok;
}

Avm1RunStatus get_time(Avm1State& state) {
  push_number(state, static_cast<double>(state.elapsed_ms));
  return Avm1RunStatus::Ok;
}

Avm1RunStatus target_path(Avm1State& state, std::string& message) {
  Avm1Data target;
  if (const Avm1RunStatus status = pop(state, target, message); status != Avm1RunStatus::Ok) {
    return status;
  }
  state.stack.push_back(Avm1Data{});
  return Avm1RunStatus::Ok;
}

}  // namespace

Avm1RunStatus execute(Avm1Run& run, const Avm1Block& block, const Avm1Action& action,
                      std::size_t& next, std::string& message) {
  switch (action.code) {
    case 0x30:
      return random_number(run.state, message);
    case 0x34:
      return get_time(run.state);
    case 0x45:
      return target_path(run.state, message);
    case 0x89:
      return Avm1RunStatus::Ok;
    default:
      return timeline_ops::execute(run, block, action, next, message);
  }
}

}  // namespace fo4::avm1::misc_ops

