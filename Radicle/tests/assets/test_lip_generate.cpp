#include "fo4/audio/english_phonemes.hpp"
#include "fo4/audio/lip_file.hpp"
#include "fo4/audio/lip_generate.hpp"
#include "fo4/audio/lip_morph.hpp"

#include <gtest/gtest.h>

#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

using fo4::audio::LipAnimation;
using fo4::audio::english_phoneme_slots;
using fo4::audio::generate_lip;
using fo4::audio::lip_phoneme_name;
using fo4::audio::parse_lip;
using fo4::audio::write_lip;
namespace slot = fo4::audio::phoneme_slot;

namespace {

constexpr std::uint32_t k_rate = 16000;
constexpr double k_pi = 3.14159265358979323846;

struct Burst {
  double start;
  double end;
};

std::string spell(std::string_view text) {
  std::string out;
  for (const auto id : english_phoneme_slots(text)) {
    if (!out.empty()) out += ' ';
    out += lip_phoneme_name(id);
  }
  return out;
}

std::vector<float> make_signal(double seconds, const std::vector<Burst>& bursts, float amplitude = 0.5f) {
  std::vector<float> signal(static_cast<std::size_t>(seconds * k_rate), 0.0f);
  for (const auto& burst : bursts) {
    for (auto i = static_cast<std::size_t>(burst.start * k_rate); i < static_cast<std::size_t>(burst.end * k_rate); ++i) {
      signal[i] = amplitude * static_cast<float>(std::sin(2.0 * k_pi * 220.0 * static_cast<double>(i) / k_rate));
    }
  }
  return signal;
}

void put_u16(std::vector<std::byte>& out, std::uint32_t value) {
  out.push_back(static_cast<std::byte>(value & 0xFFu));
  out.push_back(static_cast<std::byte>((value >> 8u) & 0xFFu));
}

void put_u32(std::vector<std::byte>& out, std::uint32_t value) {
  put_u16(out, value & 0xFFFFu);
  put_u16(out, value >> 16u);
}

void put_tag(std::vector<std::byte>& out, const char* tag) {
  for (int i = 0; i < 4; ++i) out.push_back(static_cast<std::byte>(tag[i]));
}

std::vector<std::byte> wav_file(const std::vector<std::byte>& data, std::uint16_t channels, std::uint16_t bits) {
  std::vector<std::byte> out;
  put_tag(out, "RIFF");
  put_u32(out, static_cast<std::uint32_t>(36 + data.size()));
  put_tag(out, "WAVE");
  put_tag(out, "fmt ");
  put_u32(out, 16);
  put_u16(out, 1);
  put_u16(out, channels);
  put_u32(out, k_rate);
  put_u32(out, k_rate * channels * bits / 8);
  put_u16(out, channels * bits / 8);
  put_u16(out, bits);
  put_tag(out, "data");
  put_u32(out, static_cast<std::uint32_t>(data.size()));
  out.insert(out.end(), data.begin(), data.end());
  return out;
}

std::vector<std::byte> wav16(const std::vector<float>& signal, bool stereo_right_only = false) {
  std::vector<std::byte> data;
  for (const float sample : signal) {
    const auto value = static_cast<std::uint32_t>(static_cast<std::int16_t>(sample * 32767.0f)) & 0xFFFFu;
    if (stereo_right_only) put_u16(data, 0);
    put_u16(data, value);
  }
  return wav_file(data, stereo_right_only ? 2 : 1, 16);
}

std::vector<std::byte> wav8(const std::vector<float>& signal) {
  std::vector<std::byte> data;
  for (const float sample : signal) data.push_back(static_cast<std::byte>(static_cast<int>(std::lround(128.0f + sample * 127.0f))));
  return wav_file(data, 1, 8);
}

const std::vector<Burst> k_two_bursts{{0.2, 0.8}, {1.4, 2.0}};

bool in_a_burst(double t, const std::vector<Burst>& bursts) {
  for (const auto& burst : bursts) {
    if (t >= burst.start - 1e-9 && t < burst.end) return true;
  }
  return false;
}

bool near_an_edge(double t, const std::vector<Burst>& bursts) {
  for (const auto& burst : bursts) {
    if (std::abs(t - burst.start) < 1e-6 || std::abs(t - burst.end) < 1e-6) return true;
  }
  return false;
}

bool any_phoneme(const LipAnimation& lip, std::uint32_t frame) {
  for (std::uint32_t id = 0; id < lip.phoneme_count; ++id) {
    if (id != slot::SIL && lip.weight(frame, id) != 0.0f) return true;
  }
  return false;
}

}  // namespace

