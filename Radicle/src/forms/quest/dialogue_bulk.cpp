#include "fo4/forms/dialogue.hpp"

#include "fo4/text/encoding.hpp"

#include <utility>

namespace fo4::forms {
namespace {

constexpr std::size_t k_max_responses = 255;
constexpr std::size_t k_max_chars = 4000;

bool blank(char ch) { return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r'; }

std::string trimmed(std::string_view text) {
  std::size_t begin = 0;
  std::size_t end = text.size();
  while (begin < end && blank(text[begin])) ++begin;
  while (end > begin && blank(text[end - 1])) --end;
  return std::string(text.substr(begin, end - begin));
}

DialogueBulkResult refuse(DialogueAuthorStatus status, std::string message) {
  DialogueBulkResult result;
  result.status = status;
  result.message = std::move(message);
  return result;
}

}  // namespace

std::vector<std::string> split_response_line(std::string_view line, std::size_t limit) {
  std::vector<std::string> out;
  if (limit == 0) return out;
  const std::string whole = trimmed(line);
  std::string_view rest = whole;
  while (!rest.empty()) {
    if (rest.size() <= limit) {
      out.emplace_back(rest);
      break;
    }
    std::size_t cut = std::string::npos;
    for (std::size_t at = limit; at > 0; --at) {
      const char ch = rest[at - 1];
      if (ch == '.' || ch == '!' || ch == '?') {
        cut = at;
        break;
      }
    }
    if (cut == std::string::npos) {
      for (std::size_t at = limit; at > 0; --at) {
        if (rest[at - 1] == ' ') {
          cut = at;
          break;
        }
      }
    }
    if (cut == std::string::npos) cut = limit;
    auto segment = trimmed(rest.substr(0, cut));
    if (!segment.empty()) out.push_back(std::move(segment));
    std::size_t start = cut;
    while (start < rest.size() && blank(rest[start])) ++start;
    rest.remove_prefix(start);
  }
  return out;
}

DialogueBulkResult stage_dialogue_topic_bulk(Plugin& staged, const FormKey& quest, const DialogueBulkSpec& spec) {
  if (spec.lines.empty()) return refuse(DialogueAuthorStatus::invalid_argument, "lines must be a non-empty array of strings");
  if (spec.max_chars == 0 || spec.max_chars > k_max_chars) {
    return refuse(DialogueAuthorStatus::invalid_argument, "maxChars must be between 1 and 4000");
  }
  std::vector<std::vector<std::string>> segments;
  segments.reserve(spec.lines.size());
  for (const auto& line : spec.lines) {
    const auto stored = text::utf8_to_windows1252(line);
    if (!stored) {
      return refuse(DialogueAuthorStatus::invalid_argument, "a line has characters that Windows-1252 cannot hold");
    }
    auto parts = split_response_line(*stored, spec.max_chars);
    if (parts.empty()) return refuse(DialogueAuthorStatus::invalid_argument, "a line is empty once trimmed");
    if (parts.size() > k_max_responses) {
      return refuse(DialogueAuthorStatus::invalid_argument, "a line needs more than 255 responses; raise maxChars");
    }
    for (auto& part : parts) part = text::windows1252_to_utf8(part);
    segments.push_back(std::move(parts));
  }

  const auto topic = create_dialogue_topic(staged, quest, spec.topic);
  if (topic.status != DialogueAuthorStatus::ok) return refuse(topic.status, "the topic could not be created");
  DialogueBulkResult result;
  result.topic = topic.key;
  for (auto& parts : segments) {
    DialogueInfoSpec info;
    for (std::size_t index = 0; index < parts.size(); ++index) {
      DialogueResponseSpec response;
      response.text = parts[index];
      response.number = static_cast<std::uint8_t>(index + 1);
      info.responses.push_back(std::move(response));
    }
    const auto created = create_dialogue_info(staged, topic.key, info);
    if (created.status != DialogueAuthorStatus::ok) return refuse(created.status, "an INFO could not be created");
    result.infos.push_back(created.key);
    result.responses.push_back(std::move(parts));
  }
  result.status = DialogueAuthorStatus::ok;
  return result;
}

DialogueBulkResult create_dialogue_topic_bulk(Plugin& plugin, const FormKey& quest, const DialogueBulkSpec& spec) {
  auto staged = plugin;
  auto result = stage_dialogue_topic_bulk(staged, quest, spec);
  if (result.status == DialogueAuthorStatus::ok) plugin = std::move(staged);
  return result;
}

}  // namespace fo4::forms
