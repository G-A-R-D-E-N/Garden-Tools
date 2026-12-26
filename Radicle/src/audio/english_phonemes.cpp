#include "fo4/audio/lip_file.hpp"

#include <array>
#include <cstddef>
#include <string>
#include <unordered_map>

#include "fo4/audio/pronunciation.hpp"

namespace fo4::audio {
namespace {

using namespace phoneme_slot;
using Slots = std::vector<std::uint32_t>;

bool is_vowel_letter(char c) { return c == 'a' || c == 'e' || c == 'i' || c == 'o' || c == 'u'; }
bool is_consonant_letter(char c) { return c >= 'a' && c <= 'z' && !is_vowel_letter(c); }
bool is_letter(char c) { return c >= 'a' && c <= 'z'; }

const std::unordered_map<std::string_view, Slots>& exceptions() {
  static const std::unordered_map<std::string_view, Slots> table{
      {"the", {DH, AX}},        {"a", {AX}},           {"of", {AX, V}},         {"to", {T, UW}},
      {"you", {Y, UW}},         {"your", {Y, AO, R}},  {"are", {AA, R}},        {"was", {W, AA, Z}},
      {"were", {W, ER}},        {"have", {HH, AE, V}}, {"one", {W, AH, N}},     {"two", {T, UW}},
      {"said", {S, Eh, D}},     {"says", {S, Eh, Z}},  {"do", {D, UW}},         {"does", {D, AH, Z}},
      {"who", {HH, UW}},        {"what", {W, AH, T}},  {"there", {DH, Eh, R}},  {"their", {DH, Eh, R}},
      {"where", {W, Eh, R}},    {"here", {HH, IH, R}}, {"been", {B, IH, N}},    {"come", {K, AH, M}},
      {"some", {S, AH, M}},     {"love", {L, AH, V}},  {"give", {G, IH, V}},    {"live", {L, IH, V}},
      {"move", {M, UW, V}},     {"done", {D, AH, N}},  {"gone", {G, AO, N}},    {"from", {F, R, AH, M}},
      {"they", {DH, EY}},       {"them", {DH, Eh, M}}, {"this", {DH, IH, S}},   {"that", {DH, AE, T}},
      {"these", {DH, IY, Z}},   {"those", {DH, OW, Z}}, {"then", {DH, Eh, N}},  {"than", {DH, AE, N}},
      {"with", {W, IH, DH}},    {"though", {DH, OW}},  {"i", {AY}},             {"im", {AY, M}},
      {"hi", {HH, AY}},         {"my", {M, AY}},       {"by", {B, AY}},         {"why", {W, AY}},
      {"would", {W, UH, D}},    {"could", {K, UH, D}}, {"should", {SH, UH, D}}, {"people", {P, IY, P, AX, L}},
      {"zero", {Z, IY, R, OW}}, {"three", {Th, R, IY}}, {"four", {F, AO, R}},
      {"five", {F, AY, V}},     {"six", {S, IH, K, S}}, {"seven", {S, Eh, V, AX, N}}, {"eight", {EY, T}},
      {"nine", {N, AY, N}},
      {"about", {AX, B, AW, T}},         {"again", {AX, G, Eh, N}},        {"against", {AX, G, Eh, N, S, T}},
      {"another", {AX, N, AH, DH, ER}},  {"any", {Eh, N, IY}},             {"around", {AX, R, AW, N, D}},
      {"away", {AX, W, EY}},             {"because", {B, IH, K, AH, Z}},   {"blood", {B, L, AH, D}},
      {"book", {B, UH, K}},              {"both", {B, OW, Th}},            {"break", {B, R, EY, K}},
      {"brother", {B, R, AH, DH, ER}},   {"brown", {B, R, AW, N}},         {"child", {CH, AY, L, D}},
      {"cold", {K, OW, L, D}},           {"country", {K, AH, N, T, R, IY}}, {"dead", {D, Eh, D}},
      {"door", {D, AO, R}},              {"down", {D, AW, N}},             {"early", {ER, L, IY}},
      {"earth", {ER, Th}},               {"enough", {IH, N, AH, F}},       {"even", {IY, V, AX, N}},
      {"ever", {Eh, V, ER}},             {"every", {Eh, V, R, IY}},        {"eye", {AY}},
      {"father", {F, AA, DH, ER}},       {"find", {F, AY, N, D}},          {"floor", {F, L, AO, R}},
      {"friend", {F, R, Eh, N, D}},      {"good", {G, UH, D}},             {"great", {G, R, EY, T}},
      {"head", {HH, Eh, D}},             {"heard", {HH, ER, D}},           {"hold", {HH, OW, L, D}},
      {"how", {HH, AW}},                 {"kind", {K, AY, N, D}},          {"laugh", {L, AE, F}},
      {"learn", {L, ER, N}},             {"look", {L, UH, K}},             {"lose", {L, UW, Z}},
      {"many", {M, Eh, N, IY}},          {"mind", {M, AY, N, D}},          {"money", {M, AH, N, IY}},
      {"most", {M, OW, S, T}},           {"mother", {M, AH, DH, ER}},      {"never", {N, Eh, V, ER}},
      {"nothing", {N, AH, Th, IH, NG}},  {"now", {N, AW}},                 {"old", {OW, L, D}},
      {"once", {W, AH, N, S}},           {"only", {OW, N, L, IY}},         {"open", {OW, P, AX, N}},
      {"other", {AH, DH, ER}},           {"over", {OW, V, ER}},            {"pull", {P, UH, L}},
      {"put", {P, UH, T}},               {"ready", {R, Eh, D, IY}},        {"something", {S, AH, M, Th, IH, NG}},
      {"sure", {SH, UH, R}},             {"thought", {Th, AO, T}},         {"through", {Th, R, UW}},
      {"told", {T, OW, L, D}},           {"took", {T, UH, K}},             {"tough", {T, AH, F}},
      {"town", {T, AW, N}},              {"very", {V, Eh, R, IY}},         {"want", {W, AA, N, T}},
      {"water", {W, AO, T, ER}},         {"whole", {HH, OW, L}},           {"whose", {HH, UW, Z}},
      {"word", {W, ER, D}},              {"work", {W, ER, K}},             {"world", {W, ER, L, D}},
      {"worse", {W, ER, S}},             {"young", {Y, AH, NG}},
      {"can't", {K, AE, N, T}},          {"cant", {K, AE, N, T}},          {"didn't", {D, IH, D, AX, N, T}},
      {"doesn't", {D, AH, Z, AX, N, T}}, {"don't", {D, OW, N, T}},         {"dont", {D, OW, N, T}},
      {"he'll", {HH, IY, L}},            {"i'll", {AY, L}},                {"i've", {AY, V}},
      {"isn't", {IH, Z, AX, N, T}},      {"she'll", {SH, IY, L}},          {"they're", {DH, Eh, R}},
      {"we'll", {W, IY, L}},             {"we're", {W, IY, R}},            {"we've", {W, IY, V}},
      {"won't", {W, OW, N, T}},          {"you're", {Y, AO, R}},
  };
  return table;
}

constexpr std::array<std::string_view, 10> k_digit_words{"zero", "one", "two",   "three", "four",
                                                         "five", "six", "seven", "eight", "nine"};

void spell_word(std::string_view w, Slots& out) {
  const auto found = exceptions().find(w);
  if (found != exceptions().end()) {
    out.insert(out.end(), found->second.begin(), found->second.end());
    return;
  }
  const std::size_t n = w.size();
  const auto at = [&](std::size_t k) { return k < n ? w[k] : '\0'; };
  const auto has = [&](std::size_t k, std::string_view part) { return k <= n && w.compare(k, part.size(), part) == 0; };
  const auto soft = [&](char c) { return c == 'e' || c == 'i' || c == 'y'; };

  std::size_t i = 0;
  while (i < n) {
    const char c = w[i];
    const char prev = i > 0 ? w[i - 1] : '\0';
    const auto emit = [&](Slots ph, std::size_t length) {
      out.insert(out.end(), ph.begin(), ph.end());
      i += length;
    };

    if (has(i, "tion")) { emit({SH, AX, N}, 4); continue; }
    if (has(i, "sion")) { emit({ZH, AX, N}, 4); continue; }
    if (has(i, "ture") && i + 4 == n) { emit({CH, ER}, 4); continue; }
    if (has(i, "tch")) { emit({CH}, 3); continue; }
    if (has(i, "dge")) { emit({JH}, 3); continue; }
    if (has(i, "igh")) { emit({AY}, 3); continue; }
    if (has(i, "eau")) { emit({OW}, 3); continue; }
    if (has(i, "le") && i + 2 == n && i >= 2 && is_consonant_letter(prev)) { emit({AX, L}, 2); continue; }
    if (has(i, "th")) { emit({Th}, 2); continue; }
    if (has(i, "sh")) { emit({SH}, 2); continue; }
    if (has(i, "ch")) { emit({CH}, 2); continue; }
    if (has(i, "ph")) { emit({F}, 2); continue; }
    if (has(i, "wh")) { emit({W}, 2); continue; }
    if (has(i, "ck")) { emit({K}, 2); continue; }
    if (has(i, "ng")) { emit({NG}, 2); continue; }
    if (has(i, "nk")) { emit({NG, K}, 2); continue; }
    if (has(i, "qu")) { emit({K, W}, 2); continue; }
    if (has(i, "gh")) { if (i == 0) emit({G}, 2); else i += 2; continue; }
    if (i == 0 && (has(i, "kn") || has(i, "gn"))) { emit({N}, 2); continue; }
    if (i == 0 && has(i, "wr")) { emit({R}, 2); continue; }
    if (has(i, "mb") && i + 2 == n) { emit({M}, 2); continue; }
    if (has(i, "ee") || has(i, "ea") || has(i, "ie")) { emit({IY}, 2); continue; }
    if (has(i, "oo") || has(i, "ue") || has(i, "ew")) { emit({UW}, 2); continue; }
    if (has(i, "ou")) { emit({AW}, 2); continue; }
    if (has(i, "oi") || has(i, "oy")) { emit({OY}, 2); continue; }
    if (has(i, "ai") || has(i, "ay") || has(i, "ei")) { emit({EY}, 2); continue; }
    if (has(i, "au") || has(i, "aw")) { emit({AO}, 2); continue; }
    if (has(i, "oa") || has(i, "ow")) { emit({OW}, 2); continue; }
    if (has(i, "ar")) { emit({AA, R}, 2); continue; }
    if (has(i, "or")) { emit({AO, R}, 2); continue; }
    if (has(i, "er") || has(i, "ir") || has(i, "ur")) { emit({ER}, 2); continue; }
    if (is_consonant_letter(c) && c == at(i + 1)) { ++i; continue; }

    const bool magic = is_vowel_letter(c) && is_consonant_letter(at(i + 1)) && at(i + 2) == 'e' && i + 3 == n;
    switch (c) {
      case 'a': emit({magic ? EY : AE}, 1); break;
      case 'i': emit({magic ? AY : IH}, 1); break;
      case 'o': emit({magic || i + 1 == n ? OW : AA}, 1); break;
      case 'u': emit({magic ? UW : AH}, 1); break;
      case 'e': {
        const bool silent = i + 1 == n && is_consonant_letter(prev) &&
                            (n >= 4 || (n == 3 && is_vowel_letter(w[0])));
        if (silent) ++i; else emit({i + 1 == n ? IY : Eh}, 1);
        break;
      }
      case 'y':
        if (i == 0) emit({Y}, 1);
        else if (i + 1 == n) emit({n == 2 ? AY : IY}, 1);
        else emit({IH}, 1);
        break;
      case 'c': emit({soft(at(i + 1)) ? S : K}, 1); break;
      case 'g': emit({soft(at(i + 1)) ? JH : G}, 1); break;
      case 's': emit({is_vowel_letter(prev) && (i + 1 == n || is_vowel_letter(at(i + 1))) ? Z : S}, 1); break;
      case 'x': emit({K, S}, 1); break;
      case 'h': emit({HH}, 1); break;
      case 'j': emit({JH}, 1); break;
      case 'q': emit({K}, 1); break;
      case 'v': emit({V}, 1); break;
      case 'w': emit({W}, 1); break;
      case 'z': emit({Z}, 1); break;
      case 'f': emit({F}, 1); break;
      case 'b': emit({B}, 1); break;
      case 'd': emit({D}, 1); break;
      case 'k': emit({K}, 1); break;
      case 'l': emit({L}, 1); break;
      case 'm': emit({M}, 1); break;
      case 'n': emit({N}, 1); break;
      case 'p': emit({P}, 1); break;
      case 'r': emit({R}, 1); break;
      case 't': emit({T}, 1); break;
      default: ++i; break;
    }
  }
}

}  // namespace

std::string normalize_dialogue_text(std::string_view text) {
  std::string out;
  out.reserve(text.size());
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char raw = text[i];
    if (text.substr(i, 3) == "\xE2\x80\x98" || text.substr(i, 3) == "\xE2\x80\x99") {
      out.push_back('\'');
      i += 2;
    } else {
      out.push_back(raw >= 'A' && raw <= 'Z' ? static_cast<char>(raw - 'A' + 'a') : raw);
    }
  }
  return out;
}