TEST(LipGenerateG2p, SpellsCommonWordsWithTheRuleTable) {
  EXPECT_EQ(spell("hello"), "HH Eh L OW");
  EXPECT_EQ(spell("cat"), "K AE T");
  EXPECT_EQ(spell("ship"), "SH IH P");
  EXPECT_EQ(spell("make"), "M EY K");
  EXPECT_EQ(spell("night"), "N AY T");
  EXPECT_EQ(spell("phone"), "F OW N");
  EXPECT_EQ(spell("table"), "T AE B AX L");
  EXPECT_EQ(spell("well"), "W Eh L");
}

TEST(LipGenerateG2p, UsesTheExceptionTableForFunctionWords) {
  EXPECT_EQ(spell("the quick"), "DH AX K W IH K");
  EXPECT_EQ(spell("you are"), "Y UW AA R");
}

TEST(LipGenerateG2p, IgnoresCaseAndPunctuationAndSpeaksDigitsOneByOne) {
  EXPECT_EQ(spell("Hello, World!"), "HH Eh L OW W AO R L D");
  EXPECT_EQ(spell("it's 42"), "IH T S F AO R T UW");
  EXPECT_TRUE(english_phoneme_slots("").empty());
  EXPECT_TRUE(english_phoneme_slots("... -- ?!").empty());
}

TEST(LipGenerateG2p, SlotConstantsMatchTheLipPhonemeOrder) {
  EXPECT_EQ(lip_phoneme_name(slot::IY), "IY");
  EXPECT_EQ(lip_phoneme_name(slot::AX), "AX");
  EXPECT_EQ(lip_phoneme_name(slot::S), "S");
  EXPECT_EQ(lip_phoneme_name(slot::Th), "Th");
  EXPECT_EQ(lip_phoneme_name(slot::DH), "DH");
  EXPECT_EQ(lip_phoneme_name(slot::HH), "HH");
  EXPECT_EQ(lip_phoneme_name(slot::JH), "JH");
  EXPECT_EQ(lip_phoneme_name(slot::CH), "CH");
  EXPECT_EQ(lip_phoneme_name(slot::SIL), "SIL");
}

TEST(LipGenerate, PlacesPhonemesInsideTheToneBurstsAndSilenceBetween) {
  const auto result = generate_lip(wav16(make_signal(2.25, k_two_bursts)), "hello world");
  ASSERT_TRUE(result.has_value()) << result.error();
  const LipAnimation& lip = *result;
  EXPECT_EQ(lip.frame_count, 68u);
  EXPECT_EQ(lip.phoneme_count, fo4::audio::k_lip_phoneme_count);
  EXPECT_EQ(lip.modifier_count, fo4::audio::k_lip_modifier_count);

  std::size_t voiced_frames = 0;
  for (std::uint32_t frame = 0; frame < lip.frame_count; ++frame) {
    const double t = static_cast<double>(frame) / fo4::audio::k_lip_frames_per_second;
    if (any_phoneme(lip, frame)) {
      EXPECT_TRUE(in_a_burst(t, k_two_bursts)) << "phoneme weight outside a burst at frame " << frame;
      EXPECT_EQ(lip.weight(frame, slot::SIL), 0.0f) << frame;
      ++voiced_frames;
    }
    if (!in_a_burst(t, k_two_bursts) && !near_an_edge(t, k_two_bursts)) {
      EXPECT_EQ(lip.weight(frame, slot::SIL), 1.0f) << frame;
    }
  }
  EXPECT_GT(voiced_frames, 10u);
}

