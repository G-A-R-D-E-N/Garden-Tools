#include "fo4/audio/voice_library.hpp"

#include <algorithm>
#include <cstdio>
#include <map>
#include <stdexcept>
#include <tuple>
#include <unordered_map>
#include <vector>

#include <nlohmann/json.hpp>

#include "fo4/audio/voice_path.hpp"

namespace fo4::audio {
namespace {

constexpr std::size_t k_default_page = 200;

struct Query {
  std::string plugin;
  std::string voice_type;
  std::string search;
  std::size_t offset{0};
  std::size_t limit{k_default_page};
};

struct Row {
  VoicePath voice;
  std::string path;
  std::uint64_t size{0};
  bool archived{false};
  const std::string* text{nullptr};
};

std::string lowered(std::string_view text) {
  std::string out(text);
  for (char& c : out) {
    if (c >= 'A' && c <= 'Z')
      c = static_cast<char>(c - 'A' + 'a');
  }
  return out;
}

Query parse_query(std::string_view json) {
  const auto root = nlohmann::json::parse(json, nullptr, false);
  if (!root.is_object())
    throw std::invalid_argument("voice query must be a JSON object");
  Query query;
  for (const auto& [key, value] : root.items()) {
    if ((key == "plugin" || key == "voiceType" || key == "search") && value.is_string()) {
      std::string& target = key == "plugin" ? query.plugin : key == "voiceType" ? query.voice_type : query.search;
      target = lowered(value.get<std::string>());
    } else if ((key == "offset" || key == "limit") && value.is_number_unsigned()) {
      (key == "offset" ? query.offset : query.limit) = value.get<std::size_t>();
    } else {
      throw std::invalid_argument("invalid voice query field: " + key);
    }
  }
  query.limit = std::min(query.limit, k_voice_page_limit);
  return query;
}

// parse_voice_path knows the shipped fuz layout; loose xwm and wav replacements share it.
std::optional<VoicePath> parse_audio_path(const std::string& path) {
  const auto dot = path.find_last_of('.');
  if (dot == std::string::npos)
    return std::nullopt;
  const std::string extension = lowered(std::string_view(path).substr(dot + 1));
  if (extension != "fuz" && extension != "xwm" && extension != "wav")
    return std::nullopt;
  auto voice = parse_voice_path(path.substr(0, dot + 1) + "fuz");
  if (voice)
    voice->extension = extension;
  return voice;
}

nlohmann::json counts(const std::map<std::string, std::pair<std::string, std::size_t>>& values) {
  auto out = nlohmann::json::array();
  for (const auto& [key, value] : values)
    out.push_back({{"name", value.first}, {"count", value.second}});
  return out;
}

void count(std::map<std::string, std::pair<std::string, std::size_t>>& values, const std::string& name) {
  auto& slot = values[lowered(name)];
  if (slot.second == 0)
    slot.first = name;
  ++slot.second;
}

}  // namespace

std::string voice_line_key(std::string_view plugin, std::uint32_t form_id, std::uint32_t response) {
  char suffix[24]{};
  std::snprintf(suffix, sizeof suffix, "|%06X|%u", static_cast<unsigned>(form_id & 0x00FFFFFFu),
                static_cast<unsigned>(response));
  return lowered(plugin) + suffix;
}

std::string list_voice_files_json(const archive::AssetResolver& assets, std::string_view query_json,
                                  std::string_view lines_json) {
  const Query query = parse_query(query_json);
  std::unordered_map<std::string, std::string> lines;
  if (!lines_json.empty()) {
    const auto root = nlohmann::json::parse(lines_json, nullptr, false);
    if (!root.is_object())
      throw std::invalid_argument("voice lines must be a JSON object");
    for (const auto& [key, value] : root.items()) {
      if (!value.is_string())
        throw std::invalid_argument("voice line subtitle must be a string");
      lines.emplace(key, value.get<std::string>());
    }
  }
  const auto listing = assets.list_report("sound/voice", "", false);

  std::map<std::string, std::pair<std::string, std::size_t>> plugins;
  std::map<std::string, std::pair<std::string, std::size_t>> voice_types;
  std::vector<Row> rows;
  for (const auto& entry : listing.entries) {
    auto voice = parse_audio_path(entry.path);
    if (!voice)
      continue;
    count(plugins, voice->plugin);
    if (!query.plugin.empty() && lowered(voice->plugin) != query.plugin)
      continue;
    count(voice_types, voice->voice_type);
    if (!query.voice_type.empty() && lowered(voice->voice_type) != query.voice_type)
      continue;
    const std::string* text = nullptr;
    if (voice->info_form_id && voice->response_index) {
      const auto line = lines.find(voice_line_key(voice->plugin, *voice->info_form_id, *voice->response_index));
      if (line != lines.end())
        text = &line->second;
    }
    if (!query.search.empty() && lowered(entry.path).find(query.search) == std::string::npos &&
        (text == nullptr || lowered(*text).find(query.search) == std::string::npos)) {
      continue;
    }
    rows.push_back(
        {std::move(*voice), entry.path, entry.size, entry.location.origin == archive::AssetOrigin::archive, text});
  }
  std::sort(rows.begin(), rows.end(), [](const Row& a, const Row& b) { return a.path < b.path; });

  auto page = nlohmann::json::array();
  for (std::size_t i = query.offset; i < rows.size() && page.size() < query.limit; ++i) {
    const Row& row = rows[i];
    nlohmann::json item{{"path", row.path},
                        {"plugin", row.voice.plugin},
                        {"voiceType", row.voice.voice_type},
                        {"language", row.voice.language},
                        {"formId", nullptr},
                        {"response", nullptr},
                        {"size", row.size},
                        {"archive", row.archived},
                        {"text", nullptr}};
    if (row.text != nullptr)
      item["text"] = *row.text;
    if (row.voice.info_form_id) {
      char text[9]{};
      std::snprintf(text, sizeof text, "%08X", static_cast<unsigned>(*row.voice.info_form_id));
      item["formId"] = text;
    }
    if (row.voice.response_index)
      item["response"] = *row.voice.response_index;
    page.push_back(std::move(item));
  }
  const nlohmann::json result{{"total", rows.size()},
                              {"offset", query.offset},
                              {"rows", std::move(page)},
                              {"plugins", counts(plugins)},
                              {"voiceTypes", counts(voice_types)},
                              {"namelessArchives", listing.nameless_archives.size()}};
  return result.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace);
}

}  // namespace fo4::audio
