#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

namespace fo4::audio {

namespace phoneme_slot {
inline constexpr std::uint32_t IY = 0, IH = 1, Eh = 2, EY = 3, AE = 4, AA = 5, AW = 6, AY = 7, AH = 8, AO = 9, OY = 10;
inline constexpr std::uint32_t OW = 11, UH = 12, UW = 13, ER = 14, AX = 15, S = 16, SH = 17, Z = 18, ZH = 19, F = 20;
inline constexpr std::uint32_t Th = 21, V = 22, DH = 23, M = 24, N = 25, NG = 26, L = 27, R = 28, W = 29, Y = 30;
inline constexpr std::uint32_t HH = 31, B = 32, D = 33, JH = 34, G = 35, P = 36, T = 37, K = 38, CH = 39, SIL = 40;
}  // namespace phoneme_slot

void append_english_word(std::string_view word, std::vector<std::uint32_t>& out);

std::vector<std::uint32_t> english_phoneme_slots(std::string_view text);

}  // namespace fo4::audio