TEST(LipGenerate, SpreadsThePhonemesInOrderAcrossTheBursts) {
  const auto result = generate_lip(wav16(make_signal(2.25, k_two_bursts)), "hello world");
  ASSERT_TRUE(result.has_value()) << result.error();
  const LipAnimation& lip = *result;
  const auto first_peak = [&](std::uint32_t id) {
    for (std::uint32_t frame = 0; frame < lip.frame_count; ++frame) {
      if (lip.weight(frame, id) == 1.0f) return static_cast<double>(frame) / fo4::audio::k_lip_frames_per_second;
    }
    return -1.0;
  };
  const double h = first_peak(slot::HH);
  const double d = first_peak(slot::D);
  ASSERT_GE(h, 0.0);
  ASSERT_GE(d, 0.0);
  EXPECT_LT(h, 0.8) << "the first phoneme of the first word belongs to the first burst";
  EXPECT_GE(d, 1.4) << "the last phoneme of the last word belongs to the last burst";
  EXPECT_EQ(lip.weight(static_cast<std::uint32_t>(d * 30.0 + 0.5), slot::HH), 0.0f);
}

TEST(LipGenerate, WritesAFileThatParsesBackToTheSameAnimation) {
  const auto result = generate_lip(wav16(make_signal(2.25, k_two_bursts)), "hello world");
  ASSERT_TRUE(result.has_value()) << result.error();
  EXPECT_EQ(parse_lip(write_lip(*result)), *result);
}

TEST(LipGenerate, HearsAChannelThatIsOnlyOnTheRight) {
  const auto result = generate_lip(wav16(make_signal(1.0, {{0.2, 0.6}}), true), "hello");
  ASSERT_TRUE(result.has_value()) << result.error();
  bool heard = false;
  for (std::uint32_t frame = 0; frame < result->frame_count; ++frame) heard = heard || any_phoneme(*result, frame);
  EXPECT_TRUE(heard);
}

TEST(LipGenerate, IgnoresAClickShorterThanTheMinimumSpeechRun) {
  const auto result = generate_lip(wav16(make_signal(2.0, {{0.5, 0.505}, {1.0, 1.6}})), "hello");
  ASSERT_TRUE(result.has_value()) << result.error();
  for (std::uint32_t frame = 0; frame < result->frame_count; ++frame) {
    const double t = static_cast<double>(frame) / fo4::audio::k_lip_frames_per_second;
    if (any_phoneme(*result, frame)) {
      EXPECT_TRUE(in_a_burst(t, {{1.0, 1.6}})) << frame;
    }
  }
}

TEST(LipGenerate, EightBitSilenceIsNotSpeech) {
  const auto silent = generate_lip(wav8(make_signal(1.0, {})), "hello");
  ASSERT_FALSE(silent.has_value());
  EXPECT_NE(silent.error().find("no speech"), std::string::npos) << silent.error();
  const auto spoken = generate_lip(wav8(make_signal(1.0, {{0.2, 0.7}})), "hello");
  ASSERT_TRUE(spoken.has_value()) << spoken.error();
}

TEST(LipGenerate, ReportsReadableErrorsInsteadOfThrowing) {
  const auto wav = wav16(make_signal(1.0, {{0.2, 0.7}}));
  const auto no_words = generate_lip(wav, "?! ...");
  ASSERT_FALSE(no_words.has_value());
  EXPECT_NE(no_words.error().find("no words"), std::string::npos) << no_words.error();
  const auto junk = generate_lip(std::vector<std::byte>(64, std::byte{0x11}), "hello");
  ASSERT_FALSE(junk.has_value());
  EXPECT_FALSE(junk.error().empty());
}