void append_english_word(std::string_view word, std::vector<std::uint32_t>& out,
                         const Pronunciations* pronunciations) {
  const auto first = word.find_first_not_of('\'');
  if (first == std::string_view::npos) return;
  std::string_view trimmed = word.substr(first, word.find_last_not_of('\'') - first + 1);
  if (trimmed.size() == 1 && trimmed[0] >= '0' && trimmed[0] <= '9') {
    trimmed = k_digit_words[static_cast<std::size_t>(trimmed[0] - '0')];
    word = trimmed;
  }
  if (pronunciations != nullptr) {
    const Slots* known = pronunciations->find(word);
    if (known == nullptr) known = pronunciations->find(trimmed);
    if (known != nullptr) {
      out.insert(out.end(), known->begin(), known->end());
      return;
    }
  }
  if (exceptions().contains(trimmed)) {
    spell_word(trimmed, out);
    return;
  }
  std::string letters;
  for (const char c : trimmed) {
    if (c != '\'') letters.push_back(c);
  }
  spell_word(letters, out);
}

std::vector<std::uint32_t> english_phoneme_slots(std::string_view text, const Pronunciations* pronunciations) {
  Slots out;
  std::string word;
  const auto flush = [&] {
    if (!word.empty()) append_english_word(word, out, pronunciations);
    word.clear();
  };
  for (const char c : normalize_dialogue_text(text)) {
    if (is_letter(c) || c == '\'') {
      word.push_back(c);
    } else if (c >= '0' && c <= '9') {
      flush();
      append_english_word(std::string_view(&c, 1), out, pronunciations);
    } else {
      flush();
    }
  }
  flush();
  return out;
}

}  // namespace fo4::audio
