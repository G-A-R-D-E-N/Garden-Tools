#include "esm_dialogue_audio_fixture.hpp"
#include "fo4/audio/dialogue_export.hpp"
#include "fo4/audio/lip_file.hpp"
#include "fo4/audio/lip_gestures.hpp"
#include "fo4/audio/lip_morph.hpp"
#include "fo4/audio/pronunciation.hpp"
#include "fo4/audio/voice_path.hpp"
#include "fo4/c_api.h"
#include "fo4/c_api_sound.h"
#include "fo4/plugin_core/record_edit.hpp"

#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <set>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace test_lip_generate_suite {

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
  EXPECT_EQ(spell("Hello, World!"), "HH Eh L OW W ER L D");
  EXPECT_EQ(spell("it's 42"), "IH T S F AO R T UW");
  EXPECT_TRUE(english_phoneme_slots("").empty());
  EXPECT_TRUE(english_phoneme_slots("... -- ?!").empty());
}

TEST(LipGenerateG2p, IrregularAndApostropheWordsAreNotSpelledByTheLetterRules) {
  EXPECT_EQ(spell("enough"), "IH N AH F");
  EXPECT_EQ(spell("don\xE2\x80\x99t"), spell("don't"));
  EXPECT_NE(spell("don't"), "D AA N T");
}

TEST(LipGenerateG2p, ASuppliedDictionaryWinsAndAWrongFileIsRejected) {
  const auto dictionary = fo4::audio::Pronunciations::read(
      ";;; comment\nhello B IY1\nhello(2) M AA1\nunused K\n", "Hello there.");
  EXPECT_EQ(dictionary.size(), 1u);
  EXPECT_EQ(english_phoneme_slots("hello", &dictionary),
            (std::vector<std::uint32_t>{english_phoneme_slots("be")[0], english_phoneme_slots("be")[1]}));
  EXPECT_THROW(fo4::audio::Pronunciations::read("not a dictionary", "hello"), std::invalid_argument);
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

TEST(LipGenerate, AcousticsMoveABoundaryThatPlainProportionWouldGetWrong) {
  auto signal = make_signal(1.0, {{0.0, 1.0}});
  std::uint32_t seed = 12345;
  for (std::size_t n = 0; n < signal.size() / 2; ++n) {
    seed = seed * 1103515245u + 12345u;
    signal[n] = static_cast<float>((seed >> 16u) & 0x7FFFu) / 32767.0f * 0.5f - 0.25f;
  }
  const auto result = generate_lip(wav16(signal), "see");
  ASSERT_TRUE(result.has_value()) << result.error();
  EXPECT_EQ(result->weight(13, slot::S), 1.0f) << "0.43 s is still the hiss";
  EXPECT_LT(result->weight(13, slot::IY), 1.0f);
  EXPECT_EQ(result->weight(17, slot::IY), 1.0f);
}

TEST(LipGenerate, LipsCloseOnBilabialsEvenBetweenOpenVowels) {
  const auto result = generate_lip(wav16(make_signal(1.5, {{0.1, 1.4}})), "mom");
  ASSERT_TRUE(result.has_value()) << result.error();
  std::size_t closed = 0;
  for (std::uint32_t frame = 0; frame < result->frame_count; ++frame) {
    if (result->weight(frame, slot::M) != 1.0f) continue;
    ++closed;
    for (std::uint32_t vowel = slot::IY; vowel <= slot::AX; ++vowel) EXPECT_LE(result->weight(frame, vowel), 0.2f) << frame;
  }
  EXPECT_GT(closed, 0u);
}

TEST(LipGenerate, GestureLipsCarryTheGamesPhonemeRowsAndRaiseTheBrowsOnAQuestion) {
  const auto wav = wav16(make_signal(2.25, k_two_bursts));
  const auto speech = generate_lip(wav, "hello world?");
  ASSERT_TRUE(speech.has_value()) << speech.error();
  fo4::anim::FaceEmotions states;
  for (std::uint32_t id = 0; id < fo4::audio::k_lip_phoneme_count; ++id) states.names.emplace_back(lip_phoneme_name(id));
  states.weights.assign(states.names.size() * fo4::anim::k_face_emotions_slot_count, 0.0f);
  for (std::size_t row = 0; row < states.names.size(); ++row) {
    if (row != slot::SIL) states.weights[row * fo4::anim::k_face_emotions_slot_count + 2] = 0.5f;
  }
  const auto block = fo4::audio::write_gesture_lip(*speech, states, wav, "hello world?", false);
  const auto face = fo4::audio::parse_face_lip(block);
  EXPECT_EQ(face.frame_count, speech->frame_count);
  EXPECT_EQ(face.file_slot_count, 54u);
  float jaw = 0.0f;
  float brow = 0.0f;
  for (std::uint32_t frame = 0; frame < face.frame_count; ++frame) {
    jaw = std::max(jaw, face.weight(frame, 2));
    if (frame >= 45) brow = std::max(brow, face.weight(frame, 3));
  }
  EXPECT_GE(jaw, 0.5f);
  EXPECT_GE(brow, 0.45f);
  EXPECT_THROW(fo4::audio::write_gesture_lip(*speech, states, wav, "hello", true), std::invalid_argument);
}

}  // namespace test_lip_generate_suite

