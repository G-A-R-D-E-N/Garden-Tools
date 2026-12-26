#include "fo4/audio/pronunciation.hpp"

#include <stdexcept>
#include <unordered_set>

#include "fo4/audio/lip_file.hpp"

namespace fo4::audio {
namespace {

using namespace phoneme_slot;

const std::unordered_map<std::string_view, std::uint32_t>& arpabet() {
  static const std::unordered_map<std::string_view, std::uint32_t> table{
      {"IY", IY}, {"IH", IH}, {"EH", Eh}, {"EY", EY}, {"AE", AE}, {"AA", AA}, {"AW", AW}, {"AY", AY},
      {"AH", AH}, {"AO", AO}, {"OY", OY}, {"OW", OW}, {"UH", UH}, {"UW", UW}, {"ER", ER}, {"AX", AX},
      {"S", S},   {"SH", SH}, {"Z", Z},   {"ZH", ZH}, {"F", F},   {"TH", Th}, {"V", V},   {"DH", DH},
      {"M", M},   {"N", N},   {"NG", NG}, {"L", L},   {"R", R},   {"W", W},   {"Y", Y},   {"HH", HH},
      {"B", B},   {"D", D},   {"JH", JH}, {"G", G},   {"P", P},   {"T", T},   {"K", K},   {"CH", CH},
  };
  return table;
}

std::unordered_set<std::string> dialogue_words(std::string_view dialogue) {
  std::unordered_set<std::string> words{"zero", "one", "two", "three", "four", "five", "six", "seven", "eight", "nine"};
  std::string word;
  const auto flush = [&] {
    const auto first = word.find_first_not_of('\'');
    if (first != std::string::npos) {
      words.insert(word);
      words.insert(word.substr(first, word.find_last_not_of('\'') - first + 1));
    }
    word.clear();
  };
  for (const char c : normalize_dialogue_text(dialogue)) {
    if ((c >= 'a' && c <= 'z') || c == '\'') {
      word.push_back(c);
    } else {
      flush();
    }
  }
  flush();
  return words;
}

std::string_view take_token(std::string_view& line) {
  const auto first = line.find_first_not_of(" \t\r");
  if (first == std::string_view::npos) {
    line = {};
    return {};
  }
  line.remove_prefix(first);
  const auto end = line.find_first_of(" \t\r");
  const auto token = line.substr(0, end);
  line.remove_prefix(token.size());
  return token;
}

bool read_phonemes(std::string_view line, std::vector<std::uint32_t>& out) {
  for (auto token = take_token(line); !token.empty() && token.front() != '#'; token = take_token(line)) {
    const bool stressed = token.back() >= '0' && token.back() <= '2';
    const bool schwa = token == "AH0";
    if (stressed)
      token.remove_suffix(1);
    const auto found = arpabet().find(token);
    if (found == arpabet().end())
      return false;
    out.push_back(schwa ? AX : found->second);
  }
  return !out.empty();
}

}  // namespace

Pronunciations Pronunciations::read(std::string_view dictionary, std::string_view dialogue) {
  const auto wanted = dialogue_words(dialogue);
  Pronunciations out;
  std::size_t entries = 0;
  bool content = false;
  std::size_t at = 0;
  while (at < dictionary.size()) {
    auto end = dictionary.find('\n', at);
    if (end == std::string_view::npos)
      end = dictionary.size();
    std::string_view line = dictionary.substr(at, end - at);
    at = end + 1;
    // "# " is a comment; CMUdict also has words that start with '#'.
    if (line.starts_with(";;;") || line == "#" || line.starts_with("# ") || line.starts_with("#\r"))
      continue;
    const std::string word = normalize_dialogue_text(take_token(line));
    if (word.empty())
      continue;
    content = true;
    std::vector<std::uint32_t> slots;
    if (!read_phonemes(line, slots))
      continue;
    ++entries;
    if (wanted.contains(word))
      out.words_.emplace(word, std::move(slots));
  }
  if (content && entries == 0) {
    throw std::invalid_argument("not a CMUdict-format pronunciation dictionary (word PH1 PH2 ...)");
  }
  return out;
}

const std::vector<std::uint32_t>* Pronunciations::find(std::string_view word) const {
  const auto found = words_.find(std::string(word));
  return found == words_.end() ? nullptr : &found->second;
}

}  // namespace fo4::audio