namespace test_lip_morph_suite {

namespace {

using fo4::audio::lip_phoneme_name;
using fo4::audio::lip_slot_morphs;
using fo4::audio::lip_slot_visemes;
using fo4::audio::lip_viseme_name;
using fo4::audio::lip_viseme_recipe;

float weight_of(const std::vector<fo4::audio::LipMorphWeight>& morphs, std::string_view name) {
  for (const auto& morph : morphs) {
    if (morph.morph == name) return morph.weight;
  }
  return -1.0f;
}

}  // namespace

TEST(LipMorph, PhonemeNamesAreTheFortyThreeSlotsInFileOrder) {
  EXPECT_EQ(lip_phoneme_name(0), "IY");
  EXPECT_EQ(lip_phoneme_name(5), "AA");
  EXPECT_EQ(lip_phoneme_name(24), "M");
  EXPECT_EQ(lip_phoneme_name(40), "SIL");
  EXPECT_EQ(lip_phoneme_name(42), "FLAP");
  std::set<std::string_view> unique;
  for (std::uint32_t slot = 0; slot < fo4::audio::k_lip_phoneme_count; ++slot) unique.insert(lip_phoneme_name(slot));
  EXPECT_EQ(unique.size(), 43u);
  EXPECT_THROW(lip_phoneme_name(43), std::invalid_argument);
}

TEST(LipMorph, FaceMorphNamesAreTheHeadTriMorphsInAscendingOrder) {
  EXPECT_EQ(fo4::audio::lip_face_morph_name(0), "BrowSqueeze");
  EXPECT_EQ(fo4::audio::lip_face_morph_name(2), "JawOpen");
  EXPECT_EQ(fo4::audio::lip_face_morph_name(45), "StickyLips");
  EXPECT_EQ(fo4::audio::lip_face_morph_name(48), "UprLipRollOut");
  for (std::uint32_t slot = 1; slot < fo4::audio::k_lip_face_morph_count; ++slot) {
    EXPECT_LT(fo4::audio::lip_face_morph_name(slot - 1), fo4::audio::lip_face_morph_name(slot)) << slot;
  }
  EXPECT_THROW(fo4::audio::lip_face_morph_name(49), std::invalid_argument);
  const char* name = nullptr;
  ASSERT_EQ(radicle_lip_face_morph_name(29, &name), RADICLE_STATUS_OK);
  EXPECT_STREQ(name, "RJaw");
  EXPECT_EQ(radicle_lip_face_morph_name(49, &name), RADICLE_STATUS_INVALID_ARGUMENT);
}

TEST(LipMorph, VisemeNamesAreTheSixteenLegacyTargets) {
  EXPECT_EQ(lip_viseme_name(0), "Aah");
  EXPECT_EQ(lip_viseme_name(2), "BMP");
  EXPECT_EQ(lip_viseme_name(15), "W");
  EXPECT_THROW(lip_viseme_name(16), std::invalid_argument);
}

TEST(LipMorph, SlotsWeightTheLegacyVisemes) {
  const auto bmp = lip_slot_visemes(24);
  ASSERT_EQ(bmp.size(), 1u);
  EXPECT_EQ(lip_viseme_name(bmp[0].viseme), "BMP");
  EXPECT_FLOAT_EQ(bmp[0].weight, 1.0f);
  const auto ih = lip_slot_visemes(1);
  ASSERT_EQ(ih.size(), 2u);
  EXPECT_EQ(lip_viseme_name(ih[0].viseme), "Eee");
  EXPECT_EQ(lip_viseme_name(ih[1].viseme), "Eh");
  EXPECT_TRUE(lip_slot_visemes(40).empty());
  EXPECT_TRUE(lip_slot_visemes(41).empty());
  EXPECT_TRUE(lip_slot_visemes(42).empty());
}

TEST(LipMorph, EveryRecipeHasMorphsWithWeightsInRange) {
  for (std::uint32_t viseme = 0; viseme < fo4::audio::k_lip_viseme_count; ++viseme) {
    const auto recipe = lip_viseme_recipe(viseme);
    EXPECT_FALSE(recipe.empty()) << lip_viseme_name(viseme);
    std::set<std::string_view> unique;
    for (const auto& entry : recipe) {
      EXPECT_GT(entry.weight, 0.0f);
      EXPECT_LE(entry.weight, 1.0f);
      EXPECT_TRUE(unique.insert(entry.morph).second) << lip_viseme_name(viseme) << " repeats " << entry.morph;
    }
  }
}

TEST(LipMorph, SlotMorphsMultiplyTheVisemeWeightByTheRecipeAndMergeByName) {
  const auto bmp = lip_slot_morphs(24);
  ASSERT_EQ(bmp.size(), 1u);
  EXPECT_EQ(bmp[0].morph, "StickyLips");
  EXPECT_FLOAT_EQ(bmp[0].weight, 1.0f);

  const auto ih = lip_slot_morphs(1);
  EXPECT_NEAR(weight_of(ih, "JawOpen"), 0.2f * 0.15f + 0.7f * 0.4f, 1e-6);
  EXPECT_NEAR(weight_of(ih, "LSmile"), 0.2f * 0.6f, 1e-6);
  EXPECT_NEAR(weight_of(ih, "LLipCornerOut"), 0.2f * 0.3f + 0.7f * 0.2f, 1e-6);
  std::set<std::string_view> unique;
  for (const auto& morph : ih) EXPECT_TRUE(unique.insert(morph.morph).second) << morph.morph;
}

TEST(LipMorph, SlotsWithAnAllZeroPhwtRowDriveNoMorph) {
  EXPECT_TRUE(lip_slot_morphs(40).empty());
  EXPECT_TRUE(lip_slot_morphs(41).empty());
  EXPECT_TRUE(lip_slot_morphs(42).empty());
  EXPECT_THROW(lip_slot_morphs(43), std::invalid_argument);
}

TEST(LipMorph, EverySlotStaysWithinOne) {
  for (std::uint32_t slot = 0; slot < fo4::audio::k_lip_phoneme_count; ++slot) {
    for (const auto& morph : lip_slot_morphs(slot)) {
      EXPECT_GE(morph.weight, 0.0f) << slot;
      EXPECT_LE(morph.weight, 1.0f) << slot;
    }
  }
}

TEST(LipMorphCApi, NamesAndMorphsMatchTheLibrary) {
  const char* name = nullptr;
  ASSERT_EQ(radicle_lip_phoneme_name(24, &name), RADICLE_STATUS_OK);
  EXPECT_STREQ(name, "M");
  EXPECT_EQ(radicle_lip_phoneme_name(43, &name), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(name, nullptr);
  EXPECT_EQ(radicle_lip_phoneme_name(0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);

  size_t count = 99;
  ASSERT_EQ(radicle_lip_slot_morph_count(24, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 1u);
  const char* morph = nullptr;
  float weight = 0.0f;
  ASSERT_EQ(radicle_lip_slot_morph(24, 0, &morph, &weight), RADICLE_STATUS_OK);
  EXPECT_STREQ(morph, "StickyLips");
  EXPECT_FLOAT_EQ(weight, 1.0f);
  EXPECT_EQ(radicle_lip_slot_morph(24, 1, &morph, &weight), RADICLE_STATUS_INVALID_ARGUMENT);
  ASSERT_EQ(radicle_lip_slot_morph_count(40, &count), RADICLE_STATUS_OK);
  EXPECT_EQ(count, 0u);
  EXPECT_EQ(radicle_lip_slot_morph_count(43, &count), RADICLE_STATUS_INVALID_ARGUMENT);
  EXPECT_EQ(radicle_lip_slot_morph_count(0, nullptr), RADICLE_STATUS_INVALID_ARGUMENT);
}

}  // namespace test_lip_morph_suite

namespace test_dialogue_export_suite {

namespace {

using namespace fo4::test::dialogue;
using fo4::forms::DialogueExportOptions;
using fo4::forms::DialogueExportRow;

fo4::Plugin plugin_with_voice() {
  auto plugin = read(build());
  auto location = fo4::detail::find_mutable_location(plugin, key(k_npc));
  EXPECT_TRUE(location.has_value());
  location->record().subrecords.push_back(fo4::Subrecord{sig("VTCK"), words({k_misc}), false});
  fo4::detail::mark_record_modified(plugin, location->record());
  return plugin;
}

std::vector<DialogueExportRow> export_rows(const SavedEnvironment& saved, DialogueExportOptions options = {}) {
  return fo4::forms::collect_dialogue_export(saved.env(), 0, std::nullopt, options);
}

std::string text_of_record(const fo4::Plugin& plugin, std::uint32_t id, const char* name, std::size_t index) {
  const auto data = payloads(plugin, id, name);
  if (index >= data.size()) return "<none>";
  std::string out(reinterpret_cast<const char*>(data[index].data()), data[index].size());
  if (!out.empty() && out.back() == '\0') out.pop_back();
  return out;
}

}  // namespace

TEST(DialogueExport, CollectsOneRowPerResponseInTheCkLayout) {
  SavedEnvironment saved(read(build()));
  const auto rows = export_rows(saved);
  ASSERT_EQ(rows.size(), 2u);
  const auto& first = rows[0];
  EXPECT_EQ(first.quest, "Quest");
  EXPECT_EQ(first.branch, "DLBR");
  EXPECT_EQ(first.topic, "Topic");
  EXPECT_EQ(first.topic_text, "Hello");
  EXPECT_EQ(first.category, "Scene");
  EXPECT_EQ(first.type, "Scene");
  EXPECT_EQ(first.subtype, "SCEN");
  EXPECT_EQ(first.topic_info, "FormID 00000802");
  EXPECT_EQ(first.response_index, "1");
  EXPECT_EQ(first.filename, "00000802_1");
  EXPECT_EQ(first.response_text, "Line one");
  EXPECT_EQ(first.prompt, "Prompt");
  EXPECT_EQ(first.emotion, "KYWD");
  EXPECT_EQ(first.speaker, "NPC_");
  EXPECT_EQ(first.file_found, "Voice type unknown");
  EXPECT_EQ(rows[1].response_text, "Line two");
  EXPECT_EQ(rows[1].script_notes, "note");
  EXPECT_EQ(rows[1].emotion, "");
}

TEST(DialogueExport, ReportsVoiceFilesFoundAndMissing) {
  SavedEnvironment saved(plugin_with_voice());
  DialogueExportOptions options;
  options.file_exists = [](std::string_view path) { return path == "Sound\\Voice\\Dlg.esp\\MISC\\00000802_1.fuz"; };
  const auto rows = export_rows(saved, options);
  ASSERT_EQ(rows.size(), 2u);
  EXPECT_EQ(rows[0].voice_type, "MISC");
  EXPECT_EQ(rows[0].fuz_path, "Sound\\Voice\\Dlg.esp\\MISC\\00000802_1.fuz");
  EXPECT_EQ(rows[0].full_path, "Data\\Sound\\Voice\\Dlg.esp\\MISC\\00000802_1.fuz");
  EXPECT_TRUE(rows[0].fuz_found);
  EXPECT_EQ(rows[0].file_found, "File Found");
  EXPECT_FALSE(rows[1].fuz_found);
  EXPECT_EQ(rows[1].file_found, "File Not Found");
  EXPECT_EQ(rows[1].wav_path, "Sound\\Voice\\Dlg.esp\\MISC\\00000802_2.wav");
}

TEST(DialogueExport, QuestFilterSelectsOnlyThatQuest) {
  SavedEnvironment saved(read(build()));
  EXPECT_EQ(fo4::forms::collect_dialogue_export(saved.env(), 0, key(k_quest), {}).size(), 2u);
  EXPECT_TRUE(fo4::forms::collect_dialogue_export(saved.env(), 0, key(k_topic), {}).empty());
}

TEST(DialogueExport, TsvHasTheCkHeaderAndQuotesAwkwardCells) {
  DialogueExportRow row;
  row.response_text = "a\tb \"quoted\"\nline";
  const auto text = fo4::forms::format_dialogue_export(std::vector<DialogueExportRow>{row});
  EXPECT_EQ(text.rfind("LINE ID\tSPEAKER\tNPCID\tGetIsID\tRACE\tVOICE TYPE\tQUEST\tBRANCH\tCATEGORY\tTYPE\tSUBTYPE\tTOPIC\t"
                       "TOPICINFO\tRESPONSE INDEX\tFILENAME\tFULL PATH\tFILE FOUND\tMODIFIED SINCE FILE CREATION\t"
                       "TOPIC TEXT\tPROMPT\tRESPONSE TEXT\tEMOTION\tPOSTPROCESS\tSCRIPT NOTES\n", 0), 0u);
  EXPECT_NE(text.find("\"a\tb \"\"quoted\"\"\nline\""), std::string::npos);
}

TEST(DialogueExport, ParseReadsBackWhatFormatWrote) {
  DialogueExportRow row;
  row.topic_info = "FormID 00000802";
  row.response_index = "2";
  row.response_text = "multi\nline, \"quoted\"\ttabbed";
  row.prompt = "Prompt";
  row.script_notes = "note";
  const auto table = fo4::forms::parse_dialogue_export(fo4::forms::format_dialogue_export(std::vector<DialogueExportRow>{row}));
  EXPECT_TRUE(table.errors.empty());
  ASSERT_EQ(table.rows.size(), 1u);
  EXPECT_EQ(table.rows[0].topic_info, "FormID 00000802");
  EXPECT_EQ(table.rows[0].response_index, "2");
  EXPECT_EQ(table.rows[0].response_text, row.response_text);
  EXPECT_EQ(table.rows[0].prompt, "Prompt");
  EXPECT_EQ(table.rows[0].script_notes, "note");
}

TEST(DialogueExport, ParseNeedsTheKeyColumnsAndAcceptsCrlfAndReorderedColumns) {
  EXPECT_FALSE(fo4::forms::parse_dialogue_export("TOPIC\tPROMPT\r\nx\ty\r\n").errors.empty());
  EXPECT_FALSE(fo4::forms::parse_dialogue_export("").errors.empty());
  const auto table = fo4::forms::parse_dialogue_export("response text\tresponse index\ttopicinfo\r\nHi\t1\tFormID 00000802\r\n\r\n");
  EXPECT_TRUE(table.errors.empty());
  ASSERT_EQ(table.rows.size(), 1u);
  EXPECT_EQ(table.rows[0].response_text, "Hi");
  EXPECT_EQ(table.rows[0].line, 2u);
  EXPECT_FALSE(table.rows[0].prompt.has_value());
}

TEST(DialogueImport, RewritesOnlyTextNotesAndPrompt) {
  auto plugin = read(build());
  const auto before_trda = payloads(plugin, k_info, "TRDA");
  const auto before_hash = payloads(plugin, k_info, "NAM9");
  const auto table = fo4::forms::parse_dialogue_export(
      "TOPICINFO\tRESPONSE INDEX\tPROMPT\tRESPONSE TEXT\tSCRIPT NOTES\n"
      "FormID 00000802\t1\tNew prompt\tNew line one\tfresh\n"
      "FormID 00000802\t2\tNew prompt\tLine two\tnote\n");
  const auto preview = fo4::forms::apply_dialogue_import(plugin, table, false);
  EXPECT_EQ(preview.applied, 1u);
  EXPECT_EQ(preview.unchanged, 1u);
  EXPECT_EQ(text_of_record(plugin, k_info, "NAM1", 0), "Line one");

  const auto report = fo4::forms::apply_dialogue_import(plugin, table, true);
  EXPECT_TRUE(report.issues.empty());
  EXPECT_EQ(report.applied, 1u);
  EXPECT_EQ(text_of_record(plugin, k_info, "NAM1", 0), "New line one");
  EXPECT_EQ(text_of_record(plugin, k_info, "NAM2", 0), "fresh");
  EXPECT_EQ(text_of_record(plugin, k_info, "NAM1", 1), "Line two");
  EXPECT_EQ(text_of_record(plugin, k_info, "RNAM", 0), "New prompt");
  EXPECT_EQ(payloads(plugin, k_info, "TRDA"), before_trda);
  EXPECT_EQ(payloads(plugin, k_info, "NAM9"), before_hash);
  const auto reloaded = reload(plugin);
  EXPECT_EQ(text_of_record(reloaded, k_info, "NAM1", 0), "New line one");
}

TEST(DialogueImport, APromptEditIsKeptWhenASiblingRowCarriesTheOldPrompt) {
  auto plugin = read(build());
  const auto report = fo4::forms::apply_dialogue_import(plugin, fo4::forms::parse_dialogue_export(
      "TOPICINFO\tRESPONSE INDEX\tPROMPT\n"
      "FormID 00000802\t1\tNew prompt\n"
      "FormID 00000802\t2\tPrompt\n"), true);
  EXPECT_TRUE(report.issues.empty());
  EXPECT_EQ(text_of_record(plugin, k_info, "RNAM", 0), "New prompt");

  auto conflicted = read(build());
  const auto clash = fo4::forms::apply_dialogue_import(conflicted, fo4::forms::parse_dialogue_export(
      "TOPICINFO\tRESPONSE INDEX\tPROMPT\n"
      "FormID 00000802\t1\tNew prompt\n"
      "FormID 00000802\t2\tOther prompt\n"), true);
  ASSERT_EQ(clash.issues.size(), 1u);
  EXPECT_EQ(clash.issues[0].line, 3u);
  EXPECT_EQ(text_of_record(conflicted, k_info, "RNAM", 0), "New prompt");
}

TEST(DialogueImport, ExportThenImportOfAnUntouchedFileChangesNothing) {
  SavedEnvironment saved(read(build()));
  const auto text = fo4::forms::format_dialogue_export(export_rows(saved));
  auto plugin = read(build());
  const auto before = fo4::write_plugin(plugin);
  const auto report = fo4::forms::apply_dialogue_import(plugin, fo4::forms::parse_dialogue_export(text), true);
  EXPECT_TRUE(report.issues.empty());
  EXPECT_EQ(report.applied, 0u);
  EXPECT_EQ(report.unchanged, 2u);
  EXPECT_EQ(fo4::write_plugin(plugin), before);
}

TEST(DialogueImport, SkipsAndReportsRowsItCannotApply) {
  auto plugin = read(build());
  const auto table = fo4::forms::parse_dialogue_export(
      "TOPICINFO\tRESPONSE INDEX\tRESPONSE TEXT\n"
      "FormID 00000802\t9\tx\n"
      "FormID 00000999\t1\tx\n"
      "FormID 00000802\t1\tsmile \xE2\x98\xBA\n"
      "nonsense\t1\tx\n");
  const auto report = fo4::forms::apply_dialogue_import(plugin, table, true);
  EXPECT_EQ(report.applied, 0u);
  ASSERT_EQ(report.issues.size(), 4u);
  EXPECT_EQ(report.issues[0].line, 2u);
  EXPECT_EQ(text_of_record(plugin, k_info, "NAM1", 0), "Line one");
}

TEST(DialogueImport, RefusesEveryRowOfALocalizedPlugin) {
  auto plugin = read(build(true));
  const auto table = fo4::forms::parse_dialogue_export("TOPICINFO\tRESPONSE INDEX\tRESPONSE TEXT\nFormID 00000802\t1\tx\n");
  const auto report = fo4::forms::apply_dialogue_import(plugin, table, true);
  EXPECT_EQ(report.applied, 0u);
  ASSERT_EQ(report.issues.size(), 1u);
}

}  // namespace test_dialogue_export_suite

namespace test_voice_path_suite {

using fo4::audio::VoicePath;
using fo4::audio::format_voice_path;
using fo4::audio::parse_voice_path;
using fo4::audio::voice_companion_path;

namespace {

constexpr std::string_view k_canonical = "Sound\\Voice\\DLCCoast.esm\\DLC03FemaleMariner\\00005C2B_1.fuz";

VoicePath parsed_or_fail(std::string_view path) {
  const auto parsed = parse_voice_path(path);
  EXPECT_TRUE(parsed.has_value()) << path;
  return parsed.value_or(VoicePath{});
}

}  // namespace

// Detects: a parser that must split the shipped Sound\Voice layout into its measured parts.
TEST(VoicePath, ParsesTheShippedHexStem) {
  const auto path = parsed_or_fail(k_canonical);
  EXPECT_EQ(path.plugin, "DLCCoast.esm");
  EXPECT_EQ(path.voice_type, "DLC03FemaleMariner");
  EXPECT_EQ(path.language, "");
  EXPECT_EQ(path.stem, "00005C2B_1");
  EXPECT_EQ(path.extension, "fuz");
  ASSERT_TRUE(path.info_form_id.has_value());
  ASSERT_TRUE(path.response_index.has_value());
  EXPECT_EQ(*path.info_form_id, 0x5C2Bu);
  EXPECT_EQ(*path.response_index, 1u);
  EXPECT_EQ(path.variant, "");
}

// Detects: a parser that must accept mixed-case form ids and the measured English language directory.
TEST(VoicePath, ParsesMixedCaseFormIdAndLanguageDirectory) {
  const auto path = parsed_or_fail("Sound\\Voice\\DLCCoast.esm\\DLC03MaleDiMA\\English\\0002dfdd_2.fuz");
  EXPECT_EQ(path.language, "English");
  ASSERT_TRUE(path.info_form_id.has_value());
  EXPECT_EQ(*path.info_form_id, 0x2DFDDu);
  EXPECT_EQ(*path.response_index, 2u);
}

// Detects: the two shipped seven-digit form ids, which must parse instead of being read as names.
TEST(VoicePath, ParsesTheSevenDigitFormIdAnomaly) {
  const auto path = parsed_or_fail("Sound\\Voice\\Fallout4.esm\\PlayerVoiceFemale01\\00AE7F7_1.hkx");
  ASSERT_TRUE(path.info_form_id.has_value());
  EXPECT_EQ(*path.info_form_id, 0xAE7F7u);
  EXPECT_EQ(path.extension, "hkx");
}

// Detects: the measured character-named voice files, which must parse without a form id.
TEST(VoicePath, ParsesCharacterNamedVoiceFiles) {
  const auto path = parsed_or_fail("Sound\\Voice\\Fallout4.esm\\RobotMrHandy\\Abby_F.fuz");
  EXPECT_EQ(path.stem, "Abby_F");
  EXPECT_FALSE(path.info_form_id.has_value());
  EXPECT_FALSE(path.response_index.has_value());
}

// Detects: the measured ALT and ALL variant tails, which must stay attached to the response index.
TEST(VoicePath, ParsesVariantSuffixes) {
  const auto alt = parsed_or_fail("Sound\\Voice\\DLCCoast.esm\\DLC03FemaleMariner\\00005C2B_1_ALT01.fuz");
  EXPECT_EQ(alt.variant, "ALT01");
  EXPECT_EQ(*alt.response_index, 1u);
  const auto all = parsed_or_fail("Sound\\Voice\\Fallout4.esm\\MaleEvenToned\\0000A1B2_3_ALL.fuz");
  EXPECT_EQ(all.variant, "ALL");
}

// Detects: a parser that must treat both separators the same instead of requiring backslashes.
TEST(VoicePath, ParsesForwardSlashSeparators) {
  const auto path = parsed_or_fail("Sound/Voice/DLCCoast.esm/DLC03FemaleMariner/00005C2B_1.fuz");
  EXPECT_EQ(path.plugin, "DLCCoast.esm");
  EXPECT_EQ(*path.response_index, 1u);
}

// Detects: a writer that must emit the measured spelling with an eight-digit uppercase form id.
TEST(VoicePath, FormatsTheShippedSpelling) {
  EXPECT_EQ(format_voice_path("DLCCoast.esm", "DLC03FemaleMariner", 0x5C2Bu, 1), std::string{k_canonical});
  EXPECT_EQ(format_voice_path("DLCCoast.esm", "DLC03FemaleMariner", 0x5C2Bu, 1, "English", "ALT01", "hkx"),
            std::string{"Sound\\Voice\\DLCCoast.esm\\DLC03FemaleMariner\\English\\00005C2B_1_ALT01.hkx"});
  EXPECT_EQ(format_voice_path("DLCCoast.esm", "DLC03FemaleMariner", 0x5C2Bu, 1),
            format_voice_path("DLCCoast.esm", "DLC03FemaleMariner", 0x00005C2Bu, 1));
}

// Detects: a parser and writer pair that must round-trip the measured spelling unchanged.
TEST(VoicePath, RoundTripsParsedPaths) {
  for (const std::string_view text : std::array<std::string_view, 3>{k_canonical,
                                      "Sound\\Voice\\Fallout4.esm\\MaleEvenToned\\0000A1B2_3_ALL.fuz",
                                      "Sound\\Voice\\DLCCoast.esm\\DLC03MaleDiMA\\English\\0002DFDD_2.fuz"}) {
    const auto parsed = parsed_or_fail(text);
    ASSERT_TRUE(parsed.info_form_id.has_value()) << text;
    const auto formatted = format_voice_path(parsed.plugin, parsed.voice_type, *parsed.info_form_id,
                                             *parsed.response_index, parsed.language, parsed.variant,
                                             parsed.extension);
    EXPECT_EQ(formatted, text) << text;
    EXPECT_EQ(parse_voice_path(formatted), parsed) << text;
  }
  const auto named = parsed_or_fail("Sound\\Voice\\Fallout4.esm\\RobotMrHandy\\Abby_F.fuz");
  EXPECT_FALSE(named.info_form_id.has_value());
  EXPECT_EQ(voice_companion_path(named), std::string{"Sound\\Voice\\Fallout4.esm\\RobotMrHandy\\Abby_F.hkx"});
}

// Detects: the shipped anomalies that must normalise to the eight-digit writer spelling instead of round-tripping.
TEST(VoicePath, NormalisesLowercaseAndSevenDigitFormIds) {
  const auto lower = parsed_or_fail("Sound\\Voice\\DLCCoast.esm\\DLC03MaleDiMA\\English\\0002dfdd_2.fuz");
  EXPECT_EQ(format_voice_path(lower.plugin, lower.voice_type, *lower.info_form_id, *lower.response_index,
                              lower.language, lower.variant, lower.extension),
            std::string{"Sound\\Voice\\DLCCoast.esm\\DLC03MaleDiMA\\English\\0002DFDD_2.fuz"});
  const auto short_id = parsed_or_fail("Sound\\Voice\\Fallout4.esm\\PlayerVoiceFemale01\\00AE7F7_1.hkx");
  EXPECT_EQ(format_voice_path(short_id.plugin, short_id.voice_type, *short_id.info_form_id,
                              *short_id.response_index, short_id.language, short_id.variant,
                              short_id.extension),
            std::string{"Sound\\Voice\\Fallout4.esm\\PlayerVoiceFemale01\\000AE7F7_1.hkx"});
}

// Detects: a response index with a leading zero, which the writer could not reproduce and must be refused.
TEST(VoicePath, RejectsLeadingZeroResponseIndex) {
  EXPECT_FALSE(parse_voice_path("Sound\\Voice\\Fallout4.esm\\MaleEvenToned\\0000A1B2_01.fuz").has_value());
}

TEST(VoicePath, CompanionPreservesShortAndLowercaseStems) {
  const auto short_id = parsed_or_fail("Sound\\Voice\\Fallout4.esm\\PlayerVoiceFemale01\\00AE7F7_1.hkx");
  EXPECT_EQ(voice_companion_path(short_id),
            std::string{"Sound\\Voice\\Fallout4.esm\\PlayerVoiceFemale01\\00AE7F7_1.fuz"});
  const auto lower = parsed_or_fail("Sound\\Voice\\DLCCoast.esm\\DLC03MaleDiMA\\English\\0002dfdd_2.fuz");
  EXPECT_EQ(voice_companion_path(lower),
            std::string{"Sound\\Voice\\DLCCoast.esm\\DLC03MaleDiMA\\English\\0002dfdd_2.hkx"});
}

// Detects: the measured fuz/hkx twin pairing, which must swap only the extension.
TEST(VoicePath, CompanionSwapsExtension) {
  const auto fuz = parsed_or_fail(k_canonical);
  EXPECT_EQ(voice_companion_path(fuz), std::string{"Sound\\Voice\\DLCCoast.esm\\DLC03FemaleMariner\\00005C2B_1.hkx"});
  const auto hkx = parsed_or_fail("Sound\\Voice\\DLCCoast.esm\\DLC03FemaleMariner\\00005C2B_1.hkx");
  EXPECT_EQ(voice_companion_path(hkx), std::string{k_canonical});
  const auto named = parsed_or_fail("Sound\\Voice\\Fallout4.esm\\RobotMrHandy\\Abby_F.fuz");
  EXPECT_EQ(voice_companion_path(named), std::string{"Sound\\Voice\\Fallout4.esm\\RobotMrHandy\\Abby_F.hkx"});
}

// Detects: paths outside the Sound\Voice tree, which must be refused rather than guessed at.
TEST(VoicePath, RejectsPathsOutsideSoundVoice) {
  EXPECT_FALSE(parse_voice_path("Meshes\\Actors\\Abby_F.fuz").has_value());
  EXPECT_FALSE(parse_voice_path("Sound\\Music\\Abby_F.fuz").has_value());
  EXPECT_FALSE(parse_voice_path("Sound\\Voice\\Abby_F.fuz").has_value());
  EXPECT_FALSE(parse_voice_path("").has_value());
}

// Detects: extensions the measured tree does not contain, which must be refused.
TEST(VoicePath, RejectsUnknownExtensions) {
  EXPECT_FALSE(parse_voice_path("Sound\\Voice\\Fallout4.esm\\RobotMrHandy\\Abby_F.wav").has_value());
  EXPECT_FALSE(parse_voice_path("Sound\\Voice\\Fallout4.esm\\RobotMrHandy\\Abby_F").has_value());
  EXPECT_FALSE(parse_voice_path("Sound\\Voice\\Fallout4.esm\\RobotMrHandy\\.fuz").has_value());
}

// Detects: empty, dot and dot-dot components, which must not survive parsing.
TEST(VoicePath, RejectsEmptyAndDotComponents) {
  EXPECT_FALSE(parse_voice_path("Sound\\Voice\\\\VType\\Abby_F.fuz").has_value());
  EXPECT_FALSE(parse_voice_path("Sound\\Voice\\Fallout4.esm\\..\\Abby_F.fuz").has_value());
  EXPECT_FALSE(parse_voice_path("Sound\\Voice\\Fallout4.esm\\.\\Abby_F.fuz").has_value());
}

// Detects: a response index past 32 bits, which must be refused instead of wrapping to a small index.
TEST(VoicePath, RejectsResponseIndexPastThirtyTwoBits) {
  EXPECT_FALSE(parse_voice_path("Sound\\Voice\\Fallout4.esm\\MaleEvenToned\\0000A1B2_9999999999.fuz").has_value());
  EXPECT_FALSE(parse_voice_path("Sound\\Voice\\Fallout4.esm\\MaleEvenToned\\0000A1B2_4294967297.fuz").has_value());
}

// Detects: a zero response index, which the shipped data never contains and which must be refused.
TEST(VoicePath, RejectsResponseIndexZero) {
  EXPECT_FALSE(parse_voice_path("Sound\\Voice\\Fallout4.esm\\MaleEvenToned\\0000A1B2_0.fuz").has_value());
}

// Detects: a trailing separator and too many components, which must not be read as a valid path.
TEST(VoicePath, RejectsMalformedDepth) {
  EXPECT_FALSE(parse_voice_path("Sound\\Voice\\Fallout4.esm\\RobotMrHandy\\Abby_F.fuz\\").has_value());
  EXPECT_FALSE(
      parse_voice_path("Sound\\Voice\\Fallout4.esm\\RobotMrHandy\\English\\Extra\\Abby_F.fuz").has_value());
}

// Detects: writer inputs that must be refused instead of producing a malformed path.
TEST(VoicePath, RejectsUnformattableInputs) {
  EXPECT_THROW(format_voice_path("", "VType", 1, 1), std::invalid_argument);
  EXPECT_THROW(format_voice_path("Fallout4.esm", "", 1, 1), std::invalid_argument);
  EXPECT_THROW(format_voice_path("Fallout4.esm", "VType", 1, 0), std::invalid_argument);
  EXPECT_THROW(format_voice_path("Fallout4.esm", "VType", 1, 1, "", "", "wav"), std::invalid_argument);
  EXPECT_THROW(format_voice_path("a\\b.esm", "VType", 1, 1), std::invalid_argument);
  EXPECT_THROW(format_voice_path("Fallout4.esm", "VType", 1, 1, "", "ALT-1"), std::invalid_argument);
}

}  // namespace test_voice_path_suite
